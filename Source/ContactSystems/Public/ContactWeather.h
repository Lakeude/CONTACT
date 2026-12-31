// CONTACT - ContactSystems: sun position, time of day, weather state, and the lighting rig that shows it.
//
// ContactWeather::SunPosition is the NOAA general solar position approximation. The weather itself is a seeded Markov chain over
// five states with smooth transitions; wind, temperature, precipitation, visibility and ground wetness derive from it.
// What the weather does: it lights the scene (sun, sky, fog by visibility), makes rain or snow fall around the local camera
// (ContactPrecipitation), wets the ground (a material parameter collection read by the surface and terrain materials), flashes
// lightning in storms with thunder that arrives after distance / 343 m/s, and publishes the numbers other systems read.
// Not implemented: snow settling on the ground, splashes where drops land, rain on the lens.
// Other systems read wind (ballistics, cloth), temperature (physiology) and wetness from the published environment.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "ContactPrecipitation.h"
#include "ContactWeather.generated.h"

namespace ContactWeather
{
	struct FSolar { float ElevationDeg = 0.f; float AzimuthDeg = 0.f; float DeclinationDeg = 0.f; };
	/** LocalHours is clock time at UtcOffsetHours. Azimuth is clockwise from north. */
	CONTACTSYSTEMS_API FSolar SunPosition(float LatitudeDeg, float LongitudeDeg, int32 DayOfYear, float LocalHours, float UtcOffsetHours);
}

enum class EContactWeatherState : uint8 { Clear, PartlyCloudy, Overcast, Rain, Storm, Count };
CONTACTSYSTEMS_API const TCHAR* LexToString(EContactWeatherState State);

struct FContactEnvironment
{
	FVector WindMS = FVector::ZeroVector;     // direction the air moves toward, UE axes
	float TemperatureC = 15.f;
	float PressureHPa = 1013.f;
	float CloudCover = 0.f;                   // 0..1
	float PrecipitationMmPerHour = 0.f;
	float VisibilityM = 20000.f;
	float Wetness = 0.f;                      // ground wetness 0..1
	float SunElevationDeg = 45.f;
	float SunAzimuthDeg = 180.f;
	float HourOfDay = 12.f;
	EContactWeatherState State = EContactWeatherState::Clear;
};

struct FContactWeatherSettings
{
	int32 Seed = 1;
	float LatitudeDeg = 50.f;
	float LongitudeDeg = 10.f;
	float UtcOffsetHours = 1.f;
	int32 DayOfYear = 172;
	float StartHour = 9.f;
	float TimeScale = 60.f;                   // game seconds of day per real second (60 = a day in 24 minutes)
	float BaseTemperatureC = 14.f;
	float DiurnalAmplitudeC = 6.f;
	float StateChangeMinutes = 20.f;          // mean game minutes between state changes
	EContactWeatherState InitialState = EContactWeatherState::Clear;
};

class CONTACTSYSTEMS_API FContactWeatherModel
{
public:
	void Configure(const FContactWeatherSettings& InSettings);
	void Update(float RealDt);
	const FContactEnvironment& Get() const { return Env; }
	const FContactWeatherSettings& GetSettings() const { return Settings; }
	void ForceState(EContactWeatherState State) { Target = State; Env.State = State; }
	void SetHour(float Hour) { Env.HourOfDay = FMath::Fmod(Hour + 24.f, 24.f); Recompute(0.f); }

private:
	void Recompute(float Dt);
	FContactWeatherSettings Settings;
	FContactEnvironment Env;
	FRandomStream Random;
	EContactWeatherState Target = EContactWeatherState::Clear;
	float GameSecondsToChange = 0.f;
	double GameTimeS = 0.0;
	float WindPhase[3] = { 0, 0, 0 };
};

/** World-level access to the current environment (wind, temperature, wetness...). */
UCLASS()
class CONTACTSYSTEMS_API UContactEnvironmentSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UContactEnvironmentSubsystem* Get(const UWorld* World);
	const FContactEnvironment& GetEnvironment() const { return Current; }
	void Publish(const FContactEnvironment& Env) { Current = Env; }
private:
	FContactEnvironment Current;
};

UCLASS()
class CONTACTSYSTEMS_API AContactWeatherActor : public AActor
{
	GENERATED_BODY()

public:
	AContactWeatherActor();
	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaTime) override;

	FContactWeatherModel Model;
	FContactWeatherSettings Settings;
	/** Apply the model to the lights and fog. Called from Tick; public so tests can step it. */
	void ApplyToScene();

	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Sun;
	/** Moonlight after sunset, so the night stays readable instead of going pitch black. */
	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Moon;
	/** The visible moon: a sphere carrying NASA's 4096 x 2048 lunar colour map, moving across the night sky with the moonlight. */
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> MoonDisc;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> MoonMaterial;
	/** Direction from the camera toward the moon (unit vector). */
	FVector GetMoonDirection() const { return MoonDirection; }
	UProceduralMeshComponent* GetMoonDisc() const { return MoonDisc; }
	UPROPERTY() TObjectPtr<class USkyLightComponent> Sky;
	UPROPERTY() TObjectPtr<class UExponentialHeightFogComponent> Fog;
	UPROPERTY() TObjectPtr<class USkyAtmosphereComponent> Atmosphere;
	UPROPERTY() TObjectPtr<class UVolumetricCloudComponent> Clouds;

	// ---- precipitation, lightning, wet ground ----
	/** Brightness of the current lightning flash (0 when none). */
	float GetLightningFlash() const { return Flash; }
	/** A strike now, DistanceM away in direction BearingDeg. Lights the sky immediately and queues the thunder. Returns the seconds until it is heard. */
	float TriggerLightning(float DistanceM, float BearingDeg);
	int32 GetStrikeCount() const { return Strikes; }
	int32 GetThunderPlayedCount() const { return ThunderPlayed; }
	UDirectionalLightComponent* GetLightning() const { return Lightning; }
	UContactPrecipitationComponent* GetRain() const { return Rain; }
	UContactPrecipitationComponent* GetSnow() const { return Snow; }
	/** The local player's camera (what precipitation follows). False on a server or before a player exists. */
	bool GetLocalCamera(FVector& OutLocation) const;
	/** Build the rain and snow pools if this machine renders. Called from Tick; public so tests can call it. */
	void EnsurePrecipitation();

private:
	void TickLightning(float DeltaTime);
	void BuildMoonDisc();
	void UpdateMoon(const FContactEnvironment& Env, float Night);
	FVector MoonDirection = FVector(0.6, 0.3, 0.74);
	UPROPERTY() TObjectPtr<UContactPrecipitationComponent> Rain;
	UPROPERTY() TObjectPtr<UContactPrecipitationComponent> Snow;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Lightning;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollection> WeatherParams;
	bool bPrecipBuilt = false;
	float Flash = 0.f;
	float FlashAge = 99.f;
	float SecondsToStrike = 8.f;
	int32 Strikes = 0;
	int32 ThunderPlayed = 0;
	FRandomStream StrikeRandom;
	struct FThunder { double AtTime; float DistanceM; };
	TArray<FThunder> ThunderQueue;
};
