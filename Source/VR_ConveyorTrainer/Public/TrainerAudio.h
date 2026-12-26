#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainerProcedureTypes.h"
#include "TrainerAudio.generated.h"

class UAudioComponent;
class USoundBase;
class USoundAttenuation;
class ATrainerProcedureManager;
class ATrainerLineFlow;
class ATrainerPartActor;

/**
 * Sounds and spoken instructions for the fault trainer. Place one per level (desktop or VR, same actor).
 *  - Machine loops: motor hum and roller / belt rumble at points along the line, fading with the line.
 *  - One-shots: gate arms, pallets landing in the bin, isolators, buttons, tool work, trip alarm, start-up.
 *  - Fault noises while a fault develops (squeal, scrape, slap, strain).
 *  - Voice: welcome, the fault, every repair step as it comes up, wrong-order warnings, the fix.
 * Voice lines are looked up in Voice by name: VO_S<fault>_Start / _Trip / _Step<NN> / _Done, VO_Wrong, VO_FreePlay.
 */
UCLASS(Blueprintable)
class VR_CONVEYORTRAINER_API ATrainerAudio : public AActor
{
	GENERATED_BODY()

public:
	ATrainerAudio();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ---- machine sounds
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> MotorHum;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> RollerRumble;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> GateArm;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> PalletDrop;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> Alarm;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> WindDown;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> StartUp;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> Isolator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> Button;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TObjectPtr<USoundBase> Tool;

	/** Loop played at the faulty part while the fault develops, one per scenario (empty = none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TArray<TObjectPtr<USoundBase>> FaultNoises;

	/** Where the motor hum plays (drive motors). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TArray<FVector> MotorLocations;

	/** Where the roller / belt rumble plays (spread along the line). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Machine") TArray<FVector> RollerLocations;

	// ---- feedback
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Feedback") TObjectPtr<USoundBase> StepDone;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Feedback") TObjectPtr<USoundBase> Complete;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Feedback") TObjectPtr<USoundBase> Wrong;

	// ---- voice
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Voice") TMap<FName, TObjectPtr<USoundBase>> Voice;

	/** Voice line played a moment after play starts (desktop and VR say different things). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Voice") FName WelcomeLine = TEXT("VO_Welcome_Desktop");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Voice") bool bSpeakInstructions = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0", ClampMax = "2")) float MachineVolume = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0", ClampMax = "2")) float VoiceVolume = 1.0f;

	/** Speak a voice line now (clears anything queued). */
	UFUNCTION(BlueprintCallable, Category = "Audio")
	void Say(FName Line);

	/** Speak a line when the current one is finished. */
	void SayAfter(FName Line) { Queue(Line); }

	/** Small tool / part click. */
	void PlayClick(const FVector& At, float Volume) { PlayAt(Button, At, Volume); }

	UFUNCTION(BlueprintPure, Category = "Audio")
	FName GetLastSpokenLine() const { return LastSpoken; }

	UFUNCTION(BlueprintPure, Category = "Audio")
	bool IsSpeaking() const;

	UFUNCTION(BlueprintPure, Category = "Audio")
	int32 GetPlayingLoopCount() const;

private:
	UFUNCTION() void HandleChanged();
	UFUNCTION() void HandleMessage(const FString& Text, bool bWrongOrder);
	UFUNCTION() void HandlePartAction(ATrainerPartActor* Part, ETrainerActionEffect Effect);
	UFUNCTION() void HandleGate(FVector Location);
	UFUNCTION() void HandleLanded(FVector Location);
	UFUNCTION() void HandlePack(FName Event, FVector Location);

	void Queue(FName Line);
	void QueueStep(int32 Scenario, int32 Step);
	void PlayAt(USoundBase* Sound, const FVector& Location, float Volume = 1.f);
	void Play2D(USoundBase* Sound, float Volume = 1.f);
	UAudioComponent* MakeLoop(USoundBase* Sound, const FVector& Location, float Radius, float Falloff);
	FVector MotorLocation() const;

	USoundBase* FindVoice(FName Line) const;

	/** Lines added after the maps were set up (used when Voice has no entry). */
	UPROPERTY(Transient) TMap<FName, TObjectPtr<USoundBase>> MoreVoice;

	TWeakObjectPtr<ATrainerProcedureManager> Manager;
	TWeakObjectPtr<ATrainerLineFlow> Flow;

	UPROPERTY(Transient) TObjectPtr<UAudioComponent> VoiceComp;
	UPROPERTY(Transient) TArray<TObjectPtr<UAudioComponent>> Loops;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> FaultComp;
	UPROPERTY(Transient) TObjectPtr<USoundAttenuation> NearAtt;

	TArray<FName> VoiceQueue;
	FName LastSpoken;
	float LoopLevel = 0.f;
	float WelcomeIn = 1.5f;
	ETrainerPhase LastPhase = ETrainerPhase::Sandbox;
	int32 LastStep = 0;
	int32 LastScenario = INDEX_NONE;
	bool bLastRunning = true;
	double LastWrongTime = -100.0;
};
