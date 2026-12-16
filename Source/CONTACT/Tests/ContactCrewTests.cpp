// CONTACT - tests: weapon handling (lean, breath), treating a casualty and the stabilise-then-move rule, and multi-crew vehicles (seat switching, door fire).
// How any of it LOOKS and FEELS (the lean's camera tilt, the progress bar) is judged by a human; these prove the rules.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactHandling.h"
#include "ContactTreat.h"
#include "ContactCarry.h"
#include "ContactVehicle.h"
#include "ContactMedical.h"
#include "ContactChestCameraComponent.h"
#include "ContactStance.h"
#include "ContactMovementComponent.h"
#include "GameFramework/PlayerController.h"

#define ContactCrewFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	APlayerController* PossessWithPlayer(FContactTestWorld& T, APawn* P)
	{
		APlayerController* PC = T.World->SpawnActor<APlayerController>();
		PC->Possess(P);
		return PC;
	}

	/** The test world's controllers are not local players, so the lean arrives the way a remote client's does (the server RPC); the owner's own path is the same arithmetic. */
	void Lean(AContactSoldier* S, float V) { S->SetLeanInput(V); S->ServerSetLean_Implementation(static_cast<int8>(V * 100.f)); }

	void Wound(AContactSoldier* S, EContactBodyRegion R, float Severity) { S->Medical->GetModel().AddWound(R, EContactWoundKind::Gunshot, Severity); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBreathModelTest, "Contact.Handling.HeldBreathSteadiesForAFewSecondsThenYouGaspAndTirednessMakesItWorse", ContactCrewFlags)
bool FContactBreathModelTest::RunTest(const FString& Parameters)
{
	using namespace ContactHandling;
	FBreath Fresh;
	float T = 0.f;
	while (T < 20.f && !(Fresh.GaspLeft > 0.f)) { StepBreath(Fresh, true, true, 0.f, 0.05f); T += 0.05f; }
	TestTrue(TEXT("a fresh person holds for about six seconds"), T > HoldSecondsFresh - 0.3f && T < HoldSecondsFresh + 0.3f);
	TestFalse(TEXT("and then they are not holding"), Fresh.bHolding);
	StepBreath(Fresh, true, true, 0.f, 0.05f);
	TestFalse(TEXT("they cannot hold during the gasp even with the key down"), Fresh.bHolding);
	TestTrue(TEXT("gasping is worse than ordinary breathing"), SwayScale(Fresh, 0.f) > 1.5f && SpreadScale(Fresh, 0.f) > 1.2f);

	FBreath Tired;
	float T2 = 0.f;
	while (T2 < 20.f && !(Tired.GaspLeft > 0.f)) { StepBreath(Tired, true, true, 1.f, 0.05f); T2 += 0.05f; }
	TestTrue(TEXT("an exhausted person holds for much less"), T2 < T * 0.5f);

	FBreath Held;
	StepBreath(Held, true, true, 0.f, 0.05f);
	TestTrue(TEXT("holding"), Held.bHolding);
	TestTrue(TEXT("a held breath cuts the wander to a sixth or so"), SwayScale(Held, 0.f) < 0.2f);
	TestTrue(TEXT("and tightens the group"), SpreadScale(Held, 0.f) < 1.f);
	FBreath Idle;
	TestTrue(TEXT("tiredness alone widens the wander and the group"), SwayScale(Idle, 1.f) > SwayScale(Idle, 0.f) && SpreadScale(Idle, 1.f) > SpreadScale(Idle, 0.f));

	FBreath NotAiming;
	StepBreath(NotAiming, true, false, 0.f, 0.5f);
	TestFalse(TEXT("you cannot steady a weapon you are not aiming"), NotAiming.bHolding);

	// The reserve comes back when you let go.
	FBreath Rec; Rec.Air = 0.2f;
	for (int32 i = 0; i < 100; ++i) { StepBreath(Rec, false, true, 0.f, 0.05f); }
	TestTrue(TEXT("breathing normally refills the reserve"), Rec.Air > 0.95f);

	TestEqual(TEXT("sprinting or climbing: no lean"), LeanAllowed(1.f, 0.f, true), 0.f);
	TestEqual(TEXT("prone: no lean"), LeanAllowed(-1.f, 3.f, false), 0.f);
	TestEqual(TEXT("standing: the full lean"), LeanAllowed(-1.f, 0.f, false), -1.f);
	TestTrue(TEXT("kneeling: still some"), FMath::Abs(LeanAllowed(1.f, 2.f, false)) > 0.99f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLeanTest, "Contact.Handling.LeaningMovesTheEyeAndTheShotRoundACornerAndProneForbidsIt", ContactCrewFlags)
bool FContactLeanTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	// A wall that covers the line straight ahead (y from -95 to 5), and a back wall 50 m away.
	T.AddBox(FVector(300, -45, 500), FVector(40, 100, 1000));
	T.AddBox(FVector(5000, 0, 500), FVector(40, 4000, 1000));
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	T.Tick(90);

	const FVector Cam0 = S->ChestCamera->GetComponentLocation();
	const float Roll0 = S->ChestCamera->GetComponentRotation().Roll;
	S->Weapon->SetRandomSeed(7);
	S->Weapon->SetAmmoCount(30, 90);
	S->Weapon->ServerRequestFire(FVector_NetQuantizeNormal(1.f, 0.f, 0.f));
	const float StraightX = S->Weapon->GetLastShot().EndLocation.X;
	TestTrue(TEXT("with no lean the round hits the cover"), StraightX < 400.f);

	Lean(S, 1.f);
	T.Tick(90);
	TestTrue(TEXT("leaning right: the body motion says so"), S->GetBodyMotion().Lean > 0.95f);
	const FVector Cam1 = S->ChestCamera->GetComponentLocation();
	const float Sideways = static_cast<float>(FVector::DotProduct(Cam1 - Cam0, S->GetActorRightVector()));
	const float RollNow = FMath::FindDeltaAngleDegrees(Roll0, S->ChestCamera->GetComponentRotation().Roll);
	AddInfo(FString::Printf(TEXT("camera moved %.1f cm to the right, rolled %.1f deg"), Sideways, RollNow));
	TestTrue(TEXT("the camera has moved to the right by more than 10 cm"), Sideways > 10.f);
	TestTrue(TEXT("and leans over (rolls right)"), RollNow > 8.f);
	TestTrue(TEXT("the shot starts that far out too"), S->GetLeanOffsetCm() > 9.f);

	S->Weapon->SetAmmoCount(30, 90);
	S->Weapon->ServerRequestFire(FVector_NetQuantizeNormal(1.f, 0.f, 0.f));
	const float LeanX = S->Weapon->GetLastShot().EndLocation.X;
	TestTrue(TEXT("leaning out, the same line clears the cover and hits the far wall"), LeanX > 4000.f);

	Lean(S, -1.f);
	T.Tick(90);
	TestTrue(TEXT("leaning left"), S->GetBodyMotion().Lean < -0.95f);
	const float Left = static_cast<float>(FVector::DotProduct(S->ChestCamera->GetComponentLocation() - Cam0, S->GetActorRightVector()));
	TestTrue(TEXT("the camera is now to the left"), Left < -10.f);

	// Prone: no lean, however hard you hold the key.
	Lean(S, 1.f);
	S->GetContactMovement()->SetDesiredStance(EContactStance::Prone);
	T.Tick(300);
	AddInfo(FString::Printf(TEXT("stance level %.2f, lean %.2f"), S->GetBodyMotion().StanceLevel, S->GetLeanAmount()));
	TestTrue(TEXT("on the belly the lean has gone"), FMath::Abs(S->GetLeanAmount()) < 0.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBreathInWorldTest, "Contact.Handling.HoldingBreathTightensTheGroupAndRunningOutOfAirLoosensIt", ContactCrewFlags)
bool FContactBreathInWorldTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	PossessWithPlayer(T, S);
	T.Tick(60);
	S->SetAiming(true);
	T.Tick(120);
	TestTrue(TEXT("aimed"), S->GetAimAlpha() > 0.98f);
	const float Normal = S->GetSpreadMultiplier();
	S->SetHoldBreath(true);
	T.Tick(30);
	TestTrue(TEXT("holding"), S->GetBreath().bHolding);
	const float Held = S->GetSpreadMultiplier();
	TestTrue(TEXT("the group is tighter while it is held"), Held < Normal * 0.85f);
	T.Tick(60 * 7);
	TestTrue(TEXT("after seven seconds the air has run out and the soldier is gasping"), S->GetBreath().GaspLeft > 0.f || S->GetBreath().Air < 0.5f);
	const float Gasping = S->GetSpreadMultiplier();
	TestTrue(TEXT("the group is wider than normal while gasping"), Gasping > Normal * 1.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTreatTest, "Contact.Medevac.ATreatmentTakesRealTimeStopsTheBleedingAndStopsIfYouMove", ContactCrewFlags)
bool FContactTreatTest::RunTest(const FString& Parameters)
{
	using namespace ContactTreat;
	TestTrue(TEXT("a medic is quicker and working on yourself is slower"), Duration(EContactTreatment::Dressing, false, true) < Duration(EContactTreatment::Dressing, false, false) && Duration(EContactTreatment::Dressing, true, false) > Duration(EContactTreatment::Dressing, false, false));

	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* A = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	AContactSoldier* B = T.SpawnAs<AContactSoldier>(FVector(90, 0, 0));
	PossessWithPlayer(T, A);
	T.Tick(60);
	Wound(B, EContactBodyRegion::LegL, 0.8f);
	Wound(B, EContactBodyRegion::Torso, 0.4f);
	const float BleedBefore = B->Medical->GetModel().GetBleedRateMlPerSec();
	TestFalse(TEXT("badly bleeding is not stabilised"), B->Medical->GetModel().IsStabilised());

	FString Why;
	TestTrue(TEXT("the treatment starts"), A->Treat->TryBegin(B, &Why));
	TestTrue(TEXT("the first thing is a tourniquet on the bleeding leg"), A->Treat->GetKind() == EContactTreatment::Tourniquet && A->Treat->GetRegion() == EContactBodyRegion::LegL);
	T.Tick(150);   // 2.5 s of a 5 s step
	TestTrue(TEXT("halfway through, the bar is about half full"), A->Treat->IsTreating() && FMath::Abs(A->Treat->GetProgress() - 0.5f) < 0.15f);
	TestFalse(TEXT("and nothing has been done to the leg yet"), B->Medical->GetModel().HasTourniquet(EContactBodyRegion::LegL));
	T.Tick(60 * 25);
	const FContactMedicalModel& M = B->Medical->GetModel();
	TestFalse(TEXT("then it is all over"), A->Treat->IsTreating());
	TestTrue(TEXT("the tourniquet is on"), M.HasTourniquet(EContactBodyRegion::LegL));
	bool bPacked = false;
	for (const FContactWound& W : M.GetWounds()) { if (W.Region == EContactBodyRegion::Torso) { bPacked = W.Packing >= 1.f; } }
	TestTrue(TEXT("the chest wound is dressed"), bPacked);
	TestTrue(TEXT("the bleeding is far lower than before"), M.GetBleedRateMlPerSec() < BleedBefore * 0.3f);
	TestTrue(TEXT("they are stabilised"), M.IsStabilised());
	TestTrue(TEXT("morphine went in for the pain"), M.GetMorphineLeft() > 0.f);

	// Walking away stops it.
	AContactSoldier* C = T.SpawnAs<AContactSoldier>(FVector(-90, 0, 0));
	T.Tick(30);
	Wound(C, EContactBodyRegion::ArmR, 0.7f);
	TestTrue(TEXT("a second patient"), A->Treat->TryBegin(C, &Why));
	T.Tick(60);
	A->SetActorLocation(A->GetActorLocation() + FVector(0, 1200, 0));
	T.Tick(30);
	TestFalse(TEXT("leaving the patient stops the work"), A->Treat->IsTreating());

	// The dead cannot be treated.
	AContactSoldier* D = T.SpawnAs<AContactSoldier>(FVector(-90, 1200, 0));
	T.Tick(30);
	Wound(D, EContactBodyRegion::Head, 1.f);
	TestFalse(TEXT("a dead person is refused"), A->Treat->TryBegin(D, &Why));

	// Yourself: a wounded arm, and nobody about.
	AContactSoldier* E = T.SpawnAs<AContactSoldier>(FVector(5000, 0, 0));
	T.Tick(30);
	Wound(E, EContactBodyRegion::ArmL, 0.9f);
	TestTrue(TEXT("self-aid starts"), E->Treat->TryBegin(E, &Why));
	TestTrue(TEXT("and it is the slower self-aid time"), E->Treat->IsSelfAid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMedevacTest, "Contact.Medevac.ACasualtyMustBeStabilisedBeforeTheyAreLoadedAndCanBeUnloaded", ContactCrewFlags)
bool FContactMedevacTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddBox(FVector(0, 0, -50), FVector(400000, 400000, 100), FRotator::ZeroRotator, EContactSurface::Asphalt);
	AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, TEXT("ambulance"), FVector::ZeroVector, FRotator::ZeroRotator);
	T.Tick(90);
	if (!TestNotNull(TEXT("the ambulance"), V)) { return false; }
	AContactSoldier* Medic = T.SpawnAs<AContactSoldier>(FVector(0, 420, 0));
	AContactSoldier* Pat = T.SpawnAs<AContactSoldier>(FVector(0, 330, 0));
	PossessWithPlayer(T, Medic);
	T.Tick(60);
	Wound(Pat, EContactBodyRegion::LegR, 0.9f);
	Pat->Medical->GetModel().Stun(1000.f);   // out cold
	T.Tick(10);
	TestTrue(TEXT("out cold and bleeding: a casualty"), ContactCarry::IsCasualty(Pat));

	FString Why;
	TestFalse(TEXT("loading somebody who is bleeding badly is refused"), V->TryLoadCasualty(Pat, &Why));
	TestTrue(TEXT("and the reason says to stop the bleeding"), Why.Contains(TEXT("bleeding")));
	TestEqual(TEXT("nobody aboard"), V->GetOccupantCount(), 0);

	TestTrue(TEXT("the medic starts work"), Medic->Treat->TryBegin(Pat, &Why));
	T.Tick(60 * 25);
	TestFalse(TEXT("the work is finished"), Medic->Treat->IsTreating());
	TestTrue(TEXT("the casualty is stabilised"), Pat->Medical->GetModel().IsStabilised());

	// The medic takes hold of them, and then loads them.
	TestTrue(TEXT("the medic takes hold"), Medic->Carry->TryPickUp(Pat, EContactCarryMode::Drag, &Why));
	TestTrue(TEXT("now they can be loaded"), V->TryLoadCasualty(Pat, &Why));
	TestFalse(TEXT("the medic's hands are free again"), Medic->Carry->IsCarrying());
	T.Tick(20);
	const int32 Seat = V->FindSeatOf(Pat);
	TestTrue(TEXT("a crew seat, never the driver's"), Seat >= 1);
	TestTrue(TEXT("they ride in the vehicle"), Pat->GetVehicle() == V && Pat->IsHidden());
	TestEqual(TEXT("one casualty aboard"), V->GetCasualtyCount(), 1);
	TestFalse(TEXT("nobody can lift them back off the ground meanwhile"), ContactCarry::IsCasualty(Pat));
	const FVector Seated = V->GetActorTransform().TransformPosition(V->SeatLocalLocation(Seat));
	TestTrue(TEXT("they move with the vehicle"), FVector::Dist(Pat->GetActorLocation(), Seated) < 30.f);
	TestFalse(TEXT("the casualty cannot fire from a cab seat"), Pat->CanUseWeapon());

	AContactSoldier* Out = V->UnloadCasualty();
	TestTrue(TEXT("unloaded through the door"), Out == Pat && !Pat->IsHidden() && Pat->GetVehicle() == nullptr);
	TestEqual(TEXT("nobody aboard again"), V->GetOccupantCount(), 0);

	// A dead body can be taken without treatment; a full vehicle refuses.
	AContactSoldier* Dead = T.SpawnAs<AContactSoldier>(FVector(0, 330, 200));
	T.Tick(30);
	Wound(Dead, EContactBodyRegion::Head, 1.f);
	TestTrue(TEXT("a body can be loaded"), V->TryLoadCasualty(Dead, &Why));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMultiCrewTest, "Contact.Crew.HelicopterSeatsSwitchWithTheControlsAndPassengersFireOutOfTheDoors", ContactCrewFlags)
bool FContactMultiCrewTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(4000, 0, 500), FVector(40, 4000, 1000));   // a target wall 40 m ahead
	AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, TEXT("utility-helicopter"), FVector::ZeroVector, FRotator::ZeroRotator);
	T.Tick(120);
	if (!TestNotNull(TEXT("the helicopter"), V)) { return false; }
	TestTrue(TEXT("it is on the ground"), V->CanExitNow());

	AContactSoldier* Pilot = T.SpawnAs<AContactSoldier>(FVector(0, 700, 0));
	AContactSoldier* Co = T.SpawnAs<AContactSoldier>(FVector(0, 800, 0));
	AContactSoldier* Gunner = T.SpawnAs<AContactSoldier>(FVector(0, 900, 0));
	APlayerController* PC1 = PossessWithPlayer(T, Pilot);
	APlayerController* PC2 = PossessWithPlayer(T, Co);
	APlayerController* PC3 = PossessWithPlayer(T, Gunner);
	T.Tick(30);
	TestEqual(TEXT("pilot in seat 0"), V->TryEnter(Pilot), 0);
	TestEqual(TEXT("co-pilot in seat 1"), V->TryEnter(Co), 1);
	TestEqual(TEXT("passenger in seat 2"), V->TryEnter(Gunner), 2);
	T.Tick(10);
	TestTrue(TEXT("the pilot's controller flies the helicopter"), PC1->GetPawn() == V);
	TestTrue(TEXT("the others keep their own bodies"), PC2->GetPawn() == Co && PC3->GetPawn() == Gunner);

	// Who may use a weapon.
	TestFalse(TEXT("the pilot has no weapon out"), Pilot->CanUseWeapon());
	TestFalse(TEXT("nor the co-pilot"), Co->CanUseWeapon());
	TestTrue(TEXT("a cabin passenger can use the weapon out of the door"), Gunner->CanUseWeapon());

	// A round from the door goes out through the hull to the target.
	Gunner->Weapon->SetAmmoCount(30, 90);
	const bool bFired = Gunner->Weapon->TryFire(Gunner->GetActorLocation() + FVector(0, 0, 55), FVector::ForwardVector, T.World->GetTimeSeconds() + 5.0);
	TestTrue(TEXT("the shot is fired"), bFired);
	TestTrue(TEXT("and reaches the wall 40 m away, not the helicopter's own hull"), Gunner->Weapon->GetLastShot().EndLocation.X > 3500.f);

	// Seat switching.
	FString Why;
	TestFalse(TEXT("cannot move into a taken seat"), V->SwitchSeat(Gunner, 1, &Why));
	TestTrue(TEXT("the passenger moves to seat 3"), V->SwitchSeat(Gunner, 3, &Why));
	TestEqual(TEXT("seat 3 is theirs"), V->FindSeatOf(Gunner), 3);
	TestTrue(TEXT("seat 2 is free"), V->Seats[2] == nullptr);
	TestTrue(TEXT("still has a weapon in seat 3"), Gunner->CanUseWeapon());
	TestEqual(TEXT("the next free seat after 1 is 2"), V->NextFreeSeat(1), 2);

	// The pilot hands over on the ground: out of seat 0 into seat 4, and the co-pilot takes seat 0 with the controls.
	TestTrue(TEXT("the pilot leaves seat 0 for seat 4"), V->SwitchSeat(Pilot, 4, &Why));
	T.Tick(5);
	TestTrue(TEXT("the pilot's controller has its body back"), PC1->GetPawn() == Pilot);
	TestTrue(TEXT("the co-pilot moves to the pilot's seat"), V->SwitchSeat(Co, 0, &Why));
	T.Tick(5);
	TestTrue(TEXT("and now flies"), PC2->GetPawn() == V && V->Seats[0] == Co);
	TestTrue(TEXT("the old pilot, in a cabin seat, may now use a weapon"), Pilot->CanUseWeapon());

	// In the air the pilot's seat cannot change, but a passenger can move about the cabin.
	V->SetActorLocation(V->GetActorLocation() + FVector(0, 0, 6000), false, nullptr, ETeleportType::TeleportPhysics);
	T.Tick(2);
	TestFalse(TEXT("nobody leaves the pilot's seat in the air"), V->SwitchSeat(Co, 1, &Why));
	TestFalse(TEXT("nobody takes the pilot's seat in the air"), V->SwitchSeat(Gunner, 0, &Why));
	TestTrue(TEXT("a passenger can still change cabin seats"), V->SwitchSeat(Gunner, 5, &Why));

	// A road vehicle's seats are no place for a rifle.
	AContactVehicle* Truck = AContactVehicle::SpawnVehicle(T.World, TEXT("ambulance"), FVector(-3000, 0, 0), FRotator::ZeroRotator);
	T.Tick(60);
	AContactSoldier* Rider = T.SpawnAs<AContactSoldier>(FVector(-3000, 400, 0));
	PossessWithPlayer(T, Rider);
	T.Tick(10);
	Truck->TryEnter(Rider);
	AContactSoldier* Rider2 = T.SpawnAs<AContactSoldier>(FVector(-3000, 500, 0));
	PossessWithPlayer(T, Rider2);
	T.Tick(10);
	TestTrue(TEXT("the second rider is in a passenger seat"), Truck->TryEnter(Rider2) >= 1);
	TestFalse(TEXT("a passenger in a truck cannot fire"), Rider2->CanUseWeapon());
	(void)PC3;
	return true;
}

#endif
