#include "CrossfadeDrop.h"
#include "Async/Async.h"
#include "CrossfadeAudio.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HAL/RunnableThread.h"
#include "IPAddress.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#if PLATFORM_ANDROID
#include "Android/AndroidJavaEnv.h"
#include <cstdio>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeDrop, Log, All);

namespace
{
constexpr int32 FirstPort = 8080, Ports = 10;
constexpr int64 PieceLimit = 8 << 20;           // The page sends 4 MB at a time
constexpr int64 SongLimit = int64(1) << 30;
constexpr int64 SpareRoom = int64(500) << 20;   // Leave the headset some space
constexpr double Patience = 15;                 // Seconds without a byte before giving up on a connection

FString Pages() { return FPaths::ProjectContentDir() / TEXT("Web"); }
FString NewList() { return FPaths::ProjectSavedDir() / TEXT("Dropped.txt"); }

// Unreal's own file functions don't reach everything in the Music folder on Android.
int64 SizeOf(const FString& Path)
{
#if PLATFORM_ANDROID
	struct stat Info;
	return stat(TCHAR_TO_UTF8(*Path), &Info) ? -1 : int64(Info.st_size);
#else
	return IFileManager::Get().FileSize(*Path);
#endif
}

void Remove(const FString& Path)
{
#if PLATFORM_ANDROID
	unlink(TCHAR_TO_UTF8(*Path));
#else
	IFileManager::Get().Delete(*Path, false, true, true);
#endif
}

bool Rename(const FString& From, const FString& To)
{
#if PLATFORM_ANDROID
	return rename(TCHAR_TO_UTF8(*From), TCHAR_TO_UTF8(*To)) == 0;
#else
	return IFileManager::Get().Move(*To, *From, true, true);
#endif
}

/** Adds to the end of a file, or starts it again. */
bool Write(const FString& Path, const TArray<uint8>& Data, bool bAppend)
{
#if PLATFORM_ANDROID
	mkdir(TCHAR_TO_UTF8(*FPaths::GetPath(Path)), 0775);
	FILE* File = fopen(TCHAR_TO_UTF8(*Path), bAppend ? "ab" : "wb");
	if (!File) return false;
	const bool bGood = fwrite(Data.GetData(), 1, size_t(Data.Num()), File) == size_t(Data.Num());
	return fclose(File) == 0 && bGood;
#else
	return FFileHelper::SaveArrayToFile(Data, *Path, &IFileManager::Get(), bAppend ? FILEWRITE_Append : 0);
#endif
}

int64 FreeSpace()
{
#if PLATFORM_ANDROID
	struct statvfs Info;
	return statvfs(TCHAR_TO_UTF8(*FPaths::GetPath(FCrossfadeAudio::MusicFolder())), &Info) ? 0 : int64(Info.f_bavail) * int64(Info.f_frsize);
#else
	uint64 Total = 0, Free = 0;
	return FPlatformMisc::GetDiskTotalAndFreeSpace(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), Total, Free) ? int64(Free) : 0;
#endif
}

/** A name that is safe to save, whatever was asked for. Empty if there is nothing left of it. */
FString SafeName(const FString& Asked)
{
	FString Name;
	for (const TCHAR C : Asked) Name += C < 32 || C == 127 || FCString::Strchr(TEXT("/\\:*?\"<>|"), C) ? TEXT('_') : C;
	Name.TrimStartAndEndInline();
	while (Name.StartsWith(TEXT("."))) Name.RightChopInline(1);
	const FString Kind = FPaths::GetExtension(Name);
	FString Base = FPaths::GetBaseFilename(Name).TrimStartAndEnd();
	// File systems allow 255 bytes, and an unfinished file's name is longer.
	while (FTCHARToUTF8(*Base).Length() > 200) Base.LeftChopInline(1);
	return Base.IsEmpty() || Kind.IsEmpty() ? FString() : Base + TEXT(".") + Kind;
}

FString ToText(const TSharedRef<FJsonObject>& Json)
{
	FString Out;
	FJsonSerializer::Serialize(Json, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out));
	return Out;
}

FString Refusal(const TCHAR* Why) { return FString::Printf(TEXT("{\"error\":\"%s\"}"), Why); }
}

FCrossfadeDrop::FCrossfadeDrop(bool bOn) : bOpen(bOn)
{
	// Songs that arrived just before the game last closed
	bNew = FPaths::FileExists(NewList());
	Thread = FRunnableThread::Create(this, TEXT("CrossfadeDrop"), 0, TPri_BelowNormal);
}

FCrossfadeDrop::~FCrossfadeDrop()
{
	bStop = true;
	if (Thread) { Thread->WaitForCompletion(); delete Thread; }
}

FString FCrossfadeDrop::Address()
{
	FScopeLock Guard(&Lock);
	return Host.IsEmpty() || !Port || !bOpen ? FString() : FString::Printf(TEXT("http://%s:%d"), *Host, Port.load());
}

bool FCrossfadeDrop::HasNetwork()
{
	FScopeLock Guard(&Lock);
	return !Host.IsEmpty();
}

TArray<FString> FCrossfadeDrop::TakeNew()
{
	FScopeLock Guard(&Lock);
	TArray<FString> Out;
	if (!bNew) return Out;
	FFileHelper::LoadFileToStringArray(Out, *NewList());
	Out.Remove(FString());
	IFileManager::Get().Delete(*NewList(), false, true, true);
	bNew = false;
	return Out;
}

void FCrossfadeDrop::Publish(const TArray<FString>& Songs)
{
	TArray<FSong> Now;
	for (const FString& File : Songs) Now.Add({ File, FCrossfadeAudio::TitleOf(File) });
	FScopeLock Guard(&Lock);
	Shown = MoveTemp(Now);
}

void FCrossfadeDrop::StayAwake(int32 Seconds)
{
#if PLATFORM_ANDROID
	JNIEnv* Env = AndroidJavaEnv::GetJavaEnv();
	jobject Activity = AndroidJavaEnv::GetGameActivityThis();
	if (!Env || !Activity) return;
	FScopedJavaObject<jclass> Class(Env->GetObjectClass(Activity));
	jmethodID Method = Env->GetMethodID(*Class, "AndroidThunkJava_CrossfadeStayAwake", "(I)V");
	if (!Method) { Env->ExceptionClear(); return; }
	Env->CallVoidMethod(Activity, Method, jint(Seconds));
#endif
}

/** This device's address on the network. */
FString FCrossfadeDrop::FindAddress()
{
	ISocketSubsystem* Net = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FSocket* Socket = Net ? Net->CreateSocket(NAME_DGram, TEXT("CrossfadeAddress"), FNetworkProtocolTypes::IPv4) : nullptr;
	if (!Socket) return FString();
	ON_SCOPE_EXIT { Socket->Close(); Net->DestroySocket(Socket); };
	// Choosing a destination makes the system pick the way there. Nothing is sent, and this address is only for examples.
	const TSharedRef<FInternetAddr> There = Net->CreateInternetAddr(FNetworkProtocolTypes::IPv4), Here = Net->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
	bool bValid = false;
	There->SetIp(TEXT("192.0.2.1"), bValid);
	There->SetPort(9);
	if (!bValid || !Socket->Connect(*There)) return FString();
	Socket->GetAddress(*Here);
	const FString Found = Here->ToString(false);
	return Found == TEXT("0.0.0.0") || Found.StartsWith(TEXT("127.")) ? FString() : Found;
}

uint32 FCrossfadeDrop::Run()
{
#if PLATFORM_ANDROID
	setpriority(PRIO_PROCESS, 0, 10);
#endif
	// Leftovers of songs that never arrived in full. Newer ones can still be carried on with.
	TArray<FString> Parts;
	IFileManager::Get().FindFiles(Parts, *(FCrossfadeAudio::MusicFolder() / TEXT("*.dropping")), true, false);
	for (const FString& Part : Parts)
		if (FCrossfadeAudio::AddedAt(Part) < FDateTime::UtcNow().ToUnixTimestamp() - 24 * 3600) Remove(FCrossfadeAudio::MusicFolder() / Part);

	ISocketSubsystem* Net = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	FSocket* Listener = nullptr;
	auto Close = [&] { if (Listener) { Listener->Close(); Net->DestroySocket(Listener); Listener = nullptr; } Port = 0; };
	double NextLook = 0;
	while (Net && !bStop)
	{
		if (FPlatformTime::Seconds() >= NextLook)
		{
			NextLook = FPlatformTime::Seconds() + 3;
			const FString Found = FindAddress();
			FScopeLock Guard(&Lock);
			if (Found != Host) UE_LOG(LogCrossfadeDrop, Display, TEXT("Song page: %s"), Found.IsEmpty() ? TEXT("no network") : *FString::Printf(TEXT("%s, port %d"), *Found, Port.load()));
			Host = Found;
		}
		if (!bOpen)
		{
			if (Listener) UE_LOG(LogCrossfadeDrop, Display, TEXT("Song page off"));
			Close();
			FPlatformProcess::Sleep(0.1f);
			continue;
		}
		for (int32 I = 0; !Listener && I < Ports; I++)
		{
			Listener = Net->CreateSocket(NAME_Stream, TEXT("CrossfadeDrop"), FNetworkProtocolTypes::IPv4);
			if (!Listener) break;
			const TSharedRef<FInternetAddr> Any = Net->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
			Any->SetAnyAddress();
			Any->SetPort(FirstPort + I);
#if PLATFORM_ANDROID
			Listener->SetReuseAddr(true); // Otherwise the port stays taken for a minute after a restart
#endif
			if (Listener->Bind(*Any) && Listener->Listen(8)) { Port = FirstPort + I; UE_LOG(LogCrossfadeDrop, Display, TEXT("Listening for songs on port %d"), Port.load()); }
			else Close();
		}
		if (!Listener) { FPlatformProcess::Sleep(0.5f); continue; }
		Answers.RemoveAll([](const TFuture<void>& Each) { return Each.IsReady(); });
		bool bWaiting = false;
		if (!Listener->WaitForPendingConnection(bWaiting, FTimespan::FromMilliseconds(200))) { Close(); FPlatformProcess::Sleep(0.5f); continue; }
		if (!bWaiting) continue;
		if (Answers.Num() >= 12) { FPlatformProcess::Sleep(0.05f); continue; }
		if (FSocket* Socket = Listener->Accept(TEXT("CrossfadeDrop visitor")))
			Answers.Add(Async(EAsyncExecution::Thread, [this, Socket, Net]
			{
#if PLATFORM_ANDROID
				setpriority(PRIO_PROCESS, 0, 10);
#endif
				Answer(Socket);
				Socket->Shutdown(ESocketShutdownMode::Write);
				Socket->Close();
				Net->DestroySocket(Socket);
			}));
	}
	Close();
	for (const TFuture<void>& Each : Answers) Each.Wait();
	return 0;
}

bool FCrossfadeDrop::Read(FSocket* Socket, FAsked& Asked)
{
	TArray<uint8> Data;
	int32 HeadEnd = INDEX_NONE;
	double Last = FPlatformTime::Seconds();
	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(64 << 10);
	while (!bStop && bOpen)
	{
		if (HeadEnd != INDEX_NONE && Data.Num() - HeadEnd >= Asked.Length) break;
		if (FPlatformTime::Seconds() - Last > Patience) return false;
		if (!Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(200))) continue;
		int32 Count = 0;
		if (!Socket->Recv(Buffer.GetData(), Buffer.Num(), Count) || Count <= 0) return false;
		Last = FPlatformTime::Seconds();
		const int32 From = FMath::Max(0, Data.Num() - 3);
		Data.Append(Buffer.GetData(), Count);
		if (bGentle) FPlatformProcess::Sleep(0.004f);
		if (HeadEnd != INDEX_NONE) continue;
		for (int32 I = From; I + 3 < Data.Num() && HeadEnd == INDEX_NONE; I++)
			if (!FMemory::Memcmp(&Data[I], "\r\n\r\n", 4)) HeadEnd = I + 4;
		if (HeadEnd == INDEX_NONE) { if (Data.Num() > (32 << 10)) return false; continue; }

		const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Data.GetData()), HeadEnd);
		TArray<FString> Lines, First, Pairs;
		FString(Text.Length(), Text.Get()).ParseIntoArray(Lines, TEXT("\r\n"));
		if (Lines.IsEmpty() || Lines[0].ParseIntoArray(First, TEXT(" ")) != 3) return false;
		Asked.Method = First[0];
		FString Query;
		if (!First[1].Split(TEXT("?"), &Asked.Path, &Query)) Asked.Path = First[1];
		Query.ParseIntoArray(Pairs, TEXT("&"));
		for (const FString& Pair : Pairs)
		{
			FString Key, Value;
			if (Pair.Split(TEXT("="), &Key, &Value)) Asked.Query.Add(Key, FGenericPlatformHttp::UrlDecode(Value));
		}
		for (int32 I = 1; I < Lines.Num(); I++)
		{
			FString Key, Value;
			if (!Lines[I].Split(TEXT(":"), &Key, &Value)) continue;
			Value.TrimStartAndEndInline();
			if (Key.Equals(TEXT("Host"), ESearchCase::IgnoreCase)) Asked.Host = Value;
			else if (Key.Equals(TEXT("Content-Length"), ESearchCase::IgnoreCase)) Asked.Length = FCString::Atoi64(*Value);
			else if (Key.Equals(TEXT("X-Crossfade"), ESearchCase::IgnoreCase)) Asked.bOurs = true;
		}
		if (Asked.Length < 0 || Asked.Length > PieceLimit) return false;
		Data.Reserve(HeadEnd + int32(Asked.Length));
	}
	if (bStop || !bOpen) return false;
	Asked.Body.Append(Data.GetData() + HeadEnd, int32(Asked.Length));
	return true;
}

void FCrossfadeDrop::Reply(FSocket* Socket, int32 Code, const ANSICHAR* Kind, const TArray<uint8>& Body, bool bKeep)
{
	const FString Head = FString::Printf(TEXT("HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nCache-Control: %s\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nConnection: close\r\n\r\n"),
		Code, Code == 200 ? TEXT("OK") : TEXT("Refused"), ANSI_TO_TCHAR(Kind), Body.Num(), bKeep ? TEXT("max-age=3600") : TEXT("no-store"));
	const FTCHARToUTF8 Bytes(*Head);
	TArray<uint8> All(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
	All.Append(Body);
	double Last = FPlatformTime::Seconds();
	for (int32 At = 0; At < All.Num() && !bStop && FPlatformTime::Seconds() - Last < Patience;)
	{
		int32 Sent = 0;
		if (!Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::FromMilliseconds(200))) continue;
		if (!Socket->Send(&All[At], FMath::Min(All.Num() - At, 64 << 10), Sent) || Sent <= 0) return;
		At += Sent;
		Last = FPlatformTime::Seconds();
	}
}

void FCrossfadeDrop::ReplyJson(FSocket* Socket, int32 Code, const FString& Json)
{
	const FTCHARToUTF8 Bytes(*Json);
	Reply(Socket, Code, "application/json; charset=utf-8", TArray<uint8>(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()));
}

void FCrossfadeDrop::Answer(FSocket* Socket)
{
	FAsked Asked;
	if (!Read(Socket, Asked)) return;
	// Other websites must not reach this page through the visitor's browser. They can only do so under a name of
	// their own, or without the header that the page adds.
	FString Name = Asked.Host;
	Asked.Host.Split(TEXT(":"), &Name, nullptr);
	bool bAddress = Name == TEXT("localhost");
	if (!bAddress) { bAddress = Name.Len() > 0; for (const TCHAR C : Name) bAddress &= FChar::IsDigit(C) || C == '.'; }
	if (!bAddress) return ReplyJson(Socket, 403, Refusal(TEXT("address")));

	if (Asked.Method == TEXT("POST") && Asked.Path == TEXT("/add")) return Asked.bOurs ? Add(Socket, Asked) : ReplyJson(Socket, 403, Refusal(TEXT("page")));
	if (Asked.Method != TEXT("GET")) return ReplyJson(Socket, 405, Refusal(TEXT("method")));
	if (Asked.Path == TEXT("/songs")) return ReplyJson(Socket, 200, List());

	TArray<uint8> Body;
	static const struct { const TCHAR* Path; const TCHAR* File; const ANSICHAR* Kind; } Served[] = {
		{ TEXT("/"), TEXT("index.html"), "text/html; charset=utf-8" }, { TEXT("/logo.webp"), TEXT("logo.webp"), "image/webp" }, { TEXT("/vinyl.webp"), TEXT("vinyl.webp"), "image/webp" },
		{ TEXT("/wave0.webp"), TEXT("wave0.webp"), "image/webp" }, { TEXT("/wave1.webp"), TEXT("wave1.webp"), "image/webp" }, { TEXT("/wave2.webp"), TEXT("wave2.webp"), "image/webp" },
		{ TEXT("/wave3.webp"), TEXT("wave3.webp"), "image/webp" }, { TEXT("/icon.png"), TEXT("icon.png"), "image/png" },
		{ TEXT("/regular.woff"), TEXT("regular.woff"), "font/woff" }, { TEXT("/bold.woff"), TEXT("bold.woff"), "font/woff" } };
	for (const auto& Each : Served)
		if (Asked.Path == Each.Path && FFileHelper::LoadFileToArray(Body, *(Pages() / Each.File))) return Reply(Socket, 200, Each.Kind, Body, Each.Path[1] != 0);
	// Covers are kept under a hash of the song's file name.
	if (FString Cover = Asked.Path; Cover.RemoveFromStart(TEXT("/cover/")) && Cover.Len() == 32)
	{
		bool bHash = true;
		for (const TCHAR C : Cover) bHash &= FChar::IsHexDigit(C);
		if (bHash && FFileHelper::LoadFileToArray(Body, *(FPaths::ProjectSavedDir() / TEXT("Covers") / Cover), FILEREAD_Silent) && Body.Num() > 12)
			return Reply(Socket, 200, Body[0] == 0xff ? "image/jpeg" : Body[0] == 0x89 ? "image/png" : "image/webp", Body, true);
	}
	ReplyJson(Socket, 404, Refusal(TEXT("missing")));
}

/** The library, with songs that it hasn't taken in yet in front. */
FString FCrossfadeDrop::List()
{
	TArray<FSong> Songs;
	{
		FScopeLock Guard(&Lock);
		TArray<FString> Fresh;
		if (bNew) FFileHelper::LoadFileToStringArray(Fresh, *NewList());
		for (const FString& File : Fresh) if (!File.IsEmpty()) Songs.Insert({ File, FCrossfadeAudio::TitleOf(File) }, 0);
		for (const FSong& Song : Shown) if (!Fresh.Contains(Song.File)) Songs.Add(Song);
	}
	TArray<TSharedPtr<FJsonValue>> Out, Kinds;
	for (const FSong& Song : Songs)
	{
		TSharedRef<FJsonObject> Each = MakeShared<FJsonObject>();
		const FString Cover = FMD5::HashAnsiString(*Song.File);
		Each->SetStringField(TEXT("file"), Song.File);
		Each->SetStringField(TEXT("title"), Song.Title);
		Each->SetNumberField(TEXT("art"), GetTypeHash(Song.File) % 4); // As on the game's own records
		if (FPaths::FileExists(FPaths::ProjectSavedDir() / TEXT("Covers") / Cover)) Each->SetStringField(TEXT("cover"), Cover);
		Out.Add(MakeShared<FJsonValueObject>(Each));
	}
	for (const FString& Kind : FCrossfadeAudio::Formats()) Kinds.Add(MakeShared<FJsonValueString>(Kind));
	TSharedRef<FJsonObject> All = MakeShared<FJsonObject>();
	All->SetArrayField(TEXT("songs"), Out);
	All->SetArrayField(TEXT("kinds"), Kinds);
	return ToText(All);
}

/** Takes the next piece of a song. The page says where it belongs, and is told how much is here. */
void FCrossfadeDrop::Add(FSocket* Socket, const FAsked& Asked)
{
	const FString Name = SafeName(Asked.Query.FindRef(TEXT("name")));
	const int64 At = FCString::Atoi64(*Asked.Query.FindRef(TEXT("at"))), Size = FCString::Atoi64(*Asked.Query.FindRef(TEXT("size")));
	if (Name.IsEmpty() || !FCrossfadeAudio::Formats().Contains(FPaths::GetExtension(Name).ToLower())) return ReplyJson(Socket, 415, Refusal(TEXT("kind")));
	if (Size <= 0 || At < 0 || Asked.Body.IsEmpty() || At + Asked.Body.Num() > Size) return ReplyJson(Socket, 400, Refusal(TEXT("piece")));
	if (Size > SongLimit) return ReplyJson(Socket, 413, Refusal(TEXT("large")));
	StayAwake(120);

	FScopeLock Guard(&Files);
	const FString Path = FCrossfadeAudio::MusicFolder() / Name, Part = FString::Printf(TEXT("%s.%lld.dropping"), *Path, Size);
	bool bListed;
	{
		FScopeLock Also(&Lock);
		TArray<FString> Fresh;
		if (bNew) FFileHelper::LoadFileToStringArray(Fresh, *NewList());
		bListed = Fresh.Contains(Name) || Shown.ContainsByPredicate([&](const FSong& Song) { return Song.File == Name; });
	}
	if (bListed && SizeOf(Path) >= 0) return ReplyJson(Socket, 409, Refusal(TEXT("have")));
	const int64 Here = At ? FMath::Max<int64>(0, SizeOf(Part)) : 0;
	if (Here != At) return ReplyJson(Socket, 200, FString::Printf(TEXT("{\"at\":%lld}"), Here));
	if (FreeSpace() - (Size - At) < SpareRoom) { Remove(Part); return ReplyJson(Socket, 507, Refusal(TEXT("full"))); }
	if (!Write(Part, Asked.Body, At > 0)) { Remove(Part); return ReplyJson(Socket, 507, Refusal(TEXT("save"))); }
	const int64 Now = At + Asked.Body.Num();
	if (Now < Size) return ReplyJson(Socket, 200, FString::Printf(TEXT("{\"at\":%lld}"), Now));

	if (SizeOf(Part) != Size || !Rename(Part, Path)) { Remove(Part); return ReplyJson(Socket, 507, Refusal(TEXT("save"))); }
	{
		// On disk, because the game may be closed before it next looks.
		FScopeLock Also(&Lock);
		FFileHelper::SaveStringToFile(Name + TEXT("\n"), *NewList(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		bNew = true;
	}
	UE_LOG(LogCrossfadeDrop, Display, TEXT("'%s' arrived, %.1f MB"), *Name, Size / 1048576.);
	TSharedRef<FJsonObject> Done = MakeShared<FJsonObject>();
	Done->SetNumberField(TEXT("at"), double(Size));
	Done->SetStringField(TEXT("file"), Name);
	ReplyJson(Socket, 200, ToText(Done));
}
