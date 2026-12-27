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
};

/**
 * Plays one song and short cut sounds. Song time is measured from what the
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
	void Cut() { CutRequests++; }
	/** Reopen the output if the route changed, and keep the clock current. */
	void Tick();
	double LatencyMs() const { return Latency * 1000; }

	std::atomic<float> Volume{ 0.78f }, Effects{ 0.55f };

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
	std::vector<float> CutSound;
	std::atomic<int32> CutRequests{ 0 };
	int32 CutsStarted = 0;
	int32 Voices[6];
	void* Stream = nullptr;
	double ClockOffset = 0;          // Stream time minus host time
	bool bClock = false;
	double Latency = 0;
	double RetryAt = 0;
public:
	std::atomic<bool> bLost{ false };
	static constexpr int32 Rate = 48000;
};
