// CONTACT - CoreGame integration tests. Real engine world, real physics/collision, real characters.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactGameMode.h"
#include "ContactGameState.h"
#include "ContactParticipation.h"
#include "ContactChestCameraComponent.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

#define ContactFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	float HalfHeight(const AContactCharacter* C) { return C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); }
	float FeetZ(const AContactCharacter* C) { return C->GetActorLocation().Z - HalfHeight(C); }

	/** Hold forward input for Frames and return the horizontal speed at the end. */
	float RunForward(FContactTestWorld& T, AContactCharacter* S, int32 Frames, const FVector& Dir = FVector::ForwardVector)
	{
		T.Tick(Frames, [&](int32) { S->AddMovementInput(Dir, 1.f); });
		return S->GetVelocity().Size2D();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Zero-AI-combatant architecture
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRejectsAIController, "Contact.Participation.AIControllerCannotPossessASoldier", ContactFlags)
bool FContactRejectsAIController::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("PARTICIPATION VIOLATION"), EAutomationExpectedErrorFlags::Contains, 0);
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* Soldier = T.SpawnSoldier(FVector::ZeroVector);
	AAIController* AI = T.World->SpawnActor<AAIController>();
	TestNotNull(TEXT("soldier spawned"), Soldier);
	TestNotNull(TEXT("AI controller spawned"), AI);
	if (!Soldier || !AI) { return false; }

	UContactParticipationSubsystem* Guard = UContactParticipationSubsystem::Get(T.World);
	TestNotNull(TEXT("participation guard exists in the world"), Guard);
	if (!Guard) { return false; }

	AI->Possess(Soldier);
	TestEqual(TEXT("the possession attempt was logged as a violation"), Guard->GetEnforcementCount(), 1);

	T.Tick(3);
	TestFalse(TEXT("the soldier driven by an AI is removed"), IsValid(Soldier));
	TestFalse(TEXT("the AI controller is removed"), IsValid(AI));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAuditEnforces, "Contact.Participation.AuditRemovesViolationsAndAllowsNoncombatWildlife", ContactFlags)
bool FContactAuditEnforces::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("PARTICIPATION VIOLATION"), EAutomationExpectedErrorFlags::Contains, 0);
	AddExpectedError(TEXT("Audit found violations"), EAutomationExpectedErrorFlags::Contains, 0);
	FContactTestWorld T;
	T.AddFloor();
	UContactParticipationSubsystem* Guard = UContactParticipationSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("guard"), Guard)) { return false; }

	// Noncombat AI (tagged wildlife) is permitted.
	ADefaultPawn* Wildlife = T.World->SpawnActor<ADefaultPawn>(FVector(500, 500, 100), FRotator::ZeroRotator);
	Wildlife->Tags.Add(ContactParticipation::NoncombatTag);
	AAIController* WildlifeAI = T.World->SpawnActor<AAIController>();
	WildlifeAI->Possess(Wildlife);
	FContactPopulationReport R = Guard->Audit(false);
	TestEqual(TEXT("tagged noncombat AI is not a violation"), R.TotalViolations(), 0);

	// The same AI on an untagged pawn is a violation.
	ADefaultPawn* Rogue = T.World->SpawnActor<ADefaultPawn>(FVector(-500, 500, 100), FRotator::ZeroRotator);
	AAIController* RogueAI = T.World->SpawnActor<AAIController>();
	RogueAI->Possess(Rogue);
	R = Guard->Audit(false);
	TestEqual(TEXT("AI on an untagged pawn is detected"), R.AIControllersOnNonNoncombatPawns, 1);

	// An AI-driven soldier is detected by the audit even if the possession-time check were bypassed.
	AContactCharacter* Soldier = T.SpawnSoldier(FVector(0, -500, 0));
	AAIController* SoldierAI = T.World->SpawnActor<AAIController>();
	SoldierAI->Possess(Soldier);
	R = Guard->Audit(false);
	TestEqual(TEXT("AI-controlled combatant detected"), R.AIControlledCombatants, 1);

	R = Guard->Audit(true);
	T.Tick(2);
	R = Guard->Audit(false);
	TestEqual(TEXT("after enforcement the world is clean"), R.TotalViolations(), 0);
	TestTrue(TEXT("the soldier and rogue pawn are gone"), !IsValid(Soldier) && !IsValid(Rogue));
	TestTrue(TEXT("wildlife survives"), IsValid(Wildlife));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPopulationAccuracy, "Contact.Participation.PopulationCountIsExactlyTheHumans", ContactFlags)
bool FContactPopulationAccuracy::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactGameState* GS = T.World->SpawnActor<AContactGameState>();
	T.World->SetGameState(GS);
	UContactParticipationSubsystem* Guard = UContactParticipationSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("guard"), Guard)) { return false; }

	FContactPopulationReport Empty = GS->GetPopulationReport();
	TestEqual(TEXT("an empty server reports exactly zero humans"), Empty.HumanPlayerStates, 0);
	TestEqual(TEXT("an empty server contains zero combatants"), Empty.CombatantPawns, 0);

	TArray<APlayerController*> Controllers;
	TArray<AContactCharacter*> Soldiers;
	const int32 N = 5;
	for (int32 i = 0; i < N; ++i)
	{
		APlayerController* PC = T.World->SpawnActor<APlayerController>();
		APlayerState* PS = T.World->SpawnActor<APlayerState>();
		PC->PlayerState = PS;
		PS->SetOwner(PC);
		AContactCharacter* S = T.SpawnSoldier(FVector(i * 300.f, 0, 0));
		PC->Possess(S);
		Controllers.Add(PC);
		Soldiers.Add(S);
	}
	T.Tick(2);

	FContactPopulationReport R = GS->GetPopulationReport();
	AddInfo(R.ToString());
	TestEqual(TEXT("5 humans -> 5 players"), GS->GetHumanPlayerCount(), N);
	TestEqual(TEXT("5 human controllers"), R.HumanControllers, N);
	TestEqual(TEXT("5 combatant pawns"), R.CombatantPawns, N);
	TestTrue(TEXT("no violations"), R.IsClean());

	// A bot player state is never counted as a human and is flagged.
	APlayerState* Bot = T.World->SpawnActor<APlayerState>();
	Bot->SetIsABot(true);
	R = GS->GetPopulationReport();
	TestEqual(TEXT("a bot player state does not raise the human count"), R.HumanPlayerStates, N);
	TestEqual(TEXT("a bot player state is flagged"), R.BotPlayerStates, 1);
	Bot->Destroy();

	// Disconnection: the human count drops and nothing is invented to replace them.
	Controllers[0]->PlayerState->Destroy();
	Controllers[0]->Destroy();
	Controllers[1]->PlayerState->Destroy();
	Controllers[1]->Destroy();
	T.Tick(2);
	R = GS->GetPopulationReport();
	AddInfo(R.ToString());
	TestEqual(TEXT("after 2 disconnects there are exactly 3 humans"), R.HumanPlayerStates, 3);
	TestEqual(TEXT("no AI took their place"), R.AIControlledCombatants + R.BotPlayerStates, 0);
	int32 AIControllers = 0;
	for (TActorIterator<AAIController> It(T.World); It; ++It) { ++AIControllers; }
	TestEqual(TEXT("zero AI controllers exist"), AIControllers, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGameModeRejectsBots, "Contact.Participation.GameModeRejectsBotRequests", ContactFlags)
bool FContactGameModeRejectsBots::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("zero-bot architecture"), EAutomationExpectedErrorFlags::Contains, 0);
	FContactTestWorld T;

	auto InitWith = [&](const TCHAR* Options) -> int32
	{
		AContactGameMode* GM = T.World->SpawnActor<AContactGameMode>();
		GM->bAutoSpawnTestRangeIfMissing = false;
		FString Err;
		GM->InitGame(TEXT("TestMap"), Options, Err);
		return GM->GetRejectedBotRequestCount();
	};
	TestEqual(TEXT("?NumBots=12 is rejected"), InitWith(TEXT("?NumBots=12")), 1);
	TestEqual(TEXT("?Bots=3 is rejected"), InitWith(TEXT("?Bots=3")), 1);
	TestEqual(TEXT("?MinPlayers=64 (bot fill) is rejected"), InitWith(TEXT("?MinPlayers=64")), 1);
	TestEqual(TEXT("ordinary options are not"), InitWith(TEXT("?MaxPlayers=64?Name=Ada")), 0);

	int32 AIControllers = 0;
	for (TActorIterator<AAIController> It(T.World); It; ++It) { ++AIControllers; }
	TestEqual(TEXT("rejecting the request created no AI"), AIControllers, 0);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Movement
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveSpeeds, "Contact.Movement.GaitSpeedsAndDirections", ContactFlags)
bool FContactMoveSpeeds::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* Walker = T.SpawnSoldier(FVector(0, -2000, 0));
	AContactCharacter* Runner = T.SpawnSoldier(FVector(0, -1000, 0));
	AContactCharacter* Sprinter = T.SpawnSoldier(FVector(0, 0, 0));
	AContactCharacter* Backpedaller = T.SpawnSoldier(FVector(8000, 1000, 0));
	T.Tick(60);

	Walker->GetContactMovement()->SetWantsRun(false);
	Sprinter->GetContactMovement()->SetWantsSprint(true);

	T.Tick(60 * 5, [&](int32)
	{
		Walker->AddMovementInput(FVector::ForwardVector, 1.f);
		Runner->AddMovementInput(FVector::ForwardVector, 1.f);
		Sprinter->AddMovementInput(FVector::ForwardVector, 1.f);
		Backpedaller->AddMovementInput(-FVector::ForwardVector, 1.f);
	});

	const float VWalk = Walker->GetVelocity().Size2D();
	const float VRun = Runner->GetVelocity().Size2D();
	const float VSprint = Sprinter->GetVelocity().Size2D();
	const float VBack = Backpedaller->GetVelocity().Size2D();
	AddInfo(FString::Printf(TEXT("measured steady speeds: walk %.1f | run %.1f | sprint %.1f | backward-run %.1f cm/s (load-scaled targets 134.8 / 279.1 / 558.3 / 181.4)"), VWalk, VRun, VSprint, VBack));

	TestTrue(TEXT("walk ~135 cm/s (1.35 m/s)"), FMath::IsNearlyEqual(VWalk, 134.8f, 134.8f * 0.06f));
	TestTrue(TEXT("run ~279 cm/s"), FMath::IsNearlyEqual(VRun, 279.1f, 279.1f * 0.06f));
	TestTrue(TEXT("sprint ~558 cm/s"), FMath::IsNearlyEqual(VSprint, 558.3f, 558.3f * 0.06f));
	TestTrue(TEXT("backward is clearly slower than forward"), VBack < VRun * 0.75f && VBack > VRun * 0.5f);
	TestTrue(TEXT("sprint flag really engaged"), Sprinter->GetContactMovement()->bSprintActive);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveMomentum, "Contact.Movement.AccelerationAndStoppingHaveMomentum", ContactFlags)
bool FContactMoveMomentum::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
	T.Tick(60);

	// Acceleration: from rest, 0.25 s in, speed is well below the target.
	T.Tick(15, [&](int32) { S->AddMovementInput(FVector::ForwardVector, 1.f); });
	const float V025 = S->GetVelocity().Size2D();
	RunForward(T, S, 60 * 5);
	const float VSteady = S->GetVelocity().Size2D();

	// Stopping.
	float StopTime = -1.f; float V01 = 0.f;
	for (int32 i = 0; i < 120; ++i)
	{
		T.Tick(1);
		const float V = S->GetVelocity().Size2D();
		if (i == 5) { V01 = V; }
		if (V < 1.f) { StopTime = (i + 1) / 60.f; break; }
	}
	AddInfo(FString::Printf(TEXT("0.25 s after starting: %.0f cm/s (steady %.0f) | 0.1 s after releasing: %.0f cm/s | stopped after %.2f s"), V025, VSteady, V01, StopTime));
	TestTrue(TEXT("speed builds gradually (not instant)"), V025 > 40.f && V025 < VSteady * 0.6f);
	TestTrue(TEXT("a running soldier does not stop instantly"), V01 > VSteady * 0.35f);
	TestTrue(TEXT("but stops in under a second"), StopTime > 0.2f && StopTime < 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveStances, "Contact.Movement.StanceTransitionsAreContinuousAndPhysical", ContactFlags)
bool FContactMoveStances::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
	T.Tick(90);
	UContactMovementComponent* Move = S->GetContactMovement();
	TestTrue(TEXT("starts standing on the ground"), FMath::IsNearlyEqual(HalfHeight(S), 88.f, 0.5f) && FMath::Abs(FeetZ(S)) < 3.5f);

	// Stand -> prone.
	Move->SetDesiredStance(EContactStance::Prone);
	float PrevHH = HalfHeight(S), MaxStep = 0.f, MaxFeetError = 0.f, Time = 0.f, TimeToProne = -1.f;
	bool bMonotonic = true;
	for (int32 i = 0; i < 60 * 8; ++i)
	{
		T.Tick(1);
		const float HH = HalfHeight(S);
		MaxStep = FMath::Max(MaxStep, FMath::Abs(HH - PrevHH));
		bMonotonic &= HH <= PrevHH + 0.01f;
		MaxFeetError = FMath::Max(MaxFeetError, FMath::Abs(FeetZ(S)));
		PrevHH = HH; Time += 1.f / 60.f;
		if (TimeToProne < 0.f && Move->StanceLevel >= 2.999f) { TimeToProne = Time; }
	}
	AddInfo(FString::Printf(TEXT("stand->prone took %.2f s; largest single-frame capsule change %.2f cm; max feet error %.2f cm; final half-height %.1f"), TimeToProne, MaxStep, MaxFeetError, HalfHeight(S)));
	TestTrue(TEXT("going prone takes a believable time (1.5-4 s), not an instant swap"), TimeToProne > 1.5f && TimeToProne < 4.f);
	TestTrue(TEXT("capsule shrinks monotonically"), bMonotonic);
	TestTrue(TEXT("no single-frame teleport in body height (< 3 cm)"), MaxStep < 3.f);
	TestTrue(TEXT("feet stay on the ground throughout"), MaxFeetError < 3.5f);
	TestTrue(TEXT("final prone capsule is low"), HalfHeight(S) < 30.f);

	// Prone -> stand.
	Move->SetDesiredStance(EContactStance::Standing);
	float TimeToStand = -1.f; Time = 0.f;
	for (int32 i = 0; i < 60 * 8; ++i)
	{
		T.Tick(1); Time += 1.f / 60.f;
		if (TimeToStand < 0.f && Move->StanceLevel <= 0.001f) { TimeToStand = Time; }
	}
	AddInfo(FString::Printf(TEXT("prone->stand took %.2f s"), TimeToStand));
	TestTrue(TEXT("getting up is slower than going down and still continuous (1.5-5 s)"), TimeToStand > 1.5f && TimeToStand < 5.f);
	TestTrue(TEXT("restored full height"), FMath::IsNearlyEqual(HalfHeight(S), 88.f, 0.5f));

	// Stance changes crawl speed.
	AContactCharacter* Crawler = T.SpawnSoldier(FVector(0, 1000, 0));
	AContactCharacter* Crouched = T.SpawnSoldier(FVector(0, 2000, 0));
	T.Tick(30);
	Crawler->GetContactMovement()->SetDesiredStance(EContactStance::Prone);
	Crouched->GetContactMovement()->SetDesiredStance(EContactStance::Crouching);
	T.Tick(60 * 5);
	T.Tick(60 * 6, [&](int32) { Crawler->AddMovementInput(FVector::ForwardVector, 1.f); Crouched->AddMovementInput(FVector::ForwardVector, 1.f); });
	const float VCrawl = Crawler->GetVelocity().Size2D(), VCrouch = Crouched->GetVelocity().Size2D();
	AddInfo(FString::Printf(TEXT("prone crawl %.1f cm/s | crouched run %.1f cm/s"), VCrawl, VCrouch));
	TestTrue(TEXT("prone is far slower than crouched, which is slower than upright running"), VCrawl > 15.f && VCrawl < 45.f && VCrouch > 120.f && VCrouch < 180.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveClearance, "Contact.Movement.CannotStandUpIntoGeometry", ContactFlags)
bool FContactMoveClearance::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
	T.Tick(60);
	UContactMovementComponent* Move = S->GetContactMovement();
	Move->SetDesiredStance(EContactStance::Prone);
	T.Tick(60 * 5);

	// A table whose underside is 60 cm above the ground, directly over the prone soldier.
	AActor* Table = T.AddBox(FVector(0, 0, 70), FVector(400, 400, 20));
	Move->SetDesiredStance(EContactStance::Standing);
	T.Tick(60 * 6);
	const float TopZ = FeetZ(S) + 2.f * HalfHeight(S);
	AddInfo(FString::Printf(TEXT("under a 60 cm table: stance level %.2f, capsule top %.1f cm"), Move->StanceLevel, TopZ));
	TestTrue(TEXT("soldier stays low under the table"), Move->StanceLevel > 2.8f);
	TestTrue(TEXT("capsule never penetrates the table (top <= 60.5 cm)"), TopZ <= 60.5f);

	Table->Destroy();
	T.Tick(60 * 8);
	TestTrue(TEXT("once the obstruction is gone the soldier stands up"), Move->StanceLevel < 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveSurfaces, "Contact.Movement.SurfacesChangeSpeedAndSteps", ContactFlags)
bool FContactMoveSurfaces::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor(EContactSurface::Concrete);
	// Pads: thin slabs on the floor with different physical materials.
	const struct { EContactSurface S; float Y; } Lanes[] =
	{
		{ EContactSurface::Concrete, 0.f }, { EContactSurface::Mud, 2000.f }, { EContactSurface::Snow, 4000.f }, { EContactSurface::Sand, 6000.f }, { EContactSurface::Gravel, 8000.f },
	};
	TArray<AContactCharacter*> Soldiers;
	for (const auto& L : Lanes)
	{
		if (L.S != EContactSurface::Concrete)
		{
			T.AddBox(FVector(2400, L.Y, 2), FVector(5200, 1000, 4), FRotator::ZeroRotator, L.S);
		}
		Soldiers.Add(T.SpawnSoldier(FVector(0, L.Y, L.S == EContactSurface::Concrete ? 0.f : 4.f)));
	}
	T.Tick(60);
	T.Tick(60 * 7, [&](int32) { for (AContactCharacter* S : Soldiers) { S->AddMovementInput(FVector::ForwardVector, 1.f); } });

	const float Concrete = Soldiers[0]->GetVelocity().Size2D();
	for (int32 i = 0; i < Soldiers.Num(); ++i)
	{
		const EContactSurface Expected = Lanes[i].S;
		TestTrue(FString::Printf(TEXT("lane %d detected as %s"), i, ContactSurface::ToString(Expected)), Soldiers[i]->GetContactMovement()->CurrentSurface == Expected);
		const float V = Soldiers[i]->GetVelocity().Size2D();
		const float Expect = ContactSurface::GetProfile(Expected).SpeedScale;
		AddInfo(FString::Printf(TEXT("%s: %.1f cm/s (%.2f of concrete, profile %.2f)"), ContactSurface::ToString(Expected), V, V / Concrete, Expect));
		TestTrue(FString::Printf(TEXT("%s speed follows its surface profile"), ContactSurface::ToString(Expected)), FMath::IsNearlyEqual(V / Concrete, Expect, 0.05f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveTerrain, "Contact.Movement.SlopesAndStairs", ContactFlags)
bool FContactMoveTerrain::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();

	// 20 degree ramp starting at x = 500 (low edge touches the ground).
	{
		const float A = FMath::DegreesToRadians(20.f), L = 4000.f, Th = 40.f;
		const FVector Start(500, 0, 0);
		const FVector Center = Start + FVector(0.5f * L * FMath::Cos(A) + 0.5f * Th * FMath::Sin(A), 0.f, 0.5f * L * FMath::Sin(A) - 0.5f * Th * FMath::Cos(A));
		T.AddBox(Center, FVector(L, 800, Th), FRotator(20.f, 0, 0), EContactSurface::Soil);
	}
	// Stairs: 8 steps, 15 cm rise, 30 cm run, then a landing.
	for (int32 i = 0; i < 8; ++i)
	{
		const float Rise = 15.f * (i + 1);
		T.AddBox(FVector(500.f + 15.f + i * 30.f, 3000.f, Rise * 0.5f), FVector(30, 300, Rise));
	}
	T.AddBox(FVector(500.f + 8 * 30.f + 400.f, 3000.f, 60.f), FVector(800, 300, 120));

	AContactCharacter* Flat = T.SpawnSoldier(FVector(-6000, -3000, 0));
	AContactCharacter* Climber = T.SpawnSoldier(FVector(0, 0, 0));
	AContactCharacter* Stair = T.SpawnSoldier(FVector(300, 3000, 0));
	T.Tick(60);

	float FlatSpeed = 0.f, SlopeSpeed = 0.f, MaxSlopeFeetZ = 0.f, MaxStairFeetZ = 0.f;
	T.Tick(60 * 10, [&](int32)
	{
		MaxStairFeetZ = FMath::Max(MaxStairFeetZ, FeetZ(Stair));
		Flat->AddMovementInput(FVector::ForwardVector, 1.f);
		Climber->AddMovementInput(FVector::ForwardVector, 1.f);
		Stair->AddMovementInput(FVector::ForwardVector, 1.f);
		if (FeetZ(Climber) > 150.f) { SlopeSpeed = Climber->GetVelocity().Size2D(); }
		MaxSlopeFeetZ = FMath::Max(MaxSlopeFeetZ, FeetZ(Climber));
	});
	FlatSpeed = Flat->GetVelocity().Size2D();
	const float Grade = Climber->GetContactMovement()->GradePercent;
	AddInfo(FString::Printf(TEXT("flat %.1f cm/s | on a 20 deg slope %.1f cm/s (grade seen %.1f%%), reached height %.0f cm | stairs: highest feet %.1f cm"), FlatSpeed, SlopeSpeed, Grade, MaxSlopeFeetZ, MaxStairFeetZ));
	TestTrue(TEXT("climbed the ramp"), MaxSlopeFeetZ > 300.f);
	TestTrue(TEXT("climbing a 20 degree slope is slower than flat running"), SlopeSpeed > 0.f && SlopeSpeed < FlatSpeed * 0.8f && SlopeSpeed > FlatSpeed * 0.4f);
	TestTrue(TEXT("the grade along the direction of travel is measured (about 36%)"), Grade > 25.f && Grade < 45.f);
	TestTrue(TEXT("walked up 8 stairs of 15 cm onto the 120 cm landing"), MaxStairFeetZ > 117.f && MaxStairFeetZ < 126.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMoveSprintExhaustion, "Contact.Movement.SprintExhaustsAndIsRefused", ContactFlags)
bool FContactMoveSprintExhaustion::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
	T.Tick(60);
	UContactMovementComponent* Move = S->GetContactMovement();
	Move->SetWantsSprint(true);

	float TimeSprinting = 0.f; float LockoutTime = -1.f; float EndSpeed = 0.f;
	for (int32 i = 0; i < 60 * 60; ++i)
	{
		T.Tick(1, [&](int32) { S->AddMovementInput(FVector::ForwardVector, 1.f); });
		if (Move->bSprintActive) { TimeSprinting += 1.f / 60.f; }
		else if (LockoutTime < 0.f && TimeSprinting > 5.f) { LockoutTime = i / 60.f; }
		if (i > 60 * 40) { EndSpeed = S->GetVelocity().Size2D(); break; }
	}
	AddInfo(FString::Printf(TEXT("sprinted for %.1f s before lockout at t=%.1f s; speed afterwards %.0f cm/s; W' remaining %.0f%%, fatigue %.2f"),
		TimeSprinting, LockoutTime, EndSpeed, S->GetPhysiology().GetWPrimeFraction() * 100.f, S->GetPhysiology().GetFatigue()));
	TestTrue(TEXT("sprint lasts a physically plausible 15-40 s"), TimeSprinting > 15.f && TimeSprinting < 40.f);
	TestTrue(TEXT("sprint is refused once reserves are exhausted"), LockoutTime > 0.f);
	TestTrue(TEXT("the soldier is left running slower than a fresh sprint"), EndSpeed < 400.f);
	TestTrue(TEXT("and visibly out of breath"), S->GetPhysiology().GetBreathRateHz() > 0.5f);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Camera in the world
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactChestCameraInWorld, "Contact.Camera.ChestCameraFollowsTheBody", ContactFlags)
bool FContactChestCameraInWorld::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector(1000, 0, 0), FRotator(0, 90, 0));
	T.Tick(120);
	const FVector Cam = S->ChestCamera->GetComponentLocation();
	const FVector Feet = S->GetActorLocation() - FVector(0, 0, HalfHeight(S));
	const float Height = Cam.Z - Feet.Z;
	const FVector Fwd = S->ChestCamera->GetForwardVector();
	AddInfo(FString::Printf(TEXT("standing: camera %.1f cm above feet, %.1f cm forward of the capsule axis, looking %.2f %.2f %.2f"), Height, (Cam - Feet).Size2D(), Fwd.X, Fwd.Y, Fwd.Z));
	TestTrue(TEXT("standing: lens at chest height"), Height > 120.f && Height < 145.f);
	TestTrue(TEXT("the lens faces the way the body faces (+Y after a 90 degree yaw)"), Fwd.Y > 0.9f);
	TestTrue(TEXT("the chest camera is the active camera of the character"), S->ChestCamera->IsActive());

	UContactMovementComponent* Move = S->GetContactMovement();
	Move->SetDesiredStance(EContactStance::Prone);
	T.Tick(60 * 5);
	const float ProneHeight = S->ChestCamera->GetComponentLocation().Z - FeetZ(S);
	const float PronePitch = S->ChestCamera->GetComponentRotation().Pitch;
	AddInfo(FString::Printf(TEXT("prone: camera %.1f cm above feet, pitch %.1f deg"), ProneHeight, PronePitch));
	TestTrue(TEXT("prone: lens near the ground"), ProneHeight > 15.f && ProneHeight < 50.f);
	TestTrue(TEXT("prone: lens tilted toward the ground"), PronePitch < -8.f);

	// Walking makes the camera move; standing still does not (beyond breathing).
	Move->SetDesiredStance(EContactStance::Standing);
	T.Tick(60 * 6);
	TArray<float> Zs;
	T.Tick(60 * 4, [&](int32) { S->AddMovementInput(S->GetActorForwardVector(), 1.f); });
	T.Tick(60 * 3, [&](int32) { S->AddMovementInput(S->GetActorForwardVector(), 1.f); Zs.Add(S->ChestCamera->GetComponentLocation().Z - FeetZ(S)); });
	float MinZ = 1e9f, MaxZ = -1e9f;
	for (float Z : Zs) { MinZ = FMath::Min(MinZ, Z); MaxZ = FMath::Max(MaxZ, Z); }
	AddInfo(FString::Printf(TEXT("running: camera height varies %.1f cm peak-to-peak"), MaxZ - MinZ));
	TestTrue(TEXT("running: the chest camera bobs with the stride (3-14 cm)"), (MaxZ - MinZ) > 3.f && (MaxZ - MinZ) < 14.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactNetFlagsRoundTrip, "Contact.Movement.PredictionFlagsRoundTrip", ContactFlags)
bool FContactNetFlagsRoundTrip::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
	UContactMovementComponent* Move = S->GetContactMovement();
	int32 Checked = 0;
	for (int32 Stance = 0; Stance < 4; ++Stance)
	{
		for (int32 Mask = 0; Mask < 4; ++Mask)
		{
			FSavedMove_Contact Saved;
			Saved.bSavedWantsSprint = (Mask & 1) ? 1 : 0;
			Saved.bSavedWantsRun = (Mask & 2) ? 1 : 0;
			Saved.SavedDesiredStance = static_cast<uint8>(Stance);
			const uint8 Flags = Saved.GetCompressedFlags();

			Move->bWantsSprint = !Saved.bSavedWantsSprint;
			Move->bWantsRun = !Saved.bSavedWantsRun;
			Move->DesiredStance = static_cast<EContactStance>((Stance + 1) % 4);
			Move->UpdateFromCompressedFlags(Flags);
			const bool bOk = (Move->bWantsSprint == (Saved.bSavedWantsSprint != 0)) && (Move->bWantsRun == (Saved.bSavedWantsRun != 0)) && (static_cast<int32>(Move->DesiredStance) == Stance);
			TestTrue(FString::Printf(TEXT("stance %d mask %d survives compression"), Stance, Mask), bOk);
			++Checked;
		}
	}
	TestEqual(TEXT("all 16 state combinations covered"), Checked, 16);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
