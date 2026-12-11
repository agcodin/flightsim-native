#pragma once

#include "CoreMinimal.h"

/**
 * The 777's systems as far as a cold and dark start needs them: the battery, ground power, the
 * APU and the generators that make AC power, bleed air for the engine starters, the fuel pumps,
 * the engine start (START selector, then FUEL CONTROL to RUN) and the exterior lights. The
 * flight deck's switches set the positions; the aircraft reads the results each frame.
 *
 * Simplified on purpose: one AC bus (any generator or ground power), no load shedding, the APU
 * spools in about 40 s, the engines suction feed when no pump runs (as the real ones do at low
 * altitude) but raise a FUEL PRESS caution, and isolation valves are not modelled.
 */
class FAircraftSystems
{
public:
	enum ESwitch : int32
	{
		Battery, Apu, ExtPwrPri, ExtPwrSec, ApuGen, GenL, GenR, BusTieL, BusTieR, Adiru,
		FwdPumpL, AftPumpL, FwdPumpR, AftPumpR, CtrPumpL, CtrPumpR, XfeedFwd, XfeedAft,
		EngBleedL, EngBleedR, ApuBleed, PackL, PackR,
		StartL, StartR, Autostart, Ignition, FuelCtlL, FuelCtlR,
		EngPumpL, EngPumpR, ElecPumpC1, ElecPumpC2,
		Beacon, Nav, Logo, Wing, Strobe, Taxi, LandingL, LandingN, LandingR, TurnoffL, TurnoffR,
		Count
	};

	/** The switch a flight deck control works, by the control's name, or -1. */
	static int32 Find(const FString& ControlName);
	/** A switch's position names, first to last ("OFF", "ON", ...). */
	static TArrayView<const TCHAR* const> Positions(int32 Switch);

	/** Every switch where a crew leaves it: all off for a cold and dark start, else ready to fly with the engines running. */
	void Init(bool bColdDark);
	int32 Get(int32 Switch) const { return Pos[Switch]; }
	bool On(int32 Switch) const { return Pos[Switch] > 0; }
	/** Moves a switch Steps positions; a two-position one flips whichever way it is clicked. */
	void Step(int32 Switch, int32 Steps);

	/** What the aircraft tells the systems each frame. */
	struct FInputs
	{
		double N2[2] = { 0, 0 };
		bool bRunning[2] = { false, false };
		/** Ground power is plugged in: at the gate, before pushback. */
		bool bExtAvailable = false;
	};
	void Tick(double Dt, const FInputs& In);

	// Results, after Tick.
	bool bDc = false, bAc = false, bExtAvailable = false;
	double ApuN = 0;   // APU speed, percent
	bool bApuRunning = false;
	bool bStarter[2] = { false, false }, bCutoff[2] = { true, true }, bFuelPress[2] = { false, false };
	bool bDuctPress = false;
	/** EICAS lines: cautions (amber) first, then memos (white). */
	TArray<TPair<FString, bool>> Messages;   // text, bCaution

private:
	int32 Pos[Count] = {};
	double ApuStartHold = 0;   // the APU selector springs back from START to ON
	bool bApuStarting = false;
	bool bStarting[2] = { false, false };
};
