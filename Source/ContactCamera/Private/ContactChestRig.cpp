// CONTACT - ContactCamera

#include "ContactChestRig.h"
#include "ContactStance.h"
#include "ContactSurface.h"

using namespace ContactMath;

namespace
{
	// Authored from published gait-biomechanics ranges (see Docs/STATUS.md for provenance and caveats).
	// Keyed by "effective speed" in cm/s: speed normalised so the stance's run speed maps to the standing run speed.
	constexpr float kSpeedKeys[5]   = { 0.f,  60.f, 140.f, 290.f, 580.f };
	constexpr float kVerticalP2P[5] = { 0.f,  1.2f,  3.5f,  7.0f, 10.5f }; // cm, peak-to-peak chest height oscillation
	constexpr float kLateralP2P[5]  = { 0.f,  2.0f,  5.0f,  4.0f,  4.5f }; // cm, peak-to-peak side sway
	constexpr float kRollAmp[5]     = { 0.f,  0.4f,  1.2f,  2.2f,  2.8f }; // deg, zero-to-peak
	constexpr float kPitchAmp[5]    = { 0.f,  0.3f,  0.8f,  2.0f,  3.0f }; // deg
	constexpr float kYawAmp[5]      = { 0.f,  0.4f,  1.0f,  2.5f,  3.5f }; // deg, chest counter-rotation against the pelvis

	// Stance ladder scaling (standing, crouching, kneeling, prone).
	constexpr float kStanceBobScale[4]  = { 1.0f, 0.85f, 0.5f, 0.6f };
	constexpr float kStanceRollYawScale[4] = { 1.0f, 1.1f, 1.3f, 2.5f };

	constexpr float kMountFlexHz = 9.0f;
	constexpr float kMountFlexZeta = 0.6f;
	constexpr float kImpactHz = 5.5f;
	constexpr float kImpactZeta = 0.30f;
	constexpr float kShakeHz = 3.0f;
	constexpr float kShakeZeta = 0.5f;
	constexpr float kLeanHz = 1.6f;
	constexpr float kLeanZeta = 0.8f;
	constexpr float kGravity = 980.f;

	float LadderLookup(const float (&Values)[4], float Level)
	{
		const float L = FMath::Clamp(Level, 0.f, 3.f);
		const int32 Lo = FMath::Min(FMath::FloorToInt(L), 2);
		return FMath::Lerp(Values[Lo], Values[Lo + 1], L - static_cast<float>(Lo));
	}
}

FContactChestRig::FContactChestRig()
{
	Configure(FContactChestCameraSettings(), 1);
}

void FContactChestRig::Configure(const FContactChestCameraSettings& InSettings, int32 Seed)
{
	Settings = InSettings;
	Settings.StabilizationStrength = FMath::Clamp(Settings.StabilizationStrength, 0.f, FContactChestCameraSettings::MaxStabilizationStrength);
	Random.Initialize(Seed != 0 ? Seed : static_cast<int32>(FPlatformTime::Cycles()));
	for (int32 c = 0; c < 6; ++c)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			NoisePhase[c][k] = Random.FRand() * 2.f * UE_PI;
		}
	}
	for (int32 k = 0; k < 3; ++k)
	{
		WobblePhase[k] = Random.FRand() * 2.f * UE_PI;
	}
	Reset();
}

void FContactChestRig::Reset()
{
	bInitialized = false;
	Time = 0.0;
	LastStepIndex = 0;
	PrevStanceLevelVelocity = 0.f;
	GaitDrive = 0.f;
	StepAmpCurrent = StepAmpTarget = 1.f;
	SinkSmoothed = 0.f;
	for (FSpring1D* S : { &FilterX, &FilterY, &FilterZ, &FilterPitch, &FilterRoll, &FilterYaw, &ImpactZ, &ImpactPitch, &ImpactRoll, &ShakeX, &ShakeY, &ShakePitch, &LeanPitch, &LeanRoll })
	{
		S->Reset();
	}
	LocalAccelLP = FVector::ZeroVector;
	StabRef = FVector::ZeroVector;
}

float FContactChestRig::Gaussian()
{
	return (Random.FRand() + Random.FRand() + Random.FRand() - 1.5f) * 2.f;
}

float FContactChestRig::Noise(int32 Channel, float Hz1, float Hz2, float Hz3) const
{
	const float T = static_cast<float>(Time) * 2.f * UE_PI;
	return (FMath::Sin(T * Hz1 + NoisePhase[Channel][0]) + FMath::Sin(T * Hz2 + NoisePhase[Channel][1]) + FMath::Sin(T * Hz3 + NoisePhase[Channel][2])) * (1.f / 3.f);
}

void FContactChestRig::OnFootfall(const FContactBodyMotion& M)
{
	const FContactSurfaceProfile Surf = ContactSurface::GetProfile(M.Surface);
	const float Sigma = Surf.StepIrregularity * 2.f + 0.05f * M.Fatigue;
	StepAmpTarget = FMath::Clamp(1.f + Gaussian() * Sigma, 0.7f, 1.4f);

	const float LoadFactor = 1.f + M.LoadKg / 100.f * 0.5f;
	const float K = Settings.MotionIntensity * Surf.ImpactScale * LoadFactor * StepAmpTarget * M.LastStepStrength;
	const float Side = (M.StepIndex & 1) ? 1.f : -1.f;

	ImpactZ.Impulse(-14.f * K);
	ImpactPitch.Impulse(-18.f * K);
	ImpactRoll.Impulse(8.f * K * Side);
}

void FContactChestRig::Update(float InDt, const FContactBodyMotion& M, FContactChestRigOutput& Out)
{
	const float Dt = FMath::Clamp(InDt, 0.f, 0.1f);
	// A shouldered rifle braces the whole upper body: gait sway and impacts reach the lens at about 40 % of their size, so the sights can be held on a target.
	const float Brace = FMath::Clamp(M.AimBrace, 0.f, 1.f);
	const float Intensity = Settings.MotionIntensity * (1.f - 0.6f * Brace);
	const float BreathCalm = 1.f - 0.5f * Brace;
	const FContactSurfaceProfile Surf = ContactSurface::GetProfile(M.Surface);
	const FContactStanceProfile Prof = ContactStance::Sample(M.StanceLevel);

	if (!bInitialized)
	{
		bInitialized = true;
		LastStepIndex = M.StepIndex;
		PrevStanceLevelVelocity = M.StanceLevelVelocity;
	}
	Time += Dt;

	// ---- Events ----
	if (M.StepIndex != LastStepIndex)
	{
		LastStepIndex = M.StepIndex;
		OnFootfall(M);
	}
	if (M.LandingSpeed > 1.f)
	{
		ImpactZ.Impulse(-FMath::Clamp(M.LandingSpeed * 0.18f, 0.f, 90.f) * Intensity);
		ImpactPitch.Impulse(-FMath::Clamp(M.LandingSpeed * 0.05f, 0.f, 40.f) * Intensity);
	}
	if (FMath::Abs(PrevStanceLevelVelocity) > 0.25f && FMath::Abs(M.StanceLevelVelocity) <= 0.05f)
	{
		// Arrived at a stance: the body settles. Going prone is the big one (chest meets ground).
		const bool bGoingDown = PrevStanceLevelVelocity > 0.f;
		const float K = bGoingDown ? (M.StanceLevel >= 2.9f ? 1.0f : 0.35f) : 0.15f;
		ImpactZ.Impulse(-12.f * K * Intensity);
		ImpactPitch.Impulse(-10.f * K * Intensity);
	}
	PrevStanceLevelVelocity = M.StanceLevelVelocity;

	// ---- Gait drive (onset/decay is physical: the body does not start bobbing instantly) ----
	const float DriveTarget = M.bGrounded ? M.GaitDrive : 0.f;
	GaitDrive += (DriveTarget - GaitDrive) * LowPassAlpha(Dt, DriveTarget > GaitDrive ? 0.10f : 0.30f);
	StepAmpCurrent += (StepAmpTarget - StepAmpCurrent) * LowPassAlpha(Dt, 0.05f);

	// ---- Gait oscillators (targets) ----
	const float RunSpeedRef = FMath::Max(Prof.RunSpeed, 1.f);
	const float EffSpeed = M.Speed2D * (290.f / RunSpeedRef);
	const float StanceBob = LadderLookup(kStanceBobScale, M.StanceLevel);
	const float StanceRollYaw = LadderLookup(kStanceRollYawScale, M.StanceLevel);
	const float FatigueGain = 1.f + 0.30f * M.Fatigue;
	const float Common = GaitDrive * StepAmpCurrent * FatigueGain * Intensity;

	const float Az = 0.5f * Lookup(kSpeedKeys, kVerticalP2P, EffSpeed) * Surf.BobScale * StanceBob * Common;
	const float Ay = 0.5f * Lookup(kSpeedKeys, kLateralP2P, EffSpeed) * Surf.BobScale * StanceBob * Common;
	const float Ar = Lookup(kSpeedKeys, kRollAmp, EffSpeed) * Surf.BobScale * StanceRollYaw * Common;
	const float Ap = Lookup(kSpeedKeys, kPitchAmp, EffSpeed) * Surf.BobScale * StanceBob * Common;
	const float Aw = Lookup(kSpeedKeys, kYawAmp, EffSpeed) * StanceRollYaw * Common;
	const float Run01 = FMath::Clamp((EffSpeed - 140.f) / 150.f, 0.f, 1.f);

	const float Psi = M.StridePhase;
	const float Phi = FMath::Frac(2.f * Psi);
	const float TwoPi = 2.f * UE_PI;

	const float TargetZ = -Az * (FMath::Cos(TwoPi * Phi) + 0.18f * Run01 * FMath::Cos(2.f * TwoPi * Phi + 0.6f));
	const float TargetY = -Ay * FMath::Cos(TwoPi * Psi);
	const float TargetX = 0.5f * Az * FMath::Sin(TwoPi * Phi);
	const float TargetRoll = -Ar * FMath::Cos(TwoPi * Psi - 0.3f);
	const float TargetPitch = -Ap * FMath::Cos(TwoPi * (Phi - 0.05f));
	const float TargetYaw = -Aw * FMath::Cos(TwoPi * Psi);

	FilterX.Step(TargetX, kMountFlexHz, kMountFlexZeta, Dt);
	FilterY.Step(TargetY, kMountFlexHz, kMountFlexZeta, Dt);
	FilterZ.Step(TargetZ, kMountFlexHz, kMountFlexZeta, Dt);
	FilterPitch.Step(TargetPitch, kMountFlexHz, kMountFlexZeta, Dt);
	FilterRoll.Step(TargetRoll, kMountFlexHz, kMountFlexZeta, Dt);
	FilterYaw.Step(TargetYaw, kMountFlexHz, kMountFlexZeta, Dt);

	// ---- Impacts ----
	ImpactZ.Step(0.f, kImpactHz, kImpactZeta, Dt);
	ImpactPitch.Step(0.f, kImpactHz, kImpactZeta, Dt);
	ImpactRoll.Step(0.f, kImpactHz, kImpactZeta, Dt);

	// ---- Acceleration: lean into it, and shake the loose mount ----
	LocalAccelLP += (M.LocalAcceleration - LocalAccelLP) * LowPassAlpha(Dt, 0.05f);
	const float LeanPitchTarget = -FMath::RadiansToDegrees(FMath::Atan(LocalAccelLP.X / kGravity)) * 0.45f;
	const float LeanRollTarget = FMath::RadiansToDegrees(FMath::Atan(LocalAccelLP.Y / kGravity)) * 0.35f;
	LeanPitch.Step(FMath::Clamp(LeanPitchTarget, -12.f, 12.f), kLeanHz, kLeanZeta, Dt);
	LeanRoll.Step(FMath::Clamp(LeanRollTarget, -8.f, 8.f), kLeanHz, kLeanZeta, Dt);

	const float Compliance = Settings.MountCompliance * Intensity;
	ShakeX.StepForced(-LocalAccelLP.X * Compliance, kShakeHz, kShakeZeta, Dt);
	ShakeY.StepForced(-LocalAccelLP.Y * Compliance, kShakeHz, kShakeZeta, Dt);
	ShakePitch.StepForced(-LocalAccelLP.X * 0.0015f * Compliance, kShakeHz, kShakeZeta, Dt);

	// ---- Breathing (supplied by physiology; rides on the chest) ----
	const float BreathAngle = TwoPi * M.BreathPhase;
	const float BreathWave = FMath::Sin(BreathAngle) + 0.25f * FMath::Sin(2.f * BreathAngle + 0.8f);
	const float BreathPitch = (0.18f + 1.10f * M.BreathDepth) * BreathWave * Settings.BreathingScale * BreathCalm;
	const float BreathZ = (0.15f + 0.60f * M.BreathDepth) * BreathWave * Settings.BreathingScale * BreathCalm;
	const float BreathX = 0.20f * M.BreathDepth * BreathWave * Settings.BreathingScale * BreathCalm;

	// ---- Micro-vibration (tiny, broadband; grows with speed and rough surfaces) ----
	const float VibGain = Settings.MicroVibrationScale * Intensity * Surf.VibrationScale;
	const float SpeedFactor = FMath::Clamp(M.Speed2D / 580.f, 0.f, 1.f);
	const float VibRotDeg = (0.015f + 0.06f * SpeedFactor) * VibGain;
	const float VibPosCm = (0.02f + 0.08f * SpeedFactor) * VibGain;
	const float VibPitch = VibRotDeg * Noise(0, 7.3f, 13.1f, 19.7f);
	const float VibYaw = VibRotDeg * Noise(1, 6.1f, 11.7f, 17.9f);
	const float VibRoll = VibRotDeg * Noise(2, 8.9f, 14.3f, 21.1f);
	const float VibX = VibPosCm * Noise(3, 7.7f, 12.9f, 18.3f);
	const float VibY = VibPosCm * Noise(4, 6.7f, 13.7f, 20.3f);
	const float VibZ = VibPosCm * Noise(5, 9.3f, 15.1f, 22.9f);

	// ---- Fatigue: posture droop and slow wobble ----
	const float F2 = M.Fatigue * M.Fatigue;
	const float TimeF = static_cast<float>(Time) * TwoPi;
	const float FatiguePitch = -3.0f * M.Fatigue * Intensity;
	const float WobbleYaw = 0.25f * F2 * Intensity * (FMath::Sin(TimeF * 0.37f + WobblePhase[0]) + 0.5f * FMath::Sin(TimeF * 0.91f + WobblePhase[1]));
	const float WobbleRoll = 0.30f * F2 * Intensity * FMath::Sin(TimeF * 0.29f + WobblePhase[2]);

	// ---- Stabilization: removes a limited fraction of high-frequency rotation, never all of it ----
	const FVector RawGait(
		FilterPitch.X + ImpactPitch.X + ShakePitch.X + VibPitch,
		FilterYaw.X + WobbleYaw + VibYaw,
		FilterRoll.X + ImpactRoll.X + WobbleRoll + VibRoll);

	if (Time <= static_cast<double>(Dt) + KINDA_SMALL_NUMBER)
	{
		StabRef = RawGait;
	}
	StabRef += (RawGait - StabRef) * LowPassAlpha(Dt, Settings.StabilizationTimeConstant);
	const float S = Settings.StabilizationStrength;
	const float MaxCorr = Settings.StabilizationMaxCorrectionDeg;
	const FVector HighFreq = RawGait - StabRef;
	const FVector Correction(
		FMath::Clamp(S * HighFreq.X, -MaxCorr, MaxCorr),
		FMath::Clamp(S * HighFreq.Y, -MaxCorr, MaxCorr),
		FMath::Clamp(S * HighFreq.Z, -MaxCorr, MaxCorr));
	const FVector StabGait = RawGait - Correction;

	// ---- Soft ground: body sinks, camera follows ----
	const float SinkTarget = M.bGrounded ? Surf.SinkDepthCm : 0.f;
	SinkSmoothed += (SinkTarget - SinkSmoothed) * LowPassAlpha(Dt, 0.15f);

	// ---- Kinematics: spine pivoting about the hip ----
	const float SpinePitchDeg = Prof.TorsoPitchBias + M.TorsoFlex + LeanPitch.X + FatiguePitch;
	const float ThetaForward = FMath::DegreesToRadians(-SpinePitchDeg);
	const float L = Prof.SpineLength;

	const FQuat TorsoYawQuat(FVector::UpVector, FMath::DegreesToRadians(M.TorsoYaw));
	// Leaning round cover: the spine tips sideways about the hip (+ right), so the eye moves out by L*sin and drops by L*(1-cos).
	const float SideDeg = FMath::Clamp(M.Lean, -1.f, 1.f) * 18.f;   // == ContactHandling::LeanMaxDeg (ContactCamera cannot see ContactSystems)
	const float SideRad = FMath::DegreesToRadians(SideDeg);
	const FQuat TorsoQuat = FQuat(FRotator(SpinePitchDeg, M.TorsoYaw, LeanRoll.X + SideDeg));

	const FVector Pivot(0.f, 0.f, Prof.HipHeight - SinkSmoothed);
	const FVector SpineVec = TorsoYawQuat.RotateVector(FVector(L * FMath::Sin(ThetaForward), L * FMath::Sin(SideRad), L * FMath::Cos(ThetaForward) - L * (1.f - FMath::Cos(SideRad))));

	// When the spine tips back (looking up), push the lens farther out so it clears the chin/helmet instead of sitting inside them.
	const float LookUp = FMath::Clamp((M.TorsoFlex - 5.f) / 45.f, 0.f, 1.f);
	FVector Mount = Settings.MountOffsetCm + FVector(12.f * LookUp, 0.f, 8.f * LookUp);
	// Aiming brings the lens back toward the chest. The rifle stays on the lens axis, so the stock
	// comes in toward the shoulder and the elbows can bend instead of locking straight.
	Mount.X = FMath::Lerp(Mount.X, FMath::Max(8.f, Mount.X - 16.f), Brace);
	const FVector MountWorld = TorsoQuat.RotateVector(Mount);

	const FVector GaitLocal(FilterX.X + ShakeX.X + BreathX + VibX, FilterY.X + ShakeY.X + VibY, 0.f);
	const FVector GaitWorld = TorsoYawQuat.RotateVector(GaitLocal);
	const float DynZ = FilterZ.X + ImpactZ.X + BreathZ + VibZ;
	const FVector Dynamic = GaitWorld + FVector(0.f, 0.f, DynZ);

	const FVector LocalPos = Pivot + M.StaggerOffset + M.StaggerTilt.RotateVector(SpineVec + MountWorld) + Dynamic;
	Out.Location = M.FeetLocation + LocalPos;

	// ---- Orientation: chest orientation, mount tilt, then the (stabilized) gait rotation in the camera frame ----
	const FQuat MountQuat = FQuat(FRotator(Settings.MountPitchDeg, Settings.MountYawDeg, Settings.MountRollDeg));
	const FVector GaitRot(
		StabGait.X + BreathPitch,
		StabGait.Y,
		StabGait.Z);
	const FQuat GaitQuat = FQuat(FRotator(GaitRot.X, GaitRot.Y, GaitRot.Z));
	Out.Rotation = (M.StaggerTilt * TorsoQuat * MountQuat * GaitQuat).GetNormalized();

	Out.HeightAboveFeet = LocalPos.Z;
	Out.SpinePitchDeg = SpinePitchDeg;
	Out.RawGaitRotation = FRotator(RawGait.X, RawGait.Y, RawGait.Z);
	Out.StabilizedGaitRotation = FRotator(StabGait.X, StabGait.Y, StabGait.Z);
	Out.DynamicOffsetCm = Dynamic;
}
