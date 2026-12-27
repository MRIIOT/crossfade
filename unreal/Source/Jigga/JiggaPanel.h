#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

/** A list of boxes and text, in panel pixels, with the areas that can be selected. */
struct FJiggaCanvas
{
	struct FItem { bool bText; FVector2D At, Size; FString Text; float Height; FLinearColor Color; int32 Align; float Radius = 0; TWeakObjectPtr<UObject> Art = nullptr; };
	struct FButton { FString Label; FBox2D Area; TFunction<void()> Action; };
	TArray<FItem> Items;
	TArray<FButton> Buttons;
	struct FBadge { FVector2f Center; int32 Value; bool bSabers, bHover; };
	TArray<FBadge> Badges;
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

	void Construct(const FArguments& Args) { Size = Args._Size; }
	void Show(const FJiggaCanvas& Canvas) { LogoBrush.SetResourceObject(Canvas.Logo); Items = Canvas.Items; Badges = Canvas.Badges; Invalidate(EInvalidateWidgetReason::Paint); }
	void SetTips(FVector2D Left, FVector2D Right);
	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	FSlateBrush LogoBrush;
	FVector2D Size;
	TArray<FJiggaCanvas::FItem> Items;
	TArray<FJiggaCanvas::FBadge> Badges;
	FVector2D Tips[2] = { FVector2D(-1), FVector2D(-1) };
};
