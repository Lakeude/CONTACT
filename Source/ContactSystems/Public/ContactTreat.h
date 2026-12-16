// CONTACT - ContactSystems: treating a casualty (or yourself).
//
// A medic (anybody, but a Medic is quicker) kneels by somebody who is hurt and works through what the medical model says is next: a tourniquet on a
// bleeding limb, a pressure dressing on a bleeding wound, morphine for real pain. Each step takes real seconds and fills a progress bar; moving away,
// being knocked out, or the patient being taken away stops it. Once the bleeding is down to what a hospital can handle the person is STABILISED,
// and only then may a casualty be loaded into a vehicle (see AContactVehicle::TryLoadCasualty).
//
// The server owns it (it changes the patient's medical model); the progress is replicated so the bar shows on the treater's screen.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactMedical.h"
#include "ContactTreat.generated.h"

class AContactSoldier;

namespace ContactTreat
{
	inline constexpr float ReachCm = 190.f;
	inline constexpr float TourniquetSeconds = 5.f;
	inline constexpr float DressingSeconds = 8.f;
	inline constexpr float MorphineSeconds = 3.f;
	/** Working on yourself is clumsy; a trained medic is quick. */
	inline constexpr float SelfFactor = 1.6f;
	inline constexpr float MedicFactor = 0.6f;
	/** The treater must stay put: above this horizontal speed the work stops. */
	inline constexpr float MaxMoveCmS = 70.f;

	CONTACTSYSTEMS_API float Duration(EContactTreatment Kind, bool bSelf, bool bMedic);
	CONTACTSYSTEMS_API const TCHAR* Name(EContactTreatment Kind);
	/** "tourniquet on the left leg" */
	CONTACTSYSTEMS_API FString Describe(EContactTreatment Kind, EContactBodyRegion Region);
	/** Does the treatment to the model (the tourniquet goes on, the wound is packed, the morphine goes in). False when it had no effect. */
	CONTACTSYSTEMS_API bool Apply(FContactMedicalModel& Model, EContactTreatment Kind, EContactBodyRegion Region);
	/** Somebody (not the treater) within reach who is alive and has something to treat. Unconscious ones first, then the worst bleeder. */
	CONTACTSYSTEMS_API AContactSoldier* FindPatientNear(const AContactSoldier* Treater, float InReachCm = 190.f);
}

UCLASS(ClassGroup = (Contact), meta = (BlueprintSpawnableComponent))
class CONTACTSYSTEMS_API UContactTreatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UContactTreatComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Owner's call: start treating the nearest patient (or yourself when nobody else needs it), or stop. Goes to the server. */
	void RequestToggle();
	UFUNCTION(Server, Reliable) void ServerToggle();

	/** Authority. Starts work on Patient (the owner itself = self-aid). False, with the reason, when refused. */
	bool TryBegin(AContactSoldier* Patient, FString* OutWhy = nullptr);
	/** Authority. Stops. */
	void Cancel(const TCHAR* Why = nullptr);

	bool IsTreating() const { return static_cast<EContactTreatment>(RepKind) != EContactTreatment::None; }
	EContactTreatment GetKind() const { return static_cast<EContactTreatment>(RepKind); }
	EContactBodyRegion GetRegion() const { return static_cast<EContactBodyRegion>(RepRegion); }
	/** 0..1 of the current step. */
	float GetProgress() const { return RepProgressQ / 255.f; }
	AActor* GetPatient() const { return RepPatient; }
	bool IsSelfAid() const { return IsTreating() && RepPatient == GetOwner(); }

private:
	AContactSoldier* GetSoldier() const;
	bool NextStep(AContactSoldier* Patient);

	UPROPERTY(Replicated) uint8 RepKind = 0;
	UPROPERTY(Replicated) uint8 RepRegion = 0;
	UPROPERTY(Replicated) uint8 RepProgressQ = 0;
	UPROPERTY(Replicated) TObjectPtr<AActor> RepPatient;
	float Progress = 0.f;     // seconds into the step
	float StepSeconds = 1.f;
};
