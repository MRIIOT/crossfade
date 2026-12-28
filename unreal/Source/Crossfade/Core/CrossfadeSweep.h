#pragma once
// What a cut does to the song: a filter sweeps across it, as a DJ would do by hand. Every
// sound comes from the music itself, so it is always in tune.
#include <algorithm>
#include <cmath>
#include <vector>

namespace crossfade
{
class Sweep
{
public:
	static constexpr double Length = 0.24; // Seconds

	/**
	 * Start one. Way is above zero to sweep up, below zero to sweep down. Send is how much of it
	 * echoes, and Echo is the seconds between echoes.
	 */
	void Go(double Rate, float Strength, float Way, float Send, double Echo)
	{
		Hz = Rate;
		Peak = std::clamp(Strength, 0.f, 1.f);
		Up = Way;
		Sent = std::clamp(Send, 0.f, 1.f);
		Age = 0;
		Tick = 0;
		if (Sent <= 0) return;
		if (Tail.empty()) Tail.assign(size_t(Rate) * 2, 0.f);
		Delay = size_t(std::clamp(Echo, 0.1, 0.95) * Rate);
		Ringing = size_t(Rate * 4);
	}
	void Reset()
	{
		Amount = Peak = 0;
		Age = -1;
		Ringing = 0;
		std::fill(Tail.begin(), Tail.end(), 0.f);
		for (auto& Each : State) Each[0] = Each[1] = 0;
	}
	/** Change one sample of the song, left and right. */
	void Next(float (&V)[2])
	{
		if (Age < 0 && !Ringing) return;
		float Wet[2] = {};
		if (Age >= 0)
		{
			const double T = double(Age++) / Hz;
			// In at once, held for a moment, and gone before the next block.
			const float Goal = Peak * float(T < 0.07 ? 1 : std::max(0.0, 1 - (T - 0.07) / (Length - 0.07)));
			Amount += (Goal - Amount) * 0.012f;
			if (Tick-- == 0)
			{
				Tick = 15;
				const double Along = std::min(1.0, T / Length), Low = 320, High = 5200;
				// A sideways cut opens halfway and comes back.
				const double At = Up > 0 ? Along : Up < 0 ? 1 - Along : 0.3 + 0.5 * std::sin(3.14159265 * Along);
				const double G = std::tan(3.14159265 * Low * std::pow(High / Low, At) / Hz);
				A1 = float(1 / (1 + G * (G + Narrow)));
				A2 = float(G) * A1;
				A3 = float(G) * A2;
			}
			for (int C = 0; C < 2; C++)
			{
				float (&Z)[2] = State[C];
				const float X = V[C] - Z[1], Band = A1 * Z[0] + A2 * X, Bass = Z[1] + A2 * Z[0] + A3 * X;
				Z[0] = 2 * Band - Z[0];
				Z[1] = 2 * Bass - Z[1];
				Wet[C] = Band * Narrow * Boost * Amount;
				V[C] = V[C] * (1 - 0.6f * Amount) + Wet[C];
			}
			if (T > Length + 0.05)
			{
				Age = -1;
				Amount = 0;
				for (auto& Each : State) Each[0] = Each[1] = 0;
			}
		}
		if (!Ringing) return;
		Ringing--;
		const size_t Size = Tail.size() / 2, From = (Head + Size - Delay) % Size;
		for (int C = 0; C < 2; C++)
		{
			const float Back = Tail[From * 2 + size_t(C)];
			Tail[Head * 2 + size_t(C)] = Wet[C] * Sent + Back * 0.4f;
			V[C] += Back * 0.6f;
		}
		Head = (Head + 1) % Size;
		if (!Ringing) std::fill(Tail.begin(), Tail.end(), 0.f);
	}

private:
	static constexpr float Narrow = 0.45f, Boost = 2.4f;
	double Hz = 48000;
	float Amount = 0, Peak = 0, Up = 0, Sent = 0, A1 = 0, A2 = 0, A3 = 0;
	float State[2][2] = {};
	long long Age = -1;
	int Tick = 0;
	std::vector<float> Tail;
	size_t Head = 0, Delay = 1, Ringing = 0;
};
}
