// CONTACT - ContactCamera

#include "ContactFootageLook.h"

namespace ContactFootage
{
	void FExposure::Reset()
	{
		History.Reset();
		Clock = EV = Rate = Target = 0.f;
		bStarted = bOpening = false;
	}

	float FExposure::Step(float MeteredEV, float DeltaSeconds, const FContactFootageSettings& S, float MinEV, float MaxEV)
	{
		const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.25f);
		const float Metered = FMath::Clamp(MeteredEV, MinEV, MaxEV);
		Clock += Dt;
		History.Add(FVector2f(Clock, Metered));
		int32 Old = 0;
		while (Old + 1 < History.Num() && History[Old + 1].X <= Clock - S.MeterDelaySeconds) { ++Old; }
		if (Old > 0) { History.RemoveAt(0, Old, EAllowShrinking::No); }

		if (!bStarted || Clock < S.SettleSeconds)
		{
			// The camera has only just started: no swing from an arbitrary first value.
			bStarted = true;
			EV = Target = Metered;
			Rate = 0.f;
			return EV;
		}

		const float Seen = History[0].Y;
		if (FMath::Abs(Seen - Target) > S.DeadbandEV)
		{
			if (FMath::Abs(Seen - EV) > S.DeadbandEV) { bOpening = Seen < EV; }
			Target = Seen;
		}
		Target = FMath::Clamp(Target, MinEV, MaxEV);

		// A spring with too little damping, in small steps so the result does not depend on the frame rate.
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dt * 240.f));
		const float H = Dt / Steps;
		for (int32 I = 0; I < Steps; ++I)
		{
			const float W = bOpening ? S.OpenUpSpeed : S.StopDownSpeed;
			Rate += (W * W * (Target - EV) - 2.f * S.Damping * W * Rate) * H;
			Rate = FMath::Clamp(Rate, -S.MaxOpenUpRate, S.MaxStopDownRate);
			EV += Rate * H;
		}
		// The dark limit is firm (it is what keeps night dark); the bright limit may be overshot.
		const float Limited = FMath::Clamp(EV, MinEV, MaxEV + S.OvershootAboveMaxEV);
		if (Limited != EV) { EV = Limited; Rate = 0.f; }
		return EV;
	}

	void FRollingShutter::Reset()
	{
		Linear = Quadratic = TurnRate = FVector2f::ZeroVector;
		Motion = 0.f;
		bHasPrevious = false;
	}

	void FRollingShutter::Step(const FQuat& CameraRotation, float DeltaSeconds, float HorizontalFovDeg, float Aspect, const FContactFootageSettings& S)
	{
		if (DeltaSeconds <= UE_KINDA_SMALL_NUMBER) { return; }
		const FRotator Turn = bHasPrevious ? (Previous.Inverse() * CameraRotation).Rotator().GetNormalized() : FRotator::ZeroRotator;
		Previous = CameraRotation;
		bHasPrevious = true;
		if (FMath::Abs(Turn.Yaw) > 40.f || FMath::Abs(Turn.Pitch) > 40.f)
		{
			// A cut (respawn, another seat), not a turn.
			Linear = Quadratic = TurnRate = FVector2f::ZeroVector;
			return;
		}
		const FVector2f Raw = FVector2f(FMath::DegreesToRadians(Turn.Yaw), FMath::DegreesToRadians(Turn.Pitch)) / DeltaSeconds;
		const FVector2f Before = TurnRate;
		TurnRate += (Raw - TurnRate) * (1.f - FMath::Exp(-DeltaSeconds / 0.012f));
		const FVector2f Acceleration = (TurnRate - Before) / FMath::Max(DeltaSeconds, S.ReadoutSeconds);

		// Radians to a fraction of the picture, near the middle of the frame.
		const float TanX = FMath::Max(0.05f, FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(HorizontalFovDeg, 5.f, 165.f)) * 0.5f));
		const FVector2f ToPicture(0.5f / TanX, -0.5f * FMath::Max(Aspect, 0.1f) / TanX);
		const float T = S.ReadoutSeconds;
		Linear = TurnRate * T * ToPicture;
		Quadratic = Acceleration * (0.5f * T * T) * ToPicture;

		const float Speed = FMath::Clamp(TurnRate.Size() / 3.f, 0.f, 1.f);
		Motion += (Speed - Motion) * (1.f - FMath::Exp(-DeltaSeconds / (Speed > Motion ? 0.05f : 0.25f)));
	}

	FVector2f FRollingShutter::OffsetAt(float Row, const FContactFootageSettings& S) const
	{
		const float Limit = S.CropFraction * 0.5f;
		const FVector2f O = Linear * Row + Quadratic * (Row * Row);
		return FVector2f(FMath::Clamp(O.X, -Limit, Limit), FMath::Clamp(O.Y, -Limit, Limit));
	}

	void FWhiteBalance::Reset()
	{
		Clock = SettledEV = 0.f;
		TemperatureK = 6500.f;
		Tint = 0.f;
		bStarted = false;
	}

	void FWhiteBalance::Step(float MeteredEV, float DeltaSeconds, const FContactFootageSettings& S)
	{
		if (!bStarted) { SettledEV = MeteredEV; bStarted = true; }
		Clock += DeltaSeconds;
		SettledEV += (MeteredEV - SettledEV) * (1.f - FMath::Exp(-DeltaSeconds / FMath::Max(S.WhiteSettleSeconds, 0.05f)));
		const float Lag = FMath::Clamp((MeteredEV - SettledEV) * S.WhiteLagKPerEV, -500.f, 500.f);
		// Two slow waves that do not line up, so the drift never looks like a cycle.
		const float Drift = 0.6f * FMath::Sin(Clock * 0.23f) + 0.4f * FMath::Sin(Clock * 0.091f + 1.7f);
		TemperatureK = 6500.f + S.WhiteTempErrorK + S.WhiteDriftK * Drift + Lag;
		Tint = S.WhiteTintError * (1.f + 0.4f * FMath::Sin(Clock * 0.137f + 0.6f));
	}

	float GrainGain(float MeteredEV, const FContactFootageSettings& S)
	{
		return 1.f - FMath::SmoothStep(S.GrainDarkEV, S.GrainBrightEV, MeteredEV);
	}

	float CodecLoad(float TimeSeconds, float Motion, const FContactFootageSettings& S)
	{
		const float Period = FMath::Max(S.KeyframeSeconds, 0.1f);
		const float SinceKey = FMath::Fmod(FMath::Max(TimeSeconds, 0.f), Period) / Period;
		return 1.f + 0.25f * SinceKey + 0.8f * FMath::Clamp(Motion, 0.f, 1.f);
	}
}