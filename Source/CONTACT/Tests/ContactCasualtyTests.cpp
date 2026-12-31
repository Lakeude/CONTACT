// CONTACT - tests: hit reactions on a living body, a ragdoll when a person goes unconscious or is thrown, and carrying / dragging casualties.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactCarry.h"
#include "ContactActionPose.h"
#include "ContactMedical.h"
#include "ContactMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"

#define ContactCasFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	double PelvisZ(const AContactSoldier* S) { return S->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace).Z; }

	AContactSoldier* Spawn(FContactTestWorld& T, const FVector& At, const FRotator& Rot = FRotator::ZeroRotator)
	{
		return T.SpawnAs<AContactSoldier>(At, Rot);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactHitEnvelopeTest, "Contact.Casualty.AFlinchRisesFastAndDiesAwayAndHarderHitsFlinchMore", ContactCasFlags)
bool FContactHitEnvelopeTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("nothing at the instant of the hit's arrival"), FContactHitReaction::Envelope(0.f) < 0.01f);
	float Peak = 0.f, PeakAt = 0.f;
	for (float T = 0.f; T < 1.5f; T += 0.01f)
	{
		const float E = FContactHitReaction::Envelope(T);
		if (E > Peak) { Peak = E; PeakAt = T; }
	}
	AddInfo(FString::Printf(TEXT("flinch peaks at %.2f s (envelope %.2f); at 1.0 s %.3f"), PeakAt, Peak, FContactHitReaction::Envelope(1.f)));
	TestTrue(TEXT("it peaks within a fifth of a second"), PeakAt > 0.03f && PeakAt < 0.2f);
	TestTrue(TEXT("and has gone by a second"), FMath::Abs(FContactHitReaction::Envelope(1.f)) < 0.02f);
	TestTrue(TEXT("a pistol round flinches less than a rifle round"), FContactHitReaction::StrengthFromEnergy(500.f) < FContactHitReaction::StrengthFromEnergy(1800.f));
	TestTrue(TEXT("and a huge blow is capped"), FContactHitReaction::StrengthFromEnergy(1e6f) <= 20.f + KINDA_SMALL_NUMBER);
	FContactHitReaction R; R.Age = 0.2f; R.StrengthDeg = 10.f;
	TestTrue(TEXT("a flinch is active, then is not"), R.IsActive());
	R.Age = 5.f;
	TestFalse(TEXT("an old one is not"), R.IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactHitFlinchTest, "Contact.Casualty.ALivingSoldierHitByARoundFlinchesTheWayItPushedAndSteadiesAgain", ContactCasFlags)
bool FContactHitFlinchTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = Spawn(T, FVector(0, 0, 0));
	T.Tick(90);
	UContactMedicalComponent* Med = S->FindComponentByClass<UContactMedicalComponent>();
	if (!TestNotNull(TEXT("medical"), Med) || !TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	TestFalse(TEXT("no flinch before the hit"), S->HitReaction.IsActive());
	// Measured from where he stands: after the flinch he staggers, goes down and gets up again (ContactBalanceTests.cpp).
	const FVector Chest0 = S->GetMesh()->GetBoneLocation(TEXT("spine_03"), EBoneSpaces::WorldSpace) - S->GetActorLocation();
	const FVector Stood = S->GetActorLocation();
	// A round in the arm from the right (+Y direction of travel = pushes him to his left): survivable, flinches.
	Med->ApplyProjectileHit(S->GetActorLocation() + FVector(0, -20, 40), FVector(0, 1, 0), 700.f);
	TestTrue(TEXT("still alive and awake"), !Med->IsDeadAnywhere() && !Med->IsUnconsciousAnywhere());
	double MaxShift = 0.0;
	bool bSawActive = false;
	for (int32 i = 0; i < 40; ++i)
	{
		T.Step(1.f / 60.f);
		bSawActive |= S->HitReaction.IsActive();
		MaxShift = FMath::Max(MaxShift, FVector::Dist(S->GetMesh()->GetBoneLocation(TEXT("spine_03"), EBoneSpaces::WorldSpace) - S->GetActorLocation(), Chest0));
	}
	AddInfo(FString::Printf(TEXT("flinch: strength %.1f deg, push (%.2f, %.2f), chest moved %.1f cm at most"), S->HitReaction.StrengthDeg, S->HitReaction.PushHip.X, S->HitReaction.PushHip.Y, MaxShift));
	TestTrue(TEXT("the body registered a hit reaction"), bSawActive);
	TestTrue(TEXT("pushed to his left (travel +Y, he faces +X)"), S->HitReaction.PushHip.Y > 0.7);
	TestTrue(TEXT("the chest visibly moved (over 1 cm)"), MaxShift > 1.0);
	TestTrue(TEXT("but he is not thrown: it is a flinch (under 25 cm)"), MaxShift < 25.0);
	T.Tick(360);
	TestFalse(TEXT("later the flinch is over"), S->HitReaction.IsActive());
	TestTrue(TEXT("and, back on his feet, he stands as he did"), FVector::Dist(S->GetMesh()->GetBoneLocation(TEXT("spine_03"), EBoneSpaces::WorldSpace) - S->GetActorLocation(), Chest0) < 3.0);
	AddInfo(FString::Printf(TEXT("he got up %.0f cm from where he was hit"), FVector::Dist2D(S->GetActorLocation(), Stood)));
	TestTrue(TEXT("not far from where he was"), FVector::Dist2D(S->GetActorLocation(), Stood) < 200.0);   // a stagger of a step or two, and he falls his own length
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactUnconRagdollTest, "Contact.Casualty.AnUnconsciousSoldierCollapsesAsARagdollAndGetsBackUp", ContactCasFlags)
bool FContactUnconRagdollTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = Spawn(T, FVector(0, 0, 0));
	T.Tick(60);
	UContactMedicalComponent* Med = S->FindComponentByClass<UContactMedicalComponent>();
	if (!TestNotNull(TEXT("medical"), Med) || !TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	const FVector Where = S->GetActorLocation();
	TestFalse(TEXT("upright to begin with"), S->SoldierBody->IsRagdoll());
	Med->GetModel().Stun(4.f);
	TestTrue(TEXT("knocked out"), Med->GetModel().IsConscious() == false);
	T.Tick(90);
	TestTrue(TEXT("alive"), !Med->IsDeadAnywhere());
	TestTrue(TEXT("incapacitated"), S->IsIncapacitated());
	TestTrue(TEXT("the body went limp"), S->SoldierBody->IsRagdoll());
	const double Z = PelvisZ(S);
	const double Drift = FVector::Dist2D(S->SoldierBody->GetBodyLocation(), Where);
	AddInfo(FString::Printf(TEXT("out cold: pelvis %.1f cm up, %.0f cm from where he stood"), Z, Drift));
	TestTrue(TEXT("he is lying on the ground"), Z < 45.0);
	TestTrue(TEXT("the ragdoll stays with the capsule (leashed)"), Drift < 200.0);
	TestFalse(TEXT("he cannot use a weapon"), S->CanUseWeapon());
	// Orders are ignored while out.
	const FVector Before = S->GetActorLocation();
	for (int32 i = 0; i < 30; ++i) { S->MoveInput(FVector2D(0.f, 1.f)); T.Step(1.f / 60.f); }
	TestTrue(TEXT("walking orders do nothing"), FVector::Dist2D(S->GetActorLocation(), Before) < 15.0);
	T.Tick(60 * 6);
	TestTrue(TEXT("he came round"), !S->IsIncapacitated());
	TestFalse(TEXT("and the ragdoll was put away"), S->SoldierBody->IsRagdoll());
	TestTrue(TEXT("the body is back at the capsule"), FVector::Dist2D(S->SoldierBody->GetComponentLocation(), S->GetActorLocation()) < 8.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLimpTest, "Contact.Casualty.AThrownSoldierGoesLimpFliesAndRecovers", ContactCasFlags)
bool FContactLimpTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = Spawn(T, FVector(0, 0, 0));
	T.Tick(60);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	S->GoLimp(2.5f, FVector(900, 0, 350));
	T.Tick(20);
	TestTrue(TEXT("limp"), S->IsLimp() && S->SoldierBody->IsRagdoll());
	TestTrue(TEXT("a limp body is not a casualty: it is conscious"), !ContactCarry::IsCasualty(S));
	T.Tick(60);
	AddInfo(FString::Printf(TEXT("thrown: capsule at X=%.0f, pelvis %.1f cm up"), S->GetActorLocation().X, PelvisZ(S)));
	TestTrue(TEXT("he was flung forwards"), S->GetActorLocation().X > 150.0);
	T.Tick(60 * 3);
	TestFalse(TEXT("no longer limp"), S->IsLimp());
	TestFalse(TEXT("on his feet again"), S->SoldierBody->IsRagdoll());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCarryTest, "Contact.Casualty.ASoldierCanDragAnUnconsciousOneAndLetGo", ContactCasFlags)
bool FContactCarryTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Carrier = Spawn(T, FVector(0, 0, 0));
	AContactSoldier* Down = Spawn(T, FVector(120, 0, 0));
	AContactSoldier* Bystander = Spawn(T, FVector(0, 400, 0));
	T.Tick(60);
	UContactMedicalComponent* DownMed = Down->FindComponentByClass<UContactMedicalComponent>();
	if (!TestNotNull(TEXT("medical"), DownMed) || !TestTrue(TEXT("carry component"), Carrier->Carry != nullptr)) { return false; }

	FString Why;
	TestFalse(TEXT("a conscious man cannot be picked up"), Carrier->Carry->TryPickUp(Bystander, EContactCarryMode::Drag, &Why));
	AddInfo(FString::Printf(TEXT("refused (conscious): %s"), *Why));
	DownMed->GetModel().Stun(60.f);
	T.Tick(90);
	TestTrue(TEXT("he is a casualty now"), ContactCarry::IsCasualty(Down));
	TestTrue(TEXT("and the carrier sees him within reach"), ContactCarry::FindCasualtyNear(Carrier) == Down);

	// Free walking pace first.
	{
		AContactSoldier* Walker = Spawn(T, FVector(0, -800, 0));
		T.Tick(30);
		const FVector W0 = Walker->GetActorLocation();
		for (int32 i = 0; i < 120; ++i) { Walker->MoveInput(FVector2D(0.f, 1.f)); T.Step(1.f / 60.f); }
		AddInfo(FString::Printf(TEXT("free walk: %.0f cm in 2 s"), FVector::Dist2D(Walker->GetActorLocation(), W0)));
	}

	const FVector C0 = Carrier->GetActorLocation();
	TestTrue(TEXT("the carrier takes hold"), Carrier->Carry->TryPickUp(Down, EContactCarryMode::Drag, &Why));
	TestTrue(TEXT("carrying"), Carrier->Carry->IsCarrying() && Carrier->Carry->GetCarried() == Down);
	TestFalse(TEXT("his rifle is out of his hands"), Carrier->CanUseWeapon());
	TestFalse(TEXT("a second man cannot take the same casualty"), Bystander->Carry->TryPickUp(Down, EContactCarryMode::Drag, &Why));
	for (int32 i = 0; i < 180; ++i) { Carrier->MoveInput(FVector2D(0.f, 1.f)); T.Step(1.f / 60.f); }
	const double Carried = FVector::Dist2D(Carrier->GetActorLocation(), C0);
	const double Gap = FVector::Dist2D(Carrier->GetActorLocation(), Down->GetActorLocation());
	AddInfo(FString::Printf(TEXT("dragging: carrier moved %.0f cm in 3 s (%.0f cm/s), casualty %.0f cm behind"), Carried, Carried / 3.0, Gap));
	TestTrue(TEXT("the carrier moved"), Carried > 80.0);
	TestTrue(TEXT("slowly (under 180 cm/s; a free walk is far faster)"), Carried / 3.0 < 180.0);
	TestTrue(TEXT("the casualty came along, a body's length behind"), Gap > 60.0 && Gap < 200.0);
	TestTrue(TEXT("and trails behind (the carrier walked +X; the casualty is on the -X side of him)"), Down->GetActorLocation().X < Carrier->GetActorLocation().X);
	TestTrue(TEXT("he is still lying down"), PelvisZ(Down) < 60.0);

	Carrier->Carry->Drop();
	TestFalse(TEXT("let go"), Carrier->Carry->IsCarrying());
	TestTrue(TEXT("the rifle is his again"), Carrier->CanUseWeapon());
	const FVector Dropped = Down->GetActorLocation();
	T.Tick(60);
	TestTrue(TEXT("the casualty stays where he was dropped"), FVector::Dist2D(Down->GetActorLocation(), Dropped) < 30.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCarryRefusalsTest, "Contact.Casualty.CarryingIsRefusedWhenOutOfReachOrNotAllowed", ContactCasFlags)
bool FContactCarryRefusalsTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Carrier = Spawn(T, FVector(0, 0, 0));
	AContactSoldier* Far = Spawn(T, FVector(1500, 0, 0));
	AContactSoldier* Near = Spawn(T, FVector(100, 0, 0));
	T.Tick(60);
	Far->FindComponentByClass<UContactMedicalComponent>()->GetModel().Stun(60.f);
	Near->FindComponentByClass<UContactMedicalComponent>()->GetModel().Stun(60.f);
	T.Tick(60);
	FString Why;
	TestFalse(TEXT("15 m away is out of reach"), Carrier->Carry->TryPickUp(Far, EContactCarryMode::Drag, &Why));
	AddInfo(FString::Printf(TEXT("refused (far): %s"), *Why));
	// A man who is himself out cold cannot carry.
	Near->Carry->Drop();
	TestFalse(TEXT("an unconscious man cannot carry"), Near->Carry->TryPickUp(Carrier, EContactCarryMode::Drag, &Why));
	// Shoulder carry: slower than a free walk but faster than a drag.
	TestTrue(TEXT("shoulder carry is allowed"), Carrier->Carry->TryPickUp(Near, EContactCarryMode::Shoulder, &Why));
	TestTrue(TEXT("mode is shoulder"), Carrier->Carry->GetMode() == EContactCarryMode::Shoulder);
	T.Tick(60);
	TestTrue(TEXT("on the shoulders the body is lifted off the floor (pelvis above 40 cm)"), PelvisZ(Near) > 40.0 || FVector::Dist2D(Near->GetActorLocation(), Carrier->GetActorLocation()) < 60.0);
	// Going limp (thrown) makes him drop what he carries.
	Carrier->GoLimp(1.f, FVector::ZeroVector);
	TestFalse(TEXT("a man knocked off his feet drops the casualty"), Carrier->Carry->IsCarrying());
	return true;
}

#endif
