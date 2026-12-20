#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Cockpit.generated.h"

class AAircraftPawn;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class UTextureRenderTarget2D;

/**
 * Where an airliner's flight deck sits in its model, in the model's own frame (metres, x aft from
 * the nose tip, y right, z up from the ground), and the fuselage's inner shape round it.
 */
/** Which flight deck to build. */
enum class ECockpitLayout : uint8 { B777, B737, A320, C172G1000 };

/** What kind of control a pilot works, so the clicks to come know how each one moves. */
enum class ECockpitControl : uint8 { Button, Knob, Toggle, Guarded, Lever, FireHandle, Keyboard };

/**
 * A control the pilot can work, tagged where it is built: its panel, its name, what it does and where
 * it sits (model metres) with a radius to click within. Nothing acts on them yet; they are the list
 * the cold and dark start's switches will be wired to.
 */
struct FCockpitControlTag
{
	FString Panel, Name, Does;
	ECockpitControl Kind = ECockpitControl::Button;
	FVector At = FVector::ZeroVector;
	double Radius = 0.01;
	/** The face it sits on (its outward normal and up), where known: a knob turns about the normal. */
	FVector Normal = FVector::ZeroVector, Up = FVector::ZeroVector;
	/** For a flight deck light control, which light it works (ECockpitLight), else -1. */
	int32 Light = -1;
};

/** The flight deck lights the pilots set with their knobs (and the storm switch). */
enum class ECockpitLight : uint8 { Dome, MasterBright, GlareFlood, AisleFlood, Map, Chart, Storm, Displays, Count };

struct FCockpitSpec
{
	ECockpitLayout Layout = ECockpitLayout::B777;
	FVector Eye = FVector(4.2, -0.55, 6.2);   // the captain's eye; the first officer's is mirrored
	double Floor = 5.05;
	double PanelX = 3.45;                     // the main panel's face, at its top
	double PanelHalfW = 1.25;
	double ShellX0 = 0.3, ShellX1 = 6.3;      // the shell's ends: near the nose tip and the aft bulkhead
	/** The fuselage by station: x, crown z, keel z and half width, read linearly. */
	TArray<FVector4> Sections;
	/** Side sticks instead of yokes (Airbus). */
	bool bSidesticks = false;
	/** A light aircraft's cabin: a flat panel with two screens, push-pull yokes and knobs. */
	bool bLight = false;
	/** The windows, as azimuth (from straight ahead, outwards) and elevation ranges in degrees seen from the pilot on that side. */
	TArray<FVector4> Windows = { FVector4(-180, 27, -25, 18), FVector4(33, 67, -25, 15), FVector4(75, 108, -20, 10) };
	/** Degrees the windshield's outer edge (the first two windows) moves inboard from its foot to its top, as the panes lean in. */
	double WindshieldLean = 0.0;
	/** Per window, how its top and bottom edges move (degrees of elevation per degree of azimuth outwards), so side windows can taper. */
	TArray<FVector2D> WindowSlope;
	/** A post on the centreline between the two halves of the windshield. */
	bool bCentrePost = true;
	/**
	 * The windows as the exterior model draws them: a signed distance in metres from a point of the
	 * shell to the nearest pane's outline, measured in the pane's plane, negative inside it. When
	 * set it replaces Windows.
	 */
	TFunction<double(const FVector& At)> WindowSdf;
	/** The captain's windshield wiper (the first officer's is its mirror): its pivot outside the glass,
	 *  the arm's parked direction along the pane, the pane's outward normal it sweeps about, and its length. */
	FVector WiperPivot = FVector::ZeroVector, WiperPark = FVector::ZeroVector, WiperAxis = FVector::ZeroVector;
	double WiperLength = 0;

	static FCockpitSpec B777();
	/** An airliner's deck from its eye point and fuselage table (x, crown, keel, half width rows). */
	static FCockpitSpec FromTable(const FVector& Eye, double Floor, double PanelX, double PanelHalfW, double ShellX1, const double (*Table)[4], int32 Rows);
};

/**
 * A 3D flight deck built in code: the shell with its windows, the main panel with six screens
 * (two primary flight displays, two navigation displays, the engine display and the lower display),
 * the glareshield with the mode control panel, the overhead panel, pedestal, seats, yokes and rudder
 * pedals. The screens are render targets the HUD draws its instruments into, and the yokes, pedals,
 * thrust levers, flap and speedbrake levers and gear handle move with the controls.
 */
UCLASS()
class FLIGHTSIM_API UCockpitComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UCockpitComponent();
	/** Builds the flight deck. Call once, after the component is registered. */
	void Build(const FCockpitSpec& Spec);
	/** Moves the controls and redraws the screens. Call each frame while the cockpit is seen. */
	void Update(const AAircraftPawn* Plane, double Night);
	bool IsBuilt() const { return Shell != nullptr; }

	/** The control a ray (world space) points at, nearest along the ray, or INDEX_NONE. */
	int32 ControlAt(const FVector& Origin, const FVector& Dir) const;
	/** Works a control Steps clicks (negative turns back); false if it does nothing yet. */
	bool WorkControl(int32 Index, int32 Steps);
	/** A control's hover tag: its name, its setting if it has one, and what it does. */
	FString DescribeControl(int32 Index) const;
	/** A flight deck light knob's setting, 0 (off) to 1, in fifths; Displays is the screens' brightness. */
	float GetLightLevel(ECockpitLight L) const { return LightLevel[int32(L)]; }
	void SetLightLevel(ECockpitLight L, float Level) { LightLevel[int32(L)] = FMath::Clamp(FMath::RoundToFloat(Level * 5.f) / 5.f, 0.f, 1.f); }
	/** True once a light control has a lamp to work. */
	bool HasLightControls() const { return !Lamps.IsEmpty(); }
	/** The aircraft's systems, set by the aircraft when its flight deck has their switches: clicks work them, and their power lights the panels. */
	class FAircraftSystems* Systems = nullptr;
	/** The systems switch a control works, or -1. */
	int32 SystemSwitch(int32 Index) const;
	/**
	 * Every control with no systems switch or light behind it keeps a position of its own, from the
	 * list at the end of what it does ("..., OFF, AUTO or ON"), else OFF and ON. A fire handle is IN,
	 * PULLED or DISCH. The aircraft reads them by name for what they do.
	 */
	int32 GetPosition(const FString& Name) const;
	FString GetPositionName(const FString& Name) const;
	void SetPosition(const FString& Name, int32 Pos);
	/** The same for the control of that name on a panel whose name contains Panel (the EFIS and audio panels come in pairs). */
	int32 GetPositionOn(const FString& Panel, const FString& Name) const;
	FString GetPositionNameOn(const FString& Panel, const FString& Name) const;
	void SetPositionOn(const FString& Panel, const FString& Name, int32 Pos);
	/** Sets it by position name ("PLN", "ON"); false if there is no such control or position. */
	bool SetPositionNamedOn(const FString& Panel, const FString& Name, const FString& PosName);
	/** A screen that some display on this deck shows. */
	bool ShowsScreen(int32 Which) const { return ScreenUsed.IsValidIndex(Which) && ScreenUsed[Which]; }
	/** The aircraft's own handler, tried before the generic position: true if it worked the control. */
	TFunction<bool(const FCockpitControlTag&, int32 Steps)> OnWork;
	/** The aircraft's word on a control's state for the hover tag ("ON", "240 KT"), empty for none. */
	TFunction<FString(const FCockpitControlTag&)> OnDescribe;
	/** Every switch, button, knob and lever, tagged with what it does (see FCockpitControlTag). */
	const TArray<FCockpitControlTag>& GetControls() const { return Controls; }

	/** The moving parts. The wheels (or side-stick grips) hang off the yokes (or stick bases). */
	enum EPart { YokeL, WheelL, YokeR, WheelR, Throttle1, Throttle2, Speedbrake, Flaps, Gear, PedalLL, PedalLR, PedalRL, PedalRR, WiperL, WiperR, NumParts };

private:
	void BuildLights(const FCockpitSpec& Spec);
	/** The parts that show the systems switches' positions: lit button legends and the fuel control handles. */
	void BuildSwitchParts();
	void UpdateSwitchParts(double Dc);
	void BuildGeneric();
	/** Per control: its own positions' index in GenericNames, or -1. */
	TArray<int32> GenericOf;
	TArray<TArray<FString>> GenericNames;
	TArray<int32> GenericPos;
	/** A pointer's angle or a lever's state for any control that has one (light, systems or generic). */
	bool LeverOn(const FCockpitControlTag& T, int32 K) const;
	double PointerDeg(const FCockpitControlTag& T, int32 K) const;

	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Shell;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<UTextureRenderTarget2D>> Screens;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ScreenMaterials;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Structure;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Legends;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> LabelMaterial;
	/** Soft light standing in for daylight bounced off the panels and floor, so the overhead isn't black. */
	UPROPERTY() TObjectPtr<class UPointLightComponent> Fill;
	/** The flight deck lights, each worked by one of the ECockpitLight controls. */
	UPROPERTY() TArray<TObjectPtr<class ULocalLightComponent>> Lamps;
	TArray<uint8> LampLight;
	TArray<float> LampCandela;
	/** The light knobs' pointers, turned to each knob's setting. */
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Pointers;
	TArray<int32> PointerControl;
	/** The light switches' levers, flipped to each switch's state. */
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Levers;
	TArray<int32> LeverControl;
	/** Push button legends (OFF, PRESS, ISLN, AVAIL, ON), each shown while it should be lit. */
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Annuns;
	TArray<int32> AnnunControl;
	TArray<uint8> AnnunMode;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> AnnunMaterial;
	/** The fuel control switches' handles, up at RUN and down at CUTOFF. */
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Handles;
	TArray<int32> HandleControl;
	/** P11's working circuit breakers: a black cap on a white collar that shows when it is pulled. */
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Breakers;
	TArray<int32> BreakerControl;
	/** Each light's setting, 0 (off) to 1 (bright), in fifths; the storm switch is 0 or 1. */
	float LightLevel[int32(ECockpitLight::Count)] = {};
	bool bLightsSet = false;
	/** Where each part's pivot sits, relative to this component. */
	TArray<FVector> PartPivot;
	TArray<FCockpitControlTag> Controls;
	int32 NextScreen = 0;
	TArray<bool> ScreenUsed;
	double LastPfdDraw = 0, LastOtherDraw = 0;   // when the PFD, and the screen in turn, were last redrawn
	bool bSidesticks = false;
	bool bLight = false;
	/** The wipers' sweep about each pane's normal (in Unreal's frame), the sign that sweeps the arm
	 *  up the glass, and where each is in its cycle (0 parked, 0.5 at the far end). */
	FVector WiperAxisUe[2];
	double WiperSign[2] = { 1, 1 }, WiperPhase[2] = { 0, 0 }, WiperWait[2] = { 0, 0 };
	/** Rain on the windshield: drops over each wiper's sweep, placed by their distance out along
	 *  the arm and their angle from the parked arm. They gather with the rain and the airspeed,
	 *  run off across the glass in flight, and the blade clears them as it passes. */
	struct FDrop { double R, Angle, Size; };
	TArray<FDrop> Drops[2];
	FVector WiperParkUe[2];
	double WiperLengthM = 0, RainDue[2] = { 0, 0 }, RainRedraw = 0, RainLog = 3.0;
	float RainRandom = 0.37f;
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> RainDrops[2];
	void UpdateRain(const AAircraftPawn* Plane, double Dt, const double BladeDeg[2]);
public:
	/** How many drops are on the glass, both sides together. */
	int32 GetRainDropCount() const { return Drops[0].Num() + Drops[1].Num(); }
};
