#include "NightLights.h"

#include "CesiumGeoreference.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "HttpModule.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Modules/ModuleManager.h"
#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ConstructorHelpers.h"
#include "GeoData.h"
#include "OpenTerrainServer.h"

namespace
{
	/** A road from Overpass: its points (lon, lat) and how it is lit. */
	struct FRoad
	{
		TArray<FVector2D> LonLat;
		double SpacingM;   // between lights along it
		double OffsetM;    // from the centreline to the poles
		bool bBothSides;   // a pole each side (motorways) rather than one side, then the other
		bool bLed;         // white LED rather than sodium orange
	};

	TArray<FRoad> ParseRoads(const FString& Json)
	{
		TArray<FRoad> Roads;
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Elements;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root || !Root->TryGetArrayField(TEXT("elements"), Elements))
		{
			return Roads;
		}
		for (const TSharedPtr<FJsonValue>& V : *Elements)
		{
			const TSharedPtr<FJsonObject> E = V->AsObject();
			const TSharedPtr<FJsonObject>* Tags;
			const TArray<TSharedPtr<FJsonValue>>* Geometry;
			FString Highway;
			if (!E || !E->TryGetObjectField(TEXT("tags"), Tags) || !(*Tags)->TryGetStringField(TEXT("highway"), Highway) || !E->TryGetArrayField(TEXT("geometry"), Geometry))
			{
				continue;
			}
			// Typical US lighting: motorways and trunk roads lit both sides by tall LED heads,
			// arterials every 40 m on alternate sides, side streets every 50 m.
			FRoad R;
			const bool bMotorway = Highway.StartsWith(TEXT("motorway")) || Highway.StartsWith(TEXT("trunk"));
			const bool bMajor = Highway.StartsWith(TEXT("primary")) || Highway == TEXT("secondary");
			R.SpacingM = bMotorway ? 45.0 : bMajor ? 38.0 : 50.0;
			R.OffsetM = bMotorway ? 13.0 : bMajor ? 9.0 : 5.5;
			R.bBothSides = bMotorway;
			int64 Id = 0;
			E->TryGetNumberField(TEXT("id"), Id);
			R.bLed = bMotorway || (uint32(Id) * 2654435761u) % 100 < 55;   // a little over half the streets have gone LED
			for (const TSharedPtr<FJsonValue>& P : *Geometry)
			{
				const TSharedPtr<FJsonObject> O = P->AsObject();
				double Lat, Lon;
				if (O && O->TryGetNumberField(TEXT("lat"), Lat) && O->TryGetNumberField(TEXT("lon"), Lon))
				{
					R.LonLat.Add(FVector2D(Lon, Lat));
				}
			}
			if (R.LonLat.Num() >= 2)
			{
				Roads.Add(MoveTemp(R));
			}
		}
		return Roads;
	}

	/** The latitude of a row of web mercator pixels at zoom Z (256 pixel tiles). */
	double MercatorLat(double PixelY, int32 Z)
	{
		const double N = 256.0 * (1 << Z);
		return FMath::RadiansToDegrees(FMath::Atan(FMath::Sinh(PI * (1.0 - 2.0 * PixelY / N))));
	}

	FIntPoint MercatorTile(double Lat, double Lon, int32 Z)
	{
		const double N = 1 << Z;
		const double Phi = FMath::DegreesToRadians(FMath::Clamp(Lat, -85.0, 85.0));
		return FIntPoint(FMath::FloorToInt32((Lon + 180.0) / 360.0 * N), FMath::FloorToInt32((1.0 - FMath::Loge(FMath::Tan(Phi) + 1.0 / FMath::Cos(Phi)) / PI) / 2.0 * N));
	}

	constexpr int32 FarZoom = 8;
}

ANightLights::ANightLights()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DotMesh(TEXT("/Game/Meshes/SM_LightDot.SM_LightDot"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	Dot = DotMesh.Object;
	Plane = PlaneMesh.Object;
}

void ANightLights::Init(TSharedPtr<FOpenTerrainServer> InTerrain)
{
	Terrain = InTerrain;
	SetActorLocation(FVector::ZeroVector);
	// Linear colours: high pressure sodium, 4000 K LED, and the far lights between the two.
	const FLinearColor Colours[] = { FLinearColor(1.0f, 0.42f, 0.08f), FLinearColor(0.85f, 0.8f, 0.7f), FLinearColor(1.0f, 0.62f, 0.3f) };
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AirportLight.M_AirportLight")))
	{
		for (const FLinearColor& C : Colours)
		{
			UMaterialInstanceDynamic* Glow = UMaterialInstanceDynamic::Create(M, this);
			Glow->SetVectorParameterValue(TEXT("Colour"), C);
			Glows.Add(Glow);
		}
	}
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_LightPool.M_LightPool")))
	{
		for (int32 K = 0; K < 2; ++K)
		{
			UMaterialInstanceDynamic* Pool = UMaterialInstanceDynamic::Create(M, this);
			Pool->SetVectorParameterValue(TEXT("Colour"), Colours[K]);
			PoolMaterials.Add(Pool);
		}
	}
	SetLightBrightness(Brightness);
}

void ANightLights::SetLightBrightness(double InBrightness)
{
	Brightness = InBrightness;
	Night = FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0);
	// The airport lights' Brightness follows the scene's (so exposure doesn't wash them out); street
	// lights are dimmer than runway lights, and the far ones dimmer again.
	for (int32 K = 0; K < Glows.Num(); ++K)
	{
		Glows[K]->SetScalarParameterValue(TEXT("Brightness"), float(Brightness * (K == 2 ? 0.22 : 0.5)));
	}
	for (UMaterialInstanceDynamic* Pool : PoolMaterials)
	{
		Pool->SetScalarParameterValue(TEXT("Brightness"), float(0.1 * Night));
	}
	const bool bShow = Night > 0.3;
	for (TMap<int64, FTile>* Map : { &Streets, &Far })
	{
		for (auto& Pair : *Map)
		{
			for (UInstancedStaticMeshComponent* P : Pair.Value.Parts)
			{
				P->SetVisibility(bShow);
			}
		}
	}
}

UInstancedStaticMeshComponent* ANightLights::NewParts(UStaticMesh* Mesh, UMaterialInterface* Material, const TArray<FTransform>& At)
{
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetMaterial(0, Material);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	C->SetupAttachment(RootComponent);
	C->RegisterComponent();
	C->AddInstances(At, false, /*bWorldSpace=*/true);
	C->SetVisibility(Night > 0.3);
	Owned.Add(C);
	return C;
}

void ANightLights::Drop(FTile& T)
{
	for (UInstancedStaticMeshComponent* P : T.Parts)
	{
		if (P)
		{
			Owned.Remove(P);
			P->DestroyComponent();
		}
	}
	T.Parts.Reset();
	T.bPlaced = false;
}

void ANightLights::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now < NextCheck)
	{
		return;
	}
	NextCheck = Now + 1.0;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && PC->PlayerCameraManager)
	{
		// As the airport lights: they grow with distance less in a narrow (zoomed in) view.
		const float Zoom = FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle()) / 2.0f);
		if (FMath::Abs(Zoom - LightZoom) > 0.01f * Zoom)
		{
			LightZoom = Zoom;
			for (UMaterialInstanceDynamic* Glow : Glows)
			{
				Glow->SetScalarParameterValue(TEXT("Zoom"), Zoom);
			}
		}
	}
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!T || !Geo || !Pawn || Night <= 0.3)
	{
		return;   // nothing to load by day
	}
	const FVector Llh = Geo->TransformUnrealPositionToLongitudeLatitudeHeight(Pawn->GetActorLocation());
	const double Lat = Llh.Y, Lon = Llh.X;

	// Street lights, by city tile.
	constexpr double TileDeg = 1.0 / FOpenTerrainServer::CityTilesPerDegree;
	for (auto It = Streets.CreateIterator(); It; ++It)
	{
		const int32 LatI = int32(It.Key() >> 32), LonI = int32(uint32(It.Key()));
		if (Geo::DistanceM(Lat, Lon, (LatI + 0.5) * TileDeg, (LonI + 0.5) * TileDeg) > StreetDropM)
		{
			Drop(It.Value());
			It.RemoveCurrent();
		}
	}
	if (Llh.Z - T->GroundHeightNow(Lat, Lon) < StreetMaxAglM)
	{
		const double SpanLat = StreetRadiusM / 111000.0;
		const double SpanLon = StreetRadiusM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat))));
		TArray<TPair<double, FIntPoint>> Wanted;
		for (int32 LatI = FMath::FloorToInt32((Lat - SpanLat) / TileDeg); LatI <= FMath::FloorToInt32((Lat + SpanLat) / TileDeg); ++LatI)
		{
			for (int32 LonI = FMath::FloorToInt32((Lon - SpanLon) / TileDeg); LonI <= FMath::FloorToInt32((Lon + SpanLon) / TileDeg); ++LonI)
			{
				const double D = Geo::DistanceM(Lat, Lon, (LatI + 0.5) * TileDeg, (LonI + 0.5) * TileDeg);
				if (D <= StreetRadiusM && !Streets.Contains(Key(LatI, LonI)))
				{
					Wanted.Add({ D, FIntPoint(LatI, LonI) });
				}
			}
		}
		Wanted.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		for (const auto& W : Wanted)
		{
			if (PendingStreets >= 2)
			{
				break;
			}
			LoadStreets(W.Value.X, W.Value.Y);
		}
	}

	// Far lights, by VIIRS tile: those within FarRadiusM, placed again after 25 km of flying so
	// the circle they fill follows the aircraft.
	TSet<int64> Near;
	const double SpanLat = FarRadiusM / 111000.0;
	const double SpanLon = FarRadiusM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat))));
	const FIntPoint A = MercatorTile(Lat + SpanLat, Lon - SpanLon, FarZoom), B = MercatorTile(Lat - SpanLat, Lon + SpanLon, FarZoom);
	for (int32 Y = A.Y; Y <= B.Y; ++Y)
	{
		for (int32 X = A.X; X <= B.X; ++X)
		{
			Near.Add(Key(X, Y));
			FTile* Tile = Far.Find(Key(X, Y));
			if (!Tile)
			{
				if (PendingFar < 2)
				{
					LoadFar(X, Y);
				}
			}
			else if (Tile->Points && (!Tile->bPlaced || Geo::DistanceM(Lat, Lon, Tile->BuiltLat, Tile->BuiltLon) > 25000.0))
			{
				PlaceFar(Key(X, Y), Lat, Lon);
			}
		}
	}
	for (auto It = Far.CreateIterator(); It; ++It)
	{
		if (!Near.Contains(It.Key()))
		{
			Drop(It.Value());
			It.RemoveCurrent();
		}
	}
}

void ANightLights::LoadStreets(int32 LatI, int32 LonI)
{
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	if (!T)
	{
		return;
	}
	const int64 K = Key(LatI, LonI);
	Streets.Add(K);
	++PendingStreets;
	TWeakObjectPtr<ANightLights> Weak(this);
	T->RequestRoads(LatI, LonI, [Weak, K, LatI, LonI](FString&& Json)
	{
		ANightLights* Self = Weak.Get();
		if (!Self)
		{
			return;
		}
		--Self->PendingStreets;
		if (Json.IsEmpty() || !Self->Streets.Contains(K))
		{
			return;
		}
		Async(EAsyncExecution::ThreadPool, [Weak, K, LatI, LonI, Json = MoveTemp(Json)]
		{
			TSharedRef<TArray<FRoad>> Roads = MakeShared<TArray<FRoad>>(ParseRoads(Json));
			AsyncTask(ENamedThreads::GameThread, [Weak, K, LatI, LonI, Roads]
			{
				ANightLights* Self = Weak.Get();
				const TSharedPtr<FOpenTerrainServer> T = Self ? Self->Terrain.Pin() : nullptr;
				if (!T || !Self->Streets.Contains(K))
				{
					return;
				}
				constexpr double TileDeg = 1.0 / FOpenTerrainServer::CityTilesPerDegree;
				const double S = LatI * TileDeg, W = LonI * TileDeg;
				T->RequestTerrain(S, W, S + TileDeg, W + TileDeg, [Weak, K, S, W, TileDeg, Roads]
				{
					ANightLights* Self = Weak.Get();
					const TSharedPtr<FOpenTerrainServer> T = Self ? Self->Terrain.Pin() : nullptr;
					const ACesiumGeoreference* Geo = Self ? ACesiumGeoreference::GetDefaultGeoreference(Self->GetWorld()) : nullptr;
					FTile* Tile = Self ? Self->Streets.Find(K) : nullptr;
					if (!T || !Geo || !Tile)
					{
						return;
					}
					const double Lat0 = S + TileDeg / 2, Lon0 = W + TileDeg / 2;
					const FVector Up = Geo->ComputeEastSouthUpToUnrealTransformation(Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(Lon0, Lat0, 0.0)))
						.TransformVector(FVector::UpVector).GetSafeNormal();
					const FQuat Flat = FQuat::FindBetweenNormals(FVector::UpVector, Up);
					TArray<FTransform> Lights[2], Pools[2];
					for (const FRoad& R : *Roads)
					{
						TArray<FVector2D> P;
						for (const FVector2D& LL : R.LonLat)
						{
							P.Add(Geo::ToLocal(Lat0, Lon0, LL.Y, LL.X));
						}
						// Walk the road, a light every SpacingM, starting half a spacing in.
						double Next = R.SpacingM / 2;
						double Along = 0;
						int32 Count = 0;
						for (int32 I = 1; I < P.Num(); ++I)
						{
							const FVector2D Seg = P[I] - P[I - 1];
							const double Len = Seg.Size();
							if (Len < 0.01)
							{
								continue;
							}
							const FVector2D Dir = Seg / Len, Side(Dir.Y, -Dir.X);
							while (Next <= Along + Len)
							{
								const FVector2D Mid = P[I - 1] + Dir * (Next - Along);
								for (const double S2 : { 1.0, -1.0 })
								{
									if (!R.bBothSides && S2 < 0)
									{
										break;
									}
									const double Sign = R.bBothSides ? S2 : (Count % 2 ? -1.0 : 1.0);
									const FVector2D At = Mid + Side * (R.OffsetM * Sign);
									const FVector2D LL = Geo::FromLocal(Lat0, Lon0, At);
									// Only the lights inside this tile: roads crossing its edge come in both tiles' answers.
									if (LL.Y < S || LL.Y >= S + TileDeg || LL.X < W || LL.X >= W + TileDeg)
									{
										continue;
									}
									const double Ground = T->GroundHeightNow(LL.Y, LL.X);
									const double Pole = R.bBothSides ? 12.0 : 9.0;
									Lights[R.bLed].Add(FTransform(FQuat::Identity, Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(LL.X, LL.Y, Ground + Pole)), FVector(0.25)));
									// The pool is centred under the head, which leans out over the road.
									const FVector2D PoolAt = Mid + Side * (R.OffsetM * Sign * 0.4);
									const FVector2D PL = Geo::FromLocal(Lat0, Lon0, PoolAt);
									const double Wide = R.bBothSides ? 16.0 : 12.0;
									Pools[R.bLed].Add(FTransform(Flat, Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(PL.X, PL.Y, T->GroundHeightNow(PL.Y, PL.X) + 0.4)), FVector(Wide, Wide, 1.0)));
								}
								++Count;
								Next += R.SpacingM;
							}
							Along += Len;
						}
					}
					for (int32 C = 0; C < 2; ++C)
					{
						if (!Lights[C].IsEmpty() && Self->Glows.Num() > C && Self->PoolMaterials.Num() > C)
						{
							Tile->Parts.Add(Self->NewParts(Self->Dot, Self->Glows[C], Lights[C]));
							Tile->Parts.Add(Self->NewParts(Self->Plane, Self->PoolMaterials[C], Pools[C]));
						}
					}
					Tile->bPlaced = true;
					UE_LOG(LogTemp, Log, TEXT("NIGHT street lights for tile %lld: %d roads, %d sodium and %d LED"), K, Roads->Num(), Lights[0].Num(), Lights[1].Num());
				});
			});
		});
	});
}

void ANightLights::LoadFar(int32 X, int32 Y)
{
	const int64 K = Key(X, Y);
	Far.Add(K);
	++PendingFar;
	const FString File = FPaths::ProjectSavedDir() / TEXT("NightLights") / FString::Printf(TEXT("%d_%d_%d.png"), FarZoom, Y, X);
	IImageWrapperModule* Images = &FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TWeakObjectPtr<ANightLights> Weak(this);
	// Decodes the tile on a worker into points: each lit pixel gets one to six, by brightness,
	// spread over the pixel by a hash so they stay put from one load to the next.
	auto Decode = [Weak, K, X, Y, Images](TArray<uint8>&& Png)
	{
		Async(EAsyncExecution::ThreadPool, [Weak, K, X, Y, Images, Png = MoveTemp(Png)]
		{
			TSharedRef<TArray<FFarPoint>> Points = MakeShared<TArray<FFarPoint>>();
			TSharedPtr<IImageWrapper> Image = Images->CreateImageWrapper(EImageFormat::PNG);
			TArray<uint8> Raw;
			if (Image && Png.Num() && Image->SetCompressed(Png.GetData(), Png.Num()) && Image->GetRaw(ERGBFormat::BGRA, 8, Raw))
			{
				const int32 Wd = Image->GetWidth(), Ht = Image->GetHeight();
				for (int32 Py = 0; Py < Ht; ++Py)
				{
					for (int32 Px = 0; Px < Wd; ++Px)
					{
						const uint8* C = &Raw[(Py * Wd + Px) * 4];
						const float V = (C[2] / 255.0f) * (C[3] / 255.0f);
						const int32 N = V < 0.12f ? 0 : FMath::Min(1 + int32(V * 6.0f), 6);
						for (int32 J = 0; J < N; ++J)
						{
							// A well mixed hash (a plain product left the points in rows and columns).
							auto Mix = [](uint32 H) { H ^= H >> 16; H *= 0x7feb352du; H ^= H >> 15; H *= 0x846ca68bu; H ^= H >> 16; return H; };
							const uint32 H1 = Mix(uint32(X * 256 + Px) * 0x9E3779B1u + Mix(uint32(Y * 256 + Py) + uint32(J) * 0x85EBCA77u));
							const uint32 H2 = Mix(H1 ^ 0x27D4EB2Fu);
							const double Fx = H1 / 4294967295.0, Fy = H2 / 4294967295.0;
							const double Gx = X * 256.0 + Px + Fx, Gy = Y * 256.0 + Py + Fy;
							Points->Add({ MercatorLat(Gy, FarZoom), Gx / (256.0 * (1 << FarZoom)) * 360.0 - 180.0, V });
						}
					}
				}
			}
			AsyncTask(ENamedThreads::GameThread, [Weak, K, Points]
			{
				if (ANightLights* Self = Weak.Get())
				{
					--Self->PendingFar;
					if (FTile* Tile = Self->Far.Find(K))
					{
						Tile->Points = Points;
						UE_LOG(LogTemp, Log, TEXT("NIGHT far lights tile %lld: %d points"), K, Points->Num());
					}
				}
			});
		});
	};
	if (IFileManager::Get().FileExists(*File))
	{
		Async(EAsyncExecution::ThreadPool, [File, Decode]() mutable
		{
			TArray<uint8> Png;
			FFileHelper::LoadFileToArray(Png, *File);
			AsyncTask(ENamedThreads::GameThread, [Decode, Png = MoveTemp(Png)]() mutable { Decode(MoveTemp(Png)); });
		});
		return;
	}
	// NASA GIBS, VIIRS night lights 2016, web mercator tiles (no key needed).
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetURL(FString::Printf(TEXT("https://gibs.earthdata.nasa.gov/wmts/epsg3857/best/VIIRS_Night_Lights/default/2016-01-01/GoogleMapsCompatible_Level8/%d/%d/%d.png"), FarZoom, Y, X));
	Http->SetVerb(TEXT("GET"));
	Http->SetHeader(TEXT("User-Agent"), TEXT("FlightSim/0.1 (desktop flight simulator)"));
	Http->OnProcessRequestComplete().BindLambda([File, Decode](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk) mutable
	{
		TArray<uint8> Png;
		if (bOk && Resp && Resp->GetResponseCode() == 200)
		{
			Png = Resp->GetContent();
			FFileHelper::SaveArrayToFile(Png, *File);
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("NIGHT far lights tile failed (%d)"), Resp ? Resp->GetResponseCode() : 0);
		}
		Decode(MoveTemp(Png));
	});
	Http->ProcessRequest();
}

void ANightLights::PlaceFar(int64 TileKey, double Lat, double Lon)
{
	FTile* Tile = Far.Find(TileKey);
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	if (!Tile || !Tile->Points || !T)
	{
		return;
	}
	// The coarse terrain under the whole circle first, so the lights sit on the ground.
	const double SpanLat = FarRadiusM / 111000.0;
	const double SpanLon = FarRadiusM / (111000.0 * FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Lat))));
	Tile->BuiltLat = Lat;
	Tile->BuiltLon = Lon;
	Tile->bPlaced = true;   // in hand; the terrain callback fills it
	TWeakObjectPtr<ANightLights> Weak(this);
	T->RequestTerrain(Lat - SpanLat, Lon - SpanLon, Lat + SpanLat, Lon + SpanLon, [Weak, TileKey, Lat, Lon]
	{
		ANightLights* Self = Weak.Get();
		const TSharedPtr<FOpenTerrainServer> T = Self ? Self->Terrain.Pin() : nullptr;
		const ACesiumGeoreference* Geo = Self ? ACesiumGeoreference::GetDefaultGeoreference(Self->GetWorld()) : nullptr;
		FTile* Tile = Self ? Self->Far.Find(TileKey) : nullptr;
		if (!T || !Geo || !Tile || !Tile->Points || Self->Glows.Num() < 3)
		{
			return;
		}
		for (UInstancedStaticMeshComponent* P : Tile->Parts)
		{
			Self->Owned.Remove(P);
			P->DestroyComponent();
		}
		Tile->Parts.Reset();
		// The last 2 km are left to the street lights and lit windows, so no scattered points sit in
		// the fields right under the aircraft; any further in a gap would show where Overpass failed.
		const double Inner = 2000.0;
		TArray<FTransform> At;
		for (const FFarPoint& P : *Tile->Points)
		{
			const double D = Geo::DistanceM(Lat, Lon, P.Lat, P.Lon);
			if (D > Self->FarRadiusM || D < Inner)
			{
				continue;
			}
			const double Ground = T->CoarseHeightNow(P.Lat, P.Lon);
			At.Add(FTransform(FQuat::Identity, Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(P.Lon, P.Lat, Ground + 15.0)), FVector(0.12 + 0.12 * P.Weight)));
		}
		if (!At.IsEmpty())
		{
			Tile->Parts.Add(Self->NewParts(Self->Dot, Self->Glows[2], At));
		}
		UE_LOG(LogTemp, Log, TEXT("NIGHT far lights tile %lld placed: %d lights"), TileKey, At.Num());
	}, 9);
}
