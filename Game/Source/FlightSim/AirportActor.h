#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AirportActor.generated.h"

class ACesiumGeoreference;
class UProceduralMeshComponent;
struct FAirport;
struct FRunway;

/**
 * An airport's runways built from Game/Data/runways.json: paved surfaces with collision (JSBSim's
 * ground traces land on them) and FAA-style painted markings, namely threshold keys, the runway
 * number and L/C/R letter, centreline dashes, aiming points, touchdown zone bars and edge lines.
 * Taxiways and aprons come from OpenStreetMap, with yellow centrelines and hold-short lines, and so
 * do the buildings, extruded from their outlines.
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

	FString Icao;
	/** False if OpenStreetMap hadn't answered yet, so the game mode builds it again once it has. */
	bool bBuiltWithOsm = false;
};
