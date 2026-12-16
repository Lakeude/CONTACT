// CONTACT - tests: the reload and inspect clips (pure data), how a soldier plays them, and the vehicle doors that swing for boarding.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactWeaponAnim.h"
#include "ContactSoldier.h"
#include "ContactBallistics.h"
#include "ContactVehicle.h"
#include "GameFramework/PlayerController.h"

#define ContactAnimFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

using namespace ContactWeaponAnim;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeaponClipDataTest, "Contact.Weapon.ClipsStartAndEndAtTheCarriedPoseAndNeverJump", ContactAnimFlags)
bool FContactWeaponClipDataTest::RunTest(const FString& Parameters)
{
	for (const EClip Clip : { EClip::Reload, EClip::Inspect })
	{
		const FString Name = Clip == EClip::Reload ? TEXT("reload") : TEXT("inspect");
		const float Nominal = NominalSeconds(Clip);
		TestTrue(*FString::Printf(TEXT("%s lasts a sensible time (%.2f s)"), *Name, Nominal), Nominal > 1.f && Nominal < 5.f);
		const float Duration = Nominal;
		const FPose First = Sample(Clip, 0.f, Duration, false), Last = Sample(Clip, Duration, Duration, false);
		TestTrue(*FString::Printf(TEXT("%s starts with the rifle at the hip"), *Name), First.RifleOffset.Equals(HipOffset(), 0.01f) && First.RifleRot.IsNearlyZero(0.01f));
		TestTrue(*FString::Printf(TEXT("%s ends with the rifle back at the hip"), *Name), Last.RifleOffset.Equals(HipOffset(), 0.01f) && Last.RifleRot.IsNearlyZero(0.01f));
		TestTrue(*FString::Printf(TEXT("%s: the magazine is in the well at the start and at the end"), *Name), First.MagFree < 0.001f && First.MagSlideCm < 0.001f && Last.MagFree < 0.001f && Last.MagSlideCm < 0.001f);
		TestTrue(*FString::Printf(TEXT("%s: the left hand is back on the foregrip at both ends"), *Name), First.LeftOnMag < 0.001f && Last.LeftOnMag < 0.001f);
		TestTrue(*FString::Printf(TEXT("%s: the magazine is in sight at both ends"), *Name), First.MagVisible > 0.99f && Last.MagVisible > 0.99f);

		// Nothing teleports: at 120 samples a second the rifle and the magazine slide never move more than 2 cm / 6 degrees / 2 cm per sample.
		const float Step = 1.f / 120.f;
		FPose Prev = First;
		float MaxMove = 0.f, MaxTurn = 0.f, MaxSlide = 0.f, MaxFreeStep = 0.f;
		bool bEverFree = false, bEverRead = false;
		for (float T = Step; T <= Duration + 1e-4f; T += Step)
		{
			const FPose P = Sample(Clip, T, Duration, false);
			MaxMove = FMath::Max(MaxMove, static_cast<float>(FVector::Dist(P.RifleOffset, Prev.RifleOffset)));
			MaxTurn = FMath::Max(MaxTurn, static_cast<float>(FMath::RadiansToDegrees(P.RifleRot.Quaternion().AngularDistance(Prev.RifleRot.Quaternion()))));
			MaxSlide = FMath::Max(MaxSlide, FMath::Abs(P.MagSlideCm - Prev.MagSlideCm));
			MaxFreeStep = FMath::Max(MaxFreeStep, FMath::Abs(P.MagFree - Prev.MagFree));
			bEverFree |= P.MagFree > 0.99f;
			bEverRead |= P.Read > 0.99f;
			Prev = P;
		}
		AddInfo(FString::Printf(TEXT("%s: largest step per 1/120 s: rifle %.2f cm, %.2f deg, slide %.2f cm, free %.3f"), *Name, MaxMove, MaxTurn, MaxSlide, MaxFreeStep));
		TestTrue(*FString::Printf(TEXT("%s: the rifle moves smoothly"), *Name), MaxMove < 2.f && MaxTurn < 6.f);
		TestTrue(*FString::Printf(TEXT("%s: the magazine slides smoothly"), *Name), MaxSlide < 2.f && MaxFreeStep < 0.35f);
		TestTrue(*FString::Printf(TEXT("%s: the magazine really does leave the rifle"), *Name), bEverFree);
		TestEqual(*FString::Printf(TEXT("%s: the writing on the magazine is readable only while inspecting"), *Name), bEverRead, Clip == EClip::Inspect);
	}

	// The bolt: only an empty magazine leaves it locked back, and it is forward again by the end.
	float MaxBoltFull = 0.f, MaxBoltEmpty = 0.f;
	for (float T = 0.f; T <= 2.f; T += 1.f / 120.f)
	{
		MaxBoltFull = FMath::Max(MaxBoltFull, Sample(EClip::Reload, T, 2.f, false).Bolt);
		MaxBoltEmpty = FMath::Max(MaxBoltEmpty, Sample(EClip::Reload, T, 2.f, true).Bolt);
	}
	TestTrue(TEXT("a partly full magazine leaves the bolt alone"), MaxBoltFull < 0.01f);
	TestTrue(TEXT("an empty one has the bolt back until the new magazine is in"), MaxBoltEmpty > 0.99f);
	TestTrue(TEXT("and the bolt is forward again at the end"), Sample(EClip::Reload, 2.f, 2.f, true).Bolt < 0.01f);
	TestTrue(TEXT("the magazine is out of the rifle while the bolt is still back"), Sample(EClip::Reload, 0.8f, 2.f, true).Bolt > 0.99f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactClipPlayerTest, "Contact.Weapon.ClipPlayerFadesInRunsOutAndCancels", ContactAnimFlags)
bool FContactClipPlayerTest::RunTest(const FString& Parameters)
{
	FClipPlayer P;
	TestFalse(TEXT("idle: not playing"), P.IsPlaying());
	TestEqual(TEXT("idle: no weight"), P.Weight(), 0.f);
	P.Start(EClip::Reload, 2.f, false);
	TestTrue(TEXT("playing"), P.IsPlaying() && P.IsRunning());
	TestEqual(TEXT("it eases in from nothing"), P.Weight(), 0.f);
	for (int32 i = 0; i < 12; ++i) { P.Tick(1.f / 60.f); }
	TestTrue(TEXT("fully in after a fifth of a second"), P.Weight() > 0.99f);
	TestTrue(TEXT("phase has moved on"), P.Phase() > 0.09f && P.Phase() < 0.11f);
	for (int32 i = 0; i < 102; ++i) { P.Tick(1.f / 60.f); }   // 1.9 s: into the easing out
	TestTrue(TEXT("easing out near the end"), P.IsPlaying() && P.Weight() < 0.6f);
	for (int32 i = 0; i < 20; ++i) { P.Tick(1.f / 60.f); }
	TestFalse(TEXT("it ends by itself"), P.IsPlaying());
	TestEqual(TEXT("and has no weight"), P.Weight(), 0.f);

	P.Start(EClip::Inspect, 3.f, false);
	for (int32 i = 0; i < 60; ++i) { P.Tick(1.f / 60.f); }
	TestTrue(TEXT("half way in, fully weighted"), P.Weight() > 0.99f);
	P.Cancel();
	TestFalse(TEXT("cancelling stops it counting as running"), P.IsRunning());
	TestTrue(TEXT("but it is still easing the rifle back"), P.IsPlaying() && P.Weight() > 0.99f);
	for (int32 i = 0; i < 6; ++i) { P.Tick(1.f / 60.f); }
	TestTrue(TEXT("the pose has partly gone after 0.1 s"), P.Weight() > 0.05f && P.Weight() < 0.9f);
	for (int32 i = 0; i < 10; ++i) { P.Tick(1.f / 60.f); }
	TestFalse(TEXT("and it is gone in under 0.2 s"), P.IsPlaying());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSoldierReloadAnimTest, "Contact.Weapon.AReloadMovesTheMagazineOutAndBack", ContactAnimFlags)
bool FContactSoldierReloadAnimTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	const AContactSoldier::FHandsFrame Rest = S->ComputeHands();
	const FVector MagRest = Rest.Magazine.GetRelativeTransform(Rest.Rifle).GetLocation();   // where the magazine sits in the rifle's own frame
	TestFalse(TEXT("not reloading at first"), S->IsReloadAnimating());

	// A reload starting while the rifle is being inspected cancels the inspection.
	S->StartInspect(); T.Tick(20);
	TestTrue(TEXT("inspecting"), S->IsInspecting());
	S->NotifyReloadStarted(2.f, false);
	TestTrue(TEXT("the reload clip plays"), S->IsReloadAnimating());
	TestFalse(TEXT("and the inspection is over"), S->IsInspecting());
	S->StartInspect();
	TestFalse(TEXT("no inspecting in the middle of a reload"), S->IsInspecting());

	// Mid-reload the magazine has left the well, and the rifle has come up out of the carry.
	T.Tick(36);   // 0.6 s
	const AContactSoldier::FHandsFrame Mid = S->ComputeHands();
	const float MagAway = static_cast<float>(FVector::Dist(Mid.Magazine.GetRelativeTransform(Mid.Rifle).GetLocation(), MagRest));
	const float RifleMoved = static_cast<float>(FVector::Dist(Mid.Rifle.GetLocation(), Rest.Rifle.GetLocation()));
	AddInfo(FString::Printf(TEXT("0.6 s into the reload: magazine %.1f cm from its seat, rifle %.1f cm from the carried pose, visible=%d"), MagAway, RifleMoved, Mid.bMagazineVisible ? 1 : 0));
	TestTrue(TEXT("the magazine is out of the rifle"), MagAway > 8.f || !Mid.bMagazineVisible);
	TestTrue(TEXT("the rifle has been brought up"), RifleMoved > 10.f);
	TestTrue(TEXT("0.6 s into the reload the magazine is not the rifle's own anymore"), Mid.MagazineFree > 0.9f);

	// And at the end everything is back where it was.
	T.Tick(120 + 20);
	TestFalse(TEXT("the clip has run out"), S->IsReloadAnimating());
	const AContactSoldier::FHandsFrame End = S->ComputeHands();
	TestTrue(TEXT("the rifle is back at the carried pose"), FVector::Dist(End.Rifle.GetLocation(), Rest.Rifle.GetLocation()) < 1.f);
	TestTrue(TEXT("the magazine is back in the well"), FVector::Dist(End.Magazine.GetRelativeTransform(End.Rifle).GetLocation(), MagRest) < 1.f && End.bMagazineVisible && End.MagazineFree < 0.01f);
	TestEqual(TEXT("the carried pose is not the sprint pose"), S->GetSprintPose(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVehicleDoorTest, "Contact.Vehicle.ADoorSwingsOpenForSomeoneBoardingThenShuts", ContactAnimFlags)
bool FContactVehicleDoorTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor(EContactSurface::Asphalt);
	AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, TEXT("ambulance"), FVector(1000, 0, 0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("an ambulance"), V)) { return false; }
	T.Tick(60);
	TestEqual(TEXT("all doors are shut with nobody about"), V->GetDoorOpen(0) + V->GetDoorOpen(1) + V->GetDoorOpen(2) + V->GetDoorOpen(3), 0.f);

	AContactSoldier* Driver = T.SpawnAs<AContactSoldier>(FVector(1000, 400, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->Possess(Driver);
	T.Tick(30);
	TestEqual(TEXT("the driver takes the driver's seat"), V->TryEnter(Driver), 0);
	T.Tick(24);   // 0.4 s: it has swung open
	const float Open = V->GetDoorOpen(0);
	AddInfo(FString::Printf(TEXT("driver's door 0.4 s after boarding: %.2f open"), Open));
	TestTrue(TEXT("the driver's door is open"), Open > 0.8f);
	TestEqual(TEXT("and the passenger's door is not"), V->GetDoorOpen(1), 0.f);
	T.Tick(60 * 4);
	TestEqual(TEXT("it has shut again after a few seconds"), V->GetDoorOpen(0), 0.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
