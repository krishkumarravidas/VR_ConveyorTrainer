#include "TrainerPartActor.h"
#include "TrainerProcedureManager.h"
#include "TrainerHandsOn.h"
#include "TrainerStyle.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	UStaticMeshComponent* MeshOf(AActor* A)
	{
		return A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr;
	}
}

ATrainerPartActor::ATrainerPartActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);

	TouchZone = CreateDefaultSubobject<UBoxComponent>(TEXT("TouchZone"));
	TouchZone->SetupAttachment(Root);
	TouchZone->SetBoxExtent(FVector(10.f));
	TouchZone->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TouchZone->SetCollisionResponseToAllChannels(ECR_Ignore);
	TouchZone->SetCollisionResponseToChannel(ECC_Visibility, ECR_Overlap);
	TouchZone->SetGenerateOverlapEvents(false);
	TouchZone->SetHiddenInGame(true);
}

void ATrainerPartActor::BeginPlay()
{
	Super::BeginPlay();
	Targets.RemoveAll([](const TObjectPtr<AActor>& A) { return A == nullptr; });
	CaptureTargets();
	BuildZone();
	BuildMarkers();

	for (TActorIterator<ATrainerProcedureManager> It(GetWorld()); It; ++It)
	{
		Manager = *It;
		break;
	}
}

void ATrainerPartActor::CaptureTargets()
{
	ClosedTransforms.Reset();
	SavedMeshes.Reset();
	SavedMaterials.Reset();
	SavedMaterialStart.Reset();
	for (AActor* T : Targets)
	{
		if (USceneComponent* R = T->GetRootComponent())
		{
			R->SetMobility(EComponentMobility::Movable);
		}
		ClosedTransforms.Add(T->GetActorTransform());
		UStaticMeshComponent* M = MeshOf(T);
		SavedMeshes.Add(M ? M->GetStaticMesh() : nullptr);
		SavedMaterialStart.Add(SavedMaterials.Num());
		if (M)
		{
			for (int32 i = 0; i < M->GetNumMaterials(); ++i)
			{
				SavedMaterials.Add(M->GetMaterial(i));
			}
		}
	}
	SavedMaterialStart.Add(SavedMaterials.Num());
	PressBase = ClosedTransforms;
	FBox B(ForceInit);
	for (AActor* T : Targets)
	{
		FVector O, E;
		T->GetActorBounds(false, O, E);
		B += FBox(O - E, O + E);
	}
	if (B.IsValid)
	{
		ClosedBox = B;
	}
}

FTransform ATrainerPartActor::GetPoseAt(int32 Index, float Alpha) const
{
	FTransform X = GetClosedTransform(Index);
	if (OpenTransforms.IsValidIndex(Index))
	{
		X.Blend(GetClosedTransform(Index), OpenTransforms[Index], Alpha);
	}
	return X;
}

FBox ATrainerPartActor::GetZoneBox() const
{
	return TouchZone->Bounds.GetBox();
}

void ATrainerPartActor::BeginManual()
{
	if (!bManual)
	{
		bManual = true;
		ManualBase.Reset();
		for (AActor* T : Targets)
		{
			ManualBase.Add(T->GetActorTransform());
		}
	}
}

void ATrainerPartActor::SetCarried(const FTransform& FirstTarget)
{
	BeginManual();
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		FTransform X = i == 0 ? FirstTarget : ClosedTransforms[i].GetRelativeTransform(ClosedTransforms[0]) * FirstTarget;
		X.SetScale3D(ClosedTransforms[i].GetScale3D());
		Targets[i]->SetActorTransform(X);
	}
}

void ATrainerPartActor::SetPreview(float Alpha)
{
	BeginManual();
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		Targets[i]->SetActorTransform(GetPoseAt(i, Alpha));
	}
}

void ATrainerPartActor::EndManual()
{
	if (!bManual)
	{
		return;
	}
	bManual = false;
	OpenAlpha = bOpen ? 1.f : 0.f;
	SettleAlpha = 0.f;
	SettleFrom.Reset();
	for (AActor* T : Targets)
	{
		SettleFrom.Add(T->GetActorTransform());
	}
}

void ATrainerPartActor::BuildZone()
{
	const int32 N = (ZoneTargetCount > 0) ? FMath::Min(ZoneTargetCount, Targets.Num()) : Targets.Num();
	FBox Box(ForceInit);
	for (int32 i = 0; i < N; ++i)
	{
		FVector O, E;
		Targets[i]->GetActorBounds(false, O, E);
		Box += FBox(O - E, O + E);
	}
	if (!Box.IsValid)
	{
		return;
	}
	// Sit on the first target and follow it (doors, covers), zone stays world-aligned at start.
	SetActorLocation(Box.GetCenter());
	SetActorRotation(FRotator::ZeroRotator);
	TouchZone->SetBoxExtent(Box.GetExtent() + FVector(ZoneMargin));
	if (Targets.Num() > 0)
	{
		AttachToActor(Targets[0], FAttachmentTransformRules::KeepWorldTransform);
	}
}

void ATrainerPartActor::BuildMarkers()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (const FTrainerMarker& Mk : Markers)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Cube);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetWorldTransform(FTransform(Mk.WorldTransform.GetRotation(), Mk.WorldTransform.GetLocation(), Mk.Size / 100.f));
		if (UMaterialInstanceDynamic* MID = TrainerStyle::MakeColorMID(this, Mk.Color, true))
		{
			C->SetMaterial(0, MID);
		}
		C->RegisterComponent();
		C->SetHiddenInGame(true);
		C->SetVisibility(false);
		MarkerComps.Add(C);
	}
}

void ATrainerPartActor::SetMarkersVisible(bool bVisible)
{
	bVisible = bVisible && bUseMarkerBoxes;
	for (UStaticMeshComponent* C : MarkerComps)
	{
		if (C)
		{
			C->SetHiddenInGame(!bVisible);
			C->SetVisibility(bVisible);
		}
	}
}

FName ATrainerPartActor::GetNextAction() const
{
	if (!Actions.IsValidIndex(ActionIndex))
	{
		return NAME_None;
	}
	return FName(*FString::Printf(TEXT("%s.%s"), *Actions[ActionIndex].Verb.ToString(), *PartId.ToString()));
}

FString ATrainerPartActor::GetNextPrompt() const
{
	return Actions.IsValidIndex(ActionIndex) ? Actions[ActionIndex].Prompt : FString();
}

ETrainerActionEffect ATrainerPartActor::GetNextEffect() const
{
	return Actions.IsValidIndex(ActionIndex) ? Actions[ActionIndex].Effect : ETrainerActionEffect::None;
}

bool ATrainerPartActor::HasAction(FName Verb) const
{
	return Actions.ContainsByPredicate([Verb](const FTrainerPartAction& A) { return A.Verb == Verb; });
}

void ATrainerPartActor::SetNextActionByVerb(FName Verb)
{
	const int32 i = Actions.IndexOfByPredicate([Verb](const FTrainerPartAction& A) { return A.Verb == Verb; });
	if (i != INDEX_NONE)
	{
		ActionIndex = i;
	}
}

void ATrainerPartActor::ApplyNextAction()
{
	if (!Actions.IsValidIndex(ActionIndex))
	{
		return;
	}
	switch (Actions[ActionIndex].Effect)
	{
	case ETrainerActionEffect::Open:
		bOpen = true;
		break;
	case ETrainerActionEffect::Close:
		bOpen = false;
		break;
	case ETrainerActionEffect::Press:
	case ETrainerActionEffect::Latch:
		if (Targets.Num() > 0 && Targets[0])
		{
			PressBase[0] = Targets[0]->GetActorTransform();
			Targets[0]->SetActorTransform(FTransform(PressLocalOffset) * PressBase[0]);
		}
		if (Actions[ActionIndex].Effect == ETrainerActionEffect::Latch)
		{
			bLatched = true;
		}
		else
		{
			GetWorldTimerManager().SetTimer(PressTimer, this, &ATrainerPartActor::ReleasePress, 0.18f, false);
		}
		break;
	case ETrainerActionEffect::Unlatch:
		bLatched = false;
		ReleasePress();
		break;
	case ETrainerActionEffect::ClearFault:
		SetFaultActive(false);
		break;
	case ETrainerActionEffect::ShowMarkers:
		SetMarkersVisible(true);
		break;
	case ETrainerActionEffect::HideMarkers:
		SetMarkersVisible(false);
		break;
	default:
		break;
	}
	ActionIndex = (ActionIndex + 1) % Actions.Num();
}

void ATrainerPartActor::ReleasePress()
{
	if (Targets.Num() > 0 && Targets[0] && PressBase.Num() > 0)
	{
		Targets[0]->SetActorTransform(PressBase[0]);
	}
}

void ATrainerPartActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bManual)
	{
		return;
	}
	if (SettleAlpha < 1.f)
	{
		SettleAlpha = FMath::Min(1.f, SettleAlpha + DeltaSeconds * 4.f);
		for (int32 i = 0; i < Targets.Num() && i < SettleFrom.Num(); ++i)
		{
			FTransform X;
			X.Blend(SettleFrom[i], OpenTransforms.IsValidIndex(i) || !ManualBase.IsValidIndex(i) ? GetPoseAt(i, OpenAlpha) : ManualBase[i], FMath::SmoothStep(0.f, 1.f, SettleAlpha));
			Targets[i]->SetActorTransform(X);
		}
		return;
	}
	const float Goal = bOpen ? 1.f : 0.f;
	if (FMath::IsNearlyEqual(OpenAlpha, Goal) || OpenTransforms.Num() == 0)
	{
		return;
	}
	OpenAlpha = FMath::FInterpConstantTo(OpenAlpha, Goal, DeltaSeconds, 2.5f);
	const float A = FMath::SmoothStep(0.f, 1.f, OpenAlpha);
	for (int32 i = 0; i < Targets.Num() && i < OpenTransforms.Num(); ++i)
	{
		FTransform X;
		X.Blend(ClosedTransforms[i], OpenTransforms[i], A);
		Targets[i]->SetActorTransform(X);
	}
}

bool ATrainerPartActor::IsFaultTarget(int32 Index) const
{
	return FaultTargetIndices.Num() == 0 || FaultTargetIndices.Contains(Index);
}

void ATrainerPartActor::SetFaultActive(bool bActive)
{
	if (bFault == bActive)
	{
		return;
	}
	bFault = bActive;
	if (bFault)
	{
		ApplyFaultVisuals();
	}
	else
	{
		for (int32 i = 0; i < Targets.Num(); ++i)
		{
			if (IsFaultTarget(i))
			{
				RestoreTarget(i);
			}
		}
	}
}

void ATrainerPartActor::ApplyFaultVisuals()
{
	const FQuat Q = FaultWorldRotation.Quaternion();
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		if (!IsFaultTarget(i) || !Targets[i])
		{
			continue;
		}
		AActor* T = Targets[i];
		if (!FaultWorldRotation.IsNearlyZero() || !FaultWorldOffset.IsNearlyZero())
		{
			FVector O, E;
			T->GetActorBounds(false, O, E);
			const FTransform Cur = ClosedTransforms[i];
			const FVector Loc = O + Q.RotateVector(Cur.GetLocation() - O) + FaultWorldOffset;
			T->SetActorTransform(FTransform(Q * Cur.GetRotation(), Loc, Cur.GetScale3D()));
		}
		if (UStaticMeshComponent* M = MeshOf(T))
		{
			if (FaultMeshes.IsValidIndex(i) && FaultMeshes[i])
			{
				M->SetStaticMesh(FaultMeshes[i]);
			}
			if (FaultMaterial)
			{
				for (int32 s = 0; s < M->GetNumMaterials(); ++s)
				{
					M->SetMaterial(s, FaultMaterial);
				}
			}
		}
	}
}

void ATrainerPartActor::RestoreTarget(int32 i)
{
	AActor* T = Targets.IsValidIndex(i) ? Targets[i].Get() : nullptr;
	if (!T)
	{
		return;
	}
	if (!FaultWorldRotation.IsNearlyZero() || !FaultWorldOffset.IsNearlyZero())
	{
		T->SetActorTransform(ClosedTransforms[i]);
	}
	if (UStaticMeshComponent* M = MeshOf(T))
	{
		if (SavedMeshes.IsValidIndex(i) && SavedMeshes[i] && M->GetStaticMesh() != SavedMeshes[i])
		{
			M->SetStaticMesh(SavedMeshes[i]);
		}
		const int32 Start = SavedMaterialStart[i];
		const int32 End = SavedMaterialStart[i + 1];
		for (int32 s = 0; s < End - Start && s < M->GetNumMaterials(); ++s)
		{
			M->SetMaterial(s, SavedMaterials[Start + s]);
		}
	}
}

void ATrainerPartActor::ResetPart()
{
	GetWorldTimerManager().ClearTimer(PressTimer);
	SetFaultActive(false);
	bOpen = false;
	bLatched = false;
	OpenAlpha = 0.f;
	bManual = false;
	SettleAlpha = 1.f;
	ActionIndex = 0;
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		if (Targets[i])
		{
			Targets[i]->SetActorTransform(ClosedTransforms[i]);
		}
	}
	PressBase = ClosedTransforms;
	SetMarkersVisible(false);
}

bool ATrainerPartActor::IsSpinBlocked(const AActor* Actor) const
{
	if (!bFault || !bFaultStopsSpin)
	{
		return false;
	}
	const int32 i = Targets.IndexOfByKey(Actor);
	return i != INDEX_NONE && IsFaultTarget(i);
}

float ATrainerPartActor::GetZoneVolume() const
{
	const FVector E = TouchZone->GetScaledBoxExtent();
	return 8.f * E.X * E.Y * E.Z;
}

bool ATrainerPartActor::CanInteract_Implementation() const
{
	return Actions.Num() > 0;
}

void ATrainerPartActor::SetHovered_Implementation(bool bInHovered)
{
	bHovered = bInHovered;
}

void ATrainerPartActor::Interact_Implementation()
{
	ATrainerHandsOn* Work = Manager.IsValid() ? Manager->GetHandsOn() : nullptr;
	if (Work && Work->NeedsHands(this))
	{
		Work->Explain(this); // touching it is not doing it
	}
	else if (Manager.IsValid())
	{
		Manager->TryPartAction(this);
	}
	else
	{
		ApplyNextAction();
	}
}
