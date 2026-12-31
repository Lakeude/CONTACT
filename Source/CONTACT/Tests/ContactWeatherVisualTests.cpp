// CONTACT - tests: what the weather looks like and does to the ground: rain/snow, lightning and thunder, wet surfaces.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactWeather.h"
#include "ContactPrecipitation.h"
#include "Components/DirectionalLightComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Engine/World.h"

#define ContactWVFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	FContactEnvironment EnvFor(EContactWeatherState State, float TempC, float MmH, const FVector& WindMS = FVector::ZeroVector)
	{
		FContactEnvironment E;
		E.State = State; E.TemperatureC = TempC; E.PrecipitationMmPerHour = MmH; E.WindMS = WindMS;
		return E;
	}

	AContactWeatherActor* SpawnWeather(FContactTestWorld& T, EContactWeatherState State, float BaseTempC = 14.f, float TimeScale = 60.f)
	{
		AContactWeatherActor* W = T.World->SpawnActorDeferred<AContactWeatherActor>(AContactWeatherActor::StaticClass(), FTransform::Identity);
		W->Settings.InitialState = State;
		W->Settings.BaseTemperatureC = BaseTempC;
		W->Settings.TimeScale = TimeScale;
		W->Settings.StartHour = 12.f;
		W->Settings.StateChangeMinutes = 100000.f;   // the weather stays what the test asked for
		W->FinishSpawning(FTransform::Identity);
		return W;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPrecipRulesTest, "Contact.Weather.PrecipitationFollowsTheWeatherAndTemperature", ContactWVFlags)
bool FContactPrecipRulesTest::RunTest(const FString& Parameters)
{
	using namespace ContactPrecip;
	using EKind = ContactPrecip::EKind;   // ContactVehicles has an EKind too, and both are in scope here
	const FContactEnvironment Clear = EnvFor(EContactWeatherState::Clear, 15.f, 0.f);
	const FContactEnvironment Rain = EnvFor(EContactWeatherState::Rain, 12.f, 4.f);
	const FContactEnvironment Storm = EnvFor(EContactWeatherState::Storm, 10.f, 18.f);
	const FContactEnvironment Cold = EnvFor(EContactWeatherState::Rain, -4.f, 4.f);

	TestTrue(TEXT("dry weather: nothing falls"), KindFor(Clear) == EKind::None && IntensityFor(Clear) == 0.f);
	TestTrue(TEXT("rain at 12 C is rain"), KindFor(Rain) == EKind::Rain);
	TestTrue(TEXT("precipitation at -4 C is snow"), KindFor(Cold) == EKind::Snow);
	TestTrue(TEXT("a storm is denser than steady rain, which is denser than nothing"), IntensityFor(Storm) > IntensityFor(Rain) && IntensityFor(Rain) > 0.3f && IntensityFor(Storm) <= 1.f);
	TestTrue(TEXT("the same rate looks equally dense as rain or snow"), FMath::IsNearlyEqual(IntensityFor(Rain), IntensityFor(Cold)));
	TestTrue(TEXT("rain falls much faster than snow (about 9 m/s against 1.2 m/s)"), FallSpeedCmS(EKind::Rain) > 5.f * FallSpeedCmS(EKind::Snow));

	const FContactEnvironment Windy = EnvFor(EContactWeatherState::Rain, 12.f, 4.f, FVector(10.f, 0.f, 0.f));
	const FVector RainDrift = DriftCmS(EKind::Rain, Windy), SnowDrift = DriftCmS(EKind::Snow, Windy);
	TestTrue(TEXT("rain leans with the wind"), RainDrift.X > 100.f && FMath::IsNearlyZero(RainDrift.Y) && FMath::IsNearlyZero(RainDrift.Z));
	TestTrue(TEXT("snow is carried by the wind more than rain"), SnowDrift.X > RainDrift.X);
	TestTrue(TEXT("no wind, no lean"), DriftCmS(EKind::Rain, Rain).IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPrecipActorTest, "Contact.Weather.RainAndSnowAreBuiltOnlyWhenTheyFallAndFollowTheCamera", ContactWVFlags)
bool FContactPrecipActorTest::RunTest(const FString& Parameters)
{
	{
		FContactTestWorld T;
		AContactWeatherActor* Dry = SpawnWeather(T, EContactWeatherState::Clear);
		T.Tick(10);
		TestTrue(TEXT("clear sky: no rain or snow built (costs nothing)"), Dry->GetRain() == nullptr && Dry->GetSnow() == nullptr);
	}
	{
		FContactTestWorld T;
		AContactWeatherActor* Wet = SpawnWeather(T, EContactWeatherState::Rain);
		T.Tick(10);
		if (!TestNotNull(TEXT("rain: the rain pool exists"), Wet->GetRain())) { return false; }
		TestTrue(TEXT("rain: no snow pool"), Wet->GetSnow() == nullptr);
		TestTrue(TEXT("rain: thousands of streaks around the viewer"), Wet->GetRain()->GetInstanceCount() >= 5000);
		TestTrue(TEXT("rain: streaks are tall and thin"), [&]()
		{
			FTransform Tr; Wet->GetRain()->GetInstanceTransform(0, Tr, false);
			return Tr.GetScale3D().Z > 20.f * Tr.GetScale3D().X;
		}());
		const FVector Camera(120000.0, -45000.0, 170.0);
		Wet->GetRain()->Update(Camera, Wet->Model.Get());
		TestTrue(TEXT("the pool follows the camera (it is anchored to the view, not the map)"), Wet->GetRain()->GetComponentLocation().Equals(Camera, 1.0));
		TestTrue(TEXT("rain is visible with the expected density"), Wet->GetRain()->IsVisible() && Wet->GetRain()->GetIntensity() > 0.3f);
		TestTrue(TEXT("every instance sits inside the box around the camera"), [&]()
		{
			const float R = UContactPrecipitationComponent::kHalfBoxCm;
			for (int32 i = 0; i < Wet->GetRain()->GetInstanceCount(); i += 97)
			{
				FTransform Tr; Wet->GetRain()->GetInstanceTransform(i, Tr, false);
				const FVector P = Tr.GetLocation();
				if (FMath::Abs(P.X) > R || FMath::Abs(P.Y) > R || FMath::Abs(P.Z) > R) { return false; }
			}
			return true;
		}());
		TestTrue(TEXT("the rain material was found and applied (run Tools/Editor/BuildArt.py if not)"), Wet->GetRain()->GetMaterial(0) != nullptr && Wet->GetRain()->GetMaterial(0)->GetBaseMaterial() != nullptr
			&& Wet->GetRain()->GetMaterial(0)->GetBaseMaterial()->GetName() == TEXT("M_ContactPrecip"));
	}
	{
		FContactTestWorld T;
		AContactWeatherActor* Snowy = SpawnWeather(T, EContactWeatherState::Rain, -8.f);
		T.Tick(10);
		TestTrue(TEXT("freezing: snow is built, rain is not"), Snowy->GetSnow() != nullptr && Snowy->GetRain() == nullptr);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLightningTest, "Contact.Weather.StormsFlashAndThunderArrivesAtTheSpeedOfSound", ContactWVFlags)
bool FContactLightningTest::RunTest(const FString& Parameters)
{
	{
		FContactTestWorld T;
		AContactWeatherActor* Storm = SpawnWeather(T, EContactWeatherState::Clear);   // clear sky: only the strike this test triggers
		T.Tick(5);
		const float Delay = Storm->TriggerLightning(3430.f, 90.f);
		TestTrue(TEXT("thunder from 3.43 km is heard 10 s later (343 m/s)"), FMath::IsNearlyEqual(Delay, 10.f, 0.01f));
		T.Tick(1);
		TestTrue(TEXT("the sky lights up at once"), Storm->GetLightningFlash() > 0.5f);
		TestTrue(TEXT("and the flash light is on"), Storm->GetLightning()->Intensity > 5.f);
		TestTrue(TEXT("the flash comes from the direction of the strike (east)"), Storm->GetLightning()->GetForwardVector().Y < -0.5f);
		T.Tick(40);   // 0.67 s
		TestTrue(TEXT("the flash is over within a second"), Storm->GetLightningFlash() == 0.f && Storm->GetLightning()->Intensity == 0.f);
		TestEqual(TEXT("no thunder yet at 5 s"), Storm->GetThunderPlayedCount(), 0);
		const double T0 = T.World->GetTimeSeconds();
		int32 Steps = 0;
		while (Storm->GetThunderPlayedCount() == 0 && Steps < 2000) { T.Tick(1, 0.05f); ++Steps; }
		const double Waited = T.World->GetTimeSeconds() - T0;
		AddInfo(FString::Printf(TEXT("thunder heard %.2f s after the flash (expected 10 s)"), Waited + 0.7));
		TestTrue(TEXT("thunder arrives when the sound has travelled the distance"), FMath::Abs(Waited + 0.7 - 10.0) < 0.35);
	}
	{
		// A storm produces strikes by itself, deterministically; fair weather never does.
		auto Strikes = [](EContactWeatherState State)
		{
			FContactTestWorld T;
			AContactWeatherActor* W = SpawnWeather(T, State);
			T.Tick(1200, 0.05f);   // 60 s
			return W->GetStrikeCount();
		};
		const int32 A = Strikes(EContactWeatherState::Storm), B = Strikes(EContactWeatherState::Storm), C = Strikes(EContactWeatherState::Clear);
		AddInfo(FString::Printf(TEXT("strikes in 60 s of storm: %d (repeat %d), in clear weather: %d"), A, B, C));
		TestTrue(TEXT("a storm strikes several times a minute"), A >= 3 && A <= 15);
		TestEqual(TEXT("the same seed gives the same storm"), A, B);
		TestEqual(TEXT("clear weather never strikes"), C, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWetGroundTest, "Contact.Weather.RainWetsTheGroundAndTheMaterialsReadIt", ContactWVFlags)
bool FContactWetGroundTest::RunTest(const FString& Parameters)
{
	UMaterialParameterCollection* Mpc = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_ContactWeather.MPC_ContactWeather"), nullptr, LOAD_NoWarn);
	if (!TestNotNull(TEXT("weather parameter collection exists (run Tools/Editor/BuildArt.py)"), Mpc)) { return false; }

	FContactTestWorld T;
	AContactWeatherActor* W = SpawnWeather(T, EContactWeatherState::Rain, 14.f, 600.f);
	auto Wetness = [&]()
	{
		float V = -1.f;
		if (UMaterialParameterCollectionInstance* I = T.World->GetParameterCollectionInstance(Mpc)) { I->GetScalarParameterValue(TEXT("Wetness"), V); }
		return V;
	};
	T.Tick(2);
	const float Early = Wetness();
	T.Tick(150, 0.1f);   // 15 s real = 2.5 game hours of rain
	const float Late = Wetness();
	AddInfo(FString::Printf(TEXT("wetness early %.3f, after rain %.3f (model %.3f)"), Early, Late, W->Model.Get().Wetness));
	TestTrue(TEXT("the ground gets wetter while it rains"), Late > Early + 0.2f);
	TestTrue(TEXT("the materials see exactly what the weather model says"), FMath::IsNearlyEqual(Late, W->Model.Get().Wetness, 0.02f));

	// The materials must actually use it.
	const TCHAR* Paths[] = { TEXT("/Game/Materials/M_ContactSurface.M_ContactSurface"), TEXT("/Game/Materials/M_ContactTerrain.M_ContactTerrain"), TEXT("/Game/Materials/M_ContactObject.M_ContactObject") };
	for (const TCHAR* Path : Paths)
	{
		UMaterial* M = LoadObject<UMaterial>(nullptr, Path, nullptr, LOAD_NoWarn);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), Path), M)) { continue; }
		bool bReads = false;
		for (const TObjectPtr<UMaterialExpression>& E : M->GetExpressions())
		{
			if (const UMaterialExpressionCollectionParameter* C = Cast<UMaterialExpressionCollectionParameter>(E.Get()))
			{
				bReads |= C->Collection == Mpc && C->ParameterName == TEXT("Wetness");
			}
		}
		TestTrue(FString::Printf(TEXT("%s reads Wetness"), *M->GetName()), bReads);
	}
	return true;
}

#endif
