// CONTACT - ContactCore

#pragma once

#include "CoreMinimal.h"
#include "ContactTypes.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ContactSurface.generated.h"

/**
 * How a surface changes locomotion, footfall character and the recorded camera motion.
 * Values are authored estimates (documented in Docs/STATUS.md), not measured data.
 */
USTRUCT(BlueprintType)
struct CONTACTCORE_API FContactSurfaceProfile
{
	GENERATED_BODY()

	/** Multiplier on maximum locomotion speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SpeedScale = 1.f;
	/** Multiplier on step length (shorter steps on soft ground -> higher cadence for a given speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StepLengthScale = 1.f;
	/** Multiplier on vertical/lateral body oscillation (high-lift gait in mud/snow). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BobScale = 1.f;
	/** Multiplier on heel-strike impact transmitted to the torso (soft ground absorbs). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ImpactScale = 1.f;
	/** Multiplier on high-frequency vibration (gravel, stone). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float VibrationScale = 1.f;
	/** Relative standard deviation of step timing/amplitude. Uneven ground = less regular steps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StepIrregularity = 0.03f;
	/** How far the body sinks into the surface (cm). Lowers the camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SinkDepthCm = 0.f;
	/** Metabolic cost multiplier for travelling over this surface (Pandolf terrain factor style). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EnergyCostScale = 1.f;
};

class AActor;

namespace ContactSurface
{
	/**
	 * Some ground is not one surface per physics body (a terrain tile is hundreds of metres across and mixes grass, soil and rock). A module that
	 * knows better registers a refiner: given the actor that was hit, the point and its normal, it returns the surface exactly there.
	 */
	using FRefiner = TFunction<bool(const AActor* HitActor, const FVector& Location, const FVector& Normal, EContactSurface& InOutSurface)>;
	CONTACTCORE_API void SetRefiner(FRefiner Fn);
	/** The surface at a hit: the physical material's surface, unless the registered refiner has a more precise answer. */
	CONTACTCORE_API EContactSurface Refine(const AActor* HitActor, const FVector& Location, const FVector& Normal, EContactSurface Current);

	CONTACTCORE_API FContactSurfaceProfile GetProfile(EContactSurface Surface);
	CONTACTCORE_API EContactSurface FromPhysicalSurface(EPhysicalSurface PhysicalSurface);
	CONTACTCORE_API EPhysicalSurface ToPhysicalSurface(EContactSurface Surface);
	CONTACTCORE_API const TCHAR* ToString(EContactSurface Surface);
}
