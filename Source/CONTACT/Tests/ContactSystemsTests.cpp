// CONTACT - tests for ContactSystems: medical, ballistics & weapon, weather, squads, replay, admin, radio, loadout.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactMedical.h"
#include "ContactBallistics.h"
#include "ContactWeather.h"
#include "ContactSquad.h"
#include "ContactAdmin.h"
#include "ContactRadio.h"
#include "ContactLoadout.h"
#include "ContactInputRecording.h"
#include "ContactParticipation.h"
#include "ContactGameState.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Components/CapsuleComponent.h"
#include "Misc/Paths.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Interfaces/IPv4/IPv4Address.h"

#define ContactSysFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// =====================================================================================================================
// Medical
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMedBleed, "Contact.Medical.BleedingShockAndDeathFollowBloodLoss", ContactSysFlags)
bool FContactMedBleed::RunTest(const FString& Parameters)
{
	FContactMedicalModel M;
	M.Configure(FContactMedicalModel::FSettings());
	TestEqual(TEXT("healthy: hemorrhage class 0"), M.GetHemorrhageClass(), 0);
	M.AddWound(EContactBodyRegion::LegR, EContactWoundKind::Gunshot, 0.5f);
	const float Rate = M.GetBleedRateMlPerSec();
	float TUnconscious = -1.f, TDead = -1.f, HrPeak = 0.f;
	int32 ClassAt60 = 0;
	for (float T = 0.f; T < 600.f; T += 0.5f)
	{
		M.Update(0.5f);
		HrPeak = FMath::Max(HrPeak, M.GetHeartRate());
		if (FMath::IsNearlyEqual(T, 60.f, 0.26f)) { ClassAt60 = M.GetHemorrhageClass(); }
		if (TUnconscious < 0.f && !M.IsConscious()) { TUnconscious = T; }
		if (M.IsDead()) { TDead = T; break; }
	}
	AddInfo(FString::Printf(TEXT("untreated leg wound (severity 0.5): bleeds %.1f ml/s; class %d at 60 s; unconscious at %.0f s; dead at %.0f s; peak heart rate %.0f"), Rate, ClassAt60, TUnconscious, TDead, HrPeak));
	TestTrue(TEXT("bleed rate is a few hundred ml/min"), Rate > 8.f && Rate < 16.f);
	TestTrue(TEXT("collapse after roughly 2-3 minutes"), TUnconscious > 100.f && TUnconscious < 220.f);
	TestTrue(TEXT("death follows collapse"), TDead > TUnconscious && TDead < 330.f);
	TestTrue(TEXT("the heart races as blood is lost"), HrPeak > 100.f);
	TestTrue(TEXT("after a minute the casualty is already in class II shock"), ClassAt60 >= 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMedTreat, "Contact.Medical.TourniquetsStopLimbsNotTorsoAndPackingHelps", ContactSysFlags)
bool FContactMedTreat::RunTest(const FString& Parameters)
{
	{
		FContactMedicalModel M; M.Configure(FContactMedicalModel::FSettings());
		M.AddWound(EContactBodyRegion::LegL, EContactWoundKind::Gunshot, 0.6f);
		TestTrue(TEXT("a tourniquet goes on a limb"), M.ApplyTourniquet(EContactBodyRegion::LegL));
		TestEqual(TEXT("and stops that wound bleeding"), M.GetBleedRateMlPerSec(), 0.f);
		TestTrue(TEXT("a tourniquet cannot go on the chest"), !M.ApplyTourniquet(EContactBodyRegion::Torso));
		M.RemoveTourniquet(EContactBodyRegion::LegL);
		TestTrue(TEXT("removing it lets the wound bleed again"), M.GetBleedRateMlPerSec() > 5.f);
	}
	{
		FContactMedicalModel M; M.Configure(FContactMedicalModel::FSettings());
		M.AddWound(EContactBodyRegion::Torso, EContactWoundKind::Gunshot, 0.6f);
		const float Before = M.GetBleedRateMlPerSec();
		M.ApplyTourniquet(EContactBodyRegion::ArmL);
		TestEqual(TEXT("a tourniquet elsewhere does nothing for a chest wound"), M.GetBleedRateMlPerSec(), Before);
		TestTrue(TEXT("packing the wound works"), M.PackWound(EContactBodyRegion::Torso));
		TestTrue(TEXT("packing cuts the bleeding by ~85%"), FMath::IsNearlyEqual(M.GetBleedRateMlPerSec(), Before * 0.15f, Before * 0.02f));
		TestTrue(TEXT("there is nothing to pack on an uninjured arm"), !M.PackWound(EContactBodyRegion::ArmR));
	}
	{
		// A treated casualty survives where an untreated one dies.
		FContactMedicalModel Untreated, Treated;
		Untreated.Configure(FContactMedicalModel::FSettings()); Treated.Configure(FContactMedicalModel::FSettings());
		Untreated.AddWound(EContactBodyRegion::LegR, EContactWoundKind::Gunshot, 0.8f);
		Treated.AddWound(EContactBodyRegion::LegR, EContactWoundKind::Gunshot, 0.8f);
		for (int32 i = 0; i < 600; ++i)
		{
			if (i == 60) { Treated.ApplyTourniquet(EContactBodyRegion::LegR); } // 30 s in
			Untreated.Update(0.5f); Treated.Update(0.5f);
		}
		AddInfo(FString::Printf(TEXT("after 5 min: untreated dead=%d, treated alive blood %.0f%% conscious=%d"), Untreated.IsDead(), Treated.GetBloodFraction() * 100.f, Treated.IsConscious()));
		TestTrue(TEXT("untreated massive limb bleed is fatal"), Untreated.IsDead());
		TestTrue(TEXT("a tourniquet at 30 s saves the casualty"), !Treated.IsDead() && Treated.GetBloodFraction() > 0.55f);
	}
	{
		// Small wounds clot on their own.
		FContactMedicalModel M; M.Configure(FContactMedicalModel::FSettings());
		M.AddWound(EContactBodyRegion::ArmL, EContactWoundKind::Cut, 0.15f);
		const float Initial = M.GetBleedRateMlPerSec();
		for (int32 i = 0; i < 1200; ++i) { M.Update(0.5f); }
		TestTrue(TEXT("a scratch stops bleeding by itself"), M.GetBleedRateMlPerSec() < Initial * 0.1f && !M.IsDead());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMedDamage, "Contact.Medical.EnergyBecomesWoundsAndArmourAbsorbsIt", ContactSysFlags)
bool FContactMedDamage::RunTest(const FString& Parameters)
{
	const FContactAmmo Ammo = FContactAmmo::M855_556();
	FContactMedicalModel Head, Torso, Plated, Arm;
	for (FContactMedicalModel* M : { &Head, &Torso, &Plated, &Arm }) { M->Configure(FContactMedicalModel::FSettings()); }
	const float E100m = 1400.f; // M855 near 100 m
	Head.ApplyProjectileEnergy(EContactBodyRegion::Head, E100m);
	Torso.ApplyProjectileEnergy(EContactBodyRegion::Torso, E100m);
	Arm.ApplyProjectileEnergy(EContactBodyRegion::ArmL, E100m);
	FContactArmour Plates;
	Plates.AbsorbJoules[static_cast<int32>(EContactBodyRegion::Torso)] = 3500.f;
	const int32 PlatedWound = Plated.ApplyProjectileEnergy(EContactBodyRegion::Torso, E100m, &Plates);
	AddInfo(FString::Printf(TEXT("muzzle energy %.0f J; at 100 m %.0f J: head dead=%d | torso blood rate %.1f ml/s | plated torso wound=%d | arm bleed %.1f ml/s"), Ammo.MuzzleEnergyJ(), E100m, Head.IsDead(), Torso.GetBleedRateMlPerSec(), PlatedWound != INDEX_NONE, Arm.GetBleedRateMlPerSec()));
	TestTrue(TEXT("a rifle round to the head is fatal"), Head.IsDead());
	TestTrue(TEXT("a rifle round to the torso is a serious bleed, not instant death"), !Torso.IsDead() && Torso.GetBleedRateMlPerSec() > 8.f);
	TestTrue(TEXT("a plate carrier stops the same round"), PlatedWound == INDEX_NONE);
	TestTrue(TEXT("an arm hit bleeds"), Arm.GetBleedRateMlPerSec() > 4.f);
	FContactMedicalModel Low; Low.Configure(FContactMedicalModel::FSettings());
	TestTrue(TEXT("a spent round (10 J) leaves only a bruise"), Low.ApplyProjectileEnergy(EContactBodyRegion::LegL, 10.f) == INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMedMovement, "Contact.Medical.WoundsChangeHowASoldierMoves", ContactSysFlags)
bool FContactMedMovement::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Fit = T.SpawnAs<AContactSoldier>(FVector(0, -600, 0));
	AContactSoldier* Limping = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	AContactSoldier* Bleeding = T.SpawnAs<AContactSoldier>(FVector(0, 600, 0));
	T.Tick(60);
	Limping->Medical->GetModel().AddWound(EContactBodyRegion::LegL, EContactWoundKind::Gunshot, 0.6f);
	Bleeding->Medical->GetModel().AddWound(EContactBodyRegion::Torso, EContactWoundKind::Gunshot, 0.9f);
	T.Tick(60 * 4, [&](int32) { for (AContactSoldier* S : { Fit, Limping, Bleeding }) { S->AddMovementInput(FVector::ForwardVector, 1.f); } });
	const float VFit = Fit->GetVelocity().Size2D(), VLimp = Limping->GetVelocity().Size2D();
	AddInfo(FString::Printf(TEXT("run speed: fit %.0f | leg wound %.0f cm/s"), VFit, VLimp));
	TestTrue(TEXT("a leg wound slows the soldier (< 80% of a fit one)"), VLimp < VFit * 0.8f && VLimp > 40.f);

	// The bleeding one collapses.
	T.Tick(60 * 140);
	AddInfo(FString::Printf(TEXT("chest wound after 140 s: blood %.0f%%, conscious=%d, dead=%d, stance level %.2f, speed %.0f"), Bleeding->Medical->GetModel().GetBloodFraction() * 100.f, Bleeding->Medical->GetModel().IsConscious(), Bleeding->Medical->GetModel().IsDead(), Bleeding->GetCurrentStanceLevel(), Bleeding->GetVelocity().Size2D()));
	TestTrue(TEXT("a casualty who has lost this much blood cannot act"), !Bleeding->Medical->GetModel().IsConscious());
	TestTrue(TEXT("and goes down and stops moving"), Bleeding->GetCurrentStanceLevel() > 2.5f && Bleeding->GetVelocity().Size2D() < 5.f);
	return true;
}

// =====================================================================================================================
// Ballistics and weapon
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBallTrajectory, "Contact.Ballistics.M855TrajectoryIsPlausible", ContactSysFlags)
bool FContactBallTrajectory::RunTest(const FString& Parameters)
{
	const FContactAmmo Ammo = FContactAmmo::M855_556();
	FContactAtmosphere Std;
	const TArray<ContactBallistics::FTrajectoryPoint> Tr = ContactBallistics::Trajectory(Ammo, Std, 0.f, { 100.f, 300.f, 500.f });
	if (!TestEqual(TEXT("three samples"), Tr.Num(), 3)) { return false; }
	for (const auto& P : Tr) { AddInfo(FString::Printf(TEXT("%.0f m: %.3f s, %.0f m/s, drop %.2f m (bore flat), %.0f J"), P.RangeM, P.TimeS, P.SpeedMS, P.DropM, P.EnergyJ)); }
	TestTrue(TEXT("time of flight to 300 m is 0.33-0.45 s (published M855 data ~0.37 s)"), Tr[1].TimeS > 0.33f && Tr[1].TimeS < 0.45f);
	TestTrue(TEXT("velocity at 300 m is 580-720 m/s"), Tr[1].SpeedMS > 580.f && Tr[1].SpeedMS < 720.f);
	TestTrue(TEXT("time and drop increase monotonically with range"), Tr[0].TimeS < Tr[1].TimeS && Tr[1].TimeS < Tr[2].TimeS && Tr[0].DropM > Tr[1].DropM && Tr[1].DropM > Tr[2].DropM);
	TestTrue(TEXT("a flat-fired bullet has fallen 0.4-1.2 m by 300 m"), Tr[1].DropM < -0.4f && Tr[1].DropM > -1.2f);

	// Zeroed at 100 m, it lands low at 300 m by a believable amount.
	const float El = ContactBallistics::ZeroElevationDeg(Ammo, Std, 100.f);
	const TArray<ContactBallistics::FTrajectoryPoint> Z = ContactBallistics::Trajectory(Ammo, Std, El, { 100.f, 300.f });
	AddInfo(FString::Printf(TEXT("100 m zero: barrel elevated %.3f deg; at 300 m the bullet is %.2f m relative to the bore line, %.2f m below the line of sight"), El, Z[1].DropM, -(Z[1].DropM - 0.04f)));
	TestTrue(TEXT("the zero crosses the line of sight at 100 m"), FMath::Abs(Z[0].DropM - 0.04f) < 0.02f);
	TestTrue(TEXT("with a 100 m zero the bullet is 0.2-1.0 m low at 300 m"), (0.04f - Z[1].DropM) > 0.2f && (0.04f - Z[1].DropM) < 1.0f);

	// Environment.
	FContactAtmosphere Hot; Hot.TemperatureC = 40.f; Hot.AltitudeM = 2000.f;
	const auto TH = ContactBallistics::Trajectory(Ammo, Hot, 0.f, { 500.f });
	TestTrue(TEXT("thin hot air means less drag: faster at 500 m"), TH[0].SpeedMS > Tr[2].SpeedMS);
	FContactAtmosphere Wind; Wind.WindMS = FVector(0, 4.5, 0);
	const auto TW = ContactBallistics::Trajectory(Ammo, Wind, 0.f, { 300.f });
	AddInfo(FString::Printf(TEXT("4.5 m/s crosswind: %.2f m drift at 300 m"), TW[0].DriftM));
	TestTrue(TEXT("a 4.5 m/s crosswind pushes the bullet 0.1-0.4 m at 300 m"), TW[0].DriftM > 0.1f && TW[0].DriftM < 0.4f);
	const auto T762 = ContactBallistics::Trajectory(FContactAmmo::M80_762(), Std, 0.f, { 500.f });
	TestTrue(TEXT("the higher-BC 7.62 keeps more energy at 500 m than 5.56"), T762[0].EnergyJ > Tr[2].EnergyJ);
	const auto T9 = ContactBallistics::Trajectory(FContactAmmo::FMJ_9mm(), Std, 0.f, { 100.f });
	if (T9.Num() == 1) { AddInfo(FString::Printf(TEXT("9x19 FMJ at 100 m: %.0f m/s, %.0f J (published for 124 gr: ~1,000 fps = 305 m/s)"), T9[0].SpeedMS, T9[0].EnergyJ)); }
	TestTrue(TEXT("a 9 mm pistol round at 100 m is 280-335 m/s and 290-420 J (published: ~305 m/s)"), T9.Num() == 1 && T9[0].SpeedMS > 280.f && T9[0].SpeedMS < 335.f && T9[0].EnergyJ > 290.f && T9[0].EnergyJ < 420.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBallWorld, "Contact.Ballistics.BulletsInteractWithTheWorld", ContactSysFlags)
bool FContactBallWorld::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor(EContactSurface::Soil);
	T.AddBox(FVector(3000, 0, 150), FVector(3, 400, 300), FRotator::ZeroRotator, EContactSurface::Wood);       // 3 cm plank
	T.AddBox(FVector(6000, 0, 150), FVector(60, 400, 300), FRotator::ZeroRotator, EContactSurface::Concrete);   // 60 cm concrete wall
	T.AddBox(FVector(9000, 0, 150), FVector(2, 400, 300), FRotator::ZeroRotator, EContactSurface::Metal);       // 2 cm steel plate
	AContactSoldier* Shooter = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(10);
	UContactWeaponComponent* W = Shooter->Weapon;
	const FVector Origin(0, 0, 150);

	const FContactShotResult Plank = W->SimulateBullet(Origin, FVector::ForwardVector, false, Shooter);
	const FContactShotResult Wall = W->SimulateBullet(Origin + FVector(3200, 0, 0), FVector::ForwardVector, false, Shooter);
	const FContactShotResult Steel = W->SimulateBullet(Origin + FVector(6500, 0, 0), FVector::ForwardVector, false, Shooter);
	TestTrue(TEXT("a bullet goes through a 3 cm plank"), Plank.Hits.Num() >= 1 && Plank.Hits[0].bPenetrated);
	TestTrue(TEXT("and lands on the concrete wall behind it"), Plank.Hits.Num() >= 2 && Plank.Hits.Last().bStopped && Plank.Hits.Last().Surface == EContactSurface::Concrete);
	TestTrue(TEXT("60 cm of concrete stops it"), Wall.Hits.Num() == 1 && Wall.Hits[0].bStopped && !Wall.Hits[0].bPenetrated);
	TestTrue(TEXT("a 2 cm steel plate stops 5.56 ball"), Steel.Hits.Num() == 1 && Steel.Hits[0].bStopped);
	if (Plank.Hits.Num() >= 1)
	{
		AddInfo(FString::Printf(TEXT("plank hit at %.0f m/s (%.0f J); concrete hit after plank at %.0f m/s"), Plank.Hits[0].SpeedMS, Plank.Hits[0].EnergyAtImpactJ, Plank.Hits.Num() >= 2 ? Plank.Hits.Last().SpeedMS : 0.f));
		if (Plank.Hits.Num() >= 2) { TestTrue(TEXT("the plank slowed it"), Plank.Hits.Last().SpeedMS < Plank.Hits[0].SpeedMS); }
	}

	// A grazing hit on hard ground ricochets; a steep hit into soil is simply stopped.
	T.AddBox(FVector(1000, -3000, -3), FVector(4000, 1000, 10), FRotator::ZeroRotator, EContactSurface::Concrete); // top at z = +2
	const FContactShotResult Graze = W->SimulateBullet(FVector(0, -3000, 25), FVector(1, 0, -0.06).GetSafeNormal(), false, Shooter);
	const FContactShotResult Steep = W->SimulateBullet(FVector(0, 0, 150), FVector(1, 0, -0.5).GetSafeNormal(), false, Shooter);
	TestTrue(TEXT("a 3.5 degree shot at a concrete slab ricochets"), Graze.Hits.Num() >= 1 && Graze.Hits[0].bRicochet);
	TestTrue(TEXT("a steep shot into soil is stopped"), Steep.Hits.Num() >= 1 && Steep.Hits[0].bStopped);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeaponFire, "Contact.Weapon.FiresWoundsAndRespectsCadenceAmmoAndReload", ContactSysFlags)
bool FContactWeaponFire::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Shooter = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	AContactSoldier* Target = T.SpawnAs<AContactSoldier>(FVector(5000, 0, 0), FRotator(0, 180, 0));
	AContactSoldier* Armoured = T.SpawnAs<AContactSoldier>(FVector(5000, 800, 0), FRotator(0, 180, 0));
	Target->bApplyStandardLoadout = false;
	T.Tick(60);
	UContactWeaponComponent* W = Shooter->Weapon;
	W->SetRandomSeed(7);
	W->Spec.SpreadMOA = 0.f;

	// Aim at the target's chest, 50 m away.
	const FVector Origin = Shooter->GetActorLocation() + FVector(0, 0, 40);
	const FVector Aim = (Target->GetActorLocation() + FVector(0, 0, 30) - Origin).GetSafeNormal();
	double Now = T.World->GetTimeSeconds();
	Target->Medical->Armour = FContactArmour();
	TestTrue(TEXT("the rifle fires"), W->TryFire(Origin, Aim, Now));
	TestEqual(TEXT("one round used"), W->GetRoundsInMagazine(), 29);
	const FContactShotResult& R = W->GetLastShot();
	AddInfo(FString::Printf(TEXT("50 m shot: TOF %.3f s, %d hit(s), energy at impact %.0f J, target wounds %d, blood %.0f%%"), R.TimeOfFlightS, R.Hits.Num(), R.Hits.Num() ? R.Hits.Last().EnergyAtImpactJ : 0.f, Target->Medical->GetModel().GetWounds().Num(), Target->Medical->GetModel().GetBloodFraction() * 100.f));
	TestTrue(TEXT("the round reached the body"), R.Hits.Num() == 1 && R.Hits[0].Actor.Get() == Target);
	TestTrue(TEXT("and wounded the person it hit"), Target->Medical->GetModel().GetWounds().Num() == 1 && Target->Medical->GetModel().GetBleedRateMlPerSec() > 4.f);
	TestTrue(TEXT("energy at 50 m is close to muzzle energy (1.5-1.7 kJ)"), R.Hits.Num() && R.Hits[0].EnergyAtImpactJ > 1300.f && R.Hits[0].EnergyAtImpactJ < 1750.f);

	// Armour: the standard loadout (plate carrier + helmet) soldier takes no wound from a centre-mass hit.
	const FVector AimA = (Armoured->GetActorLocation() + FVector(0, 0, 30) - Origin).GetSafeNormal();
	Now += 1.0;
	W->TryFire(Origin, AimA, Now);
	TestTrue(TEXT("a plate carrier stops a chest hit"), Armoured->Medical->GetModel().GetWounds().Num() == 0);

	// Cadence, magazine, reload.
	TestTrue(TEXT("cannot fire faster than the cyclic rate"), !W->TryFire(Origin, Aim, Now + 0.01));
	TestTrue(TEXT("but can after one cycle (75 ms at 800 rpm)"), W->TryFire(Origin, Aim, Now + 0.08));
	W->SetAmmoCount(1, 60);
	TestTrue(TEXT("last round fires"), W->TryFire(Origin, Aim, Now + 1.0));
	TestTrue(TEXT("an empty magazine does not"), !W->TryFire(Origin, Aim, Now + 2.0));
	W->StartReload(Now + 2.0);
	TestTrue(TEXT("reloading blocks fire"), !W->TryFire(Origin, Aim, Now + 3.0));
	TestTrue(TEXT("and takes the magazine out of the reserve"), W->GetRoundsInMagazine() == 30 && W->GetReserveRounds() == 30);
	TestTrue(TEXT("after the reload time it fires again"), W->TryFire(Origin, Aim, Now + 2.0 + W->Spec.ReloadSeconds + 0.1));
	return true;
}

// =====================================================================================================================
// Weather
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeatherSun, "Contact.Weather.SunPositionMatchesAstronomy", ContactSysFlags)
bool FContactWeatherSun::RunTest(const FString& Parameters)
{
	using namespace ContactWeather;
	const FSolar Equinox = SunPosition(0.f, 0.f, 80, 12.f, 0.f);
	const FSolar Summer45 = SunPosition(45.f, 0.f, 172, 12.f, 0.f);
	const FSolar Winter45 = SunPosition(45.f, 0.f, 355, 12.f, 0.f);
	const FSolar Midnight = SunPosition(45.f, 0.f, 172, 0.f, 0.f);
	const FSolar Morning = SunPosition(45.f, 0.f, 172, 8.f, 0.f);
	const FSolar Evening = SunPosition(45.f, 0.f, 172, 16.f, 0.f);
	AddInfo(FString::Printf(TEXT("equator equinox noon %.1f | 45N solstice noon %.1f (expect 68.4) | 45N winter noon %.1f (expect 21.6) | midnight %.1f | az 08h %.0f 16h %.0f"), Equinox.ElevationDeg, Summer45.ElevationDeg, Winter45.ElevationDeg, Midnight.ElevationDeg, Morning.AzimuthDeg, Evening.AzimuthDeg));
	TestTrue(TEXT("the sun is overhead at the equator on the equinox"), Equinox.ElevationDeg > 88.f);
	TestTrue(TEXT("45N summer noon elevation = 90 - 45 + 23.44"), FMath::IsNearlyEqual(Summer45.ElevationDeg, 68.4f, 1.0f));
	TestTrue(TEXT("45N winter noon elevation = 90 - 45 - 23.44"), FMath::IsNearlyEqual(Winter45.ElevationDeg, 21.6f, 1.0f));
	TestTrue(TEXT("the sun is below the horizon at midnight"), Midnight.ElevationDeg < 0.f);
	TestTrue(TEXT("it rises in the east and sets in the west"), Morning.AzimuthDeg > 45.f && Morning.AzimuthDeg < 135.f && Evening.AzimuthDeg > 225.f && Evening.AzimuthDeg < 315.f);
	TestTrue(TEXT("noon sun is due south in the northern hemisphere"), FMath::Abs(Summer45.AzimuthDeg - 180.f) < 8.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeatherModelTest, "Contact.Weather.StatesAreSeededSmoothAndConsistent", ContactSysFlags)
bool FContactWeatherModelTest::RunTest(const FString& Parameters)
{
	auto Run = [](int32 Seed, TArray<uint8>& States, float& MaxCloudStep, float& MaxTemp, float& MinTemp, float& MaxWind, float& WetMax)
	{
		FContactWeatherSettings S; S.Seed = Seed; S.TimeScale = 600.f; S.StateChangeMinutes = 20.f;
		FContactWeatherModel M; M.Configure(S);
		float PrevCloud = M.Get().CloudCover;
		MaxTemp = -100; MinTemp = 100; MaxWind = 0; WetMax = 0; MaxCloudStep = 0;
		EContactWeatherState Last = M.Get().State;
		States.Add(static_cast<uint8>(Last));
		for (int32 i = 0; i < 60 * 60 * 3; ++i) // 3 simulated hours... at 600x = 30 days
		{
			M.Update(1.f / 60.f);
			const FContactEnvironment& E = M.Get();
			MaxCloudStep = FMath::Max(MaxCloudStep, FMath::Abs(E.CloudCover - PrevCloud)); PrevCloud = E.CloudCover;
			MaxTemp = FMath::Max(MaxTemp, E.TemperatureC); MinTemp = FMath::Min(MinTemp, E.TemperatureC);
			MaxWind = FMath::Max(MaxWind, static_cast<float>(E.WindMS.Size()));
			WetMax = FMath::Max(WetMax, E.Wetness);
			if (E.State != Last) { Last = E.State; States.Add(static_cast<uint8>(Last)); }
		}
	};
	TArray<uint8> A, B, C; float cs1, mx1, mn1, w1, wet1, cs2, mx2, mn2, w2, wet2, cs3, mx3, mn3, w3, wet3;
	Run(11, A, cs1, mx1, mn1, w1, wet1); Run(11, B, cs2, mx2, mn2, w2, wet2); Run(99, C, cs3, mx3, mn3, w3, wet3);
	AddInfo(FString::Printf(TEXT("seed 11: %d state changes, temp %.1f..%.1f C, max wind %.1f m/s, max wetness %.2f, largest per-frame cloud change %.4f"), A.Num(), mn1, mx1, w1, wet1, cs1));
	TestTrue(TEXT("the same seed gives exactly the same weather"), A == B && mx1 == mx2 && w1 == w2);
	TestTrue(TEXT("a different seed gives a different sequence"), A != C);
	TestTrue(TEXT("weather actually changes"), A.Num() > 5);
	TestTrue(TEXT("transitions are gradual (cloud cover never jumps)"), cs1 < 0.03f);
	TestTrue(TEXT("temperatures stay in a believable band"), mn1 > -10.f && mx1 < 35.f);
	TestTrue(TEXT("winds stay below hurricane force and above dead calm"), w1 > 1.5f && w1 < 25.f);
	TestTrue(TEXT("it rains enough to wet the ground"), wet1 > 0.05f);
	// Adjacent states only: no clear -> storm jumps.
	bool bJump = false;
	for (int32 i = 1; i < A.Num(); ++i) { if (FMath::Abs(static_cast<int32>(A[i]) - static_cast<int32>(A[i - 1])) > 2) { bJump = true; } }
	TestTrue(TEXT("no sudden jump from clear sky to storm"), !bJump);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactWeatherActorTest, "Contact.Weather.ActorPublishesEnvironmentToTheWorld", ContactSysFlags)
bool FContactWeatherActorTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	AContactWeatherActor* Weather = T.World->SpawnActorDeferred<AContactWeatherActor>(AContactWeatherActor::StaticClass(), FTransform::Identity);
	Weather->Settings.StartHour = 12.f;
	Weather->FinishSpawning(FTransform::Identity);
	T.Tick(5);
	UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("environment subsystem"), Env)) { return false; }
	AddInfo(FString::Printf(TEXT("sun elevation %.1f deg, temperature %.1f C, wind %.1f m/s, visibility %.0f m"), Env->GetEnvironment().SunElevationDeg, Env->GetEnvironment().TemperatureC, Env->GetEnvironment().WindMS.Size(), Env->GetEnvironment().VisibilityM));
	TestTrue(TEXT("the actor published a sun above the horizon at midday"), Env->GetEnvironment().SunElevationDeg > 30.f);
	TestTrue(TEXT("the sun light component points down"), Weather->Sun->GetComponentRotation().Pitch < -20.f);
	return true;
}

// =====================================================================================================================
// Squads
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSquadTest, "Contact.Squad.SeatsAreHumanOnlyAndVacanciesStayVacant", ContactSysFlags)
bool FContactSquadTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("squad subsystem"), Squads)) { return false; }
	AContactSquadInfo* Alpha = Squads->CreateSquad(TEXT("Alpha"));
	if (!TestNotNull(TEXT("squad created"), Alpha)) { return false; }
	TestEqual(TEXT("a new squad has 8 seats, all vacant"), Alpha->GetVacantCount(), 8);

	auto NewPlayer = [&](const TCHAR* Name) { APlayerState* PS = T.World->SpawnActor<APlayerState>(); PS->SetPlayerName(Name); return PS; };
	APlayerState* Ada = NewPlayer(TEXT("Ada")); APlayerState* Bo = NewPlayer(TEXT("Bo")); APlayerState* Cy = NewPlayer(TEXT("Cy"));
	APlayerState* Bot = T.World->SpawnActor<APlayerState>(); Bot->SetIsABot(true);

	TestTrue(TEXT("a human joins"), Squads->Join(Alpha, Ada));
	TestTrue(TEXT("a second human joins"), Squads->Join(Alpha, Bo));
	TestTrue(TEXT("a bot is refused"), !Squads->Join(Alpha, Bot));
	TestTrue(TEXT("a player cannot hold two seats"), !Squads->Join(Alpha, Ada));
	TestEqual(TEXT("two seats taken, six vacant (leader seat is never auto-filled)"), Alpha->GetOccupiedCount(), 2);
	TestTrue(TEXT("nobody is leader yet"), Alpha->GetLeader() == nullptr);

	TestTrue(TEXT("the operator can appoint a leader from the squad"), Squads->PromoteToLeader(Alpha, nullptr, Ada));
	TestTrue(TEXT("Ada leads"), Alpha->GetLeader() == Ada);
	TestTrue(TEXT("a non-leader cannot appoint"), !Squads->PromoteToLeader(Alpha, Bo, Bo));
	Squads->Join(Alpha, Cy);
	TestTrue(TEXT("the leader can hand over command"), Squads->PromoteToLeader(Alpha, Ada, Bo));
	TestTrue(TEXT("Bo leads, Ada moved to Bo's old seat"), Alpha->GetLeader() == Bo && Alpha->FindSlotOf(Ada) != INDEX_NONE);

	TestTrue(TEXT("the leader leaves"), Squads->Leave(Alpha, Bo));
	TestTrue(TEXT("the leader seat stays EMPTY: nobody inherits it"), Alpha->GetLeader() == nullptr);
	TestEqual(TEXT("two humans remain; six seats are vacant"), Alpha->GetOccupiedCount(), 2);
	for (int32 i = 0; i < 20; ++i) { T.Tick(30); }
	TestEqual(TEXT("and still are after time passes"), Alpha->GetOccupiedCount(), 2);
	int32 AIControllers = 0;
	for (TActorIterator<AController> It(T.World); It; ++It) { ++AIControllers; }
	TestEqual(TEXT("no controllers of any kind were created to fill seats"), AIControllers, 0);
	return true;
}

// =====================================================================================================================
// Replay
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactReplayTest, "Contact.Replay.InputRecordingReproducesTheSameMovement", ContactSysFlags)
bool FContactReplayTest::RunTest(const FString& Parameters)
{
	const float Dt = 1.f / 60.f;
	FContactInputRecording Recording;
	FVector Final1, Final2;
	float Stance1, Stance2;
	{
		FContactTestWorld T;
		T.AddFloor();
		T.AddBox(FVector(1500, 0, 20), FVector(200, 600, 40));
		AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
		S->bForceLocalSimulationForTests = true;
		T.Tick(30);
		S->InputRecorder = MakeShared<FContactInputRecorder>();
		S->InputRecorder->Begin(T.World->GetTimeSeconds());
		T.Tick(60 * 10, [&](int32 F)
		{
			if (F == 0) { S->SetSprintHeld(true); }
			if (F == 200) { S->SetSprintHeld(false); }
			if (F == 260) { S->ToggleStance(EContactStance::Crouching); }
			if (F == 420) { S->ToggleStance(EContactStance::Crouching); }
			if (F % 90 == 45) { S->LookInput(0.6f * (F % 180 == 45 ? 1.f : -1.f), 0.f); }
			S->MoveInput(FVector2D(F > 300 ? 0.3f : 0.f, 1.f));
		}, Dt);
		S->InputRecorder->End(T.World->GetTimeSeconds());
		Recording = S->InputRecorder->GetRecording();
		Final1 = S->GetActorLocation(); Stance1 = S->GetCurrentStanceLevel();
		AddInfo(FString::Printf(TEXT("recorded %d events over %.1f s; ended at %s"), Recording.Events.Num(), Recording.Duration, *Final1.ToCompactString()));
	}

	// Save and load.
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Contact/test_recording.crec");
	TestTrue(TEXT("saves"), Recording.SaveToFile(Path));
	FContactInputRecording Loaded;
	TestTrue(TEXT("loads"), Loaded.LoadFromFile(Path));
	TestTrue(TEXT("the file round-trips bit for bit"), Loaded == Recording);
	FContactInputRecording Garbage;
	TestTrue(TEXT("a corrupt file is rejected"), !Garbage.LoadFromFile(FPaths::ProjectConfigDir() / TEXT("DefaultEngine.ini")));

	{
		FContactTestWorld T;
		T.AddFloor();
		T.AddBox(FVector(1500, 0, 20), FVector(200, 600, 40));
		AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
		S->bForceLocalSimulationForTests = true;
		T.Tick(30);
		FContactInputPlayer Player;
		Player.Begin(&Loaded);
		const double Start = T.World->GetTimeSeconds();
		T.Tick(60 * 10, [&](int32) { Player.Advance(S, T.World->GetTimeSeconds() - Start); }, Dt);
		Final2 = S->GetActorLocation(); Stance2 = S->GetCurrentStanceLevel();
		AddInfo(FString::Printf(TEXT("replayed: ended at %s, difference %.3f cm"), *Final2.ToCompactString(), (Final1 - Final2).Size()));
	}
	TestTrue(TEXT("the replay ends within 2 cm of the original run"), (Final1 - Final2).Size() < 2.0);
	TestTrue(TEXT("with the same stance"), FMath::Abs(Stance1 - Stance2) < 0.01f);
	TestTrue(TEXT("and the soldier really went somewhere"), Final1.Size2D() > 500.0);
	return true;
}

// =====================================================================================================================
// Server admin
// =====================================================================================================================

namespace
{
	struct FTestClient
	{
		FSocket* Sock = nullptr;
		FString Buffer;
		bool Connect(int32 Port)
		{
			ISocketSubsystem* SS = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
			Sock = SS->CreateSocket(NAME_Stream, TEXT("TestAdminClient"), false);
			TSharedRef<FInternetAddr> Addr = SS->CreateInternetAddr();
			bool bValid = false;
			Addr->SetIp(TEXT("127.0.0.1"), bValid);
			Addr->SetPort(Port);
			return Sock->Connect(*Addr);
		}
		void Send(const FString& Line)
		{
			const FTCHARToUTF8 U(*(Line + TEXT("\n")));
			int32 Sent = 0;
			Sock->Send(reinterpret_cast<const uint8*>(U.Get()), U.Length(), Sent);
		}
		/** Pump the server until a reply line shows up. */
		FString Request(FContactAdminServer& Server, UWorld* World, const FString& Line)
		{
			Send(Line);
			for (int32 i = 0; i < 200; ++i)
			{
				Server.Tick(World);
				uint32 Size = 0;
				while (Sock->HasPendingData(Size))
				{
					TArray<uint8> B; B.SetNumUninitialized(Size); int32 Read = 0;
					Sock->Recv(B.GetData(), B.Num(), Read);
					Buffer += FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(B.GetData()), Read));
				}
				int32 NL;
				if (Buffer.FindChar(TEXT('\n'), NL)) { const FString L = Buffer.Left(NL); Buffer.RightChopInline(NL + 1); return L; }
				FPlatformProcess::Sleep(0.005f);
			}
			return FString();
		}
		~FTestClient() { if (Sock) { Sock->Close(); ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Sock); } }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAdminTest, "Contact.Admin.ConsoleAuthenticatesAndOperatesTheServer", ContactSysFlags)
bool FContactAdminTest::RunTest(const FString& Parameters)
{
	ContactAdmin::ResetBansForTests();
	FContactTestWorld T;
	T.AddFloor();
	AContactGameState* GS = T.World->SpawnActor<AContactGameState>();
	T.World->SetGameState(GS);
	TArray<APlayerController*> PCs;
	for (const TCHAR* Name : { TEXT("Ada"), TEXT("Bo") })
	{
		APlayerController* PC = T.World->SpawnActor<APlayerController>();
		APlayerState* PS = T.World->SpawnActor<APlayerState>();
		PS->SetPlayerName(Name);
		PC->PlayerState = PS; PS->SetOwner(PC);
		PC->Possess(T.SpawnSoldier(FVector(PCs.Num() * 300.f, 0, 0)));
		PCs.Add(PC);
	}
	T.Tick(2);

	FContactAdminServer Refused;
	TestTrue(TEXT("the console refuses to start without a token"), !Refused.Start(0, TEXT("")));

	FContactAdminServer Server;
	if (!TestTrue(TEXT("the console starts with a token"), Server.Start(0, TEXT("s3cret")))) { return false; }
	FTestClient Client;
	if (!TestTrue(TEXT("a client connects"), Client.Connect(Server.GetPort()))) { return false; }

	const FString NoAuth = Client.Request(Server, T.World, TEXT("status"));
	TestTrue(TEXT("commands before authentication are refused"), NoAuth.Contains(TEXT("\"ok\":false")));
	const FString BadAuth = Client.Request(Server, T.World, TEXT("AUTH wrong"));
	TestTrue(TEXT("a wrong token is denied"), BadAuth.Contains(TEXT("denied")));
	const FString Auth = Client.Request(Server, T.World, TEXT("AUTH s3cret"));
	TestTrue(TEXT("the right token is accepted"), Auth.Contains(TEXT("\"ok\":true")));

	const FString Status = Client.Request(Server, T.World, TEXT("status"));
	AddInfo(Status);
	TestTrue(TEXT("status reports two humans"), Status.Contains(TEXT("\"humans\":2")));
	TestTrue(TEXT("status reports a clean population"), Status.Contains(TEXT("\"population_clean\":true")));
	const FString Players = Client.Request(Server, T.World, TEXT("players"));
	TestTrue(TEXT("players lists both by name"), Players.Contains(TEXT("Ada")) && Players.Contains(TEXT("Bo")));
	const FString Kick = Client.Request(Server, T.World, TEXT("kick Bo cheating"));
	TestTrue(TEXT("kick succeeds"), Kick.Contains(TEXT("\"ok\":true")));
	T.Tick(2);
	TestTrue(TEXT("Bo's controller is gone"), !IsValid(PCs[1]));
	const FString Ban = Client.Request(Server, T.World, TEXT("ban Mallory"));
	TestTrue(TEXT("ban succeeds"), Ban.Contains(TEXT("\"ok\":true")) && ContactAdmin::IsBanned(TEXT("mallory")));
	TestTrue(TEXT("bans are listed"), Client.Request(Server, T.World, TEXT("bans")).Contains(TEXT("mallory")));
	TestTrue(TEXT("unban works"), Client.Request(Server, T.World, TEXT("unban Mallory")).Contains(TEXT("\"ok\":true")) && !ContactAdmin::IsBanned(TEXT("Mallory")));
	TestTrue(TEXT("unknown commands are rejected cleanly"), Client.Request(Server, T.World, TEXT("format c:")).Contains(TEXT("unknown")));

	// Brute force: five failures drop the connection.
	FTestClient Attacker;
	Attacker.Connect(Server.GetPort());
	for (int32 i = 0; i < 5; ++i) { Attacker.Request(Server, T.World, FString::Printf(TEXT("AUTH guess%d"), i)); }
	const FString After = Attacker.Request(Server, T.World, TEXT("AUTH s3cret"));
	TestTrue(TEXT("after five bad guesses the connection is dropped (even the right token gets no answer)"), After.IsEmpty());
	ContactAdmin::ResetBansForTests();
	return true;
}

// =====================================================================================================================
// Radio
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRadioTest, "Contact.Radio.LinkBudgetObstructionAndFrequencyDecideWhoHearsWhom", ContactSysFlags)
bool FContactRadioTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("free-space loss of 1 km at 150 MHz is 75.96 dB"), FMath::IsNearlyEqual(ContactRadio::FreeSpacePathLossDb(1.f, 150.f), 75.96f, 0.05f));
	TestTrue(TEXT("doubling the distance costs 6 dB"), FMath::IsNearlyEqual(ContactRadio::FreeSpacePathLossDb(2.f, 150.f) - ContactRadio::FreeSpacePathLossDb(1.f, 150.f), 6.02f, 0.05f));
	TestTrue(TEXT("radio horizon for two people (1.7 m) is about 10.7 km"), FMath::IsNearlyEqual(ContactRadio::RadioHorizonKm(1.7f, 1.7f), 10.7f, 0.5f));
	TestTrue(TEXT("intelligibility rises with SNR"), ContactRadio::IntelligibilityFromSnr(-10.f) == 0.f && ContactRadio::IntelligibilityFromSnr(30.f) == 1.f && ContactRadio::IntelligibilityFromSnr(8.f) > 0.3f);

	// Beyond the horizon only diffraction is left: a 50 km link between two people on foot is dead.
	const FContactRadioLink Far = ContactRadio::ComputeLink(nullptr, FVector(0, 0, 170), FVector(5'000'000, 0, 170), 150.f, 5.f, 0.f, nullptr, nullptr);
	const FContactRadioLink Close = ContactRadio::ComputeLink(nullptr, FVector(0, 0, 170), FVector(100'000, 0, 170), 150.f, 5.f, 0.f, nullptr, nullptr);
	AddInfo(FString::Printf(TEXT("1 km: rx %.0f dBm SNR %.0f dB -> %.2f | 50 km: rx %.0f dBm SNR %.0f dB -> %.2f"), Close.RxPowerDbm, Close.SnrDb, Close.Intelligibility, Far.RxPowerDbm, Far.SnrDb, Far.Intelligibility));
	TestTrue(TEXT("1 km on open ground is clear"), Close.Intelligibility > 0.95f);
	TestTrue(TEXT("50 km on foot is not"), Far.Intelligibility < 0.05f);

	FContactTestWorld T;
	T.AddBox(FVector(0, 0, -50), FVector(2'000'000, 2'000'000, 100));
	T.AddBox(FVector(50000, 0, 300), FVector(2000, 4000, 600), FRotator::ZeroRotator, EContactSurface::Concrete); // a building 490-510 m east
	AContactSoldier* A = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	AContactSoldier* NearSame = T.SpawnAs<AContactSoldier>(FVector(0, 20000, 0));
	AContactSoldier* FarSame = T.SpawnAs<AContactSoldier>(FVector(0, -900000, 0));      // 9 km, open ground
	AContactSoldier* Behind = T.SpawnAs<AContactSoldier>(FVector(100000, 0, 0));        // 1 km east, behind the building
	AContactSoldier* Clear = T.SpawnAs<AContactSoldier>(FVector(-100000, 0, 0));        // 1 km west, nothing in the way
	AContactSoldier* OtherFreq = T.SpawnAs<AContactSoldier>(FVector(0, 5000, 0));
	OtherFreq->Radio->FrequencyMHz = 152.f;
	T.Tick(5);
	const auto Listeners = A->Radio->FindListeners(0.f);
	TMap<const AActor*, FContactRadioLink> Links;
	for (const auto& L : Listeners) { if (L.Radio.IsValid()) { Links.Add(L.Radio->GetOwner(), L.Link); } }
	AddInfo(FString::Printf(TEXT("200 m: rx %.0f dBm | 9 km: %.0f dBm | 1 km clear: %.0f dBm | 1 km behind a building: %.0f dBm (LOS %d) | other frequency: %s"),
		Links.FindRef(NearSame).RxPowerDbm, Links.FindRef(FarSame).RxPowerDbm, Links.FindRef(Clear).RxPowerDbm, Links.FindRef(Behind).RxPowerDbm, Links.FindRef(Behind).bLineOfSight, Links.Contains(OtherFreq) ? TEXT("heard") : TEXT("not heard")));
	TestTrue(TEXT("a radio 200 m away is crystal clear"), Links.FindRef(NearSame).Intelligibility > 0.95f);
	TestTrue(TEXT("9 km away is weaker than 200 m away"), Links.FindRef(FarSame).RxPowerDbm < Links.FindRef(NearSame).RxPowerDbm - 20.f);
	TestTrue(TEXT("the same distance behind a building costs at least 15 dB"), Links.FindRef(Clear).RxPowerDbm - Links.FindRef(Behind).RxPowerDbm > 15.f && !Links.FindRef(Behind).bLineOfSight && Links.FindRef(Clear).bLineOfSight);
	TestTrue(TEXT("a radio on another channel is not heard at all"), !Links.Contains(OtherFreq));
	TestTrue(TEXT("best signal is listed first"), Listeners.Num() >= 1 && Listeners[0].Link.Intelligibility >= Listeners.Last().Link.Intelligibility);
	A->Radio->bPoweredOn = false;
	TestTrue(TEXT("a radio that is off transmits to nobody"), A->Radio->FindListeners().Num() == 0);
	return true;
}

// =====================================================================================================================
// Loadout
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLoadoutTest, "Contact.Loadout.MassArmourAndSlotsAffectTheSoldier", ContactSysFlags)
bool FContactLoadoutTest::RunTest(const FString& Parameters)
{
	const FContactLoadout Kit = FContactLoadout::StandardRifleman();
	FString Reason;
	TestTrue(TEXT("the standard kit is legal"), Kit.IsValid(&Reason));
	AddInfo(FString::Printf(TEXT("standard rifleman: %d items, %.1f kg (+6 kg uniform and personal items)"), Kit.Items.Num(), Kit.TotalMassKg()));
	TestTrue(TEXT("a combat load is 20-35 kg"), Kit.TotalMassKg() + 6.f > 20.f && Kit.TotalMassKg() + 6.f < 35.f);
	TestTrue(TEXT("plates protect the torso, the helmet the head"), Kit.BuildArmour().AbsorbJoules[static_cast<int32>(EContactBodyRegion::Torso)] > 3000.f && Kit.BuildArmour().AbsorbJoules[static_cast<int32>(EContactBodyRegion::Head)] > 500.f && Kit.BuildArmour().AbsorbJoules[static_cast<int32>(EContactBodyRegion::LegL)] == 0.f);
	FContactLoadout Silly = Kit;
	Silly.Add(FContactItem::Helmet());
	TestTrue(TEXT("two helmets do not fit on one head"), !Silly.IsValid(&Reason));

	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* Light = T.SpawnAs<AContactSoldier>(FVector(0, -400, 0));
	AContactSoldier* Heavy = T.SpawnAs<AContactSoldier>(FVector(0, 400, 0));
	Light->bApplyStandardLoadout = false;
	Light->LoadKg = 5.f; Light->GetContactMovement()->Modifiers.LoadKg = 5.f;
	T.Tick(30);
	FContactLoadout Burden = Kit;
	for (int32 i = 0; i < 4; ++i) { Burden.Add(FContactItem::WaterLitre()); }
	Burden.Items.RemoveAll([](const FContactItem& I) { return I.Slot == EContactSlot::Back; });
	for (int32 i = 0; i < 4; ++i) { FContactItem Pack = FContactItem::WaterLitre(); Pack.MassKg = 9.f; Burden.Add(Pack); }
	Burden.ApplyTo(Heavy);
	AddInfo(FString::Printf(TEXT("Heavy now carries %.1f kg; Light carries %.1f kg"), Heavy->LoadKg, Light->LoadKg));
	T.Tick(60 * 5, [&](int32) { Light->AddMovementInput(FVector::ForwardVector, 1.f); Heavy->AddMovementInput(FVector::ForwardVector, 1.f); });
	TestTrue(TEXT("more weight means a slower soldier"), Heavy->GetVelocity().Size2D() < Light->GetVelocity().Size2D() * 0.99f);
	TestTrue(TEXT("and a higher energy bill"), Heavy->GetPhysiology().GetLastPowerW() > Light->GetPhysiology().GetLastPowerW());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
