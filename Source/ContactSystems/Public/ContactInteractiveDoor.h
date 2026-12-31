// CONTACT - ContactSystems: hinged building door. Toggle with F when standing next to it,
// or breach with a shotgun / high-energy shots / blasts (real hinge swing-bounce & Chaos rip-off physics).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactInteractiveDoor.generated.h"

class UProceduralMeshComponent;
class USceneComponent;

UCLASS()
class CONTACTSYSTEMS_API AContactInteractiveDoor : public AActor
{
	GENERATED_BODY()

public:
	AContactInteractiveDoor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;

	/** Authority: spawn a wood door leaf at the hinge (world transform). Leaf extends +Y from the hinge. */
	static AContactInteractiveDoor* Spawn(UWorld* World, const FTransform& HingeWorld, float LeafWidthCm, float LeafHeightCm, float LeafThickCm = 5.f, AActor* Owner = nullptr);

	/** How far (cm) a player may be from the door handle and still toggle it. */
	static constexpr float ReachCm = 180.f;

	/** Nearest door the character can reach, or null. */
	static AContactInteractiveDoor* FindNearest(const UWorld* World, const FVector& From, float MaxDistCm = ReachCm);

	/** Authority: flip open/closed. */
	void ServerToggle();
	bool IsOpen() const { return bOpen; }
	bool IsDetached() const { return bDetached; }
	FVector GetHandleLocation() const;

	/** Authority: apply a bullet or shotgun pellet hit. Returns true if the door was just ripped off its hinges. */
	bool ApplyShotImpact(const FVector& HitPoint, const FVector& HitDir, float EnergyJ, bool bShotgun);
	/** Authority: blast wave from an explosion (RPG / grenade). */
	void ApplyBlast(const FVector& Center, float RadiusCm, float EnergyJ);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastKick(FVector_NetQuantize HitPoint, FVector_NetQuantizeNormal HitDir, float KickAngularVelDegS, float BurstEnergyJ, bool bShotgun);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastDetach(FVector_NetQuantize HitPoint, FVector_NetQuantizeNormal HitDir, float BurstEnergyJ);

private:
	UFUNCTION() void OnRep_Open();
	UFUNCTION() void OnRep_Detached();
	void RebuildLeaf();
	void ApplyYawDeg(float YawDeg);
	void FlushPendingBurst();
	void DetachLocal(const FVector& HitPoint, const FVector& HitDir, float BurstEnergyJ, bool bSpawnPhysicsSlab);

	UPROPERTY() TObjectPtr<USceneComponent> Hinge;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Leaf;

	UPROPERTY(ReplicatedUsing = OnRep_Open) bool bOpen = false;
	UPROPERTY(ReplicatedUsing = OnRep_Detached) bool bDetached = false;
	UPROPERTY(Replicated) float LeafW = 100.f;
	UPROPERTY(Replicated) float LeafH = 210.f;
	UPROPERTY(Replicated) float LeafT = 5.f;

	float ClosedYaw = 0.f;
	float OpenYaw = -95.f;
	float CurrentYawDeg = 0.f;
	float TargetYawDeg = 0.f;
	bool bFreeSwinging = false;
	float AngularVelDegS = 0.f;

	// Breach damage accumulators (authority).
	float LockDamage = 0.f;
	float HingeDamage = 0.f;
	float TotalDamage = 0.f;

	// Single-frame pellet burst batching so a multi-pellet shotgun blast emits one unified impulse & splinter burst.
	bool bHasPendingBurst = false;
	bool bPendingShotgun = false;
	bool bPendingDetach = false;
	float PendingEnergyJ = 0.f;
	FVector PendingWeightedPoint = FVector::ZeroVector;
	FVector PendingWeightedDir = FVector::ZeroVector;
};
