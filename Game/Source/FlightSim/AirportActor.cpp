#include "AirportActor.h"
#include "EngineUtils.h"

#include "CesiumGeoreference.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/SpotLightComponent.h"
#include "Misc/CommandLine.h"
#include "UObject/ConstructorHelpers.h"
#include "GeoData.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Algo/Reverse.h"
#include "MeshBuild.h"
#include "TerminalBuild.h"
#include "HangarBuild.h"
#include "TowerBuild.h"
#include "AircraftTypes.h"
#include "AircraftPawn.h"
#include "GroundVehicles.h"

using namespace FlightMesh;

namespace
{
	constexpr double UuPerM = 100.0;                // Unreal units per metre
	// The alpha of the ground colours tells M_Pavement what they are: 0 grass and gravel, 0.35 a
	// runway, 0.5 to 0.6 a taxiway and its shoulder, 1 concrete.
	const FLinearColor Asphalt(0.052f, 0.051f, 0.050f, 0.35f);
	const FLinearColor Paint(0.75f, 0.75f, 0.72f);

	/** A runway's straight frame in world space, bent down to follow the Earth's curve. */
	struct FRunwayFrame
	{
		FVector P0, Along, Right, Up;
		double Length;  // metres between the ends

		FRunwayFrame(const FRunway& R, const ACesiumGeoreference* Geo)
		{
			P0 = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(R.Ends[0].Lon, R.Ends[0].Lat, R.HeightM[0]));
			const FVector P1 = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(R.Ends[1].Lon, R.Ends[1].Lat, R.HeightM[1]));
			Length = FVector::Dist(P0, P1) / UuPerM;
			Along = (P1 - P0).GetSafeNormal();
			Up = Geo->ComputeEastSouthUpToUnrealTransformation((P0 + P1) / 2).TransformVector(FVector::UpVector).GetSafeNormal();
			Right = FVector::CrossProduct(Up, Along).GetSafeNormal();
		}

		/** T metres from end 0, D to the right (facing end 1), Z above the surface. */
		FVector At(double T, double D, double Z) const
		{
			const double Bulge = T * (Length - T) / (2.0 * Geo::EarthRadiusM);
			return P0 + Along * (T * UuPerM) + Right * (D * UuPerM) + Up * ((Z + Bulge) * UuPerM);
		}
	};

	/** Strokes for runway designators on a 1 wide by 1 tall cell; y runs away from the threshold. */
	const TArray<FVector4>& Glyph(TCHAR C)
	{
		static const TMap<TCHAR, TArray<FVector4>> Font = []
		{
			const FVector4 A(0, 1, 1, 1), B(1, 1, 1, 0.5), Cc(1, 0.5, 1, 0), D(0, 0, 1, 0), E(0, 0.5, 0, 0), F(0, 1, 0, 0.5), G(0, 0.5, 1, 0.5);
			TMap<TCHAR, TArray<FVector4>> T;
			T.Add('0', { A, B, Cc, D, E, F });
			T.Add('1', { FVector4(0.5, 1, 0.5, 0) });
			T.Add('2', { A, B, G, E, D });
			T.Add('3', { A, B, G, Cc, D });
			T.Add('4', { F, G, B, Cc });
			T.Add('5', { A, F, G, Cc, D });
			T.Add('6', { A, F, G, E, D, Cc });
			T.Add('7', { A, B, Cc });
			T.Add('8', { A, B, Cc, D, E, F, G });
			T.Add('9', { A, B, F, G, Cc, D });
			T.Add('L', { F, E, D });
			T.Add('C', { A, F, E, D });
			T.Add('R', { A, F, E, B, G, FVector4(0.45, 0.5, 1, 0) });
			T.Add('-', { FVector4(0.15, 0.5, 0.85, 0.5) });
			// The rest of the alphabet, for stand names such as B12 or G4A.
			const FVector4 Mid(0.5, 1, 0.5, 0);
			T.Add('A', { F, E, A, B, Cc, G });
			// B has chamfered bumps on the right, so it doesn't read as an 8.
			T.Add('B', { F, E, FVector4(0, 1, 0.75, 1), FVector4(0.75, 1, 1, 0.8), FVector4(1, 0.8, 1, 0.68), FVector4(1, 0.68, 0.8, 0.5),
				FVector4(0, 0.5, 0.8, 0.5), FVector4(0.8, 0.5, 1, 0.32), FVector4(1, 0.32, 1, 0.2), FVector4(1, 0.2, 0.8, 0), FVector4(0.8, 0, 0, 0) });
			T.Add('D', { F, E, FVector4(0, 1, 0.7, 1), FVector4(0.7, 1, 1, 0.7), FVector4(1, 0.7, 1, 0.3), FVector4(1, 0.3, 0.7, 0), FVector4(0.7, 0, 0, 0) });
			T.Add('E', { A, F, E, D, G });
			T.Add('F', { A, F, E, G });
			T.Add('G', { A, F, E, D, Cc, FVector4(0.5, 0.5, 1, 0.5) });
			T.Add('H', { F, E, B, Cc, G });
			T.Add('I', { Mid, FVector4(0.2, 1, 0.8, 1), FVector4(0.2, 0, 0.8, 0) });
			T.Add('J', { B, Cc, D, FVector4(0, 0, 0, 0.3) });
			T.Add('K', { F, E, FVector4(0, 0.5, 1, 1), FVector4(0, 0.5, 1, 0) });
			T.Add('M', { F, E, B, Cc, FVector4(0, 1, 0.5, 0.5), FVector4(0.5, 0.5, 1, 1) });
			T.Add('N', { F, E, B, Cc, FVector4(0, 1, 1, 0) });
			T.Add('O', { A, B, Cc, D, E, F });
			T.Add('P', { A, B, G, F, E });
			T.Add('Q', { A, B, Cc, D, E, F, FVector4(0.6, 0.3, 1, 0) });
			T.Add('S', { A, F, G, Cc, D });
			T.Add('T', { A, Mid });
			T.Add('U', { F, E, D, B, Cc });
			T.Add('V', { FVector4(0, 1, 0.5, 0), FVector4(0.5, 0, 1, 1) });
			T.Add('W', { F, E, B, Cc, FVector4(0, 0, 0.5, 0.5), FVector4(0.5, 0.5, 1, 0) });
			T.Add('X', { FVector4(0, 1, 1, 0), FVector4(0, 0, 1, 1) });
			T.Add('Y', { FVector4(0, 1, 0.5, 0.5), FVector4(1, 1, 0.5, 0.5), FVector4(0.5, 0.5, 0.5, 0) });
			T.Add('Z', { A, D, FVector4(1, 1, 0, 0) });
			return T;
		}();
		static const TArray<FVector4> None;
		const TArray<FVector4>* G = Font.Find(C);
		return G ? *G : None;
	}


	const FLinearColor TaxiAsphalt(0.100f, 0.099f, 0.095f, 0.5f);
	const FLinearColor ShoulderAsphalt(0.135f, 0.132f, 0.125f, 0.6f);
	const FLinearColor ApronConcrete(0.185f, 0.179f, 0.165f);
	const FLinearColor Yellow(0.72f, 0.46f, 0.03f), LineBlack(0.012f, 0.012f, 0.012f);


	/** The aircraft a stand of this code letter is laid out for: its bridges rest for it. */
	const FAircraftType& DesignType(TCHAR Code)
	{
		return FAircraftType::Find(Code >= 'E' ? TEXT("777") : TEXT("737"));
	}

	/**
	 * Where a jet bridge's cab stands when docked to door Door on the left of an aircraft of type T
	 * whose nose tip is at Nose facing Fwd: square to the fuselage at the door, its floor at the
	 * sill. False if the type has no such door or the tunnel from Gate couldn't reach it.
	 */
	bool DockPose(const FVector2D& Nose, const FVector2D& Fwd, const FAircraftType& T, int32 Door, const FVector2D& Gate, FVector2D& Cab, FVector2D& Dir, double& Floor)
	{
		if (!T.BridgeDoorsX.IsValidIndex(Door))
		{
			return false;
		}
		const FVector2D Left(-Fwd.Y, Fwd.X);
		Cab = Nose - Fwd * T.BridgeDoorsX[Door] + Left * (T.HalfWidth() + 1.9);
		Dir = -Left;
		Floor = T.SillZ();
		const double Len = FVector2D::Distance(Cab, Gate);
		return Len > 10.0 && Len < 55.0;
	}

	/** Whether this is the departure airport (-Airport=, default KSFO), where aircraft park. */
	bool IsDeparture(const FAirport& Airport)
	{
		FString Departure = TEXT("KSFO");
		FParse::Value(FCommandLine::Get(), TEXT("Airport="), Departure);
		return Airport.Icao.Equals(Departure, ESearchCase::IgnoreCase);
	}

	/** One panel of an airport sign: its legend and FAA colours. */
	struct FSignPanel
	{
		enum EStyle : uint8 { Mandatory, Location, Direction, Distance };
		FString Text;
		EStyle Style;
		FString Back;   // the legend on the back face, if different (distance remaining signs)
	};
	/** A sign array beside a taxiway: panels left to right as a pilot facing it reads them. */
	struct FSignSpot
	{
		FVector2D Pos, Facing;   // Facing: towards the pilot who reads it
		TArray<FSignPanel> Panels;
	};
}

/** Height of a taxiway sign's letters, and how far away they are drawn, in metres. */
static constexpr double SignGlyphM = 0.75, SignTextDrawM = 1500.0;

AAirportActor::AAirportActor()
{
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Runways"));
	RootComponent = Mesh;
	// Its own object channel ("Runway", DefaultEngine.ini), which our patched JSBSim ground trace
	// checks before the Cesium terrain.
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCollisionObjectType(ECC_GameTraceChannel1);
	Mesh->bUseAsyncCooking = false;  // collision must exist before the aircraft's first ground trace
	Mesh->SetCastShadow(false);

	Buildings = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Buildings"));
	Buildings->SetupAttachment(Mesh);
	Buildings->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	for (const TCHAR* Name : { TEXT("FlashWhite"), TEXT("FlashGreen") })
	{
		UInstancedStaticMeshComponent* L = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		L->SetupAttachment(Mesh);
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		(FCString::Strstr(Name, TEXT("White")) ? FlashWhite : FlashGreen) = L;
	}
	Bridges = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("JetBridges"));
	Bridges->SetupAttachment(Mesh);
	Bridges->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	PrimaryActorTick.bCanEverTick = true;
	// The lights are a 20-triangle ball (the engine sphere has thousands, times thousands of lights).
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Game/Meshes/SM_LightDot.SM_LightDot"));
	for (const TCHAR* Name : { TEXT("WhiteLights"), TEXT("GreenLights"), TEXT("RedLights"), TEXT("AmberLights"), TEXT("BlueLights") })
	{
		UInstancedStaticMeshComponent* L = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		L->SetupAttachment(Mesh);
		L->SetStaticMesh(Sphere.Object);
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		Lights.Add(L);
	}
	FlashWhite->SetStaticMesh(Sphere.Object);
	FlashGreen->SetStaticMesh(Sphere.Object);
	// A soft pool of light on the ground under the runway, approach and taxiway lights, one
	// instanced quad each, shown at night (M_LightPool).
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	for (const TCHAR* Name : { TEXT("WhitePools"), TEXT("GreenPools"), TEXT("RedPools"), TEXT("AmberPools"), TEXT("BluePools") })
	{
		UInstancedStaticMeshComponent* L = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		L->SetupAttachment(Mesh);
		L->SetStaticMesh(Plane.Object);
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		L->SetVisibility(false);
		Pools.Add(L);
	}
}

// How brightly an apron floodlight lights the ground near it, in lux.
static constexpr double FloodLux = 5.0;
// How much of that light the concrete throws back at the aircraft standing on it.
static constexpr double ApronBounce = 0.12;

void AAirportActor::SetLightBrightness(double Brightness)
{
	LightBrightness = Brightness;
	// 0 by day, 1 at night, on the scale the game mode uses (400 by day, 2.5 at night).
	const double Night = FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0);
	// White approach and edge lights throw the most light; the taxiway centreline and edge lights,
	// small and low, hardly any, or the taxiways turn into rows of green and blue coins.
	static const float PoolScale[] = { 0.5f, 0.3f, 0.6f, 0.5f, 0.35f };
	for (int32 K = 0; K < PoolMaterials.Num(); ++K)
	{
		PoolMaterials[K]->SetScalarParameterValue(TEXT("Brightness"), float(0.18 * Night * PoolScale[FMath::Min(K, 4)]));
	}
	for (UInstancedStaticMeshComponent* P : Pools)
	{
		P->SetVisibility(Night > 0.3);
	}
	if (BuildingMaterial)
	{
		BuildingMaterial->SetScalarParameterValue(TEXT("Night"), float(Night));
	}
	if (SignMaterial)
	{
		SignMaterial->SetScalarParameterValue(TEXT("Glow"), float(0.5 * Night));
	}
	if (SignTextMaterial)
	{
		SignTextMaterial->SetScalarParameterValue(TEXT("Glow"), float(1.2 * Night));
	}
	for (int32 K = 0; K < Floods.Num(); ++K)
	{
		USpotLightComponent* F = Floods[K];
		F->SetIntensity(float(FloodLux * Night) * (FloodShare.IsValidIndex(K) ? FloodShare[K] : 1.0f));
		F->SetVisibility(Night > 0.3);
	}
	for (USkeletalMeshComponent* P : Parked)
	{
		if (P)
		{
			SetApronBounce(P, ApronBounceAt(P->GetComponentLocation()));
		}
	}
	for (UMaterialInstanceDynamic* Glow : LightMaterials)
	{
		Glow->SetScalarParameterValue(TEXT("Brightness"), float(Brightness));
	}
}

FLinearColor AAirportActor::ApronBounceAt(const FVector& WorldPos) const
{
	const double Night = FMath::Clamp((400.0 - LightBrightness) / (400.0 - 2.5), 0.0, 1.0);
	if (Night <= 0.3)
	{
		return FLinearColor::Transparent;
	}
	const FVector At = GetActorTransform().InverseTransformPosition(WorldPos);
	const USpotLightComponent* Nearest = nullptr;
	double Best = FMath::Square(9000.0);
	for (const USpotLightComponent* F : Floods)
	{
		const double D = F ? FVector::DistSquared(F->GetRelativeLocation(), At) : Best;
		if (D < Best)
		{
			Best = D;
			Nearest = F;
		}
	}
	// Full within 45 m of a lamp and gone by 90 m.
	const double Share = Nearest ? FMath::Clamp(2.0 - FMath::Sqrt(Best) / 4500.0, 0.0, 1.0) : 0.0;
	return Nearest ? Nearest->GetLightColor() * float(ApronBounce * Night * Share) : FLinearColor::Transparent;
}

void AAirportActor::SetApronBounce(UPrimitiveComponent* Aircraft, const FLinearColor& Light)
{
	Aircraft->SetCustomPrimitiveDataVector3(0, FVector(Light.R, Light.G, Light.B));
}

void AAirportActor::StepSignTexts()
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (WaitingLegends.IsEmpty() || !PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const FVector Eye = GetActorTransform().InverseTransformPosition(PC->PlayerCameraManager->GetCameraLocation());
	int32 Made = 0;
	for (int32 K = WaitingLegends.Num() - 1; K >= 0 && Made < 2; --K)
	{
		if (FVector::DistSquared(WaitingLegends[K].Pos, Eye) > FMath::Square((SignTextDrawM + 500.0) * UuPerM))
		{
			continue;
		}
		const FSignLegend& Sign = WaitingLegends[K];
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(Mesh);
		T->SetRelativeLocationAndRotation(Sign.Pos, Sign.Rot);
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(float((Sign.SizeM > 0.0 ? Sign.SizeM : SignGlyphM) * UuPerM));
		T->SetTextRenderColor(Sign.Colour);
		if (SignTextMaterial)
		{
			T->SetTextMaterial(SignTextMaterial);
		}
		T->SetText(FText::FromString(Sign.Text));
		T->SetCastShadow(false);
		T->LDMaxDrawDistance = float(SignTextDrawM * UuPerM);
		T->RegisterComponent();
		SignTexts.Add(T);
		WaitingLegends.RemoveAtSwap(K);
		++Made;
	}
}

void AAirportActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (FinishBuild)
	{
		FinishBuild();
		FinishBuild = nullptr;
	}
	StepSignTexts();
	StepTurnarounds(DeltaSeconds);
	if ((VehicleLightClock -= DeltaSeconds) < 0)
	{
		VehicleLightClock = 0.5;
		auto Light = [&](UPrimitiveComponent* C)
		{
			if (C)
			{
				SetApronBounce(C, ApronBounceAt(C->GetComponentLocation()));
			}
		};
		for (const FMover& Mv : Movers)
		{
			Light(Mv.Mesh);
		}
		for (const FRoamer& Ro : Roamers)
		{
			Light(Ro.Mesh);
		}
	}
	if (!Flashes.IsEmpty())
	{
		const double Now = GetWorld()->GetTimeSeconds();
		bool bWhiteChanged = false, bGreenChanged = false;
		const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
		const FVector FlashEye = Viewer && Viewer->PlayerCameraManager ? Viewer->PlayerCameraManager->GetCameraLocation() - GetActorLocation() : FVector::ZeroVector;
		for (FFlash& Fl : Flashes)
		{
			// Approach strobes and REILs are aimed down the approach; behind or well off to the side
			// of it they show nothing.
			const bool bAimed = Fl.Facing.IsZero() || FVector::DotProduct((FlashEye - Fl.Pos).GetSafeNormal(), Fl.Facing) > 0.5;
			const bool bOn = bAimed && FMath::Fmod(Now / Fl.Period + 1.0 - Fl.Phase, 1.0) * Fl.Period < Fl.OnTime;
			if (bOn != Fl.bOn)
			{
				Fl.bOn = bOn;
				(Fl.bGreen ? FlashGreen : FlashWhite)->UpdateInstanceTransform(Fl.Index, FTransform(FQuat::Identity, Fl.Pos, FVector(bOn ? Fl.Size : 0.0f)), false, false);
				(Fl.bGreen ? bGreenChanged : bWhiteChanged) = true;
			}
		}
		if (bWhiteChanged)
		{
			FlashWhite->MarkRenderStateDirty();
		}
		if (bGreenChanged)
		{
			FlashGreen->MarkRenderStateDirty();
		}
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	// The lights grow with distance to keep their size on screen; a narrow view needs less.
	if (PC && PC->PlayerCameraManager && !LightMaterials.IsEmpty())
	{
		const float Zoom = FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle()) / 2.0f);
		if (FMath::Abs(Zoom - LightZoom) > 0.01f * LightZoom)
		{
			LightZoom = Zoom;
			for (UMaterialInstanceDynamic* Glow : LightMaterials)
			{
				Glow->SetScalarParameterValue(TEXT("Zoom"), Zoom);
			}
		}
	}
	if (!PC || !PC->PlayerCameraManager || (Papis.IsEmpty() && Directional.IsEmpty() && Guards.IsEmpty()))
	{
		return;
	}
	const FVector Eye = PC->PlayerCameraManager->GetCameraLocation() - GetActorLocation();
	const FVector Look = PC->PlayerCameraManager->GetCameraRotation().Vector();
	bool bSwapped = false;
	for (FDirectional& R : Directional)
	{
		const int32 State = FVector::DotProduct(Look, R.Dir) >= 0.0 ? 0 : 1;
		if (State != R.State)
		{
			for (int32 Set = 0; Set < 2; ++Set)
			{
				if (Set == State || Set == R.State)
				{
					for (const FSwapLight& S : R.Sets[Set])
					{
						const FTransform T(FQuat::Identity, S.Pos, FVector(Set == State ? S.Size : 0.0f));
						Lights[S.Colour]->UpdateInstanceTransform(S.Index, T, false, false);
					}
				}
			}
			R.State = State;
			bSwapped = true;
		}
	}
	const int32 Wig = FMath::FloorToInt32(GetWorld()->GetTimeSeconds() / 0.6) & 1;
	if (Wig != WigWag && !Guards.IsEmpty())
	{
		for (const FGuard& G : Guards)
		{
			const bool bOn = G.bSecond == (Wig == 1);
			Lights[Amber]->UpdateInstanceTransform(G.Index, FTransform(FQuat::Identity, G.Pos, FVector(bOn ? 0.3 : 0.0)), false, false);
		}
		WigWag = Wig;
		bSwapped = true;
	}
	if (bSwapped)
	{
		for (UInstancedStaticMeshComponent* L : Lights)
		{
			L->MarkRenderStateDirty();
		}
	}
	bool bChanged = false;
	for (FPapi& P : Papis)
	{
		const FVector To = Eye - P.Pos;
		const bool bWhite = FMath::RadiansToDegrees(FMath::Asin(FVector::DotProduct(To.GetSafeNormal(), P.Up))) > P.AngleDeg;
		// A PAPI's beams only reach out along its approach, within about 30 degrees either side; from
		// anywhere else (the runway, the far end, abeam) its box shows nothing.
		const bool bSeen = FVector::DotProduct(To.GetSafeNormal(), P.Facing) > 0.85;
		if (bWhite != P.bWhite || bSeen != P.bSeen)
		{
			bChanged = true;
			P.bWhite = bWhite;
			P.bSeen = bSeen;
			const FTransform On(FQuat::Identity, P.Pos, FVector(PapiSize)), Off(FQuat::Identity, P.Pos, FVector(0.0));
			Lights[White]->UpdateInstanceTransform(P.WhiteIndex, bSeen && bWhite ? On : Off, false, true);
			Lights[Red]->UpdateInstanceTransform(P.RedIndex, bSeen && !bWhite ? On : Off, false, true);
		}
	}
	// For flight tests: the PAPI nearest the camera, read from the inside box out.
	static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("FlightTest"));
	if (bLog && bChanged)
	{
		int32 Nearest = 0;
		for (int32 K = 4; K < Papis.Num(); K += 4)
		{
			Nearest = FVector::DistSquared(Papis[K].Pos, Eye) < FVector::DistSquared(Papis[Nearest].Pos, Eye) ? K : Nearest;
		}
		FString Boxes;
		for (int32 K = Nearest; K < Nearest + 4; ++K)
		{
			Boxes += Papis[K].bWhite ? TEXT("W") : TEXT("R");
		}
		UE_LOG(LogTemp, Log, TEXT("PAPI %s %s, %.0f m away"), *Icao, *Boxes, FVector::Dist(Papis[Nearest].Pos, Eye) / 100.0);
	}
}

int32 AAirportActor::SetStopBars(const FString& RunwayIdent, double Lat, double Lon, double RadiusM, bool bLit)
{
	const FVector2D At = Geo::ToLocal(AirportLat, AirportLon, Lat, Lon);
	int32 Changed = 0;
	for (FStopBar& Bar : StopBars)
	{
		const bool bThisRunway = RunwayIdents[0].IsValidIndex(Bar.Runway)
			&& (RunwayIdents[0][Bar.Runway].Equals(RunwayIdent, ESearchCase::IgnoreCase) || RunwayIdents[1][Bar.Runway].Equals(RunwayIdent, ESearchCase::IgnoreCase));
		if (!bThisRunway || Bar.bLit == bLit || FVector2D::Distance(Bar.Local, At) > RadiusM)
		{
			continue;
		}
		Bar.bLit = bLit;
		for (int32 K = 0; K < Bar.Indices.Num(); ++K)
		{
			Lights[Red]->UpdateInstanceTransform(Bar.Indices[K], FTransform(FQuat::Identity, Bar.Pos[K], FVector(bLit ? 0.22 : 0.0)), false, false);
		}
		// The glow on the pavement goes out with the bar.
		for (const int32 P : Bar.PoolIndices)
		{
			FTransform T;
			if (Pools[Red]->GetInstanceTransform(P, T))
			{
				T.SetScale3D(bLit ? FVector(7.0, 7.0, 1.0) : FVector(0.0));
				Pools[Red]->UpdateInstanceTransform(P, T, false, false);
			}
		}
		++Changed;
	}
	if (Changed)
	{
		Lights[Red]->MarkRenderStateDirty();
		Pools[Red]->MarkRenderStateDirty();
	}
	return Changed;
}

bool AAirportActor::StandsClear(const FStand& A, const FAircraftType& TypeA, const FStand& B, const FAircraftType& TypeB, double GapM, double PushM)
{
	const FVector2D Between = Geo::ToLocal(A.Lat, A.Lon, B.Lat, B.Lon);
	if (Between.Size() > 180.0 + PushM)
	{
		return true;
	}
	// Each aircraft as circles along the fuselage, wings and tailplane, in metres from A's nose.
	struct FDisc { FVector2D At; double R; };
	auto Outline = [](const FVector2D& Nose, double HeadingDeg, const FAircraftType& T)
	{
		const double H = FMath::DegreesToRadians(HeadingDeg), Half = T.SpanM() / 2, L = T.LengthM(), W = T.HalfWidth();
		const FVector2D Fwd(FMath::Sin(H), FMath::Cos(H)), Right(Fwd.Y, -Fwd.X);
		TArray<FDisc> Out;
		auto Add = [&](double Aft, double Across, double R) { Out.Add({ Nose - Fwd * Aft + Right * Across, R }); };
		for (double X = W; X < L; X += W)
		{
			Add(X, 0, W);
		}
		const double RootX = T.MainGearX - 0.08 * T.SpanM(), TipX = T.Lights.Num() ? T.Lights[0].X : RootX;
		for (int32 K = 1; K <= 12; ++K)
		{
			const double F = K / 12.0, R = FMath::Lerp(0.10, 0.02, F) * T.SpanM();
			for (const double Side : { -1.0, 1.0 })
			{
				Add(FMath::Lerp(RootX, TipX, F), Side * (Half * F - R * F), R);
				Add(L * 0.95, Side * Half * 0.38 * F, 0.03 * T.SpanM());
			}
		}
		return Out;
	};
	const TArray<FDisc> Pa = Outline(FVector2D::ZeroVector, A.HeadingDeg, TypeA), Pb = Outline(Between, B.HeadingDeg, TypeB);
	const double Ha = FMath::DegreesToRadians(A.HeadingDeg);
	for (double Back = 0; Back <= PushM; Back += 5.0)
	{
		const FVector2D Shift = FVector2D(FMath::Sin(Ha), FMath::Cos(Ha)) * -Back;
		for (const FDisc& P : Pa)
		{
			for (const FDisc& Q : Pb)
			{
				if (FVector2D::DistSquared(P.At + Shift, Q.At) < FMath::Square(P.R + Q.R + GapM))
				{
					return false;
				}
			}
		}
	}
	return true;
}

namespace
{
	/** The player's stand (null without -Gate= at this airport) and aircraft. */
	const FStand* PlayerStandAt(const FAirport& Airport, const FAircraftType*& Type)
	{
		FString Gate, Id;
		FParse::Value(FCommandLine::Get(), TEXT("Gate="), Gate);
		FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), Id);
		Type = &FAircraftType::Find(Id);
		return Gate.IsEmpty() || !IsDeparture(Airport) ? nullptr : Airport.FindStand(Gate);
	}
	// The wingtip room between parked airliners, and what the player gets, whose pushback also
	// needs a clear way straight back.
	constexpr double ParkedGapM = 4.5, PlayerGapM = 7.5, PlayerPushM = 60.0;
}

const FAircraftType* AAirportActor::ParkedType(const FAirport& Airport, const FStand& Stand)
{
	if (!IsDeparture(Airport) || FParse::Param(FCommandLine::Get(), TEXT("NoParked")))
	{
		return nullptr;
	}
	// Worked out once for the airport's stands and the player's setup, in the stands' order.
	static TArray<const FAircraftType*> Types;
	static FString For;
	const FAircraftType* PlayerType;
	const FStand* Player = PlayerStandAt(Airport, PlayerType);
	const FString Key = FString::Printf(TEXT("%s %p %d %d %s"), *Airport.Icao, Airport.Stands.GetData(), Airport.Stands.Num(), Player ? int32(Player - Airport.Stands.GetData()) : -1, *PlayerType->Id);
	if (Key != For)
	{
		For = Key;
		Types.Init(nullptr, Airport.Stands.Num());
		int32 Smaller = 0, Empty = 0;
		for (int32 K = 0; K < Airport.Stands.Num(); ++K)
		{
			const FStand& S = Airport.Stands[K];
			const uint32 Hash = GetTypeHash(S.Ref);
			if (!S.bHasGate || Hash % 100 >= 45 || &S == Player)
			{
				continue;
			}
			// Of stands drawn over each other, only the first picked one is taken, and none over the player's.
			if (S.Overlaps.ContainsByPredicate([&](int32 O) { return Types.IsValidIndex(O) && (Types[O] || &Airport.Stands[O] == Player); }))
			{
				continue;
			}
			auto Fits = [&](const FAircraftType& T)
			{
				if (Player && !StandsClear(*Player, *PlayerType, S, T, PlayerGapM, PlayerPushM))
				{
					return false;
				}
				for (int32 J = 0; J < K; ++J)
				{
					if (Types[J] && !StandsClear(S, T, Airport.Stands[J], *Types[J], ParkedGapM))
					{
						return false;
					}
				}
				return true;
			};
			// The type picked for the stand, else a narrowbody, else nobody.
			const FAircraftType& First = FAircraftType::ForStand(S.Code, Hash);
			const FAircraftType& Narrow = FAircraftType::Find((Hash / 100) % 2 ? TEXT("737") : TEXT("A320"));
			if (Fits(First))
			{
				Types[K] = &First;
			}
			else if (S.Code == 'C' && Fits(Narrow))
			{
				Types[K] = &Narrow;
				++Smaller;
			}
			else
			{
				++Empty;
			}
		}
		UE_LOG(LogTemp, Log, TEXT("%s: %d stands got a smaller airliner and %d were left empty for wingtip room"), *Airport.Icao, Smaller, Empty);
	}
	const int32 Index = int32(&Stand - Airport.Stands.GetData());
	return Types.IsValidIndex(Index) ? Types[Index] : nullptr;
}

bool AAirportActor::FitsAmongParked(const FAirport& Airport, const FStand& Stand, const FAircraftType& Type)
{
	const FAircraftType* PlayerType;
	const FStand* Player = PlayerStandAt(Airport, PlayerType);
	if (Player && Player != &Stand && !StandsClear(*Player, *PlayerType, Stand, Type, PlayerGapM, PlayerPushM))
	{
		return false;
	}
	for (const FStand& O : Airport.Stands)
	{
		if (const FAircraftType* T = &O != &Stand ? ParkedType(Airport, O) : nullptr; T && !StandsClear(Stand, Type, O, *T, ParkedGapM))
		{
			return false;
		}
	}
	return true;
}

FVector AAirportActor::RunwayPoint(const FRunway& Rwy, int32 End, double Along, double Across, double Up, const ACesiumGeoreference* Geo)
{
	const FRunwayFrame F(Rwy, Geo);
	return End == 0 ? F.At(Along, Across, Up) : F.At(F.Length - Along, -Across, Up);
}

void AAirportActor::Build(const FAirport& Airport, const ACesiumGeoreference* Geo)
{
	const double BuildStart = FPlatformTime::Seconds();
	// Where the time goes, for the "built in" line.
	FString Stages;
	double StageStart = BuildStart;
	auto Stage = [&](const TCHAR* Name)
	{
		const double T = FPlatformTime::Seconds();
		if (T - StageStart > 0.002)
		{
			Stages += FString::Printf(TEXT(", %s %.0f"), Name, (T - StageStart) * 1000.0);
		}
		StageStart = T;
	};
	Icao = Airport.Icao;
#if WITH_EDITOR
	SetActorLabel(FString::Printf(TEXT("Airport %s"), *Icao));
#endif

	FMeshBuilder Paved, Marks, WearMarks;   // WearMarks: tyre marks and oil, drawn over the rest
	FVector Centre = FVector::ZeroVector;
	for (const FRunway& R : Airport.Runways)
	{
		Centre += FRunwayFrame(R, Geo).At(FRunwayFrame(R, Geo).Length / 2, 0, 0) / Airport.Runways.Num();
	}
	// No rotation: the meshes are in world axes about the centre (an airport moved when the world
	// was re-centred keeps the rotation it was given until it is rebuilt here).
	SetActorLocationAndRotation(Centre, FRotator::ZeroRotator);
	// Collision is cooked at once where the aircraft may touch it within moments, and on another
	// thread for an airport still far off.
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	Mesh->bUseAsyncCooking = Player && Player->GetPawn() && FVector::Dist(Player->GetPawn()->GetActorLocation(), Centre) > 10000.0 * UuPerM;

	for (const FRunway& R : Airport.Runways)
	{
		const FRunwayFrame F(R, Geo);
		const double L = F.Length, HW = R.WidthM / 2;
		auto P = [&](double T, double D, double Z) { return F.At(T, D, Z) - Centre; };
		// Mown grass, or packed gravel and dirt, a little darker and smoother than the field around.
		const FLinearColor Surface = R.Surface == FRunway::ESurface::Grass ? FLinearColor(0.062f, 0.105f, 0.036f, 0.0f)
			: R.Surface == FRunway::ESurface::Gravel ? FLinearColor(0.2f, 0.18f, 0.14f, 0.0f) : Asphalt;

		// Pavement in 100 m strips, 1.5 m wider than the runway each side.
		const int32 Strips = FMath::Max(1, FMath::CeilToInt32(L / 100.0));
		for (int32 S = 0; S < Strips; ++S)
		{
			const double T0 = L * S / Strips, T1 = L * (S + 1) / Strips;
			if (R.Surface == FRunway::ESurface::Grass)
			{
				// Mown in lengthwise stripes about 8 m wide, alternately lighter and darker.
				const int32 Bands = FMath::Max(2, FMath::RoundToInt32(2 * HW / 8.0));
				for (int32 B = 0; B < Bands; ++B)
				{
					const double D0 = -HW + 2 * HW * B / Bands, D1 = -HW + 2 * HW * (B + 1) / Bands;
					Paved.Quad(P(T0, D0, 0), P(T0, D1, 0), P(T1, D1, 0), P(T1, D0, 0), F.Up, Surface * (B % 2 ? 0.93f : 1.04f));
				}
				continue;
			}
			Paved.Quad(P(T0, -HW - 1.5, 0), P(T0, HW + 1.5, 0), P(T1, HW + 1.5, 0), P(T1, -HW - 1.5, 0), F.Up, Surface);
		}
		if (R.Surface != FRunway::ESurface::Paved)
		{
			continue;   // a grass or gravel strip: no paint
		}

		// Paint, laid out from each end in its own frame: T from that end, D to the right of a pilot landing there.
		for (int32 End = 0; End < 2; ++End)
		{
			auto Rect = [&](double T0, double T1, double D0, double D1)
			{
				auto Q = [&](double T, double D) { return End == 0 ? P(T, D, 0.04) : P(L - T, -D, 0.04); };
				Marks.Quad(Q(T0, D0), Q(T0, D1), Q(T1, D1), Q(T1, D0), F.Up, Paint);
			};
			auto Stroke = [&](double T0, double D0, double T1, double D1, double W)
			{
				// A segment W wide in (T, D), squared off past its ends so strokes join cleanly.
				const FVector2D A(T0, D0), B(T1, D1), Dir = (B - A).GetSafeNormal(), Side(-Dir.Y, Dir.X);
				const FVector2D A2 = A - Dir * W / 2, B2 = B + Dir * W / 2;
				auto Q = [&](const FVector2D& X) { return End == 0 ? P(X.X, X.Y, 0.04) : P(L - X.X, -X.Y, 0.04); };
				Marks.Quad(Q(A2 - Side * W / 2), Q(A2 + Side * W / 2), Q(B2 + Side * W / 2), Q(B2 - Side * W / 2), F.Up, Paint);
			};

			const double Thr = FMath::Clamp(R.Ends[End].DisplacedM, 0.0, L / 3);
			// Threshold keys: 1.75 m stripes either side of a 3.5 m centre gap, 45.7 m long.
			const int32 PerSide = FMath::Max(2, FMath::FloorToInt32(R.WidthM / 0.3048 / 25.0));
			for (int32 K = 0; K < PerSide; ++K)
			{
				const double D0 = 1.75 + K * 3.5;
				if (D0 + 1.75 > HW - 0.5)
				{
					break;
				}
				Rect(Thr + 6, Thr + 51.7, D0, D0 + 1.75);
				Rect(Thr + 6, Thr + 51.7, -D0 - 1.75, -D0);
			}

			// A displaced threshold: a 3 m white bar across the runway at the threshold, a row of
			// arrowheads just short of it, and arrows down the centreline of the pavement before it
			// (36.6 m shafts, 0.9 m strokes), which is there to take off from or roll out on, not to
			// land on.
			if (Thr > 30.0)
			{
				Rect(Thr - 3.0, Thr, -(HW - 0.5), HW - 0.5);
				auto Head = [&](double Tip, double D)
				{
					Stroke(Tip, D, Tip - 13.7, D - 3.0, 0.9);
					Stroke(Tip, D, Tip - 13.7, D + 3.0, 0.9);
				};
				for (double D = 4.5; D + 3.5 < HW - 1.0; D += 9.0)
				{
					Head(Thr - 4.5, D);
					Head(Thr - 4.5, -D);
				}
				for (double S = 6.0; S + 36.6 + 13.7 + 4.0 < Thr - 25.0; S += 61.0)
				{
					Stroke(S, 0.0, S + 36.6, 0.0, 0.9);
					Head(S + 36.6 + 4.0, 0.0);
				}
			}

			// Designator: letter nearest the threshold, number beyond it, 18.3 m tall.
			FString Ident = R.Ends[End].Ident.ToUpper();
			FString Number, Letter;
			for (TCHAR Ch : Ident)
			{
				(FChar::IsDigit(Ch) ? Number : Letter).AppendChar(Ch);
			}
			double T = Thr + 51.7 + 12;
			const double GlyphH = 18.3, GlyphW = FMath::Min(6.1, R.WidthM / 6), Pen = FMath::Min(1.5, GlyphW / 4);
			auto Write = [&](const FString& Text)
			{
				const double Gap = GlyphW * 0.5, Total = Text.Len() * GlyphW + (Text.Len() - 1) * Gap;
				for (int32 Ci = 0; Ci < Text.Len(); ++Ci)
				{
					const double Left = -Total / 2 + Ci * (GlyphW + Gap);
					for (const FVector4& S : Glyph(Text[Ci]))
					{
						Stroke(T + Pen / 2 + S.Y * (GlyphH - Pen), Left + Pen / 2 + S.X * (GlyphW - Pen),
							T + Pen / 2 + S.W * (GlyphH - Pen), Left + Pen / 2 + S.Z * (GlyphW - Pen), Pen);
					}
				}
				T += GlyphH + 6;
			};
			const bool bNumbered = !Number.IsEmpty() && Letter.Len() <= 1;
			if (bNumbered)
			{
				if (Letter.Len() == 1)
				{
					Write(Letter);
				}
				Write(Number);
			}

			// Centreline dashes, 36.6 m on and 24.4 m off, up to the middle (the other end draws the rest).
			for (double C = T + 6; C + 36.6 < L / 2; C += 61.0)
			{
				Rect(C, C + 36.6, -0.45, 0.45);
			}
			if (L / 2 - T > 50)
			{
				// Close the gap at the middle so the two ends' dashes meet.
				const double Last = T + 6 + FMath::FloorToDouble((L / 2 - T - 6) / 61.0) * 61.0;
				if (Last < L / 2)
				{
					Rect(Last, L / 2, -0.45, 0.45);
				}
			}

			// Tyre rubber where the jets touch down, over the paint: soft dark streaks 8 to 40 m long
			// along the main gear tracks, about 5 m either side of the centreline, thickest 300 to
			// 600 m past the threshold, so the touchdown zone reads as used.
			if (L > 1500)
			{
				FRandomStream Rng(int32(GetTypeHash(R.Ends[End].Ident) ^ GetTypeHash(Icao)));
				const double Track = FMath::Min(5.5, HW * 0.3);
				for (int32 K = 0; K < 420; ++K)
				{
					const double T0 = Thr + 150 + FMath::Abs(Rng.FRandRange(-1.0, 1.0) + Rng.FRandRange(-1.0, 1.0) + Rng.FRandRange(0.0, 1.0)) * 300.0;
					const double Len = Rng.FRandRange(8.0, 40.0), W = Rng.FRandRange(0.2, 0.7);
					const double Side = Rng.FRand() < 0.5 ? -1.0 : 1.0;
					const double D = Side * Track + (Rng.FRandRange(-1.0, 1.0) + Rng.FRandRange(-1.0, 1.0)) * 1.6;
					const double Drift = Rng.FRandRange(-0.25, 0.25);
					const FLinearColor Rubber(float(Rng.FRandRange(0.15, 0.5)), 0, 0), Clean(0, 0, 0);
					auto Q = [&](double T, double Dd) { return End == 0 ? P(T, Dd, 0.05) : P(L - T, -Dd, 0.05); };
					// Darkest down the middle of the streak and fading to nothing at its sides and ends.
					const double Tm = T0 + Len / 2, Dm = D + Drift / 2;
					const FVector Mid = Q(Tm, Dm), Near = Q(T0, D), Far = Q(T0 + Len, D + Drift);
					for (const double S : { -1.0, 1.0 })
					{
						const FVector Out = Q(Tm, Dm + S * W);
						const int32 Base = WearMarks.V.Num();
						WearMarks.V.Append({ Near, Mid, Far, Out });
						WearMarks.N.Append({ F.Up, F.Up, F.Up, F.Up });
						WearMarks.C.Append({ Clean, Rubber, Clean, Clean });
						if (S > 0)
						{
							WearMarks.I.Append({ Base, Base + 3, Base + 1, Base + 1, Base + 3, Base + 2 });
						}
						else
						{
							WearMarks.I.Append({ Base, Base + 1, Base + 3, Base + 1, Base + 2, Base + 3 });
						}
					}
				}
			}

			// Aiming point blocks and touchdown zone bars on longer runways.
			const double Inner = FMath::Max(3.5, 0.24 * R.WidthM);
			if (L > 1200)
			{
				const double BlockW = FMath::Min(9.1, 0.2 * R.WidthM);
				Rect(Thr + 311, Thr + 357, Inner, Inner + BlockW);
				Rect(Thr + 311, Thr + 357, -Inner - BlockW, -Inner);
			}
			if (L > 1800)
			{
				const TPair<double, int32> Zones[] = { { 152, 3 }, { 457, 2 }, { 610, 2 }, { 762, 1 }, { 914, 1 } };
				for (const auto& Z : Zones)
				{
					if (Thr + Z.Key + 23 > L / 2 - 30)
					{
						break;
					}
					for (int32 B = 0; B < Z.Value; ++B)
					{
						const double D0 = Inner + B * 3.3;
						Rect(Thr + Z.Key, Thr + Z.Key + 22.9, D0, D0 + 1.8);
						Rect(Thr + Z.Key, Thr + Z.Key + 22.9, -D0 - 1.8, -D0);
					}
				}
			}
		}

		// Edge lines along the whole length.
		for (int32 S = 0; S < Strips; ++S)
		{
			const double T0 = L * S / Strips, T1 = L * (S + 1) / Strips;
			for (double Side : { -1.0, 1.0 })
			{
				const double D0 = Side * (HW - 0.2), D1 = Side * (HW - 1.1);
				Marks.Quad(P(T0, FMath::Min(D0, D1), 0.04), P(T0, FMath::Max(D0, D1), 0.04), P(T1, FMath::Max(D0, D1), 0.04), P(T1, FMath::Min(D0, D1), 0.04), F.Up, Paint);
			}
		}
	}

	Stage(TEXT("runways"));
	// Lights. Sizes are sphere diameters in metres; in-pavement lights sit just above the paint.
	for (UInstancedStaticMeshComponent* L : Lights)
	{
		L->ClearInstances();
	}
	Papis.Reset();
	Flashes.Reset();
	FlashWhite->ClearInstances();
	FlashGreen->ClearInstances();
	Directional.Reset();
	Guards.Reset();
	StopBars.Reset();
	RunwayIdents[0].Reset();
	RunwayIdents[1].Reset();
	for (const FRunway& R : Airport.Runways)
	{
		RunwayIdents[0].Add(R.Ends[0].Ident);
		RunwayIdents[1].Add(R.Ends[1].Ident);
	}
	AirportLat = Airport.Lat;
	AirportLon = Airport.Lon;
	WigWag = -1;
	auto Light = [&](ELight Colour, const FVector& At, double Size)
	{
		return Lights[Colour]->AddInstance(FTransform(FQuat::Identity, At, FVector(Size)), /*bWorldSpace=*/false);
	};
	for (UInstancedStaticMeshComponent* P : Pools)
	{
		P->ClearInstances();
	}
	// A pool RadiusM across on the ground at At (actor space), lying flat to Up (world).
	auto Pool = [&](ELight Colour, const FVector& At, const FVector& Up, double RadiusM)
	{
		return Pools[Colour]->AddInstance(FTransform(FQuat::FindBetweenNormals(FVector::UpVector, Up), At, FVector(RadiusM * 2.0, RadiusM * 2.0, 1.0)), /*bWorldSpace=*/false);
	};
	for (const FRunway& R : Airport.Runways)
	{
		const FRunwayFrame F(R, Geo);
		const double L = F.Length, HW = R.WidthM / 2;
		const bool bBig = R.WidthM >= 45;
		FDirectional& Dirs = Directional.AddDefaulted_GetRef();
		Dirs.Dir = F.Along;
		if (R.Surface != FRunway::ESurface::Paved)
		{
			continue;   // unlit
		}
		// Set 0 is seen looking towards end 1, so by a pilot landing on end 0, and set 1 the other way.
		// Instances start shrunk to nothing; Tick shows one set.
		auto DirLight = [&](int32 Set, ELight Colour, const FVector& At, double Size)
		{
			Dirs.Sets[Set].Add({ Colour, Light(Colour, At, 0.0), At, float(Size) });
		};
		// A light seen as Colour0 looking towards end 1 and as Colour1 looking towards end 0.
		auto TwoWay = [&](ELight Colour0, ELight Colour1, const FVector& At, double Size)
		{
			if (Colour0 == Colour1)
			{
				Light(Colour0, At, Size);
			}
			else
			{
				DirLight(0, Colour0, At, Size);
				DirLight(1, Colour1, At, Size);
			}
		};
		// Edge lights every 60 m, 1.5 m outside the pavement, amber over the last 600 m ahead on the
		// wide runways airliners use, which also get centreline lights every 15 m: red and white in
		// turn from 900 m to go, then red over the last 300 m.
		auto EdgeColour = [&](double ToGo) { return bBig && ToGo < 600.0 ? Amber : White; };
		for (double T = 0; T <= L; T += 60.0)
		{
			for (const double D : { -HW - 1.5, HW + 1.5 })
			{
				TwoWay(EdgeColour(L - T), EdgeColour(T), F.At(T, D, 0.4) - Centre, 0.35);
				Pool(White, F.At(T, D, 0.09) - Centre, F.Up, 9.0);
			}
		}
		int32 Count = 0;
		auto CentreColour = [&](double ToGo) { return ToGo < 300.0 || (ToGo < 900.0 && Count % 2) ? Red : White; };
		for (double T = 15.0; bBig && T < L; T += 15.0, ++Count)
		{
			TwoWay(CentreColour(L - T), CentreColour(T), F.At(T, 0.6, 0.06) - Centre, 0.22);
			Pool(White, F.At(T, 0.6, 0.09) - Centre, F.Up, 4.0);
		}
		for (int32 E = 0; E < 2; ++E)
		{
			// In each end's own frame: T from that end, D to the right of a pilot landing there.
			auto At = [&](double T, double D, double Z) { return (E == 0 ? F.At(T, D, Z) : F.At(L - T, -D, Z)) - Centre; };
			const double Thr = R.Ends[E].DisplacedM;
			// A threshold bar across the runway, green to a pilot landing here, and a red end bar
			// where the pavement ends, red to a pilot rolling out towards this end. Without a
			// displaced threshold they are the same lights.
			for (double D = -HW; D <= HW + 0.01; D += 3.0)
			{
				DirLight(E, Green, At(Thr - 1.0, D, 0.3), 0.35);
				DirLight(1 - E, Red, At(-1.0, D, 0.3), 0.35);
			}
			// Touchdown zone lights on the wide runways: from 30 m to 900 m past the threshold, a
			// row of three white lights every 30 m either side of the centreline, 18 m apart.
			for (double T = Thr + 30.0; bBig && T <= Thr + 900.0 && T < L / 2; T += 30.0)
			{
				for (const double Side : { -1.0, 1.0 })
				{
					for (const double K : { 0.0, 1.5, 3.0 })
					{
						DirLight(E, White, At(T, Side * (9.0 + K), 0.06), 0.22);
					}
				}
			}
			// Approach lights by runway size, as the approach types they usually serve: on the long,
			// wide runways an ALSF-2 (CAT II/III): a bar of five every 30 m out to 720 m, crossbars
			// at 150 m and 300 m, red side rows over the inner 300 m and sequenced flashers from 720 m
			// in to 300 m. On medium runways a MALSR (CAT I): bars every 60 m to 420 m, a crossbar at
			// 300 m and five flashers beyond. Smaller runways get REIL strobes either side of the
			// threshold instead.
			auto Flash = [&](const FVector& Pos, double Phase, double Period, double OnTime, float Size, bool bGreen = false)
			{
				const int32 Index = (bGreen ? FlashGreen : FlashWhite)->AddInstance(FTransform(FQuat::Identity, Pos, FVector(0.0)), false);
				FFlash& Added = Flashes.Add_GetRef({ Index, Pos, Size, Period, Phase, OnTime, bGreen });
				Added.Facing = E == 0 ? -F.Along : F.Along;
			};
			const bool bMedium = !bBig && R.WidthM >= 30 && L >= 1500;
			// The approach lights shine out along the approach only, so they are shown with this
			// end's set (to a pilot landing here) and left out from every other side.
			if (bBig && L >= 2400)
			{
				for (double Out = 60.0; Out <= 720.0; Out += 30.0)
				{
					for (double D = -2.0; D <= 2.01; D += 1.0)
					{
						DirLight(E, White, At(Thr - Out, D, 1.0), 0.4);
						Pool(White, At(Thr - Out, D, 0.05), F.Up, 4.0);
					}
				}
				for (double D = -15.0; D <= 15.01; D += 1.5)
				{
					DirLight(E, White, At(Thr - 300.0, D, 1.0), 0.4);
				}
				for (const double Side : { -1.0, 1.0 })
				{
					for (double D = 4.5; D <= 9.01; D += 1.5)
					{
						DirLight(E, White, At(Thr - 150.0, Side * D, 1.0), 0.4);
					}
					for (double Out = 30.0; Out <= 270.0; Out += 30.0)
					{
						for (const double K : { 0.0, 1.5, 3.0 })
						{
							DirLight(E, Red, At(Thr - Out, Side * (11.0 + K), 0.8), 0.35);
						}
					}
				}
				constexpr int32 NumFlashers = 15;
				for (int32 K = 0; K < NumFlashers; ++K)
				{
					Flash(At(Thr - 720.0 + K * 30.0, 0.0, 1.4), double(K) / NumFlashers, 0.5, 0.05, 0.9f);
				}
			}
			else if (bMedium)
			{
				for (double Out = 60.0; Out <= 420.0; Out += 60.0)
				{
					for (double D = -2.0; D <= 2.01; D += 1.0)
					{
						DirLight(E, White, At(Thr - Out, D, 1.0), 0.4);
						Pool(White, At(Thr - Out, D, 0.05), F.Up, 4.0);
					}
				}
				for (double D = -12.0; D <= 12.01; D += 1.5)
				{
					DirLight(E, White, At(Thr - 300.0, D, 1.0), 0.4);
				}
				for (int32 K = 0; K < 5; ++K)
				{
					Flash(At(Thr - 720.0 + K * 60.0, 0.0, 1.4), K / 5.0, 0.5, 0.05, 0.9f);
				}
			}
			else
			{
				for (const double Side : { -1.0, 1.0 })
				{
					Flash(At(Thr, Side * (HW + 12.0), 1.0), 0.0, 0.5, 0.05, 0.8f);
				}
			}
			// PAPI: four boxes left of the runway 300 m past the threshold, showing white above
			// 3.5, 3.17, 2.83 and 2.5 degrees from the inner one out, so two white and two red is
			// on a 3 degree glide path.
			const double Angles[] = { 3.5, 3.1667, 2.8333, 2.5 };
			for (int32 K = 0; K < 4; ++K)
			{
				const FVector Pos = At(Thr + 300.0, -HW - 15.0 - 9.0 * K, 0.8);
				FPapi P{ Pos, F.Up, Angles[K], Light(White, Pos, 0.0), Light(Red, Pos, PapiSize), false };
				P.Facing = E == 0 ? -F.Along : F.Along;   // out along the approach to this end
				Papis.Add(P);
			}
		}
	}

	// Taxiways and aprons from OpenStreetMap, on the airport's surface height.
	FMeshBuilder Taxi, TaxiMarks;
	const FVector Up = Geo->ComputeEastSouthUpToUnrealTransformation(Centre).TransformVector(FVector::UpVector).GetSafeNormal();
	// Boxes and beams ask for the same few ground points again and again at different heights, so
	// the latest ones are kept and the height added along the airport's up (which leans under 0.1
	// degree from the true vertical at 10 km: 2 cm on a 10 m wall).
	struct FGround { FVector2D Metres = FVector2D(TNumericLimits<double>::Max()); FVector At; };
	TArray<FGround> Recent;
	Recent.SetNum(256);
	auto World = [&](const FVector2D& Metres, double Dz)
	{
		FGround& G = Recent[GetTypeHash(Metres) & 255];
		if (G.Metres != Metres)
		{
			const FVector2D LL = Geo::FromLocal(Airport.Lat, Airport.Lon, Metres);
			G.Metres = Metres;
			G.At = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(LL.X, LL.Y, Airport.SurfaceHeight(LL.Y, LL.X))) - Centre;
		}
		return G.At + Up * (Dz * UuPerM);
	};
	FPavedBuilder Surface{ Taxi, World, Up }, Lines{ TaxiMarks, World, Up }, Wear{ WearMarks, World, Up };
	TArray<TPair<FVector2D, FVector2D>> RunwayAxes;
	for (const FRunway& R : Airport.Runways)
	{
		RunwayAxes.Add({ Geo::ToLocal(Airport.Lat, Airport.Lon, R.Ends[0].Lat, R.Ends[0].Lon), Geo::ToLocal(Airport.Lat, Airport.Lon, R.Ends[1].Lat, R.Ends[1].Lon) });
	}
	FMeshBuilder Built;
	FPavedBuilder Roofs{ Built, World, Up };
	int32 NumBuildings = 0;
	double TowerTop = 0, TowerRank = 0;
	bool bTowerMapped = false;
	FVector2D TowerAt = FVector2D::ZeroVector;
	TArray<FVector2D> TowerOutline;
	TArray<FSignSpot> SignSpots;
	// Runway holding positions, painted once the text helper exists: where the line crosses the
	// taxiway, the taxiway's direction away from the runway, its half width and the runway's name.
	struct FHoldPaint { FVector2D X, Back; double HW; FString Name; int32 Runway; double Side; };
	TArray<FHoldPaint> HoldPaints;
	TArray<TArray<FVector2D>> HoldPaths;   // the centreline leading away from each holding line, for its dashed borders
	struct FNamePaint { FVector2D X, Ahead; FString Ref; double HW; };
	TArray<FNamePaint> NamePaints;
	int32 LeadCount = 0;
	struct FNamedWay { FString Ref; double HW; TArray<FVector2D> P; };
	TArray<FNamedWay> NamedWays;
	// Green centreline lights belong to the big airports with low visibility operations, which here
	// means a runway of 2,400 m or more. Everywhere else the taxiways get blue edge lights.
	const bool bTaxiCentreLights = Airport.Runways.ContainsByPredicate([](const FRunway& R) { return R.LengthM >= 2400 && R.WidthM >= 45; });
	Stage(TEXT("runway lights"));
	TaxiwayShape::FBands TaxiBands;
	struct FTaxiWay { TArray<FVector2D> P; double HW, Shoulder; int32 Way; bool bEnds[2]; };
	TArray<FTaxiWay> TaxiWays;
	TArray<TPair<TArray<FVector2D>, const FPavement*>> Hangars;
	TArray<TPair<FVector2D, int32>> EdgeLights;   // candidate blue lights and their way
	TArray<TArray<FVector2D>> ApronOutlines;
	struct FFireStation { TArray<FVector2D> Outline; double HeightM; };
	TArray<FFireStation> FireStations;
	TArray<TArray<FVector2D>> BuildingOutlines;
	// Which taxiways meet at each mapped point, and every paved area.
	TaxiwayShape::FNodes TaxiNodes;
	TaxiwayShape::FAreas PavedAreas;
	TaxiwayShape::FAreas Walled;   // the buildings that stand on the ground
	for (const FPavement& Pv : Airport.Pavements)
	{
		if (Pv.Kind == FPavement::EKind::Building)
		{
			continue;
		}
		TArray<FVector2D> P;
		for (const FVector2D& LL : Pv.LonLat)
		{
			P.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
		}
		if (Pv.Kind == FPavement::EKind::Taxiway)
		{
			TaxiNodes.Add(P, Pv.WidthM / 2);
		}
		else
		{
			PavedAreas.Add(MoveTemp(P));
		}
	}
	// Taxilanes across an apron carry no centreline lights: the apron's floodlights light them.
	struct FLitApron { TArray<FVector2D> P; FBox2D Box; };
	TArray<FLitApron> Floodlit;
	for (const FPavement& Pv : Airport.Pavements)
	{
		if (Pv.Kind == FPavement::EKind::Apron)
		{
			FLitApron A{ {}, FBox2D(ForceInit) };
			for (const FVector2D& LL : Pv.LonLat)
			{
				A.P.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
				A.Box += A.P.Last();
			}
			Floodlit.Add(MoveTemp(A));
		}
	}
	auto OnApron = [&](const FVector2D& X)
	{
		for (const FLitApron& A : Floodlit)
		{
			if (!A.Box.IsInside(X))
			{
				continue;
			}
			bool bIn = false;
			for (int32 I = 0, J = A.P.Num() - 1; I < A.P.Num(); J = I++)
			{
				if ((A.P[I].Y > X.Y) != (A.P[J].Y > X.Y) && X.X < (A.P[J].X - A.P[I].X) * (X.Y - A.P[I].Y) / (A.P[J].Y - A.P[I].Y) + A.P[I].X)
				{
					bIn = !bIn;
				}
			}
			if (bIn)
			{
				return true;
			}
		}
		return false;
	};
	for (const FPavement& Pv : Airport.Pavements)
	{
		TArray<FVector2D> P;
		for (const FVector2D& LL : Pv.LonLat)
		{
			P.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
		}
		if (Pv.Kind == FPavement::EKind::Building)
		{
			BuildingOutlines.Add(P);
			if (Pv.MinHeightM <= 2.0 && P.Num() >= 3)
			{
				Walled.Add(P);
			}
			if (Pv.Use == FPavement::EUse::FireStation && P.Num() >= 3)
			{
				FireStations.Add({ P, FMath::Max(Pv.HeightM, 6.0) });
			}
			// The beacon goes on the control tower, or failing that on the tallest building.
			const double Rank = Pv.HeightM + (Pv.Use == FPavement::EUse::Tower ? 1000.0 : 0.0);
			if (Rank > TowerRank && Pv.HeightM > 8.0 && P.Num() >= 3)
			{
				TowerRank = Rank;
				bTowerMapped = Pv.Use == FPavement::EUse::Tower;
				TowerTop = Pv.HeightM;
				TowerAt = FVector2D::ZeroVector;
				TowerOutline = P;
				for (const FVector2D& X : P)
				{
					TowerAt += X / P.Num();
				}
			}
			if (Pv.Use == FPavement::EUse::Tower && Pv.HeightM >= 15.0 && P.Num() >= 3)
			{
				NumBuildings += AddControlTower(Roofs, P, Pv);
				if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
				{
					UE_LOG(LogTemp, Log, TEXT("TOWER at %.0f east, %.0f north, cab floor %.0f m"), P[0].X, P[0].Y, Pv.HeightM);
				}
				continue;
			}
			if (Pv.Use == FPavement::EUse::Hangar && Pv.HeightM > 3.5 && Pv.MinHeightM <= 0.5)
			{
				Hangars.Add({ MoveTemp(P), &Pv });   // built once the taxiways are in, as the doors face them
				continue;
			}
			NumBuildings += Pv.Use == FPavement::EUse::Terminal && Pv.HeightM > 5.0 ? AddTerminal(Roofs, MoveTemp(P), Pv) : AddBuilding(Roofs, MoveTemp(P), Pv);
			continue;
		}
		if (Pv.IsArea())
		{
			const bool bApron = Pv.Kind == FPavement::EKind::Apron;
			Surface.Polygon(P, bApron ? -0.15 : -0.10, bApron ? ApronConcrete : TaxiAsphalt);
			ApronOutlines.Add(P);
			continue;
		}
		const double HW = Pv.WidthM / 2;
		if (!Pv.Ref.IsEmpty())
		{
			NamedWays.Add({ Pv.Ref, HW, P });
		}
		// Paved shoulders each side, a third of the width (7.5 m on a 23 m taxiway), in a slightly
		// lighter asphalt under the taxiway itself; real taxiways are paved well past their edge
		// lines, and without them the photo's grass showed right up to the yellow edge. They sit under
		// the aprons, so taxilanes across an apron keep the apron's concrete either side.
		const double Shoulder = Pv.Kind == FPavement::EKind::Taxiway ? FMath::Clamp(Pv.WidthM / 3.0, 2.0, 7.5) : 0.0;
		// OpenStreetMap's points joined by straight lines made every curve a string of corners, so
		// the centreline is drawn as a smooth curve through them, as it is painted.
		const int32 Way = TaxiWays.Num();
		P = TaxiwayShape::Smooth(P, TaxiNodes);
		if (P.Num() < 2)
		{
			continue;
		}
		const TArray<FVector2D> Fine = TaxiwayShape::Resample(P, 40.0);
		Surface.Ribbon(Fine, HW + Shoulder, HW + Shoulder, -0.17, ShoulderAsphalt);
		Surface.Ribbon(Fine, HW, HW, -0.08, TaxiAsphalt);
		FTaxiWay& Tw = TaxiWays.Add_GetRef({ P, HW, Shoulder, Way, { false, false } });
		for (const int32 E : { 0, 1 })
		{
			// Round where another taxiway meets this end, to fill the wedge outside the bend, and
			// square where the taxiway stops.
			const FVector2D X = E ? P.Last() : P[0];
			const TArray<TaxiwayShape::FNodes::FArm>* Arms = TaxiNodes.Arms.Find(TaxiwayShape::NodeKey(X));
			if (Arms && Arms->Num() > 1)
			{
				Surface.Disc(X, HW + Shoulder, -0.17, ShoulderAsphalt);
				Surface.Disc(X, HW, -0.08, TaxiAsphalt);
			}
			Tw.bEnds[E] = Arms && Arms->Num() == 2;
		}
		// A black border either side of the yellow line, as on pale pavement.
		const TArray<FVector2D> Line = TaxiwayShape::Resample(P, 40.0);
		Lines.Ribbon(Line, 0.30, 0.30, -0.055, LineBlack);
		Lines.Ribbon(Line, 0.15, 0.15, -0.035, Yellow);
		TaxiBands.Add(P, HW, Way);
		double EdgeCarry = 7.5;  // metres to the next pair of blue edge lights
		double Carry = 0;  // metres to the next green centreline light, every 30 m along the way
		for (int32 K = 0; K + 1 < P.Num(); ++K)
		{
			const double Len = FVector2D::Distance(P[K], P[K + 1]);
			if (!bTaxiCentreLights)
			{
				// Blue edge lights 1 m outside the pavement, every 30 m, or 15 m round the curves, whose
				// pieces are short.
				const FVector2D U = (P[K + 1] - P[K]) / FMath::Max(Len, 0.01), N(-U.Y, U.X);
				for (; EdgeCarry < Len; EdgeCarry += Len < 20.0 ? 15.0 : 30.0)
				{
					const FVector2D X = P[K] + U * EdgeCarry;
					EdgeLights.Add({ X + N * (HW + 1.0), Way });
					EdgeLights.Add({ X - N * (HW + 1.0), Way });
				}
				EdgeCarry -= Len;
				Carry = Len + 1.0;   // no centreline lights
			}
			for (; Carry < Len; Carry += 30.0)
			{
				// Inside a runway's holding distance (its safety area and ILS critical area), the
				// centreline lights alternate green and yellow, telling pilots they are on or near it.
				const FVector2D X = FMath::Lerp(P[K], P[K + 1], Carry / Len);
				if (OnApron(X))
				{
					continue;
				}
				const bool bNearRunway = RunwayAxes.ContainsByPredicate([&](const TPair<FVector2D, FVector2D>& Ax)
				{
					const FVector2D U = (Ax.Value - Ax.Key).GetSafeNormal();
					const double Along = FVector2D::DotProduct(X - Ax.Key, U);
					return Along > -60.0 && Along < FVector2D::Distance(Ax.Key, Ax.Value) + 60.0 && FMath::Abs(FVector2D::CrossProduct(U, X - Ax.Key)) < 76.0;
				});
				const ELight Colour = bNearRunway && (LeadCount++ % 2) ? Amber : Green;
				Light(Colour, World(X, 0.0), 0.2);
				Pool(Colour, World(X, 0.02), Up, 3.0);
			}
			Carry -= Len;
		}
		// Hold-short lines where the taxiway crosses a line parallel to a runway: two dashed lines
		// on the runway side, two solid on the taxiway side.
		for (int32 Ri = 0; Ri < Airport.Runways.Num(); ++Ri)
		{
			const FRunway& R = Airport.Runways[Ri];
			const FVector2D R0 = RunwayAxes[Ri].Key, U = (RunwayAxes[Ri].Value - R0).GetSafeNormal();
			const double RLen = FVector2D::Distance(R0, RunwayAxes[Ri].Value);
			const FVector2D Left(-U.Y, U.X);
			const double Hold = R.WidthM >= 45 ? 76.0 : 60.0;
			for (int32 K = 0; K + 1 < P.Num(); ++K)
			{
				const double DA = FVector2D::DotProduct(P[K] - R0, Left), DB = FVector2D::DotProduct(P[K + 1] - R0, Left);
				for (double Side : { -1.0, 1.0 })
				{
					if ((DA - Side * Hold) * (DB - Side * Hold) >= 0)
					{
						continue;
					}
					const FVector2D X = P[K] + (P[K + 1] - P[K]) * ((Side * Hold - DA) / (DB - DA));
					const double Along = FVector2D::DotProduct(X - R0, U);
					if (Along < -100 || Along > RLen + 100)
					{
						continue;
					}
					const FVector2D Away = Left * Side;
					{
						// The centreline back from the holding line, round its bends.
						TArray<FVector2D> Path{ X };
						const bool bForward = FVector2D::DotProduct(P[K + 1] - P[K], Away) > 0;
						for (int32 J = bForward ? K + 1 : K; P.IsValidIndex(J); J += bForward ? 1 : -1)
						{
							Path.Add(P[J]);
						}
						HoldPaths.Add(MoveTemp(Path));
					}
					// Curves from both sides of an exit cross the line almost together. One holding
					// position serves them all, or its dashes would be painted over each other out of step.
					if (HoldPaints.ContainsByPredicate([&](const FHoldPaint& H)
						{ return H.Runway == Ri && H.Side == Side && FVector2D::Distance(H.X, X) < FMath::Max(H.HW, HW) * 1.2; }))
					{
						continue;
					}
					// A runway holding position sign on the left as the pilot taxis towards the
					// runway, with the taxiway's location sign outboard of it. The runway end whose
					// threshold is to the pilot's left is named first, as in "10R-28L".
					{
						const FVector2D ToRunway = -Away, PilotLeft(-ToRunway.Y, ToRunway.X);
						const bool bEnd1Left = FVector2D::DotProduct(U, PilotLeft) > 0;
						FSignSpot Spot{ X + PilotLeft * (HW + 9.0), Away, {} };
						if (!Pv.Ref.IsEmpty())
						{
							Spot.Panels.Add({ Pv.Ref, FSignPanel::Location });
						}
						Spot.Panels.Add({ R.Ends[bEnd1Left ? 1 : 0].Ident + TEXT("-") + R.Ends[bEnd1Left ? 0 : 1].Ident, FSignPanel::Mandatory });
						SignSpots.Add(MoveTemp(Spot));
						FVector2D Back = (P[K + 1] - P[K]).GetSafeNormal();
						if (FVector2D::DotProduct(Back, Away) < 0)
						{
							Back = -Back;
						}
						HoldPaints.Add({ X, Back, HW, SignSpots.Last().Panels.Last().Text, Ri, Side });
					}
					const double Span = HW * 1.1;
					// A red stop bar set in the taxiway 2 m short of the holding line, and a pair
					// of raised amber runway guard lights either side of the taxiway behind it.
					FStopBar& Bar = StopBars.AddDefaulted_GetRef();
					Bar.Local = X;
					Bar.Runway = Ri;
					for (double S = -Span; S <= Span + 0.01; S += 3.0)
					{
						const FVector At = World(X + Away * 3.4 + U * S, 0.0);
						Bar.Indices.Add(Light(Red, At, 0.22));
						Bar.Pos.Add(At);
						Bar.PoolIndices.Add(Pool(Red, World(X + Away * 3.4 + U * S, 0.02), Up, 3.5));
					}
					for (double Edge : { -1.0, 1.0 })
					{
						const FVector At = World(X + Away * 5.0 + U * Edge * (Span + 3.0), 0.8);
						Guards.Add({ Light(Amber, At, 0.3), At, Edge > 0 });
					}
					Lines.Band(X + Away * 0.675 - U * (Span + 0.15), X + Away * 0.675 + U * (Span + 0.15), 0.975, -0.055, LineBlack);
					for (int32 L = 0; L < 4; ++L)
					{
						const FVector2D O = X + Away * (L * 0.45);
						if (L >= 2)
						{
							Lines.Band(O - U * Span, O + U * Span, 0.15, -0.03, Yellow);
							continue;
						}
						for (double S = -Span; S < Span; S += 1.8)
						{
							Lines.Band(O + U * S, O + U * FMath::Min(S + 0.9, Span), 0.15, -0.03, Yellow);
						}
					}
				}
			}
		}
	}
	// The corners where taxiways meet, paved on a curve between the two edges, and the curve's edge line.
	struct FCorner { FVector2D C, A, B; TArray<FVector2D> Arc; };
	TArray<FCorner> Corners;
	for (const TPair<FIntPoint, TArray<TaxiwayShape::FNodes::FArm>>& Node : TaxiNodes.Arms)
	{
		if (Node.Value.Num() < 3)
		{
			continue;
		}
		TArray<TaxiwayShape::FNodes::FArm> Arms = Node.Value;
		Arms.Sort([](const TaxiwayShape::FNodes::FArm& A, const TaxiwayShape::FNodes::FArm& B) { return FMath::Atan2(A.Dir.Y, A.Dir.X) < FMath::Atan2(B.Dir.Y, B.Dir.X); });
		const FVector2D Meet = Node.Value[0].At;
		for (int32 K = 0; K < Arms.Num(); ++K)
		{
			const TaxiwayShape::FNodes::FArm& A = Arms[K];
			const TaxiwayShape::FNodes::FArm& B = Arms[(K + 1) % Arms.Num()];
			const double Cross = FVector2D::CrossProduct(A.Dir, B.Dir), Gap = FMath::Atan2(Cross, FVector2D::DotProduct(A.Dir, B.Dir));
			if (Gap < 0.7 || Gap > 2.45)
			{
				continue;
			}
			const double Reach = FMath::Min3(18.0 / FMath::Tan(Gap / 2), A.Length * 0.6, B.Length * 0.6), Shoulder = FMath::Clamp(FMath::Min(A.HalfWidth, B.HalfWidth) * 2.0 / 3.0, 2.0, 7.5);
			const double Radius = Reach * FMath::Tan(Gap / 2);
			for (const bool bShoulder : { true, false })
			{
				// Where A's left edge meets B's right edge, and the circle that touches both.
				const double Wa = A.HalfWidth + (bShoulder ? Shoulder : 0.0), Wb = B.HalfWidth + (bShoulder ? Shoulder : 0.0);
				const double R = bShoulder ? FMath::Max(Radius - Shoulder, 2.0) : Radius, T = R / FMath::Tan(Gap / 2);
				const FVector2D Ea = Meet + FVector2D(-A.Dir.Y, A.Dir.X) * Wa, Eb = Meet + FVector2D(B.Dir.Y, -B.Dir.X) * Wb;
				const FVector2D C = Ea + A.Dir * (FVector2D::CrossProduct(Eb - Ea, B.Dir) / Cross);
				const FVector2D Mid = C + (A.Dir + B.Dir).GetSafeNormal() * (R / FMath::Sin(Gap / 2));
				const double A0 = FMath::Atan2(C.Y + A.Dir.Y * T - Mid.Y, C.X + A.Dir.X * T - Mid.X);
				const double Sweep = -(UE_DOUBLE_PI - Gap);
				TArray<FVector2D> Arc, Inner;
				for (int32 S = 0; S <= 12; ++S)
				{
					const FVector2D D(FMath::Cos(A0 + Sweep * S / 12), FMath::Sin(A0 + Sweep * S / 12));
					Arc.Add(Mid + D * R);
					Inner.Add(Mid + D * (R + 0.3));
				}
				for (int32 S = 0; S < 12; ++S)
				{
					Surface.Tri(C, Arc[S], Arc[S + 1], bShoulder ? -0.17 : -0.08, bShoulder ? ShoulderAsphalt : TaxiAsphalt);
				}
				if (!bShoulder && R > 4.0)
				{
					Corners.Add({ C, Arc[0], Arc.Last(), Inner });
				}
			}
		}
	}
	// The double yellow line along each taxiway's edge, with a black border, left out where the edge
	// is on another taxiway, an apron or a runway. At the big airports, yellow bars across the
	// shoulder every 30 m show that it isn't for aircraft.
	{
		auto OpenEdge = [&](const FVector2D& X, int32 Way)
		{
			return !TaxiBands.Covers(X, Way, 0.6) && !PavedAreas.Contains(X) && !RunwayAxes.ContainsByPredicate([&](const TPair<FVector2D, FVector2D>& Ax)
				{ return FMath::PointDistToSegment(FVector(X, 0), FVector(Ax.Key, 0), FVector(Ax.Value, 0)) < 31.0; });
		};
		auto EdgeLine = [&](TArray<FVector2D>& Run)
		{
			if (Run.Num() >= 3)
			{
				Run = TaxiwayShape::Simplify(Run);
				Lines.Ribbon(Run, 0.34, 0.34, -0.055, LineBlack);
				Lines.Ribbon(Run, 0.225, -0.075, -0.035, Yellow);
				Lines.Ribbon(Run, -0.075, 0.225, -0.035, Yellow);
			}
			Run.Reset();
		};
		TMap<FIntPoint, TArray<int32>> CornerCells;
		auto CornerCell = [](const FVector2D& X) { return FIntPoint(FMath::FloorToInt32(X.X / 60.0), FMath::FloorToInt32(X.Y / 60.0)); };
		for (int32 K = 0; K < Corners.Num(); ++K)
		{
			const FIntPoint At = CornerCell(Corners[K].C);
			for (int32 Dx = -1; Dx <= 1; ++Dx)
			{
				for (int32 Dy = -1; Dy <= 1; ++Dy)
				{
					CornerCells.FindOrAdd(At + FIntPoint(Dx, Dy)).Add(K);
				}
			}
			TArray<FVector2D> Run;
			for (const FVector2D& X : Corners[K].Arc)
			{
				if (OpenEdge(X, -1))
				{
					Run.Add(X);
				}
				else
				{
					EdgeLine(Run);
				}
			}
			EdgeLine(Run);
		}
		for (const FTaxiWay& Tw : TaxiWays)
		{
			if (Tw.HW < 5.0)
			{
				continue;
			}
			const TArray<FVector2D> Fine = TaxiwayShape::Resample(Tw.P, 2.0);
			for (const double Side : { -1.0, 1.0 })
			{
				const TArray<FVector2D> Edge = TaxiwayShape::Offset(Fine, Side * (Tw.HW - 0.3));
				TArray<FVector2D> Run;
				double ToBar = 15.0;
				for (int32 K = 0; K < Edge.Num(); ++K)
				{
					const FVector2D& X = Edge[K];
					bool bOpen = OpenEdge(X, Tw.Way);
					if (const TArray<int32>* Near = bOpen ? CornerCells.Find(CornerCell(X)) : nullptr)
					{
						bOpen = !Near->ContainsByPredicate([&](int32 C)
						{
							const FCorner& Cn = Corners[C];
							return FMath::PointDistToSegment(FVector(X, 0), FVector(Cn.C, 0), FVector(Cn.A, 0)) < 0.8 || FMath::PointDistToSegment(FVector(X, 0), FVector(Cn.C, 0), FVector(Cn.B, 0)) < 0.8;
						});
					}
					if (!bOpen)
					{
						EdgeLine(Run);
						continue;
					}
					Run.Add(X);
					ToBar -= K > 0 ? FVector2D::Distance(Fine[K], Fine[K - 1]) : 0.0;
					if (bTaxiCentreLights && Tw.Shoulder > 4.0 && ToBar < 0.0 && K > 0)
					{
						ToBar = 30.0;
						const FVector2D D = (Fine[K] - Fine[K - 1]).GetSafeNormal(), Out = FVector2D(D.Y, -D.X) * Side;
						const FVector2D B0 = X + Out * 0.7, B1 = X + Out * (Tw.Shoulder - 0.6);
						if (OpenEdge(B0, Tw.Way) && OpenEdge(X + Out * (Tw.Shoulder + 1.0), Tw.Way))
						{
							Lines.Band(B0, B1, 0.45, -0.12, Yellow);
						}
					}
				}
				EdgeLine(Run);
			}
			// Where the wheels run: the nose gear's track down the middle and the main gear's either
			// side, fading out where the taxiway ends or joins others.
			if (Tw.HW >= 7.0)
			{
				const TArray<FVector2D> Path = TaxiwayShape::Resample(Tw.P, 12.0);
				static const double At[] = { -7.0, -4.2, -2.2, 0.0, 2.2, 4.2, 7.0 };
				static const float Dark[] = { 0.0f, 0.34f, 0.10f, 0.30f, 0.10f, 0.34f, 0.0f };
				double Total = 0;
				TArray<double> Along{ 0.0 };
				for (int32 K = 1; K < Path.Num(); ++K)
				{
					Along.Add(Total += FVector2D::Distance(Path[K - 1], Path[K]));
				}
				for (int32 S = 0; S < 6; ++S)
				{
					const int32 First = WearMarks.C.Num();
					const double Scale = FMath::Min(1.0, Tw.HW / 9.0);
					Wear.Strip(TaxiwayShape::Offset(Path, At[S] * Scale), TaxiwayShape::Offset(Path, At[S + 1] * Scale), -0.02, FLinearColor(Dark[S], 0, 0), FLinearColor(Dark[S + 1], 0, 0));
					for (int32 K = 0; K < Path.Num(); ++K)
					{
						const double In = Tw.bEnds[0] ? 1.0 : FMath::Clamp(Along[K] / 25.0, 0.0, 1.0), Out = Tw.bEnds[1] ? 1.0 : FMath::Clamp((Total - Along[K]) / 25.0, 0.0, 1.0);
						WearMarks.C[First + 2 * K].R *= float(FMath::Min(In, Out));
						WearMarks.C[First + 2 * K + 1].R *= float(FMath::Min(In, Out));
					}
				}
			}
		}
	}
	Stage(TEXT("taxiway lines"));
	for (TPair<TArray<FVector2D>, const FPavement*>& Hg : Hangars)
	{
		NumBuildings += AddHangar(Roofs, MoveTemp(Hg.Key), *Hg.Value, [&](const FVector2D& X) { return PavedAreas.Contains(X) || TaxiBands.Covers(X, INDEX_NONE, 0.0); });
	}
	// OpenStreetMap's aprons often stop short of the taxiway beside them, which left slivers of the
	// photo's pale concrete between the two. Where an apron lies within 30 m of the shoulder the gap
	// is paved as more of the apron, unless another taxiway comes first.
	TArray<TArray<FVector2D>> Filled;
	for (const FTaxiWay& Tw : TaxiWays)
	{
		const TArray<FVector2D> Fine = TaxiwayShape::Resample(Tw.P, 8.0);
		const double From = Tw.HW + Tw.Shoulder - 0.5;
		for (const double Side : { -1.0, 1.0 })
		{
			double Was = -1;
			FVector2D WasIn, WasOut;
			for (int32 K = 0; K < Fine.Num(); ++K)
			{
				const FVector2D Dir = (Fine[FMath::Min(K + 1, Fine.Num() - 1)] - Fine[FMath::Max(K - 1, 0)]).GetSafeNormal(), Out = FVector2D(Dir.Y, -Dir.X) * Side;
				double Gap = -1;
				for (double D = From; D <= From + 30.0; D += 2.0)
				{
					const FVector2D X = Fine[K] + Out * D;
					if (PavedAreas.Contains(X))
					{
						Gap = D;
						break;
					}
					if (TaxiBands.Covers(X, Tw.Way, 0.0))
					{
						break;
					}
				}
				const FVector2D In = Fine[K] + Out * From, Ex = Fine[K] + Out * (Gap + 1.0);
				if (Gap > From && Was > From && FVector2D::DotProduct(Ex - WasOut, Dir) > 0.0)
				{
					Surface.Tri(WasIn, WasOut, Ex, -0.16, ApronConcrete);
					Surface.Tri(WasIn, Ex, In, -0.16, ApronConcrete);
					Filled.Add({ WasIn, WasOut, Ex, In, WasIn });
				}
				Was = Gap;
				WasIn = In;
				WasOut = Ex;
			}
		}
	}
	for (TArray<FVector2D>& Quad : Filled)
	{
		PavedAreas.Add(MoveTemp(Quad));   // so the search below sees only what is still bare
	}
	// What is left are slivers shut in between aprons and taxiways. They are found on a 4 m grid by
	// spreading out from the aprons' edges, with buildings as walls. One is paved if most of its edge
	// is apron and it is under about 19,000 m2, if a third is and it is under about 7,000 m2, or if any
	// is and it is under about 1,000 m2. Anything bigger, or a grass island among taxiways, is left.
	{
		constexpr double Cell = 4.0;
		constexpr int32 MostCells = 1200;
		enum EGround : uint8 { Open, Apron, Lane, Outside, Wall };
		TMap<FIntPoint, uint8> Ground;
		auto At = [&](const FIntPoint& C) -> uint8&
		{
			if (uint8* Known = Ground.Find(C))
			{
				return *Known;
			}
			const FVector2D X((C.X + 0.5) * Cell, (C.Y + 0.5) * Cell);
			return Ground.Add(C, PavedAreas.Contains(X) ? Apron : TaxiBands.Covers(X, INDEX_NONE, 0.0) ? Lane : Walled.Contains(X) ? Wall : Open);
		};
		const bool bLogHoles = FParse::Param(FCommandLine::Get(), TEXT("LogSigns"));
		static const FIntPoint Sides[] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (const TArray<FVector2D>& Poly : ApronOutlines)
		{
			for (const FVector2D& Pt : TaxiwayShape::Resample(Poly, Cell))
			{
				const FIntPoint Here(FMath::FloorToInt32(Pt.X / Cell), FMath::FloorToInt32(Pt.Y / Cell));
				for (const FIntPoint& Side : Sides)
				{
					if (At(Here + Side) != Open)
					{
						continue;
					}
					TArray<FIntPoint> Hole{ Here + Side };
					TSet<FIntPoint> Seen{ Here + Side };
					int32 ByApron = 0, ByLane = 0, ByWall = 0;
					bool bShut = true;
					for (int32 K = 0; K < Hole.Num() && bShut; ++K)
					{
						for (const FIntPoint& Step : Sides)
						{
							const FIntPoint C = Hole[K] + Step;
							const uint8 G = At(C);
							ByApron += G == Apron;
							ByLane += G == Lane;
							ByWall += G == Wall;
							if (G == Outside || Hole.Num() > MostCells)
							{
								bShut = false;
							}
							else if (G == Open && !Seen.Contains(C))
							{
								Seen.Add(C);
								Hole.Add(C);
							}
						}
					}
					const bool bPave = bShut && (Hole.Num() > 450 ? ByApron > ByLane + ByWall : (ByApron * 2 > ByLane + ByWall || (Hole.Num() <= 60 && ByApron > 0)));
					if (bLogHoles && Hole.Num() > 20)
					{
						UE_LOG(LogTemp, Log, TEXT("HOLE at %.0f east, %.0f north: %d cells, edges %d apron, %d taxiway, %d wall, %s"), Hole[0].X * Cell, Hole[0].Y * Cell, Hole.Num(), ByApron, ByLane, ByWall, !bShut ? TEXT("open") : bPave ? TEXT("paved") : TEXT("left"));
					}
					for (const FIntPoint& C : Hole)
					{
						Ground.Add(C, bPave ? Apron : Outside);
						if (bPave)
						{
							// A cell wider all round, so it reaches under the pavement beside it.
							const FVector2D Lo((C.X - 1) * Cell, (C.Y - 1) * Cell), Hi((C.X + 2) * Cell, (C.Y + 2) * Cell);
							Surface.Tri(Lo, FVector2D(Hi.X, Lo.Y), Hi, -0.19, ApronConcrete);
							Surface.Tri(Lo, Hi, FVector2D(Lo.X, Hi.Y), -0.19, ApronConcrete);
						}
					}
				}
			}
		}
	}
	// Blue edge lights, dropped where they would stand on another taxiway or apron (at junctions and
	// where a taxiway meets an apron) or on a runway.
	int32 NumEdgeLights = 0;
	auto InsideApron = [&](const FVector2D& X)
	{
		for (const TArray<FVector2D>& Poly : ApronOutlines)
		{
			bool bIn = false;
			for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
			{
				if ((Poly[I].Y > X.Y) != (Poly[J].Y > X.Y) && X.X < (Poly[J].X - Poly[I].X) * (X.Y - Poly[I].Y) / (Poly[J].Y - Poly[I].Y) + Poly[I].X)
				{
					bIn = !bIn;
				}
			}
			if (bIn)
			{
				return true;
			}
		}
		return false;
	};
	Stage(TEXT("taxiways"));
	for (const TPair<FVector2D, int32>& E : EdgeLights)
	{
		const FVector2D& X = E.Key;
		const bool bOnTaxi = TaxiBands.Covers(X, E.Value, -0.5, true);
		const bool bOnRunway = RunwayAxes.ContainsByPredicate([&](const TPair<FVector2D, FVector2D>& Ax)
		{
			const FVector2D D = Ax.Value - Ax.Key;
			const double F = FMath::Clamp(FVector2D::DotProduct(X - Ax.Key, D) / FMath::Max(D.SizeSquared(), 1e-6), 0.0, 1.0);
			return FVector2D::Distance(X, Ax.Key + D * F) < 35.0;
		});
		if (!bOnTaxi && !bOnRunway && !InsideApron(X))
		{
			Light(Blue, World(X, 0.35), 0.18);
			Pool(Blue, World(X, 0.02), Up, 3.0);
			++NumEdgeLights;
		}
	}
	Stage(TEXT("edge lights"));
	if (EdgeLights.Num())
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d blue taxiway edge lights"), *Icao, NumEdgeLights);
	}
	// Direction signs 30 m before each junction of differently named taxiways, on the pilot's left:
	// the taxiway's own name (location sign) with the names of the ones turning off to the left
	// before it and to the right after it, each with an arrow.
	{
		TMap<FIntPoint, TArray<TPair<int32, int32>>> Nodes;   // half-metre cell -> (way, point)
		auto Cell = [](const FVector2D& P) { return FIntPoint(FMath::RoundToInt32(P.X * 2), FMath::RoundToInt32(P.Y * 2)); };
		for (int32 W = 0; W < NamedWays.Num(); ++W)
		{
			for (int32 K = 0; K < NamedWays[W].P.Num(); ++K)
			{
				Nodes.FindOrAdd(Cell(NamedWays[W].P[K])).Add({ W, K });
			}
		}
		int32 Junctions = 0;
		for (const TPair<FIntPoint, TArray<TPair<int32, int32>>>& N : Nodes)
		{
			if (N.Value.Num() < 2 || Junctions >= 200)
			{
				continue;
			}
			for (const TPair<int32, int32>& In : N.Value)
			{
				const FNamedWay& Way = NamedWays[In.Key];
				const FVector2D J = Way.P[In.Value];
				for (const int32 Prev : { In.Value - 1, In.Value + 1 })
				{
					if (!Way.P.IsValidIndex(Prev) || FVector2D::Distance(Way.P[Prev], J) < 45.0)
					{
						continue;
					}
					const FVector2D D = (J - Way.P[Prev]).GetSafeNormal();
					TArray<FString> LeftTurns, RightTurns;
					for (const TPair<int32, int32>& Out : N.Value)
					{
						const FNamedWay& Other = NamedWays[Out.Key];
						if (Other.Ref == Way.Ref)
						{
							continue;
						}
						for (const int32 Next : { Out.Value - 1, Out.Value + 1 })
						{
							if (!Other.P.IsValidIndex(Next))
							{
								continue;
							}
							const FVector2D E = (Other.P[Next] - J).GetSafeNormal();
							const double Turn = FMath::RadiansToDegrees(FMath::Atan2(FVector2D::CrossProduct(D, E), FVector2D::DotProduct(D, E)));
							if (Turn > 25.0 && Turn < 160.0)
							{
								LeftTurns.AddUnique(TEXT("<") + Other.Ref);
							}
							else if (Turn < -25.0 && Turn > -160.0)
							{
								RightTurns.AddUnique(Other.Ref + TEXT(">"));
							}
						}
					}
					if (LeftTurns.IsEmpty() && RightTurns.IsEmpty())
					{
						continue;
					}
					FSignSpot Spot{ J - D * 30.0 + FVector2D(-D.Y, D.X) * (Way.HW + 9.0), -D, {} };
					for (const FString& T : LeftTurns)
					{
						Spot.Panels.Add({ T, FSignPanel::Direction });
					}
					Spot.Panels.Add({ Way.Ref, FSignPanel::Location });
					for (const FString& T : RightTurns)
					{
						Spot.Panels.Add({ T, FSignPanel::Direction });
					}
					SignSpots.Add(MoveTemp(Spot));
					// The same name painted on the centreline 15 m further back, for low visibility.
					if (Way.Ref.Len() <= 4)
					{
						NamePaints.Add({ J - D * 45.0, D, Way.Ref, Way.HW });
					}
					++Junctions;
				}
			}
		}
	}

	// Stands: each one's frame, code letter and jet bridges, then the paint, the floodlight masts,
	// the parked airliners with their service vehicles, and spare equipment parked beside the
	// stands so the apron never looks empty.
	for (FMover& Mv : Movers)
	{
		if (Mv.Mesh)
		{
			Mv.Mesh->DestroyComponent();
		}
	}
	Movers.Reset();
	StandInfo.Reset();
	JetBridges.Reset();
	PlayerStand = -1;
	PlayerStart = FVector::ZeroVector;
	auto FrameAt = [&](const FVector2D& P)
	{
		FFlatFrame Fr;
		Fr.Ref = P;
		Fr.Origin = World(P, 0.0);
		Fr.East = (World(P + FVector2D(10, 0), 0.0) - Fr.Origin).GetSafeNormal();
		Fr.North = (World(P + FVector2D(0, 10), 0.0) - Fr.Origin).GetSafeNormal();
		Fr.Up = Up;
		return Fr;
	};
	for (int32 K = 0; K < Airport.Stands.Num(); ++K)
	{
		const FStand& St = Airport.Stands[K];
		FStandInfo& Info = StandInfo.AddDefaulted_GetRef();
		Info.Nose = Geo::ToLocal(Airport.Lat, Airport.Lon, St.Lat, St.Lon);
		const double H = FMath::DegreesToRadians(St.HeadingDeg);
		Info.Fwd = FVector2D(FMath::Sin(H), FMath::Cos(H));
		Info.Code = St.Code;
		Info.Pitch = St.PitchM;
		Info.Ref = St.Name();
		Info.Frame = FrameAt(Info.Nose);
		{
			// The map keeps some stands whose terminal is gone (JFK's Terminal 7 among them), which
			// would leave lead-in lines and stop bars on an empty apron. A gate is in a terminal
			// wall, so a stand whose gate is 35 m from every building is skipped, unless the player
			// starts there.
			FString StartGate;
			FParse::Value(FCommandLine::Get(), TEXT("Gate="), StartGate);
			const FVector2D G = St.bHasGate ? Geo::ToLocal(Airport.Lat, Airport.Lon, St.GateLat, St.GateLon) : Info.Nose;
			auto Near = [&](const TArray<FVector2D>& Poly)
			{
				for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
				{
					if (FMath::PointDistToSegment(FVector(G, 0), FVector(Poly[J], 0), FVector(Poly[I], 0)) < 35.0)
					{
						return true;
					}
				}
				return false;
			};
			Info.bOrphan = !BuildingOutlines.IsEmpty() && !St.Ref.Equals(StartGate, ESearchCase::IgnoreCase) && !BuildingOutlines.ContainsByPredicate(Near);
		}
		if (!St.bHasGate || St.Code == 'A' || Info.bOrphan)
		{
			continue;
		}
		// A stand drawn over an earlier one with the same gate shares its bridges.
		const int32* Shared = St.Overlaps.FindByPredicate([&](int32 O) { return O < K && Airport.Stands[O].bHasGate
			&& Geo::DistanceM(Airport.Stands[O].GateLat, Airport.Stands[O].GateLon, St.GateLat, St.GateLon) < 3.0 && !StandInfo[O].Bridges.IsEmpty(); });
		if (Shared)
		{
			Info.Bridges = StandInfo[*Shared].Bridges;
			continue;
		}
		// One bridge to the first left door, and a second to the next one at widebody stands. Each
		// rests 3 m back from where it would dock to the biggest type the stand is laid out for.
		const FAircraftType& Design = DesignType(St.Code);
		const FVector2D Gate = Geo::ToLocal(Airport.Lat, Airport.Lon, St.GateLat, St.GateLon), Left(-Info.Fwd.Y, Info.Fwd.X);
		const int32 Count = FMath::Min(St.Code >= 'E' ? 2 : 1, Design.BridgeDoorsX.Num());
		for (int32 D = 0; D < Count; ++D)
		{
			FBridge Br;
			Br.Stand = K;
			Br.Door = D;
			Br.Gate = Gate + Left * (D * 8.0);
			if (!DockPose(Info.Nose, Info.Fwd, Design, D, Br.Gate, Br.DockCab, Br.DockDir, Br.DockFloor))
			{
				continue;
			}
			const FVector2D Tunnel = (Br.DockCab - Br.Gate).GetSafeNormal();
			Br.RestCab = Br.DockCab - Tunnel * 3.0;
			Br.RestDir = (Br.DockDir + Tunnel * 0.7).GetSafeNormal();
			Br.RestFloor = Br.DockFloor;
			Br.Floor0 = St.Code >= 'E' ? 5.4 : 4.4;
			Br.Frame = FrameAt(Br.Gate);
			Br.Section = JetBridges.Num();
			Info.Bridges.Add(JetBridges.Num());
			JetBridges.Add(Br);
		}
	}

	// Taxiway centrelines and bridge tunnels, which masts and parked equipment keep clear of.
	TArray<TPair<FVector2D, FVector2D>> TaxiSegs, BridgeSegs;
	for (const FPavement& Pv : Airport.Pavements)
	{
		if (Pv.Kind == FPavement::EKind::Taxiway)
		{
			for (int32 K = 0; K + 1 < Pv.LonLat.Num(); ++K)
			{
				TaxiSegs.Add({ Geo::ToLocal(Airport.Lat, Airport.Lon, Pv.LonLat[K].Y, Pv.LonLat[K].X), Geo::ToLocal(Airport.Lat, Airport.Lon, Pv.LonLat[K + 1].Y, Pv.LonLat[K + 1].X) });
			}
		}
	}
	for (const FBridge& Br : JetBridges)
	{
		BridgeSegs.Add({ Br.Gate, Br.DockCab });
		BridgeSegs.Add({ Br.Gate, Br.RestCab });
	}
	auto SegDist = [](const FVector2D& P, const TPair<FVector2D, FVector2D>& S)
	{
		const FVector2D D = S.Value - S.Key;
		const double T = D.SizeSquared() > 0 ? FMath::Clamp(FVector2D::DotProduct(P - S.Key, D) / D.SizeSquared(), 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, S.Key + D * T);
	};
	// Whether a point is inside any stand's box (the biggest aircraft it takes, plus Margin), so
	// nothing is ever put where an aircraft parks.
	auto InStand = [&](const FVector2D& P, double Margin)
	{
		for (const FStandInfo& S : StandInfo)
		{
			const FVector2D D = P - S.Nose;
			const double X = -FVector2D::DotProduct(D, S.Fwd), Y = FVector2D::CrossProduct(D, S.Fwd);
			if (X > -4.0 - Margin && X < FStand::CodeLengthM(S.Code) + Margin && FMath::Abs(Y) < FStand::CodeSpanM(S.Code) / 2 + Margin)
			{
				return true;
			}
		}
		return false;
	};
	auto NearAny = [&](const FVector2D& P, const TArray<TPair<FVector2D, FVector2D>>& Segs, double Within)
	{
		return Segs.ContainsByPredicate([&](const TPair<FVector2D, FVector2D>& S)
		{
			// Off the end of the segment's box by more than Within: too far, without the square root.
			return P.X > FMath::Min(S.Key.X, S.Value.X) - Within && P.X < FMath::Max(S.Key.X, S.Value.X) + Within
				&& P.Y > FMath::Min(S.Key.Y, S.Value.Y) - Within && P.Y < FMath::Max(S.Key.Y, S.Value.Y) + Within && SegDist(P, S) < Within;
		});
	};

	// Stand paint: a yellow lead-in line, a stop bar for each type the stand takes where its nose
	// wheel stops (labelled with the type), the red equipment restraint line round the nose, a red
	// and white hatched box where the bridge's wheels run, and the white head-of-stand road.
	const FLinearColor StandRed(0.5f, 0.02f, 0.02f), RoadWhite(0.6f, 0.6f, 0.58f);
	auto PaintText = [&](const FString& Text, const FVector2D& Centre, const FVector2D& Away, double Height, double Pen, const FLinearColor& Col, double Dz = -0.04)
	{
		const FVector2D Across(Away.Y, -Away.X);
		const double W = Height * 0.55, Gap = W * 0.45, Total = Text.Len() * W + (Text.Len() - 1) * Gap;
		for (int32 Ci = 0; Ci < Text.Len(); ++Ci)
		{
			const double X0 = -Total / 2 + Ci * (W + Gap);
			for (const FVector4& S : Glyph(Text[Ci]))
			{
				const FVector2D A = Centre + Across * (X0 + S.X * W) + Away * ((S.Y - 0.5) * Height);
				const FVector2D B = Centre + Across * (X0 + S.Z * W) + Away * ((S.W - 0.5) * Height);
				Lines.Band(A - (B - A).GetSafeNormal() * Pen / 2, B + (B - A).GetSafeNormal() * Pen / 2, Pen / 2, Dz, Col);
			}
		}
	};
	auto Outline = [&](const FVector2D& C, const FVector2D& Dir, double Len, double Wid, double HalfLine, const FLinearColor& Col)
	{
		const FVector2D L(-Dir.Y, Dir.X);
		const FVector2D P[4] = { C - Dir * Len / 2 - L * Wid / 2, C + Dir * Len / 2 - L * Wid / 2, C + Dir * Len / 2 + L * Wid / 2, C - Dir * Len / 2 + L * Wid / 2 };
		for (int32 K = 0; K < 4; ++K)
		{
			Lines.Band(P[K], P[(K + 1) % 4], HalfLine, -0.04, Col);
		}
	};
	// Before each runway holding position: the enhanced taxiway centreline (dashed yellow lines either
	// side of it for the last 45 m) and the runway's name painted in white on red across the
	// taxiway, up to 3 m tall.
	// Painted location signs: the taxiway's name in yellow on a black box across its centreline.
	for (const FNamePaint& Np : NamePaints)
	{
		const FString Name = Np.Ref.ToUpper();
		const double Letter = FMath::Min(3.5, (2.0 * Np.HW - 1.6) / (Name.Len() * 0.8 + 0.4)), Wide = Name.Len() * Letter * 0.8 + 0.8;
		if (Letter < 1.0)
		{
			continue;
		}
		Lines.Band(Np.X - Np.Ahead * (Letter / 2 + 0.4), Np.X + Np.Ahead * (Letter / 2 + 0.4), Wide / 2, -0.038, FLinearColor(0.01f, 0.01f, 0.01f));
		PaintText(Name, Np.X, Np.Ahead, Letter, 0.25, Yellow, -0.036);
		if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
		{
			UE_LOG(LogTemp, Log, TEXT("NAMEPAINT %s at world %s heading %.0f"), *Name, *GetActorTransform().TransformPosition(World(Np.X, 0.0)).ToString(),
				FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(Np.Ahead.X, Np.Ahead.Y)) + 360.0, 360.0));
		}
	}
	for (const TArray<FVector2D>& Path : HoldPaths)
	{
		// The black between the dashes is part of the marking.
		Lines.Ribbon(TaxiwayShape::Part(Path, 3.0, 47.0), 0.68, 0.68, -0.052, LineBlack);
		for (double D = 3.0; D < 47.0; D += 3.9)
		{
			const TArray<FVector2D> Dash = TaxiwayShape::Part(Path, D, D + 2.7);
			Lines.Ribbon(Dash, 0.525, -0.375, -0.033, Yellow);
			Lines.Ribbon(Dash, -0.375, 0.525, -0.033, Yellow);
		}
	}
	for (const FHoldPaint& H : HoldPaints)
	{
		const double Letter = FMath::Min(3.0, (2.0 * H.HW - 2.4) / (H.Name.Len() * 0.8)), Wide = H.Name.Len() * Letter * 0.8 + 1.2;
		const FVector2D At = H.X + H.Back * 9.0;
		Lines.Band(At - H.Back * (Letter / 2 + 0.6), At + H.Back * (Letter / 2 + 0.6), Wide / 2, -0.038, StandRed);
		PaintText(H.Name, At, -H.Back, Letter, 0.3, RoadWhite, -0.034);
	}
	int32 PaintedStands = 0;
	for (int32 K = 0; K < StandInfo.Num(); ++K)
	{
		const FStandInfo& S = StandInfo[K];
		const FStand& St = Airport.Stands[K];
		if (S.bOrphan)
		{
			continue;
		}
		++PaintedStands;
		const FVector2D F = S.Fwd, R(F.Y, -F.X);
		auto P = [&](double X, double Y) { return S.Nose - F * X + R * Y; };
		const double CL = FStand::CodeLengthM(S.Code), CS = FStand::CodeSpanM(S.Code);
		{
			// The lead-in line, joined to the taxilane behind the stand by a curve each way, so a
			// pilot can follow it from either side.
			const FVector2D Tail = P(CL + 12.0, 0);
			TArray<TArray<FVector2D>> Leads{ { Tail, P(-1.0, 0) } };
			FVector2D Lane;
			const double Ahead = TaxiBands.FirstAhead(Tail, -F, 70.0, Lane);
			if (Ahead > 0.0 && FMath::Abs(FVector2D::CrossProduct(Lane, F)) > 0.5)
			{
				const FVector2D Meet = Tail - F * Ahead;
				const double Turn = FMath::Min(Ahead + 8.0, 32.0);
				bool bJoined = false, bBlocked = false;
				for (double D = 4.0; D < Ahead; D += 6.0)
				{
					bBlocked |= InStand(Tail - F * D, 0.0);
				}
				for (const double Way : { -1.0, 1.0 })
				{
					const FVector2D On = Meet + Lane * (Turn * Way);
					if (bBlocked || !TaxiBands.OnCentreline(On, 0.6) || !TaxiBands.OnCentreline(Meet + Lane * (Turn * 0.5 * Way), 0.6))
					{
						continue;
					}
					TArray<FVector2D> Curve;
					for (int32 T = 0; T <= 14; ++T)
					{
						const double U = T / 14.0;
						Curve.Add((Meet + F * Turn) * FMath::Square(1 - U) + Meet * (2 * U * (1 - U)) + On * FMath::Square(U));
					}
					Leads.Add(MoveTemp(Curve));
					bJoined = true;
				}
				if (bJoined && Ahead > Turn)
				{
					Leads[0][0] = Meet + F * Turn;
				}
			}
			for (const TArray<FVector2D>& Lead : Leads)
			{
				Lines.Ribbon(Lead, 0.28, 0.28, -0.055, LineBlack);
				Lines.Ribbon(Lead, 0.15, 0.15, -0.037, Yellow);
			}
			// Years of parking: the nose gear's track, rubber where the main wheels stop and oil under
			// the engines, a little different at each stand.
			const uint32 Seed = GetTypeHash(St.Ref) * 2654435761u;
			auto Vary = [&](int32 N) { return ((Seed >> (N * 5)) & 31) / 31.0; };
			auto Blot = [&](double X, double Y, double Rx, double Ry, float Dark)
			{
				const int32 Base = WearMarks.C.Num();
				TArray<FVector2D> Rim, Mid;
				for (int32 T = 0; T <= 16; ++T)
				{
					const double A = T * UE_DOUBLE_TWO_PI / 16;
					Rim.Add(P(X + Rx * FMath::Cos(A), Y + Ry * FMath::Sin(A)));
					Mid.Add(P(X, Y));
				}
				Wear.Strip(Mid, Rim, -0.02, FLinearColor(Dark, 0, 0), FLinearColor(0, 0, 0));
			};
			for (const double Edge : { -1.0, 1.0 })
			{
				Wear.Strip({ P(CL + 10.0, 0), P(0.1 * CL, 0) }, { P(CL + 10.0, Edge * 1.3), P(0.1 * CL, Edge * 1.3) }, -0.02, FLinearColor(0.38f, 0, 0), FLinearColor(0, 0, 0));
				const double Gear = Edge * 0.085 * CS;
				Wear.Strip({ P(CL + 4.0, Gear), P(0.5 * CL, Gear) }, { P(CL + 4.0, Gear + 1.5), P(0.5 * CL, Gear + 1.5) }, -0.02, FLinearColor(0.34f, 0, 0), FLinearColor(0, 0, 0));
				Wear.Strip({ P(CL + 4.0, Gear - 1.5), P(0.5 * CL, Gear - 1.5) }, { P(CL + 4.0, Gear), P(0.5 * CL, Gear) }, -0.02, FLinearColor(0, 0, 0), FLinearColor(0.34f, 0, 0));
				Blot(0.5 * CL, Gear, 3.5, 2.2, 0.75f);
				Blot((0.36 + 0.05 * Vary(1)) * CL, Edge * (0.16 + 0.02 * Vary(2)) * CS, 3.0 + 2.5 * Vary(3), 1.8 + 1.5 * Vary(4), float(0.45 + 0.4 * Vary(Edge > 0 ? 1 : 3)));
			}
			Blot(0.12 * CL, 0, 2.4, 1.5, 0.7f);
			Blot(0.62 * CL, (Vary(0) - 0.5) * 6.0, 4.0, 2.5, float(0.3 + 0.4 * Vary(2)));
		}
		// The stand's name on the lead-in line where it leaves the taxilane, yellow on a black box,
		// reading the right way for a pilot turning in.
		if (!S.Ref.IsEmpty() && S.Ref.Len() <= 4)
		{
			const FString Name = S.Ref.ToUpper();
			const double H = S.Code >= 'D' ? 2.4 : 1.8, Wide = Name.Len() * H * 0.8 + 0.8;
			const FVector2D At = P(CL + 6.0, 0);
			Lines.Band(At - F * (H / 2 + 0.4), At + F * (H / 2 + 0.4), Wide / 2, -0.034, FLinearColor(0.01f, 0.01f, 0.01f));   // over the line, which hid the middle digit
			PaintText(Name, At, F, H, 0.28, Yellow, -0.031);
		}
		int32 Side = 0;
		for (const FAircraftType& T : FAircraftType::All())
		{
			if (!T.FitsStand(S.Code))
			{
				continue;
			}
			const double X = T.NoseGearX();
			Lines.Band(P(X, -1.6), P(X, 1.6), 0.15, -0.04, Yellow);
			const double LabelY = (Side++ % 2 ? 1.0 : -1.0) * 3.0;
			PaintText(T.Id.Right(3), P(X, LabelY), F, 0.8, 0.12, Yellow);
		}
		if (S.Code == 'A')
		{
			continue;
		}
		const double Era = 0.06 * CS + 5.5;
		Outline(P(0.27 * CL - 2.25, 0), F, 0.54 * CL + 4.5, 2 * Era, 0.1, StandRed);
		for (const int32 B : S.Bridges)
		{
			const FBridge& Br = JetBridges[B];
			// The leg runs about three quarters of the way out along the tunnel.
			auto Leg = [&](const FVector2D& Cab, const FVector2D& Dir) { const FVector2D Back = Cab - Dir * 1.7; return Br.Gate + (Back - Br.Gate) * 0.72; };
			const FVector2D L0 = Leg(Br.RestCab, Br.RestDir), L1 = Leg(Br.DockCab, Br.DockDir);
			const FVector2D Mid = (L0 + L1) / 2;
			const FVector2D Dir = (L1 - L0).SizeSquared() > 1.0 ? (L1 - L0).GetSafeNormal() : F;
			const double Len = FVector2D::Distance(L0, L1) + 6.0, Wid = 6.0;
			Outline(Mid, Dir, Len, Wid, 0.1, StandRed);
			const FVector2D Across(-Dir.Y, Dir.X);
			for (double Cc = -Wid; Cc < Len; Cc += 1.4)
			{
				// Stripes at 45 degrees, clipped to the box: U along it, V across it.
				const double U0 = FMath::Max(Cc, 0.0), U1 = FMath::Min(Len, Cc + Wid);
				if (U1 - U0 < 0.3)
				{
					continue;
				}
				const FVector2D Corner = Mid - Dir * Len / 2 - Across * Wid / 2;
				Lines.Band(Corner + Dir * U0 + Across * (U0 - Cc), Corner + Dir * U1 + Across * (U1 - Cc), 0.18, -0.04, (int32(Cc / 1.4) & 1) ? StandRed : RoadWhite);
			}
		}
		if (St.bHasGate && !S.Bridges.IsEmpty())
		{
			// A docking guidance board on the centreline ahead of the nose: on the terminal wall
			// where the gate is ahead, or on a pole 15 m out where the terminal is beside the stand.
			const double GateAhead = FVector2D::DotProduct(Geo::ToLocal(Airport.Lat, Airport.Lon, St.GateLat, St.GateLon) - S.Nose, F);
			FStandInfo& Si = StandInfo[K];
			Si.Board = S.Nose + F * (GateAhead > 8.0 ? FMath::Min(GateAhead - 1.0, 45.0) : 15.0);
			Si.BoardZ = S.Code >= 'E' ? 8.0 : 6.0;
			AddBox(Roofs, Si.Board, R, 3.4, 0.4, Si.BoardZ - 1.3, Si.BoardZ + 1.3, FLinearColor(0.012f, 0.012f, 0.014f));
			AddBox(Roofs, Si.Board + F * 0.35, R, 0.25, 0.25, -1.0, Si.BoardZ - 1.3, FLinearColor(0.25f, 0.25f, 0.25f));
		}
		if (St.bHasGate)
		{
			const double GateAlong = FVector2D::DotProduct(Geo::ToLocal(Airport.Lat, Airport.Lon, St.GateLat, St.GateLon) - S.Nose, F);
			const double Half = S.Pitch > 0 ? S.Pitch / 2 : CS / 2 + 6.0;
			if (GateAlong > 14.0)
			{
				for (const double X : { -(GateAlong - 3.0), -(GateAlong - 11.0) })
				{
					Lines.Band(P(X, -Half), P(X, Half), 0.1, -0.04, RoadWhite);
				}
				for (double Y = -Half; Y < Half - 1.0; Y += 6.0)
				{
					Lines.Band(P(-(GateAlong - 7.0), Y), P(-(GateAlong - 7.0), FMath::Min(Y + 3.0, Half)), 0.08, -0.04, RoadWhite);
				}
			}
		}
	}

	// Apron floodlights. Where a stand has a jet bridge, the lamp hangs on the terminal wall over the
	// bridge's root, 9 m above the bridge floor, aimed down the stand. Elsewhere a mast goes at
	// the head of the stand, ahead of the noses, if that spot is clear of stands, their lead-in lines,
	// taxiways, bridges and the runways' transitional surface. A mast on the tarmac between two stands
	// stood against the wing of the bigger aircraft, so none goes there now. Nor does one stand in the
	// open apron or between it and a taxiway, where it shone at the terminal from behind the aircraft.
	for (USpotLightComponent* F : Floods)
	{
		if (F)
		{
			F->DestroyComponent();
		}
	}
	Floods.Reset();
	{
		TArray<FVector2D> Masts;
		auto InPoly = [](const TArray<FVector2D>& P, const FVector2D& X)
		{
			bool bIn = false;
			for (int32 I = 0, J = P.Num() - 1; I < P.Num(); J = I++)
			{
				if ((P[I].Y > X.Y) != (P[J].Y > X.Y) && X.X < (P[J].X - P[I].X) * (X.Y - P[I].Y) / (P[J].Y - P[I].Y) + P[I].X)
				{
					bIn = !bIn;
				}
			}
			return bIn;
		};
		auto InsideBuilding = [&](const FVector2D& X)
		{
			return BuildingOutlines.ContainsByPredicate([&](const TArray<FVector2D>& P) { return InPoly(P, X); });
		};
		// Lamps are LED white, neutral or the older sodium orange, one kind to an airport.
		static const FLinearColor Lamps[] = { FLinearColor(1.0f, 0.93f, 0.82f), FLinearColor(1.0f, 0.86f, 0.68f), FLinearColor(1.0f, 0.93f, 0.82f), FLinearColor(1.0f, 0.74f, 0.45f) };
		const FLinearColor Lamp0 = Lamps[GetTypeHash(Icao) % UE_ARRAY_COUNT(Lamps)];
		auto AddFlood = [&](const FVector3d& Lamp, const FVector3d& Target, float Cone, float RadiusM = 175.0f)
		{
			USpotLightComponent* Fl = NewObject<USpotLightComponent>(this);
			Fl->SetupAttachment(Mesh);
			Fl->RegisterComponent();
			Fl->SetRelativeLocation(Lamp);
			Fl->SetWorldRotation(GetActorTransform().TransformVector(Target - Lamp).Rotation());
			// An even pool, as a row of lamps aimed near and far gives. With the inverse square of the
			// distance the jet bridge under the lamp burned out and the stand's far end stayed black.
			Fl->SetUseInverseSquaredFalloff(false);
			Fl->SetLightFalloffExponent(3.0f);
			Fl->SetIntensity(0.0f);
			Fl->SetLightColor(Lamp0);
			Fl->SetAttenuationRadius(RadiusM * 100.0f);
			// Big airports have hundreds: the far ones fade out, and their lamps still show.
			Fl->MaxDrawDistance = 1400000.0f;
			Fl->MaxDistanceFadeRange = 400000.0f;
			Fl->SetOuterConeAngle(Cone);
			Fl->SetInnerConeAngle(Cone * 0.15f);   // fades all the way out, or the pools show as scallops
			Fl->SetCastShadows(false);
			Fl->SetVisibility(false);
			Floods.Add(Fl);
		};
		constexpr int32 MaxFloods = 800;
		// The way in to each stand, where a tail swings on the turn.
		TArray<TPair<FVector2D, FVector2D>> StandSegs;
		for (const FStandInfo& S : StandInfo)
		{
			StandSegs.Add({ S.Nose, S.Nose - S.Fwd * (FStand::CodeLengthM(S.Code) + 45.0) });
		}
		// Whether a mast at C would have a taxiway or runway at its back, or stand out on the tarmac
		// with no building close behind it.
		auto BackIsOpen = [&](const FVector2D& C, const FVector2D& Face)
		{
			bool bWall = false;
			for (double D = 5.0; D <= 150.0 && !bWall; D += 5.0)
			{
				const FVector2D X = C - Face * D;
				bWall = InsideBuilding(X);
				if (!bWall && (NearAny(X, TaxiSegs, 20.0) || NearAny(X, RunwayAxes, 40.0) || (D > 50.0 && InsideApron(C))))
				{
					return true;
				}
			}
			return !bWall && InsideApron(C);
		};
		// A mast at C up to MaxH high with its lamps turned towards Face, if it clears everything and
		// stands Apart metres from the next.
		auto AddMast = [&](const FVector2D& C, const FVector2D& Face, double MaxH, double MinH, double Apart, double TaxiClear)
		{
			double RunwayDist = TNumericLimits<double>::Max();
			for (const TPair<FVector2D, FVector2D>& Ax : RunwayAxes)
			{
				RunwayDist = FMath::Min(RunwayDist, SegDist(C, Ax));
			}
			// Under the transitional surface, rising 1 in 7 from 140 m off the centreline.
			const double MastH = FMath::Min(MaxH, (RunwayDist - 140.0) / 7.0 - 1.0);
			if (MastH < MinH || Masts.ContainsByPredicate([&](const FVector2D& Mast) { return FVector2D::Distance(Mast, C) < Apart; })
				|| InStand(C, 14.0) || NearAny(C, StandSegs, 20.0) || NearAny(C, TaxiSegs, TaxiClear) || NearAny(C, BridgeSegs, 12.0) || InsideBuilding(C) || BackIsOpen(C, Face))
			{
				return;
			}
			Masts.Add(C);
			const FVector2D R(Face.Y, -Face.X);
			AddBox(Roofs, C, Face, 0.5, 0.5, -1.0, MastH, FLinearColor(0.25f, 0.25f, 0.25f));
			AddBox(Roofs, C, R, 4.0, 0.8, MastH, MastH + 0.8, FLinearColor(0.2f, 0.2f, 0.2f));
			for (const double Side : { -1.3, 0.0, 1.3 })
			{
				Light(White, World(C + R * Side + Face * 0.4, MastH + 0.1), 0.45);
			}
			AddFlood(World(C + Face * 0.5, MastH - 0.2), World(C + Face * MastH * 1.2, 0.0), 78.0f);
		};
		for (int32 K = 0; K < StandInfo.Num() && Floods.Num() < MaxFloods; ++K)
		{
			const FStandInfo& S = StandInfo[K];
			if (S.Code == 'A' || S.bOrphan)
			{
				continue;
			}
			const FVector2D F = S.Fwd, R(F.Y, -F.X);
			const double CL = FStand::CodeLengthM(S.Code);
			const FVector2D StandMid = S.Nose - F * (CL * 0.45);
			if (!S.Bridges.IsEmpty() && JetBridges.IsValidIndex(S.Bridges[0]))
			{
				// On the terminal: a bracket and lamp head on the wall, a metre out from the bridge's root.
				const FBridge& Br = JetBridges[S.Bridges[0]];
				const FVector2D Out = (StandMid - Br.Gate).GetSafeNormal();
				const FVector2D At = Br.Gate + Out * 1.0;
				const double H = Br.Floor0 + 9.0;
				AddBox(Roofs, At, Out, 0.9, 0.5, H - 0.35, H + 0.35, FLinearColor(0.18f, 0.18f, 0.18f));
				Light(White, World(At + Out * 0.3, H - 0.4), 0.45);
				AddFlood(World(At + Out * 0.4, H - 0.5), World(StandMid, 0.0), 72.0f);
				Floods.Last()->SetLightFalloffExponent(1.8f);   // it lights the stand alone, out to the tail
				continue;
			}
			const double Half = S.Pitch > 0 ? S.Pitch / 2 : FStand::CodeSpanM(S.Code) / 2 + 6.0;
			for (const double Ahead : { 19.0, 28.0 })
			{
				AddMast(S.Nose + F * Ahead + R * Half, -F, 25.0, 12.0, 50.0, 45.0);
			}
		}
		// Hangars light the ground in front of them from lamps over the doors, on the sides that face an
		// apron or a taxiway (many small airfields have no aprons mapped). So do terminals, where no jet
		// bridge's lamp is near, and any other building right on an apron, such as a cargo shed.
		for (const FPavement& Pv : Airport.Pavements)
		{
			if (Pv.Kind != FPavement::EKind::Building || Pv.bHouse || Pv.HeightM < 4.0 || Pv.MinHeightM > 0.5 || Pv.LonLat.Num() < 4)
			{
				continue;
			}
			TArray<FVector2D> P;
			double Area = 0;
			for (const FVector2D& LL : Pv.LonLat)
			{
				P.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
			}
			for (int32 K = 0; K < P.Num(); ++K)
			{
				Area += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]) / 2;
			}
			// Over the doors on a hangar, which reach nearly to the eaves.
			const bool bHangar = Pv.Use == FPavement::EUse::Hangar, bOther = !bHangar && Pv.Use != FPavement::EUse::Terminal;
			const double LampH = bHangar ? FMath::Min(Pv.HeightM - 0.35, 20.0) : FMath::Min(Pv.HeightM - 0.8, 11.0);
			for (int32 K = 0; K < P.Num() && Floods.Num() < MaxFloods; ++K)
			{
				const FVector2D A = P[K], D = P[(K + 1) % P.Num()] - A;
				const double Len = D.Size();
				const FVector2D Face = FVector2D(D.Y, -D.X) / FMath::Max(Len, 0.01) * (Area > 0 ? 1.0 : -1.0), At = A + D / 2 + Face * (bHangar ? 1.0 : 0.5);
				if (Len < 14.0 || InsideBuilding(At + Face * 9.0) || !(InsideApron(At + Face * 9.0) || (!bOther && NearAny(At + Face * 25.0, TaxiSegs, 30.0)))
					|| NearAny(At, BridgeSegs, 40.0)
					|| Masts.ContainsByPredicate([&](const FVector2D& Mast) { return FVector2D::Distance(Mast, At) < 45.0; }))
				{
					continue;
				}
				Masts.Add(At);
				AddBox(Roofs, At, Face, 0.8, 0.5, LampH - 0.15, LampH + 0.15, FLinearColor(0.18f, 0.18f, 0.18f));
				Light(White, World(At + Face * 0.3, LampH - 0.25), 0.35);
				AddFlood(World(At + Face * 0.5, LampH - 0.3), World(At + Face * LampH * 1.3, 0.0), 78.0f, 90.0f);
			}
		}
		const int32 OnWalls = Floods.Num();
		// Aprons with no stands mapped (cargo, maintenance, small airfields) get masts round their
		// edges, shorter where the airport is small.
		const bool bBigField = Airport.Runways.ContainsByPredicate([](const FRunway& R) { return R.WidthM >= 45; });
		for (const TArray<FVector2D>& Poly : ApronOutlines)
		{
			double Area = 0;
			for (int32 K = 0; K < Poly.Num(); ++K)
			{
				Area += FVector2D::CrossProduct(Poly[K], Poly[(K + 1) % Poly.Num()]) / 2;
			}
			if (FMath::Abs(Area) < 1500.0 || StandInfo.ContainsByPredicate([&](const FStandInfo& S) { return S.Code != 'A' && InPoly(Poly, S.Nose - S.Fwd * 15.0); }))
			{
				continue;
			}
			double Next = 20.0;
			for (int32 K = 0; K < Poly.Num() && Floods.Num() < MaxFloods; ++K)
			{
				const FVector2D A = Poly[K], D = Poly[(K + 1) % Poly.Num()] - A;
				const double Len = D.Size();
				const FVector2D U = D / FMath::Max(Len, 0.01), In = FVector2D(-U.Y, U.X) * (Area > 0 ? 1.0 : -1.0);
				for (; Next < Len; Next += 30.0)
				{
					// Aprons are often mapped in pieces, and the edge between two is open tarmac.
					const FVector2D C = A + U * Next - In * 3.0;
					if (InsideApron(C) || InsideApron(C - In * 12.0))
					{
						continue;
					}
					AddMast(C, In, bBigField ? 22.0 : 12.0, 7.0, bBigField ? 85.0 : 60.0, bBigField ? 28.0 : 16.0);
				}
				Next -= Len;
			}
		}
		UE_LOG(LogTemp, Log, TEXT("%s: %d of the floodlights are masts on apron edges"), *Icao, Floods.Num() - OnWalls);
	}

	// Where gates are close together their pools overlap, so each lamp is dimmer.
	FloodShare.Reset();
	for (const USpotLightComponent* F : Floods)
	{
		double Near = 0;
		for (const USpotLightComponent* G : Floods)
		{
			Near += FMath::Max(1.0 - FVector::Dist(F->GetRelativeLocation(), G->GetRelativeLocation()) / 9000.0, 0.0);
		}
		FloodShare.Add(float(1.25 / FMath::Max(Near, 1.25)));
	}
	UE_LOG(LogTemp, Log, TEXT("%s: %d apron floodlights"), *Icao, Floods.Num());

	// Parked airliners at the departure airport (-Airport=, default KSFO), unless -NoParked: the
	// type that fits each stand, with its bridges docked, and either just the GPU and cones or a
	// whole turnaround of vehicles round it.
	for (USkeletalMeshComponent* P : Parked)
	{
		if (P)
		{
			P->DestroyComponent();
		}
	}
	Parked.Reset();
	int32 NumVehicles = 0;
	TMap<FString, int32> ParkedTypes;
	FString PlayerGate;
	FParse::Value(FCommandLine::Get(), TEXT("Gate="), PlayerGate);
	for (int32 K = 0; K < Airport.Stands.Num(); ++K)
	{
		const FStand& St = Airport.Stands[K];
		const FStandInfo& S = StandInfo[K];
		if (S.bOrphan)
		{
			continue;
		}
		const uint32 Hash = GetTypeHash(St.Ref);
		const FAircraftType* Here = ParkedType(Airport, St);
		if (!Here)
		{
			// Spare equipment beside terminal stands, outside the restraint line and clear of the
			// bridges and the stand beside it: a cart train or a tug at about every second stand.
			const double CS = FStand::CodeSpanM(S.Code), Half = S.Pitch > 0 ? S.Pitch / 2 : CS / 2 + 6.0, Y = Half - 3.5;
			if (St.bHasGate && S.Code != 'A' && Y > 0.06 * CS + 7.5 && Hash % 5 < 3 && !(IsDeparture(Airport) && St.Ref.Equals(PlayerGate, ESearchCase::IgnoreCase)))
			{
				const FVector2D R(S.Fwd.Y, -S.Fwd.X);
				const FlightGse::FSpot Spot{ Hash % 5 == 0 ? FlightGse::EKind::Tug : FlightGse::EKind::CartTrain, S.Nose - S.Fwd * (Hash % 5 == 0 ? -1.0 : 5.0) + R * Y, S.Fwd };
				if (!NearAny(Spot.At, BridgeSegs, 5.0))
				{
					FlightGse::AddVehicle(Roofs, Spot);
					++NumVehicles;
				}
			}
			continue;
		}
		const FAircraftType& T = *Here;
		USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *T.Mesh);
		if (!Model)
		{
			continue;
		}
		ParkedTypes.FindOrAdd(T.Id)++;
		const FVector At = World(S.Nose, 0.0), Ahead = World(S.Nose + S.Fwd * 20.0, 0.0);
		USkeletalMeshComponent* P = NewObject<USkeletalMeshComponent>(this);
		P->SetupAttachment(Mesh);
		P->SetSkinnedAssetAndUpdate(Model);
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->SetComponentTickEnabled(false);   // parked: the reference pose, gear down, nothing moving
		P->bRenderStatic = true;             // drawn like a static mesh, with no skinning each frame
		P->SetCachedMaxDrawDistance(800000.0f);
		P->SetCastShadow(false);             // dozens of extra shadow casters cost too much frame time
		P->SetRelativeLocationAndRotation(At, FRotator(0, (Ahead - At).Rotation().Yaw, 0));
		P->RegisterComponent();
		Parked.Add(P);
		for (const int32 B : S.Bridges)
		{
			FBridge& Br = JetBridges[B];
			if (DockPose(S.Nose, S.Fwd, T, Br.Door, Br.Gate, Br.DockCab, Br.DockDir, Br.DockFloor))
			{
				Br.T = Br.Target = 1.0;
			}
		}
		for (const FlightGse::FSpot& Spot : FlightGse::ServiceSpots(T, S.Nose, S.Fwd, Hash % 100 < 40))
		{
			FlightGse::AddVehicle(Roofs, Spot);
			++NumVehicles;
		}
	}
	if (!Parked.IsEmpty())
	{
		FString Mix;
		for (const TPair<FString, int32>& Kv : ParkedTypes)
		{
			Mix += FString::Printf(TEXT(" %d %s"), Kv.Value, *Kv.Key);
		}
		UE_LOG(LogTemp, Log, TEXT("%s: %d parked airliners (%s), %d service vehicles"), *Icao, Parked.Num(), *Mix.TrimStart(), NumVehicles);
	}
	{
		int32 Codes[6] = {};
		for (const FStandInfo& S : StandInfo)
		{
			Codes[FMath::Clamp(int32(S.Code - 'A'), 0, 5)]++;
		}
		UE_LOG(LogTemp, Log, TEXT("%s: %d stands, code A %d, C %d, D %d, E %d, F %d; %d jet bridges"), *Icao, StandInfo.Num(), Codes[0], Codes[2], Codes[3], Codes[4], Codes[5], JetBridges.Num());
	}
	SetUpApronTraffic();
	UE_LOG(LogTemp, Log, TEXT("%s: lead-in lines and stop bars on %d of %d stands%s"), *Icao, PaintedStands, StandInfo.Num(), Airport.bVectorPavements ? TEXT(" (vector tile stand-in)") : TEXT(""));

	// Runway distance remaining signs on the runways jets use: every 1,000 ft on the left of a pilot
	// rolling from end 0, white numbers on black giving the thousands of feet left, with the back
	// face giving them for the other way. None where a taxiway joins.
	int32 NumDistanceSigns = 0;
	int32 NumWindsocks = 0;
	for (int32 Ri = 0; Ri < Airport.Runways.Num(); ++Ri)
	{
		const FRunway& R = Airport.Runways[Ri];
		if (R.WidthM < 30 || R.LengthM < 1500)
		{
			continue;
		}
		const FVector2D R0 = RunwayAxes[Ri].Key, U = (RunwayAxes[Ri].Value - R0).GetSafeNormal();
		const double Len = FVector2D::Distance(R0, RunwayAxes[Ri].Value);
		const FVector2D Left(-U.Y, U.X);
		for (int32 N = 1; Len - N * 304.8 > 150.0; ++N)
		{
			const double T = Len - N * 304.8;
			const FVector2D At = R0 + U * T + Left * (R.WidthM / 2 + 18.0);
			if (NearAny(At, TaxiSegs, 40.0))
			{
				continue;
			}
			const int32 Back = FMath::RoundToInt32(T / 304.8);
			FSignSpot Spot{ At, -U, {} };
			Spot.Panels.Add({ FString::FromInt(N), FSignPanel::Distance, Back >= 1 ? FString::FromInt(Back) : FString(TEXT(" ")) });
			SignSpots.Add(MoveTemp(Spot));
			++NumDistanceSigns;
		}
	}

	// Fire stations (ARFF): the mapped ones get red bay doors on the wall facing the nearest runway and
	// two or three fire trucks out in front. Airports with a runway of 2,400 m or more and none
	// mapped get a station of their own 250 m to one side of the longest runway's midpoint, so the
	// trucks can reach either end quickly.
	int32 NumFireTrucks = 0;
	{
		const FLinearColor DoorRed(0.5f, 0.03f, 0.02f), StationWall(0.5f, 0.48f, 0.44f);
		auto NearestAxisPoint = [&](const FVector2D& X)
		{
			FVector2D Best = X;
			double BestD = 1e12;
			for (const TPair<FVector2D, FVector2D>& Ax : RunwayAxes)
			{
				const FVector2D D = Ax.Value - Ax.Key;
				const FVector2D Q = Ax.Key + D * FMath::Clamp(FVector2D::DotProduct(X - Ax.Key, D) / FMath::Max(D.SizeSquared(), 1e-6), 0.0, 1.0);
				if (FVector2D::Distance(X, Q) < BestD)
				{
					BestD = FVector2D::Distance(X, Q);
					Best = Q;
				}
			}
			return Best;
		};
		auto Equip = [&](const FVector2D& DoorMid, const FVector2D& Out, const FVector2D& Along, double WallLen, double Height)
		{
			// Bay doors 4.5 m wide and up to 5 m tall, then the trucks 9 m out, noses to the runway.
			const int32 Bays = FMath::Clamp(int32(WallLen / 6.0), 1, 4);
			for (int32 K = 0; K < Bays; ++K)
			{
				const FVector2D At = DoorMid + Along * ((K - (Bays - 1) / 2.0) * 6.0) + Out * 0.06;
				AddBox(Roofs, At, Along, 4.5, 0.1, 0.0, FMath::Min(5.0, Height - 1.0), DoorRed);
				if (K < 3)
				{
					FlightGse::AddVehicle(Roofs, { FlightGse::EKind::FireTruck, At + Out * 9.0, Out });
					++NumFireTrucks;
					if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
					{
						UE_LOG(LogTemp, Log, TEXT("FIRETRUCK at world %s"), *GetActorTransform().TransformPosition(World(At + Out * 9.0, 0.0)).ToString());
					}
				}
			}
		};
		for (const FFireStation& Fs : FireStations)
		{
			FVector2D Mid = FVector2D::ZeroVector;
			for (const FVector2D& X : Fs.Outline)
			{
				Mid += X / Fs.Outline.Num();
			}
			const FVector2D ToRunway = (NearestAxisPoint(Mid) - Mid).GetSafeNormal();
			// The longest wall that faces the runway takes the doors.
			int32 BestK = -1;
			double BestScore = 0;
			for (int32 K = 0; K < Fs.Outline.Num(); ++K)
			{
				const FVector2D A = Fs.Outline[K], B = Fs.Outline[(K + 1) % Fs.Outline.Num()];
				FVector2D N((B - A).Y, -(B - A).X);
				N.Normalize();
				if (FVector2D::DotProduct(N, (A + B) / 2 - Mid) < 0)
				{
					N = -N;
				}
				const double Score = FVector2D::Distance(A, B) * FVector2D::DotProduct(N, ToRunway);
				if (Score > BestScore)
				{
					BestScore = Score;
					BestK = K;
				}
			}
			if (BestK >= 0)
			{
				const FVector2D A = Fs.Outline[BestK], B = Fs.Outline[(BestK + 1) % Fs.Outline.Num()];
				FVector2D N((B - A).Y, -(B - A).X);
				N.Normalize();
				if (FVector2D::DotProduct(N, (A + B) / 2 - Mid) < 0)
				{
					N = -N;
				}
				Equip((A + B) / 2, N, (B - A).GetSafeNormal(), FVector2D::Distance(A, B), Fs.HeightM);
			}
		}
		int32 Longest = -1;
		for (int32 Ri = 0; Ri < Airport.Runways.Num(); ++Ri)
		{
			if (Airport.Runways[Ri].LengthM >= 2400 && (Longest < 0 || Airport.Runways[Ri].LengthM > Airport.Runways[Longest].LengthM))
			{
				Longest = Ri;
			}
		}
		if (FireStations.IsEmpty() && Longest >= 0)
		{
			const FVector2D R0 = RunwayAxes[Longest].Key, R1 = RunwayAxes[Longest].Value;
			const FVector2D U = (R1 - R0).GetSafeNormal(), Left(-U.Y, U.X);
			bool bPlaced = false;
			for (const double Along : { 0.0, -300.0, 300.0, -600.0, 600.0 })
			{
				for (const double Side : { 250.0, -250.0, 320.0, -320.0 })
				{
					const FVector2D C = (R0 + R1) / 2 + U * Along + Left * Side;
					const FVector2D Out = (Side > 0 ? -Left : Left);
					bool bClear = !NearAny(C, TaxiSegs, 60.0) && !InsideApron(C);
					for (const TPair<FVector2D, FVector2D>& Ax : RunwayAxes)
					{
						bClear &= SegDist(C, Ax) > 200.0;
					}
					if (bClear)
					{
						// A 36 by 22 m hall, 8 m tall, with a lower office block behind.
						AddBox(Roofs, C, U, 36.0, 22.0, -0.5, 8.0, StationWall);
						AddBox(Roofs, C - Out * 17.0, U, 24.0, 12.0, -0.5, 5.0, StationWall * 0.9f);
						Equip(C + Out * 11.0, Out, U, 36.0, 8.0);
						bPlaced = true;
						break;
					}
				}
				if (bPlaced)
				{
					break;
				}
			}
		}
	}

	// Helipads: a 22 m concrete disc with a white ring and a white H facing north, and green lights
	// round the edge. Pads inside a building's outline are on its roof, so they are left out.
	int32 NumHelipads = 0;
	for (const FVector2D& LL : Airport.Helipads)
	{
		const FVector2D C = Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X);
		const bool bOnRoof = BuildingOutlines.ContainsByPredicate([&](const TArray<FVector2D>& Poly)
		{
			bool bIn = false;
			for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
			{
				if ((Poly[I].Y > C.Y) != (Poly[J].Y > C.Y) && C.X < (Poly[J].X - Poly[I].X) * (C.Y - Poly[I].Y) / (Poly[J].Y - Poly[I].Y) + Poly[I].X)
				{
					bIn = !bIn;
				}
			}
			return bIn;
		});
		if (bOnRoof)
		{
			continue;
		}
		Surface.Disc(C, 11.0, -0.07, ApronConcrete);
		for (int32 K = 0; K < 36; ++K)
		{
			const double A0 = K * UE_DOUBLE_TWO_PI / 36, A1 = (K + 1) * UE_DOUBLE_TWO_PI / 36;
			Lines.Band(C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * 9.0, C + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * 9.0, 0.25, -0.04, RoadWhite);
		}
		PaintText(TEXT("H"), C, FVector2D(0, 1), 6.0, 0.9, RoadWhite);
		for (int32 K = 0; K < 8; ++K)
		{
			const double A = K * UE_DOUBLE_TWO_PI / 8;
			Light(Green, World(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 10.5, 0.25), 0.18);
		}
		++NumHelipads;
	}
	if (Airport.Helipads.Num())
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d helipads (%d on roofs left out)"), *Icao, NumHelipads, Airport.Helipads.Num() - NumHelipads);
	}

	// Blast fences behind runway ends that sit close to the airport's boundary, where jet blast
	// from a take-off would otherwise reach the road or houses past the fence: a 3.6 m screen of
	// panels stepping back towards the runway, 60 m or more behind the end and 20 m inside the
	// boundary.
	int32 NumBlastFences = 0;
	int32 NumRoadPieces = 0;
	if (Airport.Boundary.Num())
	{
		auto InsideBoundary = [&](const FVector2D& X)
		{
			bool bIn = false;
			for (const TArray<FVector2D>& Ring : Airport.Boundary)
			{
				TArray<FVector2D> Local;
				for (const FVector2D& LL : Ring)
				{
					Local.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
				}
				for (int32 I = 0, J = Local.Num() - 1; I < Local.Num(); J = I++)
				{
					if ((Local[I].Y > X.Y) != (Local[J].Y > X.Y) && X.X < (Local[J].X - Local[I].X) * (X.Y - Local[I].Y) / (Local[J].Y - Local[I].Y) + Local[I].X)
					{
						bIn = !bIn;
					}
				}
			}
			return bIn;
		};
		const FLinearColor Panel(0.32f, 0.33f, 0.34f), Frame(0.2f, 0.2f, 0.21f);
		for (int32 Ri = 0; Ri < Airport.Runways.Num(); ++Ri)
		{
			const FRunway& R = Airport.Runways[Ri];
			if (R.LengthM < 1500)
			{
				continue;
			}
			for (int32 E = 0; E < 2; ++E)
			{
				const FVector2D End = E == 0 ? RunwayAxes[Ri].Key : RunwayAxes[Ri].Value, Other = E == 0 ? RunwayAxes[Ri].Value : RunwayAxes[Ri].Key;
				const FVector2D Back = (End - Other).GetSafeNormal(), Across(-Back.Y, Back.X);
				double OutAt = -1;
				for (double D = 60.0; D <= 320.0; D += 10.0)
				{
					if (!InsideBoundary(End + Back * D))
					{
						OutAt = D;
						break;
					}
				}
				const double At = OutAt - 20.0;
				if (OutAt < 0 || At < 60.0 || NearAny(End + Back * At, TaxiSegs, 30.0))
				{
					continue;
				}
				const FVector2D C = End + Back * At;
				const double Half = R.WidthM / 2 + 20.0;
				for (double Y = -Half; Y < Half; Y += 4.0)
				{
					const FVector2D P = C + Across * (Y + 2.0);
					for (int32 K = 0; K < 3; ++K)
					{
						AddBox(Roofs, P - Back * (0.35 * K), Across, 3.9, 0.08, 1.2 * K, 1.2 * (K + 1), Panel);
					}
					AddBox(Roofs, P + Across * 2.0, Back, 1.2, 0.15, -0.3, 3.6, Frame);
				}
				++NumBlastFences;
				if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
				{
					UE_LOG(LogTemp, Log, TEXT("BLASTFENCE %s at world %s"), *R.Ends[E].Ident, *GetActorTransform().TransformPosition(World(C, 0.0)).ToString());
				}
			}
		}
	}
	UE_LOG(LogTemp, Log, TEXT("%s: %d blast fences"), *Icao, NumBlastFences);

	// Windsocks 150 m in from each runway end, well left of the runway for a pilot landing there,
	// and a third near the middle of runways of 2,400 m or more, orange and white, blowing downwind (-Wind=from/knots) and fully out at 15 knots, with a light.
	{
		double WindFrom = 270, WindKts = 0;
		if (FString Wind, From, Speed; FParse::Value(FCommandLine::Get(), TEXT("Wind="), Wind) && Wind.Split(TEXT("/"), &From, &Speed))
		{
			WindFrom = FCString::Atod(*From);
			WindKts = FCString::Atod(*Speed);
		}
		const double To = FMath::DegreesToRadians(WindFrom + 180.0);
		const FVector2D Downwind(FMath::Sin(To), FMath::Cos(To));
		const double Droop = FMath::DegreesToRadians((1.0 - FMath::Clamp(WindKts / 15.0, 0.0, 1.0)) * 72.0);
		const FLinearColor SockOrange(0.85f, 0.1f, 0.005f), SockWhite(0.6f, 0.6f, 0.58f), Pole(0.3f, 0.3f, 0.3f);
		for (int32 Ri = 0; Ri < Airport.Runways.Num(); ++Ri)
		{
			const FRunway& R = Airport.Runways[Ri];
			const double Len = FVector2D::Distance(RunwayAxes[Ri].Key, RunwayAxes[Ri].Value);
			for (int32 E = 0; E < (Len >= 2400.0 ? 3 : 2); ++E)
			{
				// E 2 is the middle one, measured from the first end like the first.
				const FVector2D End = E != 1 ? RunwayAxes[Ri].Key : RunwayAxes[Ri].Value, Other = E != 1 ? RunwayAxes[Ri].Value : RunwayAxes[Ri].Key;
				const FVector2D U = (Other - End).GetSafeNormal(), Left(-U.Y, U.X);
				// The first spot clear of taxiways, trying further along and nearer the runway.
				FVector2D Base;
				bool bFound = false;
				const double Mid = Len / 2;
				const TArray<double> Alongs = E == 2 ? TArray<double>{ Mid, Mid - 250.0, Mid + 250.0 } : TArray<double>{ 150.0, 450.0, 600.0 };
				for (const double Along : Alongs)
				{
					for (const double Side : { 110.0, 80.0, 140.0, 60.0 })
					{
						Base = End + U * Along + Left * (R.WidthM / 2 + Side);
						if (!NearAny(Base, TaxiSegs, 40.0))
						{
							bFound = true;
							break;
						}
					}
					if (bFound)
					{
						break;
					}
				}
				if (!bFound)
				{
					continue;
				}
				++NumWindsocks;
				if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
				{
					UE_LOG(LogTemp, Log, TEXT("WINDSOCK %s at world %s"), E == 2 ? *(R.Ends[0].Ident + TEXT(" middle")) : *R.Ends[E].Ident, *GetActorTransform().TransformPosition(World(Base, 0.0)).ToString());
				}
				AddBox(Roofs, Base, U, 0.2, 0.2, -0.5, 6.3, Pole);
				for (int32 K = 0; K < 5; ++K)
				{
					const double S0 = K * 0.75, S1 = S0 + 0.75, W = 0.9 - K * 0.1;
					const FVector2D A = Base + Downwind * (0.2 + S0 * FMath::Cos(Droop)), B = Base + Downwind * (0.2 + S1 * FMath::Cos(Droop));
					FlightGse::AddBeam(Roofs, A, 6.0 - S0 * FMath::Sin(Droop) - W / 2, B, 6.0 - S1 * FMath::Sin(Droop) - W / 2, W, W, K % 2 ? SockWhite : SockOrange);
				}
				Light(White, World(Base, 6.6), 0.3);
			}
		}
	}

	Stage(TEXT("stands and buildings"));
	// The perimeter fence along the aerodrome's mapped outline: 2.4 m posts every 3 m with a top rail
	// and three strands, left open where the outline crosses a runway strip or a taxiway (a gate).
	int32 NumFencePosts = 0;
	{
		const FLinearColor FenceGrey(0.32f, 0.33f, 0.33f);
		const FLinearColor PerimeterRoad(0.06f, 0.06f, 0.062f, 0.5f);
		// The landside of a terminal has streets of its own in the photo, not this road.
		TArray<FBox2D> BuildingBoxes;
		for (const FPavement& Pv : Airport.Pavements)
		{
			if (Pv.Kind == FPavement::EKind::Building)
			{
				FBox2D Box(ForceInit);
				for (const FVector2D& LL : Pv.LonLat)
				{
					Box += Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X);
				}
				BuildingBoxes.Add(Box.ExpandBy(25.0));
			}
		}
		auto ByBuilding = [&](const FVector2D& X) { return BuildingBoxes.ContainsByPredicate([&](const FBox2D& Box) { return Box.IsInside(X); }); };
		for (const TArray<FVector2D>& Ring : Airport.Boundary)
		{
			TArray<FVector2D> P;
			for (const FVector2D& LL : Ring)
			{
				P.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
			}
			// Only the taxiways near the stretch of fence being built; an airfield has thousands.
			TArray<TPair<FVector2D, FVector2D>> NearSegs;
			auto Open = [&](const FVector2D& X)
			{
				return NearAny(X, NearSegs, 25.0) || RunwayAxes.ContainsByPredicate([&](const TPair<FVector2D, FVector2D>& Ax) { return SegDist(X, Ax) < 150.0; });
			};
			// The perimeter road runs 9 m inside the fence, on the side the outline turns towards.
			double Area2 = 0;
			for (int32 K = 0; K + 1 < P.Num(); ++K)
			{
				Area2 += FVector2D::CrossProduct(P[K], P[K + 1]);
			}
			const double Inward = Area2 > 0 ? 1.0 : -1.0;
			// A stretch under 200 m leads nowhere and reads as a stray dark bar, so it is left out.
			TArray<TPair<FVector2D, FVector2D>> Road;
			auto LayRoad = [&]()
			{
				double Total = 0;
				for (const TPair<FVector2D, FVector2D>& Piece : Road)
				{
					Total += FVector2D::Distance(Piece.Key, Piece.Value);
				}
				if (Total >= 200.0)
				{
					for (const TPair<FVector2D, FVector2D>& Piece : Road)
					{
						Surface.Band(Piece.Key, Piece.Value, 3.0, -0.12, PerimeterRoad);
						Surface.Disc(Piece.Key, 3.0, -0.12, PerimeterRoad);
						++NumRoadPieces;
					}
				}
				Road.Reset();
			};
			for (int32 K = 0; K + 1 < P.Num() && NumFencePosts < 20000; ++K)
			{
				const double Len = FVector2D::Distance(P[K], P[K + 1]);
				const FVector2D Dir = (P[K + 1] - P[K]) / FMath::Max(Len, 1e-6);
				const FVector2D In = FVector2D(-Dir.Y, Dir.X) * Inward;
				// Within 25 m of the fence or of the road 9 m inside it.
				const FBox2D Reach = FBox2D(FVector2D::Min(P[K], P[K + 1]), FVector2D::Max(P[K], P[K + 1])).ExpandBy(40.0);
				NearSegs.Reset();
				for (const TPair<FVector2D, FVector2D>& Seg : TaxiSegs)
				{
					if (Reach.Intersect(FBox2D(FVector2D::Min(Seg.Key, Seg.Value), FVector2D::Max(Seg.Key, Seg.Value))))
					{
						NearSegs.Add(Seg);
					}
				}
				{
					const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(Len / 20.0));
					for (int32 J = 0; J < Pieces; ++J)
					{
						const FVector2D A = P[K] + Dir * (Len * J / Pieces) + In * 9.0, Bp = P[K] + Dir * (Len * (J + 1) / Pieces) + In * 9.0;
						if (!Open(A) && !Open(Bp) && !InsideApron(A) && !InsideApron(Bp) && !ByBuilding((A + Bp) / 2))
						{
							Road.Add({ A, Bp });
						}
						else
						{
							LayRoad();
						}
					}
				}
				const int32 Bays = FMath::Max(1, FMath::RoundToInt32(Len / 3.0));
				bool bOpenNext = Open(P[K]);
				// The rail and strands run on over up to four bays (12 m) in one piece.
				int32 WireFrom = -1;
				auto Wires = [&](int32 To)
				{
					if (WireFrom >= 0 && To > WireFrom)
					{
						const FVector2D W0 = P[K] + Dir * (Len * WireFrom / Bays), W1 = P[K] + Dir * (Len * To / Bays);
						for (const double Z : { 0.6, 1.2, 1.8, 2.35 })
						{
							FlightGse::AddBeam(Roofs, W0, Z, W1, Z, Z > 2.3 ? 0.05 : 0.02, Z > 2.3 ? 0.05 : 0.02, FenceGrey);
						}
					}
					WireFrom = -1;
				};
				for (int32 B = 0; B < Bays; ++B)
				{
					const FVector2D A = P[K] + Dir * (Len * B / Bays), Bp = P[K] + Dir * (Len * (B + 1) / Bays);
					const bool bOpenHere = bOpenNext;
					bOpenNext = Open(Bp);
					if (bOpenHere || bOpenNext)
					{
						Wires(B);
						continue;
					}
					if (WireFrom >= 0 && B - WireFrom >= 4)
					{
						Wires(B);
					}
					if (WireFrom < 0)
					{
						WireFrom = B;
					}
					AddBox(Roofs, A, Dir, 0.07, 0.07, -3.0, 2.4, FenceGrey);   // down past the water where it follows a shore
					++NumFencePosts;
				}
				Wires(Bays);
			}
			LayRoad();
		}
	}

	Stage(TEXT("fence"));
	// ILS antennas for each end of runways 1,800 m or longer: the localizer array across
	// the centreline 300 m past the far end, and the glideslope mast 300 m in from the threshold and
	// 120 m to the side, on whichever side is clear of taxiways.
	int32 NumIls = 0;
	TArray<TArray<FVector2D>> CriticalAreas;   // the ILS critical areas, as corners in order
	auto Rectangle = [](const FVector2D& From, const FVector2D& Along, double Length, const FVector2D& Side, double Side0, double Side1)
	{
		return TArray<FVector2D>{ From + Side * Side0, From + Along * Length + Side * Side0, From + Along * Length + Side * Side1, From + Side * Side1 };
	};
	for (int32 Ri = 0; Ri < Airport.Runways.Num(); ++Ri)
	{
		const FRunway& R = Airport.Runways[Ri];
		if (R.WidthM < 30 || R.LengthM < 1800 || R.Surface != FRunway::ESurface::Paved)
		{
			continue;
		}
		const FLinearColor Frame(0.55f, 0.55f, 0.52f), Element(0.75f, 0.75f, 0.72f), Hut(0.62f, 0.6f, 0.55f), BandRed(0.6f, 0.02f, 0.01f), BandWhite(0.7f, 0.7f, 0.7f);
		for (int32 E = 0; E < 2; ++E)
		{
			const FVector2D Thr = E == 0 ? RunwayAxes[Ri].Key : RunwayAxes[Ri].Value, Far = E == 0 ? RunwayAxes[Ri].Value : RunwayAxes[Ri].Key;
			const FVector2D U = (Far - Thr).GetSafeNormal(), Left(-U.Y, U.X);
			// Localizer: 16 dipole masts on a frame 40 m wide, square to the runway.
			const FVector2D Loc = Far + U * 300.0;
			if (!NearAny(Loc, TaxiSegs, 30.0))
			{
				AddBox(Roofs, Loc, Left, 40.0, 0.4, 2.4, 2.7, Frame);
				for (int32 K = 0; K < 16; ++K)
				{
					const FVector2D At = Loc + Left * (-18.75 + K * 2.5);
					AddBox(Roofs, At, Left, 0.15, 0.15, -8.0, 2.4, Frame);   // down past the water where it stands in a bay
					AddBox(Roofs, At, Left, 0.25, 1.6, 2.7, 3.1, Element);
				}
				Light(Red, World(Loc + Left * 20.0, 2.9), 0.15);
				Light(Red, World(Loc - Left * 20.0, 2.9), 0.15);
				++NumIls;
				// Its critical area: 120 m wide, from the array 600 m back towards the runway.
				CriticalAreas.Add(Rectangle(Loc, -U, 600.0, Left, -60.0, 60.0));
			}
			// Glideslope: a 16 m mast in red and white bands with its hut.
			for (const double Side : { 1.0, -1.0 })
			{
				const FVector2D Gs = Thr + U * 300.0 + Left * Side * (R.WidthM / 2 + 120.0);
				if (NearAny(Gs, TaxiSegs, 40.0))
				{
					continue;
				}
				for (int32 K = 0; K < 8; ++K)
				{
					AddBox(Roofs, Gs, U, 0.5, 0.5, K * 2.0, K * 2.0 + 2.0, K % 2 ? BandWhite : BandRed);
				}
				AddBox(Roofs, Gs + U * 4.0, U, 2.5, 3.0, 0.0, 2.6, Hut);
				Light(Red, World(Gs, 16.4), 0.2);
				// Its critical area: 250 m out towards the approach, from 10 m outboard of the mast
				// to the runway's edge.
				CriticalAreas.Add(Rectangle(Gs, -U, 250.0, Left * -Side, -10.0, 120.0));
				break;
			}
		}
	}
	// ILS critical area holding positions: where a taxiway enters a critical area, a yellow ladder
	// across it (two lines with rungs between) and a red ILS sign on the pilot's left.
	int32 NumIlsHolds = 0;
	auto Cross = [](const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, double& T)
	{
		const FVector2D R = B - A, S = D - C;
		const double Den = FVector2D::CrossProduct(R, S);
		if (FMath::Abs(Den) < 1e-9)
		{
			return false;
		}
		T = FVector2D::CrossProduct(C - A, S) / Den;
		const double V = FVector2D::CrossProduct(C - A, R) / Den;
		return T >= 0.0 && T <= 1.0 && V >= 0.0 && V <= 1.0;
	};
	auto InArea = [](const TArray<FVector2D>& Poly, const FVector2D& P)
	{
		bool bIn = false;
		for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
		{
			if ((Poly[I].Y > P.Y) != (Poly[J].Y > P.Y) && P.X < Poly[J].X + (P.Y - Poly[J].Y) * (Poly[I].X - Poly[J].X) / (Poly[I].Y - Poly[J].Y))
			{
				bIn = !bIn;
			}
		}
		return bIn;
	};
	auto OnRunway = [&](const FVector2D& P)
	{
		for (int32 Ri = 0; Ri < RunwayAxes.Num(); ++Ri)
		{
			const FVector2D A = RunwayAxes[Ri].Key, Ax = RunwayAxes[Ri].Value - A;
			const double T = FVector2D::DotProduct(P - A, Ax) / Ax.SizeSquared();
			if (T > -0.02 && T < 1.02 && FMath::Abs(FVector2D::CrossProduct(Ax.GetSafeNormal(), P - A)) < Airport.Runways[Ri].WidthM / 2 + 80.0)
			{
				return true;
			}
		}
		return false;
	};
	for (const TArray<FVector2D>& Area : CriticalAreas)
	{
		for (const FNamedWay& Way : NamedWays)
		{
			for (int32 K = 0; K + 1 < Way.P.Num(); ++K)
			{
				for (int32 E = 0; E < Area.Num(); ++E)
				{
					double T;
					if (!Cross(Way.P[K], Way.P[K + 1], Area[E], Area[(E + 1) % Area.Num()], T))
					{
						continue;
					}
					const FVector2D X = FMath::Lerp(Way.P[K], Way.P[K + 1], T);
					// Facing into the area; holds next to a runway are covered by its holding position.
					FVector2D D = (Way.P[K + 1] - Way.P[K]).GetSafeNormal();
					if (!InArea(Area, X + D * 2.0))
					{
						D = -D;
					}
					if (OnRunway(X))
					{
						continue;
					}
					const FVector2D Across(-D.Y, D.X);
					const double Span = Way.HW * 1.1;
					for (const double Off : { -2.4, -1.2 })
					{
						Lines.Band(X + D * Off - Across * Span, X + D * Off + Across * Span, 0.15, -0.04, Yellow);
					}
					for (double S = -Span; S <= Span + 0.01; S += 1.5)
					{
						Lines.Band(X + D * -2.4 + Across * S, X + D * -1.2 + Across * S, 0.15, -0.04, Yellow);
					}
					FSignSpot Spot{ X - D * 2.0 + Across * (Way.HW + 9.0), -D, {} };
					Spot.Panels.Add({ TEXT("ILS"), FSignPanel::Mandatory });
					SignSpots.Add(MoveTemp(Spot));
					++NumIlsHolds;
				}
			}
		}
	}
	UE_LOG(LogTemp, Log, TEXT("%s: %d localizer arrays, %d ILS critical area holding positions, %d fence posts on %d outlines, %d perimeter road pieces, %d fire stations mapped, %d fire trucks"), *Icao, NumIls, NumIlsHolds, NumFencePosts, Airport.Boundary.Num(), NumRoadPieces, FireStations.Num(), NumFireTrucks);

	// The airport beacon on the control tower: white and green flashes in turn, one every 2.5 s,
	// as a beacon turning at 12 rpm shows them.
	// The tower camera: on the cab roof, or where no tower is mapped at the corner of the tallest
	// building nearest the runways' middle, 2 m out past its edge so its roof doesn't block the view.
	TowerEyeLocal = FVector::ZeroVector;
	bOwnTower = false;
	BeaconFlash = INDEX_NONE;
	if (TowerTop > 0 && bTowerMapped && TowerTop >= 15.0)
	{
		bOwnTower = true;
		TowerEyeLocal = World(TowerAt, TowerTop + 9.0);
	}
	else if (TowerTop > 0 && !RunwayAxes.IsEmpty())
	{
		FVector2D Middle = FVector2D::ZeroVector;
		for (const TPair<FVector2D, FVector2D>& Ax : RunwayAxes)
		{
			Middle += (Ax.Key + Ax.Value) / 2 / RunwayAxes.Num();
		}
		FVector2D Corner = TowerAt;
		for (const FVector2D& X : TowerOutline)
		{
			if (FVector2D::DistSquared(X, Middle) < FVector2D::DistSquared(Corner, Middle))
			{
				Corner = X;
			}
		}
		TowerEyeLocal = World(Corner + (Corner - TowerAt).GetSafeNormal() * 2.0, TowerTop + 4.0);
	}
	if (TowerTop > 0)
	{
		BeaconFlash = Flashes.Num();
		for (const bool bGreen : { false, true })
		{
			const FVector Pos = World(TowerAt, TowerTop + (bOwnTower ? 6.5 : 1.5));   // on the cab's roof, 5.5 m above its floor
			const int32 Index = (bGreen ? FlashGreen : FlashWhite)->AddInstance(FTransform(FQuat::Identity, Pos, FVector(0.0)), false);
			Flashes.Add({ Index, Pos, 1.2f, 5.0, bGreen ? 0.5 : 0.0, 0.35, bGreen });
		}
	}
	UE_LOG(LogTemp, Log, TEXT("%s: %d distance remaining signs, %d windsocks, %d flashing lights, beacon %s"), *Icao, NumDistanceSigns, NumWindsocks, Flashes.Num(), TowerTop <= 0 ? TEXT("none") : bTowerMapped ? TEXT("on the tower") : TEXT("on the tallest building"));

	Stage(TEXT("ILS and signs"));
	// The bridges, each in its own section so a moving one can be rebuilt alone.
	Bridges->ClearAllMeshSections();
	for (FBridge& Br : JetBridges)
	{
		Br.bDirty = true;
		BuildBridgeSection(Br);
	}

	// The player's own stand: bridge docked and the turnaround under way, until they push back.
	if (IsDeparture(Airport) && !PlayerGate.IsEmpty())
	{
		for (int32 K = 0; K < Airport.Stands.Num(); ++K)
		{
			if (Airport.Stands[K].Ref.Equals(PlayerGate, ESearchCase::IgnoreCase))
			{
				FString TypeId = TEXT("777");
				FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), TypeId);
				PlayerStand = K;
				ServeStand(K, FAircraftType::Find(TypeId), true, true);
				break;
			}
		}
	}

	// The signs: boards on a dark base in the building mesh, legends as text on both faces.
	if (!SignMaterial)
	{
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignLit.M_SignLit")))
		{
			SignMaterial = UMaterialInstanceDynamic::Create(Mat, this);
		}
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignText.M_SignText")))
		{
			SignTextMaterial = UMaterialInstanceDynamic::Create(Mat, this);
		}
	}
	for (UTextRenderComponent* T : SignTexts)
	{
		if (T)
		{
			T->DestroyComponent();
		}
	}
	SignTexts.Reset();
	WaitingLegends.Reset();
	if (DockText)
	{
		DockText->DestroyComponent();
	}
	DockText = NewObject<UTextRenderComponent>(this);
	DockText->SetupAttachment(Mesh);
	DockText->SetHorizontalAlignment(EHTA_Center);
	DockText->SetVerticalAlignment(EVRTA_TextCenter);
	DockText->SetWorldSize(float(0.8 * UuPerM));
	if (SignTextMaterial)
	{
		DockText->SetTextMaterial(SignTextMaterial);
	}
	DockText->SetCastShadow(false);
	DockText->SetVisibility(false);
	DockText->RegisterComponent();
	DockStand = -1;
	DockShown.Reset();
	constexpr double SignBottom = 0.55, SignTop = 1.65, Glyph = SignGlyphM;
	// The boards go in their own section, which glows at night (M_SignLit).
	FMeshBuilder SignBoards;
	FPavedBuilder Boards{ SignBoards, World, Up };
	for (const FSignSpot& Spot : SignSpots)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("LogSigns")))
		{
			const FVector2D LL = Geo::FromLocal(Airport.Lat, Airport.Lon, Spot.Pos), Eye = Geo::FromLocal(Airport.Lat, Airport.Lon, Spot.Pos + Spot.Facing * 25.0);
			UE_LOG(LogTemp, Log, TEXT("SIGN %s at %.6f,%.6f, seen from %.6f,%.6f"), *Spot.Panels[0].Text, LL.Y, LL.X, Eye.Y, Eye.X);
		}
		// The pilot looks along -Facing, so their right is this way.
		const FVector2D Right(-Spot.Facing.Y, Spot.Facing.X);
		TArray<double> Widths;
		double Total = 0;
		for (const FSignPanel& Panel : Spot.Panels)
		{
			Widths.Add(Panel.Text.Len() * Glyph * 0.62 + 0.7);
			Total += Widths.Last();
		}
		AddBox(Roofs, Spot.Pos, Right, Total + 0.3, 0.5, -0.3, SignBottom, FLinearColor(0.03f, 0.03f, 0.03f));
		double X = -Total / 2;
		for (int32 K = 0; K < Spot.Panels.Num(); ++K)
		{
			const FSignPanel& Panel = Spot.Panels[K];
			const FVector2D C = Spot.Pos + Right * (X + Widths[K] / 2);
			X += Widths[K];
			// Linear colours for the boards; sRGB for the text.
			static const FLinearColor Board[] = { FLinearColor(0.6f, 0.01f, 0.01f), FLinearColor(0.01f, 0.01f, 0.01f), FLinearColor(0.75f, 0.5f, 0.01f), FLinearColor(0.01f, 0.01f, 0.01f) };
			static const FColor Legend[] = { FColor::White, FColor(255, 205, 30), FColor(10, 10, 10), FColor::White };
			AddBox(Boards, C, Right, Widths[K] - 0.04, 0.3, SignBottom, SignTop, Board[Panel.Style]);
			for (const double Side : { 1.0, -1.0 })
			{
				const FVector Pos = World(C + Spot.Facing * Side * 0.16, (SignBottom + SignTop) / 2);
				const FVector Out = (World(C + Spot.Facing * Side * 2.0, 0) - World(C, 0)).GetSafeNormal2D();
				WaitingLegends.Add({ Pos, Out.Rotation(), Side < 0 && !Panel.Back.IsEmpty() ? Panel.Back : Panel.Text, Legend[Panel.Style] });
			}
		}
	}

	// The gate's number over each stand's first jet bridge, on the terminal's side, facing the stand.
	for (const FBridge& Br : JetBridges)
	{
		const FStandInfo& S = StandInfo[Br.Stand];
		if (Br.Door != 0 || S.Ref.IsEmpty() || S.Ref.Len() > 5)
		{
			continue;
		}
		const FVector2D Face = (S.Nose - S.Fwd * 12.0 - Br.Gate).GetSafeNormal(), Right(-Face.Y, Face.X);
		const FVector2D At = Br.Gate + Face * 0.6;
		const double Z = Br.Floor0 + 4.5, Wide = S.Ref.Len() * 1.3 * 0.62 + 1.0;
		AddBox(Roofs, At, Face, 0.25, 0.25, Br.Floor0 + 3.3, Z - 0.9, FLinearColor(0.2f, 0.2f, 0.2f));
		AddBox(Boards, At, Right, Wide, 0.3, Z - 0.9, Z + 0.9, FLinearColor(0.01f, 0.02f, 0.05f));
		for (const double Side : { 1.0, -1.0 })
		{
			const FVector Out = (World(At + Face * Side * 2.0, 0) - World(At, 0)).GetSafeNormal2D();
			WaitingLegends.Add({ World(At + Face * Side * 0.17, Z), Out.Rotation(), S.Ref, FColor(255, 205, 30), 1.3 });
		}
	}

	bBuiltWithOsm = Airport.Osm == FAirport::EOsm::Loaded;
	BuiltPavementsVersion = Airport.PavementsVersion;

	Stage(TEXT("bridges and boards"));
	const double MeshStart = FPlatformTime::Seconds();
	Mesh->ClearAllMeshSections();
	Mesh->CreateMeshSection_LinearColor(0, Paved.V, Paved.I, Paved.N, {}, Paved.C, {}, /*bCreateCollision=*/true);
	Mesh->CreateMeshSection_LinearColor(1, Marks.V, Marks.I, Marks.N, {}, Marks.C, {}, /*bCreateCollision=*/false);
	Mesh->CreateMeshSection_LinearColor(2, Taxi.V, Taxi.I, Taxi.N, {}, Taxi.C, {}, /*bCreateCollision=*/true);
	Mesh->CreateMeshSection_LinearColor(3, TaxiMarks.V, TaxiMarks.I, TaxiMarks.N, {}, TaxiMarks.C, {}, /*bCreateCollision=*/false);
	Mesh->CreateMeshSection_LinearColor(4, WearMarks.V, WearMarks.I, WearMarks.N, {}, WearMarks.C, {}, /*bCreateCollision=*/false);
	Buildings->ClearAllMeshSections();
	Built.PadUV();
	const int32 BuiltTriangles = Built.I.Num() / 3;
	FinishBuild = [this, Walls = MakeShared<FMeshBuilder>(MoveTemp(Built))]
	{
		Buildings->CreateMeshSection_LinearColor(0, Walls->V, Walls->I, Walls->N, Walls->UV, Walls->C, {}, /*bCreateCollision=*/false);
	};
	if (!Mesh->bUseAsyncCooking)
	{
		FinishBuild();   // the aircraft is here: everything at once
		FinishBuild = nullptr;
	}
	Buildings->CreateMeshSection_LinearColor(1, SignBoards.V, SignBoards.I, SignBoards.N, {}, SignBoards.C, {}, /*bCreateCollision=*/false);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VertexColor.M_VertexColor")))
	{
		for (int32 Section = 0; Section < 4; ++Section)
		{
			Mesh->SetMaterial(Section, Mat);
		}
		Buildings->SetMaterial(0, Mat);
	}
	// The runways, taxiways and aprons get M_Pavement's slabs and mottling, its grid along the
	// longest runway so the joints line up with the airfield.
	if (UMaterialInterface* PaveMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Pavement.M_Pavement")))
	{
		UMaterialInstanceDynamic* Pave = UMaterialInstanceDynamic::Create(PaveMat, this);
		int32 Longest = -1;
		for (int32 Ri = 0; Ri < RunwayAxes.Num(); ++Ri)
		{
			if (Longest < 0 || FVector2D::Distance(RunwayAxes[Ri].Key, RunwayAxes[Ri].Value) > FVector2D::Distance(RunwayAxes[Longest].Key, RunwayAxes[Longest].Value))
			{
				Longest = Ri;
			}
		}
		if (Longest >= 0)
		{
			const FVector D = World(RunwayAxes[Longest].Value, 0.0) - World(RunwayAxes[Longest].Key, 0.0);
			Pave->SetScalarParameterValue(TEXT("GridYaw"), float(FMath::Atan2(D.Y, D.X)));
		}
		// Wet or snow-covered for the runway condition (ice shows as a wet glaze).
		const int32 Cond = AAircraftPawn::GetRunwayCondition();
		Pave->SetScalarParameterValue(TEXT("Wet"), Cond == 1 ? 1.0f : Cond == 3 ? 0.7f : Cond == 2 ? 0.3f : 0.0f);
		Pave->SetScalarParameterValue(TEXT("Snow"), Cond == 2 ? 0.85f : Cond == 3 ? 0.15f : 0.0f);
		Mesh->SetMaterial(0, Pave);
		Mesh->SetMaterial(2, Pave);
		if (UMaterialInterface* StainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_PavementStain.M_PavementStain")))
		{
			Mesh->SetMaterial(4, StainMat);
		}
	}
	if (UMaterialInterface* BuildingMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Building.M_Building")))
	{
		BuildingMaterial = UMaterialInstanceDynamic::Create(BuildingMat, this);
		BuildingMaterial->SetScalarParameterValue(TEXT("Spill"), 1.0f);
		Buildings->SetMaterial(0, BuildingMaterial);
		for (const FBridge& Br : JetBridges)
		{
			Bridges->SetMaterial(Br.Section, BuildingMaterial);
		}
	}
	if (SignMaterial)
	{
		Buildings->SetMaterial(1, SignMaterial);
	}
	if (PoolMaterials.IsEmpty())
	{
		if (UMaterialInterface* PoolMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_LightPool.M_LightPool")))
		{
			const FLinearColor Colours[] = { FLinearColor(1.0f, 0.75f, 0.45f), FLinearColor(0.1f, 1.0f, 0.35f), FLinearColor(1.0f, 0.08f, 0.04f), FLinearColor(1.0f, 0.5f, 0.08f), FLinearColor(0.1f, 0.25f, 1.0f) };
			for (int32 C = 0; C < NumColours; ++C)
			{
				UMaterialInstanceDynamic* PoolMid = UMaterialInstanceDynamic::Create(PoolMat, this);
				PoolMid->SetVectorParameterValue(TEXT("Colour"), Colours[C]);
				Pools[C]->SetMaterial(0, PoolMid);
				PoolMaterials.Add(PoolMid);
			}
		}
	}
	SetLightBrightness(LightBrightness);
	if (LightMaterials.IsEmpty())
	{
		if (UMaterialInterface* LightMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AirportLight.M_AirportLight")))
		{
			// Linear colours: warm white, aviation green, red, amber and taxiway edge blue.
			const FLinearColor Colours[] = { FLinearColor(1.0f, 0.8f, 0.55f), FLinearColor(0.05f, 1.0f, 0.3f), FLinearColor(1.0f, 0.04f, 0.02f), FLinearColor(1.0f, 0.45f, 0.03f), FLinearColor(0.04f, 0.12f, 1.0f) };
			for (int32 C = 0; C < NumColours; ++C)
			{
				UMaterialInstanceDynamic* Glow = UMaterialInstanceDynamic::Create(LightMat, this);
				Glow->SetVectorParameterValue(TEXT("Colour"), Colours[C]);
				Glow->SetScalarParameterValue(TEXT("Brightness"), float(LightBrightness));
				Lights[C]->SetMaterial(0, Glow);
				LightMaterials.Add(Glow);
			}
		}
	}
	if (LightMaterials.Num() > Green)
	{
		FlashWhite->SetMaterial(0, LightMaterials[White]);
		FlashGreen->SetMaterial(0, LightMaterials[Green]);
	}
	UE_LOG(LogTemp, Log, TEXT("%s: built in %.0f ms (meshes %.0f%s)"), *Icao, (FPlatformTime::Seconds() - BuildStart) * 1000.0, (FPlatformTime::Seconds() - MeshStart) * 1000.0, *Stages);
	if (NumBuildings)
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d buildings, %d jet bridges, %d signs, %d triangles"), *Icao, NumBuildings, JetBridges.Num(), SignSpots.Num(), BuiltTriangles);
	}
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d white, %d green, %d red and %d amber lights, %d PAPI boxes"), *Icao, Lights[White]->GetInstanceCount(),
			Lights[Green]->GetInstanceCount(), Lights[Red]->GetInstanceCount(), Lights[Amber]->GetInstanceCount(), Papis.Num());
	}
}

void AAirportActor::BuildBridgeSection(FBridge& Br)
{
	if (!Br.bDirty)
	{
		return;
	}
	Br.bDirty = false;
	FMeshBuilder Out;
	const FFlatFrame& Fr = Br.Frame;
	FPavedBuilder B{ Out, [&Fr](const FVector2D& P, double Z) { return Fr.At(P, Z); }, Fr.Up };
	// Eased, so the bridge starts and stops gently.
	const double T = FMath::SmoothStep(0.0, 1.0, Br.T);
	const FVector2D Cab = FMath::Lerp(Br.RestCab, Br.DockCab, T);
	const FVector2D CabDir = FMath::Lerp(Br.RestDir, Br.DockDir, T).GetSafeNormal();
	const double Floor1 = FMath::Lerp(Br.RestFloor, Br.DockFloor, T), Floor0 = Br.Floor0;
	const FVector2D Back = Cab - CabDir * 1.7;
	const double Len = FVector2D::Distance(Back, Br.Gate);
	const FVector2D Dir = (Back - Br.Gate).GetSafeNormal();
	const FLinearColor Steel(0.34f, 0.35f, 0.36f), Tunnel(0.50f, 0.50f, 0.48f), Dark(0.04f, 0.04f, 0.045f), Glass(0.03f, 0.045f, 0.06f, 0.488f), Trim(0.20f, 0.21f, 0.22f);
	auto FloorAt = [&](double S) { return FMath::Lerp(Floor0, Floor1, FMath::Clamp((S - 2.3) / FMath::Max(Len - 2.3, 1.0), 0.0, 1.0)); };
	const FVector2D Across(-Dir.Y, Dir.X);
	using FlightGse::AddBeam;
	auto Along = [&](double S, double Side) { return Br.Gate + Dir * S + Across * Side; };
	// Rotunda: a drum with a lid on a round column with a footing.
	AddPrism(B, Br.Gate, Dir, 1.2, 12, -0.5, 0.35, Trim);
	AddPrism(B, Br.Gate, Dir, 0.6, 12, 0.35, Floor0 - 0.3, Steel);
	AddPrism(B, Br.Gate, Dir, 2.5, 16, Floor0 - 0.3, Floor0 + 3.0, Tunnel);
	AddPrism(B, Br.Gate, Dir, 2.7, 16, Floor0 + 3.0, Floor0 + 3.25, Trim);
	// Tunnel: the outer section from the rotunda, the inner one sliding out of it to the cab,
	// sloping from the rotunda's floor down (or up) to the door sill. Each has a steel sill along
	// the bottom, a strip of windows and a cable tray on the roof, and a frame where they meet.
	const double Start = 2.3, Split = Start + (Len - Start) * 0.5;
	struct FTube { double From, To, Width, Height, Drop; };
	for (const FTube& T2 : { FTube{ Start, Split, 3.2, 3.1, 0.2 }, FTube{ Split - 0.5, Len, 2.8, 2.75, 0.0 } })
	{
		const double Z0 = FloorAt(T2.From) - T2.Drop, Z1 = FloorAt(T2.To) - T2.Drop;
		AddBeam(B, Along(T2.From, 0), Z0, Along(T2.To, 0), Z1, T2.Width, T2.Height, Tunnel);
		AddBeam(B, Along(T2.From, 0), Z0 + T2.Height, Along(T2.To, 0), Z1 + T2.Height, T2.Width + 0.12, 0.08, Trim);
		for (const double Side : { -1.0, 1.0 })
		{
			AddBeam(B, Along(T2.From, Side * T2.Width / 2), Z0 - 0.18, Along(T2.To, Side * T2.Width / 2), Z1 - 0.18, 0.16, 0.36, Trim);
			// Windows in pairs, with the wall between them.
			for (double S = T2.From + 1.2; S + 2.2 < T2.To; S += 3.4)
			{
				const double Za = FloorAt(S) - T2.Drop + 1.25, Zb = FloorAt(S + 1.9) - T2.Drop + 1.25;
				AddBeam(B, Along(S, Side * T2.Width / 2), Za, Along(S + 1.9, Side * T2.Width / 2), Zb, 0.06, 0.85, Glass);
			}
		}
	}
	AddBeam(B, Along(Start, 0.5), FloorAt(Start) + 2.98, Along(Split, 0.5), FloorAt(Split) + 2.98, 0.45, 0.22, Steel);
	AddBox(B, Along(Split, 0), Dir, 0.35, 3.6, FloorAt(Split) - 0.5, FloorAt(Split) + 3.2, Steel);
	// Cab: an eight-sided room with a band of dark glass, a flat lid, and the folded canopy (the
	// bellows) on its front that closes round the door.
	AddPrism(B, Cab, CabDir, 2.15, 8, Floor1 - 0.25, Floor1 + 2.9, Tunnel);
	AddPrism(B, Cab, CabDir, 2.19, 8, Floor1 + 1.15, Floor1 + 2.3, Glass);
	AddPrism(B, Cab, CabDir, 2.35, 8, Floor1 + 2.9, Floor1 + 3.08, Trim);
	for (int32 K = 0; K < 4; ++K)
	{
		const double Fold = K % 2 ? 0.0 : 0.14;
		AddBox(B, Cab + CabDir * (1.55 + 0.17 * K), CabDir, 0.17, 2.9 + Fold * 2, Floor1 - 0.12 - Fold, Floor1 + 2.65 + Fold, K % 2 ? Dark : Dark * 1.9f);
	}
	// An amber beacon on the lid, and the cabin air unit slung under the tunnel behind the cab.
	AddPrism(B, Cab, CabDir, 0.12, 6, Floor1 + 3.08, Floor1 + 3.35, FLinearColor(0.8f, 0.3f, 0.02f));
	AddBox(B, Along(FMath::Max(Len - 3.2, Split + 1.0), 0), Dir, 2.6, 1.5, FloorAt(Len - 3.2) - 1.35, FloorAt(Len - 3.2) - 0.12, Steel * 1.2f);
	// Support leg three quarters of the way out: two columns either side of the tunnel, which climbs
	// them on a cross beam, on a bogie with four wheels.
	const double LegS = Start + (Len - Start) * 0.72, LegFloor = FloorAt(LegS);
	for (const double Side : { -1.0, 1.0 })
	{
		AddBox(B, Along(LegS, Side * 1.75), Dir, 0.42, 0.42, 0.7, LegFloor + 2.3, Steel);
		AddBox(B, Along(LegS, Side * 1.75), Dir, 0.30, 0.30, LegFloor + 2.3, LegFloor + 2.9, Trim);
		for (const double Ahead : { -0.62, 0.62 })
		{
			AddBox(B, Along(LegS + Ahead, Side * 1.75), Dir, 0.95, 0.42, -0.02, 0.95, Dark);
		}
	}
	AddBox(B, Along(LegS, 0), Dir, 0.5, 3.9, LegFloor - 0.6, LegFloor - 0.2, Steel);
	AddBox(B, Along(LegS, 0), Dir, 1.1, 3.9, 0.35, 0.8, FLinearColor(0.55f, 0.36f, 0.02f));
	// The crew's stairs, from a landing beside the cab down to the apron, on the side away from the
	// aircraft: treads on two strings, with handrails.
	const FVector2D Fwd(-Br.DockDir.Y, Br.DockDir.X);
	const double Away = FVector2D::DotProduct(Across, Fwd) >= 0 ? 1.0 : -1.0, Lane = Away * 2.95;
	const double Top = FloorAt(Len) - 0.05, Run = Top * 1.25, S0 = Len - 1.3, S1 = S0 - Run;
	if (Top > 1.5 && S1 > Start + 2.0)
	{
		AddBox(B, Along(S0 + 0.6, Away * 2.3), Dir, 1.3, 2.3, Top - 0.12, Top, Steel);
		const int32 Steps = FMath::CeilToInt32(Top / 0.24);
		for (int32 K = 0; K < Steps; ++K)
		{
			const double U = (K + 0.5) / Steps;
			AddBox(B, Along(FMath::Lerp(S0, S1, U), Lane), Dir, 0.28, 0.9, Top * (1 - U) - 0.03, Top * (1 - U) + 0.02, Steel);
		}
		for (const double Side : { -0.48, 0.48 })
		{
			AddBeam(B, Along(S0, Lane + Side), Top - 0.25, Along(S1, Lane + Side), -0.05, 0.05, 0.28, Trim);
			AddBeam(B, Along(S0, Lane + Side), Top + 1.0, Along(S1, Lane + Side), 1.0, 0.05, 0.05, Trim);
			AddBeam(B, Along(S0, Lane + Side), Top + 0.5, Along(S1, Lane + Side), 0.5, 0.04, 0.04, Trim);
			for (int32 K = 0; K <= 4; ++K)
			{
				const double U = K / 4.0;
				AddBox(B, Along(FMath::Lerp(S0, S1, U), Lane + Side), Dir, 0.05, 0.05, Top * (1 - U), Top * (1 - U) + 1.02, Trim);
			}
		}
	}
	// The pale walls are in M_Building's ribbed cladding (alpha 0.72), as real tunnels are
	// corrugated; the glass, steel and rubber are plain.
	for (FLinearColor& C : Out.C)
	{
		C.A = C.A < 0.5f ? C.A : C.R > 0.45f && C.B > 0.3f ? 0.72f : 1.0f;   // the windows keep theirs
	}
	Bridges->CreateMeshSection_LinearColor(Br.Section, Out.V, Out.I, Out.N, {}, Out.C, {}, /*bCreateCollision=*/false);
	if (UMaterialInterface* Mat = BuildingMaterial ? BuildingMaterial.Get() : LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Building.M_Building")))
	{
		Bridges->SetMaterial(Br.Section, Mat);
	}
}

UProceduralMeshComponent* AAirportActor::MakeVehicle(AActor* Owner, USceneComponent* Parent, uint8 Kind, double Lift)
{
	FMeshBuilder Out;
	// Built facing +X in its own frame: metres forward, left and up to centimetres.
	FPavedBuilder B{ Out, [](const FVector2D& P, double Z) { return FVector(P.X * UuPerM, -P.Y * UuPerM, Z * UuPerM); }, FVector::UpVector };
	FlightGse::AddVehicle(B, { FlightGse::EKind(Kind), FVector2D::ZeroVector, FVector2D(1, 0), Lift });
	UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Owner);
	C->SetupAttachment(Parent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->CreateMeshSection_LinearColor(0, Out.V, Out.I, Out.N, {}, Out.C, {}, false);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VertexColor.M_VertexColor")))
	{
		C->SetMaterial(0, Mat);
	}
	C->RegisterComponent();
	return C;
}

namespace
{
	uint32 ItemOf(FlightGse::EKind Kind)
	{
		using FlightGse::EKind;
		switch (Kind)
		{
		case EKind::Gpu: return AAirportActor::SvcPower;
		case EKind::Fuel: return AAirportActor::SvcFuel;
		case EKind::BeltLoader: case EKind::ContainerLoader: case EKind::CartTrain: case EKind::UldTrain: return AAirportActor::SvcBaggage;
		case EKind::Catering: return AAirportActor::SvcCatering;
		default: return AAirportActor::SvcChocks;
		}
	}
}

void AAirportActor::ServeStand(int32 StandIndex, const FAircraftType& Type, bool bServe, bool bQuick)
{
	ServeItems(StandIndex, Type, SvcAll, bServe, bQuick);
}

int32 AAirportActor::StandAt(const FVector& Nose, const FVector& Forward) const
{
	const FVector Rel = GetActorTransform().InverseTransformPosition(Nose), Ahead = GetActorTransform().InverseTransformVector(Forward);
	int32 Best = -1;
	double BestGo = 0;
	for (int32 K = 0; K < StandInfo.Num(); ++K)
	{
		const FStandInfo& S = StandInfo[K];
		const FVector D = Rel - S.Frame.Origin;
		if (D.SizeSquared() > FMath::Square(3000.0))
		{
			continue;
		}
		const FVector2D L(FVector::DotProduct(D, S.Frame.East) / 100.0, FVector::DotProduct(D, S.Frame.North) / 100.0);
		const FVector2D Facing = FVector2D(FVector::DotProduct(Ahead, S.Frame.East), FVector::DotProduct(Ahead, S.Frame.North)).GetSafeNormal();
		const double Go = -FVector2D::DotProduct(L, S.Fwd), Side = FVector2D::DotProduct(L, FVector2D(S.Fwd.Y, -S.Fwd.X));
		// 8 m short of the stop mark to 4 m past it, 5 m either side, roughly facing in.
		if (Go > -4.0 && Go < 8.0 && FMath::Abs(Side) < 5.0 && FVector2D::DotProduct(Facing, S.Fwd) > 0.8 && (Best < 0 || FMath::Abs(Go) < FMath::Abs(BestGo)))
		{
			Best = K;
			BestGo = Go;
		}
	}
	return Best;
}

void AAirportActor::ServeItems(int32 StandIndex, const FAircraftType& Type, uint32 Items, bool bOn, bool bQuick)
{
	if (!StandInfo.IsValidIndex(StandIndex))
	{
		return;
	}
	FStandInfo& S = StandInfo[StandIndex];
	// Only the parts that change: sending one already there, or taking away one that isn't, does nothing.
	const uint32 Change = (bOn ? ~S.Served : S.Served) & Items & SvcAll;
	if (Change == 0)
	{
		return;
	}
	S.Served = bOn ? (S.Served | Change) : (S.Served & ~Change);
	S.bServed = S.Served != 0;
	const bool bServe = bOn;
	for (const int32 B : (Change & SvcBridge) ? S.Bridges : TArray<int32>())
	{
		FBridge& Br = JetBridges[B];
		Br.Target = bServe && DockPose(S.Nose, S.Fwd, Type, Br.Door, Br.Gate, Br.DockCab, Br.DockDir, Br.DockFloor) ? 1.0 : 0.0;
		Br.Rate = bQuick ? 0.3 : 0.06;
		if (bServe && bQuick)
		{
			Br.T = Br.Target;
		}
		Br.bDirty = true;
	}
	const FVector2D R(S.Fwd.Y, -S.Fwd.X);
	const double Half = S.Pitch > 0 ? S.Pitch / 2 : FStand::CodeSpanM(S.Code) / 2 + 6.0;
	// Vehicles come from the service road ahead of the stand on the right and leave along it.
	const FVector2D Road = S.Nose + S.Fwd * 8.0 + R * (Half + 4.0), Away = Road + R * 60.0;
	if (bServe)
	{
		int32 N = 0;
		for (const FlightGse::FSpot& Spot : FlightGse::ServiceSpots(Type, S.Nose, S.Fwd, true))
		{
			const uint32 Item = ItemOf(Spot.Kind);
			if (!(Change & Item))
			{
				continue;
			}
			FMover& Mv = Movers.AddDefaulted_GetRef();
			Mv.Stand = StandIndex;
			Mv.Item = Item;
			Mv.SpotFwd = Spot.Fwd;
			Mv.Mesh = MakeVehicle(this, Mesh, uint8(Spot.Kind), Spot.Lift);
			const bool bSmall = Spot.Kind == FlightGse::EKind::Cone || Spot.Kind == FlightGse::EKind::Chocks;
			if (bSmall || bQuick)
			{
				Mv.Path = { Spot.At };
				Mv.Delay = bQuick ? 0.0 : 20.0 + N * 0.5;
			}
			else
			{
				Mv.Path = { Road, Spot.At - Spot.Fwd * 8.0, Spot.At };
				Mv.Reverse = { false, false };
				Mv.Delay = 10.0 + N * 7.0;
			}
			Mv.Mesh->SetVisibility(Mv.Delay <= 0.0);
			++N;
		}
	}
	else
	{
		int32 N = 0;
		for (FMover& Mv : Movers)
		{
			if (Mv.Stand != StandIndex || Mv.bLeaving || !(Change & Mv.Item))
			{
				continue;
			}
			Mv.bLeaving = true;
			if (bQuick || Mv.Path.Num() < 2 || Mv.S < 1.0)
			{
				// Cones and chocks are picked up; with no time, everything goes at once.
				Mv.Path = { Mv.Path.Last() };
				Mv.Delay = bQuick ? 0.0 : N * 1.5;
			}
			else
			{
				const FVector2D Spot = Mv.Path.Last();
				Mv.Path = { Spot, Spot - Mv.SpotFwd * 8.0, Road, Away };
				Mv.Reverse = { true, false, false };
				Mv.Delay = N * 5.0;
			}
			Mv.S = 0;
			++N;
		}
	}
}

void AAirportActor::SetUpApronTraffic()
{
	for (FRoamer& Ro : Roamers)
	{
		if (Ro.Mesh)
		{
			Ro.Mesh->DestroyComponent();
		}
	}
	Roamers.Reset();
	RoadNext.Reset();
	RoadPoint.Reset();
	if (StandInfo.Num() < 6 || FParse::Param(FCommandLine::Get(), TEXT("NoApronTraffic")))
	{
		return;
	}
	// The road runs 12 m ahead of each stand's nose, between the parked aircraft and the
	// terminal. Neighbours are stands facing the same way whose road points are within 100 m and
	// roughly side by side (not one behind the other).
	for (const FStandInfo& S : StandInfo)
	{
		RoadPoint.Add(S.Nose + S.Fwd * 12.0);
	}
	RoadNext.SetNum(StandInfo.Num());
	int32 Links = 0;
	for (int32 A = 0; A < StandInfo.Num(); ++A)
	{
		for (int32 B = 0; B < StandInfo.Num(); ++B)
		{
			const FVector2D D = RoadPoint[B] - RoadPoint[A];
			const double L = D.Size();
			if (A == B || L < 15.0 || L > 100.0 || FVector2D::DotProduct(StandInfo[A].Fwd, StandInfo[B].Fwd) < 0.8
				|| FMath::Abs(FVector2D::DotProduct(D / L, StandInfo[A].Fwd)) > 0.35 || StandInfo[A].bOrphan || StandInfo[B].bOrphan)
			{
				continue;
			}
			RoadNext[A].Add(B);
			++Links;
		}
	}
	// A vehicle for every eight stands with a neighbour, up to five, of the kinds that drive about.
	TArray<int32> Starts;
	for (int32 K = 0; K < RoadNext.Num(); ++K)
	{
		if (!RoadNext[K].IsEmpty())
		{
			Starts.Add(K);
		}
	}
	FRandomStream R(FCrc::StrCrc32(*Icao));
	static const FlightGse::EKind Kinds[] = { FlightGse::EKind::CartTrain, FlightGse::EKind::Fuel, FlightGse::EKind::Catering, FlightGse::EKind::Tug, FlightGse::EKind::CartTrain };
	const int32 Count = FMath::Min(5, Starts.Num() / 8 + (Starts.Num() >= 2 ? 1 : 0));
	for (int32 K = 0; K < Count; ++K)
	{
		FRoamer& Ro = Roamers.AddDefaulted_GetRef();
		Ro.From = Starts[R.RandRange(0, Starts.Num() - 1)];
		Ro.To = RoadNext[Ro.From][R.RandRange(0, RoadNext[Ro.From].Num() - 1)];
		Ro.S = R.FRandRange(0.0, 20.0);
		Ro.Speed = R.FRandRange(4.5, 7.5);
		Ro.Mesh = MakeVehicle(this, Mesh, uint8(Kinds[K % UE_ARRAY_COUNT(Kinds)]), 0.0);
	}
	UE_LOG(LogTemp, Log, TEXT("%s: apron traffic, %d vehicles on %d service road links"), *Icao, Roamers.Num(), Links);
}

void AAirportActor::StepApronTraffic(double Dt)
{
	for (FRoamer& Ro : Roamers)
	{
		if (!Ro.Mesh || !RoadPoint.IsValidIndex(Ro.From) || !RoadPoint.IsValidIndex(Ro.To))
		{
			continue;
		}
		if (Ro.Wait > 0.0)
		{
			Ro.Wait -= Dt;
			continue;
		}
		const FVector2D A = RoadPoint[Ro.From], B = RoadPoint[Ro.To];
		const double L = FVector2D::Distance(A, B);
		// It waits while the player's aircraft is within 35 m of the road 15 m ahead of it.
		const FVector2D Dir = (B - A).GetSafeNormal();
		const FVector2D Pos = A + Dir * FMath::Min(Ro.S, L);
		bool bBlocked = false;
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (const APawn* P = PC->GetPawn())
			{
				const FStandInfo& Si = StandInfo[Ro.From];
				const FVector Here = Si.Frame.At(Pos + Dir * 15.0, 0.0) + GetActorLocation();
				bBlocked = FVector::Dist(P->GetActorLocation(), Here) < 3500.0;
			}
		}
		if (!bBlocked)
		{
			Ro.S += Ro.Speed * Dt;
		}
		if (Ro.S >= L)
		{
			// On to a neighbour, not straight back unless it's the end of the road; a pause now and
			// then, as if dropping something off.
			TArray<int32> Next = RoadNext[Ro.To];
			if (Next.Num() > 1)
			{
				Next.Remove(Ro.From);
			}
			Ro.Prev = Ro.From;
			Ro.From = Ro.To;
			Ro.To = Next.IsEmpty() ? Ro.Prev : Next[FMath::RandRange(0, Next.Num() - 1)];
			Ro.S = 0;
			Ro.Wait = FMath::FRand() < 0.25 ? FMath::FRandRange(5.0, 25.0) : 0.0;
		}
		// Keep right: drive 3 m to the right of the road's middle.
		const FVector2D Right(Dir.Y, -Dir.X);
		const FStandInfo& Si = StandInfo[Ro.From];
		const FVector Fwd = (Si.Frame.East * Dir.X + Si.Frame.North * Dir.Y).GetSafeNormal();
		Ro.Mesh->SetRelativeLocationAndRotation(Si.Frame.At(Pos + Right * 3.0, 0.0), FRotationMatrix::MakeFromXZ(Fwd, Si.Frame.Up).Rotator());
	}
}

void AAirportActor::StepTurnarounds(double Dt)
{
	StepApronTraffic(Dt);
	for (FBridge& Br : JetBridges)
	{
		if (Br.T != Br.Target)
		{
			Br.T = Br.T < Br.Target ? FMath::Min(Br.Target, Br.T + Br.Rate * Dt) : FMath::Max(Br.Target, Br.T - Br.Rate * Dt);
			Br.bDirty = true;
		}
		BuildBridgeSection(Br);
	}
	for (FMover& Mv : Movers)
	{
		if (Mv.bDone || !Mv.Mesh || !StandInfo.IsValidIndex(Mv.Stand))
		{
			continue;
		}
		if (Mv.Delay > 0.0)
		{
			Mv.Delay -= Dt;
			if (Mv.Delay > 0.0)
			{
				continue;
			}
		}
		const bool bArrived = Mv.Path.Num() < 2;
		if (bArrived && Mv.bLeaving)
		{
			Mv.bDone = true;
			continue;
		}
		Mv.Mesh->SetVisibility(true);
		// Walk the path: 5 m/s forward, 1.5 m/s reversing.
		double Total = 0;
		int32 Seg = 0;
		FVector2D Pos = Mv.Path[0], Dir = Mv.SpotFwd;
		if (!bArrived)
		{
			const int32 SegNow = [&] { double Acc = 0; for (int32 K = 0; K + 1 < Mv.Path.Num(); ++K) { const double L = FVector2D::Distance(Mv.Path[K], Mv.Path[K + 1]); if (Mv.S < Acc + L) return K; Acc += L; } return Mv.Path.Num() - 2; }();
			Mv.S += Dt * (Mv.Reverse.IsValidIndex(SegNow) && Mv.Reverse[SegNow] ? 1.5 : 5.0);
			for (Seg = 0; Seg + 1 < Mv.Path.Num(); ++Seg)
			{
				const double L = FVector2D::Distance(Mv.Path[Seg], Mv.Path[Seg + 1]);
				const FVector2D D = (Mv.Path[Seg + 1] - Mv.Path[Seg]).GetSafeNormal();
				Dir = Mv.Reverse.IsValidIndex(Seg) && Mv.Reverse[Seg] ? -D : D;
				if (Mv.S <= Total + L || Seg + 2 == Mv.Path.Num())
				{
					Pos = Mv.Path[Seg] + D * FMath::Min(Mv.S - Total, L);
					break;
				}
				Total += L;
			}
			if (Mv.S >= Total + FVector2D::Distance(Mv.Path[Seg], Mv.Path[Seg + 1]))
			{
				// At the end: parked at its spot, or gone down the road.
				if (Mv.bLeaving)
				{
					Mv.bDone = true;
					continue;
				}
				Pos = Mv.Path.Last();
				Dir = Mv.SpotFwd;
				Mv.Path = { Pos };
			}
		}
		const FFlatFrame& Fr = StandInfo[Mv.Stand].Frame;
		const FVector Fwd = (Fr.East * Dir.X + Fr.North * Dir.Y).GetSafeNormal();
		Mv.Mesh->SetRelativeLocationAndRotation(Fr.At(Pos, 0.0), FRotationMatrix::MakeFromXZ(Fwd, Fr.Up).Rotator());
	}
	for (int32 K = Movers.Num() - 1; K >= 0; --K)
	{
		if (Movers[K].bDone)
		{
			if (Movers[K].Mesh)
			{
				Movers[K].Mesh->DestroyComponent();
			}
			Movers.RemoveAt(K);
		}
	}
	UpdateDockingBoard();
	// The player's stand: the turnaround ends as soon as they call the tug or start to roll
	// (moving at walking pace or more for a second, near the stand, so the spawn doesn't count).
	if (PlayerStand >= 0 && StandInfo[PlayerStand].bServed)
	{
		const AAircraftPawn* Pawn = GetWorld()->GetFirstPlayerController() ? Cast<AAircraftPawn>(GetWorld()->GetFirstPlayerController()->GetPawn()) : nullptr;
		if (Pawn && Dt > 0.0)
		{
			const FVector Here = Pawn->GetActorLocation();
			const double Speed = PlayerStart.IsZero() ? 0.0 : FVector::Dist(Here, PlayerStart) / 100.0 / Dt;
			const bool bNear = FVector::Dist(Here, GetActorLocation() + StandInfo[PlayerStand].Frame.Origin) < 10000.0;
			PlayerMoving = bNear && Speed > 0.7 && Speed < 40.0 ? PlayerMoving + Dt : 0.0;
			PlayerStart = Here;
			if (Pawn->IsPushingBack() || PlayerMoving > 1.0)
			{
				FString TypeId = TEXT("777");
				FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), TypeId);
				ServeStand(PlayerStand, FAircraftType::Find(TypeId), false, true);
				UE_LOG(LogTemp, Log, TEXT("%s: turnaround at the player's stand ended, bridge pulling back"), *Icao);
			}
		}
	}
}

void AAirportActor::UpdateDockingBoard()
{
	if (!DockText)
	{
		return;
	}
	// Find the stand the player is lined up with: nose within 70 m short of its stop mark, 6 m
	// of its centreline and facing in.
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AAircraftPawn* Pawn = PC ? Cast<AAircraftPawn>(PC->GetPawn()) : nullptr;
	int32 Best = -1;
	double Go = 0, Side = 0;
	if (Pawn)
	{
		// In the actor's own frame, which the stands' frames are in.
		const FVector Rel = GetActorTransform().InverseTransformPosition(Pawn->GetActorLocation()), Ahead = GetActorTransform().InverseTransformVector(Pawn->GetActorForwardVector());
		for (int32 K = 0; K < StandInfo.Num(); ++K)
		{
			const FStandInfo& S = StandInfo[K];
			const FVector D = Rel - S.Frame.Origin;
			if (S.BoardZ <= 0 || D.SizeSquared() > FMath::Square(9000.0))
			{
				continue;
			}
			const FVector2D L(FVector::DotProduct(D, S.Frame.East) / 100.0, FVector::DotProduct(D, S.Frame.North) / 100.0);
			const FVector2D Facing = FVector2D(FVector::DotProduct(Ahead, S.Frame.East), FVector::DotProduct(Ahead, S.Frame.North)).GetSafeNormal();
			const double ThisGo = -FVector2D::DotProduct(L, S.Fwd), ThisSide = FVector2D::DotProduct(L, FVector2D(S.Fwd.Y, -S.Fwd.X));
			if (ThisGo > -3.0 && ThisGo < 70.0 && FMath::Abs(ThisSide) < 6.0 && FVector2D::DotProduct(Facing, S.Fwd) > 0.9
				&& (Best < 0 || FMath::Abs(ThisGo) < FMath::Abs(Go)))
			{
				Best = K;
				Go = ThisGo;
				Side = ThisSide;
			}
		}
	}
	if (Best != DockStand)
	{
		DockStand = Best;
		DockText->SetVisibility(Best >= 0);
		if (Best >= 0)
		{
			const FStandInfo& S = StandInfo[Best];
			const FFlatFrame& Fr = S.Frame;
			const FVector2D At = S.Board - S.Fwd * 0.22 - Fr.Ref;
			const FVector Out = -(Fr.East * S.Fwd.X + Fr.North * S.Fwd.Y).GetSafeNormal2D();
			DockText->SetRelativeLocationAndRotation(Fr.Origin + (Fr.East * At.X + Fr.North * At.Y + Fr.Up * S.BoardZ) * 100.0, Out.Rotation());
		}
	}
	if (Best < 0)
	{
		return;
	}
	// Far out: the stand and the type it expects. Inside 25 m: metres to go and which way to steer.
	FString TypeId = TEXT("777");
	FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), TypeId);
	const FString Steer = Side > 0.5 ? TEXT("<<") : Side < -0.5 ? TEXT(">>") : TEXT("|");
	const FString Show = Go > 25.0 ? StandInfo[Best].Ref.ToUpper() + TEXT("\n") + TypeId
		: Go > 0.3 ? FString::Printf(TEXT("%s\n%.1f m"), *Steer, Go)
		: Go > -0.5 ? FString(TEXT("STOP"))
		: FString(TEXT("TOO FAR"));
	if (Show != DockShown)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("LogDock")))
		{
			UE_LOG(LogTemp, Log, TEXT("%s: docking board at stand %s shows %s"), *Icao, *StandInfo[Best].Ref, *Show.Replace(TEXT("\n"), TEXT(" ")));
		}
		DockShown = Show;
		DockText->SetText(FText::FromString(Show));
		DockText->SetTextRenderColor(Go > 0.3 ? FColor(255, 190, 20) : FColor(255, 40, 30));
	}
}

void AAirportActor::UseTower(const FVector& CabFloor, const FVector& Up)
{
	if (bOwnTower || !Mesh)
	{
		return;
	}
	bOwnTower = true;
	const FTransform& Here = GetActorTransform();
	TowerEyeLocal = Here.InverseTransformPosition(CabFloor + Up * 900.0);
	for (int32 K = BeaconFlash; K >= 0 && K < FMath::Min(BeaconFlash + 2, Flashes.Num()); ++K)
	{
		FFlash& Fl = Flashes[K];
		Fl.Pos = Here.InverseTransformPosition(CabFloor + Up * 650.0);
		Fl.bOn = false;
		(Fl.bGreen ? FlashGreen : FlashWhite)->UpdateInstanceTransform(Fl.Index, FTransform(FQuat::Identity, Fl.Pos, FVector(0.0)), false, true);
	}
	UE_LOG(LogTemp, Log, TEXT("%s: beacon and tower camera moved to the tower from the obstacle data"), *Icao);
}

bool AAirportActor::FindTowerEye(const UWorld* InWorld, const FVector& Near, FVector& Eye)
{
	double Best = FMath::Square(1.5e6);
	bool bFound = false;
	for (TActorIterator<AAirportActor> It(InWorld); It; ++It)
	{
		if (It->TowerEyeLocal.IsZero())
		{
			continue;
		}
		const FVector At = It->GetActorTransform().TransformPosition(It->TowerEyeLocal);
		if (FVector::DistSquared(At, Near) < Best)
		{
			Best = FVector::DistSquared(At, Near);
			Eye = At;
			bFound = true;
		}
	}
	return bFound;
}
