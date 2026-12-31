// CONTACT - tests: field building (catalog, cargo, place, ammo from vehicle and crates). How the F menu and ghost look is judged by a human.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactBuild.h"
#include "ContactVehicle.h"
#include "ContactBallistics.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"

#define ContactBuildFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBuildCatalogTest, "Contact.Build.CatalogHasOverThirtyPiecesWithUniqueIdsAndKnownModels", ContactBuildFlags)
bool FContactBuildCatalogTest::RunTest(const FString& Parameters)
{
	const int32 N = ContactBuild::CatalogCount();
	TestTrue(TEXT("more than 30 build pieces"), N > 30);
	AddInfo(FString::Printf(TEXT("catalog size %d"), N));
	TSet<FName> Ids;
	for (int32 i = 0; i < N; ++i)
	{
		const FContactBuildPiece* P = ContactBuild::At(i);
		TestNotNull(TEXT("piece"), P);
		TestTrue(TEXT("has a label"), P && FCString::Strlen(P->Label) > 0);
		if (P && P->bProcedural)
		{
			// Razor wire, the mortar pit, the forward base and the rally point are modelled in code.
			TestFalse(TEXT("id unique"), Ids.Contains(FName(P->Id)));
			Ids.Add(FName(P->Id));
			continue;
		}
		TestTrue(TEXT("has a model slug"), P && FCString::Strlen(P->ModelSlug) > 0);
		TestTrue(TEXT("costs at least 1"), P && P->CostBuild >= 1);
		TestFalse(TEXT("id unique"), Ids.Contains(FName(P->Id)));
		Ids.Add(FName(P->Id));
		const FContactModelDef& Def = ContactAssets::GetDef(P->ModelSlug);
		TestTrue(FString::Printf(TEXT("parts.json exists for %s"), P->ModelSlug), Def.IsValid());
	}
	TestTrue(TEXT("at least one ammo crate"), [&]()
	{
		for (int32 i = 0; i < N; ++i) { if (ContactBuild::At(i)->bAmmoCrate) { return true; } }
		return false;
	}());
	TestNotNull(TEXT("Find sandbag"), ContactBuild::Find(TEXT("sandbag-straight")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBuildCargoAndPlaceTest, "Contact.Build.VehicleGivesBuildAndAmmoAndPlacingSpendsPoints", ContactBuildFlags)
bool FContactBuildCargoAndPlaceTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddBox(FVector(0, 0, -50), FVector(400000, 400000, 100), FRotator::ZeroRotator, EContactSurface::Asphalt);
	AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, TEXT("offroad-4x4"), FVector::ZeroVector, FRotator::ZeroRotator);
	T.Tick(60);
	if (!TestNotNull(TEXT("vehicle"), V)) { return false; }
	TestTrue(TEXT("starts with build cargo"), V->GetBuildCargo() >= ContactBuild::BuildPerTake);
	TestTrue(TEXT("starts with ammo cargo"), V->GetAmmoCargo() >= ContactBuild::AmmoPerTake);

	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 400, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->Possess(S);
	T.Tick(30);
	TestNotNull(TEXT("build component"), S->Build.Get());

	S->Build->ServerTakeBuild_Implementation(V);
	TestTrue(TEXT("took build points"), S->Build->BuildPoints >= ContactBuild::BuildPerTake);
	const int32 AfterBuild = V->GetBuildCargo();

	const int32 MagBefore = S->Weapon->GetReserveRounds();
	S->Build->ServerTakeAmmo_Implementation(V);
	TestTrue(TEXT("ammo went into the weapon reserve"), S->Weapon->GetReserveRounds() > MagBefore);
	TestTrue(TEXT("vehicle ammo went down"), V->GetAmmoCargo() < 180);

	S->Build->bBuilding = true;
	S->Build->SelectedIndex = 0;   // sandbag-straight, cost 2
	const int32 Cost = ContactBuild::At(0)->CostBuild;
	const int32 Have = S->Build->BuildPoints;
	S->Build->ServerPlace_Implementation(S->GetActorLocation() + FVector(200, 0, 0), 0.f);
	TestEqual(TEXT("points spent"), S->Build->BuildPoints, Have - Cost);
	int32 Placed = 0;
	for (TActorIterator<AContactBuiltPiece> It(T.World); It; ++It) { ++Placed; }
	TestEqual(TEXT("one piece in the world"), Placed, 1);

	// Empty take is refused.
	V->BuildCargo = 0;
	const int32 Before = S->Build->BuildPoints;
	S->Build->ServerTakeBuild_Implementation(V);
	TestEqual(TEXT("empty vehicle gives nothing"), S->Build->BuildPoints, Before);
	(void)AfterBuild;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBuildAmmoCrateTest, "Contact.Build.AmmoCrateRefillsTheWeaponAndEmpties", ContactBuildFlags)
bool FContactBuildAmmoCrateTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	T.Tick(30);
	AContactBuiltPiece* Crate = AContactBuiltPiece::SpawnAt(T.World, TEXT("ammo-can"), FTransform(FVector(100, 0, 0)));
	if (!TestNotNull(TEXT("crate"), Crate)) { return false; }
	TestTrue(TEXT("crate has rounds"), Crate->AmmoLeft > 0);
	const int32 Before = S->Weapon->GetReserveRounds();
	const int32 Got = Crate->TakeAmmo(S);
	TestTrue(TEXT("took some"), Got > 0);
	TestTrue(TEXT("reserve up"), S->Weapon->GetReserveRounds() == Before + Got);
	TestEqual(TEXT("crate went down"), Crate->AmmoLeft, 120 - Got);
	Crate->AmmoLeft = 0;
	TestEqual(TEXT("empty gives nothing"), Crate->TakeAmmo(S), 0);
	return true;
}

#endif
