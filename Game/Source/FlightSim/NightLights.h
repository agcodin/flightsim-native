#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NightLights.generated.h"

class FOpenTerrainServer;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * The lights of the land at night, as seen from the air. Close in (StreetRadiusM, below
 * StreetMaxAglM) a street light every 35 to 50 m along OpenStreetMap's roads, sodium orange or LED
 * white by road, each with a pool of light on the road under it, so streets read as lit lines from
 * above. Far out (FarRadiusM) NASA's VIIRS night lights (2016, about 600 m pixels, from the GIBS
 * tile service) as points scattered over each lit pixel, more where it is brighter, so cities and
 * towns glow on the horizon for tens of miles. Both use the airport lights' material, which keeps a
 * light's size on screen as it gets further off. Shown only at night.
 */
UCLASS()
class FLIGHTSIM_API ANightLights : public AActor
{
	GENERATED_BODY()

public:
	ANightLights();
	void Init(TSharedPtr<FOpenTerrainServer> InTerrain);
	/** The game mode's light brightness: about 400 by day, 2.5 at night. */
	void SetLightBrightness(double Brightness);
	virtual void Tick(float DeltaSeconds) override;

	double StreetRadiusM = 6000, StreetDropM = 9000, StreetMaxAglM = 5000;
	double FarRadiusM = 90000;

	/** One lit VIIRS pixel's share: where, and how bright (0 to 1). */
	struct FFarPoint
	{
		double Lat, Lon;
		float Weight;
	};

private:
	struct FTile
	{
		TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;
		TSharedPtr<TArray<FFarPoint>> Points;   // far tiles: the decoded points, kept to re-place as the aircraft moves
		double BuiltLat = 0, BuiltLon = 0;      // far tiles: where the aircraft was when they were placed
		bool bPlaced = false;
	};
	TMap<int64, FTile> Streets;   // by city tile (0.025 degree)
	TMap<int64, FTile> Far;       // by VIIRS zoom 8 tile
	int32 PendingStreets = 0, PendingFar = 0;
	TWeakPtr<FOpenTerrainServer> Terrain;
	double Brightness = 400, Night = 0;
	double NextCheck = 0;
	float LightZoom = 0;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Dot;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Plane;
	/** The light points: sodium, LED, then the far lights. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Glows;
	/** The pools under the street lights: sodium, LED. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PoolMaterials;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Owned;

	static int64 Key(int32 A, int32 B) { return (int64(A) << 32) ^ int64(uint32(B)); }
	UInstancedStaticMeshComponent* NewParts(UStaticMesh* Mesh, UMaterialInterface* Material, const TArray<FTransform>& At);
	void LoadStreets(int32 LatI, int32 LonI);
	void LoadFar(int32 X, int32 Y);
	void PlaceFar(int64 TileKey, double Lat, double Lon);
	void Drop(FTile& T);
};
