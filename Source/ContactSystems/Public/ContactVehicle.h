// CONTACT - ContactSystems: drivable vehicles - every imported vehicle model, from the cargo truck to the helicopters and the fighter.
//
// One pawn class, four kinds of dynamics (see ContactVehicleSpec.h for the table):
//   Wheeled     raycast suspension (spring + damper), a torque-curve engine with an automatic gearbox, friction-limited tyres
//               (longitudinal and lateral grip limited by load), speed-dependent steering, brakes, handbrake, aerodynamic drag.
//   Tracked     raycast road wheels on two tracks, skid steering (the tracks are driven at different speeds), turret follows the look direction.
//   Helicopter  a rigid body held up by a rotor thrust force that follows the collective (vertical-speed hold), its attitude and yaw
//               held by torque, cyclic = target tilt, pedals = yaw rate, drag. A flight-assist model, not a rotor-dynamics simulation.
//   Aircraft    a rigid body with lift / drag / thrust from airspeed and angle of attack, control-surface torques, stall, and landing
//               gear on the same raycast suspension as the cars.
// The chassis is a simulated rigid body, so every kind pitches, rolls, can be flipped and is pushed around by the world.
// Humans ride in the seats the model has (driver / pilot first). This is a game-grade model, not an engineering simulation.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "ContactModels.h"
#include "ContactVehicleSpec.h"
#include "Engine/EngineTypes.h"
#include "ContactVehicle.generated.h"

class UBoxComponent;
class UProceduralMeshComponent;
class UCameraComponent;
class UAudioComponent;
class UContactRecordingComponent;
class AContactCharacter;

USTRUCT()
struct FContactVehicleInput
{
	GENERATED_BODY()
	UPROPERTY() float Throttle = 0.f;   // -1 (reverse / back / elevator forward) .. 1
	UPROPERTY() float Steer = 0.f;      // -1 left .. 1 right
	UPROPERTY() float Brake = 0.f;      // 0..1
	UPROPERTY() bool bHandbrake = false;
	UPROPERTY() float Lift = 0.f;       // -1 .. 1: engine power (aircraft)
	// ---- helicopter: the three controls are separate (see ContactFlight.h) ----
	UPROPERTY() float CyclicPitch = 0.f;       // -1..1, + = stick forward (nose down)
	UPROPERTY() float CyclicRoll = 0.f;        // -1..1, + = stick right
	UPROPERTY() float Pedal = 0.f;             // -1..1, + = right pedal (nose right)
	UPROPERTY() float CollectiveRate = 0.f;    // collective change per second the pilot is asking for (the lever itself persists in the aircraft)
	UPROPERTY() float CollectiveSet = -1.f;    // >= 0: the lever is set to this (a throttle axis on a joystick)
};

/** The parts of a ground vehicle that can be knocked out one by one. The hull is the vehicle as a whole. */
enum class EContactVehiclePart : uint8 { Hull, Engine, LeftRunning, RightRunning, Turret, Count };

UCLASS()
class CONTACTSYSTEMS_API AContactVehicle : public APawn
{
	GENERATED_BODY()

public:
	AContactVehicle();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;

	/** Which imported vehicle this is (a slug in the vehicle table). Set before the actor is spawned into the world. */
	UPROPERTY(Replicated) FString VehicleSlug = TEXT("military-utility-vehicle");

	/** Spawns the vehicle with this model standing on the ground at GroundLocation (the chassis is placed at its rest height). */
	static AContactVehicle* SpawnVehicle(UWorld* World, const FString& Slug, const FVector& GroundLocation, const FRotator& Rotation);

	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Chassis;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> BodyMesh;   // procedural fall-back, used only when the imported truck is absent
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> InteriorMesh;   // procedural cabin interior (dash, seats, console, pillars, headliner)
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> InteriorWheelMesh;   // procedural steering wheel when the imported model lacks one
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UPointLightComponent> CabinLight;        // soft subtle cabin dash bounce fill light
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> HeliHullMesh;        // custom tactical Black Hawk-style fuselage for utility-helicopter
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> HeliMainRotorMesh;   // 4-blade swept-tip main rotor
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> HeliTailRotorMesh;   // canted 4-blade anti-torque tail rotor
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> ModelRoot;           // origin of the imported model, on the ground under the chassis
	bool UsesImportedModel() const { return Model.Meshes.Num() > 0; }
	const FContactModelInstance& GetModel() const { return Model; }

	// ---- weapons held up against the hull ----
	// The chassis is one box, which is all that driving and walking need. A barrel pushed at a window or a wing needs the shape that is drawn, so while
	// somebody with a weapon stands close the visible meshes can be hit too, on a channel that nothing else looks at.
	static constexpr ECollisionChannel WeaponSolidChannel = ECC_GameTraceChannel1;
	/** Keeps the visible hull solid to weapons for the next second. */
	void KeepWeaponSolid();
	bool IsWeaponSolid() const { return WeaponSolidLeft > 0.f && WeaponSolid.Num() > 0; }
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> WheelMesh[4];
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> DriverCamera;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UContactRecordingComponent> Recording;

	// ---- what this vehicle is ----
	const ContactVehicles::FSpec& GetSpec() const { return *Spec; }
	const ContactVehicles::FGeometry& GetGeometry() const { return Geo; }
	ContactVehicles::EKind GetKind() const { return Spec->Kind; }
	int32 GetSeatCount() const { return Spec->Seats.Num(); }

	// ---- tuning actually in use (SI units; positions in cm) ----
	float MassKg = 3500.f;
	float WheelRadiusCm = 47.f;
	float SuspensionRestCm = 30.f;
	float SuspensionTravelCm = 28.f;
	float SpringRateNPerM = 52000.f;
	float DamperNsPerM = 6200.f;
	float TyreFriction = 1.05f;
	float MaxSteerDeg = 30.f;
	float MaxBrakeForcePerWheelN = 9000.f;
	float EngineTorqueMaxNm = 520.f;
	float IdleRpm = 800.f, RedlineRpm = 5200.f;
	float GovernorMS = 27.8f;           // ~100 km/h
	float DragCdA = 3.4f;
	TArray<float> GearRatios = { 4.4f, 2.6f, 1.7f, 1.15f, 0.85f };
	float FinalDrive = 4.3f;
	float ReverseRatio = 4.0f;

	/** Authority or owning client: set what the driver is asking for. */
	void SetDriveInput(float Throttle, float Steer, float Brake, bool bHandbrake, float Lift = 0.f);
	UFUNCTION(Server, Unreliable, WithValidation) void ServerSetDriveInput(FContactVehicleInput In);

	// ---- helicopter flight (ContactFlight.h has the tuning; the model is StepHelicopter in ContactVehicleDynamics.cpp) ----
	/** The pilot's stick for this frame. Collective is a lever that stays where it is set: CollectiveRate moves it, CollectiveSet puts it somewhere. */
	void SetHeliInput(float CyclicPitch, float CyclicRoll, float Pedal, float CollectiveRate, float CollectiveSet = -1.f);
	/** Turns the pilot's head (degrees, relative to the airframe). */
	void AddHeliLook(float DYawDeg, float DPitchDeg);
	void CentreHeliLook() { HeliLookYaw = 0.f; HeliLookPitch = 0.f; }
	/** Pilot: start (true) or stop (false) the engine. A rotor that is turning takes seconds to spool up or down. */
	UFUNCTION(Server, Reliable) void ServerSetEngine(bool bOn);
	/** Authority. */
	void SetEngineRequested(bool bOn);
	bool IsEngineRequested() const { return bEngineRequested; }
	/** Collective lever 0..1 (replicated). */
	float GetCollective() const { return Collective; }
	/** The thrust the rotor makes right now divided by the aircraft's weight (1 = hovering). */
	float GetThrustOverWeight() const { return ThrustOverWeightNow; }
	/** 1 = new, 0 = wrecked. */
	float GetAirframeHealth() const { return AirframeHealth; }
	float GetRotorHealth() const { return RotorHealth; }
	bool IsWrecked() const { return AirframeHealth <= 0.f || RotorHealth <= 0.f; }
	float GetClimbRateMS() const;
	/** Rotor radius, cm and hub position in the chassis frame (from the model and Config/ContactFlight.ini). */
	float GetRotorRadiusCm() const { return HeliRotorRadiusCm; }
	FVector GetRotorHubLocal() const { return HeliHubLocal; }
	/** Authority: damage the airframe or the rotor (also used by tests). Fractions of full health. */
	void DamageHelicopter(float AirframeLoss, float RotorLoss);
	// ---- ground vehicles: damage by part ----
	/** What a hit at this place lands on. */
	EContactVehiclePart PartAt(const FVector& World) const;
	/** "engine", "left track", "right wheels"... */
	const TCHAR* PartName(EContactVehiclePart Part) const;
	/** 1 = sound, 0 = knocked out. */
	float GetPartHealth(EContactVehiclePart Part) const { return Part == EContactVehiclePart::Hull ? AirframeHealth : PartHealth[static_cast<int32>(Part)]; }
	/** 0..1: how much of its pull the engine still gives. */
	float GetEnginePower() const;
	/** Can it still move under its own power? */
	bool CanDrive() const;
	/** Authority. A round struck it here with this much energy. False when it bounced off or the vehicle takes no damage this way (aircraft). */
	bool TakeProjectile(const FVector& At, float EnergyJ);
	/** Authority. A charge went off here. */
	bool TakeBlast(const FVector& Center, float EnergyJ);
	/** Authority. Everything sound again, the gun full. */
	void RestoreCondition();
	DECLARE_MULTICAST_DELEGATE_FourParams(FPartHitSignature, const FVector& /*Where*/, EContactVehiclePart, float /*Loss of that part, 0..1*/, bool /*bStoppedByArmour*/);
	FPartHitSignature OnPartHit;
	/** A wreck is put back where it started after a minute. Off for the training range's targets, which are reset by hand. */
	bool bRespawnsAfterWreck = true;
	/** Moved by something else (the training range's sled): no physics of its own. */
	void SetOnSled(bool bOn);

	// ---- the gun in the turret ----
	bool HasGun() const;
	int32 GetGunRounds() const { return GunRounds; }
	/** 0..1, 1 = loaded. */
	float GetGunReady() const;
	/** The turret has come round to where the driver is looking. */
	bool IsGunOnTarget() const;
	/** The driver's trigger, on the machine that is driving. */
	void RequestFireGun();
	/** Authority. */
	bool FireGun(const FVector& Direction);
	UFUNCTION(Server, Reliable) void ServerFireGun(FVector_NetQuantizeNormal Direction);
	UFUNCTION(NetMulticast, Unreliable) void MulticastGunFired(FVector_NetQuantize Muzzle, FVector_NetQuantizeNormal Direction);
	void RearmGun();
	FVector GetGunPivot() const;

	/** Authority: after a wreck, put the helicopter back at its spawn after RespawnDelaySeconds (default 60). */
	void RespawnHelicopter();
	/** Heard and seen on every machine: 0 hard landing, 1 rotor strike, 2 aircraft wrecked. */
	UFUNCTION(NetMulticast, Unreliable) void MulticastHeliEvent(uint8 Kind, FVector Where, float Magnitude);
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FHeliEventSignature, uint8 /*Kind*/, const FVector& /*Where*/, float /*Magnitude*/);
	FHeliEventSignature OnHeliEvent;

	// ---- seats ----
	static constexpr int32 SeatCount = 8;   // == ContactVehicles::MaxSeats (UHT needs a literal array size)
	/** Occupant of each seat (null = empty). Seat 0 is the driver / pilot. Only the first GetSeatCount() exist for this model. */
	UPROPERTY(Replicated) TObjectPtr<AContactCharacter> Seats[8];
	int32 GetOccupantCount() const;
	/** Authority. Puts a soldier into the first free seat (driver first) and gives the driver the controls. Returns the seat or INDEX_NONE. */
	int32 TryEnter(AContactCharacter* Character);
	/** Authority. Takes a soldier out and puts them on the ground beside the hull (refused in the air). */
	bool Exit(AContactCharacter* Character);

	// ---- crews: seat switching, firing from the doors, and loading casualties ----
	/** The seat this person sits in, or INDEX_NONE. */
	int32 FindSeatOf(const AContactCharacter* Character) const;
	/** Whether the person in this seat may use their weapon. Helicopters: the cabin seats (2 and up), out of the doors; not the pilot and co-pilot. Nothing else: the cab of a truck is no place to swing a rifle. */
	bool CanFireFromSeat(int32 Seat) const;
	/**
	 * Authority. Moves a seated person to another EMPTY seat (the controls follow the pilot's seat: a player who takes seat 0 flies, one who leaves it stops).
	 * Refused: no such seat, taken, or (to or from the pilot's seat) the aircraft is not on the ground.
	 */
	bool SwitchSeat(AContactCharacter* Character, int32 ToSeat, FString* OutWhy = nullptr);
	/** The next empty seat after FromSeat (wrapping), or INDEX_NONE. */
	int32 NextFreeSeat(int32 FromSeat) const;
	/** The widest distance from the hull at which a carried casualty can be put in. */
	static constexpr float LoadReachCm = 350.f;
	/**
	 * Authority. Puts a casualty into the first free crew seat (never the pilot's). A casualty who is still bleeding badly is refused: stop the bleeding first
	 * (see UContactTreatComponent). The casualty is taken from whoever is carrying them. Only a soldier's body can be loaded (not a TEST-map dummy).
	 */
	bool TryLoadCasualty(class AContactSoldier* Casualty, FString* OutWhy = nullptr);
	/** Authority. Takes the first casualty out through the door and sets them down. Returns who, or null. */
	class AContactSoldier* UnloadCasualty();
	/** Number of casualties aboard (out cold or dead). */
	int32 GetCasualtyCount() const;
	/** Seats whose occupant was LOADED as a casualty (bit per seat). Somebody who passes out on their own still slumps out of the door; a loaded casualty stays put. */
	uint8 LoadedSeats = 0;

	// ---- cargo: BUILD points and AMMO for a field base (taken out with the F menu) ----
	UPROPERTY(Replicated) int32 BuildCargo = 0;
	UPROPERTY(Replicated) int32 AmmoCargo = 0;
	/** Logistics cargo loaded at a main base: fuel (litres), medical supplies and repair parts. BuildCargo is the repair-parts / construction stock. */
	UPROPERTY(Replicated) int32 FuelCargo = 0;
	UPROPERTY(Replicated) int32 MedicalCargo = 0;
	/** Fuel in the vehicle's own tank, 0..100. Driving and flying burn it; an empty tank stops the engine. */
	UPROPERTY(Replicated) float Fuel = 100.f;
	float GetFuel() const { return Fuel; }
	/** Authority. Restores up to Amount of the hull and rotor condition (0..1). */
	void RepairAirframe(float Amount)
	{
		if (!HasAuthority()) { return; }
		AirframeHealth = FMath::Min(1.f, AirframeHealth + Amount);
		RotorHealth = FMath::Min(1.f, RotorHealth + Amount);
		for (float& P : PartHealth) { P = FMath::Min(1.f, P + Amount); }
	}
	int32 GetBuildCargo() const { return BuildCargo; }
	int32 GetAmmoCargo() const { return AmmoCargo; }
	/** Authority. Moves up to Amount build points out of the vehicle. Returns false when empty. */
	bool TakeBuildCargo(int32 Amount, int32& OutTaken);
	bool TakeAmmoCargo(int32 Amount, int32& OutTaken);
	/** Authority. Throws a person out of their seat at speed (a crash): through the side, with the vehicle's momentum, in any state of flight. They go limp. */
	bool Eject(AContactCharacter* Character, const FVector& VelocityCmS, float LimpSeconds);

	// ---- crashes: the crew are strapped in, and a hard enough stop injures them (and a harder one throws them out) ----
	/** Change of speed (m/s) within a tenth of a second that crew are restrained against; beyond it they are hurt. */
	static constexpr float RestrainedDeltaVMS = 6.f;
	/** Change of speed (m/s) beyond which belts and doors fail and the crew leave their seats. */
	static constexpr float EjectionDeltaVMS = 12.f;
	/** The largest sudden change of speed (m/s) within a tenth of a second that this vehicle has had with people aboard. */
	float GetLastCrashDeltaVMS() const { return LastCrashDeltaVMS; }
	/** Authority. Applies a crash of this severity to everybody aboard (also used by tests). Velocity before the impact, cm/s. */
	void CrashCrew(float DeltaVMS, const FVector& OldVelocityCmS);
	/** Whether a person can step out right now (aircraft must be on the ground and nearly stopped). */
	bool CanExitNow() const;
	FVector SeatLocalLocation(int32 Seat) const;
	/** Distance from a point to the vehicle's hull, for "close enough to get in" (a 20 m truck has its door 7 m from its centre). */
	float DistanceToHull(const FVector& Point) const;

	// ---- view: always first person, from the person's own eyes in the vehicle ----
	void ActivateCabinCamera();

	// ---- state for tests, HUD and sound ----
	float GetSpeedMS() const;
	float GetForwardSpeedMS() const;
	float GetEngineRpm() const { return EngineRpm; }
	int32 GetGear() const { return Gear; }
	int32 GetWheelsOnGround() const;
	int32 GetWheelCount() const { return Wheels.Num(); }
	float GetSteerAngleDeg() const { return SteerAngleDeg; }
	float GetWheelCompressionCm(int32 Wheel) const { return Wheels.IsValidIndex(Wheel) ? Wheels[Wheel].CompressionCm : 0.f; }
	bool IsUpright() const;
	float GetRotorSpeed() const { return RotorSpeed; }       // 0..1 (helicopters, replicated)
	float GetThrottleSetting() const { return ThrottleSetting; }   // 0..1 (aircraft)
	float GetThrottleInput() const { return Input.Throttle; }
	float GetBrakeInput() const { return Input.Brake; }
	bool IsHandbrakeOn() const { return Input.bHandbrake; }
	float GetAirspeedMS() const { return GetSpeedMS(); }
	float GetAltitudeAglCm() const;
	float GetTurretYawDeg() const { return TurretYawDeg; }

private:
	struct FWheel
	{
		FVector MountLocal = FVector::ZeroVector;
		float RadiusCm = 47.f;
		float SpringN = 0.f, DamperN = 0.f;
		bool bFront = false;       // steered
		bool bDriven = false;
		int32 Side = 0;
		bool bGrounded = false;
		float CompressionCm = 0.f;
		float PrevCompressionCm = 0.f;
		float SpinRad = 0.f;
		float LoadN = 0.f;
		FVector ContactPoint = FVector::ZeroVector;
		bool bMud = false;
		float GroundCheckIn = 0.f;
	};
	void LosePart(EContactVehiclePart Part, float Loss, const FVector& Where);
	void CheckGroundWreck();
	void ApplySpec();
	void StepPhysics(float Dt);
	void StepWheeled(float Dt);
	void StepTracked(float Dt);
	void StepHelicopter(float Dt);
	void StepAircraft(float Dt);
	/** Suspension springs and tyre forces for every wheel. DriveForceN is the total pulling force spread over the driven wheels. */
	void StepWheels(float Dt, float DriveForceN, float EffBrake, float SteerDeg, float IdleBrakeN, float HandbrakeN, float LatGripScale, const float* TrackTargetMS = nullptr);
	void UpdateVisuals(float Dt);
	void UpdateEffects(float Dt);   // dust, rotor wash, smoke and fire (on every machine that draws the vehicle)
	/** Somebody got in or out: the door by their seat swings open, waits, and shuts. */
	void UpdateDoors(float Dt);
	void UpdateEngine(float Dt, float DriveWheelSpeedMS);
	void UpdateCameras(float Dt);
	/** Authority, once a tick: watches for crashes, and for crew who can no longer sit up (dead, out cold). */
	void StepCrew(float Dt);
	TArray<TWeakObjectPtr<UPrimitiveComponent>> WeaponSolid;
	bool bWeaponSolidFound = false;
	float WeaponSolidLeft = 0.f;
	bool bAwaitingGround = false;          // spawned where the terrain has no collision yet: held still until it has
	bool bWasInWater = false;
	bool bCustomHeliMesh = false;
	void BuildInterior();
	void BuildBlackHawkMesh();
	TArray<FVector> VelHistory;            // the chassis velocity at each of the last few ticks, newest last
	float CrashCooldown = 0.f;
	float UpsideDownSeconds = 0.f;
	float LastCrashDeltaVMS = 0.f;

	const ContactVehicles::FSpec* Spec = nullptr;
	ContactVehicles::FGeometry Geo;
	bool bSpecApplied = false;
	TArray<FWheel> Wheels;
	FContactModelInstance Model;
	TArray<FVector> WheelBaseRel;          // each model wheel pivot's rest location relative to its parent
	TArray<FName> SteerPivotOf;            // the model's steering pivot above each wheel (NAME_None: the wheel itself turns)
	FContactVehicleInput Input;
	float SteerAngleDeg = 0.f;
	float EngineRpm = 800.f;
	int32 Gear = 1;
	float TimeSinceInputSent = 0.f;
	UPROPERTY(Replicated) float RotorSpeed = 0.f;
	UPROPERTY(Replicated) float Collective = 0.f;
	UPROPERTY(Replicated) bool bEngineRequested = false;
	UPROPERTY(Replicated) float AirframeHealth = 1.f;
	UPROPERTY(Replicated) float RotorHealth = 1.f;
	UPROPERTY(Replicated) float PartHealth[5] = { 1.f, 1.f, 1.f, 1.f, 1.f };   // by EContactVehiclePart ([0] unused: the hull is AirframeHealth)
	UPROPERTY(Replicated) int32 GunRounds = 0;
	double GunReadyAt = 0.0;
	float PartSmokeAccum = 0.f;
	float ThrustOverWeightNow = 0.f;
	// the helicopter's rotor, from the model: hub and tail rotor in the chassis frame, radii in cm
	FVector HeliHubLocal = FVector::ZeroVector;
	float HeliRotorRadiusCm = 0.f;
	float WheelDustAccum = 0.f, HeliSmokeAccum = 0.f;
	float RotorAzimuthDeg = 0.f;           // authority: where the blades are, for strike tests
	float RotorStrikeCooldown = 0.f;
	float HeliImpactCooldown = 0.f;
	float HeliLookYaw = 0.f, HeliLookPitch = 0.f;
	TArray<FVector> HeliVelHistory;
	bool bWreckAnnounced = false;
	FTransform SpawnXform = FTransform::Identity;
	FTimerHandle HeliRespawnTimer;
	static constexpr float HeliRespawnDelaySeconds = 60.f;
	void StepHeliStrikes(float Dt, float Nr);
	void StepHeliDamage(float Dt);
	float RotorAngleDeg = 0.f;
	float PropAngleDeg = 0.f;
	float ThrottleSetting = 0.f;
	float TurretYawDeg = 0.f, GunPitchDeg = 0.f;
	float PrevYawDeg = 0.f;
	bool bYawInit = false;
	bool bSeatWasOccupied[8] = { false, false, false, false, false, false, false, false };
	float DoorSecondsLeft[4] = { 0.f, 0.f, 0.f, 0.f };   // [left front, right front, left rear, right rear]: time until each door has shut again
	bool bDoorsSynced = false;
	bool bForceDoorsOpen = false;                        // development: -ContactOpenDoors holds them open for a screenshot
public:
	/** How far the door in this slot (0 left front, 1 right front, 2 left rear, 3 right rear) is open, 0..1 (0 when the vehicle has no such door). */
	float GetDoorOpen(int32 Slot) const;
	/** The door pivot names, in order of preference, for a slot. */
	static TArray<FName> DoorNames(int32 Slot);
	static constexpr float DoorOpenSeconds = 2.4f;
	static constexpr float DoorMaxDeg = 62.f;
private:
	UPROPERTY() TObjectPtr<UAudioComponent> EngineSound;
};
