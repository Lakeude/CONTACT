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
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/ConstraintInstance.h"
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
		// This soldier's spine runs the other way from the names: Spine02 is the bone above the hips,
		// and Spine is the chest that the neck and both shoulders hang from. Map each one to the
		// mannequin bone at the same height, otherwise the chest follows the lower back and the neck
		// has to twist to put the head back on the driver.
		{ TEXT("Spine"), TEXT("spine_05") },
		{ TEXT("Spine01"), TEXT("spine_04") },
		{ TEXT("Spine02"), TEXT("spine_03") },
		// The soldier has one neck bone. The mannequin splits a look across neck_01 and neck_02,
		// so the soldier neck takes the upper bone and the collar does not stay behind the head.
		{ TEXT("neck"), TEXT("neck_02") },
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

	/** Frame whose X follows a bone and whose Y keeps a chosen side of that bone. */
	bool DirSideFrame(const FVector& Dir, const FVector& Side, FQuat& Out)
	{
		const FVector X = Dir.GetSafeNormal();
		FVector Y = Side - X * FVector::DotProduct(Side, X);
		if (X.IsNearlyZero() || !Y.Normalize()) { return false; }
		Out = FRotationMatrix::MakeFromXY(X, Y).ToQuat();
		return true;
	}

	/**
	 * Aims a bone along NowDir and rolls it so NowSide lands where the reference pose kept RefSide.
	 * Two-bone IK only swings, which leaves the elbow rolled around the arm.
	 */
	void AlignBoneRollCS(FCompactPose& P, FCompactPoseBoneIndex Bone, const FVector& NowDir, const FVector& NowSide,
		const FVector& RefDir, const FVector& RefSide, const FQuat& RefRotCS)
	{
		FQuat RefFrame, NowFrame;
		if (!DirSideFrame(RefDir, RefSide, RefFrame) || !DirSideFrame(NowDir, NowSide, NowFrame)) { return; }
		SetBoneRotationCS(P, Bone, (NowFrame * RefFrame.Inverse() * RefRotCS).GetNormalized());
	}

	/** Analytic two-bone IK in component space; the middle joint is steered along MidHintCS (a direction). */
	bool SolveLimb(FCompactPose& P, FCompactPoseBoneIndex Root, FCompactPoseBoneIndex Mid, FCompactPoseBoneIndex End, const FVector& Target, const FVector& MidHintCS, bool bAllowReachAssist = false)
	{
		if (Root.GetInt() == INDEX_NONE || Mid.GetInt() == INDEX_NONE || End.GetInt() == INDEX_NONE) { return false; }
		FVector A = CSTransform(P, Root).GetLocation();
		FVector B = CSTransform(P, Mid).GetLocation();
		const FVector C = CSTransform(P, End).GetLocation();
		const double L1 = (B - A).Size(), L2 = (C - B).Size();
		if (L1 < 1.0 || L2 < 1.0) { return false; }
		FVector AT = Target - A;
		double D = AT.Size();
		const double MaxReach = (L1 + L2) * 0.96;
		if (bAllowReachAssist && D > MaxReach)
		{
			const FVector ShiftCS = AT.GetSafeNormal() * FMath::Min(D - MaxReach, 36.0);
			P[Root].SetTranslation(P[Root].GetTranslation() + ParentCSRotation(P, Root).UnrotateVector(ShiftCS));
			A = CSTransform(P, Root).GetLocation();
			B = CSTransform(P, Mid).GetLocation();
			AT = Target - A;
			D = AT.Size();
		}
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

	/** The part of the weapon a hand closes on, in the weapon's own frame: a box that may lean back toward its foot. */
	struct FHoldSolid
	{
		FVector Min = FVector::ZeroVector, Max = FVector::ZeroVector;
		float Lean = 0.f, LeanFromZ = 0.f;

		/** Distance from its surface (negative inside). */
		double Distance(FVector P) const
		{
			P.X += Lean * FMath::Max(0.0, LeanFromZ - P.Z);
			const FVector Q = ((P - (Min + Max) * 0.5).GetAbs()) - (Max - Min) * 0.5;
			return Q.ComponentMax(FVector::ZeroVector).Size() + FMath::Min(Q.GetMax(), 0.0);
		}
	};

	/** The joints of a finger (and its tip) after each joint bends about one axis. */
	void CurlDigit(const FVector (&Open)[4], const FVector& Axis, float Deg0, float Deg1, float Deg2, FVector (&Out)[4])
	{
		const float Sum[3] = { Deg0, Deg0 + Deg1, Deg0 + Deg1 + Deg2 };
		Out[0] = Open[0];
		for (int32 J = 0; J < 3; ++J) { Out[J + 1] = Out[J] + FQuat(Axis, FMath::DegreesToRadians(Sum[J])).RotateVector(Open[J + 1] - Open[J]); }
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Proxy
// ---------------------------------------------------------------------------------------------------------------------

void FContactRetargetProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	PendingDt += DeltaSeconds;
	BlendDt += DeltaSeconds;
	if (const UContactRetargetAnimInstance* I = Cast<UContactRetargetAnimInstance>(InAnimInstance))
	{
		USkeletalMeshComponent* Drv = I->Driver.Get();
		In.bValid = false;
		In.bRagdoll = false;
		if (Drv && Drv->GetSkeletalMeshAsset() && I->DriverRefCS.Num() > 0)
		{
			const TArray<FTransform>& CS = Drv->GetComponentSpaceTransforms();
			if (CS.Num() == I->DriverRefCS.Num())
			{
				In.DriverCS = CS;
				In.DriverToWorld = Drv->GetComponentTransform();
				In.bValid = true;
				In.bRagdoll = Drv->IsSimulatingPhysics();
				const UContactSoldierBodyComponent* Body = Cast<UContactSoldierBodyComponent>(I->GetOwningComponent());
				if (Body)
				{
					In.bRagdoll = In.bRagdoll || Body->IsRagdoll();
					In.BlendSerial = Body->GetPoseBlendSerial();
					In.BlendSeconds = Body->GetPoseBlendSeconds();
				}
				In.DriverUprightRot = (Body && In.bRagdoll) ? Body->GetDriverUprightRot() : In.DriverToWorld.GetRotation();
				// While ragdolled, sample live Chaos body world transforms directly AND propagate them down to every
				// non-simulated child bone (e.g. intermediate spine, neck, clavicles, toes, fingers) so no bone can
				// stay stuck in its upright pre-death pose when the pelvis drops to the floor. Those keep the bend they had when he went limp.
				if (In.bRagdoll)
				{
					const int32 NumBones = In.DriverCS.Num();
					TBitArray<> bHasSim(false, NumBones);
					for (const FBodyInstance* BI : Drv->Bodies)
					{
						if (BI && BI->IsValidBodyInstance() && BI->InstanceBoneIndex != INDEX_NONE && BI->InstanceBoneIndex < NumBones)
						{
							In.DriverCS[BI->InstanceBoneIndex] = BI->GetUnrealWorldTransform().GetRelativeTransform(In.DriverToWorld);
							bHasSim[BI->InstanceBoneIndex] = true;
						}
					}
					const FReferenceSkeleton& DrvRef = Drv->GetSkeletalMeshAsset()->GetRefSkeleton();
					const TArray<FTransform>& RefPose = Body && Body->GetRagdollLocalPose().Num() == NumBones ? Body->GetRagdollLocalPose() : DrvRef.GetRefBonePose();
					for (int32 B = 1; B < NumBones && B < RefPose.Num(); ++B)
					{
						if (bHasSim[B]) { continue; }
						const int32 P = DrvRef.GetParentIndex(B);
						if (P != INDEX_NONE && P < NumBones)
						{
							In.DriverCS[B] = RefPose[B] * In.DriverCS[P];
						}
					}
				}
				const UContactAnimInstance* DriverAnim = Cast<UContactAnimInstance>(Drv->GetAnimInstance());
				In.bArmsOnItem = !In.bRagdoll && DriverAnim && DriverAnim->Inputs.bHasHeldItem;
				In.AimBrace = DriverAnim ? FMath::Clamp(DriverAnim->Inputs.AimBrace, 0.f, 1.f) : 0.f;
				In.bHasHoldSeat = false;
				In.bLeftHandOverride = false;
				In.bLeftHandHoldsMagazine = false;
				if (DriverAnim && In.bArmsOnItem)
				{
					In.HeldItemWorld = DriverAnim->Inputs.HeldItemWorld;
					In.HeldRightGripLocal = DriverAnim->Inputs.HeldRightGripLocal;
					In.HeldLeftGripLocal = DriverAnim->Inputs.HeldLeftGripLocal;
					In.bHasHoldSeat = DriverAnim->Inputs.bHasHoldSeat;
					In.bLeftHandOverride = DriverAnim->Inputs.bLeftHandOverride;
					In.bLeftHandHoldsMagazine = DriverAnim->Inputs.bLeftHandHoldsMagazine;
					In.LeftOverrideFingerWorld = DriverAnim->Inputs.LeftOverrideFingerWorld;
					In.LeftOverrideKnuckleWorld = DriverAnim->Inputs.LeftOverrideKnuckleWorld;
					In.HoldLeftFingerLocal = DriverAnim->Inputs.HoldLeftFingerLocal;
					In.HoldLeftKnuckleLocal = DriverAnim->Inputs.HoldLeftKnuckleLocal;
					In.HoldRightFingerLocal = DriverAnim->Inputs.HoldRightFingerLocal;
					In.HoldRightKnuckleLocal = DriverAnim->Inputs.HoldRightKnuckleLocal;
					In.HoldGuardLeft = DriverAnim->Inputs.HoldGuardLeft;
					In.HoldGuardRight = DriverAnim->Inputs.HoldGuardRight;
					In.HoldGuardBottom = DriverAnim->Inputs.HoldGuardBottom;
					In.HoldGuardTop = DriverAnim->Inputs.HoldGuardTop;
					In.HoldGripLeft = DriverAnim->Inputs.HoldGripLeft;
					In.HoldGripRight = DriverAnim->Inputs.HoldGripRight;
					In.HoldGripBack = DriverAnim->Inputs.HoldGripBack;
					In.HoldGripFront = DriverAnim->Inputs.HoldGripFront;
					In.HoldGripBottom = DriverAnim->Inputs.HoldGripBottom;
					In.HoldGripTop = DriverAnim->Inputs.HoldGripTop;
					In.Hold = DriverAnim->Inputs.Hold;
					FMemory::Memcpy(In.HandCurl, DriverAnim->Inputs.HandCurl, sizeof(In.HandCurl));
				}
			}
		}
		DriverRefCS = I->DriverRefCS;
		PairDriver = I->PairDriver;
		HandFrameQ[0] = I->HandFrameQ[0]; HandFrameQ[1] = I->HandFrameQ[1];
		for (int32 s = 0; s < 2; ++s)
		{
			MannyHandFrameCS[s] = I->MannyHandFrameCS[s];
			SoldierHandFrameCS[s] = I->SoldierHandFrameCS[s];
			HandPalmDiffCm[s] = I->HandPalmDiffCm[s];
			bHasHandFrame[s] = I->bHasHandFrame[s];
			for (int32 f = 0; f < 5; ++f)
			{
				MannyDistalLocal[s][f] = I->MannyDistalLocal[s][f];
				SoldierDistalLocal[s][f] = I->SoldierDistalLocal[s][f];
				for (int32 j = 0; j < 3; ++j) { FingerRestAlignCS[s][f][j] = I->FingerRestAlignCS[s][f][j]; }
			}
		}
	}
}

bool FContactRetargetProxy::Evaluate(FPoseContext& Output)
{
	const bool bDone = EvaluateTarget(Output);
	BlendFromLastPose(Output.Pose);
	return bDone;
}

void FContactRetargetProxy::BlendFromLastPose(FCompactPose& Pose)
{
	const float Dt = BlendDt;
	BlendDt = 0.f;
	const int32 N = Pose.GetNumBones();
	const int32 HipsI = PairCompact.IsValidIndex(PHips) ? PairCompact[PHips] : INDEX_NONE;
	if (!In.bValid || HipsI == INDEX_NONE || HipsI >= N) { return; }
	const FCompactPoseBoneIndex Hips(HipsI);
	const FTransform ToWorld = GetComponentTransform();
	FQuat HipsQ = ToWorld.GetRotation() * CSRotation(Pose, Hips);
	FVector HipsAt = ToWorld.TransformPosition(CSTransform(Pose, Hips).GetLocation());
	if (In.BlendSerial != SeenBlendSerial)
	{
		SeenBlendSerial = In.BlendSerial;
		bBlending = LastLocal.Num() == N;
		BlendLength = FMath::Max(In.BlendSeconds, 0.01f);
		HoldFrames = In.bRagdoll ? 1 : 4;     // the ragdoll is there at once; the mannequin needs its new inputs, and a frame to act on them
	}
	if (bBlending && LastLocal.Num() != N) { bBlending = false; }
	if (HoldFrames > 0)
	{
		if (Dt > 0.f) { --HoldFrames; }
		BlendAge = 0.f;
		if (bBlending)
		{
			// Measured afresh each time, so on these frames the body is drawn exactly as it was.
			BlendOffset.SetNum(N);
			for (int32 i = 0; i < N; ++i)
			{
				const FTransform& Now = Pose[FCompactPoseBoneIndex(i)];
				BlendOffset[i] = FTransform((LastLocal[i].GetRotation() * Now.GetRotation().Inverse()).GetNormalized(), LastLocal[i].GetTranslation() - Now.GetTranslation());
			}
			// The hips are compared in the world: the component itself moves when he changes over.
			HipsOffsetQ = (LastHipsQ * HipsQ.Inverse()).GetNormalized();
			HipsOffset = LastHipsAt - HipsAt;
		}
	}
	else { BlendAge += Dt; }
	if (bBlending && BlendOffset.Num() == N)
	{
		const float W = 1.f - FMath::SmoothStep(0.f, 1.f, FMath::Clamp(BlendAge / BlendLength, 0.f, 1.f));
		if (W <= 0.f) { bBlending = false; }
		else
		{
			for (int32 i = 0; i < N; ++i)
			{
				if (i == HipsI) { continue; }
				FTransform& Bone = Pose[FCompactPoseBoneIndex(i)];
				Bone.SetRotation((FQuat::Slerp(FQuat::Identity, BlendOffset[i].GetRotation(), W) * Bone.GetRotation()).GetNormalized());
				Bone.AddToTranslation(BlendOffset[i].GetTranslation() * W);
			}
			HipsQ = (FQuat::Slerp(FQuat::Identity, HipsOffsetQ, W) * HipsQ).GetNormalized();
			HipsAt += HipsOffset * W;
			const FCompactPoseBoneIndex Parent = Pose.GetBoneContainer().GetParentBoneIndex(Hips);
			const FTransform ParentCS = Parent.GetInt() == INDEX_NONE ? FTransform::Identity : CSTransform(Pose, Parent);
			Pose[Hips].SetTranslation(ParentCS.InverseTransformPosition(ToWorld.InverseTransformPosition(HipsAt)));
			SetBoneRotationCS(Pose, Hips, (ToWorld.GetRotation().Inverse() * HipsQ).GetNormalized());
		}
	}
	LastLocal.SetNum(N);
	for (int32 i = 0; i < N; ++i) { LastLocal[i] = Pose[FCompactPoseBoneIndex(i)]; }
	LastHipsQ = HipsQ;
	LastHipsAt = HipsAt;
}

bool FContactRetargetProxy::EvaluateTarget(FPoseContext& Output)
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
	FVector ActorRightW = FVector::RightVector;
	if (const USkeletalMeshComponent* MeshComp = GetSkelMeshComponent())
	{
		if (const AActor* Owner = MeshComp->GetOwner()) { ActorRightW = Owner->GetActorRightVector(); }
	}
	const FVector ActorRightCS = SolRot.UnrotateVector(ActorRightW).GetSafeNormal();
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
		const FQuat WorldD = DrvRot * In.DriverCS[D].GetRotation();
		const FQuat DeltaWorld = WorldD * (In.DriverUprightRot * DriverRefCS[D].GetRotation()).Inverse();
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
				FVector TargetCS;
				if (In.bRagdoll)
				{
					// Absolute world pelvis: delta-from-ref freezes when the soldier mesh is parented away from the sim root.
					TargetCS = SolToWorld.InverseTransformPosition(DriverWorld(P));
				}
				else
				{
					const int32 D = PairDriver[P];
					const FVector DeltaWorld = DrvRot.RotateVector(In.DriverCS[D].GetLocation() - DriverRefCS[D].GetLocation());
					TargetCS = RefCS[i].GetLocation() + SolRot.UnrotateVector(DeltaWorld) * HipScale;
				}
				Local.SetTranslation(ParentCS.GetRotation().UnrotateVector(TargetCS - ParentCS.GetLocation()));
			}
		}
		Pose[Idx] = Local;
		Scratch[i] = Local * ParentCS;
	}

	// ---- 2. the limbs, solved to where the driver's ankles and wrists are ----
	// While ragdolled, skip IK: solving limbs against a physics pose every frame re-excites the sim into a violent shake.
	LastFootErrorCm[0] = LastFootErrorCm[1] = LastHandErrorCm[0] = LastHandErrorCm[1] = 0.f;
	if (In.bRagdoll) { bHoldPrimed = false; return true; }

	auto Has = [&](int32 PairIdx) { return PairCompact[PairIdx] != INDEX_NONE; };
	auto Compact = [&](int32 PairIdx) { return FCompactPoseBoneIndex(PairCompact[PairIdx]); };
	auto Loc = [&](int32 PairIdx) { return CSTransform(Pose, Compact(PairIdx)).GetLocation(); };
	auto RefLoc = [&](int32 PairIdx) { return RefCS[PairCompact[PairIdx]].GetLocation(); };
	auto RefRot = [&](int32 PairIdx) { return RefCS[PairCompact[PairIdx]].GetRotation(); };
	/** How far a bone has turned from the reference pose, in component space. */
	auto Turn = [&](int32 PairIdx) { return (CSRotation(Pose, Compact(PairIdx)) * RefRot(PairIdx).Inverse()).GetNormalized(); };

	const FVector SoleOffset(0.f, 0.f, (Has(PFootL) ? SoldierRefHeight(PFootL) : 0.f) - (PairDriver[PFootL] == INDEX_NONE ? 0.f : DriverRefHeight(PFootL)));
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 PUp = Side == 0 ? PUpLegL : PUpLegR, PLow = Side == 0 ? PLegL : PLegR, PEnd = Side == 0 ? PFootL : PFootR, PTip = Side == 0 ? PToeL : PToeR;
		if (!Has(PUp) || !Has(PLow) || !Has(PEnd)) { continue; }
		const FVector Target = SolToWorld.InverseTransformPosition(DriverWorld(PEnd) + SoleOffset);
		SolveLimb(Pose, Compact(PUp), Compact(PLow), Compact(PEnd), Target, SolRot.UnrotateVector(DriverWorld(PLow) - DriverWorld(PUp)));
		LastFootErrorCm[Side] = static_cast<float>(FVector::Dist(Loc(PEnd), Target));
		SetBoneRotationCS(Pose, Compact(PEnd), TargetRotationCS(PEnd));
		if (Has(PTip)) { SetBoneRotationCS(Pose, Compact(PTip), TargetRotationCS(PTip)); }
	}

	// ---- 3. the neck shares the turn between the chest and the head, so neither the collar nor the jaw wrings ----
	if (Has(PSpine) && Has(PNeck) && Has(PHead))
	{
		const FQuat HeadCS = TargetRotationCS(PHead);
		const FQuat HeadTurn = (HeadCS * RefRot(PHead).Inverse()).GetNormalized();
		SetBoneRotationCS(Pose, Compact(PNeck), (FQuat::Slerp(Turn(PSpine), HeadTurn, 0.5f) * RefRot(PNeck)).GetNormalized());
		SetBoneRotationCS(Pose, Compact(PHead), HeadCS);
	}

	if (!In.bArmsOnItem || !Has(PSpine)) { bHoldPrimed = false; return true; }

	// ---- 4. the arms and hands on the weapon. One pass, outward from the chest: collarbone, elbow, forearm roll, hand, fingers ----
	const FQuat ItemRot = In.HeldItemWorld.GetRotation();
	const FVector UpCS = SolRot.UnrotateVector(FVector::UpVector);
	const FVector ForwardCS = FVector::CrossProduct(ActorRightCS, UpCS).GetSafeNormal();
	const float Aim = FMath::SmoothStep(0.f, 1.f, In.AimBrace);
	const float Follow = bHoldPrimed ? 1.f - FMath::Exp(-16.f * FMath::Max(PendingDt, 0.f)) : 1.f;   // regripping (magazine, radio, trigger) takes about a tenth of a second
	PendingDt = 0.f;

	for (int32 Side = 0; Side < 2; ++Side)
	{
		const bool bLeft = Side == 0;
		const int32 PClav = bLeft ? PShoulderL : PShoulderR, PArm = bLeft ? PArmL : PArmR, PFore = bLeft ? PForeL : PForeR, PHand = bLeft ? PHandL : PHandR;
		if (!Has(PClav) || !Has(PArm) || !Has(PFore) || !Has(PHand)) { continue; }
		FCompactPoseBoneIndex Digit[5][3] = {
			{ FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) },
			{ FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) }, { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) },
			{ FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) } };
		bool bFingers = true;
		for (int32 F = 0; F < 5; ++F)
		{
			for (int32 J = 0; J < 3; ++J)
			{
				const int32 P = PFingerFirst + Side * 15 + F * 3 + J;
				if (Has(P)) { Digit[F][J] = Compact(P); } else { bFingers = false; }
			}
		}

		// -- where the hand goes and which way it faces
		const FVector Target = SolToWorld.InverseTransformPosition(DriverWorld(PHand));
		const bool bOverride = bLeft && In.bLeftHandOverride;
		const bool bSeated = In.bHasHoldSeat && !bOverride && bFingers;
		const bool bTurned = bSeated || (bOverride && In.bLeftHandHoldsMagazine && bFingers);
		FQuat HandCS = TargetRotationCS(PHand);
		const FVector RefKnuckle = bFingers ? (RefCS[Digit[4][0].GetInt()].GetLocation() - RefCS[Digit[1][0].GetInt()].GetLocation()).GetSafeNormal() : FVector::ZeroVector;
		const FVector RefFinger = bFingers ? (RefCS[Digit[2][0].GetInt()].GetLocation() - RefLoc(PHand)).GetSafeNormal() : FVector::ZeroVector;
		if (bTurned)
		{
			const FVector FingerW = bOverride ? In.LeftOverrideFingerWorld : ItemRot.RotateVector(bLeft ? In.HoldLeftFingerLocal : In.HoldRightFingerLocal);
			const FVector KnuckleW = bOverride ? In.LeftOverrideKnuckleWorld : ItemRot.RotateVector(bLeft ? In.HoldLeftKnuckleLocal : In.HoldRightKnuckleLocal);
			FQuat Want, Rest;
			if (DirSideFrame(SolRot.UnrotateVector(FingerW), SolRot.UnrotateVector(KnuckleW), Want) && DirSideFrame(RefFinger, RefKnuckle, Rest))
			{
				HandCS = (Want * Rest.Inverse() * RefRot(PHand)).GetNormalized();
			}
		}
		{
			// Smoothed relative to the weapon, so a steady grip never lags behind the gun.
			const FQuat ItemCS = SolRot.Inverse() * ItemRot;
			const FQuat Rel = (ItemCS.Inverse() * HandCS).GetNormalized();
			HandOnItem[Side] = FQuat::Slerp(bHoldPrimed ? HandOnItem[Side] : Rel, Rel, Follow).GetNormalized();
			HandCS = (ItemCS * HandOnItem[Side]).GetNormalized();
		}
		const FQuat HandTurn = (HandCS * RefRot(PHand).Inverse()).GetNormalized();
		const FVector FingerCS = bFingers ? HandTurn.RotateVector(RefFinger) : FVector::ZeroVector;

		// -- the collarbone rides on the chest, and swings only as far as the reach needs
		const FQuat ChestTurn = Turn(PSpine);
		const FVector ClavRoot = Loc(PClav);
		const FVector RestJoint = ChestTurn.RotateVector(RefLoc(PArm) - RefLoc(PClav));
		const FVector ChestUp = ChestTurn.RotateVector(FVector::UpVector);
		const double L1 = FVector::Dist(RefLoc(PArm), RefLoc(PFore)), L2 = FVector::Dist(RefLoc(PFore), RefLoc(PHand));
		FVector WantJoint = ClavRoot + RestJoint;
		FQuat ClavSwing = FQuat::Identity;
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			const FVector ToHand = Target - WantJoint;
			const double Excess = ToHand.Size() - (L1 + L2) * 0.86;
			if (Excess <= 0.01) { break; }
			const FVector Dir = (WantJoint + ToHand.GetSafeNormal() * Excess - ClavRoot).GetSafeNormal();
			const FVector RestDir = RestJoint.GetSafeNormal();
			auto Flat = [&](const FVector& V) { return (V - ChestUp * FVector::DotProduct(V, ChestUp)).GetSafeNormal(); };
			const FVector A = Flat(RestDir), B = Flat(Dir);
			const float Yaw = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(ChestUp, FVector::CrossProduct(A, B)), FVector::DotProduct(A, B)))), -30.f, 30.f);
			const float Lift = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Dir, ChestUp), -1.0, 1.0)) - FMath::Asin(FMath::Clamp(FVector::DotProduct(RestDir, ChestUp), -1.0, 1.0)))), -8.f, 8.f);
			const FQuat YawQ(ChestUp, FMath::DegreesToRadians(Yaw));
			const FVector LiftAxis = FVector::CrossProduct(YawQ.RotateVector(A), ChestUp).GetSafeNormal();
			ClavSwing = (FQuat(LiftAxis, FMath::DegreesToRadians(Lift)) * YawQ).GetNormalized();
			WantJoint = ClavRoot + ClavSwing.RotateVector(RestJoint);
		}
		const FQuat ClavTurn = (ClavSwing * ChestTurn).GetNormalized();
		SetBoneRotationCS(Pose, Compact(PClav), (ClavTurn * RefRot(PClav)).GetNormalized());

		// -- the elbow: out from the ribs and hanging, traded smoothly against a straight wrist
		const FVector Shoulder = Loc(PArm);
		const FVector Reach = Target - Shoulder;
		const FVector Dir = Reach.GetSafeNormal();
		const double D = FMath::Clamp(Reach.Size(), FMath::Abs(L1 - L2) + 1.0, (L1 + L2) * 0.9995);
		const double Along = (L1 * L1 - L2 * L2 + D * D) / (2.0 * D);
		const double Height = FMath::Sqrt(FMath::Max(0.0, L1 * L1 - Along * Along));
		const FVector OutCS = bLeft ? -ActorRightCS : ActorRightCS;
		FVector Prefer = OutCS * FMath::Lerp(1.0f, 0.75f, Aim) - UpCS * FMath::Lerp(0.70f, 1.35f, Aim) - ForwardCS * 0.10f;
		Prefer = (Prefer - Dir * FVector::DotProduct(Prefer, Dir)).GetSafeNormal();
		const FVector PreferSide = FVector::CrossProduct(Dir, Prefer).GetSafeNormal();
		// Both hands on a pistol: the elbows hang close in under it instead of out over a stock, which keeps the wrists near straight behind the grip.
		const bool bPistolHold = In.Hold.bValid && In.Hold.Support == EContactSupportHold::OverFiringHand;
		const float BendScale = bPistolHold ? 26.f : FMath::Lerp(32.f, 40.f, Aim);
		const float MinOut = bPistolHold ? FMath::Lerp(5.f, 2.f, Aim) : bLeft ? FMath::Lerp(11.5f, 3.5f, Aim) : FMath::Lerp(12.0f, 8.0f, Aim);
		const float OutSlack = bLeft ? FMath::Lerp(1.3f, 1.6f, Aim) : 1.6f;
		auto PoleAt = [&](float Rad) { return Prefer * FMath::Cos(Rad) + PreferSide * FMath::Sin(Rad); };
		auto Cost = [&](float Rad)
		{
			const FVector Elbow = Shoulder + Dir * Along + PoleAt(Rad) * Height;
			const float Bend = bFingers ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct((Target - Elbow).GetSafeNormal(), FingerCS)), -1.f, 1.f))) : 0.f;
			const float Out = static_cast<float>(FVector::DotProduct(Elbow - Shoulder, OutCS));
			return FMath::Square(Bend / BendScale) + 2.6f * (1.f - FMath::Cos(Rad)) + FMath::Square(FMath::Max(0.f, MinOut - Out) / OutSlack);
		};
		const float StepRad = FMath::DegreesToRadians(5.f);
		float BestRad = 0.f, BestCost = Cost(0.f);
		for (int32 Step = -24; Step <= 24; ++Step)
		{
			const float C = Cost(Step * StepRad);
			if (C < BestCost) { BestCost = C; BestRad = Step * StepRad; }
		}
		{
			const float Lo = Cost(BestRad - StepRad), Hi = Cost(BestRad + StepRad), Curve = Lo - 2.f * BestCost + Hi;
			if (Curve > 1.e-5f) { BestRad += StepRad * FMath::Clamp(0.5f * (Lo - Hi) / Curve, -0.5f, 0.5f); }   // between the samples, so the elbow does not tick from one to the next
		}

		// Swing the arm from where the collarbone carries it, so nothing is left over from the driver's own roll.
		SetBoneRotationCS(Pose, Compact(PArm), (ClavTurn * RefRot(PArm)).GetNormalized());
		SetBoneRotationCS(Pose, Compact(PFore), (ClavTurn * RefRot(PFore)).GetNormalized());
		SolveLimb(Pose, Compact(PArm), Compact(PFore), Compact(PHand), Target, PoleAt(BestRad));
		LastHandErrorCm[Side] = static_cast<float>(FVector::Dist(Loc(PHand), Target));

		// -- roll: the elbow crease follows the bend, and the forearm carries most of the turn to the hand, as a real one does
		const FVector UpperDir = (Loc(PFore) - Loc(PArm)).GetSafeNormal(), ForeDir = (Loc(PHand) - Loc(PFore)).GetSafeNormal();
		const FVector Hinge = FVector::CrossProduct(UpperDir, ForeDir).GetSafeNormal();
		const FVector RefUpperDir = (RefLoc(PFore) - RefLoc(PArm)).GetSafeNormal(), RefForeDir = (RefLoc(PHand) - RefLoc(PFore)).GetSafeNormal();
		const FVector RefHinge = FVector::CrossProduct(RefUpperDir, RefForeDir).GetSafeNormal();
		float ForeTwistDeg = 0.f;
		if (!Hinge.IsNearlyZero() && !RefHinge.IsNearlyZero())
		{
			const FQuat Swung = CSRotation(Pose, Compact(PArm));
			AlignBoneRollCS(Pose, Compact(PArm), UpperDir, Hinge, RefUpperDir, RefHinge, RefRot(PArm));
			const FQuat Creased = CSRotation(Pose, Compact(PArm));
			SetBoneRotationCS(Pose, Compact(PArm), FQuat::Slerp(Swung, Creased, 0.75f).GetNormalized());
			AlignBoneRollCS(Pose, Compact(PFore), ForeDir, Hinge, RefForeDir, RefHinge, RefRot(PFore));
			if (bFingers)
			{
				FVector From = Turn(PFore).RotateVector(RefKnuckle), To = HandTurn.RotateVector(RefKnuckle);
				From = (From - ForeDir * FVector::DotProduct(From, ForeDir)).GetSafeNormal();
				To = (To - ForeDir * FVector::DotProduct(To, ForeDir)).GetSafeNormal();
				ForeTwistDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(ForeDir, FVector::CrossProduct(From, To)), FVector::DotProduct(From, To))));
				const float AtWrist = FMath::Clamp(ForeTwistDeg * 0.30f, -15.f, 15.f);
				RotateBoneCS(Pose, Compact(PFore), FQuat(ForeDir, FMath::DegreesToRadians(ForeTwistDeg - AtWrist)));
			}
		}
		SetBoneRotationCS(Pose, Compact(PHand), HandCS);
		if (!bFingers) { continue; }

		// -- the fingers close until they meet the weapon
		const FVector Palm = (FVector::CrossProduct(FingerCS, HandTurn.RotateVector(RefKnuckle)) * (bLeft ? 1.0 : -1.0)).GetSafeNormal();
		const FVector Knuckle = (FVector::CrossProduct(Palm, FingerCS) * (bLeft ? 1.0 : -1.0)).GetSafeNormal();   // from the index to the little finger
		const FTransform ToGun = SolToWorld * In.HeldItemWorld.Inverse();
		const FContactGripField* Shape = In.Hold.bValid ? In.Hold.Field[Side].Get() : nullptr;   // the weapon itself; the boxes below stand in when it could not be measured
		const bool bSidearm = Shape ? In.Hold.Support == EContactSupportHold::OverFiringHand : In.HoldGuardLeft == In.HoldGripLeft && In.HoldGuardTop == In.HoldGripTop && In.HoldGuardBottom == In.HoldGripBottom;
		const bool bUnderGuard = bLeft && FMath::Abs(In.HoldLeftKnuckleLocal.Z) < 0.5f;
		const bool bStock = Shape ? In.Hold.bStockGrip : In.HoldRightFingerLocal.Z > 0.1f;
		const float OverFingers = Shape && bLeft && bSidearm ? 1.9f : 0.f;   // the firing hand's fingers lie between this hand and the grip
		FHoldSolid Solid;
		if (!bLeft || bSidearm)
		{
			// The pistol grip leans back toward its foot; the measured box covers the whole lean.
			const float Tall = FMath::Max(1.f, In.HoldGripTop - In.HoldGripBottom), Deep = In.HoldGripFront - In.HoldGripBack;
			Solid.Lean = bStock ? 0.f : FMath::Clamp((Deep - 4.4f) / Tall, 0.f, 0.45f);
			Solid.LeanFromZ = In.HoldGripTop;
			Solid.Min = FVector(In.HoldGripBack + Solid.Lean * Tall, In.HoldGripLeft, In.HoldGripBottom);
			Solid.Max = FVector(In.HoldGripFront, In.HoldGripRight, In.HoldGripTop + 4.f);
			if (bLeft) { Solid.Min -= FVector(1.2f, 0.f, 0.f); Solid.Max += FVector(2.0f, 1.2f, 0.f); }   // over the firing hand's fingers
		}
		else if (bUnderGuard)
		{
			Solid.Min = FVector(-1000.f, In.HoldGuardLeft, In.HoldGuardBottom);
			Solid.Max = FVector(1000.f, In.HoldGuardRight, In.HoldGuardTop + 2.f);
		}
		else
		{
			Solid.Min = FVector(In.HeldLeftGripLocal.X - 1.9f, -1.8f, In.HoldGuardBottom - 12.f);
			Solid.Max = FVector(In.HeldLeftGripLocal.X + 1.9f, 1.8f, In.HoldGuardTop);
		}

		for (int32 F = 0; F < 5; ++F)
		{
			for (int32 J = 0; J < 3; ++J) { Pose[Digit[F][J]].SetRotation(BC.GetRefPoseTransform(Digit[F][J]).GetRotation()); }
			const FVector P0 = CSTransform(Pose, Digit[F][0]).GetLocation(), P1 = CSTransform(Pose, Digit[F][1]).GetLocation(), P2 = CSTransform(Pose, Digit[F][2]).GetLocation();
			const FVector Line = (P2 - P0).GetSafeNormal();
			const FVector Toward = F == 0 ? (FingerCS * 0.25 + Knuckle * 0.75 + Palm * 0.60).GetSafeNormal() : Palm;
			FVector Joint[4] = { P0, P1, P2, P2 + (P2 - P1).GetSafeNormal() * 2.2 };
			const float Curl = FMath::Clamp(In.HandCurl[Side][F], 0.f, 1.f);
			const float Closed = FMath::SmoothStep(0.30f, 0.62f, Curl);
			const bool bTriggerFinger = !bLeft && F == 1;
			float WantDeg[3] = { 0.f, 0.f, 0.f }, WantSpread = 0.f;

			if (bSeated && bTriggerFinger)
			{
				// Along the receiver until it is wanted, then onto the trigger: the shortest reach wins, not a fixed curl.
				const FVector TriggerGun = Shape ? In.Hold.Trigger : FVector(In.HoldGripFront + 2.4f, 0.4f, In.HoldGripTop + 1.9f);
				const FVector TriggerCS = ToGun.InverseTransformPosition(TriggerGun);
				const float OnTrigger = FMath::SmoothStep(0.42f, 0.56f, Curl);
				// Off the trigger the finger lies along the frame, above the guard: held well apart from the others to get up there.
				const float SpreadMax = FMath::Lerp(32.f, 16.f, OnTrigger);
				const FVector ToFrame = ToGun.InverseTransformPosition(Shape ? In.Hold.FrameRest : TriggerGun + FVector(4.5f, 1.8f, 2.4f)) - P0;
				const FVector ToTrigger = FMath::Lerp(ToFrame, TriggerCS - P0, OnTrigger);
				const FVector FlatTo = (ToTrigger - Palm * FVector::DotProduct(ToTrigger, Palm)).GetSafeNormal(), FlatLine = (Line - Palm * FVector::DotProduct(Line, Palm)).GetSafeNormal();
				WantSpread = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Palm, FVector::CrossProduct(FlatLine, FlatTo)), FVector::DotProduct(FlatLine, FlatTo)))), -SpreadMax, SpreadMax);
				const FQuat Spread(Palm, FMath::DegreesToRadians(WantSpread));
				FVector Open[4]; for (int32 K = 0; K < 4; ++K) { Open[K] = P0 + Spread.RotateVector(Joint[K] - P0); }
				const FVector Axis = FVector::CrossProduct(Spread.RotateVector(Line), Palm).GetSafeNormal();
				static const float Reach3[3] = { 0.f, 126.f, 30.f };   // the middle joint does the work; the last one stays nearly straight behind the pad
				float BestT = 0.45f; double BestGap = 1.e9;
				for (int32 Step = 6; Step <= 30; ++Step)
				{
					const float T = Step / 30.f;
					FVector Q[4]; CurlDigit(Open, Axis, Reach3[0] * T, Reach3[1] * T, Reach3[2] * T, Q);
					const double Gap = FVector::Dist((Q[2] + Q[3]) * 0.5, TriggerCS);
					if (Gap < BestGap) { BestGap = Gap; BestT = T; }
				}
				// Straight, and leaning in or out at the knuckle by whatever lays it against the frame.
				const float Lean = FMath::RadiansToDegrees(static_cast<float>(FMath::Asin(FMath::Clamp(FVector::DotProduct(ToFrame.GetSafeNormal(), Palm), -1.0, 1.0)) - FMath::Asin(FMath::Clamp(FVector::DotProduct(Line, Palm), -1.0, 1.0))));
				const float Ready[3] = { FMath::Clamp(Lean - 3.f, -14.f, 24.f), 3.f, 3.f };
				for (int32 J = 0; J < 3; ++J) { WantDeg[J] = Closed <= 0.f ? Curl * 20.f : FMath::Lerp(Ready[J], Reach3[J] * BestT, OnTrigger); }
			}
			else if (bSeated && F == 0)
			{
				// The thumb comes round to the near side of what the fingers hold: it swings at its root until it points there, and
				// bends by whatever makes it the right length, bowed away from the weapon so it goes around rather than through.
				FVector RestAt = FVector::ZeroVector;
				if (Shape) { RestAt = In.Hold.ThumbRest[Side]; }
				else if (!bLeft) { RestAt = FVector(In.HoldGripFront - 1.6f, In.HoldGripLeft - 1.0f, In.HoldGripTop + 0.4f); }
				else if (bSidearm) { RestAt = FVector(In.HoldGripFront + 1.5f, In.HoldGripLeft - 1.2f, In.HoldGripTop + 1.0f); }
				else if (bUnderGuard) { RestAt = FVector(ToGun.TransformPosition(P0).X + 6.5f, In.HoldGuardLeft - 1.0f, FMath::Min(In.HoldGuardBottom + 2.8f, In.HoldGuardTop)); }
				else { RestAt = FVector(In.HeldLeftGripLocal.X + 1.0f, -2.8f, ToGun.TransformPosition(P0).Z - 0.5f); }
				const FVector ToRest = ToGun.InverseTransformPosition(RestAt) - P0;
				const FVector RestDir = ToRest.GetSafeNormal();
				const double A = FVector::Dist(P0, P1), B = FVector::Dist(P1, P2), C = 2.2;
				auto Chord = [&](float Deg) { const float R = FMath::DegreesToRadians(Deg); return FVector2D(A + B * FMath::Cos(R) + C * FMath::Cos(2.f * R), B * FMath::Sin(R) + C * FMath::Sin(2.f * R)); };
				float LoDeg = 4.f, HiDeg = 58.f;
				for (int32 Step = 0; Step < 10; ++Step) { const float Mid = 0.5f * (LoDeg + HiDeg); (Chord(Mid).Size() > ToRest.Size() ? LoDeg : HiDeg) = Mid; }
				const float Bend = 0.5f * (LoDeg + HiDeg);
				const FVector2D Ch = Chord(Bend);
				const float Lead = static_cast<float>(FMath::Atan2(Ch.Y, Ch.X));
				FVector Bow = ToGun.InverseTransformVectorNoScale(bLeft ? FVector(0.f, -1.f, -0.25f) : FVector(-0.8f, -1.f, 0.25f));
				Bow = (Bow - RestDir * FVector::DotProduct(Bow, RestDir)).GetSafeNormal();
				const FVector BendAxis = FVector::CrossProduct(Bow, RestDir).GetSafeNormal();
				const FVector FirstDir = FQuat(BendAxis, -Lead).RotateVector(RestDir);
				FQuat Swing = FQuat::FindBetweenNormals((P1 - P0).GetSafeNormal(), FirstDir);
				const float SwingDeg = FMath::RadiansToDegrees(Swing.GetAngle());
				if (SwingDeg > 62.f) { Swing = FQuat::Slerp(FQuat::Identity, Swing, 62.f / SwingDeg); }
				// Kept in the hand's own frame, so it is steady while the weapon moves.
				const FQuat WantSwing = FQuat::Slerp(FQuat::Identity, (HandTurn.Inverse() * Swing * HandTurn).GetNormalized(), Closed).GetNormalized();
				ThumbSwing[Side] = FQuat::Slerp(bHoldPrimed ? ThumbSwing[Side] : WantSwing, WantSwing, Follow).GetNormalized();
				const FQuat SwingNow = (HandTurn * ThumbSwing[Side] * HandTurn.Inverse()).GetNormalized();
				RotateBoneCS(Pose, Digit[0][0], SwingNow);
				// the links past the root: straighten what the open hand holds bent, then bend them in the chosen plane
				DigitDeg[Side][0][0] = SwingDeg;
				for (int32 J = 1; J < 3; ++J)
				{
					DigitDeg[Side][0][J] = FMath::Lerp(bHoldPrimed ? DigitDeg[Side][0][J] : Bend * Closed, Bend * Closed, Follow);
					const FVector Before = (CSTransform(Pose, Digit[0][J]).GetLocation() - CSTransform(Pose, Digit[0][J - 1]).GetLocation()).GetSafeNormal();
					const FVector After = J == 1 ? (CSTransform(Pose, Digit[0][2]).GetLocation() - CSTransform(Pose, Digit[0][1]).GetLocation()).GetSafeNormal() : Before;
					const FVector Bent = FQuat(BendAxis, FMath::DegreesToRadians(DigitDeg[Side][0][J])).RotateVector(Before);
					RotateBoneCS(Pose, Digit[0][J], FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(After, Bent), Closed).GetNormalized());
				}
				continue;
			}
			else if (bSeated)
			{
				static const float FingerRate[3] = { 3.0f, 4.0f, 2.4f }, FingerMax[3] = { 82.f, 100.f, 62.f };
				const FVector Axis = FVector::CrossProduct(Line, Toward).GetSafeNormal();
				float Deg[3] = { 0.f, 0.f, 0.f };
				bool bStopped[3] = { false, false, false };
				auto LinkGap = [&](const FVector* Q, int32 Link)
				{
					static const float Thick[3] = { 1.25f, 1.10f, 0.95f };
					double Gap = 1.e9;
					for (int32 S = 1; S <= 4; ++S)
					{
						const FVector At = ToGun.TransformPosition(FMath::Lerp(Q[Link], Q[Link + 1], S / 4.0));
						Gap = FMath::Min(Gap, Shape ? static_cast<double>(Shape->Distance(At - In.Hold.FieldShift[Side])) : Solid.Distance(At));
					}
					return Gap - Thick[Link] - OverFingers;
				};
				double Gap[3]; for (int32 Link = 0; Link < 3; ++Link) { Gap[Link] = LinkGap(Joint, Link); }
				for (int32 Step = 0; Step < 36 && !bStopped[2]; ++Step)
				{
					float Try[3]; for (int32 J = 0; J < 3; ++J) { Try[J] = bStopped[J] ? Deg[J] : FMath::Min(FingerMax[J], Deg[J] + FingerRate[J]); }
					FVector Q[4]; CurlDigit(Joint, Axis, Try[0], Try[1], Try[2], Q);
					int32 Hit = INDEX_NONE; double Now[3];
					for (int32 Link = 0; Link < 3; ++Link) { Now[Link] = LinkGap(Q, Link); if (Now[Link] < 0.0 && Now[Link] < Gap[Link] - 1.e-3) { Hit = Link; } }
					if (Hit != INDEX_NONE) { for (int32 J = 0; J <= Hit; ++J) { bStopped[J] = true; } continue; }   // that link rests on the weapon; the ones past it keep closing
					for (int32 J = 0; J < 3; ++J) { Deg[J] = Try[J]; Gap[J] = Now[J]; }
				}
				for (int32 J = 0; J < 3; ++J) { WantDeg[J] = Deg[J] * Closed; }
			}
			else
			{
				static const float Fist[3] = { 58.f, 74.f, 42.f }, ThumbFist[3] = { 16.f, 28.f, 32.f };
				for (int32 J = 0; J < 3; ++J) { WantDeg[J] = Curl * (F == 0 ? ThumbFist[J] : Fist[J]); }
			}

			for (int32 J = 0; J < 3; ++J) { ThumbSwing[Side] = F == 0 ? FQuat::Identity : ThumbSwing[Side]; DigitDeg[Side][F][J] = FMath::Lerp(bHoldPrimed ? DigitDeg[Side][F][J] : WantDeg[J], WantDeg[J], Follow); }
			DigitSpread[Side][F] = FMath::Lerp(bHoldPrimed ? DigitSpread[Side][F] : WantSpread, WantSpread, Follow);
			const FQuat Spread(Palm, FMath::DegreesToRadians(DigitSpread[Side][F]));
			RotateBoneCS(Pose, Digit[F][0], Spread);
			const FVector Axis = FVector::CrossProduct(Spread.RotateVector(Line), Toward).GetSafeNormal();
			for (int32 J = 0; J < 3; ++J) { RotateBoneCS(Pose, Digit[F][J], FQuat(Axis, FMath::DegreesToRadians(DigitDeg[Side][F][J]))); }
		}

		static const bool bLogHold = FParse::Param(FCommandLine::Get(), TEXT("ContactLogHold"));
		if (bLogHold && ++HoldLogCount[Side] % 15 == 0)
		{
			const FVector Elbow = Loc(PFore);
			UE_LOG(LogContact, Display, TEXT("CONTACT hold %s fore %s aim %.2f reach %.2f miss %.1f clav %.1f elbow out %.1f down %.1f pole %.0f wrist bend %.1f twist %.1f spread %.0f index %.0f/%.0f/%.0f mid %.0f/%.0f/%.0f pinky %.0f/%.0f/%.0f thumb %.0f/%.0f/%.0f"),
				bLeft ? TEXT("L") : TEXT("R"), *ToGun.TransformVectorNoScale(ForeDir).ToCompactString(), In.AimBrace, Reach.Size() / (L1 + L2), LastHandErrorCm[Side], FMath::RadiansToDegrees(ClavSwing.GetAngle()),
				FVector::DotProduct(Elbow - Shoulder, OutCS), -FVector::DotProduct(Elbow - Shoulder, UpCS), FMath::RadiansToDegrees(BestRad),
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ForeDir, FingerCS), -1.0, 1.0))), ForeTwistDeg, DigitSpread[Side][1],
				DigitDeg[Side][1][0], DigitDeg[Side][1][1], DigitDeg[Side][1][2], DigitDeg[Side][2][0], DigitDeg[Side][2][1], DigitDeg[Side][2][2],
				DigitDeg[Side][4][0], DigitDeg[Side][4][1], DigitDeg[Side][4][2], DigitDeg[Side][0][0], DigitDeg[Side][0][1], DigitDeg[Side][0][2]);
		}
	}
	bHoldPrimed = true;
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
	// The glove weight override is applied through the skin cache, so the rendered fingers follow the curled bones.
	SkinCacheUsage.SetNum(1);
	SkinCacheUsage[0] = ESkinCacheUsage::Enabled;
	SetForcedLOD(1);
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
	// Ragdoll ownership is the mannequin driver. Log once if the soldier PA is too thin to ever take over.
	{
		static bool bLoggedPa = false;
		if (!bLoggedPa)
		{
			bLoggedPa = true;
			const UPhysicsAsset* SoldierPa = Mesh->GetPhysicsAsset();
			const int32 PaBodies = SoldierPa ? SoldierPa->SkeletalBodySetups.Num() : 0;
			if (PaBodies < 20)
			{
				UE_LOG(LogContact, Display, TEXT("CONTACT ragdoll owner: mannequin driver (soldier PA has %d bodies; run Tools/Editor/BuildSoldierPhys.py to inspect)."), PaBodies);
			}
		}
	}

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
			for (int32 Finger = 0; Finger < 5; ++Finger)
			{
				for (int32 Joint = 0; Joint < 3; ++Joint) { Anim->FingerRestAlignCS[Side][Finger][Joint] = FQuat::Identity; }
				Anim->MannyDistalLocal[Side][Finger] = FVector::ForwardVector;
				Anim->SoldierDistalLocal[Side][Finger] = FVector::ForwardVector;
				for (int32 Joint = 0; Joint < 3; ++Joint)
				{
					const int32 Next = FMath::Min(Joint + 1, 2);
					const int32 Prev = Joint == 2 ? 1 : Joint;
					const int32 To = Joint == 2 ? 2 : Next;
					FVector MBase, MTip, SBase, STip;
					if (Loc(DriverRef, DCSRef, ContactFingers::ManneyBone(Side, Finger, Prev), MBase) && Loc(DriverRef, DCSRef, ContactFingers::ManneyBone(Side, Finger, To), MTip)
						&& Loc(Ref, SolCS, ContactFingers::SoldierBone(Side, Finger, Prev), SBase) && Loc(Ref, SolCS, ContactFingers::SoldierBone(Side, Finger, To), STip))
					{
						const FVector MLocal = FrameM.UnrotateVector((MTip - MBase).GetSafeNormal());
						const FVector SLocal = FrameS.UnrotateVector((STip - SBase).GetSafeNormal());
						if (!MLocal.IsNearlyZero() && !SLocal.IsNearlyZero())
						{
							const FQuat AlignLocal = FQuat::FindBetweenNormals(SLocal, MLocal);
							Anim->FingerRestAlignCS[Side][Finger][Joint] = (FrameS * AlignLocal * FrameS.Inverse()).GetNormalized();
						}
					}
				}
				{
					const int32 M2 = DriverRef.FindBoneIndex(ContactFingers::ManneyBone(Side, Finger, 1));
					const int32 M3 = DriverRef.FindBoneIndex(ContactFingers::ManneyBone(Side, Finger, 2));
					const int32 S2 = Ref.FindBoneIndex(ContactFingers::SoldierBone(Side, Finger, 1));
					const int32 S3 = Ref.FindBoneIndex(ContactFingers::SoldierBone(Side, Finger, 2));
					if (M2 != INDEX_NONE && M3 != INDEX_NONE && S2 != INDEX_NONE && S3 != INDEX_NONE)
					{
						const FVector MDir = (DCSRef[M3].GetLocation() - DCSRef[M2].GetLocation()).GetSafeNormal();
						const FVector SDir = (SolCS[S3].GetLocation() - SolCS[S2].GetLocation()).GetSafeNormal();
						if (!MDir.IsNearlyZero()) { Anim->MannyDistalLocal[Side][Finger] = DCSRef[M3].GetRotation().UnrotateVector(MDir); }
						if (!SDir.IsNearlyZero()) { Anim->SoldierDistalLocal[Side][Finger] = SolCS[S3].GetRotation().UnrotateVector(SDir); }
					}
				}
			}
		}
	}
	AddTickPrerequisiteComponent(InDriver);   // the driver's pose for this frame is ready first
	SkinCacheUsage.SetNum(FMath::Max(1, GetNumLODs()));
	for (ESkinCacheUsage& Usage : SkinCacheUsage) { Usage = ESkinCacheUsage::Disabled; }
	// Glove weights are applied through the skin cache on the LOD that is actually drawn.
	SkinCacheUsage[0] = ESkinCacheUsage::Enabled;
	SetForcedLOD(1);
	if (const FSkeletalMeshRenderData* RenderData = Mesh->GetResourceForRendering())
	{
		if (RenderData->LODRenderData.Num() > 0)
		{
			const FSkeletalMeshLODRenderData& Lod = RenderData->LODRenderData[0];
			const int32 IndexBone = Ref.FindBoneIndex(TEXT("RightHandIndex3"));
			const int32 PinkyBone = Ref.FindBoneIndex(TEXT("RightHandPinky3"));
			UE_LOG(LogContact, Display, TEXT("CONTACT soldier lod0 bones %d required %d active %d index3 %d req %d pinky3 %d req %d"),
				Ref.GetNum(), Lod.RequiredBones.Num(), Lod.ActiveBoneIndices.Num(), IndexBone,
				Lod.RequiredBones.Contains(static_cast<FBoneIndexType>(IndexBone)) ? 1 : 0,
				PinkyBone, Lod.RequiredBones.Contains(static_cast<FBoneIndexType>(PinkyBone)) ? 1 : 0);
		}
	}
	bBound = true;
	// The mannequin keeps animating (invisibly): it is the pose source and the thing the face marker, hand targets and tests hang on.
	InDriver->SetVisibility(false, false);
	InDriver->SetCastShadow(false);
	UE_LOG(LogContact, Display, TEXT("CONTACT soldier body bound: face yaw %.1f deg, left-is-left %d, %d of %d bone pairs missing"), FaceYawDeg, bLeftIsLeft ? 1 : 0, Missing, ContactRetargetPairs().Num());
	return true;
}

void UContactSoldierBodyComponent::TrackMotion()
{
	const USkeletalMeshComponent* Drv = DriverComp.Get();
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (!Drv || bRagdoll || Now <= TrackedNowAt) { return; }
	Swap(TrackedNow, TrackedBefore);
	TrackedBeforeAt = TrackedNowAt;
	TrackedNowAt = Now;
	const TArray<FTransform>& CS = Drv->GetComponentSpaceTransforms();
	const FTransform ToWorld = Drv->GetComponentTransform();
	TrackedNow.SetNum(CS.Num());
	for (int32 i = 0; i < CS.Num(); ++i) { TrackedNow[i] = CS[i] * ToWorld; }
}

bool UContactSoldierBodyComponent::CarryMotionOver(USkeletalMeshComponent* Drv)
{
	const double Dt = TrackedNowAt - TrackedBeforeAt;
	if (!GetWorld() || TrackedBeforeAt < 0.0 || Dt < 1e-4 || Dt > 0.12 || GetWorld()->GetTimeSeconds() - TrackedNowAt > 0.12 || TrackedNow.Num() != TrackedBefore.Num()) { return false; }
	for (FBodyInstance* BI : Drv->Bodies)
	{
		if (!BI || !BI->IsValidBodyInstance() || !TrackedNow.IsValidIndex(BI->InstanceBoneIndex)) { continue; }
		const FTransform& Now = TrackedNow[BI->InstanceBoneIndex];
		const FTransform& Before = TrackedBefore[BI->InstanceBoneIndex];
		FQuat Turn = (Now.GetRotation() * Before.GetRotation().Inverse()).GetNormalized();
		Turn.EnforceShortestArcWith(FQuat::Identity);
		const FVector Spin = (Turn.ToRotationVector() / Dt).GetClampedToMaxSize(9.0);
		const FVector Speed = ((Now.GetLocation() - Before.GetLocation()) / Dt).GetClampedToMaxSize(450.0);
		BI->SetLinearVelocity(Speed + FVector::CrossProduct(Spin, BI->GetCOMPosition() - Now.GetLocation()), false);
		BI->SetAngularVelocityInRadians(Spin, false);
	}
	return true;
}

void UContactSoldierBodyComponent::FitJointLimits(USkeletalMeshComponent* Drv)
{
	const UPhysicsAsset* PA = Drv->GetPhysicsAsset();
	const TArray<FTransform>& CS = Drv->GetComponentSpaceTransforms();
	const int32 HipL = Drv->GetBoneIndex(TEXT("thigh_l")), HipR = Drv->GetBoneIndex(TEXT("thigh_r"));
	if (!PA || !CS.IsValidIndex(HipL) || !CS.IsValidIndex(HipR)) { return; }
	const FVector Forward = FVector::CrossProduct(CS[HipR].GetLocation() - CS[HipL].GetLocation(), FVector::UpVector).GetSafeNormal2D();
	static const FName Hinges[4][2] = { { TEXT("calf_l"), TEXT("foot_l") }, { TEXT("calf_r"), TEXT("foot_r") }, { TEXT("lowerarm_l"), TEXT("hand_l") }, { TEXT("lowerarm_r"), TEXT("hand_r") } };
	for (int32 i = 0; i < Drv->Constraints.Num() && i < PA->ConstraintSetup.Num(); ++i)
	{
		FConstraintInstance* CI = Drv->Constraints[i];
		if (!CI || !CI->IsValidConstraintInstance() || !PA->ConstraintSetup[i]) { continue; }
		const FConstraintInstance& Made = PA->ConstraintSetup[i]->DefaultInstance;   // always from the original, however often he has gone down
		const int32 Child = Drv->GetBoneIndex(CI->GetChildBoneName()), Parent = Drv->GetBoneIndex(CI->GetParentBoneName());
		if (!CS.IsValidIndex(Child) || !CS.IsValidIndex(Parent)) { continue; }
		const FQuat ChildQ = CS[Child].GetRotation(), ParentQ = CS[Parent].GetRotation();
		float Twist = Made.GetAngularTwistLimit();
		for (int32 h = 0; h < 4; ++h)
		{
			const int32 End = Drv->GetBoneIndex(Hinges[h][1]);
			if (CI->GetChildBoneName() != Hinges[h][0] || !CS.IsValidIndex(End)) { continue; }
			// As made, a knee stops at 72 degrees and goes 48 the wrong way, so a limp man perches on half bent legs and topples off them stiff; and an
			// elbow turns about an axis that is not the one the arm on the rifle is bent about. The hinge is laid where the limb bends now, from straight to 140.
			const bool bKnee = h < 2;
			const FVector Upper = (CS[Child].GetLocation() - CS[Parent].GetLocation()).GetSafeNormal(), Lower = (CS[End].GetLocation() - CS[Child].GetLocation()).GetSafeNormal();
			const FVector Usual = FVector::CrossProduct(Upper, bKnee ? -Forward : Forward).GetSafeNormal();
			FVector Axis = FVector::CrossProduct(Upper, Lower);
			const bool bBent = Axis.Size() > 0.2 && (!bKnee || FVector::DotProduct(Axis, Usual) > 0.0);
			Axis = bBent ? Axis.GetSafeNormal() : Usual;
			const FVector Along = (Lower - Axis * FVector::DotProduct(Lower, Axis)).GetSafeNormal();
			if (Axis.IsNearlyZero() || Along.IsNearlyZero()) { break; }
			const FVector Middle = FQuat(Axis, FMath::DegreesToRadians(70.0)).RotateVector(Upper);
			CI->SetRefOrientation(EConstraintFrame::Frame2, ParentQ.UnrotateVector(Axis), ParentQ.UnrotateVector(Middle));
			CI->SetRefOrientation(EConstraintFrame::Frame1, ChildQ.UnrotateVector(Axis), ChildQ.UnrotateVector(Along));
			Twist = 72.f;
			break;
		}
		// The joint as it is now, split the way the solver splits it. It is also the pose his muscles hold.
		FQuat Now = ((ParentQ * CI->GetRefFrame(EConstraintFrame::Frame2).GetRotation()).Inverse() * (ChildQ * CI->GetRefFrame(EConstraintFrame::Frame1).GetRotation())).GetNormalized();
		Now.EnforceShortestArcWith(FQuat::Identity);
		FQuat Swing, Turn;
		Now.ToSwingTwist(FVector::ForwardVector, Swing, Turn);
		Swing.EnforceShortestArcWith(FQuat::Identity);
		Turn.EnforceShortestArcWith(FQuat::Identity);
		// Holding a rifle some joints are turned further than the mannequin allows. Whatever pose he is in he can stay in, or they snap back as he goes limp.
		auto Fit = [](float Limit, double Half) { return FMath::Clamp(FMath::Max(Limit, static_cast<float>(FMath::RadiansToDegrees(FMath::Abs(Half))) + 2.f), 0.f, 175.f); };
		if (Made.GetAngularSwing1Motion() == ACM_Limited) { CI->SetAngularSwing1Limit(ACM_Limited, Fit(Made.GetAngularSwing1Limit(), 4.0 * FMath::Atan2(Swing.Z, 1.0 + Swing.W))); }
		if (Made.GetAngularSwing2Motion() == ACM_Limited) { CI->SetAngularSwing2Limit(ACM_Limited, Fit(Made.GetAngularSwing2Limit(), 4.0 * FMath::Atan2(Swing.Y, 1.0 + Swing.W))); }
		if (Made.GetAngularTwistMotion() == ACM_Limited) { CI->SetAngularTwistLimit(ACM_Limited, Fit(Twist, 2.0 * FMath::Atan2(Turn.X, Turn.W))); }
		CI->SetAngularOrientationTarget(Now);
	}
}
void UContactSoldierBodyComponent::BuckleKnees(USkeletalMeshComponent* Drv, const FVector& BaseVelocity, int32 WeakSide)
{
	// Left alone, straight legs lock and a limp man topples off his feet like a plank. One push, once: the knees go forward and the hips back, as if
	// to sit, so he folds where he stands and the push itself carries him nowhere.
	const FVector Hips = Drv->GetBoneLocation(TEXT("thigh_r"), EBoneSpaces::WorldSpace) - Drv->GetBoneLocation(TEXT("thigh_l"), EBoneSpaces::WorldSpace);
	const FVector Forward = FVector::CrossProduct(Hips, FVector::UpVector).GetSafeNormal2D();
	FVector Given = FVector::ZeroVector;
	double Rest = 0.0;
	TSet<const FBodyInstance*> Legs;
	const TCHAR* Names[2][3] = { { TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l") }, { TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r") } };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FVector Hip = Drv->GetBoneLocation(Names[Side][0], EBoneSpaces::WorldSpace), Knee = Drv->GetBoneLocation(Names[Side][1], EBoneSpaces::WorldSpace), Ankle = Drv->GetBoneLocation(Names[Side][2], EBoneSpaces::WorldSpace);
		const FVector KneeSpeed = Forward * (Side == WeakSide ? 190.0 : 120.0);
		for (int32 Link = 0; Link < 2; ++Link)
		{
			// Each half of the leg turns about its far end, so the hip and the ankle stay where they are.
			FBodyInstance* BI = Drv->GetBodyInstance(Names[Side][Link]);
			const FVector Pivot = Link == 0 ? Hip : Ankle, Arm = Knee - Pivot;
			if (!BI || !BI->IsValidBodyInstance() || Arm.SizeSquared() < 100.0) { continue; }
			const FVector Spin = FVector::CrossProduct(Arm, KneeSpeed) / Arm.SizeSquared();
			const FVector Extra = FVector::CrossProduct(Spin, BI->GetCOMPosition() - Pivot);
			BI->SetLinearVelocity(BaseVelocity + Extra, false);
			BI->SetAngularVelocityInRadians(Spin, false);
			Given += Extra * BI->GetBodyMass();
			Legs.Add(BI);
		}
		Legs.Add(Drv->GetBodyInstance(Names[Side][2]));
	}
	for (const FBodyInstance* BI : Drv->Bodies) { if (BI && BI->IsValidBodyInstance() && !Legs.Contains(BI)) { Rest += BI->GetBodyMass(); } }
	for (FBodyInstance* BI : Drv->Bodies)
	{
		if (BI && BI->IsValidBodyInstance() && !Legs.Contains(BI)) { BI->SetLinearVelocity(BaseVelocity - Given / FMath::Max(Rest, 1.0), false); }
	}
}

void UContactSoldierBodyComponent::UpdateMuscleTone(USkeletalMeshComponent* Drv, float DeltaTime)
{
	// Damped joint drives, independent of mass and heavily overdamped: they can only slow a joint down on its way to where it was. (The per-frame
	// impulses that used to live in Thrash fed energy in, which is what shook.)
	if (bToneSettled) { return; }
	ToneAge += DeltaTime;
	const float Grip = 1.f - FMath::SmoothStep(0.12f, 0.8f, ToneAge);
	const float Spring = 95.f * Grip * Tone, Damping = FMath::Lerp(4.f, 24.f, Grip * Tone);
	for (FConstraintInstance* CI : Drv->Constraints) { if (CI) { CI->SetAngularDriveParams(Spring, Damping, UE_MAX_FLT); } }
	bToneSettled = Grip <= 0.f;   // what is left only damps: a pose held against the ground would never come to rest
}

void UContactSoldierBodyComponent::SetRagdollDamping(USkeletalMeshComponent* Drv, float Linear, float Angular)
{
	for (FBodyInstance* BI : Drv->Bodies)
	{
		if (!BI) { continue; }
		BI->LinearDamping = Linear;
		BI->AngularDamping = Angular;
		BI->UpdateDampingProperties();
	}
}

void UContactSoldierBodyComponent::UpdateRest(USkeletalMeshComponent* Drv, float DeltaTime)
{
	RestClock += DeltaTime;
	if (RestClock < 0.15f) { return; }
	RestClock = 0.f;
	// Every part counts, so nobody freezes with an arm still on its way down.
	const bool bLeft = !HasPull() && !Leash.bActive && RestAt.Num() == Drv->Bodies.Num();
	double Moved = 0.0;
	RestAt.SetNumZeroed(Drv->Bodies.Num());
	for (int32 i = 0; i < RestAt.Num(); ++i)
	{
		const FBodyInstance* BI = Drv->Bodies[i];
		if (!BI || !BI->IsValidBodyInstance()) { continue; }
		const FVector At = BI->GetUnrealWorldTransform().GetLocation();
		Moved = FMath::Max(Moved, FVector::Dist(At, RestAt[i]));
		RestAt[i] = At;
	}
	if (!bLeft || Moved > 3.0)
	{
		// Slowing down on the ground, soft weight on cloth and dirt soaks up what is left.
		const double Low = FMath::Min(Drv->GetBoneLocation(TEXT("foot_l"), EBoneSpaces::WorldSpace).Z, Drv->GetBoneLocation(TEXT("foot_r"), EBoneSpaces::WorldSpace).Z);
		const bool bDown = Drv->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace).Z < Low + 55.0;   // not while he is only beginning to go
		const bool bSlowing = bLeft && bDown && Moved < 14.0;
		if (bSlowing || bSoaking || QuietChecks > 0) { SetRagdollDamping(Drv, bSlowing ? 2.f : 0.08f, bSlowing ? 5.f : 0.25f); }
		bSoaking = bSlowing;
		QuietChecks = 0;
		return;
	}
	++QuietChecks;
	if (QuietChecks == 1) { SetRagdollDamping(Drv, 4.f, 9.f); }        // the last of the movement dies away
	else if (QuietChecks == 2) { SetRagdollDamping(Drv, 6.f, 14.f); }
	else if (QuietChecks >= 3 && Drv->IsAnyRigidBodyAwake()) { Drv->PutAllRigidBodiesToSleep(); }
}

FVector UContactSoldierBodyComponent::GetLyingHeadDirection() const
{
	const USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!Drv) { return FVector::ForwardVector; }
	return (Drv->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace) - Drv->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::WorldSpace)).GetSafeNormal2D();
}

void UContactSoldierBodyComponent::StartRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation, const FVector& InheritVelocityCmS, float MuscleTone)
{
	USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!bBound || !Drv || bRagdoll) { return; }
	if (!Drv->GetPhysicsAsset())
	{
		UE_LOG(LogContact, Warning, TEXT("Contact: the mannequin has no physics asset; %s cannot go limp."), *GetNameSafe(GetOwner()));
		return;
	}
	bRagdoll = true;
	++PoseBlendSerial;
	PoseBlendSeconds = 0.15f;
	RagdollLocal = Drv->GetBoneSpaceTransforms();
	BodyParentBeforeRagdoll = GetAttachParent();
	BodyRelBeforeRagdoll = GetRelativeTransform();
	DriverParentBeforeRagdoll = Drv->GetAttachParent();
	DriverRelBeforeRagdoll = Drv->GetRelativeTransform();
	DriverWorldRotBeforeRagdoll = Drv->GetComponentQuat();

	SetOwnerSeesHeadAndArms(true);   // a body on the ground has its head and arms back, whoever was looking out of it
	// Keep the soldier mesh on the capsule (world-space retarget). Attaching it to the sim root locked the visible
	// pelvis to the component transform, which Chaos does not move Ã¢â‚¬â€ bodies fell once then froze upright/stiff.
	DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	Drv->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	if (HandsView) { HandsView->SetVisibility(false); }

	ClearPulls();
	ClearLeash();
	// A body in the world: it lies on the ground and on other things, not on the living (a standing person is not shoved by a corpse).
	Drv->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Drv->SetCollisionObjectType(ECC_PhysicsBody);
	Drv->SetCollisionResponseToAllChannels(ECR_Ignore);
	for (ECollisionChannel Ch : { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_Vehicle, ECC_Destructible })
	{
		Drv->SetCollisionResponseToChannel(Ch, ECR_Block);
	}
	// Hidden meshes can skip bone/physics refresh Ã¢â‚¬â€ keep the driver "visible" to the engine, just not drawn.
	Drv->SetVisibility(true, false);
	Drv->bRenderInMainPass = false;
	Drv->bRenderInDepthPass = false;
	Drv->SetCastShadow(false);
	Drv->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Drv->bEnableUpdateRateOptimizations = false;
	Drv->SetComponentTickEnabled(true);
	// Pause animation graph updates while letting EndPhysicsTick blend Chaos physics back into bone transforms.
	// (Setting bEnableAnimation=false + bBlendPhysics=false freezes the component-space bone array in the death pose.)
	Drv->bPauseAnims = true;
	Drv->bBlendPhysics = true;
	Drv->bUpdateJointsFromAnimation = false;
	Drv->PhysicsTransformUpdateMode = EPhysicsTransformUpdateMode::SimulationUpatesComponentTransform;
	Drv->SetBoundsScale(4.0f);
	Drv->SetAllMotorsAngularPositionDrive(false, false);
	Drv->SetAllMotorsAngularVelocityDrive(false, false);
	Drv->SetAllMotorsAngularDriveParams(0.f, 0.f, 0.f);
	for (FConstraintInstance* CI : Drv->Constraints)
	{
		if (!CI) { continue; }
		CI->SetOrientationDriveSLERP(false);
		CI->SetOrientationDriveTwistAndSwing(false, false);
		CI->SetAngularVelocityDriveSLERP(false);
		CI->SetAngularVelocityDriveTwistAndSwing(false, false);
		CI->SetAngularDriveParams(0.f, 0.f, 0.f);
		// Projection moves the parts back onto their joints after the solver is done, and that adds momentum: with it on, a body drifting free in
		// zero gravity speeds up by itself, and one on the ground trembles. The solver holds the joints well enough alone.
		CI->DisableProjection();
		// The mannequin also ties each shin straight to the pelvis, with free travel but limited turn. As the legs fold those two fight the hip and
		// the knee, and throw him back up and across the floor at three metres a second. The hip and the knee have limits of their own.
		if (CI->GetLinearXMotion() == LCM_Free && CI->GetLinearYMotion() == LCM_Free && CI->GetLinearZMotion() == LCM_Free) { CI->TermConstraint(); }
	}
	Drv->SetEnableGravity(true);
	Drv->SetAllBodiesSimulatePhysics(true);
	Drv->SetAllBodiesBelowSimulatePhysics(TEXT("pelvis"), true, true);
	Drv->SetSimulatePhysics(true);
	Drv->SetPhysicsBlendWeight(1.f);
	Drv->SetAllBodiesBelowPhysicsBlendWeight(TEXT("pelvis"), 1.f, false, true);
	// Low damping applied to EVERY limb body so joints flop freely under gravity without staying stiff or upright.
	Drv->SetLinearDamping(0.08f);
	Drv->SetAngularDamping(0.25f);
	for (FBodyInstance* BI : Drv->Bodies)
	{
		if (!BI) { continue; }
		BI->bNotifyRigidBodyCollision = false;
		BI->SetMaxDepenetrationVelocity(180.f);
		BI->SetEnableGravity(true);
		BI->LinearDamping = 0.08f;
		BI->AngularDamping = 0.25f;
		BI->UpdateDampingProperties();
	}
	// The trunk is cut into slices so thin that they weigh next to nothing to turn, far less than a man's: the solver overshoots them, and the waist
	// shook two centimetres to and fro every frame for as long as he lay there.
	for (const TCHAR* Slice : { TEXT("pelvis"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") })
	{
		if (FBodyInstance* BI = Drv->GetBodyInstance(Slice)) { BI->InertiaTensorScale = FVector(3.f); BI->UpdateMassProperties(); }
	}
	FitJointLimits(Drv);
	// These small shapes sit inside their neighbours in the chest and collar: colliding, they push at each other for ever and the whole body trembles.
	// The chest, belly, head and limbs still collide, so arms do not sink into him.
	for (const TCHAR* Inner : { TEXT("spine_02"), TEXT("spine_04"), TEXT("neck_01"), TEXT("neck_02"), TEXT("clavicle_l"), TEXT("clavicle_r") })
	{
		if (FBodyInstance* BI = Drv->GetBodyInstance(Inner)) { BI->SetResponseToChannel(ECC_PhysicsBody, ECR_Ignore); }
	}
	RestClock = 0.f;
	QuietChecks = 0;
	RestAt.Reset();
	bSoaking = false;
	Drv->WakeAllRigidBodies();
	const FVector InitVel = InheritVelocityCmS.GetClampedToMaxSize(550.f) + (ImpulseCmKgS.IsNearlyZero() ? FVector(0.f, 0.f, -35.f) : FVector::ZeroVector);
	Drv->SetAllPhysicsLinearVelocity(InitVel);
	// Somebody already going over keeps going over. Anybody else has the one speed given above, and unless that is a throw his knees give.
	if (!CarryMotionOver(Drv) && InitVel.Size2D() < 250.0) { BuckleKnees(Drv, InitVel, (FMath::RoundToInt32(HitLocation.X) + FMath::RoundToInt32(HitLocation.Y)) & 1); }
	TrackedNowAt = TrackedBeforeAt = -1.0;
	Tone = FMath::Clamp(MuscleTone, 0.f, 1.f);
	ToneAge = 0.f;
	bToneSettled = false;
	{
		// A dead or unconscious man has no spring in his joints, only the drag of the flesh around them.
		for (FConstraintInstance* CI : Drv->Constraints)
		{
			if (!CI) { continue; }
			const bool bTwist = CI->GetAngularTwistMotion() != ACM_Locked, bSwing1 = CI->GetAngularSwing1Motion() != ACM_Locked, bSwing2 = CI->GetAngularSwing2Motion() != ACM_Locked;
			const bool bBall = bTwist && bSwing1 && bSwing2;   // a hinge cannot use the ball-joint drive
			CI->SetAngularDriveMode(bBall ? EAngularDriveMode::SLERP : EAngularDriveMode::TwistAndSwing);
			CI->SetAngularDriveAccelerationMode(true);
			if (bBall) { CI->SetOrientationDriveSLERP(true); CI->SetAngularVelocityDriveSLERP(true); }
			else { CI->SetOrientationDriveTwistAndSwing(bTwist, bSwing1 || bSwing2); CI->SetAngularVelocityDriveTwistAndSwing(bTwist, bSwing1 || bSwing2); }
			CI->SetAngularVelocityTarget(FVector::ZeroVector);
		}
		UpdateMuscleTone(Drv, 0.f);
	}
	// Keep the visible soldier mesh ticking and unculled as the corpse tumbles away from the old capsule bounds.
	VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	SetBoundsScale(4.0f);
	AddTickPrerequisiteComponent(Drv);
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	ThrashPhase = 0.f;
	if (!ImpulseCmKgS.IsNearlyZero() && Tone <= 0.f)   // awake and already falling, he had the round's push when it hit him
	{
		// Mass-independent velocity impulse so a headshot doesn't whip the light skull backward while a chest shot lands solidly.
		const FVector Dir = ImpulseCmKgS.GetSafeNormal();
		const float VelCmS = FMath::Clamp(static_cast<float>(ImpulseCmKgS.Size()) * 0.055f, 35.f, 220.f);
		const FName Bone = Drv->FindClosestBone(HitLocation);
		Drv->AddImpulse(Dir * (VelCmS * 0.65f), TEXT("pelvis"), true);
		// The trunk goes with it, more the higher up: his knees fold wherever he is hit, but he leans the way the round was going.
		for (const TCHAR* Part : { TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"), TEXT("head") }) { Drv->AddImpulse(FVector(Dir.X, Dir.Y, 0.0) * (VelCmS * 0.6f), Part, true); }
		Drv->AddImpulse(Dir * (VelCmS * 0.55f), Bone, true);
	}
	UE_LOG(LogContact, Display, TEXT("CONTACT ragdoll: %s goes limp at %s (%d bodies, impulse %.0f)"), *GetNameSafe(GetOwner()), *GetComponentLocation().ToString(), Drv->Bodies.Num(), ImpulseCmKgS.Size());
}

void UContactSoldierBodyComponent::PushRagdoll(const FVector& ImpulseCmKgS, const FVector& HitLocation)
{
	USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!bRagdoll || !Drv || ImpulseCmKgS.IsNearlyZero()) { return; }
	if (QuietChecks > 0) { SetRagdollDamping(Drv, 0.08f, 0.25f); QuietChecks = 0; }
	Drv->WakeAllRigidBodies();
	const FVector Dir = ImpulseCmKgS.GetSafeNormal();
	const float VelCmS = FMath::Clamp(static_cast<float>(ImpulseCmKgS.Size()) * 0.055f, 25.f, 200.f);
	Drv->AddImpulse(Dir * (VelCmS * 0.55f), TEXT("pelvis"), true);
	Drv->AddImpulse(Dir * (VelCmS * 0.60f), Drv->FindClosestBone(HitLocation), true);
}

void UContactSoldierBodyComponent::Thrash(float Intensity, float DeltaSeconds)
{
	// Disabled: continuous impulses (even small ones) kept re-exciting the physics asset into a violent shake.
	// Pain writhe can return later as a short one-shot montage, not per-tick forces.
	(void)Intensity;
	(void)DeltaSeconds;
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

void UContactSoldierBodyComponent::StopRagdoll(float BlendSeconds)
{
	USkeletalMeshComponent* Drv = DriverComp.Get();
	if (!bRagdoll || !Drv) { return; }
	++PoseBlendSerial;
	PoseBlendSeconds = BlendSeconds;
	bToneSettled = true;
	ClearPulls();
	ClearLeash();
	Drv->bPauseAnims = false;
	Drv->bUpdateJointsFromAnimation = true;
#if ENGINE_MAJOR_VERSION >= 5
	Drv->bEnableAnimation = true;
#endif
	Drv->SetSimulatePhysics(false);
	Drv->SetAllBodiesSimulatePhysics(false);
	Drv->SetPhysicsBlendWeight(0.f);
	Drv->bBlendPhysics = false;
	Drv->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Drv->bRenderInMainPass = true;
	Drv->bRenderInDepthPass = true;
	Drv->SetVisibility(false, false);   // back to invisible pose driver
	Drv->SetCastShadow(false);
	Drv->PhysicsTransformUpdateMode = EPhysicsTransformUpdateMode::SimulationUpatesComponentTransform;
	Drv->SetBoundsScale(1.0f);
	RemoveTickPrerequisiteComponent(Drv);
	SetBoundsScale(1.0f);
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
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
	// The component has just moved back to the capsule: draw the body where it lies from there, or it is seen displaced for a frame.
	TickAnimation(0.f, false);
	RefreshBoneTransforms();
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
	// FP hands (gloves) are owned by SetOwnerFirstPersonArmsHidden Ã¢â‚¬â€ do not force them here.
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
	// Optional FP hands copy (dev): normal play keeps the real arms on the body.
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
	// Keep only the hands/fingers Ã¢â‚¬â€ any forearm/sleeve near the chest lens shows its interior.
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
	if (bRagdoll && DriverComp.IsValid()) { UpdateMuscleTone(DriverComp.Get(), DeltaTime); UpdateRest(DriverComp.Get(), DeltaTime); }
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
