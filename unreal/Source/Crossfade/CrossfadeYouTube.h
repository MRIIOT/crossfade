#pragma once

#include "CoreMinimal.h"
#include "HttpFwd.h"
#include "CrossfadeMusic.h"

class FJsonObject;

/** YouTube, asking its own API for what a signed-out headset browser would see. Only CrossfadeMusic.cpp needs this. */
class FCrossfadeYouTube final : public FCrossfadeSource
{
public:
	FString Name() const override { return TEXT("YouTube"); }
	void Search(const FString& Query, const FString& More, TFunction<void(FCrossfadePage Page, FString Error)> Done) override;
	void Fetch(const FString& Id, TFunction<void(int64 Received, int64 Total)> Progress, TFunction<void(FString File, FString Error)> Done) override;
	void Cancel() override;
	~FCrossfadeYouTube() override;

private:
	struct FJob;
	void Begin(TSharedRef<FJob> Job);
	static void Ask(TSharedRef<FJob> Job, const TCHAR* Endpoint, const TSharedRef<FJsonObject>& Arguments);
	static void Get(TSharedRef<FJob> Job, const FString& Url);
	static void Wire(TSharedRef<FJob> Job, const FHttpRequestRef& Request);
	static void Continue(TSharedRef<FJob> Job);
	static void Landed(TSharedRef<FJob> Job, FHttpResponsePtr Response, bool bConnected);
	static void Fail(TSharedRef<FJob> Job, const FString& Error);

	TSharedPtr<FJob> Current;
	/** Kept for the life of the game and shared with jobs, so no callback needs this object. */
	TSharedRef<FString> Visitor = MakeShared<FString>();
};
