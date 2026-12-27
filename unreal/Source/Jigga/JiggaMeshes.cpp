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

FJiggaMesh FJiggaMesh::Scenery()
{
	FJiggaMesh Mesh;
	FRandomStream Random(2389);
	auto Rand = [&]() { return Random.FRand(); };
	// The planet lights everything from behind, and the sky fills in from above.
	const FVector Sun = FVector(1, 0, 0.16).GetSafeNormal();
	const FLinearColor Warm = Hex(0xff8a52), Haze = Hex(0x7a2f78);
	auto Face = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& Inside, const FLinearColor& Tint, float Far = 0, float Shine = 1)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (FVector::DotProduct(N, A - Inside) < 0) N = -N;
		const float Front = FMath::Max(0.0, FVector::DotProduct(N, Sun)), Top = 0.5f + 0.5f * N.Z;
		// Faces seen at a slant catch a thin edge of light.
		const float Rim = FMath::Pow(1 - FMath::Abs(float(FVector::DotProduct(N, ((A + B + C) / 3).GetSafeNormal()))), 3.f);
		FLinearColor Lit = Tint * (0.45f + 0.75f * Top) + Warm * (Shine * (0.55f * Front + 0.16f * Rim));
		Lit = FMath::Lerp(Lit, Haze, Far);
		Lit.A = 1;
		Mesh.Triangle(A, B, C, Lit);
	};
	// Lamps are marked by having no alpha.
	auto Lamp = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Color) { FLinearColor L = Hex(Color); L.A = 0; Mesh.Quad(A, B, C, D, L); };

	// Four ranges of faceted mountains, all around the player. The further, the hazier.
	const double Radii[] = { 66, 46, 30, 17 };
	const uint32 Tints[] = { 0x6d2f7c, 0x47206c, 0x2a1658, 0x160f38 };
	for (int32 I = 0; I < 4; I++)
	{
		const int32 N = 150 - I * 22;
		const FLinearColor Tint = Hex(Tints[I]);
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
				Face(P[0], P[1], Q[0], Inside, Rock, Mist);
				Face(P[1], Q[0], Q[1], Inside, Rock * 0.85f, Mist);
			}
	}

	// A solid beam with cut corners between two points. Wide is across, Deep is along the track.
	auto Beam = [&](const FVector& From, const FVector& To, double Wide, double Deep, const FLinearColor& Tint, double Taper = 1)
	{
		const FVector Along = (To - From).GetSafeNormal(), Side = FVector::CrossProduct(Along, FVector::ForwardVector).GetSafeNormal();
		const FVector2D Shape[8] = { { -1, -.5 }, { -.6, -1 }, { .6, -1 }, { 1, -.5 }, { 1, .5 }, { .6, 1 }, { -.6, 1 }, { -1, .5 } };
		auto At = [&](const FVector& Middle, int32 I, double Scale) { return Middle + (Side * Shape[I % 8].X * Wide + FVector::ForwardVector * Shape[I % 8].Y * Deep) * (50 * Scale); };
		const FVector Inside = (From + To) / 2;
		for (int32 I = 0; I < 8; I++)
		{
			Face(At(From, I, 1), At(From, I + 1, 1), At(To, I + 1, Taper), Inside, Tint);
			Face(At(From, I, 1), At(To, I + 1, Taper), At(To, I, Taper), Inside, Tint);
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

	// Leaning towers down both sides of the track.
	const FLinearColor Metal = Hex(0x2b1b5c);
	for (const double S : { -1.0, 1.0 })
		for (int32 I = 0; I < 10; I++)
		{
			const double Z = -2.9 - I * 2.7, Height = 4.8 + FMath::Cos(I * 0.87) * 1.4, X = 2.85 - 0.074 * Z, Lean = 0.44 * Height;
			const FVector Foot = ToWorld(X * S, -2, Z), Top = ToWorld((X + Lean) * S, -2 + Height, Z);
			Beam(Foot, Top, 0.46, 0.7, Metal, 0.72);
			auto Up = [&](double U) { return FMath::Lerp(Foot, Top, U); };
			Seam(Up(0), Up(0.97), 0.10 * -S, 0.022, 0.7, 0xb37cff);
			Seam(Up(0.12), Up(0.62), -0.08 * -S, 0.05, 0.7, 0x5a2bb0);
			// A lower fin behind, and a ring where they meet the ground.
			Beam(ToWorld((X + 0.75) * S, -2, Z - 0.6), ToWorld((X + 0.75 + Lean * 0.7) * S, -2 + Height * 0.7, Z - 0.6), 0.16, 0.9, Metal * 0.8f, 0.5);
			Seam(ToWorld((X + 0.75) * S, -2, Z - 0.6), ToWorld((X + 0.75 + Lean * 0.66) * S, -2 + Height * 0.66, Z - 0.6), 0, 0.022, 0.9, I % 2 ? 0xd24ec3 : 0x38c6e8);
		}

	// Gates over the track, each large enough to frame the planet.
	for (const FVector& G : { FVector(-10.5, 5.6, 7.4), FVector(-20, 7.6, 10.2), FVector(-34, 11.5, 15.8) })
	{
		const double W = G.Y, H = G.Z;
		const FVector2D Path[6] = { { -W, -2 }, { -W * 1.12, H * 0.45 }, { -W * 0.52, H }, { W * 0.52, H }, { W * 1.12, H * 0.45 }, { W, -2 } };
		for (int32 I = 0; I < 5; I++)
		{
			const FVector From = ToWorld(Path[I].X, Path[I].Y, G.X), To = ToWorld(Path[I + 1].X, Path[I + 1].Y, G.X);
			const double Thick = 0.055 * W;
			Beam(From, To, Thick, Thick * 1.6, Metal * 0.9f);
			Seam(FMath::Lerp(From, To, 0.06), FMath::Lerp(From, To, 0.94), 0, Thick * 0.12, Thick * 1.6, I == 2 ? 0xff8f5a : 0x9a5cff);
		}
	}

	// Crystals hang over the plain, clear of the planet and the score.
	for (int32 I = 0; I < 64; I++)
	{
		const double Turn = (I % 2 ? 1 : -1) * (0.52 + Rand() * 2.4), Far = 11 + Rand() * 34, Up = Far * (0.06 + Rand() * 0.55), Size = Far * (0.010 + 0.034 * Rand() * Rand());
		const FVector Middle = ToWorld(FMath::Sin(Turn) * Far, Up, -FMath::Cos(Turn) * Far);
		const FVector Axis = FVector(Rand() - 0.5, Rand() - 0.5, 1.6).GetSafeNormal();
		FVector Side, Other;
		Axis.FindBestAxisVectors(Side, Other);
		const FVector Top = Middle + Axis * Size * 210, Bottom = Middle - Axis * Size * 150;
		const FLinearColor Tint = Hex(I % 5 == 0 ? 0x2aa7c9 : I % 3 ? 0x5b2f9c : 0xa83c94);
		constexpr int32 Sides = 6;
		for (int32 J = 0; J < Sides; J++)
		{
			auto Waist = [&](int32 K) { const double A = 2 * PI * K / Sides; return Middle + (Side * FMath::Cos(A) + Other * FMath::Sin(A)) * Size * 62; };
			const FLinearColor Facet = Tint * (0.75f + 0.45f * Rand());
			Face(Waist(J), Waist(J + 1), Top, Middle, Facet, float(Far / 110));
			Face(Waist(J), Waist(J + 1), Bottom, Middle, Facet * 0.7f, float(Far / 110));
		}
	}

	// Stars, leaving the planet clear.
	for (int32 I = 0; I < 3600; I++)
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
