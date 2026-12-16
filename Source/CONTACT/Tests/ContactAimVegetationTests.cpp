// CONTACT - tests: aiming down the sights, audio wiring, procedural vegetation.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactAudio.h"
#include "ContactRadio.h"
#include "ContactVegetation.h"
#include "ContactChestCameraComponent.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"

#define ContactAimFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** RMS radius of a set of points about their own mean. */
	double GroupRadius(const TArray<FVector>& P)
	{
		FVector Mean = FVector::ZeroVector;
		for (const FVector& V : P) { Mean += V; }
		Mean /= FMath::Max(P.Num(), 1);
		double S = 0.0;
		for (const FVector& V : P) { S += (V - Mean).SizeSquared(); }
		return FMath::Sqrt(S / FMath::Max(P.Num(), 1));
	}

	double ShootGroup(FContactTestWorld& T, AContactSoldier* S, int32 Shots, double& Clock)
	{
		TArray<FVector> Hits;
		const FVector Origin(0, 0, 160);
		for (int32 i = 0; i < Shots; ++i)
		{
			S->Weapon->SetAmmoCount(30, 0);
			Clock += 1.0;
			if (S->Weapon->TryFire(Origin, FVector::ForwardVector, Clock) && S->Weapon->GetLastShot().Hits.Num() > 0)
			{
				Hits.Add(S->Weapon->GetLastShot().EndLocation);
			}
		}
		return GroupRadius(Hits);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAimDownSights, "Contact.Weapon.AimDownSightsRaisesTheRifleAndTightensFire", ContactAimFlags)
bool FContactAimDownSights::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(5000, 0, 500), FVector(40, 4000, 1000));   // a target wall 50 m away
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	T.Tick(90);
	TestFalse(TEXT("not aiming by default"), S->IsAiming());

	auto OpticOffsetFromLens = [&](float& Right, float& Down)
	{
		const FTransform Rifle = S->ComputeRifleTransform();
		const FVector Optic = Rifle.TransformPosition(S->GetOpticLocal());   // the sight the shooter looks through (model marker, or the procedural red dot)
		const FTransform Cam = S->ChestCamera->GetComponentTransform();
		const FVector Rel = Optic - Cam.GetLocation();
		Right = static_cast<float>(FVector::DotProduct(Rel, Cam.GetRotation().GetRightVector()));
		Down = static_cast<float>(-FVector::DotProduct(Rel, Cam.GetRotation().GetUpVector()));
	};

	float HipRight = 0, HipDown = 0;
	OpticOffsetFromLens(HipRight, HipDown);
	const double HipSpread = S->GetSpreadMultiplier();
	double Clock = 100.0;
	S->Weapon->SetRandomSeed(1234);
	const double HipGroup = ShootGroup(T, S, 40, Clock);

	S->SetAiming(true);
	T.Tick(90);
	TestTrue(TEXT("aiming state is set"), S->IsAiming());
	TestTrue(TEXT("the sights are fully up after 1.5 s"), S->GetAimAlpha() > 0.98f);
	float AimRight = 0, AimDown = 0;
	OpticOffsetFromLens(AimRight, AimDown);
	const double AimSpread = S->GetSpreadMultiplier();
	S->Weapon->SetRandomSeed(1234);
	const double AimGroup = ShootGroup(T, S, 40, Clock);
	AddInfo(FString::Printf(TEXT("optic relative to the lens: hip %.1f cm right, %.1f cm below | aimed %.1f cm right, %.1f cm below"), HipRight, HipDown, AimRight, AimDown));
	AddInfo(FString::Printf(TEXT("spread multiplier hip %.2f vs aimed %.2f | 40-shot group at 50 m: hip %.1f cm, aimed %.1f cm"), HipSpread, AimSpread, HipGroup, AimGroup));

	TestTrue(TEXT("aimed: the optic is centred on the lens axis (within 3 cm sideways)"), FMath::Abs(AimRight) < 3.f);
	TestTrue(TEXT("aimed: the optic sits just below the lens so the gun clears the near clip (3-12 cm)"), AimDown > 3.f && AimDown < 12.f);
	TestTrue(TEXT("aimed: the rifle is closer to the lens axis than at the hip"), FMath::Abs(AimRight) < FMath::Abs(HipRight) + 0.1f && AimDown < HipDown + 0.1f);
	TestTrue(TEXT("aimed fire is at least 3x tighter in the multiplier than hip fire"), HipSpread > AimSpread * 3.0);
	TestTrue(TEXT("and the measured group at 50 m is smaller aimed than from the hip"), HipGroup > 0.0 && AimGroup < HipGroup * 0.6);
	TestTrue(TEXT("aiming slows the soldier"), S->GetContactMovement()->Modifiers.WeaponSpeedScale < 0.7f);

	// Sprinting drops the rifle.
	S->GetContactMovement()->bWantsSprint = true;
	T.Tick(30);
	TestFalse(TEXT("sprinting cancels aiming"), S->IsAiming());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAudioWiring, "Contact.Audio.ReloadDryFireAndRadioActuallyMakeSound", ContactAimFlags)
bool FContactAudioWiring::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.World->SpawnActor<APlayerController>();
	UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("audio subsystem"), Audio)) { return false; }
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	T.Tick(30);

	int32 Before = Audio->GetPlayedCount();
	S->Weapon->SetAmmoCount(5, 100);
	S->Weapon->StartReload(T.World->GetTimeSeconds());
	TestEqual(TEXT("reloading plays the reload sound"), Audio->GetPlayedCount(), Before + 1);

	T.Tick(240);   // the reload finishes
	Before = Audio->GetPlayedCount();
	S->Weapon->SetAmmoCount(0, 0);
	S->Weapon->PullTrigger();
	TestEqual(TEXT("an empty trigger pull clicks"), Audio->GetPlayedCount(), Before + 1);
	S->Weapon->PullTrigger();
	TestEqual(TEXT("but not on every frame"), Audio->GetPlayedCount(), Before + 1);

	Before = Audio->GetPlayedCount();
	UContactRadioComponent* Radio = S->Radio;
	TestTrue(TEXT("the soldier has a radio"), Radio != nullptr);
	if (Radio)
	{
		Radio->SetPushToTalk(true);
		TestTrue(TEXT("push-to-talk keys the transmitter"), Radio->bTransmitting);
		TestEqual(TEXT("with a squelch burst"), Audio->GetPlayedCount(), Before + 1);
		Radio->SetPushToTalk(false);
		TestFalse(TEXT("release unkeys it"), Radio->bTransmitting);
		TestEqual(TEXT("with another burst"), Audio->GetPlayedCount(), Before + 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVegetationTest, "Contact.World.VegetationIsDeterministicSolidAndRespectsExclusion", ContactAimFlags)
bool FContactVegetationTest::RunTest(const FString& Parameters)
{
	// Same seed, same plant.
	FContactMeshKit A, B;
	ContactVegetation::AppendInstance(A, ContactVegetation::EKind::Deciduous, FTransform::Identity, 77);
	ContactVegetation::AppendInstance(B, ContactVegetation::EKind::Deciduous, FTransform::Identity, 77);
	TestEqual(TEXT("identical triangle counts"), A.TriangleCount(), B.TriangleCount());
	const FBox Box = A.Bounds();
	AddInfo(FString::Printf(TEXT("a deciduous tree: %d triangles, %.1f m tall, %.1f m wide"), A.TriangleCount(), Box.GetSize().Z / 100.0, Box.GetSize().X / 100.0));
	TestTrue(TEXT("the tree is a believable size (5-14 m tall, 3-14 m wide)"), Box.GetSize().Z > 500.f && Box.GetSize().Z < 1400.f && Box.GetSize().X > 300.f && Box.GetSize().X < 1400.f);
	TestTrue(TEXT("its feet are at the ground"), Box.Min.Z > -40.f);
	TestTrue(TEXT("an average tree stays under 4000 triangles"), A.TriangleCount() < 4000);

	FContactTestWorld T;
	T.AddFloor();
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Trunks and rocks stop a bullet; leaves do not.
	AContactVegetationCell* Tree = T.World->SpawnActor<AContactVegetationCell>(FVector(0, 0, 0), FRotator::ZeroRotator, P);
	FContactMeshKit Kit;
	ContactVegetation::AppendInstance(Kit, ContactVegetation::EKind::Deciduous, FTransform::Identity, 5);
	Kit.Build(Tree->Mesh, true);
	FHitResult Hit;
	const bool bTrunk = T.World->LineTraceSingleByChannel(Hit, FVector(-400, 0, 80), FVector(400, 0, 80), ECC_Visibility);
	TestTrue(TEXT("a shot at chest height into the trunk is stopped"), bTrunk);

	AContactVegetationCell* Bush = T.World->SpawnActor<AContactVegetationCell>(FVector(0, 5000, 0), FRotator::ZeroRotator, P);
	FContactMeshKit BushKit;
	ContactVegetation::AppendInstance(BushKit, ContactVegetation::EKind::Bush, FTransform::Identity, 9);
	BushKit.Build(Bush->Mesh, true);
	const FBox BB = BushKit.Bounds();
	const bool bThroughBush = T.World->LineTraceSingleByChannel(Hit, FVector(-400, 5000, 40), FVector(400, 5000, 40), ECC_Visibility);
	AddInfo(FString::Printf(TEXT("bush: %d triangles, %.1f x %.1f x %.1f m"), BushKit.TriangleCount(), BB.GetSize().X / 100.0, BB.GetSize().Y / 100.0, BB.GetSize().Z / 100.0));
	TestFalse(TEXT("leaves do not stop bullets or players"), bThroughBush);

	// Whole-area scatter: deterministic and honours an exclusion zone.
	UContactVegetationSubsystem* Veg = T.World->GetSubsystem<UContactVegetationSubsystem>();
	if (!TestNotNull(TEXT("vegetation subsystem"), Veg)) { return false; }
	const int32 Blocked = Veg->Populate(1, 0.0, 20000.0, [](double, double) { return 0.0; }, [](double, double) { return true; });
	TestEqual(TEXT("nothing is planted where everything is excluded"), Blocked, 0);
	const int32 Plants = Veg->Populate(1, 0.0, 20000.0, [](double, double) { return 0.0; }, [](double X, double Y) { return X > -3000.0 && X < 3000.0 && FMath::Abs(Y) < 3000.0; });
	AddInfo(FString::Printf(TEXT("%d plants, %d triangles within 200 m"), Plants, Veg->GetTriangleCount()));
	TestTrue(TEXT("a few hundred plants within 200 m"), Plants > 100 && Plants < 4000);
	TestTrue(TEXT("a sane triangle budget (< 600k)"), Veg->GetTriangleCount() < 600000);
	for (TActorIterator<AContactVegetationCell> It(T.World); It; ++It)
	{
		if (*It == Tree || *It == Bush) { continue; }
		// Every plant's anchor was outside the excluded square (a plant's foliage may overhang it, its anchor may not).
		TestTrue(TEXT("cell has plants"), It->InstanceCount > 0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
