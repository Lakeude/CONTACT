// CONTACT - ContactCamera: applies FContactRecordingSettings to a camera.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/Scene.h"
#include "ContactRecordingSettings.h"
#include "ContactFootageLook.h"
#include "ContactRecordingComponent.generated.h"

class UCameraComponent;
class UMaterialInstanceDynamic;
class FContactLightMeter;

/** Post-process material produced by Tools/Editor/CreateRecordingMaterial.py. */
namespace ContactRecordingAssets
{
	inline constexpr const TCHAR* PostMaterial = TEXT("/Game/Camera/M_ContactRecordingPost.M_ContactRecordingPost");
}

UCLASS(ClassGroup = "Contact", meta = (BlueprintSpawnableComponent))
class CONTACTCAMERA_API UContactRecordingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UContactRecordingComponent();

	/** Camera whose post-process settings are driven. */
	void SetTargetCamera(UCameraComponent* InCamera);
	void SetSettings(const FContactRecordingSettings& InSettings);
	const FContactRecordingSettings& GetSettings() const { return Settings; }

	/** Engine post-process settings (exposure, shutter, bloom, colour) plus the pipeline material. */
	void Apply();

	/**
	 * How much "recorded footage" the live picture carries: 0 = clean, 1 = natural (faint sensor grain only; default),
	 * 2 = footage (a cheap body-worn camera: see FContactFootageSettings). Driven by the console variable
	 * contact.CameraLook, which the Settings menu sets.
	 */
	static FContactRecordingSettings WithLook(const FContactRecordingSettings& Base, int32 Look);
	static int32 CurrentLook();

	/** Pure mapping used by Apply() so it can be tested without a renderer. */
	static void BuildEnginePostProcess(const FContactRecordingSettings& In, FPostProcessSettings& Out);

	/** Looking through a sight: the picture narrows (zoom) and the wide-angle barrel distortion relaxes. 0 = normal, 1 = fully sighted. */
	void SetAimBlend(float Alpha);
	float GetAimBlend() const { return AimBlend; }
	static constexpr float AimFovDeg = 64.f;
	static constexpr float AimDistortionScale = 0.25f;
	float GetCurrentFovDeg() const;

	bool HasPipelineMaterial() const { return PipelineMID != nullptr; }
	UMaterialInstanceDynamic* GetPipelineMaterial() const { return PipelineMID; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	FContactRecordingSettings Settings;   // the camera's own settings (what the spec describes)
	FContactRecordingSettings Effective;  // Settings after the look preset
	int32 AppliedLook = -1;
	UPROPERTY(Transient) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PipelineMID;
	float SeedCounter = 0.f;
	float AimBlend = 0.f;
	bool bMaterialAdded = false;

	/** The parts of the footage look that change every frame. Runs only while this camera is the one being looked through. */
	void TickFootage(float DeltaTime);
	void StopFootage();
	bool IsBeingViewed() const;
	TSharedPtr<FContactLightMeter, ESPMode::ThreadSafe> LightMeter;
	ContactFootage::FExposure FootageExposure;
	ContactFootage::FRollingShutter FootageShutter;
	ContactFootage::FWhiteBalance FootageWhite;
	float FootageClock = 0.f;
	int32 FootageFrame = -1;
	float FootageLogAt = 0.f;
};
