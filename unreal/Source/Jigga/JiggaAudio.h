#pragma once

#include "CoreMinimal.h"
#include "Core/JiggaCore.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

/** A decoded song at the output rate, with its beats. */
struct FJiggaTrack
{
	FString Id, Title, Path, Error;
	int32 SampleRate = 48000;
	std::vector<int16> Samples; // Interleaved stereo
	double Duration = 0;
	jigga::Tempo Beat;
	/** The same song lasting Factor times as long. Takes seconds. */
	std::shared_ptr<FJiggaTrack> Slowed(double Factor) const;
};

/**
 * Plays one song and sound effects over it. Song time is measured from what the
 * headset is actually emitting, so output latency never shifts the cubes.
 */
class FJiggaAudio
{
public:
	FJiggaAudio();
	~FJiggaAudio();

	static FString MusicFolder();
	static TArray<FString> FindSongs();
	static FString TitleOf(const FString& File);
	/** Decode and analyze. Takes seconds, so call it from a worker thread. */
	enum class EStage { Decode, Analyze, Prepare };
	static std::shared_ptr<FJiggaTrack> Load(const FString& Path, std::atomic<EStage>& Stage);
	static std::shared_ptr<FJiggaTrack> Training();
	static constexpr const TCHAR* TrainingId = TEXT("training");

	/** Stream a local file via Android. An empty path releases the preview. */
	void Preview(const FString& Path = FString(), bool bVolumeOnly = false);
	float PreviewNod();
	void Play(std::shared_ptr<FJiggaTrack> Track, double Position);
	void Stop();
	/** The song position heard at a CLOCK_MONOTONIC time in seconds. */
	double SongTimeAt(double HostTime);
	static double HostNow();
	/** Play a file from Content/Sfx, starting From seconds into it. */
	void Cue(const TCHAR* Name, float Gain = 1, double From = 0);
	/** How loudly the trail sound loops. */
	void Hum(float Level) { HumLevel = Level; }
	/** Reopen the output if the route changed, and keep the clock current. */
	void Tick();
	double LatencyMs() const { return Latency * 1000; }

	std::atomic<float> Volume{ 0.78f }, Effects{ 0.8f };

	void Render(int16* Out, int32 Frames, int64 FirstFrame);

private:
	struct FPreview;
	std::shared_ptr<FPreview> PreviewState;
	void Open();
	void Close();

	std::mutex Lock;
	std::shared_ptr<FJiggaTrack> Song;
	int64 NextFrame = 0;             // Song frame to render next
	std::atomic<int64> SongOrigin{ 0 }; // Stream frame of song time zero
	std::atomic<bool> bAnchored{ false };
	double Resting = 0;
	struct FVoice { const std::vector<int16>* Sound = nullptr; size_t At = 0; float Gain = 1; };
	TMap<FString, TUniquePtr<std::vector<int16>>> Sounds;
	FVoice Voices[12];
	int32 NextVoice = 0;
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
