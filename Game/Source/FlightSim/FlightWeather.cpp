#include "FlightWeather.h"

#include "AircraftPawn.h"
#include "AircraftTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "CesiumGeoreference.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "FlightSimGameMode.h"
#include "GameFramework/PlayerController.h"
#include "JSBSimMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

DEFINE_LOG_CATEGORY_STATIC(LogFlightWeather, Log, All);

namespace
{
	FString PrecipNow;
	double ShowerClock = 0;

	bool IsSnow(const FString& P)
	{
		return P.Contains(TEXT("SN")) || P.Contains(TEXT("SG")) || P.Contains(TEXT("PL"));
	}
}

FString FlightWeather::Label(const FString& Kind)
{
	static const TMap<FString, FString> Words = {
		{ TEXT("RANDOM"), TEXT("Surprise me") }, { TEXT("LIVE"), TEXT("Live weather (METAR)") }, { TEXT("CLEAR"), TEXT("Clear") }, { TEXT("FEW"), TEXT("A few clouds") },
		{ TEXT("SCATTERED"), TEXT("Scattered clouds") }, { TEXT("BROKEN"), TEXT("Mostly cloudy") }, { TEXT("OVERCAST"), TEXT("Overcast") }, { TEXT("RAIN"), TEXT("Rain") },
		{ TEXT("STORM"), TEXT("Thunderstorm") }, { TEXT("SNOW"), TEXT("Snow") }, { TEXT("FOG"), TEXT("Fog") } };
	const FString* Found = Words.Find(Kind);
	return Found ? *Found : Kind;
}

void FlightWeather::ApplyToCommandLine(double Lat)
{
	FString Kind;
	if (FParse::Value(FCommandLine::Get(), TEXT("Weather="), Kind))
	{
		const FString Given = TEXT("-Weather=") + Kind;
		Kind = Kind.ToUpper();
		FRandomStream Rng{ static_cast<int32>(FPlatformTime::Cycles()) };
		// The time of year, from the longest day (1) to the shortest (-1) where the airport is.
		const double Season = FMath::Cos((FDateTime::UtcNow().GetDayOfYear() - 172) / 365.25 * 2.0 * UE_DOUBLE_PI) * (Lat >= 0 ? 1.0 : -1.0);
		const double TempC = 28.0 - 0.45 * FMath::Max(FMath::Abs(Lat) - 10.0, 0.0) + 0.27 * FMath::Abs(Lat) * Season + Rng.FRandRange(-4.0f, 4.0f);
		if (Kind == TEXT("RANDOM"))
		{
			struct FChance { const TCHAR* Kind; double Weight; };
			const bool bCold = TempC < 2.0, bWarm = TempC > 12.0;
			const FChance Chances[] = { { TEXT("CLEAR"), 12 }, { TEXT("FEW"), 17 }, { TEXT("SCATTERED"), 23 }, { TEXT("BROKEN"), 16 }, { TEXT("OVERCAST"), 9 },
				{ TEXT("RAIN"), bCold ? 0.0 : 11.0 }, { TEXT("STORM"), bWarm ? 7.0 : 2.0 }, { TEXT("SNOW"), bCold ? 13.0 : 0.0 }, { TEXT("FOG"), 4 } };
			double Total = 0;
			for (const FChance& C : Chances)
			{
				Total += C.Weight;
			}
			double Roll = Rng.FRand() * Total;
			for (const FChance& C : Chances)
			{
				Kind = C.Kind;
				if ((Roll -= C.Weight) < 0)
				{
					break;
				}
			}
		}
		FString Added;
		auto Add = [&](const TCHAR* Flag, const FString& Value)
		{
			if (!FCString::Stristr(FCommandLine::Get(), *FString::Printf(TEXT("-%s="), Flag)))
			{
				Added += FString::Printf(TEXT(" -%s=%s"), Flag, *Value);
			}
		};
		auto Layer = [&](const TCHAR* Cover, int32 Low, int32 High) { Add(TEXT("Clouds"), FString::Printf(TEXT("%s%03d"), Cover, Rng.RandRange(Low, High))); };
		int32 WindLow = 0, WindHigh = 12;
		bool bKnown = true;
		if (Kind == TEXT("FEW"))
		{
			Layer(TEXT("FEW"), 30, 60);
		}
		else if (Kind == TEXT("SCATTERED"))
		{
			Layer(TEXT("SCT"), 25, 55);
		}
		else if (Kind == TEXT("BROKEN"))
		{
			Layer(TEXT("BKN"), 20, 45);
			WindHigh = 15;
		}
		else if (Kind == TEXT("OVERCAST"))
		{
			Layer(TEXT("OVC"), 10, 35);
		}
		else if (Kind == TEXT("RAIN"))
		{
			static const TCHAR* const Hard[] = { TEXT("-RA"), TEXT("RA"), TEXT("RA"), TEXT("+RA") };
			Layer(TEXT("OVC"), 12, 28);
			Add(TEXT("Precip"), Hard[Rng.RandRange(0, 3)]);
			Add(TEXT("Visibility"), FString::FromInt(Rng.RandRange(40, 90) * 100));
			WindLow = 6;
			WindHigh = 18;
		}
		else if (Kind == TEXT("STORM"))
		{
			Layer(TEXT("BKN"), 22, 35);
			Add(TEXT("Precip"), Rng.FRand() < 0.5f ? TEXT("+TSRA") : TEXT("TSRA"));
			Add(TEXT("Visibility"), FString::FromInt(Rng.RandRange(50, 90) * 100));
			WindLow = 10;
			WindHigh = 20;
			Add(TEXT("Gust"), FString::FromInt(Rng.RandRange(8, 14)));
		}
		else if (Kind == TEXT("SNOW"))
		{
			Layer(TEXT("OVC"), 10, 25);
			Add(TEXT("Precip"), Rng.FRand() < 0.5f ? TEXT("-SN") : TEXT("SN"));
			Add(TEXT("Visibility"), FString::FromInt(Rng.RandRange(18, 50) * 100));
			WindLow = 3;
		}
		else if (Kind == TEXT("FOG"))
		{
			Layer(TEXT("OVC"), 3, 8);
			Add(TEXT("Visibility"), FString::FromInt(Rng.RandRange(6, 16) * 100));
			WindHigh = 4;
		}
		else if (Kind != TEXT("CLEAR"))
		{
			bKnown = false;
			UE_LOG(LogFlightWeather, Warning, TEXT("-Weather=%s not understood; use one of the kinds in FlightWeather.h"), *Kind);
		}
		if (bKnown)
		{
			if (const int32 Kt = Rng.RandRange(WindLow, WindHigh); Kt >= 2)
			{
				Add(TEXT("Wind"), FString::Printf(TEXT("%03d/%d"), Rng.RandRange(1, 36) * 10, Kt));
			}
			Add(TEXT("Temperature"), FString::Printf(TEXT("%.0f"), Kind == TEXT("SNOW") ? FMath::Min(TempC, -1.0) : TempC));
			Add(TEXT("Altimeter"), FString::Printf(TEXT("%.2f"), Kind == TEXT("STORM") || Kind == TEXT("RAIN") || Kind == TEXT("SNOW") ? Rng.FRandRange(29.55f, 29.85f) : Rng.FRandRange(29.88f, 30.25f)));
		}
		FCommandLine::Set(*(FString(FCommandLine::Get()).Replace(*Given, TEXT("")) + Added));
		UE_LOG(LogFlightWeather, Log, TEXT("Weather %s:%s"), *Kind, *Added);
	}
	PrecipNow.Reset();
	FParse::Value(FCommandLine::Get(), TEXT("Precip="), PrecipNow, false);
	PrecipNow = PrecipNow.ToUpper();
	ShowerClock = 0;
}

const FString& FlightWeather::Precip()
{
	return PrecipNow;
}

double FlightWeather::RainNow()
{
	// How hard it falls from the weather group: + heavy, - light, drizzle lighter still.
	const FString& P = PrecipNow;
	if (!(P.Contains(TEXT("RA")) || P.Contains(TEXT("DZ")) || P.Contains(TEXT("SH")) || P.Contains(TEXT("TS")) || IsSnow(P)))
	{
		return 0.0;
	}
	const double Steady = (P.StartsWith(TEXT("+")) ? 1.0 : P.StartsWith(TEXT("-")) ? 0.35 : 0.65) * (P.Contains(TEXT("DZ")) && !P.Contains(TEXT("RA")) ? 0.5 : 1.0);
	// It eases to about half and picks up again every six minutes or so, starting at its full strength.
	return Steady * (0.78 + 0.22 * FMath::Cos(ShowerClock / 360.0 * 2.0 * UE_DOUBLE_PI));
}

FString FlightWeather::Describe()
{
	const FString& P = PrecipNow;
	const FString How = P.StartsWith(TEXT("+")) ? TEXT("heavy ") : P.StartsWith(TEXT("-")) ? TEXT("light ") : TEXT("");
	return P.Contains(TEXT("TS")) ? TEXT("thunderstorm, ") + How + TEXT("rain") : IsSnow(P) ? How + TEXT("snow") : P.Contains(TEXT("RA")) ? How + TEXT("rain")
		: P.Contains(TEXT("DZ")) ? How + TEXT("drizzle") : FString();
}

AFlightWeatherActor::AFlightWeatherActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;   // after the camera has moved
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Rng.Initialize(int32(FPlatformTime::Cycles()));
	CloudPhase = Rng.FRandRange(0.0f, 6.28f);
}

void AFlightWeatherActor::SetCloud(UMaterialInstanceDynamic* Material, double Coverage, double BaseM)
{
	Cloud = Material;
	CloudCover = Coverage;
	CloudBaseM = BaseM;
}

void AFlightWeatherActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!PC || !PC->PlayerCameraManager || !Geo || DeltaSeconds <= 0.0f)
	{
		return;
	}
	ShowerClock += DeltaSeconds;
	CloudClock += DeltaSeconds;
	// Broken and thinner layers open up and close in over about ten minutes. An overcast stays shut.
	if (Cloud && CloudCover < 0.5 && FMath::Fmod(CloudClock, 2.0) < DeltaSeconds)
	{
		Cloud->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), float(CloudCover + 0.045 * (FMath::Sin(CloudClock / 600.0 * 2.0 * UE_DOUBLE_PI + CloudPhase) - FMath::Sin(CloudPhase))));
	}
	const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
	const FVector Up = Geo->ComputeEastSouthUpToUnrealTransformation(Eye).TransformVector(FVector::ZAxisVector).GetSafeNormal();
	UpdateDrops(DeltaSeconds, Eye, Up);
	UpdateLightning(DeltaSeconds, Eye, Up);
}

void AFlightWeatherActor::UpdateDrops(double Dt, const FVector& Eye, const FVector& Up)
{
	const FString& P = FlightWeather::Precip();
	const double Hard = FlightWeather::RainNow();
	if (Hard <= 0.0)
	{
		return;
	}
	const AAircraftPawn* Plane = Cast<AAircraftPawn>(GetWorld()->GetFirstPlayerController()->GetPawn());
	const bool bSnow = IsSnow(P);
	constexpr int32 Most = 1100;
	constexpr double Half = 1300.0;   // a box 26 m across round the camera
	if (!Drops)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		UMaterialInterface* White = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Contrail.M_Contrail"));
		if (!Cube || !White)
		{
			return;
		}
		Drops = NewObject<UInstancedStaticMeshComponent>(this);
		Drops->SetupAttachment(RootComponent);
		Drops->SetUsingAbsoluteLocation(true);
		Drops->SetUsingAbsoluteRotation(true);
		Drops->SetStaticMesh(Cube);
		Drops->SetMaterial(0, White);
		Drops->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Drops->SetCastShadow(false);
		Drops->NumCustomDataFloats = 1;
		Drops->RegisterComponent();
		TArray<FTransform> At;
		for (int32 K = 0; K < Most; ++K)
		{
			Offsets.Add(FVector(Rng.FRandRange(-Half, Half), Rng.FRandRange(-Half, Half), Rng.FRandRange(-Half, Half)));
			At.Add(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector));
		}
		Drops->AddInstances(At, false);
		for (int32 K = 0; K < Most; ++K)
		{
			Drops->SetCustomDataValue(K, 0, (bSnow ? 0.95f : 0.45f) * Rng.FRandRange(0.6f, 1.0f), false);
		}
		LastEye = Eye;
		UE_LOG(LogFlightWeather, Log, TEXT("Falling %s, strength %.2f"), bSnow ? TEXT("snow") : TEXT("rain"), Hard);
	}
	// How the camera moves through the air. A change of view or of the world's origin is a jump, not a speed.
	const FVector Moved = Eye - LastEye;
	LastEye = Eye;
	if (Moved.Size() < 45000.0 * Dt)
	{
		EyeVelocity = FMath::Lerp(EyeVelocity, Moved / Dt, FMath::Min(Dt * 6.0, 1.0));
	}
	const FVector Fall = Up * (bSnow ? -140.0 : -850.0);
	const FVector Past = Fall - EyeVelocity;
	const FVector Along = Past.GetSafeNormal(UE_SMALL_NUMBER, -Up);
	const double Length = bSnow ? FMath::Clamp(Past.Size() / 90.0, 2.0, 150.0) : FMath::Clamp(Past.Size() / 45.0, 15.0, 280.0);
	const FQuat Turn = FRotationMatrix::MakeFromZ(Along).ToQuat();
	// It stops above the clouds.
	const bool bBelow = Plane && Plane->FDM && Plane->FDM->AircraftState.AltitudeAGLFt * 0.3048 < CloudBaseM + 300.0;
	const int32 Count = bBelow ? FMath::RoundToInt32(Most * FMath::Min(0.25 + Hard, 1.0)) : 0;
	// None inside the aircraft: a box from a little ahead of the nose to the tail.
	const FTransform Body = Plane ? Plane->GetActorTransform() : FTransform::Identity;
	const double Long = Plane ? Plane->GetType().LengthM() * 100.0 : 0.0, Wide = Plane ? (Plane->GetType().HalfWidth() + 0.25) * 100.0 : 0.0;
	TArray<FTransform> At;
	At.Reserve(Most);
	for (int32 K = 0; K < Most; ++K)
	{
		FVector& O = Offsets[K];
		O += Past * Dt;
		for (int32 A = 0; A < 3; ++A)
		{
			O[A] = FMath::Fmod(FMath::Fmod(O[A] + Half, 2.0 * Half) + 2.0 * Half, 2.0 * Half) - Half;
		}
		const FVector W = Eye + O;
		const FVector B = Body.InverseTransformPosition(W);
		const bool bInside = Plane && B.X < 150.0 && B.X > -Long - 300.0 && FMath::Abs(B.Y) < Wide && FMath::Abs(B.Z) < 700.0;
		if (K >= Count || bInside || O.SizeSquared() < 150.0 * 150.0)
		{
			At.Add(FTransform(FQuat::Identity, Eye, FVector::ZeroVector));
			continue;
		}
		// Wider with distance, or the far ones fall between the pixels.
		const double Thick = (bSnow ? 2.2 : 1.0) * (0.5 + O.Size() / 650.0);
		At.Add(FTransform(Turn, W, FVector(Thick, Thick, FMath::Max(Length, Thick)) / 100.0));
	}
	Drops->BatchUpdateInstancesTransforms(0, At, true, true, true);
}

void AFlightWeatherActor::UpdateLightning(double Dt, const FVector& Eye, const FVector& Up)
{
	if (!FlightWeather::Precip().Contains(TEXT("TS")))
	{
		return;
	}
	static const bool bHold = FParse::Param(FCommandLine::Get(), TEXT("LightningTest"));
	if ((NextStrike -= Dt) <= 0)
	{
		// -LightningTest strikes often and holds the flash, for pictures.
		NextStrike = bHold ? 3.0 : Rng.FRandRange(7.0f, 26.0f);
		Strike(Eye, Up);
	}
	FlashClock += Dt;
	if (Flash && Bolt && Flash->IsVisible())
	{
		// Two or three strokes down the same channel in under half a second.
		const double T = bHold ? 0.0 : FlashClock;
		const double Glow = T < 0.07 ? 1.0 : T < 0.13 ? 0.15 : T < 0.2 ? 0.8 : T < 0.27 ? 0.1 : T < 0.42 ? 0.5 * (0.42 - T) / 0.15 : 0.0;
		const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
		const double Night = Mode ? FMath::Clamp((400.0 - Mode->GetLightBrightness()) / 397.5, 0.0, 1.0) : 0.0;
		Flash->SetIntensity(float(Glow * FMath::Lerp(5000.0, 6.0, FMath::Pow(Night, 0.3))));
		BoltMaterial->SetScalarParameterValue(TEXT("Glow"), float(HazeGain * Glow * FMath::Pow(2.0, FMath::Lerp(17.0, 5.0, Night))));
		if (Glow <= 0.0)
		{
			Flash->SetVisibility(false);
			Bolt->SetVisibility(false);
		}
	}
}

void AFlightWeatherActor::Strike(const FVector& Eye, const FVector& Up)
{
	if (!Bolt)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Lightning.M_Lightning"));
		if (!Cube || !M)
		{
			return;
		}
		BoltMaterial = UMaterialInstanceDynamic::Create(M, this);
		Bolt = NewObject<UInstancedStaticMeshComponent>(this);
		Bolt->SetupAttachment(RootComponent);
		Bolt->SetUsingAbsoluteLocation(true);
		Bolt->SetUsingAbsoluteRotation(true);
		Bolt->SetStaticMesh(Cube);
		Bolt->SetMaterial(0, BoltMaterial);
		Bolt->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Bolt->SetCastShadow(false);
		Bolt->RegisterComponent();
		Flash = NewObject<UPointLightComponent>(this);
		Flash->SetupAttachment(RootComponent);
		Flash->SetUsingAbsoluteLocation(true);
		Flash->SetMobility(EComponentMobility::Movable);
		Flash->SetUseInverseSquaredFalloff(false);
		Flash->SetLightFalloffExponent(1.5f);
		Flash->SetAttenuationRadius(1600000.0f);
		Flash->SetLightColor(FLinearColor(0.72f, 0.8f, 1.0f));
		Flash->SetCastShadows(false);
		Flash->SetSpecularScale(0.25f);   // or wet ground turns solid white under it
		Flash->RegisterComponent();
	}
	// Mostly off ahead of where the camera looks, so it is seen.
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const FVector Look = FVector::VectorPlaneProject(PC->PlayerCameraManager->GetCameraRotation().Vector(), Up).GetSafeNormal();
	// Near enough to show through the haze, and brighter with distance to make up for what the haze takes.
	double VisibilityM = 16000;
	FParse::Value(FCommandLine::Get(), TEXT("Visibility="), VisibilityM);
	const double Km = Rng.FRandRange(2.0f, float(FMath::Clamp(VisibilityM / 1000.0, 2.5, 9.0)));
	HazeGain = FMath::Min(FMath::Exp(3.0 * Km * 1000.0 / FMath::Max(VisibilityM, 500.0)), 25.0);
	const FVector Dir = Look.RotateAngleAxis(Rng.FRandRange(-75.0f, 75.0f), Up);
	const AAircraftPawn* Plane = Cast<AAircraftPawn>(PC->GetPawn());
	const double HighM = Plane && Plane->FDM ? Plane->FDM->AircraftState.AltitudeAGLFt * 0.3048 : 0.0;
	const FVector Foot = Eye + Dir * Km * 100000.0 - Up * HighM * 100.0;
	const double Top = (CloudBaseM + 250.0) * 100.0;
	const FVector Side = FVector::CrossProduct(Dir, Up).GetSafeNormal();
	TArray<FTransform> At;
	auto Leg = [&](const FVector& A, const FVector& B, double Width)
	{
		At.Add(FTransform(FRotationMatrix::MakeFromZ(B - A).ToQuat(), (A + B) / 2, FVector(Width, Width, (B - A).Size() * 1.04) / 100.0));
	};
	// A few metres wide, far more than the real thing, as the glow round it would look from here.
	const double Width = 130.0 * Km;
	FVector Was = Foot + Up * Top;
	constexpr int32 Steps = 18;
	double X = 0, Y = 0;
	for (int32 K = 1; K <= Steps; ++K)
	{
		X += Rng.FRandRange(-0.05f, 0.05f) * Top;
		Y += Rng.FRandRange(-0.05f, 0.05f) * Top;
		const FVector Now = Foot + Up * Top * (1.0 - double(K) / Steps) + Side * X + Dir * Y;
		Leg(Was, Now, Width);
		if (K < Steps - 3 && Rng.FRand() < 0.28f)
		{
			FVector Twig = Now;
			const double Lean = Rng.FRand() < 0.5f ? -1.0 : 1.0;
			for (int32 J = 0; J < 4; ++J)
			{
				const FVector Next = Twig - Up * Top * Rng.FRandRange(0.02f, 0.045f) + Side * Lean * Top * Rng.FRandRange(0.02f, 0.06f);
				Leg(Twig, Next, Width * 0.45);
				Twig = Next;
			}
		}
		Was = Now;
	}
	Bolt->ClearInstances();
	Bolt->AddInstances(At, false, true);
	Bolt->SetVisibility(true);
	Flash->SetWorldLocation(Foot + Up * Top * 0.8);
	Flash->SetVisibility(true);
	FlashClock = 0;
	if (Plane)
	{
		Plane->Thunder(float(Km));
	}
	UE_LOG(LogFlightWeather, Log, TEXT("Lightning %.1f km off"), Km);
}
