// CONTACT - ContactSystems: helicopter flight tuning (Config/ContactFlight.ini) and the pilot's stick. See ContactFlight.h.

#include "ContactFlight.h"
#include "ContactLog.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ContactFlight
{
	// One list of the float tunables, used to read the file and to write the default file, so the two cannot drift apart.
#define CONTACT_HELI_FIELDS(F) \
	F(HoverCollective, "Collective (0..1) that holds a level hover at full rotor speed. About 0.45.") \
	F(ThrustLagS, "Seconds the rotor takes to follow a collective change (first-order lag).") \
	F(VerticalDampingPerMS, "Thrust lost per m/s of climb (gained per m/s of descent). Higher = the collective sets a climb RATE more stiffly. Climb at full collective = (1 - HoverCollective) / this, about 9 m/s.") \
	F(GroundEffectGain, "Extra thrust right at the ground (rotor cushion).") \
	F(GroundEffectRotorRadii, "Height, in rotor radii, above which the cushion is gone.") \
	F(TranslationalLiftGain, "Extra thrust in forward flight.") \
	F(TranslationalLiftSpeedMS, "Forward speed (m/s) at which that extra thrust is complete.") \
	F(IdleRotorFraction, "Rotor speed (0..1) the starter reaches before the engine takes over.") \
	F(StartSeconds, "Seconds the starter takes to turn the rotor up to idle.") \
	F(SpoolUpSeconds, "Seconds from idle to full rotor speed once the engine is running.") \
	F(SpoolDownSeconds, "Seconds for the rotor to run down from full speed with the engine off.") \
	F(ReadyRotorFraction, "Rotor speed at which the gauge shows ready to fly.") \
	F(PitchRateMaxDegS, "Pitch rate (deg/s) at full forward or back cyclic.") \
	F(RollRateMaxDegS, "Roll rate (deg/s) at full left or right cyclic.") \
	F(YawRateMaxDegS, "Yaw rate (deg/s) at full pedal.") \
	F(AttitudeResponsePerS, "How fast pitch and roll follow the stick (1/s). The aircraft keeps whatever attitude it is left in: nothing levels it.") \
	F(YawResponsePerS, "How fast yaw follows the pedals (1/s).") \
	F(RotorTorqueDegS2, "Yaw acceleration (deg/s^2) per unit of collective above hover: the pedals have to hold it off.") \
	F(WeathercockDegSPerMS, "Yaw rate (deg/s) the tail adds per m/s of sideslip.") \
	F(ControlMinRotorFraction, "Below this rotor speed the controls do nothing (authority grows with rotor speed squared).") \
	F(DragLinearPerS, "Air drag proportional to speed (1/s). Small: a helicopter does not stop by itself.") \
	F(DragQuadPerM, "Air drag proportional to speed squared (1/m): sets the top speed.") \
	F(SideDragFactor, "Sideways drag multiplier.") \
	F(VerticalDragFactor, "Vertical drag multiplier on the airframe (the rotor's own vertical damping is VerticalDampingPerMS).") \
	F(HardLandingMS, "Change of speed within 0.1 s (m/s) above which the airframe is damaged.") \
	F(CrashLandingMS, "Change of speed (m/s) at which the aircraft is destroyed.") \
	F(AirframeDamagePerMS, "Airframe health (0..1) lost per m/s above HardLandingMS.") \
	F(RotorStrikeDamage, "Rotor health (0..1) lost when a blade strikes something at full rotor speed.") \
	F(RotorRadiusCm, "Main rotor radius, cm (0 = built-in value for this model).") \
	F(RotorHubHeightCm, "Main rotor hub height above the ground, cm (0 = built-in value for this model).") \
	F(SmokeBelowHealth, "Below this airframe health the engine smokes; at zero it stops.")

	namespace
	{
		FHeliTuning GDefaults;
		TMap<FString, TSharedPtr<FHeliTuning>> GBySlug;   // shared pointers: a reference handed out stays valid while the map grows
		FControlTuning GControls;
		bool GLoaded = false;

		FHeliTuning BuiltIn(const FString& Slug)
		{
			FHeliTuning T;
			if (Slug == TEXT("light-helicopter"))
			{
				T.RotorRadiusCm = 460.f; T.RotorHubHeightCm = 298.f; T.RotorBlades = 2;
				T.YawRateMaxDegS = 70.f; T.PitchRateMaxDegS = 34.f; T.RollRateMaxDegS = 48.f; T.StartSeconds = 4.f; T.SpoolUpSeconds = 5.f; T.SpoolDownSeconds = 35.f;
			}
			else if (Slug == TEXT("utility-helicopter"))
			{
				T.RotorRadiusCm = 500.f; T.RotorHubHeightCm = 378.f; T.RotorBlades = 4;
				T.YawRateMaxDegS = 48.f; T.PitchRateMaxDegS = 26.f; T.RollRateMaxDegS = 34.f; T.StartSeconds = 7.f; T.SpoolUpSeconds = 9.f; T.SpoolDownSeconds = 60.f; T.AttitudeResponsePerS = 2.6f;
			}
			return T;
		}

		void ReadHeli(const FConfigFile& File, const TCHAR* Section, FHeliTuning& T)
		{
#define F(Name, Doc) { float V; if (File.GetFloat(Section, TEXT(#Name), V) && FMath::IsFinite(V)) { T.Name = V; } }
			CONTACT_HELI_FIELDS(F)
#undef F
			int32 Blades;
			if (File.GetInt(Section, TEXT("RotorBlades"), Blades)) { T.RotorBlades = FMath::Clamp(Blades, 2, 8); }
		}

		void ReadShape(const FConfigFile& File, const TCHAR* Prefix, FAxisShape& S)
		{
			float V; bool B;
			if (File.GetFloat(TEXT("Controls"), *FString::Printf(TEXT("%sDeadzone"), Prefix), V)) { S.Deadzone = FMath::Clamp(V, 0.f, 0.6f); }
			if (File.GetFloat(TEXT("Controls"), *FString::Printf(TEXT("%sSensitivity"), Prefix), V)) { S.Sensitivity = FMath::Clamp(V, 0.1f, 4.f); }
			if (File.GetFloat(TEXT("Controls"), *FString::Printf(TEXT("%sExpo"), Prefix), V)) { S.Expo = FMath::Clamp(V, 0.f, 1.f); }
			if (File.GetBool(TEXT("Controls"), *FString::Printf(TEXT("%sInvert"), Prefix), B)) { S.bInvert = B; }
		}

		void ClampTuning(FHeliTuning& T)
		{
			T.HoverCollective = FMath::Clamp(T.HoverCollective, 0.15f, 0.9f);
			T.ThrustLagS = FMath::Clamp(T.ThrustLagS, 0.02f, 3.f);
			T.VerticalDampingPerMS = FMath::Clamp(T.VerticalDampingPerMS, 0.01f, 0.5f);
			T.StartSeconds = FMath::Max(T.StartSeconds, 0.5f);
			T.SpoolUpSeconds = FMath::Max(T.SpoolUpSeconds, 0.5f);
			T.SpoolDownSeconds = FMath::Max(T.SpoolDownSeconds, 1.f);
			T.IdleRotorFraction = FMath::Clamp(T.IdleRotorFraction, 0.05f, 0.9f);
			T.ReadyRotorFraction = FMath::Clamp(T.ReadyRotorFraction, T.IdleRotorFraction, 1.f);
			T.AttitudeResponsePerS = FMath::Clamp(T.AttitudeResponsePerS, 0.2f, 30.f);
			T.YawResponsePerS = FMath::Clamp(T.YawResponsePerS, 0.2f, 30.f);
			T.ControlMinRotorFraction = FMath::Clamp(T.ControlMinRotorFraction, 0.f, 0.95f);
			T.HardLandingMS = FMath::Max(T.HardLandingMS, 1.6f);   // below ~1.5 m/s per tenth of a second a rotor's own thrust changes the speed
			T.CrashLandingMS = FMath::Max(T.CrashLandingMS, T.HardLandingMS + 0.5f);
		}

		void EnsureLoaded()
		{
			if (GLoaded) { return; }
			GLoaded = true;
			GDefaults = FHeliTuning();
			GBySlug.Reset();
			GControls = FControlTuning();
			Reload();
		}

		FString FloatText(float V) { return FString::SanitizeFloat(V); }
	}

	FString ConfigPath() { return FPaths::ProjectConfigDir() / TEXT("ContactFlight.ini"); }

	void ResetToDefaults()
	{
		GLoaded = true;
		GDefaults = FHeliTuning();
		GBySlug.Reset();
		for (const TCHAR* Slug : { TEXT("light-helicopter"), TEXT("utility-helicopter") }) { GBySlug.Add(Slug, MakeShared<FHeliTuning>(BuiltIn(Slug))); }
		GControls = FControlTuning();
	}

	void LoadFromText(const FString& Text)
	{
		GLoaded = true;
		GBySlug.Reset();
		GDefaults = FHeliTuning();
		GControls = FControlTuning();
		FConfigFile File;
		File.ProcessInputFileContents(Text, FString());
		ReadHeli(File, TEXT("Heli"), GDefaults);
		ClampTuning(GDefaults);

		// Per-helicopter sections: [Heli.<slug>] over the [Heli] defaults, over the built-in numbers for that model.
		TArray<FString> Slugs = { TEXT("light-helicopter"), TEXT("utility-helicopter") };
		for (const auto& P : File)
		{
			if (P.Key.StartsWith(TEXT("Heli."))) { Slugs.AddUnique(P.Key.Mid(5)); }
		}
		for (const FString& Slug : Slugs)
		{
			FHeliTuning T = BuiltIn(Slug);
			// the [Heli] section is applied over the built-in model values only for the keys it names
			ReadHeli(File, TEXT("Heli"), T);
			ReadHeli(File, *(TEXT("Heli.") + Slug), T);
			ClampTuning(T);
			GBySlug.Add(Slug, MakeShared<FHeliTuning>(T));
		}

		FControlTuning& C = GControls;
		float V; bool B; FString S;
		if (File.GetFloat(TEXT("Controls"), TEXT("KeyboardRampSeconds"), V)) { C.KeyboardRampS = FMath::Clamp(V, 0.05f, 5.f); }
		if (File.GetFloat(TEXT("Controls"), TEXT("KeyboardReturnSeconds"), V)) { C.KeyboardReturnS = FMath::Clamp(V, 0.05f, 5.f); }
		if (File.GetFloat(TEXT("Controls"), TEXT("CollectiveRatePerS"), V)) { C.CollectiveRatePerS = FMath::Clamp(V, 0.02f, 3.f); }
		if (File.GetFloat(TEXT("Controls"), TEXT("CollectiveWheelStep"), V)) { C.CollectiveWheelStep = FMath::Clamp(V, 0.002f, 0.3f); }
		if (File.GetBool(TEXT("Controls"), TEXT("MouseCyclic"), B)) { C.bMouseCyclic = B; }
		if (File.GetFloat(TEXT("Controls"), TEXT("MouseCyclicPerCount"), V)) { C.MouseCyclicPerCount = FMath::Clamp(V, 0.0002f, 0.05f); }
		if (File.GetFloat(TEXT("Controls"), TEXT("MouseCyclicReturnPerS"), V)) { C.MouseCyclicReturnPerS = FMath::Clamp(V, 0.f, 5.f); }
		ReadShape(File, TEXT("Cyclic"), C.Cyclic);
		ReadShape(File, TEXT("Pedals"), C.Pedals);
		ReadShape(File, TEXT("Collective"), C.Collective);
		if (File.GetString(TEXT("Controls"), TEXT("CyclicPitchAxis"), S)) { C.CyclicPitchAxis = S; }
		if (File.GetString(TEXT("Controls"), TEXT("CyclicRollAxis"), S)) { C.CyclicRollAxis = S; }
		if (File.GetString(TEXT("Controls"), TEXT("PedalAxis"), S)) { C.PedalAxis = S; }
		if (File.GetString(TEXT("Controls"), TEXT("CollectiveAxis"), S)) { C.CollectiveAxis = S; }
		if (File.GetBool(TEXT("Controls"), TEXT("CollectiveAxisBipolar"), B)) { C.bCollectiveAxisBipolar = B; }
		if (File.GetString(TEXT("Controls"), TEXT("CollectiveUpKey"), S)) { C.CollectiveUpKey = S; }
		if (File.GetString(TEXT("Controls"), TEXT("CollectiveDownKey"), S)) { C.CollectiveDownKey = S; }
		if (File.GetString(TEXT("Controls"), TEXT("EngineKey"), S)) { C.EngineKey = S; }
	}

	bool Reload()
	{
		FString Text;
		const FString Path = ConfigPath();
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			ResetToDefaults();
			UE_LOG(LogContact, Warning, TEXT("Flight: no %s - using the built-in values"), *Path);
			return false;
		}
		LoadFromText(Text);
		UE_LOG(LogContact, Display, TEXT("Flight: tuning read from %s"), *Path);
		return true;
	}

	const FHeliTuning& Heli(const FString& Slug)
	{
		EnsureLoaded();
		if (const TSharedPtr<FHeliTuning>* Found = GBySlug.Find(Slug)) { return **Found; }
		// a model with no section of its own: the [Heli] defaults
		return *GBySlug.Add(Slug, MakeShared<FHeliTuning>(GDefaults));
	}

	const FControlTuning& Controls() { EnsureLoaded(); return GControls; }

	FString DefaultFileText()
	{
		FString Out;
		Out += TEXT("; CONTACT - helicopter flight tuning. Every value that shapes how a helicopter flies or how its controls feel is here.\n");
		Out += TEXT("; Edit and save, then press ` and type  contact.flight.reload  in a running game (or just restart it).\n");
		Out += TEXT("; A key you delete falls back to the built-in value. Units: m, kg, s, degrees unless stated.\n");
		Out += TEXT(";\n; Collective is a PERSISTENT lever: it stays where you set it. At HoverCollective the rotor carries exactly the aircraft's weight.\n");
		Out += TEXT("; Tilting the aircraft tilts the thrust: it moves, and the vertical part of the thrust falls, so you must add collective to hold height.\n");
		Out += TEXT("; Nothing levels the aircraft and nothing brakes it: to stop, pitch the nose up (flare).\n\n");
		Out += TEXT("[Heli]\n");
		const FHeliTuning D;
#define F(Name, Doc) Out += FString::Printf(TEXT("; %s\n%s=%s\n"), TEXT(Doc), TEXT(#Name), *FloatText(D.Name));
		CONTACT_HELI_FIELDS(F)
#undef F
		Out += FString::Printf(TEXT("; Rotor blades that can strike things.\nRotorBlades=%d\n\n"), D.RotorBlades);
		Out += TEXT("; Per-model overrides: any key above can be repeated in [Heli.<vehicle slug>].\n");
		for (const TCHAR* Slug : { TEXT("light-helicopter"), TEXT("utility-helicopter") })
		{
			const FHeliTuning B = BuiltIn(Slug);
			Out += FString::Printf(TEXT("[Heli.%s]\n"), Slug);
			Out += FString::Printf(TEXT("RotorRadiusCm=%s\nRotorHubHeightCm=%s\nRotorBlades=%d\n"), *FloatText(B.RotorRadiusCm), *FloatText(B.RotorHubHeightCm), B.RotorBlades);
			Out += FString::Printf(TEXT("PitchRateMaxDegS=%s\nRollRateMaxDegS=%s\nYawRateMaxDegS=%s\nAttitudeResponsePerS=%s\n"), *FloatText(B.PitchRateMaxDegS), *FloatText(B.RollRateMaxDegS), *FloatText(B.YawRateMaxDegS), *FloatText(B.AttitudeResponsePerS));
			Out += FString::Printf(TEXT("StartSeconds=%s\nSpoolUpSeconds=%s\nSpoolDownSeconds=%s\n\n"), *FloatText(B.StartSeconds), *FloatText(B.SpoolUpSeconds), *FloatText(B.SpoolDownSeconds));
		}
		const FControlTuning C;
		Out += TEXT("[Controls]\n; Keyboard: seconds for a held key to take the stick from centre to full, and from full back to centre when released.\n");
		Out += FString::Printf(TEXT("KeyboardRampSeconds=%s\nKeyboardReturnSeconds=%s\n"), *FloatText(C.KeyboardRampS), *FloatText(C.KeyboardReturnS));
		Out += TEXT("; Collective from the keys: change per second while held. From the mouse wheel: change per notch.\n");
		Out += FString::Printf(TEXT("CollectiveRatePerS=%s\nCollectiveWheelStep=%s\n"), *FloatText(C.CollectiveRatePerS), *FloatText(C.CollectiveWheelStep));
		Out += TEXT("; Mouse as the cyclic stick (instead of looking round): stick travel per mouse count; and how fast it drifts back to centre per second (0 = stays where you leave it).\n");
		Out += FString::Printf(TEXT("MouseCyclic=%s\nMouseCyclicPerCount=%s\nMouseCyclicReturnPerS=%s\n"), C.bMouseCyclic ? TEXT("True") : TEXT("False"), *FloatText(C.MouseCyclicPerCount), *FloatText(C.MouseCyclicReturnPerS));
		Out += TEXT("; Response curves per control: Deadzone (0..0.6), Sensitivity (x), Expo (0 linear .. 1 cubic: fine near centre), Invert.\n");
		auto Shape = [&Out](const TCHAR* Name, const FAxisShape& S)
		{
			Out += FString::Printf(TEXT("%sDeadzone=%s\n%sSensitivity=%s\n%sExpo=%s\n%sInvert=%s\n"), Name, *FloatText(S.Deadzone), Name, *FloatText(S.Sensitivity), Name, *FloatText(S.Expo), Name, S.bInvert ? TEXT("True") : TEXT("False"));
		};
		Shape(TEXT("Cyclic"), C.Cyclic); Shape(TEXT("Pedals"), C.Pedals); Shape(TEXT("Collective"), C.Collective);
		Out += TEXT("; Joystick / gamepad axes: any engine key name (Gamepad_LeftX, ...). Leave CollectiveAxis empty to use the keys or the triggers. A throttle lever\n");
		Out += TEXT("; named here SETS the collective (bipolar: -1..1 maps to 0..1; otherwise the axis already runs 0..1).\n");
		Out += FString::Printf(TEXT("CyclicPitchAxis=%s\nCyclicRollAxis=%s\nPedalAxis=%s\nCollectiveAxis=%s\nCollectiveAxisBipolar=%s\n"), *C.CyclicPitchAxis, *C.CyclicRollAxis, *C.PedalAxis, *C.CollectiveAxis, C.bCollectiveAxisBipolar ? TEXT("True") : TEXT("False"));
		Out += FString::Printf(TEXT("CollectiveUpKey=%s\nCollectiveDownKey=%s\nEngineKey=%s\n"), *C.CollectiveUpKey, *C.CollectiveDownKey, *C.EngineKey);
		return Out;
	}

	// ------------------------------------------------------------------------------------------------------------------ pure functions
	float Shape(float Raw, const FAxisShape& S)
	{
		if (!FMath::IsFinite(Raw)) { return 0.f; }
		float X = FMath::Clamp(Raw, -1.f, 1.f);
		const float A = FMath::Abs(X);
		if (A <= S.Deadzone) { return 0.f; }
		const float Rescaled = (A - S.Deadzone) / FMath::Max(1.f - S.Deadzone, 1e-3f);
		const float Curved = (1.f - S.Expo) * Rescaled + S.Expo * Rescaled * Rescaled * Rescaled;
		float Out = FMath::Sign(X) * Curved * S.Sensitivity;
		if (S.bInvert) { Out = -Out; }
		return FMath::Clamp(Out, -1.f, 1.f);
	}

	float StepKeyAxis(float Current, float Target, float Dt, float RampS, float ReturnS)
	{
		const bool bReturning = FMath::IsNearlyZero(Target);
		const float Rate = bReturning ? 1.f / FMath::Max(ReturnS, 0.01f) : 1.f / FMath::Max(RampS, 0.01f);
		return FMath::FInterpConstantTo(Current, Target, Dt, Rate);
	}

	float ThrustOverWeight(const FHeliTuning& T, float Collective, float RotorSpeed)
	{
		const float Nr = FMath::Clamp(RotorSpeed, 0.f, 1.2f);
		return FMath::Max(Collective, 0.f) / FMath::Max(T.HoverCollective, 0.05f) * Nr * Nr;
	}

	float ThrustEnvironmentFactor(const FHeliTuning& T, float ClimbMS, float HeightAglM, float ForwardSpeedMS, float RotorRadiusM)
	{
		const float Vertical = FMath::Clamp(1.f - T.VerticalDampingPerMS * ClimbMS, 0.f, 1.7f);
		const float Reach = FMath::Max(T.GroundEffectRotorRadii * RotorRadiusM, 0.5f);
		const float Ground = 1.f + T.GroundEffectGain * FMath::Clamp(1.f - HeightAglM / Reach, 0.f, 1.f);
		const float Trans = 1.f + T.TranslationalLiftGain * FMath::Clamp(ForwardSpeedMS / FMath::Max(T.TranslationalLiftSpeedMS, 1.f), 0.f, 1.f);
		return Vertical * Ground * Trans;
	}

	float StepRotorSpeed(const FHeliTuning& T, float Nr, bool bEngineRunning, float Dt)
	{
		if (bEngineRunning)
		{
			if (Nr < T.IdleRotorFraction) { return FMath::Min(Nr + Dt * T.IdleRotorFraction / T.StartSeconds, T.IdleRotorFraction); }   // the starter turns it up to idle
			return FMath::Min(Nr + Dt * (1.f - T.IdleRotorFraction) / T.SpoolUpSeconds, 1.f);
		}
		return FMath::Max(Nr - Dt / T.SpoolDownSeconds, 0.f);
	}

	float RotorHealthFactor(float RotorHealth01) { return FMath::Lerp(0.f, 1.f, FMath::Clamp(RotorHealth01 * 1.25f, 0.f, 1.f)); }

	float ImpactDamage(const FHeliTuning& T, float DeltaVMS)
	{
		if (DeltaVMS <= T.HardLandingMS) { return 0.f; }
		if (DeltaVMS >= T.CrashLandingMS) { return 1.f; }
		return FMath::Clamp((DeltaVMS - T.HardLandingMS) * T.AirframeDamagePerMS, 0.f, 1.f);
	}

	// ------------------------------------------------------------------------------------------------------------------ the stick
	FPilotCommand FPilotStick::Step(float Dt, const FPilotRaw& Raw, const FControlTuning& C, const FPilotPrefs& Prefs)
	{
		FAxisShape Cyc = C.Cyclic, Ped = C.Pedals;
		if (Prefs.CyclicExpo >= 0.f) { Cyc.Expo = Prefs.CyclicExpo; }
		if (Prefs.JoystickDeadzone >= 0.f) { Cyc.Deadzone = Prefs.JoystickDeadzone; Ped.Deadzone = Prefs.JoystickDeadzone; }
		Cyc.Sensitivity *= Prefs.CyclicSensitivity;
		Ped.Sensitivity *= Prefs.PedalSensitivity;
		const bool bMouse = Prefs.MouseCyclic >= 0 ? Prefs.MouseCyclic != 0 : C.bMouseCyclic;

		KeyPitch = StepKeyAxis(KeyPitch, FMath::Clamp(Raw.KeyPitch, -1.f, 1.f), Dt, C.KeyboardRampS, C.KeyboardReturnS);
		KeyRoll = StepKeyAxis(KeyRoll, FMath::Clamp(Raw.KeyRoll, -1.f, 1.f), Dt, C.KeyboardRampS, C.KeyboardReturnS);
		KeyPedal = StepKeyAxis(KeyPedal, FMath::Clamp(Raw.KeyPedal, -1.f, 1.f), Dt, C.KeyboardRampS, C.KeyboardReturnS);

		if (bMouse)
		{
			const float K = C.MouseCyclicPerCount * Prefs.MouseSensitivity;
			MouseRoll = FMath::Clamp(MouseRoll + Raw.MouseDX * K, -1.f, 1.f);
			MousePitch = FMath::Clamp(MousePitch + Raw.MouseDY * K, -1.f, 1.f);   // DY is positive when the mouse is pushed forward: stick forward = nose down
			if (C.MouseCyclicReturnPerS > 0.f)
			{
				MouseRoll = FMath::FInterpConstantTo(MouseRoll, 0.f, Dt, C.MouseCyclicReturnPerS);
				MousePitch = FMath::FInterpConstantTo(MousePitch, 0.f, Dt, C.MouseCyclicReturnPerS);
			}
		}
		else { MouseRoll = MousePitch = 0.f; }

		// The strongest of the sources wins on each axis (they are not added: a stick held at full and a key held the same way must not make 2).
		auto Pick = [](float A, float B, float Cc) { float R = A; if (FMath::Abs(B) > FMath::Abs(R)) { R = B; } if (FMath::Abs(Cc) > FMath::Abs(R)) { R = Cc; } return R; };
		const float RawPitch = Pick(KeyPitch, Raw.bAxisPitch ? Raw.AxisPitch : 0.f, MousePitch);
		const float RawRoll = Pick(KeyRoll, Raw.bAxisRoll ? Raw.AxisRoll : 0.f, MouseRoll);
		const float RawPedal = Pick(KeyPedal, Raw.bAxisPedal ? Raw.AxisPedal : 0.f, 0.f);

		FPilotCommand Out;
		Out.Pitch = Shape(RawPitch, Cyc);
		if (Prefs.bInvertPitch) { Out.Pitch = -Out.Pitch; }
		Out.Roll = Shape(RawRoll, Cyc);
		Out.Pedal = Shape(RawPedal, Ped);

		const float Keys = FMath::Clamp(Raw.CollectiveKeys, -1.f, 1.f);
		Out.CollectiveRate = Keys * C.CollectiveRatePerS * FMath::Max(C.Collective.Sensitivity, 0.1f);
		if (!FMath::IsNearlyZero(Raw.CollectiveWheel) && Dt > 1e-4f) { Out.CollectiveRate += Raw.CollectiveWheel * C.CollectiveWheelStep / Dt; }
		if (Raw.bCollectiveAxis)
		{
			const float A = FMath::Clamp(Raw.CollectiveAxis, -1.f, 1.f);
			const float Lever = C.bCollectiveAxisBipolar ? (A * 0.5f + 0.5f) : FMath::Clamp(A, 0.f, 1.f);
			Out.CollectiveSet = FMath::Clamp(C.Collective.bInvert ? 1.f - Lever : Lever, 0.f, 1.f);
		}
		return Out;
	}
}

static FAutoConsoleCommand GContactFlightReload(TEXT("contact.flight.reload"), TEXT("Read Config/ContactFlight.ini again (helicopter tuning and pilot controls)."),
	FConsoleCommandDelegate::CreateLambda([]() { ContactFlight::Reload(); }));

static FAutoConsoleCommand GContactFlightWriteDefaults(TEXT("contact.flight.writedefaults"), TEXT("Write the built-in flight tuning to Config/ContactFlight.ini (overwrites it)."),
	FConsoleCommandDelegate::CreateLambda([]() { FFileHelper::SaveStringToFile(ContactFlight::DefaultFileText(), *ContactFlight::ConfigPath()); }));
