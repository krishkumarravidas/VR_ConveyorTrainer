#include "TrainerLineFlow.h"
#include "TrainerProcedureManager.h"
#include "TrainerPartActor.h"
#include "TrainerAssemblyLine.h"
#include "TrainerPackingLine.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"
#include "Algo/BinarySearch.h"

namespace
{
	const FName NStation(TEXT("Station"));
	const float FallSeconds = 0.6f;
}

ATrainerLineFlow::ATrainerLineFlow()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ATrainerLineFlow::BuildPath()
{
	Cum.Reset();
	float Acc = 0.f;
	for (int32 i = 0; i < Path.Num(); ++i)
	{
		if (i > 0)
		{
			Acc += FVector::Dist(Path[i - 1], Path[i]);
		}
		Cum.Add(Acc);
	}
}

FVector ATrainerLineFlow::PointAt(float S, FVector* OutDir) const
{
	if (Path.Num() < 2)
	{
		if (OutDir) { *OutDir = FVector::ForwardVector; }
		return Path.Num() ? Path[0] : GetActorLocation();
	}
	S = FMath::Clamp(S, 0.f, Cum.Last());
	int32 Hi = Algo::LowerBound(Cum, S);
	Hi = FMath::Clamp(Hi, 1, Cum.Num() - 1);
	const int32 Lo = Hi - 1;
	const float Len = FMath::Max(Cum[Hi] - Cum[Lo], KINDA_SMALL_NUMBER);
	const float A = (S - Cum[Lo]) / Len;
	if (OutDir)
	{
		// Smooth heading: look a little ahead and behind so pallets turn evenly round the curve.
		const FVector Ahead = PointAt(FMath::Min(S + 6.f, Cum.Last()));
		const FVector Behind = PointAt(FMath::Max(S - 6.f, 0.f));
		FVector D = Ahead - Behind;
		D.Z = 0.f;
		*OutDir = D.GetSafeNormal(KINDA_SMALL_NUMBER, (Path[Hi] - Path[Lo]).GetSafeNormal2D());
	}
	return FMath::Lerp(Path[Lo], Path[Hi], A);
}

float ATrainerLineFlow::Project(const FVector& P) const
{
	float Best = TNumericLimits<float>::Max();
	float BestS = 0.f;
	for (int32 i = 1; i < Path.Num(); ++i)
	{
		const FVector A = Path[i - 1], B = Path[i];
		const FVector AB = B - A;
		const float L2 = FMath::Max(AB.SizeSquared2D(), KINDA_SMALL_NUMBER);
		const float T = FMath::Clamp(FVector::DotProduct(FVector(P.X - A.X, P.Y - A.Y, 0.f), FVector(AB.X, AB.Y, 0.f)) / L2, 0.f, 1.f);
		const FVector Q = A + AB * T;
		const float D = FVector::DistSquared2D(Q, P);
		if (D < Best)
		{
			Best = D;
			BestS = Cum[i - 1] + T * (Cum[i] - Cum[i - 1]);
		}
	}
	return BestS;
}

void ATrainerLineFlow::BeginPlay()
{
	Super::BeginPlay();
	BuildPath();
	for (TActorIterator<ATrainerProcedureManager> It(GetWorld()); It; ++It)
	{
		Manager = *It;
		break;
	}
	for (TActorIterator<ATrainerPackingLine> It(GetWorld()); It; ++It)
	{
		Packer = *It;
		break;
	}

	auto MakeMovable = [](AActor* A)
	{
		if (A)
		{
			if (USceneComponent* R = A->GetRootComponent())
			{
				R->SetMobility(EComponentMobility::Movable);
			}
		}
	};

	// Carriers: where they sit now on the path, riders' offsets.
	Runs.SetNum(Carriers.Num());
	for (int32 i = 0; i < Carriers.Num(); ++i)
	{
		FRun& R = Runs[i];
		AActor* P = Carriers[i].Pallet;
		if (!P)
		{
			continue;
		}
		MakeMovable(P);
		const FTransform PT = P->GetActorTransform();
		for (AActor* Rd : Carriers[i].Riders)
		{
			MakeMovable(Rd);
			R.RiderOffsets.Add(Rd ? Rd->GetActorTransform().GetRelativeTransform(PT) : FTransform::Identity);
			if (Rd)
			{
				Rd->SetActorEnableCollision(false);
			}
		}
		R.S = Project(P->GetActorLocation());
		R.BaseZOffset = P->GetActorLocation().Z - PointAt(R.S).Z;
		R.State = EState::OnLine;
	}
	// Keep them apart if the layout put two too close (front ones keep their place).
	TArray<int32> Order;
	for (int32 i = 0; i < Runs.Num(); ++i) { Order.Add(i); }
	Order.Sort([this](int32 A, int32 B) { return Runs[A].S > Runs[B].S; });
	for (int32 k = 1; k < Order.Num(); ++k)
	{
		FRun& R = Runs[Order[k]];
		R.S = FMath::Min(R.S, Runs[Order[k - 1]].S - (PalletLength + MinGap));
		if (R.S < 0.f)
		{
			R.State = EState::Queued;
			SetCarrierHidden(Order[k], true);
		}
	}

	for (FTrainerSpinner& Sp : Spinners)
	{
		MakeMovable(Sp.Actor);
	}
	for (FTrainerStopGate& G : Gates)
	{
		MakeMovable(G.Arm);
		G.Open = 0.f;
		if (G.Arm)
		{
			G.Arm->SetActorRotation(G.ClosedRotation);
		}
	}

	// Belts: swap the rubber for the moving-rib material.
	if (BeltMaterial)
	{
		for (int32 b = 0; b < Belts.Num(); ++b)
		{
			UStaticMeshComponent* M = Belts[b] ? Belts[b]->FindComponentByClass<UStaticMeshComponent>() : nullptr;
			if (!M)
			{
				BeltMIDs.Add(nullptr);
				continue;
			}
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BeltMaterial, this);
			for (int32 s = 0; s < M->GetNumMaterials(); ++s)
			{
				const UMaterialInterface* Old = M->GetMaterial(s);
				const FString N = Old ? Old->GetName() : FString();
				if (N.Contains(TEXT("Belt_Rubber")) || N.Contains(TEXT("Belt_Return")))
				{
					M->SetMaterial(s, MID);
				}
			}
			BeltMIDs.Add(MID);
		}
	}

	// The manager used to spin the rollers itself; the flow does it now with the right speeds.
	for (int32 i = 0; i < Runs.Num(); ++i)
	{
		if (Runs[i].State == EState::OnLine)
		{
			FVector Dir;
			const FVector L = PointAt(Runs[i].S, &Dir);
			Place(i, L + FVector(0, 0, Runs[i].BaseZOffset), Dir.Rotation());
		}
	}

	// The motor assembly stations stand at the stop gates.
	if (Packer.IsValid() && Gates.Num() > 0)
	{
		for (TActorIterator<ATrainerAssemblyLine> It(GetWorld()); It; ++It)
		{
			Assembler = *It;
			break;
		}
		if (!Assembler.IsValid())
		{
			Assembler = GetWorld()->SpawnActor<ATrainerAssemblyLine>();
		}
		if (Assembler.IsValid())
		{
			Assembler->Setup(this, Packer.Get());
		}
	}
}

bool ATrainerLineFlow::PartFault(FName PartId) const
{
	const ATrainerPartActor* P = Manager.IsValid() ? Manager->FindPart(PartId) : nullptr;
	return P && P->IsFaultActive();
}

bool ATrainerLineFlow::InSection(float S, FName Name) const
{
	for (const FTrainerFlowSection& Sec : Sections)
	{
		if (Sec.Name == Name && S >= Sec.Start && S < Sec.End)
		{
			return true;
		}
	}
	return false;
}

float ATrainerLineFlow::SectionFactor(float S) const
{
	if (InSection(S, NStation) && PartFault(TEXT("Motor")))
	{
		return OverloadSpeedFactor;
	}
	return 1.f;
}

void ATrainerLineFlow::Place(int32 i, const FVector& Loc, const FRotator& Rot)
{
	AActor* P = Carriers[i].Pallet;
	if (!P)
	{
		return;
	}
	const FTransform PT(Rot, Loc, P->GetActorScale3D());
	P->SetActorTransform(PT, false, nullptr, ETeleportType::TeleportPhysics);
	const FRun& R = Runs[i];
	for (int32 k = 0; k < Carriers[i].Riders.Num(); ++k)
	{
		if (AActor* Rd = Carriers[i].Riders[k])
		{
			Rd->SetActorTransform(R.RiderOffsets[k] * PT, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
}

void ATrainerLineFlow::SetCarrierHidden(int32 i, bool bHide)
{
	if (AActor* P = Carriers[i].Pallet)
	{
		P->SetActorHiddenInGame(bHide);
		P->SetActorEnableCollision(!bHide);
	}
	for (AActor* Rd : Carriers[i].Riders)
	{
		if (Rd)
		{
			Rd->SetActorHiddenInGame(bHide);
		}
	}
}

TArray<float> ATrainerLineFlow::GetCarrierDistances() const
{
	TArray<float> Out;
	for (const FRun& R : Runs)
	{
		Out.Add(R.State == EState::OnLine ? R.S : (R.State == EState::Queued ? -1.f : -2.f));
	}
	return Out;
}

void ATrainerLineFlow::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Path.Num() < 2)
	{
		return;
	}
	bMoving = !Manager.IsValid() || Manager->IsLineRunning();
	const float Len = Cum.Last();
	const float Pitch = PalletLength + MinGap;

	// ---- pallets on the line, front first
	TArray<int32> Order;
	for (int32 i = 0; i < Runs.Num(); ++i)
	{
		if (Runs[i].State == EState::OnLine && Carriers[i].Pallet)
		{
			Order.Add(i);
		}
	}
	Order.Sort([this](int32 A, int32 B) { return Runs[A].S > Runs[B].S; });

	int32 InBinOrFalling = 0;
	for (const FRun& R : Runs)
	{
		InBinOrFalling += (R.State == EState::InBin || R.State == EState::Falling) ? 1 : 0;
	}

	// Gate state first (who is held, who is let go).
	for (FTrainerStopGate& G : Gates)
	{
		if (G.Holding != INDEX_NONE && bMoving)
		{
			G.HeldFor += Dt;
			// a station keeps its pallet until the part is fitted
			const int32 GateIndex = UE_PTRDIFF_TO_INT32(&G - Gates.GetData());
			if (G.HeldFor >= G.DwellSeconds && (!Assembler.IsValid() || Assembler->IsStationDone(GateIndex, G.Holding)))
			{
				G.Releasing = G.Holding;
				G.Holding = INDEX_NONE;
				OnGateOpened.Broadcast(G.Arm ? G.Arm->GetActorLocation() : GetActorLocation());
			}
		}
		if (G.Releasing != INDEX_NONE)
		{
			const FRun& R = Runs[G.Releasing];
			if (R.State != EState::OnLine || R.S > G.StopAt + PalletLength + 2.f)
			{
				G.Releasing = INDEX_NONE;
			}
		}
		const float Goal = (G.Releasing != INDEX_NONE) ? 1.f : 0.f;
		if (bMoving || Goal < G.Open)
		{
			G.Open = FMath::FInterpConstantTo(G.Open, Goal, Dt, 3.5f);
		}
		if (G.Arm)
		{
			G.Arm->SetActorRotation(FQuat::Slerp(G.ClosedRotation.Quaternion(), G.OpenRotation.Quaternion(), FMath::SmoothStep(0.f, 1.f, G.Open)));
		}
	}

	const bool bPEHold = PhotoEyeHoldAt >= 0.f && PartFault(TEXT("PE2"));
	const bool bRollerHold = SeizedRollerHoldAt >= 0.f && PartFault(TEXT("Roller6"));

	float AheadS = TNumericLimits<float>::Max();
	for (int32 i : Order)
	{
		FRun& R = Runs[i];
		float Limit = AheadS - Pitch;
		for (FTrainerStopGate& G : Gates)
		{
			if (R.S <= G.StopAt + 0.01f)
			{
				const bool bLetThrough = (G.Releasing == i && G.Open > 0.75f);
				if (!bLetThrough)
				{
					Limit = FMath::Min(Limit, G.StopAt);
					if (R.S >= G.StopAt - 0.5f && G.Holding == INDEX_NONE && G.Releasing != i)
					{
						G.Holding = i;
						G.HeldFor = 0.f;
					}
				}
			}
		}
		if (bPEHold && R.S <= PhotoEyeHoldAt)
		{
			Limit = FMath::Min(Limit, PhotoEyeHoldAt);
		}
		if (bRollerHold && R.S <= SeizedRollerHoldAt)
		{
			Limit = FMath::Min(Limit, SeizedRollerHoldAt);
		}
		// Off the end only when the bin has room.
		bool bBinRoom = InBinOrFalling < BinCapacity;
		// With a packing cell, the pallet waits at the end until its part has been lifted off.
		if (Packer.IsValid() && R.S >= Len - 0.6f && !Packer->ReleaseAtEnd(i))
		{
			bBinRoom = false;
		}
		if (!bBinRoom)
		{
			Limit = FMath::Min(Limit, Len);
		}

		if (bMoving)
		{
			const float Step = Speed * SectionFactor(R.S) * Dt;
			R.S = FMath::Max(R.S, FMath::Min(R.S + Step, Limit));
		}
		if (R.S >= Len && bBinRoom)
		{
			// Tip off the outfeed into the bin.
			FVector Dir;
			R.FallFrom = PointAt(Len, &Dir) + FVector(0, 0, R.BaseZOffset);
			R.FallYaw = Dir.Rotation().Yaw;
			R.State = EState::Falling;
			R.T = 0.f;
			R.Slot = NextSlot++;
			++InBinOrFalling;
			continue;
		}
		FVector Dir;
		const FVector L = PointAt(R.S, &Dir);
		Place(i, L + FVector(0, 0, R.BaseZOffset), Dir.Rotation());
		AheadS = R.S;
	}

	// ---- falling into the bin / resting in it
	int32 InBin = 0;
	for (int32 i = 0; i < Runs.Num(); ++i)
	{
		FRun& R = Runs[i];
		if (R.State == EState::Falling)
		{
			R.T += Dt;
			const float A = FMath::Clamp(R.T / FallSeconds, 0.f, 1.f);
			const FVector To = BinFloor + FVector(0, 0, R.Slot * StackHeight);
			FVector P = FMath::Lerp(R.FallFrom, To, A);
			P.Z = FMath::Lerp(R.FallFrom.Z, To.Z, A * A) + 6.f * FMath::Sin(A * PI) * (1.f - A);
			const float Tilt = 28.f * FMath::Sin(A * PI);
			Place(i, P, FRotator(-Tilt, R.FallYaw + 8.f * A * (R.Slot % 2 ? -1.f : 1.f), 0.f));
			if (A >= 1.f)
			{
				R.State = EState::InBin;
				++Finished;
				OnPalletLanded.Broadcast(P);
			}
		}
		if (R.State == EState::InBin)
		{
			++InBin;
		}
	}

	// ---- full bin: emptied, pallets go back to the infeed queue
	if (InBin >= BinCapacity)
	{
		BinFullFor += Dt;
		if (BinFullFor >= EmptyBinAfter)
		{
			for (int32 i = 0; i < Runs.Num(); ++i)
			{
				if (Runs[i].State == EState::InBin)
				{
					Runs[i].State = EState::Queued;
					SetCarrierHidden(i, true);
				}
			}
			NextSlot = 0;
			BinFullFor = 0.f;
		}
	}
	else
	{
		BinFullFor = 0.f;
	}

	// ---- feed a queued pallet on when the infeed is clear
	if (bMoving)
	{
		float Last = TNumericLimits<float>::Max();
		for (const FRun& R : Runs)
		{
			if (R.State == EState::OnLine)
			{
				Last = FMath::Min(Last, R.S);
			}
		}
		if (Last >= Pitch)
		{
			for (int32 i = 0; i < Runs.Num(); ++i)
			{
				if (Runs[i].State == EState::Queued && Carriers[i].Pallet)
				{
					Runs[i].State = EState::OnLine;
					Runs[i].S = 0.f;
					SetCarrierHidden(i, false);
					FVector Dir;
					const FVector L = PointAt(0.f, &Dir);
					Place(i, L + FVector(0, 0, Runs[i].BaseZOffset), Dir.Rotation());
					break;
				}
			}
		}
	}

	UpdateSpinners(Dt);
	UpdateBelts(Dt);
}

void ATrainerLineFlow::UpdateSpinners(float Dt)
{
	if (!bMoving)
	{
		return;
	}
	TArray<ATrainerPartActor*> Parts;
	if (Manager.IsValid())
	{
		for (TActorIterator<ATrainerPartActor> It(GetWorld()); It; ++It)
		{
			if (It->IsFaultActive())
			{
				Parts.Add(*It);
			}
		}
	}
	const bool bOverload = PartFault(TEXT("Motor"));
	for (const FTrainerSpinner& Sp : Spinners)
	{
		if (!Sp.Actor || Sp.Radius <= 0.f)
		{
			continue;
		}
		bool bBlocked = false;
		for (const ATrainerPartActor* P : Parts)
		{
			if (P->IsSpinBlocked(Sp.Actor))
			{
				bBlocked = true;
				break;
			}
		}
		if (bBlocked)
		{
			continue;
		}
		const float F = (bOverload && Sp.Section == NStation) ? OverloadSpeedFactor : 1.f;
		const float Deg = FMath::RadiansToDegrees(Speed * F / Sp.Radius) * Dt * Sp.Direction;
		// Negative pitch rolls the top of the roller towards its local +X.
		Sp.Actor->AddActorLocalRotation(FRotator(-Deg, 0.f, 0.f));
	}
}

void ATrainerLineFlow::UpdateBelts(float Dt)
{
	const bool bOverload = PartFault(TEXT("Motor"));
	for (int32 b = 0; b < BeltMIDs.Num(); ++b)
	{
		const FName Sec = BeltSections.IsValidIndex(b) ? BeltSections[b] : NAME_None;
		float& T = SectionTravel.FindOrAdd(Sec);
		if (bMoving)
		{
			T += Speed * ((bOverload && Sec == NStation) ? OverloadSpeedFactor : 1.f) * Dt;
		}
	}
	for (int32 b = 0; b < BeltMIDs.Num(); ++b)
	{
		if (UMaterialInstanceDynamic* MID = BeltMIDs[b])
		{
			const FName Sec = BeltSections.IsValidIndex(b) ? BeltSections[b] : NAME_None;
			// Wrap to keep float precision (the rib pattern repeats every few cm).
			MID->SetScalarParameterValue(TEXT("BeltTravel"), FMath::Fmod(SectionTravel.FindRef(Sec), 600.f));
		}
	}
}
