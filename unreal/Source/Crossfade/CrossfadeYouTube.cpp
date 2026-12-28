#include "CrossfadeYouTube.h"
#include "CrossfadeAudio.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeYouTube, Log, All);

namespace
{
// YouTube answers a bare client with "Sign in to confirm you're not a bot". One
// with a visitor ID sees what a signed-out browser does, with unscrambled streams.
const TCHAR* Agent = TEXT("Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15");
const TCHAR* Api = TEXT("https://www.youtube.com/youtubei/v1/");
// YouTube refuses the streams of some sessions with a 403, picked at random and in spells that
// last minutes. A new session gets a new chance, so a fetch keeps starting over until one is served.
constexpr int32 RefusalLimit = 4;

#if !UE_BUILD_SHIPPING
/** Development only: how many stream addresses to ruin, to watch a fetch start over. -CrossfadeRefuse=N, or refuse.txt beside the Music folder on a headset. */
int32 Spoiled()
{
	FString Count;
	FParse::Value(FCommandLine::Get(), TEXT("CrossfadeRefuse="), Count);
#if PLATFORM_ANDROID
	FFileHelper::LoadFileToString(Count, *(FCrossfadeAudio::MusicFolder() / TEXT("../refuse.txt")));
#endif
	return FCString::Atoi(*Count.TrimStartAndEnd());
}
#endif

/** Each call names the client it comes from. This one gets audio without a scramble. */
TSharedRef<FJsonObject> Context()
{
	TSharedRef<FJsonObject> Machine = MakeShared<FJsonObject>();
	Machine->SetStringField(TEXT("clientName"), TEXT("VISIONOS"));
	Machine->SetStringField(TEXT("clientVersion"), TEXT("1.02"));
	Machine->SetStringField(TEXT("deviceMake"), TEXT("Apple"));
	Machine->SetStringField(TEXT("deviceModel"), TEXT("RealityDevice17,1"));
	Machine->SetStringField(TEXT("userAgent"), Agent);
	Machine->SetStringField(TEXT("osName"), TEXT("visionOS"));
	Machine->SetStringField(TEXT("osVersion"), TEXT("26.5.23O471"));
	Machine->SetStringField(TEXT("hl"), TEXT("en"));
	Machine->SetStringField(TEXT("timeZone"), TEXT("UTC"));
	Machine->SetNumberField(TEXT("utcOffsetMinutes"), 0);
	TSharedRef<FJsonObject> Context = MakeShared<FJsonObject>();
	Context->SetObjectField(TEXT("client"), Machine);
	return Context;
}

const FJsonObject* AsObject(const FJsonValue& Value) { return Value.Type == EJson::Object ? Value.AsObject().Get() : nullptr; }
const FJsonObject* Inside(const FJsonObject& Parent, const TCHAR* Field)
{
	const TSharedPtr<FJsonObject>* Found;
	return Parent.TryGetObjectField(Field, Found) ? Found->Get() : nullptr;
}
const TArray<TSharedPtr<FJsonValue>>* List(const FJsonObject& Parent, const TCHAR* Field)
{
	const TArray<TSharedPtr<FJsonValue>>* Found;
	return Parent.TryGetArrayField(Field, Found) ? Found : nullptr;
}

/** YouTube writes a label as a list of runs or as one string. */
FString Label(const FJsonObject& Parent, const TCHAR* Field)
{
	const FJsonObject* Text = Inside(Parent, Field);
	if (!Text) return FString();
	if (const auto* Runs = List(*Text, TEXT("runs")))
	{
		FString Joined;
		for (const TSharedPtr<FJsonValue>& Run : *Runs)
			if (const FJsonObject* Words = AsObject(*Run)) Joined += Words->GetStringField(TEXT("text"));
		return Joined;
	}
	return Text->GetStringField(TEXT("simpleText"));
}

/** Counts arrive as numbers, or sometimes as digits in quotes. */
double Count(const FJsonObject& Parent, const TCHAR* Field)
{
	double Number;
	FString Digits;
	return Parent.TryGetNumberField(Field, Number) ? Number : Parent.TryGetStringField(Field, Digits) ? FCString::Atod(*Digits) : 0;
}

/** "1:02:03" in seconds. Anything else counts as nothing. */
int32 Seconds(FString Length)
{
	int32 Total = 0;
	TArray<FString> Parts;
	Length.ParseIntoArray(Parts, TEXT(":"), false);
	for (const FString& Part : Parts) Total = Total * 60 + FMath::Max(0, FCString::Atoi(*Part));
	return Total;
}

FString Size(int64 Bytes)
{
	return Bytes >= 1000000 ? FString::Printf(TEXT("%.1f MB"), Bytes / 1e6) : FString::Printf(TEXT("%lld KB"), Bytes >> 10);
}

/** A name that Windows and Android both take, ending in the id so the folder and TitleOf can find it again. */
FString FileName(FString Title, const FString& Id, const FString& Extension)
{
	for (TCHAR& Char : Title)
		if (Char < 0x20 || Char == '<' || Char == '>' || Char == ':' || Char == '"' || Char == '/' || Char == '\\' || Char == '|' || Char == '?' || Char == '*') Char = ' ';
	TArray<FString> Words;
	Title.ParseIntoArrayWS(Words);
	Title = FString::Join(Words, TEXT(" ")).Left(80);
	// Long titles drop their last word rather than half of it.
	if (Title.Len() == 80)
		if (const int32 Space = Title.Find(TEXT(" "), ESearchCase::CaseSensitive, ESearchDir::FromEnd); Space > 40) Title.LeftChopInline(80 - Space);
	Title.TrimEndInline();
	return (Title.IsEmpty() ? Id : Title) + TEXT(" [") + Id + TEXT("]") + Extension;
}

/** The widest cover no more than 640 pixels across from a list of sizes, or the largest when they are all wider: sharp on a menu row, and no heavier than it need be. */
FString Thumb(const TArray<TSharedPtr<FJsonValue>>* Sizes)
{
	FString Best, Largest;
	int32 BestWidth = 0, LargestWidth = 0;
	if (Sizes)
		for (const TSharedPtr<FJsonValue>& Size : *Sizes)
		{
			const FJsonObject* Source = AsObject(*Size);
			if (!Source) continue;
			const FString Url = Source->GetStringField(TEXT("url"));
			const int32 Width = int32(Count(*Source, TEXT("width")));
			if (Url.IsEmpty()) continue;
			if (Width > LargestWidth) { Largest = Url; LargestWidth = Width; }
			if (Width >= BestWidth && Width <= 640) { Best = Url; BestWidth = Width; }
		}
	return Best.IsEmpty() ? Largest : Best;
}

bool Read(const FJsonObject& Video, FCrossfadeResult& Result)
{
	Result.Id = Video.GetStringField(TEXT("videoId"));
	Result.Title = Label(Video, TEXT("title"));
	Result.Seconds = Seconds(Label(Video, TEXT("lengthText")));
	Result.Artist = Label(Video, TEXT("shortBylineText"));
	if (Result.Artist.IsEmpty()) Result.Artist = Label(Video, TEXT("ownerText"));
	if (const FJsonObject* Image = Inside(Video, TEXT("thumbnail"))) Result.Thumb = Thumb(List(*Image, TEXT("thumbnails")));
	return Result.Id.Len() == 11 && !Result.Title.IsEmpty();
}

/** The same video in YouTube's newer listings, which stack its facts as rows of text. */
bool ReadLockup(const FJsonObject& Lockup, FCrossfadeResult& Result)
{
	FString Kind;
	if (Lockup.TryGetStringField(TEXT("contentType"), Kind) && !Kind.Contains(TEXT("VIDEO"))) return false; // Playlists, albums and podcasts
	Result.Id = Lockup.GetStringField(TEXT("contentId"));
	const FJsonObject* Meta = Inside(Lockup, TEXT("metadata"));
	Meta = Meta ? Inside(*Meta, TEXT("lockupMetadataViewModel")) : nullptr;
	if (!Meta) return false;
	if (const FJsonObject* Heading = Inside(*Meta, TEXT("title"))) Result.Title = Heading->GetStringField(TEXT("content"));
	TArray<FString> Lines;
	const auto Take = [&](const FJsonObject& Row) {
		for (const TCHAR* Part : { TEXT("parts"), TEXT("metadataParts") })
			if (const auto* Bits = List(Row, Part))
				for (const TSharedPtr<FJsonValue>& Bit : *Bits)
					if (const FJsonObject* Text = AsObject(*Bit) ? Inside(*AsObject(*Bit), TEXT("text")) : nullptr)
						if (FString Line = Text->GetStringField(TEXT("content")); !Line.IsEmpty()) Lines.Add(Line);
	};
	const FJsonObject* Content = Inside(*Meta, TEXT("contentMetadataViewModel"));
	for (const FJsonObject* Owner : { Meta, Content })
		if (Owner)
			if (const auto* Rows = List(*Owner, TEXT("metadataRows")))
				for (const TSharedPtr<FJsonValue>& Row : *Rows)
					if (const FJsonObject* RowObject = AsObject(*Row)) Take(*RowObject);
	for (const FString& Line : Lines)
		if (Line.Contains(TEXT(":"))) { if (!Result.Seconds) Result.Seconds = Seconds(Line); }
		else if (Result.Artist.IsEmpty()) Result.Artist = Line;
	const FJsonObject* Picture = Inside(Lockup, TEXT("contentImage"));
	const FJsonObject* Model = Picture ? Inside(*Picture, TEXT("thumbnailViewModel")) : nullptr;
	const FJsonObject* Image = Model ? Inside(*Model, TEXT("image")) : nullptr;
	if (Image) Result.Thumb = Thumb(List(*Image, TEXT("sources")));
	return Result.Id.Len() == 11 && !Result.Title.IsEmpty();
}

/** Gathers videos from wherever YouTube's layout keeps them, and the token for the page after. */
void Collect(const FJsonObject* Node, TArray<FCrossfadeResult>& Results, FString& More, int32 Depth)
{
	if (!Node || Depth > 14) return;
	for (const auto& Field : Node->Values)
	{
		const FJsonObject* Value = AsObject(*Field.Value);
		const FString& Key = *Field.Key;
		if (Value && Key == TEXT("nextContinuationData")) { More = Value->GetStringField(TEXT("continuation")); continue; }
		if (Value && Key == TEXT("continuationCommand")) { More = Value->GetStringField(TEXT("token")); continue; }
		if (Value && (Key == TEXT("compactVideoRenderer") || Key == TEXT("videoRenderer") || Key == TEXT("lockupViewModel")))
		{
			FCrossfadeResult Result;
			const bool bFound = Key == TEXT("lockupViewModel") ? ReadLockup(*Value, Result) : Read(*Value, Result);
			if (bFound && !Results.ContainsByPredicate([&](const FCrossfadeResult& Other) { return Other.Id == Result.Id; })) Results.Add(Result);
			continue;
		}
		if (Value) { Collect(Value, Results, More, Depth + 1); continue; }
		if (Field.Value->Type != EJson::Array) continue;
		for (const TSharedPtr<FJsonValue>& Item : Field.Value->AsArray())
			if (const FJsonObject* Entry = AsObject(*Item)) Collect(Entry, Results, More, Depth + 1);
	}
}
}

struct FCrossfadeYouTube::FJob
{
	enum class EStep { Visitor, Search, Player, Media } Step;
	// A job either searches or fetches. After is the step that a fresh visitor ID leads back to.
	EStep After;
	bool bRetried = false, bCancelled = false;
	int32 Refusals = 0; // Streams refused so far, each answered with a fresh session
	FHttpRequestPtr Pending;
	FString Query, More, Id, Name, Title, Artist;
	int32 Itag = 0;
	int64 Total = 0, Started = 0;
	TSharedRef<FString> Visitor = MakeShared<FString>();
	TFunction<void(FCrossfadePage, FString)> Searched;
	TFunction<void(int64, int64)> Progress;
	TFunction<void(FString, FString)> Fetched;
};

FCrossfadeYouTube::~FCrossfadeYouTube() { Cancel(); }

void FCrossfadeYouTube::Search(const FString& Query, const FString& More, TFunction<void(FCrossfadePage, FString)> Done)
{
	TSharedRef<FJob> Job = MakeShared<FJob>();
	Job->Step = Job->After = FJob::EStep::Search;
	Job->Query = Query;
	Job->More = More;
	Job->Searched = MoveTemp(Done);
	Begin(Job);
}

void FCrossfadeYouTube::Fetch(const FString& Id, TFunction<void(int64, int64)> Progress, TFunction<void(FString, FString)> Done)
{
	TSharedRef<FJob> Job = MakeShared<FJob>();
	Job->Step = Job->After = FJob::EStep::Player;
	Job->Id = Id;
	Job->Progress = MoveTemp(Progress);
	Job->Fetched = MoveTemp(Done);
	Begin(Job);
}

void FCrossfadeYouTube::Begin(TSharedRef<FJob> Job)
{
	Cancel();
	Job->Visitor = Visitor;
	Job->Started = FPlatformTime::Seconds();
	Current = Job;
	// A game thread task runs on a later tick, so Done never fires inside the call that asked for it.
	AsyncTask(ENamedThreads::GameThread, [Job] { Continue(Job); });
}

void FCrossfadeYouTube::Cancel()
{
	if (!Current.IsValid()) return;
	Current->bCancelled = true;
	Current->Searched = nullptr;
	Current->Progress = nullptr;
	Current->Fetched = nullptr;
	if (Current->Pending.IsValid()) Current->Pending->CancelRequest();
	Current.Reset();
}

/** Posts an API call. */
void FCrossfadeYouTube::Ask(TSharedRef<FJob> Job, const TCHAR* Endpoint, const TSharedRef<FJsonObject>& Arguments)
{
	FString Body;
	FJsonSerializer::Serialize(Arguments, TJsonWriterFactory<TCHAR>::Create(&Body));
	FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
	Request->SetVerb(TEXT("POST"));
	Request->SetURL(FString::Printf(TEXT("%s%s?prettyPrint=false"), Api, Endpoint));
	Request->SetHeader(TEXT("Accept"), TEXT("*/*"));
	Request->SetHeader(TEXT("Accept-Language"), TEXT("en-US,en;q=0.9"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Origin"), TEXT("https://www.youtube.com"));
	Request->SetHeader(TEXT("X-YouTube-Client-Name"), TEXT("101"));
	Request->SetHeader(TEXT("X-YouTube-Client-Version"), TEXT("1.02"));
	if (!Job->Visitor->IsEmpty()) Request->SetHeader(TEXT("X-Goog-Visitor-Id"), *Job->Visitor);
	const FTCHARToUTF8 Utf8(*Body);
	Request->SetContent(TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length()));
	Wire(Job, Request);
}

void FCrossfadeYouTube::Get(TSharedRef<FJob> Job, const FString& Url)
{
	FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
	Request->SetVerb(TEXT("GET"));
	Request->SetURL(Url);
	Request->SetHeader(TEXT("Accept"), TEXT("*/*"));
	// YouTube feeds a plain request about 32 KB a second, then hangs up on it. The same bytes asked for as a range come at full speed.
	Request->SetHeader(TEXT("Range"), TEXT("bytes=0-"));
	Request->OnRequestProgress64().BindLambda([Job](FHttpRequestPtr, uint64, uint64 Received) { if (!Job->bCancelled && Job->Progress) Job->Progress(Received, Job->Total); });
	Wire(Job, Request);
}

/** Sends Request as the job's one request in flight. */
void FCrossfadeYouTube::Wire(TSharedRef<FJob> Job, const FHttpRequestRef& Request)
{
	Request->SetHeader(TEXT("User-Agent"), Agent);
	Job->Pending = Request;
	Request->OnProcessRequestComplete().BindLambda([Job](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected) { Landed(Job, Response, bConnected); });
	Request->ProcessRequest();
}

/** Starts whichever request the job needs next. */
void FCrossfadeYouTube::Continue(TSharedRef<FJob> Job)
{
	if (Job->bCancelled) return;
	// The visitor ID comes first. It lasts for the life of the game.
	if (Job->Visitor->IsEmpty())
	{
		TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
		Arguments->SetObjectField(TEXT("context"), Context());
		Job->Step = FJob::EStep::Visitor;
		return Ask(Job, TEXT("visitor_id"), Arguments);
	}
	if (Job->After == FJob::EStep::Search)
	{
		if (Job->Query.IsEmpty() && Job->More.IsEmpty()) return Fail(Job, TEXT("Type a song or artist first."));
		TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
		Arguments->SetObjectField(TEXT("context"), Context());
		if (Job->More.IsEmpty()) Arguments->SetStringField(TEXT("query"), Job->Query);
		else Arguments->SetStringField(TEXT("continuation"), Job->More);
		Job->Step = FJob::EStep::Search;
		return Ask(Job, TEXT("search"), Arguments);
	}
	// A song asked for twice is already in the folder.
	const FString Tag = FString::Printf(TEXT("[%s]."), *Job->Id);
	for (const FString& File : FCrossfadeAudio::FindSongs())
		if (File.Contains(Tag))
		{
			UE_LOG(LogCrossfadeYouTube, Display, TEXT("'%s' is already in the Music folder"), *File);
			TFunction<void(FString, FString)> Done = MoveTemp(Job->Fetched);
			Done(File, FString());
			return;
		}
	if (Job->Id.Len() != 11) return Fail(Job, TEXT("That song can't be found."));
	TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
	Arguments->SetObjectField(TEXT("context"), Context());
	Arguments->SetStringField(TEXT("videoId"), Job->Id);
	TSharedRef<FJsonObject> Playback = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
	Content->SetStringField(TEXT("html5Preference"), TEXT("HTML5_PREF_WANTS"));
	Playback->SetObjectField(TEXT("contentPlaybackContext"), Content);
	Arguments->SetObjectField(TEXT("playbackContext"), Playback);
	Arguments->SetBoolField(TEXT("contentCheckOk"), true);
	Arguments->SetBoolField(TEXT("racyCheckOk"), true);
	Job->Step = FJob::EStep::Player;
	Ask(Job, TEXT("player"), Arguments);
}

/** A request has come back. */
void FCrossfadeYouTube::Landed(TSharedRef<FJob> Job, FHttpResponsePtr Response, bool bConnected)
{
	Job->Pending.Reset();
	if (Job->bCancelled) return;
	const double Took = FPlatformTime::Seconds() - Job->Started;
	FString Error;
	TSharedPtr<FJsonObject> Reply;
	const int32 Code = bConnected && Response.IsValid() ? Response->GetResponseCode() : 0;
	// A refused stream is down to the session, not to the song or the request, so the session is what changes.
	if (Code == 403 && Job->Step == FJob::EStep::Media && Job->Refusals < RefusalLimit)
	{
		++Job->Refusals;
		UE_LOG(LogCrossfadeYouTube, Display, TEXT("Stream refused. Starting a fresh session, %d of %d"), Job->Refusals, RefusalLimit);
		Job->Visitor->Empty();
		Job->Step = Job->After;
		return Continue(Job);
	}
	if (!Code) Error = TEXT("YouTube didn't answer. Check that this headset is online.");
	else if (Code == 403 && Job->Step == FJob::EStep::Media)
	{
		// Nothing is served to this session, so the next song shouldn't start from it either.
		Job->Visitor->Empty();
		Error = FString::Printf(TEXT("That song was refused %d times. Give it a minute, then try again."), Job->Refusals + 1);
	}
	else if (Code != 200 && Code != 206)
		Error = FString::Printf(TEXT("YouTube answered %d. %s"), Code, Code == 429 ? TEXT("Wait a few minutes, then try again.") : Code == 404 ? TEXT("That song is gone.") : TEXT("Try another song."));
	else if (Job->Step != FJob::EStep::Media)
	{
		const TArray<uint8>& Bytes = Response->GetContent();
		const FUTF8ToTCHAR Wide(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(FString(Wide.Length(), Wide.Get())), Reply)) Error = TEXT("YouTube sent something CROSSFADE couldn't read.");
	}
	if (!Error.IsEmpty()) return Fail(Job, Error);

	switch (Job->Step)
	{
	case FJob::EStep::Visitor:
	{
		const FJsonObject* Session = Inside(*Reply, TEXT("responseContext"));
		*Job->Visitor = Session ? Session->GetStringField(TEXT("visitorData")) : FString();
		if (Job->Visitor->IsEmpty()) return Fail(Job, TEXT("YouTube wouldn't start a session for this headset."));
		UE_LOG(LogCrossfadeYouTube, Display, TEXT("Visitor ID in hand, %.1f s"), Took);
		Job->Step = Job->After;
		return Continue(Job);
	}
	case FJob::EStep::Search:
	{
		FCrossfadePage Page;
		// The first page hangs under "contents" and the rest under "continuationContents", so start at the root.
		Collect(Reply.Get(), Page.Results, Page.More, 0);
		UE_LOG(LogCrossfadeYouTube, Display, TEXT("Searched '%s': %d results in %.1f s%s"), *Job->Query, Page.Results.Num(), Took, Page.More.IsEmpty() ? TEXT("") : TEXT(", with more to come"));
		TFunction<void(FCrossfadePage, FString)> Done = MoveTemp(Job->Searched);
		Done(MoveTemp(Page), FString());
		return;
	}
	case FJob::EStep::Player:
	{
		const FJsonObject* Status = Inside(*Reply, TEXT("playabilityStatus"));
		const FJsonObject* Details = Inside(*Reply, TEXT("videoDetails"));
		FString State, Reason;
		if (Status) { State = Status->GetStringField(TEXT("status")); Reason = Status->GetStringField(TEXT("reason")); }
		// YouTube turns away a visitor it has grown suspicious of. A fresh one is worth one more try.
		if (State == TEXT("LOGIN_REQUIRED") && !Details && !Job->bRetried)
		{
			Job->bRetried = true;
			Job->Visitor->Empty();
			return Continue(Job);
		}
		if (State != TEXT("OK") || !Details) return Fail(Job, Reason.IsEmpty() ? FString(TEXT("That song can't be played here.")) : Reason);
		if (Details->GetBoolField(TEXT("isLive"))) return Fail(Job, TEXT("Live streams aren't songs."));
		Job->Title = Details->GetStringField(TEXT("title"));
		Job->Artist = Details->GetStringField(TEXT("author"));

		// The sound comes as streams of its own. Take the best one that arrives ready to use.
		FString Url, Extension;
		bool bScrambled = false;
		double Best = -1;
		if (const FJsonObject* Streams = Inside(*Reply, TEXT("streamingData")))
			if (const auto* Formats = List(*Streams, TEXT("adaptiveFormats")))
				for (const TSharedPtr<FJsonValue>& Format : *Formats)
				{
					const FJsonObject* Stream = AsObject(*Format);
					if (!Stream) continue;
					const FString Mime = Stream->GetStringField(TEXT("mimeType"));
					if (!Mime.StartsWith(TEXT("audio/"))) continue; // The rest are silent video
					const FString Candidate = Stream->GetStringField(TEXT("url"));
					if (Candidate.IsEmpty()) { bScrambled |= Stream->HasField(TEXT("signatureCipher")) || Stream->HasField(TEXT("cipher")); continue; }
					// AAC plays on every headset. YouTube's other choices are Opus in WebM, then a thin HE-AAC.
					const int32 Rank = Mime.Contains(TEXT("mp4a.40.2")) ? 3 : Mime.Contains(TEXT("opus")) ? 2 : Mime.Contains(TEXT("mp4a")) ? 1 : 0;
					const double Score = Rank * 1e9 + Count(*Stream, TEXT("bitrate"));
					if (Score <= Best) continue;
					Best = Score;
					Url = Candidate;
					Job->Itag = int32(Count(*Stream, TEXT("itag")));
					Job->Total = int64(Count(*Stream, TEXT("contentLength")));
					const int32 Semicolon = Mime.Find(TEXT(";"));
					Extension = Mime.StartsWith(TEXT("audio/mp4")) ? TEXT(".m4a") : Mime.StartsWith(TEXT("audio/webm")) ? TEXT(".webm") : TEXT(".") + Mime.Mid(6, (Semicolon < 0 ? Mime.Len() : Semicolon) - 6);
				}
		if (Url.IsEmpty()) return Fail(Job, bScrambled ? FString(TEXT("YouTube now scrambles that song's audio. CROSSFADE needs an update.")) : FString(TEXT("That song has no audio for this headset.")));
		Job->Name = FileName(Job->Title, Job->Id, Extension);
		UE_LOG(LogCrossfadeYouTube, Display, TEXT("'%s' by %s: stream %d, %s, %s, %.1f s"), *Job->Title, *Job->Artist, Job->Itag, *Size(Job->Total), *Extension, Took);
#if !UE_BUILD_SHIPPING
		// Development only: ruin the first few addresses, to watch a fetch start over.
		static int32 Spoil = Spoiled();
		if (Spoil-- > 0) { Url.ReplaceInline(TEXT("&sig="), TEXT("&xig=")); UE_LOG(LogCrossfadeYouTube, Display, TEXT("Development only: this stream address is ruined on purpose.")); }
#endif
		Job->Step = FJob::EStep::Media;
		return Get(Job, Url);
	}
	default:
	{
		const FString Path = FCrossfadeAudio::MusicFolder() / Job->Name, Part = Path + TEXT(".part");
		if (!FFileHelper::SaveArrayToFile(Response->GetContent(), *Part) || !IFileManager::Get().Move(*Path, *Part, true, true))
			return Fail(Job, TEXT("Couldn't save that song. Check the headset's free space."));
		UE_LOG(LogCrossfadeYouTube, Display, TEXT("Saved '%s', %s, %.1f s"), *Job->Name, *Size(Response->GetContentLength()), Took);
		TFunction<void(FString, FString)> Done = MoveTemp(Job->Fetched);
		Done(Job->Name, FString());
	}
	}
}

void FCrossfadeYouTube::Fail(TSharedRef<FJob> Job, const FString& Error)
{
	UE_LOG(LogCrossfadeYouTube, Warning, TEXT("%s"), *Error);
	if (Job->After == FJob::EStep::Search)
	{
		TFunction<void(FCrossfadePage, FString)> Done = MoveTemp(Job->Searched);
		if (Done) Done(FCrossfadePage(), Error);
	}
	else
	{
		TFunction<void(FString, FString)> Done = MoveTemp(Job->Fetched);
		if (Done) Done(FString(), Error);
	}
}
