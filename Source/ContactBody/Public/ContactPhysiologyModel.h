// CONTACT - ContactBody

#pragma once

#include "CoreMinimal.h"

struct FContactPhysiologySettings
{
	float BodyMassKg = 80.f;
	float LoadKg = 25.f;
	/** Critical power (metabolic watts): the highest sustainable output. */
	float CriticalPowerW = 1100.f;
	/** W' (joules): work capacity above critical power. */
	float WPrimeJ = 35000.f;
	/** Physical condition multiplier on CP and W'. */
	float Fitness = 1.f;
	float AmbientTempC = 18.f;

	/** Sprinting is refused below this fraction of W' and only re-allowed above SprintResumeFraction (hysteresis). */
	float SprintLockoutFraction = 0.06f;
	float SprintResumeFraction = 0.15f;
};

/**
 * Energy and breathing model for a loaded human.
 *
 *  - Metabolic power from speed, load, grade, surface and stance (Pandolf-style for walking, ~3.8 J/kg/m for running).
 *  - The critical-power / W' balance model (Skiba differential form): going above CP drains W' linearly, going below CP
 *    restores it exponentially with a time constant of roughly 5-10 minutes. There is NO instantly refilling stamina bar.
 *  - A slow "chronic" fatigue term for long marches that lowers CP for hours.
 *  - Ventilation follows demand with different rise/fall time constants, and stays elevated while W' is depleted
 *    (recovery breathing). It supplies the breath phase/depth the chest camera rides on.
 *
 * Pure C++; deterministic given the same inputs.
 */
class CONTACTBODY_API FContactPhysiologyModel
{
public:
	void Configure(const FContactPhysiologySettings& InSettings);
	void Reset();

	/**
	 * @param Speed2D cm/s horizontal
	 * @param StanceLevel 0..3
	 * @param GradePercent positive uphill
	 * @param SurfaceEnergyScale terrain factor
	 */
	void Update(float Dt, float Speed2D, float StanceLevel, float GradePercent, float SurfaceEnergyScale, bool bGrounded);

	/** Metabolic power (W) the model would assign to the given conditions (no state change). */
	float ComputeMetabolicPower(float Speed2D, float StanceLevel, float GradePercent, float SurfaceEnergyScale) const;

	/** 0 fresh .. 1 exhausted. */
	float GetFatigue() const { return Fatigue; }
	float GetBreathPhase() const { return BreathPhase; }
	float GetBreathDepth() const { return BreathDepth; }
	float GetBreathRateHz() const { return BreathRateHz; }
	void SetLoadKg(float InLoadKg) { Settings.LoadKg = InLoadKg; }
	/** Fraction of W' remaining (1 = full). */
	float GetWPrimeFraction() const;
	float GetChronicFatigue() const { return Chronic; }
	float GetLastPowerW() const { return LastPowerW; }
	bool CanSprint() const { return !bSprintLocked; }
	/** Multiplier on maximum speed from fatigue. */
	float GetSpeedScale(bool bSprinting) const;

	/** Replication reconcile: blend local state toward authoritative values. */
	void Reconcile(float WPrimeFraction, float ChronicFatigue, float Alpha);

	const FContactPhysiologySettings& GetSettings() const { return Settings; }

private:
	float EffectiveCP() const;
	float EffectiveWPrime() const;

	FContactPhysiologySettings Settings;
	float WBal = 35000.f;
	float Chronic = 0.f;
	float Demand = 0.08f;
	float Fatigue = 0.f;
	float BreathPhase = 0.f;
	float BreathRateHz = 0.2f;
	float BreathDepth = 0.12f;
	float LastPowerW = 0.f;
	double Time = 0.0;
	bool bSprintLocked = false;
};
