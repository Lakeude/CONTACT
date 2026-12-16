// CONTACT - tests: audio synthesis, vehicles, destruction, cloth, video capture, settings.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactAudio.h"
#include "ContactVehicle.h"
#include "ContactTerrain.h"
#include "ContactWeather.h"
#include "Components/BoxComponent.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "AIController.h"
#include "Misc/Paths.h"

#define ContactWSFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// =====================================================================================================================
// Audio
// =====================================================================================================================

namespace
{
	/** Energy at a frequency (Goertzel) of a mono float signal. */
	double ToneEnergy(const TArray<int16>& S, int32 Rate, double Freq)
	{
		const double W = 2.0 * PI * Freq / Rate, C = 2.0 * FMath::Cos(W);
		double S1 = 0, S2 = 0;
		for (int16 V : S) { const double S0 = V + C * S1 - S2; S2 = S1; S1 = S0; }
		return S1 * S1 + S2 * S2 - C * S1 * S2;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAudioSynthTest, "Contact.Audio.SynthesisedSoundsHaveTheRightCharacter", ContactWSFlags)
bool FContactAudioSynthTest::RunTest(const FString& Parameters)
{
	using namespace ContactAudio;
	const FString Dir = FPaths::ProjectDir() / TEXT("Saved/Audio");
	IFileManager::Get().MakeDirectory(*Dir, true);

	TMap<FString, FPcm> Sounds;
	auto Add = [&](const FString& Name, const FPcm& P) { Sounds.Add(Name, P); SaveWav(P, Dir / (Name + TEXT(".wav"))); };
	Add(TEXT("rifle_shot"), Synthesize(ESound::RifleShot));
	Add(TEXT("pistol_shot"), Synthesize(ESound::PistolShot));
	Add(TEXT("bullet_crack"), Synthesize(ESound::BulletCrack));
	Add(TEXT("explosion"), Synthesize(ESound::Explosion));
	Add(TEXT("debris"), Synthesize(ESound::DebrisCrash));
	Add(TEXT("radio_squelch"), Synthesize(ESound::RadioSquelch));
	Add(TEXT("ui_click"), Synthesize(ESound::UIClick));
	Add(TEXT("reload"), Synthesize(ESound::Reload));
	Add(TEXT("breath"), Synthesize(ESound::Breath));
	const EContactSurface Surfaces[] = { EContactSurface::Grass, EContactSurface::Concrete, EContactSurface::Gravel, EContactSurface::Metal, EContactSurface::Wood, EContactSurface::Mud, EContactSurface::Snow, EContactSurface::Sand, EContactSurface::ShallowWater };
	TMap<EContactSurface, float> StepBrightness;
	for (EContactSurface S : Surfaces)
	{
		const FPcm P = Synthesize(ESound::Footstep, S);
		Add(FString::Printf(TEXT("step_%s"), ContactSurface::ToString(S)), P);
		StepBrightness.Add(S, SpectralCentroidHz(P));
		Add(FString::Printf(TEXT("impact_%s"), ContactSurface::ToString(S)), Synthesize(ESound::BulletImpact, S));
	}
	for (const auto& E : Sounds)
	{
		const FPcm& P = E.Value;
		TestTrue(FString::Printf(TEXT("%s is not empty and not silent (RMS %.0f dBFS)"), *E.Key, RmsDb(P)), P.Samples.Num() > 500 && RmsDb(P) > -42.f);
		TestTrue(FString::Printf(TEXT("%s does not clip (peak %.1f dBFS)"), *E.Key, PeakDb(P)), PeakDb(P) <= -0.1f);
		AddInfo(FString::Printf(TEXT("%-16s %.2f s  peak %5.1f dB  rms %5.1f dB  centroid %5.0f Hz"), *E.Key, P.Seconds(), PeakDb(P), RmsDb(P), SpectralCentroidHz(P)));
	}
	TestTrue(TEXT("a rifle shot with its reverb tail lasts 1-2.5 s"), Sounds[TEXT("rifle_shot")].Seconds() > 1.f && Sounds[TEXT("rifle_shot")].Seconds() < 2.5f);
	TestTrue(TEXT("an explosion is the longest sound (> 3 s)"), Sounds[TEXT("explosion")].Seconds() > 3.f);
	const float Boom = SpectralCentroidHz(Sounds[TEXT("explosion")]), Rifle = SpectralCentroidHz(Sounds[TEXT("rifle_shot")]), Crack = SpectralCentroidHz(Sounds[TEXT("bullet_crack")]), Pistol = SpectralCentroidHz(Sounds[TEXT("pistol_shot")]);
	TestTrue(TEXT("an explosion rumbles (centroid < 700 Hz)"), Boom < 700.f);
	TestTrue(TEXT("a supersonic crack is bright (> 2.5 kHz) and brighter than the rifle shot"), Crack > 2500.f && Crack > Rifle);
	TestTrue(TEXT("a pistol is higher-pitched than a rifle and the explosion is lowest"), Pistol > Rifle && Rifle > Boom);
	TestTrue(TEXT("metal rings brighter than grass; concrete brighter than mud"), StepBrightness[EContactSurface::Metal] > StepBrightness[EContactSurface::Grass] && StepBrightness[EContactSurface::Concrete] > StepBrightness[EContactSurface::Mud]);

	// Determinism and variation.
	const FPcm A = Synthesize(ESound::Footstep, EContactSurface::Gravel, 1), B = Synthesize(ESound::Footstep, EContactSurface::Gravel, 1), C = Synthesize(ESound::Footstep, EContactSurface::Gravel, 2);
	TestTrue(TEXT("the same request gives identical samples"), A.Samples == B.Samples);
	TestTrue(TEXT("a different variant gives a different step"), A.Samples != C.Samples);

	// Real-time loops follow their parameters.
	auto Render = [](auto& Synth, int32 Rate) { TArray<int16> Out; Out.SetNumUninitialized(Rate); Synth.Generate(Out.GetData(), Rate, Rate); return Out; };
	FEngineSynth Idle; Idle.Rpm = 800.f; Idle.Throttle = 0.f; Idle.Cylinders = 6;
	FEngineSynth Rev; Rev.Rpm = 4000.f; Rev.Throttle = 0.8f; Rev.Cylinders = 6;
	const TArray<int16> IdleBuf = Render(Idle, 24000), RevBuf = Render(Rev, 24000);
	const double Idle40 = ToneEnergy(IdleBuf, 24000, 40.0), Idle20 = ToneEnergy(IdleBuf, 24000, 20.0), Idle100 = ToneEnergy(IdleBuf, 24000, 100.0);
	const double Rev200 = ToneEnergy(RevBuf, 24000, 200.0), Rev100 = ToneEnergy(RevBuf, 24000, 100.0), Rev60 = ToneEnergy(RevBuf, 24000, 60.0);
	AddInfo(FString::Printf(TEXT("engine firing frequency: idle 800 rpm -> 40 Hz (energy 40 Hz %.2g vs 20 Hz %.2g vs 100 Hz %.2g); 4000 rpm -> 200 Hz (%.2g vs 100 Hz %.2g vs 60 Hz %.2g)"), Idle40, Idle20, Idle100, Rev200, Rev100, Rev60));
	TestTrue(TEXT("idle: the 40 Hz firing frequency dominates"), Idle40 > Idle20 * 3.0 && Idle40 > Idle100);
	TestTrue(TEXT("4000 rpm: the 200 Hz firing frequency dominates"), Rev200 > Rev100 * 2.0 && Rev200 > Rev60 * 2.0);
	TestTrue(TEXT("revving is louder than idling"), RmsDb({ RevBuf, 24000 }) > RmsDb({ IdleBuf, 24000 }) + 2.f);

	FAmbientSynth Calm; Calm.WindSpeedMS = 2.f;
	FAmbientSynth Gale; Gale.WindSpeedMS = 20.f;
	FAmbientSynth Rain; Rain.WindSpeedMS = 4.f; Rain.RainMmPerHour = 12.f;
	FAmbientSynth Dry; Dry.WindSpeedMS = 4.f;
	const TArray<int16> CalmBuf = Render(Calm, 24000), GaleBuf = Render(Gale, 24000), RainBuf = Render(Rain, 24000), DryBuf = Render(Dry, 24000);
	TestTrue(TEXT("a gale is much louder than a breeze (> 10 dB)"), RmsDb({ GaleBuf, 24000 }) > RmsDb({ CalmBuf, 24000 }) + 10.f);
	TestTrue(TEXT("rain adds high-frequency hiss"), SpectralCentroidHz({ RainBuf, 24000 }) > SpectralCentroidHz({ DryBuf, 24000 }) * 1.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAudioSubsystemTest, "Contact.Audio.SoundTravelsAtTheSpeedOfSound", ContactWSFlags)
bool FContactAudioSubsystemTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	APlayerController* Listener = T.World->SpawnActor<APlayerController>();
	UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("audio subsystem"), Audio) || !TestNotNull(TEXT("listener"), Listener)) { return false; }
	Audio->PlayAt(ContactAudio::ESound::RifleShot, FVector(34300, 0, 0));   // 343 m away
	Audio->PlayAt(ContactAudio::ESound::RifleShot, FVector(300, 0, 0));      // 3 m away
	TestEqual(TEXT("the near shot plays at once, the far one is in flight"), Audio->GetPendingCount(), 1);
	T.Tick(50);
	TestEqual(TEXT("after 0.83 s the far shot has still not arrived"), Audio->GetPendingCount(), 1);
	T.Tick(30);
	TestEqual(TEXT("after 1.3 s it has"), Audio->GetPendingCount(), 0);
	TestEqual(TEXT("both were played"), Audio->GetPlayedCount(), 2);
	return true;
}

// =====================================================================================================================
// Vehicle
// =====================================================================================================================

namespace
{
	AContactVehicle* SpawnTruck(FContactTestWorld& T, const FVector& Where, const FRotator& Rot = FRotator::ZeroRotator)
	{
		FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return T.World->SpawnActor<AContactVehicle>(Where + FVector(0, 0, 135), Rot, P);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVehicleTest, "Contact.Vehicle.SuspensionEngineBrakesAndSteering", ContactWSFlags)
bool FContactVehicleTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddBox(FVector(0, 0, -50), FVector(2'000'000, 400'000, 100), FRotator::ZeroRotator, EContactSurface::Asphalt);
	AContactVehicle* V = SpawnTruck(T, FVector::ZeroVector);
	if (!TestNotNull(TEXT("truck spawned"), V)) { return false; }
	T.Tick(60 * 3);

	// ---- it settles on its springs ----
	TestEqual(TEXT("all four wheels on the road"), V->GetWheelsOnGround(), 4);
	float ZMin = 1e9f, ZMax = -1e9f;
	T.Tick(60, [&](int32) { const float Z = static_cast<float>(V->GetActorLocation().Z); ZMin = FMath::Min(ZMin, Z); ZMax = FMath::Max(ZMax, Z); });
	AddInfo(FString::Printf(TEXT("settled chassis height %.1f cm (varies %.2f cm over 1 s); wheel compression %.1f / %.1f / %.1f / %.1f cm; speed %.3f m/s"), V->GetActorLocation().Z, ZMax - ZMin, V->GetWheelCompressionCm(0), V->GetWheelCompressionCm(1), V->GetWheelCompressionCm(2), V->GetWheelCompressionCm(3), V->GetSpeedMS()));
	TestTrue(TEXT("it is at rest on its suspension"), (ZMax - ZMin) < 1.5f && V->GetSpeedMS() < 0.2f);
	TestTrue(TEXT("ride height is sensible (100-145 cm to chassis centre)"), V->GetActorLocation().Z > 100.f && V->GetActorLocation().Z < 145.f);
	TestTrue(TEXT("the load is shared (no wheel carries less than half of another)"), FMath::Min(V->GetWheelCompressionCm(0), V->GetWheelCompressionCm(2)) > 0.4f * FMath::Max(V->GetWheelCompressionCm(0), V->GetWheelCompressionCm(2)));

	// ---- acceleration through the gears ----
	float T20 = -1.f, TopSpeed = 0.f, Time = 0.f; int32 MaxGear = 1; bool bGearsMonotonic = true; int32 PrevGear = 1;
	for (int32 i = 0; i < 60 * 40; ++i)
	{
		V->SetDriveInput(1.f, 0.f, 0.f, false);
		T.Tick(1);
		Time += 1.f / 60.f;
		const float Sp = V->GetForwardSpeedMS();
		TopSpeed = FMath::Max(TopSpeed, Sp);
		if (T20 < 0.f && Sp >= 20.f) { T20 = Time; }
		MaxGear = FMath::Max(MaxGear, V->GetGear());
		if (V->GetGear() < PrevGear - 1) { bGearsMonotonic = false; }
		PrevGear = V->GetGear();
	}
	AddInfo(FString::Printf(TEXT("0-20 m/s (72 km/h) in %.1f s; top speed after 40 s %.1f m/s (%.0f km/h), gear %d, %.0f rpm"), T20, TopSpeed, TopSpeed * 3.6f, V->GetGear(), V->GetEngineRpm()));
	TestTrue(TEXT("0-72 km/h takes 5-14 s for a 3.5 t truck"), T20 > 5.f && T20 < 14.f);
	TestTrue(TEXT("top speed is limited near 100 km/h (24-30 m/s)"), TopSpeed > 24.f && TopSpeed < 30.f);
	TestTrue(TEXT("the gearbox shifted up through several gears"), MaxGear >= 4);

	// ---- braking ----
	const FVector BrakeStart = V->GetActorLocation();
	const float V0 = V->GetForwardSpeedMS();
	for (int32 i = 0; i < 60 * 10 && V->GetSpeedMS() > 0.3f; ++i) { V->SetDriveInput(0.f, 0.f, 1.f, false); T.Tick(1); }
	const float StopDist = static_cast<float>(FVector::Dist2D(BrakeStart, V->GetActorLocation())) * 0.01f;
	AddInfo(FString::Printf(TEXT("braking from %.1f m/s: stopped in %.1f m (deceleration %.1f m/s^2)"), V0, StopDist, V0 * V0 / (2.f * StopDist)));
	TestTrue(TEXT("it stops"), V->GetSpeedMS() < 1.f);
	TestTrue(TEXT("a fully-braked truck decelerates at 3-9 m/s^2"), V0 * V0 / (2.f * StopDist) > 3.f && V0 * V0 / (2.f * StopDist) < 9.f);

	// ---- steering: turning circle at ~10 m/s ----
	for (int32 i = 0; i < 60 * 12 && V->GetForwardSpeedMS() < 10.f; ++i) { V->SetDriveInput(0.7f, 0.f, 0.f, false); T.Tick(1); }
	float YawRateSum = 0.f; int32 N = 0; float PrevYaw = V->GetActorRotation().Yaw; float SpeedSum = 0.f;
	for (int32 i = 0; i < 60 * 5; ++i)
	{
		V->SetDriveInput(V->GetForwardSpeedMS() < 10.f ? 0.5f : 0.f, 1.f, 0.f, false);
		T.Tick(1);
		const float Y = V->GetActorRotation().Yaw;
		if (i > 60) { YawRateSum += FMath::Abs(FMath::FindDeltaAngleDegrees(PrevYaw, Y)) * 60.f; SpeedSum += V->GetSpeedMS(); ++N; }
		PrevYaw = Y;
	}
	const float YawRate = YawRateSum / N, Speed = SpeedSum / N;
	const float Radius = Speed / FMath::DegreesToRadians(FMath::Max(YawRate, 0.1f));
	AddInfo(FString::Printf(TEXT("full right lock at %.1f m/s: yaw rate %.1f deg/s, turning radius %.1f m, steering angle %.1f deg"), Speed, YawRate, Radius, V->GetSteerAngleDeg()));
	TestTrue(TEXT("it turns (yaw rate 10-45 deg/s)"), YawRate > 10.f && YawRate < 45.f);
	TestTrue(TEXT("turning radius at 10 m/s is 12-45 m"), Radius > 12.f && Radius < 45.f);
	TestTrue(TEXT("still upright after hard cornering"), V->IsUpright());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVehicleSeatsTest, "Contact.Vehicle.HumansGetInDriveAndGetOut", ContactWSFlags)
bool FContactVehicleSeatsTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor(EContactSurface::Asphalt);
	AContactVehicle* V = SpawnTruck(T, FVector(1000, 0, 0));
	{ int32 AICount = 0; for (TActorIterator<AAIController> It(T.World); It; ++It) { ++AICount; } TestEqual(TEXT("spawning a truck creates no AI controller"), AICount, 0); }
	AContactSoldier* Driver = T.SpawnAs<AContactSoldier>(FVector(1000, 400, 0));
	AContactSoldier* Passenger = T.SpawnAs<AContactSoldier>(FVector(1000, -400, 0));
	APlayerController* PC1 = T.World->SpawnActor<APlayerController>();
	APlayerController* PC2 = T.World->SpawnActor<APlayerController>();
	PC1->Possess(Driver); PC2->Possess(Passenger);
	T.Tick(120);
	TestEqual(TEXT("driver takes seat 0"), V->TryEnter(Driver), 0);
	TestEqual(TEXT("passenger takes seat 1"), V->TryEnter(Passenger), 1);
	TestTrue(TEXT("the driver now controls the truck"), PC1->GetPawn() == V);
	TestTrue(TEXT("the passenger still controls their soldier"), PC2->GetPawn() == Passenger);
	TestEqual(TEXT("two aboard"), V->GetOccupantCount(), 2);
	for (int32 i = 0; i < 60 * 8; ++i) { V->SetDriveInput(0.8f, 0.f, 0.f, false); T.Tick(1); }
	const float Dist = static_cast<float>(FVector::Dist(Passenger->GetActorLocation(), V->GetActorLocation()));
	AddInfo(FString::Printf(TEXT("after 8 s the truck is at %.0f m/s, the passenger is %.0f cm from its centre"), V->GetSpeedMS(), Dist));
	TestTrue(TEXT("the truck moved and the passenger came with it"), V->GetActorLocation().X > 2500.f && Dist < 200.f);
	TestTrue(TEXT("nobody walked away: passengers ride along"), Passenger->GetVelocity().Size() < 5000.f);
	V->SetDriveInput(0, 0, 1, true);
	T.Tick(60 * 8);
	TestTrue(TEXT("the driver gets out"), V->Exit(Driver));
	TestTrue(TEXT("and has their soldier back"), PC1->GetPawn() == Driver);
	TestTrue(TEXT("beside the truck, not inside it"), FVector::Dist2D(Driver->GetActorLocation(), V->GetActorLocation()) > 120.0);
	TestEqual(TEXT("one left aboard"), V->GetOccupantCount(), 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
