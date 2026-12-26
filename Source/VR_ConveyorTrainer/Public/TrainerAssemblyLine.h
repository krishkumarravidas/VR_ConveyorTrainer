#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerAssemblyLine.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class ATrainerLineFlow;
class ATrainerPackingLine;

/**
 * Builds the product, a small electric motor, on the station belt. Bare housings come in at the infeed; the three
 * stop gates hold each pallet at a station until its step is finished:
 *   1. the wound stator is lowered into the housing
 *   2. the rotor (shaft and bearings) goes into the stator
 *   3. the end cover goes on and four spindles drive its screws
 * Each station has a jointed robot arm with a three-finger hand: it takes the next part from a chute beside the line,
 * swings it over the pallet and lowers it in. Everything pauses whenever the line is stopped.
 * The line flow spawns this actor at play if the level has none, so the maps need no changes.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerAssemblyLine : public AActor
{
	GENERATED_BODY()

public:
	ATrainerAssemblyLine();
	virtual void Tick(float DeltaSeconds) override;

	/** Builds the stations at the flow's stop gates. */
	void Setup(ATrainerLineFlow* InFlow, ATrainerPackingLine* InPacker);

	/** Called by the flow: true when this gate's pallet has its part fitted and the head is clear of it. */
	bool IsStationDone(int32 Gate, int32 Carrier) const;

	UFUNCTION(BlueprintPure, Category = "Assembly")
	int32 GetMotorsBuilt() const { return MotorsBuilt; }

	/** Head states and the build stage of every pallet, for tests. */
	UFUNCTION(BlueprintPure, Category = "Assembly")
	FString GetDebugState() const;

private:
	enum class EHead : uint8 { ToChute, LowerPick, Grip, RaisePick, ToLine, Wait, LowerFit, Drive, Release, RaiseFit };

	struct FStation
	{
		FTransform Frame;      // on the floor under the motor, X along the belt
		EHead State = EHead::ToChute;
		float Y = 0.f;
		float Z = 0.f;         // height of the motor origin that the tool is lined up with
		float T = 0.f;
		float ChuteZ = 0.f;
		float RowShift = -1.f; // parts sliding forward in the chute (-1 = at rest)
		float Spin = 0.f;
		float ScrewUp = 0.f;
		bool bHolding = false;
		bool bScrews = true;
		int32 Carrier = INDEX_NONE;
		float Open = 1.f;      // fingers: 1 let go, 0 gripping
		TObjectPtr<UStaticMeshComponent> Turret, Upper, Fore, Wrist, Palm, Held;
		TArray<TObjectPtr<UStaticMeshComponent>> Fingers, Row, Spindles, Screws;
	};

	UStaticMeshComponent* Add(UStaticMesh* Mesh, const FTransform& World, bool bMovable = true);
	void AddBlocker(const FTransform& Frame, const FVector& Centre, const FVector& Size);
	void AddSign(const FTransform& Frame, const FString& Text);
	void UpdateStation(int32 Index, float Dt);
	void Pose(FStation& S);
	void Sound(FName Event, const FStation& S) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> PartMeshes; // stator, rotor, cover
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> FingerMeshes;
	/** Base, turret, upper arm, forearm, wrist, palm. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> RobotMeshes;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> ChuteMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> SpindleMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> ScrewMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> SignMaterial;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Comps;

	TArray<FStation> Stations;
	TWeakObjectPtr<ATrainerLineFlow> Flow;
	TWeakObjectPtr<ATrainerPackingLine> Packer;
	bool bStagesSet = false;
	int32 MotorsBuilt = 0;
};
