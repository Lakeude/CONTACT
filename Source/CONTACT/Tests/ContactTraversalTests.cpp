// CONTACT - traversal tests: vaulting and climbing in a real (test) world with real collision.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactActionPose.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"

#define ContactTravFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	struct FMantleRun
	{
		bool bMantled = false;
		float MaxFeetZ = 0.f;
		FVector EndFeet = FVector::ZeroVector;
		float Seconds = 0.f;
		FContactMantle Plan;
		float HandToEdge[2] = { 1e9f, 1e9f };   // closest the wrists came to the ledge while gripping
	};

	/** Stand 80 cm from the obstacle, face +X, press the climb key, and watch. */
	FMantleRun RunMantle(FContactTestWorld& T, AContactCharacter* S, bool bMeasureHands = false)
	{
		FMantleRun R;
		UContactMovementComponent* Move = S->GetContactMovement();
		S->Jump();
		const float Ground = static_cast<float>(S->GetActorLocation().Z - S->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		for (int32 i = 0; i < 60 * 4; ++i)
		{
			T.Step(1.f / 60.f);
			if (i == 0) { S->StopJumping(); }
			if (Move->IsMantling())
			{
				if (!R.bMantled) { R.Plan = Move->Mantle; }
				R.bMantled = true;
				R.Seconds += 1.f / 60.f;
				if (bMeasureHands && R.Plan.IsActive())
				{
					const float Phase = Move->Mantle.Phase();
					if (Phase > 0.2f && Phase < 0.4f)
					{
						for (int32 h = 0; h < 2; ++h)
						{
							const FVector Hand = S->GetMesh()->GetBoneLocation(h == 0 ? TEXT("hand_l") : TEXT("hand_r"), EBoneSpaces::WorldSpace);
							R.HandToEdge[h] = FMath::Min(R.HandToEdge[h], static_cast<float>(FVector::Dist(Hand, FVector(R.Plan.Edge.X, Hand.Y, R.Plan.TopZ))));
						}
					}
				}
			}
			R.MaxFeetZ = FMath::Max(R.MaxFeetZ, static_cast<float>(S->GetActorLocation().Z - S->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) - Ground);
		}
		R.EndFeet = S->GetActorLocation() - FVector(0, 0, S->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		return R;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTravVault, "Contact.Traversal.VaultsAThinWallAndLandsOnTheFarSide", ContactTravFlags)
bool FContactTravVault::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(100, 0, 50), FVector(20, 600, 100));   // a 1 m wall, 20 cm thick, its face at X = 90
	AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
	T.Tick(60);
	const FMantleRun R = RunMantle(T, S);
	AddInfo(FString::Printf(TEXT("vault: mantled=%d kind=%d in %.2f s, highest foot %.0f cm, ended at X=%.0f Z=%.1f (wall 90..110)"), R.bMantled, static_cast<int32>(R.Plan.Kind), R.Seconds, R.MaxFeetZ, R.EndFeet.X, R.EndFeet.Z));
	TestTrue(TEXT("the key started a mantle"), R.bMantled);
	TestTrue(TEXT("it is a vault (the wall is thin)"), R.Plan.Kind == EContactMantleKind::Vault);
	TestTrue(TEXT("the feet cleared the top of the wall"), R.MaxFeetZ > 95.f);
	TestTrue(TEXT("the soldier ended on the far side of the wall"), R.EndFeet.X > 120.f);
	TestTrue(TEXT("and on the ground again"), FMath::Abs(R.EndFeet.Z) < 6.f && !S->GetContactMovement()->IsMantling());
	TestTrue(TEXT("the vault takes a plausible time"), R.Seconds > 0.5f && R.Seconds < 1.2f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTravClimb, "Contact.Traversal.ClimbsOntoALedgeAndStandsOnIt", ContactTravFlags)
bool FContactTravClimb::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	T.AddBox(FVector(130, 0, 90), FVector(120, 600, 180));   // a 1.8 m block, 1.2 m deep: its top is at Z = 180, face at X = 70
	AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
	T.Tick(60);
	const FMantleRun R = RunMantle(T, S, true);
	AddInfo(FString::Printf(TEXT("climb: mantled=%d kind=%d in %.2f s, ended at X=%.0f Z=%.1f; wrists came within %.1f / %.1f cm of the ledge"), R.bMantled, static_cast<int32>(R.Plan.Kind), R.Seconds, R.EndFeet.X, R.EndFeet.Z, R.HandToEdge[0], R.HandToEdge[1]));
	TestTrue(TEXT("the key started a mantle"), R.bMantled);
	TestTrue(TEXT("it is a climb (the block is deep and high)"), R.Plan.Kind == EContactMantleKind::Climb);
	TestTrue(TEXT("the soldier stands on top"), FMath::Abs(R.EndFeet.Z - 180.f) < 6.f && R.EndFeet.X > 70.f && R.EndFeet.X < 190.f);
	TestTrue(TEXT("a higher obstacle takes longer than a vault"), R.Seconds > 1.2f);
	TestTrue(TEXT("both hands are on the ledge while pulling up (within 15 cm)"), R.HandToEdge[0] < 15.f && R.HandToEdge[1] < 15.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTravRefuses, "Contact.Traversal.RefusesWhatCannotBeClimbed", ContactTravFlags)
bool FContactTravRefuses::RunTest(const FString& Parameters)
{
	{
		FContactTestWorld T;
		T.AddFloor();
		T.AddBox(FVector(100, 0, 140), FVector(20, 600, 280));   // 2.8 m: too high
		AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
		T.Tick(60);
		const FMantleRun R = RunMantle(T, S);
		TestFalse(TEXT("a 2.8 m wall cannot be climbed"), R.bMantled);
		TestTrue(TEXT("nothing moved"), R.EndFeet.X < 10.f);
	}
	{
		FContactTestWorld T;
		T.AddFloor();
		T.AddBox(FVector(100, 0, 15), FVector(20, 600, 30));   // 30 cm kerb: simply walked over
		AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
		T.Tick(60);
		const FMantleRun R = RunMantle(T, S);
		TestFalse(TEXT("a kerb is not a mantle"), R.bMantled);
	}
	{
		FContactTestWorld T;
		T.AddFloor();
		T.AddBox(FVector(130, 0, 90), FVector(120, 600, 180));
		T.AddBox(FVector(130, 0, 250), FVector(200, 600, 20));   // a slab 70 cm over the ledge: no room to stand up there
		AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
		T.Tick(60);
		const FMantleRun R = RunMantle(T, S);
		TestFalse(TEXT("no headroom on the ledge: no climb"), R.bMantled);
	}
	{
		FContactTestWorld T;
		T.AddFloor();
		T.AddBox(FVector(100, 0, 50), FVector(20, 600, 100));
		AContactCharacter* S = T.SpawnSoldier(FVector(0, 0, 0));
		S->GetContactMovement()->SetDesiredStance(EContactStance::Prone);
		T.Tick(60 * 5);
		const FMantleRun R = RunMantle(T, S);
		TestFalse(TEXT("lying down you cannot vault"), R.bMantled);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTravPath, "Contact.Traversal.PathStartsAtTheStartEndsAtTheEndAndNeverJumps", ContactTravFlags)
bool FContactTravPath::RunTest(const FString& Parameters)
{
	for (const EContactMantleKind Kind : { EContactMantleKind::Vault, EContactMantleKind::Climb })
	{
		FContactMantle M;
		M.Kind = Kind;
		M.Start = FVector(0, 0, 90);
		M.Rise = FVector(40, 0, 195);
		M.End = Kind == EContactMantleKind::Vault ? FVector(190, 0, 90) : FVector(110, 0, 195);
		M.Edge = FVector(70, 0, 100);
		M.FarEdge = FVector(90, 0, 100);
		M.TopZ = 100.f;
		M.Duration = 0.9f;
		TestTrue(TEXT("starts at the start"), M.PointAt(0.f).Equals(M.Start, 0.01));
		TestTrue(TEXT("ends at the end"), M.PointAt(1.f).Equals(M.End, 0.01));
		FVector Prev = M.PointAt(0.f);
		float Biggest = 0.f;
		for (int32 i = 1; i <= 200; ++i)
		{
			const FVector P = M.PointAt(i / 200.f);
			Biggest = FMath::Max(Biggest, static_cast<float>(FVector::Dist(P, Prev)));
			Prev = P;
		}
		const float PeakSpeed = Biggest / (M.Duration / 200.f);
		AddInfo(FString::Printf(TEXT("%s: peak speed along the path %.0f cm/s"), Kind == EContactMantleKind::Vault ? TEXT("vault") : TEXT("climb"), PeakSpeed));
		TestTrue(TEXT("the path is continuous and never faster than 9 m/s"), PeakSpeed < 900.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTravPose, "Contact.Traversal.ClimbPoseHasHandsOnTheLedge", ContactTravFlags)
bool FContactTravPose::RunTest(const FString& Parameters)
{
	FContactMantle M;
	M.Kind = EContactMantleKind::Climb;
	M.Start = FVector(0, 0, 90);
	M.Rise = FVector(40, 0, 195);
	M.End = FVector(110, 0, 195);
	M.Edge = FVector(70, 0, 180);
	M.FarEdge = FVector(110, 0, 180);
	M.TopZ = 180.f;
	FContactActionPose P;
	ContactActionPoses::BuildMantle(M, 0.3f, FVector(20, 0, 80), P);
	TestTrue(TEXT("the pose is active mid-climb"), P.IsActive() && P.bFreezeLocomotion);
	TestTrue(TEXT("both hands are on the ledge"), P.HandAlpha[0] > 0.9f && P.HandAlpha[1] > 0.9f && FMath::Abs(P.HandWorld[0].Z - 180.f) < 4.f && FMath::Abs(P.HandWorld[1].Z - 180.f) < 4.f);
	TestTrue(TEXT("the hands are a shoulder width apart"), FMath::Abs(P.HandWorld[0].Y - P.HandWorld[1].Y) > 25.f);
	ContactActionPoses::BuildMantle(M, 0.f, FVector(0, 0, 0), P);
	TestFalse(TEXT("the pose fades in from nothing"), P.Alpha > 0.01f);
	ContactActionPoses::BuildMantle(M, 1.f, FVector(0, 0, 0), P);
	TestFalse(TEXT("and out again"), P.Alpha > 0.01f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
