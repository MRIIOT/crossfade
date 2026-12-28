#include "CrossfadePanel.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

void FCrossfadeCanvas::Image(UObject* Texture, double X, double Y, double W, double H, FLinearColor Tint, bool bSpin)
{
	if (Texture) Items.Add({ false, FVector2D(X - W/2, Y - H/2), FVector2D(W, H), {}, 0, Tint, 0, 0, Texture, bSpin });
}

void FCrossfadeCanvas::Target(const FString& Label, double X, double Y, double W, double H, TFunction<void()> Action)
{
	if (Action) Buttons.Add({ Label, FBox2D(FVector2D(X - W/2, Y - H/2), FVector2D(X + W/2, Y + H/2)), MoveTemp(Action) });
}

void FCrossfadeCanvas::Box(double X, double Y, double W, double H, const FLinearColor& Color, float Radius)
{
	Items.Add({ false, FVector2D(X, Y), FVector2D(W, H), FString(), 0, Color, 0, Radius });
}

void FCrossfadeCanvas::Text(const FString& Value, double X, double Y, float Height, const FLinearColor& Color, double MaxWidth, int32 Align)
{
	Items.Add({ true, FVector2D(X, Y), FVector2D(MaxWidth, 0), Value, Height, Color, Align });
}

void FCrossfadeCanvas::Marquee(const FString& Title, double X, double Y, float Height, FLinearColor Tint, double Width, int32 Align)
{
	Text(Title, X, Y, Height, Tint, Width, Align);
	Items.Last().bMarquee = true;
}

double SCrossfadePanel::WidthOf(const FString& Text, float Height)
{
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	return Measure->Measure(Text, FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt(Height * 0.75f))).X;
}

void SCrossfadePanel::Show(const FCrossfadeCanvas& Canvas)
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
	bCompactLogo = Canvas.bCompactLogo;
	Items = Canvas.Items;
	Strokes = Canvas.Strokes;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SCrossfadePanel::Tick(const FGeometry&, double, float)
{
	if (bAnimated) Invalidate(EInvalidateWidgetReason::Paint);
}

void FCrossfadeCanvas::Button(double X, double Y, double W, double H, const FString& Label, float Height, bool bActive, TFunction<void()> Action, int32 Align)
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

// Coordinates in the 1672 x 941 master artwork. Only the ring is live, so
// the vinyl grooves and the chrome lettering stay perfectly still.
namespace
{
constexpr float ArtWidth = 1672, ArtHeight = 941, RecordRadius = 399;
const FVector2f Hub(828, 453);
}

UTexture2D* SCrossfadePanel::LoadLogo()
{
	FImage Art;
	if (!FImageUtils::LoadImage(*(FPaths::ProjectDir() / TEXT("Art/Crossfade.png")), Art)) return nullptr;
	Art.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	auto Pixels = Art.AsBGRA8();
	// Build the Slate alpha mask once. Discard the printed spectrum outside
	// the rim, retaining the neutral metal that extends beyond it on each side.
	for (int32 Y = 0; Y < Art.SizeY; ++Y)
	{
		const float V = (Y + .5f) * ArtHeight / Art.SizeY;
		for (int32 X = 0; X < Art.SizeX; ++X)
		{
			FColor& P = Pixels[Y * Art.SizeX + X];
			const float U = (X + .5f) * ArtWidth / Art.SizeX;
			const float R2 = FMath::Square(U - Hub.X) + FMath::Square(V - Hub.Y);
			if (R2 <= FMath::Square(RecordRadius - 1)) continue;
			float Alpha = FMath::Clamp((FMath::Square(RecordRadius + 1) - R2) / (4 * RecordRadius), 0.f, 1.f);
			if (V >= 450 && V <= 624)
			{
				const float Silver = FMath::Min3(P.R, P.G, P.B);
				const float Color = FMath::Max3(P.R, P.G, P.B) - Silver;
				Alpha = FMath::Max(Alpha, FMath::SmoothStep(6.f, 28.f, Silver - Color * .42f));
			}
			P.A = uint8(255 * Alpha);
		}
	}
	return FImageUtils::CreateTexture2DFromImage(Art);
}

void SCrossfadePanel::SetSpectrum(const float (&Bands)[16])
{
	if (FMemory::Memcmp(Spectrum, Bands, sizeof Spectrum) == 0) return;
	FMemory::Memcpy(Spectrum, Bands, sizeof Spectrum);
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SCrossfadePanel::PaintLogo(const FGeometry& Geometry, FSlateWindowElementList& Out, int32& Layer) const
{
	// Each quarter sweeps from bass to treble, then back again. Place the
	// strongest bass at twelve and six. A paused disc keeps a short, still rim.
	constexpr int32 Count = 160;
	struct FBar { FVector2f Ray; FLinearColor Color; float Band, Rest; };
	static const auto Bars = [] {
		TStaticArray<FBar, Count> Result;
		const FColor Stops[] = { {122,73,255}, {251,69,252}, {255,130,36}, {255,151,16},
			{255,139,14}, {255,111,10}, {20,230,255}, {5,232,255}, {122,73,255} };
		for (int32 I = 0; I < Count; ++I)
		{
			const float A = UE_TWO_PI * I / Count;
			const float Pos = 8.f * I / Count;
			const int K = int(Pos);
			const float Band = 15.f * FMath::Abs(FMath::Fmod(4.f * I / Count + 1, 2.f) - 1);
			Result[I] = {FVector2f(FMath::Sin(A), -FMath::Cos(A)),
				FMath::Lerp(FLinearColor(Stops[K]), FLinearColor(Stops[K+1]), Pos - K),
				Band, .5f + .5f * FMath::Cos(A * 23) * FMath::Cos(A * 7)};
		}
		return Result;
	}();
	const float Scale = (bCompactLogo ? 214.f : 526.f) / ArtWidth;
	const FVector2f Center(640, bCompactLogo ? -95.f : -1.f);
	const auto Bounds = Geometry.ToPaintGeometry();
	const int32 Glow = ++Layer, Core = ++Layer;
	for (const auto& Bar : Bars)
	{
		const int B = FMath::Min(int(Bar.Band), 14);
		const float Amp = FMath::Lerp(Spectrum[B], Spectrum[B+1], Bar.Band - B);
		const float Length = 9 + 16 * Bar.Rest + 66 * Amp * (.66f + .34f * Bar.Rest);
		const FVector2f Base = Center + Bar.Ray * ((RecordRadius + 8) * Scale);
		const FVector2f End = Base + Bar.Ray * (Length * Scale);
		if (!bCompactLogo)
			FSlateDrawElement::MakeLines(Out, Glow, Bounds, {Base, End}, ESlateDrawEffect::None,
				Bar.Color.CopyWithNewOpacity(.17f + .22f * Amp), true, 15 * Scale);
		FSlateDrawElement::MakeLines(Out, Core, Bounds, {Base, End}, ESlateDrawEffect::None,
			Bar.Color, true, FMath::Max(1.f, 7.6f * Scale));
	}
	FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(FVector2f(ArtWidth, ArtHeight) * Scale,
		FSlateLayoutTransform(Center - Hub * Scale)), &LogoBrush, ESlateDrawEffect::None);
}

// Laser motion must repaint even while the cached menu and hover target stay unchanged.
void SCrossfadePanel::SetTips(FVector2D Left, FVector2D Right)
{
	if (Tips[0] == Left && Tips[1] == Right) return;
	Tips[0] = Left;
	Tips[1] = Right;
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SCrossfadePanel::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	if (LogoBrush.GetResourceObject()) PaintLogo(Geometry, Out, Layer);
	for (const FCrossfadeCanvas::FItem& Item : Items)
	{
		Layer++;
		if (UObject* Art = Item.Art.Get())
		{
			FSlateBrush Cover;
			if (Item.Radius > 0) Cover = FSlateRoundedBoxBrush(FLinearColor::White,Item.Radius);
			Cover.SetResourceObject(Art);
			if (const auto* Texture = Cast<UTexture2D>(Art); Texture && Item.Size.X == Item.Size.Y && Texture->GetSizeX() != Texture->GetSizeY())
			{
				const FVector2f Pixels(Texture->GetSizeX(), Texture->GetSizeY());
				const FVector2f Span(FMath::Min(Pixels.X, Pixels.Y));
				const FVector2f Margin = (Pixels - Span) / (Pixels * 2.f);
				Cover.SetUVRegion(FBox2f(Margin, FVector2f(1.f) - Margin));
			}
			const auto Bounds = Geometry.ToPaintGeometry(FVector2f(Item.Size), FSlateLayoutTransform(FVector2f(Item.At)));
			if (Item.bSpin || Item.Angle != 0)
			{
				const float Angle = Item.bSpin ? float(FMath::Fmod(FPlatformTime::Seconds(), 9.0) * UE_TWO_PI / 9.0) : Item.Angle;
				FSlateDrawElement::MakeRotatedBox(Out, Layer, Bounds, &Cover, ESlateDrawEffect::None,
					Angle, TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, Item.Color);
			}
			else FSlateDrawElement::MakeBox(Out, Layer, Bounds, &Cover, ESlateDrawEffect::None, Item.Color);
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
			Font.SkewAmount = Item.Skew;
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
	// Adjacent antialiased strokes share a Slate batch.
	++Layer;
	for (const auto& Stroke : Strokes)
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Stroke.Points,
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
