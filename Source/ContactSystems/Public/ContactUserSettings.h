// CONTACT - ContactSystems: player settings (saved in GameUserSettings.ini next to the engine's own video settings).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "InputCoreTypes.h"
#include "ContactUserSettings.generated.h"

/** The rebindable actions. Escape (pause) and the mouse look are fixed. */
namespace ContactKeybinds
{
	struct FAction { const TCHAR* Id; const TCHAR* Label; const TCHAR* Group; const TCHAR* DefaultKey; };
	CONTACTSYSTEMS_API TArrayView<const FAction> Actions();
	CONTACTSYSTEMS_API FKey DefaultKey(FName Id);
	/** Keys that may not be bound (they have fixed jobs). */
	CONTACTSYSTEMS_API bool IsReservedKey(const FKey& Key);
	/** The key an action uses given saved "Id=Key" overrides (the default when there is no valid override). */
	CONTACTSYSTEMS_API FKey Resolve(const TArray<FString>& Overrides, FName Id);
}

UCLASS(config = GameUserSettings, configdonotcheckdefaults)
class CONTACTSYSTEMS_API UContactUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	/** The active settings object (nullptr before the engine exists). */
	static UContactUserSettings* Get();

	/** Multiplier on mouse look. */
	UPROPERTY(Config) float MouseSensitivity = 1.0f;
	UPROPERTY(Config) bool bInvertY = false;
	/** 0..1; applied to the audio device. */
	UPROPERTY(Config) float MasterVolume = 1.0f;
	/** Other players' voices (proximity and radio), 0..2. */
	UPROPERTY(Config) float VoiceVolume = 1.0f;
	UPROPERTY(Config) bool bShowFps = false;
	/** Effects quality 0 (low) .. 3 (ultra): how many particles dust, smoke, fire and sparks make (contact.fx.quality). */
	UPROPERTY(Config) int32 EffectsQuality = 2;
	/** Lowers the render resolution whenever the frame time goes over the budget below, and raises it again when there is room. */
	UPROPERTY(Config) bool bDynamicResolution = true;
	/** A small marker when your round lands on a person, and a red flash with an arrow toward where a hit on you came from. Off = a screen with no feedback at all. */
	UPROPERTY(Config) bool bHitFeedback = false;
	/** The frame rate dynamic resolution aims for. */
	UPROPERTY(Config) int32 DynamicResolutionTargetFps = 60;
	/** Video recording (F9): frames per second and JPEG quality. */
	UPROPERTY(Config) int32 RecordingFps = 30;
	UPROPERTY(Config) int32 RecordingJpegQuality = 85;

	/** Chest-camera picture: 0 = clean (default), 1 = natural (very faint grain), 2 = footage (sensor noise + codec blocks). Drives contact.CameraLook. */
	UPROPERTY(Config) int32 CameraLook = 0;

	/** The country the player fights for (index into ContactFactions). Decides uniform, flag patch and which end of a map they start on. */
	UPROPERTY(Config) int32 Faction = 0;
	/** The role last picked (id from ContactRoles, e.g. "medic"). Never "squad_leader" on its own: that is only granted by making a squad. */
	UPROPERTY(Config) FString Role = TEXT("rifleman");

	/** Helicopter controls on top of Config/ContactFlight.ini (which holds the defaults and every flight value). Negative = use the file's value. */
	UPROPERTY(Config) float HeliCyclicSensitivity = 1.f;
	UPROPERTY(Config) float HeliPedalSensitivity = 1.f;
	UPROPERTY(Config) float HeliMouseSensitivity = 1.f;
	UPROPERTY(Config) float HeliCyclicExpo = -1.f;
	UPROPERTY(Config) float HeliJoystickDeadzone = -1.f;
	/** -1 = the file's choice, 0 = mouse looks round, 1 = mouse is the cyclic stick. */
	UPROPERTY(Config) int32 HeliMouseCyclic = 1;   // mouse steers the cyclic; WASD is collective (W/S) and pedals (A/D)
	UPROPERTY(Config) bool bHeliInvertPitch = false;

	/** Saved key overrides, "ActionId=KeyName". Anything not listed uses ContactKeybinds::DefaultKey. */
	UPROPERTY(Config) TArray<FString> KeyBindings;
	/** Bumped whenever a binding changes so live controllers can rebuild their input mapping. Not saved. */
	uint32 KeyRevision = 0;

	/** The key bound to an action. */
	FKey GetKey(FName Id) const { return ContactKeybinds::Resolve(KeyBindings, Id); }
	/** Bind a key. If another action already uses it the two swap keys. Returns false for a reserved/invalid key or unknown action. */
	bool SetKey(FName Id, const FKey& Key);
	void ResetKeys();

	/** Pull every value back into its legal range. Returns true if anything had to change. */
	bool ClampValues();
	virtual void SetToDefaults() override;
	virtual void ApplySettings(bool bCheckForCommandLineOverrides) override;
	virtual void ApplyNonResolutionSettings() override;
	/** Push the volume to the audio device. */
	void ApplyAudio() const;
};
