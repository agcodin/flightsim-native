#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CityScenery.generated.h"

class FOpenTerrainServer;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * The buildings and trees outside the airports, in tiles of 0.025 degree loaded around the aircraft
 * as it flies (within LoadRadiusM, below MaxAltitudeM) and dropped once it is far away. Buildings
 * come from the prebuilt Overture tiles in Game/Data/Buildings where there is one (OpenStreetMap
 * plus Microsoft's and Google's footprints, most with heights), else from OpenStreetMap through
 * Overpass. They are extruded from their outlines like the airport's, in a spread of wall colours
 * with windows lit at night. Woods and parks from OpenStreetMap get instanced trees, and so does
 * every tree it maps on its own. Buildings the airport already drew are left out. Only in the open
 * world, where the terrain heights the buildings stand on are the ones the globe shows.
 */
UCLASS()
class FLIGHTSIM_API ACityScenery : public AActor
{
	GENERATED_BODY()

public:
	ACityScenery();
	void Init(TSharedPtr<FOpenTerrainServer> InTerrain);
	/** The broadleaf trees' colour for the season at this latitude and day of the year (snow-dusted with bSnow), and its name for the log. */
	static FLinearColor SeasonLeafColour(double Lat, int32 DayOfYear, bool bSnow, FString& Season);
	/** The game mode's light brightness: about 400 by day, 2.5 at night. */
	void SetLightBrightness(double Brightness);
	virtual void Tick(float DeltaSeconds) override;

	double LoadRadiusM = 7000;
	double DropRadiusM = 10000;
	double MaxAltitudeM = 6000;

private:
	struct FTile
	{
		int32 LatI = 0, LonI = 0;
		TObjectPtr<USceneComponent> Root;
		TArray<TObjectPtr<UActorComponent>> Parts;
	};
	TMap<int64, FTile> Tiles;
	/** Pieces of loaded tiles still to be made, one a frame. */
	TArray<TFunction<void()>> HandOver;
	void Keep(FTile& Tile, UActorComponent* C);
	int32 Pending = 0, PendingDisk = 0;   // tiles waiting for Overpass, and for their prebuilt file
	TWeakPtr<FOpenTerrainServer> Terrain;
	double Night = 0;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BuildingMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LeafMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> NeedleMaterial;
	UPROPERTY(Transient)
	TObjectPtr<class UStaticMesh> Sphere;
	UPROPERTY(Transient)
	TObjectPtr<class UStaticMesh> Cone;
	UPROPERTY(Transient)
	TObjectPtr<class UStaticMesh> Cylinder;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BarkMaterial;
	/** Components of every tile, so the garbage collector keeps them. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Owned;
	double NextCheck = 0;

	static int64 Key(int32 LatI, int32 LonI) { return (int64(LatI) << 32) ^ int64(uint32(LonI)); }
	/** Tiles with a prebuilt Overture file, and the building classes the files index into. */
	TSet<int64> Prebuilt;
	TArray<FString> Classes;
	void ReadIndex();
	void Load(int32 LatI, int32 LonI);
	/** Puts one batch of buildings and trees into a tile: heights on the game thread, the mesh on a worker. */
	void Place(int64 TileKey, TSharedRef<struct FCityParsed> Parsed);
	void Drop(FTile& T);
};
