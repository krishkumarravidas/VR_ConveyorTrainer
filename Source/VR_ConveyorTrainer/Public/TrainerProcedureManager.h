#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerProcedureTypes.h"
#include "TrainerProcedureManager.generated.h"

class ATrainerPartActor;
class ATrainerHandsOn;
class AStaticMeshActor;
class UMaterialInstanceDynamic;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FTrainerProcedureChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTrainerPartActionDone, ATrainerPartActor*, Part, ETrainerActionEffect, Effect);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTrainerProcedureMessage, const FString&, Message, bool, bWrongOrder);

/**
 * Fault scenarios + lockout/repair procedure for the U-line. Place one per level.
 *
 * Everything goes through TryAction("Verb.PartId"): parts call it when interacted with (desktop E, VR poke,
 * a later VR grab) and a VR left-hand menu can call it directly. The manager checks the step order,
 * reports wrong-order attempts, then lets the part apply its effect.
 * It also runs the line visuals: rollers spin while running, stack light and cabinet lamps show the state.
 */
UCLASS(Blueprintable)
class VR_CONVEYORTRAINER_API ATrainerProcedureManager : public AActor
{
	GENERATED_BODY()

public:
	ATrainerProcedureManager();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
	TArray<FTrainerScenario> Scenarios;

	/** Seconds the line keeps running with the fault before it trips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
	float TripDelay = 3.f;

	/** Static meshes that spin while the line runs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Line")
	TArray<FName> SpinMeshNames;

	/** Roller spin speed, degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Line")
	float SpinSpeed = 360.f;

	UPROPERTY(BlueprintAssignable, Category = "Procedure")
	FTrainerProcedureChanged OnChanged;

	UPROPERTY(BlueprintAssignable, Category = "Procedure")
	FTrainerProcedureMessage OnMessage;

	/** A part action was carried out (for sounds). */
	UPROPERTY(BlueprintAssignable, Category = "Procedure")
	FTrainerPartActionDone OnPartAction;

	/** How messages tell the trainee to pick a fault (desktop: keys, VR: the fault stand). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
	FString PickFaultHint = TEXT("Press 1-5");

	/** How messages tell the trainee to use a part again (desktop: E, VR: touch). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Procedure")
	FString UseAgainHint = TEXT("press E on it");

	// ---- control

	UFUNCTION(BlueprintCallable, Category = "Procedure")
	void StartScenario(int32 Index);

	/** Back to free play: everything reset, line running. */
	UFUNCTION(BlueprintCallable, Category = "Procedure")
	void EndScenario();

	/** Try the part's next action; applies it if allowed. */
	UFUNCTION(BlueprintCallable, Category = "Procedure")
	bool TryPartAction(ATrainerPartActor* Part);

	/** Try an action by id ("Verb.PartId"). If Part is null it is looked up from the id. */
	UFUNCTION(BlueprintCallable, Category = "Procedure")
	bool TryAction(FName Action, ATrainerPartActor* Part);

	// ---- state for HUD / VR menu

	UFUNCTION(BlueprintPure, Category = "Procedure")
	ETrainerPhase GetPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Procedure")
	int32 GetScenarioIndex() const { return ScenarioIndex; }

	UFUNCTION(BlueprintPure, Category = "Procedure")
	int32 GetCurrentStep() const { return StepIndex; }

	UFUNCTION(BlueprintPure, Category = "Procedure")
	bool IsLineRunning() const { return bLineRunning; }

	UFUNCTION(BlueprintPure, Category = "Procedure")
	int32 GetWrongOrderCount() const { return WrongCount; }

	UFUNCTION(BlueprintPure, Category = "Procedure")
	float GetElapsedSeconds() const;

	UFUNCTION(BlueprintPure, Category = "Procedure")
	FString GetStatusText() const;

	UFUNCTION(BlueprintCallable, Category = "Procedure")
	void GetLastMessage(FString& Text, FLinearColor& Color, float& AgeSeconds) const;

	UFUNCTION(BlueprintPure, Category = "Procedure")
	ATrainerPartActor* FindPart(FName PartId) const;

	/** The work done with hands and tools (spawned at play). */
	UFUNCTION(BlueprintPure, Category = "Procedure")
	ATrainerHandsOn* GetHandsOn() const { return HandsOn; }

	/** Is this action the current step (or allowed, in free play)? */
	bool IsExpected(FName Action) const;

	/** Tell the trainee something without counting it. */
	void PostNote(const FString& Text);

	const FTrainerScenario* GetScenario() const { return Scenarios.IsValidIndex(ScenarioIndex) ? &Scenarios[ScenarioIndex] : nullptr; }

private:
	void BuildDefaultScenarios();
	void Message(const FString& Text, const FLinearColor& Color, bool bWrong = false);
	void Accept(ATrainerPartActor* Part, ETrainerActionEffect Effect);
	void Trip();
	void SetLineRunning(bool bRun);
	void UpdateIndicators();
	void ResetAllParts();
	bool AnyEStopLatched() const;
	bool AnyIsolatorOff() const;
	int32 FindStepFor(FName Action, int32 From) const;
	static bool Matches(FName Pattern, FName Action);
	void ClearIndicatorFaults();
	bool IsUnlockDone() const;
	FString PartName(FName PartId) const;
	void SetSlotColor(AActor* Actor, FName SlotName, const FLinearColor& Color, bool bOn);

	UPROPERTY(Transient)
	TArray<TObjectPtr<ATrainerPartActor>> Parts;

	UPROPERTY(Transient)
	TObjectPtr<ATrainerHandsOn> HandsOn;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Spinners;

	UPROPERTY(Transient)
	TObjectPtr<AActor> StackLight;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LampRun;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LampFault;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LampOverload;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> ColorMIDs;

	ETrainerPhase Phase = ETrainerPhase::Sandbox;
	int32 ScenarioIndex = INDEX_NONE;
	int32 StepIndex = 0;
	int32 WrongCount = 0;
	bool bLineRunning = true;
	double StartTime = 0.0;
	double EndTime = 0.0;
	double TripAt = 0.0;

	FString LastMessage;
	FLinearColor LastColor = FLinearColor::White;
	double LastMessageTime = -100.0;
};
