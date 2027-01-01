#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Containers/Ticker.h"
#include "FlightSimGameMode.generated.h"

class AAirportActor;
class FOpenTerrainServer;

/**
 * Sets up the world and puts each new player in the first aircraft placed in the level.
 *
 * At start it lines the aircraft up on -Airport= (ICAO, default KSFO) runway -Runway= (default
 * 28L, else the longest), moving both georeferences there. Without a Cesium ion token (or with
 * -OpenWorld) the globe is open data: terrain from FOpenTerrainServer and Esri World
 * Imagery, or pictures from FOpenImageryServer with -OpenImagery.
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

	/**
	 * The runway end the aircraft at Location heading HeadingDeg is best lined up for: one of the
	 * built airports' within 40 km ahead, facing within 60 degrees of the heading. False if none.
	 */
	bool FindApproachRunway(const FVector& Location, double HeadingDeg, struct FApproachRunway& Out) const;
	/** That airport's runway end as an approach target; false until its runway heights are known. */
	bool ApproachFor(const FString& Icao, int32 Runway, int32 End, struct FApproachRunway& Out) const;
	/** True when the game takes a runway end to have no ILS, only an RNAV (GPS) approach (see MakeApproach). */
	static bool IsRnavOnly(const struct FAirport& Airport, const struct FRunway& Rwy);

	/** The airport whose stand an aircraft with its nose at Nose is parked on, and the stand; null if none. */
	AAirportActor* StandUnder(const FVector& Nose, const FVector& Forward, int32& Stand) const;
	/**
	 * Moves both georeferences' origin to this point, so Unreal's axes are level there again, and
	 * carries the airports, city and lights with the change. The world is flat around the origin
	 * only: 11,000 km from it (New York to Delhi) "up" leans about 100 degrees, which turned the
	 * chase camera on its side and broke the airport's build.
	 */
	void RecentreWorld(double Lat, double Lon);

	/**
	 * A taxi route from the point to the departure runway's end, as a path of lon/lat points and
	 * text such as "28L VIA A B M2". False if there's no taxiway data or no connection.
	 */
	bool PlanTaxi(double Lat, double Lon, TArray<FVector2D>& LonLatPath, FString& Text) const;
	/**
	 * After landing: the route from here to a free gate at the nearest airport built for the player's
	 * aircraft, or to a remote stand of its size. False if it has neither.
	 */
	bool PlanTaxiToGate(double Lat, double Lon, TArray<FVector2D>& LonLatPath, FString& Text) const;
	/** Changes -Gate= to the nearest stand built for the player's aircraft if it names one that is not. */
	void FitStartGate(const FAirport& Airport);

	/** The gate ground control has given the player at this airport, or empty. */
	FString GetArrivalGate(const FString& Icao) const { return ArrivalIcao == Icao ? ArrivalGate : FString(); }
	/** The departure airport and runway end that taxi routes and the take-off clearance use. */
	void GetDeparture(FString& Icao, FString& Ident, double& Lat, double& Lon) const { Icao = DepartureIcao; Ident = DepartureIdent; Lat = DepartureLat; Lon = DepartureLon; }

	virtual void StartPlay() override;
	/** F10: back to the start menu, with the settings of this flight filled in. */
	void ReturnToMenu();
	bool IsMenuShown() const { return Menu.IsValid(); }
	/** Starts again with this setup: the command line takes its flags and the level reloads. */
	void Fly(const struct FFlightSetup& Setup);
	/** The light level now: 400 by day, 2.5 at night. */
	double GetLightBrightness() const { return LightBrightness; }
	/** How many stops darker the day is under the clouds, 0 with a clear sky. */
	double GetCloudEv() const { return CloudEv; }
	/** Starts a new flight with these setup flags (a training scenario, a resumed flight or a replay) on the game's own command line. */
	void FlyWith(const FString& SetupArgs);
	/** The setup flags in a command line: what a replay or a saved flight needs to start the same way. */
	static FString SetupFlagsOf(const FString& Cmd);
	/** Carries on with a flight saved by the Session panel; false if the file can't be read. */
	bool ResumeSavedFlight(const FString& Path);
	/** Restarts with the recording's setup and replays it; false if it can't be read. */
	bool ReplayRecording(const FString& Path);
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

protected:
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

private:
	void SetUpWorld();
	void UpdateAirports();
	/** Builds the next airport that is ready, one per call, so two never land in the same frame. */
	void BuildNextAirport();
	/** Re-centres the world under the aircraft once it is far from the origin (in the air only). */
	void CheckRecentre();
	AAirportActor* SpawnAirport(const struct FAirport& Airport);
	/** A runway end as an approach target. The runway must be resolved. */
	static FApproachRunway MakeApproach(const struct FAirport& Airport, const struct FRunway& Rwy, int32 End, const class ACesiumGeoreference* Geo);

	TSharedPtr<FOpenTerrainServer> Terrain;
	/** The start menu, shown when the game starts without setup flags, or with -ShowMenu. */
	void ShowMenu();
	TSharedPtr<class SWidget> Menu;
	/** The in-flight panels down the left edge (not with -NoPanels). */
	void ShowPanels();
	TSharedPtr<class SFlightPanels> Panels;
public:
	class SFlightPanels* GetPanels() const { return Panels.Get(); }
private:
	TSharedPtr<class SWorldMap> WorldMap;
	TSharedPtr<class SWidget> WorldMapHolder;
	bool bWorldMapOpen = false;
	FTSTicker::FDelegateHandle MenuTicker;
	TMap<FString, TObjectPtr<AAirportActor>> Airports;
	TSet<FString> Resolving;
	TArray<FString> ReadyAirports;   // resolved, waiting for BuildNextAirport (still in Resolving)
	FTimerHandle AirportTimer, AirportBuildTimer;
	bool bOpenWorld = false;

	/** Sets the sun for -Time= and picks light brightness and camera exposure for the sun's height. */
	void SetUpTimeOfDay(double Lon);
	/** The day-night cycle: the clock runs with the aircraft's sim rate (stopped while paused, or
	 *  with -FreezeTime), the sun moves with it, and the lights and exposure follow the sun's height
	 *  where the aircraft is. Called on a timer once a real second. */
	void UpdateDayCycle();
	/** Points the sun for the clock and sets the light levels for its height at the aircraft. With
	 *  bPush the new levels go out to the aircraft, the airports and the city. */
	void ApplySun(bool bPush);
	/** Draws the world at fewer pixels while the GPU can't keep up 60 fps. On a timer ten times a second. */
	void HoldFrameRate();
	double GpuMs = 10.0, ResolutionSince = 0.0;
	int32 ResolutionStep = 0;
	UPROPERTY()
	TObjectPtr<class UVolumetricCloudComponent> CloudLayer;
	FTimerHandle DayTimer, ResolutionTimer;
	bool bDayCycle = true;
	double DayLastReal = -1, DayLogClock = 1800;   // the first Day line at the start
	double SunDayIntensity = -1, CloudSunFactor = 1, CloudEv = 0;
	double PushedBrightness = -1, PushedExposure = -100;
	/** How much of the sky the cloud layer leaves clear, for the stars: 1 with no clouds, 0 overcast. */
	double SkyClear = 1;
	/** The night sky (M_NightSky on a sphere 1,000 km across round the camera), hidden by day. */
	/** Every aircraft type's model and gear clip, kept loaded so AI traffic never waits on the disk. */
	UPROPERTY() TArray<TObjectPtr<UObject>> AircraftAssets;
	UPROPERTY() TObjectPtr<class AStaticMeshActor> NightSky;
	/** The night's faint light on the ground, and its strength in lux. */
	UPROPERTY()
	TObjectPtr<class ADirectionalLight> NightGlow;
	double NightGlowLux = 0.1;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> NightSkyMaterial;
	void UpdateNightSky(const FVector& Up, double Night);
public:
	/** Local solar time (hours) at a longitude, from the game's clock. -1 before the sun is set. */
	double LocalSolarHours(double Lon) const;
	bool IsTimeFrozen() const { return !bDayCycle; }
	/** The full-screen world map beside the panel buttons (F9, or the Map and Flight panels). */
	void ToggleWorldMap();
	bool IsWorldMapOpen() const { return bWorldMapOpen; }
	void SetTimeFrozen(bool bFrozen) { bDayCycle = !bFrozen; DayLastReal = -1; }
private:
	double ClockTimeZone = 0;
	/** Clouds from -Clouds=BKN015 (METAR cover and base in hundreds of feet) and fog from -Visibility=metres. */
	void SetUpWeather(double RunwayHeightM);
	/** A runway end for -Runway=AUTO: one of those long enough for the aircraft and into the wind. */
	static FString PickRunway(const struct FAirport& Airport);
	double LightBrightness = 30;
	/** Picks this flight's taxi routes and arrival gate (-VaryTaxi=N to set it). 0 takes the shortest way and the
	 *  gate the flight left from, as the flight tests need. */
	uint32 TaxiSeed = 0;
	mutable FString ArrivalIcao, ArrivalGate;
	/** The departure runway end, which taxi routes lead to. */
	FString DepartureIcao, DepartureIdent;
	double DepartureLat = 0, DepartureLon = 0;
	/** The low fog layer's depth in metres, 0 without one. */
	double GroundFogDepthM = 0;
	double ExposureMin = 12, ExposureMax = 15, DeckExposureMin = 12.8;   // EV100 for auto exposure
};
