#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
class UMaterialInterface;

/** Triangles for one procedural mesh section. */
struct FCrossfadeMesh
{
	TArray<FVector> Points, Normals;
	TArray<int32> Triangles;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;

	void Triangle(const FVector& A, const FVector& B, const FVector& C, const FLinearColor& Color);
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& Color = FLinearColor::White);
	void Apply(UProceduralMeshComponent* Target, UMaterialInterface* Material) const;

	static FCrossfadeMesh RoundedBox(const FVector& HalfSize, float Radius, int32 Steps);
	void AddCylinder(double From, double To, double Radius, const FLinearColor& Color);
	/** A square of the given half size facing -X, centred on the origin. */
	static FCrossfadeMesh Card(float HalfWidth, float HalfHeight);
	static FCrossfadeMesh Brackets();
	/** The front of a block, 100 wide, for M_Mark to draw an arrow or a dot on. */
	static FCrossfadeMesh Mark();
	/** A spiked ball. */
	static FCrossfadeMesh Bomb();
	static FCrossfadeMesh Sky();
	static FCrossfadeMesh Floor();
	// World is 0 for Nightfall, 1 for Neon City, 2 for Aurora, 3 for Deep Reef or 4 for Sky Temple.
	static FCrossfadeMesh Scenery(int32 World);
	// What stands beside the way. It repeats after this many metres.
	static constexpr double Stretch = 30;
	static FCrossfadeMesh Roadside(int32 World);
	// In CrossfadeWorlds.cpp.
	static FCrossfadeMesh Skyline();
	static FCrossfadeMesh Street();
	static FCrossfadeMesh Range();
	static FCrossfadeMesh Relics();
	static FCrossfadeMesh Valley();
	static FCrossfadeMesh Abyss();
	static FCrossfadeMesh Reef();
	static FCrossfadeMesh Heavens();
	static FCrossfadeMesh Temple();
};

/** Convert metres (x right, y up, z back) to Unreal's centimetres. */
inline FVector ToWorld(double X, double Y, double Z) { return FVector(-Z * 100, X * 100, Y * 100); }
/** A colour written as 0xRRGGBB, in linear light. */
inline FLinearColor Hex(uint32 RGB) { return FLinearColor(FColor((RGB >> 16) & 255, (RGB >> 8) & 255, RGB & 255)); }
