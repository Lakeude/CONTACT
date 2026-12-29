// CONTACT - ContactCamera

#include "ContactRecordingComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/Scene.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogContactFootage, Log, All);

/** Reads back how bright the scene meters (the engine already measures it for auto exposure). A few frames late, like the GPU. */
class FContactLightMeter : public FWorldSceneViewExtension
{
public:
	FContactLightMeter(const FAutoRegister& AutoReg, UWorld* InWorld) : FWorldSceneViewExtension(AutoReg, InWorld) {}
	virtual void PostRenderView_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView) override
	{
		if (InView.State && InView.bIsGameView && !InView.bIsSceneCapture) { Luminance.store(InView.State->GetLastAverageSceneLuminance()); }
	}
	/** False until the first reading has arrived. */
	bool GetEV100(float& OutEV) const
	{
		const float L = Luminance.load();
		if (!(L > 0.f) || !FMath::IsFinite(L)) { return false; }
		static const IConsoleVariable* Lens = IConsoleManager::Get().FindConsoleVariable(TEXT("r.EyeAdaptation.LensAttenuation"));
		const float LuminanceMax = 0.78f / FMath::Max(Lens ? Lens->GetFloat() : 0.78f, 0.01f);
		OutEV = FMath::Log2(L / 0.18f / LuminanceMax);
		return true;
	}

private:
	std::atomic<float> Luminance{ 0.f };
};

UContactRecordingComponent::UContactRecordingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

static TAutoConsoleVariable<int32> CVarCameraLook(
	TEXT("contact.CameraLook"), 1,
	TEXT("Chest-camera picture: 0 = clean, 1 = natural bodycam (lens + faint grain, default), 2 = footage (cheap body-worn camera)."), ECVF_Default);

static TAutoConsoleVariable<int32> CVarFootageLog(
	TEXT("contact.FootageLog"), 0,
	TEXT("1 = log the footage look's metered brightness, exposure, grain and white balance twice a second."), ECVF_Default);

// Lowest EV100 the auto exposure may reach at night. Higher values keep night darker.
static TAutoConsoleVariable<float> CVarNightExposureFloor(
	TEXT("contact.NightExposureFloor"), -2.0f,
	TEXT("EV100 floor for the chest camera's auto exposure at full night."), ECVF_Default);
static float NightExposureFloorEV() { return CVarNightExposureFloor.GetValueOnAnyThread(); }
static float CurrentNightAmount()
{
	static const IConsoleVariable* NightVar = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.NightAmount"));
	return NightVar ? FMath::Clamp(NightVar->GetFloat(), 0.f, 1.f) : 0.f;
}
static float AppliedNight = -1.f;

int32 UContactRecordingComponent::CurrentLook()
{
	// Development captures can force a look without touching the player's saved choice.
	static const int32 Forced = []() { int32 V = -1; FParse::Value(FCommandLine::Get(), TEXT("-ContactLook="), V); return V; }();
	return FMath::Clamp(Forced >= 0 ? Forced : CVarCameraLook.GetValueOnAnyThread(), 0, 2);
}

FContactRecordingSettings UContactRecordingComponent::WithLook(const FContactRecordingSettings& Base, int32 Look)
{
	FContactRecordingSettings Out = Base;
	Out.Footage.bActive = Look >= 2;
	if (Look >= 2)
	{
		// A cheap body-worn camera: soft, noisy, flat and over-compressed. The rest of the look is in FContactFootageSettings.
		Out.Lens.ChromaticAberrationPx = 1.6f;
		Out.Lens.Vignette = 0.28f;
		Out.Lens.Sharpen = 0.f;
		Out.Sensor.NoiseAmount = 0.75f;
		Out.Sensor.ColorSaturation = 0.66f;
		Out.Sensor.Contrast = 0.98f;
		Out.Exposure.CompensationEV = 0.5f;
		Out.Shutter.ShutterAngleDeg = 110.f;
		Out.Shutter.MaxBlurPercent = 2.5f;
		Out.Codec.BlockStrength = 0.38f;
		Out.Codec.Quantize = 0.12f;
		Out.Codec.ChromaSubsample = 1.f;
		return Out;
	}
	// Live view is not an encoded stream: no macroblocks, no banding, full-resolution chroma.
	Out.Codec.BlockStrength = 0.f;
	Out.Codec.Quantize = 0.f;
	Out.Codec.ChromaSubsample = 0.f;
	Out.Lens.Sharpen = FMath::Min(Base.Lens.Sharpen, Look <= 0 ? 0.02f : 0.10f);
	Out.Sensor.NoiseAmount = Look <= 0 ? 0.f : FMath::Min(Base.Sensor.NoiseAmount, 0.06f);
	if (Look <= 0)
	{
		// Clean: keep a touch of lens character so the chest cam still reads as a wide body-worn optic.
		Out.Lens.Vignette = FMath::Min(Base.Lens.Vignette, 0.10f);
		Out.Lens.ChromaticAberrationPx = FMath::Min(Base.Lens.ChromaticAberrationPx, 0.25f);
		Out.Lens.BarrelDistortion = FMath::Min(Base.Lens.BarrelDistortion, 0.08f);
	}
	// Natural keeps the authored lens (fisheye, vignette, fringe) — that is the bodycam look.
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
	Out.bOverride_AutoExposureLowPercent = true;
	Out.bOverride_AutoExposureHighPercent = true;
	Out.bOverride_HistogramLogMin = true;
	Out.bOverride_HistogramLogMax = true;
	if (In.Exposure.bAuto)
	{
		Out.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
		Out.AutoExposureMinBrightness = In.Exposure.MinBrightness;
		Out.AutoExposureMaxBrightness = In.Exposure.MaxBrightness;
		Out.AutoExposureSpeedUp = In.Exposure.SpeedUp;
		Out.AutoExposureSpeedDown = In.Exposure.SpeedDown;
		// At night the sensor cannot open up without limit: the floor on the exposure rises so darkness stays dark,
		// while moonlight and lamps still show the shapes in the scene.
		const IConsoleVariable* NightVar = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.NightAmount"));
		const float Night = NightVar ? FMath::Clamp(NightVar->GetFloat(), 0.f, 1.f) : 0.f;
		Out.AutoExposureMinBrightness = FMath::Lerp(In.Exposure.MinBrightness, FMath::Max(In.Exposure.MinBrightness, NightExposureFloorEV()), Night);
		AppliedNight = Night;
		Out.AutoExposureBias = In.Exposure.CompensationEV - 0.35f * Night;
		Out.AutoExposureLowPercent = 50.f;
		Out.AutoExposureHighPercent = 90.f;
		Out.HistogramLogMin = -8.f;
		Out.HistogramLogMax = 6.f;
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
	// Highlights bloom softly, as light scatters inside a small lens, without glowing halos around bright areas.
	Out.bOverride_BloomIntensity = true;
	Out.BloomIntensity = 0.45f;
	Out.bOverride_LensFlareIntensity = true;
	Out.LensFlareIntensity = 0.35f;
	Out.bOverride_LensFlareTint = true;
	Out.LensFlareTint = FLinearColor(1.0f, 0.93f, 0.84f, 1.0f);
	Out.bOverride_LensFlareBokehSize = true;
	Out.LensFlareBokehSize = 5.0f;
	Out.bOverride_LensFlareThreshold = true;
	Out.LensFlareThreshold = 1.4f;
	Out.bOverride_LensFlareTints = true;
	Out.LensFlareTints[0] = FLinearColor(0.95f, 0.55f, 0.25f, 1.0f);
	Out.LensFlareTints[1] = FLinearColor(0.30f, 0.72f, 1.00f, 1.0f);
	Out.LensFlareTints[2] = FLinearColor(0.88f, 0.45f, 0.85f, 1.0f);
	Out.LensFlareTints[3] = FLinearColor(0.35f, 0.90f, 0.65f, 1.0f);
	Out.LensFlareTints[4] = FLinearColor(1.00f, 0.82f, 0.40f, 1.0f);
	Out.LensFlareTints[5] = FLinearColor(0.32f, 0.58f, 1.00f, 1.0f);
	Out.LensFlareTints[6] = FLinearColor(0.96f, 0.48f, 0.36f, 1.0f);
	Out.LensFlareTints[7] = FLinearColor(0.55f, 0.88f, 0.98f, 1.0f);
	// Neutral white balance: colours come from the lights and materials in the scene, as a camera records them.
	Out.bOverride_ColorGamma = true;
	Out.ColorGamma = FVector4(1.0f, 1.0f, 1.0f, 1.0);
	Out.bOverride_ColorGain = true;
	Out.ColorGain = FVector4(1.0f, 1.0f, 1.0f, 1.0);
	Out.bOverride_WhiteTemp = true;
	Out.WhiteTemp = 6500.f;
	// Local exposure keeps detail in bright windows and shaded corners without flattening the whole picture.
	Out.bOverride_LocalExposureHighlightContrastScale = true;
	Out.LocalExposureHighlightContrastScale = 0.75f;
	Out.bOverride_LocalExposureShadowContrastScale = true;
	Out.LocalExposureShadowContrastScale = 0.85f;
	// ---- picture quality of the render itself (before the lens/sensor/codec pipeline degrades it on purpose) ----
	// A filmic response with a softer toe and shoulder, so sunlit grass and white walls roll off instead of clipping and shadows keep their depth.
	Out.bOverride_FilmSlope = true;     Out.FilmSlope = 0.88f;
	Out.bOverride_FilmToe = true;       Out.FilmToe = 0.50f;
	Out.bOverride_FilmShoulder = true;  Out.FilmShoulder = 0.26f;
	Out.bOverride_FilmBlackClip = true; Out.FilmBlackClip = 0.f;
	Out.bOverride_FilmWhiteClip = true; Out.FilmWhiteClip = 0.04f;
	Out.bOverride_ToneCurveAmount = true; Out.ToneCurveAmount = 1.f;
	// Lumen: full-quality scene lighting and final gather, and a contact-shadow-scale AO on top for the creases the probes miss.
	Out.bOverride_LumenSceneLightingQuality = true; Out.LumenSceneLightingQuality = 2.f;
	Out.bOverride_LumenFinalGatherQuality = true;   Out.LumenFinalGatherQuality = 2.f;
	Out.bOverride_LumenSceneDetail = true;          Out.LumenSceneDetail = 1.5f;
	Out.bOverride_AmbientOcclusionIntensity = true; Out.AmbientOcclusionIntensity = 0.55f;
	Out.bOverride_AmbientOcclusionRadius = true;    Out.AmbientOcclusionRadius = 110.f;
	Out.bOverride_AmbientOcclusionQuality = true;   Out.AmbientOcclusionQuality = 100.f;
	// A sensor-like highlight bloom rather than a glow (blown whites like a cheap bodycam).
	Out.bOverride_BloomMethod = true;               Out.BloomMethod = EBloomMethod::BM_SOG;
	Out.bOverride_BloomThreshold = true;            Out.BloomThreshold = 1.2f;
	Out.bOverride_WhiteTint = In.Footage.bActive;
	Out.WhiteTint = 0.f;
	if (In.Footage.bActive)
	{
		// The whole scene is metered, not its bright parts, so windows seen from a dark room blow out.
		Out.AutoExposureLowPercent = 20.f;
		Out.AutoExposureHighPercent = 85.f;
		// One exposure for the whole picture: no local recovery of windows or shaded corners.
		Out.LocalExposureHighlightContrastScale = 1.f;
		Out.LocalExposureShadowContrastScale = 1.f;
		// A flat response with little of the filmic curve, and no decorative lens flares. Bright areas spill a little haze.
		Out.ToneCurveAmount = 0.75f;
		Out.FilmSlope = 0.80f;
		Out.LensFlareIntensity = 0.f;
		Out.BloomIntensity = 0.6f;
	}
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
		// Zero in the other looks, which makes every footage stage of the material do nothing.
		const FContactFootageSettings& F = Effective.Footage;
		PipelineMID->SetScalarParameterValue(TEXT("Footage"), F.bActive ? 1.f : 0.f);
		PipelineMID->SetScalarParameterValue(TEXT("EdgeSoftness"), F.bActive ? F.EdgeSoftness : 0.6f);
		PipelineMID->SetScalarParameterValue(TEXT("SoftFocus"), F.bActive ? F.SoftFocus : 0.f);
		PipelineMID->SetScalarParameterValue(TEXT("RollCrop"), F.bActive ? F.CropFraction : 0.f);
		PipelineMID->SetScalarParameterValue(TEXT("BlackPoint"), F.bActive ? F.BlackPoint : 0.f);
		PipelineMID->SetScalarParameterValue(TEXT("WhitePoint"), F.bActive ? F.WhitePoint : 1.f);
		if (!F.bActive) { StopFootage(); }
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
		if (CurrentLook() != AppliedLook || FMath::Abs(CurrentNightAmount() - AppliedNight) > 0.02f) { Apply(); }
		if (Effective.Footage.bActive)
		{
			TickFootage(DeltaTime);
			return;
		}
		// A new noise pattern every frame.
		SeedCounter = FMath::Fmod(SeedCounter + 1.f, 997.f);
		PipelineMID->SetScalarParameterValue(TEXT("Seed"), SeedCounter);
	}
}

bool UContactRecordingComponent::IsBeingViewed() const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC && PC->IsLocalController() && GetOwner() && PC->GetViewTarget() == GetOwner();
}

void UContactRecordingComponent::StopFootage()
{
	LightMeter.Reset();
	FootageExposure.Reset();
	FootageShutter.Reset();
	FootageWhite.Reset();
	if (PipelineMID)
	{
		for (const TCHAR* Name : { TEXT("RollX1"), TEXT("RollX2"), TEXT("RollY1"), TEXT("RollY2"), TEXT("GrainGain") }) { PipelineMID->SetScalarParameterValue(Name, 0.f); }
		PipelineMID->SetScalarParameterValue(TEXT("CodecLoad"), 1.f);
	}
}

void UContactRecordingComponent::TickFootage(float DeltaTime)
{
	if (!Camera || !IsBeingViewed())
	{
		if (LightMeter) { StopFootage(); Apply(); }   // Apply releases the pinned exposure
		return;
	}
	if (!LightMeter && GEngine) { LightMeter = FSceneViewExtensions::NewExtension<FContactLightMeter>(GetWorld()); }

	const FContactFootageSettings& F = Effective.Footage;
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	FootageClock = FMath::Fmod(FootageClock + DeltaTime, 3600.f);

	// The camera records 30 pictures a second: grain changes at that rate, not at the game's frame rate.
	const int32 Frame = FMath::FloorToInt(FootageClock * 30.f);
	if (Frame != FootageFrame)
	{
		FootageFrame = Frame;
		SeedCounter = FMath::Fmod(SeedCounter + 1.f, 997.f);
		PipelineMID->SetScalarParameterValue(TEXT("Seed"), SeedCounter);
	}

	FootageShutter.Step(Camera->GetComponentQuat(), DeltaTime, Camera->FieldOfView, 16.f / 9.f, F);
	PipelineMID->SetScalarParameterValue(TEXT("RollX1"), FootageShutter.Linear.X);
	PipelineMID->SetScalarParameterValue(TEXT("RollX2"), FootageShutter.Quadratic.X);
	PipelineMID->SetScalarParameterValue(TEXT("RollY1"), FootageShutter.Linear.Y);
	PipelineMID->SetScalarParameterValue(TEXT("RollY2"), FootageShutter.Quadratic.Y);
	PipelineMID->SetScalarParameterValue(TEXT("CodecLoad"), ContactFootage::CodecLoad(FootageClock, FootageShutter.GetMotion(), F));

	// Until the meter has a reading the engine's own auto exposure (set by Apply) stays in charge.
	float Metered = 0.f;
	if (!Effective.Exposure.bAuto || !LightMeter || !LightMeter->GetEV100(Metered)) { return; }
	const float Night = CurrentNightAmount();
	const float MinEV = FMath::Lerp(Effective.Exposure.MinBrightness, FMath::Max(Effective.Exposure.MinBrightness, NightExposureFloorEV()), Night);
	const float EV = FootageExposure.Step(Metered, DeltaTime, F, MinEV, Effective.Exposure.MaxBrightness);
	// Equal limits pin the engine to this value; it keeps metering.
	PP.AutoExposureMinBrightness = EV;
	PP.AutoExposureMaxBrightness = EV;

	const float Gain = ContactFootage::GrainGain(Metered, F);
	PipelineMID->SetScalarParameterValue(TEXT("GrainGain"), Gain);
	// In the dark the camera turns its gain up: shadows fill with noise instead of going to solid black.
	PipelineMID->SetScalarParameterValue(TEXT("BlackPoint"), FMath::Lerp(F.BlackPoint, F.DarkBlackPoint, Gain));
	PP.MotionBlurAmount = FMath::Lerp(Effective.Shutter.ShutterAngleDeg, F.DarkShutterAngleDeg, Gain) / 360.f;

	FootageWhite.Step(Metered, DeltaTime, F);
	// In steps, so the colour table is not rebuilt for changes nobody can see.
	PP.WhiteTemp = FMath::GridSnap(FootageWhite.TemperatureK, 10.f);
	PP.WhiteTint = FMath::GridSnap(FootageWhite.Tint, 0.002f);

	if (CVarFootageLog.GetValueOnGameThread() > 0 && FMath::Abs(FootageClock - FootageLogAt) >= 0.5f)
	{
		FootageLogAt = FootageClock;
		UE_LOG(LogContactFootage, Log, TEXT("metered %.2f EV, exposure %.2f EV, grain %.2f, white %.0f K %.3f, skew %.4f %.4f, night %.2f"), Metered, EV, Gain, PP.WhiteTemp, PP.WhiteTint, FootageShutter.Linear.X, FootageShutter.Linear.Y, Night);
	}
}