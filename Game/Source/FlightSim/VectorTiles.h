#pragma once

#include "CoreMinimal.h"
#include "GeoData.h"

/**
 * Buildings, woods and parks from OpenFreeMap's OpenStreetMap vector tiles (the OpenMapTiles
 * schema, zoom 14, about 2.4 km across at 40 degrees north), for the city scenery where there is no
 * prebuilt Overture tile. The tiles come from a CDN without a key or a query limit, unlike Overpass,
 * whose busy servers often left whole cities without buildings. Cached under Saved/VectorCache.
 */
struct FVectorGate
{
	FString Ref;
	FVector2D LonLat;
};

struct FVectorCity
{
	TArray<FPavement> Buildings;
	TArray<TArray<FVector2D>> Woods, Parks;
	/** Taxiway centrelines (no width yet) and aprons, cut to their tiles: an airport's stand-in when Overpass fails. */
	TArray<FPavement> Aeroways;
	/** Aerodrome outlines (not cut to their tiles), for the buildings inside them. */
	TArray<TArray<FVector2D>> Aerodromes;
	/** Gates on the terminals (aeroway=gate nodes), in their own tile only. */
	TArray<FVectorGate> Gates;
	bool bOk = false;
};

namespace VectorTiles
{
	/** Everything in the zoom 14 tiles over the box (degrees), then Done on the game thread. */
	void Request(double South, double West, double North, double East, TFunction<void(TSharedRef<FVectorCity>)> Done);

	/** Decodes one Mapbox vector tile (gzip or plain) into lon/lat outlines. */
	void Decode(const TArray<uint8>& Pbf, int32 Z, int32 X, int32 Y, FVectorCity& Out);
}
