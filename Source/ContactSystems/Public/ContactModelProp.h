// CONTACT - ContactSystems: a static decoration actor built from an imported model (buildings, barriers, crates, towers...).
// Spawned identically on every machine by level/game-mode code (no replication), like the test range.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactModels.h"
#include "ContactModelProp.generated.h"

UCLASS()
class CONTACTSYSTEMS_API AContactModelProp : public AActor
{
	GENERATED_BODY()

public:
	AContactModelProp();

	/** Slug of the model (see Tools/Assets/models.json). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_Slug, Category = "Contact|Model")
	FString ModelSlug;

	/** Block movement and bullets. Off for tiny props that the player should step through. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Contact|Model")
	bool bBlocks = true;

	const FContactModelInstance& GetInstance() const { return Instance; }
	int32 GetTriangleCount() const { return Instance.TriangleCount; }

	/** Spawn helper. Use it before BeginPlay finishes; it builds the model immediately. */
	static AContactModelProp* Create(UWorld* World, const FString& Slug, const FTransform& Where, bool bBlocksPlayers = true);

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION() void OnRep_Slug();
	void Build();

	FContactModelInstance Instance;
	bool bBuilt = false;
};
