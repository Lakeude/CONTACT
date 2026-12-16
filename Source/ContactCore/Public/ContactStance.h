// CONTACT - ContactCore

#pragma once

#include "CoreMinimal.h"
#include "ContactTypes.h"

/**
 * One rung of the stance ladder. The body is never "in" a stance by switch: it occupies a continuous
 * StanceLevel in [0,3] (Standing=0, Crouching=1, Kneeling=2, Prone=3) and every property is interpolated
 * along the ladder. Going prone from standing therefore physically passes through crouch and kneel poses.
 */
struct CONTACTCORE_API FContactStanceProfile
{
	float CapsuleHalfHeight = 88.f;
	float CapsuleRadius = 32.f;

	/** Height of the hip pivot above the feet/ground (cm). The spine pivots about this point. */
	float HipHeight = 95.f;
	/** Hip pivot to sternum mount point (cm). */
	float SpineLength = 38.f;
	/** Torso pitch relative to the horizon at neutral flex (deg, negative = leaning forward / camera looks down). */
	float TorsoPitchBias = 0.f;
	/** Torso flex limits relative to the bias (deg). Pitch up is positive. */
	float MinTorsoFlex = -45.f;
	float MaxTorsoFlex = 25.f;

	/** Maximum speeds (cm/s) for each gait. SprintSpeed == 0 means sprinting is anatomically unavailable. */
	float WalkSpeed = 140.f;
	float RunSpeed = 290.f;
	float SprintSpeed = 580.f;

	/** Metabolic cost multiplier relative to upright locomotion. */
	float EnergyCostScale = 1.f;
};

namespace ContactStance
{
	constexpr float MaxLevel = 3.f;

	/** Interpolated profile at a continuous stance level (clamped to [0, MaxLevel]). */
	CONTACTCORE_API FContactStanceProfile Sample(float Level);
	CONTACTCORE_API FContactStanceProfile GetRung(EContactStance Stance);
	CONTACTCORE_API float ToLevel(EContactStance Stance);
	/** Nearest discrete stance. */
	CONTACTCORE_API EContactStance Classify(float Level);
	CONTACTCORE_API const TCHAR* ToString(EContactStance Stance);
}
