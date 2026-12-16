// CONTACT - ContactSystems: rain and snow that you can see.
//
// A fixed pool of thin instances (streaks for rain, flakes for snow) is scattered once in a box around the camera. Nothing is moved on
// the CPU after that: the material (M_ContactPrecip, built by Tools/Editor/BuildArt.py) lets each instance fall, drift with the wind and
// wrap around the camera, and the component only follows the camera and feeds the material the intensity, fall speed and wind.
// Density follows the weather model's precipitation rate, the wind leans the streaks, and snow replaces rain below about 1.5 C.
// Not implemented: splashes where drops land, rain running down the lens, snow piling up on the ground.

#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
struct FContactEnvironment;
#include "ContactPrecipitation.generated.h"

class UMaterialInstanceDynamic;

namespace ContactPrecip
{
	/** What falls for a given environment. */
	enum class EKind : uint8 { None, Rain, Snow };
	/** 0..1 how dense the fall is (0 = dry). */
	CONTACTSYSTEMS_API float IntensityFor(const FContactEnvironment& Env);
	CONTACTSYSTEMS_API EKind KindFor(const FContactEnvironment& Env);
	/** Fall speed in cm/s: rain about 9 m/s, snow about 1.2 m/s. */
	CONTACTSYSTEMS_API float FallSpeedCmS(EKind Kind);
	/** Horizontal drift in cm/s (rain is pushed by the wind more than it looks; snow follows it closely). */
	CONTACTSYSTEMS_API FVector DriftCmS(EKind Kind, const FContactEnvironment& Env);
}

UCLASS(ClassGroup = "Contact")
class CONTACTSYSTEMS_API UContactPrecipitationComponent : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	UContactPrecipitationComponent();

	/** Build the instance pool for rain or snow. */
	void Build(ContactPrecip::EKind InKind);
	/** Follow the camera and push the weather into the material. */
	void Update(const FVector& CameraLocation, const FContactEnvironment& Env);

	ContactPrecip::EKind GetKind() const { return Kind; }
	float GetIntensity() const { return Intensity; }
	/** The box the instances live in (half extent, cm). */
	static constexpr float kHalfBoxCm = 1200.f;

private:
	ContactPrecip::EKind Kind = ContactPrecip::EKind::None;
	float Intensity = 0.f;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Material;
};
