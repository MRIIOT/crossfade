#include "JiggaGame.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "JiggaMeshes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

// What the player sees, hears and feels when something happens in a song.
// Flashes rise at once and fade smoothly. Nothing strobes.
namespace
{
const FLinearColor Neon[2] = { FLinearColor(1, .42f, .13f), FLinearColor(.16f, .88f, 1) };
const FLinearColor Danger(1, .16f, .26f), Barrier(1, .24f, .62f), White(.95f, .97f, 1);
FVector ToWorld(const jigga::Vec& P) { return ::ToWorld(P.X, P.Y, P.Z); }
}

void AJiggaPawn::Rumble(int32 Hand, float Strength, float Seconds)
{
	Buzz[Hand] = Seconds;
	if (APlayerController* Player = Cast<APlayerController>(GetController()))
		Player->SetHapticsByValue(.5f, Strength, Hand ? EControllerHand::Right : EControllerHand::Left);
}

void AJiggaPawn::ResetEffects()
{
	Lights.Clear();
	for (TArray<FVector>& Each : Trace) Each.Reset();
	EdgeFlash = 0;
	DropAt = GlitchAt = -100;
	LastBleep = 0;
	BuiltFor = -1;
	LastMultiplier = 1;
	bLowEnergy = false;
	Audio->Hum(0);
}

void AJiggaPawn::React(const jigga::Event& Event, double Time)
{
	using EKind = jigga::Event::EKind;
	const int32 H = Event.BladeSide;
	const FVector At = ::ToWorld(Event.Note.Position.X, Event.Note.Position.Y, FMath::Min(-.64, Event.Note.Position.Z));
	// The halves of a missed censored word leave the reaction to the word itself.
	if (Event.Kind == EKind::Block && Event.Note.Bleep && !Event.bHit) { LastMultiplier = 1; return; }
	Feedback = FString(Event.Rating).ToUpper();
	FeedbackUntil = Time + .42;
	if (Event.Kind == EKind::Wall || Event.Kind == EKind::Bomb)
	{
		const bool bWall = Event.Kind == EKind::Wall;
		Audio->Cue(bWall ? TEXT("Wall") : TEXT("Bomb"), .8f);
		EdgeFlash = 1;
		EdgeColor = bWall ? Barrier : Danger;
		FeedbackUntil = Time + .8;
		if (bWall) { Rumble(0, .7f, .16f); Rumble(1, .7f, .16f); return; }
		Rumble(H, 1, .2f);
		Lights.Burst(At, 46, 520, Danger, .7f);
		Lights.Ring(At, FVector::RightVector, FVector::UpVector, 260, .42f, 9, Danger);
		Lights.Ring(At, FVector::RightVector, FVector::UpVector, 150, .5f, 5, FLinearColor(1, .6f, .3f));
		return;
	}
	if (Event.Kind == EKind::Trail)
	{
		Audio->Cue(Event.bHit ? TEXT("Held") : TEXT("Miss"), Event.bHit ? .45f : .3f);
		if (Event.bHit) Lights.Burst(::ToWorld(Event.Note.End.X, Event.Note.End.Y, jigga::HitZ), 16, 230, Neon[Event.Note.Side], .45f);
		return;
	}
	if (Event.Kind == EKind::Bleep)
	{
		const FVector Middle = ::ToWorld(0, Event.Note.Position.Y, FMath::Min(-.64, Event.Note.Position.Z));
		FeedbackUntil = Time + .8;
		if (!Event.bHit)
		{
			// The word stays hidden, but the picture breaks up.
			GlitchAt = Time;
			Audio->Cue(TEXT("Glitch"), .7f);
			EdgeFlash = .7f;
			EdgeColor = Barrier;
			for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, .8f, .18f);
			return;
		}
		Feedback += FString::Printf(TEXT("  +%d"), Event.Points);
		Audio->Cue(TEXT("Censor"), .75f);
		for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, 1, .14f);
		for (int32 I = 0; I < 3; I++) Lights.Ring(Middle, FVector::RightVector, FVector::UpVector, 230 + I * 170, .4f + I * .12f, 11 - I * 2, I == 1 ? White : Neon[I / 2]);
		Lights.Burst(Middle, 60, 560, White, .6f);
		// The word is struck out.
		Lights.Spark(Middle, FVector(0, 1500, 0), White, .2f, 5, 0);
		Lights.Spark(Middle, FVector(0, -1500, 0), White, .2f, 5, 0);
		return;
	}
	const bool bWrong = Feedback == TEXT("WRONG WAY");
	if (!Event.bHit)
	{
		LastMultiplier = 1;
		Audio->Cue(bWrong ? TEXT("Wrong") : TEXT("Miss"), .35f);
		return;
	}
	Feedback += FString::Printf(TEXT("  +%d"), Event.Points);
	const bool bPerfect = Feedback.StartsWith(TEXT("PERFECT"));
	const FVector Swing = ToWorld(Blades[H].Tip) - ToWorld(LastBlades[H].Tip);
	Burst(Event.Note, FMath::Atan2(Blades[H].Tip.Y - LastBlades[H].Tip.Y, Blades[H].Tip.X - LastBlades[H].Tip.X));
	const TCHAR* Cuts[] = { TEXT("Cut1"), TEXT("Cut2"), TEXT("Cut3") };
	Audio->Cue(bWrong ? TEXT("Wrong") : Cuts[FMath::RandHelper(3)], .42f);
	if (bPerfect) Audio->Cue(TEXT("Perfect"), .3f);
	Rumble(H, bPerfect ? .75f : .55f, .044f);

	// Sparks fly the way the blade went, and better cuts throw more of them.
	const FLinearColor Color = Neon[Event.Note.Side];
	const FVector Way = Swing.GetSafeNormal();
	for (int32 I = 0; I < 5 + Event.Quality / 7; I++)
		Lights.Spark(At, (Way + FMath::VRand() * .75).GetSafeNormal() * FMath::FRandRange(120.f, 480.f), I % 3 ? Color : White, FMath::FRandRange(.2f, .5f), 1.1f);
	Lights.Spark(At - Way * 6, Way * 900, White, .12f, 3.2f, 0);
	if (bPerfect) Lights.Ring(At, FVector::RightVector, FVector::UpVector, 190, .26f, 5, Color);

	if (const int32 Now = Game->Multiplier(); Now != LastMultiplier)
	{
		if (Now > LastMultiplier)
		{
			Audio->Cue(TEXT("Boost"), .4f);
			for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Lights.Burst(ToWorld(Blades[Side].Tip), 14, 220, Neon[Side], .5f);
		}
		LastMultiplier = Now;
	}
}

void AJiggaPawn::DrawEffects(double Time, float Dt)
{
	const FVector Eye = Camera->GetComponentLocation();
	Lights.Begin(Eye);
	const bool bPlaying = Mode == EMode::Playing && Game;
	float Charge = 0, Drop = 0;
	int32 Balls = 0;
	bool bHolding = false;
	if (bPlaying)
	{
		// ---- The drop
		for (int32 I = 0; I < int32(Game->Drops.size()); I++)
		{
			const jigga::Drop& D = Game->Drops[I];
			const double Left = D.Time - Time;
			if (Left > 0 && Left < 3 && BuiltFor < I)
			{
				BuiltFor = I;
				Audio->Cue(TEXT("Build"), .4f, 3 - Left);
			}
			if (Left > 0 && Time > D.From) Charge = FMath::Square((Time - D.From) / (D.Time - D.From));
			if (Left <= 0 && Left > -.25 && DropAt < D.Time)
			{
				DropAt = D.Time;
				Audio->Cue(TEXT("Drop"), .7f);
				EdgeFlash = .45f;
				EdgeColor = FLinearColor(.35f, .7f, 1);
				for (int32 J = 0; J < 3; J++)
					Lights.Ring(::ToWorld(0, -1.48, -1.2), FVector::ForwardVector, FVector::RightVector, 420 + J * 260, .9f, 16, J % 2 ? Barrier : Neon[1]);
				for (int32 J = 0; J < 110; J++)
				{
					const double Side = J % 2 ? 1 : -1;
					Lights.Spark(::ToWorld(Side * FMath::FRandRange(1.3, 2.1), -1.45, FMath::FRandRange(-6.5, -1.2)),
						FVector(FMath::FRandRange(-60.f, 60.f), -Side * FMath::FRandRange(0.f, 130.f), FMath::FRandRange(350.f, 900.f)), J % 5 ? Neon[J % 4 / 2] : White, FMath::FRandRange(.6f, 1.3f), 2.6f, 420);
				}
			}
		}
		if (Time >= DropAt) Drop = FMath::Square(FMath::Clamp(1 - (Time - DropAt) / 1.4, 0.0, 1.0));
		if (Drop > 0)
			for (int32 I = 0; I < 12; I++)
			{
				const FVector Foot = ::ToWorld((I % 2 ? 1 : -1) * 2.0, -1.5, -1.8 - I / 2 * 2.1);
				Lights.Line(Foot, Foot + FVector(0, 0, 700), 26 + 40 * Drop, (I % 4 < 2 ? Neon[1] : Barrier) * Drop);
			}
		if (Charge > 0)
			for (int32 H = 0; H < 2; H++)
				if (bTracked[H] && (Setup == 2 || Setup == H) && FMath::FRand() < Dt * 90 * Charge)
				{
					// Light gathers on the blades.
					const FVector To = FMath::Lerp(ToWorld(Blades[H].Base), ToWorld(Blades[H].Tip), FMath::FRandRange(.3, 1.)), Out = FMath::VRand();
					Lights.Spark(To + Out * 55, -Out * 190, Neon[H], .34f, 1.4f, 0);
				}

		// ---- Walls
		for (const jigga::Wall& W : Game->Walls)
		{
			const double Near = FMath::Max(-150.0, Pace() * 100 * (W.From - Time)), Far = Pace() * 100 * (W.To - Time);
			if (Far < -150 || W.From - Time > 2.4) continue;
			const float Fade = FMath::Clamp((2.4 - (W.From - Time)) * 3, 0.0, 1.0);
			// The corners of its face, in centimetres right and up.
			const double L = W.Side < 0 ? -150 : W.Side > 0 ? -jigga::WallEdge * 100 : -140, R = W.Side < 0 ? jigga::WallEdge * 100 : W.Side > 0 ? 150 : 140;
			const double B = W.Side ? -150 : jigga::WallBottom * 100, T = W.Side ? 60 : 85;
			const FVector2D Corners[4] = { { L, B }, { R, B }, { R, T }, { L, T } };
			auto At = [&](int32 I, double X) { return FVector(X, Corners[I % 4].X, Corners[I % 4].Y); };
			const FLinearColor Glass = Barrier * (.3f * Fade), Edge = Barrier * Fade;
			Lights.Quad(At(0, Near), At(1, Near), At(2, Near), At(3, Near), Glass);
			for (int32 I = 0; I < 4; I++)
			{
				Lights.Quad(At(I, Near), At(I + 1, Near), At(I + 1, Far), At(I, Far), Glass * .7f);
				Lights.Line(At(I, Near), At(I + 1, Near), 7, Edge);
				Lights.Line(At(I, Near), At(I, Far), 5, Edge);
				Lights.Line(At(I, Far), At(I + 1, Far), 4, Edge * .7f);
			}
			// Arrows run toward the open side.
			if (Near < 0) continue;
			const FVector Out = W.Side ? FVector(0, -W.Side, 0) : FVector(0, 0, -1), Along = W.Side ? FVector(0, 0, 1) : FVector(0, 1, 0);
			const FVector Middle = W.Side ? FVector(Near - 1, W.Side * 32, -20) : FVector(Near - 1, 0, 10);
			for (int32 I = 0; I < 3; I++)
			{
				const FVector Tip = Middle + Out * (I * 13 - 8);
				const FLinearColor Bright = White * Fade * (.45f + .55f * FMath::Square(FMath::Frac(Time * 1.6 - I / 3. + 1)));
				Lights.Line(Tip, Tip - Out * 10 + Along * 14, 4.5f, Bright);
				Lights.Line(Tip, Tip - Out * 10 - Along * 14, 4.5f, Bright);
			}
		}

		// ---- Bombs
		for (const jigga::Bomb& Each : Game->Bombs)
		{
			if (Each.Time > Time + jigga::Lead || Balls == Bombs.Num()) break;
			const FVector At = ToWorld(Each.Position);
			const float Size = FMath::Clamp((jigga::Lead - (Each.Time - Time)) * 4, .01, 1.);
			Bombs[Balls]->SetWorldLocationAndRotation(At, FRotator(Time * 90 + Each.Id * 50, Time * 130, 0));
			Bombs[Balls]->SetWorldScale3D(FVector(Size));
			Bombs[Balls++]->SetVisibility(true);
			Lights.Glow(At, 95 * Size, Danger * (.6f + .2f * FMath::Sin(Time * 7)));
		}

		// ---- Censored words
		for (const jigga::Note& N : Game->Visible)
		{
			if (!N.Bleep) continue;
			if (N.Bleep > LastBleep) { LastBleep = N.Bleep; Audio->Cue(TEXT("Crackle"), .3f); }
			const double Eta = N.Time - Time;
			const float Size = FMath::Clamp((jigga::Lead - Eta) * 4, .01, 1.) * jigga::CubeSize * 50;
			const FVector At = ToWorld(N.Position) - FVector(Size + 1.5, 0, 0);
			auto On = [&](double Y, double Z) { return At + FVector(0, Y * Size, Z * Size); };
			// #! across the two halves, in light.
			if (N.Side == jigga::Left)
				for (const double Off : { -.28, .28 })
				{
					Lights.Line(On(Off - .1, -.62), On(Off + .1, .62), 4, White);
					Lights.Line(On(-.62, Off), On(.62, Off), 4, White);
				}
			else
			{
				Lights.Line(On(0, -.12), On(0, .66), 6, White);
				Lights.Line(On(0, -.58), On(0, -.44), 7, White);
			}
			// Sparks crawl around the outside, never quite settling.
			const double Out = N.Side ? 1 : -1;
			const FVector2D Edge[] = { { -Out, 1 }, { Out, 1 }, { Out, -1 }, { -Out, -1 } };
			for (int32 I = 0; I < 3; I++)
			{
				FVector Last = On(Edge[I].X, Edge[I].Y);
				for (int32 J = 1; J <= 5; J++)
				{
					const FVector2D P = FMath::Lerp(Edge[I], Edge[I + 1], J / 5.);
					const double Wave = J == 5 ? 0 : .1 * FMath::Sin(Time * 17 + J * 2.4 + I * 1.7 + N.Side);
					const FVector Next = On(P.X * (1.04 + Wave), P.Y * (1.04 + Wave));
					Lights.Line(Last, Next, 4, FMath::Lerp(White, Neon[N.Side], J / 5.f));
					Last = Next;
				}
			}
			if (FMath::FRand() < Dt * 26) Lights.Spark(On(Out, FMath::FRandRange(-1., 1.)), FVector(0, Out * 160, FMath::FRandRange(-90.f, 90.f)), White, .25f, 1.2f, 0);
		}

		// ---- Trails to follow
		auto Ribbon = [&](const jigga::Note& N, bool bActive, bool bOn)
		{
			const double From = FMath::Max(Time, N.Time), To = FMath::Min(N.Time + N.Hold, Time + 2.1);
			if (To - From < .01) return;
			const FLinearColor Color = Neon[N.Side] * (bOn ? 1.f : bActive ? .45f : .7f);
			auto At = [&](double When) { const jigga::Vec P = jigga::Follow(N, When); return ::ToWorld(P.X, P.Y, FMath::Min(-.6, jigga::HitZ + N.Speed * (Time - When))); };
			constexpr int32 Steps = 18;
			FVector Last = At(From);
			for (int32 I = 1; I <= Steps; I++)
			{
				const FVector Next = At(FMath::Lerp(From, To, double(I) / Steps)), Wide(0, 8, 0), Tall(0, 0, 8);
				Lights.Quad(Last - Wide, Last + Wide, Next + Wide, Next - Wide, Color, FJiggaLights::Ribbon);
				Lights.Quad(Last - Tall, Last + Tall, Next + Tall, Next - Tall, Color, FJiggaLights::Ribbon);
				Lights.Line(Last, Next, 3, White * (bOn ? .9f : .35f));
				Last = Next;
			}
			if (!bOn) return;
			bHolding = true;
			Lights.Glow(At(From), 38, Neon[N.Side]);
			if (FMath::FRand() < Dt * 60) Lights.Spark(At(From), FMath::VRand() * 200, FMath::RandBool() ? White : Neon[N.Side], .3f, 1);
			if (Buzz[N.Side] <= 0) Rumble(N.Side, .18f, .05f);
		};
		for (const jigga::Note& N : Game->Visible) if (N.Hold > 0 && !N.bEcho) Ribbon(N, false, false);
		for (const jigga::Game::Trail& Each : Game->Trails) Ribbon(Each.Note, true, Each.bOn);

		// ---- Light left behind by the blades
		for (int32 H = 0; H < 2; H++)
		{
			TArray<FVector>& Past = Trace[H];
			if (!bTracked[H] || (Setup != 2 && Setup != H)) { Past.Reset(); continue; }
			const FVector Tip = ToWorld(Blades[H].Tip), Low = FMath::Lerp(ToWorld(Blades[H].Base), Tip, .45);
			Past.Insert({ Tip, Low }, 0);
			Past.SetNum(FMath::Min(Past.Num(), 20));
			for (int32 I = 0; I + 3 < Past.Num(); I += 2)
			{
				const double Moved = FVector::Dist(Past[I], Past[I + 2]);
				if (Moved < 1.5 || Moved > 120) continue;
				const float Fade = FMath::Square(1 - I / 20.f) * FMath::Clamp(Moved / 14, 0., 1.);
				Lights.Quad(Past[I], Past[I + 1], Past[I + 3], Past[I + 2], Neon[H] * (.42f * Fade));
				Lights.Line(Past[I], Past[I + 2], 4, Neon[H] * Fade);
			}
		}

		// ---- Running out of energy
		if (Mods().bEnergy)
		{
			if (Game->Energy < .2 && !bLowEnergy) { bLowEnergy = true; Audio->Cue(TEXT("Low"), .5f); }
			else if (Game->Energy > .3) bLowEnergy = false;
		}
		if (Game->bInWall) { EdgeFlash = FMath::Max(EdgeFlash, .6f); EdgeColor = Barrier; }
		else if (bLowEnergy && EdgeFlash < .22f) { EdgeFlash = .22f; EdgeColor = Danger; }
	}
	for (; Balls < Bombs.Num(); Balls++) Bombs[Balls]->SetVisibility(false);
	Audio->Hum(bHolding ? .35f : 0);

	// Glow around the edge of sight.
	if (EdgeFlash > .01f)
	{
		const FTransform View = Camera->GetComponentTransform();
		auto At = [&](double X, double Y) { return View.TransformPosition(FVector(45, X, Y)); };
		const FLinearColor Color = EdgeColor * EdgeFlash;
		for (const double Side : { -1., 1. })
		{
			Lights.Quad(At(Side * 28, -60), At(Side * 72, -60), At(Side * 72, 60), At(Side * 28, 60), Color, FJiggaLights::Ribbon);
			Lights.Quad(At(-60, Side * 28), At(-60, Side * 72), At(60, Side * 72), At(60, Side * 28), Color, FJiggaLights::Ribbon);
		}
		EdgeFlash *= FMath::Exp(-Dt * 3.5f);
	}
	// A missed word tears the picture into bands that slide apart and fade.
	if (const double Since = Time - GlitchAt; bPlaying && Since >= 0 && Since < .55)
	{
		const FTransform View = Camera->GetComponentTransform();
		const float Fade = FMath::Square(1 - Since / .55);
		for (int32 I = 0; I < 9; I++)
		{
			const double Z = -26 + I * 6.4 + 2 * FMath::Sin(I * 2.1), Tall = .5 + .5 * (I * 7 % 4), Slide = FMath::Sin(I * 3.7) * 60 * Since, Wide = 14 + I * 11 % 23;
			auto At = [&](double Y, double Up) { return View.TransformPosition(FVector(60, Slide + Y, Up)); };
			Lights.Quad(At(-Wide, Z), At(Wide, Z), At(Wide, Z + Tall), At(-Wide, Z + Tall), (I % 3 ? Neon[I % 2] : Barrier) * (.5f * Fade));
		}
	}
	Lights.End(Dt);
	MostLights = FMath::Max(MostLights, Lights.Count());

	for (int32 I = 0; I < 2; I++)
	{
		Arena[I]->SetScalarParameterValue(TEXT("Charge"), Charge);
		Arena[I]->SetScalarParameterValue(TEXT("Drop"), Drop);
		BeamSkins[I]->SetVectorParameterValue(TEXT("Tint"), (I ? FLinearColor(.01f, .77f, 1) : FLinearColor(1, .23f, .035f)) * (1 + 1.2f * Charge + .8f * Drop));
	}
	BuildUp = Charge;
}
