// CONTACT - ContactSystems: weapon handling. See ContactHandling.h.
#include "ContactHandling.h"

namespace ContactHandling
{
	void StepBreath(FBreath& B, bool bWantHold, bool bAiming, float Fatigue, float Dt)
	{
		Dt = FMath::Max(Dt, 0.f);
		Fatigue = FMath::Clamp(Fatigue, 0.f, 1.f);
		if (B.GaspLeft > 0.f)
		{
			B.GaspLeft = FMath::Max(0.f, B.GaspLeft - Dt);
			B.bHolding = false;
			B.Air = FMath::Min(1.f, B.Air + RecoverPerSecond * 0.5f * Dt);   // the heaving breaths only start to refill the reserve
			return;
		}
		const bool bCan = bWantHold && bAiming && B.Air > 0.f;
		B.bHolding = bCan;
		if (bCan)
		{
			const float Seconds = FMath::Lerp(HoldSecondsFresh, HoldSecondsSpent, Fatigue);
			B.Air = FMath::Max(0.f, B.Air - Dt / Seconds);
			if (B.Air <= 0.f) { B.bHolding = false; B.GaspLeft = GaspSeconds; }
		}
		else
		{
			B.Air = FMath::Min(1.f, B.Air + RecoverPerSecond * Dt);
		}
	}

	float SwayScale(const FBreath& B, float Fatigue)
	{
		Fatigue = FMath::Clamp(Fatigue, 0.f, 1.f);
		if (B.bHolding) { return 0.15f; }
		if (B.GaspLeft > 0.f) { return 1.8f + 0.6f * Fatigue; }
		return 1.f + 0.8f * Fatigue;
	}

	float SpreadScale(const FBreath& B, float Fatigue)
	{
		Fatigue = FMath::Clamp(Fatigue, 0.f, 1.f);
		if (B.bHolding) { return 0.7f; }
		if (B.GaspLeft > 0.f) { return 1.3f + 0.2f * Fatigue; }
		return 1.f + 0.3f * Fatigue;
	}

	float LeanAllowed(float Input, float StanceLevel, bool bBusy)
	{
		if (bBusy) { return 0.f; }
		const float Prone = FMath::Clamp(StanceLevel - 2.f, 0.f, 1.f);   // no leaning on your belly
		return FMath::Clamp(Input, -1.f, 1.f) * (1.f - Prone);
	}
}
