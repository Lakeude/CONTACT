// CONTACT - ContactCore
// Small, allocation-free dynamics primitives shared by the physical models.

#pragma once

#include "CoreMinimal.h"

namespace ContactMath
{
	/** Underdamped second-order spring integrated with fixed sub-steps (unconditionally stable for our frequencies). */
	struct FSpring1D
	{
		float X = 0.f;
		float V = 0.f;

		void Reset() { X = 0.f; V = 0.f; }
		void Impulse(float DeltaV) { V += DeltaV; }

		/** Drive toward Target with natural frequency (Hz) and damping ratio. */
		void Step(float Target, float FrequencyHz, float Zeta, float Dt)
		{
			if (Dt <= 0.f)
			{
				return;
			}
			const float Omega = 2.f * UE_PI * FrequencyHz;
			const int32 NumSteps = FMath::Clamp(FMath::CeilToInt(Dt / (1.f / 240.f)), 1, 64);
			const float H = Dt / static_cast<float>(NumSteps);
			for (int32 i = 0; i < NumSteps; ++i)
			{
				const float A = Omega * Omega * (Target - X) - 2.f * Zeta * Omega * V;
				V += A * H;
				X += V * H;
			}
		}

		/** Drive with an external acceleration instead of a target (e.g. body acceleration shaking a loose mount). */
		void StepForced(float ForceAccel, float FrequencyHz, float Zeta, float Dt)
		{
			if (Dt <= 0.f)
			{
				return;
			}
			const float Omega = 2.f * UE_PI * FrequencyHz;
			const int32 NumSteps = FMath::Clamp(FMath::CeilToInt(Dt / (1.f / 240.f)), 1, 64);
			const float H = Dt / static_cast<float>(NumSteps);
			for (int32 i = 0; i < NumSteps; ++i)
			{
				const float A = ForceAccel - Omega * Omega * X - 2.f * Zeta * Omega * V;
				V += A * H;
				X += V * H;
			}
		}
	};

	/** First-order low-pass, exact for any Dt. */
	inline float LowPassAlpha(float Dt, float TimeConstant)
	{
		return TimeConstant <= KINDA_SMALL_NUMBER ? 1.f : 1.f - FMath::Exp(-Dt / TimeConstant);
	}

	/** Piecewise-linear lookup over (x, y) pairs sorted by x. Clamps outside the range. */
	template <int32 N>
	inline float Lookup(const float (&Xs)[N], const float (&Ys)[N], float X)
	{
		if (X <= Xs[0])
		{
			return Ys[0];
		}
		for (int32 i = 1; i < N; ++i)
		{
			if (X <= Xs[i])
			{
				const float T = (X - Xs[i - 1]) / (Xs[i] - Xs[i - 1]);
				return FMath::Lerp(Ys[i - 1], Ys[i], T);
			}
		}
		return Ys[N - 1];
	}

	inline float WrapDeg(float Angle) { return FRotator::NormalizeAxis(Angle); }

	/**
	 * Angular follower with a rate limit and an acceleration limit. This is how a torso actually follows a head:
	 * it accelerates, cruises, and decelerates onto the target instead of snapping.
	 */
	struct FAngularFollower
	{
		float Rate = 0.f; // deg/s

		void Reset() { Rate = 0.f; }

		/** Returns the angle delta to apply this step. Error is target - current (deg). */
		float Step(float Error, float Gain, float MaxRate, float MaxAccel, float Dt)
		{
			const float DesiredRate = FMath::Clamp(Error * Gain, -MaxRate, MaxRate);
			const float MaxDelta = MaxAccel * Dt;
			Rate += FMath::Clamp(DesiredRate - Rate, -MaxDelta, MaxDelta);
			float Delta = Rate * Dt;
			// Never step past the target.
			if ((Error > 0.f && Delta > Error) || (Error < 0.f && Delta < Error))
			{
				Delta = Error;
				Rate = 0.f;
			}
			return Delta;
		}
	};
}
