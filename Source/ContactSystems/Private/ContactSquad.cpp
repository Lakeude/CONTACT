// CONTACT - ContactSystems: squads

#include "ContactSquad.h"
#include "ContactLog.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AContactSquadInfo::AContactSquadInfo()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	// A standard squad: one leader and seven positions. All start vacant.
	const EContactSquadRole Layout[] = { EContactSquadRole::Leader, EContactSquadRole::Rifleman, EContactSquadRole::Medic, EContactSquadRole::Rifleman,
		EContactSquadRole::AutoRifleman, EContactSquadRole::Marksman, EContactSquadRole::Rifleman, EContactSquadRole::Rifleman };
	for (EContactSquadRole R : Layout)
	{
		FContactSquadSlot S;
		S.Role = R;
		Slots.Add(S);
	}
}

void AContactSquadInfo::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactSquadInfo, SquadName);
	DOREPLIFETIME(AContactSquadInfo, Slots);
}

int32 AContactSquadInfo::GetOccupiedCount() const
{
	int32 N = 0;
	for (const FContactSquadSlot& S : Slots) { if (S.Player) { ++N; } }
	return N;
}

int32 AContactSquadInfo::FindSlotOf(const APlayerState* Player) const
{
	for (int32 i = 0; i < Slots.Num(); ++i) { if (Player && Slots[i].Player == Player) { return i; } }
	return INDEX_NONE;
}

APlayerState* AContactSquadInfo::GetLeader() const
{
	for (const FContactSquadSlot& S : Slots) { if (S.Role == EContactSquadRole::Leader) { return S.Player; } }
	return nullptr;
}

UContactSquadSubsystem* UContactSquadSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactSquadSubsystem>() : nullptr;
}

AContactSquadInfo* UContactSquadSubsystem::CreateSquad(FName Name)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return nullptr;
	}
	AContactSquadInfo* Squad = World->SpawnActor<AContactSquadInfo>();
	if (Squad)
	{
		Squad->SquadName = Name;
		Squads.Add(Squad);
	}
	return Squad;
}

AContactSquadInfo* UContactSquadSubsystem::FindSquadOf(const APlayerState* Player) const
{
	for (AContactSquadInfo* S : Squads) { if (S && S->FindSlotOf(Player) != INDEX_NONE) { return S; } }
	return nullptr;
}

bool UContactSquadSubsystem::Join(AContactSquadInfo* Squad, APlayerState* Player, int32 SlotIndex)
{
	if (!Squad || !Player || Player->IsABot() || Player->IsInactive() || FindSquadOf(Player))
	{
		return false;
	}
	if (SlotIndex == INDEX_NONE)
	{
		// First vacant non-leader slot: the leader seat is only ever given deliberately.
		for (int32 i = 0; i < Squad->Slots.Num(); ++i)
		{
			if (!Squad->Slots[i].Player && Squad->Slots[i].Role != EContactSquadRole::Leader) { SlotIndex = i; break; }
		}
	}
	if (!Squad->Slots.IsValidIndex(SlotIndex) || Squad->Slots[SlotIndex].Player)
	{
		return false;
	}
	Squad->Slots[SlotIndex].Player = Player;
	return true;
}

bool UContactSquadSubsystem::Leave(AContactSquadInfo* Squad, APlayerState* Player)
{
	const int32 Slot = Squad ? Squad->FindSlotOf(Player) : INDEX_NONE;
	if (Slot == INDEX_NONE)
	{
		return false;
	}
	Squad->Slots[Slot].Player = nullptr; // the seat stays empty; nobody inherits it
	return true;
}

bool UContactSquadSubsystem::PromoteToLeader(AContactSquadInfo* Squad, APlayerState* Requester, APlayerState* NewLeader)
{
	if (!Squad || !NewLeader || NewLeader->IsABot())
	{
		return false;
	}
	if (Requester && Squad->GetLeader() != Requester)
	{
		return false; // only the leader (or the operator) may hand over command
	}
	const int32 From = Squad->FindSlotOf(NewLeader);
	int32 LeaderSlot = INDEX_NONE;
	for (int32 i = 0; i < Squad->Slots.Num(); ++i) { if (Squad->Slots[i].Role == EContactSquadRole::Leader) { LeaderSlot = i; break; } }
	if (From == INDEX_NONE || LeaderSlot == INDEX_NONE)
	{
		return false;
	}
	APlayerState* OldLeader = Squad->Slots[LeaderSlot].Player;
	Squad->Slots[LeaderSlot].Player = NewLeader;
	Squad->Slots[From].Player = (From == LeaderSlot) ? NewLeader : OldLeader; // swap: the old leader takes the new leader's old seat (or it is vacated if there was none)
	return true;
}
