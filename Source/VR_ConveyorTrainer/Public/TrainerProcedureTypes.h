#pragma once

#include "CoreMinimal.h"
#include "TrainerProcedureTypes.generated.h"

/** What happens to a part when one of its actions is accepted. */
UENUM(BlueprintType)
enum class ETrainerActionEffect : uint8
{
	None,
	Open,          // move targets to their open pose (guard off, cover off, isolator handle OFF)
	Close,         // back to the closed pose
	Press,         // short push-in animation (START / STOP / RESET buttons)
	Latch,         // stays pushed in (E-stop)
	Unlatch,       // E-stop released
	ClearFault,    // the repair: fault visuals go back to normal
	ShowMarkers,   // padlock + tag, belt clamps...
	HideMarkers,
	Inspect        // shows the part's inspection note
};

/** One thing the trainee can do to a part. The action id sent to the procedure is "Verb.PartId". */
USTRUCT(BlueprintType)
struct FTrainerPartAction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FName Verb;

	/** Shown next to the crosshair / on the VR menu, e.g. "Take off the fan cover". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FString Prompt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	ETrainerActionEffect Effect = ETrainerActionEffect::None;
};

/** A simple coloured box shown by ShowMarkers (padlock, tag, clamp bar). */
USTRUCT(BlueprintType)
struct FTrainerMarker
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FTransform WorldTransform;

	/** Box size in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FVector Size = FVector(4.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FLinearColor Color = FLinearColor::Red;
};

/** One line of the checklist. Any of Actions completes it ("Stop.*" matches every Stop action). */
USTRUCT(BlueprintType)
struct FTrainerProcedureStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FString Text;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FString Hint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	TArray<FName> Actions;
};

/** A fault scenario: what breaks, what the trainee sees, and the ordered repair procedure. */
USTRUCT(BlueprintType)
struct FTrainerScenario
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FString Title;

	/** What the line shows when it trips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer", meta = (MultiLine = true))
	FString Symptom;

	/** Shown when the line runs again after the repair. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer", meta = (MultiLine = true))
	FString DoneMessage;

	/** PartIds that go faulty for this scenario. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	TArray<FName> FaultParts;

	/** PartId of the isolator that feeds the faulty section. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	FName Isolator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trainer")
	TArray<FTrainerProcedureStep> Steps;
};

UENUM(BlueprintType)
enum class ETrainerPhase : uint8
{
	Sandbox,       // no fault: free play, line runs
	FaultRunning,  // fault just happened, line about to trip
	Procedure,     // line tripped, trainee works through the steps
	Complete       // repaired and restarted
};
