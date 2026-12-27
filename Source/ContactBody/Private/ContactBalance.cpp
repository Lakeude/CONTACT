// CONTACT - ContactBody

#include "ContactBalance.h"
#include "ContactAnimInstance.h"
#include "ContactStance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"

namespace
{
	constexpr float kMaxSubstep = 1.f / 90.f;
	constexpr float kShoveFade = 0.5f;         // s: the shove dies away as the planted leg pushes back
	constexpr float kSwayOmega = 5.65f;        // the hips and trunk swing out and are brought back, without ringing like a spring
	constexpr float kSwayZeta = 0.8f;
	constexpr float kDipOmega = 9.f;
	constexpr float kDipZeta = 0.6f;
	constexpr float kMaxLeanDeg = 26.f;
	constexpr float kMaxStepCm = 62.f;         // furthest a foot lands from under the body
	constexpr float kReactionSeconds = 0.07f;  // before the first foot leaves the ground
	constexpr float kToppleLeanDeg = 44.f;     // how far over the trunk is when the ragdoll takes him
	constexpr float kTopplePelvisDeg = 24.f;   // the share of it the pelvis makes
	constexpr float kToppleSwayCm = 28.f;
	constexpr float kToppleDipCm = 33.f;       // the knees give
	constexpr float kWaitSeconds = 0.6f;       // a client that has gone over waits this long for the server to say so
	constexpr float kFadeSeconds = 0.3f;
	constexpr float kLegCm = 84.f;             // hip joint to ankle, nearly straight
	constexpr float kAnkleCm = 13.f;
	constexpr float kHipJointCm = 9.f;         // to the side of the middle
	constexpr uint8 kArmL = 2, kArmR = 3, kLegL = 4, kLegR = 5;

	FVector Flat(const FVector& V) { return FVector(V.X, V.Y, 0.0); }
	float SideSign(int32 Side) { return Side == 0 ? -1.f : 1.f; }

	template <typename T>
	void Spring(T& X, T& V, float Omega, float Zeta, float Dt)
	{
		V += (X * (-Omega * Omega) - V * (2.f * Zeta * Omega)) * Dt;
		X += V * Dt;
	}
}

FContactBalanceContext FContactBalanceContext::For(const ACharacter& Character, float StanceLevel)
{
	FContactBalanceContext C;
	const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	C.Floor = Character.GetActorLocation() - FVector(0.0, 0.0, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 88.f);
	C.HipYawDeg = Character.GetActorRotation().Yaw;
	C.Velocity = Character.GetVelocity();
	C.HipHeight = ContactStance::Sample(StanceLevel).HipHeight;
	if (const USkeletalMeshComponent* Mesh = Character.GetMesh())
	{
		if (const UContactAnimInstance* Anim = Cast<UContactAnimInstance>(Mesh->GetAnimInstance()))
		{
			const FContactAnimDebug& Drawn = Anim->GetDebug();
			if (Drawn.bBonesResolved && !Drawn.FootCS[0].Equals(Drawn.FootCS[1], 0.1))
			{
				C.bHaveFeet = true;
				for (int32 i = 0; i < 2; ++i)
				{
					C.AnimatedFoot[i] = Mesh->GetComponentTransform().TransformPosition(Drawn.FootCSAnimated[i]);
					C.ShownFoot[i] = Mesh->GetComponentTransform().TransformPosition(Drawn.FootCS[i]);
				}
			}
		}
	}
	const ACharacter* Who = &Character;
	const double FloorZ = C.Floor.Z;
	C.Ground = [Who, FloorZ](const FVector& At, double& OutZ)
	{
		const UWorld* World = Who->GetWorld();
		if (!World) { return false; }
		FHitResult Hit;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactBalanceStep), false, Who);
		if (!World->LineTraceSingleByChannel(Hit, FVector(At.X, At.Y, FloorZ + 45.0), FVector(At.X, At.Y, FloorZ - 45.0), ECC_Visibility, Params) || Hit.bStartPenetrating) { return false; }
		OutZ = Hit.ImpactPoint.Z;
		return true;
	};
	return C;
}

float FContactBalance::ShoveFromEnergy(float EnergyJ)
{
	return FMath::Clamp(45.f + 0.05f * FMath::Max(EnergyJ, 0.f), 60.f, 260.f);
}

float FContactBalance::SecondsOnFeet(float EnergyJ, uint8 Region)
{
	const float Seconds = FMath::GetMappedRangeValueClamped(FVector2f(400.f, 2200.f), FVector2f(1.6f, 1.1f), EnergyJ);
	return Seconds * (Region == kLegL || Region == kLegR ? 0.75f : 1.f);
}

float FContactBalance::Vary(int32 Which) const
{
	return FRandomStream(static_cast<int32>(HashCombine(Seed, ::GetTypeHash(Which)))).GetFraction();
}

void FContactBalance::UpdateHomes(const FContactBalanceContext& C)
{
	const FQuat Hip = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion();
	for (int32 i = 0; i < 2; ++i)
	{
		FVector H = C.bHaveFeet ? Hip.UnrotateVector(C.AnimatedFoot[i] - C.Floor) : FVector(0.0, SideSign(i) * 12.0, kAnkleCm);
		// Caught in mid stride the clip's feet are far apart or in the air: he plants them somewhere he can stand.
		H.X = FMath::Clamp(H.X, -22.0, 22.0);
		H.Y = SideSign(i) * FMath::Clamp(SideSign(i) * H.Y, 6.0, 26.0);
		H.Z = FMath::Clamp(H.Z, 6.0, 18.0);
		Feet[i].Home = H;
	}
}

void FContactBalance::Begin(const FContactBalanceContext& C)
{
	*this = FContactBalance();
	bActive = true;
	Fade = 1.f;
	UpdateHomes(C);
	const FQuat Hip = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion();
	for (int32 i = 0; i < 2; ++i)
	{
		// The feet start exactly where they are, so nothing jumps on the frame of the hit.
		Feet[i].Pos = C.bHaveFeet ? C.ShownFoot[i] : C.Floor + Hip.RotateVector(Feet[i].Home);
	}
}

void FContactBalance::Push(const FContactBalanceHit& H, const FContactBalanceContext& C)
{
	const bool bFirst = !bActive;
	if (bFirst) { Begin(C); }
	// Whole centimetres, which is what clients are sent, so they all draw the same numbers from it.
	Seed = HashCombine(::GetTypeHash(FMath::RoundToInt(H.Location.X)), HashCombine(::GetTypeHash(FMath::RoundToInt(H.Location.Y)), ::GetTypeHash(FMath::RoundToInt(H.Location.Z))));
	bEnding = false;
	Fade = 1.f;
	SinceHit = 0.f;

	const FVector Dir = Flat(H.Direction).GetSafeNormal();
	const float V = ShoveFromEnergy(H.EnergyJ);
	const bool bLeg = H.Region == kLegL || H.Region == kLegR;
	Shove += Dir * V;
	SwayVel += Dir * (V * 0.42f);
	// A round high on the body tips the trunk along with it; one that takes a leg away tips it back over the leg.
	LeanVel += Dir * (V * (bLeg ? -0.45f : 0.85f));
	DipVel += bLeg ? 150.f : 70.f;            // the knees flinch

	const FQuat Hip = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion();
	const FVector Right = Hip.GetRightVector();

	// He goes over the way he was pushed, and over the bad leg if it was a leg.
	FVector Way = Dir.IsNearlyZero() ? -Hip.GetForwardVector() : Dir;
	if (bLeg) { Way += Right * (H.Region == kLegL ? -0.6 : 0.6); }
	FallAim = (FallAim * 0.5 + Way).GetSafeNormal();
	if (bFirst) { FallDir = FallAim; }
	// The first round sets how long he can stay up; every one after it takes some of what is left.
	const float Alone = Clock + SecondsOnFeet(H.EnergyJ, H.Region) * FMath::Lerp(0.76f, 1.26f, Vary(0));
	if (bFirst)
	{
		HoldShare = FMath::Lerp(0.36f, 0.52f, Vary(1));
		WeakSide = Vary(2) < 0.5f ? 0 : 1;
	}
	if (bLeg) { WeakSide = H.Region == kLegL ? 0 : 1; }
	// He folds over a round in the body; a limb only makes him duck his head and shoulders toward it.
	CurlAim = FMath::Max(CurlAim, (H.Region == 1 ? 17.f : (bLeg ? 12.f : 7.f)) * FMath::Lerp(0.7f, 1.25f, Vary(3)));
	FallAt = bFirst ? Alone : FMath::Min(Alone, Clock + FMath::Max(0.f, FallAt - Clock) * 0.65f);

	const FVector Arm = Flat(H.Location - C.Floor);
	// Off-centre rounds turn him.
	const double Torque = FMath::Clamp((Arm.X * Dir.Y - Arm.Y * Dir.X) / 20.0, -1.0, 1.0);
	TwistVel += static_cast<float>(Torque) * V * 0.9f;

	const float Across = static_cast<float>(FVector::DotProduct(Arm, Right));
	if (bLeg)
	{
		const int32 Side = H.Region == kLegL ? 0 : 1;
		bLegHit[Side] = true;
		LeanVel += Right * (SideSign(Side) * V * 0.45f);   // the hips drop to the side of the leg that gave
		WoundHand = Side;
	}
	else if (H.Region == kArmL || H.Region == kArmR) { WoundHand = H.Region == kArmL ? 1 : 0; }   // the good hand takes hold of the hurt arm
	else if (H.Region == 0) { WoundHand = -1; }   // the head: both arms are busy keeping him up
	else { WoundHand = Across >= 0.f ? 1 : 0; }
	WoundRegion = H.Region;
	WoundSideCm = FMath::Clamp(Across, -11.f, 11.f);
	WoundUpCm = FMath::Clamp(static_cast<float>(H.Location.Z - C.Floor.Z) - C.HipHeight, 12.f, 38.f);
	BuildPose(C);
}

FVector FContactBalance::TravelVelocity(const FContactBalanceContext& C) const
{
	// A client learns of the capsule's movement late, so the shove itself stands in until the body is really moving.
	const FVector Moving = Flat(C.Velocity);
	const FVector Expected = Shove * TravelShare;
	return SwayVel + (Moving.SizeSquared() > Expected.SizeSquared() ? Moving : Expected);
}

FVector FContactBalance::FootGoal(int32 Side, const FContactBalanceContext& C) const
{
	const FQuat Hip = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion();
	const FVector Home = Hip.RotateVector(Feet[Side].Home);
	// As he goes, the steps fall further and further short of where they would have to be.
	FVector Out = Flat(Home) + (Sway * 0.6f + TravelVelocity(C) / PendulumOmega) * (1.f - 0.6f * Topple);
	// No step lands quite where it should.
	Out += Hip.RotateVector(FVector(Vary(20 + StepsTaken) - 0.5f, Vary(40 + StepsTaken) - 0.5f, 0.0)) * 13.0;
	Out = Out.GetClampedToMaxSize(kMaxStepCm * (bLegHit[Side] ? 0.7f : 1.f));
	FVector Goal = C.Floor + Out;
	double Z = C.Floor.Z;
	if (C.Ground && !C.Ground(Goal, Z)) { Z = C.Floor.Z; }
	Goal.Z = Z + Feet[Side].Home.Z;
	return Goal;
}

void FContactBalance::StepFeet(float Dt, const FContactBalanceContext& C)
{
	SinceLanding += Dt;
	bool bSwinging = false;
	for (int32 i = 0; i < 2; ++i)
	{
		FFoot& F = Feet[i];
		if (!F.bSwinging) { continue; }
		bSwinging = true;
		if (F.T < 0.6f) { F.To = FMath::Lerp(F.To, FootGoal(i, C), 1.f - FMath::Exp(-Dt * 10.f)); }   // the foot goes on homing in until it is committed
		F.T = FMath::Min(1.f, F.T + Dt / F.Duration);
		F.Pos = FMath::Lerp(F.From, F.To, FMath::SmoothStep(0.f, 1.f, F.T));
		F.Pos.Z += F.Arc * FMath::Sin(F.T * PI);
		if (F.T >= 1.f)
		{
			F.bSwinging = false;
			F.Pos = F.To;
			LastFoot = i;
			SinceLanding = 0.f;
			++StepsTaken;
			Shove *= 0.78f;                       // the planted leg takes some of it
			DipVel += 26.f;                       // and bends under the weight
		}
	}
	if (bSwinging || (StepsTaken == 0 && SinceHit < kReactionSeconds) || SinceLanding < 0.035f || Topple > 0.55f) { return; }   // too far gone: the feet stay where they are

	// Which foot goes next: the one furthest from where it is needed, leading with the near foot when pushed sideways so the legs do not cross.
	const FVector Right = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion().GetRightVector();
	const FVector Travel = TravelVelocity(C).GetClampedToMaxSize(150.0) / 150.0;
	const float Across = static_cast<float>(FVector::DotProduct(Travel, Right));
	int32 Best = -1;
	float BestScore = 0.f;
	FVector BestGoal = FVector::ZeroVector;
	for (int32 i = 0; i < 2; ++i)
	{
		const FVector Goal = FootGoal(i, C);
		const float Error = static_cast<float>(FVector::Dist2D(Goal, Feet[i].Pos));
		const bool bOffGround = FMath::Abs(Goal.Z - Feet[i].Pos.Z) > 4.0;
		if (Error < 12.f && !bOffGround) { continue; }
		const float Score = Error + SideSign(i) * Across * 25.f - (i == LastFoot ? 14.f : 0.f) + 100.f;
		if (Score > BestScore) { BestScore = Score; Best = i; BestGoal = Goal; }
	}
	if (Best < 0) { return; }
	FFoot& F = Feet[Best];
	const float Distance = static_cast<float>(FVector::Dist2D(BestGoal, F.Pos));
	F.bSwinging = true;
	F.T = 0.f;
	F.From = F.Pos;
	F.To = BestGoal;
	F.Duration = FMath::Clamp(0.19f + 0.0012f * Distance, 0.19f, 0.27f) * FMath::Lerp(0.9f, 1.2f, Vary(60 + StepsTaken));
	F.Arc = FMath::Clamp(4.5f + 0.08f * Distance, 4.5f, 9.f) * (1.f - 0.6f * Topple);   // stumbling steps are low, and he drags them at the end
}

void FContactBalance::Substep(float Dt, const FContactBalanceContext& C)
{
	Clock += Dt;
	SinceHit += Dt;

	const float Reach = CatchReachCm * (bLegHit[0] || bLegHit[1] ? 0.75f : 1.f) * (Flat(C.Velocity).Size() > 350.0 ? 0.85f : 1.f);
	if (!bEnding && ((bLegHit[0] && bLegHit[1]) || Shove.Size() / PendulumOmega > Reach || Clock >= FallAt)) { bLost = true; }

	// He holds it for a while, then he goes over, faster and faster, as anything does that tips past its feet.
	const float Hold = FallAt * HoldShare;
	const float Going = FMath::Pow(FMath::Clamp((Clock - Hold) / FMath::Max(FallAt - Hold, 0.05f), 0.f, 1.f), 2.2f);
	// Before that a knee gives under him once, and he only just catches it.
	if (!bKneeGave && Clock > Hold * FMath::Lerp(0.55f, 0.95f, Vary(4)))
	{
		bKneeGave = true;
		DipVel += FMath::Lerp(70.f, 130.f, Vary(5));
		LeanVel += FRotator(0.f, C.HipYawDeg, 0.f).Quaternion().GetRightVector() * (SideSign(WeakSide) * 45.f);
	}
	Topple = FMath::Max(Topple, FMath::FInterpConstantTo(Topple, Going, Dt, 5.f));
	FallDir = FMath::Lerp(FallDir, FallAim, 1.f - FMath::Exp(-Dt * 8.f)).GetSafeNormal();

	Shove *= FMath::Exp(-Dt / kShoveFade);
	// He never quite gets on top of it: something always carries him on the way he was pushed, so he has to keep stepping.
	const double Carried = FVector::DotProduct(Shove, FallDir), Least = 60.0 + 50.0 * Topple;
	if (Carried < Least) { Shove += FallDir * (Least - Carried); }
	Spring(Sway, SwayVel, kSwayOmega, kSwayZeta, Dt);
	Spring(Lean, LeanVel, kSwayOmega, kSwayZeta, Dt);
	Spring(Twist, TwistVel, kSwayOmega * 1.2f, 0.6f, Dt);
	Spring(Dip, DipVel, kDipOmega, kDipZeta, Dt);
	Curl -= Clock > 0.1f ? CurlAim : 0.f;     // the spring pulls toward where he means to be
	Spring(Curl, CurlVel, 9.f, 0.85f, Dt);
	Curl += Clock > 0.1f ? CurlAim : 0.f;
	Sway = Sway.GetClampedToMaxSize(18.0);
	Lean = Lean.GetClampedToMaxSize(kMaxLeanDeg);
	Twist = FMath::Clamp(Twist, -25.f, 25.f);
	Dip = FMath::Clamp(Dip, -2.f, 16.f);

	StepFeet(Dt, C);
	const bool bSwinging = Feet[0].bSwinging || Feet[1].bSwinging;

	const float Need = bEnding ? 0.f : FMath::Clamp(FMath::Max3(static_cast<float>(Shove.Size()) / 110.f, static_cast<float>(Lean.Size()) / 12.f, bSwinging ? 0.6f : 0.f) + Topple, 0.f, 1.f);
	Effort += (Need - Effort) * (1.f - FMath::Exp(-Dt / (Need > Effort ? 0.07f : 0.32f)));
	WoundAlpha = FMath::Clamp(WoundAlpha + (SinceHit > 0.18f || WoundAlpha > 0.f ? Dt / 0.28f : 0.f), 0.f, 1.f);

	MoveArms(Dt, C);

	// Normally the ragdoll has taken over by now. If the server never says so, he does not hang there.
	if (bLost) { SinceLost += Dt; }
	bEnding |= SinceLost > kWaitSeconds;
	if (bEnding) { Fade -= Dt / kFadeSeconds; }
}

void FContactBalance::Tick(float DeltaSeconds, const FContactBalanceContext& C)
{
	if (!bActive) { return; }
	UpdateHomes(C);
	const float Total = FMath::Clamp(DeltaSeconds, 0.f, 0.25f);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Total / kMaxSubstep));
	for (int32 i = 0; i < Steps; ++i) { Substep(Total / Steps, C); }
	if (bEnding && Fade <= 0.f) { Reset(); return; }
	BuildPose(C);
}

void FContactBalance::MoveArms(float Dt, const FContactBalanceContext& C)
{
	// Hurt people pull their arms in. One comes out only against a lean, and at the end toward the ground he is about to hit.
	const FQuat Hip = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion();
	const float Tipping = static_cast<float>(FVector::DotProduct(Lean, Hip.GetRightVector())) / 12.f;
	const float FallForward = static_cast<float>(FVector::DotProduct(FallDir, Hip.GetForwardVector()));
	const float FallRight = static_cast<float>(FVector::DotProduct(FallDir, Hip.GetRightVector()));
	for (int32 i = 0; i < 2; ++i)
	{
		const float Counter = FMath::Clamp(-SideSign(i) * Tipping, 0.f, 1.f), Under = FMath::Clamp(SideSign(i) * FallRight, 0.f, 1.f);
		float Out = 10.f + 26.f * Counter, Swing = 20.f, Bend = 64.f - 22.f * Counter;
		Out = FMath::Lerp(Out, 16.f + 38.f * Under, Topple);
		Swing = FMath::Lerp(Swing, FallForward > 0.f ? 20.f + 38.f * FallForward : 20.f + 46.f * FallForward, Topple);   // out in front, or back behind him
		Bend = FMath::Lerp(Bend, 40.f, Topple);
		const float Quick = FMath::Lerp(8.f, 12.f, Vary(80 + i));   // the two arms never move together
		auto Toward = [&](float& X, float& V, float Aim) { X -= Aim; Spring(X, V, Quick, 0.8f, Dt); X += Aim; };
		Toward(ArmOut[i], ArmOutVel[i], Out * Effort);
		Toward(ArmSwing[i], ArmSwingVel[i], Swing * Effort);
		Toward(Elbow[i], ElbowVel[i], Bend * Effort);
	}
}

void FContactBalance::BuildPose(const FContactBalanceContext& C)
{
	const float A = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Fade, 0.f, 1.f));
	const FQuat Hip = FRotator(0.f, C.HipYawDeg, 0.f).Quaternion();
	const FVector Right = Hip.GetRightVector(), Forward = Hip.GetForwardVector();
	Pose.Alpha = A;

	// Fighting for balance is never one clean swing, nor a regular one: small uneven corrections, the hips against the trunk.
	const float Hunt = 4.5f * Effort, Phase = 50.f * Vary(6);
	const FVector Wobble = Right * (Hunt * FMath::PerlinNoise1D(Clock * 2.6f + Phase)) + Forward * (Hunt * FMath::PerlinNoise1D(Clock * 2.1f + Phase + 17.3f));
	const FVector OverWound = Forward * Curl + Right * (WoundRegion == 1 ? Curl * 0.35f * WoundSideCm / 11.f : 0.f);
	const FVector Tip = Lean * (1.f - 0.5f * Topple) + Wobble * FMath::Clamp(Clock / 0.15f, 0.f, 1.f) + OverWound * (1.f - 0.5f * Topple) + FallDir * (kToppleLeanDeg * Topple);
	const double TipDeg = Tip.Size();
	const FVector Axis = TipDeg > 1e-3 ? FVector::CrossProduct(FVector::UpVector, Tip / TipDeg) : FVector::ForwardVector;
	Pose.TrunkTilt = (FQuat(Axis, FMath::DegreesToRadians(TipDeg * A)) * FQuat(FVector::UpVector, FMath::DegreesToRadians(static_cast<double>(Twist) * A))).GetNormalized();

	// The pelvis goes over with him, and drops on the side of the knee that gives.
	const FVector PelvisTip = Lean * 0.3f + FallDir * (kTopplePelvisDeg * Topple) + Right * (SideSign(WeakSide) * (FMath::Clamp(Dip, 0.f, 12.f) * 0.4f + 6.f * Topple));
	const double PelvisDeg = PelvisTip.Size();
	Pose.PelvisTilt = PelvisDeg > 1e-3 ? FQuat(FVector::CrossProduct(FVector::UpVector, PelvisTip / PelvisDeg), FMath::DegreesToRadians(PelvisDeg * A)) : FQuat::Identity;

	// The hips come down as far as the longer leg needs to reach its foot.
	FVector Hips = Sway - Wobble * 0.5f + FallDir * (kToppleSwayCm * Topple);
	double Drop = Dip + 3.0 * Effort + kToppleDipCm * Topple;
	const double Joint = C.HipHeight - 2.0;
	for (int32 i = 0; i < 2; ++i)
	{
		const FVector Joined = Pose.PelvisTilt.RotateVector(Right * (SideSign(i) * kHipJointCm));
		const FVector Socket = C.Floor + Hips + Joined;
		const double Out = FMath::Min(FVector::Dist2D(Socket, Feet[i].Pos), kLegCm * 0.95);
		const double Needed = (Feet[i].Pos.Z - C.Floor.Z) + FMath::Sqrt(FMath::Square(static_cast<double>(kLegCm)) - Out * Out);
		Drop = FMath::Max(Drop, Joint + Joined.Z - Needed);
	}
	Hips.Z = -FMath::Clamp(Drop, 0.0, 50.0);
	Pose.PelvisOffset = Hips * A;

	const float Heel = Topple * FMath::Max(0.f, static_cast<float>(FVector::DotProduct(FallDir, Forward))) * A;   // pitching forward he comes up on his toes
	for (int32 i = 0; i < 2; ++i)
	{
		Pose.FootWorld[i] = Feet[i].Pos;
		Pose.FootWorld[i].Z += 7.0 * Heel;
		Pose.FootPitchDeg[i] = (Feet[i].bSwinging ? 16.f * FMath::Sin(Feet[i].T * PI) * A : 0.f) + 26.f * Heel;
		Pose.ArmOutDeg[i] = ArmOut[i] * A;
		Pose.ArmSwingDeg[i] = ArmSwing[i] * A;
		Pose.ElbowDeg[i] = Elbow[i] * A;
	}

	Pose.WoundHand = WoundHand;
	Pose.WoundRegion = WoundRegion;
	Pose.WoundSideCm = WoundSideCm;
	Pose.WoundUpCm = WoundUpCm;
	Pose.WoundAlpha = FMath::SmoothStep(0.f, 1.f, WoundAlpha) * A;
}
