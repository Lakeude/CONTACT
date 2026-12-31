// CONTACT - ContactSystems: throwable grenades (frag, smoke, flash).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactGrenade.generated.h"

class USphereComponent;
class UProjectileMovementComponent;
class UStaticMeshComponent;

UENUM()
enum class EContactGrenadeKind : uint8
{
	Frag = 0,
	Smoke = 1,
	Flash = 2,
	Count UMETA(Hidden)
};

UCLASS()
class CONTACTSYSTEMS_API AContactGrenade : public AActor
{
	GENERATED_BODY()

public:
	AContactGrenade();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> Collision;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProjectileMovementComponent> Movement;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(Replicated) EContactGrenadeKind Kind = EContactGrenadeKind::Frag;
	UPROPERTY(Replicated) float FuseSeconds = 3.2f;

	/** Authority: spawn, throw, arm fuse. */
	static AContactGrenade* Throw(UWorld* World, AActor* InstigatorActor, EContactGrenadeKind InKind, const FVector& Start, const FVector& VelocityCmS, float InFuseSeconds = 3.2f);

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifeProps) const override;

private:
	FTimerHandle FuseTimer;
	float SmokeEmitAccum = 0.f;
	float SmokeSecondsLeft = 0.f;
	bool bArmed = false;
	bool bSmoking = false;

	void Arm();
	void Detonate();
	virtual void Tick(float DeltaSeconds) override;
};
