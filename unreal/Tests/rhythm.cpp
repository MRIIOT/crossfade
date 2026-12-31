// Checks the game's own beat and block code without Unreal. Run it with
// tools/test-rhythm.ps1.
//   rhythm test                       check invented songs with known beats
//   rhythm report <level> <file>...   compare songs (44.1 kHz stereo float32)
#include "CrossfadeCore.h"
#include "CrossfadeArm.h"
#include "CrossfadePattern.h"
#include "CrossfadeSweep.h"
#include "PreviewPulse.h"
#include "OrbitSpectrum.h"
#include "CrossfadeStage.h"
#include "CrossfadeClean.h"
#include "CrossfadeLyrics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>

using namespace crossfade;
using Doubles = std::vector<double>;

double Mean(const Doubles& V) { double S = 0; for (double X : V) S += X; return V.empty() ? 0 : S / V.size(); }
double Correlation(const Doubles& A, const Doubles& B)
{
	const double Ma = Mean(A), Mb = Mean(B);
	double Ab = 0, Aa = 0, Bb = 0;
	for (size_t I = 0; I < A.size(); I++) { Ab += (A[I] - Ma) * (B[I] - Mb); Aa += (A[I] - Ma) * (A[I] - Ma); Bb += (B[I] - Mb) * (B[I] - Mb); }
	return Aa * Bb > 0 ? Ab / std::sqrt(Aa * Bb) : 0;
}

int Failures = 0;
void Check(bool bOk, const std::string& What) { if (!bOk) { Failures++; printf("FAIL  %s\n", What.c_str()); } }

struct Limits { double Gap, Same, Pair; };
Limits LimitsFor(Difficulty Level, int Sabers)
{
	const Limits All[3] = { { 0.14, 0.27, 0.35 }, { 0.125, 0.24, 0.3 }, { 0.1, 0.2, 0.27 } };
	Limits L = All[(int)Level];
	if (Sabers == 1) L.Gap = L.Same = Level == Difficulty::Easy ? 0.25 : Level == Difficulty::Normal ? 0.22 : 0.175;
	return L;
}

void CheckPlayable(const std::string& Name, const Options& O)
{
	const Chart Made = MakeLevel(O);
	const std::vector<Note>& Notes = Made.Notes;
	const Limits L = LimitsFor(O.Level, O.Sabers);
	const std::string Where = Name + ", level " + std::to_string((int)O.Level) + ", " + std::to_string(O.Sabers) + " saber: ";
	double Last[2] = { -9, -9 }, Previous = -9;
	int Count[2] = {};
	double Gap = 9, Same = 9, Around = 9;
	bool bPlaces = true, bOrder = true;
	std::map<double, int> Times;
	for (const Note& N : Notes) Times[N.Time]++;
	// Each saber swings back the way it came, turning up to 45 degrees when hurried.
	int Jerks = 0, Opposed = 0;
	const Note* Swung[2] = {};
	for (const Note& N : Notes)
	{
		const Note*& Before = Swung[N.Side];
		auto Turn = [](int A, int B) { const int D = std::abs(A - B) % 8; return std::min(D, 8 - D); };
		// Any way will do for a censored word, and what follows leaves time to wind up.
		if (N.Bleep || (Before && Before->Bleep)) { Before = &N; continue; }
		if (Before && N.Time - Before->Time < 2.9)
		{
			// Only the landing of a drop may ask for the same direction twice.
			bool bRewound = false;
			for (const Drop& D : Made.Drops) bRewound |= std::abs(N.Time - D.Time) < 0.01 && Times[N.Time] == 2;
			Jerks += N.Cut != AnyWay && !bRewound && Turn(N.Cut, (Before->Cut + 4) % 8) > 1;
		}
		const Note* Other = Swung[1 - N.Side];
		if (N.Cut != AnyWay && Other && Other->Time == N.Time) {
			// Together, or one up as the other comes down.
			const int Mirrored = (12 - Other->Cut) % 8;
			Opposed += std::min({ Turn(N.Cut, Mirrored), Turn(N.Cut, Mirrored + 4), Turn(N.Cut, Other->Cut) }) > 1;
		}
		Before = &N;
	}
	Check(!Jerks && !Opposed, Where + std::to_string(Jerks) + " cuts don't flow, " + std::to_string(Opposed) + " pairs pull apart");
	// Someone who follows every arrow should do well. Someone who does the
	// opposite should not.
	for (bool bBackwards : { false, true })
	{
		if (bBackwards && !O.Mods().bArrows) break;
		Game G(O);
		std::vector<Note> Path = G.Notes;
		if (bBackwards) for (Note& N : Path) N.Cut = (N.Cut + 4) % 8;
		for (double T = 0; !G.bFinished; T += 1 / 72.0)
		{
			std::vector<Blade> Blades;
			for (Hand H : { Left, Right }) if (O.Sabers == 2 || H == O.Solo) Blades.push_back(PlayWell(Path, H, T));
			const Vec Head = DodgeWell(G.Walls, T);
			G.Update(T, Blades, &Head);
		}
		if (!bBackwards) Check(!G.BombsHit && !G.WallsHit && !G.TrailsLost && !G.bFailed, Where + std::to_string(G.BombsHit) + " bombs and " + std::to_string(G.WallsHit) + " walls hit, " + std::to_string(G.TrailsLost) + " trails lost, energy " + std::to_string(G.Energy));
		const std::string Got = std::to_string(G.Hits) + " of " + std::to_string(Notes.size()) + " cut, " + std::to_string(G.Perfect) + " perfect, average " + std::to_string(G.AverageCut());
		if (!bBackwards) Check(G.Misses == 0 && G.Perfect >= 0.9 * G.Hits, Where + "following the arrows: " + Got);
		else Check(G.Perfect <= 0.1 * Notes.size() + std::count_if(Notes.begin(), Notes.end(), [](const Note& N) { return N.Bleep > 0; }), Where + "swinging backwards: " + Got);
	}
	for (const Note& N : Notes)
	{
		bOrder &= N.Time >= Previous && N.Time <= O.Duration - 0.25;
		if (N.Time > Previous) Gap = std::min(Gap, N.Time - Previous);
		Same = std::min(Same, N.Time - Last[N.Side]);
		Last[N.Side] = Previous = N.Time;
		Count[N.Side]++;
		bPlaces &= std::abs(N.Position.X) <= (O.Mods().bWalls ? 0.821 : 0.741) && N.Position.Y >= -0.631 && N.Position.Y <= -0.199;
		if (Made.Walls.size()) continue;
		if (O.Sabers == 2) bPlaces &= (N.Position.X < Made.Middle.At(N.Time)) == (N.Side == Left);
		else bPlaces &= N.Side == O.Solo && std::abs(N.Position.X) <= 0.371;
	}
	for (auto It = Times.begin(); It != Times.end(); ++It)
	{
		if (It->second < 2) continue;
		if (It != Times.begin()) Around = std::min(Around, It->first - std::prev(It)->first);
		if (std::next(It) != Times.end()) Around = std::min(Around, std::next(It)->first - It->first);
	}
	char Detail[160];
	snprintf(Detail, sizeof Detail, "gap %.3f, same saber %.3f, around pairs %.3f, %d left, %d right", Gap, Same, Around, Count[0], Count[1]);
	Check(!Notes.empty(), Where + "no blocks");
	Check(bOrder && bPlaces, Where + "a block is out of place");
	// Blocks that come together leave some room between them. A hidden word's halves belong side by side.
	double Tight = 9;
	for (size_t I = 1; I < Notes.size(); I++)
		if (Notes[I].Time == Notes[I - 1].Time && !Notes[I].Bleep) Tight = std::min(Tight, Room(Notes[I - 1], Notes[I]));
		else if (!Notes[I].Bleep) Tight = std::min(Tight, (Notes[I].Time - Notes[I - 1].Time) * std::min(Notes[I].Speed, Notes[I - 1].Speed) - CubeSize);
	Check(Tight > 0.03, Where + "two blocks have only " + std::to_string(Tight) + " m between them");
	// Whatever comes close together stays within easy reach of both arms.
	double Widest = 0;
	for (size_t I = 1; I < Notes.size() && O.Sabers == 2; I++)
		for (size_t J = I; J-- > 0 && Notes[I].Time - Notes[J].Time < 0.4;)
			if (Notes[I].Side != Notes[J].Side) Widest = std::max(Widest, std::abs(Notes[I].Position.X - Notes[J].Position.X));
	Check(Widest <= 0.95, Where + "two blocks are " + std::to_string(Widest) + " m apart");
	Check(Gap >= L.Gap && Same >= L.Same && Around >= std::min(8.9, L.Pair), Where + "too fast: " + Detail);
	if (O.Sabers == 2) Check(std::abs(Count[0] - Count[1]) <= 4 + (int)Notes.size() / 20, Where + "one saber does most of the work: " + Detail);
}

// ---- Invented songs

struct Song
{
	const char* Name;
	double Bpm;
	const char *Kick, *Snare, *Hat, *Bass; // Sixteenths, repeated
	double Swing = 0.5;
	double Quiet0 = 2, Quiet1 = 2;         // Share of the song where the drums drop
	int Bar = 0;                           // Expected first beat, or -1
};
constexpr double Rate = 44100, Offset = 0.37;

std::vector<float> Render(const Song& S, double Duration)
{
	std::vector<float> X(size_t(Duration * Rate));
	std::mt19937 Random(1);
	auto Noise = [&] { return Random() / 2147483648.0 - 1; };
	auto Add = [&](double Time, double Length, auto F)
	{
		const size_t At = size_t(Time * Rate);
		for (size_t I = 0; I < Length * Rate && At + I < X.size(); I++) X[At + I] += float(F(I / Rate));
	};
	const double Beat = 60 / S.Bpm;
	for (int I = 0; ; I++)
	{
		const double Part = I % 4 / 4.0;
		const double Moved = S.Swing == 0.5 ? Part : Part < 0.5 ? Part * 2 * S.Swing : S.Swing + (Part - 0.5) * 2 * (1 - S.Swing);
		const double T = Offset + (I / 4 + Moved) * Beat;
		if (T > Duration) break;
		const double Level = T / Duration > S.Quiet0 && T / Duration < S.Quiet1 ? 0 : 1;
		auto On = [&](const char* P) { return *P && P[I % strlen(P)] == 'x'; };
		if (On(S.Kick) && Level) Add(T, 0.25, [&](double U) { return 0.9 * std::sin(6.2832 * (50 * U + 4 * (1 - std::exp(-U * 35)))) * std::exp(-U * 14); });
		if (On(S.Snare) && Level) Add(T, 0.2, [&](double U) { return 0.45 * Noise() * std::exp(-U * 22) + 0.3 * std::sin(1194 * U) * std::exp(-U * 25); });
		if (On(S.Hat) && Level) { double Old = 0; Add(T, 0.06, [&](double U) { const double N = Noise(), H = N - Old; Old = N; return 0.16 * H * std::exp(-U * 70); }); }
		if (On(S.Bass)) Add(T, 0.3, [&](double U) { return (Level ? 0.4 : 0.15) * std::min(1.0, U * 150) * std::sin(377 * U) * std::exp(-U * 5); });
	}
	for (float& V : X) V = std::tanh(V + float(0.004 * Noise()));
	return X;
}

const Song Invented[] = {
	{ "house 124", 124, "x...", "....x...", "..x.", "..x." },
	{ "techno 138, offbeat bass", 138, "x...", "", "..x.", ".xxx", 0.5, 2, 2, -1 },
	{ "rock 118", 118, "x.......x.x.....", "....x.......x...", "x.x.", "x.x." },
	{ "pop punk 155", 155, "x..x..x.x..x..x.", "....x.......x...", "x.x.", "x.x.", 0.5, 2, 2, -1 },
	{ "trap 140, half time", 140, "x.....x...x.....", "........x.......", "x.x.x.x.x.xxx.x.", "x.....x...x....." },
	{ "drum and bass 174", 174, "x.........x.....", "....x.......x...", "x.x.", "x.....x...x.....", 0.5, 2, 2, -1 },
	{ "shuffle 120", 120, "x.......x.......", "....x.......x...", "x.x.", "x.x.", 0.667, 2, 2, -1 },
	{ "dembow 96", 96, "x...", "...x..x.", "x.x.", "x.....x.", 0.5, 2, 2, -1 },
	{ "funk 108", 108, "x.x....x..x.....", "....x.......x...", "xxxx", "x..x..x...xx..x." },
	{ "garage 132, swung", 132, "x.........x.....", "....x.......x...", "..x.", "x..x..x...x..x..", 0.6 },
	{ "long breakdown 128", 128, "x...", "....x...", "x.x.", "x.....x.", 0.5, 0.4, 0.65 },
};

// A hand that swings low, where the cameras lose it and the headset's guess stands still.
void OutOfView()
{
	Arm Known;
	const Vec Eye{ 0, 0, 0 };
	double Worst = 0, Frozen = 0, Leap = 0;
	Vec Held{}, Was{};
	for (int I = 0; I < 72 * 8; I++)
	{
		const double T = I / 72.0, Pitch = -0.5 + 0.9 * std::sin(T * 6);
		const Vec Along{ 0, std::sin(Pitch), -std::cos(Pitch) }, Elbow{ 0.22, -0.42, -0.05 + 0.03 * std::sin(T * 2) };
		const Vec Hand{ Elbow.X, Elbow.Y + Along.Y * 0.32, Elbow.Z + Along.Z * 0.32 };
		const bool bSeen = Pitch > -0.8;
		if (bSeen) Held = Hand;
		const Vec Out = Known.Find(Eye, Held, Along, bSeen, 1 / 72.0);
		const double Off = std::hypot(Out.X - Hand.X, Out.Y - Hand.Y, Out.Z - Hand.Z);
		if (T > 1) { Worst = std::max(Worst, Off); Frozen = std::max(Frozen, std::hypot(Held.X - Hand.X, Held.Y - Hand.Y, Held.Z - Hand.Z)); Leap = std::max(Leap, std::hypot(Out.X - Was.X, Out.Y - Was.Y, Out.Z - Was.Z)); }
		if (bSeen && Known.Loose < 0.001) Check(Off < 0.02, "a hand in view is moved by " + std::to_string(Off) + " m");
		Was = Out;
	}
	Check(Worst < 0.6 * Frozen && Leap < 0.06, "out of view, a hand is " + std::to_string(Worst) + " m off, or " + std::to_string(Frozen) + " if left alone, and leaps " + std::to_string(Leap));
}

// Walls, bombs, energy, trails, drops and practice.
// Censored words call for every saber, with nothing else around them.
void Bleeps()
{
	const std::vector<float> Funk = Render(Invented[8], 40);
	Options O;
	O.Duration = 40;
	O.Beat = AnalyzeTempo({ Funk.data() }, Funk.size(), Rate);
	const std::vector<double> Times = { 1.0, 6.03, 7.5, 12.2, 15, 21.71, 21.9, 30.33, 39.8 };
	for (int L = 0; L < 3; L++)
		for (int Sabers : { 2, 1 })
			for (double Slow : { 1.0, 1.25 })
				{
					O.Level = Difficulty(L);
					O.Sabers = Sabers;
					O.Slow = Slow;
					Modifiers M = UsualFor(O.Level);
					M.bWalls = M.bBombs = M.bTrails = M.bEnergy = true;
					O.Chosen = M;
					O.Swears = Times;
					const std::string Name = "bleeps, level " + std::to_string(L) + (Sabers == 1 ? ", one saber" : "") + ": ";
					if (Slow == 1) CheckPlayable(Name, O);
					const Chart Made = MakeLevel(O);
					std::vector<double> Found;
					int Blocks = 0;
					for (const Note& N : Made.Notes)
					{
						if (!N.Bleep) continue;
						Blocks++;
						if (Found.empty() || Found.back() != N.Time) Found.push_back(N.Time);
						Check(N.Cut == AnyWay && !N.Hold, Name + "a censored word isn't an ordinary block");
						for (const Note& Other : Made.Notes)
							Check(Other.Bleep == N.Bleep || Other.Time + Other.Hold <= N.Time - (BleepClear - 0.001) * Slow || Other.Time >= N.Time + (BleepClear - 0.001) * Slow, Name + "a block crowds a censored word");
						for (const Wall& W : Made.Walls) Check(W.To < N.Time - 0.3 || W.From > N.Time + 0.3, Name + "a wall crowds a censored word");
						for (const Bomb& B : Made.Bombs) Check(std::abs(B.Time - N.Time) > 0.9, Name + "a bomb crowds a censored word");
					}
					Check(Found.size() >= 3 && Blocks == Sabers * (int)Found.size(), Name + std::to_string(Found.size()) + " words, " + std::to_string(Blocks) + " blocks");
					for (size_t I = 0; I < Found.size(); I++)
					{
						double Off = 9;
						for (double T : Times) Off = std::min(Off, std::abs(T * Slow - Found[I]));
						Check(Off <= 0.121 * Slow && (!I || Found[I] - Found[I - 1] >= BleepEvery * Slow - 0.01), Name + "a word is off by " + std::to_string(Off));
					}
					// Every saber cuts, only one does, and none do.
					for (int Playing : { 2, 1, 0 })
					{
						Game G(O);
						int Hit = 0, Lost = 0;
						for (double T = 0; !G.bFinished && T < 60; T += 1 / 72.0)
						{
							std::vector<Blade> Blades;
							for (Hand H : { Left, Right })
								if ((Sabers == 2 ? H < Playing : H == O.Solo && Playing)) Blades.push_back(PlayWell(G.Notes, H, T));
							G.Energy = 0.9;
							const Vec Head = DodgeWell(G.Walls, T);
							for (const Event& E : G.Update(T, Blades, &Head)) if (E.Kind == Event::Bleep) (E.bHit ? Hit : Lost)++;
						}
						const bool bAll = Playing == 2 || (Sabers == 1 && Playing);
						Check(Hit == (bAll ? (int)Found.size() : 0) && Lost == (bAll ? 0 : (int)Found.size()) && G.BleepsHit == Hit && G.BleepsLost == Lost,
							Name + std::to_string(Playing) + " sabers: " + std::to_string(Hit) + " hit, " + std::to_string(Lost) + " lost of " + std::to_string(Found.size()));
					}
					// Without them, nothing changes.
					O.Chosen->bBleeps = false;
					const Chart Off = MakeLevel(O);
					O.Chosen->bBleeps = true;
					O.Swears.clear();
					const Chart None = MakeLevel(O);
					bool bSame = Off.Notes.size() == None.Notes.size();
					for (size_t I = 0; I < Off.Notes.size() && bSame; I++) bSame = Off.Notes[I].Time == None.Notes[I].Time && !Off.Notes[I].Bleep;
					Check(bSame, Name + "switching bleeps off isn't the same as having none");
				}
	printf("Bleeps: checked at every level, with one and two sabers and slowed\n");
}

void Elements()
{
	const std::vector<float> Audio = Render(Invented[10], 60);
	Options O;
	O.Duration = 60;
	O.Beat = AnalyzeTempo({ Audio.data() }, Audio.size(), Rate);
	auto Play = [](const Options& Setup, auto Blades, auto Head)
	{
		Game G(Setup);
		for (double T = 0; !G.bFinished; T += 1 / 72.0) { const Vec At = Head(G, T); G.Update(T, Blades(G, T), &At); }
		return G;
	};
	auto Well = [](const Game& G, double T) { return std::vector<Blade>{ PlayWell(G.Notes, Left, T), PlayWell(G.Notes, Right, T) }; };
	auto Nobody = [](const Game&, double) { return std::vector<Blade>(); };
	auto Dodge = [](const Game& G, double T) { return DodgeWell(G.Walls, T); };
	auto Still = [](const Game&, double) { return Vec{}; };

	for (int L = 0; L < 3; L++)
	{
		O.Level = Difficulty(L);
		Modifiers All = UsualFor(O.Level);
		All.bWalls = All.bBombs = All.bEnergy = All.bTrails = All.bDrop = true;
		O.Chosen = All;
		const std::string Name = "level " + std::to_string(L) + ": ";
		const Chart Made = MakeLevel(O);
		int Trails = 0;
		for (const Note& N : Made.Notes) Trails += N.Hold > 0;
		printf("Elements, level %d: %d walls, %d bombs, %d trails, %d drops\n", L, (int)Made.Walls.size(), (int)Made.Bombs.size(), Trails, (int)Made.Drops.size());
		Check(Made.Walls.size() >= 3 && Made.Bombs.size() >= 4, Name + "too few walls or bombs");
		Check(Made.Drops.size() == 1 && std::abs(Made.Drops[0].Time - 0.65 * 60) < 2.5, Name + "the drop after the breakdown wasn't found");
		// The world opens up with the song: calm in the breakdown, and at its biggest on the drop.
		double Calm = 9;
		for (double T = 0.5 * 60; T < 0.65 * 60; T += 0.5) Calm = std::min(Calm, Made.Mood.At(T));
		Check(Calm + 0.25 < Made.Mood.At(0.65 * 60 + 8), Name + "the breakdown doesn't feel calmer: " + std::to_string(Calm) + " and " + std::to_string(Made.Mood.At(0.65 * 60 + 8)));
		Check(std::abs(Made.Peak - 0.65 * 60) < 2.5, Name + "the biggest moment is at " + std::to_string(Made.Peak));
		{
			// With the lyrics known, a drop belongs to a chorus, and the music can arrive before the singer.
			Options Sung = O;
			Sung.Choruses = { { 0.65 * 60 + 1.5, 0.65 * 60 + 14 } };
			const Chart Known = MakeLevel(Sung);
			Check(Known.Choruses.size() == 1 && std::abs(Known.Choruses[0].first - Made.Drops[0].Time) < 0.01, Name + "the chorus doesn't start with its music");
			Check(Known.Drops.size() == 1 && Known.Drops[0].Time == Made.Drops[0].Time && Known.Peak == Known.Drops[0].Time, Name + "the drop isn't where the chorus arrives");
			Sung.Choruses = { { 8, 20 } };
			for (const Drop& D : MakeLevel(Sung).Drops) Check(D.Time < 21, Name + "a drop landed outside every chorus");
		}
		if (Made.Drops.size())
		{
			int Together = 0;
			for (const Note& N : Made.Notes) Together += std::abs(N.Time - Made.Drops[0].Time) < 0.02;
			Check(Together == 2, Name + "the drop lands on " + std::to_string(Together) + " blocks");
		}
		for (const Wall& W : Made.Walls)
			for (const Note& N : Made.Notes)
			{
				// The wall passes the cutting distance a little before it reaches the head.
				const double Early = -HitZ / N.Speed;
				if (N.Time < W.From - Early - 0.03 || N.Time > W.To - Early + 0.03) continue;
				const bool bInside = W.Side ? N.Position.X * W.Side > -WallEdge - 0.1 : N.Position.Y > WallBottom - 0.1;
				Check(!bInside, Name + "a block is inside a wall");
			}

		Check(Play(O, Well, Still).WallsHit == (int)Made.Walls.size(), Name + "standing still should hit every wall");
		const Game Lazy = Play(O, Nobody, Dodge);
		Check(Lazy.bFailed && Lazy.WallsHit == 0, Name + "doing nothing should run out of energy");
		// A run of misses in a good song doesn't end it, but missing half of everything does.
		for (int Bad : { 16, -2 })
		{
			Options Long = Options();
			for (int I = 0; I < 240; I++) Long.Beat.Beats.push_back(I / 2.0);
			Long.Duration = 110;
			Long.Level = O.Level;
			Long.Chosen = UsualFor(O.Level);
			Long.Chosen->bEnergy = true;
			Long.Chosen->bWalls = false;
			Game G(Long);
			std::vector<Note> Cut;
			for (size_t I = 0; I < G.Notes.size(); I++) if (Bad > 0 ? I < 40 || I >= size_t(40 + Bad) : I % 4 == 0) Cut.push_back(G.Notes[I]);
			for (double T = 0; !G.bFinished; T += 1 / 72.0)
			{
				std::vector<Blade> Held;
				for (Hand H : { Left, Right })
				{
					const bool bSoon = std::any_of(Cut.begin(), Cut.end(), [&](const Note& N) { return N.Side == H && std::abs(N.Time - T) < 0.12; });
					if (bSoon) Held.push_back(PlayWell(Cut, H, T));
				}
				G.Update(T, Held);
			}
			Check(G.bFailed == (Bad < 0), Name + (Bad > 0 ? "16 misses in a row" : "three misses in four") + (G.bFailed ? " ended the song" : " didn't end the song") + ", " + std::to_string(G.Misses) + " missed, energy " + std::to_string(G.Energy));
		}
		O.Chosen->bEnergy = false;
		Check(!Play(O, Nobody, Dodge).bFailed, Name + "failed with energy switched off");
		auto Drag = [&](const Game& G, double T)
		{
			std::vector<Blade> Out = Well(G, T);
			for (const Bomb& B : G.Bombs) if (std::abs(B.Time - T) < 0.1) Out[1] = { Right, { B.Position.X, B.Position.Y, 0 }, { B.Position.X, B.Position.Y, -1 } };
			return Out;
		};
		Check(Play(O, Drag, Dodge).BombsHit >= 0.8 * Made.Bombs.size(), Name + "bombs didn't notice a saber");

		// Practice: the same level, slower or from partway in.
		O.Chosen.reset();
		const std::vector<Note> Usual = MakeChart(O);
		O.Slow = 1.5;
		const std::vector<Note> Slower = MakeChart(O);
		bool bScaled = Usual.size() == Slower.size();
		for (size_t I = 0; I < Usual.size() && bScaled; I++) bScaled &= std::abs(Slower[I].Time - 1.5 * Usual[I].Time) < 1e-6 && Slower[I].Cut == Usual[I].Cut;
		Check(bScaled, Name + "slower practice changes the blocks");
		O.StartAt = 45;
		const Chart Late = MakeLevel(O);
		Check(Late.Notes.size() && Late.Notes[0].Time >= 47.2 && Late.Notes.size() < Slower.size(), Name + "practice starts in the wrong place");
		O.Slow = 1;
		O.StartAt = 0;
	}

	// Following a trail pays. Letting it go doesn't.
	int Trails = 0;
	for (int L = 0; L < 3; L++)
		for (const Song& S : { Invented[4], Invented[6], Invented[10] })
		{
			std::vector<float> Ringing = Render(S, 60);
			// A long chord under every other bar.
			for (size_t I = 0; I < Ringing.size(); I++)
				if (std::fmod((I / Rate - Offset) * S.Bpm / 60 + 8, 8) < 4)
					for (double Hz : { 220.0, 277.0, 330.0, 660.0, 1320.0 }) Ringing[I] += float(0.06 * std::sin(6.28318 * Hz * I / Rate));
			O.Beat = AnalyzeTempo({ Ringing.data() }, Ringing.size(), Rate);
			O.Level = Difficulty(L);
			O.Chosen = UsualFor(O.Level);
			const Game Good = Play(O, Well, Dodge);
			auto Drop = [&](const Game& G, double T)
			{
				std::vector<Blade> Out = Well(G, T);
				for (const Game::Trail& Each : G.Trails) if (T > Each.Note.Time + 0.15) { Out[Each.Note.Side].Tip.Y -= 2; Out[Each.Note.Side].Base.Y -= 2; }
				return Out;
			};
			const Game Loose = Play(O, Drop, Dodge);
			Trails += Good.TrailsHeld;
			Check(Loose.TrailsHeld == 0 && Loose.TrailsLost == Good.TrailsHeld && Loose.Score <= Good.Score, std::string(S.Name) + ": trails held without a saber");
		}
	Check(Trails > 0, "no trails in any song");
	// Each trail ends on the next block for its saber, and is felt less further away.
	int Joined = 0;
	for (int Sabers : { 1, 2 })
	{
		O.Sabers = Sabers;
		const std::vector<Note> Notes = MakeChart(O);
		for (size_t I = 0; I < Notes.size(); I++)
		{
			const Note& N = Notes[I];
			if (!N.Hold) continue;
			const auto To = std::find_if(Notes.begin() + I + 1, Notes.end(), [&](const Note& M) { return M.Side == N.Side; });
			const Vec End = Follow(N, N.Time + N.Hold);
			Check(To != Notes.end() && std::abs(To->Time - N.Time - N.Hold) < 1e-6 && std::hypot(To->Position.X - End.X, To->Position.Y - End.Y) < 1e-6, "a trail doesn't end on a block");
			Joined++;
			double Felt = 2;
			for (double Off : { 0.05, 0.15, 0.25, 0.33, 0.85 })
			{
				Game G(O);
				double Grip = 0;
				for (double T = 0; T < N.Time + N.Hold / 2; T += 1 / 72.0)
				{
					Blade B = PlayWell(G.Notes, N.Side, T);
					if (T > N.Time + 0.2) for (Vec* P : { &B.Base, &B.Tip }) P->Y += Off;
					G.Update(T, { B, PlayWell(G.Notes, N.Side == Left ? Right : Left, T) });
					if (T < N.Time + N.Hold / 2 - 0.05) continue;
					for (const Game::Trail& Each : G.Trails) Grip = Each.Grip;
				}
				Check(Grip <= Felt && (Off != 0.25 || (Grip > 0 && Grip < 0.9)), "a trail feels as strong " + std::to_string(Off) + " m from it: " + std::to_string(Grip) + ", closer " + std::to_string(Felt));
				Felt = Grip;
			}
			Check(Felt == 0, "a trail is felt from too far away");
			break;
		}
	}
	Check(Joined == 2, "no trails to follow with one saber or two");
	O.Sabers = 2;

	// Slowed audio keeps its length, pitch and timing.
	std::vector<int16_t> Clicks(size_t(8 * 48000 * 2));
	for (int B = 0; B < 16; B++)
		for (int I = 0; I < 4800; I++)
			for (int C = 0; C < 2; C++) Clicks[size_t((B * 24000 + 2400 + I) * 2 + C)] = int16_t(20000 * std::exp(-I / 900.0) * std::sin(I * 0.0576));
	for (double Factor : { 1.25, 1.6667 })
	{
		const std::vector<int16_t> Slow = Stretch(Clicks, Factor);
		Check(std::abs(Slow.size() / double(Clicks.size()) - Factor) < 0.001, "slowed audio has the wrong length");
		double Worst = 0;
		for (int B = 0; B < 16; B++)
		{
			const long long Expected = (long long)((B * 24000 + 2400) * Factor);
			long long Found = -99999;
			for (long long I = Expected - 4000; I < Expected + 4000 && Found < 0; I++) if (I >= 0 && std::abs(Slow[size_t(I * 2)]) > 6000) Found = I;
			Worst = std::max(Worst, std::abs(double(Found - Expected)) / 48);
		}
		std::vector<int16_t> Tone(size_t(4 * 48000 * 2));
		for (size_t I = 0; I < Tone.size(); I++) Tone[I] = int16_t(12000 * std::sin(6.28318 * 440 * double(I / 2) / 48000));
		const std::vector<int16_t> Long = Stretch(Tone, Factor);
		int Crossings = 0;
		for (size_t I = 48000; I < 48000 * 3; I++) Crossings += (Long[I * 2] < 0) != (Long[I * 2 + 2] < 0);
		const double Heard = Crossings / 4.0;
		printf("Slowed %.2f times: beats within %.1f ms, 440 Hz becomes %.0f Hz\n", Factor, Worst, Heard);
		Check(Worst < 22, "slowed beats move by " + std::to_string(Worst) + " ms");
		Check(std::abs(Heard - 440) < 6, "slowing changes the pitch");
	}
}

// Taps put a wrong beat right, and leave a right one alone.
// Talking or silence around a song is left out. The song itself never is, however it begins and ends.
void FindingMusic()
{
	std::mt19937 Random(11);
	std::uniform_real_distribution<double> Any(0, 1);
	// Somebody talking: quiet bursts of hiss and hum with uneven gaps.
	auto Talk = [&](std::vector<float>& Out, double Long)
	{
		const size_t End = Out.size() + size_t(Long * Rate);
		while (Out.size() < End)
		{
			const double Pitch = 100 + 120 * Any(Random), Loud = 0.02 + 0.06 * Any(Random);
			const size_t Sound = size_t((0.08 + 0.25 * Any(Random)) * Rate), Gap = size_t((0.02 + (Any(Random) < 0.2 ? 0.9 : 0.12) * Any(Random)) * Rate);
			for (size_t I = 0; I < Sound; I++) Out.push_back(float(Loud * std::sin(3.14159 * I / Sound) * (std::sin(2 * 3.14159 * Pitch * I / Rate) + 0.15 * (Any(Random) - 0.5))));
			Out.insert(Out.end(), Gap, 0.f);
		}
		Out.resize(End);
	};
	for (const Song& S : Invented)
	{
		const std::vector<float> Music = Render(S, 90);
		const Extent Alone = FindMusic(AnalyzeTempo({ Music.data() }, Music.size(), Rate), 90);
		Check(Alone.From == 0 && Alone.To == 90, std::string(S.Name) + " alone: leaves out some of the music");
		// The last 20 seconds fade away, and the first 15 are quiet.
		std::vector<float> Soft = Music;
		for (size_t I = 0; I < Soft.size(); I++) { const double T = double(I) / Rate; Soft[I] *= float(T < 15 ? 0.3 : T > 70 ? std::max(0.0, (92 - T) / 22) : 1); }
		const Extent Gentle = FindMusic(AnalyzeTempo({ Soft.data() }, Soft.size(), Rate), 90);
		Check(Gentle.From == 0 && Gentle.To > 84, std::string(S.Name) + ", quiet at first and fading away: music from " + std::to_string(Gentle.From) + " to " + std::to_string(Gentle.To));
		std::vector<float> Film;
		Talk(Film, 14);
		Film.insert(Film.end(), Music.begin(), Music.end());
		Talk(Film, 12);
		Film.resize(Film.size() + size_t(10 * Rate));
		const double Long = double(Film.size()) / Rate;
		const Extent Found = FindMusic(AnalyzeTempo({ Film.data() }, Film.size(), Rate), Long);
		Check(std::abs(Found.From - 14) < 2.5 && std::abs(Found.To - 104) < 4, std::string(S.Name) + " in a film: music from " + std::to_string(Found.From) + " to " + std::to_string(Found.To));
	}
}

void Tapping()
{
	std::mt19937 Random(7);
	std::normal_distribution<double> Human(-0.015, 0.02);
	for (const Song& S : Invented)
	{
		const double Duration = 60, Beat = 60 / S.Bpm;
		const std::vector<float> Audio = Render(S, Duration);
		const Tempo Right = AnalyzeTempo({ Audio.data() }, Audio.size(), Rate);
		// Tap along to every beat, or every second one if that is too fast.
		const int Every = S.Bpm > 165 ? 2 : 1;
		auto TapFrom = [&](double From) { Doubles T; for (int I = (int)std::ceil((From - Offset) / Beat); (int)T.size() < TapsWanted; I += Every) T.push_back(Offset + I * Beat + Human(Random)); return T; };
		auto Good = [&](const Tempo& T)
		{
			// Every real beat, or every second one, has a beat of the grid on it.
			int Near = 0, Count = 0;
			for (double B : T.Beats)
			{
				if (B < 4 || B > 56) continue;
				const double At = (B - Offset) / Beat;
				Count++;
				Near += std::abs(At - std::round(At)) * Beat < 0.045;
			}
			return Count > 20 && Near >= 0.95 * Count;
		};
		const Doubles Taps = TapFrom(15);
		if (Good(Right))
		{
			const Tapped T = TapBeats(Right, Taps, Duration);
			Check(T.Result == Tapped::Same && T.Beat.Beats == Right.Beats, std::string(S.Name) + ": taps changed a beat that was right");
		}
		for (double Wrong : { 1.5, 2 / 3.0, 4 / 3.0, 0.75 })
		{
			Tempo Bad = Right;
			Bad.Beats.clear();
			for (double T = 0.2; T < Duration; T += Beat * Wrong) Bad.Beats.push_back(T);
			const Tapped T = TapBeats(Bad, Taps, Duration);
			Check(T.Result == Tapped::Retimed && Good(T.Beat), std::string(S.Name) + ": taps didn't correct a tempo " + std::to_string(Wrong) + " times too slow, " + std::to_string(T.Beat.Bpm) + " BPM");
		}
		for (double Late : { 0.5, 0.25, 0.75 })
		{
			Tempo Bad = Right;
			Bad.Beats.clear();
			for (double T = Offset + Late * Beat; T < Duration; T += Beat) Bad.Beats.push_back(T);
			const Tapped T = TapBeats(Bad, Taps, Duration);
			Check(T.Result == Tapped::Moved && Good(T.Beat), std::string(S.Name) + ": taps didn't move beats that were " + std::to_string(Late) + " late");
		}
		Doubles Random5;
		for (int I = 0; I < TapsWanted; I++) Random5.push_back(15 + I * Beat + (I * 7 % 5 - 2) * 0.17 * Beat);
		Check(TapBeats(Right, Random5, Duration).Result == Tapped::Unclear, std::string(S.Name) + ": uneven taps were believed");
	}
}

void Words()
{
	for (const char* Bad : { " fuck", "Motherfuckers,", " f***", "n***a.", " ass.", "Bitch!", " bullshit", " ****" }) Check(IsSwear(Bad), std::string("missed ") + Bad);
	for (const char* Fine : { " class", "Dickens", "hello", " *music*", "assist", "cocktail", "", " a", "pass" }) Check(!IsSwear(Fine), std::string("flagged ") + Fine);
	Check(Shown(" Fuck,", true) == "F***," && Shown(" Fuck,", false) == "Fuck," && Shown(" niggas", false) == "n*****", "starred words");
	const std::vector<Word> W{ { 1, 1.2, " what" }, { 1.3, 1.5, " the" }, { 1.5, 1.8, " fuck" }, { 1.8, 2, " shit" }, { 5, 5.3, " ass" }, { 5.4, 6, " class" } };
	const std::vector<Span> S = SwearSpans(W);
	Check(S.size() == 2 && S[0].Start < 1.45 && S[0].End > 2 && S[1].Start < 4.95 && S[1].End > 5.3 && S[1].End < 6, "spans to hide");
	// Published words add what wasn't heard, and don't count a word twice.
	const std::vector<Word> Printed{ { 1.55, 1.8, "****" }, { 5.1, 5.3, "ass" }, { 9, 9.3, "\nshit" }, { 10, 10.2, "class" } };
	Check(SwearSpans(W, Printed).size() == 3 && SwearSpans(W, Printed)[2].Start < 8.9 && SwearSpans(W, Printed)[2].End > 9.4, "spans from published lyrics");
	Check(SwearStarts(W, Printed).size() == 4 && SwearStarts(W, {}).size() == 3, "swear words counted twice");
	// A title that was heard as swearing is put back, but real swearing beside a title's words stays.
	const char* RockFile = "Someone - Rock Your Body (Official Video) [TSVHoHyErBQ].m4a";
	std::vector<Word> Rock{ { 1, 1.2, " wanna" }, { 1.2, 1.5, " Fuck" }, { 1.5, 1.7, " your" }, { 1.7, 2, " body," }, { 3, 3.2, " me" }, { 3.2, 3.5, " fuck" }, { 3.5, 3.7, " you" }, { 4, 4.2, " shit" }, { 4.2, 4.4, " my" }, { 5, 5.2, " fuck" }, { 5.2, 5.4, " that" } };
	Check(FixTitle(Rock, RockFile) && Rock[1].Text == " rock" && Rock[5].Text == " rock" && Rock[7].Text == " shit" && Rock[9].Text == " fuck", "a title heard as swearing");
	Check(!FixTitle(Rock, RockFile), "a title fixed twice");
	std::vector<Word> Short{ { 1, 2, " fuck" }, { 2, 3, " your" }, { 3, 4, " body" } };
	Check(FixTitle(Short, "Rock Your Body.m4a") && Short[0].Text == " rock", "a title without an id");
	auto Kept = [](const char* Title, std::vector<Word> Heard) { const auto Was = Heard; return !FixTitle(Heard, Title) && std::equal(Heard.begin(), Heard.end(), Was.begin(), [](const Word& A, const Word& B) { return A.Text == B.Text; }); };
	Check(Kept("Can I Get A... [xSCR9wkvvJE].m4a", { { 1, 2, " can" }, { 2, 3, " I" }, { 3, 4, " get" }, { 4, 5, " a" }, { 5, 6, " fuck" }, { 6, 7, " you" } }), "swearing after a title");
	Check(Kept(RockFile, { { 1, 2, " fuck" }, { 2, 3, " you" }, { 3, 4, " all" } }) && Kept("Fuck You Now", { { 1, 2, " fuck" }, { 2, 3, " you" }, { 3, 4, " now" } }) && Kept("", { { 1, 2, " shit" } }), "real swearing changed");
	// Lyrics overrule a swear word that they show was something else, but not where they are silent, censored or for another version.
	std::vector<Word> Heard, Sheet;
	for (int I = 0; I < 200; I++) { Heard.push_back({ I * 0.5, I * 0.5 + 0.4, " la" }); Sheet.push_back({ I * 0.5 + 0.1, I * 0.5 + 0.4, " la" }); }
	Heard[40].Text = " shit";
	Heard[100].Text = " fuck";
	auto Left = [&](const std::vector<Word>& Print, bool bClean) { int Count = 0; for (const Word& Each : Believed(Heard, Print, bClean)) Count += IsSwear(Each.Text); return Count; };
	Check(Left({}, true) == 2 && Left(Sheet, true) == 0 && Left(Sheet, false) == 2, "believing lyrics without swearing");
	std::vector<Word> Rude = Sheet, Gap = Sheet;
	Rude[102].Text = " f***";
	Check(Left(Rude, false) == 1, "believing lyrics with swearing");
	Gap.erase(Gap.begin() + 38, Gap.begin() + 43);
	Check(Left(Gap, true) == 1, "a swear word that the lyrics leave out");
	for (int I = 0; I < 10; I++) Heard[size_t(I * 5)].Text = " damn";
	Check(Left(Sheet, true) == 12 - 1, "censored lyrics believed");
	Check(HasSwear("what the **** now") && HasSwear("shit") && !HasSwear("a class act") && !HasSwear(""), "swearing in a line");
	const auto Lines = LyricLines(W);
	Check(Lines.size() == 2 && Lines[0].second == 4 && Lines[1].first == 4 && Lines[1].second == 6, "lyric lines");
	// Cutting or reversing the voice stays off the words on either side, and a word that was both heard and published counts once.
	const std::vector<Word> Close{ { 1, 1.3, "you" }, { 1.3, 1.6, "fucking" }, { 1.6, 1.9, "shit" }, { 1.9, 2.4, "know" }, { 5, 5.02, "damn" } };
	const auto Alone = SwearWords(Close, { { 1.35, 1.6, "fucking" }, { 1.7, 1.9, "shit" }, { 8, 8.4, "ass" } });
	Check(Alone.size() == 4 && Alone[0].Start > 1.25 && Alone[0].End <= Alone[1].Start && Alone[1].End < 1.9 && Alone[2].End > 5.17 && Alone[3].Start > 7.9, "only swear words cut or reversed");
	std::vector<int16_t> Tone(48000 * 2, 10000);
	Mute(Tone, 48000, { 0.25, 0.5 });
	Check(Tone[24000 - 200] == 10000 && Tone[36000] == 0 && Tone[48200] == 10000, "muted span");
	// Backwards means each side in the opposite order, with the song untouched around it and no jumps.
	std::vector<int16_t> Ramp(48000 * 2);
	for (size_t I = 0; I < 48000; I++) { Ramp[I * 2] = int16_t(I / 2); Ramp[I * 2 + 1] = int16_t(-int(I / 3)); }
	std::vector<int16_t> Turned = Ramp;
	Reverse(Turned, 48000, { 0.25, 0.75 });
	bool bRight = true;
	for (size_t I = 12000 + 960; I < 36000 - 960; I++) for (size_t C = 0; C < 2; C++) bRight &= Turned[I * 2 + C] == Ramp[(47999 - I) * 2 + C];
	for (size_t I = 0; I < 12000; I++) bRight &= Turned[I * 2] == Ramp[I * 2] && Turned[(47999 - I) * 2] == Ramp[(47999 - I) * 2];
	for (size_t I = 1; I < 48000; I++) bRight &= std::abs(Turned[I * 2] - Turned[I * 2 - 2]) < 60;
	Check(bRight, "reversed span");
	std::vector<int16_t> Bare(1000, 500), Sung = Bare;
	for (size_t I = 0; I < 500; I++) Sung[I * 2] = int16_t(500 + I);
	ReverseVoice(Sung, Bare);
	Check(Bare[0] == 999 && Bare[998] == 500 && Bare[1] == 500, "only the voice reversed");
	// A 1 kHz tone keeps its level at the model's lower rate.
	for (size_t I = 0; I < Tone.size(); I++) Tone[I] = int16_t(16384 * std::sin(6.283185307 * 1000 * double(I / 2) / 48000));
	const std::vector<float> Low = ForListening(Tone, 48000, 0.2, 0.7);
	double Power = 0;
	for (float X : Low) Power += X * X;
	Check(Low.size() == 8000 && std::abs(std::sqrt(2 * Power / double(Low.size())) - 0.5) < 0.02, "audio for listening");
}

/** Lyrics timed for an album must follow a video that starts late and has an extra break. */
void PublishedLyrics()
{
	const auto Read = ReadLyrics("[ti:Name]\n[00:12.50][00:20.00]Once  <00:12.70>more\r\n[00:14.00]\n[00:30.25] \xC3\x89" "chame\nnonsense\n[01:02]Last");
	Check(Read.size() == 4 && Read[0].Text == "Once more" && Read[0].Start == 12.5 && Read[0].End == 14 && Read[1].Start == 20 && Read[2].Text == "\xC3\x89" "chame" && Read[3].Start == 62, "reading lyrics");
	std::mt19937 Random(5);
	const char* Sounds[] = { "ba", "lo", "mi", "ter", "san", "ke", "vo", "rin", "du", "pal" };
	std::vector<LyricLine> Lines;
	std::vector<Word> Truth, Heard;
	std::vector<float> Loud(size_t(200 * VoiceRate), 0.01f);
	for (int N = 0; N < 40; N++)
	{
		LyricLine Line{ 10 + N * 4.0 + (Random() % 10) * 0.1, 0, {} };
		Line.End = 10 + (N + 1) * 4.0;
		const double Shift = N < 25 ? 6.4 : 14.0;
		for (int W = 0; W < 6; W++)
		{
			std::string Text = N % 5 == 4 ? std::string("chorus") + Sounds[W] : std::string(Sounds[Random() % 10]) + Sounds[Random() % 10] + Sounds[Random() % 10];
			Line.Text += (W ? " " : "") + Text;
			Truth.push_back({ Line.Start + Shift + W * 0.42, 0, Text });
			// The model gets about half of it.
			Heard.push_back({ Truth.back().Start + (Random() % 10) * 0.02, 0, Random() % 2 ? " " + Text : " what" });
		}
		for (double T = Line.Start + Shift; T < Line.Start + Shift + 2.5; T += 1 / VoiceRate) Loud[size_t(T * VoiceRate)] = 0.3f;
		Lines.push_back(Line);
	}
	auto Good = [&](const LyricFit& Fit) { int Right = 0; for (size_t N = 0; N < Fit.Shift.size(); N++) Right += std::abs(Fit.Shift[N] - (N < 25 ? 6.4 : 14.0)) < 0.35; return Fit.IsSure() && Right >= 39; };
	const LyricFit Fit = FitLyrics(Lines, Heard, {}, 200);
	Check(Good(Fit), "lyrics didn't fit the words heard");
	Check(Good(FitLyrics(Lines, {}, VoiceStarts(Loud), 200)), "lyrics didn't fit the voice");
	std::vector<LyricLine> Other = Lines;
	for (size_t N = 0; N < Other.size(); N++) Other[N].Text = "nothing like any of it";
	Check(!FitLyrics(Other, Heard, {}, 200).IsSure() && !FitLyrics(Lines, {}, {}, 200).IsSure() && !FitLyrics({}, Heard, {}, 200).IsSure(), "lyrics of another song fitted");
	// Partway through hearing a song, the part that has been heard fits already, and the wrong words still don't.
	bool bSure = false;
	const LyricFit Part = FitSoFar(Lines, Heard, 110, 0, bSure);
	Check(bSure && Part.Shift.size() >= 15 && std::abs(Part.Shift[3] - 6.4) < 0.35, "the first lyrics didn't fit");
	FitSoFar(Other, Heard, 110, 0, bSure);
	Check(!bSure, "the first lyrics of another song fitted");
	const std::vector<Word> Timed = TimeLyrics(Lines, Fit, Heard, 200);
	Check(LinesOf(Timed).size() == Lines.size() && LinesOf(Timed)[4].Text == Lines[4].Text, "lines were lost from the lyrics");
	int Near = 0;
	bool bOrder = true;
	for (size_t I = 0; I < Timed.size() && I < Truth.size(); I++) { Near += std::abs(Timed[I].Start - Truth[I].Start) < 0.35; bOrder &= !I || Timed[I].Start > Timed[I - 1].Start; }
	Check(Timed.size() == Truth.size() && Near > int(Truth.size()) * 95 / 100 && bOrder, "lyric words are at the wrong times: " + std::to_string(Near));
	Check(LyricLines(Timed).size() >= 40 && Shown(Timed[0].Text, true)[0] != '\n', "lyric lines don't begin where they should");
}

void TestChoruses()
{
	// Three choruses of four lines, each a little different, between verses that never repeat.
	std::vector<LyricLine> Lines;
	const char* Chorus[4] = { "we all go up tonight", "over the river and far", "nobody knows my name", "so sing it again now" };
	for (int Part = 0, Line = 0; Part < 6; Part++)
		for (int I = 0; I < 4; I++, Line++)
		{
			const std::string N = std::to_string(Line);
			Lines.push_back({ Line * 4.0, Line * 4.0 + 4, Part % 2 ? std::string(Chorus[I]) + (Part == 3 ? " oh" : "") : "verse" + N + " word" + N + " thing" + N });
		}
	const std::vector<Span> Found = FindChoruses(Lines);
	Check(Found.size() == 3 && Found[0].Start == 16 && Found[1].Start == 48 && Found[2].Start == 80, "the choruses weren't found: " + std::to_string(Found.size()));
	Lines.erase(std::remove_if(Lines.begin(), Lines.end(), [](const LyricLine& L) { return L.Text[0] != 'v'; }), Lines.end());
	Check(FindChoruses(Lines).empty() && FindChoruses({}).empty(), "a song without a chorus has one");
}

void TestLoudness()
{
	for (const int Rate : { 44100, 48000 })
		for (const double Peak : { 1.0, 0.1 })
		{
			// By definition, a full 997 Hz tone on both sides is at 0 LUFS. Silence around it doesn't count.
			std::vector<int16_t> Tone(size_t(Rate) * 2 * 20);
			for (int I = 0; I < Rate * 10; I++) Tone[size_t(I) * 2] = Tone[size_t(I) * 2 + 1] = int16_t(32767 * Peak * std::sin(2 * 3.14159265358979 * 997 * I / Rate));
			const double Heard = Loudness(Tone, Rate);
			Check(std::abs(Heard - 20 * std::log10(Peak)) < 0.2, "a tone sounds " + std::to_string(Heard) + " LUFS loud");
		}
	Check(std::abs(LevelGain(-23) - 4.47) < 0.05 && LevelGain(-10) == 1 && LevelGain(-70) == 1 && LevelGain(-40) < 5.7, "songs aren't levelled");
	// Boosted peaks stay under the limit, and quiet parts keep all of the boost.
	std::mt19937 Random(5);
	std::vector<float> Song(48000 * 4);
	for (size_t I = 0; I < Song.size(); I++) Song[I] = (I / 48000 == 2 ? 2.4f : 0.5f) * (float(Random() % 2001) / 1000 - 1);
	Limiter L;
	float Most = 0, Calm = 1;
	for (size_t I = 0; I < Song.size(); I++)
	{
		const float Gain = L.Next(I + Limiter::Ahead < Song.size() ? std::abs(Song[I + Limiter::Ahead]) : 0);
		Most = std::max(Most, std::abs(Song[I]) * Gain);
		if (I < 90000 || I > 180000) Calm = std::min(Calm, Gain);
	}
	Check(Most < 0.96f && Calm > 0.97f, "the limiter lets through " + std::to_string(Most) + " and holds back " + std::to_string(Calm));
}

void TestSpectrum()
{
	for (int SampleRate : {44100, 48000})
	{
		std::vector<int16_t> Stereo(2 * SampleRate);
		float Bars[16]{};
		for (int Band : {0, 6, 14})
		{
			const double Hz = 55 * std::exp2(Band * .5);
			for (int I = 0; I < SampleRate; ++I)
			{
				Stereo[2*I] = int16_t(3000 * std::sin(6.283185307 * Hz * I / SampleRate));
				Stereo[2*I+1] = -Stereo[2*I];
			}
			OrbitSpectrum(Stereo.data(), SampleRate, SampleRate, 1., Bars, 0);
			Check(Bars[Band] > .25f && std::max_element(Bars, Bars+16) == Bars+Band, "spectrum frequency and stereo phase");
		}
		PreviewPulse Pulse;
		std::fill(Stereo.begin() + SampleRate, Stereo.end(), int16_t(0));
		Pulse.Analyze(Stereo, SampleRate, 12.5, [] { return false; });
		Check(Pulse.Frames.size() == 30 && Pulse.Read(12.8, Bars) && Bars[14] > .25f, "preview follows the local playhead");
		Check(!Pulse.Read(13.3, Bars) && *std::max_element(Bars, Bars+16) == 0, "silent preview clears the ring");
		Check(!Pulse.Read(12.4, Bars) && !Pulse.Read(13.5, Bars), "no preview outside the decoded window");
		Pulse.Analyze(Stereo, SampleRate, 0, [] { return true; });
		Check(!Pulse.Read(.3, Bars), "cancelled preview discards the old song");
		OrbitSpectrum(Stereo.data(), SampleRate / 2, SampleRate, .75, Bars, 1);
		Check(*std::max_element(Bars, Bars+16) == 0, "spectrum stops at the decode boundary");
		OrbitSpectrum(nullptr, 0, SampleRate, -.1, Bars, 0);
		std::fill(Stereo.begin(), Stereo.end(), int16_t(0));
		OrbitSpectrum(Stereo.data(), SampleRate, SampleRate, .01, Bars, 0);
		Check(*std::max_element(Bars, Bars+16) == 0, "silent intro");
	}
}

/** Blocks belong where the sounds are, and each knob does what it says. */
void Tunes()
{
	constexpr double Beat = 0.4, Length = 60;
	auto Make = [&](std::initializer_list<double> Parts, double Early)
	{
		Options O;
		O.Duration = Length;
		Sounds& H = O.Beat.Heard;
		for (auto* Each : { &H.Flux, &H.Kick, &H.Snare, &H.Level }) Each->assign(size_t(Length * SoundRate), 0.05f);
		for (int I = 0; (I + 1) * Beat < Length; I++)
		{
			O.Beat.Beats.push_back(I * Beat);
			for (double Part : Parts)
			{
				const double At = (I + Part) * Beat - (I % 2 && Part == 0 ? Early : 0);
				const size_t F = size_t(At * SoundRate + 0.5);
				H.Flux[F] = 1;
				(I % 2 ? H.Snare : H.Kick)[F] = 1;
			}
		}
		O.Beat.Bpm = 60 / Beat;
		return O;
	};
	auto Off = [&](const std::vector<Note>& Notes, std::initializer_list<double> Parts, double Early)
	{
		int Count = 0;
		for (const Note& N : Notes)
		{
			bool bNear = false;
			const int I = int(N.Time / Beat + 0.1);
			for (int K = I - 1; K <= I + 1; K++) for (double Part : Parts) bNear |= std::abs(N.Time - (K + Part) * Beat + (K % 2 && Part == 0 ? Early : 0)) < 0.008;
			Count += !bNear;
		}
		return Count;
	};
	for (int L = 0; L < 3; L++)
	{
		const std::string Where = " at level " + std::to_string(L);
		Options O = Make({ 0 }, 0);
		O.Level = Difficulty(L);
		Check(Off(MakeChart(O), { 0 }, 0) == 0, "blocks between beats that have no sound" + Where);
		O = Make({ 0 }, 0.02);
		O.Level = Difficulty(L);
		Check(Off(MakeChart(O), { 0 }, 0.02) == 0, "blocks don't follow beats played early" + Where);
		O = Make({ 0, 0.66 }, 0);
		O.Level = Difficulty(L);
		const auto Swung = MakeChart(O);
		Check(Off(Swung, { 0, 0.66 }, 0) == 0 && (!L || Off(Swung, { 0 }, 0) > 5), "blocks miss swung offbeats" + Where);

		O = Make({ 0, 0.5 }, 0);
		O.Level = Difficulty(L);
		// These sounds never fade, so nearly everything would be a trail.
		O.Chosen = UsualFor(O.Level);
		O.Chosen->bTrails = O.Chosen->bDoubles = false; // Equal sounds would all be accents too
		const auto Usual = MakeChart(O);
		auto With = [&](Tuning T) { Options Q = O; Q.Tune = T; CheckPlayable("tuned", Q); return MakeChart(Q); };
		const auto Late = With({ 0.045 });
		Check(Late.size() == Usual.size() && std::abs(Late[9].Time - Usual[9].Time - 0.045) < 1e-9, "timing doesn't move blocks" + Where);
		const auto Few = With({ 0, 0.6 }), Many = With({ 0, 1.4 }), Half = With({ 0, 1, 0, true }), Steady = With({ 0, 1, 0, false, true });
		Check(Few.size() < 0.85 * Usual.size() && Many.size() >= Usual.size(), "amount doesn't change the blocks" + Where);
		Check(Half.size() < Usual.size() && Half.size() > 20, "half time has " + std::to_string(Half.size()) + " blocks, against " + std::to_string(Usual.size()) + Where);
		Check(Off(Steady, { 0, 0.5 }, 0) == 0 && Steady.size() > 40, "steady blocks leave the beat" + Where);

		// Change the blocks partway through, keeping the score.
		Game G(O);
		auto Play = [&](double From, double To)
		{
			for (double T = From; T < To; T += 1 / 90.0) { const Vec Head = DodgeWell(G.Walls, T); G.Update(T, { PlayWell(G.Notes, Left, T), PlayWell(G.Notes, Right, T) }, &Head); }
		};
		Play(0, 20);
		const int Hits = G.Hits, Misses = G.Misses, Score = G.Score;
		Check(Hits > 8 && Misses == 0 && std::abs(G.AverageDelta()) < 0.03 && (int)G.Cuts.size() == Hits, "cuts aren't recorded" + Where);
		Options Later = O;
		Later.Tune.Shift = 0.06;
		G.Retune(MakeLevel(Later), 20.35);
		Check(G.Hits == Hits && G.Score == Score && G.Notes.size() > G.Visible.size() && G.Notes[G.Visible.size()].Time >= 20.35, "retuning loses the score" + Where);
		Play(20, 40);
		Check(G.Misses == 0 && G.Hits > Hits, "missed blocks after retuning" + Where);
		// Dragging a knob changes the blocks many times a second, and nothing may be lost or doubled.
		const int Before = G.Hits, Lost = G.Misses;
		std::vector<double> Slashes;
		for (int Step = 0; Step < 40; Step++)
		{
			Later.Tune.Shift = 0.06 - 0.005 * (Step % 20);
			const double Now = 40 + Step * 0.1;
			G.Retune(MakeLevel(Later), Now + 0.35);
			for (double T = Now; T < Now + 0.1; T += 1 / 90.0) G.Update(T, {});
			for (size_t I = 1; I < G.Visible.size(); I++) Check(G.Visible[I].Time - G.Visible[I - 1].Time > 0.1, "a block appears twice while dragging" + Where);
		}
		Check(G.Hits == Before && G.Misses > Lost, "dragging a knob stops the blocks" + Where);
		const int Missed = G.Misses;
		G.bForgiving = true;
		for (double T = 44; T < 50; T += 1 / 90.0) G.Update(T, {});
		Check(G.Misses == Missed && !G.bFailed, "misses count while tuning" + Where);
	}
}

/** The filter that cuts sweep across a song. */
void Sweeps()
{
	constexpr int Hz = 48000;
	std::mt19937 Random(5);
	std::uniform_real_distribution<float> Noise(-.3f, .3f);
	auto Power = [](const std::vector<float>& V, int From, int To) { double Sum = 0; for (int I = From; I < To; I++) Sum += V[I] * V[I]; return Sum / (To - From); };
	for (const int Way : { 1, -1, 0 })
	{
		Sweep Each;
		std::vector<float> In(Hz * 6), Out;
		for (float& V : In) V = Noise(Random);
		for (int I = 0; I < (int)In.size(); I++)
		{
			if (I == Hz) Each.Go(Hz, 1, float(Way), Way ? 0.f : .6f, .25);
			float V[2] = { In[I], In[I] };
			Each.Next(V);
			Check(V[0] == V[1] && std::isfinite(V[0]), "sweep: broken sound");
			Out.push_back(V[0]);
		}
		Check(std::equal(In.begin(), In.begin() + Hz, Out.begin()), "sweep: changes the song before a cut");
		Check(std::equal(In.begin() + Hz * 11 / 2, In.end(), Out.begin() + Hz * 11 / 2), "sweep: never lets go of the song");
		// A low note comes through at one end of a sweep, and a high one at the other.
		for (const double Pitch : { 450., 3800. })
		{
			if (!Way) break;
			Sweep Tone;
			Tone.Go(Hz, 1, float(Way), 0, .25);
			std::vector<float> Heard;
			for (int I = 0; I < Hz / 4; I++)
			{
				const float X = .3f * float(std::sin(6.283185307 * Pitch * I / Hz));
				float V[2] = { X, X };
				Tone.Next(V);
				Heard.push_back(V[0]);
			}
			const double Early = Power(Heard, 480, 2400), Late = Power(Heard, 5760, 8160);
			Check((Pitch < 1000) == (Way > 0) ? Early > 1.5 * Late : Late > 1.2 * Early, "sweep: goes the wrong way at " + std::to_string(Pitch) + " Hz, " + std::to_string(Early / Late));
		}
		const double Change = 10 * std::log10(Power(Out, Hz, Hz + Hz / 5) / Power(In, Hz, Hz + Hz / 5));
		Check(std::abs(Change) < 5, "sweep: changes how loud it is by " + std::to_string(Change) + " dB");
		if (!Way) Check(Power(Out, Hz * 3 / 2, Hz * 7 / 4) > 0.9 * Power(In, Hz * 3 / 2, Hz * 7 / 4), "sweep: loses the song while it echoes");
	}
	// A cut every tenth of a second must never build up.
	Sweep Busy;
	float Most = 0;
	for (int I = 0; I < Hz * 20; I++)
	{
		if (I % (Hz / 10) == 0) Busy.Go(Hz, 1, I % 3 - 1.f, 1, .2);
		float V[2] = { Noise(Random), Noise(Random) };
		Busy.Next(V);
		Most = std::max({ Most, std::abs(V[0]), std::abs(V[1]) });
	}
	Check(Most < 1, "sweep: builds up to " + std::to_string(Most));
}

void Test()
{
	{
		// A combo changes the world at every 50 in a row, always along with the wave that every tenth hit in a row sends out.
		int Last = 0;
		bool bInStep = true, bUp = true;
		for (int Combo = 0; Combo <= 400; Combo++)
		{
			const int Now = Game::StageOf(Combo);
			bUp &= Now == Last || Now == Last + 1;
			if (Now != Last) bInStep &= Combo % 50 == 0;
			Last = Now;
		}
		Check(Game::StageOf(0) == 0 && Game::StageOf(49) == 0 && Game::StageOf(50) == 1, "a short combo leaves the world alone");
		Check(bUp && Last == 8, "a combo goes on changing the world one stage at a time");
		Check(bInStep, "each stage lands on 50 in a row, and so on a wave of light");
	}
	Sweeps();
	Tunes();
	TestLoudness();
	TestChoruses();
	TestSpectrum();
	Words();
	PublishedLyrics();
	FindingMusic();
	Tapping();
	std::map<std::string, std::string> Rhythms;
	for (const Song& S : Invented)
	{
		const double Duration = 60;
		const std::vector<float> Audio = Render(S, Duration);
		Options O;
		O.Duration = Duration;
		O.Beat = AnalyzeTempo({ Audio.data() }, Audio.size(), Rate);
		const double Beat = 60 / S.Bpm;
		for (int L = 0; L < 3; L++)
		{
			O.Level = Difficulty(L);
			for (int Sabers : { 2, 1 })
			{
				O.Sabers = Sabers;
				for (Hand Solo : { Left, Right }) { O.Solo = Solo; CheckPlayable(S.Name, O); }
			}
			O.Sabers = 2;
			const std::vector<Note> Notes = MakeChart(O);
			int Near = 0, Quiet = 0, Earlier = 0;
			for (const Note& N : Notes)
			{
				const double At = (N.Time - Offset) / Beat, Part = At - std::floor(At + 0.045 / Beat);
				bool bNear = false;
				for (double Step : { 0.0, S.Swing / 2, S.Swing, (1 + S.Swing) / 2 }) bNear |= (L || Step == 0 || Step == S.Swing) && std::abs(Part - Step) * Beat < 0.045;
				Near += bNear;
				Quiet += N.Time > S.Quiet0 * Duration && N.Time < S.Quiet1 * Duration;
				Earlier += N.Time > (2 * S.Quiet0 - S.Quiet1) * Duration && N.Time < S.Quiet0 * Duration;
			}
			Check(Near >= 0.95 * Notes.size(), std::string(S.Name) + ": only " + std::to_string(Near) + " of " + std::to_string(Notes.size()) + " blocks are on the beat grid, level " + std::to_string(L));
			if (S.Quiet0 < 1) Check(Quiet > 0 && Quiet < 0.75 * Earlier, "breakdown: " + std::to_string(Quiet) + " blocks, against " + std::to_string(Earlier) + " before it");
			if (L == 1)
			{
				std::string Text;
				const Doubles Grid = PlayableBeats(O);
				for (size_t I = 4; I + 1 < Grid.size(); I++)
					for (double T : { Grid[I], Grid[I] + (Grid[I + 1] - Grid[I]) * O.Beat.Swing })
						Text += std::any_of(Notes.begin(), Notes.end(), [&](const Note& N) { return std::abs(N.Time - T) < 0.01; }) ? 'x' : '-';
				Rhythms[S.Name] = Text;
				if (S.Bar >= 0)
				{
					const double First = (Grid[4 + FirstBeat(O, Grid)] - Offset) / Beat;
					const int Bar = ((int)std::lround(First) % 4 + 4) % 4;
					Check(Bar == S.Bar, std::string(S.Name) + ": bars start on beat " + std::to_string(Bar + 1));
				}
				printf("%-26s %6.1f BPM  %3d blocks  %s\n", S.Name, O.Beat.Bpm, (int)Notes.size(), Text.substr(16, 64).c_str());
			}
		}
	}
	Check(Rhythms["house 124"] != Rhythms["trap 140, half time"] && Rhythms["rock 118"] != Rhythms["funk 108"], "different songs share a rhythm");

	// Every choice of modifiers does what it says and stays playable.
	const std::vector<float> Funk = Render(Invented[8], 30);
	Tempo Heard = AnalyzeTempo({ Funk.data() }, Funk.size(), Rate), Pulse;
	for (int I = 0; I < 60; I++) Pulse.Beats.push_back(I / 2.0);
	for (int Mask = 0; Mask < 96; Mask++)
		for (int L = 0; L < 3; L++)
			for (int Sabers : { 2, 1 })
				for (const Tempo& Each : { Heard, Pulse })
				{
					Options O;
					O.Duration = 30;
					O.Beat = Each;
					O.Level = Difficulty(L);
					O.Sabers = Sabers;
					Modifiers M{ (Mask & 1) != 0, (Mask & 2) != 0, (Mask & 4) != 0, (Mask & 8) != 0, (Mask & 16) != 0, Mask / 32 };
					// Spread the 32 combinations of the rest across these.
					const int Rest = (Mask * 37 + L * 11 + Sabers * 5) % 32;
					M.bWalls = Rest & 1; M.bBombs = Rest & 2; M.bEnergy = Rest & 4; M.bTrails = Rest & 8; M.bDrop = Rest & 16;
					O.Chosen = M;
					const std::string Name = "modifiers " + std::to_string(Mask);
					if (!Each.Heard.Flux.empty()) CheckPlayable(Name, O);
					const Doubles Grid = PlayableBeats(O);
					int Pairs = 0, Pointed = 0, Fine = 0;
					double Last = -1;
					for (const Note& N : MakeChart(O))
					{
						Pairs += N.Time == Last;
						Last = N.Time;
						Pointed += N.Cut != AnyWay;
						Check(std::abs(N.Speed / (M.Pace == 0 ? 4 : M.Pace == 1 ? 5 : 6.5) - 1) <= (Each.Heard.Flux.empty() ? 1e-9 : SpeedRange + 1e-9), Name + ": wrong speed");
						// Blocks follow sounds a little off the grid, and offbeats may swing.
						bool bEighth = std::abs(N.Time - Grid.back()) < 0.027;
						for (size_t I = 0; I + 1 < Grid.size(); I++)
						{
							const double Gap = Grid[I + 1] - Grid[I], Part = N.Time - Grid[I];
							bEighth |= std::abs(Part) < 0.027 || std::abs(Part - Gap * O.Beat.Swing) < 0.027 || (Part > 0.59 * Gap && Part < 0.72 * Gap);
						}
						Fine += !bEighth;
					}
					Check((Pointed > 0) == M.bArrows, Name + ": wrong arrows");
					Check(M.bDoubles || !Pairs, Name + ": doubles remain");
					Check(M.bQuick || !Fine, Name + ": sixteenths remain");
					if (M.bQuick && L == 2 && !Each.Heard.Flux.empty()) Check(Fine > 0, Name + ": no sixteenths");
				}

	OutOfView();
	Elements();
	Bleeps();

	// Pulse training has beats but no recording to follow.
	Options Training;
	for (int I = 0; I < 120; I++) Training.Beat.Beats.push_back(I / 2.0);
	Check(MakeChart(Training).size() > 80, "Pulse training has no blocks");
	const std::vector<float> Silence(size_t(10 * Rate));
	Options Silent;
	Silent.Duration = 10;
	Silent.Beat = AnalyzeTempo({ Silence.data() }, Silence.size(), Rate);
	MakeChart(Silent);

	// Each saber cuts only its own color, and a flick earns less than a full swing.
	for (int Side = 0; Side < 2; Side++)
	{
		Game G(Training);
		const Note N = *std::find_if(G.Notes.begin(), G.Notes.end(), [&](const Note& Each) { return Each.Side == Side; });
		auto Swing = [&](Hand H, double At)
		{
			const Vec Way = Direction(N.Cut);
			for (double U : { -0.01, 0.01 }) G.Update(N.Time + At + U, { { H, { N.Position.X + Way.X * U * 25, N.Position.Y + Way.Y * U * 25, -0.3 }, { N.Position.X + Way.X * U * 25, N.Position.Y + Way.Y * U * 25, -1.3 } } });
		};
		Swing(Hand(1 - Side), -0.05);
		Check(G.Hits == 0, "the wrong saber cut a block");
		Swing(Hand(Side), 0.05);
		Check(G.Hits == 1, "the right saber missed a block");
		Check(G.AverageCut() < 65, "a flick scored like a full swing");
		Options Simple = Training;
		Simple.Chosen = UsualFor(Simple.Level);
		Simple.Chosen->bSwings = false;
		Game Timed(Simple);
		for (double U : { -0.01, 0.01 })
		{
			const Vec Way = Direction(N.Cut);
			Timed.Update(N.Time + U, { { N.Side, { N.Position.X + Way.X * U * 25, N.Position.Y + Way.Y * U * 25, -0.3 }, { N.Position.X + Way.X * U * 25, N.Position.Y + Way.Y * U * 25, -1.3 } } });
		}
		Check(Timed.AverageCut() == 100, "timing alone should have earned full points");
	}
	// Against the arrow, a strict level lets the saber pass and Easy gives half.
	for (Difficulty Level : { Difficulty::Easy, Difficulty::Normal, Difficulty::Hard })
	{
		Options O = Training;
		O.Level = Level;
		for (double Turned : { 0.0, 60.0, 75.0, 90.0, 180.0 })
		{
			Game G(O);
			const Note N = *std::find_if(G.Notes.begin(), G.Notes.end(), [](const Note& Each) { return Each.Cut != AnyWay; });
			const double A = Turned / 57.29578;
			const Vec D = Direction(N.Cut), Way{ D.X * std::cos(A) - D.Y * std::sin(A), D.X * std::sin(A) + D.Y * std::cos(A) };
			std::string Said;
			for (double T = -0.06; T < 0.3; T += 0.01)
			{
				const double U = std::clamp(T * 15, -0.6, 0.6);
				for (const Event& E : G.Update(N.Time + T, { { N.Side, { N.Position.X + Way.X * U, N.Position.Y + Way.Y * U, -0.3 }, { N.Position.X + Way.X * U, N.Position.Y + Way.Y * U, -1.3 } } }))
					if (E.Note.Id == N.Id) Said = E.Rating;
			}
			const bool bWrong = Turned > 70;
			const int Expected = !bWrong || Level == Difficulty::Easy;
			Check(G.Hits == Expected && (Said == "wrong way") == bWrong, "a cut " + std::to_string((int)Turned) + " degrees off, level " + std::to_string((int)Level) + ": " + std::to_string(G.Hits) + " hit, " + Said);
		}
	}
	// A hand that winds up through a block still has time for the real cut. A wrong swing alone cuts nothing,
	// and neither does a late cut without a wind-up or with one after the beat.
	for (double Pace : { 4.0, 6.5 })
		for (int Kind = 0; Kind < 4; Kind++)
		{
			Options O = Training;
			O.Level = Difficulty::Normal;
			Game G(O);
			const auto It = std::find_if(G.Notes.begin(), G.Notes.end(), [](const Note& Each) { return Each.Cut != AnyWay; });
			It->Speed = Pace;
			It->Hold = 0;
			const Note N = *It;
			const Vec D = Direction(N.Cut);
			// Up through the block against its arrow, then back along it.
			const double Wind = Kind == 2 ? -9 : Kind == 3 ? 0.05 : -0.08, Real = Kind == 1 ? 9 : 0.20;
			std::string Said;
			int Hit = 0;
			for (double T = -0.3; T < 0.4; T += 1 / 72.0)
			{
				const double U = T < (Wind + std::min(Real, 0.3)) / 2 ? 0.6 - 1.2 * std::clamp((T - Wind) * 12 + 0.5, 0.0, 1.0) : -0.6 + 1.2 * std::clamp((T - Real) * 12 + 0.5, 0.0, 1.0);
				const double V = Kind == 2 && T < 0.1 ? -0.6 : U;
				for (const Event& E : G.Update(N.Time + T, { { N.Side, { N.Position.X + D.X * V, N.Position.Y + D.Y * V, -0.3 }, { N.Position.X + D.X * V, N.Position.Y + D.Y * V, -1.3 } } }))
					if (E.Kind == Event::Block && E.Note.Id == N.Id) { Said = E.Rating; Hit = E.bHit; }
			}
			Check(Hit == (Kind == 0) && (Kind || Said == "good"), "a wind-up, kind " + std::to_string(Kind) + " at " + std::to_string(Pace) + " m/s: " + std::to_string(Hit) + " hit, " + Said);
		}
	// A player who swings against every arrow misses two blocks with each hand, and is then in step
	// at half points. A saber that rests in the way or drifts through a block cuts nothing.
	for (int Kind = 0; Kind < 3; Kind++)
	{
		Options O = Training;
		O.Level = Difficulty::Normal;
		O.Chosen = UsualFor(O.Level);
		O.Chosen->bEnergy = false;
		Game G(O);
		std::vector<Note> Turned = G.Notes;
		for (Note& N : Turned) { N.Hold = 0; if (N.Cut != AnyWay) N.Cut = (N.Cut + 4) % 8; if (N.Flow != AnyWay) N.Flow = (N.Flow + 4) % 8; }
		int Run[2] = {}, Longest = 0, Half = 0, Arrows = 0;
		for (double T = 0; T < 50; T += 1 / 72.0)
		{
			std::vector<Blade> Held;
			for (int H = 0; H < 2; H++)
			{
				if (Kind == 0) { Held.push_back(PlayWell(Turned, Hand(H), T)); continue; }
				const double X = H ? 0.25 : -0.25, Y = -0.4 + (Kind == 2 ? 0.15 * std::sin(T * 4) : 0);
				Held.push_back({ Hand(H), { X, Y, -0.2 }, { X, Y, -1.22 } });
			}
			for (const Event& E : G.Update(T, Held))
				if (E.Kind == Event::Block && E.Note.Cut != AnyWay)
				{
					Arrows++;
					Half += E.bHit && std::string(E.Rating) == "wrong way";
					Run[E.Note.Side] = E.bHit ? 0 : Run[E.Note.Side] + 1;
					Longest = std::max(Longest, Run[E.Note.Side]);
				}
		}
		if (Kind == 0) Check(Longest <= 2 && Half > Arrows * 0.5, "swinging out of step: " + std::to_string(Longest) + " misses in a row, " + std::to_string(Half) + " of " + std::to_string(Arrows) + " caught up");
		else if (Kind == 1) Check(G.Hits == 0, "a resting saber cut " + std::to_string(G.Hits) + " blocks");
		else Check(Half == 0, "a drifting saber was put in step " + std::to_string(Half) + " times");
	}
	printf("%s\n", Failures ? "FAILED" : "All rhythm checks passed.");
}

// ---- Real songs

struct Point { double Time, Sound, Kick, Snare; char Mark; bool bByEar; std::string Place; };
struct Studied { std::string Name; Tempo Beat; std::vector<Note> Notes; std::vector<Point> Points; double Length = 0; };

void Report(Difficulty Level, int Count, char** Files)
{
	const int Parts = Level == Difficulty::Easy ? 2 : 4;
	const size_t Row = 8 * Parts;
	std::vector<Studied> Songs;
	for (int F = 0; F < Count; F++)
	{
		std::ifstream In(Files[F], std::ios::binary | std::ios::ate);
		std::vector<float> All(size_t(In.tellg()) / 4);
		In.seekg(0);
		In.read((char*)All.data(), All.size() * 4);
		std::vector<float> L(All.size() / 2), R(L.size());
		for (size_t I = 0; I < L.size(); I++) { L[I] = All[2 * I]; R[I] = All[2 * I + 1]; }
		Options O;
		O.Level = Level;
		O.Duration = L.size() / Rate;
		O.Beat = AnalyzeTempo({ L.data(), R.data() }, L.size(), Rate);
		Studied S;
		S.Name = Files[F];
		S.Name = S.Name.substr(S.Name.find_last_of("/\\") + 1);
		S.Name = S.Name.substr(0, std::min<size_t>(26, S.Name.rfind('.')));
		S.Beat = O.Beat;
		S.Notes = MakeChart(O);
		S.Length = O.Duration;
		for (Difficulty D : { Difficulty::Easy, Difficulty::Normal, Difficulty::Hard })
			for (int Sabers : { 2, 1 }) { Options P = O; P.Level = D; P.Sabers = Sabers; CheckPlayable(S.Name, P); }
		// These steps match the blocks only where no beats were skipped or added.
		const Doubles& B = S.Beat.Beats;
		auto Strength = [](const std::vector<float>& V, double T)
		{
			double Best = 0;
			for (long long I = std::llround((T - 0.025) * SoundRate); I <= (T + 0.025) * SoundRate; I++) if (I >= 0 && I < (long long)V.size()) Best = std::max(Best, (double)V[I]);
			return Best;
		};
		for (int T = 0; T <= ((int)B.size() - 5) * Parts; T++)
		{
			const double From = B[4 + T / Parts], Part = double(T % Parts) / Parts, W = S.Beat.Swing;
			const double Time = Part ? From + (B[5 + T / Parts] - From) * (Part < 0.5 ? 2 * Part * W : W + (2 * Part - 1) * (1 - W)) : From;
			if (Time > O.Duration - 0.25) break;
			Point P{ Time, Strength(S.Beat.Heard.Flux, Time), Strength(S.Beat.Heard.Kick, Time), Strength(S.Beat.Heard.Snare, Time), '-', false, "" };
			for (const Note& N : S.Notes)
				if (std::abs(N.Time - Time) < 0.02)
				{
					P.Mark = P.Mark != '-' ? 'B' : N.Side == Left ? 'L' : 'R';
					P.Place += std::to_string(N.Position.X) + "," + std::to_string(N.Position.Y) + " ";
				}
			S.Points.push_back(P);
		}
		for (size_t I = 0; I < S.Points.size(); I += Row)
		{
			std::vector<Point*> Part;
			int Blocks = 0;
			for (size_t J = I; J < std::min(I + Row, S.Points.size()); J++) { Part.push_back(&S.Points[J]); Blocks += S.Points[J].Mark != '-'; }
			std::stable_sort(Part.begin(), Part.end(), [](Point* A, Point* C) { return A->Sound > C->Sound; });
			for (int J = 0; J < Blocks; J++) Part[J]->bByEar = true;
		}
		Songs.push_back(S);
	}

	printf("1. Are the patterns alike?\n");
	for (const Studied& S : Songs)
	{
		std::set<std::string> Rows;
		std::string Text;
		for (const Point& P : S.Points) Text += P.Mark;
		for (size_t I = 0; I + Row <= Text.size(); I += Row) Rows.insert(Text.substr(I, Row));
		printf("  %-27s %6.1f BPM  %4d blocks  %2d different two-bar patterns in %d\n", S.Name.c_str(), S.Beat.Bpm, (int)S.Notes.size(), (int)Rows.size(), int(Text.size() / Row));
	}
	auto Alike = [&](const char* Label, auto Same)
	{
		Doubles All;
		for (size_t A = 0; A < Songs.size(); A++)
			for (size_t B = A + 1; B < Songs.size(); B++)
			{
				const size_t N = std::min(Songs[A].Points.size(), Songs[B].Points.size());
				double Sum = 0;
				for (size_t I = 0; I < N; I++) Sum += Same(Songs[A].Points[I], Songs[B].Points[I]);
				All.push_back(100 * Sum / N);
			}
		if (All.size()) printf("  %-50s average %3.0f%%, range %.0f%% to %.0f%%\n", Label, Mean(All), *std::min_element(All.begin(), All.end()), *std::max_element(All.begin(), All.end()));
	};
	Alike("Same block, saber and rest at the same step", [](const Point& A, const Point& B) { return A.Mark == B.Mark; });
	Alike("Same rhythm, whichever saber", [](const Point& A, const Point& B) { return (A.Mark == '-') == (B.Mark == '-'); });
	Alike("Same positions too", [](const Point& A, const Point& B) { return A.Place == B.Place; });

	printf("\n2. Do the blocks follow what the song plays?\n  %-27s %9s %7s %9s %8s %15s\n", "song", "on strong", "chance", "possible", "no block", "follows energy");
	std::vector<Doubles> Totals;
	for (const Studied& S : Songs)
	{
		Doubles Sorted, Blocks, Energy;
		int Total = 0;
		for (const Point& P : S.Points) { Sorted.push_back(P.Sound); Total += P.Mark != '-'; }
		std::sort(Sorted.begin(), Sorted.end());
		const double Strong = Sorted[Sorted.size() - Total];
		int On = 0, ByEar = 0, EarCount = 0, Loud = 0, Missed = 0;
		for (const Point& P : S.Points)
		{
			const bool bStrong = P.Sound >= Strong, bBlock = P.Mark != '-';
			On += bBlock && bStrong; ByEar += P.bByEar && bStrong; EarCount += P.bByEar; Loud += bStrong; Missed += bStrong && !bBlock;
		}
		for (size_t I = 0; I + Row <= S.Points.size(); I += Row)
		{
			double B = 0, E = 0;
			for (size_t J = I; J < I + Row; J++) { B += S.Points[J].Mark != '-'; E += S.Points[J].Sound; }
			Blocks.push_back(B); Energy.push_back(E);
		}
		Totals.push_back({ 100.0 * On / Total, 100.0 * Total / S.Points.size(), 100.0 * ByEar / EarCount, 100.0 * Missed / Loud, Correlation(Blocks, Energy) });
		const Doubles& T = Totals.back();
		printf("  %-27s %8.0f%% %6.0f%% %8.0f%% %7.0f%% %15.2f\n", S.Name.c_str(), T[0], T[1], T[2], T[3], T[4]);
	}
	double Sum[5] = {};
	for (const Doubles& T : Totals) for (int I = 0; I < 5; I++) Sum[I] += T[I] / Totals.size();
	printf("  %-27s %8.0f%% %6.0f%% %8.0f%% %7.0f%% %15.2f\n", "average", Sum[0], Sum[1], Sum[2], Sum[3], Sum[4]);

	printf("\nWhat else is in each song?\n");
	for (const Studied& S : Songs)
	{
		Options O;
		O.Level = Level;
		O.Beat = S.Beat;
		O.Duration = S.Length;
		O.Chosen = UsualFor(Level);
		O.Chosen->bWalls = O.Chosen->bBombs = true;
		const Chart Made = MakeLevel(O);
		int Trails = 0, Ducks = 0;
		for (const Note& N : Made.Notes) Trails += N.Hold > 0;
		for (const Wall& W : Made.Walls) Ducks += !W.Side;
		printf("  %-27s %3d walls (%d ducks)  %3d bombs  %3d trails  drops at", S.Name.c_str(), (int)Made.Walls.size(), Ducks, (int)Made.Bombs.size(), Trails);
		for (const Drop& D : Made.Drops) printf(" %d:%02d", int(D.Time) / 60, int(D.Time) % 60);
		printf("\n");
		O.Chosen->bEnergy = true;
		CheckPlayable(S.Name + ", everything on", O);
	}

	printf("\n3. How do the cuts go?\n  %-27s", "song");
	for (const char* Way : { "right", "up-rt", "up", "up-lf", "left", "dn-lf", "down", "dn-rt" }) printf(" %6s", Way);
	printf("\n");
	for (const Studied& S : Songs)
	{
		int Ways[8] = {};
		for (const Note& N : S.Notes) if (N.Cut >= 0) Ways[N.Cut]++;
		printf("  %-27s", S.Name.c_str());
		for (int W : Ways) printf(" %5.0f%%", 100.0 * W / S.Notes.size());
		printf("\n");
	}

	printf("\n4. Are they playable?\n  %-27s %10s %12s %12s %10s %5s %6s %12s\n", "song", "per second", "busiest 4 s", "closest", "one saber", "left", "pairs", "longest rest");
	for (const Studied& S : Songs)
	{
		std::set<double> Times;
		double Last[2] = { -99, -99 }, Same = 99, Closest = 99, Rest = 0;
		int LeftCount = 0, Busiest = 0;
		for (const Note& N : S.Notes)
		{
			Times.insert(N.Time);
			Same = std::min(Same, N.Time - Last[N.Side]);
			Last[N.Side] = N.Time;
			LeftCount += N.Side == Left;
			int In = 0;
			for (const Note& M : S.Notes) In += M.Time >= N.Time && M.Time < N.Time + 4;
			Busiest = std::max(Busiest, In);
		}
		for (auto It = std::next(Times.begin()); It != Times.end(); ++It) { const double G = *It - *std::prev(It); Closest = std::min(Closest, G); Rest = std::max(Rest, G); }
		printf("  %-27s %10.2f %12.2f %12.2f %10.2f %4.0f%% %5.0f%% %11.1fs\n", S.Name.c_str(), S.Notes.size() / (*Times.rbegin() - *Times.begin()), Busiest / 4.0, Closest, Same,
			100.0 * LeftCount / S.Notes.size(), 100.0 * (S.Notes.size() - Times.size()) / Times.size(), Rest);
	}
}

int main(int Count, char** Args)
{
	if (Count > 3 && !strcmp(Args[1], "report")) Report(Difficulty(atoi(Args[2])), Count - 3, Args + 3);
	else Test();
	return Failures ? 1 : 0;
}
