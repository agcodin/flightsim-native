#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Obstacles.generated.h"

class FOpenTerrainServer;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UStaticMesh;
struct FAirport;

/**
 * Tall obstacles round an airport from OpenStreetMap: masts, communication towers, chimneys and
 * wind turbines within 15 km. Each is built from boxes at its tagged height (or a usual height
 * for its kind). Those over 60 m are banded aviation orange and white, as obstruction marking
 * calls for, and those over 45 m carry red obstruction lights at night. They are steady below
 * 150 m and flash above it, and on every wind turbine. Control towers that the map doesn't tag as
 * buildings (SFO's and Heathrow's) come this way too, and look like the airports' own.
 */
UCLASS()
class FLIGHTSIM_API AObstacleActor : public AActor
{
	GENERATED_BODY()

public:
	AObstacleActor();
	void Init(TSharedPtr<FOpenTerrainServer> InTerrain, const FAirport& Airport);
	void SetLightBrightness(double Brightness);
	virtual void Tick(float DeltaSeconds) override;

	struct FObstacle
	{
		double Lat = 0, Lon = 0, HeightM = 0;
		uint8 Kind = 0;   // 0 mast, 1 tower, 2 chimney, 3 wind turbine, 4 control tower
	};
	/** The obstacles in an Overpass answer, tallest first. */
	static TArray<FObstacle> Parse(const FString& Json);

private:
	void Build();
	TWeakPtr<FOpenTerrainServer> Terrain;
	TArray<FObstacle> Obstacles;
	struct FTowerTop { FVector CabFloor, Up; };
	TArray<FTowerTop> TowerTops;     // the ones drawn here, in the actor's frame
	double TowerClock = 0;
	TArray<FVector2D> DrawnTowers;   // longitude and latitude of the control towers the airport draws
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Mesh;
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Towers;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TowerMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Steady;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Flashing;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Glow;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Dot;
	double Brightness = 400, LightZoom = 0, Clock = 0;
	bool bFlashOn = false;
};
