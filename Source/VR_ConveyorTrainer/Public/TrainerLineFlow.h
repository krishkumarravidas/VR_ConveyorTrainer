#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerLineFlow.generated.h"

class ATrainerProcedureManager;
class ATrainerPartActor;
class UMaterialInterface;
class UMaterialInstanceDynamic;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTrainerFlowEvent, FVector, Location);

/** One pallet and what rides on it (fixture, RFID tag). */
USTRUCT(BlueprintType)
struct FTrainerCarrier
{
	GENERATED_BODY()

	/** The pallet; it leads, the others keep their offset to it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TObjectPtr<AActor> Pallet = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<TObjectPtr<AActor>> Riders;
};

/** A roller or pulley that turns with the line. */
USTRUCT(BlueprintType)
struct FTrainerSpinner
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TObjectPtr<AActor> Actor = nullptr;

	/** Roller radius (cm): sets the turn rate for the belt / pallet speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float Radius = 2.5f;

	/** +1: top of the roller moves with the pallets. -1: it touches the belt return (moves back). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float Direction = 1.f;

	/** Which section drives it (see Sections). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	FName Section;
};

/** A stretch of the line, by distance along the path. */
USTRUCT(BlueprintType)
struct FTrainerFlowSection
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float Start = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float End = 0.f;
};

/** Station stop: the pallet waits at the arm, then the arm lifts and lets it go. */
USTRUCT(BlueprintType)
struct FTrainerStopGate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TObjectPtr<AActor> Arm = nullptr;

	/** Distance along the path where a pallet centre stops. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float StopAt = 0.f;

	/** Arm rotation (actor) when closed across the conveyor, and when lifted clear. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	FRotator ClosedRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	FRotator OpenRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float DwellSeconds = 2.5f;

	float Open = 0.f;          // 0 closed .. 1 open
	int32 Holding = INDEX_NONE; // carrier waiting at it
	float HeldFor = 0.f;
	int32 Releasing = INDEX_NONE;
};

/**
 * Moves the pallets along the U-line while it runs: infeed belt, roller buffer, station belt (with stop gates),
 * the 180 curve, chain-driven rollers and gravity outfeed, then drops them into the collection bin.
 * When the bin is full it is emptied and those pallets go back on at the infeed, so the line never runs dry.
 * Rollers/pulleys turn and the belts' ribs move at the same surface speed. Everything stops when the
 * procedure manager stops the line; a fault holds pallets where that fault would (zone 2, the seized roller,
 * the overloaded station belt) until the line trips.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerLineFlow : public AActor
{
	GENERATED_BODY()

public:
	ATrainerLineFlow();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Pallet centre path (world, on the conveyor surface), start to drop-off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<FVector> Path;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<FTrainerCarrier> Carriers;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<FTrainerSpinner> Spinners;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<FTrainerFlowSection> Sections;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<FTrainerStopGate> Gates;

	/** Belt actors whose rubber gets the moving-rib material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<TObjectPtr<AActor>> Belts;

	/** Section that drives each belt in Belts (same order). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TArray<FName> BeltSections;

	/** Path distance where pallets wait when zone 2's photo eye is faulty (they cannot enter zone 2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Faults")
	float PhotoEyeHoldAt = -1.f;

	/** Path distance where pallets jam against the seized roller. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Faults")
	float SeizedRollerHoldAt = -1.f;

	/** Station belt speed while its motor is overloading (fraction). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Faults")
	float OverloadSpeedFactor = 0.25f;

	/** Material with a scalar "BeltTravel" (cm), used on the belts' rubber slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	TObjectPtr<UMaterialInterface> BeltMaterial = nullptr;

	/** Line speed (cm/s). 30 cm/s = 18 m/min. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float Speed = 30.f;

	/** Pallet length along the path (cm) and the gap kept between pallets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float PalletLength = 41.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float MinGap = 12.f;

	/** Bin floor centre (top of the floor plate). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	FVector BinFloor = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float StackHeight = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	int32 BinCapacity = 3;

	/** Seconds a full bin waits before it is emptied (pallets go back to the infeed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Flow")
	float EmptyBinAfter = 6.f;

	/** A stop gate arm starts to lift. */
	UPROPERTY(BlueprintAssignable, Category = "Flow")
	FTrainerFlowEvent OnGateOpened;

	/** A pallet lands in the bin. */
	UPROPERTY(BlueprintAssignable, Category = "Flow")
	FTrainerFlowEvent OnPalletLanded;

	UFUNCTION(BlueprintPure, Category = "Flow")
	bool IsMoving() const { return bMoving; }

	/** Pallets that have reached the bin since play started. */
	UFUNCTION(BlueprintPure, Category = "Flow")
	int32 GetFinishedCount() const { return Finished; }

	/** Distance along the path for each carrier (-1 = queued at the infeed, -2 = falling or in the bin). */
	UFUNCTION(BlueprintPure, Category = "Flow")
	TArray<float> GetCarrierDistances() const;

	UFUNCTION(BlueprintPure, Category = "Flow")
	float GetPathLength() const { return Cum.Num() ? Cum.Last() : 0.f; }

	/** Point on the conveyor surface at a path distance, and the travel direction there. */
	FVector GetPointAt(float S, FVector& OutDir) const { return PointAt(S, &OutDir); }

private:
	enum class EState : uint8 { Queued, OnLine, Falling, InBin };

	struct FRun
	{
		EState State = EState::Queued;
		float S = 0.f;
		float T = 0.f;
		int32 Slot = 0;
		FVector FallFrom = FVector::ZeroVector;
		float FallYaw = 0.f;
		TArray<FTransform> RiderOffsets; // rider relative to pallet
		float BaseZOffset = 0.f;          // pallet origin above the surface point
	};

	void BuildPath();
	FVector PointAt(float S, FVector* OutDir = nullptr) const;
	float Project(const FVector& P) const;
	void Place(int32 i, const FVector& Loc, const FRotator& Rot);
	float SectionFactor(float S) const;
	bool InSection(float S, FName Name) const;
	float HoldLimit() const;
	void UpdateGates(float Dt, float Factor);
	void UpdateSpinners(float Dt);
	void UpdateBelts(float Dt);
	void SetCarrierHidden(int32 i, bool bHide);
	bool PartFault(FName PartId) const;

	TArray<float> Cum;
	TArray<FRun> Runs;
	TWeakObjectPtr<ATrainerProcedureManager> Manager;
	TWeakObjectPtr<class ATrainerPackingLine> Packer;
	TWeakObjectPtr<class ATrainerAssemblyLine> Assembler;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BeltMIDs;
	TMap<FName, float> SectionTravel;
	bool bMoving = true;
	float BeltTravel = 0.f;
	float BinFullFor = 0.f;
	int32 Finished = 0;
	int32 NextSlot = 0;
};
