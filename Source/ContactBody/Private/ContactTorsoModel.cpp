// CONTACT - ContactBody

#include "ContactTorsoModel.h"

using namespace ContactMath;

FContactTorsoModel::FContactTorsoModel() = default;

void FContactTorsoModel::Reset(float InYaw, float InFlex)
{
	Yaw = WrapDeg(InYaw);
	Flex = InFlex;
	bFollowYaw = bFollowPitch = false;
	YawFollower.Reset();
	PitchFollower.Reset();
}

void FContactTorsoModel::SetState(float InYaw, float InFlex)
{
	Yaw = WrapDeg(InYaw);
	Flex = InFlex;
}

void FContactTorsoModel::GetHeadPitchRange(const FContactStanceProfile& Stance, const FContactTorsoSettings& Settings, float& OutMin, float& OutMax)
{
	OutMin = Stance.TorsoPitchBias + Stance.MinTorsoFlex - Settings.HeadExtraPitchDeg;
	OutMax = Stance.TorsoPitchBias + Stance.MaxTorsoFlex + Settings.HeadExtraPitchDeg;
}

void FContactTorsoModel::Update(float InDt, float HeadYaw, float HeadPitch, float HipYaw, const FContactStanceProfile& Stance)
{
	const float Dt = FMath::Clamp(InDt, 0.f, 0.1f);
	if (Dt <= 0.f)
	{
		return;
	}

	// ---- Pitch (spine flex). Limits move continuously with the stance. ----
	{
		Flex = FMath::Clamp(Flex, Stance.MinTorsoFlex, Stance.MaxTorsoFlex);
		const float TargetFlex = FMath::Clamp(HeadPitch - Stance.TorsoPitchBias, Stance.MinTorsoFlex, Stance.MaxTorsoFlex);
		const float Err = TargetFlex - Flex;
		const float Abs = FMath::Abs(Err);
		if (!bFollowPitch && Abs > Settings.PitchDeadzoneDeg)
		{
			bFollowPitch = true;
		}
		else if (bFollowPitch && Abs < Settings.PitchDeadzoneDeg * Settings.ReleaseFraction)
		{
			bFollowPitch = false;
		}
		Flex += PitchFollower.Step(bFollowPitch ? Err : 0.f, Settings.PitchGain, Settings.PitchMaxRateDegPerSec, Settings.PitchMaxAccelDegPerSec2, Dt);
		Flex = FMath::Clamp(Flex, Stance.MinTorsoFlex, Stance.MaxTorsoFlex);
	}

	// ---- Yaw (spine twist + chest rotation) ----
	{
		const float Err = WrapDeg(HeadYaw - Yaw);
		const float Abs = FMath::Abs(Err);
		if (!bFollowYaw && Abs > Settings.YawDeadzoneDeg)
		{
			bFollowYaw = true;
		}
		else if (bFollowYaw && Abs < Settings.YawDeadzoneDeg * Settings.ReleaseFraction)
		{
			bFollowYaw = false;
		}
		Yaw = WrapDeg(Yaw + YawFollower.Step(bFollowYaw ? Err : 0.f, Settings.YawGain, Settings.YawMaxRateDegPerSec, Settings.YawMaxAccelDegPerSec2, Dt));

		// The spine cannot twist further than the hips allow. The hips (driven by the movement component) will catch up.
		const float Rel = WrapDeg(Yaw - HipYaw);
		if (FMath::Abs(Rel) > Settings.TwistLimitDeg)
		{
			Yaw = WrapDeg(HipYaw + FMath::Sign(Rel) * Settings.TwistLimitDeg);
			YawFollower.Reset();
		}
	}
}
