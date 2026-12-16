// CONTACT - ContactSystems: persistent visual damage on the world (bullet holes, blast scorch).
//
// Cosmetic only: every machine that hears a shot or sees a blast marker draws the marks. They are pooled deferred
// decals so they project onto terrain, vehicles, buildings and any other mesh that receives decals.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ContactTypes.h"
#include "ContactDamage.generated.h"

UCLASS()
class CONTACTSYSTEMS_API UContactDamageSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UContactDamageSubsystem* Get(const UWorld* World);
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

	/** A bullet or pellet striking a surface. Strength 0..1 scales size. */
	void BulletMark(const FVector& Where, const FVector& Normal, EContactSurface Surface, float Strength = 0.7f);
	/** A blast scar on the ground / walls around Center. */
	void Scorch(const FVector& Center, float RadiusCm);
	/** Clears every mark (tests). */
	void Clear();
	int32 NumMarks() const { return Live; }

private:
	enum class EMark : uint8 { Hole, Scorch };

	struct FMark
	{
		TObjectPtr<class UDecalComponent> Decal;
		float Age = 0.f;
		bool bAlive = false;
	};

	void Ensure();
	void SpawnMark(EMark Kind, const FVector& Where, const FVector& Normal, float SizeCm, float LifeS);
	UMaterialInterface* MaterialFor(EMark Kind);

	UPROPERTY() TObjectPtr<AActor> Holder;
	UPROPERTY() TObjectPtr<UMaterialInterface> HoleMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> ScorchMat;
	TArray<FMark> Pool;
	int32 Cursor = 0;
	int32 Live = 0;
	bool bReady = false;
	static constexpr int32 MaxMarks = 256;
};
