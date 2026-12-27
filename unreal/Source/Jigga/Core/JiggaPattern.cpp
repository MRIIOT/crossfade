#include "JiggaPattern.h"

#include <algorithm>
#include <cmath>
#include <limits>

// Loud attacks get blocks, busy passages get more of them, and music that
// repeats gets the same rhythm.
namespace jigga
{
namespace
{
constexpr int Row = 16; // Eighth notes in two bars
constexpr double Never = std::numeric_limits<double>::infinity();

// Seconds between blocks, between cuts by one saber, and around a pair.
// Count is the usual number of steps per two bars at 120 BPM.
struct Rules { double Count, Gap, Same, Pair, Pairs, OnBeat, Solo; };
const Rules& RulesFor(Difficulty Level)
{
	static const Rules All[3] = {
		{ 3.6, 0.66, 0.9, Never, 0, 1.25, 0.66 },
		{ 6.2, 0.245, 0.5, 0.45, 0.10, 1.1, 0.42 },
		{ 8.8, 0.165, 0.36, 0.36, 0.16, 1.04, 0.3 },
	};
	return All[(int)Level];
}

enum Kind { Kick, Other, Snare };
constexpr double Widths[4] = { 0.28, 0.42, 0.36, 0.46 };
constexpr double Heights[3] = { -0.49, -0.30, -0.14 };
constexpr double Nudges[3] = { 0, 0.03, -0.03 };

// Strength of each sound at one eighth note, where 1 is the song's average.
struct Slot
{
	double Time = 0;
	int Tick = 0;
	double Sound = 0, Kick = 0, Snare = 0;
	// Drums carry the rhythm. Overall attack alone favours bright hi-hats.
	double Weight() const { return 0.6 * Sound + 0.25 * Kick + 0.15 * Snare; }
};
constexpr double Slot::* Keys[3] = { &Slot::Sound, &Slot::Kick, &Slot::Snare };
using Slots = std::vector<Slot>;

double Peak(const std::vector<float>& Signal, double Time)
{
	const long long At = (long long)std::floor(Time * SoundRate + 0.5);
	double Best = 0;
	for (long long I = std::max(0LL, At - 5); I <= At + 5 && I < (long long)Signal.size(); I++) Best = std::max(Best, (double)Signal[(size_t)I]);
	return Best;
}

double Average(const Slots& In, double Slot::* Key)
{
	double Sum = 0;
	for (const Slot& S : In) Sum += S.*Key;
	return In.empty() ? 0 : Sum / In.size();
}
double Loudness(const Slots& In)
{
	double Sum = 0;
	for (const Slot& S : In) Sum += S.Weight();
	return In.empty() ? 0 : Sum / In.size();
}

Slots Listen(const Options& Setup, const std::vector<double>& Grid)
{
	Slots Out;
	for (int Tick = 0; Tick <= ((int)Grid.size() - 5) * 2; Tick++)
	{
		const double From = Grid[4 + Tick / 2];
		Slot S;
		S.Tick = Tick;
		S.Time = Tick % 2 ? From + (Grid[5 + Tick / 2] - From) * Setup.Beat.Swing : From;
		if (S.Time > Setup.Duration - 0.25) break;
		S.Sound = Peak(Setup.Beat.Heard.Flux, S.Time);
		S.Kick = Peak(Setup.Beat.Heard.Kick, S.Time);
		S.Snare = Peak(Setup.Beat.Heard.Snare, S.Time);
		Out.push_back(S);
	}
	for (auto Key : Keys)
		if (const double Level = Average(Out, Key); Level > 0)
			for (Slot& S : Out) S.*Key /= Level;
	return Out;
}

// Kicks usually open a bar and snares answer on beats two and four, or on
// three in half time.
int OpeningBeat(const Slots& All)
{
	double Sum[3][4] = {};
	int Count[4] = {};
	for (const Slot& S : All)
	{
		if (S.Tick % 2) continue;
		const int K = S.Tick / 2 % 4;
		Count[K]++;
		for (int I = 0; I < 3; I++) Sum[I][K] += S.*Keys[I];
	}
	for (int I = 0; I < 3; I++) for (int K = 0; K < 4; K++) Sum[I][K] /= std::max(1, Count[K]);
	double Best = -Never;
	int First = 0;
	for (int K = 0; K < 4; K++)
	{
		const double* Snares = Sum[2];
		const double Backbeat = std::max((Snares[(K + 1) % 4] + Snares[(K + 3) % 4]) / 2, Snares[(K + 2) % 4]);
		const double Score = Sum[1][K] + 0.5 * Sum[0][K] + Backbeat - Snares[K];
		if (Score > Best + 1e-6) { Best = Score; First = K; }
	}
	return First;
}

double Likeness(const Slots& A, const Slots& B)
{
	double Total = 0;
	for (auto Key : Keys)
	{
		const double Ma = Average(A, Key), Mb = Average(B, Key);
		double Ab = 0, Aa = 0, Bb = 0;
		for (int I = 0; I < Row; I++)
		{
			const double X = A[I].*Key - Ma, Y = B[I].*Key - Mb;
			Ab += X * Y; Aa += X * X; Bb += Y * Y;
		}
		if (Aa * Bb > 0) Total += Ab / std::sqrt(Aa * Bb);
	}
	return Total / 3;
}

// Two-bar rows that sound alike, at a similar level, share one rhythm.
struct Group
{
	std::vector<int> Rows;
	double Energy = 0;
	Slots Mean;
	std::vector<bool> Chosen;
};

// Choose the strongest steps that leave time to swing. A row may repeat, so
// the space between its end and its start counts too.
void Choose(Group& G, const Rules& R, int Spacing, double TempoScale)
{
	const int Size = (int)G.Mean.size();
	const double Level = Loudness(G.Mean);
	G.Chosen.assign(Size, false);
	if (Level < 0.06) return; // Silence
	const double Busy = std::clamp(Level, 0.3, 1.5);
	int Wanted = (int)std::floor(R.Count * TempoScale * Busy * Size / Row + 0.5);
	// A quiet passage still has its own accents.
	const double Floor = std::min(0.35, 0.8 * Level);
	std::vector<int> Order(Size);
	std::vector<double> Appeal(Size);
	for (int I = 0; I < Size; I++)
	{
		Order[I] = I;
		Appeal[I] = G.Mean[I].Weight() * (G.Mean[I].Tick % 2 ? 1 : R.OnBeat);
	}
	std::stable_sort(Order.begin(), Order.end(), [&](int A, int B) { return Appeal[A] > Appeal[B]; });
	for (int I : Order)
	{
		if (Wanted <= 0) break;
		if (G.Mean[I].Weight() < Floor) continue;
		bool bNear = false;
		for (int J = 0; J < Size; J++)
		{
			const int Apart = std::abs(I - J);
			bNear |= G.Chosen[J] && std::min(Apart, Size - Apart) < Spacing;
		}
		if (bNear) continue;
		G.Chosen[I] = true;
		Wanted--;
	}
}
}

int FirstBeat(const Options& Setup, const std::vector<double>& Grid) { return OpeningBeat(Listen(Setup, Grid)); }

std::vector<Step> SongPattern(const Options& Setup, const std::vector<double>& Grid)
{
	std::vector<Step> Out;
	const Slots All = Listen(Setup, Grid);
	if (All.empty()) return Out;
	const Rules& R = RulesFor(Setup.Level);

	// Start rows on the first beat of a bar, after any part bar.
	std::vector<Slots> Rows;
	const size_t Part = std::min<size_t>(OpeningBeat(All) * 2, All.size());
	if (Part) Rows.emplace_back(All.begin(), All.begin() + Part);
	for (size_t I = Part; I < All.size(); I += Row) Rows.emplace_back(All.begin() + I, All.begin() + std::min(I + Row, All.size()));

	std::vector<Group> Groups;
	std::vector<std::pair<int, int>> Uses; // Group, and how often it came before
	for (int I = 0; I < (int)Rows.size(); I++)
	{
		const double Energy = Loudness(Rows[I]);
		int Match = -1;
		double Best = 0.8;
		if (Rows[I].size() == Row)
			for (int G = 0; G < (int)Groups.size(); G++)
			{
				const Slots& First = Rows[Groups[G].Rows[0]];
				if (First.size() != Row || Energy > Groups[G].Energy * 1.25 || Groups[G].Energy > Energy * 1.25) continue;
				if (const double Value = Likeness(First, Rows[I]); Value > Best) { Best = Value; Match = G; }
			}
		if (Match < 0) { Match = (int)Groups.size(); Groups.push_back({ {}, Energy, {}, {} }); }
		Uses.push_back({ Match, (int)Groups[Match].Rows.size() });
		Groups[Match].Rows.push_back(I);
	}

	std::vector<double> Gaps;
	for (size_t I = 1; I < Grid.size(); I++) Gaps.push_back(Grid[I] - Grid[I - 1]);
	std::nth_element(Gaps.begin(), Gaps.begin() + Gaps.size() / 2, Gaps.end());
	const double Eighth = Gaps[Gaps.size() / 2] / 2;
	const double Gap = Setup.Sabers == 1 ? R.Solo : R.Gap;
	const int Spacing = std::max(1, (int)std::ceil(Gap / Eighth - 0.15));
	for (Group& G : Groups)
	{
		G.Mean = Rows[G.Rows[0]];
		for (int I = 0; I < (int)G.Mean.size(); I++)
			for (auto Key : Keys)
			{
				double Sum = 0;
				for (int Each : G.Rows) Sum += Rows[Each][I].*Key;
				G.Mean[I].*Key = Sum / G.Rows.size();
			}
		Choose(G, R, Spacing, std::sqrt(Row * Eighth / 4));
	}

	struct Hit { Slot Heard; double Time; int Index; bool bMirrored; };
	std::vector<Hit> Hits;
	std::vector<double> Strengths;
	for (int I = 0; I < (int)Rows.size(); I++)
	{
		const Group& G = Groups[Uses[I].first];
		for (int J = 0; J < (int)Rows[I].size(); J++)
		{
			if (!G.Chosen[J]) continue;
			const double Time = Rows[I][J].Time;
			// Two rows can meet closely, and swing shortens every second gap.
			if (!Hits.empty() && Time - Hits.back().Time < Gap * 0.85) continue;
			Hits.push_back({ G.Mean[J], Time, J, Uses[I].second % 2 == 1 });
			Strengths.push_back(G.Mean[J].Weight());
		}
	}
	// The greatest accents of the whole song call for both sabers.
	std::sort(Strengths.rbegin(), Strengths.rend());
	const size_t Cut = size_t(Strengths.size() * R.Pairs);
	const double Accent = R.Pairs > 0 && Cut < Strengths.size() ? Strengths[Cut] : Never;

	int Counts[2] = {}, Side = 1, Streak = 0;
	double Last[2] = { -Never, -Never };
	for (size_t I = 0; I < Hits.size(); I++)
	{
		const Hit& H = Hits[I];
		const double K = H.Heard.Kick, S = H.Heard.Snare;
		const Kind Drum = K > 1.15 * S && K > 0.9 ? Kick : S > 1.15 * K && S > 0.9 ? Snare : Other;
		const double Width = Widths[H.Index / 2 % 4], Height = Heights[Drum] + Nudges[H.Index % 3];
		const double Before = I ? H.Time - Hits[I - 1].Time : Never, After = I + 1 < Hits.size() ? Hits[I + 1].Time - H.Time : Never;
		if (H.Heard.Weight() >= Accent && std::min(Before, After) >= R.Pair)
		{
			if (Setup.Sabers == 1) Out.push_back({ H.Time, Side, 0, Width, Height });
			else for (int Hand = 0; Hand < 2; Hand++) Out.push_back({ H.Time, Hand, Hand ? 1 : -1, Width, Height });
			Last[0] = Last[1] = H.Time;
			Streak = 0;
			continue;
		}
		// Kicks lean left and snares right, swapping on each repeat. Otherwise
		// alternate. Neither saber has to rush, or do most of the work.
		int Next = Drum == Other ? 1 - Side : (Drum == Snare) != H.bMirrored ? 1 : 0;
		if (Counts[Next] - Counts[1 - Next] >= 3) Next = 1 - Next;
		if (H.Time - Last[Next] < R.Same || (Next == Side && Streak >= 2)) Next = Last[0] < Last[1] ? 0 : Last[1] < Last[0] ? 1 : 1 - Next;
		Streak = Next == Side ? Streak + 1 : 1;
		Side = Next;
		Counts[Side]++;
		Last[Side] = H.Time;
		Out.push_back({ H.Time, Side, Side ? 1 : -1, Width, Height });
	}
	return Out;
}
}
