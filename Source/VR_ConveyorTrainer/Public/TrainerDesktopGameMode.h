#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "TrainerDesktopGameMode.generated.h"

/** Desktop trainer: template first-person character + crouch/use controller + procedure HUD. */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerDesktopGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ATrainerDesktopGameMode();
};
