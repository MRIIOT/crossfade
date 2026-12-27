#include "JiggaMeshes.h"
#include "Core/JiggaCore.h"
#include "ProceduralMeshComponent.h"

void FJiggaMesh::Triangle(const FVector& A, const FVector& B, const FVector& C, const FLinearColor& Color)
{
	for (const FVector& P : { A, B, C })
	{
		Triangles.Add(Points.Num());
		Points.Add(P);
		Colors.Add(Color.ToFColor(true));
	}
}

void FJiggaMesh::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& Color)
{
	Triangle(A, B, C, Color);
	Triangle(A, C, D, Color);
}

void FJiggaMesh::Apply(UProceduralMeshComponent* Target, UMaterialInterface* Material) const
{
	Target->CreateMeshSection(0, Points, Triangles, Normals, UVs, Colors, TArray<FProcMeshTangent>(), false);
	Target->SetMaterial(0, Material);
}

FJiggaMesh FJiggaMesh::RoundedBox(const FVector& Half, float Radius, int32 Steps)
{
	FJiggaMesh Mesh;
	const FVector Inner = Half - FVector(Radius);
	for (int32 Axis = 0; Axis < 3; Axis++)
		for (const double Side : { -1.0, 1.0 })
		{
			const int32 U = (Axis + 1) % 3, V = (Axis + 2) % 3, First = Mesh.Points.Num();
			// Put most divisions in the rounded edges, where the light turns.
			auto Spread = [&](int32 I, int32 A)
			{
				const int32 N = Steps + 1;
				return I < N ? -Half[A] + Radius * I / Steps : Half[A] - Radius + Radius * (I - N) / Steps;
			};
			const int32 Count = (Steps + 1) * 2;
			for (int32 I = 0; I < Count; I++)
				for (int32 J = 0; J < Count; J++)
				{
					FVector P;
					P[Axis] = Side * Half[Axis];
					P[U] = Spread(I, U);
					P[V] = Spread(J, V);
					const FVector Core(FMath::Clamp(P.X, -Inner.X, Inner.X), FMath::Clamp(P.Y, -Inner.Y, Inner.Y), FMath::Clamp(P.Z, -Inner.Z, Inner.Z));
					const FVector Normal = (P - Core).GetSafeNormal();
					Mesh.Points.Add(Core + Normal * Radius);
					Mesh.Normals.Add(Normal);
				}
			for (int32 I = 0; I + 1 < Count; I++)
				for (int32 J = 0; J + 1 < Count; J++)
				{
					const int32 A = First + I * Count + J, B = A + Count, C = B + 1, D = A + 1;
					if (Side > 0) Mesh.Triangles.Append({ A, C, B, A, D, C });
					else Mesh.Triangles.Append({ A, B, C, A, C, D });
				}
		}
	return Mesh;
}

void FJiggaMesh::AddCylinder(double From, double To, double Radius, const FLinearColor& Color)
{
	constexpr int32 Sides = 20;
	for (int32 I = 0; I < Sides; I++)
	{
		const double A = 2 * PI * I / Sides, B = 2 * PI * (I + 1) / Sides;
		const FVector P(0, FMath::Cos(A) * Radius, FMath::Sin(A) * Radius), Q(0, FMath::Cos(B) * Radius, FMath::Sin(B) * Radius);
		// A little baked shading keeps the grip readable without lights.
		const FLinearColor Lit = Color * (0.72f + 0.55f * FMath::Max(0.0, FMath::Sin((A + B) / 2)));
		const FVector X0(From, 0, 0), X1(To, 0, 0);
		Quad(X0 + P, X1 + P, X1 + Q, X0 + Q, Lit);
		Triangle(X1, X1 + Q, X1 + P, Lit);
		Triangle(X0, X0 + P, X0 + Q, Lit);
	}
}

FJiggaMesh FJiggaMesh::Card(float W, float H)
{
	FJiggaMesh Mesh;
	Mesh.Points = { FVector(0, -W, -H), FVector(0, W, -H), FVector(0, W, H), FVector(0, -W, H) };
	Mesh.UVs = { FVector2D(0, 1), FVector2D(1, 1), FVector2D(1, 0), FVector2D(0, 0) };
	Mesh.Triangles = { 0, 1, 2, 0, 2, 3 };
	return Mesh;
}

FJiggaMesh FJiggaMesh::Brackets()
{
	// Four corners mark where the cube will meet the beat.
	FJiggaMesh Mesh;
	const double T = 0.0035, Outer = jigga::CubeSize / 2 + 0.025, Inner = Outer - 0.08;
	for (const double X : { -1.0, 1.0 })
		for (const double Y : { -1.0, 1.0 })
		{
			auto Bar = [&](double X0, double Y0, double X1, double Y1)
			{
				Mesh.Quad(ToWorld(X0, Y0, 0), ToWorld(X1, Y0, 0), ToWorld(X1, Y1, 0), ToWorld(X0, Y1, 0));
			};
			Bar(X * Inner, Y * Outer - T, X * Outer, Y * Outer + T);
			Bar(X * Outer - T, Y * Inner, X * Outer + T, Y * Outer);
		}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Mark()
{
	FJiggaMesh Mesh = Card(46, 46);
	for (FVector& P : Mesh.Points) P.X = -51.5;
	return Mesh;
}

FJiggaMesh FJiggaMesh::Bomb()
{
	FJiggaMesh Mesh;
	constexpr int32 Rings = 7, Sides = 12;
	auto At = [](int32 R, int32 S, double Radius)
	{
		const double Up = PI * R / Rings - PI / 2, Turn = 2 * PI * S / Sides;
		return FVector(FMath::Cos(Up) * FMath::Cos(Turn), FMath::Cos(Up) * FMath::Sin(Turn), FMath::Sin(Up)) * Radius;
	};
	for (int32 R = 0; R < Rings; R++)
		for (int32 S = 0; S < Sides; S++)
			Mesh.Quad(At(R, S, 8), At(R, S + 1, 8), At(R + 1, S + 1, 8), At(R + 1, S, 8), Hex((R + S) % 2 ? 0x1d0f2b : 0x34133a));
	// Spikes along the axes and corners of a cube.
	for (int32 X = -1; X <= 1; X++)
		for (int32 Y = -1; Y <= 1; Y++)
			for (int32 Z = -1; Z <= 1; Z++)
			{
				if (FMath::Abs(X) + FMath::Abs(Y) + FMath::Abs(Z) == 2 || !(X || Y || Z)) continue;
				const FVector Out = FVector(X, Y, Z).GetSafeNormal();
				FVector Side, Up;
				Out.FindBestAxisVectors(Side, Up);
				for (int32 I = 0; I < 4; I++)
				{
					auto Foot = [&](int32 J) { const double A = PI / 2 * J; return Out * 7.2 + (Side * FMath::Cos(A) + Up * FMath::Sin(A)) * 2.4; };
					Mesh.Triangle(Foot(I), Foot(I + 1), Out * 13.5, Hex(I % 2 ? 0xff2d4d : 0xff7a5c));
				}
			}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Sky()
{
	FJiggaMesh Mesh;
	constexpr int32 Rings = 24, Sides = 48;
	for (int32 R = 0; R <= Rings; R++)
		for (int32 S = 0; S <= Sides; S++)
		{
			const double Up = PI * R / Rings - PI / 2, Turn = 2 * PI * S / Sides;
			Mesh.Points.Add(FVector(FMath::Cos(Up) * FMath::Cos(Turn), FMath::Cos(Up) * FMath::Sin(Turn), FMath::Sin(Up)) * 11000);
		}
	for (int32 R = 0; R < Rings; R++)
		for (int32 S = 0; S < Sides; S++)
		{
			const int32 A = R * (Sides + 1) + S, B = A + 1, C = B + Sides + 1, D = A + Sides + 1;
			Mesh.Triangles.Append({ A, B, C, A, C, D });
		}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Floor()
{
	FJiggaMesh Mesh;
	// Divide the length so that positions interpolate precisely nearby.
	const double Stops[] = { 35, 6, 2, 0, -2, -5, -10, -20, -45, -95 };
	for (int32 I = 0; I + 1 < UE_ARRAY_COUNT(Stops); I++)
		Mesh.Quad(ToWorld(-90, -1.52, Stops[I]), ToWorld(90, -1.52, Stops[I]), ToWorld(90, -1.52, Stops[I + 1]), ToWorld(-90, -1.52, Stops[I + 1]));
	return Mesh;
}

FJiggaMesh FJiggaMesh::Scenery(int32 World)
{
	FJiggaMesh Mesh;
	FRandomStream Random(2389);
	auto Rand = [&]() { return Random.FRand(); };
	// The planet lights everything from behind, and the sky fills in from above.
	const FVector Sun = FVector(1, 0, 0.16).GetSafeNormal();
	const FLinearColor Warm = Hex(World == 2 ? 0x74e8c8 : World ? 0x8a5cc8 : 0xff8a52), Haze = Hex(World == 2 ? 0x1c5570 : World ? 0x3a2360 : 0x7a2f78);
	auto Face = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& Inside, const FLinearColor& Tint, float Far = 0, float Shine = 1, float Kind = 1)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (FVector::DotProduct(N, A - Inside) < 0) N = -N;
		const float Front = FMath::Max(0.0, FVector::DotProduct(N, Sun)), Top = 0.5f + 0.5f * N.Z;
		// Faces seen at a slant catch a thin edge of light.
		const float Rim = FMath::Pow(1 - FMath::Abs(float(FVector::DotProduct(N, ((A + B + C) / 3).GetSafeNormal()))), 3.f);
		FLinearColor Lit = Tint * (0.45f + 0.75f * Top) + Warm * (Shine * (0.55f * Front + 0.16f * Rim));
		Lit = FMath::Lerp(Lit, Haze, Far);
		Lit.A = Kind; // 1 is metal, and half is rock
		Mesh.Triangle(A, B, C, Lit);
	};
	// Lamps are marked by having no alpha.
	auto Lamp = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Color) { FLinearColor L = Hex(Color); L.A = 0; Mesh.Quad(A, B, C, D, L); };

	// A building. Its back can't be seen.
	auto Building = [&](double X, double Wide, double Height, double Z, double Deep, const FLinearColor& Tint, float Far = 0)
	{
		auto At = [&](double Sx, double Y, double Sz) { return ToWorld(X + Sx * Wide / 2, Y, Z + Sz * Deep / 2); };
		const FVector Inside = ToWorld(X, Height / 2, Z);
		const double Low = -1.6, High = Low + Height, In = X > 0 ? -1 : 1;
		auto Side = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D) { Face(A, B, C, Inside, Tint, Far, .35f, .5f); Face(A, C, D, Inside, Tint, Far, .35f, .5f); };
		Side(At(-1, Low, 1), At(1, Low, 1), At(1, High, 1), At(-1, High, 1));
		Side(At(In, Low, 1), At(In, Low, -1), At(In, High, -1), At(In, High, 1));
		if (High < 4) Side(At(-1, High, 1), At(1, High, 1), At(1, High, -1), At(-1, High, -1));
	};
	// The rest of the city, all around.
	for (int32 I = 0; I < 190 && World == 1; I++)
	{
		const double A = (I + Rand()) / 190 * UE_DOUBLE_TWO_PI - UE_DOUBLE_PI, Out = 40 + 36 * Rand(), X = FMath::Sin(A) * Out, Z = -FMath::Cos(A) * Out;
		if (FMath::Abs(X) < 9) continue;
		const double Tall = (6 + 20 * Rand() * Rand()) * FMath::Min(1., .45 + FMath::Abs(A));
		if (Z < 0) Building(X, 4 + 5 * Rand(), Tall, Z, 5, Hex(I % 3 ? 0x141a3c : 0x251a48) * (.8f + .5f * Rand()), .10f + .30f * (Out - 40) / 36);
	}

	// Three ranges of faceted mountains, all around the player. The further, the hazier.
	const double Radii[] = { 66, 48, 34 };
	const uint32 Tints[2][3] = { { 0x6d2f7c, 0x47206c, 0x2a1658 }, { 0x3f86a0, 0x2a6684, 0x1a4a68 } };
	for (int32 I = 0; I < 3 && World != 1; I++)
	{
		const int32 N = 150 - I * 22;
		const FLinearColor Tint = Hex(Tints[World == 2][I]);
		const float Far = 0.42f - I * 0.13f;
		constexpr int32 Tiers = 4;
		TArray<FVector> Ridge;
		for (int32 J = 0; J < N; J++)
		{
			const double A = double(J) / N * PI * 2 - PI, Rise = FMath::Min(0.6, FMath::Abs(A));
			// Tall peaks stand between lower shoulders.
			const double Peak = J % 3 == 0 ? 0.30 + Rand() * 0.34 : 0.10 + Rand() * 0.22;
			const double Height = (Rise * Peak + Rand() * 0.04 - I * 0.034 - 0.01) * Radii[I];
			for (int32 T = 0; T < Tiers; T++)
			{
				const double Down = double(T) / (Tiers - 1), Turn = A + (T ? (Rand() - 0.5) * 2.6 / N : 0), R = Radii[I] * (1.04 - 0.30 * Down + (Rand() - 0.5) * 0.07);
				Ridge.Add(ToWorld(FMath::Sin(Turn) * R, T == Tiers - 1 ? -4 : FMath::Lerp(Height, -2.0, FMath::Pow(Down, 0.8)), -FMath::Cos(Turn) * R));
			}
		}
		for (int32 J = 0; J < N; J++)
			for (int32 T = 0; T + 1 < Tiers; T++)
			{
				const FVector* P = &Ridge[J * Tiers + T];
				const FVector* Q = &Ridge[(J + 1) % N * Tiers + T];
				const FVector Inside = (P[0] + Q[0]) * 0.75 - FVector(0, 0, 3000);
				const float Mist = FMath::Min(0.8f, Far + 0.12f * T);
				const FLinearColor Rock = Tint * (0.8f + 0.4f * Rand());
				Face(P[0], P[1], Q[0], Inside, Rock, Mist, 1, .5f);
				Face(P[1], Q[0], Q[1], Inside, Rock * 0.85f, Mist, 1, .5f);
			}
	}

	// Stars, leaving the planet clear.
	for (int32 I = 0; I < (World == 1 ? 700 : 3600); I++)
	{
		const double A = Rand() * PI * 2 - PI, H = Rand() * 1.53 - 0.3;
		if (FMath::Cos(A) > 0 && FMath::Sqrt(FMath::Square(FMath::Tan(A)) + FMath::Square(FMath::Tan(H) - 0.106)) < 0.255) continue;
		const double Level = 0.18 + FMath::Pow(Rand(), 4.0) * 0.75;
		const FVector At = ToWorld(86 * FMath::Sin(A) * FMath::Cos(H), 86 * FMath::Sin(H), -86 * FMath::Cos(A) * FMath::Cos(H));
		const FVector Right = FVector::CrossProduct(FVector::UpVector, At).GetSafeNormal() * 9, Up = FVector::CrossProduct(At, Right).GetSafeNormal() * 9;
		Mesh.Quad(At - Right, At - Up, At + Right, At + Up, FLinearColor(Level * 0.8, Level * 0.75, Level));
	}
	return Mesh;
}

FJiggaMesh FJiggaMesh::Roadside(int32 World)
{
	FJiggaMesh Mesh;
	FRandomStream Random(77);
	auto Rand = [&]() { return Random.FRand(); };
	// The planet lights everything from behind, and the sky fills in from above.
	const FVector Sun = FVector(1, 0, 0.16).GetSafeNormal();
	const FLinearColor Warm = Hex(World == 2 ? 0x74e8c8 : World ? 0x8a5cc8 : 0xff8a52), Haze = Hex(World == 2 ? 0x1c5570 : World ? 0x3a2360 : 0x7a2f78);
	auto Face = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& Inside, const FLinearColor& Tint, float Far = 0, float Shine = 1, float Kind = 1)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (FVector::DotProduct(N, A - Inside) < 0) N = -N;
		const float Front = FMath::Max(0.0, FVector::DotProduct(N, Sun)), Top = 0.5f + 0.5f * N.Z;
		// Faces seen at a slant catch a thin edge of light.
		const float Rim = FMath::Pow(1 - FMath::Abs(float(FVector::DotProduct(N, ((A + B + C) / 3).GetSafeNormal()))), 3.f);
		FLinearColor Lit = Tint * (0.45f + 0.75f * Top) + Warm * (Shine * (0.55f * Front + 0.16f * Rim));
		Lit = FMath::Lerp(Lit, Haze, Far);
		Lit.A = Kind; // 1 is metal, and half is rock
		Mesh.Triangle(A, B, C, Lit);
	};
	// Lamps are marked by having no alpha.
	auto Lamp = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Color) { FLinearColor L = Hex(Color); L.A = 0; Mesh.Quad(A, B, C, D, L); };

	// A solid beam with cut corners between two points. Wide is across, Deep is along the track.
	auto Beam = [&](const FVector& From, const FVector& To, double Wide, double Deep, const FLinearColor& Tint, double Taper = 1)
	{
		const FVector Along = (To - From).GetSafeNormal(), Side = FVector::CrossProduct(Along, FVector::ForwardVector).GetSafeNormal();
		const FVector2D Shape[8] = { { -1, -.5 }, { -.6, -1 }, { .6, -1 }, { 1, -.5 }, { 1, .5 }, { .6, 1 }, { -.6, 1 }, { -1, .5 } };
		auto At = [&](const FVector& Middle, int32 I, double Scale) { return Middle + (Side * Shape[I % 8].X * Wide + FVector::ForwardVector * Shape[I % 8].Y * Deep) * (50 * Scale); };
		const FVector Inside = (From + To) / 2;
		// Ice, not metal.
		const float Kind = World == 2 ? .5f : 1, Shine = World == 2 ? .6f : 1;
		for (int32 I = 0; I < 8; I++)
		{
			Face(At(From, I, 1), At(From, I + 1, 1), At(To, I + 1, Taper), Inside, Tint, 0, Shine, Kind);
			Face(At(From, I, 1), At(To, I + 1, Taper), At(To, I, Taper), Inside, Tint, 0, Shine, Kind);
			Face(At(To, I, Taper), At(To, I + 1, Taper), To, Inside, Tint);
		}
	};
	// A strip of light on the side of a beam that faces the player.
	auto Seam = [&](const FVector& From, const FVector& To, double Off, double Wide, double Deep, uint32 Color)
	{
		const FVector Along = (To - From).GetSafeNormal(), Side = FVector::CrossProduct(Along, FVector::ForwardVector).GetSafeNormal();
		const FVector Out = Side * Off * 100 - FVector(Deep * 50 + 1, 0, 0), Half = Side * Wide * 50;
		Lamp(From + Out - Half, From + Out + Half, To + Out + Half, To + Out - Half, Color);
	};

	if (World == 1)
	{
		// A building. Its back can't be seen.
		auto Building = [&](double X, double Wide, double Height, double Z, double Deep, const FLinearColor& Tint, float Far = 0)
		{
			auto At = [&](double Sx, double Y, double Sz) { return ToWorld(X + Sx * Wide / 2, Y, Z + Sz * Deep / 2); };
			const FVector Inside = ToWorld(X, Height / 2, Z);
			const double Low = -1.6, High = Low + Height, In = X > 0 ? -1 : 1;
			auto Side = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D) { Face(A, B, C, Inside, Tint, Far, .35f, .5f); Face(A, C, D, Inside, Tint, Far, .35f, .5f); };
			Side(At(-1, Low, 1), At(1, Low, 1), At(1, High, 1), At(-1, High, 1));
			Side(At(In, Low, 1), At(In, Low, -1), At(In, High, -1), At(In, High, 1));
			if (High < 4) Side(At(-1, High, 1), At(1, High, 1), At(1, High, -1), At(-1, High, -1));
		};
		const uint32 Signs[] = { 0xff2f86, 0x25d8ff, 0xffc23a, 0x9a5cff, 0x3dff9e };
		for (const double S : { -1.0, 1.0 })
			for (int32 I = 0; I < 6; I++)
			{
				const double Z = -2.5 - I * 5 - (S > 0 ? .9 : 0), Wide = 2.6 + 1.2 * Rand(), Height = 4.5 + 6 * Rand();
				const double Front = 4.0 + .8 * Rand();
				Building(S * (Front + Wide / 2), Wide, Height, Z, 4.1, Hex(I % 2 ? 0x161c44 : 0x2a1c52) * (.9f + .4f * Rand()));
				// Light along the edge of the roof and up the corner.
				const uint32 Color = Signs[Random.RandRange(0, 4)], Other = Signs[Random.RandRange(0, 4)];
				const double Top = Height - 1.6, Near = Z + 2.08;
				Lamp(ToWorld(S * Front, Top - .05, Near), ToWorld(S * (Front + Wide), Top - .05, Near), ToWorld(S * (Front + Wide), Top + .03, Near), ToWorld(S * Front, Top + .03, Near), Color);
				Lamp(ToWorld(S * (Front - .02), -1.6, Near), ToWorld(S * (Front + .06), -1.6, Near), ToWorld(S * (Front + .06), Top, Near), ToWorld(S * (Front - .02), Top, Near), Color);
				// A sign that hangs out over the street: a frame with bars of light inside.
				const double Mid = S * (Front - .42), Low = .6 + 1.2 * Rand(), Tall = 1.5 + .9 * Rand(), At = Near - .7;
				auto Bar = [&](double X0, double X1, double Y0, double Y1, uint32 Shade) { Lamp(ToWorld(Mid + X0, Y0, At), ToWorld(Mid + X1, Y0, At), ToWorld(Mid + X1, Y1, At), ToWorld(Mid + X0, Y1, At), Shade); };
				Bar(-.34, .34, Low, Low + .05, Other); Bar(-.34, .34, Low + Tall, Low + Tall + .05, Other);
				Bar(-.34, -.29, Low, Low + Tall, Other); Bar(.29, .34, Low, Low + Tall, Other);
				for (int32 J = 0; J < 4; J++) { const double Y = Low + Tall * (.14 + .2 * J), Half = .08 + .13 * Rand(); Bar(-Half, Half, Y, Y + Tall * .11, J % 2 ? Color : Other); }
				Beam(ToWorld(S * (Front + .1), Low + Tall * .8, At - .06), ToWorld(Mid, Low + Tall * .8, At - .06), .05, .05, Hex(0x10132c));
				// Taller towers behind.
				Building(S * (9.5 + 4 * Rand()), 3.5 + 2 * Rand(), 10 + 9 * Rand(), Z - 1, 4.4, Hex(I % 2 ? 0x121736 : 0x20184a) * (.8f + .4f * Rand()), .06f);
				Building(S * (17 + 5 * Rand()), 5, 13 + 11 * Rand(), Z + 1, 4.8, Hex(0x141a3e) * (.8f + .4f * Rand()), .14f);
			}
		// Bridges over the street, with lamps hanging below.
		for (int32 K = 0; K < 2; K++)
		{
			const double Z = -7.5 - K * 15, Y = K ? 5.6 : 6.6;
			Beam(ToWorld(-6, Y, Z), ToWorld(6, Y, Z), .5, 1.1, Hex(0x1a1f4a));
			Seam(ToWorld(-5.8, Y, Z), ToWorld(5.8, Y, Z), .16, .06, 1.1, K ? 0x25d8ff : 0xff2f86);
			Seam(ToWorld(-5.8, Y, Z), ToWorld(5.8, Y, Z), -.16, .03, 1.1, 0xffc23a);
			for (int32 J = -3; J <= 3; J++) Seam(ToWorld(J * 1.4, Y - .3, Z), ToWorld(J * 1.4, Y - .75 - .15 * (J & 1), Z), 0, .13, .3, J % 2 ? 0xffc23a : 0xff7a4a);
		}
		return Mesh;
	}
	if (World == 2)
	{
		const FLinearColor Frost = Hex(0x2f7d9c), Deep = Hex(0x1b4c78);
		// Clusters of ice spires lean away from the way.
		for (const double S : { -1.0, 1.0 })
			for (int32 I = 0; I < 10; I++)
			{
				const double Z = -1.5 - I * 3, X = 3.7 + .7 * Rand();
				for (int32 J = 0; J < 4; J++)
				{
					const double Tall = (J ? 1.0 + 1.7 * Rand() : 2.8 + 2.6 * Rand()), Lean = Tall * (J ? .9 * (Rand() - .3) : .22 + .15 * Rand()), Out = X + (J ? .9 * (Rand() - .3) : 0), Along = Z + (J ? 1.6 * (Rand() - .5) : 0);
					const FVector Foot = ToWorld(S * Out, -1.7, Along), Top = ToWorld(S * (Out + Lean), -1.6 + Tall, Along - .5 * (Rand() - .5));
					Beam(Foot, Top, .34 + .11 * Tall, .34 + .11 * Tall, (J % 2 ? Deep : Frost) * (.85f + .4f * Rand()), .06);
				}
				// A glow frozen inside the tallest.
				Seam(ToWorld(S * (X + .05), -1.4, Z), ToWorld(S * (X + .5), .2 + .8 * Rand(), Z), 0, .05, .72, I % 3 == 0 ? 0x9a7bff : 0x4affc0);
			}
		// Arches of ice over the way.
		for (int32 K = 0; K < 2; K++)
		{
			const double W = K ? 5.2 : 6.0, H = K ? 7.0 : 8.4, Z = -7.5 - K * 15;
			FVector Last;
			for (int32 I = 0; I <= 12; I++)
			{
				const double A = UE_DOUBLE_PI * I / 12;
				const FVector Now = ToWorld(-FMath::Cos(A) * W * (1 + .05 * FMath::Sin(I * 2.4)), -1.8 + FMath::Sin(A) * (H + .35 * FMath::Sin(I * 1.7 + K)), Z);
				if (I)
				{
					const double Thick = .95 - .5 * FMath::Sin(A - .13);
					Beam(Last, Now, Thick, Thick * 1.3, Frost * (.8f + .3f * Rand()));
					Seam(Last, Now, 0, .05, Thick * 1.3, I % 4 == 0 ? 0x9a7bff : 0x4affc0);
					// Icicles.
					if (I > 3 && I < 11) for (int32 J = 0; J < 2; J++) { const FVector From = FMath::Lerp(Last, Now, .25 + .5 * J); Beam(From - FVector(0, 0, 10), From - FVector(0, 0, 55 + 70 * Rand()), .16, .16, Hex(0x58b4cc), .05); }
				}
				Last = Now;
			}
		}
	}

	// Leaning towers down both sides.
	const FLinearColor Metal = Hex(0x2b1b5c);
	for (const double S : { -1.0, 1.0 })
		for (int32 I = 0; I < 10 && !World; I++)
		{
			const double Z = -1.5 - I * 3, Height = 5.0 + FMath::Cos(I * UE_DOUBLE_TWO_PI / 5) * 1.3, X = 3.5 + .5 * FMath::Sin(I * UE_DOUBLE_TWO_PI / 10), Lean = 0.44 * Height;
			const FVector Foot = ToWorld(X * S, -1.6, Z), Top = ToWorld((X + Lean) * S, -1.6 + Height, Z);
			Beam(Foot, Top, 0.46, 0.7, Metal, 0.72);
			auto Up = [&](double U) { return FMath::Lerp(Foot, Top, U); };
			Seam(Up(0), Up(0.97), 0.10 * -S, 0.022, 0.7, 0xb37cff);
			Seam(Up(0.12), Up(0.62), -0.08 * -S, 0.05, 0.7, 0x5a2bb0);
			Beam(ToWorld((X + 0.75) * S, -1.6, Z - 0.6), ToWorld((X + 0.75 + Lean * 0.7) * S, -1.6 + Height * 0.7, Z - 0.6), 0.16, 0.9, Metal * 0.8f, 0.5);
			Seam(ToWorld((X + 0.75) * S, -1.6, Z - 0.6), ToWorld((X + 0.75 + Lean * 0.66) * S, -1.6 + Height * 0.66, Z - 0.6), 0, 0.022, 0.9, I % 2 ? 0xd24ec3 : 0x38c6e8);
		}

	// Gates over the way, large enough to frame the planet.
	for (int32 K = 0; K < 2 && !World; K++)
	{
		const double W = K ? 5.4 : 6.0, H = K ? 7.6 : 8.8, Z = -7.5 - K * 15;
		const FVector2D Path[6] = { { -W, -1.6 }, { -W * 1.12, H * 0.45 }, { -W * 0.52, H }, { W * 0.52, H }, { W * 1.12, H * 0.45 }, { W, -1.6 } };
		for (int32 I = 0; I < 5; I++)
		{
			const FVector From = ToWorld(Path[I].X, Path[I].Y, Z), To = ToWorld(Path[I + 1].X, Path[I + 1].Y, Z);
			const double Thick = 0.055 * W;
			Beam(From, To, Thick, Thick * 1.6, Metal * 0.9f);
			Seam(FMath::Lerp(From, To, 0.06), FMath::Lerp(From, To, 0.94), 0, Thick * 0.12, Thick * 1.6, I == 2 ? 0xff8f5a : 0x9a5cff);
		}
	}

	// Boulders on the plain, with a few tall ones further out.
	for (int32 I = 0; I < 34; I++)
	{
		const double Side = I % 2 ? 1 : -1, Out = 8 + 20 * Rand(), Wide = (.5 + 1.3 * Rand()) * (Out > 15 ? 2 : 1), Tall = Wide * (.7 + 1.5 * Rand());
		const FVector Foot = ToWorld(Side * Out, -1.6, -30 * Rand()), Peak = Foot + FVector(Rand() - .5, Rand() - .5, 0) * Wide * 70 + FVector(0, 0, Tall * 100);
		const FLinearColor Tint = Hex(World ? I % 3 ? 0x2b6c8c : 0x3f8fa6 : I % 3 ? 0x2c1a55 : 0x44205f);
		constexpr int32 Sides = 7;
		FVector Low[Sides], High[Sides];
		for (int32 J = 0; J < Sides; J++)
		{
			const double A = UE_DOUBLE_TWO_PI * (J + .5 * Rand()) / Sides;
			const FVector Way(FMath::Cos(A), FMath::Sin(A), 0);
			Low[J] = Foot + Way * Wide * (80 + 40 * Rand());
			High[J] = FMath::Lerp(Foot, Peak, .5 + .2 * Rand()) + Way * Wide * (45 + 25 * Rand());
		}
		for (int32 J = 0; J < Sides; J++)
		{
			const int32 K = (J + 1) % Sides;
			const FVector Inside = Foot + FVector(0, 0, Tall * 30);
			const FLinearColor Rock = Tint * (.8f + .4f * Rand());
			Face(Low[J], Low[K], High[J], Inside, Rock, .05f, 1, .5f);
			Face(High[J], Low[K], High[K], Inside, Rock * .9f, .05f, 1, .5f);
			Face(High[J], High[K], Peak, Inside, Rock * 1.1f, .05f, 1, .5f);
		}
	}

	// Crystals hang over the plain, clear of the way and the score.
	for (int32 I = 0; I < 26; I++)
	{
		const double Out = 8 + 18 * Rand(), Size = .16 + .55 * Rand() * Rand(), Far = 24;
		const FVector Middle = ToWorld((I % 2 ? 1 : -1) * Out, 1.5 + Rand() * 9, -30 * Rand());
		const FVector Axis = FVector(Rand() - 0.5, Rand() - 0.5, 1.6).GetSafeNormal();
		FVector Side, Other;
		Axis.FindBestAxisVectors(Side, Other);
		const FVector Top = Middle + Axis * Size * 210, Bottom = Middle - Axis * Size * 150;
		const FLinearColor Tint = Hex(World ? I % 3 ? 0x4fb9c9 : 0x6a62c8 : I % 5 == 0 ? 0x2aa7c9 : I % 3 ? 0x5b2f9c : 0xa83c94);
		constexpr int32 Sides = 6;
		for (int32 J = 0; J < Sides; J++)
		{
			auto Waist = [&](int32 K) { const double A = 2 * PI * K / Sides; return Middle + (Side * FMath::Cos(A) + Other * FMath::Sin(A)) * Size * 62; };
			const FLinearColor Facet = Tint * (0.75f + 0.45f * Rand());
			Face(Waist(J), Waist(J + 1), Top, Middle, Facet, float(Far / 110));
			Face(Waist(J), Waist(J + 1), Bottom, Middle, Facet * 0.7f, float(Far / 110));
		}
	}

	return Mesh;
}
