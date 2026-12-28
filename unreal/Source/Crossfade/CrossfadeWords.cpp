#include "CrossfadeWords.h"
#include <algorithm>
#include "Core/CrossfadeLyrics.h"
#include "Core/CrossfadeSeparator.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/RunnableThread.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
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

namespace
{
// Said on the first line of fitted lyrics: no published version has any swearing, and none fitted but the voice wasn't tried.
const TCHAR* const CleanNote = TEXT(" clean");
const TCHAR* const HalfNote = TEXT(" words only");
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
	if (Models.UsesLyrics()) LoadLyrics();
	bPublished = IFileManager::Get().FileSize(*FoundFile(Track->Id)) > 0;
	// Published lyrics that already fit don't need the words that were heard.
	const bool bKnown = (Models.HasLyrics() || Models.Filter() || Models.bAhead) && LoadWords();
	bLearning = !bKnown && (Models.Filter() || Models.bAhead || (Models.HasLyrics() && Lyrics.empty()));
	Thread = FRunnableThread::Create(this, TEXT("CrossfadeWords"), 0, TPri_BelowNormal);
}

FCrossfadeWords::~FCrossfadeWords()
{
	bStop = true;
	if (Thread) { Thread->WaitForCompletion(); delete Thread; }
	// The next play starts from the whole song, and can do better than muting.
	for (auto Each = Quiet.rbegin(); Each != Quiet.rend(); ++Each) std::copy(Each->Was.begin(), Each->Was.end(), Track->Samples.begin() + Each->From * 2);
}

bool FCrossfadeWords::GetWords(std::vector<crossfade::Word>& Out, int32& Version)
{
	std::lock_guard<std::mutex> Guard(Lock);
	// What a model has heard isn't safe to read until it has finished.
	if ((bLearning && !bDone && Lyrics.empty()) || Version == Changes) return false;
	Version = Changes;
	if (Lyrics.size()) Out = Lyrics;
	// Better ones may still be on their way. If none fit, what a model heard is all there is.
	else if (bPublished && !bTried) Out.clear();
	else Out = Words;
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
	return FPaths::ProjectSavedDir() / TEXT("Words") / FString::Printf(TEXT("%08x_%lld_%d_v3.txt"), GetTypeHash(Track->Id), int64(Track->Samples.size() / 2), Models.Words);
}

namespace
{
/** Reads saved words, and returns how much of the song they cover. Notes are what the first line says besides that. */
double ReadWords(const FString& File, std::vector<crossfade::Word>& Out, FString* Notes = nullptr)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *File) || Lines.IsEmpty() || !Lines[0].StartsWith(TEXT("heard "))) return 0;
	if (Notes) *Notes = Lines[0];
	for (int32 I = 1; I < Lines.Num(); I++)
	{
		FString Start, Rest, End, Text;
		if (Lines[I].Split(TEXT("\t"), &Start, &Rest) && Rest.Split(TEXT("\t"), &End, &Text))
			Out.push_back({ FCString::Atod(*Start), FCString::Atod(*End), std::string(TCHAR_TO_UTF8(*Text)) });
	}
	return FCString::Atod(*Lines[0].Mid(6));
}
}

std::vector<crossfade::Word> FCrossfadeWords::PublishedWords()
{
	{
		std::lock_guard<std::mutex> Guard(Lock);
		if (Lyrics.size()) return Lyrics;
	}
	std::vector<crossfade::Word> Out;
	FString Notes;
	ReadWords(LyricFile(), Out, &Notes);
	bClean = Notes.Contains(CleanNote);
	return Out;
}

void FCrossfadeWords::KeepOriginal()
{
	if (Original.size()) return;
	Original = Track->Samples;
	for (auto Each = Quiet.rbegin(); Each != Quiet.rend(); ++Each) std::copy(Each->Was.begin(), Each->Was.end(), Original.begin() + Each->From * 2);
}

void FCrossfadeWords::Hide()
{
	// Songs learned in the menu aren't being played.
	if (!Models.Filter() || !bLearning) return;
	const int64 Rate = Track->SampleRate, Ready = Track->bWhole ? int64(Track->Samples.size() / 2) : Track->Ready.load();
	for (const crossfade::Span& Each : ToHide())
	{
		// What comes later still has to be listened to.
		if (Each.End > HeardTo && HeardTo < Track->Duration) continue;
		const int64 From = int64(Each.Start * Rate), To = FMath::Min(Ready, int64(Each.End * Rate) + 1);
		if (int64(Each.End * Rate) > Ready || From >= To) continue;
		if (std::any_of(Quiet.begin(), Quiet.end(), [&](const FHidden& H) { return Models.Filter() != 2 ? H.When.Start < (Each.Start + Each.End) / 2 && H.When.End > (Each.Start + Each.End) / 2 : H.When.Start <= Each.Start && H.When.End >= Each.End; })) continue;
		// Never under the player's ears. It gets another chance after the next piece.
		const double Now = Playhead;
		if (Now >= 0 && Now > Each.Start - 0.25 && Now < Each.End + 0.1) continue;
		Quiet.push_back({ Each, From, std::vector<int16>(Track->Samples.begin() + From * 2, Track->Samples.begin() + To * 2) });
		if (Models.Filter() != 3) { crossfade::Mute(Track->Samples, Track->SampleRate, Each); continue; }
		// Part of this may be backwards already, and reversing that again would bring the word back.
		std::vector<int16> Piece = Quiet.back().Was;
		for (auto Old = Quiet.rbegin() + 1; Old != Quiet.rend(); ++Old)
		{
			const int64 Low = FMath::Max(From, Old->From), High = FMath::Min(To, Old->From + int64(Old->Was.size() / 2));
			if (Low < High) std::copy(Old->Was.begin() + (Low - Old->From) * 2, Old->Was.begin() + (High - Old->From) * 2, Piece.begin() + (Low - From) * 2);
		}
		crossfade::Reverse(Piece, Track->SampleRate, { 0, Track->Duration });
		std::copy(Piece.begin(), Piece.end(), Track->Samples.begin() + From * 2);
	}
}

void FCrossfadeWords::HideNow(const crossfade::Span& Where)
{
	if (Models.Filter() == 3) crossfade::Reverse(Track->Samples, Track->SampleRate, Where);
	else crossfade::Mute(Track->Samples, Track->SampleRate, Where);
}

std::vector<crossfade::Span> FCrossfadeWords::KnownSwears(const FString& Id, int32 Model)
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*_%d_v3.txt"), GetTypeHash(Id), Model)), true, false);
	std::vector<crossfade::Word> Words;
	if (Files.Num()) ReadWords(Folder / Files[0], Words);
	std::vector<crossfade::Word> Published;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*_lyrics_v3.txt"), GetTypeHash(Id))), true, false);
	FString Notes;
	if (Files.Num()) ReadWords(Folder / Files[0], Published, &Notes);
	return Hidden(Words, Published, Notes.Contains(CleanNote), true);
}

namespace
{
FString CopyFile(const FString& Id, const FString& Model)
{
	return FPaths::GetPath(FCrossfadeAudio::MusicFolder()) / TEXT("Clean") / FString::Printf(TEXT("%08x_%s_v4.%s"), GetTypeHash(Id), *Model, PLATFORM_ANDROID ? TEXT("m4a") : TEXT("wav"));
}

/** Each way of hiding swear words has its own copy: cut, voice reversed, or all of it reversed. */
FString CopyKind(const FCrossfadeModels& Models)
{
	return FString::FromInt(Models.Words) + (Models.Filter() != 3 ? TEXT("c2") : Models.Voice ? TEXT("r2") : TEXT("w2"));
}

void DropCopies(const FString& Id)
{
	for (const TCHAR* Kind : { TEXT("1c2"), TEXT("2c2"), TEXT("1"), TEXT("2"), TEXT("1r2"), TEXT("2r2"), TEXT("1w2"), TEXT("2w2"), TEXT("1r"), TEXT("2r"), TEXT("1w"), TEXT("2w") })
	{
		const FString Path = CopyFile(Id, Kind);
#if PLATFORM_ANDROID
		unlink(TCHAR_TO_UTF8(*Path));
#else
		IFileManager::Get().Delete(*Path, false, false, true);
#endif
	}
}

void WriteWords(const FString& File, double HeardTo, const std::vector<crossfade::Word>& Words)
{
	FString Text = FString::Printf(TEXT("heard %.3f\n"), HeardTo);
	for (const crossfade::Word& W : Words) Text += FString::Printf(TEXT("%.2f\t%.2f\t%s\n"), W.Start, W.End, UTF8_TO_TCHAR(W.Text.c_str()));
	FFileHelper::SaveStringToFile(Text, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

/** Reads what a model heard. A title it had taken for swearing is put right for good, along with the preview made from it. */
double ReadHeard(const FString& Id, const FString& File, std::vector<crossfade::Word>& Out)
{
	const double HeardTo = ReadWords(File, Out);
	if (crossfade::FixTitle(Out, TCHAR_TO_UTF8(*Id)))
	{
		WriteWords(File, HeardTo, Out);
		DropCopies(Id);
		UE_LOG(LogCrossfadeWords, Display, TEXT("Put the title back in the words of '%s'"), *Id);
	}
	return HeardTo;
}
}

bool FCrossfadeWords::IsLearned(const FString& Id, int32 Model)
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*_%d_v3.txt"), GetTypeHash(Id), Model)), true, false);
	for (const FString& File : Files)
	{
		std::vector<crossfade::Word> Words;
		const double HeardTo = ReadHeard(Id, Folder / File, Words);
		// The name says how many samples the song has, and no song has more than 48000 a second.
		if (HeardTo > 0 && FCString::Atod(*File.Mid(9)) / HeardTo < 48001) return true;
	}
	return false;
}

FString FCrossfadeWords::CleanCopy(const FString& Id, const FCrossfadeModels& Models)
{
	if (Models.Filter() != 1 && Models.Filter() != 3) return FString();
	const FString Path = CopyFile(Id, CopyKind(Models));
#if PLATFORM_ANDROID
	return access(TCHAR_TO_UTF8(*Path), R_OK) == 0 ? Path : FString();
#else
	return FPaths::FileExists(Path) ? Path : FString();
#endif
}

void FCrossfadeWords::Retime()
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words"), Copies = FPaths::GetPath(FCrossfadeAudio::MusicFolder()) / TEXT("Clean");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*_v2.txt")), true, false);
	// Lyrics took their times from the words, so they go first, while it is still clear which model heard those.
	Files.Sort([](const FString& A, const FString& B) { return A.Contains(TEXT("_lyrics_")) > B.Contains(TEXT("_lyrics_")); });
	for (const FString& File : Files)
	{
		const FString Song = File.Left(8), Path = Folder / File;
		TArray<FString> Fast;
		IFileManager::Get().FindFiles(Fast, *(Folder / (Song + TEXT("_*_1_v2.txt"))), true, false);
		const bool bAccurate = File.Contains(TEXT("_lyrics_")) ? Fast.IsEmpty() : File.EndsWith(TEXT("_2_v2.txt"));
		const double Early = crossfade::WordDelay(bAccurate) - 0.08;
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Path)) continue;
		for (FString& Line : Lines)
		{
			FString Start, Rest, End, Text;
			if (Line.Split(TEXT("\t"), &Start, &Rest) && Rest.Split(TEXT("\t"), &End, &Text))
				Line = FString::Printf(TEXT("%.2f\t%.2f\t%s"), FMath::Max(0., FCString::Atod(*Start) - Early), FMath::Max(0., FCString::Atod(*End) - Early), *Text);
		}
		if (!FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), *(Folder / File.Replace(TEXT("_v2.txt"), TEXT("_v3.txt"))), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) continue;
		IFileManager::Get().Delete(*Path);
		// Previews made from the old times are replaced after the next play.
		for (const TCHAR* Kind : { TEXT("1c2"), TEXT("2c2"), TEXT("1"), TEXT("2"), TEXT("1r2"), TEXT("2r2"), TEXT("1w2"), TEXT("2w2"), TEXT("1r"), TEXT("2r"), TEXT("1w"), TEXT("2w") })
			for (int32 Version = 2; Version < 4; Version++)
			{
				const FString Copy = Copies / FString::Printf(TEXT("%s_%s_v%d.%s"), *Song, Kind, Version, PLATFORM_ANDROID ? TEXT("m4a") : TEXT("wav"));
#if PLATFORM_ANDROID
				unlink(TCHAR_TO_UTF8(*Copy));
#else
				IFileManager::Get().Delete(*Copy, false, false, true);
#endif
			}
		UE_LOG(LogCrossfadeWords, Display, TEXT("Moved the words in %s %.2f s earlier"), *File, Early);
	}
}

void FCrossfadeWords::Forget(const FString& Id)
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*"), GetTypeHash(Id))), true, false);
	for (const FString& File : Files) IFileManager::Get().Delete(*(Folder / File));
	DropCopies(Id);
}

std::vector<double> FCrossfadeWords::SwearTimes()
{
	std::vector<double> Out;
	std::lock_guard<std::mutex> Guard(Lock);
	if (bLearning || !Models.Filter()) return Out;
	return crossfade::SwearStarts(crossfade::Believed(Words, Lyrics, bClean), Lyrics);
}

/** Read what is already known. Returns whether that is the whole song. */
bool FCrossfadeWords::LoadWords()
{
	HeardTo = ReadHeard(Track->Id, CacheFile(), Words);
	Changes++;
	return HeardTo > 0 && HeardTo >= Track->Duration - 0.01;
}

void FCrossfadeWords::SaveWords() const { WriteWords(CacheFile(), HeardTo, Words); }

FString FCrossfadeWords::FoundFile(const FString& Id)
{
	return FPaths::ProjectSavedDir() / TEXT("Words") / FString::Printf(TEXT("%08x_found.txt"), GetTypeHash(Id));
}

bool FCrossfadeWords::IsFitted(const FString& Id, bool bVoice)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(FPaths::ProjectSavedDir() / TEXT("Words") / FString::Printf(TEXT("%08x_*_lyrics_v3.txt"), GetTypeHash(Id))), true, false);
	if (Files.IsEmpty() || !bVoice) return Files.Num() > 0;
	std::vector<crossfade::Word> Read;
	FString Notes;
	ReadWords(FPaths::ProjectSavedDir() / TEXT("Words") / Files[0], Read, &Notes);
	return !Notes.Contains(HalfNote);
}

FString FCrossfadeWords::LyricFile() const
{
	return FPaths::ProjectSavedDir() / TEXT("Words") / FString::Printf(TEXT("%08x_%lld_lyrics_v3.txt"), GetTypeHash(Track->Id), int64(Track->Samples.size() / 2));
}

/** Returns whether the song's lyrics have been fitted, even if none did. */
bool FCrossfadeWords::LoadLyrics()
{
	std::vector<crossfade::Word> Read;
	FString Notes;
	const bool bRead = ReadWords(LyricFile(), Read, &Notes) > 0 && !(Models.HasLyrics() && Models.Voice && Notes.Contains(HalfNote));
	bClean = Notes.Contains(CleanNote);
	// A line feed at the start of a line's first word is saved as a bar.
	for (crossfade::Word& W : Read) if (W.Text.size() && W.Text[0] == '|') W.Text[0] = '\n';
	std::lock_guard<std::mutex> Guard(Lock);
	Lyrics = MoveTemp(Read);
	bTried = bRead;
	Changes++;
	return bRead;
}

/** Hear when the singing starts, which helps with languages the word model doesn't know. */
bool FCrossfadeWords::FindVoice(std::vector<float>& Starts)
{
	if (!Models.Voice || !HasVoiceModel() || !WaitForAll()) return false;
	KeepOriginal();
	if (!OpenVoice()) return false;
	const int64 Frames = Original.size() / 2;
	const double Hop = Track->SampleRate / crossfade::VoiceRate;
	std::vector<float> Loud(size_t(Frames / Hop));
	for (int64 Block = 0; Block * crossfade::Separator::Step < Frames; Block++)
	{
		if (bStop || !Separate(Block)) return false;
		const int64 From = Block * crossfade::Separator::Step;
		for (int64 I = 0; I < int64(Alone.size() / 2); I++)
		{
			const size_t At = size_t(double(From + I) / Hop);
			if (At < Loud.size()) Loud[At] += FMath::Square((Alone[I * 2] + Alone[I * 2 + 1]) / 65536.f);
		}
		if (bLearning) Part = 0.6f + 0.4f * FMath::Min(1.f, float(From) / Frames);
	}
	for (float& Each : Loud) Each = FMath::Sqrt(Each / float(Hop));
	Starts = crossfade::VoiceStarts(MoveTemp(Loud));
	return true;
}

namespace
{
/** Published lyrics as they were saved. Each version starts with a line that gives its length. */
template <typename F> void EachVersion(const FString& File, F&& Take)
{
	TArray<FString> Found;
	FFileHelper::LoadFileToStringArray(Found, *File);
	std::string Text;
	double Length = 0;
	auto Give = [&] { if (Text.size()) Take(Length, crossfade::ReadLyrics(Text)); Text.clear(); };
	for (const FString& Line : Found)
	{
		if (!Line.StartsWith(TEXT("# "))) { Text += std::string(TCHAR_TO_UTF8(*Line)) + "\n"; continue; }
		Give();
		Length = FCString::Atod(*Line.Mid(2));
	}
	Give();
}
}

void FCrossfadeWords::ReadFound()
{
	if (Versions.size()) return;
	EachVersion(FoundFile(Track->Id), [&](double Length, std::vector<crossfade::LyricLine> Lines) { if (const double Longer = Length - Track->Duration; Longer > -15 && Longer < 90) Versions.push_back({ MoveTemp(Lines), Longer }); });
	// A video is often shorter than the album. Those of the right length come first.
	std::stable_sort(Versions.begin(), Versions.end(), [](const FVersion& A, const FVersion& B) { return A.Longer < 15 && B.Longer >= 15; });
}

std::vector<std::pair<double, double>> FCrossfadeWords::Choruses(const FString& Id, double Duration)
{
	std::vector<crossfade::LyricLine> Lines;
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Words");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder / FString::Printf(TEXT("%08x_*_lyrics_v3.txt"), GetTypeHash(Id))), true, false);
	if (Files.Num())
	{
		std::vector<crossfade::Word> Read;
		ReadWords(Folder / Files[0], Read);
		for (crossfade::Word& W : Read) if (W.Text.size() && W.Text[0] == '|') W.Text[0] = '\n';
		Lines = crossfade::LinesOf(Read);
	}
	else
	{
		// Until they have been fitted, only lyrics for a recording of the same length can be trusted.
		// Some of those are only part of the song, so take the most complete.
		EachVersion(FoundFile(Id), [&](double Length, std::vector<crossfade::LyricLine> Each) { if (FMath::Abs(Length - Duration) < 1.5 && Each.size() >= 8 && Each.size() > Lines.size()) Lines = MoveTemp(Each); });
	}
	std::vector<std::pair<double, double>> Out;
	for (const crossfade::Span& Each : crossfade::FindChoruses(Lines)) Out.push_back({ Each.Start, Each.End });
	return Out;
}

void FCrossfadeWords::FitSoFar()
{
	if (!Models.HasLyrics() || HeardTo < 40 || HeardTo >= Track->Duration) return;
	ReadFound();
	crossfade::LyricFit Best;
	const FVersion* Chosen = nullptr;
	for (const FVersion& Each : Versions)
	{
		bool bSure = false;
		crossfade::LyricFit This = crossfade::FitSoFar(Each.Lines, Words, HeardTo, Each.Longer, bSure);
		if (Each.Longer >= 15 && ((Chosen && Chosen->Longer < 15) || This.Score < 1)) continue;
		if (bSure && (!Chosen || This.Total() > Best.Total())) { Best = MoveTemp(This); Chosen = &Each; }
	}
	if (!Chosen) return;
	std::vector<crossfade::Word> Made = crossfade::TimeLyrics(Chosen->Lines, Best, Words, HeardTo);
	if (!bShowing) UE_LOG(LogCrossfadeWords, Display, TEXT("Lyrics ready up to %.1f s, playing at %.1f s"), HeardTo, Playhead.load());
	bShowing = true;
	std::lock_guard<std::mutex> Guard(Lock);
	Lyrics = MoveTemp(Made);
	Changes++;
}

void FCrossfadeWords::Fit()
{
	if (!Models.UsesLyrics() || LoadLyrics()) return;
	ReadFound();
	bPublished = Versions.size() || IFileManager::Get().FileSize(*FoundFile(Track->Id)) > 0;
	if (!FPaths::FileExists(FoundFile(Track->Id))) return;
	const double Began = FPlatformTime::Seconds();
	crossfade::LyricFit Best;
	const std::vector<crossfade::LyricLine>* Chosen = nullptr;
	bool bCut = false; // The song leaves out part of the chosen version
	std::vector<float> Starts;
	for (int32 Try = 0; Try < 2 && !Chosen && Versions.size(); Try++)
	{
		// Listening for the voice takes much longer, so only do it when the words weren't enough.
		// Once the song is being changed, its own sound is no longer there to listen to.
		if (Try && bChanges && !bLearning) return;
		// It is also too much work for lyrics that aren't shown.
		if (Try && !Models.HasLyrics()) break;
		// The voice alone says too little about a version that is much too long.
		if (Try && Versions[0].Longer >= 15) break;
		if (Try && !FindVoice(Starts)) { if (bStop) return; break; }
		for (const FVersion& Version : Versions)
		{
			const std::vector<crossfade::LyricLine>& Each = Version.Lines;
			if (bStop) return;
			crossfade::LyricFit This = crossfade::FitLyrics(Each, Words, Starts, Track->Duration);
			// One that is much too long has to fit very well, and only counts if no other does.
			if (Version.Longer >= 15 && (Try || Chosen || This.Score < 1)) { if (Chosen && !bCut) break; if (Try || This.Score < 1) continue; }
			if (This.IsSure() && (!Chosen || This.Total() > Best.Total())) { Best = MoveTemp(This); Chosen = &Each; bCut = Version.Longer >= 15; }
		}
	}
	std::vector<crossfade::Word> Made;
	if (Chosen) Made = crossfade::TimeLyrics(*Chosen, Best, Words, Track->Duration);
	UE_LOG(LogCrossfadeWords, Display, TEXT("Fitted %d versions of the lyrics to '%s' in %.1f s: %s, %d words, score %.2f against %.2f, moved %.1f to %.1f s, %s"), int32(Versions.size()), *Track->Title, FPlatformTime::Seconds() - Began,
		Chosen ? TEXT("sure") : TEXT("none fit"), int32(Made.size()), Best.Score, Best.Chance, Chosen ? Best.Shift.front() : 0., Chosen ? Best.Shift.back() : 0., Starts.size() ? TEXT("with the voice") : TEXT("from the words"));
	bool bAnySwears = false;
	for (const FVersion& Version : Versions)
		for (const crossfade::LyricLine& Line : Version.Lines) bAnySwears |= crossfade::HasSwear(Line.Text);
	FString Out = FString(TEXT("heard 1")) + (Chosen && !bAnySwears ? CleanNote : TEXT("")) + (!Chosen && !(Models.HasLyrics() && Models.Voice) ? HalfNote : TEXT("")) + TEXT("\n");
	for (const crossfade::Word& W : Made) Out += FString::Printf(TEXT("%.2f\t%.2f\t%s\n"), W.Start, W.End, *FString(UTF8_TO_TCHAR(W.Text.c_str())).Replace(TEXT("\n"), TEXT("|")));
	FFileHelper::SaveStringToFile(Out, *LyricFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	LoadLyrics();
	// A preview made without these can have the wrong words hidden.
	if (!Chosen) return;
	DropCopies(Track->Id);
	UE_LOG(LogCrossfadeWords, Display, TEXT("Swears in '%s': %d heard, %d of those believed, %d after adding the lyrics' own%s"), *Track->Title, int32(crossfade::SwearStarts(Words, {}).size()),
		int32(crossfade::SwearStarts(crossfade::Believed(Words, Made, bClean), {}).size()), int32(crossfade::SwearStarts(crossfade::Believed(Words, Made, bClean), Made).size()), bClean ? TEXT(", none published") : TEXT(""));
}

uint32 FCrossfadeWords::Run()
{
#if PLATFORM_ANDROID
	// In VR the app has three cores. Threads that wait for each other crawl if there
	// are more of them than free cores, so use few, and let the game go first.
	// The models' own threads inherit this.
	setpriority(PRIO_PROCESS, 0, 10);
#endif
	UE_LOG(LogCrossfadeWords, Display, TEXT("%s '%s': words %d, known to %.1f of %.1f s, lyrics %d, swears %d, karaoke %d"), bLearning ? TEXT("Learning") : TEXT("Playing"), *Track->Title, Models.Words, HeardTo, Track->Duration,
		Models.HasLyrics(), Models.Filter(), Models.HasKaraoke());
	if (bLearning) Learn();
	else
	{
		// Only lyrics that will be shown are worth a wait. The menu fits the others.
		if (Models.HasLyrics() || !bChanges) Fit();
		if (bChanges) Change();
		else { Original = {}; Alone = {}; bDone = true; }
	}
	Listener.reset();
	Voice.reset();
	Original = {};
	Alone = {};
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
	// Fitting published lyrics can take a while too.
	const float Share = Models.HasLyrics() && Models.Voice && HasVoiceModel() && FPaths::FileExists(FoundFile(Track->Id)) ? 0.6f : 1;
	// Some of it may be known from last time.
	ReadFound();
	FitSoFar();
	if (HeardTo > 0) Hide();
	// Decoding and listening together leave too little for a smooth picture, so they take turns: enough of the song
	// for the first piece, then that piece, so that its words are ready early, then the rest of the song.
	ON_SCOPE_EXIT { Track->bHold = false; };
	bool bFirst = true;
	while (HeardTo < Track->Duration)
	{
		Part = Share * float(HeardTo / Track->Duration);
		while (!bStop && !Track->bWhole && double(Track->Ready) / Track->SampleRate < HeardTo + crossfade::PieceLength) FPlatformProcess::Sleep(0.02f);
		if (!bFirst) LetDecode();
		const double Began = FPlatformTime::Seconds(), Was = HeardTo;
		if (bStop) return;
		Track->bHold = bFirst;
		if (!Listen(HeardTo)) { if (!bStop) Fail(TEXT("The word model stopped partway.")); return; }
		Track->bHold = bFirst = false;
		SaveWords();
		FitSoFar();
		Hide();
		UE_LOG(LogCrossfadeWords, Display, TEXT("Learned to %.1f s of %.1f, %.1f times as fast as the song%s"), HeardTo, Track->Duration, (HeardTo - Was) / FMath::Max(FPlatformTime::Seconds() - Began, 0.001), Playhead >= 0 ? TEXT(", while playing") : TEXT(""));
	}
	int32 Swears = 0;
	for (const crossfade::Word& W : Words) Swears += crossfade::IsSwear(W.Text);
	UE_LOG(LogCrossfadeWords, Display, TEXT("Learned '%s' in %.1f s: %d words, %d swears"), *Track->Title, FPlatformTime::Seconds() - Start, int32(Words.size()), Swears);
	Listener.reset();
	Fit();
	if (bStop) return;
	Hide();
	if (Models.Filter()) UE_LOG(LogCrossfadeWords, Display, TEXT("%s %d parts while learning"), Models.Filter() == 3 ? TEXT("Reversed") : TEXT("Muted"), int32(Quiet.size()));
	Part = 1;
	bDone = true;
	{
		std::lock_guard<std::mutex> Guard(Lock);
		Changes++;
	}
	if (Models.Filter() != 2 && WaitForAll()) MakeCopy(false);
}

/** Hear one more piece of the song. */
bool FCrossfadeWords::Listen(double At)
{
	const double End = FMath::Min(Track->Duration, At + crossfade::PieceLength);
	std::vector<crossfade::Word> Found;
	if (!Listener->Listen(crossfade::ForListening(Track->Samples, Track->SampleRate, At, End), Playhead >= 0 || Models.bGentle ? 1 : 2, bStop, Found))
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
	crossfade::FixTitle(Words, TCHAR_TO_UTF8(*Track->Id));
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
	// Two threads make the game stutter. Only karaoke, which changes the whole song, can't do without.
	std::string Error = "a model file is missing";
	if (Files[0].size() && Files[1].size()) Voice = crossfade::Separator::Open(RuntimeApi(), Files[0], Files[1], Models.bGentle || !Models.HasKaraoke() ? 1 : 2, Error);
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
	const FString Path = CopyFile(Track->Id, CopyKind(Models));
	// Only the menu needs it, so it can wait until nobody is playing.
	while (!bStop && Playhead >= 0) FPlatformProcess::Sleep(0.1f);
	if (bStop || (Models.Filter() != 1 && Models.Filter() != 3) || !CleanCopy(Track->Id, Models).IsEmpty()) return;
	const double Start = FPlatformTime::Seconds();
	bool bSaved = false;
	Spans = ToHide();
	// A song without swear words can be previewed as it is.
	if (Spans.empty()) return;
	if (bAlreadyClean) bSaved = FCrossfadeAudio::Save(Path, Track->Samples, bStop);
	else
	{
		KeepOriginal();
		if (Models.SplitsSwears() && !OpenVoice()) return;
		std::vector<int16> Clean = Original, Made;
		const int64 Rate = Track->SampleRate;
		for (const crossfade::Span& Each : Spans)
		{
			const int64 From = int64(Each.Start * Rate), To = FMath::Min<int64>(Clean.size() / 2, int64(Each.End * Rate));
			if (From >= To) continue;
			if (!Models.SplitsSwears()) { crossfade::Reverse(Clean, Track->SampleRate, Each); continue; }
			if (!Cut(From, To, Models.Filter() == 3 ? Rate / 125 : Rate / 50, Made)) return;
			if (Models.Filter() == 3) crossfade::ReverseVoice(std::vector<int16>(Original.begin() + From * 2, Original.begin() + To * 2), Made);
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
	while (Muted < Spans.size() && (bWhole || Spans[Muted].End * Rate + 1 < Ready)) HideNow(Spans[Muted++]);
	Safe = Muted < Spans.size() ? FMath::Clamp<int64>(int64(Spans[Muted].Start * Rate), 0, Ready) : Ready;
}

void FCrossfadeWords::LetDecode()
{
	while (!bStop && !Track->bWhole) FPlatformProcess::Sleep(0.05f);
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
	if (Models.Filter()) Spans = ToHide();
	if (Models.HasKaraoke() || Models.SplitsSwears()) Original.resize(Out.size());
	// Muting is instant, so nothing slips through before the voice model gets there.
	auto Finish = [&] { while (!bStop && Taken < Frames) { TakeIn(); FPlatformProcess::Sleep(0.02f); } };
	TakeIn();
	if (Original.empty())
	{
		Finish();
		Part = 1;
		bDone = !bStop;
		if (!bStop) MakeCopy(true);
		return;
	}

	if ((Models.HasKaraoke() || Spans.size()) && !OpenVoice()) { Finish(); return; }
	// Each stretch of the song that needs work. Karaoke needs all of it.
	struct FStretch { int64 From, To; };
	TArray<FStretch> Left;
	if (Models.HasKaraoke()) for (int64 At = 0; At < Frames; At += Step) Left.Add({ At, FMath::Min(Frames, At + Step) });
	else for (const crossfade::Span& Each : Spans) Left.Add({ int64(Each.Start * Rate), FMath::Min(Frames, int64(Each.End * Rate)) });
	const int32 Total = Left.Num();
	const int64 Fade = Models.HasKaraoke() ? 0 : Models.Filter() == 3 ? Rate / 125 : Rate / 50;
	bool bFirst = true;
	while (Left.Num() && !bStop)
	{
		TakeIn();
		// Swear words are muted by now, so making them sound better can wait for the decoder.
		if (!Models.HasKaraoke() && Playhead >= 0 && !Track->bWhole) { FPlatformProcess::Sleep(0.02f); continue; }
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
		if (Models.Filter() == 3 && !Models.HasKaraoke()) crossfade::ReverseVoice(std::vector<int16>(Original.begin() + Each.From * 2, Original.begin() + Each.To * 2), Made);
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
	if (Models.Filter()) MakeCopy(!Models.HasKaraoke());
	Original = {};
	Alone = {};
}
