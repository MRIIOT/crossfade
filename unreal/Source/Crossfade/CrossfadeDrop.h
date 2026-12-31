#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "HAL/Runnable.h"
#include <atomic>

class FSocket;

/**
 * A small web page, served from the headset, where songs can be dropped from a PC or phone on the same Wi-Fi.
 * It can only add songs and list them. Runs on its own threads, so songs keep arriving during a level or while
 * the headset is off the player's face.
 */
class FCrossfadeDrop : public FRunnable
{
public:
	explicit FCrossfadeDrop(bool bOpen);
	virtual ~FCrossfadeDrop() override;

	/** Where to find the page, or empty while it is off or without Wi-Fi. */
	FString Address();
	bool HasNetwork();
	/** Switch the page on or off. While off, nothing listens, and a song on its way stops where it is. */
	void Open(bool bOn) { bOpen = bOn; }
	bool IsOpen() const { return bOpen; }
	/** Whether songs have arrived that the library doesn't have yet. */
	bool HasNew() const { return bNew; }
	/** The files that arrived since the last call, oldest first. They are remembered on disk until then. */
	TArray<FString> TakeNew();
	/** The songs to list on the page. */
	void Publish(const TArray<FString>& Songs);
	/** Leave more of the headset to the level being played. */
	std::atomic<bool> bGentle{ false };
	/** Keep the headset and its Wi-Fi running for a while after it is taken off. */
	static void StayAwake(int32 Seconds);

private:
	struct FAsked { FString Method, Path, Host; TMap<FString, FString> Query; int64 Length = 0; bool bOurs = false; TArray<uint8> Body; };
	struct FSong { FString File, Title; };

	virtual uint32 Run() override;
	void Answer(FSocket* Socket);
	bool Read(FSocket* Socket, FAsked& Asked);
	void Reply(FSocket* Socket, int32 Code, const ANSICHAR* Kind, const TArray<uint8>& Body, bool bKeep = false);
	void ReplyJson(FSocket* Socket, int32 Code, const FString& Json);
	void Add(FSocket* Socket, const FAsked& Asked);
	FString List();
	static FString FindAddress();

	FRunnableThread* Thread = nullptr;
	std::atomic<bool> bStop{ false }, bNew{ false }, bOpen;
	std::atomic<int32> Port{ 0 };
	TArray<TFuture<void>> Answers;
	FCriticalSection Lock; // For everything below
	FString Host;
	TArray<FSong> Shown;
	FCriticalSection Files; // One write to the Music folder at a time
};
