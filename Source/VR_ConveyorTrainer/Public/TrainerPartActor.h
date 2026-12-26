#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerInteractable.h"
#include "TrainerProcedureTypes.h"
#include "TrainerPartActor.generated.h"

class UBoxComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class ATrainerProcedureManager;

/**
 * Makes existing level pieces (guards, covers, isolators, buttons, faulty parts) interactive without replacing them.
 * The pieces stay where the level put them; this actor moves / swaps them when an action is accepted.
 *
 * Input-agnostic: anything that calls ITrainerInteractable::Interact (desktop look + E, VR poke, a future grab
 * or the left-hand menu via ATrainerProcedureManager::TryPartAction) goes through the same procedure checks.
 * Actions run in order and loop (Open -> Close -> Open...). The action id is "Verb.PartId".
 */
UCLASS(Blueprintable)
class VR_CONVEYORTRAINER_API ATrainerPartActor : public AActor, public ITrainerInteractable
{
	GENERATED_BODY()

public:
	ATrainerPartActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	FName PartId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	FString DisplayName;

	/** Level actors this part drives. They are made movable at BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	TArray<TObjectPtr<AActor>> Targets;

	/** The touch / look-at zone covers the first N targets (0 = all). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	int32 ZoneTargetCount = 0;

	/** Extra size around the targets that still counts as looking at / touching the part (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	float ZoneMargin = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	TArray<FTrainerPartAction> Actions;

	/** World transforms of each target when open (Open / Close effects). Same order as Targets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Open")
	TArray<FTransform> OpenTransforms;

	/** Local offset for Press / Latch (cm, in the first target's space). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Open")
	FVector PressLocalOffset = FVector(0.f, 0.5f, 0.f);

	/** Which targets the fault visuals apply to (empty = all). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault")
	TArray<int32> FaultTargetIndices;

	/** Fault pose: rotation about each target's bounds centre, then this world offset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault")
	FRotator FaultWorldRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault")
	FVector FaultWorldOffset = FVector::ZeroVector;

	/** Meshes used while faulty, same order as Targets (empty entry = keep). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault")
	TArray<TObjectPtr<UStaticMesh>> FaultMeshes;

	/** Material put on every slot of the fault targets while faulty (e.g. rust). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault")
	TObjectPtr<UMaterialInterface> FaultMaterial;

	/** Faulty targets stop spinning with the line (seized roller). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault")
	bool bFaultStopsSpin = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault", meta = (MultiLine = true))
	FString FaultNote;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part|Fault", meta = (MultiLine = true))
	FString HealthyNote = TEXT("Looks OK.");

	/** Boxes shown by ShowMarkers (padlock + tag, belt clamps). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	TArray<FTrainerMarker> Markers;

	/** Off when real items (padlock, clamps) are fitted by hand instead of the marker boxes. */
	bool bUseMarkerBoxes = true;

	// ---- hands-on work: a hand moves the part between its open and closed pose
	FTransform GetClosedTransform(int32 Index) const { return ClosedTransforms.IsValidIndex(Index) ? ClosedTransforms[Index] : FTransform::Identity; }
	FTransform GetPoseAt(int32 Index, float Alpha) const;
	/** Bounds of all targets as the level placed them. */
	FBox GetClosedBox() const { return ClosedBox; }
	/** Touch zone as it is now. */
	FBox GetZoneBox() const;
	/** First target held at this transform; the others keep their place around it. */
	void SetCarried(const FTransform& FirstTarget);
	/** 0 = closed pose, 1 = open pose. */
	void SetPreview(float Alpha);
	/** The hand let go: ease to where the part belongs (open or closed). */
	void EndManual();

	// ---- runtime API (also used by the VR side later)

	/** "Verb.PartId" of the action the next interaction will try. */
	UFUNCTION(BlueprintPure, Category = "Part")
	FName GetNextAction() const;

	UFUNCTION(BlueprintPure, Category = "Part")
	FString GetNextPrompt() const;

	UFUNCTION(BlueprintPure, Category = "Part")
	ETrainerActionEffect GetNextEffect() const;

	/** Apply the next action's effect and move on to the following action. Called by the manager once accepted. */
	UFUNCTION(BlueprintCallable, Category = "Part")
	void ApplyNextAction();

	UFUNCTION(BlueprintCallable, Category = "Part")
	void SetFaultActive(bool bActive);

	UFUNCTION(BlueprintPure, Category = "Part")
	bool IsFaultActive() const { return bFault; }

	UFUNCTION(BlueprintPure, Category = "Part")
	bool IsLatched() const { return bLatched; }

	UFUNCTION(BlueprintPure, Category = "Part")
	bool IsOpen() const { return bOpen; }

	UFUNCTION(BlueprintPure, Category = "Part")
	bool HasAction(FName Verb) const;

	/** Make Verb the next action (no effect is applied). */
	UFUNCTION(BlueprintCallable, Category = "Part")
	void SetNextActionByVerb(FName Verb);

	UFUNCTION(BlueprintPure, Category = "Part")
	FString GetInspectNote() const { return bFault && !FaultNote.IsEmpty() ? FaultNote : HealthyNote; }

	/** Back to the level's state: closed, released, unlocked, healthy, first action. */
	UFUNCTION(BlueprintCallable, Category = "Part")
	void ResetPart();

	UFUNCTION(BlueprintPure, Category = "Part")
	bool IsHovered() const { return bHovered; }

	bool IsSpinBlocked(const AActor* Actor) const;
	float GetZoneVolume() const;

	// ITrainerInteractable
	virtual bool CanInteract_Implementation() const override;
	virtual void SetHovered_Implementation(bool bInHovered) override;
	virtual void Interact_Implementation() override;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Part")
	TObjectPtr<USceneComponent> Root;

	/** Look-at / poke target. Overlaps the Visibility channel only, never blocks walking. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part")
	TObjectPtr<UBoxComponent> TouchZone;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> MarkerComps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> SavedMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> SavedMaterials;

private:
	void CaptureTargets();
	void BuildZone();
	void BuildMarkers();
	void SetMarkersVisible(bool bVisible);
	void ApplyFaultVisuals();
	void RestoreTarget(int32 Index);
	bool IsFaultTarget(int32 Index) const;
	void ReleasePress();

	TArray<FTransform> ClosedTransforms;
	TArray<FTransform> PressBase;
	TArray<int32> SavedMaterialStart;

	int32 ActionIndex = 0;
	bool bOpen = false;
	bool bFault = false;
	bool bLatched = false;
	bool bHovered = false;
	float OpenAlpha = 0.f;
	bool bManual = false;
	float SettleAlpha = 1.f;
	TArray<FTransform> ManualBase;
	TArray<FTransform> SettleFrom;
	FBox ClosedBox = FBox(FVector::ZeroVector, FVector::ZeroVector);
	void BeginManual();
	FTimerHandle PressTimer;
	TWeakObjectPtr<ATrainerProcedureManager> Manager;
};
