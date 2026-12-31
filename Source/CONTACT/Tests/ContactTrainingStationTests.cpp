// CONTACT - tests: the Training Range's ten stations, and the vehicle damage, guns and mud they are built on.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactMapScenery.h"
#include "ContactTrainingRange.h"
#include "ContactRangeTarget.h"
#include "ContactVehicle.h"
#include "ContactDestruction.h"
#include "ContactBallistics.h"
#include "ContactMedical.h"
#include "ContactBuild.h"
#include "ContactLogistics.h"
#include "ContactTerrain.h"
#include "ContactSoldier.h"

#define ContactStationFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** Into the driver's seat; only somebody with a controller can take it. */
	void Drive(UWorld* World, AContactVehicle* V, AContactSoldier* Who)
	{
		if (!Who->GetController()) { World->SpawnActor<APlayerController>()->Possess(Who); }
		V->TryEnter(Who);
	}

	struct FRangeWorld : FContactTestWorld
	{
		AContactTrainingRange* Range = nullptr;
		AContactSoldier* Me = nullptr;
		FRangeWorld()
		{
			AddBox(FVector(0.0, 0.0, -50.0), FVector(100000.0, 80000.0, 100.0));   // the whole range, not just the middle of it
			AContactMapScenery* S = World->SpawnActorDeferred<AContactMapScenery>(AContactMapScenery::StaticClass(), FTransform::Identity);
			S->Layout = TEXT("training");
			S->FinishSpawning(FTransform::Identity);
			Range = AContactTrainingRange::Find(World);
			Me = SpawnAs<AContactSoldier>(FVector(-29500.0, 0.0, 5.0));
			Tick(5);
		}
		bool Press(const TCHAR* Id)
		{
			const int32 i = Range->FindControl(Id);
			if (i == INDEX_NONE) { return false; }
			Me->SetActorLocation(Range->GetItems()[i].At + FVector(0.0, 0.0, 10.0));
			return Range->Use(Me, i);
		}
		bool Says(const TCHAR* Board, const TCHAR* Text) { return Range->GetBoardText(Board).Contains(Text); }
		AContactRangeTarget* NearestTo(const FVector& At)
		{
			AContactRangeTarget* Best = nullptr;
			for (TActorIterator<AContactRangeTarget> It(World); It; ++It) { if (!Best || FVector::Dist2D(It->GetActorLocation(), At) < FVector::Dist2D(Best->GetActorLocation(), At)) { Best = *It; } }
			return Best;
		}
		AContactVehicle* VehicleAt(const FVector& At, const TCHAR* Slug)
		{
			AContactVehicle* Best = nullptr;
			for (TActorIterator<AContactVehicle> It(World); It; ++It) { if (It->VehicleSlug == Slug && (!Best || FVector::Dist2D(It->GetActorLocation(), At) < FVector::Dist2D(Best->GetActorLocation(), At))) { Best = *It; } }
			return Best;
		}
		void Shoot(AContactRangeTarget* T, const FVector2D& Off = FVector2D::ZeroVector)
		{
			// From 20 m in front of it, a real round.
			const FVector Aim = T->GetActorLocation() + FVector(0.0, -Off.X * -1.0, T->CentreHeight() + Off.Y);
			const FVector From = Aim + T->GetActorForwardVector() * 2000.0;
			Me->Weapon->SimulateBullet(From, (Aim - From).GetSafeNormal(), true, Me);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVehiclePartsTest, "Contact.Vehicle.HitsDamageThePartTheyLandOn", ContactStationFlags)
bool FContactVehiclePartsTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Me = T.SpawnAs<AContactSoldier>(FVector(-4000.0, 0.0, 0.0));
	AContactVehicle* Tank = AContactVehicle::SpawnVehicle(T.World, TEXT("main-battle-tank"), FVector::ZeroVector, FRotator::ZeroRotator);
	AContactVehicle* Truck = AContactVehicle::SpawnVehicle(T.World, TEXT("military-utility-vehicle"), FVector(0.0, 3000.0, 0.0), FRotator::ZeroRotator);
	T.Tick(60);
	using P = EContactVehiclePart;

	int32 Bounced = 0;
	Tank->OnPartHit.AddLambda([&Bounced](const FVector&, P, float, bool bStopped) { Bounced += bStopped ? 1 : 0; });
	const FVector Side = Tank->GetActorLocation() + FVector(0.0, -600.0, 0.0);
	Me->Weapon->SimulateBullet(Side, FVector(0.0, 1.0, 0.0), true, Me);
	TestTrue(TEXT("a rifle round strikes the tank"), Bounced >= 1);
	TestEqual(TEXT("and does nothing to it"), Tank->GetPartHealth(P::Hull), 1.f);

	const FVector Half = Tank->GetGeometry().BoxHalf;
	const FVector Turret = Tank->GetGunPivot();
	TestTrue(TEXT("the turret is the turret"), Tank->PartAt(Turret + FVector(0.0, 0.0, 10.0)) == P::Turret);
	const FVector Track = Tank->GetActorTransform().TransformPosition(FVector(0.0, -Half.Y, -Half.Z));
	TestTrue(TEXT("low on the left is the left track"), Tank->PartAt(Track) == P::LeftRunning);
	const FVector Back = Tank->GetActorTransform().TransformPosition(FVector(-Half.X, 0.0, 0.0));
	TestTrue(TEXT("the tank's engine is at the back"), Tank->PartAt(Back) == P::Engine);

	for (int32 i = 0; i < 12 && Tank->GetPartHealth(P::LeftRunning) > 0.f; ++i) { Tank->TakeBlast(Track, 3.0e6f); }
	TestEqual(TEXT("charges against the track break it"), Tank->GetPartHealth(P::LeftRunning), 0.f);
	TestFalse(TEXT("so it cannot drive"), Tank->CanDrive());
	TestEqual(TEXT("the other track is whole"), Tank->GetPartHealth(P::RightRunning), 1.f);
	Tank->RestoreCondition();
	TestTrue(TEXT("restored"), Tank->CanDrive() && Tank->GetPartHealth(P::LeftRunning) == 1.f);

	// Rifle rounds into the front of a soft vehicle hurt its engine.
	AContactVehicle* Pickup = AContactVehicle::SpawnVehicle(T.World, TEXT("pickup-truck"), FVector(0.0, 6000.0, 0.0), FRotator::ZeroRotator);
	T.Tick(30);
	const FVector Nose = Pickup->GetActorLocation() + FVector(900.0, 0.0, 0.0);
	for (int32 i = 0; i < 30; ++i) { Me->Weapon->SimulateBullet(Nose, FVector(-1.0, 0.0, 0.0), true, Me); }
	TestTrue(*FString::Printf(TEXT("a magazine into the bonnet hurts the engine (%.2f left)"), Pickup->GetPartHealth(P::Engine)), Pickup->GetPartHealth(P::Engine) < 0.95f);
	for (int32 i = 0; i < 40 && !Truck->IsWrecked(); ++i) { ContactExplosion::Detonate(T.World, Truck->GetActorLocation() + FVector(0.0, 0.0, 30.0), 4.0e6f, nullptr, 0.f); }
	TestTrue(TEXT("and enough explosive wrecks it"), Truck->IsWrecked() && Truck->GetEnginePower() == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVehicleGunTest, "Contact.Vehicle.TheTurretGunFiresAndReloads", ContactStationFlags)
bool FContactVehicleGunTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Slug : { TEXT("main-battle-tank"), TEXT("tracked-infantry-fighting-vehicle") })
	{
		FContactTestWorld T;
		T.AddFloor();
		AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, Slug, FVector::ZeroVector, FRotator::ZeroRotator);
		AContactVehicle* Prey = AContactVehicle::SpawnVehicle(T.World, TEXT("pickup-truck"), FVector(12000.0, 0.0, 0.0), FRotator(0.f, 90.f, 0.f));
		AContactRangeTarget* Board = AContactRangeTarget::Spawn(T.World, FVector(12000.0, 2500.0, 0.0), 180.f, EContactTargetFace::Vehicle);
		AContactSoldier* Me = T.SpawnAs<AContactSoldier>(FVector(-900.0, 0.0, 0.0));
		T.Tick(60);
		const FString N(Slug);
		const FVector Pivot = V->GetGunPivot();
		TestFalse(*(N + TEXT(": nobody aboard, nobody fires")), V->FireGun((Prey->GetActorLocation() - Pivot).GetSafeNormal()));
		Drive(T.World, V, Me);
		const int32 Before = V->GetGunRounds();
		TestTrue(*(N + TEXT(": it comes loaded")), Before > 0);
		TestTrue(*(N + TEXT(": the driver fires")), V->FireGun((Prey->GetActorLocation() - Pivot).GetSafeNormal()));
		TestEqual(*(N + TEXT(": one round gone")), V->GetGunRounds(), Before - 1);
		TestFalse(*(N + TEXT(": not again until it has loaded")), V->FireGun(FVector::ForwardVector));
		T.Tick(60);
		TestTrue(*(N + TEXT(": the pickup is damaged")), Prey->GetAirframeHealth() < 1.f);
		TestEqual(*(N + TEXT(": the shooter is not")), V->GetAirframeHealth(), 1.f);
		T.Tick(60 * 6);
		TestTrue(*(N + TEXT(": loaded again")), V->FireGun((Board->GetActorLocation() + FVector(0.0, 0.0, 100.0) - Pivot).GetSafeNormal()));
		T.Tick(60);
		TestFalse(*(N + TEXT(": the target board goes down")), Board->IsUp());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVehicleMudTest, "Contact.Vehicle.MudSlowsWheelsAndTracks", ContactStationFlags)
bool FContactVehicleMudTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Slug : { TEXT("military-utility-vehicle"), TEXT("tracked-infantry-fighting-vehicle") })
	{
		float Speed[2] = {};
		for (int32 k = 0; k < 2; ++k)
		{
			FContactTestWorld T;
			T.AddFloor(k == 0 ? EContactSurface::Soil : EContactSurface::Mud);
			AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, Slug, FVector::ZeroVector, FRotator::ZeroRotator);
			AContactSoldier* Me = T.SpawnAs<AContactSoldier>(FVector(-900.0, 0.0, 0.0));
			T.Tick(30);
			Drive(T.World, V, Me);
			for (int32 i = 0; i < 60 * 5; ++i) { V->SetDriveInput(1.f, 0.f, 0.f, false); T.Tick(1); }
			Speed[k] = V->GetSpeedMS();
		}
		TestTrue(*FString::Printf(TEXT("%s: %.1f m/s on soil, %.1f in mud"), Slug, Speed[0], Speed[1]), Speed[1] < Speed[0] * 0.85f && Speed[1] > 1.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStationTargetsTest, "Contact.Training.EveryTargetLineCanBeShotAndReset", ContactStationFlags)
bool FContactStationTargetsTest::RunTest(const FString& Parameters)
{
	FRangeWorld T;
	if (!TestNotNull(TEXT("range"), T.Range)) { return false; }

	// Every button on the range works and every board says something.
	TSet<FName> Seen;
	int32 Buttons = 0;
	for (const AContactTrainingRange::FItem& I : T.Range->GetItems())
	{
		if (I.Type != EContactRangeItem::Control) { continue; }
		++Buttons;
		TestFalse(*FString::Printf(TEXT("%s is the only one of its name"), *I.Id.ToString()), Seen.Contains(I.Id)); Seen.Add(I.Id);
		TestFalse(*FString::Printf(TEXT("%s is labelled"), *I.Id.ToString()), I.Text().IsEmpty());
	}
	TestTrue(*FString::Printf(TEXT("%d buttons"), Buttons), Buttons > 40);
	for (const TCHAR* B : { TEXT("zero1"), TEXT("lanes"), TEXT("hill"), TEXT("guns"), TEXT("grenades"), TEXT("armor"), TEXT("house"), TEXT("course"), TEXT("medical"), TEXT("building") })
	{
		TestFalse(*FString::Printf(TEXT("%s has something on its board"), B), T.Range->GetBoardText(B).TrimStartAndEnd().IsEmpty());
	}

	// Zeroing: two holes 10 cm apart are a 10 cm group, on the side they were shot at.
	AContactRangeTarget* Paper = T.NearestTo(FVector(-24000.0 + 2500.0, -11500.0, 0.0));
	TestTrue(TEXT("a paper target at 25 m"), Paper && Paper->GetFace() == EContactTargetFace::Paper);
	T.Shoot(Paper, FVector2D(5.0, 0.0)); T.Shoot(Paper, FVector2D(15.0, 0.0));
	T.Tick(20);
	TestEqual(TEXT("both holes are kept"), Paper->GetHits().Num(), 2);
	TestTrue(*FString::Printf(TEXT("the board: %s"), *T.Range->GetBoardText(TEXT("zero1"))), T.Says(TEXT("zero1"), TEXT("GROUP 10.0 cm")) && T.Says(TEXT("zero1"), TEXT("10.0 cm right")));
	TestTrue(TEXT("still standing"), Paper->IsUp());
	TestTrue(TEXT("distance button"), T.Press(TEXT("zero1.distance")));
	TestEqual(TEXT("moved to 50 m"), Paper->GetActorLocation().X, -19000.0);
	TestEqual(TEXT("with a clean face"), Paper->GetHits().Num(), 0);

	// The lines: a hit drops it, it is counted, reset stands it up.
	struct FLine { const TCHAR* Board; const TCHAR* Reset; FVector At; };
	for (const FLine& L : { FLine{ TEXT("lanes"), TEXT("lanes.reset"), FVector(36000.0, 0.0, 0.0) }, FLine{ TEXT("hill"), TEXT("hill.reset"), FVector(4500.0, -25500.0, 0.0) }, FLine{ TEXT("guns"), TEXT("guns.reset"), FVector(-14000.0, 8400.0, 0.0) } })
	{
		AContactRangeTarget* Target = T.NearestTo(L.At);
		TestTrue(*FString::Printf(TEXT("%s: a target stands there"), L.Board), Target && Target->IsUp());
		T.Shoot(Target);
		TestFalse(*FString::Printf(TEXT("%s: one round drops it"), L.Board), Target->IsUp());
		T.Tick(20);
		TestTrue(*FString::Printf(TEXT("%s: counted (%s)"), L.Board, *T.Range->GetBoardText(L.Board)), T.Says(L.Board, TEXT("HITS 1 ")));
		TestTrue(*FString::Printf(TEXT("%s: reset"), L.Board), T.Press(L.Reset) && Target->IsUp());
	}

	// Pop-up: they hide, then show themselves a few at a time.
	T.Press(TEXT("lanes.mode"));
	T.Tick(5);
	int32 Up = 0;
	auto CountUp = [&] { Up = 0; for (TActorIterator<AContactRangeTarget> It(T.World); It; ++It) { Up += It->IsUp() && It->GetFace() == EContactTargetFace::Hostile && FMath::Abs(It->GetActorLocation().Y) < 5800.0 && It->GetActorLocation().X > -20000.0 ? 1 : 0; } return Up; };
	const int32 Hidden = CountUp();
	T.Tick(60 * 8);
	CountUp();
	TestTrue(*FString::Printf(TEXT("some come up (%d, then %d)"), Hidden, Up), Up > Hidden && Up < Hidden + 8);

	// A moving one moves.
	AContactRangeTarget* Mover = T.NearestTo(FVector(-24000.0 + 7500.0, 0.0, 0.0));
	const double Was = Mover->GetActorLocation().Y;
	T.Tick(60);
	TestTrue(TEXT("the mover runs along its rail"), FMath::Abs(Mover->GetActorLocation().Y - Was) > 100.0);

	// Grenades: a charge behind the wall drops the target, the same charge in front of the wall does not.
	AContactRangeTarget* Pit = T.NearestTo(FVector(-22500.0, 14180.0, 0.0));
	const FVector Feet = Pit->GetActorLocation();
	ContactExplosion::Detonate(T.World, Feet + FVector(-170.0, 0.0, 10.0), 0.55e6f, nullptr, 0.f);
	TestTrue(TEXT("the wall protects it"), Pit->IsUp());
	ContactExplosion::Detonate(T.World, Feet + FVector(60.0, 60.0, 10.0), 0.55e6f, nullptr, 0.f);
	TestFalse(TEXT("over the wall it goes down"), Pit->IsUp());
	TestTrue(TEXT("reset"), T.Press(TEXT("grenades.reset")) && Pit->IsUp());
	TestTrue(TEXT("a launcher"), T.Press(TEXT("grenades.launcher")) && T.Me->Weapon->GetActiveKind() == EContactWeapon::GrenadeLauncher);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStationArmorTest, "Contact.Training.AntiArmorSaysWhatWasHit", ContactStationFlags)
bool FContactStationArmorTest::RunTest(const FString& Parameters)
{
	FRangeWorld T;
	if (!TestNotNull(TEXT("range"), T.Range)) { return false; }
	T.Tick(60);
	AContactVehicle* Sled = T.VehicleAt(FVector(1000.0, 21500.0, 0.0), TEXT("offroad-4x4"));
	const double Was = Sled->GetActorLocation().Y;
	T.Tick(60);
	TestTrue(TEXT("the moving vehicle moves"), FMath::Abs(Sled->GetActorLocation().Y - Was) > 200.0);
	for (int32 i = 0; i < 30 && Sled->CanDrive(); ++i) { Sled->TakeBlast(Sled->GetActorLocation(), 4.0e6f); }
	T.Tick(5);
	const double Stopped = Sled->GetActorLocation().Y;
	T.Tick(30);
	TestTrue(TEXT("and stops when it is knocked out"), FMath::Abs(Sled->GetActorLocation().Y - Stopped) < 1.0);

	AContactVehicle* Tank = T.VehicleAt(FVector(6000.0, 22400.0, 0.0), TEXT("main-battle-tank"));
	ContactExplosion::Detonate(T.World, Tank->GetGunPivot() + Tank->GetActorForwardVector() * 60.0, 3.0e6f, nullptr, 0.f);
	T.Tick(20);
	TestTrue(*FString::Printf(TEXT("the board: %s"), *T.Range->GetBoardText(TEXT("armor"))), T.Says(TEXT("armor"), TEXT("TANK, ")) && T.Says(TEXT("armor"), TEXT("turret -")) && T.Says(TEXT("armor"), TEXT("MOVING 4X4")));
	TestTrue(TEXT("reset"), T.Press(TEXT("armor.reset")));
	T.Tick(20);
	Tank = T.VehicleAt(FVector(6000.0, 22400.0, 0.0), TEXT("main-battle-tank"));
	TestTrue(TEXT("a sound tank stands there again"), Tank && Tank->GetPartHealth(EContactVehiclePart::Turret) == 1.f && T.Says(TEXT("armor"), TEXT("No hits yet")));
	TestTrue(TEXT("an RPG"), T.Press(TEXT("armor.take")) && T.Me->Weapon->GetActiveKind() == EContactWeapon::Rpg);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStationHouseTest, "Contact.Training.TheKillHouseKeepsTimeAndScore", ContactStationFlags)
bool FContactStationHouseTest::RunTest(const FString& Parameters)
{
	FRangeWorld T;
	if (!TestNotNull(TEXT("range"), T.Range)) { return false; }
	auto Standing = [&](EContactTargetFace Face)
	{
		TArray<AContactRangeTarget*> Out;
		for (TActorIterator<AContactRangeTarget> It(T.World); It; ++It)
		{
			const FVector At = It->GetActorLocation();
			if (It->IsUp() && It->GetFace() == Face && At.X > -33000.0 && At.X < -31000.0 && At.Y > -16300.0 && At.Y < -14700.0) { Out.Add(*It); }
		}
		return Out;
	};
	TestEqual(TEXT("empty before a run"), Standing(EContactTargetFace::Hostile).Num(), 0);
	FString First;
	bool bVaries = false;
	for (int32 k = 0; k < 6; ++k)
	{
		T.Press(TEXT("house.start"));
		FString Plan;
		for (const AContactRangeTarget* B : Standing(EContactTargetFace::Hostile)) { Plan += B->GetName(); }
		if (k == 0) { First = Plan; }
		bVaries |= Plan != First;
	}
	TestTrue(TEXT("a different arrangement each time"), bVaries);
	TestEqual(TEXT("six hostile"), Standing(EContactTargetFace::Hostile).Num(), 6);
	TestEqual(TEXT("three friendly"), Standing(EContactTargetFace::Friendly).Num(), 3);
	T.Tick(20);
	TestTrue(TEXT("it waits at the door"), T.Says(TEXT("house"), TEXT("GO IN")));
	T.Me->SetActorLocation(FVector(-32600.0, -15100.0, 100.0));
	T.Tick(60 * 2);
	TestTrue(*FString::Printf(TEXT("the clock runs inside (%s)"), *T.Range->GetBoardText(TEXT("house"))), T.Says(TEXT("house"), TEXT("TIME ")));
	Standing(EContactTargetFace::Friendly)[0]->TakeRound(FVector(-32000.0, -15500.0, 110.0), FVector::ForwardVector, T.Me);
	for (AContactRangeTarget* B : Standing(EContactTargetFace::Hostile)) { B->TakeRound(B->GetActorLocation() + FVector(0.0, 0.0, 110.0), FVector::ForwardVector, T.Me); }
	T.Tick(20);
	TestTrue(*FString::Printf(TEXT("done: %s"), *T.Range->GetBoardText(TEXT("house"))), T.Says(TEXT("house"), TEXT("CLEAR IN 7.")) && T.Says(TEXT("house"), TEXT("FRIENDLIES HIT 1")) && T.Says(TEXT("house"), TEXT("BEST 7.")));
	TestTrue(TEXT("reset empties it"), T.Press(TEXT("house.reset")) && Standing(EContactTargetFace::Friendly).Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStationCourseTest, "Contact.Training.TheVehicleCourseTimesALap", ContactStationFlags)
bool FContactStationCourseTest::RunTest(const FString& Parameters)
{
	FRangeWorld T;
	if (!TestNotNull(TEXT("range"), T.Range)) { return false; }
	AContactVehicle* V = T.VehicleAt(FVector(-27400.0, 18500.0, 0.0), TEXT("military-utility-vehicle"));
	TestTrue(TEXT("a vehicle waits at the start"), V && FVector::Dist2D(V->GetActorLocation(), FVector(-27400.0, 18500.0, 0.0)) < 100.0);
	Drive(T.World, V, T.Me);
	const FVector2D Way[] = { { -28300.0, 18500.0 }, { -30000.0, 18500.0 }, { -33000.0, 18500.0 }, { -35500.0, 22100.0 }, { -32000.0, 25500.0 }, { -28000.0, 25600.0 }, { -28300.0, 18500.0 } };
	for (const FVector2D& W : Way)
	{
		V->SetActorLocation(FVector(W.X, W.Y, V->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		T.Tick(20);
	}
	TestTrue(*FString::Printf(TEXT("a lap is timed: %s"), *T.Range->GetBoardText(TEXT("course"))), T.Says(TEXT("course"), TEXT("LAST 1.")));
	TestTrue(TEXT("a tank and an IFV to shoot from"), T.VehicleAt(FVector(-26300.0, 25000.0, 0.0), TEXT("main-battle-tank"))->HasGun() && T.VehicleAt(FVector(-26300.0, 26900.0, 0.0), TEXT("tracked-infantry-fighting-vehicle"))->HasGun());
	V->Exit(T.Me);
	TestTrue(TEXT("reset"), T.Press(TEXT("course.reset")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStationGroundTest, "Contact.Training.TheCourseCanBeDrivenOnTheRealGround", ContactStationFlags)
bool FContactStationGroundTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	AContactTerrainStreamer* Ground = T.World->SpawnActorDeferred<AContactTerrainStreamer>(AContactTerrainStreamer::StaticClass(), FTransform::Identity);
	Ground->Seed = ContactMaps::FindMap(TEXT("training"))->TerrainSeed;
	Ground->FinishSpawning(FTransform::Identity);
	Ground->BuildAround(FVector(-32000.0, 21000.0, 0.0), 12000.f, true);
	auto Under = [&](double X, double Y)
	{
		FHitResult Hit;
		FCollisionQueryParams Q; Q.bReturnPhysicalMaterial = true;
		if (!T.World->LineTraceSingleByChannel(Hit, FVector(X, Y, 1000.0), FVector(X, Y, -1000.0), ECC_Visibility, Q)) { return EContactSurface::Default; }
		return ContactSurface::Refine(Hit.GetActor(), Hit.ImpactPoint, Hit.ImpactNormal, Hit.PhysMaterial.IsValid() ? ContactSurface::FromPhysicalSurface(Hit.PhysMaterial->SurfaceType) : EContactSurface::Default);
	};
	TestTrue(TEXT("the mud is mud to a wheel"), Under(-35500.0, 22000.0) == EContactSurface::Mud);
	TestFalse(TEXT("and the ground beside it is not"), Under(-34300.0, 22000.0) == EContactSurface::Mud);

	struct FRun { const TCHAR* Name; FVector From; float Yaw; FVector To; };
	const FRun Runs[] =
	{
		{ TEXT("both slopes"), FVector(-27800.0, 18500.0, 0.0), 180.f, FVector(-34400.0, 18500.0, 0.0) },
		{ TEXT("the mud"), FVector(-35500.0, 19700.0, 0.0), 90.f, FVector(-35500.0, 24300.0, 0.0) },
		{ TEXT("the ford"), FVector(-34300.0, 25500.0, 0.0), 0.f, FVector(-30000.0, 25500.0, 0.0) },
	};
	for (const TCHAR* Slug : { TEXT("military-utility-vehicle"), TEXT("tracked-infantry-fighting-vehicle"), TEXT("main-battle-tank") })
	{
		for (const FRun& R : Runs)
		{
			AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, Slug, R.From, FRotator(0.f, R.Yaw, 0.f));
			AContactSoldier* Me = T.SpawnAs<AContactSoldier>(R.From + FVector(0.0, 0.0, 300.0));
			Drive(T.World, V, Me);
			T.Tick(30);
			const FVector Dir = (R.To - R.From).GetSafeNormal();
			const double Far = FVector::Dist(R.To, R.From);
			int32 Frames = 0;
			while (Frames < 60 * 40 && FVector::DotProduct(V->GetActorLocation() - R.From, Dir) < Far)
			{
				V->SetDriveInput(V->GetSpeedMS() < 8.f ? 1.f : 0.f, 0.f, 0.f, false);
				T.Tick(1);
				++Frames;
			}
			TestTrue(*FString::Printf(TEXT("%s gets through %s (%.1f s, %.0f of %.0f m)"), Slug, R.Name, Frames / 60.f, FVector::DotProduct(V->GetActorLocation() - R.From, Dir) * 0.01, Far * 0.01), Frames < 60 * 40 && V->IsUpright());
			TestTrue(*FString::Printf(TEXT("%s is not damaged by %s"), Slug, R.Name), V->GetAirframeHealth() >= 1.f);
			V->Exit(Me);
			V->Destroy();
			Me->Destroy();
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStationMedicalTest, "Contact.Training.CasualtiesCanBeTreatedAndComeRound", ContactStationFlags)
bool FContactStationMedicalTest::RunTest(const FString& Parameters)
{
	FRangeWorld T;
	if (!TestNotNull(TEXT("range"), T.Range)) { return false; }
	TArray<AContactSoldier*> Hurt;
	for (TActorIterator<AContactSoldier> It(T.World); It; ++It) { if (*It != T.Me) { Hurt.Add(*It); } }
	if (!TestEqual(TEXT("four casualties"), Hurt.Num(), 4)) { return false; }
	for (AContactSoldier* C : Hurt) { TestNull(TEXT("nobody controls them"), C->GetController()); }
	const float Blood = Hurt[0]->Medical->GetModel().GetBloodMl();
	T.Tick(60 * 3);
	TestEqual(TEXT("nobody bleeds while the player is away"), Hurt[0]->Medical->GetModel().GetBloodMl(), Blood);
	TestTrue(TEXT("supplies"), T.Press(TEXT("medical.take")) && T.Me->Build->MedicalSupplies == 20);
	T.Tick(60 * 3);
	TestTrue(*FString::Printf(TEXT("they bleed when he comes: %.0f of %.0f ml, %.1f ml/s, he is at %s, they at %s, ticking %d [%s]"), Hurt[0]->Medical->GetModel().GetBloodMl(), Blood, Hurt[0]->Medical->GetModel().GetBleedRateMlPerSec(), *T.Me->GetActorLocation().ToCompactString(), *Hurt[0]->GetActorLocation().ToCompactString(), Hurt[0]->Medical->IsComponentTickEnabled() ? 1 : 0, *T.Range->GetBoardText(TEXT("medical"))), Hurt[0]->Medical->GetModel().GetBloodMl() < Blood);
	for (AContactSoldier* C : Hurt)
	{
		FContactMedicalModel& M = C->Medical->GetModel();
		TestFalse(TEXT("out cold"), M.IsConscious());
		for (int32 i = 0; i < 8; ++i)
		{
			EContactBodyRegion R;
			const EContactTreatment N = M.NextTreatment(R);
			if (N == EContactTreatment::Tourniquet) { M.ApplyTourniquet(R); } else if (N == EContactTreatment::Dressing) { M.PackWound(R); } else { break; }
		}
	}
	T.Tick(60 * 4);
	for (int32 i = 0; i < Hurt.Num(); ++i) { TestTrue(*FString::Printf(TEXT("casualty %d comes round (%s)"), i + 1, *T.Range->GetBoardText(TEXT("medical"))), Hurt[i]->Medical->GetModel().IsConscious()); }
	TestTrue(TEXT("new ones on request"), T.Press(TEXT("medical.reset")));
	T.Tick(5);
	int32 Fresh = 0;
	for (TActorIterator<AContactSoldier> It(T.World); It; ++It) { Fresh += *It != T.Me && !It->Medical->GetModel().IsConscious() ? 1 : 0; }
	TestEqual(TEXT("four fresh casualties"), Fresh, 4);

	// The building area.
	TestTrue(TEXT("build supplies"), T.Press(TEXT("building.take")) && T.Me->Build->BuildPoints == 500);
	TestNotNull(TEXT("a depot on the player's side"), ContactLogistics::FindDepot(T.World, FVector(-34500.0, -25000.0, 0.0), T.Me->GetFaction().Side, 2000.f));
	AContactBuiltPiece::SpawnAt(T.World, FName(ContactBuild::At(0)->Id), FTransform(FVector(-32000.0, -26000.0, 0.0)));
	T.Tick(20);
	TestTrue(TEXT("counted"), T.Says(TEXT("building"), TEXT("PIECES BUILT 1")));
	T.Press(TEXT("building.clear"));
	T.Tick(20);
	TestTrue(TEXT("cleared"), T.Says(TEXT("building"), TEXT("PIECES BUILT 0")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
