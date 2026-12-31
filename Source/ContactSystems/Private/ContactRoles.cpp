// CONTACT - ContactSystems: roles

#include "ContactRoles.h"
#include "ContactSoldier.h"
#include "GameFramework/PlayerState.h"

namespace
{
	FContactItem Stack(const TCHAR* Name, float KgEach, int32 Count, EContactSlot Slot)
	{
		FContactItem I;
		I.Name = FName(*FString::Printf(TEXT("%s x%d"), Name, Count));
		I.MassKg = KgEach * Count;
		I.Slot = Slot;
		return I;
	}
	FContactItem One(const TCHAR* Name, float Kg, EContactSlot Slot) { FContactItem I; I.Name = Name; I.MassKg = Kg; I.Slot = Slot; return I; }

	FContactLoadout Common(bool bPlates)
	{
		FContactLoadout L;
		if (bPlates) { L.Add(FContactItem::PlateCarrier()); }
		L.Add(FContactItem::Helmet()).Add(FContactItem::Radio()).Add(FContactItem::Boots()).Add(FContactItem::WaterLitre()).Add(FContactItem::WaterLitre());
		L.Add(Stack(TEXT("Frag grenade"), 0.4f, 2, EContactSlot::Belt));
		L.Add(One(TEXT("Smoke grenade"), 0.5f, EContactSlot::Belt));
		L.Add(One(TEXT("Flashbang"), 0.35f, EContactSlot::Pocket));
		return L;
	}

	using FKit = UContactWeaponComponent::FKitEntry;

	TArray<FContactRoleSpec> Build()
	{
		TArray<FContactRoleSpec> R;
		auto Add = [&R](EContactRole Role, const TCHAR* Id, const TCHAR* Name, const TCHAR* Summary, EContactSquadRole Seat) -> FContactRoleSpec&
		{
			FContactRoleSpec& S = R.AddDefaulted_GetRef();
			S.Role = Role; S.Id = Id; S.Name = Name; S.Summary = Summary; S.SquadSeat = Seat;
			return S;
		};
		{
			FContactRoleSpec& S = Add(EContactRole::Rifleman, TEXT("rifleman"), TEXT("Rifleman"), TEXT("Carbine and pistol. Seven magazines. The backbone of any squad."), EContactSquadRole::Rifleman);
			S.Weapons = { FKit{ EContactWeapon::StandardRifle, 7 }, FKit{ EContactWeapon::ServicePistolAlt, 3 } };
			S.Loadout = Common(true);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Magazine 5.56 x30"), 0.47f, 7, EContactSlot::Belt)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 3, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::AutoRifleman, TEXT("auto_rifleman"), TEXT("Automatic rifleman"), TEXT("Heavy tri-rail carbine with a lot of extra ammunition for sustained fire."), EContactSquadRole::AutoRifleman);
			S.Weapons = { FKit{ EContactWeapon::HeavyTriRailCarbine, 12 }, FKit{ EContactWeapon::MachinePistol, 2 } };
			S.Loadout = Common(true);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Magazine 5.56 x30"), 0.47f, 12, EContactSlot::Back)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 2, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Marksman, TEXT("marksman"), TEXT("Marksman"), TEXT("Semi-automatic 7.62 marksman rifle with its own model. Pistol as a backup."), EContactSquadRole::Marksman);
			S.Weapons = { FKit{ EContactWeapon::MarksmanRifleAlt, 7 }, FKit{ EContactWeapon::Pistol, 2 } };
			S.Loadout = Common(true);
			S.Loadout.Add(One(TEXT("Marksman rifle 7.62"), 4.6f, EContactSlot::Hands)).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Magazine 7.62 x20"), 0.62f, 7, EContactSlot::Belt)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 2, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Medic, TEXT("medic"), TEXT("Medic"), TEXT("Carbine, pistol and two medical kits. Fewer magazines, more to keep people alive."), EContactSquadRole::Medic);
			S.Weapons = { FKit{ EContactWeapon::ShortCarbine, 5 }, FKit{ EContactWeapon::CompactPistol, 2 } };
			S.Loadout = Common(true);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit()).Add(One(TEXT("Medical kit (pack)"), 0.8f, EContactSlot::Back)).Add(Stack(TEXT("Magazine 5.56 x30"), 0.47f, 5, EContactSlot::Belt)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 2, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Breacher, TEXT("breacher"), TEXT("Breacher"), TEXT("Pump shotgun (12 gauge buckshot, eight in the tube, forty more) and a pistol. Devastating close in, nothing at range."), EContactSquadRole::Rifleman);
			S.Weapons = { FKit{ EContactWeapon::Shotgun, 6 }, FKit{ EContactWeapon::LongSlidePistol, 3 } };
			S.Loadout = Common(true);
			S.Loadout.Add(One(TEXT("Pump shotgun 12 gauge"), 3.4f, EContactSlot::Hands)).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Shotshells x8"), 0.4f, 5, EContactSlot::Belt)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 3, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Crewman, TEXT("crewman"), TEXT("Vehicle crewman"), TEXT("Light: helmet but no plates, a pistol and a carbine with two magazines. Fast on foot, fragile."), EContactSquadRole::Rifleman);
			S.Weapons = { FKit{ EContactWeapon::CompactPistol, 5 }, FKit{ EContactWeapon::TankerCarbine, 2 } };
			S.Loadout = Common(false);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Magazine 5.56 x30"), 0.47f, 2, EContactSlot::Belt)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 5, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Rpg, TEXT("rpg"), TEXT("Anti-armour"), TEXT("RPG-7 with four rockets and a pistol. One shot at a time: a hit detonates. Soft against infantry at range."), EContactSquadRole::Rifleman);
			S.Weapons = { FKit{ EContactWeapon::Rpg, 4 }, FKit{ EContactWeapon::ServiceRevolver, 2 } };
			S.Loadout = Common(true);
			S.Loadout.Add(One(TEXT("RPG-7"), 6.3f, EContactSlot::Hands)).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("PG-7V rocket"), 2.2f, 4, EContactSlot::Back)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 2, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::SquadLeader, TEXT("squad_leader"), TEXT("Squad leader"), TEXT("Carbine and pistol, like a rifleman, but you lead the squad you made. Only available while you hold the leader seat of a squad."), EContactSquadRole::Leader);
			S.bNeedsSquad = true;
			S.Weapons = { FKit{ EContactWeapon::CarryHandleRifle, 7 }, FKit{ EContactWeapon::TargetPistol, 3 } };
			S.Loadout = Common(true);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Magazine 5.56 x30"), 0.47f, 7, EContactSlot::Belt)).Add(Stack(TEXT("Pistol magazine"), 0.17f, 3, EContactSlot::Pocket)).Add(One(TEXT("Pistol"), 0.85f, EContactSlot::Pocket));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Grenadier, TEXT("grenadier"), TEXT("Grenadier"), TEXT("Carbine and a single-shot 40 mm grenade launcher with ten grenades. Set its sights for the range: the round is slow and has to be lobbed."), EContactSquadRole::Rifleman);
			S.Weapons = { FKit{ EContactWeapon::ShortCarbine, 5 }, FKit{ EContactWeapon::GrenadeLauncher, 10 } };
			S.Loadout = Common(true);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit()).Add(Stack(TEXT("Magazine 5.56 x30"), 0.47f, 5, EContactSlot::Belt)).Add(One(TEXT("Grenade launcher 40 mm"), 2.3f, EContactSlot::Back)).Add(Stack(TEXT("40 mm grenade"), 0.23f, 10, EContactSlot::Belt));
		}
		{
			FContactRoleSpec& S = Add(EContactRole::Armory, TEXT("armory"), TEXT("Armory"), TEXT("Every rifle and pistol in the catalogue (plus shotgun, grenade launcher and RPG). Cycle weapons to try each model. For testing and browsing the arsenal."), EContactSquadRole::Rifleman);
			S.Loadout = Common(true);
			S.Loadout.Add(FContactItem::Rifle556()).Add(FContactItem::MedicalKit());
			for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
			{
				S.Weapons.Add(FKit{ static_cast<EContactWeapon>(i), 2 });
			}
		}
		return R;
	}
}

namespace ContactRoles
{
	const FContactRoleSpec& Get(EContactRole Role)
	{
		static const TArray<FContactRoleSpec> All = Build();
		return All[FMath::Clamp(static_cast<int32>(Role), 0, All.Num() - 1)];
	}

	EContactRole Sanitise(int32 Value) { return static_cast<EContactRole>(FMath::Clamp(Value, 0, static_cast<int32>(EContactRole::Count) - 1)); }

	EContactRole FromId(const FString& Id, EContactRole Fallback)
	{
		for (int32 i = 0; i < static_cast<int32>(EContactRole::Count); ++i)
		{
			if (Get(static_cast<EContactRole>(i)).Id.ToString().Equals(Id, ESearchCase::IgnoreCase)) { return static_cast<EContactRole>(i); }
		}
		return Fallback;
	}

	bool CanChoose(EContactRole Role, bool bHoldsLeaderSeat, FString* OutWhy)
	{
		if (Get(Role).bNeedsSquad && !bHoldsLeaderSeat)
		{
			if (OutWhy) { *OutWhy = TEXT("Squad leader is only for someone who has made a squad: create one first."); }
			return false;
		}
		return true;
	}

	bool CanChoose(EContactRole Role, const UWorld* World, const APlayerState* Player, FString* OutWhy)
	{
		bool bLeader = false;
		if (World && Player)
		{
			if (const UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(World))
			{
				if (const AContactSquadInfo* Squad = Squads->FindSquadOf(Player)) { bLeader = Squad->GetLeader() == Player; }
			}
		}
		return CanChoose(Role, bLeader, OutWhy);
	}

	EContactRole FallbackFor(EContactRole Role) { return Get(Role).bNeedsSquad ? EContactRole::Rifleman : Role; }

	void ApplyKit(AContactSoldier* Soldier, EContactRole Role)
	{
		if (!Soldier) { return; }
		Get(Role).Loadout.ApplyTo(Soldier);
		Soldier->DressBody();
	}

	void Apply(AContactSoldier* Soldier, EContactRole Role)
	{
		if (!Soldier || !Soldier->HasAuthority()) { return; }
		UE_LOG(LogTemp, Display, TEXT("CONTACT role: %s takes the %s kit"), *Soldier->GetName(), *Get(Role).Name);
		if (Soldier->Weapon) { Soldier->Weapon->SetCarried(Get(Role).Weapons); }
		Soldier->SetRole(Role);   // SetRole → ApplyKit (mass, armour, worn gear)
		Soldier->GiveGrenades(2, 1, 1);
		if (Soldier->Weapon) { Soldier->ShowWeapon(Soldier->Weapon->GetActiveKind()); }
	}
}
