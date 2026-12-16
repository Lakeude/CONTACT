// CONTACT - ContactCamera

#pragma once

#include "CoreMinimal.h"
#include "ContactBodyMotion.h"
#include "ContactMath.h"
#include "ContactChestCameraSettings.h"

/** Result of one rig update. Location/Rotation are world space. The remaining fields are diagnostics used by tests and the debug overlay. */
struct CONTACTCAMERA_API FContactChestRigOutput
{
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;

	/** Height of the lens above the feet (cm). */
	float HeightAboveFeet = 0.f;
	/** Spine pitch in the world frame (deg, negative = leaning forward / looking down), including bias, flex and dynamic lean. */
	float SpinePitchDeg = 0.f;
	/** Pitch/Yaw/Roll of the gait-driven high-frequency motion before stabilization (deg). */
	FRotator RawGaitRotation = FRotator::ZeroRotator;
	/** Same after digital stabilization. */
	FRotator StabilizedGaitRotation = FRotator::ZeroRotator;
	/** Translation added by gait, impacts, breathing and mount compliance (cm, world axes). */
	FVector DynamicOffsetCm = FVector::ZeroVector;
};

/**
 * Physical model of an action camera strapped to a soldier's chest (spec sections 003.1-003.8).
 *
 * It is NOT a camera shake generator. The camera pose is derived kinematically from a spine pivoting about the hips
 * (stance ladder, torso flex, dynamic lean), then perturbed by:
 *   - gait oscillation driven by the body's actual stride phase and speed (vertical bob, lateral sway, roll, nod, torso counter-rotation),
 *   - heel-strike and landing impulses into an underdamped mount spring,
 *   - acceleration-driven lean and loose-mount shake,
 *   - breathing (supplied by the physiology model),
 *   - fatigue (droop, wobble, irregular amplitude) and surface response,
 *   - a very small broadband micro-vibration,
 * and finally a *limited* digital stabilizer that can remove at most MaxStabilizationStrength of the high-frequency rotation.
 *
 * It is a plain C++ class with no engine world dependency so it can be exercised by automation tests with synthetic input.
 */
class CONTACTCAMERA_API FContactChestRig
{
public:
	FContactChestRig();

	void Configure(const FContactChestCameraSettings& InSettings, int32 Seed);
	void Reset();

	/** Advance the model by Dt seconds. */
	void Update(float Dt, const FContactBodyMotion& Motion, FContactChestRigOutput& Out);

	const FContactChestCameraSettings& GetSettings() const { return Settings; }

private:
	void OnFootfall(const FContactBodyMotion& Motion);
	float Gaussian();
	float Noise(int32 Channel, float Hz1, float Hz2, float Hz3) const;

	FContactChestCameraSettings Settings;
	FRandomStream Random;

	bool bInitialized = false;
	double Time = 0.0;
	int32 LastStepIndex = 0;
	float PrevStanceLevelVelocity = 0.f;

	float GaitDrive = 0.f;
	float StepAmpCurrent = 1.f;
	float StepAmpTarget = 1.f;
	float SinkSmoothed = 0.f;

	// Mount flex filter on gait targets (the strap/case is not infinitely rigid).
	ContactMath::FSpring1D FilterX, FilterY, FilterZ, FilterPitch, FilterRoll, FilterYaw;
	// Impact response (heel strike, landing, prone contact).
	ContactMath::FSpring1D ImpactZ, ImpactPitch, ImpactRoll;
	// Loose mount shaken by body acceleration.
	ContactMath::FSpring1D ShakeX, ShakeY, ShakePitch;
	// Dynamic body lean into acceleration.
	ContactMath::FSpring1D LeanPitch, LeanRoll;

	FVector LocalAccelLP = FVector::ZeroVector;
	// Stabilizer reference (low-pass of raw high-frequency rotation): pitch, yaw, roll.
	FVector StabRef = FVector::ZeroVector;

	float NoisePhase[6][3] = {};
	float WobblePhase[3] = {};
};
