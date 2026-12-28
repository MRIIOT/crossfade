// Every song in one place: sorted, and grouped by artist or genre.
#include "CrossfadeGame.h"
#include "CrossfadeWords.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Internationalization/Regex.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeBrowse, Display, All);

namespace
{
constexpr int32 GroupRows = 7, SongRows = 6;
const FLinearColor Cyan(FColor(82, 244, 255)), Snow(FColor(246, 250, 255)), Lilac(FColor(190, 196, 241)), Rose(FColor(240, 152, 255));
const FLinearColor Ink(FColor(16, 17, 46)), Violet(FColor(126, 95, 241)), Glass(FColor(8, 7, 33, 248));
const TCHAR* Orders[] = { TEXT("Recent"), TEXT("Added"), TEXT("Title"), TEXT("Artist"), TEXT("Genre") };

FString InfoPath(const FString& File)
{
	return FPaths::ProjectSavedDir() / TEXT("Covers") / FMD5::HashAnsiString(*File) + TEXT(".info");
}

FString Cut(FString Text, const TCHAR* Pattern)
{
	for (int32 I = 0; I < 6; I++)
	{
		FRegexMatcher Match(FRegexPattern(Pattern, ERegexPatternFlags::CaseInsensitive), Text);
		if (!Match.FindNext()) break;
		Text = Text.Left(Match.GetMatchBeginning()) + TEXT(" ") + Text.Mid(Match.GetMatchEnding());
	}
	TArray<FString> Words;
	Text.ParseIntoArrayWS(Words);
	return FString::Join(Words, TEXT(" "));
}

/** Letters and digits only, to compare names that are written differently. */
FString Bare(const FString& Text)
{
	FString Out;
	for (const TCHAR Char : Text.ToLower()) if (FChar::IsAlnum(Char)) Out += Char;
	return Out;
}

/** The first of several artists, so that a duet is filed with the rest of someone's songs. */
FString Lead(const FString& Artist)
{
	if (Bare(Artist).StartsWith(TEXT("earthwind"))) return TEXT("Earth, Wind & Fire");
	FString Name = Cut(Artist, TEXT("(\\s*,\\s+(?!the\\b)|\\s+(feat\\.?|ft\\.?|featuring|vs\\.?|x)\\s+).*$"));
	Name = Cut(Name, TEXT("\\s+-\\s+Topic$"));
	// A channel may be called KarolGVEVO.
	if (Name.EndsWith(TEXT("VEVO"), ESearchCase::CaseSensitive))
	{
		Name.LeftChopInline(4);
		FString Spaced;
		for (int32 I = 0; I < Name.Len(); I++)
		{
			if (I && FChar::IsUpper(Name[I]) && Name[I - 1] != ' ') Spaced += TEXT(" ");
			Spaced += Name[I];
		}
		Name = Spaced;
	}
	return Name.TrimStartAndEnd();
}

/** Split "Artist - Song (Official Video) [id].m4a" into its artist, if it names one, and its song. */
void Read(const FString& File, FString& Artist, FString& Song)
{
	FString Name = Cut(FPaths::GetBaseFilename(File), TEXT("^YTSave\\.to_YouTube_Media_.{11}_|_\\d+_\\d+k$"));
	Name = Cut(Name, TEXT("\\s*\\[[^\\]]*\\]"));
	Name = Cut(Name, TEXT("\\s*\\([^)]*\\)"));
	Name = Name.Replace(TEXT("_"), TEXT(" ")).Replace(TEXT("\u2013"), TEXT("-"));
	Name = Cut(Name, TEXT("\\s+(lyrics?|lyric video|(official )?(music )?(audio|video|visualizer))$"));
	FString Left, Right;
	if (Name.Split(TEXT(" - "), &Left, &Right)) { Artist = Lead(Left); Song = Right.TrimStartAndEnd(); }
	else { Artist.Empty(); Song = Name; }
}

/** Shops divide some kinds of music finely. A few shelves are easier to browse. */
FString Shelf(const FString& Genre)
{
	const FString G = Genre.ToLower();
	auto Has = [&](std::initializer_list<const TCHAR*> Names) { for (const TCHAR* Name : Names) if (G.Contains(Name)) return true; return false; };
	if (G.IsEmpty()) return {};
	if (Has({ TEXT("latin"), TEXT("urbano"), TEXT("reggaeton"), TEXT("salsa"), TEXT("mexican"), TEXT("bachata") })) return TEXT("Latin");
	if (Has({ TEXT("hip-hop"), TEXT("hip hop"), TEXT("rap") })) return TEXT("Hip-Hop");
	if (Has({ TEXT("r&b"), TEXT("soul"), TEXT("funk") })) return TEXT("R&B & Soul");
	if (Has({ TEXT("dance"), TEXT("electronic"), TEXT("house"), TEXT("techno"), TEXT("dubstep"), TEXT("trance") })) return TEXT("Dance");
	if (Has({ TEXT("metal") })) return TEXT("Metal");
	if (Has({ TEXT("alternative"), TEXT("indie"), TEXT("punk"), TEXT("grunge") })) return TEXT("Alternative");
	if (Has({ TEXT("rock") })) return TEXT("Rock");
	if (Has({ TEXT("k-pop"), TEXT("j-pop") })) return Genre;
	if (Has({ TEXT("pop") })) return TEXT("Pop");
	if (Has({ TEXT("soundtrack") })) return TEXT("Soundtrack");
	return Genre;
}
}

const FCrossfadeSong& ACrossfadePawn::About(const FString& File)
{
	if (const FCrossfadeSong* Known = Shelves.Find(File)) return *Known;
	FCrossfadeSong Song;
	Read(File, Song.Artist, Song.Title);
	Song.Added = FCrossfadeAudio::AddedAt(File);
	TArray<FString> Lines;
	if (FFileHelper::LoadFileToStringArray(Lines, *InfoPath(File)) && Lines.Num() >= 3)
	{
		if (Song.Artist.IsEmpty()) Song.Artist = Lines[0];
		Song.Genre = Lines[1];
		Song.bAsked = Lines[2] == TEXT("1");
	}
	return Shelves.Add(File, MoveTemp(Song));
}

/** Keep what is known about a song next to its cover. */
void ACrossfadePawn::Remember(const FString& File)
{
	const FCrossfadeSong& Song = About(File);
	FFileHelper::SaveStringToFile(Song.Artist + TEXT("\n") + Song.Genre + TEXT("\n") + (Song.bAsked ? TEXT("1") : TEXT("0")) + TEXT("\n"), *InfoPath(File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	MenuKey.Empty();
}

void ACrossfadePawn::ForgetSong(const FString& File)
{
	Shelves.Remove(File);
	IFileManager::Get().Delete(*InfoPath(File), false, false, true);
}

/** The channel a song came from stands in for an artist its name doesn't give. */
void ACrossfadePawn::NameArtist(const FString& File, const FString& Channel)
{
	About(File);
	FCrossfadeSong& Song = Shelves[File];
	if (Song.Artist.IsEmpty()) Song.Artist = Lead(Channel);
	Remember(File);
}

/** Ask Apple's public song search what kind of music a song is, once for each song and a few seconds apart. */
void ACrossfadePawn::LearnGenres()
{
	const double Now = FPlatformTime::Seconds();
	if (Mode != EMode::Menu || GenreRequest.IsValid() || Now < NextGenre) return;
	NextGenre = Now + 4;
	const FString* Next = Songs.FindByPredicate([this](const FString& File) { return !About(File).bAsked; });
	if (!Next) { NextGenre = Now + 30; return; }
	const FString File = *Next;
	const FCrossfadeSong& Song = About(File);
	const FString Query = Cut(Song.Artist + TEXT(" ") + Song.Title, TEXT("\\s+(feat\\.?|ft\\.?)\\s+.*$")).Left(90);
	GenreRequest = FHttpModule::Get().CreateRequest();
	GenreRequest->SetURL(TEXT("https://itunes.apple.com/search?media=music&entity=song&limit=15&term=") + FGenericPlatformHttp::UrlEncode(Query));
	GenreRequest->SetVerb(TEXT("GET"));
	GenreRequest->SetTimeout(10);
	GenreRequest->OnProcessRequestComplete().BindWeakLambda(this, [this, File](FHttpRequestPtr, FHttpResponsePtr Response, bool bOK)
	{
		GenreRequest.Reset();
		TSharedPtr<FJsonObject> Reply;
		if (!bOK || !Response || Response->GetResponseCode() != 200 ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Reply) || !Reply)
		{
			// Offline, or asked too often. Try again later.
			NextGenre = FPlatformTime::Seconds() + 120;
			return;
		}
		if (!Songs.Contains(File)) return;
		About(File);
		FCrossfadeSong& Song = Shelves[File];
		const FString Title = Bare(Song.Title), Artist = Bare(Song.Artist);
		int32 Closest = 0;
		const TArray<TSharedPtr<FJsonValue>>* Found = nullptr;
		FString Who;
		if (Reply->TryGetArrayField(TEXT("results"), Found))
			for (const TSharedPtr<FJsonValue>& Each : *Found)
			{
				const TSharedPtr<FJsonObject>* Match = nullptr;
				FString Name, By, Genre;
				if (!Each->TryGetObject(Match) || !(*Match)->TryGetStringField(TEXT("trackName"), Name) || !(*Match)->TryGetStringField(TEXT("artistName"), By) || !(*Match)->TryGetStringField(TEXT("primaryGenreName"), Genre)) continue;
				Name = Bare(Cut(Name, TEXT("\\s*[\\[(].*$")));
				const FString Maker = Bare(By);
				const bool bSong = Name.Len() > 1 && Title.Contains(Name);
				// Without a known artist, the song's own name must mention the one that was found.
				const bool bArtist = Artist.Len() > 1 ? Maker.Contains(Artist) || Artist.Contains(Maker) : Maker.Len() > 2 && Title.Contains(Maker);
				// Another song by the same artist is a fair guess.
				const int32 Sure = bArtist ? bSong ? 2 : 1 : 0;
				if (Sure <= Closest) continue;
				Closest = Sure;
				Song.Genre = Shelf(Genre);
				Who = Lead(By);
			}
		if (Song.Artist.IsEmpty() && Closest) Song.Artist = Who;
		Song.bAsked = true;
		UE_LOG(LogCrossfadeBrowse, Display, TEXT("'%s' by '%s': %s"), *Song.Title, *Song.Artist, Closest ? *Song.Genre : TEXT("genre not found"));
		Remember(File);
		if (SortBy == 4) SortSongs();
	});
	GenreRequest->ProcessRequest();
}

/**
 * Ask LRCLIB, a free and open collection, for a song's timed lyrics. Asked once for each
 * song, starting with the chosen one. The song's own recording decides which version fits.
 */
void ACrossfadePawn::FindLyrics()
{
	const double Now = FPlatformTime::Seconds();
	if (!Models.UsesLyrics() || (Mode != EMode::Menu && Mode != EMode::Loading) || LyricRequest.IsValid() || Now < NextLyrics) return;
	NextLyrics = Now + 2;
	auto Wants = [this](const FString& File)
	{
		if (File.IsEmpty() || LyricsAsked.Contains(File)) return false;
		if (!FPaths::FileExists(FCrossfadeWords::FoundFile(File))) return true;
		LyricsAsked.Add(File);
		return false;
	};
	const FString* Next = Songs.Contains(Selected) && Wants(Selected) ? &Selected : Songs.FindByPredicate(Wants);
	if (!Next) { NextLyrics = Now + 5; return; }
	const FString File = *Next;
	const FCrossfadeSong& Song = About(File);
	const FString Title = Cut(Song.Title, TEXT("\\s+(feat\\.?|ft\\.?)\\s+.*$")).Left(90);
	// The first question names the song exactly. The second is looser, for names with something added.
	const FString* First = LyricsSoFar.Find(File);
	const bool bLoose = First || Song.Artist.IsEmpty();
	TArray<FString> Parts;
	Title.ParseIntoArrayWS(Parts);
	if (Parts.Num() > 4) Parts.SetNum(4);
	auto Safe = [](const FString& Text) { return FGenericPlatformHttp::UrlEncode(Text); };
	LyricRequest = FHttpModule::Get().CreateRequest();
	LyricRequest->SetURL(TEXT("https://lrclib.net/api/search?") + (bLoose ? TEXT("q=") + Safe((Song.Artist + TEXT(" ") + FString::Join(Parts, TEXT(" "))).TrimStart()) : TEXT("track_name=") + Safe(Title) + TEXT("&artist_name=") + Safe(Song.Artist)));
	LyricRequest->SetVerb(TEXT("GET"));
	LyricRequest->SetHeader(TEXT("User-Agent"), TEXT("CROSSFADE"));
	LyricRequest->SetTimeout(20);
	LyricRequest->OnProcessRequestComplete().BindWeakLambda(this, [this, File, Title, bLoose](FHttpRequestPtr, FHttpResponsePtr Response, bool bOK)
	{
		LyricRequest.Reset();
		TArray<TSharedPtr<FJsonValue>> Reply;
		if (!bOK || !Response || Response->GetResponseCode() != 200 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Reply))
		{
			// Offline, or asked too often. Try again later.
			NextLyrics = FPlatformTime::Seconds() + 60;
			return;
		}
		if (!Songs.Contains(File)) return;
		FString& Kept = LyricsSoFar.FindOrAdd(File);
		const FString Ours = Bare(Title);
		for (const TSharedPtr<FJsonValue>& Each : Reply)
		{
			const TSharedPtr<FJsonObject>* Match = nullptr;
			FString Name, Text;
			double Length = 0;
			if (!Each->TryGetObject(Match) || !(*Match)->TryGetStringField(TEXT("trackName"), Name) || !(*Match)->TryGetStringField(TEXT("syncedLyrics"), Text) || !(*Match)->TryGetNumberField(TEXT("duration"), Length)) continue;
			const FString Theirs = Bare(Cut(Name, TEXT("\\s*[\\[(].*$")));
			if (Theirs.Len() < 2 || !(Ours.Contains(Theirs) || Theirs.Contains(Ours)) || Text.Len() > 40000 || Kept.Contains(Text)) continue;
			Kept += FString::Printf(TEXT("# %.1f\n%s\n"), Length, *Text.Replace(TEXT("\r"), TEXT("")));
		}
		if (!bLoose) return;
		UE_LOG(LogCrossfadeBrowse, Display, TEXT("Lyrics for '%s': %d letters"), *Title, Kept.Len());
		FFileHelper::SaveStringToFile(Kept, *FCrossfadeWords::FoundFile(File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		LyricsSoFar.Remove(File);
		LyricsAsked.Add(File);
	});
	LyricRequest->ProcessRequest();
}

/** Put the songs in the chosen order. */
void ACrossfadePawn::SortSongs()
{
	for (const FString& File : Songs) About(File);
	auto Name = [this](const FString& File) { return Shelves[File].Title; };
	auto Group = [this](const FString& File) { const FCrossfadeSong& S = Shelves[File]; return SortBy == 3 ? S.Artist : S.Genre; };
	if (SortBy)
		Songs.StableSort([&](const FString& A, const FString& B)
		{
			if (SortBy == 1) return Shelves[A].Added > Shelves[B].Added;
			if (SortBy > 2)
			{
				const FString Ga = Group(A), Gb = Group(B);
				// Songs that nothing is known about come last.
				if (Ga.IsEmpty() != Gb.IsEmpty()) return Gb.IsEmpty();
				if (const int32 Way = Ga.Compare(Gb, ESearchCase::IgnoreCase)) return Way < 0;
			}
			return Name(A).Compare(Name(B), ESearchCase::IgnoreCase) < 0;
		});
	MenuKey.Empty();
}

void ACrossfadePawn::OpenBrowser(bool bOpen)
{
	bBrowsing = bOpen;
	bDeleting = false;
	BrowsePage = GroupPage = 0;
	Shelved.Empty();
	Menu.Buttons.Reset();
	ClearCovers();
	MenuKey.Empty();
	if (bOpen) return;
	// Come back to the chosen song.
	const int32 At = Songs.Find(Selected);
	FirstSong = FMath::Clamp(At - 2, 0, FMath::Max(0, Songs.Num() - 6));
}

/** The songs on show, after choosing an artist or a genre. */
TArray<FString> ACrossfadePawn::Browsed()
{
	if (SortBy < 3 || Shelved.IsEmpty()) return Songs;
	return Songs.FilterByPredicate([this](const FString& File)
	{
		const FCrossfadeSong& Song = About(File);
		const FString& Group = SortBy == 3 ? Song.Artist : Song.Genre;
		return (Group.IsEmpty() ? TEXT("Unknown") : *Group) == Shelved;
	});
}

void ACrossfadePawn::TurnPage(int32 Way)
{
	const bool bGroups = SortBy >= 3;
	const int32 Last = (Browsed().Num() - 1) / (bGroups ? SongRows : 2 * SongRows);
	const int32 Next = FMath::Clamp(BrowsePage + Way, 0, FMath::Max(0, Last));
	if (Next == BrowsePage) return;
	BrowsePage = Next;
	ClearCovers();
	MenuKey.Empty();
}

void ACrossfadePawn::DrawBrowser()
{
	auto& C = Menu;
	const bool bGroups = SortBy >= 3;
	C.Box(28, 116, 1224, 660, Glass, 44);
	OrbitButton(78, 58, 84, TEXT("Close songs"), TEXT("Back"), [this] { OpenBrowser(false); });
	for (int32 I = 0; I < UE_ARRAY_COUNT(Orders); I++)
	{
		const double X = 250 + 216 * I;
		const bool bOn = SortBy == I, bHover = C.Hover(X - 102, 24, 204, 68);
		C.Box(X - 102, 24, 204, 68, bHover ? Snow : bOn ? Cyan : Violet, 34);
		C.Box(X - 99, 27, 198, 62, bOn ? Cyan : Glass, 31);
		C.Text(Orders[I], X, 58, 30, bOn ? Ink : Snow);
		C.Target(FString::Printf(TEXT("Sort by %s"), Orders[I]), X, 58, 204, 68, [this, I]
		{
			SortBy = I;
			BrowsePage = GroupPage = 0;
			Shelved.Empty();
			SavePrefs();
			RefreshLibrary();
		});
	}

	double Left = 52, Wide = 584;
	if (bGroups)
	{
		// Every artist or genre, with how many songs it has.
		TArray<TPair<FString, int32>> Groups = { { FString(), Songs.Num() } };
		for (const FString& File : Songs)
		{
			const FCrossfadeSong& Song = About(File);
			const FString Name = SortBy == 3 ? Song.Artist : Song.Genre;
			const FString Shown = Name.IsEmpty() ? FString(TEXT("Unknown")) : Name;
			if (auto* Known = Groups.FindByPredicate([&](const TPair<FString, int32>& G) { return G.Key == Shown; })) Known->Value++;
			else Groups.Add({ Shown, 1 });
		}
		const int32 Pages = (Groups.Num() + GroupRows - 1) / GroupRows;
		GroupPage = FMath::Clamp(GroupPage, 0, Pages - 1);
		for (int32 I = 0; I < GroupRows && GroupPage * GroupRows + I < Groups.Num(); I++)
		{
			const TPair<FString, int32> Each = Groups[GroupPage * GroupRows + I];
			const double Y = 174 + 78 * I;
			const bool bOn = Each.Key == Shelved, bHover = C.Hover(52, Y - 35, 360, 70);
			C.Box(52, Y - 35, 360, 70, bOn ? Violet : bHover ? FLinearColor(FColor(52, 48, 110)) : Ink, 22);
			C.Marquee(Each.Key.IsEmpty() ? FString(SortBy == 3 ? TEXT("All artists") : TEXT("All genres")) : Each.Key, 76, Y, 28, Snow, 262, 0);
			C.Text(FString::FromInt(Each.Value), 394, Y, 25, bOn ? Snow : Lilac, 50, 2);
			C.Target(TEXT("Group ") + Each.Key, 232, Y, 360, 70, [this, Key = Each.Key] { Shelved = Key; BrowsePage = 0; ClearCovers(); });
		}
		if (Pages > 1)
		{
			OrbitButton(152, 731, 66, TEXT("Earlier groups"), TEXT("<"), GroupPage ? TFunction<void()>([this] { GroupPage--; }) : nullptr);
			C.Text(FString::Printf(TEXT("%d / %d"), GroupPage + 1, Pages), 232, 731, 25, Snow);
			OrbitButton(312, 731, 66, TEXT("Later groups"), TEXT(">"), GroupPage + 1 < Pages ? TFunction<void()>([this] { GroupPage++; }) : nullptr);
		}
		C.Box(431, 146, 3, 600, Violet, 1);
		Left = 454;
		Wide = 774;
	}

	const TArray<FString> Shown = Browsed();
	const int32 Columns = bGroups ? 1 : 2, Size = Columns * SongRows, Pages = FMath::Max(1, (Shown.Num() + Size - 1) / Size);
	BrowsePage = FMath::Clamp(BrowsePage, 0, Pages - 1);
	for (int32 I = 0; I < Size && BrowsePage * Size + I < Shown.Num(); I++)
	{
		const FString File = Shown[BrowsePage * Size + I];
		const FCrossfadeSong Song = About(File);
		const double X = Left + I / SongRows * (Wide + 8), Y = 180 + 90 * (I % SongRows);
		const bool bOn = File == Selected, bHover = C.Hover(X, Y - 41, Wide, 82);
		C.Box(X, Y - 41, Wide, 82, bOn || bHover ? Cyan : Ink, 24);
		if (bOn || bHover) C.Box(X + 3, Y - 38, Wide - 6, 76, bHover ? FLinearColor(FColor(28, 44, 92)) : Ink, 21);
		Record(X + 48, Y, 76, File, false, false);
		C.Marquee(Song.Title, X + 100, Y - 15, 29, bOn || bHover ? Cyan : Snow, Wide - 124, 0);
		FString Under = Song.Artist.IsEmpty() ? FString(TEXT("Unknown artist")) : Song.Artist;
		if (!Song.Genre.IsEmpty()) Under += TEXT("   /   ") + Song.Genre;
		if (SortBy == 1 && Song.Added > 0)
		{
			const TCHAR* Months[] = { TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"), TEXT("Jul"), TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec") };
			const FDateTime Day = FDateTime::FromUnixTimestamp(Song.Added);
			Under += FString::Printf(TEXT("   /   %s %d, %d"), Months[Day.GetMonth() - 1], Day.GetDay(), Day.GetYear());
		}
		C.Marquee(Under, X + 100, Y + 20, 23, Rose, Wide - 124, 0);
		C.Target(TEXT("Song ") + Song.Title, X + Wide / 2, Y, Wide, 82, [this, File] { Select(File); OpenBrowser(false); });
	}
	const double Middle = Left + (bGroups ? Wide / 2 : Wide + 4);
	if (Pages > 1)
	{
		OrbitButton(Middle - 130, 731, 66, TEXT("Page back"), TEXT("<"), BrowsePage ? TFunction<void()>([this] { TurnPage(-1); }) : nullptr);
		OrbitButton(Middle + 130, 731, 66, TEXT("Page on"), TEXT(">"), BrowsePage + 1 < Pages ? TFunction<void()>([this] { TurnPage(1); }) : nullptr);
	}
	C.Text(Pages > 1 ? FString::Printf(TEXT("Page %d / %d"), BrowsePage + 1, Pages) : FString::Printf(TEXT("%d %s"), Shown.Num(), Shown.Num() == 1 ? TEXT("song") : TEXT("songs")), Middle, 731, 25, Snow);
}
