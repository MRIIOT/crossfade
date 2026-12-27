#include "JiggaGame.h"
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

namespace
{
constexpr int32 LibrarySize = 12, ResultSize = 4;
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

void AJiggaPawn::RefreshLibrary(const FString& NewFile)
{
	TArray<FString> Files = FJiggaAudio::FindSongs();
	Pinned.Empty();
	for (const FString& File : Files)
	{
		if (!FPaths::GetBaseFilename(File).EndsWith(TEXT("]")) &&
			FJiggaAudio::TitleOf(File).Equals(TEXT("Can I Get A"), ESearchCase::IgnoreCase))
		{
			Pinned = File;
			break;
		}
	}

	// Keep the source's returned filenames in save order across restarts.
	TArray<FString> Order;
	GConfig->GetArray(TEXT("Jigga"), TEXT("Downloads"), Order, GGameUserSettingsIni);
	Order.RemoveAll([&](const FString& File) { return !Files.Contains(File) || File == Pinned; });
	if (!NewFile.IsEmpty() && Files.Contains(NewFile) && NewFile != Pinned)
	{
		Order.Remove(NewFile);
		Order.Insert(NewFile, 0);
	}
	// Recover earlier downloads made before the menu kept its own index.
	for (const FString& File : Files)
	{
		const FString Base = FPaths::GetBaseFilename(File);
		if (Base.EndsWith(TEXT("]")) && Base.Contains(TEXT(" ["))) Order.AddUnique(File);
	}
	GConfig->SetArray(TEXT("Jigga"), TEXT("Downloads"), Order, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	Songs = MoveTemp(Order);
	if (!Pinned.IsEmpty()) Songs.Insert(Pinned, 0);
#if !PLATFORM_ANDROID
	// The desktop test harness uses local WAV fixtures.
	for (const FString& File : Files) Songs.AddUnique(File);
#endif
	ClearCovers();
}

void AJiggaPawn::DeleteSong()
{
	bDeleting = false;
	if (Pending.IsValid() || Selected == Pinned || !Songs.Contains(Selected) ||
		Selected != FPaths::GetCleanFilename(Selected)) return;
	Audio->Preview();
	const FString Path = FJiggaAudio::MusicFolder() / Selected;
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
	IFileManager::Get().Delete(*(ArtPath(Selected) + TEXT(".url")));
	Home();
}

void AJiggaPawn::ToggleSearch()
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

void AJiggaPawn::EditQuery(FString Value)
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

void AJiggaPawn::SearchPage()
{
	SearchAt = 0;
	bWaiting = true;
	SearchError.Reset();
	const int32 Offset = Results.Num();
	Music->Search(SearchText.TrimStartAndEnd(), More, [this, Offset](FJiggaPage Matches, FString Error)
	{
		MenuKey.Empty();
		Menu.Buttons.Reset();
		bWaiting = false;
		SearchError = MoveTemp(Error);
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

void AJiggaPawn::Download()
{
	if (!Results.IsValidIndex(Choice) || bDownloading) return;
	const FJiggaResult Match = Results[Choice];
	Received = Total = 0;
	bDownloading = true;
	SearchError.Reset();
	Music->Fetch(Match.Id, [this](int64 Bytes, int64 Size) { Received = Bytes; Total = Size; },
		[this, Url = Match.Thumb](FString File, FString Error)
		{
			bDownloading = false;
			Choice = INDEX_NONE;
			SearchError = MoveTemp(Error);
			MenuKey.Empty();
			if (!SearchError.IsEmpty()) return;
			if (!Url.IsEmpty())
			{
				FFileHelper::SaveStringToFile(Url, *(ArtPath(File) + TEXT(".url")));
				if (const auto* Data = CoverBytes.Find(Url)) FFileHelper::SaveArrayToFile(*Data, *ArtPath(File));
			}
			Selected.Empty(); // Do not restart the previous preview on the way out.
			ToggleSearch();
			RefreshLibrary(File);
			Page = (Songs.Find(File) + 1) / LibrarySize;
			Select(File);
		});
}

void AJiggaPawn::ClearCovers()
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

UTexture2D* AJiggaPawn::Cover(const FString& Url, const FString& File)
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

void AJiggaPawn::Tile(double X, double Y, double W, double H, const FString& Title, const FString& Subtitle,
	UTexture2D* Art, bool bActive, TFunction<void()> Action)
{
	const bool bHover = Action && Menu.Hover(X, Y, W, H);
	const double CX = X + W / 2, CY = Y + (H - 56) / 2;
	Menu.Box(X, Y, W, H, bHover ? Snow : bActive ? Cyan : FLinearColor(FColor(71, 78, 133)), 16);
	Menu.Box(X + 3, Y + 3, W - 6, H - 6, bHover ? FLinearColor(FColor(56, 54, 113)) : Ink, 13);
	if (Art)
	{
		const double Scale = FMath::Min((W - 16) / Art->GetSizeX(), (H - 70) / Art->GetSizeY());
		const FVector2D Size(Scale * Art->GetSizeX(), Scale * Art->GetSizeY());
		Menu.Items.Add({ false, FVector2D(CX, CY) - Size / 2, Size, {}, 0, Snow, 0, 0, Art });
	}
	else
	{
		const uint32 Seed = GetTypeHash(Title);
		const double Spacing = (W - 44) / 27;
		for (int32 I = -13; I <= 13; I++)
		{
			const double Height = 10 + 0.65 * (H - 80) * FMath::Abs(FMath::Cos(I * 0.47 + Seed % 17) * FMath::Sin(I * 1.7 + Seed % 11));
			Menu.Box(CX + I * Spacing - 2, CY - Height / 2, 5, Height, FLinearColor::LerpUsingHSV(Violet, Cyan, (I + 13) / 26.f), 2);
		}
	}
	Menu.Text(ShortLabel(Title, 24), CX, Y + H - 44, W > 350 ? 33 : 25, Snow, W - 20);
	Menu.Text(ShortLabel(Subtitle, 26), CX, Y + H - 19, 19, bActive ? Cyan : Lilac, W - 18);
	if (Action) Menu.Buttons.Add({ Title, FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), MoveTemp(Action) });
}

void AJiggaPawn::DrawLibrary()
{
	auto& C = Menu;
	const TCHAR* Difficulties[] = { TEXT("Easy"), TEXT("Normal"), TEXT("Hard") };
	const TCHAR* Hands[] = { TEXT("Left"), TEXT("Right"), TEXT("Both") };
	auto Cycle = [&](int32 X, const FString& Label, const FString& Value, TFunction<void()> Advance)
	{
		const bool bHover = C.Hover(X, 290, 150, 186);
		const bool bSabers = Label == TEXT("SABERS");
		C.Box(X, 290, 150, 186, bHover ? Snow : bSabers ? Cyan : FLinearColor(FColor(255, 146, 52)), 72);
		C.Box(X + 3, 293, 144, 180, bHover ? FLinearColor(FColor(50, 40, 104)) : Ink, 69);
		C.Badges.Add({ FVector2f(X + 75, 351), bSabers ? Setup : Level, bSabers, bHover });
		C.Text(Value, X + 75, 408, 31, Snow, 134);
		C.Text(Label, X + 75, 438, 18, Lilac, 110);
		C.Buttons.Add({ Label, FBox2D(FVector2D(X, 290), FVector2D(X + 150, 476)), MoveTemp(Advance) });
	};
	Cycle(10, TEXT("DIFFICULTY"), Difficulties[Level], [this] { Level = (Level + 1) % 3; SavePrefs(); });
	Cycle(1120, TEXT("SABERS"), Hands[Setup], [this] { Setup = (Setup + 1) % 3; SavePrefs(); });

	const int32 Pages = FMath::DivideAndRoundUp(Songs.Num() + 1, LibrarySize);
	for (int32 I = 0; I < LibrarySize; I++)
	{
		// The first grid slot opens search and never refers to a song.
		const int32 Index = Page * LibrarySize + I - 1;
		const int32 X = 172 + I % 4 * 236, Y = 155 + I / 4 * 162;
		constexpr int32 Width = 228, Height = 153;
		if (Index < 0)
		{
			C.Button(X, Y, Width, Height, TEXT("+ Add Music"), 28, true, [this] { ToggleSearch(); });
			continue;
		}
		if (!Songs.IsValidIndex(Index)) break;
		const FString File = Songs[Index];
		const bool bActive = File == Selected;
		Tile(X, Y, Width, Height, FJiggaAudio::TitleOf(File), File == Pinned ? TEXT("PINNED") : TEXT("ON QUEST"),
			Cover({}, File), bActive, [this, File] { bDeleting = false; Select(File); });
	}
	if (Pages > 1)
	{
		C.Text(FString::Printf(TEXT("%d / %d"), Page + 1, Pages), 85, 590, 26, Snow);
		if (Page > 0) C.Button(10, 657, 150, 82, TEXT("<"), 40, false, [this] { Page--; ClearCovers(); bDeleting = false; });
		if (Page + 1 < Pages) C.Button(1120, 657, 150, 82, TEXT(">"), 40, false, [this] { Page++; ClearCovers(); bDeleting = false; });
	}
}

void AJiggaPawn::DrawSearch()
{
	auto& C = Menu;
	C.Button(34, 24, 162, 72, TEXT("Back"), 29, false, [this]
	{
		if (Choice != INDEX_NONE && !bDownloading) Choice = INDEX_NONE;
		else ToggleSearch();
	});
	C.Text(TEXT("Search ") + Music->Name(), 222, 60, 32, Cyan, 310, 0);
	if (Results.IsValidIndex(Choice))
	{
		const auto& Match = Results[Choice];
		Tile(416, 126, 448, 292, Match.Title, Match.Artist, Cover(Match.Thumb, {}), true, {});
		C.Text(ShortLabel(Match.Title, 80), 640, 472, 34, Snow, 1140);
		if (bDownloading)
		{
			const FString Status = Total > 0 ? FString::Printf(TEXT("%.2f / %.2f MB"), Received / 1e6, Total / 1e6)
				: FString::Printf(TEXT("%lld bytes"), Received);
			C.Text(TEXT("Saving to Quest    ") + Status, 640, 558, 35, Cyan);
			C.Box(220, 610, 840, 10, Ink, 5);
			if (Total > 0) C.Box(220, 610, 840 * FMath::Clamp(double(Received) / Total, 0., 1.), 10, Cyan, 5);
			C.Button(480, 659, 320, 82, TEXT("Cancel"), 32, false, [this] { ToggleSearch(); });
		}
		else
		{
			C.Text(TEXT("Only save music you have permission to download."), 640, 550, 26, Lilac);
			C.Button(425, 610, 430, 94, TEXT("Save to Quest"), 36, true, [this] { Download(); });
		}
		return;
	}

	C.Box(550, 24, 696, 72, Ink, 14);
	C.Text(SearchText.IsEmpty() ? TEXT("Song or artist") : SearchText.Right(32) + TEXT("|"), 574, 60, 31,
		SearchText.IsEmpty() ? Lilac : Snow, 648, 0);
	const int32 Offset = SearchPageIndex * ResultSize;
	for (int32 I = 0; I < ResultSize && Results.IsValidIndex(Offset + I); I++)
	{
		const auto& Match = Results[Offset + I];
		FString Detail = Match.Artist;
		if (Match.Seconds > 0) Detail = FString::Printf(TEXT("%d:%02d   "), Match.Seconds / 60, Match.Seconds % 60) + Detail;
		Tile(34 + I * 306, 111, 294, 206, Match.Title, Detail, Cover(Match.Thumb, {}), false,
			[this, Index = Offset + I] { if (!bWaiting && Results.IsValidIndex(Index)) Choice = Index; });
	}
	if (!Results.Num() && SearchError.IsEmpty())
		C.Text(bWaiting ? TEXT("Searching...") : SearchText.TrimStartAndEnd().IsEmpty() ?
			TEXT("Type to find music") : TEXT("No matches"), 640, 210, 38, Lilac);
	if (!SearchError.IsEmpty()) C.Text(SearchError, 640, 358, 26, Snow, 804);
	else if (Results.Num()) C.Text(bWaiting ? TEXT("Searching...") :
		FString::Printf(TEXT("Page %d    /    Select a song to save"), SearchPageIndex + 1), 640, 358, 25, Lilac);
	if (Offset && !bWaiting) C.Button(34, 325, 176, 64, TEXT("Prev"), 26, false, [this]
	{
		SearchPageIndex--; ClearCovers(); SearchError.Reset();
	});
	if (!bWaiting && (Offset + ResultSize < Results.Num() || !More.IsEmpty() || (!SearchError.IsEmpty() && Results.IsEmpty())))
		C.Button(1070, 325, 176, 64, Results.IsEmpty() ? TEXT("Retry") : TEXT("Next"), 26, false, [this]
		{
			if ((SearchPageIndex + 1) * ResultSize < Results.Num()) { SearchPageIndex++; ClearCovers(); SearchError.Reset(); }
			else SearchPage();
		});

	const FString Rows[] = { TEXT("1234567890"), TEXT("QWERTYUIOP"), TEXT("ASDFGHJKL"), TEXT("ZXCVBNM'-") };
	for (int32 Row = 0; Row < 4; Row++)
		for (int32 I = 0; I < Rows[Row].Len(); I++)
		{
			const FString Key = Rows[Row].Mid(I, 1);
			C.Button(644 - Rows[Row].Len() * 55 + I * 110, 400 + Row * 76, 102, 68, Key, 32, false,
				[this, Key] { EditQuery(SearchText + Key); });
		}
	C.Button(149, 704, 220, 70, TEXT("Clear"), 28, false, [this] { EditQuery({}); });
	C.Button(379, 704, 522, 70, TEXT("Space"), 28, false, [this] { EditQuery(SearchText + TEXT(" ")); });
	C.Button(911, 704, 220, 70, TEXT("Erase"), 28, false, [this] { EditQuery(SearchText.LeftChop(1)); });
}
