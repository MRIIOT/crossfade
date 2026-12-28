#pragma once
// A thin layer over whisper.cpp that turns audio into timed words.
#include "CrossfadeClean.h"
#include <atomic>
#include <functional>
#include <memory>

namespace crossfade
{
/**
 * How long after a word begins each model notices it, in seconds. Measured with spoken words whose times are known,
 * with and without music, and by comparing the two models on real songs, where the fast one is a little later still.
 */
constexpr double WordDelay(bool bAccurate) { return bAccurate ? 0.1 : 0.27; }

class Listener
{
public:
	/** Read gives the next bytes of a model file. Accurate says which of the two models it is. */
	static std::unique_ptr<Listener> Open(std::function<size_t(void*, size_t)> Read, bool bAccurate);
	static bool IsAvailable();
	~Listener();
	/** Words in up to 30 seconds of 16 kHz mono, timed from its start. False if stopped or failed. */
	bool Listen(const std::vector<float>& Samples, int Threads, const std::atomic<bool>& Stop, std::vector<Word>& Out);
private:
	Listener() = default;
	void* Context = nullptr;
	bool bAccurate = false;
};

/** Listen in overlapping pieces, so that no word is cut in half. */
constexpr double PieceLength = 29, PieceStep = 26, PieceEdge = 1.5;
}
