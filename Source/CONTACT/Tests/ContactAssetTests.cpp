// CONTACT - tests: the imported CC0 models (Docs/ASSETS.md) are all present, complete and the right size.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactModels.h"
#include "ContactModelProp.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactVehicle.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

#define ContactAssetFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	struct FExpectedSize { const TCHAR* Slug; double MinLenCm; double MaxLenCm; double MinHeightCm; double MaxHeightCm; };
	// Longest horizontal dimension and height of each model in the model frame, taken from the real-world object it depicts.
	const FExpectedSize Expected[] =
	{
		{ TEXT("assault-rifle"), 70, 110, 15, 40 },
		{ TEXT("service-pistol"), 14, 30, 8, 20 },
		{ TEXT("pump-shotgun"), 85, 130, 12, 35 },
		{ TEXT("military-utility-vehicle"), 450, 650, 150, 450 },
		{ TEXT("offroad-4x4"), 380, 560, 140, 270 },
		{ TEXT("pickup-truck"), 450, 620, 140, 230 },
		{ TEXT("ambulance"), 480, 760, 200, 330 },
		{ TEXT("semi-truck"), 500, 2200, 250, 450 },
		{ TEXT("main-battle-tank"), 600, 1200, 200, 460 },
		{ TEXT("tracked-infantry-fighting-vehicle"), 500, 950, 200, 400 },
		{ TEXT("utility-helicopter"), 800, 2000, 250, 700 },
		{ TEXT("light-helicopter"), 600, 1700, 200, 500 },
		{ TEXT("vintage-prop-fighter"), 700, 1700, 250, 600 },   // the slug now loads the delta-wing jet: 16.2 m long, 5.0 m to the fin
		{ TEXT("scots-pine"), 300, 2000, 800, 3500 },
		{ TEXT("silver-birch"), 300, 2000, 600, 3000 },
		{ TEXT("military-guard-tower"), 200, 1700, 400, 1500 },   // the model includes its barrier gate
		{ TEXT("shipping-container-40ft"), 1100, 1300, 230, 280 },
		{ TEXT("village-house"), 600, 2500, 400, 1500 },
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactImportedModelsTest, "Contact.Assets.ImportedModelsAreCompleteAndLifeSized", ContactAssetFlags)
bool FContactImportedModelsTest::RunTest(const FString& Parameters)
{
	int32 Checked = 0;
	for (const FExpectedSize& E : Expected)
	{
		const FString Slug(E.Slug);
		const FContactModelDef& Def = ContactAssets::GetDef(Slug);
		if (!TestTrue(FString::Printf(TEXT("%s has a parts sidecar"), *Slug), Def.IsValid())) { continue; }
		int32 Missing = 0;
		for (const FContactModelNode& N : Def.Nodes)
		{
			if (!N.Mesh.IsNone() && !ContactAssets::LoadMesh(Slug, N.Mesh, Def.MeshCount)) { ++Missing; }
		}
		TestEqual(FString::Printf(TEXT("%s: every mesh part is imported"), *Slug), Missing, 0);
		const FVector Size = Def.Bounds().GetSize();
		const double Len = FMath::Max(Size.X, Size.Y);
		TestTrue(FString::Printf(TEXT("%s: length %.0f cm is believable (%.0f-%.0f)"), *Slug, Len, E.MinLenCm, E.MaxLenCm), Len >= E.MinLenCm && Len <= E.MaxLenCm);
		TestTrue(FString::Printf(TEXT("%s: height %.0f cm is believable (%.0f-%.0f)"), *Slug, Size.Z, E.MinHeightCm, E.MaxHeightCm), Size.Z >= E.MinHeightCm && Size.Z <= E.MaxHeightCm);
		++Checked;
	}
	AddInfo(FString::Printf(TEXT("%d imported models loaded, complete and life-sized"), Checked));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactImportedRifleTest, "Contact.Assets.SoldierHoldsTheImportedRifleAtTheMuzzleItShoots", ContactAssetFlags)
bool FContactImportedRifleTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactSoldier* S = T.World->SpawnActor<AContactSoldier>(FVector(0, 0, 100), FRotator::ZeroRotator, P);
	if (!TestNotNull(TEXT("soldier"), S)) { return false; }
	T.Tick(10);
	if (!TestTrue(TEXT("the soldier carries the imported assault rifle (not the procedural stand-in)"), S->UsesImportedRifle())) { return false; }
	const FContactModelInstance& R = S->GetRifleModel();
	AddInfo(FString::Printf(TEXT("rifle: %d mesh parts, %d triangles, %d missing"), R.Meshes.Num(), R.TriangleCount, R.MissingMeshes));
	TestEqual(TEXT("no rifle part failed to load"), R.MissingMeshes, 0);
	bool bMuzzle = false;
	const FVector MuzzleModel = R.MarkerWorld(TEXT("muzzle"), &bMuzzle);
	TestTrue(TEXT("the rifle has a muzzle marker"), bMuzzle);
	// The shot leaves from the muzzle the player sees.
	AddInfo(FString::Printf(TEXT("muzzle model %s, computed %s, active weapon %d, actor %s"), *MuzzleModel.ToString(), *S->GetMuzzleLocation().ToString(), S->Weapon ? static_cast<int32>(S->Weapon->GetActiveKind()) : -1, *S->GetActorLocation().ToString()));
	TestTrue(TEXT("shots leave within 8 cm of the modelled muzzle"), FVector::Dist(MuzzleModel, S->GetMuzzleLocation()) < 8.f);
	TestTrue(TEXT("the sight marker exists"), R.Pivot(TEXT("sight")) != nullptr);
	TestTrue(TEXT("both hands have a grip on the rifle"), S->bHasHeldItem && !S->HeldRightGripLocal.IsNearlyZero() && !S->HeldLeftGripLocal.IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRiflePitchWrapTest, "Contact.Weapon.RifleDoesNotJumpUpWhenLookingSlightlyDown", ContactAssetFlags)
bool FContactRiflePitchWrapTest::RunTest(const FString& Parameters)
{
	// Control rotation reports pitch in 0..360: 350 is ten degrees down. It used to clamp to +65 and fling the rifle skyward.
	TestEqual(TEXT("350 deg raw = 10 deg down"), AContactSoldier::RiflePitchFromRaw(350.f), -10.f, 0.01f);
	TestEqual(TEXT("5 deg raw = 5 deg up"), AContactSoldier::RiflePitchFromRaw(5.f), 5.f, 0.01f);
	TestEqual(TEXT("0 stays level"), AContactSoldier::RiflePitchFromRaw(0.f), 0.f, 0.01f);
	TestEqual(TEXT("looking straight down clamps at -55"), AContactSoldier::RiflePitchFromRaw(300.f), -55.f, 0.01f);
	TestEqual(TEXT("looking straight up clamps at 65"), AContactSoldier::RiflePitchFromRaw(85.f), 65.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWornGearTest, "Contact.Assets.SoldierWearsHisKitOnTheBodyMeshAndNotTwice", ContactAssetFlags)
bool FContactWornGearTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactSoldier* S = T.World->SpawnActor<AContactSoldier>(FVector(0, 0, 100), FRotator::ZeroRotator, P);
	if (!TestNotNull(TEXT("soldier"), S)) { return false; }
	T.Tick(10);
	USkeletalMeshComponent* SK = S->GetMesh();
	if (!TestTrue(TEXT("the soldier has the skeletal body"), S->HasSkeletalBody() && SK)) { return false; }

	// The Grab3D soldier (Docs/ASSETS.md) is modelled wearing his helmet, carrier, pouches, belt and pads, so DressSkeleton builds nothing:
	// a second, code-built set would sit inside the modelled one and show through it.
	const UContactSoldierBodyComponent* Body = S->FindComponentByClass<UContactSoldierBodyComponent>();
	if (!TestTrue(TEXT("the imported soldier body is bound"), Body && Body->IsBound())) { return false; }
	TestTrue(TEXT("he faces the way he walks and his left side is on his left"), Body->IsHandednessCorrect());
	TestEqual(TEXT("no procedural kit is layered over the modelled kit"), S->GetWornGear().Num(), 0);

	// The kit is only on him if the body is: a bound mesh of roughly a soldier's height, standing where the actor does.
	const FBox Box = Body->Bounds.GetBox();
	const FVector Size = Box.GetSize();
	AddInfo(FString::Printf(TEXT("body %.0f x %.0f x %.0f cm, centred %.0f cm above the actor"), Size.X, Size.Y, Size.Z, Box.GetCenter().Z - S->GetActorLocation().Z));
	TestTrue(*FString::Printf(TEXT("he is a man's height with his kit on (%.0f cm)"), Size.Z), Size.Z > 150.f && Size.Z < 210.f);
	TestTrue(TEXT("he stands where the soldier stands"), FVector::Dist2D(Box.GetCenter(), S->GetActorLocation()) < 60.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactImportedVehicleTest, "Contact.Assets.TruckUsesTheImportedModelWithWheelsOnTheGround", ContactAssetFlags)
bool FContactImportedVehicleTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactVehicle* V = T.World->SpawnActor<AContactVehicle>(FVector(0, 0, 135), FRotator::ZeroRotator, P);
	if (!TestNotNull(TEXT("truck"), V)) { return false; }
	T.Tick(120);
	if (!TestTrue(TEXT("the truck uses the imported military-utility-vehicle"), V->UsesImportedModel())) { return false; }
	const FContactModelInstance& M = V->GetModel();
	USceneComponent* FL = M.Pivot(TEXT("wheel_FL"));
	USceneComponent* RR = M.Pivot(TEXT("wheel_RR"));
	if (!TestTrue(TEXT("wheel pivots exist"), FL && RR)) { return false; }
	// At rest the visual wheels' lowest point must be at the ground (the physics wheels carry the truck).
	const double GroundZ = 0.0;
	const double WheelBottomFL = FL->GetComponentLocation().Z - V->WheelRadiusCm;
	AddInfo(FString::Printf(TEXT("front-left wheel centre %.1f cm, bottom %.1f cm above the ground; chassis settled at %.1f cm"), FL->GetComponentLocation().Z, WheelBottomFL - GroundZ, V->GetActorLocation().Z));
	TestTrue(TEXT("the wheels visually rest on the ground (within 6 cm)"), FMath::Abs(WheelBottomFL - GroundZ) < 6.0);
	TestTrue(TEXT("front wheels sit ahead of the rear wheels"), FL->GetComponentLocation().X > RR->GetComponentLocation().X + 200.0);
	TestTrue(TEXT("the front hubs have steering pivots"), M.Pivot(TEXT("steer_FL")) && M.Pivot(TEXT("steer_FR")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
