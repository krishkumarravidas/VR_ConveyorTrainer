#include "TrainerDesktopGameMode.h"
#include "TrainerDesktopController.h"
#include "TrainerDesktopHUD.h"
#include "UObject/ConstructorHelpers.h"

ATrainerDesktopGameMode::ATrainerDesktopGameMode()
{
	static ConstructorHelpers::FClassFinder<APawn> PawnClass(TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter"));
	if (PawnClass.Succeeded())
	{
		DefaultPawnClass = PawnClass.Class;
	}
	PlayerControllerClass = ATrainerDesktopController::StaticClass();
	HUDClass = ATrainerDesktopHUD::StaticClass();
}
