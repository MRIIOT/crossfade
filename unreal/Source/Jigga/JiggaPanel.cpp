#include "JiggaPanel.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

void FJiggaCanvas::Box(double X, double Y, double W, double H, const FLinearColor& Color)
{
	Items.Add({ false, FVector2D(X, Y), FVector2D(W, H), FString(), 0, Color, 0 });
}

void FJiggaCanvas::Text(const FString& Value, double X, double Y, float Height, const FLinearColor& Color, double MaxWidth, int32 Align)
{
	Items.Add({ true, FVector2D(X, Y), FVector2D(MaxWidth, 0), Value, Height, Color, Align });
}

void FJiggaCanvas::Button(double X, double Y, double W, double H, const FString& Label, float Height, bool bActive, TFunction<void()> Action, int32 Align)
{
	const bool bHover = Action && Hover(X, Y, W, H);
	const FLinearColor Ice(FColor(82, 244, 255));
	Box(X, Y, W, H, bActive ? Ice : bHover ? FLinearColor(FColor(74, 88, 150)) : FLinearColor(FColor(28, 34, 72)));
	if (bHover && bActive) Box(X, Y + H - 5, W, 5, FLinearColor::White);
	const FLinearColor Ink = bActive ? FLinearColor(FColor(6, 18, 38)) : Action ? FLinearColor(FColor(245, 250, 255)) : FLinearColor(FColor(90, 98, 140));
	Text(Label, Align == 0 ? X + 24 : X + W / 2, Y + H / 2, Height, Ink, W - 40, Align);
	if (Action) Buttons.Add({ Label, FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), MoveTemp(Action) });
}

int32 SJiggaPanel::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	for (const FJiggaCanvas::FItem& Item : Items)
	{
		Layer++;
		if (!Item.bText)
		{
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Item.Size), FSlateLayoutTransform(FVector2f(Item.At))), Brush, ESlateDrawEffect::None, Item.Color);
			continue;
		}
		// Shrink long titles to fit their space.
		float Height = Item.Height;
		FVector2D Extent;
		FSlateFontInfo Font;
		for (;;)
		{
			Font = FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(Height * 0.75f));
			Extent = FVector2D(Measure->Measure(Item.Text, Font));
			if (Item.Size.X <= 0 || Extent.X <= Item.Size.X || Height < 16) break;
			Height *= 0.94f;
		}
		const FVector2D At(Item.At.X - Extent.X * Item.Align / 2, Item.At.Y - Extent.Y / 2);
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(At))), Item.Text, Font, ESlateDrawEffect::None, Item.Color);
	}
	return Layer;
}
