#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
class UMaterialInterface;

/**
 * Every glowing effect, rebuilt each frame into one mesh. Sparks, rings, saber
 * trails and walls together cost the headset a single additive draw.
 * Cover is how much a quad hides what is behind it.
 * Positions are in centimetres and colours in display RGB.
 */
class FCrossfadeLights
{
public:
	enum ESoft { Solid, Ribbon, Sprite }; // Ribbons fade from their middle to AB and CD's far edges

	void Open(UProceduralMeshComponent* Target, UMaterialInterface* Skin);
	void Clear();
	void Begin(const FVector& InEye) { Eye = InEye; Used = 0; }
	/** Move and draw the sparks and rings, then send everything to the screen. */
	void End(float Dt);

	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& Color, ESoft Soft = Solid, float Cover = 0);
	/** A flat piece with its own color at every corner. */
	void Sheet(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& AtA, const FLinearColor& AtB, const FLinearColor& AtC, const FLinearColor& AtD);
	/** A soft glowing cord, which looks round and even from any side. Unless whole, its far end fades out. */
	void Tube(TConstArrayView<FVector> Path, float Width, const FLinearColor& Color, bool bWhole);
	/** A smooth glowing band through these points, turned to face the eyes and fading toward its end. */
	void Band(TConstArrayView<FVector> Path, float Width, const FLinearColor& Color);
	/** A glowing line that turns to face the eyes. */
	void Line(const FVector& A, const FVector& B, float Width, const FLinearColor& Color);
	void Glow(const FVector& At, float Size, const FLinearColor& Color);
	void Spark(const FVector& At, const FVector& Velocity, const FLinearColor& Color, float Life, float Width = 1.2f, float Fall = 250);
	void Ring(const FVector& At, const FVector& Across, const FVector& Up, float Speed, float Life, float Width, const FLinearColor& Color);
	void Burst(const FVector& At, int32 Count, float Speed, const FLinearColor& Color, float Life = .5f);
	int32 Count() const { return Used; }

private:
	struct FSpark { FVector At, Velocity; FLinearColor Color; float Age = 1, Life = 0, Width = 1, Fall = 0; };
	struct FRing { FVector At, Across, Up; FLinearColor Color; float Speed = 0, Age = 1, Life = 0, Width = 0; };
	static constexpr int32 Most = 1600;

	UProceduralMeshComponent* Mesh = nullptr;
	FVector Eye = FVector::ZeroVector;
	int32 Used = 0, NextSpark = 0, NextRing = 0, Drawn = 0;
	FSpark Sparks[300];
	FRing Rings[8];
	TArray<FVector> Points;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
};
