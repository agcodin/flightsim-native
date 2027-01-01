#include "FlightSimHUD.h"
#include "Misc/ScopeExit.h"
#include "FlightWeather.h"
#include "Radio.h"
#include "Traffic.h"
#include "AirportActor.h"
#include "EngineUtils.h"

#include "FlightSimGameMode.h"
#include "GeoData.h"

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "JSBSimMovementComponent.h"

namespace
{
const FLinearColor White(0.95f, 0.95f, 0.95f);
const FLinearColor Green(0.2f, 0.95f, 0.35f);
const FLinearColor Amber(1.0f, 0.7f, 0.1f);
const FLinearColor Magenta(1.0f, 0.3f, 1.0f);
const FLinearColor Panel(0.015f, 0.022f, 0.035f, 0.62f);
const FLinearColor Sky(0.1f, 0.35f, 0.75f, 0.55f);
const FLinearColor Ground(0.45f, 0.28f, 0.1f, 0.55f);
}

void AFlightSimHUD::DrawHUD()
{
	Super::DrawHUD();
	const AAircraftPawn* Plane = Cast<AAircraftPawn>(GetOwningPawn());
	if (AAircraftPawn* Crew = Cast<AAircraftPawn>(GetOwningPawn()); Crew && Crew->FDM)
	{
		ServeCabinAndPrinter(Crew);   // with or without the HUD drawn
	}
	// -NoHud: nothing drawn, for screenshots of the world.
	static const bool bNoHud = FParse::Param(FCommandLine::Get(), TEXT("NoHud"));
	if (!Canvas || !Plane || !Plane->FDM || bNoHud)
	{
		return;
	}
	// Nothing over the start menu.
	if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>(); Mode && Mode->IsMenuShown())
	{
		return;
	}
	ON_SCOPE_EXIT { FlushDraws(); };
	S = Canvas->ClipY / 1080.0;
	const FAircraftState& St = Plane->FDM->AircraftState;

	// In the cockpit the instruments are on the cockpit's own screens; the warnings, radio and the
	// rest still show.
	const bool bFlat = !Plane->IsCockpitView();
	// The hover tag of the cockpit control under the cursor: its name, setting and what it does.
	if (!bFlat && Plane->GetHoveredControl() != INDEX_NONE && Plane->GetCockpit())
	{
		float Mx, My;
		if (const APlayerController* PC = GetOwningPlayerController(); PC && PC->GetMousePosition(Mx, My))
		{
			TArray<FString> Lines;
			Plane->GetCockpit()->DescribeControl(Plane->GetHoveredControl()).ParseIntoArrayLines(Lines);
			UFont* Font = GEngine->GetSmallFont();
			float W = 0, H = 0;
			for (const FString& L : Lines)
			{
				float Lw, Lh;
				Canvas->StrLen(Font, L, Lw, Lh);
				W = FMath::Max(W, Lw);
				H += Lh;
			}
			const float X = Mx + 18, Y = My + 18;
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.7f), X - 6, Y - 4, W + 12, H + 8);
			float Ty = Y;
			for (int32 K = 0; K < Lines.Num(); ++K)
			{
				float Lw, Lh;
				Canvas->StrLen(Font, Lines[K], Lw, Lh);
				DrawText(Lines[K], FLinearColor(K == 0 ? FColor(255, 200, 90) : FColor(230, 230, 230)), X, Ty, Font, 1.0f);
				Ty += Lh;
			}
		}
	}
	// Attitude window with the tapes either side and the heading tape below it.
	const FVector2D C(330.0 * S, Canvas->ClipY - 330.0 * S);
	const FBox2D Att(C - FVector2D(170, 150) * S, C + FVector2D(170, 150) * S);
	if (bFlat)
	{
		DrawPfd(Plane, Att);
		DrawEnginePanel(Plane, FVector2D(Canvas->ClipX - 330 * S, Canvas->ClipY - 370 * S));
		const FVector2D Fo(Canvas->ClipX - 330 * S, Canvas->ClipY - 466 * S);
		Frame(FBox2D(Fo, Fo + FVector2D(300, 88) * S), Panel);
		DrawFuelBlock(Plane, Fo + FVector2D(16, 8) * S, 268 * S);
	}
	double WindFrom, WindKts;
	Plane->GetWind(WindFrom, WindKts);
	if (bFlat && WindKts >= 0.5)
	{
		// The wind at the aircraft, below the speed tape: from (degrees true) and knots.
		Text(FString::Printf(TEXT("WIND %03.0f/%.0f"), Plane->ToRef(WindFrom), WindKts), White,
			Att.Min.X - 100 * S, Att.Max.Y + 50 * S, GEngine->GetSmallFont());
	}
	if (Plane->IsMapShown() && (bFlat || Plane->IsBigMap()))
	{
		DrawMap(Plane);
	}
	// The route's progress under the map: the next waypoint, the distance and time to it at the
	// present ground speed, and the distance left to the last waypoint.
	if (bFlat && Plane->GetRoute().IsValidIndex(Plane->GetActiveWaypoint()))
	{
		const TArray<FWaypoint>& Wps = Plane->GetRoute();
		const int32 Next = Plane->GetActiveWaypoint();
		const FAircraftState& Ac = Plane->FDM->AircraftState;
		double Brg;
		const double ToNext = AAircraftPawn::GreatCircle(Ac.Latitude, Ac.Longitude, Wps[Next].Lat, Wps[Next].Lon, Brg) / 1852.0;
		double Left = ToNext;
		for (int32 K = Next; K + 1 < Wps.Num(); ++K)
		{
			Left += AAircraftPawn::GreatCircle(Wps[K].Lat, Wps[K].Lon, Wps[K + 1].Lat, Wps[K + 1].Lon, Brg) / 1852.0;
		}
		auto Time = [&](double Nm)
		{
			if (Ac.GroundSpeedKts < 30.0)
			{
				return FString(TEXT("-- MIN"));
			}
			const int32 Minutes = FMath::Max(1, FMath::RoundToInt32(Nm / Ac.GroundSpeedKts * 60.0));
			return Minutes < 60 ? FString::Printf(TEXT("%d MIN"), Minutes) : FString::Printf(TEXT("%d:%02d"), Minutes / 60, Minutes % 60);
		};
		FString Line = FString::Printf(TEXT("%s%s  %.1f NM  %s     %s  %.1f NM  %s"),
			Plane->GetAutopilot().bLnav ? TEXT("LNAV ") : TEXT(""), *Wps[Next].Name, ToNext, *Time(ToNext),
			*Wps.Last().Name, Left, *Time(Left));
		if (Plane->GetAutopilot().bVnav && Plane->GetTopOfDescentM() > 0)
		{
			Line += FString::Printf(TEXT("     T/D %.0f NM"), Plane->GetTopOfDescentM() / 1852.0);
		}
		const double Y = Plane->IsMapShown() ? (24 + 440 + 6) * S : 24 * S;
		float W = 0, H = 0;
		GetTextSize(Line, W, H, GEngine->GetSmallFont(), float(S));
		Frame(FBox2D(FVector2D(Canvas->ClipX - 24 * S - W - 8 * S, Y - 3 * S), FVector2D(Canvas->ClipX - 24 * S + 4 * S, Y + H + 3 * S)),
			FLinearColor(0.02f, 0.03f, 0.05f, 0.75f));
		Text(Line, FLinearColor(1.0f, 0.4f, 1.0f), Canvas->ClipX - 24 * S, Y, GEngine->GetSmallFont(), false, true);
	}
	DrawWarnings(Plane);
	DrawAtc(Plane);
	const bool bChecklist = DrawStartChecklist(Plane);
	DrawPhaseChecklist(Plane, bChecklist, bFlat && Plane->IsMapShown() && !Plane->IsBigMap());
	// The keys, on H, and as a hint for the first 12 s.
	const double Since = GetWorld()->GetTimeSeconds();
	if (Plane->IsHelpShown())
	{
		static const TCHAR* Keys[][2] = {
			{ TEXT("W S / A D"), TEXT("pitch / roll") }, { TEXT("Q E"), TEXT("rudder and nosewheel") }, { TEXT("R F"), TEXT("throttle") },
			{ TEXT("T"), TEXT("thrust reversers") }, { TEXT("[ ]"), TEXT("flaps") }, { TEXT("G"), TEXT("gear") }, { TEXT("/"), TEXT("speedbrake") },
			{ TEXT("B / P"), TEXT("brakes / parking brake") }, { TEXT("U"), TEXT("pushback tug") }, { TEXT("L"), TEXT("landing lights") },
			{ TEXT("V"), TEXT("chase / nose camera") }, { TEXT("Z"), TEXT("autopilot") }, { TEXT("X"), TEXT("ILS approach and autoland") },
			{ TEXT("N / J"), TEXT("LNAV / VNAV (fly the -Route=)") }, { TEXT("C"), TEXT("call ATC with the next request") }, { TEXT(", .  - =  ; '"), TEXT("autopilot heading, altitude, speed") },
			{ TEXT("M / O"), TEXT("map on / map range") }, { TEXT("K"), TEXT("taxi route to the runway") }, { TEXT("I"), TEXT("ATIS") },
			{ TEXT("Space / Tab"), TEXT("pause / sim rate") }, { TEXT("5"), TEXT("centre the controls") }, { TEXT("Y"), TEXT("autobrake setting") }, { TEXT("F10"), TEXT("start menu") }, { TEXT("H"), TEXT("this list") } };
		const double LineH = 19 * S;
		const FBox2D Box(FVector2D(96 * S, 24 * S), FVector2D(452 * S, 24 * S + LineH * (UE_ARRAY_COUNT(Keys) + 1) + 8 * S));
		Frame(Box, FLinearColor(0.02f, 0.03f, 0.05f, 0.85f));
		double Y = Box.Min.Y + 6 * S;
		Text(TEXT("KEYS"), Amber, Box.Min.X + 10 * S, Y, GEngine->GetSmallFont());
		Y += LineH;
		for (const auto& K : Keys)
		{
			Text(K[0], White, Box.Min.X + 10 * S, Y, GEngine->GetSmallFont());
			Text(K[1], FLinearColor(0.75f, 0.85f, 0.95f), Box.Min.X + 130 * S, Y, GEngine->GetSmallFont());
			Y += LineH;
		}
	}
	else if (Since < 12.0 && !bChecklist)
	{
		Text(TEXT("H shows the keys, and the buttons on the left open the panels"), FLinearColor(1, 1, 1, 0.8f), 96 * S, 24 * S, GEngine->GetSmallFont());
	}
	// A note while the nearest airport's map data has failed to load and is waiting for a retry.
	{
		const FAircraftState& Ac = Plane->FDM->AircraftState;
		for (const FAirport* A : FAirportDatabase::Get().Near(Ac.Latitude, Ac.Longitude, 8000.0))
		{
			if (A->bOsmFailed && A->Osm != FAirport::EOsm::Loaded)
			{
				Text(A->bVectorPavements
					? FString::Printf(TEXT("The map servers didn't answer for %s, so its taxiways, buildings and stands come from simpler map tiles for now. Trying again in the background."), *A->Icao)
					: FString::Printf(TEXT("The map servers didn't answer for %s, so its taxiways and buildings are missing. Trying again in the background."), *A->Icao),
					FLinearColor(1.0f, 0.75f, 0.2f), Canvas->ClipX / 2, Canvas->ClipY - 66 * S, GEngine->GetSmallFont(), true);
				break;
			}
		}
	}
	// The landing rate for 15 s after each touchdown, green when gentle, amber when firm, red when hard.
	const AAircraftPawn::FLanding& Landing = Plane->GetLastLanding();
	if (Landing.Time >= 0 && GetWorld()->GetTimeSeconds() - Landing.Time < 15.0)
	{
		const FVector2D At(Canvas->ClipX / 2, 150 * S);
		const FLinearColor Col = Landing.Fpm < 360.0 ? Green : Landing.Fpm < 600.0 ? Amber : FLinearColor(1.0f, 0.25f, 0.2f);
		FString Line = FString::Printf(TEXT("%s %.0f FPM  %.0f KT"), Landing.Fpm >= 600.0 ? TEXT("HARD LANDING") : TEXT("TOUCHDOWN"), Landing.Fpm, Landing.Kts);
		if (Landing.bOnRunway)
		{
			Line += FString::Printf(TEXT("  %.0f M PAST THRESHOLD  %.1f M %s"), Landing.Along, FMath::Abs(Landing.Cross), Landing.Cross >= 0 ? TEXT("RIGHT") : TEXT("LEFT"));
		}
		Frame(FBox2D(At - FVector2D(300, 6) * S, At + FVector2D(300, 26) * S), Panel);
		Text(Line, Col, At.X, At.Y, GEngine->GetMediumFont(), true);
	}
	if (Plane->GetTailStrikeTime() >= 0 && GetWorld()->GetTimeSeconds() - Plane->GetTailStrikeTime() < 10.0)
	{
		const FVector2D At(Canvas->ClipX / 2, 190 * S);
		Frame(FBox2D(At - FVector2D(110, 6) * S, At + FVector2D(110, 26) * S), Panel);
		Text(TEXT("TAIL STRIKE"), FLinearColor(1.0f, 0.25f, 0.2f), At.X, At.Y, GEngine->GetMediumFont(), true);
	}
	if (!Plane->GetRealTimeReason().IsEmpty() && GetWorld()->GetRealTimeSeconds() - Plane->GetRealTimeDropTime() < 12.0)
	{
		// Fast time stopped by itself: say why, under the rate box.
		const FVector2D At(Canvas->ClipX / 2, 80 * S);
		const FString Why = FString::Printf(TEXT("BACK TO 1X: %s"), *Plane->GetRealTimeReason());
		float Tw = 0, Th = 0;
		Canvas->StrLen(GEngine->GetMediumFont(), Why, Tw, Th);
		Frame(FBox2D(At - FVector2D(Tw / 2 + 14 * S, 6 * S), At + FVector2D(Tw / 2 + 14 * S, 26 * S)), Panel);
		Text(Why, FLinearColor(1.0f, 0.75f, 0.2f), At.X, At.Y, GEngine->GetMediumFont(), true);
	}
	if (Plane->IsPaused() || Plane->GetSimRate() != 1.0)
	{
		// With the local solar time where the aircraft is, which runs with the sim rate.
		FString State = Plane->IsPaused() ? TEXT("PAUSED") : FString::Printf(TEXT("SIM RATE %gX"), Plane->GetSimRate());
		const AFlightSimGameMode* TimeMode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
		const double Hours = TimeMode ? TimeMode->LocalSolarHours(Plane->FDM->AircraftState.Longitude) : -1.0;
		if (Hours >= 0)
		{
			State += FString::Printf(TEXT("  %02d:%02d LT"), int32(Hours), int32(FMath::Fmod(Hours, 1.0) * 60.0));
		}
		const FVector2D At(Canvas->ClipX / 2, 40 * S);
		Frame(FBox2D(At - FVector2D(130, 6) * S, At + FVector2D(130, 26) * S), Panel);
		Text(State, Plane->IsPaused() ? FLinearColor(1.0f, 0.75f, 0.2f) : White, At.X, At.Y, GEngine->GetMediumFont(), true);
	}

	if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		const FString Credits = Mode->Attribution();
		if (!Credits.IsEmpty())
		{
			Text(Credits, FLinearColor(1, 1, 1, 0.7f), Canvas->ClipX / 2, Canvas->ClipY - 22 * S, GEngine->GetSmallFont(), true);
		}
	}
}

void AFlightSimHUD::DrawPfd(const AAircraftPawn* Plane, const FBox2D& Att)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	DrawAttitude(Plane, Att);
	DrawSpeedTape(St.CalibratedAirSpeedKts, FBox2D(FVector2D(Att.Min.X - 100 * S, Att.Min.Y), FVector2D(Att.Min.X - 12 * S, Att.Max.Y)));
	// JSBSim's altitude is above the WGS84 ellipsoid; the geoid turns it into height above sea level.
	DrawAltitudeTape(Plane->GetIndicatedAltFt(), St.AltitudeRateFtps * 60.0,
		FBox2D(FVector2D(Att.Max.X + 12 * S, Att.Min.Y), FVector2D(Att.Max.X + 112 * S, Att.Max.Y)));
	// A TCAS resolution advisory: the vertical speed to fly, in green, over the top of the attitude.
	if (Plane->GetTcasRa() != 0)
	{
		const FString Ra = Plane->GetTcasRa() > 0 ? TEXT("TCAS  CLIMB  +1500") : TEXT("TCAS  DESCEND  -1500");
		const FVector2D C(Att.GetCenter().X, Att.Min.Y + 14 * S);
		Frame(FBox2D(C - FVector2D(90, 2) * S, C + FVector2D(90, 22) * S), FLinearColor(0.0f, 0.25f, 0.05f, 0.9f));
		Text(Ra, FLinearColor(0.2f, 1.0f, 0.3f), C.X, C.Y + 2 * S, GEngine->GetSmallFont(), true);
	}
	// The baro setting under the tape, boxed in amber when it wants changing at the transition altitude.
	{
		const FString Baro = Plane->IsBaroStd() ? FString(TEXT("STD")) : FString::Printf(TEXT("%.2f IN"), Plane->GetBaroInHg());
		const double Bx = Att.Max.X + 62 * S, By = Att.Max.Y + 6 * S;
		const bool bWrong = Plane->IsBaroWrong();
		if (bWrong)
		{
			DrawLine(Bx - 34 * S, By - 2 * S, Bx + 34 * S, By - 2 * S, Amber, 1.5f);
			DrawLine(Bx - 34 * S, By + 18 * S, Bx + 34 * S, By + 18 * S, Amber, 1.5f);
			DrawLine(Bx - 34 * S, By - 2 * S, Bx - 34 * S, By + 18 * S, Amber, 1.5f);
			DrawLine(Bx + 34 * S, By - 2 * S, Bx + 34 * S, By + 18 * S, Amber, 1.5f);
		}
		Text(Baro, bWrong ? Amber : Green, Bx, By, GEngine->GetSmallFont(), true);
	}
	DrawHeadingTape(Plane->ToRef(St.LocalEulerAngles.Yaw),
		FBox2D(FVector2D(Att.Min.X, Att.Max.Y + 42 * S), FVector2D(Att.Max.X, Att.Max.Y + 88 * S)));
	DrawIls(Plane, Att);
	DrawAutopilot(Plane, Att);
	// With the ADIRU failed and AIR DATA ATT not at ALTN, the speed, altitude and attitude go blank
	// behind red flags, as a real PFD's do when it loses its source.
	if (Plane->IsAirDataLost())
	{
		const FLinearColor Red(1.0f, 0.15f, 0.1f);
		const FBox2D Spd(FVector2D(Att.Min.X - 100 * S, Att.Min.Y), FVector2D(Att.Min.X - 12 * S, Att.Max.Y));
		const FBox2D Alt(FVector2D(Att.Max.X + 12 * S, Att.Min.Y), FVector2D(Att.Max.X + 112 * S, Att.Max.Y));
		for (const TPair<FBox2D, const TCHAR*>& Flag : { TPair<FBox2D, const TCHAR*>(Spd, TEXT("SPD")), TPair<FBox2D, const TCHAR*>(Alt, TEXT("ALT")), TPair<FBox2D, const TCHAR*>(Att, TEXT("ATT")) })
		{
			DrawRect(FLinearColor::Black, Flag.Key.Min.X, Flag.Key.Min.Y, Flag.Key.GetSize().X, Flag.Key.GetSize().Y);
			const FVector2D C = Flag.Key.GetCenter();
			DrawRect(Red, C.X - 24 * S, C.Y - 12 * S, 48 * S, 24 * S);
			DrawRect(FLinearColor::Black, C.X - 22 * S, C.Y - 10 * S, 44 * S, 20 * S);
			Text(Flag.Value, Red, C.X, C.Y - 8 * S, GEngine->GetSmallFont(), true);
		}
	}
	if (bDrawingDisplay)
	{
		DrawFlightDirector(Plane, Att);
	}
}

void AFlightSimHUD::DrawDisplay(ECockpitDisplay Which, UCanvas* Target, const FVector2D& Size)
{
	const AAircraftPawn* Plane = Cast<AAircraftPawn>(GetOwningPawn());
	if (!Target || !Plane || !Plane->FDM)
	{
		return;
	}
	// Draw with the HUD's own instruments, on the screen's canvas instead of the viewport's.
	TGuardValue<TObjectPtr<UCanvas>> UseCanvas(Canvas, Target);
	TGuardValue<bool> OnDisplay(bDrawingDisplay, true);
	ON_SCOPE_EXIT { FlushDraws(); };   // before the HUD's own canvas comes back
	Target->SetClip(Size.X, Size.Y);
	DrawRect(FLinearColor::Black, 0, 0, Size.X, Size.Y);
	// With the 777's systems each screen needs power: a pilot's PFD and ND run off their own
	// side's AC bus, or the other side's with that pilot's DSPL CTRL at ALTN; the engine and lower
	// displays off either bus, and the standby display off the battery.
	if (const FAircraftSystems* Sys = Plane->GetSystems())
	{
		bool bPowered = Sys->bAc;
		if (Which == ECockpitDisplay::Pfd || Which == ECockpitDisplay::Nd || Which == ECockpitDisplay::NdR)
		{
			const int32 Side = Which == ECockpitDisplay::NdR ? 1 : 0;
			const bool bAltn = Plane->GetCockpitPositionOn(Side ? TEXT("FIRST OFFICER PANEL") : TEXT("CAPTAIN PANEL"), TEXT("DSPL CTRL")) == 1;
			bPowered = Sys->bAcBus[bAltn ? 1 - Side : Side];
		}
		else if (Which == ECockpitDisplay::Standby)
		{
			bPowered = Sys->bDc;
		}
		if (!bPowered)
		{
			return;
		}
	}
	const TGuardValue<double> UseScale(S, Size.Y / (Which == ECockpitDisplay::Mcp ? 100.0 : Which == ECockpitDisplay::Pfd ? 560.0 : 600.0));
	UFont* Small = GEngine->GetSmallFont();
	UFont* Medium = GEngine->GetMediumFont();
	// The G1000's screens are 4:3. The PFD and map keep their square drawing in the middle, under a
	// bar with the radios and over the softkey labels, and the MFD gets its engine strip on the left.
	const bool bWide = Size.X > Size.Y * 1.2;
	const double Bar = bWide ? Size.Y * 0.065 : 0.0;
	const FLinearColor Cyan(0.3f, 0.85f, 1.0f), Edge(0.35f, 0.35f, 0.4f);
	auto G1000Bars = [&](TArrayView<const TCHAR* const> Keys)
	{
		DrawRect(FLinearColor(0.015f, 0.015f, 0.02f), 0, 0, Size.X, Bar);
		DrawLine(0, Bar, Size.X, Bar, Edge, 1.0f);
		const double Ty = Bar * 0.3;
		Text(TEXT("NAV1"), White, 8 * S, Ty, Small);
		Text(TEXT("110.30"), Cyan, 60 * S, Ty, Small);
		Text(TEXT("108.00"), White, 120 * S, Ty, Small);
		Text(FString::Printf(TEXT("GS %3.0fKT"), Plane->FDM->AircraftState.GroundSpeedKts), Magenta, Size.X / 2, Ty, Small, true);
		Text(TEXT("118.300"), Green, Size.X - 140 * S, Ty, Small);
		Text(TEXT("121.800"), White, Size.X - 78 * S, Ty, Small);
		Text(TEXT("COM1"), White, Size.X - 8 * S, Ty, Small, false, true);
		DrawRect(FLinearColor(0.015f, 0.015f, 0.02f), 0, Size.Y - Bar, Size.X, Bar);
		DrawLine(0, Size.Y - Bar, Size.X, Size.Y - Bar, Edge, 1.0f);
		for (int32 K = 0; K < Keys.Num(); ++K)
		{
			const double X = Size.X * (K + 0.5) / Keys.Num();
			if (K > 0)
			{
				DrawLine(Size.X * K / Keys.Num(), Size.Y - Bar, Size.X * K / Keys.Num(), Size.Y, Edge, 1.0f);
			}
			Text(Keys[K], White, X, Size.Y - Bar * 0.7, Small, true);
		}
	};
	switch (Which)
	{
	case ECockpitDisplay::Pfd:
	{
		const double Dx = (Size.X - Size.Y) / 2;
		DrawPfd(Plane, FBox2D(FVector2D(107 * S + Dx, 118 * S), FVector2D(447 * S + Dx, 418 * S)));
		if (bWide)
		{
			static const TCHAR* const Keys[] = { TEXT(""), TEXT("INSET"), TEXT(""), TEXT("PFD"), TEXT("OBS"), TEXT("CDI"), TEXT("DME"), TEXT("XPDR"), TEXT("IDENT"), TEXT("TMR/REF"), TEXT("NRST"), TEXT("ALERTS") };
			G1000Bars(Keys);
		}
		break;
	}
	case ECockpitDisplay::Nd:
	case ECockpitDisplay::NdR:
	{
		if (!bWide)
		{
			// The INBOARD DSPL knob beside each pilot's screens: the ND, the PFD (NAV), the lower
			// display's page (MFD) or the engine display.
			const int32 Side = Which == ECockpitDisplay::NdR ? 1 : 0;
			const FString Inboard = Plane->GetCockpitPositionNameOn(Side ? TEXT("FIRST OFFICER PANEL") : TEXT("CAPTAIN PANEL"), TEXT("INBOARD DSPL"));
			if (Inboard == TEXT("MFD"))
			{
				DrawLowerPage(Plane, Size);
			}
			else if (Inboard == TEXT("EICAS"))
			{
				DrawEicasBody(Plane);
			}
			else if (Inboard == TEXT("NAV"))
			{
				const TGuardValue<double> PfdScale(S, Size.Y / 560.0);
				const double Dx = (Size.X - Size.Y) / 2;
				DrawPfd(Plane, FBox2D(FVector2D(107 * S + Dx, 118 * S), FVector2D(447 * S + Dx, 418 * S)));
			}
			else
			{
				const FBox2D Whole(FVector2D(0, 0), Size);
				DrawMap(Plane, &Whole, Side);
			}
			break;
		}
		const double Strip = Size.X * 0.2;
		const FBox2D MapBox(FVector2D(Strip, Bar), FVector2D(Size.X, Size.Y - Bar));
		if (Plane->IsG1000FplShown())
		{
			// The active flight plan: waypoint, desired track, leg distance and altitude, the
			// active leg in magenta and the FMS cursor boxed in cyan.
			DrawRect(FLinearColor(0.01f, 0.01f, 0.015f), MapBox.Min.X, MapBox.Min.Y, MapBox.GetSize().X, MapBox.GetSize().Y);
			const double L = MapBox.Min.X + 16 * S;
			const double Cols[] = { L, L + 150 * S, L + 240 * S, L + 340 * S };
			double Yr = MapBox.Min.Y + 12 * S;
			Text(TEXT("ACTIVE FLIGHT PLAN"), Cyan, MapBox.GetCenter().X, Yr, Small, true);
			Yr += 28 * S;
			const TCHAR* const Heads[] = { TEXT("WPT"), TEXT("DTK"), TEXT("DIS"), TEXT("ALT") };
			for (int32 Cx = 0; Cx < 4; ++Cx)
			{
				Text(Heads[Cx], White, Cols[Cx], Yr, Small);
			}
			Yr += 24 * S;
			const TArray<FWaypoint>& R = Plane->GetRoute();
			const FAircraftState& St = Plane->FDM->AircraftState;
			if (R.IsEmpty())
			{
				Text(TEXT("NO FLIGHT PLAN"), White, MapBox.GetCenter().X, Yr, Small, true);
			}
			const int32 First = FMath::Clamp(Plane->GetFmsCursor() - 6, 0, FMath::Max(0, R.Num() - 12));
			for (int32 K = First; K < R.Num() && K < First + 12; ++K)
			{
				double Dtk = 0, Dis = 0;
				const double FromLat = K == Plane->GetActiveWaypoint() ? St.Latitude : K > 0 ? R[K - 1].Lat : St.Latitude;
				const double FromLon = K == Plane->GetActiveWaypoint() ? St.Longitude : K > 0 ? R[K - 1].Lon : St.Longitude;
				Dis = AAircraftPawn::GreatCircle(FromLat, FromLon, R[K].Lat, R[K].Lon, Dtk) / 1852.0;
				const bool bActive = K == Plane->GetActiveWaypoint();
				const FLinearColor Col = K < Plane->GetActiveWaypoint() ? FLinearColor(1, 1, 1, 0.45f) : bActive ? Magenta : White;
				if (K == Plane->GetFmsCursor())
				{
					DrawRect(FLinearColor(0.3f, 0.85f, 1.0f, 0.25f), Cols[0] - 4 * S, Yr - 2 * S, 120 * S, 20 * S);
				}
				if (bActive)
				{
					Text(TEXT(">"), Magenta, Cols[0] - 14 * S, Yr, Small);
				}
				Text(R[K].Name, Col, Cols[0], Yr, Small);
				Text(FString::Printf(TEXT("%03.0f"), Plane->ToRef(Dtk)), Col, Cols[1], Yr, Small);
				Text(FString::Printf(TEXT("%.1f"), Dis), Col, Cols[2], Yr, Small);
				const FString Con = AAircraftPawn::ConstraintText(R[K]);
				Text(Con.IsEmpty() ? FString(TEXT("_____")) : Con, Col, Cols[3], Yr, Small);
				Yr += 22 * S;
			}
		}
		else
		{
			DrawMap(Plane, &MapBox);
		}
		DrawRect(FLinearColor(0.01f, 0.01f, 0.015f), 0, Bar, Strip, Size.Y - 2 * Bar);
		DrawLine(Strip, Bar, Strip, Size.Y - Bar, Edge, 1.0f);
		// The engine strip: rpm on a bar with its green arc and red line, then the values we have.
		double Y = Bar + 12 * S;
		Text(TEXT("ENGINE"), White, Strip / 2, Y, Small, true);
		Y += 30 * S;
		const UJSBSimMovementComponent* FDM = Plane->FDM;
		const double Rpm = FDM->EngineStates.Num() ? FDM->EngineStates[0].EngineRPM : 0.0;
		Text(TEXT("RPM"), White, Strip / 2, Y, Small, true);
		Y += 22 * S;
		const double Bx = 14 * S, Bw = Strip - 28 * S, Bh = 10 * S;
		DrawRect(FLinearColor(1, 1, 1, 0.12f), Bx, Y, Bw, Bh);
		DrawRect(Green * 0.6f, Bx + Bw * 2100.0 / 2800.0, Y + Bh, Bw * 600.0 / 2800.0, 3 * S);
		DrawRect(FLinearColor(0.9f, 0.1f, 0.1f), Bx + Bw * 2700.0 / 2800.0, Y - 2 * S, 2 * S, Bh + 4 * S);
		DrawRect(White, Bx + Bw * FMath::Clamp(Rpm / 2800.0, 0.0, 1.0) - S, Y - 3 * S, 3 * S, Bh + 6 * S);
		Y += Bh + 10 * S;
		Text(FString::Printf(TEXT("%.0f"), Rpm), White, Strip / 2, Y, Medium, true);
		Y += 40 * S;
		auto Row = [&](const TCHAR* Label, const FString& Value)
		{
			Text(Label, White, 10 * S, Y, Small);
			Text(Value, Green, Strip - 10 * S, Y, Small, false, true);
			Y += 24 * S;
		};
		double Fuel[2] = { 0, 0 };
		for (int32 T = 0; T < FMath::Min(2, FDM->Tanks.Num()); ++T)
		{
			Fuel[T] = FDM->Tanks[T].ContentGallons;
		}
		Row(TEXT("FUEL L GAL"), FString::Printf(TEXT("%.0f"), Fuel[0]));
		Row(TEXT("FUEL R GAL"), FString::Printf(TEXT("%.0f"), Fuel[1]));
		Row(TEXT("THROTTLE"), FString::Printf(TEXT("%.0f%%"), Plane->GetThrottle() * 100.0));
		Row(TEXT("FLAPS"), FString::Printf(TEXT("%.0f"), FDM->AircraftState.FlapPosition));
		static const TCHAR* const Keys[] = { TEXT("ENGINE"), TEXT(""), TEXT("MAP"), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT("DCLTR"), TEXT("SHW CHRT"), TEXT("CHKLIST") };
		G1000Bars(Keys);
		break;
	}
	case ECockpitDisplay::Eicas:
		DrawEicasBody(Plane);
		break;
	case ECockpitDisplay::Lower:
		DrawLowerPage(Plane, Size);
		break;
	case ECockpitDisplay::Standby:
	{
		// The standby display: attitude in the middle, speed and altitude down the sides, 600 units square.
		const FAircraftState& St = Plane->FDM->AircraftState;
		const FBox2D Att(FVector2D(135, 50) * S, FVector2D(465, 520) * S);
		DrawAttitude(Plane, Att);
		DrawSpeedTape(St.CalibratedAirSpeedKts, FBox2D(FVector2D(15, 50) * S, FVector2D(125, 520) * S));
		DrawAltitudeTape(Plane->GetIndicatedAltFt(), St.AltitudeRateFtps * 60.0, FBox2D(FVector2D(475, 50) * S, FVector2D(585, 520) * S));
		Text(FString::Printf(TEXT("%03.0f"), Plane->ToRef(St.LocalEulerAngles.Yaw)), White, 300 * S, 540 * S, Medium, true);
		break;
	}
	case ECockpitDisplay::Mcp:
	{
		// The mode control panel's windows and the lit mode buttons, 1000 by 100 units.
		const FAutopilot& AP = Plane->GetAutopilot();
		DrawRect(FLinearColor(0.12f, 0.13f, 0.14f), 0, 0, Size.X, Size.Y);
		auto Window = [&](double X, const TCHAR* Label, const FString& Value)
		{
			Text(Label, White, (X + 60) * S, 8 * S, Small, true);
			Frame(FBox2D(FVector2D(X, 34) * S, FVector2D(X + 120, 78) * S), FLinearColor(0.01f, 0.01f, 0.01f));
			Text(Value, FLinearColor(1.0f, 0.85f, 0.6f), (X + 60) * S, 40 * S, Medium, true);
		};
		auto Button = [&](double X, const TCHAR* Label, bool bOn)
		{
			Frame(FBox2D(FVector2D(X, 30) * S, FVector2D(X + 70, 82) * S), FLinearColor(0.05f, 0.05f, 0.055f));
			Text(Label, White, (X + 35) * S, 40 * S, Small, true);
			if (bOn)
			{
				DrawRect(Green, (X + 15) * S, 64 * S, 40 * S, 6 * S);
			}
		};
		if (Plane->GetType().Cockpit.Layout == ECockpitLayout::B777)
		{
			// The 777's order, left to right (docs/research/cockpit-boeing.md, 2.3), on its tan housing.
			// The cockpit puts knobs under the IAS, heading and altitude windows and the V/S wheel
			// under its window, at 177, 525, 815 and 700 of the 1000 units.
			DrawRect(FLinearColor(0.42f, 0.36f, 0.29f), 0, 0, Size.X, Size.Y);
			auto Win = [&](double X, const TCHAR* Label, const FString& Value)
			{
				Text(Label, FLinearColor(0.95f, 0.95f, 0.9f), (X + 55) * S, 6 * S, Small, true);
				Frame(FBox2D(FVector2D(X, 30) * S, FVector2D(X + 110, 80) * S), FLinearColor(0.01f, 0.01f, 0.01f));
				Text(Value, FLinearColor(0.95f, 0.95f, 0.9f), (X + 55) * S, 38 * S, Medium, true);
			};
			auto Btn = [&](double X, const TCHAR* Label, bool bOn)
			{
				Text(Label, FLinearColor(0.95f, 0.95f, 0.9f), (X + 25) * S, 6 * S, Small, true);
				Frame(FBox2D(FVector2D(X, 32) * S, FVector2D(X + 50, 78) * S), FLinearColor(0.06f, 0.06f, 0.06f));
				if (bOn)
				{
					DrawRect(Green, (X + 10) * S, 66 * S, 30 * S, 6 * S);
				}
			};
			Btn(8, TEXT("F/D"), Plane->GetCockpitPosition(TEXT("F/D")) != 1);
			Btn(62, TEXT("A/T"), AP.bAutoThrottle);
			Win(122, TEXT("IAS/MACH"), FString::Printf(TEXT("%.0f"), AP.SpeedKts));
			Btn(240, TEXT("LNAV"), AP.bOn && AP.bLnav);
			Btn(295, TEXT("VNAV"), AP.bOn && AP.bVnav);
			Btn(350, TEXT("FLCH"), AP.bOn && !AP.bVnav && AP.bAutoThrottle);
			Btn(410, TEXT("A/P"), AP.bOn);
			Win(470, TEXT("HDG/TRK"), FString::Printf(TEXT("%03.0f"), Plane->ToRef(AP.HeadingDeg)));
			Btn(588, TEXT("HOLD"), false);
			Win(645, TEXT("V/S"), Plane->GetVsSelFpm() != 0.0 ? FString::Printf(TEXT("%+.0f"), Plane->GetVsSelFpm()) : FString());
			Win(760, TEXT("ALTITUDE"), FString::Printf(TEXT("%.0f"), AP.AltitudeFt));
			Btn(878, TEXT("LOC"), AP.bOn && AP.bApproach && !AP.bGlideslope);
			Btn(935, TEXT("APP"), AP.bOn && AP.bApproach);
			break;
		}
		Button(10, TEXT("A/T"), AP.bAutoThrottle);
		Window(90, TEXT("IAS"), FString::Printf(TEXT("%.0f"), AP.SpeedKts));
		Button(220, TEXT("LNAV"), AP.bOn && AP.bLnav);
		Button(295, TEXT("VNAV"), AP.bOn && AP.bVnav);
		Window(375, TEXT("HEADING"), FString::Printf(TEXT("%03.0f"), Plane->ToRef(AP.HeadingDeg)));
		Window(505, TEXT("ALTITUDE"), FString::Printf(TEXT("%.0f"), AP.AltitudeFt));
		Button(635, TEXT("APP"), AP.bOn && AP.bApproach);
		Button(710, TEXT("A/P"), AP.bOn);
		Button(785, TEXT("LOC"), AP.bOn && AP.bApproach && !AP.bGlideslope);
		Button(860, TEXT("G/S"), AP.bOn && AP.bGlideslope);
		break;
	}
	default:
		break;
	}
}

void AFlightSimHUD::DrawAutopilot(const AAircraftPawn* Plane, const FBox2D& Att)
{
	const FAutopilot& AP = Plane->GetAutopilot();
	const FBox2D Box(FVector2D(Att.Min.X - 100 * S, Att.Min.Y - 84 * S), FVector2D(Att.Max.X + 112 * S, Att.Min.Y - 38 * S));
	// On the flat screen the mode strip only shows while something is engaged; the cockpit's PFD always has it.
	if (!AP.bOn && !AP.bAutoThrottle && !bDrawingDisplay)
	{
		return;
	}
	Frame(Box, Panel);
	UFont* Font = GEngine->GetSmallFont();
	const double Y = Box.Min.Y + 6 * S, Y2 = Box.Min.Y + 24 * S;
	const double W = Box.GetSize().X / 4;
	auto Column = [&](int32 I, const FString& Active, const FString& Armed, const FString& Target)
	{
		const double X = Box.Min.X + W * (I + 0.5);
		Text(Active, Green, X, Y, Font, true);
		Text(Armed.IsEmpty() ? Target : Armed + TEXT("  ") + Target, Armed.IsEmpty() ? Magenta : White, X, Y2, Font, true);
	};
	Column(0, AP.bAutoThrottle ? (AP.bFlare ? TEXT("RETARD") : TEXT("SPD")) : FString(), FString(),
		AP.bAutoThrottle ? FString::Printf(TEXT("%.0f KT"), AP.SpeedKts) : FString());
	const bool bLoc = AP.bOn && AP.bApproach;
	const bool bLnav = AP.bOn && AP.bLnav && !bLoc && Plane->GetRoute().IsValidIndex(Plane->GetActiveWaypoint());
	FString LateralTarget = AP.bOn && !bLoc ? FString::Printf(TEXT("%03.0f"), Plane->ToRef(AP.HeadingDeg)) : FString();
	if (bLnav)
	{
		// The waypoint LNAV is flying to and how far it is.
		const FWaypoint& Wp = Plane->GetRoute()[Plane->GetActiveWaypoint()];
		const FAircraftState& St = Plane->FDM->AircraftState;
		double Brg;
		const double Nm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, Wp.Lat, Wp.Lon, Brg) / 1852.0;
		LateralTarget = FString::Printf(TEXT("%s %.1f NM"), *Wp.Name, Nm);
	}
	// An RNAV approach flies the same guidance, shown as LNAV and VNAV PTH on the final approach path.
	const bool bRnav = Plane->GetApproachRunway().bValid && Plane->GetApproachRunway().bRnav;
	Column(1, !AP.bOn ? FString() : AP.bRollout ? TEXT("ROLLOUT") : bLoc ? (bRnav ? TEXT("LNAV") : TEXT("LOC")) : bLnav ? TEXT("LNAV") : TEXT("HDG"), FString(), LateralTarget);
	Column(2, !AP.bOn ? FString() : AP.bFlare ? TEXT("FLARE") : AP.bGlideslope ? (bRnav ? TEXT("VNAV PTH") : TEXT("G/S")) : AP.bVnav && !AP.bApproach ? TEXT("VNAV") : TEXT("ALT"),
		AP.bOn && AP.bApproach && !AP.bGlideslope ? (bRnav ? TEXT("VNAV") : TEXT("G/S")) : FString(),
		AP.bOn && !AP.bGlideslope ? FString::Printf(TEXT("%.0f FT"), AP.AltitudeFt) : FString());
	Column(3, AP.bOn ? TEXT("AP") : FString(), FString(), AP.bOn && AP.bApproach ? (bRnav ? TEXT("RNAV ") : TEXT("")) + Plane->GetApproachRunway().Name : FString());
}

// The sound slider's volume, kept by DrawAtc each frame for the static callouts.
static float GSpeechVolume = 1.0f;

void AFlightSimHUD::Say(const FString& Words, const TCHAR* Voice)
{
	FProcHandle Proc = Speak(Words, Voice ? FString(Voice) : FString(), GSpeechVolume);
	if (Proc.IsValid())
	{
		FPlatformProcess::CloseProc(Proc);
	}
}

FProcHandle AFlightSimHUD::Speak(const FString& Words, const FString& Voice, float Volume, double Rate)
{
#if PLATFORM_MAC
	static const bool bSilent = FApp::IsUnattended() || FParse::Param(FCommandLine::Get(), TEXT("nosound")) || FParse::Param(FCommandLine::Get(), TEXT("FlightTest"))
		|| FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
	if (bSilent || Volume <= 0.01f)
	{
		return FProcHandle();
	}
	// say has no volume setting and plays straight to the speakers, which is why the radio ignored
	// the sound slider. It writes a file instead, and afplay plays that at the slider's volume.
	FString Clean;
	for (const TCHAR Ch : Words)
	{
		Clean.AppendChar(FChar::IsAlnum(Ch) || FCString::Strchr(TEXT(" .,-?!:/"), Ch) ? Ch : TEXT(' '));
	}
	static int32 Counter = 0;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Speech"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString File = Dir / FString::Printf(TEXT("radio%d.aiff"), Counter++ % 8);
	const int32 Wpm = FMath::RoundToInt(185.0 * FMath::Clamp(Rate, 0.5, 2.5));
	const FString VoiceArg = Voice.IsEmpty() ? FString() : FString::Printf(TEXT("-v '%s' "), *Voice.Replace(TEXT("'"), TEXT("")));
	const FString Script = FString::Printf(TEXT("/usr/bin/say %s-r %d -o '%s' '%s' && exec /usr/bin/afplay -v %.2f '%s'"),
		*VoiceArg, Wpm, *File, *Clean, FMath::Clamp(Volume, 0.0f, 2.0f), *File);
	return FPlatformProcess::CreateProc(TEXT("/bin/sh"), *FString::Printf(TEXT("-c \"%s\""), *Script),
		true, true, true, nullptr, 0, nullptr, nullptr);
#else
	return FProcHandle();
#endif
}

namespace
{
	const TCHAR* const Callsign = TEXT("FlightSim one two three");
	const TCHAR* const CallsignText = TEXT("FLIGHTSIM 123");

	using FlightRadio::Digits;
	using FlightRadio::Phonetic;
	using FlightRadio::FrequencyText;
	using FlightRadio::FrequencySpoken;

	/** The ATIS letter now: it moves on every hour, as a new observation would bring. */
	TCHAR CurrentAtisLetter() { return TCHAR('A' + FDateTime::UtcNow().GetHour() % 26); }
	/** An ATIS letter as a word: "Kilo". */
	FString InfoWord(TCHAR Letter)
	{
		FString W = Phonetic(FString::Chr(Letter));
		return W.Left(1).ToUpper() + W.Mid(1);
	}
}

void AFlightSimHUD::DrawAtc(const AAircraftPawn* Plane)
{
	const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
	if (!Mode)
	{
		return;
	}
	const FAircraftState& St = Plane->FDM->AircraftState;
	const double Now = GetWorld()->GetTimeSeconds();
	if (AtcStart < 0)
	{
		AtcStart = Now;
	}
	FString Icao, Ident;
	double DepLat, DepLon, Brg;
	Mode->GetDeparture(Icao, Ident, DepLat, DepLon);
	const bool bGround = Plane->IsOnGroundForHud();
	const double Radio = St.AltitudeAGLFt - 17.0;
	double WindFrom, WindKts, GustTo;
	Plane->GetSurfaceWind(WindFrom, WindKts, GustTo);
	// Towers and the ATIS give the wind magnetic, to the nearest ten (north as 360).
	const double WindMag = FMath::RoundToDouble(Plane->ToMag(WindFrom) / 10.0) * 10.0;
	const FString WindDir = FString::Printf(TEXT("%03.0f"), WindMag <= 0.0 ? 360.0 : WindMag);
	const FString WindText = WindKts < 3.0 ? FString(TEXT("wind calm"))
		: FString::Printf(TEXT("wind %s at %.0f"), *WindDir, WindKts) + (GustTo > 0 ? FString::Printf(TEXT(" gusting %.0f"), GustTo) : FString());
	const FString WindSpoken = WindKts < 3.0 ? FString(TEXT("wind calm"))
		: TEXT("wind ") + Digits(WindDir) + TEXT(" at ") + Digits(FString::Printf(TEXT("%.0f"), WindKts)) + (GustTo > 0 ? TEXT(" gusting ") + Digits(FString::Printf(TEXT("%.0f"), GustTo)) : FString());
	if (TunedIcao.IsEmpty())
	{
		TunedIcao = Icao;
	}
	// VHF L and the tuned station follow each other. A frequency dialled on VHF L tunes the nearest
	// station in range that uses it (approach and departure out to 100 nm, the rest 50).
	AAircraftPawn* RadioPlane = Cast<AAircraftPawn>(GetOwningPawn());
	if (RadioPlane && SeenVhfL < 0)
	{
		PushVhf(RadioPlane);
		SeenVhfL = RadioPlane->GetVhfActive(0);
	}
	else if (RadioPlane && FMath::Abs(RadioPlane->GetVhfActive(0) - SeenVhfL) > 0.0005)
	{
		SeenVhfL = RadioPlane->GetVhfActive(0);
		static const TCHAR* Order[] = { TEXT("TOWER"), TEXT("GROUND"), TEXT("APPROACH"), TEXT("DEPARTURE"), TEXT("CLEARANCE"), TEXT("ATIS"), TEXT("CTAF"), TEXT("UNICOM") };
		double BestNm = 1e9;
		FString BestIcao, BestChannel;
		for (const FAirport* Ap : FAirportDatabase::Get().Near(St.Latitude, St.Longitude, 100.0 * 1852.0))
		{
			double Unused;
			const double Nm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, Ap->Lat, Ap->Lon, Unused) / 1852.0;
			for (const TCHAR* Ch : Order)
			{
				const bool bRadar = FCString::Strcmp(Ch, TEXT("APPROACH")) == 0 || FCString::Strcmp(Ch, TEXT("DEPARTURE")) == 0;
				if (FMath::Abs(Ap->FrequencyMhz(Ch) - SeenVhfL) < 0.003 && Nm <= (bRadar ? 100.0 : 50.0) && Nm < BestNm)
				{
					BestNm = Nm;
					BestIcao = Ap->Icao;
					BestChannel = Ch;
					break;
				}
			}
		}
		bAutoTune = false;
		TunedOffMhz = BestIcao.IsEmpty() ? SeenVhfL : 0.0;
		if (!BestIcao.IsEmpty())
		{
			TunedIcao = BestIcao;
			TunedChannel = BestChannel;
		}
		UE_LOG(LogTemp, Log, TEXT("VHF L %.3f: tuned to %s"), SeenVhfL, *GetTunedStation());
	}
	// The player's own exchanges retune the radio on auto, so it follows the hand-offs.
	auto AutoTune = [&](const FString& Station)
	{
		FString A, B;
		if (bAutoTune && Station.Split(TEXT(" "), &A, &B) && A.Len() >= 3 && B != TEXT("ATIS"))
		{
			TunedIcao = A;
			TunedChannel = B;
			PushVhf(RadioPlane);
		}
	};
	// " 119.1" and its spoken form after "contact tower", when the station's frequency is known.
	auto ContactFreq = [](const FString& Station, bool bSpoken)
	{
		const double Mhz = StationMhz(Station);
		return Mhz <= 0 ? FString() : TEXT(" ") + (bSpoken ? FrequencySpoken(Mhz) : FrequencyText(Mhz));
	};
	// A station is heard within 50 nm of its airport; approach and departure radar a little further.
	auto InRange = [&](const FString& Station)
	{
		FString A, B;
		if (!Station.Split(TEXT(" "), &A, &B))
		{
			return true;
		}
		const FAirport* Ap = FAirportDatabase::Get().Find(A);
		if (!Ap)
		{
			return true;
		}
		double Unused;
		const double Nm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, Ap->Lat, Ap->Lon, Unused) / 1852.0;
		return Nm <= (B == TEXT("APPROACH") || B == TEXT("DEPARTURE") ? 100.0 : 50.0);
	};
	auto Transmit = [&](const FString& Station, const FString& Msg, const FString& Spoken, double Delay = 0.0)
	{
		if (!InRange(Station))
		{
			UE_LOG(LogTemp, Log, TEXT("ATC out of range, not heard: %s: %s"), *Station, *Msg);
			return;
		}
		AutoTune(Station);
		// Tuned by hand, a controller is heard only on VHF L's frequency.
		if (const double Mhz = StationMhz(Station); !bAutoTune && RadioPlane && Mhz > 0 && FMath::Abs(RadioPlane->GetVhfActive(0) - Mhz) > 0.003)
		{
			UE_LOG(LogTemp, Log, TEXT("ATC on %.3f, not heard on VHF L %.3f: %s: %s"), Mhz, RadioPlane->GetVhfActive(0), *Station, *Msg);
			// A call to the player is said again once VHF L comes back to the station.
			if (Msg.StartsWith(CallsignText) && MissedCalls.Num() < 4)
			{
				MissedCalls.Add({ Station, Msg, Spoken });
			}
			return;
		}
		AtcMessages.Add({ Station, Msg, Spoken, Now + Delay });
		UE_LOG(LogTemp, Log, TEXT("ATC %s: %s"), *Station, *Msg);
	};
	const FString GroundStn = Icao + TEXT(" GROUND"), TowerStn = Icao + TEXT(" TOWER");
	// The planned flight's approach control: vectors and the approach clearance, read back.
	for (const AAircraftPawn::FAtcCall& Call : Plane->TakeAtcCalls())
	{
		auto Fill = [&](const FString& T, const TCHAR* Cs) { return T.Replace(TEXT("{CS}"), Cs); };
		auto Speak = [](FString T) { return T.Replace(TEXT("ILS"), TEXT("I L S")); };
		Transmit(Call.Station, Fill(Call.Text, CallsignText), Speak(Fill(Call.Text, Callsign)));
		AtcMessages.Add({ FString(CallsignText), Fill(Call.Readback, CallsignText), Speak(Fill(Call.Readback, Callsign)), Now, false, TEXT("Eddy (English (US))") });
		bAtcApproach |= Call.Text.Contains(TEXT("cleared ILS"));
	}

	// The two-way radio. C makes the request that fits the moment, read out in the pilot's voice,
	// and the controller answers; read-backs follow. Departure and approach hand the aircraft on
	// by themselves, and the tower calls out a runway entered or a landing made without clearance.
	const double ToDepartureEnd = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, DepLat, DepLon, Brg);
	const FApproachRunway& App = Plane->GetApproachRunway();
	FString AppIcao, AppIdent;
	App.Name.Split(TEXT(" "), &AppIcao, &AppIdent);
	const FString PilotVoice = TEXT("Eddy (English (US))");
	auto Pilot = [&](const FString& Msg, const FString& Spoken)
	{
		AtcMessages.Add({ FString(CallsignText), Msg, Spoken, Now, false, PilotVoice });
		UE_LOG(LogTemp, Log, TEXT("ATC %s: %s"), CallsignText, *Msg);
	};
	auto ViaText = [](const FString& Route, FString& Rwy, FString& Via, FString& ViaSpoken)
	{
		Rwy = Route;
		Via.Reset();
		Rwy.Split(TEXT(" VIA "), &Rwy, &Via);
		TArray<FString> Ways;
		Via.ParseIntoArray(Ways, TEXT(" "));
		ViaSpoken.Reset();
		for (const FString& W : Ways)
		{
			ViaSpoken += (ViaSpoken.IsEmpty() ? TEXT("") : TEXT(", ")) + Phonetic(W);
		}
	};
	AAircraftPawn* Pawn = Cast<AAircraftPawn>(GetOwningPawn());
	if (!bHaveStart)
	{
		bHaveStart = true;
		StartLat = St.Latitude;
		StartLon = St.Longitude;
	}
	MovedM = FMath::Max(MovedM, AAircraftPawn::GreatCircle(StartLat, StartLon, St.Latitude, St.Longitude, Brg));
	// Where the aircraft is against the departure runway: metres along from its end and across.
	double DepAlong = 1e9, DepAcross = 1e9, DepHalfWidth = 30, DepLength = 0;
	if (const FAirport* DepA = FAirportDatabase::Get().Find(Icao))
	{
		for (const FRunway& R : DepA->Runways)
		{
			for (int32 E = 0; E < 2; ++E)
			{
				if (R.Ends[E].Ident.Equals(Ident, ESearchCase::IgnoreCase))
				{
					const FVector2D T = Geo::ToLocal(DepA->Lat, DepA->Lon, R.Ends[E].Lat, R.Ends[E].Lon);
					const FVector2D Dir = (Geo::ToLocal(DepA->Lat, DepA->Lon, R.Ends[1 - E].Lat, R.Ends[1 - E].Lon) - T).GetSafeNormal();
					const FVector2D P = Geo::ToLocal(DepA->Lat, DepA->Lon, St.Latitude, St.Longitude) - T;
					DepAlong = FVector2D::DotProduct(P, Dir);
					DepAcross = FVector2D::CrossProduct(Dir, P);
					DepHalfWidth = R.WidthM / 2;
					DepLength = R.LengthM;
				}
			}
		}
	}
	const bool bLanded = Plane->GetLastLanding().Time >= 0;
	const bool bAlongRunway = DepAlong > -150.0 && DepAlong < DepLength + 60.0;
	const bool bOnDepRunway = bGround && FMath::Abs(DepAcross) < DepHalfWidth + 10.0 && bAlongRunway;
	const bool bNearRunway = ToDepartureEnd < 600.0 || (FMath::Abs(DepAcross) < 150.0 && bAlongRunway);
	FString GateRef;
	const bool bGateStart = FParse::Value(FCommandLine::Get(), TEXT("Gate="), GateRef);
	auto SetStopBars = [&](bool bLit)
	{
		for (TActorIterator<AAirportActor> It(GetWorld()); It; ++It)
		{
			if (It->Icao.Equals(Icao))
			{
				const int32 N = It->SetStopBars(Ident, St.Latitude, St.Longitude, bLit ? 1e6 : 250.0, bLit);
				UE_LOG(LogTemp, Log, TEXT("ATC stop bars for %s %s: %d"), *Ident, bLit ? TEXT("lit") : TEXT("off"), N);
			}
		}
	};

	// The request C would make now.
	enum class EReq : uint8 { None, Push, Taxi, Departure, CheckIn, Approach, Tower, Gate };
	EReq Req = EReq::None;
	if (bGround && !bLanded && !bAtcTakeoff)
	{
		Req = bGateStart && !bAtcPush && !bAtcTaxi && MovedM < 100.0 ? EReq::Push
			: !bAtcTaxi && !bNearRunway ? EReq::Taxi
			: bNearRunway && !bHoldForTraffic ? EReq::Departure : EReq::None;
	}
	else if (!bGround && bAtcTakeoff && bAtcDeparture && !bCheckedIn)
	{
		Req = EReq::CheckIn;
	}
	else if (!bGround && App.bValid && !bAtcApproach && (!bAtcTakeoff || (bCheckedIn && Now - TakeoffClearedAt > 120.0))
		&& FVector::Dist(Plane->GetActorLocation(), App.Threshold) < 50.0 * 185200.0 && !(Plane->IsOnFlight() && Plane->IsPlannedEnroute()))
	{
		Req = EReq::Approach;
	}
	else if (!bGround && bAtcApproach && !bAtcLand)
	{
		Req = EReq::Tower;
	}
	else if (bGround && bLanded && St.GroundSpeedKts < 40.0 && !bAtcGate)
	{
		Req = EReq::Gate;
	}
	static const TCHAR* ReqNames[] = { TEXT(""), TEXT("request pushback"), TEXT("ready to taxi"), TEXT("ready for departure"),
		TEXT("check in with departure"), TEXT("request the ILS approach"), TEXT("call tower on final"), TEXT("request taxi to the gate") };
	NextRequest = ReqNames[int32(Req)];

	// ", with information Kilo" once the player has listened to the ATIS.
	auto WithInfo = [&]()
	{
		if (!AtisHeard)
		{
			return FString();
		}
		return FString::Printf(TEXT(", with information %s"), *InfoWord(AtisHeard));
	};
	// On a contaminated runway the landing clearance passes on the braking action.
	const FString Braking = AAircraftPawn::GetRunwayCondition() == 0 ? FString()
		: FString::Printf(TEXT(", braking action %s reported"), *AAircraftPawn::BrakingActionText());
	const auto TakeoffClearance = [&]()
	{
		bAtcTakeoff = true;
		bHoldForTraffic = false;
		TakeoffClearedAt = Now;
		Transmit(TowerStn, FString::Printf(TEXT("%s, %s, runway %s, cleared for takeoff."), CallsignText, *WindText, *Ident),
			FString::Printf(TEXT("%s, %s, runway %s, cleared for takeoff."), Callsign, *WindSpoken, *Digits(Ident)));
		Pilot(FString::Printf(TEXT("Cleared for takeoff %s, %s."), *Ident, CallsignText), FString::Printf(TEXT("Cleared for takeoff %s, %s."), *Digits(Ident), Callsign));
		SetStopBars(false);
		bStopBarsOff = true;
	};
	// The planned flight lined up on its runway asks for and gets its take-off clearance.
	if (!bAtcTakeoff && Plane->IsLinedUpForFlight())
	{
		Pilot(FString::Printf(TEXT("%s tower, %s, runway %s, ready for departure."), *Icao, CallsignText, *Ident),
			FString::Printf(TEXT("%s tower, %s, ready for departure, runway %s."), *Icao, Callsign, *Digits(Ident)));
		TakeoffClearance();
	}

	if (Plane->GetRadioCalls() != RadioSeen && !Plane->CanTransmitVhfL())
	{
		// No audio panel transmitting on VHF L: the call goes nowhere.
		RadioSeen = Plane->GetRadioCalls();
		AtcMessages.Add_GetRef({ TEXT("AUDIO"), TEXT("Not transmitting: select MIC VHF L on an audio control panel."), FString(), Now, true }).SpokenAt = Now;
	}
	// The station each request goes to. On auto the radio is tuned to it for the call; tuned by
	// hand, VHF L has to be on its frequency or nobody answers.
	const FString ReqStation = Req == EReq::Push || Req == EReq::Taxi ? GroundStn
		: Req == EReq::Departure ? TowerStn
		: Req == EReq::CheckIn ? Icao + TEXT(" DEPARTURE")
		: Req == EReq::Approach ? AppIcao + TEXT(" APPROACH")
		: Req == EReq::Tower ? AppIcao + TEXT(" TOWER")
		: Req == EReq::Gate ? (AppIcao.IsEmpty() ? Icao : AppIcao) + TEXT(" GROUND") : FString();
	const double ReqMhz = ReqStation.IsEmpty() ? 0.0 : StationMhz(ReqStation);
	if (Plane->GetRadioCalls() != RadioSeen && ReqMhz > 0 && RadioPlane)
	{
		if (bAutoTune)
		{
			ReqStation.Split(TEXT(" "), &TunedIcao, &TunedChannel);
			PushVhf(RadioPlane);
		}
		else if (FMath::Abs(RadioPlane->GetVhfActive(0) - ReqMhz) > 0.003)
		{
			RadioSeen = Plane->GetRadioCalls();
			AtcMessages.Add_GetRef({ TEXT("RADIO"), FString::Printf(TEXT("No answer on %s. %s is on %s."), *FrequencyText(RadioPlane->GetVhfActive(0)),
				*ReqStation, *FrequencyText(ReqMhz)), FString(), Now, true }).SpokenAt = Now;
			UE_LOG(LogTemp, Log, TEXT("ATC call on %.3f, not heard by %s (%.3f)"), RadioPlane->GetVhfActive(0), *ReqStation, ReqMhz);
		}
	}
	if (Plane->GetRadioCalls() != RadioSeen)
	{
		RadioSeen = Plane->GetRadioCalls();
		switch (Req)
		{
		case EReq::Push:
			bAtcPush = true;
			Pilot(FString::Printf(TEXT("%s ground, %s at gate %s%s, request pushback."), *Icao, CallsignText, *FStand::Shown(GateRef).ToUpper(), *WithInfo()),
				FString::Printf(TEXT("%s ground, %s at gate %s%s, request pushback."), *Icao, Callsign, *Phonetic(FStand::Shown(GateRef)), *WithInfo()));
			Transmit(GroundStn, FString::Printf(TEXT("%s, pushback approved, expect runway %s."), CallsignText, *Ident),
				FString::Printf(TEXT("%s, pushback approved, expect runway %s."), Callsign, *Digits(Ident)));
			Pilot(FString::Printf(TEXT("Pushback approved, %s."), CallsignText), FString::Printf(TEXT("Pushback approved, %s."), Callsign));
			break;
		case EReq::Taxi:
		{
			TArray<FVector2D> Path;
			FString Route;
			Pilot(FString::Printf(TEXT("%s ground, %s, ready to taxi%s."), *Icao, CallsignText, *WithInfo()), FString::Printf(TEXT("%s ground, %s, ready to taxi%s."), *Icao, Callsign, *WithInfo()));
			if (Mode->PlanTaxi(St.Latitude, St.Longitude, Path, Route))
			{
				bAtcTaxi = true;
				if (Pawn)
				{
					Pawn->SetTaxiRoute(Path, Route);
				}
				FString Rwy, Via, ViaSpoken;
				ViaText(Route, Rwy, Via, ViaSpoken);
				Transmit(GroundStn, FString::Printf(TEXT("%s, runway %s, taxi via %s, hold short of runway %s."), CallsignText, *Rwy, *Via, *Rwy),
					FString::Printf(TEXT("%s, runway %s, taxi via %s, hold short of runway %s."), Callsign, *Digits(Rwy), *ViaSpoken, *Digits(Rwy)));
				Pilot(FString::Printf(TEXT("Runway %s via %s, hold short %s, %s."), *Rwy, *Via, *Rwy, CallsignText),
					FString::Printf(TEXT("Runway %s via %s, hold short %s, %s."), *Digits(Rwy), *ViaSpoken, *Digits(Rwy), Callsign));
			}
			else
			{
				Transmit(GroundStn, FString::Printf(TEXT("%s, taxi to runway %s at your discretion."), CallsignText, *Ident),
					FString::Printf(TEXT("%s, taxi to runway %s at your discretion."), Callsign, *Digits(Ident)));
				bAtcTaxi = true;
			}
			break;
		}
		case EReq::Departure:
		{
			Pilot(FString::Printf(TEXT("%s tower, %s, holding short runway %s, ready for departure."), *Icao, CallsignText, *Ident),
				FString::Printf(TEXT("%s tower, %s, holding short runway %s, ready for departure."), *Icao, Callsign, *Digits(Ident)));
			const FString Landing = Traffic.IsValid() ? Traffic->TrafficLandingOn(Ident) : FString();
			if (!Landing.IsEmpty())
			{
				bHoldForTraffic = true;
				Transmit(TowerStn, FString::Printf(TEXT("%s, hold short runway %s, traffic landing, %s."), CallsignText, *Ident, *Landing),
					FString::Printf(TEXT("%s, hold short runway %s, traffic landing."), Callsign, *Digits(Ident)));
				Pilot(FString::Printf(TEXT("Holding short %s, %s."), *Ident, CallsignText), FString::Printf(TEXT("Holding short %s, %s."), *Digits(Ident), Callsign));
			}
			else
			{
				TakeoffClearance();
			}
			break;
		}
		case EReq::CheckIn:
		{
			bCheckedIn = true;
			const FAutopilot& AP = Plane->GetAutopilot();
			const double Alt = AP.bOn && AP.AltitudeFt > 2000.0 ? AP.AltitudeFt : 5000.0;
			const double Passing = FMath::RoundToDouble((St.AltitudeASLFt - FGeoid::Height(St.Latitude, St.Longitude) * 3.28084) / 100.0) * 100.0;
			Pilot(FString::Printf(TEXT("%s departure, %s, passing %.0f for %.0f."), *Icao, CallsignText, Passing, Alt),
				FString::Printf(TEXT("%s departure, %s, passing %.0f for %.0f."), *Icao, Callsign, Passing, Alt));
			Transmit(Icao + TEXT(" DEPARTURE"), FString::Printf(TEXT("%s, radar contact, climb and maintain %.0f."), CallsignText, Alt),
				FString::Printf(TEXT("%s, radar contact, climb and maintain %.0f."), Callsign, Alt));
			Pilot(FString::Printf(TEXT("Climb and maintain %.0f, %s."), Alt, CallsignText), FString::Printf(TEXT("Climb and maintain %.0f, %s."), Alt, Callsign));
			break;
		}
		case EReq::Approach:
			bAtcApproach = true;
			Pilot(FString::Printf(TEXT("%s approach, %s, request ILS runway %s."), *AppIcao, CallsignText, *AppIdent),
				FString::Printf(TEXT("%s approach, %s, request I L S runway %s."), *AppIcao, Callsign, *Digits(AppIdent)));
			Transmit(AppIcao + TEXT(" APPROACH"), FString::Printf(TEXT("%s, cleared ILS runway %s approach."), CallsignText, *AppIdent),
				FString::Printf(TEXT("%s, cleared I L S runway %s approach."), Callsign, *Digits(AppIdent)));
			Pilot(FString::Printf(TEXT("Cleared ILS %s, %s."), *AppIdent, CallsignText), FString::Printf(TEXT("Cleared I L S %s, %s."), *Digits(AppIdent), Callsign));
			break;
		case EReq::Tower:
			bAtcLand = true;
			Pilot(FString::Printf(TEXT("%s tower, %s, ILS runway %s."), *AppIcao, CallsignText, *AppIdent),
				FString::Printf(TEXT("%s tower, %s, I L S runway %s."), *AppIcao, Callsign, *Digits(AppIdent)));
			Transmit(AppIcao + TEXT(" TOWER"), FString::Printf(TEXT("%s, %s, runway %s, cleared to land%s."), CallsignText, *WindText, *AppIdent, *Braking),
				FString::Printf(TEXT("%s, %s, runway %s, cleared to land%s."), Callsign, *WindSpoken, *Digits(AppIdent), *Braking));
			Pilot(FString::Printf(TEXT("Cleared to land %s, %s."), *AppIdent, CallsignText), FString::Printf(TEXT("Cleared to land %s, %s."), *Digits(AppIdent), Callsign));
			break;
		case EReq::Gate:
		{
			bAtcGate = true;
			Pilot(FString::Printf(TEXT("Ground, %s, clear of the runway, request taxi to the gate."), CallsignText),
				FString::Printf(TEXT("Ground, %s, clear of the runway, request taxi to the gate."), Callsign));
			TArray<FVector2D> Path;
			FString Route;
			if (Mode->PlanTaxiToGate(St.Latitude, St.Longitude, Path, Route))
			{
				if (Pawn)
				{
					Pawn->SetTaxiRoute(Path, Route);
				}
				FString Gate, Via, ViaSpoken;
				ViaText(Route, Gate, Via, ViaSpoken);
				Gate.RemoveFromStart(TEXT("GATE "));
				Transmit(TEXT("GROUND"), FString::Printf(TEXT("%s, taxi to gate %s via %s."), CallsignText, *Gate, *Via),
					FString::Printf(TEXT("%s, taxi to gate %s via %s."), Callsign, *Phonetic(Gate), *ViaSpoken));
				Pilot(FString::Printf(TEXT("Gate %s via %s, %s."), *Gate, *Via, CallsignText), FString::Printf(TEXT("Gate %s via %s, %s."), *Phonetic(Gate), *ViaSpoken, Callsign));
			}
			else
			{
				Transmit(TEXT("GROUND"), FString::Printf(TEXT("%s, taxi to the ramp at your discretion."), CallsignText),
					FString::Printf(TEXT("%s, taxi to the ramp at your discretion."), Callsign));
			}
			break;
		}
		case EReq::None:
			break;
		}
	}

	// The departure clearance with the first call to ground: a squawk code, and the ATIS check.
	if ((bAtcPush || bAtcTaxi) && AssignedSquawk == 0)
	{
		// Four octal digits, none of the special codes (1200, 7500, 7600, 7700) or 2000.
		do
		{
			AssignedSquawk = FMath::RandRange(2, 6) * 1000 + FMath::RandRange(0, 7) * 100 + FMath::RandRange(0, 7) * 10 + FMath::RandRange(0, 7);
		} while (AssignedSquawk == 2000);
		const FString Sq = FString::Printf(TEXT("%04d"), AssignedSquawk);
		const FString Dep = Icao + TEXT(" DEPARTURE");
		Transmit(GroundStn, FString::Printf(TEXT("%s, cleared as filed, climb and maintain 5000, departure frequency%s, squawk %s."), CallsignText, *ContactFreq(Dep, false), *Sq),
			FString::Printf(TEXT("%s, cleared as filed, climb and maintain 5000, departure frequency%s, squawk %s."), Callsign, *ContactFreq(Dep, true), *Digits(Sq)), 1.0);
		Pilot(FString::Printf(TEXT("Cleared as filed, 5000, squawk %s, %s."), *Sq, CallsignText), FString::Printf(TEXT("Cleared as filed, 5000, squawk %s, %s."), *Digits(Sq), Callsign));
		UE_LOG(LogTemp, Display, TEXT("ATC: squawk %s assigned"), *Sq);
		if (!bAtisChecked && AtisHeard != CurrentAtisLetter())
		{
			bAtisChecked = true;
			double Altimeter = 29.92;
			FParse::Value(FCommandLine::Get(), TEXT("Altimeter="), Altimeter);
			const FString Info = InfoWord(CurrentAtisLetter());
			const FString AltText = FString::Printf(TEXT("%04.0f"), Altimeter * 100.0);
			Transmit(GroundStn, FString::Printf(TEXT("%s, information %s is current, altimeter %s."), CallsignText, *Info, *AltText),
				FString::Printf(TEXT("%s, information %s is current, altimeter %s."), Callsign, *Info, *Digits(AltText)), 2.0);
			UE_LOG(LogTemp, Display, TEXT("ATC: ATIS %c not heard (last %c)"), CurrentAtisLetter(), AtisHeard ? AtisHeard : TCHAR('-'));
		}
	}
	// Departure checks the transponder once the aircraft is with it.
	if (bCheckedIn && AssignedSquawk > 0 && !bSquawkChecked)
	{
		bSquawkChecked = true;
		const FString Mode3 = Plane->GetCockpitPositionNameOn(TEXT("TRANSPONDER"), TEXT("XPDR MODE"));
		const FString Sq = FString::Printf(TEXT("%04d"), AssignedSquawk);
		const FString DepStn = Icao + TEXT(" DEPARTURE");
		if (Mode3 == TEXT("STBY"))
		{
			Transmit(DepStn, FString::Printf(TEXT("%s, I'm not receiving your transponder. Check it's on, squawk %s."), CallsignText, *Sq),
				FString::Printf(TEXT("%s, I'm not receiving your transponder. Check it's on, squawk %s."), Callsign, *Digits(Sq)), 3.0);
		}
		else if (Plane->GetSquawk() != AssignedSquawk)
		{
			Transmit(DepStn, FString::Printf(TEXT("%s, reset transponder, squawk %s."), CallsignText, *Sq),
				FString::Printf(TEXT("%s, reset transponder, squawk %s."), Callsign, *Digits(Sq)), 3.0);
			Pilot(FString::Printf(TEXT("Squawk %s, %s."), *Sq, CallsignText), FString::Printf(TEXT("Squawk %s, %s."), *Digits(Sq), Callsign));
			UE_LOG(LogTemp, Display, TEXT("ATC: wrong squawk %04d, wanted %s"), Plane->GetSquawk(), *Sq);
		}
	}
	// Missed calls, said again once VHF L is back on that station's frequency.
	for (int32 K = MissedCalls.Num() - 1; K >= 0 && RadioPlane; --K)
	{
		const FMissedCall& M = MissedCalls[K];
		const double Mhz = StationMhz(M.Station);
		if (Mhz > 0 && FMath::Abs(RadioPlane->GetVhfActive(0) - Mhz) < 0.003)
		{
			const FString Body = M.Msg.RightChop(FCString::Strlen(CallsignText)).TrimStart().TrimChar(TEXT(','));
			const FString BodySpoken = M.Spoken.RightChop(FCString::Strlen(Callsign)).TrimStart().TrimChar(TEXT(','));
			const FMissedCall Copy = M;
			MissedCalls.RemoveAt(K);
			Transmit(Copy.Station, FString::Printf(TEXT("%s, how do you read? I say again,%s"), CallsignText, *Body),
				FString::Printf(TEXT("%s, how do you read? I say again,%s"), Callsign, *BodySpoken), 1.5);
		}
	}
	// The tower sends the aircraft round when the runway isn't clear in time.
	if (bAtcLand && !bGoAroundCalled && !bGround && Radio > 150.0 && Radio < 900.0 && Traffic.IsValid()
		&& Traffic->GetIcao().Equals(AppIcao) && Traffic->GetRunwayIdent().Equals(AppIdent) && Traffic->IsRunwayBusy())
	{
		bGoAroundCalled = true;
		Transmit(AppIcao + TEXT(" TOWER"), FString::Printf(TEXT("%s, go around, traffic on the runway. Fly runway heading, climb and maintain 3000."), CallsignText),
			FString::Printf(TEXT("%s, go around, traffic on the runway. Fly runway heading, climb and maintain three thousand."), Callsign));
		Pilot(FString::Printf(TEXT("Going around, runway heading, 3000, %s."), CallsignText), FString::Printf(TEXT("Going around, runway heading, three thousand, %s."), Callsign));
		if (Pawn && (Pawn->GetAutopilot().bOn || Pawn->IsOnFlight()))
		{
			Pawn->GoAround();
		}
		bAtcLand = false;
		bTowerHandoff = false;
		bAtcApproach = false;
	}
	// Approach's speed restriction on the way in, and a reminder if it is not flown.
	const double ThrNm = App.bValid ? FVector::Dist(Plane->GetActorLocation(), App.Threshold) / 185200.0 : 1e9;
	if (bAtcApproach && !bSpeedCalled && !bGround && ThrNm < 14.0 && ThrNm > 6.0 && St.CalibratedAirSpeedKts > 200.0 && !Plane->GetType().bPiston)
	{
		bSpeedCalled = true;
		SpeedCalledAt = Now;
		Transmit(AppIcao + TEXT(" APPROACH"), FString::Printf(TEXT("%s, reduce speed to 180, maintain 180 until 5 mile final."), CallsignText),
			FString::Printf(TEXT("%s, reduce speed to one eight zero, maintain one eight zero until five mile final."), Callsign));
		Pilot(FString::Printf(TEXT("180 until 5 mile final, %s."), CallsignText), FString::Printf(TEXT("One eight zero until five mile final, %s."), Callsign));
	}
	if (bSpeedCalled && !bSpeedRepeated && Now - SpeedCalledAt > 60.0 && ThrNm > 5.0 && St.CalibratedAirSpeedKts > 195.0)
	{
		bSpeedRepeated = true;
		Transmit(AppIcao + TEXT(" APPROACH"), FString::Printf(TEXT("%s, I need you at 180 knots now, traffic behind you."), CallsignText),
			FString::Printf(TEXT("%s, I need you at one eight zero knots now, traffic behind you."), Callsign));
	}
	// Ground has the aircraft give way to traffic crossing ahead on the taxiways.
	if (bGround && bAtcTaxi && !bAtcTakeoff && Traffic.IsValid())
	{
		const double MyHdg = St.LocalEulerAngles.Yaw;
		if (GiveWayTo.IsEmpty() && St.GroundSpeedKts > 3.0)
		{
			for (const FTrafficInfo& T : Traffic->GetTraffic())
			{
				double ToBrg;
				const double D = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, T.Lat, T.Lon, ToBrg);
				const double Off = FMath::FindDeltaAngleDegrees(MyHdg, ToBrg);
				const double Cross = FMath::FindDeltaAngleDegrees(MyHdg, T.HeadingDeg);
				// Ahead and within 220 m, moving across the path (50 to 130 degrees off) towards it.
				if (!T.bOnGround || T.SpeedKts < 3.0 || D > 220.0 || FMath::Abs(Off) > 50.0 || FMath::Abs(Cross) < 50.0 || FMath::Abs(Cross) > 130.0
					|| (Off > 0) == (Cross > 0) || GaveWay.Contains(T.Callsign))
				{
					continue;
				}
				GiveWayTo = T.Callsign;
				GaveWay.Add(T.Callsign);
				const TCHAR* Dir = Cross < 0 ? TEXT("right to left") : TEXT("left to right");
				Transmit(GroundStn, FString::Printf(TEXT("%s, hold position, give way to %s crossing %s."), CallsignText, *T.Callsign, Dir),
					FString::Printf(TEXT("%s, hold position, give way to %s crossing %s."), Callsign, *T.Callsign, Dir));
				Pilot(FString::Printf(TEXT("Holding, giving way to %s, %s."), *T.Callsign, CallsignText), FString::Printf(TEXT("Holding, giving way, %s."), Callsign));
				break;
			}
		}
		else if (!GiveWayTo.IsEmpty())
		{
			bool bClear = true;
			for (const FTrafficInfo& T : Traffic->GetTraffic())
			{
				double ToBrg;
				if (T.Callsign == GiveWayTo && T.bOnGround)
				{
					const double D = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, T.Lat, T.Lon, ToBrg);
					bClear = D > 150.0 && FMath::Abs(FMath::FindDeltaAngleDegrees(MyHdg, ToBrg)) > 70.0;
				}
			}
			if (bClear)
			{
				GiveWayTo.Reset();
				Transmit(GroundStn, FString::Printf(TEXT("%s, continue taxi."), CallsignText), FString::Printf(TEXT("%s, continue taxi."), Callsign));
			}
		}
	}
	// The ATC panel's requests: another runway, or a visual approach.
	if (Plane->GetRunwayRequests() != RunwayReqSeen)
	{
		RunwayReqSeen = Plane->GetRunwayRequests();
		const FString Want = Plane->GetRequestedRunway();
		const FString Airport = AppIcao.IsEmpty() ? Icao : AppIcao;
		const FAirport* A = FAirportDatabase::Get().Find(Airport);
		bool bDone = false;
		for (int32 R = 0; A && R < A->Runways.Num() && !bDone; ++R)
		{
			for (int32 E = 0; E < 2 && !bDone; ++E)
			{
				FApproachRunway New;
				if (A->Runways[R].Ends[E].Ident.Equals(Want, ESearchCase::IgnoreCase) && Mode->ApproachFor(Airport, R, E, New) && Pawn)
				{
					bDone = true;
					Pawn->SetApproachRunway(New);
					if (Pawn->IsOnFlight())
					{
						Pawn->ChangeArrivalRunway(Want);
					}
					const TCHAR* Kind = New.bRnav ? TEXT("RNAV") : TEXT("ILS");
					const FString Stn = Airport + (bGround ? TEXT(" GROUND") : TEXT(" APPROACH"));
					Pilot(FString::Printf(TEXT("%s, request runway %s."), CallsignText, *Want), FString::Printf(TEXT("%s, request runway %s."), Callsign, *Digits(Want)));
					Transmit(Stn, FString::Printf(TEXT("%s, runway %s approved, expect the %s runway %s."), CallsignText, *Want, Kind, *Want),
						FString::Printf(TEXT("%s, runway %s approved, expect the %s runway %s."), Callsign, *Digits(Want), New.bRnav ? TEXT("RNAV") : TEXT("I L S"), *Digits(Want)), 1.0);
					bAtcApproach = false;
					bAtcLand = false;
					bTowerHandoff = false;
				}
			}
		}
		if (!bDone)
		{
			Transmit(Airport + TEXT(" APPROACH"), FString::Printf(TEXT("%s, unable, no runway %s at %s."), CallsignText, *Want, *Airport),
				FString::Printf(TEXT("%s, unable, no runway %s."), Callsign, *Digits(Want)), 1.0);
		}
	}
	if (Plane->GetVisualRequests() != VisualReqSeen)
	{
		VisualReqSeen = Plane->GetVisualRequests();
		FString Clouds;
		double VisM = 0;
		FParse::Value(FCommandLine::Get(), TEXT("Clouds="), Clouds);
		FParse::Value(FCommandLine::Get(), TEXT("Visibility="), VisM);
		const int32 BaseFt = Clouds.Len() > 3 && (Clouds.StartsWith(TEXT("BKN")) || Clouds.StartsWith(TEXT("OVC"))) ? FCString::Atoi(*Clouds.Mid(3)) * 100 : 99999;
		const bool bVmc = (VisM <= 0 || VisM >= 8000.0) && BaseFt >= 3000;
		Pilot(FString::Printf(TEXT("%s approach, %s, field in sight, request the visual runway %s."), *AppIcao, CallsignText, *AppIdent),
			FString::Printf(TEXT("%s approach, %s, field in sight, request the visual runway %s."), *AppIcao, Callsign, *Digits(AppIdent)));
		if (App.bValid && bVmc && ThrNm < 25.0 && !bGround)
		{
			bAtcApproach = true;
			Transmit(AppIcao + TEXT(" APPROACH"), FString::Printf(TEXT("%s, cleared visual approach runway %s."), CallsignText, *AppIdent),
				FString::Printf(TEXT("%s, cleared visual approach runway %s."), Callsign, *Digits(AppIdent)), 1.0);
			Pilot(FString::Printf(TEXT("Cleared visual %s, %s."), *AppIdent, CallsignText), FString::Printf(TEXT("Cleared visual %s, %s."), *Digits(AppIdent), Callsign));
		}
		else
		{
			Transmit((AppIcao.IsEmpty() ? Icao : AppIcao) + TEXT(" APPROACH"), FString::Printf(TEXT("%s, unable visual, %s. Expect the instrument approach."), CallsignText,
				!App.bValid || ThrNm >= 25.0 ? TEXT("too far out") : TEXT("weather below visual minimums")),
				FString::Printf(TEXT("%s, unable visual, expect the instrument approach."), Callsign), 1.0);
		}
	}

	// Held short for landing traffic: cleared once it has gone by.
	if (bHoldForTraffic && !bAtcTakeoff && Traffic.IsValid() && Traffic->TrafficLandingOn(Ident).IsEmpty())
	{
		TakeoffClearance();
	}
	// The stop bars light again once the aircraft is off the ground.
	if (bStopBarsOff && !bGround)
	{
		bStopBarsOff = false;
		SetStopBars(true);
	}
	// Ground answers a pushback nobody asked for, since the tug is already on.
	if (!bAtcPush && Plane->IsPushingBack())
	{
		bAtcPush = true;
		Transmit(GroundStn, FString::Printf(TEXT("%s, pushback approved."), CallsignText), FString::Printf(TEXT("%s, pushback approved."), Callsign));
	}
	// Deviations: on the runway and moving without a take-off clearance, or landing without one.
	if (!bDevRunway && bOnDepRunway && !bLanded && !bAtcTakeoff && St.GroundSpeedKts > 3.0)
	{
		bDevRunway = true;
		Transmit(TowerStn, FString::Printf(TEXT("%s, stop. You are on runway %s without a clearance. Hold position."), CallsignText, *Ident),
			FString::Printf(TEXT("%s, stop. You are on runway %s without a clearance. Hold position."), Callsign, *Digits(Ident)));
	}
	if (bLanded && !bLandedSeen)
	{
		bLandedSeen = true;
		if (!bAtcLand && !bDevLanding)
		{
			bDevLanding = true;
			Transmit(AppIcao.IsEmpty() ? TowerStn : AppIcao + TEXT(" TOWER"), FString::Printf(TEXT("%s, you landed without a landing clearance. Call the tower when you're at the gate."), CallsignText),
				FString::Printf(TEXT("%s, you landed without a landing clearance. Call the tower when you're at the gate."), Callsign));
		}
	}
	// Handoffs.
	if (bAtcTakeoff && !bAtcDeparture && !bGround && Radio > 1500.0 && St.AltitudeRateFtps > 0.0)
	{
		bAtcDeparture = true;
		const FString Dep = Icao + TEXT(" DEPARTURE");
		Transmit(TowerStn, FString::Printf(TEXT("%s, contact departure%s. Good day."), CallsignText, *ContactFreq(Dep, false)),
			FString::Printf(TEXT("%s, contact departure%s. Good day."), Callsign, *ContactFreq(Dep, true)));
		// After the tower's call, which would otherwise tune the radio back to the tower.
		if (bAutoTune)
		{
			TunedIcao = Icao;
			TunedChannel = TEXT("DEPARTURE");
			PushVhf(RadioPlane);
		}
	}
	// Arming the approach (X) without having asked still gets the clearance.
	if (!bAtcApproach && !bGround && Plane->GetAutopilot().bApproach)
	{
		bAtcApproach = true;
		Transmit(AppIcao + TEXT(" APPROACH"), FString::Printf(TEXT("%s, cleared ILS runway %s approach."), CallsignText, *AppIdent),
			FString::Printf(TEXT("%s, cleared I L S runway %s approach."), Callsign, *Digits(AppIdent)));
	}
	double Loc, Gs;
	if (bAtcApproach && !bTowerHandoff && !bAtcLand && !bGround && Radio < 3500.0 && Plane->GetIlsDeviation(Loc, Gs) && FMath::Abs(Loc) < 2.0)
	{
		bTowerHandoff = true;
		const FString Twr = AppIcao + TEXT(" TOWER");
		Transmit(AppIcao + TEXT(" APPROACH"), FString::Printf(TEXT("%s, contact tower%s."), CallsignText, *ContactFreq(Twr, false)),
			FString::Printf(TEXT("%s, contact tower%s."), Callsign, *ContactFreq(Twr, true)));
	}
	// The planned flight checks in with the tower by itself and is cleared to land.
	if (bTowerHandoff && !bAtcLand && !bGround && Plane->IsOnFlight() && Radio < 2500.0)
	{
		bAtcLand = true;
		Pilot(FString::Printf(TEXT("%s tower, %s, ILS runway %s."), *AppIcao, CallsignText, *AppIdent),
			FString::Printf(TEXT("%s tower, %s, I L S runway %s."), *AppIcao, Callsign, *Digits(AppIdent)));
		Transmit(AppIcao + TEXT(" TOWER"), FString::Printf(TEXT("%s, %s, runway %s, cleared to land%s."), CallsignText, *WindText, *AppIdent, *Braking),
			FString::Printf(TEXT("%s, %s, runway %s, cleared to land%s."), Callsign, *WindSpoken, *Digits(AppIdent), *Braking), 4.0);
		Pilot(FString::Printf(TEXT("Cleared to land %s, %s."), *AppIdent, CallsignText), FString::Printf(TEXT("Cleared to land %s, %s."), *Digits(AppIdent), Callsign));
	}
	if (bLanded && !bAtcVacate && bGround && St.GroundSpeedKts < 40.0)
	{
		bAtcVacate = true;
		const FString Gnd = (AppIcao.IsEmpty() ? Icao : AppIcao) + TEXT(" GROUND");
		Transmit(AppIcao.IsEmpty() ? TowerStn : AppIcao + TEXT(" TOWER"), FString::Printf(TEXT("%s, turn off when able, contact ground%s."), CallsignText, *ContactFreq(Gnd, false)),
			FString::Printf(TEXT("%s, turn off when able, contact ground%s."), Callsign, *ContactFreq(Gnd, true)));
	}

	// I: the ATIS of the nearest airport within 40 km, from the sim's own weather (-Wind=, -Clouds=,
	// -Visibility=; the sim has no pressure model, so the altimeter is standard).
	if (Plane->GetAtisRequests() != AtisSeen)
	{
		AtisSeen = Plane->GetAtisRequests();
		const FAirport* Near = nullptr;
		double Best = 40000.0;
		for (const FAirport* A : FAirportDatabase::Get().Near(St.Latitude, St.Longitude, 40000.0))
		{
			const double D = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, A->Lat, A->Lon, Brg);
			if (D < Best)
			{
				Best = D;
				Near = A;
			}
		}
		if (Near)
		{
			const FDateTime Utc = FDateTime::UtcNow();
			const TCHAR Letter = CurrentAtisLetter();
			AtisHeard = Letter;
			static const TCHAR* Alpha[] = { TEXT("Alpha"), TEXT("Bravo"), TEXT("Charlie"), TEXT("Delta"), TEXT("Echo"), TEXT("Foxtrot"), TEXT("Golf"),
				TEXT("Hotel"), TEXT("India"), TEXT("Juliet"), TEXT("Kilo"), TEXT("Lima"), TEXT("Mike"), TEXT("November"), TEXT("Oscar"), TEXT("Papa"),
				TEXT("Quebec"), TEXT("Romeo"), TEXT("Sierra"), TEXT("Tango"), TEXT("Uniform"), TEXT("Victor"), TEXT("Whiskey"), TEXT("X-ray"),
				TEXT("Yankee"), TEXT("Zulu") };
			const FString Info = Alpha[Letter - 'A'];
			FString Clouds;
			double VisM = 0, Altimeter = 29.92, TempC = -100;
			FParse::Value(FCommandLine::Get(), TEXT("Altimeter="), Altimeter);
			FParse::Value(FCommandLine::Get(), TEXT("Temperature="), TempC);
			const FString AltText = FString::Printf(TEXT("%04.0f"), Altimeter * 100.0);
			const FString TempText = TempC > -99 ? FString::Printf(TEXT("temperature %s%.0f, "), TempC < 0 ? TEXT("minus ") : TEXT(""), FMath::Abs(TempC)) : FString();
			FParse::Value(FCommandLine::Get(), TEXT("Clouds="), Clouds);
			FParse::Value(FCommandLine::Get(), TEXT("Visibility="), VisM);
			Clouds = Clouds.ToUpper();
			const double VisSm = VisM > 0 ? VisM / 1609.34 : 10.0;
			const FString VisText = VisSm >= 10.0 ? FString(TEXT("10")) : VisSm >= 1.0 ? FString::Printf(TEXT("%.0f"), VisSm) : FString::Printf(TEXT("%.2g"), VisSm);
			FString SkyText = TEXT("sky clear"), SkySpoken = TEXT("sky clear");
			static const TMap<FString, FString> CoverWords = { { TEXT("FEW"), TEXT("few clouds") }, { TEXT("SCT"), TEXT("scattered") }, { TEXT("BKN"), TEXT("ceiling broken") }, { TEXT("OVC"), TEXT("ceiling overcast") } };
			if (const FString* Cover = CoverWords.Find(Clouds.Left(3)))
			{
				const int32 BaseFt = FCString::Atoi(*Clouds.Mid(3)) * 100;
				SkyText = FString::Printf(TEXT("%s %d"), **Cover, BaseFt);
				SkySpoken = FString::Printf(TEXT("%s %s"), **Cover, BaseFt >= 1000 ? *FString::Printf(TEXT("%d thousand%s"), BaseFt / 1000, BaseFt % 1000 ? *FString::Printf(TEXT(" %d hundred"), (BaseFt % 1000) / 100) : TEXT("")) : *FString::Printf(TEXT("%d hundred"), BaseFt / 100));
			}
			if (const FString Wx = FlightWeather::Describe(); !Wx.IsEmpty())
			{
				SkyText = Wx + TEXT(", ") + SkyText;
				SkySpoken = Wx + TEXT(", ") + SkySpoken;
			}
			FString Rwy = Ident;
			if (!Near->Icao.Equals(Icao) && App.bValid && AppIcao.Equals(Near->Icao))
			{
				Rwy = AppIdent;
			}
			else if (!Near->Icao.Equals(Icao))
			{
				Rwy = Near->Runways.Num() ? Near->Runways[0].Ends[0].Ident : FString();
			}
			const FString Place = Near->City.IsEmpty() ? Near->Name : Near->City;
			const FString Time = Utc.ToString(TEXT("%H%M"));
			const FString Condition = AAircraftPawn::GetRunwayCondition() == 0 ? FString()
				: FString::Printf(TEXT(" Runway condition %s, braking action %s."), *AAircraftPawn::RunwayConditionText(), *AAircraftPawn::BrakingActionText());
			Transmit(Near->Icao + TEXT(" ATIS"),
				FString::Printf(TEXT("%s information %s, %sZ. %s, visibility %s, %s, %saltimeter %s. Landing and departing runway %s.%s Advise you have %s."),
					*Place, *Info, *Time, *(WindText.Left(1).ToUpper() + WindText.Mid(1)), *VisText, *SkyText, *TempText, *AltText, *Rwy, *Condition, *Info),
				FString::Printf(TEXT("%s information %s, %s zulu. %s, visibility %s, %s, %saltimeter %s. Landing and departing runway %s.%s Advise on initial contact you have information %s."),
					*Place, *Info, *Digits(Time), *WindSpoken, *(VisSm >= 10.0 ? FString(TEXT("one zero")) : VisText), *SkySpoken, *TempText, *Digits(AltText), *Digits(Rwy), *Condition, *Info));
		}
	}

	// The AI traffic's calls share the frequency.
	if (!Traffic.IsValid())
	{
		for (TActorIterator<ATrafficActor> It(GetWorld()); It; ++It)
		{
			Traffic = *It;
		}
	}
	if (Traffic.IsValid())
	{
		// Only calls on the tuned frequency are heard: no JFK departure chatter on the way into Boston.
		const FString Tuned = GetTunedStation();
		for (const FTrafficCall& C : Traffic->TakeCalls())
		{
			if (C.Station.Equals(Tuned, ESearchCase::IgnoreCase) && InRange(C.Station))
			{
				AtcMessages.Add({ C.Station, C.Text, C.Spoken, Now, false, C.Voice });
			}
		}
	}
	// One transmission at a time: the next message waits until the last one has been spoken, and
	// shows when it starts. The last three show for 25 s each, newest at the bottom.
	bool bTalking = SpeechProc.IsValid() && FPlatformProcess::IsProcRunning(SpeechProc);
	// The radio is heard at the audio panels' VHF L volume; the callouts and warnings at the slider's.
	const float Volume = Plane->GetVolume() * Plane->GetRadioVolume();
	GSpeechVolume = Plane->GetVolume();
	if (bTalking && (Volume <= 0.01f || bAtcMuted))
	{
		FPlatformProcess::TerminateProc(SpeechProc, true);   // the slider at zero cuts the radio at once
		bTalking = false;
	}
	// At a raised sim rate the radio talks faster, and other aircraft's calls that have waited
	// more than 20 s are dropped, so the frequency keeps up with the flight.
	const double SimRate = Plane->GetSimRate();
	for (FAtcMessage& M : AtcMessages)
	{
		if (!M.bSpoken && SimRate > 1.0 && Now - M.ShowAt > 20.0 && !M.Station.Equals(CallsignText) && !M.Station.EndsWith(TEXT("ATIS")))
		{
			M.bSpoken = true;
			M.SpokenAt = -100.0;   // never shown
		}
	}
	if (!bTalking)
	{
		if (SpeechProc.IsValid())
		{
			FPlatformProcess::CloseProc(SpeechProc);
		}
		for (FAtcMessage& M : AtcMessages)
		{
			if (!M.bSpoken && Now >= M.ShowAt)
			{
				M.bSpoken = true;
				M.SpokenAt = Now;
				if (!bAtcMuted)
				{
					SpeechProc = Speak(M.Spoken, M.Voice, Volume, SimRate);
				}
				// Without sound the queue still keeps a short gap between messages.
				break;
			}
		}
	}
	TArray<const FAtcMessage*> Shown;
	for (FAtcMessage& M : AtcMessages)
	{
		if (M.bSpoken && Now < M.SpokenAt + 25.0)
		{
			Shown.Add(&M);
		}
	}
	// Word-wrapped to the box (about 95 characters of the small font), continuation lines indented.
	TArray<FString> Lines;
	for (int32 K = FMath::Max(0, Shown.Num() - 3); K < Shown.Num(); ++K)
	{
		TArray<FString> Words;
		(Shown[K]->Station + TEXT(": ") + Shown[K]->Text).ParseIntoArray(Words, TEXT(" "));
		FString Line;
		for (const FString& Word : Words)
		{
			if (!Line.IsEmpty() && Line.Len() + 1 + Word.Len() > 95)
			{
				Lines.Add(Line);
				Line = TEXT("    ");
			}
			Line += (Line.IsEmpty() || Line == TEXT("    ") ? TEXT("") : TEXT(" ")) + Word;
		}
		Lines.Add(Line);
	}
	if (!Lines.IsEmpty())
	{
		const double LineH = 20 * S, W = 760 * S;
		const double Bottom = Canvas->ClipY - 40 * S;
		const FBox2D Box(FVector2D(Canvas->ClipX / 2 - W / 2, Bottom - LineH * Lines.Num() - 8 * S), FVector2D(Canvas->ClipX / 2 + W / 2, Bottom));
		Frame(Box, Panel);
		double Y = Box.Min.Y + 4 * S;
		for (const FString& L : Lines)
		{
			Text(L, FLinearColor(0.55f, 0.95f, 1.0f), Box.Min.X + 10 * S, Y, GEngine->GetSmallFont());
			Y += LineH;
		}
	}
	if (!NextRequest.IsEmpty())
	{
		Text(TEXT("C: ") + NextRequest, FLinearColor(0.75f, 0.9f, 1.0f, 0.85f), Canvas->ClipX / 2, Canvas->ClipY - 38 * S, GEngine->GetSmallFont(), true);
	}
}

TArray<FString> AFlightSimHUD::GetRadioLog(int32 Max) const
{
	TArray<FString> Out;
	for (const FAtcMessage& M : AtcMessages)
	{
		if (M.bSpoken && M.SpokenAt >= 0.0)
		{
			Out.Add(M.Station + TEXT(": ") + M.Text);
		}
	}
	if (Out.Num() > Max)
	{
		Out.RemoveAt(0, Out.Num() - Max);
	}
	return Out;
}

double AFlightSimHUD::StationMhz(const FString& Station)
{
	FString A, B;
	const FAirport* Ap = Station.Split(TEXT(" "), &A, &B) ? FAirportDatabase::Get().Find(A) : nullptr;
	if (!Ap)
	{
		return 0.0;
	}
	// Where a facility isn't listed, the one that does its job: an untowered field's CTAF for its
	// tower and ground, the tower for ground, approach for departure and the other way round.
	TArray<FString> Try = { B };
	if (B == TEXT("GROUND")) { Try.Append({ TEXT("TOWER"), TEXT("CTAF"), TEXT("UNICOM") }); }
	if (B == TEXT("TOWER")) { Try.Append({ TEXT("CTAF"), TEXT("UNICOM") }); }
	if (B == TEXT("DEPARTURE")) { Try.Add(TEXT("APPROACH")); }
	if (B == TEXT("APPROACH")) { Try.Add(TEXT("DEPARTURE")); }
	for (const FString& T : Try)
	{
		if (const double F = Ap->FrequencyMhz(T); F > 0)
		{
			return F;
		}
	}
	return 0.0;
}

void AFlightSimHUD::PushVhf(AAircraftPawn* Plane)
{
	TunedOffMhz = 0;
	const double Mhz = StationMhz(TunedIcao + TEXT(" ") + TunedChannel);
	if (Plane && Mhz > 0)
	{
		if (FMath::Abs(Plane->GetVhfActive(0) - Mhz) > 0.0005)
		{
			UE_LOG(LogTemp, Log, TEXT("VHF L set to %.3f for %s %s"), Mhz, *TunedIcao, *TunedChannel);
		}
		Plane->SetVhfActive(0, Mhz);
		SeenVhfL = Mhz;
	}
}

void AFlightSimHUD::TuneRadio(const FString& Icao, const FString& Channel)
{
	if (!Icao.TrimStartAndEnd().IsEmpty())
	{
		TunedIcao = Icao.TrimStartAndEnd().ToUpper();
	}
	if (!Channel.IsEmpty())
	{
		TunedChannel = Channel.ToUpper();
	}
	bAutoTune = false;
	PushVhf(Cast<AAircraftPawn>(GetOwningPawn()));
}

void AFlightSimHUD::DrawWarnings(const AAircraftPawn* Plane)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	const double Now = GetWorld()->GetRealTimeSeconds();
	const double Radio = St.AltitudeAGLFt - 17.0;   // the main gear is about 17 ft below the reference point
	const double SinkFpm = -St.AltitudeRateFtps * 60.0;
	const double Ias = St.CalibratedAirSpeedKts;
	const bool bAirborne = !Plane->IsOnGroundForHud() && Radio > 5.0;
	const double Gear = Plane->FDM->Gears.Num() ? Plane->FDM->Gears[0].NormalizedPosition : 1.0;

	// Radio altitude callouts, each once on the way down through it.
	// "Minimums" at 200 ft, a CAT I decision height.
	static int32 Calls[] = { 2500, 1000, 500, 200, 100, 50, 40, 30, 20, 10 };
	Calls[3] = int32(Plane->GetMinimumsFt());   // the MINS knob's decision height
	static const TCHAR* Words[] = { TEXT("twenty five hundred"), TEXT("one thousand"), TEXT("five hundred"), TEXT("minimums"), TEXT("one hundred"),
		TEXT("fifty"), TEXT("forty"), TEXT("thirty"), TEXT("twenty"), TEXT("ten") };
	if (LastRadioFt >= 0 && SinkFpm > 100.0)
	{
		for (int32 K = 0; K < UE_ARRAY_COUNT(Calls); ++K)
		{
			if (LastRadioFt > Calls[K] && Radio <= Calls[K])
			{
				Callout = FString(Words[K]).ToUpper();
				CalloutUntil = Now + 1.5;
				UE_LOG(LogTemp, Log, TEXT("CALLOUT %s at %.0f ft"), Words[K], Radio);
				Say(Words[K]);
			}
		}
	}
	// "Retard" at 25 ft in an autoland flare, when the autothrottle pulls the levers to idle.
	if (LastRadioFt > 25.0 && Radio <= 25.0 && Plane->GetAutopilot().bFlare && Plane->GetAutopilot().bAutoThrottle)
	{
		Callout = TEXT("RETARD");
		CalloutUntil = Now + 2.0;
		UE_LOG(LogTemp, Log, TEXT("CALLOUT retard at %.0f ft"), Radio);
		Say(TEXT("retard, retard"));
	}
	LastRadioFt = Radio;
	// Mode 3 watches from lift-off to 1,500 ft for height lost after take-off.
	if (!bAirborne)
	{
		bAfterTakeoff = true;
	}
	else if (Radio > 1500.0)
	{
		bAfterTakeoff = false;
	}
	double LocDots = 0, GsDots = 0;
	const bool bIls = Plane->GetIlsDeviation(LocDots, GsDots);

	// The warnings, the most urgent first. The sink rate envelope is roughly GPWS mode 1: 1,500 fpm
	// at 50 ft rising to 5,000 fpm at 2,450 ft, and pull up 30% beyond it.
	// The type's placard for the flap lever's detent (the clean limit with the flaps up).
	const double Vmax = Plane->FlapLimitKts(Plane->GetFlapDetent());
	const double SinkLimit = 1500.0 + 1.46 * FMath::Max(Radio - 50.0, 0.0);
	FString Warning;
	if ((bAirborne && Radio < 2450.0 && SinkFpm > 1.3 * SinkLimit) || Plane->GetTerrainAlert() == 2)
	{
		Warning = TEXT("PULL UP");
	}
	else if (Plane->IsWindshear())
	{
		Warning = TEXT("WINDSHEAR");
	}
	else if (bAirborne && Radio > 10.0 && St.StallWarning > 0.0)
	{
		Warning = TEXT("STALL");
	}
	else if (bAirborne && Radio < 2450.0 && SinkFpm > SinkLimit)
	{
		Warning = TEXT("SINK RATE");
	}
	else if (Plane->GetTerrainAlert() == 1)
	{
		Warning = TEXT("TERRAIN");
	}
	else if (bAirborne && bAfterTakeoff && Radio > 30.0 && SinkFpm > 300.0)
	{
		Warning = TEXT("DON'T SINK");
	}
	else if (Plane->GetTcasRa() != 0)
	{
		Warning = Plane->GetTcasRa() > 0 ? TEXT("CLIMB, CLIMB") : TEXT("DESCEND, DESCEND");
	}
	else if (Plane->IsTcasClearOfConflict())
	{
		Warning = TEXT("CLEAR OF CONFLICT");
	}
	else if (Plane->IsTcasTa())
	{
		Warning = TEXT("TRAFFIC, TRAFFIC");
	}
	else if (Plane->IsFireTest())
	{
		Warning = TEXT("FIRE TEST");
	}
	else if (Plane->IsFireWarning())
	{
		Warning = TEXT("FIRE");
	}
	else if (Plane->IsGearDisagree())
	{
		Warning = TEXT("GEAR DISAGREE");
	}
	else if (bAirborne && Radio < 500.0 && SinkFpm > 0.0 && Gear < 0.99 && Ias < 190.0 && Plane->GetCockpitPosition(TEXT("GEAR OVRD")) != 1)
	{
		Warning = TEXT("TOO LOW GEAR");
	}
	else if (bAirborne && !bAfterTakeoff && Radio < 245.0 && SinkFpm > 0.0 && Gear >= 0.99 && Plane->GetFlapLeverDeg() < 20.0 && Plane->GetCockpitPosition(TEXT("FLAP OVRD")) != 1)
	{
		Warning = TEXT("TOO LOW FLAPS");
	}
	else if (Ias > Vmax + 2.0)
	{
		Warning = Plane->GetFlapDetent() > 0 ? TEXT("FLAP OVERSPEED") : TEXT("OVERSPEED");
	}
	else if (bAirborne && FMath::Abs(St.LocalEulerAngles.Roll) > 35.0)
	{
		Warning = TEXT("BANK ANGLE");
	}
	else if (bAirborne && bIls && Radio > 30.0 && Radio < 1000.0 && Gear >= 0.99 && GsDots < -1.3 && Plane->GetCockpitPosition(TEXT("G/S INHB")) != 1)
	{
		Warning = TEXT("GLIDESLOPE");   // well below the glideslope: a caution, in amber
	}
	Plane->SetWarningTones(Warning == TEXT("STALL"), Warning == TEXT("OVERSPEED"));
	Plane->NoteWarning(Warning);
	const FVector2D At(Canvas->ClipX / 2, 92 * S);
	if (!Warning.IsEmpty())
	{
		// Flashing red box; the words are spoken again every 2.5 s while it lasts.
		const bool bOn = FMath::Fmod(Now, 0.8) < 0.55;
		const bool bAmber = Warning == TEXT("GLIDESLOPE") || Warning == TEXT("TRAFFIC, TRAFFIC") || Warning == TEXT("CLEAR OF CONFLICT");
		const FLinearColor Lit = bAmber ? FLinearColor(0.8f, 0.45f, 0.02f, 0.85f) : FLinearColor(0.75f, 0.05f, 0.03f, 0.85f);
		Frame(FBox2D(At - FVector2D(120, 8) * S, At + FVector2D(120, 30) * S), bOn ? Lit : Panel);
		Text(Warning, White, At.X, At.Y, GEngine->GetMediumFont(), true);
		// MASTER WARNING or MASTER CAUTION silences this warning until another comes.
		if (Plane->GetMasterResets() != MasterResetsSeen)
		{
			MasterResetsSeen = Plane->GetMasterResets();
			SilencedWarning = Warning;
		}
		if (Warning != SilencedWarning && (Warning != LastWarning || Now >= NextWarningSpeech))
		{
			Say(Warning.ToLower());
			NextWarningSpeech = Now + 2.5;
		}
	}
	else if (Now < CalloutUntil)
	{
		Text(Callout, Amber, At.X, At.Y, GEngine->GetMediumFont(), true);
	}
	if (Warning != LastWarning)
	{
		UE_LOG(LogTemp, Log, TEXT("WARNING %s at %.0f ft radio, %.0f kt, sink %.0f fpm"), Warning.IsEmpty() ? TEXT("cleared") : *Warning, Radio, Ias, SinkFpm);
		if (!Warning.IsEmpty())
		{
			const_cast<AAircraftPawn*>(Plane)->DropToRealTime(*Warning);
		}
	}
	LastWarning = Warning;
}

void AFlightSimHUD::DrawMap(const AAircraftPawn* Plane, const FBox2D* Fixed, int32 Side)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	// The EFIS panel's settings on the cockpit's NDs; the flat screen's map keeps the defaults.
	const FNdOptions O = NdOptions(Plane, Side);
	const bool bPlan = O.Mode == TEXT("PLN"), bRose = O.Mode == TEXT("APP") || O.Mode == TEXT("VOR");
	// The range from the aircraft to the top edge: automatic, or picked with O. Airport detail
	// (aprons, buildings, stands, taxiway names) only shows at the short ranges.
	static const double Ranges[] = { 0.0, 1000.0, 3000.0, 15.0 * 1852.0, 40.0 * 1852.0 };
	static const TCHAR* RangeNames[] = { TEXT(""), TEXT("1 KM"), TEXT("3 KM"), TEXT("15 NM"), TEXT("40 NM") };
	const bool bOnGround = St.AltitudeAGLFt < 300.0 && St.GroundSpeedKts < 60.0;
	const int32 RangeIx = Plane->GetMapRange() > 0 ? Plane->GetMapRange() : bOnGround ? 1 : 3;
	const double RangeM = Ranges[RangeIx];
	const bool bGround = RangeM <= 3000.0;
	// The big map (from the Map panel) fills most of the screen's height in the middle.
	const bool bBig = !Fixed && Plane->IsBigMap();
	const double Size = Fixed ? Fixed->GetSize().Y : bBig ? Canvas->ClipY - 200 * S : 440 * S;
	const FBox2D Box = Fixed ? *Fixed : bBig ? FBox2D(FVector2D(Canvas->ClipX / 2 - Size / 2, 24 * S), FVector2D(Canvas->ClipX / 2 + Size / 2, 24 * S + Size))
		: FBox2D(FVector2D(Canvas->ClipX - Size - 24 * S, 24 * S), FVector2D(Canvas->ClipX - 24 * S, 24 * S + Size));
	Frame(Box, FLinearColor(0.02f, 0.03f, 0.05f, 0.82f));
	// The map's thousand-odd lines go to the canvas as one batch (see ClippedLine).
	// The aircraft sits a quarter of the way up, so most of the map is ahead of it. CTR, PLN and the
	// big map put the middle of the picture at the centre. PLN is north up round the active waypoint
	// (or the aircraft without a route); the others are heading up round the aircraft.
	const FVector2D Me = bBig || O.bCtr || bPlan ? Box.GetCenter() : FVector2D(Box.GetCenter().X, Box.Max.Y - Size * 0.25);
	const double PxPerM = (Me.Y - Box.Min.Y) / RangeM;
	const bool bPlanWp = bPlan && Plane->GetRoute().IsValidIndex(Plane->GetActiveWaypoint());
	const double Lat0 = bPlanWp ? Plane->GetRoute()[Plane->GetActiveWaypoint()].Lat : St.Latitude;
	const double Lon0 = bPlanWp ? Plane->GetRoute()[Plane->GetActiveWaypoint()].Lon : St.Longitude;
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(Lat0));
	const double HdgDeg = bPlan ? 0.0 : St.LocalEulerAngles.Yaw;
	const double Hdg = FMath::DegreesToRadians(HdgDeg);
	const double Ch = FMath::Cos(Hdg), Sh = FMath::Sin(Hdg);
	auto ToScreen = [&](double Lat, double Lon)
	{
		const double E = (Lon - Lon0) * CosLat * 111320.0, N = (Lat - Lat0) * 110540.0;
		const double Right = E * Ch - N * Sh, Ahead = E * Sh + N * Ch;
		return FVector2D(Me.X + Right * PxPerM, Me.Y - Ahead * PxPerM);
	};
	auto Inside = [&](const FVector2D& P) { return Box.ExpandBy(-4 * S).IsInside(P); };
	UFont* Small = GEngine->GetSmallFont();
	UFont* Tiny = GEngine->GetTinyFont();
	const FLinearColor Taxi(0.85f, 0.72f, 0.2f), Area(0.35f, 0.38f, 0.42f), Bldg(0.3f, 0.4f, 0.65f), Rwy(0.85f, 0.85f, 0.88f);
	const FVector2D AcAt = ToScreen(St.Latitude, St.Longitude);

	// Terrain or the weather radar's returns, under everything else.
	if (O.bTerr && !bGround)
	{
		DrawNdTerrain(Plane, Side, Box, RangeM, ToScreen, PxPerM);
	}
	else if (O.bWxr && !bPlan)
	{
		DrawWeatherRadar(Plane, Side, Box, AcAt, PxPerM, RangeM, HdgDeg);
	}

	// APP and VOR are compass roses: the airports, navaids and route stay off them.
	TArray<FAirport*> Airports;
	if (!bRose)
	{
		Airports = FAirportDatabase::Get().Near(Lat0, Lon0, RangeM * 1.6 + 5000.0);
	}
	for (const FAirport* A : Airports)
	{
		if (!bGround && !O.bArpt)
		{
			break;   // ARPT off: no airports in the air
		}
		// Pavement only at the ground ranges: in the air, like a real ND, airports show as their
		// runways and names. (Every taxiway within 25 nm of SFO is thousands of sub-pixel lines a
		// frame, which took the cockpit view down to 7 fps.)
		for (const FPavement& P : bGround && Plane->ShowsMapTaxiways() ? A->Pavements : TArray<FPavement>())
		{
			const bool bTaxiway = P.Kind == FPavement::EKind::Taxiway;
			const FLinearColor& Col = bTaxiway ? Taxi : P.Kind == FPavement::EKind::Building ? Bldg : Area;
			const float Thick = bTaxiway ? float(FMath::Max(1.0, P.WidthM * PxPerM * 0.6)) : 1.0f;
			FVector2D Prev = ToScreen(P.LonLat[0].Y, P.LonLat[0].X);
			double Longest = 0;
			FVector2D LabelAt = FVector2D::ZeroVector;
			for (int32 K = 1; K < P.LonLat.Num(); ++K)
			{
				const FVector2D Cur = ToScreen(P.LonLat[K].Y, P.LonLat[K].X);
				ClippedLine(Prev, Cur, Box.ExpandBy(-Thick / 2), Col, Thick);
				if (FVector2D::DistSquared(Prev, Cur) > Longest)
				{
					Longest = FVector2D::DistSquared(Prev, Cur);
					LabelAt = (Prev + Cur) / 2;
				}
				Prev = Cur;
			}
			// Taxiway names on the ground, on each named way's longest segment.
			if (bGround && bTaxiway && !P.Ref.IsEmpty() && Longest > FMath::Square(40 * S) && Inside(LabelAt))
			{
				Text(P.Ref, FLinearColor(1.0f, 0.9f, 0.4f), LabelAt.X, LabelAt.Y - 7 * S, Tiny, true);
			}
		}
		for (const FRunway& R : A->Runways)
		{
			const FVector2D P0 = ToScreen(R.Ends[0].Lat, R.Ends[0].Lon), P1 = ToScreen(R.Ends[1].Lat, R.Ends[1].Lon);
			// Clipped to a box shrunk by half the width, so the thick line stays inside the frame.
			const double RwyPx = FMath::Max(3.0, R.WidthM * PxPerM);
			ClippedLine(P0, P1, Box.ExpandBy(-RwyPx / 2), Rwy, float(RwyPx));
			for (int32 E = 0; E < 2; ++E)
			{
				// The runway number just beyond its threshold, outside the pavement. WPT adds the
				// runway ends' waypoints (RW28R) in the air, the terminal fixes the FMC knows here.
				const FVector2D At = E == 0 ? P0 : P1, Away = ((E == 0 ? P0 : P1) - (E == 0 ? P1 : P0)).GetSafeNormal();
				const FVector2D L = At + Away * 12 * S;
				if (Inside(L) && (bGround || O.bWpt))
				{
					Text(bGround ? R.Ends[E].Ident : TEXT("RW") + R.Ends[E].Ident, bGround ? White : FLinearColor(0.3f, 0.85f, 1.0f), L.X, L.Y - 7 * S, bGround ? Small : Tiny, true);
				}
			}
		}
		if (bGround)
		{
			for (const FStand& Sd : Plane->ShowsMapTaxiways() ? A->Stands : TArray<FStand>())
			{
				const FVector2D P = ToScreen(Sd.Lat, Sd.Lon);
				if (Inside(P))
				{
					const FVector2D Lo = P - FVector2D(2, 2) * S, Hi = P + FVector2D(2, 2) * S;
					const FLinearColor Dot(0.4f, 0.8f, 1.0f);
					DrawLine(Lo.X, Lo.Y, Hi.X, Lo.Y, Dot, 1.0f);
					DrawLine(Hi.X, Lo.Y, Hi.X, Hi.Y, Dot, 1.0f);
					DrawLine(Hi.X, Hi.Y, Lo.X, Hi.Y, Dot, 1.0f);
					DrawLine(Lo.X, Hi.Y, Lo.X, Lo.Y, Dot, 1.0f);
					if (PxPerM * 1000.0 > 250 * S)
					{
						Text(Sd.Name(), FLinearColor(0.5f, 0.8f, 1.0f, 0.8f), P.X, P.Y + 3 * S, Tiny, true);
					}
				}
			}
		}
		else
		{
			const FVector2D P = ToScreen(A->Lat, A->Lon);
			if (Inside(P))
			{
				Text(A->Icao, FLinearColor(0.6f, 0.9f, 1.0f), P.X + 8 * S, P.Y - 16 * S, Small);
			}
		}
	}

	// The taxi route in green, with where it leads along the bottom.
	const TArray<FVector2D>& TaxiPath = Plane->GetTaxiPath();
	for (int32 K = 1; bGround && !bRose && K < TaxiPath.Num(); ++K)
	{
		ClippedLine(ToScreen(TaxiPath[K - 1].Y, TaxiPath[K - 1].X), ToScreen(TaxiPath[K].Y, TaxiPath[K].X), Box.ExpandBy(-2 * S), FLinearColor(0.2f, 1.0f, 0.45f), float(FMath::Max(4.0, 6.0 * S)));   // as wide as a taxiway on the cockpit screen too
	}
	if (!Plane->GetTaxiText().IsEmpty() && !bRose)
	{
		Text(TEXT("TAXI ") + Plane->GetTaxiText(), FLinearColor(0.2f, 1.0f, 0.45f), Box.GetCenter().X, Box.Max.Y - 20 * S, Small, true);
	}

	// Navaids at the longer ranges with STA: VORs as hexagons, NDBs as small circles of dots, with their idents.
	if (!bGround && !bRose && O.bSta)
	{
		const FLinearColor NavCol(0.45f, 0.85f, 0.7f);
		for (const FNavaid* N : FNavaidDatabase::Get().Near(Lat0, Lon0, RangeM * 1.5))
		{
			const FVector2D P = ToScreen(N->Lat, N->Lon);
			if (!Inside(P))
			{
				continue;
			}
			const int32 Sides = N->IsVor() ? 6 : 8;
			const double Rad = (N->IsVor() ? 6.0 : 4.0) * S;
			for (int32 K = 0; K < Sides; ++K)
			{
				const double A0 = K * 2.0 * UE_DOUBLE_PI / Sides, A1 = (K + 1) * 2.0 * UE_DOUBLE_PI / Sides;
				const FVector2D P0 = P + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Rad;
				if (N->IsVor())
				{
					ClippedLine(P0, P + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Rad, Box, NavCol, 1.5f);
				}
				else
				{
					ClippedLine(P0, P0 + FVector2D(1, 1), Box, NavCol, 2.0f);
				}
			}
			if (!Plane->GetRoute().ContainsByPredicate([&](const FWaypoint& W) { return W.Name == N->Ident; }))
			{
				Text(N->Ident, NavCol, P.X + 8 * S, P.Y + 2 * S, Tiny);
			}
		}
	}

	// The route in magenta: from the aircraft to the active waypoint, then on to the last.
	// Each pilot's map takes the route from their own side's FMC, or the other with FMC SEL
	// pushed; an FMC whose AC bus is dead sends none.
	static const TArray<FWaypoint> NoRoute;
	bool bFmcPowered = true;
	if (const FAircraftSystems* Sys = Side >= 0 ? Plane->GetSystems() : nullptr)
	{
		const bool bOther = Plane->GetCockpitPositionOn(Side ? TEXT("FIRST OFFICER PANEL") : TEXT("CAPTAIN PANEL"), TEXT("FMC SEL")) == 1;
		// NAV SOURCE at ALTN takes the route from the CDU's own navigation, which runs off DC.
		const bool bCdu = Plane->GetCockpitPositionOn(Side ? TEXT("FIRST OFFICER PANEL") : TEXT("CAPTAIN PANEL"), TEXT("NAV SOURCE")) == 1 && Sys->bDc;
		bFmcPowered = Sys->bAcBus[bOther ? 1 - Side : Side] || bCdu;
	}
	const TArray<FWaypoint>& Route = bFmcPowered ? Plane->GetRoute() : NoRoute;
	const FAutopilot& AP = Plane->GetAutopilot();
	// VNAV's top of descent, along the route.
	if (!bRose && AP.bVnav && Plane->GetTopOfDescentM() > 0 && Route.IsValidIndex(Plane->GetActiveWaypoint()))
	{
		double Left = Plane->GetTopOfDescentM();
		double FromLat = St.Latitude, FromLon = St.Longitude, Brg;
		for (int32 K = Plane->GetActiveWaypoint(); K < Route.Num(); ++K)
		{
			const double Leg = AAircraftPawn::GreatCircle(FromLat, FromLon, Route[K].Lat, Route[K].Lon, Brg);
			if (Left <= Leg)
			{
				const double F = Leg > 0 ? Left / Leg : 0.0;
				const FVector2D P = ToScreen(FMath::Lerp(FromLat, Route[K].Lat, F), FMath::Lerp(FromLon, Route[K].Lon, F));
				if (Inside(P))
				{
					ClippedLine(P + FVector2D(-5, -5) * S, P + FVector2D(5, 5) * S, Box, FLinearColor(0.3f, 1.0f, 0.4f), 2.0f);
					ClippedLine(P + FVector2D(-5, 5) * S, P + FVector2D(5, -5) * S, Box, FLinearColor(0.3f, 1.0f, 0.4f), 2.0f);
					Text(TEXT("T/D"), FLinearColor(0.3f, 1.0f, 0.4f), P.X + 8 * S, P.Y - 7 * S, Tiny);
				}
				break;
			}
			Left -= Leg;
			FromLat = Route[K].Lat;
			FromLon = Route[K].Lon;
		}
	}
	const FLinearColor RouteCol(1.0f, 0.35f, 1.0f);
	// DATA adds each waypoint's altitude and its time over the waypoint at the present ground speed.
	double AlongM = 0, PrevLat = St.Latitude, PrevLon = St.Longitude;
	const FDateTime Utc = FDateTime::UtcNow();
	for (int32 K = 0; K < Route.Num() && !bRose; ++K)
	{
		const FVector2D P = ToScreen(Route[K].Lat, Route[K].Lon);
		if (K + 1 < Route.Num())
		{
			ClippedLine(P, ToScreen(Route[K + 1].Lat, Route[K + 1].Lon), Box, K + 1 == Plane->GetActiveWaypoint() && AP.bLnav ? RouteCol : RouteCol * 0.6f, 2.0f);
		}
		if (K >= Plane->GetActiveWaypoint())
		{
			double Brg;
			AlongM += AAircraftPawn::GreatCircle(PrevLat, PrevLon, Route[K].Lat, Route[K].Lon, Brg);
			PrevLat = Route[K].Lat;
			PrevLon = Route[K].Lon;
		}
		if (Inside(P))
		{
			ClippedLine(P + FVector2D(0, -6) * S, P + FVector2D(6, 0) * S, Box, RouteCol, 2.0f);
			ClippedLine(P + FVector2D(6, 0) * S, P + FVector2D(0, 6) * S, Box, RouteCol, 2.0f);
			ClippedLine(P + FVector2D(0, 6) * S, P + FVector2D(-6, 0) * S, Box, RouteCol, 2.0f);
			ClippedLine(P + FVector2D(-6, 0) * S, P + FVector2D(0, -6) * S, Box, RouteCol, 2.0f);
			Text(Route[K].Name, RouteCol, P.X + 9 * S, P.Y - 7 * S, Tiny);
			if (Route[K].bHold && K >= Plane->GetActiveWaypoint())
			{
				// The holding pattern: a racetrack on the outbound side of the fix, right turns.
				double InCrs = 0;
				if (Route.IsValidIndex(K - 1))
				{
					AAircraftPawn::GreatCircle(Route[K - 1].Lat, Route[K - 1].Lon, Route[K].Lat, Route[K].Lon, InCrs);
				}
				const double LegM = 4.0 * 1852.0, R = 1.5 * 1852.0;
				auto Off = [&](double AlongM, double RightM)
				{
					const double C = FMath::DegreesToRadians(InCrs);
					const double N = -AlongM * FMath::Cos(C) + RightM * FMath::Cos(C + HALF_PI);
					const double E = -AlongM * FMath::Sin(C) + RightM * FMath::Sin(C + HALF_PI);
					return ToScreen(Route[K].Lat + N / 111320.0, Route[K].Lon + E / (111320.0 * FMath::Max(0.1, FMath::Cos(FMath::DegreesToRadians(Route[K].Lat)))));
				};
				FVector2D Last = Off(0, 0);
				for (int32 J = 1; J <= 40; ++J)
				{
					// 0-10 the inbound leg back to the fix reversed, 10-20 the far turn, 20-30 outbound, 30-40 the near turn.
					FVector2D Pt;
					if (J <= 10) Pt = Off(LegM * J / 10.0, 0);
					else if (J <= 20) { const double A = PI * (J - 10) / 10.0; Pt = Off(LegM + R * FMath::Sin(A), R - R * FMath::Cos(A)); }
					else if (J <= 30) Pt = Off(LegM * (1.0 - (J - 20) / 10.0), 2.0 * R);
					else { const double A = PI * (J - 30) / 10.0; Pt = Off(-R * FMath::Sin(A), R + R * FMath::Cos(A)); }
					ClippedLine(Last, Pt, Box, RouteCol, 1.5f);
					Last = Pt;
				}
			}
			if (O.bData && K >= Plane->GetActiveWaypoint())
			{
				FString Data = AAircraftPawn::ConstraintText(Route[K]);
				Data = Data.IsEmpty() ? FString(TEXT("-----")) : Data;
				if (St.GroundSpeedKts > 30.0)
				{
					const FDateTime Over = Utc + FTimespan::FromSeconds(AlongM / (St.GroundSpeedKts * 0.514444));
					Data += FString::Printf(TEXT(" %02d%02dZ"), Over.GetHour(), Over.GetMinute());
				}
				Text(Data, White, P.X + 9 * S, P.Y + 4 * S, Tiny);
			}
		}
	}

	// POS: the radials from the two nearest VORs to the aircraft, in green.
	const TArray<const FNavaid*> Vors = NearestNavaids(St.Latitude, St.Longitude, true, 2);
	if (O.bPos && !bRose)
	{
		for (const FNavaid* V : Vors)
		{
			double Brg;
			AAircraftPawn::GreatCircle(V->Lat, V->Lon, St.Latitude, St.Longitude, Brg);
			ClippedLine(ToScreen(V->Lat, V->Lon), AcAt, Box, FLinearColor(0.2f, 0.95f, 0.35f, 0.7f), 1.0f);
			const FVector2D L = ToScreen(V->Lat, V->Lon);
			if (Inside(L))
			{
				Text(FString::Printf(TEXT("%s R-%03.0f"), *V->Ident, FMath::Fmod(Brg + 360.0, 360.0)), Green, L.X + 8 * S, L.Y + 10 * S, Tiny);
			}
		}
	}

	// TCAS traffic (with the transponder at TA ONLY or TA/RA): cyan arrows, with the callsign and
	// the height in hundreds of feet when airborne.
	if (O.bTcas)
	{
		for (const FTrafficInfo& T : Plane->GetAllTraffic())
		{
			// Cyan for other traffic, amber for a traffic advisory, red for a resolution advisory.
			const int32 Level = Plane->GetTcasLevel(T.Callsign);
			const FLinearColor Col = Level == 2 ? FLinearColor(1.0f, 0.15f, 0.1f) : Level == 1 ? FLinearColor(1.0f, 0.7f, 0.1f) : FLinearColor(0.3f, 0.9f, 1.0f);
			const FVector2D P = ToScreen(T.Lat, T.Lon);
			if (!Inside(P))
			{
				continue;
			}
			const double A = FMath::DegreesToRadians(T.HeadingDeg - HdgDeg);
			const FVector2D F(FMath::Sin(A), -FMath::Cos(A)), R(-F.Y, F.X);
			ClippedLine(P + F * 8 * S, P - F * 6 * S + R * 5 * S, Box, Col, 2.0f);
			ClippedLine(P + F * 8 * S, P - F * 6 * S - R * 5 * S, Box, Col, 2.0f);
			const FString Label = T.bOnGround ? T.Callsign : FString::Printf(TEXT("%s %03.0f"), *T.Callsign, T.AltitudeFt / 100.0);
			Text(Label, Col, P.X + 9 * S, P.Y - 6 * S, Tiny);
		}
	}
	// The aircraft: pointing up, or along its heading on the north-up plan.
	{
		const double A = FMath::DegreesToRadians(St.LocalEulerAngles.Yaw - HdgDeg);
		const FVector2D F(FMath::Sin(A), -FMath::Cos(A)), R(-F.Y, F.X);
		const FLinearColor Me1(1, 1, 1);
		ClippedLine(AcAt + F * 12 * S, AcAt - F * 12 * S, Box, Me1, 2.0f);
		ClippedLine(AcAt - R * 10 * S, AcAt + R * 10 * S, Box, Me1, 2.0f);
		ClippedLine(AcAt - F * 10 * S - R * 5 * S, AcAt - F * 10 * S + R * 5 * S, Box, Me1, 2.0f);
	}
	// Heading (or N on the plan) and range along the top.
	const FString HdgText = bPlan ? FString(TEXT("N")) : FString::Printf(TEXT("%03.0f"), Plane->ToRef(St.LocalEulerAngles.Yaw));
	Text(HdgText + (O.bTrue ? TEXT(" TRU") : TEXT("")), White, Box.GetCenter().X, Box.Min.Y + 4 * S, Small, true);
	Text(FString(RangeNames[RangeIx]) + (Plane->GetMapRange() == 0 ? TEXT(" AUTO") : TEXT("")), FLinearColor(1, 1, 1, 0.7f), Box.Min.X + 8 * S, Box.Min.Y + 4 * S, Tiny);
	// A range ring at half the distance to the top.
	const double Ring = (Me.Y - Box.Min.Y) / 2;
	for (int32 K = 0; K < 48; ++K)
	{
		const double A0 = K * UE_TWO_PI / 48, A1 = (K + 1) * UE_TWO_PI / 48;
		if (K % 2 == 0)
		{
			ClippedLine(Me + FVector2D(FMath::Sin(A0), -FMath::Cos(A0)) * Ring, Me + FVector2D(FMath::Sin(A1), -FMath::Cos(A1)) * Ring, Box, FLinearColor(1, 1, 1, 0.3f), 1.0f);
		}
	}
	if (Side >= 0)
	{
		DrawNdOverlay(Plane, O, Side, Box, AcAt, Ring * 2.0, HdgDeg);
	}
	if (Plane->IsVsdShown() && O.Mode == TEXT("MAP") && !O.bCtr && !bBig && !bGround)
	{
		DrawVsd(Plane, Side, Box, RangeM);
	}
}

void AFlightSimHUD::DrawVsd(const AAircraftPawn* Plane, int32 Side, const FBox2D& Box, double RangeM)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	const FAutopilot& AP = Plane->GetAutopilot();
	// The bottom quarter of the map (behind the aircraft symbol) becomes the side view: distance
	// along the track to the right, altitude up, the aircraft at the left edge.
	const FBox2D V(FVector2D(Box.Min.X + 2 * S, Box.Max.Y - Box.GetSize().Y * 0.23), FVector2D(Box.Max.X - 2 * S, Box.Max.Y - 2 * S));
	DrawRect(FLinearColor(0.01f, 0.015f, 0.03f, 0.94f), V.Min.X, V.Min.Y, V.GetSize().X, V.GetSize().Y);
	const double X0 = V.Min.X + 34 * S, X1 = V.Max.X - 6 * S;
	const double AltFt = Plane->GetIndicatedAltFt();
	// The track over the ground (the heading with the drift), for the ground profile.
	const FVector& Vel = St.VelocityNEDfps;
	const double TrackDeg = Vel.Size2D() > 30.0 ? FMath::RadiansToDegrees(FMath::Atan2(Vel.Y, Vel.X)) : St.LocalEulerAngles.Yaw;
	constexpr int32 N = 48;
	FVsdCache& C = VsdCache[FMath::Clamp(Side, 0, 1)];
	const double Now = GetWorld()->GetRealTimeSeconds();
	if ((Now - C.Time > 1.0 || C.RangeM != RangeM) && Plane->FDM->FallbackGroundHeight)
	{
		C.Time = Now;
		C.RangeM = RangeM;
		C.GroundFt.SetNum(N + 1);
		const double Tr = FMath::DegreesToRadians(TrackDeg);
		for (int32 K = 0; K <= N; ++K)
		{
			const double D = RangeM * K / N;
			const double Lat = St.Latitude + D * FMath::Cos(Tr) / 110540.0;
			const double Lon = St.Longitude + D * FMath::Sin(Tr) / (111320.0 * FMath::Max(0.1, FMath::Cos(FMath::DegreesToRadians(St.Latitude))));
			C.GroundFt[K] = (Plane->FDM->FallbackGroundHeight(Lat, Lon) - FGeoid::Height(Lat, Lon)) * 3.28084;
		}
	}
	// The height scale: wide enough for a 3 degree path over the range, at least 3,000 ft, with the
	// aircraft a little above the middle and the ground in view.
	const double SpanFt = FMath::Clamp(RangeM / 1852.0 * 400.0, 3000.0, 24000.0);
	double Low = AltFt - SpanFt * 0.6;
	for (double G : C.GroundFt)
	{
		Low = FMath::Min(Low, G - 300.0);
	}
	Low = FMath::Max(Low, AltFt - SpanFt);
	const double High = Low + SpanFt;
	auto Y = [&](double Ft) { return V.Max.Y - (Ft - Low) / (High - Low) * V.GetSize().Y; };
	auto X = [&](double M) { return X0 + M / RangeM * (X1 - X0); };
	// The ground: brown columns, amber where it comes within 500 ft of the aircraft's height.
	for (int32 K = 0; K < C.GroundFt.Num() - 1; ++K)
	{
		const double G = FMath::Max(C.GroundFt[K], C.GroundFt[K + 1]);
		const double Xa = X(RangeM * K / N), Xb = X(RangeM * (K + 1) / N);
		const double Top = FMath::Clamp(Y(G), V.Min.Y, V.Max.Y);
		const FLinearColor Soil = G > AltFt - 500.0 ? FLinearColor(0.75f, 0.5f, 0.05f, 0.9f) : FLinearColor(0.38f, 0.25f, 0.12f, 0.9f);
		DrawRect(Soil, Xa, Top, Xb - Xa + 0.5, V.Max.Y - Top);
	}
	// Altitude marks on the left: the scale in thousands.
	UFont* Tiny = GEngine->GetTinyFont();
	const double Step = SpanFt > 12000.0 ? 5000.0 : SpanFt > 6000.0 ? 2000.0 : 1000.0;
	for (double Ft = FMath::CeilToDouble(Low / Step) * Step; Ft < High; Ft += Step)
	{
		ClippedLine(FVector2D(X0 - 6 * S, Y(Ft)), FVector2D(X0, Y(Ft)), V, FLinearColor(1, 1, 1, 0.7f), 1.0f);
		Text(FString::Printf(TEXT("%.0f"), Ft / 100.0), FLinearColor(1, 1, 1, 0.7f), V.Min.X + 3 * S, Y(Ft) - 5 * S, Tiny);
	}
	// Distance ticks at a quarter, a half and three quarters of the range.
	for (int32 K = 1; K < 4; ++K)
	{
		ClippedLine(FVector2D(X(RangeM * K / 4), V.Max.Y - 5 * S), FVector2D(X(RangeM * K / 4), V.Max.Y), V, FLinearColor(1, 1, 1, 0.5f), 1.0f);
	}
	// The selected altitude: a dashed magenta line.
	const FLinearColor Pink(1.0f, 0.3f, 1.0f);
	if (AP.bOn && AP.AltitudeFt > Low && AP.AltitudeFt < High)
	{
		for (double Xd = X0; Xd < X1; Xd += 12 * S)
		{
			ClippedLine(FVector2D(Xd, Y(AP.AltitudeFt)), FVector2D(FMath::Min(Xd + 7 * S, X1), Y(AP.AltitudeFt)), V, Pink, 1.5f);
		}
	}
	// The route's altitude constraints ahead, where they fall along the track.
	const TArray<FWaypoint>& Route = Plane->GetRoute();
	double Along = 0, PLat = St.Latitude, PLon = St.Longitude;
	for (int32 K = FMath::Max(0, Plane->GetActiveWaypoint()); K < Route.Num() && Along < RangeM; ++K)
	{
		double Brg;
		Along += AAircraftPawn::GreatCircle(PLat, PLon, Route[K].Lat, Route[K].Lon, Brg);
		PLat = Route[K].Lat;
		PLon = Route[K].Lon;
		if (Along > RangeM || Route[K].AltitudeFt < 0)
		{
			continue;
		}
		const FVector2D P(X(Along), Y(Route[K].AltitudeFt));
		const FLinearColor Col = K == Plane->GetActiveWaypoint() ? Pink : FLinearColor::White;
		ClippedLine(P + FVector2D(-5, 0) * S, P + FVector2D(5, 0) * S, V, Col, 1.5f);
		if (Route[K].AltKind != 'A')
		{
			ClippedLine(P + FVector2D(-5, -5) * S, P + FVector2D(5, -5) * S, V, Col, 1.0f);   // a bar above: not higher
		}
		if (Route[K].AltKind != 'B')
		{
			ClippedLine(P + FVector2D(-5, 5) * S, P + FVector2D(5, 5) * S, V, Col, 1.0f);     // a bar below: not lower
		}
		Text(Route[K].Name, Col, P.X + 7 * S, P.Y - 12 * S, Tiny);
	}
	// The final approach path: 3 degrees up from the runway threshold, when it is ahead.
	const FApproachRunway& Ap = Plane->GetApproachRunway();
	if (Ap.bValid)
	{
		const FVector ToThr = Ap.Threshold - Plane->GetActorLocation();
		const double ThrM = FVector::DotProduct(ToThr, Plane->GetActorForwardVector().GetSafeNormal2D()) / 100.0;
		if (ThrM > 0 && ThrM < RangeM * 1.2)
		{
			// The threshold's height: the aircraft's less its height above the threshold's plane.
			const double FieldFt = AltFt - (Plane->GetActorLocation() - Ap.Threshold).Dot(Ap.Up) / 30.48;
			const double Out = FMath::Min(ThrM, 10.0 * 1852.0);   // tan 3 degrees is 0.0524
			ClippedLine(FVector2D(X(ThrM), Y(FieldFt)), FVector2D(X(ThrM - Out), Y(FieldFt + Out * 0.0524 * 3.28084)), V, Pink, 1.5f);
		}
	}
	// The aircraft, and the flight path vector: where it goes at its present climb or descent.
	const double Gs = FMath::Max(St.GroundSpeedKts * 0.514444, 1.0);
	const double FpaFt = St.AltitudeRateFtps / (Gs * 3.28084) * RangeM * 3.28084;   // feet gained over the range
	ClippedLine(FVector2D(X0, Y(AltFt)), FVector2D(X1, Y(AltFt + FpaFt)), V, FLinearColor::White, 1.0f);
	const FVector2D A(X0, Y(AltFt));
	ClippedLine(A, A + FVector2D(-9, -5) * S, V, FLinearColor::White, 2.0f);
	ClippedLine(A, A + FVector2D(-9, 5) * S, V, FLinearColor::White, 2.0f);
	ClippedLine(A + FVector2D(-9, -5) * S, A + FVector2D(-9, 5) * S, V, FLinearColor::White, 2.0f);
}

void AFlightSimHUD::DrawIls(const AAircraftPawn* Plane, const FBox2D& Att)
{
	double Loc, Gs;
	if (!Plane->GetIlsDeviation(Loc, Gs))
	{
		return;
	}
	// Five dots each way's scale (two either side of the centre); the diamond shows where the beam
	// is, so it sits left when the aircraft is right of the localizer and low when above the slope.
	const FVector2D Bottom(Att.GetCenter().X, Att.Max.Y - 16 * S), Right(Att.Max.X - 16 * S, Att.GetCenter().Y);
	const double Dot = 30 * S;
	for (int32 K = -2; K <= 2; ++K)
	{
		if (K != 0)
		{
			DrawRect(White, Bottom.X + K * Dot - 2 * S, Bottom.Y - 2 * S, 4 * S, 4 * S);
			DrawRect(White, Right.X - 2 * S, Right.Y + K * Dot - 2 * S, 4 * S, 4 * S);
		}
	}
	DrawLine(Bottom.X, Bottom.Y - 8 * S, Bottom.X, Bottom.Y + 8 * S, White, 1.5f * S);
	DrawLine(Right.X - 8 * S, Right.Y, Right.X + 8 * S, Right.Y, White, 1.5f * S);
	auto Diamond = [&](const FVector2D& C)
	{
		const double R = 7 * S;
		DrawLine(C.X - R, C.Y, C.X, C.Y - R, Magenta, 2.5f * S);
		DrawLine(C.X, C.Y - R, C.X + R, C.Y, Magenta, 2.5f * S);
		DrawLine(C.X + R, C.Y, C.X, C.Y + R, Magenta, 2.5f * S);
		DrawLine(C.X, C.Y + R, C.X - R, C.Y, Magenta, 2.5f * S);
	};
	Diamond(Bottom + FVector2D(-FMath::Clamp(Loc, -2.5, 2.5) * Dot, 0));
	Diamond(Right + FVector2D(0, FMath::Clamp(Gs, -2.5, 2.5) * Dot));
	Text(Plane->GetApproachRunway().Name, Magenta, Att.Min.X + 8 * S, Att.Min.Y + 6 * S, GEngine->GetSmallFont());
}

void AFlightSimHUD::DrawAttitude(const AAircraftPawn* Plane, const FBox2D& Box)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	const double Pitch = St.LocalEulerAngles.Pitch, Roll = FMath::DegreesToRadians(St.LocalEulerAngles.Roll);
	const FVector2D C = Box.GetCenter();
	const double PxPerDeg = 7.0 * S;
	// Screen y grows downward. In a right bank the horizon's right end rises, so a point (x, y)
	// relative to the aircraft symbol turns to (x cos r + y sin r, -x sin r + y cos r).
	auto Place = [&](double X, double Y)
	{
		return C + FVector2D(X * FMath::Cos(Roll) + Y * FMath::Sin(Roll), -X * FMath::Sin(Roll) + Y * FMath::Cos(Roll));
	};
	Frame(Box, Panel);
	// Sky and ground, one horizontal strip at a time: each strip splits where it crosses the tilted
	// horizon, sky on the side the world's "up" points to.
	const FVector2D Up(-FMath::Sin(Roll), -FMath::Cos(Roll)); // screen direction of the sky
	const FVector2D H = Place(0, Pitch * PxPerDeg);           // a point on the horizon
	const int32 Strips = 80;
	const double Hh = Box.GetSize().Y / Strips;
	for (int32 i = 0; i < Strips; ++i)
	{
		const double Y = Box.Min.Y + (i + 0.5) * Hh;
		double Split; // x where this strip crosses the horizon
		if (FMath::Abs(Up.X) < 1e-6)
		{
			Split = (Y - H.Y) * Up.Y > 0 ? Box.Max.X : Box.Min.X; // wings level: the whole strip is sky or ground
		}
		else
		{
			Split = FMath::Clamp(H.X - (Y - H.Y) * Up.Y / Up.X, Box.Min.X, Box.Max.X);
		}
		// Left of the split is sky when "up" points left.
		const bool bLeftSky = FMath::Abs(Up.X) < 1e-6 ? true : Up.X < 0;
		const double Top = Box.Min.Y + i * Hh;
		DrawRect(bLeftSky ? Sky : Ground, Box.Min.X, Top, Split - Box.Min.X, Hh);
		DrawRect(bLeftSky ? Ground : Sky, Split, Top, Box.Max.X - Split, Hh);
	}
	ClippedLine(Place(-400 * S, Pitch * PxPerDeg), Place(400 * S, Pitch * PxPerDeg), Box, White, 2.0f * S);
	// Pitch ladder every 2.5 degrees, labelled every 10.
	for (int32 Tenths = -900; Tenths <= 900; Tenths += 25)
	{
		const double P = Tenths / 10.0;
		if (Tenths == 0 || FMath::Abs(P - Pitch) > 20.0)
		{
			continue;
		}
		const double Y = (Pitch - P) * PxPerDeg;
		const double Half = (Tenths % 100 == 0 ? 50.0 : Tenths % 50 == 0 ? 28.0 : 12.0) * S;
		ClippedLine(Place(-Half, Y), Place(Half, Y), Box, White, 1.5f * S);
		if (Tenths % 100 == 0)
		{
			const FVector2D L = Place(-Half - 22 * S, Y), R = Place(Half + 22 * S, Y);
			for (const FVector2D& T : {L, R})
			{
				if (Box.ExpandBy(-10 * S).IsInside(T))
				{
					Text(FString::Printf(TEXT("%d"), FMath::Abs(Tenths / 10)), White, T.X, T.Y - 8 * S, GEngine->GetSmallFont(), true);
				}
			}
		}
	}
	// Bank scale along the top: ticks at 10, 20, 30, 45 and 60 degrees, and a pointer that turns
	// with the aircraft.
	const double Rad = 125.0 * S;
	for (double A : {-60.0, -45.0, -30.0, -20.0, -10.0, 0.0, 10.0, 20.0, 30.0, 45.0, 60.0})
	{
		const double R = FMath::DegreesToRadians(A);
		const FVector2D Dir(FMath::Sin(R), -FMath::Cos(R));
		const double Len = (FMath::Abs(A) == 30.0 || A == 0.0 ? 14.0 : 8.0) * S;
		DrawLine(C.X + Dir.X * Rad, C.Y + Dir.Y * Rad, C.X + Dir.X * (Rad + Len), C.Y + Dir.Y * (Rad + Len), White, 1.5f * S);
	}
	{
		const FVector2D Dir(-FMath::Sin(Roll), -FMath::Cos(Roll));
		const FVector2D Side(Dir.Y, -Dir.X);
		const FVector2D Tip = C + Dir * (Rad - 2 * S);
		const FVector2D A = Tip - Dir * 12 * S + Side * 7 * S, B = Tip - Dir * 12 * S - Side * 7 * S;
		const FLinearColor Ptr = FMath::Abs(St.LocalEulerAngles.Roll) > 35.0 ? Amber : White;
		DrawLine(Tip.X, Tip.Y, A.X, A.Y, Ptr, 2.0f * S);
		DrawLine(Tip.X, Tip.Y, B.X, B.Y, Ptr, 2.0f * S);
		DrawLine(A.X, A.Y, B.X, B.Y, Ptr, 2.0f * S);
	}
	// Fixed aircraft symbol.
	const FLinearColor Y(1.0f, 0.85f, 0.1f);
	DrawLine(C.X - 70 * S, C.Y, C.X - 25 * S, C.Y, Y, 4.0f * S);
	DrawLine(C.X - 25 * S, C.Y, C.X - 25 * S, C.Y + 10 * S, Y, 4.0f * S);
	DrawLine(C.X + 25 * S, C.Y, C.X + 70 * S, C.Y, Y, 4.0f * S);
	DrawLine(C.X + 25 * S, C.Y, C.X + 25 * S, C.Y + 10 * S, Y, 4.0f * S);
	DrawRect(Y, C.X - 3 * S, C.Y - 3 * S, 6 * S, 6 * S);
	if (St.StallWarning > 0.5)
	{
		Text(TEXT("STALL"), FLinearColor::Red, C.X, Box.Min.Y + 40 * S, GEngine->GetLargeFont(), true);
	}
}

void AFlightSimHUD::DrawSpeedTape(double Kts, const FBox2D& Box)
{
	Frame(Box, Panel);
	const double PxPerKt = 4.0 * S, CY = Box.GetCenter().Y;
	for (int32 V = FMath::Max(0, int32(Kts / 10) * 10 - 50); V <= Kts + 50; V += 10)
	{
		const double Y = CY - (V - Kts) * PxPerKt;
		ClippedLine(FVector2D(Box.Max.X - 12 * S, Y), FVector2D(Box.Max.X, Y), Box, White, 1.5f * S);
		if (V % 20 == 0 && Y > Box.Min.Y + 8 * S && Y < Box.Max.Y - 8 * S && FMath::Abs(Y - CY) > 22 * S)
		{
			Text(FString::Printf(TEXT("%d"), V), White, Box.Max.X - 18 * S, Y - 8 * S, GEngine->GetSmallFont(), false, true);
		}
	}
	const FBox2D Read(FVector2D(Box.Min.X, CY - 16 * S), FVector2D(Box.Max.X - 4 * S, CY + 16 * S));
	Frame(Read, FLinearColor(0, 0, 0, 0.9f));
	Text(FString::Printf(TEXT("%.0f"), Kts), White, Read.Max.X - 8 * S, CY - 12 * S, GEngine->GetMediumFont(), false, true);
	Text(TEXT("KT"), White, Box.GetCenter().X, Box.Min.Y - 22 * S, GEngine->GetSmallFont(), true);
}

void AFlightSimHUD::DrawAltitudeTape(double Feet, double FeetPerMin, const FBox2D& Box)
{
	Frame(Box, Panel);
	const double PxPerFt = 0.4 * S, CY = Box.GetCenter().Y;
	const int32 Lo = int32(FMath::Floor((Feet - 400) / 100)) * 100;
	for (int32 A = Lo; A <= Feet + 400; A += 100)
	{
		const double Y = CY - (A - Feet) * PxPerFt;
		ClippedLine(FVector2D(Box.Min.X, Y), FVector2D(Box.Min.X + 12 * S, Y), Box, White, 1.5f * S);
		if (A % 500 == 0 && Y > Box.Min.Y + 8 * S && Y < Box.Max.Y - 8 * S && FMath::Abs(Y - CY) > 22 * S)
		{
			Text(FString::Printf(TEXT("%d"), A), White, Box.Min.X + 18 * S, Y - 8 * S, GEngine->GetSmallFont());
		}
	}
	const FBox2D Read(FVector2D(Box.Min.X + 4 * S, CY - 16 * S), FVector2D(Box.Max.X, CY + 16 * S));
	Frame(Read, FLinearColor(0, 0, 0, 0.9f));
	Text(FString::Printf(TEXT("%.0f"), Feet), White, Read.Min.X + 8 * S, CY - 12 * S, GEngine->GetMediumFont());
	Text(TEXT("FT"), White, Box.GetCenter().X, Box.Min.Y - 22 * S, GEngine->GetSmallFont(), true);
	// Vertical speed under the tape and the baro setting (DrawPfd), rounded to 50 fpm like the real display.
	const double VS = FMath::RoundToDouble(FeetPerMin / 50.0) * 50.0;
	Text(FString::Printf(TEXT("V/S %+.0f"), VS), FMath::Abs(VS) > 6000 ? Amber : White, Box.Min.X, Box.Max.Y + 30 * S, GEngine->GetSmallFont());
}

void AFlightSimHUD::DrawHeadingTape(double Deg, const FBox2D& Box)
{
	Frame(Box, Panel);
	const double PxPerDeg = 6.0 * S, CX = Box.GetCenter().X;
	for (int32 H = int32(Deg / 5) * 5 - 30; H <= Deg + 30; H += 5)
	{
		const double X = CX + (H - Deg) * PxPerDeg;
		const bool bTen = (H % 10 + 10) % 10 == 0;
		ClippedLine(FVector2D(X, Box.Min.Y), FVector2D(X, Box.Min.Y + (bTen ? 12 : 7) * S), Box, White, 1.5f * S);
		if (bTen && X > Box.Min.X + 16 * S && X < Box.Max.X - 16 * S && FMath::Abs(X - CX) > 30 * S)
		{
			Text(FString::Printf(TEXT("%02d"), ((H + 360) % 360) / 10), White, X, Box.Min.Y + 16 * S, GEngine->GetSmallFont(), true);
		}
	}
	const FBox2D Read(FVector2D(CX - 28 * S, Box.Min.Y - 30 * S), FVector2D(CX + 28 * S, Box.Min.Y - 2 * S));
	Frame(Read, FLinearColor(0, 0, 0, 0.9f));
	Text(FString::Printf(TEXT("%03.0f"), FMath::Fmod(FMath::RoundToDouble(Deg), 360.0)), White, CX, Read.Min.Y + 3 * S, GEngine->GetMediumFont(), true);
}

void AFlightSimHUD::DrawEnginePanel(const AAircraftPawn* Plane, const FVector2D& O)
{
	const UJSBSimMovementComponent* FDM = Plane->FDM;
	const FBox2D Box(O, O + FVector2D(300, 350) * S);
	Frame(Box, Panel);
	UFont* Small = GEngine->GetSmallFont();
	UFont* Medium = GEngine->GetMediumFont();
	// N1 bars, one per engine.
	Text(Plane->GetType().bPiston ? TEXT("RPM %") : TEXT("N1"), White, O.X + 150 * S, O.Y + 10 * S, Small, true);
	for (int32 i = 0; i < FMath::Min(2, FDM->EngineStates.Num()); ++i)
	{
		const double N1 = Plane->GetEngineN1(i);
		const double X = O.X + (60 + i * 130) * S, Top = O.Y + 34 * S, Hgt = 110 * S;
		DrawRect(FLinearColor(1, 1, 1, 0.15f), X, Top, 50 * S, Hgt);
		const double F = FMath::Clamp(N1 / 110.0, 0.0, 1.0);
		DrawRect(N1 > 100.5 ? Amber : Green, X, Top + Hgt * (1 - F), 50 * S, Hgt * F);
		Text(FString::Printf(TEXT("%.1f"), N1), White, X + 25 * S, Top + Hgt + 6 * S, Medium, true);
		// N2 too where the systems are modelled, since a start is watched on it.
		if (Plane->GetSystems())
		{
			const double N2 = FDM->EngineStates[i].N2;
			Text(FString::Printf(TEXT("N2 %.0f"), N2), N2 < 59.0 ? Amber : FLinearColor(0.75f, 0.85f, 0.95f), X + 25 * S, Top - 18 * S, Small, true);
		}
	}
	// Where the controls sit (they stay where the keys leave them; 5 centres them): a box for the
	// elevator and ailerons and a bar under it for the rudder.
	{
		const FVector2D C(O.X + 150 * S, O.Y + 90 * S);
		const double R = 26 * S;
		DrawRect(FLinearColor(1, 1, 1, 0.08f), C.X - R, C.Y - R, 2 * R, 2 * R);
		DrawLine(C.X - R, C.Y, C.X + R, C.Y, FLinearColor(1, 1, 1, 0.25f), 1.0f);
		DrawLine(C.X, C.Y - R, C.X, C.Y + R, FLinearColor(1, 1, 1, 0.25f), 1.0f);
		const FVector2D P(C.X + Plane->GetAileronCmd() * R, C.Y + Plane->GetElevatorCmd() * R);
		DrawRect(Magenta, P.X - 3 * S, P.Y - 3 * S, 6 * S, 6 * S);
		DrawRect(FLinearColor(1, 1, 1, 0.08f), C.X - R, C.Y + R + 6 * S, 2 * R, 5 * S);
		DrawRect(Magenta, C.X + Plane->GetRudderCmd() * R - 2 * S, C.Y + R + 5 * S, 4 * S, 7 * S);
	}
	double Y = O.Y + 180 * S;
	auto Row = [&](const FString& Label, const FString& Value, const FLinearColor& Color)
	{
		Text(Label, White, O.X + 16 * S, Y, Small);
		Text(Value, Color, O.X + 284 * S, Y, Small, false, true);
		Y += 20 * S;
	};
	Row(TEXT("THRUST LEVERS"), FString::Printf(TEXT("%s%.0f%%"), Plane->AreReversersDeployed() ? TEXT("REV ") : TEXT(""), Plane->GetThrottle() * 100.0),
		Plane->AreReversersDeployed() ? Amber : White);
	const double FlapDeg = FDM->AircraftState.FlapPosition;
	const bool bFlapsMoving = FMath::Abs(FlapDeg - Plane->GetFlapLeverDeg()) > 0.3;
	Row(TEXT("FLAPS"), FString::Printf(TEXT("%.0f  (%.1f)"), Plane->GetFlapLeverDeg(), FlapDeg), bFlapsMoving ? Magenta : Green);
	const double Gear = FDM->Gears.Num() ? FDM->Gears[0].NormalizedPosition : 1.0;
	Row(TEXT("GEAR"), Gear > 0.99 ? TEXT("DOWN") : Gear < 0.01 ? TEXT("UP") : TEXT("IN TRANSIT"), Gear > 0.99 ? Green : Gear < 0.01 ? White : Amber);
	const bool bSb = FDM->Commands.SpeedBrake > 0.5;
	Row(TEXT("SPEEDBRAKE"), bSb ? TEXT("EXTENDED") : Plane->IsSpeedbrakeArmed() && !Plane->IsOnGroundForHud() ? TEXT("ARMED") : TEXT("STOWED"),
		bSb ? Amber : Plane->IsSpeedbrakeArmed() && !Plane->IsOnGroundForHud() ? Green : White);
	Row(TEXT("AUTOBRAKE (Y)"), Plane->IsAutobraking() ? FString(TEXT("BRAKING ")) + AAircraftPawn::AutobrakeName(Plane->GetAutobrake()) : AAircraftPawn::AutobrakeName(Plane->GetAutobrake()),
		Plane->IsAutobraking() ? Amber : Plane->GetAutobrake() > 0 ? Green : White);
	Row(TEXT("PARKING BRAKE"), FDM->Commands.ParkingBrake > 0.5 ? TEXT("SET") : TEXT("OFF"), FDM->Commands.ParkingBrake > 0.5 ? Amber : White);
	if (Plane->IsPushingBack())
	{
		Row(TEXT("PUSHBACK TUG"), TEXT("PUSHING"), Magenta);
	}
}

void AFlightSimHUD::DrawFuelBlock(const AAircraftPawn* Plane, const FVector2D& O, double Width)
{
	UFont* Small = GEngine->GetSmallFont();
	const FLinearColor Cyan(0.45f, 0.85f, 1.0f);
	const bool bNarrow = Width < 200 * S;
	double Y = O.Y;
	auto Row = [&](const FString& Label, const FString& Value, const FLinearColor& Color)
	{
		if (bNarrow)
		{
			// The EICAS column: the label, then the value under it.
			Text(Label, Cyan, O.X, Y, Small);
			Text(Value, Color, O.X + Width, Y + 16 * S, Small, false, true);
			Y += 38 * S;
			return;
		}
		Text(Label, White, O.X, Y, Small);
		Text(Value, Color, O.X + Width, Y, Small, false, true);
		Y += 18 * S;
	};
	const double Fuel = Plane->GetFuelKg();
	const bool bLow = FMath::Min(Plane->GetTankKg(0), Plane->GetTankKg(1)) < 1000.0 && Plane->GetType().MtowKg > 5000;
	const bool bTonnes = Plane->GetType().MtowKg > 5000;
	auto Kg = [&](double V) { return bTonnes ? FString::Printf(TEXT("%.1f"), V / 1000.0) : FString::Printf(TEXT("%.0f"), V); };
	const TCHAR* Unit = bTonnes ? TEXT("T") : TEXT("KG");
	Row(FString::Printf(TEXT("TOTAL FUEL %s"), Unit), Kg(Fuel), bLow ? Amber : Green);
	const int32 Tanks = Plane->FDM->Tanks.Num();
	if (Tanks >= 3)
	{
		Row(TEXT("L  C  R"), FString::Printf(TEXT("%s  %s  %s"), *Kg(Plane->GetTankKg(0)), *Kg(Plane->GetTankKg(2)), *Kg(Plane->GetTankKg(1))), White);
	}
	else if (Tanks == 2)
	{
		Row(TEXT("L  R"), FString::Printf(TEXT("%s  %s"), *Kg(Plane->GetTankKg(0)), *Kg(Plane->GetTankKg(1))), White);
	}
	Row(FString::Printf(TEXT("GROSS WT %s"), Unit), Kg(Plane->GetGrossWeightKg()),
		Plane->GetType().MtowKg > 0 && Plane->GetGrossWeightKg() > Plane->GetType().MtowKg + 1 ? Amber : White);
	const double Ff = Plane->GetFuelFlowKgH();
	if (Plane->IsLoading())
	{
		Row(TEXT("LOADING"), FString::Printf(TEXT("%.0f PAX"), Plane->GetAboardPax()), Magenta);
	}
	else if (Ff > 1.0)
	{
		const double Hours = Fuel / Ff;
		Row(FString::Printf(TEXT("FF %s/H"), Unit), FString::Printf(TEXT("%s  %d:%02d"), *Kg(Ff), int32(Hours), int32(FMath::Fmod(Hours, 1.0) * 60.0)), White);
	}
	else
	{
		Row(TEXT("PAX"), FString::Printf(TEXT("%.0f"), Plane->GetAboardPax()), White);
	}
}

void AFlightSimHUD::ClippedLine(FVector2D A, FVector2D B, const FBox2D& Box, const FLinearColor& Color, float Thickness)
{
	// Liang-Barsky against the box.
	const FVector2D D = B - A;
	double T0 = 0, T1 = 1;
	const double P[4] = {-D.X, D.X, -D.Y, D.Y};
	const double Q[4] = {A.X - Box.Min.X, Box.Max.X - A.X, A.Y - Box.Min.Y, Box.Max.Y - A.Y};
	for (int32 i = 0; i < 4; ++i)
	{
		if (FMath::IsNearlyZero(P[i]))
		{
			if (Q[i] < 0)
			{
				return;
			}
			continue;
		}
		const double T = Q[i] / P[i];
		if (P[i] < 0)
		{
			T0 = FMath::Max(T0, T);
		}
		else
		{
			T1 = FMath::Min(T1, T);
		}
		if (T0 > T1)
		{
			return;
		}
	}
	const FVector2D A2 = A + D * T0, B2 = A + D * T1;
	DrawThick(A2, B2, Color, Thickness);
}

// The canvas draws each box, line and label as its own pass over the whole screen unless the one before
// was of the same kind. The HUD's 174 of them took 5 ms a frame. So they are gathered here, and each
// joins the earliest batch of its kind that has nothing drawn over it since, which keeps what covers what.
AFlightSimHUD::FDrawBatch& AFlightSimHUD::BatchFor(const UFont* Font, const FBox2D& Box)
{
	int32 Found = INDEX_NONE;
	for (int32 K = Batches.Num() - 1; K >= 0; --K)
	{
		const FDrawBatch& B = Batches[K];
		if (B.Font == Font)
		{
			Found = K;
		}
		if (B.Bounds.Intersect(Box) && B.Boxes.ContainsByPredicate([&](const FBox2D& O) { return O.Intersect(Box); }))
		{
			break;
		}
	}
	FDrawBatch& Batch = Found != INDEX_NONE ? Batches[Found] : Batches.AddDefaulted_GetRef();
	Batch.Font = Font;
	Batch.Boxes.Add(Box);
	Batch.Bounds += Box;
	return Batch;
}

void AFlightSimHUD::DrawQuad(const FVector2D (&C)[4], const FLinearColor& Color)
{
	FBox2D Box(ForceInit);
	for (const FVector2D& P : C)
	{
		Box += P;
	}
	FDrawBatch& Batch = BatchFor(nullptr, Box);
	const int32 First = Batch.Tris.AddDefaulted(2);
	FCanvasUVTri* T = &Batch.Tris[First];
	T[0].V0_Pos = C[0]; T[0].V1_Pos = C[1]; T[0].V2_Pos = C[2];
	T[1].V0_Pos = C[0]; T[1].V1_Pos = C[2]; T[1].V2_Pos = C[3];
	T[0].V0_Color = T[0].V1_Color = T[0].V2_Color = T[1].V0_Color = T[1].V1_Color = T[1].V2_Color = Color;
}

void AFlightSimHUD::DrawThick(const FVector2D& A, const FVector2D& B, const FLinearColor& Color, double Thickness)
{
	const FVector2D Dir = (B - A).GetSafeNormal();
	if (!Dir.IsZero())
	{
		const FVector2D Side = FVector2D(-Dir.Y, Dir.X) * (FMath::Max(Thickness, 1.0) * 0.5);
		DrawQuad({ A - Side, A + Side, B + Side, B - Side }, Color);
	}
}

void AFlightSimHUD::DrawLine(double X0, double Y0, double X1, double Y1, const FLinearColor& Color, double Thickness)
{
	// Solid whatever the colour's alpha, as the canvas's own lines are.
	DrawThick(FVector2D(X0, Y0), FVector2D(X1, Y1), Color.CopyWithNewOpacity(1.0f), Thickness);
}

void AFlightSimHUD::DrawRect(const FLinearColor& Color, double X, double Y, double W, double H)
{
	DrawQuad({ FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H) }, Color);
}

void AFlightSimHUD::DrawText(const FString& Str, const FLinearColor& Color, double X, double Y, UFont* Font, float Scale)
{
	float W = 0, H = 0;
	GetTextSize(Str, W, H, Font, Scale);
	BatchFor(Font, FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H))).Texts.Add({ Str, Color, FVector2D(X, Y), Scale });
}

void AFlightSimHUD::FlushDraws()
{
	for (const FDrawBatch& B : Batches)
	{
		if (!B.Tris.IsEmpty())
		{
			FCanvasTriangleItem Item(B.Tris, GWhiteTexture);
			Item.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Item);
		}
		for (const FDrawText& T : B.Texts)
		{
			Super::DrawText(T.Str, T.Color, T.At.X, T.At.Y, const_cast<UFont*>(B.Font), T.Scale);
		}
	}
	static const bool bCount = FParse::Param(FCommandLine::Get(), TEXT("HudBatches"));
	if (bCount && GFrameCounter % 300 < 2)
	{
		UE_LOG(LogTemp, Log, TEXT("HUD: %d batches%s"), Batches.Num(), bDrawingDisplay ? TEXT(" on a cockpit screen") : TEXT(""));
	}
	Batches.Reset();
}

void AFlightSimHUD::Text(const FString& Str, const FLinearColor& Color, double X, double Y, UFont* Font, bool bCentre, bool bRight)
{
	float W = 0, H = 0;
	const float Scale = float(S);
	GetTextSize(Str, W, H, Font, Scale);
	const double Left = bCentre ? X - W / 2 : bRight ? X - W : X;
	DrawText(Str, Color, Left, Y, Font, Scale);
}

void AFlightSimHUD::Frame(const FBox2D& Box, const FLinearColor& Fill)
{
	DrawRect(Fill, Box.Min.X, Box.Min.Y, Box.GetSize().X, Box.GetSize().Y);
	// A faint edge on the see-through panels, so they read as panels over a busy picture.
	if (Fill.A < 0.8f && Box.GetSize().X > 40.0 * S && Box.GetSize().Y > 30.0 * S)
	{
		const FLinearColor Edge(0.6f, 0.75f, 0.9f, 0.22f);
		const FVector2D A = Box.Min, B = Box.Max;
		DrawLine(A.X, A.Y, B.X, A.Y, Edge, 1.0f);
		DrawLine(A.X, B.Y, B.X, B.Y, Edge, 1.0f);
		DrawLine(A.X, A.Y, A.X, B.Y, Edge, 1.0f);
		DrawLine(B.X, A.Y, B.X, B.Y, Edge, 1.0f);
	}
}

FString AFlightSimHUD::PhaseChecklist(const AAircraftPawn* Plane, TArray<TPair<FString, bool>>& Items) const
{
	using FS = FAircraftSystems;
	const FAircraftSystems* Sys = Plane->GetSystems();
	const UJSBSimMovementComponent* FDM = Plane->FDM;
	const bool bJet = !Plane->GetType().bPiston;
	const bool bGearDown = FDM->Commands.GearDown > 0.5, bFlapsUp = Plane->GetFlapDetent() == 0;
	const bool bLanding = Plane->AreLandingLightsOn() || (Sys && (Sys->On(FS::LandingL) || Sys->On(FS::LandingR)));
	const FString Xpdr = Plane->GetCockpitPositionNameOn(TEXT("TRANSPONDER"), TEXT("XPDR MODE"));
	const FString Belts = Plane->GetCockpitPositionNameOn(TEXT(""), TEXT("SEATBELTS"));
	auto Add = [&](const TCHAR* Line, bool bDone) { Items.Add({ Line, bDone }); };
	switch (ChecklistPhase)
	{
	case 0:
		Add(TEXT("PARKING BRAKE SET"), FDM->Commands.ParkingBrake > 0.5);
		if (Sys)
		{
			Add(TEXT("BEACON ON"), Sys->On(FS::Beacon));
			Add(TEXT("FUEL PUMPS ON"), Sys->On(FS::FwdPumpL) && Sys->On(FS::FwdPumpR));
		}
		Add(TEXT("JET BRIDGES CLEAR"), !Plane->IsBridgeDocked(0) && !Plane->IsBridgeDocked(1));
		return TEXT("BEFORE START");
	case 1:
		Add(TEXT("FLAPS SET"), !bFlapsUp || !bJet);
		if (bJet)
		{
			Add(TEXT("AUTOBRAKE RTO"), Plane->GetAutobrake() != 0);
			Add(TEXT("SPEEDBRAKE ARMED"), Plane->IsSpeedbrakeArmed());
		}
		if (!Xpdr.IsEmpty())
		{
			Add(TEXT("TRANSPONDER TA/RA"), Xpdr == TEXT("TA/RA"));
		}
		Add(TEXT("LANDING LIGHTS ON"), bLanding);
		if (Sys)
		{
			Add(TEXT("STROBES ON"), Sys->On(FS::Strobe));
		}
		if (!Belts.IsEmpty())
		{
			Add(TEXT("SEATBELTS ON"), Belts == TEXT("ON"));
		}
		Add(TEXT("PARKING BRAKE RELEASED"), FDM->Commands.ParkingBrake < 0.5);
		return TEXT("BEFORE TAKEOFF");
	case 2:
		Add(TEXT("GEAR UP"), !bGearDown || !bJet);
		Add(TEXT("FLAPS UP"), bFlapsUp);
		if (bJet)
		{
			Add(TEXT("AUTOBRAKE OFF"), Plane->GetAutobrake() == 0);
		}
		return TEXT("AFTER TAKEOFF");
	case 3:
		Add(TEXT("ALTIMETERS SET QNH"), !Plane->IsBaroStd() && !Plane->IsBaroWrong());
		if (bJet)
		{
			Add(TEXT("AUTOBRAKE SET"), Plane->GetAutobrake() != 0);
		}
		Add(TEXT("LANDING LIGHTS ON"), bLanding);
		if (!Belts.IsEmpty())
		{
			Add(TEXT("SEATBELTS ON"), Belts == TEXT("ON"));
		}
		return TEXT("APPROACH");
	case 4:
		Add(TEXT("GEAR DOWN"), bGearDown);
		Add(TEXT("FLAPS LANDING"), Plane->GetFlapLeverFraction() >= (bJet ? 0.83 : 0.66));
		if (bJet)
		{
			Add(TEXT("SPEEDBRAKE ARMED"), Plane->IsSpeedbrakeArmed());
		}
		return TEXT("LANDING");
	case 5:
		Add(TEXT("FLAPS UP"), bFlapsUp);
		if (bJet)
		{
			Add(TEXT("AUTOBRAKE OFF"), Plane->GetAutobrake() == 0);
		}
		if (Sys)
		{
			Add(TEXT("STROBES OFF"), !Sys->On(FS::Strobe));
		}
		if (!Xpdr.IsEmpty())
		{
			Add(TEXT("TRANSPONDER STBY"), Xpdr == TEXT("STBY") || Xpdr == TEXT("XPDR"));
		}
		Add(TEXT("LANDING LIGHTS OFF"), !bLanding);
		return TEXT("AFTER LANDING");
	default:
		return FString();
	}
}

AFlightSimHUD::AFlightSimHUD()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AFlightSimHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (const AAircraftPawn* Plane = Cast<AAircraftPawn>(GetOwningPawn()); Plane && Plane->FDM)
	{
		UpdatePhaseChecklist(Plane);
	}
}

void AFlightSimHUD::UpdatePhaseChecklist(const AAircraftPawn* Plane)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	// The flight model settles over its first frames (an airborne resume reports weight on the
	// wheels at first), so the phase waits 2 s, and on the ground also means under 30 ft.
	if (GetWorld()->GetTimeSeconds() < 2.0)
	{
		return;
	}
	const double Agl = St.AltitudeAGLFt, Fpm = St.AltitudeRateFtps * 60.0;
	const bool bGround = Plane->IsOnGroundForHud() && Agl < 30.0;
	const bool bRunning = Plane->FDM->EngineStates.Num() > 0 && Plane->FDM->EngineStates[0].Running;
	// The phase from the aircraft's state: it only moves forward, apart from a go-around taking
	// the landing list back to after take-off.
	int32 Phase = ChecklistPhase;
	if (bGround)
	{
		bClimbedOut = false;
		Phase = bFlownThisFlight ? (St.GroundSpeedKts < 60.0 ? 5 : Phase) : bRunning ? 1 : (Plane->IsColdDarkStart() ? -1 : 0);
	}
	else
	{
		bFlownThisFlight = true;
		bClimbedOut |= Agl > 2500.0;
		const bool bFinal = bClimbedOut && Agl < 2000.0 && (Plane->GetAutopilot().bApproach || Plane->FDM->Commands.GearDown > 0.5) && Fpm < 200.0 && ChecklistPhase >= 2;
		if (Phase < 2)
		{
			Phase = Agl < 2000.0 && Plane->FDM->Commands.GearDown > 0.5 && Fpm < -300.0 && ChecklistPhase < 1 ? 4 : 2;
		}
		if (bFinal)
		{
			Phase = 4;
		}
		else if (Phase == 4 && Fpm > 1000.0)
		{
			Phase = 2;   // a go-around
		}
		else if (Phase == 2 && bPhaseListDone && ((Agl < 12000.0 && Fpm < -500.0 && Agl > 2500.0) || Plane->GetAutopilot().bApproach))
		{
			Phase = 3;
		}
	}
	if (Phase != ChecklistPhase)
	{
		ChecklistPhase = Phase;
		bPhaseListDone = false;
		PhaseListDoneAt = -1;
	}
	TArray<TPair<FString, bool>> Items;
	const FString Title = PhaseChecklist(Plane, Items);
	if (Title.IsEmpty() || Items.IsEmpty())
	{
		return;
	}
	const bool bAll = !Items.ContainsByPredicate([](const TPair<FString, bool>& I) { return !I.Value; });
	if (bAll && !bPhaseListDone)
	{
		bPhaseListDone = true;
		PhaseListDoneAt = GetWorld()->GetTimeSeconds();
		UE_LOG(LogTemp, Log, TEXT("CHECKLIST %s complete"), *Title);
	}
	else if (!bAll && PhaseListShownFor != ChecklistPhase)
	{
		PhaseListShownFor = ChecklistPhase;
		FString Open;
		for (const TPair<FString, bool>& I : Items)
		{
			if (!I.Value)
			{
				Open += (Open.IsEmpty() ? TEXT("") : TEXT(", ")) + I.Key;
			}
		}
		UE_LOG(LogTemp, Log, TEXT("CHECKLIST %s open items: %s"), *Title, *Open);
	}
}

void AFlightSimHUD::DrawPhaseChecklist(const AAircraftPawn* Plane, bool bStartListShown, bool bMapInCorner)
{
	TArray<TPair<FString, bool>> Items;
	const FString Title = PhaseChecklist(Plane, Items);
	if (Title.IsEmpty() || Items.IsEmpty())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bAll = !Items.ContainsByPredicate([](const TPair<FString, bool>& I) { return !I.Value; });
	// Shown until done and for 6 s after, out of the way of the start checklist.
	if (bStartListShown || FParse::Param(FCommandLine::Get(), TEXT("NoChecklists")) || (bPhaseListDone && Now - PhaseListDoneAt > 6.0))
	{
		return;
	}
	UFont* Small = GEngine->GetSmallFont();
	const double LineH = 18 * S, W = 250 * S;
	// On the right, or left of the map when the map has that corner (it is 440 wide, see DrawMap).
	const FVector2D O = bMapInCorner ? FVector2D(Canvas->ClipX - W - (24 + 440 + 12) * S, 24 * S) : FVector2D(Canvas->ClipX - W - 24 * S, 150 * S);
	Frame(FBox2D(O, O + FVector2D(W, 30 * S + LineH * Items.Num())), FLinearColor(0.015f, 0.022f, 0.035f, 0.78f));
	const FLinearColor Tick(0.3f, 1.0f, 0.4f), Plain(0.9f, 0.92f, 0.95f);
	Text(Title + (bAll ? TEXT("  COMPLETE") : TEXT("")), bAll ? Tick : FLinearColor(0.35f, 0.85f, 1.0f), O.X + 10 * S, O.Y + 6 * S, Small);
	double Y = O.Y + 26 * S;
	for (const TPair<FString, bool>& I : Items)
	{
		Text(I.Value ? TEXT("OK") : TEXT("--"), I.Value ? Tick : Plain, O.X + 10 * S, Y, Small);
		Text(I.Key, I.Value ? Tick : Plain, O.X + 40 * S, Y, Small);
		Y += LineH;
	}
}

bool AFlightSimHUD::DrawStartChecklist(const AAircraftPawn* Plane)
{
	const FAircraftSystems* Sys = Plane->GetSystems();
	if (!Sys || !Plane->IsColdDarkStart())
	{
		return false;
	}
	using FS = FAircraftSystems;
	const UJSBSimMovementComponent* FDM = Plane->FDM;
	const bool bRun[2] = { FDM->EngineStates.IsValidIndex(0) && FDM->EngineStates[0].Running, FDM->EngineStates.IsValidIndex(1) && FDM->EngineStates[1].Running };
	const double N2[2] = { FDM->EngineStates.IsValidIndex(0) ? FDM->EngineStates[0].N2 : 0.0, FDM->EngineStates.IsValidIndex(1) ? FDM->EngineStates[1].N2 : 0.0 };
	const bool bAuto = Sys->On(FS::Autostart);
	auto StartHint = [&](int32 E)
	{
		const TCHAR* Side = E ? TEXT("R") : TEXT("L");
		if (!Sys->On(E ? FS::StartR : FS::StartL) && N2[E] < 1.0)
		{
			return FString::Printf(TEXT("Turn START %s to START."), Side);
		}
		if (!Sys->On(E ? FS::FuelCtlR : FS::FuelCtlL))
		{
			return bAuto ? FString::Printf(TEXT("FUEL CONTROL %s to RUN now. Autostart adds the fuel when N2 is high enough."), Side)
				: N2[E] < 22.0 ? FString::Printf(TEXT("Wait for N2 to reach 25%% (now %.0f%%), then FUEL CONTROL %s to RUN."), N2[E], Side)
				: FString::Printf(TEXT("FUEL CONTROL %s to RUN now."), Side);
		}
		return FString::Printf(TEXT("Spooling up to idle, N2 %.0f%% of 60%%."), N2[E]);
	};
	struct FItem { FString Name, Action; bool bDone; FString Hint; };
	TArray<FItem> Items = {
		{ TEXT("BATTERY"), TEXT("ON"), Sys->On(FS::Battery), TEXT("Overhead panel, ELECTRICAL. Click the BATTERY button.") },
		{ TEXT("GROUND POWER"), TEXT("EXT PWR PRI ON"), Sys->bAc, TEXT("EXT PWR PRI, next to the APU knob. AVAIL shows when it is plugged in.") },
		{ TEXT("ADIRU"), TEXT("ON"), Sys->On(FS::Adiru), TEXT("Overhead, the ADIRU button. The inertial reference aligns.") },
		{ TEXT("APU"), TEXT("START, then ON"), Sys->bApuRunning, Sys->On(FS::Apu) ? FString::Printf(TEXT("APU spooling, %.0f%%. It takes about 40 seconds."), Sys->ApuN)
			: FString(TEXT("Click the APU knob twice, OFF to ON to START. It springs back to ON.")) },
		{ TEXT("APU GEN, APU BLEED"), TEXT("ON"), Sys->On(FS::ApuGen) && Sys->On(FS::ApuBleed), TEXT("APU GEN on the electrical panel, APU BLEED on the bleed air panel.") },
		{ TEXT("FUEL PUMPS"), Plane->GetTankKg(2) > 1000.0 ? TEXT("4 MAIN + 2 CTR ON") : TEXT("4 MAIN ON"),
			Sys->On(FS::FwdPumpL) && Sys->On(FS::AftPumpL) && Sys->On(FS::FwdPumpR) && Sys->On(FS::AftPumpR) && (Plane->GetTankKg(2) <= 1000.0 || (Sys->On(FS::CtrPumpL) && Sys->On(FS::CtrPumpR))),
			Plane->GetTankKg(2) > 1000.0 ? TEXT("FWD and AFT pumps, left and right, and both CTR pumps: the centre tank only feeds with them on.")
				: TEXT("FWD and AFT pumps, left and right. Their amber PRESS lights go out.") },
		{ TEXT("HYDRAULIC PUMPS"), TEXT("ON"), Sys->On(FS::EngPumpL) && Sys->On(FS::EngPumpR) && Sys->On(FS::ElecPumpC1) && Sys->On(FS::ElecPumpC2),
			TEXT("ENG PUMP L and R, ELEC PUMP C1 and C2.") },
		{ TEXT("BEACON"), TEXT("ON"), Sys->On(FS::Beacon), TEXT("Exterior lights panel. The beacon goes on before the engines turn.") },
		{ TEXT("AUTOSTART"), TEXT("ON"), bAuto, TEXT("ENGINE START panel. Optional, without it you add the fuel yourself at 25% N2.") },
		{ TEXT("ENGINE R"), TEXT("START"), bRun[1], StartHint(1) },
		{ TEXT("ENGINE L"), TEXT("START"), bRun[0], StartHint(0) },
		{ TEXT("GEN CTRL L, R"), TEXT("ON"), Sys->On(FS::GenL) && Sys->On(FS::GenR), TEXT("Electrical panel. The engines now make the power.") },
		{ TEXT("APU"), TEXT("OFF"), !Sys->On(FS::Apu) && bRun[0] && bRun[1], TEXT("Turn the APU knob back to OFF once both engines run. Then U calls the pushback tug.") },
	};
	// A step stays ticked once done, so turning the APU off at the end doesn't undo its start.
	for (int32 K = 0; K < Items.Num(); ++K)
	{
		if (Items[K].bDone)
		{
			ChecklistLatched |= 1u << K;
		}
		Items[K].bDone = (ChecklistLatched >> K) & 1u;
	}
	int32 Next = Items.IndexOfByPredicate([](const FItem& I) { return !I.bDone; });
	// Once every item is done the list says so for a while, then goes away.
	if (Next == INDEX_NONE)
	{
		if (ChecklistDoneAt < 0)
		{
			ChecklistDoneAt = GetWorld()->GetTimeSeconds();
		}
		if (GetWorld()->GetTimeSeconds() - ChecklistDoneAt > 15.0)
		{
			return false;
		}
	}
	else
	{
		ChecklistDoneAt = -1;
	}
	UFont* Small = GEngine->GetSmallFont();
	const double LineH = 21 * S, W = 430 * S;
	const FVector2D O(130 * S, 24 * S);   // clear of the panel buttons down the left
	const double H = 40 * S + LineH * Items.Num() + 52 * S;
	Frame(FBox2D(O, O + FVector2D(W, H)), FLinearColor(0.015f, 0.022f, 0.035f, 0.82f));
	DrawRect(FLinearColor(0.3f, 0.82f, 1.0f, 0.9f), O.X, O.Y, W, 3 * S);
	Text(TEXT("COLD AND DARK START"), FLinearColor(0.3f, 0.82f, 1.0f), O.X + 14 * S, O.Y + 12 * S, Small);
	const int32 Done = Next == INDEX_NONE ? Items.Num() : Items.FilterByPredicate([](const FItem& I) { return I.bDone; }).Num();
	Text(FString::Printf(TEXT("%d / %d"), Done, Items.Num()), FLinearColor(0.6f, 0.7f, 0.8f), O.X + W - 14 * S, O.Y + 12 * S, Small, false, true);
	double Y = O.Y + 40 * S;
	for (int32 K = 0; K < Items.Num(); ++K)
	{
		const FItem& I = Items[K];
		const bool bNow = K == Next;
		if (bNow)
		{
			DrawRect(FLinearColor(1.0f, 0.7f, 0.1f, 0.14f), O.X + 4 * S, Y - 3 * S, W - 8 * S, LineH);
		}
		// A box, filled green when done.
		const FLinearColor Box = I.bDone ? Green : bNow ? Amber : FLinearColor(0.5f, 0.55f, 0.6f);
		const double Bx = O.X + 14 * S, By = Y + 2 * S, B = 11 * S;
		if (I.bDone)
		{
			DrawRect(Box, Bx, By, B, B);
		}
		else
		{
			DrawLine(Bx, By, Bx + B, By, Box, 1.5f);
			DrawLine(Bx, By + B, Bx + B, By + B, Box, 1.5f);
			DrawLine(Bx, By, Bx, By + B, Box, 1.5f);
			DrawLine(Bx + B, By, Bx + B, By + B, Box, 1.5f);
		}
		const FLinearColor Col = I.bDone ? FLinearColor(0.55f, 0.65f, 0.6f) : bNow ? FLinearColor::White : FLinearColor(0.75f, 0.8f, 0.85f);
		Text(I.Name, Col, O.X + 36 * S, Y, Small);
		Text(I.Action, I.bDone ? FLinearColor(0.55f, 0.65f, 0.6f) : bNow ? Amber : Col, O.X + W - 14 * S, Y, Small, false, true);
		Y += LineH;
	}
	// What to do next, in words.
	DrawLine(O.X + 10 * S, Y + 4 * S, O.X + W - 10 * S, Y + 4 * S, FLinearColor(1, 1, 1, 0.15f), 1.0f);
	Text(Next == INDEX_NONE ? FString(TEXT("Ready for pushback. Press C to ask ATC, then U for the tug.")) : Items[Next].Hint,
		Next == INDEX_NONE ? Green : FLinearColor(1.0f, 0.85f, 0.5f), O.X + 14 * S, Y + 14 * S, Small);
	Text(TEXT("Hover a switch to see it, click to work it."), FLinearColor(0.55f, 0.63f, 0.72f), O.X + 14 * S, Y + 32 * S, Small);
	return true;
}
