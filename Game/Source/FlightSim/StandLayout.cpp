// Which stands an airport keeps, how far apart they are, and whether each is built for large or small
// airliners (FAirport::LayOutStands).

#include "AircraftTypes.h"
#include "AirportActor.h"
#include "GeoData.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** The biggest aircraft of each size, which every stand of that size has room for. */
	const FAircraftType& LargeType()
	{
		return FAircraftType::Find(TEXT("777"));
	}
	const FAircraftType& SmallType()
	{
		return FAircraftType::Find(TEXT("737"));
	}

	/** ICAO's wingtip clearance on a stand: 4.5 m between narrowbodies, 7.5 m beside a widebody. */
	double WingGapM(bool bLargeA, bool bLargeB)
	{
		return bLargeA || bLargeB ? 7.5 : 4.5;
	}

	bool Clear(const FStand& A, bool bLargeA, const FStand& B, bool bLargeB)
	{
		// The outlines are rows of circles, which a line drawn to the limit can miss by a few centimetres.
		return AAirportActor::StandsClear(A, bLargeA ? LargeType() : SmallType(), B, bLargeB ? LargeType() : SmallType(), WingGapM(bLargeA, bLargeB) - 0.1);
	}

	FVector2D Ahead(const FStand& S)
	{
		const double H = FMath::DegreesToRadians(S.HeadingDeg);
		return FVector2D(FMath::Sin(H), FMath::Cos(H));
	}

	/** Walls and named taxiways near a stand, in metres from its nose. */
	struct FAround
	{
		TArray<TPair<FVector2D, FVector2D>> Walls, Taxiways;
	};

	/** The least distance from the wingtips to a wall with an aircraft of this type on the stand. */
	double WallRoomM(const FStand& S, const FAround& Around, const FAircraftType& T)
	{
		const FVector2D Fwd = Ahead(S), Right(Fwd.Y, -Fwd.X);
		const double TipX = T.Lights.Num() ? T.Lights[0].X : T.MainGearX;
		double Room = 1e9;
		for (const TPair<FVector2D, FVector2D>& W : Around.Walls)
		{
			const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FVector2D::Distance(W.Key, W.Value) / 2.0), 1, 400);
			for (int32 K = 0; K <= Steps; ++K)
			{
				const FVector2D At = FMath::Lerp(W.Key, W.Value, double(K) / Steps);
				const double Aft = -FVector2D::DotProduct(At, Fwd), Across = FMath::Abs(FVector2D::DotProduct(At, Right));
				if (Aft > TipX - 0.25 * T.SpanM() && Aft < TipX + 6.0 && Across > 12.0)
				{
					Room = FMath::Min(Room, Across - T.SpanM() / 2);
				}
			}
		}
		return Room;
	}

	/** True if the tail of an aircraft of this type would stand on, or within a wingtip of, a named taxiway. */
	bool BlocksTaxiway(const FStand& S, const FAround& Around, const FAircraftType& T)
	{
		const FVector2D Fwd = Ahead(S);
		const FVector Mid(-Fwd * T.LengthM() * 0.6, 0), Tail(-Fwd * T.LengthM(), 0);
		for (const TPair<FVector2D, FVector2D>& W : Around.Taxiways)
		{
			FVector A, B;
			FMath::SegmentDistToSegment(Mid, Tail, FVector(W.Key, 0), FVector(W.Value, 0), A, B);
			if (FVector::Dist(A, B) < 20.0)
			{
				return true;
			}
		}
		return false;
	}
}

void FAirport::LayOutStands(TArray<FStand>& Stands, const TArray<FPavement>& Pavements, FStandLayout* Report)
{
	FStandLayout Count;
	Count.Mapped = Stands.Num();
	const int32 N = Stands.Num();
	TArray<bool> bLight, bKept, bLarge;
	TArray<TArray<int32>> Near;
	TArray<FAround> Around;
	bLight.SetNumZeroed(N);
	bKept.Init(true, N);
	bLarge.SetNumZeroed(N);
	Near.SetNum(N);
	Around.SetNum(N);
	for (int32 I = 0; I < N; ++I)
	{
		bLight[I] = Stands[I].Code == 'A';
		for (int32 J = 0; J < N; ++J)
		{
			if (J != I && Stands[J].Code != 'A' && !bLight[I] && Geo::ToLocal(Stands[I].Lat, Stands[I].Lon, Stands[J].Lat, Stands[J].Lon).Size() < 170.0)
			{
				Near[I].Add(J);
			}
		}
	}
	// Two stands drawn a little too close for a pair of narrowbodies are moved apart, up to 4 m each.
	constexpr double MostM = 4.0;
	TArray<double> Moved;   // to the right of each stand's own heading
	Moved.SetNumZeroed(N);
	const TArray<FStand> Was = Stands;
	for (int32 Round = 0; Round < 12; ++Round)
	{
		bool bAny = false;
		for (int32 I = 0; I < N; ++I)
		{
			for (const int32 J : Near[I])
			{
				if (J < I || FMath::Abs(FMath::FindDeltaAngleDegrees(Stands[I].HeadingDeg, Stands[J].HeadingDeg)) > 60.0)
				{
					continue;
				}
				const FVector2D To = Geo::ToLocal(Stands[I].Lat, Stands[I].Lon, Stands[J].Lat, Stands[J].Lon), Fwd = Ahead(Stands[I]);
				const double Across = FVector2D::DotProduct(To, FVector2D(Fwd.Y, -Fwd.X));
				if (FMath::Abs(Across) < 30.0 || Clear(Stands[I], false, Stands[J], false))
				{
					continue;   // clear already, or two ways of using one stand
				}
				const double Step = Across > 0 ? 0.5 : -0.5;
				for (const TPair<int32, double>& M : { TPair<int32, double>(I, -Step), TPair<int32, double>(J, Step) })
				{
					double& Total = Moved[M.Key];
					if (FMath::Abs(Total + M.Value) <= MostM)
					{
						Total += M.Value;
						Geo::Offset(Was[M.Key].Lat, Was[M.Key].Lon, Was[M.Key].HeadingDeg + (Total > 0 ? 90.0 : -90.0), FMath::Abs(Total), Stands[M.Key].Lat, Stands[M.Key].Lon);
						bAny = true;
					}
				}
			}
		}
		if (!bAny)
		{
			break;
		}
	}
	for (const double M : Moved)
	{
		Count.Moved += FMath::Abs(M) > 0.1;
	}

	for (const FPavement& P : Pavements)
	{
		const bool bWall = P.Kind == FPavement::EKind::Building && P.MinHeightM <= 12.0, bTaxiway = P.Kind == FPavement::EKind::Taxiway && !P.Ref.IsEmpty();
		if (!bWall && !bTaxiway)
		{
			continue;
		}
		for (int32 K = 0; K + 1 < P.LonLat.Num(); ++K)
		{
			for (int32 I = 0; I < N; ++I)
			{
				const FVector2D A = Geo::ToLocal(Stands[I].Lat, Stands[I].Lon, P.LonLat[K].Y, P.LonLat[K].X), B = Geo::ToLocal(Stands[I].Lat, Stands[I].Lon, P.LonLat[K + 1].Y, P.LonLat[K + 1].X);
				if (!bLight[I] && FMath::PointDistToSegment(FVector::ZeroVector, FVector(A, 0), FVector(B, 0)) < 110.0)
				{
					(bWall ? Around[I].Walls : Around[I].Taxiways).Add({ A, B });
				}
			}
		}
	}

	// Of stands that overlap, one drawn over two others is the wide one of the three, so it goes and the
	// pair stays, unless it takes a 777. Then the one with fewer clashes stays, and a gate before a remote stand.
	TArray<int32> Order;
	TArray<int32> Clashes;
	Clashes.SetNumZeroed(N);
	TArray<bool> bCouldBeLarge;
	bCouldBeLarge.SetNumZeroed(N);
	for (int32 I = 0; I < N; ++I)
	{
		if (bLight[I])
		{
			continue;
		}
		Order.Add(I);
		bCouldBeLarge[I] = WallRoomM(Stands[I], Around[I], LargeType()) >= 4.5 && !BlocksTaxiway(Stands[I], Around[I], LargeType());
		for (const int32 J : Near[I])
		{
			if (!Clear(Stands[I], false, Stands[J], false))
			{
				++Clashes[I];
				// Large only if the 777 is clear of everything it is not drawn over.
				continue;
			}
			bCouldBeLarge[I] &= Clear(Stands[I], true, Stands[J], false);
		}
	}
	auto Rank = [&](int32 I)
	{
		return (Stands[I].bHasGate ? 0 : 100) + (Clashes[I] >= 2 && bCouldBeLarge[I] ? 0 : 10 + Clashes[I]);
	};
	Order.StableSort([&](int32 A, int32 B) { return Rank(A) < Rank(B); });
	TArray<int32> Kept;
	for (const int32 I : Order)
	{
		bKept[I] = !Kept.ContainsByPredicate([&](int32 J) { return Near[I].Contains(J) && !Clear(Stands[I], false, Stands[J], bLarge[J]); });
		if (bKept[I])
		{
			Kept.Add(I);
			bLarge[I] = Clashes[I] >= 2 && bCouldBeLarge[I] && !Kept.ContainsByPredicate([&](int32 J) { return J != I && Near[I].Contains(J) && !Clear(Stands[I], true, Stands[J], bLarge[J]); });
		}
		else
		{
			++Count.Dropped;
		}
	}
	// Each stand with room for a 777 becomes a large one, the roomiest first.
	auto RoomM = [&](int32 I)
	{
		double Room = WallRoomM(Stands[I], Around[I], SmallType());
		const FVector2D Fwd = Ahead(Stands[I]);
		for (const int32 J : Near[I])
		{
			if (bKept[J] && FMath::Abs(FMath::FindDeltaAngleDegrees(Stands[I].HeadingDeg, Stands[J].HeadingDeg)) < 60.0)
			{
				const FVector2D To = Geo::ToLocal(Stands[I].Lat, Stands[I].Lon, Stands[J].Lat, Stands[J].Lon);
				Room = FMath::Min(Room, FMath::Abs(FVector2D::CrossProduct(Fwd, To)));
			}
		}
		return Room;
	};
	TMap<int32, double> Room;
	for (const int32 I : Kept)
	{
		Room.Add(I, RoomM(I));
	}
	Kept.StableSort([&](int32 A, int32 B) { return Room[A] > Room[B]; });
	for (const int32 I : Kept)
	{
		bLarge[I] = bLarge[I] || (WallRoomM(Stands[I], Around[I], LargeType()) >= 4.5 && !BlocksTaxiway(Stands[I], Around[I], LargeType())
			&& !Near[I].ContainsByPredicate([&](int32 J) { return bKept[J] && !Clear(Stands[I], true, Stands[J], bLarge[J]); }));
	}

	// The room on the tighter side, twice over, for the markings and the equipment between stands. Two
	// neighbours share the gap by their wingspans.
	TArray<FStand> Out;
	for (int32 I = 0; I < N; ++I)
	{
		if (!bKept[I])
		{
			continue;
		}
		FStand S = Stands[I];
		S.Overlaps.Reset();
		if (!bLight[I])
		{
			S.Code = bLarge[I] ? 'E' : 'C';
			S.PitchM = 0;
			double Half = 1e9;
			const FVector2D Fwd = Ahead(S);
			for (const int32 J : Near[I])
			{
				const FVector2D To = Geo::ToLocal(S.Lat, S.Lon, Stands[J].Lat, Stands[J].Lon);
				const double Across = FMath::Abs(FVector2D::CrossProduct(Fwd, To)), Along = FMath::Abs(FVector2D::DotProduct(Fwd, To));
				if (bKept[J] && Across > Along && Across < 150.0 && FMath::Abs(FMath::FindDeltaAngleDegrees(S.HeadingDeg, Stands[J].HeadingDeg)) < 35.0)
				{
					const double Own = FStand::CodeSpanM(S.Code), Other = FStand::CodeSpanM(bLarge[J] ? 'E' : 'C');
					Half = FMath::Min(Half, Across * Own / (Own + Other));
				}
			}
			S.PitchM = Half < 1e8 ? 2.0 * Half : 0.0;
			++(bLarge[I] ? Count.Large : Count.Small);
			if (WallRoomM(S, Around[I], bLarge[I] ? LargeType() : SmallType()) < 1.0)
			{
				++Count.AtWall;
			}
		}
		else
		{
			++Count.Light;
		}
		Out.Add(MoveTemp(S));
	}
	// Terminals at one airport reuse gate numbers (JFK has ten stands called 3), which sent aircraft to
	// another terminal's. The repeats get a suffix, after the stands that have a gate.
	TMap<FString, int32> Seen;
	for (const bool bGates : { true, false })
	{
		for (FStand& S : Out)
		{
			if (S.bHasGate == bGates && !S.Ref.IsEmpty())
			{
				const int32 Nth = ++Seen.FindOrAdd(S.Ref.ToUpper());
				S.Ref += Nth > 1 ? FString::Printf(TEXT("#%d"), Nth) : FString();
			}
		}
	}
	Stands = MoveTemp(Out);
	if (Report)
	{
		*Report = Count;
	}
}

const FStand* FAirport::NearestStandFor(const FAircraftType& Type, double FromLat, double FromLon) const
{
	const FStand* Best = nullptr;
	double BestM = 1e30;
	for (const FStand& S : Stands)
	{
		const double D = Geo::DistanceM(FromLat, FromLon, S.Lat, S.Lon) + (!S.bHasGate ? 1e6 : BridgeReaches(S, Type) ? 0.0 : 1e5);
		if (StandTakes(S, Type) && !S.Ref.IsEmpty() && D < BestM)
		{
			BestM = D;
			Best = &S;
		}
	}
	return Best;
}

bool FAirport::BridgeReaches(const FStand& Stand, const FAircraftType& Type)
{
	if (Type.BridgeDoorsX.IsEmpty())
	{
		return true;   // boards without one
	}
	if (!Stand.bHasGate)
	{
		return false;
	}
	// The same spot beside the first left door, and the same reach, as AirportActor's DockPose.
	const double H = FMath::DegreesToRadians(Stand.HeadingDeg);
	const FVector2D Fwd(FMath::Sin(H), FMath::Cos(H)), Left(-Fwd.Y, Fwd.X);
	const FVector2D Cab = -Fwd * Type.BridgeDoorsX[0] + Left * (Type.HalfWidth() + 1.9);
	const double Len = FVector2D::Distance(Cab, Geo::ToLocal(Stand.Lat, Stand.Lon, Stand.GateLat, Stand.GateLon));
	return Len > 10.0 && Len < 55.0;
}

bool FAirport::StandTakes(const FStand& Stand, const FAircraftType& Type) const
{
	return StandTakes(Stands, Stand, Type);
}

bool FAirport::StandTakes(const TArray<FStand>& Stands, const FStand& Stand, const FAircraftType& Type)
{
	if (Type.FitsStand(Stand.Code))
	{
		return true;
	}
	// A light aircraft goes to a small stand where the map has none of its own.
	return Type.CodeLetter() == 'A' && Stand.Code == 'C' && !Stands.ContainsByPredicate([](const FStand& S) { return S.Code == 'A'; });
}

TArray<FStand> FAirport::LoadCachedStands(const FString& Icao, FStandLayout* Report, TArray<FPavement>* OutPavements)
{
	const FString Base = FPaths::ProjectSavedDir() / TEXT("OsmCache") / Icao;
	FString Json, Ground;
	if (!FFileHelper::LoadFileToString(Json, *(Base + TEXT(".stands.json"))))
	{
		return {};
	}
	FFileHelper::LoadFileToString(Ground, *(Base + TEXT(".v2.json")));
	TArray<FPavement> Pavements = Ground.IsEmpty() ? TArray<FPavement>() : ParseOverpass(Ground, 15.0);
	TArray<FStand> Stands = ParseStands(Json, &Pavements);
	ClearStandsOfBuildings(Stands, Pavements);
	LayOutStands(Stands, Pavements, Report);
	if (OutPavements)
	{
		*OutPavements = MoveTemp(Pavements);
	}
	return Stands;
}

void FAirport::ReportStands()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(FPaths::ProjectSavedDir() / TEXT("OsmCache") / TEXT("*.stands.json")), true, false);
	Files.Sort();
	FStandLayout All;
	int32 Airports = 0, Tight = 0;
	for (const FString& File : Files)
	{
		const FString Code = File.LeftChop(12);
		FStandLayout L;
		const double T0 = FPlatformTime::Seconds();
		const TArray<FStand> Laid = LoadCachedStands(Code, &L);
		if (Laid.IsEmpty())
		{
			continue;
		}
		// Checked again from scratch: every pair, with the biggest aircraft each is built for.
		int32 Bad = 0;
		for (int32 I = 0; I < Laid.Num(); ++I)
		{
			for (int32 J = I + 1; J < Laid.Num(); ++J)
			{
				Bad += Laid[I].Code != 'A' && Laid[J].Code != 'A' && !Clear(Laid[I], Laid[I].Code == 'E', Laid[J], Laid[J].Code == 'E');
			}
		}
		UE_LOG(LogTemp, Log, TEXT("STANDS %s: %d mapped, %d large, %d small, %d light, %d moved, %d dropped, %d at a wall, %d pairs too close, %.0f ms"),
			*Code, L.Mapped, L.Large, L.Small, L.Light, L.Moved, L.Dropped, L.AtWall, Bad, (FPlatformTime::Seconds() - T0) * 1000.0);
		All.Mapped += L.Mapped;
		All.Large += L.Large;
		All.Small += L.Small;
		All.Light += L.Light;
		All.Moved += L.Moved;
		All.Dropped += L.Dropped;
		All.AtWall += L.AtWall;
		Tight += Bad;
		++Airports;
	}
	UE_LOG(LogTemp, Log, TEXT("STANDS total: %d airports, %d mapped, %d large, %d small, %d light, %d moved, %d dropped, %d at a wall, %d pairs too close"),
		Airports, All.Mapped, All.Large, All.Small, All.Light, All.Moved, All.Dropped, All.AtWall, Tight);
}
