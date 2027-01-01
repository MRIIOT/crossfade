#include "CrossfadeGame.h"
#include "Core/OrbitSpectrum.h"
#include "CrossfadeMeshes.h"
#include "Async/Async.h"
#include "Camera/CameraComponent.h"
#include "Components/WidgetComponent.h"
#include "Widgets/Layout/SBox.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "IOpenXRHMD.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "IMotionController.h"
#include "IXRTrackingSystem.h"
#include "CrossfadeMusic.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Features/IModularFeatures.h"
#include "MotionControllerComponent.h"
#include "ProceduralMeshComponent.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY(LogCrossfade);

FLinearColor BladeTint[2];
FLinearColor Neon[2] = { FLinearColor(1, .42f, .13f), FLinearColor(.16f, .88f, 1) };
namespace
{
const FLinearColor White(FColor(245, 250, 255)), Ice(FColor(82, 244, 255)), Warm(FColor(255, 153, 104)), Muted(FColor(187, 196, 231));
// What a saber, its blocks and everything they do can look like.
struct FDye { const TCHAR* Name; FLinearColor Tint, Bright, Rich; };
const FDye Dyes[] = {
	{ TEXT("Orange"), FLinearColor(1, .23f, .035f), FLinearColor(1, .42f, .13f), FLinearColor(1, .20f, .04f) }, { TEXT("Blue"), FLinearColor(.01f, .77f, 1), FLinearColor(.16f, .88f, 1), FLinearColor(0, .47f, .96f) },
	{ TEXT("Red"), FLinearColor(1, .03f, .07f), FLinearColor(1, .16f, .20f), FLinearColor(.92f, .02f, .06f) }, { TEXT("Green"), FLinearColor(.06f, 1, .22f), FLinearColor(.25f, 1, .40f), FLinearColor(.03f, .72f, .16f) },
	{ TEXT("Purple"), FLinearColor(.50f, .12f, 1), FLinearColor(.64f, .34f, 1), FLinearColor(.40f, .08f, .95f) }, { TEXT("Pink"), FLinearColor(1, .10f, .62f), FLinearColor(1, .32f, .74f), FLinearColor(.95f, .07f, .50f) },
	{ TEXT("Yellow"), FLinearColor(1, .74f, .03f), FLinearColor(1, .84f, .25f), FLinearColor(.95f, .56f, .02f) }, { TEXT("White"), FLinearColor(.80f, .90f, 1), FLinearColor(.88f, .95f, 1), FLinearColor(.52f, .60f, .72f) } };
const TCHAR* Worlds[] = { TEXT("Nightfall"), TEXT("Neon City"), TEXT("Aurora"), TEXT("Deep Reef"), TEXT("Sky Temple") };
static_assert(UE_ARRAY_COUNT(Worlds) == ACrossfadePawn::WorldCount);
constexpr double SaberLength = 1.02, SaberRadius = 0.012;
FCrossfadeMesh MakeHilt(const FLinearColor& Color)
{
	FCrossfadeMesh Hilt;
	const FLinearColor Dark = Hex(0x100d23), Metal = Hex(0x544b74);
	Hilt.AddCylinder(-21, 0, 1.9, Dark);
	// A pommel, a wide guard and three claws that hold the blade.
	Hilt.AddCylinder(-22.6, -21, 2.5, Metal);
	Hilt.AddCylinder(-23.1, -22.6, 1.6, Color);
	Hilt.AddCylinder(-.5, .7, 3.5, Metal);
	Hilt.AddCylinder(.7, 1.1, 3.0, Color);
	for (int32 I = 0; I < 3; I++)
	{
		const double A = UE_DOUBLE_TWO_PI * I / 3, B = A + .5;
		auto On = [&](double X, double Turn, double Out) { return FVector(X, FMath::Cos(Turn) * Out, FMath::Sin(Turn) * Out); };
		const FVector Tip = On(8.5, (A + B) / 2, 2.0);
		Hilt.Triangle(On(.7, A, 3.4), On(.7, B, 3.4), Tip, Metal * 1.3f);
		Hilt.Triangle(On(.7, A, 3.4), On(.7, (A + B) / 2, 2.3), Tip, Dark);
		Hilt.Triangle(On(.7, B, 3.4), On(.7, (A + B) / 2, 2.3), Tip, Dark);
		// Lit seams along the grip.
		Hilt.Quad(On(-20.5, A + .1, 2.12), On(-8.8, A + .1, 2.12), On(-8.8, A + .3, 2.12), On(-20.5, A + .3, 2.12), Color);
	}
	Hilt.AddCylinder(-7.5, -0.5, 2.4, Metal);
	Hilt.AddCylinder(-5.6, -1.8, 2.6, Dark);
	Hilt.AddCylinder(-2.55, -1.85, 2.7, Color);
	Hilt.AddCylinder(-1.25, -0.75, 2.7, FLinearColor::White);
	for (int32 I = 0; I < 5; I++) Hilt.AddCylinder(-8.65 - I * 2.6, -8.15 - I * 2.6, 2.05, Metal);
	return Hilt;
}
const FVector2D MenuPixels(1280, 800), HudPixels(960, 260), LyricPixels(960, 116), ConsolePixels(1280, 560);
constexpr double MenuWidth = 3.12, MenuDistance = 2.35, MenuHeight = -0.05;
// The menu card goes past the library: above for the logo, and below for the song page's address and switch.
constexpr double MenuAbove = 160, MenuBelow = 90;
// Everything that can be pointed at must be in here.
const FBox2D MenuReach(FVector2D(0), MenuPixels + FVector2D(0, MenuBelow));
const TCHAR* Prefs = TEXT("Crossfade");
const TCHAR* Levels[] = { TEXT("Easy"), TEXT("Normal"), TEXT("Hard") };

FString Clock(double Seconds)
{
	const int32 S = FMath::Max(0, FMath::RoundToInt(Seconds));
	return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
}
FString Grouped(int32 Value) { return FText::AsNumber(Value).ToString(); }
FVector ToWorld(const crossfade::Vec& P) { return ::ToWorld(P.X, P.Y, P.Z); }
crossfade::Vec FromWorld(const FVector& P) { return { P.Y / 100, P.Z / 100, -P.X / 100 }; }
}

ACrossfadeGameMode::ACrossfadeGameMode() { DefaultPawnClass = ACrossfadePawn::StaticClass(); }

ACrossfadePawn::ACrossfadePawn()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Stage")));
	// The arena stays put. Recentering moves this origin beneath the player.
	Origin = CreateDefaultSubobject<USceneComponent>(TEXT("Origin"));
	Origin->SetupAttachment(RootComponent);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Origin);
	Camera->bLockToHmd = true;
	for (int32 H = 0; H < 2; H++)
	{
		const TCHAR* Side = H ? TEXT("Right") : TEXT("Left");
		Grips[H] = CreateDefaultSubobject<UMotionControllerComponent>(*FString::Printf(TEXT("%sGrip"), Side));
		Grips[H]->SetupAttachment(Origin);
		Grips[H]->SetTrackingMotionSource(*FString::Printf(TEXT("%sGrip"), Side));
		Aims[H] = CreateDefaultSubobject<UMotionControllerComponent>(*FString::Printf(TEXT("%sAim"), Side));
		Aims[H]->SetupAttachment(Origin);
		Aims[H]->SetTrackingMotionSource(*FString::Printf(TEXT("%sAim"), Side));
		AddTickPrerequisiteComponent(Grips[H]);
		AddTickPrerequisiteComponent(Aims[H]);
	}
}

UMaterialInterface* ACrossfadePawn::Material(const TCHAR* Name)
{
	UMaterialInterface* Found = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Crossfade/%s.%s"), Name, Name));
	if (!Found) UE_LOG(LogCrossfade, Error, TEXT("Missing material %s. Run Scripts/make_content.py."), Name);
	return Found;
}

UMaterialInstanceDynamic* ACrossfadePawn::Tinted(const TCHAR* Name, const FLinearColor& Color)
{
	UMaterialInstanceDynamic* Skin = UMaterialInstanceDynamic::Create(Material(Name), this);
	Skin->SetVectorParameterValue(TEXT("Tint"), Color);
	return Skin;
}

UProceduralMeshComponent* ACrossfadePawn::AddMesh(const FCrossfadeMesh& Mesh, UMaterialInterface* Skin, USceneComponent* Parent)
{
	UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(this);
	Part->SetupAttachment(Parent ? Parent : RootComponent.Get());
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetCastShadow(false);
	Part->RegisterComponent();
	Mesh.Apply(Part, Skin);
	Meshes.Add(Part);
	return Part;
}

UWidgetComponent* ACrossfadePawn::AddPanel(TSharedPtr<SCrossfadePanel>& Panel, FVector2D Pixels, double Width, double Height, double Distance)
{
	SAssignNew(Panel, SCrossfadePanel).Size(Pixels);
	UWidgetComponent* Card = NewObject<UWidgetComponent>(this);
	Card->SetupAttachment(RootComponent);
	Card->SetDrawSize(Pixels);
	Card->SetBlendMode(EWidgetBlendMode::Transparent);
	Card->SetBackgroundColor(FLinearColor::Transparent);
	Card->SetWindowFocusable(false);
	Card->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Card->SetTickMode(ETickMode::Enabled);
	Card->SetRelativeLocationAndRotation(::ToWorld(0, Height, -Distance), FRotator(0, 180, 0));
	Card->SetRelativeScale3D(FVector(Width * 100 / Pixels.X));
	Card->SetTranslucentSortPriority(10);
	Card->RegisterComponent();
	Card->SetSlateWidget(Panel);
	return Card;
}

void ACrossfadePawn::BeginPlay()
{
	Super::BeginPlay();
	SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::Local);
	FCoreDelegates::VRHeadsetRecenter.AddWeakLambda(this, [this] { bCentered = false; Pause(); });
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddWeakLambda(this, [this]
	{
		Pause();
		// The player may be on the way to a PC with the page's address.
		if (Mode == EMode::Menu && SongPage && !SongPage->Address().IsEmpty()) FCrossfadeDrop::StayAwake(300);
	});

	const TCHAR* Names[ButtonCount] = { TEXT("IA_TriggerLeft"), TEXT("IA_TriggerRight"), TEXT("IA_Pause"), TEXT("IA_Back"), TEXT("IA_Menu") };
	for (int32 I = 0; I < ButtonCount; I++)
	{
		Actions[I] = LoadObject<UInputAction>(nullptr, *FString::Printf(TEXT("/Game/Crossfade/%s.%s"), Names[I], Names[I]));
		if (!Actions[I]) UE_LOG(LogCrossfade, Error, TEXT("Missing action %s. Run Scripts/make_content.py."), Names[I]);
	}
	ScrollAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Crossfade/IA_Scroll.IA_Scroll"));
	if (!ScrollAction) UE_LOG(LogCrossfade, Error, TEXT("Missing library scroll action"));
	// A button missing here would never reach the game.
	const TCHAR* Keys[] = { TEXT("Left_Trigger"), TEXT("Right_Trigger"), TEXT("Left_X"), TEXT("Right_A"), TEXT("Left_Y"), TEXT("Right_B"), TEXT("Left_Menu") };
	const int32 Owners[] = { LeftTrigger, RightTrigger, PauseButton, PauseButton, BackButton, BackButton, MenuButton };
	const UInputMappingContext* Mapping = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Crossfade/IMC_Crossfade.IMC_Crossfade"));
	int32 Bound = 0, Blank = 0;
	for (int32 I = 0; I < int32(UE_ARRAY_COUNT(Keys)); I++)
	{
		const FString Wanted = FString::Printf(TEXT("OculusTouch_%s_Click"), Keys[I]);
		bool bFound = false;
		if (Mapping)
			for (const FEnhancedActionKeyMapping& Each : Mapping->GetMappings()) bFound |= Each.Key.ToString() == Wanted && Each.Action == Actions[Owners[I]];
		if (bFound) Bound++;
		else UE_LOG(LogCrossfade, Error, TEXT("Button %s isn't mapped. Run Scripts/make_content.py."), *Wanted);
	}
	if (Mapping)
	{
		int32 Sticks = 0;
		for (const FEnhancedActionKeyMapping& Each : Mapping->GetMappings())
		{
			Blank += !Each.Action;
			if (ScrollAction && Each.Action == ScrollAction &&
				(Each.Key == EKeys::OculusTouch_Left_Thumbstick_2D || Each.Key == EKeys::OculusTouch_Right_Thumbstick_2D)) Sticks++;
		}
		UE_LOG(LogCrossfade, Display, TEXT("Library sticks mapped: %d of 2"), Sticks);
	}
	UE_LOG(LogCrossfade, Display, TEXT("Buttons mapped: %d of %d, %d blank"), Bound, int32(UE_ARRAY_COUNT(Keys)), Blank);

	Audio = MakeUnique<FCrossfadeAudio>();
	LoadPrefs();

	UMaterialInterface* Vertex = Material(TEXT("M_Vertex"));
	Ground[0] = AddMesh(FCrossfadeMesh::Sky(), Vertex);
	Ground[1] = AddMesh(FCrossfadeMesh::Floor(), Vertex);
	Ground[2] = AddMesh(FCrossfadeMesh(), Vertex);
	for (auto& Each : Roadside) Each = AddMesh(FCrossfadeMesh(), Vertex);
	Travel(World ? World - 1 : FMath::RandHelper(UE_ARRAY_COUNT(Worlds)));

	FlatSkins[2] = Tinted(TEXT("M_Flat"), FLinearColor::White);
	const FCrossfadeMesh Block = FCrossfadeMesh::RoundedBox(FVector(50), 14, 5);
	const FCrossfadeMesh Halo = FCrossfadeMesh::Card(167.5, 167.5);
	for (int32 H = 0; H < 2; H++)
	{
		CubeSkins[H] = Tinted(TEXT("M_Cube"), FLinearColor::White);
		GlowSkins[H] = Tinted(TEXT("M_Glow"), FLinearColor::White);
		FlatSkins[H] = Tinted(TEXT("M_Flat"), FLinearColor::White);
		ArrowSkins[H] = Tinted(TEXT("M_Mark"), FLinearColor::White);
		DotSkins[H] = Tinted(TEXT("M_Mark"), FLinearColor::White);
		DotSkins[H]->SetScalarParameterValue(TEXT("Dot"), 1);

		// The blade runs along +X from its base. The grip sits behind it.
		Sabers[H] = NewObject<USceneComponent>(this);
		Sabers[H]->SetupAttachment(Grips[H]);
		Sabers[H]->RegisterComponent();
		Hilts[H] = AddMesh(MakeHilt(FLinearColor::White), Vertex, Sabers[H]);
		// A strip that turns to face the player, with room for its glow.
		const double Pad = 13 * SaberRadius * 100, Long = SaberLength * 100;
		FCrossfadeMesh Strip;
		Strip.Points = { FVector(-Pad, -Pad, 0), FVector(-Pad, Pad, 0), FVector(Long + Pad, Pad, 0), FVector(Long + Pad, -Pad, 0) };
		Strip.UVs = { FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1) };
		Strip.Triangles = { 0, 1, 2, 0, 2, 3 };
		BeamSkins[H] = Tinted(TEXT("M_Beam"), FLinearColor::White);
		Beams[H] = AddMesh(Strip, BeamSkins[H], Sabers[H]);
		Beams[H]->SetTranslucentSortPriority(4);

		FCrossfadeMesh Ray;
		Ray.AddCylinder(0, 100, 0.18, FLinearColor::White);
		Lasers[H] = AddMesh(Ray, FlatSkins[H]);
		Lasers[H]->SetVisibility(false);
	}
	PaintSabers();
	const FCrossfadeMesh Mark = FCrossfadeMesh::Mark();
	for (int32 I = 0; I < 28; I++)
	{
		FCube Cube{ AddMesh(Block, CubeSkins[0]), AddMesh(Halo, GlowSkins[0]), AddMesh(Mark, ArrowSkins[0]), AddMesh(Mark, DotSkins[0]) };
		for (UProceduralMeshComponent* Part : { Cube.Block, Cube.Glow, Cube.Arrow, Cube.Dot }) Part->SetVisibility(false);
		Cube.Arrow->SetTranslucentSortPriority(2);
		Cube.Dot->SetTranslucentSortPriority(2);
		Cubes.Add(Cube);
	}
	const FCrossfadeMesh Ball = FCrossfadeMesh::Bomb();
	for (int32 I = 0; I < 6; I++)
	{
		Bombs.Add(AddMesh(Ball, Vertex));
		Bombs.Last()->SetVisibility(false);
	}
	UProceduralMeshComponent* Glowing = AddMesh(FCrossfadeMesh(), Vertex);
	Lights.Open(Glowing, Material(TEXT("M_Light")));
	const FCrossfadeMesh Corner = FCrossfadeMesh::Brackets();
	for (int32 I = 0; I < 8; I++)
	{
		TargetSkins.Add(Tinted(TEXT("M_Flat"), FLinearColor::White));
		Targets.Add(AddMesh(Corner, TargetSkins.Last()));
		Targets.Last()->SetVisibility(false);
	}
	const FCrossfadeMesh Half = FCrossfadeMesh::RoundedBox(FVector(50, 50, 24.5), 5.8, 2);
	const FCrossfadeMesh Spark = FCrossfadeMesh::RoundedBox(FVector(3, 0.45, 0.45), 0.1, 1);
	for (FBurst& Each : Bursts)
		for (int32 I = 0; I < 18; I++)
		{
			FShard Shard{ AddMesh(I < 2 ? Half : Spark, FlatSkins[2]), FVector::ZeroVector, 0, I < 2 ? float(crossfade::CubeSize) : 1.f };
			Shard.Mesh->SetVisibility(false);
			Each.Shards.Add(Shard);
		}

	Brand = SCrossfadePanel::LoadLogo();
	for (const TCHAR* Name : { TEXT("Vinyl"), TEXT("Halo"), TEXT("Sunset"), TEXT("Dial"), TEXT("Danger"),
		TEXT("Level0"), TEXT("Level1"), TEXT("Level2"), TEXT("Hand0"), TEXT("Hand1"), TEXT("Hand2"),
		TEXT("Restart"), TEXT("Songs"), TEXT("Wave0"), TEXT("Wave1"), TEXT("Wave2"), TEXT("Pin"), TEXT("Play"), TEXT("Gear"), TEXT("Power"), TEXT("Speaker"), TEXT("Bin"),
		TEXT("Arrow"), TEXT("Back"), TEXT("Cross"), TEXT("Swing"), TEXT("Quick"),
		TEXT("Walls"), TEXT("Bomb"), TEXT("Energy"), TEXT("Trail"), TEXT("Drop"), TEXT("Slow"), TEXT("Start"), TEXT("More"),
		TEXT("Mic"), TEXT("Lyrics"), TEXT("Swears"), TEXT("Voice"), TEXT("Words"), TEXT("Tap"),
		TEXT("World0"), TEXT("World1"), TEXT("World2"), TEXT("World3"), TEXT("World4"), TEXT("World5") })
	{
		const FString Path = FPaths::ProjectContentDir() / TEXT("MenuArt/Orbit") / (FString(Name) + TEXT(".png"));
		UTexture2D* Asset = FImageUtils::ImportFileAsTexture2D(Path);
		if (!Asset) UE_LOG(LogCrossfade, Warning, TEXT("Missing Orbit texture %s"), Name);
		Orbit.Add(Name, Asset);
	}
	if (!Brand) UE_LOG(LogCrossfade, Error, TEXT("Missing Art/Crossfade.png"));
	MenuCard = AddPanel(MenuPanel, MenuPixels, MenuWidth, MenuHeight, MenuDistance);
	if (Brand)
	{
		// Extend above the library while keeping its original center at the laser plane origin.
		constexpr float Top = MenuAbove, Bottom = MenuBelow;
		MenuCard->SetDrawSize(MenuPixels + FVector2D(0, Top + Bottom));
		MenuCard->SetPivot(FVector2D(.5, (MenuPixels.Y * .5 + Top) / (MenuPixels.Y + Top + Bottom)));
		MenuCard->SetSlateWidget(SNew(SBox).Padding(FMargin(0, Top, 0, Bottom))[MenuPanel.ToSharedRef()]);
	}
	HudCard = AddPanel(HudPanel, HudPixels, 2.94, 0.93, 2.70);
	// Below the score, and above where any block flies.
	LyricCard = AddPanel(LyricPanel, LyricPixels, 2.42, 0.31, 2.70);
	LyricCard->SetVisibility(false);
	// Low and tilted up like a mixing desk, under the path of the blocks.
	ConsoleCard = AddPanel(ConsolePanel, ConsolePixels, 1.5, -.82, 1.35);
	ConsoleCard->SetWorldRotation(FRotationMatrix::MakeFromXZ(FVector(-1.35, 0, .82), FVector::UpVector).ToQuat());
	ConsoleCard->SetVisibility(false);
#if !UE_BUILD_SHIPPING
	// For pictures of the game without its panels, such as the icon.
	if (FParse::Param(FCommandLine::Get(), TEXT("CrossfadePoster"))) for (UWidgetComponent* Each : { MenuCard.Get(), HudCard.Get(), LyricCard.Get() }) Each->SetHiddenInGame(true);
#endif

	FCrossfadeWords::Retime();
	Music = FCrossfadeSource::Open();
	SongPage = MakeUnique<FCrossfadeDrop>(bSongPage);
	Home();
#if !UE_BUILD_SHIPPING
	// Development only: plays by itself, to test timing and rendering unattended.
	FString Query, Id;
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeSearch="), Query);
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeFetch="), Id);
	bButtonTest = FParse::Param(FCommandLine::Get(), TEXT("CrossfadeButtons"));
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeButtonStep="), TestStep); // Skip ahead to this one
	bDemo = FParse::Param(FCommandLine::Get(), TEXT("CrossfadeDemo")) || FPaths::FileExists(FPaths::ProjectSavedDir() / TEXT("demo.txt"));
#if PLATFORM_ANDROID
	if (FILE* Flag = fopen(TCHAR_TO_UTF8(*(FCrossfadeAudio::MusicFolder() / TEXT("../demo.txt"))), "r")) { bDemo = true; fclose(Flag); }
	if (bDemo) FFileHelper::LoadFileToString(DemoOptions, *(FCrossfadeAudio::MusicFolder() / TEXT("../demo.txt")));
	if (FILE* Flag = fopen(TCHAR_TO_UTF8(*(FCrossfadeAudio::MusicFolder() / TEXT("../buttons.txt"))), "r")) { bButtonTest = true; fclose(Flag); }
	// The headset has no command line to type on, so a file with a query or an id starts a search or a fetch.
	FFileHelper::LoadFileToString(Query, *(FCrossfadeAudio::MusicFolder() / TEXT("../search.txt")));
	FFileHelper::LoadFileToString(Id, *(FCrossfadeAudio::MusicFolder() / TEXT("../fetch.txt")));
#endif
	DemoOptions = FString(FCommandLine::Get()) + TEXT(" ") + DemoOptions;
	if (bButtonTest)
	{
		// Every step expects the usual settings, whatever was saved here before.
		Models.Words = FCrossfadeWords::HasWordModel(1) ? 1 : 0;
		Models.Voice = FCrossfadeWords::HasVoiceModel() ? 1 : 0;
		Models.Swears = 1;
		Models.bLyrics = Models.bKaraoke = false;
		for (int32& Each : Changes) Each = 0;
	}
	FParse::Value(*DemoOptions, TEXT("CrossfadeWordModel="), Models.Words);
	FParse::Value(*DemoOptions, TEXT("CrossfadeVoiceModel="), Models.Voice);
	FParse::Value(*DemoOptions, TEXT("CrossfadeSwears="), Models.Swears);
	FParse::Bool(*DemoOptions, TEXT("CrossfadeLyrics="), Models.bLyrics);
	FParse::Bool(*DemoOptions, TEXT("CrossfadeKaraoke="), Models.bKaraoke);
	FParse::Value(*DemoOptions, TEXT("CrossfadeLevel="), Level);
	if (FParse::Value(*DemoOptions, TEXT("CrossfadeHitSound="), HitSound)) HitSound = FMath::Clamp(HitSound, 0, 2);
	if (FParse::Value(*DemoOptions, TEXT("CrossfadeComboWorld="), ComboWorld)) ComboWorld = FMath::Clamp(ComboWorld, 0, 2);
	Level = FMath::Clamp(Level, 0, 2);
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeChanges="), Changes[Level]);
	FString Wanted;
	if (FParse::Value(*DemoOptions, TEXT("CrossfadeSong="), Wanted))
		for (const FString& File : Songs) if (File.StartsWith(Wanted)) { Select(File); break; }
	Query.TrimStartAndEndInline();
	Id.TrimStartAndEndInline();
	if (!Query.IsEmpty() || !Id.IsEmpty()) FCrossfadeSource::Probe(Query, Id);
#endif
}

void ACrossfadePawn::EndPlay(const EEndPlayReason::Type Reason)
{
	Audio->Preview();
	Music.Reset();
	SongPage.Reset();
	ClearCovers();
	if (PrepStop) *PrepStop = true;
	if (PrepPending.IsValid()) PrepPending.Wait();
	if (Pending.IsValid()) Pending.Wait();
	if (SlowPending.IsValid()) SlowPending.Wait();
	if (LevelPending.IsValid()) LevelPending.Wait();
	Words.Reset();
	PrepWords.Reset();
	if (Retired.IsValid()) Retired.Wait();
	if (PrepRetired.IsValid()) PrepRetired.Wait();
	Audio.Reset();
	Super::EndPlay(Reason);
}

/** Rebuild everything around the player as another world. */
void ACrossfadePawn::Travel(int32 To)
{
	if (To == Place) return;
	Place = To;
	const TCHAR* Backdrop[3] = { TEXT("M_Sky"), TEXT("M_Track"), TEXT("M_Scene") };
	for (int32 I = 0; I < 3; I++) Arena[I] = UMaterialInstanceDynamic::Create(Material(*(Backdrop[I] + (To ? FString::FromInt(To) : FString()))), this);
	for (int32 I = 0; I < 2; I++) Ground[I]->SetMaterial(0, Arena[I]);
	Ground[2]->ClearAllMeshSections();
	const FCrossfadeMesh Horizon = FCrossfadeMesh::Scenery(To);
	Horizon.Apply(Ground[2], Arena[2]);
	const FCrossfadeMesh Stretch = FCrossfadeMesh::Roadside(To);
	for (auto& Each : Roadside)
	{
		Each->ClearAllMeshSections();
		Stretch.Apply(Each, Arena[2]);
		// Neon City's cars fly out of the stretch they belong to, so it has to be drawn even when it is itself out of sight.
		Each->SetBoundsScale(To == 1 ? 3 : 1);
	}
	UE_LOG(LogCrossfade, Display, TEXT("World: %s, %d triangles far away and %d in each of %d stretches"), Worlds[To], Horizon.Triangles.Num() / 3, Stretch.Triangles.Num() / 3, int32(UE_ARRAY_COUNT(Roadside)));
}

/** Somewhere new for each song, unless the player chose a place to stay. */
void ACrossfadePawn::TravelOn()
{
	Travel(World ? World - 1 : (Place + 1 + FMath::RandHelper(UE_ARRAY_COUNT(Worlds) - 1)) % UE_ARRAY_COUNT(Worlds));
}

void ACrossfadePawn::PaintSabers()
{
	for (int32 H = 0; H < 2; H++)
	{
		const FDye& Dye = Dyes[Dyed[H]];
		Neon[H] = Dye.Bright;
		BladeTint[H] = Dye.Tint;
		CubeSkins[H]->SetVectorParameterValue(TEXT("Rich"), Dye.Rich);
		for (UMaterialInstanceDynamic* Each : { CubeSkins[H].Get(), ArrowSkins[H].Get(), DotSkins[H].Get(), BeamSkins[H].Get() }) Each->SetVectorParameterValue(TEXT("Tint"), Dye.Tint);
		GlowSkins[H]->SetVectorParameterValue(TEXT("Tint"), Dye.Tint * 1.7f);
		FlatSkins[H]->SetVectorParameterValue(TEXT("Tint"), Dye.Tint);
		Hilts[H]->ClearAllMeshSections();
		MakeHilt(Dye.Tint).Apply(Hilts[H], Material(TEXT("M_Vertex")));
	}
}

/** Another color for one hand, which the other doesn't have. */
void ACrossfadePawn::DyeSaber(int32 H)
{
	constexpr int32 Count = UE_ARRAY_COUNT(Dyes);
	Dyed[H] = (Dyed[H] + 1) % Count;
	if (Dyed[H] == Dyed[1 - H]) Dyed[H] = (Dyed[H] + 1) % Count;
	PaintSabers();
}

const TCHAR* ACrossfadePawn::DyeName(int32 H) const { return Dyes[Dyed[H]].Name; }
const TCHAR* ACrossfadePawn::WorldName(int32 Which) { return Which ? Worlds[Which - 1] : TEXT("Random"); }

/**
 * A settings file copied here over USB belongs to another user. The game can read it, but everything it
 * saves would be lost. The folder is the game's own, so put a copy that it owns in the file's place.
 */
static void OwnSettings()
{
	IFileManager& Files = IFileManager::Get();
	const FString Path = FConfigCacheIni::GetDestIniFilename(TEXT("GameUserSettings"), nullptr, *FPaths::GeneratedConfigDir()), Copy = Path + TEXT(".own");
	if (!Files.FileExists(*Path) && Files.FileExists(*Copy)) Files.Move(*Path, *Copy); // Cut off halfway last time
	if (!Files.FileExists(*Path) || !Files.IsReadOnly(*Path)) return;
	TArray<uint8> Bytes;
	const bool bDone = FFileHelper::LoadFileToArray(Bytes, *Path) && FFileHelper::SaveArrayToFile(Bytes, *Copy) && Files.Delete(*Path, false, true) && Files.Move(*Path, *Copy);
	if (bDone && !Files.IsReadOnly(*Path)) { UE_LOG(LogCrossfade, Display, TEXT("The settings file was locked. It can be saved again.")); }
	else { UE_LOG(LogCrossfade, Error, TEXT("The settings file is locked, so scores and settings can't be saved")); }
}

void ACrossfadePawn::LoadPrefs()
{
	OwnSettings();
	auto Int = [](const TCHAR* Key, int32& Value) { GConfig->GetInt(Prefs, Key, Value, GGameUserSettingsIni); };
	// "Level" held the old difficulties, whose Hard is now Easy.
	Int(TEXT("Difficulty"), Level);
	Int(TEXT("Setup"), Setup);
	Level = FMath::Clamp(Level, 0, 2);
	Setup = FMath::Clamp(Setup, 0, 2);
	Int(TEXT("World"), World);
	Int(TEXT("LeftColor"), Dyed[0]);
	Int(TEXT("RightColor"), Dyed[1]);
	Int(TEXT("SortBy"), SortBy);
	Int(TEXT("HitSound"), HitSound);
	Int(TEXT("ComboWorld"), ComboWorld);
	ComboWorld = FMath::Clamp(ComboWorld, 0, 2);
	HitSound = FMath::Clamp(HitSound, 0, 2);
	SortBy = FMath::Clamp(SortBy, 0, 4);
#if !UE_BUILD_SHIPPING
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeWorld="), World);
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeLeft="), Dyed[0]);
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeRight="), Dyed[1]);
#endif
	World = FMath::Clamp(World, 0, int32(UE_ARRAY_COUNT(Worlds)));
	for (int32& Each : Dyed) Each = FMath::Clamp(Each, 0, int32(UE_ARRAY_COUNT(Dyes)) - 1);
	if (Dyed[0] == Dyed[1]) { Dyed[0] = 0; Dyed[1] = 1; }
	for (int32 I = 0; I < 3; I++)
	{
		Int(*FString::Printf(TEXT("Modifiers%d"), I), Changes[I]);
		Changes[I] &= ~(1 << 12); // Memory, which is gone
	}
	Int(TEXT("WordModel"), Models.Words);
	Int(TEXT("VoiceModel"), Models.Voice);
	Int(TEXT("Swears"), Models.Swears);
	Models.Words = FMath::Clamp(Models.Words, 0, 2);
	Models.Voice = FMath::Clamp(Models.Voice, 0, 1);
	Models.Swears = FMath::Clamp(Models.Swears, 0, 3);
	GConfig->GetBool(Prefs, TEXT("Lyrics"), Models.bLyrics, GGameUserSettingsIni);
	GConfig->GetBool(Prefs, TEXT("Karaoke"), Models.bKaraoke, GGameUserSettingsIni);
	GConfig->GetBool(Prefs, TEXT("SongPage"), bSongPage, GGameUserSettingsIni);
	// A build made without the models can't use them.
	if (!FCrossfadeWords::HasWordModel(1) || !FCrossfadeWords::HasWordModel(2)) Models.Words = 0;
	if (!FCrossfadeWords::HasVoiceModel()) Models.Voice = 0;
	UE_LOG(LogCrossfade, Display, TEXT("Models: words %s, voice %s"), FCrossfadeWords::HasWordModel(1) ? TEXT("ready") : TEXT("missing"), FCrossfadeWords::HasVoiceModel() ? TEXT("ready") : TEXT("missing"));
	GConfig->GetFloat(Prefs, TEXT("DelayMs"), DelayMs, GGameUserSettingsIni);
	float Volume = Audio->Volume;
	GConfig->GetFloat(Prefs, TEXT("Volume"), Volume, GGameUserSettingsIni);
	Audio->Volume = FMath::Clamp(Volume, 0.f, 1.f);
}

void ACrossfadePawn::SavePrefs()
{
	GConfig->SetInt(Prefs, TEXT("Difficulty"), Level, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("Setup"), Setup, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("World"), World, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("LeftColor"), Dyed[0], GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("RightColor"), Dyed[1], GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("SortBy"), SortBy, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("HitSound"), HitSound, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("ComboWorld"), ComboWorld, GGameUserSettingsIni);
	for (int32 I = 0; I < 3; I++) GConfig->SetInt(Prefs, *FString::Printf(TEXT("Modifiers%d"), I), Changes[I], GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("WordModel"), Models.Words, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("VoiceModel"), Models.Voice, GGameUserSettingsIni);
	GConfig->SetInt(Prefs, TEXT("Swears"), Models.Swears, GGameUserSettingsIni);
	GConfig->SetBool(Prefs, TEXT("Lyrics"), Models.bLyrics, GGameUserSettingsIni);
	GConfig->SetBool(Prefs, TEXT("Karaoke"), Models.bKaraoke, GGameUserSettingsIni);
	GConfig->SetBool(Prefs, TEXT("SongPage"), bSongPage, GGameUserSettingsIni);
	GConfig->SetFloat(Prefs, TEXT("DelayMs"), DelayMs, GGameUserSettingsIni);
	GConfig->SetFloat(Prefs, TEXT("Volume"), Audio->Volume, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

FString ACrossfadePawn::BestKey() const
{
	// Walls, trails and the rest began a third set of best scores.
	FString Key = FString::Printf(TEXT("Best3_%08x_%d_%d"), GetTypeHash(Selected), Level, Setup);
	// Each choice of modifiers has its own best score.
	if (Tune.Amount != 1 || Tune.Offbeats > 0 || Tune.bHalf || Tune.bSteady) Key += FString::Printf(TEXT("_t%d_%d_%d%d"), FMath::RoundToInt32(Tune.Amount * 100), FMath::RoundToInt32(Tune.Offbeats * 100), Tune.bHalf, Tune.bSteady);
	if (Changes[Level]) Key += FString::Printf(TEXT("_%d"), Changes[Level]);
	// Bleeps pay a bonus, so a play with any of them has its own too.
	if (Game && Game->Notes.size() && std::any_of(Game->Notes.begin(), Game->Notes.end(), [](const crossfade::Note& N) { return N.Bleep > 0; })) Key += TEXT("_bleeps");
	return Key;
}

void ACrossfadePawn::Select(const FString& File)
{
	if (Mode != EMode::Menu || !Songs.Contains(File)) return;
	Selected = File;
	Message.Empty();
	PreviewSelected();
}

void ACrossfadePawn::PreviewSelected()
{
	// Cut the voice once the song is known. Until its clean copy is ready, go quiet instead.
	const FString Clean = !Selected.IsEmpty() ? FCrossfadeWords::CleanCopy(Selected, Models) : FString();
	PreviewSwears = Models.Filter() && Clean.IsEmpty() ? FCrossfadeWords::KnownSwears(Selected, Models.Words) : std::vector<crossfade::Span>();
	UE_LOG(LogCrossfade, Display, TEXT("Preview: %s, %d quiet spots"), Clean.IsEmpty() ? TEXT("original") : TEXT("clean copy"), int32(PreviewSwears.size()));
	Audio->Preview(!Clean.IsEmpty() ? Clean : Selected.IsEmpty() ? FString() : FCrossfadeAudio::MusicFolder() / Selected, false, Selected.IsEmpty() ? 1 : FCrossfadeAudio::GainOf(Selected));
}

/** From the menu, a song's own screen, or a pause. Done goes back to wherever that was. */
void ACrossfadePawn::OpenSettings()
{
	bDeleting = bStartWhenReady = false;
	bSettings = true;
	if (Mode == EMode::Paused) bModelPage = false;
}

void ACrossfadePawn::CloseSettings()
{
	bSettings = false;
	// Lyrics, swear words and karaoke are worked into a song as it loads, so load it again.
	if (Mode != EMode::Loading || !Track || TrackModels == Models) return;
	DropTrack();
	Load();
}

void ACrossfadePawn::DropTrack()
{
	if (Words)
	{
		// A busy model takes a moment to stop, so don't hold up the game for it.
		if (Retired.IsValid()) Retired.Wait();
		Retired = Async(EAsyncExecution::Thread, [Old = MoveTemp(Words)]() mutable { Old.Reset(); });
	}
	bStartAgain = false;
	Track.reset();
	SlowTrack.reset();
	Lyrics.clear();
	LyricRows.clear();
	LyricVersion = 0;
	LyricKey.Empty();
}

FString ACrossfadePawn::Waiting() const
{
	if (!Track) return FString();
	// Slowing a song down copies all of it, so it needs to be finished first.
	if (PracticeSpeed && SlowIndex != PracticeSpeed)
	{
		if (!Track->bWhole) return TEXT("Decoding audio...");
		return Words && Words->IsChanging() ? FString::Printf(TEXT("Taking out the voice... %d%%"), int32(Words->Progress() * 100)) : FString();
	}
	// Otherwise the first few seconds are enough. The rest is decoded far faster than it plays.
	const double Safe = Words ? Words->SafeTo() : double(Track->Ready) / Track->SampleRate;
	return PracticeSpeed || Safe >= FMath::Min(Track->Duration - 0.1, StartsAt() + 2.5) || (!Words && Track->bWhole) ? FString() : FString(TEXT("Decoding audio..."));
}

/** Let the player show the game where the beat is. */
void ACrossfadePawn::BeginTapping(double From)
{
	if (!Track) return;
	TapFrom = From;
	Taps.clear();
	TapNews.Empty();
	bTapped = false;
	Audio->SetClicks({});
	Audio->Play(Track, From);
	Mode = EMode::Tapping;
}

void ACrossfadePawn::Tap()
{
	if (bTapped) return;
	const double Time = Audio->SongTimeAt(FCrossfadeAudio::HostNow()) - DelayMs * 0.001;
	// Start again after a long pause.
	if (Taps.size() && Time - Taps.back() > 2.5) Taps.clear();
	if (Taps.size() && Time - Taps.back() < 0.12) return;
	Taps.push_back(Time);
	Rumble(Pointing, .5f, .05f);
	if (int32(Taps.size()) < crossfade::TapsWanted) return;
	const double Was = Track->Beat.Bpm;
	const auto Result = Track->Tap(Taps);
	bTapped = true;
	if (Result == crossfade::Tapped::Unclear) { TapNews = TEXT("Those taps were uneven. Try again?"); Audio->Cue(TEXT("Error"), .5f); return; }
	if (Result == crossfade::Tapped::Same) TapNews = TEXT("The game already had this beat");
	else if (Result == crossfade::Tapped::Moved) TapNews = TEXT("Blocks moved onto your beat");
	else TapNews = FString::Printf(TEXT("Tempo changed from %d to %d BPM"), FMath::RoundToInt32(Was), FMath::RoundToInt32(Track->Beat.Bpm));
	SlowTrack.reset();
	SlowIndex = 0;
	// Tick along, so that the player can hear whether it's right.
	Audio->SetClicks(Track->Beat.Beats);
	Audio->Cue(TEXT("Ready"), .35f);
}

void ACrossfadePawn::PrepareLevel()
{
	if (Mode != EMode::Menu || bSearching || !Songs.Contains(Selected)) return;
	bDeleting = bSettings = false;
	TravelOn();
	Audio->Preview();
	Message.Empty();
	DropTrack();
	Page = PracticeSpeed = PracticeStart = SlowIndex = 0;
	bStartWhenReady = false;
	Mode = EMode::Loading;
	Load();
}

/** Prepare the selected song behind the modifiers. One song loads at a time. */
void ACrossfadePawn::Load()
{
	if (Pending.IsValid()) return;
	PendingFile = Selected;
	if (PrepPending.IsValid() && PrepFile == Selected)
	{
		// It's already being worked on.
		Pending = MoveTemp(PrepPending);
		return;
	}
	if (PrepStop) *PrepStop = true;
	LoadStage.store(FCrossfadeAudio::EStage::Decode);
	Pending = Async(EAsyncExecution::Thread, [Path = FCrossfadeAudio::MusicFolder() / Selected, Stage = &LoadStage]
	{
		return FCrossfadeAudio::Load(Path, *Stage);
	});
}

/** Find the beat of songs that haven't been played yet while the menu is open, one at a time. */
void ACrossfadePawn::Prepare()
{
	if (PrepPending.IsValid() && PrepPending.IsReady())
	{
		const auto Done = PrepPending.Get();
		PrepPending.Reset();
		if (!Done->Error.IsEmpty()) { if (!*PrepStop) PrepSkip.Add(PrepFile); }
		else if (bPrepWords && !*PrepStop && Mode == EMode::Menu)
		{
			// Only the words matter here. What to do about them is up to the play.
			FCrossfadeModels Only = Models;
			Only.Swears = 0;
			Only.bAhead = Models.Filter() > 0;
			Only.bKaraoke = false;
			Only.bGentle = true;
			PrepWords = MakeUnique<FCrossfadeWords>(Done, Only);
		}
	}
	if (Mode != EMode::Menu)
	{
		if (PrepPending.IsValid()) *PrepStop = true;
		DropPrepared();
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (PrepPending.IsValid() || Pending.IsValid() || Now < PrepNext) return;
	PrepNext = Now + 2;
	TArray<FString> Order = { Selected };
	Order.Append(Songs);
	for (const FString& File : Order)
	{
		if (File.IsEmpty() || !Songs.Contains(File) || PrepSkip.Contains(File) || FCrossfadeAudio::IsKnown(File)) continue;
		// A new song's beat matters more than another song's words.
		DropPrepared();
		bPrepWords = false;
		PrepFile = File;
		PrepStop = std::make_shared<std::atomic<bool>>(false);
		LoadStage.store(FCrossfadeAudio::EStage::Decode);
		PrepPending = Async(EAsyncExecution::Thread, [Path = FCrossfadeAudio::MusicFolder() / File, Stage = &LoadStage, Stop = PrepStop] { return FCrossfadeAudio::Load(Path, *Stage, Stop); });
		return;
	}
	PrepNext = Now + 3;
	PrepareWords();
}

/** Stop learning ahead. Whatever was heard so far is saved. */
void ACrossfadePawn::DropPrepared()
{
	if (!PrepWords) return;
	if (PrepRetired.IsValid()) PrepRetired.Wait();
	PrepRetired = Async(EAsyncExecution::Thread, [Old = MoveTemp(PrepWords)]() mutable { Old.Reset(); });
}

/** Once every beat is known, learn words and fit lyrics too, so that the first play has them from the start. */
void ACrossfadePawn::PrepareWords()
{
	const double Now = FPlatformTime::Seconds();
	if (PrepChosen != Selected) { PrepChosen = Selected; PrepChosenAt = Now; }
	// Hiding swear words takes only the words. Lyrics need whatever was found, so a song waits for those.
	int32 Reads = 0; // A few at a time, so that a big library doesn't hold up the picture
	auto Unheard = [&](const FString& File)
	{
		const FString Key = FString::Printf(TEXT("%d %s"), Models.Words, *File);
		if (PrepLearned.Contains(Key) || ++Reads > 5) return false;
		if (!FCrossfadeWords::IsLearned(File, Models.Words)) return true;
		PrepLearned.Add(Key);
		return false;
	};
	auto Wants = [&](const FString& File)
	{
		if (File.IsEmpty() || !Songs.Contains(File) || PrepSkip.Contains(File)) return false;
		if (Models.Filter() && Unheard(File)) return true;
		const bool bVoice = Models.HasLyrics() && Models.Voice;
		const FString Key = FString::Printf(TEXT("fitted %d %s"), bVoice, *File);
		if (PrepLearned.Contains(Key) || !FPaths::FileExists(FCrossfadeWords::FoundFile(File))) return false;
		if (!FCrossfadeWords::IsFitted(File, bVoice)) return true;
		PrepLearned.Add(Key);
		return false;
	};
	if (PrepWords)
	{
		const bool bFailed = !PrepWords->Problem().IsEmpty();
		if (bFailed || (PrepWords->IsDone() && Wants(PrepFile))) PrepSkip.Add(PrepFile);
		// The chosen song goes first, unless the player is still looking around.
		const bool bOther = PrepFile != Selected && Now - PrepChosenAt > 3 && Wants(Selected);
		if (!bFailed && !bOther && !PrepWords->IsDone() && Models.UsesLyrics() && PrepWords->Models.Words == Models.Words) return;
		DropPrepared();
	}
	if (!Models.UsesLyrics() || (PrepRetired.IsValid() && !PrepRetired.IsReady())) return;
	const FString* Next = Wants(Selected) ? &Selected : Songs.FindByPredicate(Wants);
	if (!Next) return;
	PrepFile = *Next;
	bPrepWords = true;
	PrepStop = std::make_shared<std::atomic<bool>>(false);
	LoadStage.store(FCrossfadeAudio::EStage::Decode);
	PrepPending = Async(EAsyncExecution::Thread, [Path = FCrossfadeAudio::MusicFolder() / PrepFile, Stage = &LoadStage, Stop = PrepStop] { return FCrossfadeAudio::Load(Path, *Stage, Stop); });
}

crossfade::Modifiers ACrossfadePawn::Mods() const
{
	crossfade::Modifiers M = crossfade::UsualFor(crossfade::Difficulty(Level));
	bool* Switches[] = { &M.bArrows, &M.bStrict, &M.bSwings, &M.bQuick, &M.bDoubles };
	for (int32 I = 0; I < 5; I++) if (Changes[Level] >> I & 1) *Switches[I] = !*Switches[I];
	bool bGone = false; // Its place was Memory's, and players' saved choices count on the order
	bool* Others[] = { &M.bWalls, &M.bBombs, &M.bEnergy, &M.bTrails, &M.bDrop, &bGone, &M.bBleeps };
	for (int32 I = 0; I < 7; I++) if (Changes[Level] >> (I + 7) & 1) *Others[I] = !*Others[I];
	M.Pace = (M.Pace + (Changes[Level] >> 5 & 3)) % 3;
	return M;
}

/** Everything but the choruses, which are read from a file. Whoever lays out the level adds those. */
crossfade::Options ACrossfadePawn::LevelSetup() const
{
	crossfade::Options Options;
	Options.Duration = Track->Music.To;
	Options.Beat = Track->Beat;
	Options.Level = crossfade::Difficulty(Level);
	Options.Chosen = Mods();
	Options.Slow = Slowness();
	Options.StartAt = StartsAt() * Slowness();
	if (Words) Options.Swears = Words->SwearTimes();
	Options.Sabers = Setup == 2 ? 2 : 1;
	Options.Solo = Setup == 0 ? crossfade::Left : crossfade::Right;
	Options.Tune = Tune;
	return Options;
}

/** What a level depends on that the player can change while it is laid out. */
FString ACrossfadePawn::LevelKey() const
{
	return FString::Printf(TEXT("%p|%d|%d|%d|%d|%d|%d|%d"), Track.get(), int32(Mode), Level, Changes[Level], Setup, PracticeSpeed, PracticeStart, int32(bSettings));
}

void ACrossfadePawn::Start()
{
	if (!Track || LevelPending.IsValid()) return;
	// The first play taught the game the words, so use them now.
	if (Words && Words->IsLearning() && Words->IsDone())
	{
		// The old one puts the song back as it was, so let it finish first.
		Words.Reset();
		Words = MakeUnique<FCrossfadeWords>(Track, Models);
	}
	if (!Waiting().IsEmpty()) { bStartWhenReady = true; bStartAgain = Mode != EMode::Loading; return; }
	bStartAgain = false;
	if (PracticeSpeed && SlowIndex != PracticeSpeed)
	{
		// Stretch the song first, then come back here.
		bStartWhenReady = true;
		if (SlowPending.IsValid()) return;
		SlowJob = PracticeSpeed;
		SlowPending = Async(EAsyncExecution::Thread, [Source = Track, Factor = Slowness()] { return Source->Slowed(Factor); });
		return;
	}
	RememberPlayed();
	LoadTune();
	// Laying out every block of a song takes the headset several frames, so don't hold up the picture for it.
	LevelFor = LevelKey();
	LevelPending = Async(EAsyncExecution::Thread, [Options = LevelSetup(), Song = Track]() mutable
	{
		Options.Choruses = FCrossfadeWords::Choruses(Song->Id, Song->Duration);
		auto Made = MakeUnique<crossfade::Game>(Options);
		UE_LOG(LogCrossfade, Display, TEXT("Bleeps from %d known swears"), int32(Options.Swears.size()));
		return Made;
	});
}

/** The level is ready, so play it. */
void ACrossfadePawn::Begin(TUniquePtr<crossfade::Game> Made)
{
	const double Began = FPlatformTime::Seconds();
	Game = MoveTemp(Made);
	{
		int32 Bleeps = 0;
		for (const crossfade::Note& N : Game->Notes) Bleeps = FMath::Max(Bleeps, N.Bleep);
		UE_LOG(LogCrossfade, Display, TEXT("Bleeps: %d"), Bleeps);
		FString Moments = FString::Printf(TEXT("Biggest moment at %.1f s, choruses"), Game->Peak);
		for (const auto& C : Game->Choruses) Moments += FString::Printf(TEXT(" %.1f-%.1f"), C.first, C.second);
		Moments += TEXT(", drops");
		for (const crossfade::Drop& D : Game->Drops) Moments += FString::Printf(TEXT(" %.1f"), D.Time);
		UE_LOG(LogCrossfade, Display, TEXT("%s"), *Moments);
	}
	PlayCount++;
	bSettings = false;
	bTuning = bTuneDirty = bTuneChanged = false;
	Feedback = TEXT("B / Y  TO TUNE");
	const double From = StartsAt() * Slowness();
	FeedbackUntil = From + 5;
	SpectrumFrame = INDEX_NONE;
	HudKey.Empty();
	FMemory::Memzero(Spectrum);
	Beat = 0;
	Lost = 0;
	for (int32 H = 0; H < 2; H++) Sight[H] = {};
	PausedAt = 0;
	ResetEffects();
	Audio->Cue(TEXT("Play"), .55f);
	SavePrefs();
	bCentered = false;
	Mode = EMode::Playing;
	Audio->Play(PracticeSpeed ? SlowTrack : Track, From, true);
	UE_LOG(LogCrossfade, Display, TEXT("Song begun in %.1f ms"), (FPlatformTime::Seconds() - Began) * 1000);
}

void ACrossfadePawn::Pause()
{
	if (Mode != EMode::Playing) return;
	bSettings = false;
	PausedAt = FMath::Max(0.0, Audio->SongTimeAt(FCrossfadeAudio::HostNow()));
	CloseConsole();
	Audio->Stop();
	Game->ClearBlades();
	Audio->Hum(0);
	Audio->Cue(TEXT("Pause"), .5f);
	Mode = EMode::Paused;
}

void ACrossfadePawn::Resume()
{
	Lost = 0;
	Mode = EMode::Playing;
	Audio->Cue(TEXT("Resume"), .5f);
	Audio->Play(PracticeSpeed ? SlowTrack : Track, PausedAt, true);
}

void ACrossfadePawn::Finish()
{
	Audio->Stop();
	Mode = EMode::Results;
	int32 Previous = 0;
	GConfig->GetInt(Prefs, *BestKey(), Previous, GGameUserSettingsIni);
	// A song cut short, slowed or joined partway doesn't count.
	const bool bCounts = !Game->bFailed && !IsPractice();
	bNewBest = bCounts && Game->Score > Previous;
	Best = bCounts ? FMath::Max(Previous, Game->Score) : Previous;
	Audio->Tune(Game->bFailed ? TEXT("Lose") : bNewBest ? TEXT("Record") : TEXT("Win"), .85f);
	for (int32 H = 0; H < 2; H++)
		UE_LOG(LogCrossfade, Display, TEXT("%s controller: out of view %.1f s in %d spells, longest %.2f s, worked out from the elbow for %.1f s, moved up to %.2f m on return, %d of %d misses just then"), H ? TEXT("Right") : TEXT("Left"),
			Sight[H].Out, Sight[H].Spells, Sight[H].Longest, Sight[H].Guessed, Sight[H].Jump, Sight[H].Missed, Sight[H].Misses);
	GConfig->SetInt(Prefs, *BestKey(), Best, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	UE_LOG(LogCrossfade, Display, TEXT("Hits land %+.0f ms from the beat on average"), Game->Hits ? 1000 * Game->Late / Game->Hits : 0.);
	UE_LOG(LogCrossfade, Display, TEXT("%s: score %d, %d hits, %d misses, %d perfect, average cut %d, %d bombs and %d walls hit, %d trails held, %d let go, energy %.2f, most lights %d"), Game->bFailed ? TEXT("Out of energy") : TEXT("Finished"),
		Game->Score, Game->Hits, Game->Misses, Game->Perfect, Game->AverageCut(), Game->BombsHit, Game->WallsHit, Game->TrailsHeld, Game->TrailsLost, Game->Energy, MostLights);
	UE_LOG(LogCrossfade, Display, TEXT("Bleeps hit %d, lost %d"), Game->BleepsHit, Game->BleepsLost);
}

void ACrossfadePawn::Home()
{
	Audio->Stop();
	Game.Reset();
	DropTrack();
	Mode = EMode::Menu;
	FirstSong = 0;
	RefreshLibrary();
	if (Songs.Num())
	{
		// Stay on the last song, wherever the chosen order puts it.
		FString Last;
		GConfig->GetString(TEXT("Crossfade"), TEXT("LastPlayed"), Last, GGameUserSettingsIni);
		const int32 At = SortBy ? FMath::Max(0, Songs.Find(Last)) : 0;
		FirstSong = FMath::Clamp(At - 2, 0, FMath::Max(0, Songs.Num() - 6));
		Select(Songs[At]);
	}
	else { Audio->Preview(); Selected.Empty(); Message.Empty(); }
}

/** The song position the player will hear when this frame reaches their eyes. */
double ACrossfadePawn::SongTime()
{
	const double Now = FCrossfadeAudio::HostNow();
	double Shown = Now + 0.02;
#if PLATFORM_ANDROID
	if (GEngine->XRSystem.IsValid())
		if (const IOpenXRHMD* Xr = GEngine->XRSystem->GetIOpenXRHMD())
			if (const double Display = Xr->GetDisplayTime() * 1e-9; Display > Now - 0.02 && Display < Now + 0.1) Shown = Display;
#endif
	return Audio->SongTimeAt(Shown) - DelayMs * 0.001;
}

bool ACrossfadePawn::AreSabersTracked() const { return Setup == 2 ? bTracked[0] && bTracked[1] : bTracked[Setup]; }

void ACrossfadePawn::Recenter()
{
	FQuat Turn;
	FVector Head;
	if (!GEngine->XRSystem.IsValid() || !GEngine->XRSystem->GetCurrentPose(IXRTrackingSystem::HMDDeviceId, Turn, Head)) return;
	const FRotator Yaw(0, -Turn.Rotator().Yaw, 0);
	Origin->SetRelativeLocationAndRotation(-Yaw.RotateVector(Head), Yaw);
	bCentered = true;
}

void ACrossfadePawn::ReadInput(float Dt)
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	bTrigger = bPauseButton = bBackButton = false;
	ScrollAxis = 0;
	if (!Player) return;
	const UEnhancedPlayerInput* Input = Cast<UEnhancedPlayerInput>(Player->PlayerInput);
	if (!Input) return;
	if (ScrollAction && Mode == EMode::Menu)
	{
		const FVector2D Stick = Input->GetActionValue(ScrollAction).Get<FVector2D>();
		ScrollAxis = FMath::Abs(Stick.X) >= FMath::Abs(Stick.Y) ? Stick.X : -Stick.Y;
	}
	// OpenXR delivers presses to input actions. It never sends the raw keys.
	bool bPressed[ButtonCount];
	for (int32 I = 0; I < ButtonCount; I++)
	{
		const bool bDown = Actions[I] && Input->GetActionValue(Actions[I]).Get<bool>();
		bPressed[I] = bDown && !bHeld[I];
		bHeld[I] = bDown;
		if (bPressed[I]) UE_LOG(LogCrossfade, Display, TEXT("Pressed %s in mode %d"), *Actions[I]->GetName(), int32(Mode));
	}
	for (int32 H = 0; H < 2; H++)
		if (bPressed[H])
		{
			bTrigger = true;
			Pointing = H;
		}
	bPauseButton = bPressed[PauseButton] || bPressed[MenuButton];
	// A and X also select, except where they pause and resume.
	if (bPressed[PauseButton] && Mode != EMode::Playing && (Mode != EMode::Paused || bSettings)) bTrigger = true;
	bBackButton = bPressed[BackButton];
}

/**
 * Where a hand is, even just after the cameras lose sight of it. The controller
 * still feels itself turning, so follow that and keep the hand where it was beside the player.
 */
void ACrossfadePawn::FindHand(int32 H, FVector& Hand, FQuat& Turn)
{
	constexpr float Guessing = 3, Frozen = 0.5f; // Seconds with and without its rotation
	const FVector Eye = Camera->GetComponentLocation();
	const bool bSeen = Grips[H]->IsTracked() && Aims[H]->IsTracked();
	const bool bView = bSeen && Grips[H]->CurrentTrackingStatus == ETrackingStatus::Tracked;
	if (bSeen)
	{
		Hand = Grips[H]->GetComponentLocation();
		Turn = Aims[H]->GetComponentQuat();
		if (Away[H] > 0.1f) UE_LOG(LogCrossfade, Display, TEXT("%s controller back after %.2f s"), H ? TEXT("Right") : TEXT("Left"), Away[H]);
		Away[H] = 0;
		bTracked[H] = bKnown[H] = true;
	}
	else
	{
		bool bTurning = false;
		Hand = Eye + HandFrom[H];
		Turn = Turned[H];
		const FName Source = Aims[H]->GetTrackingMotionSource();
		for (IMotionController* Each : IModularFeatures::Get().GetModularFeatureImplementations<IMotionController>(IMotionController::GetModularFeatureName()))
		{
			FRotator Rotation = FRotator::ZeroRotator;
			FVector Ignored;
			// This version answers with whatever is known, and no rotation at all is exactly zero.
			if (!Each || !Each->GetControllerOrientationAndPosition(0, Source, Rotation, Ignored, 100) || Rotation.IsZero()) continue;
			Turn = Origin->GetComponentQuat() * Rotation.Quaternion();
			bTurning = true;
			break;
		}
		Away[H] += GetWorld()->GetDeltaSeconds();
		bTracked[H] = bKnown[H] && Mode == EMode::Playing && Away[H] < (bTurning ? Guessing : Frozen);
	}
	// The cameras can't see hands that are low or far to the side. The gyroscope still can.
	if (bSeen) HandFrom[H] = Hand - Eye;
	const crossfade::Vec Ahead = FromWorld(Turn.GetForwardVector() * 100);
	const float Dt = GetWorld()->GetDeltaSeconds();
	Hand = ToWorld(Arms[H].Find(FromWorld(Eye), FromWorld(Hand), Ahead, bView, Dt));
	bSwept[H] = Arms[H].Jump < .8;
	if (Mode == EMode::Playing && Game)
	{
		FView& Each = Sight[H];
		if (!bView)
		{
			Each.Out += Dt;
			Each.Spells += bInView[H];
			Each.Longest = FMath::Max(Each.Longest, float(Arms[H].Unseen));
			Each.Last = SongTime();
			if (Arms[H].Guess > .5) Each.Guessed += Dt;
		}
		Each.Jump = FMath::Max(Each.Jump, float(Arms[H].Jump));
	}
	bInView[H] = bView;
	Turned[H] = Turn;
}

void ACrossfadePawn::PoseSabers()
{
	const FVector Eye = Camera->GetComponentLocation();
	const FVector Lean = FVector(0.88, 0, 0.48).GetSafeNormal();
	for (int32 H = 0; H < 2; H++)
	{
		if (!bDemo)
		{
			FVector Hand;
			FQuat Turn;
			FindHand(H, Hand, Turn);
			const FVector Along = Turn.RotateVector(Lean);
			const FVector Base = Hand + Along * 10;
			Blades[H] = { crossfade::Hand(H), FromWorld(Base), FromWorld(Base + Along * SaberLength * 100), Arms[H].Loose };
			const float Dt = GetWorld()->GetDeltaSeconds();
			if (Dt > 0) HandSpeed[H] = FVector::Dist(Hand, LastHand[H]) / 100 / Dt;
			LastHand[H] = Hand;
			// Attached to the grip, the saber also gets the headset's last-moment pose update.
			Sabers[H]->SetWorldLocationAndRotation(Base, Along.ToOrientationQuat());
		}
		else
		{
			bSwept[H] = true;
			const FVector Base = ToWorld(Blades[H].Base), Tip = ToWorld(Blades[H].Tip);
			Sabers[H]->SetWorldLocationAndRotation(Base, (Tip - Base).ToOrientationQuat());
		}
		const bool bActive = bTracked[H] && (Setup == 2 || Setup == H || Mode == EMode::Menu || Mode == EMode::Loading);
		const bool bBlade = bActive && Mode == EMode::Playing;
		Sabers[H]->SetVisibility(bActive, true);
		Beams[H]->SetVisibility(bBlade);
		// Roll the glowing strip around the blade until it faces the eyes.
		const FVector Base = Sabers[H]->GetComponentLocation(), Along = Sabers[H]->GetForwardVector();
		const FVector Side = FVector::CrossProduct(Along, Eye - Base).GetSafeNormal();
		if (!Side.IsNearlyZero()) Beams[H]->SetWorldRotation(FRotationMatrix::MakeFromXY(Along, Side).ToQuat());
	}
}

void ACrossfadePawn::PointAtMenu()
{
	Pointer = FVector2D(-1);
	FVector2D Tips[2] = { FVector2D(-1), FVector2D(-1) };
	for (int32 H = 0; H < 2; H++)
	{
		const bool bShow = Mode != EMode::Playing && bTracked[H] && !bDemo;
		Lasers[H]->SetVisibility(bShow);
		if (!bShow) continue;
		const FVector From = Aims[H]->GetComponentLocation(), Along = Aims[H]->GetForwardVector();
		double Distance = 300;
		if (Along.X > 0.05)
		{
			const double Reach = (MenuDistance * 100 - From.X) / Along.X;
			const FVector Hit = From + Along * Reach;
			const double Scale = MenuPixels.X / (MenuWidth * 100);
			const FVector2D At(MenuPixels.X / 2 + Hit.Y * Scale, MenuPixels.Y / 2 - (Hit.Z - MenuHeight * 100) * Scale);
			if (Reach > 0 && MenuReach.IsInside(At))
			{
				Distance = Reach;
				Tips[H] = At;
				if (H == Pointing || !bTracked[1 - H]) Pointer = At;
			}
		}
		Lasers[H]->SetWorldLocationAndRotation(From, Along.ToOrientationQuat());
		Lasers[H]->SetWorldScale3D(FVector(Distance / 100, 1, 1));
	}
#if !UE_BUILD_SHIPPING && !PLATFORM_ANDROID
	if (bDemo && FParse::Param(FCommandLine::Get(), TEXT("CrossfadeTips")))
	{
		Tips[0] = bSettings ? FVector2D(-1) : FVector2D(94, 310);
		Tips[1] = Pointer = bSettings ? FVector2D(1114, 578) : FVector2D(563, 332);
	}
#endif
	MenuPanel->SetTips(Tips[0], Tips[1]);
}

/** Where each controller points on the desk, even past its edges while a knob is held. */
void ACrossfadePawn::PointAtConsole()
{
	ConsoleTips[0] = ConsoleTips[1] = FVector2D(-1);
	if (Mode != EMode::Playing || !bTuning) return;
	FVector2D Shown[2] = { FVector2D(-1), FVector2D(-1) };
	for (int32 H = 0; H < 2 && !bDemo; H++)
	{
		if (!bTracked[H]) continue;
		const FTransform Desk = ConsoleCard->GetComponentTransform();
		const FVector From = Aims[H]->GetComponentLocation(), Along = Aims[H]->GetForwardVector(), Face = Desk.GetUnitAxis(EAxis::X);
		const double Toward = -(Along | Face);
		if (Toward < .05) continue;
		const double Reach = ((From - Desk.GetLocation()) | Face) / Toward;
		if (Reach <= 0) continue;
		const FVector Local = Desk.InverseTransformPosition(From + Along * Reach);
		const FVector2D At(ConsolePixels.X / 2 - Local.Y, ConsolePixels.Y / 2 - Local.Z);
		const bool bInside = FBox2D(FVector2D(0), ConsolePixels).IsInside(At), bHolding = Grabbed >= 0 && GrabHand == H;
		if (!bInside && !bHolding) continue;
		ConsoleTips[H] = At;
		if (bInside) Shown[H] = At;
		Lasers[H]->SetVisibility(true);
		Lasers[H]->SetWorldLocationAndRotation(From, Along.ToOrientationQuat());
		Lasers[H]->SetWorldScale3D(FVector(Reach / 100, 1, 1));
	}
	ConsolePanel->SetTips(Shown[0], Shown[1]);
}

void ACrossfadePawn::Quit()
{
	UE_LOG(LogCrossfade, Display, TEXT("Quitting"));
	Audio->Preview();
	Audio->Stop();
	SavePrefs();
	FPlatformMisc::RequestExit(false);
}

/** Do what a button does, with a sound to match. */
void ACrossfadePawn::Press(const FCrossfadeCanvas::FButton& Button)
{
	const EMode Before = Mode;
	const int32 Was = Changes[Level];
	const crossfade::Modifiers Old = Mods();
	const FString Label = Button.Label; // The action may redraw the menu
	Button.Action();
	MenuKey.Empty();
	auto Is = [&](std::initializer_list<const TCHAR*> Names) { for (const TCHAR* Name : Names) if (Label == Name) return true; return false; };
	if (Label == TEXT("Hit sound") || Label == TEXT("Resume") || (Mode == EMode::Playing && Before != Mode)) return; // These have their own
	const TCHAR* Sound = TEXT("Select");
	if (Is({ TEXT("DIFFICULTY"), TEXT("SABERS"), TEXT("Block speed"), TEXT("Song speed"), TEXT("Start from"), TEXT("-"), TEXT("+"), TEXT("Word model"), TEXT("Voice model"), TEXT("Swear words"), TEXT("Lyrics"), TEXT("Karaoke") })) Sound = TEXT("Dial");
	else if (Is({ TEXT("Back"), TEXT("Cancel"), TEXT("Songs"), TEXT("Done"), TEXT("Choose a song"), TEXT("Reset"), TEXT("Automatic") })) Sound = TEXT("Back");
	else if (Is({ TEXT("Settings"), TEXT("Add Music"), TEXT("More"), TEXT("Models"), TEXT("Sound"), TEXT("Tap the beat"), TEXT("Try again"), TEXT("Skip ahead") }) || (Label == TEXT("PLAY") && Before == EMode::Menu)) Sound = TEXT("Open");
	else if (Label == TEXT("Song page")) Sound = bSongPage ? TEXT("On") : TEXT("Off");
	else if (Label == TEXT("Relearn")) Sound = bDeleting ? TEXT("Open") : TEXT("Ready");
	else if (Label == TEXT("Delete") && !bDeleting) Sound = TEXT("Delete");
	else if (Label.Len() == 1 || Is({ TEXT("Space"), TEXT("Erase"), TEXT("Clear") })) Sound = TEXT("Hover");
	else if (Changes[Level] != Was)
	{
		const crossfade::Modifiers New = Mods();
		auto Count = [](const crossfade::Modifiers& M) { return M.bArrows + M.bStrict + M.bSwings + M.bQuick + M.bDoubles + M.bWalls + M.bBombs + M.bEnergy + M.bTrails + M.bDrop + M.bBleeps; };
		Sound = Count(New) > Count(Old) ? TEXT("On") : TEXT("Off");
	}
	Audio->Cue(Sound, .5f);
}

/** Development only: press each control through the same path as the headset. */
void ACrossfadePawn::PressButtons(float Dt)
{
	struct FStep { EMode Wanted; EButton Button; const TCHAR* Label; float Wait = 1.2f; };
	const FStep Steps[] = {
		// Turn everything on that the models can do.
		{ EMode::Menu, RightTrigger, TEXT("Settings"), 3 }, { EMode::Menu, RightTrigger, TEXT("Hit sound") }, { EMode::Menu, LeftTrigger, TEXT("Hit sound") }, { EMode::Menu, RightTrigger, TEXT("Hit sound") }, { EMode::Menu, RightTrigger, TEXT("Look") }, { EMode::Menu, RightTrigger, TEXT("World 3") }, { EMode::Menu, RightTrigger, TEXT("World 0") }, { EMode::Menu, LeftTrigger, TEXT("Left saber") },
		{ EMode::Menu, RightTrigger, TEXT("Right saber") }, { EMode::Menu, RightTrigger, TEXT("Sound") },
		{ EMode::Menu, RightTrigger, TEXT("Models") }, { EMode::Menu, RightTrigger, TEXT("Lyrics") },
		{ EMode::Menu, LeftTrigger, TEXT("Swear words") }, { EMode::Menu, RightTrigger, TEXT("Swear words") }, { EMode::Menu, RightTrigger, TEXT("Karaoke") }, { EMode::Menu, RightTrigger, TEXT("Word model") },
		{ EMode::Menu, RightTrigger, TEXT("Sound") }, { EMode::Menu, RightTrigger, TEXT("Models") }, { EMode::Menu, RightTrigger, TEXT("Done") },
		{ EMode::Menu, RightTrigger, TEXT("DIFFICULTY") }, { EMode::Menu, LeftTrigger, TEXT("DIFFICULTY") }, { EMode::Menu, RightTrigger, TEXT("DIFFICULTY") },
		{ EMode::Menu, LeftTrigger, TEXT("SABERS") }, { EMode::Menu, RightTrigger, TEXT("SABERS") }, { EMode::Menu, LeftTrigger, TEXT("SABERS") },
		// Go back while the song loads, then change and restore a modifier.
		{ EMode::Menu, RightTrigger, TEXT("PLAY") }, { EMode::Loading, BackButton, nullptr, 0.1f }, { EMode::Menu, RightTrigger, TEXT("PLAY") },
		// Settings open here too. Changing what the models do loads the song again.
		{ EMode::Loading, RightTrigger, TEXT("Settings"), 3 }, { EMode::Loading, RightTrigger, TEXT("Lyrics") }, { EMode::Loading, RightTrigger, TEXT("Done") },
		{ EMode::Loading, RightTrigger, TEXT("Settings"), 3 }, { EMode::Loading, RightTrigger, TEXT("Lyrics") }, { EMode::Loading, BackButton, nullptr },
		{ EMode::Loading, RightTrigger, TEXT("Arrows") }, { EMode::Loading, LeftTrigger, TEXT("Block speed") }, { EMode::Loading, RightTrigger, TEXT("More") },
		{ EMode::Loading, RightTrigger, TEXT("Bombs") }, { EMode::Loading, LeftTrigger, TEXT("Energy") }, { EMode::Loading, RightTrigger, TEXT("More") },
		{ EMode::Loading, RightTrigger, TEXT("Bleeps") }, { EMode::Loading, LeftTrigger, TEXT("More") },
		{ EMode::Loading, RightTrigger, TEXT("Song speed") }, { EMode::Loading, RightTrigger, TEXT("Start from") }, { EMode::Loading, RightTrigger, TEXT("Reset") },
		// Tap on the beat, then between beats, then go back to what the game found.
		{ EMode::Loading, RightTrigger, TEXT("Tap the beat") }, { EMode::Tapping, RightTrigger, TEXT("ON"), 25 }, { EMode::Tapping, LeftTrigger, TEXT("Try again") },
		{ EMode::Tapping, LeftTrigger, TEXT("OFF"), 25 }, { EMode::Tapping, RightTrigger, TEXT("Skip ahead") }, { EMode::Tapping, RightTrigger, TEXT("Automatic") },
		{ EMode::Tapping, RightTrigger, TEXT("Done") }, { EMode::Loading, RightTrigger, TEXT("Tap the beat") }, { EMode::Tapping, BackButton, nullptr },
		{ EMode::Loading, RightTrigger, TEXT("Song speed") }, { EMode::Loading, RightTrigger, TEXT("Start from") }, { EMode::Loading, RightTrigger, TEXT("PLAY") },
		{ EMode::Playing, PauseButton, nullptr, 4 }, { EMode::Paused, BackButton, nullptr }, { EMode::Menu, RightTrigger, TEXT("PLAY") },
		{ EMode::Loading, RightTrigger, TEXT("PLAY") },
		// And from a pause, where A selects and Menu goes back.
		{ EMode::Playing, PauseButton, nullptr }, { EMode::Paused, RightTrigger, TEXT("Settings") }, { EMode::Paused, RightTrigger, TEXT("Look") }, { EMode::Paused, PauseButton, TEXT("Combo world") },
		{ EMode::Paused, RightTrigger, TEXT("Combo world") }, { EMode::Paused, RightTrigger, TEXT("Combo world") }, { EMode::Paused, MenuButton, nullptr }, { EMode::Paused, PauseButton, nullptr },
		// Open the desk over the running song, slide every knob, then put them back.
		{ EMode::Playing, BackButton, nullptr }, { EMode::Playing, RightTrigger, TEXT(">Timing") }, { EMode::Playing, LeftTrigger, TEXT("<Blocks") }, { EMode::Playing, RightTrigger, TEXT(">Offbeats") },
		{ EMode::Playing, RightTrigger, TEXT(">Count") }, { EMode::Playing, RightTrigger, TEXT(">Follow") }, { EMode::Playing, RightTrigger, TEXT(">Ticks") }, { EMode::Playing, BackButton, nullptr },
		{ EMode::Playing, BackButton, nullptr }, { EMode::Playing, RightTrigger, TEXT("!Reset") }, { EMode::Playing, BackButton, nullptr }, { EMode::Playing, PauseButton, nullptr },
		{ EMode::Paused, LeftTrigger, TEXT("Resume") }, { EMode::Playing, MenuButton, nullptr }, { EMode::Paused, BackButton, nullptr },
		// A second song, then a restart, after pausing partway through another.
		{ EMode::Menu, RightTrigger, TEXT("*") }, { EMode::Menu, RightTrigger, TEXT("PLAY") }, { EMode::Loading, RightTrigger, TEXT("PLAY"), 0.1f }, { EMode::Playing, PauseButton, nullptr, 6 },
		{ EMode::Paused, RightTrigger, TEXT("Restart") }, { EMode::Playing, PauseButton, nullptr, 6 }, { EMode::Paused, BackButton, nullptr },
		// Forget the song, then learn it again.
		{ EMode::Menu, RightTrigger, TEXT("Relearn") }, { EMode::Menu, LeftTrigger, TEXT("Cancel") }, { EMode::Menu, LeftTrigger, TEXT("Relearn") }, { EMode::Menu, BackButton, nullptr },
		{ EMode::Menu, RightTrigger, TEXT("Relearn") }, { EMode::Menu, RightTrigger, TEXT("Relearn") }, { EMode::Menu, RightTrigger, TEXT("PLAY") },
		{ EMode::Loading, RightTrigger, TEXT("PLAY") }, { EMode::Playing, PauseButton, nullptr, 8 }, { EMode::Paused, BackButton, nullptr },
		// Put the settings back.
		{ EMode::Menu, RightTrigger, TEXT("Settings") }, { EMode::Menu, RightTrigger, TEXT("Sound") }, { EMode::Menu, RightTrigger, TEXT("Models") }, { EMode::Menu, RightTrigger, TEXT("Karaoke") }, { EMode::Menu, RightTrigger, TEXT("Swear words") },
		{ EMode::Menu, RightTrigger, TEXT("Swear words") }, { EMode::Menu, RightTrigger, TEXT("Voice model") }, { EMode::Menu, RightTrigger, TEXT("Voice model") },
		{ EMode::Menu, RightTrigger, TEXT("Lyrics") }, { EMode::Menu, RightTrigger, TEXT("Word model") }, { EMode::Menu, RightTrigger, TEXT("Word model") },
		{ EMode::Menu, RightTrigger, TEXT("Done") }, { EMode::Menu, RightTrigger, TEXT("Song page") }, { EMode::Menu, LeftTrigger, TEXT("Song page") }, { EMode::Menu, RightTrigger, TEXT("Quit") } };
	if (TestStep >= int32(UE_ARRAY_COUNT(Steps))) return;
	const FStep& Step = Steps[TestStep];
	// Where the models can't run, nothing that needs them can be pressed.
	const bool bModels = FCrossfadeWords::HasWordModel(1) && FCrossfadeWords::HasVoiceModel();
	if (!bModels && Step.Label)
		for (const TCHAR* Needs : { TEXT("Lyrics"), TEXT("Swear words"), TEXT("Karaoke"), TEXT("Word model"), TEXT("Voice model"), TEXT("Bleeps") })
			if (!FCString::Strcmp(Step.Label, Needs)) { TestStep++; TestAge = 0; return; }
	if (TestAge == 0 && Mode != Step.Wanted) return;
	TestAge += Dt;
	const bool bTaps = Step.Label && Step.Wait == 25;
	const TCHAR Way = Step.Label ? Step.Label[0] : 0;
	const bool bSlide = Way == '<' || Way == '>', bDesk = bSlide || Way == '!';
	bool bFound = !Step.Label || bTaps || bDesk;
	if (bDesk)
	{
		// Hold the trigger on a knob and move across it, as a hand would.
		for (const FCrossfadeCanvas::FButton& Button : Console.Buttons)
			if (Button.Label == Step.Label + 1)
			{
				Pointing = Step.Button;
				ConsoleTips[Step.Button] = Button.Area.GetCenter() + FVector2D(bSlide ? (Way == '>' ? 1 : -1) * 130 * FMath::Clamp((TestAge - .5) / .8, 0., 1.) : 0, 0);
			}
	}
	else if (Step.Label)
		for (const FCrossfadeCanvas::FButton& Button : Menu.Buttons)
			if (Step.Label[0] == '*' ? Button.Label != FCrossfadeAudio::TitleOf(Selected) && Songs.ContainsByPredicate([&](const FString& File) { return FCrossfadeAudio::TitleOf(File) == Button.Label; })
				: Button.Label == Step.Label)
			{
				Pointer = Button.Area.GetCenter();
				Pointing = Step.Button;
				bFound = true;
				// A controller must be able to reach all of it.
				ensureAlwaysMsgf(MenuReach.IsInsideOrOn(Button.Area.Min) && MenuReach.IsInsideOrOn(Button.Area.Max), TEXT("%s is out of the pointer's reach"), *Button.Label);
				MenuPanel->SetTips(FVector2D(-1), Pointer);
			}
	// Some controls appear once the song is ready.
	if (!bFound && TestAge < Step.Wait) TestAge = FMath::Min(TestAge, 0.5f);
#if !UE_BUILD_SHIPPING && !PLATFORM_ANDROID
	// Pictures of each modifier while it is pointed at.
	if ((Mode == EMode::Loading || Mode == EMode::Tapping || bTuning || bSettings || Mode == EMode::Paused) && Step.Wait > 1 && TestAge > 0.9f && TestAge - Dt <= 0.9f && FParse::Param(FCommandLine::Get(), TEXT("CrossfadeButtonShots")))
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("button%d.png"), TestStep), true, false);
#endif
	APlayerController* Player = Cast<APlayerController>(GetController());
	UEnhancedPlayerInput* Input = Player ? Cast<UEnhancedPlayerInput>(Player->PlayerInput) : nullptr;
	// Exercise both axes after startup, when shader loading cannot skip the input window.
	if (Input && ScrollAction && Songs.Num() > 6 && (TestStep == 2 || TestStep == 3))
	{
		if (TestAge > .15f && TestAge < .3f)
			Input->InjectInputForAction(ScrollAction, FInputActionValue(TestStep == 2 ? FVector2D(1,0) : FVector2D(0,1)));
		if (TestAge > .6f && TestAge - Dt <= .6f)
		{
			UE_LOG(LogCrossfade, Display, TEXT("Library scroll test step %d, first song %d"), TestStep, FirstSong);
			ensureAlways(FirstSong == (TestStep == 2 ? 1 : 0));
		}
	}
	if (Input && bTaps && Mode == EMode::Tapping && !bTapped)
	{
		Pointer = FVector2D(20, 400);
		Pointing = Step.Button;
		const std::vector<double>& Beats = Track->Beat.Beats;
		const double At = Audio->SongTimeAt(FCrossfadeAudio::HostNow()) - DelayMs * 0.001;
		const auto Next = std::upper_bound(Beats.begin(), Beats.end(), At);
		if (Next != Beats.begin() && Next != Beats.end())
		{
			const double Part = (At - *(Next - 1)) / (*Next - *(Next - 1)) - (FCString::Strcmp(Step.Label, TEXT("OFF")) ? 0 : 0.5);
			if (Part >= 0 && Part < 0.2) Input->InjectInputForAction(Actions[Step.Button], FInputActionValue(true));
		}
	}
	if (bTaps && bTapped && TestAge < Step.Wait)
	{
		UE_LOG(LogCrossfade, Display, TEXT("Tapping test %s: %s, %.1f BPM"), Step.Label, *TapNews, Track->Beat.Bpm);
		TestAge = Step.Wait + 0.3f;
	}
	if (Input && bSlide && TestAge > .4f && TestAge < 1.4f) Input->InjectInputForAction(Actions[Step.Button], FInputActionValue(true));
	if (Input && !bTaps && !bSlide && TestAge > Step.Wait && TestAge < Step.Wait + 0.2f) Input->InjectInputForAction(Actions[Step.Button], FInputActionValue(true));
	if (Mode == EMode::Playing && TestAge > Step.Wait - 0.1f && TestAge - Dt <= Step.Wait - 0.1f)
	{
		double Next = 1e9;
		for (const crossfade::Note& N : Game->Visible) Next = FMath::Min(Next, N.Time - SongTime());
		UE_LOG(LogCrossfade, Display, TEXT("Blocks in '%s' at %.1f s: %d on the way, next in %.1f s, %d hit, %d missed"), *Track->Title, SongTime(), int32(Game->Visible.size()), Next, Game->Hits, Game->Misses);
	}
	if (TestAge < Step.Wait + 0.6f) return;
	UE_LOG(LogCrossfade, Display, TEXT("Button test step %d done: now mode %d, level %d, modifiers changed %d, models %d/%d swears %d lyrics %d karaoke %d song page %d"), TestStep, int32(Mode), Level, Changes[Level],
		Models.Words, Models.Voice, Models.Filter(), Models.HasLyrics(), Models.HasKaraoke(), bSongPage);
	TestStep++;
	TestAge = 0;
}

void ACrossfadePawn::Demo(double Time)
{
	if (Mode == EMode::Menu && Message.IsEmpty() && DemoAge > 4 && !bButtonTest && !bSearching && !bSettings && !bBrowsing && !FParse::Param(FCommandLine::Get(), TEXT("CrossfadeOrbit"))) PrepareLevel();
	if (Mode == EMode::Loading && Track && DemoAge > 7 && !bButtonTest && !bStartWhenReady)
	{
		FParse::Value(*DemoOptions, TEXT("CrossfadeStart="), PracticeStart);
		FParse::Value(*DemoOptions, TEXT("CrossfadeSlow="), PracticeSpeed);
		Start();
	}
	if (!Game) return;
	const bool bIdle = FParse::Param(FCommandLine::Get(), TEXT("CrossfadeIdle"));
	for (int32 H = 0; H < 2; H++)
	{
		Blades[H] = crossfade::PlayWell(Game->Notes, crossfade::Hand(H), Time);
		bTracked[H] = true;
		// -CrossfadeStray holds the saber beside each ribbon instead of on it.
		if (FParse::Param(FCommandLine::Get(), TEXT("CrossfadeStray")))
			for (const crossfade::Game::Trail& Each : Game->Trails) if (Each.Note.Side == H) { Blades[H].Base.X += H ? .45 : -.45; Blades[H].Tip.X += H ? .45 : -.45; }
	}
#if !UE_BUILD_SHIPPING && !PLATFORM_ANDROID
	// Pictures of the first censored word on its way, and just after.
	if (Mode == EMode::Playing && FParse::Param(FCommandLine::Get(), TEXT("CrossfadeBleepShots")))
		for (const crossfade::Note& N : Game->Notes)
			if (N.Bleep == 1 && N.Side == crossfade::Left)
				for (int32 I = 0; I < 3; I++)
				{
					const double At = N.Time + (I == 0 ? -.9 : I == 1 ? -.3 : bIdle ? .3 : .1);
					if (Time >= At && Time - GetWorld()->GetDeltaSeconds() < At) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("bleep%d%s.png"), I, bIdle ? TEXT("m") : TEXT("")), false, false);
				}
#endif
	// Without a headset, the camera dodges walls too.
	const bool bClumsy = FParse::Param(FCommandLine::Get(), TEXT("CrossfadeClumsy"));
	if (!GEngine->XRSystem.IsValid()) Camera->SetRelativeLocation(bClumsy ? FVector::ZeroVector : ToWorld(crossfade::DodgeWell(Game->Walls, Time)));
	if (bIdle) for (crossfade::Blade& Each : Blades) Each.Base = Each.Tip = { 3, 3, 0 };
	if (bClumsy)
		for (const crossfade::Bomb& B : Game->Bombs)
			if (FMath::Abs(B.Time - Time) < .1) Blades[1] = { crossfade::Right, { B.Position.X, B.Position.Y, 0 }, { B.Position.X, B.Position.Y, -1.02 } };
}

void ACrossfadePawn::Tick(float Dt)
{
	Super::Tick(Dt);
	DemoAge += Dt;
	Audio->Tick();
	if (Mode != EMode::Results) Audio->EndTune();
	if (!bCentered) Recenter();
	ReadInput(Dt);
	if (Pending.IsValid() && Pending.IsReady())
	{
		std::shared_ptr<FCrossfadeTrack> Loaded = Pending.Get();
		Pending.Reset();
		// The player may have gone back, or on to another song.
		if (Mode == EMode::Loading && PendingFile != Selected) Load();
		else if (Mode == EMode::Loading)
		{
			Message = Loaded->Error;
			if (!Message.IsEmpty()) Mode = EMode::Menu;
			else
			{
				Track = MoveTemp(Loaded);
				TrackModels = Models;
				if (Models.IsWorking()) Words = MakeUnique<FCrossfadeWords>(Track, Models);
				Audio->Cue(TEXT("Ready"), .35f);
				if (bStartWhenReady) Start();
			}
			if (Mode == EMode::Menu) Audio->Cue(TEXT("Error"), .5f);
		}
		MenuKey.Empty();
	}
	if (SlowPending.IsValid() && SlowPending.IsReady())
	{
		std::shared_ptr<FCrossfadeTrack> Made = SlowPending.Get();
		SlowPending.Reset();
		if (Track && Made->Id == Track->Id)
		{
			SlowTrack = MoveTemp(Made);
			SlowIndex = SlowJob;
		}
		if (Mode == EMode::Loading && bStartWhenReady) Start();
		MenuKey.Empty();
	}
	if (LevelPending.IsValid() && LevelPending.IsReady())
	{
		TUniquePtr<crossfade::Game> Made = LevelPending.Consume();
		// The player may have gone back, or changed something, in the meantime.
		if (Track && LevelFor == LevelKey()) Begin(MoveTemp(Made));
		else UE_LOG(LogCrossfade, Display, TEXT("Left a level that is no longer wanted"));
	}
	if (bSearching && SearchAt > 0 && FPlatformTime::Seconds() >= SearchAt)
	{
		SearchPage();
	}

	if (Mode == EMode::Menu) Audio->HushPreview(PreviewSwears);
	SongPage->bGentle = Mode == EMode::Playing;
	if (Mode == EMode::Menu && SongPage->HasNew() && !bSearching && !bDeleting) TakeDropped();
	if ((bStartAgain || (Mode == EMode::Loading && bStartWhenReady)) && Track && !SlowPending.IsValid() && Waiting().IsEmpty()) Start();
	Prepare();
	if (Words)
	{
		Words->SetPlayhead(Mode == EMode::Playing || Mode == EMode::Tapping ? FMath::Max(0., Audio->SongTimeAt(FCrossfadeAudio::HostNow()) / (Mode == EMode::Tapping ? 1 : Slowness())) : -1);
		if (Models.HasLyrics() && Words->GetWords(Lyrics, LyricVersion))
		{
			if (LyricRows.empty() && Mode == EMode::Playing) LyricsAt = FPlatformTime::Seconds();
			LyricRows = crossfade::LyricLines(Lyrics);
		}
	}

	double Time = Mode == EMode::Playing ? SongTime() : PausedAt;
	if (bDemo) Demo(Time);
	PoseSabers();
	PointAtMenu();
	PointAtConsole();
	if (bButtonTest) PressButtons(Dt);
	ScrollLibrary(Dt);
	LearnGenres();
	FindLyrics();

	if (Mode == EMode::Playing)
	{
		Lost = AreSabersTracked() ? 0 : Lost + Dt;
		SlideKnobs();
		if (bPauseButton || Lost > 0.75f) Pause();
		else if (bBackButton) { if (bTuning) CloseConsole(); else OpenConsole(); }
	}
	else
	{
		if (bBackButton || (bSettings && bPauseButton && !bTrigger)) Audio->Cue(TEXT("Back"), .5f);
		if (bSettings && (bBackButton || bPauseButton) && !bTrigger) CloseSettings();
		else if (bBackButton && bSearching)
		{
			if (Choice != INDEX_NONE && !bDownloading) Choice = INDEX_NONE;
			else ToggleSearch();
			MenuKey.Empty();
		}
		else if (bBackButton && Mode == EMode::Loading)
		{
			DropTrack();
			Mode = EMode::Menu;
			Select(Selected);
		}
		else if (bBackButton && Mode == EMode::Tapping)
		{
			Audio->Stop();
			Audio->SetClicks({});
			Mode = EMode::Loading;
		}
		else if (bBackButton && bBrowsing) OpenBrowser(false);
		else if (bBackButton && bDeleting) bDeleting = false;
		else if (bPauseButton && Mode == EMode::Paused && !bSettings) Resume();
		else if (bBackButton && (Mode == EMode::Paused || Mode == EMode::Results)) Home();
		else if (bTrigger)
		{
			bool bPressed = false;
			for (const FCrossfadeCanvas::FButton& Button : TArray<FCrossfadeCanvas::FButton>(Menu.Buttons))
				if (Button.Area.IsInside(Pointer)) { Press(Button); bPressed = true; break; }
			// Anywhere else on this screen, a trigger is a tap.
			if (!bPressed && Mode == EMode::Tapping) Tap();
		}
	}

	if (Mode == EMode::Playing)
	{
		// A button may just have started this song. Never show it the last one's position.
		Time = SongTime();
		if (Time >= FeedbackUntil) Feedback.Empty();
		const auto& Beats = Current().Beat.Beats;
		while (Beat + 1 < int32(Beats.size()) && Beats[Beat + 1] <= Time) Beat++;
		std::vector<crossfade::Blade> Swings;
		for (int32 H = 0; H < 2; H++) if (bTracked[H] && bSwept[H]) Swings.push_back(Blades[H]);
		// Without a headset or a demo there is no head to hit a wall with.
		const crossfade::Vec Head = FromWorld(Camera->GetComponentLocation());
		// Remember how close each saber came to its next block, to explain a miss in the log.
		for (int32 H = 0; H < 2; H++)
			for (const crossfade::Note& N : Game->Visible)
			{
				if (N.Side != H || N.Time < Time - .16) continue;
				if (N.Time > Time + .16) break;
				if (NearId[H] != N.Id) { NearId[H] = N.Id; NearBy[H] = 9; }
				NearBy[H] = FMath::Min(NearBy[H], float(crossfade::Distance(Blades[H], { N.Position.X, N.Position.Y, crossfade::HitZ })));
				break;
			}
		for (const crossfade::Event& Event : Game->Update(Time, Swings, &Head))
		{
			if (Event.Kind == crossfade::Event::Block && !Event.bHit)
			{
				FView& Each = Sight[Event.Note.Side];
				Each.Misses++;
				Each.Missed += Time - Each.Last < .45;
				const FVector Hand = LastHand[Event.Note.Side] - Camera->GetComponentLocation();
				UE_LOG(LogCrossfade, Display, TEXT("Missed at %.2f: %s, cut %d, at %.2f %.2f. The blade came within %.2f m, %s; hand at %.2f %.2f %.2f, moving %.1f m/s, blade touched it at %.1f m/s, %.0f degrees off, %.2f s from the beat"), Event.Note.Time, Event.Note.Side ? TEXT("right") : TEXT("left"),
					Event.Note.Cut, Event.Note.Position.X, Event.Note.Position.Y, Event.Note.Id == NearId[Event.Note.Side] ? NearBy[Event.Note.Side] : 9.f, Event.Note.bWrongWay ? TEXT("the wrong way") : Event.Note.Touched > 0 ? TEXT("too gently") : TEXT("no cut"), Hand.Y / 100, Hand.Z / 100, -Hand.X / 100, HandSpeed[Event.Note.Side], Event.Note.Touched, Event.Note.Turned, Event.Note.WrongAt);
			}
			if (Event.Kind == crossfade::Event::Trail) UE_LOG(LogCrossfade, Display, TEXT("Ribbon %s, %.2f m away on average"), Event.bHit ? TEXT("held") : TEXT("let go"), Event.Delta);
			React(Event, Time);
		}
		if (Game->bFinished) Finish();
	}
	for (int32 H = 0; H < 2; H++)
	{
		LastBlades[H] = Blades[H];
	}

	ShowCubes(Time);
	DrawEffects(Time, Dt);
	SendRumble(Dt);
	for (FBurst& Each : Bursts)
	{
		if (Each.Age > 0.33f) continue;
		Each.Age += Dt;
		for (FShard& Shard : Each.Shards)
		{
			const float Life = Shard.Spin ? .24f : .33f; // The halves clear the view for the next block
			Shard.Mesh->SetVisibility(Each.Age <= Life);
			Shard.Mesh->AddWorldOffset(Shard.Velocity * Dt - FVector(0, 0, Each.Age * Dt * 300));
			Shard.Mesh->SetWorldScale3D(FVector(FMath::Max(0.01f, Shard.Size * (1 - Each.Age / Life))));
			if (Shard.Spin) Shard.Mesh->AddLocalRotation(FRotator(Shard.Spin * Dt, 0, 0));
		}
	}
	const float Pulse = Mode == EMode::Playing ? FMath::Exp(-FMath::Max(0.0, Time - Current().Beat.Beats[Beat]) * 9) : 0;
	for (int32 H = 0; H < 2; H++) CubeSkins[H]->SetScalarParameterValue(TEXT("Pulse"), Pulse);
	for (int32 H = 0; H < 2; H++) ArrowSkins[H]->SetScalarParameterValue(TEXT("Clock"), FMath::Fmod(Time, 62.831853));
	for (int32 I = 0; I < 3; I++) Arena[I]->SetScalarParameterValue(TEXT("Clock"), Mode == EMode::Playing || Mode == EMode::Paused ? Time : GetWorld()->GetTimeSeconds());
	for (int32 I = 0; I < 3; I++) Arena[I]->SetScalarParameterValue(TEXT("Pulse"), FMath::Max(Pulse, 1.5f * Throb));

	// The world comes toward the player, faster during a streak if the player asked for that. It changes speed gently, for comfort.
	const float Wanted = Mode == EMode::Playing ? 3.4f + 1.3f * Swell + .6f * Heat + 3.1f * Rush + 1.5f * BuildUp : Mode == EMode::Paused ? 0 : .8f;
	Going = FMath::FInterpTo(Going, Wanted, Dt, Mode == EMode::Paused ? 4 : .8f);
	Travelled = FMath::Fmod(Travelled + Going * Dt, FCrossfadeMesh::Stretch);
	Arena[1]->SetScalarParameterValue(TEXT("Travel"), Travelled);
	for (int32 I = 0; I < UE_ARRAY_COUNT(Roadside); I++)
	{
		// The furthest stretch rises out of the ground as it comes near.
		const double Off = (I - 1) * FCrossfadeMesh::Stretch - Travelled, Rise = FMath::Max(.001, 1 - FMath::SmoothStep(46., 74., Off + FCrossfadeMesh::Stretch / 2));
		Roadside[I]->SetRelativeLocation(FVector(Off * 100, 0, -152 * (1 - Rise)));
		Roadside[I]->SetRelativeScale3D(FVector(1, 1, Rise));
	}

	const bool bPlaying = Mode == EMode::Playing;
	MenuCard->SetVisibility(!bPlaying);
	if (!bPlaying && Brand)
	{
		float Bands[16] = {};
		if (Mode == EMode::Menu && !bSearching && !bBrowsing) Audio->PreviewSpectrum(Bands);
		MenuPanel->SetSpectrum(Bands);
	}
	HudCard->SetVisibility(bPlaying);
	const bool bLearning = bPlaying && Words && Words->IsLearning() && LyricRows.empty();
	LyricCard->SetVisibility(bPlaying && (bLearning || LyricRows.size()));
	if (bLearning) DrawLearning();
	else if (bPlaying && LyricRows.size()) DrawLyrics(Time);
	ConsoleCard->SetVisibility(bPlaying && bTuning);
#if !UE_BUILD_SHIPPING
	// Look down at the desk in test pictures, as a player would.
	if (bButtonTest && bDemo) Camera->SetRelativeRotation(FRotator(bPlaying && bTuning ? -24 : 0, 0, 0));
#endif
	if (bPlaying && bTuning) DrawConsole(Time);
	LyricCard->SetTintColorAndOpacity(FLinearColor(1, 1, 1, bLearning ? 1.f : float(FMath::SmoothStep(0., 1.5, FPlatformTime::Seconds() - LyricsAt))));
	if (bPlaying) DrawHud(Time);
	else DrawMenu();

	Frames++;
	WorstFrame = FMath::Max(WorstFrame, double(Dt));
	if (Mode == EMode::Playing && Dt > .025f) UE_LOG(LogCrossfade, Display, TEXT("Slow frame: %.0f ms at %.2f s"), Dt * 1000, Time);
	if (const double Now = FPlatformTime::Seconds(); Now - StatsAt > 5)
	{
		if (StatsAt > 0) UE_LOG(LogCrossfade, Display, TEXT("Stats: mode %d, %.1f fps, worst frame %.1f ms, song %.3f, output latency %.1f ms, display lead %.1f ms, tracked %d %d%s"),
			int32(Mode), Frames / (Now - StatsAt), WorstFrame * 1000, Time, Audio->LatencyMs(),
			bPlaying ? (SongTime() + DelayMs * 0.001 - Audio->SongTimeAt(FCrossfadeAudio::HostNow())) * 1000 : 0, bTracked[0], bTracked[1],
			Game ? *FString::Printf(TEXT(", hits %d, misses %d, perfect %d, average cut %d, bombs %d, walls %d, trails %d of %d, energy %.2f, lights %d, cuts %+.0f ms, skips %d"), Game->Hits, Game->Misses, Game->Perfect, Game->AverageCut(),
				Game->BombsHit, Game->WallsHit, Game->TrailsHeld, Game->TrailsHeld + Game->TrailsLost, Game->Energy, MostLights, Game->AverageDelta() * 1000, Audio->Skips.load()) : TEXT(""));
		StatsAt = Now;
		Frames = 0;
		WorstFrame = 0;
	}
#if !UE_BUILD_SHIPPING && !PLATFORM_ANDROID
	// -CrossfadeFilm=seconds takes a picture every so often while a song plays.
	static float Every = 0;
	static double Began = 0;
	int32& Taken = Filmed;
	const bool bMenuFilm = Mode == EMode::Menu && FParse::Param(FCommandLine::Get(), TEXT("CrossfadeOrbit"));
	if (bDemo && FParse::Value(FCommandLine::Get(), TEXT("CrossfadeFilm="), Every) && Every > 0 && (bMenuFilm || Mode == EMode::Playing || Mode == EMode::Results))
	{
		if (Began == 0) Began = DemoAge;
		if (DemoAge - Began > 2 + Taken * Every)
		{
			FString Name = TEXT("film");
			FParse::Value(FCommandLine::Get(), TEXT("CrossfadeFilmName="), Name);
			UE_LOG(LogCrossfade, Display, TEXT("%s%02d at %.2f s"), *Name, Taken, Time);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("%s%02d.png"), *Name, Taken++), true, false);
		}
		int32 FilmCount = 25;
		FParse::Value(FCommandLine::Get(), TEXT("CrossfadeFilmFrames="), FilmCount);
		if (Taken >= FilmCount) FPlatformMisc::RequestExit(false);
	}
	if (bDemo && FParse::Param(FCommandLine::Get(), TEXT("CrossfadeShots")))
	{
		static int32 Shot = 0;
		// Offline screen tour using fixture artwork and the built-in practice clock.
		if (FParse::Param(FCommandLine::Get(), TEXT("CrossfadeScreens")))
		{
			if (!Shot && !bSearching)
			{
				ToggleSearch();
				SearchText = TEXT("Night Drive");
				Results = {
					{TEXT("1"),TEXT("Night Drive"),TEXT("Lunar Vibes"),TEXT("Sunset"),225},
					{TEXT("2"),TEXT("Coastal Run"),TEXT("Oceanic Beats"),TEXT("Wave0"),227},
					{TEXT("3"),TEXT("Midnight City"),TEXT("Neon Horizons"),TEXT("Wave1"),130},
					{TEXT("4"),TEXT("After Hours"),TEXT("Red Eclipse"),TEXT("Wave2"),440}
				};
				for (const auto& Match : Results) Covers.Add(Match.Thumb, Orbit[Match.Thumb]);
			}
			if (Shot == 1 && DemoAge > 3) Choice = 0;
			if (Shot == 2 && bSearching && DemoAge > 5)
			{
				bSearching = false;
				Choice = INDEX_NONE;
				Track = FCrossfadeAudio::Training();
				Selected = Track->Id;
				crossfade::Options Options;
				Options.Beat = Track->Beat;
				Options.Duration = Track->Duration;
				if (!Mods().bEnergy) Changes[Level] ^= 1 << 9;
				Game = MakeUnique<crossfade::Game>(Options);
				Mode = EMode::Playing;
				Audio->Play(Track,0);
			}
			if (Shot == 3 && Mode == EMode::Playing && DemoAge > 11)
			{
				Audio->Stop();
				bNewBest = true;
				Mode = EMode::Results;
			}
			const double Times[] = {2,4,10,12};
			if (Shot < 4 && DemoAge > Times[Shot])
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("orbit%d.png"),++Shot),true,false);
			if (DemoAge > 14) FPlatformMisc::RequestExit(false);
			return;
		}
		const double At[] = { FParse::Param(FCommandLine::Get(), TEXT("CrossfadeOrbit")) ? 3.5 : 6.5, 9, 11.3, 14.2 };
		if (Shot == 3 && Mode == EMode::Playing && FParse::Param(FCommandLine::Get(), TEXT("CrossfadePauseShot"))) Pause();
		if (FParse::Param(FCommandLine::Get(), TEXT("CrossfadeOrbit")))
		{
			if (Shot == 1) bSettings = true, bLookPage = FParse::Param(FCommandLine::Get(), TEXT("CrossfadeLooks"));
			if (Shot == 2 && bSettings)
			{
				bSettings = false;
				if (Songs.Num() > 1) Select(Songs[1]);
			}
			if (Shot == 3) bDeleting = !Selected.IsEmpty(), bRelearning = false;
			if (FParse::Param(FCommandLine::Get(), TEXT("CrossfadeRelearn"))) bDeleting = bRelearning = Shot == 3;
		}
		FString MenuQuery;
		if (Shot == 1 && !bSearching && FParse::Value(FCommandLine::Get(), TEXT("CrossfadeMenuQuery="), MenuQuery))
		{
			ToggleSearch();
			EditQuery(MenuQuery);
		}
		int32 Order = 0;
		if (Shot < 4 && FParse::Value(FCommandLine::Get(), TEXT("CrossfadeBrowse="), Order))
		{
			if (!bBrowsing && DemoAge > 2) { bSettings = bDeleting = false; OpenBrowser(true); }
			const int32 Want = (Order + Shot) % 5;
			if (bBrowsing && SortBy != Want) { SortBy = Want; RefreshLibrary(); }
		}
		if (Shot < 4 && DemoAge > At[Shot]) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("shot%d.png"), ++Shot), true, false);
		if (DemoAge > 16) FPlatformMisc::RequestExit(false);
	}
#endif
}

void ACrossfadePawn::ShowCubes(double Time)
{
	const FVector Eye = Camera->GetComponentLocation();
	int32 I = 0, J = 0;
	if (Mode == EMode::Playing)
		for (const crossfade::Note& N : Game->Visible)
		{
			if (I == Cubes.Num()) break;
			const FCube& Cube = Cubes[I++];
			const double Eta = N.Time - Time;
			const double Size = FMath::Min3(1.0, (crossfade::Lead - Eta) * 4, 1 + Eta * 6);
			const crossfade::Vec Off = crossfade::Entry(N, Eta);
			const FVector At = ::ToWorld(N.Position.X + Off.X, N.Position.Y + Off.Y, FMath::Min(N.Position.Z, -0.62));
			const FVector Scale(FMath::Max(0.001, crossfade::CubeSize * Size));
			// The halves of a censored word stay square to each other.
			// A diagonal cut tilts the whole block, so blocks turn only slightly on their way in.
			const FQuat Tilt(FVector::ForwardVector, crossfade::IsTilted(N.Cut) ? UE_PI / 4 : 0);
			const FQuat Turn = FRotator(0, 0, N.Bleep ? 0 : (N.Side ? -1 : 1) * FMath::RadiansToDegrees(0.05 * FMath::Max(0.0, Eta) + .9 * Off.Y)).Quaternion();
			Cube.Block->SetWorldLocationAndRotation(At, Turn * Tilt);
			Cube.Block->SetWorldScale3D(Scale);
			Cube.Block->SetMaterial(0, CubeSkins[N.Side]);
			Cube.Block->SetVisibility(true);
			Cube.Glow->SetWorldLocationAndRotation(At, (At - Eye).ToOrientationQuat());
			Cube.Glow->SetWorldScale3D(Scale * 1.12);
			Cube.Glow->SetMaterial(0, GlowSkins[N.Side]);
			Cube.Glow->SetVisibility(true);
			const bool bAny = N.Cut == crossfade::AnyWay;
			UProceduralMeshComponent* Mark = bAny ? Cube.Dot : Cube.Arrow;
			Mark->SetWorldLocationAndRotation(At, Turn * FQuat(FVector::ForwardVector, FMath::Max(0, N.Cut) * UE_PI / 4));
			Mark->SetWorldScale3D(Scale);
			Mark->SetMaterial(0, (bAny ? DotSkins : ArrowSkins)[N.Side]);
			Mark->SetVisibility(true);
			(bAny ? Cube.Arrow : Cube.Dot)->SetVisibility(false);
			if (N.Bleep) Mark->SetVisibility(false);
			if (Eta > 0.54 || Eta < -0.09 || J == Targets.Num()) continue;
			TargetSkins[J]->SetVectorParameterValue(TEXT("Tint"), FMath::Lerp(Neon[N.Side], White, .5f) * FMath::Min(1.0, (0.54 - Eta) * 6));
			Targets[J]->SetWorldLocationAndRotation(::ToWorld(N.Position.X, N.Position.Y, crossfade::HitZ), Tilt);
			Targets[J++]->SetVisibility(true);
		}
	for (; I < Cubes.Num(); I++)
		for (UProceduralMeshComponent* Part : { Cubes[I].Block, Cubes[I].Glow, Cubes[I].Arrow, Cubes[I].Dot }) Part->SetVisibility(false);
	for (; J < Targets.Num(); J++) Targets[J]->SetVisibility(false);
}

void ACrossfadePawn::Burst(const crossfade::Note& Note, double Angle)
{
	FBurst& Each = Bursts[NextBurst++ % UE_ARRAY_COUNT(Bursts)];
	Each.Age = 0;
	const FVector At = ::ToWorld(Note.Position.X, Note.Position.Y, FMath::Min(-0.64, Note.Position.Z));
	const FQuat Slice(FVector::ForwardVector, Angle);
	for (int32 I = 0; I < Each.Shards.Num(); I++)
	{
		FShard& Shard = Each.Shards[I];
		const double Sign = I % 2 ? -1 : 1;
		if (I < 2)
		{
			Shard.Mesh->SetMaterial(0, CubeSkins[Note.Side]);
			Shard.Mesh->SetWorldLocationAndRotation(At + Slice.RotateVector(FVector(0, 0, 25.5 * crossfade::CubeSize * Sign)), Slice);
			Shard.Velocity = Slice.RotateVector(FVector(90, 0, 230 * Sign));
			Shard.Spin = Sign * 340;
		}
		else
		{
			Shard.Mesh->SetMaterial(0, FlatSkins[I % 3 ? int32(Note.Side) : 2]);
			const FVector Way = FVector(FMath::FRandRange(-0.15, 0.85), FMath::FRandRange(-1.0, 1.0), FMath::FRandRange(-1.0, 1.0)).GetSafeNormal();
			Shard.Mesh->SetWorldLocationAndRotation(At + Way * 10, Way.ToOrientationQuat());
			Shard.Velocity = Way * FMath::FRandRange(100.0, 400.0);
		}
	}
}

void ACrossfadePawn::DrawHud(double Time)
{
	const FString Left = Clock(Current().Music.To - FMath::Max(0.0, FMath::FloorToDouble(Time)));
	FString Note = AreSabersTracked() ? Feedback : TEXT("Bring your controllers into view");
	if (Note.IsEmpty() && BuildUp > 0 && Game->Visible.size() && AreSabersTracked()) Note = TEXT("GET READY");
	const int32 Power = Mods().bEnergy ? FMath::CeilToInt(Game->Energy * 160) : -1;
	const auto& Song = Current();
	const double Heard = Time + DelayMs * .001;
	const int32 Frame = FMath::FloorToInt(Heard * 30.);
	const FString Key = FString::Printf(TEXT("%d|%d|%s|%s|%d"), Game->Score, Game->Combo, *Left, *Note, Power);
	if (Frame == SpectrumFrame && Key == HudKey) return;
	HudKey = Key;
	if (SpectrumFrame != Frame)
	{
		const int32 Steps = Frame - SpectrumFrame;
		const float Release = Steps > 0 ? FMath::Exp(-Steps * .28f) : 0.f;
		crossfade::OrbitSpectrum(Song.Samples.data(), Song.Ready.load(), Song.SampleRate, Heard, Spectrum, Release);
		SpectrumFrame = Frame;
	}
	const auto& Beats = Song.Beat.Beats;
	const double Age = FMath::Max(0., Time - Beats[Beat]);
	const double Period = Beat + 1 < int32(Beats.size()) ? Beats[Beat+1] - Beats[Beat] : 60. / FMath::Max(1., double(Song.Beat.Bpm));
	const double Phase = Beat + FMath::Clamp(Age / FMath::Max(.01, Period), 0., 1.);
	const float Pulse = Time >= Beats[Beat] ? float(FMath::Exp(-Age * 9)) : 0.f;
	const float Flash = Note.StartsWith(TEXT("PERFECT")) ? float(FMath::Clamp((FeedbackUntil - Time - .22) * 5., 0., 1.)) : 0.f;

	FCrossfadeCanvas C;
	const FLinearColor Ink(FColor(9,5,29)), Pink(FColor(255,61,216)), Gold(FColor(255,201,56));
	auto Label = [&](const FString& Value, int X, int Y, float Height, FLinearColor Color, int Width)
	{
		C.Text(Value, X+1, Y+3, Height, Ink.CopyWithNewOpacity(.9f), Width);
		C.Items.Last().Skew = .2f;
		C.Text(Value, X, Y, Height, Color, Width);
		C.Items.Last().Skew = .2f;
	};
	Label(TEXT("SCORE"), 164, 68, 26, White, 208);
	Label(Grouped(Game->Score), 164, 108, 52, White, 246);
	Label(TEXT("TIME LEFT"), 796, 68, 26, White, 208);
	Label(Left, 796, 108, 52, White, 218);

	// A fixed label over the rotating grooves keeps the numbers steady in VR.
	C.Box(397, 5, 166, 166, Ink, 83);
	if (auto* Disc = Orbit.FindRef(TEXT("Vinyl")).Get())
	{
		C.Image(Disc, 480, 88, 164, 164);
		C.Items.Last().Angle = float(FMath::Fmod(Phase, 16.) * UE_TWO_PI / 16.);
	}
	C.Box(426, 34, 108, 108, Ink.CopyWithNewOpacity(.87f), 54);
	Label(TEXT("COMBO"), 480, 68, 21, White, 92);
	Label(FString::FromInt(Game->Combo), 480, 105, 52, White, 96);
	const int Mult = Game->Multiplier();
	const float Radius = 25 + 3 * Flash;
	C.Box(540-Radius, 141-Radius, 2*Radius, 2*Radius, Gold, Radius);
	C.Box(542-Radius, 143-Radius, 2*Radius-4, 2*Radius-4, FLinearColor(FColor(60,27,6)), Radius-2);
	Label(FString::Printf(TEXT("x%d"), Mult), 540, 140, 25+2*Flash, Gold, 41);

	// Mirrored spectrum with the bass against the vinyl and treble at the tips.
	for (int Side : {-1, 1})
	{
		const FLinearColor Edge = Side < 0 ? Ice : Pink;
		for (int I = 0; I < 16; ++I)
		{
			const float X = 480 + Side * (87 + I * 6);
			const float Half = 1 + Spectrum[I] * (58 + 8 * Flash) * (1 - .031f * I);
			auto Color = FMath::Lerp(Pink, Ice, I / 15.f);
			Color = FMath::Lerp(Color, White, .32f * Flash);
			C.Strokes.Add({{{X,86-Half},{X,86+Half}},Ink.CopyWithNewOpacity(.46f),5});
			C.Strokes.Add({{{X,86-Half},{X,86+Half}},Color,3.f});
		}
		// Reflected elliptical sweeps under the score and timer.
		TArray<FVector2f> Trail;
		for (int I = 0; I <= 48; ++I)
		{
			const float A = -.58f + 2.60f * I / 48;
			Trail.Add({480 + Side * (242 + 222 * FMath::Cos(A)), 107 + 44 * FMath::Sin(A)});
		}
		C.Strokes.Add({Trail, Edge.CopyWithNewOpacity(.09f + Pulse*.12f), 12});
		C.Strokes.Add({Trail, Edge.CopyWithNewOpacity(.42f), 5});
		C.Strokes.Add({MoveTemp(Trail), Edge, 2});
	}
	// Keep the open end of the combo meter clear of the gold multiplier.
	for (int I = 0; I < 24; ++I)
	{
		const bool Lit = I < Game->Combo;
		const auto Color = Lit ? Ice : FLinearColor(FColor(65,54,106));
		TArray<FVector2f> Segment;
		for (int J = 0; J <= 5; ++J)
		{
			const float A = 2.52f + (I + J * .16f) * .223f;
			Segment.Add({480 + 77 * FMath::Sin(A), 88 - 77 * FMath::Cos(A)});
		}
		if (Lit) C.Strokes.Add({Segment, Color.CopyWithNewOpacity(.23f + Pulse*.2f), 12});
		C.Strokes.Add({MoveTemp(Segment), Color, 6});
	}
	// The foreground arc crosses only the lower grooves of the disc.
	for (int Side : {-1, 1})
	{
		TArray<FVector2f> Ring;
		for (int I = 0; I <= 48; ++I)
		{
			const float A = I * UE_PI / 48;
			const float X = Side * 186 * FMath::Sin(A);
			const float Y = 116 + Side * 40 * FMath::Cos(A) - X * .15f;
			if (Y < 116 && FMath::Abs(X) < 82) continue;
			if (Side > 0 && X < 92) continue;
			Ring.Add({480 + X, Y});
		}
		const auto Edge = Side < 0 ? Ice : Pink;
		C.Strokes.Add({Ring, Edge.CopyWithNewOpacity(.16f + .12f*Pulse), 10});
		C.Strokes.Add({Ring, Edge, 3});
		C.Strokes.Add({MoveTemp(Ring), White.CopyWithNewOpacity(.8f), 1});
	}
	if (Power >= 0)
	{
		const auto Charge = Power < 32 ? FLinearColor(FColor(255,62,90)) : Power < 72 ? Warm : Ice;
		C.Box(355,172,250,30,Ink.CopyWithNewOpacity(.72f),15);
		C.Image(Orbit[TEXT("Energy")],374,187,22,22,Charge);
		for (int I=0; I<10; ++I)
		{
			C.Box(392+I*20,179,17,16,FLinearColor(FColor(63,56,104)),4);
			const double Portion = FMath::Clamp((Power-I*16)/16.,0.,1.);
			if (Portion>0) C.Box(392+I*20,179,17*Portion,16,Charge,4);
		}
	}
	if (!Note.IsEmpty())
	{
		const bool Warning = Note == TEXT("MISS") || Note == TEXT("BOMB") || Note == TEXT("LEAN") || Note == TEXT("DUCK") || Note == TEXT("LET GO") || Note.StartsWith(TEXT("WRONG WAY")) || !AreSabersTracked();
		const double Y = Power >= 0 ? 231 : 198;
		const double Width = FMath::Clamp(Note.Len()*20.,180.,570.);
		if (Warning) C.Box(480-Width/2,Y-23,Width,46,Ink,23);
		Label(Note,480,Y,34,Warning ? Warm : Ice,int(Width)-24);
	}
	HudPanel->Show(C);
}

/** A quiet sign, off to the side, that the game is getting to know this song. */
void ACrossfadePawn::DrawLearning()
{
	const bool bDone = Words->IsDone(), bFailed = !Words->Problem().IsEmpty();
	if (bDone && !LearnedAt) LearnedAt = FPlatformTime::Seconds();
	if (!bDone) LearnedAt = 0;
	// Say that it's finished for a moment, then get out of the way.
	const bool bShow = !bFailed && (!bDone || FPlatformTime::Seconds() - LearnedAt < 5);
	const int32 Percent = int32(Words->Progress() * 100), Glow = bDone ? 10 : int32(10 * (.5 + .5 * FMath::Cos(FPlatformTime::Seconds() * 3)));
	const FString Key = FString::Printf(TEXT("learn|%d|%d|%d|%d"), bShow, bDone, Percent, Glow);
	if (Key == LyricKey) return;
	LyricKey = Key;
	FCrossfadeCanvas C;
	if (bShow)
	{
		const FString Label = bDone ? FString(TEXT("LEARNED")) : FString::Printf(TEXT("LEARNING  %d%%"), Percent);
		C.Box(690, 8, 256, 56, FLinearColor(FColor(8, 7, 32, 215)), 28);
		C.Image(Orbit[TEXT("Words")], 724, 36, 36, 36, FLinearColor(Ice).CopyWithNewOpacity(.35f + .065f * Glow));
		C.Text(Label, 756, 36, 25, bDone ? Ice : White, 178, 0);
	}
	LyricPanel->Show(C);
}

/** The line being sung, with the word reached so far lit up. */
void ACrossfadePawn::DrawLyrics(double Time)
{
	const double At = Time / Slowness();
	int32 Row = INDEX_NONE;
	for (size_t I = 0; I < LyricRows.size(); I++)
		if (Lyrics[LyricRows[I].first].Start - 0.7 <= At) Row = int32(I);
	// Between verses, leave nothing on screen.
	if (Row != INDEX_NONE && At > Lyrics[LyricRows[Row].second - 1].End + 1.2) Row = INDEX_NONE;
	int32 Sung = 0;
	if (Row != INDEX_NONE) for (size_t I = LyricRows[Row].first; I < LyricRows[Row].second; I++) Sung += Lyrics[I].Start <= At;
	const FString Key = FString::Printf(TEXT("%d|%d|%d"), Row, Sung, LyricVersion);
	if (Key == LyricKey) return;
	LyricKey = Key;
	FCrossfadeCanvas C;
	if (Row != INDEX_NONE)
	{
		auto Line = [&](const std::pair<size_t, size_t>& Each)
		{
			TArray<FString> Out;
			for (size_t I = Each.first; I < Each.second; I++) Out.Add(UTF8_TO_TCHAR(crossfade::Shown(Lyrics[I].Text, Models.Filter() > 0).c_str()));
			return Out;
		};
		const TArray<FString> Parts = Line(LyricRows[Row]);
		const float Height = 40;
		double Width = 0;
		TArray<double> Widths;
		const double Space = SCrossfadePanel::WidthOf(TEXT(" "), Height);
		for (const FString& Part : Parts) { Widths.Add(SCrossfadePanel::WidthOf(Part, Height)); Width += Widths.Last() + Space; }
		Width -= Space;
		C.Box(480 - Width / 2 - 26, 4, Width + 52, 62, FLinearColor(FColor(8, 7, 32, 225)), 31);
		double X = 480 - Width / 2;
		for (int32 I = 0; I < Parts.Num(); I++)
		{
			C.Text(Parts[I], X, 35, Height, I < Sung - 1 ? White : I == Sung - 1 ? Ice : FLinearColor(FColor(140, 138, 190)), 0, 0);
			X += Widths[I] + Space;
		}
		// What comes next, when it follows soon.
		if (Row + 1 < int32(LyricRows.size()) && Lyrics[LyricRows[Row + 1].first].Start - Lyrics[LyricRows[Row].second - 1].End < 3)
		{
			const FString Next = FString::Join(Line(LyricRows[Row + 1]), TEXT(" "));
			const double Long = FMath::Min(900., SCrossfadePanel::WidthOf(Next, 27));
			C.Box(480 - Long / 2 - 18, 72, Long + 36, 40, FLinearColor(FColor(8, 7, 32, 190)), 20);
			C.Text(Next, 480, 92, 27, FLinearColor(FColor(205, 200, 245)), 900);
		}
	}
	LyricPanel->Show(C);
}

void ACrossfadePawn::DrawPause()
{
	auto& C = Menu;
	const FLinearColor Glass(FColor(9, 7, 31, 247));
	C.Box(112, 174, 1056, 328, FLinearColor(FColor(87, 99, 178)), 164);
	C.Box(115, 177, 1050, 322, Glass, 161);

	// Keep the label and record still. The outer arc tracks the audible pause point.
	Record(278, 338, 266, Selected, false, false);
	const double From = Current().StartsAt(), Heard = FMath::Max(0., PausedAt - From), Whole = FMath::Max(1., Current().Music.To - From), Progress = FMath::Clamp(Heard / Whole, 0., 1.);
	auto Point = [](double Fraction)
	{
		const double A = UE_TWO_PI * Fraction;
		return FVector2f(278 + 150 * FMath::Sin(A), 338 - 150 * FMath::Cos(A));
	};
	for (int32 Layer = 0; Layer < 2; Layer++)
	{
		const double Portion = Layer ? Progress : 1.;
		if (Portion <= 0) continue;
		const int32 Steps = FMath::CeilToInt(120 * Portion);
		TArray<FVector2f> Arc;
		for (int32 I = 0; I <= Steps; I++) Arc.Add(Point(Portion * I / Steps));
		C.Strokes.Add({ MoveTemp(Arc), Layer ? Ice : FLinearColor(FColor(67, 59, 112)), Layer ? 7.f : 4.f });
	}
	const FVector2f Marker = Point(Progress);
	C.Box(Marker.X-9, Marker.Y-9, 18, 18, Ice, 9);

	for (int32 X : {474, 487}) C.Box(X, 210, 8, 25, Ice, 3);
	C.Text(TEXT("PAUSED"), 510, 222, 28, Ice, 0, 0);
	C.Text(Clock(Heard) + TEXT("  /  ") + Clock(Whole), 1065, 222, 27, White, 300, 2);
	C.Text(Track->Title.Len() > 40 ? Track->Title.Left(37) + TEXT("...") : Track->Title, 470, 278, 52, White, 630, 0);
	C.Text(FString::Printf(TEXT("%s   /   %s   /   %d BPM"), Levels[Level],
		Setup == 2 ? TEXT("Dual sabers") : Setup ? TEXT("Right hand") : TEXT("Left hand"),
		int32(FMath::RoundToInt(Current().Beat.Bpm))), 474, 330, 26, Muted, 610, 0);
	C.Box(474, 360, 607, 2, FLinearColor(FColor(73, 73, 128)));
	const FString Values[] = { Grouped(Game->Score), FString::Printf(TEXT("%d%%"), Game->Accuracy()), FString::FromInt(Game->Combo) };
	const TCHAR* Labels[] = { TEXT("SCORE"), TEXT("ACCURACY"), TEXT("COMBO") };
	for (int32 I = 0; I < 3; I++)
	{
		C.Text(Labels[I], 474 + I*214, 390, 21, Muted, 181, 0);
		C.Text(Values[I], 474 + I*214, 435, 43, I ? White : Ice, 184, 0);
	}

	DrawPlaybackActions(false);
}

void ACrossfadePawn::DrawPlaybackActions(bool bResults)
{
	auto& C = Menu;
	const FLinearColor Glass(FColor(9, 7, 31, 247));
	const int XPlay = bResults ? 392 : 236;
	const int YPlay = bResults ? 624 : 610;
	const double D = C.Hover(XPlay-132,YPlay-93,264,186) ? 260 : 240;
	const FString LabelPlay = bResults ? TEXT("Play again") : TEXT("Resume");
	C.Image(Orbit[TEXT("Play")], XPlay, YPlay, D*1.32, D);
	C.Text(LabelPlay, XPlay-32, YPlay, 32, White, 141);
	C.Target(LabelPlay, XPlay, YPlay, 264, 186, [this,bResults] { if (bResults) Start(); else Resume(); });
	auto Action = [&](int32 X, const TCHAR* Label, const TCHAR* Icon, TFunction<void()> Run)
	{
		const double Size = C.Hover(X-84, 520, 168, 192) ? 157 : 143;
		C.Image(Orbit[TEXT("Dial")], X, 590, Size, Size);
		C.Image(Orbit[Icon], X, 590, Size*.55, Size*.55);
		C.Box(X-76, 654, 152, 48, Glass, 24);
		C.Text(Label, X, 677, 27, White);
		C.Target(Label, X, 616, 168, 192, MoveTemp(Run));
	};
	if (!bResults) Action(468, TEXT("Restart"), TEXT("Restart"), [this] { Start(); });
	if (!bResults) Action(667, TEXT("Settings"), TEXT("Gear"), [this] { OpenSettings(); });
	Action(bResults ? 655 : 866, TEXT("Songs"), TEXT("Songs"), [this] { Home(); });
	Action(bResults ? 875 : 1065, TEXT("Quit"), TEXT("Power"), [this] { Quit(); });
	C.Box(328, 735, 624, 50, Glass, 25);
	C.Text(bResults ? TEXT("B / Y    Return to songs") : TEXT("A / X    Resume          B / Y    Return to songs"), 640, 760, 24, Muted);
}

void ACrossfadePawn::DrawResults()
{
	auto& C = Menu;
	const FLinearColor Gold(FColor(255,213,86)), Violet(FColor(179,118,255)), Glass(FColor(9,7,31,249));
	const bool Failed = Game->bFailed;
	const auto Accent = Failed ? Warm : Ice;
	C.Box(53,155,1174,357,Failed ? Warm : Violet,178);
	C.Box(57,159,1166,349,Glass,174);
	Record(241,335,300,Selected,false,false);
	C.Image(Orbit[TEXT("Halo")],241,335,367,367,Accent);
	if (bNewBest)
	{
		// Gold five-point star on the record rim.
		FCrossfadeCanvas::FStroke Star{{},Gold,6};
		for (int I=0; I<=5; ++I)
		{
			const double A = I * UE_TWO_PI * .4;
			Star.Points.Add(FVector2f(350+21*FMath::Sin(A),226-21*FMath::Cos(A)));
		}
		C.Strokes.Add(MoveTemp(Star));
	}
	if (!Failed && !IsPractice()) C.Strokes.Add({{{445,200},{454,209},{470,191}}, Ice, 6});
	C.Text(Failed ? TEXT("OUT OF ENERGY") : IsPractice() ? TEXT("PRACTICE") : TEXT("TRACK COMPLETE"),
		Failed || IsPractice() ? 444 : 485,200,27,Accent,320,0);
	C.Text(IsPractice() ? FString(TEXT("Practice scores aren't kept")) : bNewBest ? FString(TEXT("NEW BEST")) :
		TEXT("Best score  ") + Grouped(Best),1110,200,26,bNewBest ? Gold : Muted,310,2);
	C.Marquee(Track->Title,445,247,46,White,690,0);
	C.Text(FString::Printf(TEXT("%s   /   %s   /   %d BPM   /   %s"), Levels[Level],
		Setup == 2 ? TEXT("Dual sabers") : Setup ? TEXT("Right hand") : TEXT("Left hand"),
		int32(FMath::RoundToInt(Current().Beat.Bpm)), *Clock(Current().Music.To - Current().StartsAt())),445,290,24,Muted,695,0);
	C.Box(445,312,688,2,Violet);
	const FString Values[] = { Grouped(Game->Score), FString::Printf(TEXT("%d%%"),Game->Accuracy()), FString::FromInt(Game->MaxCombo) };
	const TCHAR* Labels[] = { TEXT("SCORE"), TEXT("ACCURACY"), TEXT("BEST COMBO") };
	for (int I=0; I<3; ++I)
	{
		C.Text(Labels[I],445+I*241,334,21,Muted,192,0);
		C.Text(Values[I],445+I*241,371,43,I ? White : Accent,225,0);
	}
	const int Counts[] = {Game->Perfect,Game->Great,Game->Good,Game->Misses};
	const TCHAR* Grades[] = {TEXT("Perfect"),TEXT("Great"),TEXT("Good"),TEXT("Missed")};
	const FLinearColor Colors[] = {Ice,Gold,FLinearColor(FColor(250,92,187)),Violet};
	const int TotalCuts = FMath::Max(1,Counts[0]+Counts[1]+Counts[2]+Counts[3]);
	double At = 445;
	C.Box(445,405,688,11,FLinearColor(FColor(47,43,82)),5);
	for (int I=0; I<4; ++I)
	{
		const double Width = 688. * Counts[I] / TotalCuts;
		if (Width>0) C.Box(At,405,FMath::Max(1.,Width-1),11,Colors[I],5);
		At += Width;
		C.Text(FString::Printf(TEXT("%d %s"),Counts[I],Grades[I]),445+I*175,437,22,Colors[I],165,0);
	}
	TArray<FString> Extras{FString::Printf(TEXT("Avg cut %d"),Game->AverageCut())};
	const int Trails = Game->TrailsHeld+Game->TrailsLost;
	if (Trails) Extras.Add(FString::Printf(TEXT("%d/%d trails"),Game->TrailsHeld,Trails));
	if (Game->BleepsHit + Game->BleepsLost) Extras.Add(FString::Printf(TEXT("%d/%d bleeps"),Game->BleepsHit,Game->BleepsHit+Game->BleepsLost));
	if (Mods().bBombs) Extras.Add(FString::Printf(TEXT("%d bombs hit"),Game->BombsHit));
	if (Mods().bWalls) Extras.Add(FString::Printf(TEXT("%d walls hit"),Game->WallsHit));
	C.Text(FString::Join(Extras,TEXT("    /    ")),445,472,21,Muted,660,0);
	DrawPlaybackActions(true);
}

void ACrossfadePawn::DrawMenu()
{
	const bool bBrowse = Mode == EMode::Menu || Mode == EMode::Loading;
	Menu.Pointer = Pointer;
	int32 Over = -1;
	for (int32 I = 0; I < Menu.Buttons.Num(); I++) if (Menu.Buttons[I].Area.IsInside(Pointer)) Over = I;
	const bool bBusy = Mode == EMode::Loading;
	const auto Stage = LoadStage.load();
	if (Over != LastOver && Over >= 0) { Audio->Cue(TEXT("Hover"), .3f); Rumble(Pointing, .25f, .03f, 200); }
	LastOver = Over;
	const int32 Phase = bBusy && (!Track || SlowPending.IsValid() || !Waiting().IsEmpty()) ? int32(FMath::Fmod(FPlatformTime::Seconds(), 1.0) * 24) : 0;
	if (Mode == EMode::Tapping)
	{
		DrawTapping();
		return;
	}
	FString Key = FString::Printf(TEXT("%d|%d|%s|%d|%d|%d|%.0f|%.2f|%s|%d|%d|%d|%d|%d"), int32(Mode), Over, *Selected, FirstSong, Level, Setup, DelayMs,
		Audio->Volume.load(), *Message, Track ? 1 + Track->bWhole : 0, Songs.Num(), Phase, int32(Stage), int32(bSettings));
	Key += FString::Printf(TEXT("|%d|%d|%d|%d|%d|%d"), Changes[Level], bStartWhenReady, Page, PracticeSpeed, PracticeStart, SlowPending.IsValid());
	Key += FString::Printf(TEXT("|%d|%d|%d|%d|%d|%lld|%lld|%d|%d|%s|%s"), bSearching, int32(bDeleting) + 2 * bRelearning,
		SearchPageIndex, Choice, Results.Num(), Received, Total, bWaiting, bDownloading, *SearchText, *SearchError);
	Key += FString::Printf(TEXT("|%d|%d|%d|%d|%d|%d|%d|%d|%d|%s"), bModelPage + 2 * bLookPage, World, Dyed[0], Dyed[1], Models.Words, Models.Voice, Models.Swears, Models.bLyrics, Models.bKaraoke, bBusy && Track ? *Waiting() : TEXT(""));
	Key += Words && bBusy ? FString::Printf(TEXT("|%d|%d"), Words->IsLearning(), !Words->Problem().IsEmpty()) : FString();
	Key += FString::Printf(TEXT("|%d|%d|%d|%d|%s"), bBrowsing, SortBy, BrowsePage, GroupPage, *Shelved);
	if (SongPage) Key += FString::Printf(TEXT("|%d%d%s"), bSongPage, SongPage->HasNetwork(), *SongPage->Address());
	if (Key == MenuKey) return;
	MenuKey = Key;
	FCrossfadeCanvas& C = Menu;
	C.Items.Reset();
	C.Buttons.Reset();
	C.Strokes.Reset();
	const double W = MenuPixels.X;
	C.Logo = bBrowsing && !bBusy ? nullptr : Brand.Get();
	C.bCompactLogo = bSearching;
	if (Mode == EMode::Paused && !bSettings)
	{
		DrawPause();
		MenuPanel->Show(C);
		return;
	}
	if (!bBrowse && !bSettings)
	{
		DrawResults();
		MenuPanel->Show(C);
		return;
	}

	if (bSearching)
	{
		DrawSearch();
		MenuPanel->Show(C);
		return;
	}
	if (!bBusy || bSettings)
	{
		if (!Brand && !bBrowsing) C.Text(TEXT("CROSSFADE"), W / 2, 77, 92, Ice);
		if (bSettings && bLookPage) DrawLooks();
		else if (bSettings && bModelPage) DrawModels();
		else if (bSettings) DrawSettings();
		else if (bBrowsing) DrawBrowser();
		else DrawLibrary();
	}
	else DrawModifiers();
	MenuPanel->Show(C);
}
