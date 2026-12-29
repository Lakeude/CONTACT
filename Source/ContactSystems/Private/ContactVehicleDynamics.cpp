// CONTACT - ContactSystems: vehicle dynamics for every kind (wheeled, tracked, helicopter, aircraft). Forces are in N and torques in
// rad/s^2 (the physics engine takes kg*cm/s^2, hence the factors of 100).

#include "ContactVehicle.h"
#include "ContactVehicleSpec.h"
#include "ContactFlight.h"
#include "ContactDestruction.h"
#include "ContactLog.h"
#include "ContactSurface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

using namespace ContactVehicles;

namespace
{
	constexpr float GravityMs2 = 9.81f;
}

void AContactVehicle::StepPhysics(float Dt)
{
	if (!Chassis->IsSimulatingPhysics() || !Spec) { return; }
	switch (Spec->Kind)
	{
	case EKind::Wheeled: StepWheeled(Dt); break;
	case EKind::Tracked: StepTracked(Dt); break;
	case EKind::Helicopter: StepHelicopter(Dt); break;
	case EKind::Aircraft: StepAircraft(Dt); break;
	}
}

// -------------------------------------------------------------------------------------------------------------------- engine
void AContactVehicle::UpdateEngine(float Dt, float DriveWheelSpeedMS)
{
	const float WheelRpm = DriveWheelSpeedMS / (WheelRadiusCm * 0.01f) * 60.f / (2.f * PI);
	const bool bReverse = Input.Throttle < -0.01f && GetForwardSpeedMS() < 1.5f;
	const float Ratio = bReverse ? ReverseRatio : GearRatios[FMath::Clamp(Gear - 1, 0, GearRatios.Num() - 1)];
	const float Target = FMath::Max(IdleRpm, WheelRpm * Ratio * FinalDrive);
	const float Free = IdleRpm + FMath::Abs(Input.Throttle) * 900.f;
	EngineRpm = FMath::FInterpTo(EngineRpm, FMath::Clamp(FMath::Max(Target, Free), IdleRpm, RedlineRpm), Dt, 12.f);
	// Automatic shifting.
	if (!bReverse)
	{
		if (EngineRpm > RedlineRpm * 0.60f && Gear < GearRatios.Num()) { ++Gear; }
		else if (EngineRpm < RedlineRpm * 0.40f && Gear > 1 && DriveWheelSpeedMS > 2.f) { --Gear; }
		if (DriveWheelSpeedMS < 1.5f) { Gear = 1; }
	}
}

// -------------------------------------------------------------------------------------------------------------------- suspension and tyres
void AContactVehicle::StepWheels(float Dt, float DriveForceN, float EffBrake, float SteerDeg, float IdleBrakeN, float HandbrakeN, float LatGripScale, const float* TrackTargetMS)
{
	UWorld* World = GetWorld();
	const FTransform T = Chassis->GetComponentTransform();
	const FVector Up = T.GetUnitAxis(EAxis::Z), Fwd0 = T.GetUnitAxis(EAxis::X), Right0 = T.GetUnitAxis(EAxis::Y);
	const float Mass = Chassis->GetMass();
	const bool bTracked = TrackTargetMS != nullptr;
	const float FwdSpeed = GetForwardSpeedMS();

	int32 DrivenGrounded = 0;
	for (const FWheel& W : Wheels) { if (W.bDriven && W.bGrounded) { ++DrivenGrounded; } }
	const float TrackTractionN = Spec->TrackTractionN > 0.f ? Spec->TrackTractionN : 0.35f * Mass * GravityMs2;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactVehicle), false, this);
	Params.bReturnPhysicalMaterial = true;
	const bool bAwake = Seats[0] != nullptr || FMath::Abs(FwdSpeed) > 0.3f;
	for (FWheel& W : Wheels)
	{
		const FVector Mount = T.TransformPosition(W.MountLocal);
		const float RayLen = SuspensionRestCm + SuspensionTravelCm + W.RadiusCm;
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, Mount, Mount - Up * RayLen, ECC_Visibility, Params) || World->LineTraceSingleByChannel(Hit, Mount, Mount - Up * RayLen, ECC_WorldStatic, Params);
		W.PrevCompressionCm = W.CompressionCm;
		if (!bHit)
		{
			W.bGrounded = false; W.CompressionCm = 0.f; W.LoadN = 0.f;
			continue;
		}
		const float SpringLen = static_cast<float>(Hit.Distance) - W.RadiusCm;
		W.CompressionCm = FMath::Clamp((SuspensionRestCm + SuspensionTravelCm) - SpringLen, 0.f, SuspensionRestCm + SuspensionTravelCm);
		W.bGrounded = true;
		W.ContactPoint = Hit.ImpactPoint;
		const FVector PointVel = Chassis->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint) * 0.01; // m/s
		const float CompressVel = static_cast<float>((W.CompressionCm - W.PrevCompressionCm) * 0.01 / FMath::Max(Dt, 1e-4f));
		// Spring + damper along the suspension axis, never pulling the wheel down.
		const float Compress = W.CompressionCm * 0.01f; // m, measured from the extended position
		float Fs = W.SpringN * Compress + W.DamperN * CompressVel;
		Fs = FMath::Max(Fs, 0.f);
		W.LoadN = Fs;
		Chassis->AddForceAtLocation(Up * Fs * 100.f, Hit.ImpactPoint);   // N -> kg*cm/s^2

		// Tyre axes (steered wheels).
		const FQuat Steer(Up, FMath::DegreesToRadians(W.bFront ? SteerDeg : 0.f));
		const FVector F = (Steer * Fwd0).GetSafeNormal();
		const FVector R = (Steer * Right0).GetSafeNormal();
		const FVector Vc = PointVel - Up * FVector::DotProduct(PointVel, Up);
		const float VLong = static_cast<float>(FVector::DotProduct(Vc, F));
		const float VLat = static_cast<float>(FVector::DotProduct(Vc, R));
		// What it is standing on, looked up ten times a second: mud holds a wheel back and gives it little to push against.
		if (bAwake && (W.GroundCheckIn -= Dt) <= 0.f)
		{
			W.GroundCheckIn = 0.1f;
			const UPhysicalMaterial* PM = Hit.PhysMaterial.Get();
			const EContactSurface Under = PM ? ContactSurface::FromPhysicalSurface(PM->SurfaceType) : EContactSurface::Default;
			W.bMud = ContactSurface::Refine(Hit.GetActor(), Hit.ImpactPoint, Hit.ImpactNormal, Under) == EContactSurface::Mud;
		}
		const float Running = Spec->Kind == EKind::Aircraft ? 1.f : GetPartHealth(W.MountLocal.Y < 0.0 ? EContactVehiclePart::LeftRunning : EContactVehiclePart::RightRunning);
		const float Mu = TyreFriction * (HandbrakeN > 0.f && !W.bFront ? 0.55f : 1.f) * (W.bMud && !bTracked ? 0.55f : 1.f) * FMath::Lerp(0.5f, 1.f, Running);
		const float MaxGrip = Mu * Fs;

		// Lateral: remove sideways velocity within a frame, limited by grip (this is what makes it slide when pushed too hard).
		// A saturating slip curve: soft near zero slip (no jitter at rest), full grip beyond a few degrees of slip angle.
		const float SlipScale = 0.25f + 0.10f * FMath::Abs(VLong);
		float FLat = -MaxGrip * LatGripScale * FMath::Tanh(VLat / SlipScale);
		float FLong = 0.f;
		if (bTracked)
		{
			// Each track holds the speed it is told to: pulling or braking as hard as its traction allows.
			const float Target = TrackTargetMS[W.Side < 0 ? 0 : 1];
			const float Per = TrackTractionN / FMath::Max(1, Wheels.Num());
			const float Kp = Mass / FMath::Max(1, Wheels.Num()) * 6.f;
			FLong = FMath::Clamp((Target - VLong) * Kp, -Per * (EffBrake > 0.1f ? 2.f : 1.f), Per * (W.bMud ? 0.7f : 1.f));
			if (W.bMud) { FLong -= FMath::Clamp(VLong * 8.f, -1.f, 1.f) * 0.04f * Fs + VLong * 0.012f * Fs; }
		}
		else
		{
			// Longitudinal: drive + brake + rolling resistance.
			if (W.bDriven && DrivenGrounded > 0) { FLong += DriveForceN / DrivenGrounded; }
			const float BrakeN = (EffBrake * MaxBrakeForcePerWheelN) + (!W.bFront ? HandbrakeN : 0.f) + IdleBrakeN;
			if (FMath::Abs(VLong) > 0.05f) { FLong -= FMath::Sign(VLong) * BrakeN; }
			else { FLong -= VLong * (Mass * 0.25f) / FMath::Max(Dt, 1e-3f) * FMath::Min(1.f, BrakeN / 1000.f); }
			FLong -= FMath::Clamp(VLong * 8.f, -1.f, 1.f) * (0.015f + (W.bMud ? 0.09f : 0.f) + 0.12f * (1.f - Running)) * Fs + VLong * (6.f + (W.bMud ? 0.012f * Fs : 0.f)); // rolling resistance
		}
		// Combined slip: the grip circle.
		const float Mag = FMath::Sqrt(FLat * FLat + FLong * FLong);
		if (Mag > MaxGrip && Mag > 1.f) { const float K = MaxGrip / Mag; FLat *= K; FLong *= K; }
		Chassis->AddForceAtLocation((F * FLong + R * FLat) * 100.f, Hit.ImpactPoint + Up * 12.f); // applied slightly above the road to limit pitch/roll fighting
		W.SpinRad += VLong / (W.RadiusCm * 0.01f) * Dt;
	}
	(void)FwdSpeed;
}

// -------------------------------------------------------------------------------------------------------------------- wheeled
void AContactVehicle::StepWheeled(float Dt)
{
	// Steering with speed sensitivity and a limited turn rate of the wheel itself.
	const float Speed = GetSpeedMS();
	const float TargetSteer = Input.Steer * MaxSteerDeg / (1.f + FMath::Square(Speed / 12.f));
	SteerAngleDeg = FMath::FInterpConstantTo(SteerAngleDeg, TargetSteer, Dt, 140.f);

	// Engine and gearbox (a governor above GovernorMS).
	const float FwdSpeed = GetForwardSpeedMS();
	const bool bReverse = Input.Throttle < -0.01f && FwdSpeed < 1.5f;
	const float Ratio = bReverse ? ReverseRatio : GearRatios[FMath::Clamp(Gear - 1, 0, GearRatios.Num() - 1)];
	float DriveSpeedMS = 0.f; int32 Driven = 0;
	for (const FWheel& W : Wheels) { if (W.bDriven && W.bGrounded) { DriveSpeedMS += FMath::Abs(FwdSpeed); ++Driven; } }
	if (Driven) { DriveSpeedMS /= Driven; } else { DriveSpeedMS = FMath::Abs(FwdSpeed); }
	UpdateEngine(Dt, DriveSpeedMS);
	const float RpmFrac = FMath::Clamp((EngineRpm - IdleRpm) / (RedlineRpm - IdleRpm), 0.f, 1.f);
	// Torque curve: peak at ~55 % of the range, falling off to both ends.
	const float TorqueNm = EngineTorqueMaxNm * FMath::Clamp(1.f - 1.7f * FMath::Square(RpmFrac - 0.55f), 0.25f, 1.f);
	const float Governor = FMath::Clamp((GovernorMS - FMath::Abs(FwdSpeed)) / 2.f, 0.f, 1.f);
	const float Throttle = FMath::Abs(Input.Throttle) * Governor;
	const float WheelTorque = TorqueNm * Ratio * FinalDrive * 0.88f * Throttle;
	const float DriveForceTotalN = WheelTorque / (WheelRadiusCm * 0.01f) * (bReverse ? -1.f : (Input.Throttle < 0.f ? 0.f : 1.f)) * GetEnginePower();

	const float EffBrake = FMath::Max(Input.Brake, (Input.Throttle < -0.01f && FwdSpeed > 1.5f) ? -Input.Throttle : 0.f);
	const float IdleBrakeN = (Input.Throttle > -0.01f && Input.Throttle < 0.01f && EffBrake < 0.01f) ? 400.f : 0.f;
	StepWheels(Dt, DriveForceTotalN, EffBrake, SteerAngleDeg, IdleBrakeN, Input.bHandbrake ? 8000.f : 0.f, 1.f);

	// Aerodynamic drag.
	const FVector V = Chassis->GetPhysicsLinearVelocity() * 0.01;
	const float Sp = static_cast<float>(V.Size());
	if (Sp > 0.5f) { Chassis->AddForce(-V.GetSafeNormal() * (0.5f * 1.2f * DragCdA * Sp * Sp) * 100.f); }
}

// -------------------------------------------------------------------------------------------------------------------- tracked
void AContactVehicle::StepTracked(float Dt)
{
	const bool bDriven = Seats[0] != nullptr;
	const float Speed = GetSpeedMS();
	// Forward speed and turn rate asked for. The turn rate fades with speed (a tank pivots on the spot, it does not drift at 60 km/h).
	const float Forward = (Input.Throttle >= 0.f ? Input.Throttle : Input.Throttle * 0.6f) * Spec->TrackSpeedMS;
	const float TurnRate = FMath::DegreesToRadians(Spec->YawRateDegS) * Input.Steer / (1.f + FMath::Square(Speed / 10.f));
	float HalfGaugeM = 0.f;
	for (const FWheel& W : Wheels) { HalfGaugeM += FMath::Abs(W.MountLocal.Y); }
	HalfGaugeM = Wheels.Num() ? HalfGaugeM / Wheels.Num() * 0.01f : 1.4f;
	float Targets[2] = { Forward + TurnRate * HalfGaugeM, Forward - TurnRate * HalfGaugeM };   // [0] left track, [1] right track
	const float Over = FMath::Max3(1.f, FMath::Abs(Targets[0]) / (Spec->TrackSpeedMS * 1.05f), FMath::Abs(Targets[1]) / (Spec->TrackSpeedMS * 1.05f));
	Targets[0] /= Over; Targets[1] /= Over;
	for (int32 i = 0; i < 2; ++i)
	{
		const float Track = GetPartHealth(i == 0 ? EContactVehiclePart::LeftRunning : EContactVehiclePart::RightRunning);
		Targets[i] *= GetEnginePower() * (Track <= 0.f ? 0.f : FMath::Lerp(0.4f, 1.f, Track));   // a thrown track drags, and the vehicle slews round it
	}
	const bool bBrake = Input.Brake > 0.1f || !bDriven;
	if (bBrake) { Targets[0] = Targets[1] = 0.f; }
	// Pivoting needs the tracks to skid sideways: grip across the tracks falls as the sticks go over.
	const float Lat = FMath::Lerp(0.6f, 0.2f, FMath::Clamp(FMath::Abs(Input.Steer) * 1.5f, 0.f, 1.f));
	StepWheels(Dt, 0.f, bBrake ? 1.f : 0.f, 0.f, 0.f, 0.f, Lat, Targets);

	const float Load = FMath::Clamp((FMath::Abs(Targets[0]) + FMath::Abs(Targets[1])) * 0.5f / Spec->TrackSpeedMS + FMath::Abs(Input.Throttle) * 0.2f, 0.f, 1.f);
	EngineRpm = FMath::FInterpTo(EngineRpm, FMath::Lerp(IdleRpm, RedlineRpm, Load * 0.8f + (bDriven ? 0.05f : 0.f)), Dt, 3.f);
	SteerAngleDeg = 0.f;

	const FVector V = Chassis->GetPhysicsLinearVelocity() * 0.01;
	const float Sp = static_cast<float>(V.Size());
	if (Sp > 0.5f) { Chassis->AddForce(-V.GetSafeNormal() * (0.5f * 1.2f * DragCdA * Sp * Sp) * 100.f); }
}

// -------------------------------------------------------------------------------------------------------------------- helicopter
//
// A rigid body. The rotor makes a thrust force along the airframe's up axis; its size is set by the COLLECTIVE lever (which stays where the pilot
// puts it) and by the rotor speed (which only the engine and the starter change, over seconds). The CYCLIC (pitch and roll) and PEDALS (yaw)
// command body rates that the aircraft keeps up on its own, so it holds whatever attitude it is left in (nothing levels it). Because the thrust
// is along the airframe, tilting the aircraft pushes it sideways and shrinks the part that holds it up: the pilot adds collective. Drag is small, so
// it does not stop by itself: to stop, pitch the nose up. Values come from Config/ContactFlight.ini (ContactFlight.h).
void AContactVehicle::StepHelicopter(float Dt)
{
	const ContactFlight::FHeliTuning& H = ContactFlight::Heli(Spec->Slug);
	const bool bWrecked = IsWrecked();
	if (bWrecked) { bEngineRequested = false; }
	RotorSpeed = ContactFlight::StepRotorSpeed(H, RotorSpeed, bEngineRequested && !bWrecked, Dt);
	if (RotorHealth <= 0.f) { RotorSpeed = FMath::Max(0.f, RotorSpeed - Dt * 0.12f); }   // blades gone: what is left of the rotor runs down fast
	const float Nr = RotorSpeed;

	// The collective lever: it moves only while the pilot asks it to, and stays where it was left.
	if (Seats[0])
	{
		if (Input.CollectiveSet >= 0.f) { Collective = FMath::FInterpConstantTo(Collective, Input.CollectiveSet, Dt, 1.5f); }
		else { Collective = FMath::Clamp(Collective + Input.CollectiveRate * Dt, 0.f, 1.f); }
	}
	EngineRpm = FMath::Lerp(IdleRpm, RedlineRpm, Nr * (0.8f + 0.2f * Collective));

	const FTransform T = Chassis->GetComponentTransform();
	const FVector Up = T.GetUnitAxis(EAxis::Z), Fwd = T.GetUnitAxis(EAxis::X), Right = T.GetUnitAxis(EAxis::Y);
	const float Mass = Chassis->GetMass();
	const FVector Vel = Chassis->GetPhysicsLinearVelocity() * 0.01;   // m/s
	const FVector W = Chassis->GetPhysicsAngularVelocityInRadians();
	const float AglM = GetAltitudeAglCm() * 0.01f;
	const float HorizSpeed = static_cast<float>(FVector(Vel.X, Vel.Y, 0.0).Size());
	const float RotorRadiusM = FMath::Max(H.RotorRadiusCm, 100.f) * 0.01f;

	// ---- thrust: collective x rotor speed squared, along the airframe's up axis, with a lag ----
	const float Wanted = FMath::Min(ContactFlight::ThrustOverWeight(H, Collective, Nr)
		* ContactFlight::ThrustEnvironmentFactor(H, static_cast<float>(Vel.Z), AglM, HorizSpeed, RotorRadiusM)
		* ContactFlight::RotorHealthFactor(RotorHealth), 2.8f);
	ThrustOverWeightNow = FMath::FInterpTo(ThrustOverWeightNow, Wanted, Dt, 1.f / FMath::Max(H.ThrustLagS, 0.02f));
	Chassis->AddForce(Up * (ThrustOverWeightNow * Mass * GravityMs2) * 100.f);

	// ---- cyclic and pedals: body-rate commands, authority grows with rotor speed squared (none without the rotor) ----
	float Authority = Nr >= H.ControlMinRotorFraction ? Nr * Nr : 0.f;
	Authority *= FMath::Sqrt(ContactFlight::RotorHealthFactor(RotorHealth));
	// On its skids with less than its weight in the rotor, tilting commands mostly fight the ground: they are weak there.
	const float OnGround = (AglM < 1.2f && ThrustOverWeightNow < 1.f) ? FMath::Lerp(0.2f, 1.f, FMath::Clamp((AglM - 0.2f) / 1.0f, 0.f, 1.f)) : 1.f;
	const float PitchDownRate = static_cast<float>(FVector::DotProduct(W, Right));    // nose down positive
	const float RollRightRate = static_cast<float>(FVector::DotProduct(W, -Fwd));     // right wing down positive
	const float YawRightRate = static_cast<float>(FVector::DotProduct(W, Up));        // nose right positive
	const float Sideslip = static_cast<float>(FVector::DotProduct(Vel, Right));
	const float Weathercock = FMath::DegreesToRadians(H.WeathercockDegSPerMS) * Sideslip * FMath::Clamp(HorizSpeed / 8.f, 0.f, 1.f);
	const float PitchWanted = Input.CyclicPitch * FMath::DegreesToRadians(H.PitchRateMaxDegS);
	const float RollWanted = Input.CyclicRoll * FMath::DegreesToRadians(H.RollRateMaxDegS);
	const float YawWanted = Input.Pedal * FMath::DegreesToRadians(H.YawRateMaxDegS) + Weathercock;
	// The rotor's torque on the airframe: more power, more yaw; the pedals hold it off.
	const float TorqueYaw = FMath::DegreesToRadians(H.RotorTorqueDegS2) * (Collective - H.HoverCollective) * (Collective > H.HoverCollective ? 1.f : 0.4f) * Nr * Nr;
	const FVector Accel = Right * (H.AttitudeResponsePerS * (PitchWanted - PitchDownRate) * Authority * OnGround)
		+ (-Fwd) * (H.AttitudeResponsePerS * (RollWanted - RollRightRate) * Authority * OnGround)
		+ Up * (H.YawResponsePerS * (YawWanted - YawRightRate) * Authority + TorqueYaw);
	Chassis->AddTorqueInRadians(Accel, NAME_None, true);

	// ---- drag: the fuselage's, small. Nothing here brakes the aircraft for the pilot. ----
	const FVector FwdH = FVector(Fwd.X, Fwd.Y, 0.0).GetSafeNormal();
	const FVector RightH = FVector(Right.X, Right.Y, 0.0).GetSafeNormal();
	const float VLong = static_cast<float>(FVector::DotProduct(Vel, FwdH)), VSide = static_cast<float>(FVector::DotProduct(Vel, RightH)), VVert = static_cast<float>(Vel.Z);
	auto Drag = [&H](float V, float Factor) { return -(H.DragLinearPerS * V + H.DragQuadPerM * V * FMath::Abs(V)) * Factor; };
	const FVector DragAccel = FwdH * Drag(VLong, 1.f) + RightH * Drag(VSide, H.SideDragFactor) + FVector::UpVector * Drag(VVert, H.VerticalDragFactor);
	Chassis->AddForce(DragAccel * Mass * 100.f);

	StepHeliStrikes(Dt, Nr);
	StepHeliDamage(Dt);
}

// Blades against the world: each blade's tip sweeps a short chord every step; anything solid on that chord is a strike.
void AContactVehicle::StepHeliStrikes(float Dt, float Nr)
{
	RotorStrikeCooldown = FMath::Max(0.f, RotorStrikeCooldown - Dt);
	if (Nr < 0.12f || RotorHealth <= 0.f || !GetWorld()) { return; }
	const ContactFlight::FHeliTuning& H = ContactFlight::Heli(Spec->Slug);
	const FTransform T = Chassis->GetComponentTransform();
	const FVector Hub = T.TransformPosition(HeliHubLocal);
	const FVector AxisX = T.GetUnitAxis(EAxis::X), AxisY = T.GetUnitAxis(EAxis::Y);
	const float Radius = FMath::Max(H.RotorRadiusCm, 100.f);
	const float Omega = 2200.f * Nr;   // deg/s; the picture spins at the same rate
	const float A0 = RotorAzimuthDeg, A1 = A0 + Omega * Dt;
	RotorAzimuthDeg = FMath::Fmod(A1, 360.f);

	FCollisionQueryParams Q(SCENE_QUERY_STAT(HeliRotor), false, this);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic); Objects.AddObjectTypesToQuery(ECC_WorldDynamic); Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_Destructible); Objects.AddObjectTypesToQuery(ECC_Vehicle);
	const int32 Blades = FMath::Clamp(H.RotorBlades, 2, 8);
	const FVector UpAxis = T.GetUnitAxis(EAxis::Z);
	// Each blade sweeps a thin sector every step. It is tested in pieces of at most 12 degrees, each a flat box laid along the blade's middle
	// azimuth and reaching from a quarter of the radius to the tip: nothing thin can slip between the pieces, and nothing at any radius is missed.
	const int32 Pieces = FMath::Clamp(FMath::CeilToInt((A1 - A0) / 12.f), 1, 6);
	for (int32 b = 0; b < Blades; ++b)
	{
		const float Off = 360.f * b / Blades;
		for (int32 p = 0; p < Pieces; ++p)
		{
			const float Mid = A0 + (A1 - A0) * (p + 0.5f) / Pieces + Off;
			const float R = FMath::DegreesToRadians(Mid);
			const FVector Radial = (AxisX * FMath::Cos(R) + AxisY * FMath::Sin(R)).GetSafeNormal();
			const float HalfArc = FMath::Sin(FMath::DegreesToRadians(0.5f * (A1 - A0) / Pieces)) * Radius + 6.f;   // the sector's half width at the tip, and the blade's own
			const FVector Centre = Hub + Radial * (Radius * 0.625f);
			if (!GetWorld()->OverlapAnyTestByObjectType(Centre, FRotationMatrix::MakeFromXZ(Radial, UpAxis).ToQuat(), Objects, FCollisionShape::MakeBox(FVector(Radius * 0.375f, HalfArc, 8.f)), Q)) { continue; }
			if (RotorStrikeCooldown > 0.f) { return; }
			const FVector Where = Hub + Radial * Radius * 0.9f;
			const float Severity = FMath::Clamp(Nr * Nr, 0.f, 1.f);
			RotorHealth = FMath::Clamp(RotorHealth - H.RotorStrikeDamage * Severity, 0.f, 1.f);
			RotorSpeed *= 1.f - 0.2f * Severity;
			RotorStrikeCooldown = 0.12f;
			const FVector Jolt = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)) * (0.9f * Severity);
			Chassis->AddAngularImpulseInRadians(Jolt, NAME_None, true);
			MulticastHeliEvent(1, Where, Severity);
			if (RotorHealth <= 0.f) { bEngineRequested = false; MulticastHeliEvent(2, Where, 1.f); }
			return;
		}
	}
}

// Landing and crashing: a sudden change of speed within a tenth of a second hurts the airframe (the crew's own injuries are StepCrew's).
void AContactVehicle::StepHeliDamage(float Dt)
{
	const ContactFlight::FHeliTuning& H = ContactFlight::Heli(Spec->Slug);
	const FVector V = Chassis->GetPhysicsLinearVelocity();
	HeliVelHistory.Add(V);
	while (HeliVelHistory.Num() > 7) { HeliVelHistory.RemoveAt(0); }
	HeliImpactCooldown = FMath::Max(0.f, HeliImpactCooldown - Dt);
	if (HeliImpactCooldown <= 0.f && HeliVelHistory.Num() > 1)
	{
		float Biggest = 0.f;
		// The speed that was lost, not the change of velocity: a skid that bounces must not count its own rebound as a second impact.
		for (const FVector& Old : HeliVelHistory) { Biggest = FMath::Max(Biggest, static_cast<float>((Old.Size() - V.Size()) * 0.01)); }
		const float Damage = ContactFlight::ImpactDamage(H, Biggest);
		if (Damage > 0.f)
		{
			AirframeHealth = FMath::Clamp(AirframeHealth - Damage, 0.f, 1.f);
			RotorHealth = FMath::Clamp(RotorHealth - 0.35f * Damage, 0.f, 1.f);
			HeliImpactCooldown = 0.6f;
			HeliVelHistory.Reset();
			UE_LOG(LogContact, Display, TEXT("HELI %s: impact %.1f m/s -> airframe %.2f rotor %.2f"), *GetNameSafe(this), Biggest, AirframeHealth, RotorHealth);
			MulticastHeliEvent(0, GetActorLocation(), FMath::Clamp(Biggest / H.CrashLandingMS, 0.f, 1.f));
		}
	}
	if (IsWrecked() && !bWreckAnnounced)
	{
		bWreckAnnounced = true;
		bEngineRequested = false;
		const FVector Where = GetActorLocation();
		MulticastHeliEvent(2, Where, 1.f);
		ContactExplosion::Detonate(GetWorld(), Where, 8.5e6f, this);   // ~2 kg TNT: wounds anyone nearby
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(HeliRespawnTimer, this, &AContactVehicle::RespawnHelicopter, HeliRespawnDelaySeconds, false);
		}
	}
}

// -------------------------------------------------------------------------------------------------------------------- aircraft
void AContactVehicle::StepAircraft(float Dt)
{
	const bool bPilot = Seats[0] != nullptr;
	ThrottleSetting = bPilot ? FMath::Clamp(ThrottleSetting + Input.Lift * 0.5f * Dt, 0.f, 1.f) : FMath::FInterpConstantTo(ThrottleSetting, 0.f, Dt, 0.2f);
	EngineRpm = FMath::FInterpTo(EngineRpm, FMath::Lerp(IdleRpm, RedlineRpm, ThrottleSetting), Dt, 2.f);

	const FTransform T = Chassis->GetComponentTransform();
	const FVector Up = T.GetUnitAxis(EAxis::Z), Fwd = T.GetUnitAxis(EAxis::X), Right = T.GetUnitAxis(EAxis::Y);
	const FVector Vel = Chassis->GetPhysicsLinearVelocity() * 0.01;   // m/s
	const FVector W = Chassis->GetPhysicsAngularVelocityInRadians();
	const float V = static_cast<float>(Vel.Size());
	const float Vx = static_cast<float>(FVector::DotProduct(Vel, Fwd)), Vy = static_cast<float>(FVector::DotProduct(Vel, Right)), Vz = static_cast<float>(FVector::DotProduct(Vel, Up));
	// Angle of attack and sideslip, faded out at walking pace where they only measure noise.
	const float Fade = FMath::Clamp((V - 6.f) / 14.f, 0.f, 1.f);
	const float Alpha = FMath::Atan2(-Vz, FMath::Max(Vx, 6.f)) * Fade;
	const float Beta = FMath::Atan2(Vy, FMath::Max(Vx, 6.f)) * Fade;
	const float Q = 0.5f * 1.225f * V * V;
	const float S = Spec->WingAreaM2;
	const float Stall = FMath::DegreesToRadians(Spec->StallDeg);

	// The wing is set at an incidence to the fuselage (Cl0 / ClAlpha): the aircraft sits on its three wheels with the wing already loaded.
	const float AlphaWing = Alpha + Spec->Cl0 / Spec->ClAlpha;
	float CL = Spec->ClAlpha * FMath::Clamp(AlphaWing, -Stall, Stall);
	if (AlphaWing > Stall) { CL = FMath::Max(0.45f, CL - 3.5f * (AlphaWing - Stall)); }
	else if (AlphaWing < -Stall) { CL = FMath::Min(-0.3f, CL + 3.5f * (-Stall - AlphaWing)); }
	const float CD = 0.035f + 0.055f * CL * CL + 0.5f * FMath::Square(FMath::Sin(Beta));

	if (V > 0.5f)
	{
		const FVector Vdir = Vel / V;
		const FVector LiftDir = FVector::CrossProduct(Vdir, Right).GetSafeNormal();
		FVector Force = LiftDir * (Q * S * CL) - Vdir * (Q * S * CD) - Right * (Q * S * 1.2f * Beta);
		Chassis->AddForce(Force * 100.f);
	}
	// Propeller: strong at standstill, fading to nothing at PropFadeMS.
	const float PropFactor = FMath::Clamp(1.f - V / Spec->PropFadeMS, 0.12f, 1.f);
	Chassis->AddForce(Fwd * (Spec->ThrustN * ThrottleSetting * PropFactor) * 100.f);

	// Control surfaces work with the dynamic pressure; stability brings the nose into the airflow.
	const float F = FMath::Clamp(V * V / (45.f * 45.f), 0.04f, 1.6f);
	const float Sf = FMath::Sqrt(F);
	const float Pull = -Input.Throttle;                                        // S pulls the nose up
	const float PitchRate = static_cast<float>(FVector::DotProduct(W, -Right));    // nose up positive
	const float RollRate = static_cast<float>(FVector::DotProduct(W, -Fwd));       // right wing down positive
	const float YawRate = static_cast<float>(FVector::DotProduct(W, Up));
	const float Bank = FMath::Asin(FMath::Clamp(static_cast<float>(-Right.Z), -1.f, 1.f));   // right wing down positive
	const float AccPitch = 1.6f * Pull * F - 4.0f * (Alpha + 0.04f) * F - 2.2f * PitchRate * Sf;
	const float AccRoll = 3.0f * Input.Steer * F - 1.6f * RollRate * Sf - 1.0f * Bank * (1.f - FMath::Abs(Input.Steer)) * F;
	const float AccYaw = 0.45f * Input.Steer * F + 2.5f * Beta * F - 1.8f * YawRate * Sf;
	Chassis->AddTorqueInRadians((-Right) * AccPitch + (-Fwd) * AccRoll + Up * AccYaw, NAME_None, true);

	// Landing gear: the same springs and tyres as a car, steered by the tail wheel, braked by the wheel brakes.
	const float TargetSteer = Input.Steer * MaxSteerDeg / (1.f + FMath::Square(V / 25.f));
	SteerAngleDeg = FMath::FInterpConstantTo(SteerAngleDeg, TargetSteer, Dt, 120.f);
	StepWheels(Dt, 0.f, Input.Brake, SteerAngleDeg, 0.f, 0.f, 1.f);
}
