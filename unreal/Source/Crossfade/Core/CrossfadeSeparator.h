#pragma once
// Splits the voice from the music with Spleeter, run by ONNX Runtime.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace crossfade
{
class Separator
{
public:
	/** GetApi is OrtGetApiBase from ONNX Runtime, which the game loads itself. */
	static std::unique_ptr<Separator> Open(void* GetApi, const std::vector<uint8_t>& Voice, const std::vector<uint8_t>& Music, int Threads, std::string& Error);
	~Separator();
	/** Frames of the song, counted in samples, that each run gives. */
	static constexpr int64_t Step = 448 * 1024;
	/** The voice alone for Step frames after From, as interleaved stereo. */
	bool Voice(const std::vector<int16_t>& Stereo, int64_t From, std::vector<float>& Out);
private:
	Separator();
	struct FInside;
	std::unique_ptr<FInside> Inside;
};

/** Take a separated voice out between two times. Voice starts at frame At. */
void Subtract(std::vector<int16_t>& Stereo, const std::vector<float>& Voice, int64_t At, int64_t From, int64_t To, int64_t Fade);
}
