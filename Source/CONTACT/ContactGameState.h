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
};
