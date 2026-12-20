// The planned flight: take-off, the route on LNAV and VNAV, approach control's vectors and the ILS.

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "FlightPlan.h"
#include "FlightSimGameMode.h"
#include "GeoData.h"
#include "JSBSimMovementComponent.h"

namespace
{
	/** East and north (NM) of a point from a reference, flat over the few tens of miles vectors need. */
	FVector2D LocalNm(double RefLat, double RefLon, double Lat, double Lon)
	{
		double Brg;
		const double D = AAircraftPawn::GreatCircle(RefLat, RefLon, Lat, Lon, Brg) / 1852.0;
		const double B = FMath::DegreesToRadians(Brg);
		return FVector2D(D * FMath::Sin(B), D * FMath::Cos(B));
	}

	double HeadingOf(const FVector2D& V)
	{
		return FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(V.X, V.Y)) + 360.0, 360.0);
	}

	FString Hdg(double Deg)
	{
		const int32 H = int32(FMath::RoundToDouble(Deg / 10.0) * 10.0) % 360;
		return FString::Printf(TEXT("%03d"), H == 0 ? 360 : H);
	}
}

double AAircraftPawn::FlapLimitKts(int32 Detent) const
{
	// The type's placard for that detent, the same one the HUD's FLAP OVERSPEED warning uses.
	const TArray<double>& L = GetType().FlapLimitsKts;
	return L.IsValidIndex(Detent) ? L[Detent] : (L.IsEmpty() ? 330.0 : L.Last());
}

FString AAircraftPawn::GetPlannedFrom() const
{
	return Plan.IsValid() ? Plan->From : FString();
}

FString AAircraftPawn::GetPlannedTo() const
{
	return Plan.IsValid() ? Plan->To : FString();
}

void AAircraftPawn::StartFlight(const FPlannedFlight& NewPlan)
{
	Plan = MakeShared<FPlannedFlight>(NewPlan);
	Route = Plan->Route;
	ActiveWp = 0;
	FString Names;
	for (const FWaypoint& W : Route)
	{
		Names += (Names.IsEmpty() ? TEXT("") : TEXT("+")) + W.Name;
	}
	RouteText = Names;
	const FAircraftState& S = FDM->AircraftState;
	LegStartLat = S.Latitude;
	LegStartLon = S.Longitude;
	VectorStep = 0;
	LastVectorHdg = -1;
	LinedUpFor = 0;
	bCleared = false;
	// A piston single cruises low and slow whatever the plan says.
	AP.CruiseFt = GetType().bPiston ? FMath::Min(Plan->CruiseFt, 8500.0) : Plan->CruiseFt;
	const bool bAirborne = S.AltitudeAGLFt > 50.0;
	Flight = bAirborne ? EFlight::Enroute : EFlight::Taxi;
	if (bAirborne)
	{
		// Started in the air: skip the waypoints farther from the destination than the aircraft.
		const FAirport* Arr = FAirportDatabase::Get().Find(Plan->To);
		double Brg;
		const double Here = Arr ? GreatCircle(S.Latitude, S.Longitude, Arr->Lat, Arr->Lon, Brg) : 0.0;
		while (Arr && Route.IsValidIndex(ActiveWp) && GreatCircle(Route[ActiveWp].Lat, Route[ActiveWp].Lon, Arr->Lat, Arr->Lon, Brg) > Here)
		{
			++ActiveWp;
		}
		EngageRoute();
	}
	UE_LOG(LogTemp, Display, TEXT("Flight %s to %s: %s"), *Plan->From, *Plan->To, *Plan->Summary.Replace(TEXT("\n"), TEXT(", ")));
}

void AAircraftPawn::StopFlight()
{
	if (Flight == EFlight::Takeoff)
	{
		Elevator = Aileron = Rudder = 0;
	}
	Flight = EFlight::Off;
	UE_LOG(LogTemp, Display, TEXT("Flight: handed back to the pilot"));
}

void AAircraftPawn::EngageRoute()
{
	const FAircraftState& S = FDM->AircraftState;
	if (!AP.bOn)
	{
		AP.HeadingDeg = FMath::RoundToDouble(FMath::Fmod(S.LocalEulerAngles.Yaw + 360.0, 360.0));
		AP.AltitudeFt = GetIndicatedAltFt();
		AP.SpeedKts = GetType().bPiston ? 85.0 : 230.0;
		EngageAutopilot();
	}
	AP.bLnav = true;
	if (!AP.bVnav)
	{
		OnVnavToggle();
	}
	// The plan's level, not OnVnavToggle's guess from the route (and not a reset autopilot's 0).
	AP.CruiseFt = GetType().bPiston ? FMath::Min(Plan->CruiseFt, 8500.0) : Plan->CruiseFt;
}

FString AAircraftPawn::GetFlightStatus() const
{
	if (!Plan.IsValid())
	{
		return FString();
	}
	switch (Flight)
	{
	case EFlight::Taxi:
		return FString::Printf(TEXT("Line up on runway %s and stop; the take-off starts by itself."), *Plan->DepIdent);
	case EFlight::Takeoff:
		return TEXT("Taking off. Move the yoke to take over.");
	case EFlight::Enroute:
		return Route.IsValidIndex(ActiveWp) ? FString::Printf(TEXT("En route to %s, %.0f NM to go."), *Route[ActiveWp].Name,
			DistanceAlongRouteM(Route.Num() - 1) / 1852.0) : FString(TEXT("En route."));
	case EFlight::Vectors:
		return FString::Printf(TEXT("Vectors to the %s %s at %s."), *ArrivalApproachKind(), *Plan->ArrIdent, *Plan->To);
	case EFlight::Final:
		return FString::Printf(TEXT("On the %s %s, cleared to land %s."), *ArrivalApproachKind(), *Plan->ArrIdent, *Plan->To);
	default:
		return AP.bRollout ? TEXT("Landed.") : TEXT("Flight finished, the controls are yours.");
	}
}

void AAircraftPawn::UpdateFlight(float DeltaSeconds)
{
	static bool bReadFlight = false;
	if (!bReadFlight)
	{
		bReadFlight = true;
		FParse::Value(FCommandLine::Get(), TEXT("Flight="), PendingFlight);
	}
	if (!PendingFlight.IsEmpty() && GetWorld()->GetTimeSeconds() > 2.0)
	{
		FString From, To, Runway, Cruise;
		PendingFlight.Split(TEXT("-"), &From, &To);
		PendingFlight.Empty();
		FParse::Value(FCommandLine::Get(), TEXT("Runway="), Runway);
		FParse::Value(FCommandLine::Get(), TEXT("Cruise="), Cruise);
		const bool bFl = Cruise.RemoveFromStart(TEXT("FL"));
		FPlannedFlight NewPlan;
		FString Error;
		if (FlightPlanner::Plan(From, To, Runway, FCString::Atod(*Cruise) * (bFl ? 100.0 : 1.0), NewPlan, Error))
		{
			StartFlight(NewPlan);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Flight: %s"), *Error);
		}
	}
	if (Flight == EFlight::Off || !Plan.IsValid())
	{
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	const double AltFt = S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;
	const bool bPiston = GetType().bPiston;
	switch (Flight)
	{
	case EFlight::Taxi:
	{
		// Lined up on a runway of the departure airport (within 30 m of its centreline and 15
		// degrees of its heading), nearly stopped, for 3 s: take off from it.
		const FAirport* Dep = FAirportDatabase::Get().Find(Plan->From);
		const double Yaw = FMath::Fmod(S.LocalEulerAngles.Yaw + 360.0, 360.0);
		bool bLinedUp = false;
		for (int32 R = 0; Dep && R < Dep->Runways.Num() && !bLinedUp; ++R)
		{
			for (int32 E = 0; E < 2; ++E)
			{
				const FRunwayEnd& A = Dep->Runways[R].Ends[E];
				const FRunwayEnd& B = Dep->Runways[R].Ends[1 - E];
				const FVector2D Dir = LocalNm(A.Lat, A.Lon, B.Lat, B.Lon).GetSafeNormal();
				const FVector2D P = LocalNm(A.Lat, A.Lon, S.Latitude, S.Longitude);
				const double Along = FVector2D::DotProduct(P, Dir) * 1852.0, Cross = FMath::Abs(FVector2D::CrossProduct(Dir, P)) * 1852.0;
				if (Cross < 30.0 && Along > -60.0 && Along < Dep->Runways[R].LengthM * 0.5 && FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, HeadingOf(Dir))) < 15.0)
				{
					bLinedUp = true;
					TakeoffHdg = HeadingOf(Dir);
					break;
				}
			}
		}
		LinedUpFor = bLinedUp && S.GroundSpeedKts < 5.0 ? LinedUpFor + DeltaSeconds : 0.0;
		if (LinedUpFor > 3.0)
		{
			Flight = EFlight::Takeoff;
			AP = FAutopilot{};
			TakeoffPitch = 0;
			TakeoffFlapStep = 0;
			TakeoffElevI = 0;
			UE_LOG(LogTemp, Display, TEXT("Flight: take-off from %s on heading %.0f"), *Plan->From, TakeoffHdg);
		}
		return;
	}
	case EFlight::Takeoff:
		FlightTakeoff(DeltaSeconds);
		return;
	case EFlight::Enroute:
	{
		if (!AP.bOn)
		{
			return;   // the pilot flies; the route stays on the map
		}
		// 250 kt below 10,000 ft, then 310 kt until that is the type's cruise Mach (about FL300 for
		// the 777's 0.84), then the Mach: the indicated speed for it falls as the aircraft climbs.
		if (!bPiston)
		{
			const double Mach = ReadProperty(TEXT("velocities/mach"));
			const double MachKts = Mach > 0.3 ? S.CalibratedAirSpeedKts * GetType().CruiseMach / Mach : 310.0;
			AP.SpeedKts = AltFt < 9800.0 ? 250.0 : FMath::RoundToDouble(FMath::Min(310.0, MachKts));
			FlapDetent = S.CalibratedAirSpeedKts > 215.0 ? 0 : FlapDetent;
		}
		else
		{
			AP.SpeedKts = AltFt < AP.CruiseFt - 300.0 ? 85.0 : 110.0;
		}
		if (S.AltitudeAGLFt > 200.0 && S.AltitudeRateFtps > 3.0)
		{
			FDM->Commands.GearDown = 0.0;
		}
		// Past the arrival fix the route ends and approach control takes over.
		if (!Route.IsValidIndex(ActiveWp) || ActiveWp > Plan->ArrivalFix)
		{
			Flight = EFlight::Vectors;
			AP.bLnav = AP.bVnav = false;
			TopOfDescentM = -1;
			VectorStep = 0;
			LastVectorHdg = -1;
			const double Down = FMath::RoundToDouble((Plan->FieldFt + 3000.0) / 100.0) * 100.0;
			AP.AltitudeFt = FMath::Min(AP.AltitudeFt, FMath::Max(Down, AltFt > Down + 3000.0 ? FMath::RoundToDouble((Plan->FieldFt + 6000.0) / 1000.0) * 1000.0 : Down));
			AP.SpeedKts = bPiston ? 95.0 : 220.0;
			UE_LOG(LogTemp, Display, TEXT("Flight: past the arrival fix, vectors to ILS %s"), *Plan->ArrIdent);
		}
		return;
	}
	case EFlight::Vectors:
	case EFlight::Final:
		FlightVectors();
		if (Flight == EFlight::Final && !AP.bOn && S.GroundSpeedKts < 40.0 && S.AltitudeAGLFt < 20.0)
		{
			Flight = EFlight::Off;
			UE_LOG(LogTemp, Display, TEXT("Flight: landed at %s"), *Plan->To);
		}
		return;
	default:
		return;
	}
}

void AAircraftPawn::FlightTakeoff(float DeltaSeconds)
{
	const FAircraftState& S = FDM->AircraftState;
	// The pilot's stick or keys take over.
	if (FMath::Abs(PitchInput) > 0.1f || FMath::Abs(RollInput) > 0.1f || FMath::Abs(StickPitch) > 0.3f || FMath::Abs(StickRoll) > 0.3f || FMath::Abs(ThrottleInput) > 0.1f)
	{
		StopFlight();
		return;
	}
	const double Pitch = S.LocalEulerAngles.Pitch, Roll = S.LocalEulerAngles.Roll;
	const double PitchRate = FMath::RadiansToDegrees(S.EulerRates.Y), RollRate = FMath::RadiansToDegrees(S.EulerRates.X);
	const double YawRate = FMath::RadiansToDegrees(S.EulerRates.Z);
	const bool bPiston = GetType().bPiston;
	// The rotation speed grows with the square root of the weight over the landing weight (VR for a
	// heavy 777 is about 170 kt, not the 155 of a light one).
	const double Gross = ReadProperty(TEXT("inertia/weight-lbs")) * 0.45359237;
	const double Rot = bPiston || GetType().MlwKg <= 0 ? GetType().RotateKts : GetType().RotateKts * FMath::Max(1.0, FMath::Sqrt(Gross / GetType().MlwKg));
	FDM->Commands.ParkingBrake = 0;
	bBrakesHeld = false;
	const double Ias = S.CalibratedAirSpeedKts, Agl = S.AltitudeAGLFt;
	const bool bAirborne = Agl > 35.0;
	if (!bAirborne && TakeoffFlapStep <= 0.0)
	{
		FlapDetent = FMath::Min(bPiston ? 1 : 2, FlapDetentsDeg.Num() - 1);
	}
	// Flaps in on schedule once climbing through 1,000 ft: a step whenever the speed is within 25 kt
	// of the limit for the current setting, 3 s apart, so they are never overspeed.
	auto FlapLimit = [this](int32 Detent) { return FlapLimitKts(Detent); };
	TakeoffFlapStep = FMath::Max(0.0, TakeoffFlapStep - DeltaSeconds);
	if (!bPiston && Agl > 1000.0 && S.AltitudeRateFtps > 0.0 && FlapDetent > 0 && Ias > FlapLimit(FlapDetent) - 25.0 && TakeoffFlapStep <= 0.0)
	{
		--FlapDetent;
		TakeoffFlapStep = 3.0;
	}
	Throttle = FMath::Min(1.0, Throttle + DeltaSeconds / 3.0);
	const bool bRotate = Ias > Rot;
	// On the ground: up to 8 degrees at 2.5 degrees a second from VR. Airborne: speed on pitch, a
	// climb speed 15 kt under the current flap limit (at most 250 kt below 10,000 ft).
	// V2 + 20 (about VR + 25) to 1,000 ft above the field, then the flap schedule's speeds.
	const bool bAccelerate = Agl > 1000.0 || FlapDetent < FMath::Min(2, FlapDetentsDeg.Num() - 1);
	const double ClimbKts = bPiston ? Rot + 15.0 : bAccelerate ? FMath::Min(FlapLimit(FlapDetent) - 15.0, 250.0) : Rot + 25.0;
	// Accelerating, it holds about 1,200 fpm and lowers the nose at most a degree a second (dropping
	// it at once sank a 737 into DON'T SINK at 1,100 ft).
	const double VsFpm = S.AltitudeRateFtps * 60.0;
	const double PitchRateCmd = bAccelerate && !bPiston ? FMath::Clamp(0.003 * (1200.0 - VsFpm) + 0.05 * FMath::Max(0.0, Ias - ClimbKts), -1.0, 1.0)
		: FMath::Clamp(0.15 * (Ias - ClimbKts), -2.0, 2.0);
	TakeoffPitch = !bRotate ? 0.0 : !bAirborne ? FMath::Min(TakeoffPitch + 2.5 * DeltaSeconds, bPiston ? 8.0 : 10.0)
		: FMath::Clamp(TakeoffPitch + PitchRateCmd * DeltaSeconds, bPiston ? 4.0 : 5.0, bPiston ? 10.0 : 20.0);
	// Proportional plus integral: a heavy aircraft needs more and more up elevator to keep rotating,
	// and a proportional loop alone stalled at about 5 degrees with the wheels still on the runway.
	const double PitchErr = TakeoffPitch - Pitch;
	TakeoffElevI = bRotate ? FMath::Clamp(TakeoffElevI - 0.08 * PitchErr * DeltaSeconds, -0.6, 0.3) : 0.0;
	Elevator = bRotate ? FMath::Clamp(-0.2 * PitchErr + 0.15 * PitchRate + TakeoffElevI, -1.0, 1.0) : 0.0;
	TakeoffLogClock += DeltaSeconds;
	if (TakeoffLogClock >= 1.0)
	{
		TakeoffLogClock = 0;
		UE_LOG(LogTemp, Log, TEXT("Takeoff: %.0f kt (VR %.0f, climb %.0f), %.0f ft, pitch %.1f for %.1f, elevator %+.2f, flaps %d, gross %.0f kg"),
			Ias, Rot, ClimbKts, Agl, Pitch, TakeoffPitch, Elevator, FlapDetent, Gross);
	}
	Aileron = FMath::Clamp(-0.05 * Roll - 0.1 * RollRate, -1.0, 1.0);
	Rudder = FMath::Clamp(0.15 * FMath::FindDeltaAngleDegrees(S.LocalEulerAngles.Yaw, TakeoffHdg) - 0.3 * YawRate, -1.0, 1.0);
	if (S.AltitudeAGLFt > 50.0 && S.AltitudeRateFtps > 5.0)
	{
		FDM->Commands.GearDown = 0.0;
	}
	// At 1,500 ft the autopilot takes it: runway heading, then LNAV and VNAV along the route.
	if (S.AltitudeAGLFt > 1500.0)
	{
		Flight = EFlight::Enroute;
		AP.HeadingDeg = FMath::RoundToDouble(TakeoffHdg);
		AP.AltitudeFt = Route.IsEmpty() ? 5000.0 : FMath::Max(Route[0].AltitudeFt, 3000.0);
		AP.SpeedKts = GetType().bPiston ? 85.0 : 220.0;
		EngageAutopilot();
		EngageRoute();
		UE_LOG(LogTemp, Display, TEXT("Flight: autopilot on at 1,500 ft, LNAV and VNAV"));
	}
}

void AAircraftPawn::FlightVectors()
{
	const FAircraftState& S = FDM->AircraftState;
	const bool bPiston = GetType().bPiston;
	// Positions in NM from the threshold: Out along the extended centreline (positive on the
	// approach side), Side to the right of a pilot on final.
	const double C = FMath::DegreesToRadians(Plan->CourseDeg);
	const FVector2D In(FMath::Sin(C), FMath::Cos(C)), Right(FMath::Cos(C), -FMath::Sin(C));
	const FVector2D P = LocalNm(Plan->ThrLat, Plan->ThrLon, S.Latitude, S.Longitude);
	const double Out = -FVector2D::DotProduct(P, In), Side = FVector2D::DotProduct(P, Right);
	auto At = [&](double O, double Sd) { return -O * In + Sd * Right; };
	const double Gate = bPiston ? 7.0 : 12.0;
	const FString Station = Plan->To + TEXT(" APPROACH");
	const double Field = Plan->FieldFt;
	const double Pattern = FMath::RoundToDouble((Field + (bPiston ? 2000.0 : 3000.0)) / 100.0) * 100.0;

	if (VectorStep == 0)
	{
		// Pick the side to join from: the one the aircraft is on, and the first leg.
		VectorSide = Side >= 0.0 ? 1 : -1;
		VectorStep = Out < Gate ? 1 : 2;
		AtcCalls.Add({ Station, FString::Printf(TEXT("{CS}, %s approach, expect vectors %s runway %s."), *Plan->To, *ArrivalApproachKind(), *Plan->ArrIdent),
			FString::Printf(TEXT("Expect vectors %s %s, {CS}."), *ArrivalApproachKind(), *Plan->ArrIdent) });
	}
	FVector2D Target;
	double WantHdg;
	if (VectorStep == 1)
	{
		// Downwind: out beyond the base turn on the joining side.
		Target = At(Gate + 8.0, VectorSide * 6.0);
		WantHdg = HeadingOf(Target - P);
		if ((Target - P).Size() < 2.5 || Out > Gate + 7.0)
		{
			VectorStep = 2;
		}
	}
	if (VectorStep == 2)
	{
		// Base: to a point 3 NM to the side, far enough out that a 30 degree intercept joins the
		// localizer at the gate, below the glideslope (which has to be captured from below).
		const double BaseOut = Gate + 3.0 / FMath::Tan(FMath::DegreesToRadians(30.0));
		Target = At(BaseOut, VectorSide * 3.0);
		WantHdg = HeadingOf(Target - P);
		if ((Target - P).Size() < 1.5 || (FMath::Abs(Side) < 3.5 && Out > BaseOut - 2.0 && Out < BaseOut + 4.0))
		{
			VectorStep = 3;
		}
	}
	if (VectorStep >= 3)
	{
		// Intercept: 30 degrees to the localizer, from the side the aircraft is on.
		const double S0 = Side >= 0.0 ? 1.0 : -1.0;
		WantHdg = HeadingOf(In * FMath::Cos(FMath::DegreesToRadians(30.0)) - Right * S0 * FMath::Sin(FMath::DegreesToRadians(30.0)));
	}

	// The calls: a new heading when it changes by 10 degrees or more, as controllers give them.
	// Given in magnetic tens (north as 360); Rounded is the same heading true, for the autopilot.
	const double RoundedMag = FMath::RoundToDouble(ToMag(WantHdg) / 10.0) * 10.0;
	const double Rounded = FMath::Fmod(RoundedMag + MagVarDeg + 360.0, 360.0);
	const double Now = FMath::Fmod(S.LocalEulerAngles.Yaw + 360.0, 360.0);
	// A new heading only once the wanted one is 12 degrees off the last, so a heading on the
	// boundary between two tens isn't called back and forth.
	const bool bNewHdg = LastVectorHdg < 0 || FMath::Abs(FMath::FindDeltaAngleDegrees(WantHdg, LastVectorHdg)) >= 12.0;
	if (bNewHdg && VectorStep < 3)
	{
		LastVectorHdg = Rounded;
		const TCHAR* Turn = FMath::FindDeltaAngleDegrees(Now, Rounded) >= 0 ? TEXT("right") : TEXT("left");
		const bool bDescend = AP.AltitudeFt > Pattern + 50.0;
		const FString Alt = bDescend ? FString::Printf(TEXT(", descend and maintain %.0f"), Pattern) : FString();
		AtcCalls.Add({ Station, FString::Printf(TEXT("{CS}, turn %s heading %s%s."), Turn, *Hdg(RoundedMag <= 0.0 ? 360.0 : RoundedMag), *Alt),
			FString::Printf(TEXT("%s heading %s%s, {CS}."), Turn, *Hdg(RoundedMag <= 0.0 ? 360.0 : RoundedMag), *Alt) });
		if (bDescend)
		{
			AP.AltitudeFt = Pattern;
		}
	}
	if (VectorStep == 3 && !bCleared)
	{
		bCleared = true;
		LastVectorHdg = Rounded;
		const double ToGate = FMath::Max(1.0, Out - (bPiston ? 4.0 : 8.0));
		AtcCalls.Add({ Station, FString::Printf(TEXT("{CS}, %.0f miles from the final fix, turn %s heading %s, maintain %.0f until established, cleared %s runway %s approach."),
				ToGate, FMath::FindDeltaAngleDegrees(Now, Rounded) >= 0 ? TEXT("right") : TEXT("left"), *Hdg(RoundedMag <= 0.0 ? 360.0 : RoundedMag), Pattern, *ArrivalApproachKind(), *Plan->ArrIdent),
			FString::Printf(TEXT("Heading %s, %.0f until established, cleared %s %s, {CS}."), *Hdg(RoundedMag <= 0.0 ? 360.0 : RoundedMag), Pattern, *ArrivalApproachKind(), *Plan->ArrIdent) });
		AP.AltitudeFt = FMath::Min(AP.AltitudeFt, Pattern);
	}
	static double NextVecLog = 0;
	if (GetWorld()->GetTimeSeconds() >= NextVecLog)
	{
		NextVecLog = GetWorld()->GetTimeSeconds() + 10.0;
		double Loc = 0, Gs = 0;
		const bool bIls = GetIlsDeviation(Loc, Gs);
		UE_LOG(LogTemp, Display, TEXT("Vectors step %d: %.1f NM out, %.1f side, heading %.0f (AP %.0f), %.0f ft (AP %.0f), %.0f ft AGL, %.0f kt, flaps %d%s"),
			VectorStep, Out, Side, Now, AP.HeadingDeg, S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084, AP.AltitudeFt,
			S.AltitudeAGLFt, S.CalibratedAirSpeedKts, FlapDetent,
			bIls ? *FString::Printf(TEXT(", ILS loc %.2f gs %.2f dots%s"), Loc, Gs, AP.bGlideslope ? TEXT(" GS") : TEXT("")) : TEXT(""));
	}
	if (!AP.bOn)
	{
		return;   // flown by hand: the calls still come
	}
	if (!AP.bApproach)
	{
		AP.HeadingDeg = LastVectorHdg >= 0 ? LastVectorHdg : Rounded;   // the heading given
	}

	// Speeds and configuration: 220 then 180 kt with flaps 5 and 20 on the intercept, gear down
	// and landing flaps once the glideslope is captured.
	const int32 Last = FlapDetentsDeg.Num() - 1;
	if (!bPiston)
	{
		const bool bNear = (P - At(Gate, 0)).Size() < 10.0;
		// The approach speed grows with the square root of the weight over the landing weight, as a
		// Vref does: an overweight A320 at 140 kt ran out of lift and sank through the glideslope.
		const double Gross = ReadProperty(TEXT("inertia/weight-lbs")) * 0.45359237;
		const double Vapp = GetType().ApproachKts * (GetType().MlwKg > 0 ? FMath::Max(1.0, FMath::Sqrt(Gross / GetType().MlwKg)) : 1.0);
		AP.SpeedKts = VectorStep >= 3 ? (AP.bGlideslope ? FMath::RoundToDouble(Vapp) : FMath::Max(180.0, FMath::RoundToDouble(Vapp + 20.0))) : (bNear ? 200.0 : 220.0);
		const int32 Want = AP.bGlideslope ? Last : (VectorStep >= 3 ? FMath::Max(Last - 2, 0) : (bNear ? FMath::Min(2, Last) : FMath::Min(1, Last)));
		// One setting at a time, each only once the speed is 5 kt inside its limit (the FLAP
		// OVERSPEED warning, and fast time stopping for it, came from putting them all out at once).
		if (FlapDetent > Want)
		{
			FlapDetent = Want;
		}
		else if (FlapDetent < Want && S.CalibratedAirSpeedKts < FlapLimitKts(FlapDetent + 1) - 5.0)
		{
			++FlapDetent;
		}
	}
	else
	{
		AP.SpeedKts = AP.bGlideslope ? GetType().ApproachKts : 90.0;
		FlapDetent = AP.bGlideslope ? Last : FMath::Min(1, Last);
	}
	if (AP.bGlideslope || (VectorStep >= 3 && Out < Gate - 2.0))
	{
		FDM->Commands.GearDown = 1.0;
	}
	// Once a second on the intercept and the glideslope: enough to see how the approach went.
	if (VectorStep >= 3 && GetWorld()->GetTimeSeconds() - ApproachLogClock >= 1.0)
	{
		ApproachLogClock = GetWorld()->GetTimeSeconds();
		double Loc = 0, Gs = 0;
		GetIlsDeviation(Loc, Gs);
		UE_LOG(LogTemp, Log, TEXT("Approach: %.1f NM out, %.0f ft, %.0f kt (sel %.0f), vs %+.0f, pitch %+.1f, flaps %d, gear %.0f, thr %.2f, loc %+.2f gs %+.2f dots, GS %d, elev %+.2f trim %+.2f"),
			Out, S.AltitudeAGLFt, S.CalibratedAirSpeedKts, AP.SpeedKts, S.AltitudeRateFtps * 60.0, S.LocalEulerAngles.Pitch, FlapDetent, FDM->Commands.GearDown, Throttle, Loc, Gs, AP.bGlideslope, Elevator, ReadProperty(TEXT("fcs/pitch-trim-cmd-norm")));
	}

	// On the intercept heading: tune the ILS once the runway's heights are known, and hand over
	// to the approach mode when the localizer comes within 2 dots (its capture is gentle, so
	// it is not given the whole intercept).
	if (VectorStep >= 3 && !AP.bApproach)
	{
		const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
		FApproachRunway R;
		if (!Approach.bValid || Approach.Name != Plan->To + TEXT(" ") + Plan->ArrIdent)
		{
			if (Mode && Mode->ApproachFor(Plan->To, Plan->ArrRunway, Plan->ArrEnd, R))
			{
				Approach = R;
				ApproachSpeedKts = GetType().ApproachKts;
				// LNAV/VNAV minimums are a decision altitude about 250 ft up, against 200 ft for a CAT I ILS.
				if (R.bRnav && MinsFt == 200.0)
				{
					MinsFt = 250.0;
				}
				UE_LOG(LogTemp, Display, TEXT("Flight: %s approach %s, minimums %.0f ft"), R.bRnav ? TEXT("RNAV (GPS) LNAV/VNAV") : TEXT("ILS"), *R.Name, MinsFt);
			}
		}
		double Loc, Gs;
		if (Approach.bValid && GetIlsDeviation(Loc, Gs) && FMath::Abs(Loc) < 2.0)
		{
			AP.bApproach = true;
			Flight = EFlight::Final;
			UE_LOG(LogTemp, Display, TEXT("Flight: localizer captured, ILS %s, %.1f NM out, %.1f NM to the side"), *Approach.Name, Out, Side);
		}
	}
}
