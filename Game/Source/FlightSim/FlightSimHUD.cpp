#include "FlightSimHUD.h"

#include "FlightSimGameMode.h"
#include "GeoData.h"

#include "AircraftPawn.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "JSBSimMovementComponent.h"

namespace
{
const FLinearColor White(0.95f, 0.95f, 0.95f);
const FLinearColor Green(0.2f, 0.95f, 0.35f);
const FLinearColor Amber(1.0f, 0.7f, 0.1f);
const FLinearColor Magenta(1.0f, 0.3f, 1.0f);
const FLinearColor Panel(0.02f, 0.03f, 0.05f, 0.55f);
const FLinearColor Sky(0.1f, 0.35f, 0.75f, 0.55f);
const FLinearColor Ground(0.45f, 0.28f, 0.1f, 0.55f);
}

void AFlightSimHUD::DrawHUD()
{
	Super::DrawHUD();
	const AAircraftPawn* Plane = Cast<AAircraftPawn>(GetOwningPawn());
	if (!Canvas || !Plane || !Plane->FDM)
	{
		return;
	}
	S = Canvas->ClipY / 1080.0;
	const FAircraftState& St = Plane->FDM->AircraftState;

	// Attitude window with the tapes either side and the heading tape below it.
	const FVector2D C(330.0 * S, Canvas->ClipY - 330.0 * S);
	const FBox2D Att(C - FVector2D(170, 150) * S, C + FVector2D(170, 150) * S);
	DrawAttitude(Plane, Att);
	DrawSpeedTape(St.CalibratedAirSpeedKts, FBox2D(FVector2D(Att.Min.X - 100 * S, Att.Min.Y), FVector2D(Att.Min.X - 12 * S, Att.Max.Y)));
	// JSBSim's altitude is above the WGS84 ellipsoid; the geoid turns it into height above sea level.
	DrawAltitudeTape(St.AltitudeASLFt - FGeoid::Height(St.Latitude, St.Longitude) * 3.28084, St.AltitudeRateFtps * 60.0,
		FBox2D(FVector2D(Att.Max.X + 12 * S, Att.Min.Y), FVector2D(Att.Max.X + 112 * S, Att.Max.Y)));
	DrawHeadingTape(FMath::Fmod(St.LocalEulerAngles.Yaw + 360.0, 360.0),
		FBox2D(FVector2D(Att.Min.X, Att.Max.Y + 42 * S), FVector2D(Att.Max.X, Att.Max.Y + 88 * S)));
	DrawEnginePanel(Plane, FVector2D(Canvas->ClipX - 330 * S, Canvas->ClipY - 330 * S));
	DrawIls(Plane, Att);
	double WindFrom, WindKts;
	Plane->GetWind(WindFrom, WindKts);
	if (WindKts >= 0.5)
	{
		// The wind at the aircraft, below the speed tape: from (degrees true) and knots.
		Text(FString::Printf(TEXT("WIND %03.0f/%.0f"), FMath::Fmod(WindFrom + 360.0, 360.0), WindKts), White,
			Att.Min.X - 100 * S, Att.Max.Y + 50 * S, GEngine->GetSmallFont());
	}
	DrawAutopilot(Plane, Att);

	if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		const FString Credits = Mode->Attribution();
		if (!Credits.IsEmpty())
		{
			Text(Credits, FLinearColor(1, 1, 1, 0.7f), Canvas->ClipX / 2, Canvas->ClipY - 22 * S, GEngine->GetSmallFont(), true);
		}
	}
}

void AFlightSimHUD::DrawAutopilot(const AAircraftPawn* Plane, const FBox2D& Att)
{
	const FAutopilot& AP = Plane->GetAutopilot();
	const FBox2D Box(FVector2D(Att.Min.X - 100 * S, Att.Min.Y - 84 * S), FVector2D(Att.Max.X + 112 * S, Att.Min.Y - 38 * S));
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
	FString LateralTarget = AP.bOn && !bLoc ? FString::Printf(TEXT("%03.0f"), AP.HeadingDeg) : FString();
	if (bLnav)
	{
		// The waypoint LNAV is flying to and how far it is.
		const FWaypoint& Wp = Plane->GetRoute()[Plane->GetActiveWaypoint()];
		const FAircraftState& St = Plane->FDM->AircraftState;
		double Brg;
		const double Nm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, Wp.Lat, Wp.Lon, Brg) / 1852.0;
		LateralTarget = FString::Printf(TEXT("%s %.1f NM"), *Wp.Name, Nm);
	}
	Column(1, !AP.bOn ? FString() : AP.bRollout ? TEXT("ROLLOUT") : bLoc ? TEXT("LOC") : bLnav ? TEXT("LNAV") : TEXT("HDG"), FString(), LateralTarget);
	Column(2, !AP.bOn ? FString() : AP.bFlare ? TEXT("FLARE") : AP.bGlideslope ? TEXT("G/S") : TEXT("ALT"),
		AP.bOn && AP.bApproach && !AP.bGlideslope ? TEXT("G/S") : FString(),
		AP.bOn && !AP.bGlideslope ? FString::Printf(TEXT("%.0f FT"), AP.AltitudeFt) : FString());
	Column(3, AP.bOn ? TEXT("AP") : FString(), FString(), AP.bOn && AP.bApproach ? Plane->GetApproachRunway().Name : FString());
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
		DrawRect(bLeftSky ? Sky : Ground, Box.Min.X, Top, Split - Box.Min.X, Hh + 0.5);
		DrawRect(bLeftSky ? Ground : Sky, Split, Top, Box.Max.X - Split, Hh + 0.5);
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
	// Vertical speed under the tape, rounded to 50 fpm like the real display.
	const double VS = FMath::RoundToDouble(FeetPerMin / 50.0) * 50.0;
	Text(FString::Printf(TEXT("V/S %+.0f"), VS), FMath::Abs(VS) > 6000 ? Amber : White, Box.Min.X, Box.Max.Y + 8 * S, GEngine->GetSmallFont());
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
	const FBox2D Box(O, O + FVector2D(300, 310) * S);
	Frame(Box, Panel);
	UFont* Small = GEngine->GetSmallFont();
	UFont* Medium = GEngine->GetMediumFont();
	// N1 bars, one per engine.
	Text(TEXT("N1"), White, O.X + 150 * S, O.Y + 10 * S, Small, true);
	for (int32 i = 0; i < FMath::Min(2, FDM->EngineStates.Num()); ++i)
	{
		const double N1 = FDM->EngineStates[i].N1;
		const double X = O.X + (60 + i * 130) * S, Top = O.Y + 34 * S, Hgt = 110 * S;
		DrawRect(FLinearColor(1, 1, 1, 0.15f), X, Top, 50 * S, Hgt);
		const double F = FMath::Clamp(N1 / 110.0, 0.0, 1.0);
		DrawRect(N1 > 100.5 ? Amber : Green, X, Top + Hgt * (1 - F), 50 * S, Hgt * F);
		Text(FString::Printf(TEXT("%.1f"), N1), White, X + 25 * S, Top + Hgt + 6 * S, Medium, true);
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
	Row(TEXT("SPEEDBRAKE"), FDM->Commands.SpeedBrake > 0.5 ? TEXT("EXTENDED") : TEXT("STOWED"), FDM->Commands.SpeedBrake > 0.5 ? Amber : White);
	Row(TEXT("PARKING BRAKE"), FDM->Commands.ParkingBrake > 0.5 ? TEXT("SET") : TEXT("OFF"), FDM->Commands.ParkingBrake > 0.5 ? Amber : White);
	if (Plane->IsPushingBack())
	{
		Row(TEXT("PUSHBACK TUG"), TEXT("PUSHING"), Magenta);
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
	DrawLine(A2.X, A2.Y, B2.X, B2.Y, Color, Thickness);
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
}
