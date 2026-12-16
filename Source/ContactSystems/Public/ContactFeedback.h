// Copyright CONTACT. Hit feedback for the local player: a hit marker when your round lands on a person, and where a hit on you came from.
// The gameplay code pushes events here; the HUD widget (SHitFeedback, in the CONTACT module) reads them. Nothing here is replicated: every event is
// raised on the machine that feels it (the shooter's, through a client RPC; the victim's, from the replicated hit serial).
#pragma once

#include "CoreMinimal.h"

namespace ContactFeedback
{
	struct FDamageEvent
	{
		double Time = 0.0;                      // real seconds (FPlatformTime::Seconds)
		FVector FromWorld = FVector::ZeroVector; // unit vector pointing from the victim toward where the hit came from
		float Severity = 0.f;                   // 0..1
	};

	CONTACTSYSTEMS_API void PushHitMarker(bool bHeavy);
	CONTACTSYSTEMS_API void PushDamage(const FVector& FromWorldDirection, float Severity);
	CONTACTSYSTEMS_API double LastHitMarkerTime();
	CONTACTSYSTEMS_API bool LastHitMarkerHeavy();
	CONTACTSYSTEMS_API const TArray<FDamageEvent>& RecentDamage();   // newest last; entries older than a few seconds are dropped as new ones arrive
	CONTACTSYSTEMS_API void Reset();

	/** The marker's strength (1 at the hit, 0 after kMarkerSeconds): pure, so it can be tested. */
	CONTACTSYSTEMS_API float MarkerAlpha(double Now, double HitAt);
	/** The red edge flash and the direction arrow fade the same way over kDamageSeconds. */
	CONTACTSYSTEMS_API float DamageAlpha(double Now, double At, float Severity);
	/** The angle on the screen (degrees, 0 = ahead/top, clockwise positive) of a hit that came from FromWorld, for a view looking along ViewYawDeg. */
	CONTACTSYSTEMS_API float ScreenAngleDeg(const FVector& FromWorld, float ViewYawDeg);
	/** How hard a hit felt, 0..1, from the energy that was delivered (a pistol round is about 500 J, a rifle round about 1700 J). */
	CONTACTSYSTEMS_API float SeverityFromEnergy(float Joules);

	constexpr double kMarkerSeconds = 0.22;
	constexpr double kDamageSeconds = 1.6;
	// ---- suppression: rounds cracking past you and blasts near you. Local to the player who feels them; nothing here is replicated. ----
	/** How suppressed a round passing DistanceCm from your head makes you (0 beyond kNearMissCm; more for a heavier round). Pure. */
	CONTACTSYSTEMS_API float NearMissAmount(float DistanceCm, float EnergyJ);
	/** How deafened a blast of MassKg of explosive DistanceCm away leaves you (0 beyond kBlastReachCm). Pure. */
	CONTACTSYSTEMS_API float BlastDeafness(float DistanceCm, float MassKg);
	/** Feeling it. Both do nothing when the setting "Hit feedback" is off. */
	CONTACTSYSTEMS_API void AddNearMiss(float DistanceCm, float EnergyJ);
	CONTACTSYSTEMS_API void AddBlast(float DistanceCm, float MassKg);
	/** Every frame for the local player: suppression fades in about 4 s, deafness in about 8 s. */
	CONTACTSYSTEMS_API void TickSuppression(float Dt);
	CONTACTSYSTEMS_API float GetSuppression();   // 0..1: the edges of the picture darken, the hands flinch
	CONTACTSYSTEMS_API float GetDeafness();      // 0..1: the world is quieter and something rings
	/** The gain every world sound is played at because of it (1 = untouched). Pure. */
	CONTACTSYSTEMS_API float HearingGain(float Deafness);
	/** Seconds from the last near miss (real time), for the flinch. */
	CONTACTSYSTEMS_API double LastNearMissTime();

	// ---- notices: a line of text low on the screen ("Still bleeding: treat them first"). Local only; the server sends it with a client RPC. ----
	CONTACTSYSTEMS_API void PushNotice(const FString& Text);
	/** The current notice and how visible it is (0..1); false when there is none. */
	CONTACTSYSTEMS_API bool GetNotice(FString& OutText, float& OutAlpha);
	constexpr double kNoticeSeconds = 3.5;

	constexpr float kNearMissCm = 450.f;
	constexpr float kBlastReachCm = 3500.f;
}
