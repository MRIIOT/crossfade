#include "JiggaStage.h"
#include "JiggaPattern.h"

#include <algorithm>
#include <cmath>

namespace jigga
{
namespace
{
// Beats between walls, how long they last, and beats between bombs.
struct Pace { double Walls, Long, Bombs; };
Pace PaceFor(Difficulty Level)
{
	return Level == Difficulty::Easy ? Pace{ 20, 1.5, 12 } : Level == Difficulty::Normal ? Pace{ 14, 2, 7 } : Pace{ 10, 2, 4 };
}
}

double Distance(const Blade& B, const Vec& P)
{
	const Vec D{ B.Tip.X - B.Base.X, B.Tip.Y - B.Base.Y, B.Tip.Z - B.Base.Z }, E{ P.X - B.Base.X, P.Y - B.Base.Y, P.Z - B.Base.Z };
	const double U = std::clamp((D.X * E.X + D.Y * E.Y + D.Z * E.Z) / std::max(1e-9, D.X * D.X + D.Y * D.Y + D.Z * D.Z), 0.0, 1.0);
	return std::sqrt(std::pow(E.X - D.X * U, 2) + std::pow(E.Y - D.Y * U, 2) + std::pow(E.Z - D.Z * U, 2));
}

void AddStage(const Options& Setup, const std::vector<double>& Grid, Chart& Out)
{
	const Modifiers Mods = Setup.Mods();
	const Pace P = PaceFor(Setup.Level);
	const std::vector<Bar> Bars = SongBars(Setup, Grid);
	if (Bars.size() < 4) return;
	const double Beat = (Bars.back().End - Bars[0].Time) / (4 * Bars.size());
	std::vector<Note>& Notes = Out.Notes;

	if (Mods.bWalls)
	{
		// Changes in the music come first, then whatever keeps an even spacing.
		std::vector<size_t> Order;
		std::vector<double> Appeal(Bars.size());
		for (size_t I = 2; I + 1 < Bars.size(); I++)
		{
			if (Bars[I].Energy < 0.06) continue;
			Appeal[I] = std::abs(Bars[I].Energy - Bars[I - 1].Energy) + (I % 4 == 0 ? 0.15 : 0);
			Order.push_back(I);
		}
		std::stable_sort(Order.begin(), Order.end(), [&](size_t A, size_t B) { return Appeal[A] > Appeal[B]; });
		std::vector<size_t> Picked;
		for (size_t I : Order)
		{
			const double From = Bars[I].Time, To = From + P.Long * Beat;
			bool bFree = To < Setup.Duration - 1;
			for (size_t J : Picked) bFree &= std::abs(Bars[J].Time - From) >= P.Walls * Beat - 0.1;
			// A trail needs a steady hand, and an echo has to match its call.
			for (const Note& N : Notes)
				if (N.Time + N.Hold > From - 0.8 && N.Time < To + 0.5) bFree &= !N.Hold && !N.bCall && !N.bEcho && !N.Bleep;
			if (bFree) Picked.push_back(I);
		}
		std::sort(Picked.begin(), Picked.end());
		double Ducked = -1e9;
		int Side = 0;
		for (size_t I : Picked)
		{
			const double At = Bars[I].Time;
			// Duck as the music jumps, and otherwise lean from side to side.
			if (Bars[I].Energy > 1.12 * Bars[I - 1].Energy && At - Ducked > 30 * Beat)
			{
				Out.Walls.push_back({ At - 0.08, At + std::clamp(Beat, 0.35, 0.6), 0 });
				Ducked = At;
			}
			else
			{
				// Block the side that the player has already left.
				const double Middle = Out.Middle.At(At);
				Out.Walls.push_back({ At - 0.08, At + std::clamp(P.Long * Beat, 0.5, 1.3), Middle > 0.1 ? -1 : Middle < -0.1 ? 1 : Side++ % 2 ? 1 : -1 });
			}
		}
		// Lead the blocks over to the open side in good time, and back again.
		auto Near = [](const Wall& W, double Time)
		{
			const double U = std::clamp(1 + std::min(Time - W.From + 0.3, W.To + 0.05 - Time) / 0.7, 0.0, 1.0);
			return U * U * (3 - 2 * U);
		};
		const Way Before = Out.Middle;
		for (const Wall& W : Out.Walls)
			for (Note& N : Notes)
			{
				const double U = Near(W, N.Time);
				if (U <= 0 || N.Hold || N.bCall || N.bEcho || N.Bleep) continue;
				if (W.Side) N.Position.X = N.Position.X * (1 - U) + U * (-W.Side * 0.5 + (N.Position.X - Before.At(N.Time)) * 0.6);
				else N.Position.Y += U * (-0.50 + (N.Position.Y + 0.4) * 0.2 - N.Position.Y);
			}
		if (Before.Points.size())
		{
			Out.Middle.Points.clear();
			for (double T = 0; T < Setup.Duration; T += 0.1)
			{
				double X = Before.At(T);
				for (const Wall& W : Out.Walls) if (W.Side) X += Near(W, T) * (-W.Side * 0.5 - X);
				Out.Middle.Points.push_back({ T, X });
			}
		}
	}

	// Never ask for both arms at full stretch: bring neighbours closer together.
	auto Walled = [&](const Note& N) { for (const Wall& W : Out.Walls) if (N.Time > W.From - 0.4 && N.Time < W.To + 0.1) return true; return false; };
	for (size_t I = 1; I < Notes.size() && Setup.Sabers == 2; I++)
		for (size_t J = I; J-- > 0 && Notes[I].Time - Notes[J].Time < 0.4;)
		{
			const double Apart = Notes[I].Position.X - Notes[J].Position.X, Over = std::abs(Apart) - 0.9;
			if (Notes[I].Side == Notes[J].Side || Over <= 0) continue;
			const double Move = Apart > 0 ? Over : -Over;
			if (Walled(Notes[I]) && !Walled(Notes[J])) Notes[J].Position.X += Move;
			else Notes[I].Position.X -= Move;
		}
	for (size_t I = 0; I < Notes.size(); I++)
		for (size_t J = I + 1; J < Notes.size() && Notes[I].Hold > 0; J++)
			if (Notes[J].Side == Notes[I].Side) { Notes[I].End.X = Notes[J].Position.X; Notes[I].End.Y = Notes[J].Position.Y; break; }

	if (!Mods.bBombs) return;
	const double Speed = Notes.empty() ? 4 : Notes[0].Speed;
	double Last = -1e9;
	for (size_t I = 5; I + 1 < Grid.size(); I++)
		for (const double At : { Grid[I], Grid[I] + (Grid[I + 1] - Grid[I]) * Setup.Beat.Swing })
		{
			if (At - Last < P.Bombs * Beat - 0.05 || At > Setup.Duration - 1) continue;
			bool bFree = true;
			for (const Wall& W : Out.Walls) bFree &= At < W.From - 0.5 || At > W.To + 0.3;
			for (const Note& N : Notes) if (std::abs(N.Time - At) < 1) bFree &= !N.bCall && !N.bEcho && !N.Bleep && std::abs(N.Time - At) > 0.09;
			if (!bFree) continue;
			// Where would a good player's sabers be? Take the nearest spot they leave clear.
			std::vector<Blade> Path;
			for (int T = -8; T <= 8; T++)
				for (Hand H : { Left, Right })
					if (Setup.Sabers == 2 || H == Setup.Solo) Path.push_back(PlayWell(Notes, H, At + T * 0.03));
			double Best = 1e9;
			Vec Spot;
			for (const double X : { -0.7, 0.7, -0.32, 0.32 })
				for (const double Y : { -0.56, -0.24 })
				{
					double Near = 1e9;
					for (size_t K = 0; K < Path.size(); K++)
					{
						const int T = int(K / (Path.size() / 17)) - 8;
						Near = std::min(Near, Distance(Path[K], { X, Y, HitZ + Speed * T * 0.03 }));
					}
					if (Near > 0.27 && Near < Best) { Best = Near; Spot = { X, Y, HitZ - Speed * Lead }; }
				}
			if (Best > 1e8) continue;
			Out.Bombs.push_back({ (int)Out.Bombs.size(), At, Spot, Speed });
			Last = At;
		}
}

std::vector<int16_t> Stretch(const std::vector<int16_t>& In, double Factor)
{
	// Overlap 40 ms pieces, each moved up to 10 ms to line up with the last.
	constexpr long long Size = 1920, Half = Size / 2, Search = 480;
	const long long Count = (long long)In.size() / 2, Total = (long long)(Count * Factor);
	std::vector<int16_t> Out(size_t(Total) * 2);
	std::vector<float> Mono(size_t(Count + 1));
	for (long long I = 0; I < Count; I++) Mono[(size_t)I] = (In[(size_t)I * 2] + In[(size_t)I * 2 + 1]) / 65536.f;
	auto At = [&](long long I) { return I >= 0 && I < Count ? Mono[(size_t)I] : 0.f; };
	std::vector<float> Shape(Half);
	for (long long I = 0; I < Half; I++) Shape[(size_t)I] = float(0.5 - 0.5 * std::cos(3.14159265358979 * (I + 0.5) / Half));
	long long From = 0;
	for (long long Piece = 0; Piece * Half < Total; Piece++)
	{
		const long long Wanted = (long long)(Piece * Half / Factor);
		long long Next = Wanted;
		if (Piece)
		{
			auto Match = [&](long long Shift, int Skip)
			{
				double Ab = 0, Bb = 1e-6;
				for (long long I = 0; I < Half; I += Skip) { const double A = At(From + Half + I), B = At(Wanted + Shift + I); Ab += A * B; Bb += B * B; }
				return Ab / std::sqrt(Bb);
			};
			double Best = -1e300;
			long long Shift = 0;
			for (long long S = -Search; S <= Search; S += 8) if (const double V = Match(S, 8); V > Best) { Best = V; Shift = S; }
			const long long Around = Shift;
			Best = -1e300;
			for (long long S = Around - 7; S <= Around + 7; S++) if (const double V = Match(S, 3); V > Best) { Best = V; Shift = S; }
			Next = Wanted + Shift;
		}
		for (long long I = 0; I < Half && Piece * Half + I < Total; I++)
			for (int C = 0; C < 2; C++)
			{
				auto Sample = [&](long long J) { return J >= 0 && J < Count ? (float)In[size_t(J * 2 + C)] : 0.f; };
				const float W = Shape[(size_t)I], Old = Piece ? Sample(From + Half + I) : Sample(Next + I);
				Out[size_t((Piece * Half + I) * 2 + C)] = (int16_t)std::clamp(Old * (1 - W) + Sample(Next + I) * W, -32768.f, 32767.f);
			}
		From = Next;
	}
	return Out;
}
}
