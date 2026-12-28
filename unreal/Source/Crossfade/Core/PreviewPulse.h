#pragma once

#include "OrbitSpectrum.h"
#include <vector>

namespace crossfade
{
// Precompute 30 snapshots per second on the decoder worker. Only these small,
// timestamped envelopes survive a window, never the original stereo buffer.
struct PreviewPulse
{
	static constexpr int FramesPerSecond = 30;
	static constexpr int Seconds = 20;
	struct Frame { float Bars[16]{}; };
	std::vector<Frame> Frames;
	double Start = 0, End = 0;

	template<typename Cancelled>
	void Analyze(const std::vector<int16_t>& Stereo, int Rate, double Offset, Cancelled Stop)
	{
		Frames.clear();
		Start = End = Offset;
		if (Rate <= 0 || Stereo.empty()) return;
		const int64_t Count = Stereo.size() / 2;
		End += double(Count) / Rate;
		const int64_t Total = (Count * FramesPerSecond + Rate - 1) / Rate;
		Frames.reserve(size_t(Total));
		for (int64_t I = 0; I < Total && !Stop(); ++I)
		{
			Frame Snap;
			OrbitSpectrum(Stereo.data(), Count, Rate, double(I) / FramesPerSecond, Snap.Bars, 0);
			// Fast attack, short release. Real silence clears every band immediately.
			if (!Frames.empty() && *std::max_element(Snap.Bars, Snap.Bars+16) > 0)
				for (int J = 0; J < 16; ++J)
					Snap.Bars[J] = std::max(Snap.Bars[J], .72f * Frames.back().Bars[J]);
			Frames.push_back(Snap);
		}
	}

	bool Read(double Time, float (&Bands)[16]) const
	{
		if (Time >= Start && Time < End)
		{
			const size_t Index = size_t((Time - Start) * FramesPerSecond);
			if (Index < Frames.size())
			{
				std::copy_n(Frames[Index].Bars, 16, Bands);
				return *std::max_element(Bands, Bands+16) > 0;
			}
		}
		std::fill_n(Bands, 16, 0.f);
		return false;
	}
};
}
