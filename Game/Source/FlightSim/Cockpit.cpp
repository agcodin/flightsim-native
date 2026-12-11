#include "Cockpit.h"
#include "Components/TextRenderComponent.h"

#include "AircraftPawn.h"
#include "FlightSimHUD.h"
#include "JSBSimMovementComponent.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "CockpitLayouts.h"

FCockpitSpec FCockpitSpec::B777()
{
	// From the exterior model's fuselage table (Aircraft/B777_300ER/build.py): x, crown, keel, half width.
	// That table matches the side view in Boeing's airport planning manual (D6-58329-2 Rev G, 2.3.2)
	// to about 0.1 m.
	const double Table[][4] = { { 0.0, 5.21, 5.21, 0.0 }, { 0.2, 5.74, 4.71, 0.47 }, { 0.5, 5.97, 4.45, 0.70 }, { 1.0, 6.23, 4.15, 0.96 }, { 1.5, 6.74, 3.95, 1.22 }, { 2.0, 7.03, 3.76, 1.45 }, { 2.5, 7.32, 3.63, 1.61 }, { 3.0, 7.55, 3.49, 1.82 }, { 3.5, 7.74, 3.34, 1.99 }, { 4.0, 7.90, 3.21, 2.15 }, { 5.0, 8.18, 3.01, 2.42 }, { 6.0, 8.40, 2.82, 2.66 }, { 7.0, 8.54, 2.73, 2.84 } };
	// The same manual (4.4) puts the pilot's eye 3.63 m ahead of the nose gear (5.91 m aft of the tip
	// here) and 0.53 m off the centreline. Its eye height of 5.5 m would sit 0.6 m under the flight
	// deck windows of its own side view, so the height stays where those windows work.
	FCockpitSpec S = FromTable(FVector(2.28, -0.53, 6.2), 5.07, 1.53, 1.05, 4.4, Table, UE_ARRAY_COUNT(Table));
	S.Layout = ECockpitLayout::B777;
	// Its vision angles: 21 degrees down and 32 up through the windscreen, and the side windows out to
	// 125 degrees from straight ahead, 27 down at the side. The windscreen's outer corner and the first
	// side window stop 8 and 10 degrees down, where the glareshield and the panel's side meet them.
	S.Windows = { FVector4(-180, 20, -21, 32), FVector4(20, 29, -8, 32), FVector4(32, 67, -10, 20), FVector4(75, 125, -27, 15) };
	return S;
}

FCockpitSpec FCockpitSpec::FromTable(const FVector& Eye, double Floor, double PanelX, double PanelHalfW, double ShellX1, const double (*Table)[4], int32 Rows)
{
	FCockpitSpec S;
	S.Eye = Eye;
	S.Floor = Floor;
	S.PanelX = PanelX;
	S.PanelHalfW = PanelHalfW;
	S.ShellX1 = ShellX1;
	for (int32 R = 0; R < Rows; ++R)
	{
		S.Sections.Add(FVector4(Table[R][0], Table[R][1], Table[R][2], Table[R][3]));
	}
	return S;
}

using namespace CockpitDeck;

UCockpitComponent::UCockpitComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UCockpitComponent::Build(const FCockpitSpec& Spec)
{
	if (Shell)
	{
		return;
	}
	bSidesticks = Spec.bSidesticks;
	bLight = Spec.bLight;
	// The fuselage's inner surface: 8 cm in from the skin, read from the spec's table.
	auto Section = [&](double X, double& HalfW, double& Top, double& Bottom)
	{
		const TArray<FVector4>& T = Spec.Sections;
		int32 K = 0;
		while (K + 2 < T.Num() && T[K + 1].X < X)
		{
			++K;
		}
		const double F = FMath::Clamp((X - T[K].X) / FMath::Max(T[K + 1].X - T[K].X, 1e-6), 0.0, 1.0);
		HalfW = FMath::Max(FMath::Lerp(T[K].W, T[K + 1].W, F) - 0.08, 0.05);
		Top = FMath::Lerp(T[K].Y, T[K + 1].Y, F) - 0.10;
		Bottom = FMath::Lerp(T[K].Z, T[K + 1].Z, F) + 0.10;
	};
	auto Surface = [&](double X, double Th, FVector& Normal)
	{
		double W, Top, Bottom;
		Section(X, W, Top, Bottom);
		const double Mid = (Top + Bottom) / 2, H = (Top - Bottom) / 2;
		const double S = FMath::Sin(Th), C = FMath::Cos(Th);
		Normal = FVector(0, -S / W, -C / H).GetSafeNormal();   // inward
		return FVector(X, S * W, Mid + H * C);
	};
	// The windows, as directions from the pilot on that side: the windshield, then the two side
	// windows, with a post between each and one on the centreline.
	auto InWindow = [&](const FVector& P)
	{
		if (Spec.bCentrePost && FMath::Abs(P.Y) < 0.05)
		{
			return false;
		}
		const double Side = P.Y < 0 ? -1.0 : 1.0;
		const FVector D = P - FVector(Spec.Eye.X, Side * FMath::Abs(Spec.Eye.Y), Spec.Eye.Z);
		const double Ahead = -D.X, Out = Side * D.Y;
		const double Az = FMath::RadiansToDegrees(FMath::Atan2(Out, Ahead));
		const double El = FMath::RadiansToDegrees(FMath::Atan2(D.Z, FMath::Sqrt(Ahead * Ahead + Out * Out)));
		for (const FVector4& W : Spec.Windows)
		{
			if (Az > W.X && Az < W.Y && El > W.Z && El < W.W)
			{
				return true;
			}
		}
		return false;
	};

	// The 777's lining is the warm beige of its panels' surroundings; the others keep a light grey.
	const FLinearColor Wall = Spec.Layout == ECockpitLayout::B777 ? FLinearColor(0.33f, 0.24f, 0.15f) : Lining;
	FDeck Body, Lit;
	TArray<FDeck> ScreenDecks;
	ScreenDecks.SetNum(int32(ECockpitDisplay::Count));

	// Shell, skipping everything under the floor. Each piece a window's edge crosses is clipped
	// along the edge (found by bisection), so the windows come out with clean sides.
	auto Solid = [&](double X, double T) { FVector Unused; return !InWindow(Surface(X, T, Unused)); };
	const int32 Na = 96;
	const double Dx = 0.05;
	for (double X = Spec.ShellX0; X < Spec.ShellX1 - 1e-6; X += Dx)
	{
		const double X2 = FMath::Min(X + Dx, Spec.ShellX1);
		for (int32 K = 0; K < Na; ++K)
		{
			const double T0 = 2 * PI * K / Na, T1 = 2 * PI * (K + 1) / Na;
			FVector Unused;
			if (Surface((X + X2) / 2, (T0 + T1) / 2, Unused).Z < Spec.Floor - 0.05)
			{
				continue;
			}
			const FVector2D Corner[4] = { { X, T0 }, { X2, T0 }, { X2, T1 }, { X, T1 } };
			bool bSolid[4];
			for (int32 Q = 0; Q < 4; ++Q)
			{
				bSolid[Q] = Solid(Corner[Q].X, Corner[Q].Y);
			}
			TArray<FVector2D, TInlineAllocator<8>> Poly;
			for (int32 Q = 0; Q < 4; ++Q)
			{
				const FVector2D A = Corner[Q], B = Corner[(Q + 1) % 4];
				if (bSolid[Q])
				{
					Poly.Add(A);
				}
				if (bSolid[Q] != bSolid[(Q + 1) % 4])
				{
					// Bisect for the edge of the window between A and B.
					double Lo = 0, Hi = 1;
					for (int32 It = 0; It < 12; ++It)
					{
						const double M = (Lo + Hi) / 2;
						const FVector2D P = FMath::Lerp(A, B, M);
						(Solid(P.X, P.Y) == bSolid[Q] ? Lo : Hi) = M;
					}
					Poly.Add(FMath::Lerp(A, B, (Lo + Hi) / 2));
				}
			}
			for (int32 Q = 1; Q + 1 < Poly.Num(); ++Q)
			{
				FVector Na0, Na1, Na2;
				const FVector P0 = Surface(Poly[0].X, Poly[0].Y, Na0), P1 = Surface(Poly[Q].X, Poly[Q].Y, Na1), P2 = Surface(Poly[Q + 1].X, Poly[Q + 1].Y, Na2);
				Body.Tri(P0, P1, P2, Na0, Na1, Na2, Wall);
			}
		}
	}
	// The aft bulkhead. The nose end stays open: from the seat it shows through the windshield, where
	// the pilot should see the ground over the nose instead.
	{
		const double X = Spec.ShellX1;
		const FVector Facing(-1, 0, 0);
		double W, Top, Bottom;
		Section(X, W, Top, Bottom);
		const FVector Centre(X, 0, (Top + Bottom) / 2);
		for (int32 K = 0; K < Na; ++K)
		{
			FVector Unused;
			const FVector A = Surface(X, 2 * PI * K / Na, Unused), B = Surface(X, 2 * PI * (K + 1) / Na, Unused);
			Body.Tri(Centre, A, B, Facing, Facing, Facing, Wall * 0.8f);
		}
	}
	// Floor.
	Body.Quad(FVector(Spec.PanelX - 0.6, -2.4, Spec.Floor), FVector(Spec.ShellX1, -2.4, Spec.Floor), FVector(Spec.ShellX1, 2.4, Spec.Floor), FVector(Spec.PanelX - 0.6, 2.4, Spec.Floor),
		FVector(0, 0, 1), FloorCol);
	// The moving parts, each built round its pivot.
	PartPivot.SetNum(NumParts);
	Parts.SetNum(NumParts);
	TArray<FDeck> PartDecks;
	PartDecks.SetNum(NumParts);
	auto Pivot = [&](EPart P, const FVector& At) { PartPivot[P] = At; PartDecks[P].Origin = At; return &PartDecks[P]; };
	TArray<FCockpitLabel> LabelList;
	FCockpitKit Kit { Spec, Body, Lit, ScreenDecks, [&](int32 P, const FVector& At) { return Pivot(EPart(P), At); }, Section, &LabelList };
	Kit.Controls = &Controls;
	switch (Spec.Layout)
	{
	case ECockpitLayout::B777: BuildB777Deck(Kit); break;
	case ECockpitLayout::B737: BuildBoeingDeck(Kit, false); break;
	case ECockpitLayout::A320: BuildAirbusDeck(Kit); break;
	case ECockpitLayout::C172G1000: BuildG1000Deck(Kit); break;
	}

	// -DumpCockpitControls writes the tagged controls to Saved/CockpitControls.csv.
	if (FParse::Param(FCommandLine::Get(), TEXT("DumpCockpitControls")))
	{
		const TCHAR* Kinds[] = { TEXT("button"), TEXT("knob"), TEXT("toggle"), TEXT("guarded"), TEXT("lever"), TEXT("fire handle"), TEXT("keyboard") };
		FString Csv = TEXT("panel,name,kind,x,y,z,does\n");
		for (const FCockpitControlTag& T : Controls)
		{
			Csv += FString::Printf(TEXT("\"%s\",\"%s\",%s,%.3f,%.3f,%.3f,\"%s\"\n"), *T.Panel, *T.Name, Kinds[int32(T.Kind)], T.At.X, T.At.Y, T.At.Z, *T.Does);
		}
		FFileHelper::SaveStringToFile(Csv, *(FPaths::ProjectSavedDir() / TEXT("CockpitControls.csv")));
	}
	UE_LOG(LogTemp, Log, TEXT("Cockpit: %d interactive controls tagged"), Controls.Num());

	Shell = NewObject<UProceduralMeshComponent>(this, TEXT("CockpitShell"));
	Shell->SetupAttachment(this);
	Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shell->bCastShadowAsTwoSided = true;
	Shell->RegisterComponent();
	Body.To(Shell, 0);
	Lit.To(Shell, 1);
	UMaterialInterface* SignLit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignLit.M_SignLit"));
	UMaterialInterface* Display = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Display.M_Display"));
	if (SignLit)
	{
		Structure = UMaterialInstanceDynamic::Create(SignLit, this);
		Legends = UMaterialInstanceDynamic::Create(SignLit, this);
		Shell->SetMaterial(0, Structure);
		Shell->SetMaterial(1, Legends);
	}
	// The panel lettering, lit from inside at night like the legends.
	UMaterialInterface* TextMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_SignText.M_SignText"));
	if (TextMat && !LabelList.IsEmpty())
	{
		LabelMaterial = UMaterialInstanceDynamic::Create(TextMat, this);
	}
	for (const FCockpitLabel& L : LabelList)
	{
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(Shell);
		T->SetRelativeLocationAndRotation(ToUe(L.At), FRotationMatrix::MakeFromXZ(NormalToUe(L.Normal), NormalToUe(L.Up)).Rotator());
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(float(L.Height * 100.0));
		T->SetTextRenderColor(L.Colour);
		if (LabelMaterial)
		{
			T->SetTextMaterial(LabelMaterial);
		}
		T->SetText(FText::FromString(L.Text));
		T->SetCastShadow(false);
		T->RegisterComponent();
	}

	// A render target per kind of screen (both pilots' PFDs show the same one, as do the NDs).
	for (int32 K = 0; K < int32(ECockpitDisplay::Count); ++K)
	{
		const bool bMcp = ECockpitDisplay(K) == ECockpitDisplay::Mcp;
		// The G1000's screens are 4:3.
		const bool bG1000 = Spec.bLight && (ECockpitDisplay(K) == ECockpitDisplay::Pfd || ECockpitDisplay(K) == ECockpitDisplay::Nd);
		UTextureRenderTarget2D* Rt = UKismetRenderingLibrary::CreateRenderTarget2D(this, bMcp ? 1280 : 1024, bMcp ? 128 : bG1000 ? 768 : 1024, RTF_RGBA8_SRGB, FLinearColor::Black);
		Screens.Add(Rt);
		ScreenDecks[K].To(Shell, 2 + K);
		if (Display)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Display, this);
			M->SetTextureParameterValue(TEXT("Screen"), Rt);
			Shell->SetMaterial(2 + K, M);
			ScreenMaterials.Add(M);
		}
	}

	for (int32 K = 0; K < NumParts; ++K)
	{
		if (PartDecks[K].V.IsEmpty())
		{
			continue;
		}
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this, *FString::Printf(TEXT("CockpitPart%d"), K));
		const bool bWheel = K == WheelL || K == WheelR;
		USceneComponent* Parent = bWheel ? static_cast<USceneComponent*>(Parts[K == WheelL ? YokeL : YokeR].Get()) : static_cast<USceneComponent*>(this);
		M->SetupAttachment(Parent);
		M->SetRelativeLocation(ToUe(PartPivot[K]) - (bWheel ? ToUe(PartPivot[K == WheelL ? YokeL : YokeR]) : FVector::ZeroVector));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->RegisterComponent();
		PartDecks[K].To(M, 0);
		if (Structure)
		{
			M->SetMaterial(0, Structure);
		}
		Parts[K] = M;
	}
}

void UCockpitComponent::Update(const AAircraftPawn* Plane, double Night)
{
	if (!Shell || !Plane || !Plane->FDM)
	{
		return;
	}
	// Controls: yokes pitch forward and turn with the elevator and ailerons, pedals slide with the
	// rudder, levers swing on the pedestal.
	const double Elev = Plane->GetElevatorCmd(), Ail = Plane->GetAileronCmd(), Rud = Plane->GetRudderCmd();
	auto Turn = [&](EPart P, const FRotator& R) { if (Parts[P]) { Parts[P]->SetRelativeRotation(R); } };
	auto Move = [&](EPart P, const FVector& By) { if (Parts[P]) { Parts[P]->SetRelativeLocation(ToUe(PartPivot[P] + By)); } };
	for (const EPart P : { YokeL, YokeR })
	{
		if (bLight)
		{
			Move(P, FVector(Elev * 0.07, 0, 0));   // pull back to raise the nose
		}
		else
		{
			Turn(P, FRotator(-Elev * (bSidesticks ? 16.0 : 10.0), 0, 0));
		}
	}
	for (const EPart P : { WheelL, WheelR })
	{
		Turn(P, FRotator(0, 0, Ail * (bSidesticks ? 18.0 : 70.0)));
	}
	for (const EPart P : { PedalLL, PedalLR, PedalRL, PedalRR })
	{
		const bool bLeftFoot = P == PedalLL || P == PedalRL;
		Move(P, FVector((bLeftFoot ? 1 : -1) * Rud * 0.06, 0, 0));
	}
	if (bLight)
	{
		Move(Throttle1, FVector(-0.07 * Plane->GetThrottle(), 0, 0));
		Turn(Flaps, FRotator(-FMath::Lerp(0.0, 35.0, Plane->GetFlapLeverFraction()), 0, 0));
	}
	else
	{
		// Lever angles in degrees forward of upright.
		const double Thrust = Plane->AreReversersDeployed() ? -28.0 : FMath::Lerp(-25.0, 30.0, Plane->GetThrottle());
		Turn(Throttle1, FRotator(-Thrust, 0, 0));
		Turn(Throttle2, FRotator(-Thrust, 0, 0));
		const double Sb = Plane->FDM->Commands.SpeedBrake > 0.5 ? -30.0 : Plane->IsSpeedbrakeArmed() ? 10.0 : 20.0;
		Turn(Speedbrake, FRotator(-Sb, 0, 0));
		Turn(Flaps, FRotator(-FMath::Lerp(25.0, -30.0, Plane->GetFlapLeverFraction()), 0, 0));
		Turn(Gear, FRotator(Plane->FDM->Commands.GearDown > 0.5 ? 25.0 : -25.0, 0, 0));
	}

	if (Legends)
	{
		Legends->SetScalarParameterValue(TEXT("Glow"), float(0.1 + 1.2 * Night));
		if (LabelMaterial)
		{
			LabelMaterial->SetScalarParameterValue(TEXT("Glow"), float(0.15 + 0.8 * Night));
		}
	}
	if (Structure)
	{
		Structure->SetScalarParameterValue(TEXT("Glow"), float(0.04 * Night));   // the dim flood lights
	}
	for (UMaterialInstanceDynamic* M : ScreenMaterials)
	{
		static double Day = [] { double B = 250.0; FParse::Value(FCommandLine::Get(), TEXT("ScreenBrightness="), B); return B; }();
		M->SetScalarParameterValue(TEXT("Brightness"), float(FMath::Lerp(Day, 0.35, FMath::Pow(Night, 0.25))));
	}
	// The screens: the PFD every frame, the others in turn.
	const APlayerController* Pc = Cast<APlayerController>(Plane->GetController());
	AFlightSimHUD* Hud = Pc ? Cast<AFlightSimHUD>(Pc->GetHUD()) : nullptr;
	if (!Hud)
	{
		return;
	}
	NextScreen = bLight ? int32(ECockpitDisplay::Nd) : NextScreen % (int32(ECockpitDisplay::Count) - 1) + 1;
	for (const int32 K : { int32(ECockpitDisplay::Pfd), NextScreen })
	{
		UCanvas* Canvas = nullptr;
		FVector2D Size;
		FDrawToRenderTargetContext Context;
		UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, Screens[K], Canvas, Size, Context);
		Hud->DrawDisplay(ECockpitDisplay(K), Canvas, Size);
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
	}
}
