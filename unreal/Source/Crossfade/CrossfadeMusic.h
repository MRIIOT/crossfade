#pragma once

#include "CoreMinimal.h"
#include <functional>

/** One match from a search. Id means something only to the source that found it. */
struct FCrossfadeResult
{
	FString Id, Title, Artist;
	FString Thumb; // Where cover art can be fetched from, when the source has one
	int32 Seconds = 0; // Zero when the source didn't say
};

/** A page of matches, with the token that asks its source for the ones after it. */
struct FCrossfadePage
{
	TArray<FCrossfadeResult> Results;
	FString More; // Empty once there is nothing more
};

/**
 * Somewhere to search for music and copy a song into the Music folder from.
 * Nothing here says where: a menu talks to this and cannot tell the sources apart.
 *
 * Every callback runs on the game thread, on a later tick than the call that
 * asked for it, and never after Cancel() or a later Search or Fetch. Error is
 * empty when all went well. Otherwise it is a sentence to show the player.
 *
 *   TUniquePtr<FCrossfadeSource> Source = FCrossfadeSource::Open();
 *   Source->Search(Query, More, [this](FCrossfadePage Page, FString Error) { ... });
 *   Source->Fetch(Id, [this](int64 Received, int64 Total) { ... },
 *                       [this](FString File, FString Error) { ... });
 *   Source->Cancel();
 */
class FCrossfadeSource
{
public:
	virtual ~FCrossfadeSource() = default;
	/** The source's name, should a screen ever need to say where the music came from. */
	virtual FString Name() const = 0;
	/** More is empty for the first page, or the token that the last page came with. */
	virtual void Search(const FString& Query, const FString& More, TFunction<void(FCrossfadePage Page, FString Error)> Done) = 0;
	/**
	 * Copies a result's audio into the Music folder. Done names a file there,
	 * ready for FCrossfadeAudio::Load, or explains what went wrong. A song that is
	 * already in the folder is named again instead of being fetched twice.
	 * Progress may be empty. Total is zero when the source didn't say.
	 */
	virtual void Fetch(const FString& Id, TFunction<void(int64 Received, int64 Total)> Progress, TFunction<void(FString File, FString Error)> Done) = 0;
	virtual void Cancel() = 0;

	/** The sources the game offers the player. */
	static TUniquePtr<FCrossfadeSource> Open();

	/** Development only: search or fetch once, log it, and quit. */
	static void Probe(const FString& Query, const FString& Id);
};
