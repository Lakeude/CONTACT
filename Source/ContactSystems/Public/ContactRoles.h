// CONTACT - ContactSystems: roles and the kit that goes with each one.
//
// A role decides which weapons you carry, how much ammunition, what you wear (mass and armour) and, in a squad, which seat you take. Anyone can pick any
// role EXCEPT squad leader: that one is only available to somebody who has made a squad and holds its leader seat (the server checks, the menu only hides it).
// The role is applied when a soldier spawns and again immediately if the player changes it while still at their own spawn.

#pragma once

#include "CoreMinimal.h"
#include "ContactBallistics.h"
#include "ContactLoadout.h"
#include "ContactSquad.h"

class AContactSoldier;
class APlayerState;

enum class EContactRole : uint8 { Rifleman, AutoRifleman, Marksman, Medic, Breacher, Crewman, Rpg, SquadLeader, Grenadier, Armory, Count };

struct CONTACTSYSTEMS_API FContactRoleSpec
{
	EContactRole Role = EContactRole::Rifleman;
	FName Id;
	FString Name;
	FString Summary;                                 // one line for the menu
	TArray<UContactWeaponComponent::FKitEntry> Weapons;   // the first one is in hand when you spawn
	FContactLoadout Loadout;                         // worn and carried gear (mass, armour)
	EContactSquadRole SquadSeat = EContactSquadRole::Rifleman;   // the seat taken in a squad (the leader seat is only ever given on creating the squad)
	bool bNeedsSquad = false;                        // only offered to the leader of a squad of their own
};

namespace ContactRoles
{
	CONTACTSYSTEMS_API const FContactRoleSpec& Get(EContactRole Role);
	CONTACTSYSTEMS_API EContactRole FromId(const FString& Id, EContactRole Fallback = EContactRole::Rifleman);
	CONTACTSYSTEMS_API EContactRole Sanitise(int32 Value);

	/** Whether this person may take this role right now: everything but squad leader is free; squad leader needs the leader seat of a squad. */
	CONTACTSYSTEMS_API bool CanChoose(EContactRole Role, bool bHoldsLeaderSeat, FString* OutWhy = nullptr);
	/** The same question asked of the world: looks the player up in the squads. */
	CONTACTSYSTEMS_API bool CanChoose(EContactRole Role, const UWorld* World, const APlayerState* Player, FString* OutWhy = nullptr);
	/** What a role falls back to when its requirement stops being met (a leader who leaves the squad). */
	CONTACTSYSTEMS_API EContactRole FallbackFor(EContactRole Role);

	/** Authority: hands the soldier this role's weapons and kit (weapons and ammunition replicate; the mass and armour are applied on every machine from the replicated role). */
	CONTACTSYSTEMS_API void Apply(AContactSoldier* Soldier, EContactRole Role);
	/** Mass and armour only: run on every machine, from the replicated role. */
	CONTACTSYSTEMS_API void ApplyKit(AContactSoldier* Soldier, EContactRole Role);
}
