// The flight deck's controls beyond the systems panel: the MCP, the levers and trims, the EFIS and
// display select panels, the radios, fire handles, fuel jettison, the GPWS inhibits and the rest.
// Each either works the aircraft directly (WorkCockpitControl) or keeps its own position in the
// cockpit component, which UpdateCockpitEffects reads each frame.

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "Cockpit.h"
#include "FlightPanels.h"
#include "FlightSimGameMode.h"
#include "JSBSimMovementComponent.h"

namespace
{
	const TCHAR* const RadioNames[] = { TEXT("VHF L"), TEXT("VHF C"), TEXT("VHF R"), TEXT("HF") };
	const TCHAR* const DisplayPages[] = { TEXT("ENG"), TEXT("STAT"), TEXT("ELEC"), TEXT("HYD"), TEXT("FUEL"), TEXT("AIR"), TEXT("DOOR"), TEXT("GEAR"),
		TEXT("FCTL"), TEXT("CAM"), TEXT("CHKL"), TEXT("COMM"), TEXT("NAV") };
}

void AAircraftPawn::SetUpCockpitWiring()
{
	if (!Cockpit)
	{
		return;
	}
	Cockpit->OnWork = [this](const FCockpitControlTag& T, int32 Steps) { return WorkCockpitControl(T, Steps); };
	Cockpit->OnDescribe = [this](const FCockpitControlTag& T) { return DescribeCockpitControl(T); };
}

void AAircraftPawn::DumpCockpitWiring() const
{
	// -DumpControls (tests): lists every control once the deck is built, with what drives it:
	// SYS (a systems switch), LIGHT (a flight deck light), OWN (the aircraft handles it), EFFECT
	// (a generic switch something reads) or SHOWN (a generic switch nothing reads yet).
	if (!Cockpit || !FParse::Param(FCommandLine::Get(), TEXT("DumpControls")))
	{
		return;
	}
	FString Src;
	for (const TCHAR* File : { TEXT("AircraftCockpit.cpp"), TEXT("AircraftPawn.cpp"), TEXT("Cockpit.cpp"), TEXT("FlightSimHUD.cpp"), TEXT("FlightSimHUDPages.cpp") })
	{
		FString One;
		FFileHelper::LoadFileToString(One, *(FPaths::GameSourceDir() / TEXT("FlightSim") / File));
		Src += One;
	}
	for (const FCockpitControlTag& T : Cockpit->GetControls())
	{
		const TCHAR* What = TEXT("SHOWN");
		if (FAircraftSystems::Find(T.Name) >= 0)
		{
			What = TEXT("SYS");
		}
		else if (T.Light >= 0)
		{
			What = TEXT("LIGHT");
		}
		else if (!DescribeCockpitControl(T).IsEmpty())
		{
			What = TEXT("OWN");
		}
		else if (Src.Contains(FString::Printf(TEXT("TEXT(\"%s\")"), *T.Name)))
		{
			What = TEXT("EFFECT");
		}
		UE_LOG(LogTemp, Display, TEXT("CTRL %s | %s | %s | %s"), What, *T.Panel, *T.Name, *T.Does);
	}
}

int32 AAircraftPawn::GetCockpitPosition(const TCHAR* Name) const
{
	return Cockpit ? Cockpit->GetPosition(Name) : -1;
}

int32 AAircraftPawn::GetCockpitPositionOn(const TCHAR* Panel, const TCHAR* Name) const
{
	return Cockpit ? Cockpit->GetPositionOn(Panel, Name) : -1;
}

FString AAircraftPawn::GetCockpitPositionNameOn(const TCHAR* Panel, const TCHAR* Name) const
{
	return Cockpit ? Cockpit->GetPositionNameOn(Panel, Name) : FString();
}

float AAircraftPawn::GetRadioVolume() const
{
	// The louder of the two pilots' VHF L knobs, OFF to MAX in four steps; 1 where there's no audio panel.
	const int32 L = GetCockpitPositionOn(TEXT("AUDIO CONTROL L"), TEXT("VOL VHF L")), R = GetCockpitPositionOn(TEXT("AUDIO CONTROL R"), TEXT("VOL VHF L"));
	if (L < 0 && R < 0)
	{
		return 1.0f;
	}
	return FMath::Max(L, R) / 2.0f;   // MED is the usual level
}

float AAircraftPawn::GetInterphoneVolume() const
{
	const int32 L = GetCockpitPositionOn(TEXT("AUDIO CONTROL L"), TEXT("VOL INT")), R = GetCockpitPositionOn(TEXT("AUDIO CONTROL R"), TEXT("VOL INT"));
	return L < 0 && R < 0 ? 1.0f : FMath::Max(L, R) / 2.0f;
}

bool AAircraftPawn::CanTransmitVhfL() const
{
	const int32 L = GetCockpitPositionOn(TEXT("AUDIO CONTROL L"), TEXT("MIC VHF L")), R = GetCockpitPositionOn(TEXT("AUDIO CONTROL R"), TEXT("MIC VHF L"));
	return (L < 0 && R < 0) || L == 1 || R == 1;
}

void AAircraftPawn::FillCockpitSystemsInputs(FAircraftSystems::FInputs& In) const
{
	if (!Cockpit)
	{
		return;
	}
	auto Pos = [this](const TCHAR* Name) { return Cockpit->GetPosition(Name); };
	auto Name = [this](const TCHAR* N) { return Cockpit->GetPositionName(N); };
	// Switches this deck doesn't have (-1) leave the inputs at their defaults.
	auto Set = [](bool& B, int32 P) { if (P >= 0) { B = P == 1; } };
	Set(In.bIsln[0], Pos(TEXT("ISLN L")));
	Set(In.bIsln[1], Pos(TEXT("ISLN R")));
	Set(In.bBackupGen[0], Pos(TEXT("BACKUP GEN L")));
	Set(In.bBackupGen[1], Pos(TEXT("BACKUP GEN R")));
	Set(In.bP6In, Pos(TEXT("P6 BREAKERS")));
	Set(In.bTrimAir[0], Pos(TEXT("TRIM AIR L")));
	Set(In.bTrimAir[1], Pos(TEXT("TRIM AIR R")));
	const TCHAR* Fire[] = { TEXT("FIRE L"), TEXT("FIRE R"), TEXT("FIRE APU") };
	for (int32 F = 0; F < 3; ++F)
	{
		In.bFirePulled[F] = Pos(Fire[F]) >= 1;
		In.bFireTurned[F] = Pos(Fire[F]) == 2;
	}
	In.bOutflowMan = Name(TEXT("OUTFLOW FWD")) == TEXT("MAN") || Name(TEXT("OUTFLOW AFT")) == TEXT("MAN");
	In.OutflowCmd = Name(TEXT("OUTFLOW MAN")) == TEXT("OPEN") ? 1 : Name(TEXT("OUTFLOW MAN")) == TEXT("CLOSE") ? -1 : 0;
	const FString Ldg = Name(TEXT("LANDING ALT"));
	In.LandingAltFt = Ldg.IsEmpty() || Ldg == TEXT("AUTO") ? -1.0 : FCString::Atod(*Ldg);
	In.DestElevationFt = Route.Num() && Route.Last().bAirport ? Route.Last().ElevationFt : 0.0;
	const TCHAR* Zones[] = { TEXT("TEMP FLT DECK"), TEXT("TEMP CABIN"), TEXT("TEMP CARGO") };
	for (int32 Z = 0; Z < 3; ++Z)
	{
		const FString Sel = Name(Zones[Z]);
		if (!Sel.IsEmpty())
		{
			In.ZoneSelC[Z] = Sel == TEXT("AUTO") ? (Z == 2 ? 18.0 : 22.0) : FCString::Atod(*Sel);
		}
	}
	// The standard atmosphere's outside air, with a JSBSim-free guess from the height.
	In.OutsideC = FMath::Max(-56.5, 15.0 - 1.98 * In.AltitudeFt / 1000.0);
	In.VsFpm = FDM->AircraftState.AltitudeRateFtps * 60.0;
}

bool AAircraftPawn::IsFireTest() const
{
	return GetWorld() && GetWorld()->GetRealTimeSeconds() < FireTestUntil;
}

bool AAircraftPawn::WorkCockpitControl(const FCockpitControlTag& T, int32 Steps)
{
	const FString& N = T.Name;
	const double Now = GetWorld()->GetTimeSeconds();
	// The mode control panel. The knobs turn a step a click (the wheel spins them).
	if (N == TEXT("A/P")) { ToggleAutopilot(); return true; }
	if (N == TEXT("A/P DISENGAGE") || N == TEXT("A/P DISCONNECT"))
	{
		if (AP.bOn)
		{
			ToggleAutopilot();
		}
		return true;
	}
	if (N == TEXT("A/T")) { AP.bAutoThrottle = !AP.bAutoThrottle; return true; }
	if (N == TEXT("LNAV")) { ToggleLnav(); return true; }
	if (N == TEXT("VNAV")) { ToggleVnav(); return true; }
	if (N == TEXT("APP") || N == TEXT("LOC")) { ToggleApproach(); return true; }
	if (N == TEXT("FLCH"))
	{
		// Flight level change: off the FMC profile, straight to the selected altitude at the selected speed.
		AP.bVnav = false;
		AP.bAutoThrottle = true;
		return true;
	}
	if (N == TEXT("HOLD"))
	{
		AP.bLnav = false;
		AP.HeadingDeg = FMath::Fmod(FDM->AircraftState.LocalEulerAngles.Yaw + 360.0, 360.0);
		return true;
	}
	if (N == TEXT("HDG/TRK"))
	{
		AP.bLnav = false;
		AP.HeadingDeg = FMath::Fmod(FMath::RoundToDouble(AP.HeadingDeg) + Steps + 360.0, 360.0);
		return true;
	}
	if (N == TEXT("IAS/MACH")) { AP.SpeedKts = FMath::Clamp(FMath::RoundToDouble(AP.SpeedKts) + Steps, 100.0, 350.0); return true; }
	if (N == TEXT("ALTITUDE")) { AP.AltitudeFt = FMath::Clamp(FMath::RoundToDouble(AP.AltitudeFt / 100.0) * 100.0 + Steps * 100.0, 0.0, 43000.0); return true; }
	if (N == TEXT("V/S WHEEL")) { VsSelFpm = FMath::Clamp(VsSelFpm + Steps * 100.0, -8000.0, 6000.0); return true; }
	// The control stand.
	if (N.StartsWith(TEXT("THRUST LEVER")))
	{
		// Moving a lever by hand overrides the autothrottle, as on the real one.
		AP.bAutoThrottle = false;
		Throttle = FMath::Clamp(Throttle + 0.05 * Steps, 0.0, 1.0);
		return true;
	}
	if (N.StartsWith(TEXT("REVERSE LEVER"))) { OnReverseToggle(); return true; }
	if (N == TEXT("FLAP LEVER")) { Steps > 0 ? FlapsDown() : FlapsUp(); return true; }
	if (N == TEXT("SPEED BRAKE")) { Steps > 0 ? ToggleSpeedbrake() : ToggleSpeedbrakeArm(); return true; }
	if (N == TEXT("PARKING BRAKE")) { ToggleParkingBrake(); return true; }
	if (N == TEXT("LANDING GEAR")) { ToggleGear(); return true; }
	if (N == TEXT("ALTN GEAR"))
	{
		AltnGearDown();
		return true;
	}
	if (N == TEXT("AUTOBRAKE")) { SetAutobrake(Autobrake + Steps); return true; }
	if (N == TEXT("STAB TRIM") || N == TEXT("ALTN PITCH TRIM"))
	{
		// A click is nose up, a right click nose down (JSBSim's trim is nose down positive).
		FDM->Commands.PitchTrim = FMath::Clamp(FDM->Commands.PitchTrim - 0.02 * Steps, -1.0, 1.0);
		return true;
	}
	if (N == TEXT("AILERON TRIM")) { FDM->Commands.RollTrim = FMath::Clamp(FDM->Commands.RollTrim + 0.02 * Steps, -1.0, 1.0); return true; }
	if (N == TEXT("RUDDER TRIM")) { FDM->Commands.YawTrim = FMath::Clamp(FDM->Commands.YawTrim + 0.02 * Steps, -1.0, 1.0); return true; }
	// The lower centre display's pages.
	for (const TCHAR* Page : DisplayPages)
	{
		if (N == Page && T.Panel.Contains(TEXT("DISPLAY SELECT")))
		{
			LowerPage = Page;
			return true;
		}
	}
	// The G1000 MFD's flight plan keys.
	if (T.Panel == TEXT("MFD"))
	{
		if (N == TEXT("FPL")) { bG1000Fpl = !bG1000Fpl; FmsCursor = FMath::Max(0, ActiveWp); return true; }
		if (N == TEXT("CLR")) { bG1000Fpl = false; return true; }
		if (N == TEXT("FMS")) { FmsCursor = FMath::Clamp(FmsCursor + Steps, 0, FMath::Max(0, Route.Num() - 1)); bG1000Fpl = true; return true; }
		if ((N == TEXT("D->") || N == TEXT("ENT")) && Route.IsValidIndex(FmsCursor))
		{
			DirectTo(Route[FmsCursor].Name);
			return true;
		}
		return N == TEXT("D->") || N == TEXT("ENT");
	}
	if (N == TEXT("CANC")) { bCautionsCancelled = true; return true; }
	if (N == TEXT("RCL")) { bCautionsCancelled = false; return true; }
	if (N == TEXT("MASTER WARNING") || N == TEXT("MASTER CAUTION")) { ++MasterResets; return true; }
	if (N == TEXT("FIRE TEST")) { FireTestUntil = GetWorld()->GetRealTimeSeconds() + 3.0; return true; }
	// EFIS.
	if (N == TEXT("RANGE")) { MapRange = (MapRange + Steps + 5) % 5; return true; }
	if (N == TEXT("BARO"))
	{
		if (Steps < 0 && bBaroStd)
		{
			bBaroStd = false;
		}
		else if (Steps < 0)
		{
			bBaroStd = true;
		}
		else
		{
			BaroInHg = FMath::Clamp(BaroInHg + 0.01, 28.0, 31.5);
			bBaroStd = false;
		}
		return true;
	}
	if (N == TEXT("ISFD BARO")) { BaroInHg = FMath::Clamp(BaroInHg + 0.01 * Steps, 28.0, 31.5); return true; }
	if (N == TEXT("MINS")) { MinsFt = FMath::Clamp(MinsFt + 10.0 * Steps, 0.0, 2500.0); return true; }
	// The radios: VHF L, C, R or HF picks which one TUNE sets and TRANSFER swaps.
	for (int32 R = 0; R < 4; ++R)
	{
		if (N == RadioNames[R] && T.Panel.Contains(TEXT("RADIO")))
		{
			TunedRadio = R;
			return true;
		}
	}
	if (N == TEXT("TUNE"))
	{
		double& F = VhfStandby[TunedRadio];
		F = TunedRadio == 3 ? FMath::Clamp(F + 0.001 * Steps, 2.0, 29.999)
			: 118.0 + FMath::Fmod(FMath::RoundToDouble((F - 118.0) / 0.025) * 0.025 + 0.025 * Steps + 19.0, 19.0);
		return true;
	}
	if (N == TEXT("TRANSFER")) { Swap(VhfActive[TunedRadio], VhfStandby[TunedRadio]); return true; }
	if (N == TEXT("XPDR CODE"))
	{
		// The squawk's last digit first, carrying as an octal counter does.
		int32 Oct = (XpdrCode / 1000) * 512 + (XpdrCode / 100 % 10) * 64 + (XpdrCode / 10 % 10) * 8 + XpdrCode % 10;
		Oct = (Oct + Steps + 4096) % 4096;
		XpdrCode = (Oct / 512) * 1000 + (Oct / 64 % 8) * 100 + (Oct / 8 % 8) * 10 + Oct % 8;
		return true;
	}
	if (N == TEXT("FUEL TO REMAIN"))
	{
		FuelToRemainKg = FMath::Clamp((FuelToRemainKg < 0 ? GetFuelKg() : FuelToRemainKg) + 1000.0 * Steps, 0.0, GetFuelCapacityKg());
		return true;
	}
	if (N == TEXT("CLOCK CHR"))
	{
		// Start, stop, reset.
		ChronoState = (ChronoState + 1) % 3;
		if (ChronoState == 1)
		{
			ChronoStart = Now;
		}
		else if (ChronoState == 2)
		{
			ChronoHeld = Now - ChronoStart;
		}
		return true;
	}
	if (N.StartsWith(TEXT("CDU")) || N.StartsWith(TEXT("CURSOR CONTROL")))
	{
		// The FMC keyboard: the Nav panel is the game's route and performance page.
		if (const AFlightSimGameMode* M = GetWorld()->GetAuthGameMode<AFlightSimGameMode>(); M && M->GetPanels())
		{
			M->GetPanels()->Toggle(N.StartsWith(TEXT("CDU")) ? SFlightPanels::EPanel::Nav : SFlightPanels::EPanel::Map);
		}
		return true;
	}
	if (N == TEXT("MAP LIGHT") && Cockpit)
	{
		Cockpit->SetLightLevel(ECockpitLight::Map, Cockpit->GetLightLevel(ECockpitLight::Map) + 0.2f * Steps);
		return true;
	}
	// The tiller: 10 degrees of nosewheel a click, back to the middle from either side through zero.
	if (N == TEXT("TILLER")) { TillerDeg = FMath::Clamp(TillerDeg + 10.0 * Steps, -70.0, 70.0); return true; }
	// The yoke's push to talk is the radio call key.
	if (N == TEXT("MIC") && !T.Panel.Contains(TEXT("AUDIO"))) { CallRadio(); return true; }
	// An audio panel transmits on one radio at a time: a MIC button picks it.
	if (Cockpit && T.Panel.Contains(TEXT("AUDIO CONTROL")) && N.StartsWith(TEXT("MIC ")))
	{
		const bool bWasOn = Cockpit->GetPositionOn(T.Panel, N) == 1;
		for (const TCHAR* Mic : { TEXT("MIC VHF L"), TEXT("MIC VHF C"), TEXT("MIC VHF R"), TEXT("MIC INT") })
		{
			Cockpit->SetPositionOn(T.Panel, Mic, 0);
		}
		Cockpit->SetPositionOn(T.Panel, N, bWasOn ? 0 : 1);
		return true;
	}
	if (N == TEXT("PA") && T.Panel.Contains(TEXT("AUDIO")))
	{
		// The announcement the moment calls for.
		const FAircraftState& St = FDM->AircraftState;
		const bool bGround = St.AltitudeAGLFt < 50.0;
		CabinSpeech.Add(bGround && St.GroundSpeedKts < 3.0 && !IsLinedUpForFlight() ? TEXT("Cabin crew, arm the doors and cross check.")
			: bGround ? TEXT("Cabin crew, please be seated for take-off.")
			: St.AltitudeRateFtps * 60.0 < -500.0 ? TEXT("Cabin crew, prepare the cabin for landing.")
			: TEXT("Ladies and gentlemen, this is the flight deck. We are cruising smoothly, so sit back and enjoy the flight."));
		return true;
	}
	if (N == TEXT("CAB") && T.Panel.Contains(TEXT("AUDIO"))) { CabinSpeech.Add(TEXT("Cabin here, go ahead.")); return true; }
	if (N == TEXT("EVAC HORN")) { bEvacSilenced = true; return true; }
	if (N == TEXT("EVAC COMMAND") && Cockpit)
	{
		bEvacSilenced = false;
		NextEvacHorn = 0;
		return false;   // the switch itself steps as usual
	}
	if (N == TEXT("PRINTER")) { ++Printed; return true; }
	return false;
}

FString AAircraftPawn::DescribeCockpitControl(const FCockpitControlTag& T) const
{
	const FString& N = T.Name;
	auto OnOff = [](bool b) { return FString(b ? TEXT("ON") : TEXT("off")); };
	if (N == TEXT("A/P")) return OnOff(AP.bOn);
	if (N == TEXT("A/T")) return OnOff(AP.bAutoThrottle);
	if (N == TEXT("LNAV")) return OnOff(AP.bLnav);
	if (N == TEXT("VNAV")) return OnOff(AP.bVnav);
	if (N == TEXT("APP") || N == TEXT("LOC")) return OnOff(AP.bApproach);
	if (N == TEXT("FLCH")) return OnOff(AP.bOn && !AP.bVnav && AP.bAutoThrottle);
	if (N == TEXT("HDG/TRK") || N == TEXT("HOLD")) return FString::Printf(TEXT("%03.0f%s"), ToRef(AP.HeadingDeg), AP.bLnav ? TEXT(" (LNAV)") : TEXT(""));
	if (N == TEXT("IAS/MACH")) return FString::Printf(TEXT("%.0f KT"), AP.SpeedKts);
	if (N == TEXT("ALTITUDE")) return FString::Printf(TEXT("%.0f FT"), AP.AltitudeFt);
	if (N == TEXT("V/S WHEEL")) return FString::Printf(TEXT("%+.0f FPM"), VsSelFpm);
	if (N.StartsWith(TEXT("THRUST LEVER"))) return FString::Printf(TEXT("%.0f%%%s"), Throttle * 100.0, AP.bAutoThrottle ? TEXT(" (A/T)") : TEXT(""));
	if (N.StartsWith(TEXT("REVERSE LEVER"))) return bReverse ? TEXT("DEPLOYED") : TEXT("stowed");
	if (N == TEXT("FLAP LEVER")) return FlapDetent == 0 ? FString(TEXT("UP")) : FString::Printf(TEXT("%.0f"), GetFlapLeverDeg());
	if (N == TEXT("SPEED BRAKE")) return FDM->Commands.SpeedBrake > 0.5 ? TEXT("UP") : bSpeedbrakeArmed ? TEXT("ARMED") : TEXT("DOWN");
	if (N == TEXT("PARKING BRAKE")) return FDM->Commands.ParkingBrake > 0.5 ? TEXT("SET") : TEXT("off");
	if (N == TEXT("LANDING GEAR") || N == TEXT("ALTN GEAR")) return FDM->Commands.GearDown > 0.5 ? TEXT("DN") : TEXT("UP");
	if (N == TEXT("AUTOBRAKE")) return AutobrakeName(Autobrake);
	if (N == TEXT("STAB TRIM") || N == TEXT("ALTN PITCH TRIM")) return FString::Printf(TEXT("%.0f%% %s"), FMath::Abs(FDM->Commands.PitchTrim) * 100.0, FDM->Commands.PitchTrim <= 0 ? TEXT("nose up") : TEXT("nose down"));
	if (N == TEXT("AILERON TRIM")) return FString::Printf(TEXT("%+.0f%%"), FDM->Commands.RollTrim * 100.0);
	if (N == TEXT("RUDDER TRIM")) return FString::Printf(TEXT("%+.0f%%"), FDM->Commands.YawTrim * 100.0);
	if (T.Panel.Contains(TEXT("DISPLAY SELECT")))
	{
		return N == TEXT("CANC") || N == TEXT("RCL") ? FString(bCautionsCancelled ? TEXT("cautions hidden") : TEXT("cautions shown")) : OnOff(LowerPage == N);
	}
	if (N == TEXT("RANGE"))
	{
		static const TCHAR* const R[] = { TEXT("AUTO"), TEXT("1 KM"), TEXT("3 KM"), TEXT("15 NM"), TEXT("40 NM") };
		return R[FMath::Clamp(MapRange, 0, 4)];
	}
	if (N == TEXT("BARO")) return bBaroStd ? FString(TEXT("STD")) : FString::Printf(TEXT("%.2f IN"), BaroInHg);
	if (N == TEXT("ISFD BARO")) return FString::Printf(TEXT("%.2f IN"), BaroInHg);
	if (N == TEXT("MINS")) return FString::Printf(TEXT("%.0f FT"), MinsFt);
	for (int32 R = 0; R < 4; ++R)
	{
		if (N == RadioNames[R] && T.Panel.Contains(TEXT("RADIO")))
		{
			return FString::Printf(TEXT("%s%.3f / %.3f"), TunedRadio == R ? TEXT("tuning, ") : TEXT(""), VhfActive[R], VhfStandby[R]);
		}
	}
	if (N == TEXT("TUNE") || N == TEXT("TRANSFER")) return FString::Printf(TEXT("%s %.3f, standby %.3f"), RadioNames[TunedRadio], VhfActive[TunedRadio], VhfStandby[TunedRadio]);
	if (N == TEXT("XPDR CODE")) return FString::Printf(TEXT("%04d"), XpdrCode);
	if (N == TEXT("FUEL TO REMAIN")) return FString::Printf(TEXT("%.1f T"), (FuelToRemainKg < 0 ? GetFuelKg() : FuelToRemainKg) / 1000.0);
	if (N == TEXT("CLOCK CHR"))
	{
		const double Secs = ChronoState == 1 ? GetWorld()->GetTimeSeconds() - ChronoStart : ChronoState == 2 ? ChronoHeld : 0.0;
		return FString::Printf(TEXT("%02d:%02d %s"), int32(Secs) / 60, int32(Secs) % 60, ChronoState == 1 ? TEXT("running") : ChronoState == 2 ? TEXT("stopped") : TEXT("reset"));
	}
	if (N == TEXT("FIRE TEST")) return IsFireTest() ? TEXT("TESTING") : TEXT("push to test");
	if (N == TEXT("MASTER WARNING") || N == TEXT("MASTER CAUTION") || N == TEXT("A/P DISENGAGE") || N == TEXT("A/P DISCONNECT")) return TEXT("push");
	if (N.StartsWith(TEXT("CDU"))) return TEXT("opens the route page");
	if (N.StartsWith(TEXT("CURSOR CONTROL"))) return TEXT("opens the map");
	if (N == TEXT("MAP LIGHT") && Cockpit) return FString::Printf(TEXT("%.0f%%"), Cockpit->GetLightLevel(ECockpitLight::Map) * 100.0);
	if (N == TEXT("TILLER")) return FMath::Abs(TillerDeg) < 0.5 ? FString(TEXT("centred")) : FString::Printf(TEXT("%.0f %s"), FMath::Abs(TillerDeg), TillerDeg < 0 ? TEXT("left") : TEXT("right"));
	if (N == TEXT("MIC") && !T.Panel.Contains(TEXT("AUDIO"))) return CanTransmitVhfL() ? TEXT("push to call on VHF L") : TEXT("no MIC selected on VHF L");
	if ((N == TEXT("PA") || N == TEXT("CAB")) && T.Panel.Contains(TEXT("AUDIO"))) return TEXT("push");
	if (N == TEXT("EVAC HORN")) return bEvacSilenced ? TEXT("silenced") : TEXT("push to silence");
	if (N == TEXT("PRINTER")) return Printed ? FString::Printf(TEXT("printed %d"), Printed) : FString(TEXT("push to print"));
	return FString();
}

void AAircraftPawn::UpdateCockpitEffects(float DeltaSeconds)
{
	if (!Cockpit || !Cockpit->IsBuilt())
	{
		return;
	}
	if (!bDumpedControls)
	{
		bDumpedControls = true;
		DumpCockpitWiring();
		// -CockpitSet=PANEL:NAME=POSITION,... (tests): sets generic controls, with _ for spaces in
		// the names; -CockpitWork=NAME*CLICKS,... clicks controls as the mouse would.
		FString Set, Work;
		FParse::Value(FCommandLine::Get(), TEXT("CockpitSet="), Set, false);
		FParse::Value(FCommandLine::Get(), TEXT("CockpitWork="), Work, false);
		TArray<FString> Items;
		Set.Replace(TEXT("_"), TEXT(" ")).ParseIntoArray(Items, TEXT(","));
		for (const FString& It : Items)
		{
			FString Where, Pos, Panel, Name;
			if (It.Split(TEXT("="), &Where, &Pos) && (Where.Split(TEXT(":"), &Panel, &Name) || (Name = Where, true)))
			{
				UE_LOG(LogTemp, Log, TEXT("CockpitSet %s / %s = %s: %s"), *Panel, *Name, *Pos, Cockpit->SetPositionNamedOn(Panel, Name, Pos) ? TEXT("set") : TEXT("NOT FOUND"));
			}
		}
		Work.Replace(TEXT("_"), TEXT(" ")).ParseIntoArray(Items, TEXT(","));
		for (const FString& It : Items)
		{
			FString Name = It, Count = TEXT("1");
			It.Split(TEXT("*"), &Name, &Count);
			const int32 K = Cockpit->GetControls().IndexOfByPredicate([&](const FCockpitControlTag& T) { return T.Name == Name; });
			for (int32 C = 0; K != INDEX_NONE && C < FCString::Atoi(*Count); ++C)
			{
				Cockpit->WorkControl(K, 1);
			}
			UE_LOG(LogTemp, Log, TEXT("CockpitWork %s: %s"), *Name, K == INDEX_NONE ? TEXT("NOT FOUND") : *Cockpit->DescribeControl(K).Replace(TEXT("\n"), TEXT(" | ")));
		}
	}
	auto Pos = [this](const TCHAR* Name) { return Cockpit->GetPosition(Name); };
	auto Is = [this](const TCHAR* Name, const TCHAR* Want) { return Cockpit->GetPositionName(Name) == Want; };
	// Fire handles: pulled, the engine's fuel is shut off (and the APU stopped); turned, a bottle goes.
	if (bSystems)
	{
		const int32 Cut[] = { FAircraftSystems::FuelCtlL, FAircraftSystems::FuelCtlR };
		const TCHAR* Handle[] = { TEXT("FIRE L"), TEXT("FIRE R") };
		for (int32 E = 0; E < 2; ++E)
		{
			if (Pos(Handle[E]) >= 1 && Systems.On(Cut[E]))
			{
				Systems.Step(Cut[E], -10);
			}
		}
		if (Pos(TEXT("FIRE APU")) >= 1 && Systems.Get(FAircraftSystems::Apu) != 0)
		{
			Systems.Step(FAircraftSystems::Apu, -10);
		}
		// An IDG disconnected stays off: its generator can't come back on line.
		const int32 Gen[] = { FAircraftSystems::GenL, FAircraftSystems::GenR };
		const TCHAR* Disc[] = { TEXT("DRIVE DISC L"), TEXT("DRIVE DISC R") };
		for (int32 E = 0; E < 2; ++E)
		{
			if (Pos(Disc[E]) == 1 && Systems.On(Gen[E]))
			{
				Systems.Step(Gen[E], -10);
			}
		}
	}
	// Fuel jettison: armed with a nozzle open, about 2.4 t a minute through both, down to FUEL TO
	// REMAIN (the planned landing weight's fuel until it is set by hand).
	const int32 Nozzles = (Pos(TEXT("NOZZLE L")) == 1 ? 1 : 0) + (Pos(TEXT("NOZZLE R")) == 1 ? 1 : 0);
	const double Remain = FuelToRemainKg >= 0 ? FuelToRemainKg : FMath::Max(0.0, GetType().MlwKg - GetZeroFuelWeightKg());
	bJettisoning = Pos(TEXT("JETTISON ARM")) == 1 && Nozzles > 0 && GetFuelKg() > Remain + 1.0;
	if (bJettisoning)
	{
		SetFuelKg(FMath::Max(Remain, GetFuelKg() - Nozzles * 20.0 * DeltaSeconds));
		FlowFuelKg = -1;   // not burn
	}
	if (!bSystems)
	{
		return;
	}
	// EICAS: the switches' cautions (amber) and memos (white), after the systems' own.
	// Nothing shows without DC: the alert list's screen is dark.
	auto Caution = [this](const TCHAR* S) { if (Systems.bDc) { Systems.Messages.Add({ S, true }); } };
	auto Memo = [this](const TCHAR* S) { if (Systems.bDc) { Systems.Messages.Add({ S, false }); } };
	if (IsFireTest())
	{
		Caution(TEXT("FIRE ENG L"));
		Caution(TEXT("FIRE ENG R"));
		Caution(TEXT("FIRE APU"));
	}
	if (Pos(TEXT("FIRE L")) == 2) Memo(TEXT("BOTTLE 1 DISCH L"));
	if (Pos(TEXT("FIRE R")) == 2) Memo(TEXT("BOTTLE 1 DISCH R"));
	if (Pos(TEXT("FIRE APU")) == 2) Memo(TEXT("APU BOTTLE DISCH"));
	// The cargo bottles only go to a compartment whose ARM switch is on.
	const bool bCargoArmed = Pos(TEXT("CARGO FIRE FWD")) == 1 || Pos(TEXT("CARGO FIRE AFT")) == 1;
	if (bCargoArmed) Memo(TEXT("CARGO FIRE ARMED"));
	if (Pos(TEXT("CARGO DISCH")) == 1) bCargoArmed ? Memo(TEXT("CARGO FIRE DISCH")) : Caution(TEXT("CARGO DISCH NOT ARMED"));
	if (Pos(TEXT("IFE PASS SEATS")) == 0) Memo(TEXT("IFE/PASS SEATS OFF"));
	if (Pos(TEXT("CABIN UTILITY")) == 0) Memo(TEXT("CABIN/UTILITY OFF"));
	if (Is(TEXT("FLIGHT DECK DOOR"), TEXT("UNLOCKED"))) Caution(TEXT("FLT DECK DOOR UNLOCKED"));
	if (Is(TEXT("OXYGEN MASK"), TEXT("ON"))) Memo(TEXT("CREW OXYGEN ON"));
	if (Is(TEXT("OXYGEN MASK"), TEXT("TEST"))) Memo(TEXT("CREW OXYGEN TEST"));
	if (Is(TEXT("HDG REF"), TEXT("TRUE"))) Memo(TEXT("HDG REF TRUE"));
	const FString Xpdr = Cockpit->GetPositionName(TEXT("XPDR MODE"));
	if (!Xpdr.IsEmpty() && Xpdr != TEXT("TA/RA")) Memo(Xpdr == TEXT("TA ONLY") ? TEXT("TCAS TA ONLY") : TEXT("TCAS OFF"));
	if (Xpdr == TEXT("STBY") && FDM->AircraftState.AltitudeAGLFt > 100.0) Caution(TEXT("TRANSPONDER STBY"));
	if (Pos(TEXT("AIR DATA ATT")) == 1) Memo(TEXT("AIR DATA/ATT ALTN"));
	if (Pos(TEXT("FMC SEL")) == 1) Memo(TEXT("FMC R"));
	// EVAC COMMAND sounds the horn in the cabin (and here) every few seconds until EVAC HORN silences it.
	if (Pos(TEXT("EVAC COMMAND")) == 1)
	{
		Caution(TEXT("EVAC COMMAND"));
		const double Now = GetWorld()->GetRealTimeSeconds();
		if (!bEvacSilenced && Now >= NextEvacHorn)
		{
			CabinSpeech.Add(TEXT("Evacuate, evacuate."));
			NextEvacHorn = Now + 4.0;
		}
	}
	if (Is(TEXT("ENG ANTI-ICE L"), TEXT("ON")) || Is(TEXT("ENG ANTI-ICE R"), TEXT("ON"))) Memo(TEXT("ENG ANTI-ICE"));
	if (Is(TEXT("WING ANTI-ICE"), TEXT("ON"))) Memo(TEXT("WING ANTI-ICE"));
	for (const TCHAR* W : { TEXT("WDO HEAT L FWD"), TEXT("WDO HEAT L SIDE"), TEXT("WDO HEAT R FWD"), TEXT("WDO HEAT R SIDE") })
	{
		if (Pos(W) == 0)
		{
			Caution(TEXT("WINDOW HEAT"));
			break;
		}
	}
	if (bGearDisagree) Caution(TEXT("GEAR DISAGREE"));
	if (BrakeC[0] > 300.0 || BrakeC[1] > 300.0) Caution(TEXT("BRAKE TEMP"));
	if (bFusePlug[0] || bFusePlug[1]) Caution(TEXT("TIRE PRESS"));
	if (Systems.bAc && !Systems.bAcBus[0]) Caution(TEXT("ELEC AC BUS L"));
	if (Systems.bAc && !Systems.bAcBus[1]) Caution(TEXT("ELEC AC BUS R"));
	if (!Is(TEXT("EMER LIGHTS"), TEXT("ARMED"))) Caution(TEXT("EMER LIGHTS"));
	if (Pos(TEXT("PASS OXYGEN")) == 1) Memo(TEXT("PASS OXYGEN ON"));
	if (Pos(TEXT("PRIMARY FLT COMPUTERS")) == 1) Caution(TEXT("PRI FLIGHT COMPUTERS"));
	if (Pos(TEXT("THRUST ASYM COMP")) == 0) Caution(TEXT("THRUST ASYM COMP"));
	if (Is(TEXT("EEC MODE L"), TEXT("ALTN")) || Is(TEXT("EEC MODE R"), TEXT("ALTN"))) Caution(TEXT("EEC MODE"));
	if (Is(TEXT("STAB CUTOUT L"), TEXT("CUTOUT")) || Is(TEXT("STAB CUTOUT R"), TEXT("CUTOUT"))) Caution(TEXT("STABILIZER"));
	if (Pos(TEXT("DRIVE DISC L")) == 1) Caution(TEXT("DRIVE DISC L"));
	if (Pos(TEXT("DRIVE DISC R")) == 1) Caution(TEXT("DRIVE DISC R"));
	if (Pos(TEXT("RECIRC UPPER")) == 0 || Pos(TEXT("RECIRC LOWER")) == 0) Memo(TEXT("RECIRC FAN"));
	if (Is(TEXT("OUTFLOW FWD"), TEXT("MAN")) || Is(TEXT("OUTFLOW AFT"), TEXT("MAN"))) Caution(TEXT("OUTFLOW VALVE"));
	if (Pos(TEXT("GEAR OVRD")) == 1 || Pos(TEXT("FLAP OVRD")) == 1) Memo(TEXT("GND PROX OVRD"));
	if (Pos(TEXT("TERR OVRD")) == 1) Memo(TEXT("TERR OVRD"));
	if (Is(TEXT("SEATBELTS"), TEXT("ON"))) Memo(TEXT("SEATBELTS ON"));
	if (Is(TEXT("NO SMOKING"), TEXT("ON"))) Memo(TEXT("NO SMOKING ON"));
	if (Pos(TEXT("JETTISON ARM")) == 1) Memo(bJettisoning ? TEXT("FUEL JETTISON") : TEXT("JETTISON ARMED"));
	if (Autobrake > 0) Memo(TEXT("AUTOBRAKE"));
	if (FDM->Commands.ParkingBrake > 0.5) Memo(TEXT("PARKING BRAKE SET"));
	if (bSpeedbrakeArmed) Memo(TEXT("SPEEDBRAKE ARMED"));
	// CANC hides the cautions until RCL, or until a new one comes up.
	int32 Cautions = 0;
	for (const TPair<FString, bool>& M : Systems.Messages)
	{
		Cautions += M.Value ? 1 : 0;
	}
	if (Cautions > CautionsWas)
	{
		bCautionsCancelled = false;
	}
	CautionsWas = Cautions;
}
