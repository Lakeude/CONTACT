// CONTACT - CoreGame

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ContactGameMode.generated.h"

/**
 * Human-only game mode. Contains no code path that creates bots, and actively rejects every request for them.
 */
UCLASS()
class CONTACT_API AContactGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AContactGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;
	/** Refuses banned names (see ContactAdmin). */
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;

	/** Reads the player's country from the travel URL (?Faction=usa) and, failing that, from their saved choice. */
	virtual FString InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId, const FString& Options, const FString& Portal = TEXT("")) override;
	/** Starts on the faction's own end of a scenery map. */
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void FinishRestartPlayer(AController* NewPlayer, const FRotator& StartRotation) override;

	/** If the level has no test range, spawn one (development convenience; real maps will not set this). */
	UPROPERTY(EditAnywhere, Category = "Contact")
	bool bAutoSpawnTestRangeIfMissing = true;

	/** Number of bot/AI-population requests that were rejected (options string or command line). */
	int32 GetRejectedBotRequestCount() const { return RejectedBotRequests; }

	/** Seconds a dead player lies there before a new soldier is started for them (contact.respawn_seconds; 0 = no respawn). */
	static float GetRespawnSeconds();
	/** The wait in this world: the ordinary one, or a few seconds on the Training Range. */
	static float GetRespawnSecondsFor(const UWorld* World);
	/** One pass of the respawn check (a timer runs it twice a second; tests call it directly). */
	void PollRespawns();
	/** Authority: shorten the remaining map-vote countdown to 1.5s once a map exceeds 50% of human players. */
	void AccelerateMapVoteForMajority();

private:
	void RejectBotRequest(const TCHAR* Source, const FString& Key);
	void EnsurePlayerStarts();
	void SpawnShowcase();
	void StartMapVoteIfNeeded();
	void ResolveMapVoteAndTravel();

	int32 RejectedBotRequests = 0;
	TMap<TWeakObjectPtr<AController>, double> DiedAt;
	/** Players being started again after a death: they may start at a forward spawn (their squad leader, a point their side holds). */
	TSet<TWeakObjectPtr<AController>> PendingForward;
	FTimerHandle RespawnTimer;
	FTimerHandle MapVoteTimer;
	bool bMapVoteRequested = false;
};
