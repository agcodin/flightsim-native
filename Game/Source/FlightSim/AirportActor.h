#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AirportActor.generated.h"

class ACesiumGeoreference;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FAirport;
struct FRunway;
struct FStand;

/**
 * An airport's runways built from Game/Data/runways.json: paved surfaces with collision (JSBSim's
 * ground traces land on them) and FAA-style painted markings, namely threshold keys, the runway
 * number and L/C/R letter, centreline dashes, aiming points, touchdown zone bars and edge lines.
 * Taxiways and aprons come from OpenStreetMap, with yellow centrelines and hold-short lines, and so
 * do the buildings, extruded from their outlines, and the stands, which get jet bridges. Taxiway
 * signs stand at the hold-short lines and before junctions of named taxiways.
 */
UCLASS()
class FLIGHTSIM_API AAirportActor : public AActor
{
	GENERATED_BODY()

public:
	AAirportActor();

	/** Builds the meshes. Every runway must already be resolved (have its heights). */
	void Build(const FAirport& Airport, const ACesiumGeoreference* Geo);

	/** The point Along metres from a runway end towards the other, Across metres to the right and Up above the surface, in world space. */
	/** Whether a parked airliner stands at this stand (only ever at the departure airport). */
	static bool IsStandTaken(const FAirport& Airport, const FStand& Stand) { return ParkedType(Airport, Stand) != nullptr; }
	/** The airliner parked at this stand, or null. It always leaves room for the ones beside it and for the player. */
	static const struct FAircraftType* ParkedType(const FAirport& Airport, const FStand& Stand);
	/**
	 * Whether aircraft at two stands keep GapM between them. PushM also sweeps the first one that
	 * far straight back, for its pushback.
	 */
	static bool StandsClear(const FStand& A, const struct FAircraftType& TypeA, const FStand& B, const struct FAircraftType& TypeB, double GapM, double PushM = 0);
	/** Whether this type at the stand is clear of every parked airliner and of the player's gate. */
	static bool FitsAmongParked(const FAirport& Airport, const FStand& Stand, const struct FAircraftType& Type);
	/** The control tower camera's position at the airport nearest Near (within 15 km), if it has a tower or a tall building. */
	/** Puts the beacon and the tower camera on a control tower drawn with the obstacles, if the airport draws none itself. */
	void UseTower(const FVector& CabFloor, const FVector& Up);
	static bool FindTowerEye(const UWorld* World, const FVector& Near, FVector& Eye);

	/**
	 * Starts or ends the turnaround at a stand (an index into the airport's Stands) for an aircraft
	 * of this type: the jet bridges swing to its doors and the service vehicles drive in from the
	 * service road, or the vehicles drive off and the bridges pull back. bQuick does it in a few
	 * seconds, for an aircraft about to move.
	 */
	void ServeStand(int32 StandIndex, const struct FAircraftType& Type, bool bServe, bool bQuick = false);

	/** The turnaround's parts, one bit each, which ServeItems sends or takes away on their own. */
	enum EService : uint32 { SvcBridge = 1, SvcPower = 2, SvcFuel = 4, SvcBaggage = 8, SvcCatering = 16, SvcChocks = 32, SvcAll = 63 };
	/** Sends (bOn) or takes away the parts in Items at a stand, leaving the others as they are. */
	void ServeItems(int32 StandIndex, const struct FAircraftType& Type, uint32 Items, bool bOn, bool bQuick = false);
	/** The parts at a stand now (sent, driving in or parked). */
	uint32 GetServed(int32 StandIndex) const { return StandInfo.IsValidIndex(StandIndex) ? StandInfo[StandIndex].Served : 0; }
	/** Whether a jet bridge at the stand is docked (all the way out) at left door Door, 0 the first. */
	bool BridgeDocked(int32 StandIndex, int32 Door) const
	{
		return JetBridges.ContainsByPredicate([&](const FBridge& B) { return B.Stand == StandIndex && B.Door == Door && B.T > 0.98 && B.Target > 0.5; });
	}
	bool StandHasBridges(int32 StandIndex) const { return StandInfo.IsValidIndex(StandIndex) && !StandInfo[StandIndex].Bridges.IsEmpty(); }
	const FString& GetIcao() const { return Icao; }
	FString StandName(int32 StandIndex) const { return StandInfo.IsValidIndex(StandIndex) ? StandInfo[StandIndex].Ref : FString(); }
	/** The stand an aircraft with its nose at Nose (world space) is parked on, facing in and within a few metres of the stop mark; -1 if none. */
	int32 StandAt(const FVector& Nose, const FVector& Forward) const;

	/** One service vehicle as its own mesh, for things that move it (the tug at a pushback). */
	static UProceduralMeshComponent* MakeVehicle(AActor* Owner, USceneComponent* Parent, uint8 Kind, double Lift);

	static FVector RunwayPoint(const FRunway& Rwy, int32 End, double Along, double Across, double Up, const ACesiumGeoreference* Geo);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	/** OpenStreetMap's buildings on the airfield, extruded; no collision. */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Buildings;

	/**
	 * Runway, approach and taxiway lights, one instanced sphere each: white, green and red.
	 * The material (M_AirportLight) grows them with distance so they stay visible from afar.
	 */
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Lights;

	/**
	 * Airliners parked at the departure airport's gates (our own 777 model, scaled down where the
	 * stands are close together), at about 45% of them, never at the player's -Gate= stand.
	 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class USkeletalMeshComponent>> Parked;

	/** Taxiway sign legends, one per sign face; the sign boards themselves are in Buildings. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UTextRenderComponent>> SignTexts;
	/** Sign legends not made yet. Each is a component of its own and slow to make, so they wait
	 *  until the camera is near enough to read them (StepSignTexts). */
	struct FSignLegend
	{
		FVector Pos;
		FRotator Rot;
		FString Text;
		FColor Colour;
		double SizeM = 0;   // letter height, or 0 for a taxiway sign's
	};
	TArray<FSignLegend> WaitingLegends;
	void StepSignTexts();
	/** The rest of a distant airport's Build, run on the next frame. */
	TFunction<void()> FinishBuild;

	/**
	 * Switches the stop bars of runway RunwayIdent's holding positions within RadiusM of the point
	 * off or back on. Returns how many bars changed.
	 */
	int32 SetStopBars(const FString& RunwayIdent, double Lat, double Lon, double RadiusM, bool bLit);

	/** How strongly the lights glow: high by day, low at night (set by the game mode). */
	void SetLightBrightness(double Brightness);
	/** The light a floodlit apron throws back up at an aircraft here, for its paint's ApronBounce. */
	FLinearColor ApronBounceAt(const FVector& WorldPos) const;
	static void SetApronBounce(class UPrimitiveComponent* Aircraft, const FLinearColor& Light);

	/** Turns each PAPI light red or white for the camera's angle above it. */
	virtual void Tick(float DeltaSeconds) override;

	FString Icao;
	/** False if OpenStreetMap hadn't answered yet, so the game mode builds it again once it has. */
	bool bBuiltWithOsm = false;
	/** The airport's PavementsVersion when it was built. */
	int32 BuiltPavementsVersion = 0;

private:
	enum ELight : int32 { White, Green, Red, Amber, Blue, NumColours };
	/** One PAPI box: white above its angle, red below. Both instances exist; one is shrunk to nothing. */
	struct FPapi
	{
		FVector Pos, Up;
		double AngleDeg;
		int32 WhiteIndex, RedIndex;
		bool bWhite;
		/** Out along the approach it serves; the boxes show nothing from behind or abeam. */
		FVector Facing = FVector::ZeroVector;
		bool bSeen = true;
	};
	TArray<FPapi> Papis;
	/** A PAPI box's light, bigger than a runway light so the four read clearly from miles out. */
	static constexpr double PapiSize = 1.0;
	/**
	 * Runway lights whose colour depends on the direction they're seen from: threshold bars (green
	 * from the approach, red from the runway), touchdown zone lights, the red and red-and-white
	 * centreline over the last 900 m and the amber edge lights over the last 600 m. Each runway
	 * keeps two sets, one for looking towards end 1 and one for looking towards end 0, and the
	 * camera's heading picks which set is shown.
	 */
	struct FSwapLight
	{
		ELight Colour;
		int32 Index;
		FVector Pos;
		float Size;
	};
	struct FDirectional
	{
		FVector Dir;  // from end 0 towards end 1
		int32 State = -1;
		TArray<FSwapLight> Sets[2];
	};
	TArray<FDirectional> Directional;
	/** Runway guard lights, in pairs that flash in turn (a wig-wag) about 50 times a minute each. */
	struct FGuard
	{
		int32 Index;
		FVector Pos;
		bool bSecond;
	};
	TArray<FGuard> Guards;
	/**
	 * Lights that flash on their own clock: the approach lights' sequenced flashers (the "rabbit"
	 * that runs towards the runway twice a second), runway end identifier strobes, and the airport
	 * beacon's white and green. Each is on for OnTime of every Period seconds, starting Phase of the
	 * way through it. They live in their own small instanced meshes so flashing them is cheap.
	 */
	struct FFlash
	{
		int32 Index;
		FVector Pos;
		float Size;
		double Period, Phase, OnTime;
		bool bGreen;
		bool bOn = false;
		/** Out along the approach for strobes aimed down it (zero for those seen all round). */
		FVector Facing = FVector::ZeroVector;
	};
	TArray<FFlash> Flashes;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> FlashWhite;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> FlashGreen;
	/** One stop bar: its red lights, where it is (metres east and north of the airport) and the runway it guards. */
	struct FStopBar
	{
		TArray<int32> Indices, PoolIndices;
		TArray<FVector> Pos;
		FVector2D Local;
		int32 Runway;
		bool bLit = true;
	};
	TArray<FStopBar> StopBars;
	TArray<FString> RunwayIdents[2];   // per runway: [0] its end 0 ident, [1] end 1

	/** A flat frame round one point of the airport, for things that move: metres east, north and up to actor space. */
	struct FFlatFrame
	{
		FVector2D Ref = FVector2D::ZeroVector;
		FVector Origin = FVector::ZeroVector, East = FVector::ForwardVector, North = FVector::RightVector, Up = FVector::UpVector;
		FVector At(const FVector2D& P, double Z) const { return Origin + (East * (P.X - Ref.X) + North * (P.Y - Ref.Y) + Up * Z) * 100.0; }
	};
	/** One jet bridge: where its cab rests, where it docks, and how far along it is (0 rest, 1 docked). */
	struct FBridge
	{
		int32 Stand = -1, Door = 0, Section = 0;
		FVector2D Gate, RestCab, RestDir, DockCab, DockDir;
		double Floor0 = 4.6, RestFloor = 4.6, DockFloor = 4.6;
		double T = 0, Target = 0, Rate = 0.05;
		bool bDirty = true;
		FFlatFrame Frame;
	};
	TArray<FBridge> JetBridges;
	/** What we know about each stand: its frame, axes and code letter. */
	struct FStandInfo
	{
		FVector2D Nose, Fwd;
		TCHAR Code = 'C';
		double Pitch = 0;
		FFlatFrame Frame;
		TArray<int32> Bridges;
		bool bServed = false;
		uint32 Served = 0;   // EService bits
		FVector2D Board = FVector2D::ZeroVector;   // the docking guidance board, if BoardZ > 0
		double BoardZ = 0;
		FString Ref;
		/** Its gate stands clear of every building: a stand left on the map after its terminal was torn down. */
		bool bOrphan = false;
	};
	/** The board's display, moved to whichever stand the player is pulling into. */
	TObjectPtr<class UTextRenderComponent> DockText;
	bool bOwnTower = false;
	int32 BeaconFlash = INDEX_NONE;   // the beacon's white flash in Flashes, with the green one after it
	FVector TowerEyeLocal = FVector::ZeroVector;   // in the actor's frame; zero if it has no tower
	int32 DockStand = -1;
	float LightZoom = 1.0f;
	FString DockShown;
	void UpdateDockingBoard();
	TArray<FStandInfo> StandInfo;
	/** A service vehicle driving to or from a stand, or parked at it. */
	struct FMover
	{
		TObjectPtr<UProceduralMeshComponent> Mesh;
		int32 Stand = -1;
		TArray<FVector2D> Path;
		TArray<bool> Reverse;   // per segment: driven backwards
		double S = 0, Delay = 0;
		bool bLeaving = false, bDone = false;
		FVector2D SpotFwd;
		uint32 Item = 0;   // the EService part it belongs to
	};
	TArray<FMover> Movers;
	/** Counts down to the next time the moving vehicles' apron light is set. */
	double VehicleLightClock = 0;
	/** Apron traffic: tugs with baggage carts, fuel and catering trucks driving the service road in front of the stands, stand to neighbouring stand. */
	struct FRoamer
	{
		TObjectPtr<UProceduralMeshComponent> Mesh;
		int32 From = -1, To = -1, Prev = -1;
		double S = 0, Wait = 0, Speed = 6.0;
	};
	TArray<FRoamer> Roamers;
	/** Each stand's neighbours along the service road, and its point on the road. */
	TArray<TArray<int32>> RoadNext;
	TArray<FVector2D> RoadPoint;
	void SetUpApronTraffic();
	void StepApronTraffic(double Dt);
	void BuildBridgeSection(FBridge& Br);
	void StepTurnarounds(double Dt);
	int32 PlayerStand = -1;
	FVector PlayerStart = FVector::ZeroVector;   // the player's position last tick
	double PlayerMoving = 0;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Bridges;
	double AirportLat = 0, AirportLon = 0;
	int32 WigWag = -1;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> LightMaterials;
	/** Glow on the ground under the lights, one instanced quad per light, per colour (night only). */
	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Pools;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PoolMaterials;
	/** Spotlights on the apron floodlight masts (night only). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class USpotLightComponent>> Floods;
	/** How bright each is, less where they stand close together. */
	TArray<float> FloodShare;
	/** M_Building: vertex colours, and windows lit at night on the walls. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BuildingMaterial;
	/** The sign boards (M_SignLit) and legends (M_SignText), glowing at night. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SignMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SignTextMaterial;
	double LightBrightness = 30;
};
