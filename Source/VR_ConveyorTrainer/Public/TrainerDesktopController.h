#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CameraModifier.h"
#include "TrainerDesktopController.generated.h"

class ATrainerProcedureManager;

/** Lowers the view while the character crouches (the template camera sits on the head bone, which crouch does not move). */
UCLASS()
class VR_CONVEYORTRAINER_API UTrainerCrouchCameraModifier : public UCameraModifier
{
	GENERATED_BODY()

public:
	virtual bool ModifyCamera(float DeltaTime, struct FMinimalViewInfo& InOutPOV) override;

	/** How far the eye drops when crouched (cm). */
	float CrouchDrop = 75.f;

	float CurrentDrop = 0.f;
};

/**
 * Desktop (no headset) controls for the first-person template character:
 *  WASD / mouse / Space come from the template input (IMC_Default + IMC_MouseLook).
 *  Ctrl (hold) or C (toggle): crouch.  E: use what you look at.  1-5: start a fault.  0: free play.
 * Look-at uses the same ITrainerInteractable path as VR poke, so parts behave the same in both.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerDesktopController : public APlayerController
{
	GENERATED_BODY()

public:
	ATrainerDesktopController();

	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void PlayerTick(float DeltaTime) override;

	/** How far you can reach to use something (cm from the eye). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desktop")
	float Reach = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Desktop")
	float CrouchedHalfHeight = 40.f;

	UFUNCTION(BlueprintPure, Category = "Desktop")
	AActor* GetFocus() const { return Focus.Get(); }

	UFUNCTION(BlueprintPure, Category = "Desktop")
	bool IsCrouching() const;

	/** Same as tapping C: crouch stays on until toggled off (for menus / tests). */
	UFUNCTION(BlueprintCallable, Category = "Desktop")
	void SetCrouchToggled(bool bOn) { bCrouchToggled = bOn; }

	ATrainerProcedureManager* GetManager() const { return Manager.Get(); }

	/** Test hook: press and release a key through the normal input path (same as the keyboard). */
	UFUNCTION(BlueprintCallable, Category = "Desktop")
	void SimulateKeyTap(FKey Key);

	/** Debug: the last look-at ray and what it touched. */
	UFUNCTION(BlueprintCallable, Category = "Desktop")
	void GetLastTrace(FVector& Start, FVector& End, TArray<AActor*>& Touched) const { Start = LastStart; End = LastEnd; Touched = LastTouched; }

private:
	void UpdateFocus();
	void SetupCrouch();

	TWeakObjectPtr<AActor> Focus;
	TWeakObjectPtr<ATrainerProcedureManager> Manager;
	bool bCrouchToggled = false;
	TArray<FKey> PendingRelease;
	FVector LastStart = FVector::ZeroVector;
	FVector LastEnd = FVector::ZeroVector;
	TArray<AActor*> LastTouched;

	UPROPERTY(Transient)
	TObjectPtr<UTrainerCrouchCameraModifier> CrouchMod;
};
