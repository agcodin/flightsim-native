#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AirportActor.generated.h"

class ACesiumGeoreference;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FAirport;
struct FRunway;

/**
 * An airport's runways built from Game/Data/runways.json: paved surfaces with collision (JSBSim's
 * ground traces land on them) and FAA-style painted markings, namely threshold keys, the runway
 * number and L/C/R letter, centreline dashes, aiming points, touchdown zone bars and edge lines.
 * Taxiways and aprons come from OpenStreetMap, with yellow centrelines and hold-short lines, and so
 * do the buildings, extruded from their outlines, and the stands, which get jet bridges. Taxiway
 * signs stand at the hold-short lines and before junctions of named taxiways.
 */
UCLASS()
class FLIGHTSIM_API AAirportActor : public AActor
{
	GENERATED_BODY()

public:
	AAirportActor();

	/** Builds the meshes. Every runway must already be resolved (have its heights). */
	void Build(const FAirport& Airport, const ACesiumGeoreference* Geo);

	/** The point Along metres from a runway end towards the other, Across metres to the right and Up above the surface, in world space. */
	static FVector RunwayPoint(const FRunway& Rwy, int32 End, double Along, double Across, double Up, const ACesiumGeoreference* Geo);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	/** OpenStreetMap's buildings on the airfield, extruded; no collision. */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Buildings;

	/**
	 * Runway, approach and taxiway lights, one instanced sphere each: white, green and red.
	 * The material (M_AirportLight) grows them with distance so they stay visible from afar.
	 */
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Lights;

	/** Taxiway sign legends, one per sign face; the sign boards themselves are in Buildings. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UTextRenderComponent>> SignTexts;

	/** How strongly the lights glow: high by day, low at night (set by the game mode). */
	void SetLightBrightness(double Brightness);

	/** Turns each PAPI light red or white for the camera's angle above it. */
	virtual void Tick(float DeltaSeconds) override;

	FString Icao;
	/** False if OpenStreetMap hadn't answered yet, so the game mode builds it again once it has. */
	bool bBuiltWithOsm = false;

private:
	enum ELight : int32 { White, Green, Red, NumColours };
	/** One PAPI box: white above its angle, red below. Both instances exist; one is shrunk to nothing. */
	struct FPapi
	{
		FVector Pos, Up;
		double AngleDeg;
		int32 WhiteIndex, RedIndex;
		bool bWhite;
	};
	TArray<FPapi> Papis;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> LightMaterials;
	double LightBrightness = 30;
};
