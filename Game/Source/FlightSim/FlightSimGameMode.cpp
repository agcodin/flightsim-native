#include "FlightSimGameMode.h"

#include "AircraftPawn.h"
#include "FlightSimHUD.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

AFlightSimGameMode::AFlightSimGameMode()
{
	DefaultPawnClass = nullptr;
	HUDClass = AFlightSimHUD::StaticClass();
}

void AFlightSimGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	for (TActorIterator<AAircraftPawn> It(GetWorld()); It; ++It)
	{
		if (!Cast<APlayerController>(It->GetController()))
		{
			NewPlayer->Possess(*It);
			return;
		}
	}
	Super::HandleStartingNewPlayer_Implementation(NewPlayer);
}
