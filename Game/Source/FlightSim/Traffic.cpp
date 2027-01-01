#include "Traffic.h"

#include "AircraftPawn.h"
#include "AirportActor.h"
#include "AircraftTypes.h"
#include "EngineUtils.h"
#include "GroundVehicles.h"
#include "ProceduralMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "CesiumGeoreference.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "FlightSimGameMode.h"
#include "GeoData.h"
#include "JSBSimMovementComponent.h"
#include "Radio.h"

DEFINE_LOG_CATEGORY_STATIC(LogTraffic, Log, All);

namespace
{
	constexpr double Glide = 0.0524;   // tan 3 degrees
	FVector2D HeadingVector(double Deg)
	{
		const double R = FMath::DegreesToRadians(Deg);
		return FVector2D(FMath::Sin(R), FMath::Cos(R));
	}
	double HeadingOf(const FVector2D& V)
	{
		return FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(V.X, V.Y)) + 360.0, 360.0);
	}
	// Made-up airlines, so the radio never sounds like a real company's flight.
	const TCHAR* const Airlines[][2] = { { TEXT("BAYLINE"), TEXT("Bayline") }, { TEXT("PACIFIC"), TEXT("Pacific") }, { TEXT("NORTHSTAR"), TEXT("Northstar") },
		{ TEXT("CASCADE"), TEXT("Cascade") }, { TEXT("SUMMIT"), TEXT("Summit") }, { TEXT("HARBOR"), TEXT("Harbor") } };
	const TCHAR* const PilotVoices[] = { TEXT("Daniel"), TEXT("Fred") };
}

void ATrafficActor::FPath::Add(const FVector2D& X)
{
	if (!P.IsEmpty() && FVector2D::Distance(P.Last(), X) < 0.5)
	{
		return;
	}
	Cum.Add(P.IsEmpty() ? 0.0 : Cum.Last() + FVector2D::Distance(P.Last(), X));
	P.Add(X);
}

FVector2D ATrafficActor::FPath::At(double S) const
{
	if (P.Num() < 2)
	{
		return P.IsEmpty() ? FVector2D::ZeroVector : P[0];
	}
	S = FMath::Clamp(S, 0.0, Length());
	const int32 K = FMath::Clamp(Algo::UpperBound(Cum, S) - 1, 0, P.Num() - 2);
	const double Seg = Cum[K + 1] - Cum[K];
	return Seg > 0 ? FMath::Lerp(P[K], P[K + 1], (S - Cum[K]) / Seg) : P[K];
}

double ATrafficActor::FPath::TurnAhead(double S, double Ahead) const
{
	double Max = 0;
	const FVector2D D0 = (At(S + 5) - At(S)).GetSafeNormal();
	for (double T = 10; T <= Ahead; T += 10)
	{
		const FVector2D D = (At(S + T + 5) - At(S + T)).GetSafeNormal();
		if (!D.IsNearlyZero() && !D0.IsNearlyZero())
		{
			Max = FMath::Max(Max, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(D0, D), -1.0, 1.0))));
		}
	}
	return Max;
}

ATrafficActor::ATrafficActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FVector2D ATrafficActor::Local(double Lat, double Lon) const
{
	return Geo::ToLocal(Airport->Lat, Airport->Lon, Lat, Lon);
}

bool ATrafficActor::SetUp()
{
	const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
	if (!Mode)
	{
		return false;
	}
	FString DepIdent;
	double DepLat, DepLon;
	Mode->GetDeparture(Icao, DepIdent, DepLat, DepLon);
	const FAirport* A = FAirportDatabase::Get().Find(Icao);
	if (!A || A->Osm != FAirport::EOsm::Loaded || A->Stands.IsEmpty() || A->Runways.IsEmpty())
	{
		return false;
	}
	for (const FRunway& R : A->Runways)
	{
		if (!R.bResolved)
		{
			return false;
		}
	}
	Airport = A;
	// The player's departure runway end, then the parallel runway's end facing the same way if there is one.
	double DepHeading = -1;
	for (const FRunway& R : A->Runways)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			if (R.Ends[E].Ident.Equals(DepIdent, ESearchCase::IgnoreCase))
			{
				DepHeading = HeadingOf(Local(R.Ends[1 - E].Lat, R.Ends[1 - E].Lon) - Local(R.Ends[E].Lat, R.Ends[E].Lon));
			}
		}
	}
	const FRunway* Best = nullptr;
	int32 BestEnd = 0;
	double BestScore = DBL_MAX;
	for (const FRunway& R : A->Runways)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			const double H = HeadingOf(Local(R.Ends[1 - E].Lat, R.Ends[1 - E].Lon) - Local(R.Ends[E].Lat, R.Ends[E].Lon));
			const double Off = DepHeading < 0 ? 0.0 : FMath::Abs(FMath::FindDeltaAngleDegrees(H, DepHeading));
			// Same direction, a different runway, and long enough for a 777.
			const double Score = Off + (R.Ends[E].Ident.Equals(DepIdent, ESearchCase::IgnoreCase) ? 25.0 : 0.0) + (R.LengthM < 2400 ? 100.0 : 0.0) - R.LengthM / 1000.0;
			if (Off < 20.0 && Score < BestScore)
			{
				BestScore = Score;
				Best = &R;
				BestEnd = E;
			}
		}
	}
	if (!Best)
	{
		return false;
	}
	RunwayIdent = Best->Ends[BestEnd].Ident;
	Thr = Local(Best->Ends[BestEnd].Lat, Best->Ends[BestEnd].Lon);
	const FVector2D Far = Local(Best->Ends[1 - BestEnd].Lat, Best->Ends[1 - BestEnd].Lon);
	RwyDir = (Far - Thr).GetSafeNormal();
	RwyLength = FVector2D::Distance(Thr, Far);
	RwyHeight = Best->HeightM[BestEnd];
	HoldM = Best->WidthM >= 45 ? 76.0 : 60.0;
	bRadio = !FParse::Param(FCommandLine::Get(), TEXT("NoTrafficRadio"));
	// -TrafficSeed= repeats a run; otherwise every flight gets different callsigns and gates.
	int32 Seed = int32(FDateTime::Now().GetTicks() % 1000000);
	FParse::Value(FCommandLine::Get(), TEXT("TrafficSeed="), Seed);
	Rng.Initialize(Seed);
	UE_LOG(LogTraffic, Log, TEXT("Traffic at %s uses runway %s (%.0f m)"), *Icao, *RunwayIdent, RwyLength);
	return true;
}

AAirportActor* ATrafficActor::FindAirportActor() const
{
	for (TActorIterator<AAirportActor> It(GetWorld()); It; ++It)
	{
		if (It->Icao.Equals(Icao, ESearchCase::IgnoreCase))
		{
			return *It;
		}
	}
	return nullptr;
}

const FAircraftType& ATrafficActor::TypeFor(int32 Stand)
{
	const TCHAR Code = Airport->Stands.IsValidIndex(Stand) ? Airport->Stands[Stand].Code : 'C';
	const uint32 Seed = uint32(Rng.RandRange(0, 9999));
	const FAircraftType& First = FAircraftType::ForStand(Code, Seed);
	// PickStand made sure a narrowbody has room.
	return Code < 'C' || !Airport->Stands.IsValidIndex(Stand) || HasRoom(Stand, First) ? First : FAircraftType::Find(Seed % 2 ? TEXT("737") : TEXT("A320"));
}

bool ATrafficActor::HasRoom(int32 Stand, const FAircraftType& Type) const
{
	const FStand& St = Airport->Stands[Stand];
	return AAirportActor::FitsAmongParked(*Airport, St, Type) && !Planes.ContainsByPredicate([&](const FPlane& Pl)
	{
		return Pl.Type && Pl.Stand != Stand && Airport->Stands.IsValidIndex(Pl.Stand) && !AAirportActor::StandsClear(St, Type, Airport->Stands[Pl.Stand], *Pl.Type, 4.5);
	});
}

void ATrafficActor::Radio(const FString& Station, const FString& Text, const FString& Spoken, const FString& Voice)
{
	UE_LOG(LogTraffic, Log, TEXT("RADIO %s: %s"), *Station, *Text);
	if (bRadio)
	{
		Calls.Add({ Station, Text, Spoken, Voice });
	}
}

TArray<FTrafficCall> ATrafficActor::TakeCalls()
{
	return MoveTemp(Calls);
}

ATrafficActor::FPlane* ATrafficActor::NewPlane(const FAircraftType& Type)
{
	FPlane& Pl = Planes.AddDefaulted_GetRef();
	Pl.Type = &Type;
	Pl.Vr = Type.RotateKts * 0.5144;
	Pl.Vapp = Type.ApproachKts * 0.5144 * 0.95;
	if (Type.bPiston)
	{
		// N-numbers: N, three digits and two letters, said in full.
		const FString Reg = FString::Printf(TEXT("N%d%c%c"), Rng.RandRange(100, 999), TCHAR('A' + Rng.RandRange(0, 25)), TCHAR('A' + Rng.RandRange(0, 25)));
		Pl.Callsign = Reg;
		Pl.Spoken = TEXT("Cessna ") + FlightRadio::Phonetic(Reg.RightChop(1));
	}
	else
	{
		const int32 Airline = Rng.RandRange(0, UE_ARRAY_COUNT(Airlines) - 1);
		const FString Num = FString::FromInt(Rng.RandRange(12, 989));
		Pl.Callsign = FString::Printf(TEXT("%s %s"), Airlines[Airline][0], *Num);
		Pl.Spoken = FString::Printf(TEXT("%s %s"), Airlines[Airline][1], *FlightRadio::Digits(Num).Replace(TEXT("niner"), TEXT("nine")));
	}
	Pl.Voice = PilotVoices[(Serial++) % UE_ARRAY_COUNT(PilotVoices)];
	USkeletalMeshComponent* M = NewObject<USkeletalMeshComponent>(this);
	M->SetupAttachment(RootComponent);
	M->SetSkinnedAssetAndUpdate(LoadObject<USkeletalMesh>(nullptr, *Type.Mesh));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCachedMaxDrawDistance(2500000.0f);
	M->SetUsingAbsoluteLocation(true);
	M->SetUsingAbsoluteRotation(true);
	M->RegisterComponent();
	// Retractable gear has a gear clip next to the model; fixed gear has none.
	const FString ClipPath = FPaths::GetPath(Type.Mesh) + TEXT("/AS_Gear.AS_Gear");
	Pl.GearClip = Type.bPiston ? nullptr : LoadObject<UAnimSequence>(nullptr, *ClipPath, nullptr, LOAD_NoWarn);
	if (Pl.GearClip)
	{
		GearClips.AddUnique(Pl.GearClip);
		M->PlayAnimation(Pl.GearClip, false);
		M->SetPlayRate(0.0f);
		M->SetPosition(0.0f, false);
	}
	Meshes.Add(M);
	Pl.Mesh = M;
	AddLights(Pl);
	return &Pl;
}

void ATrafficActor::AddLights(FPlane& Pl)
{
	if (LightMats.IsEmpty())
	{
		if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
		{
			LightLevel = Mode->GetLightBrightness();
		}
		if (UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AirportLight.M_AirportLight")))
		{
			// The same linear colours as the player's aircraft: aviation red, green, white and a bluer strobe white.
			for (const FLinearColor& C : { FLinearColor(1.0f, 0.03f, 0.02f), FLinearColor(0.05f, 1.0f, 0.3f), FLinearColor(1.0f, 0.85f, 0.65f), FLinearColor(0.85f, 0.9f, 1.0f) })
			{
				UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Glow, this);
				Mid->SetVectorParameterValue(TEXT("Colour"), C);
				LightMats.Add(Mid);
			}
		}
		if (UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Emissive.M_Emissive")))
		{
			WindowMat = UMaterialInstanceDynamic::Create(Plain, this);
			WindowMat->SetVectorParameterValue(TEXT("Colour"), FLinearColor(1.0f, 0.72f, 0.4f));
		}
		SetLightBrightness(LightLevel);
	}
	const FAircraftType& T = *Pl.Type;
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto At = [](const FVector& V) { return FVector(-V.X * 100.0, V.Y * 100.0, V.Z * 100.0); };
	static const int32 MatFor[] = { 0, 1, 2, 3, 3, 3, 0, 0 };
	for (int32 K = 0; K < T.Lights.Num() && K < 8 && Sphere; ++K)
	{
		UStaticMeshComponent* L = NewObject<UStaticMeshComponent>(this);
		L->SetupAttachment(Pl.Mesh);
		L->SetStaticMesh(Sphere);
		L->SetRelativeLocation(At(T.Lights[K]) + (K == 7 ? FVector(0, 0, -30) : FVector::ZeroVector));
		L->SetRelativeScale3D(FVector(T.bPiston ? 0.12 : 0.22));
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		L->SetCachedMaxDrawDistance(2500000.0f);
		if (LightMats.IsValidIndex(MatFor[K]))
		{
			L->SetMaterial(0, LightMats[MatFor[K]]);
		}
		L->RegisterComponent();
		Pl.Lights.Add(L);
	}
	if (Cube && T.WindowX1 > T.WindowX0 && !T.Cockpit.bLight)
	{
		UInstancedStaticMeshComponent* W = NewObject<UInstancedStaticMeshComponent>(this);
		W->SetupAttachment(Pl.Mesh);
		W->SetStaticMesh(Cube);
		W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		W->SetCastShadow(false);
		W->SetCachedMaxDrawDistance(600000.0f);
		if (WindowMat)
		{
			W->SetMaterial(0, WindowMat);
		}
		for (double X = T.WindowX0; X < T.WindowX1 + 0.01; X += T.WindowPitch)
		{
			if (T.WindowGaps.ContainsByPredicate([&T, X](double G) { return FMath::Abs(X - G) < T.WindowGapHalf; }))
			{
				continue;
			}
			for (const double Side : { -1.0, 1.0 })
			{
				W->AddInstance(FTransform(FRotator::ZeroRotator, At(FVector(X, Side * T.WindowY, T.WindowZ)), FVector(T.WindowW, 0.02, T.WindowH)));
			}
		}
		W->RegisterComponent();
		W->SetVisibility(LightLevel < 280.0);
		Pl.Windows = W;
	}
	Pl.LightPhase = Rng.FRand();
	UE_LOG(LogTraffic, Log, TEXT("%s: %d lights, %d cabin windows"), *Pl.Callsign, Pl.Lights.Num(), Pl.Windows ? Pl.Windows->GetInstanceCount() : 0);
}

void ATrafficActor::UpdateLights(FPlane& Pl)
{
	if (Pl.Lights.Num() < 8)
	{
		return;
	}
	// The beacon from start-up to parking, the strobes on the runway and in the air (the same
	// timing as the player's aircraft), each aircraft at its own phase.
	const bool bRunning = Pl.Phase != EPhase::AtGate && Pl.Phase != EPhase::Parked;
	const bool bStrobes = Pl.Phase == EPhase::LineUp || Pl.Phase == EPhase::TakeoffRoll || Pl.Phase == EPhase::Climb || Pl.Phase == EPhase::Final || Pl.Phase == EPhase::Rollout;
	const double S = FMath::Fmod(LightClock + Pl.LightPhase, 1.2), B = FMath::Fmod(LightClock + Pl.LightPhase, 1.0);
	const bool bStrobeNow = bStrobes && (S < 0.06 || (S > 0.16 && S < 0.22));
	for (int32 K = 0; K < 3; ++K)
	{
		Pl.Lights[K]->SetVisibility(bRunning || LightLevel < 280.0);
	}
	for (int32 K = 3; K < 6; ++K)
	{
		Pl.Lights[K]->SetVisibility(bStrobeNow);
	}
	Pl.Lights[6]->SetVisibility(bRunning && B < 0.12);
	Pl.Lights[7]->SetVisibility(bRunning && B > 0.5 && B < 0.62);
}

void ATrafficActor::RemoveLights(FPlane& Pl)
{
	for (UStaticMeshComponent* L : Pl.Lights)
	{
		if (L)
		{
			L->DestroyComponent();
		}
	}
	Pl.Lights.Reset();
	if (Pl.Windows)
	{
		Pl.Windows->DestroyComponent();
		Pl.Windows = nullptr;
	}
}

void ATrafficActor::SetLightBrightness(double Brightness)
{
	LightLevel = Brightness;
	const double Night = FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0);
	for (int32 K = 0; K < LightMats.Num(); ++K)
	{
		LightMats[K]->SetScalarParameterValue(TEXT("Brightness"), float(Brightness * (K == 3 ? 4.0 : 1.0)));
	}
	if (WindowMat)
	{
		WindowMat->SetScalarParameterValue(TEXT("Brightness"), float(0.12 * Night));
	}
	for (FPlane& Pl : Planes)
	{
		if (Pl.Windows)
		{
			Pl.Windows->SetVisibility(Night > 0.3);
		}
	}
}

int32 ATrafficActor::PickFreeStand() const
{
	if (ForcedStand >= 0)
	{
		return ForcedStand;
	}
	FString PlayerGate;
	FParse::Value(FCommandLine::Get(), TEXT("Gate="), PlayerGate);
	const AFlightSimGameMode* GameMode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
	const FString GivenGate = GameMode ? GameMode->GetArrivalGate(Airport->Icao) : FString();
	TArray<int32> Free;
	for (int32 K = 0; K < Airport->Stands.Num(); ++K)
	{
		const FStand& St = Airport->Stands[K];
		auto Busy = [&](int32 I) { return AAirportActor::IsStandTaken(*Airport, Airport->Stands[I]) || Airport->Stands[I].Ref.Equals(PlayerGate, ESearchCase::IgnoreCase)
			|| (!GivenGate.IsEmpty() && Airport->Stands[I].Ref.Equals(GivenGate, ESearchCase::IgnoreCase))
			|| Planes.ContainsByPredicate([&](const FPlane& Pl) { return Pl.Stand == I; }); };
		if (!St.bHasGate || Busy(K) || St.Overlaps.ContainsByPredicate(Busy) || !HasRoom(K, FAircraftType::Find(TEXT("737"))))
		{
			continue;
		}
		Free.Add(K);
	}
	return Free.IsEmpty() ? -1 : Free[Rng.RandRange(0, Free.Num() - 1)];
}

bool ATrafficActor::PlanTaxi(const FVector2D& From, const FVector2D& To, FPath& Out, FString& Via) const
{
	const FVector2D F = Geo::FromLocal(Airport->Lat, Airport->Lon, From), T = Geo::FromLocal(Airport->Lat, Airport->Lon, To);
	TArray<FVector2D> LonLat;
	TArray<FString> Ways;
	if (!Airport->FindTaxiRoute(F.Y, F.X, T.Y, T.X, LonLat, Ways) || LonLat.IsEmpty())
	{
		return false;
	}
	Out.Add(From);
	for (const FVector2D& LL : LonLat)
	{
		Out.Add(Local(LL.Y, LL.X));
	}
	Via = FString::Join(Ways, TEXT(" "));
	return true;
}

void ATrafficActor::SpawnDeparture(bool bTaxiing)
{
	const int32 Stand = PickFreeStand();
	if (Stand < 0)
	{
		return;
	}
	const FStand& St = Airport->Stands[Stand];
	FPath Out;
	FString Via;
	if (bTaxiing && !PlanTaxiOut(Local(St.Lat, St.Lon) - HeadingVector(St.HeadingDeg) * 60.0, Out, Via))
	{
		return;
	}
	// A quarter of the aircraft already taxiing are light aircraft; the rest fit the stand they left.
	FPlane* Pl = NewPlane(bTaxiing && Rng.FRand() < 0.25f ? FAircraftType::Find(TEXT("C172")) : TypeFor(Stand));
	if (bTaxiing)
	{
		Pl->Path = Out;
		Pl->S = FMath::Max(0.0, Out.Length() - 300.0);
		Pl->Speed = 8.0;
		Pl->Phase = EPhase::TaxiOut;
		UE_LOG(LogTraffic, Log, TEXT("%s taxiing to %s via %s"), *Pl->Callsign, *RunwayIdent, *Via);
	}
	else
	{
		Pl->Stand = Stand;
		Pl->Phase = EPhase::AtGate;
		Pl->Timer = ForcedStand >= 0 ? 70.0 : Rng.FRandRange(75.0, 140.0);
		Pl->Path.Add(Local(St.Lat, St.Lon));
		Pl->Heading = St.HeadingDeg;
		// Boarding is already under way: bridge on, vehicles round it.
		if (AAirportActor* Ap = FindAirportActor())
		{
			Ap->ServeStand(Stand, *Pl->Type, true, true);
		}
		UE_LOG(LogTraffic, Log, TEXT("%s at gate %s, departing"), *Pl->Callsign, *St.Ref);
	}
	Place(*Pl);
}

bool ATrafficActor::PlanTaxiOut(const FVector2D& From, FPath& Out, FString& Via) const
{
	FPath Route;
	if (!PlanTaxi(From, Thr, Route, Via))
	{
		return false;
	}
	// Stop at the holding position: the first point where the route comes within HoldM of the runway's centreline.
	Out = FPath();
	Out.Add(Route.P[0]);
	for (int32 K = 1; K < Route.P.Num(); ++K)
	{
		const FVector2D A = Route.P[K - 1], B = Route.P[K];
		const double DA = FMath::Abs(AcrossRunway(A)), DB = FMath::Abs(AcrossRunway(B));
		const double Along = AlongRunway(B);
		if (DA >= HoldM && DB < HoldM && Along > -150.0 && Along < RwyLength + 150.0)
		{
			Out.Add(FMath::Lerp(A, B, (DA - HoldM) / FMath::Max(DA - DB, 0.01)));
			break;
		}
		Out.Add(B);
	}
	UE_LOG(LogTraffic, Log, TEXT("Taxi-out route of %.0f m ends %.0f m along and %.0f m across runway %s (route end %.0f along, %.0f across)"),
		Out.Length(), AlongRunway(Out.P.Last()), AcrossRunway(Out.P.Last()), *RunwayIdent, AlongRunway(Route.P.Last()), AcrossRunway(Route.P.Last()));
	return true;
}

void ATrafficActor::CallTaxiOut(const FPlane& Pl, const FString& Via)
{
	const FString RwySpoken = FlightRadio::Digits(RunwayIdent);
	TArray<FString> Ways;
	Via.ParseIntoArray(Ways, TEXT(" "));
	FString ViaSpoken;
	for (const FString& W : Ways)
	{
		ViaSpoken += (ViaSpoken.IsEmpty() ? TEXT("") : TEXT(", ")) + FlightRadio::Phonetic(W);
	}
	Radio(Icao + TEXT(" GROUND"), FString::Printf(TEXT("%s, runway %s, taxi via %s, hold short."), *Pl.Callsign, *RunwayIdent, *Via),
		FString::Printf(TEXT("%s, runway %s, taxi via %s, hold short."), *Pl.Spoken, *RwySpoken, *ViaSpoken));
	Radio(Pl.Callsign, FString::Printf(TEXT("Taxi %s via %s, hold short, %s."), *RunwayIdent, *Via, *Pl.Callsign),
		FString::Printf(TEXT("Taxi %s via %s, hold short, %s."), *RwySpoken, *ViaSpoken, *Pl.Spoken), Pl.Voice);
}

void ATrafficActor::SpawnArrival()
{
	// Some arrivals are light aircraft doing a touch and go, which need no stand.
	const bool bTouchAndGo = Rng.FRand() < 0.2f;
	const int32 Stand = bTouchAndGo ? -1 : PickFreeStand();
	if (Stand < 0 && !bTouchAndGo)
	{
		return;
	}
	FPlane* Pl = NewPlane(bTouchAndGo ? FAircraftType::Find(TEXT("C172")) : TypeFor(Stand));
	Pl->Stand = Stand;
	Pl->bTouchAndGo = bTouchAndGo;
	Pl->Phase = EPhase::Final;
	constexpr double Out = 14800.0;   // 8 nm
	Pl->Path.Add(Thr - RwyDir * Out);
	Pl->Path.Add(Thr + RwyDir * RwyLength);
	if (bTouchAndGo)
	{
		Pl->Path.Add(Thr + RwyDir * (RwyLength + 22000.0));
	}
	Pl->S = 0;
	Pl->Speed = Pl->Vapp * 1.04;
	Pl->Pitch = 2.5;
	Pl->Alt = (Out + 350.0) * Glide;
	Pl->Vs = -Pl->Speed * Glide;
	Place(*Pl);
	UE_LOG(LogTraffic, Log, TEXT("%s (%s) on an 8 nm final for %s, %s"), *Pl->Callsign, *Pl->Type->Id, *RunwayIdent,
		bTouchAndGo ? TEXT("touch and go") : *(TEXT("gate ") + Airport->Stands[Stand].Ref));
	Radio(Icao + TEXT(" TOWER"), FString::Printf(TEXT("%s, %s tower, runway %s, continue."), *Pl->Callsign, *Icao, *RunwayIdent),
		FString::Printf(TEXT("%s, runway %s, continue."), *Pl->Spoken, *FlightRadio::Digits(RunwayIdent)));
}

bool ATrafficActor::IsRunwayBusy() const
{
	for (const FPlane& Pl : Planes)
	{
		const double Along = AlongRunway(Pl.Pos), Across = FMath::Abs(AcrossRunway(Pl.Pos));
		switch (Pl.Phase)
		{
		case EPhase::LineUp:
		case EPhase::TakeoffRoll:
		case EPhase::Rollout:
			return true;
		case EPhase::Climb:
			if (Along < RwyLength + 300.0)
			{
				return true;
			}
			break;
		case EPhase::Final:
			if (Along > -7000.0)
			{
				return true;
			}
			break;
		case EPhase::TaxiIn:
			if (Across < HoldM && Along > -100.0 && Along < RwyLength + 100.0)
			{
				return true;
			}
			break;
		default:
			break;
		}
	}
	// The player on our runway.
	if (const AAircraftPawn* P = Cast<AAircraftPawn>(GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr))
	{
		const FVector2D X = Local(P->FDM->AircraftState.Latitude, P->FDM->AircraftState.Longitude);
		if (P->IsOnGroundForHud() && FMath::Abs(AcrossRunway(X)) < HoldM - 10.0 && AlongRunway(X) > -100.0 && AlongRunway(X) < RwyLength + 100.0)
		{
			return true;
		}
	}
	return false;
}

FString ATrafficActor::TrafficLandingOn(const FString& Ident) const
{
	if (!Ident.Equals(RunwayIdent, ESearchCase::IgnoreCase))
	{
		return FString();
	}
	for (const FPlane& Pl : Planes)
	{
		if ((Pl.Phase == EPhase::Final && AlongRunway(Pl.Pos) > -7000.0) || Pl.Phase == EPhase::Rollout)
		{
			return Pl.Callsign;
		}
	}
	return FString();
}

bool ATrafficActor::IsBlocked(const FPlane& Me) const
{
	if (Clock < Me.IgnoreBlockUntil)
	{
		return false;
	}
	const FVector2D Fwd = HeadingVector(Me.Heading) * (Me.bReverse ? -1.0 : 1.0);
	auto Ahead = [&](const FVector2D& X)
	{
		const FVector2D D = X - Me.Pos;
		const double Len = D.Size();
		return Len > 1.0 && Len < 75.0 && FVector2D::DotProduct(D / Len, Fwd) > 0.82;
	};
	for (const FPlane& O : Planes)
	{
		if (&O != &Me && O.Alt <= 0.0 && O.Phase != EPhase::AtGate && O.Phase != EPhase::Parked && Ahead(O.Pos))
		{
			return true;
		}
	}
	if (const AAircraftPawn* P = Cast<AAircraftPawn>(GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr))
	{
		if (P->IsOnGroundForHud() && Ahead(Local(P->FDM->AircraftState.Latitude, P->FDM->AircraftState.Longitude)))
		{
			return true;
		}
	}
	return false;
}

void ATrafficActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	LightClock += DeltaSeconds;
	if (!bReady)
	{
		bReady = SetUp();
		if (!bReady)
		{
			return;
		}
	}
	// The player's pause and simulation rate apply to the traffic too.
	double Dt = DeltaSeconds;
	if (const APawn* P = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr)
	{
		Dt *= P->CustomTimeDilation;
	}
	if (Dt <= 0.0)
	{
		return;
	}
	Dt = FMath::Min(Dt, 0.25);
	Clock += Dt;

	int32 Departing = 0;
	bool bArrivalOnFinal = false;
	for (const FPlane& Pl : Planes)
	{
		Departing += Pl.Phase <= EPhase::HoldShort ? 1 : 0;
		bArrivalOnFinal |= Pl.Phase == EPhase::Final;
	}
	if (bFirst)
	{
		bFirst = false;
		SpawnDeparture(true);
		// -TrafficGate=B14 also starts a departure boarding at that stand, for testing the turnaround.
		if (FString Ref; FParse::Value(FCommandLine::Get(), TEXT("TrafficGate="), Ref))
		{
			ForcedStand = Airport->Stands.IndexOfByPredicate([&](const FStand& St) { return St.Ref.Equals(Ref, ESearchCase::IgnoreCase); });
			SpawnDeparture(false);
			ForcedStand = -1;
		}
	}
	if (Clock >= NextDeparture)
	{
		NextDeparture = Clock + Rng.FRandRange(90.0, 150.0);
		if (Departing < 2 && Planes.Num() < 7)
		{
			SpawnDeparture();
		}
	}
	if (Clock >= NextArrival)
	{
		NextArrival = Clock + Rng.FRandRange(120.0, 180.0);
		if (!bArrivalOnFinal && Planes.Num() < 7)
		{
			SpawnArrival();
		}
	}

	for (FPlane& Pl : Planes)
	{
		Step(Pl, Dt);
	}
	if (Clock >= NextStatus)
	{
		NextStatus += 30.0;
		for (const FPlane& Pl : Planes)
		{
			UE_LOG(LogTraffic, Log, TEXT("TRAFFIC t=%.0f %s phase %d at %.0f of %.0f m, %.1f m/s, alt %.0f m, blocked %.0f s"),
				Clock, *Pl.Callsign, int32(Pl.Phase), Pl.S, Pl.Path.Length(), Pl.Speed, Pl.Alt, Pl.Blocked);
		}
	}
	for (int32 K = Planes.Num() - 1; K >= 0; --K)
	{
		if (Planes[K].Stand == -2)   // finished
		{
			RemoveLights(Planes[K]);
			if (Planes[K].Mesh)
			{
				Meshes.Remove(Planes[K].Mesh);
				Planes[K].Mesh->DestroyComponent();
			}
			if (Planes[K].Tug)
			{
				Planes[K].Tug->DestroyComponent();
			}
			Planes.RemoveAt(K);
		}
	}
}

void ATrafficActor::Step(FPlane& Pl, double Dt)
{
	Pl.Timer -= Dt;
	const FString Ground = Icao + TEXT(" GROUND"), Tower = Icao + TEXT(" TOWER");
	const FString RwySpoken = FlightRadio::Digits(RunwayIdent);
	auto Taxi = [&](double MaxSpeed)
	{
		double Target = MaxSpeed;
		if (Pl.Path.TurnAhead(Pl.S, 45.0) > 30.0)
		{
			Target = FMath::Min(Target, 4.0);
		}
		const double Left = Pl.Path.Length() - Pl.S;
		Target = FMath::Min(Target, FMath::Sqrt(2.0 * 0.5 * FMath::Max(Left - 0.5, 0.0)));
		if (IsBlocked(Pl))
		{
			Target = 0;
			Pl.Blocked += Dt;
			if (Pl.Blocked > 30.0)
			{
				// Two aircraft nose to nose would wait for ever; after 30 s this one goes anyway.
				Pl.IgnoreBlockUntil = Clock + 20.0;
				Pl.Blocked = 0;
			}
		}
		else
		{
			Pl.Blocked = 0;
		}
		Pl.Speed = Pl.Speed < Target ? FMath::Min(Target, Pl.Speed + 0.7 * Dt) : FMath::Max(Target, Pl.Speed - 1.5 * Dt);
		Pl.S = FMath::Min(Pl.S + Pl.Speed * Dt, Pl.Path.Length());
		return Left < 0.6;
	};

	switch (Pl.Phase)
	{
	case EPhase::AtGate:
		// The turnaround winds down: vehicles leave and the bridge pulls back, then the tug comes.
		if (!Pl.bServiceEnded && Pl.Timer < 50.0)
		{
			Pl.bServiceEnded = true;
			if (AAirportActor* Ap = FindAirportActor())
			{
				Ap->ServeStand(Pl.Stand, *Pl.Type, false);
			}
		}
		if (!Pl.Tug && Pl.Timer < 14.0 && !Pl.Type->bPiston)
		{
			Pl.Tug = AAirportActor::MakeVehicle(this, RootComponent, uint8(FlightGse::EKind::Tug), 0.0);
			Pl.Tug->SetUsingAbsoluteLocation(true);
			Pl.Tug->SetUsingAbsoluteRotation(true);
			Pl.TugAway = 0;
		}
		if (Pl.Timer <= 0.0)
		{
			const FStand& St = Airport->Stands[Pl.Stand];
			const FVector2D Nose = Local(St.Lat, St.Lon);
			Pl.Path = FPath();
			Pl.Path.Add(Nose);
			Pl.Path.Add(Nose - HeadingVector(St.HeadingDeg) * 60.0);
			Pl.S = 0;
			Pl.bReverse = true;
			Pl.Phase = EPhase::Pushback;
			Pl.Stand = -1;   // the gate is free again
			Radio(Ground, FString::Printf(TEXT("%s, pushback approved."), *Pl.Callsign), FString::Printf(TEXT("%s, pushback approved."), *Pl.Spoken));
			Radio(Pl.Callsign, FString::Printf(TEXT("Pushback approved, %s."), *Pl.Callsign), FString::Printf(TEXT("Pushback approved, %s."), *Pl.Spoken), Pl.Voice);
		}
		break;
	case EPhase::Pushback:
		if (Taxi(1.5))
		{
			Pl.Phase = EPhase::StartUp;
			Pl.Timer = 20.0;
			Pl.Speed = 0;
		}
		break;
	case EPhase::StartUp:
		Pl.TugAway += 3.0 * Dt;
		if (Pl.Timer <= 0.0)
		{
			FString Via;
			if (!PlanTaxiOut(Pl.Pos, Pl.Path, Via))
			{
				UE_LOG(LogTraffic, Warning, TEXT("%s: no taxi route to %s"), *Pl.Callsign, *RunwayIdent);
				Pl.Stand = -2;
				break;
			}
			Pl.S = 0;
			Pl.bReverse = false;
			Pl.Phase = EPhase::TaxiOut;
			CallTaxiOut(Pl, Via);
		}
		break;
	case EPhase::TaxiOut:
		if (Taxi(10.0))
		{
			Pl.Phase = EPhase::HoldShort;
			Pl.Timer = 8.0;
			Pl.Speed = 0;
		}
		break;
	case EPhase::HoldShort:
		if (Pl.Timer <= 0.0 && !IsRunwayBusy())
		{
			// Turn onto the centreline about as far down the runway as the holding point is from it, then straight on.
			const FVector2D H = Pl.Pos;
			const double Along = FMath::Max(AlongRunway(H), 0.0), Across = FMath::Abs(AcrossRunway(H));
			Pl.Path = FPath();
			Pl.Path.Add(H);
			Pl.Path.Add(Thr + RwyDir * (Along + Across * 0.4));
			Pl.Path.Add(Thr + RwyDir * (Along + Across * 0.4 + 50.0));
			Pl.Path.Add(Thr + RwyDir * (RwyLength + 22000.0));
			Pl.S = 0;
			Pl.Phase = EPhase::LineUp;
			Radio(Tower, FString::Printf(TEXT("%s, runway %s, cleared for takeoff."), *Pl.Callsign, *RunwayIdent),
				FString::Printf(TEXT("%s, runway %s, cleared for takeoff."), *Pl.Spoken, *RwySpoken));
			Radio(Pl.Callsign, FString::Printf(TEXT("Cleared for takeoff %s, %s."), *RunwayIdent, *Pl.Callsign),
				FString::Printf(TEXT("Cleared for takeoff %s, %s."), *RwySpoken, *Pl.Spoken), Pl.Voice);
		}
		break;
	case EPhase::LineUp:
	{
		const double LinedUp = Pl.Path.Cum.Num() > 2 ? Pl.Path.Cum[2] : 0.0;
		Pl.Speed = FMath::Min(Pl.Speed + 0.7 * Dt, 6.0);
		Pl.S += Pl.Speed * Dt;
		if (Pl.S >= LinedUp)
		{
			Pl.Phase = EPhase::TakeoffRoll;
		}
		break;
	}
	case EPhase::TakeoffRoll:
		Pl.Speed += (Pl.Type->bPiston ? 1.3 : 2.0) * Dt;
		Pl.S += Pl.Speed * Dt;
		if (Pl.Speed > Pl.Vr * 0.98)
		{
			Pl.Pitch = FMath::Min(Pl.Pitch + 2.5 * Dt, 8.5);
		}
		if (Pl.Speed > Pl.Vr * 1.06)
		{
			Pl.Phase = EPhase::Climb;
			Pl.Timer = 0;
		}
		break;
	case EPhase::Climb:
		Pl.Vs = FMath::Min(Pl.Vs + 1.5 * Dt, Pl.Type->bPiston ? 3.6 : 11.0);
		Pl.Alt += Pl.Vs * Dt;
		Pl.Speed = FMath::Min(Pl.Speed + 0.8 * Dt, Pl.Vr * 1.25);
		Pl.S += Pl.Speed * Dt;
		Pl.Pitch = FMath::Min(Pl.Pitch + 1.0 * Dt, 10.0);
		if (-Pl.Timer > 4.0)
		{
			Pl.Gear = FMath::Min(Pl.Gear + Dt / 10.0, 1.0);
		}
		if (!Pl.bCalled && Pl.Alt > 300.0)
		{
			Pl.bCalled = true;
			Radio(Tower, FString::Printf(TEXT("%s, contact departure. Good day."), *Pl.Callsign), FString::Printf(TEXT("%s, contact departure. Good day."), *Pl.Spoken));
		}
		if (Pl.S >= Pl.Path.Length() - 1.0)
		{
			Pl.Stand = -2;
		}
		break;
	case EPhase::Final:
	{
		const double Touch = Pl.Path.Cum[1] - RwyLength + 350.0;   // 350 m past the threshold
		Pl.Speed = FMath::Max(Pl.Speed - 0.3 * Dt, Pl.Vapp);
		Pl.S += Pl.Speed * Dt;
		const double OnSlope = (Touch - Pl.S) * Glide;
		if (OnSlope > 9.0)
		{
			Pl.Alt = OnSlope;
			Pl.Vs = -Pl.Speed * Glide;
		}
		else
		{
			// The flare: the sink rate eases off to about 1 m/s and the nose comes up.
			Pl.Vs += (-1.4 - Pl.Vs) * FMath::Min(Dt / 1.2, 1.0);
			Pl.Alt += Pl.Vs * Dt;
			Pl.Pitch = FMath::Min(Pl.Pitch + 1.0 * Dt, 5.0);
		}
		if (!Pl.bCalled && Touch - Pl.S < 9500.0)
		{
			Pl.bCalled = true;
			const TCHAR* Clearance = Pl.bTouchAndGo ? TEXT("cleared touch and go") : TEXT("cleared to land");
			const TCHAR* Readback = Pl.bTouchAndGo ? TEXT("Cleared touch and go") : TEXT("Cleared to land");
			Radio(Tower, FString::Printf(TEXT("%s, runway %s, %s."), *Pl.Callsign, *RunwayIdent, Clearance),
				FString::Printf(TEXT("%s, runway %s, %s."), *Pl.Spoken, *RwySpoken, Clearance));
			Radio(Pl.Callsign, FString::Printf(TEXT("%s %s, %s."), Readback, *RunwayIdent, *Pl.Callsign),
				FString::Printf(TEXT("%s %s, %s."), Readback, *RwySpoken, *Pl.Spoken), Pl.Voice);
		}
		if (Pl.Alt <= 0.0)
		{
			Pl.Alt = 0;
			Pl.Vs = 0;
			Pl.Phase = EPhase::Rollout;
			UE_LOG(LogTraffic, Log, TEXT("%s touched down %.0f m past the threshold"), *Pl.Callsign, AlongRunway(Pl.Pos));
		}
		break;
	}
	case EPhase::Rollout:
		Pl.Speed = FMath::Max(Pl.Speed - 2.0 * Dt, 9.0);
		Pl.S += Pl.Speed * Dt;
		Pl.Pitch = FMath::Max(Pl.Pitch - 1.5 * Dt, 0.0);
		if (Pl.bTouchAndGo && Pl.Speed < Pl.Vapp * 0.8)
		{
			// Flaps up, full power, and off again.
			Pl.Phase = EPhase::TakeoffRoll;
			Pl.bCalled = false;
			break;
		}
		if (Pl.Speed <= 16.0)
		{
			const FStand& St = Airport->Stands[Pl.Stand];
			const FVector2D Gate = Local(St.Lat, St.Lon);
			FPath Route;
			FString Via;
			// Plan from where it will be at taxi speed, and leave out runway nodes behind that.
			const double Along0 = AlongRunway(Pl.Pos) + 40.0;
			const FVector2D From = Thr + RwyDir * Along0;
			if (!PlanTaxi(From, Gate, Route, Via))
			{
				UE_LOG(LogTraffic, Warning, TEXT("%s: no taxi route to gate %s"), *Pl.Callsign, *St.Ref);
				Pl.Stand = -2;
				break;
			}
			FPath In;
			In.Add(Pl.Pos);
			In.Add(From);
			bool bLeft = false;
			for (int32 K = 1; K < Route.P.Num(); ++K)
			{
				const FVector2D X = Route.P[K];
				if (!bLeft && FMath::Abs(AcrossRunway(X)) < 30.0 && AlongRunway(X) < Along0 + 20.0)
				{
					continue;   // a runway node behind the aircraft
				}
				bLeft = true;
				In.Add(X);
			}
			In.Add(Gate);
			Pl.Path = In;
			Pl.S = 0;
			Pl.Phase = EPhase::TaxiIn;
			TArray<FString> Ways;
			Via.ParseIntoArray(Ways, TEXT(" "));
			FString ViaSpoken;
			for (const FString& W : Ways)
			{
				ViaSpoken += (ViaSpoken.IsEmpty() ? TEXT("") : TEXT(", ")) + FlightRadio::Phonetic(W);
			}
			Radio(Ground, FString::Printf(TEXT("%s, taxi to gate %s via %s."), *Pl.Callsign, *St.Ref, *Via),
				FString::Printf(TEXT("%s, taxi to gate %s via %s."), *Pl.Spoken, *FlightRadio::Phonetic(St.Ref), *ViaSpoken));
		}
		break;
	case EPhase::TaxiIn:
		if (Taxi(10.0))
		{
			Pl.Phase = EPhase::Parked;
			Pl.Timer = Rng.FRandRange(150.0, 240.0);
			Pl.Speed = 0;
			if (AAirportActor* Ap = FindAirportActor())
			{
				Ap->ServeStand(Pl.Stand, *Pl.Type, true);
			}
		}
		break;
	case EPhase::Parked:
		if (Pl.Timer <= 0.0)
		{
			// Turned round: it leaves again as a departure.
			Pl.Phase = EPhase::AtGate;
			Pl.Timer = 60.0;
			Pl.bServiceEnded = false;
			Pl.bCalled = Pl.bCalled2 = false;
			UE_LOG(LogTraffic, Log, TEXT("%s turned round at gate %s, departing"), *Pl.Callsign, *Airport->Stands[Pl.Stand].Ref);
		}
		break;
	}
	if (Pl.Stand != -2)
	{
		Place(Pl);
		UpdateLights(Pl);
	}
}

void ATrafficActor::Place(FPlane& Pl)
{
	Pl.Pos = Pl.Path.At(Pl.S);
	// The nose points 15 m along the path, so corners are steered round rather than snapped.
	const FVector2D Look = Pl.Path.At(Pl.S + 15.0) - Pl.Pos;
	if (Look.SizeSquared() > 1.0)
	{
		Pl.Heading = HeadingOf(Pl.bReverse ? -Look : Look);
	}
	const ACesiumGeoreference* Geo = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
	if (!Geo || !Pl.Mesh)
	{
		return;
	}
	const FVector2D LL = Geo::FromLocal(Airport->Lat, Airport->Lon, Pl.Pos);
	// In the air, heights are from the runway's threshold; on the ground, the paved surface's own.
	const double Height = Pl.Alt > 0.0 ? RwyHeight + Pl.Alt : Airport->SurfaceHeight(LL.Y, LL.X);
	const FVector At = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(LL.X, LL.Y, Height));
	const FMatrix Esu = Geo->ComputeEastSouthUpToUnrealTransformation(At);
	const FVector East = Esu.TransformVector(FVector::XAxisVector).GetSafeNormal();
	const FVector North = -Esu.TransformVector(FVector::YAxisVector).GetSafeNormal();
	const FVector Up = Esu.TransformVector(FVector::ZAxisVector).GetSafeNormal();
	const double H = FMath::DegreesToRadians(Pl.Heading), P = FMath::DegreesToRadians(Pl.Pitch);
	const FVector Flat = East * FMath::Sin(H) + North * FMath::Cos(H);
	const FVector Fwd = Flat * FMath::Cos(P) + Up * FMath::Sin(P);
	const FVector BodyUp = Up * FMath::Cos(P) - Flat * FMath::Sin(P);
	Pl.Mesh->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromXZ(Fwd, BodyUp).Rotator());
	if (Pl.GearClip)
	{
		Pl.Mesh->SetPosition(float(Pl.Gear) * Pl.GearClip->GetPlayLength(), false);
	}
	if (Pl.Tug)
	{
		if (Pl.TugAway > 40.0 || Pl.Phase > EPhase::StartUp)
		{
			Pl.Tug->DestroyComponent();
			Pl.Tug = nullptr;
			return;
		}
		// Under the nose wheel, facing the aircraft, until it unhooks after the push and drives
		// forward and off to the right.
		const FVector2D F = HeadingVector(Pl.Heading), Rt(F.Y, -F.X);
		const FVector2D Hook = Pl.Pos - F * (Pl.Type->NoseGearX() - 3.3);
		const double Ahead = FMath::Min(Pl.TugAway, 8.0), Side = FMath::Max(Pl.TugAway - 8.0, 0.0);
		const FVector2D TugPos = Hook + F * Ahead + Rt * Side;
		const FVector2D TugDir = Pl.TugAway > 8.0 ? (F * 0.3 + Rt).GetSafeNormal() : -F;
		const FVector2D TLL = Geo::FromLocal(Airport->Lat, Airport->Lon, TugPos);
		const FVector TugAt = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(FVector(TLL.X, TLL.Y, Airport->SurfaceHeight(TLL.Y, TLL.X)));
		const FVector TugFwd = East * TugDir.X + North * TugDir.Y;
		Pl.Tug->SetWorldLocationAndRotation(TugAt, FRotationMatrix::MakeFromXZ(TugFwd, Up).Rotator());
	}
}

TArray<FTrafficInfo> ATrafficActor::GetTraffic() const
{
	TArray<FTrafficInfo> Out;
	if (!Airport)
	{
		return Out;
	}
	for (const FPlane& Pl : Planes)
	{
		FTrafficInfo& I = Out.AddDefaulted_GetRef();
		const FVector2D LL = Geo::FromLocal(Airport->Lat, Airport->Lon, Pl.Pos);
		I.Callsign = Pl.Callsign;
		I.Lat = LL.Y;
		I.Lon = LL.X;
		I.AltitudeFt = (RwyHeight + Pl.Alt - FGeoid::Height(LL.Y, LL.X)) * 3.28084;
		I.HeadingDeg = Pl.Heading;
		I.SpeedKts = Pl.Speed * 1.94384;
		I.bOnGround = Pl.Alt <= 0.0;
	}
	return Out;
}
