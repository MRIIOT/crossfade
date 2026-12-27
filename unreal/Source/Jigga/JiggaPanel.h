#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

/** A list of boxes and text, in panel pixels, with the areas that can be selected. */
struct FJiggaCanvas
{
	struct FItem { bool bText; FVector2D At, Size; FString Text; float Height; FLinearColor Color; int32 Align; float Radius = 0; TWeakObjectPtr<UObject> Art = nullptr; bool bSpin = false; bool bMarquee = false; FBox2f UV = FBox2f(ForceInit); bool bPortrait = false; float Angle = 0, Skew = 0; };
	struct FButton { FString Label; FBox2D Area; TFunction<void()> Action; };
	TArray<FItem> Items;
	TArray<FButton> Buttons;
	struct FStroke { TArray<FVector2f> Points; FLinearColor Color; float Width; };
	TArray<FStroke> Strokes;
	void Image(UObject* Art, double X, double Y, double W, double H, FLinearColor Tint = FLinearColor::White, bool bSpin = false);
	void Marquee(const FString& Title, double X, double Y, float Height, FLinearColor Tint, double Width, int32 Align = 1);
	void Target(const FString& Label, double X, double Y, double W, double H, TFunction<void()> Action);
	FVector2D Pointer = FVector2D(-1);

	UObject* Logo = nullptr;
	void Box(double X, double Y, double W, double H, const FLinearColor& Color, float Radius = 0);
	/** Align: 0 left, 1 centre, 2 right. Y is the vertical centre. */
	void Text(const FString& Text, double X, double Y, float Height, const FLinearColor& Color, double MaxWidth = 0, int32 Align = 1);
	bool Hover(double X, double Y, double W, double H) const { return FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)).IsInside(Pointer); }
	void Button(double X, double Y, double W, double H, const FString& Label, float Height, bool bActive, TFunction<void()> Action, int32 Align = 1);
};

class SJiggaPanel : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SJiggaPanel) {}
		SLATE_ARGUMENT(FVector2D, Size)
	SLATE_END_ARGS()

	/** How wide a line of text is drawn. */
	static double WidthOf(const FString& Text, float Height);
	void Construct(const FArguments& Args) { Size = Args._Size; }
	void Show(const FJiggaCanvas& Canvas);
	void SetTips(FVector2D Left, FVector2D Right);
	void SetNod(float Value);
	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	FSlateBrush LogoBrush;
	float Nod = 0;
	double TitleStart = 0;
	bool bAnimated = false;
	virtual void Tick(const FGeometry&, double, float) override;
	FVector2D Size;
	TArray<FJiggaCanvas::FItem> Items;
	TArray<FJiggaCanvas::FStroke> Strokes;
	FVector2D Tips[2] = { FVector2D(-1), FVector2D(-1) };
};
