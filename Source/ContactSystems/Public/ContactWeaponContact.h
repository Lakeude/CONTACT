// CONTACT - ContactSystems: a held weapon meeting the world.
//
// Every frame the soldier works out where the weapon would like to be (hip, sights, reload, running...). This takes that pose, sweeps the weapon's own
// measured shape against whatever is really there, and finds the least it has to be drawn back, lowered or turned aside for all of it to be clear. It
// knows nothing about particular walls or objects: anything that blocks sight or movement counts, and the bodies of vehicles.

#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"

class UWorld;

/** One line of the weapon's outline, swept as a ball along it. Weapon frame (X to the muzzle, Y right, Z up), cm. */
struct FContactGunProbe
{
	FVector From = FVector::ZeroVector;
	FVector To = FVector::ZeroVector;
	float Radius = 2.f;
	/** Only the barrel is stopped by the ground: a magazine or a hand may rest on it. */
	bool bMeetsFloor = false;
};

/** The outline of one weapon, measured once from its model. */
struct CONTACTSYSTEMS_API FContactGunShape
{
	TArray<FContactGunProbe> Probes;
	FVector Grip = FVector::ZeroVector;
	float FrontX = 0.f, RearX = 0.f;
	bool bSidearm = false;
	bool bValid = false;

	/** Points cover the model's surface; without any (a dedicated server draws nothing) the barrel and the hands are used. */
	void Build(const TArray<FVector>& Points, const FVector& RightGrip, const FVector& LeftGrip, const FVector& Muzzle, bool bIsSidearm);
};

/** Where the person holding it stands. The weapon is always swept outward from inside this body, so it can never start on the far side of a wall. */
struct FContactGunHolder
{
	FVector Axis = FVector::ZeroVector;   // the middle of the body (its height is not used)
	FQuat Yaw = FQuat::Identity;          // which way the chest faces
	float ChestZ = 0.f, FloorZ = 0.f;
	float Radius = 32.f;
};

/** How a weapon gets out of the way. The order matters: changing from one to another goes through those between. */
enum class EContactGunWay : uint8 { Down, Left, Up, Count };

class CONTACTSYSTEMS_API FContactWeaponContact
{
public:
	static constexpr int32 Ways = static_cast<int32>(EContactGunWay::Count);

	/** Solves this frame. Free is where the weapon would be with nothing in the way. */
	void Update(UWorld* World, const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder, const FVector& Velocity, float YawRateDegS,
		const FCollisionQueryParams& Ignore, float DeltaSeconds, bool bSnap = false);
	/** Nothing to solve (no weapon out, in a vehicle): it goes back to its free pose. */
	void Release(float DeltaSeconds);

	/** The weapon's pose with the contact applied. */
	FTransform Place(const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder) const;

	/** The least displacement (0..1; above 1 = nowhere is clear) that would make another free pose clear. */
	float Required(UWorld* World, const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder, const FCollisionQueryParams& Ignore);

	bool IsActive() const { return Amount > 0.001f; }
	/** 0 = where it wants to be, 1 = held right in against the body. */
	float GetAmount() const { return Amount; }
	/** What the last solve asked for, before smoothing. */
	float GetWanted() const { return Wanted; }
	EContactGunWay GetWay() const { return Way; }
	/** The way it is really held, as a position along the ways: between two of them while it changes. */
	float GetLean() const { return Lean; }

private:
	struct FQuery;
	static FTransform PlaceAlong(const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder, float InWay, float T);
	static bool IsClear(const FQuery& Q, float InWay, float T);
	static float Need(const FQuery& Q, EContactGunWay InWay, float Hint);
	/** How far back towards its free pose it can be brought from here, this way, without going through anything. */
	static float WayBack(const FQuery& Q, float InWay, float From);
	/** Whether it can be swung over from one way to another, held in this far, without going through anything. */
	static bool CanSwing(const FQuery& Q, float From, float To, float T);
	static float Cost(const FQuery& Q, EContactGunWay InWay, float T);
	void Smooth(float DeltaSeconds);

	float Amount = 0.f, Wanted = 0.f, Speed = 0.f;
	float Lean = static_cast<float>(EContactGunWay::Down);   // the way it is really going, between two of them while it changes
	EContactGunWay Way = EContactGunWay::Down;
	float RethinkIn = 0.f, CaughtFor = 0.f;
	float Room = 32.f;   // from the middle of the body to what is in front of it, when that is less than its own width
};
