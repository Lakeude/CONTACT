// CONTACT - tests: hit feedback (ContactFeedback). The marker and the damage arrow's timing and geometry, and that a shot which lands on a person
// (and only that) is reported as a hit on a person. How it LOOKS on the screen is judged from screenshots (Docs/STATUS.md).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactFeedback.h"
#include "ContactSoldier.h"
#include "ContactBallistics.h"
#include "ContactAudio.h"
#include "ContactMedical.h"
#include "HAL/PlatformTime.h"

#define ContactFeedbackFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFeedbackTimingTest, "Contact.Feedback.TheMarkerAndTheFlashFadeAndThenAreGone", ContactFeedbackFlags)
bool FContactFeedbackTimingTest::RunTest(const FString& Parameters)
{
	using namespace ContactFeedback;
	TestEqual(TEXT("full at the instant of the hit"), MarkerAlpha(10.0, 10.0), 1.f);
	TestTrue(TEXT("half gone halfway"), FMath::IsNearlyEqual(MarkerAlpha(10.0 + kMarkerSeconds * 0.5, 10.0), 0.5f, 0.01f));
	TestEqual(TEXT("gone after the marker time"), MarkerAlpha(10.0 + kMarkerSeconds + 0.01, 10.0), 0.f);
	TestEqual(TEXT("never from the future"), MarkerAlpha(9.0, 10.0), 0.f);
	TestEqual(TEXT("an old marker is not drawn"), MarkerAlpha(1000.0, -1000.0), 0.f);

	const float Soft = DamageAlpha(5.0, 5.0, 0.1f), Hard = DamageAlpha(5.0, 5.0, 1.f);
	TestTrue(TEXT("a harder hit flashes harder"), Hard > Soft && Soft > 0.f);
	TestTrue(TEXT("the flash fades"), DamageAlpha(5.0 + kDamageSeconds * 0.5, 5.0, 1.f) < Hard * 0.5f);
	TestEqual(TEXT("and ends"), DamageAlpha(5.0 + kDamageSeconds + 0.1, 5.0, 1.f), 0.f);

	TestTrue(TEXT("a light hit is still felt"), SeverityFromEnergy(10.f) >= 0.15f);
	TestTrue(TEXT("a rifle round is felt more than a pistol round"), SeverityFromEnergy(1700.f) > SeverityFromEnergy(500.f));
	TestEqual(TEXT("and it tops out at 1"), SeverityFromEnergy(90000.f), 1.f);

	Reset();
	TestEqual(TEXT("no damage events after a reset"), RecentDamage().Num(), 0);
	PushDamage(FVector(1, 0, 0), 0.8f);
	PushDamage(FVector(0, 1, 0), 0.8f);
	TestEqual(TEXT("two hits, two events"), RecentDamage().Num(), 2);
	for (int32 i = 0; i < 20; ++i) { PushDamage(FVector(0, 0, 1), 0.5f); }
	TestTrue(TEXT("the list is bounded"), RecentDamage().Num() <= 8);
	Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFeedbackArrowTest, "Contact.Feedback.TheDamageArrowPointsTowardWhereTheHitCameFrom", ContactFeedbackFlags)
bool FContactFeedbackArrowTest::RunTest(const FString& Parameters)
{
	using namespace ContactFeedback;
	// Looking along +X (yaw 0): a hit from ahead is at 0 deg, from the right (+Y) 90, from behind 180, from the left (-Y) -90.
	TestTrue(TEXT("from ahead: top of the ring"), FMath::Abs(ScreenAngleDeg(FVector(1, 0, 0), 0.f)) < 0.5f);
	TestTrue(TEXT("from the right: right of the ring"), FMath::IsNearlyEqual(ScreenAngleDeg(FVector(0, 1, 0), 0.f), 90.f, 0.5f));
	TestTrue(TEXT("from the left: left of the ring"), FMath::IsNearlyEqual(ScreenAngleDeg(FVector(0, -1, 0), 0.f), -90.f, 0.5f));
	TestTrue(TEXT("from behind: bottom of the ring"), FMath::Abs(FMath::Abs(ScreenAngleDeg(FVector(-1, 0, 0), 0.f)) - 180.f) < 0.5f);
	// Turning to face the shooter brings the arrow to the top, whichever way the world is lying.
	TestTrue(TEXT("facing +Y, a hit from +Y is dead ahead"), FMath::Abs(ScreenAngleDeg(FVector(0, 1, 0), 90.f)) < 0.5f);
	TestTrue(TEXT("facing +Y, a hit from +X is on the left"), FMath::IsNearlyEqual(ScreenAngleDeg(FVector(1, 0, 0), 90.f), -90.f, 0.5f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFeedbackShotReportTest, "Contact.Feedback.AShotThatLandsOnAPersonIsReportedAndOneThatMissesIsNot", ContactFeedbackFlags)
bool FContactFeedbackShotReportTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(3000, 3000, 150), FVector(40, 400, 300), FRotator::ZeroRotator, EContactSurface::Concrete);
	AContactSoldier* Shooter = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	AContactSoldier* Target = T.SpawnAs<AContactSoldier>(FVector(1500, 0, 0), FRotator(0, 180, 0));
	Shooter->bApplyStandardLoadout = false; Target->bApplyStandardLoadout = false;
	T.Tick(30);
	UContactWeaponComponent* W = Shooter->Weapon;
	const FVector Origin = Shooter->GetActorLocation() + FVector(0, 0, 40);
	const FVector AtTarget = (Target->GetActorLocation() + FVector(0, 0, 40) - Origin).GetSafeNormal();

	const FContactShotResult Person = W->SimulateBullet(Origin, AtTarget, false, Shooter);
	TestTrue(TEXT("a round that reaches the soldier is a hit on a person"), Person.bHitPerson);
	TestTrue(TEXT("with energy delivered"), Person.PersonEnergyJ > 100.f);

	const FContactShotResult Wall = W->SimulateBullet(Origin, (FVector(3000, 3000, 150) - Origin).GetSafeNormal(), false, Shooter);
	TestFalse(TEXT("a round into a wall is not"), Wall.bHitPerson);
	const FContactShotResult Sky = W->SimulateBullet(Origin, FVector(0, 0, 1), false, Shooter);
	TestFalse(TEXT("nor is one into the sky"), Sky.bHitPerson);

	// Fired for real: the shooter's marker is raised (this machine is the shooter in the test world); a miss raises nothing new.
	ContactFeedback::Reset();
	double Now = T.World->GetTimeSeconds() + 5.0;
	TestTrue(TEXT("the shot is taken"), W->TryFire(Origin, AtTarget, Now));
	TestTrue(TEXT("and the hit marker is raised"), ContactFeedback::LastHitMarkerTime() > 0.0);
	const double Marked = ContactFeedback::LastHitMarkerTime();
	Now += 2.0;
	TestTrue(TEXT("a shot into the sky is taken"), W->TryFire(Origin, FVector(0, 0, 1), Now));
	TestEqual(TEXT("and raises no marker"), ContactFeedback::LastHitMarkerTime(), Marked);
	ContactFeedback::Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSuppressionTest, "Contact.Feedback.RoundsPastYourHeadAndBlastsNearYouSuppressAndDeafenThenFade", ContactFeedbackFlags)
bool FContactSuppressionTest::RunTest(const FString& Parameters)
{
	using namespace ContactFeedback;
	Reset();
	TestEqual(TEXT("a round that passes beyond the reach does nothing"), NearMissAmount(kNearMissCm + 1.f, 1700.f), 0.f);
	TestTrue(TEXT("closer is worse"), NearMissAmount(50.f, 1700.f) > NearMissAmount(300.f, 1700.f) && NearMissAmount(300.f, 1700.f) > 0.f);
	TestTrue(TEXT("a rifle round is worse than a pistol round"), NearMissAmount(100.f, 1700.f) > NearMissAmount(100.f, 500.f));
	TestTrue(TEXT("one round never blacks you out"), NearMissAmount(0.f, 4000.f) <= 0.6f);

	TestEqual(TEXT("a blast beyond its reach does nothing"), BlastDeafness(kBlastReachCm * 3.f, 5.f), 0.f);
	TestTrue(TEXT("a bigger charge deafens from further away"), BlastDeafness(3000.f, 50.f) > BlastDeafness(3000.f, 1.f));
	TestTrue(TEXT("and one close by deafens badly"), BlastDeafness(200.f, 5.f) > 0.7f);

	TestEqual(TEXT("untouched hearing is full volume"), HearingGain(0.f), 1.f);
	TestTrue(TEXT("deafened, the world is much quieter but not silent"), HearingGain(1.f) < 0.3f && HearingGain(1.f) > 0.1f);

	AddNearMiss(80.f, 1700.f);
	const float After = GetSuppression();
	TestTrue(TEXT("a near miss suppresses"), After > 0.1f);
	TestTrue(TEXT("and is remembered as just now"), FPlatformTime::Seconds() - LastNearMissTime() < 1.0);
	for (int32 i = 0; i < 10; ++i) { AddNearMiss(60.f, 1700.f); }
	TestTrue(TEXT("a burst of them is capped at 1"), GetSuppression() <= 1.f);
	for (int32 i = 0; i < 40; ++i) { TickSuppression(0.25f); }   // 10 s
	TestEqual(TEXT("suppression fades away in a few seconds"), GetSuppression(), 0.f);

	AddBlast(150.f, 5.f);
	TestTrue(TEXT("a blast deafens"), GetDeafness() > 0.5f);
	const float Dull = GetDeafness();
	TickSuppression(2.f);
	TestTrue(TEXT("hearing returns slowly"), GetDeafness() < Dull && GetDeafness() > 0.f);
	for (int32 i = 0; i < 60; ++i) { TickSuppression(0.5f); }
	TestEqual(TEXT("and fully"), GetDeafness(), 0.f);
	Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRingingSoundTest, "Contact.Feedback.TheRingInTheEarsIsAudibleAndEndsCleanly", ContactFeedbackFlags)
bool FContactRingingSoundTest::RunTest(const FString& Parameters)
{
	const ContactAudio::FPcm P = ContactAudio::Synthesize(ContactAudio::ESound::Ringing, EContactSurface::Default, 0);
	TestTrue(TEXT("it lasts a few seconds"), P.Seconds() > 2.f && P.Seconds() < 5.f);
	TestTrue(TEXT("it is audible"), ContactAudio::RmsDb(P) > -40.f);
	TestTrue(TEXT("it does not clip"), ContactAudio::PeakDb(P) <= -0.05f);
	TestTrue(TEXT("it is high-pitched (centroid above 3 kHz)"), ContactAudio::SpectralCentroidHz(P) > 3000.f);
	return true;
}
#endif
