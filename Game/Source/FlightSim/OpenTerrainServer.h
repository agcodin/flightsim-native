#pragma once

#include "CoreMinimal.h"
#include "HttpRouteHandle.h"

class IHttpRouter;
struct FAirport;
struct FPavement;
struct FRunway;
struct FStand;

/**
 * Serves Cesium quantized-mesh terrain from 127.0.0.1, so the globe needs no Cesium ion token.
 *
 * Heights come from AWS Terrain Tiles (Mapzen's terrarium PNGs, open data; mostly SRTM and
 * GMTED), cached under Saved/TerrainCache. Each 65 x 65 terrain tile is built in a worker thread:
 * sea-level heights clamped at 0 plus the EGM96 geoid, with the ground under every runway in
 * Game/Data/runways.json flattened 30 cm below the runway's own surface.
 *
 * It also fetches each airport's taxiways, aprons, buildings and stands from OpenStreetMap through
 * Overpass, one query at a time with mirrors as fallbacks, cached under Saved/OsmCache. The ground under those is
 * flattened too, in tiles of level 12 and up.
 */
class FLIGHTSIM_API FOpenTerrainServer : public TSharedFromThis<FOpenTerrainServer>
{
public:
	/** Starts listening; false if no port in 8517..8526 is free. */
	bool Start();
	void Stop();
	~FOpenTerrainServer() { Stop(); }

	/** The layer.json for a Cesium3DTileset with TilesetSource FromUrl. */
	FString LayerUrl() const { return FString::Printf(TEXT("http://127.0.0.1:%d/terrain/layer.json"), Port); }

	/**
	 * Height above sea level from a zoom 12 terrarium tile (about 30 m pixels), fetching it if need
	 * be and waiting up to TimeoutS. For startup, before the world begins to tick.
	 */
	double SampleMslBlocking(double Lat, double Lon, double TimeoutS = 15.0);

	/**
	 * Ellipsoid height of the ground from whatever zoom 12 terrain is in memory, without waiting:
	 * sea level (the geoid) where none is yet, and the missing tile is fetched for next time.
	 */
	double GroundHeightNow(double Lat, double Lon);

	/** Gives a runway its ellipsoid heights, blocking on terrain for ends with no elevation. */
	void ResolveBlocking(FRunway& Rwy);

	/** Resolves runways in the background (fetching terrain for ends without an elevation), then calls Done on the game thread. */
	void ResolveAsync(TArray<FRunway*> Runways, TFunction<void()> Done);

	/** Loads an airport's taxiways and aprons, then calls OnReady on the game thread. */
	void RequestOsm(FAirport& Airport, TFunction<void()> OnReady);

	/** Everything an airport needs before it is built: runway heights and OpenStreetMap pavements. */
	void PrepareAsync(FAirport& Airport, TFunction<void()> Done);
	/** The same, waiting up to TimeoutS for it. For startup. */
	void PrepareBlocking(FAirport& Airport, double TimeoutS = 100.0);

	int32 TilesServed() const { return Served; }

	using FHeights = TArray<float>;                  // 256 x 256 metres above sea level
	using FTileMap = TMap<uint64, TSharedPtr<const FHeights>>;

	/** Terrarium tile keys for a zoom, x and y. */
	static uint64 Key(int32 Z, int32 X, int32 Y) { return (uint64(Z) << 48) | (uint64(X) << 24) | uint64(Y); }

private:
	bool HandleTerrain(const struct FHttpServerRequest& Request, const TFunction<void(TUniquePtr<struct FHttpServerResponse>&&)>& OnComplete);

	/** Calls OnReady on the game thread once the tile is in Tiles (as heights, or null if it failed). */
	void Request(uint64 Key, TFunction<void()> OnReady);
	void Store(uint64 Key, TSharedPtr<const FHeights> Heights);
	static TSharedPtr<const FHeights> Decode(const TArray<uint8>& Png);
	FString CachePath(uint64 Key) const;

	TSharedPtr<IHttpRouter> Router;
	FHttpRouteHandle Route;
	int32 Port = 0;
	int32 Served = 0;

	FTileMap Tiles;
	TArray<uint64> TileOrder;                         // oldest first, for eviction
	TMap<uint64, TArray<TFunction<void()>>> Waiting;  // tiles being fetched

	/** Part 0 (pavements and buildings) or 1 (stands) of an airport's OpenStreetMap JSON, from the cache or Overpass; empty if none. Done runs on the game thread. */
	void GetOsmPart(FAirport* Airport, int32 Part, TFunction<void(FString&&)> Done);
	void NextOsm();
	void FetchOsm(FAirport* Airport, int32 Part, int32 Mirror, int32 Round, TFunction<void(FString&&)> Done);
	void FinishOsm(FAirport* Airport, TArray<FPavement>&& Pavements, TArray<FStand>&& Stands);
	FString OsmCachePath(const FAirport& Airport, int32 Part) const;
	TMap<FAirport*, TArray<TFunction<void()>>> OsmWaiting;
	TArray<TFunction<void()>> OsmQueue;   // Overpass queries waiting their turn
	bool bOsmBusy = false;
};
