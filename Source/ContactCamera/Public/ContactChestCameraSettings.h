// CONTACT - ContactCamera

#pragma once

#include "CoreMinimal.h"
#include "ContactChestCameraSettings.generated.h"

/**
 * Configuration of the chest-mounted action camera. Defaults preserve the intended recording experience;
 * the intensity/stabilization knobs exist for comfort (spec section 032) and are never allowed to reach "perfectly stable".
 */
USTRUCT(BlueprintType)
struct CONTACTCAMERA_API FContactChestCameraSettings
{
	GENERATED_BODY()

	// ---- Mount (spec 3.1) ----
	/** Mount offset from the sternum anchor, in the chest frame (X forward, Y right, Z up), cm. Far enough forward to clear the chest mesh, close enough that the rifle and both hands stay in front of the lens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount") FVector MountOffsetCm = FVector(24.f, 3.f, 3.f);
	/** Pitch of the camera relative to the chest surface (deg, positive tilts the lens up). Chest straps are commonly tilted slightly up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount", meta = (ClampMin = "-30", ClampMax = "30")) float MountPitchDeg = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount", meta = (ClampMin = "-15", ClampMax = "15")) float MountYawDeg = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount", meta = (ClampMin = "-15", ClampMax = "15")) float MountRollDeg = 0.f;

	// ---- Optics (full lens model is Phase 3) ----
	/** Horizontal field of view in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Optics", meta = (ClampMin = "60", ClampMax = "140")) float FieldOfViewDeg = 114.f;

	// ---- Physical motion ----
	/** Comfort scale on all gait/impact/breathing motion. 1 = simulated physics. Does not scale stance or aim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion", meta = (ClampMin = "0", ClampMax = "1.5")) float MotionIntensity = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion", meta = (ClampMin = "0", ClampMax = "2")) float BreathingScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion", meta = (ClampMin = "0", ClampMax = "2")) float MicroVibrationScale = 1.f;
	/** Loose-strap compliance of the mount: how much body acceleration shakes the camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion", meta = (ClampMin = "0", ClampMax = "2")) float MountCompliance = 1.f;

	// ---- Stabilization (spec 3.8) ----
	/** Fraction of high-frequency rotation removed. Hard-capped at MaxStabilizationStrength: stabilization never removes all motion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stabilization", meta = (ClampMin = "0", ClampMax = "1")) float StabilizationStrength = 0.35f;
	/** Largest rotation correction stabilization may apply (deg per axis). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stabilization", meta = (ClampMin = "0", ClampMax = "10")) float StabilizationMaxCorrectionDeg = 2.5f;
	/** Time constant of the stabilization reference (seconds). Longer = steadier, but more lag on real turns. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stabilization", meta = (ClampMin = "0.02", ClampMax = "1")) float StabilizationTimeConstant = 0.10f;

	/** 0 = random seed per spawn. Non-zero gives repeatable footage (tests, replays). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") int32 RandomSeed = 0;

	/** Hard ceiling on stabilization (never "perfect"). */
	static constexpr float MaxStabilizationStrength = 0.85f;
};
