#include "Obstacles.h"
#include "AirportActor.h"
#include "EngineUtils.h"
#include "GeoData.h"
#include "MeshBuild.h"
#include "TowerBuild.h"
#include "OpenTerrainServer.h"
#include "CesiumGeoreference.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogObstacles, Log, All);

AObstacleActor::AObstacleActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DotMesh(TEXT("/Game/Meshes/SM_LightDot.SM_LightDot"));
	Dot = DotMesh.Object;
}

TArray<AObstacleActor::FObstacle> AObstacleActor::Parse(const FString& Json)
{
	TArray<FObstacle> Out;
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return Out;
	}
	const TArray<TSharedPtr<FJsonValue>>* Elements;
	if (!Root->TryGetArrayField(TEXT("elements"), Elements))
	{
		return Out;
	}
	for (const TSharedPtr<FJsonValue>& V : *Elements)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		const TSharedPtr<FJsonObject>* Tags;
		if (!E.IsValid() || !E->TryGetObjectField(TEXT("tags"), Tags))
		{
			continue;
		}
		FObstacle O;
		const TSharedPtr<FJsonObject>* Centre;
		if (E->TryGetObjectField(TEXT("center"), Centre))
		{
			O.Lat = (*Centre)->GetNumberField(TEXT("lat"));
			O.Lon = (*Centre)->GetNumberField(TEXT("lon"));
		}
		else if (!E->TryGetNumberField(TEXT("lat"), O.Lat) || !E->TryGetNumberField(TEXT("lon"), O.Lon))
		{
			continue;
		}
		FString ManMade, Power, Source, TowerType, Construction, Height;
		(*Tags)->TryGetStringField(TEXT("tower:construction"), Construction);
		(*Tags)->TryGetStringField(TEXT("man_made"), ManMade);
		(*Tags)->TryGetStringField(TEXT("power"), Power);
		(*Tags)->TryGetStringField(TEXT("generator:source"), Source);
		(*Tags)->TryGetStringField(TEXT("tower:type"), TowerType);
		(*Tags)->TryGetStringField(TEXT("height"), Height);
		// "120", "120 m" or "394'": metres, or feet with a prime.
		double H = FCString::Atod(*Height);
		if (Height.Contains(TEXT("'")) || Height.Contains(TEXT("ft")))
		{
			H *= 0.3048;
		}
		FString Aeroway, Building, Name;
		(*Tags)->TryGetStringField(TEXT("aeroway"), Aeroway);
		(*Tags)->TryGetStringField(TEXT("building"), Building);
		(*Tags)->TryGetStringField(TEXT("name"), Name);
		if (ManMade == TEXT("tower") && Building.IsEmpty() && H >= 15.0
			&& (Aeroway == TEXT("tower") || Aeroway == TEXT("control_tower") || TowerType == TEXT("aircraft_control") || TowerType == TEXT("control")))
		{
			// A control tower the airport doesn't draw, as it isn't tagged as a building.
			O.Kind = 4;
			O.HeightM = FMath::Min(H, 150.0);
			Out.Add(O);
			continue;
		}
		if (Power == TEXT("generator") && Source == TEXT("wind"))
		{
			O.Kind = 3;
			H = H > 0 ? H : 120.0;
		}
		else if (ManMade == TEXT("chimney"))
		{
			O.Kind = 2;
			H = H > 0 ? H : 40.0;
		}
		else if ((ManMade == TEXT("mast") || ManMade == TEXT("tower")) && TowerType != TEXT("lighting"))
		{
			// Without a height only radio masts count: a guyed lattice is usually 100 m or more,
			// the rest (monopoles, small lattices) about 35 m. Floodlight masts, clock towers and
			// the like are left out unless they are tagged tall.
			O.Kind = ManMade == TEXT("mast") ? 0 : 1;
			if (H <= 0 && TowerType == TEXT("communication"))
			{
				H = Construction.Contains(TEXT("guyed")) ? 100.0 : 35.0;
			}
		}
		else if (H < 45.0)
		{
			continue;
		}
		else
		{
			O.Kind = 1;
		}
		if (H < 30.0 || H > 650.0)
		{
			continue;
		}
		O.HeightM = H;
		Out.Add(O);
	}
	// Control towers first, so that what stands on them can be left out.
	Out.Sort([](const FObstacle& A, const FObstacle& B) { return (A.Kind == 4) != (B.Kind == 4) ? A.Kind == 4 : A.HeightM > B.HeightM; });
	if (Out.Num() > 300)
	{
		Out.SetNum(300);
	}
	return Out;
}

void AObstacleActor::Init(TSharedPtr<FOpenTerrainServer> InTerrain, const FAirport& Airport)
{
	Terrain = InTerrain;
	SetActorLocation(FVector::ZeroVector);
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AirportLight.M_AirportLight")))
	{
		Glow = UMaterialInstanceDynamic::Create(M, this);
		Glow->SetVectorParameterValue(TEXT("Colour"), FLinearColor(1.0f, 0.03f, 0.02f));
	}
	SetLightBrightness(Brightness);
	const double Lat = Airport.Lat, Lon = Airport.Lon;
	const FString Icao = Airport.Icao;
	for (const FPavement& Pv : Airport.Pavements)
	{
		if (Pv.Kind == FPavement::EKind::Building && Pv.Use == FPavement::EUse::Tower && !Pv.LonLat.IsEmpty())
		{
			DrawnTowers.Add(Pv.LonLat[0]);
		}
	}
	TWeakObjectPtr<AObstacleActor> Self(this);
	InTerrain->RequestObstacles(Icao, Lat, Lon, 15000.0, [Self, Lat, Lon](FString&& Json)
	{
		if (!Self.IsValid())
		{
			return;
		}
		Self->Obstacles = Parse(Json);
		if (Self->Obstacles.IsEmpty())
		{
			UE_LOG(LogObstacles, Log, TEXT("Obstacles: none found"));
			return;
		}
		// The ground under each comes from the zoom 12 terrain over the area.
		const TSharedPtr<FOpenTerrainServer> T = Self->Terrain.Pin();
		if (!T)
		{
			return;
		}
		const double DLat = 15000.0 / 111320.0, DLon = DLat / FMath::Max(0.2, FMath::Cos(FMath::DegreesToRadians(Lat)));
		T->RequestTerrain(Lat - DLat, Lon - DLon, Lat + DLat, Lon + DLon, [Self]
		{
			if (Self.IsValid())
			{
				Self->Build();
			}
		});
	});
}

void AObstacleActor::Build()
{
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	const TSharedPtr<FOpenTerrainServer> T = Terrain.Pin();
	if (!Geo || !T)
	{
		return;
	}
	FlightMesh::FMeshBuilder Out;
	FlightMesh::FMeshBuilder Control;
	TArray<FTransform> SteadyAt, FlashAt;
	TowerTops.Reset();
	const FLinearColor Orange(0.75f, 0.12f, 0.02f), White(0.75f, 0.75f, 0.72f), Steel(0.35f, 0.36f, 0.37f), Brick(0.32f, 0.16f, 0.1f), Turbine(0.8f, 0.8f, 0.8f);
	// A box standing on the ground: half-width W metres, from Z0 to Z1 metres up, each face both
	// ways round so it shows whichever way the material culls.
	auto Column = [&](const FVector& Base, const FVector& E, const FVector& N, const FVector& U, double W, double Z0, double Z1, const FLinearColor& Col)
	{
		const FVector C[4] = { (-E - N) * W, (E - N) * W, (E + N) * W, (-E + N) * W };
		for (int32 K = 0; K < 4; ++K)
		{
			const FVector A = Base + (C[K] + U * Z0) * 100.0, B = Base + (C[(K + 1) % 4] + U * Z0) * 100.0;
			const FVector A1 = Base + (C[K] + U * Z1) * 100.0, B1 = Base + (C[(K + 1) % 4] + U * Z1) * 100.0;
			const FVector Normal = ((C[K] + C[(K + 1) % 4]) * 0.5).GetSafeNormal();
			Out.Quad(A, B, B1, A1, Normal, Col);
			Out.Quad(A, A1, B1, B, Normal, Col);
		}
		Out.Quad(Base + (C[0] + U * Z1) * 100.0, Base + (C[1] + U * Z1) * 100.0, Base + (C[2] + U * Z1) * 100.0, Base + (C[3] + U * Z1) * 100.0, U, Col);
	};
	for (const FObstacle& O : Obstacles)
	{
		const double Ground = T->GroundHeightNow(O.Lat, O.Lon);
		const FVector Base = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(O.Lon, O.Lat, Ground));
		const FMatrix Esu = Geo->ComputeEastSouthUpToUnrealTransformation(Base);
		const FVector E = Esu.TransformVector(FVector::XAxisVector).GetSafeNormal();
		const FVector N = -Esu.TransformVector(FVector::YAxisVector).GetSafeNormal();
		const FVector U = Esu.TransformVector(FVector::ZAxisVector).GetSafeNormal();
		const double Kx = 111320.0 * FMath::Cos(FMath::DegreesToRadians(O.Lat));
		auto TowerWithin = [&](double M)
		{
			return DrawnTowers.ContainsByPredicate([&](const FVector2D& D) { return FVector2D::Distance(FVector2D(D.X * Kx, D.Y * 110540.0), FVector2D(O.Lon * Kx, O.Lat * 110540.0)) < M; });
		};
		if (O.Kind <= 1 && TowerWithin(60.0))
		{
			continue;   // the control tower again, mapped as a tower or for the mast on its roof
		}
		if (O.Kind == 4)
		{
			// Parts of one tower are often mapped one by one.
			if (TowerWithin(150.0))
			{
				continue;
			}
			DrawnTowers.Add(FVector2D(O.Lon, O.Lat));
			FlightMesh::FPavedBuilder B{ Control, [&](const FVector2D& M, double Z) { return Base + (E * M.X + N * M.Y + U * Z) * 100.0; }, U };
			FPavement Tower;
			Tower.Kind = FPavement::EKind::Building;
			Tower.Use = FPavement::EUse::Tower;
			Tower.HeightM = FMath::Max(O.HeightM - 5.5, 12.0);   // the map gives the roof's height
			Tower.OsmId = int64(O.Lon * 1e5);
			const double R = FMath::Clamp(O.HeightM * 0.07, 3.0, 5.5);
			AddControlTower(B, { { -R, -R }, { R, -R }, { R, R }, { -R, R } }, Tower);
			TowerTops.Add({ GetActorTransform().InverseTransformPosition(Base + U * Tower.HeightM * 100.0), GetActorTransform().InverseTransformVector(U) });
			if (O.HeightM > 45.0)
			{
				SteadyAt.Add(FTransform(FQuat::Identity, Base + U * (Tower.HeightM + 13.3) * 100.0, FVector(1.0)));
			}
			continue;
		}
		const double H = O.HeightM;
		const bool bBanded = H > 60.0 && O.Kind != 3;
		if (O.Kind == 3)
		{
			// Tower to the hub at two thirds, nacelle, and three blades to the full height.
			const double Hub = H * 0.66, Blade = H - Hub;
			Column(Base, E, N, U, 1.6, 0, Hub, Turbine);
			Column(Base + U * Hub * 100.0, E, N, U, 1.8, -1.5, 2.0, Turbine);
			for (int32 B = 0; B < 3; ++B)
			{
				const double A = FMath::DegreesToRadians(B * 120.0 + 15.0);
				const FVector Dir = (E * FMath::Cos(A) + U * FMath::Sin(A)).GetSafeNormal();
				const FVector Root = Base + (U * Hub + N * 2.2) * 100.0;
				const FVector Tip = Root + Dir * Blade * 100.0, Side = FVector::CrossProduct(Dir, N).GetSafeNormal() * 60.0;
				Out.Quad(Root - Side, Root + Side, Tip + Side * 0.3, Tip - Side * 0.3, N, Turbine);
				Out.Quad(Root - Side, Tip - Side * 0.3, Tip + Side * 0.3, Root + Side, -N, Turbine);
			}
			FlashAt.Add(FTransform(FQuat::Identity, Base + U * (Hub + 2.5) * 100.0, FVector(1.2)));
			continue;
		}
		const double W = O.Kind == 2 ? 2.5 : O.Kind == 1 ? 2.0 : 0.9;
		const FLinearColor Plain = O.Kind == 2 ? Brick : Steel;
		if (bBanded)
		{
			// Seven bands, orange at top and bottom.
			for (int32 B = 0; B < 7; ++B)
			{
				Column(Base, E, N, U, W, H * B / 7.0, H * (B + 1) / 7.0, B % 2 ? White : Orange);
			}
		}
		else
		{
			Column(Base, E, N, U, W, 0, H, Plain);
		}
		if (H > 45.0)
		{
			(H >= 150.0 ? FlashAt : SteadyAt).Add(FTransform(FQuat::Identity, Base + U * (H + 0.6) * 100.0, FVector(H >= 150.0 ? 1.4 : 1.0)));
			// Tall ones have a level of lights part way up too.
			if (H >= 150.0)
			{
				SteadyAt.Add(FTransform(FQuat::Identity, Base + U * (H * 0.5) * 100.0, FVector(1.0)));
			}
		}
	}
	Mesh = NewObject<UProceduralMeshComponent>(this);
	Mesh->SetupAttachment(RootComponent);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->CreateMeshSection_LinearColor(0, Out.V, Out.I, Out.N, {}, Out.C, {}, false);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VertexColor.M_VertexColor")))
	{
		Mesh->SetMaterial(0, Mat);
	}
	Mesh->RegisterComponent();
	if (Control.I.Num())
	{
		Control.PadUV();
		Towers = NewObject<UProceduralMeshComponent>(this);
		Towers->SetupAttachment(RootComponent);
		Towers->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Towers->CreateMeshSection_LinearColor(0, Control.V, Control.I, Control.N, Control.UV, Control.C, {}, false);
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Building.M_Building")))
		{
			TowerMaterial = UMaterialInstanceDynamic::Create(Mat, this);
			TowerMaterial->SetScalarParameterValue(TEXT("Spill"), 1.0f);
			Towers->SetMaterial(0, TowerMaterial);
		}
		Towers->RegisterComponent();
	}
	auto Lights = [&](const TArray<FTransform>& At)
	{
		UInstancedStaticMeshComponent* L = NewObject<UInstancedStaticMeshComponent>(this);
		L->SetupAttachment(RootComponent);
		L->SetStaticMesh(Dot);
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		if (Glow)
		{
			L->SetMaterial(0, Glow);
		}
		L->RegisterComponent();
		L->AddInstances(At, false);
		return L;
	};
	Steady = Lights(SteadyAt);
	Flashing = Lights(FlashAt);
	SetLightBrightness(Brightness);
	int32 Counts[5] = {};
	double Highest = 0;
	for (const FObstacle& O : Obstacles)
	{
		Counts[O.Kind]++;
		Highest = FMath::Max(Highest, O.HeightM);
	}
	UE_LOG(LogObstacles, Log, TEXT("Obstacles: %d masts, %d towers, %d chimneys, %d wind turbines, %d control towers (tallest %.0f m), %d steady and %d flashing red lights"),
		Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], Highest, SteadyAt.Num(), FlashAt.Num());
}

void AObstacleActor::SetLightBrightness(double InBrightness)
{
	Brightness = InBrightness;
	if (Glow)
	{
		Glow->SetScalarParameterValue(TEXT("Brightness"), float(Brightness * 1.5));
	}
	if (TowerMaterial)
	{
		TowerMaterial->SetScalarParameterValue(TEXT("Night"), float(FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0)));
	}
	const bool bNight = (400.0 - Brightness) / (400.0 - 2.5) > 0.3;
	if (Steady)
	{
		Steady->SetVisibility(bNight);
	}
	if (Flashing)
	{
		Flashing->SetVisibility(bNight && bFlashOn);
	}
}

void AObstacleActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// An airport within 4 km that draws no tower of its own puts its beacon and tower camera on one
	// drawn here. Asked again every few seconds, as airports can come, or be rebuilt, after this.
	if (!TowerTops.IsEmpty() && (TowerClock -= DeltaSeconds) < 0)
	{
		TowerClock = 3.0;
		for (const FTowerTop& T : TowerTops)
		{
			const FVector At = GetActorTransform().TransformPosition(T.CabFloor);
			AAirportActor* Nearest = nullptr;
			double Best = 400000.0;
			for (TActorIterator<AAirportActor> It(GetWorld()); It; ++It)
			{
				const double D = FVector::Dist(It->GetActorLocation(), At);
				if (D < Best)
				{
					Best = D;
					Nearest = *It;
				}
			}
			if (Nearest)
			{
				Nearest->UseTower(At, GetActorTransform().TransformVector(T.Up));
			}
		}
	}
	// The flashing lights: 30 a minute, all together, on for a third of each.
	Clock += DeltaSeconds;
	const bool bOn = FMath::Fmod(Clock, 2.0) < 0.67;
	if (bOn != bFlashOn)
	{
		bFlashOn = bOn;
		SetLightBrightness(Brightness);
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (Glow && PC && PC->PlayerCameraManager)
	{
		const float Zoom = FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle()) / 2.0f);
		if (FMath::Abs(Zoom - LightZoom) > 0.01f * Zoom)
		{
			LightZoom = Zoom;
			Glow->SetScalarParameterValue(TEXT("Zoom"), Zoom);
		}
	}
}
