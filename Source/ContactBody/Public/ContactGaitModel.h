// CONTACT - ContactBody

#pragma once

#include "CoreMinimal.h"
#include "ContactSurface.h"

struct FContactGaitOutput
{
	/** 0..1 across a stride (two steps). 0 = left footfall, 0.5 = right footfall. */
	float StridePhase = 0.f;
	int32 StepIndex = 0;
	/** Relative heel-strike strength of the last footfall (about 0.5 walking, 1 running, 2 sprinting). */
	float LastStepStrength = 0.f;
	float StepRateHz = 0.f;
	/** 1 while the gait cycle is driving the body (moving, or completing the step in progress). */
	float GaitDrive = 0.f;
	bool bFootfallThisFrame = false;
};

/**
 * Generates the step cycle of a walking/running/crawling body.
 *
 *  - Cadence comes from speed (real cadence/speed relationships), stance and surface.
 *  - Every step has its own timing jitter, sized by surface irregularity and fatigue (spec 6.2: steps are never identical).
 *  - Stopping completes the step in progress and plants the foot; the cycle does not freeze mid-air.
 *
 * Pure C++; no engine world needed.
 */
class CONTACTBODY_API FContactGaitModel
{
public:
	void Reset(int32 Seed);

	void Update(float Dt, float Speed2D, bool bGrounded, float StanceLevel, const FContactSurfaceProfile& Surface, float Fatigue, FContactGaitOutput& Out);

	/** Cadence in steps/s for a given speed and stance (exposed for tests and audio). */
	static float CadenceHz(float Speed2D, float StanceLevel, const FContactSurfaceProfile& Surface);

private:
	float Gaussian();

	FRandomStream Random;
	double Steps = 0.0; // continuous step counter; integer boundaries are footfalls
	int32 StepIndex = 0;
	float Jitter = 0.f;
	float LastStrength = 0.f;
	bool bCompletingStep = false;
};
