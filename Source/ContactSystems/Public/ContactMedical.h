// CONTACT - ContactSystems: medical. Blood volume, wounds per body region, bleeding, tourniquets, shock, consciousness.
//
// The numbers are authored estimates informed by trauma literature (ATLS hemorrhage classes, typical limb-arterial bleed rates).
// They are not clinically validated. Everything here is deterministic given the same wounds and treatments.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactMedical.generated.h"

enum class EContactBodyRegion : uint8 { Head, Torso, ArmL, ArmR, LegL, LegR, Count };
enum class EContactWoundKind : uint8 { Gunshot, Blast, Cut };
/** What a medic (or you, on yourself) can do for a casualty, in the order it matters: stop the limb bleeding, dress the rest, then ease the pain. */
enum class EContactTreatment : uint8 { None, Tourniquet, Dressing, Morphine };

CONTACTSYSTEMS_API const TCHAR* LexToString(EContactBodyRegion Region);
inline bool IsLimb(EContactBodyRegion R) { return R == EContactBodyRegion::ArmL || R == EContactBodyRegion::ArmR || R == EContactBodyRegion::LegL || R == EContactBodyRegion::LegR; }
inline bool IsLeg(EContactBodyRegion R) { return R == EContactBodyRegion::LegL || R == EContactBodyRegion::LegR; }

struct FContactWound
{
	EContactBodyRegion Region = EContactBodyRegion::Torso;
	EContactWoundKind Kind = EContactWoundKind::Gunshot;
	float Severity = 0.f;      // 0..1 (1 = transected major vessel)
	float Age = 0.f;           // seconds
	float Packing = 0.f;       // 0..1 pressure dressing / wound packing
};

struct FContactArmour
{
	float AbsorbJoules[static_cast<int32>(EContactBodyRegion::Count)] = {};
};

class CONTACTSYSTEMS_API FContactMedicalModel
{
public:
	struct FSettings
	{
		float BloodVolumeMl = 5000.f;
		float RestingHeartRate = 68.f;
		float MaxBleedMlPerSec = 25.f;     // severity 1 on a limb
	};

	void Configure(const FSettings& InSettings);
	void Reset();

	/** Adds a wound. Returns its index, or INDEX_NONE if the body is already dead. Severity is clamped to 0..1. */
	int32 AddWound(EContactBodyRegion Region, EContactWoundKind Kind, float Severity);
	/** Convert a hit's energy into a wound, after armour on that region absorbed what it could. Returns the wound index or INDEX_NONE. */
	int32 ApplyProjectileEnergy(EContactBodyRegion Region, float EnergyJoules, const FContactArmour* Armour = nullptr);

	bool ApplyTourniquet(EContactBodyRegion Limb);
	bool RemoveTourniquet(EContactBodyRegion Limb);
	bool HasTourniquet(EContactBodyRegion Limb) const { return Tourniquet[static_cast<int32>(Limb)]; }
	/** Pack / dress the worst open wound on a region. Returns false if there is none. */
	bool PackWound(EContactBodyRegion Region);
	/** Morphine: for this long the pain counts for much less (so a casualty can be conscious, and a soldier can aim and run, with a wound). Does not stop bleeding. */
	void ApplyMorphine(float Seconds = 300.f) { if (!bDead) { MorphineLeft = FMath::Max(MorphineLeft, Seconds); } }
	float GetMorphineLeft() const { return MorphineLeft; }
	/** The next thing to do for this person: a tourniquet on the worst bleeding limb, else a dressing on the worst bleeding wound, else morphine for real pain. None when there is nothing worth doing. */
	EContactTreatment NextTreatment(EContactBodyRegion& OutRegion) const;
	/** Bleeding has been brought down to a trickle (or they are not bleeding): safe to move. A dead person is not "stabilised". */
	bool IsStabilised() const;
	/** Under this the bleeding is a trickle; under StabilisedAfterTreatment, once everything a medic can do for it has been done, it is slow enough to survive a ride to a hospital. */
	static constexpr float StabilisedBleedMlPerSec = 0.4f;
	static constexpr float StabilisedAfterTreatment = 5.f;

	void Update(float Dt);

	float GetBloodMl() const { return BloodMl; }
	float GetBloodFraction() const { return BloodMl / Settings.BloodVolumeMl; }
	/** ATLS hemorrhage class 0 (none) .. 4 from the fraction of blood lost. */
	int32 GetHemorrhageClass() const;
	float GetBleedRateMlPerSec() const;
	float GetHeartRate() const;
	float GetPain() const;
	bool IsConscious() const { return bConscious && !bDead && StunLeft <= 0.f; }
	/** Knocked out cold for a while (concussion): a blow to the head, a crash. Counts down on its own; blood loss is separate. */
	void Stun(float Seconds) { if (!bDead) { StunLeft = FMath::Max(StunLeft, Seconds); } }
	float GetStunLeft() const { return StunLeft; }
	bool IsDead() const { return bDead; }
	float GetSpeedScale() const;
	bool CanSprint() const;
	float GetAimShakeDeg() const;
	const TArray<FContactWound>& GetWounds() const { return Wounds; }
	float GetTimeAlive() const { return TimeAlive; }

private:
	float BleedOf(const FContactWound& W) const;

	FSettings Settings;
	TArray<FContactWound> Wounds;
	bool Tourniquet[static_cast<int32>(EContactBodyRegion::Count)] = {};
	float BloodMl = 5000.f;
	float TimeAlive = 0.f;
	bool bConscious = true;
	bool bDead = false;
	float StunLeft = 0.f;
	float MorphineLeft = 0.f;
};

/** Medical state of a soldier. The server owns it; clients see the compact replicated summary. */
UCLASS(ClassGroup = "Contact")
class CONTACTSYSTEMS_API UContactMedicalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UContactMedicalComponent();
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	FContactMedicalModel& GetModel() { return Model; }
	const FContactMedicalModel& GetModel() const { return Model; }
	FContactArmour Armour;

	/** Map a world hit location on this actor's capsule to a body region. */
	EContactBodyRegion RegionFromHit(const FVector& WorldHit, const FVector& HitDirection) const;
	void ApplyProjectileHit(const FVector& WorldHit, const FVector& HitDirection, float EnergyJoules);

	UPROPERTY(ReplicatedUsing = OnRep_Summary) uint8 RepBloodQ = 255;
	UPROPERTY(ReplicatedUsing = OnRep_Summary) uint8 RepFlags = 1; // bit0 conscious, bit1 dead
	/** Bleed rate for FX on every machine: ml/s * 4, clamped 0..255. Full wound list stays server-only. */
	UPROPERTY(ReplicatedUsing = OnRep_Summary) uint8 RepBleedQ = 0;

	/** Dead, as seen on this machine: the server's model, or the replicated summary on a client. */
	bool IsDeadAnywhere() const { return Model.IsDead() || (RepFlags & 2) != 0; }
	/** Alive but out cold (the server's model, or the replicated summary on a client). */
	bool IsUnconsciousAnywhere() const { return !IsDeadAnywhere() && (!Model.IsConscious() || (RepFlags & 1) == 0); }
	/** 0..~1.5 bleed intensity for drip/puddle FX (authority uses the model; remotes use RepBleedQ). */
	float GetBleed01Anywhere() const;

	/** The last round that hit this person (where, which way, how much energy): what a body that dies does with it as it falls. Replicated, cosmetic. */
	UPROPERTY(Replicated) FVector_NetQuantize RepLastHitLocation = FVector::ZeroVector;
	UPROPERTY(Replicated) FVector_NetQuantizeNormal RepLastHitDirection = FVector::ZeroVector;
	UPROPERTY(Replicated) uint8 RepLastHitEnergyQ = 0;   // joules / 16
	/** Counts hits (wraps at 255): a machine that sees it change plays a flinch. Replicated, cosmetic. */
	UPROPERTY(Replicated) uint8 RepHitSerial = 0;
	/** The region of the last hit (EContactBodyRegion). */
	UPROPERTY(Replicated) uint8 RepLastHitRegion = 0;

	/** Authority. Being thrown against the inside of a vehicle, or into the ground: a blow that is not a bullet. Returns the region hit. */
	EContactBodyRegion ApplyBluntTrauma(const FVector& WorldAt, const FVector& Direction, float EnergyJoules);

private:
	UFUNCTION() void OnRep_Summary();
	void PushToOwner();

	FContactMedicalModel Model;
};
