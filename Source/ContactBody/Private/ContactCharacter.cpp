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
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInterface.h"
#include "ContactRecordingComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/SkeletalMesh.h"
#include "ContactAnimInstance.h"
#include "ContactSoldierBody.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

static TAutoConsoleVariable<int32> CVarContactDebug(
	TEXT("contact.debug"), 0,
	TEXT("0 = off, 1 = on-screen body/camera/physiology diagnostics for the locally controlled character."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarContactChase(
	TEXT("contact.chase"), 0,
	TEXT("Debug: 1..4 renders the local character from an external camera (behind-right, front, side, low) instead of the chest camera."),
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

	// First-person: keep head and arms visible (chest cam; the held weapon sits in the hands).
	static bool bChaseFromCommandLine = false;
	if (!bChaseFromCommandLine)
	{
		bChaseFromCommandLine = true;
		int32 FromCmd = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactChase="), FromCmd) && FromCmd > 0) { CVarContactChase.AsVariable()->Set(FromCmd); }
	}
	const bool bFirstPerson = IsLocallyControlled() && CVarContactChase.GetValueOnGameThread() == 0;
	if (bOwnerArmsHidden || bHeadHiddenForOwner)
	{
		TArray<FName> ArmBones;
		if (const USkeletalMesh* Asset = SK->GetSkeletalMeshAsset())
		{
			const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
			for (int32 B = 0; B < Ref.GetNum(); ++B)
			{
				for (int32 P = B; P != INDEX_NONE; P = Ref.GetParentIndex(P))
				{
					const FString N = Ref.GetBoneName(P).ToString();
					if (N == TEXT("upperarm_l") || N == TEXT("upperarm_r")) { ArmBones.Add(Ref.GetBoneName(B)); break; }
				}
			}
		}
		SK->UnHideBoneByName(TEXT("head"));
		SK->UnHideBoneByName(TEXT("neck_02"));
		for (const FName& Bone : ArmBones) { SK->UnHideBoneByName(Bone); }
		bHeadHiddenForOwner = false;
		bOwnerArmsHidden = false;
	}
	if (SoldierBody && SoldierBody->IsBound() && SoldierBodyHeadState != 0)
	{
		SoldierBody->SetOwnerSeesHeadAndArms(true);
		SoldierBody->SetOwnerFirstPersonArmsHidden(false);
		SoldierBodyHeadState = 0;
	}
	(void)bFirstPerson;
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
	if (IsIncapacitated()) { RightForward = FVector2D::ZeroVector; }   // out cold, dead or thrown about: the legs do nothing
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
	// Straight onto the control rotation, in degrees. (LookInput goes through the engine's legacy pitch scale of -2.5, which turned a
	// positive "recoil" into a downward kick two and a half times too big.)
	if (!Controller) { return; }
	FRotator R = Controller->GetControlRotation();
	R.Pitch = FRotator::NormalizeAxis(R.Pitch) + PitchUpDeg;
	R.Yaw = FRotator::NormalizeAxis(R.Yaw + YawDeg);
	if (const APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (PC->PlayerCameraManager) { R.Pitch = FMath::Clamp(R.Pitch, PC->PlayerCameraManager->ViewPitchMin, PC->PlayerCameraManager->ViewPitchMax); }
	}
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

void AContactCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bRejectedController)
	{
		return;
	}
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
			static const FTransform Views[] =
			{
				FTransform(FRotator(-8, -20, 0), FVector(-300, 110, 40)),
				FTransform(FRotator(-6, 180, 0), FVector(300, 0, 40)),
				FTransform(FRotator(-5, -90, 0), FVector(0, 320, 40)),
				FTransform(FRotator(-12, -20, 0), FVector(-220, 90, 0)),
			};
			DebugCamera->SetRelativeTransform(Views[FMath::Clamp(Chase, 1, 4) - 1]);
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
