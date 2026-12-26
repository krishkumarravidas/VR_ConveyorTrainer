#include "TrainerHandsOn.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HeadMountedDisplayTypes.h"
#include "IXRTrackingSystem.h"
#include "InputAction.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TrainerAudio.h"
#include "TrainerPanel.h"
#include "TrainerPartActor.h"
#include "TrainerProcedureManager.h"
#include "TrainerStyle.h"
#include "XRHandInteractor.h"
#include "UObject/ConstructorHelpers.h"

namespace HandsOn
{
	const FVector BenchAt(818.f, 163.f, 0.f);  // inside the U, facing the station belt (-Y)
	constexpr float GrabReach = 12.f;          // hand to item (cm)
	constexpr float FitReach = 6.f;            // tool to fastener
	constexpr float PlaceReach = 14.f;         // item to its place
	constexpr float AimReach = 260.f;          // desktop
	constexpr float SpannerTurn = 300.f, ScrewTurn = 360.f;
	constexpr float LooseTravel = 1.4f;        // the fasteners are captive: they back out but stay in the guard
	constexpr float RubLength = 90.f;          // cm of wiping
	const FLinearColor GhostColor(1.f, 0.72f, 0.f);

	const TCHAR* Asset[] = {
		TEXT("SM_PPE_Helmet"), TEXT("SM_PPE_Glasses"), TEXT("SM_PPE_Gloves"), TEXT("SM_Tool_Spanner"), TEXT("SM_Tool_Screwdriver"),
		TEXT("SM_Tool_Cutter"), TEXT("SM_Tool_Brush"), TEXT("SM_Tool_Cloth"), TEXT("SM_Tool_Padlock"), TEXT("SM_Tool_Splice"),
		TEXT("SM_Tool_Clamp"), TEXT("SM_Tool_Clamp") };

	bool IsGear(ETrainerItem I) { return I <= ETrainerItem::Gloves; }
	bool IsTool(ETrainerItem I) { return I >= ETrainerItem::Spanner && I <= ETrainerItem::Cloth; }
	bool IsCarry(ETrainerMove M) { return M == ETrainerMove::CarryOff || M == ETrainerMove::CarryOn || M == ETrainerMove::Scrap; }
	bool IsMouseMove(ETrainerMove M) { return M == ETrainerMove::Loosen || M == ETrainerMove::Tighten || M == ETrainerMove::Rub || M == ETrainerMove::Drag || M == ETrainerMove::Nudge; }

	/** Signed turn (degrees) from A to B about N. Positive = clockwise seen from N's tip. */
	float TurnAbout(const FVector& N, const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(N, FVector::CrossProduct(A, B)), FVector::DotProduct(A, B)));
	}
	float TwistAbout(const FVector& N, const FQuat& From, const FQuat& To)
	{
		FQuat D = To * From.Inverse();
		if (D.W < 0.f) { D = D * -1.f; }
		return FMath::RadiansToDegrees(2.f * FMath::Atan2(FVector::DotProduct(FVector(D.X, D.Y, D.Z), N), D.W));
	}
	FTransform Facing(const FVector& At, const FVector& N)
	{
		return FTransform(FRotationMatrix::MakeFromZX(N, FMath::Abs(N.X) > 0.9f ? FVector::YAxisVector : FVector::XAxisVector).ToQuat(), At);
	}
}
using namespace HandsOn;

ATrainerHandsOn::ATrainerHandsOn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	auto Mesh = [](const TCHAR* Name) -> UStaticMesh*
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> F(*FString::Printf(TEXT("/Game/Trainer/Tools/%s.%s"), Name, Name));
		return F.Object;
	};
	for (const TCHAR* A : Asset)
	{
		ItemMeshes.Add(Mesh(A));
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> RollerMesh(TEXT("/Game/ConveyorKit/Meshes/SM_Roller_CDLR.SM_Roller_CDLR"));
	ItemMeshes.Add(RollerMesh.Object);
	BenchMesh = Mesh(TEXT("SM_Bench"));
	BoltMesh = Mesh(TEXT("SM_Fast_Bolt"));
	ScrewMesh = Mesh(TEXT("SM_Fast_Screw"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	ConeMesh = Cone.Object;
	static ConstructorHelpers::FObjectFinder<UInputAction> GraspL(TEXT("/Game/XRFramework/Input/Actions/Hands/IA_Hand_Grasp_Left.IA_Hand_Grasp_Left"));
	static ConstructorHelpers::FObjectFinder<UInputAction> GraspR(TEXT("/Game/XRFramework/Input/Actions/Hands/IA_Hand_Grasp_Right.IA_Hand_Grasp_Right"));
	GraspActions = { GraspL.Object, GraspR.Object };
}

UStaticMeshComponent* ATrainerHandsOn::NewMesh(UStaticMesh* Mesh, const FTransform& At)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetupAttachment(RootComponent);
	C->RegisterComponent();
	C->SetWorldTransform(At);
	Comps.Add(C);
	return C;
}

void ATrainerHandsOn::Setup(ATrainerProcedureManager* InManager)
{
	Manager = InManager;
	for (TActorIterator<ATrainerAudio> It(GetWorld()); It; ++It)
	{
		Audio = *It;
		break;
	}
	BuildBench();
	BuildJobs();
	GhostMID = TrainerStyle::MakeColorMID(this, GhostColor, true); // lit: the unlit one goes black in the bright hall
	GloveMID = TrainerStyle::MakeColorMID(this, FLinearColor(0.9f, 0.25f, 0.03f), true);
	Ghost = NewMesh(nullptr, FTransform::Identity);
	Ghost->SetVisibility(false);
	Ghost->SetCastShadow(false);
	Pointer = NewMesh(ConeMesh, FTransform::Identity);
	Pointer->SetMaterial(0, GhostMID);
	Pointer->SetVisibility(false);
	Pointer->SetCastShadow(false);
	ResetWork();
}

// ---------------------------------------------------------------- the bench

void ATrainerHandsOn::BuildBench()
{
	NewMesh(BenchMesh, FTransform(BenchAt));
	UBoxComponent* Block = NewObject<UBoxComponent>(this);
	Block->SetupAttachment(RootComponent);
	Block->SetBoxExtent(FVector(65.f, 20.f, 45.f));
	Block->SetCollisionProfileName(TEXT("BlockAll"));
	Block->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Block->RegisterComponent();
	Block->SetWorldLocation(BenchAt + FVector(0.f, 0.f, 45.f));

	struct FRow { ETrainerItem Item; const TCHAR* Name; FVector At; FRotator Rot; const TCHAR* HowTo; };
	// positions relative to the bench; the board is at +Y, the trainee stands at -Y
	const FRow Rows[] = {
		{ ETrainerItem::Helmet, TEXT("Safety helmet"), FVector(-50, 9, 151), FRotator(0, -90, 0),
			TEXT("Protects your head under the frames and guards.\nHold it by the brim, put it on level, and pull the strap snug.") },
		{ ETrainerItem::Glasses, TEXT("Safety glasses"), FVector(-50, 10, 122), FRotator(0, -90, 0),
			TEXT("Keep dust, belt strands and metal chips out of your eyes.\nOpen the arms, slide them over your ears, push them up to your brow.") },
		{ ETrainerItem::Gloves, TEXT("Work gloves"), FVector(-27, 14.5f, 143), FRotator::ZeroRotator,
			TEXT("For sharp edges and hot motors.\nPull them right down over your wrists. Only wear them once the line is locked off: near moving rollers a glove can drag your hand in.") },
		{ ETrainerItem::Spanner, TEXT("13 mm spanner"), FVector(-6, 15.5f, 150), FRotator(-90, 0, 0),
			TEXT("For the hex bolts on the guards.\nFit the ring fully over the bolt head and pull, do not push. Anticlockwise loosens, clockwise tightens.") },
		{ ETrainerItem::Screwdriver, TEXT("Screwdriver"), FVector(9, 15, 133), FRotator::ZeroRotator,
			TEXT("For the small covers.\nSeat the tip in the slot, keep it straight, press and twist. Left loosens, right tightens.") },
		{ ETrainerItem::Cutter, TEXT("Belt cutter"), FVector(24, 15.5f, 150), FRotator(-90, 0, 0),
			TEXT("Cuts the damaged belt ends square.\nCut away from your body, keep your other hand behind the blade. Gloves on.") },
		{ ETrainerItem::Brush, TEXT("Brush"), FVector(40, 15, 150), FRotator(-90, 0, 0),
			TEXT("Clears dust from motor fins and grilles.\nBrush along the fins, away from your face. Glasses on.") },
		{ ETrainerItem::Cloth, TEXT("Cleaning cloth"), FVector(-48, -6, 90), FRotator::ZeroRotator,
			TEXT("For lenses and reflectors.\nWipe gently side to side. No solvent on the lens.") },
		{ ETrainerItem::Padlock, TEXT("Padlock and danger tag"), FVector(-28, -6, 101), FRotator::ZeroRotator,
			TEXT("Your own lock and tag keep the power off while you work.\nPut the shackle through the isolator handle and close it. Only you may take it off.") },
		{ ETrainerItem::Splice, TEXT("New belt splice"), FVector(22, 1, 90.5f), FRotator(0, 90, 0),
			TEXT("Joins the two belt ends.\nLay it square across the belt, over the cut, and press it flat.") },
		{ ETrainerItem::ClampA, TEXT("Belt clamp 1"), FVector(22, -7, 93), FRotator(0, 90, 0),
			TEXT("Stops the belt springing apart when you cut it.\nLay it across the belt beside the splice. One clamp each side.") },
		{ ETrainerItem::ClampB, TEXT("Belt clamp 2"), FVector(22, -15, 93), FRotator(0, 90, 0),
			TEXT("Stops the belt springing apart when you cut it.\nLay it across the belt on the other side of the splice.") },
		{ ETrainerItem::Roller, TEXT("New roller"), FVector(22, 9.5f, 94.2f), FRotator(0, 90, 0),
			TEXT("Replaces the seized one.\nHold it level by both ends, chain sprocket on the chain side, and lower it into its slots.") },
	};
	const FQuat Back = FRotator(0.f, 180.f, 0.f).Quaternion();
	for (const FRow& Row : Rows)
	{
		FItem& I = Items[int32(Row.Item)];
		I.Name = Row.Name;
		I.HowTo = Row.HowTo;
		I.Home = FTransform(Row.Rot, BenchAt + Row.At);
		I.Voice = FName(*FString::Printf(TEXT("VO_Use%02d"), int32(Row.Item) + 1));
		I.Mesh = NewMesh(ItemMeshes[int32(Row.Item)], I.Home);
		switch (Row.Item)
		{
		case ETrainerItem::Spanner:
		case ETrainerItem::Cutter:
		case ETrainerItem::Brush:       I.Grip = FTransform(Back, FVector(13.f, 0.f, 0.f)); break;      // jaw forward of the fist
		case ETrainerItem::Screwdriver: I.Grip = FTransform(FRotationMatrix::MakeFromZX(-FVector::XAxisVector, FVector::ZAxisVector).ToQuat(), FVector(15.f, 0.f, 0.f)); break;
		case ETrainerItem::Cloth:       I.Grip = FTransform(FVector(4.f, 0.f, -4.f)); break;
		default:                        I.Grip = FTransform(FVector(7.f, 0.f, 0.f)); break;
		}
		if (IsGear(Row.Item) || (IsTool(Row.Item) && Row.Item != ETrainerItem::Cloth))
		{
			UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
			T->SetupAttachment(RootComponent);
			T->SetText(FText::FromString(FString(Row.Name).ToUpper()));
			T->SetWorldSize(2.f);
			T->SetHorizontalAlignment(EHTA_Center);
			T->SetTextRenderColor(FColor(20, 20, 20));
			T->RegisterComponent();
			const float Z = Row.Item == ETrainerItem::Glasses ? 112.f : (Row.Item == ETrainerItem::Helmet ? 141.f : 126.f);
			T->SetWorldLocationAndRotation(BenchAt + FVector(Row.At.X, 17.3f, Z - ((Row.Item == ETrainerItem::Screwdriver || Row.Item == ETrainerItem::Brush) ? 3.5f : 0.f)), FRotator(0.f, -90.f, 0.f));
		}
	}

	const FTransform CT(FRotator(0.f, -90.f, 0.f), BenchAt + FVector(0.f, 17.f, 195.f));
	Card = GetWorld()->SpawnActorDeferred<ATrainerPanel>(ATrainerPanel::StaticClass(), CT, this);
	if (Card)
	{
		Card->Width = 118.f;
		Card->Height = 42.f;
		Card->TitleSize = 5.f;
		Card->BodySize = 3.1f;
		Card->FooterSize = 2.6f;
		Card->Title = TEXT("Tool bench");
		Card->Body = TEXT("Safety gear first: helmet and glasses. Gloves once the line is locked off.\nPick anything up and this board shows how to use it.");
		Card->Footer = TEXT("The yellow arrow shows what you need next.");
		Card->FinishSpawning(CT);
		Card->SetActorEnableCollision(false);
	}
}

void ATrainerHandsOn::ShowCard(ETrainerItem Item)
{
	FItem& I = Items[int32(Item)];
	if (Card)
	{
		Card->SetContent(I.Name, I.HowTo, bDesktop ? TEXT("E: use it or put it back.") : TEXT("Let go and it goes back to the bench."));
	}
	if (!I.bExplained)
	{
		I.bExplained = true;
		if (Audio.IsValid())
		{
			Audio->SayAfter(I.Voice);
		}
	}
	Manager->PostNote(FString::Printf(TEXT("%s: %s"), *I.Name, *I.HowTo.Replace(TEXT("\n"), TEXT(" "))));
}

// ---------------------------------------------------------------- the jobs

void ATrainerHandsOn::AddFasteners(FName PartId, bool bScrew, const FVector& Normal, std::initializer_list<FVector> At, float Loose)
{
	const ATrainerPartActor* P = Manager->FindPart(PartId);
	if (!P || !P->Targets.Num())
	{
		return;
	}
	for (const FVector& V : At)
	{
		FFastener F;
		F.Part = PartId;
		F.OnPart = Facing(V, Normal).GetRelativeTransform(P->GetClosedTransform(0));
		F.Loose = Loose;
		F.Mesh = NewMesh(bScrew ? ScrewMesh : BoltMesh, Facing(V, Normal));
		Fasteners.Add(F);
	}
}

void ATrainerHandsOn::BuildJobs()
{
	using M = ETrainerMove;
	using I = ETrainerItem;
	auto Box = [this](FName Id) { const ATrainerPartActor* P = Manager->FindPart(Id); return P ? P->GetClosedBox() : FBox(FVector::ZeroVector, FVector::ZeroVector); };
	auto Mid = [&Box](FName Id) { return FTransform(Box(Id).GetCenter()); };
	// where a removed guard is put down: on the floor beside the line, or on top of the motor
	auto RestAt = [this](FName Id, const FVector& Offset)
	{
		if (ATrainerPartActor* P = Manager->FindPart(Id))
		{
			P->OpenTransforms.Reset();
			for (int32 i = 0; i < P->Targets.Num(); ++i)
			{
				FTransform T = P->GetClosedTransform(i);
				T.AddToTranslation(Offset);
				P->OpenTransforms.Add(T);
			}
		}
	};
	auto Guard = [this, &Mid](const TCHAR* Id, I Tool)
	{
		const FTransform At = Mid(Id);
		AddJob(*FString::Printf(TEXT("Open.%s"), Id), { { M::Loosen, Tool, At }, { M::CarryOff, I::None, At } });
		AddJob(*FString::Printf(TEXT("Close.%s"), Id), { { M::CarryOn, I::None, At }, { M::Tighten, Tool, At } });
	};

	FBox B = Box(TEXT("ChainGuard"));
	AddFasteners(TEXT("ChainGuard"), false, FVector::YAxisVector, { FVector(B.Min.X + 9, B.Max.Y, B.Max.Z - 7), FVector(B.Max.X - 9, B.Max.Y, B.Max.Z - 7), FVector(B.Min.X + 9, B.Max.Y, B.Min.Z + 7), FVector(B.Max.X - 9, B.Max.Y, B.Min.Z + 7) });
	RestAt(TEXT("ChainGuard"), FVector(0, 45, -B.Min.Z));
	Guard(TEXT("ChainGuard"), I::Spanner);

	B = Box(TEXT("MeshPanel2"));
	AddFasteners(TEXT("MeshPanel2"), false, FVector::YAxisVector, { FVector(B.Min.X + 6, B.Max.Y, B.Max.Z - 3), FVector(B.Max.X - 6, B.Max.Y, B.Max.Z - 3), FVector(B.Min.X + 6, B.Max.Y, B.Min.Z + 14), FVector(B.Max.X - 6, B.Max.Y, B.Min.Z + 14) });
	RestAt(TEXT("MeshPanel2"), FVector(0, 28, -B.Min.Z));
	Guard(TEXT("MeshPanel2"), I::Spanner);

	B = Box(TEXT("TailGuard"));
	AddFasteners(TEXT("TailGuard"), false, FVector::YAxisVector, { FVector(B.Min.X + 5, B.Max.Y + 1.5f, B.Min.Z + 4), FVector(B.Max.X - 5, B.Max.Y + 1.5f, B.Min.Z + 4) });
	RestAt(TEXT("TailGuard"), FVector(0, 66, -B.Min.Z));
	Guard(TEXT("TailGuard"), I::Spanner);

	B = Box(TEXT("FanCover"));
	{
		const FVector C(B.Min.X, B.GetCenter().Y, B.GetCenter().Z);
		AddFasteners(TEXT("FanCover"), true, -FVector::XAxisVector, { C + FVector(0, 0, 5.4f), C + FVector(0, 4.7f, -2.7f), C + FVector(0, -4.7f, -2.7f) });
	}
	RestAt(TEXT("FanCover"), FVector(26, 0, 20));
	Guard(TEXT("FanCover"), I::Screwdriver);

	B = Box(TEXT("ZC2"));
	AddFasteners(TEXT("ZC2"), true, FVector::YAxisVector, { FVector(B.Min.X + 1.5f, B.Max.Y, B.GetCenter().Z), FVector(B.Max.X - 1.5f, B.Max.Y, B.GetCenter().Z) });
	RestAt(TEXT("ZC2"), FVector(0, 30, -B.Min.Z));
	Guard(TEXT("ZC2"), I::Screwdriver);

	B = Box(TEXT("TakeUp"));
	AddFasteners(TEXT("TakeUp"), false, -FVector::XAxisVector, { FVector(B.Min.X, B.GetCenter().Y, B.GetCenter().Z) }, 1.f);
	AddJob(TEXT("Fix.TakeUp"), { { M::Tighten, I::Spanner, Mid(TEXT("TakeUp")) } });

	for (const TCHAR* Iso : { TEXT("Isolator1"), TEXT("Isolator2") })
	{
		ATrainerPartActor* P = Manager->FindPart(Iso);
		if (!P)
		{
			continue;
		}
		P->bUseMarkerBoxes = false; // the real padlock hangs there instead
		const FVector H = P->GetClosedTransform(0).GetLocation();
		const FTransform Lock(FRotator(0.f, 180.f, 0.f), H + FVector(0.f, 4.5f, -12.f));
		AddJob(*FString::Printf(TEXT("Off.%s"), Iso), { { M::Drag, I::None, FTransform(H) } });
		AddJob(*FString::Printf(TEXT("On.%s"), Iso), { { M::Drag, I::None, FTransform(H) } });
		AddJob(*FString::Printf(TEXT("Lock.%s"), Iso), { { M::Place, I::Padlock, Lock } });
		AddJob(*FString::Printf(TEXT("Unlock.%s"), Iso), { { M::TakeOff, I::Padlock, Lock } });
	}
	const FTransform Door(FVector(Box(TEXT("CabinetDoor")).Max.X - 4.f, Box(TEXT("CabinetDoor")).Max.Y, 105.f));
	AddJob(TEXT("Open.CabinetDoor"), { { M::Drag, I::None, Door } });
	AddJob(TEXT("Close.CabinetDoor"), { { M::Drag, I::None, Door } });

	B = Box(TEXT("PE2"));
	const FTransform Eye(FVector(B.GetCenter().X, B.GetCenter().Y, B.Max.Z - 3.f));
	AddJob(TEXT("Fix.PE2"), { { M::Nudge, I::None, Eye }, { M::Rub, I::Cloth, Eye } });
	B = Box(TEXT("DriftSwitch"));
	AddJob(TEXT("Reset.DriftSwitch"), { { M::Nudge, I::None, FTransform(FVector(B.GetCenter().X, B.GetCenter().Y, B.Max.Z)) } });

	if (const ATrainerPartActor* P = Manager->FindPart(TEXT("Roller6")))
	{
		AddJob(TEXT("Fix.Roller6"), { { M::Scrap, I::None, P->GetClosedTransform(0) }, { M::Place, I::Roller, P->GetClosedTransform(0) } });
	}
	if (ATrainerPartActor* P = Manager->FindPart(TEXT("Splice")))
	{
		P->bUseMarkerBoxes = false;
		const FVector C(Box(TEXT("Splice")).GetCenter().X, 0.f, Box(TEXT("Splice")).Max.Z);
		const FTransform A(C + FVector(-14.f, 0, 2.f)), D(C + FVector(14.f, 0, 2.f));
		AddJob(TEXT("Clamp.Splice"), { { M::Place, I::ClampA, A }, { M::Place, I::ClampB, D } });
		AddJob(TEXT("Fix.Splice"), { { M::Rub, I::Cutter, FTransform(C + FVector(0, 12.f, 0.2f)) }, { M::Place, I::Splice, FTransform(C + FVector(0, 0, 0.3f)) } });
		AddJob(TEXT("Unclamp.Splice"), { { M::TakeOff, I::ClampB, D }, { M::TakeOff, I::ClampA, A } });
	}
	B = Box(TEXT("FanCover"));
	AddJob(TEXT("Fix.Motor"), { { M::Rub, I::Brush, FTransform(FRotator::ZeroRotator, FVector(B.Max.X + 5.f, B.GetCenter().Y, B.Max.Z + 1.f)) } });

	for (const TCHAR* Id : { TEXT("ZC2"), TEXT("PE2"), TEXT("Roller6"), TEXT("DriftSwitch"), TEXT("Splice"), TEXT("Motor") })
	{
		AddJob(*FString::Printf(TEXT("Inspect.%s"), Id), { { M::Look, I::None, Mid(Id) } });
	}
}

void ATrainerHandsOn::ResetWork()
{
	for (int32 h = 0; h < 2; ++h)
	{
		Hands[h].Held = ETrainerItem::None;
		Hands[h].Part.Reset();
		Hands[h].Fastener = INDEX_NONE;
	}
	for (FItem& I : Items)
	{
		I.State = EItemState::Home;
	}
	for (FFastener& F : Fasteners)
	{
		F.Loose = F.Part == TEXT("TakeUp") ? 1.f : 0.f;
	}
	if (ATrainerPartActor* P = Manager.IsValid() ? Manager->FindPart(TEXT("Roller6")) : nullptr)
	{
		P->Targets[0]->SetActorHiddenInGame(false);
	}
	WorkAction = NAME_None;
	WorkMove = 0;
	WorkProgress = LookFor = 0.f;
	bMouseWork = false;
	MousePart.Reset();
}

// ---------------------------------------------------------------- where the work stands

ATrainerPartActor* ATrainerHandsOn::CurrentPart() const
{
	const FTrainerScenario* S = Manager->GetPhase() == ETrainerPhase::Procedure ? Manager->GetScenario() : nullptr;
	if (!S || !S->Steps.IsValidIndex(Manager->GetCurrentStep()) || !S->Steps[Manager->GetCurrentStep()].Actions.Num())
	{
		return nullptr;
	}
	const FName A = S->Steps[Manager->GetCurrentStep()].Actions[0];
	FString Verb, Id;
	if (!Jobs.Contains(A) || !A.ToString().Split(TEXT("."), &Verb, &Id))
	{
		return nullptr;
	}
	ATrainerPartActor* P = Manager->FindPart(FName(*Id));
	return P && P->GetNextAction() == A ? P : nullptr;
}

const ATrainerHandsOn::FMove* ATrainerHandsOn::CurrentMove(const ATrainerPartActor* Part) const
{
	const TArray<FMove>* J = Part ? Jobs.Find(Part->GetNextAction()) : nullptr;
	if (!J)
	{
		return nullptr;
	}
	const int32 i = Part->GetNextAction() == WorkAction ? WorkMove : 0;
	return J->IsValidIndex(i) ? &(*J)[i] : nullptr;
}

bool ATrainerHandsOn::NeedsHands(const ATrainerPartActor* Part) const
{
	const FMove* M = CurrentMove(Part);
	return M && (M->Type != ETrainerMove::Look || Manager->GetPhase() == ETrainerPhase::Procedure);
}

bool ATrainerHandsOn::MissingGear(FString& Names) const
{
	const FTrainerScenario* S = Manager->GetPhase() == ETrainerPhase::Procedure ? Manager->GetScenario() : nullptr;
	Names.Reset();
	for (int32 i = 0; S && i < Manager->GetCurrentStep(); ++i)
	{
		const FName A = S->Steps[i].Actions.Num() ? S->Steps[i].Actions[0] : NAME_None;
		auto Need = [&](ETrainerItem I) { if (!IsWorn(I)) { Names += (Names.IsEmpty() ? TEXT("") : TEXT(" and ")) + Items[int32(I)].Name.ToLower(); } };
		if (A == TEXT("Wear.Head")) { Need(ETrainerItem::Helmet); Need(ETrainerItem::Glasses); }
		if (A == TEXT("Wear.Gloves")) { Need(ETrainerItem::Gloves); }
	}
	return !Names.IsEmpty();
}

/** May this part be worked on now? With bTell, a wrong attempt is reported (and counted) like any wrong-order action. */
bool ATrainerHandsOn::Allowed(ATrainerPartActor* Part, bool bTell)
{
	const bool bOk = Manager->IsExpected(Part->GetNextAction());
	FString Missing;
	const bool bGear = bOk && MissingGear(Missing);
	if (bOk && !bGear)
	{
		return true;
	}
	if (bTell && GetWorld()->GetTimeSeconds() > NextTell)
	{
		NextTell = GetWorld()->GetTimeSeconds() + 2.5;
		if (bGear)
		{
			Manager->PostNote(FString::Printf(TEXT("Put your %s back on first."), *Missing));
		}
		else
		{
			Manager->TryPartAction(Part);
		}
	}
	return false;
}

void ATrainerHandsOn::Explain(ATrainerPartActor* Part)
{
	if (!bDesktop && (Hands[0].bGrab || Hands[1].bGrab))
	{
		return; // a hand at work brushes past things
	}
	if (!Allowed(Part, true))
	{
		return;
	}
	if (Part == CurrentPart() && !Hint.IsEmpty())
	{
		Manager->PostNote(Hint);
		return;
	}
	const FMove* M = CurrentMove(Part);
	if (M && M->Item != ETrainerItem::None)
	{
		Manager->PostNote(FString::Printf(TEXT("%s: you need the %s from the tool bench."), *Part->DisplayName, *Items[int32(M->Item)].Name.ToLower()));
	}
	else
	{
		Manager->PostNote(FString::Printf(TEXT("%s: do it with your hands."), *Part->DisplayName));
	}
}

void ATrainerHandsOn::Advance(ATrainerPartActor* Part)
{
	const FName Action = Part->GetNextAction();
	if (Action != WorkAction)
	{
		WorkAction = Action;
		WorkMove = 0;
	}
	++WorkMove;
	WorkProgress = 0.f;
	const TArray<FMove>* J = Jobs.Find(Action);
	if (J && WorkMove >= J->Num())
	{
		WorkAction = NAME_None;
		WorkMove = 0;
		Manager->TryPartAction(Part);
		if (Part->Targets.Num())
		{
			Part->Targets[0]->SetActorHiddenInGame(false);
		}
		Part->EndManual();
	}
}

FTransform ATrainerHandsOn::FastenerWorld(const FFastener& F) const
{
	const ATrainerPartActor* P = Manager->FindPart(F.Part);
	return P && P->Targets.Num() ? F.OnPart * P->Targets[0]->GetActorTransform() : F.OnPart;
}

int32 ATrainerHandsOn::CountFasteners(FName Part, bool bDone, bool bLoosen) const
{
	int32 N = 0;
	for (const FFastener& F : Fasteners)
	{
		N += F.Part == Part && (!bDone || F.Loose == (bLoosen ? 1.f : 0.f)) ? 1 : 0;
	}
	return N;
}

int32 ATrainerHandsOn::FindFastener(const ATrainerPartActor* Part, bool bLoosen, const FVector& Near, float MaxDist, const FVector* RayDir) const
{
	int32 Best = INDEX_NONE;
	float BestD = MaxDist;
	for (int32 i = 0; i < Fasteners.Num(); ++i)
	{
		if (Fasteners[i].Part != Part->PartId || Fasteners[i].Loose == (bLoosen ? 1.f : 0.f))
		{
			continue;
		}
		const FVector P = FastenerWorld(Fasteners[i]).GetLocation();
		const float D = RayDir ? RayDistance(Near, *RayDir, P) : FVector::Dist(Near, P);
		if (D < BestD)
		{
			BestD = D;
			Best = i;
		}
	}
	return Best;
}

FVector ATrainerHandsOn::MovePoint(const ATrainerPartActor* Part, const FMove& M) const
{
	if (M.Type == ETrainerMove::Loosen || M.Type == ETrainerMove::Tighten)
	{
		const int32 F = FindFastener(Part, M.Type == ETrainerMove::Loosen, M.At.GetLocation(), 1.e6f);
		return F != INDEX_NONE ? FastenerWorld(Fasteners[F]).GetLocation() : M.At.GetLocation();
	}
	if (M.Type == ETrainerMove::Drag && Part->PartId == TEXT("CabinetDoor") && Part->Targets.Num())
	{
		return Part->Targets[0]->GetActorTransform().TransformPosition(Part->GetClosedTransform(0).InverseTransformPosition(M.At.GetLocation()));
	}
	return M.At.GetLocation();
}

// ---------------------------------------------------------------- items

void ATrainerHandsOn::PickUp(int32 h, ETrainerItem Item)
{
	FHandState& H = Hands[h];
	if (H.Held != ETrainerItem::None)
	{
		PutBack(H.Held);
	}
	for (FHandState& Other : Hands)
	{
		if (Other.Held == Item) { Other.Held = ETrainerItem::None; Other.Fastener = INDEX_NONE; }
	}
	H.Held = Item;
	H.Fastener = INDEX_NONE;
	Items[int32(Item)].State = EItemState::Held;
	Click(Items[int32(Item)].Mesh->GetComponentLocation(), 0.5f);
	ShowCard(Item);
}

void ATrainerHandsOn::PutBack(ETrainerItem Item)
{
	Items[int32(Item)].State = EItemState::Home;
	for (FHandState& H : Hands)
	{
		if (H.Held == Item) { H.Held = ETrainerItem::None; H.Fastener = INDEX_NONE; }
	}
}

void ATrainerHandsOn::Wear(int32 h)
{
	const ETrainerItem I = Hands[h].Held;
	PutBack(I);
	Items[int32(I)].State = EItemState::Worn;
	Click(Hands[h].T.GetLocation(), 0.6f);
	Manager->PostNote(FString::Printf(TEXT("%s on. %s"), *Items[int32(I)].Name, *GetSafetyGearText()));
}

FString ATrainerHandsOn::GetSafetyGearText() const
{
	return FString::Printf(TEXT("Helmet %s  Glasses %s  Gloves %s"), IsWorn(ETrainerItem::Helmet) ? TEXT("ON") : TEXT("off"),
		IsWorn(ETrainerItem::Glasses) ? TEXT("ON") : TEXT("off"), IsWorn(ETrainerItem::Gloves) ? TEXT("ON") : TEXT("off"));
}

FVector ATrainerHandsOn::GetItemLocation(ETrainerItem Item) const
{
	return Item < ETrainerItem::None ? Items[int32(Item)].Mesh->Bounds.Origin : FVector::ZeroVector;
}

void ATrainerHandsOn::Click(const FVector& At, float Volume)
{
	if (Audio.IsValid())
	{
		Audio->PlayClick(At, Volume);
	}
}

// ---------------------------------------------------------------- hands

void ATrainerHandsOn::SimHand(int32 Hand, FVector Location, FRotator Rotation, bool bGrab)
{
	bSim = true;
	FHandState& H = Hands[Hand & 1];
	H.bTracked = true;
	H.T = FTransform(Rotation, Location);
	H.bGrab = bGrab;
}

void ATrainerHandsOn::SimMouse(bool bHold, float DeltaX)
{
	bSimMouse = bHold;
	SimMouseDX = DeltaX;
}

void ATrainerHandsOn::ReadHands(float Dt)
{
	if (bSim)
	{
		bDesktop = false;
		return;
	}
	IXRTrackingSystem* XR = GEngine && GEngine->XRSystem.IsValid() ? GEngine->XRSystem.Get() : nullptr;
	bDesktop = !(XR && XR->IsHeadTrackingAllowed());
	if (bDesktop)
	{
		return;
	}
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const UEnhancedPlayerInput* Input = PC ? Cast<UEnhancedPlayerInput>(PC->PlayerInput) : nullptr;
	for (int32 h = 0; h < 2; ++h)
	{
		FHandState& H = Hands[h];
		const EControllerHand Side = h == 0 ? EControllerHand::Left : EControllerHand::Right;
		bool bWant = false;
		H.bTracked = false;

		FXRHandTrackingState HS;
		XR->GetHandTrackingState(this, EXRSpaceType::UnrealWorldSpace, Side, HS);
		if (HS.bValid && HS.TrackingStatus != ETrackingStatus::NotTracked && HS.HandKeyLocations.Num() >= EHandKeypointCount)
		{
			auto K = [&HS](EHandKeypoint P) { return HS.HandKeyLocations[int32(P)]; };
			// grip frame: X from the wrist to the middle knuckle, Z out of the back of the hand
			const FVector Fwd = (K(EHandKeypoint::MiddleProximal) - K(EHandKeypoint::Wrist)).GetSafeNormal();
			FVector Across = (K(EHandKeypoint::LittleProximal) - K(EHandKeypoint::IndexProximal)).GetSafeNormal();
			if (h == 0) { Across = -Across; }
			H.T = FTransform(FRotationMatrix::MakeFromXY(Fwd, Across).ToQuat(), (K(EHandKeypoint::Palm) + K(EHandKeypoint::IndexProximal)) * 0.5f);
			H.bTracked = true;
			const float Pinch = FVector::Dist(K(EHandKeypoint::ThumbTip), K(EHandKeypoint::IndexTip));
			const float Fist = (FVector::Dist(K(EHandKeypoint::MiddleTip), K(EHandKeypoint::Palm)) + FVector::Dist(K(EHandKeypoint::RingTip), K(EHandKeypoint::Palm))) * 0.5f;
			bWant = H.bGrab ? (Pinch < 5.f || Fist < 8.f) : (Pinch < 2.3f || Fist < 5.5f);
		}
		else
		{
			FXRMotionControllerState CS;
			XR->GetMotionControllerState(this, EXRSpaceType::UnrealWorldSpace, Side, EXRControllerPoseType::Grip, CS);
			if (CS.bValid && CS.TrackingStatus != ETrackingStatus::NotTracked)
			{
				H.T = FTransform(CS.ControllerRotation, CS.ControllerLocation);
				H.bTracked = true;
				const float Squeeze = Input && GraspActions[h] ? Input->GetActionValue(GraspActions[h]).Get<float>() : 0.f;
				bWant = Squeeze > (H.bGrab ? 0.3f : 0.6f);
			}
		}
		// tracking flickers while a hand turns: only an open hand that stays open lets go
		H.OpenFor = bWant ? 0.f : H.OpenFor + Dt;
		H.bGrab = bWant || (H.bGrab && H.OpenFor < 0.3f);
	}
}

void ATrainerHandsOn::GrabSomething(int32 h)
{
	FHandState& H = Hands[h];
	const FVector At = H.T.GetLocation();

	// an item on the bench, or gear being taken off its hook again
	ETrainerItem Best = ETrainerItem::None;
	float BestD = GrabReach;
	for (int32 i = 0; i < int32(ETrainerItem::None); ++i)
	{
		const FItem& I = Items[i];
		if (I.State != EItemState::Home && I.State != EItemState::Worn)
		{
			continue;
		}
		const FBox B = I.Mesh->GetStaticMesh() ? I.Mesh->GetStaticMesh()->GetBoundingBox().TransformBy(I.Home) : FBox(I.Home.GetLocation(), I.Home.GetLocation());
		const float D = FMath::Sqrt(B.ComputeSquaredDistanceToPoint(At)) + 0.05f * FVector::Dist(B.GetCenter(), At);
		if (D < BestD)
		{
			BestD = D;
			Best = ETrainerItem(i);
		}
	}
	if (Best != ETrainerItem::None)
	{
		PickUp(h, Best);
		return;
	}

	// something on the machine: nearest part whose current movement is done with a bare hand
	ATrainerPartActor* Near = nullptr;
	float NearD = 14.f;
	for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
	{
		const FMove* M = CurrentMove(*It);
		if (!M || M->Type == ETrainerMove::Look || M->Type == ETrainerMove::Place || (M->Item != ETrainerItem::None && M->Type != ETrainerMove::TakeOff))
		{
			continue;
		}
		float D;
		if (M->Type == ETrainerMove::TakeOff) { D = FMath::Max(0.f, FVector::Dist(At, M->At.GetLocation()) - (M->Item == ETrainerItem::Padlock ? 0.f : 30.f)); }
		else { D = FMath::Sqrt(It->GetZoneBox().ComputeSquaredDistanceToPoint(At)); }
		// the step in hand wins over a neighbour
		if (*It == CurrentPart()) { D -= 4.f; }
		if (D < NearD)
		{
			NearD = D;
			Near = *It;
		}
	}
	if (!Near || !Allowed(Near, true))
	{
		return;
	}
	const FMove M = *CurrentMove(Near);
	if (M.Type == ETrainerMove::TakeOff)
	{
		PickUp(h, M.Item);
		Advance(Near);
		return;
	}
	H.Part = Near;
	H.Start = H.T;
	H.Rel = Near->Targets[0]->GetActorTransform().GetRelativeTransform(H.T);
	H.GrabLocal = Near->Targets[0]->GetActorTransform().InverseTransformPosition(At);
}

void ATrainerHandsOn::LetGo(int32 h)
{
	FHandState& H = Hands[h];
	if (H.Held != ETrainerItem::None)
	{
		PutBack(H.Held);
	}
	if (ATrainerPartActor* P = H.Part.Get())
	{
		H.Part.Reset();
		const FMove* M = CurrentMove(P);
		const float Moved = FVector::Dist(P->Targets[0]->GetActorLocation(), P->GetClosedTransform(0).GetLocation());
		if (M && (M->Type == ETrainerMove::CarryOff || M->Type == ETrainerMove::Scrap) && Moved > 18.f)
		{
			if (M->Type == ETrainerMove::Scrap)
			{
				P->Targets[0]->SetActorHiddenInGame(true);
				Manager->PostNote(TEXT("Old roller scrapped. Fit the new one from the bench."));
			}
			Click(P->Targets[0]->GetActorLocation(), 1.f);
			Advance(P);
		}
		else
		{
			P->EndManual(); // back to where it was
		}
	}
}

void ATrainerHandsOn::TurnFastener(FHandState& H, ATrainerPartActor* Part, float Degrees)
{
	FFastener& F = Fasteners[H.Fastener];
	const FMove* M = CurrentMove(Part);
	const bool bLoosen = M->Type == ETrainerMove::Loosen;
	const float Useful = bLoosen ? -Degrees : Degrees;
	if (Useful <= 0.f)
	{
		return; // the tool ratchets back
	}
	F.Angle += Degrees;
	const float Full = M->Item == ETrainerItem::Spanner ? SpannerTurn : ScrewTurn;
	F.Loose = FMath::Clamp(F.Loose + (bLoosen ? 1.f : -1.f) * Useful / Full, 0.f, 1.f);
	H.Clicked += Useful;
	const FVector At = FastenerWorld(F).GetLocation();
	if (H.Clicked > 40.f)
	{
		H.Clicked = 0.f;
		Click(At, 0.35f);
	}
	if (F.Loose == (bLoosen ? 1.f : 0.f))
	{
		H.Fastener = INDEX_NONE;
		Click(At, 0.9f);
		if (CountFasteners(Part->PartId, true, bLoosen) == CountFasteners(Part->PartId, false, bLoosen))
		{
			Advance(Part);
		}
	}
}

void ATrainerHandsOn::AddRub(ATrainerPartActor* Part, float Amount, const FVector& At)
{
	if (WorkAction != Part->GetNextAction())
	{
		WorkAction = Part->GetNextAction();
		WorkMove = 0;
		WorkProgress = 0.f;
	}
	const float Before = WorkProgress;
	WorkProgress += Amount / RubLength;
	if (FMath::FloorToInt(Before * 6.f) != FMath::FloorToInt(WorkProgress * 6.f))
	{
		Click(At, 0.25f);
	}
	if (WorkProgress >= 1.f)
	{
		Advance(Part);
	}
}

void ATrainerHandsOn::UpdateHand(int32 h, float Dt)
{
	FHandState& H = Hands[h];
	const bool bGrabbed = H.bGrab && !H.bWasGrab;
	const bool bReleased = !H.bGrab && H.bWasGrab;
	H.bWasGrab = H.bGrab;
	if (!H.bTracked)
	{
		return;
	}
	if (bGrabbed) { GrabSomething(h); }
	if (bReleased) { LetGo(h); }

	// ---- an item in the hand
	if (H.Held != ETrainerItem::None)
	{
		const FVector Tip = (Items[int32(H.Held)].Grip * H.T).GetLocation();
		if (IsGear(H.Held))
		{
			const APlayerController* PC = GetWorld()->GetFirstPlayerController();
			const FVector Head = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
			const FHandState& Other = Hands[1 - h];
			const bool bOn = H.Held == ETrainerItem::Gloves ? (Other.bTracked && FVector::Dist(Tip, Other.T.GetLocation()) < 12.f)
				: FVector::Dist(Tip, Head) < (H.Held == ETrainerItem::Helmet ? 27.f : 20.f);
			if (bOn) { Wear(h); }
			return;
		}
		for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
		{
			ATrainerPartActor* P = *It;
			const FMove* M = CurrentMove(P);
			if (!M || M->Item != H.Held)
			{
				continue;
			}
			if (M->Type == ETrainerMove::Place)
			{
				if (FVector::Dist(Tip, M->At.GetLocation()) < PlaceReach && Allowed(P, true))
				{
					const ETrainerItem Item = H.Held;
					const FTransform At = M->At;
					PutBack(Item);
					Items[int32(Item)].State = EItemState::Placed;
					Items[int32(Item)].Mesh->SetWorldTransform(At);
					Click(At.GetLocation(), 1.f);
					Advance(P);
					if (Item == ETrainerItem::Roller || Item == ETrainerItem::Splice) { PutBack(Item); } // the line's own piece shows again
					return;
				}
			}
			else if (M->Type == ETrainerMove::Rub)
			{
				if (FVector::Dist(Tip, M->At.GetLocation()) < 14.f && Allowed(P, true))
				{
					const float Moved = FVector::Dist(Tip, H.LastTip);
					H.LastTip = Tip;
					if (Moved < 15.f) { AddRub(P, Moved, Tip); }
					return;
				}
			}
			else if (M->Type == ETrainerMove::Loosen || M->Type == ETrainerMove::Tighten)
			{
				const bool bSpanner = H.Held == ETrainerItem::Spanner;
				if (H.Fastener == INDEX_NONE)
				{
					const int32 F = FindFastener(P, M->Type == ETrainerMove::Loosen, Tip, FitReach);
					if (F == INDEX_NONE || !Allowed(P, true))
					{
						continue;
					}
					H.Fastener = F;
					H.LastRot = H.T.GetRotation();
					H.LastAngle = MAX_flt;
					H.Clicked = 0.f;
					Click(Tip, 0.5f);
				}
				if (Fasteners[H.Fastener].Part != P->PartId)
				{
					continue;
				}
				const FTransform F = FastenerWorld(Fasteners[H.Fastener]);
				const FVector N = F.GetUnitAxis(EAxis::Z);
				const FVector Arm = H.T.GetLocation() - F.GetLocation();
				if (Arm.Size() > 32.f)
				{
					H.Fastener = INDEX_NONE; // pulled off
					return;
				}
				float D = 0.f;
				if (bSpanner)
				{
					const FVector Flat = FVector::VectorPlaneProject(Arm, N);
					const FTransform Zero = F;
					const float A = TurnAbout(N, Zero.GetUnitAxis(EAxis::X), Flat);
					D = H.LastAngle == MAX_flt || Flat.Size() < 3.f ? 0.f : FRotator::NormalizeAxis(A - H.LastAngle);
					H.LastAngle = A;
				}
				else
				{
					D = TwistAbout(N, H.LastRot, H.T.GetRotation());
					H.LastRot = H.T.GetRotation();
				}
				if (FMath::Abs(D) < 60.f) { TurnFastener(H, P, D); }
				return;
			}
		}
		H.LastTip = Tip;
		return;
	}

	// ---- part of the machine in the hand
	ATrainerPartActor* P = H.Part.Get();
	const FMove* M = CurrentMove(P);
	if (!P || !M)
	{
		H.Part.Reset();
		return;
	}
	if (IsCarry(M->Type))
	{
		const FTransform T = H.Rel * H.T;
		P->SetCarried(T);
		if (M->Type == ETrainerMove::CarryOn && FVector::Dist(T.GetLocation(), P->GetClosedTransform(0).GetLocation()) < 10.f)
		{
			H.Part.Reset();
			P->SetPreview(0.f);
			Click(P->GetActorLocation(), 1.f);
			Advance(P);
		}
		return;
	}
	const FVector Hand = H.T.GetLocation();
	if (M->Type == ETrainerMove::Nudge)
	{
		if (FVector::Dist(Hand, H.Start.GetLocation()) > 5.f || H.T.GetRotation().AngularDistance(H.Start.GetRotation()) > FMath::DegreesToRadians(20.f))
		{
			H.Part.Reset();
			Click(Hand, 0.8f);
			Advance(P);
		}
		return;
	}
	if (M->Type == ETrainerMove::Drag)
	{
		// how far along its swing is the handle: nearest point of the arc to the hand, or the turn of the wrist
		const bool bOpening = !P->IsOpen();
		float Best = 0.f, BestD = 1.e9f;
		for (int32 k = 0; k <= 20; ++k)
		{
			const float A = k / 20.f;
			const float D = FVector::Dist(P->GetPoseAt(0, bOpening ? A : 1.f - A).TransformPosition(H.GrabLocal), Hand);
			if (D < BestD - 0.01f) { BestD = D; Best = A; }
		}
		if (P->PartId != TEXT("CabinetDoor"))
		{
			FVector Axis; float Angle;
			(P->GetPoseAt(0, 1.f).GetRotation() * P->GetPoseAt(0, 0.f).GetRotation().Inverse()).ToAxisAndAngle(Axis, Angle);
			const float Twist = TwistAbout(Axis, H.Start.GetRotation(), H.T.GetRotation()) * (bOpening ? 1.f : -1.f);
			Best = FMath::Max(Best, FMath::Clamp(Twist / 70.f, 0.f, 1.f));
		}
		P->SetPreview(bOpening ? Best : 1.f - Best);
		if (Best >= 0.9f)
		{
			H.Part.Reset();
			Advance(P);
		}
	}
}

// ---------------------------------------------------------------- desktop

void ATrainerHandsOn::Ray(FVector& Eye, FVector& Dir) const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
	Eye = Cam ? Cam->GetCameraLocation() : FVector::ZeroVector;
	Dir = Cam ? Cam->GetCameraRotation().Vector() : FVector::ForwardVector;
}

float ATrainerHandsOn::RayDistance(const FVector& Eye, const FVector& Dir, const FVector& P)
{
	const float Along = FVector::DotProduct(P - Eye, Dir);
	return Along < 0.f || Along > AimReach ? 1.e6f : FVector::Dist(P, Eye + Dir * Along);
}

ETrainerItem ATrainerHandsOn::AimedItem() const
{
	FVector Eye, Dir;
	Ray(Eye, Dir);
	ETrainerItem Best = ETrainerItem::None;
	float BestD = 9.f;
	for (int32 i = 0; i < int32(ETrainerItem::None); ++i)
	{
		if (Items[i].State == EItemState::Held || Items[i].State == EItemState::Placed || !Items[i].Mesh->GetStaticMesh())
		{
			continue;
		}
		const FBox B = Items[i].Mesh->GetStaticMesh()->GetBoundingBox().TransformBy(Items[i].Home);
		// long things on the table can be picked anywhere along their length
		const FVector E = B.GetExtent();
		const FVector C = B.GetCenter();
		float D = RayDistance(Eye, Dir, C);
		for (const float s : { -0.8f, -0.4f, 0.4f, 0.8f })
		{
			D = FMath::Min(D, RayDistance(Eye, Dir, C + FVector(E.X * s, 0.f, 0.f)));
			D = FMath::Min(D, RayDistance(Eye, Dir, C + FVector(0.f, 0.f, E.Z * s)));
		}
		if (D < BestD)
		{
			BestD = D;
			Best = ETrainerItem(i);
		}
	}
	return Best;
}

bool ATrainerHandsOn::DesktopUse(AActor* Focus)
{
	if (!Manager.IsValid() || !bDesktop)
	{
		return false;
	}
	FHandState& H = Hands[1];
	FVector Eye, Dir;
	Ray(Eye, Dir);

	// carrying a guard: put it down, or fit it
	if (ATrainerPartActor* P = H.Part.Get())
	{
		const FMove* M = CurrentMove(P);
		if (M && M->Type == ETrainerMove::CarryOn)
		{
			if (RayDistance(Eye, Dir, P->GetClosedBox().GetCenter()) < 40.f)
			{
				H.Part.Reset();
				P->SetPreview(0.f);
				Click(P->GetClosedBox().GetCenter(), 1.f);
				Advance(P);
			}
			else
			{
				Manager->PostNote(TEXT("Aim at where it came from, then press E to fit it."));
			}
			return true;
		}
		LetGo(1);
		return true;
	}

	ATrainerPartActor* Part = Cast<ATrainerPartActor>(Focus);
	if (ATrainerPartActor* Now = CurrentPart())
	{
		// a small cover can sit behind the touch zone of its neighbour: the step in hand wins
		const FMove* M = CurrentMove(Now);
		if (M && IsCarry(M->Type) && FMath::LineBoxIntersection(Now->GetZoneBox(), Eye, Eye + Dir * AimReach, Dir * AimReach))
		{
			Part = Now;
		}
	}
	// something fitted earlier (padlock, clamp) that can come off again; the step in hand wins over a neighbour
	ATrainerPartActor* Fitted = nullptr;
	for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
	{
		const FMove* M = CurrentMove(*It);
		if (M && M->Type == ETrainerMove::TakeOff && RayDistance(Eye, Dir, M->At.GetLocation()) < 18.f && (*It == CurrentPart() || !Part || Part != CurrentPart()))
		{
			Fitted = *It;
			break;
		}
	}
	if (H.Held != ETrainerItem::None)
	{
		if (IsGear(H.Held))
		{
			Wear(1);
			return true;
		}
		for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
		{
			const FMove* M = CurrentMove(*It);
			if (M && M->Type == ETrainerMove::Place && M->Item == H.Held && RayDistance(Eye, Dir, M->At.GetLocation()) < 22.f)
			{
				if (Allowed(*It, true))
				{
					H.T = Items[int32(H.Held)].Grip.Inverse() * M->At; // hand the item over exactly there
					H.bTracked = true;
					UpdateHand(1, 0.f);
				}
				return true;
			}
		}
		if (Fitted && !IsGear(H.Held) && Fitted == CurrentPart())
		{
			PutBack(H.Held);
			PickUp(1, CurrentMove(Fitted)->Item);
			Advance(Fitted);
			return true;
		}
		if (Part && !NeedsHands(Part))
		{
			return false; // a real button: press it with the free hand
		}
		const ETrainerItem Aim = AimedItem();
		if (Aim != ETrainerItem::None)
		{
			PickUp(1, Aim);
			return true;
		}
		const FMove* M = CurrentMove(Part);
		if (M && M->Item == H.Held)
		{
			Explain(Part);
			return true;
		}
		if (!M || M->Item != ETrainerItem::None)
		{
			PutBack(H.Held);
			Manager->PostNote(TEXT("Put back on the bench."));
			return true;
		}
		PutBack(H.Held); // the next thing needs a free hand
	}

	const ETrainerItem Aim = AimedItem();
	if (Aim != ETrainerItem::None)
	{
		PickUp(1, Aim);
		return true;
	}
	if (Fitted)
	{
		if (Allowed(Fitted, true))
		{
			PickUp(1, CurrentMove(Fitted)->Item);
			Advance(Fitted);
		}
		return true;
	}
	const FMove* M = CurrentMove(Part);
	if (!M || !NeedsHands(Part))
	{
		return false;
	}
	if (IsCarry(M->Type))
	{
		if (Allowed(Part, true))
		{
			H.Part = Part;
			Click(Part->GetActorLocation(), 0.6f);
		}
		return true;
	}
	Explain(Part);
	return true;
}

void ATrainerHandsOn::UpdateDesktop(float Dt)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	FHandState& H = Hands[1];
	const FTransform Cam(PC->PlayerCameraManager->GetCameraRotation(), PC->PlayerCameraManager->GetCameraLocation());
	H.bTracked = true;
	H.T = FTransform(FVector(42.f, 17.f, -15.f)) * Cam;

	if (ATrainerPartActor* P = H.Part.Get())
	{
		// carried in front of the chest, the way round it is mounted
		FTransform T = P->GetClosedTransform(0);
		const FVector Centre = P->GetClosedBox().GetCenter();
		const FVector Flat = FRotator(0.f, Cam.Rotator().Yaw, 0.f).Vector();
		T.AddToTranslation(Cam.GetLocation() + Flat * 95.f - FVector(0, 0, 55.f) - Centre);
		P->SetCarried(T);
	}

	float DX = 0.f, DY = 0.f;
	PC->GetInputMouseDelta(DX, DY);
	bool bHold = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	if (bSimMouse) { bHold = true; DX = SimMouseDX; DY = 0.f; }

	FVector Eye, Dir;
	Ray(Eye, Dir);
	if (bHold && !bMouseWas)
	{
		// what is the mouse button going to work on?
		ATrainerPartActor* Best = nullptr;
		float BestD = 16.f;
		int32 BestFastener = INDEX_NONE;
		for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
		{
			const FMove* M = CurrentMove(*It);
			if (!M || !IsMouseMove(M->Type) || (M->Item != ETrainerItem::None && M->Item != H.Held))
			{
				continue;
			}
			int32 F = INDEX_NONE;
			float D;
			if (M->Type == ETrainerMove::Loosen || M->Type == ETrainerMove::Tighten)
			{
				F = FindFastener(*It, M->Type == ETrainerMove::Loosen, Eye, 10.f, &Dir);
				D = F != INDEX_NONE ? RayDistance(Eye, Dir, FastenerWorld(Fasteners[F]).GetLocation()) : 1.e6f;
			}
			else
			{
				D = FMath::Min(RayDistance(Eye, Dir, MovePoint(*It, *M)), FMath::LineBoxIntersection(It->GetZoneBox(), Eye, Eye + Dir * AimReach, Dir * AimReach) ? 8.f : 1.e6f);
			}
			if (*It == CurrentPart()) { D -= 8.f; }
			if (D < BestD)
			{
				BestD = D;
				Best = *It;
				BestFastener = F;
			}
		}
		if (Best && Allowed(Best, true))
		{
			MousePart = Best;
			H.Fastener = BestFastener;
			H.Clicked = 0.f;
			bMouseWork = true;
			WorkProgress = WorkAction == Best->GetNextAction() ? WorkProgress : 0.f;
			PC->SetIgnoreLookInput(true); // the mouse now moves the tool, not the view
		}
	}
	bMouseWas = bHold;

	ATrainerPartActor* P = MousePart.Get();
	const FMove* M = CurrentMove(P);
	if (bMouseWork && (!bHold || !P || !M || !IsMouseMove(M->Type) || (H.Fastener == INDEX_NONE && (M->Type == ETrainerMove::Loosen || M->Type == ETrainerMove::Tighten))))
	{
		if (P && M && M->Type == ETrainerMove::Drag) { P->EndManual(); WorkProgress = 0.f; }
		bMouseWork = false;
		H.Fastener = INDEX_NONE;
		MousePart.Reset();
		PC->ResetIgnoreLookInput();
		return;
	}
	if (!bMouseWork)
	{
		return;
	}
	switch (M->Type)
	{
	case ETrainerMove::Loosen:
	case ETrainerMove::Tighten:
		TurnFastener(H, P, FMath::Clamp(DX * 5.f, -40.f, 40.f)); // drag left = anticlockwise
		break;
	case ETrainerMove::Rub:
		AddRub(P, (FMath::Abs(DX) + FMath::Abs(DY)) * 0.6f, M->At.GetLocation());
		break;
	case ETrainerMove::Nudge:
	case ETrainerMove::Drag:
		WorkProgress += FMath::Abs(DX) / 60.f;
		if (M->Type == ETrainerMove::Drag) { P->SetPreview(P->IsOpen() ? 1.f - FMath::Min(WorkProgress, 1.f) : FMath::Min(WorkProgress, 1.f)); }
		if (WorkProgress >= 1.f) { Advance(P); }
		break;
	default:
		break;
	}
}

bool ATrainerHandsOn::GetDesktopPrompt(const ATrainerPartActor* Focused, FString& Text, FString& Detail, bool& bMouse) const
{
	bMouse = false;
	if (!bDesktop || !Manager.IsValid())
	{
		return false;
	}
	const FHandState& H = Hands[1];
	FVector Eye, Dir;
	Ray(Eye, Dir);
	if (const ATrainerPartActor* P = H.Part.Get())
	{
		const FMove* M = CurrentMove(P);
		Text = M && M->Type == ETrainerMove::CarryOn ? TEXT("Fit it here") : TEXT("Put it down");
		Detail = P->DisplayName;
		return true;
	}
	if (H.Held != ETrainerItem::None && IsGear(H.Held))
	{
		Text = TEXT("Put it on");
		Detail = Items[int32(H.Held)].Name;
		return true;
	}
	TArray<const ATrainerPartActor*> Order;
	if (const ATrainerPartActor* Now = CurrentPart())
	{
		Order.Add(Now); // the step in hand wins over a neighbour
	}
	for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
	{
		Order.AddUnique(*It);
	}
	for (const ATrainerPartActor* It : Order)
	{
		const FMove* M = CurrentMove(It);
		if (!M)
		{
			continue;
		}
		Detail = It->DisplayName;
		if ((M->Type == ETrainerMove::Loosen || M->Type == ETrainerMove::Tighten) && M->Item == H.Held && FindFastener(It, M->Type == ETrainerMove::Loosen, Eye, 10.f, &Dir) != INDEX_NONE)
		{
			bMouse = true;
			Text = M->Type == ETrainerMove::Loosen ? TEXT("Hold left mouse and drag LEFT to loosen") : TEXT("Hold left mouse and drag RIGHT to tighten");
			return true;
		}
		const float D = RayDistance(Eye, Dir, MovePoint(It, *M));
		if (M->Type == ETrainerMove::Rub && M->Item == H.Held && D < 16.f)
		{
			bMouse = true;
			Text = TEXT("Hold left mouse and rub side to side");
			return true;
		}
		if ((M->Type == ETrainerMove::Drag || M->Type == ETrainerMove::Nudge) && D < 14.f)
		{
			bMouse = true;
			Text = M->Type == ETrainerMove::Drag ? TEXT("Hold left mouse and drag to turn it") : TEXT("Hold left mouse and push it straight");
			return true;
		}
		if (M->Type == ETrainerMove::Place && M->Item == H.Held && D < 22.f) { Text = TEXT("Fit it here"); return true; }
		if (M->Type == ETrainerMove::TakeOff && D < 18.f) { Text = TEXT("Take it off"); return true; }
	}
	const ETrainerItem Aim = AimedItem();
	if (Aim != ETrainerItem::None)
	{
		Text = IsWorn(Aim) ? TEXT("Take it off again") : TEXT("Pick it up");
		Detail = Items[int32(Aim)].Name;
		return true;
	}
	if (const ATrainerPartActor* P = Focused)
	{
		const FMove* M = CurrentMove(P);
		if (M && M->Item != ETrainerItem::None && M->Item != H.Held && M->Type != ETrainerMove::TakeOff)
		{
			Text = FString::Printf(TEXT("Needs the %s from the tool bench"), *Items[int32(M->Item)].Name.ToLower());
			Detail = P->DisplayName;
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------- every frame

void ATrainerHandsOn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Manager.IsValid())
	{
		return;
	}
	ReadHands(DeltaSeconds);
	if (bDesktop)
	{
		UpdateDesktop(DeltaSeconds);
	}
	else
	{
		UpdateHand(0, DeltaSeconds);
		UpdateHand(1, DeltaSeconds);
	}
	UpdateSteps(DeltaSeconds);
	UpdateHint();
	UpdateVisuals(DeltaSeconds);
}

void ATrainerHandsOn::UpdateSteps(float Dt)
{
	const FTrainerScenario* S = Manager->GetPhase() == ETrainerPhase::Procedure ? Manager->GetScenario() : nullptr;
	const FName A = S && S->Steps.IsValidIndex(Manager->GetCurrentStep()) && S->Steps[Manager->GetCurrentStep()].Actions.Num() ? S->Steps[Manager->GetCurrentStep()].Actions[0] : NAME_None;
	if ((A == TEXT("Wear.Head") && IsWorn(ETrainerItem::Helmet) && IsWorn(ETrainerItem::Glasses)) || (A == TEXT("Wear.Gloves") && IsWorn(ETrainerItem::Gloves)))
	{
		Manager->TryAction(A, nullptr);
		return;
	}
	// inspections: get close and look at it for a moment
	ATrainerPartActor* P = CurrentPart();
	const FMove* M = CurrentMove(P);
	if (M && M->Type == ETrainerMove::Look)
	{
		FVector Eye, Dir;
		Ray(Eye, Dir);
		const FVector To = P->GetZoneBox().GetCenter() - Eye;
		const bool bLooking = To.Size() < (bDesktop ? 220.f : 140.f) && FVector::DotProduct(To.GetSafeNormal(), Dir) > 0.96f;
		LookFor = bLooking ? LookFor + Dt : 0.f;
		if (LookFor > 1.5f && Allowed(P, true))
		{
			LookFor = 0.f;
			Advance(P);
		}
	}
	else
	{
		LookFor = 0.f;
	}
}

void ATrainerHandsOn::UpdateHint()
{
	Hint.Reset();
	if (Manager->GetPhase() != ETrainerPhase::Procedure)
	{
		return;
	}
	auto Say = [this](const TCHAR* VR, const TCHAR* Desk) { return FString(bDesktop ? Desk : VR); };
	auto Holding = [this](ETrainerItem I) { return Hands[0].Held == I || Hands[1].Held == I; };
	const FTrainerScenario* S = Manager->GetScenario();
	const FName A = S && S->Steps.IsValidIndex(Manager->GetCurrentStep()) && S->Steps[Manager->GetCurrentStep()].Actions.Num() ? S->Steps[Manager->GetCurrentStep()].Actions[0] : NAME_None;
	for (const ETrainerItem G : { ETrainerItem::Helmet, ETrainerItem::Glasses, ETrainerItem::Gloves })
	{
		if (A == (G == ETrainerItem::Gloves ? FName(TEXT("Wear.Gloves")) : FName(TEXT("Wear.Head"))) && !IsWorn(G))
		{
			const FString N = Items[int32(G)].Name.ToLower();
			Hint = !Holding(G) ? FString::Printf(TEXT("%s the %s from the tool bench."), bDesktop ? TEXT("Aim at and press E to pick up") : TEXT("Grab"), *N)
				: (G == ETrainerItem::Gloves ? Say(TEXT("Pull them onto your other hand."), TEXT("Press E to put them on.")) : Say(TEXT("Bring it to your head to put it on."), TEXT("Press E to put it on.")));
			return;
		}
	}
	const ATrainerPartActor* P = CurrentPart();
	const FMove* M = CurrentMove(P);
	if (!M)
	{
		return;
	}
	if (M->Item != ETrainerItem::None && M->Type != ETrainerMove::TakeOff && !Holding(M->Item))
	{
		Hint = FString::Printf(TEXT("%s the %s from the tool bench."), bDesktop ? TEXT("Aim at and press E to pick up") : TEXT("Grab"), *Items[int32(M->Item)].Name.ToLower());
		return;
	}
	const int32 Total = CountFasteners(P->PartId, false, true);
	switch (M->Type)
	{
	case ETrainerMove::Loosen:
		Hint = Say(TEXT("Fit the tool on each bolt or screw and turn it anticlockwise."), TEXT("Aim at each bolt or screw, hold left mouse and drag left."))
			+ FString::Printf(TEXT(" %d of %d loose."), CountFasteners(P->PartId, true, true), Total);
		break;
	case ETrainerMove::Tighten:
		Hint = Say(TEXT("Fit the tool on each bolt or screw and turn it clockwise."), TEXT("Aim at each bolt or screw, hold left mouse and drag right."))
			+ FString::Printf(TEXT(" %d of %d tight."), CountFasteners(P->PartId, true, false), Total);
		break;
	case ETrainerMove::CarryOff: Hint = Say(TEXT("Grab it, lift it clear and let go: it goes beside the line."), TEXT("Press E on it to lift it off, E again to put it down.")); break;
	case ETrainerMove::CarryOn:  Hint = Say(TEXT("Pick it up and bring it back to its place."), TEXT("Press E on it to pick it up, aim at its place and press E.")); break;
	case ETrainerMove::Scrap:    Hint = Say(TEXT("Grab the old one, pull it out and let go."), TEXT("Press E on the old one to pull it out, E again to scrap it.")); break;
	case ETrainerMove::Place:    Hint = Say(TEXT("Hold it where the yellow outline is."), TEXT("Aim at the yellow outline and press E.")); break;
	case ETrainerMove::TakeOff:  Hint = FString::Printf(TEXT("%s the %s to take it off."), bDesktop ? TEXT("Press E on") : TEXT("Grab"), *Items[int32(M->Item)].Name.ToLower()); break;
	case ETrainerMove::Rub:      Hint = Say(TEXT("Move it back and forth over the spot."), TEXT("Aim at the spot, hold left mouse and rub.")) + FString::Printf(TEXT(" %d%%"), FMath::RoundToInt(FMath::Min(P->GetNextAction() == WorkAction ? WorkProgress : 0.f, 1.f) * 100.f)); break;
	case ETrainerMove::Drag:     Hint = Say(TEXT("Grab the handle and turn or swing it all the way."), TEXT("Aim at it, hold left mouse and drag all the way.")); break;
	case ETrainerMove::Nudge:    Hint = Say(TEXT("Grab it and push it straight."), TEXT("Aim at it, hold left mouse and push.")); break;
	case ETrainerMove::Look:     Hint = Say(TEXT("Get close and look straight at it."), TEXT("Walk up and look straight at it.")); break;
	}
}

void ATrainerHandsOn::UpdateVisuals(float Dt)
{
	const float Time = GetWorld()->GetTimeSeconds();

	for (FFastener& F : Fasteners)
	{
		const FTransform W = FastenerWorld(F);
		const FVector N = W.GetUnitAxis(EAxis::Z);
		F.Mesh->SetWorldLocationAndRotation(W.GetLocation() + N * (LooseTravel * F.Loose), FQuat(N, FMath::DegreesToRadians(F.Angle)) * W.GetRotation());
	}

	for (int32 i = 0; i < int32(ETrainerItem::None); ++i)
	{
		FItem& I = Items[i];
		I.Mesh->SetVisibility(I.State != EItemState::Worn);
		if (I.State == EItemState::Home)
		{
			I.Mesh->SetWorldTransform(I.Home);
		}
	}
	for (FHandState& H : Hands)
	{
		if (H.Held == ETrainerItem::None || !H.bTracked)
		{
			continue;
		}
		FItem& I = Items[int32(H.Held)];
		FTransform T = I.Grip * H.T;
		if (H.Fastener != INDEX_NONE)
		{
			// seated on the fastener, following the hand round it
			const FFastener& F = Fasteners[H.Fastener];
			const FTransform W = FastenerWorld(F);
			const FVector N = W.GetUnitAxis(EAxis::Z);
			FVector Arm = FVector::VectorPlaneProject(H.T.GetLocation() - W.GetLocation(), N);
			if (bDesktop || Arm.IsNearlyZero())
			{
				// swing over 70 degrees and ratchet back
				Arm = FQuat(N, FMath::DegreesToRadians(FMath::Fmod(F.Angle, 70.f))).RotateVector(W.GetUnitAxis(EAxis::X));
			}
			const float Out = LooseTravel * F.Loose + (H.Held == ETrainerItem::Screwdriver ? 0.3f : 0.f);
			T = FTransform(H.Held == ETrainerItem::Screwdriver ? FQuat(N, FMath::DegreesToRadians(F.Angle)) * W.GetRotation() : FRotationMatrix::MakeFromZX(N, Arm).ToQuat(), W.GetLocation() + N * Out);
		}
		else if (bDesktop && bMouseWork && MousePart.IsValid())
		{
			if (const FMove* M = CurrentMove(MousePart.Get()))
			{
				if (M->Type == ETrainerMove::Rub) { T = FTransform(M->At.GetRotation(), M->At.GetLocation() + FVector(0.f, 6.f * FMath::Sin(WorkProgress * 25.f), 0.f)); }
			}
		}
		I.Mesh->SetWorldTransform(T);
	}

	// ---- show how: arrow over what is needed next, ghost of the tool making the movement
	bool bGhost = false, bArrow = false;
	FVector ArrowAt = FVector::ZeroVector;
	const FTrainerScenario* S = Manager->GetPhase() == ETrainerPhase::Procedure ? Manager->GetScenario() : nullptr;
	const FName A = S && S->Steps.IsValidIndex(Manager->GetCurrentStep()) && S->Steps[Manager->GetCurrentStep()].Actions.Num() ? S->Steps[Manager->GetCurrentStep()].Actions[0] : NAME_None;
	auto Holding = [this](ETrainerItem I) { return Hands[0].Held == I || Hands[1].Held == I; };
	auto PointAtItem = [&](ETrainerItem I)
	{
		if (!Holding(I))
		{
			bArrow = true;
			ArrowAt = Items[int32(I)].Mesh->Bounds.Origin + FVector(0.f, -4.f, Items[int32(I)].Mesh->Bounds.BoxExtent.Z + 5.f);
		}
	};
	if (A == TEXT("Wear.Head")) { PointAtItem(IsWorn(ETrainerItem::Helmet) ? ETrainerItem::Glasses : ETrainerItem::Helmet); }
	else if (A == TEXT("Wear.Gloves")) { PointAtItem(ETrainerItem::Gloves); }
	else if (const ATrainerPartActor* P = CurrentPart())
	{
		const FMove* M = CurrentMove(P);
		const bool bNeedsItem = M && M->Item != ETrainerItem::None && M->Type != ETrainerMove::TakeOff;
		if (M && bNeedsItem && !Holding(M->Item))
		{
			PointAtItem(M->Item);
		}
		else if (M)
		{
			const bool bBusy = Hands[0].Fastener != INDEX_NONE || Hands[1].Fastener != INDEX_NONE || bMouseWork || Hands[0].Part.IsValid() || Hands[1].Part.IsValid();
			const float Beat = FMath::Frac(Time / 1.6f);
			if (bNeedsItem && !bBusy)
			{
				bGhost = true;
				FTransform T = M->At;
				if (M->Type == ETrainerMove::Loosen || M->Type == ETrainerMove::Tighten)
				{
					const bool bLoosen = M->Type == ETrainerMove::Loosen;
					const int32 F = FindFastener(P, bLoosen, M->At.GetLocation(), 1.e6f);
					if (F != INDEX_NONE)
					{
						const FTransform W = FastenerWorld(Fasteners[F]);
						const FVector N = W.GetUnitAxis(EAxis::Z);
						const float Turn = (bLoosen ? -1.f : 1.f) * 110.f * FMath::SmoothStep(0.f, 0.8f, Beat);
						T = FTransform(FQuat(N, FMath::DegreesToRadians(Turn)) * W.GetRotation(), W.GetLocation() + N * 0.4f);
					}
				}
				else if (M->Type == ETrainerMove::Rub)
				{
					T.AddToTranslation(FVector(0.f, 7.f * FMath::Sin(Beat * 2.f * PI), 0.5f));
				}
				if (Ghost->GetStaticMesh() != ItemMeshes[int32(M->Item)])
				{
					Ghost->SetStaticMesh(ItemMeshes[int32(M->Item)]);
					Ghost->EmptyOverrideMaterials();
					for (int32 m = 0; m < Ghost->GetNumMaterials(); ++m) { Ghost->SetMaterial(m, GhostMID); }
				}
				Ghost->SetWorldTransform(T);
			}
			if (!bBusy)
			{
				bArrow = true;
				ArrowAt = IsCarry(M->Type) || M->Type == ETrainerMove::Look ? P->GetZoneBox().GetCenter() + FVector(0, 0, P->GetZoneBox().GetExtent().Z + 6.f) : MovePoint(P, *M) + FVector(0, 0, 14.f);
			}
		}
	}
	// the ghost blinks slowly so it cannot be mistaken for the real tool
	Ghost->SetVisibility(bGhost && FMath::Frac(Time / 1.6f) < 0.85f);
	Pointer->SetVisibility(bArrow);
	if (bArrow)
	{
		Pointer->SetWorldTransform(FTransform(FRotator(180.f, 0.f, 0.f), ArrowAt + FVector(0.f, 0.f, 3.f + 2.f * FMath::Sin(Time * 5.f)), FVector(0.05f, 0.05f, 0.08f)));
	}

	// ---- gloves on the trainee's own hands
	const bool bGloves = IsWorn(ETrainerItem::Gloves);
	if (bGloves != bGlovesShown)
	{
		bGlovesShown = bGloves;
		if (const APawn* Pawn = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr)
		{
			TArray<USkeletalMeshComponent*> Skels;
			Pawn->GetComponents(Skels);
			for (USkeletalMeshComponent* C : Skels)
			{
				if (C->GetName().Contains(TEXT("Hand"))) { C->SetOverlayMaterial(bGloves ? GloveMID : nullptr); }
			}
		}
		for (TActorIterator<AXRHandInteractor> It(GetWorld()); It; ++It)
		{
			It->SetGloved(bGloves);
		}
	}
}

FString ATrainerHandsOn::GetWork() const
{
	const FTrainerScenario* S = Manager.IsValid() && Manager->GetPhase() == ETrainerPhase::Procedure ? Manager->GetScenario() : nullptr;
	if (!S)
	{
		return FString();
	}
	const FName A = S->Steps[Manager->GetCurrentStep()].Actions[0];
	const ATrainerPartActor* P = CurrentPart();
	const FMove* M = CurrentMove(P);
	if (!M)
	{
		return FString::Printf(TEXT("-1|13|0|%s|0,0,0|0,0,1"), *A.ToString());
	}
	FVector At = MovePoint(P, *M), N = FVector::ZAxisVector;
	if (M->Type == ETrainerMove::Loosen || M->Type == ETrainerMove::Tighten)
	{
		const int32 F = FindFastener(P, M->Type == ETrainerMove::Loosen, M->At.GetLocation(), 1.e6f);
		if (F != INDEX_NONE) { N = FastenerWorld(Fasteners[F]).GetUnitAxis(EAxis::Z); }
	}
	else if (IsCarry(M->Type) || M->Type == ETrainerMove::Look)
	{
		At = P->GetZoneBox().GetCenter();
		N = P->GetClosedTransform(0).GetLocation() - (P->Targets.Num() ? P->Targets[0]->GetActorLocation() : FVector::ZeroVector);
	}
	const bool bHeld = Hands[0].Held == M->Item || Hands[1].Held == M->Item;
	return FString::Printf(TEXT("%d|%d|%d|%s|%f,%f,%f|%f,%f,%f"), int32(M->Type), int32(M->Item), bHeld ? 1 : 0, *A.ToString(), At.X, At.Y, At.Z, N.X, N.Y, N.Z);
}
