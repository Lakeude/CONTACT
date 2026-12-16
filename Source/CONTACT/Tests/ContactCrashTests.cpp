// CONTACT - tests: what a crash does to the people inside a vehicle, and what happens to a crew who cannot sit up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactVehicle.h"
#include "ContactMedical.h"
#include "Components/BoxComponent.h"
#include "GameFramework/PlayerController.h"

#define ContactCrashFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	void Road(FContactTestWorld& T)
	{
		T.AddBox(FVector(0, 0, -50), FVector(4'000'000, 400'000, 100), FRotator::ZeroRotator, EContactSurface::Asphalt);
	}

	struct FCrew
	{
		AContactVehicle* V = nullptr;
		AContactSoldier* Driver = nullptr;
		AContactSoldier* Passenger = nullptr;
	};

	/** Spawns the vehicle, optionally already rolling at SpeedCmS (set on the empty vehicle, then left to settle: a jump in speed is a crash), and boards two people. */
	FCrew Board(FContactTestWorld& T, const TCHAR* Slug, float SpeedCmS = 0.f)
	{
		FCrew C;
		C.V = AContactVehicle::SpawnVehicle(T.World, Slug, FVector::ZeroVector, FRotator::ZeroRotator);
		T.Tick(90);
		if (SpeedCmS > 0.f)
		{
			C.V->Chassis->SetPhysicsLinearVelocity(FVector(SpeedCmS, 0, 0));
			T.Tick(20);
		}
		C.Driver = T.SpawnAs<AContactSoldier>(C.V->GetActorLocation() + FVector(0, 600, 300));
		C.Passenger = T.SpawnAs<AContactSoldier>(C.V->GetActorLocation() + FVector(0, 700, 300));
		APlayerController* PC = T.World->SpawnActor<APlayerController>(); PC->Possess(C.Driver);
		APlayerController* PC2 = T.World->SpawnActor<APlayerController>(); PC2->Possess(C.Passenger);
		T.Tick(30);
		C.V->TryEnter(C.Driver);
		C.V->TryEnter(C.Passenger);
		return C;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCrashEjectTest, "Contact.Crash.AHardCrashHurtsTheCrewAndThrowsThemOutAsRagdolls", ContactCrashFlags)
bool FContactCrashEjectTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	Road(T);
	T.AddBox(FVector(4500, 0, 200), FVector(200, 3000, 400));   // a wall, 45 m ahead
	FCrew C = Board(T, TEXT("offroad-4x4"), 2300.f);   // 83 km/h
	if (!TestTrue(TEXT("two aboard"), C.V && C.V->GetOccupantCount() == 2)) { return false; }
	double HitAt = -1.0; float Peak = 0.f;
	for (int32 i = 0; i < 60 * 6; ++i)
	{
		T.Step(1.f / 60.f);
		if (HitAt < 0.0 && C.V->GetLastCrashDeltaVMS() > AContactVehicle::RestrainedDeltaVMS) { HitAt = i / 60.0; }
		Peak = FMath::Max(Peak, C.V->GetLastCrashDeltaVMS());
	}
	AddInfo(FString::Printf(TEXT("the 4x4 hit the wall at ~%.1f s: change of speed %.1f m/s"), HitAt, Peak));
	TestTrue(TEXT("the crash was detected as a hard one"), Peak > AContactVehicle::EjectionDeltaVMS);
	TestEqual(TEXT("nobody is left aboard"), C.V->GetOccupantCount(), 0);
	for (AContactSoldier* S : { C.Driver, C.Passenger })
	{
		const bool bHurt = S->Medical->GetModel().GetWounds().Num() > 0 || S->Medical->GetModel().GetStunLeft() > 0.f || S->Medical->IsDeadAnywhere();
		AddInfo(FString::Printf(TEXT("%s: %d wound(s), blood %.0f%%, dead=%d, conscious=%d, ragdoll=%d"), *S->GetName(), S->Medical->GetModel().GetWounds().Num(), S->Medical->GetModel().GetBloodFraction() * 100.f, S->Medical->IsDeadAnywhere(), S->Medical->GetModel().IsConscious(), S->SoldierBody ? S->SoldierBody->IsRagdoll() : false));
		TestTrue(TEXT("hurt by it"), bHurt);
		TestFalse(TEXT("visible again"), S->IsHidden());
		TestTrue(TEXT("not left inside the vehicle's hull"), C.V->DistanceToHull(S->GetActorLocation()) > 0.f);
		TestTrue(TEXT("a body on the ground (ragdoll) or dead"), (S->SoldierBody && S->SoldierBody->IsRagdoll()) || S->IsIncapacitated());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCrashDirectTest, "Contact.Crash.AnEjectedCrewIsFlungWithTheVehiclesMomentumAndTheDriverGetsTheirBodyBack", ContactCrashFlags)
bool FContactCrashDirectTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	Road(T);
	FCrew C = Board(T, TEXT("offroad-4x4"));
	if (!TestTrue(TEXT("two aboard"), C.V && C.V->GetOccupantCount() == 2)) { return false; }
	APlayerController* PC = Cast<APlayerController>(C.V->GetController());
	TestTrue(TEXT("the driver is driving"), PC != nullptr);
	const FVector Before = C.Driver->GetActorLocation();
	C.V->CrashCrew(16.f, FVector(2000, 0, 0));
	TestEqual(TEXT("everybody is out"), C.V->GetOccupantCount(), 0);
	TestTrue(TEXT("the player is back in their own body"), PC && PC->GetPawn() == C.Driver);
	// A bare PlayerController in a test world has no connection, so its pawn would wait for client moves that never come: let go of it so the body moves on its own.
	PC->UnPossess();
	T.Tick(30);
	AddInfo(FString::Printf(TEXT("driver flung to X=%.0f (from %.0f), ragdoll=%d, limp=%d"), C.Driver->GetActorLocation().X, Before.X, C.Driver->SoldierBody->IsRagdoll(), C.Driver->IsLimp()));
	TestTrue(TEXT("thrown forward by the vehicle's momentum"), C.Driver->GetActorLocation().X > Before.X + 100.0);
	TestTrue(TEXT("limp (ragdoll)"), C.Driver->IsLimp() && C.Driver->SoldierBody->IsRagdoll());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGentleBumpTest, "Contact.Crash.AGentleBumpDoesNotHurtAnyone", ContactCrashFlags)
bool FContactGentleBumpTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	Road(T);
	T.AddBox(FVector(1100, 0, 200), FVector(200, 3000, 400));   // its face is at X = 1000
	FCrew C = Board(T, TEXT("offroad-4x4"), 800.f);   // 29 km/h, scrubbing off speed as it goes, into a wall
	if (!TestTrue(TEXT("two aboard"), C.V && C.V->GetOccupantCount() == 2)) { return false; }
	T.Tick(60 * 5);
	AddInfo(FString::Printf(TEXT("bump: change of speed %.1f m/s"), C.V->GetLastCrashDeltaVMS()));
	AddInfo(FString::Printf(TEXT("bump: the vehicle ended at X=%.0f (wall face at 1000)"), C.V->GetActorLocation().X));
	TestTrue(TEXT("it did run into the wall (the impact was felt: over 1 m/s)"), C.V->GetLastCrashDeltaVMS() > 1.f);
	TestTrue(TEXT("a bump is under what a belt takes up"), C.V->GetLastCrashDeltaVMS() <= AContactVehicle::RestrainedDeltaVMS + 0.01f);
	TestEqual(TEXT("both still aboard"), C.V->GetOccupantCount(), 2);
	TestTrue(TEXT("not hurt"), C.Driver->Medical->GetModel().GetWounds().Num() == 0 && C.Passenger->Medical->GetModel().GetWounds().Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCrewOutColdTest, "Contact.Crash.ACrewmanWhoIsOutColdSlumpsOutOfTheirSeatAsARagdoll", ContactCrashFlags)
bool FContactCrewOutColdTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	Road(T);
	FCrew C = Board(T, TEXT("offroad-4x4"));
	if (!TestTrue(TEXT("two aboard"), C.V && C.V->GetOccupantCount() == 2)) { return false; }
	C.Passenger->Medical->GetModel().Stun(20.f);
	T.Tick(120);
	TestEqual(TEXT("the one who is out cold is no longer in a seat"), C.V->GetOccupantCount(), 1);
	TestTrue(TEXT("the driver is still driving"), C.V->Seats[0] == C.Driver);
	TestTrue(TEXT("the casualty is a ragdoll on the ground beside it"), C.Passenger->SoldierBody->IsRagdoll() && !C.Passenger->IsHidden());
	// A dead driver as well.
	C.Driver->Medical->ApplyProjectileHit(C.Driver->GetActorLocation() + FVector(0, 0, 70), FVector(0, 1, 0), 5000.f);
	T.Tick(120);
	TestEqual(TEXT("the dead driver has left the wheel"), C.V->GetOccupantCount(), 0);
	TestTrue(TEXT("and lies as a ragdoll"), C.Driver->SoldierBody->IsRagdoll());
	return true;
}

#endif
