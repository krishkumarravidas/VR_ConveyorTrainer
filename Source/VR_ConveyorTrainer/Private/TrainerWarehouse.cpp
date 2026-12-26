#include "TrainerWarehouse.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace Warehouse
{
	enum EProp { Pallet, PalletStack, PalletBoxes, PalletMixed, PalletDrums, Rack, Shelf, Forklift, PalletJack, Barrier, Cone, Extinguisher, DockDoor, Cart, Steps, Bin, FloorLine, FirstAid, Num };
	const TCHAR* Names[] = { TEXT("Pallet"), TEXT("PalletStack"), TEXT("PalletBoxes"), TEXT("PalletMixed"), TEXT("PalletDrums"), TEXT("Rack"), TEXT("Shelf"),
		TEXT("Forklift"), TEXT("PalletJack"), TEXT("Barrier"), TEXT("Cone"), TEXT("Extinguisher"), TEXT("DockDoor"), TEXT("Cart"), TEXT("Steps"), TEXT("Bin"), TEXT("FloorLine"), TEXT("FirstAid") };
	static_assert(UE_ARRAY_COUNT(Names) == Num, "one name per prop");

	struct FPlace { EProp Prop; FVector At; float Yaw; float LengthScale = 1.f; };
	// Hall inside: X -485..1639, Y -640..707, 600 high. The line, its robots and the packing cell keep X 0..1220, Y -200..440,
	// and at least 1.5 m stays free around them. Fronts face +Y at yaw 0.
	constexpr float South = -592.f, East = 1590.f;
	const FPlace Places[] = {
		// south wall: three rack bays, fire point, two dock doors
		{ Rack, FVector(-330, South, 0), 0 }, { Rack, FVector(-52, South, 0), 0 }, { Rack, FVector(226, South, 0), 0 },
		{ PalletBoxes, FVector(-392, South, 0), 0 }, { PalletDrums, FVector(-262, South, 0), 0 }, { PalletMixed, FVector(-116, South, 0), 180 }, { PalletBoxes, FVector(14, South, 0), 0 }, { PalletStack, FVector(162, South, 0), 0 }, { PalletMixed, FVector(292, South, 0), 0 },
		{ PalletMixed, FVector(-392, South, 150), 0 }, { PalletBoxes, FVector(-262, South, 150), 0 }, { PalletBoxes, FVector(-116, South, 150), 0 }, { PalletMixed, FVector(162, South, 150), 180 }, { PalletBoxes, FVector(292, South, 150), 0 },
		{ PalletBoxes, FVector(-392, South, 290), 0 }, { PalletMixed, FVector(-52, South, 290), 0 }, { PalletBoxes, FVector(162, South, 290), 0 }, { Pallet, FVector(292, South, 290), 0 },
		{ Barrier, FVector(-330, -520, 0), 0 },
		{ Extinguisher, FVector(430, -628, 0), 0 }, { FirstAid, FVector(490, -628, 0), 0 },
		{ DockDoor, FVector(730, -632, 0), 0 }, { DockDoor, FVector(1160, -632, 0), 0 },
		{ PalletBoxes, FVector(945, -575, 0), 90 }, { Cone, FVector(885, -500, 0), 0 }, { Cone, FVector(1005, -500, 0), 0 },
		{ Forklift, FVector(1500, -470, 0), 60 }, { Cone, FVector(1400, -330, 0), 0 },
		// east wall: racking
		{ Rack, FVector(East, 60, 0), 90 }, { Rack, FVector(East, 338, 0), 90 },
		{ PalletDrums, FVector(East, -2, 0), 90 }, { PalletBoxes, FVector(East, 126, 0), 90 }, { PalletMixed, FVector(East, 274, 0), 90 }, { PalletBoxes, FVector(East, 402, 0), 90 },
		{ PalletBoxes, FVector(East, -2, 150), 90 }, { PalletMixed, FVector(East, 126, 150), 90 }, { PalletBoxes, FVector(East, 338, 150), 90 },
		{ PalletMixed, FVector(East, 60, 290), 90 }, { PalletBoxes, FVector(East, 402, 290), 90 },
		{ Steps, FVector(1560, 590, 0), 90 },
		// north wall: small parts shelves, carts, finished goods waiting
		{ Shelf, FVector(-300, 682, 0), 180 }, { Shelf, FVector(-168, 682, 0), 180 }, { Shelf, FVector(-36, 682, 0), 180 },
		{ Cart, FVector(110, 660, 0), 180 }, { Bin, FVector(260, 665, 0), 180 },
		{ PalletBoxes, FVector(1010, 655, 0), 0 }, { PalletBoxes, FVector(1150, 655, 0), 0 }, { PalletMixed, FVector(1290, 655, 0), 0 }, { Extinguisher, FVector(900, 696, 0), 180 },
		// west wall, clear of the door
		{ PalletStack, FVector(-430, 420, 0), 90 }, { PalletStack, FVector(-430, 555, 0), 90 }, { PalletJack, FVector(-400, 270, 0), -90 },
		{ Cart, FVector(-435, -170, 0), -90 }, { Bin, FVector(-445, -330, 0), -90 },
		// walkway lines (100 cm long, stretched)
		{ FloorLine, FVector(440, -470, 0.15f), 0, 17.6f }, { FloorLine, FVector(1455, 35, 0.15f), 90, 10.2f }, { FloorLine, FVector(560, 585, 0.15f), 0, 17.4f },
	};
}
using namespace Warehouse;

ATrainerWarehouse::ATrainerWarehouse()
{
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	for (const TCHAR* N : Names)
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> F(*FString::Printf(TEXT("/Game/Trainer/Warehouse/SM_WH_%s.SM_WH_%s"), N, N));
		Meshes.Add(F.Object);
	}
}

void ATrainerWarehouse::BeginPlay()
{
	Super::BeginPlay();
	if (Parts.Num() == 0)
	{
		Build();
	}
}

void ATrainerWarehouse::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Build();
}

void ATrainerWarehouse::Build()
{
	for (USceneComponent* Part : Parts)
	{
		if (Part)
		{
			Part->DestroyComponent();
		}
	}
	Parts.Reset();
	Blockers.Reset();
	TArray<UInstancedStaticMeshComponent*> Comps;
	Comps.SetNumZeroed(Num);
	for (const FPlace& P : Places)
	{
		UStaticMesh* Mesh = Meshes[P.Prop];
		if (!Mesh)
		{
			continue;
		}
		if (!Comps[P.Prop])
		{
			UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			Parts.Add(C);
			C->SetMobility(EComponentMobility::Movable);
			C->SetupAttachment(RootComponent);
			C->SetStaticMesh(Mesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->RegisterComponent();
			Comps[P.Prop] = C;
		}
		const FTransform T(FRotator(0.f, P.Yaw, 0.f), P.At, FVector(P.LengthScale, 1.f, 1.f));
		Comps[P.Prop]->AddInstance(T, true);
		if (P.Prop == FloorLine || P.At.Z > 1.f)
		{
			continue; // walk over the lines, under the upper rack levels
		}
		const FBox B = Mesh->GetBoundingBox().TransformBy(T);
		Blockers.Add(B);
		UBoxComponent* Block = NewObject<UBoxComponent>(this, NAME_None, RF_Transient);
		Parts.Add(Block);
		Block->SetupAttachment(RootComponent);
		Block->SetBoxExtent(Mesh->GetBoundingBox().GetExtent());
		Block->SetCollisionProfileName(TEXT("BlockAll"));
		Block->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		Block->RegisterComponent();
		Block->SetWorldLocationAndRotation(T.TransformPosition(Mesh->GetBoundingBox().GetCenter()), T.GetRotation());
	}
}
