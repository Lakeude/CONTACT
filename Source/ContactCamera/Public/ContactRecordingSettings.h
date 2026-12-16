// CONTACT - ContactCamera: what the simulated chest camera does to the image.
//
// A real action camera is a chain: lens -> sensor -> exposure/ISP -> encoder. Each stage below maps to engine post-process
// settings and/or to the M_ContactRecordingPost material (see Tools/Editor/CreateRecordingMaterial.py).
// Defaults describe a generic action camera; they are authored estimates, not measurements of a specific model.

#pragma once

#include "CoreMinimal.h"

struct FContactLensSettings
{
	float FieldOfViewDeg = 100.f;        // horizontal, after distortion
	float BarrelDistortion = 0.22f;      // 0 = rectilinear, larger = more fisheye (footage look uses this; clean/natural clamp it down)
	float ChromaticAberrationPx = 0.9f;  // red/blue radial shift at the frame edge
	float Vignette = 0.28f;
	float Sharpen = 0.18f;               // in-camera sharpening (footage look; clean/natural clamp it down)
};

struct FContactSensorSettings
{
	float NoiseAmount = 0.6f;            // 1 = typical small-sensor noise; scales with darkness
	float ColorSaturation = 1.12f;       // "vivid" ISP colour
	float Contrast = 1.06f;
};

struct FContactExposureSettings
{
	bool bAuto = true;
	float MinBrightness = 0.35f;         // auto-exposure range (engine units)
	float MaxBrightness = 5.0f;
	float SpeedUp = 4.0f;                // action cameras adapt quickly
	float SpeedDown = 1.5f;
	float CompensationEV = 0.3f;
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
	float BlurRadiusPx = 22.f;           // sets the size of the mosaic blocks (about 0.3 of this, in pixels)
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
