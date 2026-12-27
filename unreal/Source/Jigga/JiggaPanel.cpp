#include "JiggaPanel.h"
#include "Fonts/FontMeasure.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

void FJiggaCanvas::Box(double X, double Y, double W, double H, const FLinearColor& Color, float Radius)
{
	Items.Add({ false, FVector2D(X, Y), FVector2D(W, H), FString(), 0, Color, 0, Radius });
}

void FJiggaCanvas::Text(const FString& Value, double X, double Y, float Height, const FLinearColor& Color, double MaxWidth, int32 Align)
{
	Items.Add({ true, FVector2D(X, Y), FVector2D(MaxWidth, 0), Value, Height, Color, Align });
}

void FJiggaCanvas::Button(double X, double Y, double W, double H, const FString& Label, float Height, bool bActive, TFunction<void()> Action, int32 Align)
{
	const bool bHover = Action && Hover(X, Y, W, H);
	const FLinearColor Ice(FColor(82, 244, 255));
	Box(X, Y, W, H, bHover ? FLinearColor::White : bActive ? Ice : FLinearColor(FColor(84, 101, 151)), 13);
	Box(X + 2, Y + 2, W - 4, H - 4, bActive ? FLinearColor(FColor(15, 228, 235)) :
		bHover ? FLinearColor(FColor(68, 80, 147)) : FLinearColor(FColor(25, 32, 65)), 11);
	const FLinearColor Ink = bActive ? FLinearColor(FColor(6, 18, 38)) : Action ? FLinearColor(FColor(245, 250, 255)) : FLinearColor(FColor(90, 98, 140));
	Text(Label, Align == 0 ? X + 24 : X + W / 2, Y + H / 2, Height, Ink, W - 40, Align);
	if (Action) Buttons.Add({ Label, FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), MoveTemp(Action) });
}

// Laser motion must repaint even while the cached menu and hover target stay unchanged.
void SJiggaPanel::SetTips(FVector2D Left, FVector2D Right)
{
	if (Tips[0] == Left && Tips[1] == Right) return;
	Tips[0] = Left;
	Tips[1] = Right;
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SJiggaPanel::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	if (LogoBrush.GetResourceObject())
		FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(FVector2f(548, 184), FSlateLayoutTransform(FVector2f(366, -14))), &LogoBrush, ESlateDrawEffect::None);
	for (const FJiggaCanvas::FItem& Item : Items)
	{
		Layer++;
		if (UObject* Art = Item.Art.Get())
		{
			FSlateBrush Cover;
			Cover.SetResourceObject(Art);
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Item.Size), FSlateLayoutTransform(FVector2f(Item.At))), &Cover);
			continue;
		}
		if (!Item.bText)
		{
			const FSlateRoundedBoxBrush Round(FLinearColor::White, Item.Radius);
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Item.Size), FSlateLayoutTransform(FVector2f(Item.At))), Item.Radius > 0 ? &Round : Brush, ESlateDrawEffect::None, Item.Color);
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
	const FLinearColor Hand[] = { FLinearColor(FColor(255, 118, 34)), FLinearColor(FColor(35, 235, 255)) };
	const FLinearColor Dark(FColor(6, 9, 28));
	for (const auto& Badge : Badges)
	{
		auto Line = [&](FVector2f A, FVector2f B, float Width, FLinearColor Color)
		{
			const float Zoom = Badge.bHover ? 1.12f : 1.f;
			FSlateDrawElement::MakeLines(Out, ++Layer, Geometry.ToPaintGeometry(),
				TArray<FVector2f>{ Badge.Center + A * Zoom, Badge.Center + B * Zoom }, ESlateDrawEffect::None, Color, true, Width);
		};
		if (Badge.bSabers)
		{
			for (int32 H = 0; H < 2; H++)
			{
				if (Badge.Value != 2 && Badge.Value != H) continue;
				const float Side = H == 0 ? 1.f : -1.f;
				const FVector2f A(-17 * Side, 17), B(30 * Side, -30);
				Line(A, B, 16, Hand[H].CopyWithNewOpacity(.18f));
				Line(A, B, 8, Hand[H]);
				Line(A, B, 3, FLinearColor::White);
				Line({ -31 * Side, 31 }, A, 9, FLinearColor(FColor(159, 163, 201)));
				Line({ -24 * Side, 10 }, { -10 * Side, 24 }, 5, Hand[H]);
			}
		}
		else
		{
			for (int32 I = 0; I < 3; I++)
			{
				const float X = (I - 1) * 25.f;
				const FVector2f A(X - 7, 24), B(X + 4 * I, 1 - 16 * I);
				if (I <= Badge.Value) Line(A, B, 24, Hand[0].CopyWithNewOpacity(.2f));
				Line(A, B, 16, I <= Badge.Value ? Hand[0] : FLinearColor(FColor(76, 75, 111)));
			}
		}
	}
	for (int32 H = 0; H < 2; H++)
	{
		if (Tips[H].X < 0) continue;
		auto Disc = [&](float Radius, FLinearColor Color)
		{
			const FSlateRoundedBoxBrush Circle(FLinearColor::White, Radius);
			FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(FVector2f(Radius * 2),
				FSlateLayoutTransform(FVector2f(Tips[H]) - FVector2f(Radius))), &Circle, ESlateDrawEffect::None, Color);
		};
		Disc(21, Hand[H].CopyWithNewOpacity(.25f));
		Disc(16, Dark);
		Disc(13, Hand[H]);
		Disc(9, Dark);
		Disc(5, FLinearColor::White);
	}
	return Layer;
}
