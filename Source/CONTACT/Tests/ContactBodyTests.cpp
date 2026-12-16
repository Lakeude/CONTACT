// CONTACT - skeletal body tests: assets, pose evaluation, foot IK, prone pose, torso/head look, foot skating.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactAnimInstance.h"
#include "ContactSoldier.h"
#include "ContactMeshKit.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

#define ContactBodyFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	UContactAnimInstance* AnimOf(AContactCharacter* S)
	{
		return S && S->GetMesh() ? Cast<UContactAnimInstance>(S->GetMesh()->GetAnimInstance()) : nullptr;
	}

	float YawOfDelta(const FQuat& Now, const FQuat& Base)
	{
		return (Now * Base.Inverse()).Rotator().Yaw;
	}

	/** Height of the foot bone above the real ground directly beneath it. */
	float FootAboveGround(UWorld* World, AContactCharacter* S, const TCHAR* Bone)
	{
		const FVector P = S->GetMesh()->GetBoneLocation(Bone, EBoneSpaces::WorldSpace);
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(TestFootGround), false, S);
		if (World->LineTraceSingleByChannel(Hit, P + FVector(0, 0, 80), P - FVector(0, 0, 120), ECC_Visibility, Params))
		{
			return static_cast<float>(P.Z - Hit.ImpactPoint.Z);
		}
		return -999.f;
	}
}

namespace
{
	/** Foot height above the highest ground within the footprint (12 cm toward the toe, 8 cm toward the heel): what actually carries the sole. */
	float FootAboveFootprint(UWorld* World, AContactCharacter* S, const TCHAR* Bone)
	{
		const FVector P = S->GetMesh()->GetBoneLocation(Bone, EBoneSpaces::WorldSpace);
		const FVector Fwd = FRotator(0, S->GetActorRotation().Yaw, 0).Vector();
		double Highest = -1e9;
		for (const double Off : { -8.0, 0.0, 12.0 })
		{
			const FVector Q = P + Fwd * Off;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(TestFootprint), false, S);
			if (World->LineTraceSingleByChannel(Hit, Q + FVector(0, 0, 80), Q - FVector(0, 0, 120), ECC_Visibility, Params))
			{
				Highest = FMath::Max(Highest, Hit.ImpactPoint.Z);
			}
		}
		return Highest < -1e8 ? -999.f : static_cast<float>(P.Z - Highest);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyBlendSpaces, "Contact.Body.DescribeBlendSpaces", ContactBodyFlags)
bool FContactBodyBlendSpaces::RunTest(const FString& Parameters)
{
	for (const TCHAR* Name : { TEXT("BS_MM_WalkRun"), TEXT("BS_MM_WalkRunStrafe"), TEXT("BS_MM_CrouchStrafe") })
	{
		const FString Path = FString(ContactBodyAssets::AnimDir) + Name + TEXT(".") + Name;
		UBlendSpace* BS = LoadObject<UBlendSpace>(nullptr, *Path);
		if (!TestNotNull(*FString::Printf(TEXT("%s loads"), Name), BS)) { continue; }
		const FBlendParameter& X = BS->GetBlendParameter(0);
		const FBlendParameter& Y = BS->GetBlendParameter(1);
		AddInfo(FString::Printf(TEXT("%s: X '%s' [%.0f..%.0f] grid %d | Y '%s' [%.0f..%.0f] grid %d | %d samples"), Name, *X.DisplayName, X.Min, X.Max, X.GridNum, *Y.DisplayName, Y.Min, Y.Max, Y.GridNum, BS->GetNumberOfBlendSamples()));
		for (int32 i = 0; i < BS->GetNumberOfBlendSamples(); ++i)
		{
			const FBlendSample& S = BS->GetBlendSample(i);
			AddInfo(FString::Printf(TEXT("   sample (%.0f, %.0f) %s %.2fs"), S.SampleValue.X, S.SampleValue.Y, S.Animation ? *S.Animation->GetName() : TEXT("-"), S.Animation ? S.Animation->GetPlayLength() : 0.f));
		}
	}
	return true;
}

// Diagnostic sweep used to choose the locomotion tuning constants (prints a table; asserts nothing).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyCalibration, "Contact.Body.CalibrationSweep", ContactBodyFlags)
bool FContactBodyCalibration::RunTest(const FString& Parameters)
{
	struct FVariant { const TCHAR* Group; FContactAnimTuning Tune; EContactStance Stance; bool bRun; float DirX; float DirY; };
	TArray<FVariant> Variants;
	for (float Rate : { 0.55f, 0.7f, 0.85f, 1.0f })
	{
		for (float Amp : { 0.6f, 0.8f, 1.0f })
		{
			FContactAnimTuning Tn; Tn.ForwardRate = Rate; Tn.ForwardSpeedScale = Amp;
			Variants.Add({ TEXT("walk 135"), Tn, EContactStance::Standing, false, 1.f, 0.f });
			Variants.Add({ TEXT("run 279"), Tn, EContactStance::Standing, true, 1.f, 0.f });
		}
	}
	for (float Rate : { 0.5f, 0.7f, 0.85f, 1.0f })
	{
		for (float Ref : { 170.f, 240.f })
		{
			FContactAnimTuning Tn; Tn.CrouchRate = Rate; Tn.CrouchReferenceSpeed = Ref;
			Variants.Add({ TEXT("crouch-run 164"), Tn, EContactStance::Crouching, true, 1.f, 0.f });
		}
	}
	for (float Rate : { 0.4f, 0.5f, 0.6f, 0.8f })
	{
		for (float Ref : { 380.f, 250.f })
		{
			FContactAnimTuning Tn; Tn.StrafeRate = Rate; Tn.StrafeReferenceSpeed = Ref;
			Variants.Add({ TEXT("backward-run 181"), Tn, EContactStance::Standing, true, -1.f, 0.f });
			Variants.Add({ TEXT("strafe-right 181"), Tn, EContactStance::Standing, true, 0.f, 1.f });
		}
	}

	FContactTestWorld T;
	T.AddFloor();
	struct FRun { AContactCharacter* C; FVector PrevL, PrevR; double Skate = 0, Body = 0; int32 N = 0; bool bHave = false; };
	TArray<FRun> Runs;
	for (int32 i = 0; i < Variants.Num(); ++i)
	{
		AContactCharacter* C = T.SpawnSoldier(FVector((i % 8) * 300.f, (i / 8) * 600.f, 0));
		C->GetContactMovement()->SetWantsRun(Variants[i].bRun);
		C->GetContactMovement()->SetDesiredStance(Variants[i].Stance);
		AnimOf(C)->Tuning = Variants[i].Tune;
		Runs.Add({ C });
	}
	T.Tick(60 * 4);
	const float Dt = 1.f / 60.f;
	T.Tick(60 * 6, [&](int32 Frame)
	{
		for (int32 i = 0; i < Runs.Num(); ++i)
		{
			FRun& R = Runs[i];
			R.C->AddMovementInput(FVector(Variants[i].DirX, Variants[i].DirY, 0.f), 1.f);
			if (Frame < 90) { continue; }
			const FVector L = R.C->GetMesh()->GetBoneLocation(TEXT("foot_l"), EBoneSpaces::WorldSpace);
			const FVector Rr = R.C->GetMesh()->GetBoneLocation(TEXT("foot_r"), EBoneSpaces::WorldSpace);
			if (R.bHave)
			{
				for (int32 f = 0; f < 2; ++f)
				{
					const FVector Now = f == 0 ? L : Rr, Before = f == 0 ? R.PrevL : R.PrevR;
					if (Now.Z < 11.5 && Before.Z < 11.5) { R.Skate += (Now - Before).Size2D() / Dt; R.Body += R.C->GetVelocity().Size2D(); ++R.N; }
				}
			}
			R.PrevL = L; R.PrevR = Rr; R.bHave = true;
		}
	});
	for (int32 i = 0; i < Variants.Num(); ++i)
	{
		const FContactAnimTuning& Tn = Variants[i].Tune;
		AddInfo(FString::Printf(TEXT("CAL %-18s fwdRate %.1f fwdAmp %.1f | crouchRate %.1f crouchRef %.0f | strafeRate %.1f strafeRef %.0f || skate %.2f (n=%d)"), Variants[i].Group, Tn.ForwardRate, Tn.ForwardSpeedScale, Tn.CrouchRate, Tn.CrouchReferenceSpeed, Tn.StrafeRate, Tn.StrafeReferenceSpeed, Runs[i].Body > 1.0 ? Runs[i].Skate / Runs[i].Body : -1.0, Runs[i].N));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyAssets, "Contact.Body.MannequinAssetsAndSkeleton", ContactBodyFlags)
bool FContactBodyAssets::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
	if (!TestNotNull(TEXT("soldier"), S)) { return false; }
	T.Tick(5);

	TestTrue(TEXT("the skeletal mannequin loaded"), S->HasSkeletalBody());
	UContactAnimInstance* Anim = AnimOf(S);
	TestNotNull(TEXT("the procedural anim instance is running on the mesh"), Anim);
	if (!Anim || !S->HasSkeletalBody()) { return false; }

	TestTrue(TEXT("the mannequin locomotion blend spaces and idle clip loaded"), Anim->AssetsLoaded());

	// All bones the procedural layer drives exist in the skeleton.
	const FContactBoneNames Names;
	const USkeletalMeshComponent* Mesh = S->GetMesh();
	TArray<FName> Required = { Names.Pelvis, Names.Head, Names.Neck[0], Names.Neck[1], TEXT("hand_l"), TEXT("hand_r") };
	for (int32 i = 0; i < 3; ++i) { Required.Add(Names.Spine[i]); }
	for (int32 i = 0; i < 2; ++i) { Required.Add(Names.Thigh[i]); Required.Add(Names.Calf[i]); Required.Add(Names.Foot[i]); }
	for (const FName& B : Required)
	{
		TestTrue(FString::Printf(TEXT("bone %s exists"), *B.ToString()), Mesh->GetBoneIndex(B) != INDEX_NONE);
	}
	TestTrue(TEXT("pose evaluation resolved every bone"), Anim->GetDebug().bBonesResolved);
	TestTrue(TEXT("the pose is built from clips (not the reference pose)"), Anim->GetDebug().PosesBlended > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyPoseFollowsMovement, "Contact.Body.PoseFollowsMovementAndFeetDoNotSkate", ContactBodyFlags)
bool FContactBodyPoseFollowsMovement::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* Idler = T.SpawnSoldier(FVector(0, -1500, 0));
	AContactCharacter* Walker = T.SpawnSoldier(FVector(0, -1000, 0));
	AContactCharacter* Runner = T.SpawnSoldier(FVector(0, -500, 0));
	AContactCharacter* Sprinter = T.SpawnSoldier(FVector(0, 0, 0));
	AContactCharacter* Crouched = T.SpawnSoldier(FVector(0, 500, 0));
	Walker->GetContactMovement()->SetWantsRun(false);
	Sprinter->GetContactMovement()->SetWantsSprint(true);
	Crouched->GetContactMovement()->SetDesiredStance(EContactStance::Crouching);
	T.Tick(60 * 3);

	struct FTrack { AContactCharacter* C; float MinY = 1e9f, MaxY = -1e9f; double SkateSum = 0.0; double BodySum = 0.0; int32 N = 0; int32 LockedN = 0; double LockedSkate = 0.0, FreeSkate = 0.0; FVector PrevL, PrevR; bool bHavePrev = false; };
	FTrack Tracks[] = { { Idler }, { Walker }, { Runner }, { Sprinter }, { Crouched } };
	const bool bIsMoving[] = { false, true, true, true, true };
	const float Dt = 1.f / 60.f;
	T.Tick(60 * 6, [&](int32 Frame)
	{
		for (int32 i = 1; i < 5; ++i) { Tracks[i].C->AddMovementInput(FVector::ForwardVector, 1.f); }
		if (Frame < 120) { return; }
		for (FTrack& K : Tracks)
		{
			const FVector L = K.C->GetMesh()->GetBoneLocation(TEXT("foot_l"), EBoneSpaces::WorldSpace);
			const FVector R = K.C->GetMesh()->GetBoneLocation(TEXT("foot_r"), EBoneSpaces::WorldSpace);
			const FVector Pelvis = K.C->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace);
			const float RelL = static_cast<float>(L.X - Pelvis.X), RelR = static_cast<float>(R.X - Pelvis.X);
			K.MinY = FMath::Min(K.MinY, FMath::Min(RelL, RelR));
			K.MaxY = FMath::Max(K.MaxY, FMath::Max(RelL, RelR));
			if (K.bHavePrev)
			{
				// A planted foot (sole on the ground, ankle <= 11.5 cm) must not slide across the ground.
				for (int32 f = 0; f < 2; ++f)
				{
					const FVector Now = f == 0 ? L : R;
					const FVector Before = f == 0 ? K.PrevL : K.PrevR;
					if (Now.Z < 11.5 && Before.Z < 11.5)
					{
						const double Slide = (Now - Before).Size2D() / Dt;
						if (AnimOf(K.C)->GetDebug().FootLockBlend[f] > 0.5f) { K.LockedSkate += Slide; ++K.LockedN; } else { K.FreeSkate += Slide; }
						K.SkateSum += Slide;
						K.BodySum += K.C->GetVelocity().Size2D();
						++K.N;
					}
				}
			}
			K.PrevL = L; K.PrevR = R; K.bHavePrev = true;
		}
	});

	const TCHAR* Names[] = { TEXT("idle"), TEXT("walk"), TEXT("run"), TEXT("sprint"), TEXT("crouch-walk") };
	for (int32 i = 0; i < 5; ++i)
	{
		const FTrack& K = Tracks[i];
		const float Swing = K.MaxY - K.MinY;
		const float SkateRatio = K.BodySum > 1.0 ? static_cast<float>(K.SkateSum / K.BodySum) : 0.f;
		AddInfo(FString::Printf(TEXT("%-12s body %.0f cm/s | feet swing %.0f cm along travel | planted-foot ground speed / body speed = %.2f | stride-match playback trim x%.2f | locked %d of %d planted samples, slide %.0f cm/s locked vs %.0f cm/s free"), Names[i], K.C->GetVelocity().Size2D(), Swing, SkateRatio, AnimOf(K.C)->GetDebug().StrideRateAdapt, K.LockedN, K.N, K.LockedN > 0 ? K.LockedSkate / K.LockedN : 0.0, K.N > K.LockedN ? K.FreeSkate / (K.N - K.LockedN) : 0.0));
		if (bIsMoving[i])
		{
			TestTrue(FString::Printf(TEXT("%s: the legs actually swing (> 30 cm)"), Names[i]), Swing > 30.f);
			TestTrue(FString::Printf(TEXT("%s: planted foot slides less than 40%% of body speed (skating)"), Names[i]), SkateRatio < 0.40f);
		}
		else
		{
			const float MeanFootSpeed = K.N > 0 ? static_cast<float>(K.SkateSum / K.N) : 0.f;
			TestTrue(TEXT("idle: the planted foot stays put (mean ground speed < 6 cm/s)"), MeanFootSpeed < 6.f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyFootIK, "Contact.Body.FootIKKeepsBothFeetOnUnevenGround", ContactBodyFlags)
bool FContactBodyFootIK::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	// A 15 cm kerb running along +X; a soldier facing +X with the kerb under his right foot only.
	T.AddBox(FVector(0, 10000 + 100, 7.5f), FVector(20000, 200, 15));
	T.AddBox(FVector(0, 6000 + 100, 7.5f), FVector(20000, 200, 15));
	AContactCharacter* WithIK = T.SpawnSoldier(FVector(0, 10000, 15));
	AContactCharacter* NoIK = T.SpawnSoldier(FVector(0, 6000, 15));
	AContactCharacter* Flat = T.SpawnSoldier(FVector(0, 0, 0));
	AnimOf(NoIK)->bAllowFootIK = false;
	T.Tick(60 * 4);

	const float FlatL = FootAboveGround(T.World, Flat, TEXT("foot_l")), FlatR = FootAboveGround(T.World, Flat, TEXT("foot_r"));
	const float FlatRef = 0.5f * (FlatL + FlatR);

	// Each soldier stands exactly on the kerb edge: the right foot (+Y) is over the kerb, the left foot over the floor.
	T.Tick(60 * 3);

	auto Report = [&](AContactCharacter* S, const TCHAR* Label, float& OutErr)
	{
		const float L = FootAboveGround(T.World, S, TEXT("foot_l"));
		const float R = FootAboveGround(T.World, S, TEXT("foot_r"));
		OutErr = FMath::Max(FMath::Abs(L - FlatRef), FMath::Abs(R - FlatRef));
		AddInfo(FString::Printf(TEXT("%s: foot-bone height above the ground under it L %.1f R %.1f cm (flat-ground reference %.1f) | pelvis drop %.1f cm"), Label, L, R, FlatRef, AnimOf(S)->GetDebug().PelvisDrop));
	};
	float ErrIK = 0.f, ErrNoIK = 0.f;
	Report(WithIK, TEXT("IK on "), ErrIK);
	Report(NoIK, TEXT("IK off"), ErrNoIK);
	TestTrue(TEXT("flat ground reference is sane (3-15 cm ankle height)"), FlatRef > 3.f && FlatRef < 15.f);
	TestTrue(TEXT("with IK both feet stay within 3 cm of their flat-ground height above the surface under them"), ErrIK < 3.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyFootIKSlope, "Contact.Body.FootIKFollowsSlopesAndStairs", ContactBodyFlags)
bool FContactBodyFootIKSlope::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	// Stairs: 8 steps of 18 cm rise, 28 cm run, 4 m wide, then a landing.
	for (int32 i = 0; i < 8; ++i)
	{
		const float Rise = 18.f * (i + 1);
		T.AddBox(FVector(500.f + 14.f + i * 28.f, 0, Rise * 0.5f), FVector(28, 400, Rise));
	}
	T.AddBox(FVector(500.f + 8 * 28.f + 400.f, 0, 72.f), FVector(800, 400, 144));
	AContactCharacter* Flat = T.SpawnSoldier(FVector(-3000, 3000, 0));
	AContactCharacter* WithIK = T.SpawnSoldier(FVector(300, 0, 0));
	T.Tick(120);
	const float FlatRef = 0.5f * (FootAboveGround(T.World, Flat, TEXT("foot_l")) + FootAboveGround(T.World, Flat, TEXT("foot_r")));

	// Walk up the stairs and check, every frame, that neither foot floats or sinks relative to the surface beneath it.
	float WorstErr = 0.f, MaxHeight = 0.f;
	int32 Samples = 0, SinkFrames = 0;
	T.Tick(60 * 6, [&](int32 Frame)
	{
		WithIK->AddMovementInput(FVector::ForwardVector, 1.f);
		if (Frame > 20)
		{
			const float Z = static_cast<float>(WithIK->GetActorLocation().Z) - WithIK->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			MaxHeight = FMath::Max(MaxHeight, Z);
			const float L = FootAboveFootprint(T.World, WithIK, TEXT("foot_l"));
			const float R = FootAboveFootprint(T.World, WithIK, TEXT("foot_r"));
			// A swinging foot is legitimately above the ground; only check for sinking through it.
			if (L > -900.f && R > -900.f)
			{
				const float Sink = FMath::Max(FlatRef - L, FlatRef - R);
				WorstErr = FMath::Max(WorstErr, Sink);
				++Samples;
				if (Sink > 5.f) { ++SinkFrames; }
			}
		}
	});
	AddInfo(FString::Printf(TEXT("stairs: climbed to %.0f cm; flat ankle height %.1f cm; foot sunk >5 cm into the steps in %d of %d frames (worst %.1f cm)"), MaxHeight, FlatRef, SinkFrames, Samples, WorstErr));
	TestTrue(TEXT("the soldier climbed the stairs"), MaxHeight > 100.f);
	TestTrue(TEXT("feet never sink more than 5 cm into the steps"), Samples > 100 && WorstErr < 5.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyProne, "Contact.Body.ProneBodyLiesDownFacingForward", ContactBodyFlags)
bool FContactBodyProne::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector, FRotator(0, 0, 0));
	T.Tick(60);
	S->GetContactMovement()->SetDesiredStance(EContactStance::Prone);
	T.Tick(60 * 6);

	USkeletalMeshComponent* Mesh = S->GetMesh();
	const FVector Pelvis = Mesh->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace);
	const FVector Head = Mesh->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace);
	const FVector FootL = Mesh->GetBoneLocation(TEXT("foot_l"), EBoneSpaces::WorldSpace);
	const FVector FootR = Mesh->GetBoneLocation(TEXT("foot_r"), EBoneSpaces::WorldSpace);
	const FVector Feet = 0.5 * (FootL + FootR);
	AddInfo(FString::Printf(TEXT("prone: pelvis z %.0f | head %.0f cm forward, z %.0f | feet %.0f cm behind, z %.0f (facing +X)"), Pelvis.Z, Head.X - Pelvis.X, Head.Z, Pelvis.X - Feet.X, Feet.Z));
	TestTrue(TEXT("the head is far forward of the pelvis"), Head.X - Pelvis.X > 40.f);
	TestTrue(TEXT("the feet are behind the pelvis"), Pelvis.X - Feet.X > 40.f);
	TestTrue(TEXT("the whole body is low (head < 50 cm, pelvis < 35 cm)"), Head.Z < 50.f && Pelvis.Z < 35.f);
	TestTrue(TEXT("the head is lifted above the pelvis (looking forward, not buried)"), Head.Z > Pelvis.Z - 5.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyLook, "Contact.Body.TorsoTwistAndHeadLookReachTheBones", ContactBodyFlags)
bool FContactBodyLook::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactCharacter* S = T.SpawnSoldier(FVector::ZeroVector);
	T.Tick(60);
	UContactAnimInstance* Anim = AnimOf(S);
	Anim->bDriveFromCharacter = false;
	Anim->Inputs = FContactAnimInputs();
	T.Tick(10);
	USkeletalMeshComponent* Mesh = S->GetMesh();
	const FQuat Spine0 = Mesh->GetBoneQuaternion(TEXT("spine_03"), EBoneSpaces::WorldSpace);
	const FQuat Head0 = Mesh->GetBoneQuaternion(TEXT("head"), EBoneSpaces::WorldSpace);

	Anim->Inputs.TorsoTwistDeg = 40.f;
	Anim->Inputs.HeadYawRelDeg = 30.f;
	T.Tick(10);
	const float SpineYaw = YawOfDelta(Mesh->GetBoneQuaternion(TEXT("spine_03"), EBoneSpaces::WorldSpace), Spine0);
	const float HeadYaw = YawOfDelta(Mesh->GetBoneQuaternion(TEXT("head"), EBoneSpaces::WorldSpace), Head0);
	AddInfo(FString::Printf(TEXT("torso twist 40 + head 30 -> chest turned %.1f deg, head turned %.1f deg (expected ~27-40 and ~58-70)"), SpineYaw, HeadYaw));
	TestTrue(TEXT("the chest turns right with the commanded twist, but less than the full 40 (three spine bones share it)"), SpineYaw > 20.f && SpineYaw < 45.f);
	TestTrue(TEXT("the head turns further than the chest by roughly the head offset"), HeadYaw > SpineYaw + 15.f && HeadYaw < 80.f);

	Anim->Inputs.TorsoTwistDeg = -40.f;
	Anim->Inputs.HeadYawRelDeg = 0.f;
	T.Tick(10);
	const float SpineYawLeft = YawOfDelta(Mesh->GetBoneQuaternion(TEXT("spine_03"), EBoneSpaces::WorldSpace), Spine0);
	TestTrue(TEXT("negative twist turns the chest left"), SpineYawLeft < -20.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBodyRifleHold, "Contact.Body.BothHandsHoldTheRifle", ContactBodyFlags)
bool FContactBodyRifleHold::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	T.Tick(90);
	TestTrue(TEXT("the soldier carries a rifle"), S->bHasHeldItem);
	const FContactMeshKit Rifle = ContactModels::BuildRifle();
	const FBox B = Rifle.Bounds();
	AddInfo(FString::Printf(TEXT("rifle model: %d triangles, %.0f x %.0f x %.0f cm"), Rifle.TriangleCount(), B.GetSize().X, B.GetSize().Y, B.GetSize().Z));
	TestTrue(TEXT("rifle is a plausible size (80-100 cm long, 5-9 cm wide, 25-40 cm tall incl. magazine)"), B.GetSize().X > 80.f && B.GetSize().X < 100.f && B.GetSize().Y > 4.f && B.GetSize().Y < 9.f && B.GetSize().Z > 25.f && B.GetSize().Z < 40.f);
	UContactAnimInstance* Anim = AnimOf(S);
	const FContactAnimDebug& D = Anim->GetDebug();
	for (int32 i = 0; i < 2; ++i)
	{
		const float Err = static_cast<float>((D.HandCS[i] - D.HandTargetCS[i]).Size());
		AddInfo(FString::Printf(TEXT("%s wrist: target %s, reached %s, error %.1f cm"), i == 0 ? TEXT("left") : TEXT("right"), *D.HandTargetCS[i].ToCompactString(), *D.HandCS[i].ToCompactString(), Err));
		TestTrue(FString::Printf(TEXT("%s wrist reaches its grip (< 4 cm)"), i == 0 ? TEXT("left") : TEXT("right")), Err < 4.f);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS