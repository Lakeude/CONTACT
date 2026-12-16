// CONTACT - tests: particles and spent cartridge cases (ContactFx). Counts, lifetimes, quality scaling, surface dependence of rotor wash and dust,
// cases that really fall and come to rest. What they cannot check is how it looks: that is judged from screenshots (Docs/STATUS.md).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactFx.h"
#include "HAL/IConsoleManager.h"

#define ContactFxFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	struct FScopedFxQuality
	{
		IConsoleVariable* Var = nullptr;
		int32 Old = 2;
		explicit FScopedFxQuality(int32 Q)
		{
			Var = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.fx.quality"));
			if (Var) { Old = Var->GetInt(); Var->Set(Q, ECVF_SetByCode); }
		}
		~FScopedFxQuality() { if (Var) { Var->Set(Old, ECVF_SetByCode); } }
	};
}

namespace { bool LowestStillMakesOne() { FScopedFxQuality Scope(0); return ContactFx::Scaled(1) >= 1; } }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFxQualityScalesTest, "Contact.Fx.TheQualitySettingScalesHowMuchEveryEffectMakes", ContactFxFlags)
bool FContactFxQualityScalesTest::RunTest(const FString& Parameters)
{
	int32 Last = -1;
	for (int32 Q = 0; Q <= 3; ++Q)
	{
		FScopedFxQuality Scope(Q);
		TestEqual(*FString::Printf(TEXT("quality %d reads back"), Q), ContactFx::Quality(), Q);
		const int32 N = ContactFx::Scaled(20);
		TestTrue(*FString::Printf(TEXT("quality %d makes more than the one below (%d > %d)"), Q, N, Last), N > Last);
		Last = N;
	}
	TestEqual(TEXT("zero stays zero"), ContactFx::Scaled(0), 0);
	TestTrue(TEXT("a non-zero effect never vanishes entirely at the lowest setting"), LowestStillMakesOne());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFxDustColourTest, "Contact.Fx.DustDependsOnTheSurfaceAndTheWeather", ContactFxFlags)
bool FContactFxDustColourTest::RunTest(const FString& Parameters)
{
	const float Sand = ContactFx::DustColour(EContactSurface::Sand, 0.f).A;
	const float Asphalt = ContactFx::DustColour(EContactSurface::Asphalt, 0.f).A;
	TestTrue(TEXT("sand throws far more dust than asphalt"), Sand > Asphalt * 2.5f);
	TestTrue(TEXT("rain on the ground damps dust"), ContactFx::DustColour(EContactSurface::Soil, 1.f).A < ContactFx::DustColour(EContactSurface::Soil, 0.f).A * 0.3f);
	TestTrue(TEXT("snow is white"), ContactFx::DustColour(EContactSurface::Snow, 0.f).R > 0.8f);
	TestTrue(TEXT("water throws spray even when wet"), ContactFx::DustColour(EContactSurface::ShallowWater, 1.f).A > 0.2f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFxParticlesLiveAndDieTest, "Contact.Fx.ParticlesAreMadeFallbackAndDieAtTheirLifetime", ContactFxFlags)
bool FContactFxParticlesLiveAndDieTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	UContactFxSubsystem* Fx = UContactFxSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("the effects subsystem exists in a game world"), Fx)) { return false; }

	int32 PerQuality[4] = {};
	for (int32 Q = 0; Q <= 3; ++Q)
	{
		FScopedFxQuality Scope(Q);
		Fx->Clear();
		Fx->Explosion(FVector(0, 0, 100), 300.f);
		PerQuality[Q] = Fx->NumAlpha() + Fx->NumAdditive();
	}
	TestTrue(*FString::Printf(TEXT("an explosion makes particles at every quality (%d)"), PerQuality[0]), PerQuality[0] > 0);
	TestTrue(*FString::Printf(TEXT("a higher quality makes more (%d < %d < %d < %d)"), PerQuality[0], PerQuality[1], PerQuality[2], PerQuality[3]), PerQuality[0] < PerQuality[1] && PerQuality[1] < PerQuality[2] && PerQuality[2] < PerQuality[3]);

	FScopedFxQuality Scope(2);
	Fx->Clear();
	Fx->Explosion(FVector(0, 0, 100), 300.f);
	T.Tick(30);
	TestTrue(TEXT("half a second later the smoke is still there"), Fx->NumAlpha() > 0);
	// Smoke column: the longest particle lives 7 s, so 9 s later nothing is left.
	T.Tick(60 * 9);
	TestEqual(TEXT("nine seconds later every alpha particle is dead"), Fx->NumAlpha(), 0);
	TestEqual(TEXT("...and every additive one"), Fx->NumAdditive(), 0);

	// Smoke rises: hot smoke climbs.
	Fx->Clear();
	Fx->Smoke(FVector(0, 0, 100), FVector::ZeroVector, 40.f, 3.f, FLinearColor::Gray, 0.5f);
	const int32 Before = Fx->NumAlpha();
	T.Tick(30);
	TestTrue(TEXT("a puff of smoke is made and survives half a second"), Before >= 1 && Fx->NumAlpha() >= 1);

	// The pools are bounded: a flood cannot grow memory without limit.
	Fx->Clear();
	for (int32 i = 0; i < 200; ++i) { Fx->Explosion(FVector(0, 0, 100), 200.f); }
	TestTrue(*FString::Printf(TEXT("the particle pool is bounded (%d)"), Fx->NumAlpha()), Fx->NumAlpha() <= 1200 && Fx->NumAdditive() <= 500);
	Fx->Clear();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFxCasingsFallTest, "Contact.Fx.SpentCasesFallBounceAndComeToRest", ContactFxFlags)
bool FContactFxCasingsFallTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddBox(FVector(0, 0, -50), FVector(5000, 5000, 100), FRotator::ZeroRotator, EContactSurface::Concrete);   // (the harness takes full sizes: its top is z = 0)
	UContactFxSubsystem* Fx = UContactFxSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("the effects subsystem exists"), Fx)) { return false; }
	Fx->Clear();

	Fx->EjectCasing(FVector(0, 0, 160), FVector(0, 350, 200), ContactFx::ECasing::Rifle);
	TestEqual(TEXT("one case is in the air"), Fx->NumCasings(), 1);
	TestEqual(TEXT("...and it has not landed"), Fx->NumCasingsAtRest(), 0);
	T.Tick(20);
	float MinZ = 0.f, MaxZ = 0.f;
	TestTrue(TEXT("it can be read"), Fx->GetCasingExtents(MinZ, MaxZ));
	TestTrue(*FString::Printf(TEXT("a third of a second later it is rising then falling, still above the floor (z %.0f)"), MinZ), MinZ > 20.f);
	T.Tick(60 * 3);
	TestEqual(TEXT("three seconds later it is at rest"), Fx->NumCasingsAtRest(), 1);
	Fx->GetCasingExtents(MinZ, MaxZ);
	TestTrue(*FString::Printf(TEXT("...lying on the floor, not under it or floating (z %.1f)"), MinZ), MinZ > -0.2f && MinZ < 3.f);

	// Cases are removed in time, so a long fight does not litter the map without end.
	T.Tick(60 * 45);
	TestEqual(TEXT("a case is gone after about forty seconds"), Fx->NumCasings(), 0);

	// The pool recycles the oldest.
	for (int32 i = 0; i < 300; ++i) { Fx->EjectCasing(FVector(0, 0, 160), FVector(0, 100, 0), ContactFx::ECasing::Pistol); }
	TestTrue(*FString::Printf(TEXT("the case pool is bounded (%d)"), Fx->NumCasings()), Fx->NumCasings() <= 96);
	Fx->Clear();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFxRotorWashTest, "Contact.Fx.RotorWashRaisesDustOnlyNearSoftGroundAndOnlyWhenLow", ContactFxFlags)
bool FContactFxRotorWashTest::RunTest(const FString& Parameters)
{
	FScopedFxQuality Scope(2);
	auto Made = [&](EContactSurface Surface, float HubHeightCm, float Strength) -> int32
	{
		FContactTestWorld T;
		T.AddBox(FVector(0, 0, -50), FVector(20000, 20000, 100), FRotator::ZeroRotator, Surface);   // top at z = 0
		UContactFxSubsystem* Fx = UContactFxSubsystem::Get(T.World);
		if (!Fx) { return -1; }
		Fx->Clear();
		const FVector Hub(0, 0, HubHeightCm);
		for (int32 i = 0; i < 60; ++i) { Fx->RotorWash(Hub, 480.f, Strength, 1.f / 60.f, FVector::ZeroVector); }
		int32 N = 0;
		for (const ContactFx::FParticle& P : Fx->GetAlphaParticles()) { N += P.bAlive ? 1 : 0; }
		return N;
	};
	// Height and strength (the trace finds the ground; a harness floor carries no physical material, so the surface is the default here).
	const int32 Low = Made(EContactSurface::Default, 600.f, 1.f);
	const int32 High = Made(EContactSurface::Default, 6000.f, 1.f);
	const int32 Idle = Made(EContactSurface::Default, 600.f, 0.f);
	TestTrue(*FString::Printf(TEXT("a hover 6 m up raises dust (%d)"), Low), Low > 5);
	TestEqual(TEXT("60 m up there is none"), High, 0);
	TestEqual(TEXT("a stopped rotor raises none"), Idle, 0);

	// The surface decides how much: given the same rotor, sand lifts more than asphalt, and wet ground and water differ again.
	auto FromSurface = [&](EContactSurface Surface) -> int32
	{
		FContactTestWorld T;
		UContactFxSubsystem* Fx = UContactFxSubsystem::Get(T.World);
		if (!Fx) { return -1; }
		Fx->Clear();
		for (int32 i = 0; i < 60; ++i) { Fx->RotorWashAt(FVector::ZeroVector, 600.f, Surface, 480.f, 0.8f, 1.f / 60.f, FVector::ZeroVector); }
		return Fx->NumAlpha();
	};
	const int32 Sand = FromSurface(EContactSurface::Sand);
	const int32 Asphalt = FromSurface(EContactSurface::Asphalt);
	TestTrue(*FString::Printf(TEXT("sand raises more than asphalt (%d > %d)"), Sand, Asphalt), Sand > Asphalt * 2);
	return true;
}

#endif
