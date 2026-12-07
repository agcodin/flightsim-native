#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FlightSimGameMode.generated.h"

/** Puts each new player in the first aircraft placed in the level instead of spawning a pawn. */
UCLASS()
class FLIGHTSIM_API AFlightSimGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFlightSimGameMode();

protected:
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
};
