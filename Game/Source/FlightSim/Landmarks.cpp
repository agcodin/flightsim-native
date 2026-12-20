#include "Landmarks.h"
#include "GeoData.h"
#include "MeshBuild.h"
#include "CesiumGeoreference.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogLandmarks, Log, All);

ALandmarkActor::ALandmarkActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DotMesh(TEXT("/Game/Meshes/SM_LightDot.SM_LightDot"));
	Dot = DotMesh.Object;
}

void ALandmarkActor::Init(double Lat, double Lon)
{
	SetActorLocation(FVector::ZeroVector);
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AirportLight.M_AirportLight")))
	{
		Glow = UMaterialInstanceDynamic::Create(M, this);
		Glow->SetVectorParameterValue(TEXT("Colour"), FLinearColor(1.0f, 0.03f, 0.02f));
	}
	Lights = NewObject<UInstancedStaticMeshComponent>(this);
	Lights->SetupAttachment(RootComponent);
	Lights->SetStaticMesh(Dot);
	Lights->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lights->SetCastShadow(false);
	if (Glow)
	{
		Lights->SetMaterial(0, Glow);
	}
	Lights->RegisterComponent();
	// The Golden Gate Bridge: the tower and anchorage centres from OpenStreetMap; towers 227 m
	// above the water, the deck 67 m up at mid-span and 27 m wide; International Orange.
	const FVector2D GgbSouthAnchor(37.809444, -122.477345), GgbSouthTower(37.814014, -122.477891), GgbNorthTower(37.825502, -122.479233), GgbNorthAnchor(37.829043, -122.47969);
	if (Geo::DistanceM(Lat, Lon, GgbSouthTower.X, GgbSouthTower.Y) < 100000.0)
	{
		BuildSuspensionBridge(TEXT("Golden Gate Bridge"), GgbSouthAnchor, GgbSouthTower, GgbNorthTower, GgbNorthAnchor, 227.0, 67.0, 27.0, FLinearColor(0.52f, 0.045f, 0.025f));
	}
	SetLightBrightness(Brightness);
}

void ALandmarkActor::BuildSuspensionBridge(const FString& Name, const FVector2D& SouthAnchor, const FVector2D& SouthTower, const FVector2D& NorthTower, const FVector2D& NorthAnchor,
	double TowerM, double DeckM, double WidthM, const FLinearColor& Colour)
{
	const ACesiumGeoreference* Georef = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!Georef)
	{
		return;
	}
	// Everything in metres in a flat frame at the middle of the main span: X along the bridge
	// from the south tower, Y to its right, Z up from the water.
	const FVector2D MidLL = (SouthTower + NorthTower) / 2;
	const double Sea = FGeoid::Height(MidLL.X, MidLL.Y);
	const FVector Origin = Georef->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(MidLL.Y, MidLL.X, Sea));
	const FMatrix Esu = Georef->ComputeEastSouthUpToUnrealTransformation(Origin);
	const FVector E = Esu.TransformVector(FVector::XAxisVector).GetSafeNormal(), N = -Esu.TransformVector(FVector::YAxisVector).GetSafeNormal(), U = Esu.TransformVector(FVector::ZAxisVector).GetSafeNormal();
	auto Local = [&](const FVector2D& LL) { return Geo::ToLocal(MidLL.X, MidLL.Y, LL.X, LL.Y); };
	const FVector2D S0 = Local(SouthAnchor), S1 = Local(SouthTower), N1 = Local(NorthTower), N0 = Local(NorthAnchor);
	const FVector2D Along = (N1 - S1).GetSafeNormal(), Right(Along.Y, -Along.X);
	const double Span = FVector2D::Distance(S1, N1);
	auto W = [&](const FVector2D& P, double Z) { return Origin + (E * P.X + N * P.Y + U * Z) * 100.0; };
	FlightMesh::FMeshBuilder Out;
	// A box between two points at the same width and depth, each face both ways round.
	auto Box = [&](const FVector& A, const FVector& B, const FVector& Side, const FVector& Lift, const FLinearColor& Col)
	{
		const FVector C[4] = { -Side - Lift, Side - Lift, Side + Lift, -Side + Lift };
		for (int32 K = 0; K < 4; ++K)
		{
			const FVector P0 = A + C[K], P1 = A + C[(K + 1) % 4], Q0 = B + C[K], Q1 = B + C[(K + 1) % 4];
			const FVector Normal = (C[K] + C[(K + 1) % 4]).GetSafeNormal();
			Out.Quad(P0, P1, Q1, Q0, Normal, Col);
			Out.Quad(P0, Q0, Q1, P1, Normal, Col);
		}
		const FVector Dir = (B - A).GetSafeNormal();
		Out.Quad(B + C[0], B + C[1], B + C[2], B + C[3], Dir, Col);
		Out.Quad(A + C[3], A + C[2], A + C[1], A + C[0], -Dir, Col);
	};
	const FVector AlongW = (E * Along.X + N * Along.Y), RightW = (E * Right.X + N * Right.Y);
	// The deck: a 7.6 m deep truss, level with the deck height over the main span and dropping a
	// little to the anchorages.
	const double DeckDepth = 7.6;
	auto DeckZ = [&](double X) { return X < 0 ? DeckM - 8.0 * (-X / FMath::Max(1.0, FVector2D::Distance(S0, S1))) : X > Span ? DeckM - 8.0 * ((X - Span) / FMath::Max(1.0, FVector2D::Distance(N0, N1))) : DeckM; };
	const double XS0 = FVector2D::DotProduct(S0 - S1, Along), XN0 = FVector2D::DotProduct(N0 - S1, Along);
	const int32 Pieces = 24;
	for (int32 K = 0; K < Pieces; ++K)
	{
		const double Xa = XS0 + (XN0 - XS0) * K / Pieces, Xb = XS0 + (XN0 - XS0) * (K + 1) / Pieces;
		Box(W(S1 + Along * Xa, DeckZ(Xa) - DeckDepth / 2), W(S1 + Along * Xb, DeckZ(Xb) - DeckDepth / 2), RightW * WidthM / 2 * 100.0, U * DeckDepth / 2 * 100.0, Colour);
	}
	// The towers: two legs each side of the deck, tapering a little, with four portal struts above it.
	for (const FVector2D& T : { S1, N1 })
	{
		for (const double Side : { -1.0, 1.0 })
		{
			const FVector2D Leg = T + Right * Side * (WidthM / 2 + 2.0);
			Box(W(Leg, 0), W(Leg, TowerM * 0.55), RightW * 5.0 * 100.0, AlongW * 8.0 * 100.0, Colour);
			Box(W(Leg, TowerM * 0.55), W(Leg, TowerM), RightW * 4.0 * 100.0, AlongW * 5.5 * 100.0, Colour);
		}
		for (const double Z : { DeckM + 30.0, DeckM + 75.0, DeckM + 115.0, TowerM - 6.0 })
		{
			Box(W(T - Right * (WidthM / 2 + 2.0), Z), W(T + Right * (WidthM / 2 + 2.0), Z), AlongW * 3.5 * 100.0, U * 4.0 * 100.0, Colour);
		}
		// Red aviation lights on each tower top.
		for (const double Side : { -1.0, 1.0 })
		{
			Lights->AddInstance(FTransform(FQuat::Identity, W(T + Right * Side * (WidthM / 2 + 2.0), TowerM + 1.5), FVector(1.4)), false);
		}
	}
	// The main cables: a parabola over the main span from the tower tops down to just above the
	// deck at the middle, straight back down to the anchorages, with a suspender every 15 m.
	const double Top = TowerM - 7.0, Low = DeckM + 3.0;
	auto CableZ = [&](double X)
	{
		if (X >= 0 && X <= Span)
		{
			const double T = (X - Span / 2) / (Span / 2);
			return Low + (Top - Low) * T * T;
		}
		const double Ends = X < 0 ? XS0 : XN0, From = X < 0 ? 0.0 : Span;
		return FMath::Lerp(Top, DeckZ(Ends) + 2.0, (X - From) / (Ends - From));
	};
	const FLinearColor CableCol = Colour * 0.85f;
	for (const double Side : { -1.0, 1.0 })
	{
		const FVector2D Off = Right * Side * (WidthM / 2 + 2.0);
		const int32 Segs = 64;
		double Xprev = XS0;
		for (int32 K = 1; K <= Segs; ++K)
		{
			const double X = XS0 + (XN0 - XS0) * K / Segs;
			Box(W(S1 + Along * Xprev + Off, CableZ(Xprev)), W(S1 + Along * X + Off, CableZ(X)), RightW * 0.5 * 100.0, U * 0.5 * 100.0, CableCol);
			Xprev = X;
		}
		for (double X = XS0 + 10.0; X < XN0 - 10.0; X += 15.0)
		{
			if (FMath::Abs(X) < 8.0 || FMath::Abs(X - Span) < 8.0)
			{
				continue;
			}
			Box(W(S1 + Along * X + Off, DeckZ(X)), W(S1 + Along * X + Off, CableZ(X)), RightW * 0.12 * 100.0, AlongW * 0.12 * 100.0, CableCol);
		}
	}
	UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this);
	M->SetupAttachment(RootComponent);
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->CreateMeshSection_LinearColor(0, Out.V, Out.I, Out.N, {}, Out.C, {}, false);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VertexColor.M_VertexColor")))
	{
		M->SetMaterial(0, Mat);
	}
	M->SetCachedMaxDrawDistance(0.0f);
	M->RegisterComponent();
	Meshes.Add(M);
	UE_LOG(LogLandmarks, Log, TEXT("Landmark: %s, main span %.0f m, %.0f m from anchorage to anchorage, %d triangles"), *Name, Span, XN0 - XS0, Out.I.Num() / 3);
}

void ALandmarkActor::SetLightBrightness(double InBrightness)
{
	Brightness = InBrightness;
	if (Glow)
	{
		Glow->SetScalarParameterValue(TEXT("Brightness"), float(Brightness * 1.5));
	}
	if (Lights)
	{
		Lights->SetVisibility((400.0 - Brightness) / (400.0 - 2.5) > 0.3);
	}
}

void ALandmarkActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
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
