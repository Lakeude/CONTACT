// CONTACT - ContactSystems: weapon handling you can feel. Holding your breath on a shouldered weapon, how tiredness makes the muzzle wander, and
// leaning around cover. All of it is pure arithmetic (tested without a world); AContactSoldier feeds it and applies the result.
#pragma once

#include "CoreMinimal.h"

namespace ContactHandling
{
	/** How the lungs are doing while you hold your breath to steady a shot. */
	struct FBreath
	{
		float Air = 1.f;          // 1 full reserve .. 0 spent
		bool bHolding = false;    // really holding it right now
		float GaspLeft = 0.f;     // seconds left of forced, heaving breaths after running out (you cannot hold during them)
	};

	/** Seconds a fresh person holds their breath on a shouldered weapon, and a worn-out one. */
	inline constexpr float HoldSecondsFresh = 6.f;
	inline constexpr float HoldSecondsSpent = 2.2f;
	inline constexpr float GaspSeconds = 2.5f;
	inline constexpr float RecoverPerSecond = 0.45f;

	/** One step. bWantHold = the key is down, bAiming = the weapon is shouldered (you cannot steady a weapon you are not aiming). Fatigue 0..1. */
	CONTACTSYSTEMS_API void StepBreath(FBreath& B, bool bWantHold, bool bAiming, float Fatigue, float Dt);

	/** Multiplier on the muzzle's wander. 1 = how it was before this existed; held breath ~0.15; gasping and exhaustion are worse than ordinary. */
	CONTACTSYSTEMS_API float SwayScale(const FBreath& B, float Fatigue);
	/** Multiplier on the spread of a shot: a held breath tightens the group a little; a worn-out or gasping shooter loosens it. */
	CONTACTSYSTEMS_API float SpreadScale(const FBreath& B, float Fatigue);

	/** Sideways displacement of the eye / muzzle at full lean, cm, and the angle of the body at full lean. */
	inline constexpr float LeanLateralCm = 12.f;   // how far the chest camera really moves out at full lean (measured in Contact.Handling.Leaning...); this is for the shot's origin
	inline constexpr float LeanMaxDeg = 18.f;      // ContactChestRig.cpp uses the same figure
	/** What lean you can have: none when sprinting, climbing, prone, carrying, in a vehicle or hurt. Input -1 (left) .. +1 (right). */
	CONTACTSYSTEMS_API float LeanAllowed(float Input, float StanceLevel, bool bBusy);
}
