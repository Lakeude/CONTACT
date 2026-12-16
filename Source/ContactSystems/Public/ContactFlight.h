// CONTACT - ContactSystems: helicopter flight tuning and pilot controls.
//
// Every number that shapes how a helicopter flies or how the pilot's controls feel lives in ONE text file, Config/ContactFlight.ini
// (see the comments in that file). It has a [Heli] section with the defaults, an optional [Heli.<vehicle slug>] section per helicopter
// that overrides any of them, and a [Controls] section for the stick, pedal and collective inputs. The file is read when the game starts
// and again whenever the console command `contact.flight.reload` runs, so a value can be changed and tried without restarting. A key that
// is missing (or a missing file) falls back to the value compiled in here, which is the same as the shipped file.
//
// The flight model itself is in ContactVehicleDynamics.cpp (StepHelicopter); this header is the data and the pure functions around it,
// which the tests exercise without a world.
#pragma once

#include "CoreMinimal.h"

namespace ContactFlight
{
	/** What a helicopter does. SI units (m, kg, s) unless the name says otherwise. */
	struct FHeliTuning
	{
		// ---- collective and rotor thrust ----
		/** Collective (0..1) at which the rotor carries exactly the aircraft's weight at full rotor speed in still air and level attitude. */
		float HoverCollective = 0.45f;
		/** Thrust follows the collective through this first-order lag (rotor response), seconds. */
		float ThrustLagS = 0.30f;
		/** Fractional loss of thrust per m/s of climb (and gain per m/s of descent): what makes a collective setting a climb RATE, not an acceleration. */
		float VerticalDampingPerMS = 0.060f;
		/** Extra thrust close to the ground (rotor cushion): gain at the ground, and the height in rotor radii above which it is gone. */
		float GroundEffectGain = 0.12f;
		float GroundEffectRotorRadii = 1.0f;
		/** Extra thrust from forward flight (translational lift): gain at TranslationalLiftSpeedMS and above. */
		float TranslationalLiftGain = 0.08f;
		float TranslationalLiftSpeedMS = 11.f;

		// ---- engine and rotor speed (0..1) ----
		/** Rotor speed the starter reaches before the engine takes over, and the seconds the starter takes to get there. */
		float IdleRotorFraction = 0.35f;
		float StartSeconds = 5.f;
		/** Seconds from idle to full rotor speed once the engine is running, and from full speed to stopped with the engine off. */
		float SpoolUpSeconds = 6.f;
		float SpoolDownSeconds = 45.f;
		/** The rotor will not carry load below this rotor speed (the thrust is Nr squared anyway; this is the "ready to fly" line shown on the gauge). */
		float ReadyRotorFraction = 0.95f;

		// ---- cyclic (pitch and roll) and pedals (yaw): rate command, no self-levelling ----
		float PitchRateMaxDegS = 30.f;
		float RollRateMaxDegS = 42.f;
		float YawRateMaxDegS = 55.f;
		/** How fast the body rate follows the stick (1/s): larger = snappier. The body keeps whatever attitude it is left in. */
		float AttitudeResponsePerS = 3.2f;
		float YawResponsePerS = 2.4f;
		/** Yaw acceleration (deg/s^2) the main rotor's torque adds for each unit of collective above the hover setting: the pilot has to hold it off with the pedals. */
		float RotorTorqueDegS2 = 18.f;
		/** The tail swings into the wind: yaw rate (deg/s) added per m/s of sideslip. */
		float WeathercockDegSPerMS = 0.5f;
		/** Without rotor speed the controls do nothing: authority is (Nr)^2, and zero below this rotor speed. */
		float ControlMinRotorFraction = 0.30f;

		// ---- drag: small, so a helicopter does NOT stop by itself (to stop, flare) ----
		float DragLinearPerS = 0.006f;
		float DragQuadPerM = 0.0006f;
		float SideDragFactor = 2.5f;
		float VerticalDragFactor = 0.6f;

		// ---- damage ----
		/** A change of speed within a tenth of a second larger than this (m/s) damages the airframe, and at the crash value it is destroyed. */
		float HardLandingMS = 3.2f;
		float CrashLandingMS = 9.0f;
		/** Airframe damage (0..1 of its health) per m/s above HardLandingMS. */
		float AirframeDamagePerMS = 0.14f;
		/** Rotor damage (0..1 of rotor health) for one blade striking something at full rotor speed. */
		float RotorStrikeDamage = 0.28f;
		/** Rotor radius and hub height above the ground (cm), main rotor; the tail rotor radius (cm). From the model unless the file says otherwise. */
		float RotorRadiusCm = 0.f;
		float RotorHubHeightCm = 0.f;
		int32 RotorBlades = 4;
		/** Below this airframe health the engine smokes; at zero it stops. */
		float SmokeBelowHealth = 0.5f;
	};

	/** One pilot control: how a raw input (-1..1) becomes the stick position the aircraft sees. */
	struct FAxisShape
	{
		float Deadzone = 0.f;       // raw values below this count as zero (the rest is rescaled)
		float Sensitivity = 1.f;    // multiplier after the curve (the result is clamped to -1..1)
		float Expo = 0.f;           // 0 = linear, 1 = fully cubic: fine control near the centre, full range at the ends
		bool bInvert = false;
	};

	struct FControlTuning
	{
		// keyboard: seconds for a held key to go from centre to full deflection, and for the stick to come back to centre when released
		float KeyboardRampS = 0.45f;
		float KeyboardReturnS = 0.55f;
		// collective from keys: change per second while held; from the mouse wheel: change per notch
		float CollectiveRatePerS = 0.28f;
		float CollectiveWheelStep = 0.025f;
		// mouse used as the cyclic stick: stick change per mouse count, and how fast it drifts back to centre (0 = stays where you leave it)
		bool bMouseCyclic = false;
		float MouseCyclicPerCount = 0.0035f;
		float MouseCyclicReturnPerS = 0.0f;
		FAxisShape Cyclic{ 0.04f, 1.f, 0.35f, false };
		FAxisShape Pedals{ 0.04f, 1.f, 0.25f, false };
		FAxisShape Collective{ 0.04f, 1.f, 0.f, false };
		// joystick / gamepad axes (any engine key name; empty = not used). A collective AXIS (a throttle lever) sets the collective directly (0..1 from the axis' -1..1 or 0..1 travel).
		FString CyclicPitchAxis = TEXT("Gamepad_LeftY");
		FString CyclicRollAxis = TEXT("Gamepad_LeftX");
		FString PedalAxis = TEXT("Gamepad_RightX");
		FString CollectiveAxis;
		bool bCollectiveAxisBipolar = true;   // true: the axis runs -1..1 (down..up); false: 0..1
		FString CollectiveUpKey = TEXT("Gamepad_RightTriggerAxis");
		FString CollectiveDownKey = TEXT("Gamepad_LeftTriggerAxis");
		FString EngineKey = TEXT("Gamepad_FaceButton_Left");
	};

	/** The tuning for one helicopter (defaults plus that slug's overrides). */
	CONTACTSYSTEMS_API const FHeliTuning& Heli(const FString& Slug);
	CONTACTSYSTEMS_API const FControlTuning& Controls();
	/** Reads Config/ContactFlight.ini again. Returns false (and keeps the compiled-in values) if there is no such file. */
	CONTACTSYSTEMS_API bool Reload();
	/** Replaces the tuning from the text of such a file (used by Reload and by tests). Any key not present keeps its compiled-in value. */
	CONTACTSYSTEMS_API void LoadFromText(const FString& Text);
	/** Back to the compiled-in values. */
	CONTACTSYSTEMS_API void ResetToDefaults();
	CONTACTSYSTEMS_API FString ConfigPath();
	/** The text of a complete, commented file holding the compiled-in values (written to Config/ContactFlight.ini when it is missing). */
	CONTACTSYSTEMS_API FString DefaultFileText();

	// ---- pure functions ----
	/** Deadzone, then the cubic blend, then sensitivity and inversion; the result is clamped to -1..1. */
	CONTACTSYSTEMS_API float Shape(float Raw, const FAxisShape& S);
	/** Moves a keyboard-driven stick: toward Target (-1, 0 or 1) at 1/RampS per second when Target is away from the centre, back to the centre at 1/ReturnS when it is 0. */
	CONTACTSYSTEMS_API float StepKeyAxis(float Current, float Target, float Dt, float RampS, float ReturnS);
	/** Thrust, as a multiple of the aircraft's weight, for a collective setting at rotor speed Nr (0..1): HoverCollective gives exactly 1 at Nr = 1, still air, no ground effect. */
	CONTACTSYSTEMS_API float ThrustOverWeight(const FHeliTuning& T, float Collective, float RotorSpeed);
	/** The multiplier on that thrust for the climb rate (m/s, up positive), height above the ground (m), forward speed (m/s) and rotor radius (m). */
	CONTACTSYSTEMS_API float ThrustEnvironmentFactor(const FHeliTuning& T, float ClimbMS, float HeightAglM, float ForwardSpeedMS, float RotorRadiusM);
	/** Where the rotor speed goes in Dt seconds: the starter takes it to idle, the engine from idle to full, and with the engine off it runs down. */
	CONTACTSYSTEMS_API float StepRotorSpeed(const FHeliTuning& T, float RotorSpeed, bool bEngineRunning, float Dt);
	/** Share of the control authority and thrust that survives the rotor's own health (1 = new, 0 = gone). */
	CONTACTSYSTEMS_API float RotorHealthFactor(float RotorHealth01);
	/** Airframe damage (0..1 of health) from a change of speed (m/s) within a tenth of a second. */
	CONTACTSYSTEMS_API float ImpactDamage(const FHeliTuning& T, float DeltaVMS);

	// ---- the pilot's stick ----
	/** What the player's devices are saying this frame (-1..1 unless noted). */
	struct FPilotRaw
	{
		float KeyPitch = 0.f, KeyRoll = 0.f, KeyPedal = 0.f;       // keyboard: +1 = forward stick / right / right pedal
		float AxisPitch = 0.f, AxisRoll = 0.f, AxisPedal = 0.f;    // joystick or gamepad axes (forward = +1)
		bool bAxisPitch = false, bAxisRoll = false, bAxisPedal = false;   // whether those axes are in use
		float MouseDX = 0.f, MouseDY = 0.f;                        // counts this frame (right, and up positive)
		float CollectiveKeys = 0.f;                                // -1..1, a rate
		float CollectiveWheel = 0.f;                               // notches this frame
		float CollectiveAxis = 0.f; bool bCollectiveAxis = false;  // an absolute lever, -1..1 or 0..1 (see FControlTuning)
	};
	/** What goes to the aircraft. */
	struct FPilotCommand
	{
		float Pitch = 0.f;        // + = stick forward (nose down)
		float Roll = 0.f;         // + = stick right
		float Pedal = 0.f;        // + = right pedal (nose right)
		float CollectiveRate = 0.f;   // change per second wanted (already scaled), may be 0
		float CollectiveSet = -1.f;   // >= 0: set the collective to this
	};
	/** The player's own adjustments on top of the file (Settings > Controls > Helicopter). */
	struct FPilotPrefs
	{
		float CyclicSensitivity = 1.f, PedalSensitivity = 1.f, MouseSensitivity = 1.f, CyclicExpo = -1.f;   // CyclicExpo < 0: use the file's
		bool bInvertPitch = false;
		int32 MouseCyclic = -1;   // -1: the file's choice, 0 off, 1 on
		float JoystickDeadzone = -1.f;   // < 0: the file's
	};
	struct CONTACTSYSTEMS_API FPilotStick
	{
		float KeyPitch = 0.f, KeyRoll = 0.f, KeyPedal = 0.f;   // integrated keyboard sticks
		float MousePitch = 0.f, MouseRoll = 0.f;               // the mouse as a stick
		/** Advances the stick by Dt and returns what the aircraft is told. */
		FPilotCommand Step(float Dt, const FPilotRaw& Raw, const FControlTuning& C, const FPilotPrefs& Prefs);
	};
}
