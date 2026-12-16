// CONTACT - ContactCore
// ABSOLUTE ZERO-BOT ARCHITECTURE (spec section 002).
//
// Defence in depth:
//   1. Every combatant pawn implements IContactCombatant and refuses non-human controllers in PossessedBy.
//   2. The game mode ignores/rejects any bot-population request (e.g. ?NumBots=).
//   3. UContactParticipationSubsystem audits the world every second and destroys violations, logging at Error.
//   4. FContactPopulationReport gives the *measured* population; nothing in the codebase may report any other number.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Subsystems/WorldSubsystem.h"
#include "ContactParticipation.generated.h"

class AController;
class APawn;

/** Marker interface for any pawn that takes part in combat (soldiers, and later combat vehicles). Must only ever be driven by a human. */
UINTERFACE(MinimalAPI)
class UContactCombatant : public UInterface
{
	GENERATED_BODY()
};

class CONTACTCORE_API IContactCombatant
{
	GENERATED_BODY()
public:
	virtual FString DescribeCombatant() const { return FString(); }
};

/** Measured, never-synthesised population of the world. */
struct CONTACTCORE_API FContactPopulationReport
{
	/** Player states that are not bots and not inactive. This is THE human player count. */
	int32 HumanPlayerStates = 0;
	int32 HumanControllers = 0;
	/** Human controllers with no network connection / local player (ghost candidates). Informational. */
	int32 HumanControllersWithoutPlayer = 0;
	int32 CombatantPawns = 0;
	/** Combatant pawns with no controller (e.g. disconnected player persistence). Legal, never replaced by a bot. */
	int32 UnpossessedCombatants = 0;

	// ---- Violations (all must be zero) ----
	int32 BotPlayerStates = 0;
	int32 AIControlledCombatants = 0;
	int32 AIControllersOnNonNoncombatPawns = 0;

	int32 TotalViolations() const { return BotPlayerStates + AIControlledCombatants + AIControllersOnNonNoncombatPawns; }
	bool IsClean() const { return TotalViolations() == 0; }
	FString ToString() const;
};

namespace ContactParticipation
{
	/** Tag a non-combat actor (wildlife etc.) must carry to be allowed an AI controller. Combatants are never exempt. */
	CONTACTCORE_API extern const FName NoncombatTag;

	/** True only for a controller that represents a human (PlayerController, not flagged as bot). */
	CONTACTCORE_API bool IsHumanController(const AController* Controller);

	/** True if the pawn is a combatant. */
	CONTACTCORE_API bool IsCombatant(const APawn* Pawn);

	/** Option keys that would request AI population. They are always rejected. */
	CONTACTCORE_API bool OptionsRequestBots(const FString& Options, FString* OutOffendingKey = nullptr);
}

/**
 * Audits and enforces human-only participation. Runs in every game world (dedicated server, listen server, client, PIE).
 */
UCLASS()
class CONTACTCORE_API UContactParticipationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	static UContactParticipationSubsystem* Get(const UWorld* World);

	/** Measure the world. If bEnforce, destroy every violation found. */
	FContactPopulationReport Audit(bool bEnforce);

	/** Called when a combatant refuses a non-human controller. */
	void NotifyRejected(const AController* Controller, const APawn* Pawn, const TCHAR* Reason);

	/** Total violations removed since this world started. */
	int32 GetEnforcementCount() const { return EnforcementCount; }

	/** Seconds between automatic audits. */
	float AuditIntervalSeconds = 1.0f;

private:
	float TimeSinceAudit = 0.f;
	int32 EnforcementCount = 0;
	int32 LastLoggedHumans = -1;
	int32 LastLoggedCombatants = -1;
};
