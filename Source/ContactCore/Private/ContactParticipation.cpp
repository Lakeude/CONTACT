// CONTACT - ContactCore

#include "ContactParticipation.h"
#include "ContactLog.h"
#include "Engine/World.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/NetConnection.h"
#include "EngineUtils.h"
#include "AIController.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Stats/Stats.h"

namespace ContactParticipation
{
	const FName NoncombatTag(TEXT("Contact.Noncombat"));

	bool IsHumanController(const AController* Controller)
	{
		if (!Controller || Controller->IsA<AAIController>() || !Controller->IsA<APlayerController>())
		{
			return false;
		}
		const APlayerState* PS = Controller->PlayerState;
		return !(PS && PS->IsABot());
	}

	bool IsCombatant(const APawn* Pawn)
	{
		return Pawn && Pawn->Implements<UContactCombatant>();
	}

	bool OptionsRequestBots(const FString& Options, FString* OutOffendingKey)
	{
		static const TCHAR* const BotKeys[] =
		{
			TEXT("NumBots"), TEXT("Bots"), TEXT("BotCount"), TEXT("BotFill"), TEXT("FillBots"), TEXT("MinPlayers"), TEXT("AI"),
		};
		for (const TCHAR* Key : BotKeys)
		{
			if (UGameplayStatics::HasOption(Options, Key))
			{
				if (OutOffendingKey)
				{
					*OutOffendingKey = Key;
				}
				return true;
			}
		}
		return false;
	}
}

FString FContactPopulationReport::ToString() const
{
	return FString::Printf(
		TEXT("humans=%d humanControllers=%d (noPlayer=%d) combatantPawns=%d (unpossessed=%d) | violations: botStates=%d aiCombatants=%d aiOnNonNoncombat=%d"),
		HumanPlayerStates, HumanControllers, HumanControllersWithoutPlayer, CombatantPawns, UnpossessedCombatants,
		BotPlayerStates, AIControlledCombatants, AIControllersOnNonNoncombatPawns);
}

bool UContactParticipationSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UContactParticipationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UE_LOG(LogContactParticipation, Log, TEXT("Human-only participation guard active (zero AI combatants, audit every %.1fs)."), AuditIntervalSeconds);
}

TStatId UContactParticipationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UContactParticipationSubsystem, STATGROUP_Tickables);
}

UContactParticipationSubsystem* UContactParticipationSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactParticipationSubsystem>() : nullptr;
}

void UContactParticipationSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	TimeSinceAudit += DeltaTime;
	if (TimeSinceAudit >= AuditIntervalSeconds)
	{
		TimeSinceAudit = 0.f;
		const UWorld* World = GetWorld();
		const bool bClient = World && World->GetNetMode() == NM_Client;
		const FContactPopulationReport Report = Audit(World && !bClient);
		if (Report.HumanPlayerStates != LastLoggedHumans || Report.CombatantPawns != LastLoggedCombatants)
		{
			LastLoggedHumans = Report.HumanPlayerStates;
			LastLoggedCombatants = Report.CombatantPawns;
			UE_LOG(LogContactParticipation, Display, TEXT("POPULATION [%s]: %s"), bClient ? TEXT("client view") : TEXT("authoritative"), *Report.ToString());
		}
	}
}

void UContactParticipationSubsystem::NotifyRejected(const AController* Controller, const APawn* Pawn, const TCHAR* Reason)
{
	++EnforcementCount;
	UE_LOG(LogContactParticipation, Error, TEXT("PARTICIPATION VIOLATION: rejected non-human control of combatant. controller=%s pawn=%s reason=%s"),
		*GetNameSafe(Controller), *GetNameSafe(Pawn), Reason);
}

FContactPopulationReport UContactParticipationSubsystem::Audit(bool bEnforce)
{
	FContactPopulationReport Report;
	UWorld* World = GetWorld();
	if (!World)
	{
		return Report;
	}

	TArray<TWeakObjectPtr<AController>> ControllersToRemove;
	TArray<TWeakObjectPtr<APawn>> PawnsToRemove;

	// The replay recorder's spectator is a camera for the recording, not a person on the server.
	const UDemoNetDriver* Demo = World->GetDemoNetDriver();
	auto IsReplaySpectator = [Demo](const AActor* Actor)
	{
		const APlayerController* PC = Cast<APlayerController>(Actor);
		const UNetConnection* Conn = PC ? PC->GetNetConnection() : nullptr;
		return Demo && Conn && Conn->GetDriver() == Demo;
	};

	// Player states (the human count). Never padded, never estimated.
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		for (const APlayerState* PS : GameState->PlayerArray)
		{
			if (!PS)
			{
				continue;
			}
			if (IsReplaySpectator(PS->GetOwner()))
			{
				continue;
			}
			if (PS->IsABot())
			{
				++Report.BotPlayerStates;
				if (AController* Owner = Cast<AController>(PS->GetOwner()))
				{
					ControllersToRemove.AddUnique(Owner);
					if (APawn* P = Owner->GetPawn())
					{
						PawnsToRemove.AddUnique(P);
					}
				}
			}
			else if (!PS->IsInactive())
			{
				++Report.HumanPlayerStates;
			}
		}
	}

	// Controllers.
	for (FConstControllerIterator It = World->GetControllerIterator(); It; ++It)
	{
		AController* Controller = It->Get();
		if (!Controller)
		{
			continue;
		}
		if (IsReplaySpectator(Controller))
		{
			continue;
		}
		if (const APlayerController* PC = Cast<APlayerController>(Controller))
		{
			++Report.HumanControllers;
			if (!PC->Player)
			{
				++Report.HumanControllersWithoutPlayer;
			}
		}
		else if (Controller->IsA<AAIController>())
		{
			APawn* Pawn = Controller->GetPawn();
			if (Pawn && !ContactParticipation::IsCombatant(Pawn) && !Pawn->ActorHasTag(ContactParticipation::NoncombatTag))
			{
				++Report.AIControllersOnNonNoncombatPawns;
				ControllersToRemove.AddUnique(Controller);
				PawnsToRemove.AddUnique(Pawn);
			}
		}
	}

	// Combatant pawns.
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Pawn = *It;
		if (!ContactParticipation::IsCombatant(Pawn) || Pawn->IsActorBeingDestroyed())
		{
			continue;
		}
		++Report.CombatantPawns;
		AController* Controller = Pawn->GetController();
		if (!Controller)
		{
			++Report.UnpossessedCombatants;
		}
		else if (!ContactParticipation::IsHumanController(Controller))
		{
			++Report.AIControlledCombatants;
			ControllersToRemove.AddUnique(Controller);
			PawnsToRemove.AddUnique(Pawn);
		}
	}

	if (bEnforce && Report.TotalViolations() > 0)
	{
		UE_LOG(LogContactParticipation, Error, TEXT("Audit found violations: %s. Enforcing removal."), *Report.ToString());
		for (const TWeakObjectPtr<AController>& C : ControllersToRemove)
		{
			if (AController* Controller = C.Get())
			{
				NotifyRejected(Controller, Controller->GetPawn(), TEXT("audit"));
				Controller->UnPossess();
			}
		}
		for (const TWeakObjectPtr<APawn>& P : PawnsToRemove)
		{
			if (APawn* Pawn = P.Get())
			{
				Pawn->Destroy();
			}
		}
		for (const TWeakObjectPtr<AController>& C : ControllersToRemove)
		{
			if (AController* Controller = C.Get())
			{
				Controller->Destroy();
			}
		}
	}

	return Report;
}
