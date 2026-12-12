#include "FlightPlan.h"

#include "GeoData.h"

namespace
{
	double Bearing(double Lat1, double Lon1, double Lat2, double Lon2)
	{
		double B;
		AAircraftPawn::GreatCircle(Lat1, Lon1, Lat2, Lon2, B);
		return FMath::Fmod(B + 360.0, 360.0);
	}

	double DistNm(double Lat1, double Lon1, double Lat2, double Lon2)
	{
		double B;
		return AAircraftPawn::GreatCircle(Lat1, Lon1, Lat2, Lon2, B) / 1852.0;
	}

	/** The point Nm nautical miles from Lat/Lon on BearingDeg (great circle). */
	void Destination(double Lat, double Lon, double BearingDeg, double Nm, double& OutLat, double& OutLon)
	{
		const double D = Nm * 1852.0 / Geo::EarthRadiusM;
		const double P1 = FMath::DegreesToRadians(Lat), L1 = FMath::DegreesToRadians(Lon), B = FMath::DegreesToRadians(BearingDeg);
		const double P2 = FMath::Asin(FMath::Sin(P1) * FMath::Cos(D) + FMath::Cos(P1) * FMath::Sin(D) * FMath::Cos(B));
		const double L2 = L1 + FMath::Atan2(FMath::Sin(B) * FMath::Sin(D) * FMath::Cos(P1), FMath::Cos(D) - FMath::Sin(P1) * FMath::Sin(P2));
		OutLat = FMath::RadiansToDegrees(P2);
		OutLon = FMath::Fmod(FMath::RadiansToDegrees(L2) + 540.0, 360.0) - 180.0;
	}

	double FieldElevation(const FAirport& A)
	{
		double Sum = 0;
		int32 N = 0;
		for (const FRunway& R : A.Runways)
		{
			for (const FRunwayEnd& E : R.Ends)
			{
				if (E.ElevationFt != 0)
				{
					Sum += E.ElevationFt;
					++N;
				}
			}
		}
		return N ? Sum / N : 0.0;
	}

	/** The longest runway's end whose course (landing or taking off from it) is nearest WantDeg. */
	void PickEnd(const FAirport& A, double WantDeg, int32& OutRunway, int32& OutEnd)
	{
		OutRunway = 0;
		for (int32 K = 1; K < A.Runways.Num(); ++K)
		{
			OutRunway = A.Runways[K].LengthM > A.Runways[OutRunway].LengthM ? K : OutRunway;
		}
		const FRunway& R = A.Runways[OutRunway];
		const double C0 = Bearing(R.Ends[0].Lat, R.Ends[0].Lon, R.Ends[1].Lat, R.Ends[1].Lon);
		OutEnd = FMath::Abs(FMath::FindDeltaAngleDegrees(C0, WantDeg)) <= 90.0 ? 0 : 1;
	}
}

bool FlightPlanner::Plan(const FString& From, const FString& To, const FString& DepRunway, double CruiseFt, FPlannedFlight& Out, FString& Error)
{
	const FAirport* Dep = FAirportDatabase::Get().Find(From.TrimStartAndEnd().ToUpper());
	const FAirport* Arr = FAirportDatabase::Get().Find(To.TrimStartAndEnd().ToUpper());
	if (!Dep || !Arr)
	{
		Error = FString::Printf(TEXT("No airport called %s"), *(!Dep ? From : To).ToUpper());
		return false;
	}
	if (Dep->Runways.IsEmpty() || Arr->Runways.IsEmpty() || Dep == Arr)
	{
		Error = Dep == Arr ? TEXT("Pick two different airports") : TEXT("One of the airports has no runways");
		return false;
	}
	Out = FPlannedFlight();
	Out.From = Dep->Icao;
	Out.To = Arr->Icao;
	const double Course = Bearing(Dep->Lat, Dep->Lon, Arr->Lat, Arr->Lon);
	Out.DistanceNm = DistNm(Dep->Lat, Dep->Lon, Arr->Lat, Arr->Lon);
	const double DepFt = FieldElevation(*Dep);
	Out.FieldFt = FieldElevation(*Arr);

	// The departure runway: the one named, else the longest turned towards the destination.
	int32 DepR = -1, DepE = 0;
	for (int32 K = 0; K < Dep->Runways.Num() && !DepRunway.IsEmpty(); ++K)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			if (Dep->Runways[K].Ends[E].Ident.Equals(DepRunway, ESearchCase::IgnoreCase))
			{
				DepR = K;
				DepE = E;
			}
		}
	}
	if (DepR < 0)
	{
		PickEnd(*Dep, Course, DepR, DepE);
	}
	const FRunway& DR = Dep->Runways[DepR];
	Out.DepIdent = DR.Ends[DepE].Ident;
	const double TakeoffCrs = Bearing(DR.Ends[DepE].Lat, DR.Ends[DepE].Lon, DR.Ends[1 - DepE].Lat, DR.Ends[1 - DepE].Lon);

	// The cruise level: from the distance (short hops stay low), by the semicircular rule.
	if (CruiseFt <= 0)
	{
		const double Ft = FMath::Clamp(FMath::RoundToDouble((Out.DistanceNm * 90.0 + 8000.0) / 1000.0) * 1000.0, 9000.0, 39000.0);
		int32 Thousands = int32(Ft / 1000.0);
		const bool bEast = Course < 180.0;
		if ((Thousands % 2 == 1) != bEast)
		{
			Thousands = Thousands >= 39 ? Thousands - 1 : Thousands + 1;
		}
		CruiseFt = Thousands * 1000.0;
	}
	Out.CruiseFt = CruiseFt;

	// Departure: straight out 6 NM past the far end, to 4,000 ft above the field (or cruise if lower).
	FWaypoint DepFix;
	Destination(DR.Ends[1 - DepE].Lat, DR.Ends[1 - DepE].Lon, TakeoffCrs, 6.0, DepFix.Lat, DepFix.Lon);
	DepFix.Name = Out.From.Right(3) + Out.DepIdent + TEXT("D6");
	DepFix.AltitudeFt = FMath::Min(CruiseFt, FMath::RoundToDouble((DepFt + 4000.0) / 100.0) * 100.0);
	Out.Route.Add(DepFix);

	// The arrival runway and its final course: the longest, at the end that needs the least turn
	// coming in from the departure side.
	PickEnd(*Arr, Course, Out.ArrRunway, Out.ArrEnd);
	const FRunway& AR = Arr->Runways[Out.ArrRunway];
	Out.ArrIdent = AR.Ends[Out.ArrEnd].Ident;
	Out.ThrLat = AR.Ends[Out.ArrEnd].Lat;
	Out.ThrLon = AR.Ends[Out.ArrEnd].Lon;
	Out.CourseDeg = Bearing(AR.Ends[Out.ArrEnd].Lat, AR.Ends[Out.ArrEnd].Lon, AR.Ends[1 - Out.ArrEnd].Lat, AR.Ends[1 - Out.ArrEnd].Lon);

	// En route: a VOR near the great circle about every 100 NM, from 40 NM out to 60 NM short.
	TSet<const FNavaid*> Used;
	double LastAlong = 0;
	const double TotalNm = DistNm(DepFix.Lat, DepFix.Lon, Arr->Lat, Arr->Lon);
	const double LegCourse = Bearing(DepFix.Lat, DepFix.Lon, Arr->Lat, Arr->Lon);
	const int32 Steps = FMath::FloorToInt32((TotalNm - 60.0) / 100.0);
	for (int32 K = 1; K <= Steps; ++K)
	{
		double SLat, SLon;
		Destination(DepFix.Lat, DepFix.Lon, LegCourse, TotalNm * K / (Steps + 1.0), SLat, SLon);
		const FNavaid* Best = nullptr;
		double BestScore = DBL_MAX;
		for (const FNavaid* N : FNavaidDatabase::Get().Near(SLat, SLon, 45.0 * 1852.0))
		{
			if (!N->IsVor() || Used.Contains(N))
			{
				continue;
			}
			const double Along = DistNm(DepFix.Lat, DepFix.Lon, N->Lat, N->Lon);
			if (Along <= LastAlong + 30.0 || Along > TotalNm - 50.0)
			{
				continue;   // no going back, and none crowding the arrival
			}
			const double Score = DistNm(SLat, SLon, N->Lat, N->Lon);
			if (Score < BestScore)
			{
				BestScore = Score;
				Best = N;
			}
		}
		if (Best)
		{
			Used.Add(Best);
			LastAlong = DistNm(DepFix.Lat, DepFix.Lon, Best->Lat, Best->Lon);
			FWaypoint W;
			W.Name = Best->Ident;
			W.Lat = Best->Lat;
			W.Lon = Best->Lon;
			Out.Route.Add(W);
		}
	}

	// Arrival: the VOR nearest a point 35 NM short of the airport on the way in (or that point
	// itself), at 9,000 ft above the field or the cruise level if lower. Short hops arrive lower.
	const FWaypoint& Before = Out.Route.Last();
	const double Inbound = Bearing(Before.Lat, Before.Lon, Arr->Lat, Arr->Lon);
	const double Short = FMath::Min(35.0, DistNm(Before.Lat, Before.Lon, Arr->Lat, Arr->Lon) * 0.6);
	FWaypoint ArrFix;
	Destination(Arr->Lat, Arr->Lon, Inbound + 180.0, Short, ArrFix.Lat, ArrFix.Lon);
	ArrFix.Name = Out.To.Right(3) + TEXT("ARR");
	double BestD = 20.0;
	for (const FNavaid* N : FNavaidDatabase::Get().Near(ArrFix.Lat, ArrFix.Lon, 20.0 * 1852.0))
	{
		const double D = DistNm(ArrFix.Lat, ArrFix.Lon, N->Lat, N->Lon);
		const double FromField = DistNm(Arr->Lat, Arr->Lon, N->Lat, N->Lon);
		if (N->IsVor() && !Used.Contains(N) && D < BestD && FromField > 15.0)
		{
			BestD = D;
			ArrFix.Name = N->Ident;
			ArrFix.Lat = N->Lat;
			ArrFix.Lon = N->Lon;
		}
	}
	ArrFix.AltitudeFt = FMath::Min(CruiseFt, FMath::RoundToDouble((Out.FieldFt + FMath::Clamp(Short * 260.0, 4000.0, 9000.0)) / 1000.0) * 1000.0);
	Out.Route.Add(ArrFix);
	Out.ArrivalFix = Out.Route.Num() - 1;

	FString Names;
	for (const FWaypoint& W : Out.Route)
	{
		Names += (Names.IsEmpty() ? TEXT("") : TEXT(" ")) + W.Name;
	}
	Out.Summary = FString::Printf(TEXT("%s %s  %s  vectors ILS %s %s\n%.0f NM, cruise %s"), *Out.From, *Out.DepIdent, *Names, *Out.To, *Out.ArrIdent,
		Out.DistanceNm, CruiseFt >= 18000.0 ? *FString::Printf(TEXT("FL%03.0f"), CruiseFt / 100.0) : *FString::Printf(TEXT("%.0f ft"), CruiseFt));
	return true;
}
