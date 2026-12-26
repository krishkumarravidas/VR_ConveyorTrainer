#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerVRConsole.generated.h"

class ATrainerButton;
class ATrainerPanel;
class ATrainerProcedureManager;
class UStaticMeshComponent;
class USceneComponent;

/**
 * VR front end for the fault trainer (the desktop map uses keys 1-5 and a HUD instead).
 *  - A fault stand at this actor's location: a yellow sign with six push buttons (faults 1-5 and free play).
 *    Poke a button with a fingertip or controller tip.
 *  - A small checklist clipboard fixed above the LEFT hand (it moves with the hand, not the head):
 *    the fault, the current step and hint, the steps around it, and the latest message.
 * Without a headset (desktop testing of the VR map) the checklist sits at the lower left of the view instead.
 * The stand faces along this actor's +X axis.
 */
UCLASS(Blueprintable)
class VR_CONVEYORTRAINER_API ATrainerVRConsole : public AActor
{
	GENERATED_BODY()

public:
	ATrainerVRConsole();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Where the checklist sits relative to the left grip (cm, grip space: X forward, Z up). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Menu")
	FVector HandOffset = FVector(-2.f, 0.f, 13.f);

	/** Checklist rotation relative to the left grip (its face points back up toward the eyes). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Menu")
	FRotator HandRotation = FRotator(35.f, 180.f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Menu")
	float HandScale = 0.3f;

	/** Checklist position in front of the camera when no headset is in use. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Menu")
	FVector NoHeadsetOffset = FVector(48.f, -20.f, -9.f);

	/** How many steps the checklist shows at once (current step and those around it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Menu")
	int32 VisibleSteps = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stand")
	float StandHeight = 105.f;

	UFUNCTION(BlueprintPure, Category = "Trainer")
	ATrainerPanel* GetHandPanel() const { return HandPanel; }

	UFUNCTION(BlueprintPure, Category = "Trainer")
	TArray<ATrainerButton*> GetButtons() const;

	/** Where the checklist ended up: "LeftHand", "Camera" or "None". */
	UFUNCTION(BlueprintPure, Category = "Trainer")
	FString GetHandAttachMode() const { return AttachMode; }

	/** Current checklist text (title, body, footer), for tests. */
	UFUNCTION(BlueprintPure, Category = "Trainer")
	FString GetChecklistText() const { return LastTitle + TEXT("\n") + LastBody + TEXT("\n") + LastFooter; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Stand")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Stand")
	TObjectPtr<UStaticMeshComponent> Post;

	UPROPERTY(VisibleAnywhere, Category = "Stand")
	TObjectPtr<UStaticMeshComponent> Base;

private:
	UFUNCTION() void HandleButton(ATrainerButton* Button);
	UFUNCTION() void HandleChanged();
	UFUNCTION() void HandleMessage(const FString& Text, bool bWrongOrder);

	void BuildStand();
	void TryAttachHandPanel();
	void Refresh();

	TWeakObjectPtr<ATrainerProcedureManager> Manager;

	UPROPERTY(Transient) TObjectPtr<ATrainerPanel> Sign;
	UPROPERTY(Transient) TArray<TObjectPtr<ATrainerButton>> Buttons;
	UPROPERTY(Transient) TObjectPtr<ATrainerPanel> HandPanel;

	FString AttachMode = TEXT("None");
	float AttachRetry = 0.f;
	double FeedbackUntil = 0.0;
	FString LastWorkHint;
	FString LastTitle, LastBody, LastFooter;
};
