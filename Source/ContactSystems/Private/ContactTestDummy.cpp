// CONTACT - ContactSystems

#include "ContactTestDummy.h"
#include "ContactMapScenery.h"
#include "ContactFactions.h"
#include "ContactParticipation.h"
#include "ContactAnimInstance.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactAudio.h"
#include "ContactFx.h"
#include "ContactDamage.h"
#include "ContactHitFeedback.h"
#include "ContactMedical.h"
#include "ProceduralMeshComponent.h"
#include "ContactLog.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** PreferTag for the BodyHit/BodyHurt bank. When ragdolled, classify from bones (capsule stays upright and lies). */
	const TCHAR* DummyHitRegionTag(const AContactTestDummy* D, const FVector& Hit)
	{
		if (!D) { return TEXT("Torso"); }
		if (D->SoldierBody && D->SoldierBody->IsRagdoll())
		{
			if (USkeletalMeshComponent* Drv = D->SoldierBody->GetDriver())
			{
				auto DistBone = [Drv, &Hit](FName Bone) -> float
				{
					if (Drv->GetBoneIndex(Bone) == INDEX_NONE) { return 1e9f; }
					return static_cast<float>(FVector::Dist(Hit, Drv->GetBoneLocation(Bone, EBoneSpaces::WorldSpace)));
				};
				const float HeadD = FMath::Min(DistBone(TEXT("head")), DistBone(TEXT("Head")));
				const float NeckD = FMath::Min(DistBone(TEXT("neck_01")), DistBone(TEXT("Neck")));
				if (HeadD < 28.f && HeadD <= NeckD) { return TEXT("Head"); }
				if (NeckD < 26.f) { return TEXT("Neck"); }
				const float PelvisD = DistBone(TEXT("pelvis"));
				const float HandLD = DistBone(TEXT("hand_l")), HandRD = DistBone(TEXT("hand_r"));
				const float FootLD = DistBone(TEXT("foot_l")), FootRD = DistBone(TEXT("foot_r"));
				if (FMath::Min(HandLD, HandRD) < 30.f && FMath::Min(HandLD, HandRD) < PelvisD) { return HandLD < HandRD ? TEXT("ArmL") : TEXT("ArmR"); }
				if (FMath::Min(FootLD, FootRD) < 35.f) { return FootLD < FootRD ? TEXT("LegL") : TEXT("LegR"); }
				return TEXT("Torso");
			}
		}
		if (!D->GetCapsuleComponent()) { return TEXT("Torso"); }
		const UCapsuleComponent* Cap = D->GetCapsuleComponent();
		const float Half = Cap->GetScaledCapsuleHalfHeight();
		const FVector Local = Cap->GetComponentTransform().InverseTransformPosition(Hit);
		const float H = FMath::Clamp((static_cast<float>(Local.Z) + Half) / FMath::Max(2.f * Half, 1.f), 0.f, 1.f); // 0 feet .. 1 crown
		// Head and neck go down at once and everything below fights to stay up, so the line is drawn at the real neck, wherever the pose has it.
		const USkeletalMeshComponent* Posed = D->GetMesh();
		const bool bBones = Posed && Posed->GetBoneIndex(TEXT("neck_01")) != INDEX_NONE && Posed->GetBoneIndex(TEXT("head")) != INDEX_NONE && Posed->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE;
		const double NeckZ = bBones ? Posed->GetBoneLocation(TEXT("neck_01"), EBoneSpaces::WorldSpace).Z - 3.0 : 0.0;
		const double HeadZ = bBones ? Posed->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace).Z - 2.0 : 0.0;
		const double HipZ = bBones ? Posed->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace).Z - 6.0 : 0.0;
		if (bBones ? Hit.Z > HeadZ : H > 0.86f) { return TEXT("Head"); }
		if (bBones ? Hit.Z > NeckZ : H > 0.81f) { return TEXT("Neck"); }
		if (bBones ? Hit.Z < HipZ : H < 0.50f) { return Local.Y > 0.f ? TEXT("LegR") : TEXT("LegL"); }
		if (FMath::Abs(static_cast<float>(Local.Y)) > 22.f) { return Local.Y > 0.f ? TEXT("ArmR") : TEXT("ArmL"); }
		return TEXT("Torso");
	}

	uint8 DummyRegionQ(const AContactTestDummy* D, const FVector& At)
	{
		const TCHAR* Tag = DummyHitRegionTag(D, At);
		if (FCString::Strcmp(Tag, TEXT("Head")) == 0 || FCString::Strcmp(Tag, TEXT("Neck")) == 0) { return static_cast<uint8>(EContactBodyRegion::Head); }
		if (FCString::Strcmp(Tag, TEXT("ArmL")) == 0) { return static_cast<uint8>(EContactBodyRegion::ArmL); }
		if (FCString::Strcmp(Tag, TEXT("ArmR")) == 0) { return static_cast<uint8>(EContactBodyRegion::ArmR); }
		if (FCString::Strcmp(Tag, TEXT("LegL")) == 0) { return static_cast<uint8>(EContactBodyRegion::LegL); }
		if (FCString::Strcmp(Tag, TEXT("LegR")) == 0) { return static_cast<uint8>(EContactBodyRegion::LegR); }
		return static_cast<uint8>(EContactBodyRegion::Torso);
	}
}

AContactTestDummy::AContactTestDummy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(15.f);
	// The one thing that lets an AI controller own a pawn in CONTACT: the non-combatant tag (see ContactParticipation.h).
	Tags.AddUnique(ContactParticipation::NoncombatTag);
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	bUseControllerRotationYaw = false;
	GetCapsuleComponent()->InitCapsuleSize(32.f, 88.f);
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->bOrientRotationToMovement = false;
		Move->MaxWalkSpeed = 140.f;
		Move->GravityScale = 1.f;
	}

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> BodyMesh(ContactBodyAssets::MannyMesh);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (USkeletalMeshComponent* SK = GetMesh())
	{
		if (BodyMesh.Succeeded()) { SK->SetSkeletalMesh(BodyMesh.Object); }
		SK->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		SK->SetAnimInstanceClass(UContactAnimInstance::StaticClass());
		SK->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -88.f), FRotator(0.f, -90.f, 0.f));
		SK->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SK->SetGenerateOverlapEvents(false);
		SK->SetCanEverAffectNavigation(false);
		SK->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		SK->bEnableUpdateRateOptimizations = false;
		SK->SetCastShadow(true);

		// The same head marker a player has: the camera's face-blur pass blurs wherever the marker's custom-depth stencil lands.
		FaceMarker = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FaceMarker"));
		FaceMarker->SetupAttachment(SK, TEXT("head"));
		if (SphereMesh.Succeeded()) { FaceMarker->SetStaticMesh(SphereMesh.Object); }
		FaceMarker->SetRelativeLocation(FVector::ZeroVector);
		FaceMarker->SetRelativeScale3D(FVector(0.27f));   // 13.5 cm radius; DressSkeleton moves it up onto the face
		FaceMarker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FaceMarker->SetGenerateOverlapEvents(false);
		FaceMarker->SetCastShadow(false);
		FaceMarker->SetCastInsetShadow(false);
		FaceMarker->SetReceivesDecals(false);
		FaceMarker->bVisibleInReflectionCaptures = false;
		FaceMarker->bVisibleInRayTracing = false;
		FaceMarker->bRenderInMainPass = false;   // colour-invisible; custom depth/stencil only (M_FaceMask also opacity 0)
		FaceMarker->bRenderInDepthPass = false;
		static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaskMaterial(TEXT("/Game/Materials/M_FaceMask.M_FaceMask"));
		if (MaskMaterial.Succeeded()) { FaceMarker->SetMaterial(0, MaskMaterial.Object); }
		FaceMarker->SetRenderCustomDepth(true);
		FaceMarker->SetCustomDepthStencilValue(1);
		FaceMarker->SetCanEverAffectNavigation(false);
	}
	SoldierBody = CreateDefaultSubobject<UContactSoldierBodyComponent>(TEXT("SoldierBody"));
	SoldierBody->SetupAttachment(GetCapsuleComponent());
}

void AContactTestDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactTestDummy, Behaviour);
	DOREPLIFETIME(AContactTestDummy, FactionIndex);
	DOREPLIFETIME(AContactTestDummy, bDown);
	DOREPLIFETIME(AContactTestDummy, DownLocation);
	DOREPLIFETIME(AContactTestDummy, DownDirection);
	DOREPLIFETIME(AContactTestDummy, DownEnergyQ);
	DOREPLIFETIME(AContactTestDummy, bSquirm);
	DOREPLIFETIME(AContactTestDummy, StaggerLocation);
	DOREPLIFETIME(AContactTestDummy, StaggerDirection);
	DOREPLIFETIME(AContactTestDummy, StaggerEnergyQ);
	DOREPLIFETIME(AContactTestDummy, StaggerSerial);
}

bool AContactTestDummy::WorldAllowsDummies(const UWorld* World)
{
	const AContactMapScenery* Scenery = AContactMapScenery::Find(World);
	if (!Scenery) { return false; }
	const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Scenery->Layout);
	return Info && Info->bTest;
}

AContactTestDummy* AContactTestDummy::Spawn(UWorld* World, const FVector& GroundLocation, float YawDeg, EContactDummyBehaviour Behaviour, int32 Faction)
{
	if (!World || !WorldAllowsDummies(World)) { return nullptr; }
	AContactTestDummy* D = World->SpawnActorDeferred<AContactTestDummy>(AContactTestDummy::StaticClass(), FTransform(FRotator(0.f, YawDeg, 0.f), GroundLocation + FVector(0.f, 0.f, 92.f)), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!D) { return nullptr; }
	D->Behaviour = Behaviour;
	D->FactionIndex = static_cast<uint8>(ContactFactions::Sanitise(Faction));
	D->FinishSpawning(FTransform(FRotator(0.f, YawDeg, 0.f), GroundLocation + FVector(0.f, 0.f, 92.f)));
	return D;
}

void AContactTestDummy::BeginPlay()
{
	Super::BeginPlay();
	if (!WorldAllowsDummies(GetWorld()))
	{
		UE_LOG(LogContactParticipation, Error, TEXT("Test dummy %s refused: dummies only exist on the TEST map (zero-AI architecture). Destroying it."), *GetName());
		Destroy();
		return;
	}
	if (UContactAnimInstance* Anim = Cast<UContactAnimInstance>(GetMesh() ? GetMesh()->GetAnimInstance() : nullptr))
	{
		Anim->bDriveFromCharacter = false;
	}
	PatrolOrigin = GetActorLocation();
	HomeLocation = GetActorLocation();
	HomeRotation = GetActorRotation();
	PatrolDir = FRotator(0.f, GetActorRotation().Yaw, 0.f).Vector();
	LastLocation = GetActorLocation();
	SeenStaggerSerial = StaggerSerial;   // hits from before this machine knew of it are not played
	if (GetCharacterMovement())
	{
		GetCharacterMovement()->MaxWalkSpeed = Behaviour == EContactDummyBehaviour::Jog ? 380.f : 140.f;
	}
	// The same fatigues and kit a player wears, so the camera is tested on people who look like people.
	if (GetNetMode() != NM_DedicatedServer && GetMesh())
	{
		if (SoldierBody && !FParse::Param(FCommandLine::Get(), TEXT("ContactMannequinBody")) && SoldierBody->BindDriver(GetMesh())) { SoldierBody->PlaceOnFloor(88.f, 0.f); }
		static const TCHAR* Dress[] = { TEXT("/Game/Materials/MI_Uniform_Body.MI_Uniform_Body"), TEXT("/Game/Materials/MI_Uniform_Torso.MI_Uniform_Torso") };
		for (int32 i = 0; i < GetMesh()->GetNumMaterials() && i < 2; ++i)
		{
			if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Dress[i])) { GetMesh()->SetMaterial(i, M); }
		}
		AContactSoldier::DressSkeleton(this, GetMesh(), WornGear, FlagStripes);
	}
	OnRep_Faction();
	// Development: knock every dummy down after N seconds, as if each had just been shot in the chest from its left (screenshots, tests).
	float DropAfter = 0.f;
	if (HasAuthority() && FParse::Value(FCommandLine::Get(), TEXT("-ContactDropDummies="), DropAfter) && DropAfter > 0.f)
	{
		FTimerHandle Drop;
		GetWorldTimerManager().SetTimer(Drop, [this]() { KnockDown(GetActorLocation() + FVector(0.0, 0.0, 30.0), -GetActorRightVector(), 1800.f, false); }, DropAfter, false);
	}
	// Development: hit every dummy in the chest from its left after N seconds, so it staggers.
	float StaggerAfter = 0.f;
	if (HasAuthority() && FParse::Value(FCommandLine::Get(), TEXT("-ContactStaggerDummies="), StaggerAfter) && StaggerAfter > 0.f)
	{
		FTimerHandle Hit;
		GetWorldTimerManager().SetTimer(Hit, [this]() { ReceiveBulletHit(GetActorLocation() + FVector(0.0, 0.0, 30.0), GetActorRightVector(), 1800.f); }, StaggerAfter, false);
	}
}

void AContactTestDummy::OnRep_Faction()
{
	const FContactFaction& F = ContactFactions::Get(FactionIndex);
	ContactFactions::ApplyUniform(GetMesh(), F);
	if (SoldierBody && SoldierBody->IsBound()) { SoldierBody->SetUniformTint(F.Uniform); }
	AContactSoldier::ApplyFactionKit(F, WornGear, FlagStripes);
}

void AContactTestDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AContactSoldier::SyncFaceMarker(FaceMarker, SoldierBody, this);
	BleedLeft = FMath::Max(0.f, BleedLeft - DeltaSeconds);
	if (bDown || BleedLeft > 0.f)
	{
		if (GetNetMode() != NM_DedicatedServer)
		{
			if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld()))
			{
				const FVector BodyAt = (SoldierBody && SoldierBody->IsRagdoll()) ? SoldierBody->GetBodyLocation() : GetActorLocation();
				const float Rate = bSquirm || !bDown ? 0.55f : 0.85f;
				Fx->BloodDrip(BodyAt + FVector(0.f, 0.f, 12.f), Rate * 0.55f, DeltaSeconds);
				if (UContactDamageSubsystem* Dmg = UContactDamageSubsystem::Get(GetWorld()))
				{
					const float SpeedCmS = static_cast<float>(GetVelocity().Size2D());
					Dmg->BloodTrail(GetUniqueID(), BodyAt, SpeedCmS, Rate, DeltaSeconds);
				}
			}
		}
	}
	if (bDown) { return; }   // limp: physics only, no thrash impulses (those caused violent shaking)
	UpdateBalance(DeltaSeconds);
	if (bDown) { return; }   // it could not hold it any longer
	if (HasAuthority() && !bRising && !Balance.IsActive() && (Behaviour == EContactDummyBehaviour::Walk || Behaviour == EContactDummyBehaviour::Jog))
	{
		if (PauseLeft > 0.f)
		{
			PauseLeft -= DeltaSeconds;
		}
		else
		{
			const FVector Target = PatrolOrigin + PatrolDir * PatrolSign * PatrolHalfLengthCm;
			FVector To = Target - GetActorLocation(); To.Z = 0.0;
			if (To.Size() < 90.0)
			{
				PatrolSign = -PatrolSign;
				PauseLeft = 2.0f;
			}
			else
			{
				const FVector Dir = To.GetSafeNormal();
				const FRotator Want = Dir.Rotation();
				SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Want.Yaw, 0.f), DeltaSeconds, 220.f));
				AddMovementInput(Dir, 1.f);
			}
		}
	}
	if (HasAuthority() && bReturning && !bRising && !Balance.IsActive())
	{
		// It gets up where it fell and walks the step or two back to its place.
		FVector To = HomeLocation - GetActorLocation(); To.Z = 0.0;
		const bool bThere = To.Size() < 15.0;
		const FRotator Want(0.f, bThere ? HomeRotation.Yaw : To.Rotation().Yaw, 0.f);
		SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Want, DeltaSeconds, 220.f));
		if (!bThere && FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Want.Yaw)) < 60.f) { AddMovementInput(To.GetSafeNormal(), FMath::Clamp(static_cast<float>(To.Size()) / 60.f, 0.25f, 1.f)); }
		else if (bThere && FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Want.Yaw)) < 1.f) { bReturning = false; }
	}
	DriveAnimation(DeltaSeconds);
}

void AContactTestDummy::DriveAnimation(float DeltaSeconds)
{
	USkeletalMeshComponent* SK = GetMesh();
	UContactAnimInstance* Anim = SK ? Cast<UContactAnimInstance>(SK->GetAnimInstance()) : nullptr;
	if (!Anim) { return; }
	const float Dt = FMath::Max(DeltaSeconds, 1e-3f);
	FVector Delta = GetActorLocation() - LastLocation; Delta.Z = 0.0;
	LastLocation = GetActorLocation();
	// Measured from where it actually moved, so a client watching a replicated dummy animates the same way as the server does.
	SmoothedSpeed = FMath::FInterpTo(SmoothedSpeed, static_cast<float>(Delta.Size() / Dt), Dt, 8.f);
	const float TargetStance = Behaviour == EContactDummyBehaviour::Crouch ? 1.f : 0.f;
	if (bRising)
	{
		StanceLevel = FMath::FInterpConstantTo(StanceLevel, TargetStance, Dt, StanceLevel > 1.f ? 1.7f : 2.2f);
		bRising = StanceLevel > TargetStance + 0.01f;
	}
	else { StanceLevel = FMath::FInterpTo(StanceLevel, TargetStance, Dt, 6.f); }

	// Dummies that stay in place (standing or crouching), as opposed to the ones that pace up and down.
	const bool bStays = Behaviour == EContactDummyBehaviour::Stand || Behaviour == EContactDummyBehaviour::Crouch;
	FContactAnimInputs In;
	In.StanceLevel = StanceLevel;
	In.Speed2D = SmoothedSpeed < 8.f ? 0.f : SmoothedSpeed;
	In.MoveAngleDeg = 0.f;
	In.HipYawDeg = GetActorRotation().Yaw;
	In.bGrounded = true;
	In.bIKEnabled = false;

	// They move like a person standing still: they breathe, shift their weight,
	// look around, and let their arms and hands drift. Each dummy has its own timing so neighbours do not move together.
	if (bStays && (SmoothedSpeed < 8.f || Balance.IsActive()))
	{
		const float T = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds()) : 0.f;
		const float Seed = static_cast<float>(GetUniqueID() % 97) * 0.37f;
		In.bIdleMotion = true;
		In.IdleMotionTime = T;
		In.IdleMotionSeed = Seed;
		// Look around slowly, with a small nod, and turn the shoulders a little with the look.
		const float LookYaw = 22.f * FMath::Sin(T * 0.23f + Seed) * 0.6f + 14.f * FMath::Sin(T * 0.61f + Seed * 2.3f) * 0.4f
			+ 6.f * FMath::Sin(T * 1.31f + Seed * 0.7f) * 0.3f;
		const float LookPitch = -4.f + 5.f * FMath::Sin(T * 0.31f + Seed * 1.1f) + 1.5f * FMath::Sin(T * 0.97f + Seed);
		In.HeadYawRelDeg = LookYaw;
		In.HeadPitchDeg = LookPitch;
		In.TorsoTwistDeg = LookYaw * 0.25f + 2.f * FMath::Sin(T * 0.19f + Seed * 0.5f);
		In.LeanDeg = 1.5f * FMath::Sin(T * 0.37f + Seed * 1.7f);
	}
	In.Hit = HitReaction;
	In.Stagger = Balance.GetPose();
	if (In.Stagger.IsActive()) { In.Speed2D = 0.f; }   // the balance controller places the feet
	Anim->Inputs = In;
}

void AContactTestDummy::StaggerFrom(const FVector& Location, const FVector& Direction, float EnergyJoules, int32 Rounds)
{
	FContactBalanceHit Hit;
	Hit.Location = Location;
	Hit.Direction = Direction;
	Hit.EnergyJ = EnergyJoules;
	Hit.Region = DummyRegionQ(this, Location);
	const FContactBalanceContext Context = FContactBalanceContext::For(*this, StanceLevel);
	for (int32 i = 0; i < Rounds; ++i) { Balance.Push(Hit, Context); }
	const FVector L = FRotator(0.f, GetActorRotation().Yaw, 0.f).UnrotateVector(Direction);
	HitReaction.Age = 0.f;
	HitReaction.StrengthDeg = FContactHitReaction::StrengthFromEnergy(EnergyJoules);
	HitReaction.PushHip = FVector2D(L.X, L.Y).GetSafeNormal();
	HitReaction.Region = Hit.Region;
	BleedLeft = 8.f;
	SetStumbling(true);
	ContactHitFeedback::PlayImpact(GetWorld(), this, Location, Direction, EnergyJoules, Hit.Region, true);
}

void AContactTestDummy::UpdateBalance(float DeltaSeconds)
{
	HitReaction.Age += DeltaSeconds;
	if (Balance.IsActive())
	{
		if (SoldierBody) { SoldierBody->TrackMotion(); }
		Balance.Tick(DeltaSeconds, FContactBalanceContext::For(*this, StanceLevel));
		if (HasAuthority() && Balance.HasLostBalance())
		{
			// It is already going over: only a light push at the chest, the way it falls, not the round all over again.
			KnockDown(GetActorLocation() + FVector(0.0, 0.0, 20.0), Balance.GetFallDirection(), 1000.f, false);
			return;
		}
	}
	SetStumbling(Balance.IsFighting());
}

void AContactTestDummy::SetStumbling(bool bStumble)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move || bStumble == bStumbling) { return; }
	bStumbling = bStumble;
	const UCharacterMovementComponent* Stock = GetDefault<AContactTestDummy>()->GetCharacterMovement();
	Move->bUseSeparateBrakingFriction = bStumble ? true : static_cast<bool>(Stock->bUseSeparateBrakingFriction);
	Move->BrakingFriction = bStumble ? FContactBalance::StumbleFriction / FMath::Max(Move->BrakingFrictionFactor, 0.1f) : Stock->BrakingFriction;
	Move->BrakingDecelerationWalking = bStumble ? FContactBalance::StumbleBraking : Stock->BrakingDecelerationWalking;
}

void AContactTestDummy::OnRep_Stagger()
{
	const int32 Rounds = static_cast<uint8>(StaggerSerial - SeenStaggerSerial);
	SeenStaggerSerial = StaggerSerial;
	if (!HasActorBegunPlay() || bDown || Rounds == 0) { return; }
	StaggerFrom(FVector(StaggerLocation), FVector(StaggerDirection), StaggerEnergyQ * 16.f, FMath::Min(Rounds, 4));
}

void AContactTestDummy::ReceiveBulletHit(const FVector& Location, const FVector& Direction, float EnergyJoules)
{
	if (!HasAuthority()) { return; }
	const FVector Impulse = Direction.GetSafeNormal() * EnergyJoules;   // cosmetic: about four times the round's momentum in cm kg/s
	if (bDown)
	{
		MulticastShove(Location, Impulse);
		return;
	}
	if (DummyRegionQ(this, Location) == static_cast<uint8>(EContactBodyRegion::Head)) { KnockDown(Location, Direction, EnergyJoules, true); return; }   // head or neck

	if (StanceLevel > 1.5f) { KnockDown(Location, Direction, EnergyJoules, false); return; }   // still getting up: it goes straight back down

	// Anywhere else it fights to stay up before it goes down.
	StaggerLocation = Location;
	StaggerDirection = Direction.GetSafeNormal();
	StaggerEnergyQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EnergyJoules / 16.f), 0, 255));
	++StaggerSerial;
	SeenStaggerSerial = StaggerSerial;   // the server does not get its own replication callback
	StaggerFrom(Location, Direction.GetSafeNormal(), EnergyJoules, 1);
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->AddImpulse(Direction.GetSafeNormal2D() * (FContactBalance::ShoveFromEnergy(EnergyJoules) * FContactBalance::TravelShare), true);
	}
	ForceNetUpdate();
}

void AContactTestDummy::KnockDown(const FVector& Location, const FVector& Direction, float EnergyJoules, bool bLethalSpot)
{
	if (!HasAuthority() || bDown) { return; }
	DownLocation = Location;
	DownDirection = Direction.GetSafeNormal();
	DownEnergyQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EnergyJoules / 16.f), 0, 255));
	bSquirm = !bLethalSpot;
	bDown = true;
	OnRep_Down();   // the server does not get its own replication callback
	GetWorldTimerManager().SetTimer(StandTimer, this, &AContactTestDummy::StandUp, StandUpAfterSeconds, false);
}

void AContactTestDummy::MulticastShove_Implementation(FVector_NetQuantize Location, FVector_NetQuantize Impulse)
{
	if (SoldierBody && SoldierBody->IsRagdoll()) { SoldierBody->PushRagdoll(Impulse, Location); }
	else if (USkeletalMeshComponent* SK = GetMesh())
	{
		if (SK->IsSimulatingPhysics() && !Impulse.IsNearlyZero())
		{
			SK->AddImpulseAtLocation(FVector(Impulse).GetClampedToMaxSize(400.f), FVector(Location), SK->FindClosestBone(FVector(Location)));
		}
	}
	const FVector Dir = Impulse.GetSafeNormal().IsNearlyZero() ? FVector(DownDirection) : Impulse.GetSafeNormal();
	ContactHitFeedback::PlayCorpseImpact(GetWorld(), this, FVector(Location), Dir, Impulse.Size(), DummyRegionQ(this, FVector(Location)));
}

void AContactTestDummy::OnRep_Down()
{
	if (bDown)
	{
		bRising = bReturning = false;
		Balance.Reset();
		HitReaction.Age = 99.f;
		SetStumbling(false);
		// It stops walking and stops being a standing capsule: shots now meet the falling body, and nobody trips over the capsule.
		if (UCharacterMovementComponent* Move = GetCharacterMovement()) { Move->StopMovementImmediately(); Move->DisableMovement(); }
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		const float EnergyJ = DownEnergyQ * 16.f;
		const FVector Impulse = FVector(DownDirection) * EnergyJ;
		const FVector At = FVector(DownLocation);
		if (SoldierBody && SoldierBody->IsBound())
		{
			// Going over after a stagger it is already moving, down and to the side.
			SoldierBody->StartRagdoll(Impulse, At, bSquirm ? FVector(DownDirection) * 45.f - FVector(0.f, 0.f, 60.f) : GetVelocity(), bSquirm ? 1.f : 0.f);
		}
		else if (USkeletalMeshComponent* SK = GetMesh())
		{
			// No soldier body (bind failed / mannequin-only): ragdoll the visible mannequin itself.
			SK->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			SK->SetCollisionObjectType(ECC_PhysicsBody);
			SK->SetCollisionResponseToAllChannels(ECR_Ignore);
			for (ECollisionChannel Ch : { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible })
			{
				SK->SetCollisionResponseToChannel(Ch, ECR_Block);
			}
			SK->bPauseAnims = true;
			SK->bBlendPhysics = true;
			SK->bUpdateJointsFromAnimation = false;
			SK->PhysicsTransformUpdateMode = EPhysicsTransformUpdateMode::SimulationUpatesComponentTransform;
			SK->SetAllMotorsAngularPositionDrive(false, false);
			SK->SetAllMotorsAngularVelocityDrive(false, false);
			SK->SetAllMotorsAngularDriveParams(0.f, 0.f, 0.f);
			SK->SetEnableGravity(true);
			SK->SetAllBodiesSimulatePhysics(true);
			SK->SetAllBodiesBelowSimulatePhysics(TEXT("pelvis"), true, true);
			SK->SetSimulatePhysics(true);
			SK->SetPhysicsBlendWeight(1.f);
			SK->SetLinearDamping(0.08f);
			SK->SetAngularDamping(0.25f);
			SK->WakeAllRigidBodies();
			SK->SetAllPhysicsLinearVelocity(GetVelocity().GetClampedToMaxSize(550.f) + (Impulse.IsNearlyZero() ? FVector(0.f, 0.f, -35.f) : FVector::ZeroVector));
			if (!Impulse.IsNearlyZero())
			{
				const FVector Dir = Impulse.GetSafeNormal();
				const float VelCmS = FMath::Clamp(static_cast<float>(Impulse.Size()) * 0.055f, 35.f, 220.f);
				SK->AddImpulse(Dir * (VelCmS * 0.65f), TEXT("pelvis"), true);
				SK->AddImpulse(Dir * (VelCmS * 0.55f), SK->FindClosestBone(At), true);
			}
		}
		// Same hit stack as soldiers (audio + spray); MulticastShove handles later corpse rounds.
		// One that staggered first had all that when the round arrived.
		if (!bSquirm) { ContactHitFeedback::PlayImpact(GetWorld(), this, At, FVector(DownDirection), EnergyJ, DummyRegionQ(this, At), true); }
	}
	else
	{
		bSquirm = false;
		BleedLeft = 0.f;
		if (SoldierBody && SoldierBody->IsRagdoll())
		{
			StanceLevel = SoldierBody->GetRiseStance(GetActorForwardVector());
			bRising = true;
			LastLocation = GetActorLocation();
			SmoothedSpeed = 0.f;
			SoldierBody->StopRagdoll(0.85f);
		}
		else if (USkeletalMeshComponent* SK = GetMesh())
		{
			SK->SetSimulatePhysics(false);
			SK->SetAllBodiesSimulatePhysics(false);
			SK->bPauseAnims = false;
#if ENGINE_MAJOR_VERSION >= 5
			SK->bEnableAnimation = true;
#endif
			SK->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SK->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -88.f), FRotator(0.f, -90.f, 0.f));
		}
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		if (UCharacterMovementComponent* Move = GetCharacterMovement()) { Move->SetMovementMode(MOVE_Walking); }
	}
}

void AContactTestDummy::StandUp()
{
	if (!HasAuthority() || !bDown) { return; }
	if (bHeld) { GetWorldTimerManager().SetTimer(StandTimer, this, &AContactTestDummy::StandUp, 2.f, false); return; }   // it is being carried: it stays down
	// Where it is lying, if that is level ground near its place; otherwise straight back to its place.
	const FVector Lies = SoldierBody && SoldierBody->IsRagdoll() ? SoldierBody->GetBodyLocation() : HomeLocation;
	const FVector Up(Lies.X, Lies.Y, HomeLocation.Z);
	FHitResult Ground;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactDummyStand), false, this);
	const double FloorZ = HomeLocation.Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const bool bHere = FVector::Dist2D(Lies, HomeLocation) < 400.0
		&& GetWorld()->LineTraceSingleByChannel(Ground, FVector(Up.X, Up.Y, FloorZ + 60.0), FVector(Up.X, Up.Y, FloorZ - 60.0), ECC_Visibility, Params)
		&& TeleportTo(FVector(Up.X, Up.Y, HomeLocation.Z + Ground.ImpactPoint.Z - FloorZ), GetActorRotation(), false, false);
	if (!bHere) { TeleportTo(HomeLocation, HomeRotation, false, true); }
	bReturning = bHere && (Behaviour == EContactDummyBehaviour::Stand || Behaviour == EContactDummyBehaviour::Crouch);
	bDown = false;
	OnRep_Down();
}