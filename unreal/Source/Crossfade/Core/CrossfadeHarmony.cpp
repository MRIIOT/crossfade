#include "CrossfadeHarmony.h"
#include "CrossfadeFFT.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace crossfade
{
namespace
{
constexpr double Turn = 6.283185307179586;
int Wrap(int Note) { return ((Note % 12) + 12) % 12; }
constexpr int Major[] = { 0, 2, 4, 5, 7, 9, 11 }, Minor[] = { 0, 2, 3, 5, 7, 8, 10 };
}

bool Harmony::Fits(int Note) const
{
	const int Above = Wrap(Note - Root);
	for (int Each : bMinor ? Minor : Major) if (Each == Above) return true;
	return false;
}

int Harmony::Pick(double Time, int Before, int Way, int With, int Same) const
{
	double Now[12] = {}, Around[12] = {}, Most = 0, Wide = 0;
	int Lead = 0;
	const int At = int(std::lround(Time / Step));
	for (int I = At - 4; I <= At + 6; I++)
	{
		if (I < 0 || I >= int(Chords.size())) continue;
		const Chord& C = Chords[size_t(I)];
		const double Near = I == At ? 1 : I == At + 1 ? .35 : 0;
		for (int K = 0; K < 12; K++) { Now[K] += Near * C.Notes[size_t(K)]; Around[K] += C.Notes[size_t(K)]; }
		if ((I == At || (I == At + 1 && !Lead)) && C.Lead) Lead = C.Lead;
	}
	for (int K = 0; K < 12; K++) { Most = std::max(Most, Now[K]); Wide = std::max(Wide, Around[K]); }
	int Best = 0;
	double Top = -1e9;
	for (int Note = Lowest; Note <= Highest; Note++)
	{
		const int K = Wrap(Note);
		const double Here = Most > 0 ? Now[K] / Most : 0, Near = Wide > 0 ? Around[K] / Wide : 0;
		double Score = Here + .45 * Near + (Fits(Note) ? .18 : -.3);
		if (Most > 0 && Here < .3) Score -= 1;
		// Nothing to go by, so keep to the five notes of the key that always fit together.
		if (Wide <= 0)
		{
			const int Above = Wrap(Note - Root);
			for (int Clash : { bMinor ? 2 : 5, bMinor ? 8 : 11 }) if (Above == Clash) Score -= 1;
		}
		if (Lead) Score += Note == Lead ? .5 : K == Wrap(Lead) ? .32 : 0;
		// Small steps make a tune. The same note over and over does not.
		const int Jump = Before ? Note - Before : Note - 69;
		Score -= .028 * std::abs(Jump) + (std::abs(Jump) > 12 ? .3 : 0);
		if (Before && !With) Score += Jump == 0 ? -.24 * std::max(1, Same) : Jump * Way > 0 ? .12 : 0;
		if (With)
		{
			const int Apart = std::abs(Note - With);
			const int Over = Apart % 12;
			if (Apart < 3 || Over == 1 || Over == 2 || Over == 6 || Over == 10 || Over == 11) continue;
			if (Apart > 12) Score -= .3;
		}
		if (Score > Top) { Top = Score; Best = Note; }
	}
	return Best;
}

Harmony FindHarmony(const std::vector<const float*>& Channels, size_t Count, double SampleRate)
{
	Harmony Out;
	if (Channels.empty() || SampleRate < 8000) return Out;
	// Notes are below 4 kHz, so a quarter of the samples is enough.
	const int Every = std::max(1, int(std::lround(SampleRate / 11025)));
	const double Rate = SampleRate / Every;
	const int Reach = Every * 6;
	std::vector<double> Filter(size_t(Reach * 2 + 1));
	double Sum = 0;
	for (int I = -Reach; I <= Reach; I++)
	{
		const double X = double(I) / Every * .88, Sinc = I ? std::sin(Turn / 2 * X) / (Turn / 2 * X) : 1;
		Sum += Filter[size_t(I + Reach)] = Sinc * (.5 + .5 * std::cos(Turn / 2 * I / (Reach + 1)));
	}
	std::vector<float> Sound(Count / size_t(Every));
	for (size_t I = 0; I < Sound.size(); I++)
	{
		double V = 0;
		const long long Middle = (long long)(I * size_t(Every));
		for (int K = -Reach; K <= Reach; K++)
			if (const long long J = Middle + K; J >= 0 && J < (long long)Count)
				for (const float* C : Channels) V += double(C[J]) * Filter[size_t(K + Reach)];
		Sound[I] = float(V / Sum);
	}

	constexpr int Size = 4096, Wide = 12;
	const FFT Transform(Size);
	std::vector<double> Shape(Size), Re(Size), Im(Size), Loud(Size / 2);
	for (int I = 0; I < Size; I++) Shape[size_t(I)] = .5 - .5 * std::cos(Turn * I / Size);
	struct Peak { float Note, Weight; };
	const int Frames = int(double(Sound.size()) / Rate / Harmony::Step);
	std::vector<std::vector<Peak>> Peaks(size_t(std::max(0, Frames)));
	const int From = std::max(Wide, int(38 * Size / Rate)), To = std::min(Size / 2 - Wide - 1, int(3000 * Size / Rate));
	double Loudest = 0, Cos = 0, Sin = 0;
	auto Fill = [&](std::vector<double>& Part, int Frame)
	{
		// Centred a little after the moment, when the note has begun to ring.
		const long long Start = std::llround((Frame * Harmony::Step + .1) * Rate) - Size / 2;
		for (int I = 0; I < Size; I++)
		{
			const long long J = Start + I;
			Part[size_t(I)] = Frame < Frames && J >= 0 && J < (long long)Sound.size() ? Sound[size_t(J)] * Shape[size_t(I)] : 0;
		}
	};
	// Two moments fit in one transform, as its two halves.
	for (int F = 0; F < Frames; F += 2)
	{
		Fill(Re, F);
		Fill(Im, F + 1);
		Transform.Run(Re, Im);
		for (int Half = 0; Half < 2 && F + Half < Frames; Half++)
		{
			for (int K = From - Wide; K <= To + Wide; K++)
			{
				const size_t A = size_t(K), B = size_t(Size - K);
				Loud[A] = Half ? std::hypot(Im[A] + Im[B], Re[B] - Re[A]) : std::hypot(Re[A] + Re[B], Im[A] - Im[B]);
			}
			double Around = 0;
			for (int K = From - Wide; K < From + Wide; K++) Around += Loud[size_t(K)];
			for (int K = From; K <= To; K++)
			{
				Around += Loud[size_t(K + Wide)];
				const double L = Loud[size_t(K - 1)], M = Loud[size_t(K)], R = Loud[size_t(K + 1)], Floor = Around / (2 * Wide + 1);
				Around -= Loud[size_t(K - Wide)];
				// A note is a sharp peak. Drums and breath are spread out.
				if (M <= L || M < R || M < 1.8 * Floor) continue;
				const double A = std::log(L + 1e-12), B = std::log(M + 1e-12), C = std::log(R + 1e-12);
				const double Bin = K + std::clamp(.5 * (A - C) / std::min(-1e-9, A - 2 * B + C), -.5, .5), Hz = Bin * Rate / Size;
				const double Note = 69 + 12 * std::log2(Hz / 440), Weight = M - Floor;
				Peaks[size_t(F + Half)].push_back({ float(Note), float(Weight) });
				Loudest = std::max(Loudest, Weight);
				if (Hz > 150 && Hz < 2000) { Cos += std::sqrt(Weight) * std::cos(Turn * Note); Sin += std::sqrt(Weight) * std::sin(Turn * Note); }
			}
		}
	}
	if (Loudest <= 0) return Out;
	Out.Cents = float(100 * std::atan2(Sin, Cos) / Turn);
	Out.Chords.resize(size_t(Frames));

	double Whole[12] = {};
	constexpr int Low = 24, High = 108;
	std::vector<double> Tone(High + 40), Voice(High + 40);
	for (int F = 0; F < Frames; F++)
	{
		std::fill(Tone.begin(), Tone.end(), 0.);
		double Total = 0;
		for (const Peak& P : Peaks[size_t(F)])
		{
			const double Note = P.Note - Out.Cents / 100;
			const int Near = int(std::lround(Note));
			if (Near < Low || Near >= High + 20 || P.Weight < Loudest * .0008) continue;
			// Between two notes, a sound belongs to neither.
			const double Fit = std::max(0., 1 - std::pow(std::abs(Note - Near) / .5, 2));
			// Loud ones matter more, but not in proportion, or a bass would hide the tune.
			Tone[size_t(Near)] = std::max(Tone[size_t(Near)], std::sqrt(P.Weight / Loudest) * Fit);
		}
		// Every note also sounds an octave, a fifth and more above itself. Count those towards the
		// note that they came from, and less as notes of their own.
		constexpr int Over[] = { 12, 19, 24, 28, 31 };
		Voice = Tone;
		for (int N = Low; N < High; N++)
			for (int I = 0; I < 5; I++)
				if (N + Over[I] < int(Voice.size())) Voice[size_t(N + Over[I])] -= std::min(Voice[size_t(N + Over[I])], .55 * std::pow(.8, I) * std::min(Tone[size_t(N)], Tone[size_t(N + Over[I])]));
		double Notes[12] = {}, Most = 0;
		for (int N = Low; N < High; N++)
		{
			const double Share = N < 40 ? .7 : N < 88 ? 1 : .4;
			Notes[Wrap(N)] += Share * Voice[size_t(N)];
			Total += Share * Voice[size_t(N)];
		}
		for (double Each : Notes) Most = std::max(Most, Each);
		if (Most < .035) continue;
		Chord& C = Out.Chords[size_t(F)];
		for (int K = 0; K < 12; K++) { C.Notes[size_t(K)] = uint8_t(std::lround(255 * Notes[K] / Most)); Whole[K] += Notes[K]; }
		// The tune is the clearest note in the range of singing and lead instruments.
		double First = 0, Second = 0;
		int Lead = 0;
		for (int N = 57; N <= 86; N++)
		{
			double Strength = Voice[size_t(N)];
			for (int I = 0; I < 3; I++) Strength += .35 * std::pow(.8, I) * std::min(Tone[size_t(N)], Tone[size_t(N + Over[I])]);
			if (Strength > First) { Second = First; First = Strength; Lead = N; }
			else Second = std::max(Second, Strength);
		}
		if (First > .06 && First > 1.25 * Second) C.Lead = uint8_t(Lead);
	}

	// The key whose usual mix of notes is most like this song's.
	constexpr double Of[2][12] = { { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 }, { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 } };
	double Best = -2, Mean = 0;
	for (double Each : Whole) Mean += Each / 12;
	for (int Mode = 0; Mode < 2; Mode++)
	{
		double Usual = 0;
		for (double Each : Of[Mode]) Usual += Each / 12;
		for (int Root = 0; Root < 12; Root++)
		{
			double Ab = 0, Aa = 1e-12, Bb = 0;
			for (int K = 0; K < 12; K++)
			{
				const double A = Whole[Wrap(K + Root)] - Mean, B = Of[Mode][K] - Usual;
				Ab += A * B; Aa += A * A; Bb += B * B;
			}
			if (const double Like = Ab / std::sqrt(Aa * Bb); Like > Best) { Best = Like; Out.Root = Root; Out.bMinor = Mode == 1; }
		}
	}
	return Out;
}
}
