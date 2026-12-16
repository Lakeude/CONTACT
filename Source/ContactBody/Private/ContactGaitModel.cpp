// CONTACT - ContactBody

#include "ContactGaitModel.h"
#include "ContactStance.h"
#include "ContactMath.h"

namespace
{
	constexpr float kSpeedKeys[5] = { 0.f, 60.f, 140.f, 290.f, 580.f };
	constexpr float kCadenceHz[5] = { 0.9f, 1.1f, 1.8f, 2.6f, 3.4f };
	constexpr float kStanceCadence[4] = { 1.0f, 0.95f, 0.7f, 0.45f };
	constexpr float kStanceImpact[4] = { 1.0f, 0.8f, 0.5f, 0.2f };
	constexpr float kMovingThreshold = 12.f;
	constexpr float kSettleCadenceHz = 1.4f;

	float Ladder(const float (&Values)[4], float Level)
	{
		const float L = FMath::Clamp(Level, 0.f, 3.f);
		const int32 Lo = FMath::Min(FMath::FloorToInt(L), 2);
		return FMath::Lerp(Values[Lo], Values[Lo + 1], L - static_cast<float>(Lo));
	}
}

void FContactGaitModel::Reset(int32 Seed)
{
	Random.Initialize(Seed != 0 ? Seed : 1);
	Steps = 0.0;
	StepIndex = 0;
	Jitter = 0.f;
	LastStrength = 0.f;
	bCompletingStep = false;
}

float FContactGaitModel::Gaussian()
{
	return (Random.FRand() + Random.FRand() + Random.FRand() - 1.5f) * 2.f;
}

float FContactGaitModel::CadenceHz(float Speed2D, float StanceLevel, const FContactSurfaceProfile& Surface)
{
	const FContactStanceProfile Prof = ContactStance::Sample(StanceLevel);
	const float EffSpeed = Speed2D * (290.f / FMath::Max(Prof.RunSpeed, 1.f));
	float Hz = ContactMath::Lookup(kSpeedKeys, kCadenceHz, EffSpeed);
	Hz *= Ladder(kStanceCadence, StanceLevel);
	Hz /= FMath::Pow(FMath::Max(Surface.StepLengthScale, 0.3f), 0.6f);
	return Hz;
}

void FContactGaitModel::Update(float Dt, float Speed2D, bool bGrounded, float StanceLevel, const FContactSurfaceProfile& Surface, float Fatigue, FContactGaitOutput& Out)
{
	Out.bFootfallThisFrame = false;
	const bool bMoving = bGrounded && Speed2D > kMovingThreshold;

	float RateHz = 0.f;
	if (bMoving)
	{
		bCompletingStep = false;
		RateHz = CadenceHz(Speed2D, StanceLevel, Surface) * (1.f + Jitter);
	}
	else if (bGrounded)
	{
		// Stopped. If we are between footfalls, finish the step and plant the foot.
		const double FracStep = Steps - FMath::FloorToDouble(Steps);
		if (FracStep > 1e-4)
		{
			bCompletingStep = true;
		}
		if (bCompletingStep)
		{
			RateHz = kSettleCadenceHz;
		}
	}
	else
	{
		// Airborne: the gait cycle is suspended.
		RateHz = 0.f;
	}

	if (RateHz > 0.f)
	{
		const int32 PrevFloor = static_cast<int32>(FMath::FloorToDouble(Steps));
		Steps += static_cast<double>(RateHz) * Dt;
		int32 NewFloor = static_cast<int32>(FMath::FloorToDouble(Steps));

		if (!bMoving && bCompletingStep && NewFloor > PrevFloor)
		{
			// Foot planted: stop exactly on the footfall.
			Steps = static_cast<double>(NewFloor);
			bCompletingStep = false;
		}

		if (NewFloor > PrevFloor)
		{
			StepIndex = NewFloor;
			Out.bFootfallThisFrame = true;

			const float StrengthBase = FMath::Clamp(Speed2D / 290.f, 0.15f, 2.2f);
			LastStrength = StrengthBase * Ladder(kStanceImpact, StanceLevel) * FMath::Clamp(1.f + 0.05f * Gaussian(), 0.85f, 1.15f);

			const float Sigma = Surface.StepIrregularity * 0.8f + 0.03f * Fatigue + 0.01f;
			Jitter = FMath::Clamp(Gaussian() * Sigma, -3.f * Sigma, 3.f * Sigma);
		}
	}

	Out.StepIndex = StepIndex;
	Out.StridePhase = static_cast<float>(FMath::Frac(Steps * 0.5));
	Out.LastStepStrength = LastStrength;
	Out.StepRateHz = RateHz;
	Out.GaitDrive = (bMoving || bCompletingStep) ? 1.f : 0.f;
}
