#include "CrossfadeGame.h"
#include "Camera/CameraComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/IInputInterface.h"
#include "CrossfadeMeshes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

// What the player sees, hears and feels when something happens in a song.
// Flashes rise at once and fade smoothly. Nothing strobes.
// The color of each saber. The player chooses them.
extern FLinearColor Neon[2], BladeTint[2];
namespace
{
const FLinearColor Danger(1, .16f, .26f), Barrier(1, .24f, .62f), White(.95f, .97f, 1);
FVector ToWorld(const crossfade::Vec& P) { return ::ToWorld(P.X, P.Y, P.Z); }
// What color each world turns as a combo grows. Only the hue counts: nothing gets brighter or darker.
// The opposite of a world's own color would only turn it gray, so none of these is.
// A combo takes these in turn.
constexpr int32 ToneCount = 4;
const FLinearColor Tones[ACrossfadePawn::WorldCount][ToneCount] = {
	{ { 1.f, .30f, .95f }, { .30f, .45f, 1.f }, { .12f, .85f, .90f }, { 1.f, .60f, .18f } },   // Nightfall: magenta, ultraviolet, teal, a sun
	{ { .10f, .80f, 1.f }, { 1.f, .20f, .70f }, { .55f, .28f, 1.f }, { 1.f, .48f, .12f } },    // Neon City: cyan, pink, violet, amber
	{ { .15f, 1.f, .55f }, { .15f, .60f, 1.f }, { .50f, .30f, 1.f }, { .95f, .22f, 1.f } },    // Aurora: green, ice, violet, magenta
	{ { .10f, .50f, 1.f }, { .42f, .25f, 1.f }, { .90f, .20f, 1.f }, { .10f, 1.f, .60f } },    // Deep Reef: sapphire, violet, orchid, emerald
	{ { 1.f, .40f, .40f }, { 1.f, .28f, .75f }, { .60f, .28f, 1.f }, { 1.f, .70f, .25f } },    // Sky Temple: coral, rose, dusk, gold
};
}

void ACrossfadePawn::Rumble(int32 Hand, float Strength, float Seconds, float Hz)
{
	FBuzz& Now = Buzz[Hand];
	if (Now.Left > 0 && Now.Strength * Now.Left / Now.Seconds > Strength) return;
	Now = { Strength, Seconds, Seconds, Hz };
}

void ACrossfadePawn::SendRumble(float Dt)
{
	IInputInterface* Input = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetInputInterface() : nullptr;
	for (int32 H = 0; H < 2; H++)
	{
		// Hit hard, hold for most of it, then fade.
		FBuzz& Now = Buzz[H];
		const float Pulse = Now.Left > 0 ? Now.Strength * FMath::Min(1.f, 3 * Now.Left / Now.Seconds) : 0;
		const bool bPulse = Pulse >= Humming[H];
		const float Power = FMath::Clamp(FMath::Max(Pulse, Humming[H]), 0.f, 1.f);
		// Unreal's own call allows only 1 Hz, and one frame. So set the real pitch, every frame.
		if (Input && (Power > .01f || bBuzzing[H]))
		{
			FHapticFeedbackValues Values;
			Values.Amplitude = Power > .01f ? Power : 0;
			Values.Frequency = Power > .01f ? (bPulse ? Now.Hz : HummingHz[H]) : 0;
			Input->SetHapticFeedbackValues(0, int32(H ? EControllerHand::Right : EControllerHand::Left), Values);
		}
		bBuzzing[H] = Power > .01f;
		Now.Left -= Dt;
		Humming[H] = 0;
	}
}

void ACrossfadePawn::Surge(float Strength)
{
	Sweep = FMath::Max(Sweep, Strength);
	for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, 1, .16f + .14f * Strength, 0);
	Lights.Ring(::ToWorld(0, -1.48, -1.2), FVector::ForwardVector, FVector::RightVector, 700, .8f, 14, Neon[1]);
	// Fountains of light along both rails.
	for (int32 I = 0; I < int32(50 * Strength); I++)
	{
		const double Side = I % 2 ? 1 : -1;
		Lights.Spark(::ToWorld(Side * 1.5, -1.45, -1.5 - I / 2 % 5 * 1.6), FVector(FMath::FRandRange(-40.f, 40.f), Side * FMath::FRandRange(-20.f, 90.f), FMath::FRandRange(300.f, 650.f)),
			I % 5 ? Neon[I % 2] : White, FMath::FRandRange(.5f, 1.1f), 2.2f, 420);
	}
}

void ACrossfadePawn::ResetEffects()
{
	Lights.Clear();
	for (TArray<FPose>& Each : Trace) Each.Reset();
	Shows.Reset();
	Wonder = {};
	ComboStage = 0;
	Vivid = Rush = 0;
	EdgeFlash = Heat = Blaze = Sweep = Bang = Reward = Glory = Chorus = Throb = 0;
	Swell = .5f;
	PeakAt = -100;
	Fired = -100;
	LastCutTime = -100;
	for (FBuzz& Each : Buzz) Each = {};
	DropAt = ShowAt = GlitchAt = -100;
	LastBleep = 0;
	BuiltFor = -1;
	LastMultiplier = 1;
	bLowEnergy = false;
	Audio->Hum(0);
}

/** The start of each set's file names, in the order Settings shows them. */
static const TCHAR* const HitSets[] = { TEXT("Slice"), TEXT(""), TEXT("Drum") };

/** The sound of one good cut. An early one waits for the beat, so that it sounds like part of the song. */
void ACrossfadePawn::PlayHit(const crossfade::Note& Note, bool bPerfect, bool bPair)
{
	// No two in a row are the same.
	LastHit = (LastHit + 1 + FMath::RandHelper(3)) % 4;
	float Gain = bPerfect ? .8f : .7f;
	if (HitSound == 1)
	{
		// A filter sweeps across the song the way the blade went, over a quiet slice.
		const double Up = Note.Flow >= 0 ? crossfade::Direction(Note.Flow).Y : 0;
		Audio->Filter(bPair ? 1 : bPerfect ? .85f : .65f, Up > .1 ? 1 : Up < -.1 ? -1 : 0, bPair ? .6f : bPerfect ? .4f : 0, 30 / Current().Beat.Bpm, Note.Time);
		Gain = bPerfect ? .55f : .5f;
	}
	else Audio->Duck(.12f, Note.Time);
	Audio->Cue(*FString::Printf(TEXT("%s%s%d"), HitSets[HitSound], bPerfect ? TEXT("Clean") : TEXT("Hit"), LastHit + 1), Gain, 0, Note.Side ? .22f : -.22f, FMath::FRandRange(.97f, 1.03f), Note.Time);
}

/** Let the player hear the chosen sound. No song is loaded in Settings, so the filter has a clip of its own. */
void ACrossfadePawn::TryHit()
{
	Audio->Cue(HitSound == 1 ? TEXT("FilterTry") : *FString::Printf(TEXT("%sClean1"), HitSets[HitSound]), .8f);
}

void ACrossfadePawn::React(const crossfade::Event& Event, double Time)
{
	using EKind = crossfade::Event::EKind;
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
		if (bWall) { Rumble(0, 1, .35f, 0); Rumble(1, 1, .35f, 0); return; }
		Rumble(H, 1, .5f, 0);
		Lights.Burst(At, 46, 520, Danger, .7f);
		Lights.Ring(At, FVector::RightVector, FVector::UpVector, 260, .42f, 9, Danger);
		Lights.Ring(At, FVector::RightVector, FVector::UpVector, 150, .5f, 5, FLinearColor(1, .6f, .3f));
		return;
	}
	if (Event.Kind == EKind::Trail)
	{
		Audio->Cue(Event.bHit ? TEXT("Held") : TEXT("Miss"), Event.bHit ? .45f : .3f);
		Rumble(Event.Note.Side, Event.bHit ? 1 : .4f, Event.bHit ? .18f : .08f, 0);
		if (Event.bHit) Lights.Burst(ToWorld(crossfade::Follow(Event.Note, Time)), 16, 230, Neon[Event.Note.Side], .45f);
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
			for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, 1, .3f, 0);
			return;
		}
		Feedback += FString::Printf(TEXT("  +%d"), Event.Points);
		Audio->Cue(TEXT("Censor"), .75f);
		for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, 1, .3f, 0);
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
		if (bTracked[Event.Note.Side]) Rumble(Event.Note.Side, .4f, .07f, 0);
		return;
	}
	Feedback += FString::Printf(TEXT("  +%d"), Event.Points);
	const bool bPerfect = Feedback.StartsWith(TEXT("PERFECT"));
	const FVector Swing = ToWorld(Blades[H].Tip) - ToWorld(LastBlades[H].Tip);
	Burst(Event.Note, FMath::Atan2(Blades[H].Tip.Y - LastBlades[H].Tip.Y, Blades[H].Tip.X - LastBlades[H].Tip.X));
	if (bWrong) Audio->Cue(TEXT("Wrong"), .5f);
	else PlayHit(Event.Note, bPerfect, Event.Note.Time == LastCutTime);
	Rumble(H, bWrong ? .5f : 1, bWrong ? .08f : bPerfect ? .2f : .15f, 0);
	if (Event.Note.Time == LastCutTime && !Event.Note.Bleep)
	{
		// Both of a pair: one deep hit, with light between them.
		Audio->Cue(*FString::Printf(TEXT("%sDouble%d"), HitSets[HitSound], FMath::RandRange(1, 2)), .8f, 0, 0, 1, Event.Note.Time);
		for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, 1, .32f, 0);
		Audio->Duck(.25f, Event.Note.Time);
		Bang = 1;
		const FVector Middle = (At + LastCutAt) / 2;
		Lights.Spark(Middle, (At - LastCutAt) * 7, White, .22f, 6, 0);
		Lights.Spark(Middle, (LastCutAt - At) * 7, White, .22f, 6, 0);
		for (int32 I = 0; I < 2; I++) Lights.Ring(Middle, FVector::RightVector, FVector::UpVector, 300 + I * 160, .38f, 9 - I * 3, Neon[I]);
		Sweep = FMath::Max(Sweep, .8f);
	}
	LastCutTime = Event.Note.Time;
	LastCutAt = At;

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
			if (ComboWorld) Surge(.4f + .15f * Now);
			for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Lights.Burst(ToWorld(Blades[Side].Tip), 14, 220, Neon[Side], .5f);
		}
		LastMultiplier = Now;
	}
	else if (Game->Combo % 10 == 0)
	{
		// Every ten in a row send a wave through the world, each larger than the last.
		const float Strength = FMath::Min(1.f, Game->Combo / 60.f);
		Audio->Cue(TEXT("Boost"), .25f + .15f * Strength);
		if (HitSound == 1) Audio->Filter(1, 1, .5f + .5f * Strength, 30 / Current().Beat.Bpm, Event.Note.Time);
		else Audio->Cue(*FString::Printf(TEXT("%sDouble1"), HitSets[HitSound]), .35f + .3f * Strength, 0, 0, .85f, Event.Note.Time);
		Feedback = FString::Printf(TEXT("%d STREAK"), Game->Combo);
		FeedbackUntil = Time + 1;
		if (ComboWorld)
		{
			Surge(.5f + .5f * Strength);
			Bang = 1;
		}
	}
}

/** Start the thing this world does when there is something to celebrate, ahead and to one side of the lanes. */
void ACrossfadePawn::Celebrate(double Time, double Side, float Size)
{
	if (!Wonder.bFollowed) return; // Nothing competes with a great sight
	static int32 Turn = 0;
	const FLinearColor Colors[] = { Neon[0], Neon[1], Barrier, FLinearColor(1, .75f, .25f) };
	const FLinearColor Color = Colors[++Turn % 4];
	// Where each belongs: comets come down far off, lasers start above the street, curtains and jellyfish rise, and suns hang in the sky.
	const struct { double Near, Wide, From, To, High; } Spots[] = { { 6, 11, 22, 30, 14 }, { 2.4, 3.6, 15, 22, 3.5 }, { 6, 10, 15, 22, .8 }, { 4.5, 7.5, 11, 16, -.6 }, { 4.5, 9, 24, 32, 8 } };
	const auto& Spot = Spots[Place];
	const double Out = FMath::FRandRange(Spot.Near, Spot.Wide), Far = FMath::FRandRange(Spot.From, Spot.To);
	if (Shows.Num() >= 7) Shows.RemoveAt(0);
	Shows.Add({ ::ToWorld(Side * Out, Spot.High + FMath::FRandRange(0., 1.5), -Far), Color, Time, Size, Turn });
	const FVector At = Shows.Last().At;
	if (Place == 2) // Snow is thrown up, and glitters as it settles.
		for (int32 I = 0; I < 14; I++) Lights.Spark(At + FVector(0, FMath::FRandRange(-350.f, 350.f), -150), FVector(0, FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(250.f, 700.f)), I % 3 ? FLinearColor(.75f, .92f, 1) : Color, FMath::FRandRange(.9f, 1.8f), 12, 160);
	if (Place == 3) // Bubbles
		for (int32 I = 0; I < 16; I++) Lights.Spark(At + FMath::VRand() * 160, FVector(0, FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(120.f, 420.f)), FLinearColor(.45f, .85f, .95f), FMath::FRandRange(1.f, 2.2f), 14, -170);
	if (Place == 4) // Petals
		for (int32 I = 0; I < 22; I++)
		{
			const double A = UE_DOUBLE_TWO_PI * I / 22;
			Lights.Spark(At, FVector(0, FMath::Cos(A), FMath::Sin(A)) * FMath::FRandRange(350.f, 650.f), I % 2 ? FLinearColor(1, .62f, .72f) : FLinearColor(1, .82f, .45f), FMath::FRandRange(1.2f, 2.2f), 24, 90);
		}
}

void ACrossfadePawn::DrawShows(double Time)
{
	const double Lives[] = { 1.7, 1.5, 2.6, 3.2, 2.2 };
	Shows.RemoveAll([&](const FShow& S) { return Time - S.Born > Lives[Place] || Time < S.Born - .1; });
	for (const FShow& S : Shows)
	{
		const double Age = FMath::Max(0., Time - S.Born), T = Age / Lives[Place], Side = S.At.Y < 0 ? -1 : 1;
		// Quick to arrive and slow to leave. The light's own curve makes this fall faster than it looks here.
		const float Fade = FMath::Min(1., Age * 7) * FMath::Pow(1 - T, .55);
		auto Wobble = [&](int32 I) { return FMath::Frac(FMath::Sin((S.Turn * 7 + I) * 12.9898) * 43758.5453); };
		if (Place == 0)
		{
			// Nightfall: comets fall past the planet, side by side.
			for (int32 I = 0; I < 5; I++)
			{
				const double Late = Age - .12 * I;
				if (Late < 0) continue;
				const FVector Way = FVector(.15, Side * (.55 + .1 * Wobble(I)), -.62).GetSafeNormal();
				const FVector Head = S.At + FVector(300 * (Wobble(I + 9) - .5), Side * -350 + 420 * (I - 2), 260 * Wobble(I + 5)) + Way * (1250 * Late);
				FVector Tail[7];
				for (int32 J = 0; J < 7; J++) Tail[J] = Head - Way * (J * FMath::Min(130., 320 * Late + 6));
				const float Lit = FMath::Min(1., Late * 6) * FMath::Clamp((Lives[0] - Age) * 1.8, 0., 1.);
				Lights.Band(Tail, 110 * S.Size, S.Color * Lit);
				Lights.Band(MakeArrayView(Tail, 5), 48 * S.Size, FMath::Lerp(S.Color, White, .7f) * Lit);
				Lights.Glow(Head, 330 * S.Size, FMath::Lerp(S.Color, White, .35f) * Lit);
			}
		}
		else if (Place == 1)
		{
			// Neon City: a fan of lasers opens from a rooftop, under a hologram that unfolds.
			const double Open = 1 - FMath::Exp(-Age * 5);
			for (int32 I = 0; I < 7; I++)
			{
				const double A = (I - 3) * .20 * Open - Side * .15 + .10 * FMath::Sin(Age * 3);
				Lights.Line(S.At, S.At + FVector(300, 2600 * FMath::Sin(A), 2600 * FMath::Cos(A)), 60, (I % 2 ? S.Color : Neon[S.Turn % 2]) * Fade);
			}
			Lights.Glow(S.At, 420, S.Color * Fade);
			for (int32 K = 0; K < 3; K++)
			{
				const double R = (130 + 120 * K) * S.Size * Open, Spin = (K % 2 ? -1 : 1) * Age * .8;
				auto Corner = [&](int32 I) { const double A = Spin + UE_DOUBLE_TWO_PI * I / 6; return S.At + FVector(-150, R * FMath::Cos(A), 420 + R * FMath::Sin(A)); };
				for (int32 I = 0; I < 6; I++) Lights.Line(Corner(I), Corner(I + 1), 46, FMath::Lerp(S.Color, White, K ? .1f : .5f) * Fade);
			}
		}
		else if (Place == 2)
		{
			// Aurora: a curtain of light unrolls from the snow.
			constexpr int32 Folds = 14;
			const FLinearColor Low = FMath::Lerp(FLinearColor(.25f, 1, .60f), S.Color, .35f) * (.9f * Fade), Tip = S.Color * (.62f * Fade);
			const double Tall = 1150 * S.Size * (1 - FMath::Exp(-Age * 3)), Wide = 700 * S.Size * (1 - FMath::Exp(-Age * 4));
			auto Foot = [&](int32 I)
			{
				const double U = 2. * I / Folds - 1;
				return S.At + FVector(110 * FMath::Sin(U * 5 + Age * 2.2 + S.Turn), U * Wide, 60 * FMath::Sin(U * 3.4 - Age * 1.6));
			};
			for (int32 I = 0; I < Folds; I++)
			{
				const FVector A = Foot(I), B = Foot(I + 1);
				auto Up = [&](int32 J, double Part) { return FVector(0, 0, Tall * Part * (.72 + .28 * FMath::Sin(J * 1.9 + Age * 3))); };
				auto Edge = [&](int32 J) { return float(FMath::Sin(UE_DOUBLE_PI * J / Folds)); };
				const FLinearColor None(0, 0, 0);
				Lights.Sheet(A - FVector(0, 0, 70), B - FVector(0, 0, 70), B, A, None, None, Low * Edge(I + 1), Low * Edge(I));
				Lights.Sheet(A, B, B + Up(I + 1, .45), A + Up(I, .45), Low * Edge(I), Low * Edge(I + 1), Tip * Edge(I + 1), Tip * Edge(I));
				Lights.Sheet(A + Up(I, .45), B + Up(I + 1, .45), B + Up(I + 1, 1), A + Up(I, 1), Tip * Edge(I), Tip * Edge(I + 1), None, None);
			}
		}
		else if (Place == 3)
		{
			// Deep Reef: a glowing jellyfish swims up, pushing with its bell.
			const double Push = FMath::Sin(Age * 5.5), R = 190 * S.Size * (1 + .16 * Push), Tall = 170 * S.Size * (1 - .14 * Push);
			const FVector Rim = S.At + FVector(0, 40 * FMath::Sin(Age * 1.3 + S.Turn), 260 * Age - 26 * Push);
			const FLinearColor Skin = FMath::Lerp(S.Color, FLinearColor(.35f, .95f, 1), .3f) * Fade;
			auto Bell = [&](int32 I, double Up) { const double A = UE_DOUBLE_TWO_PI * I / 10, W = R * FMath::Cos(Up * UE_DOUBLE_HALF_PI); return Rim + FVector(W * FMath::Cos(A), W * FMath::Sin(A), Tall * FMath::Sin(Up * UE_DOUBLE_HALF_PI)); };
			for (int32 I = 0; I < 10; I++)
			{
				for (int32 J = 0; J < 3; J++) Lights.Line(Bell(I, J / 3.), Bell(I, (J + 1) / 3.), 34, Skin * .85f);
				Lights.Line(Bell(I, 0), Bell(I + 1, 0), 44, FMath::Lerp(Skin, White * Fade, .3f));
			}
			Lights.Glow(Rim + FVector(0, 0, Tall * .45), R * 3.4, Skin * .8f);
			for (int32 I = 0; I < 5; I++)
			{
				const double A = UE_DOUBLE_TWO_PI * I / 5 + S.Turn;
				FVector Arm[6];
				for (int32 J = 0; J < 6; J++)
					Arm[J] = Rim + FVector(R * .55 * FMath::Cos(A), R * .55 * FMath::Sin(A) + 6 * J * FMath::Sin(Age * 4 - J * .9 + I), -J * 78 * S.Size);
				Lights.Band(Arm, 38, Skin);
			}
		}
		else
		{
			// Sky Temple: a sun opens behind the columns, and its rays turn slowly.
			const double R = 330 * S.Size * (1 - FMath::Exp(-Age * 5));
			const FLinearColor Gold = FMath::Lerp(FLinearColor(1, .72f, .28f), S.Color, .25f);
			auto At = [&](double A, double Far) { return S.At + FVector(0, Far * FMath::Cos(A), Far * FMath::Sin(A)); };
			for (int32 I = 0; I < 16; I++)
			{
				const double A = UE_DOUBLE_TWO_PI * I / 16 + Age * .35 * Side;
				Lights.Line(At(A, R * 1.15), At(A, R * (I % 2 ? 1.7 : 2.5)), I % 2 ? 60 : 95, Gold * Fade);
			}
			for (int32 I = 0; I < 24; I++)
				for (const double Each : { .72, 1. })
					Lights.Line(At(UE_DOUBLE_TWO_PI * I / 24, R * Each), At(UE_DOUBLE_TWO_PI * (I + 1) / 24, R * Each), Each < 1 ? 44 : 75, FMath::Lerp(Gold, White, Each < 1 ? .5f : .1f) * Fade);
			Lights.Glow(S.At, R * 3.4, Gold * (.85f * Fade));
		}
	}
}

/** At every 50 in a row, something vast crosses the sky ahead, larger each time up to the last stage. It stays above the blocks. */
void ACrossfadePawn::DrawWonder(double Time)
{
	constexpr double Life = 5;
	double Age = Time - Wonder.Born;
#if !UE_BUILD_SHIPPING
	// -CrossfadeWonder=.8 films it at every .8 seconds of its life, however slowly the computer runs.
	if (float Step = 0; bDemo && Mode == EMode::Playing && FParse::Value(*DemoOptions, TEXT("CrossfadeWonder="), Step)) Age = Step * (Filmed + 1);
#endif
	Awe = 0;
	if (Age < 0 || Age > Life) return;
	const int32 Stage = FMath::Min(Wonder.Stage, crossfade::Game::Stages);
	const double Side = Wonder.Stage % 2 ? 1 : -1, Size = .70 + .14 * Stage;
	const float Fade = FMath::SmoothStep(0., .5, Age) * (1 - FMath::SmoothStep(Life - 1.2, Life, Age));
	Awe = Fade; // The world dims for it
	const FLinearColor Hue = Tones[Place][(Wonder.Stage - 1) % ToneCount], Pale = FMath::Lerp(Hue, White, .55f);
	auto Turn = [](double A) { return FVector(0, FMath::Cos(A), FMath::Sin(A)); };
	if (Place == 0)
	{
		// Nightfall: a great comet crosses from one side to the other, with one more behind it for each stage.
		for (int32 I = 0; I < Stage; I++)
		{
			const double Late = Age - .45 * I, Big = I ? .5 : 1;
			if (Late < 0) continue;
			auto Where = [&](double T) { const double U = T / 2.6 - 1; return FVector(4200 + 500 * I, Side * 4300 * U, 1450 + 190 * (I % 4) - 900 * U - 200 * U * U); };
			FVector Tail[22];
			for (int32 J = 0; J < 22; J++) Tail[J] = Where(Late - J * .055 * FMath::Min(1., Late * 1.5));
			Lights.Band(Tail, 1000 * Big * Size, Hue * (.7f * Fade));
			Lights.Band(MakeArrayView(Tail, 15), 420 * Big * Size, Pale * Fade);
			for (const double Off : { -1., 1. })
			{
				FVector Wisp[16];
				for (int32 J = 0; J < 16; J++) Wisp[J] = Tail[J] + FVector(0, 0, Off * (18 * J + 30 * FMath::Sin(J * .7 - Age * 5)) * Big);
				Lights.Band(Wisp, 90 * Big, Pale * (.5f * Fade));
			}
			Lights.Glow(Tail[0], 2400 * Big * Size, Hue * Fade);
			Lights.Glow(Tail[0], 1000 * Big * Size, White * Fade);
		}
	}
	else if (Place == 1)
	{
		// Neon City: arches of light span the rooftops and race up the street, making a tunnel of it.
		constexpr int32 Sides = 16;
		constexpr double Gap = 420, Deep = 16 * Gap;
		for (int32 I = 0; I < 16; I++)
		{
			const double Run = I * Gap - 1250 * Age, X = Run - Deep * FMath::FloorToDouble(Run / Deep);
			// They light up from the far end, and none pops in or out.
			const float Lit = Fade * FMath::SmoothStep(120., 700., X) * (1 - FMath::SmoothStep(Deep - 1500, Deep - 100, X)) * FMath::Clamp(float(Age * 3 - (Deep - X) / 3500), 0.f, 1.f);
			if (Lit < .02f) continue;
			const int32 Nth = I % 4;
			const FLinearColor Glass = Nth == 0 ? Hue : Nth == 2 ? Pale : Neon[Nth / 2];
			auto Rim = [&](int32 K, double Out) { const double A = UE_DOUBLE_PI * K / Sides; return FVector(X, (455 + Out) * FMath::Cos(A), 190 + (430 * Size + Out) * FMath::Sin(A)); };
			for (int32 K = 0; K < Sides; K++)
			{
				Lights.Line(Rim(K, 0), Rim(K + 1, 0), 90 * Size, Glass * (.85f * Lit));
				Lights.Line(Rim(K, 0), Rim(K + 1, 0), 26, FMath::Lerp(Glass, White, .75f) * Lit);
				// Bars stand up from every other arch, and in a long combo from all of them, and dance like a meter.
				if ((Nth % 2 == 0 || Stage > 3) && K && K < Sides) Lights.Line(Rim(K, 45), Rim(K, 45 + 150 * Size * FMath::Square(FMath::Sin(K * 1.3 + I + Age * 6))), 34, Glass * (.8f * Lit));
			}
		}
	}
	else if (Place == 2)
	{
		// Aurora: a crown opens high ahead, and its rays reach across the whole sky.
		constexpr int32 Folds = 56;
		const FVector Top(3600, Side * 250, 1650);
		const double Open = 1 - FMath::Exp(-Age * 1.5);
		const FLinearColor Low = FMath::Lerp(FLinearColor(.30f, 1, .62f), Hue, .12f), None(0, 0, 0);
		for (int32 Layer = 0; Layer < 2; Layer++)
		{
			auto Spot = [&](int32 I, double Far)
			{
				const double A = UE_DOUBLE_TWO_PI * I / Folds + (Layer ? -.06 : .05) * Age;
				const double In = (Layer ? 420 : 260) * (1 + .05 * FMath::Sin(I * UE_DOUBLE_TWO_PI * 5 / Folds + Age * 1.6 + Layer * 2));
				return Top + Turn(A) * (In * Size * Open + Far * Open);
			};
			// Rays differ in length and brightness, and the light runs around them. Those pointing at the track stay short.
			auto Long = [&](int32 I) { const int32 J = I % Folds; const double Down = FMath::Clamp(.62 + .8 * FMath::Sin(UE_DOUBLE_TWO_PI * J / Folds), .16, 1.); return (1700 + 1300 * FMath::Square(.5 + .5 * FMath::Sin(UE_DOUBLE_TWO_PI * J / Folds * 6 + Layer + Age * .7))) * Down * Size; };
			auto Lit = [&](int32 I) { const int32 J = I % Folds; return float((.12 + .88 * FMath::Square(FMath::Sin(UE_DOUBLE_TWO_PI * J / Folds * (Layer ? 3.5 : 5.5) + Age * (Layer ? -.5 : .7))) * (.7 + .3 * FMath::Sin(UE_DOUBLE_TWO_PI * J / Folds * 14 + Age * 3))) * Fade * (Layer ? .75 : 1)); };
			for (int32 I = 0; I < Folds; I++)
			{
				const FVector A = Spot(I, 0), B = Spot(I + 1, 0), C = Spot(I + 1, Long(I + 1) * .45), D = Spot(I, Long(I) * .45), E = Spot(I + 1, Long(I + 1)), F = Spot(I, Long(I));
				const FLinearColor AtA = Low * Lit(I), AtB = Low * Lit(I + 1), AtC = Hue * (.8f * Lit(I + 1)), AtD = Hue * (.8f * Lit(I));
				Lights.Sheet(Spot(I, -110), Spot(I + 1, -110), B, A, None, None, AtB, AtA);
				Lights.Sheet(A, B, C, D, AtA, AtB, AtC, AtD);
				Lights.Sheet(D, C, E, F, AtD, AtC, None, None);
			}
		}
		Lights.Glow(Top, 1500 * Size, Pale * (.35f * Fade));
	}
	else if (Place == 3)
	{
		// Deep Reef: a whale made of light swims past overhead.
		constexpr int32 Hoops = 17, Ribs = 12;
		const double Long = 2700 * Size;
		// How tall it is from nose to tail
		const double Shape[Hoops] = { .30, .62, .80, .92, .99, 1, .97, .90, .81, .71, .60, .49, .38, .28, .20, .14, .10 };
		auto Middle = [&](double U) { return FVector(3300 - 400 * U, Side * (-3300 + 1250 * Age - Long * U + Long * .5), 840 + 260 * (Size - 1) + 60 * FMath::Sin(Age * .9) + 210 * U * U * FMath::Sin(Age * 2.3 - U * 2.4)); };
		auto Skin = [&](int32 I, int32 K)
		{
			const double A = UE_DOUBLE_TWO_PI * K / Ribs, R = 330 * Size * Shape[I];
			return Middle(double(I) / (Hoops - 1)) + FVector(R * .9 * FMath::Cos(A), 0, R * FMath::Sin(A) * (FMath::Sin(A) > 0 ? .8 : 1));
		};
		auto Lit = [&](int32 K) { return FMath::Lerp(Hue, White, FMath::Sin(UE_DOUBLE_TWO_PI * (K + .5) / Ribs) < 0 ? .35f : 0.f) * (float(.20 + .42 * FMath::Square(.5 - .5 * FMath::Sin(UE_DOUBLE_TWO_PI * (K + .5) / Ribs))) * Fade); };
		for (int32 I = 0; I + 1 < Hoops; I++)
			for (int32 K = 0; K < Ribs; K++)
			{
				// Only the near side is drawn, dark enough to stand out from the water.
				const double A = UE_DOUBLE_TWO_PI * (K + .5) / Ribs;
				if (FMath::Cos(A) < 0) Lights.Quad(Skin(I, K), Skin(I, K + 1), Skin(I + 1, K + 1), Skin(I + 1, K), Lit(K), FCrossfadeLights::Solid, .80f * Fade);
				if (FMath::Cos(A) < .35 && K > Ribs / 2 && I < 8) Lights.Line(Skin(I, K), Skin(I + 1, K), 20, Pale * (.6f * Fade)); // Grooves in its throat
			}
		for (int32 K : { Ribs / 4, Ribs * 3 / 4 }) // Its back and belly
			for (int32 I = 0; I + 1 < Hoops; I++) Lights.Line(Skin(I, K), Skin(I + 1, K), 44, Pale * Fade);
		auto Fin = [&](const FVector& Root, const FVector& Tip, const FVector& Chord)
		{
			FVector Front[9], Rear[9];
			for (int32 J = 0; J < 9; J++)
			{
				const double U = J / 8.;
				Front[J] = FMath::Lerp(Root, Tip, U) - Chord * (.35 * FMath::Sin(U * UE_DOUBLE_PI));
				Rear[J] = FMath::Lerp(Root, Tip, U) + Chord * (1 - U * U);
			}
			for (int32 J = 0; J < 8; J++)
			{
				Lights.Quad(Front[J], Front[J + 1], Rear[J + 1], Rear[J], Hue * (.34f * Fade), FCrossfadeLights::Solid, .8f * Fade);
				Lights.Line(Front[J], Front[J + 1], 40, Pale * Fade);
				Lights.Line(Rear[J], Rear[J + 1], 24, Pale * (.6f * Fade));
			}
		};
		const FVector Ahead(0, Side, 0), Tail = Middle(1), Chest = Middle(.30);
		const double Flap = FMath::Sin(Age * 2.3 - 2.9), Row = FMath::Sin(Age * 1.7);
		for (const double S : { -1., 1. })
		{
			Fin(Tail + Ahead * 60, Tail - Ahead * 330 * Size + FVector(S * 430, 0, 150 + 190 * Flap) * Size, -Ahead * 190 * Size);
			Fin(Chest + FVector(S * 250, 0, -150) * Size, Chest - Ahead * 480 * Size + FVector(S * 560, 0, -520 + 170 * Row) * Size, -Ahead * 230 * Size);
		}
		Fin(Middle(.66) + FVector(0, 0, 180) * Size, Middle(.78) + FVector(0, 0, 300) * Size, -Ahead * 110 * Size);
		// A long mouth that ends below the eye
		FVector Mouth[8];
		for (int32 J = 0; J < 8; J++) Mouth[J] = Middle(.005 + .20 * J / 7.) + FVector(-340, 0, 10 - 95 * FMath::Square(J / 7.)) * Size;
		Lights.Tube(Mouth, 26, Pale * Fade, true);
		Lights.Glow(Middle(.225) + FVector(-340, 0, -45) * Size, 85 * Size, White * Fade);
		Lights.Glow(Middle(.4), 2300 * Size, Hue * (.30f * Fade));
	}
	else
	{
		// Sky Temple: a phoenix flies up the colonnade and over the player's head.
		const double Flap = FMath::Sin(Age * 3.4), X = 3800 - 800 * Age;
		const FVector Body(X, Side * 120 * FMath::Sin(Age * 1.1), 560 + 40 * -Flap);
		const FLinearColor Gold = FMath::Lerp(FLinearColor(1, .62f, .18f), Hue, .35f), Hot = FMath::Lerp(Gold, White, .55f);
		for (const double S : { -1., 1. })
		{
			// The arm of the wing bends at the wrist, and feathers fan out along it.
			auto Arm = [&](double U) { return Body + FVector(-60 * FMath::Sin(U * UE_DOUBLE_PI) + 130 * U * U, S * (40 + 640 * U), 60 + 250 * FMath::Sin(U * 2.2) * (.35 + .65 * Flap) + 60 * U) * Size; };
			FVector Edge[12];
			for (int32 J = 0; J < 12; J++) Edge[J] = Arm(J / 11.);
			Lights.Band(Edge, 120, Hot * Fade);
			for (int32 J = 0; J < 15; J++)
			{
				const double U = (J + 1) / 15.;
				const FVector Root = Arm(U), Way = FVector(.55, S * (.05 + .85 * U * U), -.85 + .55 * U + .30 * Flap * U).GetSafeNormal();
				FVector Quill[6];
				for (int32 K = 0; K < 6; K++) Quill[K] = Root + (Way * (K * (52 + 38 * U)) - FVector(0, 0, K * K * 3.2) + FVector(0, 0, 7 * K * FMath::Sin(Age * 5 - K + J * .4))) * Size;
				Lights.Band(Quill, 105 * Size, FMath::Lerp(Gold, Hue, float(U)) * (.75f * Fade));
				Lights.Band(MakeArrayView(Quill, 5), 34 * Size, Hot * (.7f * Fade));
			}
		}
		for (int32 I = -3; I <= 3; I++)
		{
			FVector Plume[12];
			for (int32 K = 0; K < 12; K++) Plume[K] = Body + FVector(90 + 92 * K, I * (10 + 15 * K) + 26 * FMath::Sin(K * .6 - Age * 4 + I) * K / 11, -30 - 11 * K + 22 * FMath::Sin(K * .5 - Age * 3)) * Size;
			Lights.Band(Plume, 90 * Size, FMath::Lerp(Gold, Hue, FMath::Abs(I) / 3.f) * (.8f * Fade));
			Lights.Glow(Plume[10], 190 * Size, Hot * (.8f * Fade));
		}
		const FVector Head = Body + FVector(-190, 0, 95) * Size;
		const FVector Neck[] = { Head, Body + FVector(-120, 0, 70) * Size, Body + FVector(-30, 0, 5) * Size, Body + FVector(90, 0, -25) * Size, Body + FVector(180, 0, -35) * Size };
		Lights.Tube(Neck, 130 * Size, Hot * Fade, true);
		Lights.Line(Head, Head + FVector(-95, 0, -28) * Size, 40 * Size, White * Fade);
		for (int32 I = -1; I <= 1; I++)
		{
			const FVector Crest[] = { Head, Head + FVector(30, I * 22, 60) * Size, Head + FVector(95, I * 48, 105) * Size, Head + FVector(180, I * 70, 118) * Size };
			Lights.Band(Crest, 38 * Size, Hot * Fade);
		}
		Lights.Glow(Body, 1500 * Size, Gold * (.45f * Fade));
	}
}

void ACrossfadePawn::DrawEffects(double Time, float Dt)
{
	const FVector Eye = Camera->GetComponentLocation();
	Lights.Begin(Eye);
	const bool bPlaying = Mode == EMode::Playing && Game;
#if !UE_BUILD_SHIPPING
	// -CrossfadeCombo=100 films a world as it looks after that many in a row, whatever the demo misses.
	if (int32 Held = 0; bDemo && bPlaying && FParse::Value(*DemoOptions, TEXT("CrossfadeCombo="), Held))
	{
		Game->Combo = FMath::Max(Game->Combo, Held);
		Game->Energy = 1;
	}
#endif
	float Charge = 0, Drop = 0, Dark = 0;
	// The world is quiet in a calm verse and wide open in a chorus, whoever is playing.
	const bool bMood = bPlaying && Game->Mood.Points.size();
	if (Mode != EMode::Paused) Swell = FMath::FInterpTo(Swell, bMood ? float(Game->Mood.At(Time + .4)) : .5f, Dt, 1.6f);
	const double ToPeak = bPlaying && Game->Peak > 0 ? Game->Peak - Time : -100;
	if (ToPeak <= 0 && ToPeak > -.25 && PeakAt < Game->Peak)
	{
		// The biggest moment of the song happens once.
		PeakAt = Game->Peak;
		Surge(1);
		Bang = 1;
		if (Time - DropAt > 4) DropAt = Game->Peak;
		ShowAt = Time;
		Shells = 0;
		for (int32 I = 0; I < 3; I++) Lights.Ring(::ToWorld(0, 1, -14), FVector::RightVector, FVector::UpVector, 900 + I * 420, 1.3f, 46, I == 1 ? Barrier : Neon[I / 2]);
	}
	if (Mode != EMode::Paused) Glory = FMath::Clamp(1 - float(Time - PeakAt - 6) / 5, 0.f, 1.f) * (bPlaying && Time >= PeakAt);
	// The world warms up over a streak, and cools quickly when it ends. The player may have asked it not to.
	const int32 Kept = bPlaying && ComboWorld ? Game->Combo : 0;
	const float Hot = bPlaying ? FMath::Max(FMath::Clamp(Kept / 40.f, 0.f, 1.f) * (.65f + .35f * Swell) + .22f * Swell, .9f * Glory) : Mode == EMode::Paused ? Heat : 0;
	Heat = FMath::FInterpTo(Heat, FMath::Min(1.f, Hot), Dt, Hot > Heat ? 2.5f : 4.f);
	// A long one goes on building: 25 in a row starts it, and 100 is as far as it goes.
	const float Wild = bPlaying ? FMath::Max(FMath::Clamp((Kept - 25) / 75.f, 0.f, 1.f) * (.6f + .4f * Swell), .85f * Glory) : Mode == EMode::Paused ? Blaze : 0;
	Blaze = FMath::FInterpTo(Blaze, Wild, Dt, Wild > Blaze ? 1.5f : 3.f);
	// Color never gets in the way of the blocks, so a combo always brings that. More motion is only for those who want it.
	Rush = Mode == EMode::Paused ? Rush : ComboWorld == 2 ? Blaze : FMath::Min(Blaze, Glory);
	if (bPlaying)
	{
		const int32 Now = crossfade::Game::StageOf(Kept);
		if (Now > ComboStage)
		{
			Wonder = { Time, Now, false };
			UE_LOG(LogCrossfade, Display, TEXT("Combo stage %d at %.1f s"), Now, Time);
		}
		// The smaller shows wait their turn.
		if (!Wonder.bFollowed && Time - Wonder.Born > 4.2)
		{
			Wonder.bFollowed = true;
			for (const double Side : { -1., 1. }) Celebrate(Time, Side, .8f + .1f * FMath::Min(Wonder.Stage, crossfade::Game::Stages));
		}
		ComboStage = Now;
		// Each stage has a color of its own. When a combo ends, the last one fades from where it was.
		if (ComboStage)
		{
			const FLinearColor& Next = Tones[Place][(ComboStage - 1) % ToneCount];
			Tone = FMath::CInterpTo(Vivid < .02f ? Next : Tone, Next, Dt, 1.6f);
		}
		Vivid = FMath::FInterpTo(Vivid, ComboStage ? .55f + .45f * FMath::Min(1.f, float(ComboStage) / crossfade::Game::Stages) : 0.f, Dt, ComboStage ? 1.6f : 2.2f);
	}
	else if (Mode != EMode::Paused) Vivid = FMath::FInterpTo(Vivid, 0.f, Dt, 2.2f);
	Sweep = FMath::Max(0.f, Sweep - Dt / 1.1f);
	Bang = FMath::Max(0.f, Bang - Dt / .7f);
	// The lights beat in time with a chorus.
	bool bChorus = false;
	if (bPlaying) for (const auto& C : Game->Choruses) bChorus |= Time >= C.first && Time < C.second;
	if (Mode != EMode::Paused)
	{
		Chorus = FMath::FInterpConstantTo(Chorus, bChorus ? 1.f : 0.f, Dt, bChorus ? 4.f : 1.2f);
		Throb = 0;
		const std::vector<double>& Beats = Current().Beat.Beats;
		if (bPlaying && Chorus > 0 && Beat + 1 < int32(Beats.size()) && Time >= Beats[Beat])
		{
			// Never more than about two and a half flashes a second, for comfort. A quick song gets every other beat.
			const bool bQuick = Beats[Beat + 1] - Beats[Beat] < .4;
			const int32 On = bQuick ? Beat - Beat % 2 : Beat;
			const double Since = Time - Beats[On];
			Throb = Chorus * float(FMath::Min(1., .25 + Since / .04) * FMath::Exp(-Since * 5));
		}
	}
	Reward = FMath::FInterpTo(Reward, bPlaying ? FMath::Clamp((Kept - 20) / 30.f, 0.f, 1.f) : 0.f, Dt, 3.f);
	int32 Balls = 0;
	float Touching[2] = {};
	if (bPlaying)
	{
		// ---- The drop
		for (int32 I = 0; I < int32(Game->Drops.size()); I++)
		{
			const crossfade::Drop& D = Game->Drops[I];
			const double Left = D.Time - Time;
			if (Left > 0 && Left < 3 && BuiltFor < I)
			{
				BuiltFor = I;
				Audio->Cue(TEXT("Build"), .4f, 3 - Left);
			}
			// The lights go out just before it lands.
			if (Left > 0 && Left < .5) Dark = FMath::Min(1., (.5 - Left) / .3);
			if (Left > 0 && Time > D.From) Charge = FMath::Square((Time - D.From) / (D.Time - D.From));
			if (Left <= 0 && Left > -.25 && DropAt < D.Time)
			{
				DropAt = ShowAt = D.Time;
				Shells = 0;
				Audio->Cue(TEXT("Drop"), .7f);
				EdgeFlash = .45f;
				Sweep = 1;
				for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, 1, .7f, 0);
				EdgeColor = FLinearColor(.35f, .7f, 1);
				for (int32 J = 0; J < 3; J++)
					Lights.Ring(::ToWorld(0, -1.48, -1.2), FVector::ForwardVector, FVector::RightVector, 420 + J * 260, .9f, 16, J % 2 ? Barrier : Neon[1]);
				for (int32 J = 0; J < 110; J++)
				{
					const double Side = J % 2 ? 1 : -1;
					Lights.Spark(::ToWorld(Side * FMath::FRandRange(1.3, 2.1), -1.45, FMath::FRandRange(-6.5, -1.2)),
						FVector(FMath::FRandRange(-60.f, 60.f), -Side * FMath::FRandRange(0.f, 130.f), FMath::FRandRange(350.f, 900.f)), J % 5 ? Neon[J % 4 / 2] : White, FMath::FRandRange(.6f, 1.3f), 2.6f, Place == 3 ? -60 : 420);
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
		// The world answers on the beats after it, from one side and then the other.
		if (Time >= ShowAt && Time - ShowAt < 6 && Shells < 8)
		{
			const std::vector<double>& Beats = Current().Beat.Beats;
			const int32 Beat_ = int32(std::upper_bound(Beats.begin(), Beats.end(), Time) - std::lower_bound(Beats.begin(), Beats.end(), ShowAt - .05));
			if (Beat_ > Shells)
			{
				Celebrate(Time, Shells % 2 ? 1 : -1, 1 + .06f * Shells);
				Shells++;
			}
		}
		for (int32 H = 0; H < 2; H++) if (Charge > .05f && bTracked[H]) { Humming[H] = .6f * Charge; HummingHz[H] = 0; }

		// ---- Gates of light come down the track and pass on the first beat of each bar
		const std::vector<double>& Bars = Game->Bars;
		for (auto Each = std::lower_bound(Bars.begin(), Bars.end(), Time - .25); Each != Bars.end() && *Each < Time + 4.2; ++Each)
		{
			const double Eta = *Each - Time, X = 500 * Eta;
			const float Closer = FMath::Clamp((4.2 - Eta) / 1.5, 0., 1.) * FMath::Clamp((Eta + .25) * 5, 0., 1.);
			const bool bPhrase = (Each - Bars.begin()) % 4 == 0;
			const FLinearColor Color = FMath::Lerp(bPhrase ? Barrier : Neon[1], bPhrase ? Neon[0] : White, .35f * Heat) * (Closer * (bPhrase ? .75f : .42f) * (.6f + .4f * Heat));
			constexpr int32 Corners = 6;
			const FVector2D Shape[Corners] = { { -235, -148 }, { -290, 60 }, { -150, 235 }, { 150, 235 }, { 290, 60 }, { 235, -148 } };
			for (int32 I = 0; I + 1 < Corners; I++) Lights.Line(FVector(X, Shape[I].X, Shape[I].Y), FVector(X, Shape[I + 1].X, Shape[I + 1].Y), bPhrase ? 22 : 14, Color);
		}

		// ---- A path of light on the ground leads the player from side to side
		if (Game->Middle.Points.size())
		{
			FVector Path[19];
			for (int32 I = 0; I < 19; I++) Path[I] = ::ToWorld(Game->Middle.At(Time + I * .12), -1.47, -.35 - I * .6);
			for (int32 I = 0; I < 18; I++)
			{
				const FVector Wide(0, 26, 0);
				const float Fade = (1 - I / 18.f) * (.16f + .10f * Heat);
				Lights.Quad(Path[I] - Wide, Path[I] + Wide, Path[I + 1] + Wide, Path[I + 1] - Wide, FMath::Lerp(Neon[1], White, .3f) * Fade, FCrossfadeLights::Ribbon);
			}
		}

		// ---- Beams swing across the sky on the beat, once a streak has earned them
		if (const float Power = FMath::Max(FMath::Max3(Reward * (.55f + .45f * Swell), .8f * Bang, Glory), .85f * Chorus); Power > .02f)
		{
			const auto& Beats = Current().Beat.Beats;
			const double Since = Beats.size() ? Time - Beats[Beat] : 0, SwungTo = Beat + 1 - FMath::Exp(-FMath::Max(0., Since) * 7);
			const float Hit = FMath::Exp(-FMath::Max(0., Since) * 5);
			for (int32 I = 0; I < 8; I++)
			{
				const double Side = I % 2 ? 1 : -1, Arc = .55 * FMath::Sin(SwungTo * 1.5708 + I / 2 * .8);
				const FVector Foot = ::ToWorld(Side * (4.6 + I / 2 * .5), .8 + I / 2 * .5, -7 - I / 2 * 5);
				const FVector Way(.25, -Side * (.35 + Arc), 1);
				Lights.Line(Foot, Foot + Way * 1900, 34, FMath::Lerp(Neon[I / 2 % 2], Barrier, I / 8.f) * (Power * (.22f * (1 - .5f * Chorus) + .30f * Hit + .30f * Throb + .25f * Bang)));
			}
			// Embers drift up around the player.
			if (Reward > .2f && FMath::FRand() < Dt * 34 * Reward)
				Lights.Spark(::ToWorld((FMath::RandBool() ? 1 : -1) * FMath::FRandRange(1.3f, 3.f), -1.45, -FMath::FRandRange(1.f, 8.f)), FVector(-90, 0, FMath::FRandRange(120.f, 260.f)), Neon[FMath::RandHelper(2)], 1.6f, 2.f, -40);
		}

		// ---- A long streak: light streams past, and the world joins in on the beat
		if (Rush > .02f)
		{
			if (FMath::FRand() < Dt * 40 * Rush)
				Lights.Spark(::ToWorld((FMath::RandBool() ? 1 : -1) * FMath::FRandRange(2.2f, 6.f), FMath::FRandRange(-1.2f, 4.5f), -32), FVector(-3600 - 1400 * Rush, 0, 0), FMath::Lerp(Neon[FMath::RandHelper(2)], White, .3f), .85f, 5, 0);
			const auto& Beats = Current().Beat.Beats;
			const int32 Every = Rush > .6f ? 2 : Rush > .25f ? 4 : 8;
			if (Beats.size() && Beat % Every == 0 && Beats[Beat] <= Time && Beats[Beat] > Fired + .01)
			{
				Fired = Beats[Beat];
				Celebrate(Time, Beat / Every % 2 ? 1 : -1, .7f + .3f * Rush);
			}
		}

		// ---- Bars beside the track dance to the music during a streak
		if (const crossfade::Sounds& Heard = Current().Beat.Heard; Heat > .12f && Heard.Kick.size() && Heard.Flux.size())
		{
			// Slowed songs keep no sounds of their own, so this is always in song time.
			auto Loud = [&](const std::vector<float>& From, double When)
			{
				float Most = 0;
				for (int32 I = 0; I < 30; I++)
					if (const int64 K = int64(When * crossfade::SoundRate) - I; K >= 0 && K < int64(From.size())) Most = FMath::Max(Most, From[K] * (1 - I / 30.f));
				return FMath::Clamp(Most / 4, 0.f, 1.f);
			};
			for (int32 I = 0; I < 9; I++)
			{
				const float Tall = (.12f + Loud(I % 2 ? Heard.Flux : Heard.Kick, Time - I * .05)) * Heat;
				for (const double Side : { -1., 1. })
				{
					const FVector Foot = ::ToWorld(Side * 1.95, -1.45, -1.6 - I * 1.1);
					Lights.Line(Foot, Foot + FVector(0, 0, 20 + 190 * Tall), 13, FMath::Lerp(Neon[Side > 0], Barrier, I / 9.f) * (.35f + .5f * Heat));
				}
			}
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
		for (const crossfade::Wall& W : Game->Walls)
		{
			const double Near = FMath::Max(-150.0, W.Speed * 100 * (W.From - Time)), Far = W.Speed * 100 * (W.To - Time);
			if (Far < -150 || W.From - Time > 2.4) continue;
			const float Fade = FMath::Clamp((2.4 - (W.From - Time)) * 3, 0.0, 1.0);
			// The corners of its face, in centimetres right and up.
			const double L = W.Side < 0 ? -150 : W.Side > 0 ? -crossfade::WallEdge * 100 : -140, R = W.Side < 0 ? crossfade::WallEdge * 100 : W.Side > 0 ? 150 : 140;
			const double B = W.Side ? -150 : crossfade::WallBottom * 100, T = W.Side ? 60 : 85;
			const FVector2D Corners[4] = { { L, B }, { R, B }, { R, T }, { L, T } };
			auto At = [&](int32 I, double X) { return FVector(X, Corners[I % 4].X, Corners[I % 4].Y); };
			const FLinearColor Glass = Barrier * (.42f * Fade), Edge = Barrier * Fade;
			Lights.Quad(At(0, Near), At(1, Near), At(2, Near), At(3, Near), Glass, FCrossfadeLights::Solid, .5f * Fade);
			for (int32 I = 0; I < 4; I++)
			{
				Lights.Quad(At(I, Near), At(I + 1, Near), At(I + 1, Far), At(I, Far), Glass * .75f, FCrossfadeLights::Solid, .32f * Fade);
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
		for (const crossfade::Bomb& Each : Game->Bombs)
		{
			if (Each.Time > Time + crossfade::Lead || Balls == Bombs.Num()) break;
			const FVector At = ToWorld(Each.Position);
			const float Size = FMath::Clamp((crossfade::Lead - (Each.Time - Time)) * 4, .01, 1.);
			Bombs[Balls]->SetWorldLocationAndRotation(At, FRotator(Time * 90 + Each.Id * 50, Time * 130, 0));
			Bombs[Balls]->SetWorldScale3D(FVector(Size));
			Bombs[Balls++]->SetVisibility(true);
			Lights.Glow(At, 95 * Size, Danger * (.6f + .2f * FMath::Sin(Time * 7)));
		}

		// ---- Censored words
		for (const crossfade::Note& N : Game->Visible)
		{
			if (!N.Bleep) continue;
			if (N.Bleep > LastBleep) { LastBleep = N.Bleep; Audio->Cue(TEXT("Crackle"), .3f); }
			const double Eta = N.Time - Time;
			const float Size = FMath::Clamp((crossfade::Lead - Eta) * 4, .01, 1.) * crossfade::CubeSize * 50;
			const FVector At = ToWorld(N.Position) + FVector(-Size - 1.5, 100 * crossfade::Entry(N, Eta).X, 100 * crossfade::Entry(N, Eta).Y);
			auto On = [&](double Y, double Z) { return At + FVector(0, Y * Size, Z * Size); };
			// #! across the two halves, in light.
			if (N.Side == crossfade::Left)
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

		// ---- The next swing of each hand, drawn where it will happen. After a rest there is no
		// rhythm to go by, so it shows sooner and brighter.
		bool bShown[2] = {};
		for (const crossfade::Note& N : Game->Visible)
		{
			const double Eta = N.Time - Time;
			if (N.Cut == crossfade::AnyWay || N.Bleep || bShown[N.Side] || Eta < .02) continue;
			bShown[N.Side] = true;
			double Before = -100;
			for (const crossfade::Note& Each : Game->Notes)
			{
				if (Each.Time >= N.Time) break;
				if (Each.Side == N.Side) Before = Each.Time;
			}
			const double Rest = N.Time - Before, Sooner = Rest > .7 ? 1. : .55;
			if (Eta > Sooner) continue;
			const float Shown = FMath::Min(1., (Sooner - Eta) * 7) * FMath::Min(1., Eta * 9) * (Rest > .7 ? 1.f : .6f);
			const crossfade::Vec D = crossfade::Direction(N.Cut);
			const FVector Middle = ::ToWorld(N.Position.X, N.Position.Y, crossfade::HitZ), Way(0, D.X, D.Y), Across(0, -D.Y, D.X);
			// Chevrons run through the place in the direction to swing.
			for (int32 I = 0; I < 3; I++)
			{
				const double U = FMath::Frac(Time * 2.2 + I / 3.);
				const FVector Point = Middle + Way * FMath::Lerp(-34., 40., U);
				const FLinearColor Color = FMath::Lerp(Neon[N.Side], White, .45f) * (Shown * FMath::Sin(U * UE_PI));
				for (const double Edge : { -1., 1. }) Lights.Line(Point, Point - Way * 7 + Across * (Edge * 11), 3.4f, Color);
			}
		}

		// ---- Trails to follow
		auto Ribbon = [&](const crossfade::Note& N, bool bActive, float Grip)
		{
			// It grows out of its first block, once that is in place, and reaches the other as that lands.
			const double From = FMath::Max(Time - crossfade::TrailPast, N.Time), To = FMath::Min(N.Time + N.Hold, Time + crossfade::Lead - crossfade::Arrival);
			if (To - From < .01) return;
			const FLinearColor Color = Neon[N.Side] * (Grip > 0 ? .7f + .3f * Grip : bActive ? .55f : .75f);
			auto At = [&](double When) { const crossfade::Vec P = crossfade::Follow(N, When); return ::ToWorld(P.X, P.Y, crossfade::HitZ + N.Speed * (Time - When)); };
			// The joints stay at fixed places in the song. Moving them along would make it shimmer.
			constexpr double Step = 1 / 36.;
			TArray<FVector, TInlineAllocator<80>> Path;
			Path.Add(At(From));
			for (double When = (FMath::FloorToDouble(From / Step) + 1) * Step; When < To - .002; When += Step) if (When > From + .002) Path.Add(At(When));
			Path.Add(At(To));
			// It clings to the saber that touches it.
			FVector Held = At(FMath::Max(Time, N.Time));
			const FVector Bead = Held; // Where the song is now, and where the saber should be
			if (Grip > 0)
			{
				const FVector Base = ToWorld(Blades[N.Side].Base), Tip = ToWorld(Blades[N.Side].Tip);
				double Least = 1e9;
				FVector On = Held, Touch = Held;
				for (const FVector& P : Path)
				{
					if (P.X > 220) break;
					const FVector Q = FMath::ClosestPointOnSegment(P, Base, Tip);
					if (const double Gap = FVector::Dist(P, Q); Gap < Least) { Least = Gap; On = P; Touch = Q; }
				}
				for (FVector& P : Path) P += (Touch - On) * (.75 * Grip * FMath::Exp(-FVector::DistSquared(P, On) / (45. * 45.)));
				Held = FMath::Lerp(On, Touch, .75 * Grip);
			}
			const bool bWhole = To >= N.Time + N.Hold - .001;
			Lights.Tube(Path, 30, Color * .25f, bWhole);
			Lights.Tube(Path, 14, Color * .8f, bWhole);
			Lights.Tube(Path, 4, White * (.45f + .3f * Grip), bWhole);
			// A bright bead runs along the ribbon to show where the saber belongs. A ring closes on it as
			// the saber gets near, and dots lead over from a saber that is somewhere else.
			const double Soon = N.Time - Time, Over = N.Time + N.Hold - Time;
			if (Over > 0 && Soon < .5)
			{
				const float Shown = FMath::Clamp(1 - Soon / .5, 0., 1.), Beating = .5f + .5f * FMath::Sin(Time * 18);
				const FLinearColor Shine = FMath::Lerp(White, Neon[N.Side], .25f * (1 - Grip));
				Lights.Glow(Bead, (22 + 6 * Grip + 3 * Beating) * Shown, Neon[N.Side] * (.6f * Shown));
				Lights.Glow(Bead, 9 * Shown, White * Shown);
				const double Radius = FMath::Lerp(17. + 2 * Beating, 11., double(Grip));
				FVector Rim = Bead + FVector(-2, Radius, 0);
				for (int32 I = 1; I <= 12; I++)
				{
					const FVector Next = Bead + FVector(-2, Radius * FMath::Cos(I * UE_TWO_PI / 12), Radius * FMath::Sin(I * UE_TWO_PI / 12));
					Lights.Line(Rim, Next, 2.4f, Shine * (Shown * (.65f + .35f * Grip)));
					Rim = Next;
				}
				// Where it goes next.
				for (int32 I = 1; I <= 3; I++)
					if (const double When = FMath::Max(Time, N.Time) + I * .11; When < N.Time + N.Hold) Lights.Glow(At(When), 15 - 3 * I, White * (Shown * (.6f - .13f * I)));
				if (bActive && Grip < .7f && bTracked[N.Side])
				{
					const FVector Closest = FMath::ClosestPointOnSegment(Bead, ToWorld(Blades[N.Side].Base), ToWorld(Blades[N.Side].Tip));
					const float Astray = FMath::Clamp((FVector::Dist(Closest, Bead) - 14) / 20, 0.f, 1.f) * (1 - Grip / .7f);
					for (int32 I = 0; I < 6; I++) Lights.Glow(FMath::Lerp(Closest, Bead, (I + FMath::Frac(Time * 3)) / 6.), 8, Shine * (.7f * Astray));
				}
			}
			if (Grip <= 0) return;
			Lights.Glow(Held, 18 * Grip, Neon[N.Side] * (.45f * Grip));
			// A soft hum, which fades as the saber strays from the middle.
			Touching[N.Side] = FMath::Max(Touching[N.Side], Grip);
			Humming[N.Side] = FMath::Max(Humming[N.Side], .18f + .72f * Grip);
			HummingHz[N.Side] = 0;
			if (FMath::FRand() < Dt * 90 * Grip) Lights.Spark(Held, FMath::VRand() * 200, FMath::RandBool() ? White : Neon[N.Side], .3f, 1);
		};
		for (const crossfade::Note& N : Game->Visible) if (N.Hold > 0) Ribbon(N, false, 0);
		for (const crossfade::Game::Trail& Each : Game->Trails) Ribbon(Each.Note, true, float(Each.Grip));
		// Its light runs up the saber that touches it.
		for (int32 H = 0; H < 2; H++)
		{
			if (Touched[H] < .02f || !bTracked[H]) continue;
			const FVector Base = ToWorld(Blades[H].Base), Tip = ToWorld(Blades[H].Tip);
			Lights.Line(Base, Tip, 15, Neon[H] * (.7f * Touched[H]));
			for (int32 I = 0; I < 3; I++) Lights.Glow(FMath::Lerp(Base, Tip, FMath::Frac(Time * 1.8 + I / 3.)), 17, White * (.7f * Touched[H]));
		}

		// ---- Light left behind by the blades
		for (int32 H = 0; H < 2; H++)
		{
			TArray<FPose>& Past = Trace[H];
			if (!bTracked[H] || (Setup != 2 && Setup != H)) { Past.Reset(); continue; }
			const FVector Tip = ToWorld(Blades[H].Tip), Base = ToWorld(Blades[H].Base), Low = FMath::Lerp(Base, Tip, .3);
			if (Past.Num() && (Time < Past[0].Time || Time - Past[0].Time > .1 || FVector::Dist(Tip, Past[0].Tip) > 150)) Past.Reset();
			if (Past.Num() && Time - Past[0].Time < .0005) Past.RemoveAt(0);
			Past.Insert({ Time, Tip, Base }, 0);
			// Like a film camera's blur: the whole blade smears over where it was a moment ago.
			constexpr double Blur = .13;
			while (Past.Num() > 3 && Past.Last(1).Time < Time - Blur) Past.Pop();
			auto Was = [&](double Ago)
			{
				int32 I = 0;
				while (I + 2 < Past.Num() && Past[I + 1].Time > Time - Ago) I++;
				const FPose &B = Past[I], &C = Past[FMath::Min(I + 1, Past.Num() - 1)], &A = Past[FMath::Max(I - 1, 0)], &D = Past[FMath::Min(I + 2, Past.Num() - 1)];
				const double U = B.Time > C.Time ? FMath::Clamp((B.Time - (Time - Ago)) / (B.Time - C.Time), 0., 1.) : 0;
				auto Curve = [U](const FVector& P, const FVector& Q, const FVector& S, const FVector& T)
				{
					return .5 * (2 * Q + (S - P) * U + (2 * P - 5 * Q + 4 * S - T) * U * U + (3 * Q - P - 3 * S + T) * U * U * U);
				};
				return FPose{ Time - Ago, Curve(A.Tip, B.Tip, C.Tip, D.Tip), Curve(A.Base, B.Base, C.Base, D.Base) };
			};
			constexpr int32 Slices = 22;
			const double Length = FMath::Min(Blur, Time - Past.Last().Time);
			FPose Now = Was(0);
			for (int32 I = 0; I < Slices && Length > .01; I++)
			{
				const FPose Then = Was(Length * (I + 1) / Slices);
				// Only a swing leaves a mark, and a quick one a bright mark.
				const double Speed = FVector::Dist(Now.Tip, Then.Tip) * Slices / Length;
				auto Fades = [&](double U) { return float(FMath::Pow(1 - U, 1.7) * FMath::SmoothStep(120., 520., Speed)); };
				const float Near = Fades(double(I) / Slices), Next = Fades(double(I + 1) / Slices);
				if (Near > .01f)
				{
					const FVector NowLow = FMath::Lerp(Now.Base, Now.Tip, .06), ThenLow = FMath::Lerp(Then.Base, Then.Tip, .06);
					Lights.Sheet(Now.Tip, NowLow, ThenLow, Then.Tip, Neon[H] * (.62f * Near), Neon[H] * (.40f * Near), Neon[H] * (.40f * Next), Neon[H] * (.62f * Next));
					// Feather its outer edge, past the tip.
					Lights.Sheet(Now.Tip + (Now.Tip - Now.Base) * .09, Now.Tip, Then.Tip, Then.Tip + (Then.Tip - Then.Base) * .09, FLinearColor::Transparent, Neon[H] * (.62f * Near), Neon[H] * (.62f * Next), FLinearColor::Transparent);
					// The part it has only just left is still nearly white.
					const float Fresh = FMath::Square(FMath::Max(0.f, 1 - 2.6f * I / Slices)), Cooler = FMath::Square(FMath::Max(0.f, 1 - 2.6f * (I + 1) / Slices));
					if (Fresh > .02f) Lights.Sheet(Now.Tip, NowLow, ThenLow, Then.Tip, White * (.6f * Near * Fresh), White * (.35f * Near * Fresh), White * (.35f * Next * Cooler), White * (.6f * Next * Cooler));
				}
				Now = Then;
			}
			// The blade lights the ground, and sheds a few sparks during a streak.
			const FVector Under(Tip.X, Tip.Y, -148);
			Lights.Quad(Under + FVector(-45, -45, 0), Under + FVector(45, -45, 0), Under + FVector(45, 45, 0), Under + FVector(-45, 45, 0), Neon[H] * .3f, FCrossfadeLights::Sprite);
			if (FMath::FRand() < Dt * 22 * Heat) Lights.Spark(FMath::Lerp(Low, Tip, FMath::FRandRange(0.f, 1.f)), FMath::VRand() * 45, Neon[H], .4f, 1.1f, 60);
		}

		// ---- Running out of energy
		if (Mods().bEnergy)
		{
			if (Game->Energy < .2 && !bLowEnergy) { bLowEnergy = true; Audio->Cue(TEXT("Low"), .5f); for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) Rumble(Side, .9f, .35f, 0); }
			else if (Game->Energy > .3) bLowEnergy = false;
		}
		if (Game->bInWall)
		{
			EdgeFlash = FMath::Max(EdgeFlash, .6f);
			EdgeColor = Barrier;
			for (int32 Side = 0; Side < 2; Side++) if (bTracked[Side]) { Humming[Side] = .85f; HummingHz[Side] = 0; }
		}
		else if (bLowEnergy && EdgeFlash < .22f) { EdgeFlash = .22f; EdgeColor = Danger; }
	}
	for (; Balls < Bombs.Num(); Balls++) Bombs[Balls]->SetVisibility(false);
	Audio->Hum(.45f * FMath::Max(Touching[0], Touching[1]));
	for (int32 H = 0; H < 2; H++) Touched[H] = FMath::FInterpTo(Touched[H], Touching[H], Dt, Touching[H] > Touched[H] ? 22.f : 7.f);

	// Glow around the edge of sight.
	if (EdgeFlash > .01f)
	{
		const FTransform View = Camera->GetComponentTransform();
		auto At = [&](double X, double Y) { return View.TransformPosition(FVector(45, X, Y)); };
		const FLinearColor Color = EdgeColor * EdgeFlash;
		for (const double Side : { -1., 1. })
		{
			Lights.Quad(At(Side * 28, -60), At(Side * 72, -60), At(Side * 72, 60), At(Side * 28, 60), Color, FCrossfadeLights::Ribbon);
			Lights.Quad(At(-60, Side * 28), At(-60, Side * 72), At(60, Side * 72), At(60, Side * 28), Color, FCrossfadeLights::Ribbon);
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
	DrawShows(Time);
	DrawWonder(Time);
	Lights.End(Dt);
	MostLights = FMath::Max(MostLights, Lights.Count());

	for (int32 I = 0; I < 3; I++)
	{
		Arena[I]->SetScalarParameterValue(TEXT("Charge"), Charge);
		Arena[I]->SetScalarParameterValue(TEXT("Drop"), Drop);
		// Brighter in a chorus, though never so much that blocks get lost, least of all against snow.
		// It holds its breath just before the biggest moment.
		const float Hush = ToPeak > 0 && ToPeak < 3 ? 1 - float(ToPeak) / 3 : 0;
		Arena[I]->SetScalarParameterValue(TEXT("Lift"), bMood ? (Swell < .5f ? .62f : Place == 2 || Place == 4 ? .12f : .26f) * (Swell - .5f) - .46f * Awe + (Place == 2 || Place == 4 ? .02f : .07f) * Glory + (Place == 2 || Place == 4 ? .05f : .15f) * Throb - .16f * Hush * (1 - Charge) - .42f * Dark : -.42f * Dark - .46f * Awe);
		Arena[I]->SetScalarParameterValue(TEXT("Heat"), Heat);
		Arena[I]->SetScalarParameterValue(TEXT("Sweep"), Sweep);
		Arena[I]->SetScalarParameterValue(TEXT("Blaze"), Blaze);
		Arena[I]->SetScalarParameterValue(TEXT("Vivid"), Vivid);
		Arena[I]->SetVectorParameterValue(TEXT("Tone"), Tone * (1 / FMath::Max(.1f, .3f * Tone.R + .59f * Tone.G + .11f * Tone.B)));
		if (I < 2) BeamSkins[I]->SetScalarParameterValue(TEXT("Clock"), FMath::Fmod(Time, 600.));
		if (I < 2) BeamSkins[I]->SetScalarParameterValue(TEXT("Heat"), FMath::Max(Heat, Bang));
		if (I < 2) BeamSkins[I]->SetVectorParameterValue(TEXT("Tint"), BladeTint[I] * (1 + 1.2f * Charge + .8f * Drop + .5f * Heat + 1.0f * Touched[I]));
	}
	BuildUp = Charge;
}
