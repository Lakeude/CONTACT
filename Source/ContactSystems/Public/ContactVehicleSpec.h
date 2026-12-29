// CONTACT - ContactSystems: what every drivable vehicle is (one table), and the geometry derived from its imported model.
//
// Every vehicle model in Docs/ASSETS.md that is a vehicle (not the towed howitzer) has an entry here: wheeled road vehicles, tracked
// armour, helicopters and the jet fighter. AContactVehicle reads the entry for its slug; positions of wheels and road wheels
// come from the pivots recorded in Content/Models/<slug>.parts.json, so nothing is placed by hand on the model.
//
// Frames: "model frame" = the imported model's own frame in cm (X forward, Y right, Z up, origin on the ground under it).
#pragma once

#include "CoreMinimal.h"

namespace ContactVehicles
{
	enum class EKind : uint8
	{
		Wheeled,      // raycast suspension, engine + gearbox, friction-limited tyres, steered front axle
		Tracked,      // raycast road wheels on two tracks; skid steering (the tracks are driven at different speeds)
		Helicopter,   // rigid body held up by a rotor thrust force, attitude and yaw held by torque, hover/climb assist
		Aircraft,     // rigid body with lift/drag/thrust from airspeed, control-surface torques, landing gear on raycast suspension
	};

	/** One ground contact point (a tyre or a road wheel), in the model frame. */
	struct FWheelDef
	{
		FName Pivot = NAME_None;          // model node that spins / rides the suspension (NAME_None: no visual)
		FVector ModelCm = FVector::ZeroVector;   // wheel centre
		float RadiusCm = 47.f;
		bool bSteer = false;
		bool bDriven = false;
		int32 Side = 0;                   // -1 left, +1 right (tracks)
		float LoadShare = 0.f;            // fraction of the weight this wheel carries at rest (0 = filled in equally)
	};

	struct FSpec
	{
		FString Slug;
		const TCHAR* Label = TEXT("");
		EKind Kind = EKind::Wheeled;
		float MassKg = 3500.f;

		// ---- engine, gearbox and tyres (Wheeled / Tracked) ----
		float EngineTorqueNm = 520.f;
		float IdleRpm = 800.f, RedlineRpm = 5200.f;
		float GovernorMS = 27.8f;         // top speed (the governor cuts the engine)
		float DragCdA = 3.4f;
		TArray<float> Gears = { 4.4f, 2.6f, 1.7f, 1.15f, 0.85f };
		float FinalDrive = 4.3f;
		float ReverseRatio = 4.0f;
		float MaxSteerDeg = 30.f;
		float TyreFriction = 1.05f;
		float BrakePerWheelN = 0.f;       // 0 = 0.9 g of braking spread over the wheels
		float SpringRateNPerM = 0.f;      // 0 = settles with 16.5 cm of suspension compression
		float DamperNsPerM = 0.f;         // 0 = 80 % of critical for a quarter of the mass per wheel
		float ClearanceCm = 45.f;         // underside of the collision box above the ground (Wheeled / Tracked / Aircraft)

		// ---- collision box, model frame (zero half-size = derived from the model's bounds) ----
		FVector BoxHalfCm = FVector::ZeroVector;
		float BoxCenterXCm = 0.f;
		bool bBoxCenterGiven = false;
		bool bComGiven = false;           // false: centre of mass over the load-weighted mean of the wheels
		FVector ComNudgeCm = FVector::ZeroVector;

		// ---- people ----
		TArray<FVector> Seats;            // capsule centres, model frame; seat 0 drives
		FVector EyeCm = FVector(70.f, -38.f, 176.f);   // driver's eye, model frame
		float ExitSideCm = 190.f;         // how far beside the hull a person is put when getting out

		// ---- tracked ----
		float TrackSpeedMS = 18.f;
		float TrackTractionN = 0.f;       // total pulling force of both tracks (0 = 1.0 x weight)
		float TurretTurnDegS = 40.f;

		// ---- what a hit does (ground vehicles) ----
		float ArmourJ = 0.f;              // a projectile with less energy than this does nothing to the hull, engine or turret
		float HullJ = 250000.f;           // energy past the armour that wrecks the hull (an engine takes a fifth of it, tyres far less)
		float BlastLossPerMJ = 0.30f;     // hull lost to a charge of 1 MJ going off against it
		bool bEngineFront = true;

		// ---- the gun in the turret, fired by the driver (GunReloadS 0: none) ----
		const TCHAR* GunName = TEXT("");
		float GunReloadS = 0.f;
		int32 GunRounds = 0;
		float GunVelocityMS = 1000.f;
		float GunRoundJ = 0.f;            // what the round itself carries into what it hits
		float GunBlastJ = 0.f;
		float GunLengthCm = 300.f;        // trunnion to muzzle

		// ---- helicopter ----
		float ClimbMS = 5.f;              // vertical speed at full collective
		float MaxTiltDeg = 22.f;          // forward tilt at full cyclic
		float YawRateDegS = 70.f;
		float RotorSpinUpS = 6.f;
		float MaxThrustG = 1.9f;          // peak rotor thrust in multiples of weight

		// ---- aircraft ----
		float ThrustN = 15000.f;
		float WingAreaM2 = 21.f;
		float ClAlpha = 5.2f;
		float Cl0 = 0.25f;
		float StallDeg = 16.f;
		float PropFadeMS = 110.f;         // thrust falls to zero at this airspeed

		// ---- explicit contact points (Aircraft); empty = derived from model nodes ----
		TArray<FWheelDef> ExplicitWheels;
	};

	/** The vehicle table. */
	CONTACTSYSTEMS_API const TArray<FSpec>& All();
	CONTACTSYSTEMS_API const FSpec* Find(const FString& Slug);

	/** What the spec and the model's pivots give: contact points, collision box, centre of mass and where the chassis sits. */
	struct FGeometry
	{
		TArray<FWheelDef> Wheels;
		FVector BoxHalf = FVector(280, 98, 38);
		FVector OriginModelCm = FVector::ZeroVector;   // the chassis' own origin (centre of its collision box) in the model frame
		FVector ComLocal = FVector::ZeroVector;        // centre of mass relative to that origin
		float ModelRootZ = 0.f;                        // the model's origin relative to the chassis origin (Z; X is -OriginModelCm.X)
		float RestMountHeightCm = 0.f;                 // suspension ray origin above the ground at rest
		bool bValid = false;
		FVector ToLocal(const FVector& ModelCm) const { return ModelCm - OriginModelCm; }
	};
	CONTACTSYSTEMS_API FGeometry BuildGeometry(const FSpec& Spec);

	constexpr int32 MaxSeats = 8;
	constexpr float SettledCompressionCm = 16.5f;
	constexpr float SuspensionRestCm = 30.f;
	constexpr float SuspensionTravelCm = 28.f;
	/** Ray origin height above the wheel centre at rest: the ray starts this far above where the settled wheel centre is. */
	constexpr float MountAboveWheelCm = SuspensionRestCm + SuspensionTravelCm - SettledCompressionCm;   // 41.5
}
