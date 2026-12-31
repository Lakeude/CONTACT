// CONTACT - ContactSystems: medical

#include "ContactMedical.h"
#include "ContactCharacter.h"
#include "ContactMovementComponent.h"
#include "ContactTypes.h"
#include "ContactLog.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "Net/UnrealNetwork.h"

const TCHAR* LexToString(EContactBodyRegion Region)
{
	switch (Region)
	{
	case EContactBodyRegion::Head: return TEXT("Head");
	case EContactBodyRegion::Torso: return TEXT("Torso");
	case EContactBodyRegion::ArmL: return TEXT("LeftArm");
	case EContactBodyRegion::ArmR: return TEXT("RightArm");
	case EContactBodyRegion::LegL: return TEXT("LeftLeg");
	case EContactBodyRegion::LegR: return TEXT("RightLeg");
	default: return TEXT("?");
	}
}

namespace
{
	// How badly a region bleeds for the same wound severity (limb arteries are the reference).
	float RegionBleedFactor(EContactBodyRegion R)
	{
		switch (R)
		{
		case EContactBodyRegion::Head: return 0.5f;
		case EContactBodyRegion::Torso: return 0.7f;
		case EContactBodyRegion::ArmL:
		case EContactBodyRegion::ArmR: return 0.8f;
		default: return 1.0f;
		}
	}
	// Energy needed for a severity-1 wound, by region (J). Smaller body parts need less.
	float RegionVulnerabilityJ(EContactBodyRegion R)
	{
		switch (R)
		{
		case EContactBodyRegion::Head: return 600.f;
		case EContactBodyRegion::Torso: return 1600.f;
		case EContactBodyRegion::ArmL:
		case EContactBodyRegion::ArmR: return 900.f;
		default: return 1100.f;
		}
	}
}

void FContactMedicalModel::Configure(const FSettings& InSettings)
{
	Settings = InSettings;
	Reset();
}

void FContactMedicalModel::Reset()
{
	Wounds.Reset();
	FMemory::Memzero(Tourniquet, sizeof(Tourniquet));
	BloodMl = Settings.BloodVolumeMl;
	TimeAlive = 0.f;
	bConscious = true;
	StunLeft = 0.f;
	bDead = false;
	MorphineLeft = 0.f;
}

EContactTreatment FContactMedicalModel::NextTreatment(EContactBodyRegion& OutRegion) const
{
	constexpr float Worth = 0.3f;   // ml/s: below this a wound is not worth the time
	float BestLimb = Worth, BestAny = Worth;
	EContactBodyRegion LimbRegion = EContactBodyRegion::Torso, AnyRegion = EContactBodyRegion::Torso;
	for (const FContactWound& W : Wounds)
	{
		const float B = BleedOf(W);
		if (W.Packing < 1.f && B > BestAny) { BestAny = B; AnyRegion = W.Region; }   // a wound already dressed has nothing more a dressing can do
		if (IsLimb(W.Region) && !Tourniquet[static_cast<int32>(W.Region)] && B > BestLimb) { BestLimb = B; LimbRegion = W.Region; }
	}
	if (BestLimb > Worth && BestLimb >= 1.5f)   // a big limb bleed: the tourniquet is quicker and surer than a dressing
	{
		OutRegion = LimbRegion;
		return EContactTreatment::Tourniquet;
	}
	if (BestAny > Worth)
	{
		OutRegion = AnyRegion;
		return EContactTreatment::Dressing;
	}
	if (GetPain() > 0.45f && MorphineLeft <= 0.f && !bDead)
	{
		OutRegion = EContactBodyRegion::Torso;
		return EContactTreatment::Morphine;
	}
	return EContactTreatment::None;
}

int32 FContactMedicalModel::AddWound(EContactBodyRegion Region, EContactWoundKind Kind, float Severity)
{
	if (bDead || Severity <= 0.f)
	{
		return INDEX_NONE;
	}
	FContactWound W;
	W.Region = Region;
	W.Kind = Kind;
	W.Severity = FMath::Clamp(Severity, 0.f, 1.f);
	const int32 Index = Wounds.Add(W);

	// Wounds that destroy the brain or the great vessels of the chest are not survivable.
	if ((Region == EContactBodyRegion::Head && W.Severity >= 0.85f) || (Region == EContactBodyRegion::Torso && W.Severity >= 0.97f))
	{
		bDead = true;
		bConscious = false;
	}
	return Index;
}

int32 FContactMedicalModel::ApplyProjectileEnergy(EContactBodyRegion Region, float EnergyJoules, const FContactArmour* Armour)
{
	float Delivered = EnergyJoules;
	if (Armour)
	{
		Delivered = FMath::Max(0.f, EnergyJoules - Armour->AbsorbJoules[static_cast<int32>(Region)]);
	}
	if (Delivered < 20.f)
	{
		return INDEX_NONE; // bruise, not a wound
	}
	return AddWound(Region, EContactWoundKind::Gunshot, FMath::Clamp(Delivered / RegionVulnerabilityJ(Region), 0.05f, 1.f));
}

bool FContactMedicalModel::ApplyTourniquet(EContactBodyRegion Limb)
{
	if (!IsLimb(Limb) || bDead)
	{
		return false;
	}
	Tourniquet[static_cast<int32>(Limb)] = true;
	return true;
}

bool FContactMedicalModel::RemoveTourniquet(EContactBodyRegion Limb)
{
	const bool bHad = Tourniquet[static_cast<int32>(Limb)];
	Tourniquet[static_cast<int32>(Limb)] = false;
	return bHad;
}

bool FContactMedicalModel::PackWound(EContactBodyRegion Region)
{
	FContactWound* Worst = nullptr;
	for (FContactWound& W : Wounds)
	{
		if (W.Region == Region && W.Packing < 1.f && (!Worst || W.Severity > Worst->Severity))
		{
			Worst = &W;
		}
	}
	if (!Worst)
	{
		return false;
	}
	Worst->Packing = 1.f;
	return true;
}

float FContactMedicalModel::BleedOf(const FContactWound& W) const
{
	if (IsLimb(W.Region) && Tourniquet[static_cast<int32>(W.Region)])
	{
		return 0.f;
	}
	// Small wounds clot with time; large ones do not.
	const float Clot = W.Severity < 0.35f ? FMath::Exp(-W.Age / 240.f) : 1.f;
	const float PackingEffect = 1.f - 0.85f * W.Packing;
	return W.Severity * Settings.MaxBleedMlPerSec * RegionBleedFactor(W.Region) * Clot * PackingEffect;
}

float FContactMedicalModel::GetBleedRateMlPerSec() const
{
	float Total = 0.f;
	for (const FContactWound& W : Wounds) { Total += BleedOf(W); }
	return bDead ? 0.f : Total;
}

void FContactMedicalModel::Update(float Dt)
{
	if (bDead)
	{
		return;
	}
	TimeAlive += Dt;
	StunLeft = FMath::Max(0.f, StunLeft - Dt);
	MorphineLeft = FMath::Max(0.f, MorphineLeft - Dt);
	for (FContactWound& W : Wounds)
	{
		W.Age += Dt;
		// Packing is not instantaneous: a dressing takes effect over a few seconds (modelled by the caller setting Packing = 1; bleed uses it directly).
	}
	BloodMl = FMath::Max(0.f, BloodMl - GetBleedRateMlPerSec() * Dt);

	const float Fraction = GetBloodFraction();
	if (Fraction < 0.62f)       // beyond ~38% loss: class IV, collapse
	{
		bConscious = false;
	}
	else if (Fraction > 0.72f && GetPain() < 0.9f)
	{
		bConscious = true;      // a casualty whose bleeding has been stopped can come round
	}
	if (Fraction < 0.50f)       // 50% of blood volume lost: not survivable without transfusion
	{
		bDead = true;
		bConscious = false;
	}
}

bool FContactMedicalModel::IsStabilised() const
{
	if (bDead) { return false; }
	const float Bleed = GetBleedRateMlPerSec();
	if (Bleed < StabilisedBleedMlPerSec) { return true; }
	EContactBodyRegion Where;
	const EContactTreatment Next = NextTreatment(Where);
	return Bleed < StabilisedAfterTreatment && Next != EContactTreatment::Tourniquet && Next != EContactTreatment::Dressing;
}

int32 FContactMedicalModel::GetHemorrhageClass() const
{
	const float Lost = 1.f - GetBloodFraction();
	if (Lost < 0.01f) { return 0; }
	if (Lost < 0.15f) { return 1; }
	if (Lost < 0.30f) { return 2; }
	if (Lost < 0.40f) { return 3; }
	return 4;
}

float FContactMedicalModel::GetHeartRate() const
{
	if (bDead) { return 0.f; }
	const float Lost = 1.f - GetBloodFraction();
	float Hr = Settings.RestingHeartRate + 140.f * Lost + 40.f * GetPain();
	if (Lost > 0.40f) { Hr -= (Lost - 0.40f) * 600.f; } // decompensation: the heart slows before it stops
	return FMath::Max(Hr, 0.f);
}

float FContactMedicalModel::GetPain() const
{
	float Pain = 0.f;
	for (const FContactWound& W : Wounds) { Pain += W.Severity * 0.7f; }
	Pain = FMath::Clamp(Pain, 0.f, 1.f);
	return MorphineLeft > 0.f ? Pain * 0.3f : Pain;   // morphine takes the edge off: still hurt, much less shaken by it
}

float FContactMedicalModel::GetSpeedScale() const
{
	if (bDead || !bConscious) { return 0.f; }
	float Scale = 1.f;
	for (const FContactWound& W : Wounds)
	{
		if (IsLeg(W.Region))
		{
			const bool bSplinted = Tourniquet[static_cast<int32>(W.Region)];
			Scale *= bSplinted ? 0.6f : (1.f - 0.5f * W.Severity);
		}
	}
	const float Lost = 1.f - GetBloodFraction();
	Scale *= 1.f - 0.8f * FMath::Max(0.f, Lost - 0.15f);
	return FMath::Clamp(Scale, 0.12f, 1.f);
}

bool FContactMedicalModel::CanSprint() const
{
	if (bDead || !bConscious || GetPain() > 0.6f || (1.f - GetBloodFraction()) > 0.20f) { return false; }
	for (const FContactWound& W : Wounds)
	{
		if (IsLeg(W.Region) && W.Severity > 0.2f) { return false; }
	}
	return true;
}

float FContactMedicalModel::GetAimShakeDeg() const
{
	float Shake = 0.f;
	for (const FContactWound& W : Wounds)
	{
		if (W.Region == EContactBodyRegion::ArmL || W.Region == EContactBodyRegion::ArmR) { Shake += W.Severity * 2.5f; }
	}
	return Shake + GetPain() * 0.8f + FMath::Max(0.f, 0.5f - GetBloodFraction()) * 6.f;
}

// ---------------------------------------------------------------------------------------------------------------------
// Component
// ---------------------------------------------------------------------------------------------------------------------

UContactMedicalComponent::UContactMedicalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
	Model.Configure(FContactMedicalModel::FSettings());
}

void UContactMedicalComponent::BeginPlay()
{
	Super::BeginPlay();
	Model.Reset();
}

void UContactMedicalComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UContactMedicalComponent, RepBloodQ);
	DOREPLIFETIME(UContactMedicalComponent, RepFlags);
	DOREPLIFETIME(UContactMedicalComponent, RepBleedQ);
	DOREPLIFETIME(UContactMedicalComponent, RepLastHitLocation);
	DOREPLIFETIME(UContactMedicalComponent, RepLastHitDirection);
	DOREPLIFETIME(UContactMedicalComponent, RepLastHitEnergyQ);
	DOREPLIFETIME(UContactMedicalComponent, RepHitSerial);
	DOREPLIFETIME(UContactMedicalComponent, RepLastHitRegion);
}

float UContactMedicalComponent::GetBleed01Anywhere() const
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		return FMath::Clamp(Model.GetBleedRateMlPerSec() / 40.f, 0.f, 1.5f);
	}
	return FMath::Clamp(RepBleedQ / 4.f / 40.f, 0.f, 1.5f);
}

EContactBodyRegion UContactMedicalComponent::RegionFromHit(const FVector& WorldHit, const FVector& HitDirection) const
{
	const ACharacter* C = Cast<ACharacter>(GetOwner());
	if (!C)
	{
		return EContactBodyRegion::Torso;
	}
	const UCapsuleComponent* Cap = C->GetCapsuleComponent();
	const float HalfHeight = Cap->GetScaledCapsuleHalfHeight();
	const FVector Local = Cap->GetComponentTransform().InverseTransformPosition(WorldHit);
	const float H = FMath::Clamp((static_cast<float>(Local.Z) + HalfHeight) / (2.f * HalfHeight), 0.f, 1.f); // 0 feet .. 1 crown
	const bool bProne = Cast<AContactCharacter>(C) && Cast<AContactCharacter>(C)->GetCurrentStanceLevel() > 2.5f;
	if (bProne)
	{
		// A prone body is long and thin: split along the body axis instead (head forward, legs behind).
		const float Along = static_cast<float>(FVector::DotProduct(WorldHit - C->GetActorLocation(), C->GetActorForwardVector()));
		if (Along > 18.f) { return EContactBodyRegion::Head; }
		if (Along < -10.f) { return Local.Y > 0 ? EContactBodyRegion::LegR : EContactBodyRegion::LegL; }
		return EContactBodyRegion::Torso;
	}
	if (H > 0.86f) { return EContactBodyRegion::Head; }
	if (H > 0.50f)
	{
		const float Lateral = FMath::Abs(static_cast<float>(Local.Y));
		if (Lateral > 22.f) { return Local.Y > 0 ? EContactBodyRegion::ArmR : EContactBodyRegion::ArmL; }
		return EContactBodyRegion::Torso;
	}
	return Local.Y > 0 ? EContactBodyRegion::LegR : EContactBodyRegion::LegL;
}

void UContactMedicalComponent::ApplyProjectileHit(const FVector& WorldHit, const FVector& HitDirection, float EnergyJoules)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	RepLastHitLocation = WorldHit;
	RepLastHitDirection = HitDirection.GetSafeNormal();
	RepLastHitEnergyQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EnergyJoules / 16.f), 0, 255));
	const EContactBodyRegion Region = RegionFromHit(WorldHit, HitDirection);
	RepLastHitRegion = static_cast<uint8>(Region);
	++RepHitSerial;
	const int32 Index = Model.ApplyProjectileEnergy(Region, EnergyJoules, &Armour);
	UE_LOG(LogContact, Display, TEXT("HIT %s: %s %.0f J -> %s (blood %.0f%%, conscious %d, dead %d)"), *GetNameSafe(GetOwner()), LexToString(Region), EnergyJoules,
		Index == INDEX_NONE ? TEXT("no wound") : TEXT("wound"), Model.GetBloodFraction() * 100.f, Model.IsConscious(), Model.IsDead());
}

EContactBodyRegion UContactMedicalComponent::ApplyBluntTrauma(const FVector& WorldAt, const FVector& Direction, float EnergyJoules)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return EContactBodyRegion::Torso;
	}
	// A body thrown about takes it on the torso mostly, on the head a third of the time (decided by the energy, so the same crash does the same thing).
	const EContactBodyRegion Region = (FMath::RoundToInt(EnergyJoules) % 3 == 0) ? EContactBodyRegion::Head : EContactBodyRegion::Torso;
	RepLastHitLocation = WorldAt;
	RepLastHitDirection = Direction.GetSafeNormal();
	RepLastHitEnergyQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(EnergyJoules / 16.f), 0, 255));
	RepLastHitRegion = static_cast<uint8>(Region);
	++RepHitSerial;
	Model.ApplyProjectileEnergy(Region, EnergyJoules, nullptr);   // no armour stops a fall
	if (Region == EContactBodyRegion::Head || EnergyJoules > 1500.f) { Model.Stun(FMath::Clamp(EnergyJoules / 40.f, 4.f, 30.f)); }   // concussion: out cold, then comes round
	UE_LOG(LogContact, Display, TEXT("BLUNT %s: %s %.0f J (blood %.0f%%, conscious %d, dead %d)"), *GetNameSafe(GetOwner()), LexToString(Region), EnergyJoules, Model.GetBloodFraction() * 100.f, Model.IsConscious(), Model.IsDead());
	return Region;
}

void UContactMedicalComponent::PushToOwner()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetOwner()))
	{
		if (UContactMovementComponent* Move = C->GetContactMovement())
		{
			Move->Modifiers.MedicalSpeedScale = Model.GetSpeedScale();
			Move->Modifiers.bMedicalSprintAllowed = Model.CanSprint();
			if (!Model.IsConscious())
			{
				Move->SetDesiredStance(EContactStance::Prone);
				Move->SetWantsSprint(false);
			}
		}
	}
}

void UContactMedicalComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		Model.Update(DeltaTime);
		RepBloodQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Model.GetBloodFraction() * 255.f), 0, 255));
		RepFlags = (Model.IsConscious() ? 1 : 0) | (Model.IsDead() ? 2 : 0);
		RepBleedQ = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Model.GetBleedRateMlPerSec() * 4.f), 0, 255));
	}
	PushToOwner();
}

void UContactMedicalComponent::OnRep_Summary()
{
	// Remote machines only need the summary (HUD, third-person pose); the detailed model lives on the server.
}
