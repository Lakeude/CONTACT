// CONTACT - ContactSystems: player settings.

#include "ContactUserSettings.h"
#include "ContactFactions.h"
#include "ContactRoles.h"
#include "AudioDevice.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"

namespace ContactKeybinds
{
	static const FAction GActions[] = {
		{ TEXT("Forward"),   TEXT("Move forward"),         TEXT("Movement"), TEXT("W") },
		{ TEXT("Backward"),  TEXT("Move backward"),        TEXT("Movement"), TEXT("S") },
		{ TEXT("Left"),      TEXT("Move left"),            TEXT("Movement"), TEXT("A") },
		{ TEXT("Right"),     TEXT("Move right"),           TEXT("Movement"), TEXT("D") },
		{ TEXT("Sprint"),    TEXT("Sprint"),               TEXT("Movement"), TEXT("LeftShift") },
		{ TEXT("WalkToggle"),TEXT("Walk / run toggle"),    TEXT("Movement"), TEXT("X") },
		{ TEXT("Crouch"),    TEXT("Crouch"),               TEXT("Stance"),   TEXT("C") },
		{ TEXT("Kneel"),     TEXT("Kneel"),                TEXT("Stance"),   TEXT("V") },
		{ TEXT("Prone"),     TEXT("Prone"),                TEXT("Stance"),   TEXT("Z") },
		{ TEXT("Climb"),     TEXT("Vault / climb (facing a ledge or obstacle)"), TEXT("Movement"), TEXT("G") },
		{ TEXT("CarryToggle"), TEXT("Pick up / drop a casualty (drag)"), TEXT("Actions"), TEXT("H") },
		{ TEXT("CarryShoulder"), TEXT("Switch drag / shoulder carry"), TEXT("Actions"), TEXT("J") },
		{ TEXT("Loadout"), TEXT("Role, loadout and squad"), TEXT("Actions"), TEXT("L") },
		{ TEXT("Map"), TEXT("Tactical map (mark for teammates)"), TEXT("Actions"), TEXT("M") },
		{ TEXT("BuildMode"), TEXT("Build mode: place fortifications and supplies (costs Build points from a vehicle)"), TEXT("Actions"), TEXT("T") },
		{ TEXT("BuildNext"), TEXT("Next build piece"), TEXT("Actions"), TEXT("RightBracket") },
		{ TEXT("BuildPrev"), TEXT("Previous build piece"), TEXT("Actions"), TEXT("LeftBracket") },
		{ TEXT("Treat"), TEXT("Treat the nearest casualty (or yourself): tourniquet, dressing, morphine"), TEXT("Actions"), TEXT("N") },
		{ TEXT("LoadCasualty"), TEXT("Load the casualty you carry into a vehicle / unload one"), TEXT("Actions"), TEXT("U") },
		{ TEXT("SwitchSeat"), TEXT("Change to the next free seat of your vehicle"), TEXT("Vehicle"), TEXT("K") },
		{ TEXT("LeanLeft"),  TEXT("Lean left (round cover)"),  TEXT("Stance"), TEXT("Q") },
		{ TEXT("LeanRight"), TEXT("Lean right (round cover)"), TEXT("Stance"), TEXT("E") },
		{ TEXT("HoldBreath"), TEXT("Hold breath (steadies a shouldered weapon)"), TEXT("Weapon"), TEXT("LeftAlt") },
		{ TEXT("Fire"),      TEXT("Fire"),                 TEXT("Weapon"),   TEXT("LeftMouseButton") },
		{ TEXT("Aim"),       TEXT("Aim down sights"),      TEXT("Weapon"),   TEXT("RightMouseButton") },
		{ TEXT("Reload"),    TEXT("Reload"),               TEXT("Weapon"),   TEXT("R") },
		{ TEXT("Inspect"),   TEXT("Inspect weapon (check the magazine)"), TEXT("Weapon"), TEXT("Y") },
		{ TEXT("SightsUp"),   TEXT("Sights: set for a longer range"),  TEXT("Weapon"), TEXT("PageUp") },
		{ TEXT("SightsDown"), TEXT("Sights: set for a shorter range"), TEXT("Weapon"), TEXT("PageDown") },
		{ TEXT("Bipod"),      TEXT("Bipod down / up"),                 TEXT("Weapon"), TEXT("P") },
		{ TEXT("WeaponPrimary"), TEXT("Take out the main weapon"), TEXT("Weapon"), TEXT("One") },
		{ TEXT("WeaponSidearm"), TEXT("Take out the sidearm"),     TEXT("Weapon"), TEXT("Two") },
		{ TEXT("CycleGrenade"),  TEXT("Cycle grenade (frag / smoke / flash)"), TEXT("Weapon"), TEXT("Three") },
		{ TEXT("ThrowGrenade"),  TEXT("Throw grenade"),            TEXT("Weapon"), TEXT("Four") },
		{ TEXT("WeaponNext"),    TEXT("Next weapon"),              TEXT("Weapon"), TEXT("MouseScrollUp") },
		{ TEXT("Interact"),  TEXT("Interact / enter / exit vehicle"), TEXT("Actions"), TEXT("F") },
		{ TEXT("Talk"),      TEXT("Push to talk (radio)"), TEXT("Actions"),  TEXT("CapsLock") },
		{ TEXT("Voice"),     TEXT("Push to talk (nearby players)"), TEXT("Actions"), TEXT("B") },
		{ TEXT("Record"),    TEXT("Start / stop recording"), TEXT("Actions"), TEXT("F9") },
		{ TEXT("Debug"),     TEXT("Diagnostics overlay"),  TEXT("Actions"),  TEXT("F3") },
		{ TEXT("VehicleBrake"),     TEXT("Vehicle brake"),     TEXT("Vehicle"), TEXT("SpaceBar") },
		{ TEXT("VehicleHandbrake"), TEXT("Vehicle handbrake"), TEXT("Vehicle"), TEXT("LeftControl") },
		{ TEXT("FlyUp"),            TEXT("Right pedal (helicopter, when mouse-cyclic is off) / more power (aircraft)"), TEXT("Vehicle"), TEXT("E") },
		{ TEXT("FlyDown"),          TEXT("Left pedal (helicopter, when mouse-cyclic is off) / less power (aircraft)"), TEXT("Vehicle"), TEXT("Q") },
		{ TEXT("HeliCollectiveUp"),   TEXT("Helicopter: raise the collective (mouse-cyclic off; with mouse-cyclic use W)"), TEXT("Vehicle"), TEXT("R") },
		{ TEXT("HeliCollectiveDown"), TEXT("Helicopter: lower the collective (mouse-cyclic off; with mouse-cyclic use S)"), TEXT("Vehicle"), TEXT("F") },
		{ TEXT("HeliEngine"),         TEXT("Helicopter: start / stop the engine"), TEXT("Vehicle"), TEXT("I") },
	};

	TArrayView<const FAction> Actions() { return MakeArrayView(GActions); }

	FKey DefaultKey(FName Id)
	{
		for (const FAction& A : GActions) { if (Id == FName(A.Id)) { return FKey(FName(A.DefaultKey)); } }
		return FKey();
	}

	bool IsReservedKey(const FKey& Key)
	{
		return !Key.IsValid() || Key == EKeys::Escape || Key.IsAxis1D() || Key.IsAxis2D() || Key.IsAxis3D() || Key.IsGamepadKey();
	}

	FKey Resolve(const TArray<FString>& Overrides, FName Id)
	{
		for (const FString& E : Overrides)
		{
			FString Name, Key;
			if (E.Split(TEXT("="), &Name, &Key) && FName(*Name) == Id)
			{
				const FKey K(*Key);
				if (K.IsValid() && !IsReservedKey(K)) { return K; }
			}
		}
		return DefaultKey(Id);
	}
}

bool UContactUserSettings::SetKey(FName Id, const FKey& Key)
{
	if (ContactKeybinds::IsReservedKey(Key) || !ContactKeybinds::DefaultKey(Id).IsValid()) { return false; }
	const FKey Old = GetKey(Id);
	TMap<FName, FKey> Now;
	for (const ContactKeybinds::FAction& A : ContactKeybinds::Actions()) { Now.Add(FName(A.Id), GetKey(FName(A.Id))); }
	for (TPair<FName, FKey>& P : Now) { if (P.Key != Id && P.Value == Key) { P.Value = Old; } }   // someone else had it: swap
	Now[Id] = Key;
	KeyBindings.Reset();
	for (const ContactKeybinds::FAction& A : ContactKeybinds::Actions())
	{
		const FKey K = Now[FName(A.Id)];
		if (K != ContactKeybinds::DefaultKey(FName(A.Id))) { KeyBindings.Add(FString::Printf(TEXT("%s=%s"), A.Id, *K.ToString())); }
	}
	++KeyRevision;
	return true;
}

void UContactUserSettings::ResetKeys()
{
	KeyBindings.Reset();
	++KeyRevision;
}

UContactUserSettings* UContactUserSettings::Get()
{
	return GEngine ? Cast<UContactUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

bool UContactUserSettings::ClampValues()
{
	const float M = MouseSensitivity, V = MasterVolume; const int32 F = RecordingFps, Q = RecordingJpegQuality;
	MouseSensitivity = FMath::Clamp(FMath::IsFinite(MouseSensitivity) ? MouseSensitivity : 1.f, 0.1f, 4.f);
	MasterVolume = FMath::Clamp(FMath::IsFinite(MasterVolume) ? MasterVolume : 1.f, 0.f, 1.f);
	VoiceVolume = FMath::Clamp(FMath::IsFinite(VoiceVolume) ? VoiceVolume : 1.f, 0.f, 2.f);
	RecordingFps = FMath::Clamp(RecordingFps, 10, 60);
	EffectsQuality = FMath::Clamp(EffectsQuality, 0, 3);
	DynamicResolutionTargetFps = FMath::Clamp(DynamicResolutionTargetFps, 30, 144);
	RecordingJpegQuality = FMath::Clamp(RecordingJpegQuality, 40, 100);
	{
		auto Fix = [](float& V, float Lo, float Hi, float Fallback) { V = FMath::Clamp(FMath::IsFinite(V) ? V : Fallback, Lo, Hi); };
		Fix(HeliCyclicSensitivity, 0.2f, 3.f, 1.f); Fix(HeliPedalSensitivity, 0.2f, 3.f, 1.f); Fix(HeliMouseSensitivity, 0.2f, 4.f, 1.f);
		if (!FMath::IsFinite(HeliCyclicExpo) || HeliCyclicExpo < 0.f) { HeliCyclicExpo = -1.f; } else { HeliCyclicExpo = FMath::Min(HeliCyclicExpo, 1.f); }
		if (!FMath::IsFinite(HeliJoystickDeadzone) || HeliJoystickDeadzone < 0.f) { HeliJoystickDeadzone = -1.f; } else { HeliJoystickDeadzone = FMath::Min(HeliJoystickDeadzone, 0.5f); }
		HeliMouseCyclic = FMath::Clamp(HeliMouseCyclic, -1, 1);
	}
	const int32 Look = CameraLook, Fac = Faction;
	CameraLook = FMath::Clamp(CameraLook, 0, 2);
	Faction = ContactFactions::Sanitise(Faction);
	const FString OldRole = Role;
	{
		const EContactRole R = ContactRoles::FromId(Role, EContactRole::Rifleman);
		Role = ContactRoles::Get(ContactRoles::Get(R).bNeedsSquad ? EContactRole::Rifleman : R).Id.ToString();   // a saved file cannot hand out the leader's seat
	}
	return OldRole != Role || Fac != Faction || M != MouseSensitivity || V != MasterVolume || F != RecordingFps || Q != RecordingJpegQuality || Look != CameraLook;
}

void UContactUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	MouseSensitivity = 1.f; bInvertY = false; MasterVolume = 1.f; VoiceVolume = 1.f; bShowFps = false; EffectsQuality = 2; bDynamicResolution = true; bHitFeedback = false; DynamicResolutionTargetFps = 60; RecordingFps = 30; RecordingJpegQuality = 85; CameraLook = 1; Faction = 0; Role = TEXT("rifleman");
	HeliCyclicSensitivity = 1.f; HeliPedalSensitivity = 1.f; HeliMouseSensitivity = 1.f; HeliCyclicExpo = -1.f; HeliJoystickDeadzone = -1.f; HeliMouseCyclic = -1; bHeliInvertPitch = false;
	ResetKeys();
}

void UContactUserSettings::ApplyAudio() const
{
	if (GEngine)
	{
		if (FAudioDeviceHandle Device = GEngine->GetMainAudioDevice()) { Device->SetTransientPrimaryVolume(MasterVolume); }
	}
}

void UContactUserSettings::ApplyNonResolutionSettings()
{
	Super::ApplyNonResolutionSettings();
	ClampValues();
	ApplyAudio();
	if (IConsoleVariable* Look = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.CameraLook"))) { Look->Set(CameraLook); }
	if (IConsoleVariable* Fx = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.fx.quality"))) { Fx->Set(EffectsQuality, ECVF_SetByGameSetting); }
	// Dynamic resolution: the engine's own (a frame-time heuristic that moves the screen percentage); the budget is the target frame rate's frame time.
	// Editor play uses the same quality choices as a packaged game; skipping this left PIE on the old forced-high defaults.
	if (!IsRunningDedicatedServer())
	{
		auto Set = [](const TCHAR* Name, float V) { if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) { C->Set(V, ECVF_SetByGameSetting); } };
		Set(TEXT("r.DynamicRes.OperationMode"), bDynamicResolution ? 2.f : 0.f);
		Set(TEXT("r.DynamicRes.FrameTimeBudget"), 1000.f / FMath::Max(DynamicResolutionTargetFps, 30));
		Set(TEXT("r.DynamicRes.MinScreenPercentage"), 65.f);
		Set(TEXT("r.DynamicRes.MaxScreenPercentage"), 100.f);
		Set(TEXT("r.ScreenPercentage"), bDynamicResolution ? 88.f : 100.f);
		// The video menu's graphics quality chooses the cost: 0-1 Performance, 2 High, 3 Ultra Realism, 4 Cinematic.
		// Every level keeps the same materials, lighting model and camera; lower levels spend fewer samples on them.
		const int32 Overall = GetOverallScalabilityLevel();
		const int32 Level = Overall < 0 ? 0 : FMath::Clamp(Overall, 0, 4);
		const bool bPerformance = Level <= 1;
		const bool bUltra = Level >= 3;
		const bool bCine = Level >= 4;
		// Shadows stay on at every level; Performance spends fewer pages and rays so the saved Low preset is actually cheap.
		Set(TEXT("r.ShadowQuality"), bPerformance ? 2.f : 5.f);
		Set(TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), bCine ? -2.f : (bUltra ? -1.5f : (bPerformance ? 0.5f : -1.f)));
		Set(TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving"), bCine ? -2.f : (bUltra ? -1.5f : (bPerformance ? 0.5f : -1.f)));
		Set(TEXT("r.Shadow.Virtual.ResolutionLodBiasLocal"), bUltra ? -1.f : (bPerformance ? 1.f : -0.5f));
		Set(TEXT("r.Shadow.Virtual.ResolutionLodBiasLocalMoving"), bUltra ? -0.5f : (bPerformance ? 1.f : 0.f));
		Set(TEXT("r.Shadow.Virtual.MaxPhysicalPages"), bPerformance ? 1024.f : (bUltra ? 6144.f : 4096.f));
		Set(TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional"), bPerformance ? 2.f : (bUltra ? 12.f : 8.f));
		Set(TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional"), bPerformance ? 2.f : (bUltra ? 8.f : 8.f));
		Set(TEXT("r.ContactShadows"), bPerformance ? 0.f : 1.f);
		Set(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.NumProbesToTraceBudget"), bPerformance ? 60.f : (bCine ? 400.f : (bUltra ? 300.f : 200.f)));
		Set(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), bPerformance ? 48.f : (bCine ? 8.f : 16.f));
		Set(TEXT("r.Lumen.Reflections.Allow"), 1.f);
		Set(TEXT("r.Lumen.Reflections.DownsampleFactor"), bUltra ? 1.f : 2.f);
		Set(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace"), bCine ? 1.f : (bUltra ? 0.8f : 0.6f));
		Set(TEXT("r.Lumen.TranslucencyVolume.Enable"), bUltra ? 1.f : 0.f);
		Set(TEXT("r.Lumen.TranslucencyReflections.FrontLayer.Enable"), 1.f);
		Set(TEXT("r.ReflectionEnvironment"), 1.f);
		Set(TEXT("r.SSR.Quality"), bPerformance ? 1.f : (bUltra ? 4.f : 3.f));
		Set(TEXT("r.BloomQuality"), bPerformance ? 3.f : 4.f);
		Set(TEXT("r.Tonemapper.Sharpen"), 0.2f);
		Set(TEXT("r.VolumetricFog"), 1.f);
		Set(TEXT("r.VolumetricFog.GridPixelSize"), bPerformance ? 16.f : (bCine ? 4.f : 8.f));
		Set(TEXT("r.VolumetricFog.GridSizeZ"), bPerformance ? 64.f : 128.f);
		Set(TEXT("r.AmbientOcclusionLevels"), bPerformance ? 1.f : 2.f);
		Set(TEXT("r.AntiAliasingMethod"), 4.f);   // Temporal Super Resolution
		Set(TEXT("r.TSR.History.ScreenPercentage"), bUltra ? 200.f : 100.f);
		Set(TEXT("r.TemporalAA.Upsampling"), 1.f);
		Set(TEXT("r.Streaming.PoolSize"), bPerformance ? 1600.f : (bUltra ? 3000.f : 2400.f));
		Set(TEXT("r.Streaming.LimitPoolSizeToVRAM"), 1.f);
		Set(TEXT("r.MaxAnisotropy"), bPerformance ? 4.f : (Level == 2 ? 8.f : 16.f));
		Set(TEXT("contact.gfx.parallax"), bPerformance ? 0.f : 1.f);
	}
	if (IConsoleVariable* Stat = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.showfps"))) { Stat->Set(bShowFps ? 1 : 0); }
}

void UContactUserSettings::ApplySettings(bool bCheckForCommandLineOverrides)
{
	ClampValues();
	Super::ApplySettings(bCheckForCommandLineOverrides);
	ApplyAudio();
}
