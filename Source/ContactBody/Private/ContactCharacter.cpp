// CONTACT - ContactBody

#include "ContactCharacter.h"
#include "ContactMovementComponent.h"
#include "ContactChestCameraComponent.h"
#include "ContactStance.h"
#include "ContactSurface.h"
#include "ContactMath.h"
#include "ContactLog.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInterface.h"
#include "ContactRecordingComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "ContactAnimInstance.h"
#include "ContactSoldierBody.h"
#include "SkeletalRenderPublic.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

void AContactCharacter::KeepLensOutOfWalls(float DeltaTime)
{
	const FVector Lens = ChestCamera->GetComponentLocation();
	const FVector From(GetActorLocation().X, GetActorLocation().Y, Lens.Z);
	float Need = 0.f;
	// Seated in a vehicle or thrown about as a ragdoll, the lens is not out in front of a standing body.
	if (GetWorld() && !GetAttachParentActor() && FVector::DistSquared2D(From, Lens) < FMath::Square(90.0) && GetCapsuleComponent()->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
	{
		FCollisionObjectQueryParams Solid;
		for (const ECollisionChannel C : { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible, ECC_GameTraceChannel1 }) { Solid.AddObjectTypesToQuery(C); }   // the last: vehicles as they are drawn
		FCollisionQueryParams Params(SCENE_QUERY_STAT(LensContact), true, this);
		// The near plane is 10 cm out, and farther at the corners of the picture. Lying down there is less than that under the lens.
		const float Radius = FMath::Clamp(static_cast<float>(Lens.Z - BodyMotion.FeetLocation.Z) - 2.f, 5.f, 14.f);
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, From, Lens, FQuat::Identity, Solid, FCollisionShape::MakeSphere(Radius), Params);
		for (const FHitResult& Hit : Hits)
		{
			const UPrimitiveComponent* C = Hit.GetComponent();
			if (!C || Hit.bStartPenetrating || Hit.ImpactNormal.Z > 0.7) { continue; }
			if (C->GetCollisionObjectType() != ECC_GameTraceChannel1 && C->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block) { continue; }
			if (Cast<APawn>(C->GetOwner()) && C->GetCollisionObjectType() == ECC_Pawn) { continue; }
			Need = FMath::Max(Need, 1.f - Hit.Time);
		}
	}
	LensPulled = FMath::Max(Need, FMath::FInterpTo(LensPulled, Need, DeltaTime, 9.f));
	if (LensPulled < 0.001f) { LensPulled = 0.f; LensPull = FVector::ZeroVector; return; }
	LensPull = (From - Lens) * LensPulled;
	ChestCamera->SetWorldLocation(Lens + LensPull);
}

static TAutoConsoleVariable<int32> CVarContactDebug(
	TEXT("contact.debug"), 0,
	TEXT("0 = off, 1 = on-screen body/camera/physiology diagnostics for the locally controlled character."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarContactChase(
	TEXT("contact.chase"), 0,
	TEXT("Debug: 1..4 renders the local character from an external camera (behind-right, front, side, low). 5..7 are close views of the right grip, left handguard and both hands, 16..19 of both hands from behind, above, behind left and front left."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarContactProxyBody(
	TEXT("contact.proxybody"), 0,
	TEXT("1 = also draw the primitive debug body (cylinder/box/sphere) even when the skeletal body exists."),
	ECVF_Default);

namespace
{
	uint16 QuantizeYaw(float Yaw)
	{
		const float Normalized = FRotator::ClampAxis(Yaw) / 360.f;
		return static_cast<uint16>(FMath::RoundToInt(Normalized * 65536.f) & 0xFFFF);
	}

	float DequantizeYaw(uint16 Q)
	{
		return FRotator::NormalizeAxis(static_cast<float>(Q) / 65536.f * 360.f);
	}

	int8 QuantizeFlex(float Flex)
	{
		return static_cast<int8>(FMath::Clamp(FMath::RoundToInt(Flex / 60.f * 127.f), -127, 127));
	}

	float DequantizeFlex(int8 Q)
	{
		return static_cast<float>(Q) / 127.f * 60.f;
	}

	uint8 Quantize01(float V)
	{
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(V * 255.f), 0, 255));
	}
}

AContactCharacter::AContactCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UContactMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	// A human is the only thing allowed to drive this pawn. Structurally disable AI possession.
	AutoPossessAI = EAutoPossessAI::Disabled;
	AIControllerClass = nullptr;

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	SetNetUpdateFrequency(30.f);
	SetMinNetUpdateFrequency(10.f);

	GetCapsuleComponent()->InitCapsuleSize(32.f, 88.f);

	ChestCamera = CreateDefaultSubobject<UContactChestCameraComponent>(TEXT("ChestCamera"));
	ChestCamera->SetupAttachment(GetCapsuleComponent());

	DebugCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("DebugCamera"));
	DebugCamera->SetupAttachment(GetCapsuleComponent());
	DebugCamera->SetAutoActivate(false);
	DebugCamera->SetFieldOfView(70.f);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	auto MakeProxy = [this](const TCHAR* Name, UStaticMesh* ProxyShape) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(GetCapsuleComponent());
		if (ProxyShape)
		{
			C->SetStaticMesh(ProxyShape);
		}
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetOwnerNoSee(true); // the owner sees the world only through the chest camera
		C->SetCanEverAffectNavigation(false);
		return C;
	};
	ProxyLegs = MakeProxy(TEXT("ProxyLegs"), CylinderMesh.Object);
	ProxyTorso = MakeProxy(TEXT("ProxyTorso"), CubeMesh.Object);
	ProxyHead = MakeProxy(TEXT("ProxyHead"), SphereMesh.Object);

	Recording = CreateDefaultSubobject<UContactRecordingComponent>(TEXT("Recording"));

	// The soldier you see (bound to the mannequin's pose in BeginPlay).
	SoldierBody = CreateDefaultSubobject<UContactSoldierBodyComponent>(TEXT("SoldierBody"));
	SoldierBody->SetupAttachment(GetCapsuleComponent());

	// Skeletal body. If the mannequin asset is not available the primitive proxies above stay visible.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> BodyMesh(ContactBodyAssets::MannyMesh);
	if (USkeletalMeshComponent* SK = GetMesh())
	{
		if (BodyMesh.Succeeded())
		{
			SK->SetSkeletalMesh(BodyMesh.Object);
		}
		SK->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		SK->SetAnimInstanceClass(UContactAnimInstance::StaticClass());
		SK->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -88.f), FRotator(0.f, -90.f, 0.f));
		SK->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SK->SetGenerateOverlapEvents(false);
		SK->SetCanEverAffectNavigation(false);
		SK->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		SK->bEnableUpdateRateOptimizations = false;
		SK->SetCastShadow(true);

		if (!FParse::Param(FCommandLine::Get(), TEXT("ContactNoFaceMarker")))
		{
		FaceMarker = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FaceMarker"));
		FaceMarker->SetupAttachment(SK, TEXT("head"));
		if (SphereMesh.Succeeded())
		{
			FaceMarker->SetStaticMesh(SphereMesh.Object);
		}
		FaceMarker->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
		FaceMarker->SetRelativeScale3D(FVector(0.27f));   // 13.5 cm radius; DressSkeleton moves it up onto the face
		FaceMarker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FaceMarker->SetGenerateOverlapEvents(false);
		FaceMarker->SetCastShadow(false);
		FaceMarker->SetCastInsetShadow(false);
		FaceMarker->SetReceivesDecals(false);
		FaceMarker->bVisibleInReflectionCaptures = false;
		FaceMarker->bVisibleInRayTracing = false;
		// Never colour-draw: custom depth/stencil only. (Opaque black M_FaceMask used to fill the lens when this leaked on.)
		// M_FaceMask is also rebuilt translucent/opacity-0 so even a main-pass leak stays invisible.
		FaceMarker->bRenderInMainPass = false;
		FaceMarker->bRenderInDepthPass = false;
		static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaskMaterial(TEXT("/Game/Materials/M_FaceMask.M_FaceMask"));
		if (MaskMaterial.Succeeded()) { FaceMarker->SetMaterial(0, MaskMaterial.Object); }
		FaceMarker->SetRenderCustomDepth(true);
		FaceMarker->SetCustomDepthStencilValue(1);
		FaceMarker->SetOwnerNoSee(true);   // chest cam must never draw the face sphere
		FaceMarker->SetCanEverAffectNavigation(false);
		}
	}
}

bool AContactCharacter::HasSkeletalBody() const
{
	const USkeletalMeshComponent* SK = GetMesh();
	return SK && SK->GetSkeletalMeshAsset() != nullptr;
}

void AContactCharacter::UpdateBodyMesh(float DeltaTime)
{
	USkeletalMeshComponent* SK = GetMesh();
	if (!SK || !SK->GetSkeletalMeshAsset())
	{
		return;
	}
	UpdateOwnerHeadVisibility();
	if (SoldierBody && SoldierBody->IsRagdoll()) { return; }   // a limp body belongs to the physics engine, not to the capsule
	const UContactMovementComponent* Move = GetContactMovement();
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

	// The capsule hovers a little above the floor (and steps up abruptly): keep the body's soles on the real floor, smoothly.
	float TargetHover = 0.f;
	if (Move && Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor())
	{
		const float FeetZ = static_cast<float>(GetActorLocation().Z) - HalfHeight;
		TargetHover = FMath::Clamp(FeetZ - static_cast<float>(Move->CurrentFloor.HitResult.ImpactPoint.Z), 0.f, 14.f);
	}
	MeshHover = FMath::FInterpTo(MeshHover, TargetHover, DeltaTime, 18.f);
	SK->SetRelativeLocation(FVector(0.f, 0.f, -(HalfHeight + MeshHover)));
	if (SoldierBody && SoldierBody->IsBound()) { SoldierBody->PlaceOnFloor(HalfHeight, MeshHover); }

	if (SoldierBody && SoldierBody->IsBound() && SoldierBodyHeadState != 0)
	{
		SoldierBody->SetOwnerFirstPersonArmsHidden(false);
		SoldierBodyHeadState = 0;
	}
	bOwnerArmsHidden = false;
	(void)SK;
}

namespace
{
	void ContactSetHeadBonesHidden(USkeletalMeshComponent* Mesh, bool bHide)
	{
		const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
		if (!Asset) { return; }
		const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
		for (int32 B = 0; B < Ref.GetNum(); ++B)
		{
			bool bHead = false;
			for (int32 P = B; P != INDEX_NONE && !bHead; P = Ref.GetParentIndex(P))
			{
				const FString N = Ref.GetBoneName(P).ToString();
				if (N.Equals(TEXT("Head"), ESearchCase::IgnoreCase) || N.Equals(TEXT("neck"), ESearchCase::IgnoreCase)
					|| N.StartsWith(TEXT("neck_"), ESearchCase::IgnoreCase))
				{
					bHead = true;
				}
			}
			const FName Bone = Ref.GetBoneName(B);
			if (bHide && bHead) { Mesh->HideBoneByName(Bone, PBO_None); }
			else if (bHead) { Mesh->UnHideBoneByName(Bone); }
		}
	}
}

void AContactCharacter::UpdateOwnerHeadVisibility()
{
	static bool bChaseFromCommandLine = false;
	if (!bChaseFromCommandLine)
	{
		bChaseFromCommandLine = true;
		int32 FromCmd = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactChase="), FromCmd) && FromCmd > 0) { CVarContactChase.AsVariable()->Set(FromCmd); }
	}

	const bool bSoldier = SoldierBody && SoldierBody->IsBound();
	USkeletalMeshComponent* Visible = bSoldier ? static_cast<USkeletalMeshComponent*>(SoldierBody.Get()) : GetMesh();
	if (!Visible || !Visible->GetSkeletalMeshAsset()) { return; }

	// The player does not see their own head through the chest camera. Other players see it, and it still casts its shadow.
	// A development camera that looks at the body from outside, and a body lying limp, show the head again.
	const bool bOwnView = GetController() && GetController()->IsLocalPlayerController();
	const bool bOutsideView = CVarContactChase.GetValueOnGameThread() > 0;
	const bool bLimp = bSoldier && SoldierBody->IsRagdoll();
	const bool bHide = bOwnView && !bOutsideView && !bLimp && GetNetMode() != NM_DedicatedServer;

	if (bHide != bHeadHiddenForOwner || SoldierBodyHeadState != (bHide ? 1 : 2))
	{
		if (bSoldier) { SoldierBody->SetOwnerSeesHeadAndArms(!bHide); }
		else { ContactSetHeadBonesHidden(Visible, bHide); }
		bHeadHiddenForOwner = bHide;
		SoldierBodyHeadState = bHide ? 1 : 2;
	}

	if (bHide && !HeadShadowBody)
	{
		// A poseable copy keeps its own bone visibility. A leader-pose follower takes the hidden head bones from the visible body,
		// which removed the head from the shadow as well.
		HeadShadowBody = NewObject<UPoseableMeshComponent>(this, TEXT("HeadShadowBody"));
		HeadShadowBody->SetSkinnedAssetAndUpdate(Visible->GetSkeletalMeshAsset());
		HeadShadowBody->SetupAttachment(Visible);
		HeadShadowBody->RegisterComponent();
		HeadShadowBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HeadShadowBody->SetGenerateOverlapEvents(false);
		HeadShadowBody->SetCanEverAffectNavigation(false);
		HeadShadowBody->bRenderInMainPass = false;
		HeadShadowBody->bRenderInDepthPass = false;
		HeadShadowBody->bVisibleInReflectionCaptures = false;
		HeadShadowBody->bVisibleInRayTracing = false;
		HeadShadowBody->SetCastShadow(true);
		HeadShadowBody->bCastHiddenShadow = true;
		HeadShadowBody->SetVisibility(true);
		HeadShadowBody->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		HeadShadowBody->bEnableUpdateRateOptimizations = false;
		// Shadow-only copy: the cheapest LOD still casts the head and body silhouette.
		const int32 ShadowLods = HeadShadowBody->GetNumLODs();
		if (ShadowLods > 1) { HeadShadowBody->SetForcedLOD(ShadowLods); }
		for (int32 i = 0; i < Visible->GetNumMaterials(); ++i)
		{
			HeadShadowBody->SetMaterial(i, Visible->GetMaterial(i));
		}
	}
	if (HeadShadowBody)
	{
		if (HeadShadowBody->GetSkinnedAsset() != Visible->GetSkinnedAsset())
		{
			HeadShadowBody->SetSkinnedAssetAndUpdate(Visible->GetSkeletalMeshAsset());
			const int32 ShadowLods = HeadShadowBody->GetNumLODs();
			if (ShadowLods > 1) { HeadShadowBody->SetForcedLOD(ShadowLods); }
			for (int32 i = 0; i < Visible->GetNumMaterials(); ++i)
			{
				HeadShadowBody->SetMaterial(i, Visible->GetMaterial(i));
			}
		}
		if (bHide)
		{
			HeadShadowBody->CopyPoseFromSkeletalComponent(Visible);
		}
		HeadShadowBody->SetVisibility(bHide);
		HeadShadowBody->SetCastShadow(bHide);
	}
	// While the head is hidden, the shadow-only copy supplies the whole body's shadow, head included, so the shadow is not drawn twice.
	if (Visible->CastShadow == bHide)
	{
		Visible->SetCastShadow(!bHide);
	}
}

UContactMovementComponent* AContactCharacter::GetContactMovement() const
{
	return Cast<UContactMovementComponent>(GetCharacterMovement());
}

float AContactCharacter::GetCurrentStanceLevel() const
{
	const UContactMovementComponent* Move = GetContactMovement();
	return Move ? Move->StanceLevel : 0.f;
}

FString AContactCharacter::DescribeCombatant() const
{
	return FString::Printf(TEXT("ContactCharacter %s"), *GetName());
}

void AContactCharacter::BeginPlay()
{
	Super::BeginPlay();

	// Dress the mannequin: its stock grey material reads as bare plastic. Skinned meshes need UV-mapped cloth.
	if (GetNetMode() != NM_DedicatedServer && GetMesh())
	{
		static const TCHAR* Dress[] = { TEXT("/Game/Materials/MI_Uniform_Body.MI_Uniform_Body"), TEXT("/Game/Materials/MI_Uniform_Torso.MI_Uniform_Torso") };
		const int32 Slots = GetMesh()->GetNumMaterials();
		for (int32 i = 0; i < Slots && i < 2; ++i)
		{
			if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Dress[i]))
			{
				GetMesh()->SetMaterial(i, M);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("Contact: uniform material %s failed to load"), Dress[i]);
			}
		}
	}

	// The soldier you see: a real character posed from the mannequin, which turns invisible (it is still the pose source).
	if (SoldierBody && GetNetMode() != NM_DedicatedServer && GetMesh() && !FParse::Param(FCommandLine::Get(), TEXT("ContactMannequinBody")))
	{
		SoldierBody->BindDriver(GetMesh());
	}

	FContactPhysiologySettings PS;
	PS.BodyMassKg = BodyMassKg;
	PS.LoadKg = LoadKg;
	PS.CriticalPowerW = CriticalPowerW;
	PS.WPrimeJ = WPrimeJ;
	PS.Fitness = Fitness;
	PS.AmbientTempC = AmbientTempC;
	Physiology.Configure(PS);

	FContactTorsoSettings TS;
	TS.YawDeadzoneDeg = TorsoYawDeadzoneDeg;
	TS.PitchDeadzoneDeg = TorsoPitchDeadzoneDeg;
	Torso.Configure(TS);
	Torso.Reset(GetActorRotation().Yaw, 0.f);

	Gait.Reset(GaitSeed != 0 ? GaitSeed : static_cast<int32>(GetUniqueID()) + 17);
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactNoRecording")))
	{
		RecordingSettings.bEnabled = false; // development: look at the raw render without the camera model
	}

	if (UContactMovementComponent* Move = GetContactMovement())
	{
		Move->Modifiers.LoadKg = LoadKg;
		AddTickPrerequisiteComponent(Move); // body simulation reads the post-move state
	}
	if (USkeletalMeshComponent* SK = GetMesh())
	{
		// Driver anim IK must run AFTER AContactCharacter/AContactSoldier::Tick updates ChestCamera & HeldItemWorld,
		// otherwise both hands lag 1 frame behind the gun whenever pitching/aiming.
		SK->AddTickPrerequisiteActor(this);
	}
	PrevVelocity = GetVelocity();
}

void AContactCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	if (!ContactParticipation::IsHumanController(NewController))
	{
		RejectNonHumanController(NewController);
	}
}

void AContactCharacter::RejectNonHumanController(AController* Offender)
{
	if (bRejectedController)
	{
		return;
	}
	bRejectedController = true;

	if (UContactParticipationSubsystem* Guard = UContactParticipationSubsystem::Get(GetWorld()))
	{
		Guard->NotifyRejected(Offender, this, TEXT("PossessedBy non-human controller"));
	}
	else
	{
		UE_LOG(LogContactParticipation, Error, TEXT("PARTICIPATION VIOLATION: %s refused non-human controller %s"), *GetName(), *GetNameSafe(Offender));
	}

	// Neutralise immediately; remove at the end of the frame (unpossessing inside PossessedBy is unsafe).
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
	SetActorTickEnabled(false);
	DisableInput(nullptr);

	TWeakObjectPtr<AContactCharacter> WeakThis(this);
	TWeakObjectPtr<AController> WeakController(Offender);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick([WeakThis, WeakController]()
		{
			if (AController* C = WeakController.Get())
			{
				C->UnPossess();
				C->Destroy();
			}
			if (AContactCharacter* P = WeakThis.Get())
			{
				P->Destroy();
			}
		});
	}
}

void AContactCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactCharacter, RepBody);
	DOREPLIFETIME_CONDITION(AContactCharacter, RepTorso, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AContactCharacter, RepMantle, COND_SimulatedOnly);
}

bool AContactCharacter::IsMantling() const
{
	float Phase = 0.f;
	return GetActiveMantle(Phase) != nullptr;
}

const FContactMantle* AContactCharacter::GetActiveMantle(float& OutPhase) const
{
	OutPhase = 0.f;
	const UContactMovementComponent* Move = GetContactMovement();
	if (Move && Move->IsMantling() && Move->Mantle.IsActive())
	{
		OutPhase = Move->Mantle.Phase();
		return &Move->Mantle;
	}
	if (GetLocalRole() == ROLE_SimulatedProxy && ProxyMantle.IsActive())
	{
		OutPhase = ProxyMantle.Phase();
		return &ProxyMantle;
	}
	return nullptr;
}

void AContactCharacter::OnRep_Mantle()
{
	if (RepMantle.Kind == 0)
	{
		ProxyMantle = FContactMantle();
		return;
	}
	ProxyMantle = FContactMantle();
	ProxyMantle.Kind = static_cast<EContactMantleKind>(RepMantle.Kind);
	ProxyMantle.Start = RepMantle.Start;
	ProxyMantle.Rise = RepMantle.Rise;
	ProxyMantle.End = RepMantle.End;
	ProxyMantle.Edge = RepMantle.Edge;
	ProxyMantle.FarEdge = RepMantle.FarEdge;
	ProxyMantle.TopZ = RepMantle.TopZ;
	ProxyMantle.Duration = FMath::Max(RepMantle.Duration, 0.2f);
	ProxyMantle.Radius = GetCapsuleComponent()->GetScaledCapsuleRadius();
	ProxyMantle.Height = RepMantle.TopZ - (static_cast<float>(RepMantle.Start.Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	ProxyMantle.Elapsed = 0.08f; // the news arrives a little after the climb began
}

void AContactCharacter::UpdateMantle(float DeltaTime)
{
	UContactMovementComponent* Move = GetContactMovement();
	if (!Move)
	{
		return;
	}
	if (HasAuthority())
	{
		const bool bOn = Move->IsMantling() && Move->Mantle.IsActive();
		if (bOn && RepMantle.Kind == 0)
		{
			RepMantle.Kind = static_cast<uint8>(Move->Mantle.Kind);
			RepMantle.Serial = ++MantleSerial;
			RepMantle.Start = Move->Mantle.Start;
			RepMantle.Rise = Move->Mantle.Rise;
			RepMantle.End = Move->Mantle.End;
			RepMantle.Edge = Move->Mantle.Edge;
			RepMantle.FarEdge = Move->Mantle.FarEdge;
			RepMantle.TopZ = Move->Mantle.TopZ;
			RepMantle.Duration = Move->Mantle.Duration;
		}
		else if (!bOn && RepMantle.Kind != 0)
		{
			RepMantle = FContactRepMantle();
			RepMantle.Serial = ++MantleSerial;
		}
	}
	if (GetLocalRole() == ROLE_SimulatedProxy && ProxyMantle.IsActive())
	{
		ProxyMantle.Elapsed += DeltaTime;
		if (ProxyMantle.Elapsed > ProxyMantle.Duration + 0.6f)
		{
			ProxyMantle = FContactMantle();
		}
	}

	ActionPose.Reset();
	float Phase = 0.f;
	if (const FContactMantle* M = GetActiveMantle(Phase))
	{
		if (GetNetMode() != NM_DedicatedServer)
		{
			const FVector Feet = GetActorLocation() - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			ContactActionPoses::BuildMantle(*M, Phase, Feet, ActionPose);
		}
	}
}

void AContactCharacter::OnRep_RepBody()
{
	// Authoritative physiology reconciles the locally predicted one (the server is the source of truth for sprint reserves).
	Physiology.Reconcile(static_cast<float>(RepBody.WPrimeQ) / 255.f, static_cast<float>(RepBody.ChronicQ) / 255.f, 0.35f);
}

bool AContactCharacter::ServerSendTorso_Validate(uint16 YawQ, int8 FlexQ)
{
	return true; // rate/angle plausibility checks belong to the AntiCheat module (not implemented yet)
}

void AContactCharacter::ServerSendTorso_Implementation(uint16 YawQ, int8 FlexQ)
{
	RepTorso.YawQ = YawQ;
	RepTorso.FlexQ = FlexQ;
}

// ---------------------------------------------------------------------------------------------------------------------
// Input API
// ---------------------------------------------------------------------------------------------------------------------

void AContactCharacter::MoveInput(FVector2D RightForward)
{
	if (IsIncapacitated() || DownLevel > 0.6f) { RightForward = FVector2D::ZeroVector; }   // out cold, dead or thrown about: the legs do nothing
	if (InputRecorder && GetWorld()) { InputRecorder->Record(GetWorld()->GetTimeSeconds(), FContactInputEvent::Move, RightForward.X, RightForward.Y); }
	const FRotator YawRot(0.f, Torso.GetYaw(), 0.f);
	const FRotationMatrix Basis(YawRot);
	AddMovementInput(Basis.GetUnitAxis(EAxis::X), RightForward.Y);
	AddMovementInput(Basis.GetUnitAxis(EAxis::Y), RightForward.X);
}

void AContactCharacter::LookInput(float YawDelta, float PitchDelta)
{
	if (InputRecorder && GetWorld()) { InputRecorder->Record(GetWorld()->GetTimeSeconds(), FContactInputEvent::Look, YawDelta, PitchDelta); }
	AddControllerYawInput(YawDelta);
	AddControllerPitchInput(PitchDelta);
}

void AContactCharacter::ApplyRecoil(float PitchUpDeg, float YawDeg)
{
	// The shot is an impulse. The view reaches the top of the kick shortly afterwards and the spring brings it back down,
	// the way the shoulder and arms absorb the push and return the weapon toward the point of aim.
	if (!Controller) { return; }
	if (!IsLocallyControlled() && !bForceLocalSimulationForTests) { return; }

	constexpr float Omega = 22.f;
	constexpr float PeakPerImpulse = 1.f / (Omega * 2.7182818f);
	const float Stance = FMath::Clamp(GetCurrentStanceLevel() / ContactStance::MaxLevel, 0.f, 1.f);
	const float StanceScale = FMath::Lerp(1.f, 0.62f, Stance);
	const float MoveScale = GetVelocity().Size2D() > 180.f ? 1.18f : 1.f;
	const float Strength = 1.8f * StanceScale * MoveScale;

	if (RecoilSinceShot > 0.35f) { RecoilBurstShots = 0; }
	++RecoilBurstShots;
	RecoilSinceShot = 0.f;

	// Later rounds of a burst climb a little more as the shooter's hold loosens.
	const float BurstScale = 1.f + FMath::Min(RecoilBurstShots - 1, 12) * 0.025f;
	const float PeakPitch = FMath::Abs(PitchUpDeg) * Strength * BurstScale;
	RecoilPitchVelocity += PeakPitch / PeakPerImpulse;

	// Sideways recoil keeps a direction for a few rounds and then wanders across, instead of jumping left and right at random.
	if (RecoilBurstShots == 1 || FMath::FRand() < 0.18f)
	{
		RecoilDrift = FMath::FRandRange(0.35f, 1.f) * (FMath::FRand() < 0.5f ? -1.f : 1.f);
	}
	const float YawAmount = FMath::Abs(YawDeg) * Strength * BurstScale;
	const float PeakYaw = YawAmount * (0.65f * RecoilDrift + 0.35f * FMath::FRandRange(-1.f, 1.f));
	RecoilYawVelocity += PeakYaw / PeakPerImpulse;

	// Part of each kick stays while the burst continues, so automatic fire climbs and has to be pulled back down.
	RecoilResidualPitch = FMath::Min(RecoilResidualPitch + PeakPitch * 0.28f, 6.f);
	RecoilResidualYaw = FMath::Clamp(RecoilResidualYaw + PeakYaw * 0.18f, -2.f, 2.f);
}

void AContactCharacter::UpdateViewRecoil(float DeltaTime)
{
	if (!Controller || DeltaTime <= 0.f) { return; }
	if (RecoilViewPitch == 0.f && RecoilViewYaw == 0.f && RecoilPitchVelocity == 0.f && RecoilYawVelocity == 0.f
		&& RecoilResidualPitch == 0.f && RecoilResidualYaw == 0.f)
	{
		RecoilSinceShot += DeltaTime;
		return;
	}

	RecoilSinceShot += DeltaTime;
	// Once firing stops, the remaining climb settles back to where the shooter was aiming.
	if (RecoilSinceShot > 0.25f)
	{
		const float Settle = FMath::Exp(-DeltaTime / 0.55f);
		RecoilResidualPitch *= Settle;
		RecoilResidualYaw *= Settle;
		if (RecoilResidualPitch < 0.002f) { RecoilResidualPitch = 0.f; }
		if (FMath::Abs(RecoilResidualYaw) < 0.002f) { RecoilResidualYaw = 0.f; }
	}

	constexpr float Omega = 22.f;
	constexpr float Damping = 2.f * Omega * 0.92f;   // nearly critically damped, with a slight settle
	const float OldPitch = RecoilViewPitch;
	const float OldYaw = RecoilViewYaw;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaTime / 0.004f), 1, 32);
	const float H = DeltaTime / Steps;
	for (int32 i = 0; i < Steps; ++i)
	{
		RecoilPitchVelocity += (Omega * Omega * (RecoilResidualPitch - RecoilViewPitch) - Damping * RecoilPitchVelocity) * H;
		RecoilYawVelocity += (Omega * Omega * (RecoilResidualYaw - RecoilViewYaw) - Damping * RecoilYawVelocity) * H;
		RecoilViewPitch += RecoilPitchVelocity * H;
		RecoilViewYaw += RecoilYawVelocity * H;
	}
	if (RecoilResidualPitch == 0.f && FMath::Abs(RecoilViewPitch) < 0.001f && FMath::Abs(RecoilPitchVelocity) < 0.01f)
	{
		RecoilViewPitch = 0.f;
		RecoilPitchVelocity = 0.f;
	}
	if (RecoilResidualYaw == 0.f && FMath::Abs(RecoilViewYaw) < 0.001f && FMath::Abs(RecoilYawVelocity) < 0.01f)
	{
		RecoilViewYaw = 0.f;
		RecoilYawVelocity = 0.f;
	}

	// Only the change caused by recoil is added, so the player's own aim input stays as it was.
	const float DeltaPitch = RecoilViewPitch - OldPitch;
	const float DeltaYaw = RecoilViewYaw - OldYaw;
	if (FMath::IsNearlyZero(DeltaPitch) && FMath::IsNearlyZero(DeltaYaw)) { return; }
	FRotator R = Controller->GetControlRotation();
	R.Pitch = FRotator::NormalizeAxis(R.Pitch) + DeltaPitch;
	R.Yaw = FRotator::NormalizeAxis(R.Yaw + DeltaYaw);
	float AppliedPitch = DeltaPitch;
	if (const APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (PC->PlayerCameraManager)
		{
			const float Before = R.Pitch;
			R.Pitch = FMath::Clamp(R.Pitch, PC->PlayerCameraManager->ViewPitchMin, PC->PlayerCameraManager->ViewPitchMax);
			AppliedPitch -= Before - R.Pitch;
		}
	}
	RecoilViewPitch = OldPitch + AppliedPitch;
	Controller->SetControlRotation(R);
}

void AContactCharacter::SetSprintHeld(bool bHeld)
{
	if (InputRecorder && GetWorld()) { InputRecorder->Record(GetWorld()->GetTimeSeconds(), FContactInputEvent::Sprint, bHeld ? 1.f : 0.f); }
	if (UContactMovementComponent* Move = GetContactMovement())
	{
		Move->SetWantsSprint(bHeld);
	}
}

void AContactCharacter::ToggleWalkRun()
{
	if (InputRecorder && GetWorld()) { InputRecorder->Record(GetWorld()->GetTimeSeconds(), FContactInputEvent::WalkRun); }
	if (UContactMovementComponent* Move = GetContactMovement())
	{
		Move->SetWantsRun(!Move->bWantsRun);
	}
}

void AContactCharacter::ToggleStance(EContactStance Stance)
{
	if (InputRecorder && GetWorld()) { InputRecorder->Record(GetWorld()->GetTimeSeconds(), FContactInputEvent::Stance, static_cast<float>(Stance)); }
	if (UContactMovementComponent* Move = GetContactMovement())
	{
		Move->SetDesiredStance(Move->DesiredStance == Stance ? EContactStance::Standing : Stance);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------------------------------------------------

namespace
{
	/** Reference-pose transform of one bone in its mesh's component space. */
	bool ContactRefBoneComponentSpace(const USkeletalMeshComponent* Mesh, FName Bone, FTransform& Out)
	{
		const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
		if (!Asset) { return false; }
		const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
		int32 Index = Ref.FindBoneIndex(Bone);
		if (Index == INDEX_NONE) { return false; }
		Out = FTransform::Identity;
		while (Index != INDEX_NONE)
		{
			Out = Out * Ref.GetRefBonePose()[Index];
			Index = Ref.GetParentIndex(Index);
		}
		return true;
	}

	/**
	 * Direction the face points, taken from the head bone so it follows a head that turns and a body that has fallen.
	 * The reference pose faces the way the mesh faces; that direction is carried in the head bone's own frame.
	 */
	bool ContactHeadFaceFrame(const USkeletalMeshComponent* Mesh, FName Bone, float MeshYawToActor, FVector& OutForward, FVector& OutUp)
	{
		FTransform RefHead;
		if (!ContactRefBoneComponentSpace(Mesh, Bone, RefHead)) { return false; }
		const FQuat HeadNow = Mesh->GetBoneQuaternion(Bone, EBoneSpaces::WorldSpace);
		// The mesh component is yawed by MeshYawToActor so that the mesh faces the actor's +X.
		const FVector FaceCS = FRotator(0.f, -MeshYawToActor, 0.f).Vector();
		const FQuat RefQ = RefHead.GetRotation();
		// This direction points out of the visible face. Turning it around put the marker on the back of the head and blurred only that side.
		OutForward = HeadNow.RotateVector(RefQ.UnrotateVector(FaceCS)).GetSafeNormal();
		OutUp = HeadNow.RotateVector(RefQ.UnrotateVector(FVector::UpVector)).GetSafeNormal();
		return !OutForward.IsNearlyZero();
	}
}

void AContactCharacter::SyncFaceMarker(UStaticMeshComponent* Marker, UContactSoldierBodyComponent* Body, AActor* Owner)
{
	if (!Marker) { return; }
	Marker->bRenderInMainPass = false;
	Marker->bRenderInDepthPass = false;
	if (!Owner) { return; }

	FVector FaceForward = Owner->GetActorForwardVector();
	FVector FaceUp = Owner->GetActorUpVector();
	FVector Head = Marker->GetComponentLocation();
	const bool bBoundBody = Body && Body->IsBound();
	if (bBoundBody)
	{
		if (Body->GetBoneIndex(TEXT("Head")) == INDEX_NONE) { return; }
		// Visible face is on the retargeted soldier, not the mannequin — track that Head in world space.
		Head = Body->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace);
		ContactHeadFaceFrame(Body, TEXT("Head"), Body->GetFaceYawOffset(), FaceForward, FaceUp);
		// The marker sits on the face of the head as it is turned now, including when a dead body lies on the ground.
		const FVector Face = Head + FaceForward * 7.f + FaceUp * 1.5f;
		if (Marker->GetAttachParent())
		{
			Marker->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		}
		Marker->SetWorldLocation(Face);
		Marker->SetWorldScale3D(FVector(0.18f));
		Marker->SetCastShadow(false);
	}
	else if (const USkeletalMeshComponent* Mannequin = Cast<USkeletalMeshComponent>(Marker->GetAttachParent()))
	{
		// Mannequin-only body: the marker stays attached to the mannequin head. That mesh is turned -90 degrees to face the actor.
		Head = Mannequin->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace);
		ContactHeadFaceFrame(Mannequin, TEXT("head"), -90.f, FaceForward, FaceUp);
	}
	else if (Marker->GetAttachParent())
	{
		return;
	}

	// The owner's own head is never blurred.
	const APawn* OwnerPawn = Cast<APawn>(Owner);
	// Only the person looking through the chest camera. AI controllers also count as "locally controlled" on a standalone game.
	if (OwnerPawn && OwnerPawn->GetController() && OwnerPawn->GetController()->IsLocalPlayerController())
	{
		if (Marker->bRenderCustomDepth) { Marker->SetRenderCustomDepth(false); }
		return;
	}

	// Blur only while the camera looks at the front or a side of the face. From behind the head the marker writes nothing.
	bool bFaceTowardCamera = true;
	const UWorld* World = Owner->GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	// A camera manager that has never produced a view (headless tests) has no viewpoint to judge from, so the marker stays on.
	if (PC && PC->PlayerCameraManager && PC->PlayerCameraManager->GetCameraCacheTime() > 0.f)
	{
		const FVector ToCamera = (PC->PlayerCameraManager->GetCameraLocation() - Head).GetSafeNormal();
		if (!ToCamera.IsNearlyZero())
		{
			// Sides of the head are about 90 degrees from the face direction; the back is beyond that.
			bFaceTowardCamera = FVector::DotProduct(FaceForward, ToCamera) > -0.2f;
		}
	}
	if (Marker->bRenderCustomDepth != bFaceTowardCamera)
	{
		Marker->SetRenderCustomDepth(bFaceTowardCamera);
	}
}

void AContactCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	SyncFaceMarker(FaceMarker, SoldierBody, this);
	if (bRejectedController)
	{
		return;
	}
	UpdateViewRecoil(DeltaTime);
	StepBodySimulation(DeltaTime);
}

void AContactCharacter::StepBodySimulation(float DeltaTime)
{
	UContactMovementComponent* Move = GetContactMovement();
	if (!Move || DeltaTime <= 0.f)
	{
		return;
	}

	const bool bAuthority = HasAuthority();
	const bool bSimProxy = GetLocalRole() == ROLE_SimulatedProxy;
	const bool bLocal = IsLocallyControlled() || bForceLocalSimulationForTests;

	// ---- Simulated proxies: stance and surface follow replicated/observed state ----
	if (bSimProxy)
	{
		const float TargetLevel = static_cast<float>(RepBody.StanceLevelQ) / 255.f * ContactStance::MaxLevel;
		const float Before = Move->StanceLevel;
		const float After = Move->ApplyStanceLevel(FMath::FInterpConstantTo(Before, TargetLevel, DeltaTime, 2.5f), false);
		Move->StanceLevelVelocity = (After - Before) / DeltaTime;
		Move->UpdateSurface();
	}

	if (Balance.IsActive()) { Balance.Tick(DeltaTime, FContactBalanceContext::For(*this, Move->StanceLevel)); }
	// Down fast, up at the speed somebody hurt gets up.
	const float DownBefore = DownLevel;
	DownLevel = FMath::FInterpConstantTo(DownLevel, DownTarget, DeltaTime, DownTarget > DownLevel ? 7.f : (DownLevel > 1.f ? 1.7f : 2.2f));
	DownLevelVelocity = (DownLevel - DownBefore) / DeltaTime;
	Move->Modifiers.bStaggering = Balance.IsFighting() || DownLevel > 0.05f;

	const FVector Velocity = GetVelocity();
	const float Speed2D = Velocity.Size2D();
	const bool bGrounded = Move->IsMovingOnGround();
	const FContactSurfaceProfile Surface = ContactSurface::GetProfile(Move->CurrentSurface);

	// ---- Physiology ----
	Physiology.Update(DeltaTime, Speed2D, Move->StanceLevel, Move->GradePercent, Surface.EnergyCostScale, bGrounded);
	Move->Modifiers.FatigueSpeedScale = Physiology.GetSpeedScale(Move->bSprintActive);
	Move->Modifiers.bSprintAllowed = Physiology.CanSprint();
	Move->Modifiers.LoadKg = LoadKg;

	// ---- Gait ----
	FContactGaitOutput GaitOut;
	Gait.Update(DeltaTime, Speed2D, bGrounded, Move->StanceLevel, Surface, Physiology.GetFatigue(), GaitOut);

	// ---- Torso / head ----
	const FContactStanceProfile Prof = ContactStance::Sample(Move->StanceLevel);
	const float HipYaw = GetActorRotation().Yaw;
	if (bLocal)
	{
		FRotator Head = Controller ? Controller->GetControlRotation() : GetActorRotation();
		Head.Normalize();

		// The view has to answer the mouse. The chest still carries the camera (so the picture is never perfectly rigid), but it follows
		// quickly and almost without a dead zone; shouldered (aiming) it follows the head exactly, so sights, view and bullets agree.
		const float Brace = FMath::Clamp(GetAimBrace(), 0.f, 1.f);
		FContactTorsoSettings TS = Torso.GetSettings();
		TS.YawDeadzoneDeg = FMath::Lerp(TorsoYawDeadzoneDeg, 0.05f, Brace);
		TS.PitchDeadzoneDeg = FMath::Lerp(TorsoPitchDeadzoneDeg, 0.05f, Brace);
		TS.YawGain = FMath::Lerp(12.f, 30.f, Brace);
		TS.YawMaxRateDegPerSec = FMath::Lerp(560.f, 1400.f, Brace);
		TS.YawMaxAccelDegPerSec2 = FMath::Lerp(5000.f, 30000.f, Brace);
		TS.PitchGain = FMath::Lerp(12.f, 30.f, Brace);
		TS.PitchMaxRateDegPerSec = FMath::Lerp(380.f, 1000.f, Brace);
		TS.PitchMaxAccelDegPerSec2 = FMath::Lerp(4000.f, 25000.f, Brace);
		TS.HeadExtraPitchDeg = 0.f;   // the mouse stops exactly where the chest can no longer follow (no dead mouse travel)
		Torso.Configure(TS);

		// The lens is strapped on tilted up by MountPitchDeg. Without this compensation the picture's centre would sit that many degrees above
		// where the head (and so the rifle and the bullets) point.
		const float MountPitch = ChestCamera ? ChestCamera->Settings.MountPitchDeg : 0.f;
		// Upright, the picture may tilt further than the bare spine ladder allows (a person tips the head and shoulders back to look up at a roof);
		// lying down the original limits stand (a prone soldier cannot lift the chest to the horizon).
		FContactStanceProfile TorsoProf = Prof;
		const float Upright = 1.f - FMath::Clamp(Move->StanceLevel - 2.f, 0.f, 1.f);
		TorsoProf.MaxTorsoFlex += 20.f * Upright;
		TorsoProf.MinTorsoFlex -= 10.f * Upright;
		Torso.Update(DeltaTime, Head.Yaw, Head.Pitch - MountPitch, HipYaw, TorsoProf);

		if (const APlayerController* PC = Cast<APlayerController>(Controller))
		{
			if (PC->PlayerCameraManager)
			{
				float MinPitch, MaxPitch;
				FContactTorsoModel::GetHeadPitchRange(TorsoProf, Torso.GetSettings(), MinPitch, MaxPitch);
				PC->PlayerCameraManager->ViewPitchMin = FMath::Clamp(MinPitch + MountPitch, -89.9f, 89.9f);
				PC->PlayerCameraManager->ViewPitchMax = FMath::Clamp(MaxPitch + MountPitch, -89.9f, 89.9f);
			}
		}
	}
	else
	{
		const float TargetYaw = DequantizeYaw(RepTorso.YawQ);
		const float TargetFlex = DequantizeFlex(RepTorso.FlexQ);
		const float NewYaw = Torso.GetYaw() + FMath::FindDeltaAngleDegrees(Torso.GetYaw(), TargetYaw) * FMath::Clamp(DeltaTime * 12.f, 0.f, 1.f);
		const float NewFlex = FMath::FInterpTo(Torso.GetFlex(), TargetFlex, DeltaTime, 12.f);
		Torso.SetState(NewYaw, NewFlex);
	}

	BuildBodyMotion(DeltaTime, GaitOut);
	if (GaitOut.StepIndex != LastStepIndex)
	{
		LastStepIndex = GaitOut.StepIndex;
		if (Move->IsMovingOnGround() && Speed2D > 15.f)
		{
			OnFootstep.Broadcast(this, Move->CurrentSurface, FMath::Clamp(Speed2D / 450.f, 0.15f, 1.f) * (1.f - 0.45f * FMath::Clamp(Move->StanceLevel / 3.f, 0.f, 1.f)));
		}
	}

	// ---- Camera: only the owner's machine renders the chest camera ----
	const int32 Chase = CVarContactChase.GetValueOnGameThread();
	const bool bActiveCamera = bLocal && Chase == 0;
	if (ChestCamera->IsActive() != bActiveCamera)
	{
		ChestCamera->SetActive(bActiveCamera);
	}
	if (DebugCamera)
	{
		const bool bChase = bLocal && Chase != 0;
		if (DebugCamera->IsActive() != bChase)
		{
			DebugCamera->SetActive(bChase);
		}
		if (bChase)
		{
			// 1 = behind-right three-quarter, 2 = front, 3 = side, 4 = low behind (prone)
			// 5..7 lock onto the posed hands so a grip can be inspected up close.
			if (Chase >= 5 && SoldierBody && SoldierBody->IsBound())
			{
				const FTransform Gun = bHasHeldItem ? HeldItemWorld : GetActorTransform();
				const FVector RightGrip = Gun.TransformPosition(HeldRightGripLocal);
				const FVector LeftGrip = Gun.TransformPosition(HeldLeftGripLocal);
				if (FParse::Param(FCommandLine::Get(), TEXT("ContactHandDebug")))
				{
				static double GripLogAt = 0.0;
				if (GripLogAt <= 0.0) { GripLogAt = GetWorld()->GetTimeSeconds() + 3.0; }
				else if (GripLogAt > 0.0 && GetWorld()->GetTimeSeconds() >= GripLogAt && GripLogAt < 1.0e8)
				{
					GripLogAt = 1.0e9;
					UE_LOG(LogContact, Display, TEXT("CONTACT grip locals right (%.2f, %.2f, %.2f) left (%.2f, %.2f, %.2f)"), HeldRightGripLocal.X, HeldRightGripLocal.Y, HeldRightGripLocal.Z, HeldLeftGripLocal.X, HeldLeftGripLocal.Y, HeldLeftGripLocal.Z);
					const FTransform GunInv = Gun.Inverse();
					const FVector WristR = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("hand_r"), EBoneSpaces::WorldSpace));
					const FVector ThumbR = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("thumb_03_r"), EBoneSpaces::WorldSpace));
					const FVector MidR = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("middle_03_r"), EBoneSpaces::WorldSpace));
					const FVector WristL = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("hand_l"), EBoneSpaces::WorldSpace));
					const FVector MidL = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("middle_03_l"), EBoneSpaces::WorldSpace));
					const FVector IdxL = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("index_03_l"), EBoneSpaces::WorldSpace));
					const FVector PnkL = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("pinky_03_l"), EBoneSpaces::WorldSpace));
					const FVector ThL = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("thumb_03_l"), EBoneSpaces::WorldSpace));
					UE_LOG(LogContact, Display, TEXT("CONTACT hand gunspace wristR %s thumbR %s midR %s wristL %s thumbL %s indexL %s midL %s pinkyL %s"),
						*(WristR - HeldRightGripLocal).ToCompactString(), *(ThumbR - HeldRightGripLocal).ToCompactString(), *(MidR - HeldRightGripLocal).ToCompactString(),
						*(WristL - HeldLeftGripLocal).ToCompactString(), *(ThL - HeldLeftGripLocal).ToCompactString(), *(IdxL - HeldLeftGripLocal).ToCompactString(),
						*(MidL - HeldLeftGripLocal).ToCompactString(), *(PnkL - HeldLeftGripLocal).ToCompactString());
					if (SoldierBody)
					{
						const FVector SolThumb = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandThumb3"), EBoneSpaces::WorldSpace));
						const FVector SolMid = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandMiddle3"), EBoneSpaces::WorldSpace));
						const FVector SolThumbL = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHandThumb3"), EBoneSpaces::WorldSpace));
						const FVector SolIdx = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandIndex3"), EBoneSpaces::WorldSpace));
						const FVector SolRing = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandRing3"), EBoneSpaces::WorldSpace));
						const FVector SolPinky = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandPinky3"), EBoneSpaces::WorldSpace));
						const FVector SolMidL = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHandMiddle3"), EBoneSpaces::WorldSpace));
						const FVector SolIdxL = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHandIndex3"), EBoneSpaces::WorldSpace));
						const FVector SolPnkL = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHandPinky3"), EBoneSpaces::WorldSpace));
						const FVector SolWristR = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace));
						UE_LOG(LogContact, Display, TEXT("CONTACT right wrist soldier %s manny %s"),
							*(SolWristR - HeldRightGripLocal).ToCompactString(), *(WristR - HeldRightGripLocal).ToCompactString());
						const FVector SolIdx1R = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandIndex1"), EBoneSpaces::WorldSpace));
						const FVector ManIdx1R = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("index_01_r"), EBoneSpaces::WorldSpace));
						const FVector ManIdx3R = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("index_03_r"), EBoneSpaces::WorldSpace));
						UE_LOG(LogContact, Display, TEXT("CONTACT right chain soldier knuckle %s tip %s manny knuckle %s tip %s"),
							*(SolIdx1R - HeldRightGripLocal).ToCompactString(), *(SolIdx - HeldRightGripLocal).ToCompactString(),
							*(ManIdx1R - HeldRightGripLocal).ToCompactString(), *(ManIdx3R - HeldRightGripLocal).ToCompactString());
						const FVector SolWristL = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace));
						const FVector SolIdx1L = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHandIndex1"), EBoneSpaces::WorldSpace));
						const FVector ManIdx1L = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("index_01_l"), EBoneSpaces::WorldSpace));
						UE_LOG(LogContact, Display, TEXT("CONTACT left chain soldier wrist %s knuckle %s tip %s manny knuckle %s tip %s"),
							*(SolWristL - HeldLeftGripLocal).ToCompactString(), *(SolIdx1L - HeldLeftGripLocal).ToCompactString(), *(SolIdxL - HeldLeftGripLocal).ToCompactString(),
							*(ManIdx1L - HeldLeftGripLocal).ToCompactString(), *(IdxL - HeldLeftGripLocal).ToCompactString());
						{
							FString Joints;
							for (int32 Side = 0; Side < 2; ++Side)
							{
								for (int32 Finger = 0; Finger < 5; ++Finger)
								{
									Joints += FString::Printf(TEXT(" %d%d"), Side, Finger);
									for (int32 Joint = 0; Joint < 3; ++Joint)
									{
										const FVector P = GunInv.TransformPosition(SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, Finger, Joint), EBoneSpaces::WorldSpace));
										Joints += FString::Printf(TEXT(" (%.1f,%.1f,%.1f)"), P.X, P.Y, P.Z);
									}
								}
							}
							UE_LOG(LogContact, Display, TEXT("CONTACT wrap joints%s"), *Joints);
						}
						UE_LOG(LogContact, Display, TEXT("CONTACT soldier gunspace thumbR %s indexR %s midR %s ringR %s pinkyR %s thumbL %s indexL %s midL %s pinkyL %s"),
							*(SolThumb - HeldRightGripLocal).ToCompactString(), *(SolIdx - HeldRightGripLocal).ToCompactString(), *(SolMid - HeldRightGripLocal).ToCompactString(),
							*(SolRing - HeldRightGripLocal).ToCompactString(), *(SolPinky - HeldRightGripLocal).ToCompactString(),
							*(SolThumbL - HeldLeftGripLocal).ToCompactString(), *(SolIdxL - HeldLeftGripLocal).ToCompactString(), *(SolMidL - HeldLeftGripLocal).ToCompactString(), *(SolPnkL - HeldLeftGripLocal).ToCompactString());
						const FVector ManHandR2 = GetMesh()->GetBoneLocation(TEXT("hand_r"), EBoneSpaces::WorldSpace);
						const FVector SolHandR2 = SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace);
								UE_LOG(LogContact, Display, TEXT("CONTACT soldier lod forced %d predicted %d override %d"), SoldierBody->GetForcedLOD(), SoldierBody->GetPredictedLODLevel(), SoldierBody->GloveOverride.Num());
								UE_LOG(LogContact, Display, TEXT("CONTACT curl reach manny mid %.1f index %.1f pinky %.1f soldier mid %.1f index %.1f pinky %.1f driverVisible %d"),
							FVector::Dist(ManHandR2, GetMesh()->GetBoneLocation(TEXT("middle_03_r"), EBoneSpaces::WorldSpace)),
							FVector::Dist(ManHandR2, GetMesh()->GetBoneLocation(TEXT("index_03_r"), EBoneSpaces::WorldSpace)),
							FVector::Dist(ManHandR2, GetMesh()->GetBoneLocation(TEXT("pinky_03_r"), EBoneSpaces::WorldSpace)),
							FVector::Dist(SolHandR2, SoldierBody->GetBoneLocation(TEXT("RightHandMiddle3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(SolHandR2, SoldierBody->GetBoneLocation(TEXT("RightHandIndex3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(SolHandR2, SoldierBody->GetBoneLocation(TEXT("RightHandPinky3"), EBoneSpaces::WorldSpace)),
							GetMesh()->IsVisible() ? 1 : 0);
						const FVector SolHandR = SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace);
						const FVector SolIdx1 = SoldierBody->GetBoneLocation(TEXT("RightHandIndex1"), EBoneSpaces::WorldSpace);
						const FVector SolPnk1 = SoldierBody->GetBoneLocation(TEXT("RightHandPinky1"), EBoneSpaces::WorldSpace);
						const FVector SolU = (((SolIdx1 + SolPnk1) * 0.5f) - SolHandR).GetSafeNormal();
						const FVector SolL = (SolPnk1 - SolIdx1).GetSafeNormal();
						const FVector SolPalm = -FVector::CrossProduct(SolU, SolL).GetSafeNormal();
						const FVector ManHandR = GetMesh()->GetBoneLocation(TEXT("hand_r"), EBoneSpaces::WorldSpace);
						const FVector ManIdx1 = GetMesh()->GetBoneLocation(TEXT("index_01_r"), EBoneSpaces::WorldSpace);
						const FVector ManPnk1 = GetMesh()->GetBoneLocation(TEXT("pinky_01_r"), EBoneSpaces::WorldSpace);
						const FVector ManU = (((ManIdx1 + ManPnk1) * 0.5f) - ManHandR).GetSafeNormal();
						const FVector ManL = (ManPnk1 - ManIdx1).GetSafeNormal();
						const FVector ManPalm = -FVector::CrossProduct(ManU, ManL).GetSafeNormal();
						UE_LOG(LogContact, Display, TEXT("CONTACT palm gunspace soldier %s manny %s dot %.2f"),
							*GunInv.TransformVector(SolPalm).ToCompactString(), *GunInv.TransformVector(ManPalm).ToCompactString(),
							FVector::DotProduct(SolPalm, ManPalm));
						const FVector ManIdx = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("index_03_r"), EBoneSpaces::WorldSpace));
						const FVector ManMid = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("middle_03_r"), EBoneSpaces::WorldSpace));
						const FVector ManRing = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("ring_03_r"), EBoneSpaces::WorldSpace));
						const FVector ManPinky = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("pinky_03_r"), EBoneSpaces::WorldSpace));
						UE_LOG(LogContact, Display, TEXT("CONTACT manny gunspace indexR %s midR %s ringR %s pinkyR %s"),
							*(ManIdx - HeldRightGripLocal).ToCompactString(), *(ManMid - HeldRightGripLocal).ToCompactString(),
							*(ManRing - HeldRightGripLocal).ToCompactString(), *(ManPinky - HeldRightGripLocal).ToCompactString());
						const FVector SolMid1 = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandMiddle1"), EBoneSpaces::WorldSpace));
						const FVector SolMid2 = GunInv.TransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandMiddle2"), EBoneSpaces::WorldSpace));
						const FVector ManMid1 = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("middle_01_r"), EBoneSpaces::WorldSpace));
						const FVector ManMid2 = GunInv.TransformPosition(GetMesh()->GetBoneLocation(TEXT("middle_02_r"), EBoneSpaces::WorldSpace));
						UE_LOG(LogContact, Display, TEXT("CONTACT midchain soldier %s %s %s manny %s %s %s"),
							*(SolMid1 - HeldRightGripLocal).ToCompactString(), *(SolMid2 - HeldRightGripLocal).ToCompactString(), *(SolMid - HeldRightGripLocal).ToCompactString(),
							*(ManMid1 - HeldRightGripLocal).ToCompactString(), *(ManMid2 - HeldRightGripLocal).ToCompactString(), *(ManMid - HeldRightGripLocal).ToCompactString());
						// Skin the glove from the current bones without touching the render state, so the screenshot stays honest.
						if (const USkeletalMesh* SkelMesh = SoldierBody->GetSkeletalMeshAsset())
						{
							const FSkeletalMeshRenderData* RenderData = SoldierBody->GetSkeletalMeshRenderData();
							const FReferenceSkeleton& RefSkel = SkelMesh->GetRefSkeleton();
							if (RenderData && RenderData->LODRenderData.Num() > 0)
							{
								const FSkeletalMeshLODRenderData& Lod = RenderData->LODRenderData[0];
								const FPositionVertexBuffer& RefPos = Lod.StaticVertexBuffers.PositionVertexBuffer;
								const FSkinWeightVertexBuffer* Weights = Lod.GetSkinWeightVertexBuffer();
								const TArray<FTransform>& BoneCS = SoldierBody->GetComponentSpaceTransforms();
								const TArray<FMatrix44f>& RefInv = SkelMesh->GetRefBasesInvMatrix();
								const int32 HandBone = RefSkel.FindBoneIndex(TEXT("RightHand"));
								FVector HandRef = FVector::ZeroVector;
								if (HandBone != INDEX_NONE)
								{
									FTransform H = RefSkel.GetRefBonePose()[HandBone];
									for (int32 P = RefSkel.GetParentIndex(HandBone); P != INDEX_NONE; P = RefSkel.GetParentIndex(P)) { H = H * RefSkel.GetRefBonePose()[P]; }
									HandRef = H.GetLocation();
								}
								auto SectionBone = [&](int32 Vertex, int32 Influence) -> int32
								{
									for (const FSkelMeshRenderSection& Sec : Lod.RenderSections)
									{
										if (Vertex >= static_cast<int32>(Sec.BaseVertexIndex) && Vertex < static_cast<int32>(Sec.BaseVertexIndex + Sec.NumVertices))
										{
											const int32 Local = Weights->GetBoneIndex(Vertex, Influence);
											return Sec.BoneMap.IsValidIndex(Local) ? Sec.BoneMap[Local] : INDEX_NONE;
										}
									}
									return INDEX_NONE;
								};
								auto SkinVert = [&](int32 Vertex) -> FVector
								{
									const FVector Ref(RefPos.VertexPosition(Vertex));
									FVector Acc = FVector::ZeroVector;
									float WSum = 0.f;
									if (SoldierBody->GloveOverride.IsValidIndex(Vertex))
									{
										const FSkelMeshSkinWeightInfo& Info = SoldierBody->GloveOverride[Vertex];
										for (int32 Inf = 0; Inf < MAX_TOTAL_INFLUENCES; ++Inf)
										{
											const float W = Info.Weights[Inf] / 255.f;
											if (W <= 0.f) { continue; }
											const int32 Bone = Info.Bones[Inf];
											if (!BoneCS.IsValidIndex(Bone) || !RefInv.IsValidIndex(Bone)) { continue; }
											Acc += BoneCS[Bone].TransformPosition(FVector(RefInv[Bone].TransformPosition(FVector3f(Ref)))) * W;
											WSum += W;
										}
									}
									else
									{
										const int32 MaxInf = Weights ? Weights->GetMaxBoneInfluences() : 0;
										for (int32 Inf = 0; Inf < MaxInf; ++Inf)
										{
											const float W = Weights->GetBoneWeight(Vertex, Inf) / 255.f;
											if (W <= 0.f) { continue; }
											const int32 Bone = SectionBone(Vertex, Inf);
											if (!BoneCS.IsValidIndex(Bone) || !RefInv.IsValidIndex(Bone)) { continue; }
											Acc += BoneCS[Bone].TransformPosition(FVector(RefInv[Bone].TransformPosition(FVector3f(Ref)))) * W;
											WSum += W;
										}
									}
									if (WSum > 0.f) { Acc /= WSum; }
									return SoldierBody->GetComponentTransform().TransformPosition(Acc);
								};
								auto Dominant = [&](int32 Vertex) -> int32
								{
									int32 Best = INDEX_NONE; float BestW = -1.f;
									if (SoldierBody->GloveOverride.IsValidIndex(Vertex))
									{
										const FSkelMeshSkinWeightInfo& Info = SoldierBody->GloveOverride[Vertex];
										for (int32 Inf = 0; Inf < MAX_TOTAL_INFLUENCES; ++Inf)
										{
											if (Info.Weights[Inf] > BestW) { BestW = Info.Weights[Inf]; Best = Info.Bones[Inf]; }
										}
										return Best;
									}
									const int32 MaxInf = Weights ? Weights->GetMaxBoneInfluences() : 0;
									for (int32 Inf = 0; Inf < MaxInf; ++Inf)
									{
										const float W = Weights->GetBoneWeight(Vertex, Inf);
										if (W > BestW) { BestW = W; Best = SectionBone(Vertex, Inf); }
									}
									return Best;
								};
								FVector Lowest = FVector::ZeroVector; float LowestZ = 1.e9f; int32 LowestBone = INDEX_NONE; int32 Counted = 0;
								FVector TipSkin[5]; float TipBest[5];
								static const TCHAR* TipNames[5] = { TEXT("RightHandThumb3"), TEXT("RightHandIndex3"), TEXT("RightHandMiddle3"), TEXT("RightHandRing3"), TEXT("RightHandPinky3") };
								FVector TipRef[5];
								for (int32 t = 0; t < 5; ++t)
								{
									TipBest[t] = 1.e9f; TipSkin[t] = FVector::ZeroVector;
									const int32 B = RefSkel.FindBoneIndex(TipNames[t]);
									FTransform X = B == INDEX_NONE ? FTransform::Identity : RefSkel.GetRefBonePose()[B];
									for (int32 P = B == INDEX_NONE ? INDEX_NONE : RefSkel.GetParentIndex(B); P != INDEX_NONE; P = RefSkel.GetParentIndex(P)) { X = X * RefSkel.GetRefBonePose()[P]; }
									TipRef[t] = X.GetLocation();
								}
								const int32 VertN = Weights ? FMath::Min(static_cast<int32>(RefPos.GetNumVertices()), static_cast<int32>(Weights->GetNumVertices())) : 0;
								for (int32 V = 0; V < VertN; ++V)
								{
									const FVector R(RefPos.VertexPosition(V));
									for (int32 t = 0; t < 5; ++t)
									{
										const float D = FVector::DistSquared(R, TipRef[t]);
										if (D < TipBest[t]) { TipBest[t] = D; TipSkin[t] = SkinVert(V); }
									}
									if (HandBone == INDEX_NONE || FVector::Dist(R, HandRef) > 28.f) { continue; }
									const int32 Dom = Dominant(V);
									const FString DomName = RefSkel.IsValidIndex(Dom) ? RefSkel.GetBoneName(Dom).ToString() : FString();
									if (!(DomName.StartsWith(TEXT("RightHand")))) { continue; }
									const FVector Wpos = SkinVert(V);
									const float Z = (GunInv.TransformPosition(Wpos) - HeldRightGripLocal).Z;
									++Counted;
									if (Z < LowestZ) { LowestZ = Z; Lowest = GunInv.TransformPosition(Wpos) - HeldRightGripLocal; LowestBone = Dom; }
								}
								UE_LOG(LogContact, Display, TEXT("CONTACT gloveskin verts %d lowest %s bone %s"), Counted, *Lowest.ToCompactString(),
									RefSkel.IsValidIndex(LowestBone) ? *RefSkel.GetBoneName(LowestBone).ToString() : TEXT("none"));
								{
									FString LowLine;
									int32 LowShown = 0;
									for (int32 V = 0; V < VertN && LowShown < 14; ++V)
									{
										const FVector R(RefPos.VertexPosition(V));
										if (HandBone == INDEX_NONE || FVector::Dist(R, HandRef) > 28.f) { continue; }
										const int32 Dom = Dominant(V);
										const FString DomName = RefSkel.IsValidIndex(Dom) ? RefSkel.GetBoneName(Dom).ToString() : FString();
										if (!DomName.StartsWith(TEXT("RightHand")) && DomName != TEXT("RightForeArm")) { continue; }
										const FVector G = GunInv.TransformPosition(SkinVert(V)) - HeldRightGripLocal;
										if (G.Z > -6.5f) { continue; }
										LowLine += FString::Printf(TEXT(" v%d %s posed%s rest%s"), V, *DomName, *G.ToCompactString(), *(R - HandRef).ToCompactString());
										++LowShown;
									}
									UE_LOG(LogContact, Display, TEXT("CONTACT lowskin%s"), *LowLine);

									auto AxisLog = [&](const TCHAR* Label, USkeletalMeshComponent* Comp, FName Fore, FName Hand, FName Index, FName Pinky)
									{
										const FVector F = Comp->GetBoneLocation(Fore, EBoneSpaces::WorldSpace);
										const FVector H = Comp->GetBoneLocation(Hand, EBoneSpaces::WorldSpace);
										const FVector I = Comp->GetBoneLocation(Index, EBoneSpaces::WorldSpace);
										const FVector P = Comp->GetBoneLocation(Pinky, EBoneSpaces::WorldSpace);
										const FVector ForeDir = GunInv.TransformVector((H - F).GetSafeNormal());
										const FVector HandDir = GunInv.TransformVector((((I + P) * 0.5f) - H).GetSafeNormal());
										const FQuat ForeQ = Comp->GetBoneQuaternion(Fore, EBoneSpaces::WorldSpace);
										const FQuat HandQ = Comp->GetBoneQuaternion(Hand, EBoneSpaces::WorldSpace);
										const FQuat Rel = (ForeQ.Inverse() * HandQ).GetNormalized();
										UE_LOG(LogContact, Display, TEXT("CONTACT wristaxis %s foreDir %s handDir %s bend %.1f relRot %s angle %.1f"),
											Label, *ForeDir.ToCompactString(), *HandDir.ToCompactString(),
											FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ForeDir, HandDir), -1.f, 1.f))),
											*Rel.Rotator().ToCompactString(), FMath::RadiansToDegrees(Rel.GetAngle()));
									};
									AxisLog(TEXT("soldierR"), SoldierBody, TEXT("RightForeArm"), TEXT("RightHand"), TEXT("RightHandIndex1"), TEXT("RightHandPinky1"));
									AxisLog(TEXT("mannyR"), GetMesh(), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("index_01_r"), TEXT("pinky_01_r"));
									AxisLog(TEXT("soldierL"), SoldierBody, TEXT("LeftForeArm"), TEXT("LeftHand"), TEXT("LeftHandIndex1"), TEXT("LeftHandPinky1"));
									AxisLog(TEXT("mannyL"), GetMesh(), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("index_01_l"), TEXT("pinky_01_l"));
								}
								{
									int32 Hang = 0;
									FVector HangRest = FVector::ZeroVector;
									float HangRestZ = 1.e9f;
									for (int32 V = 0; V < VertN; ++V)
									{
										const int32 Dom = Dominant(V);
										if (Dom != HandBone) { continue; }
										const FVector Wpos = SkinVert(V);
										const float Z = (GunInv.TransformPosition(Wpos) - HeldRightGripLocal).Z;
										if (Z >= -6.f) { continue; }
										++Hang;
										const FVector R(RefPos.VertexPosition(V));
										if (R.Z < HangRestZ) { HangRestZ = R.Z; HangRest = R - HandRef; }
									}
									float HangSeg = 1.e9f;
									FVector HangRestPos = HangRest + HandRef;
									static const TCHAR* HangFingers[5][3] = {
										{ TEXT("RightHandThumb1"), TEXT("RightHandThumb2"), TEXT("RightHandThumb3") },
										{ TEXT("RightHandIndex1"), TEXT("RightHandIndex2"), TEXT("RightHandIndex3") },
										{ TEXT("RightHandMiddle1"), TEXT("RightHandMiddle2"), TEXT("RightHandMiddle3") },
										{ TEXT("RightHandRing1"), TEXT("RightHandRing2"), TEXT("RightHandRing3") },
										{ TEXT("RightHandPinky1"), TEXT("RightHandPinky2"), TEXT("RightHandPinky3") },
									};
									auto RestBone = [&](const TCHAR* Name) -> FVector
									{
										const int32 B = RefSkel.FindBoneIndex(Name);
										if (B == INDEX_NONE) { return FVector::ZeroVector; }
										FTransform X = RefSkel.GetRefBonePose()[B];
										for (int32 P = RefSkel.GetParentIndex(B); P != INDEX_NONE; P = RefSkel.GetParentIndex(P)) { X = X * RefSkel.GetRefBonePose()[P]; }
										return X.GetLocation();
									};
									for (int32 F = 0; F < 5; ++F)
									{
										const FVector A = RestBone(HangFingers[F][0]);
										const FVector B = RestBone(HangFingers[F][1]);
										const FVector C = RestBone(HangFingers[F][2]);
										auto SegD = [](const FVector& P, const FVector& S0, const FVector& S1)
										{
											const FVector AB = S1 - S0;
											const float LenSq = AB.SizeSquared();
											const float T = LenSq > 1.e-4f ? FMath::Clamp(static_cast<float>(FVector::DotProduct(P - S0, AB) / LenSq), 0.f, 1.f) : 0.f;
											return FVector::Dist(P, S0 + AB * T);
										};
										HangSeg = FMath::Min(HangSeg, SegD(HangRestPos, A, B));
										HangSeg = FMath::Min(HangSeg, SegD(HangRestPos, B, C));
									}
									UE_LOG(LogContact, Display, TEXT("CONTACT gloveskin hang wristVerts %d restOff %s seg %.2f handD %.2f"), Hang, *HangRest.ToCompactString(), HangSeg, HangRest.Size());
								}
								UE_LOG(LogContact, Display, TEXT("CONTACT gloveskin tips thumb %s index %s mid %s ring %s pinky %s"),
									*(GunInv.TransformPosition(TipSkin[0]) - HeldRightGripLocal).ToCompactString(),
									*(GunInv.TransformPosition(TipSkin[1]) - HeldRightGripLocal).ToCompactString(),
									*(GunInv.TransformPosition(TipSkin[2]) - HeldRightGripLocal).ToCompactString(),
									*(GunInv.TransformPosition(TipSkin[3]) - HeldRightGripLocal).ToCompactString(),
									*(GunInv.TransformPosition(TipSkin[4]) - HeldRightGripLocal).ToCompactString());
							}
						}
						if (SoldierBody->GetMeshObject() && FParse::Param(FCommandLine::Get(), TEXT("ContactHandDebug")))
						{
							TArray<FFinalSkinVertex> Skinned;
							SoldierBody->GetCPUSkinnedVertices(Skinned, 0);
							const USkeletalMesh* SkelMesh = SoldierBody->GetSkeletalMeshAsset();
							const FReferenceSkeleton* Ref = SkelMesh ? &SkelMesh->GetRefSkeleton() : nullptr;
							const FSkeletalMeshRenderData* RenderData = SoldierBody->GetSkeletalMeshRenderData();
							const FPositionVertexBuffer* RefPos = (RenderData && RenderData->LODRenderData.Num() > 0) ? &RenderData->LODRenderData[0].StaticVertexBuffers.PositionVertexBuffer : nullptr;
							auto RefCS = [&](int32 Bone) -> FVector
							{
								if (!Ref || Bone == INDEX_NONE) { return FVector::ZeroVector; }
								FTransform X = Ref->GetRefBonePose()[Bone];
								for (int32 P = Ref->GetParentIndex(Bone); P != INDEX_NONE; P = Ref->GetParentIndex(P)) { X = X * Ref->GetRefBonePose()[P]; }
								return X.GetLocation();
							};
							auto TipSkin = [&](FName BoneName, FVector& OutSkin, FVector& OutBone, float& OutGap, int32& OutVert)
							{
								OutSkin = FVector::ZeroVector;
								OutBone = SoldierBody->GetBoneLocation(BoneName, EBoneSpaces::WorldSpace);
								OutGap = -1.f;
								OutVert = INDEX_NONE;
								if (!Ref || !RefPos || Skinned.Num() == 0) { return; }
								const int32 Bone = Ref->FindBoneIndex(BoneName);
								if (Bone == INDEX_NONE) { return; }
								const FVector RefTip = RefCS(Bone);
								float BestD = 1.e9f;
								const int32 Count = FMath::Min(Skinned.Num(), static_cast<int32>(RefPos->GetNumVertices()));
								for (int32 V = 0; V < Count; ++V)
								{
									const float D = FVector::Dist(FVector(RefPos->VertexPosition(V)), RefTip);
									if (D < BestD) { BestD = D; OutVert = V; }
								}
								if (OutVert == INDEX_NONE) { return; }
								OutSkin = SoldierBody->GetComponentTransform().TransformPosition(FVector(Skinned[OutVert].Position));
								OutGap = FVector::Dist(OutSkin, OutBone);
							};
							FVector SkinMid, BoneMid, SkinIdx, BoneIdx, SkinPnk, BonePnk;
							float GapMid = -1.f, GapIdx = -1.f, GapPnk = -1.f;
							int32 VertMid = INDEX_NONE, VertIdx = INDEX_NONE, VertPnk = INDEX_NONE;
							TipSkin(TEXT("RightHandMiddle3"), SkinMid, BoneMid, GapMid, VertMid);
							TipSkin(TEXT("RightHandIndex3"), SkinIdx, BoneIdx, GapIdx, VertIdx);
							TipSkin(TEXT("RightHandPinky3"), SkinPnk, BonePnk, GapPnk, VertPnk);
							FVector SkinM1, BoneM1, SkinM2, BoneM2;
							float GapM1 = -1.f, GapM2 = -1.f;
							int32 VertM1 = INDEX_NONE, VertM2 = INDEX_NONE;
							TipSkin(TEXT("RightHandMiddle1"), SkinM1, BoneM1, GapM1, VertM1);
							TipSkin(TEXT("RightHandMiddle2"), SkinM2, BoneM2, GapM2, VertM2);
							UE_LOG(LogContact, Display, TEXT("CONTACT skinchain cpu %d m1 gap %.2f m2 gap %.2f m3 gap %.2f m1 %s m2 %s"),
								SoldierBody->GetCPUSkinningEnabled() ? 1 : 0, GapM1, GapM2, GapMid,
								*(GunInv.TransformPosition(BoneM1) - HeldRightGripLocal).ToCompactString(),
								*(GunInv.TransformPosition(BoneM2) - HeldRightGripLocal).ToCompactString());
							if (Ref && RefPos && Skinned.Num() > 0)
							{
								const FVector RefA = RefCS(Ref->FindBoneIndex(TEXT("RightHandMiddle1")));
								const FVector RefB = RefCS(Ref->FindBoneIndex(TEXT("RightHandMiddle3")));
								const FVector Axis = RefB - RefA;
								const float AxisLenSq = FMath::Max(Axis.SizeSquared(), 1.f);
								FString Line;
								int32 Kept = 0;
								const int32 Count = FMath::Min(Skinned.Num(), static_cast<int32>(RefPos->GetNumVertices()));
								for (int32 V = 0; V < Count && Kept < 8; ++V)
								{
									const FVector R(RefPos->VertexPosition(V));
									const float T = FVector::DotProduct(R - RefA, Axis) / AxisLenSq;
									if (T < 0.15f || T > 1.05f) { continue; }
									if (FVector::Dist(R, RefA + Axis * T) > 1.6f) { continue; }
									const FVector W = SoldierBody->GetComponentTransform().TransformPosition(FVector(Skinned[V].Position));
									Line += FString::Printf(TEXT(" %.2f:%s"), T, *(GunInv.TransformPosition(W) - HeldRightGripLocal).ToCompactString());
									++Kept;
								}
								UE_LOG(LogContact, Display, TEXT("CONTACT skinpoly%s"), *Line);
							if (RenderData && RenderData->LODRenderData.Num() > 0 && Ref)
							{
								const FSkeletalMeshLODRenderData& Lod = RenderData->LODRenderData[0];
								const int32 MidBone = Ref->FindBoneIndex(TEXT("RightHandMiddle3"));
								const int32 IdxBone = Ref->FindBoneIndex(TEXT("RightHandIndex3"));
								const int32 PnkBone = Ref->FindBoneIndex(TEXT("RightHandPinky3"));
								UE_LOG(LogContact, Display, TEXT("CONTACT lodbones required %d active %d mid %d idx %d pinky %d midReq %d idxReq %d pinkyReq %d"),
									Lod.RequiredBones.Num(), Lod.ActiveBoneIndices.Num(), MidBone, IdxBone, PnkBone,
									Lod.RequiredBones.Contains(static_cast<FBoneIndexType>(MidBone)) ? 1 : 0,
									Lod.RequiredBones.Contains(static_cast<FBoneIndexType>(IdxBone)) ? 1 : 0,
									Lod.RequiredBones.Contains(static_cast<FBoneIndexType>(PnkBone)) ? 1 : 0);
							}
							}
							UE_LOG(LogContact, Display, TEXT("CONTACT skin verts %d mid gap %.2f idx gap %.2f pinky gap %.2f midSkin %s midBone %s idxSkin %s"),
								Skinned.Num(), GapMid, GapIdx, GapPnk,
								*(GunInv.TransformPosition(SkinMid) - HeldRightGripLocal).ToCompactString(),
								*(GunInv.TransformPosition(BoneMid) - HeldRightGripLocal).ToCompactString(),
								*(GunInv.TransformPosition(SkinIdx) - HeldRightGripLocal).ToCompactString());
							UE_LOG(LogContact, Display, TEXT("CONTACT skin world mid %s idx %s pinky %s hand %s"),
								*SkinMid.ToCompactString(), *SkinIdx.ToCompactString(), *SkinPnk.ToCompactString(),
								*SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace).ToCompactString());
						}
					}
				}
				}
				FVector Target = RightGrip;
				FVector Cam = Gun.TransformPosition(HeldRightGripLocal + FVector(-36.f, 34.f, -18.f));
				if (Chase == 6)
				{
					Target = LeftGrip;
					// Side view of the support hand, high enough that the sky does not wash out the wrap.
					Cam = LeftGrip - GetActorRightVector() * 52.f + GetActorForwardVector() * 4.f + FVector(0.f, 0.f, 10.f);
				}
				else if (Chase == 11)
				{
					Target = SoldierBody->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace);
					Cam = Target - GetActorForwardVector() * 70.f + FVector(0.f, 0.f, 6.f);
				}
				else if (Chase >= 12 && Chase <= 15)
				{
					// 12..15: the upper body from the front right, front left, right side and behind, close enough that nothing stands in between.
					static const FVector2D Around[4] = { FVector2D(105.f, 62.f), FVector2D(105.f, -62.f), FVector2D(14.f, 125.f), FVector2D(-112.f, 40.f) };
					Target = SoldierBody->GetBoneLocation(TEXT("Spine"), EBoneSpaces::WorldSpace) + GetActorForwardVector() * 12.f;
					Cam = Target + GetActorForwardVector() * Around[Chase - 12].X + GetActorRightVector() * Around[Chase - 12].Y + FVector(0.f, 0.f, 12.f);
				}
				else if (Chase >= 16 && Chase <= 19)
				{
					// 16..19: both hands on the grip, from straight behind, above, behind on the left, and the front left.
					static const FVector Around[4] = { FVector(-34.f, 1.f, 9.f), FVector(-9.f, -1.f, 42.f), FVector(-30.f, -26.f, 13.f), FVector(32.f, -30.f, 3.f) };
					Target = RightGrip;
					Cam = Gun.TransformPosition(HeldRightGripLocal + Around[Chase - 16]);
				}
				else if (Chase == 7)
				{
					Target = RightGrip;
					Cam = Gun.TransformPosition(HeldRightGripLocal + FVector(-52.f, 104.f, 18.f));
				}
				else if (Chase == 8)
				{
					Target = LeftGrip;
					Cam = Gun.TransformPosition(HeldLeftGripLocal + FVector(-6.f, -10.f, 26.f));
				}
				else if (Chase >= 9)
				{
					Target = (RightGrip + LeftGrip) * 0.5f;
					Cam = Gun.TransformPosition(FVector(8.f, 62.f, 16.f));
					// Inspect holds the magazine off the rifle, out of the grip camera. Frame that hand.
					FString Freeze;
					if (FParse::Value(FCommandLine::Get(), TEXT("-ContactAnimFreeze="), Freeze) && Freeze.StartsWith(TEXT("inspect")))
					{
						Target = Gun.TransformPosition(FVector(36.f, -16.f, 20.f));
						Cam = Gun.TransformPosition(FVector(72.f, -34.f, 28.f));
					}
					else if (FParse::Value(FCommandLine::Get(), TEXT("-ContactAnimFreeze="), Freeze) && Freeze.StartsWith(TEXT("reload")))
					{
						Target = Gun.TransformPosition(FVector(-1.f, 0.f, -16.f));
						Cam = Gun.TransformPosition(FVector(8.f, 58.f, -28.f));
					}
				}
				DebugCamera->SetFieldOfView(48.f);
				DebugCamera->SetWorldLocationAndRotation(Cam, (Target - Cam).Rotation());
				if (SoldierBody && GetWorld() && FParse::Param(FCommandLine::Get(), TEXT("ContactBoneDraw")))
				{
					const float GripMidZ = 0.5f * (HoldGripBottom + HoldGripTop);
					const float GripOutY = HoldGripRight + 2.4f;
					DrawDebugSphere(GetWorld(), Gun.TransformPosition(FVector(HoldGripBack, GripOutY, GripMidZ)), 0.8f, 8, FColor::Red, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), Gun.TransformPosition(FVector(HoldGripFront, GripOutY, GripMidZ)), 0.8f, 8, FColor::Green, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), Gun.TransformPosition(HeldRightGripLocal + FVector(0.f, GripOutY, 0.f)), 0.7f, 8, FColor::Blue, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), Gun.TransformPosition(FVector(HoldGripBack, GripOutY, HoldGripBottom)), 0.6f, 6, FColor::Red, false, 0.f, 0, 0.15f);
					DrawDebugSphere(GetWorld(), Gun.TransformPosition(FVector(HoldGripFront, GripOutY, HoldGripTop)), 0.6f, 6, FColor::Green, false, 0.f, 0, 0.15f);
					// Trigger mesh sits at X -8.4..-7.2. If this lands on the visible trigger, gun space matches the render.
					DrawDebugSphere(GetWorld(), Gun.TransformPosition(FVector(-7.8f, HoldGripRight + 2.4f, 0.2f)), 0.9f, 8, FColor::White, false, 0.f, 0, 0.22f);
					DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(TEXT("RightHandIndex3"), EBoneSpaces::WorldSpace), 1.3f, 8, FColor::Yellow, false, 0.f, 0, 0.25f);
					DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace), 1.3f, 8, FColor::Cyan, false, 0.f, 0, 0.25f);
					const FVector ManPinky = GetMesh()->GetBoneLocation(TEXT("pinky_03_r"), EBoneSpaces::WorldSpace);
					UE_LOG(LogContact, Display, TEXT("CONTACT frames manPinky %s solIndex %s solWrist %s gun %s anchorMatch"),
						*(Gun.InverseTransformPosition(ManPinky)).ToCompactString(),
						*(Gun.InverseTransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHandIndex3"), EBoneSpaces::WorldSpace))).ToCompactString(),
						*(Gun.InverseTransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace))).ToCompactString(),
						*Gun.GetLocation().ToCompactString());
					static const TCHAR* DrawTips[10] = {
						TEXT("RightHand"), TEXT("RightHandThumb3"), TEXT("RightHandIndex3"), TEXT("RightHandMiddle3"), TEXT("RightHandRing3"), TEXT("RightHandPinky3"),
						TEXT("LeftHand"), TEXT("LeftHandThumb3"), TEXT("LeftHandIndex3"), TEXT("LeftHandMiddle3")
					};
					DrawDebugSphere(GetWorld(), GetMesh()->GetBoneLocation(TEXT("hand_l"), EBoneSpaces::WorldSpace), 1.1f, 8, FColor::Magenta, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), GetMesh()->GetBoneLocation(TEXT("index_03_l"), EBoneSpaces::WorldSpace), 0.9f, 8, FColor::White, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), GetMesh()->GetBoneLocation(TEXT("hand_r"), EBoneSpaces::WorldSpace), 1.1f, 8, FColor::Magenta, false, 0.f, 0, 0.2f);
					static const FColor DrawCols[10] = {
						FColor::Green, FColor::Red, FColor::Yellow, FColor::Cyan, FColor::Orange, FColor::Blue,
						FColor::Green, FColor::Red, FColor::Yellow, FColor::Cyan
					};
					for (int32 D = 0; D < 10; ++D)
					{
						DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(DrawTips[D], EBoneSpaces::WorldSpace), 0.7f, 8, DrawCols[D], false, 0.f, 0, 0.15f);
					}
					static double BoneDrawLog = 0.0;
					if (GetWorld()->GetTimeSeconds() > BoneDrawLog)
					{
						BoneDrawLog = GetWorld()->GetTimeSeconds() + 1000.0;
						const FVector RH = SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace);
						const FVector LH = SoldierBody->GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace);
						UE_LOG(LogContact, Display, TEXT("CONTACT posed tips right thumb %.1f index %.1f mid %.1f ring %.1f pinky %.1f left thumb %.1f index %.1f mid %.1f"),
							FVector::Dist(RH, SoldierBody->GetBoneLocation(TEXT("RightHandThumb3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(RH, SoldierBody->GetBoneLocation(TEXT("RightHandIndex3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(RH, SoldierBody->GetBoneLocation(TEXT("RightHandMiddle3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(RH, SoldierBody->GetBoneLocation(TEXT("RightHandRing3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(RH, SoldierBody->GetBoneLocation(TEXT("RightHandPinky3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(LH, SoldierBody->GetBoneLocation(TEXT("LeftHandThumb3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(LH, SoldierBody->GetBoneLocation(TEXT("LeftHandIndex3"), EBoneSpaces::WorldSpace)),
							FVector::Dist(LH, SoldierBody->GetBoneLocation(TEXT("LeftHandMiddle3"), EBoneSpaces::WorldSpace)));
					}
				}
				if (SoldierBody && GetWorld() && FParse::Param(FCommandLine::Get(), TEXT("ContactHandDebug")))
				{
					const FVector SolP = SoldierBody->GetBoneLocation(TEXT("RightHandPinky3"), EBoneSpaces::WorldSpace);
					const FVector ManP = GetMesh()->GetBoneLocation(TEXT("pinky_03_r"), EBoneSpaces::WorldSpace);
					const FVector SolM = SoldierBody->GetBoneLocation(TEXT("RightHandMiddle3"), EBoneSpaces::WorldSpace);
					const FVector ManM = GetMesh()->GetBoneLocation(TEXT("middle_03_r"), EBoneSpaces::WorldSpace);
					DrawDebugSphere(GetWorld(), SolM, 1.2f, 8, FColor::Red, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(TEXT("RightHandMiddle1"), EBoneSpaces::WorldSpace), 1.0f, 6, FColor::Orange, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(TEXT("RightHandMiddle2"), EBoneSpaces::WorldSpace), 1.0f, 6, FColor::Cyan, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(TEXT("RightHandIndex3"), EBoneSpaces::WorldSpace), 1.2f, 8, FColor::Yellow, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), SolP, 1.6f, 8, FColor::Blue, false, 0.f, 0, 0.25f);
					DrawDebugSphere(GetWorld(), ManP, 1.1f, 8, FColor::Magenta, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), ManM, 1.1f, 8, FColor::White, false, 0.f, 0, 0.2f);
					DrawDebugSphere(GetWorld(), SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace), 1.4f, 8, FColor::Green, false, 0.f, 0, 0.2f);
					static const TCHAR* FingerChain[5][4] = {
						{ TEXT("RightHand"), TEXT("RightHandThumb1"), TEXT("RightHandThumb2"), TEXT("RightHandThumb3") },
						{ TEXT("RightHand"), TEXT("RightHandIndex1"), TEXT("RightHandIndex2"), TEXT("RightHandIndex3") },
						{ TEXT("RightHand"), TEXT("RightHandMiddle1"), TEXT("RightHandMiddle2"), TEXT("RightHandMiddle3") },
						{ TEXT("RightHand"), TEXT("RightHandRing1"), TEXT("RightHandRing2"), TEXT("RightHandRing3") },
						{ TEXT("RightHand"), TEXT("RightHandPinky1"), TEXT("RightHandPinky2"), TEXT("RightHandPinky3") },
					};
					for (int32 Finger = 0; Finger < 5; ++Finger)
					{
						for (int32 Joint = 0; Joint < 3; ++Joint)
						{
							DrawDebugLine(GetWorld(),
								SoldierBody->GetBoneLocation(FingerChain[Finger][Joint], EBoneSpaces::WorldSpace),
								SoldierBody->GetBoneLocation(FingerChain[Finger][Joint + 1], EBoneSpaces::WorldSpace),
								FColor::Yellow, false, 0.f, 0, 0.35f);
						}
					}
					static double NextBoneLog = 0.0;
					if (GetWorld()->GetTimeSeconds() >= NextBoneLog)
					{
						NextBoneLog = GetWorld()->GetTimeSeconds() + 2.0;
						FVector RefPinky = SolP;
						if (const USkeletalMesh* Asset = SoldierBody->GetSkeletalMeshAsset())
						{
							const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
							const int32 Bone = Ref.FindBoneIndex(TEXT("RightHandPinky3"));
							if (Bone != INDEX_NONE)
							{
								FTransform X = Ref.GetRefBonePose()[Bone];
								for (int32 P = Ref.GetParentIndex(Bone); P != INDEX_NONE; P = Ref.GetParentIndex(P)) { X = X * Ref.GetRefBonePose()[P]; }
								RefPinky = SoldierBody->GetComponentTransform().TransformPosition(X.GetLocation());
							}
						}
						const TArray<FTransform>& CS = SoldierBody->GetComponentSpaceTransforms();
						const int32 PinkyIdx = SoldierBody->GetBoneIndex(TEXT("RightHandPinky3"));
						const FVector CsPinky = (PinkyIdx != INDEX_NONE && CS.IsValidIndex(PinkyIdx))
							? SoldierBody->GetComponentTransform().TransformPosition(CS[PinkyIdx].GetLocation()) : SolP;
						UE_LOG(LogContact, Display, TEXT("CONTACT bonedist pinky %.2f mid %.2f solP %s manP %s refP %s csP %s poseFromRef %.1f csGap %.2f"),
							FVector::Dist(SolP, ManP), FVector::Dist(SolM, ManM), *SolP.ToCompactString(), *ManP.ToCompactString(),
							*RefPinky.ToCompactString(), *CsPinky.ToCompactString(), FVector::Dist(SolP, RefPinky), FVector::Dist(SolP, CsPinky));
						static const TCHAR* TipSol[5] = { TEXT("RightHandThumb3"), TEXT("RightHandIndex3"), TEXT("RightHandMiddle3"), TEXT("RightHandRing3"), TEXT("RightHandPinky3") };
						static const TCHAR* TipMan[5] = { TEXT("thumb_03_r"), TEXT("index_03_r"), TEXT("middle_03_r"), TEXT("ring_03_r"), TEXT("pinky_03_r") };
						FString TipLine;
						for (int32 Finger = 0; Finger < 5; ++Finger)
						{
							const FVector S = SoldierBody->GetBoneLocation(TipSol[Finger], EBoneSpaces::WorldSpace);
							const FVector M = GetMesh()->GetBoneLocation(TipMan[Finger], EBoneSpaces::WorldSpace);
							TipLine += FString::Printf(TEXT(" %d:%.1f"), Finger, FVector::Dist(S, M));
						}
						UE_LOG(LogContact, Display, TEXT("CONTACT tipgaps%s"), *TipLine);
						const FTransform GunNow = bHasHeldItem ? HeldItemWorld : GetActorTransform();
						const FTransform GunInvNow = GunNow.Inverse();
						FString JointLine;
						static const TCHAR* Joints[6] = { TEXT("RightHand"), TEXT("RightHandIndex1"), TEXT("RightHandIndex2"), TEXT("RightHandIndex3"), TEXT("RightHandPinky2"), TEXT("RightHandPinky3") };
						for (const TCHAR* Joint : Joints)
						{
							const FVector Loc = GunInvNow.TransformPosition(SoldierBody->GetBoneLocation(Joint, EBoneSpaces::WorldSpace)) - HeldRightGripLocal;
							JointLine += FString::Printf(TEXT(" %s=%s"), Joint, *Loc.ToCompactString());
						}
						UE_LOG(LogContact, Display, TEXT("CONTACT joints%s"), *JointLine);
						if (SoldierBody->GetMeshObject())
						{
							TArray<FFinalSkinVertex> SkinnedTips;
							SoldierBody->GetCPUSkinnedVertices(SkinnedTips, 0);
							const USkeletalMesh* TipMesh = SoldierBody->GetSkeletalMeshAsset();
							const FSkeletalMeshRenderData* TipRD = SoldierBody->GetSkeletalMeshRenderData();
							if (TipMesh && TipRD && TipRD->LODRenderData.Num() > 0 && SkinnedTips.Num() > 0)
							{
								const FReferenceSkeleton& TipRef = TipMesh->GetRefSkeleton();
								const FSkeletalMeshLODRenderData& TipLod = TipRD->LODRenderData[0];
								const FPositionVertexBuffer& TipPos = TipLod.StaticVertexBuffers.PositionVertexBuffer;
								const FSkinWeightVertexBuffer* Weights = TipLod.GetSkinWeightVertexBuffer();
								auto RefBone = [&](FName Name) -> FVector
								{
									const int32 Bone = TipRef.FindBoneIndex(Name);
									if (Bone == INDEX_NONE) { return FVector::ZeroVector; }
									FTransform X = TipRef.GetRefBonePose()[Bone];
									for (int32 P = TipRef.GetParentIndex(Bone); P != INDEX_NONE; P = TipRef.GetParentIndex(P)) { X = X * TipRef.GetRefBonePose()[P]; }
									return X.GetLocation();
								};
								static const TCHAR* TipBones[5] = { TEXT("RightHandThumb3"), TEXT("RightHandIndex3"), TEXT("RightHandMiddle3"), TEXT("RightHandRing3"), TEXT("RightHandPinky3") };
								FString SkinLine;
								const int32 Count = FMath::Min(SkinnedTips.Num(), static_cast<int32>(TipPos.GetNumVertices()));
								for (int32 Finger = 0; Finger < 5; ++Finger)
								{
									const FVector RefTip = RefBone(TipBones[Finger]);
									float Best = 1.e9f;
									int32 BestV = INDEX_NONE;
									for (int32 V = 0; V < Count; ++V)
									{
										const float D = FVector::Dist(FVector(TipPos.VertexPosition(V)), RefTip);
										if (D < Best) { Best = D; BestV = V; }
									}
									if (BestV == INDEX_NONE) { continue; }
									const FVector SkinW = SoldierBody->GetComponentTransform().TransformPosition(FVector(SkinnedTips[BestV].Position));
									const FVector SkinG = GunInvNow.TransformPosition(SkinW) - HeldRightGripLocal;
									const FVector BoneG = GunInvNow.TransformPosition(SoldierBody->GetBoneLocation(TipBones[Finger], EBoneSpaces::WorldSpace)) - HeldRightGripLocal;
									FString Dom = TEXT("?");
									if (Weights && Weights->GetNumVertices() > static_cast<uint32>(BestV))
									{
										int32 DomSection = INDEX_NONE, DomVert = BestV;
										// Dominant influence on this vertex.
										const int32 Inf = Weights->GetMaxBoneInfluences();
										float BestW = -1.f;
										int32 BestBone = INDEX_NONE;
										for (int32 I = 0; I < Inf; ++I)
										{
											const float W = Weights->GetBoneWeight(BestV, I) / 65535.f;
											if (W > BestW) { BestW = W; BestBone = Weights->GetBoneIndex(BestV, I); }
										}
										if (TipLod.RenderSections.Num() > 0 && BestBone != INDEX_NONE)
										{
											const TArray<FBoneIndexType>& Map = TipLod.RenderSections[0].BoneMap;
											if (Map.IsValidIndex(BestBone)) { Dom = TipRef.GetBoneName(Map[BestBone]).ToString(); }
											else { Dom = FString::Printf(TEXT("raw%d"), BestBone); }
										}
										(void)DomSection; (void)DomVert;
									}
									SkinLine += FString::Printf(TEXT(" %d skin%s bone%s gap%.1f dom %s refd%.1f"), Finger, *SkinG.ToCompactString(), *BoneG.ToCompactString(), FVector::Dist(SkinG, BoneG), *Dom, Best);
								}
								UE_LOG(LogContact, Display, TEXT("CONTACT meshtips%s"), *SkinLine);
								FString DomTip;
								const FVector HandRef = RefBone(TEXT("RightHand"));
								for (int32 Finger = 0; Finger < 5; ++Finger)
								{
									const int32 Want = TipRef.FindBoneIndex(TipBones[Finger]);
									float BestAlong = -1.f;
									int32 BestV = INDEX_NONE;
									for (int32 V = 0; V < Count; ++V)
									{
										if (!Weights || Weights->GetNumVertices() <= static_cast<uint32>(V)) { continue; }
										float BestW = -1.f; int32 BestBone = INDEX_NONE;
										const int32 Inf = Weights->GetMaxBoneInfluences();
										for (int32 I = 0; I < Inf; ++I)
										{
											const float W = Weights->GetBoneWeight(V, I) / 65535.f;
											if (W > BestW) { BestW = W; BestBone = Weights->GetBoneIndex(V, I); }
										}
										int32 SkelBone = INDEX_NONE;
										if (TipLod.RenderSections.Num() > 0 && TipLod.RenderSections[0].BoneMap.IsValidIndex(BestBone))
										{
											SkelBone = TipLod.RenderSections[0].BoneMap[BestBone];
										}
										SkelBone = INDEX_NONE;
										for (const FSkelMeshRenderSection& Sec : TipLod.RenderSections)
										{
											if (V >= static_cast<int32>(Sec.BaseVertexIndex) && V < static_cast<int32>(Sec.BaseVertexIndex + Sec.NumVertices) && Sec.BoneMap.IsValidIndex(BestBone))
											{
												SkelBone = Sec.BoneMap[BestBone];
												break;
											}
										}
										if (SkelBone != Want) { continue; }
										const float Along = FVector::Dist(FVector(TipPos.VertexPosition(V)), HandRef);
										if (Along > BestAlong) { BestAlong = Along; BestV = V; }
									}
									if (BestV == INDEX_NONE) { DomTip += FString::Printf(TEXT(" %d:none"), Finger); continue; }
									const FVector SkinW = SoldierBody->GetComponentTransform().TransformPosition(FVector(SkinnedTips[BestV].Position));
									const FVector SkinG = GunInvNow.TransformPosition(SkinW) - HeldRightGripLocal;
									const float RestGap = FVector::Dist(FVector(TipPos.VertexPosition(BestV)), RefBone(TipBones[Finger]));
									DomTip += FString::Printf(TEXT(" %d:%s rest%.1f"), Finger, *SkinG.ToCompactString(), RestGap);
								}
								UE_LOG(LogContact, Display, TEXT("CONTACT domtips%s"), *DomTip);
							}
						}
					}
					if (FParse::Param(FCommandLine::Get(), TEXT("ContactRefPose")))
					{
						SoldierBody->SetAnimInstanceClass(nullptr);
						SoldierBody->bPauseAnims = true;
						SoldierBody->RefreshBoneTransforms();
					}
					if (SoldierBody->GetMeshObject())
					{
						TArray<FFinalSkinVertex> SkinnedNow;
						SoldierBody->GetCPUSkinnedVertices(SkinnedNow, 0);
						const USkeletalMesh* MeshAsset = SoldierBody->GetSkeletalMeshAsset();
						const FSkeletalMeshRenderData* RD = SoldierBody->GetSkeletalMeshRenderData();
						if (MeshAsset && RD && RD->LODRenderData.Num() > 0 && SkinnedNow.Num() > 0)
						{
							const FReferenceSkeleton& RefNow = MeshAsset->GetRefSkeleton();
							const FPositionVertexBuffer& RefPosNow = RD->LODRenderData[0].StaticVertexBuffers.PositionVertexBuffer;
							auto BoneCS = [&](FName Name) -> FVector
							{
								const int32 Bone = RefNow.FindBoneIndex(Name);
								if (Bone == INDEX_NONE) { return FVector::ZeroVector; }
								FTransform X = RefNow.GetRefBonePose()[Bone];
								for (int32 P = RefNow.GetParentIndex(Bone); P != INDEX_NONE; P = RefNow.GetParentIndex(P)) { X = X * RefNow.GetRefBonePose()[P]; }
								return X.GetLocation();
							};
							const FVector RefTip = BoneCS(TEXT("RightHandPinky3"));
							float Best = 1.e9f;
							int32 BestV = INDEX_NONE;
							const int32 Count = FMath::Min(SkinnedNow.Num(), static_cast<int32>(RefPosNow.GetNumVertices()));
							for (int32 V = 0; V < Count; ++V)
							{
								const float D = FVector::Dist(FVector(RefPosNow.VertexPosition(V)), RefTip);
								if (D < Best) { Best = D; BestV = V; }
							}
							if (BestV != INDEX_NONE)
							{
								const FVector SkinW = SoldierBody->GetComponentTransform().TransformPosition(FVector(SkinnedNow[BestV].Position));
								DrawDebugSphere(GetWorld(), SkinW, 2.2f, 8, FColor::Cyan, false, 0.f, 0, 0.35f);
							}
						}
					}
					SoldierBody->MarkRenderDynamicDataDirty();
				}
				if (FParse::Param(FCommandLine::Get(), TEXT("ContactShowDriver")))
				{
					GetMesh()->SetVisibility(true, true);
					SoldierBody->SetVisibility(false, true);
				}
			}
			else
			{
				static const FTransform Views[] =
				{
					FTransform(FRotator(-8, -20, 0), FVector(-300, 110, 40)),
					FTransform(FRotator(-6, 180, 0), FVector(300, 0, 40)),
					FTransform(FRotator(-5, -90, 0), FVector(0, 320, 40)),
					FTransform(FRotator(-12, -20, 0), FVector(-220, 90, 0)),
				};
				DebugCamera->SetFieldOfView(70.f);
				DebugCamera->SetRelativeTransform(Views[FMath::Clamp(Chase, 1, 4) - 1]);
			}
			if (SoldierBody && SoldierBody->IsBound())
			{
				if (FParse::Param(FCommandLine::Get(), TEXT("ContactRefPose")))
				{
					SoldierBody->SetAnimInstanceClass(nullptr);
					SoldierBody->bPauseAnims = true;
					SoldierBody->RefreshBoneTransforms();
				}
				if (FParse::Param(FCommandLine::Get(), TEXT("ContactShowDriver")))
				{
					GetMesh()->SetVisibility(true, true);
					SoldierBody->SetVisibility(false, true);
				}
			}
		}
	}
	// Face marker must never enter the colour picture (opaque black sphere was the failure mode). Custom depth only.
	if (FaceMarker && FaceMarker->bRenderInMainPass)
	{
		FaceMarker->bRenderInMainPass = false;
		FaceMarker->bRenderInDepthPass = false;
		FaceMarker->MarkRenderStateDirty();
	}
	if (bLocal)
	{
		ChestCamera->UpdateFromBody(DeltaTime, BodyMotion);
		KeepLensOutOfWalls(DeltaTime);
		if (!bRecordingApplied && Recording)
		{
			// Owner's camera runs the recording pipeline; own head is not blurred (no stencil write).
			Recording->SetTargetCamera(ChestCamera);
			Recording->SetSettings(RecordingSettings);
			if (FaceMarker) { FaceMarker->SetRenderCustomDepth(false); }
			bRecordingApplied = true;
		}
	}

	// ---- Replication ----
	if (bAuthority)
	{
		FContactRepBody NewBody;
		NewBody.StanceLevelQ = Quantize01(Move->StanceLevel / ContactStance::MaxLevel);
		NewBody.WPrimeQ = Quantize01(Physiology.GetWPrimeFraction());
		NewBody.ChronicQ = Quantize01(Physiology.GetChronicFatigue());
		NewBody.Flags = Move->bSprintActive ? 1 : 0;
		if (!(NewBody == RepBody))
		{
			RepBody = NewBody;
		}
		if (bLocal)
		{
			RepTorso.YawQ = QuantizeYaw(Torso.GetYaw());
			RepTorso.FlexQ = QuantizeFlex(Torso.GetFlex());
		}
	}
	else if (bLocal && GetLocalRole() == ROLE_AutonomousProxy)
	{
		TorsoSendAccumulator += DeltaTime;
		if (TorsoSendAccumulator >= 0.05f)
		{
			TorsoSendAccumulator = 0.f;
			ServerSendTorso(QuantizeYaw(Torso.GetYaw()), QuantizeFlex(Torso.GetFlex()));
		}
	}

	UpdateMantle(DeltaTime);

	if (GetNetMode() != NM_DedicatedServer || bForceLocalSimulationForTests)
	{
		UpdateBodyMesh(DeltaTime);
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateProxyVisuals();
		if (bLocal && CVarContactDebug.GetValueOnGameThread() != 0)
		{
			UpdateDebugOverlay();
		}
	}
}

void AContactCharacter::BuildBodyMotion(float DeltaTime, const FContactGaitOutput& GaitOut)
{
	const UContactMovementComponent* Move = GetContactMovement();
	const FVector Velocity = GetVelocity();
	const FRotator HipRot(0.f, GetActorRotation().Yaw, 0.f);
	const bool bGrounded = Move->IsMovingOnGround();

	FVector WorldAccel = (Velocity - PrevVelocity) / DeltaTime;
	WorldAccel.Z = 0.f;
	WorldAccel = WorldAccel.GetClampedToMaxSize(1500.f);
	AccelLP += (WorldAccel - AccelLP) * ContactMath::LowPassAlpha(DeltaTime, 0.04f);

	FContactBodyMotion& M = BodyMotion;
	M.LocalVelocity = HipRot.UnrotateVector(Velocity);
	M.LocalAcceleration = HipRot.UnrotateVector(AccelLP);
	M.Speed2D = Velocity.Size2D();
	M.bGrounded = bGrounded;
	M.LandingSpeed = (!bPrevGrounded && bGrounded && PrevVelocity.Z < -50.f) ? -PrevVelocity.Z : 0.f;
	M.SlopeDegrees = FMath::RadiansToDegrees(FMath::Atan(FMath::Abs(Move->GradePercent) * 0.01f));

	M.StanceLevel = Move->StanceLevel;
	M.StanceLevelVelocity = Move->StanceLevelVelocity;
	if (DownLevel > M.StanceLevel) { M.StanceLevel = DownLevel; M.StanceLevelVelocity = DownLevelVelocity; }
	M.Gait = Move->bSprintActive ? EContactGait::Sprint : (Move->bWantsRun ? EContactGait::Run : EContactGait::Walk);

	M.StridePhase = GaitOut.StridePhase;
	M.StepIndex = GaitOut.StepIndex;
	M.LastStepStrength = GaitOut.LastStepStrength;
	M.StepRateHz = GaitOut.StepRateHz;
	M.GaitDrive = GaitOut.GaitDrive;

	M.Fatigue = Physiology.GetFatigue();
	M.BreathPhase = Physiology.GetBreathPhase();
	M.BreathDepth = Physiology.GetBreathDepth();
	M.LoadKg = LoadKg;
	M.Surface = Move->CurrentSurface;

	M.FeetLocation = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	M.HipRotation = HipRot;
	M.HeadRotation = Controller ? Controller->GetControlRotation() : GetActorRotation();
	M.TorsoYaw = Torso.GetYaw();
	M.TorsoFlex = Torso.GetFlex();
	M.AimBrace = FMath::Clamp(GetAimBrace(), 0.f, 1.f);
	M.Lean = FMath::Clamp(GetLeanAmount(), -1.f, 1.f);
	M.StaggerOffset = Balance.GetPose().PelvisOffset;
	M.StaggerTilt = Balance.GetPose().TrunkTilt;

	PrevVelocity = Velocity;
	bPrevGrounded = bGrounded;
}

void AContactCharacter::UpdateProxyVisuals()
{
	const bool bProxies = !HasSkeletalBody() || CVarContactProxyBody.GetValueOnGameThread() != 0;
	for (UStaticMeshComponent* P : { ProxyLegs.Get(), ProxyTorso.Get(), ProxyHead.Get() })
	{
		if (P && P->IsVisible() != bProxies)
		{
			P->SetVisibility(bProxies);
		}
	}
	if (!bProxies)
	{
		return;
	}
	const FContactBodyMotion& M = BodyMotion;
	const FContactStanceProfile Prof = ContactStance::Sample(M.StanceLevel);
	const FVector Feet = M.FeetLocation;
	const float HipYaw = M.HipRotation.Yaw;
	const float L = Prof.SpineLength;
	const float SpinePitch = Prof.TorsoPitchBias + M.TorsoFlex;
	const float Theta = FMath::DegreesToRadians(-SpinePitch);
	const FQuat YawQuat(FVector::UpVector, FMath::DegreesToRadians(M.TorsoYaw));
	const FVector Hip = Feet + FVector(0.f, 0.f, Prof.HipHeight);

	const float LegHeight = FMath::Max(Prof.HipHeight, 8.f);
	ProxyLegs->SetWorldLocationAndRotationNoPhysics(Feet + FVector(0.f, 0.f, LegHeight * 0.5f), FRotator(0.f, HipYaw, 0.f));
	ProxyLegs->SetWorldScale3D(FVector(0.30f, 0.30f, LegHeight / 100.f));

	const FVector SpineDir = YawQuat.RotateVector(FVector(FMath::Sin(Theta), 0.f, FMath::Cos(Theta)));
	ProxyTorso->SetWorldLocationAndRotationNoPhysics(Hip + SpineDir * (L * 0.5f), FRotator(SpinePitch, M.TorsoYaw, 0.f));
	ProxyTorso->SetWorldScale3D(FVector(0.22f, 0.40f, L / 100.f));

	const FRotator HeadRot = IsLocallyControlled() ? M.HeadRotation : FRotator(FRotator::NormalizeAxis(GetBaseAimRotation().Pitch), M.TorsoYaw, 0.f);
	ProxyHead->SetWorldLocationAndRotationNoPhysics(Hip + SpineDir * (L + 12.f), HeadRot);
	ProxyHead->SetWorldScale3D(FVector(0.22f));
}

void AContactCharacter::UpdateDebugOverlay()
{
	if (!GEngine)
	{
		return;
	}
	const UContactMovementComponent* Move = GetContactMovement();
	const FContactBodyMotion& M = BodyMotion;
	const FContactChestRigOutput& Rig = ChestCamera->GetLastOutput();
	const float TorsoVsHead = FRotator::NormalizeAxis(M.HeadRotation.Yaw - M.TorsoYaw);

	const FString Lines[] =
	{
		FString::Printf(TEXT("CONTACT body  speed %.0f cm/s  gait %d  sprintActive %d  surface %s  grade %.1f%%"), M.Speed2D, static_cast<int32>(M.Gait), Move->bSprintActive ? 1 : 0, ContactSurface::ToString(M.Surface), Move->GradePercent),
		FString::Printf(TEXT("stance level %.2f (desired %s)  vel %.2f   step %.2f Hz  stride %.2f  drive %.2f"), M.StanceLevel, ContactStance::ToString(Move->DesiredStance), M.StanceLevelVelocity, M.StepRateHz, M.StridePhase, M.GaitDrive),
		FString::Printf(TEXT("fatigue %.2f  W' %.0f%%  power %.0f W  breath %.2f Hz depth %.2f  canSprint %d"), Physiology.GetFatigue(), Physiology.GetWPrimeFraction() * 100.f, Physiology.GetLastPowerW(), Physiology.GetBreathRateHz(), Physiology.GetBreathDepth(), Physiology.CanSprint() ? 1 : 0),
		FString::Printf(TEXT("head-torso yaw %.1f deg  torso flex %.1f  followYaw %d  camera height %.1f cm  spine pitch %.1f"), TorsoVsHead, M.TorsoFlex, Torso.IsFollowingYaw() ? 1 : 0, Rig.HeightAboveFeet, Rig.SpinePitchDeg),
	};
	for (int32 i = 0; i < UE_ARRAY_COUNT(Lines); ++i)
	{
		GEngine->AddOnScreenDebugMessage(9100 + i, 0.f, FColor::Green, Lines[i], false);
	}
}
