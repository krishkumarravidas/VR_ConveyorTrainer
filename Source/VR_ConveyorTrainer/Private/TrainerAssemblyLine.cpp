#include "TrainerAssemblyLine.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "TrainerLineFlow.h"
#include "TrainerPackingLine.h"
#include "UObject/ConstructorHelpers.h"

namespace Asm
{
	// Heights and offsets in cm. Parts and tools are all modelled in motor coordinates (origin under the motor).
	constexpr float ChuteY = -72.f, TableTop = 90.2f, Pitch = 14.f;
	constexpr float TravelZ = 118.f, ToolTop = 24.f;
	// Robot: stands between the belt and the chute. Tool always points straight down.
	const FVector RobotAt(-38.f, -50.f, 0.f);
	constexpr float TurretZ = 112.f, ShoulderX = 6.f, ShoulderZ = 135.f, UpperLen = 45.f, ForeLen = 45.f, WristDrop = 10.f;
	const float FingerOpen[] = { -0.7f, 0.9f, 1.3f };  // stator is gripped from inside, the others from outside
	constexpr float ZSpeed = 55.f, SlowSpeed = 18.f, SlowZone = 9.f, YSpeed = 75.f;
	const float PartBottom[] = { 1.66f, 1.55f, 11.f }; // lowest point of stator, rotor, cover
	constexpr int32 RowCount = 4;                      // the last one is out of sight in the hood
	constexpr float ScrewR = 4.6f, CoverTop = 12.2f, ScrewLift = 3.2f, DriveTime = 1.5f;
}
using namespace Asm;

ATrainerAssemblyLine::ATrainerAssemblyLine()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	auto Mesh = [](const TCHAR* Name) -> UStaticMesh*
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> F(*FString::Printf(TEXT("/Game/Trainer/Motor/%s.%s"), Name, Name));
		return F.Object;
	};
	PartMeshes = { Mesh(TEXT("SM_Motor_Stator")), Mesh(TEXT("SM_Motor_Rotor")), Mesh(TEXT("SM_Motor_EndCover")) };
	FingerMeshes = { Mesh(TEXT("SM_Robot_FingerStator")), Mesh(TEXT("SM_Robot_FingerRotor")), Mesh(TEXT("SM_Robot_FingerCover")) };
	RobotMeshes = { Mesh(TEXT("SM_Robot_Base")), Mesh(TEXT("SM_Robot_Turret")), Mesh(TEXT("SM_Robot_Upper")), Mesh(TEXT("SM_Robot_Fore")), Mesh(TEXT("SM_Robot_Wrist")), Mesh(TEXT("SM_Robot_Palm")) };
	ChuteMesh = Mesh(TEXT("SM_Asm_Chute"));
	SpindleMesh = Mesh(TEXT("SM_Asm_Spindle"));
	ScrewMesh = Mesh(TEXT("SM_Motor_Screw"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	CubeMesh = Cube.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Dark(TEXT("/Game/ConveyorKit/Meshes/M_Plastic_Black.M_Plastic_Black"));
	SignMaterial = Dark.Object;
}

UStaticMeshComponent* ATrainerAssemblyLine::Add(UStaticMesh* Mesh, const FTransform& World, bool bMovable)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetupAttachment(RootComponent);
	C->RegisterComponent();
	C->SetWorldTransform(World);
	Comps.Add(C);
	return C;
}

void ATrainerAssemblyLine::AddBlocker(const FTransform& Frame, const FVector& Centre, const FVector& Size)
{
	UBoxComponent* B = NewObject<UBoxComponent>(this);
	B->SetupAttachment(RootComponent);
	B->SetBoxExtent(Size * 0.5f);
	B->SetCollisionProfileName(TEXT("BlockAll"));
	// stops people, but never hides a part behind it from the pointer or a fingertip
	B->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	B->SetCanEverAffectNavigation(false);
	B->RegisterComponent();
	B->SetWorldTransform(FTransform(FQuat::Identity, Centre) * Frame);
}

void ATrainerAssemblyLine::AddSign(const FTransform& Frame, const FString& Text)
{
	const FVector At(-42.5f, ChuteY - 7.f, 153.f);
	UStaticMeshComponent* Board = Add(CubeMesh, FTransform(FQuat::Identity, At, FVector(0.62f, 0.02f, 0.14f)) * Frame);
	Board->SetMaterial(0, SignMaterial);
	for (const float Side : { 1.f, -1.f })
	{
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(RootComponent);
		T->SetText(FText::FromString(Text));
		T->SetWorldSize(6.5f);
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetTextRenderColor(FColor(255, 214, 60));
		T->RegisterComponent();
		T->SetWorldTransform(FTransform(FRotator(0.f, 90.f * Side, 0.f), At + FVector(0.f, 1.3f * Side, 0.f)) * Frame);
	}
}

void ATrainerAssemblyLine::Setup(ATrainerLineFlow* InFlow, ATrainerPackingLine* InPacker)
{
	Flow = InFlow;
	Packer = InPacker;
	static const TCHAR* Names[] = { TEXT("1  STATOR"), TEXT("2  ROTOR"), TEXT("3  COVER + SCREWS") };
	const int32 N = FMath::Min(3, InFlow->Gates.Num());
	Stations.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		FStation& S = Stations[i];
		FVector Dir;
		FVector P = InFlow->GetPointAt(InFlow->Gates[i].StopAt, Dir);
		P.Z = 0.f;
		const FQuat Q = FRotator(0.f, Dir.Rotation().Yaw, 0.f).Quaternion();
		// the motor sits a little behind the pallet centre, in the fixture nest
		S.Frame = FTransform(Q, P + Q.RotateVector(FVector(ATrainerPackingLine::MotorOnFixture().X, 0.f, 0.f)));
		S.ChuteZ = TableTop - PartBottom[i];
		S.Z = TravelZ;
		S.ScrewUp = ScrewLift;

		Add(ChuteMesh, S.Frame);
		Add(RobotMeshes[0], FTransform(FQuat::Identity, RobotAt) * S.Frame);
		AddBlocker(S.Frame, RobotAt + FVector(0.f, 0.f, 90.f), FVector(20.f, 17.f, 180.f));
		AddBlocker(S.Frame, FVector(-22.f, ChuteY, 55.f), FVector(62.f, 19.f, 110.f));
		AddSign(S.Frame, Names[i]);
		S.Turret = Add(RobotMeshes[1], S.Frame);
		S.Upper = Add(RobotMeshes[2], S.Frame);
		S.Fore = Add(RobotMeshes[3], S.Frame);
		S.Wrist = Add(RobotMeshes[4], S.Frame);
		S.Palm = Add(RobotMeshes[5], S.Frame);
		for (int32 k = 0; k < 3; ++k)
		{
			S.Fingers.Add(Add(FingerMeshes[i], S.Frame));
		}
		S.Held = Add(PartMeshes[i], S.Frame);
		for (int32 k = 0; k < RowCount; ++k)
		{
			S.Row.Add(Add(PartMeshes[i], S.Frame));
		}
		if (i == 2)
		{
			for (int32 k = 0; k < 4; ++k)
			{
				S.Spindles.Add(Add(SpindleMesh, S.Frame));
				S.Screws.Add(Add(ScrewMesh, S.Frame));
			}
		}
		Pose(S);
	}
}

void ATrainerAssemblyLine::Sound(FName Event, const FStation& S) const
{
	if (Packer.IsValid())
	{
		Packer->OnPackEvent.Broadcast(Event, S.Frame.TransformPosition(FVector(0.f, S.Y, S.Z)));
	}
}

bool ATrainerAssemblyLine::IsStationDone(int32 Gate, int32 Carrier) const
{
	if (!Stations.IsValidIndex(Gate) || !Packer.IsValid())
	{
		return true;
	}
	return Packer->GetStage(Carrier) > Gate && Stations[Gate].Carrier != Carrier;
}

void ATrainerAssemblyLine::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Flow.IsValid() || !Packer.IsValid())
	{
		return;
	}
	if (!bStagesSet)
	{
		// pallets already part-way round when play starts have had the steps they passed
		bStagesSet = true;
		const TArray<float> D = Flow->GetCarrierDistances();
		for (int32 i = 0; i < D.Num(); ++i)
		{
			int32 Stage = 0;
			for (int32 g = 0; g < Stations.Num(); ++g)
			{
				Stage += D[i] > Flow->Gates[g].StopAt + 0.01f ? 1 : 0;
			}
			Packer->SetStage(i, Stage);
		}
	}
	const float Dt = Flow->IsMoving() ? FMath::Min(DeltaSeconds, 0.1f) : 0.f;
	if (Dt <= 0.f)
	{
		return;
	}
	for (int32 i = 0; i < Stations.Num(); ++i)
	{
		UpdateStation(i, Dt);
		Pose(Stations[i]);
	}
}

void ATrainerAssemblyLine::UpdateStation(int32 Index, float Dt)
{
	FStation& S = Stations[Index];
	auto MoveY = [&](float To) { S.Y = FMath::FInterpConstantTo(S.Y, To, Dt, YSpeed); return FMath::IsNearlyEqual(S.Y, To, 0.02f); };
	auto MoveZ = [&](float To)
	{
		const bool bSlow = To < S.Z && S.Z - To < SlowZone;
		S.Z = FMath::FInterpConstantTo(S.Z, To, Dt, bSlow ? SlowSpeed : ZSpeed);
		return FMath::IsNearlyEqual(S.Z, To, 0.02f);
	};
	auto Go = [&](EHead To) { S.State = To; S.T = 0.f; };

	// the row in the chute moves up after a part is taken
	if (S.RowShift >= 0.f)
	{
		S.RowShift += Dt / 0.7f;
		if (S.RowShift >= 1.f)
		{
			S.RowShift = -1.f;
			S.Row[0]->SetVisibility(true);
		}
	}

	switch (S.State)
	{
	case EHead::ToChute:
		if (MoveY(ChuteY) && S.RowShift < 0.f)
		{
			S.ScrewUp = ScrewLift;
			S.bScrews = true;
			Go(EHead::LowerPick);
		}
		break;
	case EHead::LowerPick:
		if (MoveZ(S.ChuteZ)) { Go(EHead::Grip); }
		break;
	case EHead::Grip:
		S.T += Dt;
		S.Open = FMath::Clamp(1.f - S.T / 0.35f, 0.f, 1.f);
		if (S.T >= 0.4f)
		{
			S.bHolding = true;
			S.Row[0]->SetVisibility(false);
			Go(EHead::RaisePick);
		}
		break;
	case EHead::RaisePick:
		if (MoveZ(TravelZ))
		{
			S.RowShift = 0.f;
			Go(EHead::ToLine);
		}
		break;
	case EHead::ToLine:
		if (MoveY(0.f)) { Go(EHead::Wait); }
		break;
	case EHead::Wait:
	{
		const int32 C = Flow->Gates[Index].Holding;
		if (C != INDEX_NONE && Packer->GetStage(C) == Index)
		{
			S.Carrier = C;
			Go(EHead::LowerFit);
		}
		break;
	}
	case EHead::LowerFit:
	{
		const FVector Seat = S.Frame.InverseTransformPosition(Packer->GetMotorTransform(S.Carrier).GetLocation());
		if (MoveZ(Seat.Z))
		{
			Sound(TEXT("Fit"), S);
			if (Index == 2) { Sound(TEXT("Screws"), S); Go(EHead::Drive); }
			else { Go(EHead::Release); }
		}
		break;
	}
	case EHead::Drive:
		S.T += Dt;
		S.ScrewUp = ScrewLift * (1.f - FMath::Clamp(S.T / DriveTime, 0.f, 1.f));
		S.Spin = FMath::Fmod(S.Spin + 900.f * Dt, 360.f);
		if (S.T >= DriveTime) { Go(EHead::Release); }
		break;
	case EHead::Release:
		S.T += Dt;
		S.Open = FMath::Clamp(S.T / 0.35f, 0.f, 1.f);
		if (S.T >= 0.4f)
		{
			// from here the part belongs to the pallet
			S.bHolding = false;
			S.bScrews = false;
			Packer->SetStage(S.Carrier, Index + 1);
			MotorsBuilt += Index == 2 ? 1 : 0;
			Go(EHead::RaiseFit);
		}
		break;
	case EHead::RaiseFit:
		if (MoveZ(TravelZ))
		{
			S.Carrier = INDEX_NONE;
			Go(EHead::ToChute);
		}
		break;
	}
}

void ATrainerAssemblyLine::Pose(FStation& S)
{
	auto At = [&S](float X, float Y, float Z, float Yaw = 0.f) { return FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, Y, Z)) * S.Frame; };

	// arm: turn the turret to the tool, then a two-link solve (elbow up) to the wrist; the wrist keeps the hand vertical
	const float Dx = -RobotAt.X, Dy = S.Y - RobotAt.Y;
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx));
	const float R = FMath::Sqrt(Dx * Dx + Dy * Dy) - ShoulderX;
	const float H = S.Z + ToolTop + WristDrop - ShoulderZ;
	const float D = FMath::Min(FMath::Sqrt(R * R + H * H), UpperLen + ForeLen - 0.1f);
	const float Aim = FMath::Atan2(H, R);
	const float InA = FMath::Acos(FMath::Clamp((UpperLen * UpperLen + D * D - ForeLen * ForeLen) / (2.f * UpperLen * D), -1.f, 1.f));
	const float A1 = Aim + InA;
	const float Ex = UpperLen * FMath::Cos(A1), Ez = UpperLen * FMath::Sin(A1);
	const float A2 = FMath::Atan2(H - Ez, R - Ex);
	const FTransform Turn = FTransform(FRotator(0.f, Yaw, 0.f), RobotAt) * S.Frame;
	auto Link = [&Turn](float X, float Z, float Tilt) { return FTransform(FRotator(FMath::RadiansToDegrees(Tilt), 0.f, 0.f), FVector(X, 0.f, Z)) * Turn; };
	S.Turret->SetWorldTransform(Link(0.f, TurretZ, 0.f));
	S.Upper->SetWorldTransform(Link(ShoulderX, ShoulderZ, A1));
	S.Fore->SetWorldTransform(Link(ShoulderX + Ex, ShoulderZ + Ez, A2));
	S.Wrist->SetWorldTransform(Link(ShoulderX + R, ShoulderZ + H, 0.f));
	S.Palm->SetWorldTransform(At(0.f, S.Y, S.Z));
	const int32 Kind = UE_PTRDIFF_TO_INT32(&S - Stations.GetData());
	for (int32 k = 0; k < S.Fingers.Num(); ++k)
	{
		const float A = 120.f * k, Out = FingerOpen[Kind] * S.Open;
		S.Fingers[k]->SetWorldTransform(At(Out * FMath::Cos(FMath::DegreesToRadians(A)), S.Y + Out * FMath::Sin(FMath::DegreesToRadians(A)), S.Z, A));
	}
	S.Held->SetWorldTransform(At(0.f, S.Y, S.Z));
	S.Held->SetVisibility(S.bHolding);
	const float Shift = FMath::SmoothStep(0.f, 1.f, FMath::Max(S.RowShift, 0.f)) * Pitch;
	for (int32 k = 0; k < S.Row.Num(); ++k)
	{
		S.Row[k]->SetWorldTransform(At(-Pitch * k + Shift, ChuteY, S.ChuteZ));
	}
	for (int32 k = 0; k < S.Spindles.Num(); ++k)
	{
		const float A = FMath::DegreesToRadians(45.f + 90.f * k);
		const FTransform T = At(ScrewR * FMath::Cos(A), S.Y + ScrewR * FMath::Sin(A), S.Z + CoverTop + S.ScrewUp, S.Spin);
		S.Spindles[k]->SetWorldTransform(T);
		S.Screws[k]->SetWorldTransform(T);
		S.Screws[k]->SetVisibility(S.bScrews);
	}
}

FString ATrainerAssemblyLine::GetDebugState() const
{
	static const TCHAR* HN[] = { TEXT("ToChute"), TEXT("LowerPick"), TEXT("Grip"), TEXT("RaisePick"), TEXT("ToLine"), TEXT("Wait"), TEXT("LowerFit"), TEXT("Drive"), TEXT("Release"), TEXT("RaiseFit") };
	FString Out;
	for (const FStation& S : Stations)
	{
		Out += FString::Printf(TEXT("%s "), HN[int32(S.State)]);
	}
	Out += TEXT("|");
	if (Flow.IsValid() && Packer.IsValid())
	{
		for (int32 i = 0; i < Flow->Carriers.Num(); ++i)
		{
			Out += FString::Printf(TEXT(" %d"), Packer->GetStage(i));
		}
	}
	return Out;
}
