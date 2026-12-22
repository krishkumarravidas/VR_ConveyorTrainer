#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "TrainerDesktopHUD.generated.h"

class STrainerHud;
class SWidget;
class ATrainerDesktopController;
class ATrainerProcedureManager;
class ATrainerLineFlow;

/**
 * Desktop screen overlay (Slate): procedure card with the current step and checklist, line status,
 * look-at prompt, feedback toasts and the control keys. Reads everything from ATrainerProcedureManager,
 * so a VR wrist / left-hand menu can show the same data later.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerDesktopHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** How long feedback messages stay on screen (s). */
	UPROPERTY(EditAnywhere, Category = "HUD")
	float MessageSeconds = 7.f;

	ATrainerDesktopController* GetTrainerController() const;
	ATrainerProcedureManager* GetManager() const;
	ATrainerLineFlow* GetFlow() const;

private:
	TSharedPtr<STrainerHud> Hud;
	TSharedPtr<SWidget> Root;
	mutable TWeakObjectPtr<ATrainerLineFlow> Flow;
};
