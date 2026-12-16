// CONTACT - ContactBody

#include "ContactPhysiologyModel.h"
#include "ContactStance.h"
#include "ContactMath.h"

void FContactPhysiologyModel::Configure(const FContactPhysiologySettings& InSettings)
{
	Settings = InSettings;
	Reset();
}

void FContactPhysiologyModel::Reset()
{
	WBal = EffectiveWPrime();
	Chronic = 0.f;
	Demand = 0.08f;
	Fatigue = 0.f;
	BreathPhase = 0.f;
	BreathRateHz = 0.2f;
	BreathDepth = 0.12f;
	LastPowerW = 0.f;
	Time = 0.0;
	bSprintLocked = false;
}

float FContactPhysiologyModel::EffectiveCP() const
{
	const float T = Settings.AmbientTempC;
	const float Heat = FMath::Clamp(0.012f * FMath::Max(0.f, T - 22.f), 0.f, 0.4f);
	const float Cold = FMath::Clamp(0.006f * FMath::Max(0.f, -5.f - T), 0.f, 0.2f);
	return Settings.CriticalPowerW * Settings.Fitness * (1.f - Heat - Cold) * (1.f - 0.2f * Chronic);
}

float FContactPhysiologyModel::EffectiveWPrime() const
{
	return FMath::Max(Settings.WPrimeJ * Settings.Fitness, 1.f);
}

float FContactPhysiologyModel::GetWPrimeFraction() const
{
	return FMath::Clamp(WBal / EffectiveWPrime(), 0.f, 1.f);
}

float FContactPhysiologyModel::ComputeMetabolicPower(float Speed2D, float StanceLevel, float GradePercent, float SurfaceEnergyScale) const
{
	const float W = Settings.BodyMassKg;
	const float L = Settings.LoadKg;
	const float Total = W + L;
	const float V = FMath::Max(Speed2D, 0.f) * 0.01f; // m/s

	// Pandolf et al. (walking), flat ground, terrain factor applied separately.
	const float Pandolf = 1.5f * W + 2.0f * Total * FMath::Square(L / W) + Total * (1.5f * V * V);
	// Running economy, rising slightly with speed.
	const float RunCost = 3.8f + 0.12f * FMath::Max(0.f, V - 3.f);
	const float Run = RunCost * Total * V;
	// Walking -> running blend between 1.8 and 2.2 m/s.
	const float BlendT = FMath::Clamp((V - 1.8f) / 0.4f, 0.f, 1.f);
	const float RestFloor = 1.5f * W + 2.0f * Total * FMath::Square(L / W);
	// Pandolf is a walking equation (it grows with V^2 and is nonsense at sprint speed): above the transition use running economy only.
	float P = FMath::Max(RestFloor, FMath::Lerp(Pandolf, Run, BlendT));

	const FContactStanceProfile Prof = ContactStance::Sample(StanceLevel);
	P = RestFloor + (P - RestFloor) * Prof.EnergyCostScale * FMath::Max(SurfaceEnergyScale, 0.1f);

	// Climbing: potential energy at ~25% muscular efficiency.
	const float Grade = GradePercent * 0.01f;
	if (Grade > 0.f)
	{
		P += Total * 9.81f * V * Grade / 0.25f;
	}
	return P;
}

void FContactPhysiologyModel::Update(float InDt, float Speed2D, float StanceLevel, float GradePercent, float SurfaceEnergyScale, bool bGrounded)
{
	const float Dt = FMath::Clamp(InDt, 0.f, 1.f);
	if (Dt <= 0.f)
	{
		return;
	}
	Time += Dt;

	const float P = ComputeMetabolicPower(bGrounded ? Speed2D : 0.f, StanceLevel, GradePercent, SurfaceEnergyScale);
	LastPowerW = P;

	const float CP = EffectiveCP();
	const float WMax = EffectiveWPrime();

	// W' balance (Skiba differential form).
	if (P > CP)
	{
		WBal -= (P - CP) * Dt;
	}
	else
	{
		const float Tau = 546.f * FMath::Exp(-0.01f * (CP - P)) + 316.f;
		WBal = WMax - (WMax - WBal) * FMath::Exp(-Dt / Tau);
	}
	WBal = FMath::Clamp(WBal, 0.f, WMax);

	// Chronic fatigue: hours-scale.
	if (P > 0.45f * CP)
	{
		Chronic += (P / CP) * Dt / (3.f * 3600.f);
	}
	else
	{
		Chronic -= Dt / (1.5f * 3600.f);
	}
	Chronic = FMath::Clamp(Chronic, 0.f, 1.f);

	const float Depletion = 1.f - GetWPrimeFraction();
	Fatigue = FMath::Clamp(Depletion * 0.85f + 0.35f * Chronic, 0.f, 1.f);

	// Sprint lockout with hysteresis.
	const float Frac = GetWPrimeFraction();
	if (!bSprintLocked && Frac < Settings.SprintLockoutFraction)
	{
		bSprintLocked = true;
	}
	else if (bSprintLocked && Frac > Settings.SprintResumeFraction)
	{
		bSprintLocked = false;
	}

	// Ventilation: demand rises within seconds, falls over most of a minute, and stays high while W' is depleted.
	const float DemandTarget = FMath::Clamp(P / FMath::Max(CP, 1.f), 0.f, 1.6f) / 1.6f;
	Demand += (DemandTarget - Demand) * ContactMath::LowPassAlpha(Dt, DemandTarget > Demand ? 12.f : 45.f);
	const float Combined = FMath::Clamp(0.7f * Demand + 0.6f * Depletion, 0.f, 1.f);
	BreathRateHz = FMath::Lerp(0.20f, 0.85f, Combined);
	BreathDepth = FMath::Lerp(0.12f, 1.0f, FMath::Pow(Combined, 0.8f));

	// Breath-to-breath irregularity (slow, small, deterministic).
	const float T = static_cast<float>(Time);
	const float Irregular = 1.f + 0.05f * FMath::Sin(T * 0.71f) + 0.03f * FMath::Sin(T * 1.93f + 1.3f);
	BreathPhase = FMath::Frac(BreathPhase + BreathRateHz * Irregular * Dt);
}

float FContactPhysiologyModel::GetSpeedScale(bool bSprinting) const
{
	float Scale = 1.f - 0.22f * Fatigue * Fatigue;
	if (bSprinting)
	{
		const float Frac = GetWPrimeFraction();
		if (Frac < 0.25f)
		{
			Scale *= FMath::Lerp(0.85f, 1.f, Frac / 0.25f);
		}
	}
	return Scale;
}

void FContactPhysiologyModel::Reconcile(float WPrimeFraction, float ChronicFatigue, float Alpha)
{
	const float WMax = EffectiveWPrime();
	WBal = FMath::Lerp(WBal, FMath::Clamp(WPrimeFraction, 0.f, 1.f) * WMax, Alpha);
	Chronic = FMath::Lerp(Chronic, FMath::Clamp(ChronicFatigue, 0.f, 1.f), Alpha);
}
