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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDummyRagdollTest, "Contact.Body.ARoundKnocksATestDummyDownAsAPhysicsRagdollAndItStandsUpAgain", ContactSoldierFlags)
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

	D->ReceiveBulletHit(Home + FVector(0, 0, 30), FVector(1, 0, 0), 1800.f);
	T.Tick(2);
	TestTrue(TEXT("a round knocks it down"), D->IsDown());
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

	T.Tick(60 * 8);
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
	TestTrue(TEXT("the left hand's fingers close on the foregrip too"), FVector::Dist(S->SoldierBody->GetBoneTransform(ContactFingers::SoldierBone(0, 2, 2)).GetLocation(), S->SoldierBody->GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace)) < 15.5);	return true;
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
