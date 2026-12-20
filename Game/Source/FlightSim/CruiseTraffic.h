#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Traffic.h"
#include "CruiseTraffic.generated.h"

class USkeletalMeshComponent;
class UInstancedStaticMeshComponent;

/**
 * Airliners in the cruise around the player, so TCAS and the window have something to show away
 * from the airports. With the player above 10,000 ft one appears every two or three minutes 25 to
 * 40 nm ahead, flying the other way 1,000 or 2,000 ft above or below (never at the same level), and
 * goes once it is 60 nm off. They fly straight at a steady speed and height. -NoCruiseTraffic turns
 * them off. -TcasTest sends one at the player on a collision course 7 nm ahead once it is 3,000 ft
 * above the ground, at any height, for testing the resolution advisories.
 *
 * Above 26,000 ft (-ContrailFt= to change it) each leaves a contrail behind its two engines:
 * stretched white puffs laid every half second, thickening a little behind the engines, then
 * spreading and fading over 45 s, about 5 nm of trail at cruise speed.
 */
UCLASS()
class FLIGHTSIM_API ACruiseTrafficActor : public AActor
{
	GENERATED_BODY()
public:
	ACruiseTrafficActor();
	virtual void Tick(float DeltaSeconds) override;
	TArray<FTrafficInfo> GetTraffic() const;

private:
	struct FCruise
	{
		TObjectPtr<USkeletalMeshComponent> Mesh;
		FString Callsign;
		double Lat = 0, Lon = 0, AltFt = 0, HeadingDeg = 0, Kts = 0;
		double EngineY = 5.5, EngineX = 18.0;   // metres out from the centreline and back from the nose
		TObjectPtr<UInstancedStaticMeshComponent> Trail;
		struct FPuff { FVector At, Fwd; double Born; };
		TArray<FPuff> Puffs;
		double NextPuff = 0;
		bool bTrailLogged = false;
	};
	void UpdateTrail(FCruise& C, const FVector& At, const FVector& Fwd, const FVector& Right);
	double ContrailFt = 26000;
	TArray<FCruise> Planes;
	double Clock = 0, NextSpawn = 60;
	bool bTcasTest = false, bTcasSent = false, bOff = false;
	FRandomStream Rng;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> Meshes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Trails;
	void Spawn(const class AAircraftPawn* Me, double AheadNm, double OffDeg, double HeadingDeg, double AltFt, double Kts);
	void Place(FCruise& C);
};
