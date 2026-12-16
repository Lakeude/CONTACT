// CONTACT - ContactSystems: seeded procedural buildings. Every Seed yields a different hollow structure
// (floor, roof, door, windows). Walls are AContactDestructible cell grids so RPG blasts can blow rooms open.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactProcBuilding.generated.h"

class UProceduralMeshComponent;
class AContactDestructible;

UCLASS()
class CONTACTSYSTEMS_API AContactProcBuilding : public AActor
{
	GENERATED_BODY()

public:
	AContactProcBuilding();

	/** World placement + unique seed. Returns null if World is null. */
	static AContactProcBuilding* Spawn(UWorld* World, const FTransform& Where, int32 Seed);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact") int32 Seed = 1;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	void Rebuild();
	AContactDestructible* SpawnWallPanel(const FTransform& Local, int32 CellsAlong, int32 CellsHigh, float AlongCm, float ThickCm, float HighCm, FName Material);

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Shell;
	bool bBuilt = false;
};
