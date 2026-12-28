#include "CrossfadeCore.h"
#include "CrossfadeFFT.h"
#include "CrossfadePattern.h"
#include "CrossfadeStage.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numeric>

namespace crossfade
{
namespace
{
// Work in 5 ms frames, for beats from 80 to 160 a minute.
constexpr int RATE = 200;
constexpr int SHORTEST = RATE * 60 / 160;
constexpr int LONGEST = RATE * 60 / 80;
constexpr double PI2 = 6.283185307179586476925;

using Floats = std::vector<float>;
using Doubles = std::vector<double>;
using Signals = Sounds;

long long Round(double V) { return (long long)std::floor(V + 0.5); }
double At(const Floats& V, long long I) { return I >= 0 && I < (long long)V.size() ? V[(size_t)I] : 0.0; }
template <class T> double Average(const std::vector<T>& V)
{
	double Sum = 0;
	for (T X : V) Sum += X;
	return Sum / std::max<size_t>(1, V.size());
}
double OrOne(double V) { return V ? V : 1; }

// Find where syllables begin. A voice sits in the middle of the mix, and holds
// clear tones for a while, where a drum is a burst of noise that dies at once.
Floats Syllables(const std::vector<Floats>& Channels, double Rate, int Frames, double Power)
{
	constexpr int Hop = 2, Past = 3, Ahead = 2, Kept = Past + Ahead + 1;
	const int Size = 1 << (int)Round(std::log2(Rate * 0.046));
	const FFT Transform(Size);
	const int From = std::max(6, (int)(220 * Size / Rate)), To = std::min(Size / 2 - 6, (int)(3600 * Size / Rate));
	Floats Out(Frames), Rises(Frames / Hop + 1), Swell(Rises.size());
	if (To <= From) return Out;
	const double Gain = 20 / (Size * std::sqrt(Power));
	Doubles Shape(Size), Re(Size), Im(Size), Loud(Size / 2);
	for (int I = 0; I < Size; I++) Shape[I] = 0.5 - 0.5 * std::cos(PI2 * I / Size);
	std::vector<Floats> Tones(Kept, Floats(Size / 2));
	for (int I = 0; I < (int)Rises.size() + Ahead; I++)
	{
		const long long Start = Round(double(I) * Hop / RATE * Rate) - Size / 2;
		for (int K = 0; K < Size; K++)
		{
			Re[K] = At(Channels[0], Start + K) * Shape[K];
			Im[K] = Channels.size() > 1 ? At(Channels[1], Start + K) * Shape[K] : Re[K];
		}
		Transform.Run(Re, Im);
		for (int K = From - 6; K < To + 6; K++)
		{
			// Take the two channels apart again, to keep only what they share.
			const int M = Size - K;
			const double Lr = Re[K] + Re[M], Li = Im[K] - Im[M], Rr = Im[K] + Im[M], Ri = Re[M] - Re[K];
			Loud[K] = std::log1p(Gain * std::max(0.0, std::hypot(Lr + Rr, Li + Ri) - std::hypot(Lr - Rr, Li - Ri)));
		}
		Floats& Now = Tones[I % Kept];
		double Around = 0;
		for (int K = From - 5; K < From + 5; K++) Around += Loud[K];
		for (int K = From; K < To; K++)
		{
			Around += Loud[K + 5];
			Now[K] = (float)std::max(0.0, Loud[K] - Around / 11);
			Around -= Loud[K - 5];
		}
		if (I < (int)Swell.size()) { double Sum = 0; for (int K = From; K < To; K++) Sum += Now[K]; Swell[I] = float(Sum / (To - From)); }
		if (I < Kept - 1) continue;
		const Floats& Middle = Tones[(I - Ahead) % Kept];
		const Floats& Before = Tones[(I - Ahead - Past) % Kept];
		double Sum = 0;
		for (int K = From; K < To; K++) Sum += std::max(0.0f, std::min(Now[K], Middle[K]) - Before[K]);
		if (I - Ahead < (int)Rises.size()) Rises[I - Ahead] = float(Sum / (To - From));
	}
	// The voice swells once in each syllable, and dips before the next.
	Floats Smooth(Swell.size());
	for (int I = 0; I < (int)Swell.size(); I++)
	{
		double Sum = 0, Weight = 0;
		for (int J = -4; J <= 4; J++) if (I + J >= 0 && I + J < (int)Swell.size()) { const double W = 5 - std::abs(J); Sum += W * Swell[I + J]; Weight += W; }
		Smooth[I] = float(Sum / Weight);
	}
	const double Usual = Average(Smooth);
	double Spread = 0;
	for (float V : Smooth) Spread += (V - Usual) * (V - Usual) / Smooth.size();
	// Only a swell that stands out from the song counts.
	const double Dip = 0.2 * std::sqrt(Spread);
	if (Dip <= 1e-6) return Out;
	double Total = 0;
	int Count = 0, Low = 0, High = 0;
	bool bRising = true;
	for (int I = 1; I < (int)Smooth.size(); I++)
	{
		if (bRising)
		{
			if (Smooth[I] > Smooth[High]) High = I;
			if (Smooth[I] < Smooth[Low] && Smooth[High] - Smooth[Low] < Dip) Low = High = I;
			if (Smooth[High] - Smooth[I] < Dip || Smooth[High] - Smooth[Low] < Dip) continue;
			// It begins where the attack is sharpest.
			int Best = Low;
			for (int J = Low; J <= High; J++) if (Rises[J] > Rises[Best]) Best = J;
			float& Mark = Out[(size_t)std::min(Frames - 1, Best * Hop)];
			Mark = Smooth[High] - Smooth[Low];
			Total += Mark;
			Count++;
			bRising = false;
			Low = I;
		}
		else if (Smooth[I] < Smooth[Low]) Low = I;
		else if (Smooth[I] - Smooth[Low] >= Dip) { bRising = true; High = I; }
	}
	for (float& V : Out) V = float(V * Count / std::max(1e-9, Total));
	return Out;
}

// Measure how suddenly each part of the spectrum gets louder. Judging every
// frequency on its own finds drums in dense, compressed mixes where overall
// loudness barely moves. The kick and snare ranges later separate beats from
// offbeats.
Signals Attacks(const std::vector<const float*>& Input, size_t Length, double SampleRate)
{
	const int Frames = (int)std::ceil(Length / SampleRate * RATE);
	Signals Out{ Floats(Frames), Floats(Frames), Floats(Frames), Floats(Frames), {} };

	// Average down to about 22 kHz. Higher frequencies add little but time.
	const int Skip = (int)std::max(1LL, Round(SampleRate / 22050));
	const double Rate = SampleRate / Skip;
	const long long Count = (long long)(Length / Skip);
	double Power = 0;
	std::vector<Floats> Channels;
	for (size_t C = 0; C < std::min<size_t>(2, Input.size()); C++)
	{
		Floats Samples(Count);
		for (long long I = 0; I < Count; I++)
		{
			double Sum = 0;
			for (int J = 0; J < Skip; J++) Sum += Input[C][I * Skip + J];
			Samples[I] = float(Sum / Skip);
			Power += double(Samples[I]) * Samples[I];
		}
		Channels.push_back(std::move(Samples));
	}
	if (!Power) return Out;
	Out.Voice = Syllables(Channels, Rate, Frames, Power / (double(Count) * Channels.size()));

	const int Size = 1 << (int)Round(std::log2(Rate * 0.023));
	const FFT Transform(Size);
	Doubles Shape(Size), Re(Size), Im(Size);
	for (int I = 0; I < Size; I++) Shape[I] = 0.5 - 0.5 * std::cos(PI2 * I / Size);
	// Compress relative to the track's own level so quiet masters work too.
	const double Gain = 20 / (Size * std::sqrt(Power / (double(Count) * Channels.size())));
	auto Bin = [&](double Hz) { return (int)std::min<long long>(Size / 2, std::max(1LL, Round(Hz * Size / Rate))); };
	const int Low[2] = { Bin(30), Bin(170) + 1 }, Mid[2] = { Bin(900), Bin(5000) }, High[2] = { Bin(6500), Size / 2 };
	Floats Older(Size / 2), Old(Size / 2), Current(Size / 2);
	for (int I = -2; I <= Frames; I++)
	{
		// The 23 ms window senses an attack about 4 ms before it lands, so read late.
		const long long Start = Round((double(I) / RATE - 0.004) * Rate) - Size / 2;
		for (int K = 0; K < Size; K++)
		{
			Re[K] = At(Channels[0], Start + K) * Shape[K];
			Im[K] = Channels.size() > 1 ? At(Channels[1], Start + K) * Shape[K] : 0;
		}
		// Two real channels share one complex transform. Adding the mirrored
		// bins recovers their combined power, even if they are out of phase.
		Transform.Run(Re, Im);
		for (int K = 1; K < Size / 2; K++)
		{
			const int M = Size - K;
			Current[K] = (float)std::log1p(Gain * std::sqrt(Re[K] * Re[K] + Im[K] * Im[K] + Re[M] * Re[M] + Im[M] * Im[M]));
		}
		if (I >= 0 && I < Frames)
		{
			double Sum = 0;
			for (int K = Low[0]; K < Mid[1]; K++) Sum += Current[K];
			Out.Level[I] = float(Sum / std::max(1, Mid[1] - Low[0]));
		}
		if (I > 0)
		{
			auto Rise = [&](int From, int To)
			{
				double Sum = 0;
				for (int K = From; K < To; K++) Sum += std::max(0.0, double(Current[K]) - Older[K]);
				return To > From ? Sum / (To - From) : 0;
			};
			Out.Flux[I - 1] = (float)Rise(1, Size / 2);
			Out.Kick[I - 1] = (float)Rise(Low[0], Low[1]);
			// A hat is mostly hiss. A snare or clap has as much energy below it.
			Out.Snare[I - 1] = (float)std::max(0.0, Rise(Mid[0], Mid[1]) - 0.7 * Rise(High[0], High[1]));
		}
		std::swap(Older, Old);
		std::swap(Old, Current);
	}
	return Out;
}

constexpr double Divisions[3][2] = { { 1, 1 }, { 2, 1 }, { 4, 0.6 } };

// Measure how strongly attacks pulse at each candidate tempo and at its half
// and quarter beats. A tempo in a 2:3 or 3:4 ratio with the music can share
// its bars, but its subdivisions fall between the notes.
double EstimatePeriod(const Floats& Flux)
{
	const double Mean = Average(Flux);
	if (!Mean) return 0;
	const long long Length = Flux.size();
	const long long Windows = std::max(1LL, Round(double(Length) / std::min<long long>(Length, 12 * RATE)));
	double Best = 0, Period = 0;
	for (double Bpm = 80; Bpm <= 160; Bpm += 0.5)
	{
		double Score = 0;
		for (const auto& [Division, Weight] : Divisions)
		{
			const double Angle = PI2 * Bpm * Division / (60 * RATE), StepX = std::cos(Angle), StepY = std::sin(Angle);
			// Separate windows let tempo drift without cancelling its own pulse.
			for (long long W = 0; W < Windows; W++)
			{
				double X = 1, Y = 0, Re = 0, Im = 0;
				for (long long I = W * Length / Windows; I < (W + 1) * Length / Windows; I++)
				{
					Re += (Flux[I] - Mean) * X;
					Im += (Flux[I] - Mean) * Y;
					const double NextX = X * StepX - Y * StepY;
					Y = X * StepY + Y * StepX;
					X = NextX;
				}
				Score += Weight * std::hypot(Re, Im);
			}
		}
		if (Score > Best) { Best = Score; Period = 60 * RATE / Bpm; }
	}
	return Period;
}

// Overlay every beat. Triangular smoothing tolerates loose playing.
template <class T> Doubles Fold(const std::vector<T>& Signal, double Period)
{
	const int N = (int)Round(Period);
	Doubles Bins(N), Out(N);
	for (size_t I = 0; I < Signal.size(); I++)
		Bins[(size_t)std::floor(std::fmod(double(I), Period) * N / Period) % N] += Signal[I];
	for (int I = 0; I < N; I++)
		for (int J = -3; J <= 3; J++) Out[I] += Bins[(I + J + N) % N] * (4 - std::abs(J));
	return Out;
}

struct Peak { double Phase, Contrast; };
Peak Sharpest(const Doubles& Bins)
{
	const auto Top = std::max_element(Bins.begin(), Bins.end());
	return { double(Top - Bins.begin()) / Bins.size(), *Top / OrOne(Average(Bins)) };
}

struct Pulse { double Period, Phase, Swing = 0; };

// Pulses that stay in phase through the whole track give the exact tempo.
// Sum short blocks once, then rotate those sums to try each nearby tempo.
Pulse Refine(const Floats& Flux, double Coarse)
{
	const int Block = 2 * RATE;
	const int Length = (int)Flux.size();
	const double Mean = Average(Flux);
	std::vector<std::pair<double, double>> Sums[3];
	for (int D = 0; D < 3; D++)
	{
		const double Angle = PI2 * Divisions[D][0] / Coarse;
		for (int Start = 0; Start < Length; Start += Block)
		{
			double Re = 0, Im = 0;
			for (int I = Start; I < std::min(Start + Block, Length); I++)
			{
				Re += (Flux[I] - Mean) * std::cos(Angle * I);
				Im += (Flux[I] - Mean) * std::sin(Angle * I);
			}
			Sums[D].push_back({ Re, Im });
		}
	}
	double Best = 0, Period = Coarse;
	const int Steps = (int)std::ceil(Length / Coarse);
	for (int K = -Steps; K <= Steps; K++)
	{
		// Cover 0.6% either side, in steps far smaller than one beat of drift.
		const double Change = 0.006 * K / Steps;
		double Score = 0;
		for (int D = 0; D < 3; D++)
		{
			const double Turn = PI2 * Divisions[D][0] * Change / Coarse;
			double X = 0, Y = 0;
			for (size_t W = 0; W < Sums[D].size(); W++)
			{
				const double Angle = Turn * (W + 0.5) * Block, C = std::cos(Angle), S = std::sin(Angle);
				X += Sums[D][W].first * C - Sums[D][W].second * S;
				Y += Sums[D][W].first * S + Sums[D][W].second * C;
			}
			Score += Divisions[D][1] * std::hypot(X, Y);
		}
		if (Score > Best) { Best = Score; Period = Coarse / (1 + Change); }
	}
	return { Period, Sharpest(Fold(Flux, Period)).Phase * Period };
}

// Triplets also pulse at 2, 4/3 and 2/3 times their real tempo. Prefer a slower
// or swung beat only if its thirds are played, its halves are not, and kicks
// and snares gather on it more tightly.
bool CorrectRatio(Pulse& Found, const Signals& In)
{
	const double Period = Found.Period, Kicks = OrOne(Average(In.Kick)), Snares = OrOne(Average(In.Snare));
	Floats Drums(In.Kick.size());
	for (size_t I = 0; I < Drums.size(); I++) Drums[I] = float(In.Kick[I] / Kicks + In.Snare[I] / Snares);
	double Best = 1.1 * Sharpest(Fold(Drums, Period)).Contrast;
	bool bFound = false;
	for (double Ratio : { 2.0, 1.5, 0.75 })
	{
		const double Candidate = Period * Ratio;
		if (Candidate < SHORTEST || Candidate > RATE * 60.0 / 53) continue;
		const Peak Top = Sharpest(Fold(Drums, Candidate));
		if (Top.Contrast <= Best) continue;
		const Doubles Bins = Fold(In.Flux, Candidate);
		auto Near = [&](double F)
		{
			const long long Index = Round((Top.Phase + F) * Bins.size());
			double Peak = 0;
			for (int J = -2; J <= 2; J++) Peak = std::max(Peak, Bins[(Index + J) % Bins.size()]);
			return Peak;
		};
		double Late = 0, Swing = 0;
		for (double F : { 0.60, 0.63, 0.667 }) if (Near(F) > Late) { Late = Near(F); Swing = F; }
		const double Played = Average(Bins);
		if (Late > 1.4 * Near(0.5) && Late > 1.2 * Played && (Ratio < 1 || (Near(0.333) > Played && Near(0.5) < Played)))
		{
			Best = Top.Contrast;
			Found = { Candidate, Top.Phase * Candidate, Swing };
			bFound = true;
		}
		else if (Ratio != 2 && Top.Contrast > 1.3 * Best)
		{
			// Much tighter drums also expose a plain 2:3 or 3:4 tempo error.
			Best = Top.Contrast;
			const double Step = Candidate > LONGEST ? Candidate / 2 : Candidate;
			Found = { Step, std::fmod(Top.Phase * Candidate, Step) };
			bFound = true;
		}
	}
	return bFound;
}

// Compare the constant grid with a path through the local attacks, which can
// follow tempo changes. Returns nothing if the grid is already good enough.
Doubles TrackBeats(const Floats& Flux, double Period, double Phase)
{
	const int Length = (int)Flux.size();
	Floats Pulse(Length);
	// Scale each four-second section on its own so that the loudest chorus
	// doesn't drown out a quieter tempo change.
	for (int Start = 0; Start < Length; Start += 4 * RATE)
	{
		const int End = std::min(Start + 4 * RATE, Length);
		double Peak = 0, Sum = 0;
		for (int I = Start; I < End; I++)
		{
			double Energy = 0;
			for (int J = -3; J <= 3; J++) Energy += At(Flux, I + J) * (4 - std::abs(J));
			Peak = std::max(Peak, Energy);
			Sum += Energy;
			Pulse[I] = (float)Energy;
		}
		const double Mean = Sum / (End - Start);
		for (int I = Start; I < End; I++) Pulse[I] = float(std::max(0.0, Pulse[I] - Mean) / std::max(1e-6, Peak - Mean));
	}

	// For each possible beat, keep the strongest path leading to it. Penalize
	// abrupt changes, but let a sustained new pulse win.
	Floats Score(Length);
	std::vector<int> Interval(Length);
	const double Cost = 0.08;
	int Tail = Length - LONGEST;
	for (int I = 0; I < Length; I++)
	{
		double Best = I < LONGEST ? Pulse[I] : -std::numeric_limits<double>::infinity();
		for (int Lag = SHORTEST; Lag <= LONGEST && Lag <= I; Lag++)
		{
			const int Prev = I - Lag;
			const double Change = (Lag - (Interval[Prev] ? Interval[Prev] : Lag)) / Period;
			const double Distance = (Lag - Period) / Period;
			const double Value = Score[Prev] + Pulse[I] * (1 + 0.5 * Distance)
				- std::min(0.5, 24 * Change * Change) - 0.5 * Distance * Distance;
			if (Value > Best) { Best = Value; Interval[I] = Lag; }
		}
		Score[I] = float(Best - Cost);
		if (I >= Length - LONGEST && Score[I] > Score[Tail]) Tail = I;
	}

	double Steady = 0;
	for (double I = Phase; Round(I) < Length; I += Period)
	{
		double Peak = 0;
		for (int J = -8; J <= 8; J++) Peak = std::max(Peak, At(Pulse, Round(I) + J));
		Steady += Peak - Cost;
	}
	if (Score[Tail] <= Steady + 0.1 * Length / Period) return {};
	Doubles Beats;
	for (int I = Tail; I >= 0; I -= Interval[I])
	{
		Beats.push_back(double(I) / RATE);
		if (!Interval[I]) break;
	}
	std::reverse(Beats.begin(), Beats.end());
	return Beats;
}

// The strongest frame within 15 ms of a fraction of each beat.
Doubles Strengths(const Floats& Signal, const Doubles& Beats, double Fraction)
{
	Doubles Out;
	for (size_t I = 0; I + 1 < Beats.size(); I++)
	{
		const long long Index = Round((Beats[I] + Fraction * (Beats[I + 1] - Beats[I])) * RATE);
		double Peak = 0;
		for (long long J = Index - 3; J <= Index + 3; J++) Peak = std::max(Peak, At(Signal, J));
		Out.push_back(Peak);
	}
	return Out;
}

// Hats and syncopated bass can outline the offbeats more sharply than the
// beats. Kicks and snares, especially a snare that returns every two or four
// beats, tell them apart. Move only when the evidence is clear.
void AlignToDrums(Doubles& Beats, const Signals& In)
{
	double Evidence[4][4], Scores[4] = {};
	for (int F = 0; F < 4; F++)
	{
		const Doubles Kicks = Strengths(In.Kick, Beats, F * 0.25), Hits = Strengths(In.Snare, Beats, F * 0.25);
		double Steady = std::numeric_limits<double>::infinity(), Backbeat = 0;
		for (int K = 0; K < 4; K++)
		{
			Doubles KickPart, HitPart;
			for (size_t I = K; I < Kicks.size(); I += 4) { KickPart.push_back(Kicks[I]); HitPart.push_back(Hits[I]); }
			// A kick on all four beats is as telling as a regular backbeat.
			Steady = std::min(Steady, Average(KickPart));
			Backbeat = std::max(Backbeat, Average(HitPart));
		}
		Evidence[F][0] = Average(Kicks); Evidence[F][1] = Steady;
		Evidence[F][2] = Average(Hits); Evidence[F][3] = Backbeat;
	}
	for (int K = 0; K < 4; K++)
	{
		const double Total = OrOne((Evidence[0][K] + Evidence[1][K] + Evidence[2][K] + Evidence[3][K]) / 4);
		for (int F = 0; F < 4; F++) Scores[F] += Evidence[F][K] / Total;
	}
	const int Best = int(std::max_element(Scores, Scores + 4) - Scores);
	if (Best == 0 || Scores[Best] < Scores[0] * 1.08) return;
	Doubles Moved;
	for (size_t I = 0; I < Beats.size(); I++)
	{
		const double Gap = I + 1 < Beats.size() ? Beats[I + 1] - Beats[I] : Beats[I] - Beats[I - 1];
		Moved.push_back(Beats[I] + Best * 0.25 * Gap);
	}
	const double First = Moved[0] - (Beats[1] - Beats[0]);
	if (First >= 0) Moved.insert(Moved.begin(), First);
	Beats = std::move(Moved);
}

// Nudge the grid by up to 40 ms to stay centred on the pulse as it drifts.
// Each step covers eight beats, so single early or late hits have no effect,
// and passages without a clear pulse inherit the timing around them.
void FollowPulse(Doubles& Beats, const Floats& Flux)
{
	constexpr int Reach = 8, Step = 8, Lags = 2 * Reach + 1;
	const int Count = (int)Beats.size();
	std::vector<Doubles> Rows;
	for (int Start = 0; Start < Count; Start += Step)
	{
		Doubles Row(Lags);
		for (int B = std::max(0, Start - Step / 2); B < std::min(Count, Start + Step * 3 / 2); B++)
		{
			const double Gap = B + 1 < Count ? Beats[B + 1] - Beats[B] : 0;
			for (int Half = 0; Half < 2; Half++)
			{
				const double Weight = Half ? (Gap ? 0.5 : 0) : 1;
				const long long Index = Round((Beats[B] + (Half ? Gap / 2 : 0)) * RATE);
				for (int L = 0; L < Lags; L++)
				{
					const long long I = Index + L - Reach;
					Row[L] += Weight * (At(Flux, I - 1) + 2 * At(Flux, I) + At(Flux, I + 1));
				}
			}
		}
		const double Mean = Average(Row);
		for (double& V : Row) V = Mean ? V / Mean : 0;
		Rows.push_back(Row);
	}
	// Choose the strongest smooth path through the lags.
	std::vector<std::vector<int>> Back;
	Doubles Score = Rows[0];
	for (size_t R = 1; R < Rows.size(); R++)
	{
		std::vector<int> Links(Lags);
		Doubles Next(Lags);
		for (int L = 0; L < Lags; L++)
		{
			double Best = -std::numeric_limits<double>::infinity();
			for (int P = 0; P < Lags; P++)
			{
				const double Value = Score[P] - 0.4 * std::abs(P - L);
				if (Value > Best) { Best = Value; Links[L] = P; }
			}
			Next[L] = Best + Rows[R][L];
		}
		Back.push_back(Links);
		Score = Next;
	}
	std::vector<int> Path(Rows.size());
	Path.back() = int(std::max_element(Score.begin(), Score.end()) - Score.begin());
	for (size_t R = Back.size(); R-- > 0;) Path[R] = Back[R][Path[R + 1]];
	for (int B = 0; B < Count; B++)
	{
		const double R = std::max(0.0, std::min(Path.size() - 1.0, (B - Step / 2) / double(Step)));
		const size_t I = (size_t)R, N = std::min(I + 1, Path.size() - 1);
		Beats[B] = std::max(0.0, Beats[B] + (Path[I] + (R - I) * (Path[N] - Path[I]) - Reach) / RATE);
	}
}

// Find where offbeats fall in a shuffle. Straight music returns 0.5.
double MeasureSwing(const Doubles& Beats, const Floats& Flux)
{
	const double Straight = Average(Strengths(Flux, Beats, 0.5)), Played = 0.35 * Average(Strengths(Flux, Beats, 0));
	double Best = 0, Swing = 0.5;
	for (double F = 0.58; F <= 0.70; F += 0.01)
	{
		const double Strength = Average(Strengths(Flux, Beats, F));
		if (Strength > Best) { Best = Strength; Swing = F; }
	}
	return Best > 1.4 * Straight && Best > Played ? Swing : 0.5;
}

// Each row is two bars of eighth notes. B is a chord, or a centre cut in solo.
const std::vector<const char*>& Phrases(Difficulty Level)
{
	static const std::vector<const char*> Rows[] = {
		{ "L-R-LR--B---L-R-", "L-R-LR--R-L-RL--", "B---L-R-B---R-L-", "L-R-LRLRB---R-L-",
		  "LR--L-R-RL--R-L-", "B-L-R-B-LR--RL--", "L-R-L-R-B---B---", "LRLRB---RLRLB---" },
		{ "L-RLR-LRL-R-B---", "R-LRL-RLR-L-B---", "LRLRL-R-LRLRL-R-", "B---LRLR-LRL-R--" },
		{ "LRLRLRL-B-LRLRL-", "RLRLRLR-B-RLRLR-", "LRLRL-B-LRLRL-B-", "LRLRLRLRLRLRLRL-" },
	};
	return Rows[(int)Level];
}
constexpr double Paths[8][2] = {
	{ 0.28, -0.41 }, { 0.42, -0.63 }, { 0.62, -0.37 }, { 0.33, -0.20 },
	{ 0.46, -0.40 }, { 0.28, -0.58 }, { 0.74, -0.52 }, { 0.38, -0.24 },
};
constexpr double Reach = CubeSize / 2 + 0.03;
// A blade cuts a little wider than it looks, and a little past its tip.
constexpr double Generous = 0.01, PastTip = 0.05;
constexpr double MinSwingSpeed = 0.45;
constexpr double SameWay = 0.34; // Within 70 degrees of the arrow
constexpr double Settled = 0.05; // Seconds of movement that show which way a swing goes
constexpr double RealSwing = 1.5, RealTurn = 20, Slash = 3; // Metres a second, degrees, and a speed that needs no turn. Less is drifting, not cutting
constexpr double StillNear = 0.08; // Seconds after the beat that any block is still in front of the player
constexpr double CatchUp = 0.12; // Seconds from the beat for a cut that puts a player back in step
// What each further miss in a row costs, against the first. A bad moment shouldn't end a good song.
constexpr double Easing[] = { 1, 0.8, 0.6, 0.45, 0.35 };
constexpr double Brush = 4; // Metres a second. A slower touch against the arrow is no mistake
constexpr double FullSwing = 60, Remembered = 0.4; // Degrees and seconds before a cut

double Length(const Blade& B) { return std::hypot(B.Tip.X - B.Base.X, B.Tip.Y - B.Base.Y, B.Tip.Z - B.Base.Z); }

// Sweep points along the blade through a moving box. Each point's motion
// between frames is continuous, so a fast cut can cross the entire cube.
struct Contact
{
	double Delta = std::numeric_limits<double>::infinity();
	double Aside = 1; // How far the cut passes from the centre
	bool bWrongWay = false;
	double Speed = 0; // Of the part of the blade that touched it
	double Turned = 0; // Degrees from the arrow
};
// Earlier is where the blade was a moment ago. A hand trembles from one frame to the next, so the
// way it went since then counts too.
Contact FindCut(const Note& N, const Blade& Before, const Blade& Now, const Blade& Earlier, double Start, double Dt)
{
	const double Target = (N.Time - Start) / Dt;
	const double Earliest = std::max(0.0, Target - Window / Dt), Latest = std::min(1.0, Target + N.Until / Dt);
	// A block that waits for its cut is out of reach by then, so it is judged where it was last within reach.
	const double Near = HitZ + N.Speed * (N.Until > Window ? std::min(Start - N.Time, StillNear) : Start - N.Time);
	const double Coming = N.Until > Window && Start - N.Time >= StillNear ? 0 : N.Speed * Dt;
	const int Steps = std::max(1, (int)std::ceil(std::max(Length(Before), Length(Now)) / 0.06));
	const double Close = Reach + Generous + Now.Loose;
	Contact Right, Wrong;
	Wrong.bWrongWay = true;
	// Measure from the block, turned to match it.
	const double Turn = IsTilted(N.Cut) ? std::sqrt(0.5) : 0, Keep = Turn ? Turn : 1;
	auto Local = [&](const Vec& V) { const double X = V.X - N.Position.X, Y = V.Y - N.Position.Y; return Vec{ X * Keep + Y * Turn, Y * Keep - X * Turn, V.Z }; };
	const Vec Facing = Direction(N.Cut), Way{ Facing.X * Keep + Facing.Y * Turn, Facing.Y * Keep - Facing.X * Turn };
	const Vec From0 = Local(Before.Base), From1 = Local(Before.Tip), To0 = Local(Now.Base), To1 = Local(Now.Tip), Was0 = Local(Earlier.Base), Was1 = Local(Earlier.Tip);
	const double* B0 = &From0.X; const double* B1 = &From1.X;
	const double* C0 = &To0.X; const double* C1 = &To1.X;
	for (int I = 0; I <= Steps; I++)
	{
		const double U = double(I) / Steps * (1 + PastTip);
		double Enter = Earliest, Exit = Latest, Froms[3], Travels[3];
		bool bMiss = false;
		for (int A = 0; A < 3 && !bMiss; A++)
		{
			double& From = Froms[A];
			double& Travel = Travels[A];
			From = B0[A] + (B1[A] - B0[A]) * U;
			Travel = C0[A] + (C1[A] - C0[A]) * U - From;
			if (A == 2)
			{
				From -= Near;
				Travel -= Coming;
			}
			if (std::abs(Travel) < 1e-8) bMiss = std::abs(From) > Close;
			else
			{
				const double X = (-Close - From) / Travel, Y = (Close - From) / Travel;
				Enter = std::max(Enter, std::min(X, Y));
				Exit = std::min(Exit, std::max(X, Y));
				bMiss = Exit < Enter;
			}
		}
		// Only lateral swing counts. A cube flying down the blade or a resting
		// controller's tracking jitter earns nothing.
		if (bMiss) continue;
		const double Moved = std::hypot(Travels[0], Travels[1]);
		if (Moved < MinSwingSpeed * Dt) continue;
		const double Dx = To0.X + (To1.X - To0.X) * U - Was0.X - (Was1.X - Was0.X) * U, Dy = To0.Y + (To1.Y - To0.Y) * U - Was0.Y - (Was1.Y - Was0.Y) * U;
		const double Along = std::max((Travels[0] * Way.X + Travels[1] * Way.Y) / Moved, (Dx * Way.X + Dy * Way.Y) / std::max(1e-9, std::hypot(Dx, Dy)));
		const bool bRight = N.Cut == AnyWay || Along >= SameWay;
		Contact& Best = bRight ? Right : Wrong;
		const double Delta = (std::max(Enter, std::min(Exit, Target)) - Target) * Dt;
		if (std::abs(Delta) < std::abs(Best.Delta)) Best.Delta = Delta;
		if (Moved / Dt > Best.Speed) { Best.Speed = Moved / Dt; Best.Turned = std::acos(std::clamp(Along, -1.0, 1.0)) * 57.29578; }
		Best.Aside = std::min(Best.Aside, std::abs(Froms[0] * Travels[1] - Froms[1] * Travels[0]) / Moved);
	}
	return std::isfinite(Right.Delta) ? Right : Wrong;
}

double Dot(const Vec& A, const Vec& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
Vec Mix(const Vec& A, const Vec& B, double U) { return { A.X + (B.X - A.X) * U, A.Y + (B.Y - A.Y) * U, A.Z + (B.Z - A.Z) * U }; }
Vec Unit(const Vec& V) { const double L = std::max(1e-9, std::sqrt(Dot(V, V))); return { V.X / L, V.Y / L, V.Z / L }; }
}

Vec Direction(int Cut)
{
	constexpr double D = 0.70710678;
	static const Vec Ways[8] = { { 1, 0 }, { D, D }, { 0, 1 }, { -D, D }, { -1, 0 }, { -D, -D }, { 0, -1 }, { D, -D } };
	return Cut < 0 ? Vec{} : Ways[Cut % 8];
}

Tempo AnalyzeTempo(const std::vector<const float*>& Channels, size_t Count, double SampleRate)
{
	const double Duration = Count / SampleRate;
	Signals In = Attacks(Channels, Count, SampleRate);
	const double Coarse = EstimatePeriod(In.Flux);
	Pulse Found = Coarse ? Refine(In.Flux, Coarse) : Pulse{ RATE / 2.0, 0 };
	const bool bCorrected = Coarse && CorrectRatio(Found, In);
	// A peak just before zero is a downbeat at the start of the file.
	const double Offset = (Found.Phase > Found.Period - 3 ? Found.Phase - Found.Period : Found.Phase) / RATE;
	Tempo Out;
	Out.Bpm = 60 * RATE / Found.Period;
	if (Coarse && Duration >= 6 && Found.Period <= LONGEST) Out.Beats = TrackBeats(In.Flux, Found.Period, Offset * RATE);
	if (!Out.Beats.empty()) Out.Bpm = 60 * (Out.Beats.size() - 1) / (Out.Beats.back() - Out.Beats[0]);
	else for (int I = 0; Offset + I * Found.Period / RATE < Duration; I++)
		Out.Beats.push_back(std::max(0.0, Offset + I * Found.Period / RATE));
	if (Coarse && Out.Beats.size() >= 8)
	{
		AlignToDrums(Out.Beats, In);
		while (Out.Beats.back() >= Duration) Out.Beats.pop_back();
		FollowPulse(Out.Beats, In.Flux);
		Out.Swing = bCorrected && Found.Swing ? Found.Swing : MeasureSwing(Out.Beats, In.Flux);
		Out.Heard = std::move(In);
	}
	Out.Offset = Out.Beats.empty() ? 0 : Out.Beats[0];
	return Out;
}

Extent FindMusic(const Tempo& Found, double Duration)
{
	const Extent Whole{ 0, Duration };
	const Doubles& Beats = Found.Beats;
	const int Count = (int)Beats.size();
	if (Found.Heard.Flux.empty() || Count < 64) return Whole;
	// How suddenly it gets louder on each beat, or halfway to the next.
	auto Near = [&](double Time)
	{
		double Most = 0;
		for (long long I = Round(Time * SoundRate) - 6, Last = I + 12; I <= Last; I++) Most = std::max(Most, (double)At(Found.Heard.Flux, I));
		return Most;
	};
	Doubles Hit(Count);
	for (int I = 0; I < Count; I++) Hit[I] = std::max(Near(Beats[I]), I + 1 < Count ? Near((Beats[I] + Beats[I + 1]) / 2) : 0);
	Doubles Sorted(Hit.begin() + Count / 4, Hit.end() - Count / 4);
	std::nth_element(Sorted.begin(), Sorted.begin() + Sorted.size() / 2, Sorted.end());
	const double Usual = Sorted[Sorted.size() / 2];
	if (Usual <= 0) return Whole;
	// Music keeps a pulse, so most of the beats around its first and last ones are heard. A word or a slammed door isn't enough.
	auto Pulse = [&](int First, double Least) { int N = 0; for (int I = First; I < First + 8; I++) N += Hit[I] >= Least; return N >= 5; };
	const double Soft = 0.10 * Usual, Firm = 0.15 * Usual;
	int First = 0, Last = Count - 1;
	while (First + 8 < Count && !(Hit[First] >= Soft && Pulse(First, Soft))) First++;
	while (Last >= 8 && !(Hit[Last] >= Firm && Pulse(Last - 7, Firm))) Last--;
	const double Beat = 60 / Found.Bpm;
	Extent Out{ Beats[First] - 0.05, Beats[Last] + std::max(2 * Beat, 1.5) };
	// Not worth a cut, or too much to be sure about.
	if (Out.From < 4 || Out.From > LongestTalk) Out.From = 0;
	if (Duration - Out.To < 4 || Duration - Out.To > LongestTalk) Out.To = Duration;
	return Out.To - Out.From < 30 ? Whole : Out;
}

Tapped TapBeats(const Tempo& Found, const std::vector<double>& Taps, double Duration)
{
	Tapped Out;
	Out.Beat = Found;
	if (Taps.size() < 8) return Out;
	Doubles Gaps;
	for (size_t I = 1; I < Taps.size(); I++) Gaps.push_back(Taps[I] - Taps[I - 1]);
	auto Middle = [](Doubles V) { std::nth_element(V.begin(), V.begin() + V.size() / 2, V.end()); return V[V.size() / 2]; };
	const double Usual = Middle(Gaps);
	if (Usual < 0.15 || Usual > 2) return Out;

	// Fit a steady beat through the taps, allowing for ones that were skipped.
	Doubles Index{ 0 };
	for (double Gap : Gaps) Index.push_back(Index.back() + std::max(1.0, std::round(Gap / Usual)));
	const double MeanI = Average(Index), MeanT = Average(Taps);
	double Top = 0, Bottom = 0;
	for (size_t I = 0; I < Taps.size(); I++) { Top += (Index[I] - MeanI) * (Taps[I] - MeanT); Bottom += (Index[I] - MeanI) * (Index[I] - MeanI); }
	double Period = Top / Bottom, Error = 0;
	const double First = MeanT - MeanI * Period;
	for (size_t I = 0; I < Taps.size(); I++) Error += std::pow(Taps[I] - First - Index[I] * Period, 2);
	if (std::sqrt(Error / Taps.size()) > 0.14 * Period) return Out;

	const Floats& Flux = Found.Heard.Flux;
	// Where, as a fraction of a beat, sounds gather closest to the taps.
	auto Gather = [&](double Each, double Phase)
	{
		if (Flux.empty()) return Phase;
		const Doubles Bins = Fold(Flux, Each * RATE);
		const int N = (int)Bins.size(), Span = std::max(1, int(0.14 * N)), At = (int)Round(Phase * N);
		double Best = -1, Out = Phase;
		for (int J = -Span; J <= Span; J++)
		{
			const double Value = Bins[((At + J) % N + N) % N] * (1 - 0.4 * std::abs(J) / Span);
			if (Value > Best) { Best = Value; Out = double(At + J) / N; }
		}
		return Out;
	};
	auto Part = [](double X) { return X - std::floor(X); };

	// Has the game already found this beat?
	Doubles Nearby, Late;
	for (size_t I = 1; I < Found.Beats.size(); I++)
		if (Found.Beats[I] > Taps[0] - 2 && Found.Beats[I - 1] < Taps.back() + 2) Nearby.push_back(Found.Beats[I] - Found.Beats[I - 1]);
	const double Had = Nearby.empty() ? 0 : Middle(Nearby), Ratio = Had ? Period / Had : 0;
	if (std::abs(Ratio - 1) < 0.035 || std::abs(Ratio - 2) < 0.07 || std::abs(Ratio - 0.5) < 0.018)
	{
		double Re = 0, Im = 0;
		for (double T : Taps)
		{
			const auto Next = std::upper_bound(Found.Beats.begin(), Found.Beats.end(), T);
			if (Next == Found.Beats.begin() || Next == Found.Beats.end()) continue;
			const double P = (T - *(Next - 1)) / (*Next - *(Next - 1));
			Re += std::cos(PI2 * P);
			Im += std::sin(PI2 * P);
		}
		const double Off = Part(std::atan2(Im, Re) / PI2);
		// Tapping twice as fast lands on every beat and every offbeat.
		if (std::abs(Ratio - 0.5) < 0.018 || Off < 0.16 || Off > 0.84) { Out.Result = Tapped::Same; return Out; }
		const double Move = std::abs(Off - 0.5) < 0.16 ? 0.5 : std::abs(Off - 0.25) < 0.09 ? 0.25 : std::abs(Off - 0.75) < 0.09 ? 0.75 : Off;
		Doubles& Beats = Out.Beat.Beats;
		for (size_t I = 0; I < Beats.size(); I++)
		{
			const double Gap = I + 1 < Found.Beats.size() ? Found.Beats[I + 1] - Found.Beats[I] : Found.Beats[I] - Found.Beats[I - 1];
			Beats[I] = Found.Beats[I] + Move * Gap;
		}
		if (const double Early = Beats[0] - (Found.Beats[1] - Found.Beats[0]); Early >= 0) Beats.insert(Beats.begin(), Early);
		Out.Result = Tapped::Moved;
	}
	else
	{
		while (Period * RATE > LONGEST) Period /= 2;
		while (Period * RATE < SHORTEST) Period *= 2;
		double Phase = Part(First / Period);
		if (!Flux.empty())
		{
			// Taps give the tempo to about half a percent. The song gives the rest.
			double Best = 0, Exact = Period;
			for (double Change : { -0.01, 0.0, 0.01 })
			{
				const double Each = Refine(Flux, Period * (1 + Change) * RATE).Period;
				const double Clear = Sharpest(Fold(Flux, Each)).Contrast;
				if (Clear > Best) { Best = Clear; Exact = Each / RATE; }
			}
			// Turn about the middle of the taps, where their timing is surest.
			const double Beat = MeanI * (Top / Bottom) / Period;
			const double Anchor = First + std::round(Beat) * Period;
			Period = Exact;
			Phase = Part(Gather(Period, Part(Anchor / Period)));
		}
		Doubles Steady;
		for (double T = Phase * Period; T < Duration; T += Period) Steady.push_back(T);
		Doubles Followed = Flux.empty() ? Doubles{} : TrackBeats(Flux, Period * RATE, Phase * Period * RATE);
		if (Followed.size() > 8)
		{
			// Follow a changing tempo only if that keeps to the taps.
			double Worst = 0;
			for (double T : Taps)
			{
				double Close = 9;
				for (double B : Followed) Close = std::min(Close, std::abs(B - T));
				Worst += Close / Taps.size();
			}
			if (Worst < 0.13 * Period) Steady = std::move(Followed);
		}
		Out.Beat.Beats = std::move(Steady);
		Out.Beat.Bpm = 60 / Period;
		Out.Result = Tapped::Retimed;
	}
	while (Out.Beat.Beats.size() > 1 && Out.Beat.Beats.back() >= Duration) Out.Beat.Beats.pop_back();
	if (Out.Beat.Beats.size() >= 8 && !Flux.empty())
	{
		FollowPulse(Out.Beat.Beats, Flux);
		Out.Beat.Swing = MeasureSwing(Out.Beat.Beats, Flux);
	}
	Out.Beat.Offset = Out.Beat.Beats[0];
	return Out;
}

std::vector<double> PlayableBeats(const Options& Setup)
{
	// Keep the pulse playable when a detector reports double time or a slow
	// straight song. Avoid filling long breaks with extra notes.
	Doubles Grid;
	const double Swing = Setup.Beat.Swing;
	for (double Time : Setup.Beat.Beats)
	{
		if (Time > Setup.Duration) break;
		if (!Grid.empty())
		{
			const double Gap = Time - Grid.back();
			if (Gap < 0.34) continue;
			if (Swing == 0.5 && !Setup.Tune.bHalf && Gap > 0.85 && Gap <= 1.7) Grid.push_back(Time - Gap / 2);
		}
		Grid.push_back(Time);
	}
	return Grid;
}

Modifiers UsualFor(Difficulty Level)
{
	Modifiers M;
	M.bStrict = M.bQuick = Level != Difficulty::Easy;
	M.Pace = (int)Level;
	M.bWalls = M.bEnergy = Level != Difficulty::Easy;
	M.bBombs = Level == Difficulty::Hard;
	return M;
}

namespace
{
std::vector<Note> MakeNotes(const Options& Setup, const Doubles& Grid, const Way& Middle)
{
	std::vector<Note> Notes;
	int Steps[2] = {};
	const Modifiers Mods = Setup.Mods();
	const double Speed = Mods.Pace == 0 ? 4 : Mods.Pace == 1 ? 5 : 6.5;
	auto Place = [&](double Time, Hand Side, int Lane, double Width, double Y, int Cut)
	{
		Notes.push_back({ (int)Notes.size(), Time, Side, { Middle.At(Time) + Lane * Width * (Setup.Sabers == 1 ? 0.5 : 1), Y, HitZ - Speed * Lead }, Cut, Speed });
		Notes.back().Flow = Cut;
	};
	if (!Setup.Beat.Heard.Flux.empty())
	{
		for (const Step& S : SongPattern(Setup, Grid))
		{
			Place(S.Time, Setup.Sabers == 1 ? Setup.Solo : Hand(S.Side), S.Lane, S.Width, S.Height, S.Cut);
			Note& N = Notes.back();
			N.Hold = S.Hold;
		}
		// A trail runs to the next block for the same saber.
		int Ribbons = 0;
		for (size_t I = 0; I < Notes.size(); I++)
		{
			Note& N = Notes[I];
			if (!N.Hold) continue;
			N.Hold = 0;
			for (size_t J = I + 1; J < Notes.size(); J++)
			{
				Note& To = Notes[J];
				if (To.Side != N.Side) continue;
				if (To.Time - N.Time < 0.85 || To.Time - N.Time > 3.2) break;
				const bool bPair = Notes[J - 1].Time == To.Time || (J + 1 < Notes.size() && Notes[J + 1].Time == To.Time);
				// Leave the saber some way to travel.
				const double Side = N.Side ? 1 : -1;
				if (Setup.Sabers == 2 && !bPair) To.Position.X = Middle.At(To.Time) + Side * (Side * (N.Position.X - Middle.At(N.Time)) < 0.3 ? 0.38 : 0.2);
				N.Hold = To.Time - N.Time;
				N.End = { To.Position.X, To.Position.Y, HitZ };
				N.EndFlow = To.Flow;
				// Two in three have a path to follow: to the side and back, or up and down.
				if (const int Shape = Ribbons++ % 3; Shape != 2 && N.Hold > 1.1)
				{
					const double Far = std::min(0.5, 0.26 * N.Hold);
					(Shape ? N.SwayY : N.SwayX) = Shape ? 0.8 * Far : Side * Far;
				}
				break;
			}
		}
		return Notes;
	}
	// Fixed phrases, for Pulse training and music without a pulse.
	bool bUp[2] = {}, bLastRight = false;
	auto Add = [&](double Time, Hand Side, int Lane, bool bAny)
	{
		const double* Path = Paths[Steps[Side]++ % 8];
		Place(Time, Side, Lane, Path[0], Path[1], bAny ? AnyWay : bUp[Side] ? 2 : 6);
		bUp[Side] = !bAny && !bUp[Side];
	};
	const auto& Rows = Phrases(Setup.Level);
	// Leave four beats clear for the count-in.
	for (int Tick = 0; Tick <= ((int)Grid.size() - 5) * 2; Tick++)
	{
		const char Mark = Rows[Tick / 16 % Rows.size()][Tick % 16];
		if (Mark == '-') continue;
		const double From = Grid[4 + Tick / 2];
		const double Time = Tick % 2 ? From + (Grid[5 + Tick / 2] - From) * Setup.Beat.Swing : From;
		if (Time > Setup.Duration - 0.25) break;
		if (Time < 0) continue;
		if (Mark != 'B') bLastRight = Mark == 'R';
		if (Setup.Sabers == 1) Add(Time, Setup.Solo, Mark == 'B' ? 0 : Mark == 'L' ? -1 : 1, Mark == 'B');
		else if (Mark == 'B' && !Mods.bDoubles) Add(Time, bLastRight ? Left : Right, bLastRight ? -1 : 1, true);
		else
		{
			if (Mark != 'R') Add(Time, Left, -1, Mark == 'B');
			if (Mark != 'L') Add(Time, Right, 1, Mark == 'B');
		}
	}
	return Notes;
}

/** Make room for some of the hidden words, and put a block for every saber on each. */
void AddBleeps(const Options& Setup, const Doubles& Grid, const std::vector<Drop>& Drops, std::vector<Note>& Notes)
{
	if (Notes.empty()) return;
	const double Speed = Notes[0].Speed;
	double Last = -1e9;
	int Count = 0;
	for (double At : Setup.Swears)
	{
		// Sit on the beat, or halfway, if one is near enough to sound right.
		double Near = 0.12, Best = At;
		for (size_t I = 0; I + 1 < Grid.size(); I++)
			for (const double Time : { Grid[I], Grid[I] + (Grid[I + 1] - Grid[I]) * Setup.Beat.Swing })
				if (std::abs(Time - At) < Near) { Near = std::abs(Time - At); Best = Time; }
		At = Best;
		if (At < 3 || At - Last < BleepEvery || At > Setup.Duration - 1) continue;
		// The drop has its own moment.
		bool bFree = true;
		for (const Drop& D : Drops) bFree &= std::abs(D.Time - At) > 1;
		if (!bFree) continue;
		Last = At;
		Count++;
		const double From = At - BleepClear, To = At + BleepClear;
		std::erase_if(Notes, [&](const Note& N) { return N.Time > From && N.Time < To; });
		for (Note& N : Notes)
			if (N.Hold > 0 && N.Time < At && N.Time + N.Hold > From)
				N.Hold = 0;
		auto Where = std::find_if(Notes.begin(), Notes.end(), [&](const Note& N) { return N.Time > At; });
		std::vector<Note> Pair;
		for (const Hand Side : { Left, Right })
		{
			if (Setup.Sabers == 1 && Side != Setup.Solo) continue;
			Note N{ 0, At, Side, { Setup.Sabers == 1 ? 0 : (Side ? 0.5 : -0.5) * CubeSize, -0.4, HitZ - Speed * Lead }, AnyWay, Speed };
			N.Flow = 6;
			N.Bleep = Count;
			Pair.push_back(N);
		}
		Notes.insert(Where, Pair.begin(), Pair.end());
	}
	for (size_t I = 0; I < Notes.size() && Count; I++) Notes[I].Id = (int)I;
}
}

namespace
{
Options Tuned(Options Setup)
{
	Tempo& Beat = Setup.Beat;
	if (Setup.Tune.Offbeats > 0) Beat.Swing = std::clamp(Setup.Tune.Offbeats, 0.5, 0.75);
	if (Setup.Tune.bHalf)
	{
		Options Whole = Setup;
		Whole.Tune.bHalf = false;
		const Doubles Grid = PlayableBeats(Whole);
		// Keep the louder half.
		double Loud[2] = {};
		const Doubles Clear = Clearness(Beat.Heard, Grid);
		for (size_t I = 0; I < Clear.size(); I++) Loud[I % 2] += Clear[I];
		Beat.Beats.clear();
		for (size_t I = Loud[1] > Loud[0] * 1.02 ? 1 : 0; I < Grid.size(); I += 2) Beat.Beats.push_back(Grid[I]);
		// What were beats are now offbeats, so they aren't swung.
		Beat.Swing = 0.5;
		Setup.Tune.Offbeats = 0.5;
	}
	return Setup;
}

// Start partway through.
void Trim(Chart& Made, double From)
{
	std::erase_if(Made.Notes, [&](const Note& N) { return N.Time < From; });
	std::erase_if(Made.Walls, [&](const Wall& W) { return W.From < From; });
	std::erase_if(Made.Bombs, [&](const Bomb& B) { return B.Time < From; });
}
}

double Room(const Note& A, const Note& B)
{
	// Two squares are apart if a line parallel to one of their sides fits between them.
	double Most = -9;
	const double Turn[2] = { IsTilted(A.Cut) ? 0.785398 : 0, IsTilted(B.Cut) ? 0.785398 : 0 };
	for (const double T : { Turn[0], Turn[0] + 1.570796, Turn[1], Turn[1] + 1.570796 })
	{
		double Apart = std::abs((B.Position.X - A.Position.X) * std::cos(T) + (B.Position.Y - A.Position.Y) * std::sin(T));
		for (const double Each : Turn) Apart -= CubeSize / 2 * (std::abs(std::cos(Each - T)) + std::abs(std::sin(Each - T)));
		Most = std::max(Most, Apart);
	}
	return Most;
}

Chart MakeLevel(const Options& Asked)
{
	Chart Out;
	const Options Setup = Tuned(Asked);
	const Doubles Grid = PlayableBeats(Setup);
	const Modifiers Mods = Setup.Mods();
	// The middle glides to a new place every two bars. One saber
	// already covers both sides.
	if (Setup.Sabers == 2 && !Setup.Beat.Heard.Flux.empty())
	{
		constexpr double Places[8] = { 0, -1, 0, 1, -1, 1, 0, 1 };
		const double Far = Setup.Level == Difficulty::Easy ? 0.22 : 0.36;
		const std::vector<Bar> Bars = SongBars(Setup, Grid);
		for (size_t I = 0; I < Bars.size(); I += 2)
		{
			const double At = I ? Far * Places[I / 2 % 8] : 0, End = I + 1 < Bars.size() ? Bars[I + 1].End : Bars[I].End;
			Out.Middle.Points.push_back({ Bars[I].Time, At });
			Out.Middle.Points.push_back({ (Bars[I].Time + End) / 2, At });
		}
	}
	Out.Notes = MakeNotes(Setup, Grid, Out.Middle);
	if (Mods.bDrop && !Setup.Beat.Heard.Flux.empty()) Out.Drops = FindDrops(Setup, Grid);
	if (Mods.bBleeps) AddBleeps(Setup, Grid, Out.Drops, Out.Notes);
	// Everything comes a little faster in the loud parts, and slower in the calm ones.
	const double Usual = Mods.Pace == 0 ? 4 : Mods.Pace == 1 ? 5 : 6.5;
	const Pacing Pace = SongPacing(Setup, Grid);
	auto SpeedAt = [&](double Time) { return Usual * (1 + SpeedRange * Pace.At(Time)); };
	for (Note& N : Out.Notes) { N.Speed = SpeedAt(N.Time); N.Position.Z = HitZ - N.Speed * Lead; }
	if (Grid.size() >= 10) AddStage(Setup, Grid, Out);
	else Arrange(Setup, Out);
	for (Wall& W : Out.Walls) W.Speed = SpeedAt(W.From);
	for (Bomb& B : Out.Bombs) { B.Speed = SpeedAt(B.Time); B.Position.Z = HitZ - B.Speed * Lead; }
	if (const double Shift = Setup.Tune.Shift; Shift != 0)
	{
		for (Note& N : Out.Notes) N.Time += Shift;
		for (Wall& W : Out.Walls) { W.From += Shift; W.To += Shift; }
		for (Bomb& B : Out.Bombs) B.Time += Shift;
		for (Drop& D : Out.Drops) { D.From += Shift; D.Time += Shift; D.To += Shift; }
	}
	for (Note& N : Out.Notes)
	{
		if (!Mods.bArrows) N.Cut = AnyWay;
		N.Time *= Setup.Slow; N.Hold *= Setup.Slow; N.Speed /= Setup.Slow;
	}
	for (Wall& W : Out.Walls) { W.From *= Setup.Slow; W.To *= Setup.Slow; W.Speed /= Setup.Slow; }
	for (Bomb& B : Out.Bombs) { B.Time *= Setup.Slow; B.Speed /= Setup.Slow; }
	for (auto& P : Out.Middle.Points) P.first *= Setup.Slow;
	for (const Bar& B : SongBars(Setup, Grid)) Out.Bars.push_back(B.Time * Setup.Slow);
	for (const auto& P : SongPacing(Setup, Grid).Points) Out.Mood.Points.push_back({ P.first * Setup.Slow, std::clamp(0.5 + 0.8 * P.second, 0.0, 1.0) });
	Out.Peak = FindPeak(Setup, Grid);
	if (Out.Peak > 0) Out.Peak *= Setup.Slow;
	for (const auto& C : SongChoruses(Setup, Grid)) Out.Choruses.push_back({ C.first * Setup.Slow, C.second * Setup.Slow });
	for (Drop& D : Out.Drops) { D.From *= Setup.Slow; D.Time *= Setup.Slow; D.To *= Setup.Slow; }
	if (Setup.StartAt > 0)
	{
		Trim(Out, Setup.StartAt + 2.2);
	}
	return Out;
}

double Way::At(double Time) const
{
	if (Points.empty()) return 0;
	const auto Next = std::lower_bound(Points.begin(), Points.end(), Time, [](const std::pair<double, double>& P, double T) { return P.first < T; });
	if (Next == Points.begin()) return Next->second;
	const auto Before = std::prev(Next);
	if (Next == Points.end()) return Before->second;
	const double U = (Time - Before->first) / std::max(1e-6, Next->first - Before->first);
	return Before->second + (Next->second - Before->second) * U * U * (3 - 2 * U);
}

std::vector<Note> MakeChart(const Options& Setup) { return MakeLevel(Setup).Notes; }

Vec Follow(const Note& N, double Time)
{
	const double U = N.Hold > 0 ? std::clamp((Time - N.Time) / N.Hold, 0.0, 1.0) : 0;
	// One curve, which leaves the way the first cut goes and arrives the way the next one does.
	const Vec Out = Direction(N.Flow), In = Direction(N.EndFlow);
	constexpr double Sweep = 1.0;
	const double S = U * U * (3 - 2 * U), A = Sweep * U * (1 - U) * (1 - U), B = Sweep * U * U * (U - 1);
	// Some go one way, then a little the other, along one long smooth bend.
	constexpr double Pi = 3.14159265358979;
	const double Bump = std::sin(Pi * U), W = Bump * Bump * (0.35 + 0.95 * std::cos(Pi * U));
	return { N.Position.X + (N.End.X - N.Position.X) * S + A * Out.X + B * In.X + N.SwayX * W, N.Position.Y + (N.End.Y - N.Position.Y) * S + A * Out.Y + B * In.Y + N.SwayY * W, HitZ };
}

Vec DodgeWell(const std::vector<Wall>& Walls, double Time)
{
	Vec Head;
	for (const Wall& W : Walls)
	{
		const double Near = std::clamp(1 + std::min(Time - W.From + 0.08, W.To + 0.08 - Time) / 0.45, 0.0, 1.0), Ease = Near * Near * (3 - 2 * Near);
		if (W.Side) Head.X -= W.Side * 0.24 * Ease;
		else Head.Y -= 0.34 * Ease;
	}
	return Head;
}

Blade PlayWell(const std::vector<Note>& Notes, Hand Side, double Time)
{
	constexpr double Half = 0.1, Turn = 1.2;
	struct Pose { Vec Base, Along; };
	int Count = 0;
	auto Swing = [&](const Note& N, int Turnabout, double U)
	{
		const Vec Base{ N.Position.X * 0.6, N.Position.Y * 0.6 - 0.1, -0.12 }, Way = Direction(N.Cut != AnyWay ? N.Cut : N.Flow != AnyWay ? N.Flow : Turnabout % 2 ? 2 : 6);
		const Vec Ahead = Unit({ N.Position.X - Base.X, N.Position.Y - Base.Y, HitZ - Base.Z });
		const double A = std::clamp(U, -1.0, 1.0) * Turn, C = std::cos(A), S = std::sin(A);
		return Pose{ Base, Unit({ Ahead.X * C + Way.X * S, Ahead.Y * C + Way.Y * S, Ahead.Z * C }) };
	};
	const Note* Before = nullptr;
	const Note* After = nullptr;
	for (const Note& N : Notes)
	{
		if (N.Side != Side) continue;
		if (N.Time + Half < Time) { Before = &N; Count++; }
		else { After = &N; break; }
	}
	Pose P{ { Side ? 0.2 : -0.2, -0.3, -0.12 }, { 0, 0, -1 } };
	if (After) P = Swing(*After, Count, (Time - After->Time) / Half);
	if (Before)
	{
		Pose From = Swing(*Before, Count - 1, 1);
		double End = Before->Time + Half;
		if (Before->Hold > 0)
		{
			auto Aim = [&](double At)
			{
				const Vec On = Follow(*Before, At), Base{ On.X * 0.6, On.Y * 0.6 - 0.1, -0.12 };
				return Pose{ Base, Unit({ On.X - Base.X, On.Y - Base.Y, HitZ - Base.Z }) };
			};
			const Pose On = Aim(Time);
			const double Joined = std::clamp((Time - End) / 0.1, 0.0, 1.0);
			From = { Mix(From.Base, On.Base, Joined), Unit(Mix(From.Along, On.Along, Joined)) };
			End = Before->Time + Before->Hold - TrailStop;
		}
		const double U = After ? std::clamp((Time - End) / std::max(1e-6, After->Time - Half - End), 0.0, 1.0) : 0;
		P = U < 1 ? Pose{ Mix(From.Base, P.Base, U), Unit(Mix(From.Along, P.Along, U)) } : P;
	}
	return { Side, P.Base, { P.Base.X + P.Along.X * 1.02, P.Base.Y + P.Along.Y * 1.02, P.Base.Z + P.Along.Z * 1.02 } };
}

Game::Game(const Options& Setup)
	: Duration(Setup.Duration * Setup.Slow), Mods(Setup.Mods()), Level(Setup.Level)
{
	Chart Made = MakeLevel(Setup);
	Notes = std::move(Made.Notes);
	Walls = std::move(Made.Walls);
	Bombs = std::move(Made.Bombs);
	Drops = std::move(Made.Drops);
	Middle = std::move(Made.Middle);
	Bars = std::move(Made.Bars);
	Mood = std::move(Made.Mood);
	Peak = Made.Peak;
	Choruses = std::move(Made.Choruses);
	for (const Note& N : Notes)
	{
		if (N.Bleep >= (int)BleepsLeft.size()) BleepsLeft.resize(size_t(N.Bleep) + 1);
		BleepsLeft[size_t(N.Bleep)] += N.Bleep > 0;
	}
}

double Game::AverageDelta() const
{
	const size_t Count = std::min<size_t>(24, Cuts.size());
	double Sum = 0;
	for (size_t I = Cuts.size() - Count; I < Cuts.size(); I++) Sum += Cuts[I].Delta;
	return Count ? Sum / double(Count) : 0;
}

void Game::Retune(Chart Made, double From)
{
	Trim(Made, From);
	// Blocks this close stay as they are, so that nothing changes mid-swing.
	for (; Next < Notes.size() && Notes[Next].Time < From; Next++) Visible.push_back(Notes[Next]);
	std::erase_if(Visible, [&](const Note& N) { return N.Time >= From; });
	double Latest = -1e9;
	for (Note& N : Visible)
	{
		N.Bleep = 0;
		Latest = std::max(Latest, N.Time);
	}
	// The same block may have moved a little later. Don't show it twice.
	std::erase_if(Made.Notes, [&](const Note& N)
	{
		// A saber on a ribbon is busy until it ends.
		auto Held = [&](const Note& On) { return On.Hold > 0 && On.Side == N.Side && N.Time < On.Time + On.Hold + 0.12; };
		return N.Time < Latest + 0.12 || std::any_of(Visible.begin(), Visible.end(), Held) || std::any_of(Trails.begin(), Trails.end(), [&](const Trail& T) { return Held(T.Note); });
	});
	Notes = Visible;
	Next = Notes.size();
	Notes.insert(Notes.end(), Made.Notes.begin(), Made.Notes.end());
	std::erase_if(Walls, [&](const Wall& W) { return W.From >= From; });
	for (const Wall& W : Made.Walls) if (Walls.empty() || W.From > Walls.back().To) Walls.push_back(W);
	std::erase_if(Bombs, [&](const Bomb& B) { return B.Time >= From; });
	Bombs.insert(Bombs.end(), Made.Bombs.begin(), Made.Bombs.end());
	Drops = std::move(Made.Drops);
	Middle = std::move(Made.Middle);
	Bars = std::move(Made.Bars);
	Mood = std::move(Made.Mood);
	Peak = Made.Peak;
	BleepsLeft.clear();
	for (const Note& N : Notes)
	{
		if (N.Bleep >= (int)BleepsLeft.size()) BleepsLeft.resize(size_t(N.Bleep) + 1);
		BleepsLeft[size_t(N.Bleep)] += N.Bleep > 0;
	}
	if (BleepsLeft.empty()) BleepsLeft.resize(1);
}

void Game::Spend(double Amount)
{
	if (bForgiving && Amount > 0) return;
	Energy = std::clamp(Energy - Amount, 0.0, 1.0);
	if (Energy <= 0 && Mods.bEnergy) bFailed = true;
}

// Degrees the blade turned to arrive here, up to where it last changed course.
double Game::SwingBefore(const Blade& Now) const
{
	const Vec Along = Unit({ Now.Tip.X - Now.Base.X, Now.Tip.Y - Now.Base.Y, Now.Tip.Z - Now.Base.Z });
	double Most = 0;
	const auto& Past = Swings[Now.Side];
	for (auto It = Past.rbegin(); It != Past.rend(); ++It)
	{
		const double Angle = std::acos(std::clamp(Dot(Along, It->Along), -1.0, 1.0)) * 57.29578;
		if (Angle < Most - 5) break;
		Most = std::max(Most, Angle);
	}
	return Most;
}

// How far a blade is from the nearest part of a ribbon. Any part of the blade may
// touch it, wherever it passes the player.
double FromRibbon(const Note& N, const Blade& B, double Time)
{
	double Least = 1e9;
	for (int I = -6; I <= 7; I++)
	{
		const double When = std::clamp(Time + I * TrailPast / 6, N.Time, N.Time + N.Hold);
		Vec On = Follow(N, When);
		On.Z += N.Speed * (Time - When);
		Least = std::min(Least, Distance(B, On));
	}
	return Least;
}

std::vector<Event> Game::Update(double Time, const std::vector<Blade>& Blades, const Vec* Head)
{
	std::vector<Event> Events;
	if (bFinished || Time < Last) return Events;
	const double Dt = Time - Last;
	while (Next < Notes.size() && Notes[Next].Time <= Time + Lead) Visible.push_back(Notes[Next++]);

	auto Bleep = [&](const Note& N, bool bCut, Hand Side)
	{
		if (!N.Bleep || BleepsLeft[(size_t)N.Bleep] <= 0) return;
		int& Left = BleepsLeft[(size_t)N.Bleep];
		Left = bCut ? Left - 1 : -1;
		if (Left > 0) return;
		Event E;
		E.Kind = Event::Bleep;
		E.bHit = bCut;
		E.Note = N;
		E.BladeSide = Side;
		E.Rating = bCut ? "bleep!" : "missed bleep";
		if (bCut) Score += E.Points = 250 * Multiplier();
		(bCut ? BleepsHit : BleepsLost)++;
		Spend(bCut ? -0.06 : 0.06);
		Events.push_back(E);
	};

	std::vector<Note> Remaining;
	for (Note& N : Visible)
	{
		N.Position.Z = HitZ + N.Speed * (Time - N.Time);
		const Blade* Cutter = nullptr;
		Contact Cut;
		// Skip interpolation across pauses and gaps in tracking.
		if (Dt > 0 && Dt <= 0.125 && Time >= N.Time - Window && Last <= N.Time + N.Until)
			for (const Blade& B : Blades)
			{
				// Each saber cuts only its own color. Solo charts use one color.
				if (B.Side != N.Side || !bHasPrevious[B.Side]) continue;
				const Blade* Earlier = &Previous[B.Side];
				for (auto It = Swings[B.Side].rbegin(); It != Swings[B.Side].rend() && It->Time >= Time - Settled - 0.002; ++It) Earlier = &It->Held;
				const Contact Found = FindCut(N, Previous[B.Side], B, *Earlier, Last, Dt);
				if (!std::isfinite(Found.Delta)) continue;
				N.Touched = std::max(N.Touched, Found.Speed);
				const bool bReal = Found.Speed >= Slash || (Found.Speed >= RealSwing && SwingBefore(B) >= RealTurn);
				// A slow touch is a hand on its way back, not a swing.
				if (Found.bWrongWay && bReal && Found.Speed >= Brush)
				{
					if (!N.bWrongWay) N.WrongAt = Found.Delta;
					N.bWrongWay = true;
					N.Turned = Found.Turned;
				}
				if (Found.bWrongWay && Mods.bStrict && Found.Delta < 0) N.Until = Window + Second;
				// A strict block lets a wrong swing pass, so that brushing it on the way back doesn't
				// spoil the real cut. But someone who swings the wrong way twice running is a stroke behind, and would
				// swing against every arrow from then on. Any real swing puts them back in step.
				if (!Found.bWrongWay || !Mods.bStrict || (Behind[B.Side] >= 2 && bReal && std::abs(Found.Delta) <= CatchUp)) { Cutter = &B; Cut = Found; }
			}
		if (Cutter)
		{
			const double Early = std::clamp((Window - std::abs(Cut.Delta)) / (Window - 0.03), 0.0, 1.0);
			const double Swept = std::min(1.0, SwingBefore(*Cutter) / FullSwing), Central = std::clamp(1.25 * (1 - Cut.Aside / Reach), 0.0, 1.0);
			// A fine swing can't make up for being off the beat.
			const double Error = std::abs(Cut.Delta);
			int Value = Mods.bSwings ? int(40 * Early + 40 * Swept + 20 * Central + 0.5) : Error <= 0.06 ? 100 : Error <= 0.11 ? 75 : 50;
			if (Cut.bWrongWay) Value /= 2;
			const bool bPerfect = !Cut.bWrongWay && Value >= 85 && Error <= 0.06, bGreat = !Cut.bWrongWay && !bPerfect && Value >= 65 && Error <= 0.11;
			Hits++;
			Cuts.push_back({ N.Time + Cut.Delta, N.Side, Cut.Delta });
			Slipping = std::max(0, Slipping - 1);
			// A block without an arrow says nothing about being in step.
			if (!Cut.bWrongWay && N.Cut != AnyWay) Behind[N.Side] = 0;
			Quality += Value;
			Late += Cut.Delta;
			(bPerfect ? Perfect : bGreat ? Great : Good)++;
			MaxCombo = std::max(MaxCombo, ++Combo);
			const int Points = Value * Multiplier();
			Score += Points;
			Spend(-0.004 - 0.00012 * Value);
			if (N.Hold > 0) Trails.push_back({ N });
			Events.push_back({ Event::Block, true, N, Cutter->Side, Points, Value, Cut.bWrongWay ? "wrong way" : bPerfect ? "perfect" : bGreat ? "great" : "good", Cut.Delta });
			Bleep(N, true, Cutter->Side);
		}
		else if (Time > N.Time + N.Until)
		{
			if (bForgiving) continue;
			Misses++;
			// One wrong swing is a mistake. Two in a row are a player who is out of step.
			Behind[N.Side] = N.bWrongWay ? Behind[N.Side] + 1 : 0;
			Combo = 0;
			Spend((Level == Difficulty::Easy ? 0.03 : 0.045) * Easing[std::min(Slipping, 4)]);
			Slipping = std::min(Slipping + 1, 5);
			Events.push_back({ Event::Block, false, N, N.Side, 0, 0, N.bWrongWay ? "wrong way" : "miss" });
			Bleep(N, false, N.Side);
		}
		else Remaining.push_back(N);
	}
	Visible = std::move(Remaining);

	for (size_t I = 0; I < Trails.size();)
	{
		Trail& T = Trails[I];
		const Note& N = T.Note;
		T.bOn = false;
		T.Grip = 0;
		// The cuts themselves carry the blade past both ends of the trail.
		const double Until = N.Time + N.Hold - TrailStop;
		if (Time > N.Time + TrailStart && Time <= Until)
		{
			for (const Blade& B : Blades)
				if (B.Side == N.Side)
				{
					T.Off += FromRibbon(N, B, Time);
					T.Seen++;
				}
			for (const Blade& B : Blades)
				if (B.Side == N.Side)
					T.Grip = std::max(T.Grip, std::clamp((TrailReach - FromRibbon(N, B, Time)) / (TrailReach - TrailCore), 0.0, 1.0));
			T.bOn = T.Grip > 0;
			if (T.bOn && Dt < 0.125) T.Held += Dt;
			for (; T.Held - T.Paid >= 0.1; T.Paid += 0.1) Score += 6 * Multiplier();
		}
		if (Time <= Until) { I++; continue; }
		const bool bHeld = T.Held >= TrailShare * (N.Hold - TrailStart - TrailStop);
		(bHeld ? TrailsHeld : TrailsLost)++;
		Spend(bHeld ? -0.03 : 0.03);
		Event E;
		E.Kind = Event::Trail;
		E.bHit = bHeld;
		E.Note = N;
		E.BladeSide = N.Side;
		E.Rating = bHeld ? "held" : "let go";
		E.Delta = T.Seen ? T.Off / T.Seen : -1; // How far away the saber was, on average
		Events.push_back(E);
		Trails.erase(Trails.begin() + I);
	}

	for (size_t I = 0; I < Bombs.size() && Bombs[I].Time <= Time + Lead;)
	{
		Bomb& B = Bombs[I];
		B.Position.Z = HitZ + B.Speed * (Time - B.Time);
		int Struck = -1;
		if (Dt > 0 && Dt <= 0.125)
			for (const Blade& Each : Blades)
				if (bHasPrevious[Each.Side])
					for (int S = 1; S <= 4; S++)
					{
						const double U = S / 4.0;
						const Blade Mid{ Each.Side, Mix(Previous[Each.Side].Base, Each.Base, U), Mix(Previous[Each.Side].Tip, Each.Tip, U) };
						if (Distance(Mid, { B.Position.X, B.Position.Y, B.Position.Z - B.Speed * Dt * (1 - U) }) < BombSize) Struck = Each.Side;
					}
		if (Struck >= 0)
		{
			BombsHit++;
			Combo = 0;
			Spend(0.12);
			Event E;
			E.Kind = Event::Bomb;
			E.Note.Position = B.Position;
			E.BladeSide = Hand(Struck);
			E.Rating = "bomb";
			Events.push_back(E);
		}
		if (Struck >= 0 || B.Position.Z > 0.6) Bombs.erase(Bombs.begin() + I);
		else I++;
	}

	bInWall = false;
	if (Head)
		for (int I = 0; I < (int)Walls.size(); I++)
		{
			const Wall& W = Walls[I];
			if (Time < W.From + 0.04 || Time > W.To) continue;
			if (W.Side ? Head->X * W.Side < -WallEdge - HeadSize : Head->Y < WallBottom - HeadSize) continue;
			bInWall = true;
			if (Dt > 0 && Dt < 0.125) Spend(0.12 * Dt);
			if (LastWall == I) continue;
			LastWall = I;
			WallsHit++;
			Combo = 0;
			Spend(0.08);
			Event E;
			E.Kind = Event::Wall;
			E.Rating = W.Side ? "lean" : "duck";
			Events.push_back(E);
		}
	bHasPrevious[0] = bHasPrevious[1] = false;
	for (const Blade& B : Blades)
	{
		Previous[B.Side] = B;
		bHasPrevious[B.Side] = true;
		auto& Past = Swings[B.Side];
		Past.push_back({ Time, Unit({ B.Tip.X - B.Base.X, B.Tip.Y - B.Base.Y, B.Tip.Z - B.Base.Z }), B });
		Past.erase(Past.begin(), std::find_if(Past.begin(), Past.end(), [&](const Moment& M) { return M.Time >= Time - Remembered; }));
	}
	Last = Time;
	bFinished = Time >= Duration || bFailed;
	return Events;
}
}
