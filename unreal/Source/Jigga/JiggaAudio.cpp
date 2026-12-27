#include "JiggaAudio.h"
#include "Async/Async.h"
#include "Core/PreviewPulse.h"
#include "Core/JiggaStage.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Internationalization/Regex.h"

#if PLATFORM_ANDROID
#include "Android/AndroidJavaEnv.h"
#include <aaudio/AAudio.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
extern FString GExternalFilePath;
#endif

DEFINE_LOG_CATEGORY_STATIC(LogJiggaAudio, Log, All);

namespace
{
constexpr double Pi = 3.14159265358979323846;

/** Windowed-sinc resampling, to keep high frequencies clean at 44.1 → 48 kHz. */
void Resample(std::vector<int16>& Samples, int32 From, int32 To)
{
	if (From == To || Samples.empty()) return;
	constexpr int32 Taps = 24, Phases = 512;
	const double Cutoff = FMath::Min(1.0, double(To) / From) * 0.96;
	std::vector<float> Table((Phases + 1) * Taps);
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
	const int64 Count = Samples.size() / 2, OutCount = Count * To / From;
	std::vector<int16> Out(OutCount * 2);
	for (int64 I = 0; I < OutCount; I++)
	{
		const double At = double(I) * From / To;
		const int64 Base = int64(At);
		const float* Kernel = &Table[FMath::RoundToInt((At - Base) * Phases) * Taps];
		float L = 0, R = 0;
		for (int32 T = 0; T < Taps; T++)
		{
			const int64 S = Base + T - Taps / 2 + 1;
			if (S < 0 || S >= Count) continue;
			L += Samples[S * 2] * Kernel[T];
			R += Samples[S * 2 + 1] * Kernel[T];
		}
		Out[I * 2] = int16(FMath::Clamp(L, -32768.f, 32767.f));
		Out[I * 2 + 1] = int16(FMath::Clamp(R, -32768.f, 32767.f));
	}
	Samples = MoveTemp(Out);
}

void AppendFrame(std::vector<int16>& Out, const int16* In, int32 Channels)
{
	Out.push_back(In[0]);
	Out.push_back(In[Channels > 1 ? 1 : 0]);
}

#if PLATFORM_ANDROID
FString Decode(const FString& Path, std::vector<int16>& Out, int32& SampleRate,
	double* WindowStart = nullptr, std::weak_ptr<void> Owner = {})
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
			if (WindowStart && (Owner.expired() || Out.size() >= size_t(SampleRate) * 40)) break;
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
FString Decode(const FString& Path, std::vector<int16>& Out, int32& SampleRate)
{
	TArray<uint8> File;
	if (!FFileHelper::LoadFileToArray(File, *Path) || File.Num() < 44) return TEXT("Couldn't open that song.");
	const int32 Channels = *reinterpret_cast<const uint16*>(&File[22]);
	SampleRate = *reinterpret_cast<const uint32*>(&File[24]);
	int32 At = 12;
	while (At + 8 < File.Num() && FMemory::Memcmp(&File[At], "data", 4)) At += 8 + *reinterpret_cast<const uint32*>(&File[At + 4]);
	const int16* In = reinterpret_cast<const int16*>(&File[At + 8]);
	for (int32 I = 0; I + Channels <= (File.Num() - At - 8) / 2; I += Channels) AppendFrame(Out, In + I, Channels);
	return FString();
}
#endif
}

FJiggaAudio::FJiggaAudio()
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
	UE_LOG(LogJiggaAudio, Display, TEXT("Sound effects: %d"), Sounds.Num());
	Open();
}

FJiggaAudio::~FJiggaAudio() { Close(); }

FString FJiggaAudio::MusicFolder()
{
#if PLATFORM_ANDROID
	return GExternalFilePath / TEXT("Music");
#else
	return FPaths::ProjectSavedDir() / TEXT("Music");
#endif
}

TArray<FString> FJiggaAudio::FindSongs()
{
	TArray<FString> Files;
#if PLATFORM_ANDROID
	mkdir(TCHAR_TO_UTF8(*MusicFolder()), 0775);
	if (DIR* Folder = opendir(TCHAR_TO_UTF8(*MusicFolder())))
	{
		while (const dirent* Entry = readdir(Folder)) Files.Add(UTF8_TO_TCHAR(Entry->d_name));
		closedir(Folder);
	}
	const TSet<FString> Formats = { TEXT("mp3"), TEXT("m4a"), TEXT("mp4"), TEXT("aac"), TEXT("wav"), TEXT("flac"), TEXT("ogg"), TEXT("opus"), TEXT("webm") };
#else
	IFileManager::Get().FindFiles(Files, *(MusicFolder() / TEXT("*.wav")), true, false);
	const TSet<FString> Formats = { TEXT("wav") };
#endif
	Files.RemoveAll([&](const FString& F) { return F.StartsWith(TEXT(".")) || !Formats.Contains(FPaths::GetExtension(F).ToLower()); });
	Files.Sort([](const FString& A, const FString& B) { return TitleOf(A) < TitleOf(B); });
	return Files;
}

FString FJiggaAudio::TitleOf(const FString& File)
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

static jigga::Tempo AnalyzeStereo(const std::vector<int16>& PCM, int32 SampleRate)
{
	const size_t Count = PCM.size() / 2;
	std::vector<float> Left(Count), Right(Count);
	for (size_t I = 0; I < Count; I++)
	{
		Left[I] = PCM[I * 2] / 32768.f;
		Right[I] = PCM[I * 2 + 1] / 32768.f;
	}
	return jigga::AnalyzeTempo({ Left.data(), Right.data() }, Count, SampleRate);
}

std::shared_ptr<FJiggaTrack> FJiggaAudio::Load(const FString& Path, std::atomic<EStage>& Stage)
{
	auto Track = std::make_shared<FJiggaTrack>();
	Track->Path = Path;
	Track->Id = FPaths::GetCleanFilename(Path);
	Track->Title = TitleOf(Track->Id);
	const double Start = FPlatformTime::Seconds();
	int32 SampleRate = 44100;
	Track->Error = Decode(Path, Track->Samples, SampleRate);
	if (!Track->Error.IsEmpty()) return Track;
	const size_t Count = Track->Samples.size() / 2;
	Track->Duration = double(Count) / SampleRate;
	if (Track->Duration < 5)
	{
		Track->Error = TEXT("Songs must be at least five seconds long.");
		return Track;
	}
	Stage.store(EStage::Analyze);
	const double Decoded = FPlatformTime::Seconds();
	Track->Beat = AnalyzeStereo(Track->Samples, SampleRate);
	Stage.store(EStage::Prepare);
	const double Analyzed = FPlatformTime::Seconds();
	Resample(Track->Samples, SampleRate, Rate);
	Track->SampleRate = Rate;
	UE_LOG(LogJiggaAudio, Display, TEXT("Loaded '%s': %.1f s, %d Hz, %.2f BPM, swing %.2f, %d beats (decode %.1f s, beats %.1f s, resample %.1f s)"),
		*Track->Title, Track->Duration, SampleRate, Track->Beat.Bpm, Track->Beat.Swing, int32(Track->Beat.Beats.size()),
		Decoded - Start, Analyzed - Decoded, FPlatformTime::Seconds() - Analyzed);
	return Track;
}

std::shared_ptr<FJiggaTrack> FJiggaAudio::Training()
{
	auto Track = std::make_shared<FJiggaTrack>();
	Track->Id = TrainingId;
	Track->Title = TEXT("Pulse training");
	Track->Duration = 60;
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
	return Track;
}

double FJiggaAudio::HostNow()
{
#if PLATFORM_ANDROID
	timespec Now;
	clock_gettime(CLOCK_MONOTONIC, &Now);
	return Now.tv_sec + Now.tv_nsec * 1e-9;
#else
	return FPlatformTime::Seconds();
#endif
}

struct FJiggaAudio::FPreview
{
	FString Path;
	double Started = HostNow(), Next = 0, Last = -1;
	explicit FPreview(const FString& File) : Path(File) {}
	std::vector<double> Beats;
	bool Pending = false;
};

float FJiggaAudio::PreviewNod()
{
	if (!PreviewState || Volume.load() <= 0) return 0;
	auto& State = *PreviewState;
#if PLATFORM_ANDROID
	JNIEnv* Env = AndroidJavaEnv::GetJavaEnv();
	jobject Activity = AndroidJavaEnv::GetGameActivityThis();
	if (!Env || !Activity) return 0;
	static jmethodID Clock = [Env, Activity]() {
		FScopedJavaObject<jclass> Class(Env->GetObjectClass(Activity));
		auto Method = Env->GetMethodID(*Class, "AndroidThunkJava_JiggaPreviewMs", "()J");
		if (!Method) Env->ExceptionClear();
		return Method;
	}();
	if (!Clock) return 0;
	const double Time = Env->CallLongMethod(Activity, Clock) * .001;
#else
	const double Time = HostNow() - State.Started;
#endif
	if (Time < 0) return 0;
	if (Time + .5 < State.Last)
	{
		// Android reopens the preview at zero after the headset wakes.
		PreviewState = std::make_shared<FPreview>(State.Path);
		return 0;
	}
	State.Last = Time;
	if (!State.Pending && Time >= State.Next)
	{
		State.Pending = true;
		std::weak_ptr<FPreview> Owner = PreviewState;
		Async(EAsyncExecution::ThreadPool, [Owner, Path = State.Path, Time]() {
			if (Owner.expired()) return;
			int32 RateHz = 44100;
			std::vector<int16> PCM;
			double Start = 0;
#if PLATFORM_ANDROID
			Start = FMath::Max(0., Time - 4);
			Decode(Path, PCM, RateHz, &Start, Owner);
#else
			Decode(Path, PCM, RateHz);
#endif
			if (Owner.expired()) return;
			const size_t Count = PCM.size() / 2;
			std::vector<double> Grid;
			if (RateHz > 0 && Count >= size_t(RateHz) * 3)
			{
				auto Tempo = AnalyzeStereo(PCM, RateHz);
				if (!Tempo.Heard.Flux.empty()) Grid = MoveTemp(Tempo.Beats);
				for (double& T : Grid) T += Start;
			}
			const bool More = PLATFORM_ANDROID && RateHz > 0 && Count >= size_t(RateHz) * 20;
			AsyncTask(ENamedThreads::GameThread, [Owner, Grid = MoveTemp(Grid), Time, More]() mutable {
				if (auto Target = Owner.lock())
				{
					Target->Pending = false;
					Target->Next = More ? Time + 12 : DBL_MAX;
					jigga::JoinPreview(Target->Beats, MoveTemp(Grid), Target->Last);
					UE_LOG(LogJiggaAudio, Display, TEXT("Preview at %.2f s: %d beat markers"), Target->Last, int32(Target->Beats.size()));
				}
			});
		});
	}
	return jigga::PreviewFrame(State.Beats, Time);
}

void FJiggaAudio::Preview(const FString& Path, bool bVolumeOnly)
{
	if (!bVolumeOnly)
		PreviewState = Path.IsEmpty() ? nullptr : std::make_shared<FPreview>(Path);
#if PLATFORM_ANDROID
	JNIEnv* Env = AndroidJavaEnv::GetJavaEnv();
	jobject Activity = AndroidJavaEnv::GetGameActivityThis();
	if (!Env || !Activity) return;
	FScopedJavaObject<jclass> Class(Env->GetObjectClass(Activity));
	jmethodID Method = Env->GetMethodID(*Class, "AndroidThunkJava_JiggaPreview", "(Ljava/lang/String;F)V");
	if (!Method) { Env->ExceptionClear(); return; }
	auto Name = FJavaHelper::ToJavaString(Env, Path);
	Env->CallVoidMethod(Activity, Method, bVolumeOnly ? nullptr : *Name, double(Volume.load()));
#endif
}

void FJiggaAudio::Play(std::shared_ptr<FJiggaTrack> Track, double Position)
{
	std::lock_guard<std::mutex> Guard(Lock);
	Song = Track;
	// Lead in with a little silence so that the first sound is never clipped.
	NextFrame = int64((Position - 0.085) * Rate);
	Resting = Position - 0.085;
	bAnchored = false;
}

void FJiggaAudio::Stop()
{
	const double Heard = SongTimeAt(HostNow());
	std::lock_guard<std::mutex> Guard(Lock);
	Resting = Heard;
	Song.reset();
	bAnchored = false;
}

void FJiggaAudio::Render(int16* Out, int32 Frames, int64 FirstFrame)
{
	FMemory::Memzero(Out, Frames * 2 * sizeof(int16));
	std::lock_guard<std::mutex> Guard(Lock);
	const float SongGain = Volume, SoundGain = Volume * Effects;
	if (Song)
	{
		if (!bAnchored)
		{
			SongOrigin = FirstFrame - NextFrame;
			bAnchored = true;
		}
		const int64 Count = Song->Samples.size() / 2;
		for (int32 I = 0; I < Frames; I++, NextFrame++)
			if (NextFrame >= 0 && NextFrame < Count)
				for (int32 C = 0; C < 2; C++) Out[I * 2 + C] = int16(Song->Samples[NextFrame * 2 + C] * SongGain);
	}
	auto Add = [&](int32 I, float V) { for (int32 C = 0; C < 2; C++) Out[I * 2 + C] = int16(FMath::Clamp(Out[I * 2 + C] + V, -32768.f, 32767.f)); };
	for (FVoice& Voice : Voices)
	{
		if (!Voice.Sound) continue;
		for (int32 I = 0; I < Frames && Voice.At < Voice.Sound->size(); I++) Add(I, (*Voice.Sound)[Voice.At++] * Voice.Gain * SoundGain);
		if (Voice.At >= Voice.Sound->size()) Voice.Sound = nullptr;
	}
	if (const auto* Loop = Sounds.Find(TEXT("Trail")); Loop && (HumLevel > 0 || HumNow > 0.001f))
		for (int32 I = 0; I < Frames; I++)
		{
			HumNow += (HumLevel - HumNow) * 0.001f;
			Add(I, (**Loop)[HumAt++ % (*Loop)->size()] * HumNow * SoundGain);
		}
}

void FJiggaAudio::Cue(const TCHAR* Name, float Gain, double From)
{
	const auto* Found = Sounds.Find(Name);
	UE_LOG(LogJiggaAudio, Verbose, TEXT("Sound %s%s"), Name, Found ? TEXT("") : TEXT(" is missing"));
	if (!Found) return;
	std::lock_guard<std::mutex> Guard(Lock);
	Voices[NextVoice++ % UE_ARRAY_COUNT(Voices)] = { Found->Get(), size_t(FMath::Max(0.0, From) * Rate), Gain };
}

std::shared_ptr<FJiggaTrack> FJiggaTrack::Slowed(double Factor) const
{
	auto Out = std::make_shared<FJiggaTrack>();
	Out->Id = Id;
	Out->Title = Title;
	Out->Path = Path;
	Out->SampleRate = SampleRate;
	Out->Duration = Duration * Factor;
	Out->Beat.Bpm = Beat.Bpm / Factor;
	for (const double Time : Beat.Beats) Out->Beat.Beats.push_back(Time * Factor);
	const double Start = FPlatformTime::Seconds();
	Out->Samples = jigga::Stretch(Samples, Factor);
	UE_LOG(LogJiggaAudio, Display, TEXT("Slowed '%s' %.2f times in %.1f s"), *Title, Factor, FPlatformTime::Seconds() - Start);
	return Out;
}

double FJiggaAudio::SongTimeAt(double HostTime)
{
	if (!bAnchored || !bClock) return Resting;
	return HostTime + ClockOffset - double(SongOrigin) / Rate;
}

#if PLATFORM_ANDROID
void FJiggaAudio::Open()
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
		static_cast<FJiggaAudio*>(Self)->Render(static_cast<int16*>(Data), Frames, AAudioStream_getFramesWritten(S));
		return AAUDIO_CALLBACK_RESULT_CONTINUE;
	}, this);
	AAudioStreamBuilder_setErrorCallback(Builder, [](AAudioStream*, void* Self, aaudio_result_t) { static_cast<FJiggaAudio*>(Self)->bLost = true; }, this);
	AAudioStream* Opened = nullptr;
	const aaudio_result_t Result = AAudioStreamBuilder_openStream(Builder, &Opened);
	AAudioStreamBuilder_delete(Builder);
	if (Result != AAUDIO_OK)
	{
		UE_LOG(LogJiggaAudio, Error, TEXT("Audio output failed: %s"), UTF8_TO_TCHAR(AAudio_convertResultToText(Result)));
		bLost = true;
		return;
	}
	Stream = Opened;
	AAudioStream_setBufferSizeInFrames(Opened, AAudioStream_getFramesPerBurst(Opened) * 3);
	AAudioStream_requestStart(Opened);
}

void FJiggaAudio::Close()
{
	if (Stream) AAudioStream_close(static_cast<AAudioStream*>(Stream));
	Stream = nullptr;
	bClock = false;
}

void FJiggaAudio::Tick()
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
void FJiggaAudio::Open() {}
void FJiggaAudio::Close() {}
void FJiggaAudio::Tick()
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
