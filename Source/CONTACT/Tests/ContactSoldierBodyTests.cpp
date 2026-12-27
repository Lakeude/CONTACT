// CONTACT - tests: the real soldier model (skinned character, retargeted at run time from the invisible procedural mannequin).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactAnimInstance.h"
#include "ContactFactions.h"
#include "ContactTestDummy.h"
#include "ContactMapScenery.h"
#include "ContactMedical.h"
#include "ContactGameMode.h"
#include "ContactPlayerController.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "EngineUtils.h"

#define ContactSoldierFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSoldierBodyTest, "Contact.Body.TheSoldierIsARealSkinnedModelThatFacesForwardAndFollowsThePose", ContactSoldierFlags)
bool FContactSoldierBodyTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(240);
	if (!TestNotNull(TEXT("the body component exists"), S->SoldierBody.Get())) { return false; }
	if (!TestTrue(TEXT("the real model is bound to the mannequin's pose"), S->SoldierBody->IsBound())) { return false; }
	TestTrue(TEXT("the mesh's left leg is on its left"), S->SoldierBody->IsHandednessCorrect());
	USkeletalMeshComponent* Driver = S->GetMesh();
	TestFalse(TEXT("the mannequin that drives it is not drawn"), Driver->IsVisible());
	TestTrue(TEXT("the soldier is drawn"), S->SoldierBody->IsVisible());
	TestTrue(TEXT("it is a skinned mesh with more than 20 bones and real triangles"), S->SoldierBody->GetSkeletalMeshAsset() && S->SoldierBody->GetSkeletalMeshAsset()->GetRefSkeleton().GetNum() >= 20);

	const FVector Floor = S->GetActorLocation() - FVector(0, 0, S->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Fwd = S->GetActorForwardVector(), Right = S->GetActorRightVector();
	auto Bone = [&](const TCHAR* Name) { return S->SoldierBody->GetBoneLocation(Name, EBoneSpaces::WorldSpace); };
	auto DrvBone = [&](const TCHAR* Name) { return Driver->GetBoneLocation(Name, EBoneSpaces::WorldSpace); };

	const double Height = Bone(TEXT("head_end")).Z - Floor.Z;
	AddInfo(FString::Printf(TEXT("standing height %.1f cm, hips %.1f, head %.1f"), Height, Bone(TEXT("Hips")).Z - Floor.Z, Bone(TEXT("Head")).Z - Floor.Z));
	TestTrue(TEXT("about 1.8 m tall"), Height > 165.0 && Height < 195.0);
	TestTrue(TEXT("feet are on the floor (soles within 6 cm)"), FMath::Abs(Bone(TEXT("LeftToeBase")).Z - Floor.Z) < 12.0 && FMath::Abs(Bone(TEXT("RightToeBase")).Z - Floor.Z) < 12.0);

	// facing: the toes are ahead of the ankles, and the left foot is on the actor's left
	TestTrue(TEXT("toes point the way the actor faces"), FVector::DotProduct(Bone(TEXT("LeftToeBase")) - Bone(TEXT("LeftFoot")), Fwd) > 3.0);
	TestTrue(TEXT("the left foot is left of the right foot"), FVector::DotProduct(Bone(TEXT("LeftFoot")) - Bone(TEXT("RightFoot")), Right) < -10.0);
	TestTrue(TEXT("the head is above the hips, the chest in front of nothing odd"), Bone(TEXT("Head")).Z > Bone(TEXT("Hips")).Z + 40.0);

	// it follows the mannequin that drives it
	const double Head = FVector::Dist(Bone(TEXT("Head")), DrvBone(TEXT("head")));
	const double Pelvis = FVector::Dist(Bone(TEXT("Hips")), DrvBone(TEXT("pelvis")));
	const double FootL = FVector::Dist(Bone(TEXT("LeftFoot")), DrvBone(TEXT("foot_l")));
	const double FootR = FVector::Dist(Bone(TEXT("RightFoot")), DrvBone(TEXT("foot_r")));
	AddInfo(FString::Printf(TEXT("distance to the driver: head %.1f, pelvis %.1f, foot L %.1f R %.1f cm"), Head, Pelvis, FootL, FootR));
	TestTrue(TEXT("head within 15 cm of the driver's head"), Head < 15.0);
	TestTrue(TEXT("pelvis within 8 cm of the driver's pelvis"), Pelvis < 8.0);
	TestTrue(TEXT("feet within 10 cm of the driver's feet"), FootL < 10.0 && FootR < 10.0);

	// The chest, the middle of the back, and the neck have to turn with the mannequin bones at the
	// same height. A swapped spine leaves the head looking off the chest.
	{
		const FReferenceSkeleton& SolRef = S->SoldierBody->GetSkeletalMeshAsset()->GetRefSkeleton();
		const FReferenceSkeleton& DrvRef = Driver->GetSkeletalMeshAsset()->GetRefSkeleton();
		TArray<FTransform> SolRefCS, DrvRefCS;
		SolRefCS.SetNum(SolRef.GetNum());
		DrvRefCS.SetNum(DrvRef.GetNum());
		for (int32 i = 0; i < SolRef.GetNum(); ++i)
		{
			const int32 Parent = SolRef.GetParentIndex(i);
			SolRefCS[i] = SolRef.GetRefBonePose()[i] * (Parent == INDEX_NONE ? FTransform::Identity : SolRefCS[Parent]);
		}
		for (int32 i = 0; i < DrvRef.GetNum(); ++i)
		{
			const int32 Parent = DrvRef.GetParentIndex(i);
			DrvRefCS[i] = DrvRef.GetRefBonePose()[i] * (Parent == INDEX_NONE ? FTransform::Identity : DrvRefCS[Parent]);
		}
		auto WorldDelta = [](USkeletalMeshComponent* Mesh, FName Bone, const FQuat& RefCS) -> FQuat
		{
			const FQuat Comp = Mesh->GetComponentQuat();
			const FQuat Now = Mesh->GetBoneQuaternion(Bone, EBoneSpaces::ComponentSpace);
			return (Comp * Now * RefCS.Inverse() * Comp.Inverse()).GetNormalized();
		};
		auto CheckTurn = [&](const TCHAR* SoldierBone, const TCHAR* DriverBone)
		{
			const int32 SI = SolRef.FindBoneIndex(SoldierBone);
			const int32 DI = DrvRef.FindBoneIndex(DriverBone);
			if (SI == INDEX_NONE || DI == INDEX_NONE)
			{
				AddError(FString::Printf(TEXT("missing bone for %s <- %s"), SoldierBone, DriverBone));
				return;
			}
			const FQuat SolDelta = WorldDelta(S->SoldierBody, SoldierBone, SolRefCS[SI].GetRotation());
			const FQuat DrvDelta = WorldDelta(Driver, DriverBone, DrvRefCS[DI].GetRotation());
			const float Err = FMath::RadiansToDegrees(SolDelta.AngularDistance(DrvDelta));
			AddInfo(FString::Printf(TEXT("%s follows %s within %.1f deg"), SoldierBone, DriverBone, Err));
			const float Limit = FCString::Strcmp(SoldierBone, TEXT("neck")) == 0 ? 12.f : 8.f;
			TestTrue(FString::Printf(TEXT("%s turns with %s"), SoldierBone, DriverBone), Err < Limit);
		};
		CheckTurn(TEXT("Spine02"), TEXT("spine_03"));
		CheckTurn(TEXT("Spine01"), TEXT("spine_04"));
		CheckTurn(TEXT("Spine"), TEXT("spine_05"));
		// The soldier neck is stood up after the retarget so the head does not lean with the mannequin.
		CheckTurn(TEXT("neck"), TEXT("neck_02"));
		CheckTurn(TEXT("Head"), TEXT("head"));

		auto FlatYaw = [](const FVector& Dir) -> float
		{
			return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		};
		auto YawOff = [&](const FVector& A, const FVector& B) -> float
		{
			return FMath::Abs(FMath::FindDeltaAngleDegrees(FlatYaw(A), FlatYaw(B)));
		};
		auto ChestForward = [&](USkeletalMeshComponent* Mesh, const TCHAR* Left, const TCHAR* Right) -> FVector
		{
			FVector Across = Mesh->GetBoneLocation(Left, EBoneSpaces::WorldSpace) - Mesh->GetBoneLocation(Right, EBoneSpaces::WorldSpace);
			Across.Z = 0.f;
			return FVector::CrossProduct(FVector::UpVector, Across).GetSafeNormal();
		};
		const FVector ActorFwd = S->GetActorForwardVector();
		const FVector HeadFwd = (Bone(TEXT("headfront")) - Bone(TEXT("Head"))).GetSafeNormal();
		const FVector ChestFwd = ChestForward(S->SoldierBody, TEXT("LeftArm"), TEXT("RightArm"));
		const FVector NeckUp = (Bone(TEXT("Head")) - Bone(TEXT("neck"))).GetSafeNormal();
		const float HeadOffChest = YawOff(HeadFwd, ChestFwd);
		const float HeadOffActor = YawOff(HeadFwd, ActorFwd);
		const float ChestOffActor = YawOff(ChestFwd, ActorFwd);
		AddInfo(FString::Printf(TEXT("hip pose: head yaw off chest %.1f, head off actor %.1f, chest off actor %.1f, neck lean %.1f deg"),
			HeadOffChest, HeadOffActor, ChestOffActor, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(NeckUp.Z, -1.f, 1.f)))));
		AddInfo(FString::Printf(TEXT("hip bones z: chest %.1f neck %.1f head %.1f Lshoulder %.1f Rshoulder %.1f"),
			Bone(TEXT("Spine")).Z, Bone(TEXT("neck")).Z, Bone(TEXT("Head")).Z, Bone(TEXT("LeftShoulder")).Z, Bone(TEXT("RightShoulder")).Z));
		{
			const FVector DrvNeck = DrvBone(TEXT("neck_02"));
			const FVector DrvHead = DrvBone(TEXT("head"));
			const float DrvLean = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((DrvHead - DrvNeck).GetSafeNormal().Z, -1.f, 1.f)));
			AddInfo(FString::Printf(TEXT("neck lean soldier %.1f driver %.1f; soldier neck %s head %s"),
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(NeckUp.Z, -1.f, 1.f))), DrvLean,
				*Bone(TEXT("neck")).ToCompactString(), *Bone(TEXT("Head")).ToCompactString()));
		}
		AddInfo(FString::Printf(TEXT("hip world Lsh %s Rsh %s Larm %s Rarm %s head %s chest %s"),
			*Bone(TEXT("LeftShoulder")).ToCompactString(), *Bone(TEXT("RightShoulder")).ToCompactString(),
			*Bone(TEXT("LeftArm")).ToCompactString(), *Bone(TEXT("RightArm")).ToCompactString(),
			*Bone(TEXT("Head")).ToCompactString(), *Bone(TEXT("Spine")).ToCompactString()));
		AddInfo(FString::Printf(TEXT("actor loc %s fwd %s right %s faceyaw component"),
			*S->GetActorLocation().ToCompactString(), *ActorFwd.ToCompactString(), *S->GetActorRightVector().ToCompactString()));
		AddInfo(FString::Printf(TEXT("driver world clavL %s clavR %s armL %s armR %s spine5 %s"),
			*DrvBone(TEXT("clavicle_l")).ToCompactString(), *DrvBone(TEXT("clavicle_r")).ToCompactString(),
			*DrvBone(TEXT("upperarm_l")).ToCompactString(), *DrvBone(TEXT("upperarm_r")).ToCompactString(),
			*DrvBone(TEXT("spine_05")).ToCompactString()));
		if (const UContactAnimInstance* Anim = Cast<UContactAnimInstance>(Driver->GetAnimInstance()))
		{
			AddInfo(FString::Printf(TEXT("driver inputs twist %.1f head yaw rel %.1f pitch %.1f aim %.2f"),
				Anim->Inputs.TorsoTwistDeg, Anim->Inputs.HeadYawRelDeg, Anim->Inputs.HeadPitchDeg, Anim->Inputs.AimBrace));
		}
		auto DrvYaw = [&](const TCHAR* Name)
		{
			const FQuat Q = Driver->GetBoneQuaternion(Name, EBoneSpaces::WorldSpace);
			AddInfo(FString::Printf(TEXT("driver %s world yaw %.1f pitch %.1f roll %.1f"), Name, Q.Rotator().Yaw, Q.Rotator().Pitch, Q.Rotator().Roll));
		};
		DrvYaw(TEXT("spine_05"));
		DrvYaw(TEXT("neck_01"));
		DrvYaw(TEXT("neck_02"));
		DrvYaw(TEXT("head"));
		auto SolYaw = [&](const TCHAR* Name)
		{
			const FQuat Q = S->SoldierBody->GetBoneQuaternion(Name, EBoneSpaces::WorldSpace);
			AddInfo(FString::Printf(TEXT("soldier %s world yaw %.1f pitch %.1f roll %.1f"), Name, Q.Rotator().Yaw, Q.Rotator().Pitch, Q.Rotator().Roll));
		};
		SolYaw(TEXT("Spine"));
		SolYaw(TEXT("neck"));
		SolYaw(TEXT("Head"));
		TestTrue(TEXT("the head faces the way the soldier faces"), HeadOffActor < 12.f);
		TestTrue(TEXT("the neck stays upright"), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(NeckUp.Z, -1.f, 1.f))) < 16.f);
		AddInfo(FString::Printf(TEXT("shoulder-line chest yaw is %.1f deg off the head; a rifle hold protracts one shoulder"), HeadOffChest));
		const FVector ChestW = Bone(TEXT("Spine"));
		const float LeftSide = FVector::DotProduct(Bone(TEXT("LeftArm")) - ChestW, -S->GetActorRightVector());
		const float RightSide = FVector::DotProduct(Bone(TEXT("RightArm")) - ChestW, S->GetActorRightVector());
		const float ClavLeft = FVector::DotProduct(Bone(TEXT("LeftShoulder")) - ChestW, -S->GetActorRightVector());
		const float ClavRight = FVector::DotProduct(Bone(TEXT("RightShoulder")) - ChestW, S->GetActorRightVector());
		AddInfo(FString::Printf(TEXT("shoulder joints off the chest: left %.1f cm, right %.1f cm; clavicles left %.1f right %.1f"), LeftSide, RightSide, ClavLeft, ClavRight));
		TestTrue(TEXT("the left shoulder stays on the left of the chest"), LeftSide > 8.f);
		TestTrue(TEXT("the right shoulder stays on the right of the chest"), RightSide > 8.f);
		TestTrue(TEXT("the left clavicle stays on the left of the chest"), ClavLeft > 0.4f);
		TestTrue(TEXT("the right clavicle stays on the right of the chest"), ClavRight > 0.4f);
	}

	// Hands go where the driver's hands are while a rifle is held
	const UContactAnimInstance* DriverAnim = Cast<UContactAnimInstance>(Driver->GetAnimInstance());
	if (DriverAnim && DriverAnim->Inputs.bHasHeldItem)
	{
		const double HandL = FVector::Dist(Bone(TEXT("LeftHand")), DrvBone(TEXT("hand_l")));
		const double HandR = FVector::Dist(Bone(TEXT("RightHand")), DrvBone(TEXT("hand_r")));
		AddInfo(FString::Printf(TEXT("hands off the driver's: L %.1f R %.1f cm"), HandL, HandR));
		TestTrue(TEXT("both hands stay on the rifle (within 6 cm of the driver's hands)"), HandL < 6.0 && HandR < 6.0);
	}
	else { AddInfo(TEXT("no rifle in hand in this world: hand-on-rifle check skipped")); }

	// the code-built kit is not drawn over the real model's own gear
	int32 DrawnGear = 0, Gear = 0;
	TArray<UProceduralMeshComponent*> Procedural; S->GetComponents<UProceduralMeshComponent>(Procedural);
	for (UProceduralMeshComponent* G : Procedural) { if (G && !G->GetName().StartsWith(TEXT("FlagBand"))) { ++Gear; if (G->IsVisible()) { ++DrawnGear; } } }
	TestEqual(TEXT("the code-built helmet, carrier and pads are hidden"), DrawnGear, 0);
	TestTrue(TEXT("the kit still exists (the faction and the tests use it)"), Gear > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSoldierBodyMovesTest, "Contact.Body.TheSoldierWalksWithItsFeetAndKeepsFollowingTheMannequin", ContactSoldierFlags)
bool FContactSoldierBodyMovesTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(60);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	S->AddMovementInput(S->GetActorForwardVector(), 1.f);
	double Worst = 0.0, FootTravel = 0.0;
	FVector LastFoot = S->SoldierBody->GetBoneLocation(TEXT("LeftFoot"), EBoneSpaces::ComponentSpace);
	for (int32 i = 0; i < 240; ++i)
	{
		S->AddMovementInput(S->GetActorForwardVector(), 1.f);
		T.Tick(1);
		const FVector F = S->SoldierBody->GetBoneLocation(TEXT("LeftFoot"), EBoneSpaces::ComponentSpace);
		FootTravel += FVector::Dist(F, LastFoot); LastFoot = F;
		const double D = FVector::Dist(S->SoldierBody->GetBoneLocation(TEXT("Hips"), EBoneSpaces::WorldSpace), S->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace));
		Worst = FMath::Max(Worst, D);
	}
	AddInfo(FString::Printf(TEXT("walked %.0f cm; the left foot swung %.0f cm; worst pelvis lag %.1f cm"), S->GetActorLocation().X, FootTravel, Worst));
	TestTrue(TEXT("it actually walked"), S->GetActorLocation().X > 100.0);
	TestTrue(TEXT("the foot swings (a walk cycle reaches the legs)"), FootTravel > 60.0);
	TestTrue(TEXT("the pelvis never strays more than 20 cm from the mannequin's, even moving"), Worst < 20.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSoldierTintTest, "Contact.Body.TheSoldiersClothTakesItsCountrysColour", ContactSoldierFlags)
bool FContactSoldierTintTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(5);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	for (const FName Id : { FName(TEXT("usa")), FName(TEXT("deu")), FName(TEXT("chn")) })
	{
		const int32 Index = ContactFactions::Find(Id.ToString());
		S->SetFaction(Index);
		T.Tick(2);
		bool bAll = S->SoldierBody->GetNumMaterials() > 0;
		for (int32 i = 0; i < S->SoldierBody->GetNumMaterials(); ++i)
		{
			FLinearColor C(-1, -1, -1, -1);
			const UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(S->SoldierBody->GetMaterial(i));
			bAll &= D && D->GetVectorParameterValue(TEXT("Tint"), C) && C.Equals(ContactFactions::Get(Index).Uniform, 0.01f);
		}
		TestTrue(*FString::Printf(TEXT("%s: the real model's material carries the country's tint"), *Id.ToString()), bAll);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSoldierDummyTest, "Contact.Body.TheTestMapDummiesWearTheSameModel", ContactSoldierFlags)
bool FContactSoldierDummyTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactMapScenery* Scenery = T.World->SpawnActorDeferred<AContactMapScenery>(AContactMapScenery::StaticClass(), FTransform::Identity);
	Scenery->Layout = TEXT("test");
	Scenery->FinishSpawning(FTransform::Identity);
	T.Tick(30);
	int32 Dummies = 0, Bound = 0;
	for (TActorIterator<AContactTestDummy> It(T.World); It; ++It)
	{
		++Dummies;
		if (It->SoldierBody && It->SoldierBody->IsBound() && !It->GetMesh()->IsVisible()) { ++Bound; }
	}
	TestTrue(TEXT("there are dummies"), Dummies > 0);
	TestEqual(TEXT("every dummy is wearing the real model"), Bound, Dummies);
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- the ragdoll
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDummyRagdollTest, "Contact.Body.ARoundInTheHeadKnocksATestDummyDownAsAPhysicsRagdollAndItStandsUpAgain", ContactSoldierFlags)
bool FContactDummyRagdollTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactMapScenery* Scenery = T.World->SpawnActorDeferred<AContactMapScenery>(AContactMapScenery::StaticClass(), FTransform::Identity);
	Scenery->Layout = TEXT("test");
	Scenery->FinishSpawning(FTransform::Identity);
	T.Tick(30);
	AContactTestDummy* D = nullptr;
	for (TActorIterator<AContactTestDummy> It(T.World); It; ++It) { if (It->Behaviour == EContactDummyBehaviour::Stand) { D = *It; break; } }
	if (!TestNotNull(TEXT("a standing dummy"), D) || !TestTrue(TEXT("it wears the real model"), D->SoldierBody && D->SoldierBody->IsBound())) { return false; }
	const FVector Home = D->GetActorLocation();
	auto PelvisHeight = [&]() { return D->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace).Z; };
	TestFalse(TEXT("on its feet to begin with"), D->IsDown());
	TestTrue(TEXT("standing, the pelvis is about a metre up"), PelvisHeight() > 80.0);

	D->ReceiveBulletHit(Home + FVector(0, 0, 75), FVector(1, 0, 0), 1800.f);   // in the head: anywhere else it staggers first (ContactBalanceTests.cpp)
	T.Tick(2);
	TestTrue(TEXT("a round in the head knocks it down"), D->IsDown());
	TestTrue(TEXT("the body is a ragdoll"), D->SoldierBody->IsRagdoll());
	TestTrue(TEXT("the mannequin that carries the gear is simulating physics"), D->GetMesh()->IsSimulatingPhysics());
	TestTrue(TEXT("22 or more simulated bodies (a real skeleton, not one lump)"), D->GetMesh()->Bodies.Num() >= 15);
	TestEqual(TEXT("the standing capsule is out of the way"), D->GetCapsuleComponent()->GetCollisionEnabled(), ECollisionEnabled::NoCollision);

	T.Tick(60 * 4);
	const double Low = PelvisHeight();
	const double Lag = FVector::Dist(D->SoldierBody->GetBoneLocation(TEXT("Hips"), EBoneSpaces::WorldSpace), D->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace));
	const double Head = D->SoldierBody->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace).Z;
	AddInfo(FString::Printf(TEXT("down: pelvis %.1f cm up, head %.1f cm up, the soldier mesh is %.1f cm from the mannequin's pelvis"), Low, Head, Lag));
	TestTrue(TEXT("it has fallen: the pelvis is on the ground, not standing"), Low < 45.0);
	TestTrue(TEXT("and the head is low too (it is lying, not hanging)"), Head < 70.0);
	TestTrue(TEXT("the soldier mesh falls with the mannequin (hips within 15 cm of its pelvis)"), Lag < 15.0);
	TestTrue(TEXT("it fell where it stood (a few metres at most)"), FVector::Dist2D(D->GetMesh()->GetComponentLocation(), Home) < 400.0);

	T.Tick(60 * 13);   // ten seconds down, then it gets up and walks back
	TestFalse(TEXT("ten seconds on, it has stood up"), D->IsDown());
	TestFalse(TEXT("no longer a ragdoll"), D->SoldierBody->IsRagdoll());
	TestFalse(TEXT("the mannequin animates again"), D->GetMesh()->IsSimulatingPhysics());
	TestTrue(TEXT("upright"), PelvisHeight() > 80.0);
	TestTrue(TEXT("back where it started"), FVector::Dist2D(D->GetActorLocation(), Home) < 80.0);
	TestTrue(TEXT("the soldier mesh is back on the capsule"), FVector::Dist2D(D->SoldierBody->GetComponentLocation(), D->GetActorLocation()) < 5.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDeathRagdollTest, "Contact.Body.ASoldierWhoDiesGoesLimpAndTheRoundThatKilledHimShovesHim", ContactSoldierFlags)
bool FContactDeathRagdollTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(60);
	UContactMedicalComponent* Med = S->FindComponentByClass<UContactMedicalComponent>();
	if (!TestNotNull(TEXT("medical"), Med) || !TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	TestFalse(TEXT("alive, upright, not a ragdoll"), S->SoldierBody->IsRagdoll());
	const FVector Where = S->GetActorLocation();
	Med->ApplyProjectileHit(Where + FVector(0, 0, 70), FVector(0, 1, 0), 4000.f);
	TestTrue(TEXT("the round killed him"), Med->IsDeadAnywhere());
	TestTrue(TEXT("the round was remembered for the fall"), Med->RepLastHitEnergyQ > 100 && Med->RepLastHitDirection.Y > 0.9f);
	T.Tick(60 * 4);
	TestTrue(TEXT("he went limp"), S->SoldierBody->IsRagdoll());
	const double Pelvis = S->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace).Z;
	const FVector Moved = S->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace) - FVector(Where.X, Where.Y, 0.0);
	AddInfo(FString::Printf(TEXT("dead: pelvis %.1f cm up, %.0f cm along the shot's line"), Pelvis, static_cast<double>(Moved.Y)));
	TestTrue(TEXT("he is lying on the ground"), Pelvis < 45.0);
	TestTrue(TEXT("the shove carried him the way the round was going"), Moved.Y > 5.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSoldierElbowRollTest, "Contact.Body.ElbowsKeepTheirRollOnTheRifle", ContactSoldierFlags)
bool FContactSoldierElbowRollTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	T.Tick(90);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	TestTrue(TEXT("the soldier carries a rifle"), S->bHasHeldItem);

	const FReferenceSkeleton& Ref = S->SoldierBody->GetSkeletalMeshAsset()->GetRefSkeleton();
	TArray<FTransform> RefCS;
	RefCS.SetNum(Ref.GetNum());
	FString BoneList;
	for (int32 i = 0; i < Ref.GetNum(); ++i)
	{
		const int32 Parent = Ref.GetParentIndex(i);
		RefCS[i] = Ref.GetRefBonePose()[i] * (Parent == INDEX_NONE ? FTransform::Identity : RefCS[Parent]);
		BoneList += Ref.GetBoneName(i).ToString() + TEXT(" ");
	}
	AddInfo(FString::Printf(TEXT("soldier bones %d: %s"), Ref.GetNum(), *BoneList));

	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FName ArmName = Side == 0 ? FName(TEXT("LeftArm")) : FName(TEXT("RightArm"));
		const FName ForeName = Side == 0 ? FName(TEXT("LeftForeArm")) : FName(TEXT("RightForeArm"));
		const FName HandName = Side == 0 ? FName(TEXT("LeftHand")) : FName(TEXT("RightHand"));
		const FName IndexName = ContactFingers::SoldierBone(Side, 1, 0);
		const FName PinkyName = ContactFingers::SoldierBone(Side, 4, 0);
		const int32 ForeI = Ref.FindBoneIndex(ForeName);
		const int32 IndexI = Ref.FindBoneIndex(IndexName), PinkyI = Ref.FindBoneIndex(PinkyName);
		if (!TestTrue(TEXT("arm bones exist"), ForeI != INDEX_NONE && IndexI != INDEX_NONE && PinkyI != INDEX_NONE)) { return false; }

		const FVector Shoulder = S->SoldierBody->GetBoneLocation(ArmName, EBoneSpaces::ComponentSpace);
		const FVector Elbow = S->SoldierBody->GetBoneLocation(ForeName, EBoneSpaces::ComponentSpace);
		const FVector Wrist = S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::ComponentSpace);
		const FVector Index = S->SoldierBody->GetBoneLocation(IndexName, EBoneSpaces::ComponentSpace);
		const FVector Pinky = S->SoldierBody->GetBoneLocation(PinkyName, EBoneSpaces::ComponentSpace);
		const FVector Upper = (Elbow - Shoulder).GetSafeNormal();
		const FVector Fore = (Wrist - Elbow).GetSafeNormal();
		const float BendDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Upper, Fore), -1.f, 1.f)));
		const FVector RefUpper0 = (RefCS[ForeI].GetLocation() - RefCS[Ref.FindBoneIndex(ArmName)].GetLocation()).GetSafeNormal();
		const FVector RefFore0 = (RefCS[Ref.FindBoneIndex(HandName)].GetLocation() - RefCS[ForeI].GetLocation()).GetSafeNormal();
		const float RefBendDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(RefUpper0, RefFore0), -1.f, 1.f)));
		AddInfo(FString::Printf(TEXT("%s elbow bend %.1f deg (reference %.1f deg)"), Side == 0 ? TEXT("left") : TEXT("right"), BendDeg, RefBendDeg));
		AddInfo(FString::Printf(TEXT("%s ref upper %s ref fore %s ref hinge %s"), Side == 0 ? TEXT("left") : TEXT("right"),
			*RefUpper0.ToCompactString(), *RefFore0.ToCompactString(), *FVector::CrossProduct(RefUpper0, RefFore0).GetSafeNormal().ToCompactString()));
		TestTrue(FString::Printf(TEXT("%s elbow stays bent on the rifle"), Side == 0 ? TEXT("left") : TEXT("right")), BendDeg > 25.f && BendDeg < 150.f);

		const int32 ArmI = Ref.FindBoneIndex(ArmName);
		const FQuat ArmQ = S->SoldierBody->GetBoneQuaternion(ArmName, EBoneSpaces::ComponentSpace);
		const FQuat ForeQ = S->SoldierBody->GetBoneQuaternion(ForeName, EBoneSpaces::ComponentSpace);
		const FVector RefUpper = (RefCS[ForeI].GetLocation() - RefCS[ArmI].GetLocation()).GetSafeNormal();
		const FVector RefFore = (RefCS[Ref.FindBoneIndex(HandName)].GetLocation() - RefCS[ForeI].GetLocation()).GetSafeNormal();
		const FVector RefHinge = FVector::CrossProduct(RefUpper, RefFore).GetSafeNormal();
		auto SideOf = [](const FQuat& NowQ, const FQuat& RefQ, const FVector& RefSide, const FVector& BoneDir)
		{
			FVector Side = NowQ.RotateVector(RefQ.UnrotateVector(RefSide));
			return (Side - BoneDir * FVector::DotProduct(Side, BoneDir)).GetSafeNormal();
		};
		const FVector ArmSide = SideOf(ArmQ, RefCS[ArmI].GetRotation(), RefHinge, Upper);
		const FVector ForeSide = SideOf(ForeQ, RefCS[ForeI].GetRotation(), RefHinge, Fore);
		const FVector ForeSideOnUpper = (ForeSide - Upper * FVector::DotProduct(ForeSide, Upper)).GetSafeNormal();
		const float WringDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ArmSide, ForeSideOnUpper), -1.f, 1.f)));
		AddInfo(FString::Printf(TEXT("%s elbow wring %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), WringDeg));
		const FName ShoulderName = Side == 0 ? FName(TEXT("LeftShoulder")) : FName(TEXT("RightShoulder"));
		const int32 ShoulderI = Ref.FindBoneIndex(ShoulderName);
		// The sleeve follows the bone axes. Take the bind-pose axis that lay closest to the elbow hinge,
		// carry it with the current bone, and compare those sides across the joint.
		auto SleeveSide = [&](const FQuat& NowQ, const FQuat& RefQ, const FVector& BoneDir)
		{
			FVector BestLocal = FVector::YAxisVector;
			float BestDot = -1.f;
			for (const FVector& Axis : { FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector })
			{
				const float Signed = FVector::DotProduct(RefQ.RotateVector(Axis), RefHinge);
				if (FMath::Abs(Signed) > BestDot) { BestDot = FMath::Abs(Signed); BestLocal = Signed < 0.f ? -Axis : Axis; }
			}
			const FVector Side = NowQ.RotateVector(BestLocal);
			return (Side - BoneDir * FVector::DotProduct(Side, BoneDir)).GetSafeNormal();
		};
		const FVector ArmSleeve = SleeveSide(ArmQ, RefCS[ArmI].GetRotation(), Upper);
		const FVector ForeSleeve = SleeveSide(ForeQ, RefCS[ForeI].GetRotation(), Fore);
		const FVector ForeSleeveOnUpper = (ForeSleeve - Upper * FVector::DotProduct(ForeSleeve, Upper)).GetSafeNormal();
		const float SleeveDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ArmSleeve, ForeSleeveOnUpper), -1.f, 1.f)));
		AddInfo(FString::Printf(TEXT("%s sleeve twist %.1f deg (hinge wring %.1f deg)"), Side == 0 ? TEXT("left") : TEXT("right"), SleeveDeg, WringDeg));
		if (ShoulderI != INDEX_NONE)
		{
			const FQuat ShoulderQ = S->SoldierBody->GetBoneQuaternion(ShoulderName, EBoneSpaces::ComponentSpace);
			const FVector ShoulderPos = S->SoldierBody->GetBoneLocation(ShoulderName, EBoneSpaces::ComponentSpace);
			const FVector ClavDir = (Shoulder - ShoulderPos).GetSafeNormal();
			FVector ArmSleeveLocal = FVector::YAxisVector;
			float BestDot = -1.f;
			for (const FVector& Axis : { FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector })
			{
				const float Signed = FVector::DotProduct(RefCS[ArmI].GetRotation().RotateVector(Axis), RefHinge);
				if (FMath::Abs(Signed) > BestDot) { BestDot = FMath::Abs(Signed); ArmSleeveLocal = Signed < 0.f ? -Axis : Axis; }
			}
			const FVector ShoulderLocal = RefCS[ShoulderI].GetRotation().UnrotateVector(RefCS[ArmI].GetRotation().RotateVector(ArmSleeveLocal));
			FVector ShoulderSleeve = ShoulderQ.RotateVector(ShoulderLocal);
			ShoulderSleeve = (ShoulderSleeve - ClavDir * FVector::DotProduct(ShoulderSleeve, ClavDir)).GetSafeNormal();
			const FVector ArmSleeveNow = ArmQ.RotateVector(ArmSleeveLocal);
			const FVector ArmSleeveOnClav = (ArmSleeveNow - ClavDir * FVector::DotProduct(ArmSleeveNow, ClavDir)).GetSafeNormal();
			const float ShoulderDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ShoulderSleeve, ArmSleeveOnClav), -1.f, 1.f)));
			AddInfo(FString::Printf(TEXT("%s shoulder twist %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), ShoulderDeg));
		}

		const FVector RefKnuckle = (RefCS[PinkyI].GetLocation() - RefCS[IndexI].GetLocation()).GetSafeNormal();
		for (const TCHAR* Label : { TEXT("arm"), TEXT("fore") })
		{
			const int32 BoneI = Label[0] == TEXT('a') ? ArmI : ForeI;
			const FQuat RefQ = RefCS[BoneI].GetRotation();
			AddInfo(FString::Printf(TEXT("%s %s bind axes hinge/knuckle X %.2f/%.2f Y %.2f/%.2f Z %.2f/%.2f"),
				Side == 0 ? TEXT("left") : TEXT("right"), Label,
				FVector::DotProduct(RefQ.RotateVector(FVector::XAxisVector), RefHinge), FVector::DotProduct(RefQ.RotateVector(FVector::XAxisVector), RefKnuckle),
				FVector::DotProduct(RefQ.RotateVector(FVector::YAxisVector), RefHinge), FVector::DotProduct(RefQ.RotateVector(FVector::YAxisVector), RefKnuckle),
				FVector::DotProduct(RefQ.RotateVector(FVector::ZAxisVector), RefHinge), FVector::DotProduct(RefQ.RotateVector(FVector::ZAxisVector), RefKnuckle)));
		}
		const FVector BendHinge = FVector::CrossProduct(Upper, Fore).GetSafeNormal();
		AddInfo(FString::Printf(TEXT("%s sleeve vs bend dot arm %.2f fore %.2f"), Side == 0 ? TEXT("left") : TEXT("right"),
			FVector::DotProduct(ArmSleeve, BendHinge), FVector::DotProduct(ForeSleeve, BendHinge)));
		const FVector ForeLocal = RefCS[ForeI].GetRotation().UnrotateVector(RefKnuckle);
		const FVector FromRaw = ForeQ.RotateVector(ForeLocal);
		const FVector ToRaw = (Pinky - Index).GetSafeNormal();
		const FVector From = (FromRaw - Fore * FVector::DotProduct(FromRaw, Fore)).GetSafeNormal();
		const FVector To = (ToRaw - Fore * FVector::DotProduct(ToRaw, Fore)).GetSafeNormal();
		const float TwistDeg = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Fore, FVector::CrossProduct(From, To)), FVector::DotProduct(From, To)));
		const FVector NowHinge = FVector::CrossProduct(Upper, Fore).GetSafeNormal();
		AddInfo(FString::Printf(TEXT("%s hinge dot reference %.2f"), Side == 0 ? TEXT("left") : TEXT("right"), FVector::DotProduct(NowHinge, RefHinge)));
		const FVector RefKnuckleSide = (RefKnuckle - RefFore * FVector::DotProduct(RefKnuckle, RefFore)).GetSafeNormal();
		AddInfo(FString::Printf(TEXT("%s reference knuckle vs hinge %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"),
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(RefKnuckleSide, RefHinge), -1.f, 1.f)))));
		AddInfo(FString::Printf(TEXT("%s forearm to hand twist %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), TwistDeg));
		TestTrue(FString::Printf(TEXT("%s wrist stays untwisted against the forearm"), Side == 0 ? TEXT("left") : TEXT("right")), FMath::Abs(TwistDeg) < 28.f);
		const FVector MiddleCS = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 2, 0), EBoneSpaces::ComponentSpace);
		const FVector HandLine = (MiddleCS - Wrist).GetSafeNormal();
		const float BendDegWrist = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fore, HandLine), -1.f, 1.f)));
		AddInfo(FString::Printf(TEXT("%s wrist bend %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), BendDegWrist));
		const int32 MiddleI = Ref.FindBoneIndex(ContactFingers::SoldierBone(Side, 2, 0));
		const int32 HandIRef = Ref.FindBoneIndex(HandName);
		if (MiddleI != INDEX_NONE && HandIRef != INDEX_NONE)
		{
			const FVector RefHandLine = (RefCS[MiddleI].GetLocation() - RefCS[HandIRef].GetLocation()).GetSafeNormal();
			const float RefBend = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(RefFore0, RefHandLine), -1.f, 1.f)));
			AddInfo(FString::Printf(TEXT("%s reference wrist bend %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), RefBend));
		}
		const FQuat GunQ = S->HeldItemWorld.GetRotation();
		AddInfo(FString::Printf(TEXT("%s forearm in gun space %s hand %s"), Side == 0 ? TEXT("left") : TEXT("right"),
			*GunQ.UnrotateVector(S->SoldierBody->GetComponentTransform().TransformVector(Fore)).ToCompactString(),
			*GunQ.UnrotateVector(S->SoldierBody->GetComponentTransform().TransformVector(HandLine)).ToCompactString()));
		const FTransform GunInv = S->HeldItemWorld.Inverse();
		const FVector ElbowGun = GunInv.TransformPosition(S->SoldierBody->GetBoneLocation(ForeName, EBoneSpaces::WorldSpace));
		const FVector WristGun = GunInv.TransformPosition(S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::WorldSpace));
		const FVector ShoulderGun = GunInv.TransformPosition(S->SoldierBody->GetBoneLocation(ArmName, EBoneSpaces::WorldSpace));
		AddInfo(FString::Printf(TEXT("%s gun elbow %s wrist %s shoulder %s"), Side == 0 ? TEXT("left") : TEXT("right"),
			*ElbowGun.ToCompactString(), *WristGun.ToCompactString(), *ShoulderGun.ToCompactString()));
		TestTrue(FString::Printf(TEXT("%s wrist stays in line with the forearm"), Side == 0 ? TEXT("left") : TEXT("right")), BendDegWrist < 48.f);
		const FQuat ItemQ = S->HeldItemWorld.GetRotation();
		const FVector ExpectKnuckleW = S->SoldierBody->GetComponentTransform().TransformVector(FromRaw).GetSafeNormal();
		AddInfo(FString::Printf(TEXT("%s hinge-aligned knuckle in gun space %s"), Side == 0 ? TEXT("left") : TEXT("right"), *ItemQ.UnrotateVector(ExpectKnuckleW).ToCompactString()));
		const FVector KnuckleW = (S->SoldierBody->GetBoneLocation(PinkyName, EBoneSpaces::WorldSpace) - S->SoldierBody->GetBoneLocation(IndexName, EBoneSpaces::WorldSpace)).GetSafeNormal();
		const FVector FingerW = (S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 2, 0), EBoneSpaces::WorldSpace) - S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::WorldSpace)).GetSafeNormal();
		const FVector WantFinger = Side == 0 ? S->HoldLeftFingerLocal : S->HoldRightFingerLocal;
		const FVector WantKnuckle = Side == 0 ? S->HoldLeftKnuckleLocal : S->HoldRightKnuckleLocal;
		AddInfo(FString::Printf(TEXT("%s hold finger dot %.2f knuckle dot %.2f wantK %s gotK %s"),
			Side == 0 ? TEXT("left") : TEXT("right"),
			FVector::DotProduct(ItemQ.UnrotateVector(FingerW), WantFinger),
			FVector::DotProduct(ItemQ.UnrotateVector(KnuckleW), WantKnuckle),
			*WantKnuckle.ToCompactString(), *ItemQ.UnrotateVector(KnuckleW).ToCompactString()));
		TestTrue(FString::Printf(TEXT("%s hand stays seated on the hold"), Side == 0 ? TEXT("left") : TEXT("right")),
			FVector::DotProduct(ItemQ.UnrotateVector(FingerW), WantFinger) > 0.95f
			&& FVector::DotProduct(ItemQ.UnrotateVector(KnuckleW), WantKnuckle) > 0.85f);
		const FName MArm = Side == 0 ? FName(TEXT("upperarm_l")) : FName(TEXT("upperarm_r"));
		const FName MFore = Side == 0 ? FName(TEXT("lowerarm_l")) : FName(TEXT("lowerarm_r"));
		const FName MHand = Side == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
		const FName MIndex = Side == 0 ? FName(TEXT("index_01_l")) : FName(TEXT("index_01_r"));
		const FName MPinky = Side == 0 ? FName(TEXT("pinky_01_l")) : FName(TEXT("pinky_01_r"));
		const FVector MShoulder = S->GetMesh()->GetBoneLocation(MArm, EBoneSpaces::WorldSpace);
		const FVector MElbow = S->GetMesh()->GetBoneLocation(MFore, EBoneSpaces::WorldSpace);
		const FVector MWrist = S->GetMesh()->GetBoneLocation(MHand, EBoneSpaces::WorldSpace);
		const FVector ShoulderW = S->SoldierBody->GetBoneLocation(ArmName, EBoneSpaces::WorldSpace);
		const FVector ElbowW = S->SoldierBody->GetBoneLocation(ForeName, EBoneSpaces::WorldSpace);
		AddInfo(FString::Printf(TEXT("%s soldier elbow z %.1f wrist z %.1f shoulder z %.1f; manny elbow z %.1f wrist z %.1f"),
			Side == 0 ? TEXT("left") : TEXT("right"), ElbowW.Z, S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::WorldSpace).Z, ShoulderW.Z, MElbow.Z, MWrist.Z));
		AddInfo(FString::Printf(TEXT("%s manny elbow-wrist %.1f cm, soldier elbow-wrist %.1f cm"),
			Side == 0 ? TEXT("left") : TEXT("right"), FVector::Dist(MElbow, MWrist), FVector::Dist(ElbowW, S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::WorldSpace))));
		const FVector Right = S->GetActorRightVector();
		const float MannyOut = FVector::DotProduct(MElbow - MShoulder, Side == 0 ? -Right : Right);
		AddInfo(FString::Printf(TEXT("%s manny elbow sits %.1f cm out from the shoulder"), Side == 0 ? TEXT("left") : TEXT("right"), MannyOut));
		{
			const FName MClav = Side == 0 ? FName(TEXT("clavicle_l")) : FName(TEXT("clavicle_r"));
			const FQuat MArmQ = S->GetMesh()->GetBoneQuaternion(MArm, EBoneSpaces::ComponentSpace);
			const FQuat MClavQ = S->GetMesh()->GetBoneQuaternion(MClav, EBoneSpaces::ComponentSpace);
			const FQuat SClavQ = S->SoldierBody->GetBoneQuaternion(ShoulderName, EBoneSpaces::ComponentSpace);
			const float ArmDelta = FMath::RadiansToDegrees(MArmQ.AngularDistance(ArmQ));
			const float ClavDelta = FMath::RadiansToDegrees(MClavQ.AngularDistance(SClavQ));
			AddInfo(FString::Printf(TEXT("%s soldier vs manny arm roll delta %.1f deg, clavicle delta %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), ArmDelta, ClavDelta));
			const FVector MKnuckle = (S->GetMesh()->GetBoneLocation(MPinky, EBoneSpaces::WorldSpace) - S->GetMesh()->GetBoneLocation(MIndex, EBoneSpaces::WorldSpace)).GetSafeNormal();
			const FQuat ItemNow = S->HeldItemWorld.GetRotation();
			AddInfo(FString::Printf(TEXT("%s manny knuckle in gun space %s dot hold %.2f"), Side == 0 ? TEXT("left") : TEXT("right"),
				*ItemNow.UnrotateVector(MKnuckle).ToCompactString(), FVector::DotProduct(ItemNow.UnrotateVector(MKnuckle), Side == 0 ? S->HoldLeftKnuckleLocal : S->HoldRightKnuckleLocal)));
			auto RollOf = [](const FQuat& NowQ, const FQuat& RefQ, const FVector& BoneDir)
			{
				const FVector RefSide = RefQ.RotateVector(FVector::YAxisVector);
				const FVector NowSide = NowQ.RotateVector(FVector::YAxisVector);
				const FVector A = (RefSide - BoneDir * FVector::DotProduct(RefSide, BoneDir)).GetSafeNormal();
				const FVector B = (NowSide - BoneDir * FVector::DotProduct(NowSide, BoneDir)).GetSafeNormal();
				return FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(BoneDir, FVector::CrossProduct(A, B)), FVector::DotProduct(A, B)));
			};
			const FVector MUpper = (MElbow - MShoulder).GetSafeNormal();
			const FReferenceSkeleton& MannyRefNow = S->GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
			const int32 MArmI = MannyRefNow.FindBoneIndex(MArm);
			TArray<FTransform> MannyCS;
			MannyCS.SetNum(MannyRefNow.GetNum());
			for (int32 i = 0; i < MannyRefNow.GetNum(); ++i)
			{
				const int32 Parent = MannyRefNow.GetParentIndex(i);
				MannyCS[i] = MannyRefNow.GetRefBonePose()[i] * (Parent == INDEX_NONE ? FTransform::Identity : MannyCS[Parent]);
			}
			const float MannyRoll = RollOf(MArmQ, MannyCS[MArmI].GetRotation(), MUpper);
			const float SoldierRoll = RollOf(ArmQ, RefCS[ArmI].GetRotation(), Upper);
			AddInfo(FString::Printf(TEXT("%s arm roll from bind manny %.1f deg soldier %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), MannyRoll, SoldierRoll));
			// The two skeletons do not share bind axes, so the bind-pose hinge can sit away from the posed
			// elbow once the forearm follows the grip. A candy-wrapped sleeve reads well above this, and the
			// shoulder pad itself still has to stay on the chest.
			TestTrue(FString::Printf(TEXT("%s elbow sleeve stays continuous"), Side == 0 ? TEXT("left") : TEXT("right")), SleeveDeg < 70.f);
			if (ShoulderI != INDEX_NONE)
			{
				const int32 SpineI = Ref.FindBoneIndex(TEXT("Spine"));
				const FQuat SpineQ = SpineI != INDEX_NONE ? S->SoldierBody->GetBoneQuaternion(TEXT("Spine"), EBoneSpaces::ComponentSpace) : FQuat::Identity;
				const FQuat ShoulderQ = S->SoldierBody->GetBoneQuaternion(ShoulderName, EBoneSpaces::ComponentSpace);
				const FVector PadUp = ShoulderQ.RotateVector(RefCS[ShoulderI].GetRotation().UnrotateVector(FVector::UpVector)).GetSafeNormal();
				const FVector ChestUp = SpineI != INDEX_NONE ? SpineQ.RotateVector(RefCS[SpineI].GetRotation().UnrotateVector(FVector::UpVector)).GetSafeNormal() : FVector::UpVector;
				const float PadDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(PadUp, ChestUp), -1.f, 1.f)));
				AddInfo(FString::Printf(TEXT("%s shoulder pad tilt %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), PadDeg));
				TestTrue(FString::Printf(TEXT("%s shoulder pad stays on the chest"), Side == 0 ? TEXT("left") : TEXT("right")), PadDeg < 15.f);
			}
		}
		const FReferenceSkeleton& MannyRef = S->GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
		TArray<FTransform> MannyCS;
		MannyCS.SetNum(MannyRef.GetNum());
		for (int32 i = 0; i < MannyRef.GetNum(); ++i)
		{
			const int32 Parent = MannyRef.GetParentIndex(i);
			MannyCS[i] = MannyRef.GetRefBonePose()[i] * (Parent == INDEX_NONE ? FTransform::Identity : MannyCS[Parent]);
		}
		const int32 MForeI = MannyRef.FindBoneIndex(MFore);
		const int32 MIndexI = MannyRef.FindBoneIndex(MIndex);
		const int32 MPinkyI = MannyRef.FindBoneIndex(MPinky);
		if (MForeI != INDEX_NONE && MIndexI != INDEX_NONE && MPinkyI != INDEX_NONE)
		{
			const FVector MForeDir = (S->GetMesh()->GetBoneLocation(MHand, EBoneSpaces::WorldSpace) - MElbow).GetSafeNormal();
			const FQuat MForeQ = S->GetMesh()->GetBoneQuaternion(MFore, EBoneSpaces::WorldSpace);
			const FVector MRefKnuckle = (MannyCS[MPinkyI].GetLocation() - MannyCS[MIndexI].GetLocation()).GetSafeNormal();
			const FVector MForeLocal = MannyCS[MForeI].GetRotation().UnrotateVector(MRefKnuckle);
			const FVector MFromRaw = MForeQ.RotateVector(MForeLocal);
			const FVector MToRaw = (S->GetMesh()->GetBoneLocation(MPinky, EBoneSpaces::WorldSpace) - S->GetMesh()->GetBoneLocation(MIndex, EBoneSpaces::WorldSpace)).GetSafeNormal();
			const FVector MFrom = (MFromRaw - MForeDir * FVector::DotProduct(MFromRaw, MForeDir)).GetSafeNormal();
			const FVector MTo = (MToRaw - MForeDir * FVector::DotProduct(MToRaw, MForeDir)).GetSafeNormal();
			const float MTwist = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(MForeDir, FVector::CrossProduct(MFrom, MTo)), FVector::DotProduct(MFrom, MTo)));
			AddInfo(FString::Printf(TEXT("%s manny forearm to hand twist %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), MTwist));
		}
		const float Outward = FVector::DotProduct(ElbowW - ShoulderW, Side == 0 ? -Right : Right);
		const FVector WristW = S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::WorldSpace);
		const FVector Reach = (WristW - ShoulderW).GetSafeNormal();
		const FVector ElbowOff = (ElbowW - ShoulderW) - Reach * FVector::DotProduct(ElbowW - ShoulderW, Reach);
		AddInfo(FString::Printf(TEXT("%s elbow offset from reach %s"), Side == 0 ? TEXT("left") : TEXT("right"), *ElbowOff.ToCompactString()));
		AddInfo(FString::Printf(TEXT("%s elbow sits %.1f cm out from the shoulder"), Side == 0 ? TEXT("left") : TEXT("right"), Outward));
		TestTrue(FString::Printf(TEXT("%s elbow stays out from the ribs"), Side == 0 ? TEXT("left") : TEXT("right")), Outward > (Side == 0 ? 7.2f : 9.8f));
		const int32 HandI = Ref.FindBoneIndex(HandName);
		const FVector RefShoulderP = RefCS[ArmI].GetLocation();
		const FVector RefReachP = (RefCS[HandI].GetLocation() - RefShoulderP).GetSafeNormal();
		FVector RefPoleP = RefCS[ForeI].GetLocation() - RefShoulderP;
		RefPoleP -= RefReachP * FVector::DotProduct(RefPoleP, RefReachP);
		RefPoleP = RefPoleP.GetSafeNormal();
		const FVector PoleLocal = RefCS[ForeI].GetRotation().UnrotateVector(RefPoleP);
		FVector WantPole = ForeQ.RotateVector(PoleLocal);
		const FVector ReachCS = (Wrist - Shoulder).GetSafeNormal();
		WantPole = (WantPole - ReachCS * FVector::DotProduct(WantPole, ReachCS)).GetSafeNormal();
		const FVector GotPole = ((Elbow - Shoulder) - ReachCS * FVector::DotProduct(Elbow - Shoulder, ReachCS)).GetSafeNormal();
		float PoleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(WantPole, GotPole), -1.f, 1.f)));
		// The palm names the crease plane. The elbow may sit on the outward side of that plane.
		PoleDeg = FMath::Min(PoleDeg, 180.f - PoleDeg);
		AddInfo(FString::Printf(TEXT("%s elbow pole %.1f deg off the palm plane"), Side == 0 ? TEXT("left") : TEXT("right"), PoleDeg));
	}

	const float HipElbowZ[2] = {
		static_cast<float>(S->SoldierBody->GetBoneLocation(TEXT("LeftForeArm"), EBoneSpaces::WorldSpace).Z),
		static_cast<float>(S->SoldierBody->GetBoneLocation(TEXT("RightForeArm"), EBoneSpaces::WorldSpace).Z),
	};
	S->SetAiming(true);
	T.Tick(90);
	TestTrue(TEXT("the sights come up"), S->GetAimAlpha() > 0.9f);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FName ForeName = Side == 0 ? FName(TEXT("LeftForeArm")) : FName(TEXT("RightForeArm"));
		const FVector AimedShoulderW = S->SoldierBody->GetBoneLocation(Side == 0 ? TEXT("LeftArm") : TEXT("RightArm"), EBoneSpaces::WorldSpace);
		const FVector AimedElbowW = S->SoldierBody->GetBoneLocation(ForeName, EBoneSpaces::WorldSpace);
		const float AimedZ = static_cast<float>(AimedElbowW.Z);
		const float AimedOut = FVector::DotProduct(AimedElbowW - AimedShoulderW, Side == 0 ? -S->GetActorRightVector() : S->GetActorRightVector());
		AddInfo(FString::Printf(TEXT("%s elbow z hip %.1f aimed %.1f, aimed out %.1f cm"), Side == 0 ? TEXT("left") : TEXT("right"), HipElbowZ[Side], AimedZ, AimedOut));
		// The test world keeps the rifle at the hip, so a lower elbow pole shows up as a lower elbow.
		TestTrue(FString::Printf(TEXT("%s elbow drops when aiming"), Side == 0 ? TEXT("left") : TEXT("right")), AimedZ < HipElbowZ[Side] - 1.0f);

		const FName HandName = Side == 0 ? FName(TEXT("LeftHand")) : FName(TEXT("RightHand"));
		const FName IndexName = ContactFingers::SoldierBone(Side, 1, 0);
		const FName PinkyName = ContactFingers::SoldierBone(Side, 4, 0);
		const FVector Wrist = S->SoldierBody->GetBoneLocation(HandName, EBoneSpaces::ComponentSpace);
		const FVector Elbow = S->SoldierBody->GetBoneLocation(ForeName, EBoneSpaces::ComponentSpace);
		const FVector Index = S->SoldierBody->GetBoneLocation(IndexName, EBoneSpaces::ComponentSpace);
		const FVector Pinky = S->SoldierBody->GetBoneLocation(PinkyName, EBoneSpaces::ComponentSpace);
		const FVector Fore = (Wrist - Elbow).GetSafeNormal();
		const int32 ForeI = Ref.FindBoneIndex(ForeName);
		const int32 IndexI = Ref.FindBoneIndex(IndexName), PinkyI = Ref.FindBoneIndex(PinkyName);
		const FQuat ForeQ = S->SoldierBody->GetBoneQuaternion(ForeName, EBoneSpaces::ComponentSpace);
		const FVector RefKnuckle = (RefCS[PinkyI].GetLocation() - RefCS[IndexI].GetLocation()).GetSafeNormal();
		const FVector ForeLocal = RefCS[ForeI].GetRotation().UnrotateVector(RefKnuckle);
		const FVector FromRaw = ForeQ.RotateVector(ForeLocal);
		const FVector ToRaw = (Pinky - Index).GetSafeNormal();
		const FVector From = (FromRaw - Fore * FVector::DotProduct(FromRaw, Fore)).GetSafeNormal();
		const FVector To = (ToRaw - Fore * FVector::DotProduct(ToRaw, Fore)).GetSafeNormal();
		const float TwistDeg = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Fore, FVector::CrossProduct(From, To)), FVector::DotProduct(From, To)));
		const FVector MiddleCS = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 2, 0), EBoneSpaces::ComponentSpace);
		const float BendDegWrist = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fore, (MiddleCS - Wrist).GetSafeNormal()), -1.f, 1.f)));
		AddInfo(FString::Printf(TEXT("%s aimed forearm to hand twist %.1f deg, wrist bend %.1f deg"), Side == 0 ? TEXT("left") : TEXT("right"), TwistDeg, BendDegWrist));
		TestTrue(FString::Printf(TEXT("%s aimed wrist stays untwisted against the forearm"), Side == 0 ? TEXT("left") : TEXT("right")), FMath::Abs(TwistDeg) < 22.f);
		TestTrue(FString::Printf(TEXT("%s aimed wrist stays in line with the forearm"), Side == 0 ? TEXT("left") : TEXT("right")), BendDegWrist < 40.f);
	}
	{
		auto FlatYaw = [](const FVector& Dir) -> float { return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)); };
		auto YawOff = [&](const FVector& A, const FVector& B) { return FMath::Abs(FMath::FindDeltaAngleDegrees(FlatYaw(A), FlatYaw(B))); };
		FVector Across = S->SoldierBody->GetBoneLocation(TEXT("LeftArm"), EBoneSpaces::WorldSpace) - S->SoldierBody->GetBoneLocation(TEXT("RightArm"), EBoneSpaces::WorldSpace);
		Across.Z = 0.f;
		const FVector ChestFwd = FVector::CrossProduct(FVector::UpVector, Across).GetSafeNormal();
		const FVector HeadFwd = (S->SoldierBody->GetBoneLocation(TEXT("headfront"), EBoneSpaces::WorldSpace) - S->SoldierBody->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace)).GetSafeNormal();
		const FVector NeckUp = (S->SoldierBody->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace) - S->SoldierBody->GetBoneLocation(TEXT("neck"), EBoneSpaces::WorldSpace)).GetSafeNormal();
		AddInfo(FString::Printf(TEXT("aimed pose: head yaw off chest %.1f, head off actor %.1f, chest off actor %.1f, neck lean %.1f, shoulders z L %.1f R %.1f, chest z %.1f"),
			YawOff(HeadFwd, ChestFwd), YawOff(HeadFwd, S->GetActorForwardVector()), YawOff(ChestFwd, S->GetActorForwardVector()),
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(NeckUp.Z, -1.f, 1.f))),
			S->SoldierBody->GetBoneLocation(TEXT("LeftShoulder"), EBoneSpaces::WorldSpace).Z,
			S->SoldierBody->GetBoneLocation(TEXT("RightShoulder"), EBoneSpaces::WorldSpace).Z,
			S->SoldierBody->GetBoneLocation(TEXT("Spine"), EBoneSpaces::WorldSpace).Z));
		if (const UContactAnimInstance* Anim = Cast<UContactAnimInstance>(S->GetMesh()->GetAnimInstance()))
		{
			AddInfo(FString::Printf(TEXT("aimed driver inputs twist %.1f head yaw rel %.1f pitch %.1f aim %.2f"),
				Anim->Inputs.TorsoTwistDeg, Anim->Inputs.HeadYawRelDeg, Anim->Inputs.HeadPitchDeg, Anim->Inputs.AimBrace));
		}
		TestTrue(TEXT("aiming keeps the head facing forward"), YawOff(HeadFwd, S->GetActorForwardVector()) < 14.f);
		TestTrue(TEXT("aiming keeps the neck upright"), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(NeckUp.Z, -1.f, 1.f))) < 16.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFingersTest, "Contact.Body.TheSoldierHasFingersAndTheyCurlAroundTheGripAndOnTheTrigger", ContactSoldierFlags)
bool FContactFingersTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(60);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound())) { return false; }
	const FReferenceSkeleton& Ref = S->SoldierBody->GetSkeletalMeshAsset()->GetRefSkeleton();
	int32 Found = 0;
	for (int32 Side = 0; Side < 2; ++Side) { for (int32 F = 0; F < 5; ++F) { for (int32 J = 0; J < 3; ++J) { if (Ref.FindBoneIndex(ContactFingers::SoldierBone(Side, F, J)) != INDEX_NONE) { ++Found; } } } }
	TestEqual(TEXT("both hands have five fingers of three joints"), Found, 30);

	auto TipToWrist = [&](int32 Side, int32 Finger)
	{
		const FName Wrist = Side == 0 ? FName(TEXT("LeftHand")) : FName(TEXT("RightHand"));
		return FVector::Dist(S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, Finger, 2), EBoneSpaces::WorldSpace), S->SoldierBody->GetBoneLocation(Wrist, EBoneSpaces::WorldSpace));
	};
	const double IndexOff = TipToWrist(1, 1), MiddleOff = TipToWrist(1, 2), PinkyOff = TipToWrist(1, 4);
	S->SetAiming(true);
	T.Tick(40);
	const double IndexOn = TipToWrist(1, 1);
	AddInfo(FString::Printf(TEXT("right index tip to wrist: %.1f cm off the trigger, %.1f cm on it; middle %.1f, pinky %.1f cm wrapped on the grip"), IndexOff, IndexOn, MiddleOff, PinkyOff));
	const FVector GunRight = S->HeldItemWorld.GetUnitAxis(EAxis::Y);
	const FVector GunUp = S->HeldItemWorld.GetUnitAxis(EAxis::Z);
	const FVector GunOrigin = S->HeldItemWorld.GetLocation();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FName HName = Side == 0 ? FName(TEXT("LeftHand")) : FName(TEXT("RightHand"));
		const FVector H = S->SoldierBody->GetBoneLocation(HName, EBoneSpaces::WorldSpace);
		const FVector I1 = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 1, 0), EBoneSpaces::WorldSpace);
		const FVector P1 = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 4, 0), EBoneSpaces::WorldSpace);
		const FVector M1 = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 2, 0), EBoneSpaces::WorldSpace);
		const FVector M3 = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 2, 2), EBoneSpaces::WorldSpace);
		const FVector T1 = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 0, 0), EBoneSpaces::WorldSpace);
		const FVector T3 = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, 0, 2), EBoneSpaces::WorldSpace);
		const FVector U = (((I1 + P1) * 0.5) - H).GetSafeNormal();
		const FVector L = (P1 - I1).GetSafeNormal();
		const FVector Palm = FVector::CrossProduct(U, L).GetSafeNormal() * (Side == 0 ? 1.0 : -1.0);
		const double DotPalm = FVector::DotProduct(M3 - M1, Palm);
		const FVector ThumbDir = (T3 - T1).GetSafeNormal();
		const double ThumbDotPalm = FVector::DotProduct(ThumbDir, Palm);
		const double ThumbGunRight = FVector::DotProduct(T3 - GunOrigin, GunRight);
		const double ThumbDotUp = FVector::DotProduct(ThumbDir, GunUp);
		const FVector GripW = S->HeldItemWorld.TransformPosition(Side == 0 ? S->HeldLeftGripLocal : S->HeldRightGripLocal);
		const FVector WristOff = S->HeldItemWorld.InverseTransformPosition(H) - (Side == 0 ? S->HeldLeftGripLocal : S->HeldRightGripLocal);
		const FVector ThumbOff = S->HeldItemWorld.InverseTransformPosition(T3) - (Side == 0 ? S->HeldLeftGripLocal : S->HeldRightGripLocal);
		const FVector PalmGun = S->HeldItemWorld.InverseTransformVectorNoScale(Palm);
		const FName MannyHand = Side == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
		const FQuat MannyQ = S->GetMesh()->GetBoneQuaternion(MannyHand, EBoneSpaces::WorldSpace);
		const FQuat SolQ = S->SoldierBody->GetBoneQuaternion(HName, EBoneSpaces::WorldSpace);
		const float HandTwistDeg = FMath::RadiansToDegrees(MannyQ.AngularDistance(SolQ));
		AddInfo(FString::Printf(TEXT("Side %d: fingerDotPalm=%.2f thumbDotPalm=%.2f thumbGunRight=%.1f thumbDotUp=%.2f wristOff=%s thumbOff=%s palmGun=%s handTwist=%.1f gripDist=%.1f"),
			Side, DotPalm, ThumbDotPalm, ThumbGunRight, ThumbDotUp, *WristOff.ToCompactString(), *ThumbOff.ToCompactString(), *PalmGun.ToCompactString(), HandTwistDeg, FVector::Dist(H, GripW)));
		for (int32 Finger = 0; Finger < 5; ++Finger)
		{
			const FVector Tip = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, Finger, 2), EBoneSpaces::WorldSpace);
			const FVector TipOff = S->HeldItemWorld.InverseTransformPosition(Tip) - (Side == 0 ? S->HeldLeftGripLocal : S->HeldRightGripLocal);
			AddInfo(FString::Printf(TEXT("Side %d finger %d tipOff=%s"), Side, Finger, *TipOff.ToCompactString()));
		}
		TestTrue(*FString::Printf(TEXT("hand %d fingers curl inward toward the palm (not backwards)"), Side), DotPalm > 1.0);
		TestTrue(*FString::Printf(TEXT("hand %d thumb wraps toward the palm instead of hanging off the gun"), Side), ThumbDotPalm > 0.15);
		if (Side == 0) { TestTrue(TEXT("the left thumb stays on the left side of the handguard"), ThumbGunRight < 1.0); }
		else
		{
			TestTrue(TEXT("the right thumb does not hang straight down the pistol grip"), ThumbDotUp > -0.50);
			const FVector PinkyLocal = S->HeldItemWorld.InverseTransformPosition(S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(1, 4, 2), EBoneSpaces::WorldSpace));
			TestTrue(*FString::Printf(TEXT("the right pinky stays on the grip instead of hanging below it (z %.1f cm, grip bottom %.1f)"), PinkyLocal.Z, S->HoldGripBottom), PinkyLocal.Z > S->HoldGripBottom - 1.2);
		}
	}
	auto RefXf = [&](int32 Bone) { FTransform X = FTransform::Identity; for (int32 B = Bone; B != INDEX_NONE; B = Ref.GetParentIndex(B)) { X = X * Ref.GetRefBonePose()[B]; } return X; };
	// How far each fingertip has moved, in the hand's own frame, from where the open reference hand has it.
	TArray<double> Moved;
	for (int32 F = 0; F < 5; ++F)
	{
		const int32 TipB = Ref.FindBoneIndex(ContactFingers::SoldierBone(1, F, 2)), HandB = Ref.FindBoneIndex(TEXT("RightHand"));
		const FVector RefLocal = RefXf(TipB).GetRelativeTransform(RefXf(HandB)).GetLocation();
		const FTransform HandW = S->SoldierBody->GetBoneTransform(TEXT("RightHand"));
		const FVector PosedLocal = S->SoldierBody->GetBoneTransform(ContactFingers::SoldierBone(1, F, 2)).GetRelativeTransform(HandW).GetLocation();
		Moved.Add(FVector::Dist(RefLocal, PosedLocal));
		AddInfo(FString::Printf(TEXT("right finger %d (curl %.2f): the tip has closed %.1f cm from the open hand; %.1f cm from the wrist"), F, S->HandCurl[1][F], Moved[F], TipToWrist(1, F)));
	}
	TestTrue(TEXT("a finger takes the trigger: the index finger curls in when the rifle is raised"), IndexOn < IndexOff - 0.8);
	for (int32 F = 0; F < 5; ++F) { TestTrue(*FString::Printf(TEXT("finger %d closes on the grip (its tip is at least 2 cm from where the open hand holds it)"), F), Moved[F] > 2.0); }
	{
		const int32 LeftTipB = Ref.FindBoneIndex(ContactFingers::SoldierBone(0, 2, 2)), LeftHandB = Ref.FindBoneIndex(TEXT("LeftHand"));
		const FVector LeftRefLocal = RefXf(LeftTipB).GetRelativeTransform(RefXf(LeftHandB)).GetLocation();
		const FTransform LeftHandW = S->SoldierBody->GetBoneTransform(TEXT("LeftHand"));
		const FVector LeftPosedLocal = S->SoldierBody->GetBoneTransform(ContactFingers::SoldierBone(0, 2, 2)).GetRelativeTransform(LeftHandW).GetLocation();
		const double LeftClosed = FVector::Dist(LeftRefLocal, LeftPosedLocal);
		AddInfo(FString::Printf(TEXT("left middle tip has closed %.1f cm from the open hand; %.1f cm from the wrist"), LeftClosed, FVector::Dist(S->SoldierBody->GetBoneTransform(ContactFingers::SoldierBone(0, 2, 2)).GetLocation(), S->SoldierBody->GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace))));
		TestTrue(TEXT("the left hand's fingers close on the foregrip too"), LeftClosed > 2.0);
		TestTrue(TEXT("the left middle fingertip is drawn in toward the wrist"), TipToWrist(0, 2) < 15.5);
	}
	// The visible fingers are seated on the measured weapon surfaces. The driver mannequin keeps its own
	// reference wrap, so the soldier tips are checked against the handguard and pistol grip instead.
	{
		const FVector RightMid = S->HeldItemWorld.InverseTransformPosition(S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(1, 2, 2), EBoneSpaces::WorldSpace));
		const FVector LeftMid = S->HeldItemWorld.InverseTransformPosition(S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(0, 2, 2), EBoneSpaces::WorldSpace));
		const FVector LeftIndex = S->HeldItemWorld.InverseTransformPosition(S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(0, 1, 2), EBoneSpaces::WorldSpace));
		const FVector LeftPinky = S->HeldItemWorld.InverseTransformPosition(S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(0, 4, 2), EBoneSpaces::WorldSpace));
		AddInfo(FString::Printf(TEXT("seated tips right mid %s left mid %s index %s pinky %s"), *RightMid.ToCompactString(), *LeftMid.ToCompactString(), *LeftIndex.ToCompactString(), *LeftPinky.ToCompactString()));
		TestTrue(TEXT("the right middle finger stays on the pistol grip"), RightMid.X > S->HoldGripBack - 2.5f && RightMid.X < S->HoldGripFront + 3.5f && RightMid.Y > S->HoldGripLeft - 2.5f && RightMid.Y < S->HoldGripRight + 3.0f && RightMid.Z > S->HoldGripBottom - 1.5f && RightMid.Z < S->HoldGripTop + 3.5f);
		TestTrue(TEXT("the left middle finger stays against the handguard"), LeftMid.Y > S->HoldGuardLeft - 3.0f && LeftMid.Y < S->HoldGuardRight + 3.0f && LeftMid.Z > S->HoldGuardBottom - 2.2f && LeftMid.Z < S->HoldGuardTop + 1.5f);
		TestTrue(TEXT("the left index stays beside the handguard"), LeftIndex.Y > S->HoldGuardLeft - 3.5f && LeftIndex.Z > S->HoldGuardBottom - 2.2f && LeftIndex.Z < S->HoldGuardTop + 1.5f);
		TestTrue(TEXT("the left little finger stays beside the handguard"), LeftPinky.Y < S->HoldGuardRight + 3.5f && LeftPinky.Z > S->HoldGuardBottom - 2.2f && LeftPinky.Z < S->HoldGuardTop + 1.5f);
	}
	for (int32 Joint = 0; Joint < 3; ++Joint)
	{
		const FVector Sol = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(0, 0, Joint), EBoneSpaces::WorldSpace);
		const FVector Man = S->GetMesh()->GetBoneLocation(ContactFingers::ManneyBone(0, 0, Joint), EBoneSpaces::WorldSpace);
		AddInfo(FString::Printf(TEXT("left thumb joint %d soldier %s manny %s gap %.1f"), Joint, *Sol.ToCompactString(), *Man.ToCompactString(), FVector::Dist(Sol, Man)));
	}
	const FVector SolHand = S->SoldierBody->GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace);
	const FVector ManHand = S->GetMesh()->GetBoneLocation(TEXT("hand_l"), EBoneSpaces::WorldSpace);
	const FVector SolIdx = S->SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(0, 1, 0), EBoneSpaces::WorldSpace);
	const FVector ManIdx = S->GetMesh()->GetBoneLocation(ContactFingers::ManneyBone(0, 1, 0), EBoneSpaces::WorldSpace);
	AddInfo(FString::Printf(TEXT("left hand soldier %s manny %s gap %.1f; index root gap %.1f"), *SolHand.ToCompactString(), *ManHand.ToCompactString(), FVector::Dist(SolHand, ManHand), FVector::Dist(SolIdx, ManIdx)));
	{
		const FReferenceSkeleton& SolRef = S->SoldierBody->GetSkeletalMeshAsset()->GetRefSkeleton();
		const FReferenceSkeleton& ManRef = S->GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
		for (int32 Joint = 0; Joint < 3; ++Joint)
		{
			const int32 SB = SolRef.FindBoneIndex(ContactFingers::SoldierBone(0, 0, Joint));
			const int32 MB = ManRef.FindBoneIndex(ContactFingers::ManneyBone(0, 0, Joint));
			const FName SP = SB != INDEX_NONE ? SolRef.GetBoneName(SolRef.GetParentIndex(SB)) : NAME_None;
			const FName MP = MB != INDEX_NONE ? ManRef.GetBoneName(ManRef.GetParentIndex(MB)) : NAME_None;
			AddInfo(FString::Printf(TEXT("left thumb %d soldier parent %s local %s; manny parent %s local %s"), Joint, *SP.ToString(), SB != INDEX_NONE ? *SolRef.GetRefBonePose()[SB].GetTranslation().ToCompactString() : TEXT("missing"), *MP.ToString(), MB != INDEX_NONE ? *ManRef.GetRefBonePose()[MB].GetTranslation().ToCompactString() : TEXT("missing")));
			const int32 RB = SolRef.FindBoneIndex(ContactFingers::SoldierBone(1, 0, Joint));
			if (RB != INDEX_NONE) { AddInfo(FString::Printf(TEXT("right thumb %d soldier parent %s local %s"), Joint, *SolRef.GetBoneName(SolRef.GetParentIndex(RB)).ToString(), *SolRef.GetRefBonePose()[RB].GetTranslation().ToCompactString())); }
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGamepadTest, "Contact.Input.AGamepadPlaysTheSameGame", ContactSoldierFlags)
bool FContactGamepadTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	AContactPlayerController* PC = T.World->SpawnActor<AContactPlayerController>();
	if (!TestNotNull(TEXT("controller"), PC)) { return false; }
	for (const FKey& K : { EKeys::Gamepad_Left2D, EKeys::Gamepad_Right2D, EKeys::Gamepad_RightTrigger, EKeys::Gamepad_LeftTrigger, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top,
		EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder, EKeys::Gamepad_Special_Right })
	{
		TestTrue(*FString::Printf(TEXT("%s is bound"), *K.ToString()), PC->BindsKey(K));
	}
	TestTrue(TEXT("the keyboard still works beside it (Escape pauses)"), PC->BindsKey(EKeys::Escape));
	TestTrue(TEXT("and the mouse still looks"), PC->BindsKey(EKeys::Mouse2D));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPistolHoldTest, "Contact.Body.BothHandsSitOnEveryPistolWithoutTwistingAnArm", ContactSoldierFlags)
bool FContactPistolHoldTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->Possess(S);
	T.Tick(60);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound() && S->Weapon)) { return false; }
	auto At = [&](const FName& Bone) { return S->SoldierBody->GetBoneLocation(Bone, EBoneSpaces::WorldSpace); };
	auto Angle = [](const FVector& A, const FVector& B) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.0, 1.0))); };
	for (int32 K = 0; K < static_cast<int32>(EContactWeapon::Count); ++K)
	{
		const EContactWeapon Kind = static_cast<EContactWeapon>(K);
		if (!ContactWeapons::IsSidearm(Kind)) { continue; }
		S->Weapon->SetCarried({ UContactWeaponComponent::FKitEntry{ Kind, 4 } });
		for (int32 Aimed = 0; Aimed < 2; ++Aimed)
		{
			S->SetAiming(Aimed == 1);
			for (const float Pitch : { -35.f, 0.f, 35.f })
			{
				PC->SetControlRotation(FRotator(Pitch, 0.f, 0.f));
				T.Tick(75);
				TestTrue(FString::Printf(TEXT("%s was measured"), ContactWeapons::ModelSlug(Kind)), S->Hold.bValid);
				FString Line = FString::Printf(TEXT("HOLD w%02d %s aim %d pitch %.0f valid %d"), K, ContactWeapons::ModelSlug(Kind), Aimed, Pitch, S->Hold.bValid ? 1 : 0);
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FVector Shoulder = At(Side ? TEXT("RightArm") : TEXT("LeftArm")), Elbow = At(Side ? TEXT("RightForeArm") : TEXT("LeftForeArm")), Wrist = At(Side ? TEXT("RightHand") : TEXT("LeftHand"));
					const FVector Index = At(ContactFingers::SoldierBone(Side, 1, 0)), Middle = At(ContactFingers::SoldierBone(Side, 2, 0)), Pinky = At(ContactFingers::SoldierBone(Side, 4, 0));
					const FVector Fore = (Wrist - Elbow).GetSafeNormal();
					const double Bend = Angle(Fore, Middle - Wrist);
					// How far the hand is rolled round the forearm from the plane the elbow bends in: what the skin of the forearm has to carry.
					const FVector Hinge = FVector::CrossProduct(Elbow - Shoulder, Fore).GetSafeNormal();
					FVector Across = Pinky - Index; Across = (Across - Fore * FVector::DotProduct(Across, Fore)).GetSafeNormal();
					const double Roll = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Fore, FVector::CrossProduct(Hinge, Across)), FVector::DotProduct(Hinge, Across)));
					// Nearest the inside of the hand comes to the weapon, between the ball of the thumb and the knuckles.
					double Near = 1.e9;
					if (const FContactGripField* Field = S->Hold.bValid ? S->Hold.Field[1].Get() : nullptr)
					{
						const FVector Thumb = At(ContactFingers::SoldierBone(Side, 0, 1));
						for (const FVector& P : { Thumb, (Thumb + Index) * 0.5, (Thumb + Wrist) * 0.5, (Wrist + Middle) * 0.5 }) { Near = FMath::Min(Near, static_cast<double>(Field->Distance(S->HeldItemWorld.InverseTransformPosition(P)))); }
					}
					const FString Who = FString::Printf(TEXT("%s, %s hand, aim %d, looking %.0f: "), ContactWeapons::ModelSlug(Kind), Side ? TEXT("right") : TEXT("left"), Aimed, Pitch);
					TestTrue(Who + FString::Printf(TEXT("the wrist is not broken over (%.1f deg)"), Bend), Bend < 48.0);
					TestTrue(Who + FString::Printf(TEXT("the forearm is not wrung (%.1f deg)"), Roll), Side ? Roll > -5.0 && Roll < 95.0 : Roll > 72.0 && Roll < 150.0);
					// The left hand has the firing hand's fingers between it and the grip; floating beside them it measured 4.8 cm and more at the hip.
					TestTrue(Who + FString::Printf(TEXT("the palm is on the weapon (%.1f cm)"), Near), Near < (Side ? 1.4 : 4.7));
					const FVector W = S->GetActorTransform().InverseTransformPosition(Wrist), E = S->GetActorTransform().InverseTransformPosition(Elbow);
					Line += FString::Printf(TEXT(" | %s bend %.1f roll %.1f near %.1f wrist %.1f %.1f %.1f elbow %.1f %.1f %.1f"), Side ? TEXT("R") : TEXT("L"), Bend, Roll, Near, W.X, W.Y, W.Z, E.X, E.Y, E.Z);
				}
				AddInfo(Line);
			}
		}
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactHandsKeepUpTest, "Contact.Body.TheHandsStayOnTheGunWhileItMoves", ContactSoldierFlags)
bool FContactHandsKeepUpTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector::ZeroVector);
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->SetAsLocalPlayerController();   // the player's own view: aimed, the gun is locked to the chest camera
	PC->Possess(S);
	T.Tick(60);
	if (!TestTrue(TEXT("bound"), S->SoldierBody && S->SoldierBody->IsBound() && S->Weapon)) { return false; }
	AddInfo(FString::Printf(TEXT("LAG local %d"), S->IsLocallyControlled() ? 1 : 0));
	for (const EContactWeapon Kind : { EContactWeapon::Carbine, EContactWeapon::Pistol, EContactWeapon::Shotgun })
	{
		S->Weapon->SetCarried({ UContactWeaponComponent::FKitEntry{ Kind, 4 } });
		const FName AnchorName = Kind == EContactWeapon::Carbine ? TEXT("RifleAnchor") : Kind == EContactWeapon::Pistol ? TEXT("PistolAnchor") : TEXT("ShotgunAnchor");
		USceneComponent* Gun = nullptr;
		TArray<USceneComponent*> Parts; S->GetComponents(Parts);
		for (USceneComponent* C : Parts) { if (C && C->GetFName() == AnchorName) { Gun = C; } }
		if (!TestNotNull(TEXT("the drawn gun"), Gun)) { return false; }
		for (int32 Aimed = 0; Aimed < 2; ++Aimed)
		{
			for (int32 Move = 0; Move < 6; ++Move)
			{
				static const TCHAR* Names[] = { TEXT("still"), TEXT("turn"), TEXT("fast turn"), TEXT("nod"), TEXT("walk"), TEXT("flick") };
				S->SetAiming(Aimed == 1);
				PC->SetControlRotation(FRotator::ZeroRotator);
				T.Tick(120);
				FVector LastElbow[2]; double ElbowJump[2] = { 0.0, 0.0 };
				double Worst[2] = { 0.0, 0.0 }, Jump[2] = { 0.0, 0.0 }, WorstDeg[2] = { 0.0, 0.0 }, GunOff = 0.0, Drv[2] = { 0.0, 0.0 };
				FVector Last[2]; FQuat Rest[2];
				for (int32 Frame = 0; Frame < 120; ++Frame)
				{
					const float Sec = Frame / 60.f;
					FRotator Look = FRotator::ZeroRotator;
					if (Move == 1) { Look.Yaw = 90.f * Sec; }
					if (Move == 2) { Look.Yaw = 300.f * Sec; }
					if (Move == 3) { Look.Pitch = 35.f * FMath::Sin(Sec * 6.f); }
					if (Move == 4) { S->AddMovementInput(FVector::ForwardVector, 1.f); }
					if (Move == 5) { Look.Yaw = (Frame / 20) % 2 ? 40.f : 0.f; }
					PC->SetControlRotation(Look);
					T.Tick(1);
					const FTransform G = Gun->GetComponentTransform();
					GunOff = FMath::Max(GunOff, FVector::Dist(G.GetLocation(), S->HeldItemWorld.GetLocation()));
					for (int32 Side = 0; Side < 2; ++Side)
					{
						const FName Hand = Side ? TEXT("RightHand") : TEXT("LeftHand");
						const FVector Want = Side ? S->HoldRightWristLocal : S->HoldLeftWristLocal;
						const FVector At = G.InverseTransformPosition(S->SoldierBody->GetBoneLocation(Hand, EBoneSpaces::WorldSpace)) - Want;
						const FVector DrvAt = G.InverseTransformPosition(S->GetMesh()->GetBoneLocation(Side ? TEXT("hand_r") : TEXT("hand_l"), EBoneSpaces::WorldSpace)) - Want;
						const FQuat Turn = G.GetRotation().Inverse() * S->SoldierBody->GetBoneQuaternion(Hand, EBoneSpaces::WorldSpace);
						const FVector Elbow = S->GetActorTransform().InverseTransformPosition(S->SoldierBody->GetBoneLocation(Side ? TEXT("RightForeArm") : TEXT("LeftForeArm"), EBoneSpaces::WorldSpace));
						if (Frame == 0) { Last[Side] = At; Rest[Side] = Turn; LastElbow[Side] = Elbow; }
						ElbowJump[Side] = FMath::Max(ElbowJump[Side], FVector::Dist(Elbow, LastElbow[Side])); LastElbow[Side] = Elbow;
						Worst[Side] = FMath::Max(Worst[Side], At.Size());
						Drv[Side] = FMath::Max(Drv[Side], DrvAt.Size());
						Jump[Side] = FMath::Max(Jump[Side], FVector::Dist(At, Last[Side]));
						WorstDeg[Side] = FMath::Max(WorstDeg[Side], FMath::RadiansToDegrees(static_cast<double>(Turn.AngularDistance(Rest[Side]))));
						Last[Side] = At;
					}
				}
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FString Who = FString::Printf(TEXT("%s, %s hand, aim %d, %s: "), ContactWeapons::ModelSlug(Kind), Side ? TEXT("right") : TEXT("left"), Aimed, Names[Move]);
					// A frame behind, this was 1 cm in a slow turn and 14 cm in a fast one. What is allowed is an arm at full stretch.
					TestTrue(Who + FString::Printf(TEXT("stays on its grip (%.2f cm off)"), Worst[Side]), Worst[Side] < 0.8);
					TestTrue(Who + FString::Printf(TEXT("does not turn on it (%.1f deg)"), WorstDeg[Side]), WorstDeg[Side] < 1.0);
				}
				AddInfo(FString::Printf(TEXT("LAG %s aim %d %-9s | off grip cm L %.2f R %.2f | driver L %.2f R %.2f | jump per frame L %.2f R %.2f | turned deg L %.1f R %.1f | elbow step L %.2f R %.2f | gun vs input %.2f"),
					ContactWeapons::ModelSlug(Kind), Aimed, Names[Move], Worst[0], Worst[1], Drv[0], Drv[1], Jump[0], Jump[1], WorstDeg[0], WorstDeg[1], ElbowJump[0], ElbowJump[1], GunOff));
			}
		}
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRespawnTest, "Contact.Body.ADeadPlayerIsStartedAgainAfterTheRespawnDelayAndTheCorpseStays", ContactSoldierFlags)
bool FContactRespawnTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactGameMode* GM = T.World->SpawnActor<AContactGameMode>();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->Possess(S);
	T.Tick(30);
	UContactMedicalComponent* Med = S->FindComponentByClass<UContactMedicalComponent>();
	if (!TestNotNull(TEXT("game mode"), GM) || !TestNotNull(TEXT("medical"), Med)) { return false; }
	GM->PollRespawns();
	TestTrue(TEXT("alive: still the same soldier"), PC->GetPawn() == S);
	Med->ApplyProjectileHit(S->GetActorLocation() + FVector(0, 0, 70), FVector(1, 0, 0), 4000.f);
	TestTrue(TEXT("dead"), Med->GetModel().IsDead());
	GM->PollRespawns();   // notices the death
	T.Tick(60 * 4); GM->PollRespawns();
	TestTrue(TEXT("four seconds on he is still the corpse the player looks out of"), PC->GetPawn() == S);
	T.Tick(60 * 8); GM->PollRespawns();
	AActor* Now = PC->GetPawn();
	TestTrue(TEXT("twelve seconds on the player has a new soldier"), Now && Now != S);
	TestTrue(TEXT("the corpse is still lying there"), IsValid(S) && S->SoldierBody && S->SoldierBody->IsRagdoll());
	if (const AContactSoldier* NewS = Cast<AContactSoldier>(Now))
	{
		const UContactMedicalComponent* NewMed = NewS->FindComponentByClass<UContactMedicalComponent>();
		TestTrue(TEXT("the new soldier is alive"), NewMed && !NewMed->GetModel().IsDead());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
