#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FlightWeather.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;

/** The weather a flight starts in, beyond what the single flags set. */
namespace FlightWeather
{
	/** What -Weather= takes. RANDOM picks one of the others for the place and the season; LIVE is the menu's -LiveWeather. */
	inline const TCHAR* const Kinds[] = { TEXT("RANDOM"), TEXT("LIVE"), TEXT("CLEAR"), TEXT("FEW"), TEXT("SCATTERED"), TEXT("BROKEN"), TEXT("OVERCAST"),
		TEXT("RAIN"), TEXT("STORM"), TEXT("SNOW"), TEXT("FOG") };
	/** A kind in words, for the menu. */
	FString Label(const FString& Kind);
	/**
	 * Turns -Weather= into -Clouds=, -Wind=, -Precip= and so on for an airport at this latitude, leaving
	 * any already given as they are. -Weather= itself is taken off, so a saved flight or a replay gets
	 * the same weather again. Also reads -Precip= for Precip().
	 */
	void ApplyToCommandLine(double Lat);
	/** This flight's -Precip=, in capitals. */
	const FString& Precip();
	/** How hard it is raining or snowing now, 0 to 1. It comes and goes over a few minutes. */
	double RainNow();
	/** "light rain", "thunderstorm" and so on for the ATIS, or empty. */
	FString Describe();
}

/**
 * The weather round the camera: falling rain or snow, lightning with thunder, and clouds that slowly
 * thicken and thin. Each drop is a thin streak as long as it moves past in a blink, so it
 * falls straight when parked and comes at the windscreen in flight.
 */
UCLASS()
class FLIGHTSIM_API AFlightWeatherActor : public AActor
{
	GENERATED_BODY()
public:
	AFlightWeatherActor();
	virtual void Tick(float DeltaSeconds) override;
	/** The cloud layer's material and how much it covers, to vary as time goes by. */
	void SetCloud(UMaterialInstanceDynamic* Material, double Coverage, double BaseM);

private:
	void UpdateDrops(double Dt, const FVector& Eye, const FVector& Up);
	void UpdateLightning(double Dt, const FVector& Eye, const FVector& Up);
	void Strike(const FVector& Eye, const FVector& Up);

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Bolt;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Flash;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Cloud;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BoltMaterial;
	TArray<FVector> Offsets;       // each drop from the camera, cm
	FVector LastEye = FVector::ZeroVector, EyeVelocity = FVector::ZeroVector;
	double CloudCover = 0, CloudBaseM = 800, CloudClock = 0, CloudPhase = 0;
	double NextStrike = 8, FlashClock = 1e9, HazeGain = 1;
	FRandomStream Rng;
};
