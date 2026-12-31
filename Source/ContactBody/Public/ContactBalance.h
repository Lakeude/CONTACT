// CONTACT - ContactBody: a living body that has been hit fights to stay on its feet as it goes down.
//
// A balance controller, not a physics ragdoll. The body is treated as an inverted pendulum: a round gives it a shove, the point it is
// about to fall over (the "capture point") runs out from under it, and the feet step to that point one at a time while the trunk sways,
// the arms go out and a hand goes to the wound. It only buys time: after a second or so the steps fall behind, the knees give and the trunk
// goes over the way he was pushed, and the owner hands the falling body to the existing ragdoll. More rounds, or a leg shot away, bring
// that forward; when the capture point is further away than a leg can reach he goes down at once.
//
// Plain code with no engine objects inside, so tests can drive it directly. The server's copy decides whether balance is lost; every
// machine runs its own copy for the pose. The pose is laid over the locomotion by FContactAnimProxy.

#pragma once

#include "CoreMinimal.h"

class ACharacter;

/** What the body looks like while it is catching itself. World space unless it says otherwise; already faded in and out. */
struct FContactStaggerPose
{
	/** How much the balance controller owns the feet, 0..1. */
	float Alpha = 0.f;
	/** Shift of the hips from where they stand at rest, cm (downwards when the legs reach out or a knee gives). */
	FVector PelvisOffset = FVector::ZeroVector;
	/** Tip and twist of the trunk about the hips. */
	FQuat TrunkTilt = FQuat::Identity;
	/** The part of that tip the pelvis itself makes; the spine bends the rest. */
	FQuat PelvisTilt = FQuat::Identity;
	/** Ankle positions, left and right. */
	FVector FootWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	/** Toes-down angle of a foot in the air, degrees. */
	float FootPitchDeg[2] = { 0.f, 0.f };
	/** Arms with nothing in them: out from the sides, swung forward, and bent at the elbow (degrees). */
	float ArmOutDeg[2] = { 0.f, 0.f };
	float ArmSwingDeg[2] = { 0.f, 0.f };
	float ElbowDeg[2] = { 0.f, 0.f };
	/** The hand that goes to the wound (0 left, 1 right, -1 none), how far it has got, and where the wound is. */
	int32 WoundHand = -1;
	float WoundAlpha = 0.f;
	uint8 WoundRegion = 1;         // EContactBodyRegion: 1 torso, 2 arm L, 3 arm R, 4 leg L, 5 leg R
	float WoundSideCm = 0.f;       // torso: how far right of the middle
	float WoundUpCm = 20.f;        // torso: how far above the hips

	bool IsActive() const { return Alpha > 0.001f; }
};

struct FContactBalanceHit
{
	FVector Location = FVector::ZeroVector;
	FVector Direction = FVector::ZeroVector;   // the way the round was travelling
	float EnergyJ = 0.f;
	uint8 Region = 1;                          // EContactBodyRegion
};

/** Where the body is this frame. */
struct FContactBalanceContext
{
	FVector Floor = FVector::ZeroVector;       // the ground under the middle of the body
	float HipYawDeg = 0.f;
	FVector Velocity = FVector::ZeroVector;
	float HipHeight = 95.f;
	/** Ankles in the world: where the animation wants them, and where they were last drawn. */
	bool bHaveFeet = false;
	FVector AnimatedFoot[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ShownFoot[2] = { FVector::ZeroVector, FVector::ZeroVector };
	/** Ground height at a point; returns false when there is none within a step's height. Level ground when unset. */
	TFunction<bool(const FVector& At, double& OutZ)> Ground;

	/** Fills everything from a character whose mesh runs a UContactAnimInstance. */
	CONTACTBODY_API static FContactBalanceContext For(const ACharacter& Character, float StanceLevel);
};

class CONTACTBODY_API FContactBalance
{
public:
	/** Takes a hit. Starts the stagger, or adds to the one under way (and hurries the fall). */
	void Push(const FContactBalanceHit& Hit, const FContactBalanceContext& Context);
	void Tick(float DeltaSeconds, const FContactBalanceContext& Context);
	void Reset() { *this = FContactBalance(); }

	/** Staggering or going over. */
	bool IsActive() const { return bActive; }
	/** Still on his feet and fighting for balance. */
	bool IsFighting() const { return bActive && !bEnding; }
	/** He cannot hold it any longer: the ragdoll takes over from here. Stays set until Reset. */
	bool HasLostBalance() const { return bLost; }
	/** 0 while he still holds himself up .. 1 as he goes. */
	float GetToppling() const { return Topple; }
	/** The way he goes over (horizontal, unit length). */
	FVector GetFallDirection() const { return FallDir; }
	/** How long somebody hit once like this keeps himself up, seconds. */
	static float SecondsOnFeet(float EnergyJ, uint8 Region);

	const FContactStaggerPose& GetPose() const { return Pose; }
	/** What is left of the shove (horizontal, cm/s). */
	FVector GetShove() const { return Shove; }
	int32 GetStepsTaken() const { return StepsTaken; }

	/** The speed a round of this energy gives the body, cm/s. Larger than momentum alone would: most of it is the man's own recoil from the pain. */
	static float ShoveFromEnergy(float EnergyJ);
	/** The share of that speed the whole body travels with; the rest goes into the sway of the hips and trunk. */
	static constexpr float TravelShare = 0.75f;
	/** Natural frequency of a standing man tipping over his feet, rad/s: sqrt(g / hip height). */
	static constexpr float PendulumOmega = 3.2f;
	/** How far away the capture point may get before no step will save him, cm. */
	static constexpr float CatchReachCm = 100.f;

	/** While staggering the ground brakes a body this gently (it stumbles on instead of stopping dead). */
	static constexpr float StumbleFriction = 1.4f;
	static constexpr float StumbleBraking = 132.f;

private:
	struct FFoot
	{
		FVector Pos = FVector::ZeroVector;
		FVector From = FVector::ZeroVector;
		FVector To = FVector::ZeroVector;
		FVector Home = FVector::ZeroVector;    // hip frame, relative to the floor point
		bool bSwinging = false;
		float T = 0.f;
		float Duration = 0.2f;
		float Arc = 8.f;
	};

	void Begin(const FContactBalanceContext& Context);
	void Substep(float Dt, const FContactBalanceContext& Context);
	void StepFeet(float Dt, const FContactBalanceContext& Context);
	void BuildPose(const FContactBalanceContext& Context);
	void UpdateHomes(const FContactBalanceContext& Context);
	FVector FootGoal(int32 Side, const FContactBalanceContext& Context) const;
	FVector TravelVelocity(const FContactBalanceContext& Context) const;
	/** 0..1, the same on every machine for the same round: no two hits look alike, but everybody sees the same one. */
	float Vary(int32 Which) const;
	void MoveArms(float Dt, const FContactBalanceContext& Context);

	bool bActive = false;
	bool bEnding = false;
	bool bLost = false;
	bool bLegHit[2] = { false, false };
	float SinceHit = 0.f;
	float FallAt = 1.f;                       // on Clock: when he can no longer stay up
	float SinceLost = 0.f;
	float Topple = 0.f;
	FVector FallAim = FVector::ZeroVector;
	FVector FallDir = FVector::ZeroVector;
	float SinceLanding = 1.f;
	float Clock = 0.f;
	float Fade = 0.f;
	float Effort = 0.f;
	int32 LastFoot = -1;
	int32 StepsTaken = 0;

	FVector Shove = FVector::ZeroVector;      // cm/s
	FVector Sway = FVector::ZeroVector;       // hips, cm
	FVector SwayVel = FVector::ZeroVector;
	FVector Lean = FVector::ZeroVector;       // trunk, degrees toward a world direction
	FVector LeanVel = FVector::ZeroVector;
	float Twist = 0.f, TwistVel = 0.f;        // degrees about up
	float Dip = 0.f, DipVel = 0.f;            // hips down, cm
	FFoot Feet[2];

	uint32 Seed = 0;
	float HoldShare = 0.45f;
	int32 WeakSide = 0;                       // the knee that gives first
	bool bKneeGave = false;
	float Curl = 0.f, CurlVel = 0.f, CurlAim = 0.f;   // bent forward over the wound, degrees
	float ArmOut[2] = { 0.f, 0.f }, ArmOutVel[2] = { 0.f, 0.f };
	float ArmSwing[2] = { 0.f, 0.f }, ArmSwingVel[2] = { 0.f, 0.f };
	float Elbow[2] = { 0.f, 0.f }, ElbowVel[2] = { 0.f, 0.f };

	int32 WoundHand = -1;
	uint8 WoundRegion = 1;
	float WoundSideCm = 0.f;
	float WoundUpCm = 20.f;
	float WoundAlpha = 0.f;

	FContactStaggerPose Pose;
};
