#pragma once

#include "CoreMinimal.h"
#include "Core/CrossfadeClean.h"
#include "Core/CrossfadeCore.h"
#include "Core/CrossfadeSweep.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

/** A decoded song at the output rate, with its beats. */
struct FCrossfadeTrack
{
	FString Id, Title, Path, Error;
	int32 SampleRate = 48000;
	std::vector<int16> Samples; // Interleaved stereo, already its full size
	/** How many frames have been decoded so far, and whether that is all of them. */
	std::atomic<int64> Ready{ 0 };
	std::atomic<bool> bWhole{ false };
	std::atomic<bool> bHold{ false }; // Decoding the rest waits while this is set, once there is plenty to play
	void SetWhole() { Ready = int64(Samples.size() / 2); bWhole = true; }
	double Duration = 0;
	float Gain = 1; // Makes every song about as loud
	/** Where the music begins and ends. A level leaves out any talking or silence around it. */
	crossfade::Extent Music{ 0, 0 };
	/** Seconds heard before the music, while it fades in. */
	static constexpr double FadeIn = 1.2;
	double StartsAt() const { return FMath::Max(0., Music.From - FadeIn); }
	crossfade::Tempo Beat, Found; // The beat to use, and the one found without any taps
	/** Correct the beat with taps, and remember them. No taps goes back to what was found. */
	crossfade::Tapped::EResult Tap(const std::vector<double>& Taps);
	FString TapFile() const;
	/** The same song lasting Factor times as long. Takes seconds. */
	std::shared_ptr<FCrossfadeTrack> Slowed(double Factor) const;
};

/**
 * Plays one song and sound effects over it. Song time is measured from what the
 * headset is actually emitting, so output latency never shifts the cubes.
 */
class FCrossfadeAudio
{
public:
	FCrossfadeAudio();
	~FCrossfadeAudio();

	static FString MusicFolder();
	static TArray<FString> FindSongs();
	/** The kinds of file that can be played, in lower case. */
	static const TSet<FString>& Formats();
	/** When a song was saved, in seconds since 1970. */
	static int64 AddedAt(const FString& File);
	static FString TitleOf(const FString& File);
	/**
	 * Decode and find the beat, on a worker thread. A new song takes seconds. After that
	 * its beat is saved, so this returns at once and decodes the rest in the background.
	 */
	enum class EStage { Decode, Analyze, Prepare };
	static std::shared_ptr<FCrossfadeTrack> Load(const FString& Path, std::atomic<EStage>& Stage, std::shared_ptr<std::atomic<bool>> Stop = {});
	/** Whether a song's beat has been saved. */
	static bool IsKnown(const FString& Id);
	/** What a song needs to be as loud as the others, or 1 until it has been heard. */
	static float GainOf(const FString& Id);
	static void Forget(const FString& Id);
	static std::shared_ptr<FCrossfadeTrack> Training();
	static constexpr const TCHAR* TrainingId = TEXT("training");

	/** Stream a local file via Android. An empty path releases the preview. */
	void Preview(const FString& Path = FString(), bool bVolumeOnly = false, float Gain = 1);
	/** Logarithmic frequency bands at the audible preview position. Silent or stopped returns zeros. */
	bool PreviewSpectrum(float (&Bands)[16]);
	/** Go quiet at these times in the preview. Call every frame while one plays. */
	void HushPreview(const std::vector<crossfade::Span>& Times);
	void Play(std::shared_ptr<FCrossfadeTrack> Track, double Position, bool bFades = false);
	/** Save sound as a small file, or a WAV on a PC. Gives up if told to stop. */
	static bool Save(const FString& Path, const std::vector<int16>& Stereo, const std::atomic<bool>& bStop);
	void Stop();
	/** Tick along at these song times, exactly in time with the sound. */
	/** How often the output has skipped since the song began. */
	std::atomic<int32> Skips{ 0 };
	void SetClicks(std::vector<double> Times);
	/** The song position heard at a CLOCK_MONOTONIC time in seconds. */
	double SongTimeAt(double HostTime);
	static double HostNow();
	/** Play a file from Content/Sfx, starting From seconds into it. */
	void Cue(const TCHAR* Name, float Gain = 1, double From = 0, float Pan = 0, float Pitch = 1, double Beat = -1);
	/** Sweep a filter across the song, up or down. Echo is the seconds between its echoes, and Send how strong they are. */
	void Filter(float Strength, float Way, float Send, double Echo, double Beat = -1);
	/** Make room in the music for a hit, which would be buried in a loud song otherwise. */
	void Duck(float Depth, double Beat = -1);
	/** Play a stereo pair of files, NameL and NameR, until it ends or is ended. */
	void Tune(const TCHAR* Name, float Gain);
	void EndTune() { bTune = false; }
	/** How loudly the trail sound loops. */
	void Hum(float Level) { HumLevel = Level; }
	/** Reopen the output if the route changed, and keep the clock current. */
	void Tick();
	double LatencyMs() const { return Latency * 1000; }

	std::atomic<float> Volume{ 0.78f }, Effects{ 0.8f };

	void Render(int16* Out, int32 Frames, int64 FirstFrame);

private:
	double PreviewTime();
	bool bHushed = false;
	float PreviewGain = 1;
	crossfade::Limiter Limit;
	struct FPreview;
	std::shared_ptr<FPreview> PreviewState;
	void Open();
	void Close();

	std::mutex Lock;
	std::shared_ptr<FCrossfadeTrack> Song;
	std::vector<double> Clicks;
	int64 NextFrame = 0;             // Song frame to render next
	std::atomic<int64> SongOrigin{ 0 }; // Stream frame of song time zero
	std::atomic<bool> bAnchored{ false };
	double Resting = 0;
	bool bFade = false;              // In at the start of the music, and out at its end
	struct FVoice { const std::vector<int16>* Sound = nullptr; double At = 0; float Gain[2] = { 1, 1 }; float Pitch = 1; int64 Wait = 0; bool bTune = false; };
	TMap<FString, TUniquePtr<std::vector<int16>>> Sounds;
	FVoice Voices[32];
	float Ducked = 0, DuckNow = 0, DuckNext = 0;
	int64 DuckWait = 0;
	crossfade::Sweep Swept;
	struct { float Strength = 0, Way = 0, Send = 0; double Echo = .25; int64 Wait = 0; } NextSweep;
	/** Samples until this moment of the song, or 0 if it has passed. */
	int64 Until(double Beat) const;
	int32 NextVoice = 0;
	std::atomic<bool> bTune{ false };
	float TuneNow = 0;
	std::atomic<float> HumLevel{ 0 };
	float HumNow = 0;
	size_t HumAt = 0;
	void* Stream = nullptr;
	double ClockOffset = 0;          // Stream time minus host time
	bool bClock = false;
	double Latency = 0;
	double RetryAt = 0;
public:
	std::atomic<bool> bLost{ false };
	static constexpr int32 Rate = 48000;
};
