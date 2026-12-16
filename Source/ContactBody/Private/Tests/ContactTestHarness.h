// CONTACT - ContactBody tests: synthetic walker that drives the real gait, physiology and chest-rig models without an engine world.

#pragma once

#include "CoreMinimal.h"
#include "ContactChestRig.h"
#include "ContactGaitModel.h"
#include "ContactPhysiologyModel.h"
#include "ContactStance.h"
#include "ContactSurface.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ContactTest
{
	struct FStats
	{
		TArray<double> Samples;
		void Add(double V) { Samples.Add(V); }
		double Mean() const { double S = 0; for (double V : Samples) { S += V; } return Samples.Num() ? S / Samples.Num() : 0.0; }
		double StdDev() const
		{
			const double M = Mean(); double S = 0;
			for (double V : Samples) { S += (V - M) * (V - M); }
			return Samples.Num() > 1 ? FMath::Sqrt(S / (Samples.Num() - 1)) : 0.0;
		}
		double Min() const { double R = TNumericLimits<double>::Max(); for (double V : Samples) { R = FMath::Min(R, V); } return R; }
		double Max() const { double R = -TNumericLimits<double>::Max(); for (double V : Samples) { R = FMath::Max(R, V); } return R; }
		double PeakToPeak() const { return Samples.Num() ? Max() - Min() : 0.0; }
	};

	/** A walker on a flat plane, moving forward at a commanded speed with finite acceleration. */
	struct FSyntheticWalker
	{
		FContactChestRig Rig;
		FContactGaitModel Gait;
		FContactPhysiologyModel Physio;
		FContactBodyMotion Motion;
		FContactChestRigOutput Out;

		float Speed = 0.f;
		float StanceLevel = 0.f;
		float StanceLevelVelocity = 0.f;
		float AccelLimit = 380.f;
		float BrakeLimit = 600.f;
		float ForcedFatigue = -1.f; // >= 0 overrides physiology fatigue
		EContactSurface Surface = EContactSurface::Concrete;
		float HeadYaw = 0.f;
		float HeadPitch = 0.f;
		float TorsoYaw = 0.f;
		float TorsoFlex = 0.f;
		float Time = 0.f;

		explicit FSyntheticWalker(int32 Seed = 7, const FContactChestCameraSettings* Settings = nullptr)
		{
			FContactChestCameraSettings S = Settings ? *Settings : FContactChestCameraSettings();
			Rig.Configure(S, Seed);
			Gait.Reset(Seed);
			Physio.Configure(FContactPhysiologySettings());
		}

		void Step(float Dt, float TargetSpeed)
		{
			const float PrevSpeed = Speed;
			if (TargetSpeed > Speed) { Speed = FMath::Min(TargetSpeed, Speed + AccelLimit * Dt); }
			else { Speed = FMath::Max(TargetSpeed, Speed - BrakeLimit * Dt); }
			const float Accel = (Speed - PrevSpeed) / Dt;

			const FContactSurfaceProfile Surf = ContactSurface::GetProfile(Surface);
			Physio.Update(Dt, Speed, StanceLevel, 0.f, Surf.EnergyCostScale, true);
			const float Fatigue = ForcedFatigue >= 0.f ? ForcedFatigue : Physio.GetFatigue();

			FContactGaitOutput G;
			Gait.Update(Dt, Speed, true, StanceLevel, Surf, Fatigue, G);

			Motion.LocalVelocity = FVector(Speed, 0, 0);
			Motion.LocalAcceleration = FVector(Accel, 0, 0);
			Motion.Speed2D = Speed;
			Motion.bGrounded = true;
			Motion.StanceLevel = StanceLevel;
			Motion.StanceLevelVelocity = StanceLevelVelocity;
			Motion.StridePhase = G.StridePhase;
			Motion.StepIndex = G.StepIndex;
			Motion.LastStepStrength = G.LastStepStrength;
			Motion.StepRateHz = G.StepRateHz;
			Motion.GaitDrive = G.GaitDrive;
			Motion.Fatigue = Fatigue;
			Motion.BreathPhase = Physio.GetBreathPhase();
			Motion.BreathDepth = Physio.GetBreathDepth();
			Motion.LoadKg = 25.f;
			Motion.Surface = Surface;
			Motion.FeetLocation = FVector::ZeroVector;
			Motion.HipRotation = FRotator::ZeroRotator;
			Motion.HeadRotation = FRotator(HeadPitch, HeadYaw, 0.f);
			Motion.TorsoYaw = TorsoYaw;
			Motion.TorsoFlex = TorsoFlex;

			Rig.Update(Dt, Motion, Out);
			Time += Dt;
		}

		/** Run for Seconds at the target speed and return camera-height statistics over the final MeasureSeconds. */
		void Run(float Seconds, float TargetSpeed, float MeasureSeconds, FStats* Z, FStats* Pitch, FStats* Roll, FStats* Yaw, FStats* Lateral = nullptr)
		{
			const float Dt = 1.f / 60.f;
			const int32 N = FMath::RoundToInt(Seconds / Dt);
			const int32 MeasureStart = N - FMath::RoundToInt(MeasureSeconds / Dt);
			for (int32 i = 0; i < N; ++i)
			{
				Step(Dt, TargetSpeed);
				if (i >= MeasureStart)
				{
					const FRotator R = Out.Rotation.Rotator();
					if (Z) { Z->Add(Out.Location.Z); }
					if (Pitch) { Pitch->Add(R.Pitch); }
					if (Roll) { Roll->Add(R.Roll); }
					if (Yaw) { Yaw->Add(FRotator::NormalizeAxis(R.Yaw)); }
					if (Lateral) { Lateral->Add(Out.Location.Y); }
				}
			}
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
