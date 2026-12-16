// CONTACT - CoreGame / development test range

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactTypes.h"
#include "ContactTestRange.generated.h"

class UStaticMeshComponent;
class UPhysicalMaterial;
class UMaterialInterface;

/**
 * Deterministic procedural test range: surface pads, slopes, stairs, step-over walls, a crawl-under table, a doorway building.
 * It is a Phase 1 instrument for the movement/camera systems, NOT the game world (the real world is Phase 4).
 *
 * It is built identically on every machine from the actor's transform, so it can live in the map and needs no replication.
 */
UCLASS()
class CONTACT_API AContactTestRange : public AActor
{
	GENERATED_BODY()

public:
	AContactTestRange();

	virtual void PostInitializeComponents() override;

	UPROPERTY(EditAnywhere, Category = "Contact")
	bool bBuildLighting = true;

	/** Where players enter the range. */
	static TArray<FTransform> GetSpawnTransforms(const FTransform& RangeTransform);

private:
	UStaticMeshComponent* AddBox(const FName& Name, const FVector& Center, const FVector& Size, const FRotator& Rotation, EContactSurface Surface, const FLinearColor& Color);
	UPhysicalMaterial* GetOrCreatePhysicalMaterial(EContactSurface Surface);
	void BuildGeometry();
	void BuildLighting();

	UPROPERTY(Transient) TMap<EContactSurface, TObjectPtr<UPhysicalMaterial>> PhysicalMaterials;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> BaseMaterial;
};
