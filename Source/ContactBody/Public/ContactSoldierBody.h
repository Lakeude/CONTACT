// CONTACT - ContactBody: the soldier you see (a real skinned character), driven by the procedural mannequin pose.
//
// The third-person pose is still built by UContactAnimInstance on the mannequin skeleton (locomotion blend spaces, torso twist, head look, foot IK
// against the real ground, both hands on the rifle). That mannequin stays in the actor as an invisible "driver". The soldier body is a second
// skeletal mesh (CC0 "Soldier" from Grab3D: skin, face, uniform, helmet, plate carrier, pouches, knee pads, gloves, boots) with its own
// 24-bone skeleton. UContactRetargetAnimInstance copies the driver's pose onto it every frame:
//   * every mapped bone takes the driver bone's rotation change since the reference pose (so differently posed rest poses still agree),
//   * the pelvis follows the driver's pelvis,
//   * legs (always) and arms (while a rifle is held) are solved with two-bone IK to the driver's ankles and wrists, with the driver's knees
//     and elbows as pole targets, so feet stay on the floor and both hands stay on the rifle whatever the proportions.
// The pose maths needs no asset: the tests drive it with the real meshes only to check the result.

#pragma once

#include "CoreMinimal.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "ContactHold.h"
#include "ContactSoldierBody.generated.h"

namespace ContactBodyAssets
{
	inline constexpr const TCHAR* SoldierMesh = TEXT("/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier.SKM_Soldier");
	inline constexpr const TCHAR* SoldierMaterial = TEXT("/Game/Characters/Soldier/SKM_Soldier/Materials/M_Soldier.M_Soldier");
	inline constexpr const TCHAR* SoldierHandsMaterial = TEXT("/Game/Characters/Soldier/SKM_Soldier/Materials/MI_SoldierHands.MI_SoldierHands");
}

/** One bone of the soldier skeleton and the mannequin bone it copies. */
struct FContactRetargetPair
{
	FName Soldier;
	FName Mannequin;
};
CONTACTBODY_API const TArray<FContactRetargetPair>& ContactRetargetPairs();

/** What the retarget needs from the driver each frame (copied on the game thread, read on whichever thread evaluates). */
struct FContactRetargetInput
{
	bool bValid = false;
	bool bArmsOnItem = false;                 // a rifle is held: both wrists are solved to the driver's wrists
	float AimBrace = 0.f;                     // 0 at the hip, 1 with the sights up
	bool bRagdoll = false;                    // driver is simulating: copy pose only, no limb IK (IK vs physics = violent shake)
	bool bHasHoldSeat = false;                // wrists are seated on the measured handguard and pistol grip
	bool bLeftHandOverride = false;           // left hand is on a magazine or the radio, so it should not wrap the handguard
	bool bLeftHandHoldsMagazine = false;      // left hand is on a magazine or at a loading port and is turned to wrap it
	FVector LeftOverrideFingerWorld = FVector::ForwardVector;
	FVector LeftOverrideKnuckleWorld = FVector::UpVector;
	FTransform HeldItemWorld = FTransform::Identity;
	FVector HeldRightGripLocal = FVector::ZeroVector;
	FVector HeldLeftGripLocal = FVector::ZeroVector;
	FVector HoldLeftFingerLocal = FVector::ForwardVector;
	FVector HoldLeftKnuckleLocal = FVector::ForwardVector;
	FVector HoldRightFingerLocal = FVector::ForwardVector;
	FVector HoldRightKnuckleLocal = FVector::ForwardVector;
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
	FContactHold Hold;
	float HandCurl[2][5] = { { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f }, { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f } };
	FTransform DriverToWorld = FTransform::Identity;
	FQuat DriverUprightRot = FQuat::Identity;  // driver's world rotation before ragdoll (keeps fall rotation from canceling out when SimulationUpatesComponentTransform rotates DrvRot)
	TArray<FTransform> DriverCS;              // driver component-space transforms, by driver mesh bone index
	uint32 BlendSerial = 0;                   // counts the changes between animation and ragdoll; each one is blended over BlendSeconds
	float BlendSeconds = 0.2f;
};

class CONTACTBODY_API FContactRetargetProxy : public FAnimInstanceProxy
{
public:
	FContactRetargetProxy() = default;
	explicit FContactRetargetProxy(UAnimInstance* InInstance) : FAnimInstanceProxy(InInstance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	FContactRetargetInput In;
	TArray<FTransform> DriverRefCS;           // the driver's reference pose in component space, by driver mesh bone index
	TArray<int32> PairDriver;                 // driver mesh bone index for each ContactRetargetPairs() entry (INDEX_NONE if absent)
	FQuat HandFrameQ[2] = { FQuat::Identity, FQuat::Identity };   // rotates the mannequin hand's reference frame onto the soldier hand's (kept for legacy refs)
	FQuat MannyHandFrameCS[2] = { FQuat::Identity, FQuat::Identity };
	FQuat SoldierHandFrameCS[2] = { FQuat::Identity, FQuat::Identity };
	FQuat FingerRestAlignCS[2][5][3] = {};
	FVector MannyDistalLocal[2][5] = {};                          // last finger bone's rest direction, in that bone's local space
	FVector SoldierDistalLocal[2][5] = {};
	float HandPalmDiffCm[2] = { 0.f, 0.f };                       // soldier palm offset minus mannequin palm offset (cm)
	bool bHasHandFrame[2] = { false, false };

	/** Measured while evaluating (tests read them). */
	float LastFootErrorCm[2] = { 0.f, 0.f };
	float LastHandErrorCm[2] = { 0.f, 0.f };

private:
	bool EvaluateTarget(FPoseContext& Output);
	/** Between animation and ragdoll the body carries on from the pose it was last drawn in, and the difference fades out. */
	void BlendFromLastPose(struct FCompactPose& Pose);
	float BlendDt = 0.f, BlendAge = 1.f, BlendLength = 0.2f;
	uint32 SeenBlendSerial = 0;
	bool bBlending = false;
	int32 HoldFrames = 0;                     // the last pose is kept this many frames, until the animation has caught up with what he is doing
	TArray<FTransform> LastLocal, BlendOffset;   // by compact index
	FQuat LastHipsQ = FQuat::Identity, HipsOffsetQ = FQuat::Identity;
	FVector LastHipsAt = FVector::ZeroVector, HipsOffset = FVector::ZeroVector;
	uint32 CachedSerial = MAX_uint32;
	TArray<FTransform> RefCS;                 // soldier reference pose in component space, by compact index
	TArray<int32> PairCompact;                // soldier compact index for each pair
	TArray<int32> PairOfCompact;              // pair index for each soldier compact index (INDEX_NONE if the bone just follows its parent)
	TArray<FTransform> Scratch;
	float PendingDt = 0.f;                    // time since the hands were last solved
	bool bHoldPrimed = false;                 // the smoothed grip below holds a pose already
	FQuat HandOnItem[2] = { FQuat::Identity, FQuat::Identity };   // each hand's rotation relative to the weapon
	float DigitDeg[2][5][3] = {};             // how far each finger joint is closed (degrees)
	FQuat ThumbSwing[2] = { FQuat::Identity, FQuat::Identity };   // each thumb's swing at its root, in the hand's frame
	float DigitSpread[2][5] = {};             // sideways reach of the trigger finger (degrees)
	int32 HoldLogCount[2] = { 0, 0 };
};

UCLASS(Transient)
class CONTACTBODY_API UContactRetargetAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	TWeakObjectPtr<USkeletalMeshComponent> Driver;
	TArray<FTransform> DriverRefCS;
	TArray<int32> PairDriver;
	FQuat HandFrameQ[2] = { FQuat::Identity, FQuat::Identity };
	FQuat MannyHandFrameCS[2] = { FQuat::Identity, FQuat::Identity };
	FQuat SoldierHandFrameCS[2] = { FQuat::Identity, FQuat::Identity };
	FQuat FingerRestAlignCS[2][5][3] = {};
	FVector MannyDistalLocal[2][5] = {};
	FVector SoldierDistalLocal[2][5] = {};
	float HandPalmDiffCm[2] = { 0.f, 0.f };
	bool bHasHandFrame[2] = { false, false };

	const FContactRetargetProxy& GetRetargetProxy() const;
};

UCLASS(ClassGroup = (Contact), meta = (BlueprintSpawnableComponent))
class CONTACTBODY_API UContactSoldierBodyComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	UContactSoldierBodyComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Gives the body its mesh, material and animation. False (and the mannequin stays visible) if the soldier asset is missing or this is a dedicated server. */
	bool BindDriver(USkeletalMeshComponent* InDriver);
	bool IsBound() const { return bBound; }
	USkeletalMeshComponent* GetDriver() const { return DriverComp.Get(); }

	/** Yaw (degrees) that turns the imported mesh so that it faces the actor's +X. Measured from the skeleton, not assumed. */
	float GetFaceYawOffset() const { return FaceYawDeg; }
	/** True if the mesh's left side comes out on the actor's left (it must). */
	bool IsHandednessCorrect() const { return bLeftIsLeft; }

	/** Owner FP: when false, hide head/neck so the helmet interior does not fill the chest lens. */
	void SetOwnerSeesHeadAndArms(bool bSees);
	/** Local FP: hide arms (sleeve interiors) and show gloves-only HandsView for the owner. */
	void SetOwnerFirstPersonArmsHidden(bool bHideArms);

	/** The mannequin's colour for a country's uniform, applied to the cloth (skin, gloves and boots keep theirs). */
	void SetUniformTint(const FLinearColor& Tint);

	/** Rotates the mesh so that it faces +X in the actor, and places it on the floor like the mannequin. */
	void PlaceOnFloor(float HalfHeight, float Hover);

	/** The owner's own gloved hands and forearms, drawn for the owner only (the chest lens sees them on the rifle). Null until the owner's head and arms are hidden. */
	class UPoseableMeshComponent* GetHandsView() const { return HandsView; }
	bool AreHandsShown() const;

	/**
	 * Death: the body goes limp. Ragdoll ownership is the invisible mannequin driver (its PhysicsAsset) — never this soldier mesh.
	 * The soldier mesh only retargets the driver's pose (no limb IK while limp). ImpulseCmKgS is a cosmetic jolt at HitLocation (cm kg/s);
	 * InheritVelocityCmS is the speed the person had (a runner does not stop dead).
	 * MuscleTone 0 is a dead weight. 1 is somebody awake: his joints hold the pose he goes over in and let go of it as he lands. If TrackMotion
	 * has been following him, every part of him also keeps the speed it already had.
	 */
	void StartRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation, const FVector& InheritVelocityCmS, float MuscleTone = 0.f);
	/** Back to animation: the mannequin returns to the capsule and animates again; the visible body gets there over BlendSeconds. */
	void StopRagdoll(float BlendSeconds = 0.2f);
	/** Call every frame while somebody is about to go down: remembers how each part of him is moving. */
	void TrackMotion();
	/** Lying: which way his head points from his hips (horizontal, unit length). */
	FVector GetLyingHeadDirection() const;
	/** The stance somebody gets up through: face down along his own heading he pushes up from prone, otherwise he sits up onto a knee. */
	float GetRiseStance(const FVector& Heading) const { return FVector::DotProduct(GetLyingHeadDirection(), Heading) > 0.35 ? 3.f : 2.f; }
	const TArray<FTransform>& GetRagdollLocalPose() const { return RagdollLocal; }
	uint32 GetPoseBlendSerial() const { return PoseBlendSerial; }
	float GetPoseBlendSeconds() const { return PoseBlendSeconds; }
	bool IsRagdoll() const { return bRagdoll; }
	const FQuat& GetDriverUprightRot() const { return DriverWorldRotBeforeRagdoll; }
	/** The mesh Chaos simulates while limp (always the mannequin driver). Null if not bound. */
	USkeletalMeshComponent* GetRagdollSimMesh() const { return bRagdoll ? DriverComp.Get() : nullptr; }
	/** A little extra shove on a body that is already down (another round into it). */
	void PushRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation);
	/**
	 * Pain thrash while ragdolled: limbs and spine twitch (non-lethal hits / unconscious writhe).
	 * Intensity 0..1; call every tick while the body should squirm.
	 */
	void Thrash(float Intensity, float DeltaSeconds);

	/**
	 * Hands (or a collar, a drag handle) holding a limp body: while it is a ragdoll, the named bone is pulled toward Target (world) as if on a
	 * spring, up to MaxAccel (cm/s^2). Two slots; the other limbs hang and trail by themselves. Cosmetic: every machine does its own.
	 */
	void SetPull(int32 Slot, FName Bone, const FVector& Target, float Stiffness, float MaxAccel);
	void ClearPulls();
	bool HasPull() const { return Pulls[0].bActive || Pulls[1].bActive; }
	/** A body that has been thrown or knocked down stays near the capsule the server moves: beyond FreeRadius (horizontal) the pelvis is pulled back toward Home. */
	void SetLeash(const FVector& Home, float FreeRadiusCm);
	void ClearLeash() { Leash.bActive = false; }
	/** Where the body is right now: the pelvis of the ragdoll, or the capsule's position when it is not one. */
	FVector GetBodyLocation() const;

private:
	struct FPull { bool bActive = false; FName Bone; FVector Target = FVector::ZeroVector; float Stiffness = 0.f; float MaxAccel = 0.f; };
	FPull Pulls[2];
	FPull Leash;
	void ApplyPulls(USkeletalMeshComponent* Drv);
	bool CarryMotionOver(USkeletalMeshComponent* Drv);
	/** Gives the knees a human range, and every joint room for the pose he is in. */
	void FitJointLimits(USkeletalMeshComponent* Drv);
	/** The legs give way as he goes limp: one push at the knees, the weaker side harder. */
	void BuckleKnees(USkeletalMeshComponent* Drv, const FVector& BaseVelocity, int32 WeakSide);
	void UpdateMuscleTone(USkeletalMeshComponent* Drv, float DeltaTime);
	TArray<FTransform> RagdollLocal;          // the mannequin's own pose when it went limp: bones without a physics body keep it
	TArray<FTransform> TrackedNow, TrackedBefore;
	double TrackedNowAt = -1.0, TrackedBeforeAt = -1.0;
	uint32 PoseBlendSerial = 0;
	float PoseBlendSeconds = 0.2f;
	float Tone = 0.f, ToneAge = 0.f;
	bool bToneSettled = true;
	/** A body that has come to lie still is let come to rest completely; anything that touches or pulls it wakes it. */
	void UpdateRest(USkeletalMeshComponent* Drv, float DeltaTime);
	void SetRagdollDamping(USkeletalMeshComponent* Drv, float Linear, float Angular);
	TArray<FVector> RestAt;
	bool bSoaking = false;
	float RestClock = 0.f;
	int32 QuietChecks = 0;
	void EnsureHandsView();
	UPROPERTY(Transient) TObjectPtr<class UPoseableMeshComponent> HandsView;
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> HandsMaterials;
	FLinearColor LastTint = FLinearColor::White;
	TWeakObjectPtr<USkeletalMeshComponent> DriverComp;
	bool bRagdoll = false;
	TWeakObjectPtr<USceneComponent> BodyParentBeforeRagdoll, DriverParentBeforeRagdoll;
	FTransform BodyRelBeforeRagdoll, DriverRelBeforeRagdoll;
	FQuat DriverWorldRotBeforeRagdoll = FQuat::Identity;
	bool bBound = false;
public:
	TArray<FSkelMeshSkinWeightInfo> GloveOverride;
protected:
	bool bLeftIsLeft = true;
	float FaceYawDeg = 0.f;
	float ThrashPhase = 0.f;
	FRandomStream ThrashRng{ 9173 };
};
