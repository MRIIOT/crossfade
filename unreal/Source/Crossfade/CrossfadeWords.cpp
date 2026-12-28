#include "CrossfadeWords.h"
#include <algorithm>
#include "Core/CrossfadeSeparator.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/RunnableThread.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#if PLATFORM_ANDROID
#include <dlfcn.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeWords, Log, All);

namespace
{
FString WordModel(int32 Which) { return FPaths::ProjectContentDir() / TEXT("Whisper") / (Which == 2 ? TEXT("base.bin") : TEXT("tiny.bin")); }
FString VoiceModel(const TCHAR* Name) { return FPaths::ProjectContentDir() / TEXT("Spleeter") / Name; }

void* RuntimeApi()
{
#if !CROSSFADE_SPLEETER
	return nullptr;
#elif PLATFORM_ANDROID
	static void* Library = dlopen("libonnxruntime.so", RTLD_NOW);
	return Library ? dlsym(Library, "OrtGetApiBase") : nullptr;
#else
	// Desktop builds are for development, and borrow the engine's own copy.
	static void* Library = FPlatformProcess::GetDllHandle(*(FPaths::EnginePluginsDir() / TEXT("NNE/NNERuntimeORT/Binaries/ThirdParty/Onnxruntime/Win64/onnxruntime.dll")));
	return Library ? FPlatformProcess::GetDllExport(Library, TEXT("OrtGetApiBase")) : nullptr;
#endif
}
}

bool FCrossfadeWords::HasWordModel(int32 Which)
{
	return crossfade::Listener::IsAvailable() && (!Which || FPlatformFileManager::Get().GetPlatformFile().FileExists(*WordModel(Which)));
}

bool FCrossfadeWords::HasVoiceModel()
{
	static const bool bHas = FPlatformFileManager::Get().GetPlatformFile().FileExists(*VoiceModel(TEXT("voice.onnx"))) && RuntimeApi();
	return bHas;
}

FCrossfadeWords::FCrossfadeWords(std::shared_ptr<FCrossfadeTrack> InTrack, const FCrossfadeModels& InModels) : Models(InModels), Track(InTrack)
{
	bChanges = Models.Filter() || Models.HasKaraoke();
	bLearning = (Models.HasLyrics() || Models.Filter()) && !LoadWords();
	Thread = FRunnableThread::Create(this, TEXT("CrossfadeWords"), 0, TPri_BelowNormal);
}

FCrossfadeWords::~FCrossfadeWords()
{
	bStop = true;
	if (Thread) { Thread->WaitForCompletion(); delete Thread; }
}

bool FCrossfadeWords::GetWords(std::vector<crossfade::Word>& Out, int32& Version)
{
	std::lock_guard<std::mutex> Guard(Lock);
	if (bLearning || Version == Changes) return false;
	Version = Changes;
	Out = Words;
	return true;
}

FString FCrossfadeWords::Problem()
{
	std::lock_guard<std::mutex> Guard(Lock);
	return Trouble;
}

void FCrossfadeWords::Fail(const TCHAR* Why)
{
	UE_LOG(LogCrossfadeWords, Error, TEXT("%s"), Why);
	bFailed = true;
	std::lock_guard<std::mutex> Guard(Lock);
	Trouble = Why;
}

FString FCrossfadeWords::CacheFile() const
{
	// The length tells apart two songs filed under one name.
	return FPaths::ProjectSavedDir() / TEXT("Words") / FString::Printf(TEXT("%08x_%lld_%d_v2.txt"), GetTypeHash(Track->Id), int64(Track->Samples.size() / 2), Models.Words);
}

namespace
{
/** Reads saved words, and returns how much of the song they cover. */
double ReadWords(const FString& File, std::vector<crossfade::Word>& Out)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *File) || Lines.IsEmpty() || !Lines[0].StartsWith(TEXT("heard "))) return 0;
	for (int32 I = 1; I < Lines.Num(); I++)
	{
		FString Start, Rest, End, Text;
		if (Lines[I].Split(TEXT("\t"), &Start, &Rest) && Rest.Split(TEXT("\t"), &End, &Text))
			Out.push_back({ FCString::Atod(*Start), FCString::Atod(*End), std::string(TCHAR_TO_UTF8(*Text)) });
	}
	return FCString::Atod(*Lines[0].Mid(6));
}
}

std::vector<crossfade::Span> FCrossfadeWords::KnownSwears(const FString& Id, int32 Model)
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*_%d_v2.txt"), GetTypeHash(Id), Model)), true, false);
	std::vector<crossfade::Word> Words;
	if (Files.Num()) ReadWords(Folder / Files[0], Words);
	return crossfade::SwearSpans(Words);
}

namespace
{
FString CopyFile(const FString& Id, const FString& Model)
{
	return FPaths::GetPath(FCrossfadeAudio::MusicFolder()) / TEXT("Clean") / FString::Printf(TEXT("%08x_%s_v2.%s"), GetTypeHash(Id), *Model, PLATFORM_ANDROID ? TEXT("m4a") : TEXT("wav"));
}
}

FString FCrossfadeWords::CleanCopy(const FString& Id, int32 Model)
{
	const FString Path = CopyFile(Id, FString::FromInt(Model));
#if PLATFORM_ANDROID
	return access(TCHAR_TO_UTF8(*Path), R_OK) == 0 ? Path : FString();
#else
	return FPaths::FileExists(Path) ? Path : FString();
#endif
}

void FCrossfadeWords::Forget(const FString& Id)
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*"), GetTypeHash(Id))), true, false);
	for (const FString& File : Files) IFileManager::Get().Delete(*(Folder / File));
	for (int32 Model = 1; Model <= 2; Model++)
	{
		const FString Path = CopyFile(Id, FString::FromInt(Model));
#if PLATFORM_ANDROID
		unlink(TCHAR_TO_UTF8(*Path));
#else
		IFileManager::Get().Delete(*Path, false, false, true);
#endif
	}
}

std::vector<double> FCrossfadeWords::SwearTimes()
{
	std::vector<double> Out;
	std::lock_guard<std::mutex> Guard(Lock);
	if (bLearning || !Models.Filter()) return Out;
	for (const crossfade::Word& W : Words) if (crossfade::IsSwear(W.Text)) Out.push_back(W.Start);
	return Out;
}

/** Read what is already known. Returns whether that is the whole song. */
bool FCrossfadeWords::LoadWords()
{
	HeardTo = ReadWords(CacheFile(), Words);
	Changes++;
	return HeardTo > 0 && HeardTo >= Track->Duration - 0.01;
}

void FCrossfadeWords::SaveWords() const
{
	FString Text = FString::Printf(TEXT("heard %.3f\n"), HeardTo);
	for (const crossfade::Word& W : Words) Text += FString::Printf(TEXT("%.2f\t%.2f\t%s\n"), W.Start, W.End, UTF8_TO_TCHAR(W.Text.c_str()));
	FFileHelper::SaveStringToFile(Text, *CacheFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

uint32 FCrossfadeWords::Run()
{
#if PLATFORM_ANDROID
	// In VR the app has three cores. Threads that wait for each other crawl if there
	// are more of them than free cores, so use few, and let the game go first.
	// The models' own threads inherit this.
	setpriority(PRIO_PROCESS, 0, 5);
#endif
	UE_LOG(LogCrossfadeWords, Display, TEXT("%s '%s': words %d, known to %.1f of %.1f s, lyrics %d, swears %d, karaoke %d"), bLearning ? TEXT("Learning") : TEXT("Playing"), *Track->Title, Models.Words, HeardTo, Track->Duration,
		Models.HasLyrics(), Models.Filter(), Models.HasKaraoke());
	if (bLearning) Learn();
	else if (bChanges) Change();
	else bDone = true;
	Listener.reset();
	Voice.reset();
	return 0;
}

/** Find the words, a piece at a time. What it learns is kept even if the player leaves early. */
void FCrossfadeWords::Learn()
{
	const double Start = FPlatformTime::Seconds();
	TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*WordModel(Models.Words)));
	if (File)
		Listener = crossfade::Listener::Open([&](void* Out, size_t Size)
		{
			const int64 Got = FMath::Min<int64>(Size, File->Size() - File->Tell());
			return Got > 0 && File->Read(static_cast<uint8*>(Out), Got) ? size_t(Got) : 0;
		}, Models.Words == 2);
	if (!Listener) { Fail(TEXT("The word model couldn't be opened.")); return; }
	while (HeardTo < Track->Duration)
	{
		Part = float(HeardTo / Track->Duration);
		while (!bStop && !Track->bWhole && double(Track->Ready) / Track->SampleRate < HeardTo + crossfade::PieceLength) FPlatformProcess::Sleep(0.02f);
		const double Began = FPlatformTime::Seconds(), Was = HeardTo;
		if (bStop) return;
		if (!Listen(HeardTo)) { if (!bStop) Fail(TEXT("The word model stopped partway.")); return; }
		SaveWords();
		UE_LOG(LogCrossfadeWords, Display, TEXT("Learned to %.1f s of %.1f, %.1f times as fast as the song%s"), HeardTo, Track->Duration, (HeardTo - Was) / FMath::Max(FPlatformTime::Seconds() - Began, 0.001), Playhead >= 0 ? TEXT(", while playing") : TEXT(""));
	}
	int32 Swears = 0;
	for (const crossfade::Word& W : Words) Swears += crossfade::IsSwear(W.Text);
	UE_LOG(LogCrossfadeWords, Display, TEXT("Learned '%s' in %.1f s: %d words, %d swears"), *Track->Title, FPlatformTime::Seconds() - Start, int32(Words.size()), Swears);
	Part = 1;
	bDone = true;
	Listener.reset();
	if (Models.Filter() == 1 && WaitForAll()) MakeCopy(false);
}

/** Hear one more piece of the song. */
bool FCrossfadeWords::Listen(double At)
{
	const double End = FMath::Min(Track->Duration, At + crossfade::PieceLength);
	std::vector<crossfade::Word> Found;
	if (!Listener->Listen(crossfade::ForListening(Track->Samples, Track->SampleRate, At, End), Playhead >= 0 ? 1 : 2, bStop, Found))
	{
		if (!bStop) UE_LOG(LogCrossfadeWords, Error, TEXT("Couldn't listen at %.1f s"), At);
		return false;
	}
	const bool bLast = End >= Track->Duration;
	for (crossfade::Word& W : Found)
	{
		// Each word belongs to the piece that heard all of it.
		if ((At > 0 && W.Start < crossfade::PieceEdge) || (!bLast && W.Start >= crossfade::PieceStep + crossfade::PieceEdge)) continue;
		W.Start += At;
		W.End += At;
		Words.push_back(MoveTemp(W));
	}
	HeardTo = bLast ? Track->Duration : At + crossfade::PieceStep;
	return true;
}

bool FCrossfadeWords::Separate(int64 Block)
{
	if (Block == AloneAt) return true;
	AloneAt = -1;
	if (!Voice->Voice(Original, Block * crossfade::Separator::Step, Alone))
	{
		Fail(TEXT("The voice model stopped partway."));
		return false;
	}
	AloneAt = Block;
	return true;
}

bool FCrossfadeWords::OpenVoice()
{
	if (Voice) return true;
	std::vector<uint8> Files[2];
	for (int32 I = 0; I < 2; I++)
	{
		TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*VoiceModel(I ? TEXT("music.onnx") : TEXT("voice.onnx"))));
		if (File) { Files[I].resize(File->Size()); if (!File->Read(Files[I].data(), File->Size())) Files[I].clear(); }
	}
	std::string Error = "a model file is missing";
	if (Files[0].size() && Files[1].size()) Voice = crossfade::Separator::Open(RuntimeApi(), Files[0], Files[1], 2, Error);
	if (!Voice)
	{
		UE_LOG(LogCrossfadeWords, Error, TEXT("Voice model: %s"), UTF8_TO_TCHAR(Error.c_str()));
		Fail(TEXT("The voice model couldn't be opened."));
		return false;
	}
	return true;
}

bool FCrossfadeWords::Cut(int64 From, int64 To, int64 Fade, std::vector<int16>& Made)
{
	constexpr int64 Step = crossfade::Separator::Step;
	Made.assign(Original.begin() + From * 2, Original.begin() + To * 2);
	for (int64 Block = From / Step; Block * Step < To; Block++)
	{
		if (bStop || !Separate(Block)) return false;
		crossfade::Subtract(Made, Alone, Block * Step - From, 0, To - From, Fade);
	}
	return true;
}

void FCrossfadeWords::MakeCopy(bool bAlreadyClean)
{
	const FString Path = CopyFile(Track->Id, FString::FromInt(Models.Words));
	if (bStop || !CleanCopy(Track->Id, Models.Words).IsEmpty()) return;
	const double Start = FPlatformTime::Seconds();
	bool bSaved = false;
	Spans = crossfade::SwearSpans(Words);
	// A song without swear words can be previewed as it is.
	if (Spans.empty()) return;
	if (bAlreadyClean) bSaved = FCrossfadeAudio::Save(Path, Track->Samples, bStop);
	else
	{
		if (Original.empty()) Original = Track->Samples;
		if (!OpenVoice()) return;
		std::vector<int16> Clean = Original, Made;
		const int64 Rate = Track->SampleRate;
		for (const crossfade::Span& Each : Spans)
		{
			const int64 From = int64(Each.Start * Rate), To = FMath::Min<int64>(Clean.size() / 2, int64(Each.End * Rate));
			if (From >= To) continue;
			if (!Cut(From, To, Rate / 50, Made)) return;
			std::copy(Made.begin(), Made.end(), Clean.begin() + From * 2);
		}
		bSaved = FCrossfadeAudio::Save(Path, Clean, bStop);
	}
	if (!bStop) UE_LOG(LogCrossfadeWords, Display, TEXT("%s a clean copy for previews in %.1f s"), bSaved ? TEXT("Saved") : TEXT("Couldn't save"), FPlatformTime::Seconds() - Start);
}

void FCrossfadeWords::TakeIn()
{
	const bool bWhole = Track->bWhole;
	const int64 Rate = Track->SampleRate, Ready = bWhole ? int64(Track->Samples.size() / 2) : Track->Ready.load();
	if (Original.size()) std::copy(Track->Samples.begin() + Taken * 2, Track->Samples.begin() + Ready * 2, Original.begin() + Taken * 2);
	Taken = Ready;
	while (Muted < Spans.size() && (bWhole || Spans[Muted].End * Rate + 1 < Ready)) crossfade::Mute(Track->Samples, Track->SampleRate, Spans[Muted++]);
	Safe = Muted < Spans.size() ? FMath::Clamp<int64>(int64(Spans[Muted].Start * Rate), 0, Ready) : Ready;
}

bool FCrossfadeWords::WaitForAll()
{
	while (!bStop && !Track->bWhole) FPlatformProcess::Sleep(0.05f);
	return !bStop;
}

/** Take out what isn't wanted, starting with what the player is about to hear. */
void FCrossfadeWords::Change()
{
	const double Start = FPlatformTime::Seconds();
	const int64 Rate = Track->SampleRate, Frames = Track->Samples.size() / 2;
	constexpr int64 Step = crossfade::Separator::Step;
	std::vector<int16>& Out = Track->Samples;
	if (Models.Filter()) Spans = crossfade::SwearSpans(Words);
	if (Models.HasKaraoke() || Models.Filter() == 1) Original.resize(Out.size());
	// Muting is instant, so nothing slips through before the voice model gets there.
	auto Finish = [&] { while (!bStop && Taken < Frames) { TakeIn(); FPlatformProcess::Sleep(0.02f); } };
	TakeIn();
	if (Original.empty()) { Finish(); Part = 1; bDone = !bStop; return; }

	if ((Models.HasKaraoke() || Spans.size()) && !OpenVoice()) { Finish(); return; }
	// Each stretch of the song that needs work. Karaoke needs all of it.
	struct FStretch { int64 From, To; };
	TArray<FStretch> Left;
	if (Models.HasKaraoke()) for (int64 At = 0; At < Frames; At += Step) Left.Add({ At, FMath::Min(Frames, At + Step) });
	else for (const crossfade::Span& Each : Spans) Left.Add({ int64(Each.Start * Rate), FMath::Min(Frames, int64(Each.End * Rate)) });
	const int32 Total = Left.Num();
	const int64 Fade = Models.HasKaraoke() ? 0 : Rate / 50;
	bool bFirst = true;
	while (Left.Num() && !bStop)
	{
		TakeIn();
		// The next one that the player will reach, or else the first of those behind.
		const double Now = Playhead;
		int32 Next = 0;
		if (Now >= 0)
		{
			Next = Left.IndexOfByPredicate([&](const FStretch& Each) { return Each.To > (Now + 1.5) * Rate; });
			if (Next == INDEX_NONE) Next = 0;
		}
		const FStretch Each = Left[Next];
		// The model listens a little past the end of each block.
		if (Taken < FMath::Min(Frames, ((Each.To - 1) / Step + 1) * Step + Rate)) { FPlatformProcess::Sleep(0.01f); continue; }
		std::vector<int16> Made;
		if (!Cut(Each.From, Each.To, Fade, Made)) { Finish(); return; }
		TakeIn();
		// Swap it in, but never under the player's ears.
		auto Put = [&](int64 From, int64 To) { if (To > From) std::copy(Made.begin() + (From - Each.From) * 2, Made.begin() + (To - Each.From) * 2, Out.begin() + From * 2); };
		const double At = Playhead;
		const int64 Clear = At < 0 ? -1 : int64((At + 0.3) * Rate);
		if (At < 0 || Clear < Each.From || At * Rate > Each.To + Rate / 10) Put(Each.From, Each.To);
		else
		{
			const int64 Join = FMath::Min(Clear, Each.To);
			// Ease into the part that hasn't been heard, then fix the rest once it has passed.
			for (int64 I = Join; I < FMath::Min(Each.To, Join + Rate / 50); I++)
				for (int32 C = 0; C < 2; C++)
				{
					int16& S = Out[I * 2 + C];
					S = int16(FMath::Lerp(float(S), float(Made[(I - Each.From) * 2 + C]), float(I - Join) / (Rate / 50)));
				}
			Put(FMath::Min(Each.To, Join + Rate / 50), Each.To);
			while (!bStop && Playhead >= 0 && Playhead >= At - 1 && Playhead * Rate < Join + Rate / 5) { TakeIn(); FPlatformProcess::Sleep(0.05f); }
			if (bStop) return;
			Put(Each.From, FMath::Min(Each.To, Join + Rate / 50));
		}
		if (bFirst) UE_LOG(LogCrossfadeWords, Display, TEXT("First change at %.1f s of the song, after %.1f s of work, playing at %.1f s"), double(Each.From) / Rate, FPlatformTime::Seconds() - Start, Playhead.load());
		bFirst = false;
		Left.RemoveAt(Next);
		Part = 1 - float(Left.Num()) / Total;
	}
	Finish();
	if (bStop) return;
	UE_LOG(LogCrossfadeWords, Display, TEXT("Changed %d parts of '%s' in %.1f s"), Total, *Track->Title, FPlatformTime::Seconds() - Start);
	Part = 1;
	bDone = true;
	if (Models.Filter() == 1) MakeCopy(!Models.HasKaraoke());
	Original = {};
	Alone = {};
}
