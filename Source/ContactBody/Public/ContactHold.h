// CONTACT - ContactBody: the real shape of a held weapon around each hand, and where on it the hands belong.
//
// A weapon is measured once from its own triangles. FContactGripField answers "how far is this point from the weapon's surface" (negative
// inside it), which is what lets a palm rest on any grip and fingers close until they touch, without per-weapon numbers.

#pragma once

#include "CoreMinimal.h"

/** Signed distance to a weapon's surface in a box around one hand, in the weapon's own frame (cm). */
struct CONTACTBODY_API FContactGripField
{
	FVector Origin = FVector::ZeroVector;
	FIntVector Size = FIntVector::ZeroValue;
	float Cell = 0.5f;
	TArray<float> Values;

	/** Builds the field from points that cover the surface (closer together than a cell). False when there is nothing in the box. */
	bool Build(const TArray<FVector3f>& SurfacePoints, const FBox& Box, float CellCm = 0.5f);
	float Distance(const FVector& P) const;
	bool Contains(const FVector& P) const;

	/** Walks from Start along Dir (unit) until the surface is Gap away. False if nothing is met within MaxCm. */
	bool March(const FVector& Start, const FVector& Dir, float MaxCm, float Gap, FVector& OutHit) const;
};

/** How the support hand holds a weapon. */
enum class EContactSupportHold : uint8
{
	UnderGuard,       // palm up under a handguard, pump or forend
	VerticalGrip,     // wrapped around a hanging grip
	OverFiringHand,   // a sidearm: closed over the firing hand
};

/** Everything the finger solver needs to know about the weapon in hand. */
struct FContactHold
{
	TSharedPtr<const FContactGripField, ESPMode::ThreadSafe> Field[2];   // [0] around the left hand, [1] around the right
	FVector FieldShift[2] = { FVector::ZeroVector, FVector::ZeroVector };   // how far that part has moved since it was measured (a pump)
	FVector Trigger = FVector::ZeroVector;
	FVector FrameRest = FVector::ZeroVector;   // where the tip of the trigger finger lies while it is off the trigger: on the side of the frame, above the guard
	FVector ThumbRest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	EContactSupportHold Support = EContactSupportHold::UnderGuard;
	bool bStockGrip = false;
	bool bValid = false;
};
