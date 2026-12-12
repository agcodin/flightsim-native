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
			{ TEXT("LOGO"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("WING"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("STROBE"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("TAXI"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("LANDING L"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("LANDING N"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("LANDING R"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("TURNOFF L"), { TEXT("OFF"), TEXT("ON") }, 0 },
			{ TEXT("TURNOFF R"), { TEXT("OFF"), TEXT("ON") }, 0 },
		};
		check(D.Num() == FAircraftSystems::Count);
		return D;
	}
}

int32 FAircraftSystems::Find(const FString& ControlName)
{
	return Defs().IndexOfByPredicate([&](const FSwitchDef& D) { return ControlName == D.Name; });
}

TArrayView<const TCHAR* const> FAircraftSystems::Positions(int32 Switch)
{
	return Defs()[Switch].Positions;
}

void FAircraftSystems::Init(bool bColdDark)
{
	for (int32 K = 0; K < Count; ++K)
	{
		Pos[K] = bColdDark ? 0 : Defs()[K].Ready;
	}
	// Ready to fly, the APU is off and the engines' generators carry the load.
	ApuN = 0;
	bApuRunning = bApuStarting = false;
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

void FAircraftSystems::Tick(double Dt, const FInputs& In)
{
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
	if (Pos[Apu] == 2 && bDc)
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
	const bool bEngGen[2] = { In.bRunning[0] && In.N2[0] > 50.0 && On(GenL), In.bRunning[1] && In.N2[1] > 50.0 && On(GenR) };
	bAc = bDc && (bExt || bApuGen || bEngGen[0] || bEngGen[1]);

	// Bleed air for the starters: the APU's or a running engine's.
	bDuctPress = (bApuRunning && On(ApuBleed)) || (In.bRunning[0] && On(EngBleedL)) || (In.bRunning[1] && On(EngBleedR));

	// Fuel: an engine has pump pressure from its own side's pumps, the centre pumps, or the other
	// side's through an open crossfeed. The pumps need AC.
	const bool bSidePumps[2] = { bAc && (On(FwdPumpL) || On(AftPumpL)), bAc && (On(FwdPumpR) || On(AftPumpR)) };
	const bool bCtr = bAc && (On(CtrPumpL) || On(CtrPumpR));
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
		bStarter[E] = bStarting[E] && bDuctPress && bDc;
		// With AUTOSTART on, FUEL CONTROL goes to RUN with the starter and the engine control holds
		// the fuel back until N2 is high enough to light it.
		bCutoff[E] = !On(FuelSw[E]) || !bDc || (On(Autostart) && bStarting[E] && !In.bRunning[E] && In.N2[E] < 22.0);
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
		if (In.bRunning[E] && !On(E == 0 ? GenL : GenR))
		{
			Caution(FString::Printf(TEXT("ELEC GEN OFF %s"), Side[E]));
		}
		if (!In.bRunning[E] && On(FuelSw[E]) && !bStarter[E] && !bStarting[E] && In.N2[E] < 15.0)
		{
			Caution(FString::Printf(TEXT("ENG FAIL %s"), Side[E]));
		}
		if (On(StartSw[E]) && !bDuctPress)
		{
			Caution(FString::Printf(TEXT("ENG %s START: NO BLEED AIR"), Side[E]));
		}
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
	if (!On(Adiru))
	{
		Memo(TEXT("ADIRU OFF"));
	}
}
