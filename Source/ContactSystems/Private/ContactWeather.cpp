// CONTACT - ContactSystems: weather

#include "ContactWeather.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Materials/MaterialInterface.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/World.h"
#include "ContactAudio.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace ContactWeather
{
	FSolar SunPosition(float Lat, float Lon, int32 Day, float Hour, float Utc)
	{
		const double Gamma = 2.0 * PI / 365.0 * (Day - 1 + (Hour - 12.0) / 24.0);
		const double EqTime = 229.18 * (0.000075 + 0.001868 * FMath::Cos(Gamma) - 0.032077 * FMath::Sin(Gamma) - 0.014615 * FMath::Cos(2 * Gamma) - 0.040849 * FMath::Sin(2 * Gamma));
		const double Decl = 0.006918 - 0.399912 * FMath::Cos(Gamma) + 0.070257 * FMath::Sin(Gamma) - 0.006758 * FMath::Cos(2 * Gamma) + 0.000907 * FMath::Sin(2 * Gamma)
			- 0.002697 * FMath::Cos(3 * Gamma) + 0.00148 * FMath::Sin(3 * Gamma);
		const double TimeOffset = EqTime + 4.0 * Lon - 60.0 * Utc;
		const double TrueSolarMin = Hour * 60.0 + TimeOffset;
		const double HourAngle = FMath::DegreesToRadians(TrueSolarMin / 4.0 - 180.0);
		const double LatR = FMath::DegreesToRadians(Lat);
		const double CosZen = FMath::Clamp(FMath::Sin(LatR) * FMath::Sin(Decl) + FMath::Cos(LatR) * FMath::Cos(Decl) * FMath::Cos(HourAngle), -1.0, 1.0);
		const double Zen = FMath::Acos(CosZen);
		FSolar S;
		S.ElevationDeg = static_cast<float>(90.0 - FMath::RadiansToDegrees(Zen));
		S.DeclinationDeg = static_cast<float>(FMath::RadiansToDegrees(Decl));
		// Azimuth from north, clockwise.
		const double SinZen = FMath::Sin(Zen);
		double Az = 0.0;
		if (SinZen > 1e-6)
		{
			const double CosAz = FMath::Clamp((FMath::Sin(Decl) - FMath::Sin(LatR) * CosZen) / (FMath::Cos(LatR) * SinZen), -1.0, 1.0);
			Az = FMath::RadiansToDegrees(FMath::Acos(CosAz));
			if (HourAngle > 0.0) { Az = 360.0 - Az; }
		}
		S.AzimuthDeg = static_cast<float>(Az);
		return S;
	}
}

const TCHAR* LexToString(EContactWeatherState State)
{
	switch (State)
	{
	case EContactWeatherState::Clear: return TEXT("Clear");
	case EContactWeatherState::PartlyCloudy: return TEXT("PartlyCloudy");
	case EContactWeatherState::Overcast: return TEXT("Overcast");
	case EContactWeatherState::Rain: return TEXT("Rain");
	case EContactWeatherState::Storm: return TEXT("Storm");
	default: return TEXT("?");
	}
}

namespace
{
	struct FStateTargets { float Cloud, PrecipMmH, VisibilityM, WindScale, TempDelta; };
	FStateTargets TargetsOf(EContactWeatherState S)
	{
		switch (S)
		{
		case EContactWeatherState::Clear: return { 0.08f, 0.f, 24000.f, 1.0f, 0.f };
		case EContactWeatherState::PartlyCloudy: return { 0.45f, 0.f, 18000.f, 1.2f, -0.5f };
		case EContactWeatherState::Overcast: return { 0.92f, 0.f, 9000.f, 1.4f, -1.5f };
		case EContactWeatherState::Rain: return { 0.97f, 4.f, 4500.f, 1.8f, -3.f };
		default: return { 1.f, 18.f, 1500.f, 3.2f, -5.f };
		}
	}
	// Markov transitions (rows sum to 1): weather changes gradually, not randomly teleporting between extremes.
	const float Transition[5][5] =
	{
		{ 0.60f, 0.35f, 0.05f, 0.00f, 0.00f },
		{ 0.25f, 0.40f, 0.30f, 0.05f, 0.00f },
		{ 0.05f, 0.25f, 0.40f, 0.28f, 0.02f },
		{ 0.00f, 0.10f, 0.40f, 0.40f, 0.10f },
		{ 0.00f, 0.00f, 0.25f, 0.55f, 0.20f },
	};
}

void FContactWeatherModel::Configure(const FContactWeatherSettings& InSettings)
{
	Settings = InSettings;
	Random.Initialize(Settings.Seed);
	GameTimeS = 0.0;
	Env = FContactEnvironment();
	Env.State = Settings.InitialState;
	Target = Settings.InitialState;
	const FStateTargets T = TargetsOf(Target);
	Env.CloudCover = T.Cloud;
	Env.PrecipitationMmPerHour = T.PrecipMmH;
	Env.VisibilityM = T.VisibilityM;
	Env.HourOfDay = Settings.StartHour;
	GameSecondsToChange = Settings.StateChangeMinutes * 60.f * (0.5f + Random.FRand());
	for (float& P : WindPhase) { P = Random.FRand() * 2.f * PI; }
	Recompute(0.f);
}

void FContactWeatherModel::Update(float RealDt)
{
	const float Dt = RealDt * Settings.TimeScale; // game seconds
	GameTimeS += Dt;
	Env.HourOfDay = FMath::Fmod(Env.HourOfDay + Dt / 3600.f, 24.f);

	GameSecondsToChange -= Dt;
	if (GameSecondsToChange <= 0.f)
	{
		const float R = Random.FRand();
		float Acc = 0.f;
		for (int32 To = 0; To < 5; ++To)
		{
			Acc += Transition[static_cast<int32>(Target)][To];
			if (R <= Acc) { Target = static_cast<EContactWeatherState>(To); break; }
		}
		GameSecondsToChange = Settings.StateChangeMinutes * 60.f * (0.5f + Random.FRand());
	}
	Recompute(Dt);
}

void FContactWeatherModel::Recompute(float Dt)
{
	const FStateTargets T = TargetsOf(Target);
	// Relax toward the target over about ten game minutes.
	const float K = Dt > 0.f ? 1.f - FMath::Exp(-Dt / 600.f) : 1.f;
	Env.CloudCover += (T.Cloud - Env.CloudCover) * K;
	Env.PrecipitationMmPerHour += (T.PrecipMmH - Env.PrecipitationMmPerHour) * K;
	Env.VisibilityM += (T.VisibilityM - Env.VisibilityM) * K;
	Env.State = Target;

	// Wind: a slowly rotating mean plus gusts that are the sum of three incommensurate sines.
	const float t = static_cast<float>(GameTimeS);
	const float Mean = 3.2f * T.WindScale;
	const float Gust = 1.0f + 0.35f * FMath::Sin(t / 37.f + WindPhase[0]) + 0.2f * FMath::Sin(t / 11.f + WindPhase[1]) + 0.1f * FMath::Sin(t / 4.3f + WindPhase[2]);
	const float Dir = FMath::DegreesToRadians(110.f + 60.f * FMath::Sin(t / 5400.f + WindPhase[1]));
	Env.WindMS = FVector(FMath::Cos(Dir), FMath::Sin(Dir), 0.f) * Mean * Gust;

	// Temperature: diurnal cycle peaking mid-afternoon, offset by the weather.
	Env.TemperatureC = Settings.BaseTemperatureC + Settings.DiurnalAmplitudeC * FMath::Sin(2.f * PI * (Env.HourOfDay - 9.f) / 24.f) + T.TempDelta;

	// Ground wetness accumulates in rain and dries slowly.
	Env.Wetness = FMath::Clamp(Env.Wetness + Env.PrecipitationMmPerHour * Dt / 3600.f * 0.25f - Dt / 5400.f * (Env.PrecipitationMmPerHour < 0.3f ? 1.f : 0.f), 0.f, 1.f);

	const ContactWeather::FSolar Sun = ContactWeather::SunPosition(Settings.LatitudeDeg, Settings.LongitudeDeg, Settings.DayOfYear, Env.HourOfDay, Settings.UtcOffsetHours);
	Env.SunElevationDeg = Sun.ElevationDeg;
	Env.SunAzimuthDeg = Sun.AzimuthDeg;
}

// ---------------------------------------------------------------------------------------------------------------------

UContactEnvironmentSubsystem* UContactEnvironmentSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactEnvironmentSubsystem>() : nullptr;
}

AContactWeatherActor::AContactWeatherActor()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Sun->SetupAttachment(Root);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetAtmosphereSunLight(true);
	Sun->SetCastShadows(true);
	Sun->SetIntensity(10.f);

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphere"));
	Atmosphere->SetupAttachment(Root);

	Clouds = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("VolumetricClouds"));
	Clouds->SetupAttachment(Root);
	{
		static ConstructorHelpers::FObjectFinder<UMaterialInterface> CloudMat(TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst"));
		if (CloudMat.Succeeded()) { Clouds->SetMaterial(CloudMat.Object); }
	}

	Sky = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	Sky->SetupAttachment(Root);
	Sky->SetMobility(EComponentMobility::Movable);
	Sky->bRealTimeCapture = true;
	Sky->SourceType = SLS_CapturedScene;

	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Fog->SetupAttachment(Root);
	Fog->SetFogDensity(0.004f);
	// Light shafts through trees and between buildings, and haze that thins with height like real air does.
	Fog->SetVolumetricFog(true);
	Fog->SetVolumetricFogScatteringDistribution(0.4f);
	Fog->SetVolumetricFogDistance(9000.f);
	Fog->SetFogHeightFalloff(0.10f);
	Sun->SetVolumetricScatteringIntensity(1.4f);
	Sun->SetLightSourceAngle(0.5357f);   // the real angular size of the sun: shadows soften with distance from the caster

	// Lightning: a second, bluish directional light that only exists as a brief flash. It never casts shadows (a 0.1 s shadow pop looks wrong).
	Lightning = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Lightning"));
	Lightning->SetupAttachment(Root);
	Lightning->SetMobility(EComponentMobility::Movable);
	Lightning->SetCastShadows(false);
	Lightning->SetAtmosphereSunLight(false);
	Lightning->SetLightColor(FColor(205, 220, 255));
	Lightning->SetIntensity(0.f);
}

void AContactWeatherActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	// Command line (dev captures and server operators): -ContactWeather=Clear|PartlyCloudy|Overcast|Rain|Storm  -ContactWeatherTemp=<C>  -ContactWeatherHour=<0..24>  -ContactWeatherSeed=<n>
	{
		FString Name; float Value = 0.f; int32 Seed = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeather="), Name))
		{
			for (int32 i = 0; i < static_cast<int32>(EContactWeatherState::Count); ++i)
			{
				if (Name.Equals(LexToString(static_cast<EContactWeatherState>(i)), ESearchCase::IgnoreCase)) { Settings.InitialState = static_cast<EContactWeatherState>(i); }
			}
		}
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeatherTemp="), Value)) { Settings.BaseTemperatureC = Value; }
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeatherHour="), Value)) { Settings.StartHour = Value; }
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeatherSeed="), Seed)) { Settings.Seed = Seed; }
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactWeatherHold"))) { Settings.StateChangeMinutes = 100000.f; }
	}
	Model.Configure(Settings);
	StrikeRandom.Initialize(Settings.Seed * 31 + 7);
	ApplyToScene();
}

void AContactWeatherActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	Model.Update(DeltaTime);
	ApplyToScene();
	TickLightning(DeltaTime);
	if (GetNetMode() != NM_DedicatedServer)
	{
		EnsurePrecipitation();
		FVector Camera;
		if (GetLocalCamera(Camera))
		{
			if (Rain) { Rain->Update(Camera, Model.Get()); }
			if (Snow) { Snow->Update(Camera, Model.Get()); }
		}
	}
}

void AContactWeatherActor::ApplyToScene()
{
	const FContactEnvironment& Env = Model.Get();
	if (UContactEnvironmentSubsystem* Sub = UContactEnvironmentSubsystem::Get(GetWorld()))
	{
		Sub->Publish(Env);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // the server needs the numbers, not the lights
	}
	// The sun's direction of travel: from the sun toward the ground. Azimuth is clockwise from north (+X is north in this project).
	const FRotator SunRot(-Env.SunElevationDeg, Env.SunAzimuthDeg + 180.f, 0.f);
	Sun->SetWorldRotation(SunRot);
	const float Elev = FMath::Max(Env.SunElevationDeg, 0.f);
	const float DaylightFactor = FMath::Clamp(Elev / 12.f, 0.f, 1.f);
	Sun->SetIntensity(10.f * DaylightFactor * FMath::Lerp(1.f, 0.3f, Env.CloudCover));
	Sun->SetLightColor(FLinearColor::LerpUsingHSV(FLinearColor(1.f, 0.62f, 0.38f), FLinearColor(1.f, 0.97f, 0.92f), FMath::Clamp(Elev / 25.f, 0.f, 1.f)).ToFColor(true));
	Sky->SetIntensity(FMath::Lerp(0.05f, 1.f, DaylightFactor) * FMath::Lerp(1.f, 1.1f, Env.CloudCover)); // overcast skies are bright and shadowless: the dome carries the light the sun loses
	// Koschmieder: extinction coefficient ~ 3.912 / visibility; exponential-height fog density is per cm.
	Fog->SetFogDensity(FMath::Clamp(3.912f / FMath::Max(Env.VisibilityM, 200.f) / 100.f, 0.0002f, 0.02f));

	// Wet ground: the surface and terrain materials darken and gloss up by this amount.
	if (!WeatherParams) { WeatherParams = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_ContactWeather.MPC_ContactWeather"), nullptr, LOAD_NoWarn); }
	if (WeatherParams && GetWorld())
	{
		if (UMaterialParameterCollectionInstance* Inst = GetWorld()->GetParameterCollectionInstance(WeatherParams))
		{
			Inst->SetScalarParameterValue(TEXT("Wetness"), Env.Wetness);
		}
	}
}

bool AContactWeatherActor::GetLocalCamera(FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	if (!World || GetNetMode() == NM_DedicatedServer) { return false; }
	const APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->IsLocalController()) { return false; }
	FRotator Unused;
	PC->GetPlayerViewPoint(OutLocation, Unused);
	return true;
}

void AContactWeatherActor::EnsurePrecipitation()
{
	if (GetNetMode() == NM_DedicatedServer) { return; }
	// Build a pool only when its kind of weather first falls; clear skies cost nothing.
	const ContactPrecip::EKind Kind = ContactPrecip::KindFor(Model.Get());
	auto Make = [this](ContactPrecip::EKind K, const TCHAR* Name) -> UContactPrecipitationComponent*
	{
		UContactPrecipitationComponent* C = NewObject<UContactPrecipitationComponent>(this, Name);
		C->SetupAttachment(GetRootComponent());
		C->RegisterComponent();
		C->Build(K);
		return C;
	};
	if (Kind == ContactPrecip::EKind::Rain && !Rain) { Rain = Make(Kind, TEXT("Rain")); }
	if (Kind == ContactPrecip::EKind::Snow && !Snow) { Snow = Make(Kind, TEXT("Snow")); }
}

float AContactWeatherActor::TriggerLightning(float DistanceM, float BearingDeg)
{
	++Strikes;
	FlashAge = 0.f;
	if (GetNetMode() != NM_DedicatedServer && Lightning)
	{
		// Light arrives from the strike's direction, coming down from above the horizon.
		Lightning->SetWorldRotation(FRotator(-35.f, BearingDeg + 180.f, 0.f));
	}
	const float Delay = DistanceM / 343.f;   // the flash is instant; the sound travels
	if (GetNetMode() != NM_DedicatedServer && GetWorld())
	{
		ThunderQueue.Add({ GetWorld()->GetTimeSeconds() + Delay, DistanceM });
	}
	return Delay;
}

void AContactWeatherActor::TickLightning(float DeltaTime)
{
	const FContactEnvironment& Env = Model.Get();
	if (Env.State == EContactWeatherState::Storm && Env.PrecipitationMmPerHour > 8.f)
	{
		SecondsToStrike -= DeltaTime;
		if (SecondsToStrike <= 0.f)
		{
			TriggerLightning(StrikeRandom.FRandRange(600.f, 6000.f), StrikeRandom.FRandRange(0.f, 360.f));
			SecondsToStrike = StrikeRandom.FRandRange(4.f, 18.f);
		}
	}
	// Flash shape: a hard flash, a short dark gap, then a softer re-strike (what the eye sees as flicker).
	FlashAge += DeltaTime;
	const float T = FlashAge;
	Flash = T < 0.12f ? FMath::Exp(-T / 0.05f) : ((T > 0.16f && T < 0.45f) ? 0.8f * FMath::Exp(-(T - 0.16f) / 0.07f) : 0.f);
	if (Lightning && GetNetMode() != NM_DedicatedServer) { Lightning->SetIntensity(14.f * Flash); }

	// Thunder: heard when the sound has crossed the distance.
	if (UWorld* World = GetWorld())
	{
		for (int32 i = ThunderQueue.Num() - 1; i >= 0; --i)
		{
			if (World->GetTimeSeconds() >= ThunderQueue[i].AtTime)
			{
				const float Volume = FMath::Clamp(1.15f - ThunderQueue[i].DistanceM / 7000.f, 0.3f, 1.f);
				if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World)) { Audio->PlayUI(ContactAudio::ESound::Thunder, Volume); }
				++ThunderPlayed;
				ThunderQueue.RemoveAtSwap(i);
			}
		}
	}
}