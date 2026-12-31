// CONTACT - tests: the solo Training Range (stage a: the ground, the spawn yard, the menu entry's rules and the armory).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactMapScenery.h"
#include "ContactTrainingRange.h"
#include "ContactTerrain.h"
#include "ContactObjectives.h"
#include "ContactGameMode.h"
#include "ContactGameState.h"
#include "ContactSoldier.h"
#include "ContactBallistics.h"
#include "ContactGrenade.h"
#include "ContactTestDummy.h"

#define ContactRangeFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	AContactMapScenery* SpawnTraining(FContactTestWorld& T, FName Layout = TEXT("training"))
	{
		AContactMapScenery* S = T.World->SpawnActorDeferred<AContactMapScenery>(AContactMapScenery::StaticClass(), FTransform::Identity);
		S->Layout = Layout;
		S->FinishSpawning(FTransform::Identity);
		return S;
	}
	int32 ItemFor(const AContactTrainingRange& R, EContactWeapon Kind)
	{
		return R.GetItems().IndexOfByPredicate([Kind](const AContactTrainingRange::FItem& I) { return I.Type == EContactRangeItem::Weapon && I.Kind == Kind; });
	}
	int32 ItemFor(const AContactTrainingRange& R, EContactRangeItem Type)
	{
		return R.GetItems().IndexOfByPredicate([Type](const AContactTrainingRange::FItem& I) { return I.Type == Type; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRangeRotationTest, "Contact.Training.TheRangeIsNeverHostedOrVotedFor", ContactRangeFlags)
bool FContactRangeRotationTest::RunTest(const FString& Parameters)
{
	const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(TEXT("training"));
	if (!TestNotNull(TEXT("the range is in the map table"), Info)) { return false; }
	TestTrue(TEXT("it is marked as the training range"), Info->bTraining);
	TestFalse(TEXT("it is not a match map"), Info->InRotation());
	TSet<int32> Seeds;
	int32 Playable = 0;
	for (const ContactMaps::FMapInfo& M : ContactMaps::Maps())
	{
		if (!M.bScenery) { continue; }
		TestFalse(TEXT("every map has its own terrain seed"), Seeds.Contains(M.TerrainSeed)); Seeds.Add(M.TerrainSeed);
		if (M.InRotation()) { ++Playable; }
	}
	TestEqual(TEXT("the three match maps are still the ones offered"), Playable, 3);

	FContactTestWorld T;
	AContactGameState* GS = T.World->SpawnActor<AContactGameState>();
	GS->BeginMapVote(30.f);
	TestEqual(TEXT("three maps in the vote"), GS->MapVoteOptions.Num(), 3);
	for (const FContactMapVoteOption& O : GS->MapVoteOptions) { TestNotEqual(TEXT("the range is not in the vote"), O.Id, FName(TEXT("training"))); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRangeGroundTest, "Contact.Training.TheGroundIsLevelInsideEarthBerms", ContactRangeFlags)
bool FContactRangeGroundTest::RunTest(const FString& Parameters)
{
	const int32 Seed = ContactMaps::FindMap(TEXT("training"))->TerrainSeed;
	double Worst = 0.0;
	for (double X = -37500.0; X <= 36000.0; X += 1500.0)
	{
		for (double Y = -27500.0; Y <= 27500.0; Y += 1250.0)
		{
			if (FVector2D::Distance(FVector2D(X, Y), FVector2D(-20500.0, -19000.0)) < 4600.0) { continue; }   // the marksman hill
			if (X < -28000.0 && Y > 16500.0) { continue; }                                                     // the vehicle course
			Worst = FMath::Max(Worst, FMath::Abs(ContactTerrain::HeightAt(Seed, X, Y)));
		}
	}
	TestTrue(TEXT("a 9 m hill for the marksman"), ContactTerrain::HeightAt(Seed, -20500.0, -19000.0) > 880.0);
	TestTrue(TEXT("two slopes on the vehicle course"), ContactTerrain::HeightAt(Seed, -30000.0, 18500.0) > 180.0 && ContactTerrain::HeightAt(Seed, -33000.0, 18500.0) > 280.0);
	{
		double Water = 0.0;
		const double Bed = ContactTerrain::HeightAt(Seed, -32000.0, 25500.0);
		TestTrue(TEXT("a ford with water in it"), ContactTerrain::WaterLevelAt(Seed, -32000.0, 25500.0, Bed, Water) && Water - Bed > 60.0 && Water - Bed < 100.0);
		TestTrue(TEXT("and mud"), ContactTerrain::LayersAt(Seed, -35500.0, 22000.0, FVector::UpVector, 0.0).Dominant == EContactSurface::Mud);
		TestFalse(TEXT("no water in the yard"), ContactTerrain::WaterLevelAt(Seed, -29500.0, 0.0, 0.0, Water) && Water > 0.0);
	}
	TestTrue(*FString::Printf(TEXT("the ground is flat from the gate to the 600 m mark (worst %.1f cm)"), Worst), Worst < 2.0);
	TestTrue(TEXT("a 9 m backstop"), ContactTerrain::HeightAt(Seed, 39500.0, 0.0) > 850.0);
	TestTrue(TEXT("a bank on the left"), ContactTerrain::HeightAt(Seed, 0.0, -29500.0) > 380.0);
	TestTrue(TEXT("a bank on the right"), ContactTerrain::HeightAt(Seed, 0.0, 29500.0) > 380.0);
	TestTrue(TEXT("a bank behind"), ContactTerrain::HeightAt(Seed, -39500.0, 10000.0) > 380.0);
	TestTrue(TEXT("corners are not piled up"), ContactTerrain::HeightAt(Seed, 39500.0, 29500.0) < 920.0);
	for (double X = -42000.0; X <= -37000.0; X += 250.0) { TestTrue(TEXT("a vehicle can drive out of the gate"), FMath::Abs(ContactTerrain::HeightAt(Seed, X, 0.0)) < 5.0); }
	for (const FTransform& S : ContactMaps::StartsFor(TEXT("training"), 0)) { TestTrue(TEXT("players face downrange"), FMath::Abs(S.Rotator().Yaw) < 1.0); }
	const TArray<FTransform> A = ContactMaps::StartsFor(TEXT("training"), 0), B = ContactMaps::StartsFor(TEXT("training"), 1);
	TestTrue(TEXT("every country starts in the same yard"), A.Num() > 0 && A[0].GetLocation().Equals(B[0].GetLocation()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRangeWorldTest, "Contact.Training.NoTicketsNoAIAndAQuickRespawnOnlyThere", ContactRangeFlags)
bool FContactRangeWorldTest::RunTest(const FString& Parameters)
{
	{
		FContactTestWorld T;
		T.AddFloor();
		AContactMapScenery* S = SpawnTraining(T);
		const ContactMaps::FLayout& L = ContactMaps::GetLayout(TEXT("training"));
		TestEqual(TEXT("all models placed"), S->GetPlacedPieceCount(), L.Pieces.Num());
		TestEqual(TEXT("all vehicles placed"), S->GetPlacedRideCount(), L.Rides.Num());
		TestEqual(TEXT("no dummies walk about"), S->GetPlacedDummyCount(), 0);
		TestNull(TEXT("no capture points, tickets or timer"), AContactMatchInfo::Find(T.World));
		TestNotNull(TEXT("the armory is there"), AContactTrainingRange::Find(T.World));
		TestTrue(TEXT("back in the yard within a few seconds"), AContactGameMode::GetRespawnSecondsFor(T.World) <= 3.f);
		int32 Controllers = 0;
		for (TActorIterator<AController> It(T.World); It; ++It) { ++Controllers; }
		TestEqual(TEXT("nobody is controlled by an AI"), Controllers, 0);
	}
	{
		FContactTestWorld T;
		T.AddFloor();
		SpawnTraining(T, TEXT("test"));
		TestNull(TEXT("no armory on another map"), AContactTrainingRange::Find(T.World));
		TestEqual(TEXT("and the ordinary respawn wait"), AContactGameMode::GetRespawnSecondsFor(T.World), AContactGameMode::GetRespawnSeconds());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRangeArmoryTest, "Contact.Training.TheArmoryHandsOutEveryWeapon", ContactRangeFlags)
bool FContactRangeArmoryTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	SpawnTraining(T);
	AContactTrainingRange* Range = AContactTrainingRange::Find(T.World);
	if (!TestNotNull(TEXT("range"), Range)) { return false; }
	AContactSoldier* Me = T.SpawnAs<AContactSoldier>(FVector(-30000.0, -4500.0, 10.0), FRotator(0.f, -90.f, 0.f));
	T.Tick(10);

	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(i);
		const FString N = ContactWeapons::DisplayName(K);
		const int32 Item = ItemFor(*Range, K);
		if (!TestTrue(*FString::Printf(TEXT("%s is on the wall"), *N), Item != INDEX_NONE)) { continue; }
		// Stand in front of it, inside the hut, and look straight at it.
		const FVector At = Range->GetItems()[Item].At;
		const FVector Stand(At.X, At.Y + 150.0, 100.0), Eye(At.X, At.Y + 150.0, 155.0);
		TestEqual(*FString::Printf(TEXT("looking at %s picks it and not its neighbour"), *N), Range->ItemInView(Eye, At - Eye), Item);
		Me->SetActorLocation(Stand);
		TestTrue(*FString::Printf(TEXT("%s can be taken"), *N), Range->Use(Me, Item));
		TestEqual(*FString::Printf(TEXT("%s is in hand"), *N), Me->Weapon->GetActiveKind(), K);
		int32 LongArms = 0, Sidearms = 0;
		for (int32 k = 0; k < static_cast<int32>(EContactWeapon::Count); ++k)
		{
			if (Me->Weapon->Carries(static_cast<EContactWeapon>(k))) { ++(ContactWeapons::IsSidearm(static_cast<EContactWeapon>(k)) ? Sidearms : LongArms); }
		}
		TestTrue(TEXT("one long arm and one sidearm at most"), LongArms <= 1 && Sidearms <= 1);
	}

	// Taking a sidearm keeps the rifle, and the reverse.
	Range->Use(Me, ItemFor(*Range, EContactWeapon::BattleRifle));
	Me->SetActorLocation(Range->GetItems()[ItemFor(*Range, EContactWeapon::Pistol)].At + FVector(0, 150, 0));
	Range->Use(Me, ItemFor(*Range, EContactWeapon::Pistol));
	const EContactWeapon InHand = Me->Weapon->GetActiveKind();
	TestTrue(TEXT("the pistol is in hand"), InHand == EContactWeapon::Pistol);

	// The bench fills everything up.
	Me->GiveGrenades(0, 0, 0);
	Me->Weapon->SetReserveFor(EContactWeapon::Pistol, 0);
	const int32 Bench = ItemFor(*Range, EContactRangeItem::Supplies);
	Me->SetActorLocation(Range->GetItems()[Bench].At + FVector(0, 100, 20));
	TestTrue(TEXT("the bench can be used"), Range->Use(Me, Bench));
	TestTrue(TEXT("grenades"), Me->GetGrenadeCount(EContactGrenadeKind::Frag) > 0 && Me->GetGrenadeCount(EContactGrenadeKind::Smoke) > 0 && Me->GetGrenadeCount(EContactGrenadeKind::Flash) > 0);
	TestTrue(TEXT("and ammunition"), Me->Weapon->GetReserveFor(EContactWeapon::Pistol) > 0);

	// Not from across the yard, and not by looking away.
	Me->SetActorLocation(FVector(-29500.0, 0.0, 100.0));
	TestFalse(TEXT("out of reach"), Range->Use(Me, Bench));
	TestEqual(TEXT("nothing to take in the open yard"), Range->ItemInView(FVector(-29500.0, 0.0, 160.0), FVector(1, 0, 0)), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("the role board is there"), ItemFor(*Range, EContactRangeItem::Roles) != INDEX_NONE);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
