// CONTACT - ContactSystems: hinged building door with shotgun breach physics.

#include "ContactInteractiveDoor.h"
#include "ContactMeshKit.h"
#include "ContactAudio.h"
#include "ContactDestruction.h"
#include "ContactFx.h"
#include "ContactTerrain.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

AContactInteractiveDoor::AContactInteractiveDoor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(20.f);
	Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
	SetRootComponent(Hinge);
	Leaf = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Leaf"));
	Leaf->SetupAttachment(Hinge);
	Leaf->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Leaf->SetCollisionResponseToAllChannels(ECR_Block);
	Leaf->SetGenerateOverlapEvents(false);
	Leaf->bUseComplexAsSimpleCollision = true;
}

void AContactInteractiveDoor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactInteractiveDoor, bOpen);
	DOREPLIFETIME(AContactInteractiveDoor, bDetached);
	DOREPLIFETIME(AContactInteractiveDoor, LeafW);
	DOREPLIFETIME(AContactInteractiveDoor, LeafH);
	DOREPLIFETIME(AContactInteractiveDoor, LeafT);
}

AContactInteractiveDoor* AContactInteractiveDoor::Spawn(UWorld* World, const FTransform& HingeWorld, float LeafWidthCm, float LeafHeightCm, float LeafThickCm, AActor* InOwner)
{
	if (!World || World->GetNetMode() == NM_Client) { return nullptr; }
	AContactInteractiveDoor* Door = World->SpawnActorDeferred<AContactInteractiveDoor>(StaticClass(), HingeWorld, InOwner, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Door) { return nullptr; }
	Door->LeafW = FMath::Max(40.f, LeafWidthCm);
	Door->LeafH = FMath::Max(120.f, LeafHeightCm);
	Door->LeafT = FMath::Max(3.f, LeafThickCm);
	Door->ClosedYaw = 0.f;
	Door->OpenYaw = -95.f;
	Door->FinishSpawning(HingeWorld);
	Door->RebuildLeaf();
	return Door;
}

void AContactInteractiveDoor::BeginPlay()
{
	Super::BeginPlay();
	if (Leaf && Leaf->GetNumSections() == 0) { RebuildLeaf(); }
	if (bDetached)
	{
		DetachLocal(GetActorLocation(), GetActorForwardVector(), 0.f, false);
		return;
	}
	CurrentYawDeg = bOpen ? OpenYaw : ClosedYaw;
	TargetYawDeg = CurrentYawDeg;
	ApplyYawDeg(CurrentYawDeg);
}

void AContactInteractiveDoor::RebuildLeaf()
{
	if (!Leaf) { return; }
	Leaf->ClearAllMeshSections();
	FContactMeshKit Kit;
	FContactMeshSection& Wood = Kit.Section(TEXT("Wood"));
	Wood.MaterialName = TEXT("Wood");
	FContactMeshSection& Paint = Kit.Section(TEXT("Obj_Paint"));
	Paint.MaterialName = TEXT("Obj_Paint");
	FContactMeshSection& Metal = Kit.Section(TEXT("Metal"));
	Metal.MaterialName = TEXT("Metal");
	// Leaf extends +Y from the hinge; thickness along X; height Z. Bottom of leaf on the hinge Z.
	const FVector Centre(0.f, LeafW * 0.5f, LeafH * 0.5f);
	Wood.AddBox(FTransform(Centre), FVector(LeafT * 0.5f, LeafW * 0.5f, LeafH * 0.5f));
	Paint.AddBox(FTransform(Centre + FVector(LeafT * 0.55f, -LeafW * 0.08f, LeafH * 0.12f)), FVector(1.2f, LeafW * 0.28f, LeafH * 0.22f));
	Paint.AddBox(FTransform(Centre + FVector(LeafT * 0.55f, -LeafW * 0.08f, -LeafH * 0.18f)), FVector(1.2f, LeafW * 0.28f, LeafH * 0.22f));
	Metal.AddBox(FTransform(Centre + FVector(LeafT * 0.7f, LeafW * 0.35f, 0.f)), FVector(2.f, 2.5f, 8.f));
	Kit.Build(Leaf, true);
	if (UPhysicalMaterial* PM = ContactMaterials::PhysicalFor(EContactSurface::Wood))
	{
		Leaf->BodyInstance.SetPhysMaterialOverride(PM);
	}
}

FVector AContactInteractiveDoor::GetHandleLocation() const
{
	if (Leaf)
	{
		return Leaf->GetComponentTransform().TransformPosition(FVector(0.f, LeafW * 0.85f, LeafH * 0.5f));
	}
	return GetActorTransform().TransformPosition(FVector(0.f, LeafW * 0.85f, LeafH * 0.5f));
}

AContactInteractiveDoor* AContactInteractiveDoor::FindNearest(const UWorld* World, const FVector& From, float MaxDistCm)
{
	if (!World) { return nullptr; }
	AContactInteractiveDoor* Best = nullptr;
	float BestD = MaxDistCm;
	for (TActorIterator<AContactInteractiveDoor> It(World); It; ++It)
	{
		if (It->IsDetached()) { continue; }
		const float D = FVector::Dist(From, It->GetHandleLocation());
		if (D < BestD) { BestD = D; Best = *It; }
	}
	return Best;
}

void AContactInteractiveDoor::ServerToggle()
{
	if (!HasAuthority() || bDetached) { return; }
	bFreeSwinging = false;
	AngularVelDegS = 0.f;
	bOpen = !bOpen;
	OnRep_Open();
}

void AContactInteractiveDoor::OnRep_Open()
{
	bFreeSwinging = false;
	AngularVelDegS = 0.f;
	TargetYawDeg = bOpen ? OpenYaw : ClosedYaw;
	if (GetNetMode() != NM_DedicatedServer)
	{
		if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld()))
		{
			A->PlayAt(ContactAudio::ESound::Footstep, GetHandleLocation(), 0.55f, EContactSurface::Wood, false, bOpen ? 1.05f : 0.9f);
		}
	}
}

void AContactInteractiveDoor::OnRep_Detached()
{
	if (bDetached && Leaf && Leaf->IsVisible())
	{
		DetachLocal(GetActorLocation(), GetActorForwardVector(), 0.f, false);
	}
}

void AContactInteractiveDoor::ApplyYawDeg(float YawDeg)
{
	// Rotate Leaf relative to Hinge (RootComponent) so the actor preserves the building's world orientation.
	if (Leaf) { Leaf->SetRelativeRotation(FRotator(0.f, YawDeg, 0.f)); }
}

bool AContactInteractiveDoor::ApplyShotImpact(const FVector& HitPoint, const FVector& HitDir, float EnergyJ, bool bShotgun)
{
	if (!HasAuthority() || bDetached || !Leaf || EnergyJ <= 1.f) { return false; }

	const FVector LocalHit = Leaf->GetComponentTransform().InverseTransformPosition(HitPoint);
	const float U = FMath::Clamp(static_cast<float>(LocalHit.Y) / FMath::Max(LeafW, 1.f), 0.f, 1.f);
	const float Eff = EnergyJ * (bShotgun ? 2.25f : 1.0f);

	TotalDamage += Eff;
	if (U > 0.55f) { LockDamage += Eff * (0.65f + 0.85f * U); }
	if (U < 0.42f) { HingeDamage += Eff * (1.25f - U); }

	bHasPendingBurst = true;
	bPendingShotgun |= bShotgun;
	PendingEnergyJ += Eff;
	PendingWeightedPoint += HitPoint * Eff;
	PendingWeightedDir += HitDir.GetSafeNormal() * Eff;

	const bool bRipNow = (HingeDamage >= 2600.f) || (TotalDamage >= 5200.f) || (bShotgun && LockDamage >= 4600.f);
	if (bRipNow)
	{
		bPendingDetach = true;
		// Disable collision right away so remaining shotgun pellets in this spread punch straight into the room.
		Leaf->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return true;
	}
	return false;
}

void AContactInteractiveDoor::ApplyBlast(const FVector& Center, float RadiusCm, float EnergyJ)
{
	if (!HasAuthority() || bDetached || !Leaf || RadiusCm <= 1.f) { return; }
	const FVector DoorMid = Leaf->GetComponentTransform().TransformPosition(FVector(0.f, LeafW * 0.5f, LeafH * 0.5f));
	const FVector Delta = DoorMid - Center;
	const float Dist = static_cast<float>(Delta.Size());
	if (Dist > RadiusCm) { return; }
	const FVector Dir = Delta.GetSafeNormal().IsNearlyZero() ? GetActorForwardVector() : Delta.GetSafeNormal();
	const float Falloff = FMath::Square(1.f - Dist / RadiusCm);
	bDetached = true;
	MulticastDetach(DoorMid, Dir, FMath::Clamp(EnergyJ * 0.008f * Falloff, 3500.f, 18000.f));
}

void AContactInteractiveDoor::FlushPendingBurst()
{
	if (!bHasPendingBurst || bDetached || !Leaf || !Hinge) { return; }
	const float Eff = FMath::Max(PendingEnergyJ, 1.f);
	const FVector HitPoint = PendingWeightedPoint / Eff;
	const FVector HitDir = PendingWeightedDir.GetSafeNormal().IsNearlyZero() ? GetActorForwardVector() : PendingWeightedDir.GetSafeNormal();
	const bool bShotgun = bPendingShotgun;
	const bool bDetach = bPendingDetach;

	bHasPendingBurst = false;
	bPendingShotgun = false;
	bPendingDetach = false;
	PendingEnergyJ = 0.f;
	PendingWeightedPoint = FVector::ZeroVector;
	PendingWeightedDir = FVector::ZeroVector;

	if (bDetach)
	{
		bDetached = true;
		MulticastDetach(HitPoint, HitDir, Eff);
		return;
	}

	const bool bBreakLatch = (LockDamage >= 1500.f) || (TotalDamage >= 2200.f);
	if (bBreakLatch || bFreeSwinging || bOpen)
	{
		const FVector LocalHit = Leaf->GetComponentTransform().InverseTransformPosition(HitPoint);
		const float Lever = FMath::Clamp(static_cast<float>(LocalHit.Y) / FMath::Max(LeafW, 1.f), 0.28f, 1.0f);
		const FVector LeafLocalDir = Leaf->GetComponentTransform().InverseTransformVectorNoScale(HitDir);
		// Pushing +X on a +Y leaf swings it toward negative Yaw (inward); -X swings outward.
		const float Sign = LeafLocalDir.X >= 0.f ? -1.f : 1.f;
		const float Strength = FMath::Clamp(Eff * (bShotgun ? 0.24f : 0.14f), 260.f, 1180.f);
		const float KickVel = Sign * Strength * (0.45f + 0.80f * Lever);
		bOpen = true;
		MulticastKick(HitPoint, HitDir, KickVel, Eff, bShotgun);
	}
	else if (bShotgun)
	{
		// Glancing / distant shotgun pellets still rattle the door and chip splinters off.
		MulticastKick(HitPoint, HitDir, -95.f, Eff, true);
	}
}

void AContactInteractiveDoor::MulticastKick_Implementation(FVector_NetQuantize HitPoint, FVector_NetQuantizeNormal HitDir, float KickAngularVelDegS, float BurstEnergyJ, bool bShotgun)
{
	if (bDetached) { return; }
	const bool bRealBreach = FMath::Abs(KickAngularVelDegS) > 160.f;
	if (bRealBreach)
	{
		bFreeSwinging = true;
		AngularVelDegS = FMath::Clamp(AngularVelDegS + KickAngularVelDegS, -1350.f, 1350.f);
	}

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	const FVector Pt(HitPoint), Dir(HitDir);
	if (bRealBreach || bShotgun)
	{
		const int32 Splinters = bRealBreach ? FMath::Clamp(FMath::RoundToInt(BurstEnergyJ / 380.f), 8, 16) : 5;
		ContactExplosion::SpawnWoodSplinters(World, Pt, Dir, Splinters, bRealBreach ? 420.f : 220.f, bRealBreach);
		if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World))
		{
			Fx->Impact(Pt, -Dir, EContactSurface::Wood, bRealBreach ? 1.35f : 0.7f);
		}
		if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(World))
		{
			if (bRealBreach) { A->PlayAt(ContactAudio::ESound::DebrisCrash, Pt, 1.15f, EContactSurface::Wood, true, 1.15f); }
			A->PlayAt(ContactAudio::ESound::BulletImpact, Pt, 1.05f, EContactSurface::Wood, true);
		}
	}
}

void AContactInteractiveDoor::MulticastDetach_Implementation(FVector_NetQuantize HitPoint, FVector_NetQuantizeNormal HitDir, float BurstEnergyJ)
{
	bDetached = true;
	DetachLocal(FVector(HitPoint), FVector(HitDir), BurstEnergyJ, true);
}

void AContactInteractiveDoor::DetachLocal(const FVector& HitPoint, const FVector& HitDir, float BurstEnergyJ, bool bSpawnPhysicsSlab)
{
	if (!Leaf) { return; }
	const FTransform LeafWorld = Leaf->GetComponentTransform();
	Leaf->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Leaf->SetVisibility(false, true);
	bFreeSwinging = false;
	AngularVelDegS = 0.f;

	UWorld* World = GetWorld();
	if (!bSpawnPhysicsSlab || !World || World->GetNetMode() == NM_DedicatedServer) { return; }

	ContactExplosion::SpawnBreachedDoor(World, LeafWorld, LeafW, LeafH, LeafT, HitPoint, HitDir, BurstEnergyJ);
	ContactExplosion::SpawnWoodSplinters(World, HitPoint, HitDir, 18, 560.f, true);
	// Extra splinter bursts right at the ripped-out hinges & latch.
	const FVector TopHinge = LeafWorld.TransformPosition(FVector(0.f, 4.f, LeafH * 0.80f));
	const FVector BotHinge = LeafWorld.TransformPosition(FVector(0.f, 4.f, LeafH * 0.20f));
	ContactExplosion::SpawnWoodSplinters(World, TopHinge, HitDir, 6, 340.f, true);
	ContactExplosion::SpawnWoodSplinters(World, BotHinge, HitDir, 6, 340.f, true);
	if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World))
	{
		Fx->Impact(HitPoint, -HitDir, EContactSurface::Wood, 1.8f);
	}
	if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(World))
	{
		A->PlayAt(ContactAudio::ESound::DebrisCrash, HitPoint, 1.35f, EContactSurface::Wood, true, 0.92f);
	}
}

void AContactInteractiveDoor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && bHasPendingBurst)
	{
		FlushPendingBurst();
	}
	if (bDetached) { return; }

	if (bFreeSwinging)
	{
		constexpr float MinYaw = -118.f;
		constexpr float MaxYaw = 108.f;
		CurrentYawDeg += AngularVelDegS * DeltaSeconds;
		AngularVelDegS *= FMath::Exp(-2.3f * DeltaSeconds);

		bool bSlammed = false;
		float SlamSpeed = 0.f;
		if (CurrentYawDeg <= MinYaw)
		{
			CurrentYawDeg = MinYaw;
			SlamSpeed = FMath::Abs(AngularVelDegS);
			AngularVelDegS = SlamSpeed * 0.42f;
			bSlammed = SlamSpeed > 90.f;
		}
		else if (CurrentYawDeg >= MaxYaw)
		{
			CurrentYawDeg = MaxYaw;
			SlamSpeed = FMath::Abs(AngularVelDegS);
			AngularVelDegS = -SlamSpeed * 0.42f;
			bSlammed = SlamSpeed > 90.f;
		}
		ApplyYawDeg(CurrentYawDeg);

		if (bSlammed && GetNetMode() != NM_DedicatedServer)
		{
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld()))
			{
				const float Vol = FMath::Clamp(SlamSpeed / 480.f, 0.35f, 1.2f);
				A->PlayAt(ContactAudio::ESound::DebrisCrash, GetHandleLocation(), Vol, EContactSurface::Wood, true, 0.78f);
			}
		}
		if (FMath::Abs(AngularVelDegS) < 3.f)
		{
			AngularVelDegS = 0.f;
			bFreeSwinging = false;
			TargetYawDeg = CurrentYawDeg;
		}
		return;
	}

	if (FMath::IsNearlyEqual(CurrentYawDeg, TargetYawDeg, 0.05f)) { CurrentYawDeg = TargetYawDeg; return; }
	CurrentYawDeg = FMath::FInterpConstantTo(CurrentYawDeg, TargetYawDeg, DeltaSeconds, 260.f);
	ApplyYawDeg(CurrentYawDeg);
}
