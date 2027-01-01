#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Components/PoseableMeshComponent.h"
#include "InputActionValue.h"
#include "AircraftSystems.h"
#include "GeoData.h"
#include "AircraftPawn.generated.h"

class UAnimSequence;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UJSBSimMovementComponent;
class USpringArmComponent;

/** A poseable mesh that takes bone transforms relative to the parent bone. */
UCLASS()
class FLIGHTSIM_API UAircraftMeshComponent : public UPoseableMeshComponent
{
	GENERATED_BODY()

public:
	void SetLocalBoneTransform(int32 BoneIndex, const FTransform& Transform);
};

/**
 * An animation clip keyed by position (frame 0 to 100 maps to p 0 to 1), sampled once so the game
 * can scrub it from the sim state every frame. Holds only the bones the clip actually moves, so
 * several clips can pose one mesh without fighting over the others' bones.
 */
struct FPositionClip
{
	static constexpr int32 NumSamples = 101;
	TArray<int32> Bones;
	TArray<TArray<FTransform>> Samples; // [bone][sample]

	bool Build(const UAnimSequence* Sequence, const USkeletalMesh* Mesh);
	void Apply(UAircraftMeshComponent* Mesh, double P) const;
};

/** A runway end to fly to, for the approach mode, the ILS display and the flight tests. */
struct FApproachRunway
{
	FVector Threshold = FVector::ZeroVector;   // world space, on the surface
	FVector Along = FVector::ForwardVector, Up = FVector::UpVector;
	double HeadingDeg = 0;                     // true
	double LengthM = 0;                        // from the threshold to the far end
	double WidthM = 45;
	FString Name;                              // "KSFO 28L"
	bool bValid = false;
	bool bRnav = false;                        // no ILS: an RNAV (GPS) approach to LNAV/VNAV minimums
};

/** The autopilot's targets and modes, for the flight display. */
struct FAutopilot
{
	bool bOn = false;            // flies the elevator, ailerons and rudder
	bool bAutoThrottle = false;  // holds SpeedKts with the thrust levers
	bool bApproach = false;      // APP: localizer at once, glideslope once it is reached from below
	bool bGlideslope = false, bFlare = false, bRollout = false;
	double HeadingDeg = 0, AltitudeFt = 0, SpeedKts = 0;
	bool bLnav = false;          // LNAV: steers along the route's legs instead of holding HeadingDeg
	bool bVnav = false;          // VNAV: sets AltitudeFt from the route's altitudes and the cruise altitude
	double CruiseFt = 0;
};

/** A point on the route: an airport (its reference point) or a latitude and longitude, with an optional altitude to cross at. */
struct FWaypoint
{
	FString Name;
	double Lat = 0, Lon = 0;
	double AltitudeFt = -1;   // the autopilot's altitude once this leg is active; -1 keeps it
	char AltKind = 0;         // 0 at AltitudeFt, 'A' at or above it, 'B' at or below it
	double SpeedKts = 0;      // a speed limit until the waypoint is passed; 0 none
	bool bHold = false;       // LNAV holds here (right turns, 1 minute legs) until told to go on
	bool bAirport = false;
	double ElevationFt = 0;   // airports only
};

/**
 * An airliner flown by JSBSim. The skeletal mesh's clips (flaps, spoilers, gear, ailerons, elevator,
 * rudder and fans) are scrubbed from JSBSim's surface and gear positions each frame.
 */
UCLASS()
class FLIGHTSIM_API AAircraftPawn : public APawn
{
	GENERATED_BODY()

public:
	AAircraftPawn();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	// For the flight display.
	double GetThrottle() const { return Throttle; }
	double GetFlapLeverDeg() const { return FlapDetentsDeg[FlapDetent]; }
	int32 GetFlapDetent() const { return FlapDetent; }

	/** The load. The plan is what the crew asked for. On the ground and stopped, passengers board or
	 *  leave at 20 a minute, cargo moves at 1.5 t a minute and the fuel truck pumps a tonne or so a minute
	 *  until what is aboard matches it (faster at a raised sim rate). -Pax=, -CargoKg= and -FuelKg= set
	 *  it at the start, when it is aboard at once. Negative keeps that part as it is. */
	void SetLoadPlan(int32 Pax, double CargoKg, double FuelKg);
	int32 GetPlanPax() const { return PlanPax; }
	double GetPlanCargoKg() const { return PlanCargoKg; }
	double GetPlanFuelKg() const { return PlanFuelKg; }
	double GetAboardPax() const { return AboardPax; }
	double GetAboardCargoKg() const { return AboardCargoKg; }
	double GetFuelKg() const;
	double GetFuelCapacityKg() const;
	double GetTankKg(int32 Tank) const;
	double GetGrossWeightKg() const { return GrossKg; }
	double GetZeroFuelWeightKg() const { return GrossKg - GetFuelKg(); }
	/** Fuel burned per hour, from how fast the tanks have emptied over the last few seconds. */
	double GetFuelFlowKgH() const { return FuelFlowKgH; }
	/** The slowest the autothrottle flies off the approach: the type's approach speed scaled for the
	 *  weight and flaps (0 for light aircraft). */
	double GetMinManoeuvreKts() const;
	/** Boarding, unloading or fuelling is going on. */
	bool IsLoading() const { return bLoading; }
	/** Finishes the load plan at once (passengers, cargo and fuel), on the ground. */
	void LoadInstantly();
	/**
	 * The ground services (AAirportActor::EService bits). At a stand the jet bridge, ground power,
	 * fuel truck, baggage loaders, catering and chocks come and go one by one, and boarding, the
	 * holds and fuelling each wait for their own; away from a stand only ground power works.
	 */
	uint32 GetGroundServices() const;
	void SetGroundService(uint32 Items, bool bOn);
	/** Stopped on the ground, where the services can come. */
	bool CanCallGroundServices() const;
	/** "VIDP stand 12" for the stand the aircraft is parked on, or empty away from one. */
	FString GetServiceStandName() const;
	bool ServiceStandHasBridges() const;
	/** Fuel for a trip of this many nautical miles at the type's cruise burn and speed, with 5% extra,
	 *  45 minutes' reserve and 300 kg (or a tenth of an hour's burn) to taxi. */
	double PlanTripFuelKg(double DistanceNm) const;
	/** The route's length from here through its waypoints, nautical miles (0 without a route). */
	double RouteRemainingNm() const;
	/** The flap lever's detent, 0 (up) to 1 (the last one). */
	double GetFlapLeverFraction() const { return FlapDetentsDeg.Num() > 1 ? double(FlapDetent) / (FlapDetentsDeg.Num() - 1) : 0.0; }
	/** True in the cockpit (nose camera) view. */
	bool IsCockpitView() const;
	/** The cockpit control under the mouse cursor, or INDEX_NONE. */
	int32 GetHoveredControl() const { return HoveredControl; }
	const class UCockpitComponent* GetCockpit() const { return Cockpit; }
	/** The lower centre display's page, picked with the DISPLAY SELECT buttons (ENG, FUEL, ELEC, ...). */
	const FString& GetLowerPage() const { return LowerPage; }
	/** The CANC button hid the cautions on EICAS (RCL or a new caution shows them again). */
	bool AreCautionsCancelled() const { return bCautionsCancelled; }
	/** Counts presses of MASTER WARNING and MASTER CAUTION, which silence the warning of the moment. */
	int32 GetMasterResets() const { return MasterResets; }
	bool IsFireTest() const;
	double GetMinimumsFt() const { return MinsFt; }
	double GetVsSelFpm() const { return VsSelFpm; }
	double GetBaroInHg() const { return bBaroStd ? 29.92 : BaroInHg; }
	bool IsBaroStd() const { return bBaroStd; }
	void SetBaroStd(bool bStd) { bBaroStd = bStd; }
	void SetBaroInHg(double InHg) { BaroInHg = FMath::Clamp(InHg, 28.0, 31.5); bBaroStd = false; }
	/** The local altimeter setting, from the METAR (-Altimeter=) or the standard 29.92. */
	static double GetQnhInHg();
	/** How far the altimeter reads above the true altitude with the present setting: about 925 ft per inch. */
	double GetBaroErrorFt() const { return (GetBaroInHg() - GetQnhInHg()) * 925.0; }
	/** Height above sea level as the altimeter shows it, which the autopilot holds. */
	double GetIndicatedAltFt() const;
	/** The transition altitude: 18,000 ft in the Americas, 6,000 ft elsewhere (a common value in Europe and Asia). */
	double GetTransitionAltFt() const;
	/** The baro setting wants changing: QNH set above the transition altitude, or STD below it on the way down. */
	bool IsBaroWrong() const;
	bool IsJettisoning() const { return bJettisoning; }

	/**
	 * Failures (FAircraftSystems::EFailure). Engine failures, the stuck gear and fuel leaks work on
	 * every jet and the Cessna; fires, generators, hydraulics and decompression need the 777's systems.
	 */
	bool CanFail(int32 F) const;
	void SetFailure(int32 F, bool bOn);
	bool IsFailed(int32 F) const { return F >= 0 && F < FAircraftSystems::FailCount && Systems.Failed[F]; }
	/** Lowers the gear by gravity, whatever the lever or a stuck gear says (ALTN GEAR on the 777). */
	void AltnGearDown();
	bool IsGearDisagree() const { return bGearDisagree; }
	/** The GPWS look-ahead: 0 clear, 1 terrain ahead within 40 s (TERRAIN), 2 within 20 s (PULL UP). */
	int32 GetTerrainAlert() const { return TerrainAlert; }
	/** Losing headwind fast near the ground: the WINDSHEAR warning. */
	bool IsWindshear() const { return bWindshear; }
	/** The captain's air data and attitude are lost: the ADIRU has failed and AIR DATA ATT isn't at ALTN. */
	bool IsAirDataLost() const;
	/** Random failures in flight: one on average every this many minutes, or 0 for none. */
	double RandomFailureMinutes = 0;
	/** A fire burning (or the fire test): the FIRE light, the bell and the red warning. */
	bool IsFireWarning() const;
	/** Each main gear's brake temperature, deg C, and whether its fuse plugs have melted. */
	double GetBrakeC(int32 Side) const { return BrakeC[FMath::Clamp(Side, 0, 1)]; }
	bool IsFusePlugMelted(int32 Side) const { return bFusePlug[FMath::Clamp(Side, 0, 1)]; }
	/** A flight deck control's own position by name (see UCockpitComponent::GetPosition), -1 if none. */
	int32 GetCockpitPosition(const TCHAR* Name) const;
	/** A generic control's position on a panel whose name contains Panel, by index and by name. */
	int32 GetCockpitPositionOn(const TCHAR* Panel, const TCHAR* Name) const;
	FString GetCockpitPositionNameOn(const TCHAR* Panel, const TCHAR* Name) const;
	/** The VHF L receive volume on the audio panels, 0 to 1 (the ATC radio is VHF L). */
	float GetRadioVolume() const;
	/** A VHF radio's active frequency in MHz (0 left, 1 centre, 2 right). The HUD's ATC tunes VHF L and follows what is dialled on it. */
	/** Magnetic variation where the aircraft is, east positive (refreshed every 2 s). */
	double GetMagVar() const { return MagVarDeg; }
	/** A true heading as the magnetic one the displays, the heading select and ATC use. */
	double ToMag(double TrueDeg) const { return Geo::ToMagnetic(TrueDeg, MagVarDeg); }
	/** A true heading as the flight deck shows it: magnetic, or true with the HDG REF switch at TRUE. */
	double ToRef(double TrueDeg) const { return GetCockpitPositionNameOn(TEXT("GND PROX"), TEXT("HDG REF")) == TEXT("TRUE") ? FMath::Fmod(TrueDeg + 720.0, 360.0) : ToMag(TrueDeg); }
	double GetVhfActive(int32 R) const { return VhfActive[FMath::Clamp(R, 0, 2)]; }
	void SetVhfActive(int32 R, double Mhz) { VhfActive[FMath::Clamp(R, 0, 2)] = Mhz; }
	/** The same for the interphone (VOL INT), which carries the cabin crew. */
	float GetInterphoneVolume() const;
	/** A pilot's audio panel has VHF L selected to transmit on. */
	bool CanTransmitVhfL() const;
	/** The cabin's spoken lines the flight deck asks for (PA, cabin call, evacuation); the HUD speaks them. */
	TArray<FString>& GetCabinSpeech() { return CabinSpeech; }
	double GetTillerDeg() const { return TillerDeg; }
	int32 GetPrintCount() const { return Printed; }
	/** The flight deck screens' brightness, 0 to 1 in fifths (0.6 normal). */
	float GetDisplayBrightness() const;
	void SetDisplayBrightness(float Level);
	/** The battery, power, fuel and engine start systems, or null when this flight deck has no switches for them. */
	const FAircraftSystems* GetSystems() const { return bSystems ? &Systems : nullptr; }
	/** Whether a jet bridge is docked at left entry door Door (0 the first) where the aircraft is parked. */
	bool IsBridgeDocked(int32 Door) const;
	/** The flight began cold and dark at a gate. */
	bool IsColdDarkStart() const { return bColdDarkStart; }
	/** Ground power is still plugged in. */
	bool HasGroundPower() const { return bGroundPower; }
	/** The aircraft flown (-Aircraft=777, 737, A320 or C172). */
	const struct FAircraftType& GetType() const;
	/** Engine E's N1, or for a piston engine its rpm as a share of 2700. */
	double GetEngineN1(int32 E) const;
	bool AreReversersDeployed() const { return bReverse; }
	/** Autobrake setting: 0 off, 1 to 4, 5 MAX (Y cycles it), and whether it is braking now. */
	int32 GetAutobrake() const { return Autobrake; }
	bool IsAutobraking() const { return bAutobrakeActive; }
	static const TCHAR* AutobrakeName(int32 Level);
	/** The speedbrake lever is armed to raise the ground spoilers at touchdown. */
	bool IsSpeedbrakeArmed() const { return bSpeedbrakeArmed; }
	/** Where the controls are, -1 to 1: elevator (positive nose down), aileron (right), rudder (right). */
	double GetElevatorCmd() const { return Elevator; }
	double GetAileronCmd() const { return Aileron; }
	double GetRudderCmd() const { return Rudder; }
	// For the panels: the same as the keys.
	void CycleAutobrake() { Autobrake = (Autobrake + 1) % 6; }
	void SetAutobrake(int32 Level) { Autobrake = FMath::Clamp(Level, 0, 5); }
	void ToggleSpeedbrake() { OnSpeedbrakeToggle(); }
	void ToggleSpeedbrakeArm() { bSpeedbrakeArmed = !bSpeedbrakeArmed; }
	void CentreControls();
	void ToggleAutopilot() { OnAutopilotToggle(); }
	void ToggleApproach() { OnApproachToggle(); }
	void ToggleLnav() { OnLnavToggle(); }
	void ToggleVnav() { OnVnavToggle(); }
	void CallRadio() { OnRadioCall(); }
	void RequestAtis() { OnAtis(); }
	void ToggleMap() { OnMapToggle(); }
	void CycleMapRange() { OnMapRange(); }
	void ToggleCamera() { OnCameraToggle(); }
	void TogglePause() { OnPauseToggle(); }
	void CycleSimRate() { OnSimRate(); }
	void ToggleHelp() { OnHelp(); }
	void PlanTaxiRoute() { OnTaxiRoute(); }
	void ToggleLandingLights() { OnLandingLightsToggle(); }
	void ToggleGear() { OnGearToggle(); }
	void FlapsUp() { OnFlapsUp(); }
	void FlapsDown() { OnFlapsDown(); }
	void TogglePushback() { OnPushbackToggle(); }
	void ToggleParkingBrake() { OnParkingBrakeToggle(); }
	void SetVolume(float V);
	float GetVolume() const { return Volume; }
	/** Adds to the autopilot's targets, as the target keys do. */
	void NudgeAutopilot(double HeadingDeg, double AltitudeFt, double SpeedKts);
	/** Replaces the route (the same text as -Route=); LNAV starts again from the first waypoint. */
	void SetRouteText(const FString& Text);
	const FString& GetRouteText() const { return RouteText; }
	void SetCruiseFt(double Ft) { AP.CruiseFt = Ft; }

	/**
	 * Flies a planned flight (FlightPlan.h). On a runway of the departure airport, lined up and
	 * stopped, it takes off; airborne it engages the autopilot at once. LNAV and VNAV fly the
	 * route, then approach control vectors the aircraft onto the ILS and the autoland lands it.
	 * Moving the stick or yoke during the take-off hands the controls back.
	 */
	void StartFlight(const struct FPlannedFlight& NewPlan);
	void StopFlight();
	bool IsOnFlight() const { return Flight != EFlight::Off; }
	/** On the planned route before the arrival fix: its approach control calls when it gets there. */
	bool IsPlannedEnroute() const { return Flight == EFlight::Takeoff || Flight == EFlight::Enroute || Flight == EFlight::Taxi; }
	/** The planned flight is on its runway, about to roll or rolling: the tower clears it. */
	bool IsLinedUpForFlight() const { return Flight == EFlight::Takeoff || (Flight == EFlight::Taxi && LinedUpFor > 0.0); }
	const struct FPlannedFlight* GetPlannedFlight() const { return Plan.Get(); }
	/** One line for the Flight panel: the phase and what comes next. */
	FString GetFlightStatus() const;
	/** A controller's call for the HUD's radio; "{CS}" stands for the callsign. */
	struct FAtcCall { FString Station, Text, Readback; };
	/** The calls made since the last time, oldest first. */
	TArray<FAtcCall> TakeAtcCalls() const { TArray<FAtcCall> Out = MoveTemp(AtcCalls); AtcCalls.Reset(); return Out; }
	/** The big map: the HUD draws the moving map across most of the screen. */
	bool IsBigMap() const { return bBigMap; }
	/** Taxiways, aprons, buildings and stands on the maps and the cockpit ND (off for speed at big airports). */
	bool ShowsMapTaxiways() const { return bMapTaxiways; }
	void ToggleMapTaxiways() { bMapTaxiways = !bMapTaxiways; }
	void ToggleBigMap() { bBigMap = !bBigMap; bShowMap = true; }

	/** Starts on final instead of on the runway: airborne at SpeedKts on a 3 degree path, gear down, flaps 30. Call before BeginPlay. */
	void SetApproachStart(double SpeedKts);
	/** Auto exposure limits (EV100) for the cameras: held to daylight by day, opened up at night. The flight deck has its own lower limit. */
	void SetExposureRange(double MinEV, double MaxEV, double DeckMinEV);
	/**
	 * Wind from FromDeg (true) at Kts measured 10 m up, stronger with height; gusts of up to
	 * GustKts more; turbulence as JSBSim's MIL-F-8785C severity (0 none, 3 light, 4 moderate, 6 severe).
	 */
	void SetWeather(double FromDeg, double Kts, double GustKts, int32 TurbulenceSeverity);
	/** The wind at the aircraft now: from (degrees true) and speed (knots). */
	void GetWind(double& FromDeg, double& Kts) const { FromDeg = WindFromDeg; Kts = WindNowKts; }
	/** The wind as set, 10 m up, as a tower reports it: from (degrees true), knots and gusts (0 if none). */
	void GetSurfaceWind(double& FromDeg, double& Kts, double& Gust) const { FromDeg = WindFromDeg; Kts = WindKts; Gust = GustKts > 0 ? WindKts + GustKts : 0; }
	/** The runway the ILS display and the approach mode use (the start runway, or the one X picks). */
	void SetApproachRunway(const FApproachRunway& Runway) { Approach = Runway; }
	const FApproachRunway& GetApproachRunway() const { return Approach; }
	const FAutopilot& GetAutopilot() const { return AP; }
	/** The route from -Route= and the waypoint LNAV is flying to (Route.Num() once it is done). */
	const TArray<FWaypoint>& GetRoute() const { return Route; }
	int32 GetActiveWaypoint() const { return ActiveWp; }
	/** Direct to a waypoint: one on the route (the legs before it are dropped), or a navaid or airport put in ahead of the active one. */
	bool DirectTo(const FString& Name);
	/** Hold at the active waypoint (true), or go on along the route after the next pass of the fix (false). */
	void SetHoldAtActive(bool bHold);
	/** True while LNAV is flying a holding pattern. */
	bool IsHolding() const { return HoldPhase > 0 || (Route.IsValidIndex(ActiveWp) && Route[ActiveWp].bHold && AP.bLnav); }
	/** A new arrival runway at the destination of a planned flight (an ident such as 28R); false if it has none such. */
	bool ChangeArrivalRunway(const FString& Ident);
	/** "ILS" or "RNAV" for the planned flight's arrival runway, as ATC clears it. */
	FString ArrivalApproachKind() const;
	/** The speed VNAV allows now: the active waypoint's limit and 250 kt below 10,000 ft; 0 for none. */
	double GetVnavSpeedLimitKts() const;
	/** The vertical situation display under the ND's map: the Options panel, or -Vsd. */
	bool IsVsdShown() const { return bVsd; }
	/** The transponder's code, and setting it (the ATC panel, for decks without the knobs). */
	int32 GetSquawk() const { return XpdrCode; }
	void SetSquawk(int32 Code) { XpdrCode = Code; }
	/** The runways' condition from the weather (-RunwayCondition=dry|wet|snow|ice, else -Precip=): 0 dry, 1 wet, 2 snow, 3 ice. */
	static int32 GetRunwayCondition();
	/** Thunder from a flash this many kilometres off. */
	void Thunder(float DistanceKm) const;
	/** "wet", "snow" or "ice" (empty when dry), and the braking action a controller would report. */
	static FString RunwayConditionText();
	static FString BrakingActionText();
	/** A go-around: off the approach, climbing straight ahead to 3,000 ft above the field; a planned flight is vectored round again. */
	void GoAround();
	/** Requests for ATC from the ATC panel: another runway, or a visual approach. */
	void RequestRunway(const FString& Ident) { RequestedRunway = Ident.TrimStartAndEnd().ToUpper(); ++RunwayRequests; }
	void RequestVisual() { ++VisualRequests; }
	int32 GetRunwayRequests() const { return RunwayRequests; }
	int32 GetVisualRequests() const { return VisualRequests; }
	const FString& GetRequestedRunway() const { return RequestedRunway; }
	/** Every AI aircraft near and far: the airport traffic and the cruise traffic. */
	TArray<struct FTrafficInfo> GetAllTraffic() const;
	/** TCAS: 2 for the aircraft of a resolution advisory, 1 for a traffic advisory, 0 otherwise. */
	int32 GetTcasLevel(const FString& Callsign) const { const int32* L = TcasLevels.Find(Callsign); return L ? *L : 0; }
	/** The resolution advisory: +1 climb, -1 descend, 0 none; and the required vertical speed. */
	int32 GetTcasRa() const { return TcasRa; }
	bool IsTcasTa() const { return bTcasTa; }
	bool IsTcasClearOfConflict() const { return GetWorld() && GetWorld()->GetTimeSeconds() < TcasClearUntil; }
	/** The G1000 MFD's flight plan page, and its cursor (a route index). */
	bool IsG1000FplShown() const { return bG1000Fpl; }
	int32 GetFmsCursor() const { return FmsCursor; }
	void ToggleVsd() { bVsd = !bVsd; }
	/** A waypoint's constraint as the legs page writes it, such as "6000A /250"; empty for none. */
	static FString ConstraintText(const FWaypoint& W);
	/** The planned flight's departure and destination ICAO codes, empty without one. */
	FString GetPlannedFrom() const;
	FString GetPlannedTo() const;
	/** The highest speed for a flap setting. */
	double FlapLimitKts(int32 Detent) const;
	/** Great-circle distance (m) and initial bearing (degrees true) between two points. */
	static double GreatCircle(double Lat1, double Lon1, double Lat2, double Lon2, double& BearingDeg);
	/**
	 * Parses a route such as "KSFO+37.75,-122.75@6000+37.9,-122.6+KOAK": waypoints split by '+',
	 * each an airport's ICAO code or "lat,lon", optionally with "@feet". Unknown entries are skipped.
	 */
	static TArray<FWaypoint> ParseRoute(const FString& Text);
	/**
	 * ILS deviations in dots (two dots is full scale: 2.5 degrees for the localizer, 0.7 for the
	 * glideslope), positive when the aircraft is right of or above the beam. False with no runway
	 * or once past the threshold.
	 */
	bool GetIlsDeviation(double& LocalizerDots, double& GlideslopeDots) const;
	/** The HUD's warnings turn the stick shaker and the overspeed clacker on and off. */
	void SetWarningTones(bool bShaker, bool bClacker) const { bShakerTone = bShaker; bClackerTone = bClacker; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Aircraft")
	TObjectPtr<UAircraftMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Aircraft")
	TObjectPtr<UJSBSimMovementComponent> FDM;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> ChaseArm;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> NoseCamera;

	/** The view from the nearest airport's control tower, turning to follow the aircraft. */
	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> TowerCamera;
	/** A passenger's eye at a cabin window: behind the left wing, behind the right, ahead of the left wing. */
	UPROPERTY()
	TObjectPtr<UCameraComponent> PaxCamera;
	int32 PaxView = 0;            // 1 to 3 while PaxCamera is in use
	/** View 6: the flight deck camera on the centreline, low, looking up at the overhead panel. */
	bool bOverheadView = false;
	FVector EyeRel = FVector::ZeroVector;   // the captain's eye, the flight deck camera's usual place
	bool HasOverhead() const;
	double PaxYaw = 0, PaxPitch = 0;   // the mouse look on top of the window's own direction
	/** Where and which way the passenger camera for View (3 to 5) looks, in the mesh's space. */
	void PaxEye(int32 View, FVector& At, FRotator& Look) const;
	bool HasCabinWindows() const;
	bool bWantTowerView = false;   // -TowerCam: switch to it once a tower is found
	float ExtLightZoom = 1.0f;
	bool bTowerDetail = false;   // Cesium has the tower view's own camera
	void UpdateTowerDetail();
	void SetView(int32 View);      // 0 chase, 1 flight deck, 2 tower, 3 to 5 passenger windows

	/** The 3D flight deck round the nose camera, shown (and the outside model hidden) in that view. */
	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<class UCockpitComponent> Cockpit;
	double CockpitYaw = 0, CockpitPitch = -12;
	const struct FAircraftType* Type = nullptr;
	/** Sets the mesh, flight model, lights, windows and cockpit for -Aircraft=. Before the FDM starts. */
	void ApplyType();

	/**
	 * Outside lights as glowing spheres (M_AirportLight): red and green nav lights on the wingtips
	 * and a white one on the tail cone, white strobes beside them and red beacons on top of and
	 * under the fuselage. In ExtLight order.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Lights")
	TArray<TObjectPtr<UStaticMeshComponent>> ExtLights;

	/** Point lights that flash with the wingtip strobes and the beacons, to light up what is near. */
	UPROPERTY(VisibleAnywhere, Category = "Lights")
	TArray<TObjectPtr<class UPointLightComponent>> FlashLights;

	/** Two landing lights in the wing roots (L). */
	UPROPERTY(VisibleAnywhere, Category = "Lights")
	TArray<TObjectPtr<class USpotLightComponent>> LandingLights;
	/** The 777's other floodlights, each on its own overhead switch: the logo lights on the
	 *  stabiliser shining up the fin, the wing inspection lights on the fuselage aimed at the wing's
	 *  leading edge and engine, the nose gear's taxi light and the runway turnoff lights in the wing roots. */
	UPROPERTY()
	TArray<TObjectPtr<class USpotLightComponent>> LogoLights;
	UPROPERTY()
	TArray<TObjectPtr<class USpotLightComponent>> WingLights;
	UPROPERTY()
	TArray<TObjectPtr<class USpotLightComponent>> TurnoffLights;
	UPROPERTY()
	TObjectPtr<class USpotLightComponent> TaxiLight;

	/** Lit cabin windows down both sides, shown at night. */
	UPROPERTY(VisibleAnywhere, Category = "Lights")
	TObjectPtr<class UInstancedStaticMeshComponent> Windows;

	/** Matches the airport lights: about 400 by day and 2.5 at night (set by the game mode). */
	void SetLightBrightness(double Brightness);
	bool AreLandingLightsOn() const { return bLandingLights; }
	/** The taxi route the map draws (K plans one from here to the departure runway). */
	void SetTaxiRoute(const TArray<FVector2D>& LonLatPath, const FString& Text) { TaxiPath = LonLatPath; TaxiText = Text; }
	const TArray<FVector2D>& GetTaxiPath() const { return TaxiPath; }
	const FString& GetTaxiText() const { return TaxiText; }
	/** Space pauses the aircraft; Tab steps the simulation rate through 1x, 2x, 4x, 10x and 100x (also -SimRate=). */
	bool IsPaused() const { return bPaused; }
	bool IsOnGroundForHud() const { return IsOnGround(); }
	/** The game mode moved the world's origin: Move takes old Unreal positions to new ones. */
	void OnWorldRecentred(const FTransform& Move);
	double GetSimRate() const { return SimRate; }
	/** Above 4x, something that needs the pilot (a warning, the autopilot letting go, the altitude
	 *  running away, an engine stopping, a fuel caution) puts the sim back to 1x and says why. */
	void DropToRealTime(const TCHAR* Why);
	const FString& GetRealTimeReason() const { return RealTimeReason; }
	double GetRealTimeDropTime() const { return RealTimeDropTime; }
	/** The last touchdown, for the HUD: sink rate, speed, where on the runway, and when (game seconds). */
	struct FLanding
	{
		double Fpm = 0, Kts = 0, Along = 0, Cross = 0, Time = -1;
		FString Runway;
		bool bOnRunway = false;
	};
	const FLanding& GetLastLanding() const { return LastLanding; }

	// The session (FlightSession.cpp): the flight recorder and its replay, the landing's score,
	// the debrief, the logbook, and saving the flight to carry on later.
	struct FRecSample
	{
		float T = 0;
		double Lat = 0, Lon = 0, HeightM = 0, AltFt = 0, AglFt = 0, Cas = 0, Gs = 0, VsFps = 0;
		float Heading = 0, Pitch = 0, Roll = 0, Gear = 0, Throttle = 0, FlapPos = 0;
		/** The attitude against the local east-south-up frame, so it replays the same anywhere. */
		FQuat4f Local = FQuat4f::Identity;
		int32 Flap = 0;
	};
	struct FLandingScore
	{
		int32 Total = -1, Sink = 0, Zone = 0, Centre = 0, Speed = 0;
		FString Grade, Notes;
	};
	/** Scores the last landing out of 100: the sink rate (40), where it touched down (30), how near the centreline (20) and the speed against the approach speed (10). */
	FLandingScore ScoreLanding() const;
	/** After a landing, once the aircraft has slowed below 30 kt: the debrief is ready and the flight is in the logbook. */
	bool IsDebriefReady() const { return bDebriefReady; }
	/** The debrief's lines: times, fuel, the worst g and bank, the warnings heard, the landing and its score. */
	TArray<FString> GetDebrief() const;
	/** The logbook's last Max flights, newest first, and the total hours in it. */
	static TArray<FString> ReadLogbook(int32 Max, double& TotalHours);
	/** The HUD tells the session each new warning, for the debrief. */
	void NoteWarning(const FString& Warning) const;
	/** Saves the flight (setup, position, speed, fuel, configuration and autopilot) to Saved/Flights/Saved.flight; false if it couldn't. */
	bool SaveFlight(FString& OutPath) const;
	/** The recording so far, written to Saved/Flights/Last.fsrec (and a dated copy); false when there is nothing to write. */
	bool WriteRecording(FString& OutPath) const;
	/** Replaying a recording (-FlightReplay=path): the flight model is stopped and the aircraft follows the file. */
	bool IsReplaying() const { return bReplaying; }
	double GetReplayTime() const { return ReplayT; }
	double GetReplayLength() const { return ReplayData.Num() ? ReplayData.Last().T : 0.0; }
	void ReplaySeek(double Seconds) { ReplayT = FMath::Clamp(ReplayT + Seconds, 0.0, GetReplayLength()); }
	/** A resumed flight (-Resume=path): the speed, flaps, gear, fuel and autopilot the game mode read from the file. */
	void SetResumeStart(const TMap<FString, FString>& Saved);
	/** Writes the recording when the flight ends (quitting, a new flight or the menu). */
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	/** Game time of the last tail strike, or -1. */
	double GetTailStrikeTime() const { return TailStrikeTime; }
	/** How many times I has asked for the ATIS; the HUD plays it when this changes. */
	int32 GetAtisRequests() const { return AtisRequests; }
	/** How many times C (call ATC with the next request) has been pressed; the HUD answers each. */
	int32 GetRadioCalls() const { return RadioCalls; }
	/** The map's range: 0 picks it automatically (1 km on the ground, 15 nm in the air), else 1 km, 3 km, 15 nm or 40 nm. O cycles it. */
	int32 GetMapRange() const { return MapRange; }
	/** H shows the list of keys; it also shows for the first 12 s of a flight. */
	bool IsHelpShown() const { return bShowHelp; }
	/** Whether the HUD draws the moving map (M toggles it). */
	bool IsMapShown() const { return bShowMap; }

	/** Position-keyed clips by role: Flaps, Spoilers, Gear, AileronL, AileronR, Elevator, Rudder, Fans. */
	UPROPERTY(EditAnywhere, Category = "Aircraft")
	TMap<FName, TObjectPtr<UAnimSequence>> Clips;

	/** Surface deflection at either end of the aileron, elevator and rudder clips (degrees). */
	UPROPERTY(EditAnywhere, Category = "Aircraft")
	double ClipDeflectionDeg = 30.0;

	/** Flap angle at the end of the Flaps clip (degrees). */
	UPROPERTY(EditAnywhere, Category = "Aircraft")
	double ClipFlapDeg = 30.0;

	/** Fan speed at 100% N1 (GE90-115B). */
	UPROPERTY(EditAnywhere, Category = "Aircraft")
	double FanRpmAtFullN1 = 2355.0;

	/** Flap lever detents (degrees). */
	UPROPERTY(EditAnywhere, Category = "Aircraft")
	TArray<double> FlapDetentsDeg = {0, 1, 5, 15, 20, 25, 30};

protected:
	virtual void BeginPlay() override;

private:
	// Input handlers
	void OnPitch(const FInputActionValue& V) { PitchInput = V.Get<float>(); }
	void OnRoll(const FInputActionValue& V) { RollInput = V.Get<float>(); }
	void OnYaw(const FInputActionValue& V) { YawInput = V.Get<float>(); }
	void OnThrottle(const FInputActionValue& V) { ThrottleInput = V.Get<float>(); }
	void OnBrakes(const FInputActionValue& V) { bBrakesHeld = V.Get<bool>(); }
	void OnLook(const FInputActionValue& V);
	void OnMouseLook(const FInputActionValue& V);
	void OnLookHold(const FInputActionValue& V) { bLookHeld = V.Get<bool>(); }
	void OnClick();
	void OnZoom(const FInputActionValue& V);
	void OnFlapsDown();
	void OnFlapsUp();
	void OnGearToggle();
	void OnSpeedbrakeToggle();
	void OnParkingBrakeToggle();
	void OnLandingLightsToggle();
	/** Flashes the strobes and beacons and dims the windows by day. */
	void UpdateLights(float DeltaSeconds);
	void UpdateSystems(float DeltaSeconds);
	void UpdateLoad(float DeltaSeconds);
	void ApplyPayload();
	void SetFuelKg(double Kg);
	int32 PlanPax = -1;
	double PlanCargoKg = -1, PlanFuelKg = -1;
	double AboardPax = 0, AboardCargoKg = 0;
	bool bLoadApplied = false, bFuelling = false, bLoading = false;
	TWeakObjectPtr<class AAirportActor> ServiceAirport;
	int32 ServiceStand = -1;
	double ServiceLookClock = 0;
	double SvcTestClock = 0;
	// The flight deck's other controls (AircraftCockpit.cpp).
	void SetUpCockpitWiring();
	bool WorkCockpitControl(const struct FCockpitControlTag& T, int32 Steps);
	FString DescribeCockpitControl(const struct FCockpitControlTag& T) const;
	void UpdateCockpitEffects(float DeltaSeconds);
	void DumpCockpitWiring() const;
	/** The overhead's generic switches the systems model reads (bleed isolation, backup generators, P6, air conditioning). */
	void FillCockpitSystemsInputs(FAircraftSystems::FInputs& In) const;
	bool bDumpedControls = false;
	FString LowerPage = TEXT("NAV");
	bool bCautionsCancelled = false;
	int32 CautionsWas = 0, MasterResets = 0;
	double FireTestUntil = -1;
	double BaroInHg = 29.92, MinsFt = 200, VsSelFpm = 0, FuelToRemainKg = -1;
	double TillerDeg = 0;
	TArray<FString> CabinSpeech;
	double NextEvacHorn = 0;
	bool bEvacSilenced = false;
	int32 Printed = 0;
	bool bBaroStd = false, bJettisoning = false;
	bool bGearDisagree = false;
	bool bFailCut[2] = { false, false };   // an engine failure has its fuel cut
	double BrakeC[2] = { 15.0, 15.0 };
	bool bFusePlug[2] = { false, false };
	double FailClock = 0;
	void UpdateFailures(float DeltaSeconds);
	void UpdateBrakeTemps(float DeltaSeconds);
	int32 XpdrCode = 2000, TunedRadio = 0, ChronoState = 0;
	double MagVarDeg = 0, MagVarClock = -1, BounceClock = 0;
	double VhfActive[4] = { 118.300, 121.500, 131.550, 8.879 }, VhfStandby[4] = { 121.900, 121.500, 129.350, 5.598 };
	double ChronoStart = 0, ChronoHeld = 0;
	double LoadClock = 0, StateClock = 0;
	FString RealTimeReason;
	double RealTimeDropTime = -100, FuelDropReal = -1000;
	bool bWatchApWas = false, bWatchRunWas[2] = { true, true }, bWatchFuelWas = false;
	void WatchFastTime();
	void CentrePumpsOnIfFuelled();
	bool bCtrPumpAutoDone = false;
	void ToCurrentFrame(FVector& At, FVector& Dir) const;
	double FuelFlowKgH = 0, FlowFuelKg = -1, FlowClock = 0, GrossKg = 0, GrossClock = 0;
	int32 CentrePriority = -1;
	enum EExtLight : int32 { NavLeft, NavRight, NavTail, StrobeLeft, StrobeRight, StrobeTail, BeaconTop, BeaconBottom, NumExtLights };
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ExtLightMaterials;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WindowMaterial;
	double LightBrightness = 400, LightClock = 0;
	bool bLandingLights = false;
	/** The keyboard roll's return to centre: how far along (0 to 1, -1 when a key is held) and where it began. */
	double RollReleaseT = -1.0, RollReleaseFrom = 0.0;
	FAircraftSystems Systems;
	/** The flight deck's switches work the systems (the 777's do). */
	bool bSystems = false;
	/** Ground power is plugged in: at the gate until pushback or the aircraft moves. */
	bool bGroundPower = false;
	bool bColdDarkStart = false;
	bool bShowMap = true;
	/**
	 * Notices take-offs and touchdowns (the main gear leaving or meeting the ground after 5 s the
	 * other way) and appends them to Game/Saved/FlightLog.csv.
	 */
	void UpdateFlightLog(float DeltaSeconds);
	FLanding LastLanding;
	double TailStrikeTime = -1;
	void AppendFlightLog(const FString& Event, const FString& Runway, double SinkFpm, double Kts, double Along, double Cross);
	/** The engines, wind, wheels and motors; none with -nosound. */
	UPROPERTY(Transient)
	TObjectPtr<class UFlightSoundComponent> Sound;
	void UpdateSound(float DeltaSeconds);
	double LastGearPos = -1, LastFlapDeg = -1;
	/** The flap command the surfaces last got, held while they can't move. */
	double HeldFlapCmd = -1;
	int32 AtisRequests = 0;
	int32 MapRange = 0;
	bool bShowHelp = false;
	void OnHelp() { bShowHelp = !bShowHelp; }
	void OnMapRange() { MapRange = (MapRange + 1) % 5; }
	void OnAtis() { ++AtisRequests; }
	int32 RadioCalls = 0;
	void OnRadioCall() { ++RadioCalls; }
	void OnMenu();
	double NextTestCall = 0.5;
	bool bLogAirborne = false;
	double LogStateTime = 0, LastSinkFpm = 0;
	bool bPaused = false;
	double SimRate = 1.0;
	/** Runs the aircraft (JSBSim and all of this pawn's updates) at SimRate, or stops it when paused. */
	void ApplySimRate() { CustomTimeDilation = bPaused ? 0.0f : float(SimRate); }
	void OnPauseToggle() { bPaused = !bPaused; ApplySimRate(); }
	void OnSimRate() { SimRate = SimRate >= 100.0 ? 1.0 : SimRate >= 10.0 ? 100.0 : SimRate >= 4.0 ? 10.0 : SimRate * 2.0; ApplySimRate(); }
	TArray<FVector2D> TaxiPath;
	FString TaxiText;
	void OnTaxiRoute();
	void OnMapToggle() { bShowMap = !bShowMap; }
	/** U: connects or disconnects the pushback tug. */
	void OnPushbackToggle();
	/** The tug pushes on the nose gear (JSBSim's external_reactions/pushback) to hold about 3 kt backwards; Q and E steer it. */
	void UpdatePushback(float DeltaSeconds);
	bool bPushback = false;
	bool bHandLand = false;
	double DecelStart = -1, DecelSteady = 0, DecelIas = 0;
	int32 Autobrake = 3;
	bool bAutobrakeActive = false, bLandingArmed = false, bSpeedbrakeArmed = true, bSpoilersDeployed = false, bBigMap = false, bMapTaxiways = true;
	double AutobrakeHold = 0, LastGroundSpeed = -1, DecelFiltered = 0, MainsOnTime = 0;
	float Volume = 1.0f;
	mutable bool bShakerTone = false, bClackerTone = false;
	FString RouteText;
	/** Autobrake and ground spoilers: at touchdown with the thrust levers at idle. */
	void UpdateAutobrake(float DeltaSeconds);
	void OnAutobrake() { CycleAutobrake(); }
	void OnCentre() { CentreControls(); }
	// Gamepad sticks set the controls directly; the keys move them and they stay.
	float StickPitch = 0, StickRoll = 0, StickYaw = 0;
	bool bStickPitch = false, bStickRoll = false, bStickYaw = false;
	void OnPitchStick(const FInputActionValue& V) { StickPitch = V.Get<float>(); bStickPitch = true; }
	void OnRollStick(const FInputActionValue& V) { StickRoll = V.Get<float>(); bStickRoll = true; }
	void OnYawStick(const FInputActionValue& V) { StickYaw = V.Get<float>(); bStickYaw = true; }
	double PushForceHold = 0, PushRamp = 0;
	void OnCameraToggle();
	void OnReverseToggle();
	void OnWorldMap();
	bool IsOnGround() const;
	// Autopilot: Z engages it (holding the present heading, altitude and speed, with the
	// autothrottle), X arms the approach to the runway ahead, and these keys move the targets.
	void OnAutopilotToggle();
	void OnApproachToggle();
	/** N: LNAV on or off (engaging the autopilot if needed); flies the -Route= legs. */
	void OnLnavToggle();
	void OnVnavToggle();
	/** Sets the altitude target for VNAV: the cruise altitude, under the 3 degree path down to each later altitude. */
	void UpdateVnav();
public:
	/** Where VNAV's descent starts, in metres along the route from here; negative once descending or with no descent ahead. */
	double GetTopOfDescentM() const { return TopOfDescentM; }
	/** The route's along-track distance from here to waypoint K, in metres. */
	double DistanceAlongRouteM(int32 K) const;
private:
	double TopOfDescentM = -1;
	/** Sets AP.HeadingDeg to fly the active leg and moves to the next waypoint before reaching this one. */
	void UpdateLnav();
	TArray<FWaypoint> Route;
	int32 ActiveWp = 0;
	double LegStartLat = 0, LegStartLon = 0;
	/** The holding pattern: 0 not in one, 1 turning outbound, 2 outbound, 3 turning inbound. */
	int32 HoldPhase = 0;
	bool bVsd = false, bG1000Fpl = false;
	int32 RunwayRequests = 0, VisualRequests = 0;
	FString RequestedRunway;
	// TCAS: the range (m) and height (ft) each intruder had last time and when, for the closure rates.
	void UpdateTcas();
	int32 TcasRa = 0;
	bool bTcasTa = false;
	double TcasClearUntil = 0, TcasNext = 0;
	TMap<FString, FVector> TcasPrev;
	TMap<FString, int32> TcasLevels;
	TWeakObjectPtr<class ATrafficActor> TcasTraffic;
	TWeakObjectPtr<class ACruiseTrafficActor> TcasCruise;
	int32 FmsCursor = 0;
	double HoldInboundDeg = 0, HoldOutLat = 0, HoldOutLon = 0;
	void UpdateHold();
	void OnApHeading(const FInputActionValue& V) { ApHeadingInput = V.Get<float>(); }
	void OnApAltitude(const FInputActionValue& V) { ApAltitudeInput = V.Get<float>(); }
	void OnApSpeed(const FInputActionValue& V) { ApSpeedInput = V.Get<float>(); }
	void EngageAutopilot();
	void UpdateAutopilot(float DeltaSeconds);
	void UpdateWind(float DeltaSeconds);
	/** The runway's friction for the weather: wet, snow or ice brake less well (JSBSim's ground friction factors). */
	void UpdateRunwayCondition(float DeltaSeconds);
	double SurfaceClock = 0;
	int32 SurfaceApplied = -1;

	/** The main gear's position in the approach runway's frame: metres past the threshold, right of the centreline, above the surface. */
	struct FRunwayPosition { double Along, Cross, Height; };
	FRunwayPosition RunwayPosition() const;

	void BuildInput();
	void UpdateControls(float DeltaSeconds);
	void UpdateAnimation(float DeltaSeconds);
	void UpdateFlightTest(float DeltaSeconds);
	void UpdateLandingTest(float DeltaSeconds);

	enum class EFlight : uint8 { Off, Taxi, Takeoff, Enroute, Vectors, Final };
	EFlight Flight = EFlight::Off;
	TSharedPtr<struct FPlannedFlight> Plan;
	int32 VectorStep = 0, VectorSide = 1;
	double TakeoffPitch = 0, TakeoffFlapStep = 0, TakeoffLogClock = 0, TakeoffElevI = 0, ApproachLogClock = 0;
	double LastVectorHdg = -1, LinedUpFor = 0, TakeoffHdg = 0;
	bool bCleared = false;
	mutable TArray<FAtcCall> AtcCalls;
	FString PendingFlight;   // -Flight=KSFO-KLAX, planned and started 2 s in
	void UpdateFlight(float DeltaSeconds);
	void FlightTakeoff(float DeltaSeconds);
	void FlightVectors();
	void EngageRoute();
	void LogTest();
	double ReadProperty(const TCHAR* Name);
public:
	/** Engines at idle and the parking brake set, as at a gate. */
	void SetParkedAtGate();
	bool IsPushingBack() const { return bPushback; }
private:

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UInputAction>> Actions;

	TMap<FName, FPositionClip> Sampled;

	float PitchInput = 0, RollInput = 0, YawInput = 0, ThrottleInput = 0;
	float ApHeadingInput = 0, ApAltitudeInput = 0, ApSpeedInput = 0;
	FApproachRunway Approach;
	double WindFromDeg = 0, WindKts = 0, GustKts = 0, WindNowKts = 0, GustState = 0;
	// Windshear: a microburst on some gusty approaches (or -Windshear), and the warning.
	double ShearClock = -1, ShearKts = 0, LastHeadwind = 0, HeadwindRate = 0;
	bool bShearRolled = false, bWindshear = false;
	// Terrain ahead: 0 clear, 1 TERRAIN, 2 PULL UP.
	int32 TerrainAlert = 0;
	double TerrainClock = 0;
	FVector TerrainLastLoc = FVector::ZeroVector;
	void UpdateTerrainAhead(float DeltaSeconds);
	void UpdateWindshear(float DeltaSeconds);
	int32 TurbulenceSeverity = 0;
	bool bWeatherSet = false;
	FAutopilot AP;
	double PitchHold = 0, ThrottleHold = 0;   // the autopilot's pitch and thrust integrators
	/** Rudder that flies a yaw rate towards a heading; used by the decrab and the rollout. */
	double YawToHeading(double HeadingErrDeg, double MaxRateDegS, double YawRateDegS, double DeltaSeconds);
	double RudderHold = 0;                    // and its rudder, against a crosswind's weathervaning in the decrab and rollout
	double CrossRate = 0, LastCross = 0;      // metres a second towards the right of the centreline
	bool bApFirstTick = false, bNoseDown = false;
	bool bBrakesHeld = false, bLookHeld = false;
	int32 HoveredControl = INDEX_NONE;
	/** Joystick toe brakes (0 to 1), its brake button, its buttons last frame and its throttle lever when it last moved (-2 before the first read). */
	double JoyBrakeL = 0, JoyBrakeR = 0;
	bool bJoyBrakes = false;
	uint32 JoyButtonsWere = 0;
	float JoyThrottleWas = -2.0f;
	bool bReverse = false, bReverseApplied = false;
	double Elevator = 0, Aileron = 0, Rudder = 0, Throttle = 0;
	int32 FlapDetent = 0;
	double LookYaw = 0, LookPitch = -8;
	FVector ShotCamOrigin = FVector::ZeroVector;   // -ShotCam=: where the aircraft started
	/** The pushback tug, shown while it is connected. */
	UPROPERTY(Transient)
	TObjectPtr<class UProceduralMeshComponent> Tug;
	double FanPhase = 0;

	// -FlightTest: a scripted take-off and climb, logged once a second, that quits after a set time.
	bool bFlightTest = false;
	double TestTime = 0, NextLog = 0, TestDuration = 90;
	// -FlightTestShots: a screenshot every 6 s of the test (needs a renderer, so not with -NullRHI).
	bool bTestShots = false;
	// -FlightTestRTO: a rejected take-off from 120 kt instead, to check brakes, speedbrake and reversers.
	bool bTestRTO = false, bAborted = false, bStopped = false;
	double AbortTime = 0;
	// -FlightTestHandsOff: the take-off with nobody on the rudder, to see how straight the FDM rolls.
	bool bTestHandsOff = false;
	// -FlightTestTaxi: taxi at 15 kt, a full tiller turn, then a stop.
	bool bTestTaxi = false;
	bool bTestPushback = false;
	FVector PushStart = FVector::ZeroVector;
	double PushStartHeading = 0;
	double TaxiTurnKts = 10;
	// -FlightTestAutopilot: the take-off, then heading, altitude and speed hold from 1,000 ft.
	bool bTestAutopilot = false;
	double ApTurnTime = 0;
	double TestHeading = -1;
	FVector TestStart = FVector::ZeroVector;
	double NextShot = 2.0;

	// -Approach: a scripted landing instead, flown by the autopilot's approach mode (autoland),
	// with reversers to 60 kt and the brakes to a stop.
	bool bApproach = false;
	double ApproachSpeedKts = 160;
	bool bTouchedDown = false;
	double TouchdownAlong = 0, MaxCross = 0, LandedTime = 0;

	// The session's state.
	void UpdateSession(float DeltaSeconds);
	void UpdateReplay(float DeltaSeconds);
	void LoadReplay(const FString& Path);
	void WriteLogbook();
	TArray<FRecSample> Recording, ReplayData;
	double RecClock = 0, RecT = 0, ReplayT = 0;
	bool bReplaying = false, bDebriefReady = false, bLogged = false;
	double MaxG = 1, MinG = 1, SteepestBank = 0, FuelAtStart = -1, FirstMovedAt = -1, AirborneAt = -1, TouchdownAt = -1, StoppedAt = -1;
	mutable TMap<FString, int32> WarningCounts;
	mutable FString LastWarning;
	/** -Resume: the saved values applied once the aircraft has begun play. */
	TMap<FString, FString> Resume;
};
