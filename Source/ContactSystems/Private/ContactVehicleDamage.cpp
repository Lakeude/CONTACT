// CONTACT - ContactSystems: what a hit does to a ground vehicle, part by part, and the gun a tracked vehicle carries in its turret.
//
// A ground vehicle has a hull, an engine, running gear on each side (wheels or a track) and, if it is armed, a turret. A round or a charge damages
// the part it lands on and, less, the hull. The engine gone: no drive. A side's running gear gone: that side drags. The turret gone: it neither
// turns nor fires. The hull gone: a wreck, which burns and is put back where it started a minute later. Numbers are game-grade, not test data.
// Helicopters and aircraft keep their own model (airframe and rotor, ContactVehicleDynamics.cpp).

#include "ContactVehicle.h"
#include "ContactCharacter.h"
#include "ContactAudio.h"
#include "ContactDestruction.h"
#include "ContactFx.h"
#include "ContactLog.h"
#include "ContactRangeTarget.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

using namespace ContactVehicles;

namespace
{
	bool IsGround(const FSpec* S) { return S && (S->Kind == EKind::Wheeled || S->Kind == EKind::Tracked); }
}

EContactVehiclePart AContactVehicle::PartAt(const FVector& World) const
{
	if (!IsGround(Spec)) { return EContactVehiclePart::Hull; }
	const FVector L = Chassis->GetComponentTransform().InverseTransformPosition(World);
	const double Nx = L.X / FMath::Max(Geo.BoxHalf.X, 1.0), Ny = L.Y / FMath::Max(Geo.BoxHalf.Y, 1.0);
	const EContactVehiclePart Side = L.Y < 0.0 ? EContactVehiclePart::LeftRunning : EContactVehiclePart::RightRunning;

	// Wheels and tracks: low down and out to the side.
	double AxleZ = 0.0;
	for (const FWheel& W : Wheels)
	{
		const FVector Hub = W.MountLocal - FVector(0.0, 0.0, MountAboveWheelCm);
		AxleZ += Hub.Z / Wheels.Num();
		const double Flat = FVector2D(L.X - Hub.X, L.Z - Hub.Z).Size();
		if (Spec->Kind == EKind::Wheeled && Flat < W.RadiusCm * 1.15 && FMath::Abs(Ny) > 0.5) { return Side; }
	}
	if (Spec->Kind == EKind::Tracked && L.Z < AxleZ + 45.0 && FMath::Abs(Ny) > 0.62) { return Side; }

	if (HasGun())
	{
		const FVector Pivot = Chassis->GetComponentTransform().InverseTransformPosition(GetGunPivot());
		if (L.Z > Pivot.Z - 35.0) { return EContactVehiclePart::Turret; }
	}
	if ((Spec->bEngineFront ? Nx : -Nx) > 0.45) { return EContactVehiclePart::Engine; }
	return EContactVehiclePart::Hull;
}

const TCHAR* AContactVehicle::PartName(EContactVehiclePart Part) const
{
	const bool bTracks = Spec && Spec->Kind == EKind::Tracked;
	switch (Part)
	{
	case EContactVehiclePart::Engine: return TEXT("engine");
	case EContactVehiclePart::LeftRunning: return bTracks ? TEXT("left track") : TEXT("left wheels");
	case EContactVehiclePart::RightRunning: return bTracks ? TEXT("right track") : TEXT("right wheels");
	case EContactVehiclePart::Turret: return TEXT("turret");
	default: return TEXT("hull");
	}
}

float AContactVehicle::GetEnginePower() const
{
	if (!IsGround(Spec)) { return 1.f; }
	const float H = GetPartHealth(EContactVehiclePart::Engine);
	return IsWrecked() || H <= 0.f ? 0.f : FMath::Lerp(0.35f, 1.f, H);
}

bool AContactVehicle::CanDrive() const
{
	if (GetEnginePower() <= 0.f) { return false; }
	const float L = GetPartHealth(EContactVehiclePart::LeftRunning), R = GetPartHealth(EContactVehiclePart::RightRunning);
	return Spec->Kind == EKind::Tracked ? (L > 0.f && R > 0.f) : (L > 0.f || R > 0.f);
}

void AContactVehicle::LosePart(EContactVehiclePart Part, float Loss, const FVector& Where)
{
	Loss = FMath::Clamp(Loss, 0.f, 1.f);
	if (Part == EContactVehiclePart::Hull) { AirframeHealth = FMath::Max(0.f, AirframeHealth - Loss); }
	else { float& H = PartHealth[static_cast<int32>(Part)]; H = FMath::Max(0.f, H - Loss); }
}

bool AContactVehicle::TakeProjectile(const FVector& At, float EnergyJ)
{
	if (!HasAuthority() || !IsGround(Spec)) { return false; }
	const EContactVehiclePart Part = PartAt(At);
	const bool bRunning = Part == EContactVehiclePart::LeftRunning || Part == EContactVehiclePart::RightRunning;
	const float Through = EnergyJ - (bRunning && Spec->Kind == EKind::Wheeled ? 0.f : Spec->ArmourJ);   // no armour on a tyre
	if (Through <= 0.f) { OnPartHit.Broadcast(At, Part, 0.f, true); return false; }
	const float Hull = Through / Spec->HullJ;
	const float Loss = Part == EContactVehiclePart::Hull ? Hull : Hull * (bRunning && Spec->Kind == EKind::Wheeled ? 16.f : 5.f);
	if (Part != EContactVehiclePart::Hull) { LosePart(Part, Loss, At); LosePart(EContactVehiclePart::Hull, Hull * 0.4f, At); }
	else { LosePart(Part, Loss, At); }
	OnPartHit.Broadcast(At, Part, FMath::Min(Loss, 1.f), false);
	CheckGroundWreck();
	return true;
}

bool AContactVehicle::TakeBlast(const FVector& Center, float EnergyJ)
{
	if (!HasAuthority() || !IsGround(Spec)) { return false; }
	const float D = DistanceToHull(Center);
	if (D > 600.f) { return false; }
	const float Falloff = D < 60.f ? 1.f : FMath::Square(60.f / D);   // against the plate, or some way off it
	const float Hull = EnergyJ * 1.0e-6f * Spec->BlastLossPerMJ * Falloff;
	if (Hull < 0.01f) { return false; }
	const EContactVehiclePart Part = PartAt(Center);
	const float Loss = Part == EContactVehiclePart::Hull ? Hull : Hull * 2.2f;
	LosePart(Part, Loss, Center);
	if (Part != EContactVehiclePart::Hull) { LosePart(EContactVehiclePart::Hull, Hull, Center); }
	OnPartHit.Broadcast(Center, Part, FMath::Min(Loss, 1.f), false);
	CheckGroundWreck();
	return true;
}

void AContactVehicle::CheckGroundWreck()
{
	if (AirframeHealth > 0.f || bWreckAnnounced) { return; }
	bWreckAnnounced = true;
	UE_LOG(LogContact, Display, TEXT("VEHICLE %s (%s): wrecked"), *GetNameSafe(this), *VehicleSlug);
	MulticastHeliEvent(2, GetActorLocation(), 1.f);
	if (GetOccupantCount() > 0) { CrashCrew(9.f, Chassis->GetPhysicsLinearVelocity()); }
	if (bRespawnsAfterWreck) { GetWorldTimerManager().SetTimer(HeliRespawnTimer, this, &AContactVehicle::RespawnHelicopter, HeliRespawnDelaySeconds, false); }
}

void AContactVehicle::RestoreCondition()
{
	if (!HasAuthority()) { return; }
	AirframeHealth = RotorHealth = 1.f;
	for (float& P : PartHealth) { P = 1.f; }
	bWreckAnnounced = false;
	GetWorldTimerManager().ClearTimer(HeliRespawnTimer);
	RearmGun();
}

void AContactVehicle::SetOnSled(bool bOn)
{
	Chassis->SetSimulatePhysics(!bOn);
}

// -------------------------------------------------------------------------------------------------------------------- the gun
bool AContactVehicle::HasGun() const { return Spec && Spec->GunReloadS > 0.f; }
void AContactVehicle::RearmGun() { if (HasAuthority() && Spec) { GunRounds = Spec->GunRounds; } }

float AContactVehicle::GetGunReady() const
{
	if (!HasGun() || !GetWorld()) { return 0.f; }
	return 1.f - FMath::Clamp(static_cast<float>((GunReadyAt - GetWorld()->GetTimeSeconds()) / Spec->GunReloadS), 0.f, 1.f);
}

FVector AContactVehicle::GetGunPivot() const
{
	if (const USceneComponent* P = Model.Pivot(TEXT("gun"))) { return P->GetComponentLocation(); }
	return Chassis->GetComponentTransform().TransformPosition(FVector(0.0, 0.0, Geo.BoxHalf.Z));
}

bool AContactVehicle::IsGunOnTarget() const
{
	const AController* C = GetController();
	if (!C || !HasGun()) { return false; }
	const float Want = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, C->GetControlRotation().Yaw);
	return FMath::Abs(FMath::FindDeltaAngleDegrees(TurretYawDeg, Want)) < 3.f;
}

void AContactVehicle::RequestFireGun()
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !HasGun() || GunRounds <= 0 || GetGunReady() < 1.f || GetPartHealth(EContactVehiclePart::Turret) <= 0.f || IsWrecked()) { return; }
	if (!IsGunOnTarget()) { return; }   // the turret is still coming round
	FVector Eye; FRotator Look;
	PC->GetPlayerViewPoint(Eye, Look);
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(TurretAim), false, this);
	const FVector Far = Eye + Look.Vector() * 200000.0;
	FVector At = GetWorld()->LineTraceSingleByChannel(Hit, Eye, Far, ECC_Visibility, Q) ? FVector(Hit.ImpactPoint) : Far;
	// The gun is laid on what the driver is looking at, raised by what the round will fall on the way.
	const FVector From = GetGunPivot();
	if (Hit.bBlockingHit) { const double T = FVector::Dist(From, At) / (Spec->GunVelocityMS * 100.0); At.Z += 0.5 * 981.0 * T * T; }
	const FVector Dir = (At - From).GetSafeNormal();
	if (HasAuthority()) { FireGun(Dir); return; }
	GunReadyAt = GetWorld()->GetTimeSeconds() + Spec->GunReloadS;
	ServerFireGun(Dir);
}

void AContactVehicle::ServerFireGun_Implementation(FVector_NetQuantizeNormal Direction) { FireGun(Direction); }

bool AContactVehicle::FireGun(const FVector& Direction)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !HasGun() || !Seats[0] || GunRounds <= 0 || IsWrecked() || GetPartHealth(EContactVehiclePart::Turret) <= 0.f) { return false; }
	if (GetGunReady() < 0.98f) { return false; }
	const FVector Dir = Direction.GetSafeNormal();
	const double Elevation = FMath::RadiansToDegrees(FMath::Asin(FVector::DotProduct(Dir, GetActorUpVector())));
	if (Elevation < -10.0 || Elevation > 22.0) { return false; }
	--GunRounds;
	GunReadyAt = World->GetTimeSeconds() + Spec->GunReloadS;

	const FVector Muzzle = GetGunPivot() + Dir * Spec->GunLengthCm;
	MulticastGunFired(Muzzle, Dir);

	FCollisionQueryParams Q(SCENE_QUERY_STAT(TurretRound), true, this);
	for (int32 i = 0; i < SeatCount; ++i) { if (Seats[i]) { Q.AddIgnoredActor(Seats[i]); } }
	FCollisionObjectQueryParams Objects;
	for (const ECollisionChannel C : { ECC_WorldStatic, ECC_WorldDynamic, ECC_Pawn, ECC_PhysicsBody }) { Objects.AddObjectTypesToQuery(C); }
	FVector P = GetGunPivot(), V = Dir * (Spec->GunVelocityMS * 100.0);
	constexpr double Dt = 0.01;
	for (int32 i = 0; i < 400; ++i)
	{
		const FVector Next = P + V * Dt - FVector(0.0, 0.0, 0.5 * 981.0 * Dt * Dt);
		V.Z -= 981.0 * Dt;
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, P, Next, Objects, Q)) { P = Next; continue; }
		const FVector At = Hit.ImpactPoint, Normal = Hit.ImpactNormal;
		const float Flight = FMath::Max(0.02f, static_cast<float>((i + Hit.Time) * Dt));
		const float BlastJ = Spec->GunBlastJ, RoundJ = Spec->GunRoundJ;
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, At, Normal, Dir, BlastJ, RoundJ, Struck = Hit.GetActor() ? MakeWeakObjectPtr(Hit.GetActor()) : TWeakObjectPtr<AActor>()]()
		{
			UWorld* W = GetWorld();
			if (AContactVehicle* Other = Cast<AContactVehicle>(Struck.Get())) { Other->TakeProjectile(At, RoundJ); }
			else if (AContactRangeTarget* Board = Cast<AContactRangeTarget>(Struck.Get())) { Board->TakeRound(At, Dir, this); }
			const bool bGround = Normal.Z > 0.55;
			ContactExplosion::Detonate(W, At + Normal * 6.0, BlastJ, this, bGround ? 1.f : 0.15f);
			if (bGround) { ContactExplosion::SpawnGroundBurst(W, At + Normal * 6.0, BlastJ); }
		}), Flight, false);
		break;
	}
	return true;
}

void AContactVehicle::MulticastGunFired_Implementation(FVector_NetQuantize Muzzle, FVector_NetQuantizeNormal Direction)
{
	if (GetNetMode() == NM_DedicatedServer || !Spec) { return; }
	const bool bBig = Spec->GunBlastJ > 1.0e6f;
	if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld()))
	{
		Fx->MuzzleFlash(Muzzle, Direction, bBig ? 5.f : 2.2f);
		Fx->Smoke(FVector(Muzzle), FVector(Direction) * (bBig ? 900.0 : 300.0), bBig ? 130.f : 45.f, bBig ? 2.2f : 0.8f, FLinearColor(0.6f, 0.58f, 0.54f), 0.5f);
	}
	if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld()))
	{
		if (bBig) { A->PlayAt(ContactAudio::ESound::Explosion, Muzzle, 1.f, EContactSurface::Default, true, 1.35f); }
		else { A->PlayAt(ContactAudio::ESound::ShotgunShot, Muzzle, 1.2f, EContactSurface::Default, true, 0.7f); }
	}
}
