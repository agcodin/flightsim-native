#include "AircraftPawn.h"

#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "JSBSimMovementComponent.h"
#include "Misc/CommandLine.h"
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
	NoseCamera->SetFieldOfView(70.0f);
	NoseCamera->SetAutoActivate(false);

	// Keep auto-exposure within daylight (EV100 12 to 15). Against a dark backdrop, such as the empty
	// globe before Cesium's tiles load, it otherwise brightens until the white aircraft burns out.
	for (UCameraComponent* Camera : {ChaseCamera.Get(), NoseCamera.Get()})
	{
		FPostProcessSettings& PP = Camera->PostProcessSettings;
		PP.bOverride_AutoExposureMinBrightness = PP.bOverride_AutoExposureMaxBrightness = true;
		PP.AutoExposureMinBrightness = 12.0f;
		PP.AutoExposureMaxBrightness = 15.0f;
	}
}

void AAircraftPawn::BeginPlay()
{
	// A pawn placed from code never ran the editor's property-change hook, which is what fills the
	// gear, tank and engine tables from the model. Fill them before the component starts JSBSim.
	if (FDM->Gears.Num() == 0)
	{
		FDM->LoadAircraft(true);
	}
	bFlightTest = FParse::Param(FCommandLine::Get(), TEXT("FlightTest"));
	FParse::Value(FCommandLine::Get(), TEXT("FlightTestSeconds="), TestDuration);
	bTestShots = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestShots"));
	bTestRTO = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestRTO"));
	bTestHandsOff = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestHandsOff"));
	bTestTaxi = bFlightTest && FParse::Param(FCommandLine::Get(), TEXT("FlightTestTaxi"));
	FParse::Value(FCommandLine::Get(), TEXT("TaxiTurnKts="), TaxiTurnKts);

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

void AAircraftPawn::SetExposureRange(double MinEV, double MaxEV)
{
	for (UCameraComponent* Camera : { ChaseCamera.Get(), NoseCamera.Get() })
	{
		Camera->PostProcessSettings.AutoExposureMinBrightness = float(MinEV);
		Camera->PostProcessSettings.AutoExposureMaxBrightness = float(MaxEV);
	}
}

void AAircraftPawn::SetTestRunway(const FVector& Threshold, const FVector& Along, const FVector& Up, double HeadingDeg, double LengthM)
{
	RwyThreshold = Threshold;
	RwyAlong = Along;
	RwyUp = Up;
	RwyHeadingDeg = HeadingDeg;
	RwyLengthM = LengthM;
	bHaveRunway = true;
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
	Axis("Throttle", &AAircraftPawn::OnThrottle);
	Axis("Brakes", &AAircraftPawn::OnBrakes);
	Input->BindAction(Actions["Look"], ETriggerEvent::Triggered, this, &AAircraftPawn::OnLook);
	Input->BindAction(Actions["MouseLook"], ETriggerEvent::Triggered, this, &AAircraftPawn::OnMouseLook);
	Axis("LookHold", &AAircraftPawn::OnLookHold);
	Input->BindAction(Actions["Zoom"], ETriggerEvent::Triggered, this, &AAircraftPawn::OnZoom);
	Input->BindAction(Actions["FlapsDown"], ETriggerEvent::Started, this, &AAircraftPawn::OnFlapsDown);
	Input->BindAction(Actions["FlapsUp"], ETriggerEvent::Started, this, &AAircraftPawn::OnFlapsUp);
	Input->BindAction(Actions["Gear"], ETriggerEvent::Started, this, &AAircraftPawn::OnGearToggle);
	Input->BindAction(Actions["Speedbrake"], ETriggerEvent::Started, this, &AAircraftPawn::OnSpeedbrakeToggle);
	Input->BindAction(Actions["ParkingBrake"], ETriggerEvent::Started, this, &AAircraftPawn::OnParkingBrakeToggle);
	Input->BindAction(Actions["Camera"], ETriggerEvent::Started, this, &AAircraftPawn::OnCameraToggle);
	Input->BindAction(Actions["Reverse"], ETriggerEvent::Started, this, &AAircraftPawn::OnReverseToggle);
}

void AAircraftPawn::BuildInput()
{
	InputContext = NewObject<UInputMappingContext>(this, TEXT("AircraftControls"));
	auto Action = [&](FName Name, EInputActionValueType Type)
	{
		UInputAction* A = NewObject<UInputAction>(this, Name);
		A->ValueType = Type;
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
	Map(Pitch, EKeys::Gamepad_LeftY, true);
	UInputAction* Roll = Action("Roll", EV::Axis1D);
	Map(Roll, EKeys::D); Map(Roll, EKeys::Right); Map(Roll, EKeys::A, true); Map(Roll, EKeys::Left, true);
	Map(Roll, EKeys::Gamepad_LeftX);
	UInputAction* Yaw = Action("Yaw", EV::Axis1D);
	Map(Yaw, EKeys::E); Map(Yaw, EKeys::Q, true);
	Map(Yaw, EKeys::Gamepad_RightShoulder); Map(Yaw, EKeys::Gamepad_LeftShoulder, true);
	UInputAction* Thr = Action("Throttle", EV::Axis1D);
	Map(Thr, EKeys::R); Map(Thr, EKeys::PageUp); Map(Thr, EKeys::F, true); Map(Thr, EKeys::PageDown, true);
	Map(Thr, EKeys::Gamepad_RightTriggerAxis); Map(Thr, EKeys::Gamepad_LeftTriggerAxis, true);
	Map(Action("Brakes", EV::Boolean), EKeys::B);
	Map(Action("ParkingBrake", EV::Boolean), EKeys::P);
	Map(Action("Gear", EV::Boolean), EKeys::G);
	UInputAction* FlapsDown = Action("FlapsDown", EV::Boolean);
	Map(FlapsDown, EKeys::RightBracket); Map(FlapsDown, EKeys::F7);
	UInputAction* FlapsUp = Action("FlapsUp", EV::Boolean);
	Map(FlapsUp, EKeys::LeftBracket); Map(FlapsUp, EKeys::F6);
	Map(Action("Speedbrake", EV::Boolean), EKeys::Slash);
	Map(Action("Camera", EV::Boolean), EKeys::V);
	Map(Action("Reverse", EV::Boolean), EKeys::T);
	// The mouse looks around only while the right button is held, so stray movement (and the burst
	// a window gets when it opens) leaves the camera alone. The right stick always looks.
	Map(Action("MouseLook", EV::Axis2D), EKeys::Mouse2D);
	Map(Action("LookHold", EV::Boolean), EKeys::RightMouseButton);
	Map(Action("Look", EV::Axis2D), EKeys::Gamepad_Right2D);
	Map(Action("Zoom", EV::Axis1D), EKeys::MouseWheelAxis);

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

void AAircraftPawn::OnZoom(const FInputActionValue& V)
{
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
	FDM->Commands.GearDown = bDown ? 0.0 : 1.0;
}

bool AAircraftPawn::IsOnGround() const
{
	return FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel; });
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

void AAircraftPawn::OnSpeedbrakeToggle() { FDM->Commands.SpeedBrake = FDM->Commands.SpeedBrake > 0.5 ? 0.0 : 1.0; }
void AAircraftPawn::OnParkingBrakeToggle() { FDM->Commands.ParkingBrake = FDM->Commands.ParkingBrake > 0.5 ? 0.0 : 1.0; }

void AAircraftPawn::OnCameraToggle()
{
	const bool bNose = !NoseCamera->IsActive();
	NoseCamera->SetActive(bNose);
	ChaseCamera->SetActive(!bNose);
}

double AAircraftPawn::ReadProperty(const TCHAR* Name)
{
	FString Out;
	FDM->CommandConsole(Name, FString(), Out);
	return FCString::Atod(*Out);
}

void AAircraftPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bFlightTest)
	{
		UpdateFlightTest(DeltaSeconds);
	}
	UpdateControls(DeltaSeconds);
	UpdateAnimation(DeltaSeconds);
	ChaseArm->SetRelativeRotation(FRotator(LookPitch, LookYaw, 0.0));
}

void AAircraftPawn::UpdateControls(float DeltaSeconds)
{
	if (!bFlightTest)
	{
		// Keys give -1, 0 or 1; slew toward them so the surfaces move like a held stick, not a switch.
		Elevator = FMath::FInterpConstantTo(Elevator, -PitchInput, DeltaSeconds, 1.5);
		Aileron = FMath::FInterpConstantTo(Aileron, RollInput, DeltaSeconds, 2.0);
		Rudder = FMath::FInterpConstantTo(Rudder, YawInput, DeltaSeconds, 1.5);
		Throttle = FMath::Clamp(Throttle + ThrottleInput * 0.4 * DeltaSeconds, 0.0, 1.0);
	}
	FFlightControlCommands& C = FDM->Commands;
	C.Elevator = Elevator;
	C.Aileron = Aileron;
	C.Rudder = Rudder;
	// One control steers like both the tiller (70 degrees) and the pedals (7 degrees): full
	// deflection gives the sharpest turn the tyres can hold at this speed, about 0.08 g sideways
	// on a 31.2 m wheelbase, so the nosewheel rolls instead of ploughing. That is the full 70
	// degrees below about 5 kt, 22 at 15 kt, and the pedals' 7 from 27 kt up.
	const double Speed = FDM->AircraftState.GroundSpeedKts * 0.514444;
	const double MaxSteerDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(31.2 * 0.08 * 9.81, Speed * Speed)), 7.0, 70.0);
	C.Steer = Rudder * MaxSteerDeg / 70.0;
	C.Flap = FlapDetentsDeg[FlapDetent] / FlapDetentsDeg.Last();
	const double Brake = bBrakesHeld ? 1.0 : 0.0;
	C.LeftBrake = C.RightBrake = C.CenterBrake = Brake;
	for (FEngineCommand& E : FDM->EngineCommands)
	{
		E.Throttle = Throttle;
	}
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
	for (const FEngineState& E : FDM->EngineStates)
	{
		N1 += E.N1 / FMath::Max(1, FDM->EngineStates.Num());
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
	if (bApproach && bHaveRunway)
	{
		UpdateLandingTest(DeltaSeconds);
		return;
	}
	const FAircraftState& S = FDM->AircraftState;
	const double Pitch = S.LocalEulerAngles.Pitch, Roll = S.LocalEulerAngles.Roll;
	const double PitchRate = FMath::RadiansToDegrees(S.EulerRates.Y), RollRate = FMath::RadiansToDegrees(S.EulerRates.X);
	FlapDetent = 2;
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
				UE_LOG(LogAircraft, Display, TEXT("RTO stopped %.1f s after the abort, %.0f m from brake release"),
					TestTime - AbortTime, FVector::Dist2D(GetActorLocation(), TestStart) / 100.0);
			}
		}
		Elevator = 0;
		Aileron = 0;
		Rudder = 0;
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
	const bool bRotate = S.CalibratedAirSpeedKts > 155.0;
	const double TargetPitch = bRotate ? FMath::Min(10.0, (S.CalibratedAirSpeedKts - 155.0) * 0.5 + 2.0) : 0.0;
	Elevator = bRotate ? FMath::Clamp(-0.12 * (TargetPitch - Pitch) + 0.15 * PitchRate, -1.0, 1.0) : 0.0;
	Aileron = FMath::Clamp(-0.05 * Roll - 0.1 * RollRate, -1.0, 1.0);
	// Hold the runway heading with the rudder, as a pilot keeps the centreline.
	if (TestTime == DeltaSeconds || TestHeading < 0)
	{
		TestHeading = S.LocalEulerAngles.Yaw;
	}
	const double YawRate = FMath::RadiansToDegrees(S.EulerRates.Z);
	Rudder = bTestHandsOff ? 0.0 : FMath::Clamp(0.15 * FMath::FindDeltaAngleDegrees(S.LocalEulerAngles.Yaw, TestHeading) - 0.3 * YawRate, -1.0, 1.0);
	if (S.AltitudeAGLFt > 50.0 && S.AltitudeRateFtps > 5.0)
	{
		FDM->Commands.GearDown = 0.0;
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

void AAircraftPawn::UpdateLandingTest(float DeltaSeconds)
{
	const FAircraftState& S = FDM->AircraftState;
	const double Pitch = S.LocalEulerAngles.Pitch, Roll = S.LocalEulerAngles.Roll;
	const double PitchRate = FMath::RadiansToDegrees(S.EulerRates.Y), RollRate = FMath::RadiansToDegrees(S.EulerRates.X);
	const double YawRate = FMath::RadiansToDegrees(S.EulerRates.Z);

	// Where the main gear is in the runway's frame: metres past the threshold, right of the
	// centreline, and above the surface (adding back the earth's curvature below the tangent plane).
	const FVector Right = FVector::CrossProduct(RwyUp, RwyAlong);
	const FVector Gear = GetActorLocation() - 3711.0 * GetActorForwardVector() - RwyThreshold;
	const double Along = FVector::DotProduct(Gear, RwyAlong) / 100.0;
	const double Cross = FVector::DotProduct(Gear, Right) / 100.0;
	const double Flat = FMath::Sqrt(FMath::Square(Along) + FMath::Square(Cross));
	const double Height = FVector::DotProduct(Gear, RwyUp) / 100.0 + Flat * Flat / (2.0 * 6371000.0);
	if (TestTime > DeltaSeconds)
	{
		CrossRate = FMath::Lerp(CrossRate, (Cross - LastCross) / FMath::Max(DeltaSeconds, 1e-3), 0.2);
	}
	else
	{
		PitchHold = Pitch;
	}
	LastCross = Cross;
	MaxCross = bTouchedDown ? FMath::Max(MaxCross, FMath::Abs(Cross)) : MaxCross;

	const double GroundSpeed = S.GroundSpeedKts * 0.514444;
	const double SinkRate = -S.AltitudeRateFtps * 0.3048;
	const bool bMainsOn = FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel && G.IsBogey && !G.Name.Contains(TEXT("NOSE")); });

	if (!bTouchedDown && bMainsOn)
	{
		bTouchedDown = true;
		TouchdownAlong = Along;
		UE_LOG(LogAircraft, Display, TEXT("TOUCHDOWN t=%.1f %.0f m past the threshold, sink %.0f fpm, IAS %.0f kt, %.1f m off the centreline, pitch %.1f"),
			TestTime, Along, SinkRate / 0.3048 * 60.0, S.CalibratedAirSpeedKts, Cross, Pitch);
	}

	if (!bTouchedDown)
	{
		// Glide path: 3 degrees to a point 305 m past the threshold, flown by commanding a vertical
		// speed and holding it with pitch. Below 15 m the flare trades that for a sink rate that
		// shrinks with height, and the thrust comes off at 6 m.
		const double Tan3 = FMath::Tan(FMath::DegreesToRadians(3.0));
		const double PathHeight = FMath::Max(0.0, 305.0 - Along) * Tan3;
		const bool bFlare = Height < 15.0;
		const double SinkCmd = bFlare ? FMath::Max(0.5, 0.25 * Height)
			: FMath::Clamp(GroundSpeed * Tan3 - 0.15 * (PathHeight - Height), 0.0, 8.0);
		const double SinkErr = SinkRate - SinkCmd;   // positive: sinking too fast
		PitchHold = FMath::Clamp(PitchHold + (bFlare ? 1.0 : 0.4) * SinkErr * DeltaSeconds, -5.0, 10.0);
		const double PitchCmd = FMath::Clamp(PitchHold + (bFlare ? 2.0 : 1.0) * SinkErr, -5.0, 10.0);
		Elevator = FMath::Clamp(-0.12 * (PitchCmd - Pitch) + 0.15 * PitchRate, -1.0, 1.0);

		// Speed on the thrust levers, all off in the flare.
		const double SpeedErr = ApproachSpeedKts - S.CalibratedAirSpeedKts;
		ThrottleHold = FMath::Clamp(ThrottleHold + 0.01 * SpeedErr * DeltaSeconds, 0.0, 1.0);
		Throttle = Height < 6.0 ? 0.0 : FMath::Clamp(ThrottleHold + 0.05 * SpeedErr, 0.0, 1.0);

		// Localiser: a cross-track rate that closes on the centreline, flown with bank.
		const double CrossRateCmd = FMath::Clamp(-0.08 * Cross, -8.0, 8.0);
		const double RollCmd = Height < 15.0 ? 0.0 : FMath::Clamp(1.5 * (CrossRateCmd - CrossRate), -20.0, 20.0);
		Aileron = FMath::Clamp(0.05 * (RollCmd - Roll) - 0.1 * RollRate, -1.0, 1.0);
		Rudder = FMath::Clamp(-0.1 * YawRate, -1.0, 1.0);
	}
	else
	{
		// Roll-out: lower the nose, then speedbrake, reversers to 60 kt and brakes, steering for
		// the centreline with the rudder and nosewheel.
		Throttle = 0;
		FDM->Commands.SpeedBrake = 1.0;
		PitchHold = FMath::Max(-1.0, FMath::Min(PitchHold, Pitch) - 1.5 * DeltaSeconds);
		Elevator = bNoseDown ? 0.0 : FMath::Clamp(-0.12 * (PitchHold - Pitch) + 0.15 * PitchRate, -1.0, 1.0);
		bNoseDown |= FDM->Gears.ContainsByPredicate([](const FGear& G) { return G.HasWeightOnWheel && G.Name.Contains(TEXT("NOSE")); });
		if (bNoseDown)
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
		}
		const double HeadingCmd = RwyHeadingDeg - FMath::Clamp(0.5 * Cross, -5.0, 5.0);
		Rudder = FMath::Clamp(0.15 * FMath::FindDeltaAngleDegrees(S.LocalEulerAngles.Yaw, HeadingCmd) - 0.3 * YawRate, -1.0, 1.0);
		Aileron = FMath::Clamp(-0.05 * Roll - 0.1 * RollRate, -1.0, 1.0);
		if (S.GroundSpeedKts < 0.5 && LandedTime == 0)
		{
			LandedTime = TestTime;
			UE_LOG(LogAircraft, Display, TEXT("LANDED t=%.1f stopped %.0f m past the threshold (%.0f m after touchdown, %.0f m of runway left), at most %.1f m off the centreline"),
				TestTime, Along, Along - TouchdownAlong, RwyLengthM - Along, MaxCross);
		}
	}
	if (TestTime >= NextLog)
	{
		UE_LOG(LogAircraft, Display, TEXT("LAND t=%5.1f along=%7.0f cross=%+6.1f height=%6.1f sink=%+5.1f IAS=%5.1f pitch=%+5.1f hold=%+5.1f thr=%.2f AGL=%.0f ft"),
			TestTime, Along, Cross, Height, SinkRate, S.CalibratedAirSpeedKts, Pitch, PitchHold, Throttle, S.AltitudeAGLFt);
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
		NextShot += 6.0;
	}
	if (TestTime >= NextLog)
	{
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
			S.LocalEulerAngles.Yaw, FDM->EngineStates.Num() ? FDM->EngineStates[0].N1 : 0.0, Throttle, Elevator, Aileron, Rudder,
			FDM->Gears.Num() ? FDM->Gears[0].NormalizedPosition : -1.0, S.FlapPosition, S.ElevatorPosition,
			S.LeftAileronPosition, S.RudderPosition, L.X, L.Y, L.Z);
	}
	if (TestTime >= TestDuration)
	{
		FPlatformMisc::RequestExit(false);
	}
}
