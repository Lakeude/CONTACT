// CONTACT - ContactCamera: what the simulated chest camera does to the image.
//
// A real action camera is a chain: lens -> sensor -> exposure/ISP -> encoder. Each stage below maps to engine post-process
// settings and/or to the M_ContactRecordingPost material (see Tools/Editor/CreateRecordingMaterial.py).
// Defaults describe a generic action camera; they are authored estimates, not measurements of a specific model.

#pragma once

#include "CoreMinimal.h"

struct FContactLensSettings
{
	float FieldOfViewDeg = 112.f;        // horizontal, after distortion — wide chest-cam
	float BarrelDistortion = 0.28f;      // 0 = rectilinear, larger = more fisheye (bodycam)
	float ChromaticAberrationPx = 1.15f; // red/blue radial shift at the frame edge
	float Vignette = 0.38f;
	float Sharpen = 0.14f;               // in-camera sharpening (footage look; clean clamps it down)
};

struct FContactSensorSettings
{
	float NoiseAmount = 0.55f;           // 1 = typical small-sensor noise; scales with darkness
	float ColorSaturation = 0.92f;       // slightly desaturated documentary ISP
	float Contrast = 1.12f;
};

struct FContactExposureSettings
{
	bool bAuto = true;
	float MinBrightness = -4.5f;         // auto-exposure EV100 floor (ExtendDefaultLuminanceRange=True); low enough to show moonlight at night, high enough that night stays darker than day
	float MaxBrightness = 4.5f;          // auto-exposure EV100 ceiling
	float SpeedUp = 2.6f;                // stops down crisply when stepping into bright sunlight
	float SpeedDown = 1.15f;             // opens up smoothly when stepping into dark interiors
	float CompensationEV = 0.25f;
	float ManualEV100 = 11.0f;           // used when !bAuto
};

struct FContactShutterSettings
{
	float FramesPerSecond = 60.f;
	float ShutterAngleDeg = 180.f;       // exposure time = angle/360 / fps
	float MaxBlurPercent = 5.f;
};

struct FContactCodecSettings
{
	float BlockStrength = 0.10f;         // how strongly flat / fast regions collapse into 8x8 blocks
	float Quantize = 0.05f;              // 0 = clean, 1 = heavy banding
	float ChromaSubsample = 1.f;         // 1 = 4:2:0
	float BitrateMbps = 60.f;            // informational for now (the model is not a real encoder)
};

struct FContactPrivacySettings
{
	bool bBlurFaces = true;              // other people's faces are anonymised (pixelated) in everything the camera records
	float BlurRadiusPx = 30.f;           // sets the size of the mosaic blocks (about 0.3 of this, in pixels)
};

struct FContactRecordingSettings
{
	FContactLensSettings Lens;
	FContactSensorSettings Sensor;
	FContactExposureSettings Exposure;
	FContactShutterSettings Shutter;
	FContactCodecSettings Codec;
	FContactPrivacySettings Privacy;
	bool bEnabled = true;
};
