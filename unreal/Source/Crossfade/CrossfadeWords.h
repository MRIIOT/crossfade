#pragma once

#include "CoreMinimal.h"
#include "CrossfadeAudio.h"
#include "Core/CrossfadeClean.h"
#include "Core/CrossfadeListener.h"
#include "Core/CrossfadeLyrics.h"
#include "HAL/Runnable.h"
#include <mutex>

namespace crossfade { class Separator; }

/** What the speech and voice models are for. Each needs its model switched on. */
struct FCrossfadeModels
{
	int32 Words = 1;    // 0 off, 1 fast, 2 accurate
	int32 Voice = 1;    // 0 off, 1 Spleeter
	int32 Swears = 1;   // 0 play them, 1 take out the voice, 2 mute everything, 3 play them backwards
	bool bLyrics = false;
	bool bKaraoke = false;
	bool bAhead = false;  // Learn the words now, whatever they are for later
	bool bGentle = false; // Work slowly, so that whatever is on screen stays smooth

	bool operator==(const FCrossfadeModels&) const = default;
	bool HasLyrics() const { return Words && bLyrics; }
	/** Lyrics are worth finding even when they aren't shown: they tell which swear words were misheard, and which were missed. */
	bool UsesLyrics() const { return HasLyrics() || Filter() || (Words && bAhead); }
	int32 Filter() const { return !Words ? 0 : Swears == 1 && !Voice ? 2 : Swears; }
	/** Whether hiding swear words needs the voice on its own. */
	bool SplitsSwears() const { return Filter() == 1 || (Filter() == 3 && Voice); }
	bool HasKaraoke() const { return Voice && bKaraoke; }
	bool IsWorking() const { return HasLyrics() || Filter() || HasKaraoke(); }
};

/**
 * Works on a loaded song in the background, so that nobody has to wait for it.
 * The first time a song is played it only learns the words, and saves them. After
 * that it knows them, and takes out the voice just ahead of the player.
 */
class FCrossfadeWords : public FRunnable
{
public:
	static bool HasWordModel(int32 Which);
	static bool HasVoiceModel();

	/** Where a song's swear words are, if it has been learned. */
	static std::vector<crossfade::Span> KnownSwears(const FString& Id, int32 Model);

	/** When each known swear word begins. Empty while the song is being learned, or unfiltered. */
	std::vector<double> SwearTimes();

	/** A copy of a learned song with its swear words cut or reversed, or nothing if there isn't one. */
	static FString CleanCopy(const FString& Id, const FCrossfadeModels& Models);
	/** Where published lyrics are kept once they have been found, to be fitted to the song. Empty if there were none. */
	static FString FoundFile(const FString& Id);
	/** Whether a model has heard all of a song. */
	static bool IsLearned(const FString& Id, int32 Model);
	/** Whether a song's lyrics have been fitted, even if none did. With bVoice, that has to include trying with the voice. */
	static bool IsFitted(const FString& Id, bool bVoice);
	/** When each chorus of a song is sung, if its lyrics have been found. */
	static std::vector<std::pair<double, double>> Choruses(const FString& Id, double Duration);
	/** Remove what was saved for a song. */
	static void Forget(const FString& Id);
	/** Older versions saved words later than they are sung. Moves those, so that no song has to be learned again. */
	static void Retime();

	FCrossfadeWords(std::shared_ptr<FCrossfadeTrack> Track, const FCrossfadeModels& Models);
	virtual ~FCrossfadeWords();

	/** This play is for learning, so karaoke is off, and swear words are muted or reversed as they are found. */
	bool IsLearning() const { return bLearning; }
	/** All the work is done, learning or not. */
	bool IsDone() const { return bDone; }
	/** Whether the song's sound is still going to change. */
	bool IsChanging() const { return !bLearning && bChanges && !bDone && !bFailed; }
	/** How far the song can be played without hearing something unfiltered, in seconds. */
	double SafeTo() const
	{
		const double Whole = double(Track->Ready.load()) / Track->SampleRate;
		// The first play never waits for a model. Swear words are muted from wherever it has listened to.
		return bChanges && !bLearning ? double(Safe.load()) / Track->SampleRate : Whole;
	}
	float Progress() const { return FMath::Clamp(Part.load(), 0.f, 1.f); }
	/** Where the song is playing, in seconds, or below zero if it isn't. */
	void SetPlayhead(double Time)
	{
		Playhead = Time;
		// The song itself always comes first.
		if (Time >= 0 && double(Track->Ready) / Track->SampleRate < Time + 10) Track->bHold = false;
	}
	/** Copies the words once they are known, which can be partway through a play that is for learning. */
	bool GetWords(std::vector<crossfade::Word>& Out, int32& Version);
	const FCrossfadeModels Models;
	/** Why it stopped, if it did. */
	FString Problem();

private:
	virtual uint32 Run() override;
	virtual void Stop() override { bStop = true; }
	void Learn();
	void Change();
	bool Listen(double At);
	bool Separate(int64 Block);
	/** Hide a stretch of the song at once, without the voice model. */
	void HideNow(const crossfade::Span& Where);
	/** Take in what has been decoded, and hide swear words before they can be played. */
	void TakeIn();
	bool WaitForAll();
	/** Wait for the rest of the song, so that decoding and listening never compete. */
	void LetDecode();
	/** The parts of the song to hide. Muting takes a little more on each side, to be safe. */
	std::vector<crossfade::Span> ToHide() { return Hidden(Words, PublishedWords(), bClean, Models.Filter() == 2); }
	static std::vector<crossfade::Span> Hidden(const std::vector<crossfade::Word>& Heard, const std::vector<crossfade::Word>& Published, bool bClean, bool bMute)
	{
		const std::vector<crossfade::Word> Said = crossfade::Believed(Heard, Published, bClean);
		return bMute ? crossfade::SwearSpans(Said, Published) : crossfade::SwearWords(Said, Published);
	}
	/** The words to take swearing from: published ones, if they fit. */
	std::vector<crossfade::Word> PublishedWords();
	/** While learning, hide the swear words found so far, except where the player is. */
	void Hide();
	void KeepOriginal();
	bool OpenVoice();
	/** Make part of the song again without its voice. */
	bool Cut(int64 From, int64 To, int64 Fade, std::vector<int16>& Made);
	/** Save the clean copy that previews play. */
	void MakeCopy(bool bAlreadyClean);
	/** Fit published lyrics to the song, which read better than what a model hears. */
	void Fit();
	/** Fit the lines of the part that has been heard, so they can be shown before the rest is. */
	void FitSoFar();
	/** The published versions that are about as long as the song. */
	void ReadFound();
	bool FindVoice(std::vector<float>& Starts);
	bool LoadLyrics();
	FString LyricFile() const;
	bool LoadWords();
	void SaveWords() const;
	void Fail(const TCHAR* Why);
	FString CacheFile() const;

	std::shared_ptr<FCrossfadeTrack> Track;
	std::vector<int16> Original; // What the song was before any of it was taken out
	bool bChanges = false;
	std::atomic<bool> bStop{ false }, bDone{ false }, bLearning{ false }, bFailed{ false };
	std::vector<crossfade::Span> Spans;
	size_t Muted = 0;
	struct FHidden { crossfade::Span When; int64 From; std::vector<int16> Was; };
	std::vector<FHidden> Quiet; // What was hidden while learning, to put back afterwards
	int64 Taken = 0;
	std::atomic<int64> Safe{ 0 };
	std::atomic<double> Playhead{ -1 };
	std::atomic<float> Part{ 0 };

	std::mutex Lock;
	std::vector<crossfade::Word> Words;
	std::vector<crossfade::Word> Lyrics; // Published ones, once they fit
	std::atomic<bool> bClean{ false }; // No published version of the song has any swearing
	int32 Changes = 0;
	struct FVersion { std::vector<crossfade::LyricLine> Lines; double Longer; };
	std::vector<FVersion> Versions;
	std::atomic<bool> bPublished{ false }; // There are real lyrics, so what a model hears would only be worse
	bool bTried = false; // Published lyrics have been fitted, even if none did
	bool bShowing = false; // Some lyrics are being shown already
	FString Trouble;

	std::unique_ptr<crossfade::Listener> Listener;
	std::unique_ptr<crossfade::Separator> Voice;
	std::vector<float> Alone;
	int64 AloneAt = -1;
	double HeardTo = 0;
	FRunnableThread* Thread = nullptr;
};
