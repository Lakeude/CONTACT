// CONTACT - ContactCamera

#include "ContactRecordingComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/Scene.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "HAL/IConsoleManager.h"

UContactRecordingComponent::UContactRecordingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

static TAutoConsoleVariable<int32> CVarCameraLook(
	TEXT("contact.CameraLook"), 0,
	TEXT("Chest-camera picture: 0 = clean (default), 1 = natural (very faint grain), 2 = footage (full sensor noise + codec blocks/banding)."), ECVF_Default);

int32 UContactRecordingComponent::CurrentLook()
{
	return FMath::Clamp(CVarCameraLook.GetValueOnAnyThread(), 0, 2);
}

FContactRecordingSettings UContactRecordingComponent::WithLook(const FContactRecordingSettings& Base, int32 Look)
{
	FContactRecordingSettings Out = Base;
	if (Look >= 2) { return Out; }
	// Live view is not an encoded stream: no macroblocks, no banding, full-resolution chroma.
	Out.Codec.BlockStrength = 0.f;
	Out.Codec.Quantize = 0.f;
	Out.Codec.ChromaSubsample = 0.f;
	Out.Lens.Sharpen = FMath::Min(Base.Lens.Sharpen, Look <= 0 ? 0.02f : 0.08f);
	Out.Lens.Vignette = FMath::Min(Base.Lens.Vignette, Look <= 0 ? 0.06f : 0.16f);
	Out.Lens.ChromaticAberrationPx = FMath::Min(Base.Lens.ChromaticAberrationPx, Look <= 0 ? 0.15f : 0.5f);
	Out.Lens.BarrelDistortion = FMath::Min(Base.Lens.BarrelDistortion, Look <= 0 ? 0.04f : 0.12f);
	Out.Sensor.NoiseAmount = Look <= 0 ? 0.f : FMath::Min(Base.Sensor.NoiseAmount, 0.04f);
	return Out;
}

void UContactRecordingComponent::SetTargetCamera(UCameraComponent* InCamera)
{
	Camera = InCamera;
}

void UContactRecordingComponent::SetSettings(const FContactRecordingSettings& InSettings)
{
	Settings = InSettings;
	Apply();
}

void UContactRecordingComponent::BuildEnginePostProcess(const FContactRecordingSettings& In, FPostProcessSettings& Out)
{
	// ---- exposure ----
	Out.bOverride_AutoExposureMethod = true;
	Out.bOverride_AutoExposureBias = true;
	Out.bOverride_AutoExposureMinBrightness = true;
	Out.bOverride_AutoExposureMaxBrightness = true;
	Out.bOverride_AutoExposureSpeedUp = true;
	Out.bOverride_AutoExposureSpeedDown = true;
	if (In.Exposure.bAuto)
	{
		Out.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
		Out.AutoExposureMinBrightness = In.Exposure.MinBrightness;
		Out.AutoExposureMaxBrightness = In.Exposure.MaxBrightness;
		Out.AutoExposureSpeedUp = In.Exposure.SpeedUp;
		Out.AutoExposureSpeedDown = In.Exposure.SpeedDown;
		Out.AutoExposureBias = In.Exposure.CompensationEV;
	}
	else
	{
		Out.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		Out.AutoExposureBias = In.Exposure.ManualEV100;
	}

	// ---- shutter: blur amount equals the fraction of the frame time the shutter is open ----
	Out.bOverride_MotionBlurAmount = true;
	Out.bOverride_MotionBlurMax = true;
	Out.bOverride_MotionBlurPerObjectSize = true;
	Out.MotionBlurAmount = FMath::Clamp(In.Shutter.ShutterAngleDeg / 360.f, 0.f, 1.f);
	Out.MotionBlurMax = In.Shutter.MaxBlurPercent;
	Out.MotionBlurPerObjectSize = 0.f;

	// ---- ISP look ----
	Out.bOverride_ColorSaturation = true;
	Out.bOverride_ColorContrast = true;
	Out.ColorSaturation = FVector4(In.Sensor.ColorSaturation, In.Sensor.ColorSaturation, In.Sensor.ColorSaturation, 1.0);
	Out.ColorContrast = FVector4(In.Sensor.Contrast, In.Sensor.Contrast, In.Sensor.Contrast, 1.0);

	// The engine's own grain/fringe/vignette are replaced by the pipeline material so that noise depends on exposure and is per-frame.
	Out.bOverride_FilmGrainIntensity = true;
	Out.FilmGrainIntensity = 0.f;
	Out.bOverride_SceneFringeIntensity = true;
	Out.SceneFringeIntensity = 0.f;
	Out.bOverride_VignetteIntensity = true;
	Out.VignetteIntensity = 0.f;
	Out.bOverride_BloomIntensity = true;
	Out.BloomIntensity = 0.55f;
	Out.bOverride_LensFlareIntensity = true;
	Out.LensFlareIntensity = 0.f;
	// ---- picture quality of the render itself (before the lens/sensor/codec pipeline degrades it on purpose) ----
	// A filmic response with a softer toe and shoulder, so sunlit grass and white walls roll off instead of clipping and shadows keep their depth.
	Out.bOverride_FilmSlope = true;     Out.FilmSlope = 0.90f;
	Out.bOverride_FilmToe = true;       Out.FilmToe = 0.52f;
	Out.bOverride_FilmShoulder = true;  Out.FilmShoulder = 0.30f;
	Out.bOverride_FilmBlackClip = true; Out.FilmBlackClip = 0.f;
	Out.bOverride_FilmWhiteClip = true; Out.FilmWhiteClip = 0.04f;
	// Lumen: full-quality scene lighting and final gather, and a contact-shadow-scale AO on top for the creases the probes miss.
	Out.bOverride_LumenSceneLightingQuality = true; Out.LumenSceneLightingQuality = 2.f;
	Out.bOverride_LumenFinalGatherQuality = true;   Out.LumenFinalGatherQuality = 2.f;
	Out.bOverride_LumenSceneDetail = true;          Out.LumenSceneDetail = 1.5f;
	Out.bOverride_AmbientOcclusionIntensity = true; Out.AmbientOcclusionIntensity = 0.45f;
	Out.bOverride_AmbientOcclusionRadius = true;    Out.AmbientOcclusionRadius = 90.f;
	Out.bOverride_AmbientOcclusionQuality = true;   Out.AmbientOcclusionQuality = 100.f;
	// A sensor-like highlight bloom rather than a glow.
	Out.bOverride_BloomMethod = true;               Out.BloomMethod = EBloomMethod::BM_SOG;
	Out.bOverride_BloomThreshold = true;            Out.BloomThreshold = 1.2f;
	// Fixed-focus wide lens: everything is sharp.
	Out.bOverride_DepthOfFieldFstop = true;
	Out.DepthOfFieldFstop = 32.f;
}

void UContactRecordingComponent::Apply()
{
	if (!Camera)
	{
		return;
	}
	Camera->SetFieldOfView(GetCurrentFovDeg());
	if (!Settings.bEnabled)
	{
		if (PipelineMID && bMaterialAdded)
		{
			Camera->PostProcessSettings.WeightedBlendables.Array.RemoveAll([this](const FWeightedBlendable& B) { return B.Object == PipelineMID; });
			bMaterialAdded = false;
		}
		return;
	}
	AppliedLook = CurrentLook();
	Effective = WithLook(Settings, AppliedLook);
	BuildEnginePostProcess(Effective, Camera->PostProcessSettings);
	Camera->PostProcessBlendWeight = 1.f;

	if (!PipelineMID)
	{
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, ContactRecordingAssets::PostMaterial))
		{
			PipelineMID = UMaterialInstanceDynamic::Create(Base, this);
		}
	}
	if (PipelineMID)
	{
		PipelineMID->SetScalarParameterValue(TEXT("Distortion"), Effective.Lens.BarrelDistortion * FMath::Lerp(1.f, AimDistortionScale, AimBlend));
		PipelineMID->SetScalarParameterValue(TEXT("ChromaShift"), Effective.Lens.ChromaticAberrationPx);
		PipelineMID->SetScalarParameterValue(TEXT("Vignette"), Effective.Lens.Vignette);
		PipelineMID->SetScalarParameterValue(TEXT("Sharpen"), Effective.Lens.Sharpen);
		PipelineMID->SetScalarParameterValue(TEXT("SensorNoise"), Effective.Sensor.NoiseAmount);
		PipelineMID->SetScalarParameterValue(TEXT("BlockStrength"), Effective.Codec.BlockStrength);
		PipelineMID->SetScalarParameterValue(TEXT("Quantize"), Effective.Codec.Quantize);
		PipelineMID->SetScalarParameterValue(TEXT("ChromaSub"), Effective.Codec.ChromaSubsample);
		PipelineMID->SetScalarParameterValue(TEXT("FaceBlur"), Effective.Privacy.bBlurFaces ? 1.f : 0.f);
		PipelineMID->SetScalarParameterValue(TEXT("FaceRadius"), Effective.Privacy.BlurRadiusPx);
		if (!bMaterialAdded)
		{
			Camera->PostProcessSettings.AddBlendable(PipelineMID, 1.f);
			bMaterialAdded = true;
		}
	}
}

float UContactRecordingComponent::GetCurrentFovDeg() const
{
	return FMath::Lerp(Settings.Lens.FieldOfViewDeg, FMath::Min(AimFovDeg, Settings.Lens.FieldOfViewDeg), AimBlend);
}

void UContactRecordingComponent::SetAimBlend(float Alpha)
{
	Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
	if (FMath::IsNearlyEqual(Alpha, AimBlend, 0.002f)) { return; }
	AimBlend = Alpha;
	if (Camera) { Camera->SetFieldOfView(GetCurrentFovDeg()); }
	if (PipelineMID && Settings.bEnabled) { PipelineMID->SetScalarParameterValue(TEXT("Distortion"), Effective.Lens.BarrelDistortion * FMath::Lerp(1.f, AimDistortionScale, AimBlend)); }
}

void UContactRecordingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (PipelineMID && Settings.bEnabled)
	{
		if (CurrentLook() != AppliedLook) { Apply(); }
		// A new noise pattern every frame.
		SeedCounter = FMath::Fmod(SeedCounter + 1.f, 997.f);
		PipelineMID->SetScalarParameterValue(TEXT("Seed"), SeedCounter);
	}
}
