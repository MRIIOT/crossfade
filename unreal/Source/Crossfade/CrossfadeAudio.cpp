#include "CrossfadeAudio.h"
#include <algorithm>
#include "Async/Async.h"
#include "Core/PreviewPulse.h"
#include "Core/CrossfadeStage.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Internationalization/Regex.h"

#if PLATFORM_ANDROID
#include "Android/AndroidJavaEnv.h"
#include <aaudio/AAudio.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaMuxer.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
extern FString GExternalFilePath;
#endif

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeAudio, Log, All);

namespace
{
constexpr double Pi = 3.14159265358979323846;

/** Windowed-sinc resampling, to keep high frequencies clean at 44.1 → 48 kHz. */
class FResampler
{
public:
	FResampler(int32 InFrom, int32 InTo) : From(InFrom), To(InTo)
	{
		if (From == To) return;
		const double Cutoff = FMath::Min(1.0, double(To) / From) * 0.96;
		Table.resize((Phases + 1) * Taps);
		for (int32 P = 0; P <= Phases; P++)
		{
			double Sum = 0;
			for (int32 T = 0; T < Taps; T++)
			{
				const double X = T - Taps / 2 + 1 - double(P) / Phases;
				const double Sinc = FMath::Abs(X) < 1e-9 ? Cutoff : FMath::Sin(Pi * X * Cutoff) / (Pi * X);
				const double Shape = 0.5 + 0.5 * FMath::Cos(Pi * FMath::Clamp(X / (Taps / 2), -1.0, 1.0));
				Table[P * Taps + T] = float(Sinc * Shape);
				Sum += Sinc * Shape;
			}
			for (int32 T = 0; T < Taps; T++) Table[P * Taps + T] /= float(Sum);
		}
	}
	/** How long the result is. If more sound is still coming, only what won't change. */
	int64 Length(int64 Count, bool bAll) const
	{
		if (From == To) return Count;
		return bAll ? Count * To / From : FMath::Max<int64>(0, (Count - Taps) * To / From);
	}
	void Run(const std::vector<int16>& In, std::vector<int16>& Out, int64 First, int64 Last) const
	{
		if (From == To) { std::copy(In.begin() + First * 2, In.begin() + Last * 2, Out.begin() + First * 2); return; }
		const int64 Count = In.size() / 2;
		for (int64 I = First; I < Last; I++)
		{
			const double At = double(I) * From / To;
			const int64 Base = int64(At);
			const float* Kernel = &Table[FMath::RoundToInt((At - Base) * Phases) * Taps];
			float L = 0, R = 0;
			for (int32 T = 0; T < Taps; T++)
			{
				const int64 S = Base + T - Taps / 2 + 1;
				if (S < 0 || S >= Count) continue;
				L += In[S * 2] * Kernel[T];
				R += In[S * 2 + 1] * Kernel[T];
			}
			Out[I * 2] = int16(FMath::Clamp(L, -32768.f, 32767.f));
			Out[I * 2 + 1] = int16(FMath::Clamp(R, -32768.f, 32767.f));
		}
	}

private:
	static constexpr int32 Taps = 24, Phases = 512;
	const int32 From, To;
	std::vector<float> Table;
};

/** Sees the sound so far as it is decoded, and returns whether to go on. */
using FSink = std::function<bool(const std::vector<int16>&, int32)>;

void AppendFrame(std::vector<int16>& Out, const int16* In, int32 Channels)
{
	Out.push_back(In[0]);
	Out.push_back(In[Channels > 1 ? 1 : 0]);
}

#if PLATFORM_ANDROID
FString Decode(const FString& Path, std::vector<int16>& Out, int32& SampleRate,
	double* WindowStart = nullptr, std::weak_ptr<void> Owner = {}, const FSink& Sink = {})
{
	const int File = open(TCHAR_TO_UTF8(*Path), O_RDONLY);
	if (File < 0) return TEXT("Couldn't open that song.");
	struct stat Info;
	fstat(File, &Info);
	AMediaExtractor* Source = AMediaExtractor_new();
	AMediaCodec* Codec = nullptr;
	FString Error = TEXT("The headset can't decode that song.");
	int32 Channels = 2, Encoding = 2;
	if (AMediaExtractor_setDataSourceFd(Source, File, 0, Info.st_size) == AMEDIA_OK)
	{
		for (size_t I = 0; I < AMediaExtractor_getTrackCount(Source) && !Codec; I++)
		{
			AMediaFormat* Format = AMediaExtractor_getTrackFormat(Source, I);
			const char* Mime = nullptr;
			if (AMediaFormat_getString(Format, AMEDIAFORMAT_KEY_MIME, &Mime) && !strncmp(Mime, "audio/", 6))
			{
				AMediaFormat_getInt32(Format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &SampleRate);
				AMediaFormat_getInt32(Format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &Channels);
				AMediaExtractor_selectTrack(Source, I);
				if (WindowStart && *WindowStart > 0)
					AMediaExtractor_seekTo(Source, int64(*WindowStart * 1e6), AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
				Codec = AMediaCodec_createDecoderByType(Mime);
				if (Codec && (AMediaCodec_configure(Codec, Format, nullptr, nullptr, 0) != AMEDIA_OK || AMediaCodec_start(Codec) != AMEDIA_OK))
				{
					AMediaCodec_delete(Codec);
					Codec = nullptr;
					AMediaFormat_delete(Format);
					break;
				}
			}
			AMediaFormat_delete(Format);
		}
	}
	if (Codec)
	{
		bool bInputDone = false, bDone = false;
		int32 Idle = 0;
		while (!bDone && Idle < 400)
		{
			if (WindowStart && (Owner.expired() || Out.size() / 2 >= size_t(SampleRate) * crossfade::PreviewPulse::Seconds)) break;
			// Keep the decoder full, and wait only when it has nothing ready.
			while (!bInputDone)
			{
				const ssize_t Index = AMediaCodec_dequeueInputBuffer(Codec, 0);
				if (Index < 0) break;
				{
					size_t Capacity = 0;
					uint8_t* Buffer = AMediaCodec_getInputBuffer(Codec, Index, &Capacity);
					const ssize_t Size = AMediaExtractor_readSampleData(Source, Buffer, Capacity);
					bInputDone = Size < 0;
					AMediaCodec_queueInputBuffer(Codec, Index, 0, bInputDone ? 0 : Size, FMath::Max<int64_t>(0, AMediaExtractor_getSampleTime(Source)),
						bInputDone ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
					if (!bInputDone) AMediaExtractor_advance(Source);
				}
			}
			AMediaCodecBufferInfo Chunk;
			const ssize_t Index = AMediaCodec_dequeueOutputBuffer(Codec, &Chunk, 5000);
			if (Index >= 0)
			{
				Idle = 0;
				if (WindowStart && Out.empty() && Chunk.size > 0)
					*WindowStart = Chunk.presentationTimeUs * 1e-6;
				size_t Capacity = 0;
				const uint8_t* Data = AMediaCodec_getOutputBuffer(Codec, Index, &Capacity) + Chunk.offset;
				if (Encoding == 4)
				{
					const float* In = reinterpret_cast<const float*>(Data);
					for (int32 F = 0; F + Channels <= Chunk.size / 4; F += Channels)
					{
						int16 Pair[2];
						for (int32 C = 0; C < 2; C++) Pair[C] = int16(FMath::Clamp(In[F + (Channels > 1 ? C : 0)], -1.f, 1.f) * 32767);
						AppendFrame(Out, Pair, 2);
					}
				}
				else
				{
					const int16* In = reinterpret_cast<const int16*>(Data);
					for (int32 F = 0; F + Channels <= Chunk.size / 2; F += Channels) AppendFrame(Out, In + F, Channels);
				}
				bDone = (Chunk.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
				AMediaCodec_releaseOutputBuffer(Codec, Index, false);
				if (Sink && !Sink(Out, SampleRate)) break;
			}
			else if (Index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED)
			{
				AMediaFormat* Format = AMediaCodec_getOutputFormat(Codec);
				AMediaFormat_getInt32(Format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &SampleRate);
				AMediaFormat_getInt32(Format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &Channels);
				AMediaFormat_getInt32(Format, "pcm-encoding", &Encoding);
				AMediaFormat_delete(Format);
			}
			else Idle++;
		}
		AMediaCodec_stop(Codec);
		AMediaCodec_delete(Codec);
		if (!Out.empty()) Error.Empty();
	}
	AMediaExtractor_delete(Source);
	close(File);
	return Error;
}
#else
// Desktop builds are for development. They read 16-bit PCM WAV files only.
FString Decode(const FString& Path, std::vector<int16>& Out, int32& SampleRate,
	double* WindowStart = nullptr, std::weak_ptr<void> Owner = {}, const FSink& Sink = {})
{
	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File, *Path) || File.Num() < 44) return TEXT("Couldn't open that song.");
	const int32 Channels = *reinterpret_cast<const uint16*>(&File[22]);
	SampleRate = *reinterpret_cast<const uint32*>(&File[24]);
	int32 At = 12;
	while (At + 8 < File.Num() && FMemory::Memcmp(&File[At], "data", 4)) At += 8 + *reinterpret_cast<const uint32*>(&File[At + 4]);
	if (At < 0 || At >= File.Num() - 8 || Channels <= 0 || SampleRate <= 0) return TEXT("Invalid WAV file.");
	const int16* In = reinterpret_cast<const int16*>(&File[At + 8]);
	const int64 First = WindowStart ? int64(*WindowStart * SampleRate) : 0;
	int64 Last = (File.Num() - At - 8) / (2 * Channels);
	if (WindowStart) Last = FMath::Min(Last, First + int64(SampleRate) * crossfade::PreviewPulse::Seconds);
	for (int64 I = First; I < Last; ++I)
	{
		if (WindowStart && I % 4096 == 0 && Owner.expired()) break;
		AppendFrame(Out, In + I * Channels, Channels);
		// Take about as long as the headset does.
		if (Sink && Out.size() % size_t(SampleRate) == 0)
		{
			FPlatformProcess::Sleep(0.011f);
			if (!Sink(Out, SampleRate)) break;
		}
	}
	return FString();
}
#endif
}

FCrossfadeAudio::FCrossfadeAudio()
{
	TArray<FString> Files;
	const FString Folder = FPaths::ProjectContentDir() / TEXT("Sfx");
	IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*.wav")), true, false);
	for (const FString& File : Files)
	{
		// make-sfx.py writes 48 kHz mono after a plain 44-byte header.
		TArray<uint8> Data;
		if (!FFileHelper::LoadFileToArray(Data, *(Folder / File)) || Data.Num() <= 44) continue;
		const int16* First = reinterpret_cast<const int16*>(&Data[44]);
		Sounds.Add(FPaths::GetBaseFilename(File), MakeUnique<std::vector<int16>>(First, First + (Data.Num() - 44) / 2));
	}
	UE_LOG(LogCrossfadeAudio, Display, TEXT("Sound effects: %d"), Sounds.Num());
	Open();
}

FCrossfadeAudio::~FCrossfadeAudio() { Close(); }

FString FCrossfadeAudio::MusicFolder()
{
#if PLATFORM_ANDROID
	return GExternalFilePath / TEXT("Music");
#else
	return FPaths::ProjectSavedDir() / TEXT("Music");
#endif
}

bool FCrossfadeAudio::Save(const FString& Path, const std::vector<int16>& Stereo, const std::atomic<bool>& bStop)
{
#if PLATFORM_ANDROID
	// Write beside the real name, so that half a file is never played.
	const std::string Final = TCHAR_TO_UTF8(*Path), Part = Final + ".part";
	mkdir(TCHAR_TO_UTF8(*FPaths::GetPath(Path)), 0775);
	const int File = open(Part.c_str(), O_CREAT | O_TRUNC | O_RDWR, 0664);
	if (File < 0) return false;
	AMediaFormat* Format = AMediaFormat_new();
	AMediaFormat_setString(Format, AMEDIAFORMAT_KEY_MIME, "audio/mp4a-latm");
	AMediaFormat_setInt32(Format, AMEDIAFORMAT_KEY_SAMPLE_RATE, Rate);
	AMediaFormat_setInt32(Format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, 2);
	AMediaFormat_setInt32(Format, AMEDIAFORMAT_KEY_BIT_RATE, 160000);
	AMediaFormat_setInt32(Format, AMEDIAFORMAT_KEY_AAC_PROFILE, 2);
	AMediaCodec* Codec = AMediaCodec_createEncoderByType("audio/mp4a-latm");
	AMediaMuxer* Muxer = AMediaMuxer_new(File, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
	bool bGood = Codec && Muxer && AMediaCodec_configure(Codec, Format, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) == AMEDIA_OK && AMediaCodec_start(Codec) == AMEDIA_OK;
	AMediaFormat_delete(Format);
	bool bSent = false, bDone = false, bMuxing = false;
	size_t At = 0;
	ssize_t Track = -1;
	const double Limit = FPlatformTime::Seconds() + 120;
	while (bGood && !bDone)
	{
		if (bStop || FPlatformTime::Seconds() > Limit) { bGood = false; break; }
		if (!bSent)
			if (const ssize_t Index = AMediaCodec_dequeueInputBuffer(Codec, 2000); Index >= 0)
			{
				size_t Capacity = 0;
				uint8_t* Buffer = AMediaCodec_getInputBuffer(Codec, Index, &Capacity);
				const size_t Count = FMath::Min(Capacity / 4 * 2, Stereo.size() - At);
				FMemory::Memcpy(Buffer, Stereo.data() + At, Count * 2);
				const uint64_t Time = At / 2 * 1000000ull / Rate;
				At += Count;
				bSent = At >= Stereo.size();
				AMediaCodec_queueInputBuffer(Codec, Index, 0, Count * 2, Time, bSent ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
			}
		AMediaCodecBufferInfo Chunk;
		const ssize_t Index = AMediaCodec_dequeueOutputBuffer(Codec, &Chunk, 2000);
		if (Index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED)
		{
			AMediaFormat* Made = AMediaCodec_getOutputFormat(Codec);
			Track = AMediaMuxer_addTrack(Muxer, Made);
			AMediaFormat_delete(Made);
			bGood = bMuxing = Track >= 0 && AMediaMuxer_start(Muxer) == AMEDIA_OK;
		}
		else if (Index >= 0)
		{
			size_t Capacity = 0;
			const uint8_t* Data = AMediaCodec_getOutputBuffer(Codec, Index, &Capacity);
			if (bMuxing && Chunk.size > 0 && !(Chunk.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG))
				bGood = AMediaMuxer_writeSampleData(Muxer, Track, Data, &Chunk) == AMEDIA_OK;
			bDone = (Chunk.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
			AMediaCodec_releaseOutputBuffer(Codec, Index, false);
		}
	}
	if (bMuxing) bGood &= AMediaMuxer_stop(Muxer) == AMEDIA_OK;
	else bGood = false;
	if (Muxer) AMediaMuxer_delete(Muxer);
	if (Codec) { AMediaCodec_stop(Codec); AMediaCodec_delete(Codec); }
	close(File);
	if (bGood) bGood = rename(Part.c_str(), Final.c_str()) == 0;
	else unlink(Part.c_str());
	return bGood;
#else
	TArray<uint8> File;
	const uint32 Bytes = uint32(Stereo.size() * 2), Head[] = { 0x46464952, 36 + Bytes, 0x45564157, 0x20746d66, 16, 0x00020001, uint32(Rate), uint32(Rate * 4), 0x00100004, 0x61746164, Bytes };
	File.Append(reinterpret_cast<const uint8*>(Head), sizeof Head);
	File.Append(reinterpret_cast<const uint8*>(Stereo.data()), Bytes);
	return !bStop && FFileHelper::SaveArrayToFile(File, *Path);
#endif
}

const TSet<FString>& FCrossfadeAudio::Formats()
{
#if PLATFORM_ANDROID
	static const TSet<FString> All = { TEXT("mp3"), TEXT("m4a"), TEXT("mp4"), TEXT("aac"), TEXT("wav"), TEXT("flac"), TEXT("ogg"), TEXT("opus"), TEXT("webm") };
#else
	static const TSet<FString> All = { TEXT("wav") };
#endif
	return All;
}

TArray<FString> FCrossfadeAudio::FindSongs()
{
	TArray<FString> Files;
#if PLATFORM_ANDROID
	mkdir(TCHAR_TO_UTF8(*MusicFolder()), 0775);
	if (DIR* Folder = opendir(TCHAR_TO_UTF8(*MusicFolder())))
	{
		while (const dirent* Entry = readdir(Folder)) Files.Add(UTF8_TO_TCHAR(Entry->d_name));
		closedir(Folder);
	}
#else
	IFileManager::Get().FindFiles(Files, *(MusicFolder() / TEXT("*.wav")), true, false);
#endif
	Files.RemoveAll([&](const FString& F) { return F.StartsWith(TEXT(".")) || !Formats().Contains(FPaths::GetExtension(F).ToLower()); });
	Files.Sort([](const FString& A, const FString& B) { return TitleOf(A) < TitleOf(B); });
	return Files;
}

int64 FCrossfadeAudio::AddedAt(const FString& File)
{
	const FString Path = MusicFolder() / File;
#if PLATFORM_ANDROID
	struct stat Info;
	return stat(TCHAR_TO_UTF8(*Path), &Info) ? 0 : int64(Info.st_mtime);
#else
	return IFileManager::Get().GetTimeStamp(*Path).ToUnixTimestamp();
#endif
}

FString FCrossfadeAudio::TitleOf(const FString& File)
{
	FString Title = FPaths::GetBaseFilename(File);
	auto Cut = [&](const TCHAR* Pattern)
	{
		FRegexMatcher Match(FRegexPattern(Pattern, ERegexPatternFlags::CaseInsensitive), Title);
		if (Match.FindNext()) Title = Title.Left(Match.GetMatchBeginning()) + Title.Mid(Match.GetMatchEnding());
	};
	Cut(TEXT("^YTSave\\.to_YouTube_Media_.{11}_"));
	Cut(TEXT("\\s*\\[[^\\]\\s]{1,64}\\]$")); // The id that a downloaded song is filed under
	Cut(TEXT("_\\d+_\\d+k$"));
	Title = Title.Replace(TEXT("_"), TEXT(" ")).Replace(TEXT("-"), TEXT(" "));
	Cut(TEXT("\\s+(lyrics?|official (music )?(audio|video))$"));
	TArray<FString> Words;
	Title.ParseIntoArrayWS(Words);
	return Words.IsEmpty() ? TEXT("Untitled") : FString::Join(Words, TEXT(" "));
}

static crossfade::Tempo AnalyzeStereo(const std::vector<int16>& PCM, int32 SampleRate)
{
	const size_t Count = PCM.size() / 2;
	std::vector<float> Left(Count), Right(Count);
	for (size_t I = 0; I < Count; I++)
	{
		Left[I] = PCM[I * 2] / 32768.f;
		Right[I] = PCM[I * 2 + 1] / 32768.f;
	}
	return crossfade::AnalyzeTempo({ Left.data(), Right.data() }, Count, SampleRate);
}

namespace
{
// Change this whenever beat detection does, so that songs are heard again.
constexpr uint32 BeatVersion = 0x4a420005;

struct FBeatHead
{
	uint32 Version = BeatVersion;
	int32 SampleRate = 0;
	int64 FileSize = 0, Frames = 0;
	double Bpm = 0, Offset = 0, Swing = 0, Loudness = -70;
};

FString TapFile(const FString& Id) { return FPaths::ProjectSavedDir() / TEXT("Taps") / FString::Printf(TEXT("%08x.txt"), GetTypeHash(Id)); }
FString BeatFile(const FString& Id) { return FPaths::ProjectSavedDir() / TEXT("Beats") / FString::Printf(TEXT("%08x.bin"), GetTypeHash(Id)); }

int64 SizeOf(const FString& Path)
{
#if PLATFORM_ANDROID
	struct stat Info;
	return stat(TCHAR_TO_UTF8(*Path), &Info) == 0 ? int64(Info.st_size) : -1;
#else
	return IFileManager::Get().FileSize(*Path);
#endif
}

template<typename T> void Put(TArray<uint8>& Out, const std::vector<T>& List)
{
	const int64 Count = List.size();
	Out.Append(reinterpret_cast<const uint8*>(&Count), sizeof Count);
	Out.Append(reinterpret_cast<const uint8*>(List.data()), Count * sizeof(T));
}

template<typename T> bool Take(const TArray<uint8>& In, int64& At, std::vector<T>& List)
{
	int64 Count = 0;
	if (At + int64(sizeof Count) > In.Num()) return false;
	FMemory::Memcpy(&Count, &In[At], sizeof Count);
	At += sizeof Count;
	if (Count < 0 || Count > (In.Num() - At) / int64(sizeof(T))) return false;
	List.resize(Count);
	if (Count) FMemory::Memcpy(List.data(), &In[At], Count * sizeof(T));
	At += Count * sizeof(T);
	return true;
}

void SaveBeat(const FCrossfadeTrack& Track, int32 SampleRate, double Loudness)
{
	FBeatHead Head;
	Head.SampleRate = SampleRate;
	Head.FileSize = SizeOf(Track.Path);
	Head.Frames = Track.Samples.size() / 2;
	Head.Bpm = Track.Found.Bpm;
	Head.Offset = Track.Found.Offset;
	Head.Swing = Track.Found.Swing;
	Head.Loudness = Loudness;
	TArray<uint8> Out;
	Out.Append(reinterpret_cast<const uint8*>(&Head), sizeof Head);
	Put(Out, Track.Found.Beats);
	Put(Out, Track.Found.Heard.Flux);
	Put(Out, Track.Found.Heard.Kick);
	Put(Out, Track.Found.Heard.Snare);
	Put(Out, Track.Found.Heard.Level);
	Put(Out, Track.Found.Heard.Voice);
	// Swap the finished file in, so that half of one is never read.
	const FString File = BeatFile(Track.Id), Part = File + TEXT(".part");
	if (FFileHelper::SaveArrayToFile(Out, *Part)) IFileManager::Get().Move(*File, *Part);
}

bool LoadBeat(FCrossfadeTrack& Track, FBeatHead& Head)
{
	TArray<uint8> In;
	if (!FFileHelper::LoadFileToArray(In, *BeatFile(Track.Id), FILEREAD_Silent) || In.Num() < int32(sizeof Head)) return false;
	FMemory::Memcpy(&Head, In.GetData(), sizeof Head);
	if (Head.Version != BeatVersion || Head.FileSize != SizeOf(Track.Path) || Head.Frames <= 0 || Head.SampleRate <= 0) return false;
	crossfade::Tempo& Beat = Track.Found;
	Beat.Bpm = Head.Bpm;
	Beat.Offset = Head.Offset;
	Beat.Swing = Head.Swing;
	Track.Gain = float(crossfade::LevelGain(Head.Loudness));
	int64 At = sizeof Head;
	return Take(In, At, Beat.Beats) && Take(In, At, Beat.Heard.Flux) && Take(In, At, Beat.Heard.Kick) && Take(In, At, Beat.Heard.Snare) && Take(In, At, Beat.Heard.Level) && Take(In, At, Beat.Heard.Voice);
}

/** Use the beats the player has tapped for this song, if any. */
void UseTaps(FCrossfadeTrack& Track)
{
	Track.Beat = Track.Found;
	TArray<FString> Lines;
	std::vector<double> Taps;
	if (FFileHelper::LoadFileToStringArray(Lines, *Track.TapFile()))
		for (const FString& Line : Lines) if (Line.IsNumeric()) Taps.push_back(FCString::Atod(*Line));
	if (Taps.size()) Track.Beat = crossfade::TapBeats(Track.Found, Taps, Track.Duration).Beat;
}

void FindMusic(FCrossfadeTrack& Track)
{
	Track.Music = crossfade::FindMusic(Track.Found, Track.Duration);
	if (Track.Music.From > 0 || Track.Music.To < Track.Duration)
		UE_LOG(LogCrossfadeAudio, Display, TEXT("The music in '%s' runs from %.1f to %.1f of %.1f s"), *Track.Title, Track.Music.From, Track.Music.To, Track.Duration);
}

/** Decode a song whose length is known, letting it play as soon as its start is ready. */
void DecodeBehind(std::shared_ptr<FCrossfadeTrack> Track, int32 UsualRate)
{
#if PLATFORM_ANDROID
	setpriority(PRIO_PROCESS, 0, 8);
#endif
	const double Start = FPlatformTime::Seconds();
	const int64 Frames = Track->Samples.size() / 2;
	std::vector<int16> Source;
	Source.reserve(size_t(double(Frames) * UsualRate / FCrossfadeAudio::Rate + UsualRate) * 2);
	std::unique_ptr<FResampler> Resampler;
	int32 Rate = 0;
	size_t Seen = 0;
	double Held = 0;
	auto Advance = [&](const std::vector<int16>& Sound, bool bAll)
	{
		if (!Resampler) Resampler = std::make_unique<FResampler>(Rate, FCrossfadeAudio::Rate);
		const int64 First = Track->Ready, Last = FMath::Min(Frames, Resampler->Length(Sound.size() / 2, bAll));
		if (Last > First) { Resampler->Run(Sound, Track->Samples, First, Last); Track->Ready = Last; }
		Seen = Sound.size();
	};
	const FString Error = Decode(Track->Path, Source, Rate, nullptr, {}, [&](const std::vector<int16>& Sound, int32 Now)
	{
		Rate = Now;
		// Once nothing else holds the song, nobody is waiting for the rest.
		if (Track.use_count() == 1 || IsEngineExitRequested()) return false;
		if (Sound.size() - Seen >= size_t(Now) / 2) Advance(Sound, false);
		if (Track->bHold && double(Track->Ready) / FCrossfadeAudio::Rate > Track->Music.From + 15)
		{
			const double Began = FPlatformTime::Seconds();
			while (Track->bHold && Track.use_count() > 1 && !IsEngineExitRequested()) FPlatformProcess::Sleep(0.02f);
			Held += FPlatformTime::Seconds() - Began;
		}
		return true;
	});
	if (Track.use_count() == 1) return;
	if (Error.IsEmpty() && Rate) Advance(Source, true);
	UE_LOG(LogCrossfadeAudio, Display, TEXT("Decoded '%s' in the background: %.1f of %.1f s in %.1f s, %.1f of them waiting"), *Track->Title, double(Track->Ready) / FCrossfadeAudio::Rate, Track->Duration, FPlatformTime::Seconds() - Start, Held);
#if !UE_BUILD_SHIPPING && !PLATFORM_ANDROID
	// Pretend to be a long song on a slow headset.
	float Late = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("CrossfadeLateDecode="), Late)) FPlatformProcess::Sleep(Late);
#endif
	Track->bWhole = true;
}
}

bool FCrossfadeAudio::IsKnown(const FString& Id)
{
	FBeatHead Head;
	TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*BeatFile(Id)));
	return File && File->Read(reinterpret_cast<uint8*>(&Head), sizeof Head) && Head.Version == BeatVersion && Head.FileSize == SizeOf(MusicFolder() / Id);
}

float FCrossfadeAudio::GainOf(const FString& Id)
{
	FBeatHead Head;
	TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*BeatFile(Id)));
	return File && File->Read(reinterpret_cast<uint8*>(&Head), sizeof Head) && Head.Version == BeatVersion ? float(crossfade::LevelGain(Head.Loudness)) : 1;
}

void FCrossfadeAudio::Forget(const FString& Id)
{
	IFileManager::Get().Delete(*BeatFile(Id), false, false, true);
	IFileManager::Get().Delete(*TapFile(Id), false, false, true);
}

std::shared_ptr<FCrossfadeTrack> FCrossfadeAudio::Load(const FString& Path, std::atomic<EStage>& Stage, std::shared_ptr<std::atomic<bool>> Stop)
{
	auto Track = std::make_shared<FCrossfadeTrack>();
	Track->Path = Path;
	Track->Id = FPaths::GetCleanFilename(Path);
	Track->Title = TitleOf(Track->Id);
	Track->SampleRate = Rate;
	const double Start = FPlatformTime::Seconds();
	FBeatHead Head;
	if (LoadBeat(*Track, Head))
	{
		Stage.store(EStage::Prepare);
		Track->Duration = double(Head.Frames) / Rate;
		Track->Samples.resize(Head.Frames * 2);
		UseTaps(*Track);
		FindMusic(*Track);
		Async(EAsyncExecution::Thread, [Track, Usual = Head.SampleRate] { DecodeBehind(Track, Usual); });
		while (!Track->bWhole && Track->Ready < Rate) FPlatformProcess::Sleep(0.005f);
		if (Track->Ready > 0)
		{
			UE_LOG(LogCrossfadeAudio, Display, TEXT("Loaded '%s' again in %.2f s: %.1f s, %.2f BPM, %d beats"), *Track->Title, FPlatformTime::Seconds() - Start, Track->Duration, Track->Beat.Bpm, int32(Track->Beat.Beats.size()));
			return Track;
		}
		// Something is wrong with it, so start over and say what.
		auto Again = std::make_shared<FCrossfadeTrack>();
		Again->Path = Track->Path;
		Again->Id = Track->Id;
		Again->Title = Track->Title;
		Track = Again;
		Stage.store(EStage::Decode);
	}
	int32 SampleRate = 44100;
	std::vector<int16> Source;
	Track->Error = Decode(Path, Source, SampleRate, nullptr, {}, [&](const std::vector<int16>&, int32) { return !Stop || !*Stop; });
	if (Stop && *Stop) Track->Error = TEXT("Stopped.");
	if (!Track->Error.IsEmpty()) return Track;
	const int64 Count = Source.size() / 2;
	Track->Duration = double(Count) / SampleRate;
	if (Track->Duration < 5)
	{
		Track->Error = TEXT("Songs must be at least five seconds long.");
		return Track;
	}
	Stage.store(EStage::Analyze);
	const double Decoded = FPlatformTime::Seconds();
	// Convert the sound while finding the beat.
	TFuture<void> Converted = Async(EAsyncExecution::Thread, [&]
	{
		const FResampler Resampler(SampleRate, Rate);
		Track->Samples.resize(Resampler.Length(Count, true) * 2);
		Resampler.Run(Source, Track->Samples, 0, Track->Samples.size() / 2);
	});
	Track->Found = AnalyzeStereo(Source, SampleRate);
	Stage.store(EStage::Prepare);
	Converted.Wait();
	Track->SetWhole();
	UseTaps(*Track);
	FindMusic(*Track);
	const double Loudness = crossfade::Loudness(Source, SampleRate);
	Track->Gain = float(crossfade::LevelGain(Loudness));
	SaveBeat(*Track, SampleRate, Loudness);
	UE_LOG(LogCrossfadeAudio, Display, TEXT("Loaded '%s': %.1f s, %.1f LUFS, %d Hz, %.2f BPM, swing %.2f, %d beats (decode %.1f s, beats %.1f s)"),
		*Track->Title, Track->Duration, Loudness, SampleRate, Track->Beat.Bpm, Track->Beat.Swing, int32(Track->Beat.Beats.size()), Decoded - Start, FPlatformTime::Seconds() - Decoded);
	return Track;
}

FString FCrossfadeTrack::TapFile() const { return ::TapFile(Id); }

crossfade::Tapped::EResult FCrossfadeTrack::Tap(const std::vector<double>& Taps)
{
	if (Taps.empty())
	{
		Beat = Found;
		IFileManager::Get().Delete(*TapFile(), false, false, true);
		return crossfade::Tapped::Same;
	}
	const crossfade::Tapped Made = crossfade::TapBeats(Found, Taps, Duration);
	if (Made.Result == crossfade::Tapped::Unclear) return Made.Result;
	const double Was = Beat.Bpm;
	Beat = Made.Beat;
	FString Text;
	for (double Time : Taps) Text += FString::Printf(TEXT("%.3f\n"), Time);
	FFileHelper::SaveStringToFile(Text, *TapFile());
	UE_LOG(LogCrossfadeAudio, Display, TEXT("Tapped the beat of '%s': result %d, %.2f BPM, was %.2f"), *Title, int32(Made.Result), Beat.Bpm, Was);
	return Made.Result;
}

std::shared_ptr<FCrossfadeTrack> FCrossfadeAudio::Training()
{
	auto Track = std::make_shared<FCrossfadeTrack>();
	Track->Id = TrainingId;
	Track->Title = TEXT("Pulse training");
	Track->Duration = 60;
	Track->Music = { 0, 60 };
	Track->Samples.resize(Rate * 60 * 2);
	FRandomStream Random(3);
	for (int32 Beat = 0; Beat < 120; Beat++)
	{
		Track->Beat.Beats.push_back(Beat / 2.0);
		const float Level = Beat % 4 ? 0.27f : 0.55f;
		for (int32 I = 0; I < Rate / 20; I++)
		{
			const float T = float(I) / Rate;
			const float V = Level * FMath::Exp(-T * 90) * (0.7f * FMath::Sin(2 * Pi * 2400 * T) + 0.3f * Random.FRandRange(-1.f, 1.f));
			const int32 At = (Beat * Rate / 2 + I) * 2;
			Track->Samples[At] = Track->Samples[At + 1] = int16(V * 32767);
		}
	}
	Track->SetWhole();
	return Track;
}

double FCrossfadeAudio::HostNow()
{
#if PLATFORM_ANDROID
	timespec Now;
	clock_gettime(CLOCK_MONOTONIC, &Now);
	return Now.tv_sec + Now.tv_nsec * 1e-9;
#else
	// Keep the silent desktop mix on the simulation clock during offline capture.
	return FApp::UseFixedTimeStep() ? FApp::GetCurrentTime() : FPlatformTime::Seconds();
#endif
}

struct FCrossfadeAudio::FPreview
{
	FString Path;
	double Started = HostNow(), Next = 0, Last = -1;
	explicit FPreview(const FString& File) : Path(File) {}
	crossfade::PreviewPulse Spectrum;
	bool Pending = false;
};

double FCrossfadeAudio::PreviewTime()
{
	if (!PreviewState) return -1;
#if PLATFORM_ANDROID
	JNIEnv* Env = AndroidJavaEnv::GetJavaEnv();
	jobject Activity = AndroidJavaEnv::GetGameActivityThis();
	if (!Env || !Activity) return -1;
	static jmethodID Clock = [Env, Activity]() {
		FScopedJavaObject<jclass> Class(Env->GetObjectClass(Activity));
		auto Method = Env->GetMethodID(*Class, "AndroidThunkJava_CrossfadePreviewMs", "()J");
		if (!Method) Env->ExceptionClear();
		return Method;
	}();
	if (!Clock) return -1;
	return Env->CallLongMethod(Activity, Clock) * .001;
#else
	return HostNow() - PreviewState->Started;
#endif
}

void FCrossfadeAudio::HushPreview(const std::vector<crossfade::Span>& Times)
{
	const double Time = Times.empty() ? -1 : PreviewTime();
	bool bHush = false;
	// The preview's clock is only read a few times a second, so allow for that.
	if (Time >= 0) for (const crossfade::Span& Each : Times) bHush |= Time > Each.Start - 0.12 && Time < Each.End + 0.12;
	if (bHush == bHushed) return;
	bHushed = bHush;
	Preview({}, true);
}

bool FCrossfadeAudio::PreviewSpectrum(float (&Bands)[16])
{
	std::fill_n(Bands, 16, 0.f);
	if (!PreviewState || Volume.load() <= 0 || bHushed) return false;
	const double Time = PreviewTime();
	if (Time < 0) return false;
	// Android reopens at zero after a pause. Invalidate any worker for the old playhead.
	if (Time + .5 < PreviewState->Last)
		PreviewState = std::make_shared<FPreview>(PreviewState->Path);
	auto& State = *PreviewState;
	State.Last = Time;
	if (!State.Pending && Time >= State.Next)
	{
		State.Pending = true;
		std::weak_ptr<FPreview> Owner = PreviewState;
		Async(EAsyncExecution::ThreadPool, [Owner, Path = State.Path, Time]() {
			if (Owner.expired()) return;
			int32 RateHz = 44100;
			std::vector<int16> PCM;
			// Decode ahead while the last window is still valid. Start a little
			// behind the playhead so the first audible frame has a full analysis window.
			double Start = FMath::Max(0., Time - .5);
			Decode(Path, PCM, RateHz, &Start, Owner);
			if (Owner.expired()) return;
			crossfade::PreviewPulse Pulse;
			Pulse.Analyze(PCM, RateHz, Start, [&Owner] { return Owner.expired(); });
			if (Owner.expired()) return;
			const bool More = RateHz > 0 && PCM.size() / 2 >= size_t(RateHz) * crossfade::PreviewPulse::Seconds;
			AsyncTask(ENamedThreads::GameThread, [Owner, Pulse = MoveTemp(Pulse), More]() mutable {
				if (auto Target = Owner.lock())
				{
					Target->Pending = false;
					Target->Next = More ? FMath::Max(Target->Last + 1., Pulse.End - 3.) : DBL_MAX;
					if (!Pulse.Frames.empty()) Target->Spectrum = MoveTemp(Pulse);
				}
			});
		});
	}
	return State.Spectrum.Read(Time, Bands);
}

void FCrossfadeAudio::Preview(const FString& Path, bool bVolumeOnly, float Gain)
{
	if (!bVolumeOnly) { bHushed = false; PreviewGain = Gain; }
	if (!bVolumeOnly)
		PreviewState = Path.IsEmpty() ? nullptr : std::make_shared<FPreview>(Path);
#if PLATFORM_ANDROID
	JNIEnv* Env = AndroidJavaEnv::GetJavaEnv();
	jobject Activity = AndroidJavaEnv::GetGameActivityThis();
	if (!Env || !Activity) return;
	FScopedJavaObject<jclass> Class(Env->GetObjectClass(Activity));
	jmethodID Method = Env->GetMethodID(*Class, "AndroidThunkJava_CrossfadePreview", "(Ljava/lang/String;FF)V");
	if (!Method) { Env->ExceptionClear(); return; }
	auto Name = FJavaHelper::ToJavaString(Env, Path);
	Env->CallVoidMethod(Activity, Method, bVolumeOnly ? nullptr : *Name, bHushed ? 0. : double(Volume.load() * FMath::Min(1.f, PreviewGain)), double(FMath::Max(0.f, 20 * FMath::LogX(10.f, FMath::Max(PreviewGain, .01f)))));
#endif
}

void FCrossfadeAudio::Play(std::shared_ptr<FCrossfadeTrack> Track, double Position, bool bFades)
{
	std::lock_guard<std::mutex> Guard(Lock);
	Song = Track;
	bFade = bFades;
	Limit = {};
	Swept.Reset();
	NextSweep = {};
	// Lead in with a little silence so that the first sound is never clipped.
	NextFrame = int64((Position - 0.085) * Rate);
	Resting = Position - 0.085;
	bAnchored = false;
}

void FCrossfadeAudio::SetClicks(std::vector<double> Times)
{
	std::lock_guard<std::mutex> Guard(Lock);
	Clicks = MoveTemp(Times);
}

void FCrossfadeAudio::Stop()
{
	const double Heard = SongTimeAt(HostNow());
	std::lock_guard<std::mutex> Guard(Lock);
	Resting = Heard;
	Song.reset();
	bAnchored = false;
}

void FCrossfadeAudio::Render(int16* Out, int32 Frames, int64 FirstFrame)
{
	static thread_local std::vector<float> Mix;
	Mix.assign(size_t(Frames) * 2, 0.f);
	std::lock_guard<std::mutex> Guard(Lock);
	const float SongGain = Volume, SoundGain = Volume * Effects;
	if (Song)
	{
		if (!bAnchored)
		{
			SongOrigin = FirstFrame - NextFrame;
			bAnchored = true;
			Skips = 0;
		}
		else if (FirstFrame - NextFrame != SongOrigin)
		{
			// The output lost or repeated some sound. Follow it, or every later block is off.
			SongOrigin = FirstFrame - NextFrame;
			Skips++;
		}
		const int64 Count = Song->Ready;
		// Only what has been left out needs a fade. A song's own beginning and end stay as they are.
		const double Starts = bFade && Song->Music.From > 0 ? Song->Music.From : -1e9, Ends = bFade && Song->Music.To < Song->Duration - .01 ? Song->Music.To : 1e9;
		auto Level = [&](int64 Frame)
		{
			const double Time = double(Frame) / Rate;
			return float(FMath::Square(FMath::Clamp(1 - (Starts - Time) / FCrossfadeTrack::FadeIn, 0., 1.)) * FMath::Clamp((Ends - Time) / 1.2, 0., 1.));
		};
		const float Before = Level(NextFrame), Step = (Level(NextFrame + Frames) - Before) / FMath::Max(1, Frames);
		if (Clicks.size())
		{
			constexpr int64 Length = Rate / 25;
			auto Each = std::lower_bound(Clicks.begin(), Clicks.end(), double(NextFrame - Length) / Rate);
			for (; Each != Clicks.end() && *Each * Rate < NextFrame + Frames; ++Each)
			{
				const int64 First = int64(*Each * Rate);
				for (int64 I = FMath::Max<int64>(0, First - NextFrame); I < Frames && NextFrame + I < First + Length; I++)
				{
					const float T = float(NextFrame + I - First) / Rate;
					const float V = (9000 * SongGain * FMath::Exp(-T * 110) * FMath::Sin(2 * Pi * 1900 * T));
					Mix[I * 2] = Mix[I * 2 + 1] = V;
				}
			}
		}
		for (int32 I = 0; I < Frames; I++, NextFrame++)
		{
			// Dips within 3 ms and swells back over a tenth of a second.
			if (DuckWait > 0 && --DuckWait == 0) Ducked = FMath::Max(Ducked, DuckNext);
			DuckNow += (Ducked - DuckNow) * (Ducked > DuckNow ? .007f : .0006f);
			Ducked *= .9995f;
			float Even = Song->Gain;
			if (Even > 1)
			{
				const int64 Soon = NextFrame + crossfade::Limiter::Ahead;
				const int32 Peak = Soon >= 0 && Soon < Count ? FMath::Max(FMath::Abs(int32(Song->Samples[Soon * 2])), FMath::Abs(int32(Song->Samples[Soon * 2 + 1]))) : 0;
				Even *= Limit.Next(Peak * Even / 32768);
			}
			if (NextSweep.Wait > 0 && --NextSweep.Wait == 0) Swept.Go(Rate, NextSweep.Strength, NextSweep.Way, NextSweep.Send, NextSweep.Echo);
			float V[2] = {};
			if (NextFrame >= 0 && NextFrame < Count)
				for (int32 C = 0; C < 2; C++) V[C] = Song->Samples[NextFrame * 2 + C] * SongGain * Even * (1 - DuckNow) * (Before + Step * I);
			Swept.Next(V);
			for (int32 C = 0; C < 2; C++) Mix[I * 2 + C] += V[C];
		}
	}
	const float TuneStart = TuneNow, TuneStep = bTune ? 0 : 1 / (.4f * Rate);
	TuneNow = FMath::Max(0.f, TuneNow - TuneStep * Frames);
	for (FVoice& Voice : Voices)
	{
		if (!Voice.Sound) continue;
		if (Voice.bTune && TuneStart <= 0) { Voice = {}; continue; }
		const std::vector<int16>& From = *Voice.Sound;
		const int32 First = int32(FMath::Min<int64>(Voice.Wait, Frames));
		Voice.Wait -= First;
		for (int32 I = First; I < Frames && Voice.At + 1 < From.size(); I++, Voice.At += Voice.Pitch)
		{
			const size_t K = size_t(Voice.At);
			const float V = FMath::Lerp(float(From[K]), float(From[K + 1]), float(Voice.At - K)) * SoundGain * (Voice.bTune ? FMath::Max(0.f, TuneStart - TuneStep * I) : 1);
			for (int32 C = 0; C < 2; C++) Mix[I * 2 + C] += V * Voice.Gain[C];
		}
		if (Voice.At + 1 >= From.size()) Voice.Sound = nullptr;
	}
	if (const auto* Loop = Sounds.Find(TEXT("Trail")); Loop && (HumLevel > 0 || HumNow > 0.001f))
		for (int32 I = 0; I < Frames; I++)
		{
			HumNow += (HumLevel - HumNow) * 0.001f;
			const float V = (**Loop)[HumAt++ % (*Loop)->size()] * HumNow * SoundGain;
			for (int32 C = 0; C < 2; C++) Mix[I * 2 + C] += V;
		}
	// Round off the loudest peaks. Clipping them flat would crackle, and swallow the hits.
	for (int32 I = 0; I < Frames * 2; I++)
	{
		const float V = Mix[I] / 32768, Size = FMath::Abs(V);
		constexpr float Knee = .8f;
		Out[I] = int16(32767 * (Size <= Knee ? V : FMath::Sign(V) * (Knee + (1 - Knee) * FMath::Tanh((Size - Knee) / (1 - Knee)))));
	}
}

int64 FCrossfadeAudio::Until(double Beat) const
{
	if (Beat < 0 || !Song) return 0;
	// Never long: only a cut's few hundredths of a second.
	const int64 Wait = int64(Beat * Rate) - NextFrame;
	return Wait > 0 && Wait < Rate / 4 ? Wait : 0;
}

void FCrossfadeAudio::Duck(float Depth, double Beat)
{
	std::lock_guard<std::mutex> Guard(Lock);
	DuckNext = FMath::Max(DuckWait > 0 ? DuckNext : 0, Depth);
	DuckWait = FMath::Max<int64>(1, Until(Beat));
}

void FCrossfadeAudio::Cue(const TCHAR* Name, float Gain, double From, float Pan, float Pitch, double Beat)
{
	const auto* Found = Sounds.Find(Name);
	UE_LOG(LogCrossfadeAudio, Verbose, TEXT("Sound %s%s"), Name, Found ? TEXT("") : TEXT(" is missing"));
	if (!Found) return;
	std::lock_guard<std::mutex> Guard(Lock);
	Voices[NextVoice++ % UE_ARRAY_COUNT(Voices)] = { Found->Get(), FMath::Max(0.0, From) * Rate, { Gain * FMath::Min(1.f, 1 - Pan), Gain * FMath::Min(1.f, 1 + Pan) }, Pitch, Until(Beat) };
}

void FCrossfadeAudio::Filter(float Strength, float Way, float Send, double Echo, double Beat)
{
	// Quieter sound effects mean a gentler filter.
	Strength *= FMath::Min(1.f, Effects / .8f);
	if (Strength <= 0) return;
	UE_LOG(LogCrossfadeAudio, Verbose, TEXT("Filter %.2f, way %.1f, echo %.2f every %.3f s, for %.3f s"), Strength, Way, Send, Echo, Beat);
	std::lock_guard<std::mutex> Guard(Lock);
	// Both of a pair share one, which is stronger.
	const bool bShared = NextSweep.Wait > 0;
	NextSweep = { bShared ? FMath::Max(Strength, NextSweep.Strength) : Strength, bShared && Way != NextSweep.Way ? 0 : Way, bShared ? FMath::Max(Send, NextSweep.Send) : Send, Echo, FMath::Max<int64>(1, Until(Beat)) };
}

void FCrossfadeAudio::Tune(const TCHAR* Name, float Gain)
{
	const auto* Left = Sounds.Find(FString(Name) + TEXT("L"));
	const auto* Right = Sounds.Find(FString(Name) + TEXT("R"));
	if (!Left || !Right) { UE_LOG(LogCrossfadeAudio, Warning, TEXT("Tune %s is missing"), Name); return; }
	std::lock_guard<std::mutex> Guard(Lock);
	for (FVoice& Each : Voices) if (Each.bTune) Each = {};
	for (int32 C = 0; C < 2; C++) Voices[NextVoice++ % UE_ARRAY_COUNT(Voices)] = { (C ? Right : Left)->Get(), 0, { C ? 0 : Gain, C ? Gain : 0 }, 1, 0, true };
	TuneNow = 1;
	bTune = true;
}

std::shared_ptr<FCrossfadeTrack> FCrossfadeTrack::Slowed(double Factor) const
{
	auto Out = std::make_shared<FCrossfadeTrack>();
	Out->Id = Id;
	Out->Title = Title;
	Out->Path = Path;
	Out->SampleRate = SampleRate;
	Out->Duration = Duration * Factor;
	Out->Gain = Gain;
	Out->Music = { Music.From * Factor, Music.To * Factor };
	Out->Beat.Bpm = Beat.Bpm / Factor;
	for (const double Time : Beat.Beats) Out->Beat.Beats.push_back(Time * Factor);
	const double Start = FPlatformTime::Seconds();
	Out->Samples = crossfade::Stretch(Samples, Factor);
	Out->SetWhole();
	UE_LOG(LogCrossfadeAudio, Display, TEXT("Slowed '%s' %.2f times in %.1f s"), *Title, Factor, FPlatformTime::Seconds() - Start);
	return Out;
}

double FCrossfadeAudio::SongTimeAt(double HostTime)
{
	if (!bAnchored || !bClock) return Resting;
	return HostTime + ClockOffset - double(SongOrigin) / Rate;
}

#if PLATFORM_ANDROID
void FCrossfadeAudio::Open()
{
	AAudioStreamBuilder* Builder = nullptr;
	if (AAudio_createStreamBuilder(&Builder) != AAUDIO_OK) return;
	AAudioStreamBuilder_setDirection(Builder, AAUDIO_DIRECTION_OUTPUT);
	AAudioStreamBuilder_setPerformanceMode(Builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
	AAudioStreamBuilder_setSharingMode(Builder, AAUDIO_SHARING_MODE_SHARED);
	AAudioStreamBuilder_setFormat(Builder, AAUDIO_FORMAT_PCM_I16);
	AAudioStreamBuilder_setChannelCount(Builder, 2);
	AAudioStreamBuilder_setSampleRate(Builder, Rate);
	AAudioStreamBuilder_setDataCallback(Builder, [](AAudioStream* S, void* Self, void* Data, int32_t Frames) -> aaudio_data_callback_result_t
	{
		static_cast<FCrossfadeAudio*>(Self)->Render(static_cast<int16*>(Data), Frames, AAudioStream_getFramesWritten(S));
		return AAUDIO_CALLBACK_RESULT_CONTINUE;
	}, this);
	AAudioStreamBuilder_setErrorCallback(Builder, [](AAudioStream*, void* Self, aaudio_result_t) { static_cast<FCrossfadeAudio*>(Self)->bLost = true; }, this);
	AAudioStream* Opened = nullptr;
	const aaudio_result_t Result = AAudioStreamBuilder_openStream(Builder, &Opened);
	AAudioStreamBuilder_delete(Builder);
	if (Result != AAUDIO_OK)
	{
		UE_LOG(LogCrossfadeAudio, Error, TEXT("Audio output failed: %s"), UTF8_TO_TCHAR(AAudio_convertResultToText(Result)));
		bLost = true;
		return;
	}
	Stream = Opened;
	AAudioStream_setBufferSizeInFrames(Opened, AAudioStream_getFramesPerBurst(Opened) * 3);
	AAudioStream_requestStart(Opened);
}

void FCrossfadeAudio::Close()
{
	if (Stream) AAudioStream_close(static_cast<AAudioStream*>(Stream));
	Stream = nullptr;
	bClock = false;
}

void FCrossfadeAudio::Tick()
{
	const double Now = HostNow();
	if (bLost && Now > RetryAt)
	{
		// The output changed, for example to Bluetooth. Carry on from the same spot.
		RetryAt = Now + 1;
		const double Heard = SongTimeAt(Now);
		Close();
		bLost = false;
		{
			std::lock_guard<std::mutex> Guard(Lock);
			if (Song) { NextFrame = int64(Heard * Rate); Resting = Heard; }
			bAnchored = false;
		}
		Open();
	}
	if (!Stream) return;
	AAudioStream* S = static_cast<AAudioStream*>(Stream);
	int64_t Frame = 0, Nanos = 0;
	double Offset;
	const bool bExact = AAudioStream_getTimestamp(S, CLOCK_MONOTONIC, &Frame, &Nanos) == AAUDIO_OK && Frame > 0;
	if (bExact) Offset = double(Frame) / Rate - Nanos * 1e-9;
	else if (!bClock) Offset = double(AAudioStream_getFramesWritten(S) - AAudioStream_getBufferSizeInFrames(S)) / Rate - Now;
	else return;
	// Timestamps jitter by a fraction of a millisecond. Follow them gently, but jump if the stream stalled.
	ClockOffset = bClock && FMath::Abs(Offset - ClockOffset) < 0.02 ? ClockOffset + 0.05 * (Offset - ClockOffset) : Offset;
	bClock = true;
	Latency = double(AAudioStream_getFramesWritten(S)) / Rate - (Now + ClockOffset);
}
#else
void FCrossfadeAudio::Open() {}
void FCrossfadeAudio::Close() {}
void FCrossfadeAudio::Tick()
{
	// Silent desktop clock for development.
	static double Started = HostNow();
	const int64 Frame = int64((HostNow() - Started) * Rate);
	static int64 Written = 0;
	int16 Buffer[256];
	while (Written < Frame) { Render(Buffer, 128, Written); Written += 128; }
	ClockOffset = -Started;
	bClock = true;
}
#endif
