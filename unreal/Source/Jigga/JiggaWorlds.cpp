// Neon City and Aurora: what stands around the player and beside the way.
#include "JiggaMeshes.h"

namespace
{
	// What a triangle is made of, kept in its vertex alpha. The scene shaders in make_content.py read it.
	enum EStuff : uint8 { Light = 0, Sign = 1, Shop = 2, Paving = 3, Offices = 4, Homes = 5, Concrete = 6, Workshops = 7, Plain = 10, Metal = 20,
		Snow = 3, Needles = 4, Rock = 5, Wood = 6, Ice = 10 };
	const FVector2D None(0, 0);
	constexpr double Ground = -1.6, Lot = 3.75, Storey = 2.5;

	struct FBuilder
	{
		FJiggaMesh& Mesh;
		FRandomStream Random;
		FLinearColor Warm, Haze;
		float Far = 0;

		FBuilder(FJiggaMesh& InMesh, int32 Seed, uint32 InWarm, uint32 InHaze) : Mesh(InMesh), Random(Seed), Warm(Hex(InWarm)), Haze(Hex(InHaze)) {}
		double Rand() { return Random.FRand(); }
		double Rand(double From, double To) { return From + (To - From) * Random.FRand(); }

		void Corner(const FVector& P, const FVector& N, const FVector2D& UV, const FLinearColor& Tint, uint8 Stuff, float Shine)
		{
			// The horizon lights everything from behind, and the sky fills in from above.
			const FVector Sun = FVector(1, 0, .16).GetSafeNormal();
			FLinearColor C = Tint;
			if (Stuff != Light && Stuff != Sign && Stuff != Shop)
			{
				C = Tint * float(.45 + .75 * (.5 + .5 * N.Z)) + Warm * float(Shine * .5 * FMath::Max(0., FVector::DotProduct(N, Sun)));
				C = FMath::Lerp(C, Haze, Far);
			}
			FColor Out = C.GetClamped().ToFColor(true);
			Out.A = uint8(FMath::RoundToInt(Stuff * 255 / 20.));
			Mesh.Triangles.Add(Mesh.Points.Num());
			Mesh.Points.Add(P);
			Mesh.Normals.Add(N);
			Mesh.UVs.Add(UV);
			Mesh.Colors.Add(Out);
		}
		/** A flat triangle that faces away from a point inside. */
		void Face(const FVector& A, const FVector& B, const FVector& C, const FVector& Inside, const FLinearColor& Tint, uint8 Stuff, float Shine = .5f, const FVector2D& Ua = None, const FVector2D& Ub = None, const FVector2D& Uc = None)
		{
			FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
			if (FVector::DotProduct(N, A - Inside) < 0) N = -N;
			Corner(A, N, Ua, Tint, Stuff, Shine);
			Corner(B, N, Ub, Tint, Stuff, Shine);
			Corner(C, N, Uc, Tint, Stuff, Shine);
		}
		/** A flat panel from its lower left corner around to its upper left, with the picture between two corners on it. */
		void Panel(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Inside, const FLinearColor& Tint, uint8 Stuff, const FVector2D& From = None, const FVector2D& To = None, float Shine = .5f)
		{
			Face(A, B, C, Inside, Tint, Stuff, Shine, From, FVector2D(To.X, From.Y), To);
			Face(A, C, D, Inside, Tint, Stuff, Shine, From, To, FVector2D(From.X, To.Y));
		}
		/** A box. Its back is left out unless asked for. */
		void Box(double X0, double X1, double Y0, double Y1, double Z0, double Z1, const FLinearColor& Tint, uint8 Stuff = Plain, bool bBack = false)
		{
			auto At = [&](int32 X, int32 Y, int32 Z) { return ToWorld(X ? X1 : X0, Y ? Y1 : Y0, Z ? Z1 : Z0); };
			const FVector In = ToWorld((X0 + X1) / 2, (Y0 + Y1) / 2, (Z0 + Z1) / 2);
			Panel(At(0, 0, 1), At(1, 0, 1), At(1, 1, 1), At(0, 1, 1), In, Tint, Stuff);
			Panel(At(0, 0, 0), At(0, 0, 1), At(0, 1, 1), At(0, 1, 0), In, Tint, Stuff);
			Panel(At(1, 0, 0), At(1, 0, 1), At(1, 1, 1), At(1, 1, 0), In, Tint, Stuff);
			Panel(At(0, 1, 1), At(1, 1, 1), At(1, 1, 0), At(0, 1, 0), In, Tint, Stuff);
			if (Y0 > .2) Panel(At(0, 0, 1), At(1, 0, 1), At(1, 0, 0), At(0, 0, 0), In, Tint, Stuff);
			if (bBack) Panel(At(0, 0, 0), At(1, 0, 0), At(1, 1, 0), At(0, 1, 0), In, Tint, Stuff);
		}
		void Lamp(const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Color) { Panel(A, B, C, D, A + FVector(1, 0, 0), Hex(Color), Light); }
		/** A round or many-sided rod between two points. */
		void Rod(const FVector& From, const FVector& To, double Thick, double Thin, int32 Sides, const FLinearColor& Tint, uint8 Stuff, bool bRound = true, float Shine = .5f)
		{
			const FVector Along = (To - From).GetSafeNormal();
			FVector U, V;
			Along.FindBestAxisVectors(U, V);
			const FVector Inside = (From + To) / 2;
			for (int32 I = 0; I < Sides; I++)
			{
				auto Way = [&](double J) { const double A = UE_DOUBLE_TWO_PI * J / Sides; return U * FMath::Cos(A) + V * FMath::Sin(A); };
				const FVector P = Way(I), Q = Way(I + 1), Mid = Way(I + .5);
				const FVector A = From + P * Thick * 100, B = From + Q * Thick * 100, C = To + Q * Thin * 100, D = To + P * Thin * 100;
				if (bRound)
				{
					Corner(A, P, None, Tint, Stuff, Shine); Corner(B, Q, None, Tint, Stuff, Shine); Corner(C, Q, None, Tint, Stuff, Shine);
					if (Thin > .001) { Corner(A, P, None, Tint, Stuff, Shine); Corner(C, Q, None, Tint, Stuff, Shine); Corner(D, P, None, Tint, Stuff, Shine); }
				}
				else
				{
					Face(A, B, C, Inside, Tint, Stuff, Shine);
					if (Thin > .001) Face(A, C, D, Inside, Tint, Stuff, Shine);
				}
			}
		}

		void Stars(int32 Count)
		{
			for (int32 I = 0; I < Count; I++)
			{
				const double A = Rand(-UE_DOUBLE_PI, UE_DOUBLE_PI), H = Rand(.12, 1.4), Level = .25 + .75 * FMath::Pow(Rand(), 4.);
				const FVector At = ToWorld(86 * FMath::Sin(A) * FMath::Cos(H), 86 * FMath::Sin(H), -86 * FMath::Cos(A) * FMath::Cos(H));
				const FVector Right = FVector::CrossProduct(FVector::UpVector, At).GetSafeNormal() * 8, Up = FVector::CrossProduct(At, Right).GetSafeNormal() * 8;
				Panel(At - Right, At - Up, At + Right, At + Up, At * 2, FLinearColor(Level * .8, Level * .9, Level), Light);
			}
		}

		// --- Neon City ---

		/** The walls of a building above some height: the side along the street and the one toward the player. */
		void Walls(double S, double Front, double Deep, double Near, double Long, double Low, double High, uint8 Style, const FLinearColor& Tint)
		{
			const double Rooms = FMath::Max(1, FMath::RoundToInt(Long / 1.875)), Side = FMath::Max(1, FMath::RoundToInt(Deep / 1.875)), Floors = FMath::RoundToInt((High - Low) / Storey);
			const double X0 = S * Front, X1 = S * (Front + Deep), Z0 = Near, Z1 = Near - Long;
			const FVector In = ToWorld((X0 + X1) / 2, (Low + High) / 2, (Z0 + Z1) / 2);
			// Rooms start at a different number in each building, so that their lights differ.
			const FVector2D Start(2 * Random.RandRange(0, 1), 0);
			Panel(ToWorld(X0, Low, Z0), ToWorld(X0, Low, Z1), ToWorld(X0, High, Z1), ToWorld(X0, High, Z0), In, Tint, Style, Start, Start + FVector2D(Rooms, Floors));
			const double L = FMath::Min(X0, X1), R = FMath::Max(X0, X1);
			Panel(ToWorld(L, Low, Z0), ToWorld(R, Low, Z0), ToWorld(R, High, Z0), ToWorld(L, High, Z0), In, Tint, Style, Start, Start + FVector2D(Side, Floors));
			if (High < 9) Panel(ToWorld(L, High, Z0), ToWorld(R, High, Z0), ToWorld(R, High, Z1), ToWorld(L, High, Z1), In, Tint * .4f, Plain);
		}
		/** A picture from Signs.png with a frame, which faces the player. */
		void Board(double X, double Y, double Z, double Wide, double Tall, int32 Which)
		{
			const FVector2D From = Which < 4 ? FVector2D(Which * .25, .5) : FVector2D((Which - 4) % 2 * .5, .75 + (Which - 4) / 2 * .25), To = From + (Which < 4 ? FVector2D(.25, -.5) : FVector2D(.5, -.25));
			Box(X - Wide / 2 - .04, X + Wide / 2 + .04, Y - .04, Y + Tall + .04, Z - .16, Z - .01, Hex(0x2a2e52), Plain);
			Panel(ToWorld(X - Wide / 2, Y, Z), ToWorld(X + Wide / 2, Y, Z), ToWorld(X + Wide / 2, Y + Tall, Z), ToWorld(X - Wide / 2, Y + Tall, Z), ToWorld(X, Y, Z - 1), FLinearColor::White, Sign, From, To);
		}
		/** What stands on a roof. */
		void Roof(double S, double Front, double Deep, double Near, double Long, double Y)
		{
			const FLinearColor Dark = Hex(0x343a62);
			const double X = S * (Front + Deep * .5), Z = Near - Long * .5;
			// A low wall around the edge.
			const double E0 = S * (Front - .12), E1 = S * (Front + .12), F1 = S * (Front + Deep);
			Box(FMath::Min(E0, E1), FMath::Max(E0, E1), Y - .16, Y + .34, Near - Long, Near + .1, Dark * 1.3f);
			Box(FMath::Min(E0, F1), FMath::Max(E0, F1), Y - .16, Y + .34, Near - .12, Near + .12, Dark * 1.3f);
			const int32 Kind = Random.RandRange(0, 3);
			if (Kind == 0)
			{
				// A water tank on legs.
				for (int32 I = 0; I < 4; I++) Rod(ToWorld(X + (I % 2 ? .5 : -.5), Y, Z + (I / 2 ? .5 : -.5)), ToWorld(X + (I % 2 ? .42 : -.42), Y + 1.1, Z + (I / 2 ? .42 : -.42)), .045, .045, 4, Dark, Metal);
				Rod(ToWorld(X, Y + 1.1, Z), ToWorld(X, Y + 2.5, Z), .8, .74, 14, Hex(0x5a4258), Plain);
				Rod(ToWorld(X, Y + 2.5, Z), ToWorld(X, Y + 3.1, Z), .86, 0, 14, Hex(0x3c3558), Metal);
				for (const double H : { 1.4, 2.1 }) Rod(ToWorld(X, Y + H, Z), ToWorld(X, Y + H + .05, Z), .81, .81, 14, Dark, Metal);
			}
			else if (Kind == 1)
			{
				// Masts with a red lamp on top.
				for (int32 I = 0; I < 2; I++)
				{
					const double Up = Rand(1.8, 3.6), Mx = X + (I ? .5 : -.4);
					Rod(ToWorld(Mx, Y, Z), ToWorld(Mx, Y + Up, Z), .05, .02, 4, Dark, Metal);
					for (int32 J = 1; J < 4; J++) Box(Mx - .28 + .05 * J, Mx + .28 - .05 * J, Y + Up * (.4 + .15 * J), Y + Up * (.4 + .15 * J) + .03, Z - .02, Z + .02, Dark, Metal);
					Box(Mx - .05, Mx + .05, Y + Up, Y + Up + .1, Z - .05, Z + .05, Hex(0xff3a3a), Light);
				}
			}
			else
			{
				// A stair house, and machines that keep the building cool.
				Box(X - .7, X + .7, Y, Y + 1.3, Z - .8, Z + .8, Dark * 1.2f);
				Box(X - .25, X + .25, Y + .1, Y + 1., Z + .8, Z + .82, Hex(0xffb868), Light);
				for (int32 I = 0; I < 2; I++) Box(X + (I ? .85 : -1.45), X + (I ? 1.45 : -.85), Y, Y + .6, Z - .2, Z + .6, Dark * 1.5f, Metal);
			}
		}
	};

	const FLinearColor Coats[] = { Hex(0xc9d2ff), Hex(0xffd9d0), Hex(0xd8d4f0), Hex(0xbfc8ff) };
	const uint32 Tubes[] = { 0xff2f86, 0x25c8ff, 0xffb52e, 0x9a5cff, 0x3dffa8 };
}

FJiggaMesh FJiggaMesh::Skyline()
{
	FJiggaMesh Mesh;
	FBuilder B(Mesh, 2389, 0x8a5cc8, 0x2a1c4c);
	// The rest of the city, all around. Taller buildings step in as they rise.
	for (int32 I = 0; I < 150; I++)
	{
		const double A = (I + B.Rand()) / 150 * UE_DOUBLE_TWO_PI - UE_DOUBLE_PI, Out = B.Rand(38, 76), X = FMath::Sin(A) * Out, Z = -FMath::Cos(A) * Out;
		if (FMath::Abs(X) < 11) continue;
		B.Far = .10f + .45f * (Out - 38) / 38;
		const double S = X > 0 ? 1 : -1, Wide = B.Rand(5, 9), Tall = (4 + 9 * B.Rand() * B.Rand()) * FMath::Min(1., .5 + FMath::Abs(A));
		const uint8 Style = Offices + B.Random.RandRange(0, 3);
		const FLinearColor Coat = Coats[I % 4] * B.Rand(.55, .9);
		double Low = Ground, Front = FMath::Abs(X) - Wide / 2, Deep = Wide, Long = Wide;
		const int32 Steps = Tall > 7 ? 3 : Tall > 5 ? 2 : 1;
		for (int32 J = 0; J < Steps; J++)
		{
			const double High = Low + Storey * FMath::Max(1, FMath::RoundToInt(Tall / Steps));
			B.Walls(S, Front, Deep, Z + Long / 2, Long, Low, High, Style, Coat);
			Low = High; Front += .7; Deep -= 1.4; Long -= 1.4;
		}
		if (Steps > 1)
		{
			const double Mx = S * (Front + Deep / 2);
			B.Rod(ToWorld(Mx, Low, Z), ToWorld(Mx, Low + 4, Z), .12, .03, 4, Hex(0x343a62), Metal);
			B.Box(Mx - .13, Mx + .13, Low + 4, Low + 4.26, Z - .13, Z + .13, Hex(0xff3a3a), Light);
			if (I % 3 == 0) B.Lamp(ToWorld(X - Wide / 2 + .7, Low + .1, Z + Long / 2 + .8), ToWorld(X + Wide / 2 - .7, Low + .1, Z + Long / 2 + .8), ToWorld(X + Wide / 2 - .7, Low + .4, Z + Long / 2 + .8), ToWorld(X - Wide / 2 + .7, Low + .4, Z + Long / 2 + .8), Tubes[I % 5]);
		}
	}
	B.Stars(260);
	return Mesh;
}

FJiggaMesh FJiggaMesh::Street()
{
	FJiggaMesh Mesh;
	FBuilder B(Mesh, 77, 0x8a5cc8, 0x2a1c4c);
	constexpr double Front = 4.2, Kerb = 2.95, Over = Ground + Lot;
	const FLinearColor Dark = Hex(0x343a62), Stone = Hex(0x7a80a8);
	// Lots of shops with houses above them, some two lots long.
	const int32 Spans[2][6] = { { 1, 2, 1, 1, 2, 1 }, { 2, 1, 1, 2, 1, 1 } };
	for (int32 Way = 0; Way < 2; Way++)
	{
		const double S = Way ? 1 : -1;
		auto Pave = [&](double X0, double X1, double Y0, double Y1, double Z0, double Z1, const FLinearColor& Tint, uint8 Stuff) { B.Box(FMath::Min(S * X0, S * X1), FMath::Max(S * X0, S * X1), Y0, Y1, Z0, Z1, Tint, Stuff); };
		for (int32 I = 0; I < 6; I++) Pave(Kerb, Front + .1, Ground, Ground + .16, -5 * (I + 1), -5 * I, Stone, Paving);
		for (int32 I = 0; I < 6; I++) Pave(Kerb - .03, Kerb + .10, Ground, Ground + .19, -5 * (I + 1), -5 * I, Stone * 1.3f, Plain);

		for (int32 K = 0; K < 8; K++)
		{
			// The shop. Its picture reads from left to right as seen from the street. TRACK1 mirrors the same row in the wet road.
			const int32 Which = (K + Way * 3) % 8;
			const FVector2D From(Which % 4 * .25, (Which / 4 + 1) * .5), To(From.X + .25, From.Y - .5);
			const double Z0 = -K * Lot, Z1 = Z0 - Lot;
			const double L = Way ? Z1 : Z0, R = Way ? Z0 : Z1;
			B.Panel(ToWorld(S * Front, Ground, L), ToWorld(S * Front, Ground, R), ToWorld(S * Front, Over, R), ToWorld(S * Front, Over, L), ToWorld(S * 9, 0, Z0), FLinearColor::White, Shop, From, To);
			// A shade over the window, below the sign, and a step at the door.
			const uint32 Cloth[] = { 0xb8323a, 0x2f6fb0, 0xb87a28, 0x8a2f7a };
			const double Top = Ground + Lot * .69, C0 = Way ? L + .3 : L - .3, C1 = Way ? L + 2.55 : L - 2.55;
			for (int32 J = 0; J < 6; J++)
			{
				const double P = FMath::Lerp(C0, C1, J / 6.), Q = FMath::Lerp(C0, C1, (J + 1) / 6.);
				const FLinearColor Stripe = J % 2 ? Hex(0xc8c0d0) : Hex(Cloth[Which % 4]);
				if (Which % 3 == 0) continue;
				B.Panel(ToWorld(S * (Front - .62), Top - .30, P), ToWorld(S * (Front - .62), Top - .30, Q), ToWorld(S * Front, Top, Q), ToWorld(S * Front, Top, P), ToWorld(S * Front, 0, P), Stripe, Plain);
				B.Panel(ToWorld(S * (Front - .62), Top - .42, P), ToWorld(S * (Front - .62), Top - .42, Q), ToWorld(S * (Front - .62), Top - .30, Q), ToWorld(S * (Front - .62), Top - .30, P), ToWorld(S * Front, 0, P), Stripe * .8f, Plain);
			}
			Pave(Front - .10, Front + .05, Ground, Over, Z0 - .10, Z0 + .10, Dark * 1.3f, Plain);
		}

		double Near = 0;
		for (int32 I = 0; I < 6; I++)
		{
			const double Long = Spans[Way][I] * Lot, Far = Near - Long;
			const int32 Floors = B.Random.RandRange(1, 4);
			const uint8 Style = Offices + (I + Way * 2 + B.Random.RandRange(0, 1)) % 4;
			const FLinearColor Coat = Coats[(I + Way) % 4] * B.Rand(.85, 1.15);
			const double High = Over + Floors * Storey, Deep = 5.6;
			B.Walls(S, Front, Deep, Near, Long, Over, High, Style, Coat);
			B.Roof(S, Front, Deep, Near, Long, High);
			// A ledge over the shops and one below the roof, held by small blocks.
			Pave(Front - .24, Front + .1, Over - .04, Over + .14, Far, Near, Stone, Plain);
			Pave(Front - .30, Front + .1, High - .28, High - .10, Far, Near + .2, Stone, Plain);
			for (double Z = Near - .4; Z > Far; Z -= .625) Pave(Front - .22, Front, High - .48, High - .28, Z - .07, Z + .07, Stone * .8f, Plain);
			// Columns at the corners.
			for (const double Z : { Near - .10, Far + .10 }) Pave(Front - .10, Front + .1, Over, High - .1, Z - .10, Z + .10, Coat * .45f, Plain);
			for (int32 F = 0; F < Floors; F++)
			{
				const double Y = Over + F * Storey;
				if (Style == Homes || Style == Concrete)
				{
					// Balconies with a railing.
					for (int32 R = 0; R < Spans[Way][I] * 2; R++)
					{
						if ((R + F + I) % 2) continue;
						const double Z = Near - 1.875 * (R + .5);
						Pave(Front - .75, Front, Y + .30, Y + .40, Z - .85, Z + .85, Stone, Plain);
						Pave(Front - .75, Front - .71, Y + 1.12, Y + 1.17, Z - .85, Z + .85, Dark * 1.4f, Metal);
						for (int32 P = 0; P <= 6; P++) Pave(Front - .745, Front - .715, Y + .40, Y + 1.12, Z - .85 + P * .28, Z - .82 + P * .28, Dark * 1.4f, Metal);
						for (const double E : { -.85, .82 }) Pave(Front - .75, Front, Y + 1.12, Y + 1.17, Z + E, Z + E + .03, Dark * 1.4f, Metal);
						if ((R + I) % 4 == 0) for (int32 P = 0; P < 3; P++)
						{
							const FVector Pot = ToWorld(S * (Front - .5), Y + .4, Z - .5 + .45 * P);
							B.Rod(Pot, Pot + FVector(0, 0, 22), .09, .13, 6, Hex(0xa05a48), Plain);
							B.Rod(Pot + FVector(0, 0, 20), Pot + FVector(0, 0, B.Rand(50, 85)), .22, 0, 6, Hex(0x2f7a58), Plain, false);
						}
					}
				}
				else if (Style == Workshops && F + 1 < Floors)
				{
					// An iron stair zigzags up the front.
					const double Z = Far + 1.9, Dir = F % 2 ? 1 : -1;
					Pave(Front - .7, Front, Y + Storey - .06, Y + Storey, Z - 1.3, Z + 1.3, Dark * 1.5f, Metal);
					Pave(Front - .7, Front - .67, Y + Storey + .8, Y + Storey + .84, Z - 1.3, Z + 1.3, Dark * 1.7f, Metal);
					for (int32 P = 0; P <= 5; P++) Pave(Front - .7, Front - .67, Y + Storey, Y + Storey + .8, Z - 1.3 + P * .515, Z - 1.27 + P * .515, Dark * 1.7f, Metal);
					for (const double X : { .62, .22 }) B.Rod(ToWorld(S * (Front - X), Y, Z + 1.1 * Dir), ToWorld(S * (Front - X), Y + Storey, Z - 1.1 * Dir), .035, .035, 4, Dark * 1.7f, Metal);
					for (int32 P = 1; P < 9; P++) { const double T = P / 9.; Pave(Front - .62, Front - .22, Y + Storey * T, Y + Storey * T + .03, Z + 1.1 * Dir * (1 - 2 * T) - .1, Z + 1.1 * Dir * (1 - 2 * T) + .1, Dark * 1.6f, Metal); }
				}
				else
				{
					// A ledge with light below it.
					Pave(Front - .16, Front, Y + Storey - .08, Y + Storey + .06, Far, Near, Stone * .9f, Plain);
				}
			}
			// Tubes of light up one corner and along the roof.
			const uint32 Tube = Tubes[(I * 2 + Way) % 5];
			B.Rod(ToWorld(S * (Front - .15), Over + .15, Near - .02), ToWorld(S * (Front - .15), High - .3, Near - .02), .03, .03, 5, Hex(Tube), Light);
			B.Rod(ToWorld(S * (Front - .33), High - .19, Near), ToWorld(S * (Front - .33), High - .19, Far), .025, .025, 5, Hex(Tube), Light);
			// A tall sign hangs out over the pavement.
			if (I % 2 == Way)
			{
				const double Y = Over + .25, X = S * (Front - .62), Z = Near - .75;
				B.Board(X, Y, Z, .95, 1.9, (I / 2 + Way * 2) % 4);
				for (const double H : { .35, 1.6 }) B.Rod(ToWorld(S * Front, Y + H, Z - .08), ToWorld(X, Y + H, Z - .08), .03, .03, 4, Dark, Metal);
			}
			// Taller buildings behind, which step in as they rise. One in three carries a billboard.
			{
				const double Back = B.Rand(9.6, 11.5), Mid = Over + Storey * B.Random.RandRange(3, 5), Up = Mid + Storey * B.Random.RandRange(1, 3);
				const uint8 Other = Offices + (Style - Offices + 1 + I) % 4;
				const FLinearColor Paint = Coats[(I + 2) % 4] * B.Rand(.55, .8);
				B.Far = .10f;
				B.Walls(S, Back, 5.6, Near - .3, Long - .6, Ground + 1, Mid, Other, Paint);
				B.Walls(S, Back + .8, 3.75, Near - .9, Long - 1.8, Mid, Up, Other, Paint);
				B.Box(S > 0 ? Back - .15 : -Back - 5.6, S > 0 ? Back + 5.6 : -Back + .15, Mid - .15, Mid + .15, Far + .3, Near - .15, Dark * 1.2f);
				if (I % 3 == Way)
				{
					B.Board(S * (Back + 1.6), High + .9, Near + .1, 4.2, 2.1, 4 + (I / 3 + Way * 2) % 4);
					for (const double P : { .3, 2.9 }) B.Rod(ToWorld(S * (Back + P), High - 1, Near - .1), ToWorld(S * (Back + P), High + 1, Near - .1), .06, .06, 4, Dark, Metal);
				}
				B.Far = .22f;
				B.Walls(S, B.Rand(17, 21), 5.6, Near, Long, Ground, Over + Storey * B.Random.RandRange(4, 8), Offices + (I + 1) % 4, Paint * .85f);
				B.Far = 0;
			}
			Near = Far;
		}

		// Street lamps, small trees in tubs, machines that sell drinks, and bins.
		for (int32 I = 0; I < 4; I++)
		{
			const double Z = -1.9 - 7.5 * I - 2.5 * Way, X = S * 3.14, Base = Ground + .16;
			B.Rod(ToWorld(X, Base, Z), ToWorld(X, Base + .5, Z), .075, .05, 8, Dark * 1.4f, Metal);
			B.Rod(ToWorld(X, Base + .5, Z), ToWorld(X, 2.3, Z), .04, .032, 8, Dark * 1.4f, Metal);
			B.Rod(ToWorld(X, 2.3, Z), ToWorld(X + S * .55, 2.52, Z), .03, .025, 6, Dark * 1.4f, Metal);
			B.Rod(ToWorld(X + S * .55, 2.50, Z), ToWorld(X + S * .55, 2.36, Z), .05, .17, 10, Dark * 1.5f, Metal);
			B.Rod(ToWorld(X + S * .55, 2.36, Z), ToWorld(X + S * .55, 2.29, Z), .13, .07, 10, Hex(0xffdca8), Light);
			const double T = Z - 3.6;
			B.Box(X - .2, X + .2, Base, Base + .38, T - .2, T + .2, Hex(0x5c628e), Plain);
			B.Rod(ToWorld(X, Base + .36, T), ToWorld(X + .03, Base + .95, T), .035, .025, 5, Hex(0x4a3544), Plain);
			// A clipped round crown of leaves, in facets.
			for (int32 J = 0; J < 5; J++)
			{
				auto Size = [](double U) { return .34 * FMath::Sqrt(FMath::Max(0., 1 - FMath::Square(2 * U - 1))); };
				const FVector C = ToWorld(X + .03, Base + .85, T);
				B.Rod(C + FVector(0, 0, J * 13.6), C + FVector(0, 0, (J + 1) * 13.6), FMath::Max(.05, Size(J / 5.)), Size((J + 1) / 5.), 9, Hex(J % 2 ? 0x2f7a5c : 0x3a8a66) * (.7f + .12f * J), Plain, false);
			}
			if (I % 2 == Way)
			{
				const double V = Z - 1.6, X0 = FMath::Min(S * 3.82, S * 4.18), X1 = FMath::Max(S * 3.82, S * 4.18);
				B.Box(X0, X1, Base, Base + 1.75, V - .42, V + .42, Hex(I % 4 < 2 ? 0x3f7ad0 : 0xc84a6a), Metal);
				const double Fx = S * 3.81;
				B.Lamp(ToWorld(Fx, Base + .75, V - .34), ToWorld(Fx, Base + .75, V + .20), ToWorld(Fx, Base + 1.62, V + .20), ToWorld(Fx, Base + 1.62, V - .34), 0xbfe4ff);
				for (int32 J = 0; J < 3; J++) for (int32 K = 0; K < 5; K++) B.Lamp(ToWorld(Fx - S * .005, Base + .80 + .27 * J, V - .30 + .10 * K), ToWorld(Fx - S * .005, Base + .80 + .27 * J, V - .24 + .10 * K), ToWorld(Fx - S * .005, Base + .97 + .27 * J, V - .24 + .10 * K), ToWorld(Fx - S * .005, Base + .97 + .27 * J, V - .30 + .10 * K), Tubes[(J * 2 + K) % 5]);
			}
		}
	}

	// A glass walkway over the street, with a billboard on it.
	{
		const double Z = -9, Y = 5.4;
		const FVector In = ToWorld(0, Y + 1, Z - 1);
		B.Panel(ToWorld(-4.4, Y, Z), ToWorld(4.4, Y, Z), ToWorld(4.4, Y + 2.2, Z), ToWorld(-4.4, Y + 2.2, Z), In, Hex(0xc9d2ff), Offices, None, FVector2D(5, 1));
		B.Box(-4.4, 4.4, Y - .25, Y, Z - 2, Z + .15, Stone);
		B.Box(-4.4, 4.4, Y + 2.2, Y + 2.42, Z - 2, Z + .15, Stone);
		B.Rod(ToWorld(-4.4, Y - .30, Z + .12), ToWorld(4.4, Y - .30, Z + .12), .035, .035, 5, Hex(0xff2f86), Light);
		B.Rod(ToWorld(-4.4, Y + 2.48, Z + .12), ToWorld(4.4, Y + 2.48, Z + .12), .03, .03, 5, Hex(0x25c8ff), Light);
	}
	// Strings of paper lanterns between the houses.
	for (int32 K = 0; K < 3; K++)
	{
		const double Z = -3.5 - 10 * K - (K == 1 ? 2 : 0), Y = 4.6 + .3 * (K % 2);
		FVector Last;
		for (int32 I = 0; I <= 12; I++)
		{
			const double X = -4.2 + .7 * I, Sag = .8 * (1 - FMath::Square(X / 4.2));
			const FVector Now = ToWorld(X, Y - Sag, Z + .05 * X);
			if (I) B.Rod(Last, Now, .012, .012, 3, Dark, Metal);
			if (I % 2)
			{
				const FLinearColor Glow = Hex(I % 4 == 1 ? 0xff5a3a : 0xffb03a);
				B.Rod(Now - FVector(0, 0, 8), Now - FVector(0, 0, 18), .07, .16, 9, Glow, Light);
				B.Rod(Now - FVector(0, 0, 18), Now - FVector(0, 0, 30), .16, .16, 9, Glow * .85f, Light);
				B.Rod(Now - FVector(0, 0, 30), Now - FVector(0, 0, 40), .16, .07, 9, Glow * .7f, Light);
			}
			Last = Now;
		}
	}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Range()
{
	FJiggaMesh Mesh;
	FBuilder B(Mesh, 2389, 0x74e8c8, 0x1c5570);
	// Mountains all around the player: ridges that branch, with snow where it can lie.
	constexpr int32 Turns = 200, Rings = 15;
	auto Ridges = [](double A, double R)
	{
		// Noise around a circle, so that it closes.
		const FVector P(FMath::Cos(A) * R, FMath::Sin(A) * R, 0);
		double Sum = 0, Level = 1, Keep = 1;
		for (int32 I = 0; I < 5; I++)
		{
			const double N = 1 - FMath::Abs(FMath::PerlinNoise3D(P * (.045 * FMath::Pow(2.05, I)) + FVector(0, 0, 7.3 * I + 3)));
			Sum += N * N * Level * Keep;
			Keep = FMath::Clamp(N * N * 1.3, 0., 1.);
			Level *= .48;
		}
		return Sum;
	};
	TArray<FVector> Grid, Slope;
	for (int32 I = 0; I < Turns; I++)
		for (int32 J = 0; J < Rings; J++)
		{
			const double A = UE_DOUBLE_TWO_PI * I / Turns, U = double(J) / (Rings - 1), R = 30 + 48 * U;
			// Low ahead, to leave the sky open over the way.
			const double Open = FMath::Clamp(FMath::Abs(FMath::FindDeltaAngleRadians(A, 0.)) / .7, .30, 1.);
			const double Y = -2.6 + Open * FMath::Pow(U, .8) * (Ridges(A, R) * 26 - 14) * (1 - .25 * U);
			Grid.Add(ToWorld(FMath::Sin(A) * R, FMath::Max(Y, -2.6 + 3 * U), -FMath::Cos(A) * R));
		}
	auto At = [&](int32 I, int32 J) -> const FVector& { return Grid[(I + Turns) % Turns * Rings + FMath::Clamp(J, 0, Rings - 1)]; };
	for (int32 I = 0; I < Turns; I++) for (int32 J = 0; J < Rings; J++)
	{
		FVector N = FVector::CrossProduct(At(I + 1, J) - At(I - 1, J), At(I, J + 1) - At(I, J - 1)).GetSafeNormal();
		Slope.Add(N.Z < 0 ? -N : N);
	}
	for (int32 I = 0; I < Turns; I++) for (int32 J = 0; J + 1 < Rings; J++)
	{
		auto Put = [&](int32 K, int32 L)
		{
			const FVector& P = At(K, L);
			const FVector& N = Slope[(K % Turns) * Rings + L];
			B.Far = .12f + .40f * L / Rings;
			// The moon is high on the right.
			const float Moon = FMath::Max(0., FVector::DotProduct(N, FVector(-.35, .62, .70)));
			B.Corner(P, N, FVector2D(FMath::Clamp((P.Z / 100 + 2) / 24, 0., 1.), 0), Hex(0xa8d4ee) * (.30f + .95f * Moon), Rock, .6f);
		};
		Put(I, J); Put(I + 1, J); Put(I + 1, J + 1);
		Put(I, J); Put(I + 1, J + 1); Put(I, J + 1);
	}
	B.Far = 0;
	B.Stars(1500);
	return Mesh;
}

FJiggaMesh FJiggaMesh::Valley()
{
	FJiggaMesh Mesh;
	FBuilder B(Mesh, 77, 0x74e8c8, 0x1c5570);
	const FLinearColor Frost = Hex(0x9fe6f2), Deep = Hex(0x5fb0dc), White = Hex(0xd4ecfa);
	// Banks of snow on both sides, which meet themselves again after a stretch.
	auto Bank = [](double S, double X, double Z)
	{
		const double W = UE_DOUBLE_TWO_PI / Stretch, In = FMath::Clamp((X - 2.5 - .25 * FMath::Sin(3 * W * Z + S)) / 5., 0., 1.);
		const double Waves = .30 * FMath::Sin(2 * W * Z + S * 1.7 + X * .5) + .22 * FMath::Sin(5 * W * Z + X * 1.1 + S) + .10 * FMath::Sin(11 * W * Z - X * 1.9);
		return Ground - .12 + FMath::SmoothStep(0., 1., In) * (1.15 + Waves) + .045 * FMath::Max(0., X - 7);
	};
	const double Rows[] = { 2.3, 2.7, 3.1, 3.6, 4.2, 5, 6, 7.2, 9, 12, 17, 24, 32 };
	for (const double S : { -1., 1. })
		for (int32 I = 0; I < 40; I++) for (int32 J = 0; J + 1 < UE_ARRAY_COUNT(Rows); J++)
		{
			auto Put = [&](int32 K, int32 L)
			{
				const double X = Rows[L], Z = -Stretch * K / 40;
				const FVector N = FVector(-(Bank(S, X, Z - .2) - Bank(S, X, Z + .2)) / .4, -S * (Bank(S, X + .1, Z) - Bank(S, X - .1, Z)) / .2, 1).GetSafeNormal();
				B.Far = FMath::Clamp(float(X - 8) / 60, 0.f, .4f);
				const float Moon = FMath::Max(0., FVector::DotProduct(N, FVector(-.35, .62, .70)));
				B.Corner(ToWorld(S * X, Bank(S, X, Z), Z), N, None, White * (.28f + .62f * Moon), Snow, .5f);
			};
			Put(I, J); Put(I + 1, J); Put(I + 1, J + 1);
			Put(I, J); Put(I + 1, J + 1); Put(I, J + 1);
		}
	B.Far = 0;

	// One crystal: six uneven sides that lean, and a slanted point.
	auto Crystal = [&](const FVector& Foot, const FVector& Top, double Thick, const FLinearColor& Tint)
	{
		const FVector Along = (Top - Foot).GetSafeNormal();
		FVector U, V;
		Along.FindBestAxisVectors(U, V);
		const double Turn = B.Rand() * 6;
		const FVector Tip = Top + (U * B.Rand(-.5, .5) + V * B.Rand(-.5, .5)) * Thick * 60, Inside = (Foot + Top) / 2;
		FVector Low[6], High[6];
		for (int32 I = 0; I < 6; I++)
		{
			const double A = Turn + UE_DOUBLE_TWO_PI * (I + B.Rand(-.18, .18)) / 6;
			const FVector Way = U * FMath::Cos(A) + V * FMath::Sin(A);
			Low[I] = Foot + Way * Thick * 100;
			High[I] = FMath::Lerp(Foot, Top, B.Rand(.66, .84)) + Way * Thick * 74;
		}
		for (int32 I = 0; I < 6; I++)
		{
			const int32 J = (I + 1) % 6;
			const FLinearColor Facet = Tint * B.Rand(.80, 1.15);
			B.Face(Low[I], Low[J], High[J], Inside, Facet, Ice, .6f, FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, .75));
			B.Face(Low[I], High[J], High[I], Inside, Facet, Ice, .6f, FVector2D(0, 0), FVector2D(1, .75), FVector2D(0, .75));
			B.Face(High[I], High[J], Tip, Inside, Facet * 1.15f, Ice, .8f, FVector2D(0, .75), FVector2D(1, .75), FVector2D(.5, 1));
		}
	};
	for (const double S : { -1., 1. })
		for (int32 I = 0; I < 8; I++)
		{
			const double Z = -1.8 - I * 3.75 + B.Rand(-.5, .5), X = 4.0 + B.Rand(0, .9);
			const bool bTall = (I + (S > 0)) % 2 == 0;
			for (int32 J = 0; J < (bTall ? 9 : 5); J++)
			{
				const double A = J * 2.4 + B.Rand(), Out = J ? .35 + .10 * J : 0, Tall = J ? B.Rand(.6, bTall ? 2.4 : 1.4) : bTall ? B.Rand(3.4, 5.4) : B.Rand(1.6, 2.4);
				const double Fx = X + FMath::Cos(A) * Out, Fz = Z + FMath::Sin(A) * Out * 1.3, Lean = (J ? .5 : .16) * Tall;
				// Lean outward only, so that nothing hangs over the way.
				Crystal(ToWorld(S * Fx, Ground - .1, Fz), ToWorld(S * (Fx + FMath::Max(J ? -.05 : .1, FMath::Cos(A)) * Lean), Ground + Tall, Fz + FMath::Sin(A) * Lean * .8), .13 + .085 * Tall, J % 3 == 1 ? Deep : Frost);
			}
		}

	// Arches of ice over the way, thick at the foot, with icicles below.
	for (int32 K = 0; K < 2; K++)
	{
		constexpr int32 Long = 44, Sides = 14;
		const double W = K ? 5.4 : 6.2, H = K ? 7.2 : 8.6, Z = -7.5 - K * 15;
		auto Spine = [&](double T) { const double A = UE_DOUBLE_PI * T; return FVector2D(-FMath::Cos(A) * W * (1 + .04 * FMath::Sin(T * 17 + K)), Ground - .4 + FMath::Sin(A) * (H + .35 * FMath::Sin(T * 13 + K * 2))); };
		TArray<FVector> Skin, Out;
		for (int32 I = 0; I <= Long; I++)
		{
			const double T = double(I) / Long;
			const FVector2D C = Spine(T), D = (Spine(T + .01) - Spine(T - .01)).GetSafeNormal();
			for (int32 J = 0; J < Sides; J++)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Sides, Side = FMath::Cos(A), Along = FMath::Sin(A);
				const FVector Middle = ToWorld(C.X, C.Y, Z), Way = ToWorld(-D.Y * Side, D.X * Side, Along) / 100;
				const double Lump = FMath::PerlinNoise3D((Middle + Way * 60) * .011 + FVector(K * 9.1));
				const double R = (.36 + .75 * FMath::Pow(1 - FMath::Sin(UE_DOUBLE_PI * T), 1.5)) * (1 + .55 * Lump);
				Skin.Add(Middle + Way * R * 100);
				Out.Add(Way);
			}
		}
		for (int32 I = 0; I < Long; I++) for (int32 J = 0; J < Sides; J++)
		{
			auto Put = [&](int32 M, int32 N)
			{
				const int32 Q = M * Sides + N % Sides, Up = FMath::Min(M + 1, Long) * Sides, Down = FMath::Max(M - 1, 0) * Sides;
				FVector Normal = FVector::CrossProduct(Skin[Up + N % Sides] - Skin[Down + N % Sides], Skin[M * Sides + (N + 1) % Sides] - Skin[M * Sides + (N + Sides - 1) % Sides]).GetSafeNormal();
				if (FVector::DotProduct(Normal, Out[Q]) < 0) Normal = -Normal;
				B.Corner(Skin[Q], Normal, None, Frost, Ice, .6f);
			};
			Put(I, J); Put(I + 1, J); Put(I + 1, J + 1);
			Put(I, J); Put(I + 1, J + 1); Put(I, J + 1);
		}
		for (int32 I = 0; I < 26; I++)
		{
			const double T = .20 + .60 * (I + B.Rand()) / 26;
			const FVector2D C = Spine(T);
			const FVector From = ToWorld(C.X, C.Y - .22, Z + B.Rand(-.2, .2));
			B.Rod(From, From - FVector(0, 0, 25 + 130 * B.Rand() * B.Rand()), B.Rand(.05, .10), 0, 6, White, Ice, true, .8f);
		}
	}

	// Pines under snow, thicker further out.
	for (int32 I = 0; I < 46; I++)
	{
		const double S = I % 2 ? 1 : -1, X = 6.4 + 17 * FMath::Pow(B.Rand(), 1.3), Z = -Stretch * (I + B.Rand()) / 46, Tall = B.Rand(2.4, 4.6) * (X > 12 ? 1.35 : 1), Base = Bank(S, X, Z) - .1;
		B.Far = FMath::Clamp(float(X - 8) / 60, 0.f, .3f);
		B.Rod(ToWorld(S * X, Base, Z), ToWorld(S * X, Base + Tall * .3, Z), .05 * Tall, .035 * Tall, 6, Hex(0x5a4a58), Wood);
		constexpr int32 Tiers = 6, Points = 9;
		const double LeanX = B.Rand(-.1, .1), LeanZ = B.Rand(-.1, .1);
		for (int32 J = 0; J < Tiers; J++)
		{
			const double U = double(J) / Tiers, R = Tall * .27 * (1 - .86 * U), Low = Base + Tall * (.14 + .72 * U), High = Low + Tall * .27, Turn = B.Rand() * 6;
			const FVector Top = ToWorld(S * X + LeanX * U, High, Z + LeanZ * U), Middle = ToWorld(S * X, Low, Z);
			for (int32 P = 0; P < Points; P++)
			{
				// Boughs droop at their ends, with gaps between them.
				auto Bough = [&](double Q, bool bEnd) { const double A = Turn + UE_DOUBLE_TWO_PI * Q / Points, Reach = R * (bEnd ? 1 + .16 * FMath::Sin(P * 5. + J) : .60); return Middle + ToWorld(FMath::Cos(A) * Reach, bEnd ? -.07 * Tall * (1 - U) : .03 * Tall, FMath::Sin(A) * Reach); };
				const FVector A = Bough(P, false), C = Bough(P + .5, true), D = Bough(P + 1, false);
				const FLinearColor Green = Hex(0x3f9088) * B.Rand(.8, 1.15);
				B.Face(A, C, Top, Middle - FVector(0, 0, 30), Green, Needles, .5f, FVector2D(.4, 0), FVector2D(1, 0), FVector2D(0, 0));
				B.Face(C, D, Top, Middle - FVector(0, 0, 30), Green, Needles, .5f, FVector2D(1, 0), FVector2D(.4, 0), FVector2D(0, 0));
			}
		}
	}
	B.Far = 0;

	// A cabin with its lamps lit, and smoke-blackened stones for a chimney.
	{
		const double X = 8.6, Z = -21, Base = Bank(-1, X, Z) - .25, W = 1.7, D = 1.5;
		const FLinearColor Log = Hex(0x9a6e58);
		for (int32 I = 0; I < 8; I++)
		{
			const double Y = Base + .13 + .25 * I;
			B.Rod(ToWorld(-X - W, Y, Z + D), ToWorld(-X + W, Y, Z + D), .14, .14, 7, Log, Wood);
			B.Rod(ToWorld(-X + W, Y, Z - D), ToWorld(-X + W, Y, Z + D), .14, .14, 7, Log, Wood);
		}
		const double Eave = Base + 1.95, Peak = Base + 3.4;
		for (const double Side : { -1., 1. })
		{
			const FVector P = ToWorld(-X - W - .4, Eave - .2, Z + Side * (D + .5)), Q = ToWorld(-X + W + .4, Eave - .2, Z + Side * (D + .5)), R = ToWorld(-X + W + .4, Peak, Z), T = ToWorld(-X - W - .4, Peak, Z);
			B.Panel(P, Q, R, T, ToWorld(-X, Base, Z), White * .95f, Snow);
			B.Panel(P - FVector(0, 0, 16), Q - FVector(0, 0, 16), Q, P, ToWorld(-X, Eave, Z), White, Snow);
		}
		B.Face(ToWorld(-X + W, Eave, Z - D), ToWorld(-X + W, Eave, Z + D), ToWorld(-X + W, Peak - .1, Z), ToWorld(-X, Eave, Z), Log, Wood);
		for (const double Side : { -1., 1. }) B.Panel(ToWorld(-X + W + .4, Eave - .36, Z + Side * (D + .5)), ToWorld(-X + W + .4, Eave - .2, Z + Side * (D + .5)), ToWorld(-X + W + .4, Peak, Z), ToWorld(-X + W + .4, Peak - .16, Z), ToWorld(-X, Eave, Z), White, Snow);
		B.Box(-X - .9, -X - .4, Peak - .9, Peak + .7, Z - .25, Z + .25, Hex(0x6a7488), Rock);
		B.Box(-X - .98, -X - .32, Peak + .7, Peak + .86, Z - .33, Z + .33, White, Snow);
		auto Window = [&](const FVector& C, const FVector& Side)
		{
			const FVector Up(0, 0, 34);
			B.Lamp(C - Side - Up, C + Side - Up, C + Side + Up, C - Side + Up, 0xffb45a);
			B.Rod(C - Up, C + Up, .025, .025, 4, Log * .5f, Wood);
			B.Rod(C - Side, C + Side, .025, .025, 4, Log * .5f, Wood);
			for (const double E : { -1., 1. }) { B.Rod(C + Side * E - Up * 1.1, C + Side * E + Up * 1.1, .045, .045, 4, Log * .7f, Wood); B.Rod(C - Side * 1.1 + Up * E, C + Side * 1.1 + Up * E, .045, .045, 4, Log * .7f, Wood); }
		};
		Window(ToWorld(-X - .75, Base + 1.1, Z + D + .17), FVector(0, 34, 0));
		Window(ToWorld(-X + .85, Base + 1.1, Z + D + .17), FVector(0, 34, 0));
		Window(ToWorld(-X + W + .17, Base + 1.1, Z + .1), FVector(40, 0, 0));
	}
	return Mesh;
}
