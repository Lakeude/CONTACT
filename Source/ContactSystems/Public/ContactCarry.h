// CONTACT - ContactSystems: carrying and dragging casualties.
//
// A casualty is a person who cannot move themselves: dead, out cold, or (on the TEST map) a downed dummy. A conscious soldier standing next to one can
// take hold of them and either DRAG them (hold the harness and haul; the casualty trails behind on the ground) or lift them over the SHOULDERS
// (slower to get going, but the body is off the ground). Either way you are slow, cannot sprint, climb or fire, and your rifle is out of your hands.
//
// The server owns it: it validates, moves the casualty's capsule, slows the carrier. Every machine then poses its own ragdoll: the casualty's
// body is pulled toward the carrier's hands by a spring (UContactSoldierBodyComponent::SetPull) and the carrier's hands are put on the casualty.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactActionPose.h"
#include "ContactCarry.generated.h"

class AContactSoldier;

UENUM()
enum class EContactCarryMode : uint8
{
	None = 0,
	Drag = 1,
	Shoulder = 2,
};

namespace ContactCarry
{
	/** Metres-scale tuning: how far you can reach to take hold, how fast you go, how far behind a dragged body trails. */
	inline constexpr float ReachCm = 190.f;
	inline constexpr float DragSpeedScale = 0.45f;
	inline constexpr float ShoulderSpeedScale = 0.60f;
	inline constexpr float DragTrailCm = 115.f;
	/** Largest stance in which a person can take hold (standing or crouching; not kneeling or prone). */
	inline constexpr float MaxCarrierStance = 1.2f;

	/** Dead, out cold, or a downed test dummy: somebody who cannot move themselves. */
	CONTACTSYSTEMS_API bool IsCasualty(const AActor* Actor);
	/** The nearest casualty within reach of Carrier that nobody holds, or null. */
	CONTACTSYSTEMS_API AActor* FindCasualtyNear(const AContactSoldier* Carrier, float InReachCm = 190.f);
	CONTACTSYSTEMS_API const TCHAR* ModeName(EContactCarryMode Mode);
}

UCLASS(ClassGroup = (Contact), meta = (BlueprintSpawnableComponent))
class CONTACTSYSTEMS_API UContactCarryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UContactCarryComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Owner's call: pick up the nearest casualty (drag, or shoulder carry), or let go of the one in hand. Goes to the server. */
	void RequestToggle(bool bShoulder);
	/** Authority. Takes hold of a casualty. False (with the reason in OutWhy) when the pick-up is refused. */
	bool TryPickUp(AActor* Casualty, EContactCarryMode Mode, FString* OutWhy = nullptr);
	/** Authority. Lets go. The casualty stays where they are. */
	void Drop();

	bool IsCarrying() const { return Carried != nullptr && Mode != EContactCarryMode::None; }
	AActor* GetCarried() const { return Carried; }
	EContactCarryMode GetMode() const { return Mode; }
	/** Who holds this casualty, if anybody (any machine that knows both). */
	static UContactCarryComponent* FindHolder(const AActor* Casualty);

	/** The carrier's pose while hauling (hands on the casualty, trunk leaned). Replaces ActionPose when nothing else is going on. */
	void BuildPose(FContactActionPose& Out) const;

	/** Where a dragged body's far side lies relative to the carrier (unit, horizontal; from carrier to casualty). */
	FVector GetTrailDirection() const { return TrailDir; }

	UFUNCTION(Server, Reliable) void ServerToggle(bool bShoulder);
	UFUNCTION() void OnRep_Carry();

private:
	AContactSoldier* GetSoldier() const;
	void ServerStep(float DeltaTime);
	void PoseCasualty(AActor* Casualty, float DeltaTime);
	void Release(AActor* Casualty);
	void Hold(AActor* Casualty, bool bOn);

	UPROPERTY(ReplicatedUsing = OnRep_Carry) TObjectPtr<AActor> Carried;
	UPROPERTY(ReplicatedUsing = OnRep_Carry) EContactCarryMode Mode = EContactCarryMode::None;
	FVector TrailDir = FVector(-1.0, 0.0, 0.0);
	float Blend = 0.f;
	TWeakObjectPtr<AActor> LastCasualty;
};
