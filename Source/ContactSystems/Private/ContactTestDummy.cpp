// CONTACT - ContactSystems

#include "ContactTestDummy.h"
#include "ContactMapScenery.h"
#include "ContactFactions.h"
#include "ContactParticipation.h"
#include "ContactAnimInstance.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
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
		GetWorldTimerManager().SetTimer(Drop, [this]() { ReceiveBulletHit(GetActorLocation() + FVector(0.0, 0.0, 30.0), -GetActorRightVector(), 1800.f); }, DropAfter, false);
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
	if (bDown) { return; }   // limp: the physics engine moves it now
	if (HasAuthority() && (Behaviour == EContactDummyBehaviour::Walk || Behaviour == EContactDummyBehaviour::Jog))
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
	StanceLevel = FMath::FInterpTo(StanceLevel, TargetStance, Dt, 6.f);

	FContactAnimInputs In;
	In.StanceLevel = StanceLevel;
	In.Speed2D = SmoothedSpeed < 8.f ? 0.f : SmoothedSpeed;
	In.MoveAngleDeg = 0.f;
	In.HipYawDeg = GetActorRotation().Yaw;
	In.bGrounded = true;
	In.bIKEnabled = false;
	Anim->Inputs = In;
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
	DownLocation = Location;
	DownDirection = Direction.GetSafeNormal();
	DownEnergyQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EnergyJoules / 16.f), 0, 255));
	bDown = true;
	OnRep_Down();   // the server does not get its own replication callback
	GetWorldTimerManager().SetTimer(StandTimer, this, &AContactTestDummy::StandUp, StandUpAfterSeconds, false);
}

void AContactTestDummy::MulticastShove_Implementation(FVector_NetQuantize Location, FVector_NetQuantize Impulse)
{
	if (SoldierBody && SoldierBody->IsRagdoll()) { SoldierBody->PushRagdoll(Impulse, Location); }
}

void AContactTestDummy::OnRep_Down()
{
	if (bDown)
	{
		// It stops walking and stops being a standing capsule: shots now meet the falling body, and nobody trips over the capsule.
		if (UCharacterMovementComponent* Move = GetCharacterMovement()) { Move->StopMovementImmediately(); Move->DisableMovement(); }
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (SoldierBody && SoldierBody->IsBound())
		{
			const FVector Impulse = FVector(DownDirection) * (DownEnergyQ * 16.f);
			SoldierBody->StartRagdoll(Impulse, FVector(DownLocation), GetVelocity());
		}
	}
	else
	{
		if (SoldierBody && SoldierBody->IsRagdoll()) { SoldierBody->StopRagdoll(); }
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		if (UCharacterMovementComponent* Move = GetCharacterMovement()) { Move->SetMovementMode(MOVE_Walking); }
	}
}

void AContactTestDummy::StandUp()
{
	if (!HasAuthority() || !bDown) { return; }
	if (bHeld) { GetWorldTimerManager().SetTimer(StandTimer, this, &AContactTestDummy::StandUp, 2.f, false); return; }   // it is being carried: it stays down
	TeleportTo(HomeLocation, HomeRotation, false, true);
	bDown = false;
	OnRep_Down();
}