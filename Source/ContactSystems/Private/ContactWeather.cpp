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
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "HAL/IConsoleManager.h"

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

	// Moonlight: the second atmosphere light, so the night sky keeps a faint blue glow and the ground stays visible.
	Moon = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Moon"));
	Moon->SetupAttachment(Root);
	Moon->SetMobility(EComponentMobility::Movable);
	Moon->SetAtmosphereSunLight(true);    // moonlight scatters in the atmosphere, so the night sky keeps a faint glow instead of turning pure black
	Moon->SetAtmosphereSunLightIndex(1);
	Moon->SetCastShadows(true);
	Moon->SetLightColor(FColor(170, 190, 255));
	Moon->SetIntensity(0.f);
	Moon->SetLightSourceAngle(0.5f);
	Moon->SetWorldRotation(FRotator(-48.f, 35.f, 0.f));

	// Lightning: a second, bluish directional light that only exists as a brief flash. It never casts shadows (a 0.1 s shadow pop looks wrong).
	Lightning = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Lightning"));
	Lightning->SetupAttachment(Root);
	Lightning->SetMobility(EComponentMobility::Movable);
	Lightning->SetCastShadows(false);
	Lightning->SetAtmosphereSunLight(false);
	Lightning->SetLightColor(FColor(205, 220, 255));
	Lightning->SetIntensity(0.f);
}

static TAutoConsoleVariable<int32> CVarParallax(
	TEXT("contact.gfx.parallax"), 1,
	TEXT("1 = parallax occlusion mapping on surfaces (High and above), 0 = off (Performance)."), ECVF_Scalability);

static TAutoConsoleVariable<float> CVarNightAmount(
	TEXT("contact.NightAmount"), 0.f,
	TEXT("0 in daylight, 1 at full night. Written by the weather; the chest camera uses it to limit night exposure."), ECVF_Default);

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
	// Night begins as the sun drops through the horizon and is complete a few degrees below it.
	const float Night = 1.f - FMath::Clamp((Env.SunElevationDeg + 6.f) / 8.f, 0.f, 1.f);
	UpdateMoon(Env, Night);
	Sky->SetIntensity(FMath::Lerp(FMath::Lerp(0.05f, 0.22f, Night), 1.f, DaylightFactor) * FMath::Lerp(1.f, 1.1f, Env.CloudCover)); // overcast skies are bright and shadowless: the dome carries the light the sun loses
	// Koschmieder: extinction coefficient ~ 3.912 / visibility; exponential-height fog density is per cm.
	Fog->SetFogDensity(FMath::Clamp(3.912f / FMath::Max(Env.VisibilityM, 200.f) / 100.f, 0.0002f, 0.02f));

	// Wet ground: the surface and terrain materials darken and gloss up by this amount.
	if (!WeatherParams) { WeatherParams = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_ContactWeather.MPC_ContactWeather"), nullptr, LOAD_NoWarn); }
	if (WeatherParams && GetWorld())
	{
		if (UMaterialParameterCollectionInstance* Inst = GetWorld()->GetParameterCollectionInstance(WeatherParams))
		{
			Inst->SetScalarParameterValue(TEXT("Wetness"), Env.Wetness);
			// Parallax occlusion mapping is switched off by the Performance graphics levels.
			Inst->SetScalarParameterValue(TEXT("Parallax"), CVarParallax.GetValueOnGameThread() > 0 ? 1.f : 0.f);
		}
	}

	// Contact shadows tie objects and characters to the ground where shadow-map resolution runs out.
	Sun->ContactShadowLength = 0.04f;
	Moon->ContactShadowLength = 0.04f;
	// Airborne moisture and dust scatter the sun and moon into the volumetric fog, more so in rain and haze.
	const float Haze = FMath::Clamp(1.f - (Env.VisibilityM - 1000.f) / 20000.f, 0.f, 1.f);
	Sun->SetVolumetricScatteringIntensity(FMath::Lerp(1.1f, 2.2f, FMath::Max(Haze, Env.Wetness * 0.6f)));
	Moon->SetVolumetricScatteringIntensity(0.6f);
	Fog->SetVolumetricFogAlbedo(FColor(235, 238, 242));

	// The chest camera reads this to keep night exposure from lifting the scene to daylight brightness.
	if (IConsoleVariable* NightVar = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.NightAmount")))
	{
		NightVar->Set(Night, ECVF_SetByCode);
	}
}

void AContactWeatherActor::BuildMoonDisc()
{
	if (MoonDisc || GetNetMode() == NM_DedicatedServer) { return; }
	MoonDisc = NewObject<UProceduralMeshComponent>(this, TEXT("MoonDisc"));
	MoonDisc->SetupAttachment(GetRootComponent());
	MoonDisc->SetMobility(EComponentMobility::Movable);
	MoonDisc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MoonDisc->SetCastShadow(false);
	MoonDisc->bUseAttachParentBound = false;
	MoonDisc->RegisterComponent();

	// A UV sphere mapped with the equirectangular 4096 x 2048 lunar map: longitude around U, latitude along V.
	constexpr int32 Rings = 48;
	constexpr int32 Segments = 96;
	constexpr double Radius = 17500.0;   // about 4 degrees across at 5 km, large enough for the 4K surface detail to read
	TArray<FVector> V, N;
	TArray<FVector2D> UV;
	TArray<int32> Tri;
	TArray<FLinearColor> Colors;
	for (int32 r = 0; r <= Rings; ++r)
	{
		const double Lat = PI * (static_cast<double>(r) / Rings - 0.5);
		for (int32 s = 0; s <= Segments; ++s)
		{
			const double Lon = 2.0 * PI * static_cast<double>(s) / Segments;
			const FVector Dir(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
			V.Add(Dir * Radius);
			N.Add(Dir);
			UV.Add(FVector2D(static_cast<double>(s) / Segments, 1.0 - static_cast<double>(r) / Rings));
			Colors.Add(FLinearColor::White);
		}
	}
	for (int32 r = 0; r < Rings; ++r)
	{
		for (int32 s = 0; s < Segments; ++s)
		{
			const int32 A = r * (Segments + 1) + s;
			const int32 B = A + Segments + 1;
			Tri.Append({ A, B, A + 1, A + 1, B, B + 1 });
		}
	}
	MoonDisc->CreateMeshSection_LinearColor(0, V, Tri, N, UV, Colors, TArray<FProcMeshTangent>(), false);
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_ContactMoon.M_ContactMoon"), nullptr, LOAD_NoWarn))
	{
		MoonMaterial = UMaterialInstanceDynamic::Create(Base, this);
		MoonDisc->SetMaterial(0, MoonMaterial);
	}
	MoonDisc->SetVisibility(false);
}

void AContactWeatherActor::UpdateMoon(const FContactEnvironment& Env, float Night)
{
	// A full moon stands opposite the sun: it rises as the sun sets and crosses the sky through the night.
	const double Az = FMath::DegreesToRadians(static_cast<double>(Env.SunAzimuthDeg));
	const double El = FMath::DegreesToRadians(static_cast<double>(Env.SunElevationDeg));
	const FVector ToSun(FMath::Cos(El) * FMath::Cos(Az), FMath::Cos(El) * FMath::Sin(Az), FMath::Sin(El));
	MoonDirection = -ToSun;

	if (Moon)
	{
		// Moonlight comes from where the moon is, so shadows on the ground point away from the visible moon.
		Moon->SetWorldRotation((-MoonDirection).Rotation());
		const float Above = FMath::Clamp(static_cast<float>(MoonDirection.Z) * 4.f, 0.f, 1.f);
		// Moonlight is weak, but strong enough that the ground, buildings and silhouettes keep readable shape under it.
		Moon->SetIntensity(0.32f * Night * Above * FMath::Lerp(1.f, 0.45f, Env.CloudCover));
	}

	if (!MoonDisc) { BuildMoonDisc(); }
	if (!MoonDisc) { return; }
	FVector Camera = FVector::ZeroVector;
	GetLocalCamera(Camera);
	constexpr double Distance = 500000.0;
	MoonDisc->SetWorldLocation(Camera + MoonDirection * Distance);
	// Turn the near side of the lunar map toward the camera.
	MoonDisc->SetWorldRotation((-MoonDirection).Rotation());
	const bool bVisible = Night > 0.02f && MoonDirection.Z > -0.03;
	MoonDisc->SetVisibility(bVisible);
	if (MoonMaterial)
	{
		const float Clear = FMath::Lerp(1.f, 0.35f, Env.CloudCover);
		MoonMaterial->SetScalarParameterValue(TEXT("Brightness"), 0.09f * Night * Clear);
		// Lit from the side opposite the moon, which is where the sun is: the face toward the camera is fully lit.
		MoonMaterial->SetVectorParameterValue(TEXT("SunDir"), FLinearColor(ToSun.X, ToSun.Y, ToSun.Z, 0.f));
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