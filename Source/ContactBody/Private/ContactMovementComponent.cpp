// CONTACT - ContactBody

#include "ContactMovementComponent.h"
#include "ContactSurface.h"
#include "ContactCharacter.h"
#include "ContactBalance.h"
#include "ContactMath.h"
#include "ContactLog.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace
{
	constexpr float kBaseMaxStepHeight = 40.f;
}

UContactMovementComponent::UContactMovementComponent()
{
	MaxAcceleration = 380.f;
	BrakingDecelerationWalking = 600.f;
	GroundFriction = 4.5f;
	BrakingFriction = 2.f;
	bUseSeparateBrakingFriction = true;
	MaxStepHeight = kBaseMaxStepHeight;
	SetWalkableFloorAngle(50.f);
	bOrientRotationToMovement = false;
	bUseControllerDesiredRotation = false;
	// Posture is owned by the stance ladder, not the built-in crouch.
	NavAgentProps.bCanCrouch = false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Speed / acceleration
// ---------------------------------------------------------------------------------------------------------------------

void UContactMovementComponent::ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration)
{
	// Shoved off balance he stumbles on for a step instead of stopping dead. A run is still braked as usual, or he would slide.
	if (Modifiers.bStaggering && IsMovingOnGround() && Velocity.SizeSquared2D() < FMath::Square(220.f))
	{
		Friction = FContactBalance::StumbleFriction / FMath::Max(BrakingFrictionFactor, 0.1f);
		BrakingDeceleration = FContactBalance::StumbleBraking;
	}
	Super::ApplyVelocityBraking(DeltaTime, Friction, BrakingDeceleration);
}

float UContactMovementComponent::GetMaxSpeed() const
{
	if (!IsMovingOnGround())
	{
		return Super::GetMaxSpeed();
	}

	const FContactStanceProfile Prof = ContactStance::Sample(StanceLevel);
	float Base = bWantsRun ? Prof.RunSpeed : Prof.WalkSpeed;
	if (bSprintActive && Prof.SprintSpeed > 0.f)
	{
		Base = Prof.SprintSpeed;
	}

	const FContactSurfaceProfile Surf = ContactSurface::GetProfile(CurrentSurface);
	float Scale = Surf.SpeedScale * Modifiers.FatigueSpeedScale * Modifiers.MedicalSpeedScale * Modifiers.WeaponSpeedScale * Modifiers.CarrySpeedScale * Modifiers.WaterSpeedScale * (Modifiers.bStaggering ? 0.35f : 1.f) * FMath::Max(0.6f, 1.f - 0.0015f * Modifiers.LoadKg);

	// Direction: backward and sideways are slower than forward.
	if (!Acceleration.IsNearlyZero() && UpdatedComponent)
	{
		const float Dot = FVector::DotProduct(Acceleration.GetSafeNormal2D(), UpdatedComponent->GetForwardVector().GetSafeNormal2D());
		Scale *= Dot >= 0.f ? FMath::Lerp(0.85f, 1.f, Dot) : FMath::Lerp(0.85f, 0.65f, -Dot);
	}

	// Grade: climbing is slow, descending is slightly faster.
	const float Grade = GradePercent * 0.01f;
	Scale *= Grade > 0.f ? FMath::Max(0.45f, 1.f - 1.2f * Grade) : FMath::Min(1.1f, 1.f - 0.25f * Grade);

	// Changing posture is slow.
	if (IsTransitioningStance())
	{
		Scale *= 0.6f;
	}

	return FMath::Max(Base * Scale, 5.f);
}

float UContactMovementComponent::GetMaxAcceleration() const
{
	float Accel = Super::GetMaxAcceleration();
	Accel *= FMath::Lerp(1.f, 0.35f, FMath::Clamp(StanceLevel / 3.f, 0.f, 1.f));
	if (bSprintActive)
	{
		Accel *= 0.85f;
	}
	return Accel;
}

bool UContactMovementComponent::IsTransitioningStance() const
{
	const float Target = ContactStance::ToLevel(DesiredStance);
	return FMath::Abs(Target - StanceLevel) > 0.002f || FMath::Abs(StanceLevelVelocity) > 0.002f;
}

// ---------------------------------------------------------------------------------------------------------------------
// Per-move state
// ---------------------------------------------------------------------------------------------------------------------

void UContactMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
	UpdateSurface();

	// Grade along the direction of travel.
	GradePercent = 0.f;
	if (CurrentFloor.IsWalkableFloor())
	{
		const FVector N = CurrentFloor.HitResult.ImpactNormal;
		FVector Dir = Velocity.GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = Acceleration.GetSafeNormal2D();
		}
		if (!Dir.IsNearlyZero() && N.Z > KINDA_SMALL_NUMBER)
		{
			GradePercent = 100.f * (-(N.X * Dir.X + N.Y * Dir.Y) / N.Z);
		}
	}

	// Sprint is only real when it is possible: upright, grounded, moving mostly forward, with reserves.
	bool bForward = false;
	if (!Acceleration.IsNearlyZero() && UpdatedComponent)
	{
		bForward = FVector::DotProduct(Acceleration.GetSafeNormal2D(), UpdatedComponent->GetForwardVector().GetSafeNormal2D()) > 0.5f;
	}
	bSprintActive = bWantsSprint && IsMovingOnGround() && bForward && Modifiers.bSprintAllowed && Modifiers.bMedicalSprintAllowed && Modifiers.bWaterSprintAllowed && !Modifiers.bStaggering && Modifiers.CarrySpeedScale > 0.99f
		&& StanceLevel < 0.05f && DesiredStance == EContactStance::Standing;

	AdvanceStance(DeltaSeconds);
}

void UContactMovementComponent::UpdateSurface()
{
	if (!CharacterOwner || !UpdatedComponent || !GetWorld())
	{
		return;
	}
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector Loc = UpdatedComponent->GetComponentLocation();

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactSurface), false, CharacterOwner);
	Params.bReturnPhysicalMaterial = true;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Loc - FVector(0.f, 0.f, HalfHeight - 10.f), Loc - FVector(0.f, 0.f, HalfHeight + 30.f),
		UpdatedComponent->GetCollisionObjectType(), Params);

	if (bHit)
	{
		const UPhysicalMaterial* PM = Hit.PhysMaterial.Get();
		CurrentSurface = PM ? ContactSurface::FromPhysicalSurface(PM->SurfaceType) : EContactSurface::Default;
		CurrentSurface = ContactSurface::Refine(Hit.GetActor(), Hit.ImpactPoint, Hit.ImpactNormal, CurrentSurface);
	}
	else
	{
		CurrentSurface = EContactSurface::Default;
	}
}

float UContactMovementComponent::ApplyStanceLevel(float NewLevel, bool bCheckClearance)
{
	if (!CharacterOwner || !UpdatedComponent)
	{
		StanceLevel = NewLevel;
		return NewLevel;
	}
	NewLevel = FMath::Clamp(NewLevel, 0.f, ContactStance::MaxLevel);

	UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	const FContactStanceProfile Prof = ContactStance::Sample(NewLevel);
	const float OldHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	const float OldRadius = Capsule->GetUnscaledCapsuleRadius();
	const float Scale = Capsule->GetShapeScale();
	const float HalfHeightDelta = Prof.CapsuleHalfHeight - OldHalfHeight; // positive: growing

	if (FMath::IsNearlyEqual(HalfHeightDelta, 0.f, 0.001f) && FMath::IsNearlyEqual(Prof.CapsuleRadius, OldRadius, 0.001f))
	{
		StanceLevel = NewLevel;
		MaxStepHeight = kBaseMaxStepHeight * FMath::Lerp(1.f, 0.25f, NewLevel / 3.f);
		return NewLevel;
	}

	const bool bGrowing = HalfHeightDelta > 0.001f || Prof.CapsuleRadius > OldRadius + 0.001f;
	if (bCheckClearance && bGrowing && GetWorld())
	{
		const FVector TestLoc = UpdatedComponent->GetComponentLocation() + FVector(0.f, 0.f, HalfHeightDelta * Scale);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactStanceClearance), false, CharacterOwner);
		FCollisionResponseParams ResponseParams;
		InitCollisionParams(Params, ResponseParams);
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(
			FMath::Max(1.f, Prof.CapsuleRadius * Scale - 0.5f), FMath::Max(1.f, Prof.CapsuleHalfHeight * Scale - 0.25f));
		if (GetWorld()->OverlapBlockingTestByChannel(TestLoc, UpdatedComponent->GetComponentQuat(), UpdatedComponent->GetCollisionObjectType(), Shape, Params, ResponseParams))
		{
			return StanceLevel; // No room to stand up. Stay down.
		}
	}

	Capsule->SetCapsuleSize(Prof.CapsuleRadius, Prof.CapsuleHalfHeight);
	// Keep the feet planted: move the capsule centre by the half-height delta (not through MoveUpdatedComponent: no horizontal plane constraint games).
	UpdatedComponent->MoveComponent(FVector(0.f, 0.f, HalfHeightDelta * Scale), UpdatedComponent->GetComponentQuat(), false, nullptr, MOVECOMP_NoFlags, ETeleportType::TeleportPhysics);

	StanceLevel = NewLevel;
	MaxStepHeight = kBaseMaxStepHeight * FMath::Lerp(1.f, 0.25f, NewLevel / 3.f);
	return NewLevel;
}

void UContactMovementComponent::AdvanceStance(float Dt)
{
	const float Target = ContactStance::ToLevel(DesiredStance);
	const float Remaining = Target - StanceLevel;

	if (FMath::Abs(Remaining) < 1e-4f && FMath::Abs(StanceLevelVelocity) < 1e-3f)
	{
		StanceLevelVelocity = 0.f;
		return;
	}
	if (!IsMovingOnGround())
	{
		StanceLevelVelocity = 0.f; // posture does not change in the air
		return;
	}

	const bool bDown = Remaining > 0.f;
	const int32 Band = bDown
		? FMath::Clamp(FMath::FloorToInt(StanceLevel), 0, 2)
		: FMath::Clamp(FMath::CeilToInt(StanceLevel) - 1, 0, 2);
	const float Rate = bDown ? StanceDownRate[Band] : StanceUpRate[Band];
	const float Sign = bDown ? 1.f : -1.f;

	// Ease in and out: never ask for more speed than we can still brake from.
	const float BrakeSpeed = FMath::Sqrt(2.f * StanceAccel * FMath::Abs(Remaining));
	const float DesiredVel = Sign * FMath::Min(Rate, BrakeSpeed);
	const float MaxDV = StanceAccel * Dt;
	StanceLevelVelocity += FMath::Clamp(DesiredVel - StanceLevelVelocity, -MaxDV, MaxDV);

	float NewLevel = StanceLevel + StanceLevelVelocity * Dt;
	const bool bOvershoot = (Remaining > 0.f && NewLevel >= Target) || (Remaining < 0.f && NewLevel <= Target);
	if (bOvershoot || FMath::Abs(Target - NewLevel) < 0.002f)
	{
		NewLevel = Target;
		StanceLevelVelocity = 0.f;
	}

	const float Applied = ApplyStanceLevel(NewLevel, NewLevel < StanceLevel);
	if (!FMath::IsNearlyEqual(Applied, NewLevel, 1e-4f))
	{
		StanceLevelVelocity = 0.f; // blocked: no room above
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Vaulting and climbing
// ---------------------------------------------------------------------------------------------------------------------

FVector FContactMantle::PointAt(float S) const
{
	S = FMath::Clamp(S, 0.f, 1.f);
	auto Ease = [](float T) { T = FMath::Clamp(T, 0.f, 1.f); return T * T * (3.f - 2.f * T); };
	const float Share = RiseShare();
	if (S < Share)
	{
		return FMath::Lerp(Start, Rise, Ease(S / Share));
	}
	const float U = (S - Share) / FMath::Max(1.f - Share, 0.01f);
	// A vault carries its speed over the obstacle (steady, eased only at the very ends); a climb pulls up and stops.
	const float H = Kind == EContactMantleKind::Vault ? FMath::Lerp(U, Ease(U), 0.25f) : Ease(U);
	FVector P = FMath::Lerp(Rise, End, H);
	if (Kind == EContactMantleKind::Vault)
	{
		// Stay level over the obstacle; only come down once the capsule has cleared its far edge.
		const FVector Flat = End - Rise;
		const double Total = FMath::Max(FVector(Flat.X, Flat.Y, 0.0).Size(), 1.0);
		const FVector ToFar = FarEdge - Rise;
		const double ClearAt = FMath::Clamp((FVector(ToFar.X, ToFar.Y, 0.0).Size() + Radius) / Total, 0.0, 0.9);
		const float V = FMath::Clamp(static_cast<float>((H - ClearAt) / (1.0 - ClearAt)), 0.f, 1.f);
		P.Z = FMath::Lerp(Rise.Z, End.Z, Ease(V)) + 7.f * FMath::Sin(PI * U);
	}
	return P;
}

bool UContactMovementComponent::FindMantle(const FVector& FacingIn, FContactMantle& Out) const
{
	Out = FContactMantle();
	UWorld* World = GetWorld();
	if (!CharacterOwner || !UpdatedComponent || !World)
	{
		return false;
	}
	const UCapsuleComponent* Cap = CharacterOwner->GetCapsuleComponent();
	const float R = Cap->GetScaledCapsuleRadius();
	const float HH = Cap->GetScaledCapsuleHalfHeight();
	const FVector Loc = UpdatedComponent->GetComponentLocation();
	const float FeetZ = Loc.Z - HH;

	FVector Dir = FacingIn;
	Dir.Z = 0.f;
	if (!Dir.Normalize())
	{
		Dir = UpdatedComponent->GetForwardVector();
		Dir.Z = 0.f;
		if (!Dir.Normalize())
		{
			return false;
		}
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactMantle), false, CharacterOwner);
	FCollisionResponseParams ResponseParams;
	InitCollisionParams(Params, ResponseParams);
	const ECollisionChannel Chan = UpdatedComponent->GetCollisionObjectType();

	// ---- the face of the obstacle: a few lines at chest height, the nearest steep face counts ----
	const float Reach = R + 70.f;
	FHitResult Wall;
	bool bWall = false;
	for (const float H : { MinMantleHeight - 2.f, 85.f, 125.f })
	{
		FHitResult Hit;
		const FVector A(Loc.X, Loc.Y, FeetZ + H);
		if (World->LineTraceSingleByChannel(Hit, A, A + Dir * Reach, Chan, Params) && !Hit.bStartPenetrating && FMath::Abs(Hit.ImpactNormal.Z) < 0.35f)
		{
			if (!bWall || Hit.Distance < Wall.Distance)
			{
				Wall = Hit;
				bWall = true;
			}
		}
	}
	if (!bWall)
	{
		return false;
	}
	FVector Inward = -FVector(Wall.ImpactNormal.X, Wall.ImpactNormal.Y, 0.0);
	if (!Inward.Normalize() || FVector::DotProduct(Inward, Dir) < 0.6)
	{
		return false; // not facing it
	}

	// ---- the top of it ----
	const FVector Probe = Wall.ImpactPoint + Inward * 3.0;
	FHitResult Top;
	if (!World->LineTraceSingleByChannel(Top, FVector(Probe.X, Probe.Y, FeetZ + MaxClimbHeight + 25.f), FVector(Probe.X, Probe.Y, FeetZ + MinMantleHeight - 12.f), Chan, Params)
		|| Top.bStartPenetrating || Top.ImpactNormal.Z < 0.7f)
	{
		return false;
	}
	const float TopZ = static_cast<float>(Top.ImpactPoint.Z);
	const float Height = TopZ - FeetZ;
	if (Height < MinMantleHeight || Height > MaxClimbHeight)
	{
		return false;
	}

	const FVector WallXY(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, 0.0);
	const FVector LocXY(Loc.X, Loc.Y, 0.0);
	const float Gap = FMath::Max(0.f, static_cast<float>(FVector::DotProduct(WallXY - LocXY, Inward)) - R);

	FContactMantle M;
	M.Start = Loc;
	M.Radius = R;
	M.TopZ = TopZ;
	M.Height = Height;
	M.Edge = FVector(Wall.ImpactPoint.X, Wall.ImpactPoint.Y, TopZ);
	M.Rise = FVector(Loc.X, Loc.Y, TopZ + HH + 3.f) + Inward * FMath::Max(0.f, Gap - 1.f);

	const FCollisionShape Shape = FCollisionShape::MakeCapsule(FMath::Max(1.f, R - 1.5f), FMath::Max(1.f, HH - 1.f));
	const FQuat Upright = FQuat::Identity;
	auto Blocked = [&](const FVector& Centre)
	{
		return World->OverlapBlockingTestByChannel(Centre, Upright, Chan, Shape, Params, ResponseParams);
	};
	if (Blocked(M.Rise))
	{
		return false; // no headroom to get up there
	}
	auto GroundAt = [&](const FVector& XY, float FromZ, float ToZ, FHitResult& OutHit)
	{
		return World->LineTraceSingleByChannel(OutHit, FVector(XY.X, XY.Y, FromZ), FVector(XY.X, XY.Y, ToZ), Chan, Params) && !OutHit.bStartPenetrating && OutHit.ImpactNormal.Z >= 0.7f;
	};

	// ---- vault: a thin obstacle with room to land on the far side ----
	if (Height <= MaxVaultHeight)
	{
		float LastOnTop = 0.f;
		float FarD = -1.f;
		for (float D = 8.f; D <= MaxVaultDepth + 40.f; D += 8.f)
		{
			FHitResult H;
			const FVector P = WallXY + Inward * D;
			if (GroundAt(P, TopZ + 30.f, FeetZ - 70.f, H) && H.ImpactPoint.Z > TopZ - 25.f)
			{
				LastOnTop = D;
			}
			else
			{
				FarD = D;
				break;
			}
		}
		if (FarD > 0.f && LastOnTop <= MaxVaultDepth)
		{
			// The body carries its forward speed past the obstacle while it drops, so the landing is further on the taller the obstacle.
			const FVector LandXY = WallXY + Inward * (FarD + R + 14.f + 0.35f * Height);
			FHitResult Ground;
			if (GroundAt(LandXY, TopZ + 20.f, FeetZ - 70.f, Ground) && Ground.ImpactPoint.Z > FeetZ - 60.f && Ground.ImpactPoint.Z < FeetZ + 35.f)
			{
				const FVector Land(LandXY.X, LandXY.Y, Ground.ImpactPoint.Z + HH + 2.f);
				if (!Blocked(Land))
				{
					M.Kind = EContactMantleKind::Vault;
					M.End = Land;
					M.FarEdge = FVector(WallXY.X + Inward.X * LastOnTop, WallXY.Y + Inward.Y * LastOnTop, TopZ);
					M.Duration = 0.62f + 0.3f * Height / 100.f;
					Out = M;
					return true;
				}
			}
		}
	}

	// ---- climb: stand up on top ----
	{
		const FVector OnXY = WallXY + Inward * (R + 10.f);
		FHitResult Surface;
		if (!GroundAt(OnXY, TopZ + 25.f, TopZ - 25.f, Surface))
		{
			return false; // nothing wide enough to stand on
		}
		const FVector Stand(OnXY.X, OnXY.Y, Surface.ImpactPoint.Z + HH + 2.f);
		if (Blocked(Stand))
		{
			return false;
		}
		M.Kind = EContactMantleKind::Climb;
		M.End = Stand;
		M.FarEdge = FVector(OnXY.X, OnXY.Y, TopZ);
		M.Duration = 0.7f + 0.5f * Height / 100.f;
		Out = M;
		return true;
	}
}

bool UContactMovementComponent::CanAttemptJump() const
{
	return !IsMantling() && Super::CanAttemptJump();
}

bool UContactMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	// There is no jump in this game: the key vaults or climbs whatever is in front of you.
	if (!CharacterOwner || !IsMovingOnGround() || IsMantling() || StanceLevel > 0.6f || Modifiers.MedicalSpeedScale < 0.3f || Modifiers.CarrySpeedScale < 0.99f
		|| (Cast<AContactCharacter>(CharacterOwner) && (Cast<AContactCharacter>(CharacterOwner)->IsIncapacitated() || Modifiers.bStaggering)))
	{
		return false;
	}
	const float FacingYaw = CharacterOwner->Controller ? CharacterOwner->Controller->GetControlRotation().Yaw : CharacterOwner->GetActorRotation().Yaw;
	const FVector Facing = FRotator(0.f, FacingYaw, 0.f).Vector();
	FContactMantle Found;
	if (!FindMantle(Facing, Found))
	{
		return false;
	}
	Mantle = Found;
	Mantle.Elapsed = 0.f;
	Velocity = FVector::ZeroVector;
	SetMovementMode(MOVE_Custom, ContactMoveMode::Mantle);
	return true;
}

void UContactMovementComponent::EndMantle(bool bCompleted)
{
	const FVector Carry = bCompleted && Mantle.Kind == EContactMantleKind::Vault
		? FVector(Mantle.End.X - Mantle.Rise.X, Mantle.End.Y - Mantle.Rise.Y, 0.0).GetSafeNormal() * 120.0
		: FVector::ZeroVector;
	Mantle = FContactMantle();
	Velocity = Carry;
	if (UpdatedComponent)
	{
		FindFloor(UpdatedComponent->GetComponentLocation(), CurrentFloor, false);
	}
	SetMovementMode(CurrentFloor.IsWalkableFloor() ? MOVE_Walking : MOVE_Falling);
}

void UContactMovementComponent::PhysCustom(float DeltaTime, int32 Iterations)
{
	if (CustomMovementMode == ContactMoveMode::Mantle)
	{
		PhysMantle(DeltaTime, Iterations);
		return;
	}
	Super::PhysCustom(DeltaTime, Iterations);
}

void UContactMovementComponent::PhysMantle(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME || !CharacterOwner)
	{
		return;
	}
	if (!Mantle.IsActive())
	{
		// A remote machine only sees the replicated position; the owner (or server) lost the plan: do not freeze in mid-air.
		if (CharacterOwner->GetLocalRole() != ROLE_SimulatedProxy)
		{
			EndMantle(false);
			StartNewPhysics(DeltaTime, Iterations);
		}
		return;
	}

	Mantle.Elapsed += DeltaTime;
	const float S = Mantle.Phase();
	const FVector From = UpdatedComponent->GetComponentLocation();
	const FVector Delta = Mantle.PointAt(S) - From;
	Velocity = Delta / DeltaTime;
	FHitResult Hit;
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, Hit);
	if (Hit.bBlockingHit)
	{
		// Something moved into the way: let go and fall from here.
		EndMantle(false);
		SetMovementMode(MOVE_Falling);
		return;
	}
	if (S >= 1.f)
	{
		EndMantle(true);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Rotation: hips follow the head only as far as a real pelvis would.
// ---------------------------------------------------------------------------------------------------------------------

void UContactMovementComponent::PhysicsRotation(float DeltaTime)
{
	if (!HasValidData() || !CharacterOwner->Controller || DeltaTime <= 0.f)
	{
		return;
	}

	const float ControlYaw = CharacterOwner->Controller->GetControlRotation().Yaw;
	const FRotator Current = UpdatedComponent->GetComponentRotation();
	const float Err = ContactMath::WrapDeg(ControlYaw - Current.Yaw);
	const bool bMoving = Velocity.SizeSquared2D() > FMath::Square(15.f) || !Acceleration.IsNearlyZero();

	float Rate = 0.f;
	if (bMoving)
	{
		bTurningInPlace = false;
		Rate = FMath::Clamp(Err * 9.f, -HipTurnRateMoving, HipTurnRateMoving);
	}
	else
	{
		if (!bTurningInPlace && FMath::Abs(Err) > HipTwistLimit)
		{
			bTurningInPlace = true;
		}
		if (bTurningInPlace)
		{
			const float Goal = Err - FMath::Sign(Err) * 12.f;
			Rate = FMath::Clamp(Goal * 8.f, -HipTurnRateInPlace, HipTurnRateInPlace);
			if (FMath::Abs(Err) <= 14.f)
			{
				bTurningInPlace = false;
			}
		}
	}

	if (FMath::IsNearlyZero(Rate))
	{
		return;
	}
	float Delta = Rate * DeltaTime;
	if (FMath::Abs(Delta) > FMath::Abs(Err))
	{
		Delta = Err;
	}
	FRotator NewRotation = Current;
	NewRotation.Yaw = ContactMath::WrapDeg(Current.Yaw + Delta);
	MoveUpdatedComponent(FVector::ZeroVector, NewRotation, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// Prediction plumbing
// ---------------------------------------------------------------------------------------------------------------------

void UContactMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	bWantsSprint = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsRun = (Flags & FSavedMove_Character::FLAG_Custom_1) != 0;
	const uint8 Bit0 = (Flags & FSavedMove_Character::FLAG_Custom_2) ? 1 : 0;
	const uint8 Bit1 = (Flags & FSavedMove_Character::FLAG_Custom_3) ? 1 : 0;
	DesiredStance = static_cast<EContactStance>((Bit1 << 1) | Bit0);
}

FNetworkPredictionData_Client* UContactMovementComponent::GetPredictionData_Client() const
{
	if (ClientPredictionData == nullptr)
	{
		UContactMovementComponent* MutableThis = const_cast<UContactMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FNetworkPredictionData_Client_Contact(*this);
	}
	return ClientPredictionData;
}

FSavedMove_Contact::FSavedMove_Contact()
	: bSavedWantsSprint(0), bSavedWantsRun(1), SavedDesiredStance(0)
{
}

void FSavedMove_Contact::Clear()
{
	Super::Clear();
	bSavedWantsSprint = 0;
	bSavedWantsRun = 1;
	SavedDesiredStance = 0;
	SavedPreStanceLevel = 0.f;
	SavedPreStanceVelocity = 0.f;
	SavedPreMantle = FContactMantle();
}

void FSavedMove_Contact::SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData)
{
	Super::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);
	if (const UContactMovementComponent* Move = Cast<UContactMovementComponent>(C->GetCharacterMovement()))
	{
		bSavedWantsSprint = Move->bWantsSprint;
		bSavedWantsRun = Move->bWantsRun;
		SavedDesiredStance = static_cast<uint8>(Move->DesiredStance);
	}
}

void FSavedMove_Contact::SetInitialPosition(ACharacter* C)
{
	Super::SetInitialPosition(C);
	if (const UContactMovementComponent* Move = Cast<UContactMovementComponent>(C->GetCharacterMovement()))
	{
		SavedPreStanceLevel = Move->StanceLevel;
		SavedPreStanceVelocity = Move->StanceLevelVelocity;
		SavedPreMantle = Move->Mantle;
	}
}

void FSavedMove_Contact::PrepMoveFor(ACharacter* C)
{
	Super::PrepMoveFor(C);
	if (UContactMovementComponent* Move = Cast<UContactMovementComponent>(C->GetCharacterMovement()))
	{
		Move->bWantsSprint = bSavedWantsSprint != 0;
		Move->bWantsRun = bSavedWantsRun != 0;
		Move->DesiredStance = static_cast<EContactStance>(SavedDesiredStance);
		if (!FMath::IsNearlyEqual(Move->StanceLevel, SavedPreStanceLevel, 1e-4f))
		{
			Move->ApplyStanceLevel(SavedPreStanceLevel, false);
		}
		Move->StanceLevelVelocity = SavedPreStanceVelocity;
		// A replay after a server correction must run the climb from where this move found it, not from where the latest move left it.
		if (Move->IsMantling() || SavedPreMantle.IsActive())
		{
			Move->Mantle = SavedPreMantle;
		}
	}
}

uint8 FSavedMove_Contact::GetCompressedFlags() const
{
	uint8 Result = Super::GetCompressedFlags();
	if (bSavedWantsSprint) { Result |= FLAG_Custom_0; }
	if (bSavedWantsRun)    { Result |= FLAG_Custom_1; }
	if (SavedDesiredStance & 1) { Result |= FLAG_Custom_2; }
	if (SavedDesiredStance & 2) { Result |= FLAG_Custom_3; }
	return Result;
}

bool FSavedMove_Contact::CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const
{
	const FSavedMove_Contact* Other = static_cast<const FSavedMove_Contact*>(NewMove.Get());
	if (bSavedWantsSprint != Other->bSavedWantsSprint || bSavedWantsRun != Other->bSavedWantsRun || SavedDesiredStance != Other->SavedDesiredStance)
	{
		return false;
	}
	// Stance transitions integrate acceleration-limited motion; do not merge moves in the middle of one.
	if (!FMath::IsNearlyZero(SavedPreStanceVelocity, 0.001f) || !FMath::IsNearlyZero(Other->SavedPreStanceVelocity, 0.001f))
	{
		return false;
	}
	// A mantle is a fixed path; never merge moves while one runs (or starts).
	if (SavedPreMantle.IsActive() || Other->SavedPreMantle.IsActive())
	{
		return false;
	}
	return Super::CanCombineWith(NewMove, InCharacter, MaxDelta);
}

FNetworkPredictionData_Client_Contact::FNetworkPredictionData_Client_Contact(const UCharacterMovementComponent& ClientMovement)
	: Super(ClientMovement)
{
}

FSavedMovePtr FNetworkPredictionData_Client_Contact::AllocateNewMove()
{
	return MakeShared<FSavedMove_Contact>();
}
