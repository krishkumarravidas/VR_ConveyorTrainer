#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerWarehouse.generated.h"

class UStaticMesh;

/**
 * Warehouse scenery along the walls of the U-line hall: racking, pallets, a forklift, dock doors, floor lines.
 * Nothing here is part of the training. Spawned by the procedure manager at play, so the maps and their baked
 * lighting stay as they are. One instanced component per model keeps the draw calls low on a headset.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerWarehouse : public AActor
{
	GENERATED_BODY()

public:
	ATrainerWarehouse();
	virtual void BeginPlay() override;

	/** World boxes that block walking. */
	UFUNCTION(BlueprintCallable, Category = "Warehouse")
	TArray<FBox> GetBlockers() const { return Blockers; }

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	TArray<FBox> Blockers;
};
