// The session: the flight recorder and its replay, the landing's score, the debrief, the logbook,
// and saving the flight to carry on with later.

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "FlightSimGameMode.h"
#include "JSBSimMovementComponent.h"
#include "CesiumGeoreference.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogSession, Log, All);

namespace
{
	FString FlightsDir() { return FPaths::ProjectSavedDir() / TEXT("Flights"); }
	/** Flight tests keep their own logbook, so the player's has only real flights. */
	FString LogbookPath()
	{
		static const bool bTest = FParse::Param(FCommandLine::Get(), TEXT("FlightTest"));
		return FPaths::ProjectSavedDir() / (bTest ? TEXT("LogbookTest.csv") : TEXT("Logbook.csv"));
	}

	/** The local east-south-up frame at a point, as a rotation. */
	FQuat EsuAt(const ACesiumGeoreference* Georef, const FVector& At)
	{
		const FMatrix M = Georef->ComputeEastSouthUpToUnrealTransformation(At);
		const FVector X = M.TransformVector(FVector::XAxisVector).GetSafeNormal();
		const FVector Y = M.TransformVector(FVector::YAxisVector).GetSafeNormal();
		const FVector Z = M.TransformVector(FVector::ZAxisVector).GetSafeNormal();
		return FMatrix(X, Y, Z, FVector::ZeroVector).ToQuat();
	}

	FString HoursMinutes(double Seconds)
	{
		const int32 M = FMath::Max(0, FMath::RoundToInt(Seconds / 60.0));
		return FString::Printf(TEXT("%d:%02d"), M / 60, M % 60);
	}
}

void AAircraftPawn::UpdateSession(float DeltaSeconds)
{
	const FAircraftState& S = FDM->AircraftState;
	const double Now = GetWorld()->GetTimeSeconds();
	if (FuelAtStart < 0 && Now > 1.0)
	{
		FuelAtStart = GetFuelKg();
	}
	if (FirstMovedAt < 0 && S.GroundSpeedKts > 3.0)
	{
		FirstMovedAt = Now;
	}
	const bool bAir = !IsOnGround();
	if (AirborneAt < 0 && bAir && S.AltitudeAGLFt > 50.0)
	{
		AirborneAt = Now;
	}
	if (TouchdownAt < 0 && LastLanding.Time >= 0)
	{
		TouchdownAt = LastLanding.Time;
	}
	// A started-on-final flight counts as airborne from the start.
	if (AirborneAt < 0 && bAir && Now > 2.0 && S.CalibratedAirSpeedKts > 80.0)
	{
		AirborneAt = Now;
	}

	// The recorder: a sample every half second of flight.
	RecT += DeltaSeconds;
	RecClock -= DeltaSeconds;
	if (RecClock <= 0 && Now > 1.0)
	{
		RecClock = 0.5;
		const double G = ReadProperty(TEXT("accelerations/Nz"));
		if (bAir && Now > 5.0)
		{
			MaxG = FMath::Max(MaxG, G);
			MinG = FMath::Min(MinG, G);
			SteepestBank = FMath::Max(SteepestBank, FMath::Abs(double(S.LocalEulerAngles.Roll)));
		}
		if (const ACesiumGeoreference* Georef = ACesiumGeoreference::GetDefaultGeoreference(GetWorld()); Georef && Recording.Num() < 6 * 3600 * 2)
		{
			FRecSample R;
			R.T = float(RecT);
			const FVector Llh = Georef->TransformUnrealPositionToLongitudeLatitudeHeight(GetActorLocation());
			R.Lon = Llh.X;
			R.Lat = Llh.Y;
			R.HeightM = Llh.Z;
			R.AltFt = S.AltitudeASLFt;
			R.AglFt = S.AltitudeAGLFt;
			R.Cas = S.CalibratedAirSpeedKts;
			R.Gs = S.GroundSpeedKts;
			R.VsFps = S.AltitudeRateFtps;
			R.Heading = float(S.LocalEulerAngles.Yaw);
			R.Pitch = float(S.LocalEulerAngles.Pitch);
			R.Roll = float(S.LocalEulerAngles.Roll);
			R.Gear = float(FDM->Commands.GearDown);
			R.Throttle = float(Throttle);
			R.FlapPos = float(S.FlapPosition);
			R.Flap = FlapDetent;
			R.Local = FQuat4f(EsuAt(Georef, GetActorLocation()).Inverse() * GetActorQuat());
			Recording.Add(R);
		}
	}

	// A resumed flight logs where it is 10 s and 40 s in, for the resume test.
	if (!Resume.IsEmpty() && ((Now >= 10.0 && Now - DeltaSeconds < 10.0) || (Now >= 40.0 && Now - DeltaSeconds < 40.0)))
	{
		UE_LOG(LogSession, Display, TEXT("Resume check at %.0f s: %.5f, %.5f, %.0f ft, %.0f kt, %.0f fpm, autopilot %s"), Now, S.Latitude, S.Longitude,
			S.AltitudeASLFt, S.CalibratedAirSpeedKts, S.AltitudeRateFtps * 60.0, AP.bOn ? TEXT("on") : TEXT("off"));
	}
	// -SaveTest=S saves the flight S seconds in, for the resume test.
	static double SaveAt = [] { double V = -1; FParse::Value(FCommandLine::Get(), TEXT("SaveTest="), V); return V; }();
	if (SaveAt > 0 && Now >= SaveAt)
	{
		SaveAt = -1;
		FString Path;
		SaveFlight(Path);
	}
	// The debrief and the logbook, once a landing has slowed to taxi speed.
	if (!bDebriefReady && LastLanding.Time >= 0 && !bAir && S.GroundSpeedKts < 30.0)
	{
		bDebriefReady = true;
		StoppedAt = Now;
		WriteLogbook();
		for (const FString& L : GetDebrief())
		{
			UE_LOG(LogSession, Display, TEXT("Debrief: %s"), *L);
		}
		FString Path;
		if (!bFlightTest || FParse::Param(FCommandLine::Get(), TEXT("RecordTest")))
		{
			WriteRecording(Path);
		}
	}
}

void AAircraftPawn::NoteWarning(const FString& Warning) const
{
	if (Warning != LastWarning)
	{
		LastWarning = Warning;
		if (!Warning.IsEmpty() && !bReplaying)
		{
			WarningCounts.FindOrAdd(Warning)++;
		}
	}
}

AAircraftPawn::FLandingScore AAircraftPawn::ScoreLanding() const
{
	FLandingScore Out;
	if (LastLanding.Time < 0)
	{
		return Out;
	}
	TArray<FString> Notes;
	const double Fpm = LastLanding.Fpm;
	Out.Sink = FMath::RoundToInt(40.0 * FMath::Clamp(1.0 - (Fpm - 150.0) / 550.0, 0.0, 1.0));
	Notes.Add(Fpm >= 600 ? TEXT("hard landing") : Fpm > 360 ? TEXT("firm") : Fpm < 60 ? TEXT("very soft, maybe floated") : TEXT("smooth"));
	if (LastLanding.bOnRunway)
	{
		// The touchdown zone markings run 150 to 900 m in; the aiming point is about 300 to 400 m.
		const double A = LastLanding.Along;
		const double Zone = A < 150.0 ? A / 150.0 : A <= 550.0 ? 1.0 : 1.0 - (A - 550.0) / 650.0;
		Out.Zone = FMath::RoundToInt(30.0 * FMath::Clamp(Zone, 0.0, 1.0));
		if (A < 150.0)
		{
			Notes.Add(TEXT("short of the touchdown zone"));
		}
		else if (A > 900.0)
		{
			Notes.Add(TEXT("long"));
		}
		const double Half = FMath::Max(15.0, Approach.WidthM * 0.5);
		Out.Centre = FMath::RoundToInt(20.0 * FMath::Clamp(1.0 - (FMath::Abs(LastLanding.Cross) - 1.5) / (Half - 1.5), 0.0, 1.0));
		if (FMath::Abs(LastLanding.Cross) > 6.0)
		{
			Notes.Add(FString::Printf(TEXT("%.0f m %s of the centreline"), FMath::Abs(LastLanding.Cross), LastLanding.Cross > 0 ? TEXT("right") : TEXT("left")));
		}
	}
	else
	{
		Notes.Add(TEXT("not on the runway"));
	}
	const double Over = LastLanding.Kts - GetType().ApproachKts;
	const double Off = Over > 8.0 ? Over - 8.0 : Over < -3.0 ? -3.0 - Over : 0.0;
	Out.Speed = FMath::RoundToInt(10.0 * FMath::Clamp(1.0 - Off / 10.0, 0.0, 1.0));
	if (Over > 12.0)
	{
		Notes.Add(FString::Printf(TEXT("%.0f kt fast"), Over));
	}
	else if (Over < -5.0)
	{
		Notes.Add(FString::Printf(TEXT("%.0f kt slow"), -Over));
	}
	Out.Total = LastLanding.bOnRunway ? Out.Sink + Out.Zone + Out.Centre + Out.Speed : 0;
	Out.Grade = Out.Total >= 90 ? TEXT("A") : Out.Total >= 80 ? TEXT("B") : Out.Total >= 65 ? TEXT("C") : Out.Total >= 50 ? TEXT("D") : TEXT("F");
	Out.Notes = FString::Join(Notes, TEXT(", "));
	return Out;
}

TArray<FString> AAircraftPawn::GetDebrief() const
{
	TArray<FString> L;
	const double Now = GetWorld()->GetTimeSeconds();
	FString Dep, DepRwy;
	double DLat, DLon;
	if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		Mode->GetDeparture(Dep, DepRwy, DLat, DLon);
	}
	const bool bFromFinal = FParse::Value(FCommandLine::Get(), TEXT("Approach="), DLat);
	L.Add(FString::Printf(TEXT("%s, %s to %s"), *GetType().Name, bFromFinal ? TEXT("on final") : *(Dep + TEXT(" ") + DepRwy),
		LastLanding.Runway.IsEmpty() ? TEXT("an off-airport landing") : *LastLanding.Runway));
	const double End = StoppedAt > 0 ? StoppedAt : Now;
	FString Times = FString::Printf(TEXT("Flight time %s"), *HoursMinutes(End - (FirstMovedAt > 0 ? FirstMovedAt : 0.0)));
	if (AirborneAt > 0 && TouchdownAt > AirborneAt)
	{
		Times += FString::Printf(TEXT(", airborne %s"), *HoursMinutes(TouchdownAt - AirborneAt));
	}
	if (FuelAtStart > 0)
	{
		Times += FString::Printf(TEXT(", fuel used %.0f kg"), FuelAtStart - GetFuelKg());
	}
	L.Add(Times);
	L.Add(FString::Printf(TEXT("Load factor %.2f to %.2f g, steepest bank %.0f degrees"), MinG, MaxG, SteepestBank));
	TArray<FString> Warn;
	for (const TPair<FString, int32>& W : WarningCounts)
	{
		Warn.Add(W.Value > 1 ? FString::Printf(TEXT("%s (%d times)"), *W.Key, W.Value) : W.Key);
	}
	L.Add(Warn.IsEmpty() ? FString(TEXT("No warnings or alerts")) : TEXT("Alerts heard: ") + FString::Join(Warn, TEXT(", ")));
	if (LastLanding.Time >= 0)
	{
		L.Add(LastLanding.bOnRunway
			? FString::Printf(TEXT("Touchdown at %.0f fpm and %.0f kt, %.0f m past the threshold, %.1f m %s of the centreline"), LastLanding.Fpm, LastLanding.Kts,
				LastLanding.Along, FMath::Abs(LastLanding.Cross), LastLanding.Cross >= 0 ? TEXT("right") : TEXT("left"))
			: FString::Printf(TEXT("Touchdown at %.0f fpm and %.0f kt, off the runway"), LastLanding.Fpm, LastLanding.Kts));
		const FLandingScore Sc = ScoreLanding();
		L.Add(FString::Printf(TEXT("Landing score %d of 100, grade %s (sink %d/40, touchdown zone %d/30, centreline %d/20, speed %d/10)"),
			Sc.Total, *Sc.Grade, Sc.Sink, Sc.Zone, Sc.Centre, Sc.Speed));
		L.Add(TEXT("Notes: ") + Sc.Notes);
	}
	return L;
}

void AAircraftPawn::WriteLogbook()
{
	if (bLogged || bReplaying)
	{
		return;
	}
	bLogged = true;
	FString Dep, DepRwy;
	double DLat, DLon;
	if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		Mode->GetDeparture(Dep, DepRwy, DLat, DLon);
	}
	if (FParse::Value(FCommandLine::Get(), TEXT("Approach="), DLat))
	{
		Dep = TEXT("final");
	}
	FString To = LastLanding.Runway;
	To.Split(TEXT(" "), &To, nullptr);
	const double Now = GetWorld()->GetTimeSeconds();
	const FLandingScore Sc = ScoreLanding();
	const FString Row = FString::Printf(TEXT("%s,%s,%s,%s,%.0f,%.0f,%.0f,%.0f,%d,%s\n"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M")), *GetType().Id, *Dep,
		To.IsEmpty() ? TEXT("off-airport") : *To, (Now - FMath::Max(0.0, FirstMovedAt)) / 60.0, AirborneAt > 0 && TouchdownAt > AirborneAt ? (TouchdownAt - AirborneAt) / 60.0 : 0.0,
		FuelAtStart > 0 ? FuelAtStart - GetFuelKg() : 0.0, LastLanding.Fpm, Sc.Total, *Sc.Grade);
	const FString Path = LogbookPath();
	if (!FPaths::FileExists(Path))
	{
		FFileHelper::SaveStringToFile(TEXT("date,aircraft,from,to,block_min,air_min,fuel_kg,landing_fpm,score,grade\n"), *Path);
	}
	FFileHelper::SaveStringToFile(Row, *Path, FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
	UE_LOG(LogSession, Display, TEXT("Logbook: %s"), *Row.TrimEnd());
}

TArray<FString> AAircraftPawn::ReadLogbook(int32 Max, double& TotalHours)
{
	TotalHours = 0;
	TArray<FString> Lines, Out;
	FFileHelper::LoadFileToStringArray(Lines, *LogbookPath());
	for (int32 I = Lines.Num() - 1; I >= 1; --I)
	{
		TArray<FString> C;
		Lines[I].ParseIntoArray(C, TEXT(","), false);
		if (C.Num() < 10)
		{
			continue;
		}
		TotalHours += FCString::Atod(*C[4]) / 60.0;
		if (Out.Num() < Max)
		{
			const int32 Block = FCString::Atoi(*C[4]);
			Out.Add(FString::Printf(TEXT("%s  %s  %s to %s  %d:%02d  %s fpm  %s (%s)"), *C[0], *C[1], *C[2], *C[3], Block / 60, Block % 60, *C[7], *C[8], *C[9]));
		}
	}
	return Out;
}

bool AAircraftPawn::WriteRecording(FString& OutPath) const
{
	if (Recording.Num() < 4 || bReplaying)
	{
		return false;
	}
	// The setup flags first, so a replay starts at the same airport with the same weather and time.
	FString Text = TEXT("# ") + AFlightSimGameMode::SetupFlagsOf(FCommandLine::Get()) + TEXT("\n");
	Text += TEXT("t,lat,lon,height_m,alt_ft,agl_ft,cas_kt,gs_kt,vs_fps,heading,pitch,roll,qx,qy,qz,qw,gear,throttle,flap,flap_pos\n");
	for (const FRecSample& R : Recording)
	{
		Text += FString::Printf(TEXT("%.2f,%.7f,%.7f,%.2f,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%.5f,%.5f,%.5f,%.5f,%.2f,%.3f,%d,%.3f\n"), R.T, R.Lat, R.Lon, R.HeightM,
			R.AltFt, R.AglFt, R.Cas, R.Gs, R.VsFps, R.Heading, R.Pitch, R.Roll, R.Local.X, R.Local.Y, R.Local.Z, R.Local.W, R.Gear, R.Throttle, R.Flap, R.FlapPos);
	}
	IFileManager::Get().MakeDirectory(*FlightsDir(), true);
	OutPath = FlightsDir() / TEXT("Last.fsrec");
	const bool bOk = FFileHelper::SaveStringToFile(Text, *OutPath);
	FFileHelper::SaveStringToFile(Text, *(FlightsDir() / FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H%M.fsrec"))));
	UE_LOG(LogSession, Display, TEXT("Recorder: wrote %d samples (%.0f s) to %s"), Recording.Num(), Recording.Last().T, *OutPath);
	return bOk;
}

void AAircraftPawn::LoadReplay(const FString& Path)
{
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *Path);
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("t,")))
		{
			continue;
		}
		TArray<FString> C;
		Line.ParseIntoArray(C, TEXT(","), false);
		if (C.Num() < 20)
		{
			continue;
		}
		FRecSample R;
		auto D = [&](int32 I) { return FCString::Atod(*C[I]); };
		R.T = float(D(0));
		R.Lat = D(1);
		R.Lon = D(2);
		R.HeightM = D(3);
		R.AltFt = D(4);
		R.AglFt = D(5);
		R.Cas = D(6);
		R.Gs = D(7);
		R.VsFps = D(8);
		R.Heading = float(D(9));
		R.Pitch = float(D(10));
		R.Roll = float(D(11));
		R.Local = FQuat4f(float(D(12)), float(D(13)), float(D(14)), float(D(15)));
		R.Gear = float(D(16));
		R.Throttle = float(D(17));
		R.Flap = FCString::Atoi(*C[18]);
		R.FlapPos = float(D(19));
		ReplayData.Add(R);
	}
	bReplaying = ReplayData.Num() > 1;
	UE_LOG(LogSession, Display, TEXT("Replay: %d samples, %.0f s, from %s"), ReplayData.Num(), GetReplayLength(), *Path);
}

void AAircraftPawn::UpdateReplay(float DeltaSeconds)
{
	const ACesiumGeoreference* Georef = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!Georef || ReplayData.Num() < 2)
	{
		return;
	}
	FDM->bManualStep = true;   // JSBSim stays where it is
	ReplayT = FMath::Min(ReplayT + DeltaSeconds, GetReplayLength());
	int32 Hi = Algo::LowerBound(ReplayData, float(ReplayT), [](const FRecSample& R, float T) { return R.T < T; });
	Hi = FMath::Clamp(Hi, 1, ReplayData.Num() - 1);
	const FRecSample& A = ReplayData[Hi - 1];
	const FRecSample& B = ReplayData[Hi];
	const double F = FMath::Clamp((ReplayT - A.T) / FMath::Max(0.01, double(B.T - A.T)), 0.0, 1.0);
	auto Lerp = [F](double X, double Y) { return X + (Y - X) * F; };
	const FVector Loc = Georef->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(Lerp(A.Lon, B.Lon), Lerp(A.Lat, B.Lat), Lerp(A.HeightM, B.HeightM)));
	const FQuat Local = FQuat::Slerp(FQuat(A.Local), FQuat(B.Local), F);
	SetActorLocationAndRotation(Loc, EsuAt(Georef, Loc) * Local);
	FAircraftState& S = FDM->AircraftState;
	S.Latitude = Lerp(A.Lat, B.Lat);
	S.Longitude = Lerp(A.Lon, B.Lon);
	S.AltitudeASLFt = Lerp(A.AltFt, B.AltFt);
	S.AltitudeAGLFt = Lerp(A.AglFt, B.AglFt);
	S.CalibratedAirSpeedKts = Lerp(A.Cas, B.Cas);
	S.GroundSpeedKts = Lerp(A.Gs, B.Gs);
	S.AltitudeRateFtps = Lerp(A.VsFps, B.VsFps);
	S.FlapPosition = Lerp(A.FlapPos, B.FlapPos);
	S.LocalEulerAngles = FRotator(Lerp(A.Pitch, B.Pitch), A.Heading + FMath::FindDeltaAngleDegrees(A.Heading, B.Heading) * F, Lerp(A.Roll, B.Roll));
	FDM->Commands.GearDown = B.Gear;
	Throttle = Lerp(A.Throttle, B.Throttle);
	FlapDetent = B.Flap;
	static double NextReplayLog = 0;
	if (ReplayT >= NextReplayLog || ReplayT < NextReplayLog - 20.0)
	{
		NextReplayLog = ReplayT + 10.0;
		const FVector Now = Georef->TransformUnrealPositionToLongitudeLatitudeHeight(GetActorLocation());
		UE_LOG(LogSession, Log, TEXT("Replay %.0f of %.0f s: %.5f, %.5f, %.0f ft, %.0f kt (aircraft at %.5f, %.5f, %.0f m, yaw %.1f)"), ReplayT, GetReplayLength(),
			S.Latitude, S.Longitude, S.AltitudeASLFt, S.CalibratedAirSpeedKts, Now.Y, Now.X, Now.Z, GetActorRotation().Yaw);
	}
}

bool AAircraftPawn::SaveFlight(FString& OutPath) const
{
	const ACesiumGeoreference* Georef = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!Georef || bReplaying)
	{
		return false;
	}
	const FAircraftState& S = FDM->AircraftState;
	const FVector Llh = Georef->TransformUnrealPositionToLongitudeLatitudeHeight(GetActorLocation());
	TArray<FString> L;
	L.Add(TEXT("args=") + AFlightSimGameMode::SetupFlagsOf(FCommandLine::Get()));
	L.Add(FString::Printf(TEXT("lat=%.8f"), Llh.Y));
	L.Add(FString::Printf(TEXT("lon=%.8f"), Llh.X));
	L.Add(FString::Printf(TEXT("height=%.2f"), Llh.Z));
	L.Add(FString::Printf(TEXT("heading=%.2f"), S.LocalEulerAngles.Yaw));
	L.Add(FString::Printf(TEXT("cas=%.1f"), S.CalibratedAirSpeedKts));
	L.Add(FString::Printf(TEXT("vs=%.1f"), S.AltitudeRateFtps * 60.0));
	L.Add(FString::Printf(TEXT("onground=%d"), IsOnGround() ? 1 : 0));
	L.Add(FString::Printf(TEXT("fuel=%.0f"), GetFuelKg()));
	L.Add(FString::Printf(TEXT("flap=%d"), FlapDetent));
	L.Add(FString::Printf(TEXT("flappos=%.3f"), FlapDetentsDeg.Num() && FlapDetentsDeg.Last() > 0 ? S.FlapPosition / FlapDetentsDeg.Last() : 0.0));
	L.Add(FString::Printf(TEXT("gear=%.0f"), FDM->Commands.GearDown));
	L.Add(FString::Printf(TEXT("throttle=%.3f"), Throttle));
	L.Add(FString::Printf(TEXT("ap=%d"), AP.bOn ? 1 : 0));
	L.Add(FString::Printf(TEXT("at=%d"), AP.bAutoThrottle ? 1 : 0));
	L.Add(FString::Printf(TEXT("ap_alt=%.0f"), AP.AltitudeFt));
	L.Add(FString::Printf(TEXT("ap_hdg=%.0f"), AP.HeadingDeg));
	L.Add(FString::Printf(TEXT("ap_spd=%.0f"), AP.SpeedKts));
	L.Add(FString::Printf(TEXT("ap_lnav=%d"), AP.bLnav ? 1 : 0));
	L.Add(FString::Printf(TEXT("ap_vnav=%d"), AP.bVnav ? 1 : 0));
	L.Add(TEXT("saved=") + FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M")));
	IFileManager::Get().MakeDirectory(*FlightsDir(), true);
	OutPath = FlightsDir() / TEXT("Saved.flight");
	const bool bOk = FFileHelper::SaveStringToFile(FString::Join(L, TEXT("\n")) + TEXT("\n"), *OutPath);
	UE_LOG(LogSession, Display, TEXT("Saved the flight to %s: %.5f, %.5f, %.0f ft, %.0f kt"), *OutPath, Llh.Y, Llh.X, S.AltitudeASLFt, S.CalibratedAirSpeedKts);
	return bOk;
}

void AAircraftPawn::SetResumeStart(const TMap<FString, FString>& Saved)
{
	Resume = Saved;
	auto D = [&](const TCHAR* K, double Def) { const FString* V = Saved.Find(K); return V ? FCString::Atod(**V) : Def; };
	const bool bGround = D(TEXT("onground"), 0) > 0.5;
	FDM->StartOnGround = bGround;
	if (!bGround)
	{
		FDM->InitialCalibratedAirSpeedKts = D(TEXT("cas"), 250);
		// The flight path angle from the saved climb or descent, within what the trim can hold.
		const double GsFpm = FMath::Max(1.0, D(TEXT("cas"), 250)) * 101.27;
		FDM->InitialFlightPathAngleDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan(D(TEXT("vs"), 0) / GsFpm)), -4.0, 4.0);
		FDM->FlapPositionAtStart = D(TEXT("flappos"), 0);
		FDM->bStartWithGearDown = D(TEXT("gear"), 0) > 0.5;
	}
}

void AAircraftPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	FString Path;
	if (!bFlightTest || FParse::Param(FCommandLine::Get(), TEXT("RecordTest")) || FParse::Param(FCommandLine::Get(), TEXT("SaveTest")))
	{
		WriteRecording(Path);
	}
	Super::EndPlay(Reason);
}
