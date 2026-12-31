// CONTACT - ContactBody

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "ContactParticipation.h"
#include "ContactBodyMotion.h"
#include "ContactGaitModel.h"
#include "ContactPhysiologyModel.h"
#include "ContactTorsoModel.h"
#include "ContactActionPose.h"
#include "ContactBalance.h"
#include "ContactHold.h"
#include "ContactRecordingSettings.h"
#include "ContactInputRecording.h"
#include "ContactCharacter.generated.h"

class UContactChestCameraComponent;
class UContactMovementComponent;
class UStaticMeshComponent;
class UContactSoldierBodyComponent;

/** Authority-owned body state, quantised for bandwidth (4 bytes). */
USTRUCT()
struct FContactRepBody
{
	GENERATED_BODY()

	/** StanceLevel in [0,3] mapped to [0,255]. */
	UPROPERTY() uint8 StanceLevelQ = 0;
	/** Fraction of W' remaining mapped to [0,255]. */
	UPROPERTY() uint8 WPrimeQ = 255;
	UPROPERTY() uint8 ChronicQ = 0;
	/** bit0: sprint active */
	UPROPERTY() uint8 Flags = 0;

	bool operator==(const FContactRepBody& O) const { return StanceLevelQ == O.StanceLevelQ && WPrimeQ == O.WPrimeQ && ChronicQ == O.ChronicQ && Flags == O.Flags; }
};

/** Chest orientation sent by the owning client so other players see where the torso faces (3 bytes). */
USTRUCT()
struct FContactRepTorso
{
	GENERATED_BODY()

	UPROPERTY() uint16 YawQ = 0;
	UPROPERTY() int8 FlexQ = 0;
};

/** A vault or climb as other machines need it to animate the body (the owner and the server run the real thing). */
USTRUCT()
struct FContactRepMantle
{
	GENERATED_BODY()

	/** 0 none, 1 vault, 2 climb. */
	UPROPERTY() uint8 Kind = 0;
	/** Changes with every new mantle so two identical ones in a row both replicate. */
	UPROPERTY() uint8 Serial = 0;
	UPROPERTY() FVector_NetQuantize10 Start = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 Rise = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 End = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 Edge = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 FarEdge = FVector::ZeroVector;
	UPROPERTY() float TopZ = 0.f;
	UPROPERTY() float Duration = 1.f;
};

/**
 * A human soldier. Always driven by a human PlayerController (see ContactParticipation.h).
 * The player's view is the chest camera; the mouse drives the head; the torso follows the head through FContactTorsoModel.
 *
 * Third-person representation is currently a primitive debug proxy (no skeletal mesh/animation exists yet).
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FContactFootstepSignature, class AContactCharacter*, EContactSurface, float);

UCLASS()
class CONTACTBODY_API AContactCharacter : public ACharacter, public IContactCombatant
{
	GENERATED_BODY()

public:
	AContactCharacter(const FObjectInitializer& ObjectInitializer);

	// ---- Components ----
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact")
	TObjectPtr<UContactChestCameraComponent> ChestCamera;

	/** How far the lens is held back right now from where it is mounted, because something solid is there (world, cm). */
	FVector GetLensPull() const { return LensPull; }

	/** Lens / sensor / exposure / codec / privacy chain applied to the chest camera. Only meaningful on the owning machine. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact")
	TObjectPtr<class UContactRecordingComponent> Recording;

	/** Invisible sphere on the head bone that is drawn only into the custom stencil, so the recording pipeline can blur other people's faces. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact|Privacy")
	TObjectPtr<UStaticMeshComponent> FaceMarker;

	/** Puts the privacy FaceMarker on the visible face, following the head on a fallen body, and writes it into the stencil only while the camera sees the front or a side of the face. */
	static void SyncFaceMarker(UStaticMeshComponent* Marker, class UContactSoldierBodyComponent* Body, AActor* Owner);

	/** The soldier other people see: a real skinned character posed from the (invisible) mannequin, which stays the pose source. Null on a machine without the asset. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact|Body")
	TObjectPtr<UContactSoldierBodyComponent> SoldierBody;

	/** Development camera (contact.chase) for looking at the character's own body. Never active in normal play. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact|Debug")
	TObjectPtr<class UCameraComponent> DebugCamera;

	/** Primitive stand-ins for the body so other players can be seen (debug only; no animation system yet). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact|Debug")
	TObjectPtr<UStaticMeshComponent> ProxyLegs;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact|Debug")
	TObjectPtr<UStaticMeshComponent> ProxyTorso;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact|Debug")
	TObjectPtr<UStaticMeshComponent> ProxyHead;

	// ---- Configuration ----
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Loadout") float LoadKg = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Physiology") float BodyMassKg = 80.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Physiology") float CriticalPowerW = 1100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Physiology") float WPrimeJ = 35000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Physiology") float Fitness = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Physiology") float AmbientTempC = 18.f;
	/** How far the head may turn before the chest (and so the camera) follows. Small on purpose: the view must answer the mouse at once (it is 0 while aiming). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Torso") float TorsoYawDeadzoneDeg = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Torso") float TorsoPitchDeadzoneDeg = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Debug") int32 GaitSeed = 0;
	/** Camera model for this soldier's recording (lens, sensor, exposure, shutter, codec, privacy). */
	FContactRecordingSettings RecordingSettings;
	/** Test hook: run the locally-controlled simulation path (camera, torso from control rotation) without a local player. */
	bool bForceLocalSimulationForTests = false;

	// ---- Input API (called by the player controller) ----
	void MoveInput(FVector2D RightForward);
	void LookInput(float YawDelta, float PitchDelta);
	/** Kicks the view (weapon recoil): up by PitchUpDeg and sideways by YawDeg, in degrees. The kick rises over a few hundredths of a second and then settles back, leaving part of the climb during a burst. Owning machine only. */
	void ApplyRecoil(float PitchUpDeg, float YawDeg);
	/** Current recoil displacement of the view, in degrees (pitch up, yaw). */
	FVector2D GetViewRecoil() const { return FVector2D(RecoilViewPitch, RecoilViewYaw); }
	void SetSprintHeld(bool bHeld);
	void ToggleWalkRun();
	void ToggleStance(EContactStance Stance);

	// ---- Accessors ----
	UContactMovementComponent* GetContactMovement() const;
	const FContactBodyMotion& GetBodyMotion() const { return BodyMotion; }
	const FContactPhysiologyModel& GetPhysiology() const { return Physiology; }
	FContactPhysiologyModel& GetPhysiologyMutable() { return Physiology; }
	const FContactTorsoModel& GetTorso() const { return Torso; }
	const FContactGaitModel& GetGait() const { return Gait; }
	float GetCurrentStanceLevel() const;

	/** Fired on every footfall of a grounded, moving character on any machine that simulates it (surface, loudness 0..1). */
	FContactFootstepSignature OnFootstep;

	/** A carried two-handed item (set by the soldier each tick); the third-person pose brings both wrists to it. */
	bool bHasHeldItem = false;
	FTransform HeldItemWorld;
	FVector HeldRightGripLocal = FVector::ZeroVector;
	FVector HeldLeftGripLocal = FVector::ZeroVector;
	/** Wrist seats and finger axes measured from the held gun, in the gun's local frame. */
	bool bHasHoldSeat = false;
	float HoldLeanDeg = 0.f;   // how far the trunk leans into a long gun that has to be held far out
	FVector HoldLeftWristLocal = FVector::ZeroVector;
	FVector HoldRightWristLocal = FVector::ZeroVector;
	FVector HoldLeftFingerLocal = FVector::ForwardVector;
	FVector HoldLeftKnuckleLocal = FVector::ForwardVector;
	FVector HoldRightFingerLocal = FVector::ForwardVector;
	FVector HoldRightKnuckleLocal = FVector::ForwardVector;
	/** Measured handguard and pistol-grip faces, in the gun's local frame (cm). */
	float HoldGuardLeft = -2.4f;
	float HoldGuardRight = 2.4f;
	float HoldGuardBottom = 4.4f;
	float HoldGuardTop = 9.2f;
	float HoldGripLeft = -1.7f;
	float HoldGripRight = 1.7f;
	float HoldGripBack = -1.5f;
	float HoldGripFront = 2.6f;
	float HoldGripBottom = -9.f;
	float HoldGripTop = -2.f;
	FContactHold Hold;   // the weapon's real shape around each hand, once it has been measured
	/** When set the left wrist goes here (world) instead of the foregrip: holding a magazine, keying the radio at the shoulder. */
	bool bHasLeftHandOverride = false;
	FVector LeftHandOverrideWorld = FVector::ZeroVector;
	/** The left hand is holding a magazine or loading a shell, so it is turned to wrap that object. */
	bool bLeftHandHoldsMagazine = false;
	/** World-space finger direction and knuckle line for the left hand while it holds a magazine or loads a shell. */
	FVector LeftOverrideFingerWorld = FVector::ForwardVector;
	FVector LeftOverrideKnuckleWorld = FVector::UpVector;
	/** How closed each finger is (thumb, index, middle, ring, pinky; left then right), 0..1. The soldier sets these each tick from what the hands hold. */
	float HandCurl[2][5] = { { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f }, { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f } };

	/** The whole-body action the body is performing (vault, climb, drag): the third-person pose reads this. Written each tick. */
	FContactActionPose ActionPose;
	/** The flinch of a hit that has just landed (the soldier sets it on every machine). */
	FContactHitReaction HitReaction;
	/** The struggle for balance after a survivable hit, which delays the fall (the soldier feeds it on every machine). */
	FContactBalance Balance;
	/** Fighting for balance: no sprinting or aiming, and slow on the feet, until he goes down. */
	bool IsStaggering() const { return Balance.IsFighting(); }
	/** How low he looks because he is lying limp or getting up from it (stance levels; the capsule and its networking are left alone). Set DownTarget while he lies. */
	float DownTarget = 0.f;
	float GetDownLevel() const { return DownLevel; }
	bool IsGettingUp() const { return DownTarget <= 0.f && DownLevel > 0.05f; }
	/** True while the body cannot act: out cold, dead, or thrown about (the soldier says so). Movement, fire, climbing and carrying are refused. */
	virtual bool IsIncapacitated() const { return false; }
	/** True while a vault or climb is in progress (on any machine). */
	bool IsMantling() const;
	/** The vault/climb being performed, if any, and how far along it is (0..1). */
	const FContactMantle* GetActiveMantle(float& OutPhase) const;

	/** When set, every human input given to this character is recorded for replay. */
	TSharedPtr<FContactInputRecorder> InputRecorder;

	/** True when the skeletal (mannequin) body is loaded; otherwise the primitive proxy body is shown. */
	bool HasSkeletalBody() const;
	/** True while this machine hides the head from its own chest camera (the owner's own worn gear is hidden with it). */
	bool IsHeadHiddenForOwner() const { return bHeadHiddenForOwner; }

	/** 0..1: how firmly a weapon is shouldered (the soldier subclass returns its aim blend). Tightens the chest's following and calms the camera. */
	/** -1..+1: how far the body is leaning round cover (soldiers override this). */
	virtual float GetLeanAmount() const { return 0.f; }
	virtual float GetAimBrace() const { return 0.f; }

	/** Advance body simulation without the engine tick (used by tests and by Tick). */
	void StepBodySimulation(float DeltaTime);

	// ---- IContactCombatant ----
	virtual FString DescribeCombatant() const override;

	// ---- AActor/APawn ----
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION()
	void OnRep_RepBody();

	UFUNCTION(Server, Unreliable, WithValidation)
	void ServerSendTorso(uint16 YawQ, int8 FlexQ);

	UPROPERTY(ReplicatedUsing = OnRep_RepBody)
	FContactRepBody RepBody;

	UPROPERTY(Replicated)
	FContactRepTorso RepTorso;

	/** Set by the server while a vault/climb runs, for the machines that only watch (the owner predicts its own). */
	UPROPERTY(ReplicatedUsing = OnRep_Mantle)
	FContactRepMantle RepMantle;

	UFUNCTION()
	void OnRep_Mantle();

	/** What a watching machine reconstructs from RepMantle. */
	FContactMantle ProxyMantle;

private:
	/** Up against a wall the lens would be in it, or so close that the picture is cut open: it is pressed back towards the body instead. */
	void KeepLensOutOfWalls(float DeltaTime);
	FVector LensPull = FVector::ZeroVector;
	float LensPulled = 0.f;   // share of the way from the lens to the middle of the body

	void UpdateMantle(float DeltaTime);
	uint8 MantleSerial = 0;
	void BuildBodyMotion(float DeltaTime, const FContactGaitOutput& GaitOut);
	void UpdateProxyVisuals();
	void UpdateBodyMesh(float DeltaTime);
	float MeshHover = 0.f;
	int32 LastStepIndex = 0;
	bool bRecordingApplied = false;
	bool bHeadHiddenForOwner = false;
	/** Local FP: arms hidden so sleeves do not fill the chest lens (gloves via HandsView). */
	bool bOwnerArmsHidden = false;
	int8 SoldierBodyHeadState = -1; // what the real body was last told (-1 = nothing yet): it can bind after the first tick
	/** Copy of the owner's body that is drawn only into the shadow maps, so the hidden head still casts its shadow. */
	UPROPERTY(Transient)
	TObjectPtr<class UPoseableMeshComponent> HeadShadowBody;
	void UpdateOwnerHeadVisibility();
	void UpdateViewRecoil(float DeltaTime);

	// View recoil is a spring: each shot adds speed, the spring carries the view up and then back toward what the burst has left behind.
	float RecoilViewPitch = 0.f;
	float RecoilViewYaw = 0.f;
	float RecoilPitchVelocity = 0.f;
	float RecoilYawVelocity = 0.f;
	float RecoilResidualPitch = 0.f;
	float RecoilResidualYaw = 0.f;
	float RecoilSinceShot = 10.f;
	float RecoilDrift = 0.f;
	int32 RecoilBurstShots = 0;
	void UpdateDebugOverlay();
	void RejectNonHumanController(AController* Controller);

	FContactBodyMotion BodyMotion;
	FContactGaitModel Gait;
	FContactPhysiologyModel Physiology;
	FContactTorsoModel Torso;

	FVector PrevVelocity = FVector::ZeroVector;
	float DownLevel = 0.f, DownLevelVelocity = 0.f;
	FVector AccelLP = FVector::ZeroVector;
	bool bPrevGrounded = true;
	float TorsoSendAccumulator = 0.f;
	bool bRejectedController = false;
	bool bSimulationInitialised = false;
	uint8 StepSeedOffset = 0;
};
