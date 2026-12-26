#include "TrainerProcedureManager.h"
#include "TrainerLineFlow.h"
#include "TrainerHandsOn.h"
#include "TrainerWarehouse.h"
#include "Kismet/GameplayStatics.h"
#include "TrainerPartActor.h"
#include "TrainerStyle.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"

namespace
{
	const FLinearColor MsgGood(0.35f, 1.0f, 0.45f);
	const FLinearColor MsgWarn(1.0f, 0.55f, 0.1f);
	const FLinearColor MsgInfo(0.85f, 0.9f, 1.0f);

	FTrainerProcedureStep MakeStep(const FString& Text, const FString& Hint, std::initializer_list<const TCHAR*> Actions)
	{
		FTrainerProcedureStep S;
		S.Text = Text;
		S.Hint = Hint;
		for (const TCHAR* A : Actions)
		{
			S.Actions.Add(FName(A));
		}
		return S;
	}

	FName Verb(FName Action)
	{
		FString L, R;
		Action.ToString().Split(TEXT("."), &L, &R);
		return FName(*L);
	}
}

ATrainerProcedureManager::ATrainerProcedureManager()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	SpinMeshNames = { TEXT("SM_Roller_MDR"), TEXT("SM_Roller_MDR_Idler"), TEXT("SM_Roller_CDLR"),
					  TEXT("SM_Pulley_Drive_Lagged"), TEXT("SM_Pulley_Tail"), TEXT("SM_Roller_Snub") };
	BuildDefaultScenarios();
}

void ATrainerProcedureManager::BuildDefaultScenarios()
{
	auto Wrap = [](const FString& Iso, const FString& IsoName, TArray<FTrainerProcedureStep> Middle)
	{
		TArray<FTrainerProcedureStep> S;
		S.Add(MakeStep(TEXT("Put on your helmet and safety glasses"), TEXT("They hang on the tool bench. Pick up each one and put it on."), { TEXT("Wear.Head") }));
		S.Add(MakeStep(TEXT("Stop the line"), TEXT("Press STOP on the control cabinet door, or push any red E-stop."), { TEXT("Stop.*"), TEXT("EStop.*") }));
		S.Add(MakeStep(FString::Printf(TEXT("Switch OFF %s"), *IsoName), TEXT("Grab the red isolator handle and turn it to OFF. The STOP button alone does not count."), { *FString::Printf(TEXT("Off.%s"), *Iso) }));
		S.Add(MakeStep(TEXT("Fit your padlock and danger tag"), TEXT("Take them from the bench and hang them on the isolator handle."), { *FString::Printf(TEXT("Lock.%s"), *Iso) }));
		S.Add(MakeStep(TEXT("Prove it is dead: try START"), TEXT("Press START on the cabinet. The line must NOT start."), { TEXT("Start.*") }));
		S.Add(MakeStep(TEXT("Put on your work gloves"), TEXT("Only now: gloves near moving rollers can drag your hand in."), { TEXT("Wear.Gloves") }));
		S.Append(Middle);
		S.Add(MakeStep(TEXT("Remove your padlock and tag"), TEXT("Only when the guards are back on and everyone is clear."), { *FString::Printf(TEXT("Unlock.%s"), *Iso) }));
		S.Add(MakeStep(TEXT("Switch the isolator back ON"), TEXT("Turn the handle back up."), { *FString::Printf(TEXT("On.%s"), *Iso) }));
		S.Add(MakeStep(TEXT("Restart: press START"), TEXT("Release any E-stop you pushed in first."), { TEXT("Start.*") }));
		return S;
	};
	const FString Iso1 = TEXT("Isolator1"), Iso1Name = TEXT("Isolator 1 (infeed + roller buffer)");
	const FString Iso2 = TEXT("Isolator2"), Iso2Name = TEXT("Isolator 2 (station belt + return side)");

	Scenarios.Reset();
	{
		FTrainerScenario S;
		S.Title = TEXT("Fault 1: Photo eye fault (buffer zone 2)");
		S.Symptom = TEXT("Buffer zone 2 reads BLOCKED with no pallet in it. The zone will not release and the line has stopped.");
		S.DoneMessage = TEXT("Zone 2 sees its reflector again and releases pallets.");
		S.FaultParts = { TEXT("PE2"), TEXT("ZC2") };
		S.Isolator = *Iso1;
		S.Steps = Wrap(Iso1, Iso1Name, {
			MakeStep(TEXT("Unscrew the zone 2 controller cover and lift it off"), TEXT("Screwdriver, two screws. Operator side of the roller buffer, middle zone."), { TEXT("Open.ZC2") }),
			MakeStep(TEXT("Read the sensor LED on the controller board"), TEXT("Look closely at the board."), { TEXT("Inspect.ZC2") }),
			MakeStep(TEXT("Check the zone 2 photo eye"), TEXT("Drive side of zone 2. Is it pointing at its reflector?"), { TEXT("Inspect.PE2") }),
			MakeStep(TEXT("Realign the photo eye and wipe the lens"), TEXT("Twist it straight by hand, then wipe it with the cloth."), { TEXT("Fix.PE2") }),
			MakeStep(TEXT("Refit the zone controller cover"), TEXT("Put it back and tighten both screws."), { TEXT("Close.ZC2") }) });
		Scenarios.Add(S);
	}
	{
		FTrainerScenario S;
		S.Title = TEXT("Fault 2: Seized roller (chain-driven section)");
		S.Symptom = TEXT("The chain-driven roller section squealed and stopped. Its small gearmotor has tripped.");
		S.DoneMessage = TEXT("All chain-driven rollers turn freely again.");
		S.FaultParts = { TEXT("Roller6") };
		S.Isolator = *Iso2;
		S.Steps = Wrap(Iso2, Iso2Name, {
			MakeStep(TEXT("Unbolt and lift off the chain guard"), TEXT("Spanner, four bolts. Return side, the yellow guard over the chains."), { TEXT("Open.ChainGuard") }),
			MakeStep(TEXT("Find the seized roller"), TEXT("Look along the chain-driven rollers: one is rusty and does not turn."), { TEXT("Inspect.Roller6") }),
			MakeStep(TEXT("Pull out the seized roller and fit a new one"), TEXT("The new roller is on the tool bench."), { TEXT("Fix.Roller6") }),
			MakeStep(TEXT("Refit and bolt the chain guard"), TEXT("Put it back and tighten all four bolts with the spanner."), { TEXT("Close.ChainGuard") }) });
		Scenarios.Add(S);
	}
	{
		FTrainerScenario S;
		S.Title = TEXT("Fault 3: Belt mistracking (station belt)");
		S.Symptom = TEXT("The belt drift switch tripped. The station belt has run off to the drive side and rubs the frame.");
		S.DoneMessage = TEXT("Run it empty and watch: the belt now tracks in the centre.");
		S.FaultParts = { TEXT("DriftSwitch"), TEXT("TakeUp"), TEXT("BeltTrack") };
		S.Isolator = *Iso2;
		S.Steps = Wrap(Iso2, Iso2Name, {
			MakeStep(TEXT("Unbolt the tail-end nip guard and take it off"), TEXT("Spanner, two bolts. Station belt tail, where the roller buffer hands over."), { TEXT("Open.TailGuard") }),
			MakeStep(TEXT("Check the drift switch and the belt edge"), TEXT("Drive side, near the head end of the station belt."), { TEXT("Inspect.DriftSwitch") }),
			MakeStep(TEXT("Adjust the drive-side take-up bolt"), TEXT("Spanner, clockwise. Tail end, drive side: this squares the tail pulley so the belt runs centre."), { TEXT("Fix.TakeUp") }),
			MakeStep(TEXT("Reset the drift switch arm"), TEXT("Push the arm upright by hand."), { TEXT("Reset.DriftSwitch") }),
			MakeStep(TEXT("Refit the tail nip guard"), TEXT("Put it back and tighten both bolts."), { TEXT("Close.TailGuard") }) });
		Scenarios.Add(S);
	}
	{
		FTrainerScenario S;
		S.Title = TEXT("Fault 4: Torn belt splice (station belt)");
		S.Symptom = TEXT("The zero-speed sensor stopped the station belt: it slipped. The mechanical splice is tearing out.");
		S.DoneMessage = TEXT("New splice holds. Check it after the first hour of running.");
		S.FaultParts = { TEXT("Splice") };
		S.Isolator = *Iso2;
		S.Steps = Wrap(Iso2, Iso2Name, {
			MakeStep(TEXT("Unbolt the side mesh guard by the splice"), TEXT("Spanner, four bolts. Operator side, middle of the station belt."), { TEXT("Open.MeshPanel2") }),
			MakeStep(TEXT("Inspect the splice"), TEXT("Get close and look along the joint."), { TEXT("Inspect.Splice") }),
			MakeStep(TEXT("Clamp the belt either side of the splice"), TEXT("Two clamps from the bench, so the belt cannot move while you cut it."), { TEXT("Clamp.Splice") }),
			MakeStep(TEXT("Cut the ends square and fit a new hinged splice"), TEXT("Belt cutter first, then lay the new splice over the cut."), { TEXT("Fix.Splice") }),
			MakeStep(TEXT("Remove the belt clamps"), TEXT("Take both off."), { TEXT("Unclamp.Splice") }),
			MakeStep(TEXT("Refit the side mesh guard"), TEXT("Put it back and tighten all four bolts."), { TEXT("Close.MeshPanel2") }) });
		Scenarios.Add(S);
	}
	{
		FTrainerScenario S;
		S.Title = TEXT("Fault 5: Motor overload (station belt drive)");
		S.Symptom = TEXT("Amber OVERLOAD lamp on the cabinet. The station belt motor tripped its overload relay and is hot.");
		S.DoneMessage = TEXT("Motor cools properly with a clean fan. Add it to the cleaning schedule.");
		S.FaultParts = { TEXT("Motor"), TEXT("Overload") };
		S.Isolator = *Iso2;
		S.Steps = Wrap(Iso2, Iso2Name, {
			MakeStep(TEXT("Unscrew the motor fan cover and take it off"), TEXT("Screwdriver, three screws. Station belt head end, drive side: the blue motor."), { TEXT("Open.FanCover") }),
			MakeStep(TEXT("Inspect the fan and cooling fins"), TEXT("Look closely at the open end of the motor."), { TEXT("Inspect.Motor") }),
			MakeStep(TEXT("Clean the fan grille and the motor fins"), TEXT("Use the brush, along the fins."), { TEXT("Fix.Motor") }),
			MakeStep(TEXT("Refit the fan cover"), TEXT("Put it back and tighten all three screws."), { TEXT("Close.FanCover") }),
			MakeStep(TEXT("Open the control cabinet door"), TEXT("Grab the edge and swing it open."), { TEXT("Open.CabinetDoor") }),
			MakeStep(TEXT("Press RESET on the tripped overload relay"), TEXT("Inside the cabinet, under the contactors: the blue button."), { TEXT("Reset.Overload") }),
			MakeStep(TEXT("Close the cabinet door"), TEXT("Swing it shut."), { TEXT("Close.CabinetDoor") }) });
		Scenarios.Add(S);
	}
}

void ATrainerProcedureManager::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
	{
		Parts.Add(*It);
	}
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		UStaticMeshComponent* M = It->GetStaticMeshComponent();
		UStaticMesh* SM = M ? M->GetStaticMesh() : nullptr;
		if (!SM)
		{
			continue;
		}
		const FName N = SM->GetFName();
		if (SpinMeshNames.Contains(N))
		{
			M->SetMobility(EComponentMobility::Movable);
			Spinners.Add(*It);
		}
		else if (N == TEXT("SM_StackLight"))
		{
			StackLight = *It;
		}
		else if (N == TEXT("SM_Lamp_Green") && !LampRun)
		{
			LampRun = *It;
		}
		else if (N == TEXT("SM_Lamp_Amber"))
		{
			(LampFault ? LampOverload : LampFault) = *It;
		}
	}
	// A line-flow actor moves the pallets and turns the rollers at the right speed; then it owns the spinning.
	if (TActorIterator<ATrainerLineFlow>(GetWorld()))
	{
		Spinners.Reset();
	}
	Phase = ETrainerPhase::Sandbox;
	SetLineRunning(true);
	Message(FString::Printf(TEXT("Line running normally. %s to start a fault scenario."), *PickFaultHint), MsgInfo);
}

void ATrainerProcedureManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HandsOn)
	{
		// first frame: every part knows its place by now
		HandsOn = GetWorld()->SpawnActor<ATrainerHandsOn>();
		HandsOn->Setup(this);
		if (!UGameplayStatics::GetActorOfClass(this, ATrainerWarehouse::StaticClass()))
		{
			GetWorld()->SpawnActor<ATrainerWarehouse>();
		}
	}
	if (Phase == ETrainerPhase::FaultRunning && GetWorld()->GetTimeSeconds() >= TripAt)
	{
		Trip();
	}
	if (bLineRunning)
	{
		const float D = SpinSpeed * DeltaSeconds;
		for (AActor* A : Spinners)
		{
			if (!A)
			{
				continue;
			}
			bool bBlocked = false;
			for (ATrainerPartActor* P : Parts)
			{
				if (P && P->IsSpinBlocked(A))
				{
					bBlocked = true;
					break;
				}
			}
			if (!bBlocked)
			{
				A->AddActorLocalRotation(FRotator(-D, 0.f, 0.f));
			}
		}
	}
	// Flash the fault tier while tripped.
	if (Phase == ETrainerPhase::Procedure && StackLight)
	{
		const bool bBlink = FMath::Frac(GetWorld()->GetTimeSeconds() * 1.5) < 0.5;
		SetSlotColor(StackLight, TEXT("M_Light_Amber"), FLinearColor(1.f, 0.55f, 0.f), bBlink);
	}
}

void ATrainerProcedureManager::StartScenario(int32 Index)
{
	if (!Scenarios.IsValidIndex(Index))
	{
		return;
	}
	ResetAllParts();
	ScenarioIndex = Index;
	StepIndex = 0;
	WrongCount = 0;
	const FTrainerScenario& S = Scenarios[Index];
	for (const FName& Id : S.FaultParts)
	{
		if (ATrainerPartActor* P = FindPart(Id))
		{
			P->SetFaultActive(true);
		}
	}
	Phase = ETrainerPhase::FaultRunning;
	TripAt = GetWorld()->GetTimeSeconds() + TripDelay;
	SetLineRunning(true);
	Message(FString::Printf(TEXT("%s - watch the line..."), *S.Title), MsgInfo);
	OnChanged.Broadcast();
}

void ATrainerProcedureManager::EndScenario()
{
	ResetAllParts();
	ScenarioIndex = INDEX_NONE;
	StepIndex = 0;
	Phase = ETrainerPhase::Sandbox;
	SetLineRunning(true);
	Message(FString::Printf(TEXT("Free play: line running. %s to start a fault scenario."), *PickFaultHint), MsgInfo);
	OnChanged.Broadcast();
}

void ATrainerProcedureManager::Trip()
{
	const FTrainerScenario* S = GetScenario();
	Phase = ETrainerPhase::Procedure;
	StartTime = GetWorld()->GetTimeSeconds();
	SetLineRunning(false);
	Message(FString::Printf(TEXT("LINE TRIPPED: %s"), S ? *S->Symptom : TEXT("")), MsgWarn);
	OnChanged.Broadcast();
}

void ATrainerProcedureManager::ResetAllParts()
{
	for (ATrainerPartActor* P : Parts)
	{
		if (P)
		{
			P->ResetPart();
		}
	}
	if (HandsOn)
	{
		HandsOn->ResetWork();
	}
}

bool ATrainerProcedureManager::IsExpected(FName Action) const
{
	return Phase == ETrainerPhase::Procedure ? FindStepFor(Action, StepIndex) == StepIndex : Phase != ETrainerPhase::FaultRunning;
}

void ATrainerProcedureManager::PostNote(const FString& Text)
{
	Message(Text, MsgInfo);
}

bool ATrainerProcedureManager::TryPartAction(ATrainerPartActor* Part)
{
	return Part ? TryAction(Part->GetNextAction(), Part) : false;
}

ATrainerPartActor* ATrainerProcedureManager::FindPart(FName PartId) const
{
	for (ATrainerPartActor* P : Parts)
	{
		if (P && P->PartId == PartId)
		{
			return P;
		}
	}
	return nullptr;
}

FString ATrainerProcedureManager::PartName(FName PartId) const
{
	const ATrainerPartActor* P = FindPart(PartId);
	return P && !P->DisplayName.IsEmpty() ? P->DisplayName : PartId.ToString();
}

bool ATrainerProcedureManager::Matches(FName Pattern, FName Action)
{
	const FString P = Pattern.ToString();
	if (P.EndsWith(TEXT("*")))
	{
		return Action.ToString().StartsWith(P.LeftChop(1));
	}
	return Pattern == Action;
}

int32 ATrainerProcedureManager::FindStepFor(FName Action, int32 From) const
{
	const FTrainerScenario* S = GetScenario();
	if (!S)
	{
		return INDEX_NONE;
	}
	for (int32 i = FMath::Max(0, From); i < S->Steps.Num(); ++i)
	{
		for (const FName& A : S->Steps[i].Actions)
		{
			if (Matches(A, Action))
			{
				return i;
			}
		}
	}
	return INDEX_NONE;
}

bool ATrainerProcedureManager::AnyEStopLatched() const
{
	for (ATrainerPartActor* P : Parts)
	{
		if (P && P->IsLatched())
		{
			return true;
		}
	}
	return false;
}

bool ATrainerProcedureManager::AnyIsolatorOff() const
{
	for (ATrainerPartActor* P : Parts)
	{
		if (P && P->HasAction(TEXT("Off")) && P->IsOpen())
		{
			return true;
		}
	}
	return false;
}

bool ATrainerProcedureManager::IsUnlockDone() const
{
	const FTrainerScenario* S = GetScenario();
	if (!S)
	{
		return true;
	}
	const int32 UnlockStep = FindStepFor(FName(*FString::Printf(TEXT("Unlock.%s"), *S->Isolator.ToString())), 0);
	return UnlockStep == INDEX_NONE || StepIndex > UnlockStep;
}

void ATrainerProcedureManager::Accept(ATrainerPartActor* Part, ETrainerActionEffect Effect)
{
	if (Part)
	{
		Part->ApplyNextAction();
		OnPartAction.Broadcast(Part, Effect);
		if (Effect == ETrainerActionEffect::ClearFault)
		{
			ClearIndicatorFaults();
		}
	}
	UpdateIndicators();
	OnChanged.Broadcast();
}

void ATrainerProcedureManager::ClearIndicatorFaults()
{
	// Parts that only show a fault (no repair action of their own) clear with the repair.
	for (ATrainerPartActor* P : Parts)
	{
		if (P && P->IsFaultActive() && !P->Actions.ContainsByPredicate([](const FTrainerPartAction& A) { return A.Effect == ETrainerActionEffect::ClearFault; }))
		{
			P->SetFaultActive(false);
		}
	}
}

bool ATrainerProcedureManager::TryAction(FName Action, ATrainerPartActor* Part)
{
	if (Action.IsNone())
	{
		return false;
	}
	if (!Part)
	{
		FString L, R;
		Action.ToString().Split(TEXT("."), &L, &R);
		Part = FindPart(FName(*R));
	}
	if (Part && Part->GetNextAction() != Action)
	{
		Message(FString::Printf(TEXT("%s: next is \"%s\"."), *Part->DisplayName, *Part->GetNextPrompt()), MsgWarn);
		return false;
	}
	const ETrainerActionEffect Effect = Part ? Part->GetNextEffect() : ETrainerActionEffect::None;
	const FName V = Verb(Action);
	const FString Name = Part ? Part->DisplayName : Action.ToString();

	// ---------------- free play
	if (Phase == ETrainerPhase::Sandbox || Phase == ETrainerPhase::Complete)
	{
		if (V == TEXT("Stop") || V == TEXT("EStop") || V == TEXT("Off"))
		{
			SetLineRunning(false);
			Message(V == TEXT("Off") ? FString::Printf(TEXT("%s switched OFF: line stopped."), *Name) : FString(TEXT("Line stopped.")), MsgInfo);
		}
		else if (V == TEXT("Start"))
		{
			if (AnyEStopLatched())
			{
				Message(TEXT("START does nothing: an E-stop is still pushed in."), MsgWarn);
				return false;
			}
			if (AnyIsolatorOff())
			{
				Message(TEXT("START does nothing: an isolator is switched OFF."), MsgWarn);
				return false;
			}
			SetLineRunning(true);
			Message(TEXT("Line running."), MsgInfo);
		}
		else if (Effect == ETrainerActionEffect::Inspect && Part)
		{
			Message(FString::Printf(TEXT("%s: %s"), *Name, *Part->GetInspectNote()), MsgInfo);
		}
		else if (Part)
		{
			Message(FString::Printf(TEXT("%s: %s"), *Name, *Part->GetNextPrompt()), MsgInfo);
		}
		Accept(Part, Effect);
		return true;
	}

	// ---------------- fault just happened
	if (Phase == ETrainerPhase::FaultRunning)
	{
		Message(TEXT("Something is wrong with the line... wait for it to stop."), MsgWarn);
		return false;
	}

	// ---------------- procedure
	const FTrainerScenario& S = *GetScenario();
	const int32 Here = FindStepFor(Action, StepIndex);
	if (Here == StepIndex)
	{
		const bool bRestart = (StepIndex == S.Steps.Num() - 1);
		if (bRestart && AnyEStopLatched())
		{
			Message(FString::Printf(TEXT("START does nothing: an E-stop is still pushed in. Release it first (%s)."), *UseAgainHint), MsgWarn);
			return false;
		}
		Accept(Part, Effect);
		FString Extra;
		if (Effect == ETrainerActionEffect::Inspect && Part)
		{
			Extra = FString::Printf(TEXT("  %s"), *Part->GetInspectNote());
		}
		else if (V == TEXT("Start") && !bRestart)
		{
			Extra = TEXT("  Nothing happens: zero energy proven.");
		}
		++StepIndex;
		if (StepIndex >= S.Steps.Num())
		{
			Phase = ETrainerPhase::Complete;
			EndTime = GetWorld()->GetTimeSeconds();
			for (const FName& Id : S.FaultParts)
			{
				if (ATrainerPartActor* P = FindPart(Id))
				{
					P->SetFaultActive(false);
				}
			}
			SetLineRunning(true);
			const int32 Sec = FMath::RoundToInt(EndTime - StartTime);
			Message(FString::Printf(TEXT("FIXED - line running. %s  Time %d:%02d, wrong-order attempts: %d. %s for another fault."),
				*S.DoneMessage, Sec / 60, Sec % 60, WrongCount, *PickFaultHint), MsgGood);
		}
		else
		{
			Message(FString::Printf(TEXT("Done: %s.%s"), *S.Steps[StepIndex - 1].Text, *Extra), MsgGood);
		}
		OnChanged.Broadcast();
		return true;
	}
	if (Here != INDEX_NONE)
	{
		++WrongCount;
		Message(FString::Printf(TEXT("WRONG ORDER: \"%s\" comes later. First: %s."), *S.Steps[Here].Text, *S.Steps[StepIndex].Text), MsgWarn, true);
		OnChanged.Broadcast();
		return false;
	}
	if (FindStepFor(Action, 0) != INDEX_NONE)
	{
		Message(TEXT("Already done."), MsgInfo);
		return false;
	}
	// Not a step of this job.
	if (Effect == ETrainerActionEffect::Inspect && Part)
	{
		Accept(Part, Effect);
		Message(FString::Printf(TEXT("%s: %s"), *Name, *Part->GetInspectNote()), MsgInfo);
		return true;
	}
	if (V == TEXT("Release"))
	{
		if (!IsUnlockDone())
		{
			Message(TEXT("Keep the E-stop pushed in until your padlock is off."), MsgWarn);
			return false;
		}
		Accept(Part, Effect);
		Message(TEXT("E-stop released."), MsgInfo);
		return true;
	}
	if (V == TEXT("Off") || V == TEXT("Lock"))
	{
		Message(FString::Printf(TEXT("That isolator does not feed the faulty section. Use %s."), *PartName(S.Isolator)), MsgWarn, true);
		++WrongCount;
		return false;
	}
	if (V == TEXT("Start"))
	{
		++WrongCount;
		Message(FString::Printf(TEXT("WRONG ORDER: not safe to start yet. Next: %s."), *S.Steps[StepIndex].Text), MsgWarn, true);
		return false;
	}
	Message(FString::Printf(TEXT("%s: not needed for this fault."), *Name), MsgInfo);
	if (Part)
	{
		Part->SetNextActionByVerb(TEXT("Inspect"));
	}
	return false;
}

void ATrainerProcedureManager::Message(const FString& Text, const FLinearColor& Color, bool bWrong)
{
	LastMessage = Text;
	LastColor = Color;
	LastMessageTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	OnMessage.Broadcast(Text, bWrong);
}

void ATrainerProcedureManager::GetLastMessage(FString& Text, FLinearColor& Color, float& AgeSeconds) const
{
	Text = LastMessage;
	Color = LastColor;
	AgeSeconds = GetWorld() ? float(GetWorld()->GetTimeSeconds() - LastMessageTime) : 0.f;
}

float ATrainerProcedureManager::GetElapsedSeconds() const
{
	if (Phase == ETrainerPhase::Procedure)
	{
		return float(GetWorld()->GetTimeSeconds() - StartTime);
	}
	return Phase == ETrainerPhase::Complete ? float(EndTime - StartTime) : 0.f;
}

FString ATrainerProcedureManager::GetStatusText() const
{
	switch (Phase)
	{
	case ETrainerPhase::FaultRunning: return TEXT("LINE RUNNING (fault developing)");
	case ETrainerPhase::Procedure:    return TEXT("LINE TRIPPED");
	case ETrainerPhase::Complete:     return TEXT("LINE RUNNING - repaired");
	default:                          return bLineRunning ? TEXT("LINE RUNNING") : TEXT("LINE STOPPED");
	}
}

void ATrainerProcedureManager::SetLineRunning(bool bRun)
{
	bLineRunning = bRun;
	UpdateIndicators();
}

void ATrainerProcedureManager::SetSlotColor(AActor* Actor, FName SlotName, const FLinearColor& Color, bool bOn)
{
	UStaticMeshComponent* M = Actor ? Actor->FindComponentByClass<UStaticMeshComponent>() : nullptr;
	if (!M)
	{
		return;
	}
	const int32 Slot = SlotName.IsNone() ? 0 : M->GetMaterialIndex(SlotName);
	if (Slot == INDEX_NONE)
	{
		return;
	}
	const FLinearColor C = bOn ? Color * 4.f : Color * 0.06f;
	const FString Key = C.ToString();
	TObjectPtr<UMaterialInstanceDynamic>* Found = ColorMIDs.Find(Key);
	UMaterialInstanceDynamic* MID = Found ? Found->Get() : nullptr;
	if (!MID)
	{
		MID = TrainerStyle::MakeColorMID(this, C, false);
		ColorMIDs.Add(Key, MID);
	}
	if (MID && M->GetMaterial(Slot) != MID)
	{
		M->SetMaterial(Slot, MID);
	}
}

void ATrainerProcedureManager::UpdateIndicators()
{
	const bool bTripped = (Phase == ETrainerPhase::Procedure);
	bool bLocked = false;
	bool bOverload = false;
	for (ATrainerPartActor* P : Parts)
	{
		if (!P)
		{
			continue;
		}
		if (P->HasAction(TEXT("Lock")) && P->GetNextAction().ToString().StartsWith(TEXT("Unlock.")))
		{
			bLocked = true;
		}
		if (P->PartId == TEXT("Overload") && P->IsFaultActive())
		{
			bOverload = true;
		}
	}
	if (StackLight)
	{
		SetSlotColor(StackLight, TEXT("M_Light_Green"), FLinearColor(0.f, 1.f, 0.1f), bLineRunning);
		SetSlotColor(StackLight, TEXT("M_Light_Red"), FLinearColor(1.f, 0.02f, 0.f), bTripped);
		SetSlotColor(StackLight, TEXT("M_Light_Amber"), FLinearColor(1.f, 0.55f, 0.f), false);
		SetSlotColor(StackLight, TEXT("M_Light_Blue"), FLinearColor(0.05f, 0.25f, 1.f), bLocked);
	}
	SetSlotColor(LampRun, TEXT("M_Lamp_Green"), FLinearColor(0.f, 1.f, 0.1f), bLineRunning);
	SetSlotColor(LampFault, TEXT("M_Lamp_Amber"), FLinearColor(1.f, 0.55f, 0.f), bTripped);
	SetSlotColor(LampOverload, TEXT("M_Lamp_Amber"), FLinearColor(1.f, 0.55f, 0.f), bOverload);
}
