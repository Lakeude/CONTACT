// CONTACT - tests: somebody hit where it does not kill him fights to stay on his feet, and goes down only when he cannot.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactBalance.h"
#include "ContactMapScenery.h"
#include "ContactMedical.h"
#include "ContactMovementComponent.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactTestDummy.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"

#define ContactBalanceFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	FContactBalanceContext StandingAt(const FVector& Floor)
	{
		FContactBalanceContext C;
		C.Floor = Floor;
		return C;
	}

	FContactBalanceHit Round(const FVector& At, const FVector& Dir, float EnergyJ, uint8 Region)
	{
		FContactBalanceHit H;
		H.Location = At; H.Direction = Dir; H.EnergyJ = EnergyJ; H.Region = Region;
		return H;
	}

	/** Seconds from the first of Count rounds, Gap seconds apart, until he can no longer stay up. */
	float SecondsUp(int32 Count, float Gap, float EnergyJ, uint8 Region)
	{
		FContactBalance B;
		const FContactBalanceContext C = StandingAt(FVector::ZeroVector);
		int32 Fired = 0;
		for (int32 i = 0; i < 600; ++i)
		{
			const float T = i / 60.f;
			if (Fired < Count && T >= Fired * Gap - 1.e-3f) { B.Push(Round(FVector(0, 0, 120), FVector(-1, 0, 0), EnergyJ, Region), C); ++Fired; }
			B.Tick(1.f / 60.f, C);
			if (B.HasLostBalance()) { return T; }
		}
		return 10.f;
	}

	/** Where the soldier you see has his head, and the fastest any main part of him moves in one frame over so many frames (cm). */
	FVector SeenHead(const UContactSoldierBodyComponent* B) { return B->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace); }
	double Fastest(FContactTestWorld& T, const UContactSoldierBodyComponent* B, int32 Frames, FString* Where = nullptr)
	{
		const TCHAR* Names[] = { TEXT("Hips"), TEXT("Head"), TEXT("LeftHand"), TEXT("RightHand"), TEXT("LeftFoot"), TEXT("RightFoot") };
		FVector Was[6];
		double Most = 0.0;
		for (int32 f = 0; f <= Frames; ++f)
		{
			for (int32 i = 0; i < 6; ++i)
			{
				const FVector Now = B->GetBoneLocation(Names[i], EBoneSpaces::WorldSpace);
				const double Moved = f > 0 ? FVector::Dist(Now, Was[i]) : 0.0;
				if (Where && Moved > 10.0) { *Where += FString::Printf(TEXT(" [%s frame %d: %.0f]"), Names[i], f, Moved); }
				Most = FMath::Max(Most, Moved);
				Was[i] = Now;
			}
			if (f < Frames) { T.Step(1.f / 60.f); }
		}
		return Most;
	}

	double BoneZ(const ACharacter* C, const TCHAR* Bone) { return C->GetMesh()->GetBoneLocation(Bone, EBoneSpaces::WorldSpace).Z; }

	AContactTestDummy* StandingDummy(FContactTestWorld& T)
	{
		T.AddFloor();
		AContactMapScenery* Scenery = T.World->SpawnActorDeferred<AContactMapScenery>(AContactMapScenery::StaticClass(), FTransform::Identity);
		Scenery->Layout = TEXT("test");
		Scenery->FinishSpawning(FTransform::Identity);
		T.Tick(30);
		for (TActorIterator<AContactTestDummy> It(T.World); It; ++It) { if (It->Behaviour == EContactDummyBehaviour::Stand) { return *It; } }
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBalanceStepsTest, "Contact.Balance.OneRoundMakesHimStepAndSwayAndThenGoOver", ContactBalanceFlags)
bool FContactBalanceStepsTest::RunTest(const FString& Parameters)
{
	FContactBalance B;
	const FContactBalanceContext C = StandingAt(FVector::ZeroVector);
	B.Push(Round(FVector(0, 0, 120), FVector(-1, 0, 0), 1800.f, 1), C);   // in the chest from the front
	double EarlyTilt = 0.0, Furthest = 0.0, Lift = 0.0, FastestFoot = 0.0, FastestTilt = 0.0;
	float Seconds = 0.f;
	bool bBothInTheAir = false;
	FVector Prev[2] = { B.GetPose().FootWorld[0], B.GetPose().FootWorld[1] };
	double PrevTilt = 0.0;
	while (!B.HasLostBalance() && Seconds < 5.f)
	{
		B.Tick(1.f / 60.f, C);
		Seconds += 1.f / 60.f;
		const FContactStaggerPose& P = B.GetPose();
		const double Tilt = FMath::RadiansToDegrees(P.TrunkTilt.GetAngle());
		FastestTilt = FMath::Max(FastestTilt, FMath::Abs(Tilt - PrevTilt) * 60.0);
		PrevTilt = Tilt;
		if (Seconds < 0.5f) { EarlyTilt = FMath::Max(EarlyTilt, Tilt); }
		int32 Up = 0;
		for (int32 i = 0; i < 2; ++i)
		{
			Furthest = FMath::Max(Furthest, -P.FootWorld[i].X);
			Lift = FMath::Max(Lift, P.FootWorld[i].Z - 13.0);
			Up += P.FootWorld[i].Z > 13.5 ? 1 : 0;
			FastestFoot = FMath::Max(FastestFoot, FVector::Dist(P.FootWorld[i], Prev[i]) * 60.0);
			Prev[i] = P.FootWorld[i];
		}
		bBothInTheAir |= Up == 2;
	}
	const FContactStaggerPose& Last = B.GetPose();
	const FVector Over = Last.TrunkTilt.GetUpVector();
	AddInfo(FString::Printf(TEXT("on his feet %.2f s, %d steps, furthest %.0f cm back, foot lift %.0f cm; trunk %.0f deg while he holds it, %.0f deg as he goes; hips %.0f cm down; trunk turns %.0f deg/s, foot %.0f cm/s at most"),
		Seconds, B.GetStepsTaken(), Furthest, Lift, EarlyTilt, PrevTilt, -Last.PelvisOffset.Z, FastestTilt, FastestFoot));
	TestTrue(TEXT("he goes down in the end"), B.HasLostBalance());
	TestTrue(TEXT("but not before about a second of trying"), Seconds > 0.8f && Seconds < 1.8f);
	TestTrue(TEXT("he takes at least two steps"), B.GetStepsTaken() >= 2);
	TestTrue(TEXT("and steps the way he was pushed"), Furthest > 15.0 && Furthest < 65.0);
	TestTrue(TEXT("lifting his feet"), Lift > 4.0 && Lift < 18.0);
	TestFalse(TEXT("one foot is always on the ground"), bBothInTheAir);
	TestTrue(TEXT("at first he holds himself up"), EarlyTilt > 4.0 && EarlyTilt < 25.0);
	TestTrue(TEXT("at the end he is well over"), PrevTilt > 28.0);
	TestTrue(TEXT("backwards, the way he was pushed"), Over.X < -0.4);
	TestTrue(TEXT("with his knees giving"), Last.PelvisOffset.Z < -20.0);
	TestTrue(TEXT("nothing teleports"), FastestFoot < 700.0 && FastestTilt < 400.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBalanceVariesTest, "Contact.Balance.NoTwoHitsLookAlikeButEveryMachineSeesTheSameOne", ContactBalanceFlags)
bool FContactBalanceVariesTest::RunTest(const FString& Parameters)
{
	const FContactBalanceContext C = StandingAt(FVector::ZeroVector);
	auto Run = [&](const FVector& At, float& Seconds, double& Arms)
	{
		FContactBalance B;
		B.Push(Round(At, FVector(-1, 0, 0), 1800.f, 1), C);
		Arms = 0.0;
		for (Seconds = 0.f; !B.HasLostBalance() && Seconds < 5.f; Seconds += 1.f / 60.f)
		{
			B.Tick(1.f / 60.f, C);
			if (B.GetToppling() < 0.05f) { Arms = FMath::Max3(Arms, static_cast<double>(B.GetPose().ArmOutDeg[0]), static_cast<double>(B.GetPose().ArmOutDeg[1])); }
		}
		return B.GetPose();
	};
	float Shortest = 10.f, Longest = 0.f, S = 0.f, S2 = 0.f;
	double Widest = 0.0, Arms = 0.0;
	for (int32 i = 0; i < 24; ++i)
	{
		Run(FVector(0, i - 12, 105 + i), S, Arms);
		Shortest = FMath::Min(Shortest, S); Longest = FMath::Max(Longest, S); Widest = FMath::Max(Widest, Arms);
	}
	// A client is sent whole centimetres; the server knows the exact point.
	const FContactStaggerPose Server = Run(FVector(0.2, 3.3, 118.8), S, Arms), Client = Run(FVector(0, 3, 119), S2, Arms);
	AddInfo(FString::Printf(TEXT("24 chest hits: down after %.2f to %.2f s; arms out %.0f deg at most while he holds it"), Shortest, Longest, Widest));
	TestTrue(TEXT("they do not all take the same time"), Longest - Shortest > 0.15f);
	TestTrue(TEXT("but all of them about a second"), Shortest > 0.7f && Longest < 1.8f);
	TestTrue(TEXT("he does not wave his arms about"), Widest < 45.0);
	TestTrue(TEXT("server and client fall alike"), FMath::Abs(S - S2) < 0.03f && Server.TrunkTilt.AngularDistance(Client.TrunkTilt) < 0.1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBalanceLimitsTest, "Contact.Balance.MoreRoundsHarderRoundsAndLegHitsBringHimDownSooner", ContactBalanceFlags)
bool FContactBalanceLimitsTest::RunTest(const FString& Parameters)
{
	const float Pistol = SecondsUp(1, 0.f, 500.f, 1), Rifle = SecondsUp(1, 0.f, 1800.f, 1), Leg = SecondsUp(1, 0.f, 1800.f, 4);
	const float Two = SecondsUp(2, 0.15f, 1800.f, 1), Burst = SecondsUp(5, 0.1f, 1800.f, 1);
	AddInfo(FString::Printf(TEXT("seconds on his feet: pistol %.2f, rifle %.2f, rifle in the leg %.2f, two rifle rounds %.2f, burst %.2f"), Pistol, Rifle, Leg, Two, Burst));
	TestTrue(TEXT("everybody goes down"), Pistol < 2.f);
	TestTrue(TEXT("a pistol round gives him longer than a rifle round"), Pistol > Rifle);
	TestTrue(TEXT("a leg hit less"), Leg < Rifle);
	TestTrue(TEXT("two rounds less than one"), Two < Rifle);
	TestTrue(TEXT("a burst hardly any time"), Burst < 0.6f && Burst < Two);
	FContactBalance B;
	const FContactBalanceContext C = StandingAt(FVector::ZeroVector);
	B.Push(Round(FVector(0, -10, 50), FVector(-1, 0, 0), 800.f, 4), C);
	B.Push(Round(FVector(0, 10, 50), FVector(-1, 0, 0), 800.f, 5), C);
	B.Tick(1.f / 60.f, C);
	TestTrue(TEXT("both legs shot away: he goes down at once"), B.HasLostBalance());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBalanceDummyTest, "Contact.Balance.ATestDummyHitInTheChestFightsForItsBalanceAndThenFalls", ContactBalanceFlags)
bool FContactBalanceDummyTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	AContactTestDummy* D = StandingDummy(T);
	if (!TestNotNull(TEXT("a standing dummy"), D) || !TestTrue(TEXT("it wears the real model"), D->SoldierBody && D->SoldierBody->IsBound())) { return false; }
	const FVector Home = D->GetActorLocation();
	const double Head0 = BoneZ(D, TEXT("head"));
	const UContactSoldierBodyComponent* Seen = D->SoldierBody;
	const TCHAR* FootNames[2] = { TEXT("foot_l"), TEXT("foot_r") };

	D->ReceiveBulletHit(Home + FVector(0, 0, 45), FVector(1, 0, 0), 1800.f);   // high on the chest, which is not the neck
	double EarlyLow = 1e9, WorstReach = 0.0, WorstJump = 0.0, HandoverJump = 0.0;
	FVector PrevHead = SeenHead(Seen);
	int32 Steps = 0, SinceDown = 0;
	float DownAt = -1.f;
	for (int32 i = 0; i < 150; ++i)
	{
		const bool bWasDown = D->IsDown();
		T.Step(1.f / 60.f);
		const FVector Head = SeenHead(Seen);
		const double Jump = FVector::Dist(Head, PrevHead);
		PrevHead = Head;
		if (D->IsDown() && !bWasDown) { DownAt = (i + 1) / 60.f; }
		if (D->IsDown() && ++SinceDown <= 4) { HandoverJump = FMath::Max(HandoverJump, Jump); }
		if (D->IsDown()) { continue; }
		WorstJump = FMath::Max(WorstJump, Jump);
		if (i < 30) { EarlyLow = FMath::Min(EarlyLow, Head.Z); }
		Steps = FMath::Max(Steps, D->GetBalance().GetStepsTaken());
		for (int32 f = 0; f < 2; ++f) { WorstReach = FMath::Max(WorstReach, FVector::Dist(D->GetMesh()->GetBoneLocation(FootNames[f], EBoneSpaces::WorldSpace), D->GetBalance().GetPose().FootWorld[f])); }
		if (i == 5) { TestTrue(TEXT("it is fighting for balance"), D->IsStaggering()); }
	}
	const FVector Lies = D->GetMesh()->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace);
	AddInfo(FString::Printf(TEXT("chest hit: %d steps, down after %.2f s; head dipped %.0f cm in the first half second, moved %.1f cm in a frame at most, %.1f cm in a frame as the ragdoll took over; feet within %.1f cm of their marks; the head ends up %.0f cm along the shot, %.0f cm up"),
		Steps, DownAt, Head0 - EarlyLow, WorstJump, HandoverJump, WorstReach, Lies.X - Home.X, Lies.Z));
	TestTrue(TEXT("it stepped to catch itself"), Steps >= 2);
	TestTrue(TEXT("it was still up half a second later"), Head0 - EarlyLow < 35.0);
	TestTrue(TEXT("and it went down after about a second"), DownAt > 0.8f && DownAt < 1.8f);
	TestTrue(TEXT("nothing jumps while it staggers"), WorstJump < 14.0);
	TestTrue(TEXT("nor when the ragdoll takes over"), HandoverJump < 14.0);
	TestTrue(TEXT("the legs reach where the feet are put"), WorstReach < 8.0);
	TestTrue(TEXT("it falls as a ragdoll"), D->SoldierBody->IsRagdoll());
	T.Tick(90);
	FString Settling;
	double Restless = 0.0;
	for (int32 i = 0; i < 6; ++i) { Restless = Fastest(T, Seen, 30); Settling += FString::Printf(TEXT(" %.2f"), Restless); }
	AddInfo(FString::Printf(TEXT("fastest part, cm in a frame, each half second from 2.5 s after the hit:%s"), *Settling));
	TestTrue(TEXT("and lies on the ground"), BoneZ(D, TEXT("pelvis")) < 45.0 && BoneZ(D, TEXT("head")) < 70.0);
	TestTrue(TEXT("the way it was pushed"), D->GetMesh()->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace).X > Home.X + 20.0);
	TestTrue(TEXT("still, not shaking"), Restless < 0.4);
	while (D->IsDown() && T.World->GetTimeSeconds() < 60.0) { T.Step(1.f / 60.f); }
	FString Where;
	const double Low = SeenHead(Seen).Z, Rise = Fastest(T, Seen, 150, &Where);
	AddInfo(FString::Printf(TEXT("fast parts:%s"), *Where));
	AddInfo(FString::Printf(TEXT("lying it moved %.2f cm in a frame at most; its head was %.0f cm up as it began to rise, and nothing moved more than %.1f cm in a frame on the way up"), Restless, Low, Rise));
	TestFalse(TEXT("ten seconds on it gets up"), D->IsDown());
	TestTrue(TEXT("from the ground"), Low < 80.0);
	TestTrue(TEXT("without snapping upright"), Rise < 14.0);
	T.Tick(60 * 4);
	TestTrue(TEXT("upright again"), BoneZ(D, TEXT("head")) > Head0 - 8.0);
	TestTrue(TEXT("where it began"), FVector::Dist2D(D->GetActorLocation(), Home) < 80.0);
	TestFalse(TEXT("steady"), D->GetBalance().IsActive());

	// Dropped as a dead weight it must come to rest as well.
	D->ReceiveBulletHit(D->GetActorLocation() + FVector(0, 0, 75), FVector(1, 0, 0), 1800.f);
	T.Tick(80);
	FString Dead;
	for (int32 i = 0; i < 6; ++i) { Restless = Fastest(T, Seen, 30); Dead += FString::Printf(TEXT(" %.2f"), Restless); }
	AddInfo(FString::Printf(TEXT("fastest part, dead weight, each half second from 1.3 s after the hit:%s"), *Dead));
	TestTrue(TEXT("a dead weight lies still too"), D->IsDown() && Restless < 0.4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBalanceSoldierTest, "Contact.Balance.AWoundedSoldierStaggersGoesDownAndGetsUpAgain", ContactBalanceFlags)
bool FContactBalanceSoldierTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(90);
	UContactMedicalComponent* Med = S->FindComponentByClass<UContactMedicalComponent>();
	if (!TestNotNull(TEXT("medical"), Med) || !TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	const FVector Where = S->GetActorLocation();
	const double Head0 = BoneZ(S, TEXT("head"));
	Med->ApplyProjectileHit(Where + FVector(0, -20, 40), FVector(0, 1, 0), 700.f);
	TestTrue(TEXT("alive and awake"), !Med->IsDeadAnywhere() && !Med->IsUnconsciousAnywhere());
	double EarlyLow = 1e9, HandGap = 0.0, HandoverJump = 0.0;
	const UContactSoldierBodyComponent* Seen = S->SoldierBody;
	FVector PrevHead = SeenHead(Seen);
	int32 Steps = 0;
	double RifleGap = 0.0, HeldGap = -1.0;
	float LimpAt = -1.f;
	bool bStaggered = false;
	int32 SinceRagdoll = 0;
	for (int32 i = 0; i < 150; ++i)
	{
		T.Step(1.f / 60.f);
		const FVector Head = SeenHead(Seen);
		const double Gap = FVector::Dist(S->HeldItemWorld.GetLocation(), Seen->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace));
		if (!Seen->IsRagdoll()) { HeldGap = HeldGap < 0.0 || !S->IsLimp() ? Gap : HeldGap; }
		else { RifleGap = FMath::Max(RifleGap, FMath::Abs(Gap - HeldGap)); }
		if (S->IsLimp() && LimpAt < 0.f) { LimpAt = (i + 1) / 60.f; }
		// From going limp until the ragdoll has hold of him, he must not pop upright.
		if (S->IsLimp() && SinceRagdoll < 5) { HandoverJump = FMath::Max(HandoverJump, FVector::Dist(Head, PrevHead)); }
		if (S->SoldierBody->IsRagdoll()) { ++SinceRagdoll; }
		PrevHead = Head;
		if (S->IsLimp() || LimpAt >= 0.f) { continue; }
		if (i < 30) { EarlyLow = FMath::Min(EarlyLow, Head.Z); }
		Steps = FMath::Max(Steps, S->Balance.GetStepsTaken());
		if (S->IsStaggering())
		{
			bStaggered = true;
			TestFalse(TEXT("he cannot sprint"), S->GetContactMovement()->bSprintActive);
			const FVector Grip = S->HeldItemWorld.TransformPosition(S->bHasHoldSeat ? S->HoldRightWristLocal : S->HeldRightGripLocal);
			HandGap = FMath::Max(HandGap, FVector::Dist(Grip, S->GetMesh()->GetBoneLocation(TEXT("hand_r"), EBoneSpaces::WorldSpace)));
		}
	}
	AddInfo(FString::Printf(TEXT("soldier: %d steps, limp after %.2f s, head dipped %.0f cm in the first half second, moved %.1f cm in a frame as the ragdoll took over, firing hand within %.1f cm of the grip"), Steps, LimpAt, Head0 - EarlyLow, HandoverJump, HandGap));
	TestTrue(TEXT("he fought for his balance"), bStaggered && Steps >= 2);
	TestTrue(TEXT("he was still up half a second later"), Head0 - EarlyLow < 35.0);
	TestTrue(TEXT("he went down after a second or so"), LimpAt > 0.8f && LimpAt < 2.0f);
	TestTrue(TEXT("as a ragdoll"), SinceRagdoll > 0);
	TestTrue(TEXT("without popping upright first"), HandoverJump < 14.0);
	TestTrue(TEXT("the rifle goes with him: the firing hand stays on it"), HandGap < 8.0);
	while (S->IsLimp() && T.World->GetTimeSeconds() < 60.0) { T.Step(1.f / 60.f); }
	FString Parts;
	const double Low = SeenHead(Seen).Z, Rise = Fastest(T, Seen, 150, &Parts);
	AddInfo(FString::Printf(TEXT("fast parts:%s"), *Parts));
	AddInfo(FString::Printf(TEXT("the rifle strayed %.1f cm from his hand as he lay; his head was %.0f cm up as he began to rise, and nothing moved more than %.1f cm in a frame on the way up"), RifleGap, Low, Rise));
	TestTrue(TEXT("the rifle lay with him, not in the air above"), RifleGap < 25.0);
	TestTrue(TEXT("he got up from the ground"), Low < 80.0);
	TestTrue(TEXT("without snapping upright"), Rise < 14.0);
	T.Tick(60);
	TestTrue(TEXT("still alive"), !Med->IsDeadAnywhere());
	TestTrue(TEXT("upright"), BoneZ(S, TEXT("head")) > Head0 - 8.0);
	TestFalse(TEXT("he is up again"), S->IsLimp() || S->SoldierBody->IsRagdoll());
	TestFalse(TEXT("and steady"), S->Balance.IsActive() || S->GetContactMovement()->Modifiers.bStaggering);
	TestTrue(TEXT("he can use his weapon"), S->CanUseWeapon());
	return true;
}

#endif
