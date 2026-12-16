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
	FTransform DriverToWorld = FTransform::Identity;
	TArray<FTransform> DriverCS;              // driver component-space transforms, by driver mesh bone index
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
	FQuat HandFrameQ[2] = { FQuat::Identity, FQuat::Identity };   // rotates the mannequin hand's reference frame onto the soldier hand's (finger curls are carried across through it)

	/** Measured while evaluating (tests read them). */
	float LastFootErrorCm[2] = { 0.f, 0.f };
	float LastHandErrorCm[2] = { 0.f, 0.f };

private:
	uint32 CachedSerial = MAX_uint32;
	TArray<FTransform> RefCS;                 // soldier reference pose in component space, by compact index
	TArray<int32> PairCompact;                // soldier compact index for each pair
	TArray<int32> PairOfCompact;              // pair index for each soldier compact index (INDEX_NONE if the bone just follows its parent)
	TArray<FTransform> Scratch;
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

	/** Owner FP: when false, hide head/neck (legacy). Prefer true so the owner keeps a visible head. */
	void SetOwnerSeesHeadAndArms(bool bSees);
	/** Local FP: keep head/torso/legs, hide arms so sleeves do not near-clip and show their interiors. */
	void SetOwnerFirstPersonArmsHidden(bool bHideArms);

	/** The mannequin's colour for a country's uniform, applied to the cloth (skin, gloves and boots keep theirs). */
	void SetUniformTint(const FLinearColor& Tint);

	/** Rotates the mesh so that it faces +X in the actor, and places it on the floor like the mannequin. */
	void PlaceOnFloor(float HalfHeight, float Hover);

	/** The owner's own gloved hands and forearms, drawn for the owner only (the chest lens sees them on the rifle). Null until the owner's head and arms are hidden. */
	class UPoseableMeshComponent* GetHandsView() const { return HandsView; }
	bool AreHandsShown() const;

	/**
	 * Death: the body goes limp. The mannequin that drives the pose (it carries the helmet, vest and face marker) is simulated with its physics
	 * asset; this soldier mesh follows it, so everything on the body falls together. ImpulseCmKgS is a cosmetic jolt at HitLocation (cm kg/s),
	 * InheritVelocityCmS is the speed the person had (a runner does not stop dead).
	 */
	void StartRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation, const FVector& InheritVelocityCmS);
	/** Back on its feet (the TEST map's dummies stand up again): the mannequin returns to the capsule and animates again. */
	void StopRagdoll();
	bool IsRagdoll() const { return bRagdoll; }
	/** A little extra shove on a body that is already down (another round into it). */
	void PushRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation);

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
	void EnsureHandsView();
	UPROPERTY(Transient) TObjectPtr<class UPoseableMeshComponent> HandsView;
	UPROPERTY(Transient) TArray<TObjectPtr<class UMaterialInstanceDynamic>> HandsMaterials;
	FLinearColor LastTint = FLinearColor::White;
	TWeakObjectPtr<USkeletalMeshComponent> DriverComp;
	bool bRagdoll = false;
	TWeakObjectPtr<USceneComponent> BodyParentBeforeRagdoll, DriverParentBeforeRagdoll;
	FTransform BodyRelBeforeRagdoll, DriverRelBeforeRagdoll;
	bool bBound = false;
	bool bLeftIsLeft = true;
	float FaceYawDeg = 0.f;
};
