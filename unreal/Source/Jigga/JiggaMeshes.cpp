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

FJiggaMesh FJiggaMesh::Arrow()
{
	FJiggaMesh Mesh;
	auto At = [](double Y, double Z) { return FVector(-51.5, Y, Z); };
	for (const double S : { -1.0, 1.0 }) Mesh.Quad(At(30, 0), At(-6, 36 * S), At(-30, 36 * S), At(6, 0));
	return Mesh;
}

FJiggaMesh FJiggaMesh::Dot()
{
	FJiggaMesh Mesh;
	auto At = [](int32 I) { return FVector(-51.5, 15 * FMath::Cos(2 * PI * I / 24), 15 * FMath::Sin(2 * PI * I / 24)); };
	for (int32 I = 0; I < 24; I++) Mesh.Triangle(FVector(-51.5, 0, 0), At(I), At(I + 1), FLinearColor::White);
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

	// Concentric, irregular mountains with faceted ridges, all around the player.
	const double Radii[] = { 64, 44, 28, 15 };
	const uint32 Tints[] = { 0xa7458c, 0x552575, 0x281455, 0x120c31 };
	for (int32 I = 0; I < 4; I++)
	{
		const int32 N = 180 - I * 25;
		const FLinearColor Tint = Hex(Tints[I]);
		TArray<FVector> Ridge;
		auto Point = [](double A, double Y, double R) { return ToWorld(FMath::Sin(A) * R, Y, -FMath::Cos(A) * R); };
		for (int32 J = 0; J < N; J++)
		{
			const double A = double(J) / N * PI * 2 - PI, Rise = FMath::Min(0.6, FMath::Abs(A));
			const double Height = (Rise * (0.12 + Rand() * 0.38) + Rand() * 0.045 - I * 0.034 - 0.01) * Radii[I];
			Ridge.Add(Point(A, Height, Radii[I] * (0.96 + Rand() * 0.12)));
			Ridge.Add(Point(A + 0.02, Height * 0.51 - 0.87, Radii[I] * (0.81 + Rand() * 0.08)));
			Ridge.Add(Point(A, -13, Radii[I] * 0.75));
		}
		for (int32 J = 0; J < N; J++)
		{
			const FVector* P = &Ridge[J * 3];
			const FVector* Q = &Ridge[(J + 1) % N * 3];
			const float Shimmer = 0.48f + Rand() * 1.1f;
			Mesh.Triangle(P[0], P[1], Q[0], Tint * Shimmer);
			Mesh.Triangle(P[1], Q[0], Q[1], Tint * (Shimmer * 0.62f));
			Mesh.Triangle(P[1], P[2], Q[1], Tint * 0.56f);
			Mesh.Triangle(P[2], Q[1], Q[2], Tint * 0.35f);
		}
	}

	// Oblique, illuminated frames running down both sides of the track.
	auto Strip = [&](double X, double Y, double Z, double W, double H, uint32 Color)
	{
		const double Lean = FMath::Sign(X) * 0.44 * H;
		Mesh.Quad(ToWorld(X, Y, Z), ToWorld(X + W, Y, Z), ToWorld(X + Lean + W, Y + H, Z), ToWorld(X + Lean, Y + H, Z), Hex(Color));
	};
	for (const double S : { -1.0, 1.0 })
		for (int32 I = 0; I < 10; I++)
		{
			const double Z = -2.9 - I * 2.7, Height = 4.8 + FMath::Cos(I * 0.87) * 1.4, X = 2.57 - 0.074 * Z;
			Strip(X * S, -2, Z, 0.47, Height, 0x160e35);
			Strip((X + 0.03) * S, -2, Z + 0.01, 0.024, Height, 0xb37cff);
			Strip((X + 0.06) * S, -2, Z + 0.01, 0.13, Height, 0x452083);
			Strip((X + 0.36) * S, -2, Z + 0.01, 0.023, Height * 0.62, 0x7941d1);
			Strip((X + 0.82) * S, -2, Z - 0.5, 0.023, Height * 0.83, 0xd24ec3);
			Strip((X + 0.51) * S, -2, Z + 0.01, 0.022, Height * 0.39, 0x7741af);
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
