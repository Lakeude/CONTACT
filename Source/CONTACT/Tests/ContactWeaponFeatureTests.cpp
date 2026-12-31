// CONTACT - tests: sights that can be set for a range, tracers, the bipod and the 40 mm grenade launcher.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactMedical.h"
#include "ContactBallistics.h"
#include "ContactFx.h"
#include "ContactRoles.h"
#include "ContactUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"

#define ContactFeatureFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	using FKitItem = UContactWeaponComponent::FKitEntry;

	/** Fires one round with no grouping error and says where it ended. */
	FVector FireStraight(UContactWeaponComponent* W, const FVector& From, const FVector& Dir, double& Now)
	{
		Now += 10.0;
		W->Spec.SpreadMOA = 0.f;
		W->SetAmmoCount(FMath::Max(1, W->Spec.MagazineSize), 50);
		return W->TryFire(From, Dir, Now) ? W->GetLastShot().EndLocation : FVector(-1e9);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSightZeroTest, "Contact.Weapons.SightsSetForARangeHitWhatTheyAreLaidOnThere", ContactFeatureFlags)
bool FContactSightZeroTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(15050, 0, 5000), FVector(100, 4000, 9000));   // a wall 300 m from where the shots are fired
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(-15000, 0, 0));
	T.Tick(30);
	UContactWeaponComponent* W = S->Weapon;
	W->SetCarried({ FKitItem{ EContactWeapon::Carbine, 5 }, FKitItem{ EContactWeapon::Pistol, 3 }, FKitItem{ EContactWeapon::Shotgun, 3 } });
	double Now = T.World->GetTimeSeconds() + 5.0;
	const FVector From(-15000, 0, 4000), Dir = FVector::ForwardVector;

	TestEqual(TEXT("a carbine is handed out with no correction, as it always was"), W->GetZeroM(), 0);
	const double Low = FireStraight(W, From, Dir, Now).Z - From.Z;
	TestTrue(*FString::Printf(TEXT("uncorrected it falls well short at 300 m (%.0f cm)"), Low), Low < -30.0 && Low > -200.0);
	for (int32 i = 0; i < 5; ++i) { W->StepZero(1); }
	TestEqual(TEXT("five clicks up is 300 m (25, 50, 100, 200, 300)"), W->GetZeroM(), 300);
	const double On = FireStraight(W, From, Dir, Now).Z - From.Z;
	TestTrue(*FString::Printf(TEXT("set for 300 m it lands on the line of sight (%.1f cm)"), On), FMath::Abs(On) < 8.0);

	TestTrue(TEXT("the pistol comes out"), W->SelectWeapon(EContactWeapon::Pistol, Now));
	TestEqual(TEXT("with its own setting"), W->GetZeroM(), 0);
	W->StepZero(-1);
	TestEqual(TEXT("which does not go below nothing"), W->GetZeroM(), 0);
	for (int32 i = 0; i < 20; ++i) { W->StepZero(1); }
	TestEqual(TEXT("or past the range of the gun"), W->GetZeroM(), 200);
	W->SelectWeapon(EContactWeapon::Carbine, Now);
	TestEqual(TEXT("the carbine kept its 300 m"), W->GetZeroM(), 300);
	W->SelectWeapon(EContactWeapon::Shotgun, Now);
	W->StepZero(1);
	TestEqual(TEXT("a shotgun has nothing to set"), W->GetZeroM(), 0);

	// Every setting of every weapon has to be one the round can really reach.
	for (int32 k = 0; k < static_cast<int32>(EContactWeapon::Count); ++k)
	{
		const FContactWeaponSpec Spec = ContactWeapons::SpecFor(static_cast<EContactWeapon>(k));
		const int32 Far = ContactWeapons::ZeroSteps(Spec).Last();
		if (Far <= 0) { continue; }
		const TArray<ContactBallistics::FTrajectoryPoint> At = ContactBallistics::Trajectory(Spec.Ammo, FContactAtmosphere(), ContactWeapons::ZeroElevation(Spec, Far), { static_cast<float>(Far) });
		TestTrue(*FString::Printf(TEXT("%s can be set to %d m"), *Spec.Name.ToString(), Far), At.Num() == 1 && FMath::Abs(At[0].DropM) < 0.3f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTracerTest, "Contact.Weapons.TheMachineGunFiresATracerEveryFifthRound", ContactFeatureFlags)
bool FContactTracerTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	UContactFxSubsystem* Fx = UContactFxSubsystem::Get(T.World);
	IConsoleVariable* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.tracers"));
	if (!TestNotNull(TEXT("effects"), Fx) || !TestNotNull(TEXT("the setting"), Mode)) { return false; }
	const int32 Was = Mode->GetInt();
	Mode->Set(1, ECVF_SetByCode);
	UContactWeaponComponent* W = S->Weapon;
	double Now = T.World->GetTimeSeconds() + 5.0;
	const FVector From = S->GetActorLocation() + FVector(0, 0, 50), Up = FVector(1.0, 0.0, 0.4).GetSafeNormal();
	auto Burst = [&](EContactWeapon Kind) { W->SetCarried({ FKitItem{ Kind, 5 } }); Fx->Clear(); for (int32 i = 0; i < 10; ++i) { FireStraight(W, From, Up, Now); } return Fx->NumTracers(); };

	TestEqual(TEXT("ten rounds from the M249: two tracers"), Burst(EContactWeapon::HeavyTriRailCarbine), 2);
	T.Tick(6);
	TestEqual(TEXT("still burning a tenth of a second later"), Fx->NumTracers(), 2);
	T.Tick(600);
	TestEqual(TEXT("and gone when they have landed"), Fx->NumTracers(), 0);
	TestEqual(TEXT("a carbine is loaded with none"), Burst(EContactWeapon::Carbine), 0);
	Mode->Set(2, ECVF_SetByCode);
	TestEqual(TEXT("unless every round is asked for"), Burst(EContactWeapon::Carbine), 10);
	Mode->Set(0, ECVF_SetByCode);
	TestEqual(TEXT("or none at all"), Burst(EContactWeapon::HeavyTriRailCarbine), 0);
	Mode->Set(Was, ECVF_SetByCode);

	ContactFx::FTracer Arc;
	Arc.From = FVector(0, 0, 100); Arc.To = FVector(50000, 0, 100); Arc.Flight = 1.f;
	TestTrue(TEXT("a tracer starts at the muzzle and ends where the shot did"), Arc.At(0.f).Equals(Arc.From, 0.1) && Arc.At(1.f).Equals(Arc.To, 0.1));
	TestTrue(TEXT("and arcs over in between"), Arc.At(0.5f).Z > 200.0 && Arc.At(0.5f).Z < 240.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBipodTest, "Contact.Weapons.ABipodNeedsARestSteadiesTheGunAndIsPickedUpOnMoving", ContactFeatureFlags)
bool FContactBipodTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(75, 3000, 57), FVector(60, 200, 114));   // chest-high wall in front of the second position
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->SetAsLocalPlayerController();
	PC->Possess(S);
	PC->SetControlRotation(FRotator::ZeroRotator);
	T.Tick(60);
	UContactWeaponComponent* W = S->Weapon;
	W->SetCarried({ FKitItem{ EContactWeapon::HeavyTriRailCarbine, 3 }, FKitItem{ EContactWeapon::Carbine, 3 } });
	T.Tick(60);
	FString Why;
	TestTrue(TEXT("standing in the open there is nothing to rest it on"), !S->CanRestBipod(&Why) && Why.Contains(TEXT("Lie down")));
	S->ServerToggleBipod();
	TestTrue(TEXT("so it stays folded"), !S->IsBipodDown());

	S->GetContactMovement()->SetDesiredStance(EContactStance::Prone);
	T.Tick(240);
	const float Loose = S->GetSpreadMultiplier();
	S->ServerToggleBipod();
	T.Tick(60);
	TestTrue(TEXT("lying down it goes down and stays down"), S->IsBipodDown() && S->GetBipodAlpha() > 0.99f);
	TestTrue(TEXT("the group tightens"), S->GetSpreadMultiplier() < 0.7f * Loose);
	TestTrue(TEXT("and the kick is tamed"), S->GetBipodRecoilScale() < 0.4f);
	T.Tick(30, [&](int32 i) { PC->SetControlRotation(FRotator(0.f, i * 1.0f, 0.f)); });
	TestTrue(TEXT("it can be swung through a small arc"), S->IsBipodDown());
	T.Tick(60, [&](int32 i) { PC->SetControlRotation(FRotator(0.f, 30.f + i, 0.f)); });
	TestTrue(TEXT("but not turned right round"), !S->IsBipodDown());

	S->ServerToggleBipod();
	T.Tick(30);
	TestTrue(TEXT("down again facing the new way"), S->IsBipodDown());
	W->SelectWeapon(EContactWeapon::Carbine, T.World->GetTimeSeconds());
	T.Tick(5);
	TestTrue(TEXT("changing weapon folds it"), !S->IsBipodDown());
	TestTrue(TEXT("and the carbine has none"), !S->CanRestBipod(&Why) && Why.Contains(TEXT("no bipod")));

	AContactSoldier* B = T.SpawnAs<AContactSoldier>(FVector(0, 3000, 0));
	APlayerController* PC2 = T.World->SpawnActor<APlayerController>();
	PC2->SetAsLocalPlayerController();
	PC2->Possess(B);
	PC2->SetControlRotation(FRotator::ZeroRotator);
	B->Weapon->SetCarried({ FKitItem{ EContactWeapon::HeavyTriRailCarbine, 3 } });
	T.Tick(90);
	TestTrue(*FString::Printf(TEXT("standing behind a chest-high wall it can be rested on top (%s)"), *Why), B->CanRestBipod(&Why));
	B->ServerToggleBipod();
	T.Tick(30);
	TestTrue(TEXT("and is"), B->IsBipodDown());
	T.Tick(60, [&](int32) { B->AddMovementInput(FVector(0, 1, 0), 1.f); });
	TestTrue(TEXT("walking off picks it up"), !B->IsBipodDown());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBipodLegsTest, "Contact.Weapons.EveryBipodsLegsSwingDownUnderTheBarrelAndFoldAgain", ContactFeatureFlags)
bool FContactBipodLegsTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->SetAsLocalPlayerController();
	PC->Possess(S);
	S->GetContactMovement()->SetDesiredStance(EContactStance::Prone);
	T.Tick(240);
	for (int32 k = 0; k < static_cast<int32>(EContactWeapon::Count); ++k)
	{
		const EContactWeapon Kind = static_cast<EContactWeapon>(k);
		if (!ContactWeapons::HasBipod(Kind)) { continue; }
		const FString Slug = ContactWeapons::ModelSlug(Kind);
		if (!Slug.StartsWith(TEXT("rfa-"))) { AddInfo(FString::Printf(TEXT("%s is not imported here"), *Slug)); continue; }
		S->Weapon->SetCarried({ FKitItem{ Kind, 3 } });
		T.Tick(90);
		UStaticMeshComponent* Legs = nullptr;
		for (UStaticMeshComponent* M : S->GetHeldModel().Meshes) { if (M && M->GetName().Contains(TEXT("_Bipod"))) { Legs = M; break; } }
		if (!TestNotNull(*FString::Printf(TEXT("%s has legs"), *Slug), Legs)) { continue; }
		// How far the feet hang below the barrel, in the gun's own frame.
		auto Lowest = [&]()
		{
			const FTransform ToGun = Legs->GetComponentTransform() * S->HeldItemWorld.Inverse();
			return Legs->GetStaticMesh()->GetBoundingBox().TransformBy(ToGun).Min.Z;
		};
		const double Folded = Lowest();
		S->ServerToggleBipod();
		T.Tick(60);
		const double Down = Lowest();
		AddInfo(FString::Printf(TEXT("%s: feet at %.1f cm folded, %.1f cm down"), *Slug, Folded, Down));
		TestTrue(*FString::Printf(TEXT("%s: goes down when lying"), *Slug), S->IsBipodDown());
		TestTrue(*FString::Printf(TEXT("%s: the legs swing down"), *Slug), Down < Folded - 6.0);
		S->ServerToggleBipod();
		T.Tick(60);
		TestTrue(*FString::Printf(TEXT("%s: and fold back to where they were"), *Slug), FMath::Abs(Lowest() - Folded) < 0.5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLauncherTest, "Contact.Weapons.TheGrenadeLauncherLobsArmsInFlightAndBurstsOnImpact", ContactFeatureFlags)
bool FContactLauncherTest::RunTest(const FString& Parameters)
{
	const FContactWeaponSpec Spec = ContactWeapons::SpecFor(EContactWeapon::GrenadeLauncher);
	TestTrue(TEXT("one grenade at a time"), Spec.MagazineSize == 1 && !Spec.bAutomatic);
	TestTrue(TEXT("its blast is the hand grenade's, a tenth of the rocket's"), FMath::IsNearlyEqual(Spec.BlastJoules, 0.55e6f, 1.f) && FMath::IsNearlyEqual(ContactWeapons::SpecFor(EContactWeapon::Rpg).BlastJoules, 5.5e6f, 1.f));
	TestTrue(TEXT("it is neither a rifle nor a sidearm"), !ContactWeapons::IsRifleFamily(EContactWeapon::GrenadeLauncher) && !ContactWeapons::IsSidearm(EContactWeapon::GrenadeLauncher));
	TestEqual(TEXT("the grenadier carries it behind a carbine"), ContactRoles::Get(EContactRole::Grenadier).Weapons[1].Kind, EContactWeapon::GrenadeLauncher);

	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(10050, 0, 500), FVector(100, 3000, 1000));      // 100 m
	T.AddBox(FVector(-850, 6000, 200), FVector(100, 600, 400));      // 8 m from the second shooting place, which faces -X
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	AContactSoldier* Far = T.SpawnAs<AContactSoldier>(FVector(9900, 120, 0));
	AContactSoldier* Close = T.SpawnAs<AContactSoldier>(FVector(-740, 6120, 0));
	Far->bApplyStandardLoadout = false; Close->bApplyStandardLoadout = false;
	T.Tick(30);
	UContactWeaponComponent* W = S->Weapon;
	W->SetCarried({ FKitItem{ EContactWeapon::GrenadeLauncher, 6 } });
	T.Tick(60);
	TestEqual(TEXT("it is the weapon on show"), S->GetShownWeapon(), EContactWeapon::GrenadeLauncher);
	TestEqual(TEXT("its sights come set to 100 m"), W->GetZeroM(), 100);

	double Now = T.World->GetTimeSeconds() + 5.0;
	const FVector From(0, 0, 160);
	const FVector Hit = FireStraight(W, From, FVector::ForwardVector, Now);
	TestTrue(*FString::Printf(TEXT("at 100 m it lands where it was pointed (%.0f cm off)"), Hit.Z - From.Z), FMath::Abs(Hit.X - 10000.0) < 20.0 && FMath::Abs(Hit.Z - From.Z) < 40.0);
	const float Flight = W->GetLastShot().TimeOfFlightS;
	TestTrue(*FString::Printf(TEXT("and takes over a second to get there (%.2f s)"), Flight), Flight > 1.2f && Flight < 2.2f);
	T.Tick(FMath::FloorToInt(Flight * 60.f) - 10);
	TestEqual(TEXT("nobody is hurt while it is in the air"), Far->Medical->GetModel().GetWounds().Num(), 0);
	T.Tick(40);
	TestTrue(TEXT("somebody beside the burst is"), Far->Medical->GetModel().GetWounds().Num() > 0);

	FireStraight(W, FVector(0, 6000, 160), -FVector::ForwardVector, Now);
	T.Tick(60);
	TestEqual(TEXT("at 8 m it has not armed: no burst"), Close->Medical->GetModel().GetWounds().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFeatureKeysTest, "Contact.Weapons.TheNewWeaponKeysHaveDefaultsOfTheirOwn", ContactFeatureFlags)
bool FContactFeatureKeysTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Id : { TEXT("SightsUp"), TEXT("SightsDown"), TEXT("Bipod") })
	{
		const FKey Key = ContactKeybinds::DefaultKey(FName(Id));
		TestTrue(*FString::Printf(TEXT("%s has a key"), Id), Key.IsValid());
		int32 Users = 0;
		for (const ContactKeybinds::FAction& A : ContactKeybinds::Actions()) { Users += FKey(FName(A.DefaultKey)) == Key ? 1 : 0; }
		TestEqual(*FString::Printf(TEXT("%s shares it with nothing"), Id), Users, 1);
	}
	return true;
}

#endif
