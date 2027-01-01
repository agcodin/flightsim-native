#include "GeoData.h"
#include "Algo/Reverse.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogGeoData, Log, All);

static constexpr double FtToM = 0.3048;

double FGeoid::Height(double LatDeg, double LonDeg)
{
	// 361 rows (-90..90) x 721 columns (0..360) of int16 decimetres.
	static TArray<int16> Grid = []
	{
		TArray<uint8> Bytes;
		TArray<int16> G;
		const FString Path = FPaths::ProjectDir() / TEXT("Data/egm96_30min.bin");
		if (FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes.Num() == 361 * 721 * 2)
		{
			G.SetNumUninitialized(361 * 721);
			FMemory::Memcpy(G.GetData(), Bytes.GetData(), Bytes.Num());
		}
		else
		{
			UE_LOG(LogGeoData, Error, TEXT("No geoid table at %s; heights will be off by up to 100 m"), *Path);
		}
		return G;
	}();
	if (Grid.IsEmpty())
	{
		return 0;
	}
	const double R = FMath::Clamp((LatDeg + 90.0) * 2.0, 0.0, 360.0);
	const double C = FMath::Fmod(FMath::Fmod(LonDeg, 360.0) + 360.0, 360.0) * 2.0;
	const int32 R0 = FMath::Min(int32(R), 359), C0 = FMath::Min(int32(C), 719);
	const double Fr = R - R0, Fc = C - C0;
	auto At = [&](int32 Row, int32 Col) { return Grid[Row * 721 + Col] * 0.1; };
	return FMath::Lerp(FMath::Lerp(At(R0, C0), At(R0, C0 + 1), Fc), FMath::Lerp(At(R0 + 1, C0), At(R0 + 1, C0 + 1), Fc), Fr);
}

double FRunway::HeadingDeg() const
{
	return Geo::BearingDeg(Ends[0].Lat, Ends[0].Lon, Ends[1].Lat, Ends[1].Lon);
}

FAirportDatabase& FAirportDatabase::Get()
{
	static FAirportDatabase Db;
	return Db;
}

FAirportDatabase::FAirportDatabase()
{
	const FString Path = FPaths::ProjectDir() / TEXT("Data/runways.json");
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		UE_LOG(LogGeoData, Error, TEXT("Could not read the airport list at %s"), *Path);
		return;
	}
	for (const auto& Pair : Root->Values)
	{
		const TSharedPtr<FJsonObject> A = Pair.Value->AsObject();
		FAirport Airport;
		Airport.Icao = Pair.Key;
		Airport.Name = A->GetStringField(TEXT("name"));
		Airport.City = A->GetStringField(TEXT("city"));
		for (const TSharedPtr<FJsonValue>& V : A->GetArrayField(TEXT("rwy")))
		{
			const TArray<TSharedPtr<FJsonValue>>& F = V->AsArray();
			if (F.Num() < 12)
			{
				continue;
			}
			FRunway R;
			for (int32 E = 0; E < 2; ++E)
			{
				FRunwayEnd& End = R.Ends[E];
				End.Ident = F[E * 5]->AsString();
				End.Lat = F[E * 5 + 1]->AsNumber();
				End.Lon = F[E * 5 + 2]->AsNumber();
				End.ElevationFt = F[E * 5 + 3]->AsNumber();
				End.DisplacedM = F[E * 5 + 4]->AsNumber() * FtToM;
			}
			R.WidthM = FMath::Max(F[11]->AsNumber(), 50.0) * FtToM;
			if (F.Num() > 12)
			{
				const int32 Code = int32(F[12]->AsNumber());
				R.Surface = Code == 1 ? FRunway::ESurface::Grass : Code == 2 ? FRunway::ESurface::Gravel : FRunway::ESurface::Paved;
			}
			// The listed length can include stopways; the ends' positions are what get drawn.
			R.LengthM = Geo::DistanceM(R.Ends[0].Lat, R.Ends[0].Lon, R.Ends[1].Lat, R.Ends[1].Lon);
			if (R.LengthM > 400 && R.LengthM < 6000)
			{
				Airport.Runways.Add(MoveTemp(R));
			}
		}
		if (Airport.Runways.IsEmpty())
		{
			continue;
		}
		if (const TSharedPtr<FJsonObject>* F; A->TryGetObjectField(TEXT("f"), F))
		{
			for (const auto& Station : (*F)->Values)
			{
				Airport.Frequencies.Add(FString(Station.Key), Station.Value->AsNumber());
			}
		}
		for (const FRunway& R : Airport.Runways)
		{
			Airport.Lat += (R.Ends[0].Lat + R.Ends[1].Lat) / (2.0 * Airport.Runways.Num());
			Airport.Lon += (R.Ends[0].Lon + R.Ends[1].Lon) / (2.0 * Airport.Runways.Num());
		}
		for (const FRunway& R : Airport.Runways)
		{
			for (const FRunwayEnd& E : R.Ends)
			{
				Airport.Bounds += FVector2D(E.Lon, E.Lat);
			}
		}
		const int32 Index = Airports.Add(MoveTemp(Airport));
		const FAirport& Added = Airports[Index];
		ByIcao.Add(Added.Icao, Index);
		ByCell.Add(Cell(FMath::FloorToInt32(Added.Lat), FMath::FloorToInt32(Added.Lon)), Index);
	}
	UE_LOG(LogGeoData, Log, TEXT("Loaded %d airports"), Airports.Num());
}

const FAirport* FAirportDatabase::Find(const FString& Icao) const
{
	const int32* I = ByIcao.Find(Icao.ToUpper());
	return I ? &Airports[*I] : nullptr;
}

FAirport* FAirportDatabase::Find(const FString& Icao)
{
	const int32* I = ByIcao.Find(Icao.ToUpper());
	return I ? &Airports[*I] : nullptr;
}

TArray<FAirport*> FAirportDatabase::Near(double Lat, double Lon, double RadiusM)
{
	TArray<FAirport*> Out;
	const int32 DLat = FMath::CeilToInt32(RadiusM / 111000.0);
	const int32 DLon = FMath::Min(180, FMath::CeilToInt32(RadiusM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat))))));
	for (int32 La = FMath::FloorToInt32(Lat) - DLat; La <= FMath::FloorToInt32(Lat) + DLat; ++La)
	{
		if (La < -90 || La >= 90)
		{
			continue;
		}
		for (int32 Lo = FMath::FloorToInt32(Lon) - DLon; Lo <= FMath::FloorToInt32(Lon) + DLon; ++Lo)
		{
			for (auto It = ByCell.CreateKeyIterator(Cell(La, Lo)); It; ++It)
			{
				FAirport& A = Airports[It.Value()];
				if (Geo::DistanceM(Lat, Lon, A.Lat, A.Lon) <= RadiusM)
				{
					Out.Add(&A);
				}
			}
		}
	}
	return Out;
}

TArray<FAirport*> FAirportDatabase::AirportsIn(double South, double West, double North, double East, double MarginM)
{
	TArray<FAirport*> Out;
	const double MidLat = (South + North) / 2;
	const double Radius = Geo::DistanceM(South, West, North, East) / 2 + MarginM + 8000;
	const double MLat = MarginM / 111000.0;
	const double MLon = MarginM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(MidLat))));
	for (FAirport* A : Near(MidLat, (West + East) / 2, Radius))
	{
		if (A->Bounds.Max.Y + MLat >= South && A->Bounds.Min.Y - MLat <= North && A->Bounds.Max.X + MLon >= West && A->Bounds.Min.X - MLon <= East)
		{
			Out.Add(A);
		}
	}
	return Out;
}

double FAirport::SurfaceHeight(double QLat, double QLon) const
{
	double Sum = 0, Weights = 0;
	for (const FRunway& R : Runways)
	{
		const FVector2D A = Geo::ToLocal(Lat, Lon, R.Ends[0].Lat, R.Ends[0].Lon);
		const FVector2D B = Geo::ToLocal(Lat, Lon, R.Ends[1].Lat, R.Ends[1].Lon);
		const FVector2D P = Geo::ToLocal(Lat, Lon, QLat, QLon);
		const FVector2D AB = B - A;
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(1.0, AB.SizeSquared()), 0.0, 1.0);
		const double D2 = FVector2D::DistSquared(P, A + AB * T);
		// The +1 keeps the weight finite on the centreline, where one runway then outweighs any other
		// by its distance to the fourth power.
		const double W = 1.0 / (D2 * D2 + 1.0);
		Sum += W * FMath::Lerp(R.HeightM[0], R.HeightM[1], T);
		Weights += W;
	}
	return Weights > 0 ? Sum / Weights : 0.0;
}

double FAirport::DefaultTaxiwayWidthM() const
{
	double Longest = 0;
	for (const FRunway& R : Runways)
	{
		Longest = FMath::Max(Longest, R.LengthM);
	}
	return Longest >= 2400 ? 23.0 : Longest >= 1500 ? 15.0 : 10.5;
}

const FStand* FAirport::FindStand(const FString& Ref) const
{
	return Stands.FindByPredicate([&](const FStand& S) { return S.Ref.Equals(Ref, ESearchCase::IgnoreCase); });
}

namespace
{
	// Set while FindTaxiRoute looks for a way other than the shortest.
	thread_local uint32 VaryTaxi = 0;
}

double FAirport::PathMetres(const TArray<FVector2D>& LonLatPath) const
{
	double Total = 0;
	for (int32 K = 1; K < LonLatPath.Num(); ++K)
	{
		Total += FVector2D::Distance(Geo::ToLocal(Lat, Lon, LonLatPath[K - 1].Y, LonLatPath[K - 1].X), Geo::ToLocal(Lat, Lon, LonLatPath[K].Y, LonLatPath[K].X));
	}
	return Total;
}

bool FAirport::FindTaxiRoute(double FromLat, double FromLon, double ToLat, double ToLon, TArray<FVector2D>& LonLatPath, TArray<FString>& Via, uint32 Vary) const
{
	if (Vary != 0)
	{
		TArray<FVector2D> Short;
		TArray<FString> ShortVia;
		if (!FindTaxiRoute(FromLat, FromLon, ToLat, ToLon, Short, ShortVia))
		{
			return false;
		}
		VaryTaxi = Vary;
		const bool bFound = FindTaxiRoute(FromLat, FromLon, ToLat, ToLon, LonLatPath, Via);
		VaryTaxi = 0;
		if (!bFound || PathMetres(LonLatPath) > 1.33 * PathMetres(Short))
		{
			LonLatPath = MoveTemp(Short);
			Via = MoveTemp(ShortVia);
		}
		return true;
	}
	LonLatPath.Reset();
	Via.Reset();
	// Nodes keyed by their coordinates to 1e-7 degrees: OSM ways that share a node carry the
	// same coordinates for it, which is where taxiways join.
	const double CosLat = FMath::Cos(FMath::DegreesToRadians(Lat));
	auto Metres = [&](const FVector2D& LonLat) { return FVector2D((LonLat.X - Lon) * CosLat * 111320.0, (LonLat.Y - Lat) * 110540.0); };
	TMap<uint64, int32> Index;
	TArray<FVector2D> Nodes;
	struct FEdge { int32 To; double Len; int32 Way; };
	TArray<TArray<FEdge>> Adj;
	auto NodeOf = [&](const FVector2D& LonLat)
	{
		const uint64 Key = (uint64(uint32(FMath::RoundToInt64(LonLat.Y * 1e7))) << 32) | uint32(FMath::RoundToInt64(LonLat.X * 1e7));
		if (const int32* Found = Index.Find(Key))
		{
			return *Found;
		}
		Adj.AddDefaulted();
		return Index.Add(Key, Nodes.Add(LonLat));
	};
	for (int32 W = 0; W < Pavements.Num(); ++W)
	{
		const FPavement& P = Pavements[W];
		if (P.Kind != FPavement::EKind::Taxiway)
		{
			continue;
		}
		int32 Prev = NodeOf(P.LonLat[0]);
		for (int32 K = 1; K < P.LonLat.Num(); ++K)
		{
			const int32 Cur = NodeOf(P.LonLat[K]);
			const double Len = FVector2D::Distance(Metres(Nodes[Prev]), Metres(Nodes[Cur]))
				* (VaryTaxi && !P.Ref.IsEmpty() ? 1.0 + 0.6 * (HashCombine(GetTypeHash(P.Ref), VaryTaxi * 2654435761u) % 1000) / 1000.0 : 1.0);
			Adj[Prev].Add({ Cur, Len, W });
			Adj[Cur].Add({ Prev, Len, W });
			Prev = Cur;
		}
	}
	if (Nodes.IsEmpty())
	{
		return false;
	}
	auto Nearest = [&](double PLat, double PLon)
	{
		const FVector2D At = Metres(FVector2D(PLon, PLat));
		int32 Best = 0;
		double BestD = DBL_MAX;
		for (int32 N = 0; N < Nodes.Num(); ++N)
		{
			const double D = FVector2D::DistSquared(Metres(Nodes[N]), At);
			if (D < BestD)
			{
				BestD = D;
				Best = N;
			}
		}
		return Best;
	};
	const int32 Start = Nearest(FromLat, FromLon), Goal = Nearest(ToLat, ToLon);

	// Dijkstra.
	TArray<double> Dist;
	Dist.Init(DBL_MAX, Nodes.Num());
	TArray<int32> From, FromWay;
	From.Init(-1, Nodes.Num());
	FromWay.Init(-1, Nodes.Num());
	TArray<TPair<double, int32>> Heap;
	auto Less = [](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; };
	Dist[Start] = 0;
	Heap.HeapPush({ 0.0, Start }, Less);
	while (!Heap.IsEmpty())
	{
		TPair<double, int32> Top;
		Heap.HeapPop(Top, Less);
		if (Top.Key > Dist[Top.Value])
		{
			continue;
		}
		if (Top.Value == Goal)
		{
			break;
		}
		for (const FEdge& E : Adj[Top.Value])
		{
			const double D = Top.Key + E.Len;
			if (D < Dist[E.To])
			{
				Dist[E.To] = D;
				From[E.To] = Top.Value;
				FromWay[E.To] = E.Way;
				Heap.HeapPush({ D, E.To }, Less);
			}
		}
	}
	if (Dist[Goal] == DBL_MAX)
	{
		return false;
	}
	for (int32 N = Goal; N >= 0; N = From[N])
	{
		LonLatPath.Add(Nodes[N]);
		if (FromWay[N] >= 0)
		{
			const FString& Ref = Pavements[FromWay[N]].Ref;
			if (!Ref.IsEmpty() && (Via.IsEmpty() || Via.Last() != Ref))
			{
				Via.Add(Ref);
			}
		}
	}
	Algo::Reverse(LonLatPath);
	Algo::Reverse(Via);
	return true;
}

TArray<TArray<FVector2D>> FAirport::ParseBoundary(const FString& Json)
{
	TArray<TArray<FVector2D>> Out;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Elements;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root || !Root->TryGetArrayField(TEXT("elements"), Elements))
	{
		return Out;
	}
	auto Ring = [&Out](const TArray<TSharedPtr<FJsonValue>>& Geometry)
	{
		TArray<FVector2D> R;
		for (const TSharedPtr<FJsonValue>& G : Geometry)
		{
			if (const TSharedPtr<FJsonObject> O = G->AsObject(); O && O->HasField(TEXT("lat")))
			{
				R.Add(FVector2D(O->GetNumberField(TEXT("lon")), O->GetNumberField(TEXT("lat"))));
			}
		}
		if (R.Num() >= 2)
		{
			Out.Add(MoveTemp(R));
		}
	};
	for (const TSharedPtr<FJsonValue>& V : *Elements)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		const TSharedPtr<FJsonObject>* Tags;
		FString Aeroway;
		if (!E || (E->TryGetObjectField(TEXT("tags"), Tags) && (*Tags)->TryGetStringField(TEXT("aeroway"), Aeroway) && Aeroway == TEXT("helipad")))
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Geometry;
		if (E->TryGetArrayField(TEXT("geometry"), Geometry))
		{
			Ring(*Geometry);
		}
		const TArray<TSharedPtr<FJsonValue>>* Members;
		if (E->TryGetArrayField(TEXT("members"), Members))
		{
			for (const TSharedPtr<FJsonValue>& M : *Members)
			{
				const TSharedPtr<FJsonObject> Mo = M->AsObject();
				FString Role;
				if (Mo && Mo->TryGetStringField(TEXT("role"), Role) && Role == TEXT("outer") && Mo->TryGetArrayField(TEXT("geometry"), Geometry))
				{
					Ring(*Geometry);
				}
			}
		}
	}
	return Out;
}

TArray<FVector2D> FAirport::ParseHelipads(const FString& Json)
{
	TArray<FVector2D> Out;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Elements;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root || !Root->TryGetArrayField(TEXT("elements"), Elements))
	{
		return Out;
	}
	for (const TSharedPtr<FJsonValue>& V : *Elements)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		const TSharedPtr<FJsonObject>* Tags;
		FString Aeroway;
		if (!E || !E->TryGetObjectField(TEXT("tags"), Tags) || !(*Tags)->TryGetStringField(TEXT("aeroway"), Aeroway) || Aeroway != TEXT("helipad"))
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Geometry;
		if (E->HasField(TEXT("lat")))
		{
			Out.Add(FVector2D(E->GetNumberField(TEXT("lon")), E->GetNumberField(TEXT("lat"))));
		}
		else if (E->TryGetArrayField(TEXT("geometry"), Geometry) && Geometry->Num())
		{
			FVector2D Sum = FVector2D::ZeroVector;
			int32 N = 0;
			for (const TSharedPtr<FJsonValue>& G : *Geometry)
			{
				if (const TSharedPtr<FJsonObject> O = G->AsObject(); O && O->HasField(TEXT("lat")))
				{
					Sum += FVector2D(O->GetNumberField(TEXT("lon")), O->GetNumberField(TEXT("lat")));
					++N;
				}
			}
			if (N)
			{
				Out.Add(Sum / N);
			}
		}
	}
	return Out;
}

namespace
{
	struct FStandLine { FString Ref; TArray<FVector2D> LonLat; };

	// Stands whose gate isn't mapped (see ParseStands).
	void FaceStands(const TArray<FStandLine>& Lines, TArray<FPavement>& Pavements, TArray<FStand>& Out)
	{
		if (Lines.IsEmpty())
		{
			return;
		}
		const FVector2D O = Lines[0].LonLat[0];
		auto Local = [&](const FVector2D& LL) { return Geo::ToLocal(O.Y, O.X, LL.Y, LL.X); };
		struct FRing { int32 Index; TArray<FVector2D> P; FBox2D Box = FBox2D(ForceInit); double Area = 0; };
		TArray<FRing> Walls, Lanes;
		for (int32 I = 0; I < Pavements.Num(); ++I)
		{
			const FPavement& Pv = Pavements[I];
			const bool bWall = Pv.Kind == FPavement::EKind::Building && Pv.MinHeightM <= 12.0;
			if ((!bWall && Pv.Kind != FPavement::EKind::Taxiway) || Pv.LonLat.Num() < 2)
			{
				continue;
			}
			FRing& R = (bWall ? Walls : Lanes).AddDefaulted_GetRef();
			R.Index = I;
			for (const FVector2D& LL : Pv.LonLat)
			{
				R.P.Add(Local(LL));
				R.Box += R.P.Last();
			}
			for (int32 K = 0; K + 1 < R.P.Num(); ++K)
			{
				R.Area += FVector2D::CrossProduct(R.P[K], R.P[K + 1]) / 2;
			}
			R.Area = FMath::Abs(R.Area);
		}
		// The nearest point on any of them within MaxM, and whose it is.
		auto Nearest = [](const TArray<FRing>& Rings, const FVector2D& Q, double MaxM, double MinArea, FVector2D& At, int32& Which)
		{
			double Best = MaxM;
			Which = INDEX_NONE;
			for (int32 I = 0; I < Rings.Num(); ++I)
			{
				const FRing& R = Rings[I];
				if (R.Area < MinArea || !R.Box.ExpandBy(Best).IsInside(Q))
				{
					continue;
				}
				for (int32 K = 0; K + 1 < R.P.Num(); ++K)
				{
					const FVector2D E = R.P[K + 1] - R.P[K];
					const double T = E.SizeSquared() > 0 ? FMath::Clamp(FVector2D::DotProduct(Q - R.P[K], E) / E.SizeSquared(), 0.0, 1.0) : 0.0;
					const FVector2D F = R.P[K] + E * T;
					if (const double D = FVector2D::Distance(Q, F); D < Best)
					{
						Best = D;
						At = F;
						Which = I;
					}
				}
			}
			return Best;
		};
		struct FNosed { int32 Stand, Wall; FVector2D Gate; };
		TArray<FNosed> Nosed;
		TMap<int32, int32> AtWall;
		int32 Added = 0;
		for (const FStandLine& L : Lines)
		{
			TArray<FVector2D> P;
			for (const FVector2D& LL : L.LonLat)
			{
				P.Add(Local(LL));
			}
			FVector2D At, Fwd;
			int32 W0, W1;
			if (P.Num() == 1)
			{
				if (Nearest(Walls, P[0], 60.0, 150.0, At, W0) >= 60.0 || (At - P[0]).Size() < 2.0)
				{
					continue;   // a spot in the open could face any way
				}
				Fwd = (At - P[0]).GetSafeNormal();
			}
			else
			{
				// The nose end is the one by a wall, else the one away from the taxiway, else the last drawn.
				const double B0 = Nearest(Walls, P[0], 70.0, 150.0, At, W0), B1 = Nearest(Walls, P.Last(), 70.0, 150.0, At, W1);
				const double T0 = Nearest(Lanes, P[0], 200.0, 0.0, At, W0), T1 = Nearest(Lanes, P.Last(), 200.0, 0.0, At, W1);
				const bool bFlip = FMath::Abs(B0 - B1) > 4.0 ? B0 < B1 : FMath::Abs(T0 - T1) > 4.0 && T0 > T1;
				if (bFlip)
				{
					Algo::Reverse(P);
				}
				FVector2D Back = P[0];
				for (int32 K = P.Num() - 2; K >= 0; --K)
				{
					Back = P[K];
					if (FVector2D::Distance(Back, P.Last()) >= 15.0)
					{
						break;
					}
				}
				Fwd = (P.Last() - Back).GetSafeNormal();
				if (Fwd.IsZero())
				{
					continue;
				}
			}
			FStand S;
			S.Ref = L.Ref;
			const FVector2D Nose = P.Last(), LL = Geo::FromLocal(O.Y, O.X, Nose);
			S.Lon = LL.X;
			S.Lat = LL.Y;
			S.HeadingDeg = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(Fwd.X, Fwd.Y)) + 360.0, 360.0);
			// The gate: on the wall nearest to ahead and left of the nose, where a bridge comes from.
			int32 W;
			const FVector2D Left(-Fwd.Y, Fwd.X);
			if (P.Num() > 1 && Nearest(Walls, Nose + Left * 12.0, 40.0, 800.0, At, W) < 40.0 && FVector2D::DotProduct(At - Nose, Fwd) > 2.0
				&& Pavements[Walls[W].Index].Use != FPavement::EUse::Hangar)
			{
				Nosed.Add({ Out.Num(), W, At });
				AtWall.FindOrAdd(W)++;
			}
			Out.Add(MoveTemp(S));
			++Added;
		}
		int32 Gates = 0;
		for (const FNosed& N : Nosed)
		{
			FPavement& B = Pavements[Walls[N.Wall].Index];
			if (B.Use != FPavement::EUse::Terminal && AtWall[N.Wall] < 3)
			{
				continue;
			}
			B.Use = FPavement::EUse::Terminal;
			const FVector2D LL = Geo::FromLocal(O.Y, O.X, N.Gate);
			Out[N.Stand].bHasGate = true;
			Out[N.Stand].GateLon = LL.X;
			Out[N.Stand].GateLat = LL.Y;
			++Gates;
		}
		UE_LOG(LogTemp, Log, TEXT("Stands without a mapped gate: %d of %d placed, %d of them at a terminal"), Added, Lines.Num(), Gates);
	}
}

TArray<FStand> FAirport::ParseStands(const FString& Json, TArray<FPavement>* Pavements, int32* Unfaced)
{
	TArray<FStand> Out;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Elements;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root || !Root->TryGetArrayField(TEXT("elements"), Elements))
	{
		return Out;
	}
	struct FGateNode { FString Ref; FVector2D LonLat; };
	using FLine = FStandLine;
	TArray<FGateNode> Gates;
	TArray<FLine> Lines;
	for (const TSharedPtr<FJsonValue>& V : *Elements)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		const TSharedPtr<FJsonObject>* Tags;
		if (!E || !E->TryGetObjectField(TEXT("tags"), Tags))
		{
			continue;
		}
		FString Aeroway, Ref, Type;
		(*Tags)->TryGetStringField(TEXT("aeroway"), Aeroway);
		(*Tags)->TryGetStringField(TEXT("ref"), Ref);
		E->TryGetStringField(TEXT("type"), Type);
		if (Aeroway != TEXT("gate") && Aeroway != TEXT("parking_position"))
		{
			continue;
		}
		FLine L{ Ref.TrimStartAndEnd(), {} };
		if (Type == TEXT("node"))
		{
			L.LonLat.Add(FVector2D(E->GetNumberField(TEXT("lon")), E->GetNumberField(TEXT("lat"))));
		}
		else if (const TArray<TSharedPtr<FJsonValue>>* Geometry; E->TryGetArrayField(TEXT("geometry"), Geometry))
		{
			for (const TSharedPtr<FJsonValue>& G : *Geometry)
			{
				if (const TSharedPtr<FJsonObject> O = G->AsObject(); O && O->HasField(TEXT("lat")))
				{
					L.LonLat.Add(FVector2D(O->GetNumberField(TEXT("lon")), O->GetNumberField(TEXT("lat"))));
				}
			}
		}
		if (L.LonLat.IsEmpty())
		{
			continue;
		}
		if (Aeroway == TEXT("gate"))
		{
			Gates.Add({ L.Ref, L.LonLat[0] });
		}
		else if (!L.Ref.IsEmpty())
		{
			Lines.Add(MoveTemp(L));
		}
	}

	// The gate a stop point belongs to: the one with the stand's ref, else the nearest within 80 m.
	auto Dist = [](const FVector2D& A, const FVector2D& B) { return Geo::DistanceM(A.Y, A.X, B.Y, B.X); };
	auto GateFor = [&](const FString& Ref, const FVector2D& P, double MaxM) -> const FGateNode*
	{
		const FGateNode* Best = Gates.FindByPredicate([&](const FGateNode& G) { return G.Ref.Equals(Ref, ESearchCase::IgnoreCase); });
		if (Best && Dist(Best->LonLat, P) < 250.0)
		{
			return Best;
		}
		Best = nullptr;
		for (const FGateNode& G : Gates)
		{
			if (Dist(G.LonLat, P) < MaxM && (!Best || Dist(G.LonLat, P) < Dist(Best->LonLat, P)))
			{
				Best = &G;
			}
		}
		return Best;
	};
	TArray<FLine> NoGate;
	for (FLine& L : Lines)
	{
		const FGateNode* Gate = nullptr;
		FStand S;
		S.Ref = L.Ref;
		if (L.LonLat.Num() == 1)
		{
			// A stand mapped as a point faces its gate, so without one its heading is unknown.
			Gate = GateFor(L.Ref, L.LonLat[0], 80.0);
			if (!Gate)
			{
				NoGate.Add(MoveTemp(L));
				continue;
			}
			S.HeadingDeg = Geo::BearingDeg(L.LonLat[0].Y, L.LonLat[0].X, Gate->LonLat.Y, Gate->LonLat.X);
		}
		else
		{
			// A lead-in line: the nose stops at the end nearer the gate, facing along the last 15 m.
			const FGateNode* G0 = GateFor(L.Ref, L.LonLat[0], 150.0);
			const FGateNode* G1 = GateFor(L.Ref, L.LonLat.Last(), 150.0);
			const double D0 = G0 ? Dist(G0->LonLat, L.LonLat[0]) : 1e9, D1 = G1 ? Dist(G1->LonLat, L.LonLat.Last()) : 1e9;
			if (!G0 && !G1)
			{
				NoGate.Add(MoveTemp(L));
				continue;
			}
			if (D0 < D1)
			{
				Algo::Reverse(L.LonLat);
			}
			Gate = D0 < D1 ? G0 : G1;
			const FVector2D Stop = L.LonLat.Last();
			FVector2D Back = L.LonLat[0];
			for (int32 i = L.LonLat.Num() - 2; i >= 0; --i)
			{
				Back = L.LonLat[i];
				if (Dist(Back, Stop) >= 15.0)
				{
					break;
				}
			}
			S.HeadingDeg = Geo::BearingDeg(Back.Y, Back.X, Stop.Y, Stop.X);
		}
		S.Lon = L.LonLat.Last().X;
		S.Lat = L.LonLat.Last().Y;
		// A gate on the terminal beside the nose, not one across the apron.
		if (Gate && Dist(Gate->LonLat, L.LonLat.Last()) < 80.0)
		{
			S.bHasGate = true;
			S.GateLon = Gate->LonLat.X;
			S.GateLat = Gate->LonLat.Y;
		}
		Out.Add(MoveTemp(S));
	}
	if (Unfaced)
	{
		*Unfaced = NoGate.Num();
	}
	if (Pavements)
	{
		FaceStands(NoGate, *Pavements, Out);
	}

	AssignStandCodes(Out);
	return Out;
}

void FAirport::AssignStandCodes(TArray<FStand>& Out)
{
	// Code letters. Stands along a terminal are spaced by the wingspan they are built for plus the
	// wingtip clearance (4.5 m for code C, 7.5 m above), so the distance to the nearest stand beside
	// this one, facing about the same way, gives the letter. Stands whose stop marks are closer than
	// 24 m are alternatives drawn over each other, not neighbours. A stand with no neighbour keeps C,
	// or E if it is a gate with nothing within 90 m. Gates are never light aircraft stands.
	for (int32 I = 0; I < Out.Num(); ++I)
	{
		FStand& S = Out[I];
		const FVector2D Fwd(FMath::Sin(FMath::DegreesToRadians(S.HeadingDeg)), FMath::Cos(FMath::DegreesToRadians(S.HeadingDeg)));
		double Pitch = 1e9, Nearest = 1e9;
		for (int32 J = 0; J < Out.Num(); ++J)
		{
			const FStand& O = Out[J];
			if (J == I)
			{
				continue;
			}
			const FVector2D D = Geo::ToLocal(S.Lat, S.Lon, O.Lat, O.Lon);
			const double Gap = D.Size();
			const bool bSameWay = FMath::Abs(FMath::FindDeltaAngleDegrees(S.HeadingDeg, O.HeadingDeg)) < 35.0;
			if (S.bHasGate && O.bHasGate && Gap < 24.0 && bSameWay)
			{
				S.Overlaps.Add(J);
				continue;
			}
			Nearest = FMath::Min(Nearest, Gap);
			const double Along = FMath::Abs(FVector2D::DotProduct(D, Fwd)), Across = FMath::Abs(FVector2D::CrossProduct(Fwd, D));
			if (Gap > 3.0 && Across > Along && bSameWay)
			{
				Pitch = FMath::Min(Pitch, Across);
			}
		}
		if (Pitch > 150.0)
		{
			S.PitchM = 0;
			S.Code = S.bHasGate && Nearest > 90.0 ? 'E' : 'C';
			continue;
		}
		S.PitchM = Pitch;
		S.Code = Pitch < 24.0 && !S.bHasGate ? 'A' : Pitch < 48.0 ? 'C' : Pitch < 64.0 ? 'D' : Pitch < 82.0 ? 'E' : 'F';
	}
}

void FAirport::ClearStandsOfBuildings(TArray<FStand>& Stands, TArray<FPavement>& Pavements)
{
	constexpr double ClearM = 7.5, MostM = 8.0;
	int32 Moved = 0;
	for (FStand& S : Stands)
	{
		if (!S.bHasGate || S.Code < 'E')
		{
			continue;
		}
		// The nearest wall on each side, beside where the wings and the engines are.
		const double Half = FStand::CodeSpanM('E') / 2, H = FMath::DegreesToRadians(S.HeadingDeg);
		const FVector2D Fwd(FMath::Sin(H), FMath::Cos(H)), Right(Fwd.Y, -Fwd.X);
		double Room[2] = { 1e9, 1e9 };   // left, right
		for (const FPavement& B : Pavements)
		{
			if (B.Kind != FPavement::EKind::Building || B.LonLat.IsEmpty() || B.MinHeightM > 12.0)
			{
				continue;
			}
			for (int32 K = 0; K + 1 < B.LonLat.Num(); ++K)
			{
				const FVector2D P = Geo::ToLocal(S.Lat, S.Lon, B.LonLat[K].Y, B.LonLat[K].X), Q = Geo::ToLocal(S.Lat, S.Lon, B.LonLat[K + 1].Y, B.LonLat[K + 1].X);
				if (FMath::Min(P.Size(), Q.Size()) > 400.0)
				{
					continue;
				}
				const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FVector2D::Distance(P, Q) / 2.0), 1, 400);
				for (int32 I = 0; I <= Steps; ++I)
				{
					const FVector2D At = FMath::Lerp(P, Q, double(I) / Steps);
					const double Aft = -FVector2D::DotProduct(At, Fwd), Across = FVector2D::DotProduct(At, Right);
					if (Aft > 28.0 && Aft < 54.0 && FMath::Abs(Across) > 12.0)
					{
						double& Side = Room[Across > 0 ? 1 : 0];
						Side = FMath::Min(Side, FMath::Abs(Across) - Half);
					}
				}
			}
		}
		const int32 Tight = Room[1] < Room[0] ? 1 : 0;
		if (Room[Tight] >= ClearM)
		{
			continue;
		}
		// Never closer to the other side than this one ends up.
		const double Move = FMath::Min3(ClearM - Room[Tight], MostM, (Room[1 - Tight] - Room[Tight]) / 2);
		if (Room[Tight] + Move < 2.0)
		{
			S.Code = 'D';   // no room for a 777 even so
		}
		if (Move < 0.5)
		{
			continue;
		}
		double Lat2, Lon2;
		Geo::Offset(S.Lat, S.Lon, S.HeadingDeg + (Tight == 1 ? -90.0 : 90.0), Move, Lat2, Lon2);
		// The taxilane leading in goes with it, less and less out to 60 m from the tail.
		const FVector2D Shift = Right * (Tight == 1 ? -Move : Move), Tail = Fwd * -60.0;
		for (FPavement& T : Pavements)
		{
			if (T.Kind != FPavement::EKind::Taxiway)
			{
				continue;
			}
			for (FVector2D& LL : T.LonLat)
			{
				const FVector2D At = Geo::ToLocal(S.Lat, S.Lon, LL.Y, LL.X);
				const double Share = 1.0 - FVector2D::Distance(At, Tail) / 60.0;
				if (Share > 0)
				{
					LL = Geo::FromLocal(S.Lat, S.Lon, At + Shift * FMath::Min(1.0, Share * 2.0));
				}
			}
		}
		S.Lat = Lat2;
		S.Lon = Lon2;
		++Moved;
		UE_LOG(LogTemp, Log, TEXT("Stand %s: wingtip %.1f m from a wall, moved %.1f m %s"), *S.Ref, Room[Tight], Move, Tight == 1 ? TEXT("left") : TEXT("right"));
	}
	if (Moved)
	{
		UE_LOG(LogTemp, Log, TEXT("%d stands moved away from buildings"), Moved);
	}
}

double FStand::CodeSpanM(TCHAR Code)
{
	switch (Code)
	{
	case 'A': return 15.0;
	case 'B': return 24.0;
	case 'C': return 36.0;
	case 'D': return 52.0;
	case 'E': return 65.0;
	default: return 80.0;
	}
}

double FStand::CodeLengthM(TCHAR Code)
{
	switch (Code)
	{
	case 'A': return 10.0;
	case 'B': return 27.0;
	case 'C': return 40.0;
	case 'D': return 55.0;
	case 'E': return 74.0;
	default: return 73.0;
	}
}

void FAirport::FindUnmarkedTower(TArray<FPavement>& Pavements)
{
	FPavement* Tallest = nullptr;
	double Next = 0;
	for (FPavement& P : Pavements)
	{
		if (P.Kind != FPavement::EKind::Building)
		{
			continue;
		}
		if (P.Use == FPavement::EUse::Tower)
		{
			return;
		}
		if (!Tallest || P.HeightM > Tallest->HeightM)
		{
			Next = Tallest ? Tallest->HeightM : 0.0;
			Tallest = &P;
		}
		else
		{
			Next = FMath::Max(Next, P.HeightM);
		}
	}
	if (!Tallest || Tallest->HeightM < 45.0 || Tallest->HeightM < Next * 1.6 || Tallest->Use != FPavement::EUse::Other || Tallest->LonLat.Num() < 4)
	{
		return;
	}
	const FVector2D O = Tallest->LonLat[0];
	const double Kx = 111320.0 * FMath::Cos(FMath::DegreesToRadians(O.Y));
	double Area = 0;
	for (int32 K = 0; K + 1 < Tallest->LonLat.Num(); ++K)
	{
		const FVector2D A = (Tallest->LonLat[K] - O) * FVector2D(Kx, 110540.0), B = (Tallest->LonLat[K + 1] - O) * FVector2D(Kx, 110540.0);
		Area += FVector2D::CrossProduct(A, B) / 2;
	}
	if (FMath::Abs(Area) < 3000.0)
	{
		Tallest->Use = FPavement::EUse::Tower;
		Tallest->HeightM -= 5.5;   // from the roof's height to the cab's floor
	}
}

TArray<FPavement> FAirport::ParseOverpass(const FString& Json, double DefaultWidthM)
{
	TArray<FPavement> Out;
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
	{
		return Out;
	}
	auto Points = [](const TArray<TSharedPtr<FJsonValue>>& Geometry)
	{
		TArray<FVector2D> P;
		for (const TSharedPtr<FJsonValue>& G : Geometry)
		{
			const TSharedPtr<FJsonObject> O = G->AsObject();
			if (O && O->HasField(TEXT("lat")))
			{
				P.Add(FVector2D(O->GetNumberField(TEXT("lon")), O->GetNumberField(TEXT("lat"))));
			}
		}
		return P;
	};
	auto Str = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Field)
	{
		FString V;
		O->TryGetStringField(Field, V);  // missing tags are normal, and GetStringField would log each
		return V;
	};
	auto Closed = [](const TArray<FVector2D>& P) { return P.Num() >= 4 && P[0].Equals(P.Last(), 1e-9); };
	const TArray<TSharedPtr<FJsonValue>>* Elements;
	if (!Root->TryGetArrayField(TEXT("elements"), Elements))
	{
		return Out;
	}
	for (const TSharedPtr<FJsonValue>& V : *Elements)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		const TSharedPtr<FJsonObject>* Tags;
		if (!E || !E->TryGetObjectField(TEXT("tags"), Tags))
		{
			continue;
		}
		const FString Aeroway = Str((*Tags), TEXT("aeroway"));
		const FString Building = Str((*Tags), TEXT("building"));
		const bool bApron = Aeroway == TEXT("apron");
		const bool bTaxi = Aeroway == TEXT("taxiway") || Aeroway == TEXT("taxilane");
		// Canopies, carports and ruins would hide what is under them or isn't there.
		const bool bBuilding = !bApron && !bTaxi
			&& ((!Building.IsEmpty() && Building != TEXT("no") && Building != TEXT("roof") && Building != TEXT("carport") && Building != TEXT("ruins"))
				|| Aeroway == TEXT("terminal") || Aeroway == TEXT("hangar"));
		if (!bApron && !bTaxi && !bBuilding)
		{
			continue;
		}
		FPavement Template;
		bool bGuessedHangar = false;
		// A hangar with no height on the map: from its size, about 6 m for a light aircraft's or a
		// row of T-hangars, 14 m for a maintenance hangar 100 m across, 22 m at most for a widebody's.
		auto SizeHangar = [&bGuessedHangar](FPavement& P)
		{
			if (!bGuessedHangar || P.LonLat.Num() < 3)
			{
				return;
			}
			const double Kx = 111320.0 * FMath::Cos(FMath::DegreesToRadians(P.LonLat[0].Y)), Ky = 110540.0;
			double A = 0;
			for (int32 I = 0, J = P.LonLat.Num() - 1; I < P.LonLat.Num(); J = I++)
			{
				A += (P.LonLat[J].X - P.LonLat[I].X) * Kx * (P.LonLat[J].Y + P.LonLat[I].Y) * Ky;
			}
			P.HeightM = FMath::Clamp(3.5 + 0.12 * FMath::Sqrt(FMath::Abs(A) / 2.0), 5.0, 22.0);
		};
		if (bBuilding)
		{
			Template.Kind = FPavement::EKind::Building;
			Template.bHouse = Building == TEXT("house") || Building == TEXT("detached") || Building == TEXT("semidetached_house")
				|| Building == TEXT("terrace") || Building == TEXT("bungalow") || Building == TEXT("garage") || Building == TEXT("shed");
			// Radar, cooling and radio towers are buildings like any other, without a glass cab on top.
			const FString TowerType = Str((*Tags), TEXT("tower:type")), TowerName = Str((*Tags), TEXT("name"));
			const bool bControlTower = Aeroway == TEXT("control_tower") || Aeroway == TEXT("tower") || Building == TEXT("control_tower")
				|| TowerType == TEXT("aircraft_control") || TowerType == TEXT("control_tower") || TowerType == TEXT("control")
				|| (TowerType.IsEmpty() && (Str((*Tags), TEXT("man_made")) == TEXT("tower") || TowerName.EndsWith(TEXT("Control Tower"))));
			Template.Use = Aeroway == TEXT("terminal") || Building == TEXT("terminal") || (Building == TEXT("transportation") && !bControlTower) ? FPavement::EUse::Terminal
				: Aeroway == TEXT("hangar") || Building == TEXT("hangar") ? FPavement::EUse::Hangar
				: bControlTower ? FPavement::EUse::Tower
				: Building == TEXT("parking") || Str((*Tags), TEXT("amenity")) == TEXT("parking") ? FPavement::EUse::Parking
				: Str((*Tags), TEXT("amenity")) == TEXT("fire_station") || Building == TEXT("fire_station") || Str((*Tags), TEXT("emergency")) == TEXT("fire_station") ? FPavement::EUse::FireStation
				: FPavement::EUse::Other;
			// "12", "12 m", "40 ft" or "40'"; else 3.2 m a storey; else a guess by use.
			auto Metres = [&](const TCHAR* Field)
			{
				const FString V = Str((*Tags), Field);
				return FCString::Atod(*V) * (V.Contains(TEXT("ft")) || V.Contains(TEXT("'")) ? 0.3048 : 1.0);
			};
			const double Levels = FCString::Atod(*Str((*Tags), TEXT("building:levels")));
			const double Guess[] = { 8.0, 18.0, 20.0, 40.0, 12.0, 8.0 };
			static_assert(UE_ARRAY_COUNT(Guess) == int32(FPavement::EUse::FireStation) + 1, "one height guess per building use");
			const double H = Metres(TEXT("height"));
			bGuessedHangar = !(H > 2 && H < 300) && Levels < 1 && Template.Use == FPavement::EUse::Hangar;
			// A control tower's levels are its rooms, not its shaft, so they say nothing of its height.
			Template.HeightM = H > 2 && H < 300 ? H : Levels >= 1 && !(Template.Use == FPavement::EUse::Tower && Levels < 12) ? Levels * 3.2 + 1.0 : Guess[int32(Template.Use)];
			if (Template.Use == FPavement::EUse::Tower && H > 20.0)
			{
				Template.HeightM -= 5.5;   // the map gives the roof's height, and here it means the cab's floor
			}
			Template.MinHeightM = FMath::Clamp(Metres(TEXT("min_height")), 0.0, Template.HeightM - 1.0);
		}
		else if (bApron)
		{
			Template.Kind = FPavement::EKind::Apron;
		}
		const int64 Id = int64(E->GetNumberField(TEXT("id")));
		Template.OsmId = Str(E, TEXT("type")) == TEXT("relation") ? -Id : Id;
		if (Str(E, TEXT("type")) == TEXT("relation"))
		{
			// Multipolygon aprons and buildings: the outer rings, each on its own. A ring is often
			// split over several ways (SFO's International Terminal over 18), so open pieces are
			// joined end to end, either way round, until they close. Holes are left out.
			const TArray<TSharedPtr<FJsonValue>>* Members;
			if (!bTaxi && E->TryGetArrayField(TEXT("members"), Members))
			{
				TArray<TArray<FVector2D>> Pieces;
				for (const TSharedPtr<FJsonValue>& M : *Members)
				{
					const TSharedPtr<FJsonObject> MO = M->AsObject();
					const TArray<TSharedPtr<FJsonValue>>* Geometry;
					if (MO && Str(MO, TEXT("role")) == TEXT("outer") && MO->TryGetArrayField(TEXT("geometry"), Geometry))
					{
						TArray<FVector2D> Pts = Points(*Geometry);
						if (Pts.Num() >= 2)
						{
							Pieces.Add(MoveTemp(Pts));
						}
					}
				}
				auto Same = [](const FVector2D& A, const FVector2D& B) { return A.Equals(B, 1e-7); };
				while (!Pieces.IsEmpty())
				{
					TArray<FVector2D> Ring = Pieces.Pop();
					bool bGrew = true;
					while (!Closed(Ring) && bGrew)
					{
						bGrew = false;
						for (int32 K = 0; K < Pieces.Num(); ++K)
						{
							TArray<FVector2D>& Pc = Pieces[K];
							if (Same(Ring.Last(), Pc[0]))
							{
								Ring.Append(Pc.GetData() + 1, Pc.Num() - 1);
							}
							else if (Same(Ring.Last(), Pc.Last()))
							{
								for (int32 J = Pc.Num() - 2; J >= 0; --J) { Ring.Add(Pc[J]); }
							}
							else if (Same(Ring[0], Pc.Last()))
							{
								Ring.Insert(Pc.GetData(), Pc.Num() - 1, 0);
							}
							else if (Same(Ring[0], Pc[0]))
							{
								for (int32 J = 1; J < Pc.Num(); ++J) { Ring.Insert(Pc[J], 0); }
							}
							else
							{
								continue;
							}
							Pieces.RemoveAtSwap(K);
							bGrew = true;
							break;
						}
					}
					if (Closed(Ring))
					{
						FPavement P = Template;
						P.LonLat = MoveTemp(Ring);
						SizeHangar(P);
						Out.Add(MoveTemp(P));
					}
				}
			}
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Geometry;
		if (!E->TryGetArrayField(TEXT("geometry"), Geometry))
		{
			continue;
		}
		FPavement P = Template;
		P.LonLat = Points(*Geometry);
		if (P.LonLat.Num() < 2)
		{
			continue;
		}
		if (bBuilding)
		{
			if (Closed(P.LonLat))
			{
				SizeHangar(P);
				Out.Add(MoveTemp(P));
			}
			continue;
		}
		if (bApron || (Closed(P.LonLat) && Str((*Tags), TEXT("area")) == TEXT("yes")))
		{
			if (!Closed(P.LonLat))
			{
				continue;
			}
			P.Kind = bApron ? FPavement::EKind::Apron : FPavement::EKind::TaxiwayArea;
		}
		else
		{
			// "23", "23 m", "75 ft" or "75'".
			const FString W = Str((*Tags), TEXT("width"));
			double Width = FCString::Atod(*W);
			if (W.Contains(TEXT("ft")) || W.Contains(TEXT("'")))
			{
				Width *= 0.3048;
			}
			P.WidthM = Width >= 5 && Width <= 60 ? Width : DefaultWidthM * (Aeroway == TEXT("taxilane") ? 0.7 : 1.0);
			P.Ref = Str((*Tags), TEXT("ref")).TrimStartAndEnd();
		}
		Out.Add(MoveTemp(P));
	}
	return Out;
}

void FAirport::ParseGreenery(const FString& Json, TArray<TArray<FVector2D>>& Woods, TArray<TArray<FVector2D>>& Parks, TArray<FVector2D>& Trees)
{
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Elements;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root || !Root->TryGetArrayField(TEXT("elements"), Elements))
	{
		return;
	}
	for (const TSharedPtr<FJsonValue>& V : *Elements)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		const TSharedPtr<FJsonObject>* Tags;
		if (!E || !E->TryGetObjectField(TEXT("tags"), Tags))
		{
			continue;
		}
		FString Natural, Landuse, Leisure, Type;
		(*Tags)->TryGetStringField(TEXT("natural"), Natural);
		(*Tags)->TryGetStringField(TEXT("landuse"), Landuse);
		(*Tags)->TryGetStringField(TEXT("leisure"), Leisure);
		E->TryGetStringField(TEXT("type"), Type);
		if (Type == TEXT("node"))
		{
			if (Natural == TEXT("tree"))
			{
				Trees.Add(FVector2D(E->GetNumberField(TEXT("lon")), E->GetNumberField(TEXT("lat"))));
			}
			continue;
		}
		const bool bWood = Natural == TEXT("wood") || Landuse == TEXT("forest");
		const bool bPark = Leisure == TEXT("park") || Leisure == TEXT("garden");
		const TArray<TSharedPtr<FJsonValue>>* Geometry;
		if ((!bWood && !bPark) || Type != TEXT("way") || !E->TryGetArrayField(TEXT("geometry"), Geometry))
		{
			continue;
		}
		TArray<FVector2D> P;
		for (const TSharedPtr<FJsonValue>& G : *Geometry)
		{
			const TSharedPtr<FJsonObject> O = G->AsObject();
			if (O && O->HasField(TEXT("lat")))
			{
				P.Add(FVector2D(O->GetNumberField(TEXT("lon")), O->GetNumberField(TEXT("lat"))));
			}
		}
		if (P.Num() >= 4 && P[0].Equals(P.Last(), 1e-9))
		{
			(bWood ? Woods : Parks).Add(MoveTemp(P));
		}
	}
}

TArray<FRunway*> FAirportDatabase::RunwaysIn(double South, double West, double North, double East, double MarginM)
{
	TArray<FRunway*> Out;
	const double MidLat = (South + North) / 2, MidLon = (West + East) / 2;
	// Airports sit within ~5 km of their runways, so search a circle around the box.
	const double Radius = Geo::DistanceM(South, West, North, East) / 2 + MarginM + 8000;
	const double MLat = MarginM / 111000.0;
	const double MLon = MarginM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(MidLat))));
	for (FAirport* A : Near(MidLat, MidLon, Radius))
	{
		for (FRunway& R : A->Runways)
		{
			const double S = FMath::Min(R.Ends[0].Lat, R.Ends[1].Lat), N = FMath::Max(R.Ends[0].Lat, R.Ends[1].Lat);
			const double W = FMath::Min(R.Ends[0].Lon, R.Ends[1].Lon), E = FMath::Max(R.Ends[0].Lon, R.Ends[1].Lon);
			if (N + MLat >= South && S - MLat <= North && E + MLon >= West && W - MLon <= East)
			{
				Out.Add(&R);
			}
		}
	}
	return Out;
}

void FAirportDatabase::Resolve(FRunway& Rwy, TFunctionRef<double(double, double)> TerrainHeightMsl)
{
	for (int32 E = 0; E < 2; ++E)
	{
		const FRunwayEnd& End = Rwy.Ends[E];
		const double Msl = End.ElevationFt != 0 ? End.ElevationFt * FtToM : TerrainHeightMsl(End.Lat, End.Lon);
		Rwy.HeightM[E] = Msl + FGeoid::Height(End.Lat, End.Lon);
	}
	Rwy.bResolved = true;
}

namespace Geo
{
	double DistanceM(double Lat0, double Lon0, double Lat1, double Lon1)
	{
		const double P0 = FMath::DegreesToRadians(Lat0), P1 = FMath::DegreesToRadians(Lat1);
		const double DP = P1 - P0, DL = FMath::DegreesToRadians(Lon1 - Lon0);
		const double A = FMath::Square(FMath::Sin(DP / 2)) + FMath::Cos(P0) * FMath::Cos(P1) * FMath::Square(FMath::Sin(DL / 2));
		return 2 * EarthRadiusM * FMath::Asin(FMath::Min(1.0, FMath::Sqrt(A)));
	}

	double BearingDeg(double Lat0, double Lon0, double Lat1, double Lon1)
	{
		const double P0 = FMath::DegreesToRadians(Lat0), P1 = FMath::DegreesToRadians(Lat1);
		const double DL = FMath::DegreesToRadians(Lon1 - Lon0);
		const double Y = FMath::Sin(DL) * FMath::Cos(P1);
		const double X = FMath::Cos(P0) * FMath::Sin(P1) - FMath::Sin(P0) * FMath::Cos(P1) * FMath::Cos(DL);
		return FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(Y, X)) + 360.0, 360.0);
	}

	FVector2D ToLocal(double Lat0, double Lon0, double Lat, double Lon)
	{
		const double Mpd = EarthRadiusM * PI / 180.0;
		return FVector2D((Lon - Lon0) * Mpd * FMath::Cos(FMath::DegreesToRadians(Lat0)), (Lat - Lat0) * Mpd);
	}

	FVector2D FromLocal(double Lat0, double Lon0, const FVector2D& M)
	{
		const double Mpd = EarthRadiusM * PI / 180.0;
		return FVector2D(Lon0 + M.X / (Mpd * FMath::Cos(FMath::DegreesToRadians(Lat0))), Lat0 + M.Y / Mpd);
	}

	double MagneticVariationDeg(double Lat, double Lon, double AltM)
	{
		constexpr int32 N = 12;
		struct FWmm { double Epoch = 0; double G[N + 1][N + 1] = {}, H[N + 1][N + 1] = {}, Gd[N + 1][N + 1] = {}, Hd[N + 1][N + 1] = {}; bool bOk = false; };
		static const FWmm Wmm = []
		{
			FWmm W;
			TArray<FString> Lines;
			if (!FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectDir() / TEXT("Data/WMM2025.COF"))) || Lines.IsEmpty())
			{
				UE_LOG(LogGeoData, Error, TEXT("Could not read Data/WMM2025.COF; magnetic variation is 0"));
				return W;
			}
			TArray<FString> F;
			Lines[0].ParseIntoArrayWS(F);
			W.Epoch = F.IsEmpty() ? 2025.0 : FCString::Atod(*F[0]);
			// Schmidt semi-normalisation folded into the coefficients once.
			double S[N + 1][N + 1] = {};
			S[0][0] = 1;
			for (int32 n = 1; n <= N; ++n)
			{
				S[n][0] = S[n - 1][0] * (2 * n - 1) / n;
				for (int32 m = 1; m <= n; ++m)
				{
					S[n][m] = S[n][m - 1] * FMath::Sqrt(double(n - m + 1) * (m == 1 ? 2 : 1) / (n + m));
				}
			}
			for (int32 L = 1; L < Lines.Num(); ++L)
			{
				Lines[L].ParseIntoArrayWS(F);
				if (F.Num() < 6 || F[0].StartsWith(TEXT("9999")))
				{
					continue;
				}
				const int32 n = FCString::Atoi(*F[0]), m = FCString::Atoi(*F[1]);
				if (n >= 1 && n <= N && m >= 0 && m <= n)
				{
					W.G[n][m] = FCString::Atod(*F[2]) * S[n][m];
					W.H[n][m] = FCString::Atod(*F[3]) * S[n][m];
					W.Gd[n][m] = FCString::Atod(*F[4]) * S[n][m];
					W.Hd[n][m] = FCString::Atod(*F[5]) * S[n][m];
				}
			}
			W.bOk = true;
			return W;
		}();
		if (!Wmm.bOk)
		{
			return 0.0;
		}
		// Today as a decimal year, held to the model's five years.
		const FDateTime Now = FDateTime::UtcNow();
		const double Year = FMath::Clamp(Now.GetYear() + (Now.GetDayOfYear() - 1) / 365.25, Wmm.Epoch, Wmm.Epoch + 5.0), Dt = Year - Wmm.Epoch;
		// Geodetic (WGS84) to geocentric spherical.
		const double A = 6378.137, Fl = 1.0 / 298.257223563, E2 = Fl * (2.0 - Fl), Ref = 6371.2, Hkm = AltM / 1000.0;
		const double Ph = FMath::DegreesToRadians(Lat), Rc = A / FMath::Sqrt(1.0 - E2 * FMath::Square(FMath::Sin(Ph)));
		const double Px = (Rc + Hkm) * FMath::Cos(Ph), Pz = (Rc * (1.0 - E2) + Hkm) * FMath::Sin(Ph);
		const double R = FMath::Sqrt(Px * Px + Pz * Pz), Phc = FMath::Asin(Pz / R);
		const double Ct = FMath::Sin(Phc), St = FMath::Max(FMath::Cos(Phc), 1e-9), Lam = FMath::DegreesToRadians(Lon);
		double P[N + 1][N + 1] = {}, DP[N + 1][N + 1] = {};
		P[0][0] = 1;
		for (int32 n = 1; n <= N; ++n)
		{
			for (int32 m = 0; m <= n; ++m)
			{
				if (n == m)
				{
					P[n][m] = St * P[n - 1][m - 1];
					DP[n][m] = St * DP[n - 1][m - 1] + Ct * P[n - 1][m - 1];
				}
				else if (n == 1 || m == n - 1)
				{
					P[n][m] = Ct * P[n - 1][m];
					DP[n][m] = Ct * DP[n - 1][m] - St * P[n - 1][m];
				}
				else
				{
					const double K = (double((n - 1) * (n - 1)) - m * m) / ((2.0 * n - 1) * (2.0 * n - 3));
					P[n][m] = Ct * P[n - 1][m] - K * P[n - 2][m];
					DP[n][m] = Ct * DP[n - 1][m] - St * P[n - 1][m] - K * DP[n - 2][m];
				}
			}
		}
		double Br = 0, Bt = 0, Bp = 0;
		for (int32 n = 1; n <= N; ++n)
		{
			const double Ar = FMath::Pow(Ref / R, n + 2);
			for (int32 m = 0; m <= n; ++m)
			{
				const double G = Wmm.G[n][m] + Dt * Wmm.Gd[n][m], H = Wmm.H[n][m] + Dt * Wmm.Hd[n][m];
				const double Cm = FMath::Cos(m * Lam), Sm = FMath::Sin(m * Lam);
				Br += (n + 1) * Ar * (G * Cm + H * Sm) * P[n][m];
				Bt -= Ar * (G * Cm + H * Sm) * DP[n][m];
				Bp += Ar * m * (G * Sm - H * Cm) * P[n][m] / St;
			}
		}
		// North and east in the geocentric frame, north turned to the geodetic one.
		const double Psi = Phc - Ph;
		const double X = -Bt * FMath::Cos(Psi) + Br * FMath::Sin(Psi), Y = Bp;
		return FMath::RadiansToDegrees(FMath::Atan2(Y, X));
	}

	void Offset(double Lat, double Lon, double HeadingDeg, double DistM, double& OutLat, double& OutLon)
	{
		const double D = DistM / EarthRadiusM, H = FMath::DegreesToRadians(HeadingDeg);
		const double P0 = FMath::DegreesToRadians(Lat), L0 = FMath::DegreesToRadians(Lon);
		const double P1 = FMath::Asin(FMath::Sin(P0) * FMath::Cos(D) + FMath::Cos(P0) * FMath::Sin(D) * FMath::Cos(H));
		const double L1 = L0 + FMath::Atan2(FMath::Sin(H) * FMath::Sin(D) * FMath::Cos(P0), FMath::Cos(D) - FMath::Sin(P0) * FMath::Sin(P1));
		OutLat = FMath::RadiansToDegrees(P1);
		OutLon = FMath::RadiansToDegrees(L1);
	}
}

FNavaidDatabase& FNavaidDatabase::Get()
{
	static FNavaidDatabase Db;
	return Db;
}

FNavaidDatabase::FNavaidDatabase()
{
	const FString Path = FPaths::ProjectDir() / TEXT("Data/navaids.tsv");
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
	{
		UE_LOG(LogGeoData, Warning, TEXT("No navaid list at %s; routes can only use airports and lat/lon points"), *Path);
		return;
	}
	for (int32 K = 1; K < Lines.Num(); ++K)
	{
		TArray<FString> F;
		Lines[K].ParseIntoArray(F, TEXT("\t"), /*InCullEmpty=*/false);
		if (F.Num() < 8)
		{
			continue;
		}
		FNavaid& N = Navaids.AddDefaulted_GetRef();
		N.Ident = F[0];
		N.Type = F[1];
		N.FreqKhz = FCString::Atod(*F[2]);
		N.Lat = FCString::Atod(*F[3]);
		N.Lon = FCString::Atod(*F[4]);
		N.Name = F[7];
		const int32 Index = Navaids.Num() - 1;
		ByIdent.Add(N.Ident, Index);
		ByCell.Add(Cell(FMath::FloorToInt32(N.Lat), FMath::FloorToInt32(N.Lon)), Index);
	}
	UE_LOG(LogGeoData, Log, TEXT("%d navaids"), Navaids.Num());
}

const FNavaid* FNavaidDatabase::FindNearest(const FString& Ident, double Lat, double Lon) const
{
	const FNavaid* Best = nullptr;
	double BestD = DBL_MAX;
	const FString Key = Ident.ToUpper();
	for (auto It = ByIdent.CreateConstKeyIterator(Key); It; ++It)
	{
		const FNavaid& N = Navaids[It.Value()];
		const double D = Geo::DistanceM(Lat, Lon, N.Lat, N.Lon);
		if (D < BestD)
		{
			BestD = D;
			Best = &N;
		}
	}
	return Best;
}

TArray<const FNavaid*> FNavaidDatabase::Near(double Lat, double Lon, double RadiusM) const
{
	TArray<const FNavaid*> Out;
	const int32 DLat = FMath::CeilToInt32(RadiusM / 111000.0);
	const int32 DLon = FMath::Min(180, FMath::CeilToInt32(RadiusM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat))))));
	for (int32 La = FMath::FloorToInt32(Lat) - DLat; La <= FMath::FloorToInt32(Lat) + DLat; ++La)
	{
		if (La < -90 || La >= 90)
		{
			continue;
		}
		for (int32 Lo = FMath::FloorToInt32(Lon) - DLon; Lo <= FMath::FloorToInt32(Lon) + DLon; ++Lo)
		{
			for (auto It = ByCell.CreateConstKeyIterator(Cell(La, Lo)); It; ++It)
			{
				const FNavaid& N = Navaids[It.Value()];
				if (Geo::DistanceM(Lat, Lon, N.Lat, N.Lon) <= RadiusM)
				{
					Out.Add(&N);
				}
			}
		}
	}
	return Out;
}
