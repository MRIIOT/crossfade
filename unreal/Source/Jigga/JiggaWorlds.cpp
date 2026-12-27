// The worlds: what stands around the player and beside the way. Nightfall's mountains are in JiggaMeshes.cpp.
#include "JiggaMeshes.h"
#include "Algo/Reverse.h"

namespace
{
	// What a triangle is made of, kept in its vertex alpha. The scene shaders in make_content.py read it.
	enum EStuff : uint8 { Light = 0, Sign = 1, Shop = 2, Paving = 3, Offices = 4, Homes = 5, Concrete = 6, Workshops = 7, Plain = 10, Metal = 20,
		Snow = 3, Needles = 4, Rock = 5, Wood = 6, Ice = 10,
		// Nightfall
		Glyphs = 4, Crystal = 6,
		// Neon City: leaves, and cars with their lamps, which fly by.
		Hedge = 12, Car = 13, Beacon = 14,
		// In every world, specks that fall or rise: how fast in the first texture coordinate, and from where in the second.
		Drift = 19,
		// Things that glide about and beat their wings.
		Glider = 13,
		// Deep Reef. What sways says how far in its first texture coordinate, and when in its second.
		Sand = 3, Weed = 4, Bone = 6, Coral = 10, Jelly = 12, Fish = 14, Bubble = 16, Whale = 18,
		// Sky Temple
		Marble = 3, Grass = 4, Fluted = 6, Carved = 8, Gold = 10, Cloud = 12, Fall = 14, Leaf = 16, Cloth = 18 };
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


namespace
{
	struct FNature : FBuilder
	{
		using FBuilder::FBuilder;
		FVector Sun = FVector(.80, -.15, .60).GetSafeNormal();
		float Shade = .34f, Bright = .80f;

		/** One corner of a smooth surface, lit by this world's own sun. */
		void Soft(const FVector& P, const FVector& N, const FVector2D& UV, const FLinearColor& Tint, uint8 Stuff)
		{
			const float Side = FMath::Clamp(float(FVector::DotProduct(N, Sun)) * .7f + .3f, 0.f, 1.f);
			FColor Out = FMath::Lerp(Tint * (Stuff == Light ? 1.f : Shade + .16f * float(N.Z) + Bright * Side), Haze, Far).GetClamped().ToFColor(true);
			Out.A = uint8(FMath::RoundToInt(Stuff * 255 / 20.));
			Mesh.Triangles.Add(Mesh.Points.Num());
			Mesh.Points.Add(P);
			Mesh.Normals.Add(N);
			Mesh.UVs.Add(UV);
			Mesh.Colors.Add(Out);
		}
		/** A grid of points, smooth where it bends. Around says that its last column meets the first. */
		void Skin(int32 Rows, int32 Columns, bool bAround, bool bFlip, const FLinearColor& Tint, uint8 Stuff, TFunctionRef<FVector(int32, int32)> At, TFunctionRef<FVector2D(int32, int32)> UV)
		{
			TArray<FVector> Points, Slopes;
			for (int32 I = 0; I <= Rows; I++) for (int32 J = 0; J <= Columns; J++) Points.Add(At(I, bAround ? J % Columns : J));
			auto Of = [&](int32 I, int32 J) -> const FVector& { return Points[FMath::Clamp(I, 0, Rows) * (Columns + 1) + (bAround ? (J + Columns) % Columns : FMath::Clamp(J, 0, Columns))]; };
			for (int32 I = 0; I <= Rows; I++) for (int32 J = 0; J <= Columns; J++)
			{
				FVector N = FVector::CrossProduct(Of(I + 1, J) - Of(I - 1, J), Of(I, J + 1) - Of(I, J - 1));
				// The tip of a dome comes to a point, where the ring next to it knows better.
				if (N.SizeSquared() < 1e-4) N = FVector::CrossProduct(Of(I + 1, J) - Of(I - 1, J), Of(I ? I - 1 : 1, J + 1) - Of(I ? I - 1 : 1, J - 1));
				Slopes.Add(N.GetSafeNormal() * (bFlip ? -1 : 1));
			}
			for (int32 I = 0; I < Rows; I++) for (int32 J = 0; J < Columns; J++)
			{
				auto Put = [&](int32 A, int32 B) { const int32 K = A * (Columns + 1) + B; Soft(Points[K], Slopes[K], UV(A, B), Tint, Stuff); };
				Put(I, J); Put(I + 1, J); Put(I + 1, J + 1);
				Put(I, J); Put(I + 1, J + 1); Put(I, J + 1);
			}
		}
		/** A shape turned on a lathe: pairs of radius and height above its foot. */
		void Turned(const FVector& Foot, const TArray<FVector2D>& Outline, int32 Sides, const FLinearColor& Tint, uint8 Stuff, double Sway = 0, double When = 0)
		{
			Skin(Outline.Num() - 1, Sides, true, true, Tint, Stuff, [&](int32 I, int32 J)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Sides;
				return Foot + FVector(FMath::Cos(A) * Outline[I].X, FMath::Sin(A) * Outline[I].X, Outline[I].Y) * 100;
			}, [&](int32 I, int32 J) { return Sway > 0 ? FVector2D(Sway, When) : FVector2D(double(J) / Sides, Outline[I].Y); });
		}
		/** A lumpy ball. */
		void Lump(const FVector& Middle, const FVector& Radii, int32 Rows, int32 Sides, double Rough, double Fine, const FLinearColor& Tint, uint8 Stuff, const FVector2D& Sway = None)
		{
			const FVector Seed(Rand() * 90, Rand() * 90, Rand() * 90);
			Skin(Rows, Sides, true, true, Tint, Stuff, [&](int32 I, int32 J)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Sides, E = UE_DOUBLE_PI * (double(I) / Rows - .5);
				const FVector Way(FMath::Cos(E) * FMath::Cos(A), FMath::Cos(E) * FMath::Sin(A), FMath::Sin(E));
				return Middle + Way * Radii * 100 * (1 + Rough * FMath::PerlinNoise3D(Way * Fine + Seed));
			}, [&](int32, int32) { return Sway; });
		}
		/** A tube along a line of points, each with its own thickness. */
		void Tube(const TArray<FVector>& Line, const TArray<double>& Thick, int32 Sides, const FLinearColor& Tint, uint8 Stuff, double Rough = 0, const FVector2D& Sway = None)
		{
			// Carry one frame along the line, so that the tube never twists.
			TArray<FVector> U, V;
			for (int32 I = 0; I < Line.Num(); I++)
			{
				const FVector Along = (Line[FMath::Min(I + 1, Line.Num() - 1)] - Line[FMath::Max(I - 1, 0)]).GetSafeNormal();
				FVector A, C;
				if (I) A = (U.Last() - Along * FVector::DotProduct(U.Last(), Along)).GetSafeNormal(); else Along.FindBestAxisVectors(A, C);
				U.Add(A); V.Add(FVector::CrossProduct(Along, A));
			}
			Skin(Line.Num() - 1, Sides, true, true, Tint, Stuff, [&](int32 I, int32 J)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Sides;
				const FVector Way = U[I] * FMath::Cos(A) + V[I] * FMath::Sin(A);
				return Line[I] + Way * Thick[I] * 100 * (Rough > 0 ? 1 + Rough * FMath::PerlinNoise3D((Line[I] + Way * 40) * .013) : 1);
			}, [&](int32 I, int32) { return Sway * FVector2D(double(I) / (Line.Num() - 1), 1); });
		}
		/** Hills around the player, taller further out and low ahead. */
		void Hills(double Near, double Out, double Tall, double Floor, double Fine, double Sharp, double Gap, const FLinearColor& Tint, uint8 Stuff, double Mist)
		{
			constexpr int32 Turns = 150, Rings = 10;
			auto At = [&](int32 I, int32 J)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Turns, U = double(I) / Rings, R = Near + Out * U;
				const FVector P(FMath::Cos(A) * R, FMath::Sin(A) * R, 0);
				const double Open = FMath::Clamp(FMath::Abs(FMath::FindDeltaAngleRadians(A, 0.)) / .75, Gap, 1.);
				double High = .5 + .5 * FMath::PerlinNoise3D(P * Fine + FVector(3.3)) + .35 * FMath::PerlinNoise3D(P * Fine * 2.7 + FVector(9.1)) + .16 * FMath::PerlinNoise3D(P * Fine * 6 + FVector(1.7));
				High = FMath::Pow(FMath::Max(0., High), Sharp);
				return ToWorld(FMath::Sin(A) * R, Floor + Open * Tall * High * FMath::SmoothStep(0., .45, U), -FMath::Cos(A) * R);
			};
			Far = Mist;
			Skin(Rings, Turns, true, false, Tint, Stuff, At, [&](int32 I, int32) { return FVector2D(0, double(I) / Rings); });
			Far = 0;
		}

		/** Specks in the air beside the way. Their shader moves them up or down and starts them again. */
		void Specks(int32 Count, double Wide, double Tall, double Slow, double Fast, uint32 One, uint32 Other)
		{
			for (int32 I = 0; I < Count; I++)
			{
				const double U = Rand(), X = (I % 2 ? 1 : -1) * (2.1 + 12 * FMath::Square(Rand())), Size = Rand(.7, 1.3);
				const FVector At = ToWorld(X, Ground + U * 9, -FJiggaMesh::Stretch * Rand());
				const FVector Side(0, Wide * 50 * Size, 0), Up(Rand(-.4, .4) * Tall * 50, Rand(-.3, .3) * Wide * 50, Tall * 50 * Size);
				const FVector2D Way(Rand(Slow, Fast), U);
				const FLinearColor Tint = Hex(I % 3 ? One : Other);
				for (const FVector& P : { At - Side, At - Up, At + Side, At - Side, At + Side, At + Up }) Soft(P, FVector(-1, 0, 0), Way, Tint, Light);
				for (int32 J = 1; J <= 6; J++) Mesh.Colors[Mesh.Colors.Num() - J].A = uint8(FMath::RoundToInt(Drift * 255 / 20.));
			}
		}
		/** One crystal: six uneven sides that lean, and a slanted point. */
		void Shard(const FVector& Foot, const FVector& Top, double Thick, const FLinearColor& Tint, uint8 Stuff)
		{
			const FVector Along = (Top - Foot).GetSafeNormal();
			FVector U, V;
			Along.FindBestAxisVectors(U, V);
			const double Turn = Rand() * 6;
			const FVector Tip = Top + (U * Rand(-.5, .5) + V * Rand(-.5, .5)) * Thick * 60, Inside = (Foot + Top) / 2;
			FVector Low[6], High[6];
			for (int32 I = 0; I < 6; I++)
			{
				const double A = Turn + UE_DOUBLE_TWO_PI * (I + Rand(-.18, .18)) / 6;
				const FVector Way = U * FMath::Cos(A) + V * FMath::Sin(A);
				Low[I] = Foot + Way * Thick * 78;
				High[I] = FMath::Lerp(Foot, Top, Rand(.62, .84)) + Way * Thick * 100;
			}
			for (int32 I = 0; I < 6; I++)
			{
				const int32 J = (I + 1) % 6;
				const FLinearColor Facet = Tint * Rand(.72, 1.2);
				Face(Low[I], Low[J], High[J], Inside, Facet, Stuff, .5f, FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, .75));
				Face(Low[I], High[J], High[I], Inside, Facet, Stuff, .5f, FVector2D(0, 0), FVector2D(1, .75), FVector2D(0, .75));
				Face(High[I], High[J], Tip, Inside, Facet * 1.15f, Stuff, .7f, FVector2D(0, .75), FVector2D(1, .75), FVector2D(.5, 1));
			}
		}

		// --- Nightfall ---

		/** A tapered stone of black glass between two points, with signs cut into its flat sides. */
		void Obelisk(const FVector& Foot, const FVector& Top, double Wide, double Deep, const FLinearColor& Tint)
		{
			const FVector Along = (Top - Foot).GetSafeNormal(), Side = FVector::CrossProduct(Along, FVector::ForwardVector).GetSafeNormal(), Inside = (Foot + Top) / 2;
			const double Long = (Top - Foot).Size() / 100, Start = 7 * Random.RandRange(0, 40);
			const FVector2D Shape[8] = { { -1, -.72 }, { -.80, -1 }, { .80, -1 }, { 1, -.72 }, { 1, .72 }, { .80, 1 }, { -.80, 1 }, { -1, .72 } };
			auto At = [&](const FVector& Middle, int32 I, double Scale) { return Middle + (Side * Shape[I % 8].X * Wide + FVector::ForwardVector * Shape[I % 8].Y * Deep) * (50 * Scale); };
			const FVector Shoulder = FMath::Lerp(Foot, Top, 1 - .55 * Wide / Long);
			for (int32 I = 0; I < 8; I++)
			{
				// Only the flat sides carry signs. A corner says so with a negative number.
				const bool bFlat = I % 2;
				const FVector2D A = bFlat ? FVector2D(0, Start) : FVector2D(-1, 0), C = bFlat ? FVector2D(1, Start + Long) : FVector2D(-1, 0);
				Panel(At(Foot, I, 1), At(Foot, I + 1, 1), At(Shoulder, I + 1, .70), At(Shoulder, I, .70), Inside, Tint, Glyphs, A, C);
				Face(At(Shoulder, I, .70), At(Shoulder, I + 1, .70), Top, Inside, Tint * 1.4f, Glyphs, .5f, FVector2D(-1, 0), FVector2D(-1, 0), FVector2D(-1, 0));
			}
		}

		// --- Deep Reef ---

		/** Coral that forks as it grows. */
		void Branch(const FVector& From, const FVector& Way, double Long, double Thick, int32 Forks, const FLinearColor& Tint)
		{
			const FVector To = From + Way * Long * 100;
			const FVector Bend = From + (Way + FVector(Rand(-.2, .2), Rand(-.2, .2), .12)).GetSafeNormal() * Long * 52;
			if (Forks) Tube({ From, Bend, To + Way * Thick * 30 }, { Thick, Thick * .88, Thick * .74 }, 5, Tint, Coral);
			else Tube({ From, To, To + Way * Thick * 110 }, { Thick, Thick * .92, 0 }, 4, FMath::Lerp(Tint, FLinearColor::White, .30f), Coral);
			if (!Forks) return;
			const double Turn = Rand(0, 6.28);
			for (int32 I = 0; I < 3; I++)
			{
				const double A = Turn + I * 2.09 + Rand(-.4, .4), Lean = Rand(.45, .85);
				Branch(To, (Way + FVector(FMath::Cos(A), FMath::Sin(A), .25) * Lean).GetSafeNormal(), Long * Rand(.62, .85), Thick * .72, Forks - 1, Tint);
			}
		}
		void Weeds(const FVector& Foot, double Tall, double Wide, const FLinearColor& Tint)
		{
			// A stalk with a blade to each side in turn.
			const double When = Rand(0, 6.28), Turn = Rand(0, 6.28), Lean = Rand(-.12, .12);
			auto Spine = [&](double U) { return Foot + FVector(Lean * U * Tall * 100 + 9 * FMath::Sin(U * 5 + Turn), 12 * FMath::Sin(U * 4 + Turn * 2), U * Tall * 100); };
			const int32 Joints = FMath::Max(2, FMath::RoundToInt(Tall * .95));
			TArray<FVector> Line;
			TArray<double> Thick;
			for (int32 I = 0; I <= Joints; I++) { Line.Add(Spine(double(I) / Joints)); Thick.Add(.034 * (1.25 - double(I) / Joints)); }
			Tube(Line, Thick, 3, Tint * .9f, Weed, 0, FVector2D(Tall, When));
			const int32 Blades = FMath::RoundToInt(3 + Tall * 2.6);
			for (int32 I = 1; I <= Blades; I++)
			{
				const double U = double(I) / Blades, A = Turn + I * 2.5, Size = Wide * (1.1 - .6 * U);
				const FVector Root = Spine(U), Out(FMath::Cos(A), FMath::Sin(A), 0), Edge(-Out.Y, Out.X, 0);
				const FVector Middle = Root + Out * Size * 45 + FVector(0, 0, Size * 40), Tip = Root + Out * Size * 100 + FVector(0, 0, Size * Rand(20, 80));
				const FVector2D Sway(U * Tall, When), More((U + .05) * Tall, When);
				const FVector N = FVector::CrossProduct(Middle - Root, Edge).GetSafeNormal();
				const FLinearColor Leaf_ = Tint * Rand(.8, 1.2);
				Soft(Root, N, Sway, Leaf_, Weed); Soft(Middle + Edge * Size * 20, N, More, Leaf_, Weed); Soft(Middle - Edge * Size * 20, N, More, Leaf_, Weed);
				Soft(Tip, N, More, Leaf_ * 1.3f, Weed); Soft(Middle - Edge * Size * 20, N, More, Leaf_, Weed); Soft(Middle + Edge * Size * 20, N, More, Leaf_, Weed);
			}
		}
		void Jellyfish(const FVector& At, double Size, const FLinearColor& Tint)
		{
			const double When = Rand(0, 6.28);
			TArray<FVector2D> Bell;
			for (int32 I = 0; I <= 6; I++) { const double A = UE_DOUBLE_HALF_PI * I / 6 * 1.12; Bell.Add(FVector2D(Size * FMath::Sin(A) * (I == 6 ? .93 : 1), Size * .86 * FMath::Cos(A))); }
			Algo::Reverse(Bell);
			Turned(At, Bell, 14, Tint, Jelly, .30, When);
			for (int32 I = 0; I < 3; I++)
			{
				// Frilled arms hang from the middle, and thin threads from the rim.
				TArray<FVector> Line; TArray<double> Thick;
				for (int32 J = 0; J <= 6; J++) { const double U = J / 6., A = I * 2.094 + U * 2.4; Line.Add(At + FVector(FMath::Cos(A) * Size * 24, FMath::Sin(A) * Size * 24, Size * (45 - 190 * U))); Thick.Add(Size * .11 * (1 - U) * (J % 2 ? 1.35 : .8) + .004); }
				Tube(Line, Thick, 3, Tint * 1.2f, Jelly, 0, FVector2D(1.1, When));
			}
			for (int32 I = 0; I < 7; I++)
			{
				const double A = I * .8976; TArray<FVector> Line; TArray<double> Thick;
				for (int32 J = 0; J <= 3; J++) { const double U = J / 3.; Line.Add(At + FVector(FMath::Cos(A) * Size * (93 - 22 * U), FMath::Sin(A) * Size * (93 - 22 * U), Size * (-12 - 250 * U) + 5 * FMath::Sin(I * 2. + J))); Thick.Add(.010 * (1.2 - U)); }
				Tube(Line, Thick, 3, Tint, Jelly, 0, FVector2D(1.5, When));
			}
		}
		void Swimmer(const FVector& At, double Size, double Heading, const FLinearColor& Tint)
		{
			const FVector Ahead(FMath::Cos(Heading), FMath::Sin(Heading), 0), Side(-Ahead.Y, Ahead.X, 0), Up(0, 0, 1);
			const double When = Rand(0, 6.28);
			// How far along the body, which bends most at the tail.
			auto Of = [&](double X, double Y, double Z) { return At + (Ahead * X + Side * Y + Up * Z) * Size * 100; };
			auto Put = [&](const FVector& A, double Ua, const FVector& B, double Ub, const FVector& C, double Uc, const FLinearColor& Color)
			{
				FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
				if (FVector::DotProduct(N, A - At) < 0) N = -N;
				Soft(A, N, FVector2D(Ua, When), Color, Fish); Soft(B, N, FVector2D(Ub, When), Color, Fish); Soft(C, N, FVector2D(Uc, When), Color, Fish);
			};
			const FVector Nose = Of(.5, 0, 0), Tail = Of(-.42, 0, 0), Top = Of(.08, 0, .24), Low = Of(.08, 0, -.22);
			for (const double S : { -1., 1. })
			{
				const FVector Flank = Of(.12, .10 * S, 0);
				Put(Nose, 0, Top, .2, Flank, .2, Tint); Put(Nose, 0, Low, .2, Flank, .2, Tint * 1.5f);
				Put(Tail, .7, Top, .2, Flank, .2, Tint); Put(Tail, .7, Low, .2, Flank, .2, Tint * 1.5f);
			}
			Put(Tail, .7, Of(-.72, 0, .22), 1, Of(-.60, 0, 0), .9, Tint * 1.2f); Put(Tail, .7, Of(-.72, 0, -.22), 1, Of(-.60, 0, 0), .9, Tint * 1.2f);
			Put(Of(.16, 0, .20), .2, Of(-.14, 0, .36), .4, Of(-.20, 0, .13), .4, Tint * 1.2f);
		}

		/** A turtle or a ray: a body with a pair of wings that beat. */
		void Wings(const FVector& At, const FVector& Ahead, double Span, double Chord, double Sweep, const FLinearColor& Tint, double When)
		{
			const FVector Side = FVector::CrossProduct(FVector::UpVector, Ahead).GetSafeNormal();
			for (const double S : { -1., 1. })
				Skin(5, 3, false, S > 0, Tint, Glider, [&](int32 I, int32 J) { const double U = I / 5., C = Chord * FMath::Pow(1 - U, .8) + .02; return At + (Side * S * Span * U + Ahead * (C * (.5 - J / 3.) - Sweep * U * U)) * 100 + FVector(0, 0, 5 * FMath::Sin(J * 1.047) * (1 - U)); }, [&](int32 I, int32) { return FVector2D(Span * FMath::Square(I / 5.), When); });
		}

		// --- Sky Temple ---

		/** A fluted column on a square foot, with a gilded band and a carved head. */
		void Column(double X, double Z, double Base, double Tall, double Thick, const FLinearColor& Tint, bool bWhole = true)
		{
			const double T = Thick;
			Box(X - 1.5 * T, X + 1.5 * T, Base, Base + .20, Z - 1.5 * T, Z + 1.5 * T, Tint * 1.2f, Marble);
			Turned(ToWorld(X, Base + .20, Z), { { 1.44 * T, 0 }, { 1.46 * T, .10 }, { 1.12 * T, .15 }, { 1.20 * T, .21 }, { T, .28 } }, 12, Tint, Marble);
			const double Up = bWhole ? Tall - .78 : Tall;
			Turned(ToWorld(X, Base + .48, Z), { { T, 0 }, { .96 * T, Up * .5 }, { .84 * T, Up } }, 16, Tint, Fluted);
			if (!bWhole) { Lump(ToWorld(X, Base + .46 + Up, Z), FVector(.86 * T, .86 * T, .12), 4, 9, .7, 3, Tint * .8f, Rock); return; }
			const double H = Base + .48 + Up;
			Turned(ToWorld(X, H, Z), { { .86 * T, 0 }, { .98 * T, .05 }, { .86 * T, .10 } }, 12, Hex(0xffc85a), Gold);
			Turned(ToWorld(X, H + .10, Z), { { .86 * T, 0 }, { .96 * T, .09 }, { 1.36 * T, .20 } }, 12, Tint, Marble);
			Box(X - 1.5 * T, X + 1.5 * T, H + .28, H + .42, Z - 1.5 * T, Z + 1.5 * T, Tint * 1.2f, Marble);
			// Scrolls at the corners.
			for (const double S : { -1., 1. }) Rod(ToWorld(X + S * 1.28 * T, H + .20, Z - 1.42 * T), ToWorld(X + S * 1.28 * T, H + .20, Z + 1.42 * T), .10, .10, 8, Tint * 1.1f, Marble);
		}
		/** A carved band along the way (or across it), as one of the four in Temple.png. */
		void Band(double X0, double X1, double Y0, double Y1, double Z0, double Z1, int32 Which, const FLinearColor& Tint)
		{
			Box(X0, X1, Y0, Y1, Z0, Z1, Tint, Marble);
			const FVector In = ToWorld((X0 + X1) / 2, (Y0 + Y1) / 2, (Z0 + Z1) / 2);
			const double V = Which * .25, Rate = .25 / (Y1 - Y0), Along = (Z1 - Z0) * Rate, Across = (X1 - X0) * Rate;
			for (const double X : { X0 - .012, X1 + .012 }) Panel(ToWorld(X, Y0, Z1), ToWorld(X, Y0, Z0), ToWorld(X, Y1, Z0), ToWorld(X, Y1, Z1), In, Tint, Carved, FVector2D(0, V + .248), FVector2D(Along, V + .002));
			Panel(ToWorld(X0, Y0, Z1 + .012), ToWorld(X1, Y0, Z1 + .012), ToWorld(X1, Y1, Z1 + .012), ToWorld(X0, Y1, Z1 + .012), In, Tint, Carved, FVector2D(0, V + .248), FVector2D(Across, V + .002));
		}
		void Blossom(const FVector& Foot, double Tall, const FLinearColor& Tint, bool bNear = false)
		{
			const double Turn = Rand(0, 6.28);
			const FVector Fork = Foot + FVector(Rand(-14, 14), Rand(-14, 14), Tall * 44);
			Tube({ Foot, FMath::Lerp(Foot, Fork, .5) + FVector(7, -5, 0) * Tall, Fork }, { .065 * Tall, .042 * Tall, .036 * Tall }, bNear ? 6 : 4, Hex(0x6a4a48), Rock);
			for (int32 I = 0; I < 5; I++)
			{
				const double A = Turn + I * 1.2566, Out = I == 4 ? 0 : Tall * 25;
				const FVector To = Fork + FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, Tall * Rand(16, 32) + (I == 4 ? Tall * 18 : 0));
				if (bNear) Tube({ Fork, To }, { .026 * Tall, .012 * Tall }, 4, Hex(0x6a4a48), Rock);
				if (!bNear) Lump(To, FVector(.26, .26, .18) * Tall * Rand(.85, 1.15), 4, 6, .30, 2.6, Tint * Rand(.86, 1.14), Leaf, FVector2D(.2, A));
				else for (int32 J = 0; J < 2; J++)
				{
					const double C = A + J * 2.6;
					Lump(To + FVector(FMath::Cos(C) * 11, FMath::Sin(C) * 11, J * 5.5) * Tall, FVector(.21, .21, .15) * Tall * Rand(.85, 1.15), 4, 7, .22, 3, Tint * Rand(.86, 1.14) * (.82f + .14f * J), Leaf, FVector2D(.2, A));
				}
			}
		}
		/** An island in the air: turf on top, and rock that tapers below it. */
		void Island(const FVector& Top, double Wide, double Deep, double Mist)
		{
			Far = Mist;
			const FVector Seed(Rand() * 50, Rand() * 50, 0);
			auto Edge = [&](double A) { return Wide * (1 + .34 * FMath::PerlinNoise3D(FVector(FMath::Cos(A), FMath::Sin(A), 0) * 1.7 + Seed)); };
			constexpr int32 Sides = 16;
			auto Under = [&](int32 I, int32 J)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Sides, U = I / 5.;
				const double Rough = 1 + .5 * FMath::PerlinNoise3D(FVector(FMath::Cos(A) * 2.6, FMath::Sin(A) * 2.6, U * 5) + Seed);
				const double R = Edge(A) * FMath::Pow(1 - U, .72) * (I ? Rough : 1);
				return Top + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, -Deep * U * (.8 + .4 * Rough)) * 100;
			};
			Skin(5, Sides, true, false, Hex(0xb89a92), Rock, Under, [](int32, int32) { return None; });
			auto Turf = [&](int32 I, int32 J)
			{
				const double A = UE_DOUBLE_TWO_PI * J / Sides, U = I / 3.;
				const double R = Edge(A) * U * (I == 3 ? 1.03 : 1);
				return Top + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, I == 3 ? -.10 : .16 * Wide * (1 - U * U) + .10 * FMath::PerlinNoise3D(FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 5))) * 100;
			};
			Skin(3, Sides, true, false, Hex(0x7fae52), Grass, Turf, [](int32, int32) { return None; });
			Far = 0;
		}
		void Waterfall(const FVector& Lip, const FVector& Out, double Wide, double Drop)
		{
			const FVector Side(-Out.Y, Out.X, 0);
			Skin(8, 2, false, false, Hex(0xd8f0ff), Fall, [&](int32 I, int32 J)
			{
				const double U = I / 8.;
				return Lip + Out * (6 + 55 * FMath::Sqrt(U)) + Side * (J / 2. - .5) * Wide * (100 + 45 * U) + FVector(0, 0, 4 - Drop * 100 * U * U);
			}, [&](int32 I, int32 J) { return FVector2D(J / 2., I / 8.); });
		}
		void Puff(const FVector& At, double Size, double Mist)
		{
			Far = Mist;
			for (int32 I = 0; I < 4; I++)
			{
				const double U = I / 3. - .5, R = Size * (.62 - .75 * U * U) * Rand(.85, 1.1);
				Lump(At + FVector(Rand(-.25, .25) * Size, U * 2.1 * Size, Rand(0, .18) * Size) * 100, FVector(R, R * 1.15, R * .68), 6, 9, .34, 1.9, Hex(0xffe9dc), Cloud);
			}
			Far = 0;
		}
	};
	const uint32 Corals[] = { 0xff5a5f, 0xffa038, 0xe04fb8, 0xff7f96, 0xf2cf5a, 0x9a62f0 };
}

FJiggaMesh FJiggaMesh::Street()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 77, 0x8a5cc8, 0x2a1c4c);
	B.Shade = .60f; B.Bright = .50f; B.Sun = FVector(-.35, .1, .93);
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
			// A round crown of leaves, with a string of small lamps in it.
			const FVector Crown = ToWorld(X + .03, Base + 1.22, T);
			for (int32 J = 0; J < 5; J++)
			{
				const double A = J * 1.571;
				B.Lump(Crown + (J < 4 ? FVector(FMath::Cos(A) * 17, FMath::Sin(A) * 15, -5 + 7 * (J % 2)) : FVector(0, 0, 21)), FVector(.25, .23, .22), 5, 8, .30, 3.2, Hex(J % 2 ? 0x3f9a62 : 0x4fb070) * B.Rand(.85, 1.1), Hedge);
			}
			for (int32 J = 0; J < 9; J++)
			{
				const double A = J * .74, E = -.25 + J * .13;
				const FVector At = Crown + FVector(-FMath::Abs(FMath::Cos(A)) * FMath::Cos(E) * 40, FMath::Sin(A) * FMath::Cos(E) * 38, FMath::Sin(E) * 40), Half(0, 1.7, 0), Up(0, 0, 1.7);
				B.Lamp(At - Half, At - Up, At + Half, At + Up, 0xffd890);
			}
			if (I % 2 != Way)
			{
				// A small table under a parasol, with two stools.
				const double Ux = S * 3.62, V = Z - 1.7;
				B.Rod(ToWorld(Ux, Base, V), ToWorld(Ux, Base + 1.95, V), .022, .022, 5, Hex(0xb8b0c8), Metal);
				B.Turned(ToWorld(Ux, Base + .66, V), { { .30, 0 }, { .30, .04 }, { 0, .04 } }, 10, Hex(0xd8c8c0), Plain);
				for (int32 J = 0; J < 10; J++)
				{
					auto Edge = [&](int32 E, double R, double Y) { const double A = UE_DOUBLE_TWO_PI * E / 10; return ToWorld(Ux + FMath::Cos(A) * R, Base + Y, V + FMath::Sin(A) * R); };
					const FVector Peak = ToWorld(Ux, Base + 2.08, V), Low = ToWorld(Ux, Base + 1, V);
					const FLinearColor Stripe = J % 2 ? Hex(0xe8dce0) : Hex(I < 2 ? 0xe0486a : 0x38a0c8);
					B.Face(Edge(J, .62, 1.76), Edge(J + 1, .62, 1.76), Peak, Low, Stripe, Plain);
					B.Panel(Edge(J, .62, 1.66), Edge(J + 1, .62, 1.66), Edge(J + 1, .62, 1.76), Edge(J, .62, 1.76), Low, Stripe * .85f, Plain);
				}
				for (const double Q : { -.48, .48 }) { B.Rod(ToWorld(Ux, Base, V + Q), ToWorld(Ux, Base + .42, V + Q), .03, .03, 4, Dark, Metal); B.Turned(ToWorld(Ux, Base + .42, V + Q), { { .15, 0 }, { .15, .05 }, { 0, .06 } }, 8, Hex(0xb8485a), Plain); }
			}
			if (I % 2 == Way)
			{
				const double V = Z - 1.6, X0 = FMath::Min(S * 3.82, S * 4.18), X1 = FMath::Max(S * 3.82, S * 4.18);
				B.Box(X0, X1, Base, Base + 1.75, V - .42, V + .42, Hex(I % 4 < 2 ? 0x4a86e0 : 0xd8506e), Plain);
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
	// Cars fly over the street, away on the right and toward the player on the left. Their shader carries them along.
	const uint32 Paints[] = { 0xe84a6a, 0x3aa0e8, 0xf0b040, 0x9a6cf0, 0x40d0a8, 0xe8e4f0 };
	for (int32 I = 0; I < 6; I++)
	{
		const double Way = I % 2 ? 1 : -1, Size = B.Rand(.9, 1.15);
		const FVector At = ToWorld(Way * B.Rand(1.3, 2.7), 8.7 + 1.1 * (I % 3) + (I % 2 ? .4 : 0), -5. * I - 2);
		const FVector2D Go(Way * (I < 3 ? .16 : .21), I * .17);
		const double Roof[] = { .16, .30, .36, .66, .68, .44, .34 }, Half[] = { .50, .66, .72, .66, .66, .72, .60 };
		auto Of = [&](double X, double Y, double Z) { return At + FVector(X * Way, Y, Z) * Size * 100; };
		B.Skin(6, 10, true, Way > 0, Hex(Paints[I]), Car, [&](int32 J, int32 K)
		{
			const double A = UE_DOUBLE_TWO_PI * (K + .5) / 10, C = FMath::Cos(A), D = FMath::Sin(A);
			return Of(1.5 - .5 * J, FMath::Sign(C) * FMath::Pow(FMath::Abs(C), .6) * Half[J] * (D > .2 && Roof[J] > .5 ? .78 : 1), D > 0 ? FMath::Pow(D, .6) * Roof[J] : -FMath::Pow(-D, .6) * .20);
		}, [&](int32, int32) { return Go; });
		auto Glow = [&](double X, double Y0, double Y1, double Z0, double Z1, uint32 Color)
		{
			B.Panel(Of(X, Y0, Z0), Of(X, Y1, Z0), Of(X, Y1, Z1), Of(X, Y0, Z1), At, Hex(Color), Beacon, Go, Go);
		};
		for (const double Y : { -.42, .42 }) { Glow(1.53, Y - .15, Y + .15, -.02, .12, 0xfff4d8); Glow(-1.53, Y - .17, Y + .17, .10, .22, 0xff2a48); }
		// Light below it, and a trail behind.
		B.Panel(Of(-1.2, -.5, -.23), Of(1.2, -.5, -.23), Of(1.2, .5, -.23), Of(-1.2, .5, -.23), At, Hex(Paints[(I + 3) % 6]), Beacon, Go, Go);
		for (const double Y : { -.42, .42 }) B.Face(Of(-1.55, Y - .05, .16), Of(-1.55, Y + .05, .16), Of(-5.5, Y, .16), At, Hex(0xff2a48), Beacon, 0, Go, Go, Go);
	}
	// Light rain.
	B.Specks(260, .012, .55, .9, 1.3, 0x8a9ae0, 0xc08ad8);
	return Mesh;
}

FJiggaMesh FJiggaMesh::Valley()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 77, 0x74e8c8, 0x1c5570);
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
	// Lanterns on posts keep to the bank. SCENE2 knows where they are, and warms the snow around them.
	for (const double S : { -1., 1. })
		for (int32 I = 0; I < 4; I++)
		{
			const double Z = -7.5 * I - (S > 0 ? 5.625 : 1.875), X = 2.95, Base = Bank(S, X, Z) - .1, Top = Ground + 1.75;
			const FLinearColor Post = Hex(0x6a4a40), Iron = Hex(0x2c3448);
			B.Rod(ToWorld(S * X, Base, Z), ToWorld(S * X, Top, Z), .055, .045, 6, Post, Wood);
			B.Rod(ToWorld(S * X, Top - .06, Z), ToWorld(S * (X - .36), Top - .02, Z), .035, .03, 5, Post, Wood);
			B.Lump(ToWorld(S * X, Top + .03, Z), FVector(.09, .09, .05), 3, 7, .2, 3, White, Snow);
			const FVector Hook = ToWorld(S * (X - .32), Top - .08, Z);
			B.Rod(Hook - FVector(0, 0, 6), Hook - FVector(0, 0, 13), .02, .12, 6, Iron, Wood, false);
			B.Rod(Hook - FVector(0, 0, 13), Hook - FVector(0, 0, 33), .085, .075, 6, Hex(0xffb050), Light, false);
			B.Rod(Hook - FVector(0, 0, 33), Hook - FVector(0, 0, 37), .10, .08, 6, Iron, Wood, false);
		}
	// Two deer watch from the edge of the wood.
	for (int32 K = 0; K < 2; K++)
	{
		const double S = K ? -1 : 1, X = K ? 6.1 : 5.6, Z = K ? -13.6 : -4.4;
		const FVector Foot = ToWorld(S * X, Bank(S, X, Z), Z), Ahead = FVector(K ? -.35 : -.6, -S * .85, 0).GetSafeNormal(), Side(-Ahead.Y, Ahead.X, 0), Up(0, 0, 1);
		auto Of = [&](double A, double C, double H) { return Foot + (Ahead * A + Side * C + Up * H) * 100; };
		const FLinearColor Coat = Hex(0xa8866c), Pale = Hex(0xd8c8b4);
		B.Tube({ Of(-.52, 0, .98), Of(-.42, 0, 1.02), Of(0, 0, .97), Of(.34, 0, 1.02), Of(.50, 0, 1.12) }, { .05, .19, .20, .21, .10 }, 8, Coat, Wood);
		B.Tube({ Of(.36, 0, 1.08), Of(.56, 0, 1.34), Of(.66, 0, 1.56) }, { .15, .10, .075 }, 6, Pale, Wood);
		B.Tube({ Of(.56, 0, 1.60), Of(.68, 0, 1.62), Of(.92, 0, 1.52), Of(.95, 0, 1.51) }, { .05, .085, .045, .01 }, 6, Coat, Wood);
		for (const double C : { -.10, .10 })
		{
			B.Tube({ Of(.34, C, .92), Of(.36, C, .48), Of(.34, C, -.05) }, { .07, .038, .032 }, 5, Coat, Wood);
			B.Tube({ Of(-.38, C, .96), Of(-.46, C, .50), Of(-.40, C, -.05) }, { .10, .042, .032 }, 5, Coat, Wood);
			const FVector A = Of(.62, C * .5, 1.68), D = Of(.44, C * 2.2, 1.98), E = Of(.60, C * 3.4, 2.32);
			B.Tube({ A, D, E }, { .022, .018, .006 }, 4, Pale, Wood);
			B.Rod(D, D + (Ahead * 24 + Up * 20), .016, .004, 4, Pale, Wood);
			B.Rod(FMath::Lerp(D, E, .5), FMath::Lerp(D, E, .5) + (Ahead * 18 + Up * 20), .013, .004, 4, Pale, Wood);
		}
	}
	B.Specks(320, .032, .032, .05, .11, 0xe8f8ff, 0xbfe4f4);
	return Mesh;
}

FJiggaMesh FJiggaMesh::Abyss()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 2389, 0x5fd0e0, 0x0b4a72);
	B.Hills(24, 46, 17, -2.4, .055, 1.9, .22, Hex(0x4f7fa0), Rock, .42);
	// Spires of rock stand in front of them.
	for (int32 I = 0; I < 22; I++)
	{
		const double A = (I + B.Rand(.2, .8)) / 22 * UE_DOUBLE_TWO_PI, R = B.Rand(26, 40), X = FMath::Sin(A) * R, Z = -FMath::Cos(A) * R;
		if (FMath::Abs(X) < 11) continue;
		const double Tall = B.Rand(5, 13), W = B.Rand(1.6, 3.2);
		TArray<FVector> Line; TArray<double> Thick;
		for (int32 J = 0; J <= 7; J++) { const double U = J / 7.; Line.Add(ToWorld(X + 1.4 * FMath::Sin(U * 3 + I), -2.6 + Tall * U, Z + FMath::Cos(U * 2.4 + I))); Thick.Add(W * (1.15 - .85 * U) * (1 + .22 * FMath::Sin(U * 11 + I))); }
		Thick.Last() *= .3;
		B.Far = float(.20 + .25 * (R - 26) / 14);
		B.Tube(Line, Thick, 11, Hex(0x5f86a0), Rock, .75);
	}
	// A whale passes overhead, far off.
	{
		B.Far = .12f;
		const FVector At = ToWorld(-13, 12.5, -31), Ahead = FVector(.35, .92, .10).GetSafeNormal(), Side = FVector::CrossProduct(FVector::UpVector, Ahead).GetSafeNormal(), Up = FVector::CrossProduct(Ahead, Side);
		const double Girth[] = { .05, .62, 1.08, 1.34, 1.42, 1.34, 1.10, .80, .52, .32, .20, .13 };
		auto Spot = [&](double X, double Y, double Z) { return At + (Ahead * X + Side * Y + Up * Z) * 125; };
		B.Skin(11, 18, true, false, Hex(0x5f8fb8), Whale, [&](int32 I, int32 J)
		{
			const double A = UE_DOUBLE_TWO_PI * J / 18, R = Girth[I];
			return Spot(5.2 - I * 1.02, FMath::Cos(A) * R, FMath::Sin(A) * R * (FMath::Sin(A) < 0 ? 1.12 : .86) + (I > 7 ? .06 * FMath::Square(I - 7) : 0));
		}, [&](int32 I, int32 J) { return FVector2D(FMath::Square(FMath::Max(0., (I - 4) / 7.)), FMath::Sin(UE_DOUBLE_TWO_PI * J / 18)); });
		for (const double S : { -1., 1. })
		{
			B.Skin(4, 3, false, S > 0, Hex(0x5f8fb8), Whale, [&](int32 I, int32 J) { const double U = I / 4.; return Spot(2.2 - 1.7 * U - .9 * (1 - .75 * U) * J / 3., S * (1.1 + 2.5 * U), -.55 - .8 * U); }, [](int32, int32) { return FVector2D(.02, .2); });
			B.Skin(4, 3, false, S > 0, Hex(0x5f8fb8), Whale, [&](int32 I, int32 J) { const double U = I / 4.; return Spot(-5.7 - .9 * U - .95 * (1 - .7 * U) * J / 3., S * 1.9 * U, .98 + .15 * U); }, [](int32, int32) { return FVector2D(1.15, .2); });
		}
		B.Far = 0;
	}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Reef()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 77, 0x5fd0e0, 0x0b4a72);
	const FLinearColor Dune = Hex(0xd9c79a), Stone = Hex(0xa6b8bc);
	auto Bank = [](double S, double X, double Z)
	{
		const double W = UE_DOUBLE_TWO_PI / Stretch, In = FMath::Clamp((X - 2.4 - .3 * FMath::Sin(3 * W * Z + S)) / 5.5, 0., 1.);
		return Ground - .10 + FMath::SmoothStep(0., 1., In) * (.95 + .34 * FMath::Sin(2 * W * Z + S * 2.1 + X * .4) + .20 * FMath::Sin(5 * W * Z + X * .9)) + .05 * FMath::Max(0., X - 7);
	};
	const double Rows[] = { 2.2, 2.7, 3.2, 3.8, 4.6, 5.6, 7, 9, 12, 17, 24, 32 };
	for (const double S : { -1., 1. })
		B.Skin(32, UE_ARRAY_COUNT(Rows) - 1, false, S < 0, Dune, Sand, [&](int32 I, int32 J) { const double Z = -Stretch * I / 32; return ToWorld(S * Rows[J], Bank(S, Rows[J], Z), Z); }, [](int32, int32) { return None; });

	auto Foot = [&](double S, double X, double Z) { return ToWorld(S * X, Bank(S, X, Z) - .06, Z); };
	int32 Next = 0;
	auto Hue = [&] { return Hex(Corals[Next++ % UE_ARRAY_COUNT(Corals)]); };
	for (const double S : { -1., 1. })
		for (int32 I = 0; I < 6; I++)
		{
			// A garden every five metres: boulders with corals of several kinds on and around them.
			const double Z = -2.5 - 5 * I + (S > 0 ? 1.2 : -.6), X = 4.3 + B.Rand(0, .7);
			B.Lump(Foot(S, X + .5, Z) + FVector(0, 0, 22), FVector(1.05, .90, .62) * B.Rand(.8, 1.15), 7, 11, .8, 1.7, Stone, Rock);
			if (I % 2) B.Lump(Foot(S, X + 1.6, Z - 1.2) + FVector(0, 0, 45), FVector(1.2, 1.1, 1.25) * B.Rand(.85, 1.1), 7, 11, .8, 1.6, Stone * .9f, Rock);
			const FVector Crown = Foot(S, X + .4, Z) + FVector(0, 0, 66);
			switch ((I + (S > 0 ? 2 : 0)) % 4)
			{
			case 0: B.Branch(Crown, FVector(0, S * .1, 1), .42, .062, 3, Hue()); break;
			case 1:
				// Plates that grow out like shelves.
				for (int32 J = 0; J < 3; J++)
				{
					const double R = .84 - .19 * J;
					const FLinearColor Tint = Hex(J % 2 ? 0x9a62f0 : 0xc47af0);
					B.Turned(Crown + FVector(18 * FMath::Sin(J * 2.), 16 * FMath::Cos(J * 2.), J * 30 - 6), { { .08, -.24 }, { .14, -.05 }, { R * .72, .03 }, { R, .11 }, { R * .94, .15 }, { 0, .03 } }, 14, Tint, Coral);
				}
				break;
			case 2:
			{
				// Sponges: a stand of open pipes.
				const FLinearColor Tint = Hue();
				for (int32 J = 0; J < 6; J++)
				{
					const double A = J * 2.4, Out = J ? 24 + 4. * J : 0, H = B.Rand(.55, 1.35) * (J ? .85 : 1.25), R = B.Rand(.10, .16);
					B.Turned(Crown + FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, -30), { { R * .62, 0 }, { R * .92, H * .5 }, { R * 1.28, H }, { R * .95, H + .03 }, { R * .6, H * .72 } }, 9, Tint * B.Rand(.85, 1.15), Coral);
				}
				break;
			}
			default:
				B.Lump(Crown - FVector(0, 0, 12), FVector(.56, .56, .46), 7, 13, .22, 3, Hue(), Coral);
				B.Lump(Crown + FVector(50, S * 30, -26), FVector(.34, .34, .30), 5, 9, .22, 3, Hue(), Coral);
			}
			// Smaller ones close to the way.
			B.Branch(Foot(S, 3.35 + B.Rand(0, .4), Z - 1.7), FVector(0, 0, 1), .23, .036, 2, Hue());
			B.Lump(Foot(S, 3.5, Z + 1.5) + FVector(0, 0, 8), FVector(.27, .25, .22), 5, 9, .3, 3, Hue(), Coral);
			// A sea fan: ribs in one plane, across the current.
			if ((I + (S > 0)) % 3 == 0)
			{
				const FVector Root = Foot(S, 5.6, Z - 2.1);
				const FLinearColor Tint = Hue();
				for (int32 J = -3; J <= 3; J++)
				{
					const double A = J * .27, Long = 1.75 * (1 - .035 * J * J);
					TArray<FVector> Line; TArray<double> Thick;
					for (int32 K = 0; K <= 4; K++) { const double U = K / 4.; Line.Add(Root + FVector(6 * FMath::Sin(U * 3 + J), FMath::Sin(A * (.35 + .65 * U)) * Long * U * 100, FMath::Cos(A) * Long * U * 100)); Thick.Add(.034 * (1.15 - U)); }
					B.Tube(Line, Thick, 3, Tint, Coral);
					if (J < 3) for (int32 K = 1; K <= 5; K++)
					{
						const double U = K / 5.2, C = (J + 1) * .27, Reach = 1.75 * (1 - .035 * (J + 1) * (J + 1));
						const FVector From = Root + FVector(6 * FMath::Sin(U * 3 + J), FMath::Sin(A * (.35 + .65 * U)) * Long * U * 100, FMath::Cos(A) * Long * U * 100), To = Root + FVector(6 * FMath::Sin(U * 3 + J + 1), FMath::Sin(C * (.35 + .65 * U)) * Reach * U * 100, FMath::Cos(C) * Reach * U * 100 + 6);
						B.Tube({ From, To }, { .013, .013 }, 3, Tint * 1.1f, Coral);
					}
				}
			}
			// Kelp behind, taller than the player can see at once.
			for (int32 J = 0; J < 3; J++) { const double Kx = 6.6 + B.Rand(0, 5), Kz = Z + B.Rand(-2.4, 2.4); B.Weeds(Foot(S, Kx, Kz), B.Rand(4.5, 8.5), B.Rand(.75, 1.05), Hex(J % 2 ? 0x6fae3e : 0xa0a83c)); }
			for (int32 J = 0; J < 4; J++) B.Weeds(Foot(S, 3. + B.Rand(0, 1.6), Z + B.Rand(-2.4, 2.4)), B.Rand(.5, 1.1), .36, Hex(0x4fb070));
		}

	// The ribs of a whale that came down long ago make a passage over the way.
	for (int32 I = 0; I < 6; I++)
		for (const double S : { -1., 1. })
		{
			const double Z = -4 - 1.35 * I, Size = 1 - .045 * FMath::Square(I - 2.);
			TArray<FVector> Line; TArray<double> Thick;
			for (int32 J = 0; J <= 10; J++)
			{
				const double U = J / 10., A = -.30 + 1.72 * U;
				Line.Add(ToWorld(S * 4.35 * Size * FMath::Cos(A) * (1 + .05 * FMath::Sin(I * 3.)), Ground - .1 + 5.5 * Size * FMath::Max(-.05, FMath::Sin(A) + .06), Z + .5 * U));
				Thick.Add((.17 - .11 * U) * (1 + .12 * FMath::Sin(J * 2.1 + I)));
			}
			B.Tube(Line, Thick, 7, Hex(0xf2e8d0), Bone, .16);
		}
	// The backbone along the top, one joint after another.
	for (int32 I = 0; I < 9; I++)
	{
		const FVector At = ToWorld(0, Ground + 5.72 - .035 * FMath::Square(I - 3.5), -3.3 - .98 * I);
		B.Lump(At, FVector(.40, .25, .23), 5, 8, .3, 2.4, Hex(0xf2e8d0), Bone);
		B.Rod(At, At + FVector(-14, 0, 62), .10, .03, 6, Hex(0xd8ccb0), Bone);
		for (const double S : { -1., 1. }) B.Rod(At, At + FVector(0, S * 55, 12), .09, .03, 6, Hex(0xd8ccb0), Bone);
	}

	// An arch of rock with coral on its back.
	{
		TArray<FVector> Line; TArray<double> Thick;
		for (int32 I = 0; I <= 26; I++)
		{
			const double T = I / 26., A = UE_DOUBLE_PI * T;
			Line.Add(ToWorld(-FMath::Cos(A) * (6.3 + .4 * FMath::Sin(T * 9)), Ground - .8 + FMath::Sin(A) * (7.9 + .5 * FMath::Sin(T * 7)), -22 + .8 * FMath::Sin(T * 5)));
			Thick.Add(.66 + 1.05 * FMath::Pow(1 - FMath::Sin(A), 1.6));
		}
		B.Tube(Line, Thick, 14, Stone, Rock, .85);
		for (int32 I = 5; I < 22; I++)
		{
			const FVector At = Line[I] + FVector(B.Rand(-40, 10), 0, Thick[I] * 78);
			if (I % 5 == 0) B.Branch(At, FVector(-.3, 0, 1).GetSafeNormal(), .30, .045, 2, Hue());
			else B.Lump(At, FVector(.30, .34, .24) * B.Rand(.7, 1.2), 5, 8, .4, 3, Hue(), Coral);
			// Weed trails from below.
			if (I % 2) { TArray<FVector> Hang; TArray<double> Thin; const double Long = B.Rand(50, 170); for (int32 J = 0; J <= 4; J++) { Hang.Add(Line[I] - FVector(20, 5 * FMath::Sin(J * 1.7), Thick[I] * 70 + Long * J / 4)); Thin.Add(.03 * (1.1 - J / 4.)); } B.Tube(Hang, Thin, 3, Hex(0x5f9a3a), Weed, 0, FVector2D(1.2, I)); }
		}
	}

	const FVector Floats[] = { ToWorld(-3.9, 2.9, -2.5), ToWorld(4.6, 3.7, -12.5), ToWorld(-5.4, 4.3, -16), ToWorld(3.5, 2.5, -26.5), ToWorld(-7.5, 2.2, -27), ToWorld(8, 5.4, -6) };
	const uint32 Glow[] = { 0xff8ad8, 0x7ad8ff, 0xb48aff, 0xff9a8a, 0x8affd8, 0xffa8e8 };
	for (int32 I = 0; I < 4; I++) B.Jellyfish(Floats[I], B.Rand(.42, .72), Hex(Glow[I]));

	// Schools of fish that all head the same way.
	for (int32 K = 0; K < 5; K++)
	{
		const double S = K % 2 ? 1 : -1, Heading = K % 2 ? 2.6 : .5;
		const FVector Middle = ToWorld(S * B.Rand(3.6, 7), B.Rand(1, 3.8), -3 - 6 * K);
		const FLinearColor Tint = Hex(K % 3 == 0 ? 0xffc83a : K % 3 == 1 ? 0x5ac8ff : 0xff7a4a);
		for (int32 I = 0; I < 15; I++) B.Swimmer(Middle + FVector(B.Rand(-130, 130), B.Rand(-75, 75), B.Rand(-55, 55)), B.Rand(.20, .32), Heading + B.Rand(-.2, .2), Tint * B.Rand(.85, 1.15));
	}
	// A turtle on one side, and a ray on the other.
	{
		const FVector At = ToWorld(-4.6, 1.7, -10.5), Ahead = FVector(-.75, .66, .06).GetSafeNormal();
		const FVector2D When(0, 1);
		B.Lump(At, FVector(.62, .56, .23), 7, 12, .04, 2, Hex(0x9a8a4a), Glider, When);
		B.Lump(At + Ahead * 72 + FVector(0, 0, 3), FVector(.18, .15, .13), 5, 8, 0, 1, Hex(0xa8b868), Glider, When);
		B.Wings(At + Ahead * 34, Ahead, .98, .36, .50, Hex(0x8fa858), 1);
		B.Wings(At - Ahead * 46, Ahead, .42, .24, .30, Hex(0x8fa858), 1);
	}
	{
		const FVector At = ToWorld(5.6, 4.6, -19), Ahead = FVector(-.9, -.4, 0).GetSafeNormal();
		B.Lump(At, FVector(.62, .34, .15), 6, 10, 0, 1, Hex(0x5a7aa8), Glider, FVector2D(0, 4));
		B.Wings(At, Ahead, 1.7, 1.25, .45, Hex(0x5a7aa8), 4);
		B.Rod(At - Ahead * 55, At - Ahead * 190, .035, .008, 4, Hex(0x4a6a98), Glider);
		for (int32 J = 1; J <= 24; J++) Mesh.UVs[Mesh.UVs.Num() - J] = FVector2D(0, 4);
	}
	// Bubbles rise in strings.
	for (int32 K = 0; K < 8; K++)
	{
		const FVector Vent = Foot(K % 2 ? 1 : -1, B.Rand(3, 6), -1.8 - 3.7 * K);
		for (int32 I = 0; I < 6; I++) B.Lump(Vent + FVector(8 * FMath::Sin(I * 1.3), 8 * FMath::Cos(I * 1.7), 40 + I * B.Rand(38, 80)), FVector(B.Rand(.022, .06)), 3, 6, 0, 1, Hex(0xbff4ff), Bubble, FVector2D(.3, I));
	}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Heavens()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 2389, 0xffc890, 0xe8b0a8);
	// Islands all around, the nearer ones with a temple or trees.
	for (int32 I = 0; I < 17; I++)
	{
		const double A = (I + B.Rand(.25, .75)) / 17 * UE_DOUBLE_TWO_PI, R = B.Rand(36, 62), X = FMath::Sin(A) * R, Z = -FMath::Cos(A) * R;
		if (FMath::Abs(X) < 12 && Z < 0) continue;
		const double Y = B.Rand(-3, 11), W = B.Rand(3, 6.5), Mist = .28 + .40 * (R - 36) / 26;
		const FVector Top = ToWorld(X, Y, Z);
		B.Island(Top, W, W * B.Rand(1, 1.6), Mist);
		B.Far = float(Mist);
		if (I % 3 == 0)
		{
			// A round temple with a golden dome.
			const double High = Y + .16 * W, T = W * .36;
			B.Turned(ToWorld(X, High - .3, Z), { { T * 1.5, 0 }, { T * 1.5, .5 }, { T * 1.32, .5 }, { T * 1.32, .8 }, { 0, .8 } }, 18, Hex(0xf4e4d8), Marble);
			for (int32 J = 0; J < 9; J++) { const double C = J * .698; B.Rod(ToWorld(X + FMath::Cos(C) * T, High + .5, Z + FMath::Sin(C) * T), ToWorld(X + FMath::Cos(C) * T, High + .5 + T * 1.5, Z + FMath::Sin(C) * T), .13 * T, .11 * T, 8, Hex(0xf4e4d8), Marble); }
			B.Turned(ToWorld(X, High + .5 + T * 1.5, Z), { { T * 1.2, 0 }, { T * 1.2, T * .22 }, { T * 1.0, T * .24 } }, 18, Hex(0xf4e4d8), Marble);
			B.Turned(ToWorld(X, High + .5 + T * 1.74, Z), { { T, 0 }, { T * .93, T * .36 }, { T * .70, T * .68 }, { T * .38, T * .90 }, { T * .08, T * .98 }, { T * .05, T * 1.3 }, { 0, T * 1.35 } }, 18, Hex(0xffc85a), Gold);
		}
		else for (int32 J = 0; J < 2; J++) B.Blossom(Top + FVector(B.Rand(-.5, .5) * W, B.Rand(-.5, .5) * W, .10 * W) * 100, B.Rand(1.8, 3), Hex(J % 2 ? 0xff9fc0 : 0xffc2d4));
		if (I % 2) { const FVector Out(-Top.GetSafeNormal2D()); B.Waterfall(Top + Out * W * 92, Out, W * .24, W * 2.4); }
	}
	B.Far = 0;
	for (int32 I = 0; I < 16; I++)
	{
		const double A = (I + B.Rand()) / 16 * UE_DOUBLE_TWO_PI, R = B.Rand(34, 66);
		B.Puff(ToWorld(FMath::Sin(A) * R, B.Rand(-4, -1.2), -FMath::Cos(A) * R), B.Rand(3, 6.5), .10 + .35 * (R - 34) / 32);
	}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Temple()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 77, 0xffc890, 0xe8b0a8);
	B.Shade = .66f; B.Bright = .46f; // Light also bounces off the clouds and the paving.
	const FLinearColor White = Hex(0xf0dfd4), Pale = Hex(0xe2ccc4);
	for (const double S : { -1., 1. })
	{
		auto Block = [&](double X0, double X1, double Y0, double Y1, double Z0, double Z1, const FLinearColor& Tint, uint8 Stuff) { B.Box(FMath::Min(S * X0, S * X1), FMath::Max(S * X0, S * X1), Y0, Y1, Z0, Z1, Tint, Stuff); };
		auto Strip = [&](double X0, double X1, double Y0, double Y1, double Z0, double Z1, int32 Which, const FLinearColor& Tint) { B.Band(FMath::Min(S * X0, S * X1), FMath::Max(S * X0, S * X1), Y0, Y1, Z0, Z1, Which, Tint); };
		for (int32 I = 0; I < 6; I++)
		{
			const double Z1 = -5 * I, Z0 = Z1 - 5;
			// Two steps up from the way, then the edge of the terrace, which is thick and carved outside.
			Block(3.0, 5.4, Ground - .1, Ground + .14, Z0, Z1, Pale, Marble);
			Block(3.3, 5.4, Ground + .14, Ground + .28, Z0, Z1, White, Marble);
			Strip(5.2, 5.5, Ground - 1.1, Ground + .28, Z0, Z1, 3, Pale * .9f);
		}
		// Columns carry a beam with a meander, then a ledge with small blocks below it. One stretch of it has fallen.
		const double Base = Ground + .28, Tall = 4.6, Over = Base + .28 + Tall + .12;
		for (int32 I = 0; I < 8; I++)
		{
			const double Z = -1.9 - 3.75 * I;
			const bool bFallen = S < 0 ? I == 5 : I == 2;
			B.Column(S * 4.45, Z, Base, bFallen ? 1.9 : Tall, .30, White * B.Rand(.93, 1.05), !bFallen);
			if (bFallen)
			{
				// Its drums lie beside it, with grass between them.
				for (int32 J = 0; J < 2; J++) B.Rod(ToWorld(S * 3.75, Base + .27, Z - .7 - J * .95), ToWorld(S * 3.95, Base + .27, Z - 1.35 - J * .95), .27, .26, 16, White * .9f, Marble);
				for (int32 J = 0; J < 4; J++) B.Lump(ToWorld(S * B.Rand(3.6, 5), Base + .03, Z + B.Rand(-1.6, .8)), FVector(.22, .22, .10), 4, 9, .6, 3, Hex(0x7fae52), Grass);
			}
			else
			{
				// A garland between this column and the next.
				const bool bNext = I < 7 && !(S < 0 ? I + 1 == 5 : I + 1 == 2);
				if (bNext)
				{
					auto Hang = [&](double U) { return ToWorld(S * 4.08, Over - .42 - .62 * (1 - FMath::Square(2 * U - 1)), Z - 3.75 * U); };
					TArray<FVector> Line; TArray<double> Thick;
					for (int32 J = 0; J <= 10; J++) { Line.Add(Hang(J / 10.)); Thick.Add(J % 2 ? .13 : .085); }
					B.Tube(Line, Thick, 6, Hex(0x6fa04a), Leaf, .5, FVector2D(.1, 1));
					for (int32 J = 0; J < 4; J++) B.Lump(Hang((J + .5) / 4) + FVector(0, -S * 5, 2), FVector(.15, .13, .13), 3, 6, .2, 3, Hex(J % 2 ? 0xffd0dc : 0xff8fb8), Leaf, FVector2D(.1, J));
				}
			}
		}
		const double Gap0 = S < 0 ? -22.4 : -11.2, Gap1 = Gap0 + 4.9;
		const double Runs[2][2] = { { Gap1, 0 }, { -30, Gap0 } };
		for (const auto& Run : Runs)
		{
			Strip(4.12, 4.78, Over, Over + .42, Run[0], Run[1], 0, White);
			Strip(4.16, 4.74, Over + .42, Over + .84, Run[0], Run[1], 2, White);
			Block(4.02, 4.88, Over + .39, Over + .45, Run[0], Run[1], Hex(0xffc85a), Gold);
			Block(3.86, 5.04, Over + .98, Over + 1.14, Run[0], Run[1], White, Marble);
			for (double Z = Run[1] - .2; Z > Run[0] + .1; Z -= .5) Block(3.94, 4.96, Over + .84, Over + .98, Z - .11, Z + .11, White, Marble);
		}
		// Bowls of fire on stands of gold, and trees in urns between them.
		for (int32 I = 0; I < 4; I++)
		{
			const double Z = -3.78 - 7.5 * I - (S > 0 ? 3.75 : 0);
			const FVector At = ToWorld(S * 3.62, Base, Z);
			B.Turned(At, { { .23, 0 }, { .23, .06 }, { .08, .13 }, { .055, .52 }, { .08, .62 }, { .055, .76 }, { .30, 1.04 }, { .36, 1.18 }, { 0, 1.10 } }, 12, Hex(0xffc85a), Gold);
			for (int32 J = 0; J < 3; J++)
			{
				const double A = J * 2.6, Out = J ? 13 : 0, H = J ? B.Rand(.28, .42) : .62;
				B.Turned(At + FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, 108), { { .03, 0 }, { .085, H * .16 }, { .095, H * .32 }, { .055, H * .62 }, { 0, H } }, 7, Hex(J % 2 ? 0xffa040 : 0xffd878), Light, .5, J * 1.3);
			}
			const double Tz = Z - 3.75 * .5 - 1.9;
			const FVector Urn = ToWorld(S * 3.68, Base, Tz);
			B.Turned(Urn, { { .16, 0 }, { .16, .05 }, { .08, .11 }, { .25, .34 }, { .27, .48 }, { .21, .58 }, { .28, .65 }, { 0, .60 } }, 12, White, Marble);
			B.Turned(Urn, { { .255, .335 }, { .287, .42 }, { .275, .475 } }, 12, Hex(0xffc85a), Gold);
			if (I % 2) for (int32 J = 0; J < 5; J++) B.Lump(Urn + FVector(0, 0, 70 + 17 * J), FVector(.21, .21, .15) * (1.15 - .19 * J), 5, 8, .3, 3, Hex(0x5f9048), Leaf);
			else B.Blossom(Urn + FVector(0, 0, 55), 1.25, Hex(0xffa8c6), true);
		}

		// Islands float past, with trees and falling water.
		for (int32 I = 0; I < 4; I++)
		{
			const double X = (I % 2 ? 11 : 17) + B.Rand(-1, 1.5), Y = (I % 2 ? -1.6 : 2.6) + B.Rand(-1, 1.2), Z = -3.75 - 7.5 * I, W = B.Rand(1.9, 3);
			const FVector Top = ToWorld(S * X, Y, Z);
			B.Island(Top, W, W * B.Rand(1.2, 1.7), .10);
			B.Far = .08f;
			for (int32 J = 0; J < 2; J++) B.Blossom(Top + FVector(B.Rand(-.5, .5) * W, B.Rand(-.5, .5) * W, .11 * W) * 100, B.Rand(1.5, 2.6), Hex(J == 1 ? 0xff9fc0 : 0xffc2d4));
			if (I % 2 == 0) B.Column(S * X, Z + .4 * W, Y + .1 * W, B.Rand(1.6, 2.6), .20, White, false);
			else B.Waterfall(Top + FVector(-.3, -S, 0).GetSafeNormal() * W * 90, FVector(-.3, -S, 0).GetSafeNormal(), .8, 7);
			B.Far = 0;
		}
		for (int32 I = 0; I < 3; I++) B.Puff(ToWorld(S * B.Rand(8.5, 22), B.Rand(-2.5, -1.3), -4 - 10 * I), B.Rand(1.8, 3.2), .05);
	}

	// Two gates over the way, each with a gilded crown and long banners.
	for (int32 K = 0; K < 2; K++)
	{
		const double Z = -7.5 - 15 * K, High = Ground + 7.1 + .5 * K;
		for (const double S : { -1., 1. })
		{
			B.Box(S * 5.05 - .62, S * 5.05 + .62, Ground - .8, High - 1.6, Z - .55, Z + .55, White, Marble);
			B.Band(S * 5.05 - .72, S * 5.05 + .72, High - 1.75, High - 1.35, Z - .65, Z + .65, 1, White);
			B.Box(S * 5.05 - .72, S * 5.05 + .72, Ground + .2, Ground + .62, Z - .65, Z + .65, White, Marble);
			// A banner that moves in the wind.
			const double X = S * 5.05, Top = High - 1.95;
			const FLinearColor Dye = Hex(K ? 0x2f6fc8 : 0xc83a5a);
			B.Skin(10, 4, false, false, Dye, Cloth, [&](int32 I, int32 J) { const double U = I / 10.; return ToWorld(X + (J / 4. - .5) * .74, Top - 2.7 * U - (I == 10 ? .30 * (1 - FMath::Abs(J / 2. - 1)) : 0), Z + .72 + .05 * FMath::Sin(U * 6 + J)); }, [&](int32 I, int32 J) { return FVector2D(I / 10., J / 4.); });
			B.Rod(ToWorld(X - .48, Top + .03, Z + .72), ToWorld(X + .48, Top + .03, Z + .72), .035, .035, 8, Hex(0xffc85a), Gold);
		}
		// The arch between them, of wedge-shaped stones, each a little apart from the next.
		constexpr int32 Stones = 17;
		for (int32 I = 0; I < Stones; I++)
		{
			auto Of = [&](double T, double R) { const double A = UE_DOUBLE_PI * T; return FVector2D(-FMath::Cos(A) * (4.42 + R), High - 1.4 + FMath::Sin(A) * (2.1 + R)); };
			const double T0 = (I + .03) / Stones, T1 = (I + .97) / Stones, Deep = I == Stones / 2 ? .66 : .54, Out = I == Stones / 2 ? .95 : .72;
			const FVector2D A = Of(T0, 0), C = Of(T1, 0), D = Of(T1, Out), E = Of(T0, Out), M = (A + C + D + E) / 4;
			const FVector In = ToWorld(M.X, M.Y, Z);
			const FLinearColor Tint = White * (I == Stones / 2 ? 1.1f : I % 2 ? 1.f : .90f);
			const uint8 Stuff = Marble;
			B.Panel(ToWorld(A.X, A.Y, Z + Deep), ToWorld(C.X, C.Y, Z + Deep), ToWorld(D.X, D.Y, Z + Deep), ToWorld(E.X, E.Y, Z + Deep), In, Tint, Stuff);
			B.Panel(ToWorld(A.X, A.Y, Z + Deep), ToWorld(C.X, C.Y, Z + Deep), ToWorld(C.X, C.Y, Z - Deep), ToWorld(A.X, A.Y, Z - Deep), In, Tint, Stuff);
			B.Panel(ToWorld(E.X, E.Y, Z + Deep), ToWorld(D.X, D.Y, Z + Deep), ToWorld(D.X, D.Y, Z - Deep), ToWorld(E.X, E.Y, Z - Deep), In, Tint, Stuff);
		}
		B.Lump(ToWorld(0, High + 1.12, Z + .66), FVector(.10, .27, .27), 7, 14, 0, 1, Hex(0xffc85a), Gold);
		// A sun in rings of gold stands on top.
		const FVector Crown = ToWorld(0, High + 2.35, Z);
		auto Ring = [&](double R, double Thick, uint8 Stuff, uint32 Color)
		{
			TArray<FVector> Line; TArray<double> Thicks;
			for (int32 I = 0; I <= 24; I++) { const double A = UE_DOUBLE_TWO_PI * I / 24; Line.Add(Crown + FVector(0, FMath::Cos(A), FMath::Sin(A)) * R * 100); Thicks.Add(Thick); }
			B.Tube(Line, Thicks, 6, Hex(Color), Stuff);
		};
		Ring(.80, .055, Gold, 0xffc85a);
		Ring(.52, .030, Light, 0xffe0a0);
		B.Lump(Crown, FVector(.24, .30, .30), 8, 14, 0, 1, Hex(0xffc85a), Gold);
		for (int32 I = 0; I < 12; I++) { const double A = I * UE_DOUBLE_TWO_PI / 12; const FVector Way(0, FMath::Cos(A), FMath::Sin(A)); B.Rod(Crown + Way * 84, Crown + Way * (I % 2 ? 112 : 136), .055, 0, 6, Hex(0xffc85a), Gold); }
	}
	// Petals fall, and doves fly in small flocks.
	B.Specks(170, .05, .035, .035, .075, 0xffb0cc, 0xffe0ea);
	for (int32 K = 0; K < 3; K++)
	{
		const FVector Middle = ToWorld((K % 2 ? 1 : -1) * (2.4 + 2.6 * K), 3.4 + 1.2 * K, -5 - 9.5 * K), Ahead = FVector(.35, K % 2 ? -.9 : .9, .12).GetSafeNormal();
		for (int32 I = 0; I < 5; I++)
		{
			const FVector At = Middle + FVector(B.Rand(-130, 130), B.Rand(-110, 110), B.Rand(-50, 50));
			const double When = K * 2 + I * .37;
			B.Lump(At, FVector(.07, .15, .055), 3, 6, 0, 1, Hex(0xfff4ec), Glider, FVector2D(0, When));
			B.Wings(At, Ahead, .36, .17, .12, Hex(0xfff4ec), When);
		}
	}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Relics()
{
	FJiggaMesh Mesh;
	FNature B(Mesh, 77, 0xff8a52, 0x7a2f78);
	const FLinearColor Glass = Hex(0x2b1b5c), Iron = Hex(0x3a2870), Stone = Hex(0x44286a);
	const uint32 Gems[] = { 0x36c8f0, 0xc84ae0, 0x7a4cf0, 0xff5a9a };
	auto Boulder = [&](const FVector& At, const FVector& Radii) { B.Lump(At, Radii, 6, 9, .9, 1.7, Stone * B.Rand(.8, 1.2), Plain); };
	auto Cluster = [&](const FVector& Foot, double S, int32 Count, double Tall, uint32 Color)
	{
		for (int32 J = 0; J < Count; J++)
		{
			const double A = J * 2.4 + B.Rand(), Out = J ? 16 + 6. * J : 0, High = Tall * (J ? B.Rand(.35, .75) : 1);
			const FVector From = Foot + FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, -10);
			// Lean outward only, so that nothing hangs over the way.
			const FVector Lean(FMath::Cos(A) * High * 26, S * (.2 + FMath::Abs(FMath::Sin(A))) * High * 26, High * 100);
			B.Shard(From, From + Lean, .07 + .075 * High, Hex(Color) * B.Rand(.85, 1.15), Crystal);
		}
	};

	// Standing stones lean away on both sides, each with a smaller one behind it and crystals at its foot.
	for (const double S : { -1., 1. })
		for (int32 I = 0; I < 8; I++)
		{
			const double Z = -1.9 - I * 3.75, Tall = 5.2 + 1.5 * FMath::Cos(I * UE_DOUBLE_TWO_PI / 4), X = 3.7 + .45 * FMath::Sin(I * UE_DOUBLE_TWO_PI / 8), Lean = .36 * Tall;
			const FVector Foot = ToWorld(S * X, Ground - .1, Z);
			B.Obelisk(Foot, ToWorld(S * (X + Lean), Ground + Tall, Z), .84, .62, Glass);
			B.Obelisk(ToWorld(S * (X + 1.25), Ground - .1, Z - .9), ToWorld(S * (X + 1.25 + Lean * .7), Ground + Tall * .66, Z - .9), .46, .40, Glass * .9f);
			// A foot of cut stone, with a line of light around it.
			B.Box(S * X - .62, S * X + .62, Ground - .1, Ground + .20, Z - .52, Z + .52, Iron, Metal);
			B.Box(S * X - .64, S * X + .64, Ground + .08, Ground + .11, Z - .54, Z + .54, Hex(I % 2 ? 0xd24ec3 : 0x38c6e8), Light);
			const double Fx = X + (I % 2 ? .7 : 1.0), Fz = Z - 1.75;
			Boulder(ToWorld(S * (Fx + .3), Ground + .05, Fz), FVector(.62, .58, .36));
			Cluster(ToWorld(S * Fx, Ground + .15, Fz), S, I % 2 ? 5 : 4, I % 2 ? 1.7 : 1.1, Gems[(I + (S > 0)) % 4]);
		}

	// Rocks and tall crystals on the plain.
	for (int32 I = 0; I < 20; I++)
	{
		const double S = I % 2 ? 1 : -1, Out = 8.5 + 17 * B.Rand(), Wide = B.Rand(.7, 1.6) * (Out > 15 ? 1.8 : 1);
		const FVector Foot = ToWorld(S * Out, Ground, -Stretch * (I + B.Rand()) / 20);
		B.Far = .06f;
		Boulder(Foot + FVector(0, 0, Wide * 15), FVector(Wide, Wide * B.Rand(.8, 1.1), Wide * B.Rand(.5, 1.1)));
		if (I % 4 < 2) Cluster(Foot + FVector(-Wide * 60, 0, 20), S, 3, B.Rand(1.8, 3.6), Gems[I % 3]);
	}
	B.Far = 0;

	// Islands of rock hang in the air, with crystals above and below. Their second texture coordinate keeps them still.
	for (int32 I = 0; I < 6; I++)
	{
		const double S = I % 2 ? 1 : -1, Size = B.Rand(.7, 1.5);
		const FVector At = ToWorld(S * B.Rand(8.5, 17), B.Rand(3, 8.5), -5. * I - 2);
		B.Far = .10f;
		B.Skin(5, 10, true, false, Stone * 1.2f, Plain, [&](int32 J, int32 K)
		{
			const double A = UE_DOUBLE_TWO_PI * K / 10, U = J / 5., Rough = 1 + .6 * FMath::PerlinNoise3D(FVector(FMath::Cos(A) * 2, FMath::Sin(A) * 2, U * 4 + I * 7.3));
			const double R = J ? Size * FMath::Pow(1 - (J - 1) / 4., .8) * Rough : 0;
			return At + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, J ? -1.35 * Size * (J - 1) / 4. * Rough : .16 * Size) * 100;
		}, [](int32, int32) { return None; });
		Cluster(At + FVector(0, 0, 14), S, 4, 1.1 * Size, Gems[I % 4]);
		B.Far = 0;
	}

	// Gates over the way: a frame of iron, a line of light inside it, and a stone set at each corner.
	for (int32 K = 0; K < 2; K++)
	{
		const double W = K ? 5.6 : 6.2, H = K ? 7.6 : 8.8, Z = -7.6 - K * 15, Thick = .30;
		const FVector2D Path[6] = { { -W, Ground }, { -W * 1.12, H * .45 }, { -W * .52, H }, { W * .52, H }, { W * 1.12, H * .45 }, { W, Ground } };
		for (int32 I = 0; I < 5; I++)
		{
			auto At = [&](int32 J, double Scale, double Off) { return ToWorld(Path[J].X * Scale, H * .3 + (Path[J].Y - H * .3) * Scale, Z + Off); };
			B.Rod(At(I, 1, 0), At(I + 1, 1, 0), Thick, Thick, 6, Iron, Metal, false);
			B.Rod(At(I, 1.10, -.5), At(I + 1, 1.10, -.5), .12, .12, 5, Iron * .8f, Metal, false);
			B.Rod(At(I, .945, .1), At(I + 1, .945, .1), .035, .035, 5, Hex(I == 2 ? 0xff8f5a : 0x9a5cff), Light);
			if (I) 
			{
				B.Lump(At(I, 1, 0), FVector(.50, .50, .50), 4, 6, 0, 1, Iron * 1.3f, Metal);
				B.Shard(At(I, 1, 0) - FVector(0, 0, I == 1 || I == 4 ? 60 : 10), At(I, 1, 0) + FVector(0, 0, I == 1 || I == 4 ? 80 : 150), .26, Hex(Gems[(I + K) % 4]), Crystal);
			}
			// Ribs tie the two frames together.
			for (int32 J = 1; J < 4; J++) B.Rod(FMath::Lerp(At(I, 1, 0), At(I + 1, 1, 0), J / 4.), FMath::Lerp(At(I, 1.10, -.5), At(I + 1, 1.10, -.5), J / 4.), .05, .05, 4, Iron, Metal);
		}
	}

	// Embers rise from the plain.
	B.Specks(240, .028, .028, .03, .08, 0xff9a5a, 0xd070ff);
	return Mesh;
}
