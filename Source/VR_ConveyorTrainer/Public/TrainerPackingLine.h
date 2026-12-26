#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerPackingLine.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class ATrainerLineFlow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTrainerPackEvent, FName, Event, FVector, Location);

/**
 * Automated end-of-line packing cell, fed by the pallet flow.
 *  1. Every pallet fixture holds the product: a small electric motor, built up by ATrainerAssemblyLine on the way. At the end of the gravity outfeed a
 *     pick-and-place gantry's two jaws lift the finished motor out of the nest; the empty pallet then drops into the return bin (and goes back to the infeed).
 *  2. A box erector folds a carton from a stack of flat blanks onto the packing conveyor, which indexes it under the gantry.
 *  3. The gantry lowers the part into the carton.
 *  4. Lid station: a lid drops onto the carton.   5. Taping head: tape runs over the lid.
 *  6. Exit: the carton is lifted onto a floor pallet, four per layer, two layers. A full stack is shipped after a few seconds.
 * Everything pauses whenever the main line is stopped (faults, STOP, isolators).
 *
 * Local frame: origin = the carton position under the gantry, on the floor. Cartons travel along +X.
 * PickOffset is where the pallets stop at the end of the outfeed (set from the flow at play).
 */
UCLASS(Blueprintable)
class VR_CONVEYORTRAINER_API ATrainerPackingLine : public AActor
{
	GENERATED_BODY()

public:
	ATrainerPackingLine();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** End of the outfeed, local to this actor (only X/Y used; the gantry spans from here to the carton). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing")
	FVector PickOffset = FVector(0.f, 110.f, 0.f);

	/** Carton conveyor speed, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing")
	float ConveyorSpeed = 30.f;

	/** Seconds a full stack waits before it is shipped (cleared). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing")
	float ShipAfter = 5.f;

	/** Moving belt material (ribs move with the belt); uses the BeltTravel parameter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing")
	TObjectPtr<UMaterialInterface> BeltMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing|Look") TObjectPtr<UMaterialInterface> FrameMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing|Look") TObjectPtr<UMaterialInterface> SteelMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing|Look") TObjectPtr<UMaterialInterface> GuardMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing|Look") TObjectPtr<UMaterialInterface> PartMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Packing|Look") TObjectPtr<UMaterialInterface> DarkMaterial;

	UPROPERTY(BlueprintAssignable, Category = "Packing")
	FTrainerPackEvent OnPackEvent;

	/** Called by the flow while a pallet waits at the end of the outfeed: true once its part has been lifted off. */
	bool ReleaseAtEnd(int32 Carrier);

	/** How far the motor on this pallet is built: 0 bare housing, 1 + stator, 2 + rotor, 3 + end cover and screws. */
	int32 GetStage(int32 Carrier) const { return Stages.IsValidIndex(Carrier) ? Stages[Carrier] : 3; }
	void SetStage(int32 Carrier, int32 Stage) { if (Stages.IsValidIndex(Carrier)) { Stages[Carrier] = Stage; } }

	/** Where the motor on this pallet sits (world). */
	FTransform GetMotorTransform(int32 Carrier) const { return ProductOnFixture(Carrier); }

	/** Nest floor centre, fixture-local. */
	static FVector MotorOnFixture();

	UFUNCTION(BlueprintPure, Category = "Packing")
	int32 GetBoxesPacked() const { return BoxesPacked; }

	UFUNCTION(BlueprintPure, Category = "Packing")
	int32 GetBoxesShipped() const { return BoxesShipped; }

	UFUNCTION(BlueprintPure, Category = "Packing")
	int32 GetStackCount() const;

	/** Gantry state name and carton states, for tests. */
	UFUNCTION(BlueprintPure, Category = "Packing")
	FString GetDebugState() const;

	/** World location of the conveyor middle (for sounds). */
	UFUNCTION(BlueprintPure, Category = "Packing")
	FVector GetConveyorCentre() const;

private:
	enum class EGantry : uint8 { Home, Lower1, Grip, Raise1, ToPlace, Lower2, Release, Raise2, Return };
	enum class EBox : uint8 { Free, Erect, Move, Work, ToStack, Stacked };
	enum class EPart : uint8 { OnPallet, Gripped, Packed };

	struct FCarton
	{
		EBox State = EBox::Free;
		float X = 0.f;
		int32 Next = 0;
		float Erect = 0.f;
		float LidT = 0.f;
		float TapeT = 0.f;
		bool bFilled = false;
		float T = 0.f;
		int32 Slot = 0;
		TArray<TObjectPtr<UStaticMeshComponent>> Walls; // floor, 4 sides
		TArray<TObjectPtr<UStaticMeshComponent>> Product;
		TObjectPtr<UStaticMeshComponent> Foam;
		TObjectPtr<UStaticMeshComponent> Lid;
		TObjectPtr<UStaticMeshComponent> Tape;
	};

	UStaticMeshComponent* AddBox(FName Name, const FVector& Centre, const FVector& Size, UMaterialInterface* Mat, bool bCollide = true);
	UStaticMeshComponent* AddCyl(FName Name, const FVector& Centre, float Diameter, float Height, UMaterialInterface* Mat, const FRotator& Rot = FRotator::ZeroRotator);
	UStaticMeshComponent* MakeRuntime(UStaticMesh* Mesh, UMaterialInterface* Mat);
	void BuildStatic();
	void ApplyLook();
	void PlaceCarton(FCarton& C, const FVector& LocalBase);
	void SetCartonVisible(FCarton& C, bool bVisible);
	void UpdateGantry(float Dt);
	void UpdateCartons(float Dt);
	void UpdateParts();
	void PoseGantry();
	FVector PartGripLocal(int32 Carrier) const;
	TArray<TObjectPtr<UStaticMeshComponent>> MakeProduct();
	void PoseProduct(const TArray<TObjectPtr<UStaticMeshComponent>>& P, const FTransform& Base, bool bVisible, int32 Stage = 3);
	FTransform ProductOnFixture(int32 Carrier) const;
	FVector SlotLocal(int32 Slot) const;
	int32 CartonAtPack() const;
	int32 CarrierAtEnd() const;
	void Event(FName Name, const FVector& Local);

	UPROPERTY(VisibleAnywhere, Category = "Packing") TObjectPtr<USceneComponent> Root;

	// gantry moving parts
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Carriage;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Column;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Gripper;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> FingerA;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> FingerB;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Belt;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> ErectorArm;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> LidPlunger;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> TapeHead;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Blanks;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> RuntimeComps;
	/** Components of each pallet's product (also held in RuntimeComps). */
	TArray<TArray<TObjectPtr<UStaticMeshComponent>>> CarrierProducts;
	TArray<TWeakObjectPtr<AActor>> Fixtures;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BeltMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> CardMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> TapeMat;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> WoodMat;

	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CylMesh;
	/** Housing, stator, rotor, end cover, screws. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> MotorMeshes;

	TWeakObjectPtr<ATrainerLineFlow> Flow;
	TArray<FCarton> Cartons;
	TArray<EPart> PartState;
	TArray<int32> Stages;

	EGantry G = EGantry::Home;
	float GY = 0.f;      // carriage position along local Y
	float PickX = 0.f;   // where the current motor sits (local), set when a pick starts
	float PickY = 110.f;
	float GZ = 0.f;      // gripper bottom height
	float GOpen = 1.f;   // fingers 1 = open
	float GT = 0.f;
	int32 GCarrier = INDEX_NONE;
	int32 GCarton = INDEX_NONE;
	float BeltTravel = 0.f;
	float ErectArmT = 0.f;
	float FullFor = 0.f;
	int32 BoxesPacked = 0;
	int32 BoxesShipped = 0;
	int32 NextSlot = 0;
};
