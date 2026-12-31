// CONTACT - tests: the weapon in the hands against walls, corners, doorways, cover and vehicles. What is measured is the drawn model itself: every
// vertex of the gun, every frame, against the solid it is pushed at.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactChestCameraComponent.h"
#include "ContactAnimInstance.h"
#include "ContactVehicle.h"
#include "ContactProcBuilding.h"
#include "ContactMovementComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "StaticMeshResources.h"

#define ContactWallFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	struct FSolid { FVector Center, Half; FQuat Rot = FQuat::Identity; };

	struct FGunRig
	{
		FContactTestWorld T;
		AContactSoldier* S = nullptr;
		APlayerController* PC = nullptr;
		TArray<FSolid> Solids;
		TArray<FVector> Points;   // the gun, in its own frame

		// what the last run measured
		double Deepest = 0.0, StepCm = 0.0, StepDeg = 0.0, OffGrip = 0.0, WristBend = 0.0;
		double LensIn = 0.0;      // how far what the lens cuts away in front of it reaches into something
		int32 Reversals = 0;
		float MaxAmount = 0.f;
		FString JoltTrace;        // the frames up to the biggest step

		FString State(int32 Frame) const
		{
			const FContactWeaponContact& C = S->GetWeaponContact();
			const FRotator Gun = InBody().Rotator();
			return FString::Printf(TEXT(" {%d: body %.0f,%.0f amount %.2f wanted %.2f way %d lean %.2f gun %.0f/%.0f}"), Frame, S->GetActorLocation().X, S->GetActorLocation().Y,
				C.GetAmount(), C.GetWanted(), static_cast<int32>(C.GetWay()), C.GetLean(), Gun.Pitch, Gun.Yaw);
		}

		FGunRig()
		{
			T.AddFloor();
			S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
			PC = T.World->SpawnActor<APlayerController>();
			PC->SetAsLocalPlayerController();
			PC->Possess(S);
			T.Tick(60);
		}

		void Wall(const FVector& Center, const FVector& Size, const FRotator& R = FRotator::ZeroRotator)
		{
			T.AddBox(Center, Size, R);
			Solids.Add({ Center, Size * 0.5, R.Quaternion() });
		}

		void Take(EContactWeapon Kind)
		{
			S->Weapon->SetCarried({ UContactWeaponComponent::FKitEntry{ Kind, 4 } });
			T.Tick(90);
			Points.Reset();
			const FTransform Inv = S->HeldItemWorld.Inverse();
			for (const UStaticMeshComponent* M : S->GetHeldModel().Meshes)
			{
				if (!M || !M->GetStaticMesh() || !M->GetStaticMesh()->GetRenderData()) { continue; }
				const FPositionVertexBuffer& Pos = M->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
				for (uint32 i = 0; i < Pos.GetNumVertices(); ++i) { Points.Add(Inv.TransformPosition(M->GetComponentTransform().TransformPosition(FVector(Pos.VertexPosition(i))))); }
			}
		}

		void Place(const FVector& Feet, float Yaw)
		{
			S->SetActorLocation(Feet + FVector(0, 0, S->GetSimpleCollisionHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation(FRotator(0.f, Yaw, 0.f));
			T.Tick(60);
		}

		double DepthNow() const
		{
			double Worst = 0.0;
			for (const FSolid& B : Solids)
			{
				const FTransform ToBox = S->HeldItemWorld * FTransform(B.Rot, B.Center).Inverse();
				for (const FVector& P : Points)
				{
					const FVector L = ToBox.TransformPosition(P).GetAbs();
					Worst = FMath::Max(Worst, FMath::Min3(B.Half.X - L.X, B.Half.Y - L.Y, B.Half.Z - L.Z));
				}
			}
			return Worst;
		}

		FTransform InBody() const { return S->HeldItemWorld * FTransform(FRotator(0.f, S->GetBodyMotion().TorsoYaw, 0.f), S->GetBodyMotion().FeetLocation).Inverse(); }

		void Run(int32 Frames, TFunctionRef<void(int32)> Do)
		{
			Deepest = StepCm = StepDeg = OffGrip = WristBend = LensIn = 0.0;
			Reversals = 0; MaxAmount = 0.f; JoltTrace.Reset();
			FString Before[2];
			FTransform Last = InBody();
			float LastAmount = S->GetWeaponContact().GetAmount(), LastMove = 0.f;
			auto At = [&](const FName& Bone) { return S->SoldierBody->GetBoneLocation(Bone, EBoneSpaces::WorldSpace); };
			for (int32 i = 0; i < Frames; ++i)
			{
				Do(i);
				T.Tick(1);
				Deepest = FMath::Max(Deepest, DepthNow());
				const FVector Lens = S->ChestCamera->GetComponentLocation() + S->ChestCamera->GetForwardVector() * 10.0;
				for (const FSolid& B : Solids)
				{
					const FVector L = FTransform(B.Rot, B.Center).InverseTransformPosition(Lens).GetAbs();
					LensIn = FMath::Max(LensIn, FMath::Min3(B.Half.X - L.X, B.Half.Y - L.Y, B.Half.Z - L.Z));
				}
				const FTransform Now = InBody();
				const FVector Grip = S->HeldRightGripLocal;
				const double Cm = FVector::Dist(Now.TransformPosition(Grip), Last.TransformPosition(Grip));
				const double Deg = FMath::RadiansToDegrees(static_cast<double>(Now.GetRotation().AngularDistance(Last.GetRotation())));
				const FString Here = State(i);
				if ((Cm > 6.0 && Cm > StepCm) || (Deg > 14.0 && Deg > StepDeg)) { JoltTrace = Before[0] + Before[1] + Here; }
				Before[0] = Before[1]; Before[1] = Here;
				StepCm = FMath::Max(StepCm, Cm);
				StepDeg = FMath::Max(StepDeg, Deg);
				Last = Now;
				const float Amount = S->GetWeaponContact().GetAmount(), Move = Amount - LastAmount;
				if (FMath::Abs(Move) > 0.004f) { Reversals += Move * LastMove < 0.f ? 1 : 0; LastMove = Move; }
				LastAmount = Amount;
				MaxAmount = FMath::Max(MaxAmount, Amount);
				if (S->SoldierBody && S->SoldierBody->IsBound())
				{
					OffGrip = FMath::Max(OffGrip, FVector::Dist(S->HeldItemWorld.InverseTransformPosition(At(TEXT("RightHand"))), S->HoldRightWristLocal));
					OffGrip = FMath::Max(OffGrip, FVector::Dist(S->HeldItemWorld.InverseTransformPosition(At(TEXT("LeftHand"))), S->HoldLeftWristLocal));
					for (int32 Side = 0; Side < 2; ++Side)
					{
						const FVector Wrist = At(Side ? TEXT("RightHand") : TEXT("LeftHand"));
						const FVector Fore = (Wrist - At(Side ? TEXT("RightForeArm") : TEXT("LeftForeArm"))).GetSafeNormal();
						const FVector Hand = (At(ContactFingers::SoldierBone(Side, 2, 0)) - Wrist).GetSafeNormal();
						WristBend = FMath::Max(WristBend, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fore, Hand), -1.0, 1.0))));
					}
				}
			}
		}

		FString Report() const
		{
			return FString::Printf(TEXT("deepest %.2f cm | step %.1f cm %.1f deg | off grip %.1f cm | wrist %.0f deg | amount %.2f (max %.2f) way %d | lens in %.1f cm | reversals %d%s"),
				Deepest, StepCm, StepDeg, OffGrip, WristBend, S->GetWeaponContact().GetAmount(), MaxAmount, static_cast<int32>(S->GetWeaponContact().GetWay()), LensIn, Reversals, *JoltTrace);
		}
	};

	const EContactWeapon Kinds[] = { EContactWeapon::Carbine, EContactWeapon::Pistol, EContactWeapon::Shotgun };
	constexpr double Allowed = 1.0;   // cm of the model that may be inside something, in the worst frame
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWallWalkTest, "Contact.WeaponContact.WalkingIntoAWallPushesTheGunBackAndItReturns", ContactWallFlags)
bool FContactWallWalkTest::RunTest(const FString& Parameters)
{
	FGunRig R;
	R.Wall(FVector(400, 0, 150), FVector(100, 1000, 300));   // its face is at x = 350
	for (const EContactWeapon Kind : Kinds)
	{
		R.S->SetAiming(false);
		R.Place(FVector(0, 0, 0), 0.f);
		R.Take(Kind);
		if (!TestTrue(TEXT("the model's vertices"), R.Points.Num() > 100)) { return false; }
		for (int32 Aimed = 0; Aimed < 2; ++Aimed)
		{
			const FString Who = FString::Printf(TEXT("%s aim %d "), ContactWeapons::ModelSlug(Kind), Aimed);
			R.S->SetAiming(Aimed == 1);
			R.Place(FVector(0, 0, 0), 0.f);
			R.T.Tick(60);
			TestEqual(Who + TEXT("in the open nothing holds it"), R.S->GetWeaponContact().GetAmount(), 0.f);
			const FTransform Open = R.InBody();
			R.S->Weapon->SetAmmoCount(10, 30);
			TestFalse(Who + TEXT("in the open it may fire"), R.S->IsWeaponObstructed());

			R.Run(240, [&](int32) { R.S->AddMovementInput(FVector::ForwardVector, 1.f); });
			AddInfo(Who + TEXT("into the wall: ") + R.Report());
			TestTrue(Who + FString::Printf(TEXT("the body reaches the wall (x %.0f)"), R.S->GetActorLocation().X), R.S->GetActorLocation().X > 310.0);
			TestTrue(Who + FString::Printf(TEXT("the gun stays out of the wall (%.2f cm)"), R.Deepest), R.Deepest < Allowed);
			TestTrue(Who + TEXT("no jolt"), R.StepCm < 6.0 && R.StepDeg < 16.0);
			TestTrue(Who + TEXT("no shaking"), R.Reversals <= 2);
			TestTrue(Who + FString::Printf(TEXT("the picture is not cut open by the wall (%.1f cm)"), R.LensIn), R.LensIn <= 0.0);
			R.Run(60, [](int32) {});
			AddInfo(Who + TEXT("standing at it: ") + R.Report());
			TestTrue(Who + TEXT("still out of it"), R.Deepest < Allowed);
			TestTrue(Who + TEXT("it rests"), R.StepCm < 0.8 && R.StepDeg < 1.5);
			if (Kind != EContactWeapon::Pistol || Aimed == 1) { TestTrue(Who + TEXT("held in, it does not fire"), R.S->IsWeaponObstructed()); }
			if (R.S->IsWeaponObstructed())
			{
				const int32 Before = R.S->Weapon->GetRoundsInMagazine();
				R.S->Weapon->PullTrigger(); R.S->Weapon->ReleaseTrigger();
				TestEqual(Who + TEXT("and no round is spent"), R.S->Weapon->GetRoundsInMagazine(), Before);
			}
			if (Aimed) { TestTrue(Who + TEXT("the sights are down"), R.S->AreSightsBlocked() && R.S->GetAimAlpha() < 0.05f && R.S->IsAiming()); }

			R.Run(150, [&](int32 i) { if (i < 90) { R.S->AddMovementInput(-FVector::ForwardVector, 1.f); } });
			AddInfo(Who + TEXT("backing off: ") + R.Report());
			TestTrue(Who + TEXT("out of it all the way"), R.Deepest < Allowed);
			TestTrue(Who + TEXT("no jolt on the way back"), R.StepCm < 6.0 && R.StepDeg < 12.0);
			const FTransform Back = R.InBody();
			TestTrue(Who + FString::Printf(TEXT("back as it was (%.1f cm, %.1f deg)"), FVector::Dist(Back.GetLocation(), Open.GetLocation()), FMath::RadiansToDegrees(Back.GetRotation().AngularDistance(Open.GetRotation()))),
				FVector::Dist(Back.GetLocation(), Open.GetLocation()) < 2.5 && FMath::RadiansToDegrees(Back.GetRotation().AngularDistance(Open.GetRotation())) < 4.0);
			if (Aimed) { TestTrue(Who + TEXT("the sights came back by themselves"), R.S->GetAimAlpha() > 0.95f); }
			const int32 Before = R.S->Weapon->GetRoundsInMagazine();
			R.S->Weapon->PullTrigger(); R.S->Weapon->ReleaseTrigger();
			TestEqual(Who + TEXT("and it fires again"), R.S->Weapon->GetRoundsInMagazine(), Before - 1);
			R.T.Tick(90);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWallTurnTest, "Contact.WeaponContact.TurningIntoWallsCornersAndDoorframesKeepsTheGunOut", ContactWallFlags)
bool FContactWallTurnTest::RunTest(const FString& Parameters)
{
	FGunRig R;
	R.Wall(FVector(0, 400, 150), FVector(3000, 100, 300));       // a long wall, face at y = 350
	R.Wall(FVector(400, 0, 150), FVector(100, 700, 300));        // meets it: an inside corner at (350, 350)
	R.Wall(FVector(-600, -400, 150), FVector(20, 300, 300));     // a doorway 100 cm wide in a wall at x = -600
	R.Wall(FVector(-600, 0, 150), FVector(20, 300, 300));
	R.Wall(FVector(-600, -200, 260), FVector(20, 100, 80));      // and its lintel
	R.Wall(FVector(600, -500, 150), FVector(300, 20, 300));      // the end of a wall: an outside corner at (450, -500)
	for (const EContactWeapon Kind : Kinds)
	{
		R.S->SetAiming(false);
		R.Place(FVector(-200, 0, 0), 0.f);
		R.Take(Kind);
		for (int32 Aimed = 0; Aimed < 2; ++Aimed)
		{
			const FString Who = FString::Printf(TEXT("%s aim %d "), ContactWeapons::ModelSlug(Kind), Aimed);
			R.S->SetAiming(Aimed == 1);
			auto Check = [&](const TCHAR* What, double MaxDeg)
			{
				AddInfo(Who + What + TEXT(": ") + R.Report());
				TestTrue(Who + What + FString::Printf(TEXT(": out of the walls (%.2f cm)"), R.Deepest), R.Deepest < Allowed);
				TestTrue(Who + What + FString::Printf(TEXT(": the lens stays out too (%.1f cm)"), R.LensIn), R.LensIn <= 0.0);
				TestTrue(Who + What + FString::Printf(TEXT(": no jolt (%.1f cm, %.1f deg in a frame)"), R.StepCm, R.StepDeg), R.StepCm < 7.0 && R.StepDeg < MaxDeg);
			};
			R.Place(FVector(0, 312, 0), 0.f);
			R.Run(180, [&](int32 i) { R.PC->SetControlRotation(FRotator(0.f, i < 90 ? FMath::Min(90.f, i * 2.f) : FMath::Max(0.f, 90.f - (i - 90) * 2.f), 0.f)); });
			Check(TEXT("turning to a wall and away"), 18.0);
			R.Place(FVector(300, 300, 0), -135.f);
			R.Run(360, [&](int32 i) { R.PC->SetControlRotation(FRotator(0.f, -135.f + FMath::Min(i, 240) * 1.5f, 0.f)); });
			Check(TEXT("all the way round in a corner"), 18.0);
			R.Place(FVector(-800, -230, 0), 0.f);
			R.Run(260, [&](int32 i) { R.S->AddMovementInput(FVector(1.0, 0.0, 0.0), 1.f); R.PC->SetControlRotation(FRotator(0.f, 35.f * FMath::Sin(i * 0.05f), 0.f)); });
			TestTrue(Who + TEXT("went through the doorway"), R.S->GetActorLocation().X > -540.0);
			Check(TEXT("through a doorway looking about"), 18.0);
			R.Place(FVector(400, -545, 0), 0.f);
			R.Run(200, [&](int32 i) { R.S->AddMovementInput(FVector(0.0, i < 100 ? 1.0 : -1.0, 0.0), 0.5f); });
			Check(TEXT("sidestepping past the end of a wall"), 18.0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWallStanceTest, "Contact.WeaponContact.EveryStanceKeepsTheGunOutOfWallsAndLeavesItAloneOnOpenGround", ContactWallFlags)
bool FContactWallStanceTest::RunTest(const FString& Parameters)
{
	FGunRig R;
	R.Wall(FVector(400, 0, 150), FVector(100, 1000, 300));
	R.Wall(FVector(-400, 0, 50), FVector(60, 600, 100));       // cover to the waist: its face is at x = -370
	for (const EContactWeapon Kind : Kinds)
	{
		R.S->SetAiming(false);
		R.S->GetContactMovement()->SetDesiredStance(EContactStance::Standing);
		R.Place(FVector(0, 0, 0), 0.f);
		R.Take(Kind);
		for (const EContactStance Stance : { EContactStance::Standing, EContactStance::Crouching, EContactStance::Kneeling, EContactStance::Prone })
		{
			for (int32 Aimed = 0; Aimed < 2; ++Aimed)
			{
				const FString Who = FString::Printf(TEXT("%s stance %d aim %d "), ContactWeapons::ModelSlug(Kind), static_cast<int32>(Stance), Aimed);
				R.S->SetAiming(Aimed == 1);
				R.S->GetContactMovement()->SetDesiredStance(Stance);
				R.Place(FVector(0, 0, 0), 0.f);
				R.T.Tick(180);
				R.Run(30, [](int32) {});
				TestTrue(Who + FString::Printf(TEXT("open ground does not touch it (%.2f)"), R.MaxAmount), R.MaxAmount < 0.001f);
				R.Run(Stance == EContactStance::Prone ? 600 : 360, [&](int32) { R.S->AddMovementInput(FVector::ForwardVector, 1.f); });
				AddInfo(Who + TEXT("into the wall: ") + R.Report());
				TestTrue(Who + FString::Printf(TEXT("out of the wall (%.2f cm)"), R.Deepest), R.Deepest < Allowed);
				TestTrue(Who + FString::Printf(TEXT("no jolt (%.1f cm, %.1f deg)"), R.StepCm, R.StepDeg), R.StepCm < 7.0 && R.StepDeg < 18.0);
				R.Place(FVector(-200, 0, 0), 180.f);
				R.T.Tick(60);
				R.Run(Stance == EContactStance::Prone ? 600 : 300, [&](int32) { R.S->AddMovementInput(-FVector::ForwardVector, 0.6f); });
				AddInfo(Who + TEXT("into low cover: ") + R.Report());
				TestTrue(Who + FString::Printf(TEXT("out of the cover (%.2f cm)"), R.Deepest), R.Deepest < Allowed);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWallWorldTest, "Contact.WeaponContact.HousesAndVehiclesStopTheGunAsTheyAreDrawn", ContactWallFlags)
bool FContactWallWorldTest::RunTest(const FString& Parameters)
{
	FGunRig R;
	R.Take(EContactWeapon::Carbine);
	auto Barrel = [&](double Ahead) { return R.S->HeldItemWorld.TransformPosition(FVector(R.S->GetGunShape().FrontX + Ahead, 0.0, R.S->GetGunShape().Probes[0].From.Z)); };
	auto Grip = [&]() { return R.S->HeldItemWorld.TransformPosition(FVector(R.S->HeldRightGripLocal.X, 0.0, R.S->GetGunShape().Probes[0].From.Z)); };

	AContactVehicle* V = AContactVehicle::SpawnVehicle(R.T.World, TEXT("ambulance"), FVector(0, 600, 0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("the ambulance"), V)) { return false; }
	R.T.Tick(120);
	TestFalse(TEXT("nobody near: its drawn hull costs nothing"), V->IsWeaponSolid());
	const FVector Rest = V->GetActorLocation();
	const float Mass = V->Chassis->GetMass();
	R.Place(FVector(0, 350, 0), 90.f);
	TestTrue(TEXT("somebody armed beside it: solid to weapons"), V->IsWeaponSolid());
	auto HullCuts = [&]()
	{
		FCollisionQueryParams Q(NAME_None, true, R.S);
		FHitResult H;
		return R.T.World->LineTraceSingleByObjectType(H, Grip(), Barrel(-0.5), FCollisionObjectQueryParams(AContactVehicle::WeaponSolidChannel), Q);
	};
	int32 Cuts = 0;
	R.Run(240, [&](int32) { R.S->AddMovementInput(FVector::RightVector, 1.f); Cuts += HullCuts() ? 1 : 0; });
	{
		FCollisionQueryParams Q(NAME_None, true, R.S);
		FHitResult H;
		const FVector From(R.S->GetActorLocation().X, R.S->GetActorLocation().Y, Grip().Z);
		const bool bHull = R.T.World->LineTraceSingleByObjectType(H, From, From + FVector(0, 200, 0), FCollisionObjectQueryParams(AContactVehicle::WeaponSolidChannel), Q);
		AddInfo(FString::Printf(TEXT("ambulance: the drawn side is %.1f cm from the middle of the body (%s), the box it drives with %.1f"), bHull ? H.Distance : -1.f, *GetNameSafe(H.GetComponent()), V->GetActorLocation().Y - V->GetGeometry().BoxHalf.Y - From.Y));
	}
	AddInfo(FString::Printf(TEXT("ambulance: %s | the barrel's line crossed the hull in %d frames"), *R.Report(), Cuts));
	TestTrue(TEXT("the side of the ambulance holds the gun back"), R.MaxAmount > 0.1f);
	TestEqual(TEXT("and the barrel never goes through it"), Cuts, 0);
	TestTrue(TEXT("the hull weighs what it did and has not been pushed by it"), FMath::IsNearlyEqual(V->Chassis->GetMass(), Mass, 1.f) && FVector::Dist2D(V->GetActorLocation(), Rest) < 5.0);
	R.Place(FVector(0, -3000, 0), 0.f);
	R.T.Tick(90);
	TestFalse(TEXT("walked away: off again"), V->IsWeaponSolid());

	// Round a real house, inside and out, wherever the feet can go: the line of the barrel never crosses anything solid.
	AContactProcBuilding* House = AContactProcBuilding::Spawn(R.T.World, FTransform(FVector(6000, 0, 0)), 7);
	if (!TestNotNull(TEXT("the house"), House)) { return false; }
	R.T.Tick(30);
	int32 Frames = 0, Through = 0, Held = 0;
	double Seconds = 0.0, Solving = 0.0;
	FContactWeaponContact Timed;   // solves the same thing once more, only to see what it costs
	FBox Box = House->GetComponentsBoundingBox(true);
	for (int32 Leg = 0; Leg < 24; ++Leg)
	{
		const double A = Leg * UE_TWO_PI / 12.0;
		const bool bInside = Leg >= 12;
		const FVector C = Box.GetCenter(), E = Box.GetExtent();
		const FVector From = bInside ? FVector(C.X + E.X * 0.3 * FMath::Cos(A), C.Y + E.Y * 0.3 * FMath::Sin(A), Box.Min.Z + 40.0) : FVector(C.X + (E.X + 150.0) * FMath::Cos(A), C.Y + (E.Y + 150.0) * FMath::Sin(A), 0.0);
		const FVector Dir = (bInside ? FVector(FMath::Cos(A), FMath::Sin(A), 0.0) : FVector(C.X - From.X, C.Y - From.Y, 0.0)).GetSafeNormal();
		R.S->SetAiming(Leg % 2 == 1);
		R.Place(From, static_cast<float>(Dir.Rotation().Yaw));
		const double T0 = FPlatformTime::Seconds();
		R.T.Tick(150, [&](int32 i)
		{
			R.S->AddMovementInput(Dir, 1.f);
			R.PC->SetControlRotation(FRotator(-5.f, static_cast<float>(Dir.Rotation().Yaw) + 60.f * FMath::Sin(i * 0.06f), 0.f));
			FCollisionQueryParams Q(NAME_None, true, R.S);
			{
				const FVector Feet = R.S->GetBodyMotion().FeetLocation;
				FContactGunHolder Who;
				Who.Axis = R.S->GetActorLocation(); Who.Yaw = FRotator(0.f, R.S->GetBodyMotion().TorsoYaw, 0.f).Quaternion();
				Who.FloorZ = static_cast<float>(Feet.Z); Who.ChestZ = Who.FloorZ + 135.f;
				const FTransform Raised(Who.Yaw, Who.Axis + Who.Yaw.RotateVector(FVector(25.0, 10.0, 0.0)) + FVector(0, 0, Who.ChestZ - 10.0 - Who.Axis.Z));
				const double S0 = FPlatformTime::Seconds();
				Timed.Update(R.T.World, R.S->GetGunShape(), Raised, Who, R.S->GetVelocity(), 100.f, Q, 1.f / 60.f);
				Solving += FPlatformTime::Seconds() - S0;
			}
			FCollisionObjectQueryParams O; O.AddObjectTypesToQuery(ECC_WorldStatic); O.AddObjectTypesToQuery(ECC_WorldDynamic);
			FHitResult H;
			++Frames;
			Held += R.S->GetWeaponContact().GetAmount() > 0.05f ? 1 : 0;
			if (R.T.World->LineTraceSingleByObjectType(H, Grip(), Barrel(-0.5), O, Q) && H.GetComponent() && H.GetComponent()->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block)
			{
				++Through;
				if (Through <= 12) { AddInfo(FString::Printf(TEXT("leg %d frame %d: through %s of %s at %s, %s"), Leg, i, *GetNameSafe(H.GetComponent()), *GetNameSafe(H.GetActor()), *H.ImpactPoint.ToCompactString(), *R.State(i))); }
			}
		});
		Seconds += FPlatformTime::Seconds() - T0;
	}
	AddInfo(FString::Printf(TEXT("house: %d frames, held back in %d, through something in %d (%.2f ms a frame for the whole world, %.3f ms of it one solve)"), Frames, Held, Through, 1000.0 * Seconds / Frames, 1000.0 * Solving / Frames));
	TestTrue(TEXT("the house was really touched"), Held > 200);
	TestTrue(TEXT("the barrel does not go through a house"), Through <= Frames / 200);
	return true;
}

#endif
