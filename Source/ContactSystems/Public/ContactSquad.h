// CONTACT - ContactSystems: squads and command. Slots belong to humans only; an empty slot stays empty.
//
// There is no auto-fill, no bot substitution and no automatic succession: when the squad leader leaves, the leader slot is vacant
// until a human with authority assigns it. Squad membership is replicated via AContactSquadInfo.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Subsystems/WorldSubsystem.h"
#include "ContactSquad.generated.h"

class APlayerState;

UENUM()
enum class EContactSquadRole : uint8 { Leader, Rifleman, AutoRifleman, Marksman, Medic };

USTRUCT()
struct FContactSquadSlot
{
	GENERATED_BODY()
	UPROPERTY() EContactSquadRole Role = EContactSquadRole::Rifleman;
	/** null = vacant. Never filled by anything except a human player's state. */
	UPROPERTY() TObjectPtr<APlayerState> Player = nullptr;
};

UCLASS()
class CONTACTSYSTEMS_API AContactSquadInfo : public AInfo
{
	GENERATED_BODY()
public:
	AContactSquadInfo();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated) FName SquadName;
	UPROPERTY(Replicated) TArray<FContactSquadSlot> Slots;

	int32 GetOccupiedCount() const;
	int32 GetVacantCount() const { return Slots.Num() - GetOccupiedCount(); }
	int32 FindSlotOf(const APlayerState* Player) const;
	APlayerState* GetLeader() const;
};

UCLASS()
class CONTACTSYSTEMS_API UContactSquadSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UContactSquadSubsystem* Get(const UWorld* World);

	/** Authority only. A squad is created with all slots vacant. */
	AContactSquadInfo* CreateSquad(FName Name);

	/** Authority only. Fails (false) for non-humans, already-assigned players, or if the requested slot is taken. */
	bool Join(AContactSquadInfo* Squad, APlayerState* Player, int32 SlotIndex = INDEX_NONE);
	bool Leave(AContactSquadInfo* Squad, APlayerState* Player);
	/** Authority only. Only the current leader (or the server operator, Requester == nullptr) can hand the leader slot to a squad member. */
	bool PromoteToLeader(AContactSquadInfo* Squad, APlayerState* Requester, APlayerState* NewLeader);

	const TArray<TObjectPtr<AContactSquadInfo>>& GetSquads() const { return Squads; }
	AContactSquadInfo* FindSquadOf(const APlayerState* Player) const;

private:
	UPROPERTY() TArray<TObjectPtr<AContactSquadInfo>> Squads;
};
