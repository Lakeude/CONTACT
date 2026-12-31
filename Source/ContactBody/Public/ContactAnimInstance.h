// CONTACT - ContactBody: procedural third-person animation (no AnimBlueprint asset required).
//
// The pose is built natively every frame:
//   the mannequin's own locomotion blend spaces (speed / direction / stance) -> prone & kneel adjustments
//   -> torso twist and head look -> foot IK against the real ground (two-bone IK, pelvis drop, sole alignment).
// Everything the pose depends on is in FContactAnimInputs, filled on the game thread, so tests can drive it directly.

#pragma once

#include "CoreMinimal.h"
#include "ContactActionPose.h"
#include "ContactBalance.h"
#include "ContactHold.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "AnimNodes/AnimNode_BlendSpacePlayer.h"
#include "ContactAnimInstance.generated.h"

class UAnimSequence;
class UBlendSpace;

/** Asset locations. The Manny mannequin ships with the engine's MoverExamples plugin; any skeleton with the same bone names can replace it. */
namespace ContactBodyAssets
{
	inline constexpr const TCHAR* MannyMesh = TEXT("/MoverExamples/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	inline constexpr const TCHAR* AnimDir = TEXT("/MoverExamples/Characters/Mannequins/Animations/Manny/");
}

/** Bone names of the UE5 mannequin skeleton. */
struct FContactBoneNames
{
	FName Pelvis = TEXT("pelvis");
	FName Spine[3] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03") };
	FName Neck[2] = { TEXT("neck_01"), TEXT("neck_02") };
	FName Head = TEXT("head");
	FName Thigh[2] = { TEXT("thigh_l"), TEXT("thigh_r") };
	FName Calf[2] = { TEXT("calf_l"), TEXT("calf_r") };
	FName Foot[2] = { TEXT("foot_l"), TEXT("foot_r") };
	FName UpperArm[2] = { TEXT("upperarm_l"), TEXT("upperarm_r") };
	FName LowerArm[2] = { TEXT("lowerarm_l"), TEXT("lowerarm_r") };
	FName Hand[2] = { TEXT("hand_l"), TEXT("hand_r") };
};

/** Tunable locomotion calibration (see the calibration test). */
struct FContactAnimTuning
{
	float ForwardRate = 1.f;
	float StrafeRate = 0.5f;
	float CrouchRate = 0.7f;
	float StrafeReferenceSpeed = 250.f; // speed at which the strafe blend space is at 100 %
	float CrouchReferenceSpeed = 170.f;
	float ForwardSpeedScale = 1.f;      // scales the speed fed to the walk/run blend space (leg amplitude)
};

struct FContactAnimInputs
{
	float StanceLevel = 0.f;       // 0..3
	float Speed2D = 0.f;           // cm/s
	float MoveAngleDeg = 0.f;      // direction of travel relative to the hips, +right
	float TorsoTwistDeg = 0.f;     // torso yaw relative to hips, +right
	float LeanDeg = 0.f;           // sideways tip of the trunk round cover, +right
	float HeadYawRelDeg = 0.f;     // head yaw relative to the torso, +right
	float HeadPitchDeg = 0.f;      // head pitch, +up
	float HipYawDeg = 0.f;         // world yaw of the hips (for frame conversions)
	bool bGrounded = true;
	bool bIKEnabled = true;
	float FootDz[2] = { 0.f, 0.f };           // desired vertical foot displacement from the animated pose (cm), L/R
	float FootTiltPitchDeg[2] = { 0.f, 0.f }; // ground tilt under each foot, in the hip frame (pitch about the right axis)
	float FootTiltRollDeg[2] = { 0.f, 0.f };
	// A carried two-handed item (rifle): both wrists are brought to its grips.
	bool bHasHeldItem = false;
	float AimBrace = 0.f;          // 0 at the hip, 1 with the sights up: aimed elbows drop so the arms sit lower in view
	FTransform HeldItemWorld;
	FVector HeldRightGripLocal = FVector::ZeroVector;
	FVector HeldLeftGripLocal = FVector::ZeroVector;
	bool bHasHoldSeat = false;
	float HoldLeanDeg = 0.f;       // trunk lean into the weapon, +forward
	FVector HoldLeftWristLocal = FVector::ZeroVector;
	FVector HoldRightWristLocal = FVector::ZeroVector;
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
	// The left wrist is somewhere else for a moment (holding a magazine, keying the radio): world space.
	bool bLeftHandOverride = false;
	FVector LeftHandOverrideWorld = FVector::ZeroVector;
	bool bLeftHandHoldsMagazine = false;
	FVector LeftOverrideFingerWorld = FVector::ForwardVector;
	FVector LeftOverrideKnuckleWorld = FVector::UpVector;
	// How far each finger is closed, 0 (straight) .. 1 (fully curled): thumb, index, middle, ring, pinky; left hand then right hand.
	// The default is a relaxed hand: a slight, graded curl (little finger most), not a flat board.
	float HandCurl[2][5] = { { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f }, { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f } };
	// A whole-body action (vault, climb, drag): lean, pelvis shift and hand / foot targets laid over the walk cycle.
	FContactActionPose Action;
	// The flinch of a body that has just been hit.
	FContactHitReaction Hit;
	// The same body catching its balance: hips, trunk, feet, arms and the hand on the wound.
	FContactStaggerPose Stagger;
	/** Standing still with the small movements of a living person: breathing, weight shifts, arms and fingers. */
	bool bIdleMotion = false;
	float IdleMotionTime = 0.f;
	float IdleMotionSeed = 0.f;
};

namespace ContactFingers
{
	/** Maximum flexion of the knuckle, middle and fingertip joints at curl 1 (degrees); the thumb bends less and about a different axis. */
	inline constexpr float MaxFlexDeg[3] = { 78.f, 100.f, 68.f };
	inline constexpr float MaxThumbFlexDeg[3] = { 30.f, 52.f, 62.f };
	/** The bone name of finger F (0 thumb, 1 index, 2 middle, 3 ring, 4 pinky), joint J (0..2) on side S (0 left). */
	CONTACTBODY_API FName ManneyBone(int32 Side, int32 Finger, int32 Joint);
	CONTACTBODY_API FName SoldierBone(int32 Side, int32 Finger, int32 Joint);
}

/** What the last evaluated pose looked like (written on whichever thread evaluates; read after the frame). */
struct FContactAnimDebug
{
	FVector HandCS[2] = { FVector::ZeroVector, FVector::ZeroVector };        // wrist positions after arm IK
	FVector HandTargetCS[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector FootCS[2] = { FVector::ZeroVector, FVector::ZeroVector };        // foot position in component space after IK
	FVector FootCSAnimated[2] = { FVector::ZeroVector, FVector::ZeroVector }; // before IK
	FVector PelvisCS = FVector::ZeroVector;
	FVector HeadCS = FVector::ZeroVector;
	float PelvisDrop = 0.f;
	float StrideRateAdapt = 1.f;           // playback-rate trim from stride matching
	float FootLockBlend[2] = { 0.f, 0.f };
	float StandWeight = 0.f, CrouchWeight = 0.f, ForwardWeight = 0.f;
	int32 PosesBlended = 0;
	bool bBonesResolved = false;
};

class FContactAnimProxy : public FAnimInstanceProxy
{
public:
	FContactAnimProxy() = default;
	explicit FContactAnimProxy(UAnimInstance* InInstance) : FAnimInstanceProxy(InInstance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual void Update(float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	FContactAnimInputs Inputs;       // copied from the instance on the game thread
	FContactAnimTuning Tuning;
	FContactBoneNames Bones;
	FContactAnimDebug Debug;

	// Mannequin locomotion. Speeds are the authored speeds of the blend-space samples (cm/s).
	FAnimNode_BlendSpacePlayer_Standalone ForwardNode;  // BS_MM_WalkRun:        X = speed 0..500
	FAnimNode_BlendSpacePlayer_Standalone StrafeNode;   // BS_MM_WalkRunStrafe:  X = direction, Y = speed % (0 = idle)
	FAnimNode_BlendSpacePlayer_Standalone CrouchNode;   // BS_MM_CrouchStrafe:   X = direction, Y = speed % (0 = idle)
	const UAnimSequence* IdleSeq = nullptr;             // lying-down base pose

private:
	void EnsureNodes();
	void SampleIdle(FPoseContext& Dest) const;

	bool bNodesInitialised = false;
	uint32 CachedBonesSerial = MAX_uint32;

	// Smoothed state advanced in Update.
	float IdleTime = 0.f;
	float SmoothedFootDz[2] = { 0.f, 0.f };
	float SmoothedPelvisDz = 0.f;
	float SmoothedTiltPitch[2] = { 0.f, 0.f };
	float SmoothedTiltRoll[2] = { 0.f, 0.f };
	float SmoothedSpeed = 0.f;
	float SmoothedAngle = 0.f;

	// Foot lock / stride matching: a planted foot is pinned to the world (so it cannot skate), and the clip's playback rate is trimmed until
	// the animated stride covers the ground at the speed the body really moves.
	float LastDt = 0.f;
	float RateAdapt = 1.f;
	FVector PrevCompLoc = FVector::ZeroVector;
	bool bHavePrevComp = false;
	FVector PrevFootAnimWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float MinFootH[2] = { 1000.f, 1000.f };
	bool bFootLocked[2] = { false, false };
	FVector FootLockWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float FootLockBlend[2] = { 0.f, 0.f };

	friend class UContactAnimInstance;
};

UCLASS(Transient)
class CONTACTBODY_API UContactAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** Inputs of the next evaluation. Tests set these directly (set bDriveFromCharacter=false). */
	FContactAnimInputs Inputs;
	FContactAnimTuning Tuning;
	bool bDriveFromCharacter = true;
	/** Foot IK on/off (tests compare both). */
	bool bAllowFootIK = true;

	const FContactAnimDebug& GetDebug() const;
	const FContactAnimProxy& GetContactProxy() const;
	bool AssetsLoaded() const { return bAssetsLoaded; }

private:
	void FillInputsFromCharacter(float DeltaSeconds);

	UPROPERTY(Transient) TObjectPtr<UBlendSpace> ForwardSpace;
	UPROPERTY(Transient) TObjectPtr<UBlendSpace> StrafeSpace;
	UPROPERTY(Transient) TObjectPtr<UBlendSpace> CrouchSpace;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> IdleClip;
	bool bAssetsLoaded = false;
	FVector PrevFootWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bHavePrevFoot = false;
};
