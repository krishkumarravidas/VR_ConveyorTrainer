#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerHandsOn.generated.h"

class ATrainerAudio;
class ATrainerPanel;
class ATrainerPartActor;
class ATrainerProcedureManager;
class UInputAction;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;

/** Everything on the tool bench. */
UENUM(BlueprintType)
enum class ETrainerItem : uint8
{
	Helmet, Glasses, Gloves, Spanner, Screwdriver, Cutter, Brush, Cloth, Padlock, Splice, ClampA, ClampB, Roller, None
};

/** One hand movement of a job. */
enum class ETrainerMove : uint8
{
	Loosen,    // turn every fastener anticlockwise with the tool
	Tighten,   // ... clockwise
	CarryOff,  // lift the guard / cover away and put it down
	CarryOn,   // bring it back to where it belongs
	Scrap,     // pull the old part out and let go of it
	Place,     // put an item from the bench in its place
	TakeOff,   // take that item off again
	Rub,       // wipe / brush / cut: move the tool over the spot
	Drag,      // turn or swing something by hand (isolator handle, door)
	Nudge,     // push or twist something back into line
	Look       // look closely at it
};

/**
 * Hands-on work for the U-line: the trainee does each repair step instead of touching a part.
 * A bench holds safety gear and tools that can be picked up. Each part action ("Open.ChainGuard") is a short list of
 * movements (loosen four bolts, lift the guard off); when the last one is done the action goes to the procedure
 * manager, which still checks the order of the steps. Stop / start / reset buttons and E-stops stay real buttons.
 *
 * VR: grab with a pinch or fist (hand tracking) or the grip button. Tools fit onto a fastener when they are close and are
 * turned with the arm (spanner, it ratchets) or the wrist (screwdriver).
 * Desktop: E picks up, puts on, fits and puts down; hold the left mouse button and move the mouse to turn, wipe or swing.
 * A yellow ghost of the tool shows the movement where it is needed; the card over the bench explains the item in hand.
 * Spawned by the procedure manager at play, so the maps need no changes.
 */
UCLASS()
class VR_CONVEYORTRAINER_API ATrainerHandsOn : public AActor
{
	GENERATED_BODY()

public:
	ATrainerHandsOn();
	virtual void Tick(float DeltaSeconds) override;

	void Setup(ATrainerProcedureManager* InManager);

	/** Everything back on the bench (safety gear too), guards on, fasteners tight. */
	void ResetWork();

	/** True when touching / pressing E on this part is not enough: the job has to be done by hand. */
	bool NeedsHands(const ATrainerPartActor* Part) const;

	/** Tells the trainee what the part needs (called when it is only touched). */
	void Explain(ATrainerPartActor* Part);

	/** What to do right now for the current step ("" = nothing to add). */
	UFUNCTION(BlueprintPure, Category = "HandsOn")
	FString GetHint() const { return Hint; }

	UFUNCTION(BlueprintPure, Category = "HandsOn")
	FString GetSafetyGearText() const;

	UFUNCTION(BlueprintPure, Category = "HandsOn")
	bool IsWorn(ETrainerItem Item) const { return Item < ETrainerItem::None && Items[int32(Item)].State == EItemState::Worn; }

	// ---- desktop
	/** E pressed while looking at Focus. True if it was used up here. */
	bool DesktopUse(AActor* Focus);
	/** Prompt for what the crosshair is on; bMouse = it is done with the left mouse button. */
	bool GetDesktopPrompt(const ATrainerPartActor* Focused, FString& Text, FString& Detail, bool& bMouse) const;

	// ---- tests: drive a hand or the mouse without a headset
	UFUNCTION(BlueprintCallable, Category = "HandsOn|Test")
	void SimHand(int32 Hand, FVector Location, FRotator Rotation, bool bGrab);
	UFUNCTION(BlueprintCallable, Category = "HandsOn|Test")
	void SimMouse(bool bHold, float DeltaX);
	/** "move|item|held 0/1|part|x,y,z|nx,ny,nz" for the current step, items as numbers. */
	UFUNCTION(BlueprintPure, Category = "HandsOn|Test")
	FString GetWork() const;
	UFUNCTION(BlueprintPure, Category = "HandsOn|Test")
	FVector GetItemLocation(ETrainerItem Item) const;
	UFUNCTION(BlueprintPure, Category = "HandsOn|Test")
	ETrainerItem GetHeldItem(int32 Hand) const { return Hands[Hand & 1].Held; }

private:
	enum class EItemState : uint8 { Home, Held, Worn, Placed };

	struct FItem
	{
		FString Name;
		FString HowTo;
		FName Voice;
		FTransform Home;       // world
		FTransform Grip;       // item relative to the hand
		EItemState State = EItemState::Home;
		bool bExplained = false;
		TObjectPtr<UStaticMeshComponent> Mesh;
	};

	struct FMove
	{
		ETrainerMove Type;
		ETrainerItem Item = ETrainerItem::None;
		FTransform At;         // where it happens (Place: pose of the item)
	};

	struct FFastener
	{
		FName Part;
		FTransform OnPart;     // relative to the part's first target; Z points out of the head
		float Loose = 0.f;     // 0 tight .. 1 loose
		float Angle = 0.f;
		TObjectPtr<UStaticMeshComponent> Mesh;
	};

	struct FHandState
	{
		bool bTracked = false;
		bool bGrab = false;
		bool bWasGrab = false;
		float OpenFor = 0.f;
		FTransform T;
		ETrainerItem Held = ETrainerItem::None;
		TWeakObjectPtr<ATrainerPartActor> Part; // carried, dragged or nudged
		FTransform Rel;        // carried part relative to the hand
		FVector GrabLocal;     // where the handle was grabbed, relative to the part's target
		FTransform Start;      // hand pose at the grab
		int32 Fastener = INDEX_NONE;
		float LastAngle = 0.f;
		FQuat LastRot = FQuat::Identity;
		FVector LastTip = FVector::ZeroVector;
		float Clicked = 0.f;
	};

	// setup
	void BuildBench();
	void BuildJobs();
	void AddJob(const TCHAR* Action, TArray<FMove> Moves) { Jobs.Add(FName(Action), MoveTemp(Moves)); }
	void AddFasteners(FName Part, bool bScrew, const FVector& Normal, std::initializer_list<FVector> At, float Loose = 0.f);
	UStaticMeshComponent* NewMesh(UStaticMesh* Mesh, const FTransform& At);

	// state
	const FMove* CurrentMove(const ATrainerPartActor* Part) const;
	ATrainerPartActor* CurrentPart() const;
	bool Allowed(ATrainerPartActor* Part, bool bTell);
	bool MissingGear(FString& Names) const;
	void Advance(ATrainerPartActor* Part);
	int32 FindFastener(const ATrainerPartActor* Part, bool bLoosen, const FVector& Near, float MaxDist, const FVector* RayDir = nullptr) const;
	FTransform FastenerWorld(const FFastener& F) const;
	int32 CountFasteners(FName Part, bool bDone, bool bLoosen) const;
	FVector MovePoint(const ATrainerPartActor* Part, const FMove& M) const;
	bool IsDesktop() const { return bDesktop; }

	// hands
	void ReadHands(float Dt);
	void UpdateHand(int32 h, float Dt);
	void GrabSomething(int32 h);
	void LetGo(int32 h);
	void PickUp(int32 h, ETrainerItem Item);
	void PutBack(ETrainerItem Item);
	void Wear(int32 h);
	void TurnFastener(FHandState& H, ATrainerPartActor* Part, float Degrees);
	void AddRub(ATrainerPartActor* Part, float Amount, const FVector& At);
	void UpdateDesktop(float Dt);
	void Ray(FVector& Eye, FVector& Dir) const;
	static float RayDistance(const FVector& Eye, const FVector& Dir, const FVector& P);
	ETrainerItem AimedItem() const;
	void UpdateSteps(float Dt);
	void UpdateVisuals(float Dt);
	void UpdateHint();
	void ShowCard(ETrainerItem Item);
	void Click(const FVector& At, float Volume);

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> ItemMeshes;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> BenchMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> BoltMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> ScrewMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> GraspActions;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Comps;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Ghost;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Pointer;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GhostMID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GloveMID;
	UPROPERTY(Transient) TObjectPtr<ATrainerPanel> Card;

	TWeakObjectPtr<ATrainerProcedureManager> Manager;
	TWeakObjectPtr<ATrainerAudio> Audio;
	TMap<FName, TArray<FMove>> Jobs;
	FItem Items[int32(ETrainerItem::None)];
	TArray<FFastener> Fasteners;
	FHandState Hands[2];

	// progress of the job in hand
	FName WorkAction;
	int32 WorkMove = 0;
	float WorkProgress = 0.f;
	float LookFor = 0.f;
	double NextTell = 0.0;
	FString Hint;

	bool bDesktop = true;
	bool bSim = false;
	bool bSimMouse = false;
	float SimMouseDX = 0.f;
	bool bMouseWork = false;
	bool bMouseWas = false;
	bool bGlovesShown = false;
	TWeakObjectPtr<ATrainerPartActor> MousePart;
};
