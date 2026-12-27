// CONTACT - ContactCore

#pragma once

#include "CoreMinimal.h"
#include "ContactTypes.h"

/**
 * Snapshot of the simulated human body that the camera (and later audio/equipment systems) consume.
 * HumanBodySimulation produces it, ChestCamera consumes it. This struct is the only coupling between the
 * two modules, which keeps both independently testable with synthetic input.
 */
struct FContactBodyMotion
{
	// ---- Kinematics (body frame: X = hips forward, Y = hips right, Z = up; cm, cm/s, cm/s^2) ----
	FVector LocalVelocity = FVector::ZeroVector;
	FVector LocalAcceleration = FVector::ZeroVector;
	float Speed2D = 0.f;
	bool bGrounded = true;
	/** Downward speed (cm/s) on the frame the body landed, else 0. */
	float LandingSpeed = 0.f;
	float SlopeDegrees = 0.f;

	// ---- Posture ----
	/** Continuous stance level: 0 standing, 1 crouching, 2 kneeling, 3 prone. */
	float StanceLevel = 0.f;
	/** Rate of change of StanceLevel (levels/s, positive = going down). */
	float StanceLevelVelocity = 0.f;
	EContactGait Gait = EContactGait::Run;

	// ---- Gait cycle ----
	/** 0..1 across a full stride (two steps). 0 = left footfall, 0.5 = right footfall. */
	float StridePhase = 0.f;
	/** Monotonic footfall counter. */
	int32 StepIndex = 0;
	/** Relative impact of the most recent footfall (about 0.5 walking, 1 running, 2 sprinting). */
	float LastStepStrength = 0.f;
	float StepRateHz = 0.f;
	/** 0..1, how much the gait cycle is currently driving the body. */
	float GaitDrive = 0.f;

	// ---- Physiology ----
	/** 0 fresh .. 1 exhausted. */
	float Fatigue = 0.f;
	/** 0..1 breath cycle phase (0 = start of inhale). */
	float BreathPhase = 0.f;
	/** 0..1 resting..maximal breathing depth. */
	float BreathDepth = 0.15f;
	float LoadKg = 0.f;

	// ---- Environment ----
	EContactSurface Surface = EContactSurface::Default;

	// ---- World reference frame ----
	/** Feet (bottom of capsule) location in world space. */
	FVector FeetLocation = FVector::ZeroVector;
	/** Hip/pelvis orientation (only yaw is used). */
	FRotator HipRotation = FRotator::ZeroRotator;
	/** Head/aim orientation in world space (what the player is looking at). */
	FRotator HeadRotation = FRotator::ZeroRotator;
	/** Torso (chest) yaw in world space. */
	float TorsoYaw = 0.f;
	/** Flex of the spine relative to the stance bias (deg, positive = arching back / pitching up). */
	float TorsoFlex = 0.f;
	/** 0..1: how much the soldier is bracing a shouldered weapon (aiming). The camera then moves less with gait and breathing. */
	float AimBrace = 0.f;
	/** -1 (leaning left) .. +1 (leaning right), smoothed: the trunk tips and the eye moves sideways round a corner. */
	float Lean = 0.f;
	/** Fighting for balance after a hit: the hips are shifted (world, cm) and the trunk tipped about them. The camera and the rifle go with it. */
	FVector StaggerOffset = FVector::ZeroVector;
	FQuat StaggerTilt = FQuat::Identity;
};
