// CONTACT - ContactBody: poses for whole-body actions (climbing, vaulting, dragging a casualty, ...).
//
// These are procedural poses, written by hand from a few targets; they are layered over the locomotion pose by FContactAnimProxy.
// They are not motion-captured.

#pragma once

#include "CoreMinimal.h"
#include "ContactMovementComponent.h"

struct FContactActionPose
{
	/** 0 = no action, 1 = the action pose fully replaces the carried-weapon pose and the walk cycle. */
	float Alpha = 0.f;
	/** The walk cycle would only fight the action. */
	bool bFreezeLocomotion = false;
	/** Forward lean of the trunk, degrees (positive = leaning forward). */
	float LeanDeg = 0.f;
	/** Vertical shift of the pelvis, cm. */
	float PelvisDz = 0.f;
	/** Wrist and ankle targets in world space with their blend weights (left, right). */
	float HandAlpha[2] = { 0.f, 0.f };
	FVector HandWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float FootAlpha[2] = { 0.f, 0.f };
	FVector FootWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	/** How closed each hand is while it grips (0 = leave the default relaxed curl). */
	float GripCurl[2] = { 0.f, 0.f };

	bool IsActive() const { return Alpha > 0.001f; }
	void Reset() { *this = FContactActionPose(); }
};

/**
 * The flinch of a living body that has just been hit: the trunk is shoved the way the round was going, recovers with a small rebound, and
 * the part that was hit shows it (head snaps, a hit leg gives a little, an arm pulls the shoulder).
 */
struct FContactHitReaction
{
	/** Seconds since the hit (large = none). */
	float Age = 99.f;
	/** Size of the shove at its peak, degrees of trunk lean. */
	float StrengthDeg = 0.f;
	/** Which way the round was travelling, horizontally, in the hips' frame (X forward, Y right); unit length or zero. */
	FVector2D PushHip = FVector2D::ZeroVector;
	/** EContactBodyRegion as an integer: 0 head, 1 torso, 2 arm L, 3 arm R, 4 leg L, 5 leg R. */
	uint8 Region = 1;

	bool IsActive() const { return Age < 0.9f && StrengthDeg > 0.01f; }
	/** -0.3 .. 1: how far into the flinch (fast onset, quick recovery, small rebound). */
	CONTACTBODY_API static float Envelope(float Age);
	float Weight() const { return IsActive() ? Envelope(Age) : 0.f; }
	/** Trunk lean (degrees) for a bullet of EnergyJ: a handgun round jolts less than a rifle round, and nothing moves a man more than ~20 degrees. */
	CONTACTBODY_API static float StrengthFromEnergy(float EnergyJoules);
};

namespace ContactActionPoses
{
	/** The pose of a vault or climb at Phase 0..1. BodyFeet is the point on the floor under the capsule centre right now. */
	CONTACTBODY_API void BuildMantle(const FContactMantle& Mantle, float Phase, const FVector& BodyFeet, FContactActionPose& Out);
}
