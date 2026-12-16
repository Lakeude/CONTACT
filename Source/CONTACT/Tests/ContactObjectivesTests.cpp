// CONTACT - tests: objectives on the massive maps (capture points, tickets, respawn waves, forward spawn). Human players only: a soldier no player is
// controlling holds nothing. How the sign and the top bar LOOK is judged from screenshots (Docs/STATUS.md).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactObjectives.h"
#include "ContactSoldier.h"
#include "ContactFactions.h"
#include "ContactSquad.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

#define ContactObjFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	int32 FactionOfSide(int32 Side)
	{
		for (int32 i = 0; i < ContactFactions::Count(); ++i) { if (ContactFactions::Get(i).Side == Side) { return i; } }
		return 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCaptureStepTest, "Contact.Objectives.CaptureIsSlowContestedWhenBothAreThereAndLosesTheOwnerFirst", ContactObjFlags)
bool FContactCaptureStepTest::RunTest(const FString& Parameters)
{
	using namespace ContactObjectives;
	// One soldier alone: the full swing takes CaptureSeconds, and only at the end is the point theirs.
	float Control = 0.f; int32 Owner = -1; bool bCaptured = false; float T = 0.f;
	while (T < CaptureSeconds * 0.5f) { const FCaptureStep S = Step(Control, Owner, 1, 0, 0.1f); Control = S.Control; Owner = S.Owner; T += 0.1f; }
	TestEqual(TEXT("half way, nobody owns it yet"), Owner, -1);
	TestTrue(TEXT("and the control is about half"), FMath::IsNearlyEqual(Control, -0.5f, 0.05f));
	while (T < CaptureSeconds + 1.f) { const FCaptureStep S = Step(Control, Owner, 1, 0, 0.1f); Control = S.Control; Owner = S.Owner; bCaptured |= S.bCaptured; T += 0.1f; }
	TestEqual(TEXT("after the full time side 0 owns it"), Owner, 0);
	TestTrue(TEXT("the step that did it says so"), bCaptured);
	TestEqual(TEXT("control stops at the end"), Control, -1.f);

	// Both sides on it: nothing moves.
	const FCaptureStep Contest = Step(-0.3f, -1, 2, 3, 5.f);
	TestTrue(TEXT("contested is flagged"), Contest.bContested);
	TestEqual(TEXT("and the control does not move"), Contest.Control, -0.3f);
	// Nobody there: nothing moves either (an owned point stays owned).
	const FCaptureStep Empty = Step(-1.f, 0, 0, 0, 10.f);
	TestEqual(TEXT("an empty point keeps its owner"), Empty.Owner, 0);

	// The other side pushing against an owned point takes the ownership away at the middle, and gains it only at their full control.
	float C2 = -1.f; int32 O2 = 0; bool bLost = false; float Taken = 0.f;
	for (float t = 0.f; t < CaptureSeconds * 1.2f; t += 0.1f) { const FCaptureStep S = Step(C2, O2, 0, 1, 0.1f); C2 = S.Control; O2 = S.Owner; if (O2 == -1) { bLost = true; } Taken = t; }
	TestTrue(TEXT("pushed past the middle the owner loses it"), bLost && O2 == -1);
	TestTrue(TEXT("before the other side has it"), C2 < 1.f);

	// More soldiers are faster, up to four.
	const float One = Step(0.f, -1, 1, 0, 1.f).Control, Four = Step(0.f, -1, 4, 0, 1.f).Control, Nine = Step(0.f, -1, 9, 0, 1.f).Control;
	TestTrue(TEXT("four are faster than one"), FMath::Abs(Four) > FMath::Abs(One) * 1.5f);
	TestEqual(TEXT("nine are no faster than four"), Nine, Four);
	(void)Taken;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRespawnWaveTest, "Contact.Objectives.TheDeadReturnInWaves", ContactObjFlags)
bool FContactRespawnWaveTest::RunTest(const FString& Parameters)
{
	using namespace ContactObjectives;
	TestEqual(TEXT("no waves: after the wait"), NextWaveTime(100.0, 10.f, 0.f), 110.0);
	TestEqual(TEXT("with waves: the next boundary after the wait"), NextWaveTime(100.0, 10.f, 20.f), 120.0);
	TestEqual(TEXT("exactly on a boundary is that boundary"), NextWaveTime(110.0, 10.f, 20.f), 120.0);
	TestEqual(TEXT("just past one waits for the next"), NextWaveTime(111.0, 10.f, 20.f), 140.0);
	TestTrue(TEXT("nobody comes back earlier than the wait"), NextWaveTime(7.3, 10.f, 20.f) >= 17.3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCapturePointTest, "Contact.Objectives.OnlyPlayerControlledSoldiersInTheCircleHoldAPoint", ContactObjFlags)
bool FContactCapturePointTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactMatchInfo* Match = T.World->SpawnActor<AContactMatchInfo>();
	AContactCapturePoint* Alpha = Match->AddPoint(TEXT("Alpha"), FVector(0, 0, 0));
	if (!TestNotNull(TEXT("a point"), Alpha)) { return false; }
	TestEqual(TEXT("the match knows its point"), Match->GetPoints().Num(), 1);

	AContactSoldier* Blue = T.SpawnAs<AContactSoldier>(FVector(500, 0, 100));
	AContactSoldier* Red = T.SpawnAs<AContactSoldier>(FVector(-500, 0, 100));
	AContactSoldier* Far = T.SpawnAs<AContactSoldier>(FVector(ContactObjectives::PointRadiusCm + 800.f, 0, 100));
	Blue->SetFaction(FactionOfSide(0)); Red->SetFaction(FactionOfSide(1)); Far->SetFaction(FactionOfSide(0));
	T.Tick(5);
	int32 P0 = 0, P1 = 0;
	Alpha->CountPresent(P0, P1, false);
	TestEqual(TEXT("one of each side in the circle, the far one is not"), P0 * 10 + P1, 11);
	Alpha->CountPresent(P0, P1, true);
	TestEqual(TEXT("no player controls any of them: they hold nothing"), P0 + P1, 0);

	// With a player in control, the soldier counts.
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->PlayerState = T.World->SpawnActor<APlayerState>();
	PC->Possess(Blue);
	Alpha->CountPresent(P0, P1, true);
	TestEqual(TEXT("a player-controlled soldier counts"), P0 * 10 + P1, 10);

	// Alone, the controlled soldier takes the point for side 0; a dead one would not (see below).
	bool bTaken = false;
	for (int32 i = 0; i < 400 && !bTaken; ++i) { bTaken = Alpha->Advance(1, 0, 0.1f); }
	TestTrue(TEXT("held for the full time, the point is taken"), bTaken);
	TestEqual(TEXT("by side 0"), static_cast<int32>(Alpha->OwnerSide), 0);
	TestTrue(TEXT("the sign says who holds it"), Alpha->Describe().Contains(TEXT("BLUE")));
	Alpha->Advance(1, 1, 5.f);
	TestTrue(TEXT("both on it: contested"), Alpha->bContested);
	TestTrue(TEXT("and the sign says so"), Alpha->Describe().Contains(TEXT("contested")));

	// A dead soldier holds nothing.
	Blue->Medical->GetModel().AddWound(EContactBodyRegion::Torso, EContactWoundKind::Gunshot, 1.f);
	for (int32 i = 0; i < 200 && !Blue->Medical->GetModel().IsDead(); ++i) { Blue->Medical->GetModel().Update(5.f); }
	Alpha->CountPresent(P0, P1, false);
	TestEqual(TEXT("a dead soldier is not counted"), P0, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTicketsTest, "Contact.Objectives.PointsGiveTicketsAndTheFirstToTheTargetWins", ContactObjFlags)
bool FContactTicketsTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	AContactMatchInfo* M = T.World->SpawnActor<AContactMatchInfo>();
	AContactCapturePoint* A = M->AddPoint(TEXT("Alpha"), FVector(0, 0, 0));
	AContactCapturePoint* B = M->AddPoint(TEXT("Bravo"), FVector(9000, 0, 0));
	AContactCapturePoint* C = M->AddPoint(TEXT("Charlie"), FVector(18000, 0, 0));
	for (int32 i = 0; i < 400; ++i) { A->Advance(1, 0, 0.1f); B->Advance(1, 0, 0.1f); C->Advance(0, 1, 0.1f); }   // side 0 takes two, side 1 one
	TestEqual(TEXT("side 0 holds two points"), M->PointsHeldBy(0), 2);
	TestEqual(TEXT("side 1 holds one"), M->PointsHeldBy(1), 1);
	const int32 B0 = M->Tickets[0], B1 = M->Tickets[1];
	M->Accrue(ContactObjectives::TicketIntervalSeconds * 3.f);
	TestEqual(TEXT("three intervals: two tickets each interval for side 0"), M->Tickets[0] - B0, 6);
	TestEqual(TEXT("and one for side 1"), M->Tickets[1] - B1, 3);
	TestFalse(TEXT("nobody has won yet"), M->IsOver());
	for (int32 i = 0; i < 200 && !M->IsOver(); ++i) { M->Accrue(ContactObjectives::TicketIntervalSeconds); }
	TestTrue(TEXT("the side holding more points reaches the target first"), M->IsOver() && M->Winner == 0);
	const int32 Frozen1 = M->Tickets[1];
	M->Accrue(100.f); M->AddTickets(1, 50);
	TestEqual(TEXT("after the round is over nobody scores"), M->Tickets[1], Frozen1);
	TestEqual(TEXT("and the winner does not change"), static_cast<int32>(M->Winner), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactForwardSpawnTest, "Contact.Objectives.TheDeadStartBesideTheirLeaderOrAtAPointTheirSideHolds", ContactObjFlags)
bool FContactForwardSpawnTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactMatchInfo* M = T.World->SpawnActor<AContactMatchInfo>();
	AContactCapturePoint* A = M->AddPoint(TEXT("Alpha"), FVector(40000, 0, 0));

	auto MakePlayer = [&](FVector At, int32 Side, APlayerController*& OutPC) -> AContactSoldier*
	{
		AContactSoldier* S = T.SpawnAs<AContactSoldier>(At);
		S->SetFaction(FactionOfSide(Side));
		OutPC = T.World->SpawnActor<APlayerController>();
		OutPC->PlayerState = T.World->SpawnActor<APlayerState>();
		OutPC->PlayerState->SetOwner(OutPC);
		OutPC->Possess(S);
		return S;
	};
	APlayerController* LeaderPC = nullptr; APlayerController* MePC = nullptr;
	AContactSoldier* Leader = MakePlayer(FVector(-20000, 0, 100), 0, LeaderPC);
	AContactSoldier* Me = MakePlayer(FVector(-30000, 0, 100), 0, MePC);
	T.Tick(5);

	FVector Where; FString Why;
	TestFalse(TEXT("no squad and no held point: the base"), AContactMatchInfo::FindForwardSpawn(T.World, MePC, 0, Where, &Why));

	for (int32 i = 0; i < 400; ++i) { A->Advance(1, 0, 0.1f); }
	TestTrue(TEXT("side 0 holds Alpha: start there"), AContactMatchInfo::FindForwardSpawn(T.World, MePC, 0, Where, &Why));
	TestTrue(TEXT("within a few hundred metres of the point"), FVector::Dist2D(Where, A->GetActorLocation()) < 1300.0);
	TestFalse(TEXT("a side that holds nothing gets nothing"), AContactMatchInfo::FindForwardSpawn(T.World, MePC, 1, Where, &Why));

	UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(T.World);
	AContactSquadInfo* Sq = Squads->CreateSquad(TEXT("Alpha"));
	Squads->Join(Sq, LeaderPC->PlayerState, 0);
	Squads->Join(Sq, MePC->PlayerState, 1);
	TestTrue(TEXT("with an alive squad leader: beside the leader, in preference to the point"), AContactMatchInfo::FindForwardSpawn(T.World, MePC, 0, Where, &Why));
	TestTrue(TEXT("the place is close to the leader"), FVector::Dist2D(Where, Leader->GetActorLocation()) < 600.0);
	TestTrue(TEXT("and the reason names the leader"), Why.Contains(TEXT("leader")));

	Leader->Medical->GetModel().AddWound(EContactBodyRegion::Torso, EContactWoundKind::Gunshot, 1.f);
	for (int32 i = 0; i < 200 && !Leader->Medical->GetModel().IsDead(); ++i) { Leader->Medical->GetModel().Update(5.f); }
	T.Tick(2);
	TestTrue(TEXT("a dead leader is no place to start: back to the point"), AContactMatchInfo::FindForwardSpawn(T.World, MePC, 0, Where, &Why) && Why.Contains(TEXT("point")));
	(void)Me;
	return true;
}

#endif
