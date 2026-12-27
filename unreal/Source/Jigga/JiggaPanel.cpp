#include "JiggaPanel.h"
#include "Core/PreviewPulse.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

void FJiggaCanvas::Image(UObject* Texture, double X, double Y, double W, double H, FLinearColor Tint, bool bSpin)
{
	if (Texture) Items.Add({ false, FVector2D(X - W/2, Y - H/2), FVector2D(W, H), {}, 0, Tint, 0, 0, Texture, bSpin });
}

void FJiggaCanvas::Target(const FString& Label, double X, double Y, double W, double H, TFunction<void()> Action)
{
	if (Action) Buttons.Add({ Label, FBox2D(FVector2D(X - W/2, Y - H/2), FVector2D(X + W/2, Y + H/2)), MoveTemp(Action) });
}

void FJiggaCanvas::Box(double X, double Y, double W, double H, const FLinearColor& Color, float Radius)
{
	Items.Add({ false, FVector2D(X, Y), FVector2D(W, H), FString(), 0, Color, 0, Radius });
}

void FJiggaCanvas::Text(const FString& Value, double X, double Y, float Height, const FLinearColor& Color, double MaxWidth, int32 Align)
{
	Items.Add({ true, FVector2D(X, Y), FVector2D(MaxWidth, 0), Value, Height, Color, Align });
}

void FJiggaCanvas::Marquee(const FString& Title, double X, double Y, float Height, FLinearColor Tint, double Width, int32 Align)
{
	Text(Title, X, Y, Height, Tint, Width, Align);
	Items.Last().bMarquee = true;
}

double SJiggaPanel::WidthOf(const FString& Text, float Height)
{
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	return Measure->Measure(Text, FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(Height * 0.75f))).X;
}

void SJiggaPanel::Show(const FJiggaCanvas& Canvas)
{
	// Hover and artwork changes must not rewind a title.
	bool bNewTitles = false;
	bAnimated = false;
	for (int32 I = 0; I < Canvas.Items.Num(); I++)
	{
		const auto& Item = Canvas.Items[I];
		bAnimated |= Item.bSpin || Item.bMarquee;
		if (Item.bMarquee && (!Items.IsValidIndex(I) || Items[I].Text != Item.Text)) bNewTitles = true;
	}
	if (bNewTitles) TitleStart = FPlatformTime::Seconds();
	LogoBrush.SetResourceObject(Canvas.Logo);
	Items = Canvas.Items;
	Strokes = Canvas.Strokes;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SJiggaPanel::Tick(const FGeometry&, double, float)
{
	if (bAnimated) Invalidate(EInvalidateWidgetReason::Paint);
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

void SJiggaPanel::SetNod(float Value)
{
	if (Nod == Value) return;
	Nod = Value;
	Invalidate(EInvalidateWidgetReason::Paint);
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
			if (Item.Radius > 0) Cover = FSlateRoundedBoxBrush(FLinearColor::White,Item.Radius);
			Cover.SetResourceObject(Art);
			if (Item.bPortrait)
			{
				// The glasses stay almost level as the head comes forward. Only the
				// neck flexes between the rigid face and the anchored collar.
				const FVector2f SizePx(Item.Size);
				const auto Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(Cover, SizePx, 1.f);
				const auto& Transform = Geometry.GetAccumulatedRenderTransform();
				TArray<FSlateVertex> Vertices;
				Vertices.Reserve(28);
				const auto Pose = jigga::PortraitPose(Nod);
				const FVector2f Offset((Pose.X - 6.f) * 1.48f, (Pose.Y - 2.f) * 1.48f);
				auto Row = [&](float Y, float Neck, float Jacket)
				{
					for (float X : {0.f, .36f, .65f, 1.f})
					{
						const FVector2f Local(X, Y);
						const float Weight = X > 0 && X < 1 ? Neck : Jacket;
						const FVector2f Tilt = FVector2f(.39f - Y, X - .52f) * SizePx * Pose.Tilt;
						const FVector2f Position = FVector2f(Item.At) + Local * SizePx + (Offset + Tilt) * Weight;
						// Upright drawing in the top middle cell of the 3 by 2 atlas.
						const FVector2f UV((1.f + X) / 3.f, Y * .5f);
						Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Position, UV, FColor::White));
					}
				};
				Row(0, 1, 1);
				Row(.5f, 1, 1);
				Row(.62f, 1, .55f);
				Row(.68f, .91f, .05f);
				Row(.76f, .37f, 0);
				Row(.84f, 0, 0);
				Row(1, 0, 0);
				static const TArray<SlateIndex> Indices = [] {
					TArray<SlateIndex> Result;
					for (int R = 0; R < 6; ++R)
						for (int C = 0; C < 3; ++C)
							for (int Corner : {0,1,4, 4,1,5}) Result.Add(R*4 + C + Corner);
					return Result;
				}();
				FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
				continue;
			}
			else if (Item.UV.bIsValid) Cover.SetUVRegion(Item.UV);
			else if (const auto* Texture = Cast<UTexture2D>(Art); Texture && Item.Size.X == Item.Size.Y && Texture->GetSizeX() != Texture->GetSizeY())
			{
				const FVector2f Pixels(Texture->GetSizeX(), Texture->GetSizeY());
				const FVector2f Span(FMath::Min(Pixels.X, Pixels.Y));
				const FVector2f Margin = (Pixels - Span) / (Pixels * 2.f);
				Cover.SetUVRegion(FBox2f(Margin, FVector2f(1.f) - Margin));
			}
			const auto Bounds = Geometry.ToPaintGeometry(FVector2f(Item.Size), FSlateLayoutTransform(FVector2f(Item.At)));
			if (Item.bSpin)
			{
				const float Angle = float(FMath::Fmod(FPlatformTime::Seconds(), 9.0) * UE_TWO_PI / 9.0);
				FSlateDrawElement::MakeRotatedBox(Out, Layer, Bounds, &Cover, ESlateDrawEffect::None,
					Angle, TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, Item.Color);
			}
			else FSlateDrawElement::MakeBox(Out, Layer, Bounds, &Cover, ESlateDrawEffect::None, Item.Color);
			continue;
		}
		if (Item.bWing)
		{
			// Rounded outer edge and tapered inner tip, mirrored about the HUD centre.
			static const FVector2f Profile[] = {{0,.15},{.012,.06},{.04,.01},{.09,0},{.88,.19},{.95,.24},{.99,.34},{1,.5},
				{.99,.66},{.95,.76},{.88,.81},{.19,1},{.14,.98},{.11,.91},{.09,.8}};
			const FVector2f At(Item.At), SizePx(Item.Size);
			TArray<FSlateVertex> V;
			TArray<SlateIndex> Indices;
			for (FVector2f P : Profile)
			{
				if (At.X > Size.X/2) P.X = 1-P.X;
				V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(),
					At+P*SizePx,FVector2f(.5f,.5f),Item.Color.ToFColorSRGB()));
				if (V.Num()>2) { Indices.Add(0); Indices.Add(V.Num()-2); Indices.Add(V.Num()-1); }
			}
			const auto Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Brush,SizePx,1.f);
			FSlateDrawElement::MakeCustomVerts(Out,Layer,Handle,V,Indices,nullptr,0,0);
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
			if (Item.bMarquee || Item.Size.X <= 0 || Extent.X <= Item.Size.X || Height < 16) break;
			Height *= 0.94f;
		}
		FVector2D At(Item.At.X - Extent.X * Item.Align / 2, Item.At.Y - Extent.Y / 2);
		const double Overflow = Extent.X - Item.Size.X;
		const bool bScroll = Item.bMarquee && Overflow > 0;
		if (bScroll)
		{
			const double Travel = Overflow / 41.;
			const double HalfCycle = 1.4 + Travel;
			const double Time = FMath::Fmod(FPlatformTime::Seconds() - TitleStart, 2. * HalfCycle);
			const double Forward = FMath::Clamp(Time - 1.4, 0., Travel);
			const double Back = FMath::Clamp(Time - HalfCycle - 1.4, 0., Travel);
			const double Left = Item.At.X - Item.Size.X * Item.Align / 2;
			At.X = Left - (Forward - Back) * 41.;
			Out.PushClip(FSlateClippingZone(Geometry.ToPaintGeometry(FVector2f(Item.Size.X, Extent.Y + 6),
				FSlateLayoutTransform(FVector2f(Left, At.Y - 3)))));
		}
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Extent), FSlateLayoutTransform(FVector2f(At))), Item.Text, Font, ESlateDrawEffect::None, Item.Color);
		if (bScroll) Out.PopClip();
	}
	const FLinearColor Hand[] = { FLinearColor(FColor(255, 118, 34)), FLinearColor(FColor(35, 235, 255)) };
	const FLinearColor Dark(FColor(6, 9, 28));
	for (const auto& Stroke : Strokes)
		FSlateDrawElement::MakeLines(Out, ++Layer, Geometry.ToPaintGeometry(), Stroke.Points,
			ESlateDrawEffect::None, Stroke.Color, true, Stroke.Width);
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
