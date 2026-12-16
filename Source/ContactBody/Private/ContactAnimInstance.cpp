// CONTACT - ContactBody: procedural third-person animation.

#include "ContactAnimInstance.h"
#include "ContactCharacter.h"
#include "ContactMovementComponent.h"
#include "ContactMath.h"
#include "ContactLog.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSyncScope.h"
#include "Animation/BlendSpace.h"
#include "AnimationRuntime.h"
#include "Animation/AnimationPoseData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"

namespace
{
	// ---- local-space pose helpers ----
	FQuat CSRotation(const FCompactPose& P, FCompactPoseBoneIndex B)
	{
		const FBoneContainer& BC = P.GetBoneContainer();
		FQuat Q = P[B].GetRotation();
		for (FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(B); Parent.GetInt() != INDEX_NONE; Parent = BC.GetParentBoneIndex(Parent))
		{
			Q = P[Parent].GetRotation() * Q;
		}
		return Q;
	}

	FTransform CSTransform(const FCompactPose& P, FCompactPoseBoneIndex B)
	{
		const FBoneContainer& BC = P.GetBoneContainer();
		FTransform T = P[B];
		for (FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(B); Parent.GetInt() != INDEX_NONE; Parent = BC.GetParentBoneIndex(Parent))
		{
			T = T * P[Parent];
		}
		return T;
	}

	FQuat ParentCSRotation(const FCompactPose& P, FCompactPoseBoneIndex B)
	{
		const FBoneContainer& BC = P.GetBoneContainer();
		const FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(B);
		return Parent.GetInt() == INDEX_NONE ? FQuat::Identity : CSRotation(P, Parent);
	}

	/** Rotate a bone (and, through the hierarchy, everything below it) by a rotation expressed in component space. */
	void RotateBoneCS(FCompactPose& P, FCompactPoseBoneIndex B, const FQuat& DeltaCS)
	{
		if (B.GetInt() == INDEX_NONE)
		{
			return;
		}
		const FQuat ParentCS = ParentCSRotation(P, B);
		const FQuat NewLocal = ParentCS.Inverse() * DeltaCS * ParentCS * P[B].GetRotation();
		P[B].SetRotation(NewLocal.GetNormalized());
	}

	void TranslateBoneCS(FCompactPose& P, FCompactPoseBoneIndex B, const FVector& DeltaCS)
	{
		if (B.GetInt() == INDEX_NONE)
		{
			return;
		}
		const FQuat ParentCS = ParentCSRotation(P, B);
		P[B].SetTranslation(P[B].GetTranslation() + ParentCS.UnrotateVector(DeltaCS));
	}

	/** Analytic two-bone IK in component space; the knee is steered toward KneeHintCS. */
	bool SolveLeg(FCompactPose& P, FCompactPoseBoneIndex Thigh, FCompactPoseBoneIndex Calf, FCompactPoseBoneIndex Foot, const FVector& Target, float Weight, const FVector& KneeHintCS)
	{
		if (Thigh.GetInt() == INDEX_NONE || Calf.GetInt() == INDEX_NONE || Foot.GetInt() == INDEX_NONE || Weight <= 0.001f)
		{
			return false;
		}
		const FVector A = CSTransform(P, Thigh).GetLocation();
		const FVector B = CSTransform(P, Calf).GetLocation();
		const FVector C = CSTransform(P, Foot).GetLocation();
		const double L1 = (B - A).Size();
		const double L2 = (C - B).Size();
		if (L1 < 1.0 || L2 < 1.0)
		{
			return false;
		}
		const FVector Goal = C + (Target - C) * Weight;
		const FVector AT = Goal - A;
		double D = AT.Size();
		const double MaxReach = (L1 + L2) * 0.9995;
		const double MinReach = FMath::Abs(L1 - L2) + 1.0;
		D = FMath::Clamp(D, MinReach, MaxReach);
		const FVector Dir = AT.GetSafeNormal();
		const FVector GoalClamped = A + Dir * D;

		const double Along = (L1 * L1 - L2 * L2 + D * D) / (2.0 * D);
		const double Height = FMath::Sqrt(FMath::Max(0.0, L1 * L1 - Along * Along));
		FVector Pole = KneeHintCS - Dir * FVector::DotProduct(KneeHintCS, Dir);
		if (Pole.SizeSquared() < 1e-6)
		{
			Pole = FVector::ForwardVector - Dir * Dir.X;
		}
		Pole.Normalize();
		const FVector NewKnee = A + Dir * Along + Pole * Height;

		RotateBoneCS(P, Thigh, FQuat::FindBetweenNormals((B - A).GetSafeNormal(), (NewKnee - A).GetSafeNormal()));
		const FVector FootNow = CSTransform(P, Foot).GetLocation();
		RotateBoneCS(P, Calf, FQuat::FindBetweenNormals((FootNow - NewKnee).GetSafeNormal(), (GoalClamped - NewKnee).GetSafeNormal()));
		return true;
	}

	FTransform RefPoseCS(const FBoneContainer& BC, FCompactPoseBoneIndex B)
	{
		FTransform T = BC.GetRefPoseTransform(B);
		for (FCompactPoseBoneIndex Parent = BC.GetParentBoneIndex(B); Parent.GetInt() != INDEX_NONE; Parent = BC.GetParentBoneIndex(Parent)) { T = T * BC.GetRefPoseTransform(Parent); }
		return T;
	}

	FCompactPoseBoneIndex ResolveBone(const FBoneContainer& BC, FName Name)
	{
		const int32 Mesh = BC.GetPoseBoneIndexForBoneName(Name);
		return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
	}

	/** Closes the fingers of both hands. Each joint is first put back to its reference rotation, then curled about the knuckle line
	    (the line from the index to the little finger, carried with the hand), so a pose does not depend on what the clip did to the fingers. */
	void ApplyFingerCurl(FCompactPose& P, const float Curl[2][5])
	{
		const FBoneContainer& BC = P.GetBoneContainer();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FCompactPoseBoneIndex Hand = ResolveBone(BC, Side == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r")));
			const FCompactPoseBoneIndex Index1 = ResolveBone(BC, ContactFingers::ManneyBone(Side, 1, 0)), Pinky1 = ResolveBone(BC, ContactFingers::ManneyBone(Side, 4, 0));
			const FCompactPoseBoneIndex Middle3 = ResolveBone(BC, ContactFingers::ManneyBone(Side, 2, 2));
			if (Hand.GetInt() == INDEX_NONE || Index1.GetInt() == INDEX_NONE || Pinky1.GetInt() == INDEX_NONE || Middle3.GetInt() == INDEX_NONE) { continue; }
			const FTransform HandRef = RefPoseCS(BC, Hand);
			const FVector Lateral = (RefPoseCS(BC, Pinky1).GetLocation() - RefPoseCS(BC, Index1).GetLocation()).GetSafeNormal();
			const FVector Along = (RefPoseCS(BC, Middle3).GetLocation() - HandRef.GetLocation()).GetSafeNormal();
			const FVector Normal = FVector::CrossProduct(Along, Lateral).GetSafeNormal();
			const FQuat Carry = CSRotation(P, Hand) * HandRef.GetRotation().Inverse();   // how far the hand has turned since the reference pose
			const double Sign = Side == 0 ? 1.0 : -1.0;   // a mirrored hand closes about the mirrored axis the other way round
			const FVector FingerAxis = Carry.RotateVector(Lateral);
			const FVector ThumbAxis = Carry.RotateVector((Lateral * FMath::Cos(FMath::DegreesToRadians(55.0)) + Normal * FMath::Sin(FMath::DegreesToRadians(55.0))).GetSafeNormal());
			for (int32 Finger = 0; Finger < 5; ++Finger)
			{
				const float C = FMath::Clamp(Curl[Side][Finger], 0.f, 1.f);
				for (int32 Joint = 0; Joint < 3; ++Joint)
				{
					const FCompactPoseBoneIndex Bone = ResolveBone(BC, ContactFingers::ManneyBone(Side, Finger, Joint));
					if (Bone.GetInt() == INDEX_NONE) { continue; }
					P[Bone].SetRotation(BC.GetRefPoseTransform(Bone).GetRotation());
					const float Deg = C * (Finger == 0 ? ContactFingers::MaxThumbFlexDeg[Joint] : ContactFingers::MaxFlexDeg[Joint]);
					if (Deg > 0.01f) { RotateBoneCS(P, Bone, FQuat(Finger == 0 ? ThumbAxis : FingerAxis, FMath::DegreesToRadians(static_cast<double>(Deg)) * Sign)); }
				}
			}
		}
	}

	/** Accumulates weighted poses into an output pose (running weighted average, one scratch pose). */
	struct FPoseMixer
	{
		FPoseContext& Out;
		FPoseContext Tmp;
		float WSum = 0.f;
		int32 Count = 0;
		FPoseMixer(FPoseContext& InOut, FAnimInstanceProxy* Proxy) : Out(InOut), Tmp(Proxy) {}

		template <typename TSampler>
		void Add(float W, TSampler&& Sample)
		{
			if (W < 0.002f)
			{
				return;
			}
			Tmp.ResetToRefPose();
			Sample(Tmp);
			if (WSum <= 0.f)
			{
				Out.Pose = Tmp.Pose;
				Out.Curve = Tmp.Curve;
				Out.CustomAttributes = Tmp.CustomAttributes;
			}
			else
			{
				FAnimationPoseData A(Out.Pose, Out.Curve, Out.CustomAttributes);
				const FAnimationPoseData B(Tmp.Pose, Tmp.Curve, Tmp.CustomAttributes);
				FAnimationRuntime::BlendTwoPosesTogetherInPlace(A, B, WSum / (WSum + W));
			}
			WSum += W;
			++Count;
		}
	};
}

// ---------------------------------------------------------------------------------------------------------------------
// Proxy
// ---------------------------------------------------------------------------------------------------------------------

void FContactAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	if (UContactAnimInstance* I = Cast<UContactAnimInstance>(InAnimInstance))
	{
		Inputs = I->Inputs;
		Tuning = I->Tuning;
	}
}

void FContactAnimProxy::EnsureNodes()
{
	if (bNodesInitialised)
	{
		return;
	}
	bNodesInitialised = true;
	FAnimationUpdateSharedContext SharedContext;
	FAnimationInitializeContext Ctx(this, &SharedContext);
	ForwardNode.Initialize_AnyThread(Ctx);
	StrafeNode.Initialize_AnyThread(Ctx);
	CrouchNode.Initialize_AnyThread(Ctx);
}

void FContactAnimProxy::Update(float DeltaSeconds)
{
	const float Dt = FMath::Max(DeltaSeconds, 0.f);
	LastDt = Dt;
	EnsureNodes();

	SmoothedSpeed += (Inputs.Speed2D - SmoothedSpeed) * ContactMath::LowPassAlpha(Dt, 0.06f);
	if (Inputs.Speed2D > 20.f)
	{
		SmoothedAngle += FMath::FindDeltaAngleDegrees(SmoothedAngle, Inputs.MoveAngleDeg) * ContactMath::LowPassAlpha(Dt, 0.10f);
	}

	const float IKRate = 1.f - FMath::Exp(-Dt * 26.f);
	for (int32 i = 0; i < 2; ++i)
	{
		// A foot must rise onto a step at once; it may settle back down more gently.
		SmoothedFootDz[i] += (Inputs.FootDz[i] - SmoothedFootDz[i]) * (Inputs.FootDz[i] > SmoothedFootDz[i] ? 1.f - FMath::Exp(-Dt * 70.f) : IKRate);
		SmoothedTiltPitch[i] += (Inputs.FootTiltPitchDeg[i] - SmoothedTiltPitch[i]) * IKRate;
		SmoothedTiltRoll[i] += (Inputs.FootTiltRollDeg[i] - SmoothedTiltRoll[i]) * IKRate;
	}
	const float TargetPelvis = FMath::Min(0.f, FMath::Min(Inputs.FootDz[0], Inputs.FootDz[1]));
	SmoothedPelvisDz += (TargetPelvis - SmoothedPelvisDz) * IKRate;
	IdleTime += Dt;

	// Drive the mannequin's blend spaces.
	ForwardNode.SetPosition(FVector(FMath::Min(SmoothedSpeed * Tuning.ForwardSpeedScale, 500.f), 0.0, 0.0));
	ForwardNode.SetPlayRate(Tuning.ForwardRate * RateAdapt);
	StrafeNode.SetPlayRate(Tuning.StrafeRate * RateAdapt);
	CrouchNode.SetPlayRate(Tuning.CrouchRate * RateAdapt);
	StrafeNode.SetPosition(FVector(SmoothedAngle, FMath::Clamp(SmoothedSpeed / Tuning.StrafeReferenceSpeed * 100.f, 0.f, 100.f), 0.0));
	CrouchNode.SetPosition(FVector(SmoothedAngle, FMath::Clamp(SmoothedSpeed / Tuning.CrouchReferenceSpeed * 100.f, 0.f, 100.f), 0.0));

	FAnimationUpdateSharedContext SharedContext;
	const FAnimationUpdateContext Ctx(this, Dt, &SharedContext);
	UE::Anim::TScopedGraphMessage<UE::Anim::FAnimSyncGroupScope> SyncScope(Ctx, Ctx);
	ForwardNode.UpdateAssetPlayer(Ctx);
	StrafeNode.UpdateAssetPlayer(Ctx);
	CrouchNode.UpdateAssetPlayer(Ctx);
}

void FContactAnimProxy::SampleIdle(FPoseContext& Dest) const
{
	if (!IdleSeq)
	{
		return;
	}
	FAnimationPoseData Data(Dest.Pose, Dest.Curve, Dest.CustomAttributes);
	const double T = FMath::Fmod(static_cast<double>(IdleTime), static_cast<double>(FMath::Max(IdleSeq->GetPlayLength(), 0.1f)));
	IdleSeq->GetAnimationPose(Data, FAnimExtractContext(T, false, FDeltaTimeRecord(), true));
}

bool FContactAnimProxy::Evaluate(FPoseContext& Output)
{
	Debug = FContactAnimDebug();
	EnsureNodes();
	const FBoneContainer& BC = Output.Pose.GetBoneContainer();
	if (!IdleSeq || !ForwardNode.GetBlendSpace() || !StrafeNode.GetBlendSpace() || !CrouchNode.GetBlendSpace())
	{
		Output.ResetToRefPose();
		return true;
	}
	if (BC.GetSerialNumber() != CachedBonesSerial)
	{
		CachedBonesSerial = BC.GetSerialNumber();
		const FAnimationCacheBonesContext Ctx(this);
		ForwardNode.CacheBones_AnyThread(Ctx);
		StrafeNode.CacheBones_AnyThread(Ctx);
		CrouchNode.CacheBones_AnyThread(Ctx);
	}

	const float S = FMath::Clamp(Inputs.StanceLevel, 0.f, 3.f);
	const float StandW = S < 1.f ? 1.f - S : 0.f;
	const float ProneT = FMath::Clamp(S - 2.f, 0.f, 1.f);
	const float CrouchW = (1.f - StandW) * (1.f - FMath::Clamp(ProneT * 2.f, 0.f, 1.f));
	const float StraightW = (1.f - StandW) - CrouchW; // standing idle, the lying-down base
	const float Forwardness = FMath::Clamp((FMath::Cos(FMath::DegreesToRadians(SmoothedAngle)) - 0.5f) / 0.5f, 0.f, 1.f);
	const float ForwardW = FMath::Clamp((SmoothedSpeed - 15.f) / 40.f, 0.f, 1.f) * Forwardness;
	Debug.StandWeight = StandW;
	Debug.CrouchWeight = CrouchW;
	Debug.ForwardWeight = ForwardW;

	FPoseMixer Mix(Output, this);
	Mix.Add(StandW * (1.f - ForwardW), [this](FPoseContext& D) { StrafeNode.Evaluate_AnyThread(D); });
	Mix.Add(StandW * ForwardW, [this](FPoseContext& D) { ForwardNode.Evaluate_AnyThread(D); });
	Mix.Add(CrouchW, [this](FPoseContext& D) { CrouchNode.Evaluate_AnyThread(D); });
	Mix.Add(StraightW, [this](FPoseContext& D) { SampleIdle(D); });
	Debug.PosesBlended = Mix.Count;
	if (Mix.Count == 0)
	{
		Output.ResetToRefPose();
		return true;
	}

	// ---- bones ----
	auto Resolve = [&BC](FName Name) -> FCompactPoseBoneIndex
	{
		const int32 PoseIndex = BC.GetPoseBoneIndexForBoneName(Name);
		return PoseIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(PoseIndex));
	};
	FCompactPose& Pose = Output.Pose;
	const FCompactPoseBoneIndex Pelvis = Resolve(Bones.Pelvis);
	FCompactPoseBoneIndex Spine[3], Neck[2], Thigh[2], Calf[2], Foot[2];
	for (int32 i = 0; i < 3; ++i) { Spine[i] = Resolve(Bones.Spine[i]); }
	for (int32 i = 0; i < 2; ++i) { Neck[i] = Resolve(Bones.Neck[i]); Thigh[i] = Resolve(Bones.Thigh[i]); Calf[i] = Resolve(Bones.Calf[i]); Foot[i] = Resolve(Bones.Foot[i]); }
	const FCompactPoseBoneIndex Head = Resolve(Bones.Head);
	Debug.bBonesResolved = Pelvis.GetInt() != INDEX_NONE && Head.GetInt() != INDEX_NONE && Foot[0].GetInt() != INDEX_NONE && Foot[1].GetInt() != INDEX_NONE;
	if (!Debug.bBonesResolved)
	{
		return true;
	}

	const FQuat CompRot = GetComponentTransform().GetRotation();
	const FQuat HipWorld = FRotator(0.f, Inputs.HipYawDeg, 0.f).Quaternion();
	auto WorldDeltaToCS = [&CompRot](const FQuat& DeltaWorld) { return CompRot.Inverse() * DeltaWorld * CompRot; };
	// A rotator expressed in the hip frame (so "pitch" is about the hips' right axis, "yaw" about up).
	auto HipFrame = [&](const FRotator& R) { return WorldDeltaToCS(HipWorld * R.Quaternion() * HipWorld.Inverse()); };
	const FVector ForwardCS = CompRot.UnrotateVector(HipWorld.GetForwardVector());

	// Animated foot positions (before any procedural change), the IK targets are relative to these.
	FVector FootAnimated[2];
	for (int32 i = 0; i < 2; ++i)
	{
		FootAnimated[i] = CSTransform(Pose, Foot[i]).GetLocation();
		Debug.FootCSAnimated[i] = FootAnimated[i];
	}

	// ---- foot lock and stride matching ----
	// A foot that the clip has put on the ground is pinned to the world point where it landed; the body moves on above it. How far the
	// animated foot would have slid against that point also tells us whether the clip is playing too fast or too slow for the real
	// ground speed, and the playback rate is trimmed accordingly.
	FVector LockDeltaCS[2] = { FVector::ZeroVector, FVector::ZeroVector };
	{
		const FTransform CompXf = GetComponentTransform();
		const FVector CompLoc = CompXf.GetLocation();
		const float Dt = LastDt;
		LastDt = 0.f;   // one evaluation per update
		FVector BodyV = (bHavePrevComp && Dt > 1e-4f) ? (CompLoc - PrevCompLoc) / Dt : FVector::ZeroVector;
		BodyV.Z = 0.0;
		const float BodySpeed = static_cast<float>(BodyV.Size());
		const bool bActive = Dt > 1e-4f && Inputs.bGrounded && Inputs.bIKEnabled && S < 1.5f && BodySpeed > 40.f;
		const FVector Dir = BodySpeed > 1.f ? BodyV / BodySpeed : FVector::ForwardVector;
		float AdaptSum = 0.f; int32 AdaptN = 0;
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector Wa = CompXf.TransformPosition(FootAnimated[i]);
			const float H = FootAnimated[i].Z;
			MinFootH[i] = FMath::Min(H, MinFootH[i] + 1.5f * FMath::Max(Dt, 0.f));
			if (bActive)
			{
				// How fast the animated foot moves back relative to the body (a planted foot goes back at the body's own speed).
				const FVector FootV = (Wa - PrevFootAnimWorld[i]) / Dt;
				const float Back = BodySpeed - static_cast<float>(FVector::DotProduct(FVector(FootV.X, FootV.Y, 0.0), Dir));
				if (!bFootLocked[i])
				{
					if (H < MinFootH[i] + 2.f && Back > 0.4f * BodySpeed) { bFootLocked[i] = true; FootLockWorld[i] = Wa; }
				}
				else
				{
					const FVector Drift(FootLockWorld[i].X - Wa.X, FootLockWorld[i].Y - Wa.Y, 0.0);
					if (H > MinFootH[i] + 3.5f || Back < 0.1f * BodySpeed || Drift.Size() > 24.0) { bFootLocked[i] = false; }
				}
				if (bFootLocked[i] && FootLockBlend[i] > 0.4f)
				{
					AdaptSum += FMath::Clamp(BodySpeed / FMath::Max(Back, BodySpeed * 0.3f), 0.6f, 1.7f);
					++AdaptN;
				}
			}
			else { bFootLocked[i] = false; }
			FootLockBlend[i] = FMath::FInterpConstantTo(FootLockBlend[i], bFootLocked[i] ? 1.f : 0.f, Dt, 14.f);
			if (FootLockBlend[i] > 0.001f)
			{
				const FVector Delta(FootLockWorld[i].X - Wa.X, FootLockWorld[i].Y - Wa.Y, 0.0);
				LockDeltaCS[i] = CompXf.InverseTransformVector(Delta) * FootLockBlend[i];
			}
			// A foot that is not planted swings with real clearance, so it does not scuff along the ground.
			if (bActive) { LockDeltaCS[i].Z += 4.5f * (1.f - FootLockBlend[i]) * FMath::Clamp(BodySpeed / 100.f, 0.f, 1.f); }
			Debug.FootLockBlend[i] = FootLockBlend[i];
			PrevFootAnimWorld[i] = Wa;
		}
		if (AdaptN > 0)
		{
			const float Sample = AdaptSum / AdaptN;
			RateAdapt = FMath::Clamp(RateAdapt + (RateAdapt * Sample - RateAdapt) * ContactMath::LowPassAlpha(Dt, 0.35f), 0.6f, 1.8f);
		}
		else if (!bActive) { RateAdapt += (1.f - RateAdapt) * ContactMath::LowPassAlpha(Dt, 0.5f); }
		Debug.StrideRateAdapt = RateAdapt;
		PrevCompLoc = CompLoc;
		bHavePrevComp = true;
	}
	// ---- stance adjustments ----
	if (S > 1.f)
	{
		const float Kneel = FMath::Clamp(S - 1.f, 0.f, 1.f);
		TranslateBoneCS(Pose, Pelvis, FVector(0.f, 0.f, -7.f * Kneel));
	}
	if (ProneT > 0.001f)
	{
		const float PelvisZ = CSTransform(Pose, Pelvis).GetLocation().Z;
		const float TargetZ = 17.f;
		TranslateBoneCS(Pose, Pelvis, FVector(0.f, 0.f, (TargetZ - PelvisZ) * ProneT));
		RotateBoneCS(Pose, Pelvis, HipFrame(FRotator(-90.f * ProneT, 0.f, 0.f)));
		// Face the horizon again: the neck and head undo the body's pitch.
		RotateBoneCS(Pose, Neck[0], HipFrame(FRotator(55.f * ProneT, 0.f, 0.f)));
		RotateBoneCS(Pose, Head, HipFrame(FRotator(30.f * ProneT, 0.f, 0.f)));
	}

	// ---- torso twist and head look (the mouse drives the head; the chest follows with a lag) ----
	{
		for (int32 i = 0; i < 3; ++i)
		{
			RotateBoneCS(Pose, Spine[i], HipFrame(FRotator(0.f, Inputs.TorsoTwistDeg / 3.f, 0.f)));
		}
		const float HeadYaw = Inputs.HeadYawRelDeg;
		const float HeadPitch = FMath::Clamp(Inputs.HeadPitchDeg, -80.f, 80.f);
		const float W0 = 0.35f, W1 = 0.25f, W2 = 0.40f;
		RotateBoneCS(Pose, Neck[0], HipFrame(FRotator(HeadPitch * W0, HeadYaw * W0, 0.f)));
		RotateBoneCS(Pose, Neck[1], HipFrame(FRotator(HeadPitch * W1, HeadYaw * W1, 0.f)));
		RotateBoneCS(Pose, Head, HipFrame(FRotator(HeadPitch * W2, HeadYaw * W2, 0.f)));
	}

	// ---- leaning round cover: the trunk tips sideways about the hips (the head keeps level with the tilt, as the camera does) ----
	if (!FMath::IsNearlyZero(Inputs.LeanDeg, 0.2f))
	{
		const float W[3] = { 0.30f, 0.35f, 0.35f };
		for (int32 i = 0; i < 3; ++i)
		{
			RotateBoneCS(Pose, Spine[i], HipFrame(FRotator(0.f, 0.f, Inputs.LeanDeg * W[i])));
		}
	}

	// ---- flinch: the trunk is shoved the way the round was going, and the part that was hit shows it ----
	if (Inputs.Hit.IsActive())
	{
		const FContactHitReaction& H = Inputs.Hit;
		const float E = H.Weight() * H.StrengthDeg;
		const float Pitch = -H.PushHip.X * E;   // pushed forward leans forward (negative pitch), pushed back leans back
		const float Roll = H.PushHip.Y * E;
		const bool bHead = H.Region == 0;
		const bool bLeg = H.Region == 4 || H.Region == 5;
		const bool bArm = H.Region == 2 || H.Region == 3;
		const float Trunk = bHead ? 0.5f : (bLeg ? 0.6f : 1.f);
		const float W[3] = { 0.25f, 0.35f, 0.40f };
		for (int32 i = 0; i < 3; ++i)
		{
			RotateBoneCS(Pose, Spine[i], HipFrame(FRotator(Pitch * W[i] * Trunk, 0.f, Roll * W[i] * Trunk)));
		}
		// The head follows the trunk a beat late, and a head shot snaps it.
		const float HeadGain = bHead ? 1.9f : 0.45f;
		RotateBoneCS(Pose, Neck[0], HipFrame(FRotator(Pitch * 0.35f * HeadGain, H.PushHip.Y * E * 0.5f * HeadGain, 0.f)));
		RotateBoneCS(Pose, Head, HipFrame(FRotator(Pitch * 0.45f * HeadGain, 0.f, 0.f)));
		if (bLeg) { TranslateBoneCS(Pose, Pelvis, FVector(0.f, 0.f, -0.55f * E)); }                 // the leg gives: the hips drop a few centimetres
		if (bArm) { RotateBoneCS(Pose, Spine[2], HipFrame(FRotator(0.f, (H.Region == 2 ? -1.f : 1.f) * E * 0.5f, 0.f))); }   // the shoulder is dragged round
	}

	// ---- whole-body action (vault, climb, drag): lean the trunk over, the head stays up ----
	const FContactActionPose& Act = Inputs.Action;
	if (Act.IsActive())
	{
		if (!FMath::IsNearlyZero(Act.PelvisDz)) { TranslateBoneCS(Pose, Pelvis, FVector(0.f, 0.f, Act.PelvisDz * Act.Alpha)); }
		const float Lean = Act.LeanDeg * Act.Alpha;
		for (int32 i = 0; i < 3; ++i)
		{
			RotateBoneCS(Pose, Spine[i], HipFrame(FRotator(-Lean / 3.f, 0.f, 0.f)));
		}
		RotateBoneCS(Pose, Neck[0], HipFrame(FRotator(Lean * 0.35f, 0.f, 0.f)));
		RotateBoneCS(Pose, Head, HipFrame(FRotator(Lean * 0.30f, 0.f, 0.f)));
	}

	// ---- arms: both wrists to the grips of the carried rifle ----
	if (Inputs.bHasHeldItem)
	{
		const FTransform WorldToComponent = GetComponentTransform().Inverse();
		const FVector Grip[2] =
		{
			WorldToComponent.TransformPosition(Inputs.bLeftHandOverride ? Inputs.LeftHandOverrideWorld : Inputs.HeldItemWorld.TransformPosition(Inputs.HeldLeftGripLocal)),
			WorldToComponent.TransformPosition(Inputs.HeldItemWorld.TransformPosition(Inputs.HeldRightGripLocal)),
		};
		for (int32 i = 0; i < 2; ++i)
		{
			const FCompactPoseBoneIndex Up = Resolve(Bones.UpperArm[i]), Low = Resolve(Bones.LowerArm[i]), Hand = Resolve(Bones.Hand[i]);
			// Elbows hang down and a little outward.
			const FVector Hint = CompRot.UnrotateVector(HipWorld.RotateVector(FVector(-0.3, i == 0 ? -0.55 : 0.55, -1.0)));
			SolveLeg(Pose, Up, Low, Hand, Grip[i], 1.f, Hint);
			Debug.HandTargetCS[i] = Grip[i];
			if (Hand.GetInt() != INDEX_NONE) { Debug.HandCS[i] = CSTransform(Pose, Hand).GetLocation(); }
		}
	}

	// ---- action hands: gripping a ledge, a casualty's harness ----
	if (Act.IsActive())
	{
		const FTransform WorldToComponent = GetComponentTransform().Inverse();
		for (int32 i = 0; i < 2; ++i)
		{
			const float W = Act.HandAlpha[i] * Act.Alpha;
			if (W <= 0.001f) { continue; }
			const FCompactPoseBoneIndex Up = Resolve(Bones.UpperArm[i]), Low = Resolve(Bones.LowerArm[i]), Hand = Resolve(Bones.Hand[i]);
			const FVector Hint = CompRot.UnrotateVector(HipWorld.RotateVector(FVector(-0.3, i == 0 ? -0.55 : 0.55, -1.0)));
			SolveLeg(Pose, Up, Low, Hand, WorldToComponent.TransformPosition(Act.HandWorld[i]), W, Hint);
			Debug.HandTargetCS[i] = WorldToComponent.TransformPosition(Act.HandWorld[i]);
			if (Hand.GetInt() != INDEX_NONE) { Debug.HandCS[i] = CSTransform(Pose, Hand).GetLocation(); }
		}
	}

	// ---- foot IK ----
	const float IKWeight = (Inputs.bIKEnabled && Inputs.bGrounded) ? FMath::Clamp(1.f - (S - 2.f) * 2.f, 0.f, 1.f) : 0.f;
	if (IKWeight > 0.001f)
	{
		TranslateBoneCS(Pose, Pelvis, FVector(0.f, 0.f, SmoothedPelvisDz));
		Debug.PelvisDrop = SmoothedPelvisDz;
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector Target = FootAnimated[i] + FVector(0.f, 0.f, SmoothedFootDz[i]) + LockDeltaCS[i];
			if (SolveLeg(Pose, Thigh[i], Calf[i], Foot[i], Target, IKWeight, ForwardCS))
			{
				// The sole follows the slope (limited so ankles stay plausible).
				const float TiltPitch = FMath::Clamp(SmoothedTiltPitch[i], -25.f, 25.f) * IKWeight;
				const float TiltRoll = FMath::Clamp(SmoothedTiltRoll[i], -20.f, 20.f) * IKWeight;
				RotateBoneCS(Pose, Foot[i], HipFrame(FRotator(TiltPitch, 0.f, TiltRoll)));
			}
		}
	}

	// ---- action feet: a foot on the wall or on the ledge, legs tucked over an obstacle ----
	if (Act.IsActive())
	{
		const FTransform WorldToComponent = GetComponentTransform().Inverse();
		for (int32 i = 0; i < 2; ++i)
		{
			const float W = Act.FootAlpha[i] * Act.Alpha;
			if (W > 0.001f)
			{
				SolveLeg(Pose, Thigh[i], Calf[i], Foot[i], WorldToComponent.TransformPosition(Act.FootWorld[i]), W, ForwardCS);
			}
		}
	}

	{
		// A gripping hand closes around what it holds.
		float Curl[2][5];
		FMemory::Memcpy(Curl, Inputs.HandCurl, sizeof(Curl));
		if (Act.IsActive())
		{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float G = Act.GripCurl[Side] * Act.HandAlpha[Side] * Act.Alpha;
				for (int32 F = 0; F < 5; ++F) { Curl[Side][F] = FMath::Max(Curl[Side][F], G * (F == 0 ? 0.6f : 1.f)); }
			}
		}
		ApplyFingerCurl(Pose, Curl);
	}

	for (int32 i = 0; i < 2; ++i)
	{
		Debug.FootCS[i] = CSTransform(Pose, Foot[i]).GetLocation();
	}
	Debug.PelvisCS = CSTransform(Pose, Pelvis).GetLocation();
	Debug.HeadCS = CSTransform(Pose, Head).GetLocation();
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Instance
// ---------------------------------------------------------------------------------------------------------------------

FAnimInstanceProxy* UContactAnimInstance::CreateAnimInstanceProxy()
{
	return new FContactAnimProxy(this);
}

void UContactAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	FContactAnimProxy& Proxy = GetProxyOnGameThread<FContactAnimProxy>();
	auto Dir = [](const TCHAR* Name) { return FString(ContactBodyAssets::AnimDir) + Name + TEXT(".") + Name; };
	ForwardSpace = LoadObject<UBlendSpace>(nullptr, *Dir(TEXT("BS_MM_WalkRun")));
	StrafeSpace = LoadObject<UBlendSpace>(nullptr, *Dir(TEXT("BS_MM_WalkRunStrafe")));
	CrouchSpace = LoadObject<UBlendSpace>(nullptr, *Dir(TEXT("BS_MM_CrouchStrafe")));
	IdleClip = LoadObject<UAnimSequence>(nullptr, *Dir(TEXT("MM_Idle")));
	bAssetsLoaded = ForwardSpace && StrafeSpace && CrouchSpace && IdleClip;
	if (!bAssetsLoaded)
	{
		UE_LOG(LogContact, Warning, TEXT("Mannequin locomotion assets are missing: the third-person body will stay in the reference pose."));
	}
	Proxy.ForwardNode.SetBlendSpace(ForwardSpace);
	Proxy.StrafeNode.SetBlendSpace(StrafeSpace);
	Proxy.CrouchNode.SetBlendSpace(CrouchSpace);
	Proxy.IdleSeq = IdleClip;
}

const FContactAnimProxy& UContactAnimInstance::GetContactProxy() const
{
	return const_cast<UContactAnimInstance*>(this)->GetProxyOnGameThread<FContactAnimProxy>();
}

const FContactAnimDebug& UContactAnimInstance::GetDebug() const
{
	return GetContactProxy().Debug;
}

void UContactAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (bDriveFromCharacter)
	{
		FillInputsFromCharacter(DeltaSeconds);
	}
}

void UContactAnimInstance::FillInputsFromCharacter(float DeltaSeconds)
{
	const AContactCharacter* C = Cast<AContactCharacter>(TryGetPawnOwner());
	USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (!C || !Mesh)
	{
		return;
	}
	const FContactBodyMotion& M = C->GetBodyMotion();
	FContactAnimInputs In;
	In.StanceLevel = M.StanceLevel;
	In.Speed2D = M.Speed2D;
	In.MoveAngleDeg = M.Speed2D > 5.f ? FMath::RadiansToDegrees(FMath::Atan2(M.LocalVelocity.Y, M.LocalVelocity.X)) : 0.f;
	In.HipYawDeg = M.HipRotation.Yaw;
	In.TorsoTwistDeg = FMath::FindDeltaAngleDegrees(M.HipRotation.Yaw, M.TorsoYaw);
	In.LeanDeg = M.Lean * 18.f;   // the same angle the chest camera tips by (ContactChestRig.cpp)
	const FRotator Head = C->IsLocallyControlled() ? M.HeadRotation : C->GetBaseAimRotation();
	In.HeadYawRelDeg = C->IsLocallyControlled() ? FMath::FindDeltaAngleDegrees(M.TorsoYaw, Head.Yaw) : 0.f;
	In.HeadPitchDeg = FRotator::NormalizeAxis(Head.Pitch);   // control/replicated pitch is 0..360: looking slightly down is 350, which must not read as "up"
	In.bGrounded = M.bGrounded;
	In.bIKEnabled = bAllowFootIK;
	In.bHasHeldItem = C->bHasHeldItem;
	In.HeldItemWorld = C->HeldItemWorld;
	In.HeldRightGripLocal = C->HeldRightGripLocal;
	In.HeldLeftGripLocal = C->HeldLeftGripLocal;
	In.bLeftHandOverride = C->bHasLeftHandOverride;
	In.LeftHandOverrideWorld = C->LeftHandOverrideWorld;
	FMemory::Memcpy(In.HandCurl, C->HandCurl, sizeof(In.HandCurl));
	In.Action = C->ActionPose;
	In.Hit = C->HitReaction;
	if (In.Action.IsActive() && In.Action.bFreezeLocomotion)
	{
		In.Speed2D = 0.f;
		In.bHasHeldItem = false;
	}

	// ---- ground under each foot ----
	const FContactBoneNames Names;
	const float GroundZ = Mesh->GetComponentLocation().Z; // the mesh origin is kept on the floor by the character
	UWorld* World = GetWorld();
	if (World && M.bGrounded && M.StanceLevel < 2.5f)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactFootIK), false, C);
		const FQuat HipQ = FRotator(0.f, M.HipRotation.Yaw, 0.f).Quaternion();
		const FVector Fwd = HipQ.GetForwardVector();
		const float Dt = FMath::Max(DeltaSeconds, 1e-3f);
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector FootWorld = Mesh->GetBoneLocation(Names.Foot[i], EBoneSpaces::WorldSpace);
			// Look a little ahead along the foot's own motion so a swinging foot is already clear of the next step edge.
			FVector Velocity = bHavePrevFoot ? (FootWorld - PrevFootWorld[i]) / Dt : FVector::ZeroVector;
			Velocity.Z = 0.0;
			const FVector LookFar = FootWorld + Velocity.GetClampedToMaxSize(700.0) * 0.10;
			const FVector LookNear = FootWorld + Velocity.GetClampedToMaxSize(700.0) * 0.05;
			// The sole is carried by the highest ground anywhere in its footprint (heel, ankle, toe).
			double Highest = -1e9;
			FHitResult AnkleHit;
			bool bAnkleHit = false;
			for (const FVector& Centre : { FootWorld, LookNear, LookFar })
			{
				for (const double Off : { -8.0, 0.0, 12.0 })
				{
					const FVector Q = Centre + Fwd * Off;
					FHitResult Hit;
					if (World->LineTraceSingleByChannel(Hit, FVector(Q.X, Q.Y, GroundZ + 70.f), FVector(Q.X, Q.Y, GroundZ - 70.f), ECC_Visibility, Params) && !Hit.bStartPenetrating)
					{
						Highest = FMath::Max(Highest, Hit.ImpactPoint.Z);
						if (Off == 0.0 && Centre.Equals(LookFar)) { AnkleHit = Hit; bAnkleHit = true; }
					}
				}
			}
			if (Highest > -1e8)
			{
				In.FootDz[i] = FMath::Clamp(static_cast<float>(Highest - GroundZ), -40.f, 40.f);
				if (bAnkleHit)
				{
					const FVector N = HipQ.UnrotateVector(AnkleHit.ImpactNormal);
					In.FootTiltPitchDeg[i] = FMath::RadiansToDegrees(FMath::Atan2(-N.X, N.Z));
					In.FootTiltRollDeg[i] = FMath::RadiansToDegrees(FMath::Atan2(N.Y, N.Z));
				}
			}
			PrevFootWorld[i] = FootWorld;
		}
		bHavePrevFoot = true;
	}
	else
	{
		bHavePrevFoot = false;
	}
	Inputs = In;
	(void)DeltaSeconds;
}


FName ContactFingers::ManneyBone(int32 Side, int32 Finger, int32 Joint)
{
	static const TCHAR* Names[5] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
	return FName(*FString::Printf(TEXT("%s_%02d_%s"), Names[FMath::Clamp(Finger, 0, 4)], Joint + 1, Side == 0 ? TEXT("l") : TEXT("r")));
}

FName ContactFingers::SoldierBone(int32 Side, int32 Finger, int32 Joint)
{
	static const TCHAR* Names[5] = { TEXT("Thumb"), TEXT("Index"), TEXT("Middle"), TEXT("Ring"), TEXT("Pinky") };
	return FName(*FString::Printf(TEXT("%sHand%s%d"), Side == 0 ? TEXT("Left") : TEXT("Right"), Names[FMath::Clamp(Finger, 0, 4)], Joint + 1));
}
