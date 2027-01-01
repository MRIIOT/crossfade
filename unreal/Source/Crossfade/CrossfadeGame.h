#pragma once

#include "CoreMinimal.h"
#include "Core/CrossfadeArm.h"
#include "Core/CrossfadeStage.h"
#include "Async/Future.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/Pawn.h"
#include "CrossfadeAudio.h"
#include "CrossfadeWords.h"
#include "CrossfadeLights.h"
#include "CrossfadePanel.h"
#include "CrossfadeMusic.h"
#include "CrossfadeDrop.h"
#include "CrossfadeGame.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogCrossfade, Log, All);

class UCameraComponent;
class UInputAction;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMotionControllerComponent;
class UProceduralMeshComponent;
class UWidgetComponent;

struct FCrossfadeSong
{
	FString Title, Artist, Genre;
	int64 Added = 0;
	bool bAsked = false; // Its genre has been looked up
};

/**
 * The engine deletes the whole settings file at startup unless its own version number is in
 * there. That file also holds the player's scores and choices, so never let it.
 */
UCLASS()
class UCrossfadeSettings : public UGameUserSettings
{
	GENERATED_BODY()
protected:
	virtual bool IsVersionValid() override { return true; }
};

UCLASS()
class ACrossfadeGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ACrossfadeGameMode();
};

/** The player, the arena around them and the whole game loop. */
UCLASS()
class ACrossfadePawn : public APawn
{
	GENERATED_BODY()
public:
	ACrossfadePawn();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float Dt) override;

private:
	enum class EMode { Menu, Loading, Playing, Paused, Results, Tapping };
	struct FCube { UProceduralMeshComponent* Block; UProceduralMeshComponent* Glow; UProceduralMeshComponent* Arrow; UProceduralMeshComponent* Dot; };
	struct FShard { UProceduralMeshComponent* Mesh; FVector Velocity; float Spin; float Size; };
	struct FBurst { TArray<FShard> Shards; float Age = 1; };

	UProceduralMeshComponent* AddMesh(const struct FCrossfadeMesh& Mesh, UMaterialInterface* Material, USceneComponent* Parent = nullptr);
	UMaterialInterface* Material(const TCHAR* Name);
	UMaterialInstanceDynamic* Tinted(const TCHAR* Name, const FLinearColor& Color);
	UWidgetComponent* AddPanel(TSharedPtr<SCrossfadePanel>& Panel, FVector2D Pixels, double Width, double Height, double Distance);

	void Recenter();
	void ReadInput(float Dt);
	void PoseSabers();
	void PointAtMenu();
	void Demo(double Time);
	void PressButtons(float Dt);
	void Quit();
	void ShowCubes(double Time);
	void Burst(const crossfade::Note& Note, double Angle);
	void React(const crossfade::Event& Event, double Time);
	void DrawEffects(double Time, float Dt);
	void ResetEffects();
	/** Vibrate a controller, unless something stronger already does. */
	void Rumble(int32 Hand, float Strength, float Seconds, float Hz = 160);
	void SendRumble(float Dt);
	/** Celebrate a streak: light sweeps out and both controllers kick. */
	void Surge(float Strength);
	void Press(const FCrossfadeCanvas::FButton& Button);
	/** The song as it is being played, which practice may have slowed. */
	const FCrossfadeTrack& Current() const { return PracticeSpeed && SlowTrack ? *SlowTrack : *Track; }
	double Slowness() const { return PracticeSpeed == 0 ? 1 : PracticeSpeed == 1 ? 1.25 : 1 / .6; }
	/** Metres a second. */
	bool IsPractice() const { return PracticeSpeed || PracticeStart; }
	void DrawMenu();
	void DrawHud(double Time);

	void RefreshLibrary(const FString& NewFile = FString());
	/** Show songs that were dropped on the web page, without moving what the player is looking at. */
	void TakeDropped();
	void DrawAddress(double Y);
	bool bSongPage = true;
	void DeleteSong();
	/** Clear everything learned about the selected song. Its scores stay. */
	void RelearnSong();
	void ToggleSearch();
	bool HasAddMusic() const;
	void EditQuery(FString Value);
	void SearchPage();
	void Download();
	void DrawSearch();
	void DrawLibrary();
	/** What is known about a song, for sorting and browsing. See CrossfadeBrowse.cpp. */
	const FCrossfadeSong& About(const FString& File);
	void Remember(const FString& File);
	void ForgetSong(const FString& File);
	void NameArtist(const FString& File, const FString& Channel);
	void LearnGenres();
	void FindLyrics();
	void SortSongs();
	void OpenBrowser(bool bOpen);
	TArray<FString> Browsed();
	void TurnPage(int32 Way);
	void DrawBrowser();
	void ScrollLibrary(float Dt);
	void RememberPlayed();
	void DrawSettings();
	void DrawModifiers();
	void DrawModels();
	void DrawSettingsTab();
	void OpenSettings();
	void CloseSettings();
	void DrawLooks();
	void Travel(int32 To);
	void TravelOn();
public:
	static constexpr int32 WorldCount = 5;
private:
	void PaintSabers();
	void DyeSaber(int32 H);
	const TCHAR* DyeName(int32 H) const;
	static const TCHAR* WorldName(int32 Which);
	/** A round control. Returns whether it is being pointed at. */
	bool Dial(double X, double Y, const TCHAR* Name, const TCHAR* Label, const TCHAR* Icon, double IconSize, bool bOn, const TCHAR* Value, bool bUsable, TFunction<void()> Run, double Scale = 1);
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
	struct FRetuned { crossfade::Chart Chart; std::vector<double> Clear; double Slow = 1; int32 Play = 0; };
	TFuture<FRetuned> TunePending;
	bool bTuning = false, bTuneDirty = false, bTuneChanged = false;
	int32 Grabbed = -1, GrabHand = 0, GrabStep = 0, PlayCount = 0;
	double GrabX = 0, ConsoleAt = 0;
	FVector2D ConsoleTips[2] = { FVector2D(-1), FVector2D(-1) };
	FCrossfadeCanvas Console;
	TSharedPtr<SCrossfadePanel> ConsolePanel;
	UPROPERTY() TObjectPtr<UWidgetComponent> ConsoleCard;
	crossfade::Options LevelSetup() const;
	crossfade::Tuning Tune;
	std::vector<crossfade::Note> TuneNotes; // In the song's own time, however slowly it plays
	std::vector<double> TuneClear;
	std::vector<float> TuneSound;
	int32 TuneTicks = 0;
	void DrawLyrics(double Time);
	void DrawLearning();
	/** Preview the selected song, quiet where its known swear words are. */
	void PreviewSelected();
	std::vector<crossfade::Span> PreviewSwears;
	/** Forget the loaded song, and stop working on it. */
	void DropTrack();
	void BeginTapping(double From);
	void Tap();
	/** What the loading song is waiting for, or empty once it can start. */
	FString Waiting() const;
	double StartsAt() const { return Track ? FMath::Max(Track->StartsAt(), FMath::Min(Track->Duration * PracticeStart / 4, Track->Music.To - 20)) : 0; }
	void Load();
	crossfade::Modifiers Mods() const;
	void DrawPause();
	void DrawResults();
	void DrawPlaybackActions(bool bResults);
	void Record(double X, double Y, double Size, const FString& File, bool bActive, bool bHover);
	void OrbitButton(double X, double Y, double Size, const FString& Label, const FString& Symbol, TFunction<void()> Action);
	UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> Orbit;
	void ClearCovers();
	UTexture2D* Cover(const FString& Url, const FString& File);
	void Sleeve(const FCrossfadeResult& Match, double X, double Y, double Size, bool bHover);
	void Select(const FString& File);
	void PrepareLevel();
	void Start();
	void Begin(TUniquePtr<crossfade::Game> Made);
	FString LevelKey() const;
	void Pause();
	void Resume();
	void Finish();
	void Home();
	void LoadPrefs();
	void SavePrefs();
	FString BestKey() const;
	double SongTime();
	bool AreSabersTracked() const;
	void FindHand(int32 H, FVector& Hand, FQuat& Turn);

	UPROPERTY() TObjectPtr<USceneComponent> Origin;
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UMotionControllerComponent> Grips[2];
	UPROPERTY() TObjectPtr<UMotionControllerComponent> Aims[2];
	UPROPERTY() TObjectPtr<USceneComponent> Sabers[2];
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Beams[2];
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Lasers[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Arena[3]; // The sky, the ground and what stands on it
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CubeSkins[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GlowSkins[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FlatSkins[3];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ArrowSkins[2];
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DotSkins[2];
	UPROPERTY() TObjectPtr<UWidgetComponent> MenuCard;
	UPROPERTY() TObjectPtr<UWidgetComponent> HudCard;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
	TArray<FCube> Cubes;
	TArray<UProceduralMeshComponent*> Targets;
	TArray<UMaterialInstanceDynamic*> TargetSkins;
	FBurst Bursts[4];
	FCrossfadeLights Lights;
	TArray<UProceduralMeshComponent*> Bombs;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BeamSkins[2];
	float Touched[2] = {}; // How brightly a ribbon lights each saber
	struct FPose { double Time; FVector Tip, Base; };
	TArray<FPose> Trace[2]; // Where each blade was, newest first
	float EdgeFlash = 0, BuildUp = 0;
	int32 LastHit = 0; // Which slice the last cut played
	int32 HitSound = 0; // What a cut sounds like: a slice, a filter on the song, or the original drum
	void PlayHit(const crossfade::Note& Note, bool bPerfect, bool bPair);
	void TryHit();
	float Chorus = 0, Throb = 0; // How far into a chorus the lights are, and how bright they are on its beat
	float Swell = .5f, Glory = 0; // How big the song is now, and what is left of its biggest moment
	double PeakAt = -100;
	float Bang = 0, Reward = 0; // The last big moment, and what a long streak has earned
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Roadside[4]; // Stretches of the way, one after another
	double Travelled = 0;
	float Going = 0, Blaze = 0; // Metres a second, and how far a long streak has gone
	double Fired = -100;
	float Heat = 0, Sweep = 0; // How far a streak has lit the world, and its latest wave
	int32 ComboWorld = 1; // What a combo does to the world: nothing, color, or color and motion
	int32 ComboStage = 0; // How many times this combo has changed it
	float Vivid = 0, Rush = 0; // How far its colors have turned, and how much faster it moves
	FLinearColor Tone = FLinearColor::White;
	/** Something large in the distance, which belongs to the world it is in. */
	struct FShow { FVector At; FLinearColor Color; double Born; float Size; int32 Turn; };
	TArray<FShow> Shows;
	void Celebrate(double Time, double Side, float Size);
	void DrawShows(double Time);
	struct { double Born = -100; int32 Stage = 1; bool bFollowed = true; } Wonder; // The great sight each stage of a combo brings
	float Awe = 0; // How far the world dims for it
	void DrawWonder(double Time);
	int32 Filmed = 0; // Pictures a demo has taken
	double LastCutTime = -100; // Of the last block cut, to notice both of a pair
	FVector LastCutAt;
	FLinearColor EdgeColor;
	double DropAt = -100, ShowAt = -100; // The last drop, and when its show began
	int32 Shells = 0;
	int32 BuiltFor = -1, LastMultiplier = 1, MostLights = 0, LastOver = -1;
	bool bLowEnergy = false;
	int32 Page = 0, PracticeSpeed = 0, PracticeStart = 0, SlowIndex = 0, SlowJob = 0;
	std::shared_ptr<FCrossfadeTrack> SlowTrack;
	TFuture<std::shared_ptr<FCrossfadeTrack>> SlowPending;
	TFuture<TUniquePtr<crossfade::Game>> LevelPending; // A level being laid out, and what it was for
	FString LevelFor;
	int32 NextBurst = 0;
	TSharedPtr<SCrossfadePanel> MenuPanel, HudPanel;
	FCrossfadeCanvas Menu;
	FString MenuKey, HudKey;
	int32 SpectrumFrame = INDEX_NONE;
	float Spectrum[16] = {};
	UPROPERTY() TObjectPtr<UTexture2D> Brand;
	bool bSettings = false, bModelPage = false, bLookPage = false;
	FCrossfadeModels Models, TrackModels; // What's chosen, and what the loaded song was prepared with
	TUniquePtr<FCrossfadeWords> Words;
	std::vector<crossfade::Word> Lyrics;
	std::vector<std::pair<size_t, size_t>> LyricRows;
	int32 LyricVersion = 0;
	FString LyricKey;
	double LearnedAt = 0;
	double LyricsAt = 0; // When they arrived, to fade them in
	TSharedPtr<SCrossfadePanel> LyricPanel;
	UPROPERTY() TObjectPtr<UWidgetComponent> LyricCard;
	std::vector<double> Taps;
	FString TapNews;
	double TapFrom = 0;
	bool bTapped = false;
	std::atomic<FCrossfadeAudio::EStage> LoadStage{ FCrossfadeAudio::EStage::Decode };

	EMode Mode = EMode::Menu;
	TUniquePtr<FCrossfadeAudio> Audio;
	std::shared_ptr<FCrossfadeTrack> Track;
	TFuture<std::shared_ptr<FCrossfadeTrack>> Pending;
	TUniquePtr<crossfade::Game> Game;
	TUniquePtr<FCrossfadeSource> Music;
	TUniquePtr<FCrossfadeDrop> SongPage;
	TArray<FString> Songs;
	TMap<FString, FCrossfadeSong> Shelves;
	TSharedPtr<class IHttpRequest, ESPMode::ThreadSafe> GenreRequest;
	double NextGenre = 0;
	TSharedPtr<class IHttpRequest, ESPMode::ThreadSafe> LyricRequest;
	double NextLyrics = 0;
	TSet<FString> LyricsAsked;
	TMap<FString, FString> LyricsSoFar;
	FString Shelved; // The artist or genre being browsed
	int32 SortBy = 0, BrowsePage = 0, GroupPage = 0; // SortBy: recent, added, title, artist, genre
	bool bBrowsing = false;
	FString SearchText, More, SearchError;
	TArray<FCrossfadeResult> Results;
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
	void PrepareWords();
	void DropPrepared();
	TUniquePtr<FCrossfadeWords> PrepWords; // Learning a song's lyrics before it is played
	TFuture<void> PrepRetired;
	bool bPrepWords = false;
	FString PrepChosen;
	double PrepChosenAt = 0;
	TFuture<void> Retired;
	TFuture<std::shared_ptr<FCrossfadeTrack>> PrepPending;
	std::shared_ptr<std::atomic<bool>> PrepStop;
	FString PrepFile;
	TSet<FString> PrepSkip;
	TSet<FString> PrepLearned; // Songs whose words are known, and whose lyrics are fitted, so that their files aren't read over and over
	double PrepNext = 0;
	bool bStartAgain = false;
	bool bStartWhenReady = false;
	int32 World = 0, Place = -1; // World: 0 is a new one for every song
	int32 Dyed[2] = { 0, 1 };
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Ground[3];
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Hilts[2];
	// How close each saber has come to its next block, for the log
	int32 NearId[2] = { -1, -1 };
	float NearBy[2] = {}, HandSpeed[2] = {};
	FVector LastHand[2] = {};
	int32 Level = 0, Setup = 2; // Setup: 0 left hand, 1 right hand, 2 both
	float DelayMs = 0;
	int32 Pointing = 1;
	FVector2D Pointer = FVector2D(-1);
	crossfade::Blade Blades[2], LastBlades[2];
	bool bTracked[2] = {}; // Seen now, or lost so briefly that its place can be guessed
	bool bSwept[2] = {};   // Whether it moved here from its last place, rather than jumping
	bool bKnown[2] = {}, bInView[2] = {};
	crossfade::Arm Arms[2];
	struct FView { float Out = 0, Longest = 0, Guessed = 0, Jump = 0; int32 Spells = 0, Missed = 0, Misses = 0; double Last = -100; };
	FView Sight[2]; // What the headset could see of each controller during a song
	float Away[2] = {};    // Seconds since the headset last had its position
	FVector HandFrom[2];      // From the eyes to the hand
	FQuat Turned[2];
	float Lost = 0;
	struct FBuzz { float Strength = 0, Seconds = 0, Left = 0, Hz = 160; };
	FBuzz Buzz[2];
	float Humming[2] = {}, HummingHz[2] = {}; // Steady vibration, set again each frame
	bool bBuzzing[2] = {};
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
