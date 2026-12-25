#pragma once

#include "CoreMinimal.h"
#include "HttpResultCallback.h"

struct FHttpServerRequest;

/**
 * The globe's aerial pictures, from open sources that need no account, for the local server that
 * also serves the terrain (/imagery/{z}/{x}/{y}).
 *
 * A tile is filled from the sharpest source that covers it, and any part one source leaves empty
 * comes from the next:
 *  - USGS National Map, aerial photos of the US at about 2 m a pixel, public domain.
 *  - EOX Sentinel-2 cloudless 2016, the whole world at about 10 m a pixel, CC BY 4.0.
 * What the servers send is kept under Saved/ImageryCache.
 *
 * USGS NAIP Plus has the same photos at 1 m a pixel, but it was tried and left out. Its server took
 * up to a minute or failed, its colours don't match these, and it paints gaps white.
 *
 * Everything but the decoding runs on the game thread.
 */
class FOpenImageryServer : public TSharedFromThis<FOpenImageryServer>
{
public:
	bool Handle(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);

	/** The credit the sources ask for. */
	static const TCHAR* Attribution();
	/** The sharpest level there is anywhere. */
	static constexpr int32 MaxLevel = 16;

private:
	enum class ESource : uint8 { Usgs, Sentinel, Count };
	using FBytes = TSharedPtr<const TArray<uint8>>;   // null if the server had nothing or didn't answer

	struct FTile;   // one tile being put together
	void Continue(TSharedRef<FTile> Tile);

	/** The file for a source's own tile, from memory, the cache or the server. Done runs on the game thread. */
	void Get(ESource Source, int32 Z, int32 X, int32 Y, TFunction<void(FBytes)> Done);
	struct FJob
	{
		FString Url, File;
		int32 Attempt = 0;
	};
	void StartJobs(ESource Source);
	void Finish(ESource Source, const FString& File, FBytes Bytes);

	TMap<FString, TArray<TFunction<void(FBytes)>>> Waiting;   // by cache file
	TArray<FJob> Queue[int32(ESource::Count)];                // newest last, which goes first
	int32 Active[int32(ESource::Count)] = {};
};
