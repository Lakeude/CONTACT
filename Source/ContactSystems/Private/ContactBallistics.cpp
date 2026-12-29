// CONTACT - ContactSystems: ballistics

#include "ContactBallistics.h"
#include "Misc/ConfigCacheIni.h"
#include "ContactModels.h"
#include "ContactFx.h"
#include "ContactFeedback.h"
#include "ContactTestDummy.h"
#include "ContactRangeTarget.h"
#include "Net/UnrealNetwork.h"
#include "ContactMedical.h"
#include "ContactDestruction.h"
#include "ContactProcBuilding.h"
#include "ContactInteractiveDoor.h"
#include "ContactCharacter.h"
#include "ContactSoldier.h"
#include "ContactVehicle.h"
#include "ContactAudio.h"
#include "ContactSurface.h"
#include "ContactLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "CollisionQueryParams.h"

float FContactAtmosphere::AirDensity() const
{
	// Pressure falls roughly 12 Pa per metre of altitude near sea level.
	const float PressurePa = (PressureHPa * 100.f) - 12.f * AltitudeM;
	return FMath::Max(0.2f, PressurePa / (287.05f * (TemperatureC + 273.15f)));
}

float FContactAtmosphere::SpeedOfSound() const
{
	return 331.3f * FMath::Sqrt(1.f + TemperatureC / 273.15f);
}

FContactAmmo FContactAmmo::M855_556() { return FContactAmmo(); }
FContactAmmo FContactAmmo::M80_762()
{
	FContactAmmo A;
	A.Name = TEXT("7.62x51 M80");
	A.MuzzleVelocityMS = 838.f; A.MassGrams = 9.65f; A.BallisticCoefficientG1 = 0.393f; A.DiameterMM = 7.82f;
	return A;
}
FContactAmmo FContactAmmo::FMJ_9mm()
{
	FContactAmmo A;
	A.Name = TEXT("9x19 FMJ");
	A.MuzzleVelocityMS = 360.f; A.MassGrams = 7.45f; A.BallisticCoefficientG1 = 0.145f; A.DiameterMM = 9.0f;
	return A;
}

FContactAmmo FContactAmmo::Buck_12ga()
{
	// 00 buckshot: a 8.4 mm lead pellet of about 3.5 g leaving a 70 cm barrel at roughly 400 m/s. A sphere sheds speed fast. The BC is an estimate
	// (a G1 figure for a sphere is only a fit): it is chosen so a pellet loses about a fifth of its speed in 30 m, in line with chronograph figures
	// published for 00 buck (roughly 1,325 fps at the muzzle and 1,000 fps at 40 yd).
	FContactAmmo A;
	A.Name = TEXT("12 gauge 00 buck");
	A.MuzzleVelocityMS = 400.f; A.MassGrams = 3.5f; A.BallisticCoefficientG1 = 0.028f; A.DiameterMM = 8.4f;
	return A;
}

FContactAmmo FContactAmmo::PG7V_85()
{
	// PG-7V: ~2 kg warhead at ~85 m/s (boosted launch speed; slower, weightier flight with visible travel time).
	FContactAmmo A;
	A.Name = TEXT("PG-7V 85mm");
	A.MuzzleVelocityMS = 85.f; A.MassGrams = 2000.f; A.BallisticCoefficientG1 = 0.35f; A.DiameterMM = 85.f;
	return A;
}

FContactAmmo FContactAmmo::HE_40mm()
{
	// 40x46 mm HE: a 230 g grenade leaving at about 76 m/s. It is blunt, so it drags; the BC is an estimate from its mass and diameter.
	FContactAmmo A;
	A.Name = TEXT("40x46mm HE");
	A.MuzzleVelocityMS = 76.f; A.MassGrams = 230.f; A.BallisticCoefficientG1 = 0.20f; A.DiameterMM = 40.f;
	return A;
}

namespace ContactWeapons
{
	namespace
	{
		struct FSlugEntry { EContactWeapon Kind; const TCHAR* Slug; const TCHAR* Legacy; const TCHAR* Name; };
		// Each gun's model: the RETROFLESHED Arsenal one (real firearms, PBR, real optics - see Docs/GUN_ASSETS.md) when it has been
		// fetched and imported, otherwise the Mega Weapon Pack mesh that shipped before it. The names stay generic because they have to
		// describe whichever of the two is on screen. Config [ContactWeaponModels] still overrides the four legacy slots.
		static const FSlugEntry kExtra[] = {
			{ EContactWeapon::ShortCarbine, TEXT("rfa-bren2"), TEXT("mwp-short-carbine"), TEXT("Short carbine") },
			{ EContactWeapon::StandardRifle, TEXT("rfa-ak74m"), TEXT("mwp-standard-rifle"), TEXT("Standard assault rifle") },
			{ EContactWeapon::LongBarrelRifle, TEXT("rfa-sg550"), TEXT("mwp-long-barrel-rifle"), TEXT("Long-barrel rifle") },
			{ EContactWeapon::BullpupRifle, TEXT("rfa-aug"), TEXT("mwp-bullpup-rifle"), TEXT("Bullpup rifle") },
			{ EContactWeapon::PistonCarbine, TEXT("rfa-akm"), TEXT("mwp-piston-carbine"), TEXT("Piston carbine") },
			{ EContactWeapon::WoodStockRifle, TEXT("rfa-m1garand"), TEXT("mwp-wood-stock-rifle"), TEXT("Wood-stock rifle") },
			{ EContactWeapon::FoldingStockRifle, TEXT("rfa-galil"), TEXT("mwp-folding-stock-rifle"), TEXT("Folding-stock rifle") },
			{ EContactWeapon::BattleRifle, TEXT("rfa-fal"), TEXT("mwp-battle-rifle"), TEXT("Battle rifle") },
			{ EContactWeapon::BullpupBattleRifle, TEXT("rfa-l85a2"), TEXT("mwp-bullpup-battle-rifle"), TEXT("Bullpup battle rifle") },
			{ EContactWeapon::SuppressedRifle, TEXT("rfa-vss"), TEXT("mwp-suppressed-rifle"), TEXT("Suppressed rifle") },
			{ EContactWeapon::MarksmanRifleAlt, TEXT("rfa-m110"), TEXT("mwp-marksman-rifle"), TEXT("Marksman rifle (alt)") },
			{ EContactWeapon::TankerCarbine, TEXT("rfa-m1carbine"), TEXT("mwp-tanker-carbine"), TEXT("Tanker carbine") },
			{ EContactWeapon::CarryHandleRifle, TEXT("rfa-hk416"), TEXT("mwp-carry-handle-rifle"), TEXT("Carry-handle rifle") },
			{ EContactWeapon::HeavyTriRailCarbine, TEXT("rfa-m249"), TEXT("mwp-heavy-tri-rail"), TEXT("Heavy tri-rail carbine") },
			{ EContactWeapon::SemiAutoMarksman, TEXT("rfa-m21"), TEXT("mwp-semi-auto-marksman"), TEXT("Semi-auto marksman") },
			{ EContactWeapon::BattleMarksman, TEXT("rfa-scarh"), TEXT("mwp-battle-marksman"), TEXT("Battle marksman") },
			{ EContactWeapon::BullpupMarksman, TEXT("rfa-tavor"), TEXT("mwp-bullpup-marksman"), TEXT("Bullpup marksman") },
			{ EContactWeapon::WoodBoltSniper, TEXT("rfa-mosin-scoped"), TEXT("mwp-wood-bolt-sniper"), TEXT("Wood bolt sniper") },
			{ EContactWeapon::ChassisBoltSniper, TEXT("rfa-m24"), TEXT("mwp-chassis-bolt-sniper"), TEXT("Chassis bolt sniper") },
			{ EContactWeapon::FoldingChassisSniper, TEXT("rfa-msr"), TEXT("mwp-folding-chassis-sniper"), TEXT("Folding chassis sniper") },
			{ EContactWeapon::HeavyBarrelSniper, TEXT("rfa-awm"), TEXT("mwp-heavy-barrel-sniper"), TEXT("Heavy-barrel sniper") },
			{ EContactWeapon::SuppressedBoltSniper, TEXT("rfa-orsis"), TEXT("mwp-suppressed-bolt-sniper"), TEXT("Suppressed bolt sniper") },
			{ EContactWeapon::AntiMaterielRifle, TEXT("rfa-m82"), TEXT("mwp-anti-materiel"), TEXT("Anti-materiel rifle") },
			{ EContactWeapon::LeverActionRifle, TEXT("rfa-winchester1873"), TEXT("mwp-lever-action"), TEXT("Lever-action rifle") },
			{ EContactWeapon::CompactPistol, TEXT("rfa-p226"), TEXT("mwp-compact-pistol"), TEXT("Compact pistol") },
			{ EContactWeapon::ServicePistolAlt, TEXT("rfa-92fs"), TEXT("mwp-service-pistol"), TEXT("Service pistol (alt)") },
			{ EContactWeapon::LongSlidePistol, TEXT("rfa-deagle"), TEXT("mwp-long-slide-pistol"), TEXT("Long-slide pistol") },
			{ EContactWeapon::SubcompactPistol, TEXT("rfa-makarov"), TEXT("mwp-subcompact-pistol"), TEXT("Subcompact pistol") },
			{ EContactWeapon::MachinePistol, TEXT("rfa-glock18"), TEXT("mwp-machine-pistol"), TEXT("Machine pistol") },
			{ EContactWeapon::TargetPistol, TEXT("rfa-cz75"), TEXT("mwp-target-pistol"), TEXT("Target pistol") },
			{ EContactWeapon::ServiceRevolver, TEXT("rfa-python"), TEXT("mwp-service-revolver"), TEXT("Service revolver") },
			{ EContactWeapon::MagnumRevolver, TEXT("rfa-model29"), TEXT("mwp-magnum-revolver"), TEXT("Magnum revolver") },
			{ EContactWeapon::SnubRevolver, TEXT("rfa-rhino"), TEXT("mwp-snub-revolver"), TEXT("Snub revolver") },
			{ EContactWeapon::SingleActionRevolver, TEXT("rfa-colt-walker"), TEXT("mwp-single-action-revolver"), TEXT("Single-action revolver") },
			{ EContactWeapon::BreakTopRevolver, TEXT("rfa-mateba"), TEXT("mwp-break-top-revolver"), TEXT("Break-top revolver") },
			{ EContactWeapon::FlarePistol, TEXT("rfa-welrod"), TEXT("mwp-flare-pistol"), TEXT("Flare pistol") },
		};
		const FSlugEntry* FindExtra(EContactWeapon Kind)
		{
			for (const FSlugEntry& E : kExtra) { if (E.Kind == Kind) { return &E; } }
			return nullptr;
		}
		/** Whether a model has been fetched and imported. Asked once per slug: this is read every time a weapon is drawn. */
		bool ModelPresent(const FString& Slug)
		{
			static TMap<FString, bool> Known;
			if (const bool* Hit = Known.Find(Slug)) { return *Hit; }
			return Known.Add(Slug, ContactAssets::HasModel(Slug));
		}
		/** The gun's own model, or the one that shipped before it when the newer pack has not been fetched (see Docs/GUN_ASSETS.md). */
		const TCHAR* Resolve(const TCHAR* Preferred, const TCHAR* Fallback)
		{
			return ModelPresent(Preferred) ? Preferred : Fallback;
		}
		bool IsSniperLike(EContactWeapon Kind)
		{
			return Kind == EContactWeapon::WoodBoltSniper || Kind == EContactWeapon::ChassisBoltSniper
				|| Kind == EContactWeapon::FoldingChassisSniper || Kind == EContactWeapon::HeavyBarrelSniper
				|| Kind == EContactWeapon::SuppressedBoltSniper || Kind == EContactWeapon::AntiMaterielRifle
				|| Kind == EContactWeapon::SemiAutoMarksman || Kind == EContactWeapon::BattleMarksman
				|| Kind == EContactWeapon::BullpupMarksman || Kind == EContactWeapon::MarksmanRifleAlt
				|| Kind == EContactWeapon::Marksman;
		}
		bool IsBattleLike(EContactWeapon Kind)
		{
			return Kind == EContactWeapon::BattleRifle || Kind == EContactWeapon::BullpupBattleRifle
				|| Kind == EContactWeapon::LeverActionRifle || Kind == EContactWeapon::WoodStockRifle;
		}
	}

	FContactWeaponSpec SpecFor(EContactWeapon Kind)
	{
		FContactWeaponSpec S;
		S.Kind = Kind;
		if (const FSlugEntry* E = FindExtra(Kind)) { S.Name = E->Name; }
		switch (Kind)
		{
		case EContactWeapon::Marksman:
		case EContactWeapon::MarksmanRifleAlt:
		case EContactWeapon::SemiAutoMarksman:
		case EContactWeapon::BattleMarksman:
		case EContactWeapon::BullpupMarksman:
			S.Name = FindExtra(Kind) ? FindExtra(Kind)->Name : TEXT("Marksman rifle 7.62");
			S.Ammo = FContactAmmo::M80_762();
			S.RoundsPerMinute = 360.f; S.MagazineSize = 20; S.ReloadSeconds = 2.3f; S.SpreadMOA = 1.2f;
			S.RecoilPitchDeg = 0.9f; S.RecoilYawDeg = 0.25f; S.MaxRangeM = 1000; S.bAutomatic = false; S.DrawSeconds = 0.7f;
			break;
		case EContactWeapon::WoodBoltSniper:
		case EContactWeapon::ChassisBoltSniper:
		case EContactWeapon::FoldingChassisSniper:
		case EContactWeapon::HeavyBarrelSniper:
		case EContactWeapon::SuppressedBoltSniper:
			S.Ammo = FContactAmmo::M80_762();
			S.RoundsPerMinute = 45.f; S.MagazineSize = 5; S.ReloadSeconds = 2.8f; S.SpreadMOA = 0.7f;
			S.RecoilPitchDeg = 1.4f; S.RecoilYawDeg = 0.2f; S.MaxRangeM = 1200; S.bAutomatic = false; S.DrawSeconds = 0.85f;
			break;
		case EContactWeapon::AntiMaterielRifle:
			S.Ammo = FContactAmmo::M80_762();
			S.RoundsPerMinute = 24.f; S.MagazineSize = 5; S.ReloadSeconds = 3.4f; S.SpreadMOA = 0.9f;
			S.RecoilPitchDeg = 2.6f; S.RecoilYawDeg = 0.35f; S.MaxRangeM = 1500; S.bAutomatic = false; S.DrawSeconds = 1.0f;
			break;
		case EContactWeapon::BattleRifle:
		case EContactWeapon::BullpupBattleRifle:
			S.Ammo = FContactAmmo::M80_762();
			S.RoundsPerMinute = 600.f; S.MagazineSize = 20; S.ReloadSeconds = 2.2f; S.SpreadMOA = 2.0f;
			S.RecoilPitchDeg = 0.75f; S.RecoilYawDeg = 0.22f; S.MaxRangeM = 900; S.bAutomatic = true; S.DrawSeconds = 0.7f;
			break;
		case EContactWeapon::LeverActionRifle:
			S.Ammo = FContactAmmo::M80_762();
			S.RoundsPerMinute = 90.f; S.MagazineSize = 8; S.ReloadSeconds = 4.0f; S.SpreadMOA = 2.5f;
			S.RecoilPitchDeg = 1.2f; S.RecoilYawDeg = 0.3f; S.MaxRangeM = 600; S.bAutomatic = false; S.DrawSeconds = 0.65f;
			break;
		case EContactWeapon::Pistol:
		case EContactWeapon::CompactPistol:
		case EContactWeapon::ServicePistolAlt:
		case EContactWeapon::LongSlidePistol:
		case EContactWeapon::SubcompactPistol:
		case EContactWeapon::TargetPistol:
		case EContactWeapon::FlarePistol:
			S.Name = FindExtra(Kind) ? FindExtra(Kind)->Name : TEXT("Pistol 9mm");
			S.Ammo = FContactAmmo::FMJ_9mm();
			S.RoundsPerMinute = 450.f; S.MagazineSize = Kind == EContactWeapon::SubcompactPistol ? 10 : Kind == EContactWeapon::CompactPistol ? 12 : 15;
			S.ReloadSeconds = 1.6f; S.SpreadMOA = 10.f;
			S.RecoilPitchDeg = 1.1f; S.RecoilYawDeg = 0.35f; S.MaxRangeM = 200; S.bAutomatic = false; S.DrawSeconds = 0.35f;
			break;
		case EContactWeapon::MachinePistol:
			S.Ammo = FContactAmmo::FMJ_9mm();
			S.RoundsPerMinute = 900.f; S.MagazineSize = 30; S.ReloadSeconds = 1.8f; S.SpreadMOA = 14.f;
			S.RecoilPitchDeg = 0.7f; S.RecoilYawDeg = 0.4f; S.MaxRangeM = 150; S.bAutomatic = true; S.DrawSeconds = 0.4f;
			break;
		case EContactWeapon::ServiceRevolver:
		case EContactWeapon::MagnumRevolver:
		case EContactWeapon::SnubRevolver:
		case EContactWeapon::SingleActionRevolver:
		case EContactWeapon::BreakTopRevolver:
			S.Ammo = FContactAmmo::FMJ_9mm();
			S.RoundsPerMinute = Kind == EContactWeapon::MagnumRevolver ? 90.f : 120.f;
			S.MagazineSize = 6; S.ReloadSeconds = 2.8f; S.SpreadMOA = Kind == EContactWeapon::SnubRevolver ? 16.f : 9.f;
			S.RecoilPitchDeg = Kind == EContactWeapon::MagnumRevolver ? 1.8f : 1.2f; S.RecoilYawDeg = 0.4f;
			S.MaxRangeM = 120; S.bAutomatic = false; S.DrawSeconds = 0.35f;
			break;
		case EContactWeapon::Shotgun:
			S.Name = TEXT("Shotgun 12 gauge");
			S.Ammo = FContactAmmo::Buck_12ga();
			S.RoundsPerMinute = 66.f; S.MagazineSize = 8; S.ReloadSeconds = 5.1f; S.ShellReloadSeconds = 0.6f; S.SpreadMOA = 20.f;
			S.RecoilPitchDeg = 2.4f; S.RecoilYawDeg = 0.5f; S.MaxRangeM = 200; S.bAutomatic = false; S.Pellets = 9; S.PelletSpreadDeg = 1.6f; S.DrawSeconds = 0.8f;
			break;
		case EContactWeapon::Rpg:
			S.Name = TEXT("RPG-7");
			S.Ammo = FContactAmmo::PG7V_85();
			S.RoundsPerMinute = 18.f; S.MagazineSize = 1; S.ReloadSeconds = 3.8f; S.SpreadMOA = 28.f;
			S.RecoilPitchDeg = 3.2f; S.RecoilYawDeg = 0.6f; S.MaxRangeM = 400; S.bAutomatic = false; S.DrawSeconds = 1.0f;
			S.BlastJoules = 5.5e6f;   // ~1.3 kg TNT
			break;
		case EContactWeapon::GrenadeLauncher:
			S.Name = TEXT("Grenade launcher 40 mm");
			S.Ammo = FContactAmmo::HE_40mm();
			S.RoundsPerMinute = 20.f; S.MagazineSize = 1; S.ReloadSeconds = 2.6f; S.SpreadMOA = 24.f;
			S.RecoilPitchDeg = 2.2f; S.RecoilYawDeg = 0.4f; S.MaxRangeM = 400; S.bAutomatic = false; S.DrawSeconds = 0.8f;
			S.BlastJoules = 0.55e6f;  // the same charge as the hand grenade (see AContactGrenade)
			S.ArmDistanceM = 14.f; S.DefaultZeroM = 100;
			break;
		default:
			// Carbine and the other 5.56 rifles keep the struct defaults (auto 5.56).
			if (FindExtra(Kind) && !IsSniperLike(Kind) && !IsBattleLike(Kind) && !IsSidearm(Kind))
			{
				S.Name = FindExtra(Kind)->Name;
			}
			break;
		}
		// Rounds in a full magazine, belt box, tube or cylinder, matching the gun each model is.
		switch (Kind)
		{
		case EContactWeapon::Carbine:             S.MagazineSize = 30; break;   // M4A1, STANAG
		case EContactWeapon::ShortCarbine:        S.MagazineSize = 30; break;   // CZ Bren 2
		case EContactWeapon::StandardRifle:       S.MagazineSize = 30; break;   // AK-74M
		case EContactWeapon::LongBarrelRifle:     S.MagazineSize = 20; break;   // SIG SG 550
		case EContactWeapon::BullpupRifle:        S.MagazineSize = 30; break;   // Steyr AUG
		case EContactWeapon::PistonCarbine:       S.MagazineSize = 30; break;   // AKM
		case EContactWeapon::WoodStockRifle:      S.MagazineSize = 8;  break;   // M1 Garand, en bloc clip
		case EContactWeapon::FoldingStockRifle:   S.MagazineSize = 35; break;   // Galil ARM
		case EContactWeapon::BattleRifle:         S.MagazineSize = 20; break;   // FN FAL
		case EContactWeapon::BullpupBattleRifle:  S.MagazineSize = 30; break;   // L85A2, STANAG
		case EContactWeapon::SuppressedRifle:     S.MagazineSize = 10; break;   // VSS Vintorez
		case EContactWeapon::Marksman:            S.MagazineSize = 20; break;
		case EContactWeapon::MarksmanRifleAlt:    S.MagazineSize = 20; break;   // M110
		case EContactWeapon::TankerCarbine:       S.MagazineSize = 15; break;   // M1 Carbine
		case EContactWeapon::CarryHandleRifle:    S.MagazineSize = 30; break;   // HK416
		case EContactWeapon::HeavyTriRailCarbine: S.MagazineSize = 100; break;  // M249 SAW, belt box
		case EContactWeapon::SemiAutoMarksman:    S.MagazineSize = 20; break;   // M21
		case EContactWeapon::BattleMarksman:      S.MagazineSize = 20; break;   // SCAR-H
		case EContactWeapon::BullpupMarksman:     S.MagazineSize = 30; break;   // Tavor
		case EContactWeapon::WoodBoltSniper:      S.MagazineSize = 5;  break;   // Mosin-Nagant
		case EContactWeapon::ChassisBoltSniper:   S.MagazineSize = 5;  break;   // M24
		case EContactWeapon::FoldingChassisSniper: S.MagazineSize = 10; break;  // Remington MSR in 7.62
		case EContactWeapon::HeavyBarrelSniper:   S.MagazineSize = 5;  break;   // Accuracy International AWM
		case EContactWeapon::SuppressedBoltSniper: S.MagazineSize = 5; break;   // ORSIS T-5000
		case EContactWeapon::AntiMaterielRifle:   S.MagazineSize = 10; break;   // Barrett M82
		case EContactWeapon::LeverActionRifle:    S.MagazineSize = 15; break;   // Winchester 1873 rifle
		case EContactWeapon::Shotgun:             S.MagazineSize = 8;  break;   // Remington 870 tactical, extended tube
		case EContactWeapon::Rpg:                 S.MagazineSize = 1;  break;   // RPG-7
		case EContactWeapon::Pistol:              S.MagazineSize = 17; break;   // Glock 17
		case EContactWeapon::CompactPistol:       S.MagazineSize = 15; break;   // SIG P226
		case EContactWeapon::ServicePistolAlt:    S.MagazineSize = 15; break;   // Beretta 92FS
		case EContactWeapon::LongSlidePistol:     S.MagazineSize = 7;  break;   // Desert Eagle .50 AE
		case EContactWeapon::SubcompactPistol:    S.MagazineSize = 8;  break;   // Makarov
		case EContactWeapon::MachinePistol:       S.MagazineSize = 33; break;   // Glock 18C, extended magazine
		case EContactWeapon::TargetPistol:        S.MagazineSize = 16; break;   // CZ 75
		case EContactWeapon::FlarePistol:         S.MagazineSize = 6;  break;   // Welrod Mk II
		case EContactWeapon::ServiceRevolver:                                  // Colt Python
		case EContactWeapon::MagnumRevolver:                                   // S&W Model 29
		case EContactWeapon::SnubRevolver:                                     // Chiappa Rhino
		case EContactWeapon::SingleActionRevolver:                             // Colt Walker
		case EContactWeapon::BreakTopRevolver:    S.MagazineSize = 6;  break;   // Mateba Unica 6
		default: break;
		}
		if (Kind == EContactWeapon::HeavyTriRailCarbine) { S.TracerEvery = 5; }   // belts are linked four ball, one tracer
		return S;
	}
	const TCHAR* ModelSlug(EContactWeapon Kind)
	{
		if (const FSlugEntry* E = FindExtra(Kind)) { return Resolve(E->Slug, E->Legacy); }
		if (Kind == EContactWeapon::GrenadeLauncher) { return TEXT("contact-gl40"); }   // built from code (ContactModels::BuildGrenadeLauncher)
		// Legacy slots: Config/DefaultGame.ini [ContactWeaponModels] Rifle= / Pistol= / Shotgun= / Rpg=
		static FString Slots[4];
		static bool bRead = false;
		if (!bRead)
		{
			bRead = true;
			static const TCHAR* Keys[4] = { TEXT("Rifle"), TEXT("Pistol"), TEXT("Shotgun"), TEXT("Rpg") };
			static const TCHAR* Defaults[4] = { TEXT("rfa-m4a1"), TEXT("rfa-glock17"), TEXT("rfa-remington870"), TEXT("rfa-rpg7") };
			static const TCHAR* Fallbacks[4] = { TEXT("ph-bolt-rifle"), TEXT("ph-service-pistol"), TEXT("ph-pump-shotgun"), TEXT("rpg-7") };
			for (int32 i = 0; i < 4; ++i)
			{
				FString V;
				if (!GConfig || !GConfig->GetString(TEXT("ContactWeaponModels"), Keys[i], V, GGameIni) || V.TrimStartAndEnd().IsEmpty()) { V = Defaults[i]; }
				const FString Want = V.TrimStartAndEnd();
				Slots[i] = ModelPresent(Want) ? Want : FString(Fallbacks[i]);
			}
		}
		switch (Kind)
		{
		case EContactWeapon::Pistol: return *Slots[1];
		case EContactWeapon::Shotgun: return *Slots[2];
		case EContactWeapon::Rpg: return *Slots[3];
		default: return *Slots[0];
		}
	}
	const TCHAR* DisplayName(EContactWeapon Kind)
	{
		if (const FSlugEntry* E = FindExtra(Kind)) { return E->Name; }
		switch (Kind)
		{
		case EContactWeapon::Marksman: return TEXT("Marksman rifle (7.62, semi-automatic)");
		case EContactWeapon::Pistol: return TEXT("Pistol (9mm)");
		case EContactWeapon::Shotgun: return TEXT("Pump shotgun (12 gauge)");
		case EContactWeapon::Rpg: return TEXT("RPG-7 (85mm)");
		case EContactWeapon::GrenadeLauncher: return TEXT("Grenade launcher (40mm)");
		default: return TEXT("Carbine (5.56)");
		}
	}
	bool IsSidearm(EContactWeapon Kind)
	{
		return Kind == EContactWeapon::Pistol
			|| Kind == EContactWeapon::CompactPistol || Kind == EContactWeapon::ServicePistolAlt
			|| Kind == EContactWeapon::LongSlidePistol || Kind == EContactWeapon::SubcompactPistol
			|| Kind == EContactWeapon::MachinePistol || Kind == EContactWeapon::TargetPistol
			|| Kind == EContactWeapon::ServiceRevolver || Kind == EContactWeapon::MagnumRevolver
			|| Kind == EContactWeapon::SnubRevolver || Kind == EContactWeapon::SingleActionRevolver
			|| Kind == EContactWeapon::BreakTopRevolver || Kind == EContactWeapon::FlarePistol;
	}
	bool IsRifleFamily(EContactWeapon Kind)
	{
		return Kind != EContactWeapon::Shotgun && Kind != EContactWeapon::Rpg && Kind != EContactWeapon::GrenadeLauncher && !IsSidearm(Kind);
	}
	bool HasBipod(EContactWeapon Kind)
	{
		switch (Kind)
		{
		case EContactWeapon::HeavyBarrelSniper: case EContactWeapon::MarksmanRifleAlt: case EContactWeapon::AntiMaterielRifle: case EContactWeapon::FoldingChassisSniper:
		case EContactWeapon::SuppressedBoltSniper: case EContactWeapon::FoldingStockRifle: case EContactWeapon::HeavyTriRailCarbine: case EContactWeapon::ChassisBoltSniper:
			return true;
		default: return false;
		}
	}
	TArray<int32> ZeroSteps(const FContactWeaponSpec& Spec)
	{
		TArray<int32> Out{ 0 };
		if (Spec.Pellets > 1) { return Out; }                    // buckshot has no sights worth setting
		if (Spec.Ammo.MuzzleVelocityMS < 150.f) { for (int32 M = 50; M <= Spec.MaxRangeM; M += 50) { Out.Add(M); } return Out; }
		for (const int32 M : { 25, 50 }) { if (M <= Spec.MaxRangeM) { Out.Add(M); } }
		for (int32 M = 100; M <= Spec.MaxRangeM; M += 100) { Out.Add(M); }
		return Out;
	}
	float ZeroElevation(const FContactWeaponSpec& Spec, int32 ZeroM)
	{
		if (ZeroM <= 0) { return 0.f; }
		// Sights are marked for a standard day. Wind and thin air still move the shot, and are the shooter's to correct.
		static TMap<int32, float> Known;
		const int32 Key = static_cast<int32>(Spec.Kind) * 10000 + ZeroM;
		if (const float* Hit = Known.Find(Key)) { return *Hit; }
		const float Highest = Spec.Ammo.MuzzleVelocityMS < 150.f ? 40.f : 6.f;
		return Known.Add(Key, ContactBallistics::ZeroElevationDeg(Spec.Ammo, FContactAtmosphere(), static_cast<float>(ZeroM), 0.f, Highest));
	}
	EContactWeapon Sanitise(int32 Kind) { return static_cast<EContactWeapon>(FMath::Clamp(Kind, 0, static_cast<int32>(EContactWeapon::Count) - 1)); }
}

namespace ContactBallistics
{
	float G1Drag(float Mach)
	{
		// Standard G1 drag function (Ingalls), sampled; Cd as tabulated for the G1 reference projectile.
		static const float M[] = { 0.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.85f, 0.9f, 0.95f, 1.0f, 1.05f, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f, 1.6f, 1.8f, 2.0f, 2.2f, 2.4f, 2.6f, 2.8f, 3.0f, 4.0f };
		static const float C[] = { 0.2629f, 0.2032f, 0.2034f, 0.2165f, 0.2546f, 0.2901f, 0.3415f, 0.4084f, 0.4805f, 0.5427f, 0.5883f, 0.6393f, 0.6589f, 0.6625f, 0.6573f, 0.6474f, 0.6210f, 0.5934f, 0.5685f, 0.5481f, 0.5325f, 0.5211f, 0.5133f, 0.4900f };
		const float X = FMath::Clamp(Mach, 0.f, 4.f);
		for (int32 i = 1; i < UE_ARRAY_COUNT(M); ++i)
		{
			if (X <= M[i])
			{
				const float T = (X - M[i - 1]) / (M[i] - M[i - 1]);
				return FMath::Lerp(C[i - 1], C[i], T);
			}
		}
		return C[UE_ARRAY_COUNT(C) - 1];
	}
	static FVector Acceleration(const FVector& Vel, const FContactAmmo& Ammo, const FContactAtmosphere& Air, float Rho, float Sound)
	{
		const FVector Rel = Vel - Air.WindMS;
		const float Speed = static_cast<float>(Rel.Size());
		const float Cd = G1Drag(Speed / Sound);
		// a = K * rho * Cd_G1(M) * v^2 / BC. K is calibrated so that a BC of 0.151 lb/in^2 (M855) loses ~100 m/s over the first 100 yards,
		// as published; the textbook constant differs by how the G1 table is normalised.
		const float K = 2.71e-4f * Rho * Cd * Speed / FMath::Max(Ammo.BallisticCoefficientG1, 0.01f);
		return -K * Rel + FVector(0.0, 0.0, -9.80665);
	}

	void Step(FContactBulletState& S, const FContactAmmo& Ammo, const FContactAtmosphere& Air, float Dt)
	{
		const float Rho = Air.AirDensity();
		const float Sound = Air.SpeedOfSound();
		const FVector A1 = Acceleration(S.VelocityMS, Ammo, Air, Rho, Sound);
		const FVector VMid = S.VelocityMS + A1 * (Dt * 0.5f);
		const FVector A2 = Acceleration(VMid, Ammo, Air, Rho, Sound);
		S.PositionM += VMid * Dt;
		S.VelocityMS += A2 * Dt;
		S.TimeS += Dt;
	}

	TArray<FTrajectoryPoint> Trajectory(const FContactAmmo& Ammo, const FContactAtmosphere& Air, float ElevationDeg, const TArray<float>& RangesM)
	{
		TArray<FTrajectoryPoint> Out;
		FContactBulletState S;
		const float El = FMath::DegreesToRadians(ElevationDeg);
		S.VelocityMS = FVector(FMath::Cos(El), 0.0, FMath::Sin(El)) * Ammo.MuzzleVelocityMS;
		const float Dt = 0.0005f;
		int32 Next = 0;
		for (int32 i = 0; i < 400000 && Next < RangesM.Num(); ++i)
		{
			const FContactBulletState Prev = S;
			Step(S, Ammo, Air, Dt);
			while (Next < RangesM.Num() && S.PositionM.X >= RangesM[Next])
			{
				const float T = static_cast<float>((RangesM[Next] - Prev.PositionM.X) / FMath::Max(S.PositionM.X - Prev.PositionM.X, 1e-6));
				const FVector P = FMath::Lerp(Prev.PositionM, S.PositionM, T);
				const FVector V = FMath::Lerp(Prev.VelocityMS, S.VelocityMS, T);
				FTrajectoryPoint Pt;
				Pt.RangeM = RangesM[Next];
				Pt.TimeS = FMath::Lerp(Prev.TimeS, S.TimeS, T);
				Pt.SpeedMS = static_cast<float>(V.Size());
				Pt.DropM = static_cast<float>(P.Z);
				Pt.DriftM = static_cast<float>(P.Y);
				Pt.EnergyJ = 0.5f * Ammo.MassKg() * Pt.SpeedMS * Pt.SpeedMS;
				Out.Add(Pt);
				++Next;
			}
			if (S.VelocityMS.X < 20.0) { break; }
		}
		return Out;
	}

	float ZeroElevationDeg(const FContactAmmo& Ammo, const FContactAtmosphere& Air, float ZeroRangeM, float SightHeightM, float MaxElevationDeg)
	{
		// Bore line starts SightHeight below the line of sight; find the elevation that crosses it at ZeroRange.
		float Lo = 0.f, Hi = MaxElevationDeg;
		for (int32 i = 0; i < 24; ++i)
		{
			const float Mid = 0.5f * (Lo + Hi);
			const TArray<FTrajectoryPoint> T = Trajectory(Ammo, Air, Mid, { ZeroRangeM });
			const float Height = T.Num() ? T[0].DropM - SightHeightM : -1000.f; // relative to the line of sight
			(Height < 0.f ? Lo : Hi) = Mid;
		}
		return 0.5f * (Lo + Hi);
	}

	float PenetrationLimitMm(EContactSurface Surface)
	{
		switch (Surface)
		{
		case EContactSurface::Snow: return 400.f;
		case EContactSurface::Soil: return 350.f;
		case EContactSurface::Grass: return 350.f;
		case EContactSurface::Mud: return 300.f;
		case EContactSurface::Sand: return 250.f;
		case EContactSurface::ShallowWater: return 300.f;
		case EContactSurface::Wood: return 220.f;
		case EContactSurface::Gravel: return 100.f;
		case EContactSurface::Asphalt: return 80.f;
		case EContactSurface::Concrete: return 60.f;
		case EContactSurface::Stone: return 40.f;
		case EContactSurface::Glass: return 25.f;
		case EContactSurface::Metal: return 6.f;
		default: return 100.f;
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Weapon
// ---------------------------------------------------------------------------------------------------------------------

UContactWeaponComponent::UContactWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	Random.Initialize(1234);
}

void UContactWeaponComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UContactWeaponComponent, RoundsInMag, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UContactWeaponComponent, Reserve, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UContactWeaponComponent, RepZeroM, COND_OwnerOnly);
	DOREPLIFETIME(UContactWeaponComponent, RepActive);
	DOREPLIFETIME(UContactWeaponComponent, RepCarried);
}

void UContactWeaponComponent::LoadSpecFor(EContactWeapon Kind)
{
	Spec = ContactWeapons::SpecFor(Kind);
}

void UContactWeaponComponent::OnRep_Active() { LoadSpecFor(GetActiveKind()); }

int32 UContactWeaponComponent::GetRoundsFor(EContactWeapon Kind) const
{
	return Kind == GetActiveKind() ? RoundsInMag : StoredMag[static_cast<int32>(Kind)];
}

int32 UContactWeaponComponent::GetReserveFor(EContactWeapon Kind) const
{
	return Kind == GetActiveKind() ? Reserve : StoredReserve[static_cast<int32>(Kind)];
}

void UContactWeaponComponent::SetReserveFor(EContactWeapon Kind, int32 Rounds)
{
	Rounds = FMath::Max(0, Rounds);
	if (Kind == GetActiveKind()) { Reserve = Rounds; }
	else { StoredReserve[static_cast<int32>(Kind)] = Rounds; }
}

void UContactWeaponComponent::SetCarried(const TArray<FKitEntry>& Entries)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	RepCarried = 0;
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i) { StoredMag[i] = 0; StoredReserve[i] = 0; StoredZero[i] = 0; }
	for (const FKitEntry& E : Entries)
	{
		const FContactWeaponSpec S = ContactWeapons::SpecFor(E.Kind);
		const int32 K = static_cast<int32>(E.Kind);
		RepCarried |= (1ull << K);
		StoredMag[K] = S.MagazineSize;
		StoredReserve[K] = FMath::Max(0, E.Magazines - 1) * S.MagazineSize;
		StoredZero[K] = S.DefaultZeroM;
	}
	if (Entries.Num() > 0)
	{
		const EContactWeapon First = Entries[0].Kind;
		RepActive = static_cast<uint8>(First);
		LoadSpecFor(First);
		RoundsInMag = StoredMag[static_cast<int32>(First)];
		Reserve = StoredReserve[static_cast<int32>(First)];
		RepZeroM = StoredZero[static_cast<int32>(First)];
	}
	ReloadEndsAt = 0.0; DrawEndsAt = 0.0; bTriggerLatched = false;
}

EContactWeapon UContactWeaponComponent::NextCarried() const
{
	const int32 N = static_cast<int32>(EContactWeapon::Count);
	const int32 Now = static_cast<int32>(GetActiveKind());
	for (int32 i = 1; i <= N; ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>((Now + i) % N);
		if (Carries(K)) { return K; }
	}
	return GetActiveKind();
}

bool UContactWeaponComponent::SelectWeapon(EContactWeapon Kind, double NowSeconds)
{
	if (!Carries(Kind) || Kind == GetActiveKind() || IsReloading(NowSeconds)) { return false; }
	if (!GetOwner()) { return false; }
	if (!GetOwner()->HasAuthority()) { ServerSelectWeapon(static_cast<uint8>(Kind)); return true; }
	const int32 From = static_cast<int32>(GetActiveKind()), To = static_cast<int32>(Kind);
	StoredMag[From] = RoundsInMag; StoredReserve[From] = Reserve;
	RepActive = static_cast<uint8>(Kind);
	LoadSpecFor(Kind);
	RoundsInMag = StoredMag[To]; Reserve = StoredReserve[To];
	RepZeroM = StoredZero[To];
	DrawEndsAt = NowSeconds + Spec.DrawSeconds;
	NextShotAt = FMath::Max(NextShotAt, DrawEndsAt);
	bTriggerLatched = false;
	return true;
}

void UContactWeaponComponent::ServerSelectWeapon_Implementation(uint8 Kind)
{
	SelectWeapon(ContactWeapons::Sanitise(Kind), GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);
}

void UContactWeaponComponent::StepZero(int32 Direction)
{
	if (Direction == 0 || !GetOwner()) { return; }
	if (!GetOwner()->HasAuthority()) { ServerStepZero(static_cast<int8>(FMath::Sign(Direction))); return; }
	const TArray<int32> Steps = ContactWeapons::ZeroSteps(Spec);
	AContactSoldier* Shooter = Cast<AContactSoldier>(GetOwner());
	if (Steps.Num() < 2) { if (Shooter) { Shooter->ClientNotice(TEXT("These sights do not adjust")); } return; }
	const int32 At = FMath::Max(0, Steps.IndexOfByKey(RepZeroM));
	RepZeroM = Steps[FMath::Clamp(At + FMath::Sign(Direction), 0, Steps.Num() - 1)];
	StoredZero[static_cast<int32>(GetActiveKind())] = RepZeroM;
	if (Shooter) { Shooter->ClientNotice(RepZeroM > 0 ? FString::Printf(TEXT("Sights set to %d m"), RepZeroM) : FString(TEXT("Sights not corrected for range"))); }
}

void UContactWeaponComponent::ServerStepZero_Implementation(int8 Direction) { StepZero(Direction); }

FContactShotResult UContactWeaponComponent::SimulateBullet(const FVector& OriginCm, const FVector& DirectionNormal, bool bApplyDamage, const AActor* IgnoreActor) const
{
	FContactShotResult Result;
	UWorld* World = GetWorld();
	if (!World)
	{
		return Result;
	}
	UE_LOG(LogContact, Display, TEXT("CONTACT bullet sim apply %d origin %s"), bApplyDamage ? 1 : 0, *OriginCm.ToCompactString());
	const FContactAmmo& Ammo = Spec.Ammo;
	FContactBulletState S;
	S.PositionM = OriginCm * 0.01;
	S.VelocityMS = DirectionNormal.GetSafeNormal() * Ammo.MuzzleVelocityMS;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactBullet), true, IgnoreActor);
	Params.bReturnPhysicalMaterial = true;
	if (const AContactSoldier* Shooter = Cast<AContactSoldier>(IgnoreActor)) { if (const AActor* Ride = Shooter->GetVehicle()) { Params.AddIgnoredActor(Ride); } }   // a door gunner shoots out of the helicopter, not into its hull
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	if (bApplyDamage)
	{
		// A vehicle's chassis is a plain box that stops short of its wheels and turret. For a shot that passes near one, the shape that is drawn can be hit as well.
		Objects.AddObjectTypesToQuery(AContactVehicle::WeaponSolidChannel);
		const FVector Line = DirectionNormal.GetSafeNormal();
		for (TActorIterator<AContactVehicle> It(World); It; ++It)
		{
			const FVector To = It->GetActorLocation() - OriginCm;
			const double Along = FVector::DotProduct(To, Line);
			if (Along > -1500.0 && (To - Line * Along).SizeSquared() < FMath::Square(1500.0 + Along * 0.03)) { It->KeepWeaponSolid(); }
		}
	}
	const AActor* LastBoard = nullptr;

	const float Dt = 0.004f;
	const float MaxRangeM = static_cast<float>(Spec.MaxRangeM);
	const bool bBurstsOnTouch = Spec.ArmDistanceM > 0.f;
	const double SpentMS = bBurstsOnTouch ? 1.0 : 30.0;   // a lobbed grenade is slow at the top of its arc and is not finished there
	FVector Start = OriginCm;
	for (int32 i = 0; i < 4000; ++i)
	{
		const FContactBulletState Prev = S;
		ContactBallistics::Step(S, Ammo, Atmosphere, Dt);
		const FVector End = S.PositionM * 100.0;
		FHitResult Hit;
		bool bHit = World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params);
		const float SpeedNow = static_cast<float>(S.VelocityMS.Size());
		if (bHit)
		{
			const float Frac = Hit.Time;
			const float SpeedAtHit = FMath::Lerp(static_cast<float>(Prev.VelocityMS.Size()), SpeedNow, Frac);
			FContactShotHit H;
			H.Actor = Hit.GetActor();
			H.Location = Hit.ImpactPoint;
			H.Normal = Hit.ImpactNormal;
			H.SpeedMS = SpeedAtHit;
			H.EnergyAtImpactJ = 0.5f * Ammo.MassKg() * SpeedAtHit * SpeedAtHit;
			const UPhysicalMaterial* PM = Hit.PhysMaterial.Get();
			H.Surface = PM ? ContactSurface::FromPhysicalSurface(PM->SurfaceType) : EContactSurface::Default;
			H.Surface = ContactSurface::Refine(Hit.GetActor(), Hit.ImpactPoint, Hit.ImpactNormal, H.Surface);
			Result.TimeOfFlightS = FMath::Lerp(Prev.TimeS, S.TimeS, Frac);

			if (AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(Hit.GetActor()))
			{
				const FVector GlassDir = S.VelocityMS.GetSafeNormal();
				if (bApplyDamage && Bldg->TryShatterComponent(Hit.GetComponent(), Hit.ImpactPoint, GlassDir, SpeedAtHit * 100.f))
				{
					H.Surface = EContactSurface::Glass;
					H.bPenetrated = true;
					Result.Hits.Add(H);
					Start = Hit.ImpactPoint + GlassDir * 3.0;
					S.PositionM = Start * 0.01;
					S.VelocityMS *= 0.92f;
					continue;
				}
			}
			if (AContactInteractiveDoor* Door = Cast<AContactInteractiveDoor>(Hit.GetActor()))
			{
				const FVector DoorDir = S.VelocityMS.GetSafeNormal();
				const bool bShotgun = (Spec.Kind == EContactWeapon::Shotgun);
				H.Surface = EContactSurface::Wood;
				if (bApplyDamage && Door->ApplyShotImpact(Hit.ImpactPoint, DoorDir, H.EnergyAtImpactJ, bShotgun))
				{
					// Door was just ripped off its hinges: let remaining momentum punch into the room.
					H.bPenetrated = true;
					Result.Hits.Add(H);
					Start = Hit.ImpactPoint + DoorDir * 6.0;
					S.PositionM = Start * 0.01;
					S.VelocityMS *= 0.72f;
					continue;
				}
			}
			if (bApplyDamage)
			{
				const FVector ShotDir = S.VelocityMS.GetSafeNormal();
				if (AContactDestructible* Wall = Cast<AContactDestructible>(Hit.GetActor()))
				{
					const int32 Lost = Wall->ApplyImpact(Hit.ImpactPoint, ShotDir, H.EnergyAtImpactJ);
					UE_LOG(LogContact, Display, TEXT("CONTACT wallhit direct %s lost %d alive %d energy %.0f"), *Wall->GetName(), Lost, Wall->GetAliveCount(), H.EnergyAtImpactJ);
				}
				else
				{
					// Interior trim, furniture and the building shell can sit in front of the plaster from inside the room.
					// Keep looking along the shot so a hit on that dressing still opens the wall behind it.
					FHitResult Behind;
					FCollisionQueryParams Probe = Params;
					if (Hit.GetActor()) { Probe.AddIgnoredActor(Hit.GetActor()); }
					const bool bBehind = World->LineTraceSingleByObjectType(Behind, Hit.ImpactPoint + ShotDir * 1.5f, Hit.ImpactPoint + ShotDir * 140.f, Objects, Probe);
					AContactDestructible* BehindWall = bBehind ? Cast<AContactDestructible>(Behind.GetActor()) : nullptr;
					if (!BehindWall)
					{
						AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(Hit.GetActor());
						float BestD = 140.f;
						for (TActorIterator<AContactDestructible> It(World); It; ++It)
						{
							AContactDestructible* Panel = *It;
							if (!Panel) { continue; }
							if (Bldg && Panel->GetOwner() != Bldg && !Bldg->OwnsWallPanel(Panel)) { continue; }
							const FVector Local = Panel->GetActorTransform().InverseTransformPosition(Hit.ImpactPoint);
							const FVector Half(Panel->Grid.X * Panel->CellCm.X * 0.5f, Panel->CellCm.Y * 0.5f + 40.f, Panel->Grid.Z * Panel->CellCm.Z);
							if (FMath::Abs(Local.X) > Half.X + 20.f || FMath::Abs(Local.Y) > Half.Y || Local.Z < -20.f || Local.Z > Half.Z + 20.f) { continue; }
							const float D = FMath::Abs(Local.Y);
							if (D < BestD) { BestD = D; BehindWall = Panel; }
						}
					}
					UE_LOG(LogContact, Display, TEXT("CONTACT wallhit other %s behind %s"), *GetNameSafe(Hit.GetActor()), BehindWall ? *BehindWall->GetName() : TEXT("none"));
					if (BehindWall)
					{
						const int32 Lost = BehindWall->ApplyImpact(Hit.ImpactPoint, ShotDir, H.EnergyAtImpactJ);
						UE_LOG(LogContact, Display, TEXT("CONTACT wallhit behind lost %d alive %d"), Lost, BehindWall->GetAliveCount());
					}
				}
			}
			if (AContactRangeTarget* Board = Cast<AContactRangeTarget>(Hit.GetActor()); Board && bApplyDamage && Board != LastBoard)
			{
				LastBoard = Board;   // once for each round, however many layers it goes through
				Board->TakeRound(Hit.ImpactPoint, S.VelocityMS.GetSafeNormal(), GetOwner());
			}
			if (AContactVehicle* Struck = Cast<AContactVehicle>(Hit.GetActor()))
			{
				if (bApplyDamage && Spec.BlastJoules <= 0.f) { Struck->TakeProjectile(Hit.ImpactPoint, H.EnergyAtImpactJ); }   // a warhead does its damage when it goes off
				H.bStopped = true;
				Result.Hits.Add(H);
				Result.EndLocation = Hit.ImpactPoint;
				break;
			}
			if (AContactTestDummy* Dummy = Cast<AContactTestDummy>(Hit.GetActor()))
			{
				// The TEST map's unarmed pedestrians have no health: a round in the head or neck knocks one down (cosmetic ragdoll, it stands up later); elsewhere it staggers first.
				if (bApplyDamage) { Dummy->ReceiveBulletHit(Hit.ImpactPoint, S.VelocityMS.GetSafeNormal(), H.EnergyAtImpactJ); }
				H.bStopped = true;
				Result.bHitPerson = true; Result.PersonEnergyJ = FMath::Max(Result.PersonEnergyJ, H.EnergyAtImpactJ);
				Result.Hits.Add(H);
				Result.EndLocation = Hit.ImpactPoint;
				break;
			}
			AContactCharacter* Victim = Cast<AContactCharacter>(Hit.GetActor());
			UContactMedicalComponent* Med = Victim ? Victim->FindComponentByClass<UContactMedicalComponent>() : nullptr;
			if (Med)
			{
				if (bApplyDamage)
				{
					Med->ApplyProjectileHit(Hit.ImpactPoint, S.VelocityMS.GetSafeNormal(), H.EnergyAtImpactJ);
				}
				H.bStopped = true; // a body absorbs the round (through-and-through wounds are not modelled)
				Result.bHitPerson = true; Result.PersonEnergyJ = FMath::Max(Result.PersonEnergyJ, H.EnergyAtImpactJ);
				Result.Hits.Add(H);
				Result.EndLocation = Hit.ImpactPoint;
				break;
			}

			if (bBurstsOnTouch)
			{
				H.bStopped = true;
				Result.Hits.Add(H);
				Result.EndLocation = Hit.ImpactPoint;
				break;
			}

			// Terrain / structure: ricochet at grazing angles off hard surfaces, otherwise penetrate up to the material's limit.
			const FVector Dir = S.VelocityMS.GetSafeNormal();
			const float Incidence = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(-FVector::DotProduct(Dir, Hit.ImpactNormal)), 0.f, 1.f)));
			const bool bHard = ContactBallistics::PenetrationLimitMm(H.Surface) < 120.f;
			if (bHard && Incidence < 12.f)
			{
				H.bRicochet = true;
				const FVector Reflect = (Dir - 2.f * FVector::DotProduct(Dir, Hit.ImpactNormal) * Hit.ImpactNormal).GetSafeNormal();
				S.PositionM = Hit.ImpactPoint * 0.01 + Hit.ImpactNormal * 0.01;
				S.VelocityMS = Reflect * SpeedAtHit * 0.55f;
				Start = Hit.ImpactPoint + Hit.ImpactNormal;
				Result.Hits.Add(H);
				continue;
			}
			// Thickness: trace back from the far side.
			const FVector Far = Hit.ImpactPoint + Dir * 100.0 * 1.0; // up to 1 m deep
			FHitResult Exit;
			float ThicknessMm = 1000.f;
			if (World->LineTraceSingleByObjectType(Exit, Far, Hit.ImpactPoint, Objects, Params) && Exit.GetComponent() == Hit.GetComponent())
			{
				ThicknessMm = static_cast<float>((Exit.ImpactPoint - Hit.ImpactPoint).Size()) * 10.f;
			}
			const float Limit = ContactBallistics::PenetrationLimitMm(H.Surface) * FMath::Pow(H.EnergyAtImpactJ / FMath::Max(Spec.Ammo.MuzzleEnergyJ(), 1.f), 0.7f);
			if (ThicknessMm < Limit)
			{
				H.bPenetrated = true;
				const float Keep = FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(ThicknessMm / FMath::Max(Limit, 1.f))));
				S.PositionM = Exit.ImpactPoint * 0.01 + Dir * 0.02;
				S.VelocityMS = Dir * SpeedAtHit * Keep;
				Start = Exit.ImpactPoint + Dir;
				Result.Hits.Add(H);
				if (S.VelocityMS.Size() < 30.0) { break; }
				continue;
			}
			H.bStopped = true;
			Result.Hits.Add(H);
			Result.EndLocation = Hit.ImpactPoint;
			break;
		}
		Start = End;
		Result.TimeOfFlightS = S.TimeS;
		Result.EndLocation = End;
		if (S.PositionM.Size() > MaxRangeM + (OriginCm * 0.01).Size() || S.VelocityMS.Size() < SpentMS)
		{
			break;
		}
	}
	Result.RangeCm = static_cast<float>((Result.EndLocation - OriginCm).Size());
	return Result;
}

bool UContactWeaponComponent::TryFire(const FVector& OriginCm, const FVector& AimDirection, double NowSeconds)
{
	if (NowSeconds < NextShotAt || IsReloading(NowSeconds) || IsDrawing(NowSeconds) || RoundsInMag <= 0)
	{
		return false;
	}
	if (const AContactSoldier* Holder = Cast<AContactSoldier>(GetOwner()))
	{
		if (!Holder->CanUseWeapon()) { return false; }   // out cold, dead, thrown about, mid-climb, or both hands on a casualty
	}
	FVector Aim = AimDirection.GetSafeNormal();
	if (const AContactSoldier* Holder = Cast<AContactSoldier>(GetOwner()))
	{
		if (Holder->IsWeaponObstructed()) { return false; }   // the barrel is up against something and points elsewhere
		Aim = Holder->TurnShotWithBarrel(Aim);
	}
	if (const float Lift = ContactWeapons::ZeroElevation(Spec, RepZeroM); Lift > 0.f)
	{
		// The sights are set for a range: the barrel points above what they are laid on, by just enough for the shot to fall back to it there.
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Aim).GetSafeNormal();
		if (!Side.IsNearlyZero()) { Aim = Aim.RotateAngleAxis(-Lift, Side); }
	}
	--RoundsInMag;
	++ShotsFired;
	NextShotAt = NowSeconds + 60.0 / FMath::Max(Spec.RoundsPerMinute, 1.f);

	// Weapon grouping: a random point inside a cone of SpreadMOA (1 MOA = 1/60 degree, diameter).
	float SpreadMult = 1.f;
	if (const AContactSoldier* Shooter = Cast<AContactSoldier>(GetOwner())) { SpreadMult = Shooter->GetSpreadMultiplier(); }
	const float ConeHalfRad = FMath::DegreesToRadians(Spec.SpreadMOA / 60.f * 0.5f * SpreadMult);
	FVector Dir = Random.VRandCone(Aim, ConeHalfRad);
	if (const AContactSoldier* Shooter = Cast<AContactSoldier>(GetOwner()))
	{
		// Panic throws the shot well off the aim, in any direction.
		const float PanicDeg = Shooter->GetPanicSpreadDeg();
		if (PanicDeg > 0.01f) { Dir = Random.VRandCone(Dir, FMath::DegreesToRadians(PanicDeg)); }
		if (AContactSoldier* Firing = const_cast<AContactSoldier*>(Shooter)) { Firing->AddPanic(0.035f); }
	}
	LastShot = SimulateBullet(OriginCm, Dir, true, GetOwner());
	// A shotgun throws a handful of pellets in a cone around that line; every one of them is a bullet of its own (the first is the one the sound and tracer follow).
	for (int32 p = 1; p < Spec.Pellets; ++p)
	{
		const FVector PelletDir = Random.VRandCone(Dir, FMath::DegreesToRadians(Spec.PelletSpreadDeg));
		const FContactShotResult Pellet = SimulateBullet(OriginCm, PelletDir, true, GetOwner());
		if (Pellet.bHitPerson) { LastShot.bHitPerson = true; LastShot.PersonEnergyJ += Pellet.PersonEnergyJ; }
	}

	FVector Muzzle = OriginCm;
	if (AContactSoldier* Soldier = Cast<AContactSoldier>(GetOwner())) { Soldier->NotifyShotFired(); Muzzle = Soldier->GetMuzzleLocation(); }
	const bool bHit = LastShot.Hits.Num() > 0;
	if (LastShot.bHitPerson) { ClientHitConfirm(LastShot.PersonEnergyJ > 1200.f); }   // the shooter's marker; a client RPC runs here directly when this machine is the shooter
	MulticastShot(Muzzle, LastShot.EndLocation, static_cast<uint8>(bHit ? LastShot.Hits.Last().Surface : EContactSurface::Default), bHit,
		static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(LastShot.TimeOfFlightS * 1000.f), 0, 65535)), Spec.TracerEvery > 0 && ShotsFired % Spec.TracerEvery == 0);

	// Anyone the round passes close to is being shot at: they panic, flinch and jump. Done on the server, which moves the body.
	if (UWorld* ShotWorld = GetWorld(); ShotWorld && GetOwner() && GetOwner()->HasAuthority())
	{
		const FVector From(Muzzle), To(LastShot.EndLocation);
		for (TActorIterator<AContactSoldier> It(ShotWorld); It; ++It)
		{
			AContactSoldier* Other = *It;
			if (!Other || Other == GetOwner() || !Other->IsPlayerControlled() || Other->IsIncapacitated()) { continue; }
			const FVector Head = Other->GetActorLocation() + FVector(0.f, 0.f, 60.f);
			const double D = FVector::Dist(Head, FMath::ClosestPointOnSegment(Head, From, To));
			if (D < 700.0)
			{
				Other->NotifyUnderFire(static_cast<float>(1.0 - D / 700.0), false);
			}
		}
	}

	// Launched grenade: it bursts on whatever it touches first, when it gets there, unless it touched it too soon to have armed.
	if (Spec.BlastJoules > 0.f && Spec.ArmDistanceM > 0.f)
	{
		if (bHit && FVector::Dist(OriginCm, LastShot.Hits.Last().Location) < Spec.ArmDistanceM * 100.f)
		{
			if (AContactSoldier* Shooter = Cast<AContactSoldier>(GetOwner())) { Shooter->ClientNotice(TEXT("Too close: the grenade did not arm")); }
		}
		else if (bHit && GetWorld())
		{
			const FContactShotHit& Struck = LastShot.Hits.Last();
			const FVector BlastAt = Struck.Location + Struck.Normal * 6.0;
			const bool bGround = Struck.Normal.Z > 0.55;
			TWeakObjectPtr<UWorld> WeakW(GetWorld());
			TWeakObjectPtr<AActor> WeakInst(GetOwner());
			const float Joules = Spec.BlastJoules;
			FTimerHandle TH;
			GetWorld()->GetTimerManager().SetTimer(TH, [WeakW, WeakInst, BlastAt, Joules, bGround]()
			{
				UWorld* WW = WeakW.Get();
				if (!WW) { return; }
				ContactExplosion::Detonate(WW, BlastAt, Joules, WeakInst.Get());
				if (bGround) { ContactExplosion::SpawnGroundBurst(WW, BlastAt, Joules); }
			}, FMath::Max(LastShot.TimeOfFlightS, 0.02f), false);
		}
	}
	// RPG: the warhead detonates where the rocket stops (or at the end of its flight).
	else if (Spec.BlastJoules > 0.f)
	{
		const FVector BlastAt = bHit ? LastShot.Hits.Last().Location : LastShot.EndLocation;
		auto IsHouseActor = [](const AActor* A) -> bool
		{
			return A && (A->IsA<AContactProcBuilding>() || A->IsA<AContactDestructible>() || (A->GetOwner() && A->GetOwner()->IsA<AContactProcBuilding>()));
		};
		const bool bHitHouseFirst = bHit && (IsHouseActor(LastShot.Hits[0].Actor.Get()) || IsHouseActor(LastShot.Hits.Last().Actor.Get()));
		// If the rocket hits a house/wall first, spare the ground beneath it (only a tiny scuff if hitting a non-house vertical surface).
		const float GroundScale = bHitHouseFirst ? 0.0f : (bHit && LastShot.Hits.Last().Normal.Z <= 0.55f ? 0.15f : 1.0f);
		const float SpeedCmS = FMath::Max(1000.f, Spec.Ammo.MuzzleVelocityMS * 100.f);
		const float FlightSec = FMath::Clamp(static_cast<float>(FVector::Dist(OriginCm, BlastAt)) / SpeedCmS, 0.0f, 6.0f);
		UWorld* W = GetWorld();
		if (W && FlightSec > 0.02f)
		{
			TWeakObjectPtr<UWorld> WeakW(W);
			TWeakObjectPtr<AActor> WeakInst(GetOwner());
			FTimerHandle TH;
			const float Joules = Spec.BlastJoules;
			W->GetTimerManager().SetTimer(TH, [WeakW, BlastAt, WeakInst, GroundScale, Joules]()
			{
				if (UWorld* WW = WeakW.Get())
				{
					ContactExplosion::Detonate(WW, BlastAt, Joules, WeakInst.Get(), GroundScale);
				}
			}, FlightSec, false);
		}
		else
		{
			ContactExplosion::Detonate(W, BlastAt, Spec.BlastJoules, GetOwner(), GroundScale);
		}
	}

	// (The recoil kick of the shooter's view is applied where the shooter is, in MulticastShot: the server's copy of a client's control
	// rotation is overwritten by the client every frame, so a kick applied here never reached the person who fired.)
	return true;
}

void UContactWeaponComponent::StartReload(double NowSeconds)
{
	if (IsReloading(NowSeconds) || Reserve <= 0 || RoundsInMag >= Spec.MagazineSize)
	{
		return;
	}
	const bool bFromEmpty = RoundsInMag <= 0;   // the bolt was locked back
	const int32 Needed = Spec.MagazineSize - RoundsInMag;
	const int32 Moved = FMath::Min(Needed, Reserve);
	// A tube magazine is filled one round at a time: the time depends on how many go in. (The rounds count as loaded from the start and the weapon
	// cannot be fired until the last one is in; a reload is not interrupted by firing.)
	const float Seconds = Spec.ShellReloadSeconds > 0.f ? 0.4f + Moved * Spec.ShellReloadSeconds : Spec.ReloadSeconds;
	ReloadEndsAt = NowSeconds + Seconds;
	Reserve -= Moved;
	RoundsInMag += Moved;
	if (AActor* Owner = GetOwner()) { MulticastReload(Owner->GetActorLocation(), Seconds, bFromEmpty); }
}

bool UContactWeaponComponent::ServerRequestFire_Validate(FVector_NetQuantizeNormal AimDirection) { return !AimDirection.ContainsNaN(); }

void UContactWeaponComponent::ServerRequestFire_Implementation(FVector_NetQuantizeNormal AimDirection)
{
	if (const AContactCharacter* C = Cast<AContactCharacter>(GetOwner()))
	{
		FVector Origin = C->GetActorLocation() + FVector(0, 0, C->GetBodyMotion().StanceLevel < 0.5f ? 55.f : 25.f);
		if (const AContactSoldier* S = Cast<AContactSoldier>(C))
		{
			// Leaning out round cover moves the eye (and so the round's start) sideways: peeking is a real exposure, not decoration.
			const FVector Right = FVector::CrossProduct(FVector::UpVector, FVector(AimDirection.X, AimDirection.Y, 0.0).GetSafeNormal());
			Origin += Right * S->GetLeanOffsetCm();
		}
		TryFire(Origin, AimDirection, GetWorld()->GetTimeSeconds());
	}
}

void UContactWeaponComponent::MulticastShot_Implementation(FVector_NetQuantize Muzzle, FVector_NetQuantize End, uint8 SurfaceId, bool bHit, uint16 FlightMs, bool bTracer)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	// Clients learn about their own shots and about rounds passing them here. The server already counted both when it fired.
	if (GetOwner() && !GetOwner()->HasAuthority())
	{
		if (AContactSoldier* Shooter = Cast<AContactSoldier>(GetOwner()); Shooter && Shooter->IsLocallyControlled())
		{
			Shooter->AddPanic(0.035f);
		}
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (AContactSoldier* Me = Cast<AContactSoldier>(PC->GetPawn()); Me && Me != GetOwner())
			{
				FVector L; FRotator R; PC->GetPlayerViewPoint(L, R);
				const double D = FVector::Dist(L, FMath::ClosestPointOnSegment(L, FVector(Muzzle), FVector(End)));
				if (D < 700.0) { Me->NotifyUnderFire(static_cast<float>(1.0 - D / 700.0), false); }
			}
		}
	}
	if (AContactSoldier* Shooter = Cast<AContactSoldier>(GetOwner()))
	{
		Shooter->NotifyShotFired();   // the rifle's kick, on every machine that draws it
		Shooter->PlayShotEffects();
		if (Shooter->IsLocallyControlled())
		{
			// Recoil lifts the muzzle and wanders a little sideways; shouldered, the stock is in the shoulder and it is tamer.
			const float Tame = FMath::Lerp(1.f, 0.7f, Shooter->GetAimAlpha()) * Shooter->GetBipodRecoilScale();
			Shooter->ApplyRecoil(Spec.RecoilPitchDeg * Tame, Random.FRandRange(-Spec.RecoilYawDeg, Spec.RecoilYawDeg) * Tame);
		}
	}
	if (const int32 Show = ContactFx::TracerMode(); Spec.BlastJoules <= 0.f && (Show >= 2 || (Show == 1 && bTracer)))
	{
		if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World)) { Fx->Tracer(FVector(Muzzle), FVector(End), FlightMs * 0.001f); }
	}
	// Recoil and the muzzle effects above do not depend on sound. With audio switched off there is no sound subsystem, and the rest only plays sounds and hit effects.
	UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World);
	if (!Audio) { return; }
	const EContactWeapon Kind = Spec.Kind;
	const TCHAR* Tag = ContactWeapons::ModelSlug(Kind);
	switch (Kind)
	{
	case EContactWeapon::Shotgun: Audio->PlayAt(ContactAudio::ESound::ShotgunShot, Muzzle, 1.f, EContactSurface::Default, true); break;
	case EContactWeapon::Rpg: Audio->PlayAt(ContactAudio::ESound::ShotgunShot, Muzzle, 1.15f, EContactSurface::Default, true, 0.75f); break;
	case EContactWeapon::GrenadeLauncher: Audio->PlayAt(ContactAudio::ESound::ShotgunShot, Muzzle, 0.7f, EContactSurface::Default, true, 0.6f); break;   // a hollow thump
	default:
		if (ContactWeapons::IsSidearm(Kind))
		{
			Audio->PlayAt(ContactAudio::ESound::PistolShot, Muzzle, 1.f, EContactSurface::Default, true, 1.f, Tag);
		}
		else
		{
			const float Pitch = (Kind == EContactWeapon::AntiMaterielRifle) ? 0.72f
				: (Kind == EContactWeapon::WoodBoltSniper || Kind == EContactWeapon::ChassisBoltSniper || Kind == EContactWeapon::HeavyBarrelSniper) ? 0.82f
				: (Kind == EContactWeapon::Marksman || Kind == EContactWeapon::MarksmanRifleAlt || Kind == EContactWeapon::SemiAutoMarksman) ? 0.88f
				: 1.f;
			Audio->PlayAt(ContactAudio::ESound::RifleShot, Muzzle, 1.f, EContactSurface::Default, true, Pitch, Tag);
		}
		break;
	}
	// The supersonic crack: heard where the bullet passes the listener, before the muzzle blast arrives (rifle rounds only: a 9mm is barely
	// supersonic and buckshot is slowed to subsonic by drag within the first tens of metres).
	if (!ContactWeapons::IsSidearm(Kind) && Kind != EContactWeapon::Shotgun && Spec.BlastJoules <= 0.f)
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		FVector L; FRotator R; PC->GetPlayerViewPoint(L, R);
		const FVector Closest = FMath::ClosestPointOnSegment(L, Muzzle, End);
		const double D = FVector::Dist(L, Closest);
		// A round that goes by your head (not your own): the edges of the picture darken, and your hands flinch.
		if (D < ContactFeedback::kNearMissCm && GetOwner() != PC->GetPawn())
		{
			ContactFeedback::AddNearMiss(static_cast<float>(D), Spec.Ammo.MuzzleEnergyJ());
			if (AContactSoldier* Me = Cast<AContactSoldier>(PC->GetPawn()))
			{
				const float Q = ContactFeedback::NearMissAmount(static_cast<float>(D), Spec.Ammo.MuzzleEnergyJ());
				Me->ApplyRecoil(0.5f * Q, Random.FRandRange(-0.4f, 0.4f) * Q);
			}
		}
		if (D < 3500.0 && FVector::Dist(L, Muzzle) > 600.0)
		{
			// The crack starts where the round passes: it waits for the bullet to fly from the muzzle to that point, then for the
			// sound to cross from there to the listener. It comes from the pass-by point, while the muzzle thump comes from the shooter.
			const double BulletSpeedCmS = FMath::Max(10000.0, static_cast<double>(Spec.Ammo.MuzzleVelocityMS) * 100.0);
			const float FlightSec = static_cast<float>(FVector::Dist(FVector(Muzzle), Closest) / BulletSpeedCmS);
			Audio->PlayAt(ContactAudio::ESound::BulletCrack, Closest, FMath::Clamp(1.f - static_cast<float>(D) / 3500.f, 0.15f, 1.f), EContactSurface::Default, true, 1.f, nullptr, FlightSec);
		}
	}
	if (bHit)
	{
		const FVector MuzzleV(Muzzle), EndV(End);
		const EContactSurface Surf = static_cast<EContactSurface>(SurfaceId);
		const float DelaySec = (Kind == EContactWeapon::Rpg)
			? FMath::Clamp(static_cast<float>(FVector::Dist(MuzzleV, EndV)) / FMath::Max(1000.f, Spec.Ammo.MuzzleVelocityMS * 100.f), 0.0f, 6.0f)
			: (Kind == EContactWeapon::GrenadeLauncher) ? FlightMs * 0.001f
			: 0.0f;
		if (DelaySec > 0.02f)
		{
			TWeakObjectPtr<UWorld> WeakW(World);
			FTimerHandle TH;
			World->GetTimerManager().SetTimer(TH, [WeakW, MuzzleV, EndV, Surf]()
			{
				UWorld* WW = WeakW.Get();
				if (!WW) { return; }
				if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(WW)) { A->PlayAt(ContactAudio::ESound::BulletImpact, EndV, 0.8f, Surf, true); }
				if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(WW)) { Fx->Impact(EndV, (MuzzleV - EndV).GetSafeNormal(), Surf, 0.7f); }
			}, DelaySec, false);
		}
		else
		{
			Audio->PlayAt(ContactAudio::ESound::BulletImpact, EndV, 0.8f, Surf, true);
			if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World)) { Fx->Impact(EndV, (MuzzleV - EndV).GetSafeNormal(), Surf, 0.7f); }
		}
	}
}

void UContactWeaponComponent::ClientHitConfirm_Implementation(bool bHeavy)
{
	if (GetWorld() && GetWorld()->GetNetMode() != NM_DedicatedServer) { ContactFeedback::PushHitMarker(bHeavy); }
}

void UContactWeaponComponent::MulticastReload_Implementation(FVector_NetQuantize Where, float Seconds, bool bFromEmpty)
{
	UWorld* World = GetWorld();
	if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World)) { if (World->GetNetMode() != NM_DedicatedServer) { Audio->PlayAt(ContactAudio::ESound::Reload, Where, 0.7f, EContactSurface::Default, true); } }
	if (AContactSoldier* Soldier = Cast<AContactSoldier>(GetOwner())) { Soldier->NotifyReloadStarted(Seconds, bFromEmpty); }   // the magazine comes out, a fresh one goes in
}

void UContactWeaponComponent::ServerRequestReload_Implementation() { StartReload(GetWorld()->GetTimeSeconds()); }

void UContactWeaponComponent::PullTrigger()
{
	const AContactCharacter* C = Cast<AContactCharacter>(GetOwner());
	if (!C) { return; }
	const FVector Aim = C->GetBaseAimRotation().Vector();
	const double Now = GetWorld()->GetTimeSeconds();
	// A semi-automatic or pump weapon fires once per pull: the trigger has to be released before the next round.
	if (!Spec.bAutomatic && bTriggerLatched) { return; }
	bTriggerLatched = true;
	if (IsDrawing(Now)) { return; }
	if (const AContactSoldier* Holder = Cast<AContactSoldier>(C); Holder && Holder->IsWeaponObstructed()) { return; }
	if (RoundsInMag <= 0 && !IsReloading(Now) && Now >= NextDryClickAt)
	{
		// Empty: the hammer falls on nothing. Heard locally; the server will not fire anyway.
		NextDryClickAt = Now + 0.45;
		if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld())) { Audio->PlayAt(ContactAudio::ESound::UIClick, C->GetActorLocation() + FVector(0, 0, 30), 0.5f, EContactSurface::Default, false, 0.7f); }
	}
	if (GetOwner()->HasAuthority())
	{
		ServerRequestFire_Implementation(Aim);
	}
	else
	{
		ServerRequestFire(Aim);
	}
}
