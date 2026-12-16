// CONTACT - tests: every vehicle in the vehicle table can be entered by people (every seat), driven or flown, and left again.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactVehicle.h"
#include "ContactVehicleSpec.h"
#include "Components/BoxComponent.h"
#include "GameFramework/PlayerController.h"
#include "AIController.h"
#include "EngineUtils.h"

#define ContactFleetFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	using ContactVehicles::EKind;

	void BigRoad(FContactTestWorld& T)
	{
		T.AddBox(FVector(0, 0, -50), FVector(4'000'000, 400'000, 100), FRotator::ZeroRotator, EContactSurface::Asphalt);
	}

	/** A soldier in the driver's / pilot's seat, controlled by a player controller. */
	AContactSoldier* PutDriverIn(FContactTestWorld& T, AContactVehicle* V)
	{
		AContactSoldier* Driver = T.SpawnAs<AContactSoldier>(V->GetActorLocation() + FVector(0, 0, 300));
		APlayerController* PC = T.World->SpawnActor<APlayerController>();
		PC->Possess(Driver);
		V->TryEnter(Driver);
		return Driver;
	}

	float Altitude(AContactVehicle* V) { return V->GetAltitudeAglCm() * 0.01f; }
}

// -------------------------------------------------------------------------------------------------------------------- every vehicle, every seat
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFleetSeatsTest, "Contact.Vehicle.EveryVehicleCanBeBoardedInEverySeat", ContactFleetFlags)
bool FContactFleetSeatsTest::RunTest(const FString& Parameters)
{
	const TArray<ContactVehicles::FSpec>& All = ContactVehicles::All();
	TestEqual(TEXT("the table holds the nine vehicles plus the original truck"), All.Num(), 10);
	int32 SeatsTotal = 0;
	for (const ContactVehicles::FSpec& Spec : All)
	{
		FContactTestWorld T;
		BigRoad(T);
		AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, Spec.Slug, FVector(0, 0, 0), FRotator::ZeroRotator);
		if (!TestNotNull(*FString::Printf(TEXT("%s spawned"), *Spec.Slug), V)) { continue; }
		T.Tick(60 * 3);
		TestEqual(*FString::Printf(TEXT("%s has the seats of its table entry"), *Spec.Slug), V->GetSeatCount(), Spec.Seats.Num());
		TestTrue(*FString::Printf(TEXT("%s: at least one seat, at most %d"), *Spec.Slug, ContactVehicles::MaxSeats), V->GetSeatCount() >= 1 && V->GetSeatCount() <= ContactVehicles::MaxSeats);
		TestTrue(*FString::Printf(TEXT("%s: the model loaded and wheels / contact points were found (%d)"), *Spec.Slug, V->GetWheelCount()), V->UsesImportedModel() && (V->GetKind() == EKind::Helicopter || V->GetWheelCount() >= 3));

		TArray<AContactSoldier*> People; APlayerController* FirstPC = nullptr;
		for (int32 i = 0; i < V->GetSeatCount() + 1; ++i)
		{
			AContactSoldier* S = T.SpawnAs<AContactSoldier>(V->GetActorLocation() + FVector(0, 600 + 100 * i, 300));
			People.Add(S);
			APlayerController* PC = T.World->SpawnActor<APlayerController>(); PC->Possess(S); if (i == 0) { FirstPC = PC; }
		}
		T.Tick(60);
		for (int32 i = 0; i < V->GetSeatCount(); ++i)
		{
			TestEqual(*FString::Printf(TEXT("%s: person %d takes seat %d"), *Spec.Slug, i, i), V->TryEnter(People[i]), i);
			// The seat is where the model has it: inside the hull.
			TestTrue(*FString::Printf(TEXT("%s: seat %d is inside the hull (%.0f cm)"), *Spec.Slug, i, V->DistanceToHull(V->GetActorTransform().TransformPosition(V->SeatLocalLocation(i)))), V->DistanceToHull(V->GetActorTransform().TransformPosition(V->SeatLocalLocation(i))) < 100.f);   // a turret crew sit above the hull box
		}
		TestEqual(*FString::Printf(TEXT("%s: one more person does not fit"), *Spec.Slug), V->TryEnter(People.Last()), (int32)INDEX_NONE);
		TestEqual(*FString::Printf(TEXT("%s: full"), *Spec.Slug), V->GetOccupantCount(), V->GetSeatCount());
		TestTrue(*FString::Printf(TEXT("%s: the first person drives (possesses it)"), *Spec.Slug), FirstPC && FirstPC->GetPawn() == V);
		SeatsTotal += V->GetSeatCount();
		{ int32 AICount = 0; for (TActorIterator<AAIController> It(T.World); It; ++It) { ++AICount; } TestEqual(*FString::Printf(TEXT("%s: boarding a vehicle creates no AI controller"), *Spec.Slug), AICount, 0); }

		T.Tick(60 * 2);
		TestTrue(*FString::Printf(TEXT("%s: a full load stays put and upright"), *Spec.Slug), V->IsUpright() && V->GetSpeedMS() < 2.f);
		int32 Out = 0;
		for (int32 i = V->GetSeatCount() - 1; i >= 0; --i) { if (V->Exit(People[i])) { ++Out; } }
		TestEqual(*FString::Printf(TEXT("%s: everyone can get out"), *Spec.Slug), Out, V->GetSeatCount());
		for (int32 i = 0; i < V->GetSeatCount(); ++i)
		{
			TestTrue(*FString::Printf(TEXT("%s: person %d stands beside it, not inside (%.0f cm)"), *Spec.Slug, i, V->DistanceToHull(People[i]->GetActorLocation())), V->DistanceToHull(People[i]->GetActorLocation()) > 20.f);
		}
	}
	AddInfo(FString::Printf(TEXT("%d vehicles, %d seats in all"), All.Num(), SeatsTotal));
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- wheeled
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFleetRoadTest, "Contact.Vehicle.RoadVehiclesAccelerateSteerAndStop", ContactFleetFlags)
bool FContactFleetRoadTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Slug : { TEXT("pickup-truck"), TEXT("offroad-4x4"), TEXT("ambulance"), TEXT("semi-truck") })
	{
		FContactTestWorld T;
		BigRoad(T);
		AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, Slug, FVector::ZeroVector, FRotator::ZeroRotator);
		if (!TestNotNull(Slug, V)) { continue; }
		T.Tick(60 * 3);
		PutDriverIn(T, V);
		TestTrue(*FString::Printf(TEXT("%s settles on all its wheels (%d of %d)"), Slug, V->GetWheelsOnGround(), V->GetWheelCount()), V->GetWheelsOnGround() == V->GetWheelCount());
		const float ZRest = static_cast<float>(V->GetActorLocation().Z);
		float T15 = -1.f, Top = 0.f;
		for (int32 i = 0; i < 60 * 40; ++i)
		{
			V->SetDriveInput(1.f, 0.f, 0.f, false);
			T.Tick(1);
			Top = FMath::Max(Top, V->GetForwardSpeedMS());
			if (T15 < 0.f && V->GetForwardSpeedMS() >= 15.f) { T15 = i / 60.f; }
		}
		AddInfo(FString::Printf(TEXT("%s: 0-15 m/s in %.1f s, top %.1f m/s (%.0f km/h), gear %d, ride height %.0f cm"), Slug, T15, Top, Top * 3.6f, V->GetGear(), ZRest));
		TestTrue(*FString::Printf(TEXT("%s accelerates to a sensible top speed (%.1f m/s)"), Slug, Top), Top > 15.f && Top < 40.f);
		TestTrue(*FString::Printf(TEXT("%s drove forward along its own X"), Slug), V->GetActorLocation().X > 3000.f && FMath::Abs(V->GetActorLocation().Y) < 600.f);

		// Steering at speed turns it.
		const float Yaw0 = V->GetActorRotation().Yaw;
		for (int32 i = 0; i < 60 * 3; ++i) { V->SetDriveInput(0.f, 1.f, 0.f, false); T.Tick(1); }
		const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw0, V->GetActorRotation().Yaw));
		TestTrue(*FString::Printf(TEXT("%s turns when steered (%.0f deg in 3 s)"), Slug, Turned), Turned > 8.f);
		TestTrue(*FString::Printf(TEXT("%s is still upright"), Slug), V->IsUpright());
		for (int32 i = 0; i < 60 * 25 && V->GetSpeedMS() > 0.4f; ++i) { V->SetDriveInput(0.f, 0.f, 1.f, true); T.Tick(1); }
		TestTrue(*FString::Printf(TEXT("%s stops (%.1f m/s)"), Slug, V->GetSpeedMS()), V->GetSpeedMS() < 1.f);
	}
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- tracked
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFleetTrackedTest, "Contact.Vehicle.TracksDriveAndPivotOnTheSpot", ContactFleetFlags)
bool FContactFleetTrackedTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Slug : { TEXT("main-battle-tank"), TEXT("tracked-infantry-fighting-vehicle") })
	{
		FContactTestWorld T;
		BigRoad(T);
		AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, Slug, FVector::ZeroVector, FRotator::ZeroRotator);
		if (!TestNotNull(Slug, V)) { continue; }
		T.Tick(60 * 3);
		PutDriverIn(T, V);
		TestTrue(*FString::Printf(TEXT("%s: all road wheels on the ground (%d of %d)"), Slug, V->GetWheelsOnGround(), V->GetWheelCount()), V->GetWheelCount() >= 8 && V->GetWheelsOnGround() == V->GetWheelCount());
		for (int32 i = 0; i < 60 * 15; ++i) { V->SetDriveInput(1.f, 0.f, 0.f, false); T.Tick(1); }
		const float Sp = V->GetForwardSpeedMS();
		AddInfo(FString::Printf(TEXT("%s: %.1f m/s (%.0f km/h) after 15 s at full throttle"), Slug, Sp, Sp * 3.6f));
		TestTrue(*FString::Printf(TEXT("%s drives forward (%.1f m/s)"), Slug, Sp), Sp > 8.f && Sp < 26.f);
		TestTrue(*FString::Printf(TEXT("%s holds a straight line"), Slug), FMath::Abs(V->GetActorLocation().Y) < 500.f);
		for (int32 i = 0; i < 60 * 10 && V->GetSpeedMS() > 0.3f; ++i) { V->SetDriveInput(0.f, 0.f, 1.f, false); T.Tick(1); }
		TestTrue(*FString::Printf(TEXT("%s stops when braked"), Slug), V->GetSpeedMS() < 0.6f);

		// Skid steering: pivot with no forward input.
		const FVector P0 = V->GetActorLocation(); const float Yaw0 = V->GetActorRotation().Yaw;
		for (int32 i = 0; i < 60 * 5; ++i) { V->SetDriveInput(0.f, 1.f, 0.f, false); T.Tick(1); }
		const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw0, V->GetActorRotation().Yaw));
		const float Wander = static_cast<float>(FVector::Dist2D(P0, V->GetActorLocation())) * 0.01f;
		AddInfo(FString::Printf(TEXT("%s: pivoted %.0f deg in 5 s and moved %.1f m"), Slug, Turned, Wander));
		TestTrue(*FString::Printf(TEXT("%s pivots on the spot (%.0f deg, drifted %.1f m)"), Slug, Turned, Wander), Turned > 40.f && Wander < 6.f);
		TestTrue(*FString::Printf(TEXT("%s is upright after pivoting"), Slug), V->IsUpright());
	}
	return true;
}

// (The helicopter flight tests are in ContactFlightTests.cpp: the old assisted-hover model they covered was replaced by collective / cyclic / pedals.)

// -------------------------------------------------------------------------------------------------------------------- aeroplane
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFleetAircraftTest, "Contact.Vehicle.PropFighterTaxisTakesOffAndFlies", ContactFleetFlags)
bool FContactFleetAircraftTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	BigRoad(T);
	AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, TEXT("vintage-prop-fighter"), FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("fighter"), V)) { return false; }
	T.Tick(60 * 3);
	AContactSoldier* Pilot = PutDriverIn(T, V);
	T.Tick(60);
	TestEqual(TEXT("three contact points (two main wheels and the tail wheel)"), V->GetWheelCount(), 3);
	TestEqual(TEXT("all three on the ground"), V->GetWheelsOnGround(), 3);
	TestTrue(TEXT("it rests level on its gear (not tail-down in the dirt)"), V->IsUpright() && Altitude(V) < 1.f);

	// Taxi, then roll.
	float LiftOffAt = -1.f, MaxAlt = 0.f, MaxSpeed = 0.f;
	for (int32 i = 0; i < 60 * 70; ++i)
	{
		const float Sec = i / 60.f;
		const bool bRotate = V->GetAirspeedMS() > 42.f;
		V->SetDriveInput(bRotate ? -0.30f : 0.f, 0.f, 0.f, false, 1.f);
		T.Tick(1);
		MaxAlt = FMath::Max(MaxAlt, Altitude(V));
		if (i % 300 == 0) { AddInfo(FString::Printf(TEXT("  t=%.0f s  airspeed %.0f m/s  alt %.1f m  pitch %.1f deg  throttle %.2f  x %.0f m"), Sec, V->GetAirspeedMS(), Altitude(V), V->GetActorRotation().Pitch, V->GetThrottleSetting(), V->GetActorLocation().X * 0.01)); }
		MaxSpeed = FMath::Max(MaxSpeed, V->GetAirspeedMS());
		if (LiftOffAt < 0.f && Altitude(V) > 1.f) { LiftOffAt = Sec; }
		if (Altitude(V) > 80.f) { break; }
	}
	AddInfo(FString::Printf(TEXT("lift-off at %.1f s, max %.0f m/s (%.0f km/h), %.0f m up, %.0f m down the runway, throttle %.2f"), LiftOffAt, MaxSpeed, MaxSpeed * 3.6f, MaxAlt, V->GetActorLocation().X * 0.01, V->GetThrottleSetting()));
	TestTrue(*FString::Printf(TEXT("the run stays on the runway axis (%.0f m off)"), V->GetActorLocation().Y * 0.01), FMath::Abs(V->GetActorLocation().Y) < 4000.f);
	TestTrue(*FString::Printf(TEXT("it takes off (%.0f m up)"), MaxAlt), LiftOffAt > 0.f && MaxAlt > 40.f);
	TestTrue(*FString::Printf(TEXT("take-off speed is realistic for a WWII fighter (%.0f m/s)"), MaxSpeed), MaxSpeed > 35.f && MaxSpeed < 120.f);
	TestTrue(TEXT("nobody can step out in the air"), !V->Exit(Pilot));
	// A few seconds of flight: level, then bank.
	for (int32 i = 0; i < 60 * 6; ++i) { V->SetDriveInput(Altitude(V) > 100.f ? 0.1f : -0.1f, 0.f, 0.f, false, 1.f); T.Tick(1); }
	TestTrue(*FString::Printf(TEXT("it keeps flying (%.0f m up, %.0f m/s)"), Altitude(V), V->GetAirspeedMS()), Altitude(V) > 30.f && V->GetAirspeedMS() > 30.f);
	const float Yaw0 = V->GetActorRotation().Yaw;
	for (int32 i = 0; i < 60 * 5; ++i) { V->SetDriveInput(-0.12f, 0.6f, 0.f, false, 1.f); T.Tick(1); }
	const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw0, V->GetActorRotation().Yaw));
	TestTrue(*FString::Printf(TEXT("banking turns it (%.0f deg heading change)"), Turned), Turned > 15.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
