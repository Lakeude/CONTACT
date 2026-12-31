// CONTACT - ContactBody

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ContactTypes.h"
#include "ContactStance.h"
#include "ContactMovementComponent.generated.h"

/** Values the owning character feeds into locomotion each frame (physiology outputs). Not part of the predicted move state. */
struct FContactLocomotionModifiers
{
	float FatigueSpeedScale = 1.f;
	bool bSprintAllowed = true;
	float LoadKg = 25.f;
	float MedicalSpeedScale = 1.f;      // wounds and blood loss (ContactSystems)
	bool bMedicalSprintAllowed = true;
	float WeaponSpeedScale = 1.f;       // aiming a weapon slows you (ContactSystems)
	float CarrySpeedScale = 1.f;        // hauling a casualty slows you a great deal, and you cannot sprint or climb with one
	float WaterSpeedScale = 1.f;        // wading and swimming drag (ContactSystems)
	bool bWaterSprintAllowed = true;
	bool bStaggering = false;           // fighting for balance after a hit (FContactBalance): he stumbles on, slow, and cannot sprint
};

/** Custom movement modes (UCharacterMovementComponent::CustomMovementMode). */
namespace ContactMoveMode
{
	inline constexpr uint8 Mantle = 1;
}

enum class EContactMantleKind : uint8 { None = 0, Vault = 1, Climb = 2 };

/**
 * One planned vault or climb: a deterministic path (rise to the top of the obstacle, then forward over it), so client and server
 * integrate the same motion from the same start.
 */
struct FContactMantle
{
	EContactMantleKind Kind = EContactMantleKind::None;
	FVector Start = FVector::ZeroVector;   // capsule centre at the start
	FVector Rise = FVector::ZeroVector;    // capsule centre once lifted clear of the top (still in front of the obstacle)
	FVector End = FVector::ZeroVector;     // capsule centre at the end (on top of a climbed ledge, or on the far ground after a vault)
	FVector Edge = FVector::ZeroVector;    // the near top edge of the obstacle (world)
	FVector FarEdge = FVector::ZeroVector; // vault: the far top edge; climb: a point further onto the top
	float Radius = 34.f;                   // capsule radius
	float TopZ = 0.f;                      // height of the top surface
	float Height = 0.f;                    // obstacle height above the feet
	float Duration = 1.f;
	float Elapsed = 0.f;

	bool IsActive() const { return Kind != EContactMantleKind::None; }
	float Phase() const { return Duration > 0.f ? FMath::Clamp(Elapsed / Duration, 0.f, 1.f) : 1.f; }
	/** Fraction of the move spent rising before the forward part starts. */
	float RiseShare() const { return Kind == EContactMantleKind::Vault ? 0.40f : 0.58f; }
	/** Capsule centre at phase S in [0,1]. */
	CONTACTBODY_API FVector PointAt(float S) const;
};

/**
 * Locomotion with a continuous stance ladder and client prediction for every state the player can request.
 *
 * Network model: the client sends four custom bits with every move (Sprint, Run, DesiredStance x2). Stance level is
 * integrated inside PerformMovement (so server and client advance it identically for identical moves) and is saved/restored
 * per saved-move so correction replays reproduce it.
 */
UCLASS()
class CONTACTBODY_API UContactMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UContactMovementComponent();

	// ---- Player intent (predicted; encoded in compressed flags) ----
	bool bWantsSprint = false;
	/** true = jog/run pace, false = walk pace. */
	bool bWantsRun = true;
	EContactStance DesiredStance = EContactStance::Standing;

	// ---- Simulated state ----
	/** 0 standing .. 3 prone. */
	float StanceLevel = 0.f;
	/** Levels/s, positive = going down. */
	float StanceLevelVelocity = 0.f;
	/** True while sprint is actually in effect (intent AND allowed AND anatomically possible). */
	bool bSprintActive = false;
	EContactSurface CurrentSurface = EContactSurface::Default;
	/** Rise over run along the direction of travel (percent, positive uphill). */
	float GradePercent = 0.f;

	FContactLocomotionModifiers Modifiers;

	// ---- Tuning (stance transition speeds, levels per second) ----
	float StanceDownRate[3] = { 1.8f, 1.6f, 0.75f };  // standing->crouch, crouch->kneel, kneel->prone
	float StanceUpRate[3]   = { 1.4f, 1.0f, 0.60f };  // crouch->standing, kneel->crouch, prone->kneel
	float StanceAccel = 6.f;

	// The pelvis has to keep up with the mouse. A slow pelvis pins the chest (and so the view) at the spine's twist limit and the picture then
	// trails the mouse for seconds; these rates let a 180 degree turn finish in well under a second.
	float HipTurnRateMoving = 520.f;
	float HipTurnRateInPlace = 420.f;
	float HipTwistLimit = 38.f;

	// ---- API ----
	void SetWantsSprint(bool bInWantsSprint) { bWantsSprint = bInWantsSprint; }
	void SetWantsRun(bool bInWantsRun) { bWantsRun = bInWantsRun; }
	void SetDesiredStance(EContactStance InStance) { DesiredStance = InStance; }

	/** Apply a stance level and resize the capsule (feet stay planted). If bCheckClearance, refuses to grow into geometry. Returns the level actually applied. */
	float ApplyStanceLevel(float NewLevel, bool bCheckClearance);

	/** Re-trace the surface under the feet. */
	void UpdateSurface();

	bool IsTransitioningStance() const;

	// ---- Vaulting and climbing ----
	/** Largest obstacle that can be vaulted over (cm above the feet), the largest that can be climbed, and the smallest that needs either. */
	float MaxVaultHeight = 130.f;
	float MaxClimbHeight = 210.f;
	float MinMantleHeight = 48.f;
	/** Thickest obstacle a vault can clear. */
	float MaxVaultDepth = 110.f;

	/** The mantle in progress (valid while IsMantling). */
	FContactMantle Mantle;
	bool IsMantling() const { return MovementMode == MOVE_Custom && CustomMovementMode == ContactMoveMode::Mantle; }

	/** Looks ahead (along Facing, or where the body points when zero) for an obstacle that can be vaulted or climbed. Does not move anything. */
	bool FindMantle(const FVector& Facing, FContactMantle& Out) const;

	// ---- UCharacterMovementComponent ----
	virtual bool DoJump(bool bReplayingMoves, float DeltaTime) override;
	virtual bool CanAttemptJump() const override;
	virtual void PhysCustom(float DeltaTime, int32 Iterations) override;
	virtual float GetMaxSpeed() const override;
	virtual float GetMaxAcceleration() const override;
	virtual void ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration) override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;
	virtual void PhysicsRotation(float DeltaTime) override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual class FNetworkPredictionData_Client* GetPredictionData_Client() const override;

private:
	void AdvanceStance(float DeltaSeconds);
	void PhysMantle(float DeltaTime, int32 Iterations);
	void EndMantle(bool bCompleted);
	bool bTurningInPlace = false;
};

class CONTACTBODY_API FSavedMove_Contact : public FSavedMove_Character
{
public:
	typedef FSavedMove_Character Super;

	uint8 bSavedWantsSprint : 1;
	uint8 bSavedWantsRun : 1;
	uint8 SavedDesiredStance : 2;

	float SavedPreStanceLevel = 0.f;
	float SavedPreStanceVelocity = 0.f;
	FContactMantle SavedPreMantle;

	FSavedMove_Contact();

	virtual void Clear() override;
	virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override;
	virtual void SetInitialPosition(ACharacter* C) override;
	virtual void PrepMoveFor(ACharacter* C) override;
	virtual uint8 GetCompressedFlags() const override;
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override;
};

class CONTACTBODY_API FNetworkPredictionData_Client_Contact : public FNetworkPredictionData_Client_Character
{
public:
	typedef FNetworkPredictionData_Client_Character Super;
	FNetworkPredictionData_Client_Contact(const UCharacterMovementComponent& ClientMovement);
	virtual FSavedMovePtr AllocateNewMove() override;
};
