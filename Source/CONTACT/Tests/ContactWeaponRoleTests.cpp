// CONTACT - tests: the four weapons (carbine, marksman rifle, pistol, shotgun) and the role kits.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactMedical.h"
#include "ContactBallistics.h"
#include "ContactRoles.h"
#include "ContactSquad.h"
#include "ContactUserSettings.h"
#include "GameFramework/PlayerState.h"

#define ContactWeaponFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeaponSpecsTest, "Contact.Weapons.EachWeaponHasItsOwnAmmunitionAndHandling", ContactWeaponFlags)
bool FContactWeaponSpecsTest::RunTest(const FString& Parameters)
{
	const FContactWeaponSpec Carbine = ContactWeapons::SpecFor(EContactWeapon::Carbine);
	const FContactWeaponSpec Marksman = ContactWeapons::SpecFor(EContactWeapon::Marksman);
	const FContactWeaponSpec Pistol = ContactWeapons::SpecFor(EContactWeapon::Pistol);
	const FContactWeaponSpec Shotgun = ContactWeapons::SpecFor(EContactWeapon::Shotgun);
	const FContactWeaponSpec Rpg = ContactWeapons::SpecFor(EContactWeapon::Rpg);
	TestTrue(TEXT("the carbine is automatic"), Carbine.bAutomatic && Carbine.Pellets == 1);
	TestTrue(TEXT("the marksman rifle is semi-automatic and fires the heavier 7.62 round"), !Marksman.bAutomatic && Marksman.Ammo.MassGrams > Carbine.Ammo.MassGrams);
	TestTrue(TEXT("the marksman rifle groups tighter than the carbine"), Marksman.SpreadMOA < Carbine.SpreadMOA);
	TestTrue(TEXT("the pistol is semi-automatic, 17 rounds, 9mm"), !Pistol.bAutomatic && Pistol.MagazineSize == 17 && Pistol.Ammo.DiameterMM < 10.f);
	TestEqual(TEXT("the M249 holds a 100-round belt"), ContactWeapons::SpecFor(EContactWeapon::HeavyTriRailCarbine).MagazineSize, 100);
	TestEqual(TEXT("the M1 Garand holds an 8-round clip"), ContactWeapons::SpecFor(EContactWeapon::WoodStockRifle).MagazineSize, 8);
	TestEqual(TEXT("the Desert Eagle holds 7 rounds"), ContactWeapons::SpecFor(EContactWeapon::LongSlidePistol).MagazineSize, 7);
	TestEqual(TEXT("the Makarov holds 8 rounds"), ContactWeapons::SpecFor(EContactWeapon::SubcompactPistol).MagazineSize, 8);
	TestEqual(TEXT("the Barrett M82 holds 10 rounds"), ContactWeapons::SpecFor(EContactWeapon::AntiMaterielRifle).MagazineSize, 10);
	TestEqual(TEXT("the L85A2 holds 30 rounds"), ContactWeapons::SpecFor(EContactWeapon::BullpupBattleRifle).MagazineSize, 30);
	TestTrue(TEXT("the shotgun throws nine pellets in a cone and is loaded a shell at a time"), Shotgun.Pellets == 9 && Shotgun.PelletSpreadDeg > 0.5f && Shotgun.ShellReloadSeconds > 0.f);
	TestTrue(TEXT("a pellet carries far less energy than a rifle bullet"), Shotgun.Ammo.MuzzleEnergyJ() < 0.2f * Carbine.Ammo.MuzzleEnergyJ());
	TestTrue(TEXT("a pistol round carries less energy than a rifle round"), Pistol.Ammo.MuzzleEnergyJ() < 0.5f * Carbine.Ammo.MuzzleEnergyJ());
	TestTrue(TEXT("the RPG is a single heavy rocket, semi-automatic"), !Rpg.bAutomatic && Rpg.MagazineSize == 1 && Rpg.Ammo.MassGrams > 500.f);
	for (int32 k = 0; k < static_cast<int32>(EContactWeapon::Count); ++k)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(k);
		TestEqual(*FString::Printf(TEXT("%d keeps its kind"), k), ContactWeapons::SpecFor(K).Kind, K);
		TestTrue(*FString::Printf(TEXT("%d names a model"), k), FCString::Strlen(ContactWeapons::ModelSlug(K)) > 3);
	}
	TestEqual(TEXT("garbage from the network is clamped"), ContactWeapons::Sanitise(200), static_cast<EContactWeapon>(static_cast<int32>(EContactWeapon::Count) - 1));
	TestEqual(TEXT("and negative values too"), ContactWeapons::Sanitise(-4), EContactWeapon::Carbine);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactShotgunPelletsTest, "Contact.Weapons.ShotgunPelletsSpreadWithRangeAndLoseEnergy", ContactWeaponFlags)
bool FContactShotgunPelletsTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Shooter = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	AContactSoldier* Near = T.SpawnAs<AContactSoldier>(FVector(500, 0, 0), FRotator(0, 180, 0));
	AContactSoldier* Far = T.SpawnAs<AContactSoldier>(FVector(500, 3000, 0), FRotator(0, 180, 0));
	Near->bApplyStandardLoadout = false; Far->bApplyStandardLoadout = false;
	T.Tick(30);
	Near->Medical->Armour = FContactArmour(); Far->Medical->Armour = FContactArmour();
	UContactWeaponComponent* W = Shooter->Weapon;
	W->SetCarried({ UContactWeaponComponent::FKitEntry{ EContactWeapon::Shotgun, 4 } });
	W->SetRandomSeed(11);
	TestEqual(TEXT("the shotgun is in hand"), W->GetActiveKind(), EContactWeapon::Shotgun);
	TestEqual(TEXT("eight shells in the tube"), W->GetRoundsInMagazine(), 8);
	TestEqual(TEXT("and three more tubes' worth on the belt"), W->GetReserveRounds(), 24);

	double Now = T.World->GetTimeSeconds() + 5.0;
	const FVector Origin = Shooter->GetActorLocation() + FVector(0, 0, 40);
	TestTrue(TEXT("it fires"), W->TryFire(Origin, (Near->GetActorLocation() + FVector(0, 0, 30) - Origin).GetSafeNormal(), Now));
	const int32 NearWounds = Near->Medical->GetModel().GetWounds().Num();
	TestEqual(TEXT("one shell used, not nine"), W->GetRoundsInMagazine(), 7);
	TestTrue(TEXT("at 5 m most of the nine pellets hit the person"), NearWounds >= 5);

	// 30 m away the same cone is more than a metre wide: far fewer pellets hit.
	const FVector AimFar = (Far->GetActorLocation() + FVector(0, 0, 30) - Origin).GetSafeNormal();
	int32 FarHits = 0;
	for (int32 i = 0; i < 4; ++i)
	{
		Now += 2.0;
		W->SetAmmoCount(8, 20);
		W->TryFire(Origin, AimFar, Now);
	}
	FarHits = Far->Medical->GetModel().GetWounds().Num();
	AddInfo(FString::Printf(TEXT("pellet hits: %d of 9 at 5 m; %d of 36 at 30 m (%d shots)"), NearWounds, FarHits, 4));
	TestTrue(TEXT("at 30 m a shot puts clearly fewer pellets on target than at 5 m"), FarHits < NearWounds * 4);

	// Energy: a pellet that has flown 30 m has lost much of what it left the barrel with.
	const FContactWeaponSpec Spec = ContactWeapons::SpecFor(EContactWeapon::Shotgun);
	const FContactShotResult Single = W->SimulateBullet(Origin, AimFar, false, Shooter);
	if (TestTrue(TEXT("a pellet aimed at the far target hits it"), Single.Hits.Num() > 0 && Single.Hits[0].Actor.Get() == Far))
	{
		const float Ratio = Single.Hits[0].EnergyAtImpactJ / Spec.Ammo.MuzzleEnergyJ();
		AddInfo(FString::Printf(TEXT("a pellet keeps %.0f%% of its muzzle energy over 30 m"), Ratio * 100.f));
		TestTrue(TEXT("it has lost energy to drag"), Ratio > 0.05f && Ratio < 0.8f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSemiAutoTest, "Contact.Weapons.SemiAutomaticFiresOncePerPullAndAutomaticKeepsFiring", ContactWeaponFlags)
bool FContactSemiAutoTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	UContactWeaponComponent* W = S->Weapon;
	W->SetCarried({ UContactWeaponComponent::FKitEntry{ EContactWeapon::Pistol, 4 }, UContactWeaponComponent::FKitEntry{ EContactWeapon::Carbine, 4 } });
	T.Tick(60);
	TestEqual(TEXT("the pistol is in hand first"), W->GetActiveKind(), EContactWeapon::Pistol);
	W->PullTrigger();
	TestEqual(TEXT("the first pull fires"), W->GetRoundsInMagazine(), 16);
	T.Tick(30);
	W->PullTrigger();   // still held: no new round
	TestEqual(TEXT("holding the trigger does not fire a pistol again"), W->GetRoundsInMagazine(), 16);
	W->ReleaseTrigger();
	T.Tick(10);
	W->PullTrigger();
	TestEqual(TEXT("a fresh pull does"), W->GetRoundsInMagazine(), 15);

	// The carbine keeps firing while the trigger is held.
	T.Tick(60);
	TestTrue(TEXT("the carbine is taken out"), W->SelectWeapon(EContactWeapon::Carbine, T.World->GetTimeSeconds()));
	T.Tick(60);
	const int32 Before = W->GetRoundsInMagazine();
	W->PullTrigger(); T.Tick(12); W->PullTrigger(); T.Tick(12); W->PullTrigger();
	TestTrue(TEXT("held down, an automatic weapon fires on every cycle"), Before - W->GetRoundsInMagazine() >= 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeaponSwitchTest, "Contact.Weapons.SwitchingKeepsEachWeaponsAmmoAndTakesTimeToDraw", ContactWeaponFlags)
bool FContactWeaponSwitchTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	UContactWeaponComponent* W = S->Weapon;
	W->SetRandomSeed(3);
	W->SetCarried({ UContactWeaponComponent::FKitEntry{ EContactWeapon::Marksman, 5 }, UContactWeaponComponent::FKitEntry{ EContactWeapon::Pistol, 3 } });
	TestTrue(TEXT("carries both"), W->Carries(EContactWeapon::Marksman) && W->Carries(EContactWeapon::Pistol));
	TestTrue(TEXT("and not the shotgun"), !W->Carries(EContactWeapon::Shotgun));
	TestTrue(TEXT("a weapon that is not carried cannot be taken out"), !W->SelectWeapon(EContactWeapon::Shotgun, 1.0));
	TestEqual(TEXT("20 in the marksman rifle"), W->GetRoundsInMagazine(), 20);
	TestEqual(TEXT("four spare magazines"), W->GetReserveRounds(), 80);
	double Now = T.World->GetTimeSeconds() + 3.0;
	const FVector Origin = S->GetActorLocation() + FVector(0, 0, 40);
	TestTrue(TEXT("fires"), W->TryFire(Origin, FVector::ForwardVector, Now));
	TestEqual(TEXT("19 left"), W->GetRoundsInMagazine(), 19);
	TestTrue(TEXT("switch to the pistol"), W->SelectWeapon(EContactWeapon::Pistol, Now + 1.0));
	TestEqual(TEXT("the pistol has its own full magazine"), W->GetRoundsInMagazine(), 17);
	TestEqual(TEXT("and its own spare ammunition"), W->GetReserveRounds(), 34);
	TestEqual(TEXT("the spec changed with it"), W->Spec.Kind, EContactWeapon::Pistol);
	TestTrue(TEXT("it cannot fire while it is still being brought up"), !W->TryFire(Origin, FVector::ForwardVector, Now + 1.1));
	TestTrue(TEXT("but can once it is up"), W->TryFire(Origin, FVector::ForwardVector, Now + 1.0 + W->Spec.DrawSeconds + 0.05));
	TestTrue(TEXT("switching back"), W->SelectWeapon(EContactWeapon::Marksman, Now + 3.0));
	TestEqual(TEXT("the marksman rifle still has 19 rounds"), W->GetRoundsInMagazine(), 19);
	TestEqual(TEXT("the pistol's count was kept (16) while it was away"), W->GetRoundsFor(EContactWeapon::Pistol), 16);
	TestEqual(TEXT("next weapon cycles to the other carried one"), W->NextCarried(), EContactWeapon::Pistol);
	// Not during a reload (the rounds would already have moved).
	W->SetAmmoCount(3, 40);
	W->StartReload(Now + 5.0);
	TestTrue(TEXT("no switching in the middle of a reload"), !W->SelectWeapon(EContactWeapon::Pistol, Now + 5.2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactShotgunReloadTest, "Contact.Weapons.ShotgunIsLoadedAShellAtATime", ContactWeaponFlags)
bool FContactShotgunReloadTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	UContactWeaponComponent* W = S->Weapon;
	W->SetCarried({ UContactWeaponComponent::FKitEntry{ EContactWeapon::Shotgun, 6 } });
	const double Now = T.World->GetTimeSeconds() + 5.0;
	W->SetAmmoCount(6, 40);   // two shells short
	W->StartReload(Now);
	TestTrue(TEXT("two shells take about a second and a half"), W->IsReloading(Now + 1.0) && !W->IsReloading(Now + 1.8));
	W->SetAmmoCount(0, 40);
	W->StartReload(Now + 10.0);
	TestTrue(TEXT("a whole tube takes over five seconds"), W->IsReloading(Now + 14.0) && !W->IsReloading(Now + 15.4));
	TestEqual(TEXT("and fills it"), W->GetRoundsInMagazine(), 8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRolesTest, "Contact.Roles.EveryRoleHasAValidKitAndOnlyTheLeaderNeedsASquad", ContactWeaponFlags)
bool FContactRolesTest::RunTest(const FString& Parameters)
{
	int32 NeedSquad = 0;
	for (int32 i = 0; i < static_cast<int32>(EContactRole::Count); ++i)
	{
		const EContactRole R = static_cast<EContactRole>(i);
		const FContactRoleSpec& Spec = ContactRoles::Get(R);
		FString Why;
		TestTrue(*FString::Printf(TEXT("%s: the kit fits the slots (%s)"), *Spec.Name, *Why), Spec.Loadout.IsValid(&Why));
		TestTrue(*FString::Printf(TEXT("%s: has weapons"), *Spec.Name), Spec.Weapons.Num() >= 1);
		TestEqual(*FString::Printf(TEXT("%s: round-trips by id"), *Spec.Name), ContactRoles::FromId(Spec.Id.ToString()), R);
		TestTrue(*FString::Printf(TEXT("%s: a summary for the menu"), *Spec.Name), Spec.Summary.Len() > 20);
		if (Spec.bNeedsSquad) { ++NeedSquad; }
		AddInfo(FString::Printf(TEXT("%s: %s, carries %.1f kg"), *Spec.Name, Spec.Weapons.Num() ? ContactWeapons::DisplayName(Spec.Weapons[0].Kind) : TEXT("-"), Spec.Loadout.TotalMassKg()));
	}
	TestEqual(TEXT("exactly one role (squad leader) needs a squad"), NeedSquad, 1);
	TestTrue(TEXT("squad leader is the one"), ContactRoles::Get(EContactRole::SquadLeader).bNeedsSquad);
	TestEqual(TEXT("the breacher starts with the shotgun"), ContactRoles::Get(EContactRole::Breacher).Weapons[0].Kind, EContactWeapon::Shotgun);
	TestEqual(TEXT("the marksman starts with the marksman rifle model"), ContactRoles::Get(EContactRole::Marksman).Weapons[0].Kind, EContactWeapon::MarksmanRifleAlt);
	TestEqual(TEXT("the crewman starts with a compact pistol"), ContactRoles::Get(EContactRole::Crewman).Weapons[0].Kind, EContactWeapon::CompactPistol);
	TestEqual(TEXT("anti-armour starts with the RPG"), ContactRoles::Get(EContactRole::Rpg).Weapons[0].Kind, EContactWeapon::Rpg);
	TestEqual(TEXT("anti-armour round-trips as rpg"), ContactRoles::FromId(TEXT("rpg")), EContactRole::Rpg);
	TestTrue(TEXT("the crewman wears no plates, so is lighter and less protected than a rifleman"), ContactRoles::Get(EContactRole::Crewman).Loadout.TotalMassKg() < ContactRoles::Get(EContactRole::Rifleman).Loadout.TotalMassKg() - 5.f
		&& ContactRoles::Get(EContactRole::Crewman).Loadout.BuildArmour().AbsorbJoules[static_cast<int32>(EContactBodyRegion::Torso)] == 0.f);
	TestTrue(TEXT("the automatic rifleman carries more ammunition than the rifleman"), ContactRoles::Get(EContactRole::AutoRifleman).Weapons[0].Magazines > ContactRoles::Get(EContactRole::Rifleman).Weapons[0].Magazines);
	TestEqual(TEXT("an unknown id falls back"), ContactRoles::FromId(TEXT("astronaut"), EContactRole::Medic), EContactRole::Medic);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSquadLeaderRoleTest, "Contact.Roles.SquadLeaderIsOnlyForSomeoneWhoMadeASquad", ContactWeaponFlags)
bool FContactSquadLeaderRoleTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("squads"), Squads)) { return false; }
	auto NewPlayer = [&](const TCHAR* Name) { APlayerState* PS = T.World->SpawnActor<APlayerState>(); PS->SetPlayerName(Name); return PS; };
	APlayerState* Ada = NewPlayer(TEXT("Ada")); APlayerState* Bo = NewPlayer(TEXT("Bo")); APlayerState* Cy = NewPlayer(TEXT("Cy"));
	FString Why;
	TestTrue(TEXT("anyone may be a medic"), ContactRoles::CanChoose(EContactRole::Medic, T.World, Ada));
	TestTrue(TEXT("or a breacher"), ContactRoles::CanChoose(EContactRole::Breacher, T.World, Ada));
	TestTrue(TEXT("but with no squad, squad leader is refused"), !ContactRoles::CanChoose(EContactRole::SquadLeader, T.World, Ada, &Why));
	TestTrue(TEXT("and the reason says to make a squad"), Why.Contains(TEXT("squad")));
	AContactSquadInfo* Alpha = Squads->CreateSquad(TEXT("Alpha"));
	TestTrue(TEXT("Ada makes a squad and takes the leader seat"), Squads->Join(Alpha, Ada, 0));
	TestTrue(TEXT("now squad leader is hers"), ContactRoles::CanChoose(EContactRole::SquadLeader, T.World, Ada));
	TestTrue(TEXT("Bo joins as an ordinary member"), Squads->Join(Alpha, Bo, 1));
	TestTrue(TEXT("a member of somebody else's squad cannot be the leader"), !ContactRoles::CanChoose(EContactRole::SquadLeader, T.World, Bo));
	TestTrue(TEXT("nor can someone with no squad at all"), !ContactRoles::CanChoose(EContactRole::SquadLeader, T.World, Cy));
	TestTrue(TEXT("a leader who leaves loses it"), Squads->Leave(Alpha, Ada) && !ContactRoles::CanChoose(EContactRole::SquadLeader, T.World, Ada));
	TestEqual(TEXT("and falls back to rifleman"), ContactRoles::FallbackFor(EContactRole::SquadLeader), EContactRole::Rifleman);
	TestEqual(TEXT("other roles do not fall back"), ContactRoles::FallbackFor(EContactRole::Medic), EContactRole::Medic);
	TestTrue(TEXT("the bare rule has no loophole"), !ContactRoles::CanChoose(EContactRole::SquadLeader, false) && ContactRoles::CanChoose(EContactRole::SquadLeader, true));

	// A saved settings file cannot hand out the leader seat.
	UContactUserSettings* Settings = NewObject<UContactUserSettings>();
	Settings->Role = TEXT("squad_leader");
	Settings->ClampValues();
	TestEqual(TEXT("a saved 'squad_leader' becomes rifleman"), Settings->Role, FString(TEXT("rifleman")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactApplyRoleTest, "Contact.Roles.ApplyingARoleHandsOutItsWeaponsMassAndArmour", ContactWeaponFlags)
bool FContactApplyRoleTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	const float RiflemanKg = S->LoadKg;
	ContactRoles::Apply(S, EContactRole::Crewman);
	T.Tick(10);
	TestEqual(TEXT("the role is recorded"), S->GetRole(), EContactRole::Crewman);
	TestEqual(TEXT("the pistol is in hand"), S->Weapon->GetActiveKind(), EContactWeapon::Pistol);
	TestTrue(TEXT("the carbine is carried too"), S->Weapon->Carries(EContactWeapon::Carbine));
	TestTrue(TEXT("lighter than a rifleman"), S->LoadKg < RiflemanKg - 5.f);
	TestEqual(TEXT("and with no torso plate"), S->Medical->Armour.AbsorbJoules[static_cast<int32>(EContactBodyRegion::Torso)], 0.f);
	TestEqual(TEXT("the visible weapon is the pistol"), S->GetShownWeapon(), EContactWeapon::Pistol);
	ContactRoles::Apply(S, EContactRole::Breacher);
	T.Tick(10);
	TestEqual(TEXT("a breacher holds the shotgun"), S->GetShownWeapon(), EContactWeapon::Shotgun);
	TestEqual(TEXT("with a full tube"), S->Weapon->GetRoundsInMagazine(), 8);
	TestTrue(TEXT("and plates again"), S->Medical->Armour.AbsorbJoules[static_cast<int32>(EContactBodyRegion::Torso)] > 1000.f);
	return true;
}

#endif
