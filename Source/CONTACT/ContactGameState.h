// CONTACT - CoreGame

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "ContactParticipation.h"
#include "ContactGameState.generated.h"

/** A mark on the tactical map. Replicated; only teammates of the same faction see it in the M overlay. */
USTRUCT()
struct FContactMapMark
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize Location = FVector::ZeroVector;
	UPROPERTY() uint8 FactionIndex = 0;
};

/** One map option in the pre-match vote. */
USTRUCT()
struct FContactMapVoteOption
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() int32 Votes = 0;
};

/** Reports the *measured* human population. There is no setter and no estimate anywhere. */
UCLASS()
class CONTACT_API AContactGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Authenticated-connection count is a Phase 5 feature; today this is connected, non-bot player states. */
	UFUNCTION(BlueprintCallable, Category = "Contact")
	int32 GetHumanPlayerCount() const;

	FContactPopulationReport GetPopulationReport() const;

	/** Authority: drop a mark for this faction (replaces the oldest of that faction past the cap). */
	void AddMapMark(const FVector& WorldLocation, uint8 FactionIndex);
	/** Marks for one faction (teammates). */
	void GetMapMarksForFaction(uint8 FactionIndex, TArray<FContactMapMark>& Out) const;

	UPROPERTY(Replicated)
	TArray<FContactMapMark> MapMarks;

	static constexpr int32 MaxMarksPerFaction = 12;

	// ---- map vote (pre-deploy) ----
	UPROPERTY(Replicated) bool bMapVoteActive = false;
	/** True once a single map strictly exceeds 50% of human players and the short lock-in timer starts. */
	UPROPERTY(Replicated) bool bMapVoteMajority = false;
	/** World time when the vote closes (authority clock). */
	UPROPERTY(Replicated) float MapVoteEndsAt = 0.f;
	UPROPERTY(Replicated) TArray<FContactMapVoteOption> MapVoteOptions;
	UPROPERTY(Replicated) FName MapVoteWinner;
	/** True after the vote is settled and players should open the deploy screen (no further travel). */
	UPROPERTY(Replicated) bool bDeployReady = false;

	/** Authority: fill options from the playable maps and start the countdown. */
	void BeginMapVote(float DurationSeconds = 45.f);
	/** Authority: cast or change a player's vote. Returns true if this vote just reached a >50% majority lock-in. */
	bool CastMapVote(int32 PlayerKey, FName MapId);
	/** Authority: close the vote, set MapVoteWinner, clear active. Returns the winning map id. */
	FName ResolveMapVote();

private:
	TMap<int32, FName> VoterChoices;
};
