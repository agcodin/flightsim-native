// The cockpit screens' parts that the flight deck's panels drive: each EFIS panel's settings on its
// own ND (modes, map filters, terrain, weather radar, bearing pointers, TCAS), the PFD's flight
// director, the engine display, the lower display's system pages, and the cabin's announcements
// and the printer that the audio and aisle stand panels ask for.

#include "FlightSimHUD.h"
#include "AircraftPawn.h"
#include "AircraftSystems.h"
#include "AircraftTypes.h"
#include "AirportActor.h"
#include "GeoData.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "JSBSimMovementComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
const FLinearColor White(0.95f, 0.95f, 0.95f);
const FLinearColor Green(0.2f, 0.95f, 0.35f);
const FLinearColor Amber(1.0f, 0.7f, 0.1f);
const FLinearColor Magenta(1.0f, 0.3f, 1.0f);
const FLinearColor Cyan(0.3f, 0.85f, 1.0f);
const FLinearColor Dim(0.55f, 0.55f, 0.6f);

double Wrap180(double Deg)
{
	return FMath::Fmod(Deg + 540.0, 360.0) - 180.0;
}

// "DN 5", "0" or "UP 10" from the radar's tilt knob, in degrees up.
double TiltDeg(const FString& Name)
{
	const double V = FCString::Atod(*Name.RightChop(Name.Find(TEXT(" ")) + 1));
	return Name.StartsWith(TEXT("DN")) ? -V : Name.StartsWith(TEXT("UP")) ? V : 0.0;
}
}

AFlightSimHUD::FNdOptions AFlightSimHUD::NdOptions(const AAircraftPawn* Plane, int32 Side) const
{
	FNdOptions O;
	if (Side < 0)
	{
		return O;
	}
	const TCHAR* Efis = Side ? TEXT("EFIS CONTROL R") : TEXT("EFIS CONTROL L");
	const FString Mode = Plane->GetCockpitPositionNameOn(Efis, TEXT("MODE"));
	if (Mode.IsEmpty())
	{
		return O;   // no EFIS panel on this deck
	}
	O.Mode = Mode.Left(3);
	O.bCtr = Mode.EndsWith(TEXT("CTR"));
	auto On = [&](const TCHAR* N) { return Plane->GetCockpitPositionOn(Efis, N) == 1; };
	O.bWxr = On(TEXT("WXR"));
	O.bSta = On(TEXT("STA"));
	O.bWpt = On(TEXT("WPT"));
	O.bArpt = On(TEXT("ARPT"));
	O.bData = On(TEXT("DATA"));
	O.bPos = On(TEXT("POS"));
	O.bTerr = On(TEXT("TERR"));
	O.Pointer[0] = Plane->GetCockpitPositionNameOn(Efis, TEXT("VOR/ADF L"));
	O.Pointer[1] = Plane->GetCockpitPositionNameOn(Efis, TEXT("VOR/ADF R"));
	const FString Xpdr = Plane->GetCockpitPositionNameOn(TEXT("TRANSPONDER"), TEXT("XPDR MODE"));
	O.bTcas = Xpdr.IsEmpty() || Xpdr.StartsWith(TEXT("TA"));
	O.bTrue = Plane->GetCockpitPositionNameOn(TEXT("GND PROX"), TEXT("HDG REF")) == TEXT("TRUE");
	return O;
}

TArray<const FNavaid*> AFlightSimHUD::NearestNavaids(double Lat, double Lon, bool bVor, int32 Count)
{
	TArray<TPair<double, const FNavaid*>> Found;
	for (const FNavaid* N : FNavaidDatabase::Get().Near(Lat, Lon, 200000.0))
	{
		if (N->IsVor() == bVor && (bVor || N->Type.Contains(TEXT("NDB"))))
		{
			double Brg;
			Found.Add({ AAircraftPawn::GreatCircle(Lat, Lon, N->Lat, N->Lon, Brg), N });
		}
	}
	Found.Sort([](const TPair<double, const FNavaid*>& A, const TPair<double, const FNavaid*>& B) { return A.Key < B.Key; });
	TArray<const FNavaid*> Out;
	for (int32 K = 0; K < FMath::Min(Count, Found.Num()); ++K)
	{
		Out.Add(Found[K].Value);
	}
	return Out;
}

void AFlightSimHUD::DrawNdTerrain(const AAircraftPawn* Plane, int32 Side, const FBox2D& Box, double RangeM, TFunctionRef<FVector2D(double, double)> ToScreen, double PxPerM)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	if (!Plane->FDM->FallbackGroundHeight)
	{
		return;
	}
	// The ground's heights on an 18 by 18 grid round the aircraft, looked up again every 4 s or
	// when the aircraft has moved a tenth of the range: the terrain server's tiles are slow to sample.
	FTerrainCache& C = TerrainCache[FMath::Clamp(Side, 0, 1)];
	const double Now = GetWorld()->GetRealTimeSeconds();
	double Brg;
	const bool bMoved = AAircraftPawn::GreatCircle(C.Lat, C.Lon, St.Latitude, St.Longitude, Brg) > RangeM * 0.1;
	const int32 N = 18;
	const double Span = RangeM * 2.4, Cell = Span / N;
	if (Now - C.At > 4.0 || bMoved || C.RangeM != RangeM)
	{
		C.At = Now;
		C.Lat = St.Latitude;
		C.Lon = St.Longitude;
		C.RangeM = RangeM;
		C.Samples.Reset();
		const double CosLat = FMath::Cos(FMath::DegreesToRadians(St.Latitude));
		for (int32 I = 0; I < N; ++I)
		{
			for (int32 J = 0; J < N; ++J)
			{
				const double NorthM = (I + 0.5) * Cell - Span / 2, EastM = (J + 0.5) * Cell - Span / 2;
				const double Lat = St.Latitude + NorthM / 110540.0, Lon = St.Longitude + EastM / (111320.0 * CosLat);
				const double MslFt = (Plane->FDM->FallbackGroundHeight(Lat, Lon) - FGeoid::Height(Lat, Lon)) * 3.28084;
				C.Samples.Add(FVector(Lat, Lon, MslFt));
			}
		}
	}
	const double AltFt = St.AltitudeASLFt - FGeoid::Height(St.Latitude, St.Longitude) * 3.28084;
	const double Px = Cell * PxPerM;
	for (const FVector& P : C.Samples)
	{
		const double Rel = P.Z - AltFt;
		if (Rel < -2000.0 || P.Z < 50.0)
		{
			continue;   // well below, or the sea
		}
		const FLinearColor Col = Rel > 2000.0 ? FLinearColor(0.75f, 0.08f, 0.05f, 0.55f) : Rel > -500.0 ? FLinearColor(0.75f, 0.5f, 0.05f, 0.5f) : FLinearColor(0.1f, 0.5f, 0.15f, 0.45f);
		const FVector2D At = ToScreen(P.X, P.Y);
		const FBox2D Sq = FBox2D(At - FVector2D(Px, Px) * 0.5, At + FVector2D(Px, Px) * 0.5).Overlap(Box);
		if (Sq.bIsValid && Sq.GetSize().X > 0 && Sq.GetSize().Y > 0)
		{
			DrawRect(Col, Sq.Min.X, Sq.Min.Y, Sq.GetSize().X, Sq.GetSize().Y);
		}
	}
	Text(TEXT("TERR"), Amber, Box.Max.X - 8 * S, Box.Max.Y - 22 * S, GEngine->GetSmallFont(), false, true);
}

void AFlightSimHUD::DrawWeatherRadar(const AAircraftPawn* Plane, int32 Side, const FBox2D& Box, const FVector2D& At, double PxPerM, double RangeM, double HdgDeg)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	auto Knob = [&](const TCHAR* N) { return Plane->GetCockpitPositionNameOn(TEXT("WEATHER RADAR"), N); };
	const FString Mode = Knob(TEXT("WXR MODE")), GainName = Knob(TEXT("WXR GAIN")), TiltName = Knob(TEXT("WXR TILT"));
	const bool bTest = Plane->GetCockpitPositionOn(TEXT("WEATHER RADAR"), TEXT("WXR TEST")) == 1;
	const bool bMapMode = Mode == TEXT("MAP"), bTurb = Mode == TEXT("WX+T");
	const double Tilt = TiltDeg(TiltName);
	static const TPair<const TCHAR*, double> Gains[] = { { TEXT("MIN"), 0.4 }, { TEXT("-2"), 0.6 }, { TEXT("-1"), 0.8 }, { TEXT("CAL"), 1.0 }, { TEXT("+1"), 1.25 }, { TEXT("+2"), 1.5 }, { TEXT("MAX"), 2.0 } };
	double Gain = 1.0;
	for (const TPair<const TCHAR*, double>& G : Gains)
	{
		Gain = GainName == G.Key ? G.Value : Gain;
	}
	// The weather's precipitation (-Precip=, from the METAR's weather group): thunderstorms paint
	// red cores, rain and snow green and amber. Clear air gives nothing back.
	static const FString Precip = [] { FString P; FParse::Value(FCommandLine::Get(), TEXT("Precip="), P); return P.ToUpper(); }();
	const double Intensity = Precip.Contains(TEXT("TS")) ? 3.0 : Precip.Contains(TEXT("+")) ? 2.2 : Precip.Contains(TEXT("RA")) || Precip.Contains(TEXT("SN")) ? (Precip.Contains(TEXT("-")) ? 1.0 : 1.5)
		: Precip.Contains(TEXT("DZ")) ? 0.6 : 0.0;
	const double TopFt = 10000.0 + 9000.0 * Intensity;
	const double AltFt = St.AltitudeASLFt;
	const int32 Az = 40, Bins = 26;
	const double Sweep = 120.0;
	for (int32 B = 0; B < Bins; ++B)
	{
		const double D = RangeM * (B + 0.5) / Bins;
		const double Cell = FMath::Max(3.0 * S, D * FMath::DegreesToRadians(Sweep / Az) * PxPerM);
		const double CellR = RangeM / Bins * PxPerM;
		// The beam's centre and half width (1.8 degrees) at this distance.
		const double BeamFt = AltFt + D * 3.28084 * FMath::Tan(FMath::DegreesToRadians(Tilt)), HalfFt = D * 3.28084 * FMath::Tan(FMath::DegreesToRadians(1.8));
		const bool bGroundHit = BeamFt - HalfFt < 0.0;
		for (int32 A = 0; A < Az; ++A)
		{
			const double Rel = -Sweep / 2 + Sweep * (A + 0.5) / Az;
			double Level = 0.0;
			if (bTest)
			{
				// The test pattern: bands of each colour from near to far.
				const double F = (B + 0.5) / Bins;
				Level = F < 0.25 ? 0.0 : F < 0.45 ? 0.5 : F < 0.6 ? 0.85 : F < 0.75 ? 1.1 : F < 0.85 ? 1.4 : 0.0;
			}
			else
			{
				const double Brg = FMath::DegreesToRadians(St.LocalEulerAngles.Yaw + Rel);
				const double Lat = St.Latitude + D * FMath::Cos(Brg) / 110540.0;
				const double Lon = St.Longitude + D * FMath::Sin(Brg) / (111320.0 * FMath::Cos(FMath::DegreesToRadians(St.Latitude)));
				const FVector2D Q(Lat * 30.0, Lon * 30.0);
				if (Intensity > 0 && BeamFt - HalfFt < TopFt)
				{
					// Cells a few miles across, fixed over the ground.
					const double F = FMath::PerlinNoise2D(Q) * 0.75 + FMath::PerlinNoise2D(Q * 2.7 + FVector2D(13.1, 7.7)) * 0.35;
					Level = FMath::Max(0.0, F + 0.15) * Intensity * Gain;
				}
				if (bGroundHit || bMapMode)
				{
					// Ground returns where the beam hits the ground, and everywhere in MAP mode.
					const double G = (FMath::PerlinNoise2D(Q * 9.0) * 0.5 + 0.5) * Gain * (bMapMode ? 1.0 : 0.9);
					Level = FMath::Max(Level, bMapMode ? G * 1.05 : G - 0.2);
				}
			}
			if (Level < 0.35)
			{
				continue;
			}
			const FLinearColor Col = bTurb && Level >= 1.3 ? FLinearColor(0.85f, 0.15f, 0.85f, 0.75f) : Level >= 1.0 ? FLinearColor(0.85f, 0.1f, 0.05f, 0.7f)
				: Level >= 0.7 ? FLinearColor(0.9f, 0.75f, 0.05f, 0.65f) : FLinearColor(0.1f, 0.6f, 0.15f, 0.6f);
			const double Ang = FMath::DegreesToRadians(St.LocalEulerAngles.Yaw + Rel - HdgDeg);
			const FVector2D P = At + FVector2D(FMath::Sin(Ang), -FMath::Cos(Ang)) * D * PxPerM;
			const FBox2D Sq = FBox2D(P - FVector2D(Cell, CellR) * 0.5, P + FVector2D(Cell, CellR) * 0.5).Overlap(Box);
			if (Sq.bIsValid && Sq.GetSize().X > 0 && Sq.GetSize().Y > 0)
			{
				DrawRect(Col, Sq.Min.X, Sq.Min.Y, Sq.GetSize().X, Sq.GetSize().Y);
			}
		}
	}
	// The radar's mode, tilt and gain along the bottom left, as the real ND shows them.
	const FString Sys = Knob(TEXT("WXR SYS"));
	FString Status = bTest ? FString(TEXT("WXR TEST")) : FString::Printf(TEXT("%s %+.0f"), bMapMode ? TEXT("MAP") : bTurb ? TEXT("WX+T") : TEXT("WX"), Tilt);
	if (GainName != TEXT("CAL") && !GainName.IsEmpty())
	{
		Status += TEXT(" VAR");
	}
	if (Sys == TEXT("R"))
	{
		Status += TEXT("  R");
	}
	Text(Status, Cyan, Box.Min.X + 8 * S, Box.Max.Y - 22 * S, GEngine->GetSmallFont());
}

void AFlightSimHUD::DrawNdOverlay(const AAircraftPawn* Plane, const FNdOptions& O, int32 Side, const FBox2D& Box, const FVector2D& At, double TopPx, double HdgDeg)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	UFont* Small = GEngine->GetSmallFont();
	UFont* Tiny = GEngine->GetTinyFont();
	const bool bPlan = O.Mode == TEXT("PLN");
	auto Dir = [&](double TrueDeg) { const double A = FMath::DegreesToRadians(TrueDeg - HdgDeg); return FVector2D(FMath::Sin(A), -FMath::Cos(A)); };
	// The compass round the aircraft: ticks every 5 degrees, numbers every 30, the selected heading's magenta bug.
	if (!bPlan)
	{
		// The numbers are magnetic (true with HDG REF at TRUE): magnetic D lies along true D + variation.
		const double Off = FMath::FindDeltaAngleDegrees(Plane->ToRef(St.LocalEulerAngles.Yaw), St.LocalEulerAngles.Yaw);
		for (int32 D = 0; D < 360; D += 5)
		{
			const FVector2D U = Dir(D + Off);
			const double Len = (D % 10 == 0 ? 12.0 : 6.0) * S;
			ClippedLine(At + U * TopPx, At + U * (TopPx - Len), Box, White, 1.5f);
			if (D % 30 == 0)
			{
				const FVector2D L = At + U * (TopPx - 26 * S);
				// Not straight ahead, where the heading readout sits over the arc.
				if (Box.ExpandBy(-10 * S).IsInside(L) && U.Y > -0.985)
				{
					Text(FString::FromInt(D / 10), White, L.X, L.Y - 8 * S, Small, true);
				}
			}
		}
		const FVector2D Bug = At + Dir(Plane->GetAutopilot().HeadingDeg) * TopPx;
		const FVector2D U = Dir(Plane->GetAutopilot().HeadingDeg), R(-U.Y, U.X);
		ClippedLine(Bug - R * 7 * S, Bug + R * 7 * S, Box, Magenta, 2.5f);
		ClippedLine(Bug - R * 7 * S, Bug - R * 7 * S + U * 8 * S, Box, Magenta, 2.5f);
		ClippedLine(Bug + R * 7 * S, Bug + R * 7 * S + U * 8 * S, Box, Magenta, 2.5f);
	}
	// APP: the localizer's course and deviation, and the glideslope's scale. VOR: the nearest VOR's
	// course deviation, with the selected heading as the course.
	if (O.Mode == TEXT("APP") || O.Mode == TEXT("VOR"))
	{
		const bool bApp = O.Mode == TEXT("APP");
		double Course = Plane->GetAutopilot().HeadingDeg, DevDots = 0, Gs = 0;
		bool bValid = false;
		FString Source;
		if (bApp && Plane->GetApproachRunway().bValid)
		{
			Course = Plane->GetApproachRunway().HeadingDeg;
			bValid = Plane->GetIlsDeviation(DevDots, Gs);
			Source = Plane->GetApproachRunway().Name;
		}
		else if (!bApp)
		{
			if (const TArray<const FNavaid*> V = NearestNavaids(St.Latitude, St.Longitude, true, 1); V.Num())
			{
				double Brg;
				const double Nm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, V[0]->Lat, V[0]->Lon, Brg) / 1852.0;
				DevDots = -Wrap180(Brg - Course) / 5.0;   // 5 degrees a dot, as a CDI on a VOR
				bValid = true;
				Source = FString::Printf(TEXT("%s %.1f NM"), *V[0]->Ident, Nm);
			}
		}
		const FVector2D U = Dir(Course), R(-U.Y, U.X);
		ClippedLine(At + U * TopPx * 0.85, At + U * TopPx * 0.3, Box, White, 2.0f);
		ClippedLine(At - U * TopPx * 0.85, At - U * TopPx * 0.3, Box, White, 2.0f);
		const double Dot = TopPx * 0.12;
		for (int32 K = -2; K <= 2; ++K)
		{
			if (K != 0)
			{
				const FVector2D P = At + R * K * Dot;
				ClippedLine(P - FVector2D(2, 2) * S, P + FVector2D(2, 2) * S, Box, White, 3.0f);
			}
		}
		if (bValid)
		{
			const FVector2D Off = R * -FMath::Clamp(DevDots, -2.5, 2.5) * Dot;
			ClippedLine(At + Off + U * TopPx * 0.28, At + Off - U * TopPx * 0.28, Box, Magenta, 3.0f);
		}
		if (bApp && bValid)
		{
			const FVector2D G(Box.Max.X - 20 * S, Box.GetCenter().Y);
			for (int32 K = -2; K <= 2; ++K)
			{
				DrawRect(K == 0 ? Amber : White, G.X - 3 * S, G.Y + K * 28 * S - 2 * S, 6 * S, 4 * S);
			}
			const FVector2D D = G + FVector2D(0, FMath::Clamp(Gs, -2.5, 2.5) * 28 * S);
			ClippedLine(D + FVector2D(-6, 0) * S, D + FVector2D(0, -6) * S, Box, Magenta, 2.0f);
			ClippedLine(D + FVector2D(0, -6) * S, D + FVector2D(6, 0) * S, Box, Magenta, 2.0f);
			ClippedLine(D + FVector2D(6, 0) * S, D + FVector2D(0, 6) * S, Box, Magenta, 2.0f);
			ClippedLine(D + FVector2D(0, 6) * S, D + FVector2D(-6, 0) * S, Box, Magenta, 2.0f);
		}
		Text(FString::Printf(TEXT("%s  CRS %03.0f"), bApp ? TEXT("ILS") : TEXT("VOR"), Plane->ToRef(Course)), Green, Box.Max.X - 8 * S, Box.Min.Y + 4 * S, Small, false, true);
		Text(bValid ? Source : FString(bApp ? TEXT("NO ILS") : TEXT("NO VOR")), bValid ? Green : Amber, Box.Max.X - 8 * S, Box.Min.Y + 22 * S, Small, false, true);
	}
	// The VOR/ADF switches' bearing pointers: the left one to the nearest station, the right (a
	// double line) to the next nearest.
	if (!bPlan)
	{
		for (int32 P = 0; P < 2; ++P)
		{
			if (O.Pointer[P] != TEXT("VOR") && O.Pointer[P] != TEXT("ADF"))
			{
				continue;
			}
			const bool bVor = O.Pointer[P] == TEXT("VOR");
			const TArray<const FNavaid*> Near = NearestNavaids(St.Latitude, St.Longitude, bVor, 2);
			const FLinearColor Col = bVor ? Green : Cyan;
			const double Ty = Box.Max.Y - 60 * S;
			const double Tx = P == 0 ? Box.Min.X + 8 * S : Box.Max.X - 8 * S;
			if (Near.Num() <= P)
			{
				Text(FString::Printf(TEXT("%s %s ---"), bVor ? TEXT("VOR") : TEXT("ADF"), P == 0 ? TEXT("L") : TEXT("R")), Col, Tx, Ty, Tiny, false, P == 1);
				continue;
			}
			const FNavaid* N = Near[P];
			double Brg;
			const double Nm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, N->Lat, N->Lon, Brg) / 1852.0;
			const FVector2D U = Dir(Brg), R(-U.Y, U.X);
			for (const double Off : P == 0 ? TArray<double>{ 0.0 } : TArray<double>{ -2.5, 2.5 })
			{
				const FVector2D O2 = R * Off * S;
				ClippedLine(At + O2 + U * TopPx * 0.95, At + O2 - U * TopPx * 0.95, Box, Col, 1.5f);
			}
			const FVector2D Tip = At + U * TopPx * 0.95;
			ClippedLine(Tip, Tip - U * 12 * S + R * 6 * S, Box, Col, 1.5f);
			ClippedLine(Tip, Tip - U * 12 * S - R * 6 * S, Box, Col, 1.5f);
			Text(FString::Printf(TEXT("%s %s"), bVor ? TEXT("VOR") : TEXT("ADF"), P == 0 ? TEXT("L") : TEXT("R")), Col, Tx, Ty, Tiny, false, P == 1);
			Text(FString::Printf(TEXT("%s %.1f"), *N->Ident, Nm), Col, Tx, Ty + 14 * S, Tiny, false, P == 1);
		}
	}
	// Status words: the mode, TCAS, and the source selectors beside each pilot's screens.
	Text(O.Mode + (O.bCtr ? TEXT(" CTR") : TEXT("")), Green, Box.Min.X + 8 * S, Box.Min.Y + 20 * S, Tiny);
	if (!O.bTcas)
	{
		Text(TEXT("TCAS OFF"), Amber, Box.Max.X - 8 * S, Box.GetCenter().Y + 60 * S, Small, false, true);
	}
	const TCHAR* Pilot = Side ? TEXT("FIRST OFFICER PANEL") : TEXT("CAPTAIN PANEL");
	double Y = Box.Min.Y + 40 * S;
	for (const TPair<const TCHAR*, const TCHAR*>& Sel : { TPair<const TCHAR*, const TCHAR*>(TEXT("NAV SOURCE"), TEXT("NAV ALTN")),
		TPair<const TCHAR*, const TCHAR*>(TEXT("FMC SEL"), Side ? TEXT("FMC L") : TEXT("FMC R")), TPair<const TCHAR*, const TCHAR*>(TEXT("DSPL CTRL"), TEXT("DSPL ALTN")) })
	{
		if (Plane->GetCockpitPositionOn(Pilot, Sel.Key) == 1)
		{
			Text(Sel.Value, Amber, Box.Min.X + 8 * S, Y, Tiny);
			Y += 14 * S;
		}
	}
}

void AFlightSimHUD::DrawFlightDirector(const AAircraftPawn* Plane, const FBox2D& Att)
{
	const FAircraftState& St = Plane->FDM->AircraftState;
	const FVector2D C = Att.GetCenter();
	// The air data source switch: the PFD says when it's flying on the alternate source.
	if (Plane->GetCockpitPositionOn(TEXT("CAPTAIN PANEL"), TEXT("AIR DATA ATT")) == 1)
	{
		Text(TEXT("ALTN AIR DATA"), Amber, Att.Min.X + 8 * S, Att.Max.Y - 26 * S, GEngine->GetSmallFont());
	}
	// The G1000 has its own command bars, and a deck without an F/D switch shows none.
	const int32 Fd = Plane->GetCockpitPosition(TEXT("F/D"));
	if (Plane->GetType().Cockpit.Layout == ECockpitLayout::C172G1000 || Fd != 0)
	{
		return;
	}
	const FAutopilot& AP = Plane->GetAutopilot();
	const double Yaw = St.LocalEulerAngles.Yaw, Roll = St.LocalEulerAngles.Roll, Pitch = St.LocalEulerAngles.Pitch;
	const double Vs = St.AltitudeRateFtps * 60.0;
	double Loc = 0, Gs = 0;
	const bool bIls = AP.bApproach && Plane->GetIlsDeviation(Loc, Gs);
	// Roll: the bank that turns onto the selected heading (or the localizer, 10 degrees of
	// intercept a dot), 25 degrees at most.
	double TrackDeg = AP.HeadingDeg;
	if (bIls && Plane->GetApproachRunway().bValid)
	{
		TrackDeg = Plane->GetApproachRunway().HeadingDeg - FMath::Clamp(Loc, -3.0, 3.0) * 10.0;
	}
	const bool bGround = St.AltitudeAGLFt < 20.0;
	const double RollCmd = bGround ? 0.0 : FMath::Clamp(Wrap180(TrackDeg - Yaw) * 1.5, -25.0, 25.0);
	// Pitch: 8 degrees up for the take-off; then the climb or descent that holds the glideslope,
	// the V/S wheel's rate or the selected altitude.
	const double AltFt = Plane->GetIndicatedAltFt();
	double VsWant = FMath::Clamp((AP.AltitudeFt - AltFt) * 2.0, -2500.0, 2500.0);
	if (Plane->GetVsSelFpm() != 0.0 && !AP.bVnav)
	{
		VsWant = (AP.AltitudeFt - AltFt) * Plane->GetVsSelFpm() > 0 ? Plane->GetVsSelFpm() : VsWant;
	}
	if (bIls && AP.bGlideslope)
	{
		VsWant = -St.GroundSpeedKts * 101.27 * FMath::Tan(FMath::DegreesToRadians(3.0)) - FMath::Clamp(Gs, -2.0, 2.0) * 300.0;
	}
	const double TasFpm = FMath::Max(St.TotalVelocityKts, 80.0) * 101.27;
	const double PitchCmd = bGround ? 8.0 : FMath::Clamp(Pitch + FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan((VsWant - Vs) / TasFpm)), -5.0, 5.0), -10.0, 20.0);
	const double Dx = FMath::Clamp((RollCmd - Roll) * 3.0, -90.0, 90.0) * S, Dy = FMath::Clamp((PitchCmd - Pitch) * 7.0, -90.0, 90.0) * S;
	ClippedLine(FVector2D(C.X + Dx, C.Y - 80 * S), FVector2D(C.X + Dx, C.Y + 80 * S), Att, Magenta, 3.0f * S);
	ClippedLine(FVector2D(C.X - 80 * S, C.Y - Dy), FVector2D(C.X + 80 * S, C.Y - Dy), Att, Magenta, 3.0f * S);
}

void AFlightSimHUD::DrawEicasBody(const AAircraftPawn* Plane)
{
	UFont* Small = GEngine->GetSmallFont();
	UFont* Medium = GEngine->GetMediumFont();
	DrawEnginePanel(Plane, FVector2D(150, 40) * S);
	DrawFuelBlock(Plane, FVector2D(462, 200) * S, 128 * S);
	// The warning or caution of the moment, as the engine display's alert list, then the
	// systems' cautions (amber) and memos (white).
	double Ay = 410 * S;
	if (!LastWarning.IsEmpty())
	{
		Text(LastWarning, FLinearColor(1.0f, 0.25f, 0.2f), 300 * S, Ay, Medium, true);
		Ay += 24 * S;
	}
	if (const FAircraftSystems* Sys = Plane->GetSystems())
	{
		for (const TPair<FString, bool>& M : Sys->Messages)
		{
			if (M.Value && Plane->AreCautionsCancelled())
			{
				continue;
			}
			if (Ay > 590 * S)
			{
				Text(TEXT("MORE ON STAT"), White, 300 * S, Ay, Small, true);
				break;
			}
			Text(M.Key, M.Value ? Amber : White, 300 * S, Ay, Small, true);
			Ay += 20 * S;
		}
	}
}

void AFlightSimHUD::DrawLowerPage(const AAircraftPawn* Plane, const FVector2D& Size)
{
	using FS = FAircraftSystems;
	UFont* Small = GEngine->GetSmallFont();
	UFont* Medium = GEngine->GetMediumFont();
	const FAircraftState& St = Plane->FDM->AircraftState;
	const FAircraftSystems* Sys = Plane->GetSystems();
	const FString& Page = Plane->GetLowerPage();
	double Y = 30 * S;
	Text(Page, White, 300 * S, 8 * S, Medium, true);
	auto Row = [&](double X, const FString& Label, const FString& Value, const FLinearColor& Col)
	{
		Text(Label, Dim, X, Y, Small);
		Text(Value, Col, X + 150 * S, Y, Small);
	};
	auto OnCol = [](bool b) { return b ? Green : Amber; };
	auto Box = [&](double X, double Yb, double W, const FString& Label, bool bLive)
	{
		Frame(FBox2D(FVector2D(X, Yb) * S, FVector2D(X + W, Yb + 34) * S), FLinearColor(0.02f, 0.02f, 0.025f));
		Text(Label, bLive ? Green : Dim, (X + W / 2) * S, (Yb + 8) * S, Small, true);
	};
	if (Page == TEXT("NAV") || Page == TEXT("COMM") || !Sys)
	{
		// The route, as the flight management page, and the radio, as the datalink page.
		Y = 40 * S;
		if (Page != TEXT("COMM"))
		{
			Text(TEXT("ROUTE"), Amber, 30 * S, Y, Small);
			Y += 26 * S;
			const TArray<FWaypoint>& Wps = Plane->GetRoute();
			for (int32 K = FMath::Max(0, Plane->GetActiveWaypoint()); K < Wps.Num() && Y < 300 * S; ++K)
			{
				Text(Wps[K].Name, K == Plane->GetActiveWaypoint() ? Magenta : White, 40 * S, Y, Small);
				Y += 22 * S;
			}
			if (Wps.IsEmpty())
			{
				Text(TEXT("NO ROUTE"), White, 40 * S, Y, Small);
			}
			Y = 320 * S;
		}
		Text(TEXT("RADIO"), Amber, 30 * S, Y, Small);
		Y += 26 * S;
		for (const FString& Line : GetRadioLog(Page == TEXT("COMM") ? 22 : 10))
		{
			Text(Line.Left(52), FLinearColor(0.75f, 0.9f, 1.0f), 30 * S, Y, Small);
			Y += 22 * S;
		}
		return;
	}
	if (Page == TEXT("ENG"))
	{
		const UJSBSimMovementComponent* FDM = Plane->FDM;
		for (int32 E = 0; E < FMath::Min(2, FDM->EngineStates.Num()); ++E)
		{
			const double X = E == 0 ? 60 : 330;
			Y = 70 * S;
			const FEngineState& Es = FDM->EngineStates[E];
			Text(E == 0 ? TEXT("ENG L") : TEXT("ENG R"), White, (X + 90) * S, Y, Medium, true);
			Y += 40 * S;
			Row(X * S, TEXT("N1"), FString::Printf(TEXT("%.1f %%"), Es.N1), White);
			Y += 26 * S;
			Row(X * S, TEXT("N2"), FString::Printf(TEXT("%.1f %%"), Es.N2), White);
			Y += 26 * S;
			Row(X * S, TEXT("FUEL"), Es.CutOff ? FString(TEXT("CUTOFF")) : FString(TEXT("RUN")), Es.CutOff ? Amber : Green);
			Y += 26 * S;
			Row(X * S, TEXT("STARTER"), Sys->bStarter[E] ? FString(TEXT("ENGAGED")) : FString(TEXT("off")), Sys->bStarter[E] ? Magenta : Dim);
			Y += 26 * S;
			Row(X * S, TEXT("REVERSER"), Es.Reversed ? FString(TEXT("DEPLOYED")) : FString(TEXT("stowed")), Es.Reversed ? Amber : Dim);
			Y += 26 * S;
			Row(X * S, TEXT("FUEL PRESS"), Sys->bFuelPress[E] ? FString(TEXT("NORM")) : FString(TEXT("LOW")), OnCol(Sys->bFuelPress[E]));
		}
		Y = 330 * S;
		Row(60 * S, TEXT("FUEL FLOW"), FString::Printf(TEXT("%.0f KG/H"), Plane->GetFuelFlowKgH()), White);
		return;
	}
	if (Page == TEXT("ELEC"))
	{
		// Sources along the top, the buses below, green when live.
		const bool bRun[2] = { Plane->FDM->EngineStates.Num() > 0 && Plane->FDM->EngineStates[0].Running, Plane->FDM->EngineStates.Num() > 1 && Plane->FDM->EngineStates[1].Running };
		Box(30, 60, 120, TEXT("GEN L"), bRun[0] && Sys->On(FS::GenL));
		Box(170, 60, 120, TEXT("APU GEN"), Sys->bApuRunning && Sys->On(FS::ApuGen));
		Box(310, 60, 120, TEXT("EXT PWR"), Sys->bExtAvailable && (Sys->On(FS::ExtPwrPri) || Sys->On(FS::ExtPwrSec)));
		Box(450, 60, 120, TEXT("GEN R"), bRun[1] && Sys->On(FS::GenR));
		Box(30, 130, 120, TEXT("BACKUP L"), Sys->bBackupOn[0]);
		Box(450, 130, 120, TEXT("BACKUP R"), Sys->bBackupOn[1]);
		Box(100, 220, 160, TEXT("AC BUS L"), Sys->bAcBus[0]);
		Box(340, 220, 160, TEXT("AC BUS R"), Sys->bAcBus[1]);
		Box(100, 300, 160, TEXT("DC BUS"), Sys->bDc);
		Box(340, 300, 160, TEXT("MAIN BATTERY"), Sys->On(FS::Battery));
		Box(100, 380, 160, TEXT("BUS TIE L"), Sys->On(FS::BusTieL));
		Box(340, 380, 160, TEXT("BUS TIE R"), Sys->On(FS::BusTieR));
		return;
	}
	if (Page == TEXT("HYD"))
	{
		const TCHAR* Names[3] = { TEXT("L"), TEXT("C"), TEXT("R") };
		for (int32 K = 0; K < 3; ++K)
		{
			const double X = 40 + K * 190;
			Box(X, 60, 150, FString::Printf(TEXT("SYS %s"), Names[K]), Sys->bHyd[K]);
			Text(FString::Printf(TEXT("%.0f PSI"), Sys->HydPsi[K]), OnCol(Sys->bHyd[K]), (X + 75) * S, 110 * S, Medium, true);
		}
		Y = 180 * S;
		Row(40 * S, TEXT("ENG PUMP L"), Sys->On(FS::EngPumpL) ? (Sys->Fault(FS::EngPumpL) ? TEXT("FAULT") : TEXT("ON")) : TEXT("OFF"), OnCol(Sys->On(FS::EngPumpL) && !Sys->Fault(FS::EngPumpL)));
		Y += 24 * S;
		Row(40 * S, TEXT("ELEC C1 / C2"), FString::Printf(TEXT("%s / %s"), Sys->On(FS::ElecPumpC1) ? TEXT("ON") : TEXT("OFF"), Sys->On(FS::ElecPumpC2) ? TEXT("ON") : TEXT("OFF")), White);
		Y += 24 * S;
		Row(40 * S, TEXT("ENG PUMP R"), Sys->On(FS::EngPumpR) ? (Sys->Fault(FS::EngPumpR) ? TEXT("FAULT") : TEXT("ON")) : TEXT("OFF"), OnCol(Sys->On(FS::EngPumpR) && !Sys->Fault(FS::EngPumpR)));
		Y += 24 * S;
		Row(40 * S, TEXT("RAM AIR TURBINE"), Sys->bRat ? FString(TEXT("DEPLOYED")) : FString(TEXT("stowed")), Sys->bRat ? Amber : Dim);
		Y += 24 * S;
		Row(40 * S, TEXT("FLIGHT CONTROLS"), FString::Printf(TEXT("%.0f %%"), Sys->ControlPower * 100.0), OnCol(Sys->ControlPower > 0.99));
		return;
	}
	if (Page == TEXT("FUEL"))
	{
		const TCHAR* Tanks[3] = { TEXT("MAIN L"), TEXT("CENTER"), TEXT("MAIN R") };
		const int32 Tank[3] = { 0, 2, 1 };
		for (int32 K = 0; K < 3; ++K)
		{
			const double X = 40 + K * 190;
			Box(X, 70, 150, Tanks[K], true);
			Text(FString::Printf(TEXT("%.1f T"), Plane->GetTankKg(Tank[K]) / 1000.0), White, (X + 75) * S, 120 * S, Medium, true);
		}
		Y = 190 * S;
		auto Pump = [&](const TCHAR* L, int32 Sw) { Row(40 * S, L, Sys->On(Sw) ? FString(TEXT("ON")) : FString(TEXT("OFF")), OnCol(Sys->On(Sw))); Y += 24 * S; };
		Pump(TEXT("FWD PUMP L"), FS::FwdPumpL);
		Pump(TEXT("AFT PUMP L"), FS::AftPumpL);
		Pump(TEXT("CTR PUMP L"), FS::CtrPumpL);
		Pump(TEXT("CTR PUMP R"), FS::CtrPumpR);
		Pump(TEXT("FWD PUMP R"), FS::FwdPumpR);
		Pump(TEXT("AFT PUMP R"), FS::AftPumpR);
		Row(40 * S, TEXT("CROSSFEED"), Sys->On(FS::XfeedFwd) || Sys->On(FS::XfeedAft) ? FString(TEXT("OPEN")) : FString(TEXT("CLOSED")), White);
		Y += 24 * S;
		Row(40 * S, TEXT("TOTAL"), FString::Printf(TEXT("%.1f T"), Plane->GetFuelKg() / 1000.0), White);
		Y += 24 * S;
		Row(40 * S, TEXT("JETTISON"), Plane->IsJettisoning() ? FString(TEXT("IN PROGRESS")) : FString(TEXT("off")), Plane->IsJettisoning() ? Amber : Dim);
		return;
	}
	if (Page == TEXT("AIR"))
	{
		// The ducts left to right, the packs below, the cabin's pressure and temperatures.
		Box(40, 60, 150, TEXT("DUCT L"), Sys->bDuct[0]);
		Box(225, 60, 150, TEXT("DUCT C (APU)"), Sys->bDuct[1]);
		Box(410, 60, 150, TEXT("DUCT R"), Sys->bDuct[2]);
		Box(40, 120, 150, TEXT("PACK L"), Sys->bPack[0]);
		Box(410, 120, 150, TEXT("PACK R"), Sys->bPack[1]);
		const int32 IslnL = Plane->GetCockpitPosition(TEXT("ISLN L")), IslnR = Plane->GetCockpitPosition(TEXT("ISLN R"));
		Text(IslnL == 0 ? TEXT("X") : TEXT("="), IslnL == 0 ? Amber : Green, 207 * S, 68 * S, Medium, true);
		Text(IslnR == 0 ? TEXT("X") : TEXT("="), IslnR == 0 ? Amber : Green, 392 * S, 68 * S, Medium, true);
		Y = 190 * S;
		Row(40 * S, TEXT("CABIN ALT"), FString::Printf(TEXT("%.0f FT"), Sys->CabinAltFt), Sys->CabinAltFt > 10000.0 ? FLinearColor::Red : White);
		Y += 24 * S;
		Row(40 * S, TEXT("CABIN RATE"), FString::Printf(TEXT("%+.0f FPM"), Sys->CabinRateFpm), White);
		Y += 24 * S;
		Row(40 * S, TEXT("OUTFLOW"), FString::Printf(TEXT("%.0f %% OPEN"), Sys->Outflow * 100.0), White);
		Y += 24 * S;
		Row(40 * S, TEXT("LANDING ALT"), Plane->GetCockpitPositionNameOn(TEXT("PRESSURIZATION"), TEXT("LANDING ALT")), White);
		Y += 34 * S;
		const TCHAR* Zones[3] = { TEXT("FLT DECK"), TEXT("CABIN"), TEXT("AFT CARGO") };
		const TCHAR* Knobs[3] = { TEXT("TEMP FLT DECK"), TEXT("TEMP CABIN"), TEXT("TEMP CARGO") };
		for (int32 Z = 0; Z < 3; ++Z)
		{
			Row(40 * S, Zones[Z], FString::Printf(TEXT("%.0f C   (%s)"), Sys->ZoneC[Z], *Plane->GetCockpitPositionNameOn(TEXT("AIR CONDITIONING"), Knobs[Z])), White);
			Y += 24 * S;
		}
		return;
	}
	if (Page == TEXT("DOOR"))
	{
		// The doors stand open to what is at them on the stand: 1L and 2L to the jet bridges docked
		// there, 1R and 4R to the catering trucks, the holds to the loaders.
		const uint32 Svc = Plane->GetGroundServices();
		const bool bCatering = (Svc & AAirportActor::SvcCatering) != 0, bBaggage = (Svc & AAirportActor::SvcBaggage) != 0;
		Y = 70 * S;
		const TPair<const TCHAR*, bool> Doors[] = {
			{ TEXT("ENTRY 1L"), Plane->IsBridgeDocked(0) }, { TEXT("ENTRY 1R"), bCatering }, { TEXT("ENTRY 2L"), Plane->IsBridgeDocked(1) }, { TEXT("ENTRY 2R"), false },
			{ TEXT("ENTRY 3L"), false }, { TEXT("ENTRY 3R"), false }, { TEXT("ENTRY 4L"), false }, { TEXT("ENTRY 4R"), bCatering },
			{ TEXT("FWD CARGO"), bBaggage }, { TEXT("AFT CARGO"), bBaggage } };
		FString OpenList;
		for (const TPair<const TCHAR*, bool>& Door : Doors)
		{
			OpenList += Door.Value ? FString(Door.Key) + TEXT(" ") : FString();
		}
		static FString LastOpen = TEXT("?");
		if (OpenList != LastOpen)
		{
			LastOpen = OpenList;
			UE_LOG(LogTemp, Log, TEXT("DOOR page: open %s"), OpenList.IsEmpty() ? TEXT("none") : *OpenList);
		}
		for (const TPair<const TCHAR*, bool>& Door : Doors)
		{
			const TCHAR* D = Door.Key;
			const bool bOpen = Door.Value;
			Row(60 * S, D, bOpen ? FString(TEXT("OPEN")) : FString(TEXT("CLOSED")), bOpen ? Amber : Green);
			Y += 24 * S;
		}
		Y += 10 * S;
		const FString Fd = Plane->GetCockpitPositionNameOn(TEXT("AFT BULKHEAD"), TEXT("FLIGHT DECK DOOR"));
		Row(60 * S, TEXT("FLT DECK DOOR"), Fd, Fd == TEXT("UNLOCKED") ? Amber : Green);
		return;
	}
	if (Page == TEXT("GEAR"))
	{
		const TArray<FGear>& Gears = Plane->FDM->Gears;
		Y = 70 * S;
		const TCHAR* Names[3] = { TEXT("NOSE"), TEXT("LEFT MAIN"), TEXT("RIGHT MAIN") };
		for (int32 K = 0; K < FMath::Min(3, Gears.Num()); ++K)
		{
			const double P = Gears[K].NormalizedPosition;
			Row(60 * S, Names[K], P > 0.99 ? FString(TEXT("DOWN")) : P < 0.01 ? FString(TEXT("UP")) : FString(TEXT("IN TRANSIT")), P > 0.99 ? Green : P < 0.01 ? White : Amber);
			Y += 26 * S;
		}
		Y += 10 * S;
		Row(60 * S, TEXT("PARKING BRAKE"), Plane->FDM->Commands.ParkingBrake > 0.5 ? FString(TEXT("SET")) : FString(TEXT("off")), Plane->FDM->Commands.ParkingBrake > 0.5 ? Amber : Dim);
		Y += 26 * S;
		Row(60 * S, TEXT("AUTOBRAKE"), AAircraftPawn::AutobrakeName(Plane->GetAutobrake()), White);
		Y += 26 * S;
		Row(60 * S, TEXT("NOSEWHEEL TILLER"), FString::Printf(TEXT("%+.0f DEG"), Plane->GetTillerDeg()), White);
		Y += 26 * S;
		// Brake temperatures, amber from 300 C, and the fuse plugs that melt at 500 C.
		for (int32 Sd = 0; Sd < 2; ++Sd)
		{
			const double C = Plane->GetBrakeC(Sd);
			Row(60 * S, Sd == 0 ? TEXT("BRAKE TEMP L") : TEXT("BRAKE TEMP R"),
				Plane->IsFusePlugMelted(Sd) ? FString::Printf(TEXT("%.0f C  FUSE PLUG"), C) : FString::Printf(TEXT("%.0f C"), C), C > 300.0 || Plane->IsFusePlugMelted(Sd) ? Amber : White);
			Y += 26 * S;
		}
		return;
	}
	if (Page == TEXT("FCTL"))
	{
		Y = 70 * S;
		Row(60 * S, TEXT("AILERON L / R"), FString::Printf(TEXT("%+.1f / %+.1f DEG"), St.LeftAileronPosition, St.RightAileronPosition), White);
		Y += 26 * S;
		Row(60 * S, TEXT("ELEVATOR"), FString::Printf(TEXT("%+.1f DEG"), St.ElevatorPosition), White);
		Y += 26 * S;
		Row(60 * S, TEXT("RUDDER"), FString::Printf(TEXT("%+.1f DEG"), St.RudderPosition), White);
		Y += 26 * S;
		Row(60 * S, TEXT("SPOILERS"), FString::Printf(TEXT("%.2f"), FMath::Max(St.SpoilersPosition, St.SpeedBrakePosition)), White);
		Y += 26 * S;
		Row(60 * S, TEXT("FLAPS"), FString::Printf(TEXT("%.0f DEG"), St.FlapPosition), White);
		Y += 26 * S;
		Row(60 * S, TEXT("STAB TRIM"), FString::Printf(TEXT("%+.2f"), -Plane->FDM->Commands.PitchTrim), White);
		Y += 26 * S;
		Row(60 * S, TEXT("RUDDER TRIM"), FString::Printf(TEXT("%+.2f"), Plane->FDM->Commands.YawTrim), White);
		return;
	}
	if (Page == TEXT("STAT"))
	{
		Y = 60 * S;
		Row(40 * S, TEXT("APU"), FString::Printf(TEXT("%.0f %%"), Sys->ApuN), Sys->bApuRunning ? Green : White);
		Y += 24 * S;
		Row(40 * S, TEXT("HYD L C R"), FString::Printf(TEXT("%.0f  %.0f  %.0f"), Sys->HydPsi[0], Sys->HydPsi[1], Sys->HydPsi[2]), White);
		Y += 24 * S;
		Row(40 * S, TEXT("CABIN ALT"), FString::Printf(TEXT("%.0f FT"), Sys->CabinAltFt), White);
		Y += 34 * S;
		// Every status message, cautions included, as the status page keeps them.
		for (const TPair<FString, bool>& M : Sys->Messages)
		{
			if (Y > 580 * S)
			{
				break;
			}
			Text(M.Key, M.Value ? Amber : White, 40 * S, Y, Small);
			Y += 20 * S;
		}
		return;
	}
	if (Page == TEXT("CHKL"))
	{
		// The before take-off checklist, ticked from the aircraft's state.
		Text(TEXT("BEFORE TAKEOFF"), White, 300 * S, 50 * S, Small, true);
		Y = 90 * S;
		auto Item = [&](const TCHAR* L, bool bDone)
		{
			Text(bDone ? TEXT("OK") : TEXT("--"), bDone ? Green : White, 50 * S, Y, Small);
			Text(L, bDone ? Green : White, 100 * S, Y, Small);
			Y += 26 * S;
		};
		Item(TEXT("FLAPS SET"), Plane->GetFlapDetent() > 0);
		Item(TEXT("PARKING BRAKE RELEASED"), Plane->FDM->Commands.ParkingBrake < 0.5);
		Item(TEXT("AUTOBRAKE SET"), Plane->GetAutobrake() != 0);
		Item(TEXT("TRANSPONDER TA/RA"), Plane->GetCockpitPositionNameOn(TEXT("TRANSPONDER"), TEXT("XPDR MODE")) == TEXT("TA/RA"));
		Item(TEXT("LANDING LIGHTS ON"), Sys->On(FS::LandingL) || Sys->On(FS::LandingR));
		Item(TEXT("STROBE LIGHTS ON"), Sys->On(FS::Strobe));
		Item(TEXT("SEATBELTS ON"), Plane->GetCockpitPositionNameOn(TEXT(""), TEXT("SEATBELTS")) == TEXT("ON"));
		Item(TEXT("FLIGHT DECK DOOR LOCKED"), Plane->GetCockpitPositionNameOn(TEXT("AFT BULKHEAD"), TEXT("FLIGHT DECK DOOR")) != TEXT("UNLOCKED"));
		return;
	}
	if (Page == TEXT("CAM"))
	{
		// No camera is fitted to this aircraft.
		Text(TEXT("NO VIDEO"), White, Size.X / 2, Size.Y / 2 - 10 * S, Medium, true);
		return;
	}
}

void AFlightSimHUD::ServeCabinAndPrinter(AAircraftPawn* Plane)
{
	// The cabin's answers and the evacuation horn, spoken at once, and shown in the radio log.
	TArray<FString>& Lines = Plane->GetCabinSpeech();
	const double Now = GetWorld()->GetTimeSeconds();
	for (const FString& L : Lines)
	{
		// At the audio panels' interphone volume.
		FProcHandle Proc = Speak(L, FString(), Plane->GetVolume() * Plane->GetInterphoneVolume());
		if (Proc.IsValid())
		{
			FPlatformProcess::CloseProc(Proc);
		}
		AtcMessages.Add_GetRef({ TEXT("CABIN"), L, FString(), Now, true }).SpokenAt = Now;
	}
	Lines.Reset();
	// PRINTER: the radio log and the route to Saved/Printer, as the flight deck printer gives them.
	if (Plane->GetPrintCount() != PrintSeen)
	{
		PrintSeen = Plane->GetPrintCount();
		FString Out = FString::Printf(TEXT("FLIGHT DECK PRINTER  %s\n\nROUTE\n"), *FDateTime::UtcNow().ToString(TEXT("%Y-%m-%d %H:%M UTC")));
		for (const FWaypoint& W : Plane->GetRoute())
		{
			Out += FString::Printf(TEXT("  %-8s %9.4f %10.4f %s\n"), *W.Name, W.Lat, W.Lon, W.AltitudeFt > 0 ? *FString::Printf(TEXT("%.0f FT"), W.AltitudeFt) : TEXT(""));
		}
		Out += TEXT("\nDATALINK AND RADIO\n");
		for (const FString& L : GetRadioLog(100))
		{
			Out += TEXT("  ") + L + TEXT("\n");
		}
		const FString File = FPaths::ProjectSavedDir() / TEXT("Printer") / FString::Printf(TEXT("printout-%d.txt"), PrintSeen);
		FFileHelper::SaveStringToFile(Out, *File);
		UE_LOG(LogTemp, Log, TEXT("Printer: %s"), *File);
		AtcMessages.Add_GetRef({ TEXT("PRINTER"), FString::Printf(TEXT("Printed to Saved/Printer/printout-%d.txt"), PrintSeen), FString(), Now, true }).SpokenAt = Now;
	}
}
