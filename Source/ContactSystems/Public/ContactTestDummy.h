// CONTACT - ContactSystems: the TEST map's pedestrians.
//
// CONTACT has no AI combatants (spec section 002) and this class does not change that: a dummy is an UNARMED NON-COMBATANT that exists only
// so the camera pipeline (face blur, lens, compression), the third-person body and the animation can be tested on people who are not you.
//   - It does not implement IContactCombatant, carries ContactParticipation::NoncombatTag, holds no weapon and has no radio, medical or loadout
//     component. It never counts as a player or a combatant in the population report. It has no health either: any round that hits it knocks it
//     down (a physics ragdoll, so the body and the camera can be tested on a body that falls) and it stands up where it began ten seconds later.
//   - It refuses to exist anywhere except a level whose AContactMapScenery is the TEST layout: spawn it in any other map and it destroys itself.
//   - It does not think. It stands, crouches, or walks a fixed back-and-forth line; there is no perception, target or decision code.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "ContactTestDummy.generated.h"

class UStaticMeshComponent;
class UContactSoldierBodyComponent;
class UProceduralMeshComponent;

UENUM()
enum class EContactDummyBehaviour : uint8
{
	Stand,
	Crouch,
	Walk,
	Jog,
};

UCLASS()
class CONTACTSYSTEMS_API AContactTestDummy : public ACharacter
{
	GENERATED_BODY()

public:
	AContactTestDummy(const FObjectInitializer& ObjectInitializer);

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** What it does, which uniform it wears and how far it paces. Set by the spawner before BeginPlay. */
	UPROPERTY(Replicated) EContactDummyBehaviour Behaviour = EContactDummyBehaviour::Stand;
	UPROPERTY(ReplicatedUsing = OnRep_Faction) uint8 FactionIndex = 0;
	float PatrolHalfLengthCm = 900.f;

	/** The head marker the face-blur pass reads (same construction as a player's). */
	UPROPERTY(VisibleAnywhere, Category = "Contact") TObjectPtr<UStaticMeshComponent> FaceMarker;
	UPROPERTY(VisibleAnywhere, Category = "Contact") TObjectPtr<UContactSoldierBodyComponent> SoldierBody;

	/** True when this world is allowed to hold dummies (the TEST layout). */
	static bool WorldAllowsDummies(const UWorld* World);

	/** Server: a round hit it. It goes limp (or, if it is already down, is shoved). Cosmetic only; nothing here is damage. */
	void ReceiveBulletHit(const FVector& Location, const FVector& Direction, float EnergyJoules);
	bool IsDown() const { return bDown; }
	/** Server: somebody is carrying or dragging this downed dummy: it does not stand up while held. */
	void SetHeld(bool bHeldNow) { bHeld = bHeldNow; }
	bool IsHeld() const { return bHeld; }
	static constexpr float StandUpAfterSeconds = 10.f;

	static AContactTestDummy* Spawn(UWorld* World, const FVector& GroundLocation, float YawDeg, EContactDummyBehaviour Behaviour, int32 Faction);

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION() void OnRep_Faction();
	UFUNCTION() void OnRep_Down();
	UFUNCTION(NetMulticast, Unreliable) void MulticastShove(FVector_NetQuantize Location, FVector_NetQuantize Impulse);
	void StandUp();

	UPROPERTY(ReplicatedUsing = OnRep_Down) bool bDown = false;
	UPROPERTY(Replicated) FVector_NetQuantize DownLocation = FVector::ZeroVector;
	UPROPERTY(Replicated) FVector_NetQuantizeNormal DownDirection = FVector::ZeroVector;
	UPROPERTY(Replicated) uint8 DownEnergyQ = 0;   // joules / 16
	FTimerHandle StandTimer;
	bool bHeld = false;
	FVector HomeLocation = FVector::ZeroVector;
	FRotator HomeRotation = FRotator::ZeroRotator;
	void DriveAnimation(float DeltaSeconds);

	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> WornGear;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> FlagStripes;
	FVector PatrolOrigin = FVector::ZeroVector;
	FVector PatrolDir = FVector::ForwardVector;
	float PatrolSign = 1.f;
	float PauseLeft = 0.f;
	FVector LastLocation = FVector::ZeroVector;
	float SmoothedSpeed = 0.f;
	float StanceLevel = 0.f;
};
