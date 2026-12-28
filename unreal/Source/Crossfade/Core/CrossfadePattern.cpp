#include "CrossfadePattern.h"

#include <algorithm>
#include <cmath>
#include <limits>

// The drum pattern gets the blocks, busy passages fill in around it, and music
// that repeats gets the same rhythm.
namespace crossfade
{
namespace
{
constexpr double Never = std::numeric_limits<double>::infinity();

// Seconds between blocks, between cuts by one saber, and around a pair.
// Count is the usual number of steps per two bars at 120 BPM. Parts is how
// many steps a beat has. Cuts lean between Outward and Inward, in eighths of a
// turn from vertical. Pairs is how many of both sabers at once a busy row has.
struct Rules { double Count, Gap, Same, Pair, Pairs, Solo; int Parts, Outward, Inward; double Clear; };
const Rules& RulesFor(Difficulty Level)
{
	static const Rules All[3] = {
		{ 7.6, 0.165, 0.36, 0.36, 1, 0.3, 2, 0, 0, 1 },
		{ 10.5, 0.15, 0.32, 0.31, 2, 0.27, 4, -1, 1, 1 },
		{ 15, 0.12, 0.24, 0.28, 3, 0.21, 4, -1, 2, 0.85 },
	};
	return All[(int)Level];
}

enum Kind { Kick, Other, Snare };
// How far each saber's blocks are from the middle, for each beat of a row. The
// middle itself moves, so nobody has to stretch both ways at once.
constexpr double Widths[8] = { 0.24, 0.32, 0.27, 0.36, 0.24, 0.33, 0.38, 0.28 };
constexpr double Heights[3] = { -0.59, -0.40, -0.24 };
constexpr double Rested = 3; // Seconds after which a saber may start over
constexpr double Nudges[3] = { 0, 0.03, -0.03 };

// Strength of each sound at one step, where 1 is the song's average.
struct Slot
{
	double Time = 0;
	double Plain = 0; // On the grid, before following the sound
	int Tick = 0;
	double Sound = 0, Kick = 0, Snare = 0, Voice = 0;
	double Clear = 0; // Against the usual moment nearby
	// Drums carry the rhythm. Overall attack alone favours bright hi-hats.
	double Weight() const { return 0.6 * Sound + 0.25 * Kick + 0.15 * Snare; }
	double Drums() const { return std::min(3.0, 0.7 * Kick + 0.7 * Snare); }
};
// An offbeat needs a sound of its own. On the beat, a block feels right without.
constexpr double ClearOff = 1.5, ClearFine = 1.8;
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

// The attack at every frame, with drums counting for more, and how strong a
// usual moment is around it.
struct Attack
{
	std::vector<float> Now, Usual;
	explicit Attack(const Sounds& Heard)
	{
		const size_t N = Heard.Flux.size();
		std::vector<float> Raw(N);
		auto Add = [&](const std::vector<float>& In, double Share)
		{
			double Sum = 0;
			for (float V : In) Sum += V;
			if (Sum > 0) for (size_t I = 0; I < std::min(N, In.size()); I++) Raw[I] += float(Share * In[I] * In.size() / Sum);
		};
		Add(Heard.Flux, 0.6);
		Add(Heard.Kick, 0.25);
		Add(Heard.Snare, 0.15);
		Now = Raw;
		std::vector<float> Near(N);
		for (size_t I = 0; I < N; I++) for (size_t J = I > 5 ? I - 5 : 0; J <= I + 5 && J < N; J++) Near[I] = std::max(Near[I], Raw[J]);
		constexpr size_t Step = 40, Each = 4, Around = 300;
		std::vector<float> Some;
		for (size_t I = 0; I < N; I += Step)
		{
			Some.clear();
			for (size_t J = I > Around ? I - Around : 0; J < std::min(N, I + Around); J += Each) Some.push_back(Near[J]);
			std::nth_element(Some.begin(), Some.begin() + Some.size() / 2, Some.end());
			// Next to silence, anything would stand out.
			Usual.push_back(std::max(Some[Some.size() / 2], 0.05f));
		}
	}
	// The strongest moment within some frames, and how far it stands out.
	double Find(double From, double To, double& At) const
	{
		float Best = 0;
		const long long First = std::max(0LL, (long long)std::floor(From * SoundRate + 0.5)), Last = std::min((long long)Now.size() - 1, (long long)std::floor(To * SoundRate + 0.5));
		for (long long I = First; I <= Last; I++) if (Now[(size_t)I] > Best) { Best = Now[(size_t)I]; At = double(I) / SoundRate; }
		return Last < First ? 0 : Best / Usual[size_t(First) / 40];
	}
};

Slots Listen(const Options& Setup, const std::vector<double>& Grid, int Parts)
{
	Slots Out;
	const Attack Attacks(Setup.Beat.Heard);
	const double Swing = Setup.Beat.Swing;
	for (int Tick = 0; Tick <= ((int)Grid.size() - 5) * Parts; Tick++)
	{
		const double From = Grid[4 + Tick / Parts], Part = double(Tick % Parts) / Parts;
		Slot S;
		S.Tick = Tick;
		S.Time = From;
		if (Part > 0) S.Time += (Grid[5 + Tick / Parts] - From) * (Part < 0.5 ? 2 * Part * Swing : Swing + (2 * Part - 1) * (1 - Swing));
		if (S.Time > Setup.Duration - 0.25) break;
		S.Plain = S.Time;
		// Players push and drag. Sit on the sound itself when one is close.
		double At = S.Time;
		S.Clear = Attacks.Find(S.Time - 0.025, S.Time + 0.025, At);
		if (Part == 0.5 && Swing == 0.5 && S.Clear < ClearOff && Setup.Tune.Offbeats <= 0)
		{
			// Some songs swing only now and then.
			const double Gap = Grid[5 + Tick / Parts] - From;
			double Late = 0;
			if (const double Clear = Attacks.Find(From + 0.6 * Gap, From + 0.71 * Gap, Late); Clear > 2) { S.Clear = Clear; At = Late; }
		}
		if (S.Clear >= ClearOff) S.Time = At;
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
int OpeningBeat(const Slots& All, int Parts)
{
	double Sum[3][4] = {};
	int Count[4] = {};
	for (const Slot& S : All)
	{
		if (S.Tick % Parts) continue;
		const int K = S.Tick / Parts % 4;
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
		for (size_t I = 0; I < A.size(); I++)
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
	std::vector<bool> Chosen, Big; // Big ones are for both sabers
};

// Choose the steps that carry the rhythm, and leave time to swing. A row may
// repeat, so the space between its end and its start counts too.
void Choose(Group& G, const Rules& R, int Spacing, int PairSpacing, double TempoScale, double Drive, const std::vector<double>& Habit, const Tuning& Tune)
{
	const int Size = (int)G.Mean.size(), Row = 8 * R.Parts, Bar = 4 * R.Parts;
	const double Level = Loudness(G.Mean);
	G.Chosen.assign(Size, false);
	G.Big.assign(Size, false);
	if (Level < 0.06) return; // Silence
	const double Busy = std::clamp(Level * Drive, 0.3, 1.5);
	int Wanted = (int)std::floor(R.Count * Tune.Amount * TempoScale * Busy * Size / Row + 0.5);
	// A quiet passage still has its own accents.
	const double Floor = std::min(0.35, 0.8 * Level);
	std::vector<int> Order(Size);
	std::vector<double> Own(Size), Appeal(Size);
	for (int I = 0; I < Size; I++)
	{
		const Slot& S = G.Mean[I];
		const int Part = S.Tick % R.Parts;
		// The drums heard here, and what they usually do at this point of a bar, come
		// first. Then the beat, and last the words.
		const double Metre = I % Bar == 0 && Size == Row ? 0.6 : Part == 0 ? 0.45 : Part * 2 == R.Parts ? 0.1 : R.Count > 12 ? 0.05 : -0.35;
		Own[I] = 0.5 * S.Drums() + 0.5 * Habit[I % Bar] + 0.25 * std::min(2.0, S.Sound) + 0.3 * std::min(1.5, S.Voice) + Metre + (Tune.bSteady && Part == 0 ? 3 : 0);
		Order[I] = I;
	}
	// The second bar answers the first with nearly the same rhythm.
	for (int I = 0; I < Size; I++)
	{
		const int Twin = I < Bar ? I + Bar : I - Bar;
		Appeal[I] = Size == Row ? 0.6 * Own[I] + 0.4 * Own[Twin] : Own[I];
	}
	std::stable_sort(Order.begin(), Order.end(), [&](int A, int B) { return Appeal[A] > Appeal[B]; });
	auto Clear = [&](int I, int Space, bool bBigOnly)
	{
		for (int J = 0; J < Size; J++)
		{
			const int Apart = std::abs(I - J);
			if ((bBigOnly ? G.Big[J] : G.Chosen[J]) && std::min(Apart, Size - Apart) < Space) return false;
		}
		return true;
	};
	// The heaviest beats are for both sabers, with space around them.
	int Bigs = R.Pairs <= 0 || Size != Row ? 0 : std::max(1, (int)std::floor(R.Pairs * std::min(1.4, Drive) + 0.5));
	for (int I : Order)
	{
		if (Bigs <= 0 || Wanted <= 1) break;
		if (G.Mean[I].Tick % R.Parts || G.Mean[I].Weight() < Floor || !Clear(I, std::max(PairSpacing, Bar / 2), true)) continue;
		G.Chosen[I] = G.Big[I] = true;
		Bigs--;
		Wanted--;
	}
	for (int I : Order)
	{
		if (Wanted <= 0) break;
		const int Part = G.Mean[I].Tick % R.Parts;
		if (Tune.bSteady ? Level < 0.12 : G.Mean[I].Weight() + 0.3 * G.Mean[I].Voice < Floor) continue;
		// Between beats there has to be something to hear.
		if (!Tune.bSteady && Part && G.Mean[I].Clear < R.Clear * std::clamp(1.4 - 0.4 * Tune.Amount, 0.7, 1.0) * (Part * 2 == R.Parts ? ClearOff : ClearFine)) continue;
		if (!Clear(I, Spacing, false) || !Clear(I, PairSpacing, true)) continue;
		G.Chosen[I] = true;
		Wanted--;
	}
}
}

std::vector<double> Clearness(const Sounds& Heard, const std::vector<double>& Times)
{
	std::vector<double> Out;
	if (Heard.Flux.empty()) return Out;
	const Attack Attacks(Heard);
	double At = 0;
	for (double Time : Times) Out.push_back(Attacks.Find(Time - 0.025, Time + 0.025, At));
	return Out;
}

// How quickly the words come in each row, from -1 for none to 1, and which steps
// they fall on. Empty for a song that hardly has any.
static std::vector<double> Singing(const Options& Setup, std::vector<Slots>& Rows)
{
	const auto& Voice = Setup.Beat.Heard.Voice;
	std::vector<double> Rates;
	double Syllables = 0, Seconds = 0;
	for (size_t R = 0; R < Rows.size(); R++)
	{
		const double From = Rows[R][0].Time, To = R + 1 < Rows.size() ? Rows[R + 1][0].Time : Rows[R].back().Time + 0.1;
		int Count = 0;
		for (size_t I = size_t(std::max(0.0, From) * SoundRate); I < size_t(To * SoundRate) && I < Voice.size(); I++)
		{
			if (Voice[I] <= 0) continue;
			Count++;
			Slot* Nearest = &Rows[R][0];
			for (Slot& S : Rows[R]) if (std::abs(S.Time - double(I) / SoundRate) < std::abs(Nearest->Time - double(I) / SoundRate)) Nearest = &S;
			Nearest->Voice = std::max(Nearest->Voice, (double)Voice[I]);
		}
		Rates.push_back(Count / std::max(0.1, To - From));
		Syllables += Count;
		Seconds += To - From;
	}
	const double Usual = Syllables / std::max(1.0, Seconds);
	double Spread = 0;
	for (double V : Rates) Spread += (V - Usual) * (V - Usual) / Rates.size();
	Spread = std::max(std::sqrt(Spread), 0.15 * Usual);
	if (Usual < 0.7) { for (Slots& Each : Rows) for (Slot& S : Each) S.Voice = 0; return {}; }
	for (double& V : Rates) V = std::clamp((V - Usual) / (1.5 * Spread), -1.0, 1.0);
	return Rates;
}

int FirstBeat(const Options& Setup, const std::vector<double>& Grid) { return OpeningBeat(Listen(Setup, Grid, 2), 2); }

std::vector<Bar> SongBars(const Options& Setup, const std::vector<double>& Grid)
{
	std::vector<Bar> Out;
	if (Grid.size() < 10) return Out;
	const Slots All = Listen(Setup, Grid, 2);
	const size_t First = OpeningBeat(All, 2) * 2;
	for (size_t I = First; I + 8 < All.size(); I += 8)
		Out.push_back({ All[I].Time, All[I + 8].Time, Setup.Beat.Heard.Flux.empty() ? 1 : Loudness(Slots(All.begin() + I, All.begin() + I + 8)) });
	return Out;
}

double Pacing::At(double Time) const
{
	if (Points.empty()) return 0;
	const auto Next = std::lower_bound(Points.begin(), Points.end(), Time, [](const std::pair<double, double>& P, double T) { return P.first < T; });
	if (Next == Points.begin()) return Points[0].second;
	if (Next == Points.end()) return Points.back().second;
	const auto Before = std::prev(Next);
	return Before->second + (Next->second - Before->second) * (Time - Before->first) / (Next->first - Before->first);
}

Pacing SongPacing(const Options& Setup, const std::vector<double>& Grid)
{
	Pacing Out;
	const std::vector<Bar> Bars = SongBars(Setup, Grid);
	const auto& Level = Setup.Beat.Heard.Level;
	if (Bars.size() < 8 || Level.empty()) return Out;
	// How busy and how loud each bar is, against the rest of the song.
	std::vector<double> Force(Bars.size());
	for (int Way = 0; Way < 2; Way++)
	{
		std::vector<double> Each;
		for (const Bar& B : Bars)
		{
			double Sum = B.Energy;
			if (Way)
			{
				const size_t From = std::min(Level.size(), size_t(B.Time * SoundRate)), To = std::min(Level.size(), size_t(B.End * SoundRate));
				Sum = 0;
				for (size_t I = From; I < To; I++) Sum += Level[I];
				Sum /= std::max<size_t>(1, To - From);
			}
			Each.push_back(Sum);
		}
		double Mean = 0, Spread = 0;
		for (double V : Each) Mean += V / Each.size();
		for (double V : Each) Spread += (V - Mean) * (V - Mean) / Each.size();
		// A song that hardly changes shouldn't have its noise blown up.
		Spread = std::max({ std::sqrt(Spread), 0.06 * Mean, 1e-9 });
		for (size_t I = 0; I < Each.size(); I++) Force[I] += std::clamp((Each[I] - Mean) / Spread, -2.0, 2.0) / 2;
	}
	for (int I = 0; I < (int)Bars.size(); I++)
	{
		double Sum = 0, Weight = 0;
		for (int J = std::max(0, I - 2); J <= std::min((int)Bars.size() - 1, I + 2); J++) { const double W = 3 - std::abs(I - J); Sum += W * Force[J]; Weight += W; }
		Out.Points.push_back({ (Bars[I].Time + Bars[I].End) / 2, std::clamp(Sum / Weight, -1.0, 1.0) });
	}
	return Out;
}

namespace
{
// How loud the song is between two times, against all of it.
struct Volume
{
	std::vector<double> Sum{ 0 };
	explicit Volume(const Options& Setup) { for (float V : Setup.Beat.Heard.Level) Sum.push_back(Sum.back() + V); }
	double At(double From, double To) const
	{
		const size_t Last = Sum.size() - 1, A = std::min(Last, size_t(std::max(0.0, From) * SoundRate)), B = std::min(Last, size_t(std::max(0.0, To) * SoundRate));
		return A < B && Sum[Last] > 0 ? (Sum[B] - Sum[A]) / double(B - A) / (Sum[Last] / double(Last)) : 1;
	}
};
}

std::vector<std::pair<double, double>> SongChoruses(const Options& Setup, const std::vector<double>& Grid)
{
	std::vector<std::pair<double, double>> Out;
	const std::vector<Bar> Bars = SongBars(Setup, Grid);
	if (Bars.size() < 8) return Out;
	const double Long = Bars[1].Time - Bars[0].Time;
	const Volume Loud(Setup);
	// The music often arrives before the singer does, or just after the first few words.
	for (const auto& Sung : Setup.Choruses)
	{
		double Best = -Never, At = -1;
		for (size_t I = 2; I + 2 < Bars.size(); I++)
		{
			const double Off = (Bars[I].Time - Sung.first) / Long;
			if (Off < -2.4 || Off > 1.4) continue;
			const double Value = Loud.At(Bars[I].Time, Bars[I + 1].End) - Loud.At(Bars[I - 2].Time, Bars[I].Time)
				+ 0.4 * std::clamp((Bars[I].Energy + Bars[I + 1].Energy - Bars[I - 1].Energy - Bars[I - 2].Energy) / 2, -1.0, 1.0) - 0.06 * std::abs(Off);
			if (Value > Best) { Best = Value; At = Bars[I].Time; }
		}
		if (At < 0) At = std::max(0.0, Sung.first);
		if (Sung.second > At + 4 && (Out.empty() || At > Out.back().second)) Out.push_back({ At, std::min(Sung.second, Bars.back().End) });
	}
	return Out;
}

std::vector<Drop> FindDrops(const Options& Setup, const std::vector<double>& Grid)
{
	const std::vector<Bar> Bars = SongBars(Setup, Grid);
	const auto Choruses = SongChoruses(Setup, Grid);
	const Volume Loud(Setup);
	struct Found { size_t Bar; double Rise; };
	std::vector<Found> All, Picked;
	for (size_t I = 2; I + 2 < Bars.size(); I++)
	{
		const double Before = (Bars[I - 1].Energy + Bars[I - 2].Energy) / 2, After = (Bars[I].Energy + Bars[I + 1].Energy) / 2;
		const double Here = Loud.At(Bars[I].Time, Bars[I + 1].End), Louder = Here - Loud.At(Bars[I - 2].Time, Bars[I].Time);
		const bool bDrums = After >= 0.95 && After >= 1.3 * Before;
		bool bStart = false, bInside = Choruses.empty();
		for (const auto& C : Choruses)
		{
			bStart |= std::abs(C.first - Bars[I].Time) < 0.01;
			bInside |= Bars[I].Time > C.first - 0.01 && Bars[I].Time < C.second - 8;
		}
		// Drums that come back in a quiet part aren't a drop. A chorus that arrives with more behind it is, with or without them.
		if (bStart && Here >= 0.9 && Louder + 0.4 * std::min(1.0, After - Before) > 0.08) All.push_back({ I, 10 + Louder + After - Before });
		else if (bDrums && bInside && Here >= 0.95) All.push_back({ I, After - Before });
	}
	std::stable_sort(All.begin(), All.end(), [](const Found& A, const Found& B) { return A.Rise > B.Rise; });
	for (const Found& F : All)
	{
		bool bNear = Picked.size() > Bars.size() / 12;
		for (const Found& P : Picked) bNear |= std::max(F.Bar, P.Bar) - std::min(F.Bar, P.Bar) < 8;
		if (!bNear) Picked.push_back(F);
	}
	std::sort(Picked.begin(), Picked.end(), [](const Found& A, const Found& B) { return A.Bar < B.Bar; });
	std::vector<Drop> Out;
	for (const Found& F : Picked) Out.push_back({ Bars[F.Bar - 1].Time, Bars[F.Bar].Time, Bars[F.Bar].End });
	return Out;
}

double FindPeak(const Options& Setup, const std::vector<double>& Grid)
{
	const std::vector<Bar> Bars = SongBars(Setup, Grid);
	const std::vector<Drop> Drops = FindDrops(Setup, Grid);
	const Volume Loud(Setup);
	// The biggest chorus, which is more often a late one.
	double Best = 0, At = -1;
	for (const auto& C : SongChoruses(Setup, Grid))
	{
		double Value = Loud.At(C.first, std::min(C.second, C.first + 16)) + 0.25 * C.first / Setup.Duration;
		double Lands = C.first;
		for (const Drop& D : Drops) if (D.Time > C.first - 0.01 && D.Time < C.second) { Lands = D.Time; Value += 0.15; break; }
		if (Value > Best) { Best = Value; At = Lands; }
	}
	if (At >= 0) return At;
	const Pacing Pace = SongPacing(Setup, Grid);
	if (Bars.size() < 16 || Pace.Points.empty()) return -1;
	auto Force = [&](size_t From, size_t To) { double Sum = 0; for (size_t I = From; I < To; I++) Sum += Pace.At((Bars[I].Time + Bars[I].End) / 2); return Sum / double(To - From); };
	for (size_t I = 4; I + 4 <= Bars.size(); I++)
	{
		// The loudest four bars, best of all when they arrive suddenly and late in the song.
		const double After = Force(I, I + 4);
		if (After < 0.15) continue;
		const double Value = After + 0.6 * (After - Force(I - 2, I)) + 0.5 * std::clamp(Bars[I].Energy - Bars[I - 1].Energy, -1.0, 1.0) + 0.25 * double(I) / double(Bars.size());
		if (Value > Best) { Best = Value; At = Bars[I].Time; }
	}
	// A drop close by is what the player will feel.
	if (At >= 0) for (const Drop& D : Drops) if (std::abs(D.Time - At) < 2.5 * (Bars[1].Time - Bars[0].Time)) return D.Time;
	return At;
}

std::vector<Step> SongPattern(const Options& Setup, const std::vector<double>& Grid)
{
	std::vector<Step> Out;
	Rules R = RulesFor(Setup.Level);
	const Modifiers Mods = Setup.Mods();
	R.Parts = Mods.bQuick ? 4 : 2;
	if (!Mods.bDoubles) R.Pairs = 0;
	const size_t Row = 8 * R.Parts; // Two bars
	const Slots All = Listen(Setup, Grid, R.Parts);
	if (All.empty()) return Out;

	// Start rows on the first beat of a bar, after any part bar.
	std::vector<Slots> Rows;
	const size_t Part = std::min<size_t>(OpeningBeat(All, R.Parts) * R.Parts, All.size());
	if (Part) Rows.emplace_back(All.begin(), All.begin() + Part);
	for (size_t I = Part; I < All.size(); I += Row) Rows.emplace_back(All.begin() + I, All.begin() + std::min(I + Row, All.size()));

	// The beat says when blocks may come, and the singing how many: quick words
	// bring runs, and held notes and gaps bring rests. Besides that, each eight
	// bars start easy and end with a run, and louder parts of the song are busier.
	const Pacing Pace = SongPacing(Setup, Grid);
	constexpr double Phrase[4] = { -0.30, 0, -0.10, 0.38 };
	std::vector<double> Drives(Rows.size(), 1);
	const int Opening = Part ? 1 : 0;
	for (int I = Opening; I < (int)Rows.size() && !Pace.Points.empty(); I++)
		Drives[I] = 1 + Phrase[(I - Opening) % 4] + 0.35 * Pace.At((Rows[I][0].Time + Rows[I].back().Time) / 2);
	const std::vector<double> Words = Pace.Points.empty() ? std::vector<double>() : Singing(Setup, Rows);
	for (int I = Opening; I < (int)Rows.size() && !Words.empty(); I++)
		Drives[I] = 1 + 0.7 * (Drives[I] - 1) + 0.3 * Words[I];
	for (double& D : Drives) D = std::clamp(D, 0.5, 1.5);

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
				if (std::abs(Drives[Groups[G].Rows[0]] - Drives[I]) > 0.15) continue;
				if (First.size() != Row || Energy > Groups[G].Energy * 1.25 || Groups[G].Energy > Energy * 1.25) continue;
				if (const double Value = Likeness(First, Rows[I]); Value > Best) { Best = Value; Match = G; }
			}
		if (Match < 0) { Match = (int)Groups.size(); Groups.push_back({ {}, Energy, {}, {} }); }
		Uses.push_back({ Match, (int)Groups[Match].Rows.size() });
		Groups[Match].Rows.push_back(I);
	}

	// What the drums usually do at each step of a bar.
	std::vector<double> Habit(Row / 2);
	for (size_t J = 0; J < Row / 2; J++)
	{
		int Count = 0;
		for (int I = Opening; I < (int)Rows.size(); I++)
			for (size_t K = J; K < Rows[I].size(); K += Row / 2) { Habit[J] += Rows[I][K].Drums(); Count++; }
		Habit[J] /= std::max(1, Count);
	}

	std::vector<double> Gaps;
	for (size_t I = 1; I < Grid.size(); I++) Gaps.push_back(Grid[I] - Grid[I - 1]);
	std::nth_element(Gaps.begin(), Gaps.begin() + Gaps.size() / 2, Gaps.end());
	const double Length = Gaps[Gaps.size() / 2] / R.Parts;
	const double Gap = Setup.Sabers == 1 ? R.Solo : R.Gap;
	const int Spacing = std::max(1, (int)std::ceil(Gap / Length - 0.15));
	for (Group& G : Groups)
	{
		G.Mean = Rows[G.Rows[0]];
		for (int I = 0; I < (int)G.Mean.size(); I++)
			for (auto Key : { &Slot::Sound, &Slot::Kick, &Slot::Snare, &Slot::Voice })
			{
				double Sum = 0;
				for (int Each : G.Rows) Sum += Rows[Each][I].*Key;
				G.Mean[I].*Key = Sum / G.Rows.size();
			}
		for (int I = 0; I < (int)G.Mean.size(); I++)
		{
			G.Mean[I].Clear = 0;
			for (int Each : G.Rows) G.Mean[I].Clear += Rows[Each][I].Clear / G.Rows.size();
		}
		double Drive = 0;
		for (int Each : G.Rows) Drive += Drives[Each] / G.Rows.size();
		Choose(G, R, Spacing, (int)std::ceil(R.Pair / Length - 0.001), std::sqrt(Row * Length / 4), Drive, Habit, Setup.Tune);
	}

	const std::vector<Drop> Drops = Mods.bDrop ? FindDrops(Setup, Grid) : std::vector<Drop>();
	enum Moment { Usual, BuildUp, Landing, After };
	auto Around = [&](double Time)
	{
		for (const Drop& D : Drops)
		{
			if (std::abs(Time - D.Time) < 0.01) return Landing;
			if (Time > D.From - 0.01 && Time < D.To - 0.01) return Time < D.Time ? BuildUp : After;
		}
		return Usual;
	};
	struct Hit { Slot Heard; double Time; int Index; bool bMirrored; int Row = 0; Moment When = Usual; bool bBig = false; };
	std::vector<Hit> Hits;
	for (int I = 0; I < (int)Rows.size(); I++)
	{
		const Group& G = Groups[Uses[I].first];
		for (int J = 0; J < (int)Rows[I].size(); J++)
		{
			const double Time = Rows[I][J].Time;
			const Moment When = Around(Time);
			if (!G.Chosen[J] && When != Landing) continue;
			// Rows that sound alike still differ here and there.
			if (!Setup.Tune.bSteady && When != Landing && Rows[I][J].Tick % R.Parts && Rows[I][J].Clear < 1.2) continue;
			if (When == BuildUp && Rows[I][J].Tick % R.Parts) continue;
			if (When == After && Hits.size() && Hits.back().When == Landing && Time - Hits.back().Time < R.Pair) continue;
			// Two rows can meet closely, and swing shortens every second gap.
			if (!Hits.empty() && Time - Hits.back().Time < Gap * 0.85) continue;
			Hits.push_back({ G.Mean[J], Time, J * 2 / R.Parts, Uses[I].second % 2 == 1, I, When, G.Big[J] });
		}
	}
	std::vector<bool> Skipped(Hits.size());
	for (bool bAgain = true; bAgain;)
	{
	bAgain = false;
	Out.clear();
	int Single = -1; // The first hit since both sabers last moved together
	int Counts[2] = {}, Side = 1, Streak = 0;
	double Last[2] = { -Never, -Never };
	// Each saber swings back the way it came. Its angle turns gradually, and
	// only a rest lets it start over.
	const double Beat = Length * R.Parts, Usually = [&] { double Sum = 0; for (float V : Setup.Beat.Heard.Level) Sum += V; return Sum / std::max<size_t>(1, Setup.Beat.Heard.Level.size()); }();
	double Busy[2] = { -Never, -Never }, Trailed = 0;
	int Tied = -1; // The saber whose trail still needs a block to end on
	// How many seconds a sound rings on without much else happening.
	auto RingsFor = [&](const Hit& H, double Long)
	{
		const auto& Level = Setup.Beat.Heard.Level;
		if (!Mods.bTrails || H.When != Usual || H.Time - Trailed < 5.5 * Beat || Usually <= 0) return 0.0;
		const double End = H.Time + Long;
		if (End > Setup.Duration - 1) return 0.0;
		for (const Drop& D : Drops) if (End > D.From - 0.4 && H.Time < D.To) return 0.0;
		double Least = Never, Struck = 0;
		int Count = 0;
		for (size_t I = size_t(H.Time * SoundRate); I < size_t(End * SoundRate) && I + 20 < Level.size(); I += 20)
		{
			double Sum = 0;
			for (size_t J = I; J < I + 20; J++) Sum += Level[J];
			Least = std::min(Least, Sum / 20);
		}
		for (const Slot& S : Rows[H.Row]) if (S.Time > H.Time + 0.05 && S.Time < End) { if (S.Weight() > 2 && S.Clear > 2) return 0.0; Struck += S.Weight(); Count++; }
		return Least > 0.85 * Usually && Count && Struck / Count < 1.05 ? Long : 0.0;
	};
	// Rather a long one, with room for a path to follow.
	auto Rings = [&](const Hit& H)
	{
		const double Long = RingsFor(H, std::clamp(4 * Beat, 1.5, 2.4));
		return Long > 0 ? Long : RingsFor(H, std::clamp(2 * Beat, 0.7, 1.4));
	};
	struct Stroke { double Time = -Never; bool bDown = false; int Lean = 0; } Strokes[2];
	auto Down = [&](int Hand, double Time, Kind Drum)
	{
		const Stroke& S = Strokes[Hand];
		return Time - S.Time > Rested ? Drum != Snare : !S.bDown;
	};
	auto Swing = [&](int Hand, const Hit& H, Kind Drum, bool bDown)
	{
		constexpr int Leans[4] = { 2, -1, 1, 0 };
		Stroke& S = Strokes[Hand];
		int Lean = std::clamp(Drum == Kick ? 0 : Drum == Snare ? 1 : Leans[(H.Index + H.Index / 4) % 4], R.Outward, R.Inward);
		if (H.Time - S.Time < Rested) Lean = std::clamp(Lean, S.Lean - 1, S.Lean + 1);
		S = { H.Time, bDown, Lean };
		// For the right hand: down, leaning in to the left. Up strokes reverse it.
		int Cut = 6 - Lean;
		if (!bDown) Cut += 4;
		return ((Hand ? Cut : 4 - Cut) + 8) % 8;
	};
	auto HandOf = [&](const Step& S) { return Setup.Sabers == 1 ? (int)Setup.Solo : S.Side; };
	auto Put = [&](const Hit& H, int Which, int Lane, double Width, double Height, int Hand, int Cut, double Hold = 0)
	{
		Step S{ H.Time, Which, Lane, Width, Height, Cut };
		S.Hold = Hold;
		// A saber that has just come down is waiting low, so the next block is there too.
		S.Height = std::clamp(S.Height + (Strokes[Hand].bDown ? 0.09 : -0.09), -0.62, -0.21);
		S.Lean = Strokes[Hand].Lean;
		S.bDown = Strokes[Hand].bDown;
		Out.push_back(S);
	};
	for (size_t I = 0; I < Hits.size(); I++)
	{
		const Hit& H = Hits[I];
		if (Skipped[I]) continue;
		const double K = H.Heard.Kick, S = H.Heard.Snare;
		const Kind Drum = K > 1.15 * S && K > 0.9 ? Kick : S > 1.15 * K && S > 0.9 ? Snare : Other;
		const double Width = Widths[H.Index / 2 % 8], Height = Heights[Drum] + Nudges[H.Index % 3];
		const double Before = I ? H.Time - Hits[I - 1].Time : Never, After = I + 1 < Hits.size() ? Hits[I + 1].Time - H.Time : Never;
		const bool bSolo = Setup.Sabers == 1;
		// Both sabers go the same way, or one goes up as the other comes down.
		const bool bLeft = Down(0, H.Time, Drum), bRight = Down(1, H.Time, Drum);
		const bool bBig = H.bBig || (R.Pairs > 0 && (H.When == Landing || (H.When == Moment::After && H.Heard.Tick % (2 * R.Parts) == 0)));
		if (bBig && Busy[0] < H.Time && Busy[1] < H.Time && std::min(Before, After) >= R.Pair
			&& !bSolo && bLeft != bRight && H.When == Landing)
		{
			// A drop lands with both coming down, but one saber is down already. Leave out the least of the hits since
			// they last matched, so that neither has to repeat a stroke.
			int Least = -1;
			auto Matters = [&](const Hit& Each) { return Each.Heard.Weight() + (Each.Heard.Tick % R.Parts ? 0 : 1.5) + (Each.When == Usual ? 0 : 1); };
			for (int J = std::max(0, Single); J < (int)I; J++)
				if (!Skipped[J] && Hits[J].When != Landing && Single >= 0 && (Least < 0 || Matters(Hits[J]) < Matters(Hits[Least]))) Least = J;
			if (Least >= 0 && (Hits[Least].Heard.Tick % R.Parts || H.When == Landing || int(I) - Single > 3))
			{
				Skipped[Least] = bAgain = true;
				break;
			}
		}
		if (bBig && Busy[0] < H.Time && Busy[1] < H.Time && std::min(Before, After) >= R.Pair && true)
		{
			Single = -1;
			const bool bDown = bSolo && Down((int)Setup.Solo, H.Time, Drum), bLand = H.When == Landing;
			if (bSolo) { const int Way = Swing(Setup.Solo, H, Kick, bDown); Put(H, Side, 0, Width, Height, Setup.Solo, Way); }
			else for (int Hand = 0; Hand < 2; Hand++) { const int Way = Swing(Hand, H, Kick, (Hand ? bRight : bLeft) || bLand); Put(H, Hand, Hand ? 1 : -1, Width, Height, Hand, Way); }
			Last[0] = Last[1] = H.Time;
			Tied = -1;
			Streak = 0;
			continue;
		}
		if (Single < 0) Single = (int)I;
		// Kicks lean left and snares right, swapping on each repeat. Otherwise
		// alternate. Neither saber has to rush, or do most of the work.
		int Next = Drum == Other || Before < 0.4 ? 1 - Side : (Drum == Snare) != H.bMirrored ? 1 : 0;
		if (Counts[Next] - Counts[1 - Next] >= 3) Next = 1 - Next;
		if (H.Time - Last[Next] < R.Same || (Next == Side && Streak >= 2)) Next = Last[0] < Last[1] ? 0 : Last[1] < Last[0] ? 1 : 1 - Next;
		if (bSolo ? Busy[Setup.Solo] > H.Time : Busy[0] > H.Time || Busy[1] > H.Time)
		{
			// One saber is following a trail, so the other plays what it can.
			if (bSolo) continue;
			Next = Busy[0] > H.Time ? 1 : 0;
			if (Busy[Next] > H.Time || H.Time - Last[Next] < R.Same) continue;
		}
		else if (Tied >= 0) { Next = Tied; Tied = -1; }
		Streak = Next == Side ? Streak + 1 : 1;
		Side = Next;
		Counts[Side]++;
		Last[Side] = H.Time;
		const int Hand = bSolo ? (int)Setup.Solo : Side;
		const int Way = Swing(Hand, H, Drum, Down(Hand, H.Time, Drum));
		// A ribbon rises from an up stroke and falls into a down stroke, where it is easy to see and follow.
		const double Hold = Strokes[Hand].bDown ? 0 : Rings(H);
		if (Hold > 0)
		{
			Trailed = H.Time;
			Strokes[Hand].Time = H.Time + Hold;
			Last[Side] = H.Time;
			Busy[Hand] = H.Time + Hold - 0.05;
			if (!bSolo) Tied = Side;
		}
		Put(H, Side, Side ? 1 : -1, Width, Height, Hand, Way, Hold);
	}
	}
	return Out;
}
}
