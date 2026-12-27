#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "JiggaAudio.h"
#include "JiggaWords.h"
#include "JiggaLights.h"
#include "JiggaPanel.h"
#include "JiggaMusic.h"
#include "JiggaGame.generated.h"

class UCameraComponent;
class UInputAction;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMotionControllerComponent;
class UProceduralMeshComponent;
class UWidgetComponent;

UCLASS()
class AJiggaGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AJiggaGameMode();
};

/** The player, the arena around them and the whole game loop. */
UCLASS()
class AJiggaPawn : public APawn
{
	GENERATED_BODY()
public:
	AJiggaPawn();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float Dt) override;

private:
	enum class EMode { Menu, Loading, Playing, Paused, Results, Tapping };
	struct FCube { UProceduralMeshComponent* Block; UProceduralMeshComponent* Glow; UProceduralMeshComponent* Arrow; UProceduralMeshComponent* Dot; };
	struct FShard { UProceduralMeshComponent* Mesh; FVector Velocity; float Spin; float Size; };
	struct FBurst { TArray<FShard> Shards; float Age = 1; };

	UProceduralMeshComponent* AddMesh(const struct FJiggaMesh& Mesh, UMaterialInterface* Material, USceneComponent* Parent = nullptr);
	UMaterialInterface* Material(const TCHAR* Name);
	UMaterialInstanceDynamic* Tinted(const TCHAR* Name, const FLinearColor& Color);
	UWidgetComponent* AddPanel(TSharedPtr<SJiggaPanel>& Panel, FVector2D Pixels, double Width, double Height, double Distance);

	void Recenter();
	void ReadInput(float Dt);
	void PoseSabers();
	void PointAtMenu();
	void Demo(double Time);
	void PressButtons(float Dt);
	void Quit();
	void ShowCubes(double Time);
	void Burst(const jigga::Note& Note, double Angle);
	void React(const jigga::Event& Event, double Time);
	void DrawEffects(double Time, float Dt);
	void ResetEffects();
	void Rumble(int32 Hand, float Strength, float Seconds);
	void Press(const FJiggaCanvas::FButton& Button);
	/** The song as it is being played, which practice may have slowed. */
	const FJiggaTrack& Current() const { return PracticeSpeed && SlowTrack ? *SlowTrack : *Track; }
	double Slowness() const { return PracticeSpeed == 0 ? 1 : PracticeSpeed == 1 ? 1.25 : 1 / .6; }
	/** Metres a second. */
	double Pace() const { const int32 P = Mods().Pace; return (P == 0 ? 4 : P == 1 ? 5 : 6.5) / Slowness(); }
	bool IsPractice() const { return PracticeSpeed || PracticeStart; }
	void DrawMenu();
	void DrawHud(double Time);

	void RefreshLibrary(const FString& NewFile = FString());
	void DeleteSong();
	/** Clear everything learned about the selected song. Its scores stay. */
	void RelearnSong();
	void ToggleSearch();
	void EditQuery(FString Value);
	void SearchPage();
	void Download();
	void DrawSearch();
	void DrawLibrary();
	void ScrollLibrary(float Dt);
	void RememberPlayed();
	void DrawSettings();
	void DrawModifiers();
	void DrawModels();
	void DrawSettingsTab();
	/** A round control. Returns whether it is being pointed at. */
	bool Dial(double X, double Y, const TCHAR* Name, const TCHAR* Label, const TCHAR* Icon, double IconSize, bool bOn, const TCHAR* Value, bool bUsable, TFunction<void()> Run);
	void DrawTapping();
	/** Knobs to adjust the blocks of a song while it plays. */
	struct FKnob { const TCHAR* Name; const TCHAR* Label; const TCHAR* Low; const TCHAR* High; const TCHAR* Detail; int32 Steps; int32 At; FString Value; };
	TArray<FKnob> Knobs() const;
	void Turn(int32 Knob, int32 Step);
	void OpenConsole();
	void CloseConsole();
	void PointAtConsole();
	void SlideKnobs();
	void DrawConsole(double Time);
	void LoadTune();
	void SaveTune();
	/** Work out the blocks again on another thread, then swap them in. */
	void Rechart();
	struct FRetuned { jigga::Chart Chart; std::vector<double> Clear; double Slow = 1; int32 Play = 0; };
	TFuture<FRetuned> TunePending;
	bool bTuning = false, bTuneDirty = false, bTuneChanged = false;
	int32 Grabbed = -1, GrabHand = 0, GrabStep = 0, PlayCount = 0;
	double GrabX = 0, ConsoleAt = 0;
	FVector2D ConsoleTips[2] = { FVector2D(-1), FVector2D(-1) };
	FJiggaCanvas Console;
	TSharedPtr<SJiggaPanel> ConsolePanel;
	UPROPERTY() TObjectPtr<UWidgetComponent> ConsoleCard;
	jigga::Options LevelSetup() const;
	jigga::Tuning Tune;
	std::vector<jigga::Note> TuneNotes; // In the song's own time, however slowly it plays
	std::vector<double> TuneClear;
	std::vector<float> TuneSound;
	int32 TuneTicks = 0;
	void DrawLyrics(double Time);
	void DrawLearning();
	/** Preview the selected song, quiet where its known swear words are. */
	void PreviewSelected();
	std::vector<jigga::Span> PreviewSwears;
	/** Forget the loaded song, and stop working on it. */
	void DropTrack();
	void BeginTapping(double From);
	void Tap();
	/** What the loading song is waiting for, or empty once it can start. */
	FString Waiting() const;
	double StartsAt() const { return Track ? Track->Duration * PracticeStart / 4 : 0; }
	void Load();
	jigga::Modifiers Mods() const;
	void DrawPause();
	void DrawResults();
	void DrawPlaybackActions(bool bResults);
	void DrawBrand();
	void Record(double X, double Y, double Size, const FString& File, bool bActive, bool bHover);
	void OrbitButton(double X, double Y, double Size, const FString& Label, const FString& Symbol, TFunction<void()> Action);
	UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> Orbit;
	void ClearCovers();
	UTexture2D* Cover(const FString& Url, const FString& File);
	void Sleeve(const FJiggaResult& Match, double X, double Y, double Size, bool bHover);
	void Select(const FString& File);
	void PrepareLevel();
	void Start();
	void Pause();
	void Resume();
	void Finish();
	void Home();
	void LoadPrefs();
	void SavePrefs();
	FString BestKey() const;
	double SongTime();
	bool AreSabersTracked() const;

	UPROPERTY() TObjectPtr<USceneComponent> Origin;
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UMotionControllerComponent> Grips[2];
	UPROPERTY() TObjectPtr<UMotionControllerComponent> Aims[2];
	UPROPERTY() TObjectPtr<USceneComponent> Sabers[2];
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Beams[2];
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Lasers[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Arena[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CubeSkins[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GlowSkins[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FlatSkins[3];
	UPROPERTY() TObjectPtr<UWidgetComponent> MenuCard;
	UPROPERTY() TObjectPtr<UWidgetComponent> HudCard;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
	TArray<FCube> Cubes;
	TArray<UProceduralMeshComponent*> Targets;
	TArray<UMaterialInstanceDynamic*> TargetSkins;
	FBurst Bursts[4];
	FJiggaLights Lights;
	TArray<UProceduralMeshComponent*> Bombs;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BeamSkins[2];
	TArray<FVector> Trace[2]; // Where each blade was, tip then middle, newest first
	float EdgeFlash = 0, BuildUp = 0;
	FLinearColor EdgeColor;
	double DropAt = -100;
	int32 BuiltFor = -1, LastMultiplier = 1, MostLights = 0, LastOver = -1;
	bool bLowEnergy = false;
	int32 Page = 0, PracticeSpeed = 0, PracticeStart = 0, SlowIndex = 0, SlowJob = 0;
	std::shared_ptr<FJiggaTrack> SlowTrack;
	TFuture<std::shared_ptr<FJiggaTrack>> SlowPending;
	int32 NextBurst = 0;
	TSharedPtr<SJiggaPanel> MenuPanel, HudPanel;
	FJiggaCanvas Menu;
	FString MenuKey, HudKey;
	int32 SpectrumFrame = INDEX_NONE;
	float Spectrum[16] = {};
	UPROPERTY() TObjectPtr<UTexture2D> Nightfall;
	UPROPERTY() TObjectPtr<UTexture2D> Portrait;
	UPROPERTY() TObjectPtr<UTexture2D> NodSheet;
	bool bSettings = false, bModelPage = false;
	FJiggaModels Models;
	TUniquePtr<FJiggaWords> Words;
	std::vector<jigga::Word> Lyrics;
	std::vector<std::pair<size_t, size_t>> LyricRows;
	int32 LyricVersion = 0;
	FString LyricKey;
	double LearnedAt = 0;
	TSharedPtr<SJiggaPanel> LyricPanel;
	UPROPERTY() TObjectPtr<UWidgetComponent> LyricCard;
	std::vector<double> Taps;
	FString TapNews;
	double TapFrom = 0;
	bool bTapped = false;
	std::atomic<FJiggaAudio::EStage> LoadStage{ FJiggaAudio::EStage::Decode };

	EMode Mode = EMode::Menu;
	TUniquePtr<FJiggaAudio> Audio;
	std::shared_ptr<FJiggaTrack> Track;
	TFuture<std::shared_ptr<FJiggaTrack>> Pending;
	TUniquePtr<jigga::Game> Game;
	TUniquePtr<FJiggaSource> Music;
	TArray<FString> Songs;
	FString Pinned, SearchText, More, SearchError;
	TArray<FJiggaResult> Results;
	double SearchAt = 0;
	int32 SearchPageIndex = 0, Choice = INDEX_NONE;
	int64 Received = 0, Total = 0;
	bool bSearching = false, bWaiting = false, bDownloading = false, bDeleting = false;
	bool bRelearning = false; // The question on screen is about relearning, not deleting
	UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> Covers;
	TArray<TSharedPtr<class IHttpRequest, ESPMode::ThreadSafe>> CoverRequests;
	TMap<FString, TArray<uint8>> CoverBytes;
	FString Selected, Message, Feedback;
	double FeedbackUntil = 0, PausedAt = 0;
	int32 FirstSong = 0, Beat = 0, Best = 0;
	UPROPERTY() TObjectPtr<UInputAction> ScrollAction;
	float ScrollAxis = 0, RepeatDelay = 0;
	int32 ScrollDirection = 0;
	bool bScrubbing = false;
	bool bNewBest = false, bCentered = false, bReduced = false;
	int32 Changes[3] = {}; // For each difficulty: modifiers switched from their usual state, one bit each, with steps of pace in bits 5 and 6
	FString PendingFile;
	double GlitchAt = -100;
	int32 LastBleep = 0;
	void Prepare();
	TFuture<void> Retired;
	TFuture<std::shared_ptr<FJiggaTrack>> PrepPending;
	std::shared_ptr<std::atomic<bool>> PrepStop;
	FString PrepFile;
	TSet<FString> PrepSkip;
	double PrepNext = 0;
	bool bStartAgain = false;
	bool bStartWhenReady = false;
	int32 Level = 0, Setup = 2; // Setup: 0 left hand, 1 right hand, 2 both
	float DelayMs = 0;
	int32 Pointing = 1;
	FVector2D Pointer = FVector2D(-1);
	jigga::Blade Blades[2], LastBlades[2];
	bool bTracked[2] = {};
	float Lost = 0, Buzz[2] = {};
	enum EButton { LeftTrigger, RightTrigger, PauseButton, BackButton, MenuButton, ButtonCount };
	UPROPERTY() TObjectPtr<UInputAction> Actions[ButtonCount];
	bool bHeld[ButtonCount] = {};
	bool bTrigger = false, bPauseButton = false, bBackButton = false;
	bool bDemo = false, bButtonTest = false;
	FString DemoOptions; // Like a command line, for the headset
	int32 TestStep = 0;
	float TestAge = 0;
	double DemoAge = 0, StatsAt = 0;
	int32 Frames = 0;
	double WorstFrame = 0;
};
