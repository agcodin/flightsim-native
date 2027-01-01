#include "AircraftPawn.h"
#include "FlightWeather.h"
#include "Cesium3DTileset.h"
#include "CesiumCameraManager.h"
#include "EngineUtils.h"
#include "Misc/App.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "FlightSound.h"
#include "FlightJoystick.h"
#include "Cockpit.h"
#include "CockpitDeck.h"
#include "AircraftTypes.h"

#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "CesiumGeoreference.h"
#include "AirportActor.h"
#include "GroundVehicles.h"
#include "ProceduralMeshComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "FlightSimGameMode.h"
#include "Traffic.h"
#include "CruiseTraffic.h"
#include "EngineUtils.h"
#include "GeoReferencingSystem.h"
#include "Camera/PlayerCameraManager.h"
#include "FlightPlan.h"
#include "GeoData.h"
#include "JSBSimMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogAircraft, Log, All);

void UAircraftMeshComponent::SetLocalBoneTransform(int32 BoneIndex, const FTransform& Transform)
{
	if (BoneSpaceTransforms.IsValidIndex(BoneIndex))
	{
		BoneSpaceTransforms[BoneIndex] = Transform;
		MarkRefreshTransformDirty();
	}
}

bool FPositionClip::Build(const UAnimSequence* Sequence, const USkeletalMesh* Mesh)
{
	Bones.Reset();
	Samples.Reset();
	if (!Sequence || !Mesh || !Sequence->GetSkeleton())
	{
		return false;
	}
	const FReferenceSkeleton& MeshRef = Mesh->GetRefSkeleton();
	const FReferenceSkeleton& SkelRef = Sequence->GetSkeleton()->GetReferenceSkeleton();
	const double Length = Sequence->GetPlayLength();
	for (int32 Bone = 0; Bone < MeshRef.GetNum(); ++Bone)
	{
		const int32 SkelBone = SkelRef.FindBoneIndex(MeshRef.GetBoneName(Bone));
		if (SkelBone == INDEX_NONE)
		{
			continue;
		}
		// The importer bakes every bone into every clip; keep only the bones this one moves.
		const FTransform& Rest = MeshRef.GetRefBonePose()[Bone];
		TArray<FTransform> S;
		S.SetNum(NumSamples);
		bool bMoves = false;
		for (int32 i = 0; i < NumSamples; ++i)
		{
			const FAnimExtractContext Context(Length * i / (NumSamples - 1));
			Sequence->GetBoneTransform(S[i], FSkeletonPoseBoneIndex(SkelBone), Context, false);
			bMoves |= S[i].GetRotation().AngularDistance(Rest.GetRotation()) > FMath::DegreesToRadians(0.05)
				|| FVector::Dist(S[i].GetTranslation(), Rest.GetTranslation()) > 0.05;
		}
		if (bMoves)
		{
			Bones.Add(Bone);
			Samples.Add(MoveTemp(S));
		}
	}
	return Bones.Num() > 0;
}

void FPositionClip::Apply(UAircraftMeshComponent* Mesh, double P) const
{
	const double X = FMath::Clamp(P, 0.0, 1.0) * (NumSamples - 1);
	const int32 I = FMath::Min(int32(X), NumSamples - 2);
	const float Alpha = float(X - I);
	for (int32 k = 0; k < Bones.Num(); ++k)
	{
		FTransform T;
		T.Blend(Samples[k][I], Samples[k][I + 1], Alpha);
		Mesh->SetLocalBoneTransform(Bones[k], T);
	}
}

AAircraftPawn::AAircraftPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	// Pawns placed in a level get an AI controller by default; this one waits for the player.
	AutoPossessAI = EAutoPossessAI::Disabled;

	Mesh = CreateDefaultSubobject<UAircraftMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RootComponent = Mesh;
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(TEXT("/Game/Aircraft/B777_300ER/B777_300ER.B777_300ER"));
	if (MeshAsset.Succeeded())
	{
		Mesh->SetSkinnedAssetAndUpdate(MeshAsset.Object);
	}

	// Outside lights, placed from the model's build script (Aircraft/B777_300ER/build.py): x aft of
	// the nose tip, y to the right, z up from the ground, in metres. The raked wingtip ends at x
	// 48.5 to 49.1, y 32.4 and z 7.7; the fuselage is a 3.1 m circle centred 5.76 m up.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto At = [](double X, double Y, double Z) { return FVector(-X * 100.0, Y * 100.0, Z * 100.0); };
	const FVector LightPos[NumExtLights] = {
		At(48.6, -32.5, 7.78), At(48.6, 32.5, 7.78), At(73.2, 0, 7.0),
		At(49.0, -32.45, 7.75), At(49.0, 32.45, 7.75), At(73.25, 0, 7.25),
		At(30.0, 0, 8.95), At(22.0, 0, 2.55) };
	for (int32 K = 0; K < NumExtLights; ++K)
	{
		UStaticMeshComponent* L = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("ExtLight%d"), K));
		L->SetupAttachment(Mesh);
		L->SetStaticMesh(Sphere.Object);
		L->SetRelativeLocation(LightPos[K]);
		L->SetRelativeScale3D(FVector(0.22));
		L->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		L->SetCastShadow(false);
		ExtLights.Add(L);
	}
	for (const int32 K : { int32(StrobeLeft), int32(StrobeRight), int32(BeaconTop), int32(BeaconBottom) })
	{
		UPointLightComponent* P = CreateDefaultSubobject<UPointLightComponent>(*FString::Printf(TEXT("FlashLight%d"), K));
		P->SetupAttachment(Mesh);
		P->SetRelativeLocation(LightPos[K] + (K == BeaconBottom ? FVector(0, 0, -30) : FVector::ZeroVector));
		P->SetLightColor(K >= BeaconTop ? FLinearColor(1.0f, 0.05f, 0.02f) : FLinearColor::White);
		P->SetAttenuationRadius(K >= BeaconTop ? 1500.0f : 3000.0f);
		P->SetCastShadows(false);
		P->SetIntensityUnits(ELightUnits::Candelas);
		P->SetIntensity(0);
		FlashLights.Add(P);
	}
	for (const double Side : { -1.0, 1.0 })
	{
		USpotLightComponent* Spot = CreateDefaultSubobject<USpotLightComponent>(Side < 0 ? TEXT("LandingLightL") : TEXT("LandingLightR"));
		Spot->SetupAttachment(Mesh);
		Spot->SetRelativeLocationAndRotation(At(25.5, Side * 4.2, 3.6), FRotator(-2.5, Side * -1.5, 0));
		Spot->SetIntensityUnits(ELightUnits::Candelas);
		Spot->SetIntensity(0);
		Spot->SetAttenuationRadius(120000.0f);
		Spot->SetInnerConeAngle(4.0f);
		Spot->SetOuterConeAngle(11.0f);
		Spot->SetCastShadows(false);
		LandingLights.Add(Spot);
	}
	auto MakeSpot = [&](const TCHAR* Name, const FVector& From, const FVector& Towards, float Cone, float Radius, const FLinearColor& Colour)
	{
		USpotLightComponent* Spot = CreateDefaultSubobject<USpotLightComponent>(Name);
		Spot->SetupAttachment(Mesh);
		Spot->SetRelativeLocationAndRotation(From, (Towards - From).Rotation());
		Spot->SetIntensityUnits(ELightUnits::Candelas);
		Spot->SetIntensity(0);
		Spot->SetAttenuationRadius(Radius);
		Spot->SetInnerConeAngle(Cone * 0.5f);
		Spot->SetOuterConeAngle(Cone);
		Spot->SetCastShadows(false);
		Spot->SetLightColor(Colour);
		return Spot;
	};
	// Positions from build.py: the stabiliser's upper surface 4.5 m out (x 69, z 7.45) lighting the
	// fin about 12.5 m up; the fuselage side ahead of the wing lighting the leading edge and nacelle;
	// the nose gear leg; and the wing roots' leading edges, turned 50 degrees out.
	const FLinearColor Warm(1.0f, 0.93f, 0.82f);
	for (const double Side : { -1.0, 1.0 })
	{
		const TCHAR* Sfx = Side < 0 ? TEXT("L") : TEXT("R");
		LogoLights.Add(MakeSpot(*FString::Printf(TEXT("LogoLight%s"), Sfx), At(69.0, Side * 4.5, 7.45), At(66.0, 0, 12.0), 42.0f, 1800.0f, Warm));
		WingLights.Add(MakeSpot(*FString::Printf(TEXT("WingLight%s"), Sfx), At(24.0, Side * 2.95, 6.3), At(30.0, Side * 12.0, 4.6), 22.0f, 3500.0f, Warm));
		TurnoffLights.Add(MakeSpot(*FString::Printf(TEXT("TurnoffLight%s"), Sfx), At(24.6, Side * 4.6, 4.4), At(24.6 - 30.0, Side * (4.6 + 36.0), 0.0), 30.0f, 12000.0f, FLinearColor::White));
	}
	TaxiLight = MakeSpot(TEXT("TaxiLight"), At(5.6, 0, 2.1), At(-60.0, 0, 0.0), 26.0f, 15000.0f, FLinearColor::White);
	Windows = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Windows"));
	Windows->SetupAttachment(Mesh);
	Windows->SetStaticMesh(Cube.Object);
	Windows->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Windows->SetCastShadow(false);
	// Cabin windows 0.56 m apart from 7.9 to 64.5 m, as the skin paints them, skipping the five
	// door pairs. Ahead of 10 m and behind 55 m the fuselage narrows, so the windows follow its
	// side at the window line (worked out from the builder's fuselage profile).
	static const double DoorX[] = { 6.74, 17.07, 32.92, 46.46, 59.67 };
	static const double TaperX[] = { 7.9, 9.0, 10.0, 55.0, 56.0, 57.0, 58.0, 59.0, 60.0, 61.0, 62.0, 63.0, 64.0, 64.5 };
	static const double TaperY[] = { 2.94, 3.06, 3.085, 3.085, 3.05, 3.01, 2.94, 2.85, 2.74, 2.61, 2.46, 2.28, 2.03, 1.88 };
	for (double X = 7.9; X < 64.5; X += 0.56)
	{
		bool bDoor = false;
		for (const double D : DoorX)
		{
			bDoor |= FMath::Abs(X - D) < 1.135;
		}
		if (bDoor)
		{
			continue;
		}
		int32 K = 0;
		while (K < UE_ARRAY_COUNT(TaperX) - 2 && X > TaperX[K + 1])
		{
			++K;
		}
		const double Y = FMath::Lerp(TaperY[K], TaperY[K + 1], FMath::Clamp((X - TaperX[K]) / (TaperX[K + 1] - TaperX[K]), 0.0, 1.0));
		// Along the taper the side turns in, by the slope of the half-width.
		const double Yaw = FMath::RadiansToDegrees(FMath::Atan((TaperY[K + 1] - TaperY[K]) / (TaperX[K + 1] - TaperX[K])));
		for (const double Side : { -1.0, 1.0 })
		{
			Windows->AddInstance(FTransform(FRotator(0.0, -Side * Yaw, 0.0), At(X, Side * Y, 6.15), FVector(0.25, 0.02, 0.38)));
		}
	}

	// The mesh has its nose tip at the origin, +X forward and z 0 on the ground. JSBSim's structural
	// frame puts x aft and z up from its own origin: this offset puts the FDM's main gear contact
	// (x 275.6 in, z -226 in) under our main gear axles (37.11 m aft of the nose), with the tyres on
	// the ground once the struts settle (checked with -FlightTest).
	FDM = CreateDefaultSubobject<UJSBSimMovementComponent>(TEXT("FDM"));
	FDM->AircraftModel = TEXT("777-300ER");
	FDM->StructuralFrameOrigin = FVector(-3011.0, 0.0, 574.0);
	FDM->DrawDebug = false;

	ChaseArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseArm"));
	ChaseArm->SetupAttachment(Mesh);
	ChaseArm->SetRelativeLocation(FVector(-3500.0, 0.0, 700.0));
	ChaseArm->TargetArmLength = 9000.0f;
	ChaseArm->bDoCollisionTest = false;
	ChaseArm->bInheritRoll = false;
	ChaseArm->bEnableCameraLag = true;
	ChaseArm->CameraLagSpeed = 10.0f;
	ChaseArm->CameraLagMaxDistance = 3000.0f;
	ChaseArm->bEnableCameraRotationLag = true;
	ChaseArm->CameraRotationLagSpeed = 4.0f;

	ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
	ChaseCamera->SetupAttachment(ChaseArm, USpringArmComponent::SocketName);

	// Captain's eye point, roughly: 4.2 m aft of the nose, 0.55 m left of centre, 6.2 m up.
	NoseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("NoseCamera"));
	NoseCamera->SetupAttachment(Mesh);
	NoseCamera->SetRelativeLocation(FVector(-420.0, -55.0, 620.0));
	NoseCamera->SetFieldOfView(80.0f);
	NoseCamera->SetAutoActivate(false);
	TowerCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("TowerCamera"));
	TowerCamera->SetupAttachment(Mesh);
	TowerCamera->SetUsingAbsoluteLocation(true);
	TowerCamera->SetUsingAbsoluteRotation(true);
	TowerCamera->SetAutoActivate(false);
	PaxCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("PaxCamera"));
	PaxCamera->SetupAttachment(Mesh);
	PaxCamera->SetFieldOfView(75.0f);
	PaxCamera->SetAutoActivate(false);
	Cockpit = CreateDefaultSubobject<UCockpitComponent>(TEXT("Cockpit"));
	Cockpit->SetupAttachment(Mesh);

	// Keep auto-exposure within daylight (EV100 12 to 15). Against a dark backdrop, such as the empty
	// globe before Cesium's tiles load, it otherwise brightens until the white aircraft burns out.
	for (UCameraComponent* Camera : {ChaseCamera.Get(), NoseCamera.Get(), TowerCamera.Get(), PaxCamera.Get()})
	{
		FPostProcessSettings& PP = Camera->PostProcessSettings;
		PP.bOverride_AutoExposureMinBrightness = PP.bOverride_AutoExposureMaxBrightness = true;
		PP.AutoExposureMinBrightness = 12.0f;
		PP.AutoExposureMaxBrightness = 15.0f;
	}
	NoseCamera->PostProcessSettings.AutoExposureMinBrightness = 12.8f;   // see SetExposureRange
	// The flight deck view keeps the engine's exposure: the world grade's two thirds of a stop darker
	// (AFlightSimGameMode) would dim the displays, which are already the darkest thing in view.
	NoseCamera->PostProcessSettings.bOverride_AutoExposureBias = true;
	NoseCamera->PostProcessSettings.AutoExposureBias = FPostProcessSettings().AutoExposureBias;
}

void AAircraftPawn::BeginPlay()
{
	FFlightJoystick::Get().Start();
	ApplyType();
	FParse::Value(FCommandLine::Get(), TEXT("LowerPage="), LowerPage);   // -LowerPage=DOOR, for tests
	FParse::Value(FCommandLine::Get(), TEXT("RandomFailures="), RandomFailureMinutes);
	BaroInHg = GetQnhInHg();   // the crew set the airport's QNH before they started
	Cockpit->SetVisibility(false, true);
	if (FParse::Param(FCommandLine::Get(), TEXT("Cockpit")))
	{
		SetView(1);   // -Cockpit starts on the flight deck
	}
	int32 PaxStart = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("PaxView="), PaxStart))
	{
		SetView(2 + FMath::Clamp(PaxStart, 1, 3));   // -PaxView=1..3 starts at a cabin window
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("OverheadView")))
	{
		SetView(6);   // -OverheadView starts looking up at the overhead panel
	}
	bWantTowerView = FParse::Param(FCommandLine::Get(), TEXT("TowerCam"));
	FParse::Value(FCommandLine::Get(), TEXT("CockpitLook="), CockpitYaw);
	FParse::Value(FCommandLine::Get(), TEXT("CockpitPitch="), CockpitPitch);
	float Fov = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("CockpitFov="), Fov))
	{
		NoseCamera->SetFieldOfView(Fov);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("SoundTest")))
	{
		const FString Path = FPaths::ProjectSavedDir() / TEXT("SoundTest.wav");
		UE_LOG(LogAircraft, Display, TEXT("SOUNDTEST %s %s"), UFlightSoundComponent::RenderTest(Path) ? TEXT("wrote") : TEXT("failed to write"), *Path);
	}
	// Test runs (-FlightTest, offscreen or unattended) are always silent, as is -nosound.
	const bool bSilent = FParse::Param(FCommandLine::Get(), TEXT("nosound")) || FParse::Param(FCommandLine::Get(), TEXT("FlightTest"))
		|| FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) || FApp::IsUnattended();
	if (bSilent)
	{
		FApp::SetVolumeMultiplier(0.0f);
	}
	else
	{
		Sound = NewObject<UFlightSoundComponent>(this);
		Sound->SetupAttachment(RootComponent);
		Sound->RegisterComponent();
		Sound->Start();
	}
	if (UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AirportLight.M_AirportLight")))
	{
		// Linear colours: aviation red, green and white, the strobes a bluer white.
		const FLinearColor Red(1.0f, 0.03f, 0.02f), Green(0.05f, 1.0f, 0.3f), White(1.0f, 0.85f, 0.65f), Strobe(0.85f, 0.9f, 1.0f);
		const FLinearColor Colours[NumExtLights] = { Red, Green, White, Strobe, Strobe, Strobe, Red, Red };
		for (int32 K = 0; K < NumExtLights; ++K)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Glow, this);
			M->SetVectorParameterValue(TEXT("Colour"), Colours[K]);
			ExtLights[K]->SetMaterial(0, M);
			ExtLightMaterials.Add(M);
		}
	}
	if (UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Emissive.M_Emissive")))
	{
		WindowMaterial = UMaterialInstanceDynamic::Create(Plain, this);
		WindowMaterial->SetVectorParameterValue(TEXT("Colour"), FLinearColor(1.0f, 0.72f, 0.4f));
		Windows->SetMaterial(0, WindowMaterial);
	}
	SetLightBrightness(LightBrightness);

	// A pawn placed from code never ran the editor's property-change hook, which is what fills the
	// gear, tank and engine tables from the model. Fill them before the component starts JSBSim.
	if (FDM->Gears.Num() == 0)
	{
		FDM->LoadAircraft(true);
	}
	bFlightTest = FParse::Param(FCommandLine::Get(), TEXT("FlightTest"));
	FParse::Value(FCommandLine::Get(), TEXT("FlightTestSeconds="), TestDuration);
	bTestShots = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestShots"));
	bVsd = FParse::Param(FCommandLine::Get(), TEXT("Vsd"));
	bTestRTO = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestRTO"));
	bTestHandsOff = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestHandsOff"));
	bTestTaxi = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestTaxi"));
	bTestAutopilot = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestAutopilot"));
	bTestPushback = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestPushback"));
	FParse::Value(FCommandLine::Get(), TEXT("TaxiTurnKts="), TaxiTurnKts);
	AtisRequests = FParse::Param(FCommandLine::Get(), TEXT("Atis")) ? 1 : 0;   // -Atis plays it at the start
	bShowHelp = FParse::Param(FCommandLine::Get(), TEXT("Help"));
	if (FParse::Value(FCommandLine::Get(), TEXT("MapRange="), MapRange))
	{
		MapRange = FMath::Clamp(MapRange, 0, 4);
	}
	if (FParse::Value(FCommandLine::Get(), TEXT("SimRate="), SimRate))
	{
		SimRate = FMath::Clamp(SimRate, 0.25, 100.0);
		ApplySimRate();
	}
	FParse::Value(FCommandLine::Get(), TEXT("Volume="), Volume);
	bBigMap = FParse::Param(FCommandLine::Get(), TEXT("BigMap"));
	Volume = FMath::Clamp(Volume, 0.0f, 2.0f);
	if (FParse::Value(FCommandLine::Get(), TEXT("Route="), RouteText, /*bShouldStopOnSeparator=*/false))
	{
		Route = ParseRoute(RouteText);
		FString Names;
		for (const FWaypoint& W : Route)
		{
			Names += (Names.IsEmpty() ? TEXT("") : TEXT(" ")) + W.Name + (W.AltitudeFt >= 0 ? FString::Printf(TEXT("@%.0f"), W.AltitudeFt) : FString());
		}
		UE_LOG(LogAircraft, Display, TEXT("Route: %s"), *Names);
	}

	// The 777's, 737's and A320's overheads have the battery, APU, fuel and engine start switches. With
	// them the switches run the systems; -ColdDark (from a gate) starts with everything off, on ground power.
	bSystems = !GetType().bPiston && FDM->EngineCommands.Num() == 2 && Cockpit->GetControls().ContainsByPredicate(
		[](const FCockpitControlTag& T) { return FAircraftSystems::Find(T.Name) == FAircraftSystems::Battery; });
	// A cold and dark start needs the FUEL CONTROL switches, which only the 777's deck has.
	const bool bColdDark = bSystems && FParse::Param(FCommandLine::Get(), TEXT("ColdDark")) && FCString::Stristr(FCommandLine::Get(), TEXT("-Gate="))
		&& Cockpit->GetControls().ContainsByPredicate([](const FCockpitControlTag& T) { return T.Name == TEXT("FUEL CONTROL L"); });
	if (bSystems)
	{
		Systems.Init(bColdDark);
		Cockpit->Systems = &Systems;
		FDM->bStartWithEngineRunning = !bColdDark;
		bGroundPower = bColdDark;
		bColdDarkStart = bColdDark;
		UE_LOG(LogTemp, Log, TEXT("Systems: %s"), bColdDark ? TEXT("cold and dark") : TEXT("ready, engines running"));
		// -SwitchOn=WING,TAXI and -SwitchOff=CB_PACK_L,ENG_PUMP_L (tests): sets those switches by
		// their names, _ for spaces. Off is the first position (a breaker's PULLED).
		for (const bool bOn : { true, false })
		{
			FString List;
			if (!FParse::Value(FCommandLine::Get(), bOn ? TEXT("SwitchOn=") : TEXT("SwitchOff="), List, false))   // false: keep reading past the commas
			{
				continue;
			}
			TArray<FString> Names;
			List.ParseIntoArray(Names, TEXT(","));
			for (const FString& N : Names)
			{
				const int32 Sw = FAircraftSystems::Find(N.Replace(TEXT("_"), TEXT(" ")));
				if (Sw >= 0 && Systems.On(Sw) != bOn)
				{
					Systems.Step(Sw, bOn ? 1 : -10);
				}
			}
		}
	}
	SetUpCockpitWiring();
	// -Wipers=INT|LOW|HIGH (tests): both wiper knobs.
	FString WiperSet;
	if (Cockpit && FParse::Value(FCommandLine::Get(), TEXT("Wipers="), WiperSet))
	{
		Cockpit->SetPositionNamedOn(TEXT(""), TEXT("WIPER L"), WiperSet.ToUpper());
		Cockpit->SetPositionNamedOn(TEXT(""), TEXT("WIPER R"), WiperSet.ToUpper());
	}
	// -CockpitDump (tests): every flight deck control and whether it works anything yet.
	if (FParse::Param(FCommandLine::Get(), TEXT("CockpitDump")))
	{
		const TArray<FCockpitControlTag>& All = Cockpit->GetControls();
		for (int32 K = 0; K < All.Num(); ++K)
		{
			const bool bWired = !Cockpit->DescribeControl(K).Contains(TEXT("(not wired yet)"));
			UE_LOG(LogAircraft, Display, TEXT("CockpitDump\t%s\t%s\t%s\t%s"), bWired ? TEXT("wired") : TEXT("NOT"), *All[K].Panel, *All[K].Name, *All[K].Does);
		}
		// With -CockpitWorkAll, click each once and log the hover tag's first line before and after.
		if (FParse::Param(FCommandLine::Get(), TEXT("CockpitWorkAll")))
		{
			for (int32 K = 0; K < All.Num(); ++K)
			{
				FString Before, After, Rest;
				Cockpit->DescribeControl(K).Split(TEXT("\n"), &Before, &Rest);
				const bool bWorked = Cockpit->WorkControl(K, 1);
				Cockpit->DescribeControl(K).Split(TEXT("\n"), &After, &Rest);
				UE_LOG(LogAircraft, Display, TEXT("CockpitWork\t%s\t%s\t%s -> %s"), bWorked ? TEXT("ok") : TEXT("NOOP"), Before == After ? TEXT("same") : TEXT("changed"), *Before, *After);
			}
		}
	}
	Super::BeginPlay();

	// Pose the mesh after JSBSim has moved the aircraft this frame.
	AddTickPrerequisiteComponent(FDM);

	const USkeletalMesh* SkelMesh = Cast<USkeletalMesh>(Mesh->GetSkinnedAsset());
	if (!SkelMesh)
	{
		UE_LOG(LogAircraft, Error, TEXT("No mesh: import the aircraft first (see README)"));
		return;
	}
	const FString Folder = FPackageName::GetLongPackagePath(SkelMesh->GetPackage()->GetName());
	for (const TCHAR* Role : {TEXT("Flaps"), TEXT("Spoilers"), TEXT("Gear"), TEXT("AileronL"), TEXT("AileronR"),
	                          TEXT("Elevator"), TEXT("Rudder"), TEXT("Fans")})
	{
		if (!Clips.Contains(Role))
		{
			const FString Path = FString::Printf(TEXT("%s/AS_%s.AS_%s"), *Folder, Role, Role);
			Clips.Add(Role, LoadObject<UAnimSequence>(nullptr, *Path));
		}
		FPositionClip Clip;
		if (Clip.Build(Clips[Role], SkelMesh))
		{
			FString Names;
			for (int32 B : Clip.Bones)
			{
				Names += SkelMesh->GetRefSkeleton().GetBoneName(B).ToString() + TEXT(" ");
			}
			UE_LOG(LogAircraft, Log, TEXT("Clip %s moves %d bones: %s"), Role, Clip.Bones.Num(), *Names);
			Sampled.Add(Role, MoveTemp(Clip));
		}
		else
		{
			UE_LOG(LogAircraft, Warning, TEXT("Clip %s missing or moves nothing"), Role);
		}
	}
	// On an approach start JSBSim's trim has already set the thrust and flaps for the glide path.
	FlapDetent = bApproach ? FlapDetentsDeg.Num() - 1 : 0;
	Throttle = bApproach ? ReadProperty(TEXT("fcs/throttle-cmd-norm[0]")) : 0;
	if (!Resume.IsEmpty())
	{
		// A resumed flight: its flaps, fuel and autopilot; JSBSim's trim has set the thrust.
		auto D = [&](const TCHAR* K, double Def) { const FString* V = Resume.Find(K); return V ? FCString::Atod(**V) : Def; };
		FlapDetent = FMath::Clamp(int32(D(TEXT("flap"), 0)), 0, FlapDetentsDeg.Num() - 1);
		Throttle = D(TEXT("onground"), 0) > 0.5 ? 0.0 : ReadProperty(TEXT("fcs/throttle-cmd-norm[0]"));
		if (const double Fuel = D(TEXT("fuel"), -1); Fuel >= 0)
		{
			SetFuelKg(Fuel);
		}
		AP.bOn = D(TEXT("ap"), 0) > 0.5;
		AP.bAutoThrottle = D(TEXT("at"), 0) > 0.5;
		AP.AltitudeFt = D(TEXT("ap_alt"), AP.AltitudeFt);
		AP.HeadingDeg = D(TEXT("ap_hdg"), AP.HeadingDeg);
		AP.SpeedKts = D(TEXT("ap_spd"), AP.SpeedKts);
		AP.bLnav = D(TEXT("ap_lnav"), 0) > 0.5 && Route.Num() > 0;
		AP.bVnav = D(TEXT("ap_vnav"), 0) > 0.5;
		UE_LOG(LogAircraft, Display, TEXT("Resume: flaps %d, fuel %.0f kg, autopilot %s at %.0f ft, %.0f kt"), FlapDetent, GetFuelKg(), AP.bOn ? TEXT("on") : TEXT("off"), AP.AltitudeFt, AP.SpeedKts);
	}
	// -FlightReplay=file: the flight model stops and the aircraft follows the recording.
	if (FString ReplayPath; FParse::Value(FCommandLine::Get(), TEXT("FlightReplay="), ReplayPath))
	{
		LoadReplay(ReplayPath);
		FDM->bManualStep = bReplaying;
	}
	ThrottleHold = Throttle;
}

void AAircraftPawn::SetApproachStart(double SpeedKts)
{
	bApproach = true;
	ApproachSpeedKts = SpeedKts;
	FDM->StartOnGround = false;
	FDM->InitialCalibratedAirSpeedKts = SpeedKts;
	FDM->InitialFlightPathAngleDeg = -3.0;
	FDM->FlapPositionAtStart = 1.0;
	FDM->bStartWithGearDown = true;
}

void AAircraftPawn::SetWeather(double FromDeg, double Kts, double Gust, int32 Severity)
{
	WindFromDeg = FromDeg;
	WindKts = Kts;
	GustKts = Gust;
	TurbulenceSeverity = Severity;
	bWeatherSet = true;
}

void AAircraftPawn::UpdateWind(float DeltaSeconds)
{
	if (!bWeatherSet)
	{
		return;
	}
	auto Set = [this](const TCHAR* Property, double Value)
	{
		FString Out;
		FDM->CommandConsole(Property, FString::SanitizeFloat(Value), Out);
	};
	if (TurbulenceSeverity > 0)
	{
		// Dryden turbulence scaled by the wind at 20 ft (MIL-F-8785C, JSBSim's turbulence type 3).
		Set(TEXT("atmosphere/turb-type"), 3);
		Set(TEXT("atmosphere/turbulence/milspec/windspeed_at_20ft_AGL-fps"), WindKts * 1.68781);
		Set(TEXT("atmosphere/turbulence/milspec/severity"), TurbulenceSeverity);
		TurbulenceSeverity = -TurbulenceSeverity;  // applied
	}
	// The wind is reported 10 m up and grows with the log of height over open ground (a roughness
	// of 3 cm), to about 1.5 times by 300 m. Gusts come and go over a few seconds.
	const double HeightM = FMath::Max(1.0, FDM->AircraftState.AltitudeAGLFt * 0.3048 - 4.0);
	const double Profile = FMath::Clamp(FMath::Loge(HeightM / 0.03) / FMath::Loge(10.0 / 0.03), 0.5, 1.5);
	const double Tau = 3.0;
	GustState += -GustState / Tau * DeltaSeconds + 0.6 * FMath::Sqrt(2.0 * DeltaSeconds / Tau) * FMath::Clamp(FMath::FRandRange(-1.7, 1.7), -1.7, 1.7);
	WindNowKts = WindKts * Profile + GustKts * FMath::Clamp(GustState, 0.0, 1.0) + ShearKts;
	// JSBSim wants where the wind blows to, in feet a second north and east.
	const double To = FMath::DegreesToRadians(WindFromDeg + 180.0);
	Set(TEXT("atmosphere/wind-north-fps"), WindNowKts * 1.68781 * FMath::Cos(To));
	Set(TEXT("atmosphere/wind-east-fps"), WindNowKts * 1.68781 * FMath::Sin(To));
}

void AAircraftPawn::SetExposureRange(double MinEV, double MaxEV, double DeckMinEV)
{
	for (UCameraComponent* Camera : { ChaseCamera.Get(), NoseCamera.Get(), TowerCamera.Get(), PaxCamera.Get() })
	{
		Camera->PostProcessSettings.AutoExposureMinBrightness = float(MinEV);
		Camera->PostProcessSettings.AutoExposureMaxBrightness = float(MaxEV);
	}
	NoseCamera->PostProcessSettings.AutoExposureMinBrightness = float(FMath::Min(DeckMinEV, MaxEV));
}


void AAircraftPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	BuildInput();
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!Input)
	{
		UE_LOG(LogAircraft, Error, TEXT("Enhanced Input is not the project's input component class"));
		return;
	}
	auto Axis = [&](FName Name, void (AAircraftPawn::*Handler)(const FInputActionValue&))
	{
		Input->BindAction(Actions[Name], ETriggerEvent::Triggered, this, Handler);
		Input->BindAction(Actions[Name], ETriggerEvent::Completed, this, Handler);
	};
	Axis("Pitch", &AAircraftPawn::OnPitch);
	Axis("Roll", &AAircraftPawn::OnRoll);
	Axis("Yaw", &AAircraftPawn::OnYaw);
	Axis("PitchStick", &AAircraftPawn::OnPitchStick);
	Axis("RollStick", &AAircraftPawn::OnRollStick);
	Axis("YawStick", &AAircraftPawn::OnYawStick);
	Input->BindAction(Actions["Centre"], ETriggerEvent::Started, this, &AAircraftPawn::OnCentre);
	Input->BindAction(Actions["Autobrake"], ETriggerEvent::Started, this, &AAircraftPawn::OnAutobrake);
	Axis("Throttle", &AAircraftPawn::OnThrottle);
	Axis("Brakes", &AAircraftPawn::OnBrakes);
	Input->BindAction(Actions["Look"], ETriggerEvent::Triggered, this, &AAircraftPawn::OnLook);
	Input->BindAction(Actions["MouseLook"], ETriggerEvent::Triggered, this, &AAircraftPawn::OnMouseLook);
	Axis("LookHold", &AAircraftPawn::OnLookHold);
	Input->BindAction(Actions["Zoom"], ETriggerEvent::Triggered, this, &AAircraftPawn::OnZoom);
	Input->BindAction(Actions["Click"], ETriggerEvent::Started, this, &AAircraftPawn::OnClick);
	Input->BindAction(Actions["FlapsDown"], ETriggerEvent::Started, this, &AAircraftPawn::OnFlapsDown);
	Input->BindAction(Actions["FlapsUp"], ETriggerEvent::Started, this, &AAircraftPawn::OnFlapsUp);
	Input->BindAction(Actions["Gear"], ETriggerEvent::Started, this, &AAircraftPawn::OnGearToggle);
	Input->BindAction(Actions["Speedbrake"], ETriggerEvent::Started, this, &AAircraftPawn::OnSpeedbrakeToggle);
	Input->BindAction(Actions["ParkingBrake"], ETriggerEvent::Started, this, &AAircraftPawn::OnParkingBrakeToggle);
	Input->BindAction(Actions["Pushback"], ETriggerEvent::Started, this, &AAircraftPawn::OnPushbackToggle);
	Input->BindAction(Actions["LandingLights"], ETriggerEvent::Started, this, &AAircraftPawn::OnLandingLightsToggle);
	Input->BindAction(Actions["Camera"], ETriggerEvent::Started, this, &AAircraftPawn::OnCameraToggle);
	Input->BindAction(Actions["Reverse"], ETriggerEvent::Started, this, &AAircraftPawn::OnReverseToggle);
	Input->BindAction(Actions["Autopilot"], ETriggerEvent::Started, this, &AAircraftPawn::OnAutopilotToggle);
	Input->BindAction(Actions["ApproachMode"], ETriggerEvent::Started, this, &AAircraftPawn::OnApproachToggle);
	Input->BindAction(Actions["Lnav"], ETriggerEvent::Started, this, &AAircraftPawn::OnLnavToggle);
	Input->BindAction(Actions["Vnav"], ETriggerEvent::Started, this, &AAircraftPawn::OnVnavToggle);
	Input->BindAction(Actions["Radio"], ETriggerEvent::Started, this, &AAircraftPawn::OnRadioCall);
	Input->BindAction(Actions["Menu"], ETriggerEvent::Started, this, &AAircraftPawn::OnMenu);
	Input->BindAction(Actions["Map"], ETriggerEvent::Started, this, &AAircraftPawn::OnMapToggle);
	Input->BindAction(Actions["WorldMap"], ETriggerEvent::Started, this, &AAircraftPawn::OnWorldMap);
	Input->BindAction(Actions["TaxiRoute"], ETriggerEvent::Started, this, &AAircraftPawn::OnTaxiRoute);
	Input->BindAction(Actions["Pause"], ETriggerEvent::Started, this, &AAircraftPawn::OnPauseToggle);
	Input->BindAction(Actions["Atis"], ETriggerEvent::Started, this, &AAircraftPawn::OnAtis);
	Input->BindAction(Actions["MapRange"], ETriggerEvent::Started, this, &AAircraftPawn::OnMapRange);
	Input->BindAction(Actions["Help"], ETriggerEvent::Started, this, &AAircraftPawn::OnHelp);
	Input->BindAction(Actions["SimRate"], ETriggerEvent::Started, this, &AAircraftPawn::OnSimRate);
	Axis("ApHeading", &AAircraftPawn::OnApHeading);
	Axis("ApAltitude", &AAircraftPawn::OnApAltitude);
	Axis("ApSpeed", &AAircraftPawn::OnApSpeed);
}

void AAircraftPawn::BuildInput()
{
	InputContext = NewObject<UInputMappingContext>(this, TEXT("AircraftControls"));
	auto Action = [&](FName Name, EInputActionValueType ValueType)
	{
		UInputAction* A = NewObject<UInputAction>(this, Name);
		A->ValueType = ValueType;
		Actions.Add(Name, A);
		return A;
	};
	auto Map = [&](UInputAction* A, const FKey& Key, bool bNegate = false)
	{
		FEnhancedActionKeyMapping& M = InputContext->MapKey(A, Key);
		if (bNegate)
		{
			M.Modifiers.Add(NewObject<UInputModifierNegate>(InputContext));
		}
	};
	using EV = EInputActionValueType;
	// Pitch: positive pulls the nose up (S, down arrow, stick back).
	UInputAction* Pitch = Action("Pitch", EV::Axis1D);
	Map(Pitch, EKeys::S); Map(Pitch, EKeys::Down); Map(Pitch, EKeys::W, true); Map(Pitch, EKeys::Up, true);
	// The sticks are their own actions: they set the controls directly, where the keys move them.
	Map(Action("PitchStick", EV::Axis1D), EKeys::Gamepad_LeftY, true);
	UInputAction* Roll = Action("Roll", EV::Axis1D);
	Map(Roll, EKeys::D); Map(Roll, EKeys::Right); Map(Roll, EKeys::A, true); Map(Roll, EKeys::Left, true);
	Map(Action("RollStick", EV::Axis1D), EKeys::Gamepad_LeftX);
	UInputAction* Yaw = Action("Yaw", EV::Axis1D);
	Map(Yaw, EKeys::E); Map(Yaw, EKeys::Q, true);
	UInputAction* YawStick = Action("YawStick", EV::Axis1D);
	Map(YawStick, EKeys::Gamepad_RightShoulder); Map(YawStick, EKeys::Gamepad_LeftShoulder, true);
	UInputAction* Centre = Action("Centre", EV::Boolean);
	Map(Centre, EKeys::Five); Map(Centre, EKeys::NumPadFive);
	Map(Action("Autobrake", EV::Boolean), EKeys::Y);
	UInputAction* Thr = Action("Throttle", EV::Axis1D);
	Map(Thr, EKeys::R); Map(Thr, EKeys::PageUp); Map(Thr, EKeys::F, true); Map(Thr, EKeys::PageDown, true);
	Map(Thr, EKeys::Gamepad_RightTriggerAxis); Map(Thr, EKeys::Gamepad_LeftTriggerAxis, true);
	Map(Action("Brakes", EV::Boolean), EKeys::B);
	Map(Action("ParkingBrake", EV::Boolean), EKeys::P);
	Map(Action("Pushback", EV::Boolean), EKeys::U);
	Map(Action("LandingLights", EV::Boolean), EKeys::L);
	Map(Action("Gear", EV::Boolean), EKeys::G);
	UInputAction* FlapsDown = Action("FlapsDown", EV::Boolean);
	Map(FlapsDown, EKeys::RightBracket); Map(FlapsDown, EKeys::F7);
	UInputAction* FlapsUp = Action("FlapsUp", EV::Boolean);
	Map(FlapsUp, EKeys::LeftBracket); Map(FlapsUp, EKeys::F6);
	Map(Action("Speedbrake", EV::Boolean), EKeys::Slash);
	Map(Action("Camera", EV::Boolean), EKeys::V);
	Map(Action("Reverse", EV::Boolean), EKeys::T);
	Map(Action("Autopilot", EV::Boolean), EKeys::Z);
	Map(Action("ApproachMode", EV::Boolean), EKeys::X);
	Map(Action("Lnav", EV::Boolean), EKeys::N);
	Map(Action("Vnav", EV::Boolean), EKeys::J);
	Map(Action("Radio", EV::Boolean), EKeys::C);
	Map(Action("Menu", EV::Boolean), EKeys::F10);
	Map(Action("Map", EV::Boolean), EKeys::M);
	Map(Action("WorldMap", EV::Boolean), EKeys::F9);
	Map(Action("TaxiRoute", EV::Boolean), EKeys::K);
	Map(Action("Pause", EV::Boolean), EKeys::SpaceBar);
	Map(Action("Atis", EV::Boolean), EKeys::I);
	Map(Action("MapRange", EV::Boolean), EKeys::O);
	Map(Action("Help", EV::Boolean), EKeys::H);
	Map(Action("SimRate", EV::Boolean), EKeys::Tab);
	// Autopilot targets while held: heading (comma and full stop), altitude (minus and equals),
	// speed (semicolon and apostrophe).
	UInputAction* ApHdg = Action("ApHeading", EV::Axis1D);
	Map(ApHdg, EKeys::Period); Map(ApHdg, EKeys::Comma, true);
	UInputAction* ApAlt = Action("ApAltitude", EV::Axis1D);
	Map(ApAlt, EKeys::Equals); Map(ApAlt, EKeys::Hyphen, true);
	UInputAction* ApSpd = Action("ApSpeed", EV::Axis1D);
	Map(ApSpd, EKeys::Apostrophe); Map(ApSpd, EKeys::Semicolon, true);
	// The mouse looks around only while the right button is held, so stray movement (and the burst
	// a window gets when it opens) leaves the camera alone. The right stick always looks.
	Map(Action("MouseLook", EV::Axis2D), EKeys::Mouse2D);
	Map(Action("LookHold", EV::Boolean), EKeys::RightMouseButton);
	Map(Action("Look", EV::Axis2D), EKeys::Gamepad_Right2D);
	Map(Action("Zoom", EV::Axis1D), EKeys::MouseWheelAxis);
	// A left click works the cockpit control under the cursor; shift-click turns it back.
	Map(Action("Click", EV::Boolean), EKeys::LeftMouseButton);

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Sub->AddMappingContext(InputContext, 0);
		}
	}
}

void AAircraftPawn::OnLook(const FInputActionValue& V)
{
	const FVector2D D = V.Get<FVector2D>();
	if (IsCockpitView())
	{
		CockpitYaw = FMath::Clamp(CockpitYaw + D.X * 1.5, -160.0, 160.0);
		CockpitPitch = FMath::Clamp(CockpitPitch + D.Y * 1.5, -70.0, bOverheadView ? 89.0 : 60.0);
		return;
	}
	if (PaxView > 0)
	{
		// Looking about from a seat, as far as a face at the window can turn.
		PaxYaw = FMath::Clamp(PaxYaw + D.X * 1.5, -60.0, 60.0);
		PaxPitch = FMath::Clamp(PaxPitch + D.Y * 1.5, -35.0, 30.0);
		FVector At;
		FRotator Look;
		PaxEye(PaxView + 2, At, Look);
		PaxCamera->SetRelativeRotation(Look + FRotator(PaxPitch, PaxYaw, 0.0));
		return;
	}
		LookYaw = FMath::Fmod(LookYaw + D.X * 1.5, 360.0);
	LookPitch = FMath::Clamp(LookPitch + D.Y * 1.5, -80.0, 60.0);
}

void AAircraftPawn::OnMouseLook(const FInputActionValue& V)
{
	if (bLookHeld && !bFlightTest)
	{
		OnLook(V);
	}
}

void AAircraftPawn::OnClick()
{
	if (IsCockpitView() && HoveredControl != INDEX_NONE)
	{
		const APlayerController* PC = Cast<APlayerController>(GetController());
		const bool bBack = PC && (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift));
		const bool bDid = Cockpit->WorkControl(HoveredControl, bBack ? -1 : 1);
		UE_LOG(LogTemp, Log, TEXT("Cockpit click: %s%s"), *Cockpit->DescribeControl(HoveredControl).Replace(TEXT("\n"), TEXT(" | ")), bDid ? TEXT("") : TEXT(" (nothing yet)"));
	}
}

void AAircraftPawn::OnZoom(const FInputActionValue& V)
{
	if (IsCockpitView())
	{
		// The wheel turns a light knob under the cursor, and zooms everywhere else.
		if (HoveredControl != INDEX_NONE && Cockpit->WorkControl(HoveredControl, V.Get<float>() > 0 ? 1 : -1))
		{
			return;
		}
		NoseCamera->SetFieldOfView(FMath::Clamp(NoseCamera->FieldOfView * (1.0f - 0.08f * V.Get<float>()), 35.0f, 100.0f));
		return;
	}
	if (PaxView > 0)
	{
		PaxCamera->SetFieldOfView(FMath::Clamp(PaxCamera->FieldOfView * (1.0f - 0.08f * V.Get<float>()), 30.0f, 100.0f));
		return;
	}
	ChaseArm->TargetArmLength = FMath::Clamp(ChaseArm->TargetArmLength * (1.0f - 0.1f * V.Get<float>()), 2500.0f, 40000.0f);
}

void AAircraftPawn::OnFlapsDown() { FlapDetent = FMath::Min(FlapDetent + 1, FlapDetentsDeg.Num() - 1); }
void AAircraftPawn::OnFlapsUp() { FlapDetent = FMath::Max(FlapDetent - 1, 0); }

void AAircraftPawn::OnGearToggle()
{
	const bool bDown = FDM->Commands.GearDown > 0.5;
	// The gear lever stays down while any gear carries weight.
	if (bDown && IsOnGround())
	{
		return;
	}
	// Raising it needs the centre hydraulics and the gear control breaker; it always comes down,
	// by gravity if need be (the alternate extension).
	if (bDown && bSystems && !Systems.bGearUpWorks)
	{
		return;
	}
	// A stuck gear stays up when the lever goes down, and only the alternate extension frees it.
	if (!bDown && Systems.Failed[FAircraftSystems::FailGear])
	{
		bGearDisagree = !bGearDisagree;
		UE_LOG(LogAircraft, Display, TEXT("Gear: lever %s, the gear is stuck up"), bGearDisagree ? TEXT("down") : TEXT("up"));
		return;
	}
	FDM->Commands.GearDown = bDown ? 0.0 : 1.0;
}

void AAircraftPawn::AltnGearDown()
{
	FDM->Commands.GearDown = 1.0;
	if (bGearDisagree || Systems.Failed[FAircraftSystems::FailGear])
	{
		UE_LOG(LogAircraft, Display, TEXT("Gear: alternate extension, down by gravity"));
	}
	bGearDisagree = false;
	Systems.Failed[FAircraftSystems::FailGear] = false;
}

double AAircraftPawn::GetQnhInHg()
{
	static const double Qnh = [] { double V = 29.92; FParse::Value(FCommandLine::Get(), TEXT("Altimeter="), V); return FMath::Clamp(V, 28.0, 31.5); }();
	return Qnh;
}

double AAircraftPawn::GetIndicatedAltFt() const
{
	const FAircraftState& S = FDM->AircraftState;
	return S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084 + GetBaroErrorFt();
}

double AAircraftPawn::GetTransitionAltFt() const
{
	return FDM->AircraftState.Longitude < -30.0 ? 18000.0 : 6000.0;
}

bool AAircraftPawn::IsBaroWrong() const
{
	const double Alt = GetIndicatedAltFt(), Ta = GetTransitionAltFt();
	const double Vs = FDM->AircraftState.AltitudeRateFtps * 60.0;
	return (!bBaroStd && Alt > Ta + 500.0) || (bBaroStd && Alt < Ta - 500.0 && Vs < -300.0);
}

bool AAircraftPawn::IsAirDataLost() const
{
	return bSystems && Systems.Failed[FAircraftSystems::FailAdiru] && GetCockpitPositionOn(TEXT("CAPTAIN PANEL"), TEXT("AIR DATA ATT")) != 1;
}

void AAircraftPawn::UpdateTerrainAhead(float DeltaSeconds)
{
	// Twice a second, trace the ground under where the aircraft will be in 10 to 45 s at its
	// present velocity. Terrain above that point within 40 s is TERRAIN, within 20 s PULL UP. It
	// is quiet in the landing configuration (gear down, flaps 20 or more) and on the ground.
	TerrainClock += DeltaSeconds;
	if (TerrainClock < 0.5)
	{
		return;
	}
	const FVector Loc = GetActorLocation();
	const FVector Vel = (Loc - TerrainLastLoc) / TerrainClock;   // cm/s
	TerrainLastLoc = Loc;
	TerrainClock = 0;
	const FAircraftState& St = FDM->AircraftState;
	const bool bLanding = FDM->Commands.GearDown > 0.5 && GetFlapLeverDeg() >= 20.0;
	if (IsOnGround() || St.AltitudeAGLFt < 100.0 || bLanding || Vel.Size() > 40000.0 || Vel.Size() < 2000.0)
	{
		TerrainAlert = 0;
		return;
	}
	AGeoReferencingSystem* Geo = AGeoReferencingSystem::GetGeoReferencingSystem(GetWorld());
	const FVector Up = Geo ? Geo->GetTangentTransformAtEngineLocation(Loc).TransformVector(FVector::ZAxisVector) : FVector::UpVector;
	FCollisionQueryParams Params(TEXT("TerrainAhead"));
	Params.AddIgnoredActor(this);
	FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_GameTraceChannel1);
	int32 Alert = 0;
	for (const double T : { 10.0, 20.0, 30.0, 40.0 })
	{
		const FVector P = Loc + Vel * T;
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByObjectType(Hit, P + Up * 400000.0, P - Up * 400000.0, Objects, Params))
		{
			const double ClearFt = FVector::DotProduct(P - Hit.ImpactPoint, Up) / 30.48;
			if (ClearFt < 100.0)
			{
				Alert = FMath::Max(Alert, T <= 20.0 ? 2 : 1);
			}
		}
	}
	if (Alert != TerrainAlert)
	{
		UE_LOG(LogAircraft, Display, TEXT("GPWS terrain ahead: %s at %.0f ft AGL"), Alert == 2 ? TEXT("PULL UP") : Alert == 1 ? TEXT("TERRAIN") : TEXT("clear"), St.AltitudeAGLFt);
		TerrainAlert = Alert;
	}
}

void AAircraftPawn::UpdateWindshear(float DeltaSeconds)
{
	const FAircraftState& St = FDM->AircraftState;
	const double Agl = St.AltitudeAGLFt;
	const bool bAirborne = !IsOnGround();
	// A microburst on about a third of approaches with gusts of 15 kt or more in the METAR (every
	// approach with -Windshear): passing 1,000 ft the headwind grows by about 15 kt, then over
	// 20 s turns into a 25 kt loss, the classic outflow under a storm cell.
	static const bool bForce = FParse::Param(FCommandLine::Get(), TEXT("Windshear"));
	if (bAirborne && Agl < 1100.0 && Agl > 900.0 && St.AltitudeRateFtps < -5.0 && !bShearRolled)
	{
		bShearRolled = true;
		if (bForce || (GustKts >= 15.0 && FMath::FRand() < 0.35))
		{
			ShearClock = 0;
			bWeatherSet = true;   // UpdateWind skips a calm day unless told otherwise
			if (WindKts < 5.0)
			{
				WindFromDeg = St.LocalEulerAngles.Yaw;   // a calm day: the outflow comes straight down the approach
			}
			UE_LOG(LogAircraft, Display, TEXT("Windshear: a microburst ahead at %.0f ft"), Agl);
		}
	}
	if (!bAirborne || Agl > 2000.0)
	{
		bShearRolled = false;
	}
	if (ShearClock >= 0)
	{
		ShearClock += DeltaSeconds;
		// Headwind up, then a growing tailwind, then back to the plain wind after 40 s.
		const double T = ShearClock;
		const double Toward = FMath::Cos(FMath::DegreesToRadians(WindFromDeg - St.LocalEulerAngles.Yaw));
		const double Gain = T < 10.0 ? 15.0 * FMath::Sin(T / 10.0 * PI / 2) : T < 30.0 ? FMath::Lerp(15.0, -25.0, (T - 10.0) / 20.0) : FMath::Lerp(-25.0, 0.0, FMath::Min(1.0, (T - 30.0) / 10.0));
		// ShearKts adds to the wind along where it blows from, so a headwind gain flies against the nose.
		ShearKts = FMath::Abs(Toward) > 0.2 ? Gain / Toward : 0.0;
		ShearKts = FMath::Clamp(ShearKts, -40.0, 40.0);
		if (T > 40.0)
		{
			ShearClock = -1;
			ShearKts = 0;
		}
	}
	// The warning: below 1,500 ft and losing more than 3 kt of headwind a second, for 2 s or more.
	const double Head = WindNowKts * FMath::Cos(FMath::DegreesToRadians(WindFromDeg - St.LocalEulerAngles.Yaw));
	const double Rate = DeltaSeconds > 0 ? (Head - LastHeadwind) / DeltaSeconds : 0.0;
	LastHeadwind = Head;
	HeadwindRate += (Rate - HeadwindRate) * FMath::Min(1.0, DeltaSeconds / 2.0);
	const bool bNow = bAirborne && Agl < 1500.0 && Agl > 50.0 && HeadwindRate < -1.5;
	if (bNow != bWindshear)
	{
		UE_LOG(LogAircraft, Display, TEXT("WINDSHEAR %s at %.0f ft, headwind %.0f kt changing %.1f kt/s"), bNow ? TEXT("warning") : TEXT("cleared"), Agl, Head, HeadwindRate);
		bWindshear = bNow;
	}
}

bool AAircraftPawn::CanFail(int32 F) const
{
	using FS = FAircraftSystems;
	if (F < 0 || F >= FS::FailCount)
	{
		return false;
	}
	const int32 Engines = FDM ? FDM->EngineCommands.Num() : 0;
	switch (F)
	{
	case FS::FailEngL: return Engines >= 1;
	case FS::FailEngR: return Engines >= 2;
	case FS::FailGear: return !GetType().bPiston;   // the Cessna's gear is fixed
	case FS::LeakL: return FDM && FDM->Tanks.Num() >= 1;
	case FS::LeakR: return FDM && FDM->Tanks.Num() >= 2;
	default: return bSystems;
	}
}

void AAircraftPawn::SetFailure(int32 F, bool bOn)
{
	if (!CanFail(F) || Systems.Failed[F] == bOn)
	{
		return;
	}
	Systems.Failed[F] = bOn;
	UE_LOG(LogAircraft, Display, TEXT("Failure: %s %s"), FAircraftSystems::FailureName(F), bOn ? TEXT("on") : TEXT("cleared"));
	if (F == FAircraftSystems::FailGear && !bOn && bGearDisagree)
	{
		bGearDisagree = false;
		FDM->Commands.GearDown = 1.0;
	}
}

bool AAircraftPawn::IsFireWarning() const
{
	using FS = FAircraftSystems;
	return IsFireTest() || Systems.Failed[FS::FireEngL] || Systems.Failed[FS::FireEngR] || Systems.Failed[FS::FireApu];
}

void AAircraftPawn::UpdateFailures(float DeltaSeconds)
{
	using FS = FAircraftSystems;
	FailClock += DeltaSeconds;
	// -DirectTo=PYE -DirectToAt=120 (seconds in), for tests of the FMC's direct-to.
	static FString DirectName = [] { FString V; FParse::Value(FCommandLine::Get(), TEXT("DirectTo="), V); return V; }();
	static const double DirectAt = [] { double V = 60.0; FParse::Value(FCommandLine::Get(), TEXT("DirectToAt="), V); return V; }();
	if (!DirectName.IsEmpty() && FailClock >= DirectAt && AP.bLnav)
	{
		DirectTo(DirectName);
		DirectName.Empty();
	}
	// -Fail=FIRE_ENG_L,GEN_R sets failures -FailAfter= seconds in (default 5), for tests.
	static FString FailList = [] { FString V; FParse::Value(FCommandLine::Get(), TEXT("Fail="), V, false); return V; }();
	static const double FailAfter = [] { double V = 5.0; FParse::Value(FCommandLine::Get(), TEXT("FailAfter="), V); return V; }();
	if (!FailList.IsEmpty() && FailClock >= FailAfter)
	{
		TArray<FString> Names;
		FailList.ParseIntoArray(Names, TEXT(","));
		for (const FString& N : Names)
		{
			const int32 F = FS::FindFailure(N);
			if (F < 0)
			{
				UE_LOG(LogAircraft, Warning, TEXT("Failure: no failure called %s"), *N);
			}
			SetFailure(F, true);
		}
		FailList.Empty();
	}
	// -RandomFailures=MINUTES, or the Failures panel: in flight, one failure on average that often.
	if (RandomFailureMinutes > 0 && !IsOnGround() && !IsPaused())
	{
		if (FMath::FRand() < DeltaSeconds / (RandomFailureMinutes * 60.0))
		{
			TArray<int32> Can;
			for (int32 F = 0; F < FS::FailCount; ++F)
			{
				if (CanFail(F) && !Systems.Failed[F])
				{
					Can.Add(F);
				}
			}
			if (Can.Num())
			{
				SetFailure(Can[FMath::RandRange(0, Can.Num() - 1)], true);
			}
		}
	}
	// Without the 777's systems an engine failure cuts its fuel here.
	if (!bSystems)
	{
		for (int32 E = 0; E < FDM->EngineCommands.Num() && E < 2; ++E)
		{
			const bool bFail = Systems.Failed[FS::FailEngL + E];
			if (bFail != bFailCut[E])
			{
				FDM->EngineCommands[E].CutOff = bFail;
				bFailCut[E] = bFail;
			}
		}
	}
	// A leak loses about 3 t an hour from its wing tank.
	for (int32 T = 0; T < 2; ++T)
	{
		if (Systems.Failed[FS::LeakL + T] && FDM->Tanks.IsValidIndex(T))
		{
			const double Kg = FMath::Max(0.0, GetTankKg(T) - (GetType().MlwKg > 5000 ? 3000.0 : 60.0) * DeltaSeconds / 3600.0);
			FString Out;
			FDM->CommandConsole(FString::Printf(TEXT("propulsion/tank[%d]/contents-lbs"), T), FString::SanitizeFloat(Kg / 0.45359237), Out);
			FDM->Tanks[T].ContentGallons = Kg / 0.45359237 / FMath::Max(FDM->Tanks[T].FuelDensityPoundsPerGallon, 0.1);
			FlowFuelKg = -1;   // not burn
		}
	}
}

void AAircraftPawn::UpdateBrakeTemps(float DeltaSeconds)
{
	// Each main gear's brakes take the energy they absorb (brake pressure times speed) and cool
	// towards the outside air over a few minutes, faster in flight with the gear down. A rejected
	// take-off from high speed takes them past 500 C, where the fuse plugs melt and the tyres
	// deflate, and they stay that way until the aircraft is serviced (a new flight).
	if (GetType().MlwKg < 5000)
	{
		return;
	}
	const double Kts = FDM->AircraftState.GroundSpeedKts;
	const bool bGround = IsOnGround();
	const double Mass = GetType().MlwKg / 60000.0;   // bigger aircraft carry bigger heat packs
	const double Outside = FMath::Max(-40.0, 15.0 - 1.98 * FDM->AircraftState.AltitudeASLFt / 1000.0);
	const double Brakes[2] = { FDM->Commands.LeftBrake, FDM->Commands.RightBrake };
	for (int32 S = 0; S < 2; ++S)
	{
		const double Heat = bGround ? Brakes[S] * Kts * Kts * 0.0066 * FMath::Sqrt(Mass) / FMath::Max(Mass, 0.1) : 0.0;
		const double Tau = bGround ? 900.0 : (FDM->Commands.GearDown > 0.5 ? 400.0 : 1500.0);
		BrakeC[S] += (Heat - (BrakeC[S] - Outside) / Tau) * DeltaSeconds;
		if (BrakeC[S] > 500.0 && !bFusePlug[S])
		{
			bFusePlug[S] = true;
			UE_LOG(LogAircraft, Display, TEXT("Brakes: %s brakes at %.0f C, fuse plugs melted"), S == 0 ? TEXT("left") : TEXT("right"), BrakeC[S]);
		}
	}
}

bool AAircraftPawn::IsOnGround() const
{
	return FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel; });
}

void AAircraftPawn::OnWorldMap()
{
	if (AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		Mode->ToggleWorldMap();
	}
}

void AAircraftPawn::OnReverseToggle()
{
	// The reversers deploy only on the ground with the thrust levers at idle; the throttle keys then
	// set reverse thrust. Stowing them brings the levers back to idle.
	if (!bReverse && IsOnGround() && Throttle <= 0.05)
	{
		bReverse = true;
	}
	else if (bReverse)
	{
		bReverse = false;
		Throttle = 0;
	}
}

void AAircraftPawn::OnSpeedbrakeToggle()
{
	// Moving the lever by hand takes it over from the ground spoilers' automatic stowing.
	FDM->Commands.SpeedBrake = FDM->Commands.SpeedBrake > 0.5 ? 0.0 : 1.0;
	bSpoilersDeployed = false;
}

const TCHAR* AAircraftPawn::AutobrakeName(int32 Level)
{
	static const TCHAR* Names[] = { TEXT("OFF"), TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4"), TEXT("MAX") };
	return Names[FMath::Clamp(Level, 0, 5)];
}

void AAircraftPawn::CentreControls()
{
	Elevator = Aileron = Rudder = 0;
}

void AAircraftPawn::SetVolume(float V)
{
	Volume = FMath::Clamp(V, 0.0f, 2.0f);
}

void AAircraftPawn::NudgeAutopilot(double HeadingDeg, double AltitudeFt, double SpeedKts)
{
	AP.HeadingDeg = FMath::Fmod(AP.HeadingDeg + HeadingDeg + 360.0, 360.0);
	AP.AltitudeFt = FMath::Clamp(AP.AltitudeFt + AltitudeFt, 0.0, 43000.0);
	AP.SpeedKts = FMath::Clamp(AP.SpeedKts + SpeedKts, 120.0, 340.0);
}

void AAircraftPawn::SetRouteText(const FString& Text)
{
	RouteText = Text.TrimStartAndEnd();
	Route = ParseRoute(RouteText);
	ActiveWp = 0;
	AP.bLnav = AP.bVnav = false;
	UE_LOG(LogAircraft, Display, TEXT("Route set from the panel: %s (%d waypoints)"), *RouteText, Route.Num());
}

void AAircraftPawn::UpdateAutobrake(float DeltaSeconds)
{
	// Like the 777's: the autobrake (OFF, 1 to 4, MAX) and the armed speedbrake act when the main
	// gear has been on the ground for 0.3 s after a flight with the thrust levers at idle. The
	// autobrake holds a deceleration of 4, 5, 6 or 7.5 ft/s^2 (MAX brakes fully), stays on to a
	// stop and holds the aircraft there, and lets go when the brakes are pressed or the thrust
	// levers come forward. The spoilers stow below 20 kt or when the thrust levers come forward.
	const FAircraftState& S = FDM->AircraftState;
	const bool bMainsOn = FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel && G.IsBogey && !G.Name.Contains(TEXT("NOSE")); });
	const double Gs = S.GroundSpeedKts;
	if (LastGroundSpeed >= 0 && DeltaSeconds > 0)
	{
		const double Decel = (LastGroundSpeed - Gs) * 1.68781 / DeltaSeconds;   // ft/s^2
		DecelFiltered += (Decel - DecelFiltered) * FMath::Min(1.0, DeltaSeconds / 0.3);
	}
	LastGroundSpeed = Gs;
	// Armed once flying above 30 ft; acts after 0.3 s on the main gear (a bounce above 30 ft arms it again).
	if (!bMainsOn)
	{
		MainsOnTime = 0;
		bLandingArmed |= S.AltitudeAGLFt > 30.0;
	}
	else
	{
		MainsOnTime += DeltaSeconds;
	}
	const bool bIdle = Throttle <= 0.05 || bReverse;
	if (bLandingArmed && MainsOnTime > 0.3)
	{
		bLandingArmed = false;
		if (bIdle && Gs > 40.0 && Autobrake > 0)
		{
			bAutobrakeActive = true;
			AutobrakeHold = 0.3;
			UE_LOG(LogAircraft, Display, TEXT("Autobrake %s on at %.0f kt"), AutobrakeName(Autobrake), Gs);
		}
		if (bIdle && Gs > 40.0 && bSpeedbrakeArmed)
		{
			FDM->Commands.SpeedBrake = 1.0;
			bSpoilersDeployed = true;
			UE_LOG(LogAircraft, Display, TEXT("Ground spoilers up at %.0f kt"), Gs);
		}
	}
	if (bSpoilersDeployed && (Gs < 20.0 || (!bReverse && Throttle > 0.3)))
	{
		FDM->Commands.SpeedBrake = 0.0;
		bSpoilersDeployed = false;
	}
	if (!bAutobrakeActive)
	{
		return;
	}
	// The bogies rock as they settle, so only a climb above 30 ft (as for arming) counts as airborne.
	const TCHAR* Why = bBrakesHeld || bJoyBrakes || FMath::Max(JoyBrakeL, JoyBrakeR) > 0.3 ? TEXT("brakes pressed") : (!bReverse && Throttle > 0.1) ? TEXT("thrust levers forward")
		: S.AltitudeAGLFt > 30.0 ? TEXT("airborne") : Autobrake == 0 ? TEXT("set to OFF") : nullptr;
	if (Why)
	{
		bAutobrakeActive = false;
		UE_LOG(LogAircraft, Display, TEXT("Autobrake off at %.0f kt: %s"), Gs, Why);
		return;
	}
	static const double Target[] = { 0, 4.0, 5.0, 6.0, 7.5, 100.0 };
	if (Autobrake == 5 || Gs < 3.0)
	{
		AutobrakeHold = 1.0;   // MAX, or stopped: hold it
		return;
	}
	const double Err = Target[Autobrake] - DecelFiltered;
	AutobrakeHold = FMath::Clamp(AutobrakeHold + 0.04 * Err * DeltaSeconds, 0.0, 1.0);
}
void AAircraftPawn::OnParkingBrakeToggle() { FDM->Commands.ParkingBrake = FDM->Commands.ParkingBrake > 0.5 ? 0.0 : 1.0; }

void AAircraftPawn::OnPushbackToggle()
{
	// The tug connects only when the aircraft is (nearly) stopped on the ground.
	const bool bOnGround = FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel; });
	if (!bPushback && (!bOnGround || FDM->AircraftState.GroundSpeedKts > 2.0))
	{
		return;
	}
	bPushback = !bPushback;
	PushForceHold = PushRamp = 0;
	if (bPushback)
	{
		FDM->Commands.ParkingBrake = 0;
		Throttle = 0;
	}
	else
	{
		FString Out;
		FDM->CommandConsole(TEXT("external_reactions/pushback/magnitude"), TEXT("0"), Out);
		FDM->Commands.ParkingBrake = 1;
	}
	// The tug itself, under the nose wheel and facing the aircraft, while it is connected.
	if (bPushback && !Tug && Type && !Type->bPiston)
	{
		Tug = AAirportActor::MakeVehicle(this, Mesh, uint8(FlightGse::EKind::Tug), 0.0);
		Tug->SetRelativeLocationAndRotation(FVector(-(Type->NoseGearX() - 3.3) * 100.0, 0.0, 0.0), FRotator(0.0, 180.0, 0.0));
	}
	if (Tug)
	{
		Tug->SetVisibility(bPushback);
	}
	UE_LOG(LogAircraft, Display, TEXT("Pushback tug %s"), bPushback ? TEXT("connected") : TEXT("disconnected, parking brake set"));
}

void AAircraftPawn::UpdatePushback(float DeltaSeconds)
{
	if (!bPushback)
	{
		return;
	}
	// Forward speed along the body, negative going backwards. The tug eases up to 3 kt (1.5 m/s)
	// over 10 s and holds it with up to 40,000 lbf, and it brakes the aircraft too if need be.
	const double U = ReadProperty(TEXT("velocities/u-fps")) * 0.3048;
	PushRamp = FMath::Min(1.0, PushRamp + DeltaSeconds / 10.0);
	const double Err = -1.5 * PushRamp - U;   // negative: not going back fast enough
	PushForceHold = FMath::Clamp(PushForceHold + 4000.0 * Err * DeltaSeconds, -30000.0, 10000.0);
	const double Force = FMath::Clamp(PushForceHold + 15000.0 * Err, -40000.0, 15000.0);
	FString Out;
	FDM->CommandConsole(TEXT("external_reactions/pushback/magnitude"), *FString::Printf(TEXT("%.0f"), Force), Out);
	FDM->Commands.ParkingBrake = 0;
	bBrakesHeld = false;
	Throttle = 0;
}

void AAircraftPawn::OnLandingLightsToggle()
{
	bLandingLights = !bLandingLights;
	if (bSystems)
	{
		// L works the three landing light switches together.
		for (const int32 Sw : { FAircraftSystems::LandingL, FAircraftSystems::LandingN, FAircraftSystems::LandingR })
		{
			if (Systems.On(Sw) != bLandingLights)
			{
				Systems.Step(Sw, 1);
			}
		}
	}
}

void AAircraftPawn::UpdateSystems(float DeltaSeconds)
{
	// Ground power stays plugged in until the tug connects or the aircraft rolls.
	if (bGroundPower && (bPushback || FDM->AircraftState.GroundSpeedKts > 1.0))
	{
		bGroundPower = false;
	}
	FAircraftSystems::FInputs In;
	for (int32 E = 0; E < 2; ++E)
	{
		In.N2[E] = FDM->EngineStates.IsValidIndex(E) ? FDM->EngineStates[E].N2 : 0.0;
		In.bRunning[E] = FDM->EngineStates.IsValidIndex(E) && FDM->EngineStates[E].Running;
	}
	In.bExtAvailable = bGroundPower;
	In.AltitudeFt = FDM->AircraftState.AltitudeASLFt;
	In.IasKts = FDM->AircraftState.CalibratedAirSpeedKts;
	In.bAirborne = !IsOnGround();
	for (int32 K = 0; K < 3; ++K)
	{
		In.FuelKg[K] = GetTankKg(K);
	}
	// -FlightTestColdStart: a crew's cold and dark start, with the state logged every 5 s.
	static const bool bColdTest = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestColdStart"));
	if (bColdTest)
	{
		using FS = FAircraftSystems;
		struct FStep { double At; int32 Sw; };
		static const FStep Steps[] = {
			{ 2, FS::Battery }, { 3, FS::ExtPwrPri }, { 5, FS::Apu }, { 5, FS::Apu },
			{ 52, FS::ApuGen }, { 52, FS::ApuBleed }, { 53, FS::FwdPumpL }, { 53, FS::AftPumpL }, { 53, FS::FwdPumpR }, { 53, FS::AftPumpR },
			{ 54, FS::Beacon }, { 54, FS::Nav }, { 54, FS::ElecPumpC1 }, { 54, FS::ElecPumpC2 }, { 54, FS::DemandL }, { 54, FS::DemandR },
			{ 54, FS::AirDemandC1 }, { 54, FS::AirDemandC2 }, { 54, FS::EngPumpL }, { 54, FS::EngPumpR }, { 54, FS::PackL }, { 54, FS::PackR }, { 55, FS::StartR }, { 66, FS::FuelCtlR }, { 100, FS::StartL }, { 111, FS::FuelCtlL } };
		static int32 Next = 0;
		static double Clock = 0, LastLog = 0;
		Clock += DeltaSeconds;
		while (Next < UE_ARRAY_COUNT(Steps) && Clock >= Steps[Next].At)
		{
			Systems.Step(Steps[Next].Sw, 1);
			UE_LOG(LogTemp, Log, TEXT("ColdStart: %.0f s  %s -> %s"), Clock, *FString::FromInt(Steps[Next].Sw),
				FS::Positions(Steps[Next].Sw)[Systems.Get(Steps[Next].Sw)]);
			++Next;
		}
		if (Clock - LastLog >= 5.0)
		{
			LastLog = Clock;
			FString Msgs;
			for (const TPair<FString, bool>& M : Systems.Messages)
			{
				Msgs += (M.Value ? TEXT(" [") : TEXT(" (")) + M.Key + (M.Value ? TEXT("]") : TEXT(")"));
			}
			UE_LOG(LogTemp, Log, TEXT("ColdStart: %.0f s  DC %d AC %d APU %.0f%%  N2 %.1f/%.1f run %d/%d starter %d/%d cutoff %d/%d |%s"), Clock, Systems.bDc, Systems.bAc, Systems.ApuN,
				In.N2[0], In.N2[1], In.bRunning[0], In.bRunning[1], Systems.bStarter[0], Systems.bStarter[1], Systems.bCutoff[0], Systems.bCutoff[1], *Msgs);
		}
	}
	In.bRatSwitch = Cockpit && Cockpit->GetPosition(TEXT("RAM AIR TURBINE")) == 1;
	FillCockpitSystemsInputs(In);
	Systems.Tick(DeltaSeconds, In);
	if (bFlightTest)
	{
		// Every 10 s in a test: hydraulics, packs, the cabin and the alert list.
		static double SysClock = 0, SysLast = -10;
		SysClock += DeltaSeconds;
		if (SysClock - SysLast >= 10.0 * FMath::Max(1.0, SimRate / 4.0))
		{
			const FRotator Att = GetActorRotation();
			UE_LOG(LogTemp, Log, TEXT("Flight: %.0f s x%g  ias %.0f kt  pitch %+.1f  roll %+.1f  vs %+.0f fpm  fuel %.0f kg (L %.0f C %.0f R %.0f)  ff %.0f kg/h  gross %.0f kg  pax %.0f"), SysClock, SimRate,
				FDM->AircraftState.CalibratedAirSpeedKts, Att.Pitch, Att.Roll, FDM->AircraftState.AltitudeRateFtps * 60.0,
				GetFuelKg(), GetTankKg(0), GetTankKg(2), GetTankKg(1), FuelFlowKgH, GrossKg, AboardPax);
			SysLast = SysClock;
			FString Msgs;
			for (const TPair<FString, bool>& M : Systems.Messages)
			{
				Msgs += (M.Value ? TEXT(" [") : TEXT(" (")) + M.Key + (M.Value ? TEXT("]") : TEXT(")"));
			}
			UE_LOG(LogTemp, Log, TEXT("SysState: %.0f s  alt %.0f ft  hyd %.0f/%.0f/%.0f  ctl %.2f flaps %d gearup %d ap %d  packs %d%d  cabin %.0f ft %+.0f fpm |%s"), SysClock,
				In.AltitudeFt, Systems.HydPsi[0], Systems.HydPsi[1], Systems.HydPsi[2], Systems.ControlPower, Systems.bFlapsWork, Systems.bGearUpWorks, Systems.bAutoflight,
				Systems.bPack[0], Systems.bPack[1], Systems.CabinAltFt, Systems.CabinRateFpm, *Msgs);
		}
	}
	for (int32 E = 0; E < FDM->EngineCommands.Num() && E < 2; ++E)
	{
		FEngineCommand& C = FDM->EngineCommands[E];
		// JSBSim sets an engine running itself once it lights, so pass its own state back. Fuel
		// waits for 20% N2 while the starter turns the engine, since JSBSim only motors a
		// starting engine with its fuel cut off.
		C.Running = In.bRunning[E];
		C.Starter = Systems.bStarter[E];
		C.CutOff = Systems.bCutoff[E] || (!In.bRunning[E] && In.N2[E] < 20.0) || Systems.Failed[FAircraftSystems::FailEngL + E];
		C.Ignition = C.CutOff ? 0 : 1;
	}
	bLandingLights = Systems.On(FAircraftSystems::LandingL) || Systems.On(FAircraftSystems::LandingN) || Systems.On(FAircraftSystems::LandingR);
}

double AAircraftPawn::GetMinManoeuvreKts() const
{
	// The approach speed is for the landing weight with full flaps. Speed for the same lift goes with
	// the square root of the weight, and clean wings need about 40% more than full flaps.
	const FAircraftType& T = GetType();
	if (T.MlwKg < 5000 || GrossKg <= 0)
	{
		return 0.0;
	}
	const double FlapShare = FlapDetentsDeg.Num() > 1 ? GetFlapLeverDeg() / FMath::Max(1.0, FlapDetentsDeg.Last()) : 0.0;
	return T.ApproachKts * FMath::Sqrt(GrossKg / T.MlwKg) * FMath::Lerp(1.4, 1.0, FMath::Clamp(FlapShare, 0.0, 1.0));
}

double AAircraftPawn::GetTankKg(int32 Tank) const
{
	if (!FDM || !FDM->Tanks.IsValidIndex(Tank))
	{
		return 0.0;
	}
	const FTank& T = FDM->Tanks[Tank];
	return T.ContentGallons * T.FuelDensityPoundsPerGallon * 0.45359237;
}

double AAircraftPawn::GetFuelKg() const
{
	double Kg = 0;
	for (int32 K = 0; FDM && K < FDM->Tanks.Num(); ++K)
	{
		Kg += GetTankKg(K);
	}
	return Kg;
}

double AAircraftPawn::GetFuelCapacityKg() const
{
	double Kg = 0;
	for (int32 K = 0; FDM && K < FDM->Tanks.Num(); ++K)
	{
		Kg += FDM->Tanks[K].CapacityGallons * FDM->Tanks[K].FuelDensityPoundsPerGallon * 0.45359237;
	}
	return Kg;
}

void AAircraftPawn::SetFuelKg(double Kg)
{
	// The wing tanks fill first, evenly, and the rest goes in the centre tank (the airlines' order),
	// so the centre tank is the first to run dry in flight too.
	Kg = FMath::Clamp(Kg, 0.0, GetFuelCapacityKg());
	const int32 N = FDM->Tanks.Num();
	auto CapKg = [&](int32 K) { return FDM->Tanks[K].CapacityGallons * FDM->Tanks[K].FuelDensityPoundsPerGallon * 0.45359237; };
	TArray<double> Put;
	Put.Init(0.0, N);
	const int32 Wings = FMath::Min(N, 2);
	double Left = Kg;
	if (Wings > 0)
	{
		double WingCap = 0;
		for (int32 K = 0; K < Wings; ++K)
		{
			WingCap += CapKg(K);
		}
		const double InWings = FMath::Min(Left, WingCap);
		for (int32 K = 0; K < Wings; ++K)
		{
			Put[K] = InWings * CapKg(K) / FMath::Max(WingCap, 1.0);
		}
		Left -= InWings;
	}
	for (int32 K = Wings; K < N && Left > 0; ++K)
	{
		Put[K] = FMath::Min(Left, CapKg(K));
		Left -= Put[K];
	}
	for (int32 K = 0; K < N; ++K)
	{
		FString Out;
		FDM->CommandConsole(FString::Printf(TEXT("propulsion/tank[%d]/contents-lbs"), K), FString::SanitizeFloat(Put[K] / 0.45359237), Out);
		// The pawn reads the tanks back from FDM->Tanks, which JSBSim only refreshes as it steps.
		const_cast<FTank&>(FDM->Tanks[K]).ContentGallons = Put[K] / 0.45359237 / FMath::Max(FDM->Tanks[K].FuelDensityPoundsPerGallon, 0.1);
	}
}

void AAircraftPawn::ApplyPayload()
{
	const FAircraftType& T = GetType();
	auto SetMass = [&](int32 Index, double Kg)
	{
		FString Out;
		FDM->CommandConsole(FString::Printf(TEXT("inertia/pointmass-weight-lbs[%d]"), Index), FString::SanitizeFloat(Kg / 0.45359237), Out);
	};
	const double PaxKg = AboardPax * T.PaxKg;
	for (const FVector2D& St : T.PaxStations)
	{
		SetMass(int32(St.X), PaxKg * St.Y);
	}
	for (const FVector2D& St : T.CargoStations)
	{
		SetMass(int32(St.X), AboardCargoKg * St.Y);
	}
}

void AAircraftPawn::SetLoadPlan(int32 Pax, double CargoKg, double FuelKg)
{
	const FAircraftType& T = GetType();
	if (Pax >= 0)
	{
		PlanPax = FMath::Clamp(Pax, 0, T.Seats);
	}
	if (CargoKg >= 0)
	{
		PlanCargoKg = FMath::Clamp(CargoKg, 0.0, T.MaxCargoKg);
	}
	if (FuelKg >= 0)
	{
		PlanFuelKg = FMath::Clamp(FuelKg, 0.0, GetFuelCapacityKg());
		bFuelling = true;
	}
}

double AAircraftPawn::PlanTripFuelKg(double DistanceNm) const
{
	const FAircraftType& T = GetType();
	if (T.CruiseTasKts <= 0)
	{
		return GetFuelKg();
	}
	const double Trip = DistanceNm / T.CruiseTasKts * T.CruiseBurnKgH;
	return FMath::Min(GetFuelCapacityKg(), Trip * 1.05 + 0.75 * T.CruiseBurnKgH + FMath::Min(300.0, 0.1 * T.CruiseBurnKgH));
}

double AAircraftPawn::RouteRemainingNm() const
{
	auto Nm = [](double La0, double Lo0, double La1, double Lo1)
	{
		const double P0 = FMath::DegreesToRadians(La0), P1 = FMath::DegreesToRadians(La1);
		const double Dp = P1 - P0, Dl = FMath::DegreesToRadians(Lo1 - Lo0);
		const double A = FMath::Square(FMath::Sin(Dp / 2)) + FMath::Cos(P0) * FMath::Cos(P1) * FMath::Square(FMath::Sin(Dl / 2));
		return 2.0 * 3440.065 * FMath::Asin(FMath::Min(1.0, FMath::Sqrt(A)));
	};
	double Lat = FDM->AircraftState.Latitude, Lon = FDM->AircraftState.Longitude, D = 0;
	for (int32 K = FMath::Max(0, ActiveWp); K < Route.Num(); ++K)
	{
		D += Nm(Lat, Lon, Route[K].Lat, Route[K].Lon);
		Lat = Route[K].Lat;
		Lon = Route[K].Lon;
	}
	return D;
}

void AAircraftPawn::DropToRealTime(const TCHAR* Why)
{
	if (SimRate <= 4.0 || bFlightTest)
	{
		return;
	}
	SimRate = 1.0;
	ApplySimRate();
	RealTimeReason = Why;
	RealTimeDropTime = GetWorld()->GetRealTimeSeconds();
	const FAircraftState& St = FDM->AircraftState;
	UE_LOG(LogAircraft, Display, TEXT("Back to 1x: %s at %.0f ft, %.0f kt, vs %+.0f fpm, AP %d, alt sel %.0f"), Why, St.AltitudeASLFt, St.CalibratedAirSpeedKts,
		St.AltitudeRateFtps * 60.0, AP.bOn, AP.AltitudeFt);
}

void AAircraftPawn::WatchFastTime()
{
	const bool bAirborne = !IsOnGround();
	const FAircraftState& St = FDM->AircraftState;
	if (bWatchApWas && !AP.bOn && bAirborne)
	{
		DropToRealTime(TEXT("AUTOPILOT OFF"));
	}
	bWatchApWas = AP.bOn;
	for (int32 E = 0; E < FMath::Min(2, FDM->EngineStates.Num()); ++E)
	{
		const bool bRun = FDM->EngineStates[E].Running;
		if (bWatchRunWas[E] && !bRun && bAirborne)
		{
			DropToRealTime(E == 0 ? TEXT("ENGINE 1 STOPPED") : TEXT("ENGINE 2 STOPPED"));
		}
		bWatchRunWas[E] = bRun;
	}
	bool bFuel = false;
	if (bSystems)
	{
		for (const TPair<FString, bool>& M : Systems.Messages)
		{
			bFuel |= M.Key.StartsWith(TEXT("FUEL LOW")) || M.Key.StartsWith(TEXT("FUEL IMBALANCE")) || (bCtrPumpAutoDone && M.Key.StartsWith(TEXT("FUEL IN CENTER")));
		}
	}
	// A fuel caution stops fast time when it appears, and again every 2 real minutes while it stays
	// and the sim is sped back up, so it can't be left behind at 100x.
	const double RealNow = GetWorld()->GetRealTimeSeconds();
	if (bFuel && !bWatchFuelWas)
	{
		TArray<FString> Keys;
		for (const TPair<FString, bool>& M : Systems.Messages)
		{
			Keys.Add(M.Key);
		}
		UE_LOG(LogAircraft, Log, TEXT("Fuel caution: %s"), *FString::Join(Keys, TEXT(", ")));
	}
	if (bFuel && bAirborne && SimRate > 4.0 && (!bWatchFuelWas || RealNow - FuelDropReal > 120.0))
	{
		FuelDropReal = RealNow;
		DropToRealTime(TEXT("FUEL - check the fuel page and pumps"));
	}
	bWatchFuelWas = bFuel;
	if (bAirborne && AP.bOn && !AP.bApproach)
	{
		// Moving away from the selected altitude, more than 500 ft off it and faster than 500 fpm.
		const double AltFt = GetIndicatedAltFt();
		const double Off = AltFt - AP.AltitudeFt, Vs = St.AltitudeRateFtps * 60.0;
		if (FMath::Abs(Off) > 500.0 && Off * Vs > 0.0 && FMath::Abs(Vs) > 500.0)
		{
			DropToRealTime(TEXT("ALTITUDE"));
		}
	}
	if (bAirborne && !AP.bApproach && FlapDetent == 0 && St.AltitudeAGLFt < 2500.0 && St.AltitudeRateFtps * 60.0 < -500.0)
	{
		DropToRealTime(TEXT("LOW"));
	}
}

void AAircraftPawn::CentrePumpsOnIfFuelled()
{
	// Ready to fly (not a cold and dark start, where the crew does it) with fuel in the centre tank:
	// its pumps on, as the checklist has them. Without them the centre fuel never reaches the engines.
	if (bSystems && !bColdDarkStart && GetTankKg(2) > 1000.0)
	{
		for (const int32 Sw : { int32(FAircraftSystems::CtrPumpL), int32(FAircraftSystems::CtrPumpR) })
		{
			Systems.Step(Sw, 1 - Systems.Get(Sw));
		}
		UE_LOG(LogAircraft, Display, TEXT("Centre fuel pumps on for %.0f kg in the centre tank"), GetTankKg(2));
	}
}

float AAircraftPawn::GetDisplayBrightness() const
{
	return Cockpit ? Cockpit->GetLightLevel(ECockpitLight::Displays) : 0.6f;
}

void AAircraftPawn::SetDisplayBrightness(float Level)
{
	if (Cockpit)
	{
		Cockpit->SetLightLevel(ECockpitLight::Displays, Level);
	}
}

void AAircraftPawn::LoadInstantly()
{
	if (!IsOnGround())
	{
		return;
	}
	AboardPax = PlanPax;
	AboardCargoKg = PlanCargoKg;
	ApplyPayload();
	if (bFuelling)
	{
		SetFuelKg(PlanFuelKg);
		bFuelling = false;
		FlowFuelKg = -1;
		CentrePumpsOnIfFuelled();
	}
	UE_LOG(LogAircraft, Display, TEXT("Load: done at once, %.0f passengers, %.0f kg cargo, %.0f kg fuel"), AboardPax, AboardCargoKg, GetFuelKg());
}

bool AAircraftPawn::CanCallGroundServices() const
{
	return IsOnGround() && FDM->AircraftState.GroundSpeedKts < 1.0 && !bPushback;
}

bool AAircraftPawn::IsBridgeDocked(int32 Door) const
{
	const AAirportActor* Ap = ServiceAirport.Get();
	return Ap && ServiceStand >= 0 && Ap->BridgeDocked(ServiceStand, Door);
}

uint32 AAircraftPawn::GetGroundServices() const
{
	const AAirportActor* Ap = ServiceAirport.Get();
	const uint32 Mask = Ap ? Ap->GetServed(ServiceStand) : 0;
	return Mask | (bGroundPower ? AAirportActor::SvcPower : 0);
}

void AAircraftPawn::SetGroundService(uint32 Items, bool bOn)
{
	if (bOn && !CanCallGroundServices())
	{
		return;
	}
	if (Items & AAirportActor::SvcPower)
	{
		bGroundPower = bOn;
	}
	if (AAirportActor* Ap = ServiceAirport.Get())
	{
		Ap->ServeItems(ServiceStand, GetType(), Items, bOn);
	}
	UE_LOG(LogAircraft, Display, TEXT("Ground services: %s %d, now %d"), bOn ? TEXT("called") : TEXT("sent away"), Items, GetGroundServices());
}

FString AAircraftPawn::GetServiceStandName() const
{
	const AAirportActor* Ap = ServiceAirport.Get();
	if (!Ap)
	{
		return FString();
	}
	const FString Ref = Ap->StandName(ServiceStand);
	return FString::Printf(TEXT("%s stand %s"), *Ap->GetIcao(), Ref.IsEmpty() ? *FString::FromInt(ServiceStand + 1) : *Ref);
}

bool AAircraftPawn::ServiceStandHasBridges() const
{
	const AAirportActor* Ap = ServiceAirport.Get();
	return Ap && Ap->StandHasBridges(ServiceStand);
}

void AAircraftPawn::OnWorldRecentred(const FTransform& Move)
{
	auto Pos = [&Move](FVector& P) { if (!P.IsZero()) { P = Move.TransformPosition(P); } };
	if (Approach.bValid)
	{
		Approach.Threshold = Move.TransformPosition(Approach.Threshold);
		Approach.Along = Move.TransformVectorNoScale(Approach.Along);
		Approach.Up = Move.TransformVectorNoScale(Approach.Up);
	}
	Pos(PushStart);
	Pos(TestStart);
	Pos(ShotCamOrigin);
	// JSBSim places the aircraft from its own position next tick; this keeps this frame right too.
	SetActorTransform(GetActorTransform() * Move, false, nullptr, ETeleportType::TeleportPhysics);
}

void AAircraftPawn::UpdateLoad(float DeltaSeconds)
{
	const FAircraftType& T = GetType();
	if (!bLoadApplied)
	{
		// The start: the plan from the command line (or the type's usual load), aboard at once.
		bLoadApplied = true;
		int32 Pax = T.DefaultPax;
		double Cargo = T.DefaultCargoKg, Fuel = -1;
		FParse::Value(FCommandLine::Get(), TEXT("Pax="), Pax);
		FParse::Value(FCommandLine::Get(), TEXT("CargoKg="), Cargo);
		FParse::Value(FCommandLine::Get(), TEXT("FuelKg="), Fuel);
		SetLoadPlan(Pax, Cargo, Fuel);
		if (PlanFuelKg < 0)
		{
			PlanFuelKg = GetFuelKg();
		}
		AboardPax = PlanPax;
		AboardCargoKg = PlanCargoKg;
		ApplyPayload();
		SetFuelKg(PlanFuelKg);
		bFuelling = false;
		if (FParse::Param(FCommandLine::Get(), TEXT("Board")))
		{
			// -Board: the cabin and holds start empty with a tenth of the fuel, and the load comes
			// aboard on the ground like a turnaround.
			AboardPax = 0;
			AboardCargoKg = 0;
			ApplyPayload();
			SetFuelKg(0.1 * PlanFuelKg);
			bFuelling = true;
		}
		// -Tanks=L,C,R (kg): each tank set directly, for tests of the feed. -CtrPumpsOff leaves the
		// centre pumps off, as a crew that forgot them would.
		FString TanksArg;
		if (FParse::Value(FCommandLine::Get(), TEXT("Tanks="), TanksArg, false))
		{
			TArray<FString> V;
			TanksArg.ParseIntoArray(V, TEXT(","));
			const int32 Order[] = { 0, 2, 1 };
			for (int32 K = 0; K < V.Num() && K < 3; ++K)
			{
				const int32 Tk = Order[K];
				if (FDM->Tanks.IsValidIndex(Tk))
				{
					const double Kg = FCString::Atod(*V[K]);
					FString Out;
					FDM->CommandConsole(FString::Printf(TEXT("propulsion/tank[%d]/contents-lbs"), Tk), FString::SanitizeFloat(Kg / 0.45359237), Out);
					const_cast<FTank&>(FDM->Tanks[Tk]).ContentGallons = Kg / 0.45359237 / FMath::Max(FDM->Tanks[Tk].FuelDensityPoundsPerGallon, 0.1);
				}
			}
			PlanFuelKg = GetFuelKg();
			UE_LOG(LogAircraft, Display, TEXT("Tanks set: L %.0f C %.0f R %.0f kg"), GetTankKg(0), GetTankKg(2), GetTankKg(1));
		}
		if (!FParse::Param(FCommandLine::Get(), TEXT("CtrPumpsOff")))
		{
			CentrePumpsOnIfFuelled();
		}
		UE_LOG(LogAircraft, Display, TEXT("Load: %d passengers, %.0f kg cargo, %.0f kg fuel"), PlanPax, PlanCargoKg, PlanFuelKg);
	}
	// Boarding and fuelling, while stopped on the ground.
	const bool bLoadStop = IsOnGround() && FDM->AircraftState.GroundSpeedKts < 1.0;
	const bool bWasLoading = bLoading;
	LoadClock += DeltaSeconds;
	bLoading = false;
	// The stand the aircraft is parked on, looked for once a second while stopped. Moving off it
	// (taxiing or the tug) sends everything away at once.
	if (bLoadStop && !bPushback)
	{
		ServiceLookClock -= DeltaSeconds;
		if (ServiceLookClock <= 0.0)
		{
			ServiceLookClock = 1.0;
			const AFlightSimGameMode* GM = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
			int32 Stand = -1;
			AAirportActor* Ap = GM ? GM->StandUnder(GetActorLocation(), GetActorForwardVector(), Stand) : nullptr;
			if (Ap != ServiceAirport.Get() || Stand != ServiceStand)
			{
				ServiceAirport = Ap;
				ServiceStand = Stand;
				if (Ap)
				{
					UE_LOG(LogAircraft, Display, TEXT("Ground services: parked on %s, services %d"), *GetServiceStandName(), Ap->GetServed(Stand));
				}
			}
		}
	}
	else if (AAirportActor* Ap = ServiceAirport.Get(); Ap && (bPushback || FDM->AircraftState.GroundSpeedKts > 2.0 || !IsOnGround()))
	{
		Ap->ServeItems(ServiceStand, T, AAirportActor::SvcAll, false, true);
		ServiceAirport = nullptr;
		ServiceStand = -1;
	}
	// -SvcTest (flight tests): everything sent away at 5 s, the bridge called at 10 s, the load
	// finished at once at 60 s, with what is aboard logged along the way.
	static const bool bSvcTest = FParse::Param(FCommandLine::Get(), TEXT("SvcTest"));
	if (bSvcTest)
	{
		const double Was = SvcTestClock;
		SvcTestClock += DeltaSeconds;
		auto Passed = [&](double At) { return Was < At && SvcTestClock >= At; };
		if (Passed(5.0)) { SetGroundService(AAirportActor::SvcAll, false); }
		if (Passed(10.0)) { SetGroundService(AAirportActor::SvcBridge, true); }
		if (Passed(20.0) || Passed(40.0) || Passed(59.0) || Passed(61.0))
		{
			UE_LOG(LogAircraft, Display, TEXT("SvcTest %.0f s: stand '%s', services %d, aboard %.0f pax, %.0f kg cargo, %.0f kg fuel"),
				SvcTestClock, *GetServiceStandName(), GetGroundServices(), AboardPax, AboardCargoKg, GetFuelKg());
		}
		if (Passed(60.0)) { LoadInstantly(); }
	}
	const uint32 Svc = GetGroundServices();
	const bool bAtStand = ServiceAirport.IsValid();
	if (bLoadStop)
	{
		const double Pax0 = AboardPax, Cargo0 = AboardCargoKg;
		// At a stand the doors need the bridge (or stairs), the holds the loaders and the tanks the truck.
		if (!bAtStand || (Svc & AAirportActor::SvcBridge))
		{
			AboardPax = FMath::FInterpConstantTo(AboardPax, double(PlanPax), double(DeltaSeconds), 20.0 / 60.0);
		}
		if (!bAtStand || (Svc & AAirportActor::SvcBaggage))
		{
			AboardCargoKg = FMath::FInterpConstantTo(AboardCargoKg, PlanCargoKg, double(DeltaSeconds), 1500.0 / 60.0);
		}
		if (AboardPax != Pax0 || AboardCargoKg != Cargo0)
		{
			ApplyPayload();
			bLoading = true;
		}
		if (bFuelling && (!bAtStand || (Svc & AAirportActor::SvcFuel)))
		{
			const double Now = GetFuelKg();
			const double Rate = FMath::Max(1000.0, T.CruiseBurnKgH / 6.0) / 60.0;   // 1 t a minute for an airliner
			const double Next = FMath::FInterpConstantTo(Now, PlanFuelKg, double(DeltaSeconds), FMath::Min(Rate, FMath::Max(0.2, GetFuelCapacityKg() / 600.0)));
			SetFuelKg(Next);
			bFuelling = FMath::Abs(Next - PlanFuelKg) > 0.5;
			if (!bFuelling)
			{
				CentrePumpsOnIfFuelled();
			}
			bLoading = true;
			FlowFuelKg = -1;   // the truck's fuel isn't burn
		}
	}
	if (bWasLoading && !bLoading)
	{
		UE_LOG(LogAircraft, Display, TEXT("Load: aboard after %.0f s, %.0f passengers, %.0f kg cargo, %.0f kg fuel, gross %.0f kg"),
			LoadClock, AboardPax, AboardCargoKg, GetFuelKg(), ReadProperty(TEXT("inertia/weight-lbs")) * 0.45359237);
	}
	// Crossfeed: with a crossfeed valve open and pumps running, the engines draw from both wings,
	// which keeps the wing tanks level (and feeds an engine whose own wing tank has run dry).
	if (bSystems && FDM->Tanks.Num() >= 2 && Systems.bAc && (Systems.On(FAircraftSystems::XfeedFwd) || Systems.On(FAircraftSystems::XfeedAft)))
	{
		const double L = GetTankKg(0), R = GetTankKg(1);
		const double Move = FMath::Min(FMath::Abs(L - R) * 0.5, 4.0 * DeltaSeconds);
		if (Move > 0.01)
		{
			const int32 From = L > R ? 0 : 1, To = 1 - From;
			FString Out;
			FDM->CommandConsole(FString::Printf(TEXT("propulsion/tank[%d]/contents-lbs"), From), FString::SanitizeFloat((GetTankKg(From) - Move) / 0.45359237), Out);
			FDM->CommandConsole(FString::Printf(TEXT("propulsion/tank[%d]/contents-lbs"), To), FString::SanitizeFloat((GetTankKg(To) + Move) / 0.45359237), Out);
			for (const int32 K : { From, To })
			{
				FDM->Tanks[K].ContentGallons += (K == From ? -Move : Move) / 0.45359237 / FMath::Max(FDM->Tanks[K].FuelDensityPoundsPerGallon, 0.1);
			}
		}
	}
	// Fuel flow from the tanks' fall over 4 s of flight, and the gross weight twice a second.
	FlowClock += DeltaSeconds;
	if (FlowClock >= 4.0)
	{
		const double Now = GetFuelKg();
		if (FlowFuelKg >= 0)
		{
			const double Flow = FMath::Max(0.0, (FlowFuelKg - Now) / FlowClock * 3600.0);
			FuelFlowKgH = FuelFlowKgH <= 0 ? Flow : FMath::Lerp(FuelFlowKgH, Flow, 0.5);
		}
		FlowFuelKg = Now;
		FlowClock = 0;
	}
	GrossClock += DeltaSeconds;
	if (GrossClock >= 0.5 || GrossKg <= 0)
	{
		GrossClock = 0;
		GrossKg = ReadProperty(TEXT("inertia/weight-lbs")) * 0.45359237;
	}
	WatchFastTime();
	// -Shots=N: a screenshot every N real seconds outside the flight tests (a managed flight, say).
	static const double ShotEvery = [] { double V = 0; FParse::Value(FCommandLine::Get(), TEXT("Shots="), V); return V; }();
	static double NextFreeShot = 5.0;
	if (ShotEvery > 0 && GetWorld()->GetRealTimeSeconds() >= NextFreeShot)
	{
		NextFreeShot = GetWorld()->GetRealTimeSeconds() + ShotEvery;
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Shot_%04d.png"), int32(GetWorld()->GetRealTimeSeconds())), true, false);
	}
	// A state line every 10 minutes of flight, so a long flight at a raised rate leaves a record.
	StateClock += DeltaSeconds;
	if (StateClock >= 600.0 && !IsOnGround())
	{
		StateClock = 0;
		const FAircraftState& St = FDM->AircraftState;
		UE_LOG(LogAircraft, Display, TEXT("State: %.0f ft  %.0f kt IAS  M%.2f  vs %+.0f  pitch %+.1f  N1 %.0f/%.0f  run %d/%d  fuel %.0f kg (L %.0f C %.0f R %.0f)  ff %.0f  gross %.0f  AP %d AT %d LNAV %d VNAV %d APP %d GS %d  alt sel %.0f spd sel %.0f  AC %d  x%g"),
			St.AltitudeASLFt, St.CalibratedAirSpeedKts, ReadProperty(TEXT("velocities/mach")), St.AltitudeRateFtps * 60.0, St.LocalEulerAngles.Pitch,
			GetEngineN1(0), GetEngineN1(1), FDM->EngineStates.IsValidIndex(0) && FDM->EngineStates[0].Running, FDM->EngineStates.IsValidIndex(1) && FDM->EngineStates[1].Running,
			GetFuelKg(), GetTankKg(0), GetTankKg(2), GetTankKg(1), FuelFlowKgH, GrossKg,
			AP.bOn, AP.bAutoThrottle, AP.bLnav, AP.bVnav, AP.bApproach, AP.bGlideslope, AP.AltitudeFt, AP.SpeedKts, !bSystems || Systems.bAc, SimRate);
	}
	// With three tanks the centre feeds first while it has fuel (and, on the 777, while a centre pump
	// runs); JSBSim burns from the lowest priority number that has fuel.
	if (FDM->Tanks.Num() >= 3)
	{
		bool bCentre = GetTankKg(2) > 20.0;
		bCtrPumpAutoDone &= !IsOnGround();
		if (bSystems && !bCtrPumpAutoDone && !IsOnGround() && GetTankKg(2) > 500.0
			&& !Systems.On(FAircraftSystems::CtrPumpL) && !Systems.On(FAircraftSystems::CtrPumpR))
		{
			// Airborne with centre fuel and both its pumps off (the JFK to Delhi crash, where the wing
			// tanks ran dry with the centre full): switch them on, once a flight, so the centre fuel
			// isn't stranded. Switched off again by hand, they stay off.
			for (const int32 Sw : { int32(FAircraftSystems::CtrPumpL), int32(FAircraftSystems::CtrPumpR) })
			{
				Systems.Step(Sw, 1 - Systems.Get(Sw));
			}
			UE_LOG(LogAircraft, Display, TEXT("Centre fuel pumps switched on: main tanks %.0f/%.0f kg, centre %.0f kg"), GetTankKg(0), GetTankKg(1), GetTankKg(2));
		}
		bCtrPumpAutoDone |= !IsOnGround();
		if (bSystems)
		{
			bCentre &= Systems.bAc && ((Systems.On(FAircraftSystems::CtrPumpL) && Systems.On(FAircraftSystems::CbCtrPumpL)) ||
				(Systems.On(FAircraftSystems::CtrPumpR) && Systems.On(FAircraftSystems::CbCtrPumpR)));
		}
		const int32 Want = bCentre ? 1 : 0;
		if (Want != CentrePriority)
		{
			CentrePriority = Want;
			FString Out;
			FDM->CommandConsole(TEXT("propulsion/tank[2]/priority"), FString::FromInt(bCentre ? 1 : 0), Out);
			for (int32 K = 0; K < 2; ++K)
			{
				FDM->CommandConsole(FString::Printf(TEXT("propulsion/tank[%d]/priority"), K), FString::FromInt(bCentre ? 2 : 1), Out);
			}
		}
	}
}

void AAircraftPawn::SetLightBrightness(double Brightness)
{
	LightBrightness = Brightness;
	// 0 by day, 1 at night, on the same scale as the airport lights.
	const double Night = FMath::Clamp((400.0 - Brightness) / (400.0 - 2.5), 0.0, 1.0);
	if (WindowMaterial)
	{
		WindowMaterial->SetScalarParameterValue(TEXT("Brightness"), float(0.12 * Night));
	}
	// Not from a cabin seat: there the boxes beside the camera show edge on as tall dark slabs.
	Windows->SetVisibility(Night > 0.3 && PaxView == 0);
	// More bloom at night, so the lights glow and bleed a little into the dark around them.
	for (UCameraComponent* Camera : { ChaseCamera.Get(), NoseCamera.Get(), TowerCamera.Get(), PaxCamera.Get() })
	{
		Camera->PostProcessSettings.bOverride_BloomIntensity = true;
		Camera->PostProcessSettings.BloomIntensity = float(FMath::Lerp(0.675, 2.0, Night));
	}
	for (int32 K = 0; K < ExtLightMaterials.Num(); ++K)
	{
		// By day they have to outshine sunlit ground, or they show as black balls.
		ExtLightMaterials[K]->SetScalarParameterValue(TEXT("Brightness"), float(Brightness * FMath::Lerp(40.0, 1.0, Night) * (K >= StrobeLeft && K <= StrobeTail ? 4.0 : 1.0)));
	}
}

void AAircraftPawn::UpdateLights(float DeltaSeconds)
{
	// They grow with distance to keep their size on screen. The tower's narrow view needs less.
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (Viewer && Viewer->PlayerCameraManager)
	{
		const float Zoom = FMath::Tan(FMath::DegreesToRadians(Viewer->PlayerCameraManager->GetFOVAngle()) / 2.0f);
		if (FMath::Abs(Zoom - ExtLightZoom) > 0.01f * ExtLightZoom)
		{
			ExtLightZoom = Zoom;
			for (UMaterialInstanceDynamic* M : ExtLightMaterials)
			{
				M->SetScalarParameterValue(TEXT("Zoom"), Zoom);
			}
		}
	}
	// Strobes: a double flash every 1.2 s once on the runway (above 30 kt) or flying. Beacons:
	// one flash a second whenever the aircraft is powered, top and bottom half a second apart.
	LightClock += DeltaSeconds;
	const bool bOnGround = FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel; });
	// With the 777's switches, each light follows its own switch and needs AC power.
	const bool bPower = !bSystems || Systems.bAc;
	const bool bStrobes = bPower && (bSystems ? Systems.Powered(FAircraftSystems::Strobe) : !bOnGround || FDM->AircraftState.GroundSpeedKts > 30.0);
	const bool bBeacon = bPower && (!bSystems || Systems.Powered(FAircraftSystems::Beacon));
	const double S = FMath::Fmod(LightClock, 1.2), B = FMath::Fmod(LightClock, 1.0);
	const bool bStrobeNow = bStrobes && (S < 0.06 || (S > 0.16 && S < 0.22));
	const bool bTopNow = bBeacon && B < 0.12, bBottomNow = bBeacon && B > 0.5 && B < 0.62;
	const bool bNav = bPower && (!bSystems || Systems.Powered(FAircraftSystems::Nav));
	for (const int32 K : { int32(NavLeft), int32(NavRight), int32(NavTail) })
	{
		ExtLights[K]->SetVisibility(bNav);
	}
	ExtLights[StrobeLeft]->SetVisibility(bStrobeNow);
	ExtLights[StrobeRight]->SetVisibility(bStrobeNow);
	ExtLights[StrobeTail]->SetVisibility(bStrobeNow);
	ExtLights[BeaconTop]->SetVisibility(bTopNow);
	ExtLights[BeaconBottom]->SetVisibility(bBottomNow);
	const double Night = FMath::Clamp((400.0 - LightBrightness) / (400.0 - 2.5), 0.0, 1.0);
	// From the flight deck they would flood the cabin (the Cessna's beacon is just behind it), so
	// there they light the outside at a tenth.
	const float Inside = IsCockpitView() ? 0.1f : 1.0f;
	FlashLights[0]->SetIntensity(bStrobeNow ? 800.0f * Night * Inside : 0.0f);
	FlashLights[1]->SetIntensity(bStrobeNow ? 800.0f * Night * Inside : 0.0f);
	FlashLights[2]->SetIntensity(bTopNow ? 60.0f * Night * Inside : 0.0f);
	FlashLights[3]->SetIntensity(bBottomNow ? 60.0f * Night * Inside : 0.0f);
	for (USpotLightComponent* L : LandingLights)
	{
		L->SetIntensity(bLandingLights && bPower && (!bSystems || Systems.On(FAircraftSystems::CbLanding)) ? 70000.0f : 0.0f);   // about a quarter of what it was, which blew the ground out white
	}
	// The 777's own floodlights, by switch (other types have no switches for them).
	auto Flood = [&](USpotLightComponent* L, FAircraftSystems::ESwitch Sw, float Candela)
	{
		const bool bOn = bSystems && bPower && Systems.Powered(Sw);
		L->SetIntensity(bOn ? Candela * float(FMath::Max(Night, 0.15)) : 0.0f);
		L->SetVisibility(bOn);
	};
	for (int32 K = 0; K < 2; ++K)
	{
		Flood(LogoLights[K], FAircraftSystems::Logo, 700.0f);
		Flood(WingLights[K], FAircraftSystems::Wing, 900.0f);
		Flood(TurnoffLights[K], K == 0 ? FAircraftSystems::TurnoffL : FAircraftSystems::TurnoffR, 30000.0f);
	}
	Flood(TaxiLight, FAircraftSystems::Taxi, 40000.0f);
}

void AAircraftPawn::SetParkedAtGate()
{
	Throttle = 0;
	FDM->Commands.ParkingBrake = 1;
}

double AAircraftPawn::GetEngineN1(int32 E) const
{
	if (!FDM->EngineStates.IsValidIndex(E))
	{
		return 0.0;
	}
	// A piston engine has no N1: its rpm as a share of 2700 (the C172's redline) stands in.
	return GetType().bPiston ? FDM->EngineStates[E].EngineRPM / 27.0 : FDM->EngineStates[E].N1;
}

const FAircraftType& AAircraftPawn::GetType() const
{
	if (Type)
	{
		return *Type;
	}
	FString Id;
	FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), Id);
	return FAircraftType::Find(Id);
}

void AAircraftPawn::ApplyType()
{
	FString Id;
	FParse::Value(FCommandLine::Get(), TEXT("Aircraft="), Id);
	Type = &FAircraftType::Find(Id);
	const FAircraftType& T = *Type;
	if (USkeletalMesh* M = LoadObject<USkeletalMesh>(nullptr, *T.Mesh))
	{
		if (M != Mesh->GetSkinnedAsset())
		{
			Mesh->SetSkinnedAssetAndUpdate(M);
		}
	}
	else
	{
		UE_LOG(LogAircraft, Error, TEXT("No mesh %s: import the aircraft first (see README)"), *T.Mesh);
	}
	UE_LOG(LogAircraft, Display, TEXT("Aircraft: %s (%s), flight model %s"), *T.Name, *T.Engines, *T.Model);
	FDM->AircraftModel = T.Model;
	FDM->StructuralFrameOrigin = T.StructuralFrameOrigin;
	FlapDetentsDeg = T.FlapDetentsDeg;
	ClipFlapDeg = T.ClipFlapDeg;
	FanRpmAtFullN1 = T.FanRpmAtFull;
	ChaseArm->TargetArmLength = float(T.ChaseArmCm);
	// For screenshots: -ChaseYaw= and -ChasePitch= (degrees) and -ChaseDist= (metres) set the outside view.
	FParse::Value(FCommandLine::Get(), TEXT("ChaseYaw="), LookYaw);
	FParse::Value(FCommandLine::Get(), TEXT("ChasePitch="), LookPitch);
	if (double Dist = 0; FParse::Value(FCommandLine::Get(), TEXT("ChaseDist="), Dist))
	{
		ChaseArm->TargetArmLength = float(Dist * 100.0);
	}
	auto At = [](const FVector& P) { return FVector(-P.X * 100.0, P.Y * 100.0, P.Z * 100.0); };
	for (int32 K = 0; K < NumExtLights && K < T.Lights.Num(); ++K)
	{
		ExtLights[K]->SetRelativeLocation(At(T.Lights[K]));
	}
	const int32 Flashing[] = { StrobeLeft, StrobeRight, BeaconTop, BeaconBottom };
	for (int32 K = 0; K < FlashLights.Num() && K < UE_ARRAY_COUNT(Flashing) && Flashing[K] < T.Lights.Num(); ++K)
	{
		FlashLights[K]->SetRelativeLocation(At(T.Lights[Flashing[K]]) + (Flashing[K] == BeaconBottom ? FVector(0, 0, -30) : FVector::ZeroVector));
	}
	for (int32 K = 0; K < LandingLights.Num(); ++K)
	{
		const double Y = T.bOneLandingLight ? T.LandingLight.Y : (K == 0 ? -1 : 1) * FMath::Abs(T.LandingLight.Y);
		LandingLights[K]->SetRelativeLocation(At(FVector(T.LandingLight.X, Y, T.LandingLight.Z)));
	}
	Windows->ClearInstances();
	for (double X = T.WindowX0; X < T.WindowX1 + 0.01; X += T.WindowPitch)
	{
		if (T.WindowGaps.ContainsByPredicate([&T, X](double G) { return FMath::Abs(X - G) < T.WindowGapHalf; }))
		{
			continue;
		}
		for (const double Side : { -1.0, 1.0 })
		{
			Windows->AddInstance(FTransform(FRotator::ZeroRotator, At(FVector(X, Side * T.WindowY, T.WindowZ)), FVector(T.WindowW, 0.02, T.WindowH)));
		}
	}
	EyeRel = At(T.Cockpit.Eye);
	NoseCamera->SetRelativeLocation(EyeRel);
	// A light aircraft's panel sits lower in the view, so its pilot looks further down at it.
	CockpitPitch = T.Cockpit.bLight ? -20.0 : -12.0;
	FParse::Value(FCommandLine::Get(), TEXT("CockpitPitch="), CockpitPitch);   // for screenshots
	Cockpit->Build(T.Cockpit);
}

void AAircraftPawn::OnCameraToggle()
{
	// V goes from the chase view to the flight deck, then on an airliner to the three passenger
	// windows (behind the left wing, behind the right, ahead of the left wing), then the tower if
	// there is one, and back.
	FVector Eye;
	const int32 Now = TowerCamera->IsActive() ? 2 : PaxView > 0 ? 2 + PaxView : bOverheadView ? 6 : NoseCamera->IsActive() ? 1 : 0;
	const bool bTower = AAirportActor::FindTowerEye(GetWorld(), GetActorLocation(), Eye);
	int32 Next = 0;
	switch (Now)
	{
	case 0: Next = 1; break;
	case 1: Next = HasOverhead() ? 6 : HasCabinWindows() ? 3 : bTower ? 2 : 0; break;
	case 6: Next = HasCabinWindows() ? 3 : bTower ? 2 : 0; break;
	case 3: Next = 4; break;
	case 4: Next = 5; break;
	case 5: Next = bTower ? 2 : 0; break;
	default: Next = 0; break;
	}
	SetView(Next);
}

bool AAircraftPawn::HasOverhead() const
{
	return !GetType().Cockpit.bLight;
}

bool AAircraftPawn::HasCabinWindows() const
{
	return GetType().WindowX1 > GetType().WindowX0 && !GetType().Cockpit.bLight;
}

void AAircraftPawn::PaxEye(int32 View, FVector& At, FRotator& Look) const
{
	// Placed from the main gear (under the wing's middle) and the span, so it fits each airliner:
	// a seat a tenth of the span behind the gear sees the flaps, one a quarter ahead of it sees the
	// engine and the leading edge. The eye sits 35 cm in from the window, at its middle.
	const FAircraftType& T = GetType();
	const double Span = T.SpanM();
	const double X = View == 5 ? T.MainGearX - 0.25 * Span : T.MainGearX + 0.1 * Span;
	const double Side = View == 4 ? 1.0 : -1.0;
	At = FVector(-X * 100.0, Side * (T.WindowY - 0.35) * 100.0, T.WindowZ * 100.0);
	// Behind the wing a passenger looks out and forward along it to the trailing edge; ahead of it,
	// out and back at the engine.
	Look = View == 5 ? FRotator(-14.0, Side * 128.0, 0.0) : FRotator(-12.0, Side * 62.0, 0.0);
}

void AAircraftPawn::SetView(int32 View)
{
	const bool bWasOverhead = bOverheadView;
	bOverheadView = View == 6 && HasOverhead();
	const bool bNose = View == 1 || bOverheadView;
	// The overhead view: on the centreline between the seats, 25 cm below the eye and 5 cm ahead,
	// looking nearly straight up so the panel's rows read the right way up, with a wider lens.
	if (bOverheadView)
	{
		NoseCamera->SetRelativeLocation(FVector(EyeRel.X + 5.0, 0.0, EyeRel.Z - 25.0));
		NoseCamera->SetFieldOfView(95.0f);
		CockpitPitch = 82.0;
		CockpitYaw = 0.0;
	}
	else if (bWasOverhead)
	{
		NoseCamera->SetRelativeLocation(EyeRel);
		NoseCamera->SetFieldOfView(80.0f);
		CockpitPitch = -12.0;
		CockpitYaw = 0.0;
	}
	PaxView = View >= 3 && View <= 5 && HasCabinWindows() ? View - 2 : 0;
	NoseCamera->SetActive(bNose);
	ChaseCamera->SetActive(View == 0 || (View >= 3 && View <= 5 && PaxView == 0));
	TowerCamera->SetActive(View == 2);
	PaxCamera->SetActive(PaxView > 0);
	if (PaxView > 0)
	{
		FVector At;
		FRotator Look;
		PaxEye(View, At, Look);
		PaxYaw = PaxPitch = 0;
		PaxCamera->SetRelativeLocationAndRotation(At, Look);
	}
	SetLightBrightness(LightBrightness);   // the cabin window lights follow the view
	// From an airliner's flight deck only the flight deck shows; the outside model would cover the
	// windows. A light aircraft keeps it, since its skin faces out (so it vanishes from inside) and
	// the cowling, propeller, wings and struts are what its pilot sees.
	Mesh->SetVisibility(!bNose || GetType().Cockpit.bLight, false);
	if (GetType().Cockpit.bLight)
	{
		// Its own cabin (panel, seats, lining and glass) gives way to the built cockpit.
		static UMaterialInterface* Hidden = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Hidden.M_Hidden"));
		for (const TCHAR* Slot : { TEXT("Interior"), TEXT("Panel"), TEXT("Seat"), TEXT("Glass") })
		{
			const int32 K = Mesh->GetMaterialIndex(FName(Slot));
			if (K != INDEX_NONE)
			{
				Mesh->SetMaterial(K, bNose ? Hidden : nullptr);
			}
		}
	}
	Cockpit->SetVisibility(bNose, true);
}

bool AAircraftPawn::IsCockpitView() const
{
	return NoseCamera && NoseCamera->IsActive();
}

double AAircraftPawn::ReadProperty(const TCHAR* Name)
{
	FString Out;
	FDM->CommandConsole(Name, FString(), Out);
	return FCString::Atod(*Out);
}

void AAircraftPawn::UpdateTowerDetail()
{
	// Seen through the tower's 4 degree lens the ground at full detail is some 14 times the tiles of
	// the chase view, which never finished loading, so the runway stayed under the coarse ground
	// that stood in for it. Cesium is shown a smaller screen there, and leaves out the tiles next door.
	ACesiumCameraManager* Cameras = ACesiumCameraManager::GetDefaultCameraManager(this);
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!Cameras)
	{
		return;
	}
	const bool bLens = TowerCamera->IsActive() && PC;
	if (bLens != bTowerDetail)
	{
		bTowerDetail = bLens;
		Cameras->UsePlayerCameras = !bLens;
		Cameras->AdditionalCameras.Reset();
		for (TActorIterator<ACesium3DTileset> It(GetWorld()); It; ++It)
		{
			It->PreloadSiblings = !bLens;
		}
	}
	if (bLens)
	{
		int32 W = 0, H = 0;
		PC->GetViewportSize(W, H);
		const double Fov = TowerCamera->FieldOfView;
		const double Share = FMath::Min(FMath::Sqrt(Fov / 60.0), 1.0);
		Cameras->AdditionalCameras.SetNum(1);
		Cameras->AdditionalCameras[0] = FCesiumCamera(FVector2D(FMath::Max(W, 1), FMath::Max(H, 1)) * Share, TowerCamera->GetComponentLocation(), TowerCamera->GetComponentRotation(), Fov);
	}
}

void AAircraftPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (FDM && (MagVarClock -= DeltaSeconds) < 0)
	{
		MagVarClock = 2.0;
		const bool bFirst = MagVarDeg == 0;
		MagVarDeg = Geo::MagneticVariationDeg(FDM->AircraftState.Latitude, FDM->AircraftState.Longitude, FDM->AircraftState.AltitudeASLFt * 0.3048);
		if (bFirst)
		{
			UE_LOG(LogAircraft, Log, TEXT("Magnetic variation %.1f %s at %.4f, %.4f"), FMath::Abs(MagVarDeg), MagVarDeg >= 0 ? TEXT("E") : TEXT("W"),
				FDM->AircraftState.Latitude, FDM->AircraftState.Longitude);
		}
	}
	if (Mesh && (BounceClock -= DeltaSeconds) < 0)
	{
		BounceClock = 0.2;
		FLinearColor Bounce = FLinearColor::Transparent;
		for (TActorIterator<AAirportActor> It(GetWorld()); It; ++It)
		{
			const FLinearColor Here = It->ApronBounceAt(GetActorLocation());
			Bounce = Here.GetMax() > Bounce.GetMax() ? Here : Bounce;
		}
		AAirportActor::SetApronBounce(Mesh, Bounce);
	}
	// Every 5 s of real time: the frame rate, the slowest frame, and how much game time passed per
	// real second (below 1 means the world is running slow), for chasing stutter and lag.
	{
		static double Wall0 = FPlatformTime::Seconds(), Game = 0.0, Worst = 0.0;
		static int32 Frames = 0;
		Game += DeltaSeconds;
		++Frames;
		// Smoothness: how much the aircraft's speed seems to change from one frame to the next
		// (its movement over the frame's time). Steady flight should be near 0%; uneven steps show
		// as jitter.
		static FVector LastPos = GetActorLocation();
		static double LastSpeed = 0.0, JitterSum = 0.0, SpeedSum = 0.0;
		const double Speed = DeltaSeconds > 0 ? (GetActorLocation() - LastPos).Size() / DeltaSeconds : 0.0;
		LastPos = GetActorLocation();
		if (Speed > 500.0 && LastSpeed > 500.0)
		{
			JitterSum += FMath::Abs(Speed - LastSpeed);
			SpeedSum += Speed;
		}
		LastSpeed = Speed;
		static double Last = FPlatformTime::Seconds();
		const double Now = FPlatformTime::Seconds();
		Worst = FMath::Max(Worst, Now - Last);
		// -ExecAt="25:rhi.DumpResourceMemory 30|45:stat unit": console commands at seconds since the launch.
		static TArray<TPair<double, FString>> ExecAt = []
		{
			TArray<TPair<double, FString>> Out;
			FString List;
			FParse::Value(FCommandLine::Get(), TEXT("ExecAt="), List, /*bShouldStopOnSeparator=*/false);
			TArray<FString> Parts;
			List.ParseIntoArray(Parts, TEXT("|"));
			for (const FString& Part : Parts)
			{
				FString When, What;
				if (Part.Split(TEXT(":"), &When, &What))
				{
					Out.Add({ FCString::Atod(*When), What });
				}
			}
			return Out;
		}();
		while (!ExecAt.IsEmpty() && Now - GStartTime >= ExecAt[0].Key)
		{
			UE_LOG(LogAircraft, Log, TEXT("ExecAt %.1f s: %s"), Now - GStartTime, *ExecAt[0].Value);
			GEngine->Exec(GetWorld(), *ExecAt[0].Value);
			ExecAt.RemoveAt(0);
		}
		// -LogHitches: every frame over 30 ms, with the engine's own thread and GPU times for it.
		static const bool bLogHitches = FParse::Param(FCommandLine::Get(), TEXT("LogHitches"));
		if (bLogHitches && Now - Last > 0.030)
		{
			UE_LOG(LogAircraft, Log, TEXT("HITCH %.0f ms: game %.0f, render %.0f, RHI %.0f, GPU %.0f"), (Now - Last) * 1000.0,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
				FPlatformTime::ToMilliseconds(GRHIThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
		}
		Last = Now;
		if (Now - Wall0 >= 5.0)
		{
			UE_LOG(LogTemp, Log, TEXT("Perf: %s view, %.1f fps, worst frame %.0f ms, game time %.2fx real, frame-to-frame speed jitter %.1f%%"),
				IsCockpitView() ? TEXT("cockpit") : TEXT("outside"), Frames / (Now - Wall0), Worst * 1000.0, Game / (Now - Wall0),
				SpeedSum > 0 ? 100.0 * JitterSum / SpeedSum : 0.0);
			JitterSum = SpeedSum = 0.0;
			Wall0 = Now;
			Game = Worst = 0.0;
			Frames = 0;
		}
	}
	// The tower view: from the cab, turned to the aircraft and zoomed so it stays about the same
	// size on screen, between 4 and 60 degrees across.
	FVector TowerEye;
	if ((TowerCamera->IsActive() || bWantTowerView) && AAirportActor::FindTowerEye(GetWorld(), GetActorLocation(), TowerEye))
	{
		if (bWantTowerView)
		{
			bWantTowerView = false;
			SetView(2);
		}
		const FVector Target = GetActorLocation() - GetActorForwardVector() * GetType().LengthM() * 50.0;
		// Beside the mast in the middle of the cab's roof, on the aircraft's side, not inside it.
		TowerEye += FVector::VectorPlaneProject(Target - TowerEye, GetActorUpVector()).GetSafeNormal() * 200.0;
		const double Dist = FVector::Dist(TowerEye, Target) / 100.0;
		TowerCamera->SetWorldLocationAndRotation(TowerEye, (Target - TowerEye).Rotation());
		TowerCamera->SetFieldOfView(float(FMath::Clamp(FMath::RadiansToDegrees(2.0 * FMath::Atan(GetType().SpanM() * 1.6 / Dist)), 4.0, 60.0)));
	}
	UpdateTowerDetail();
	FFlightJoystick::Get().Update();   // binds new devices and finishes a Bind from the Controls panel, even when paused
	UpdateSound(DeltaSeconds);
	if (DeltaSeconds <= 0.0f)
	{
		return;   // paused: JSBSim isn't stepping either
	}
	// Above 4x a frame covers more than the autopilot and the control laws can hold over in one go
	// (at 100x about 1.4 s, and the aircraft porpoised into the ground). So the sim then runs in
	// slices of at most 0.1 s of flight, JSBSim and this aircraft's control updates in turn, and
	// only the view, sound and lights update once a frame.
	const bool bSlices = SimRate > 4.0;
	FDM->bManualStep = bSlices || bReplaying;
	const int32 Slices = bReplaying ? 0 : bSlices ? FMath::Max(1, FMath::CeilToInt(DeltaSeconds / 0.1f)) : 1;
	if (bReplaying)
	{
		UpdateReplay(DeltaSeconds);
	}
	const float SliceDt = DeltaSeconds / Slices;
	for (int32 Slice = 0; Slice < Slices; ++Slice)
	{
		if (bSlices)
		{
			FDM->Advance(SliceDt);
		}
		if (bFlightTest)
		{
			UpdateFlightTest(SliceDt);
		}
		UpdateWind(SliceDt);
		UpdateRunwayCondition(SliceDt);
		UpdateFlight(SliceDt);
		UpdateAutopilot(SliceDt);
		UpdatePushback(SliceDt);
		UpdateControls(SliceDt);
	}
	if (!bReplaying)
	{
		UpdateTcas();
		UpdateLoad(DeltaSeconds);
	}
	UpdateAnimation(DeltaSeconds);
	UpdateLights(DeltaSeconds);
	if (!bReplaying)
	{
		UpdateFlightLog(DeltaSeconds);
		UpdateSession(DeltaSeconds);
	}
	ChaseArm->SetRelativeRotation(FRotator(LookPitch, LookYaw, 0.0));
	// -ShotCam=east,north,up,heading,pitch: for screenshots, the outside camera held still that
	// many metres from where the aircraft started, looking along that heading and pitch. Several
	// cameras with semicolons between them take turns, one for each -FlightTestShots picture from the
	// second on.
	static FString ShotCam;
	static const bool bShotCam = FParse::Value(FCommandLine::Get(), TEXT("ShotCam="), ShotCam, false);
	if (bShotCam)
	{
		TArray<FString> V, Cams;
		ShotCam.ParseIntoArray(Cams, TEXT(";"));
		if (Cams.Num())
		{
			Cams[FMath::Clamp(FMath::CeilToInt32((TestTime - 8.1) / 6.0), 0, Cams.Num() - 1)].ParseIntoArray(V, TEXT(","));
		}
		if (V.Num() == 5)
		{
			if (ShotCamOrigin.IsZero())
			{
				ShotCamOrigin = GetActorLocation();
				UE_LOG(LogAircraft, Display, TEXT("ShotCam origin %s"), *ShotCamOrigin.ToString());
			}
			const ACesiumGeoreference* Georef = ACesiumGeoreference::GetDefaultGeoreference(GetWorld());
			const FMatrix Enu = Georef->ComputeEastSouthUpToUnrealTransformation(ShotCamOrigin);
			const FVector East = Enu.TransformVector(FVector::XAxisVector).GetSafeNormal(), North = -Enu.TransformVector(FVector::YAxisVector).GetSafeNormal();
			const FVector Up = Enu.TransformVector(FVector::ZAxisVector).GetSafeNormal();
			const double H = FMath::DegreesToRadians(FCString::Atod(*V[3])), P = FMath::DegreesToRadians(FCString::Atod(*V[4]));
			const FVector Look = (East * FMath::Sin(H) + North * FMath::Cos(H)) * FMath::Cos(P) + Up * FMath::Sin(P);
			ChaseArm->TargetArmLength = 0.0f;
			ChaseArm->bEnableCameraLag = ChaseArm->bEnableCameraRotationLag = false;
			ChaseArm->SetUsingAbsoluteLocation(true);
			ChaseArm->SetUsingAbsoluteRotation(true);
			ChaseArm->SetWorldLocationAndRotation(ShotCamOrigin + (East * FCString::Atod(*V[0]) + North * FCString::Atod(*V[1]) + Up * FCString::Atod(*V[2])) * 100.0,
				FRotationMatrix::MakeFromXZ(Look, Up).Rotator());
		}
	}
	if (IsCockpitView())
	{
		NoseCamera->SetRelativeRotation(FRotator(CockpitPitch, CockpitYaw, 0.0));
		Cockpit->Update(this, FMath::Clamp((400.0 - LightBrightness) / (400.0 - 2.5), 0.0, 1.0));
		// The control under the cursor, for its hover tag and the clicks.
		HoveredControl = INDEX_NONE;
		// -CockpitPoke=NAME (flight tests): turns the camera to that control, picks it along the
		// view's centre line as the mouse would, and clicks it up to full, logging what it hit.
		static FString Poke = [] { FString V; FParse::Value(FCommandLine::Get(), TEXT("CockpitPoke="), V); return V.Replace(TEXT("_"), TEXT(" ")); }();
		if (bFlightTest && !Poke.IsEmpty())
		{
			const int32 Want = Cockpit->GetControls().IndexOfByPredicate([&](const FCockpitControlTag& T) { return T.Name == Poke; });
			if (Want != INDEX_NONE)
			{
				const FVector Eye = NoseCamera->GetComponentLocation();
				const FVector To = Cockpit->GetComponentTransform().TransformPosition(CockpitDeck::ToUe(Cockpit->GetControls()[Want].At)) - Eye;
				const FRotator Look = GetActorTransform().InverseTransformVectorNoScale(To).Rotation();
				// After the last click the view goes back to where -CockpitPitch and -CockpitLook put it.
				static const double PitchWas = CockpitPitch, YawWas = CockpitYaw;
				static int32 Clicks = 0;
				static const int32 MaxClicks = [] { int32 V = 5; FParse::Value(FCommandLine::Get(), TEXT("CockpitPokeClicks="), V); return V; }();
				const bool bAiming = Clicks < MaxClicks;
				CockpitPitch = bAiming ? Look.Pitch : PitchWas;
				CockpitYaw = bAiming ? Look.Yaw : YawWas;
				// Picked through the screen's centre, the same deprojection the mouse cursor goes through.
				int32 Hit = INDEX_NONE;
				const APlayerController* PC = Cast<APlayerController>(GetController());
				int32 Vx = 0, Vy = 0;
				FVector RayAt, RayDir;
				if (PC && (PC->GetViewportSize(Vx, Vy), Vx > 0) && PC->DeprojectScreenPositionToWorld(Vx * 0.5f, Vy * 0.5f, RayAt, RayDir))
				{
					const FVector Target = Cockpit->GetComponentTransform().TransformPosition(CockpitDeck::ToUe(Cockpit->GetControls()[Want].At));
					const FVector RawAt = RayAt, RawDir = RayDir;
					ToCurrentFrame(RayAt, RayDir);
					static double PokeLogAt = 0;
					if (GetWorld()->GetTimeSeconds() >= PokeLogAt)
					{
						PokeLogAt = GetWorld()->GetTimeSeconds() + 2.0;
						UE_LOG(LogTemp, Log, TEXT("CockpitPoke miss: raw ray %.1f cm from the control, corrected %.1f cm, eye moved %.1f cm since the view, %.0f kt"),
							FMath::PointDistToLine(Target, RawDir, RawAt), FMath::PointDistToLine(Target, RayDir, RayAt),
							PC->PlayerCameraManager ? FVector::Dist(PC->PlayerCameraManager->GetCameraCacheView().Location, NoseCamera->GetComponentLocation()) : -1.0, FDM->AircraftState.CalibratedAirSpeedKts);
					}
					Hit = Cockpit->ControlAt(RayAt, RayDir);
				}
				static const double PokeAt = [] { double V = 4.0; FParse::Value(FCommandLine::Get(), TEXT("CockpitPokeAt="), V); return V; }();
				if (bAiming && GetWorld()->GetTimeSeconds() > PokeAt - 1.0 && Clicks == 0 && GetWorld()->GetTimeSeconds() < PokeAt)
				{
					UE_LOG(LogTemp, Log, TEXT("CockpitPoke aiming: hit %s at %.0f kt"), Hit == INDEX_NONE ? TEXT("nothing") : *Cockpit->GetControls()[Hit].Name, FDM->AircraftState.CalibratedAirSpeedKts);
				}
				if (Hit != INDEX_NONE && Clicks < MaxClicks && GetWorld()->GetTimeSeconds() > PokeAt + Clicks * 0.3)
				{
					Cockpit->WorkControl(Hit, 1);
					++Clicks;
					UE_LOG(LogTemp, Log, TEXT("CockpitPoke: %s at %.0f kt"), *Cockpit->DescribeControl(Hit).Replace(TEXT("\n"), TEXT(" | ")), FDM->AircraftState.CalibratedAirSpeedKts);
				}
			}
		}
		FVector At, Dir;
		if (const APlayerController* PC = Cast<APlayerController>(GetController()); PC && !bLookHeld && PC->DeprojectMousePositionToWorld(At, Dir))
		{
			ToCurrentFrame(At, Dir);
			HoveredControl = Cockpit->ControlAt(At, Dir);
		}
		static int32 LastHover = INDEX_NONE;
		if (HoveredControl != LastHover)
		{
			LastHover = HoveredControl;
			UE_LOG(LogTemp, Log, TEXT("Cockpit hover: %s"), HoveredControl == INDEX_NONE ? TEXT("none") : *Cockpit->GetControls()[HoveredControl].Name);
		}
	}
	else
	{
		HoveredControl = INDEX_NONE;
	}
}

void AAircraftPawn::ToCurrentFrame(FVector& At, FVector& Dir) const
{
	// The mouse is deprojected through the view the last frame was drawn from. The aircraft has moved
	// since (a metre or more a frame in flight), so carry the ray from that camera to the cockpit
	// camera as it is now. Without this, clicks in flight landed behind where the cursor pointed, so
	// the switches' hit spots seemed to sit ahead of the switches.
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("NoRayFix"));
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (bOff || !PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const FMinimalViewInfo& Drawn = PC->PlayerCameraManager->GetCameraCacheView();
	const FTransform Was(Drawn.Rotation, Drawn.Location);
	const FTransform Now(NoseCamera->GetComponentRotation(), NoseCamera->GetComponentLocation());
	At = Now.TransformPosition(Was.InverseTransformPosition(At));
	Dir = Now.TransformVectorNoScale(Was.InverseTransformVectorNoScale(Dir));
}

void AAircraftPawn::UpdateControls(float DeltaSeconds)
{
	if (!bFlightTest && Flight != EFlight::Takeoff)
	{
		// The stick or the thrust keys take over from the autopilot and autothrottle.
		if (AP.bOn && (FMath::Abs(PitchInput) > 0.1f || FMath::Abs(RollInput) > 0.1f || FMath::Abs(StickPitch) > 0.3f || FMath::Abs(StickRoll) > 0.3f))
		{
			AP.bOn = false;
			UE_LOG(LogAircraft, Display, TEXT("Autopilot disconnected by the stick"));
		}
		if (AP.bAutoThrottle && FMath::Abs(ThrottleInput) > 0.1f)
		{
			AP.bAutoThrottle = false;
		}
		// The pitch and roll keys move the controls while held, and the controls stay where they
		// are left, like a yoke that holds its position; 5 centres them. Full travel takes about 2 s
		// on the elevator and 1.3 s on the ailerons. A stick sets them directly.
		// A flight stick, throttle and pedals (FFlightJoystick): the stick and pedals set the
		// controls directly unless a key is moving them; the throttle lever only when it moves, so
		// the thrust keys and the autothrottle still work with one bound.
		FFlightJoystick& Joy = FFlightJoystick::Get();
		float JPitch = 0, JRoll = 0, JYaw = 0, JThrottle = 0, JBrakeL = 0, JBrakeR = 0;
		const bool bJPitch = Joy.Value(EJoyFn::Pitch, JPitch), bJRoll = Joy.Value(EJoyFn::Roll, JRoll), bJYaw = Joy.Value(EJoyFn::Yaw, JYaw);
		const bool bJThrottle = Joy.Value(EJoyFn::Throttle, JThrottle);
		Joy.Value(EJoyFn::BrakeLeft, JBrakeL);
		Joy.Value(EJoyFn::BrakeRight, JBrakeR);
		JoyBrakeL = JBrakeL;
		JoyBrakeR = JBrakeR;
		uint32 Buttons = 0;
		for (int32 K = 0; K < int32(EJoyButtonFn::Count); ++K)
		{
			Buttons |= Joy.IsButtonDown(EJoyButtonFn(K)) ? (1u << K) : 0u;
		}
		const uint32 Pressed = Buttons & ~JoyButtonsWere;
		JoyButtonsWere = Buttons;
		auto Edge = [Pressed](EJoyButtonFn Fn) { return (Pressed & (1u << int32(Fn))) != 0; };
		if (Edge(EJoyButtonFn::Gear)) { OnGearToggle(); }
		if (Edge(EJoyButtonFn::FlapsUp)) { OnFlapsUp(); }
		if (Edge(EJoyButtonFn::FlapsDown)) { OnFlapsDown(); }
		if (Edge(EJoyButtonFn::Speedbrake)) { OnSpeedbrakeToggle(); }
		bJoyBrakes = (Buttons & (1u << int32(EJoyButtonFn::Brakes))) != 0;
		if (AP.bOn && (Edge(EJoyButtonFn::ApDisconnect) || (bJPitch && FMath::Abs(JPitch) > 0.3f) || (bJRoll && FMath::Abs(JRoll) > 0.3f)))
		{
			AP.bOn = false;
			UE_LOG(LogAircraft, Display, TEXT("Autopilot disconnected by the joystick"));
		}
		if (bJThrottle && JoyThrottleWas > -1.0f && FMath::Abs(JThrottle - JoyThrottleWas) > 0.01f)
		{
			AP.bAutoThrottle = false;
			Throttle = JThrottle;
		}
		if (bJThrottle && (JoyThrottleWas <= -1.0f || FMath::Abs(JThrottle - JoyThrottleWas) > 0.01f))
		{
			JoyThrottleWas = JThrottle;
		}
		// The gamepad's sticks go through the pitch, roll and rudder bindings' deadzone and curve too.
		const FJoyAxisBinding &PB = Joy.Axis(EJoyFn::Pitch), &RB = Joy.Axis(EJoyFn::Roll), &YB = Joy.Axis(EJoyFn::Yaw);
		if (bSystems && !Systems.bAutoflight && AP.bOn)
		{
			AP.bOn = false;   // no flight director computer to fly it
			UE_LOG(LogAircraft, Display, TEXT("Autopilot disconnected: no autoflight power (AC %d)"), Systems.bAc ? 1 : 0);
		}
		if (!AP.bOn)
		{
			Elevator = FMath::Clamp(Elevator - PitchInput * 0.5 * DeltaSeconds, -1.0, 1.0);
			Aileron = FMath::Clamp(Aileron + RollInput * 0.75 * DeltaSeconds, -1.0, 1.0);
			// Let go of A or D and the ailerons ease back to centre over 0.3 s, slowing into it.
			if (RollInput != 0.0f)
			{
				RollReleaseT = -1.0;
			}
			else if (!bJRoll && !bStickRoll)
			{
				if (RollReleaseT < 0.0 && Aileron != 0.0)
				{
					RollReleaseT = 0.0;
					RollReleaseFrom = Aileron;
				}
				if (RollReleaseT >= 0.0)
				{
					RollReleaseT = FMath::Min(RollReleaseT + DeltaSeconds / 0.3, 1.0);
					Aileron = RollReleaseFrom * (1.0 - FMath::SmoothStep(0.0, 1.0, RollReleaseT));
					RollReleaseT = RollReleaseT >= 1.0 ? -1.0 : RollReleaseT;
				}
			}
			// The rudder and nosewheel are pedals: they centre themselves when the key is let go.
			Rudder = FMath::FInterpConstantTo(Rudder, YawInput, DeltaSeconds, 1.5);
			if (bStickPitch) { Elevator = -FFlightJoystick::Shape(StickPitch, PB.Deadzone, PB.Curve); }
			if (bStickRoll) { Aileron = FFlightJoystick::Shape(StickRoll, RB.Deadzone, RB.Curve); }
			if (bStickYaw) { Rudder = FFlightJoystick::Shape(StickYaw, YB.Deadzone, YB.Curve); }
			if (bJPitch && PitchInput == 0.0f) { Elevator = JPitch; }
			if (bJRoll && RollInput == 0.0f) { Aileron = JRoll; }
			if (bJYaw && YawInput == 0.0f) { Rudder = JYaw; }
		}
		bStickPitch = bStickRoll = bStickYaw = false;
		if (!AP.bAutoThrottle)
		{
			Throttle = FMath::Clamp(Throttle + ThrottleInput * 0.4 * DeltaSeconds, 0.0, 1.0);
		}
		AP.HeadingDeg = FMath::Fmod(AP.HeadingDeg + ApHeadingInput * 20.0 * DeltaSeconds + 360.0, 360.0);
		AP.AltitudeFt = FMath::Clamp(AP.AltitudeFt + ApAltitudeInput * 1000.0 * DeltaSeconds, 0.0, 43000.0);
		AP.SpeedKts = FMath::Clamp(AP.SpeedKts + ApSpeedInput * 10.0 * DeltaSeconds, 120.0, 340.0);
	}
	FFlightControlCommands& C = FDM->Commands;
	// The surfaces move on hydraulic pressure: with all three systems flat they trail to neutral.
	const double Hyd = bSystems ? Systems.ControlPower : 1.0;
	C.Elevator = Elevator * Hyd;
	if (GetType().bAutoTrim)
	{
		// The Airbus autotrim: in flight the trimmable stabiliser moves to take the load off the
		// elevator (a full elevator runs it end to end in about 7 s); on the ground it goes back to
		// neutral. Without it the A320 model ran out of nose-up elevator on the glideslope.
		const double TrimRate = IsOnGround() ? -FMath::Sign(C.PitchTrim) * FMath::Min(FMath::Abs(C.PitchTrim), 0.3 * DeltaSeconds)
			: 0.15 * Elevator * Hyd * DeltaSeconds;
		C.PitchTrim = FMath::Clamp(C.PitchTrim + TrimRate, -1.0, 1.0);
	}
	C.Aileron = Aileron * Hyd;
	C.Rudder = Rudder * Hyd;
	// One control steers like both the tiller (70 degrees) and the pedals (7 degrees): full
	// deflection gives the sharpest turn the tyres can hold at this speed, about 0.08 g sideways
	// on a 31.2 m wheelbase, so the nosewheel rolls instead of ploughing. That is the full 70
	// degrees below about 5 kt, 22 at 15 kt, and the pedals' 7 from 27 kt up.
	const double Speed = FDM->AircraftState.GroundSpeedKts * 0.514444;
	const double MaxSteerDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(GetType().Wheelbase * 0.08 * 9.81, Speed * Speed)), 7.0, 70.0);
	// Nosewheel steering runs on the centre system (the tug steers on a push).
	// The tiller turns the nosewheel its full 70 degrees at any speed; the pedals add their few.
	const double SteerDeg = FMath::Clamp(TillerDeg + Rudder * MaxSteerDeg, -70.0, 70.0);
	C.Steer = bSystems && !Systems.bHyd[1] && !bPushback ? 0.0 : SteerDeg / 70.0;
	// Without the centre system or the flap control breaker the flaps stay where they are, whatever
	// the lever says.
	const double FlapCmd = FlapDetentsDeg[FlapDetent] / FlapDetentsDeg.Last();
	if (!bSystems || Systems.bFlapsWork || HeldFlapCmd < 0.0)
	{
		HeldFlapCmd = FlapCmd;
	}
	C.Flap = HeldFlapCmd;
	UpdateAutobrake(DeltaSeconds);
	const double Brake = bBrakesHeld || bJoyBrakes ? 1.0 : (bAutobrakeActive ? AutobrakeHold : 0.0);
	C.LeftBrake = FMath::Max(Brake, JoyBrakeL);
	C.RightBrake = FMath::Max(Brake, JoyBrakeR);
	C.CenterBrake = Brake;
	for (FEngineCommand& E : FDM->EngineCommands)
	{
		E.Throttle = Throttle;
	}
	if (bSystems)
	{
		UpdateSystems(DeltaSeconds);
	}
	UpdateFailures(DeltaSeconds);
	UpdateBrakeTemps(DeltaSeconds);
	UpdateTerrainAhead(DeltaSeconds);
	UpdateWindshear(DeltaSeconds);
	UpdateCockpitEffects(DeltaSeconds);
	if (bReverse != bReverseApplied)
	{
		// JSBSim scales thrust by cos(reverser angle): 2 rad gives 42% of forward thrust backwards.
		for (int32 i = 0; i < FDM->EngineCommands.Num(); ++i)
		{
			FString Out;
			FDM->CommandConsole(FString::Printf(TEXT("propulsion/engine[%d]/reverser-angle-rad"), i), bReverse ? TEXT("2.0") : TEXT("0"), Out);
		}
		bReverseApplied = bReverse;
	}
}

void AAircraftPawn::UpdateAnimation(float DeltaSeconds)
{
	const FAircraftState& S = FDM->AircraftState;
	auto Play = [&](FName Role, double P)
	{
		if (const FPositionClip* Clip = Sampled.Find(Role))
		{
			Clip->Apply(Mesh, P);
		}
	};
	// Deflection clips run -30..+30 degrees with the trailing edge down (or right, for the rudder)
	// positive. JSBSim gives one aileron angle, positive for a right roll: left down, right up.
	const double D = ClipDeflectionDeg;
	auto Defl = [D](double Deg) { return (Deg + D) / (2 * D); };
	Play("AileronL", Defl(S.LeftAileronPosition));
	Play("AileronR", Defl(-S.RightAileronPosition));
	Play("Elevator", Defl(S.ElevatorPosition));
	Play("Rudder", Defl(S.RudderPosition));
	Play("Flaps", S.FlapPosition / ClipFlapDeg);
	Play("Spoilers", ReadProperty(TEXT("fcs/speedbrake-pos-norm")));
	double GearDown = 0;
	for (const FGear& G : FDM->Gears)
	{
		GearDown += G.NormalizedPosition / FMath::Max(1, FDM->Gears.Num());
	}
	Play("Gear", 1.0 - GearDown);
	// Both fans share one clip, so they turn together at the average N1.
	double N1 = 0;
	for (int32 E = 0; E < FDM->EngineStates.Num(); ++E)
	{
		N1 += GetEngineN1(E) / FDM->EngineStates.Num();
	}
	FanPhase = FMath::Fmod(FanPhase + N1 / 100.0 * FanRpmAtFullN1 / 60.0 * DeltaSeconds, 1.0);
	Play("Fans", FanPhase);
	Mesh->RefreshBoneTransforms();
}

void AAircraftPawn::UpdateFlightTest(float DeltaSeconds)
{
	// Take off with flaps 5 and full thrust, rotate at 155 kt to 10 degrees, gear up once
	// climbing, then check the controls' signs: a right roll input, then right rudder.
	if (TestTime == 0)
	{
		TestStart = GetActorLocation();
	}
	TestTime += DeltaSeconds;
	if (bApproach && Approach.bValid)
	{
		UpdateLandingTest(DeltaSeconds);
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	const double Pitch = S.LocalEulerAngles.Pitch, Roll = S.LocalEulerAngles.Roll;
	const double PitchRate = FMath::RadiansToDegrees(S.EulerRates.Y), RollRate = FMath::RadiansToDegrees(S.EulerRates.X);
	FlapDetent = AP.bOn ? FlapDetent : 2;
	FDM->Commands.ParkingBrake = 0;
	if (bTestRTO)
	{
		// Rejected take-off: full thrust to 120 kt, then idle, full brakes, speedbrake and
		// reversers until 60 kt, and log the distance from brake release to the stop.
		if (!bAborted)
		{
			Throttle = FMath::Min(1.0, TestTime / 3.0);
			if (S.CalibratedAirSpeedKts > 120.0)
			{
				bAborted = true;
				AbortTime = TestTime;
				Throttle = 0;
			}
		}
		else
		{
			bBrakesHeld = true;
			FDM->Commands.SpeedBrake = 1.0;
			if (!bReverse && TestTime > AbortTime + 1.0 && S.GroundSpeedKts > 60.0)
			{
				OnReverseToggle();
			}
			Throttle = bReverse && S.GroundSpeedKts > 60.0 ? 1.0 : 0.0;
			if (bReverse && S.GroundSpeedKts <= 60.0)
			{
				OnReverseToggle();
			}
			if (S.GroundSpeedKts < 0.5 && !bStopped)
			{
				bStopped = true;
				UE_LOG(LogAircraft, Display, TEXT("RTO stopped %.1f s after the abort, %.0f m from brake release, brakes %.0f/%.0f C%s"),
					TestTime - AbortTime, FVector::Dist2D(GetActorLocation(), TestStart) / 100.0, BrakeC[0], BrakeC[1], bFusePlug[0] || bFusePlug[1] ? TEXT(", fuse plugs melted") : TEXT(""));
			}
		}
		Elevator = 0;
		Aileron = 0;
		Rudder = 0;
		LogTest();
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("FlightTestParked")))
	{
		// Engines at idle and the parking brake on, for screenshots of the airport round it.
		Elevator = Aileron = Rudder = 0;
		FDM->Commands.ParkingBrake = 1;
		LogTest();
		return;
	}
	if (bTestPushback)
	{
		// From a gate (-Gate=): connect the tug at 2 s, push straight back to 25 s, then with full
		// left steering (the tail swings left) to 55 s, straight again to 65 s, and disconnect.
		Elevator = Aileron = 0;
		FlapDetent = 0;
		if (TestTime <= DeltaSeconds)
		{
			PushStart = GetActorLocation();
			PushStartHeading = S.LocalEulerAngles.Yaw;
			FDM->Commands.ParkingBrake = 1;
		}
		else
		{
			FDM->Commands.ParkingBrake = bPushback ? 0.0 : 1.0;
		}
		if ((TestTime > 2.0 && TestTime <= 2.0 + DeltaSeconds) || (TestTime > 65.0 && bPushback))
		{
			OnPushbackToggle();
		}
		Rudder = TestTime > 25.0 && TestTime < 55.0 ? -1.0 : 0.0;
		if (TestTime >= NextLog)
		{
			UE_LOG(LogAircraft, Display, TEXT("PUSH t=%.0f u=%+.2f m/s heading %.1f (turned %+.1f) moved %.1f m, tug force %.0f lbf"),
				TestTime, ReadProperty(TEXT("velocities/u-fps")) * 0.3048, S.LocalEulerAngles.Yaw,
				FMath::FindDeltaAngleDegrees(PushStartHeading, S.LocalEulerAngles.Yaw), (GetActorLocation() - PushStart).Size() / 100.0,
				ReadProperty(TEXT("external_reactions/pushback/magnitude")));
		}
		LogTest();
		return;
	}
	if (bTestTaxi)
	{
		// Taxi at 15 kt (-TaxiTurnKts=, default 10, in the turn), full right tiller from 25 s to 45 s, then straight
		// and brake to a stop at 55 s. Logs the turn radius about the main gear.
		const bool bTurn = TestTime > 25.0 && TestTime < 45.0;
		const double Target = TestTime > 55.0 ? 0.0 : (bTurn ? TaxiTurnKts : 15.0);
		ThrottleHold = FMath::Clamp(ThrottleHold + 0.004 * (Target - S.GroundSpeedKts) * DeltaSeconds, 0.0, 0.5);
		Throttle = Target > 0 ? FMath::Clamp(ThrottleHold + 0.02 * (Target - S.GroundSpeedKts), 0.0, 0.5) : 0.0;
		bBrakesHeld = Target == 0.0 || S.GroundSpeedKts > Target + 3.0;
		FlapDetent = 0;
		Elevator = 0;
		Aileron = 0;
		Rudder = bTurn ? 1.0 : 0.0;
		const double YawRate = FMath::RadiansToDegrees(S.EulerRates.Z);
		if (TestTime >= NextLog && FMath::Abs(YawRate) > 0.1)
		{
			UE_LOG(LogAircraft, Display, TEXT("TAXI t=%.0f GS=%.1f kt yaw rate %.1f deg/s, turn radius %.1f m, nose tyre slip %.1f deg"),
				TestTime, S.GroundSpeedKts, YawRate, S.GroundSpeedKts * 0.514444 / FMath::DegreesToRadians(FMath::Abs(YawRate)),
				ReadProperty(TEXT("gear/unit[0]/slip-angle-deg")));
		}
		LogTest();
		return;
	}
	Throttle = FMath::Min(1.0, TestTime / 3.0);
	const bool bRotate = S.CalibratedAirSpeedKts > GetType().RotateKts;
	const double TargetPitch = bRotate ? FMath::Min(10.0, (S.CalibratedAirSpeedKts - GetType().RotateKts) * 0.5 + 2.0) : 0.0;
	Elevator = bRotate ? FMath::Clamp(-0.12 * (TargetPitch - Pitch) + 0.15 * PitchRate, -1.0, 1.0) : 0.0;
	Aileron = FMath::Clamp(-0.05 * Roll - 0.1 * RollRate, -1.0, 1.0);
	// Hold the runway heading with the rudder, as a pilot keeps the centreline.
	if (TestTime == DeltaSeconds || TestHeading < 0)
	{
		TestHeading = S.LocalEulerAngles.Yaw;
	}
	const double YawRate = FMath::RadiansToDegrees(S.EulerRates.Z);
	if (!AP.bOn)
	{
		// The take-off run holds the runway heading; once the autopilot flies, the rudder is its.
		Rudder = bTestHandsOff ? 0.0 : FMath::Clamp(0.15 * FMath::FindDeltaAngleDegrees(S.LocalEulerAngles.Yaw, TestHeading) - 0.3 * YawRate, -1.0, 1.0);
	}
	if (S.AltitudeAGLFt > 50.0 && S.AltitudeRateFtps > 5.0)
	{
		FDM->Commands.GearDown = 0.0;
	}
	if (bTestAutopilot)
	{
		// Past 1,000 ft: flaps up, then the autopilot climbs to 5,000 ft at 230 kt turning right
		// 90 degrees, and 60 s later turns back left through 180.
		if (!AP.bOn && S.AltitudeAGLFt > 1000.0)
		{
			AP.HeadingDeg = FMath::Fmod(TestHeading + 90.0, 360.0);
			AP.AltitudeFt = 5000;
			AP.SpeedKts = 230;
			EngageAutopilot();
			ApTurnTime = TestTime + 60.0;
			// -FastAfterAp=100: the sim rate to switch to once the autopilot has it, to test fast time.
			double Fast = 0;
			if (FParse::Value(FCommandLine::Get(), TEXT("FastAfterAp="), Fast) && Fast > 0)
			{
				SimRate = FMath::Clamp(Fast, 0.25, 100.0);
				ApplySimRate();
			}
			if (!Route.IsEmpty())
			{
				// With -Route= the test flies the route instead of the two turns.
				ApTurnTime = -1;
				OnLnavToggle();
				if (FParse::Param(FCommandLine::Get(), TEXT("Vnav")))
				{
					OnVnavToggle();
				}
			}
		}
		if (AP.bOn && FParse::Param(FCommandLine::Get(), TEXT("FlightTestDecel")))
		{
			// Deceleration: level at 5,000 ft and 250 kt on the runway heading, then idle with the
			// altitude held, logging the speed every 5 s (with -DecelSpeedbrake, -DecelGear, -DecelFlaps=).
			AP.HeadingDeg = TestHeading;
			FlapDetent = 0;
			const double Alt = S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;
			if (DecelStart < 0)
			{
				AP.SpeedKts = 250;
				DecelSteady = FMath::Abs(Alt - 5000.0) < 60.0 && FMath::Abs(S.CalibratedAirSpeedKts - 250.0) < 3.0 ? DecelSteady + DeltaSeconds : 0.0;
				if (DecelSteady > 15.0)
				{
					DecelStart = TestTime;
					DecelIas = S.CalibratedAirSpeedKts;
					AP.SpeedKts = 120;   // the autothrottle goes to idle and stays there
					UE_LOG(LogAircraft, Display, TEXT("DECEL start at %.0f kt, %.0f ft"), DecelIas, Alt);
				}
			}
			else
			{
				int32 Flaps = 0;
				FParse::Value(FCommandLine::Get(), TEXT("DecelFlaps="), Flaps);
				FlapDetent = FMath::Clamp(Flaps, 0, FlapDetentsDeg.Num() - 1);
				FDM->Commands.SpeedBrake = FParse::Param(FCommandLine::Get(), TEXT("DecelSpeedbrake")) ? 1.0 : 0.0;
				FDM->Commands.GearDown = FParse::Param(FCommandLine::Get(), TEXT("DecelGear")) ? 1.0 : 0.0;
				if (TestTime >= NextLog)
				{
					const double T = TestTime - DecelStart;
					UE_LOG(LogAircraft, Display, TEXT("DECEL t=%3.0f IAS %5.1f (%.2f kt/s average) alt %.0f VS %+.0f thr %.2f N1 %.1f weight %.0f lb"),
						T, S.CalibratedAirSpeedKts, T > 0 ? (DecelIas - S.CalibratedAirSpeedKts) / T : 0.0, Alt, S.AltitudeRateFtps * 60.0, Throttle,
						GetEngineN1(0), ReadProperty(TEXT("inertia/weight-lbs")));
				}
			}
			LogTest();
			return;
		}
		if (AP.bOn)
		{
			FlapDetent = 0;
			if (ApTurnTime > 0 && TestTime > ApTurnTime)
			{
				AP.HeadingDeg = FMath::Fmod(AP.HeadingDeg + 180.0, 360.0);
				ApTurnTime = -1;
			}
			if (TestTime >= NextLog)
			{
				UE_LOG(LogAircraft, Display, TEXT("AP t=%.0f hdg %.0f/%.0f alt %.0f/%.0f ft IAS %.0f/%.0f roll %+.0f VS %+.0f"),
					TestTime, S.LocalEulerAngles.Yaw, AP.HeadingDeg, S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084, AP.AltitudeFt,
					S.CalibratedAirSpeedKts, AP.SpeedKts, Roll, S.AltitudeRateFtps * 60.0);
				if (AP.bLnav && Route.IsValidIndex(ActiveWp))
				{
					double Brg, LegCrs;
					const double Dist = GreatCircle(S.Latitude, S.Longitude, Route[ActiveWp].Lat, Route[ActiveWp].Lon, Brg);
					const double Leg = GreatCircle(LegStartLat, LegStartLon, Route[ActiveWp].Lat, Route[ActiveWp].Lon, LegCrs);
					double StartBrg;
					const double FromStart = GreatCircle(LegStartLat, LegStartLon, S.Latitude, S.Longitude, StartBrg);
					const double Xtk = FromStart * FMath::Sin(FMath::DegreesToRadians(StartBrg - LegCrs));
					UE_LOG(LogAircraft, Display, TEXT("LNAV t=%.0f to %s %.1f nm, leg %.0f, cross-track %+.0f m, lat %.4f lon %.4f"),
						TestTime, *Route[ActiveWp].Name, Dist / 1852.0, LegCrs, Xtk, S.Latitude, S.Longitude);
				}
			}
		}
		LogTest();
		return;
	}
	const double T0 = TestDuration - 25.0;
	if (TestTime > T0 && TestTime < T0 + 5.0)
	{
		Aileron = 0.3;
	}
	else if (TestTime > T0 + 12.0 && TestTime < T0 + 17.0)
	{
		Rudder = 0.5;
	}
	LogTest();
}

AAircraftPawn::FRunwayPosition AAircraftPawn::RunwayPosition() const
{
	// Adds back the earth's curvature below the runway's tangent plane, 8 m at 10 km.
	const FVector Right = FVector::CrossProduct(Approach.Up, Approach.Along);
	const FVector Gear = GetActorLocation() - 3711.0 * GetActorForwardVector() - Approach.Threshold;
	FRunwayPosition P;
	P.Along = FVector::DotProduct(Gear, Approach.Along) / 100.0;
	P.Cross = FVector::DotProduct(Gear, Right) / 100.0;
	P.Height = FVector::DotProduct(Gear, Approach.Up) / 100.0 + (FMath::Square(P.Along) + FMath::Square(P.Cross)) / (2.0 * 6371000.0);
	return P;
}

bool AAircraftPawn::GetIlsDeviation(double& LocalizerDots, double& GlideslopeDots) const
{
	if (!Approach.bValid)
	{
		return false;
	}
	const FRunwayPosition P = RunwayPosition();
	if (P.Along > 0 || P.Along < -40000)
	{
		return false;
	}
	// The localizer antenna is 300 m beyond the far end, the glideslope's beam meets the runway
	// 305 m past the threshold.
	LocalizerDots = FMath::RadiansToDegrees(FMath::Atan2(P.Cross, Approach.LengthM + 300.0 - P.Along)) / 1.25;
	GlideslopeDots = (FMath::RadiansToDegrees(FMath::Atan2(P.Height, 305.0 - P.Along)) - 3.0) / 0.35;
	return true;
}

void AAircraftPawn::OnAutopilotToggle()
{
	if (AP.bOn)
	{
		AP = FAutopilot{ false, false, false, false, false, false, AP.HeadingDeg, AP.AltitudeFt, AP.SpeedKts };
		UE_LOG(LogAircraft, Display, TEXT("Autopilot off"));
		return;
	}
	if (IsOnGround())
	{
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	AP.HeadingDeg = FMath::RoundToDouble(FMath::Fmod(S.LocalEulerAngles.Yaw + 360.0, 360.0));
	AP.AltitudeFt = FMath::RoundToDouble(GetIndicatedAltFt() / 100.0) * 100.0;
	AP.SpeedKts = FMath::RoundToDouble(S.CalibratedAirSpeedKts);
	EngageAutopilot();
}

void AAircraftPawn::EngageAutopilot()
{
	AP.bOn = AP.bAutoThrottle = true;
	PitchHold = FDM->AircraftState.LocalEulerAngles.Pitch;
	ThrottleHold = Throttle;
	RudderHold = 0;
	bApFirstTick = true;
	UE_LOG(LogAircraft, Display, TEXT("Autopilot on: heading %.0f, %.0f ft, %.0f kt%s"), AP.HeadingDeg, AP.AltitudeFt, AP.SpeedKts,
		AP.bApproach ? *(TEXT(", approach to ") + Approach.Name) : TEXT(""));
}

void AAircraftPawn::OnApproachToggle()
{
	if (AP.bApproach)
	{
		AP.bApproach = AP.bGlideslope = AP.bFlare = false;
		return;
	}
	const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>();
	FApproachRunway Found;
	if (!Mode || !Mode->FindApproachRunway(GetActorLocation(), FDM->AircraftState.LocalEulerAngles.Yaw, Found))
	{
		UE_LOG(LogAircraft, Display, TEXT("No runway ahead for an approach"));
		return;
	}
	Approach = Found;
	AP.bApproach = true;
	if (!AP.bOn)
	{
		OnAutopilotToggle();
	}
	UE_LOG(LogAircraft, Display, TEXT("Approach armed: %s"), *Approach.Name);
}

double AAircraftPawn::GreatCircle(double Lat1, double Lon1, double Lat2, double Lon2, double& BearingDeg)
{
	const double P1 = FMath::DegreesToRadians(Lat1), P2 = FMath::DegreesToRadians(Lat2);
	const double DL = FMath::DegreesToRadians(Lon2 - Lon1);
	BearingDeg = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(FMath::Sin(DL) * FMath::Cos(P2),
		FMath::Cos(P1) * FMath::Sin(P2) - FMath::Sin(P1) * FMath::Cos(P2) * FMath::Cos(DL))) + 360.0, 360.0);
	const double A = FMath::Square(FMath::Sin((P2 - P1) / 2)) + FMath::Cos(P1) * FMath::Cos(P2) * FMath::Square(FMath::Sin(DL / 2));
	return 2.0 * Geo::EarthRadiusM * FMath::Asin(FMath::Min(1.0, FMath::Sqrt(A)));
}

TArray<FWaypoint> AAircraftPawn::ParseRoute(const FString& Text)
{
	TArray<FWaypoint> Out;
	TArray<FString> Parts;
	Text.ParseIntoArray(Parts, TEXT("+"));
	// Navaid idents repeat around the world, so each is the one nearest the point before it,
	// starting from the departure airport.
	FString Departure = TEXT("KSFO");
	FParse::Value(FCommandLine::Get(), TEXT("Airport="), Departure);
	const FAirport* Dep = FAirportDatabase::Get().Find(Departure.ToUpper());
	double RefLat = Dep ? Dep->Lat : 0.0, RefLon = Dep ? Dep->Lon : 0.0;
	for (FString Part : Parts)
	{
		FWaypoint W;
		// NAME@6000 crosses at 6,000 ft, @6000A at or above and @6000B at or below; /250 limits the
		// speed to 250 kt until the waypoint, and /H holds there.
		TArray<FString> Tags;
		Part.ParseIntoArray(Tags, TEXT("/"));
		if (Tags.IsEmpty())
		{
			continue;
		}
		Part = Tags[0];
		for (int32 T = 1; T < Tags.Num(); ++T)
		{
			if (Tags[T].Equals(TEXT("H"), ESearchCase::IgnoreCase))
			{
				W.bHold = true;
			}
			else if (Tags[T].IsNumeric())
			{
				W.SpeedKts = FCString::Atod(*Tags[T]);
			}
		}
		FString Alt;
		if (Part.Split(TEXT("@"), &Part, &Alt))
		{
			Alt = Alt.ToUpper();
			if (Alt.EndsWith(TEXT("A")) || Alt.EndsWith(TEXT("B")))
			{
				W.AltKind = Alt.EndsWith(TEXT("A")) ? 'A' : 'B';
				Alt.LeftChopInline(1);
			}
			W.AltitudeFt = FCString::Atod(*Alt);
		}
		FString LatText, LonText;
		if (Part.Split(TEXT(","), &LatText, &LonText))
		{
			W.Lat = FCString::Atod(*LatText);
			W.Lon = FCString::Atod(*LonText);
			W.Name = FString::Printf(TEXT("%.2f,%.2f"), W.Lat, W.Lon);
		}
		else if (const FAirport* A = Part.Len() == 4 ? FAirportDatabase::Get().Find(Part.ToUpper()) : nullptr)
		{
			W.Lat = A->Lat;
			W.Lon = A->Lon;
			W.Name = A->Icao;
			W.bAirport = true;
			double Elev = 0;
			for (const FRunway& R : A->Runways)
			{
				Elev += (R.Ends[0].ElevationFt + R.Ends[1].ElevationFt) / (2.0 * A->Runways.Num());
			}
			W.ElevationFt = Elev;
		}
		else if (const FNavaid* N = FNavaidDatabase::Get().FindNearest(Part, RefLat, RefLon))
		{
			W.Lat = N->Lat;
			W.Lon = N->Lon;
			W.Name = N->Ident;
		}
		else
		{
			UE_LOG(LogAircraft, Warning, TEXT("Route: no airport or navaid called %s, skipped"), *Part);
			continue;
		}
		RefLat = W.Lat;
		RefLon = W.Lon;
		Out.Add(W);
	}
	return Out;
}

void AAircraftPawn::UpdateSound(float DeltaSeconds)
{
	if (!Sound)
	{
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	FFlightSoundState Out;
	for (int32 E = 0; E < 2 && E < FDM->EngineStates.Num(); ++E)
	{
		Out.N1[E] = float(GetEngineN1(E));
		Out.N2[E] = float(FDM->EngineStates[E].N2);
		// Without the systems model, an engine turning is taken to be lit.
		Out.bLit[E] = bSystems ? (!Systems.bCutoff[E] && Out.N2[E] > 15.0f) : Out.N2[E] > 15.0f;
		Out.bStarter[E] = bSystems && Systems.bStarter[E];
	}
	Out.bApu = bSystems && Systems.bApuRunning;
	Out.Reverse = bReverse ? 1.0f : 0.0f;
	Out.FanRpmAt100 = float(GetType().FanRpmAtFull);
	Out.FanBlades = GetType().FanBlades;
	Out.bPiston = GetType().bPiston;
	Out.IasKts = float(S.CalibratedAirSpeedKts);
	Out.GroundSpeedKts = float(S.GroundSpeedKts);
	Out.bOnGround = IsOnGround();
	// The gear takes about 10 s and the flaps move a degree or two a second.
	const double Gear = FDM->Gears.Num() ? FDM->Gears[0].NormalizedPosition : 1.0;
	const double Flap = S.FlapPosition;
	if (DeltaSeconds > 0.0f && LastGearPos >= 0.0)
	{
		Out.GearMoving = float(FMath::Clamp(FMath::Abs(Gear - LastGearPos) / DeltaSeconds / 0.08, 0.0, 1.0));
		Out.FlapsMoving = float(FMath::Clamp(FMath::Abs(Flap - LastFlapDeg) / DeltaSeconds / 1.0, 0.0, 1.0));
	}
	if (DeltaSeconds > 0.0f)
	{
		LastGearPos = Gear;
		LastFlapDeg = Flap;
	}
	Out.Volume = DeltaSeconds > 0.0f ? Volume : 0.0f;
	Out.bShaker = bShakerTone;
	Out.bClacker = bClackerTone;
	Out.Inside = (IsCockpitView() || (PaxCamera && PaxCamera->IsActive())) ? 1.0f : 0.0f;
	Sound->Update(Out);
}

void AAircraftPawn::UpdateFlightLog(float DeltaSeconds)
{
	const FAircraftState& S = FDM->AircraftState;
	const bool bMainsOn = FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel && G.IsBogey && !G.Name.Contains(TEXT("NOSE")); });
	// The landing rate is the sink rate of the last frame before the wheels touched.
	const double SinkBefore = LastSinkFpm;
	LastSinkFpm = -S.AltitudeRateFtps * 60.0;
	// A tail strike: the pitch passes the type's limit with a main wheel on the ground. One per
	// 10 s, so a long scrape counts once. -TailStrikeDeg= overrides the limit, for tests.
	double TailLimit = GetType().TailStrikeDeg;
	FParse::Value(FCommandLine::Get(), TEXT("TailStrikeDeg="), TailLimit);
	const double Now = GetWorld()->GetTimeSeconds();
	if (bMainsOn && S.LocalEulerAngles.Pitch > TailLimit && (TailStrikeTime < 0 || Now - TailStrikeTime > 10.0))
	{
		TailStrikeTime = Now;
		UE_LOG(LogAircraft, Display, TEXT("Tail strike at %.1f degrees pitch, %.0f kt"), S.LocalEulerAngles.Pitch, S.CalibratedAirSpeedKts);
		AppendFlightLog(TEXT("tailstrike"), Approach.bValid ? Approach.Name : FString(), LastSinkFpm, S.CalibratedAirSpeedKts, 0, 0);
	}
	// A change only counts once the old state has lasted 5 s, so bounces and the start don't log.
	if (bMainsOn == !bLogAirborne)
	{
		LogStateTime += DeltaSeconds;
		return;
	}
	if (bMainsOn && Sound)
	{
		Sound->Thump(float(SinkBefore));
	}
	const bool bLongEnough = LogStateTime > 5.0;
	LogStateTime = 0;
	bLogAirborne = !bMainsOn;
	if (!bLongEnough)
	{
		return;
	}
	if (bMainsOn)
	{
		LastLanding.Fpm = SinkBefore;
		LastLanding.Kts = S.CalibratedAirSpeedKts;
		LastLanding.Time = GetWorld()->GetTimeSeconds();
		LastLanding.Runway = Approach.bValid ? Approach.Name : FString();
		const FRunwayPosition P = Approach.bValid ? RunwayPosition() : FRunwayPosition{ 0, 0, 0 };
		LastLanding.Along = P.Along;
		LastLanding.Cross = P.Cross;
		LastLanding.bOnRunway = Approach.bValid && P.Along > -50.0 && P.Along < Approach.LengthM;
		// 600 fpm (10 ft/s) is where airliner makers call for a hard landing inspection.
		const bool bHard = LastLanding.Fpm >= 600.0;
		UE_LOG(LogAircraft, Display, TEXT("Landed%s at %.0f fpm, %.0f kt%s"), LastLanding.bOnRunway ? *(TEXT(" on ") + LastLanding.Runway) : TEXT(""), LastLanding.Fpm, LastLanding.Kts,
			bHard ? TEXT(", a hard landing") : TEXT(""));
		AppendFlightLog(bHard ? TEXT("hardlanding") : TEXT("landing"), LastLanding.bOnRunway ? LastLanding.Runway : FString(), LastLanding.Fpm, LastLanding.Kts,
			LastLanding.bOnRunway ? P.Along : 0.0, LastLanding.bOnRunway ? P.Cross : 0.0);
	}
	else
	{
		AppendFlightLog(TEXT("takeoff"), Approach.bValid ? Approach.Name : FString(), -1, S.CalibratedAirSpeedKts, 0, 0);
	}
}

void AAircraftPawn::AppendFlightLog(const FString& Event, const FString& Runway, double SinkFpm, double Kts, double Along, double Cross)
{
	const FAircraftState& S = FDM->AircraftState;
	const FString When = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"));
	const bool bLanding = Event != TEXT("takeoff") && Event != TEXT("tailstrike");
	const FString Row = FString::Printf(TEXT("%s,%s,%s,%.6f,%.6f,%s,%.0f,%s,%s\n"), *When, *Event, *Runway, S.Latitude, S.Longitude,
		SinkFpm >= 0 && Event != TEXT("takeoff") ? *FString::Printf(TEXT("%.0f"), SinkFpm) : TEXT(""), Kts,
		bLanding ? *FString::Printf(TEXT("%.0f"), Along) : TEXT(""), bLanding ? *FString::Printf(TEXT("%.1f"), Cross) : TEXT(""));
	const FString Path = FPaths::ProjectSavedDir() / TEXT("FlightLog.csv");
	if (!FPaths::FileExists(Path))
	{
		FFileHelper::SaveStringToFile(TEXT("time,event,runway,lat,lon,sink_fpm,ias_kt,past_threshold_m,off_centreline_m\n"), *Path);
	}
	FFileHelper::SaveStringToFile(Row, *Path, FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
}

void AAircraftPawn::OnTaxiRoute()
{
	// Pressed again with a route showing, it clears it.
	if (!TaxiPath.IsEmpty())
	{
		TaxiPath.Reset();
		TaxiText.Reset();
		return;
	}
	if (const AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		// After a landing the route goes to a gate, before it to the departure runway.
		const double Lat = FDM->AircraftState.Latitude, Lon = FDM->AircraftState.Longitude;
		if (LastLanding.Time >= 0 || FParse::Param(FCommandLine::Get(), TEXT("TaxiToGate")))
		{
			Mode->PlanTaxiToGate(Lat, Lon, TaxiPath, TaxiText);
		}
		else
		{
			Mode->PlanTaxi(Lat, Lon, TaxiPath, TaxiText);
		}
	}
}

void AAircraftPawn::OnLnavToggle()
{
	if (AP.bLnav)
	{
		AP.bLnav = false;
		UE_LOG(LogAircraft, Display, TEXT("LNAV off"));
		return;
	}
	if (Route.IsEmpty())
	{
		UE_LOG(LogAircraft, Display, TEXT("No route for LNAV (start with -Route=)"));
		return;
	}
	if (!AP.bOn)
	{
		OnAutopilotToggle();
		if (!AP.bOn)
		{
			return;
		}
	}
	// The first leg runs from here, to the first waypoint that isn't almost overhead.
	const FAircraftState& S = FDM->AircraftState;
	LegStartLat = S.Latitude;
	LegStartLon = S.Longitude;
	double Brg;
	ActiveWp = 0;
	while (ActiveWp < Route.Num() - 1 && GreatCircle(S.Latitude, S.Longitude, Route[ActiveWp].Lat, Route[ActiveWp].Lon, Brg) < 3000.0)
	{
		++ActiveWp;
	}
	AP.bLnav = true;
	AP.bApproach = false;
	if (Route[ActiveWp].AltitudeFt >= 0)
	{
		AP.AltitudeFt = Route[ActiveWp].AltitudeFt;
	}
	UE_LOG(LogAircraft, Display, TEXT("LNAV on: direct %s"), *Route[ActiveWp].Name);
}

void AAircraftPawn::OnMenu()
{
	if (AFlightSimGameMode* Mode = GetWorld()->GetAuthGameMode<AFlightSimGameMode>())
	{
		Mode->ReturnToMenu();
	}
}

void AAircraftPawn::OnVnavToggle()
{
	if (AP.bVnav)
	{
		AP.bVnav = false;
		TopOfDescentM = -1;
		UE_LOG(LogAircraft, Display, TEXT("VNAV off, holding %.0f ft"), AP.AltitudeFt);
		return;
	}
	if (!AP.bLnav)
	{
		OnLnavToggle();
		if (!AP.bLnav)
		{
			return;
		}
	}
	// The cruise altitude: -Cruise= (feet, or FL350), else the highest altitude in the route, else the one the autopilot holds now.
	FString Cruise;
	double Ft = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("Cruise="), Cruise))
	{
		Ft = Cruise.StartsWith(TEXT("FL"), ESearchCase::IgnoreCase) ? FCString::Atod(*Cruise.Mid(2)) * 100.0 : FCString::Atod(*Cruise);
	}
	for (const FWaypoint& W : Route)
	{
		if (Ft <= 0 || Cruise.IsEmpty())
		{
			Ft = FMath::Max(Ft, W.AltitudeFt);
		}
	}
	AP.CruiseFt = Ft > 0 ? Ft : AP.AltitudeFt;
	AP.bVnav = true;
	UE_LOG(LogAircraft, Display, TEXT("VNAV on, cruise %.0f ft"), AP.CruiseFt);
}

double AAircraftPawn::DistanceAlongRouteM(int32 K) const
{
	if (!Route.IsValidIndex(ActiveWp) || K < ActiveWp)
	{
		return 0;
	}
	const FAircraftState& S = FDM->AircraftState;
	double Brg;
	double D = GreatCircle(S.Latitude, S.Longitude, Route[ActiveWp].Lat, Route[ActiveWp].Lon, Brg);
	for (int32 J = ActiveWp; J < K && J + 1 < Route.Num(); ++J)
	{
		D += GreatCircle(Route[J].Lat, Route[J].Lon, Route[J + 1].Lat, Route[J + 1].Lon, Brg);
	}
	return D;
}

void AAircraftPawn::UpdateVnav()
{
	if (!Route.IsValidIndex(ActiveWp))
	{
		AP.bVnav = false;
		TopOfDescentM = -1;
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	const double AltFt = S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;
	// 3 degrees is 318 ft per nautical mile. Aim 10 s ahead, so the altitude hold, which lags a
	// moving target, stays on the path.
	constexpr double FtPerM = 318.0 / 1852.0;
	const double Lead = FMath::Max(S.GroundSpeedKts, 100.0) * 0.514444 * 10.0;
	double Target = AP.CruiseFt;
	double Tod = DBL_MAX;
	double Floor = 0;
	for (int32 K = ActiveWp; K < Route.Num(); ++K)
	{
		const FWaypoint& W = Route[K];
		// A destination airport without an altitude is crossed 1,500 ft above the field.
		const double At = W.AltitudeFt >= 0 ? W.AltitudeFt : (W.bAirport && K == Route.Num() - 1 ? W.ElevationFt + 1500.0 : -1.0);
		if (At < 0)
		{
			continue;
		}
		if (W.AltKind == 'A')
		{
			Floor = FMath::Max(Floor, At);   // at or above: no path down to it, only a floor
			continue;
		}
		if (W.AltKind == 'B' && K == ActiveWp)
		{
			Target = FMath::Min(Target, At);   // at or below: the climb stops under it until it is passed
		}
		const double D = DistanceAlongRouteM(K);
		Target = FMath::Min(Target, At + FMath::Max(D - Lead, 0.0) * FtPerM);
		if (At < AP.CruiseFt)
		{
			Tod = FMath::Min(Tod, D - (AP.CruiseFt - At) / FtPerM);
		}
		// A climb to the active waypoint's altitude levels off there rather than going on up.
		if (K == ActiveWp && At >= AltFt - 200.0)
		{
			Target = FMath::Min(Target, At);
		}
	}
	Target = FMath::Max(Target, FMath::Min(Floor, AP.CruiseFt));
	TopOfDescentM = Tod < DBL_MAX ? Tod : -1;
	static double NextVnavLog = 0;
	if (GetWorld()->GetTimeSeconds() >= NextVnavLog)
	{
		NextVnavLog = GetWorld()->GetTimeSeconds() + 20.0;
		UE_LOG(LogAircraft, Display, TEXT("VNAV to %s (%.1f nm), target %.0f ft, cruise %.0f, T/D %.1f nm, last %s %.1f nm at %.0f"),
			*Route[ActiveWp].Name, DistanceAlongRouteM(ActiveWp) / 1852.0, Target, AP.CruiseFt, TopOfDescentM / 1852.0,
			*Route.Last().Name, DistanceAlongRouteM(Route.Num() - 1) / 1852.0, Route.Last().bAirport ? Route.Last().ElevationFt + 1500.0 : Route.Last().AltitudeFt);
	}
	AP.AltitudeFt = FMath::Clamp(FMath::RoundToDouble(Target / 10.0) * 10.0, 0.0, 45000.0);
}

void AAircraftPawn::UpdateLnav()
{
	if (!Route.IsValidIndex(ActiveWp))
	{
		AP.bLnav = false;
		HoldPhase = 0;
		return;
	}
	if (HoldPhase > 0)
	{
		UpdateHold();
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	const FWaypoint& To = Route[ActiveWp];
	double LegCrs, StartBrg, ToBrg;
	GreatCircle(LegStartLat, LegStartLon, To.Lat, To.Lon, LegCrs);
	const double FromStart = GreatCircle(LegStartLat, LegStartLon, S.Latitude, S.Longitude, StartBrg);
	const double ToGo = GreatCircle(S.Latitude, S.Longitude, To.Lat, To.Lon, ToBrg);
	// The course along the great circle changes as it goes, so steer by the bearing the leg has
	// here: the course from the start bent by how far along it the aircraft is.
	double HereCrs;
	GreatCircle(S.Latitude, S.Longitude, To.Lat, To.Lon, HereCrs);
	const double Xtk = FromStart * FMath::Sin(FMath::DegreesToRadians(StartBrg - LegCrs));   // + right of the leg
	const double LocalCrs = FMath::Fmod(HereCrs + FMath::RadiansToDegrees(FMath::Atan2(Xtk, FMath::Max(ToGo, 1.0))) + 360.0, 360.0);
	// L1 guidance (Park, Deyst and How): steer for the point on the leg L1 metres away, which also
	// flies a smooth arc onto each new leg. The heading hold banks 1.2 degrees per degree of error,
	// and with that gain L1 = 4 V^2 / (1.2 g) damps the approach to the leg critically.
	const double Gs = FMath::Max(S.GroundSpeedKts * 0.514444, 50.0);
	const double L1 = FMath::Max(1500.0, 4.0 * Gs * Gs / (1.2 * 9.81));
	const double Ahead = FMath::Sqrt(FMath::Max(L1 * L1 - Xtk * Xtk, 0.0));
	const double Intercept = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Xtk, Ahead)), -60.0, 60.0);
	const double TrackCmd = LocalCrs - Intercept;
	// Fly a track, not a heading: take off the drift the wind gives.
	const FVector& V = S.VelocityNEDfps;
	const double Heading = S.LocalEulerAngles.Yaw;
	const double Drift = V.Size2D() > 30.0 ? FMath::FindDeltaAngleDegrees(Heading, FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X))) : 0.0;
	AP.HeadingDeg = FMath::Fmod(TrackCmd - Drift + 720.0, 360.0);

	// Turn before the waypoint by the distance a 25 degree bank needs to roll out on the next leg.
	const double Radius = Gs * Gs / (9.81 * FMath::Tan(FMath::DegreesToRadians(25.0)));
	double Lead = 500.0;
	if (Route.IsValidIndex(ActiveWp + 1))
	{
		double NextCrs;
		GreatCircle(To.Lat, To.Lon, Route[ActiveWp + 1].Lat, Route[ActiveWp + 1].Lon, NextCrs);
		const double Turn = FMath::Abs(FMath::FindDeltaAngleDegrees(LegCrs, NextCrs));
		// Near reversals would start the turn miles early and cut the corner, so the lead stops
		// growing at 120 degrees and 8 km and the rest of the turn overshoots a little.
		Lead = FMath::Max(Lead, FMath::Min(8000.0, 1.4 * Radius * FMath::Tan(FMath::DegreesToRadians(FMath::Min(Turn, 120.0) / 2.0))));
	}
	if (To.bHold)
	{
		Lead = 400.0;   // a hold starts over the fix
	}
	if (ToGo < Lead && To.bHold)
	{
		HoldInboundDeg = LegCrs;
		HoldPhase = 1;
		UE_LOG(LogAircraft, Display, TEXT("HOLD: entering at %s, inbound course %.0f, right turns"), *To.Name, HoldInboundDeg);
		UpdateHold();
		return;
	}
	if (ToGo < Lead)
	{
		LegStartLat = To.Lat;
		LegStartLon = To.Lon;
		++ActiveWp;
		if (!Route.IsValidIndex(ActiveWp))
		{
			AP.bLnav = false;
			AP.HeadingDeg = FMath::RoundToDouble(FMath::Fmod(Heading + 360.0, 360.0));
			UE_LOG(LogAircraft, Display, TEXT("LNAV: passed %s, the end of the route; holding heading %.0f"), *To.Name, AP.HeadingDeg);
			return;
		}
		if (Route[ActiveWp].AltitudeFt >= 0 && !AP.bVnav)
		{
			AP.AltitudeFt = Route[ActiveWp].AltitudeFt;
		}
		UE_LOG(LogAircraft, Display, TEXT("LNAV: passed %s, now to %s"), *To.Name, *Route[ActiveWp].Name);
	}
}

void AAircraftPawn::UpdateHold()
{
	// A standard holding pattern flown as headings: a right turn to the outbound heading, a leg of
	// one minute (1.5 above 14,000 ft) measured as distance at the present ground speed, a right turn
	// back, then LNAV's leg guidance onto the inbound course to the fix, where it starts again.
	const FAircraftState& S = FDM->AircraftState;
	const double Heading = S.LocalEulerAngles.Yaw;
	const double Out = FMath::Fmod(HoldInboundDeg + 180.0, 360.0);
	const FWaypoint& Fix = Route[ActiveWp];
	if (HoldPhase == 1)
	{
		// Turning outbound: through 90 degrees right first, so the 180 goes the right way.
		const double Off = FMath::FindDeltaAngleDegrees(Heading, Out);
		AP.HeadingDeg = FMath::Abs(Off) > 100.0 ? FMath::Fmod(HoldInboundDeg + 90.0, 360.0) : Out;
		if (FMath::Abs(Off) < 5.0)
		{
			HoldPhase = 2;
			HoldOutLat = S.Latitude;
			HoldOutLon = S.Longitude;
			UE_LOG(LogAircraft, Display, TEXT("HOLD: outbound %.0f"), Out);
		}
		return;
	}
	if (HoldPhase == 2)
	{
		AP.HeadingDeg = Out;
		double Brg;
		const double Leg = FMath::Max(S.GroundSpeedKts, 120.0) * 0.514444 * (S.AltitudeASLFt > 14000.0 ? 90.0 : 60.0);
		if (GreatCircle(HoldOutLat, HoldOutLon, S.Latitude, S.Longitude, Brg) >= Leg)
		{
			HoldPhase = 3;
		}
		return;
	}
	// Turning inbound: right through the outbound heading's right side, then join the inbound leg,
	// which starts 20 km out from the fix along the inbound course.
	const double Off = FMath::FindDeltaAngleDegrees(Heading, HoldInboundDeg);
	AP.HeadingDeg = FMath::Abs(Off) > 100.0 ? FMath::Fmod(HoldInboundDeg + 270.0, 360.0) : HoldInboundDeg;
	if (FMath::Abs(Off) < 30.0)
	{
		const double Back = FMath::DegreesToRadians(HoldInboundDeg + 180.0);
		LegStartLat = Fix.Lat + 20000.0 * FMath::Cos(Back) / 111320.0;
		LegStartLon = Fix.Lon + 20000.0 * FMath::Sin(Back) / (111320.0 * FMath::Max(0.1, FMath::Cos(FMath::DegreesToRadians(Fix.Lat))));
		HoldPhase = 0;
		UE_LOG(LogAircraft, Display, TEXT("HOLD: inbound to %s%s"), *Fix.Name, Fix.bHold ? TEXT("") : TEXT(", leaving the hold at the fix"));
	}
}

void AAircraftPawn::Thunder(float DistanceKm) const
{
	if (Sound)
	{
		Sound->Thunder(DistanceKm);
	}
}

int32 AAircraftPawn::GetRunwayCondition()
{
	FString C;
	if (FParse::Value(FCommandLine::Get(), TEXT("RunwayCondition="), C))
	{
		C = C.ToLower();
		return C == TEXT("wet") ? 1 : C == TEXT("snow") ? 2 : C == TEXT("ice") ? 3 : 0;
	}
	const FString& P = FlightWeather::Precip();
	// Freezing rain or drizzle glazes the runway; snow, snow grains and ice pellets cover it.
	if (P.Contains(TEXT("FZ")))
	{
		return 3;
	}
	if (P.Contains(TEXT("SN")) || P.Contains(TEXT("SG")) || P.Contains(TEXT("PL")))
	{
		return 2;
	}
	return P.Contains(TEXT("RA")) || P.Contains(TEXT("DZ")) || P.Contains(TEXT("TS")) || P.Contains(TEXT("SH")) ? 1 : 0;
}

FString AAircraftPawn::RunwayConditionText()
{
	static const TCHAR* Names[] = { TEXT(""), TEXT("wet"), TEXT("snow"), TEXT("ice") };
	return Names[GetRunwayCondition()];
}

FString AAircraftPawn::BrakingActionText()
{
	static const TCHAR* Names[] = { TEXT("good"), TEXT("good to medium"), TEXT("medium to poor"), TEXT("poor") };
	return Names[GetRunwayCondition()];
}

void AAircraftPawn::UpdateRunwayCondition(float DeltaSeconds)
{
	// Applied at the start and every 5 s after, in case JSBSim's ground model is reset.
	if ((SurfaceClock -= DeltaSeconds) > 0 && SurfaceApplied == GetRunwayCondition())
	{
		return;
	}
	SurfaceClock = 5.0;
	const int32 C = GetRunwayCondition();
	// Friction against dry pavement, from the braking-action bands airports report (a wet runway
	// gives about 60% of the dry friction, compacted snow about 35%, ice about 15%); snow also
	// drags on the wheels.
	static const double Static[] = { 1.0, 0.6, 0.35, 0.15 };
	static const double Rolling[] = { 1.0, 1.0, 2.0, 1.0 };
	FString Out;
	FDM->CommandConsole(TEXT("ground/static-friction-factor"), FString::SanitizeFloat(Static[C]), Out);
	FDM->CommandConsole(TEXT("ground/rolling_friction-factor"), FString::SanitizeFloat(Rolling[C]), Out);
	if (SurfaceApplied != C)
	{
		UE_LOG(LogAircraft, Display, TEXT("Runway condition %s: friction factor %.2f, rolling %.1f (read back %.2f)"), C ? *RunwayConditionText() : TEXT("dry"), Static[C], Rolling[C],
			ReadProperty(TEXT("ground/static-friction-factor")));
	}
	SurfaceApplied = C;
}

void AAircraftPawn::GoAround()
{
	const FAircraftState& S = FDM->AircraftState;
	const double FieldFt = GetIndicatedAltFt() - S.AltitudeAGLFt;
	AP.bApproach = false;
	AP.bGlideslope = false;
	AP.bFlare = false;
	AP.bLnav = false;
	AP.HeadingDeg = FMath::RoundToDouble(FMath::Fmod(S.LocalEulerAngles.Yaw + 360.0, 360.0));
	AP.AltitudeFt = FMath::RoundToDouble((FieldFt + 3000.0) / 100.0) * 100.0;
	AP.SpeedKts = FMath::Max(AP.SpeedKts, GetType().ApproachKts + 20.0);
	// One flap step up for the climb, as the go-around flaps.
	FlapDetent = FMath::Max(0, FlapDetent - 1);
	if (Plan.IsValid() && (Flight == EFlight::Final || Flight == EFlight::Vectors))
	{
		Flight = EFlight::Vectors;
		VectorStep = 0;
		LastVectorHdg = -1;
	}
	UE_LOG(LogAircraft, Display, TEXT("Go-around: heading %.0f, climbing to %.0f ft"), AP.HeadingDeg, AP.AltitudeFt);
}

TArray<FTrafficInfo> AAircraftPawn::GetAllTraffic() const
{
	TArray<FTrafficInfo> Out;
	AAircraftPawn* Self = const_cast<AAircraftPawn*>(this);
	if (!TcasTraffic.IsValid())
	{
		for (TActorIterator<ATrafficActor> It(GetWorld()); It; ++It)
		{
			Self->TcasTraffic = *It;
		}
	}
	if (!TcasCruise.IsValid())
	{
		for (TActorIterator<ACruiseTrafficActor> It(GetWorld()); It; ++It)
		{
			Self->TcasCruise = *It;
		}
	}
	if (TcasTraffic.IsValid())
	{
		Out = TcasTraffic->GetTraffic();
	}
	if (TcasCruise.IsValid())
	{
		Out.Append(TcasCruise->GetTraffic());
	}
	return Out;
}

void AAircraftPawn::UpdateTcas()
{
	// TCAS II, simplified: twice a second, the range and height of each intruder and how fast they
	// close give tau, the time to the closest point. A traffic advisory comes with tau under 40 s and
	// the heights at that point within 850 ft, a resolution advisory with tau under 25 s and 600 ft:
	// climb if the intruder will be below, descend if above, at 1,500 fpm. Below 1,000 ft above the
	// ground it gives traffic advisories only, and the transponder at TA ONLY gives no RAs.
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < TcasNext || GetType().bPiston)
	{
		return;
	}
	TcasNext = Now + 0.5;
	const FAircraftState& S = FDM->AircraftState;
	const FString Xpdr = GetCockpitPositionNameOn(TEXT("TRANSPONDER"), TEXT("XPDR MODE"));
	const bool bOn = Xpdr.IsEmpty() || Xpdr.StartsWith(TEXT("TA"));
	const bool bRaAllowed = bOn && Xpdr != TEXT("TA ONLY") && S.AltitudeAGLFt > 1000.0 && !IsOnGround();
	const double MyFt = S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;
	const double MyVsFpm = S.AltitudeRateFtps * 60.0;
	TMap<FString, FVector> Seen;
	TcasLevels.Reset();
	int32 Worst = 0;
	double WorstAbove = 0;
	FString WorstName;
	for (const FTrafficInfo& T : GetAllTraffic())
	{
		if (!bOn || T.bOnGround || IsOnGround())
		{
			continue;
		}
		double Brg;
		const double R = GreatCircle(S.Latitude, S.Longitude, T.Lat, T.Lon, Brg);
		const double Above = T.AltitudeFt - MyFt;
		Seen.Add(T.Callsign, FVector(R, T.AltitudeFt, Now));
		const FVector* Prev = TcasPrev.Find(T.Callsign);
		if (!Prev || R > 15.0 * 1852.0 || FMath::Abs(Above) > 3000.0)
		{
			continue;
		}
		const double Span = FMath::Max(Now - Prev->Z, 0.1);
		const double RangeRate = (R - Prev->X) / Span;             // m/s, negative closing
		const double TheirVs = (T.AltitudeFt - Prev->Y) / Span * 60.0;
		const double Tau = RangeRate < -5.0 ? R / -RangeRate : (R < 900.0 ? 0.0 : 1e9);
		const double AboveAtCpa = Above + (TheirVs - MyVsFpm) / 60.0 * FMath::Min(Tau, 60.0);
		int32 Level = 0;
		if (Tau < 40.0 && (FMath::Abs(AboveAtCpa) < 850.0 || FMath::Abs(Above) < 850.0))
		{
			Level = 1;
			if (bRaAllowed && Tau < 25.0 && (FMath::Abs(AboveAtCpa) < 600.0 || FMath::Abs(Above) < 600.0))
			{
				Level = 2;
			}
		}
		TcasLevels.Add(T.Callsign, Level);
		if (Level > Worst)
		{
			Worst = Level;
			WorstAbove = TcasRa != 0 ? -TcasRa : AboveAtCpa;   // an RA keeps its sense once given
			WorstName = T.Callsign;
		}
	}
	TcasPrev = MoveTemp(Seen);
	const bool bTa = Worst >= 1;
	if (bTa && !bTcasTa)
	{
		UE_LOG(LogAircraft, Display, TEXT("TCAS: TRAFFIC, %s"), *WorstName);
	}
	bTcasTa = bTa;
	const int32 Ra = Worst == 2 ? (WorstAbove > 0 ? -1 : 1) : 0;
	if (Ra != TcasRa)
	{
		if (Ra != 0)
		{
			UE_LOG(LogAircraft, Display, TEXT("TCAS RA: %s, %s at %.0f ft"), Ra > 0 ? TEXT("CLIMB") : TEXT("DESCEND"), *WorstName, MyFt);
		}
		else
		{
			TcasClearUntil = Now + 4.0;
			UE_LOG(LogAircraft, Display, TEXT("TCAS: clear of conflict at %.0f ft"), MyFt);
		}
		TcasRa = Ra;
	}
}

bool AAircraftPawn::DirectTo(const FString& NameIn)
{
	const FString Name = NameIn.TrimStartAndEnd().ToUpper();
	if (Name.IsEmpty())
	{
		return false;
	}
	const FAircraftState& S = FDM->AircraftState;
	int32 K = INDEX_NONE;
	for (int32 J = FMath::Max(0, ActiveWp); J < Route.Num(); ++J)
	{
		if (Route[J].Name.Equals(Name, ESearchCase::IgnoreCase))
		{
			K = J;
			break;
		}
	}
	if (K == INDEX_NONE)
	{
		// Not on the route: the nearest navaid or airport of that name, put in ahead of the active waypoint.
		FWaypoint W;
		if (const FAirport* A = Name.Len() == 4 ? FAirportDatabase::Get().Find(Name) : nullptr)
		{
			W.Lat = A->Lat;
			W.Lon = A->Lon;
			W.Name = A->Icao;
		}
		else if (const FNavaid* N = FNavaidDatabase::Get().FindNearest(Name, S.Latitude, S.Longitude))
		{
			W.Lat = N->Lat;
			W.Lon = N->Lon;
			W.Name = N->Ident;
		}
		else
		{
			UE_LOG(LogAircraft, Display, TEXT("Direct to %s: no such waypoint, navaid or airport"), *Name);
			return false;
		}
		K = FMath::Clamp(ActiveWp, 0, Route.Num());
		Route.Insert(W, K);
		if (Plan.IsValid() && Plan->ArrivalFix >= K)
		{
			++Plan->ArrivalFix;
		}
	}
	ActiveWp = K;
	LegStartLat = S.Latitude;
	LegStartLon = S.Longitude;
	HoldPhase = 0;
	if (!AP.bLnav && AP.bOn)
	{
		AP.bLnav = true;
		AP.bApproach = false;
	}
	UE_LOG(LogAircraft, Display, TEXT("Direct to %s"), *Route[K].Name);
	return true;
}

void AAircraftPawn::SetHoldAtActive(bool bHold)
{
	if (Route.IsValidIndex(ActiveWp))
	{
		Route[ActiveWp].bHold = bHold;
		UE_LOG(LogAircraft, Display, TEXT("HOLD: %s %s"), bHold ? TEXT("hold at") : TEXT("leave the hold at"), *Route[ActiveWp].Name);
	}
}

bool AAircraftPawn::ChangeArrivalRunway(const FString& IdentIn)
{
	const FString Ident = IdentIn.TrimStartAndEnd().ToUpper();
	const FAirport* A = Plan.IsValid() ? FAirportDatabase::Get().Find(Plan->To) : nullptr;
	for (int32 R = 0; A && R < A->Runways.Num(); ++R)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			const FRunway& Rwy = A->Runways[R];
			if (!Rwy.Ends[E].Ident.Equals(Ident, ESearchCase::IgnoreCase))
			{
				continue;
			}
			Plan->ArrRunway = R;
			Plan->ArrEnd = E;
			Plan->ArrIdent = Rwy.Ends[E].Ident;
			Plan->ThrLat = Rwy.Ends[E].Lat;
			Plan->ThrLon = Rwy.Ends[E].Lon;
			double Crs;
			GreatCircle(Rwy.Ends[E].Lat, Rwy.Ends[E].Lon, Rwy.Ends[1 - E].Lat, Rwy.Ends[1 - E].Lon, Crs);
			Plan->CourseDeg = Crs;
			Approach.bValid = false;   // the approach is looked up again for the new runway
			if (AP.bApproach && !AP.bGlideslope)
			{
				AP.bApproach = false;
			}
			UE_LOG(LogAircraft, Display, TEXT("Arrival runway now %s %s"), *Plan->To, *Plan->ArrIdent);
			return true;
		}
	}
	UE_LOG(LogAircraft, Display, TEXT("Arrival runway %s: not at the destination"), *Ident);
	return false;
}

FString AAircraftPawn::ArrivalApproachKind() const
{
	const FAirport* A = Plan.IsValid() ? FAirportDatabase::Get().Find(Plan->To) : nullptr;
	return A && A->Runways.IsValidIndex(Plan->ArrRunway) && AFlightSimGameMode::IsRnavOnly(*A, A->Runways[Plan->ArrRunway]) ? TEXT("RNAV") : TEXT("ILS");
}

double AAircraftPawn::GetVnavSpeedLimitKts() const
{
	if (!AP.bVnav || AP.bApproach || GetType().bPiston)
	{
		return 0.0;
	}
	double Limit = 0.0;
	if (Route.IsValidIndex(ActiveWp) && Route[ActiveWp].SpeedKts > 0)
	{
		Limit = Route[ActiveWp].SpeedKts;
	}
	// 250 kt below 10,000 ft, the rule in most of the world.
	if (GetIndicatedAltFt() < 10000.0)
	{
		Limit = Limit > 0 ? FMath::Min(Limit, 250.0) : 250.0;
	}
	return Limit;
}

FString AAircraftPawn::ConstraintText(const FWaypoint& W)
{
	FString Out;
	if (W.AltitudeFt >= 0)
	{
		Out = W.AltitudeFt >= 18000.0 ? FString::Printf(TEXT("FL%03.0f"), W.AltitudeFt / 100.0) : FString::Printf(TEXT("%.0f"), W.AltitudeFt);
		if (W.AltKind)
		{
			Out.AppendChar(TCHAR(W.AltKind));
		}
	}
	if (W.SpeedKts > 0)
	{
		Out += FString::Printf(TEXT("%s/%.0f"), Out.IsEmpty() ? TEXT("") : TEXT(" "), W.SpeedKts);
	}
	if (W.bHold)
	{
		Out += Out.IsEmpty() ? TEXT("HOLD") : TEXT(" HOLD");
	}
	return Out;
}

void AAircraftPawn::UpdateAutopilot(float DeltaSeconds)
{
	if (!AP.bOn)
	{
		return;
	}
	if (AP.bVnav && !AP.bApproach)
	{
		UpdateVnav();
	}
	const FAircraftState& S = FDM->AircraftState;
	const double Pitch = S.LocalEulerAngles.Pitch, Roll = S.LocalEulerAngles.Roll;
	const double Heading = FMath::Fmod(S.LocalEulerAngles.Yaw + 360.0, 360.0);
	const double PitchRate = FMath::RadiansToDegrees(S.EulerRates.Y), RollRate = FMath::RadiansToDegrees(S.EulerRates.X);
	const double YawRate = FMath::RadiansToDegrees(S.EulerRates.Z);
	const double GroundSpeed = S.GroundSpeedKts * 0.514444;
	const double SinkRate = -S.AltitudeRateFtps * 0.3048;
	const bool bApp = AP.bApproach && Approach.bValid;
	const FRunwayPosition P = bApp ? RunwayPosition() : FRunwayPosition{ 0, 0, 1e6 };
	if (bApp)
	{
		CrossRate = bApFirstTick ? 0.0 : FMath::Lerp(CrossRate, (P.Cross - LastCross) / FMath::Max(DeltaSeconds, 1e-3), 0.2);
		LastCross = P.Cross;
	}
	bApFirstTick = false;

	const bool bMainsOn = FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel && G.IsBogey && !G.Name.Contains(TEXT("NOSE")); });
	if (bApp && AP.bFlare && bMainsOn && !AP.bRollout)
	{
		AP.bRollout = true;
		bNoseDown = false;
	}

	if (AP.bRollout)
	{
		// Lower the nose, raise the speedbrake, brake once the nosewheel is down and steer the
		// centreline with the rudder and nosewheel. Hand back at 30 kt.
		FDM->Commands.SpeedBrake = 1.0;
		PitchHold = FMath::Max(-1.0, FMath::Min(PitchHold, Pitch) - 1.5 * DeltaSeconds);
		Elevator = bNoseDown ? 0.0 : FMath::Clamp(-0.12 * (PitchHold - Pitch) + 0.15 * PitchRate, -1.0, 1.0);
		bNoseDown |= FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel && G.Name.Contains(TEXT("NOSE")); });
		bBrakesHeld = bNoseDown;
		// Jets: reverse thrust from touchdown to 60 kt, then stowed and idle, as crews fly it.
		if (!GetType().bPiston)
		{
			if (!bReverse && S.GroundSpeedKts > 60.0)
			{
				Throttle = 0;
				OnReverseToggle();
				if (bReverse)
				{
					UE_LOG(LogAircraft, Display, TEXT("Autoland: reversers deployed at %.0f kt"), S.GroundSpeedKts);
				}
			}
			else if (bReverse && S.GroundSpeedKts <= 60.0)
			{
				Throttle = 0;
				OnReverseToggle();
				UE_LOG(LogAircraft, Display, TEXT("Autoland: reversers stowed at %.0f kt"), S.GroundSpeedKts);
			}
			Throttle = bReverse ? 0.7 : 0.0;
		}
		else
		{
			Throttle = 0;
		}
		const double HeadingCmd = Approach.HeadingDeg - FMath::Clamp(0.5 * P.Cross + 1.5 * CrossRate, -5.0, 5.0);
		Rudder = YawToHeading(FMath::FindDeltaAngleDegrees(Heading, HeadingCmd), 3.0, YawRate, DeltaSeconds);
		Aileron = FMath::Clamp(-0.05 * Roll - 0.1 * RollRate, -1.0, 1.0);
		if (S.GroundSpeedKts < 30.0)
		{
			AP = FAutopilot{ false, false, false, false, false, false, AP.HeadingDeg, AP.AltitudeFt, AP.SpeedKts };
			bBrakesHeld = false;
			UE_LOG(LogAircraft, Display, TEXT("Autoland complete, autopilot off at 30 kt"));
		}
		return;
	}

	// Vertical: a sink rate to fly, held with pitch. Altitude hold climbs or descends at up to
	// about 2,000 fpm. The glideslope is captured once the aircraft is within 10 m below to 30 m
	// above it (normally from below, holding altitude) with the localizer nearly centred, then
	// followed down to the flare at 17 m, which asks for a sink rate that shrinks with height and
	// keeps the pitch under 7.5 degrees, clear of a tail strike.
	const double Tan3 = FMath::Tan(FMath::DegreesToRadians(3.0));
	const double PathHeight = FMath::Max(0.0, 305.0 - P.Along) * Tan3;
	if (bApp && !AP.bGlideslope && P.Along < 0 && P.Height > PathHeight - 10.0 && P.Height < PathHeight + 30.0 && FMath::Abs(P.Cross) < 0.05 * -P.Along + 100.0)
	{
		AP.bGlideslope = true;
		UE_LOG(LogAircraft, Display, TEXT("Glideslope captured %.0f m out"), -P.Along);
	}
	AP.bFlare = AP.bFlare || (AP.bGlideslope && P.Height < 17.0);
	const double AltitudeFt = GetIndicatedAltFt();   // the autopilot holds the altimeter's reading
	double SinkCmd;
	if (AP.bFlare)
	{
		SinkCmd = FMath::Max(0.6, 0.22 * P.Height);
	}
	else if (AP.bGlideslope)
	{
		SinkCmd = FMath::Clamp(GroundSpeed * Tan3 - 0.15 * (PathHeight - P.Height), 0.0, 8.0);
	}
	else if (TcasRa != 0)
	{
		SinkCmd = -TcasRa * 1500.0 * 0.3048 / 60.0;   // TCAS RA mode: 1,500 fpm the way the advisory says
	}
	else
	{
		SinkCmd = FMath::Clamp(-(AP.AltitudeFt - AltitudeFt) * 0.3048 * 0.1, -10.0, 10.0);
	}
	const double SinkErr = SinkRate - SinkCmd;   // positive: sinking too fast
	PitchHold = FMath::Clamp(PitchHold + (AP.bFlare ? 1.0 : 0.4) * SinkErr * DeltaSeconds, -10.0, AP.bFlare ? 7.5 : 15.0);
	const double PitchCmd = FMath::Clamp(PitchHold + (AP.bFlare ? 2.0 : 1.0) * SinkErr, -10.0, AP.bFlare ? 7.5 : 15.0);
	Elevator = FMath::Clamp(-0.12 * (PitchCmd - Pitch) + 0.15 * PitchRate, -1.0, 1.0);

	// Lateral: bank to a heading, or on the approach to a cross-track rate that closes on the
	// centreline (an intercept of up to about 20 degrees), wings level below 15 m.
	double RollCmd;
	if (bApp)
	{
		const double CrossRateCmd = FMath::Clamp(-0.08 * P.Cross, -25.0, 25.0);
		// Near the ground the bank is limited to 6 degrees, so a wing tip or engine stays clear.
		const double MaxBank = P.Height < 15.0 ? 6.0 : 25.0;
		RollCmd = FMath::Clamp(1.5 * (CrossRateCmd - CrossRate), -MaxBank, MaxBank);
		AP.HeadingDeg = FMath::RoundToDouble(Heading);
	}
	else
	{
		if (AP.bLnav)
		{
			UpdateLnav();
		}
		RollCmd = FMath::Clamp(1.2 * FMath::FindDeltaAngleDegrees(Heading, AP.HeadingDeg), -25.0, 25.0);
	}
	Aileron = FMath::Clamp(0.05 * (RollCmd - Roll) - 0.1 * RollRate, -1.0, 1.0);
	// Yaw damper: damp the yaw rate beyond what a coordinated turn at this bank needs, so it
	// doesn't hold the nose straight and slow every turn down. On the approach the bank mostly
	// holds a wing low against the drift rather than turning, so there it damps all yaw.
	const double TurnRate = bApp ? 0.0 : FMath::RadiansToDegrees(9.81 * FMath::Tan(FMath::DegreesToRadians(Roll)) / FMath::Max(S.TotalVelocityKts * 0.514444, 30.0));
	Rudder = FMath::Clamp(-0.1 * (YawRate - TurnRate), -1.0, 1.0);
	if (bApp && AP.bGlideslope && P.Height < 30.0)
	{
		// Decrab: in a crosswind the aircraft flies the final crabbed into the wind; the rudder
		// swings the nose onto the runway heading for touchdown, and the bank above (wing low)
		// keeps it from drifting off the centreline.
		Rudder = YawToHeading(FMath::FindDeltaAngleDegrees(Heading, Approach.HeadingDeg), 1.5, YawRate, DeltaSeconds);
	}

	// Speed on the thrust levers, all off at 6 m in the flare.
	if (AP.bAutoThrottle)
	{
		// Never below the minimum manoeuvring speed for the weight and flaps (off the glideslope),
		// so a heavy aircraft isn't held near the stall at a speed picked for a light one.
		const double VnavLimit = GetVnavSpeedLimitKts();
		const double Wanted = VnavLimit > 0 ? FMath::Min(AP.SpeedKts, VnavLimit) : AP.SpeedKts;
		const double TargetKts = AP.bGlideslope || AP.bFlare ? AP.SpeedKts : FMath::Max(Wanted, GetMinManoeuvreKts());
		const double SpeedErr = TargetKts - S.CalibratedAirSpeedKts;
		ThrottleHold = FMath::Clamp(ThrottleHold + 0.01 * SpeedErr * DeltaSeconds, 0.0, 1.0);
		Throttle = AP.bFlare && P.Height < 6.0 ? 0.0 : FMath::Clamp(ThrottleHold + 0.05 * SpeedErr, 0.0, 1.0);
	}
}

double AAircraftPawn::YawToHeading(double HeadingErrDeg, double MaxRateDegS, double YawRateDegS, double DeltaSeconds)
{
	// Turn the heading error into a yaw rate to fly, so a large error swings the nose round
	// steadily instead of kicking full rudder, and hold that rate with an integrator that learns
	// the rudder a crosswind's weathervaning needs.
	const double RateErr = FMath::Clamp(0.5 * HeadingErrDeg, -MaxRateDegS, MaxRateDegS) - YawRateDegS;
	RudderHold = FMath::Clamp(RudderHold + 0.1 * RateErr * DeltaSeconds, -0.7, 0.7);
	return FMath::Clamp(RudderHold + 0.3 * RateErr, -1.0, 1.0);
}

void AAircraftPawn::UpdateLandingTest(float DeltaSeconds)
{
	// The autopilot's approach mode flies it; the test adds reversers and brakes and logs.
	const FAircraftState& S = FDM->AircraftState;
	if (TestTime <= DeltaSeconds)
	{
		AP.bApproach = true;
		bLandingLights = true;
		AP.HeadingDeg = Approach.HeadingDeg;
		AP.SpeedKts = ApproachSpeedKts;
		AP.AltitudeFt = S.AltitudeASLFt - FGeoid::Height(S.Latitude, S.Longitude) * 3.28084;   // held until the glideslope
		EngageAutopilot();
	}
	const FRunwayPosition P = RunwayPosition();
	MaxCross = bTouchedDown ? FMath::Max(MaxCross, FMath::Abs(P.Cross)) : MaxCross;
	if (!bTouchedDown && AP.bRollout)
	{
		bTouchedDown = true;
		bHandLand = FParse::Param(FCommandLine::Get(), TEXT("FlightTestHandLand"));
		TouchdownAlong = P.Along;
		UE_LOG(LogAircraft, Display, TEXT("TOUCHDOWN t=%.1f %.0f m past the threshold, sink %.0f fpm, IAS %.0f kt, %.1f m off the centreline, pitch %.1f, roll %.1f, crab %.1f, drift %.1f m/s"),
			TestTime, P.Along, -S.AltitudeRateFtps * 60.0, S.CalibratedAirSpeedKts, P.Cross, S.LocalEulerAngles.Pitch, S.LocalEulerAngles.Roll,
			FMath::FindDeltaAngleDegrees(Approach.HeadingDeg, S.LocalEulerAngles.Yaw), CrossRate);
	}
	if (bTouchedDown && bHandLand)
	{
		// -FlightTestHandLand: the autopilot lets go at touchdown, as after a hand-flown landing,
		// and only the autobrake and the ground spoilers stop it; the test just keeps it straight.
		if (AP.bOn)
		{
			AP = FAutopilot{ false, false, false, false, false, false, AP.HeadingDeg, AP.AltitudeFt, AP.SpeedKts };
		}
		Throttle = 0;
		bBrakesHeld = false;
		Rudder = FMath::Clamp(0.15 * FMath::FindDeltaAngleDegrees(S.LocalEulerAngles.Yaw, Approach.HeadingDeg) - 0.3 * FMath::RadiansToDegrees(S.EulerRates.Z), -1.0, 1.0);
		Elevator = Aileron = 0;
	}
	else if (bTouchedDown && bNoseDown)
	{
		if (!bReverse && S.GroundSpeedKts > 60.0)
		{
			OnReverseToggle();
		}
		else if (bReverse && S.GroundSpeedKts <= 60.0)
		{
			OnReverseToggle();
		}
		Throttle = bReverse ? 0.7 : 0.0;
		bBrakesHeld = true;
		if (!AP.bOn)
		{
			// The autopilot hands back at 30 kt: keep straight and stop.
			Rudder = FMath::Clamp(0.15 * FMath::FindDeltaAngleDegrees(S.LocalEulerAngles.Yaw, Approach.HeadingDeg) - 0.3 * FMath::RadiansToDegrees(S.EulerRates.Z), -1.0, 1.0);
			Elevator = Aileron = 0;
		}
	}
	if (bTouchedDown && S.GroundSpeedKts < 0.5 && LandedTime == 0)
	{
		LandedTime = TestTime;
		UE_LOG(LogAircraft, Display, TEXT("LANDED t=%.1f stopped %.0f m past the threshold (%.0f m after touchdown, %.0f m of runway left), at most %.1f m off the centreline"),
			TestTime, P.Along, P.Along - TouchdownAlong, Approach.LengthM - P.Along, MaxCross);
	}
	if (TestTime >= NextLog)
	{
		UE_LOG(LogAircraft, Display, TEXT("LAND t=%5.1f along=%7.0f cross=%+6.1f height=%6.1f sink=%+5.1f IAS=%5.1f pitch=%+5.1f hold=%+5.1f thr=%.2f AGL=%.0f ft"),
			TestTime, P.Along, P.Cross, P.Height, -S.AltitudeRateFtps * 0.3048, S.CalibratedAirSpeedKts, S.LocalEulerAngles.Pitch, PitchHold, Throttle, S.AltitudeAGLFt);
	}
	LogTest();
}

void AAircraftPawn::LogTest()
{
	const FAircraftState& S = FDM->AircraftState;
	const double Pitch = S.LocalEulerAngles.Pitch, Roll = S.LocalEulerAngles.Roll;
	if (bTestShots && TestTime >= NextShot)
	{
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("FlightTest_%03d.png"), int32(TestTime)), true, false);
		NextShot += 6.0 * FMath::Max(1.0, SimRate / 4.0);   // fewer shots in fast time
	}
	// The tests make each radio request as it comes up, pressing C every 6 s (-NoRadioCalls to stop it).
	if (TestTime >= NextTestCall)
	{
		NextTestCall += 6.0;
		if (!FParse::Param(FCommandLine::Get(), TEXT("NoRadioCalls")))
		{
			OnRadioCall();
		}
	}
	if (TestTime >= NextLog)
	{
		// -TaxiToGate plans the route to a gate one second in, as K does after a landing.
		if (NextLog == 1.0 && FParse::Param(FCommandLine::Get(), TEXT("TaxiToGate")) && TaxiPath.IsEmpty())
		{
			OnTaxiRoute();
		}
		NextLog += 1.0;
		const FVector L = GetActorLocation();
		// Component-space rotations of one bone from the gear clip and one from the left aileron's,
		// to check that the clips really pose the mesh.
		auto BoneRot = [&](FName Role, int32 k)
		{
			const FPositionClip* Clip = Sampled.Find(Role);
			return Clip && Clip->Bones.IsValidIndex(k)
				? Mesh->GetComponentSpaceTransforms()[Clip->Bones[k]].GetRotation().Rotator().ToString() : FString(TEXT("-"));
		};
		UE_LOG(LogAircraft, Display, TEXT("BONES t=%5.1f main gear %s left aileron %s"), TestTime, *BoneRot("Gear", 3), *BoneRot("AileronL", 0));
		UE_LOG(LogAircraft, Display,
			TEXT("TEST t=%5.1f IAS=%5.1f ALT=%7.1f AGL=%7.1f VS=%+6.0f pitch=%+5.1f roll=%+6.1f hdg=%6.1f N1=%5.1f thr=%.2f elev=%+.2f ail=%+.2f rud=%+.2f "
			     "gear=%.2f flap=%.1f elevDeg=%+.1f ailL=%+.1f rudDeg=%+.1f actor=(%.0f,%.0f,%.1f)"),
			TestTime, S.CalibratedAirSpeedKts, S.AltitudeASLFt, S.AltitudeAGLFt, S.AltitudeRateFtps * 60.0, Pitch, Roll,
			S.LocalEulerAngles.Yaw, GetEngineN1(0), Throttle, Elevator, Aileron, Rudder,
			FDM->Gears.Num() ? FDM->Gears[0].NormalizedPosition : -1.0, S.FlapPosition, S.ElevatorPosition,
			S.LeftAileronPosition, S.RudderPosition, L.X, L.Y, L.Z);
	}
	if (TestTime >= TestDuration)
	{
		FPlatformMisc::RequestExit(false);
	}
}
