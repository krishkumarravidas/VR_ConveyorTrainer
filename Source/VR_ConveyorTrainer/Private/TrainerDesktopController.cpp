#include "TrainerDesktopController.h"
#include "TrainerInteractable.h"
#include "TrainerHandsOn.h"
#include "TrainerPartActor.h"
#include "TrainerProcedureManager.h"
#include "Camera/PlayerCameraManager.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "InputKeyEventArgs.h"

bool UTrainerCrouchCameraModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	const ATrainerDesktopController* PC = CameraOwner ? Cast<ATrainerDesktopController>(CameraOwner->GetOwningPlayerController()) : nullptr;
	const float Goal = (PC && PC->IsCrouching()) ? CrouchDrop : 0.f;
	CurrentDrop = FMath::FInterpTo(CurrentDrop, Goal, DeltaTime, 10.f);
	InOutPOV.Location.Z -= CurrentDrop;
	return false;
}

ATrainerDesktopController::ATrainerDesktopController()
{
	static ConstructorHelpers::FClassFinder<APlayerCameraManager> CamClass(TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCameraManager"));
	if (CamClass.Succeeded())
	{
		PlayerCameraManagerClass = CamClass.Class;
	}
}

void ATrainerDesktopController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController())
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		for (const TCHAR* Path : { TEXT("/Game/Input/IMC_Default.IMC_Default"), TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook") })
		{
			if (UInputMappingContext* IMC = LoadObject<UInputMappingContext>(nullptr, Path))
			{
				Sub->AddMappingContext(IMC, 0);
			}
		}
	}
	if (PlayerCameraManager)
	{
		// Let the trainee look right down at guards, motors and rollers near the floor.
		PlayerCameraManager->ViewPitchMin = -85.f;
		PlayerCameraManager->ViewPitchMax = 85.f;
		CrouchMod = Cast<UTrainerCrouchCameraModifier>(PlayerCameraManager->AddNewCameraModifier(UTrainerCrouchCameraModifier::StaticClass()));
	}
	for (TActorIterator<ATrainerProcedureManager> It(GetWorld()); It; ++It)
	{
		Manager = *It;
		break;
	}
	SetInputMode(FInputModeGameOnly());
	SetShowMouseCursor(false);
}

void ATrainerDesktopController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	SetupCrouch();
}

void ATrainerDesktopController::SetupCrouch()
{
	if (ACharacter* C = Cast<ACharacter>(GetPawn()))
	{
		if (UCharacterMovementComponent* Move = C->GetCharacterMovement())
		{
			Move->GetNavAgentPropertiesRef().bCanCrouch = true;
			Move->SetCrouchedHalfHeight(CrouchedHalfHeight);
			Move->MaxWalkSpeedCrouched = 160.f;
		}
	}
}

bool ATrainerDesktopController::IsCrouching() const
{
	const ACharacter* C = Cast<ACharacter>(GetPawn());
	return C && C->bIsCrouched;
}

void ATrainerDesktopController::SimulateKeyTap(FKey Key)
{
	InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
	PendingRelease.Add(Key);
}

void ATrainerDesktopController::PlayerTick(float DeltaTime)
{
	// Release simulated taps one frame after they were pressed.
	TArray<FKey> Release = MoveTemp(PendingRelease);
	PendingRelease.Reset();
	Super::PlayerTick(DeltaTime);
	ACharacter* C = Cast<ACharacter>(GetPawn());

	// Crouch: hold Ctrl, or tap C to toggle.
	if (WasInputKeyJustPressed(EKeys::C))
	{
		bCrouchToggled = !bCrouchToggled;
	}
	if (C)
	{
		const bool bWant = bCrouchToggled || IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
		if (bWant && !C->bIsCrouched)
		{
			C->Crouch();
		}
		else if (!bWant && C->bIsCrouched)
		{
			C->UnCrouch();
		}
	}

	UpdateFocus();
	ATrainerHandsOn* Work = Manager.IsValid() ? Manager->GetHandsOn() : nullptr;
	if (WasInputKeyJustPressed(EKeys::E) && !(Work && Work->DesktopUse(Focus.Get())) && Focus.IsValid())
	{
		ITrainerInteractable::Execute_Interact(Focus.Get());
	}

	if (Manager.IsValid())
	{
		const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five };
		for (int32 i = 0; i < 5; ++i)
		{
			if (WasInputKeyJustPressed(Keys[i]))
			{
				Manager->StartScenario(i);
			}
		}
		if (WasInputKeyJustPressed(EKeys::Zero))
		{
			Manager->EndScenario();
		}
	}
	for (const FKey& K : Release)
	{
		InputKey(FInputKeyEventArgs::CreateSimulated(K, IE_Released, 0.f));
	}
}

void ATrainerDesktopController::UpdateFocus()
{
	// Use the rendered camera (it sits on the animated head), not the pawn's view point.
	FVector Eye;
	FRotator Rot;
	if (PlayerCameraManager)
	{
		Eye = PlayerCameraManager->GetCameraLocation();
		Rot = PlayerCameraManager->GetCameraRotation();
	}
	else
	{
		GetPlayerViewPoint(Eye, Rot);
	}
	const FVector End = Eye + Rot.Vector() * Reach;

	TArray<FHitResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TrainerFocus), false, GetPawn());
	GetWorld()->LineTraceMultiByChannel(Hits, Eye, End, ECC_Visibility, Params);
	LastStart = Eye;
	LastEnd = End;
	LastTouched.Reset();
	for (const FHitResult& H : Hits)
	{
		LastTouched.Add(H.GetActor());
	}

	// What the ray actually hits (the last hit, if it blocks).
	const AActor* Blocker = (Hits.Num() > 0 && Hits.Last().bBlockingHit) ? Hits.Last().GetActor() : nullptr;

	AActor* Best = nullptr;
	float BestVolume = TNumericLimits<float>::Max();
	bool bBestOwnsBlocker = false;
	for (const FHitResult& H : Hits)
	{
		AActor* A = H.GetActor();
		if (!A || !A->Implements<UTrainerInteractable>() || !ITrainerInteractable::Execute_CanInteract(A))
		{
			continue;
		}
		// Prefer the part whose own mesh the ray hits (a guard beats the roller behind it);
		// then the smallest zone (a button on a door beats the door).
		const ATrainerPartActor* P = Cast<ATrainerPartActor>(A);
		const bool bOwns = P && Blocker && P->Targets.Contains(Blocker);
		const float Vol = P ? P->GetZoneVolume() : 1.e9f;
		if ((bOwns && !bBestOwnsBlocker) || (bOwns == bBestOwnsBlocker && Vol < BestVolume))
		{
			Best = A;
			BestVolume = Vol;
			bBestOwnsBlocker = bOwns;
		}
	}
	if (Best != Focus.Get())
	{
		if (Focus.IsValid())
		{
			ITrainerInteractable::Execute_SetHovered(Focus.Get(), false);
		}
		Focus = Best;
		if (Best)
		{
			ITrainerInteractable::Execute_SetHovered(Best, true);
		}
	}
}
