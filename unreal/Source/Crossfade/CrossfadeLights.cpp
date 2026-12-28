#include "CrossfadeLights.h"
#include "ProceduralMeshComponent.h"

void FCrossfadeLights::Open(UProceduralMeshComponent* Target, UMaterialInterface* Skin)
{
	Mesh = Target;
	Points.SetNumZeroed(Most * 4);
	UVs.SetNumZeroed(Most * 4);
	Colors.SetNumZeroed(Most * 4);
	TArray<int32> Triangles;
	for (int32 I = 0; I < Most; I++) for (const int32 J : { 0, 1, 2, 0, 2, 3 }) Triangles.Add(I * 4 + J);
	Mesh->CreateMeshSection(0, Points, Triangles, {}, UVs, Colors, {}, false);
	Mesh->SetMaterial(0, Skin);
	Mesh->SetTranslucentSortPriority(3);
	// The contents move every frame, so never judge them by where they were.
	Mesh->SetBoundsScale(50);
}

void FCrossfadeLights::Clear()
{
	for (FSpark& S : Sparks) S.Life = 0;
	for (FRing& R : Rings) R.Life = 0;
}

void FCrossfadeLights::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& Color, ESoft Soft, float Cover)
{
	if (Used == Most) return;
	const int32 I = Used++ * 4;
	Points[I] = A; Points[I + 1] = B; Points[I + 2] = C; Points[I + 3] = D;
	const double L = Soft == Solid ? .5 : 0, H = Soft == Solid ? .5 : 1, V0 = Soft == Sprite ? 0 : .5, V1 = Soft == Sprite ? 1 : .5;
	UVs[I] = FVector2D(L, V0); UVs[I + 1] = FVector2D(H, V0); UVs[I + 2] = FVector2D(H, V1); UVs[I + 3] = FVector2D(L, V1);
	FColor Tint = Color.GetClamped().ToFColor(false);
	Tint.A = uint8(255 * FMath::Clamp(Cover, 0.f, 1.f));
	for (int32 J = 0; J < 4; J++) Colors[I + J] = Tint;
}

void FCrossfadeLights::Sheet(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& AtA, const FLinearColor& AtB, const FLinearColor& AtC, const FLinearColor& AtD)
{
	if (Used == Most) return;
	const int32 I = Used * 4;
	Quad(A, B, C, D, AtA);
	const FLinearColor* Each[] = { &AtA, &AtB, &AtC, &AtD };
	for (int32 J = 0; J < 4; J++)
	{
		Colors[I + J] = Each[J]->GetClamped().ToFColor(false);
		Colors[I + J].A = 0;
	}
}

void FCrossfadeLights::Tube(TConstArrayView<FVector> Path, float Width, const FLinearColor& Color, bool bWhole)
{
	const int32 Count = Path.Num();
	if (Count < 2) return;
	TArray<FVector, TInlineAllocator<80>> Sides;
	FVector Last = FVector::ZeroVector;
	for (int32 I = 0; I < Count; I++)
	{
		const FVector Along = (Path[FMath::Min(I + 1, Count - 1)] - Path[FMath::Max(I - 1, 0)]).GetSafeNormal(), Toward = (Eye - Path[I]).GetSafeNormal();
		FVector Side = FVector::CrossProduct(Along, Toward);
		// Seen end on there is no telling which side is which, so lean on the neighbor.
		const double Sure = Side.Size();
		if (Side.Dot(Last) < 0) Side = -Side;
		Side = Side.GetSafeNormal() * FMath::Min(1., Sure * 5) + Last * (1 - FMath::Min(1., Sure * 5));
		Last = (Side - Along * Side.Dot(Along)).GetSafeNormal();
		Sides.Add(Last * Width / 2);
	}
	for (int32 Pass = 0; Pass < 2; Pass++)
		for (int32 I = 1; I + 1 < Count; I++) Sides[I] = (Sides[I - 1] + 2 * Sides[I] + Sides[I + 1]) / 4;
	auto Fade = [&](int32 I) { return bWhole ? 1.f : FMath::Min(1.f, float(Count - 1 - I) / 8); };
	for (int32 I = 0; I + 1 < Count; I++)
	{
		if (Used == Most) return;
		const int32 K = Used * 4;
		Quad(Path[I] - Sides[I], Path[I] + Sides[I], Path[I + 1] + Sides[I + 1], Path[I + 1] - Sides[I + 1], Color * Fade(I), Ribbon);
		const FColor Far = (Color * Fade(I + 1)).GetClamped().ToFColor(false);
		for (const int32 J : { 2, 3 }) Colors[K + J] = FColor(Far.R, Far.G, Far.B, Colors[K + J].A);
	}
}

void FCrossfadeLights::Line(const FVector& A, const FVector& B, float Width, const FLinearColor& Color)
{
	const FVector Side = FVector::CrossProduct(B - A, Eye - (A + B) / 2).GetSafeNormal() * Width / 2;
	Quad(A - Side, A + Side, B + Side, B - Side, Color, Ribbon);
}

void FCrossfadeLights::Band(TConstArrayView<FVector> Path, float Width, const FLinearColor& Color)
{
	// Neighbours share their corners, so that no joint shows.
	auto Side = [&](int32 I)
	{
		const FVector Along = Path[FMath::Min(I + 1, Path.Num() - 1)] - Path[FMath::Max(I - 1, 0)];
		const float Taper = FMath::Min(1.f, 3.f * (1 - float(I) / Path.Num()));
		return FVector::CrossProduct(Along, Eye - Path[I]).GetSafeNormal() * Width / 2 * Taper;
	};
	for (int32 I = 0; I + 1 < Path.Num(); I++)
	{
		const FVector A = Side(I), B = Side(I + 1);
		Quad(Path[I] - A, Path[I] + A, Path[I + 1] + B, Path[I + 1] - B, Color, Ribbon);
	}
}

void FCrossfadeLights::Glow(const FVector& At, float Size, const FLinearColor& Color)
{
	const FVector Ahead = (At - Eye).GetSafeNormal(), Right = FVector::CrossProduct(FVector::UpVector, Ahead).GetSafeNormal() * Size / 2;
	const FVector Up = FVector::CrossProduct(Ahead, Right);
	Quad(At - Right - Up, At + Right - Up, At + Right + Up, At - Right + Up, Color, Sprite);
}

void FCrossfadeLights::Spark(const FVector& At, const FVector& Velocity, const FLinearColor& Color, float Life, float Width, float Fall)
{
	Sparks[NextSpark++ % UE_ARRAY_COUNT(Sparks)] = { At, Velocity, Color, 0, Life, Width, Fall };
}

void FCrossfadeLights::Ring(const FVector& At, const FVector& Across, const FVector& Up, float Speed, float Life, float Width, const FLinearColor& Color)
{
	Rings[NextRing++ % UE_ARRAY_COUNT(Rings)] = { At, Across, Up, Color, Speed, 0, Life, Width };
}

void FCrossfadeLights::Burst(const FVector& At, int32 Count, float Speed, const FLinearColor& Color, float Life)
{
	for (int32 I = 0; I < Count; I++)
		Spark(At, FMath::VRand() * Speed * FMath::FRandRange(.3f, 1.f), I % 4 ? Color : FLinearColor::White, Life * FMath::FRandRange(.5f, 1.f));
}

void FCrossfadeLights::End(float Dt)
{
	for (FSpark& S : Sparks)
	{
		if (S.Age >= S.Life) continue;
		S.Age += Dt;
		S.Velocity.Z -= S.Fall * Dt;
		S.Velocity *= FMath::Exp(-2.2f * Dt);
		S.At += S.Velocity * Dt;
		if (S.Age < S.Life) Line(S.At - S.Velocity * .045, S.At, S.Width, S.Color * FMath::Sqrt(1 - S.Age / S.Life));
	}
	for (FRing& R : Rings)
	{
		if (R.Age >= R.Life) continue;
		R.Age += Dt;
		const float Left = FMath::Max(0.f, 1 - R.Age / R.Life), Radius = R.Speed * R.Age, Thick = R.Width * (.35f + .65f * Left);
		constexpr int32 Sides = 28;
		auto Way = [&](int32 I) { const double A = UE_DOUBLE_TWO_PI * I / Sides; return R.Across * FMath::Cos(A) + R.Up * FMath::Sin(A); };
		for (int32 I = 0; I < Sides && Left > 0; I++)
		{
			const FVector A = Way(I), B = Way(I + 1);
			Quad(R.At + A * FMath::Max(0.f, Radius - Thick), R.At + A * (Radius + Thick), R.At + B * (Radius + Thick), R.At + B * FMath::Max(0.f, Radius - Thick), R.Color * Left, Ribbon);
		}
	}
	// Fold away what the last frame used and this one doesn't.
	for (int32 I = Used * 4; I < Drawn * 4; I++) Points[I] = FVector::ZeroVector;
	if (Used || Drawn) Mesh->UpdateMeshSection(0, Points, {}, UVs, Colors, {});
	Drawn = Used;
}
