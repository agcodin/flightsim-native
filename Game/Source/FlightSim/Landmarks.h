#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Landmarks.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;

/**
 * Landmarks the terrain and the OpenStreetMap buildings don't show, built from boxes at their real
 * size and place (positions from OpenStreetMap, dimensions from the published figures). The
 * first is the Golden Gate Bridge: two 227 m towers 1,280 m apart, the deck 67 m above the water
 * from anchorage to anchorage, the main cables hanging between them and the suspenders down to the
 * deck, in International Orange, with red lights on the tower tops at night. Built when the
 * flight starts within 100 km.
 */
UCLASS()
class FLIGHTSIM_API ALandmarkActor : public AActor
{
	GENERATED_BODY()

public:
	ALandmarkActor();
	void Init(double Lat, double Lon);
	void SetLightBrightness(double Brightness);
	virtual void Tick(float DeltaSeconds) override;

private:
	void BuildSuspensionBridge(const FString& Name, const FVector2D& SouthAnchor, const FVector2D& SouthTower, const FVector2D& NorthTower, const FVector2D& NorthAnchor,
		double TowerM, double DeckM, double WidthM, const FLinearColor& Colour);
	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Lights;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Glow;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Dot;
	double Brightness = 400, LightZoom = 0;
};
