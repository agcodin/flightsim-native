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
	bool bPiston = false;            // a propeller on a piston engine instead of turbofans
	double FanRpmAtFull = 2355;      // fan (or propeller) rpm at 100% N1 (or full rpm)
	int32 FanBlades = 22;
	double RotateKts = 155, ApproachKts = 160;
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

	/** The type for an -Aircraft= value (case ignored), or the 777. */
	static const FAircraftType& Find(const FString& Id);
	static const TArray<FAircraftType>& All();
};
