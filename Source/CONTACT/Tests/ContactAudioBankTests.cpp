// CONTACT - tests: recorded audio bank, surface-dependent footsteps, terrain / prop surfaces.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactAudio.h"
#include "ContactModelProp.h"
#include "ContactModels.h"
#include "ContactTerrain.h"
#include "ContactSurface.h"
#include "ContactUserSettings.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#define ContactABFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	using namespace ContactAudio;

	double Goertzel(const TArray<int16>& S, int32 Rate, double Freq)
	{
		const double W = 2.0 * PI * Freq / Rate, C = 2.0 * FMath::Cos(W);
		double S1 = 0, S2 = 0;
		for (int16 V : S) { const double S0 = V + C * S1 - S2; S2 = S1; S1 = S0; }
		return FMath::Max(S1 * S1 + S2 * S2 - C * S1 * S2, 1e-9) / FMath::Max(1, S.Num());
	}

	/** Spectral shape: energy in dB at 3 frequencies per octave from 100 Hz to 8 kHz, with the overall level removed. */
	TArray<double> Shape(const FPcm& P)
	{
		TArray<double> Out;
		for (double F = 100.0; F < 8000.0; F *= 1.26) { Out.Add(10.0 * FMath::LogX(10.0, Goertzel(P.Samples, P.SampleRate, F))); }
		double Mean = 0; for (double V : Out) { Mean += V; } Mean /= Out.Num();
		for (double& V : Out) { V -= Mean; }
		return Out;
	}

	double Distance(const TArray<double>& A, const TArray<double>& B)
	{
		double S = 0; for (int32 i = 0; i < A.Num(); ++i) { S += FMath::Square(A[i] - B[i]); }
		return FMath::Sqrt(S / A.Num());
	}

	/** Every distinct recording the bank offers for a footstep on this surface (it picks randomly, so ask many times). */
	TArray<FPcmPtr> AllSteps(EContactSurface Surface)
	{
		TArray<FPcmPtr> Out;
		for (int32 i = 0; i < 400; ++i)
		{
			FPcmPtr P = FBank::Get().Pick(ESound::Footstep, Surface, 0.f);
			if (P.IsValid()) { Out.AddUnique(P); }
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAudioBankTest, "Contact.Audio.RecordedBankCoversEverySoundAndSurface", ContactABFlags)
bool FContactAudioBankTest::RunTest(const FString& Parameters)
{
	FBank& Bank = FBank::Get();
	Bank.Reload();
	if (!TestTrue(TEXT("Content/Audio/manifest.json exists and lists clips (run Tools/Assets/build_audio.py)"), Bank.IsAvailable())) { return false; }
	AddInfo(FString::Printf(TEXT("%d recorded clips in %s"), Bank.ClipCount(), *FBank::Directory()));
	TestTrue(TEXT("over a hundred recordings"), Bank.ClipCount() > 100);

	const ESound Recorded[] = { ESound::RifleShot, ESound::PistolShot, ESound::Footstep, ESound::BulletImpact, ESound::Explosion, ESound::DebrisCrash, ESound::RadioSquelch, ESound::UIClick, ESound::Reload, ESound::Breath };
	for (ESound S : Recorded)
	{
		const int32 N = Bank.CountFor(S, EContactSurface::Wood);
		TestTrue(FString::Printf(TEXT("%s has a recording"), Name(S)), N > 0);
		FPcmPtr P = Bank.Pick(S, EContactSurface::Wood, 0.f);
		if (!TestTrue(FString::Printf(TEXT("%s loads"), Name(S)), P.IsValid())) { continue; }
		TestTrue(FString::Printf(TEXT("%s: %d Hz and %.2f s of audio"), Name(S), P->SampleRate, P->Seconds()), P->SampleRate >= 16000 && P->Seconds() > 0.04f && P->Seconds() < 12.f);
		TestTrue(FString::Printf(TEXT("%s is audible (%.0f dBFS rms) and does not clip (%.1f dBFS peak)"), Name(S), RmsDb(*P), PeakDb(*P)), RmsDb(*P) > -50.f && PeakDb(*P) <= -0.05f);
	}

	// Every surface the game can report has footsteps (its own recordings, or the nearest surface's).
	int32 Own = 0;
	for (int32 i = 0; i < static_cast<int32>(EContactSurface::Count); ++i)
	{
		const EContactSurface S = static_cast<EContactSurface>(i);
		const int32 N = Bank.CountFor(ESound::Footstep, S);
		TestTrue(FString::Printf(TEXT("footsteps exist for %s (%d clips)"), ContactSurface::ToString(S), N), N > 0);
		for (const FPcmPtr& P : AllSteps(S)) { TestTrue(FString::Printf(TEXT("a %s footstep is short (%.2f s)"), ContactSurface::ToString(S), P->Seconds()), P->Seconds() < 1.0f); }
		Own += N;
	}
	AddInfo(FString::Printf(TEXT("%d footstep recordings across all surfaces"), Own));

	// Distance selects the take: the far gunshot recording is only used from 60 m, the near one never beyond it when a near one exists.
	FPcmPtr Near = Bank.Pick(ESound::RifleShot, EContactSurface::Default, 500.f), Far = Bank.Pick(ESound::RifleShot, EContactSurface::Default, 30000.f);
	TestTrue(TEXT("a rifle shot is available at both distances"), Near.IsValid() && Far.IsValid());
	bool bNearAlways = true;
	for (int32 i = 0; i < 40; ++i) { if (Bank.Pick(ESound::RifleShot, EContactSurface::Default, 500.f) == Far && Near != Far) { bNearAlways = false; } }
	TestTrue(TEXT("at 5 m only the close-microphone take plays"), bNearAlways);

	// Random choice never repeats the same step twice in a row when there is a choice.
	FPcmPtr Prev;
	bool bRepeated = false;
	for (int32 i = 0; i < 60; ++i) { FPcmPtr P = Bank.Pick(ESound::Footstep, EContactSurface::Gravel, 0.f); if (P == Prev) { bRepeated = true; } Prev = P; }
	TestFalse(TEXT("no immediate repeats"), bRepeated);

	// Loops used for ambience and engines exist.
	for (const TCHAR* L : { TEXT("wind_a"), TEXT("wind_b"), TEXT("rain_light"), TEXT("rain_heavy"), TEXT("birds"), TEXT("crickets") })
	{
		FPcmPtr P = Bank.Group(TEXT("Ambience"), L);
		TestTrue(FString::Printf(TEXT("ambience loop %s is at least 8 s"), L), P.IsValid() && P->Seconds() >= 8.f);
	}
	for (int32 K = 0; K < 6; ++K) { TestTrue(FString::Printf(TEXT("engine loop %d"), K), Bank.Group(TEXT("EngineLoop"), FString::Printf(TEXT("loop_%d"), K)).IsValid()); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFootstepsDifferTest, "Contact.Audio.FootstepsSoundDifferentOnEachSurface", ContactABFlags)
bool FContactFootstepsDifferTest::RunTest(const FString& Parameters)
{
	// The surfaces that have their own recordings: no two may be the same sound.
	const EContactSurface Own[] = { EContactSurface::Stone, EContactSurface::Wood, EContactSurface::Metal, EContactSurface::Gravel, EContactSurface::Sand, EContactSurface::Mud,
		EContactSurface::Grass, EContactSurface::Soil, EContactSurface::Snow, EContactSurface::ShallowWater, EContactSurface::Glass };
	TMap<EContactSurface, TArray<double>> Mean;
	TMap<EContactSurface, TSet<FString>> Files;
	for (EContactSurface S : Own)
	{
		TArray<FPcmPtr> Clips = AllSteps(S);
		if (!TestTrue(FString::Printf(TEXT("%s has recordings"), ContactSurface::ToString(S)), Clips.Num() > 0)) { return false; }
		TArray<double> Acc; Acc.Init(0.0, Shape(*Clips[0]).Num());
		for (const FPcmPtr& P : Clips) { const TArray<double> Sh = Shape(*P); for (int32 i = 0; i < Acc.Num(); ++i) { Acc[i] += Sh[i] / Clips.Num(); } }
		Mean.Add(S, Acc);
		AddInfo(FString::Printf(TEXT("%-12s %2d recordings, mean centroid %5.0f Hz"), ContactSurface::ToString(S), Clips.Num(), [&] { double C = 0; for (const FPcmPtr& P : Clips) { C += SpectralCentroidHz(*P); } return C / Clips.Num(); }()));
	}
	double Closest = 1e9; FString ClosestPair;
	for (int32 a = 0; a < UE_ARRAY_COUNT(Own); ++a)
	{
		for (int32 b = a + 1; b < UE_ARRAY_COUNT(Own); ++b)
		{
			const double D = Distance(Mean[Own[a]], Mean[Own[b]]);
			if (D < Closest) { Closest = D; ClosestPair = FString::Printf(TEXT("%s / %s"), ContactSurface::ToString(Own[a]), ContactSurface::ToString(Own[b])); }
			TestTrue(FString::Printf(TEXT("%s and %s sound different (spectral-shape distance %.1f dB)"), ContactSurface::ToString(Own[a]), ContactSurface::ToString(Own[b]), D), D > 1.5);
		}
	}
	AddInfo(FString::Printf(TEXT("the two most similar surfaces: %s (%.1f dB apart)"), *ClosestPair, Closest));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAmbienceMixTest, "Contact.Audio.AmbienceBedsFollowWeatherAndTimeOfDay", ContactABFlags)
bool FContactAmbienceMixTest::RunTest(const FString& Parameters)
{
	FAmbientSynth A;
	A.WindSpeedMS = 1.f; A.RainMmPerHour = 0.f; A.Daylight = 1.f;
	const FAmbientSynth::FMix CalmDay = A.MixForWeather();
	A.Daylight = 0.f;
	const FAmbientSynth::FMix CalmNight = A.MixForWeather();
	A.WindSpeedMS = 18.f; A.Daylight = 1.f;
	const FAmbientSynth::FMix GaleDay = A.MixForWeather();
	A.WindSpeedMS = 3.f; A.RainMmPerHour = 8.f;
	const FAmbientSynth::FMix RainDay = A.MixForWeather();
	TestTrue(TEXT("birds sing by day and not at night"), CalmDay.Birds > 0.3f && CalmNight.Birds < 0.01f);
	TestTrue(TEXT("crickets by night and not by day"), CalmNight.Crickets > 0.3f && CalmDay.Crickets < 0.01f);
	TestTrue(TEXT("a gale drowns the birds and is louder than a breeze"), GaleDay.Birds < CalmDay.Birds * 0.2f && GaleDay.Wind > CalmDay.Wind * 2.f);
	TestTrue(TEXT("rain is heard only when it rains, and silences the birds"), RainDay.Rain > 0.5f && CalmDay.Rain < 0.01f && RainDay.Birds < 0.02f);

	// Rendered with real recordings the beds make sound, and rain changes it.
	FBank& Bank = FBank::Get();
	auto Make = [&](float Rain, float Wind, float Daylight)
	{
		TSharedPtr<FAmbientSynth> S = MakeShared<FAmbientSynth>();
		S->WindA.Clip = Bank.Group(TEXT("Ambience"), TEXT("wind_a")); S->WindB.Clip = Bank.Group(TEXT("Ambience"), TEXT("wind_b"));
		S->RainLight.Clip = Bank.Group(TEXT("Ambience"), TEXT("rain_light")); S->RainHeavy.Clip = Bank.Group(TEXT("Ambience"), TEXT("rain_heavy"));
		S->Birds.Clip = Bank.Group(TEXT("Ambience"), TEXT("birds")); S->Crickets.Clip = Bank.Group(TEXT("Ambience"), TEXT("crickets"));
		S->RainMmPerHour = Rain; S->WindSpeedMS = Wind; S->Daylight = Daylight;
		TArray<int16> Out; Out.SetNumUninitialized(32000 * 4);
		S->Generate(Out.GetData(), Out.Num(), 32000);
		return FPcm{ MoveTemp(Out), 32000 };
	};
	const FPcm Dry = Make(0.f, 3.f, 1.f), Wet = Make(10.f, 3.f, 1.f), Windy = Make(0.f, 16.f, 1.f);
	TestTrue(TEXT("the recorded beds render"), Dry.Samples.Num() > 0 && RmsDb(Dry) > -50.f);
	TestTrue(TEXT("rain makes it louder and changes its colour (the birds give way to hiss)"), RmsDb(Wet) > RmsDb(Dry) + 3.f && FMath::Abs(SpectralCentroidHz(Wet) - SpectralCentroidHz(Dry)) > 0.1f * SpectralCentroidHz(Dry));
	TestTrue(TEXT("wind makes it louder"), RmsDb(Windy) > RmsDb(Dry) + 3.f);
	AddInfo(FString::Printf(TEXT("dry %.1f dB / %.0f Hz, rain %.1f dB / %.0f Hz, wind %.1f dB / %.0f Hz"), RmsDb(Dry), SpectralCentroidHz(Dry), RmsDb(Wet), SpectralCentroidHz(Wet), RmsDb(Windy), SpectralCentroidHz(Windy)));

	// The engine layer follows the RPM: pitch of the recorded body rises.
	FEngineSynth Lo, Hi;
	for (int32 K = 0; K < 6; ++K) { FPcmPtr L = Bank.Group(TEXT("EngineLoop"), FString::Printf(TEXT("loop_%d"), K)); Lo.Loops.Add(L); Hi.Loops.Add(L); }
	Lo.Rpm = 900.f; Lo.Throttle = 0.2f; Hi.Rpm = 4500.f; Hi.Throttle = 0.8f;
	TArray<int16> LoBuf, HiBuf; LoBuf.SetNumUninitialized(32000 * 2); HiBuf.SetNumUninitialized(32000 * 2);
	Lo.Generate(LoBuf.GetData(), LoBuf.Num(), 32000); Hi.Generate(HiBuf.GetData(), HiBuf.Num(), 32000);
	TestTrue(TEXT("the engine is louder and brighter at high revs"), RmsDb({ HiBuf, 32000 }) > RmsDb({ LoBuf, 32000 }) && SpectralCentroidHz({ HiBuf, 32000 }) > SpectralCentroidHz({ LoBuf, 32000 }));
	return true;
}

// =====================================================================================================================
// What is under the foot
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTerrainFootstepSurfaceTest, "Contact.Audio.TerrainSurfaceUnderFootFollowsTheGroundNotTheTile", ContactABFlags)
bool FContactTerrainFootstepSurfaceTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	AContactTerrainStreamer* Terrain = T.World->SpawnActor<AContactTerrainStreamer>();
	if (!TestNotNull(TEXT("terrain"), Terrain)) { return false; }
	Terrain->bUseAllPlayers = false;
	const int32 Seed = Terrain->Seed;
	Terrain->BuildAround(FVector::ZeroVector, 90000.f, true);
	T.Tick(240);   // let the tiles' collision finish cooking
	T.Tick(240);   // let the tiles' collision finish cooking

	// Find ground that is robustly one thing (same answer within +-3 m) for each surface the terrain produces.
	TMap<EContactSurface, FVector2D> Spots;
	for (double X = -40000; X <= 40000; X += 1500)
	{
		for (double Y = -40000; Y <= 40000; Y += 1500)
		{
			const double Z = ContactTerrain::HeightAt(Seed, X, Y);
			auto Dom = [&](double Dx, double Dy) { const double Zz = ContactTerrain::HeightAt(Seed, X + Dx, Y + Dy); return ContactTerrain::LayersAt(Seed, X + Dx, Y + Dy, ContactTerrain::NormalAt(Seed, X + Dx, Y + Dy), Zz).Dominant; };
			const EContactSurface S = Dom(0, 0);
			if (Spots.Contains(S) || FVector2D(X, Y).Size() < 4000.0) { continue; }
			if (Dom(300, 0) == S && Dom(-300, 0) == S && Dom(0, 300) == S && Dom(0, -300) == S && ContactTerrain::NormalAt(Seed, X, Y).Z > 0.9) { Spots.Add(S, FVector2D(X, Y)); (void)Z; }
		}
	}
	AddInfo(FString::Printf(TEXT("the terrain around the start has %d different ground surfaces"), Spots.Num()));
	TestTrue(TEXT("more than one kind of ground (so the footsteps can change while walking)"), Spots.Num() >= 2);

	// A soldier standing on each spot reports that surface.
	TSet<EContactSurface> Heard;
	for (const TPair<EContactSurface, FVector2D>& E : Spots)
	{
		const double Z = ContactTerrain::HeightAt(Seed, E.Value.X, E.Value.Y);
		AContactCharacter* C = T.SpawnSoldier(FVector(E.Value.X, E.Value.Y, Z + 20.0));
		T.Tick(90);
		const EContactSurface Got = C->GetContactMovement()->CurrentSurface;
		{
			FHitResult H; FCollisionQueryParams Q(SCENE_QUERY_STAT(TerrainProbe), false, C); Q.bReturnPhysicalMaterial = true;
			const bool b = T.World->LineTraceSingleByChannel(H, FVector(E.Value.X, E.Value.Y, Z + 3000), FVector(E.Value.X, E.Value.Y, Z - 3000), ECC_WorldStatic, Q);
			const EContactSurface Tile = (b && H.PhysMaterial.IsValid()) ? ContactSurface::FromPhysicalSurface(H.PhysMaterial->SurfaceType) : EContactSurface::Default;
			AddInfo(FString::Printf(TEXT("spot %.0f,%.0f: foot at z %.0f (ground %.0f); probe hit=%d actor=%s tile=%s normalZ=%.2f refined=%s; movement=%s"), E.Value.X, E.Value.Y, C->GetActorLocation().Z - 90.0, Z, b, b ? *GetNameSafe(H.GetActor()) : TEXT("-"), ContactSurface::ToString(Tile), b ? H.ImpactNormal.Z : 0.f,
				ContactSurface::ToString(b ? ContactSurface::Refine(H.GetActor(), H.ImpactPoint, H.ImpactNormal, Tile) : Tile), ContactSurface::ToString(Got)));
		}
		TestEqual(FString::Printf(TEXT("standing on %s ground the movement reports %s"), ContactSurface::ToString(E.Key), ContactSurface::ToString(E.Key)), Got, E.Key);
		Heard.Add(Got);
		C->Destroy();
	}
	TestTrue(TEXT("different ground gave different surfaces"), Heard.Num() == Spots.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPropSurfaceTest, "Contact.Audio.PropsAreMadeOfWhatTheyLookLike", ContactABFlags)
bool FContactPropSurfaceTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a warehouse is concrete"), ContactAssets::SurfaceFor(TEXT("warehouse")), EContactSurface::Concrete);
	TestEqual(TEXT("a container is metal"), ContactAssets::SurfaceFor(TEXT("shipping-container-40ft")), EContactSurface::Metal);
	TestEqual(TEXT("a crate is wood"), ContactAssets::SurfaceFor(TEXT("pine-supply-crate")), EContactSurface::Wood);
	TestEqual(TEXT("a boulder is stone"), ContactAssets::SurfaceFor(TEXT("granite-boulder")), EContactSurface::Stone);
	TestEqual(TEXT("an unlisted model is Default"), ContactAssets::SurfaceFor(TEXT("no-such-model")), EContactSurface::Default);

	FContactTestWorld T;
	T.AddFloor(EContactSurface::Soil);
	struct FCase { const TCHAR* Slug; EContactSurface Expect; };
	for (const FCase& C : { FCase{ TEXT("shipping-container-40ft"), EContactSurface::Metal }, FCase{ TEXT("pine-supply-crate"), EContactSurface::Wood }, FCase{ TEXT("concrete-block-barricade"), EContactSurface::Concrete }, FCase{ TEXT("granite-boulder"), EContactSurface::Stone } })
	{
		AContactModelProp* P = AContactModelProp::Create(T.World, C.Slug, FTransform(FVector(0, 0, 0)), true);
		if (!TestNotNull(FString::Printf(TEXT("%s spawned"), C.Slug), P)) { continue; }
		T.Tick(3);
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(PropSurface), true);
		Q.bReturnPhysicalMaterial = true;
		const bool bHit = T.World->LineTraceSingleByChannel(Hit, FVector(0, 0, 3000), FVector(0, 0, -100), ECC_WorldStatic, Q);
		if (!TestTrue(FString::Printf(TEXT("%s can be walked on / shot"), C.Slug), bHit && Hit.GetActor() == P)) { P->Destroy(); continue; }
		const EContactSurface Got = Hit.PhysMaterial.IsValid() ? ContactSurface::FromPhysicalSurface(Hit.PhysMaterial->SurfaceType) : EContactSurface::Default;
		TestEqual(FString::Printf(TEXT("the %s reports %s"), C.Slug, ContactSurface::ToString(C.Expect)), Got, C.Expect);
		P->Destroy();
	}
	return true;
}

// =====================================================================================================================
// Gunfire, what bullets hit, and the player's own breathing
// =====================================================================================================================

namespace
{
	/** Every distinct clip the bank offers for this sound / surface / distance (it picks at random, so ask many times). */
	TArray<FPcmPtr> AllPicks(ESound Sound, EContactSurface Surface, float DistanceCm)
	{
		TArray<FPcmPtr> Out;
		for (int32 i = 0; i < 1200; ++i)
		{
			FPcmPtr P = FBank::Get().Pick(Sound, Surface, DistanceCm);
			if (P.IsValid()) { Out.AddUnique(P); }
		}
		return Out;
	}

	double MeanCentroid(const TArray<FPcmPtr>& Clips)
	{
		double C = 0; for (const FPcmPtr& P : Clips) { C += SpectralCentroidHz(*P); }
		return Clips.Num() ? C / Clips.Num() : 0.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGunshotVarietyTest, "Contact.Audio.GunshotsAreVariedFullAndLoud", ContactABFlags)
bool FContactGunshotVarietyTest::RunTest(const FString& Parameters)
{
	FBank& Bank = FBank::Get();
	Bank.Reload();
	if (!TestTrue(TEXT("the bank is built"), Bank.IsAvailable())) { return false; }
	struct FCase { ESound Sound; float Cm; const TCHAR* What; int32 MinClips; };
	for (const FCase& C : { FCase{ ESound::RifleShot, 500.f, TEXT("rifle at 5 m"), 12 }, FCase{ ESound::RifleShot, 30000.f, TEXT("rifle at 300 m"), 6 },
		FCase{ ESound::PistolShot, 500.f, TEXT("pistol at 5 m"), 9 }, FCase{ ESound::PistolShot, 30000.f, TEXT("pistol at 300 m"), 6 } })
	{
		const TArray<FPcmPtr> Clips = AllPicks(C.Sound, EContactSurface::Default, C.Cm);
		TestTrue(FString::Printf(TEXT("%s: %d different recorded shots (need %d so it does not machine-gun the same sample)"), C.What, Clips.Num(), C.MinClips), Clips.Num() >= C.MinClips);
		double Loudest = -200, Quietest = 200;
		for (const FPcmPtr& P : Clips)
		{
			Loudest = FMath::Max<double>(Loudest, RmsDb(*P)); Quietest = FMath::Min<double>(Quietest, RmsDb(*P));
			TestTrue(FString::Printf(TEXT("%s: a shot is %.2f s long (a bang plus its decay, not a click and not a recording of a whole range session)"), C.What, P->Seconds()), P->Seconds() > 0.2f && P->Seconds() < 3.5f);
			TestTrue(FString::Printf(TEXT("%s: peak %.1f dBFS leaves no clipping"), C.What, PeakDb(*P)), PeakDb(*P) <= -0.05f);
		}
		TestTrue(FString::Printf(TEXT("%s: the takes are within 9 dB of each other (%.1f to %.1f dBFS rms)"), C.What, Quietest, Loudest), Loudest - Quietest < 9.0);
		if (C.Cm < 1000.f) { TestTrue(FString::Printf(TEXT("%s: a close shot is loud (loudest %.1f dBFS rms)"), C.What, Loudest), Loudest > -20.0); }
		AddInfo(FString::Printf(TEXT("%-16s %2d clips, %.1f..%.1f dBFS rms, mean centroid %.0f Hz"), C.What, Clips.Num(), Quietest, Loudest, MeanCentroid(Clips)));
	}
	// Low-end body: a close rifle shot has real energy below 200 Hz compared with its mid band.
	double LowToMid = 0; int32 N = 0;
	for (const FPcmPtr& P : AllPicks(ESound::RifleShot, EContactSurface::Default, 500.f))
	{
		double Lo = 0, Mid = 0;
		for (double F : { 60.0, 90.0, 130.0, 180.0 }) { Lo += Goertzel(P->Samples, P->SampleRate, F); }
		for (double F : { 500.0, 800.0, 1200.0, 1800.0 }) { Mid += Goertzel(P->Samples, P->SampleRate, F); }
		LowToMid += 10.0 * FMath::LogX(10.0, Lo / FMath::Max(Mid, 1e-9)); ++N;
	}
	LowToMid /= FMath::Max(1, N);
	AddInfo(FString::Printf(TEXT("close rifle shot: energy under 200 Hz is %.1f dB relative to 500-1800 Hz"), LowToMid));
	TestTrue(TEXT("a close rifle shot has body (low band within 12 dB of the mid band)"), LowToMid > -12.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBulletImpactSurfaceTest, "Contact.Audio.BulletImpactsSoundLikeWhatTheyHit", ContactABFlags)
bool FContactBulletImpactSurfaceTest::RunTest(const FString& Parameters)
{
	FBank& Bank = FBank::Get();
	Bank.Reload();
	if (!TestTrue(TEXT("the bank is built"), Bank.IsAvailable())) { return false; }
	TMap<EContactSurface, TArray<FPcmPtr>> Clips;
	for (int32 i = 0; i < static_cast<int32>(EContactSurface::Count); ++i)
	{
		const EContactSurface S = static_cast<EContactSurface>(i);
		TArray<FPcmPtr> A = AllPicks(ESound::BulletImpact, S, 1500.f);
		TestTrue(FString::Printf(TEXT("a bullet striking %s has %d recorded variants (need 3+, so ground is not the synthesiser fallback)"), ContactSurface::ToString(S), A.Num()), A.Num() >= 3);
		for (const FPcmPtr& P : A)
		{
			TestTrue(FString::Printf(TEXT("%s impact is %.2f s: a strike, not a long crash"), ContactSurface::ToString(S), P->Seconds()), P->Seconds() > 0.08f && P->Seconds() < 0.8f);
			TestTrue(FString::Printf(TEXT("%s impact audible at %.1f dBFS rms"), ContactSurface::ToString(S), RmsDb(*P)), RmsDb(*P) > -28.f && PeakDb(*P) <= -0.05f);
		}
		Clips.Add(S, MoveTemp(A));
		AddInfo(FString::Printf(TEXT("%-12s %2d impacts, mean centroid %5.0f Hz"), ContactSurface::ToString(S), Clips[S].Num(), MeanCentroid(Clips[S])));
	}
	// Hard surfaces ring and crack (bright); soil, grass and snow absorb the bullet (dull).
	const double Soil = MeanCentroid(Clips[EContactSurface::Soil]), Grass = MeanCentroid(Clips[EContactSurface::Grass]), Snow = MeanCentroid(Clips[EContactSurface::Snow]);
	const double Metal = MeanCentroid(Clips[EContactSurface::Metal]), Stone = MeanCentroid(Clips[EContactSurface::Stone]), Glass = MeanCentroid(Clips[EContactSurface::Glass]);
	TestTrue(FString::Printf(TEXT("metal (%.0f Hz) and stone (%.0f Hz) are brighter than soil (%.0f Hz)"), Metal, Stone, Soil), Metal > Soil * 1.3 && Stone > Soil * 1.3);
	TestTrue(FString::Printf(TEXT("glass (%.0f Hz) is brighter than grass (%.0f Hz) and snow (%.0f Hz)"), Glass, Grass, Snow), Glass > Grass * 1.3 && Glass > Snow * 1.3);

	// No two surfaces with their own recordings sound the same (concrete and asphalt deliberately share stone's character).
	const EContactSurface Own[] = { EContactSurface::Stone, EContactSurface::Wood, EContactSurface::Metal, EContactSurface::Gravel, EContactSurface::Sand, EContactSurface::Mud,
		EContactSurface::Grass, EContactSurface::Soil, EContactSurface::Snow, EContactSurface::ShallowWater, EContactSurface::Glass };
	TMap<EContactSurface, TArray<double>> Mean;
	for (EContactSurface S : Own)
	{
		TArray<double> Acc; Acc.Init(0.0, Shape(*Clips[S][0]).Num());
		for (const FPcmPtr& P : Clips[S]) { const TArray<double> Sh = Shape(*P); for (int32 i = 0; i < Acc.Num(); ++i) { Acc[i] += Sh[i] / Clips[S].Num(); } }
		Mean.Add(S, Acc);
	}
	double Closest = 1e9; FString Pair;
	for (int32 a = 0; a < UE_ARRAY_COUNT(Own); ++a)
	{
		for (int32 b = a + 1; b < UE_ARRAY_COUNT(Own); ++b)
		{
			const double D = Distance(Mean[Own[a]], Mean[Own[b]]);
			if (D < Closest) { Closest = D; Pair = FString::Printf(TEXT("%s / %s"), ContactSurface::ToString(Own[a]), ContactSurface::ToString(Own[b])); }
			TestTrue(FString::Printf(TEXT("%s and %s impacts differ (spectral-shape distance %.1f dB)"), ContactSurface::ToString(Own[a]), ContactSurface::ToString(Own[b]), D), D > 1.0);
		}
	}
	AddInfo(FString::Printf(TEXT("the two most similar impact sounds: %s (%.1f dB apart)"), *Pair, Closest));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBreathClipsTest, "Contact.Audio.OutOfBreathIsCleanSeparateBreaths", ContactABFlags)
bool FContactBreathClipsTest::RunTest(const FString& Parameters)
{
	FBank& Bank = FBank::Get();
	Bank.Reload();
	if (!TestTrue(TEXT("the bank is built"), Bank.IsAvailable())) { return false; }
	const TArray<FPcmPtr> Clips = AllPicks(ESound::Breath, EContactSurface::Default, 0.f);
	TestTrue(FString::Printf(TEXT("%d different breaths (need 6+)"), Clips.Num()), Clips.Num() >= 6);
	for (const FPcmPtr& P : Clips)
	{
		TestTrue(FString::Printf(TEXT("one breath is %.2f s (0.4-1.3 s), not a long recording with silence in it"), P->Seconds()), P->Seconds() >= 0.4f && P->Seconds() <= 1.3f);
		TestTrue(FString::Printf(TEXT("a breath is clearly audible (%.1f dBFS rms)"), RmsDb(*P)), RmsDb(*P) > -26.f && PeakDb(*P) <= -0.05f);
		// The source take has a constant rumble 40 dB under the breaths: after cleaning there must be (almost) nothing under 120 Hz.
		const double Rumble = Goertzel(P->Samples, P->SampleRate, 70.0) + Goertzel(P->Samples, P->SampleRate, 100.0);
		const double Breathy = Goertzel(P->Samples, P->SampleRate, 1200.0) + Goertzel(P->Samples, P->SampleRate, 2000.0);
		TestTrue(FString::Printf(TEXT("no rumble under the breath (%.0f dB below the breath band)"), 10.0 * FMath::LogX(10.0, Breathy / FMath::Max(Rumble, 1e-9))), Rumble < Breathy * 0.01);
		// It starts and ends from silence (no click when it plays).
		const int32 Edge = P->SampleRate / 100;
		int32 Peak = 0, Head = 0, Tail = 0;
		for (int32 i = 0; i < P->Samples.Num(); ++i) { Peak = FMath::Max<int32>(Peak, FMath::Abs(P->Samples[i])); }
		for (int32 i = 0; i < Edge; ++i) { Head = FMath::Max<int32>(Head, FMath::Abs(P->Samples[i])); Tail = FMath::Max<int32>(Tail, FMath::Abs(P->Samples[P->Samples.Num() - 1 - i])); }
		TestTrue(TEXT("a breath starts and ends from silence"), Head < Peak / 20 && Tail < Peak / 20);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGunshotDistanceTest, "Contact.Audio.GunshotsAreLouderAndFallOffWithDistance", ContactABFlags)
bool FContactGunshotDistanceTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("a rifle shot is louder than the old unity gain"), ContactAudio::ShotLoudness(ESound::RifleShot) > 4.75f);
	TestTrue(TEXT("a pistol shot is louder than the old unity gain"), ContactAudio::ShotLoudness(ESound::PistolShot) > 4.75f);
	TestTrue(TEXT("a shotgun blast is louder than the old unity gain"), ContactAudio::ShotLoudness(ESound::ShotgunShot) > 4.75f);
	const float Near = ContactAudio::DistanceGain(ESound::RifleShot, 500.f);
	const float Street = ContactAudio::DistanceGain(ESound::RifleShot, 5000.f);
	const float Mid = ContactAudio::DistanceGain(ESound::RifleShot, 8000.f);
	const float Far = ContactAudio::DistanceGain(ESound::RifleShot, 25000.f);
	const float Gone = ContactAudio::DistanceGain(ESound::RifleShot, 70000.f);
	AddInfo(FString::Printf(TEXT("rifle gain: 5 m %.2f, 50 m %.2f, 80 m %.2f, 250 m %.2f, 700 m %.2f"), Near, Street, Mid, Far, Gone));
	TestEqual(TEXT("a shot beside the listener is full level"), Near, 1.f);
	TestTrue(TEXT("50 m is quieter than a shot beside the listener"), Street < Near * 0.70f && Street > 0.12f);
	TestTrue(TEXT("80 m is quieter than 50 m"), Mid < Street && Mid > 0.06f);
	TestTrue(TEXT("250 m is a distant report, not the same as 80 m"), Far < Mid * 0.55f && Far > 0.f);
	TestEqual(TEXT("past 650 m the shot is silent"), Gone, 0.f);
	TestTrue(TEXT("a footstep dies sooner than a gunshot"), ContactAudio::DistanceGain(ESound::Footstep, 40000.f) < Far);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
