#include "AircraftSystems.h"

namespace
{
	struct FSwitchDef
	{
		const TCHAR* Name;
		TArray<const TCHAR*> Positions;
		int32 Ready;   // where it sits with the engines running
	};
	const TArray<FSwitchDef>& Defs()
	{
		static const TArray<FSwitchDef> D = {
			{ TEXT("BATTERY"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("APU"), { TEXT("OFF"), TEXT("ON"), TEXT("START") }, 0 },
			{ TEXT("EXT PWR PRI"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("EXT PWR SEC"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("APU GEN"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("GEN CTRL L"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("GEN CTRL R"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("BUS TIE L"), { TEXT("ISLN"), TEXT("AUTO") }, 1 },
			{ TEXT("BUS TIE R"), { TEXT("ISLN"), TEXT("AUTO") }, 1 },
			{ TEXT("ADIRU"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("FWD PUMP L"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("AFT PUMP L"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("FWD PUMP R"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("AFT PUMP R"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("CTR PUMP L"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("CTR PUMP R"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("XFEED FWD"), { TEXT("CLOSED"), TEXT("OPEN") }, 0 },
			{ TEXT("XFEED AFT"), { TEXT("CLOSED"), TEXT("OPEN") }, 0 },
			{ TEXT("ENG BLEED L"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("ENG BLEED R"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("APU BLEED"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("PACK L"), { TEXT("OFF"), TEXT("AUTO") }, 1 },
			{ TEXT("PACK R"), { TEXT("OFF"), TEXT("AUTO") }, 1 },
			{ TEXT("START L"), { TEXT("NORM"), TEXT("START") }, 0 },
			{ TEXT("START R"), { TEXT("NORM"), TEXT("START") }, 0 },
			{ TEXT("AUTOSTART"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("IGNITION"), { TEXT("1"), TEXT("2"), TEXT("BOTH") }, 0 },
			{ TEXT("FUEL CONTROL L"), { TEXT("CUTOFF"), TEXT("RUN") }, 1 },
			{ TEXT("FUEL CONTROL R"), { TEXT("CUTOFF"), TEXT("RUN") }, 1 },
			{ TEXT("ENG PUMP L"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("ENG PUMP R"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("ELEC PUMP C1"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("ELEC PUMP C2"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("BEACON"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("NAV"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("LOGO"), { TEXT("OFF"), TEXT("ON") }, 1 },
			{ TEXT("WING"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("STROBE"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("TAXI"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("LANDING L"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("LANDING N"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("LANDING R"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("TURNOFF L"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("TURNOFF R"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("DEMAND L"), { TEXT("OFF"), TEXT("AUTO"), TEXT("ON") }, 1 },
			{ TEXT("AIR DEMAND C1"), { TEXT("OFF"), TEXT("AUTO"), TEXT("ON") }, 1 },
			{ TEXT("AIR DEMAND C2"), { TEXT("OFF"), TEXT("AUTO"), TEXT("ON") }, 1 },
			{ TEXT("DEMAND R"), { TEXT("OFF"), TEXT("AUTO"), TEXT("ON") }, 1 },
			{ TEXT("CB FLAP CTRL"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB GEAR CTRL"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB AFDC L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB AFDC C"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB AFDC R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB APU START"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB GEN CTRL L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB GEN CTRL R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB IGN L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB IGN R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB FWD PUMP L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB AFT PUMP L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB FWD PUMP R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB AFT PUMP R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB CTR PUMP L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB CTR PUMP R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB ELEC PUMP C1"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB ELEC PUMP C2"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB DEMAND PUMP L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB DEMAND PUMP R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB ADIRU DC"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB ADIRU AC"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB PACK L"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB PACK R"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB BEACON"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB NAV LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB LOGO LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB WING LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB STROBE LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB LANDING LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB TAXI LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
			{ TEXT("CB TURNOFF LTS"), { TEXT("PULLED"), TEXT("IN") }, 1 },
		};
		check(D.Num() == FAircraftSystems::Count);
		return D;
	}
}

int32 FAircraftSystems::Find(const FString& ControlName)
{
	// The 737's and A320's overhead labels for the same switches.
	static const TMap<FString, FString> Alias = {
		{ TEXT("BAT"), TEXT("BATTERY") }, { TEXT("BAT 1"), TEXT("BATTERY") }, { TEXT("GRD PWR"), TEXT("EXT PWR PRI") }, { TEXT("EXT PWR"), TEXT("EXT PWR PRI") },
		{ TEXT("GEN 1"), TEXT("GEN CTRL L") }, { TEXT("GEN 2"), TEXT("GEN CTRL R") }, { TEXT("BUS TIE"), TEXT("BUS TIE L") },
		{ TEXT("APU MASTER SW"), TEXT("APU") }, { TEXT("IRS"), TEXT("ADIRU") }, { TEXT("ADIRS"), TEXT("ADIRU") },
		{ TEXT("L FWD"), TEXT("FWD PUMP L") }, { TEXT("L AFT"), TEXT("AFT PUMP L") }, { TEXT("R FWD"), TEXT("FWD PUMP R") }, { TEXT("R AFT"), TEXT("AFT PUMP R") },
		{ TEXT("CTR L"), TEXT("CTR PUMP L") }, { TEXT("CTR R"), TEXT("CTR PUMP R") }, { TEXT("CROSSFEED"), TEXT("XFEED FWD") },
		{ TEXT("L TK PUMP 1"), TEXT("FWD PUMP L") }, { TEXT("L TK PUMP 2"), TEXT("AFT PUMP L") }, { TEXT("R TK PUMP 1"), TEXT("FWD PUMP R") }, { TEXT("R TK PUMP 2"), TEXT("AFT PUMP R") },
		{ TEXT("CTR TK PUMP 1"), TEXT("CTR PUMP L") }, { TEXT("CTR TK PUMP 2"), TEXT("CTR PUMP R") }, { TEXT("X FEED"), TEXT("XFEED FWD") },
		{ TEXT("BLEED 1"), TEXT("ENG BLEED L") }, { TEXT("BLEED 2"), TEXT("ENG BLEED R") }, { TEXT("ENG 1 BLEED"), TEXT("ENG BLEED L") }, { TEXT("ENG 2 BLEED"), TEXT("ENG BLEED R") },
		{ TEXT("PACK 1"), TEXT("PACK L") }, { TEXT("PACK 2"), TEXT("PACK R") },
		{ TEXT("ENG START 1"), TEXT("START L") }, { TEXT("ENG START 2"), TEXT("START R") },
		{ TEXT("ENG 1 HYD"), TEXT("ENG PUMP L") }, { TEXT("ENG 2 HYD"), TEXT("ENG PUMP R") }, { TEXT("ELEC 1 HYD"), TEXT("ELEC PUMP C1") }, { TEXT("ELEC 2 HYD"), TEXT("ELEC PUMP C2") },
		{ TEXT("ENG 1 PUMP"), TEXT("ENG PUMP L") }, { TEXT("ENG 2 PUMP"), TEXT("ENG PUMP R") }, { TEXT("BLUE ELEC PUMP"), TEXT("ELEC PUMP C1") }, { TEXT("YELLOW ELEC PUMP"), TEXT("ELEC PUMP C2") },
		{ TEXT("ANTI COLLISION"), TEXT("BEACON") }, { TEXT("POSITION"), TEXT("NAV") }, { TEXT("NAV & LOGO"), TEXT("NAV") },
		{ TEXT("RWY TURN OFF"), TEXT("TURNOFF L") }, { TEXT("LAND L"), TEXT("LANDING L") }, { TEXT("LAND R"), TEXT("LANDING R") }, { TEXT("NOSE"), TEXT("TAXI") } };
	const FString* To = Alias.Find(ControlName);
	const FString& Name = To ? *To : ControlName;
	return Defs().IndexOfByPredicate([&](const FSwitchDef& D) { return Name == D.Name; });
}

TArrayView<const TCHAR* const> FAircraftSystems::Positions(int32 Switch)
{
	return Defs()[Switch].Positions;
}

void FAircraftSystems::Init(bool bColdDark)
{
	for (int32 K = 0; K < Count; ++K)
	{
		Pos[K] = bColdDark && K < CbFlapCtrl ? 0 : Defs()[K].Ready;
	}
	for (double& P : HydPsi)
	{
		P = bColdDark ? 0.0 : 3000.0;
	}
	CabinAltFt = -1e9;   // set to the aircraft's altitude on the first tick
	// Ready to fly, the APU is off and the engines' generators carry the load.
	ApuN = 0;
	bApuRunning = bApuStarting = false;
}

const TCHAR* FAircraftSystems::FailureName(int32 F)
{
	static const TCHAR* const Names[] = { TEXT("ENG FAIL L"), TEXT("ENG FAIL R"), TEXT("FIRE ENG L"), TEXT("FIRE ENG R"), TEXT("FIRE APU"),
		TEXT("GEN L"), TEXT("GEN R"), TEXT("HYD L"), TEXT("HYD C"), TEXT("HYD R"), TEXT("DECOMPRESSION"), TEXT("GEAR STUCK"),
		TEXT("FUEL LEAK L"), TEXT("FUEL LEAK R"), TEXT("ADIRU") };
	static_assert(UE_ARRAY_COUNT(Names) == FailCount, "one name per failure");
	return F >= 0 && F < FailCount ? Names[F] : TEXT("");
}

int32 FAircraftSystems::FindFailure(const FString& Name)
{
	const FString Want = Name.Replace(TEXT("_"), TEXT(" ")).TrimStartAndEnd();
	for (int32 F = 0; F < FailCount; ++F)
	{
		if (Want.Equals(FailureName(F), ESearchCase::IgnoreCase))
		{
			return F;
		}
	}
	return -1;
}

void FAircraftSystems::Step(int32 Switch, int32 Steps)
{
	const int32 N = Defs()[Switch].Positions.Num();
	Pos[Switch] = N == 2 ? 1 - Pos[Switch] : FMath::Clamp(Pos[Switch] + Steps, 0, N - 1);
	if (Switch == Apu && Pos[Apu] == 2)
	{
		ApuStartHold = 1.0;
	}
}

bool FAircraftSystems::Powered(int32 Light) const
{
	int32 Cb = -1;
	switch (Light)
	{
	case Beacon: Cb = CbBeacon; break;
	case Nav: Cb = CbNav; break;
	case Logo: Cb = CbLogo; break;
	case Wing: Cb = CbWing; break;
	case Strobe: Cb = CbStrobe; break;
	case Taxi: Cb = CbTaxi; break;
	case LandingL: case LandingN: case LandingR: Cb = CbLanding; break;
	case TurnoffL: case TurnoffR: Cb = CbTurnoff; break;
	default: break;
	}
	return On(Light) && (Cb < 0 || On(Cb));
}

void FAircraftSystems::Tick(double Dt, const FInputs& In)
{
	FMemory::Memzero(bFault);
	Messages.Reset();
	auto Caution = [&](const FString& S) { Messages.Add({ S, true }); };
	auto Memo = [&](const FString& S) { Messages.Add({ S, false }); };

	// DC: the main battery. Without it nothing else can start.
	bDc = On(Battery);
	bExtAvailable = In.bExtAvailable;

	// The APU: START (sprung, back to ON after a second) begins the start if there is DC; it
	// spools to 100% in about 40 s and runs while the selector stays at ON. OFF or the battery
	// switched off shuts it down.
	if (ApuStartHold > 0)
	{
		ApuStartHold -= Dt;
		if (ApuStartHold <= 0 && Pos[Apu] == 2)
		{
			Pos[Apu] = 1;
		}
	}
	if (Pos[Apu] == 2 && bDc && On(CbApuStart))
	{
		bApuStarting = true;
	}
	if (Pos[Apu] == 0 || !bDc)
	{
		bApuStarting = false;
	}
	ApuN = bApuStarting ? FMath::Min(100.0, ApuN + Dt * 100.0 / 40.0) : FMath::Max(0.0, ApuN - Dt * 100.0 / 25.0);
	bApuRunning = bApuStarting && ApuN >= 95.0;

	// AC: ground power, the APU generator or an engine generator (above 50% N2).
	const bool bExt = bExtAvailable && (On(ExtPwrPri) || On(ExtPwrSec));
	const bool bApuGen = bApuRunning && On(ApuGen);
	const bool bEngGen[2] = { In.bRunning[0] && In.N2[0] > 50.0 && On(GenL) && On(CbGenCtrlL) && !Failed[FailGenL],
		In.bRunning[1] && In.N2[1] > 50.0 && On(GenR) && On(CbGenCtrlR) && !Failed[FailGenR] };
	// Each engine also turns a backup generator, which takes over its side when the main one drops
	// off (an IDG disconnected or its switch off) and nothing else powers the buses.
	for (int32 E = 0; E < 2; ++E)
	{
		bBackupOn[E] = In.bBackupGen[E] && In.bRunning[E] && In.N2[E] > 50.0 && !bEngGen[E] && !bExt && !bApuGen;
	}
	// The P6 panel carries the AC buses' feeders: with its breakers out nothing reaches them.
	bAc = bDc && In.bP6In && (bExt || bApuGen || bEngGen[0] || bEngGen[1] || bBackupOn[0] || bBackupOn[1]);
	const bool bOwn[2] = { bEngGen[0] || bBackupOn[0], bEngGen[1] || bBackupOn[1] };
	const bool bTieBus = bExt || bApuGen || (On(BusTieL) && bOwn[0]) || (On(BusTieR) && bOwn[1]);
	bAcBus[0] = bDc && In.bP6In && (bOwn[0] || (On(BusTieL) && bTieBus));
	bAcBus[1] = bDc && In.bP6In && (bOwn[1] || (On(BusTieR) && bTieBus));
	// In flight on one generator, the galleys, utility buses and the C2 electric pump are shed.
	const int32 Sources = int32(bExt) + int32(bApuGen) + int32(bOwn[0]) + int32(bOwn[1]);
	bLoadShed = bAc && In.bAirborne && Sources == 1;

	// Fires. Pulling a handle cuts the fuel (the cockpit does that), turning it fires a bottle,
	// which puts the fire out in about 4 s. On the ground the APU shuts down and fires its own bottle.
	// An engine fire left burning for 90 s burns through and the engine fails.
	for (int32 F = 0; F < 3; ++F)
	{
		if (!Failed[FireEngL + F])
		{
			FireS[F] = BottleS[F] = 0;
			continue;
		}
		FireS[F] += Dt;
		const bool bAuto = F == 2 && !In.bAirborne;
		if (bAuto)
		{
			Pos[Apu] = 0;
		}
		if (bAuto || (In.bFirePulled[F] && In.bFireTurned[F]))
		{
			BottleS[F] += Dt;
		}
		if (BottleS[F] > 4.0)
		{
			Failed[FireEngL + F] = false;
		}
		else if (F < 2 && FireS[F] > 90.0)
		{
			Failed[FailEngL + F] = true;
		}
	}
	if (Failed[FireApu] && Pos[Apu] != 0 && In.bFirePulled[2])
	{
		Pos[Apu] = 0;
	}

	// Bleed air: each engine feeds its own side's duct and the APU the centre, and the isolation
	// valves join the centre to either side. Each engine's starter and pack take the air in its side's duct.
	// The APU overheats feeding both packs and an engine start while its generator carries the
	// whole aircraft: after 30 s it sheds its bleed air (APU LIMIT) until it has cooled.
	const bool bApuLoaded = bApuRunning && On(ApuBleed) && bApuGen && !bEngGen[0] && !bEngGen[1] && bPack[0] && bPack[1] && (bStarter[0] || bStarter[1]);
	ApuHeat = FMath::Clamp(ApuHeat + (bApuLoaded ? Dt : -Dt * 0.5), 0.0, 60.0);
	bApuLimit = bApuRunning && (ApuHeat > 30.0 || (bApuLimit && ApuHeat > 0.0));
	const bool bSrc[3] = { In.bRunning[0] && On(EngBleedL), bApuRunning && On(ApuBleed) && !bApuLimit, In.bRunning[1] && On(EngBleedR) };
	bDuct[1] = bSrc[1] || (In.bIsln[0] && bSrc[0]) || (In.bIsln[1] && bSrc[2]);
	bDuct[0] = bSrc[0] || (In.bIsln[0] && bDuct[1]);
	bDuct[2] = bSrc[2] || (In.bIsln[1] && bDuct[1]);
	bDuctPress = bDuct[0] || bDuct[1] || bDuct[2];

	// Fuel: an engine has pump pressure from its own side's pumps, the centre pumps, or the other
	// side's through an open crossfeed. The pumps need AC.
	auto Pump = [&](int32 Sw, int32 Cb) { return bAc && On(Sw) && On(Cb); };
	const bool bSidePumps[2] = { Pump(FwdPumpL, CbFwdPumpL) || Pump(AftPumpL, CbAftPumpL), Pump(FwdPumpR, CbFwdPumpR) || Pump(AftPumpR, CbAftPumpR) };
	const bool bCtr = Pump(CtrPumpL, CbCtrPumpL) || Pump(CtrPumpR, CbCtrPumpR);
	const bool bXfeed = On(XfeedFwd) || On(XfeedAft);
	for (int32 E = 0; E < 2; ++E)
	{
		bFuelPress[E] = bSidePumps[E] || bCtr || (bXfeed && bSidePumps[1 - E]);
	}

	// Engine start: START engages the air starter while there is bleed air and DC, and drops back
	// to NORM at 50% N2. FUEL CONTROL to RUN opens the fuel valve; JSBSim lights the engine once
	// N2 passes 15%. CUTOFF shuts it down.
	const int32 StartSw[2] = { StartL, StartR }, FuelSw[2] = { FuelCtlL, FuelCtlR };
	for (int32 E = 0; E < 2; ++E)
	{
		// The selector drops back to NORM at 50% N2 as the real one does, but the start carries on
		// (starter and ignition) until the engine reaches idle and runs, or the fuel is cut off
		// after the start has passed 50%.
		if (On(StartSw[E]))
		{
			bStarting[E] = true;
		}
		if (In.bRunning[E] || (!On(StartSw[E]) && !On(FuelSw[E]) && In.N2[E] >= 50.0) || In.N2[E] < 1.0 && !On(StartSw[E]))
		{
			bStarting[E] = false;
		}
		if (On(StartSw[E]) && In.N2[E] >= 50.0)
		{
			Pos[StartSw[E]] = 0;
		}
		bStarter[E] = bStarting[E] && bDuct[E == 0 ? 0 : 2] && bDc;
		// With AUTOSTART on, FUEL CONTROL goes to RUN with the starter and the engine control holds
		// the fuel back until N2 is high enough to light it.
		bCutoff[E] = !On(FuelSw[E]) || !bDc || (On(Autostart) && bStarting[E] && !In.bRunning[E] && In.N2[E] < 22.0);
		// With its ignition breaker out an engine turns on the starter but never lights; one already
		// running carries on.
		if (!In.bRunning[E] && !On(E == 0 ? CbIgnL : CbIgnR))
		{
			bCutoff[E] = true;
		}
	}

	// Hydraulics. Left and right: each engine's pump while the core turns, and an electric demand
	// pump that AUTO runs when the engine pump isn't delivering. Centre: two electric pumps, two air
	// driven demand pumps on bleed air that AUTO runs when the electric ones aren't, and the ram air
	// turbine, which drops out by itself in flight with both engines out.
	const bool bEngPump[2] = { On(EngPumpL) && In.N2[0] > 45.0, On(EngPumpR) && In.N2[1] > 45.0 };
	const int32 DemSw[2] = { DemandL, DemandR }, DemCb[2] = { CbDemandL, CbDemandR };
	bool bDrive[3];
	for (int32 E = 0; E < 2; ++E)
	{
		const bool bDem = bAc && On(DemCb[E]) && (Pos[DemSw[E]] == 2 || (Pos[DemSw[E]] == 1 && !bEngPump[E]));
		bDrive[E == 0 ? 0 : 2] = bEngPump[E] || bDem;
		bFault[E == 0 ? EngPumpL : EngPumpR] = On(E == 0 ? EngPumpL : EngPumpR) && !bEngPump[E];
	}
	const bool bElecC[2] = { Pump(ElecPumpC1, CbElecPumpC1), Pump(ElecPumpC2, CbElecPumpC2) && !bLoadShed };
	bFault[ElecPumpC1] = On(ElecPumpC1) && !bElecC[0];
	bFault[ElecPumpC2] = On(ElecPumpC2) && !bElecC[1];
	auto AirDem = [&](int32 Sw) { return bDuct[1] && (Pos[Sw] == 2 || (Pos[Sw] == 1 && !bElecC[0] && !bElecC[1])); };
	if (In.bAirborne && ((In.IasKts > 120.0 && !In.bRunning[0] && !In.bRunning[1]) || In.bRatSwitch))
	{
		bRat = true;   // it stays out until it is stowed on the ground
	}
	if (!In.bAirborne && In.IasKts < 5.0)
	{
		bRat = false;
	}
	bDrive[1] = bElecC[0] || bElecC[1] || AirDem(AirDemandC1) || AirDem(AirDemandC2) || bRat;
	for (int32 S = 0; S < 3; ++S)
	{
		if (Failed[FailHydL + S])
		{
			bDrive[S] = false;    // the fluid is gone: nothing can drive it
			HydPsi[S] = FMath::Max(0.0, HydPsi[S] - Dt * 600.0);
		}
	}
	for (int32 S = 0; S < 3; ++S)
	{
		// Pressure builds in a second or two and bleeds away over about 20 s once nothing drives it.
		HydPsi[S] = bDrive[S] ? FMath::Min(3000.0, HydPsi[S] + (3050.0 - HydPsi[S]) * FMath::Min(1.0, Dt * 2.5)) : FMath::Max(0.0, HydPsi[S] - Dt * 150.0);
		bHyd[S] = HydPsi[S] >= 1500.0;
	}
	ControlPower = FMath::Clamp(FMath::Max3(HydPsi[0], HydPsi[1], HydPsi[2]) / 1500.0, 0.0, 1.0);
	bFlapsWork = bHyd[1] && On(CbFlapCtrl);
	bGearUpWorks = bHyd[1] && On(CbGearCtrl);
	bAutoflight = bAc && (On(CbAfdcL) || On(CbAfdcC) || On(CbAfdcR));

	// Air conditioning: a pack runs on bleed air and AC, and both close while an engine starts so the
	// starter gets all the air. Either one keeps the cabin pressurized: it climbs with the aircraft to
	// 6,000 ft and then slowly to 8,000 ft at 43,000. With neither, it leaks up towards the outside.
	const bool bAnyStarter = bStarter[0] || bStarter[1];
	for (int32 E = 0; E < 2; ++E)
	{
		const int32 Sw = E == 0 ? PackL : PackR;
		bPack[E] = On(Sw) && On(E == 0 ? CbPackL : CbPackR) && bAc && bDuct[E == 0 ? 0 : 2] && !bAnyStarter;
		bFault[Sw] = On(Sw) && !bPack[E] && bDc && !bAnyStarter;
	}
	if (CabinAltFt < -1e8)
	{
		CabinAltFt = In.AltitudeFt;
	}
	double Target = In.AltitudeFt <= 6000.0 ? In.AltitudeFt : FMath::Min(8000.0, 6000.0 + (In.AltitudeFt - 6000.0) * 2000.0 / 37000.0);
	// Coming down, the cabin heads for the landing altitude (the destination's elevation unless
	// LANDING ALT is set by hand), so it arrives unpressurized at the field.
	const double LandAlt = In.LandingAltFt >= 0 ? In.LandingAltFt : In.DestElevationFt;
	if (In.bAirborne && In.VsFpm < -300.0 && In.AltitudeFt > LandAlt)
	{
		Target = FMath::Clamp(Target, LandAlt - 200.0, FMath::Max(LandAlt - 200.0, 8000.0));
	}
	const bool bPressAir = bPack[0] || bPack[1];
	if (In.bOutflowMan)
	{
		// By hand: the valves move about 10% a second while OUTFLOW MAN is held open or closed. With
		// air coming in the cabin climbs as they open and comes down as they shut, round the
		// opening that would hold it level.
		Outflow = FMath::Clamp(Outflow + In.OutflowCmd * Dt * 0.1, 0.0, 1.0);
		CabinRateFpm = bPressAir ? FMath::Clamp((Outflow - 0.3) * 6000.0, -2000.0, 4000.0) : FMath::Clamp((In.AltitudeFt - CabinAltFt) * 0.5, -3000.0, 3000.0);
		CabinAltFt = FMath::Min(CabinAltFt + CabinRateFpm * Dt / 60.0, FMath::Max(In.AltitudeFt, CabinAltFt));
	}
	else
	{
		CabinRateFpm = bPressAir ? FMath::Clamp((Target - CabinAltFt) * 2.0, -1500.0, 1500.0)
		                         : FMath::Clamp((In.AltitudeFt - CabinAltFt) * 0.5, -3000.0, 3000.0);
		CabinAltFt += CabinRateFpm * Dt / 60.0;
		Outflow = FMath::Clamp(0.3 + CabinRateFpm / 6000.0, 0.0, 1.0);
	}
	// A decompression: the cabin climbs to the outside air in well under a minute. The passengers'
	// masks drop at 14,000 ft and stay down until the aircraft is back on the ground.
	if (Failed[FailDecomp] && In.bAirborne)
	{
		CabinRateFpm = FMath::Max(0.0, (In.AltitudeFt - CabinAltFt) * 2.0);
		CabinAltFt = FMath::Min(In.AltitudeFt, CabinAltFt + CabinRateFpm * Dt / 60.0);
	}
	bMasks = In.bAirborne && (bMasks || CabinAltFt > 14000.0);

	// Zone temperatures: with a pack running each zone heads for its knob (trim air mixes in hot air
	// zone by zone; without it every zone gets the packs' one temperature, the knobs' average, and
	// more slowly). With no pack they drift towards the outside air.
	const bool bTrim = In.bTrimAir[0] || In.bTrimAir[1];
	const double Mean = (In.ZoneSelC[0] + In.ZoneSelC[1]) / 2.0;
	for (int32 Z = 0; Z < 3; ++Z)
	{
		const double Want = bPressAir ? (bTrim || Z == 2 ? In.ZoneSelC[Z] : Mean) : In.OutsideC + 5.0;
		const double Tau = bPressAir ? (bTrim ? 90.0 : 240.0) : 900.0;
		ZoneC[Z] += (Want - ZoneC[Z]) * FMath::Min(1.0, Dt / Tau);
	}

	// The engine display's alert list.
	const TCHAR* Side[2] = { TEXT("L"), TEXT("R") };
	if (!bDc)
	{
		return;   // nothing powered, nothing shown
	}
	if (!bAc)
	{
		Caution(TEXT("ELEC AC BUS L"));
		Caution(TEXT("ELEC AC BUS R"));
	}
	for (int32 E = 0; E < 2; ++E)
	{
		if (In.bRunning[E] && !bFuelPress[E])
		{
			Caution(FString::Printf(TEXT("FUEL PRESS ENG %s"), Side[E]));
		}
		if (In.bRunning[E] && (!On(E == 0 ? GenL : GenR) || !On(E == 0 ? CbGenCtrlL : CbGenCtrlR) || Failed[FailGenL + E]))
		{
			Caution(FString::Printf(TEXT("ELEC GEN OFF %s"), Side[E]));
		}
		if (!In.bRunning[E] && On(FuelSw[E]) && !bStarter[E] && !bStarting[E] && In.N2[E] < 15.0)
		{
			Caution(FString::Printf(TEXT("ENG FAIL %s"), Side[E]));
		}
		if (On(StartSw[E]) && !bDuct[E == 0 ? 0 : 2])
		{
			Caution(FString::Printf(TEXT("ENG %s START: NO BLEED AIR"), Side[E]));
		}
	}
	// The failures' own alerts, fire first.
	for (int32 F = 0; F < 3; ++F)
	{
		if (Failed[FireEngL + F])
		{
			Caution(F < 2 ? FString::Printf(TEXT("FIRE ENG %s"), Side[F]) : FString(TEXT("FIRE APU")));
		}
	}
	for (int32 S = 0; S < 3; ++S)
	{
		if (Failed[FailHydL + S])
		{
			Caution(FString::Printf(TEXT("HYD QTY LOW %s"), S == 0 ? TEXT("L") : S == 1 ? TEXT("C") : TEXT("R")));
		}
	}
	if (bMasks)
	{
		Memo(TEXT("PASS OXYGEN ON"));
	}
	if (Failed[FailAdiru])
	{
		Caution(TEXT("NAV ADIRU"));
	}
	if (bApuLimit)
	{
		Caution(TEXT("APU LIMIT"));
	}
	if (bLoadShed)
	{
		Caution(TEXT("ELEC UTIL BUS L"));
		Caution(TEXT("ELEC UTIL BUS R"));
	}
	// Fuel: under a tonne in either main tank, the main tanks more than 1.5 t apart, or fuel left in
	// the centre tank with both its pumps off.
	if (FMath::Min(In.FuelKg[0], In.FuelKg[1]) < 1000.0)
	{
		Caution(TEXT("FUEL LOW"));
	}
	if (FMath::Abs(In.FuelKg[0] - In.FuelKg[1]) > 1500.0)
	{
		Caution(TEXT("FUEL IMBALANCE"));
	}
	if (In.FuelKg[2] > 1000.0 && !On(CtrPumpL) && !On(CtrPumpR) && In.bAirborne)
	{
		Caution(TEXT("FUEL IN CENTER"));
	}
	if (CabinAltFt > 10000.0)
	{
		Caution(TEXT("CABIN ALTITUDE"));
	}
	const TCHAR* Sys[3] = { TEXT("L"), TEXT("C"), TEXT("R") };
	for (int32 S = 0; S < 3; ++S)
	{
		if (!bHyd[S])
		{
			Caution(FString::Printf(TEXT("HYD PRESS SYS %s"), Sys[S]));
		}
	}
	for (int32 E = 0; E < 2; ++E)
	{
		if (bFault[E == 0 ? PackL : PackR])
		{
			Caution(FString::Printf(TEXT("PACK %s"), Side[E]));
		}
	}
	if (!On(CbFlapCtrl) || (In.bAirborne && !bHyd[1]))
	{
		Caution(TEXT("FLAPS PRIMARY FAIL"));
	}
	if (!On(CbAfdcL) && !On(CbAfdcC) && !On(CbAfdcR))
	{
		Caution(TEXT("AUTOPILOT"));
	}
	if (bRat)
	{
		Memo(TEXT("RAM AIR TURBINE"));
	}
	for (int32 E = 0; E < 2; ++E)
	{
		if (In.bRunning[E] && !In.bBackupGen[E])
		{
			Caution(FString::Printf(TEXT("ELEC BACKUP GEN %s"), Side[E]));
		}
		if (bBackupOn[E])
		{
			Memo(FString::Printf(TEXT("BACKUP GEN %s ON LINE"), Side[E]));
		}
		if (!In.bIsln[E])
		{
			Memo(FString::Printf(TEXT("BLEED ISLN %s CLOSED"), Side[E]));
		}
	}
	if (!In.bTrimAir[0] && !In.bTrimAir[1] && (bPack[0] || bPack[1]))
	{
		Caution(TEXT("TRIM AIR"));
	}
	if (In.bOutflowMan && CabinAltFt > 8500.0)
	{
		Caution(TEXT("CABIN ALT AUTO"));
	}
	if (On(Apu) && ApuN > 0 && !bApuRunning)
	{
		Memo(FString::Printf(TEXT("APU STARTING  %.0f%%"), ApuN));
	}
	if (bApuRunning)
	{
		Memo(TEXT("APU RUNNING"));
	}
	if (bExtAvailable && !bExt)
	{
		Memo(TEXT("EXT PWR AVAIL"));
	}
	for (int32 E = 0; E < 2; ++E)
	{
		if (bStarter[E])
		{
			Memo(FString::Printf(TEXT("ENG %s STARTING  N2 %.0f%%"), Side[E], In.N2[E]));
		}
	}
	if (!On(Adiru) || (!On(CbAdiruDc) && !On(CbAdiruAc)))
	{
		Memo(TEXT("ADIRU OFF"));
	}
}
