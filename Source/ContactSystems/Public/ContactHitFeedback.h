// CONTACT - ContactSystems: one hit-feedback path for soldiers and TEST dummies (audio, gargle, blood spray).
// Cosmetic only: every machine that sees a hit serial / down event can call this.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;

namespace ContactHitFeedback
{
	/** Region PreferTag for BodyHit / BodyHurt (Head, Neck, Torso, ArmL, …) plus whether it should gargle. */
	CONTACTSYSTEMS_API void ResolveRegionTag(AActor* Victim, const FVector& WorldHit, uint8 MedicalRegion, const TCHAR*& OutTag, bool& bOutGargle);

	/**
	 * Living (or first) hit: BodyHit + BodyHurt (gargle on neck / chance on head) + blood spray.
	 * bPlayHurt=false skips the cry (used when the body is already silent / dead except head/neck).
	 */
	CONTACTSYSTEMS_API void PlayImpact(UWorld* World, AActor* Victim, const FVector& Where, const FVector& ShotDir, float EnergyJ, uint8 MedicalRegion, bool bPlayHurt = true);

	/** Extra round into a corpse: spray + optional gargle for head/neck only. */
	CONTACTSYSTEMS_API void PlayCorpseImpact(UWorld* World, AActor* Victim, const FVector& Where, const FVector& ShotDir, float EnergyJ, uint8 MedicalRegion);
}
