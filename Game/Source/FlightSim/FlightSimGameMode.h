#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FlightSimGameMode.generated.h"

class AAirportActor;
class FOpenTerrainServer;

/**
 * Sets up the world and puts each new player in the first aircraft placed in the level.
 *
 * At start it lines the aircraft up on -Airport= (ICAO, default KSFO) runway -Runway= (default
 * 28L, else the longest), moving both georeferences there. Without a Cesium ion token (or with
 * -OpenWorld) the globe is open data: terrain from FOpenTerrainServer and Esri World Imagery.
 * Airports within 40 km of the aircraft get runways built as it flies. -Time= sets the local
 * solar time in hours (default: the level's sun, 13:00).
 */
UCLASS()
class FLIGHTSIM_API AFlightSimGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFlightSimGameMode();

	/** Data credits for the HUD; empty when Cesium ion supplies the world (it shows its own). */
	FString Attribution() const;

	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

protected:
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

private:
	void SetUpWorld();
	void UpdateAirports();
	AAirportActor* SpawnAirport(const struct FAirport& Airport);

	TSharedPtr<FOpenTerrainServer> Terrain;
	TMap<FString, TObjectPtr<AAirportActor>> Airports;
	TSet<FString> Resolving;
	FTimerHandle AirportTimer;
	bool bOpenWorld = false;

	/** Sets the sun for -Time= and picks light brightness and camera exposure for the sun's height. */
	void SetUpTimeOfDay(double Lon);
	double LightBrightness = 30;
	double ExposureMin = 12, ExposureMax = 15;   // EV100 for auto exposure
};
