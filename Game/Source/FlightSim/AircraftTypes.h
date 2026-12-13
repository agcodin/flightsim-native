#pragma once

#include "CoreMinimal.h"
#include "Cockpit.h"

/**
 * One flyable aircraft: its model, flight model and the numbers the game needs about it. Positions
 * are in the model's build frame (metres, x aft from the nose tip, y right, z up from the ground),
 * as the Blender scripts in Aircraft/ use.
 */
struct FAircraftType
{
	FString Id;          // what -Aircraft= takes: 777, 737, A320 or C172
	FString Name;        // "Boeing 777-300ER"
	FString Engines;     // "GE90-115B"
	FString Mesh;        // the imported skeletal mesh
	FString Model;       // JSBSim's aircraft folder under FDM/aircraft
	/** Where JSBSim's structural frame origin sits in the mesh (cm, Unreal axes). */
	FVector StructuralFrameOrigin;
	double MainGearX = 0;            // main gear axle, metres aft of the nose
	double Wheelbase = 0;            // nose to main gear, metres
	TArray<double> FlapDetentsDeg;
	double ClipFlapDeg = 30;         // the Flaps clip's full travel
	bool bPiston = false;
	bool bAutoTrim = false;          // the stabiliser trims itself in flight (Airbus fly-by-wire)            // a propeller on a piston engine instead of turbofans
	double FanRpmAtFull = 2355;      // fan (or propeller) rpm at 100% N1 (or full rpm)
	int32 FanBlades = 22;
	double RotateKts = 155, ApproachKts = 160;
	double TailStrikeDeg = 11;       // pitch at which the tail touches with the main gear on the ground (approximate)
	double ChaseArmCm = 9000;
	/** Nav left, right, tail, strobe left, right, tail, beacon top, bottom (the pawn's EExtLight order). */
	TArray<FVector> Lights;
	FVector LandingLight;            // right side; the left is mirrored
	bool bOneLandingLight = false;   // a single light at LandingLight (both spots there)
	/** Lit cabin windows at night: first and last x, pitch, y of the window plane, z, width, height. */
	double WindowX0 = 0, WindowX1 = -1, WindowPitch = 0.5, WindowY = 0, WindowZ = 0, WindowW = 0.25, WindowH = 0.35;
	TArray<double> WindowGaps;       // door x positions to leave out
	double WindowGapHalf = 0.8;      // how far either side of a gap no window goes
	FCockpitSpec Cockpit;

	/** The load: seats, the weight a passenger counts for (with bags), the most cargo, the weight limits
	 *  (kg), and a cruise fuel burn and true airspeed for planning fuel. The stations are JSBSim point
	 *  masses: X its index, Y its share of the passengers (or the cargo). */
	int32 Seats = 0;
	double PaxKg = 100.0, MaxCargoKg = 0, MtowKg = 0, MzfwKg = 0, MlwKg = 0;
	double CruiseBurnKgH = 0, CruiseTasKts = 0;
	/** The highest speed for each flap detent (the first, flaps up, is the clean limit). */
	TArray<double> FlapLimitsKts;
	double CruiseMach = 0.78;      // what the managed flight holds once the climb speed reaches it
	int32 DefaultPax = 0;
	double DefaultCargoKg = 0;
	TArray<FVector2D> PaxStations, CargoStations;

	/** Passenger doors on the left that jet bridges dock to, metres aft of the nose (L1, then L2 on widebodies). */
	TArray<double> BridgeDoorsX;

	double SpanM() const { return Lights.Num() > 1 ? 2.0 * FMath::Abs(Lights[0].Y) : 30.0; }
	double LengthM() const { return Lights.Num() > 2 ? Lights[2].X : 30.0; }
	/** The door sill above the ground and the fuselage's half width there, from the cabin windows. */
	double SillZ() const { return WindowZ - 1.05; }
	double HalfWidth() const { return WindowY + 0.08; }
	double NoseGearX() const { return MainGearX - Wheelbase; }
	/** The ICAO code letter from the wingspan: A under 15 m, C under 36 m, E under 65 m. */
	TCHAR CodeLetter() const;
	bool FitsStand(TCHAR StandCode) const { return CodeLetter() <= StandCode && (StandCode == 'A') == (CodeLetter() == 'A'); }
	/**
	 * A type to park at or send to a stand of this code letter: the C172 at light aircraft stands,
	 * the 737 or A320 at code C and D, and mostly the 777 at E and F, where a quarter of the time a
	 * narrowbody uses the big stand as real airlines do. Seed picks among them.
	 */
	static const FAircraftType& ForStand(TCHAR StandCode, uint32 Seed);

	/** The type for an -Aircraft= value (case ignored), or the 777. */
	static const FAircraftType& Find(const FString& Id);
	static const TArray<FAircraftType>& All();
};
