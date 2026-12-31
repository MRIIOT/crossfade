#include "CrossfadeGame.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "ImageUtils.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#if PLATFORM_ANDROID
#include <unistd.h>
#endif

extern FLinearColor BladeTint[2]; // The player's saber colors
DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeLibrary, Display, All);

extern FLinearColor BladeTint[2];
namespace
{
constexpr int32 LibrarySize = 6, ResultSize = 4;
constexpr double BarLeft = 386, BarWidth = 549, BarY = 475;
const FLinearColor Cyan(FColor(82, 244, 255)), Snow(FColor(246, 250, 255)), Lilac(FColor(190, 196, 241));
const FLinearColor Ink(FColor(16, 17, 46)), Violet(FColor(126, 95, 241));

FString ArtPath(const FString& File)
{
	return FPaths::ProjectSavedDir() / TEXT("Covers") / FMD5::HashAnsiString(*File);
}

FString ShortLabel(const FString& Value, int32 Limit)
{
	return Value.Len() <= Limit ? Value : Value.Left(Limit - 3) + TEXT("...");
}
}

void ACrossfadePawn::RefreshLibrary(const FString& NewFile)
{
	// Songs dropped on the web page. Take these first, so that every one of them is in the folder by the time it is read.
	const TArray<FString> Dropped = SongPage ? SongPage->TakeNew() : TArray<FString>();
	TArray<FString> Files = FCrossfadeAudio::FindSongs();
	// Keep the source's returned filenames in save order across restarts.
	TArray<FString> Order;
	GConfig->GetArray(TEXT("Crossfade"), TEXT("Downloads"), Order, GGameUserSettingsIni);
	Order.RemoveAll([&](const FString& File) { return !Files.Contains(File); });
	if (!NewFile.IsEmpty() && Files.Contains(NewFile))
	{
		Order.Remove(NewFile);
		Order.Insert(NewFile, 0);
	}
	for (const FString& File : Dropped)
	{
		if (!Files.Contains(File)) continue;
		Order.Remove(File);
		Order.Insert(File, 0);
		PrepSkip.Remove(File);
	}
	// Recover earlier downloads made before the menu kept its own index.
	for (const FString& File : Files)
	{
		const FString Base = FPaths::GetBaseFilename(File);
		if (Base.EndsWith(TEXT("]")) && Base.Contains(TEXT(" ["))) Order.AddUnique(File);
	}
	FString Last;
	GConfig->GetString(TEXT("Crossfade"), TEXT("LastPlayed"), Last, GGameUserSettingsIni);
	if (!Last.IsEmpty() && !Files.Contains(Last)) GConfig->RemoveKey(TEXT("Crossfade"), TEXT("LastPlayed"), GGameUserSettingsIni);
	GConfig->SetArray(TEXT("Crossfade"), TEXT("Downloads"), Order, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	Songs = MoveTemp(Order);
#if !PLATFORM_ANDROID
	// The desktop test harness uses local WAV fixtures.
	for (const FString& File : Files) Songs.AddUnique(File);
#endif
	SortSongs();
	ClearCovers();
	if (SongPage) SongPage->Publish(Songs);
}

void ACrossfadePawn::TakeDropped()
{
	const FString First = FirstSong > 0 && Songs.IsValidIndex(FirstSong) ? Songs[FirstSong] : FString();
	const int32 Had = Songs.Num();
	RefreshLibrary();
	if (Songs.Num() == Had) return;
	FirstSong = FMath::Clamp(First.IsEmpty() ? 0 : Songs.Find(First), 0, FMath::Max(0, Songs.Num() - LibrarySize));
	MenuKey.Empty();
	Audio->Cue(TEXT("Saved"), .4f);
	if (Selected.IsEmpty() && !bSettings) Select(Songs[0]);
}

// Whether the main screen offers the search. Without it, songs come from the song page.
static constexpr bool bShowAddMusic = false;

void ACrossfadePawn::DrawAddress(double Y)
{
	const FString Address = SongPage ? SongPage->Address() : FString();
	const bool bNetwork = SongPage && SongPage->HasNetwork();
	FString Lead = !bSongPage ? TEXT("Song page is off") : !bNetwork ? TEXT("Connect to Wi-Fi to add songs from your PC") : Songs.IsEmpty() ? TEXT("Drop songs from your PC at") : TEXT("Add songs from your PC:");
	if (bShowAddMusic && bSongPage && bNetwork && Songs.IsEmpty()) Lead = TEXT("or drop songs from your PC at");
	if (!Address.IsEmpty()) Lead += TEXT("  ");
	constexpr double Size = 28, Rail = 84, Gap = 26;
	const double First = SCrossfadePanel::WidthOf(Lead, Size), Second = Address.IsEmpty() ? 0 : SCrossfadePanel::WidthOf(Address, Size);
	const double Wide = First + Second + Gap + Rail, X = 640 - Wide / 2, At = X + Wide - Rail / 2;
	Menu.Box(X - 36, Y - 29, Wide + 54, 58, Ink, 29);
	Menu.Text(Lead, X, Y, Size, Address.IsEmpty() ? Lilac : Snow, 0, 0);
	if (!Address.IsEmpty()) Menu.Text(Address, X + First, Y, Size, Cyan, 0, 0);
	// The switch
	const bool bHover = Menu.Hover(At - 62, Y - 36, 124, 72);
	Menu.Box(At - Rail / 2, Y - 21, Rail, 42, bHover ? Snow : bSongPage ? Cyan : Lilac, 21);
	Menu.Box(At - Rail / 2 + 3, Y - 18, Rail - 6, 36, bSongPage ? Violet : Ink, 18);
	Menu.Box(At + (bSongPage ? 21 : -21) - 14, Y - 14, 28, 28, bSongPage ? Snow : Lilac, 14);
	Menu.Target(TEXT("Song page"), At, Y, 124, 72, [this]
	{
		bSongPage = !bSongPage;
		if (SongPage) SongPage->Open(bSongPage);
		SavePrefs();
		MenuKey.Empty();
	});
}

void ACrossfadePawn::DeleteSong()
{
	bDeleting = false;
	if (Pending.IsValid() || !Songs.Contains(Selected) ||
		Selected != FPaths::GetCleanFilename(Selected)) return;
	Audio->Preview();
	if (PrepStop && PrepFile == Selected) *PrepStop = true;
	const FString Path = FCrossfadeAudio::MusicFolder() / Selected;
#if PLATFORM_ANDROID
	const bool bRemoved = unlink(TCHAR_TO_UTF8(*Path)) == 0;
#else
	const bool bRemoved = IFileManager::Get().Delete(*Path, true);
#endif
	if (!bRemoved)
	{
		Message = TEXT("Could not delete the song. Try again.");
		return;
	}
	IFileManager::Get().Delete(*ArtPath(Selected));
	ForgetSong(Selected);
	if (PrepWords && PrepFile == Selected) { DropPrepared(); PrepRetired.Wait(); }
	FCrossfadeWords::Forget(Selected);
	PrepLearned.Reset();
	FCrossfadeAudio::Forget(Selected);
	Tune = {};
	SaveTune();
	IFileManager::Get().Delete(*(ArtPath(Selected) + TEXT(".url")));
	Home();
}

void ACrossfadePawn::RelearnSong()
{
	bDeleting = bRelearning = false;
	if (Pending.IsValid() || !Songs.Contains(Selected)) return;
	Audio->Preview();
	// The last play may still be finishing its work, and would save it again.
	if (Retired.IsValid()) Retired.Wait();
	if (PrepPending.IsValid() && PrepFile == Selected) *PrepStop = true;
	DropPrepared();
	if (PrepRetired.IsValid()) PrepRetired.Wait();
	FCrossfadeWords::Forget(Selected);
	PrepLearned.Reset();
	LyricsAsked.Remove(Selected);
	FCrossfadeAudio::Forget(Selected);
	PrepSkip.Remove(Selected);
	PrepNext = 0;
	UE_LOG(LogCrossfadeLibrary, Display, TEXT("Relearning '%s': words known %d, clean copy %d, beat known %d"), *FCrossfadeAudio::TitleOf(Selected),
		int32(FCrossfadeWords::KnownSwears(Selected, Models.Words).size()), !FCrossfadeWords::CleanCopy(Selected, Models).IsEmpty(), FCrossfadeAudio::IsKnown(Selected));
	PreviewSelected();
	Message = Models.Words ? TEXT("Cleared. Learning its words again.") : TEXT("Cleared. Finding the beat again.");
}

void ACrossfadePawn::ToggleSearch()
{
	Music->Cancel();
	ClearCovers();
	bDeleting = bDownloading = bWaiting = false;
	Choice = INDEX_NONE;
	SearchPageIndex = 0;
	SearchAt = 0;
	SearchText.Reset();
	SearchError.Reset();
	More.Reset();
	Results.Reset();
	bSearching = !bSearching;
	Menu.Buttons.Reset();
	if (bSearching) Audio->Preview();
	else if (!Selected.IsEmpty()) Select(Selected);
	MenuKey.Empty();
}

void ACrossfadePawn::EditQuery(FString Value)
{
	Music->Cancel();
	ClearCovers();
	SearchText = Value.Left(72);
	SearchPageIndex = 0;
	Results.Reset();
	More.Reset();
	SearchError.Reset();
	bWaiting = !SearchText.TrimStartAndEnd().IsEmpty();
	SearchAt = bWaiting ? FPlatformTime::Seconds() + 0.55 : 0;
}

void ACrossfadePawn::SearchPage()
{
	SearchAt = 0;
	bWaiting = true;
	SearchError.Reset();
	const int32 Offset = Results.Num();
	Music->Search(SearchText.TrimStartAndEnd(), More, [this, Offset](FCrossfadePage Matches, FString Error)
	{
		MenuKey.Empty();
		Menu.Buttons.Reset();
		bWaiting = false;
		SearchError = MoveTemp(Error);
		if (!SearchError.IsEmpty()) Audio->Cue(TEXT("Error"), .5f);
		if (!SearchError.IsEmpty()) return;
		More = MoveTemp(Matches.More);
		Results.Append(MoveTemp(Matches.Results));
		if (Results.Num() > Offset)
		{
			ClearCovers();
			SearchPageIndex = Offset / ResultSize;
		}
	});
}

void ACrossfadePawn::Download()
{
	if (!Results.IsValidIndex(Choice) || bDownloading) return;
	const FCrossfadeResult Match = Results[Choice];
	Received = Total = 0;
	bDownloading = true;
	SearchError.Reset();
	Music->Fetch(Match.Id, [this](int64 Bytes, int64 Size) { Received = Bytes; Total = Size; },
		[this, Url = Match.Thumb, Channel = Match.Artist](FString File, FString Error)
		{
			bDownloading = false;
			Choice = INDEX_NONE;
			SearchError = MoveTemp(Error);
			Audio->Cue(SearchError.IsEmpty() ? TEXT("Saved") : TEXT("Error"), .55f);
			MenuKey.Empty();
			if (!SearchError.IsEmpty()) return;
			if (!Url.IsEmpty())
			{
				FFileHelper::SaveStringToFile(Url, *(ArtPath(File) + TEXT(".url")));
				if (const auto* Data = CoverBytes.Find(Url)) FFileHelper::SaveArrayToFile(*Data, *ArtPath(File));
			}
			Selected.Empty(); // Do not restart the previous preview on the way out.
			ToggleSearch();
			NameArtist(File, Channel);
			RefreshLibrary(File);
			FirstSong = FMath::Clamp(Songs.Find(File) - 2, 0, FMath::Max(0, Songs.Num() - LibrarySize));
			Select(File);
		});
}

void ACrossfadePawn::ClearCovers()
{
	for (auto& Request : CoverRequests)
	{
		Request->OnProcessRequestComplete().Unbind();
		Request->CancelRequest();
	}
	CoverRequests.Reset();
	Covers.Reset();
	CoverBytes.Reset();
}

UTexture2D* ACrossfadePawn::Cover(const FString& Url, const FString& File)
{
	const FString Key = File.IsEmpty() ? Url : File;
	if (Key.IsEmpty()) return nullptr;
	if (auto* Found = Covers.Find(Key)) return Found->Get();
	Covers.Add(Key, nullptr);
	FString Address = Url;
	if (!File.IsEmpty())
	{
		TArray<uint8> Data;
		if (FFileHelper::LoadFileToArray(Data, *ArtPath(File)))
		{
			if (UTexture2D* Image = FImageUtils::ImportBufferAsTexture2D(Data))
			{
				Covers[Key] = Image;
				return Image;
			}
		}
		FFileHelper::LoadFileToString(Address, *(ArtPath(File) + TEXT(".url")));
	}
	if (!Address.StartsWith(TEXT("https://"))) return nullptr;
	auto Request = FHttpModule::Get().CreateRequest();
	CoverRequests.Add(Request);
	Request->SetURL(Address);
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(10);
	Request->OnProcessRequestComplete().BindWeakLambda(this,
		[this, Key, File](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bOK)
		{
			if (!CoverRequests.Remove(Req) || !bOK || !Response || Response->GetResponseCode() != 200) return;
			const auto& Bytes = Response->GetContent();
			if (Bytes.IsEmpty() || Bytes.Num() > 2 * 1024 * 1024) return;
			if (UTexture2D* Image = FImageUtils::ImportBufferAsTexture2D(Bytes))
			{
				Covers.Add(Key, Image);
				if (File.IsEmpty()) CoverBytes.Add(Key, Bytes);
				else FFileHelper::SaveArrayToFile(Bytes, *ArtPath(File));
				MenuKey.Empty();
			}
		});
	Request->ProcessRequest();
	return nullptr;
}

void ACrossfadePawn::Sleeve(const FCrossfadeResult& Match, double X, double Y, double Size, bool bHover)
{
	auto& C = Menu;
	auto* Art = Cover(Match.Thumb, {});
	if (!Art) Art = Orbit[FString::Printf(TEXT("Wave%u"), GetTypeHash(Match.Title) % 3)];
	const double R = Size / 2;
	C.Image(Orbit[TEXT("Vinyl")], X + Size * .29, Y, Size * .97, Size * .97);
	if (bHover) C.Box(X-R-10, Y-R-10, Size+20, Size+20, Cyan.CopyWithNewOpacity(.22f), 24);
	C.Box(X-R-4, Y-R-4, Size+8, Size+8, bHover ? Cyan : Lilac, 16);
	C.Image(Art, X, Y, Size, Size);
	if (Art) C.Items.Last().Radius = 13;
}

void ACrossfadePawn::OrbitButton(double X, double Y, double Size, const FString& Label, const FString& Symbol, TFunction<void()> Action)
{
	const bool bHover = Action && Menu.Hover(X-Size/2, Y-Size/2, Size, Size);
	const double D = Size * (bHover ? 1.24 : 1.12);
	const auto Color = Action ? Snow : FLinearColor(FColor(101, 98, 125));
	Menu.Image(Orbit[TEXT("Dial")], X, Y, D, D, Color);
	if (Orbit.Contains(Symbol)) Menu.Image(Orbit[Symbol], X, Y, D*.55, D*.55, Color);
	else Menu.Text(Symbol, X, Y-2, Size*.57, Color);
	Menu.Target(Label, X, Y, Size, Size, MoveTemp(Action));
}

void ACrossfadePawn::Record(double X, double Y, double Size, const FString& File, bool bActive, bool bHover)
{
	const double D = Size * (bHover ? 1.055 : 1.);
	const bool bAdd = File.IsEmpty();
	// A square crop sits under the transparent opening in the vinyl.
	UTexture2D* Art = bAdd ? nullptr : Cover({}, File);
	Menu.Box(X-D*.29, Y-D*.29, D*.58, D*.58, Ink, D*.29);
	if (!bAdd)
	{
		if (!Art)
		{
			const TCHAR* Labels[] = {TEXT("Wave0"), TEXT("Wave1"), TEXT("Wave2"), TEXT("Sunset")};
			const FString Label = Labels[GetTypeHash(File) % UE_ARRAY_COUNT(Labels)];
			Art = Orbit[Label];
		}
		Menu.Image(Art, X, Y, D*.55, D*.55);
		Menu.Box(X-6, Y-6, 12, 12, Ink, 6);
	}
	Menu.Image(Orbit[TEXT("Vinyl")], X, Y, D, D, Snow, bActive);
	if (bActive) Menu.Image(Orbit[TEXT("Halo")], X, Y, D*1.2, D*1.2, Cyan);
	else if (bHover) Menu.Image(Orbit[TEXT("Halo")], X, Y, D*1.2, D*1.2, FLinearColor(1.f,.2f,1.f,.75f));
	if (bAdd) Menu.Text(TEXT("+"), X, Y-4, D*.46, Snow);
}

void ACrossfadePawn::RememberPlayed()
{
	if (Selected.IsEmpty()) return;
	// Persist only after successful level preparation. Browsing never moves records.
	GConfig->SetString(TEXT("Crossfade"), TEXT("LastPlayed"), *Selected, GGameUserSettingsIni);
	TArray<FString> Order;
	GConfig->GetArray(TEXT("Crossfade"), TEXT("Downloads"), Order, GGameUserSettingsIni);
	Order.Remove(Selected);
	Order.Insert(Selected, 0);
	GConfig->SetArray(TEXT("Crossfade"), TEXT("Downloads"), Order, GGameUserSettingsIni);
}

void ACrossfadePawn::ScrollLibrary(float Dt)
{
	if (Mode == EMode::Menu && bBrowsing)
	{
		// The stick turns pages.
		const int32 Way = FMath::Abs(ScrollAxis) < .5f ? 0 : ScrollAxis > 0 ? 1 : -1;
		RepeatDelay -= Dt;
		if (Way && (Way != ScrollDirection || RepeatDelay <= 0)) { TurnPage(Way); RepeatDelay = .4f; }
		ScrollDirection = Way;
		return;
	}
	const int32 MaxFirst = Songs.Num() - LibrarySize;
	if (Mode != EMode::Menu || bSettings || bSearching || bDeleting || MaxFirst <= 0)
	{
		bScrubbing = false;
		ScrollDirection = 0;
		return;
	}
	const bool bBar = Pointer.X >= 342 && Pointer.X <= 1174 && FMath::Abs(Pointer.Y-BarY) <= 35;
	const bool bPressed = bTrigger && bBar;
	if (bPressed) bScrubbing = true;
	else if (!bHeld[Pointing]) bScrubbing = false;
	int32 Next = FirstSong;
	if (bScrubbing)
	{
		bTrigger = false;
		ScrollDirection = 0;
		if (Pointer.X >= 0)
			Next = FMath::RoundToInt32((Pointer.X-BarLeft) * MaxFirst / BarWidth);
	}
	else
	{
		const float Speed = FMath::Abs(ScrollAxis);
		const int32 Direction = Speed < .42f ? 0 : ScrollAxis > 0 ? 1 : -1;
		RepeatDelay -= Dt;
		if (Direction && (Direction != ScrollDirection || RepeatDelay <= 0))
		{
			Next += Direction;
			RepeatDelay = Direction == ScrollDirection ? FMath::Lerp(.30f, .075f, FMath::Clamp((Speed-.42f)/.58f,0.f,1.f)) : .33f;
		}
		ScrollDirection = Direction;
	}
	Next = FMath::Clamp(Next, 0, MaxFirst);
	if (Next == FirstSong || bTrigger) return;
	FirstSong = Next;
	// Retain overlapping artwork and bound memory during long scrolls.
	if (Covers.Num() > 3 * LibrarySize) ClearCovers();
}

void ACrossfadePawn::DrawLibrary()
{
	auto& C = Menu;
	OrbitButton(1062, 81, 88, TEXT("Settings"), TEXT("Gear"), [this] { OpenSettings(); });
	OrbitButton(1200, 81, 88, TEXT("Quit"), TEXT("Power"), [this] { Quit(); });

	if (Songs.IsEmpty())
	{
		// Make the first action easy to hit, including after removing the last song.
		const bool Hot = bShowAddMusic && C.Hover(430, 267, 420, 300);
		Record(640, 360, 235, bShowAddMusic ? FString() : TEXT("Empty"), false, Hot); // The plus sign belongs to the button
		if (!bShowAddMusic)
		{
			C.Box(488, 488, 304, 68, Ink, 34);
			C.Text(TEXT("No songs yet"), 640, 522, 38, Snow);
			DrawAddress(617);
			if (!Message.IsEmpty()) C.Text(Message, 640, 690, 27, Snow, 940);
			return;
		}
		C.Box(484, 484, 312, 76, Hot ? Snow : Cyan, 38);
		C.Box(488, 488, 304, 68, Hot ? Violet : Ink, 34);
		C.Text(TEXT("Add Music"), 640, 522, 38, Snow);
		C.Target(TEXT("Add Music"), 640, 417, 420, 300, [this] { ToggleSearch(); });
		C.Box(378, 589, 524, 56, Ink, 28);
		C.Text(Message.IsEmpty() ? TEXT("Search for a song to get started") : Message, 640, 617, 27, Snow, 490);
		DrawAddress(690);
		return;
	}
	DrawAddress(834);
	// Keep search accessible from every scroll position without using a song slot.
	if (bShowAddMusic)
	{
		const bool bAddHover = C.Hover(26, 28, 282, 110);
		Record(85, 83, 102, {}, false, bAddHover);
		C.Box(135, 53, 174, 60, Ink, 30);
		C.Text(TEXT("Add Music"), 221, 83, 28, bAddHover ? Cyan : Snow);
		C.Target(TEXT("Add Music"), 167, 83, 282, 110, [this] { ToggleSearch(); });
	}

	const int32 Count = FMath::Min(LibrarySize, Songs.Num()-FirstSong);
	for (int32 I = 0; I < Count; I++)
	{
		const FString File = Songs[FirstSong + I];
		const FString Title = FCrossfadeAudio::TitleOf(File);
		const bool bActive = File == Selected;
		const int32 X = 640 + (2 * I + 1 - Count) * 103;
		const bool bHover = C.Hover(X-101, 170, 202, 258);
		Record(X, 274, 190, File, bActive, bHover);
		C.Box(X-100, 377, 200, 50, Ink, 25);
		C.Marquee(Title, X, 402, 26, bActive || bHover ? Cyan : Snow, 181);
		C.Target(Title, X, 299, 202, 258, [this, File] { bDeleting = false; Select(File); });
	}
	if (Songs.Num() > 1)
	{
		// Alone in the middle until there are enough songs to need a scroll bar beside it.
		const double X = Songs.Num() > LibrarySize ? 216 : 640;
		const bool bHover = C.Hover(X - 110, BarY - 33, 220, 66);
		C.Box(X - 110, BarY - 33, 220, 66, bHover ? Snow : Cyan, 33);
		C.Box(X - 107, BarY - 30, 214, 60, bHover ? Violet : Ink, 30);
		C.Image(Orbit[TEXT("Songs")], X - 70, BarY, 40, 40);
		C.Text(TEXT("All songs"), X + 22, BarY, 28, Snow);
		C.Target(TEXT("All songs"), X, BarY, 220, 66, [this] { OpenBrowser(true); });
	}
	if (Songs.Num() > LibrarySize)
	{
		const double Fraction = double(FirstSong) / (Songs.Num()-LibrarySize);
		const double X = BarLeft + Fraction*BarWidth;
		C.Box(342, BarY-29, 832, 58, Ink, 29);
		C.Box(BarLeft, BarY-4, BarWidth, 8, Violet, 4);
		if (Fraction > 0) C.Box(BarLeft, BarY-4, BarWidth*Fraction, 8, Cyan, 4);
		C.Box(X-19, BarY-19, 38, 38, Cyan, 19);
		C.Box(X-10, BarY-10, 20, 20, Snow, 10);
		C.Text(FString::Printf(TEXT("%d - %d / %d"), FirstSong + 1, FirstSong + Count, Songs.Num()), 1063, BarY, 24, Snow, 180);
	}

	const TCHAR* Difficulties[] = { TEXT("Easy"), TEXT("Normal"), TEXT("Hard") };
	const TCHAR* Hands[] = { TEXT("Left"), TEXT("Right"), TEXT("Both") };
	for (int32 I = 0; I < 2; I++)
	{
		const int32 X = I ? 1020 : 260;
		const bool bHover = C.Hover(X-120, 527, 240, 240);
		const double D = bHover ? 288 : 270;
		C.Image(Orbit[TEXT("Dial")], X, 647, D, D);
		const FString Symbol = FString::Printf(TEXT("%s%d"), I ? TEXT("Hand") : TEXT("Level"), I ? Setup : Level);
		const double Span = (I ? 144 : 208) * (bHover ? 1.06 : 1.);
		C.Image(Orbit[Symbol], X, I ? 612 : 647, Span, Span);
		const FString Label = I ? TEXT("SABERS") : TEXT("DIFFICULTY");
		C.Text(Label, X, 679, 21, Lilac);
		C.Text(I ? Hands[Setup] : Difficulties[Level], X, 718, 35, Snow);
		C.Target(Label, X, 647, 240, 240, [this, I]
		{
			int32& Value = I ? Setup : Level;
			Value = (Value + 1) % 3;
			SavePrefs();
		});
	}
	if (Selected.IsEmpty()) { C.Text(Message, 640, 645, 29, Snow, 488); return; }
	const FString Name = FCrossfadeAudio::TitleOf(Selected);
	if (bDeleting)
	{
		C.Box(392, 546, 496, 198, Ink, 56);
		if (bRelearning)
		{
			C.Marquee(TEXT("Relearn ") + Name + TEXT("?"), 640, 582, 29, Snow, 456);
			C.Text(TEXT("Clears its words and beat. Scores stay."), 640, 618, 25, Lilac, 456);
			C.Button(410, 642, 222, 80, TEXT("Cancel"), 28, true, [this] { bDeleting = bRelearning = false; });
			C.Button(650, 642, 218, 80, TEXT("Relearn"), 28, false, [this] { RelearnSong(); });
			return;
		}
		C.Marquee(TEXT("Delete ") + Name + TEXT(" from Quest?"), 640, 598, 29, Snow, 456);
		C.Button(410, 642, 222, 80, TEXT("Cancel"), 28, true, [this] { bDeleting = false; });
		C.Button(650, 642, 218, 80, TEXT("Delete"), 28, false, [this] { DeleteSong(); });
		return;
	}
	constexpr double X = 512;
	const double D = C.Hover(X-109, 568, 198, 146) ? 216 : 200;
	C.Image(Orbit[TEXT("Play")], X, 641, D*1.19, D);
	C.Text(TEXT("PLAY"), X-20, 641, 35, Snow);
	C.Target(TEXT("PLAY"), X-10, 641, 198, 146, [this] { PrepareLevel(); });
	{
		constexpr double At = 688;
		const double Size = C.Hover(At - 64, 578, 128, 128) ? 160 : 144;
		C.Image(Orbit[TEXT("Dial")], At, 642, Size, Size);
		C.Image(Orbit[TEXT("Restart")], At, 624, 58, 58);
		C.Text(TEXT("Relearn"), At, 672, 23, Snow);
		C.Target(TEXT("Relearn"), At, 642, 128, 128, [this] { bDeleting = bRelearning = true; });
	}
	{
		const double Size = C.Hover(758, 578, 128, 128) ? 160 : 144;
		C.Image(Orbit[TEXT("Danger")], 822, 642, Size, Size);
		C.Image(Orbit[TEXT("Bin")], 822, 624, 62, 62);
		C.Text(TEXT("Delete"), 822, 672, 23, Snow);
		C.Target(TEXT("Delete"), 822, 642, 128, 128, [this] { bDeleting = true; bRelearning = false; });
	}
	if (!Message.IsEmpty()) C.Text(Message, 640, 775, 24, Snow, 940);
	else if (Songs.Find(Selected) < FirstSong || Songs.Find(Selected) >= FirstSong + Count)
	{
		C.Box(395, 743, 490, 50, Ink, 25);
		C.Marquee(Name, 640, 768, 25, Cyan, 455);
	}
}

bool ACrossfadePawn::Dial(double X, double Y, const TCHAR* Name, const TCHAR* Label, const TCHAR* Icon, double IconSize, bool bOn, const TCHAR* Value, bool bUsable, TFunction<void()> Run, double Scale)
{
	auto& C = Menu;
	const FLinearColor Dim(FColor(108, 104, 146));
	const double Reach = 196 * Scale, Back = 88 * Scale;
	const bool bOver = C.Hover(X - Reach / 2, Y - Reach / 2, Reach, Reach);
	const double Size = (bOver && bUsable ? 238 : 222) * Scale;
	C.Box(X - Back, Y - Back, 2 * Back, 2 * Back, Ink, Back);
	C.Image(Orbit[TEXT("Dial")], X, Y, Size, Size, bOn || (bOver && bUsable) ? Snow : Dim);
	if (Icon) C.Image(Orbit[Icon], X, Y - 37 * Scale, IconSize, IconSize, !bUsable ? Dim.CopyWithNewOpacity(.55f) : bOn ? Cyan : Dim);
	C.Text(Label, X, Y + 22 * Scale, 18, bUsable ? Lilac : Dim, 160);
	C.Text(Value ? Value : bOn ? TEXT("On") : TEXT("Off"), X, Y + 53 * Scale, 30 * Scale, bOn || (Value && bUsable) ? Snow : Dim, 124);
	if (bUsable) C.Target(Name, X, Y, Reach, Reach, MoveTemp(Run));
	return bOver;
}

/** Shown after Play, while the song loads behind it. */
void ACrossfadePawn::DrawModifiers()
{
	auto& C = Menu;
	const TCHAR* Difficulties[] = { TEXT("Easy"), TEXT("Normal"), TEXT("Hard") };
	const crossfade::Modifiers Now = Mods();
	Record(222, 326, 292, Selected, true, false);
	C.Box(46, 480, 352, 112, Ink, 46);
	C.Marquee(FCrossfadeAudio::TitleOf(Selected), 222, 515, 31, Snow, 316);
	C.Text(FString(Difficulties[Level]) + (IsPractice() ? TEXT("  /  Practice") : Changes[Level] ? TEXT("  /  Modified") : TEXT("")), 222, 558, 25, Changes[Level] || IsPractice() ? Cyan : Lilac, 316);

	const FLinearColor Dim(FColor(108, 104, 146)), Pink(FColor(255, 66, 176));
	struct FDial { const TCHAR* Name; const TCHAR* Label; const TCHAR* Detail; const TCHAR* Icon; double Size; bool bOn; int32 Bit; const TCHAR* Value = nullptr; bool bUsable = true; };
	const TCHAR* Paces[] = { TEXT("Slow"), TEXT("Medium"), TEXT("Fast") };
	const TCHAR* Speeds[] = { TEXT("100%"), TEXT("80%"), TEXT("60%") };
	const TCHAR* Starts[] = { TEXT("Start"), TEXT("25%"), TEXT("50%"), TEXT("75%") };
	const bool bTapReady = Track && Track->bWhole;
	const bool bTapFixed = Track && Track->Beat.Beats != Track->Found.Beats;
	const TCHAR* Gauges[] = { TEXT("Level0"), TEXT("Level1"), TEXT("Level2") };
	const TArray<FDial> Pages[] = {
		{
			{ TEXT("Arrows"), TEXT("ARROWS"), TEXT("Cut the way each block points"), TEXT("Arrow"), 58, Now.bArrows, 0 },
			{ TEXT("Strict arrows"), TEXT("STRICT ARROWS"), Now.bArrows ? TEXT("Wrong-way cuts don't count") : TEXT("Turn on Arrows to use this"), nullptr, 0, Now.bArrows && Now.bStrict, 1, nullptr, Now.bArrows },
			{ TEXT("Swing scoring"), TEXT("SWING SCORING"), TEXT("Big, centered cuts earn more"), TEXT("Swing"), 72, Now.bSwings, 2 },
			{ TEXT("Fast notes"), TEXT("FAST NOTES"), TEXT("Adds quick runs of blocks"), TEXT("Quick"), 58, Now.bQuick, 3 },
			{ TEXT("Doubles"), TEXT("DOUBLES"), TEXT("Both sabers on big accents"), TEXT("Hand2"), 74, Now.bDoubles, 4 },
			{ TEXT("Block speed"), TEXT("BLOCK SPEED"), TEXT("How fast blocks fly at you"), Gauges[Now.Pace], 171, true, -1, Paces[Now.Pace] },
		},
		{
			{ TEXT("Walls"), TEXT("WALLS"), TEXT("Lean and duck out of the way"), TEXT("Walls"), 60, Now.bWalls, 7 },
			{ TEXT("Bombs"), TEXT("BOMBS"), TEXT("Keep your sabers off them"), TEXT("Bomb"), 64, Now.bBombs, 8 },
			{ TEXT("Energy"), TEXT("ENERGY"), TEXT("Run out and the song ends"), TEXT("Energy"), 60, Now.bEnergy, 9 },
			{ TEXT("Trails"), TEXT("TRAILS"), TEXT("Follow long sounds with a saber"), TEXT("Trail"), 66, Now.bTrails, 10 },
			{ TEXT("The drop"), TEXT("THE DROP"), TEXT("Quiet build-ups, then a burst"), TEXT("Drop"), 60, Now.bDrop, 11 },
		},
		{
			{ TEXT("Bleeps"), TEXT("BLEEPS"), !Models.Filter() ? TEXT("Turn on Swear words to use this") : Words && Words->IsLearning() ? TEXT("Starts once the song is learned") : TEXT("Slash hidden words with every saber"),
				TEXT("Swears"), 66, Models.Filter() && Now.bBleeps, 13, nullptr, Models.Filter() > 0 },
		},
		{
			{ TEXT("Song speed"), TEXT("SONG SPEED"), TEXT("Slow it down to learn it"), TEXT("Slow"), 62, PracticeSpeed > 0, -2, Speeds[PracticeSpeed] },
			{ TEXT("Start from"), TEXT("START FROM"), TEXT("Skip ahead to a harder part"), TEXT("Start"), 58, PracticeStart > 0, -3, Starts[PracticeStart] },
			{ TEXT("Tap the beat"), TEXT("TAP THE BEAT"), bTapReady ? TEXT("Blocks feel off? Show it the beat") : TEXT("Ready once the song has loaded"), TEXT("Tap"), 74, bTapReady, -4, !bTapReady ? TEXT("Loading") : bTapFixed ? TEXT("Tapped") : TEXT("Auto"), bTapReady },
		} };
	const TCHAR* Detail = nullptr;
	const TArray<FDial>& Shown = Pages[Page];
	for (int32 I = 0; I < Shown.Num(); I++)
	{
		const FDial& Dial = Shown[I];
		const bool bRow = Shown.Num() <= 3;
		const double X = Shown.Num() == 1 ? 795 : 560 + I % 3 * 235, Y = bRow ? 387 : 280 + I / 3 * 214;
		// The gauge spans its dial, and the sabers have their own colours.
		const bool bOwn = !Dial.Icon || Dial.Bit == -1 || Dial.Bit == 4;
		if (this->Dial(X, Y, Dial.Name, Dial.Label, bOwn ? nullptr : Dial.Icon, Dial.Size, Dial.bOn, Dial.Value, Dial.bUsable, [this, Bit = Dial.Bit]
		{
			int32& Each = Changes[Level];
			if (Bit >= 0) Each ^= 1 << Bit;
			else if (Bit == -1) Each = (Each & ~(3 << 5)) | ((Each >> 5 & 3) + 1) % 3 << 5;
			else if (Bit == -2) PracticeSpeed = (PracticeSpeed + 1) % 3;
			else if (Bit == -3) PracticeStart = (PracticeStart + 1) % 4;
			else { BeginTapping(StartsAt()); return; }
			SavePrefs();
		})) Detail = Dial.Detail;
		const double Top = Y - 37;
		const FLinearColor Tint = !Dial.bUsable ? Dim.CopyWithNewOpacity(.55f) : Dial.bOn ? Cyan : Dim;
		if (!Dial.Icon)
		{
			// The right way, and a crossed out wrong one.
			C.Image(Orbit[TEXT("Arrow")], X - 25, Top, 54, 54, Tint);
			C.Image(Orbit[TEXT("Cross")], X + 27, Top, 44, 44, Dial.bOn ? Pink : Tint);
		}
		else if (Dial.Bit == -1) C.Image(Orbit[Dial.Icon], X, Y, Dial.Size, Dial.Size);
		else if (bOwn) C.Image(Orbit[Dial.Icon], X, Top, Dial.Size, Dial.Size, Dial.bOn ? Snow : Tint);
	}
	{
		const TCHAR* Names[] = { TEXT("Stage"), TEXT("Words"), TEXT("Practice"), TEXT("Blocks") };
		const double Size = C.Hover(1155, 322, 118, 160) ? 124 : 112;
		C.Image(Orbit[TEXT("Dial")], 1214, 376, Size, Size);
		C.Image(Orbit[TEXT("More")], 1214, 376, Size * .5, Size * .5);
		C.Box(1157, 430, 114, 40, Ink, 20);
		C.Text(Names[Page], 1214, 449, 23, Snow, 104);
		C.Target(TEXT("More"), 1214, 400, 118, 160, [this] { Page = (Page + 1) % 4; });
		const double Gear = C.Hover(1155, 142, 118, 160) ? 124 : 112;
		C.Image(Orbit[TEXT("Dial")], 1214, 196, Gear, Gear);
		C.Image(Orbit[TEXT("Gear")], 1214, 196, Gear * .5, Gear * .5);
		C.Box(1157, 250, 114, 40, Ink, 20);
		C.Text(TEXT("Settings"), 1214, 269, 23, Snow, 104);
		C.Target(TEXT("Settings"), 1214, 220, 118, 160, [this] { OpenSettings(); });
	}

	// The same round buttons as the pause menu.
	auto Action = [&](double X, const TCHAR* Label, const TCHAR* Icon, TFunction<void()> Run)
	{
		const double Size = C.Hover(X - 70, 606, 140, 170) ? 142 : 129;
		C.Image(Orbit[TEXT("Dial")], X, 670, Size, Size);
		C.Image(Orbit[Icon], X, 670, Size * .55, Size * .55);
		C.Box(X - 62, 727, 124, 44, Ink, 22);
		C.Text(Label, X, 748, 26, Snow);
		C.Target(Label, X, 691, 140, 170, MoveTemp(Run));
	};
	Action(146, TEXT("Back"), TEXT("Back"), [this]
	{
		DropTrack();
		Mode = EMode::Menu;
		Select(Selected);
	});
	Action(298, TEXT("Reset"), TEXT("Restart"), [this] { Changes[Level] = PracticeSpeed = PracticeStart = 0; SavePrefs(); });

	// One line for the loading progress, or for what the dial being pointed at does.
	C.Box(442, 650, 440, 76, Ink, 38);
	const auto Stage = LoadStage.load();
	const FString Wait = Track ? Waiting() : FString();
	const FString Trouble = Words ? Words->Problem() : FString();
	const bool bBusy = !Track || SlowPending.IsValid() || !Wait.IsEmpty();
	if (bBusy)
	{
		// The spinner animates independently. Only worker milestones change the label.
		const int32 Phase = int32(FMath::Fmod(FPlatformTime::Seconds(), 1.0) * 24);
		for (int32 J = 0; J < 20; J++)
		{
			const double Angle = (Phase - J) * UE_DOUBLE_PI / 12;
			C.Box(479 + 20 * FMath::Cos(Angle), 684 + 20 * FMath::Sin(Angle), 8, 8, FLinearColor(0.04f, 0.94f, 1.f, FMath::Square(1.f - J / 21.f)), 4);
		}
	}
	const FString Status = Detail ? Detail : SlowPending.IsValid() ? TEXT("Slowing the song down...") : !Wait.IsEmpty() ? *Wait : !Trouble.IsEmpty() ? *Trouble : Track && Words && Words->IsLearning() && !Words->IsDone() ? Models.HasLyrics() ? TEXT("Ready. Lyrics will join partway") : TEXT("Ready. Learns words as you play") : Track ? TEXT("Ready when you are") : bStartWhenReady ? TEXT("Starting when ready...")
		: Pending.IsValid() && PendingFile != Selected ? TEXT("Waiting...") : Stage == FCrossfadeAudio::EStage::Decode ? TEXT("Decoding audio...")
		: Stage == FCrossfadeAudio::EStage::Analyze ? TEXT("Analyzing rhythm...") : TEXT("Preparing playback...");
	C.Text(Status, bBusy ? 688 : 662, 688, 27, !bBusy && !Detail ? Cyan : Snow, bBusy ? 344 : 400);
	const double D = C.Hover(910, 607, 304, 166) ? 244 : 225;
	C.Image(Orbit[TEXT("Play")], 1062, 688, D * 1.19, D);
	C.Text(TEXT("PLAY"), 1039, 688, 39, Snow);
	C.Target(TEXT("PLAY"), 1062, 688, 304, 166, [this] { if (Track) Start(); else bStartWhenReady = true; });
}

void ACrossfadePawn::DrawSettings()
{
	auto& C = Menu;
	C.Box(500, 144, 280, 58, Ink, 29);
	C.Text(TEXT("SETTINGS"), 640, 173, 46, Snow);
	if (!Selected.IsEmpty()) Record(185, 370, 250, Selected, true, false);
	C.Box(43, 505, 284, 76, Ink, 38);
	C.Text(TEXT("PREVIEW"), 185, 525, 20, Cyan);
	C.Marquee(Selected.IsEmpty() ? TEXT("No song") : FCrossfadeAudio::TitleOf(Selected), 185, 557, 27, Snow, 244);

	// Volume, what a cut sounds like, and when blocks arrive.
	const TCHAR* Sounds[] = { TEXT("Slice"), TEXT("Filter"), TEXT("Original") };
	const TCHAR* Details[][2] = { { TEXT("A soft slice with a"), TEXT("low thump") }, { TEXT("Sweeps a filter"), TEXT("across the song") }, { TEXT("A slice with a"), TEXT("drum hit") } };
	const FLinearColor Unlit(FColor(70, 67, 104));
	constexpr double K = .8;
	for (int32 I = 0; I < 3; I++)
	{
		const int32 X = 490 + I * 305;
		const bool bOver = I == 1 && C.Hover(X - 140, 230, 280, 280);
		const double Size = 370 * K * (bOver ? 1.05 : 1);
		C.Image(Orbit[TEXT("Dial")], X, 370, Size, Size);
		const int32 Percent = FMath::RoundToInt(Audio->Volume * 100);
		C.Text(I == 0 ? FString::Printf(TEXT("%d%%"), Percent) : I == 1 ? FString(Sounds[HitSound]) : FString::Printf(TEXT("%.0f ms"), DelayMs), X, 398, 40, Snow);
		C.Text(I == 0 ? TEXT("VOLUME") : I == 1 ? TEXT("HIT SOUND") : TEXT("BEAT DELAY"), X, 441, 22, Lilac);
		auto Radial = [X](float T, float Radius)
		{
			const float Angle = UE_PI * (1 + T);
			return FVector2f(X + Radius*K*FMath::Cos(Angle), 366 + Radius*K*FMath::Sin(Angle));
		};
		auto Arc = [&](float From, float To, const FLinearColor& Color)
		{
			TArray<FVector2f> Points;
			for (int32 J = 0; J <= 8; J++) Points.Add(Radial(FMath::Lerp(From, To, J / 8.f), 120));
			C.Strokes.Add({ MoveTemp(Points), Color, 26 });
		};
		if (I == 0)
		{
			C.Image(Orbit[TEXT("Speaker")], X, 342, 51, 51);
			for (int32 J = 0; J < 10; J++) Arc((J + .06f) / 10, (J + .94f) / 10, J*10 < Percent ? Cyan : Unlit);
		}
		else if (I == 1)
		{
			C.Image(Orbit[TEXT("Swing")], X, 342, 67, 67, Cyan);
			for (int32 J = 0; J < 3; J++) Arc((J + .04f) / 3, (J + .96f) / 3, J == HitSound ? Cyan : Unlit);
			C.Target(TEXT("Hit sound"), X, 370, 280, 280, [this] { HitSound = (HitSound + 1) % 3; SavePrefs(); TryHit(); });
			C.Box(X - 142, 515, 284, 66, Ink, 33);
			for (int32 J = 0; J < 2; J++) C.Text(Details[HitSound][J], X, 535 + J * 25, 21, Snow, 250);
			continue;
		}
		else
		{
			for (int32 J = 0; J <= 30; J++)
				C.Strokes.Add({ { Radial(J/30.f, J%5 ? 124 : 112), Radial(J/30.f, 138) },
					J < 15 ? Cyan : FLinearColor(FColor(255, 66, 176)), 3.2f });
			C.Strokes.Add({ { Radial(0, 0), Radial(.5f + DelayMs/500.f, 119) }, Snow, 5 });
			C.Box(X-8, 358, 16, 16, Snow, 8);
		}
		for (int32 Sign : {-1, 1})
		{
			const FString Symbol = Sign < 0 ? TEXT("-") : TEXT("+");
			OrbitButton(X+Sign*48, 548, 78, Symbol, Symbol, [this, I, Sign]
			{
				if (I) DelayMs = FMath::Clamp(DelayMs + Sign*5.f, -250.f, 250.f);
				else
				{
					Audio->Volume = FMath::Clamp(Audio->Volume.load() + Sign*.1f, 0.f, 1.f);
					Audio->Preview({}, true);
				}
				SavePrefs();
			});
		}
	}
	DrawSettingsTab();
	C.Box(962, 606, 276, 40, Ink, 20);
	C.Text(TEXT("Raise if cubes are early"), 1100, 626, 20, Snow);
}

/** Done, and a way to the other page of settings. */
void ACrossfadePawn::DrawSettingsTab()
{
	auto& C = Menu;
	auto Pill = [&](double X, double W, double H, const TCHAR* Name, const FString& Label, double Size, TFunction<void()> Run)
	{
		const bool bHover = C.Hover(X - W / 2, 726 - H / 2, W, H);
		C.Box(X - W / 2, 726 - H / 2, W, H, bHover ? Snow : Cyan, H / 2);
		C.Box(X - W / 2 + 3, 726 - H / 2 + 3, W - 6, H - 6, bHover ? Violet : Ink, H / 2 - 3);
		C.Text(Label, X, 726, Size, Snow);
		C.Target(Name, X, 726, W, H, MoveTemp(Run));
	};
	Pill(640, 350, 92, TEXT("Done"), TEXT("DONE"), 37, [this] { CloseSettings(); });
	if (!bLookPage) Pill(234, 290, 70, TEXT("Look"), TEXT("WORLD & COLORS"), 27, [this] { bLookPage = true; });
	if (bLookPage) Pill(1046, 290, 70, TEXT("Sound"), TEXT("SOUND"), 27, [this] { bLookPage = bModelPage = false; });
	// A song that has begun was prepared with these, so they wait until it's over.
	else if (Mode != EMode::Paused) Pill(1046, 290, 70, bModelPage ? TEXT("Sound") : TEXT("Models"), bModelPage ? TEXT("SOUND") : TEXT("VOICE & WORDS"), 27, [this] { bModelPage = !bModelPage; });
}

/** Choose the world around the player, and a color for each saber and its blocks. */
void ACrossfadePawn::DrawLooks()
{
	auto& C = Menu;
	C.Box(420, 146, 440, 54, Ink, 27);
	C.Text(TEXT("WORLD & COLORS"), 640, 173, 42, Snow);
	const TCHAR* Detail = TEXT("Blocks match the saber that cuts them");
	// A picture of each world. The first is all of them.
	for (int32 I = 0; I <= WorldCount; I++)
	{
		constexpr double Wide = 278, Tall = 175;
		const double X = 190 + 292 * (I % 3), Y = 296 + 190 * (I / 3);
		const bool bOn = World == I, bHover = C.Hover(X - Wide / 2, Y - Tall / 2, Wide, Tall);
		const double Rim = bOn ? 6 : bHover ? 4 : 0;
		if (Rim) C.Box(X - Wide / 2 - Rim, Y - Tall / 2 - Rim, Wide + 2 * Rim, Tall + 2 * Rim, bOn ? Cyan : Snow, 24 + Rim);
		C.Image(Orbit[*FString::Printf(TEXT("World%d"), I)], X, Y, Wide, Tall, bOn || bHover ? FLinearColor::White : FLinearColor(.62f, .62f, .68f));
		if (C.Items.Num()) C.Items.Last().Radius = 24;
		C.Box(X - Wide / 2 + 10, Y + Tall / 2 - 48, Wide - 20, 38, bOn ? Cyan : Ink.CopyWithNewOpacity(.86f), 19);
		C.Text(WorldName(I), X, Y + Tall / 2 - 29, 25, bOn ? Ink : Snow, Wide - 40);
		C.Target(FString::Printf(TEXT("World %d"), I), X, Y, Wide, Tall, [this, I] { World = I; if (I) Travel(I - 1); SavePrefs(); });
		if (bHover) Detail = I ? TEXT("Play every song here") : TEXT("A different world for every song");
	}
	for (int32 H = 0; H < 2; H++)
	{
		const double X = 1070, Y = H ? 396 : 202;
		if (Dial(X, Y, H ? TEXT("Right saber") : TEXT("Left saber"), H ? TEXT("RIGHT SABER") : TEXT("LEFT SABER"), nullptr, 0, true, DyeName(H), true, [this, H] { DyeSaber(H); SavePrefs(); }, .9))
			Detail = TEXT("Pull the trigger for the next color");
		C.Box(X - 28, Y - 65, 56, 56, Snow, 16);
		const FLinearColor& Color = BladeTint[H];
		C.Box(X - 24, Y - 61, 48, 48, FLinearColor(FMath::Pow(Color.R, 2.2f), FMath::Pow(Color.G, 2.2f), FMath::Pow(Color.B, 2.2f)), 13);
	}
	const TCHAR* Reactions[] = { TEXT("Off"), TEXT("Vibrant"), TEXT("Intense") };
	const TCHAR* Meanings[] = { TEXT("The world follows only the song"), TEXT("A long combo turns the world new colors"), TEXT("New colors, more speed and a bigger show") };
	if (Dial(1070, 590, TEXT("Combo world"), TEXT("COMBO WORLD"), TEXT("Swing"), 50, ComboWorld > 0, Reactions[ComboWorld], true, [this] { ComboWorld = (ComboWorld + 1) % 3; SavePrefs(); }, .9))
		Detail = Meanings[ComboWorld];
	C.Box(330, 622, 620, 44, Ink, 22);
	C.Text(Detail, 640, 644, 24, Snow, 590);
	DrawSettingsTab();
}

/** Choose the speech and voice models, and what each is used for. */
void ACrossfadePawn::DrawModels()
{
	auto& C = Menu;
	C.Box(440, 146, 400, 54, Ink, 27);
	C.Text(TEXT("VOICE & WORDS"), 640, 173, 42, Snow);
	const bool bWords = FCrossfadeWords::HasWordModel(1) && FCrossfadeWords::HasWordModel(2), bVoice = FCrossfadeWords::HasVoiceModel();
	const TCHAR* WordNames[] = { TEXT("Off"), TEXT("Fast"), TEXT("Accurate") };
	const TCHAR* SwearNames[] = { TEXT("Play"), TEXT("Cut voice"), TEXT("Mute"), TEXT("Reverse") };
	const TCHAR* Detail = TEXT("Each model unlocks the dials beside it");
	auto Changed = [this]
	{
		SavePrefs();
		if (Mode == EMode::Menu) PreviewSelected();
	};
	// Each row is a model, then what it unlocks.
	for (int32 Row = 0; Row < 2; Row++) C.Box(330, (Row ? 520 : 315) - 3, Row ? 310 : 620, 6, (Row ? Models.Voice : Models.Words) ? Violet : Ink, 3);
	if (Dial(330, 315, TEXT("Word model"), TEXT("WORD MODEL"), TEXT("Words"), 66, Models.Words > 0, bWords ? WordNames[Models.Words] : TEXT("Missing"), bWords,
		[this, Changed] { Models.Words = (Models.Words + 1) % 3; Changed(); }))
		Detail = Models.Words == 1 ? TEXT("Hears the words quickly, and misses some") : Models.Words ? TEXT("Hears more words, and takes longer") : TEXT("Turn on for lyrics and the swear filter");
	if (Dial(640, 315, TEXT("Lyrics"), TEXT("LYRICS"), TEXT("Lyrics"), 62, Models.HasLyrics(), nullptr, Models.Words > 0, [this, Changed] { Models.bLyrics = !Models.bLyrics; Changed(); }))
		Detail = Models.Words ? TEXT("Shows published lyrics, or what the model hears") : TEXT("Needs a word model");
	if (Dial(950, 315, TEXT("Swear words"), TEXT("SWEAR WORDS"), TEXT("Swears"), 84, Models.Filter() > 0, SwearNames[Models.Filter()], Models.Words > 0,
		[this, Changed] { Models.Swears = Models.Filter() == 0 ? (Models.Voice ? 1 : 2) : Models.Filter() == 1 ? 2 : Models.Filter() == 2 ? 3 : 0; Changed(); }))
		Detail = !Models.Words ? TEXT("Needs a word model") : Models.Filter() == 1 ? TEXT("Keeps the music. Mutes on the first play") : Models.Filter() == 3 ? (Models.Voice ? TEXT("Plays the voice backwards over the music") : TEXT("Plays that moment backwards"))
			: Models.Filter() ? TEXT("Silences everything for a moment")
			: Models.Voice ? TEXT("Choose how to hide swear words") : TEXT("Mute swearing. A voice model keeps the music");
	if (Dial(330, 520, TEXT("Voice model"), TEXT("VOICE MODEL"), TEXT("Voice"), 70, Models.Voice > 0, !bVoice ? TEXT("Missing") : Models.Voice ? TEXT("Spleeter") : TEXT("Off"), bVoice,
		[this, Changed] { Models.Voice = !Models.Voice; Changed(); }))
		Detail = Models.Voice ? TEXT("Splits the voice from the music") : TEXT("Turn on for karaoke and cleaner swear cuts");
	if (Dial(640, 520, TEXT("Karaoke"), TEXT("KARAOKE"), TEXT("Mic"), 64, Models.HasKaraoke(), nullptr, Models.Voice > 0, [this, Changed] { Models.bKaraoke = !Models.bKaraoke; Changed(); }))
		Detail = Models.Voice ? TEXT("Takes the singer out, so you can sing") : TEXT("Needs a voice model");
	C.Box(330, 632, 620, 44, Ink, 22);
	C.Text(Detail, 640, 654, 24, Snow, 590);
	DrawSettingsTab();
}

/** Pull the trigger on the beat. The ring shows each tap, then the beat it gave. */
void ACrossfadePawn::DrawTapping()
{
	auto& C = Menu;
	C.Items.Reset();
	C.Buttons.Reset();
	C.Strokes.Reset();
	C.Logo = Brand.Get();
	C.bCompactLogo = false;
	const double Time = Audio->SongTimeAt(FCrossfadeAudio::HostNow()) - DelayMs * .001;
	double Since = 9;
	if (bTapped)
	{
		const auto Next = std::upper_bound(Track->Beat.Beats.begin(), Track->Beat.Beats.end(), Time);
		if (Next != Track->Beat.Beats.begin()) Since = Time - *(Next - 1);
	}
	else if (Taps.size()) Since = Time - Taps.back();
	const double Pulse = FMath::Exp(-FMath::Max(0., Since) * 7);
	C.Text(TEXT("TAP THE BEAT"), 640, 205, 46, Snow);
	C.Marquee(Track->Title, 640, 252, 27, Lilac, 620);
	const double D = 292 + 34 * Pulse;
	C.Box(640 - 118, 415 - 118, 236, 236, Ink, 118);
	C.Image(Orbit[TEXT("Dial")], 640, 415, D, D, FMath::Lerp(FLinearColor(FColor(150, 146, 190)), Snow, float(Pulse)));
	auto Arc = [&](double To, const FLinearColor& Color, float Width)
	{
		if (To <= 0) return;
		TArray<FVector2f> Points;
		for (int32 I = 0; I <= 48; I++)
		{
			const double A = UE_TWO_PI * To * I / 48;
			Points.Add(FVector2f(640 + 100 * FMath::Sin(A), 415 - 100 * FMath::Cos(A)));
		}
		C.Strokes.Add({ MoveTemp(Points), Color, Width });
	};
	Arc(1, FLinearColor(FColor(63, 56, 104)), 7);
	Arc(double(Taps.size()) / crossfade::TapsWanted, Cyan, 7);
	C.Text(bTapped ? FString::FromInt(FMath::RoundToInt(Track->Beat.Bpm)) : FString::Printf(TEXT("%d"), int32(Taps.size())), 640, 400, 66, Snow);
	C.Text(bTapped ? TEXT("BPM") : *FString::Printf(TEXT("OF %d"), crossfade::TapsWanted), 640, 452, 24, Lilac);
	C.Box(310, 572, 660, 50, Ink, 25);
	C.Text(!TapNews.IsEmpty() ? TapNews : FString(TEXT("Pull the trigger on every beat")), 640, 597, 29, bTapped ? Cyan : Snow, 630);
	auto Action = [&](double X, const TCHAR* Label, const TCHAR* Icon, TFunction<void()> Run)
	{
		const double Size = C.Hover(X - 80, 640, 160, 158) ? 134 : 121;
		C.Image(Orbit[TEXT("Dial")], X, 698, Size, Size);
		C.Image(Orbit[Icon], X, 698, Size * .5, Size * .5);
		C.Box(X - 76, 750, 152, 42, Ink, 21);
		C.Text(Label, X, 770, 24, Snow, 144);
		C.Target(Label, X, 719, 160, 158, MoveTemp(Run));
	};
	Action(355, TEXT("Done"), TEXT("Back"), [this] { Audio->Stop(); Audio->SetClicks({}); Mode = EMode::Loading; });
	Action(545, TEXT("Try again"), TEXT("Restart"), [this] { BeginTapping(TapFrom); });
	Action(735, TEXT("Skip ahead"), TEXT("Start"), [this] { BeginTapping(FMath::Fmod(TapFrom + Track->Duration / 8, Track->Duration * .9)); });
	Action(925, TEXT("Automatic"), TEXT("Quick"), [this]
	{
		Track->Tap({});
		SlowTrack.reset();
		SlowIndex = 0;
		bTapped = true;
		Taps.clear();
		TapNews = TEXT("Back to the beat the game found");
		Audio->SetClicks(Track->Beat.Beats);
	});
	MenuPanel->Show(C);
	MenuKey.Empty();
}

/** Each song keeps its own adjustments beside the scores. */
void ACrossfadePawn::LoadTune()
{
	Tune = {};
	FString Line;
	TArray<FString> Parts;
	if (!GConfig->GetString(TEXT("Crossfade"), *FString::Printf(TEXT("Tune_%08x"), GetTypeHash(Selected)), Line, GGameUserSettingsIni) || Line.ParseIntoArray(Parts, TEXT(" ")) != 5) return;
	Tune.Shift = FMath::Clamp(FCString::Atoi(*Parts[0]), -200, 200) * .001;
	Tune.Amount = FMath::Clamp(FCString::Atoi(*Parts[1]), 50, 150) * .01;
	const int32 Off = FCString::Atoi(*Parts[2]);
	Tune.Offbeats = Off ? FMath::Clamp(Off, 50, 70) * .01 : 0;
	Tune.bHalf = FCString::Atoi(*Parts[3]) != 0;
	Tune.bSteady = FCString::Atoi(*Parts[4]) != 0;
}

void ACrossfadePawn::SaveTune()
{
	const FString Key = FString::Printf(TEXT("Tune_%08x"), GetTypeHash(Selected));
	if (Tune == crossfade::Tuning()) GConfig->RemoveKey(TEXT("Crossfade"), *Key, GGameUserSettingsIni);
	else GConfig->SetString(TEXT("Crossfade"), *Key, *FString::Printf(TEXT("%d %d %d %d %d"), FMath::RoundToInt32(Tune.Shift * 1000), FMath::RoundToInt32(Tune.Amount * 100), FMath::RoundToInt32(Tune.Offbeats * 100), Tune.bHalf, Tune.bSteady), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

/** Work out the blocks again, and which of them have a sound, without holding up a frame. */
void ACrossfadePawn::Rechart()
{
	if (TunePending.IsValid() && TunePending.IsReady())
	{
		FRetuned Made = TunePending.Get();
		TunePending.Reset();
		if (Made.Play == PlayCount && Game && Track)
		{
			TuneNotes = Made.Chart.Notes;
			TuneClear = MoveTemp(Made.Clear);
			std::vector<double> Ticks;
			if (TuneTicks == 1) for (double T : Track->Beat.Beats) Ticks.push_back(T * Made.Slow);
			if (TuneTicks == 2) for (const crossfade::Note& N : TuneNotes) if (Ticks.empty() || N.Time > Ticks.back()) Ticks.push_back(N.Time);
			if (bTuning) Audio->SetClicks(MoveTemp(Ticks));
			// The last of a drag may arrive after the desk has closed.
			if (bTuneChanged) Game->Retune(MoveTemp(Made.Chart), (Mode == EMode::Playing ? SongTime() : PausedAt) + .35);
			if (!bTuneDirty) bTuneChanged = false;
		}
	}
	if (!bTuneDirty || TunePending.IsValid() || !Track || !Game) return;
	bTuneDirty = false;
	TunePending = Async(EAsyncExecution::Thread, [Options = LevelSetup(), Song = Track, Play = PlayCount]() mutable
	{
		FRetuned Made;
		Options.Choruses = FCrossfadeWords::Choruses(Song->Id, Song->Duration);
		Made.Chart = crossfade::MakeLevel(Options);
		Made.Slow = Options.Slow;
		Made.Play = Play;
		// Judge a block against the sound it was made for, wherever it has been moved.
		std::vector<double> Times;
		for (const crossfade::Note& N : Made.Chart.Notes) Times.push_back(N.Time / Options.Slow - Options.Tune.Shift);
		Made.Clear = crossfade::Clearness(Options.Beat.Heard, Times);
		return Made;
	});
}

void ACrossfadePawn::OpenConsole()
{
	if (!Track || !Game || bTuning) return;
	bTuning = true;
	Game->bForgiving = true;
	Grabbed = -1;
	TuneTicks = 0;
	ConsoleAt = 0;
	TuneNotes.clear();
	// The loudest of each hundredth of a second, against the usual.
	const crossfade::Sounds& Heard = Track->Beat.Heard;
	TuneSound.assign(Heard.Flux.size() / 2, 0);
	auto Usual = [](const std::vector<float>& V) { double Sum = 0; for (float X : V) Sum += X; return FMath::Max(1e-6, Sum / FMath::Max<size_t>(1, V.size())); };
	const double A = Usual(Heard.Flux), B = Usual(Heard.Kick), D = Usual(Heard.Snare);
	for (size_t I = 0; I < TuneSound.size(); I++)
		for (size_t J = I * 2; J < I * 2 + 2; J++) TuneSound[I] = FMath::Max(TuneSound[I], float(FMath::Min(1., (.6 * Heard.Flux[J] / A + .25 * Heard.Kick[J] / B + .15 * Heard.Snare[J] / D) / 9)));
	bTuneDirty = true;
	Audio->Cue(TEXT("Open"), .4f);
}

void ACrossfadePawn::CloseConsole()
{
	if (!bTuning) return;
	bTuning = false;
	Grabbed = -1;
	if (Game) Game->bForgiving = false;
	Audio->SetClicks({});
	SaveTune();
	Audio->Cue(TEXT("Back"), .4f);
	UE_LOG(LogCrossfadeLibrary, Display, TEXT("Tuned '%s': %.0f ms, blocks %.0f%%, offbeats %.0f%%, half %d, steady %d, cuts %+.0f ms"), *Track->Title, Tune.Shift * 1000, Tune.Amount * 100, Tune.Offbeats * 100, Tune.bHalf, Tune.bSteady, Game ? Game->AverageDelta() * 1000 : 0);
}

TArray<ACrossfadePawn::FKnob> ACrossfadePawn::Knobs() const
{
	const TCHAR* Ticks[] = { TEXT("Off"), TEXT("Beats"), TEXT("Blocks") };
	return {
		{ TEXT("Timing"), TEXT("TIMING"), TEXT("Sooner"), TEXT("Later"), TEXT("When blocks reach you"), 81, FMath::RoundToInt32(Tune.Shift * 200) + 40, FString::Printf(TEXT("%+d ms"), FMath::RoundToInt32(Tune.Shift * 1000)) },
		{ TEXT("Blocks"), TEXT("BLOCKS"), TEXT("Fewer"), TEXT("More"), TEXT("How many blocks this song gets"), 21, FMath::RoundToInt32(Tune.Amount * 20) - 10, FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(Tune.Amount * 100)) },
		{ TEXT("Offbeats"), TEXT("OFFBEATS"), TEXT("Auto"), TEXT("Swung"), TEXT("Where blocks between beats fall. 50% is halfway"), 22, Tune.Offbeats > 0 ? FMath::RoundToInt32(Tune.Offbeats * 100) - 49 : 0, Tune.Offbeats > 0 ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(Tune.Offbeats * 100)) : FString(TEXT("Auto")) },
		{ TEXT("Count"), TEXT("COUNT"), TEXT("Every beat"), TEXT("Half"), TEXT("Half suits songs that feel slower than their beat"), 2, Tune.bHalf, Tune.bHalf ? TEXT("Half") : TEXT("Every") },
		{ TEXT("Follow"), TEXT("FOLLOW"), TEXT("Sounds"), TEXT("Beat"), TEXT("Match the sounds, or keep a steady beat"), 2, Tune.bSteady, Tune.bSteady ? TEXT("Beat") : TEXT("Sounds") },
		{ TEXT("Ticks"), TEXT("TICKS"), TEXT("Off"), TEXT("Blocks"), TEXT("Hear the beat, or every block, while you tune"), 3, TuneTicks, Ticks[TuneTicks] },
	};
}

void ACrossfadePawn::Turn(int32 Knob, int32 Step)
{
	if (Knob == 0) Tune.Shift = (Step - 40) * .005;
	else if (Knob == 1) Tune.Amount = (Step + 10) * .05;
	else if (Knob == 2) Tune.Offbeats = Step ? (Step + 49) * .01 : 0;
	else if (Knob == 3) Tune.bHalf = Step != 0;
	else if (Knob == 4) Tune.bSteady = Step != 0;
	else TuneTicks = Step;
	bTuneDirty = true;
	bTuneChanged |= Knob != 5;
}

/** Hold the trigger on a knob and slide. The song and its blocks carry on. */
void ACrossfadePawn::SlideKnobs()
{
	Rechart();
	if (!bTuning) return;
	if (Grabbed < 0 && bTrigger)
		for (const FCrossfadeCanvas::FButton& Button : TArray<FCrossfadeCanvas::FButton>(Console.Buttons))
		{
			if (!Button.Area.IsInside(ConsoleTips[Pointing])) continue;
			const TArray<FKnob> All = Knobs();
			const int32 Knob = All.IndexOfByPredicate([&](const FKnob& K) { return Button.Label == K.Name; });
			if (Knob == INDEX_NONE) { Button.Action(); Audio->Cue(TEXT("Select"), .4f); }
			else
			{
				Grabbed = Knob;
				GrabHand = Pointing;
				GrabStep = All[Knob].At;
				GrabX = ConsoleTips[Pointing].X;
			}
			Rumble(Pointing, .4f, .04f);
			break;
		}
	if (Grabbed < 0) return;
	if (!bHeld[GrabHand])
	{
		Grabbed = -1;
		SaveTune();
		return;
	}
	const double X = ConsoleTips[GrabHand].X;
	if (X == -1) return; // Not pointing anywhere useful for now
	const FKnob Knob = Knobs()[Grabbed];
	// Fine knobs move slowly enough to land on one step.
	const int32 Step = FMath::Clamp(GrabStep + FMath::RoundToInt32((X - GrabX) / FMath::Clamp(340. / (Knob.Steps - 1), 8., 100.)), 0, Knob.Steps - 1);
	if (Step == Knob.At) return;
	Turn(Grabbed, Step);
	Rumble(GrabHand, .25f, .015f);
}

void ACrossfadePawn::DrawConsole(double Time)
{
	// Half the frame rate is smooth enough here, and easier on the headset.
	const double Clock = FPlatformTime::Seconds();
	if (Clock - ConsoleAt < .024) return;
	ConsoleAt = Clock;
	auto& C = Console;
	C.Items.Reset();
	C.Buttons.Reset();
	C.Strokes.Reset();
	const FLinearColor Glass(FColor(9, 7, 31, 238)), Dim(FColor(84, 79, 128)), Pink(FColor(255, 66, 176));
	const double Now = Time / Slowness();
	C.Box(0, 0, 1280, 560, Violet, 46);
	C.Box(3, 3, 1274, 554, Glass, 43);

	// Time runs right to left, through the white line.
	constexpr double Left = 30, Right = 1250, Line = 400, Scale = 270;
	auto At = [&](double T) { return Line + (T - Now) * Scale; };
	const double From = Now - (Line - Left) / Scale, To = Now + (Right - Line) / Scale;
	const auto& Beats = Track->Beat.Beats;
	for (auto B = std::lower_bound(Beats.begin(), Beats.end(), From); B != Beats.end() && *B < To; ++B) C.Box(At(*B) - 1.5, 20, 3, 164, Dim, 1);
	{
		TArray<FVector2f> Shape;
		for (int32 I = FMath::Max(0, int32(From * 100)); I < To * 100 && I < int32(TuneSound.size()); I++) Shape.Add(FVector2f(At(I * .01), 184 - 68 * TuneSound[I]));
		if (Shape.Num() > 1) C.Strokes.Add({ MoveTemp(Shape), Cyan, 3 });
	}
	for (size_t I = 0; I < TuneNotes.size(); I++)
	{
		const crossfade::Note& N = TuneNotes[I];
		const double T = N.Time / Slowness();
		if (T < From + .08 || T > To - .08) continue;
		const bool bHeard = I < TuneClear.size() && TuneClear[I] >= 1.2;
		const double Pop = T <= Now ? FMath::Max(0., 1 - (Now - T) * 5) : 0, Size = 32 + 12 * Pop, X = At(T), Y = N.Side ? 92 : 46;
		C.Box(X - Size / 2, Y - Size / 2, Size, Size, Pop > 0 ? Snow : BladeTint[N.Side].GetClamped(), 8);
		if (!bHeard) C.Box(X - Size / 2 + 4, Y - Size / 2 + 4, Size - 8, Size - 8, Glass, 5);
	}
	for (auto Cut = Game->Cuts.rbegin(); Cut != Game->Cuts.rend() && Cut->Time / Slowness() > From; ++Cut)
		C.Box(At(Cut->Time / Slowness()) - 2.5, Cut->Side ? 69 : 23, 5, 46, Pink, 2);
	C.Box(Line - 2, 16, 4, 172, Snow, 2);

	const int32 Off = FMath::RoundToInt32(Game->AverageDelta() / Slowness() * 1000);
	FString Detail = Game->Cuts.size() >= 12 ? FString::Printf(TEXT("You cut %d ms %s.  Hold the trigger and slide"), FMath::Abs(Off), Off < 0 ? TEXT("early") : TEXT("late")) : FString(TEXT("Hold the trigger on a knob and slide"));
	auto Over = [&](double X, double Y, double W, double H)
	{
		const FBox2D Area(FVector2D(X, Y), FVector2D(X + W, Y + H));
		return Area.IsInside(ConsoleTips[0]) || Area.IsInside(ConsoleTips[1]);
	};
	const TArray<FKnob> All = Knobs();
	for (int32 I = 0; I < All.Num(); I++)
	{
		const FKnob& Knob = All[I];
		const double X = 24 + I % 3 * 414, Y = 202 + I / 3 * 134, W = 404, H = 126;
		const bool bHeldNow = Grabbed == I, bHot = bHeldNow || (Grabbed < 0 && Over(X, Y, W, H));
		C.Box(X, Y, W, H, bHeldNow ? Snow : bHot ? Cyan : Violet.CopyWithNewOpacity(.55f), 30);
		C.Box(X + 3, Y + 3, W - 6, H - 6, Ink, 27);
		C.Text(Knob.Label, X + 28, Y + 30, 25, Lilac, 180, 0);
		C.Text(Knob.Value, X + W - 28, Y + 30, 34, Snow, 170, 2);
		const double From0 = X + 32, Long = W - 64, Part = double(Knob.At) / (Knob.Steps - 1), Spot = From0 + Long * Part;
		C.Box(From0, Y + 66, Long, 8, Dim, 4);
		// Timing fills out from the middle. The rest fill from the left.
		const double Zero = I == 0 ? From0 + Long / 2 : From0;
		C.Box(FMath::Min(Zero, Spot), Y + 66, FMath::Abs(Spot - Zero), 8, Cyan, 4);
		const double Size = bHot ? 38 : 30;
		C.Box(Spot - Size / 2, Y + 70 - Size / 2, Size, Size, bHeldNow ? Pink : Snow, Size / 2);
		C.Text(Knob.Low, X + 28, Y + 104, 20, Lilac, 160, 0);
		C.Text(Knob.High, X + W - 28, Y + 104, 20, Lilac, 160, 2);
		if (bHot) Detail = Knob.Detail;
		C.Target(Knob.Name, X + W / 2, Y + H / 2, W, H, [] {});
	}
	auto Pill = [&](double X, double W, const TCHAR* Name, const TCHAR* Label, const TCHAR* Help, TFunction<void()> Run)
	{
		const bool bHot = Over(X, 482, W, 62);
		C.Box(X, 482, W, 62, bHot ? Snow : Cyan, 31);
		C.Box(X + 3, 485, W - 6, 56, bHot ? Violet : Ink, 28);
		C.Text(Label, X + W / 2, 513, 24, Snow, W - 24);
		C.Target(Name, X + W / 2, 513, W, 62, MoveTemp(Run));
		if (bHot && Grabbed < 0) Detail = Help;
	};
	Pill(24, 170, TEXT("Reset"), TEXT("RESET"), TEXT("Back to what the game worked out"), [this]
	{
		Tune = {};
		bTuneDirty = bTuneChanged = true;
		SaveTune();
	});
	if (Game->Cuts.size() >= 12 && FMath::Abs(Off) >= 5)
		Pill(976, 280, TEXT("Match my cuts"), TEXT("MATCH MY CUTS"), TEXT("Move blocks to where you have been cutting"), [this, Off]
		{
			Tune.Shift = FMath::Clamp(FMath::RoundToInt32((Tune.Shift * 1000 + Off) / 5), -40, 40) * .005;
			// Those were cut to the old timing, so start counting again.
			Game->Cuts.clear();
			bTuneDirty = bTuneChanged = true;
			SaveTune();
		});
	else C.Text(TEXT("B / Y   Close"), 1116, 513, 24, Lilac);
	C.Text(Detail, 584, 513, 25, Snow, 750);
	ConsolePanel->Show(C);
}

void ACrossfadePawn::DrawSearch()
{
	auto& C = Menu;
	const FLinearColor Glass(FColor(8, 7, 33, 248)), Rose(FColor(240, 152, 255));
	const bool bDetail = Results.IsValidIndex(Choice);
	C.Text(TEXT("Search ") + Music->Name(), 640, Brand ? -14 : 16, 29, Snow);
	auto Pill = [&](double X, double Y, double W, double H, const FString& Label, TFunction<void()> Run,
		bool bPrimary = false, const TCHAR* Icon = nullptr)
	{
		const bool Hot = C.Hover(X-W/2, Y-H/2, W, H);
		const auto Edge = Hot ? Snow : Cyan;
		if (Hot) C.Box(X-W/2-6,Y-H/2-6,W+12,H+12,Cyan.CopyWithNewOpacity(.2f),H/2+6);
		C.Box(X-W/2,Y-H/2,W,H,Edge,H/2);
		C.Box(X-W/2+3,Y-H/2+3,W-6,H-6,bPrimary ? Edge : Glass,H/2-3);
		if (Icon) C.Image(Orbit[Icon],X-W/2+H*.56,Y,H*.55,H*.55);
		C.Text(Label,X+(Icon ? H*.31 : 0),Y,bPrimary ? 43 : 28,bPrimary ? Ink : Snow,W-(Icon ? H*1.4 : 22));
		C.Target(Label,X,Y,W,H,MoveTemp(Run));
	};
	auto Duration = [](int32 Seconds) { return FString::Printf(TEXT("%d:%02d"), Seconds/60, Seconds%60); };
	if (bDetail)
	{
		const auto& Match = Results[Choice];
		C.Box(42,66,1196,436,Violet,184);
		C.Box(46,70,1188,428,Glass,180);
		Sleeve(Match,302,284,334,true);
		C.Text(bDownloading ? TEXT("SAVING TO QUEST") : TEXT("READY TO DOWNLOAD"),624,163,31,Cyan,510,0);
		C.Marquee(Match.Title,624,231,56,Snow,510,0);
		C.Text(ShortLabel(Match.Artist,38),624,296,34,Rose,380,0);
		if (Match.Seconds > 0) C.Text(Duration(Match.Seconds),1132,296,32,Snow,110,2);
		if (bDownloading)
		{
			const FString Bytes = Total > 0 ? FString::Printf(TEXT("%.2f / %.2f MB"),Received/1e6,Total/1e6)
				: FString::Printf(TEXT("%lld bytes"),Received);
			C.Text(Bytes,875,369,32,Snow,500);
			C.Box(624,402,500,14,Ink,7);
			if (Total > 0) C.Box(624,402,500*FMath::Clamp(double(Received)/Total,0.,1.),14,Cyan,7);
			Pill(640,597,270,83,TEXT("Cancel"),[this] { ToggleSearch(); });
		}
		else
		{
			Pill(870,396,498,102,TEXT("Save to Quest"),[this] { Download(); },true);
			// Download arrow and tray.
			C.Strokes.Add({{{678,374},{678,402}},Ink,5});
			C.Strokes.Add({{{666,391},{678,403},{690,391}},Ink,5});
			C.Strokes.Add({{{658,403},{658,414},{698,414},{698,403}},Ink,5});
			Pill(640,597,390,83,TEXT("Back to results"),[this] { Choice = INDEX_NONE; },false,TEXT("Back"));
		}
		C.Box(270,684,740,60,Glass,30);
		C.Text(TEXT("Only save music you have permission to download."),640,714,25,Snow,698);
		return;
	}

	Pill(233,70,188,72,TEXT("Back"),[this] { ToggleSearch(); },false,TEXT("Back"));
	C.Box(349,34,791,72,Cyan,36);
	C.Box(352,37,785,66,Glass,33);
	C.Box(377,52,29,29,Snow,15);
	C.Box(381,56,21,21,Glass,11);
	C.Strokes.Add({{{401,77},{414,90}},Snow,5});
	C.Text(SearchText.IsEmpty() ? TEXT("Song or artist") : SearchText.Right(32) + TEXT("|"),435,70,32,
		SearchText.IsEmpty() ? Lilac : Snow,607,0);
	if (!SearchText.IsEmpty())
	{
		C.Image(Orbit[TEXT("Cross")],1099,70,40,40,C.Hover(1064,36,70,68) ? Cyan : Snow);
		C.Target(TEXT("Clear query"),1099,70,70,68,[this] { EditQuery({}); });
	}
	const int32 Offset = SearchPageIndex * ResultSize;
	for (int32 I=0; I<ResultSize && Results.IsValidIndex(Offset+I); ++I)
	{
		const auto& Match = Results[Offset+I];
		const int32 X = 250 + 260*I;
		const bool Hot = !bWaiting && C.Hover(X-121,117,242,237);
		Sleeve(Match,X-21,206,Hot ? 170 : 160,Hot);
		if (Match.Seconds > 0)
		{
			C.Box(X-22,245,75,34,Glass,17);
			C.Text(Duration(Match.Seconds),X+15,262,22,Snow,68);
		}
		C.Box(X-119,294,238,60,Glass,22);
		C.Marquee(Match.Title,X,310,24,Hot ? Cyan : Snow,212);
		C.Text(ShortLabel(Match.Artist,23),X,338,21,Rose,212);
		if (!bWaiting) C.Target(Match.Title,X,235,242,236,[this,Index=Offset+I] { if (Results.IsValidIndex(Index)) Choice=Index; });
	}
	if (!Results.Num() && SearchError.IsEmpty())
	{
		C.Box(380,193,520,86,Glass,43);
		C.Text(bWaiting ? TEXT("Searching...") : SearchText.TrimStartAndEnd().IsEmpty() ?
			TEXT("Type to find music") : TEXT("No matches"),640,236,35,Lilac);
	}
	if (!SearchError.IsEmpty() || Results.Num())
	{
		const bool Error = !SearchError.IsEmpty();
		const double W = Error ? 1020 : 508;
		C.Box(640-W/2,362,W,44,Glass,22);
		C.Text(Error ? SearchError : bWaiting ? TEXT("Searching...") :
			FString::Printf(TEXT("Page %d    /    Select a song to save"),SearchPageIndex+1),640,384,24,Error ? Rose : Snow,W-28);
	}
	if (Offset && !bWaiting) OrbitButton(65,219,87,TEXT("Prev"),TEXT("<"),[this]
	{
		SearchPageIndex--; ClearCovers(); SearchError.Reset();
	});
	if (!bWaiting && (Offset+ResultSize < Results.Num() || !More.IsEmpty() || (!SearchError.IsEmpty() && Results.IsEmpty())))
	{
		if (Results.IsEmpty()) Pill(1000,236,188,72,TEXT("Retry"),[this] { SearchPage(); });
		else OrbitButton(1215,219,87,TEXT("Next"),TEXT(">"),[this]
		{
			if ((SearchPageIndex+1)*ResultSize < Results.Num()) { SearchPageIndex++; ClearCovers(); SearchError.Reset(); }
			else SearchPage();
		});
	}
	const FString Rows[] = { TEXT("1234567890"), TEXT("QWERTYUIOP"), TEXT("ASDFGHJKL"), TEXT("ZXCVBNM'-") };
	for (int32 Row=0; Row<4; ++Row)
		for (int32 I=0; I<Rows[Row].Len(); ++I)
		{
			const FString Key = Rows[Row].Mid(I,1);
			const int32 X = 640 - Rows[Row].Len()*53 + I*106 + 53, Y = 452+Row*73;
			const bool Hot = C.Hover(X-49,Y-33,98,66);
			if (Hot) C.Box(X-54,Y-38,108,76,Cyan.CopyWithNewOpacity(.25f),20);
			C.Box(X-49,Y-33,98,66,Hot ? Cyan : FLinearColor(FColor(122,126,227)),15);
			C.Box(X-46,Y-30,92,60,Hot ? FLinearColor(FColor(14,76,106)) : Ink,12);
			C.Text(Key,X,Y,33,Snow);
			C.Target(Key,X,Y,98,66,[this,Key] { EditQuery(SearchText+Key); });
		}
	Pill(273,750,218,68,TEXT("Clear"),[this] { EditQuery({}); });
	Pill(640,750,490,68,TEXT("Space"),[this] { EditQuery(SearchText+TEXT(" ")); });
	Pill(1007,750,218,68,TEXT("Erase"),[this] { EditQuery(SearchText.LeftChop(1)); });
}
