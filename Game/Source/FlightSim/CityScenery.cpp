#include "CityScenery.h"
#include "VectorTiles.h"
#include "AircraftPawn.h"
#include "FlightSimGameMode.h"

#include "CesiumGeoreference.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ConstructorHelpers.h"
#include "GeoData.h"
#include "MeshBuild.h"
#include "OpenTerrainServer.h"

using namespace FlightMesh;

/** Buildings and greenery for one tile, read on a worker thread. */
struct FCityParsed
{
	TArray<FPavement> Buildings;
	TArray<TArray<FVector2D>> Woods, Parks;
	TArray<FVector2D> Trees;
};

namespace
{
	/** One building ready to extrude: its outline in metres from the tile's centre and the ground under it. */
	struct FCityBuilding
	{
		FPavement B;
		TArray<FVector2D> P;
		double Ground;
	};
	struct FCityTree
	{
		FVector Pos;   // tile-local mesh space, centimetres
		float Size;    // metres
		bool bConifer;
		bool bGarden = false;   // a garden tree, not on the map: drawn only within 4 km
	};

	/** Even-odd test of a point against a closed outline. */
	bool Inside(const TArray<FVector2D>& Poly, const FVector2D& Q)
	{
		bool bIn = false;
		for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
		{
			const FVector2D& A = Poly[I];
			const FVector2D& B = Poly[J];
			if ((A.Y > Q.Y) != (B.Y > Q.Y) && Q.X < (B.X - A.X) * (Q.Y - A.Y) / (B.Y - A.Y) + A.X)
			{
				bIn = !bIn;
			}
		}
		return bIn;
	}

	double Area(const TArray<FVector2D>& P)
	{
		double A = 0;
		for (int32 K = 0; K < P.Num(); ++K)
		{
			A += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]) / 2;
		}
		return FMath::Abs(A);
	}

	/**
	 * A wall colour for a building, steady for its id: plaster, stucco, sand, brick and concrete
	 * for most, more glass and steel the taller it is. Alpha asks M_Building for windows (fewer on
	 * houses, more on towers).
	 */
	FLinearColor WallColour(const FPavement& B)
	{
		static const FLinearColor Light[] = {
			FLinearColor(0.46f, 0.44f, 0.40f), FLinearColor(0.38f, 0.32f, 0.24f), FLinearColor(0.42f, 0.37f, 0.29f),
			FLinearColor(0.33f, 0.33f, 0.32f), FLinearColor(0.40f, 0.34f, 0.30f), FLinearColor(0.30f, 0.27f, 0.22f) };
		static const FLinearColor Solid[] = {
			FLinearColor(0.24f, 0.11f, 0.07f), FLinearColor(0.20f, 0.19f, 0.18f), FLinearColor(0.28f, 0.26f, 0.23f) };
		static const FLinearColor Tall[] = {
			FLinearColor(0.07f, 0.10f, 0.14f), FLinearColor(0.12f, 0.13f, 0.14f), FLinearColor(0.20f, 0.21f, 0.22f), FLinearColor(0.30f, 0.29f, 0.26f) };
		const uint32 H = GetTypeHash(B.OsmId) * 2654435761u;
		FLinearColor C;
		if (B.HeightM > 35.0)
		{
			C = Tall[H % UE_ARRAY_COUNT(Tall)];
			C.A = 0.52f;
		}
		else if (B.bHouse || (H >> 8) % 3 != 0)
		{
			C = Light[H % UE_ARRAY_COUNT(Light)];
			C.A = B.bHouse ? 0.66f : 0.6f;
		}
		else
		{
			C = Solid[H % UE_ARRAY_COUNT(Solid)];
			C.A = 0.6f;
		}
		return C * (0.9f + 0.2f * ((H >> 16) % 100) / 100.0f);
	}
}

ACityScenery::ACityScenery()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Game/Meshes/SM_Crown.SM_Crown"));   // 80 triangles; the engine sphere has thousands per tree
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	Sphere = SphereMesh.Object;
	Cone = ConeMesh.Object;
	Cylinder = CylinderMesh.Object;
}

void ACityScenery::Init(TSharedPtr<FOpenTerrainServer> InTerrain)
{
	Terrain = InTerrain;
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Building.M_Building")))
	{
		BuildingMaterial = UMaterialInstanceDynamic::Create(M, this);
	}
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Foliage.M_Foliage")))
	{
		// The season where the flight starts: spring green, summer, autumn colours or bare
		// branches, and snow on everything when it is snowing.
		FString Dep, Rwy, Season;
		double Lat = 0, Lon = 0;
		if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
		{
			Mode->GetDeparture(Dep, Rwy, Lat, Lon);
		}
		const bool bSnow = AAircraftPawn::GetRunwayCondition() == 2;
		const FLinearColor Leaf = SeasonLeafColour(Lat, FDateTime::UtcNow().GetDayOfYear(), bSnow, Season);
		LeafMaterial = UMaterialInstanceDynamic::Create(M, this);
		LeafMaterial->SetVectorParameterValue(TEXT("Colour"), Leaf);
		LeafMaterial->SetScalarParameterValue(TEXT("Bare"), Season.StartsWith(TEXT("bare")) && FMath::Abs(Lat) > 39.0 ? 1.0f : 0.0f);   // further south most keep their leaves
		NeedleMaterial = UMaterialInstanceDynamic::Create(M, this);
		NeedleMaterial->SetScalarParameterValue(TEXT("Tiers"), 1.0f);
		NeedleMaterial->SetVectorParameterValue(TEXT("Colour"), bSnow ? FLinearColor(0.32f, 0.35f, 0.36f) : FLinearColor(0.045f, 0.08f, 0.045f));
		UE_LOG(LogTemp, Log, TEXT("CITY trees: %s at %.1f %s, day %d (leaves %.3f, %.3f, %.3f)"), *Season, FMath::Abs(Lat), Lat >= 0 ? TEXT("N") : TEXT("S"),
			FDateTime::UtcNow().GetDayOfYear(), Leaf.R, Leaf.G, Leaf.B);
		BarkMaterial = UMaterialInstanceDynamic::Create(M, this);
		BarkMaterial->SetScalarParameterValue(TEXT("Cut"), 0.0f);
		BarkMaterial->SetVectorParameterValue(TEXT("Colour"), FLinearColor(0.055f, 0.04f, 0.028f));
	}
	SetLightBrightness(400);
	ReadIndex();
}

FLinearColor ACityScenery::SeasonLeafColour(double Lat, int32 DayOfYear, bool bSnow, FString& Season)
{
	const FLinearColor Summer(0.085f, 0.13f, 0.045f), Spring(0.11f, 0.17f, 0.05f), Autumn(0.20f, 0.10f, 0.03f), Bare(0.06f, 0.05f, 0.04f);
	// How seasonal the trees are: none in the tropics, fully from 45 degrees (mild coasts at 35
	// to 40 keep many evergreens, so they turn about half way).
	const double Strength = FMath::Clamp((FMath::Abs(Lat) - 25.0) / 20.0, 0.0, 1.0);
	// The day counted from the start of the northern year; the southern seasons are half a year on.
	const int32 D = Lat >= 0 ? DayOfYear : (DayOfYear + 182) % 365;
	// Further north it all comes earlier in autumn and later in spring, about 2 days a degree.
	const int32 Shift = FMath::RoundToInt((FMath::Abs(Lat) - 45.0) * 2.0);
	FLinearColor C = Summer;
	Season = TEXT("summer leaves");
	if (D < 95 + Shift || D > 330 - Shift)
	{
		C = Bare;
		Season = TEXT("bare winter branches");
	}
	else if (D < 135 + Shift)
	{
		C = Spring;
		Season = TEXT("spring green");
	}
	else if (D > 275 - Shift)
	{
		C = Autumn;
		Season = TEXT("autumn colours");
	}
	C = FLinearColor::LerpUsingHSV(Summer, C, float(Strength));
	if (Strength <= 0.0)
	{
		Season = TEXT("evergreen (tropics)");
	}
	if (bSnow)
	{
		C = FMath::Lerp(C, FLinearColor(0.35f, 0.37f, 0.38f), 0.6f);
		Season += TEXT(", snow on the trees");
	}
	return C;
}

void ACityScenery::SetLightBrightness(double Brightness)
{
	Night = FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0);
	if (BuildingMaterial)
	{
		BuildingMaterial->SetScalarParameterValue(TEXT("Night"), float(Night));
	}
}

void ACityScenery::Keep(FTile& Tile, UActorComponent* C)
{
	Tile.Parts.Add(C);
	Owned.Add(C);
}

void ACityScenery::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HandOver.IsEmpty())
	{
		const TFunction<void()> Next = MoveTemp(HandOver[0]);
		HandOver.RemoveAt(0);
		Next();
	}
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now < NextCheck)
	{
		return;
	}
	NextCheck = Now + 1.0;
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!T || !Geo || !Pawn)
	{
		return;
	}
	const FVector Llh = Geo->TransformUnrealPositionToLongitudeLatitudeHeight(Pawn->GetActorLocation());
	const double Lat = Llh.Y, Lon = Llh.X;
	constexpr double TileDeg = 1.0 / FOpenTerrainServer::CityTilesPerDegree;
	auto Centre = [&](int32 LatI, int32 LonI) { return FVector2D((LonI + 0.5) * TileDeg, (LatI + 0.5) * TileDeg); };

	for (auto It = Tiles.CreateIterator(); It; ++It)
	{
		const FVector2D C = Centre(It.Value().LatI, It.Value().LonI);
		if (Geo::DistanceM(Lat, Lon, C.Y, C.X) > DropRadiusM)
		{
			Drop(It.Value());
			It.RemoveCurrent();
		}
	}
	if (Llh.Z - T->GroundHeightNow(Lat, Lon) > MaxAltitudeM)
	{
		return;
	}
	const double SpanLat = LoadRadiusM / 111000.0;
	const double SpanLon = LoadRadiusM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat))));
	TArray<TPair<double, FIntPoint>> Wanted;
	for (int32 LatI = FMath::FloorToInt32((Lat - SpanLat) / TileDeg); LatI <= FMath::FloorToInt32((Lat + SpanLat) / TileDeg); ++LatI)
	{
		for (int32 LonI = FMath::FloorToInt32((Lon - SpanLon) / TileDeg); LonI <= FMath::FloorToInt32((Lon + SpanLon) / TileDeg); ++LonI)
		{
			const FVector2D C = Centre(LatI, LonI);
			const double D = Geo::DistanceM(Lat, Lon, C.Y, C.X);
			if (D <= LoadRadiusM && !Tiles.Contains(Key(LatI, LonI)))
			{
				Wanted.Add({ D, FIntPoint(LatI, LonI) });
			}
		}
	}
	Wanted.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	// At most two tiles waiting on Overpass for their buildings, and three being read from disk.
	for (const auto& W : Wanted)
	{
		const bool bDisk = Prebuilt.Contains(Key(W.Value.X, W.Value.Y));
		if ((bDisk ? PendingDisk : Pending) < (bDisk ? 3 : 2))
		{
			Load(W.Value.X, W.Value.Y);
		}
	}
}

void ACityScenery::ReadIndex()
{
	FString Json;
	TSharedPtr<FJsonObject> Root;
	const TSharedPtr<FJsonObject>* TileMap;
	if (!FFileHelper::LoadFileToString(Json, *(FPaths::ProjectDir() / TEXT("Data/Buildings/index.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root
		|| !Root->TryGetObjectField(TEXT("tiles"), TileMap))
	{
		UE_LOG(LogTemp, Log, TEXT("CITY no prebuilt building tiles in Data/Buildings; OpenStreetMap only"));
		return;
	}
	Root->TryGetStringArrayField(TEXT("classes"), Classes);
	for (const auto& Pair : (*TileMap)->Values)
	{
		FString I, J;
		if (FString(Pair.Key).Split(TEXT(","), &I, &J))
		{
			Prebuilt.Add(Key(FCString::Atoi(*I), FCString::Atoi(*J)));
		}
	}
	UE_LOG(LogTemp, Log, TEXT("CITY %d prebuilt building tiles"), Prebuilt.Num());
}

void ACityScenery::Load(int32 LatI, int32 LonI)
{
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	if (!T)
	{
		return;
	}
	const int64 K = Key(LatI, LonI);
	FTile& Tile = Tiles.Add(K);
	Tile.LatI = LatI;
	Tile.LonI = LonI;
	++(Prebuilt.Contains(K) ? PendingDisk : Pending);
	TWeakObjectPtr<ACityScenery> Weak(this);
	constexpr double TileDeg = 1.0 / FOpenTerrainServer::CityTilesPerDegree;
	const double S = LatI * TileDeg, W = LonI * TileDeg;
	auto FromOverpass = [Weak, K, S, W, TileDeg](FString&& Json, bool bBuildings)
	{
		ACityScenery* Self = Weak.Get();
		if (!Self)
		{
			return;
		}
		if (bBuildings)
		{
			--Self->Pending;   // only the request that brings the buildings holds up the next tile
		}
		if (Json.IsEmpty() || !Self->Tiles.Contains(K))
		{
			return;
		}
		Async(EAsyncExecution::ThreadPool, [Weak, K, S, W, TileDeg, Json = MoveTemp(Json), bBuildings]
		{
			TSharedRef<FCityParsed> P = MakeShared<FCityParsed>();
			if (bBuildings)
			{
				for (FPavement& B : FAirport::ParseOverpass(Json, 10.0))
				{
					// Outlines crossing the tile's edge come in both tiles' answers; the one holding the first corner keeps it.
					const FVector2D& C = B.LonLat[0];
					if (B.Kind == FPavement::EKind::Building && C.Y >= S && C.Y < S + TileDeg && C.X >= W && C.X < W + TileDeg)
					{
						P->Buildings.Add(MoveTemp(B));
					}
				}
			}
			FAirport::ParseGreenery(Json, P->Woods, P->Parks, P->Trees);
			AsyncTask(ENamedThreads::GameThread, [Weak, K, P]
			{
				if (ACityScenery* Self = Weak.Get())
				{
					Self->Place(K, P);
				}
			});
		});
	};
	if (!Prebuilt.Contains(K))
	{
		// OpenFreeMap's vector tiles first: a CDN that answers in a second, where Overpass often
		// timed out and left the city empty. Overpass only if the tiles can't be had.
		TWeakPtr<FOpenTerrainServer> WeakT = T;
		VectorTiles::Request(S, W, S + TileDeg, W + TileDeg, [Weak, K, S, W, TileDeg, WeakT, LatI, LonI, FromOverpass](TSharedRef<FVectorCity> V)
		{
			ACityScenery* Self = Weak.Get();
			if (!Self || !Self->Tiles.Contains(K))
			{
				if (Self)
				{
					--Self->Pending;
				}
				return;
			}
			if (!V->bOk)
			{
				if (const TSharedPtr<FOpenTerrainServer> T2 = WeakT.Pin())
				{
					T2->RequestCityTile(LatI, LonI, false, [FromOverpass](FString&& Json) { FromOverpass(MoveTemp(Json), true); });
				}
				return;
			}
			--Self->Pending;
			TSharedRef<FCityParsed> P = MakeShared<FCityParsed>();
			for (FPavement& B : V->Buildings)
			{
				// Outlines crossing a tile edge come in both tiles; the one holding the first corner keeps it.
				const FVector2D& C = B.LonLat[0];
				if (C.Y >= S && C.Y < S + TileDeg && C.X >= W && C.X < W + TileDeg)
				{
					P->Buildings.Add(MoveTemp(B));
				}
			}
			P->Woods = MoveTemp(V->Woods);
			P->Parks = MoveTemp(V->Parks);
			Self->Place(K, P);
		});
		return;
	}
	// The Overture tile at once, then OpenStreetMap's woods, parks and trees when Overpass answers.
	T->RequestCityTile(LatI, LonI, true, [FromOverpass](FString&& Json) { FromOverpass(MoveTemp(Json), false); });
	const FString File = FPaths::ProjectDir() / FString::Printf(TEXT("Data/Buildings/%d_%d.bin"), LatI, LonI);
	TArray<FString> Names = Classes;
	Async(EAsyncExecution::ThreadPool, [Weak, K, File, Names, LatI, LonI, TileDeg]
	{
		// Per building: uint8 class, uint8 floors, uint16 height (dm), uint16 min height (dm),
		// uint16 seed, uint16 point count, then int16 east and north per point in quarter metres
		// from the tile's centre (see ~/flightsim/tools/overture_buildings.py).
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *File);
		TSharedRef<FCityParsed> P = MakeShared<FCityParsed>();
		const double TLat = (LatI + 0.5) * TileDeg, TLon = (LonI + 0.5) * TileDeg;
		const double MLat = 110540.0 * 4.0, MLon = 111320.0 * FMath::Cos(FMath::DegreesToRadians(TLat)) * 4.0;
		auto U16 = [&](int32 O) { return uint16(Bytes[O] | (Bytes[O + 1] << 8)); };
		for (int32 O = 0; O + 10 <= Bytes.Num();)
		{
			const FString& Class = Names.IsValidIndex(Bytes[O]) ? Names[Bytes[O]] : FString(TEXT("yes"));
			const int32 Floors = Bytes[O + 1];
			const double H = U16(O + 2) / 10.0, MinH = U16(O + 4) / 10.0;
			const int32 Seed = U16(O + 6), Count = U16(O + 8);
			O += 10;
			if (O + Count * 4 > Bytes.Num())
			{
				break;
			}
			FPavement B;
			B.Kind = FPavement::EKind::Building;
			B.OsmId = Seed;
			B.bHouse = Class == TEXT("house") || Class == TEXT("detached") || Class == TEXT("semidetached_house") || Class == TEXT("residential")
				|| Class == TEXT("terrace") || Class == TEXT("garage") || Class == TEXT("garages") || Class == TEXT("shed");
			B.HeightM = H > 2.0 ? H : Floors > 0 ? Floors * 3.2 + 1.0 : B.bHouse ? 7.0 : 9.0;
			B.MinHeightM = FMath::Clamp(MinH, 0.0, B.HeightM - 1.0);
			for (int32 K2 = 0; K2 < Count; ++K2, O += 4)
			{
				const int16 X = int16(U16(O)), Y = int16(U16(O + 2));
				B.LonLat.Add(FVector2D(TLon + X / MLon, TLat + Y / MLat));
			}
			if (Class != TEXT("roof") && Class != TEXT("carport"))
			{
				P->Buildings.Add(MoveTemp(B));
			}
		}
		AsyncTask(ENamedThreads::GameThread, [Weak, K, P]
		{
			if (ACityScenery* Self = Weak.Get())
			{
				--Self->PendingDisk;
				Self->Place(K, P);
			}
		});
	});
}

void ACityScenery::Place(int64 TileKey, TSharedRef<FCityParsed> P)
{
	const FTile* Tile = Tiles.Find(TileKey);
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	if (!Tile || !T)
	{
		return;
	}
	constexpr double TileDeg = 1.0 / FOpenTerrainServer::CityTilesPerDegree;
	const double S = Tile->LatI * TileDeg, W = Tile->LonI * TileDeg, N = S + TileDeg, E = W + TileDeg;
	TWeakObjectPtr<ACityScenery> Weak(this);
	T->RequestTerrain(S, W, N, E, [Weak, TileKey, P, S, W, N, E]
	{
		ACityScenery* Self = Weak.Get();
		const TSharedPtr<FOpenTerrainServer> T = Self ? Self->Terrain.Pin() : nullptr;
		const ACesiumGeoreference* Geo = Self ? ACesiumGeoreference::GetDefaultGeoreference(Self->GetWorld()) : nullptr;
		if (!T || !Geo || !Self->Tiles.Contains(TileKey))
		{
			return;
		}
		// A mistyped height makes one building a tower over a low town (400 m beside Delhi's airport). The
		// tallest in a tile loses its height if it is over 250 m and four times anything else there. Real
		// towers are mapped in parts of much the same height, or have tall neighbours.
		double Tallest = 0, Next = 0;
		int32 TallestAt = INDEX_NONE;
		for (int32 I = 0; I < P->Buildings.Num(); ++I)
		{
			const double H = P->Buildings[I].HeightM;
			if (H > Tallest)
			{
				Next = Tallest;
				Tallest = H;
				TallestAt = I;
			}
			else
			{
				Next = FMath::Max(Next, H);
			}
		}
		if (Tallest > 250.0 && P->Buildings.Num() > 50 && Tallest > 4.0 * Next)
		{
			P->Buildings[TallestAt].HeightM = 12.0;
			P->Buildings[TallestAt].MinHeightM = 0.0;
		}
		const double Start = FPlatformTime::Seconds();
		const double Lat0 = (S + N) / 2, Lon0 = (W + E) / 2;
		const double H0 = T->GroundHeightNow(Lat0, Lon0);
		// The airports draw the buildings inside their fences themselves: leave out any building
		// whose middle is inside one of theirs.
		struct FDrawn { FBox2D Box; TArray<FVector2D> P; };
		TArray<FDrawn> Drawn;
		TSet<int64> DrawnIds;
		const FBox2D TileBox(Geo::ToLocal(Lat0, Lon0, S, W) - FVector2D(100), Geo::ToLocal(Lat0, Lon0, N, E) + FVector2D(100));
		for (const FAirport* A : FAirportDatabase::Get().Near(Lat0, Lon0, 20000))
		{
			for (const FPavement& Pv : A->Pavements)
			{
				if (Pv.Kind != FPavement::EKind::Building)
				{
					continue;
				}
				DrawnIds.Add(Pv.OsmId);
				FDrawn D{ FBox2D(ForceInit), {} };
				for (const FVector2D& LL : Pv.LonLat)
				{
					D.P.Add(Geo::ToLocal(Lat0, Lon0, LL.Y, LL.X));
					D.Box += D.P.Last();
				}
				if (D.Box.Intersect(TileBox))
				{
					Drawn.Add(MoveTemp(D));
				}
			}
		}
		// Nothing grows or stands on an airport's movement area: no tree or building on a runway
		// strip (105 m beyond each edge and 300 m past each end, about a code 4 strip), on a
		// taxiway's strip or on an apron.
		// An airport running on the vector tiles' stand-in draws no buildings of its own, and those
		// tiles' aprons take in the concourses: there the aprons keep off trees only.
		struct FKeepOut { TArray<FVector2D> P; double Reach; bool bArea; FBox2D Box; bool bTreesOnly = false; };
		TArray<FKeepOut> KeepOut;
		for (const FAirport* A : FAirportDatabase::Get().Near(Lat0, Lon0, 20000))
		{
			for (const FRunway& R : A->Runways)
			{
				const FVector2D E0 = Geo::ToLocal(Lat0, Lon0, R.Ends[0].Lat, R.Ends[0].Lon), E1 = Geo::ToLocal(Lat0, Lon0, R.Ends[1].Lat, R.Ends[1].Lon);
				const FVector2D U = (E1 - E0).GetSafeNormal();
				KeepOut.Add({ { E0 - U * 300.0, E1 + U * 300.0 }, R.WidthM / 2 + 105.0, false, FBox2D(ForceInit), false });
			}
			for (const FPavement& Pv : A->Pavements)
			{
				if (Pv.Kind == FPavement::EKind::Building)
				{
					continue;
				}
				FKeepOut K{ {}, Pv.IsArea() ? 5.0 : Pv.WidthM / 2 + 20.0, Pv.IsArea(), FBox2D(ForceInit), A->bVectorPavements && Pv.IsArea() };
				for (const FVector2D& LL : Pv.LonLat)
				{
					K.P.Add(Geo::ToLocal(Lat0, Lon0, LL.Y, LL.X));
				}
				KeepOut.Add(MoveTemp(K));
			}
		}
		for (FKeepOut& K : KeepOut)
		{
			for (const FVector2D& X : K.P)
			{
				K.Box += X;
			}
			K.Box = K.Box.ExpandBy(K.Reach);
		}
		KeepOut.RemoveAll([&](const FKeepOut& K) { return !K.Box.Intersect(TileBox); });
		auto OnAirfield = [&](const FVector2D& Q, bool bBuilding)
		{
			for (const FKeepOut& K : KeepOut)
			{
				if (!K.Box.IsInside(Q) || (bBuilding && K.bTreesOnly))
				{
					continue;
				}
				if (K.bArea && Inside(K.P, Q))
				{
					return true;
				}
				for (int32 I = 0; I + 1 < K.P.Num(); ++I)
				{
					const FVector2D D = K.P[I + 1] - K.P[I];
					const double T = D.SizeSquared() > 0 ? FMath::Clamp(FVector2D::DotProduct(Q - K.P[I], D) / D.SizeSquared(), 0.0, 1.0) : 0.0;
					if (FVector2D::Distance(Q, K.P[I] + D * T) < K.Reach)
					{
						return true;
					}
				}
			}
			return false;
		};
		int32 KeptOff = 0;
		TArray<FCityBuilding> Buildings;
		for (FPavement& B : P->Buildings)
		{
			if (B.OsmId > 0xFFFF && DrawnIds.Contains(B.OsmId))
			{
				continue;
			}
			FCityBuilding Out;
			Out.Ground = TNumericLimits<double>::Max();
			FVector2D Mid(0, 0);
			const int32 Step = FMath::Max(1, B.LonLat.Num() / 8);
			for (int32 K = 0; K < B.LonLat.Num(); ++K)
			{
				const FVector2D& LL = B.LonLat[K];
				Out.P.Add(Geo::ToLocal(Lat0, Lon0, LL.Y, LL.X));
				Mid += Out.P.Last() / B.LonLat.Num();
				if (K % Step == 0)
				{
					Out.Ground = FMath::Min(Out.Ground, T->GroundHeightNow(LL.Y, LL.X));
				}
			}
			if (Drawn.ContainsByPredicate([&](const FDrawn& D) { return D.Box.IsInside(Mid) && Inside(D.P, Mid); }))
			{
				continue;
			}
			if (OnAirfield(Mid, true))
			{
				++KeptOff;
				continue;
			}
			Out.B = MoveTemp(B);
			Buildings.Add(MoveTemp(Out));
		}
		// Trees: about one per 110 m² of wood and per 600 m² of park, and every mapped tree,
		// placed the same way each time the tile loads.
		FRandomStream Rand(int32(TileKey ^ (TileKey >> 32)));
		TArray<FCityTree> Trees;
		auto Plant = [&](double Lat, double Lon, double Size, bool bConifer, bool bGarden = false)
		{
			if (Lat < S || Lat >= N || Lon < W || Lon >= E || Trees.Num() >= 15000)
			{
				return;
			}
			const FVector2D L = Geo::ToLocal(Lat0, Lon0, Lat, Lon);
			if (OnAirfield(L, false))
			{
				++KeptOff;
				return;
			}
			const double Drop = L.SizeSquared() / (2.0 * Geo::EarthRadiusM);
			const double Z = T->GroundHeightNow(Lat, Lon) - H0 - Drop;
			Trees.Add({ FVector(L.X * 100.0, -L.Y * 100.0, Z * 100.0), float(Size), bConifer, bGarden });
		};
		auto Scatter = [&](const TArray<TArray<FVector2D>>& Areas, double PerTree, double ConiferShare)
		{
			for (const TArray<FVector2D>& LL : Areas)
			{
				TArray<FVector2D> Poly;
				FBox2D Box(ForceInit);
				for (const FVector2D& C : LL)
				{
					Poly.Add(Geo::ToLocal(Lat0, Lon0, C.Y, C.X));
					Box += Poly.Last();
				}
				const int32 Count = FMath::Min(4000, FMath::RoundToInt32(Area(Poly) / PerTree));
				for (int32 K = 0, Tries = 0; K < Count && Tries < Count * 4; ++Tries)
				{
					const FVector2D Q(Rand.FRandRange(Box.Min.X, Box.Max.X), Rand.FRandRange(Box.Min.Y, Box.Max.Y));
					if (Inside(Poly, Q))
					{
						const FVector2D LonLat = Geo::FromLocal(Lat0, Lon0, Q);
						Plant(LonLat.Y, LonLat.X, Rand.FRandRange(6.0f, 12.0f), Rand.FRand() < ConiferShare);
						++K;
					}
				}
			}
		};
		Scatter(P->Woods, 110.0, 0.45);
		Scatter(P->Parks, 600.0, 0.2);
		for (const FVector2D& LL : P->Trees)
		{
			Plant(LL.Y, LL.X, Rand.FRandRange(5.0f, 9.0f), Rand.FRand() < 0.1f);
		}
		// Garden trees, which the map almost never has: none, one or two beside each house, in
		// the yard 3 to 8 m out from its walls, never within 2.5 m of another building's bounding
		// box. Placed from the building's own id, so the same each time and whatever loads first.
		{
			constexpr double Cell = 16.0, Clear = 2.5;
			TMap<FIntPoint, TArray<FBox2D>> Grid;
			TArray<FBox2D> Boxes;
			Boxes.Reserve(Buildings.Num());
			for (const FCityBuilding& B : Buildings)
			{
				const FBox2D Box = FBox2D(B.P).ExpandBy(Clear);
				Boxes.Add(Box);
				for (int32 Y = FMath::FloorToInt32(Box.Min.Y / Cell); Y <= FMath::FloorToInt32(Box.Max.Y / Cell); ++Y)
				{
					for (int32 X = FMath::FloorToInt32(Box.Min.X / Cell); X <= FMath::FloorToInt32(Box.Max.X / Cell); ++X)
					{
						Grid.FindOrAdd(FIntPoint(X, Y)).Add(Box);
					}
				}
			}
			auto IsOpen = [&](const FVector2D& Q)
			{
				const TArray<FBox2D>* In = Grid.Find(FIntPoint(FMath::FloorToInt32(Q.X / Cell), FMath::FloorToInt32(Q.Y / Cell)));
				return !In || !In->ContainsByPredicate([&](const FBox2D& Box) { return Box.IsInside(Q); });
			};
			for (int32 I = 0; I < Buildings.Num(); ++I)
			{
				const FCityBuilding& B = Buildings[I];
				const bool bHouse = B.B.bHouse || (Area(B.P) < 350.0 && B.B.HeightM <= 12.0 && B.B.MinHeightM <= 0.5);
				if (!bHouse)
				{
					continue;
				}
				FRandomStream R{ int32(GetTypeHash(B.B.OsmId) * 2654435761u) };
				const float Roll = R.FRand();
				const int32 Count = Roll < 0.25f ? 0 : Roll < 0.75f ? 1 : 2;
				const FVector2D C = Boxes[I].GetCenter(), Half = Boxes[I].GetExtent() - FVector2D(Clear, Clear);
				for (int32 K = 0, Tries = 0; K < Count && Tries < 6; ++Tries)
				{
					const double A = R.FRandRange(0.0f, 2.0f * UE_PI);
					const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
					// Out to the box's edge along Dir, then into the yard.
					const double ToEdge = FMath::Min(Half.X / FMath::Max(FMath::Abs(Dir.X), 1e-3), Half.Y / FMath::Max(FMath::Abs(Dir.Y), 1e-3));
					const FVector2D Q = C + Dir * (ToEdge + R.FRandRange(3.0f, 8.0f));
					if (!IsOpen(Q))
					{
						continue;
					}
					const FVector2D LonLat = Geo::FromLocal(Lat0, Lon0, Q);
					Plant(LonLat.Y, LonLat.X, R.FRandRange(4.5f, 8.5f), R.FRand() < 0.12f, true);
					++K;
				}
			}
		}
		if (KeptOff > 0)
		{
			UE_LOG(LogTemp, Log, TEXT("CITY tile at %.3f, %.3f: %d trees and buildings kept off the airfield"), Lat0, Lon0, KeptOff);
		}
		const FVector Origin = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(Lon0, Lat0, H0));
		const FTransform Frame(Geo->ComputeEastSouthUpToUnrealTransformation(Origin));
		const double PrepMs = (FPlatformTime::Seconds() - Start) * 1000.0;

		Async(EAsyncExecution::ThreadPool, [Weak, TileKey, Buildings = MoveTemp(Buildings), Trees = MoveTemp(Trees), Frame, H0, PrepMs]() mutable
		{
			// Mesh space is east-south-up from the tile's centre in centimetres, bent down with the Earth.
			TSharedRef<FMeshBuilder> Built = MakeShared<FMeshBuilder>();
			double Ground = 0;
			auto Local = [&Ground, H0](const FVector2D& Metres, double Dz)
			{
				const double Drop = Metres.SizeSquared() / (2.0 * Geo::EarthRadiusM);
				return FVector(Metres.X * 100.0, -Metres.Y * 100.0, (Ground - H0 - Drop + Dz) * 100.0);
			};
			FPavedBuilder Roofs{ *Built, Local, FVector::UpVector };
			int32 Count = 0;
			for (FCityBuilding& B : Buildings)
			{
				Ground = B.Ground;
				const FLinearColor Wall = WallColour(B.B);
				if (B.B.HeightM > 100.0 && FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
				{
					UE_LOG(LogTemp, Log, TEXT("TALL building %lld at %.5f, %.5f: %.0f to %.0f m, %.0f m2"), B.B.OsmId, B.B.LonLat[0].Y, B.B.LonLat[0].X, B.B.MinHeightM, B.B.HeightM, Area(B.P));
				}
				Count += AddBuilding(Roofs, MoveTemp(B.P), B.B, &Wall);
			}
			AsyncTask(ENamedThreads::GameThread, [Weak, TileKey, Built, Trees = MoveTemp(Trees), Frame, Count, PrepMs]
			{
				ACityScenery* Self = Weak.Get();
				FTile* Tile = Self ? Self->Tiles.Find(TileKey) : nullptr;
				if (!Tile)
				{
					return;
				}
				const double Start = FPlatformTime::Seconds();
				if (!Tile->Root)
				{
					USceneComponent* Root = NewObject<USceneComponent>(Self);
					Root->SetupAttachment(Self->RootComponent);
					Root->SetMobility(EComponentMobility::Movable);
					Root->RegisterComponent();
					Root->SetWorldTransform(Frame);
					Tile->Root = Root;
					Self->Owned.Add(Root);
				}
				// Each piece is made in a frame of its own (Tick runs one a frame): together they took
				// 20 ms or more, a visible stutter. A tile dropped or replaced meanwhile gets no more.
				const TSharedRef<TArray<FCityTree>> Planted = MakeShared<TArray<FCityTree>>(Trees);
				TWeakObjectPtr<USceneComponent> Root(Tile->Root);
				auto Step = [Self, Weak, TileKey, Root](TFunction<void(ACityScenery*, FTile*)> Make)
				{
					Self->HandOver.Add([Weak, TileKey, Root, Make = MoveTemp(Make)]
					{
						ACityScenery* Me = Weak.Get();
						FTile* Mine = Me ? Me->Tiles.Find(TileKey) : nullptr;
						if (Mine && Root.IsValid() && Mine->Root == Root.Get())
						{
							Make(Me, Mine);
						}
					});
				};
				Step([Built](ACityScenery* Self, FTile* Tile)
				{
					if (Built->I.Num())
					{
						UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Self);
						Mesh->SetupAttachment(Tile->Root);
						Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
						Mesh->RegisterComponent();
						Mesh->CreateMeshSection_LinearColor(0, Built->V, Built->I, Built->N, {}, Built->C, {}, false);
						Mesh->SetMaterial(0, Self->BuildingMaterial);
						Self->Keep(*Tile, Mesh);
					}
				});
				for (const int32 Group : { 0, 1, 2, 3 })
				{
					Step([Planted, Group](ACityScenery* Self, FTile* Tile)
					{
						const bool bConifer = Group & 1, bGarden = Group >= 2;
						TArray<FTransform> Xf;
						for (const FCityTree& Tr : *Planted)
						{
							if (Tr.bConifer == bConifer && Tr.bGarden == bGarden)
							{
								// The engine's sphere and cone are 1 m across with the pivot in the middle.
								const FVector Scale = bConifer ? FVector(Tr.Size * 0.55, Tr.Size * 0.55, Tr.Size * 1.4) : FVector(Tr.Size, Tr.Size, Tr.Size * 0.9);
								// Each is turned its own way, so the lumps of one crown don't show again in the next.
								const FQuat Turn(FVector::UpVector, (GetTypeHash(Tr.Pos) * 2654435761u % 628) / 100.0);
								Xf.Add(FTransform(Turn, Tr.Pos + FVector(0, 0, Scale.Z * 50.0 + (bConifer ? 50.0 : 120.0)), Scale));
								if (!bConifer)
								{
									// A second, smaller lobe off to one side and up, so the crown isn't a perfect ball.
									const uint32 H = GetTypeHash(Tr.Pos) * 2654435761u;
									const double A = (H % 360) * UE_DOUBLE_PI / 180.0, K = 0.55 + 0.2 * ((H >> 9) % 100) / 100.0;
									const FVector Off(FMath::Cos(A) * Tr.Size * 30.0, FMath::Sin(A) * Tr.Size * 30.0, Scale.Z * 50.0 + Tr.Size * 15.0);
									Xf.Add(FTransform(Turn.Inverse(), Tr.Pos + FVector(0, 0, 120.0) + Off, Scale * K));
								}
							}
						}
						UStaticMesh* Shape = bConifer ? Self->Cone : Self->Sphere;
						if (Xf.IsEmpty() || !Shape)
						{
							return;
						}
						UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(Self);
						Ism->SetupAttachment(Tile->Root);
						Ism->SetStaticMesh(Shape);
						Ism->SetMaterial(0, bConifer ? Self->NeedleMaterial : Self->LeafMaterial);
						Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
						Ism->SetCastShadow(false);
						Ism->SetCullDistances(0, bGarden ? 400000 : 700000);
						Ism->RegisterComponent();
						Ism->AddInstances(Xf, false, false);
						Self->Keep(*Tile, Ism);
					});
				}
				Step([Planted](ACityScenery* Self, FTile* Tile)
				{
					// Trunks, so the crowns don't float: from the ground up into the crown, 2 m for broadleaves
					// (whose crowns start 1.2 m up) and 1 m for conifers, about 4% of the tree's size across.
					if (!Planted->IsEmpty() && Self->Cylinder)
					{
						TArray<FTransform> Xf;
						Xf.Reserve(Planted->Num());
						for (const FCityTree& Tr : *Planted)
						{
							const double H = Tr.bConifer ? 1.0 : 2.0, D = FMath::Max(0.15, Tr.Size * 0.04);
							Xf.Add(FTransform(FQuat::Identity, Tr.Pos + FVector(0, 0, H * 50.0), FVector(D, D, H)));
						}
						UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(Self);
						Ism->SetupAttachment(Tile->Root);
						Ism->SetStaticMesh(Self->Cylinder);
						Ism->SetMaterial(0, Self->BarkMaterial);
						Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
						Ism->SetCastShadow(false);
						Ism->SetCullDistances(0, 150000);   // only seen from low and close
						Ism->RegisterComponent();
						Ism->AddInstances(Xf, false, false);
						Self->Keep(*Tile, Ism);
					}
				});
				UE_LOG(LogTemp, Log, TEXT("CITY tile %d,%d: %d buildings, %d trees, %d triangles (%.0f ms on the game thread, then a piece a frame)"),
					Tile->LatI, Tile->LonI, Count, Trees.Num(), Built->I.Num() / 3, PrepMs + (FPlatformTime::Seconds() - Start) * 1000.0);
			});
		});
	});
}

void ACityScenery::Drop(FTile& T)
{
	for (UActorComponent* C : T.Parts)
	{
		if (C)
		{
			Owned.Remove(C);
			C->DestroyComponent();
		}
	}
	if (T.Root)
	{
		Owned.Remove(T.Root);
		T.Root->DestroyComponent();
	}
}
