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
UCLASS()
class FLIGHTSIM_API AFlightSimHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void DrawAttitude(const AAircraftPawn* Plane, const FBox2D& Box);
	void DrawSpeedTape(double Kts, const FBox2D& Box);
	void DrawAltitudeTape(double Feet, double FeetPerMin, const FBox2D& Box);
	void DrawHeadingTape(double Deg, const FBox2D& Box);
	void DrawEnginePanel(const AAircraftPawn* Plane, const FVector2D& Origin);
	/** Autopilot modes and targets above the attitude window, green when active and white when armed. */
	void DrawAutopilot(const AAircraftPawn* Plane, const FBox2D& Att);
	/** Localizer and glideslope scales on the attitude window's bottom and right edges. */
	void DrawIls(const AAircraftPawn* Plane, const FBox2D& Att);
	/**
	 * A heading-up moving map in the upper right: runways, taxiways with their names, aprons,
	 * buildings and stands from OpenStreetMap, and the route. It shows 1 km around the aircraft on
	 * the ground and 15 nm in the air.
	 */
	void DrawMap(const AAircraftPawn* Plane);

	/** A line clipped to Box, so tapes and the attitude scene stay inside their windows. */
	void ClippedLine(FVector2D A, FVector2D B, const FBox2D& Box, const FLinearColor& Color, float Thickness);
	void Text(const FString& S, const FLinearColor& Color, double X, double Y, UFont* Font, bool bCentre = false, bool bRight = false);
	void Frame(const FBox2D& Box, const FLinearColor& Fill);

	double S = 1.0; // pixels per design pixel (the layout is drawn for 1080 lines)
};
