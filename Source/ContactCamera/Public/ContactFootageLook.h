// CONTACT - ContactCamera: the moving parts of the "Footage" look (exposure, rolling shutter, white balance, grain gain, codec load).
// Plain state machines without a renderer, so they can be tested. UContactRecordingComponent feeds them and applies the results.

#pragma once

#include "CoreMinimal.h"
#include "ContactRecordingSettings.h"

namespace ContactFootage
{
	/** Auto exposure that lags, overshoots and settles. Works in EV100 (higher = brighter scene = darker picture). */
	class CONTACTCAMERA_API FExposure
	{
	public:
		void Reset();
		/** One frame. MeteredEV is what the scene measures now; the result is the exposure the camera actually uses. */
		float Step(float MeteredEV, float DeltaSeconds, const FContactFootageSettings& S, float MinEV, float MaxEV);
		bool IsStarted() const { return bStarted; }
		float GetEV() const { return EV; }

	private:
		TArray<FVector2f> History;   // (time, metered EV), oldest first
		float Clock = 0.f;
		float EV = 0.f;
		float Rate = 0.f;
		float Target = 0.f;
		bool bOpening = false;       // adjusting toward the dark; kept while overshooting so the way back is as slow as the way there
		bool bStarted = false;
	};

	/** Row-by-row skew from turning while the sensor is read out. Offsets are fractions of the picture width / height. */
	class CONTACTCAMERA_API FRollingShutter
	{
	public:
		void Reset();
		void Step(const FQuat& CameraRotation, float DeltaSeconds, float HorizontalFovDeg, float Aspect, const FContactFootageSettings& S);
		/** Row: -0.5 = top, 0 = middle, 0.5 = bottom. The middle row never moves, so the point of aim is not shifted. The shader does the same sum. */
		FVector2f OffsetAt(float Row, const FContactFootageSettings& S) const;
		/** 0 = still, 1 = turning fast. */
		float GetMotion() const { return Motion; }

		FVector2f Linear = FVector2f::ZeroVector;
		FVector2f Quadratic = FVector2f::ZeroVector;

	private:
		FQuat Previous = FQuat::Identity;
		FVector2f TurnRate = FVector2f::ZeroVector;   // rad/s: yaw right, pitch up
		float Motion = 0.f;
		bool bHasPrevious = false;
	};

	/** Slightly wrong white balance that drifts, and is more wrong for a while after the light changes. */
	class CONTACTCAMERA_API FWhiteBalance
	{
	public:
		void Reset();
		void Step(float MeteredEV, float DeltaSeconds, const FContactFootageSettings& S);
		float TemperatureK = 6500.f;
		float Tint = 0.f;

	private:
		float Clock = 0.f;
		float SettledEV = 0.f;
		bool bStarted = false;
	};

	/** 0 in bright light, 1 in the dark. */
	CONTACTCAMERA_API float GrainGain(float MeteredEV, const FContactFootageSettings& S);

	/** 1 = still and just after a key frame; higher = the encoder is short of bits. */
	CONTACTCAMERA_API float CodecLoad(float TimeSeconds, float Motion, const FContactFootageSettings& S);
}