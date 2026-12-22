#include "TrainerPackingLine.h"
#include "TrainerLineFlow.h"
#include "TrainerStyle.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace Pack
{
	// Layout (local cm). Cartons travel along +X on a belt whose top is at BeltTop.
	constexpr float ConvX0 = -110.f, ConvX1 = 450.f, BeltTop = 75.f;
	constexpr float ErectX = -75.f, MagX = -150.f;
	const float Stops[] = { 0.f, 150.f, 245.f, 450.f }; // pack, lid, tape, exit
	constexpr float StackX = 545.f;
	constexpr float CL = 44.f, CW = 40.f, CH = 26.f, Wall = 1.2f; // carton
	// Product: machined end cover. Origin = centre of its underside.
	constexpr float PartL = 14.f, PartW = 13.f, BodyH = 4.f, BossD = 8.f, BossH = 3.5f;
	constexpr float CupX = 5.5f;   // vacuum cups sit on the body top either side of the boss
	const FVector OnFixture(-2.f, 0.f, 1.5f); // nest floor centre, fixture-local (pocket x -9..5, y -7..7)
	constexpr float Foam = 2.f;    // foam insert in the carton
	constexpr float SlowZone = 12.f, SlowSpeed = 20.f;
	constexpr float TravelZ = 150.f, RailZ = 209.f, CarriageZ = 201.f;
	constexpr float ZSpeed = 70.f, YSpeed = 90.f;
	constexpr int32 NumCartons = 12, StackSize = 8, NumBlanks = 8;
	constexpr float Gap = 50.f;
	const FLinearColor Card(0.42f, 0.27f, 0.13f);
	const FLinearColor TapeC(0.62f, 0.5f, 0.3f);
	const FLinearColor Wood(0.5f, 0.36f, 0.2f);
}

using namespace Pack;

static UMaterialInterface* FindMat(const TCHAR* Path)
{
	ConstructorHelpers::FObjectFinder<UMaterialInterface> F(Path);
	return F.Succeeded() ? F.Object : nullptr;
}

ATrainerPackingLine::ATrainerPackingLine()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CubeMesh = Cube.Object;
	CylMesh = Cyl.Object;

	FrameMaterial = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Frame_Painted.M_Frame_Painted"));
	SteelMaterial = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Steel_Galv.M_Steel_Galv"));
	GuardMaterial = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Guard_Yellow.M_Guard_Yellow"));
	PartMaterial = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Gearbox_Grey.M_Gearbox_Grey"));
	DarkMaterial = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Steel_Dark.M_Steel_Dark"));
	BeltMaterial = FindMat(TEXT("/Game/Trainer/M_Belt_Moving.M_Belt_Moving"));

	// ---- carton conveyor
	const float Len = ConvX1 - ConvX0, Mid = (ConvX0 + ConvX1) * 0.5f;
	Belt = AddBox(TEXT("Belt"), FVector(Mid, 0, BeltTop - 2.f), FVector(Len, 44.f, 4.f), BeltMaterial);
	for (int32 s = -1; s <= 1; s += 2)
	{
		AddBox(*FString::Printf(TEXT("Rail%d"), s + 1), FVector(Mid, s * 24.f, BeltTop + 2.f), FVector(Len, 4.f, 8.f), SteelMaterial);
		AddBox(*FString::Printf(TEXT("Side%d"), s + 1), FVector(Mid, s * 25.5f, BeltTop - 10.f), FVector(Len, 3.f, 12.f), FrameMaterial);
		for (const float LX : { -95.f, 40.f, 175.f, 310.f, 435.f })
		{
			AddBox(*FString::Printf(TEXT("Leg_%d_%d"), int32(LX), s + 1), FVector(LX, s * 22.f, (BeltTop - 16.f) * 0.5f), FVector(5.f, 5.f, BeltTop - 16.f), FrameMaterial);
		}
	}

	// ---- box erector: magazine of flat blanks, an arch and a folding arm
	AddBox(TEXT("Mag_Stand"), FVector(MagX, 0, 30.f), FVector(48.f, 44.f, 60.f), SteelMaterial);
	for (int32 i = 0; i < NumBlanks; ++i)
	{
		Blanks.Add(AddBox(*FString::Printf(TEXT("Blank%d"), i), FVector(MagX, 0, 60.6f + i * 1.3f), FVector(CL + CH, CW, 1.2f), nullptr));
	}
	for (int32 s = -1; s <= 1; s += 2)
	{
		AddBox(*FString::Printf(TEXT("Erect_Post%d"), s + 1), FVector(ErectX, s * 34.f, 75.f), FVector(5.f, 5.f, 150.f), GuardMaterial);
		AddBox(*FString::Printf(TEXT("Lid_Post%d"), s + 1), FVector(Stops[1], s * 34.f, 85.f), FVector(5.f, 5.f, 170.f), GuardMaterial);
		AddBox(*FString::Printf(TEXT("Tape_Post%d"), s + 1), FVector(Stops[2], s * 30.f, 61.f), FVector(5.f, 5.f, 122.f), GuardMaterial);
	}
	AddBox(TEXT("Erect_Beam"), FVector(ErectX, 0, 152.f), FVector(8.f, 73.f, 6.f), GuardMaterial);
	ErectorArm = AddBox(TEXT("Erect_Arm"), FVector(ErectX, 0, 128.f), FVector(4.f, 6.f, 36.f), DarkMaterial, false);

	// ---- lid station: lids waiting overhead, a plunger that drops one onto each carton
	AddBox(TEXT("Lid_Beam"), FVector(Stops[1], 0, 172.f), FVector(8.f, 73.f, 6.f), GuardMaterial);
	for (int32 i = 0; i < 6; ++i)
	{
		Blanks.Add(AddBox(*FString::Printf(TEXT("LidStack%d"), i), FVector(Stops[1], 0, 140.f + i * 1.7f), FVector(CL + 1.f, CW + 1.f, 1.5f), nullptr));
	}
	LidPlunger = AddBox(TEXT("Lid_Plunger"), FVector(Stops[1], 0, 160.f), FVector(4.f, 4.f, 20.f), SteelMaterial, false);

	// ---- taping head
	AddBox(TEXT("Tape_Beam"), FVector(Stops[2], 0, 124.f), FVector(8.f, 65.f, 6.f), GuardMaterial);
	TapeHead = AddBox(TEXT("Tape_Head"), FVector(Stops[2], 0, 112.f), FVector(18.f, 12.f, 12.f), DarkMaterial, false);
	AddCyl(TEXT("Tape_Roll"), FVector(Stops[2] - 4.f, 0, 120.f), 10.f, 5.f, nullptr, FRotator(0.f, 0.f, 90.f));

	// ---- exit: floor pallet for the stack
	AddBox(TEXT("Stack_Pallet"), FVector(StackX, 0, 7.f), FVector(100.f, 100.f, 14.f), nullptr);

	// ---- pick-and-place gantry (posts and rails are placed in BuildStatic, from PickOffset)
	for (int32 i = 0; i < 4; ++i)
	{
		AddBox(*FString::Printf(TEXT("Gantry_Post%d"), i), FVector::ZeroVector, FVector(8.f, 8.f, RailZ - 4.f), GuardMaterial);
	}
	for (int32 i = 0; i < 2; ++i)
	{
		AddBox(*FString::Printf(TEXT("Gantry_Rail%d"), i), FVector::ZeroVector, FVector(6.f, 100.f, 8.f), GuardMaterial);
	}
	Carriage = AddBox(TEXT("Gantry_Carriage"), FVector(0, 0, CarriageZ), FVector(92.f, 16.f, 8.f), DarkMaterial, false);
	Column = AddBox(TEXT("Gantry_Column"), FVector::ZeroVector, FVector(6.f, 6.f, 50.f), SteelMaterial, false);
	Gripper = AddBox(TEXT("Gantry_Gripper"), FVector::ZeroVector, FVector(18.f, 7.f, 2.f), DarkMaterial, false);
	// vacuum gripper: two suction cups on stems
	FingerA = AddCyl(TEXT("Gantry_CupA"), FVector::ZeroVector, 3.4f, 1.6f, nullptr);
	FingerB = AddCyl(TEXT("Gantry_CupB"), FVector::ZeroVector, 3.4f, 1.6f, nullptr);
	if (UMaterialInterface* Black = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Plastic_Black.M_Plastic_Black")))
	{
		FingerA->SetMaterial(0, Black);
		FingerB->SetMaterial(0, Black);
	}
	StemA = AddCyl(TEXT("Gantry_StemA"), FVector::ZeroVector, 1.2f, 3.4f, SteelMaterial);
	StemB = AddCyl(TEXT("Gantry_StemB"), FVector::ZeroVector, 1.2f, 3.4f, SteelMaterial);
	ProductMaterial = FindMat(TEXT("/Game/ConveyorKit/Meshes/M_Pallet_Alu.M_Pallet_Alu"));
}

UStaticMeshComponent* ATrainerPackingLine::AddBox(FName Name, const FVector& Centre, const FVector& Size, UMaterialInterface* Mat, bool bCollide)
{
	UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	C->SetupAttachment(Root);
	C->SetStaticMesh(CubeMesh);
	C->SetRelativeLocation(Centre);
	C->SetRelativeScale3D(Size / 100.f);
	if (Mat)
	{
		C->SetMaterial(0, Mat);
	}
	if (!bCollide)
	{
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	return C;
}

UStaticMeshComponent* ATrainerPackingLine::AddCyl(FName Name, const FVector& Centre, float Diameter, float Height, UMaterialInterface* Mat, const FRotator& Rot)
{
	UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	C->SetupAttachment(Root);
	C->SetStaticMesh(CylMesh);
	C->SetRelativeLocation(Centre);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(FVector(Diameter, Diameter, Height) / 100.f);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (Mat)
	{
		C->SetMaterial(0, Mat);
	}
	return C;
}

UStaticMeshComponent* ATrainerPackingLine::MakeRuntime(UStaticMesh* Mesh, UMaterialInterface* Mat)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetupAttachment(Root);
	C->RegisterComponent();
	if (Mat)
	{
		C->SetMaterial(0, Mat);
	}
	C->SetVisibility(false);
	RuntimeComps.Add(C);
	return C;
}

void ATrainerPackingLine::BuildStatic()
{
	const float Y0 = FMath::Min(-45.f, PickOffset.Y - 155.f);
	const float Y1 = PickOffset.Y + 45.f;
	int32 Post = 0, Rail = 0;
	TArray<UStaticMeshComponent*> Comps;
	GetComponents(Comps);
	for (UStaticMeshComponent* C : Comps)
	{
		const FString N = C->GetName();
		if (N.StartsWith(TEXT("Gantry_Post")))
		{
			const float X = (Post % 2) ? 42.f : -42.f;
			const float Y = (Post / 2) ? Y1 : Y0;
			C->SetRelativeLocation(FVector(PickOffset.X * 0.5f + X, Y, (RailZ - 4.f) * 0.5f));
			++Post;
		}
		else if (N.StartsWith(TEXT("Gantry_Rail")))
		{
			C->SetRelativeLocation(FVector(PickOffset.X * 0.5f + (Rail ? 42.f : -42.f), (Y0 + Y1) * 0.5f, RailZ));
			C->SetRelativeScale3D(FVector(6.f, Y1 - Y0 + 8.f, 8.f) / 100.f);
			++Rail;
		}
	}
}

void ATrainerPackingLine::ApplyLook()
{
	if (!CardMat)
	{
		CardMat = TrainerStyle::MakeColorMID(this, Card, true);
		TapeMat = TrainerStyle::MakeColorMID(this, TapeC, true);
		WoodMat = TrainerStyle::MakeColorMID(this, Wood, true);
	}
	for (UStaticMeshComponent* B : Blanks)
	{
		if (B) { B->SetMaterial(0, CardMat); }
	}
	TArray<UStaticMeshComponent*> Comps;
	GetComponents(Comps);
	for (UStaticMeshComponent* C : Comps)
	{
		if (C->GetName() == TEXT("Stack_Pallet")) { C->SetMaterial(0, WoodMat); }
		if (C->GetName() == TEXT("Tape_Roll")) { C->SetMaterial(0, TapeMat); }
	}
}

void ATrainerPackingLine::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	BuildStatic();
	GY = PickOffset.Y;
	GZ = TravelZ;
	PoseGantry();
}

void ATrainerPackingLine::BeginPlay()
{
	Super::BeginPlay();

	for (TActorIterator<ATrainerLineFlow> It(GetWorld()); It; ++It)
	{
		Flow = *It;
		break;
	}
	if (Flow.IsValid() && Flow->Path.Num())
	{
		const FVector L = GetActorTransform().InverseTransformPosition(Flow->Path.Last());
		PickOffset = FVector(L.X, L.Y, 0.f);
	}
	BuildStatic();

	CardMat = nullptr;
	ApplyLook();
	if (BeltMaterial)
	{
		BeltMID = UMaterialInstanceDynamic::Create(BeltMaterial, this);
		Belt->SetMaterial(0, BeltMID);
	}
	for (UStaticMeshComponent* C : { Carriage.Get(), Column.Get(), Gripper.Get(), FingerA.Get(), FingerB.Get(), StemA.Get(), StemB.Get(), ErectorArm.Get(), LidPlunger.Get(), TapeHead.Get() })
	{
		C->SetMobility(EComponentMobility::Movable);
	}

	// a finished part on every pallet
	const int32 N = Flow.IsValid() ? Flow->Carriers.Num() : 0;
	for (int32 i = 0; i < N; ++i)
	{
		CarrierProducts.Add(MakeProduct());
		// the fixture riding on this pallet holds the product
		AActor* Fix = nullptr;
		for (AActor* Rd : Flow->Carriers[i].Riders)
		{
			const UStaticMeshComponent* SM = Rd ? Rd->FindComponentByClass<UStaticMeshComponent>() : nullptr;
			if (SM && SM->GetStaticMesh() && SM->GetStaticMesh()->GetName().Contains(TEXT("Fixture")))
			{
				Fix = Rd;
				break;
			}
		}
		Fixtures.Add(Fix);
		PartState.Add(EPart::OnPallet);
	}

	UMaterialInterface* FoamMat = TrainerStyle::MakeColorMID(this, FLinearColor(0.75f, 0.75f, 0.72f), true);

	// carton pool
	Cartons.SetNum(NumCartons);
	for (FCarton& C : Cartons)
	{
		for (int32 w = 0; w < 5; ++w)
		{
			C.Walls.Add(MakeRuntime(CubeMesh, CardMat));
		}
		C.Product = MakeProduct();
		C.Foam = MakeRuntime(CubeMesh, FoamMat);
		C.Foam->SetRelativeScale3D(FVector(CL - 2.f * Wall - 0.4f, CW - 2.f * Wall - 0.4f, Foam) / 100.f);
		C.Lid = MakeRuntime(CubeMesh, CardMat);
		C.Lid->SetRelativeScale3D(FVector(CL + 1.f, CW + 1.f, 1.5f) / 100.f);
		C.Tape = MakeRuntime(CubeMesh, TapeMat);
	}

	GY = PickOffset.Y;
	PickX = PickOffset.X;
	PickY = PickOffset.Y;
	GZ = TravelZ;
	GOpen = 1.f;
	G = EGantry::Home;
	PoseGantry();
	UpdateParts();
}

FVector ATrainerPackingLine::GetConveyorCentre() const
{
	return GetActorTransform().TransformPosition(FVector((ConvX0 + ConvX1) * 0.5f, 0, BeltTop));
}

int32 ATrainerPackingLine::GetStackCount() const
{
	int32 N = 0;
	for (const FCarton& C : Cartons)
	{
		N += (C.State == EBox::Stacked || C.State == EBox::ToStack) ? 1 : 0;
	}
	return N;
}

FString ATrainerPackingLine::GetDebugState() const
{
	static const TCHAR* GN[] = { TEXT("Home"), TEXT("Lower1"), TEXT("Grip"), TEXT("Raise1"), TEXT("ToPlace"), TEXT("Lower2"), TEXT("Release"), TEXT("Raise2"), TEXT("Return") };
	static const TCHAR* BN[] = { TEXT("Free"), TEXT("Erect"), TEXT("Move"), TEXT("Work"), TEXT("ToStack"), TEXT("Stacked") };
	FString S = FString::Printf(TEXT("gantry=%s cartons="), GN[int32(G)]);
	for (const FCarton& C : Cartons)
	{
		if (C.State != EBox::Free)
		{
			S += FString::Printf(TEXT("[%s x=%.0f stop=%d%s%s%s] "), BN[int32(C.State)], C.X, C.Next, C.bFilled ? TEXT(" part") : TEXT(""),
				C.LidT >= 1.f ? TEXT(" lid") : TEXT(""), C.TapeT >= 1.f ? TEXT(" taped") : TEXT(""));
		}
	}
	return S;
}

void ATrainerPackingLine::Event(FName Name, const FVector& Local)
{
	OnPackEvent.Broadcast(Name, GetActorTransform().TransformPosition(Local));
}

bool ATrainerPackingLine::ReleaseAtEnd(int32 Carrier)
{
	if (!PartState.IsValidIndex(Carrier))
	{
		return true;
	}
	if (PartState[Carrier] == EPart::OnPallet)
	{
		return false;
	}
	// still being lifted off the pallet
	if (GCarrier == Carrier && (G == EGantry::Lower1 || G == EGantry::Grip || G == EGantry::Raise1))
	{
		return false;
	}
	return true;
}

int32 ATrainerPackingLine::CartonAtPack() const
{
	for (int32 i = 0; i < Cartons.Num(); ++i)
	{
		const FCarton& C = Cartons[i];
		if (C.State == EBox::Work && C.Next == 0 && !C.bFilled)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

int32 ATrainerPackingLine::CarrierAtEnd() const
{
	if (!Flow.IsValid())
	{
		return INDEX_NONE;
	}
	const TArray<float> D = Flow->GetCarrierDistances();
	const float Len = Flow->GetPathLength();
	for (int32 i = 0; i < D.Num(); ++i)
	{
		if (D[i] >= Len - 0.6f && PartState.IsValidIndex(i) && PartState[i] == EPart::OnPallet)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

FTransform ATrainerPackingLine::ProductOnFixture(int32 Carrier) const
{
	if (Fixtures.IsValidIndex(Carrier) && Fixtures[Carrier].IsValid())
	{
		const FTransform T = Fixtures[Carrier]->GetActorTransform();
		return FTransform(T.GetRotation(), T.TransformPosition(OnFixture));
	}
	AActor* P = (Flow.IsValid() && Flow->Carriers.IsValidIndex(Carrier)) ? Flow->Carriers[Carrier].Pallet.Get() : nullptr;
	if (!P)
	{
		return FTransform(GetActorQuat(), GetActorTransform().TransformPosition(FVector(PickOffset.X, PickOffset.Y, 92.f)));
	}
	const FTransform T = P->GetActorTransform();
	return FTransform(T.GetRotation(), T.TransformPosition(FVector(-2.f, 0.f, 4.f)));
}

FVector ATrainerPackingLine::PartGripLocal(int32 Carrier) const
{
	return GetActorTransform().InverseTransformPosition(ProductOnFixture(Carrier).GetLocation());
}

namespace Pack
{
	// The end cover's pieces: offset of each centre from the underside centre, and size.
	struct FPiece { bool bCyl; bool bDark; FVector Off; FVector Size; };
	const FPiece Pieces[] = {
		{ false, false, FVector(0, 0, BodyH * 0.5f), FVector(PartL, PartW, BodyH) },               // body
		{ true,  false, FVector(0, 0, BodyH + BossH * 0.5f), FVector(BossD, BossD, BossH) },        // bearing boss
		{ true,  true,  FVector(0, 0, BodyH + BossH + 0.05f), FVector(4.4f, 4.4f, 0.2f) },          // bore
		{ true,  true,  FVector(-2.5f, 5.2f, BodyH + 0.05f), FVector(1.6f, 1.6f, 0.2f) },           // bolt holes
		{ true,  true,  FVector(-2.5f, -5.2f, BodyH + 0.05f), FVector(1.6f, 1.6f, 0.2f) },
		{ true,  true,  FVector(5.6f, 5.2f, BodyH + 0.05f), FVector(1.6f, 1.6f, 0.2f) },
		{ true,  true,  FVector(5.6f, -5.2f, BodyH + 0.05f), FVector(1.6f, 1.6f, 0.2f) },
		{ false, false, FVector(0, 0, BodyH + 0.6f), FVector(PartL - 1.f, 1.6f, 1.2f) },            // stiffening rib
	};
}

TArray<TObjectPtr<UStaticMeshComponent>> ATrainerPackingLine::MakeProduct()
{
	TArray<TObjectPtr<UStaticMeshComponent>> Out;
	for (const FPiece& Pc : Pieces)
	{
		UStaticMeshComponent* C = MakeRuntime(Pc.bCyl ? CylMesh : CubeMesh, Pc.bDark ? DarkMaterial.Get() : ProductMaterial.Get());
		C->SetRelativeScale3D(Pc.Size / 100.f);
		Out.Add(C);
	}
	return Out;
}

void ATrainerPackingLine::PoseProduct(const TArray<TObjectPtr<UStaticMeshComponent>>& P, const FTransform& Base, bool bVisible)
{
	for (int32 i = 0; i < P.Num() && i < UE_ARRAY_COUNT(Pieces); ++i)
	{
		P[i]->SetVisibility(bVisible);
		if (bVisible)
		{
			P[i]->SetWorldLocationAndRotation(Base.TransformPosition(Pieces[i].Off), Base.GetRotation());
		}
	}
}

FVector ATrainerPackingLine::SlotLocal(int32 Slot) const
{
	const int32 Layer = Slot / 4, K = Slot % 4;
	const float X = StackX + ((K % 2) ? 23.f : -23.f);
	const float Y = (K / 2) ? 21.f : -21.f;
	return FVector(X, Y, 14.f + Layer * (CH + 1.6f));
}

void ATrainerPackingLine::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bMoving = Flow.IsValid() ? Flow->IsMoving() : true;
	const float Dt = bMoving ? FMath::Min(DeltaSeconds, 0.1f) : 0.f;

	// a part goes back on every pallet that is re-fed at the infeed
	if (Flow.IsValid())
	{
		const TArray<float> D = Flow->GetCarrierDistances();
		for (int32 i = 0; i < D.Num() && i < PartState.Num(); ++i)
		{
			if (D[i] == -1.f && PartState[i] == EPart::Packed)
			{
				PartState[i] = EPart::OnPallet;
			}
		}
	}

	UpdateGantry(Dt);
	UpdateCartons(Dt);
	UpdateParts();
	PoseGantry();

	BeltTravel = FMath::Fmod(BeltTravel + ConveyorSpeed * Dt, 600.f);
	if (BeltMID)
	{
		BeltMID->SetScalarParameterValue(TEXT("BeltTravel"), BeltTravel);
	}
}

void ATrainerPackingLine::UpdateGantry(float Dt)
{
	if (Dt <= 0.f)
	{
		return;
	}
	// slows down for the last few cm when it comes down onto the part or into the carton
	auto MoveZ = [&](float To)
	{
		const float Sp = (To < GZ && GZ - To < SlowZone) ? SlowSpeed : ZSpeed;
		GZ = FMath::FInterpConstantTo(GZ, To, Dt, Sp);
		return FMath::IsNearlyEqual(GZ, To, 0.05f);
	};
	auto MoveY = [&](float To) { GY = FMath::FInterpConstantTo(GY, To, Dt, YSpeed); return FMath::IsNearlyEqual(GY, To, 0.05f); };

	switch (G)
	{
	case EGantry::Home:
		GOpen = 1.f;
		if (MoveY(PickOffset.Y) & MoveZ(TravelZ))
		{
			const int32 C = CarrierAtEnd();
			const int32 B = CartonAtPack();
			if (C != INDEX_NONE && B != INDEX_NONE)
			{
				GCarrier = C;
				GCarton = B;
				// aim at the cover itself, not the pallet centre
				const FVector GL = PartGripLocal(C);
				PickX = GL.X;
				PickY = GL.Y;
				G = EGantry::Lower1;
			}
		}
		break;
	case EGantry::Lower1:
		if (MoveY(PickY) && MoveZ(PartGripLocal(GCarrier).Z))
		{
			G = EGantry::Grip;
			GT = 0.f;
		}
		break;
	case EGantry::Grip:
		GT += Dt;
		GOpen = FMath::Clamp(1.f - GT / 0.5f, 0.f, 1.f);
		if (GT >= 0.5f)
		{
			PartState[GCarrier] = EPart::Gripped;
			Event(TEXT("Grip"), FVector(PickOffset.X, GY, GZ));
			G = EGantry::Raise1;
		}
		break;
	case EGantry::Raise1:
		if (MoveZ(TravelZ))
		{
			G = EGantry::ToPlace;
		}
		break;
	case EGantry::ToPlace:
		if (MoveY(0.f))
		{
			G = EGantry::Lower2;
		}
		break;
	case EGantry::Lower2:
		if (MoveZ(BeltTop + Wall + Foam))
		{
			G = EGantry::Release;
			GT = 0.f;
		}
		break;
	case EGantry::Release:
		GT += Dt;
		GOpen = FMath::Clamp(GT / 0.5f, 0.f, 1.f);
		if (GT >= 0.5f)
		{
			PartState[GCarrier] = EPart::Packed;
			if (Cartons.IsValidIndex(GCarton))
			{
				Cartons[GCarton].bFilled = true;
			}
			Event(TEXT("Release"), FVector(0, 0, GZ));
			G = EGantry::Raise2;
		}
		break;
	case EGantry::Raise2:
		if (MoveZ(TravelZ))
		{
			G = EGantry::Return;
		}
		break;
	case EGantry::Return:
		if (MoveY(PickOffset.Y))
		{
			G = EGantry::Home;
			GCarrier = INDEX_NONE;
			GCarton = INDEX_NONE;
		}
		break;
	}
}

void ATrainerPackingLine::UpdateCartons(float Dt)
{
	// erect a new carton as soon as the pack position is clear
	bool bErectorBusy = false;
	for (const FCarton& C : Cartons)
	{
		if ((C.State == EBox::Erect || C.State == EBox::Move || C.State == EBox::Work) && C.X < Stops[0] + 40.f && !(C.State == EBox::Work && C.Next > 0))
		{
			bErectorBusy = true;
		}
	}
	if (!bErectorBusy && Dt > 0.f)
	{
		for (FCarton& C : Cartons)
		{
			if (C.State == EBox::Free)
			{
				C = FCarton{ EBox::Erect, ErectX, 0, 0.f, 0.f, 0.f, false, 0.f, 0, C.Walls, C.Product, C.Foam, C.Lid, C.Tape };
				SetCartonVisible(C, true);
				break;
			}
		}
	}

	ErectArmT = 0.f;
	int32 Stacked = 0;
	for (FCarton& C : Cartons)
	{
		switch (C.State)
		{
		case EBox::Erect:
			C.Erect = FMath::Min(1.f, C.Erect + Dt / 1.2f);
			ErectArmT = C.Erect;
			if (C.Erect >= 1.f)
			{
				C.State = EBox::Move;
				C.Next = 0;
				Event(TEXT("BoxErect"), FVector(ErectX, 0, BeltTop));
			}
			break;
		case EBox::Move:
		{
			float Limit = Stops[C.Next];
			for (const FCarton& O : Cartons)
			{
				if (&O != &C && O.X > C.X && (O.State == EBox::Move || O.State == EBox::Work))
				{
					Limit = FMath::Min(Limit, O.X - Gap);
				}
			}
			C.X = FMath::Max(C.X, FMath::Min(C.X + ConveyorSpeed * Dt, Limit));
			if (C.X >= Stops[C.Next] - 0.01f)
			{
				C.State = EBox::Work;
				C.T = 0.f;
			}
			break;
		}
		case EBox::Work:
			if (C.Next == 0)
			{
				if (C.bFilled)
				{
					C.T += Dt;
					if (C.T >= 0.4f) { C.State = EBox::Move; C.Next = 1; }
				}
			}
			else if (C.Next == 1)
			{
				if (C.LidT <= 0.f && Dt > 0.f) { Event(TEXT("LidDrop"), FVector(C.X, 0, 130.f)); }
				C.LidT = FMath::Min(1.f, C.LidT + Dt / 0.9f);
				if (C.LidT >= 1.f) { Event(TEXT("Lid"), FVector(C.X, 0, BeltTop + CH)); C.State = EBox::Move; C.Next = 2; }
			}
			else if (C.Next == 2)
			{
				if (C.TapeT <= 0.f && Dt > 0.f) { Event(TEXT("Tape"), FVector(C.X, 0, BeltTop + CH)); }
				C.TapeT = FMath::Min(1.f, C.TapeT + Dt / 1.0f);
				if (C.TapeT >= 1.f) { C.State = EBox::Move; C.Next = 3; }
			}
			else if (GetStackCount() < StackSize && FullFor <= 0.f)
			{
				C.State = EBox::ToStack;
				C.Slot = NextSlot++;
				C.T = 0.f;
			}
			break;
		case EBox::ToStack:
			C.T = FMath::Min(1.f, C.T + Dt / 0.9f);
			if (C.T >= 1.f)
			{
				C.State = EBox::Stacked;
				++BoxesPacked;
				Event(TEXT("Stack"), SlotLocal(C.Slot));
			}
			break;
		case EBox::Stacked:
			++Stacked;
			break;
		default:
			break;
		}
	}

	// a full stack is collected and shipped
	if (Stacked >= StackSize)
	{
		FullFor += Dt;
		if (FullFor >= ShipAfter)
		{
			for (FCarton& C : Cartons)
			{
				if (C.State == EBox::Stacked)
				{
					C.State = EBox::Free;
					SetCartonVisible(C, false);
				}
			}
			BoxesShipped += StackSize;
			NextSlot = 0;
			FullFor = 0.f;
			Event(TEXT("Ship"), FVector(StackX, 0, 30.f));
		}
	}

	// pose every carton
	for (FCarton& C : Cartons)
	{
		if (C.State == EBox::Free)
		{
			continue;
		}
		FVector Base(C.X, 0, BeltTop);
		if (C.State == EBox::ToStack || C.State == EBox::Stacked)
		{
			const FVector From(Stops[3], 0, BeltTop);
			const FVector To = SlotLocal(C.Slot);
			const float A = C.State == EBox::Stacked ? 1.f : FMath::SmoothStep(0.f, 1.f, C.T);
			Base = FMath::Lerp(From, To, A) + FVector(0, 0, 30.f * FMath::Sin(A * PI));
		}
		PlaceCarton(C, Base);
	}

	// machine animations
	ErectorArm->SetRelativeRotation(FRotator(0.f, 0.f, 45.f * FMath::Sin(ErectArmT * PI)));
	float LidAnim = 0.f;
	float TapeAnim = 0.f;
	for (const FCarton& C : Cartons)
	{
		if (C.State == EBox::Work && C.Next == 1) { LidAnim = C.LidT; }
		if (C.State == EBox::Work && C.Next == 2) { TapeAnim = C.TapeT; }
	}
	const float Plunge = FMath::Sin(FMath::Clamp(LidAnim, 0.f, 1.f) * PI);
	LidPlunger->SetRelativeLocation(FVector(Stops[1], 0, 160.f - 22.f * Plunge));
	TapeHead->SetRelativeLocation(FVector(Stops[2], 0, 112.f - 4.f * FMath::Sin(TapeAnim * PI)));
	int32 Used = 0;
	for (const FCarton& C : Cartons) { Used += C.State != EBox::Free ? 1 : 0; }
	for (int32 i = 0; i < NumBlanks && i < Blanks.Num(); ++i)
	{
		Blanks[i]->SetVisibility(i < NumBlanks - (Used % 3));
	}
}

void ATrainerPackingLine::SetCartonVisible(FCarton& C, bool bVisible)
{
	for (UStaticMeshComponent* W : C.Walls) { W->SetVisibility(bVisible); }
	C.Foam->SetVisibility(bVisible);
	for (UStaticMeshComponent* P : C.Product) { P->SetVisibility(false); }
	C.Lid->SetVisibility(false);
	C.Tape->SetVisibility(false);
}

void ATrainerPackingLine::PlaceCarton(FCarton& C, const FVector& B)
{
	const float E = FMath::Clamp(C.Erect, 0.02f, 1.f);
	const float H = CH * E;
	// floor
	C.Walls[0]->SetRelativeLocation(B + FVector(0, 0, Wall * 0.5f));
	C.Walls[0]->SetRelativeScale3D(FVector(CL, CW, Wall) / 100.f);
	// end walls (fold up while erecting)
	for (int32 s = 0; s < 2; ++s)
	{
		const float Sx = s ? 1.f : -1.f;
		C.Walls[1 + s]->SetRelativeLocation(B + FVector(Sx * (CL - Wall) * 0.5f, 0, H * 0.5f));
		C.Walls[1 + s]->SetRelativeScale3D(FVector(Wall, CW, H) / 100.f);
		C.Walls[3 + s]->SetRelativeLocation(B + FVector(0, Sx * (CW - Wall) * 0.5f, H * 0.5f));
		C.Walls[3 + s]->SetRelativeScale3D(FVector(CL, Wall, H) / 100.f);
	}
	C.Foam->SetRelativeLocation(B + FVector(0, 0, Wall + Foam * 0.5f));
	const FTransform Base(GetActorQuat(), GetActorTransform().TransformPosition(B + FVector(0, 0, Wall + Foam)));
	PoseProduct(C.Product, Base, C.bFilled && C.LidT < 1.f);

	C.Lid->SetVisibility(C.LidT > 0.f);
	const float LidZ = FMath::Lerp(140.f, B.Z + CH + 0.75f, FMath::SmoothStep(0.f, 1.f, C.LidT));
	C.Lid->SetRelativeLocation(FVector(B.X, B.Y, (C.State == EBox::Work && C.Next == 1) ? LidZ : B.Z + CH + 0.75f));

	C.Tape->SetVisibility(C.TapeT > 0.f);
	const float TL = (CL + 4.f) * FMath::Max(C.TapeT, 0.01f);
	C.Tape->SetRelativeLocation(B + FVector(-(CL + 4.f) * 0.5f + TL * 0.5f, 0, CH + 1.7f));
	C.Tape->SetRelativeScale3D(FVector(TL, 5.f, 0.4f) / 100.f);
}

void ATrainerPackingLine::UpdateParts()
{
	if (!Flow.IsValid())
	{
		return;
	}
	for (int32 i = 0; i < CarrierProducts.Num(); ++i)
	{
		AActor* P = Flow->Carriers.IsValidIndex(i) ? Flow->Carriers[i].Pallet.Get() : nullptr;
		if (PartState[i] == EPart::OnPallet && P && !P->IsHidden())
		{
			PoseProduct(CarrierProducts[i], ProductOnFixture(i), true);
		}
		else if (PartState[i] == EPart::Gripped)
		{
			const FVector L(FMath::Lerp(0.f, PickX, FMath::Clamp(GY / FMath::Max(PickY, 1.f), 0.f, 1.f)), GY, GZ);
			PoseProduct(CarrierProducts[i], FTransform(GetActorQuat(), GetActorTransform().TransformPosition(L)), true);
		}
		else
		{
			PoseProduct(CarrierProducts[i], FTransform::Identity, false);
		}
	}
}

void ATrainerPackingLine::PoseGantry()
{
	// GZ = height of the product's underside; the cups touch the body top.
	const float A = FMath::Clamp(GY / FMath::Max(PickY, 1.f), 0.f, 1.f);
	const float X = FMath::Lerp(0.f, PickX, A);
	Carriage->SetRelativeLocation(FVector(PickOffset.X * 0.5f, GY, CarriageZ));
	const float Squash = 1.f - 0.3f * (1.f - GOpen); // cups flatten a little under vacuum
	const float CupH = 1.6f * Squash;
	const float CupZ = GZ + BodyH + CupH * 0.5f;
	const float StemZ = GZ + BodyH + CupH + 1.7f;
	const float PlateZ = GZ + BodyH + CupH + 3.4f + 1.f;
	for (int32 s = 0; s < 2; ++s)
	{
		const float Dx = s ? CupX : -CupX;
		UStaticMeshComponent* Cup = s ? FingerB.Get() : FingerA.Get();
		UStaticMeshComponent* Stem = s ? StemB.Get() : StemA.Get();
		Cup->SetRelativeLocation(FVector(X + Dx, GY, CupZ));
		Cup->SetRelativeScale3D(FVector(3.4f, 3.4f, CupH) / 100.f);
		Stem->SetRelativeLocation(FVector(X + Dx, GY, StemZ));
	}
	Gripper->SetRelativeLocation(FVector(X, GY, PlateZ));
	const float ColLen = FMath::Max(CarriageZ - 4.f - (PlateZ + 1.f), 2.f);
	Column->SetRelativeLocation(FVector(X, GY, PlateZ + 1.f + ColLen * 0.5f));
	Column->SetRelativeScale3D(FVector(6.f, 6.f, ColLen) / 100.f);
}
