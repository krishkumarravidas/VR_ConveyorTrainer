#include "TrainerAudio.h"
#include "UObject/ConstructorHelpers.h"
#include "TrainerProcedureManager.h"
#include "TrainerLineFlow.h"
#include "TrainerPackingLine.h"
#include "TrainerPartActor.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	USoundAttenuation* MakeAttenuation(UObject* Outer, float Inner, float Falloff)
	{
		USoundAttenuation* A = NewObject<USoundAttenuation>(Outer);
		A->Attenuation.bAttenuate = true;
		A->Attenuation.bSpatialize = true;
		A->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
		A->Attenuation.AttenuationShapeExtents = FVector(Inner, 0.f, 0.f);
		A->Attenuation.FalloffDistance = Falloff;
		A->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		return A;
	}

}

ATrainerAudio::ATrainerAudio()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	auto Add = [this](const FString& Name)
	{
		ConstructorHelpers::FObjectFinder<USoundBase> F(*FString::Printf(TEXT("/Game/Trainer/Audio/VO/%s.%s"), *Name, *Name));
		if (F.Object) { MoreVoice.Add(FName(*Name), F.Object); }
	};
	const int32 StepCounts[] = { 14, 13, 14, 15, 16 };
	for (int32 s = 0; s < 5; ++s)
	{
		for (int32 i = 1; i <= StepCounts[s]; ++i) { Add(FString::Printf(TEXT("VO_S%d_Step%02d"), s + 1, i)); }
	}
	for (int32 i = 1; i <= 13; ++i) { Add(FString::Printf(TEXT("VO_Use%02d"), i)); }
}

USoundBase* ATrainerAudio::FindVoice(FName Line) const
{
	const TObjectPtr<USoundBase>* V = Voice.Find(Line);
	if (!V || !*V) { V = MoreVoice.Find(Line); }
	return V ? V->Get() : nullptr;
}

void ATrainerAudio::BeginPlay()
{
	Super::BeginPlay();

	for (TActorIterator<ATrainerProcedureManager> It(GetWorld()); It; ++It)
	{
		Manager = *It;
		break;
	}
	for (TActorIterator<ATrainerLineFlow> It(GetWorld()); It; ++It)
	{
		Flow = *It;
		break;
	}
	if (Manager.IsValid())
	{
		Manager->OnChanged.AddDynamic(this, &ATrainerAudio::HandleChanged);
		Manager->OnMessage.AddDynamic(this, &ATrainerAudio::HandleMessage);
		Manager->OnPartAction.AddDynamic(this, &ATrainerAudio::HandlePartAction);
		LastPhase = Manager->GetPhase();
		LastStep = Manager->GetCurrentStep();
		LastScenario = Manager->GetScenarioIndex();
		bLastRunning = Manager->IsLineRunning();
	}
	if (Flow.IsValid())
	{
		Flow->OnGateOpened.AddDynamic(this, &ATrainerAudio::HandleGate);
		Flow->OnPalletLanded.AddDynamic(this, &ATrainerAudio::HandleLanded);
	}

	// Voice: one non-spatial component that plays the queued lines in turn.
	VoiceComp = NewObject<UAudioComponent>(this, TEXT("Voice"));
	VoiceComp->bAutoActivate = false;
	VoiceComp->bAllowSpatialization = false;
	VoiceComp->bIsUISound = true;
	VoiceComp->SetupAttachment(GetRootComponent());
	VoiceComp->RegisterComponent();

	const bool bRunning = !Manager.IsValid() || Manager->IsLineRunning();
	LoopLevel = bRunning ? 1.f : 0.f;
	for (const FVector& L : MotorLocations)
	{
		if (UAudioComponent* C = MakeLoop(MotorHum, L, 60.f, 1100.f)) { Loops.Add(C); }
	}
	for (const FVector& L : RollerLocations)
	{
		if (UAudioComponent* C = MakeLoop(RollerRumble, L, 120.f, 900.f)) { Loops.Add(C); }
	}

	// Packing cell: conveyor rumble plus a sound for each machine action.
	for (TActorIterator<ATrainerPackingLine> It(GetWorld()); It; ++It)
	{
		It->OnPackEvent.AddDynamic(this, &ATrainerAudio::HandlePack);
		if (UAudioComponent* C = MakeLoop(RollerRumble, It->GetConveyorCentre(), 120.f, 900.f)) { Loops.Add(C); }
		break;
	}
}

void ATrainerAudio::HandlePack(FName Event, FVector Location)
{
	if (Event == TEXT("Grip") || Event == TEXT("Release")) { PlayAt(Button, Location, 0.7f); }
	else if (Event == TEXT("BoxErect")) { PlayAt(GateArm, Location, 0.7f); }
	else if (Event == TEXT("Lid") || Event == TEXT("Stack")) { PlayAt(PalletDrop, Location, 0.6f); }
	else if (Event == TEXT("Tape")) { PlayAt(Tool, Location, 0.8f); }
	else if (Event == TEXT("Fit")) { PlayAt(PalletDrop, Location, 0.35f); }
	else if (Event == TEXT("Screws")) { PlayAt(Tool, Location, 0.6f); }
	else if (Event == TEXT("Ship")) { PlayAt(StartUp, Location, 0.5f); }
}

UAudioComponent* ATrainerAudio::MakeLoop(USoundBase* Sound, const FVector& Location, float Radius, float Falloff)
{
	if (!Sound)
	{
		return nullptr;
	}
	USoundAttenuation* Att = MakeAttenuation(this, Radius, Falloff);
	UAudioComponent* C = UGameplayStatics::SpawnSoundAtLocation(this, Sound, Location, FRotator::ZeroRotator,
		FMath::Max(MachineVolume * LoopLevel, 0.001f), 1.f, FMath::FRand() * 2.f, Att, nullptr, false);
	return C;
}

void ATrainerAudio::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (WelcomeIn > 0.f)
	{
		WelcomeIn -= DeltaSeconds;
		if (WelcomeIn <= 0.f && bSpeakInstructions && (!Manager.IsValid() || Manager->GetPhase() == ETrainerPhase::Sandbox))
		{
			Queue(WelcomeLine);
		}
	}

	// Machine loops follow the line: full while it runs, slower / quieter on the overloaded fault, silent when stopped.
	const bool bMoving = Flow.IsValid() ? Flow->IsMoving() : (!Manager.IsValid() || Manager->IsLineRunning());
	LoopLevel = FMath::FInterpConstantTo(LoopLevel, bMoving ? 1.f : 0.f, DeltaSeconds, bMoving ? 0.8f : 0.6f);
	for (UAudioComponent* C : Loops)
	{
		if (C)
		{
			C->SetVolumeMultiplier(FMath::Max(MachineVolume * LoopLevel, 0.001f));
			C->SetPitchMultiplier(0.7f + 0.3f * LoopLevel);
		}
	}

	// Voice queue.
	if (VoiceComp && !VoiceComp->IsPlaying() && VoiceQueue.Num())
	{
		const FName Line = VoiceQueue[0];
		VoiceQueue.RemoveAt(0);
		if (USoundBase* S = FindVoice(Line))
		{
			VoiceComp->SetSound(S);
			VoiceComp->SetVolumeMultiplier(VoiceVolume);
			VoiceComp->Play();
			LastSpoken = Line;
			UE_LOG(LogTemp, Log, TEXT("TrainerAudio: voice %s"), *Line.ToString());
		}
	}
}

bool ATrainerAudio::IsSpeaking() const
{
	return VoiceComp && VoiceComp->IsPlaying();
}

int32 ATrainerAudio::GetPlayingLoopCount() const
{
	int32 N = 0;
	for (const UAudioComponent* C : Loops)
	{
		N += (C && C->IsPlaying()) ? 1 : 0;
	}
	return N;
}

void ATrainerAudio::Queue(FName Line)
{
	if (bSpeakInstructions && FindVoice(Line))
	{
		VoiceQueue.Add(Line);
	}
}

void ATrainerAudio::Say(FName Line)
{
	VoiceQueue.Reset();
	if (VoiceComp)
	{
		VoiceComp->Stop();
	}
	Queue(Line);
}

void ATrainerAudio::QueueStep(int32 Scenario, int32 Step)
{
	Queue(FName(*FString::Printf(TEXT("VO_S%d_Step%02d"), Scenario + 1, Step + 1)));
}

void ATrainerAudio::PlayAt(USoundBase* Sound, const FVector& Location, float Volume)
{
	if (!Sound)
	{
		return;
	}
	if (!NearAtt)
	{
		NearAtt = MakeAttenuation(this, 80.f, 1400.f);
	}
	UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, Volume * MachineVolume, 1.f, 0.f, NearAtt);
	UE_LOG(LogTemp, Log, TEXT("TrainerAudio: sound %s"), *Sound->GetName());
}

void ATrainerAudio::Play2D(USoundBase* Sound, float Volume)
{
	if (Sound)
	{
		UGameplayStatics::PlaySound2D(this, Sound, Volume);
		UE_LOG(LogTemp, Log, TEXT("TrainerAudio: sound %s"), *Sound->GetName());
	}
}

FVector ATrainerAudio::MotorLocation() const
{
	return MotorLocations.Num() ? MotorLocations.Last() : GetActorLocation();
}

void ATrainerAudio::HandleChanged()
{
	if (!Manager.IsValid())
	{
		return;
	}
	const ETrainerPhase Phase = Manager->GetPhase();
	const int32 Scen = Manager->GetScenarioIndex();
	const int32 Step = Manager->GetCurrentStep();
	const bool bRunning = Manager->IsLineRunning();

	// Line starts / stops.
	if (bRunning != bLastRunning)
	{
		if (bRunning)
		{
			PlayAt(StartUp, MotorLocation());
		}
		else
		{
			PlayAt(WindDown, MotorLocation());
		}
	}

	const bool bNewScenario = Scen != LastScenario || (Phase == ETrainerPhase::FaultRunning && LastPhase != ETrainerPhase::FaultRunning);
	if (Phase != LastPhase || bNewScenario)
	{
		if (FaultComp)
		{
			FaultComp->Stop();
			FaultComp = nullptr;
		}
		WelcomeIn = 0.f;
		switch (Phase)
		{
		case ETrainerPhase::Sandbox:
			Say(TEXT("VO_FreePlay"));
			break;
		case ETrainerPhase::FaultRunning:
		{
			Say(FName(*FString::Printf(TEXT("VO_S%d_Start"), Scen + 1)));
			const FTrainerScenario* S = Manager->GetScenario();
			ATrainerPartActor* P = (S && S->FaultParts.Num()) ? Manager->FindPart(S->FaultParts[0]) : nullptr;
			if (P && FaultNoises.IsValidIndex(Scen) && FaultNoises[Scen])
			{
				FVector O, E;
				P->GetActorBounds(false, O, E);
				FaultComp = MakeLoop(FaultNoises[Scen], O, 60.f, 1300.f);
				if (FaultComp)
				{
					FaultComp->SetVolumeMultiplier(MachineVolume);
				}
			}
			break;
		}
		case ETrainerPhase::Procedure:
			Play2D(Alarm, 0.55f);
			Say(FName(*FString::Printf(TEXT("VO_S%d_Trip"), Scen + 1)));
			QueueStep(Scen, Step);
			break;
		case ETrainerPhase::Complete:
			Play2D(Complete, 0.8f);
			Say(FName(*FString::Printf(TEXT("VO_S%d_Done"), Scen + 1)));
			break;
		}
	}
	else if (Phase == ETrainerPhase::Procedure && Step > LastStep)
	{
		Play2D(StepDone, 0.6f);
		Say(NAME_None);
		QueueStep(Scen, Step);
	}

	LastPhase = Phase;
	LastScenario = Scen;
	LastStep = Step;
	bLastRunning = bRunning;
}

void ATrainerAudio::HandleMessage(const FString& Text, bool bWrongOrder)
{
	if (!bWrongOrder || !Manager.IsValid())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	Play2D(Wrong, 0.6f);
	if (Now - LastWrongTime > 2.0)
	{
		Say(TEXT("VO_Wrong"));
		if (Manager->GetPhase() == ETrainerPhase::Procedure)
		{
			QueueStep(Manager->GetScenarioIndex(), Manager->GetCurrentStep());
		}
	}
	LastWrongTime = Now;
}

void ATrainerAudio::HandlePartAction(ATrainerPartActor* Part, ETrainerActionEffect Effect)
{
	if (!Part)
	{
		return;
	}
	FVector O, E;
	Part->GetActorBounds(false, O, E);
	if (E.IsNearlyZero())
	{
		O = Part->GetActorLocation();
	}
	if (Part->PartId.ToString().StartsWith(TEXT("Isolator")) && (Effect == ETrainerActionEffect::Open || Effect == ETrainerActionEffect::Close))
	{
		PlayAt(Isolator, O);
		return;
	}
	switch (Effect)
	{
	case ETrainerActionEffect::Press:
	case ETrainerActionEffect::Latch:
	case ETrainerActionEffect::Unlatch:
		PlayAt(Button, O);
		break;
	case ETrainerActionEffect::Open:
	case ETrainerActionEffect::Close:
	case ETrainerActionEffect::ClearFault:
	case ETrainerActionEffect::ShowMarkers:
	case ETrainerActionEffect::HideMarkers:
		PlayAt(Tool, O);
		break;
	default:
		break;
	}
}

void ATrainerAudio::HandleGate(FVector Location)
{
	PlayAt(GateArm, Location, 0.8f);
}

void ATrainerAudio::HandleLanded(FVector Location)
{
	PlayAt(PalletDrop, Location, 0.9f);
}
