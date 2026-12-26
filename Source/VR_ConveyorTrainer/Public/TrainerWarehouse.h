#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerWarehouse.generated.h"

class UStaticMesh;

/**
 * Warehouse scenery along the walls of the U-line hall: racking, pallets, a forklift, dock doors, floor lines.
 * Nothing here is part of the training. Placed in both U-line maps so it shows in the editor; the procedure manager
 * spawns one at play if a map has none. Everything is movable, so it never asks for a lighting rebuild. One instanced component per model keeps the draw calls low on a headset.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerWarehouse : public AActor
{
	GENERATED_BODY()

public:
	ATrainerWarehouse();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** World boxes that block walking. */
	UFUNCTION(BlueprintCallable, Category = "Warehouse")
	TArray<FBox> GetBlockers() const { return Blockers; }

private:
	void Build();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	/** Built here, never saved with the map. */
	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<USceneComponent>> Parts;

	TArray<FBox> Blockers;
};
