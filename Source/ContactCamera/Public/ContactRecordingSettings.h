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

/**
 * "Footage": what a cheap body-worn camera gets wrong. Only the Footage look switches this on (UContactRecordingComponent::WithLook);
 * the Clean and Natural pictures never read these values. Authored estimates, not measurements of a specific model.
 */
struct FContactFootageSettings
{
	bool bActive = false;

	// Auto exposure: reacts late, moves at a limited rate, runs past the right value and comes back.
	float MeterDelaySeconds = 0.22f;
	float DeadbandEV = 0.18f;            // brightness changes smaller than this are ignored
	float Damping = 0.34f;               // below 1 it overshoots; lower = further past the right value
	float StopDownSpeed = 5.0f;          // rad/s, going into the light
	float OpenUpSpeed = 2.8f;            // rad/s, going into the dark
	float MaxStopDownRate = 7.0f;        // EV per second
	float MaxOpenUpRate = 3.6f;
	float SettleSeconds = 0.6f;          // follows the meter directly for this long after the camera starts
	float OvershootAboveMaxEV = 1.0f;

	// Limited dynamic range: display levels below BlackPoint are black, above WhitePoint are white.
	float BlackPoint = 0.045f;
	float DarkBlackPoint = 0.008f;       // in low light
	float WhitePoint = 0.86f;

	float SoftFocus = 0.38f;
	float EdgeSoftness = 1.0f;

	// Grain gain is 0 at BrightEV (metered) and 1 at DarkEV.
	float GrainBrightEV = 1.0f;
	float GrainDarkEV = -3.0f;

	// Rolling shutter: the bottom row is read this long after the top row. Offsets never exceed half of CropFraction.
	float ReadoutSeconds = 0.020f;
	float CropFraction = 0.03f;

	float DarkShutterAngleDeg = 170.f;   // the shutter stays open longer in the dark

	// White balance error. 6500 K is neutral.
	float WhiteTempErrorK = -260.f;
	float WhiteTintError = -0.025f;
	float WhiteDriftK = 180.f;
	float WhiteLagKPerEV = 110.f;        // extra error after a brightness change, until the camera re-settles
	float WhiteSettleSeconds = 3.5f;

	float KeyframeSeconds = 1.0f;        // compression artefacts build up slightly between key frames
};

struct FContactRecordingSettings
{
	FContactLensSettings Lens;
	FContactSensorSettings Sensor;
	FContactExposureSettings Exposure;
	FContactShutterSettings Shutter;
	FContactCodecSettings Codec;
	FContactPrivacySettings Privacy;
	FContactFootageSettings Footage;
	bool bEnabled = true;
};
