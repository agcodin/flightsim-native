#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FlightSimHUD.generated.h"

class AAircraftPawn;

/**
 * A primary flight display in the lower left (attitude with pitch ladder and bank scale, speed and
 * altitude tapes, vertical speed, heading tape, autopilot modes and ILS deviation) and an engine and configuration panel in the lower
 * right, drawn straight onto the canvas from the player's aircraft.
 */
/** The cockpit's screens, drawn into textures by AFlightSimHUD::DrawDisplay. */
// NdR is the first officer's inboard screen on the 777, with its own EFIS panel; elsewhere both NDs show Nd.
enum class ECockpitDisplay : uint8 { Pfd, Nd, Eicas, Lower, Mcp, Standby, NdR, Count };

UCLASS()
class FLIGHTSIM_API AFlightSimHUD : public AHUD
{
	GENERATED_BODY()

public:
	AFlightSimHUD();
	virtual void DrawHUD() override;
	virtual void Tick(float DeltaSeconds) override;
	/**
	 * Draws one of the cockpit's screens onto Target (a render target's canvas of Size pixels) with
	 * the same instruments the HUD shows: the primary flight display, the navigation display (the
	 * moving map), the engine display, the lower display (route and radio) or the mode control panel.
	 */
	void DrawDisplay(ECockpitDisplay Which, class UCanvas* Target, const FVector2D& Size);

private:
	/** Attitude (in Att), the speed, altitude and heading tapes round it, the ILS scales and the autopilot modes above. */
	void DrawPfd(const AAircraftPawn* Plane, const FBox2D& Att);
	void DrawAttitude(const AAircraftPawn* Plane, const FBox2D& Box);
	void DrawSpeedTape(double Kts, const FBox2D& Box);
	void DrawAltitudeTape(double Feet, double FeetPerMin, const FBox2D& Box);
	void DrawHeadingTape(double Deg, const FBox2D& Box);
	void DrawEnginePanel(const AAircraftPawn* Plane, const FVector2D& Origin);
	/** Fuel (total and each tank), the gross weight, the fuel flow and the time it lasts, and the
	 *  boarding or fuelling going on: a column of rows from Origin, Width wide. */
	void DrawFuelBlock(const AAircraftPawn* Plane, const FVector2D& Origin, double Width);
	/** Autopilot modes and targets above the attitude window, green when active and white when armed. */
	void DrawAutopilot(const AAircraftPawn* Plane, const FBox2D& Att);
	/** Localizer and glideslope scales on the attitude window's bottom and right edges. */
	void DrawIls(const AAircraftPawn* Plane, const FBox2D& Att);
	/**
	 * A heading-up moving map in the upper right: runways, taxiways with their names, aprons,
	 * buildings and stands from OpenStreetMap, and the route. It shows 1 km around the aircraft on
	 * the ground and 15 nm in the air.
	 */
	void DrawMap(const AAircraftPawn* Plane, const FBox2D* Fixed = nullptr, int32 Side = -1);
	/** A navigation display's EFIS settings for a side (0 captain, 1 first officer); -1 or no EFIS panel gives the flat map's. */
	struct FNdOptions
	{
		FString Mode = TEXT("MAP");
		bool bCtr = false, bWxr = false, bSta = true, bWpt = false, bArpt = true, bData = false, bPos = false, bTerr = false;
		bool bTcas = true, bTrue = false;
		FString Pointer[2] = { TEXT("OFF"), TEXT("OFF") };
	};
	FNdOptions NdOptions(const AAircraftPawn* Plane, int32 Side) const;
	static TArray<const struct FNavaid*> NearestNavaids(double Lat, double Lon, bool bVor, int32 Count);
	/** TERR: the ground within 2,000 ft below the aircraft green, near its height amber, above it red. */
	void DrawNdTerrain(const AAircraftPawn* Plane, int32 Side, const FBox2D& Box, double RangeM, TFunctionRef<FVector2D(double, double)> ToScreen, double PxPerM);
	/** WXR: the radar's returns ahead, from the weather's precipitation, with its tilt, gain, mode and test. */
	void DrawWeatherRadar(const AAircraftPawn* Plane, int32 Side, const FBox2D& Box, const FVector2D& At, double PxPerM, double RangeM, double HdgDeg);
	/** The ND's compass (and the APP and VOR modes' course and deviation), bearing pointers and status words. */
	void DrawNdOverlay(const AAircraftPawn* Plane, const FNdOptions& O, int32 Side, const FBox2D& Box, const FVector2D& At, double TopPx, double HdgDeg);
	/** The PFD's magenta flight director bars with F/D on, from the autopilot's modes and targets. */
	void DrawFlightDirector(const AAircraftPawn* Plane, const FBox2D& Att);
	/** The engine display's body: the engines, the fuel and the alert list. */
	void DrawEicasBody(const AAircraftPawn* Plane);
	/** The lower display (or an inboard one on MFD): the page the display select panel picked. */
	void DrawLowerPage(const AAircraftPawn* Plane, const FVector2D& Size);
	/** The cabin's spoken lines and the printer's printouts the flight deck asked for. */
	void ServeCabinAndPrinter(AAircraftPawn* Plane);
	int32 PrintSeen = 0;
	struct FTerrainCache { double At = -100; double Lat = 0, Lon = 0, RangeM = 0; TArray<FVector> Samples; };
	FTerrainCache TerrainCache[2];
	/** The VSD's ground profile along the track, sampled about once a second. */
	struct FVsdCache { double Time = -1e9; TArray<double> GroundFt; double RangeM = 0; };
	FVsdCache VsdCache[2];
	/** The vertical situation display: a side view along the track under the ND's map (MAP mode). */
	void DrawVsd(const AAircraftPawn* Plane, int32 Side, const FBox2D& Box, double RangeM);
	/**
	 * Cockpit warnings in red at the top (pull up, stall, sink rate, too low gear, overspeed, bank
	 * angle) and the radio altitude callouts on the way down, spoken with macOS's text to speech
	 * when the game isn't running unattended.
	 */
	void DrawWarnings(const AAircraftPawn* Plane);
	/** The cold and dark start's checklist, ticked off from the switches; false when not shown. */
	bool DrawStartChecklist(const AAircraftPawn* Plane);
	double ChecklistDoneAt = -1;
	/** The checklist for the phase of flight, each line ticked from the aircraft's state. Returns its title, empty between phases. */
	FString PhaseChecklist(const AAircraftPawn* Plane, TArray<TPair<FString, bool>>& Items) const;
	/** Moves the phase on and shows its checklist in a corner until it is done. */
	void DrawPhaseChecklist(const AAircraftPawn* Plane, bool bStartListShown, bool bMapInCorner);
	void UpdatePhaseChecklist(const AAircraftPawn* Plane);
	int32 ChecklistPhase = -1;    // 0 before start, 1 before take-off, 2 after take-off, 3 approach, 4 landing, 5 after landing
	bool bFlownThisFlight = false, bPhaseListDone = false, bClimbedOut = false;
	double PhaseListDoneAt = -1;
	int32 PhaseListShownFor = -2;
	/** The checklist steps done so far, one bit each. */
	uint32 ChecklistLatched = 0;
	/** Set while a cockpit screen is being drawn rather than the flat HUD. */
	bool bDrawingDisplay = false;
	double LastRadioFt = -1;
	FString Callout;
	double CalloutUntil = 0, NextWarningSpeech = 0;
	FString LastWarning;
	FString SilencedWarning;
	int32 MasterResetsSeen = 0;
	bool bAfterTakeoff = false;   // set on the ground, so a start in the air on final is not after take-off

	/**
	 * Air traffic control as text along the bottom, spoken too: pushback and taxi clearances from
	 * ground, take-off and landing clearances from tower, and departure and approach in between,
	 * each given once when the aircraft reaches that point of the flight.
	 */
	void DrawAtc(const AAircraftPawn* Plane);
	struct FAtcMessage
	{
		FString Station, Text, Spoken;
		double ShowAt;
		bool bSpoken = false;
		FString Voice = TEXT("Samantha");
		double SpokenAt = 0;
	};
	/** The radio's speech, one transmission at a time. */
	FProcHandle SpeechProc;
	TWeakObjectPtr<class ATrafficActor> Traffic;
	TArray<FAtcMessage> AtcMessages;
	bool bAtcPush = false, bAtcTaxi = false, bAtcTakeoff = false, bAtcDeparture = false, bAtcApproach = false, bAtcLand = false, bAtcVacate = false;
	/** Two-way radio: requests answered, holds for traffic, stop bars switched off, deviations called. */
	bool bCheckedIn = false, bTowerHandoff = false, bAtcGate = false, bHoldForTraffic = false, bStopBarsOff = false;
	bool bDevRunway = false, bDevLanding = false, bLandedSeen = false;
	/** The squawk the departure clearance gave (0 before it), and whether departure has checked it. */
	int32 AssignedSquawk = 0;
	bool bSquawkChecked = false;
	/** Calls to the player made while VHF L was on another frequency: said again ("how do you read") once it is back. */
	struct FMissedCall { FString Station, Msg, Spoken; };
	TArray<FMissedCall> MissedCalls;
	/** The ATIS letter the player last listened to (0 for none), and whether ground has checked it. */
	TCHAR AtisHeard = 0;
	bool bAtisChecked = false;
	/** Tower's go-around for a runway that isn't clear, the approach speed restriction, a give-way on the taxiways. */
	bool bGoAroundCalled = false, bSpeedCalled = false, bSpeedRepeated = false;
	double SpeedCalledAt = 0;
	FString GiveWayTo;
	TSet<FString> GaveWay;
	int32 RunwayReqSeen = 0, VisualReqSeen = 0;
	int32 RadioSeen = 0;
	double TakeoffClearedAt = -1, StartLat = 0, StartLon = 0, MovedM = 0;
	bool bHaveStart = false;
	FString NextRequest;
	double AtcStart = -1;
	FString TunedIcao, TunedChannel = TEXT("GROUND");
	bool bAutoTune = true, bAtcMuted = false;
	/** VHF L as last set or seen, to tell when the player dials a new frequency; set when it matches no station in range. */
	double SeenVhfL = -1, TunedOffMhz = 0;
	/** The frequency of a station ("KJFK TOWER"), with an untowered field's CTAF standing in for its tower and ground; 0 when unknown. */
	static double StationMhz(const FString& Station);
	/** Sets VHF L to the tuned station's frequency, when it has one. */
	void PushVhf(AAircraftPawn* Plane);
	int32 AtisSeen = 0;

public:
	/** The radio log for the ATC panel: the last Max transmissions heard, oldest first, as "STATION: text". */
	TArray<FString> GetRadioLog(int32 Max) const;
	/** The frequency the radio listens to: an airport and one of its facilities (GROUND, TOWER,
	 *  DEPARTURE, APPROACH or ATIS). Other aircraft are heard only on it. On auto it follows the
	 *  station that last talked with the player. */
	FString GetTunedStation() const { return TunedOffMhz > 0 ? FString::Printf(TEXT("%.3f, no station in range"), TunedOffMhz) : TunedIcao + TEXT(" ") + TunedChannel; }
	void TuneRadio(const FString& Icao, const FString& Channel);
	void SetAutoTune(bool bOn) { bAutoTune = bOn; }
	bool IsAutoTune() const { return bAutoTune; }
	/** Muted, the radio still shows its messages but says nothing. */
	void SetAtcMuted(bool bOn) { bAtcMuted = bOn; }
	bool IsAtcMuted() const { return bAtcMuted; }
	/** What C asks for next ("ready for departure"), or empty. */
	const FString& GetNextRequest() const { return NextRequest; }
	/** Speaks the text in the background with /usr/bin/say (macOS only; silent when unattended or with -nosound). */
	static void Say(const FString& Words, const TCHAR* Voice = nullptr);
	/** Starts speaking and returns the process, invalid when there's no sound. */
	/** Speaks through /usr/bin/say into a file and plays it with afplay, at Volume (0 to 2, the
	 *  sound slider's scale) and Rate times the normal speed. */
	static FProcHandle Speak(const FString& Words, const FString& Voice, float Volume = 1.0f, double Rate = 1.0);

private:

	/** A line clipped to Box, so tapes and the attitude scene stay inside their windows. */
	void ClippedLine(FVector2D A, FVector2D B, const FBox2D& Box, const FLinearColor& Color, float Thickness);
	void Text(const FString& S, const FLinearColor& Color, double X, double Y, UFont* Font, bool bCentre = false, bool bRight = false);
	void Frame(const FBox2D& Box, const FLinearColor& Fill);
	// These hide the engine's own, to gather what they draw into as few batches as the overlaps allow.
	void DrawLine(double X0, double Y0, double X1, double Y1, const FLinearColor& Color, double Thickness = 1.0);
	void DrawThick(const FVector2D& A, const FVector2D& B, const FLinearColor& Color, double Thickness);
	void DrawRect(const FLinearColor& Color, double X, double Y, double W, double H);
	void DrawText(const FString& Str, const FLinearColor& Color, double X, double Y, UFont* Font, float Scale);
	void DrawQuad(const FVector2D (&Corners)[4], const FLinearColor& Color);
	struct FDrawText { FString Str; FLinearColor Color; FVector2D At; float Scale; };
	/** Boxes and lines (no font), or labels in one font. */
	struct FDrawBatch
	{
		const UFont* Font = nullptr;
		FBox2D Bounds = FBox2D(ForceInit);
		TArray<FBox2D> Boxes;
		TArray<FCanvasUVTri> Tris;
		TArray<FDrawText> Texts;
	};
	FDrawBatch& BatchFor(const UFont* Font, const FBox2D& Box);
	/** Draws what was gathered on the present canvas. */
	void FlushDraws();
	TArray<FDrawBatch> Batches;

	double S = 1.0; // pixels per design pixel (the layout is drawn for 1080 lines)
};
