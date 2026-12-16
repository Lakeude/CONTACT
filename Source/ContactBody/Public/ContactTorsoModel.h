// CONTACT - ContactBody

#pragma once

#include "CoreMinimal.h"
#include "ContactStance.h"
#include "ContactMath.h"

struct FContactTorsoSettings
{
	/** The head may turn this far (deg) before the chest starts to follow. */
	float YawDeadzoneDeg = 14.f;
	float PitchDeadzoneDeg = 7.f;
	/** Once following, the chest stops when it is within this fraction of the deadzone. */
	float ReleaseFraction = 0.25f;

	float YawGain = 7.f;
	float YawMaxRateDegPerSec = 260.f;
	float YawMaxAccelDegPerSec2 = 900.f;

	float PitchGain = 6.f;
	float PitchMaxRateDegPerSec = 140.f;
	float PitchMaxAccelDegPerSec2 = 600.f;

	/** Maximum spine twist between hips and chest (deg). */
	float TwistLimitDeg = 70.f;
	/** How much further than the torso can flex the head may pitch (deg). Beyond that the mouse stops rotating the view. */
	float HeadExtraPitchDeg = 25.f;
};

/**
 * Separates head orientation from chest orientation (spec 3.1 / 3.7).
 *
 * The player's mouse drives the HEAD. The chest-mounted camera is attached to the CHEST. The chest only follows the head when
 * the head leaves a deadzone, and then it accelerates, cruises and decelerates like a real torso; it cannot twist past the
 * hips' limit, and its pitch is limited by the stance (a prone soldier cannot look up at the horizon with their chest).
 *
 * Pure C++.
 */
class CONTACTBODY_API FContactTorsoModel
{
public:
	FContactTorsoModel();

	void Configure(const FContactTorsoSettings& InSettings) { Settings = InSettings; }
	void Reset(float InYaw, float InFlex);

	/**
	 * @param HeadYaw/HeadPitch where the head is pointing (world, deg)
	 * @param HipYaw pelvis yaw (world, deg)
	 */
	void Update(float Dt, float HeadYaw, float HeadPitch, float HipYaw, const FContactStanceProfile& Stance);

	/** World-space chest yaw (deg). */
	float GetYaw() const { return Yaw; }
	/** Spine flex relative to the stance bias (deg, positive = pitching up). */
	float GetFlex() const { return Flex; }
	bool IsFollowingYaw() const { return bFollowYaw; }
	bool IsFollowingPitch() const { return bFollowPitch; }

	/** Directly set the state (simulated proxies). */
	void SetState(float InYaw, float InFlex);

	/** Allowed range of head pitch (world, deg) for the given stance. */
	static void GetHeadPitchRange(const FContactStanceProfile& Stance, const FContactTorsoSettings& Settings, float& OutMin, float& OutMax);

	const FContactTorsoSettings& GetSettings() const { return Settings; }

private:
	FContactTorsoSettings Settings;
	float Yaw = 0.f;
	float Flex = 0.f;
	bool bFollowYaw = false;
	bool bFollowPitch = false;
	ContactMath::FAngularFollower YawFollower;
	ContactMath::FAngularFollower PitchFollower;
};
