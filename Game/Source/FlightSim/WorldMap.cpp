#include "WorldMap.h"

#include "AircraftPawn.h"
#include "GeoData.h"
#include "JSBSimMovementComponent.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
	double Merc(double LatDeg)
	{
		const double Lat = FMath::DegreesToRadians(FMath::Clamp(LatDeg, -85.0, 85.0));
		return FMath::RadiansToDegrees(FMath::Loge(FMath::Tan(UE_DOUBLE_PI / 4 + Lat / 2)));
	}

	double InvMerc(double M)
	{
		return FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Exp(FMath::DegreesToRadians(M))) - UE_DOUBLE_PI / 2);
	}

	FVector UnitOf(double Lat, double Lon)
	{
		const double A = FMath::DegreesToRadians(Lat), O = FMath::DegreesToRadians(Lon);
		return FVector(FMath::Cos(A) * FMath::Cos(O), FMath::Cos(A) * FMath::Sin(O), FMath::Sin(A));
	}

	/** Points along the great circle from one place to another, every 2 degrees or so. */
	void GreatCircle(double LatA, double LonA, double LatB, double LonB, TArray<FVector2D>& LatLon)
	{
		const FVector A = UnitOf(LatA, LonA), B = UnitOf(LatB, LonB);
		const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.0, 1.0));
		const int32 N = FMath::Clamp(int32(FMath::RadiansToDegrees(Angle) / 2.0) + 1, 1, 90);
		for (int32 K = 0; K <= N; ++K)
		{
			const double T = double(K) / N;
			const FVector P = Angle < 1e-6 ? A : (FMath::Sin((1 - T) * Angle) * A + FMath::Sin(T * Angle) * B) / FMath::Sin(Angle);
			LatLon.Add(FVector2D(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(P.Z, -1.0, 1.0))), FMath::RadiansToDegrees(FMath::Atan2(P.Y, P.X))));
		}
	}

	FSlateFontInfo MapFont(int32 Size, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
	}

	const TCHAR* const ButtonNames[] = { TEXT("Follow aircraft"), TEXT("Whole route"), TEXT("Close") };
}

void SWorldMap::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	OnClose = InArgs._OnClose;
	Recentre();
}

AAircraftPawn* SWorldMap::Plane() const
{
	UWorld* W = World.Get();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AAircraftPawn>(PC->GetPawn()) : nullptr;
}

FVector2D SWorldMap::Project(double Lat, double Lon, const FVector2D& Size) const
{
	// The longitude nearest the centre, so a route over the date line stays in one piece.
	double D = FMath::Fmod(Lon - CentreLon + 540.0, 360.0) - 180.0;
	return FVector2D(Size.X / 2 + D * PxPerDeg, Size.Y / 2 - (Merc(Lat) - CentreMerc) * PxPerDeg);
}

void SWorldMap::Unproject(const FVector2D& Px, const FVector2D& Size, double& Lat, double& Lon) const
{
	Lon = CentreLon + (Px.X - Size.X / 2) / PxPerDeg;
	Lat = InvMerc(CentreMerc - (Px.Y - Size.Y / 2) / PxPerDeg);
}

FSlateRect SWorldMap::ButtonRect(int32 K, const FVector2D& Size) const
{
	const double W = 130, H = 28, Gap = 8;
	const double Right = Size.X - 12 - (2 - K) * (W + Gap);
	return FSlateRect(Right - W, 10, Right, 10 + H);
}

void SWorldMap::Recentre()
{
	bFollow = true;
	const AAircraftPawn* P = Plane();
	if (!P || !P->FDM)
	{
		return;
	}
	const FAircraftState& St = P->FDM->AircraftState;
	CentreLon = St.Longitude;
	CentreMerc = Merc(St.Latitude);
	PxPerDeg = 25;   // about 700 nm across a 1,200 pixel map at mid latitudes
}

void SWorldMap::Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime)
{
	const AAircraftPawn* P = Plane();
	if (!P || !P->FDM)
	{
		return;
	}
	const FAircraftState& St = P->FDM->AircraftState;
	TrackClock += DeltaTime;
	if (TrackClock >= 2.0 || Track.IsEmpty())
	{
		TrackClock = 0;
		const FVector2D Here(St.Latitude, St.Longitude);
		if (Track.IsEmpty() || FVector2D::Distance(Track.Last(), Here) > 0.02)
		{
			Track.Add(Here);
			if (Track.Num() > 20000)
			{
				Track.RemoveAt(0, 5000);
			}
		}
	}
	if (bFollow)
	{
		CentreLon = St.Longitude;
		CentreMerc = Merc(St.Latitude);
	}
}

int32 SWorldMap::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	auto Box = [&](const FVector2D& At, const FVector2D& Sz, const FLinearColor& C, int32 Layer)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Sz), FSlateLayoutTransform(FVector2f(At))), White, ESlateDrawEffect::None, C);
	};
	auto Lines = [&](const TArray<FVector2D>& Pts, const FLinearColor& C, float Thick, int32 Layer)
	{
		if (Pts.Num() >= 2)
		{
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Pts, ESlateDrawEffect::None, C, true, Thick);
		}
	};
	auto Label = [&](const FString& S, const FVector2D& At, const FSlateFontInfo& F, const FLinearColor& C, int32 Layer)
	{
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(400, 30), FSlateLayoutTransform(FVector2f(At))), S, F, ESlateDrawEffect::None, C);
	};
	auto OnScreen = [&](const FVector2D& P, double Margin) { return P.X > -Margin && P.Y > -Margin && P.X < Size.X + Margin && P.Y < Size.Y + Margin; };
	// A polyline in lat/lon, cut where it leaves the screen or jumps across it.
	auto GeoLines = [&](const TArray<FVector2D>& LatLon, const FLinearColor& C, float Thick, int32 Layer)
	{
		TArray<FVector2D> Run;
		for (const FVector2D& L : LatLon)
		{
			const FVector2D P = Project(L.X, L.Y, Size);
			if (!Run.IsEmpty() && (FMath::Abs(P.X - Run.Last().X) > Size.X * 0.75 || (!OnScreen(P, 2000) && !OnScreen(Run.Last(), 2000))))
			{
				Lines(Run, C, Thick, Layer);
				Run.Reset();
			}
			Run.Add(P);
		}
		Lines(Run, C, Thick, Layer);
	};

	// Sea and frame.
	Box(FVector2D::ZeroVector, Size, FLinearColor(0.015f, 0.04f, 0.08f, 1.0f), LayerId);
	// The grid: every 30 degrees far out, 10 nearer in, 5 and 1 close up.
	const double Step = PxPerDeg < 4 ? 30 : PxPerDeg < 15 ? 10 : PxPerDeg < 60 ? 5 : 1;
	double LatTop, LonLeft, LatBottom, LonRight;
	Unproject(FVector2D(0, 0), Size, LatTop, LonLeft);
	Unproject(Size, Size, LatBottom, LonRight);
	const FLinearColor GridC(0.25f, 0.4f, 0.55f, 0.35f);
	for (double Lon = FMath::FloorToDouble(LonLeft / Step) * Step; Lon <= LonRight; Lon += Step)
	{
		const double X = Size.X / 2 + (Lon - CentreLon) * PxPerDeg;
		Lines({ FVector2D(X, 0), FVector2D(X, Size.Y) }, GridC, 1.0f, LayerId + 1);
		const double Wrapped = FMath::Fmod(Lon + 540.0, 360.0) - 180.0;
		Label(FString::Printf(TEXT("%.0f%s"), FMath::Abs(Wrapped), Wrapped < 0 ? TEXT("W") : Wrapped > 0 ? TEXT("E") : TEXT("")), FVector2D(X + 3, Size.Y - 18), MapFont(8), GridC * 2.0f, LayerId + 1);
	}
	for (double Lat = FMath::Max(-80.0, FMath::FloorToDouble(LatBottom / Step) * Step); Lat <= FMath::Min(80.0, LatTop); Lat += Step)
	{
		const double Y = Project(Lat, CentreLon, Size).Y;
		Lines({ FVector2D(0, Y), FVector2D(Size.X, Y) }, GridC, 1.0f, LayerId + 1);
		Label(FString::Printf(TEXT("%.0f%s"), FMath::Abs(Lat), Lat < 0 ? TEXT("S") : Lat > 0 ? TEXT("N") : TEXT("")), FVector2D(4, Y + 2), MapFont(8), GridC * 2.0f, LayerId + 1);
	}

	// Airports: a dot each, brighter and bigger with a long runway, named when zoomed in.
	// Names: the long-runway airports from 15 pixels a degree, all of them from 120.
	const bool bNames = PxPerDeg >= 15;
	for (const FAirport& A : FAirportDatabase::Get().All())
	{
		const FVector2D P = Project(A.Lat, A.Lon, Size);
		if (!OnScreen(P, 4))
		{
			continue;
		}
		double Longest = 0;
		for (const FRunway& R : A.Runways)
		{
			Longest = FMath::Max(Longest, R.LengthM);
		}
		const bool bBig = Longest >= 3000.0, bHuge = Longest >= 3600.0;
		const double D = bBig ? 3.0 : 2.0;
		Box(P - FVector2D(D / 2, D / 2), FVector2D(D, D), bBig ? FLinearColor(0.75f, 0.8f, 0.7f, 0.9f) : FLinearColor(0.45f, 0.55f, 0.45f, 0.7f), LayerId + 2);
		if (bNames && (bHuge || (bBig && PxPerDeg >= 40) || PxPerDeg >= 120))
		{
			Label(A.Icao, P + FVector2D(4, -7), MapFont(7), FLinearColor(0.7f, 0.8f, 0.75f, 0.9f), LayerId + 2);
		}
	}

	const AAircraftPawn* Pl = Plane();
	if (Pl && Pl->FDM)
	{
		const FAircraftState& St = Pl->FDM->AircraftState;
		// The planned route: legs flown dim, the active leg bright, the rest magenta.
		const TArray<FWaypoint>& Route = Pl->GetRoute();
		const int32 Active = Pl->GetActiveWaypoint();
		for (int32 K = 0; K + 1 < Route.Num(); ++K)
		{
			TArray<FVector2D> Leg;
			GreatCircle(Route[K].Lat, Route[K].Lon, Route[K + 1].Lat, Route[K + 1].Lon, Leg);
			const bool bDone = K + 1 < Active, bNow = K + 1 == Active;
			GeoLines(Leg, bDone ? FLinearColor(0.6f, 0.3f, 0.6f, 0.5f) : bNow ? FLinearColor(1.0f, 0.35f, 1.0f) : FLinearColor(0.85f, 0.25f, 0.85f, 0.9f), bNow ? 3.0f : 2.0f, LayerId + 3);
		}
		// The departure and destination airports, joined to the ends of the route.
		const FAirport* From = FAirportDatabase::Get().Find(Pl->GetPlannedFrom());
		const FAirport* To = FAirportDatabase::Get().Find(Pl->GetPlannedTo());
		for (const FAirport* A : { From, To })
		{
			if (!A || Route.IsEmpty())
			{
				continue;
			}
			const FWaypoint& End = A == From ? Route[0] : Route.Last();
			TArray<FVector2D> Leg;
			GreatCircle(End.Lat, End.Lon, A->Lat, A->Lon, Leg);
			GeoLines(Leg, FLinearColor(0.85f, 0.25f, 0.85f, 0.9f), 2.0f, LayerId + 3);
			const FVector2D P = Project(A->Lat, A->Lon, Size);
			Box(P - FVector2D(5, 5), FVector2D(10, 10), FLinearColor(0.2f, 1.0f, 0.4f), LayerId + 4);
			Label(A->Icao + TEXT("  ") + (A->City.IsEmpty() ? A->Name : A->City), P + FVector2D(9, -9), MapFont(11, true), FLinearColor(0.4f, 1.0f, 0.55f), LayerId + 4);
		}
		if (Route.IsValidIndex(Active))
		{
			// From the aircraft to the waypoint it is flying to.
			TArray<FVector2D> ToNext;
			GreatCircle(St.Latitude, St.Longitude, Route[Active].Lat, Route[Active].Lon, ToNext);
			GeoLines(ToNext, FLinearColor(1.0f, 0.35f, 1.0f), 3.0f, LayerId + 3);
		}
		const bool bWpNames = PxPerDeg >= 6;
		for (int32 K = 0; K < Route.Num(); ++K)
		{
			const FVector2D P = Project(Route[K].Lat, Route[K].Lon, Size);
			if (!OnScreen(P, 10))
			{
				continue;
			}
			const FLinearColor C = K == Active ? FLinearColor(1.0f, 0.5f, 1.0f) : FLinearColor(0.9f, 0.6f, 0.9f, K < Active ? 0.5f : 1.0f);
			Lines({ P + FVector2D(0, -5), P + FVector2D(5, 0), P + FVector2D(0, 5), P + FVector2D(-5, 0), P + FVector2D(0, -5) }, C, 1.5f, LayerId + 4);
			if (bWpNames || Route[K].bAirport || K == Active)
			{
				Label(Route[K].Name, P + FVector2D(7, -8), MapFont(Route[K].bAirport ? 10 : 8, Route[K].bAirport), C, LayerId + 4);
			}
		}
		// The track flown.
		TArray<FVector2D> Flown = Track;
		Flown.Add(FVector2D(St.Latitude, St.Longitude));
		GeoLines(Flown, FLinearColor(1.0f, 0.85f, 0.3f, 0.8f), 1.5f, LayerId + 5);
		// The aircraft: an arrow along the true heading.
		const FVector2D Me = Project(St.Latitude, St.Longitude, Size);
		const double H = FMath::DegreesToRadians(St.LocalEulerAngles.Yaw);
		const FVector2D F(FMath::Sin(H), -FMath::Cos(H)), R(-F.Y, F.X);
		Lines({ Me + F * 14, Me - F * 9 + R * 9, Me - F * 4, Me - F * 9 - R * 9, Me + F * 14 }, FLinearColor(1.0f, 0.9f, 0.2f), 2.5f, LayerId + 6);

		// The readout: where, how high and fast, and what is left of the route.
		double RemainingNm = 0;
		if (Route.IsValidIndex(Active))
		{
			double Brg;
			RemainingNm = AAircraftPawn::GreatCircle(St.Latitude, St.Longitude, Route[Active].Lat, Route[Active].Lon, Brg) / 1852.0;
			for (int32 K = Active; K + 1 < Route.Num(); ++K)
			{
				RemainingNm += AAircraftPawn::GreatCircle(Route[K].Lat, Route[K].Lon, Route[K + 1].Lat, Route[K + 1].Lon, Brg) / 1852.0;
			}
			if (const FAirport* Dest = FAirportDatabase::Get().Find(Pl->GetPlannedTo()))
			{
				RemainingNm += AAircraftPawn::GreatCircle(Route.Last().Lat, Route.Last().Lon, Dest->Lat, Dest->Lon, Brg) / 1852.0;
			}
		}
		const FString Pos = FString::Printf(TEXT("%.2f%s %.2f%s    %.0f ft    %.0f kt ground    heading %03.0f"),
			FMath::Abs(St.Latitude), St.Latitude < 0 ? TEXT("S") : TEXT("N"), FMath::Abs(St.Longitude), St.Longitude < 0 ? TEXT("W") : TEXT("E"),
			St.AltitudeASLFt - FGeoid::Height(St.Latitude, St.Longitude) * 3.28084, St.GroundSpeedKts, FMath::Fmod(St.LocalEulerAngles.Yaw + 360.0, 360.0));
		FString RouteLine = TEXT("No flight plan: make one in the Flight panel.");
		if (Route.Num() >= 2)
		{
			const double Hours = St.GroundSpeedKts > 50.0 ? RemainingNm / St.GroundSpeedKts : 0.0;
			const FString A = Pl->GetPlannedFrom().IsEmpty() ? Route[0].Name : Pl->GetPlannedFrom(), B = Pl->GetPlannedTo().IsEmpty() ? Route.Last().Name : Pl->GetPlannedTo();
			RouteLine = FString::Printf(TEXT("%s to %s    next %s    %.0f nm to go%s"), *A, *B,
				Route.IsValidIndex(Active) ? *Route[Active].Name : TEXT("-"), RemainingNm,
				Hours > 0 ? *FString::Printf(TEXT(", %d:%02d at this speed"), int32(Hours), int32(FMath::Fmod(Hours, 1.0) * 60.0)) : TEXT(""));
		}
		Box(FVector2D(10, 10), FVector2D(560, 50), FLinearColor(0.02f, 0.03f, 0.05f, 0.85f), LayerId + 7);
		Label(Pos, FVector2D(18, 14), MapFont(10), FLinearColor(1.0f, 0.9f, 0.4f), LayerId + 8);
		Label(RouteLine, FVector2D(18, 34), MapFont(10), FLinearColor(1.0f, 0.6f, 1.0f), LayerId + 8);
	}

	// Buttons and help.
	for (int32 K = 0; K < 3; ++K)
	{
		const FSlateRect B = ButtonRect(K, Size);
		const bool bOn = K == 0 && bFollow;
		Box(FVector2D(B.Left, B.Top), FVector2D(B.GetSize()), bOn ? FLinearColor(0.2f, 0.55f, 0.75f) : FLinearColor(0.12f, 0.15f, 0.2f, 0.95f), LayerId + 7);
		const FSlateFontInfo F = MapFont(10, true);
		const FVector2D Tw = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(ButtonNames[K], F);
		Label(ButtonNames[K], FVector2D(B.Left + (B.GetSize().X - Tw.X) / 2, B.Top + (B.GetSize().Y - Tw.Y) / 2), F, FLinearColor::White, LayerId + 8);
	}
	Label(TEXT("Drag to move the map, scroll to zoom, double-click to follow the aircraft again."), FVector2D(Size.X - 470, 44), MapFont(9), FLinearColor(0.7f, 0.8f, 0.9f, 0.8f), LayerId + 8);
	return LayerId + 8;
}

FReply SWorldMap::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D Size = Geometry.GetLocalSize();
	for (int32 K = 0; K < 3; ++K)
	{
		if (ButtonRect(K, Size).ContainsPoint(Local))
		{
			if (K == 0)
			{
				bFollow = true;
			}
			else if (K == 1)
			{
				// Fit the whole route on screen.
				const AAircraftPawn* P = Plane();
				const TArray<FWaypoint>* Route = P ? &P->GetRoute() : nullptr;
				if (Route && Route->Num() >= 2)
				{
					double MinX = 1e9, MaxX = -1e9, MinY = 1e9, MaxY = -1e9;
					const double Lon0 = (*Route)[0].Lon;
					for (const FWaypoint& W : *Route)
					{
						const double X = Lon0 + FMath::Fmod(W.Lon - Lon0 + 540.0, 360.0) - 180.0, Y = Merc(W.Lat);
						MinX = FMath::Min(MinX, X); MaxX = FMath::Max(MaxX, X); MinY = FMath::Min(MinY, Y); MaxY = FMath::Max(MaxY, Y);
					}
					bFollow = false;
					CentreLon = (MinX + MaxX) / 2;
					CentreMerc = (MinY + MaxY) / 2;
					PxPerDeg = FMath::Clamp(FMath::Min((Size.X - 120) / FMath::Max(MaxX - MinX, 0.5), (Size.Y - 160) / FMath::Max(MaxY - MinY, 0.5)), 1.5, 400.0);
				}
			}
			else
			{
				OnClose.ExecuteIfBound();
			}
			return FReply::Handled();
		}
	}
	bDragging = true;
	bDragged = false;
	DragFrom = Local;
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SWorldMap::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bDragging && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SWorldMap::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bDragging)
	{
		return FReply::Unhandled();
	}
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D D = Local - DragFrom;
	if (!bDragged && D.Size() < 3.0)
	{
		return FReply::Handled();
	}
	bDragged = true;
	bFollow = false;
	CentreLon -= D.X / PxPerDeg;
	CentreLon = FMath::Fmod(CentreLon + 540.0, 360.0) - 180.0;
	CentreMerc = FMath::Clamp(CentreMerc + D.Y / PxPerDeg, -Merc(85.0), Merc(85.0));
	DragFrom = Local;
	return FReply::Handled();
}

FReply SWorldMap::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	// Zoom about the cursor: the place under it stays under it (unless following the aircraft).
	const FVector2D Size = Geometry.GetLocalSize();
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D Off = Local - Size / 2;
	const double Lon = CentreLon + Off.X / PxPerDeg, M = CentreMerc - Off.Y / PxPerDeg;
	PxPerDeg = FMath::Clamp(PxPerDeg * FMath::Pow(1.25, Event.GetWheelDelta()), 1.5, 2000.0);
	if (!bFollow)
	{
		CentreLon = Lon - Off.X / PxPerDeg;
		CentreMerc = M + Off.Y / PxPerDeg;
	}
	return FReply::Handled();
}

FReply SWorldMap::OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
	bFollow = true;
	return FReply::Handled();
}
