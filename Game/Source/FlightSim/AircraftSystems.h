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
		DemandL, AirDemandC1, AirDemandC2, DemandR,
		// Circuit breakers on P11, IN or PULLED. They start in, even cold and dark.
		CbFlapCtrl, CbGearCtrl, CbAfdcL, CbAfdcC, CbAfdcR, CbApuStart, CbGenCtrlL, CbGenCtrlR, CbIgnL, CbIgnR,
		CbFwdPumpL, CbAftPumpL, CbFwdPumpR, CbAftPumpR, CbCtrPumpL, CbCtrPumpR,
		CbElecPumpC1, CbElecPumpC2, CbDemandL, CbDemandR, CbAdiruDc, CbAdiruAc, CbPackL, CbPackR,
		CbBeacon, CbNav, CbLogo, CbWing, CbStrobe, CbLanding, CbTaxi, CbTurnoff,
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
	/** An exterior light switch is on and its circuit breaker is in. */
	bool Powered(int32 LightSwitch) const;
	/** A pump or pack switch is on but it isn't delivering: its FAULT light. */
	bool Fault(int32 Switch) const { return bFault[Switch]; }
	/** Moves a switch Steps positions; a two-position one flips whichever way it is clicked. */
	void Step(int32 Switch, int32 Steps);

	/** What the aircraft tells the systems each frame. */
	struct FInputs
	{
		double N2[2] = { 0, 0 };
		bool bRunning[2] = { false, false };
		/** Ground power is plugged in: at the gate, before pushback. */
		bool bExtAvailable = false;
		double AltitudeFt = 0, IasKts = 0;
		double FuelKg[3] = { 0, 0, 0 };   // left, right and centre tanks
		bool bAirborne = false;
		bool bRatSwitch = false;   // the RAM AIR TURBINE switch was pushed
		// The overhead's generic switches that the systems use (AircraftCockpit.cpp reads them).
		bool bIsln[2] = { true, true };         // ISLN L and R: the centre duct joined to each side's
		bool bBackupGen[2] = { true, true };    // BACKUP GEN L and R
		bool bP6In = true;                      // the P6 panel's breakers all in
		bool bOutflowMan = false;               // an OUTFLOW switch at MAN
		int32 OutflowCmd = 0;                   // OUTFLOW MAN: -1 close, 0 hold, +1 open
		double LandingAltFt = -1;               // LANDING ALT by hand, or -1 for AUTO (the destination's)
		double DestElevationFt = 0;
		double ZoneSelC[3] = { 22, 22, 18 };    // flight deck, cabin and aft cargo temperature knobs
		bool bTrimAir[2] = { true, true };
		bool bFirePulled[3] = { false, false, false };   // FIRE L, FIRE R and FIRE APU pulled
		bool bFireTurned[3] = { false, false, false };   // and turned, discharging a bottle
		double OutsideC = 15;
		double VsFpm = 0;
	};
	void Tick(double Dt, const FInputs& In);

	// Results, after Tick.
	bool bDc = false, bAc = false, bExtAvailable = false;
	/** The left and right main AC buses: each engine's generator feeds its own, and through its BUS
	 *  TIE the tie bus (ground power, the APU, or the other side's generator) feeds both. Each
	 *  pilot's instruments, display control and FMC run off their own side's bus. */
	bool bAcBus[2] = { false, false };

	/** Failures, set from the Failures panel, -Fail=NAME,... or at random with -RandomFailures=. */
	enum EFailure : int32 { FailEngL, FailEngR, FireEngL, FireEngR, FireApu, FailGenL, FailGenR, FailHydL, FailHydC, FailHydR,
		FailDecomp, FailGear, LeakL, LeakR, FailAdiru, FailCount };
	/** The failure's name as the panel and -Fail= spell it, e.g. "FIRE ENG L". */
	static const TCHAR* FailureName(int32 F);
	static int32 FindFailure(const FString& Name);
	bool Failed[FailCount] = {};
	/** How long each fire (left engine, right engine, APU) has burned, and its bottle has been going. */
	double FireS[3] = { 0, 0, 0 }, BottleS[3] = { 0, 0, 0 };
	bool bMasks = false;      // the passengers' oxygen masks have dropped
	double ApuHeat = 0;       // seconds the APU has run overloaded
	bool bApuLimit = false;   // so it shed its bleed air to cool
	bool bLoadShed = false;   // one generator left in flight: the galleys, utility buses and C2 pump shed
	double ApuN = 0;   // APU speed, percent
	bool bApuRunning = false;
	bool bStarter[2] = { false, false }, bCutoff[2] = { true, true }, bFuelPress[2] = { false, false };
	bool bDuctPress = false;
	/** Bleed air in the left, centre (APU) and right ducts, joined through the isolation valves. */
	bool bDuct[3] = { false, false, false };
	/** A backup generator is carrying its side's AC because the main generator isn't. */
	bool bBackupOn[2] = { false, false };
	/** Flight deck, cabin and aft cargo temperatures, degrees C. */
	double ZoneC[3] = { 22, 22, 18 };
	/** The outflow valves' opening, 0 shut to 1 open. */
	double Outflow = 0.3;
	/** Hydraulic pressure in the left, centre and right systems, psi. Each needs 1,500 to work. */
	double HydPsi[3] = { 0, 0, 0 };
	bool bHyd[3] = { false, false, false };
	bool bRat = false;   // the ram air turbine is out, powering the centre system
	/** How much the flight controls can move: 0 with all three systems flat, 1 with any one working. */
	double ControlPower = 1.0;
	/** The flaps (centre hydraulics and their control breaker) and the gear's retraction can move. */
	bool bFlapsWork = true, bGearUpWorks = true;
	/** At least one autopilot flight director computer has its breaker in and AC to run on. */
	bool bAutoflight = true;
	bool bPack[2] = { false, false };
	double CabinAltFt = -1e9, CabinRateFpm = 0;
	/** EICAS lines: cautions (amber) first, then memos (white). */
	TArray<TPair<FString, bool>> Messages;   // text, bCaution

private:
	int32 Pos[Count] = {};
	double ApuStartHold = 0;   // the APU selector springs back from START to ON
	bool bApuStarting = false;
	bool bStarting[2] = { false, false };
	bool bFault[Count] = {};
};
