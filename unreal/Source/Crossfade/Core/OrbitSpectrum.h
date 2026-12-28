#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace crossfade
{
/** Sample a 43 ms stereo window ending at the playhead. Keep the channels
 * separate so out-of-phase audio still registers. Ready counts published frames. */
inline void OrbitSpectrum(const int16_t* Samples, int64_t Ready, int Rate, double Time, float (&Bars)[16], float Release)
{
	constexpr int N = 2048;
	constexpr double Tau = 6.283185307179586;
	const int64_t End = int64_t(Time * Rate);
	if (End <= 0 || End > Ready)
	{
		for (float& Bar : Bars) Bar = 0;
		return;
	}
	static const auto Hann = [] {
		std::array<float, N> W{};
		for (int I = 0; I < N; ++I) W[I] = float((1 - std::cos(Tau * I / N)) / 65536.);
		return W;
	}();
	float L[N], R[N];
	const int Start = int(std::max<int64_t>(0, N - End));
	for (int I = Start; I < N; ++I)
	{
		const auto Frame = 2 * (End - N + I);
		L[I] = Samples[Frame] * Hann[I];
		R[I] = Samples[Frame+1] * Hann[I];
	}
	// Goertzel evaluations at logarithmically spaced frequencies, 55 Hz to 10 kHz.
	for (int B = 0; B < 16; ++B)
	{
		const float K = float(2 * std::cos(Tau * 55 * std::exp2(B * .5) / Rate));
		float L1 = 0, L2 = 0, R1 = 0, R2 = 0;
		for (int I = Start; I < N; ++I)
		{
			const float A = L[I] + K * L1 - L2, D = R[I] + K * R1 - R2;
			L2 = L1; L1 = A; R2 = R1; R1 = D;
		}
		const float Power = L1*L1 + L2*L2 - K*L1*L2 + R1*R1 + R2*R2 - K*R1*R2;
		// Compress the dynamic range and compensate for quieter treble.
		const float Magnitude = std::sqrt(std::max(0.f, Power)) * (1.f + B * .17f) / N;
		const float Level = std::min(1.f, std::log1p(360 * Magnitude) / 3.6f);
		Bars[B] = std::max(Level, Bars[B] * Release);
	}
}
}
