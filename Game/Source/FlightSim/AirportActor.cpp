#include "AirportActor.h"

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

namespace
{
	constexpr double M = 100.0;                // Unreal units per metre
	const FLinearColor Asphalt(0.035f, 0.035f, 0.038f);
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
			Length = FVector::Dist(P0, P1) / M;
			Along = (P1 - P0).GetSafeNormal();
			Up = Geo->ComputeEastSouthUpToUnrealTransformation((P0 + P1) / 2).TransformVector(FVector::UpVector).GetSafeNormal();
			Right = FVector::CrossProduct(Up, Along).GetSafeNormal();
		}

		/** T metres from end 0, D to the right (facing end 1), Z above the surface. */
		FVector At(double T, double D, double Z) const
		{
			const double Bulge = T * (Length - T) / (2.0 * Geo::EarthRadiusM);
			return P0 + Along * (T * M) + Right * (D * M) + Up * ((Z + Bulge) * M);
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
			return T;
		}();
		static const TArray<FVector4> None;
		const TArray<FVector4>* G = Font.Find(C);
		return G ? *G : None;
	}

	struct FMeshBuilder
	{
		TArray<FVector> V;
		TArray<int32> I;
		TArray<FVector> N;
		TArray<FLinearColor> C;

		void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Up, const FLinearColor& Col)
		{
			const int32 Base = V.Num();
			V.Append({ A, B, Cc, D });
			N.Append({ Up, Up, Up, Up });
			C.Append({ Col, Col, Col, Col });
			// A, B, C, D go round anticlockwise seen from above (east right, north up), which is the
			// front for these meshes. (Checked by rendering: the other order is culled.)
			I.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 });
		}
	};

	const FLinearColor TaxiAsphalt(0.045f, 0.045f, 0.047f);
	const FLinearColor ApronConcrete(0.13f, 0.13f, 0.125f);
	const FLinearColor Yellow(0.8f, 0.55f, 0.02f);

	/**
	 * Builds flat shapes given in metres east and north of the airport, each vertex lifted onto the
	 * airport's surface height plus an offset (negative, so runways stay on top of taxiways and
	 * taxiways on top of aprons).
	 */
	struct FPavedBuilder
	{
		FMeshBuilder& Out;
		TFunction<FVector(const FVector2D&, double)> World;
		FVector Up;

		void Tri(FVector2D A, FVector2D B, FVector2D C, double Dz, const FLinearColor& Col)
		{
			if (FVector2D::CrossProduct(B - A, C - A) < 0)
			{
				Swap(B, C);  // anticlockwise from above
			}
			const int32 Base = Out.V.Num();
			Out.V.Append({ World(A, Dz), World(B, Dz), World(C, Dz) });
			Out.N.Append({ Up, Up, Up });
			Out.C.Append({ Col, Col, Col });
			Out.I.Append({ Base, Base + 1, Base + 2 });
		}

		/** Split until no edge is longer than 50 m, so big shapes follow the surface. */
		void TriFine(const FVector2D& A, const FVector2D& B, const FVector2D& C, double Dz, const FLinearColor& Col, int32 Depth = 0)
		{
			const double Longest = FMath::Max3(FVector2D::Distance(A, B), FVector2D::Distance(B, C), FVector2D::Distance(C, A));
			if (Longest <= 50 || Depth >= 6)
			{
				Tri(A, B, C, Dz, Col);
				return;
			}
			const FVector2D AB = (A + B) / 2, BC = (B + C) / 2, CA = (C + A) / 2;
			TriFine(A, AB, CA, Dz, Col, Depth + 1);
			TriFine(AB, B, BC, Dz, Col, Depth + 1);
			TriFine(CA, BC, C, Dz, Col, Depth + 1);
			TriFine(AB, BC, CA, Dz, Col, Depth + 1);
		}

		/** A band HalfWidth either side of A-B, cut into pieces of 40 m at most. */
		void Band(const FVector2D& A, const FVector2D& B, double HalfWidth, double Dz, const FLinearColor& Col)
		{
			const double Len = FVector2D::Distance(A, B);
			if (Len < 0.01)
			{
				return;
			}
			const FVector2D Dir = (B - A) / Len, R(Dir.Y, -Dir.X);
			const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(Len / 40.0));
			for (int32 K = 0; K < Pieces; ++K)
			{
				const FVector2D P0 = A + Dir * (Len * K / Pieces), P1 = A + Dir * (Len * (K + 1) / Pieces);
				Tri(P0 - R * HalfWidth, P0 + R * HalfWidth, P1 + R * HalfWidth, Dz, Col);
				Tri(P0 - R * HalfWidth, P1 + R * HalfWidth, P1 - R * HalfWidth, Dz, Col);
			}
		}

		void Disc(const FVector2D& C, double Radius, double Dz, const FLinearColor& Col)
		{
			constexpr int32 Sides = 12;
			for (int32 K = 0; K < Sides; ++K)
			{
				const double A0 = 2 * PI * K / Sides, A1 = 2 * PI * (K + 1) / Sides;
				Tri(C, C + Radius * FVector2D(FMath::Cos(A0), FMath::Sin(A0)), C + Radius * FVector2D(FMath::Cos(A1), FMath::Sin(A1)), Dz, Col);
			}
		}

		/** Ear clipping; holes and self-crossing outlines are not handled. */
		void Polygon(TArray<FVector2D> P, double Dz, const FLinearColor& Col)
		{
			if (P.Num() > 1 && P[0].Equals(P.Last(), 0.01))
			{
				P.Pop();
			}
			double Area = 0;
			for (int32 K = 0; K < P.Num(); ++K)
			{
				Area += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]);
			}
			if (Area < 0)
			{
				Algo::Reverse(P);
			}
			TArray<int32> Idx;
			for (int32 K = 0; K < P.Num(); ++K)
			{
				Idx.Add(K);
			}
			int32 Guard = 0;
			while (Idx.Num() > 3 && Guard++ < P.Num() * P.Num())
			{
				bool bClipped = false;
				for (int32 K = 0; K < Idx.Num() && !bClipped; ++K)
				{
					const FVector2D& A = P[Idx[(K + Idx.Num() - 1) % Idx.Num()]];
					const FVector2D& B = P[Idx[K]];
					const FVector2D& C = P[Idx[(K + 1) % Idx.Num()]];
					if (FVector2D::CrossProduct(B - A, C - B) <= 0)
					{
						continue;  // reflex corner
					}
					bool bEmpty = true;
					for (int32 Q : Idx)
					{
						const FVector2D& X = P[Q];
						if (&X != &A && &X != &B && &X != &C && FVector2D::CrossProduct(B - A, X - A) > 0
							&& FVector2D::CrossProduct(C - B, X - B) > 0 && FVector2D::CrossProduct(A - C, X - C) > 0)
						{
							bEmpty = false;
							break;
						}
					}
					if (bEmpty)
					{
						TriFine(A, B, C, Dz, Col);
						Idx.RemoveAt(K);
						bClipped = true;
					}
				}
				if (!bClipped)
				{
					break;
				}
			}
			if (Idx.Num() == 3)
			{
				TriFine(P[Idx[0]], P[Idx[1]], P[Idx[2]], Dz, Col);
			}
		}
	};

	/**
	 * Walls and a flat roof for one OpenStreetMap outline, in metres east and north of the airport.
	 * The walls go 3 m into the ground so no gap shows where the terrain dips. Returns 0 if the
	 * outline is too small or broken to build.
	 */
	int32 AddBuilding(FPavedBuilder& Roofs, TArray<FVector2D> P, const FPavement& B)
	{
		if (P.Num() > 1 && P[0].Equals(P.Last(), 0.01))
		{
			P.Pop();
		}
		double Area = 0;
		for (int32 K = 0; K < P.Num(); ++K)
		{
			Area += FVector2D::CrossProduct(P[K], P[(K + 1) % P.Num()]) / 2;
		}
		if (P.Num() < 3 || FMath::Abs(Area) < 15.0)
		{
			return 0;
		}
		if (Area < 0)
		{
			Algo::Reverse(P);  // anticlockwise, so the outside of each edge is on its right
		}
		// Linear colours, so they look about twice as light on screen.
		static const FLinearColor Wall[] = {
			FLinearColor(0.16f, 0.15f, 0.13f),   // other
			FLinearColor(0.10f, 0.13f, 0.17f),   // terminal: glass and steel
			FLinearColor(0.26f, 0.26f, 0.25f),   // hangar
			FLinearColor(0.30f, 0.30f, 0.29f),   // tower
			FLinearColor(0.11f, 0.11f, 0.11f) }; // parking
		// The walls' alpha tells M_Building how many windows to light at night: 0.5 terminals
		// (most), 0.6 offices and towers, 0.7 hangars and car parks (few). Everything else is 1.
		static const float Windows[] = { 0.6f, 0.5f, 0.7f, 0.6f, 0.7f };
		FLinearColor Col = Wall[int32(B.Use)];
		const FLinearColor RoofCol = Col * 1.3f;
		Col.A = Windows[int32(B.Use)];
		const double Base = B.MinHeightM > 0 ? B.MinHeightM : -3.0;
		FMeshBuilder& Out = Roofs.Out;
		for (int32 K = 0; K < P.Num(); ++K)
		{
			const FVector2D A = P[K], C = P[(K + 1) % P.Num()];
			const FVector2D Dir = (C - A).GetSafeNormal();
			if (Dir.IsNearlyZero())
			{
				continue;
			}
			const FVector2D Outward(Dir.Y, -Dir.X);
			const FVector2D Mid = (A + C) / 2;
			const FVector Normal = (Roofs.World(Mid + Outward, B.HeightM) - Roofs.World(Mid, B.HeightM)).GetSafeNormal();
			Out.Quad(Roofs.World(A, Base), Roofs.World(C, Base), Roofs.World(C, B.HeightM), Roofs.World(A, B.HeightM), Normal, Col);
		}
		Roofs.Polygon(MoveTemp(P), B.HeightM, RoofCol);
		return 1;
	}

	/**
	 * A box Length long along Dir and Width across, from Z0 to Z1 above the airport surface, in
	 * metres east and north of the airport. All six faces, so it can be seen from below.
	 */
	void AddBox(FPavedBuilder& B, const FVector2D& Centre, const FVector2D& Dir, double Length, double Width, double Z0, double Z1, const FLinearColor& Col)
	{
		const FVector2D Left(-Dir.Y, Dir.X);
		const FVector2D P[4] = {
			Centre - Dir * Length / 2 - Left * Width / 2, Centre + Dir * Length / 2 - Left * Width / 2,
			Centre + Dir * Length / 2 + Left * Width / 2, Centre - Dir * Length / 2 + Left * Width / 2 };  // anticlockwise from above
		const FVector Up = (B.World(Centre, Z1 + 1.0) - B.World(Centre, Z1)).GetSafeNormal();
		for (int32 K = 0; K < 4; ++K)
		{
			const FVector2D& A = P[K];
			const FVector2D& C = P[(K + 1) % 4];
			const FVector2D Mid = (A + C) / 2, Outward = (Mid - Centre).GetSafeNormal();
			const FVector Normal = (B.World(Mid + Outward, Z0) - B.World(Mid, Z0)).GetSafeNormal();
			B.Out.Quad(B.World(A, Z0), B.World(C, Z0), B.World(C, Z1), B.World(A, Z1), Normal, Col);
		}
		B.Out.Quad(B.World(P[0], Z1), B.World(P[1], Z1), B.World(P[2], Z1), B.World(P[3], Z1), Up, Col * 1.15f);
		B.Out.Quad(B.World(P[0], Z0), B.World(P[3], Z0), B.World(P[2], Z0), B.World(P[1], Z0), -Up, Col * 0.6f);
	}

	/**
	 * A jet bridge in its parked position beside a stand: a rotunda on the terminal at the gate, a
	 * two-part telescoping tunnel, a support leg on wheels and a cab drawn back 3 m from where a
	 * 777's forward left door (13 m behind the nose, sill 4.7 m up) would be. Returns false if the
	 * gate is too close to the stand or too far from it for a bridge to reach.
	 */
	bool AddJetBridge(FPavedBuilder& B, const FVector2D& Gate, const FVector2D& Nose, const FVector2D& Forward)
	{
		const FVector2D Left(-Forward.Y, Forward.X);
		const FVector2D Cab = Nose - Forward * 13.0 + Left * (3.1 + 3.0 + 2.0);
		const FVector2D Span = Cab - Gate;
		const double Len = Span.Size();
		if (Len < 10.0 || Len > 55.0)
		{
			return false;
		}
		const FVector2D Dir = Span / Len;
		const FLinearColor Steel(0.30f, 0.31f, 0.32f), Tunnel(0.42f, 0.43f, 0.44f), Dark(0.04f, 0.04f, 0.045f), Glass(0.05f, 0.07f, 0.09f);
		const double Floor = 4.6;
		// Rotunda on a column.
		AddBox(B, Gate, Dir, 1.4, 1.4, -1.0, Floor, Steel);
		AddBox(B, Gate, Dir, 4.6, 4.6, Floor - 0.3, Floor + 3.2, Steel);
		// Tunnel: the outer section from the rotunda, the inner one sliding out of it to the cab.
		const double Start = 2.3, End = Len - 2.0, Split = Start + (End - Start) * 0.55;
		AddBox(B, Gate + Dir * (Start + Split) / 2, Dir, Split - Start, 3.2, Floor - 0.2, Floor + 3.0, Tunnel);
		AddBox(B, Gate + Dir * (Split - 0.5 + End) / 2, Dir, End - Split + 0.5, 2.8, Floor, Floor + 2.8, Tunnel * 0.9f);
		// A band of windows along each side of the inner tunnel.
		AddBox(B, Gate + Dir * (Split + End) / 2, Dir, End - Split - 1.0, 2.84, Floor + 1.4, Floor + 2.1, Glass);
		// Cab, turned a little towards the aircraft, with dark glass and a canopy.
		const FVector2D CabDir = (Dir + Forward * 0.3).GetSafeNormal();
		AddBox(B, Cab, CabDir, 3.4, 4.0, Floor - 0.2, Floor + 3.0, Steel);
		AddBox(B, Cab, CabDir, 3.5, 3.2, Floor + 1.2, Floor + 2.4, Glass);
		// Support leg three quarters of the way out: two columns on a wheeled bogie.
		const FVector2D LegPos = Gate + Dir * (Start + (End - Start) * 0.72);
		const FVector2D Across(-Dir.Y, Dir.X);
		for (const double Side : { -1.0, 1.0 })
		{
			AddBox(B, LegPos + Across * Side * 1.0, Dir, 0.45, 0.45, 0.8, Floor - 0.2, Steel * 0.8f);
		}
		AddBox(B, LegPos, Dir, 1.4, 3.4, 0.25, 0.9, Steel * 0.7f);
		for (const double Side : { -1.0, 1.0 })
		{
			AddBox(B, LegPos + Across * Side * 1.3, Dir, 1.0, 0.5, -0.1, 0.9, Dark);
		}
		return true;
	}

	/** One panel of an airport sign: its legend and FAA colours. */
	struct FSignPanel
	{
		enum EStyle : uint8 { Mandatory, Location, Direction };
		FString Text;
		EStyle Style;
	};
	/** A sign array beside a taxiway: panels left to right as a pilot facing it reads them. */
	struct FSignSpot
	{
		FVector2D Pos, Facing;   // Facing: towards the pilot who reads it
		TArray<FSignPanel> Panels;
	};
}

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

	PrimaryActorTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	for (const TCHAR* Name : { TEXT("WhiteLights"), TEXT("GreenLights"), TEXT("RedLights"), TEXT("AmberLights") })
	{
		UInstancedStaticMeshComponent* L = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		L->SetupAttachment(Mesh);
		L->SetStaticMesh(Sphere.Object);
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		Lights.Add(L);
	}
	// A soft pool of light on the ground under the runway, approach and taxiway lights, one
	// instanced quad each, shown at night (M_LightPool).
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	for (const TCHAR* Name : { TEXT("WhitePools"), TEXT("GreenPools"), TEXT("RedPools"), TEXT("AmberPools") })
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

void AAirportActor::SetLightBrightness(double Brightness)
{
	LightBrightness = Brightness;
	// 0 by day, 1 at night, on the scale the game mode uses (400 by day, 2.5 at night).
	const double Night = FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0);
	for (UMaterialInstanceDynamic* Pool : PoolMaterials)
	{
		Pool->SetScalarParameterValue(TEXT("Brightness"), float(0.18 * Night));
	}
	for (UInstancedStaticMeshComponent* P : Pools)
	{
		P->SetVisibility(Night > 0.3);
	}
	if (BuildingMaterial)
	{
		BuildingMaterial->SetScalarParameterValue(TEXT("Night"), float(Night));
	}
	for (USpotLightComponent* F : Floods)
	{
		F->SetIntensity(float(22000.0 * Night));
		F->SetVisibility(Night > 0.3);
	}
	for (UMaterialInstanceDynamic* Glow : LightMaterials)
	{
		Glow->SetScalarParameterValue(TEXT("Brightness"), float(Brightness));
	}
}

void AAirportActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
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
		if (bWhite != P.bWhite)
		{
			bChanged = true;
			P.bWhite = bWhite;
			const FTransform On(FQuat::Identity, P.Pos, FVector(0.5)), Off(FQuat::Identity, P.Pos, FVector(0.0));
			Lights[White]->UpdateInstanceTransform(P.WhiteIndex, bWhite ? On : Off, false, true);
			Lights[Red]->UpdateInstanceTransform(P.RedIndex, bWhite ? Off : On, false, true);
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
		++Changed;
	}
	if (Changed)
	{
		Lights[Red]->MarkRenderStateDirty();
	}
	return Changed;
}

bool AAirportActor::IsStandTaken(const FAirport& Airport, const FStand& Stand)
{
	FString Departure = TEXT("KSFO"), PlayerGate;
	FParse::Value(FCommandLine::Get(), TEXT("Airport="), Departure);
	FParse::Value(FCommandLine::Get(), TEXT("Gate="), PlayerGate);
	return Airport.Icao.Equals(Departure, ESearchCase::IgnoreCase) && !FParse::Param(FCommandLine::Get(), TEXT("NoParked"))
		&& Stand.bHasGate && !Stand.Ref.Equals(PlayerGate, ESearchCase::IgnoreCase) && GetTypeHash(Stand.Ref) % 100 < 45;
}

FVector AAirportActor::RunwayPoint(const FRunway& Rwy, int32 End, double Along, double Across, double Up, const ACesiumGeoreference* Geo)
{
	const FRunwayFrame F(Rwy, Geo);
	return End == 0 ? F.At(Along, Across, Up) : F.At(F.Length - Along, -Across, Up);
}

void AAirportActor::Build(const FAirport& Airport, const ACesiumGeoreference* Geo)
{
	Icao = Airport.Icao;
#if WITH_EDITOR
	SetActorLabel(FString::Printf(TEXT("Airport %s"), *Icao));
#endif

	FMeshBuilder Paved, Marks;
	FVector Centre = FVector::ZeroVector;
	for (const FRunway& R : Airport.Runways)
	{
		Centre += FRunwayFrame(R, Geo).At(FRunwayFrame(R, Geo).Length / 2, 0, 0) / Airport.Runways.Num();
	}
	SetActorLocation(Centre);

	for (const FRunway& R : Airport.Runways)
	{
		const FRunwayFrame F(R, Geo);
		const double L = F.Length, HW = R.WidthM / 2;
		auto P = [&](double T, double D, double Z) { return F.At(T, D, Z) - Centre; };

		// Pavement in 100 m strips, 1.5 m wider than the runway each side.
		const int32 Strips = FMath::Max(1, FMath::CeilToInt32(L / 100.0));
		for (int32 S = 0; S < Strips; ++S)
		{
			const double T0 = L * S / Strips, T1 = L * (S + 1) / Strips;
			Paved.Quad(P(T0, -HW - 1.5, 0), P(T0, HW + 1.5, 0), P(T1, HW + 1.5, 0), P(T1, -HW - 1.5, 0), F.Up, Asphalt);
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

	// Lights. Sizes are sphere diameters in metres; in-pavement lights sit just above the paint.
	for (UInstancedStaticMeshComponent* L : Lights)
	{
		L->ClearInstances();
	}
	Papis.Reset();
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
		Pools[Colour]->AddInstance(FTransform(FQuat::FindBetweenNormals(FVector::UpVector, Up), At, FVector(RadiusM * 2.0, RadiusM * 2.0, 1.0)), /*bWorldSpace=*/false);
	};
	for (const FRunway& R : Airport.Runways)
	{
		const FRunwayFrame F(R, Geo);
		const double L = F.Length, HW = R.WidthM / 2;
		const bool bBig = R.WidthM >= 45;
		FDirectional& Dirs = Directional.AddDefaulted_GetRef();
		Dirs.Dir = F.Along;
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
				Pool(White, F.At(T, D, 0.03) - Centre, F.Up, 9.0);
			}
		}
		int32 Count = 0;
		auto CentreColour = [&](double ToGo) { return ToGo < 300.0 || (ToGo < 900.0 && Count % 2) ? Red : White; };
		for (double T = 15.0; bBig && T < L; T += 15.0, ++Count)
		{
			TwoWay(CentreColour(L - T), CentreColour(T), F.At(T, 0.6, 0.06) - Centre, 0.22);
			Pool(White, F.At(T, 0.6, 0.03) - Centre, F.Up, 4.0);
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
			// An approach light system on the long, wide runways: a bar of five every 30 m out to
			// 720 m, with a 30 m crossbar at 300 m, on stands 1 m up.
			if (bBig && L >= 2400)
			{
				for (double Out = 60.0; Out <= 720.0; Out += 30.0)
				{
					for (double D = -2.0; D <= 2.01; D += 1.0)
					{
						Light(White, At(Thr - Out, D, 1.0), 0.4);
						Pool(White, At(Thr - Out, D, 0.05), F.Up, 4.0);
					}
				}
				for (double D = -15.0; D <= 15.01; D += 1.5)
				{
					Light(White, At(Thr - 300.0, D, 1.0), 0.4);
				}
			}
			// PAPI: four boxes left of the runway 300 m past the threshold, showing white above
			// 3.5, 3.17, 2.83 and 2.5 degrees from the inner one out, so two white and two red is
			// on a 3 degree glide path.
			const double Angles[] = { 3.5, 3.1667, 2.8333, 2.5 };
			for (int32 K = 0; K < 4; ++K)
			{
				const FVector Pos = At(Thr + 300.0, -HW - 15.0 - 9.0 * K, 0.8);
				FPapi P{ Pos, F.Up, Angles[K], Light(White, Pos, 0.0), Light(Red, Pos, 0.5), false };
				Papis.Add(P);
			}
		}
	}

	// Taxiways and aprons from OpenStreetMap, on the airport's surface height.
	FMeshBuilder Taxi, TaxiMarks;
	const FVector Up = Geo->ComputeEastSouthUpToUnrealTransformation(Centre).TransformVector(FVector::UpVector).GetSafeNormal();
	auto World = [&](const FVector2D& Metres, double Dz)
	{
		const FVector2D LL = Geo::FromLocal(Airport.Lat, Airport.Lon, Metres);
		return Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(LL.X, LL.Y, Airport.SurfaceHeight(LL.Y, LL.X) + Dz)) - Centre;
	};
	FPavedBuilder Surface{ Taxi, World, Up }, Lines{ TaxiMarks, World, Up };
	TArray<TPair<FVector2D, FVector2D>> RunwayAxes;
	for (const FRunway& R : Airport.Runways)
	{
		RunwayAxes.Add({ Geo::ToLocal(Airport.Lat, Airport.Lon, R.Ends[0].Lat, R.Ends[0].Lon), Geo::ToLocal(Airport.Lat, Airport.Lon, R.Ends[1].Lat, R.Ends[1].Lon) });
	}
	FMeshBuilder Built;
	FPavedBuilder Roofs{ Built, World, Up };
	int32 NumBuildings = 0;
	TArray<FSignSpot> SignSpots;
	struct FNamedWay { FString Ref; double HW; TArray<FVector2D> P; };
	TArray<FNamedWay> NamedWays;
	for (const FPavement& Pv : Airport.Pavements)
	{
		TArray<FVector2D> P;
		for (const FVector2D& LL : Pv.LonLat)
		{
			P.Add(Geo::ToLocal(Airport.Lat, Airport.Lon, LL.Y, LL.X));
		}
		if (Pv.Kind == FPavement::EKind::Building)
		{
			NumBuildings += AddBuilding(Roofs, MoveTemp(P), Pv);
			continue;
		}
		if (Pv.IsArea())
		{
			const bool bApron = Pv.Kind == FPavement::EKind::Apron;
			Surface.Polygon(P, bApron ? -0.15 : -0.10, bApron ? ApronConcrete : TaxiAsphalt);
			continue;
		}
		const double HW = Pv.WidthM / 2;
		if (!Pv.Ref.IsEmpty())
		{
			NamedWays.Add({ Pv.Ref, HW, P });
		}
		double Carry = 0;  // metres to the next green centreline light, every 30 m along the way
		for (int32 K = 0; K + 1 < P.Num(); ++K)
		{
			Surface.Band(P[K], P[K + 1], HW, -0.08, TaxiAsphalt);
			Lines.Band(P[K], P[K + 1], 0.15, -0.04, Yellow);
			const double Len = FVector2D::Distance(P[K], P[K + 1]);
			for (; Carry < Len; Carry += 30.0)
			{
				Light(Green, World(FMath::Lerp(P[K], P[K + 1], Carry / Len), 0.0), 0.2);
				Pool(Green, World(FMath::Lerp(P[K], P[K + 1], Carry / Len), 0.02), Up, 5.0);
			}
			Carry -= Len;
		}
		for (const FVector2D& Node : P)
		{
			Surface.Disc(Node, HW, -0.08, TaxiAsphalt);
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
					}
					for (double Edge : { -1.0, 1.0 })
					{
						const FVector At = World(X + Away * 5.0 + U * Edge * (Span + 3.0), 0.8);
						Guards.Add({ Light(Amber, At, 0.3), At, Edge > 0 });
					}
					for (int32 L = 0; L < 4; ++L)
					{
						const FVector2D O = X + Away * (L * 0.45);
						if (L >= 2)
						{
							Lines.Band(O - U * Span, O + U * Span, 0.15, -0.04, Yellow);
							continue;
						}
						for (double S = -Span; S < Span; S += 1.8)
						{
							Lines.Band(O + U * S, O + U * FMath::Min(S + 0.9, Span), 0.15, -0.04, Yellow);
						}
					}
				}
			}
		}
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
					++Junctions;
				}
			}
		}
	}

	// Apron floodlights: a 25 m mast behind every second gate stand, between it and the next,
	// with a spotlight that lights the apron around it at night.
	for (USpotLightComponent* F : Floods)
	{
		if (F)
		{
			F->DestroyComponent();
		}
	}
	Floods.Reset();
	{
		int32 K = 0;
		TArray<FVector2D> Masts;
		for (const FStand& St : Airport.Stands)
		{
			if (!St.bHasGate || (K++ % 2) || Floods.Num() >= 80)
			{
				continue;
			}
			const FVector2D Nose = Geo::ToLocal(Airport.Lat, Airport.Lon, St.Lat, St.Lon);
			const double H = FMath::DegreesToRadians(St.HeadingDeg);
			const FVector2D Fwd(FMath::Sin(H), FMath::Cos(H)), Right(Fwd.Y, -Fwd.X);
			const FVector2D At = Nose - Fwd * 85.0 + Right * 32.0;
			if (Masts.ContainsByPredicate([&](const FVector2D& Mast) { return FVector2D::Distance(Mast, At) < 50.0; }))
			{
				continue;
			}
			Masts.Add(At);
			AddBox(Roofs, At, Fwd, 0.7, 0.7, -1.0, 25.0, FLinearColor(0.25f, 0.25f, 0.25f));
			AddBox(Roofs, At, Right, 4.0, 1.2, 25.0, 26.0, FLinearColor(0.2f, 0.2f, 0.2f));
			Light(White, World(At, 24.8), 0.5);
			USpotLightComponent* F = NewObject<USpotLightComponent>(this);
			F->SetupAttachment(Mesh);
			F->RegisterComponent();
			F->SetRelativeLocation(World(At, 24.5));
			F->SetWorldRotation((-Up).Rotation());
			F->SetIntensityUnits(ELightUnits::Lumens);
			F->SetIntensity(0.0f);
			F->SetLightColor(FLinearColor(1.0f, 0.85f, 0.65f));
			F->SetAttenuationRadius(9000.0f);
			F->SetOuterConeAngle(62.0f);
			F->SetInnerConeAngle(35.0f);
			F->SetCastShadows(false);
			F->SetVisibility(false);
			Floods.Add(F);
		}
	}

	// Jet bridges at stands whose gate is mapped on the terminal.
	int32 NumBridges = 0;
	for (const FStand& St : Airport.Stands)
	{
		if (St.bHasGate)
		{
			const FVector2D Nose = Geo::ToLocal(Airport.Lat, Airport.Lon, St.Lat, St.Lon);
			const FVector2D Gate = Geo::ToLocal(Airport.Lat, Airport.Lon, St.GateLat, St.GateLon);
			const double H = FMath::DegreesToRadians(St.HeadingDeg);
			NumBridges += AddJetBridge(Roofs, Gate, Nose, FVector2D(FMath::Sin(H), FMath::Cos(H))) ? 1 : 0;
		}
	}

	// Parked airliners at the departure airport (-Airport=, default KSFO), unless -NoParked.
	for (USkeletalMeshComponent* P : Parked)
	{
		if (P)
		{
			P->DestroyComponent();
		}
	}
	Parked.Reset();
	USkeletalMesh* Airliner = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Aircraft/B777_300ER/B777_300ER.B777_300ER"));
	for (const FStand& St : Airport.Stands)
	{
		if (!Airliner || !IsStandTaken(Airport, St))
		{
			continue;
		}
		// The 777 spans 65 m; at stands closer together than that it shrinks to about a narrow-body's size.
		const FVector2D Nose = Geo::ToLocal(Airport.Lat, Airport.Lon, St.Lat, St.Lon);
		double Nearest = 1e9;
		for (const FStand& Other : Airport.Stands)
		{
			if (&Other != &St)
			{
				Nearest = FMath::Min(Nearest, FVector2D::Distance(Nose, Geo::ToLocal(Airport.Lat, Airport.Lon, Other.Lat, Other.Lon)));
			}
		}
		const double Scale = FMath::Clamp(Nearest / 68.0, 0.5, 1.0);
		const double H = FMath::DegreesToRadians(St.HeadingDeg);
		const FVector At = World(Nose, 0.0), Ahead = World(Nose + FVector2D(FMath::Sin(H), FMath::Cos(H)) * 20.0, 0.0);
		USkeletalMeshComponent* P = NewObject<USkeletalMeshComponent>(this);
		P->SetupAttachment(Mesh);
		P->SetSkinnedAssetAndUpdate(Airliner);
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->SetComponentTickEnabled(false);   // parked: the reference pose, gear down, nothing moving
		P->bRenderStatic = true;             // drawn like a static mesh, with no skinning each frame
		P->SetCachedMaxDrawDistance(800000.0f);
		P->SetCastShadow(false);             // dozens of extra shadow casters cost too much frame time
		P->SetRelativeLocationAndRotation(At, FRotator(0, (Ahead - At).Rotation().Yaw, 0));
		P->SetRelativeScale3D(FVector(Scale));
		P->RegisterComponent();
		Parked.Add(P);
	}
	if (!Parked.IsEmpty())
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d parked airliners"), *Icao, Parked.Num());
	}

	// The signs: boards on a dark base in the building mesh, legends as text on both faces.
	for (UTextRenderComponent* T : SignTexts)
	{
		if (T)
		{
			T->DestroyComponent();
		}
	}
	SignTexts.Reset();
	constexpr double SignBottom = 0.55, SignTop = 1.65, Glyph = 0.75;
	for (const FSignSpot& Spot : SignSpots)
	{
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
			static const FLinearColor Board[] = { FLinearColor(0.6f, 0.01f, 0.01f), FLinearColor(0.01f, 0.01f, 0.01f), FLinearColor(0.75f, 0.5f, 0.01f) };
			static const FColor Legend[] = { FColor::White, FColor(255, 205, 30), FColor(10, 10, 10) };
			AddBox(Roofs, C, Right, Widths[K] - 0.04, 0.3, SignBottom, SignTop, Board[Panel.Style]);
			for (const double Side : { 1.0, -1.0 })
			{
				const FVector Pos = World(C + Spot.Facing * Side * 0.16, (SignBottom + SignTop) / 2);
				const FVector Out = (World(C + Spot.Facing * Side * 2.0, 0) - World(C, 0)).GetSafeNormal2D();
				UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
				T->SetupAttachment(Mesh);
				T->SetRelativeLocationAndRotation(Pos, Out.Rotation());
				T->SetHorizontalAlignment(EHTA_Center);
				T->SetVerticalAlignment(EVRTA_TextCenter);
				T->SetWorldSize(float(Glyph * M));
				T->SetTextRenderColor(Legend[Panel.Style]);
				T->SetText(FText::FromString(Panel.Text));
				T->SetCastShadow(false);
				T->LDMaxDrawDistance = float(1500.0 * M);
				T->RegisterComponent();
				SignTexts.Add(T);
			}
		}
	}

	bBuiltWithOsm = Airport.Osm == FAirport::EOsm::Loaded;

	Mesh->ClearAllMeshSections();
	Mesh->CreateMeshSection_LinearColor(0, Paved.V, Paved.I, Paved.N, {}, Paved.C, {}, /*bCreateCollision=*/true);
	Mesh->CreateMeshSection_LinearColor(1, Marks.V, Marks.I, Marks.N, {}, Marks.C, {}, /*bCreateCollision=*/false);
	Mesh->CreateMeshSection_LinearColor(2, Taxi.V, Taxi.I, Taxi.N, {}, Taxi.C, {}, /*bCreateCollision=*/true);
	Mesh->CreateMeshSection_LinearColor(3, TaxiMarks.V, TaxiMarks.I, TaxiMarks.N, {}, TaxiMarks.C, {}, /*bCreateCollision=*/false);
	Buildings->ClearAllMeshSections();
	Buildings->CreateMeshSection_LinearColor(0, Built.V, Built.I, Built.N, {}, Built.C, {}, /*bCreateCollision=*/false);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VertexColor.M_VertexColor")))
	{
		for (int32 Section = 0; Section < 4; ++Section)
		{
			Mesh->SetMaterial(Section, Mat);
		}
		Buildings->SetMaterial(0, Mat);
	}
	if (UMaterialInterface* BuildingMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Building.M_Building")))
	{
		BuildingMaterial = UMaterialInstanceDynamic::Create(BuildingMat, this);
		Buildings->SetMaterial(0, BuildingMaterial);
	}
	if (PoolMaterials.IsEmpty())
	{
		if (UMaterialInterface* PoolMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_LightPool.M_LightPool")))
		{
			const FLinearColor Colours[] = { FLinearColor(1.0f, 0.75f, 0.45f), FLinearColor(0.1f, 1.0f, 0.35f), FLinearColor(1.0f, 0.08f, 0.04f), FLinearColor(1.0f, 0.5f, 0.08f) };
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
			// Linear colours: warm white, aviation green, red and amber.
			const FLinearColor Colours[] = { FLinearColor(1.0f, 0.8f, 0.55f), FLinearColor(0.05f, 1.0f, 0.3f), FLinearColor(1.0f, 0.04f, 0.02f), FLinearColor(1.0f, 0.45f, 0.03f) };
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
	if (NumBuildings)
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d buildings, %d jet bridges, %d signs, %d triangles"), *Icao, NumBuildings, NumBridges, SignSpots.Num(), Built.I.Num() / 3);
	}
	{
		UE_LOG(LogTemp, Log, TEXT("%s: %d white, %d green, %d red and %d amber lights, %d PAPI boxes"), *Icao, Lights[White]->GetInstanceCount(),
			Lights[Green]->GetInstanceCount(), Lights[Red]->GetInstanceCount(), Lights[Amber]->GetInstanceCount(), Papis.Num());
	}
}
