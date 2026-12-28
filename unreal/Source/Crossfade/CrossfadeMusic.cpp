#include "CrossfadeMusic.h"
#include "CrossfadeYouTube.h"
#include "HAL/PlatformMisc.h"

DEFINE_LOG_CATEGORY_STATIC(LogCrossfadeSource, Log, All);

TUniquePtr<FCrossfadeSource> FCrossfadeSource::Open()
{
	// To offer more than one, return a source that sends each Search to all of
	// them and stamps their ids and page tokens with a name of its own.
	return MakeUnique<FCrossfadeYouTube>();
}

void FCrossfadeSource::Probe(const FString& Query, const FString& Id)
{
#if !UE_BUILD_SHIPPING
	static TUniquePtr<FCrossfadeSource> Source;
	Source = Open();
	const auto Log = [](const FCrossfadePage& Page, const TCHAR* Which) {
		for (const FCrossfadeResult& Result : Page.Results)
		{
			FString Art = Result.Thumb;
			Art.Split(TEXT("/"), nullptr, &Art, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			Art.Split(TEXT("?"), &Art, nullptr);
			UE_LOG(LogCrossfadeSource, Display, TEXT("  %-11s %5d s  %s  /  %s  [%s]"), *Result.Id, Result.Seconds, *Result.Title, *Result.Artist, Art.IsEmpty() ? TEXT("-") : *Art);
		}
		UE_LOG(LogCrossfadeSource, Display, TEXT("Probe, %s page: %d results%s%s"), Which, Page.Results.Num(), Page.More.IsEmpty() ? TEXT("") : TEXT(", more available"), *FString());
	};
	const auto Quit = [] {
#if !PLATFORM_ANDROID
		FPlatformMisc::RequestExit(false);
#endif
	};
	if (!Query.IsEmpty())
		Source->Search(Query, FString(), [Log, Quit, Query](FCrossfadePage Page, FString Error) {
			Log(Page, TEXT("first"));
			UE_LOG(LogCrossfadeSource, Display, TEXT("Probe: %s"), *Error);
			if (!Error.IsEmpty() || Page.More.IsEmpty()) return Quit();
			// A second page proves that the token for the results after the first comes back and works.
			Source->Search(Query, Page.More, [Log, Quit](FCrossfadePage Next, FString NextError) { Log(Next, TEXT("second")); UE_LOG(LogCrossfadeSource, Display, TEXT("Probe: %s"), *NextError); Quit(); });
		});
	else
		Source->Fetch(Id, [](int64 Received, int64 Total) { UE_LOG(LogCrossfadeSource, Display, TEXT("Probe: %lld of %lld bytes"), Received, Total); },
			[Quit](FString File, FString Error) { UE_LOG(LogCrossfadeSource, Display, TEXT("Probe: '%s' %s"), *File, *Error); Quit(); });
#endif
}
