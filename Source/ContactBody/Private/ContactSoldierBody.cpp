// CONTACT - ContactBody: the soldier you see, driven by the procedural mannequin pose (see ContactSoldierBody.h).

#include "ContactSoldierBody.h"
#include "ContactAnimInstance.h"
#include "ContactLog.h"
#include "Animation/AnimNodeBase.h"
#include "AnimationRuntime.h"
#include "Camera/CameraComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "ReferenceSkeleton.h"
#include "UObject/ConstructorHelpers.h"

const TArray<FContactRetargetPair>& ContactRetargetPairs()
{
	// Order matters: the first entry is the pelvis (the only bone that also moves), the rest are rotation copies.
	static const TArray<FContactRetargetPair> Pairs = []()
	{
	TArray<FContactRetargetPair> Out =
	{
		{ TEXT("Hips"), TEXT("pelvis") },
		{ TEXT("Spine"), TEXT("spine_01") },
		{ TEXT("Spine01"), TEXT("spine_02") },
		{ TEXT("Spine02"), TEXT("spine_03") },
		{ TEXT("neck"), TEXT("neck_01") },
		{ TEXT("Head"), TEXT("head") },
		{ TEXT("LeftShoulder"), TEXT("clavicle_l") },
		{ TEXT("LeftArm"), TEXT("upperarm_l") },
		{ TEXT("LeftForeArm"), TEXT("lowerarm_l") },
		{ TEXT("LeftHand"), TEXT("hand_l") },
		{ TEXT("RightShoulder"), TEXT("clavicle_r") },
		{ TEXT("RightArm"), TEXT("upperarm_r") },
		{ TEXT("RightForeArm"), TEXT("lowerarm_r") },
		{ TEXT("RightHand"), TEXT("hand_r") },
		{ TEXT("LeftUpLeg"), TEXT("thigh_l") },
		{ TEXT("LeftLeg"), TEXT("calf_l") },
		{ TEXT("LeftFoot"), TEXT("foot_l") },
		{ TEXT("LeftToeBase"), TEXT("ball_l") },
		{ TEXT("RightUpLeg"), TEXT("thigh_r") },
		{ TEXT("RightLeg"), TEXT("calf_r") },
		{ TEXT("RightFoot"), TEXT("foot_r") },
		{ TEXT("RightToeBase"), TEXT("ball_r") },
	};
	// Fingers: 15 per hand (thumb, index, middle, ring, pinky; three joints each), left hand first.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		for (int32 Finger = 0; Finger < 5; ++Finger)
		{
			for (int32 Joint = 0; Joint < 3; ++Joint) { Out.Add({ ContactFingers::SoldierBone(Side, Finger, Joint), ContactFingers::ManneyBone(Side, Finger, Joint) }); }
		}
	}
	return Out;
	}();
	return Pairs;
}

namespace
{
	// Pair indices into ContactRetargetPairs()
	enum EPair : int32
	{
		PHips = 0, PSpine, PSpine1, PSpine2, PNeck, PHead,
		PShoulderL, PArmL, PForeL, PHandL, PShoulderR, PArmR, PForeR, PHandR,
		PUpLegL, PLegL, PFootL, PToeL, PUpLegR, PLegR, PFootR, PToeR,
		PFingerFirst,
	};

	FQuat CSRotation(const FCompactPose& P, FCompactPoseBoneIndex B)
	{
		const FBoneContainer& BC = P.GetBoneContainer();
		FQuat Q = P[B].GetRotation();
		for (FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(B); Parent.GetInt() != INDEX_NONE; Parent = BC.GetParentBoneIndex(Parent)) { Q = P[Parent].GetRotation() * Q; }
		return Q;
	}

	FTransform CSTransform(const FCompactPose& P, FCompactPoseBoneIndex B)
	{
		const FBoneContainer& BC = P.GetBoneContainer();
		FTransform T = P[B];
		for (FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(B); Parent.GetInt() != INDEX_NONE; Parent = BC.GetParentBoneIndex(Parent)) { T = T * P[Parent]; }
		return T;
	}

	FQuat ParentCSRotation(const FCompactPose& P, FCompactPoseBoneIndex B)
	{
		const FCompactPoseBoneIndex Parent = P.GetBoneContainer().GetParentBoneIndex(B);
		return Parent.GetInt() == INDEX_NONE ? FQuat::Identity : CSRotation(P, Parent);
	}

	/** Rotates a bone (and everything below it) by a rotation expressed in component space. */
	void RotateBoneCS(FCompactPose& P, FCompactPoseBoneIndex B, const FQuat& DeltaCS)
	{
		const FQuat ParentCS = ParentCSRotation(P, B);
		P[B].SetRotation((ParentCS.Inverse() * DeltaCS * ParentCS * P[B].GetRotation()).GetNormalized());
	}

	/** Gives a bone an absolute component-space rotation. */
	void SetBoneRotationCS(FCompactPose& P, FCompactPoseBoneIndex B, const FQuat& TargetCS)
	{
		P[B].SetRotation((ParentCSRotation(P, B).Inverse() * TargetCS).GetNormalized());
	}

	/** Analytic two-bone IK in component space; the middle joint is steered along MidHintCS (a direction). */
	bool SolveLimb(FCompactPose& P, FCompactPoseBoneIndex Root, FCompactPoseBoneIndex Mid, FCompactPoseBoneIndex End, const FVector& Target, const FVector& MidHintCS)
	{
		if (Root.GetInt() == INDEX_NONE || Mid.GetInt() == INDEX_NONE || End.GetInt() == INDEX_NONE) { return false; }
		const FVector A = CSTransform(P, Root).GetLocation();
		const FVector B = CSTransform(P, Mid).GetLocation();
		const FVector C = CSTransform(P, End).GetLocation();
		const double L1 = (B - A).Size(), L2 = (C - B).Size();
		if (L1 < 1.0 || L2 < 1.0) { return false; }
		const FVector AT = Target - A;
		double D = AT.Size();
		D = FMath::Clamp(D, FMath::Abs(L1 - L2) + 1.0, (L1 + L2) * 0.9995);
		const FVector Dir = AT.GetSafeNormal();
		const FVector GoalClamped = A + Dir * D;
		const double Along = (L1 * L1 - L2 * L2 + D * D) / (2.0 * D);
		const double Height = FMath::Sqrt(FMath::Max(0.0, L1 * L1 - Along * Along));
		FVector Pole = MidHintCS - Dir * FVector::DotProduct(MidHintCS, Dir);
		if (Pole.SizeSquared() < 1e-6) { Pole = (B - A) - Dir * FVector::DotProduct(B - A, Dir); }
		Pole.Normalize();
		const FVector NewMid = A + Dir * Along + Pole * Height;
		RotateBoneCS(P, Root, FQuat::FindBetweenNormals((B - A).GetSafeNormal(), (NewMid - A).GetSafeNormal()));
		const FVector EndNow = CSTransform(P, End).GetLocation();
		RotateBoneCS(P, Mid, FQuat::FindBetweenNormals((EndNow - NewMid).GetSafeNormal(), (GoalClamped - NewMid).GetSafeNormal()));
		return true;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Proxy
// ---------------------------------------------------------------------------------------------------------------------

void FContactRetargetProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	if (const UContactRetargetAnimInstance* I = Cast<UContactRetargetAnimInstance>(InAnimInstance))
	{
		USkeletalMeshComponent* Drv = I->Driver.Get();
		In.bValid = false;
		if (Drv && Drv->GetSkeletalMeshAsset() && I->DriverRefCS.Num() > 0)
		{
			const TArray<FTransform>& CS = Drv->GetComponentSpaceTransforms();
			if (CS.Num() == I->DriverRefCS.Num())
			{
				In.DriverCS = CS;
				In.DriverToWorld = Drv->GetComponentTransform();
				In.bValid = true;
				const UContactAnimInstance* DriverAnim = Cast<UContactAnimInstance>(Drv->GetAnimInstance());
				In.bArmsOnItem = DriverAnim && DriverAnim->Inputs.bHasHeldItem;
			}
		}
		DriverRefCS = I->DriverRefCS;
		PairDriver = I->PairDriver;
		HandFrameQ[0] = I->HandFrameQ[0]; HandFrameQ[1] = I->HandFrameQ[1];
	}
}

bool FContactRetargetProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();
	if (!In.bValid || PairDriver.Num() != ContactRetargetPairs().Num()) { return true; }
	const FBoneContainer& BC = Output.Pose.GetBoneContainer();
	FCompactPose& Pose = Output.Pose;
	const int32 N = Pose.GetNumBones();
	const TArray<FContactRetargetPair>& Pairs = ContactRetargetPairs();

	if (BC.GetSerialNumber() != CachedSerial)
	{
		CachedSerial = BC.GetSerialNumber();
		RefCS.SetNum(N);
		PairCompact.Init(INDEX_NONE, Pairs.Num());
		PairOfCompact.Init(INDEX_NONE, N);
		for (int32 i = 0; i < N; ++i)
		{
			const FCompactPoseBoneIndex Idx(i);
			const FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(Idx);
			RefCS[i] = BC.GetRefPoseTransform(Idx) * (Parent.GetInt() == INDEX_NONE ? FTransform::Identity : RefCS[Parent.GetInt()]);
		}
		for (int32 p = 0; p < Pairs.Num(); ++p)
		{
			const int32 MeshIndex = BC.GetPoseBoneIndexForBoneName(Pairs[p].Soldier);
			if (MeshIndex == INDEX_NONE) { continue; }
			const FCompactPoseBoneIndex C = BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
			if (C.GetInt() != INDEX_NONE && PairDriver[p] != INDEX_NONE) { PairCompact[p] = C.GetInt(); PairOfCompact[C.GetInt()] = p; }
		}
	}

	const FQuat DrvRot = In.DriverToWorld.GetRotation();
	const FTransform SolToWorld = GetComponentTransform();
	const FQuat SolRot = SolToWorld.GetRotation();
	auto DriverWorld = [&](int32 PairIdx) { return In.DriverToWorld.TransformPosition(In.DriverCS[PairDriver[PairIdx]].GetLocation()); };
	auto SoldierRefHeight = [&](int32 PairIdx) { return PairCompact[PairIdx] == INDEX_NONE ? 0.f : static_cast<float>(RefCS[PairCompact[PairIdx]].GetLocation().Z); };
	auto DriverRefHeight = [&](int32 PairIdx) { return static_cast<float>(DriverRefCS[PairDriver[PairIdx]].GetLocation().Z); };
	// The rotation the soldier bone should have (component space) so that it has turned by as much as the driver bone has since the reference pose.
	auto TargetRotationCS = [&](int32 PairIdx) -> FQuat
	{
		const int32 D = PairDriver[PairIdx];
		if (PairIdx >= PFingerFirst)
		{
			// A finger's curl is what it does on top of the hand's own turn. That is measured in the hand's frame on the mannequin, carried over to the
			// soldier hand's frame (the two hands do not point exactly the same way), and put back on the soldier's hand.
			const int32 Side = (PairIdx - PFingerFirst) / 15;
			const int32 HD = PairDriver[Side == 0 ? PHandL : PHandR];
			const FQuat FingerDelta = DrvRot * (In.DriverCS[D].GetRotation() * DriverRefCS[D].GetRotation().Inverse()) * DrvRot.Inverse();
			const FQuat HandDelta = DrvRot * (In.DriverCS[HD].GetRotation() * DriverRefCS[HD].GetRotation().Inverse()) * DrvRot.Inverse();
			const FQuat Curl = HandDelta.Inverse() * FingerDelta;
			const FQuat Q = HandFrameQ[Side];
			const FQuat SoldierDelta = HandDelta * (Q * Curl * Q.Inverse());
			return (SolRot.Inverse() * SoldierDelta * SolRot * RefCS[PairCompact[PairIdx]].GetRotation()).GetNormalized();
		}
		const FQuat DeltaDriverCS = In.DriverCS[D].GetRotation() * DriverRefCS[D].GetRotation().Inverse();
		const FQuat DeltaWorld = DrvRot * DeltaDriverCS * DrvRot.Inverse();
		return (SolRot.Inverse() * DeltaWorld * SolRot * RefCS[PairCompact[PairIdx]].GetRotation()).GetNormalized();
	};

	// ---- 1. every mapped bone takes the driver's rotation change; the pelvis also takes its movement ----
	// How much longer or shorter the soldier's legs are than the mannequin's scales the pelvis' vertical travel (a crouch drops both by the same fraction).
	const float HipScale = (PairCompact[PHips] != INDEX_NONE && DriverRefHeight(PHips) > 10.f) ? FMath::Clamp(SoldierRefHeight(PHips) / DriverRefHeight(PHips), 0.7f, 1.4f) : 1.f;
	Scratch.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		const FCompactPoseBoneIndex Idx(i);
		const int32 ParentI = BC.GetParentBoneIndex(Idx).GetInt();
		const FTransform ParentCS = ParentI == INDEX_NONE ? FTransform::Identity : Scratch[ParentI];
		FTransform Local = Pose[Idx];
		const int32 P = PairOfCompact[i];
		if (P != INDEX_NONE)
		{
			Local.SetRotation((ParentCS.GetRotation().Inverse() * TargetRotationCS(P)).GetNormalized());
			if (P == PHips)
			{
				const int32 D = PairDriver[P];
				const FVector DeltaWorld = DrvRot.RotateVector(In.DriverCS[D].GetLocation() - DriverRefCS[D].GetLocation());
				const FVector TargetCS = RefCS[i].GetLocation() + SolRot.UnrotateVector(DeltaWorld) * HipScale;
				Local.SetTranslation(ParentCS.GetRotation().UnrotateVector(TargetCS - ParentCS.GetLocation()));
			}
		}
		Pose[Idx] = Local;
		Scratch[i] = Local * ParentCS;
	}

	// ---- 2. the limbs, solved to where the driver's ankles and wrists are ----
	auto Compact = [&](int32 PairIdx) { return PairCompact[PairIdx] == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : FCompactPoseBoneIndex(PairCompact[PairIdx]); };
	auto Limb = [&](int32 PRoot, int32 PMid, int32 PEnd, int32 PTip, const FVector& EndOffsetWorld, float& ErrorOut)
	{
		ErrorOut = 0.f;
		if (PairCompact[PRoot] == INDEX_NONE || PairCompact[PMid] == INDEX_NONE || PairCompact[PEnd] == INDEX_NONE) { return; }
		const FVector EndWorld = DriverWorld(PEnd) + EndOffsetWorld;
		const FVector Target = SolToWorld.InverseTransformPosition(EndWorld);
		const FVector Hint = SolRot.UnrotateVector(DriverWorld(PMid) - DriverWorld(PRoot));
		SolveLimb(Pose, Compact(PRoot), Compact(PMid), Compact(PEnd), Target, Hint);
		ErrorOut = static_cast<float>(FVector::Dist(CSTransform(Pose, Compact(PEnd)).GetLocation(), Target));
		// the hand / foot (and toes) take the driver's orientation, which carries the grip angle and the slope of the ground
		SetBoneRotationCS(Pose, Compact(PEnd), TargetRotationCS(PEnd));
		if (PTip != INDEX_NONE && PairCompact[PTip] != INDEX_NONE) { SetBoneRotationCS(Pose, Compact(PTip), TargetRotationCS(PTip)); }
	};
	// Soles: the soldier's ankle sits a different height above its sole than the mannequin's does.
	const FVector SoleOffset(0.f, 0.f, (PairCompact[PFootL] == INDEX_NONE ? 0.f : SoldierRefHeight(PFootL)) - (PairDriver[PFootL] == INDEX_NONE ? 0.f : DriverRefHeight(PFootL)));
	Limb(PUpLegL, PLegL, PFootL, PToeL, SoleOffset, LastFootErrorCm[0]);
	Limb(PUpLegR, PLegR, PFootR, PToeR, SoleOffset, LastFootErrorCm[1]);
	if (In.bArmsOnItem)
	{
		Limb(PArmL, PForeL, PHandL, INDEX_NONE, FVector::ZeroVector, LastHandErrorCm[0]);
		Limb(PArmR, PForeR, PHandR, INDEX_NONE, FVector::ZeroVector, LastHandErrorCm[1]);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Anim instance
// ---------------------------------------------------------------------------------------------------------------------

FAnimInstanceProxy* UContactRetargetAnimInstance::CreateAnimInstanceProxy()
{
	return new FContactRetargetProxy(this);
}

void UContactRetargetAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
}

const FContactRetargetProxy& UContactRetargetAnimInstance::GetRetargetProxy() const
{
	return const_cast<UContactRetargetAnimInstance*>(this)->GetProxyOnGameThread<FContactRetargetProxy>();
}

// ---------------------------------------------------------------------------------------------------------------------
// Component
// ---------------------------------------------------------------------------------------------------------------------

UContactSoldierBodyComponent::UContactSoldierBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	bEnableUpdateRateOptimizations = false;
	SetCastShadow(true);
}

namespace
{
	/** Reference pose of a skeletal mesh in component space, by mesh bone index. */
	TArray<FTransform> RefPoseComponentSpace(const FReferenceSkeleton& Ref)
	{
		TArray<FTransform> Out;
		Out.SetNum(Ref.GetNum());
		for (int32 B = 0; B < Ref.GetNum(); ++B)
		{
			const int32 Parent = Ref.GetParentIndex(B);
			Out[B] = Ref.GetRefBonePose()[B] * (Parent == INDEX_NONE ? FTransform::Identity : Out[Parent]);
		}
		return Out;
	}
}

bool UContactSoldierBodyComponent::BindDriver(USkeletalMeshComponent* InDriver)
{
	AActor* Owner = GetOwner();
	if (!InDriver || !Owner || Owner->GetNetMode() == NM_DedicatedServer) { return false; }
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, ContactBodyAssets::SoldierMesh);
	if (!Mesh || !InDriver->GetSkeletalMeshAsset())
	{
		UE_LOG(LogContact, Warning, TEXT("Contact: the soldier body asset is missing; the mannequin stays visible."));
		return false;
	}
	SetSkeletalMesh(Mesh);
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, ContactBodyAssets::SoldierMaterial))
	{
		for (int32 i = 0; i < GetNumMaterials(); ++i) { SetMaterial(i, M); }
	}
	DriverComp = InDriver;

	// Which way does the imported mesh face? The toes point forward of the ankle.
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const TArray<FTransform> SolCS = RefPoseComponentSpace(Ref);
	const int32 Foot = Ref.FindBoneIndex(TEXT("LeftFoot")), Toe = Ref.FindBoneIndex(TEXT("LeftToeBase")), HipL = Ref.FindBoneIndex(TEXT("LeftUpLeg")), HipR = Ref.FindBoneIndex(TEXT("RightUpLeg"));
	if (Foot != INDEX_NONE && Toe != INDEX_NONE && HipL != INDEX_NONE && HipR != INDEX_NONE)
	{
		// The hips are a clean lateral axis (the toes slope down and are a poor yaw reference). Left of the actor is -Y, so forward is that axis turned by +90 degrees.
		FVector Left = SolCS[HipL].GetLocation() - SolCS[HipR].GetLocation(); Left.Z = 0.0;
		FVector Fwd(-Left.Y, Left.X, 0.0);
		FVector Toes = SolCS[Toe].GetLocation() - SolCS[Foot].GetLocation(); Toes.Z = 0.0;
		bLeftIsLeft = FVector::DotProduct(Fwd, Toes) > 0.0;   // false: the mesh's "left" leg is on its right-hand side (mirrored naming)
		if (!bLeftIsLeft) { Fwd = -Fwd; UE_LOG(LogContact, Warning, TEXT("Contact: the soldier mesh's left leg is on the actor's right; facing taken from the toes.")); }
		FaceYawDeg = static_cast<float>(-FMath::RadiansToDegrees(FMath::Atan2(Fwd.Y, Fwd.X)));
	}
	SetRelativeRotation(FRotator(0.f, FaceYawDeg, 0.f));
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactLogBones")))
	{
		if (const UPhysicsAsset* PA = Mesh->GetPhysicsAsset())
		{
			UE_LOG(LogContact, Display, TEXT("SOLDIERPHYS %s: %d bodies, %d constraints"), *PA->GetName(), PA->SkeletalBodySetups.Num(), PA->ConstraintSetup.Num());
			for (const USkeletalBodySetup* BS : PA->SkeletalBodySetups)
			{
				if (!BS) { continue; }
				UE_LOG(LogContact, Display, TEXT("SOLDIERPHYS body %s caps %d sph %d box %d conv %d mass %.1f"), *BS->BoneName.ToString(), BS->AggGeom.SphylElems.Num(), BS->AggGeom.SphereElems.Num(), BS->AggGeom.BoxElems.Num(), BS->AggGeom.ConvexElems.Num(), BS->CalculateMass());
			}
		}
		else { UE_LOG(LogContact, Display, TEXT("SOLDIERPHYS none")); }
		for (int32 B = 0; B < Ref.GetNum(); ++B) { UE_LOG(LogContact, Display, TEXT("SOLDIERBONE %d %s parent %d cs(%.1f %.1f %.1f)"), B, *Ref.GetBoneName(B).ToString(), Ref.GetParentIndex(B), SolCS[B].GetLocation().X, SolCS[B].GetLocation().Y, SolCS[B].GetLocation().Z); }
		const FReferenceSkeleton& DR = InDriver->GetSkeletalMeshAsset()->GetRefSkeleton();
		const TArray<FTransform> DCS = RefPoseComponentSpace(DR);
		for (int32 B = 0; B < DR.GetNum(); ++B) { UE_LOG(LogContact, Display, TEXT("MANNYBONE %d %s parent %d cs(%.1f %.1f %.1f)"), B, *DR.GetBoneName(B).ToString(), DR.GetParentIndex(B), DCS[B].GetLocation().X, DCS[B].GetLocation().Y, DCS[B].GetLocation().Z); }
	}

	// The driver's reference pose and the mapping from the soldier's bones to the driver's.
	UContactRetargetAnimInstance* Anim = nullptr;
	SetAnimationMode(EAnimationMode::AnimationBlueprint);
	SetAnimInstanceClass(UContactRetargetAnimInstance::StaticClass());
	InitAnim(true);
	Anim = Cast<UContactRetargetAnimInstance>(GetAnimInstance());
	if (!Anim) { return false; }
	const FReferenceSkeleton& DriverRef = InDriver->GetSkeletalMeshAsset()->GetRefSkeleton();
	Anim->Driver = InDriver;
	Anim->DriverRefCS = RefPoseComponentSpace(DriverRef);
	Anim->PairDriver.Reset();
	int32 Missing = 0;
	for (const FContactRetargetPair& P : ContactRetargetPairs())
	{
		const int32 D = DriverRef.FindBoneIndex(P.Mannequin);
		if (D == INDEX_NONE || Ref.FindBoneIndex(P.Soldier) == INDEX_NONE) { ++Missing; UE_LOG(LogContact, Warning, TEXT("Contact: retarget %s <- %s is not available"), *P.Soldier.ToString(), *P.Mannequin.ToString()); }
		Anim->PairDriver.Add(Ref.FindBoneIndex(P.Soldier) == INDEX_NONE ? INDEX_NONE : D);
	}
	// Finger frames: the direction of the fingers and of the knuckle line, in each hand's reference pose, on both skeletons.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		auto Loc = [](const FReferenceSkeleton& R, const TArray<FTransform>& CS, FName N, FVector& Out) { const int32 I = R.FindBoneIndex(N); if (I == INDEX_NONE) { return false; } Out = CS[I].GetLocation(); return true; };
		FVector MHand, MIdx, MPinky, MMid, SHand, SIdx, SPinky, SMid;
		const TArray<FTransform> DCSRef = Anim->DriverRefCS;
		if (Loc(DriverRef, DCSRef, Side == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r")), MHand) && Loc(DriverRef, DCSRef, ContactFingers::ManneyBone(Side, 1, 0), MIdx) && Loc(DriverRef, DCSRef, ContactFingers::ManneyBone(Side, 4, 0), MPinky) && Loc(DriverRef, DCSRef, ContactFingers::ManneyBone(Side, 2, 2), MMid)
			&& Loc(Ref, SolCS, Side == 0 ? FName(TEXT("LeftHand")) : FName(TEXT("RightHand")), SHand) && Loc(Ref, SolCS, ContactFingers::SoldierBone(Side, 1, 0), SIdx) && Loc(Ref, SolCS, ContactFingers::SoldierBone(Side, 4, 0), SPinky) && Loc(Ref, SolCS, ContactFingers::SoldierBone(Side, 2, 2), SMid))
		{
			const FQuat FrameM = FRotationMatrix::MakeFromXY((MMid - MHand).GetSafeNormal(), (MPinky - MIdx).GetSafeNormal()).ToQuat();
			const FQuat FrameS = FRotationMatrix::MakeFromXY((SMid - SHand).GetSafeNormal(), (SPinky - SIdx).GetSafeNormal()).ToQuat();
			Anim->HandFrameQ[Side] = (FrameS * FrameM.Inverse()).GetNormalized();
		}
	}
	AddTickPrerequisiteComponent(InDriver);   // the driver's pose for this frame is ready first
	bBound = true;
	// The mannequin keeps animating (invisibly): it is the pose source and the thing the face marker, hand targets and tests hang on.
	InDriver->SetVisibility(false, false);
	InDriver->SetCastShadow(false);
	UE_LOG(LogContact, Display, TEXT("CONTACT soldier body bound: face yaw %.1f deg, left-is-left %d, %d of %d bone pairs missing"), FaceYawDeg, bLeftIsLeft ? 1 : 0, Missing, ContactRetargetPairs().Num());
	return true;
}

void UContactSoldierBodyComponent::StartRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation, const FVector& InheritVelocityCmS)
{
	USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!bBound || !Drv || bRagdoll) { return; }
	if (!Drv->GetPhysicsAsset())
	{
		UE_LOG(LogContact, Warning, TEXT("Contact: the mannequin has no physics asset; %s cannot go limp."), *GetNameSafe(GetOwner()));
		return;
	}
	bRagdoll = true;
	BodyParentBeforeRagdoll = GetAttachParent();
	BodyRelBeforeRagdoll = GetRelativeTransform();
	DriverParentBeforeRagdoll = Drv->GetAttachParent();
	DriverRelBeforeRagdoll = Drv->GetRelativeTransform();

	SetOwnerSeesHeadAndArms(true);   // a body on the ground has its head and arms back, whoever was looking out of it
	// The soldier mesh rides on the mannequin from here on: the mannequin is what falls, and the retarget reads its pose in world space.
	AttachToComponent(Drv, FAttachmentTransformRules::KeepWorldTransform);
	Drv->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	if (HandsView) { HandsView->SetVisibility(false); }

	// A body in the world: it lies on the ground and on other things, not on the living (a standing person is not shoved by a corpse).
	Drv->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Drv->SetCollisionObjectType(ECC_PhysicsBody);
	Drv->SetCollisionResponseToAllChannels(ECR_Ignore);
	for (ECollisionChannel Ch : { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible })
	{
		Drv->SetCollisionResponseToChannel(Ch, ECR_Block);
	}
	Drv->bBlendPhysics = true;
	Drv->SetAllBodiesSimulatePhysics(true);
	Drv->SetSimulatePhysics(true);
	Drv->SetPhysicsBlendWeight(1.f);
	// A relaxed body is heavy and soft: flesh and clothing take the energy out of a fall quickly.
	Drv->SetLinearDamping(0.12f);
	Drv->SetAngularDamping(0.9f);
	Drv->WakeAllRigidBodies();
	Drv->SetAllPhysicsLinearVelocity(InheritVelocityCmS);
	if (!ImpulseCmKgS.IsNearlyZero())
	{
		const FName Bone = Drv->FindClosestBone(HitLocation);
		Drv->AddImpulseAtLocation(ImpulseCmKgS, HitLocation, Bone);
	}
	UE_LOG(LogContact, Display, TEXT("CONTACT ragdoll: %s goes limp at %s (%d bodies, impulse %.0f)"), *GetNameSafe(GetOwner()), *GetComponentLocation().ToString(), Drv->Bodies.Num(), ImpulseCmKgS.Size());
}

void UContactSoldierBodyComponent::PushRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation)
{
	USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!bRagdoll || !Drv || ImpulseCmKgS.IsNearlyZero()) { return; }
	Drv->AddImpulseAtLocation(ImpulseCmKgS, HitLocation, Drv->FindClosestBone(HitLocation));
}

void UContactSoldierBodyComponent::SetPull(int32 Slot, FName Bone, const FVector& Target, float Stiffness, float MaxAccel)
{
	if (Slot < 0 || Slot > 1) { return; }
	Pulls[Slot].bActive = true;
	Pulls[Slot].Bone = Bone;
	Pulls[Slot].Target = Target;
	Pulls[Slot].Stiffness = Stiffness;
	Pulls[Slot].MaxAccel = MaxAccel;
}

void UContactSoldierBodyComponent::ClearPulls()
{
	Pulls[0].bActive = false;
	Pulls[1].bActive = false;
}

void UContactSoldierBodyComponent::SetLeash(const FVector& Home, float FreeRadiusCm)
{
	Leash.bActive = true;
	Leash.Bone = TEXT("pelvis");
	Leash.Target = Home;
	Leash.Stiffness = 40.f;
	Leash.MaxAccel = FreeRadiusCm;   // (the free radius lives here: this slot is not a spring toward a point)
}

FVector UContactSoldierBodyComponent::GetBodyLocation() const
{
	const USkeletalMeshComponent* Drv = DriverComp.Get();
	if (bRagdoll && Drv) { return Drv->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace); }
	return GetComponentLocation();
}

void UContactSoldierBodyComponent::ApplyPulls(USkeletalMeshComponent* Drv)
{
	// A spring with critical damping: acceleration = k (target - position) - 2 sqrt(k) velocity, limited to MaxAccel.
	for (const FPull& P : Pulls)
	{
		if (!P.bActive) { continue; }
		const FVector Pos = Drv->GetBoneLocation(P.Bone, EBoneSpaces::WorldSpace);
		const FVector Vel = Drv->GetPhysicsLinearVelocity(P.Bone);
		FVector A = (P.Target - Pos) * P.Stiffness - Vel * (2.f * FMath::Sqrt(P.Stiffness));
		A = A.GetClampedToMaxSize(P.MaxAccel);
		Drv->AddForce(A, P.Bone, true);
	}
	if (Leash.bActive)
	{
		const FVector Pos = Drv->GetBoneLocation(Leash.Bone, EBoneSpaces::WorldSpace);
		FVector Off = Leash.Target - Pos;
		Off.Z = 0.0;
		const double Dist = Off.Size();
		if (Dist > Leash.MaxAccel)
		{
			FVector Vel = Drv->GetPhysicsLinearVelocity(Leash.Bone);
			Vel.Z = 0.0;
			const FVector A = (Off / Dist) * ((Dist - Leash.MaxAccel) * Leash.Stiffness) - Vel * (2.f * FMath::Sqrt(Leash.Stiffness));
			Drv->AddForce(A.GetClampedToMaxSize(2500.f), Leash.Bone, true);
		}
	}
}

void UContactSoldierBodyComponent::StopRagdoll()
{
	USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!bRagdoll || !Drv) { return; }
	ClearPulls();
	ClearLeash();
	Drv->SetSimulatePhysics(false);
	Drv->SetAllBodiesSimulatePhysics(false);
	Drv->SetPhysicsBlendWeight(0.f);
	Drv->bBlendPhysics = false;
	Drv->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (USceneComponent* P = DriverParentBeforeRagdoll.Get())
	{
		Drv->AttachToComponent(P, FAttachmentTransformRules::KeepRelativeTransform);
		Drv->SetRelativeTransform(DriverRelBeforeRagdoll);
	}
	if (USceneComponent* P = BodyParentBeforeRagdoll.Get())
	{
		AttachToComponent(P, FAttachmentTransformRules::KeepRelativeTransform);
		SetRelativeTransform(BodyRelBeforeRagdoll);
	}
	Drv->RefreshBoneTransforms();
	bRagdoll = false;
}

void UContactSoldierBodyComponent::PlaceOnFloor(float HalfHeight, float Hover)
{
	if (bRagdoll) { return; }
	SetRelativeLocation(FVector(0.f, 0.f, -(HalfHeight + Hover)));
}

void UContactSoldierBodyComponent::SetOwnerSeesHeadAndArms(bool bSees)
{
	if (!bBound) { return; }
	// Owner sees torso/arms/legs; head/neck only hide when bSees is false (FP default keeps the head).
	bOwnerNoSee = false;
	if (const USkeletalMesh* Asset = GetSkeletalMeshAsset())
	{
		const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
		for (int32 B = 0; B < Ref.GetNum(); ++B)
		{
			bool bHead = false;
			for (int32 P = B; P != INDEX_NONE && !bHead; P = Ref.GetParentIndex(P))
			{
				const FString N = Ref.GetBoneName(P).ToString();
				if (N.Equals(TEXT("Head"), ESearchCase::IgnoreCase) || N.Equals(TEXT("neck"), ESearchCase::IgnoreCase)) { bHead = true; }
			}
			const FName Bone = Ref.GetBoneName(B);
			if (!bSees && bHead) { HideBoneByName(Bone, PBO_None); }
			else { UnHideBoneByName(Bone); }
		}
	}
	else
	{
		if (bSees) { UnHideBoneByName(TEXT("Head")); UnHideBoneByName(TEXT("neck")); }
		else { HideBoneByName(TEXT("Head"), PBO_None); HideBoneByName(TEXT("neck"), PBO_None); }
	}
	// No separate hands mesh: the real arms/gloves are on this body. A second copy near the lens caused see-through sleeves.
	static const bool bAlways = FParse::Param(FCommandLine::Get(), TEXT("ContactHandsAlways"));
	if (bAlways) { EnsureHandsView(); }
	if (HandsView) { HandsView->SetVisibility(bAlways); }
}

void UContactSoldierBodyComponent::SetOwnerFirstPersonArmsHidden(bool bHideArms)
{
	if (!bBound) { return; }
	bOwnerNoSee = false;
	if (const USkeletalMesh* Asset = GetSkeletalMeshAsset())
	{
		const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
		for (int32 B = 0; B < Ref.GetNum(); ++B)
		{
			bool bArm = false;
			for (int32 P = B; P != INDEX_NONE && !bArm; P = Ref.GetParentIndex(P))
			{
				const FString N = Ref.GetBoneName(P).ToString();
				if (N.Equals(TEXT("LeftArm"), ESearchCase::IgnoreCase) || N.Equals(TEXT("RightArm"), ESearchCase::IgnoreCase)
					|| N.Equals(TEXT("LeftForeArm"), ESearchCase::IgnoreCase) || N.Equals(TEXT("RightForeArm"), ESearchCase::IgnoreCase)
					|| N.Equals(TEXT("LeftHand"), ESearchCase::IgnoreCase) || N.Equals(TEXT("RightHand"), ESearchCase::IgnoreCase)
					|| N.Equals(TEXT("upperarm_l"), ESearchCase::IgnoreCase) || N.Equals(TEXT("upperarm_r"), ESearchCase::IgnoreCase)
					|| N.Equals(TEXT("lowerarm_l"), ESearchCase::IgnoreCase) || N.Equals(TEXT("lowerarm_r"), ESearchCase::IgnoreCase)
					|| N.Equals(TEXT("hand_l"), ESearchCase::IgnoreCase) || N.Equals(TEXT("hand_r"), ESearchCase::IgnoreCase))
				{
					bArm = true;
				}
			}
			const FName Bone = Ref.GetBoneName(B);
			if (bHideArms && bArm) { HideBoneByName(Bone, PBO_None); }
			else if (bArm) { UnHideBoneByName(Bone); }
		}
	}
	static const bool bAlways = FParse::Param(FCommandLine::Get(), TEXT("ContactHandsAlways"));
	if (bAlways) { EnsureHandsView(); }
	if (HandsView) { HandsView->SetVisibility(bAlways); }
}

bool UContactSoldierBodyComponent::AreHandsShown() const
{
	return HandsView && HandsView->IsVisible();
}

void UContactSoldierBodyComponent::EnsureHandsView()
{
	if (HandsView || !bBound || !GetOwner()) { return; }
	UPoseableMeshComponent* V = NewObject<UPoseableMeshComponent>(GetOwner(), TEXT("FirstPersonHands"));
	V->SetupAttachment(this);
	V->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	V->SetGenerateOverlapEvents(false);
	V->SetCanEverAffectNavigation(false);
	V->SetCastShadow(false);
	V->SetOnlyOwnerSee(!FParse::Param(FCommandLine::Get(), TEXT("ContactHandsAll")));
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactHandsAlways"))) { V->SetRelativeLocation(FVector(0.f, 120.f, 0.f)); }   // dev: set the copy apart so it can be told from the body
	V->RegisterComponent();
	V->SetSkinnedAssetAndUpdate(GetSkeletalMeshAsset());
	// Keep only the hands/fingers — any forearm/sleeve near the chest lens shows its interior.
	if (const USkeletalMesh* Asset = Cast<USkeletalMesh>(V->GetSkinnedAsset()))
	{
		const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
		const bool bFull = FParse::Param(FCommandLine::Get(), TEXT("ContactHandsFull"));
		for (int32 B = 0; B < Ref.GetNum() && !bFull; ++B)
		{
			bool bHand = false;
			for (int32 P = B; P != INDEX_NONE && !bHand; P = Ref.GetParentIndex(P))
			{
				const FString N = Ref.GetBoneName(P).ToString();
				if (N.Equals(TEXT("LeftHand"), ESearchCase::IgnoreCase) || N.Equals(TEXT("RightHand"), ESearchCase::IgnoreCase)) { bHand = true; }
			}
			if (!bHand) { V->HideBoneByName(Ref.GetBoneName(B), PBO_None); }
		}
	}
	UMaterialInterface* Hands = LoadObject<UMaterialInterface>(nullptr, FParse::Param(FCommandLine::Get(), TEXT("ContactHandsOpaque")) ? ContactBodyAssets::SoldierMaterial : ContactBodyAssets::SoldierHandsMaterial);
	HandsMaterials.Reset();
	for (int32 i = 0; i < V->GetNumMaterials(); ++i)
	{
		if (!Hands) { break; }
		UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Hands, V);
		D->SetVectorParameterValue(TEXT("Tint"), LastTint);
		D->SetScalarParameterValue(TEXT("ClipRadius"), 19.f);   // wrist-to-fingertip; bone hide already dropped the sleeves
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactHandsFull"))) { D->SetScalarParameterValue(TEXT("ClipRadius"), 100000.f); }
		V->SetMaterial(i, D);
		HandsMaterials.Add(D);
	}
	HandsView = V;
}

void UContactSoldierBodyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bRagdoll && DriverComp.IsValid() && (HasPull() || Leash.bActive)) { ApplyPulls(DriverComp.Get()); }
	if (HandsView && HandsView->IsVisible() && HandsMaterials.Num() > 0)
	{
		HandsView->CopyPoseFromSkeletalComponent(this);
		// The mask keeps what is within reach of the wrists: the glove, the cuff and a little forearm.
		const FVector Off = HandsView->GetComponentLocation() - GetComponentLocation();   // zero, except when a dev flag sets the copy apart
		const FVector L = GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace) + Off, R = GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace) + Off;
		static bool bLogHands = FParse::Param(FCommandLine::Get(), TEXT("ContactLogHands"));
		static double NextLog = 0.0;
		if (bLogHands && GetWorld()->GetTimeSeconds() > NextLog)
		{
			NextLog = GetWorld()->GetTimeSeconds() + 2.0;
			UE_LOG(LogContact, Display, TEXT("CONTACT hands: wristL %s wristR %s camera-ish owner %s mats %d vis %d ownerSee %d"), *L.ToString(), *R.ToString(), *GetComponentLocation().ToString(), HandsMaterials.Num(), HandsView->IsVisible() ? 1 : 0, HandsView->bOnlyOwnerSee ? 1 : 0);
			UE_LOG(LogContact, Display, TEXT("CONTACT hands copy: main LeftHand %s copy LeftHand %s"), *L.ToString(), *(HandsView->GetBoneLocationByName(TEXT("LeftHand"), EBoneSpaces::WorldSpace) + Off).ToString());
			if (const UCameraComponent* Cam = GetOwner()->FindComponentByClass<UCameraComponent>())
			{
				UE_LOG(LogContact, Display, TEXT("CONTACT hands camera: loc %s fwd %s fov %.0f"), *Cam->GetComponentLocation().ToString(), *Cam->GetForwardVector().ToString(), Cam->FieldOfView);
			}
			UE_LOG(LogContact, Display, TEXT("CONTACT hands render: registered %d renderState %d leaderBones %d hiddenInGame %d bounds %s rad %.0f mainVis %d mainHidden %d mesh %s hv-loc %s main-bounds %s"), HandsView->IsRegistered() ? 1 : 0, HandsView->IsRenderStateCreated() ? 1 : 0, 0, HandsView->bHiddenInGame ? 1 : 0, *HandsView->Bounds.Origin.ToString(), HandsView->Bounds.SphereRadius, IsVisible() ? 1 : 0, bHiddenInGame ? 1 : 0, *GetNameSafe(HandsView->GetSkinnedAsset()), *HandsView->GetComponentLocation().ToString(), *Bounds.Origin.ToString());
		}
		for (UMaterialInstanceDynamic* D : HandsMaterials)
		{
			if (!D) { continue; }
			if (FParse::Param(FCommandLine::Get(), TEXT("ContactHandsAlways"))) { D->SetVectorParameterValue(TEXT("Tint"), FLinearColor(3.f, 0.2f, 0.2f)); }
			D->SetVectorParameterValue(TEXT("WristL"), FLinearColor(L.X, L.Y, L.Z, 1.f));
			D->SetVectorParameterValue(TEXT("WristR"), FLinearColor(R.X, R.Y, R.Z, 1.f));
		}
	}
}

void UContactSoldierBodyComponent::SetUniformTint(const FLinearColor& Tint)
{
	if (!bBound) { return; }
	LastTint = Tint;
	for (UMaterialInstanceDynamic* D : HandsMaterials) { if (D) { D->SetVectorParameterValue(TEXT("Tint"), Tint); } }
	for (int32 i = 0; i < GetNumMaterials(); ++i)
	{
		UMaterialInterface* M = GetMaterial(i);
		if (!M) { continue; }
		UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(M);
		if (!D) { D = UMaterialInstanceDynamic::Create(M, this); SetMaterial(i, D); }
		D->SetVectorParameterValue(TEXT("Tint"), Tint);
	}
}
