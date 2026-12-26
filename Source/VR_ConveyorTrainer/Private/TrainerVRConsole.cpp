#include "TrainerVRConsole.h"
#include "TrainerButton.h"
#include "TrainerPanel.h"
#include "TrainerProcedureManager.h"
#include "TrainerHandsOn.h"
#include "TrainerStyle.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "IXRTrackingSystem.h"
#include "Kismet/GameplayStatics.h"
#include "MotionControllerComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	FString ShortTitle(const FString& Title)
	{
		FString L, R;
		FString T = Title;
		if (T.Split(TEXT(": "), &L, &R))
		{
			T = R;
		}
		if (T.Split(TEXT(" ("), &L, &R))
		{
			T = L;
		}
		return T;
	}
}

ATrainerVRConsole::ATrainerVRConsole()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	Post = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Post"));
	Post->SetupAttachment(Root);
	Base = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Base"));
	Base->SetupAttachment(Root);
	if (Cube.Succeeded())
	{
		Post->SetStaticMesh(Cube.Object);
		Base->SetStaticMesh(Cube.Object);
	}
	Post->SetRelativeLocation(FVector(-3.f, 0.f, 52.5f));
	Post->SetRelativeScale3D(FVector(0.06f, 0.08f, 1.05f));
	Base->SetRelativeLocation(FVector(-3.f, 0.f, 1.5f));
	Base->SetRelativeScale3D(FVector(0.45f, 0.55f, 0.03f));
}

TArray<ATrainerButton*> ATrainerVRConsole::GetButtons() const
{
	TArray<ATrainerButton*> Out;
	for (ATrainerButton* B : Buttons)
	{
		Out.Add(B);
	}
	return Out;
}

void ATrainerVRConsole::BeginPlay()
{
	Super::BeginPlay();

	Post->SetMaterial(0, TrainerStyle::MakeColorMID(this, TrainerStyle::Steel));
	Base->SetMaterial(0, TrainerStyle::MakeColorMID(this, TrainerStyle::Frame));
	Post->SetRelativeLocation(FVector(-3.f, 0.f, StandHeight * 0.5f));
	Post->SetRelativeScale3D(FVector(0.06f, 0.08f, StandHeight / 100.f));

	for (TActorIterator<ATrainerProcedureManager> It(GetWorld()); It; ++It)
	{
		Manager = *It;
		break;
	}
	if (Manager.IsValid())
	{
		Manager->OnChanged.AddDynamic(this, &ATrainerVRConsole::HandleChanged);
		Manager->OnMessage.AddDynamic(this, &ATrainerVRConsole::HandleMessage);
	}

	BuildStand();

	// The checklist clipboard.
	const FTransform T(GetActorRotation(), GetActorLocation() + FVector(0, 0, 160.f));
	HandPanel = GetWorld()->SpawnActorDeferred<ATrainerPanel>(ATrainerPanel::StaticClass(), T, this);
	if (HandPanel)
	{
		HandPanel->Style = ETrainerPanelStyle::Clipboard;
		HandPanel->Width = 62.f;
		HandPanel->Height = 104.f;
		HandPanel->TitleSize = 3.6f;
		HandPanel->BodySize = 2.5f;
		HandPanel->FooterSize = 2.4f;
		HandPanel->Title = TEXT("Checklist");
		HandPanel->Body = TEXT("");
		HandPanel->FinishSpawning(T);
		HandPanel->SetActorEnableCollision(false);
		HandPanel->SetActorScale3D(FVector(HandScale));
	}
	TryAttachHandPanel();
	Refresh();
}

void ATrainerVRConsole::BuildStand()
{
	const FRotator Rot = GetActorRotation();
	auto ToWorld = [this](const FVector& Local) { return GetActorTransform().TransformPosition(Local); };

	const float SignH = 86.f;
	const FVector SignAt = ToWorld(FVector(0.f, 0.f, StandHeight + SignH * 0.5f - 6.f));
	const FTransform ST(Rot, SignAt);
	Sign = GetWorld()->SpawnActorDeferred<ATrainerPanel>(ATrainerPanel::StaticClass(), ST, this);
	if (Sign)
	{
		Sign->Style = ETrainerPanelStyle::Sign;
		Sign->Width = 62.f;
		Sign->Height = SignH;
		Sign->TitleSize = 4.2f;
		Sign->BodySize = 2.4f;
		Sign->Title = TEXT("Fault trainer");
		Sign->Body = TEXT("Touch a button to start a fault. Your checklist is above your left hand.");
		Sign->Footer = TEXT("");
		Sign->FinishSpawning(ST);
		Sign->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	}

	TArray<FString> Labels;
	if (Manager.IsValid())
	{
		for (int32 i = 0; i < Manager->Scenarios.Num(); ++i)
		{
			Labels.Add(FString::Printf(TEXT("%d  %s"), i + 1, *ShortTitle(Manager->Scenarios[i].Title).ToUpper()));
		}
	}
	Labels.Add(TEXT("FREE PLAY"));

	const float Top = StandHeight + SignH - 6.f - 30.f;
	for (int32 i = 0; i < Labels.Num(); ++i)
	{
		const bool bFree = i == Labels.Num() - 1;
		const FTransform BT(Rot, ToWorld(FVector(2.5f, 0.f, Top - i * 9.5f - (bFree ? 2.f : 0.f))));
		ATrainerButton* B = GetWorld()->SpawnActorDeferred<ATrainerButton>(ATrainerButton::StaticClass(), BT, this);
		if (!B)
		{
			continue;
		}
		B->Label = Labels[i];
		B->Size = FVector2D(50.f, 7.5f);
		B->TextSize = 2.5f;
		B->CapColor = bFree ? TrainerStyle::CapGreen : TrainerStyle::CapYellow;
		B->FinishSpawning(BT);
		B->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
		B->OnPressed.AddDynamic(this, &ATrainerVRConsole::HandleButton);
		Buttons.Add(B);
	}
}

void ATrainerVRConsole::TryAttachHandPanel()
{
	if (!HandPanel || AttachMode == TEXT("LeftHand"))
	{
		return;
	}
	APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}
	const bool bHMD = GEngine && GEngine->XRSystem.IsValid() && GEngine->XRSystem->IsHeadTrackingAllowed();
	if (bHMD)
	{
		TArray<UMotionControllerComponent*> MCs;
		Pawn->GetComponents(MCs);
		UMotionControllerComponent* Best = nullptr;
		for (UMotionControllerComponent* MC : MCs)
		{
			if (MC->MotionSource != FName(TEXT("Left")))
			{
				continue;
			}
			if (!Best || MC->GetName().Contains(TEXT("Grip")))
			{
				Best = MC;
			}
		}
		if (Best)
		{
			HandPanel->AttachToComponent(Best, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			HandPanel->SetActorRelativeLocation(HandOffset);
			HandPanel->SetActorRelativeRotation(HandRotation);
			HandPanel->SetActorScale3D(FVector(HandScale));
			AttachMode = TEXT("LeftHand");
			return;
		}
	}
	if (AttachMode == TEXT("Camera"))
	{
		return;
	}
	if (UCameraComponent* Cam = Pawn->FindComponentByClass<UCameraComponent>())
	{
		HandPanel->AttachToComponent(Cam, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		HandPanel->SetActorRelativeLocation(NoHeadsetOffset);
		const FVector ToCam = -NoHeadsetOffset;
		HandPanel->SetActorRelativeRotation(FRotator(0.f, ToCam.Rotation().Yaw, 0.f));
		HandPanel->SetActorScale3D(FVector(HandScale));
		AttachMode = TEXT("Camera");
	}
}

void ATrainerVRConsole::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// The headset and controllers can come up a moment after play starts: keep trying to move the checklist to the hand.
	if (AttachMode != TEXT("LeftHand"))
	{
		AttachRetry -= DeltaSeconds;
		if (AttachRetry <= 0.f)
		{
			AttachRetry = 0.5f;
			TryAttachHandPanel();
		}
	}
	// what the hands have to do changes within a step
	const FString Now = Manager.IsValid() && Manager->GetHandsOn() ? Manager->GetHandsOn()->GetHint() : FString();
	if (Now != LastWorkHint)
	{
		LastWorkHint = Now;
		Refresh();
	}
	if (HandPanel && FeedbackUntil > 0.0 && GetWorld()->GetTimeSeconds() > FeedbackUntil)
	{
		FeedbackUntil = 0.0;
		HandPanel->SetFeedback(FString(), FLinearColor::White);
	}
}

void ATrainerVRConsole::HandleButton(ATrainerButton* Button)
{
	if (!Manager.IsValid())
	{
		return;
	}
	const int32 Index = Buttons.IndexOfByKey(Button);
	if (Index == INDEX_NONE)
	{
		return;
	}
	if (Manager->Scenarios.IsValidIndex(Index))
	{
		Manager->StartScenario(Index);
	}
	else
	{
		Manager->EndScenario();
	}
}

void ATrainerVRConsole::HandleChanged()
{
	Refresh();
}

void ATrainerVRConsole::HandleMessage(const FString& Text, bool bWrongOrder)
{
	if (!HandPanel)
	{
		return;
	}
	FString T;
	FLinearColor C;
	float Age = 0.f;
	if (Manager.IsValid())
	{
		Manager->GetLastMessage(T, C, Age);
	}
	HandPanel->SetFeedback(Text, bWrongOrder ? TrainerStyle::Warn : (C.G > C.R && C.G > 0.5f ? TrainerStyle::Good : TrainerStyle::DimInk));
	FeedbackUntil = GetWorld()->GetTimeSeconds() + 8.0;
}

void ATrainerVRConsole::Refresh()
{
	if (!HandPanel)
	{
		return;
	}
	FString Title, Body, Footer;
	int32 Cur = 0, Total = 0;
	FLinearColor Accent = TrainerStyle::Accent;

	const ATrainerProcedureManager* M = Manager.Get();
	const FTrainerScenario* S = M ? M->GetScenario() : nullptr;
	const ETrainerPhase Phase = M ? M->GetPhase() : ETrainerPhase::Sandbox;

	if (!M || !S || Phase == ETrainerPhase::Sandbox)
	{
		Title = TEXT("Free play");
		Body = TEXT("The line is running.\nTouch a fault button on the yellow stand to practise a repair.");
		Footer = TEXT("Steps show here, above your left hand.");
		Accent = TrainerStyle::Good;
	}
	else if (Phase == ETrainerPhase::FaultRunning)
	{
		Title = ShortTitle(S->Title);
		Body = TEXT("Something is wrong with the line...\nWatch and listen. Wait for it to stop.");
		Footer = TEXT("");
		Accent = TrainerStyle::Warn;
	}
	else if (Phase == ETrainerPhase::Complete)
	{
		Title = TEXT("Fixed");
		Body = FString::Printf(TEXT("%s\n%s\nWrong-order attempts: %d"), *ShortTitle(S->Title), *S->DoneMessage, M->GetWrongOrderCount());
		Footer = TEXT("Touch another fault button, or FREE PLAY.");
		Accent = TrainerStyle::Good;
	}
	else
	{
		Title = ShortTitle(S->Title);
		const int32 Step = M->GetCurrentStep();
		Total = S->Steps.Num();
		Cur = FMath::Min(Step + 1, Total);
		const int32 N = FMath::Max(VisibleSteps, 3);
		int32 First = FMath::Clamp(Step - 1, 0, FMath::Max(0, Total - N));
		TArray<FString> Lines;
		for (int32 i = First; i < FMath::Min(First + N, Total); ++i)
		{
			const TCHAR* Mark = i < Step ? TEXT("[x]") : (i == Step ? TEXT(">>") : TEXT("[ ]"));
			Lines.Add(FString::Printf(TEXT("%s %d. %s"), Mark, i + 1, *S->Steps[i].Text));
		}
		Body = FString::Join(Lines, TEXT("\n"));
		Footer = M->GetHandsOn() ? M->GetHandsOn()->GetHint() : FString();
		if (Footer.IsEmpty() && S->Steps.IsValidIndex(Step))
		{
			Footer = S->Steps[Step].Hint;
		}
		Accent = TrainerStyle::Accent;
	}

	LastTitle = Title;
	LastBody = Body;
	LastFooter = Footer;
	HandPanel->SetContent(Title, Body, Footer);
	HandPanel->SetProgress(Cur, Total);
	HandPanel->SetAccentColor(Accent);
}
