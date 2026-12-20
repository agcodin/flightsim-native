#include "CruiseTraffic.h"

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "CesiumGeoreference.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GeoData.h"
#include "JSBSimMovementComponent.h"

namespace
{
	const TCHAR* const CruiseAirlines[] = { TEXT("UAL"), TEXT("DAL"), TEXT("AAL"), TEXT("SWA"), TEXT("BAW"), TEXT("DLH"), TEXT("AFR"), TEXT("KLM"), TEXT("JAL"), TEXT("ACA") };

	/** The point Nm nautical miles from Lat, Lon on a course of Deg (flat earth: fine over 60 nm). */
	void Offset(double Lat, double Lon, double Deg, double Nm, double& OutLat, double& OutLon)
	{
		const double M = Nm * 1852.0, C = FMath::DegreesToRadians(Deg);
		OutLat = Lat + M * FMath::Cos(C) / 110540.0;
		OutLon = Lon + M * FMath::Sin(C) / (111320.0 * FMath::Max(0.1, FMath::Cos(FMath::DegreesToRadians(Lat))));
	}
}

ACruiseTrafficActor::ACruiseTrafficActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Rng.Initialize(int32(FPlatformTime::Cycles()));
	bTcasTest = FParse::Param(FCommandLine::Get(), TEXT("TcasTest"));
	bOff = FParse::Param(FCommandLine::Get(), TEXT("NoCruiseTraffic"));
}

void ACruiseTrafficActor::Spawn(const AAircraftPawn* Me, double AheadNm, double OffDeg, double HeadingDeg, double AltFt, double Kts)
{
	const FAircraftState& S = Me->FDM->AircraftState;
	FCruise& C = Planes.AddDefaulted_GetRef();
	Offset(S.Latitude, S.Longitude, S.LocalEulerAngles.Yaw + OffDeg, AheadNm, C.Lat, C.Lon);
	C.HeadingDeg = FMath::Fmod(HeadingDeg + 360.0, 360.0);
	C.AltFt = AltFt;
	C.Kts = Kts;
	C.Callsign = FString::Printf(TEXT("%s%d"), CruiseAirlines[Rng.RandRange(0, UE_ARRAY_COUNT(CruiseAirlines) - 1)], Rng.RandRange(10, 2999));
	// The jets only: a 737, an A320 or a 777.
	TArray<const FAircraftType*> Jets;
	for (const FAircraftType& T : FAircraftType::All())
	{
		if (!T.bPiston)
		{
			Jets.Add(&T);
		}
	}
	if (!Jets.IsEmpty())
	{
		USkeletalMeshComponent* M = NewObject<USkeletalMeshComponent>(this);
		M->SetupAttachment(RootComponent);
		M->SetSkinnedAssetAndUpdate(LoadObject<USkeletalMesh>(nullptr, *Jets[Rng.RandRange(0, Jets.Num() - 1)]->Mesh));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCachedMaxDrawDistance(6000000.0f);
		M->SetUsingAbsoluteLocation(true);
		M->SetUsingAbsoluteRotation(true);
		M->RegisterComponent();
		Meshes.Add(M);
		C.Mesh = M;
	}
	UE_LOG(LogTemp, Display, TEXT("Cruise traffic: %s %.0f nm ahead, heading %.0f at %.0f ft, %.0f kt"), *C.Callsign, AheadNm, C.HeadingDeg, C.AltFt, C.Kts);
}

void ACruiseTrafficActor::Place(FCruise& C) const
{
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!Geo || !C.Mesh)
	{
		return;
	}
	const double Height = C.AltFt * 0.3048 + FGeoid::Height(C.Lat, C.Lon);
	const FVector At = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(C.Lon, C.Lat, Height));
	const FMatrix Esu = Geo->ComputeEastSouthUpToUnrealTransformation(At);
	const FVector East = Esu.TransformVector(FVector::XAxisVector).GetSafeNormal();
	const FVector North = -Esu.TransformVector(FVector::YAxisVector).GetSafeNormal();
	const FVector Up = Esu.TransformVector(FVector::ZAxisVector).GetSafeNormal();
	const double H = FMath::DegreesToRadians(C.HeadingDeg);
	const FVector Fwd = East * FMath::Sin(H) + North * FMath::Cos(H);
	C.Mesh->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromXZ(Fwd, Up).Rotator());
}

void ACruiseTrafficActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AAircraftPawn* Me = Cast<AAircraftPawn>(GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr);
	if (!Me || !Me->FDM)
	{
		return;
	}
	// The player's pause and simulation rate apply here too.
	const double Dt = FMath::Min(double(DeltaSeconds) * Me->CustomTimeDilation, 0.5);
	if (Dt <= 0.0)
	{
		return;
	}
	Clock += Dt;
	const FAircraftState& S = Me->FDM->AircraftState;
	const double MyFt = S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;
	if (bTcasTest && !bTcasSent && S.AltitudeAGLFt > 3000.0)
	{
		// Head on at 250 kt, 200 ft above where the player will be at the closest point (about 50 s
		// away at the test's speeds), so a climb or descent doesn't take it out of conflict.
		bTcasSent = true;
		const double Closing = (S.GroundSpeedKts + 250.0) * 0.514444;
		const double ToCpa = 7.0 * 1852.0 / FMath::Max(Closing, 50.0);
		Spawn(Me, 7.0, 0.0, S.LocalEulerAngles.Yaw + 180.0, MyFt + S.AltitudeRateFtps * ToCpa + 200.0, 250.0);
	}
	if (!bOff && Clock >= NextSpawn)
	{
		NextSpawn = Clock + Rng.FRandRange(120.0, 200.0);
		if (MyFt > 10000.0 && Planes.Num() < 3)
		{
			// The other way, on a level 1,000 or 2,000 ft away, crossing at up to 40 degrees.
			const double Sep = (Rng.FRand() < 0.5 ? 1000.0 : 2000.0) * (Rng.FRand() < 0.5 ? -1.0 : 1.0);
			const double Level = FMath::RoundToDouble((MyFt + Sep) / 1000.0) * 1000.0;
			Spawn(Me, Rng.FRandRange(25.0, 40.0), Rng.FRandRange(-8.0, 8.0), S.LocalEulerAngles.Yaw + 180.0 + Rng.FRandRange(-40.0, 40.0),
				FMath::Max(Level, 8000.0), Rng.FRandRange(420.0, 480.0));
		}
	}
	for (int32 K = Planes.Num() - 1; K >= 0; --K)
	{
		FCruise& C = Planes[K];
		Offset(C.Lat, C.Lon, C.HeadingDeg, C.Kts * Dt / 3600.0, C.Lat, C.Lon);
		double Brg;
		if (AAircraftPawn::GreatCircle(S.Latitude, S.Longitude, C.Lat, C.Lon, Brg) > 60.0 * 1852.0)
		{
			if (C.Mesh)
			{
				Meshes.Remove(C.Mesh);
				C.Mesh->DestroyComponent();
			}
			Planes.RemoveAt(K);
			continue;
		}
		Place(C);
	}
}

TArray<FTrafficInfo> ACruiseTrafficActor::GetTraffic() const
{
	TArray<FTrafficInfo> Out;
	for (const FCruise& C : Planes)
	{
		FTrafficInfo& I = Out.AddDefaulted_GetRef();
		I.Callsign = C.Callsign;
		I.Lat = C.Lat;
		I.Lon = C.Lon;
		I.AltitudeFt = C.AltFt;
		I.HeadingDeg = C.HeadingDeg;
		I.SpeedKts = C.Kts;
		I.bOnGround = false;
	}
	return Out;
}
