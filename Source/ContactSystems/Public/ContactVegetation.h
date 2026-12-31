// CONTACT - ContactSystems: procedural vegetation (trees, bushes, rocks) scattered deterministically around the play area.
//
// Everything is plain parametric geometry from FContactMeshKit, merged per 100 m cell into one ProceduralMeshComponent so the
// GPU culls whole cells. Placement is a pure function of (seed, cell): every machine builds identical vegetation, so nothing is
// replicated. Trunks and rocks collide; foliage does not (it would snag every projectile and player).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "ContactMeshKit.h"
#include "ContactVegetation.generated.h"

class UProceduralMeshComponent;

namespace ContactVegetation
{
	enum class EKind : uint8 { Deciduous, Conifer, Bush, Rock, Grass };

	/** Appends one plant/rock to the kit at the given world transform (origin on the ground). Heights are centimetres. */
	CONTACTSYSTEMS_API void AppendInstance(FContactMeshKit& Kit, EKind Kind, const FTransform& At, int32 Seed);
	/** Plants per 100 m x 100 m cell at density 1 (the cell density varies with a slow noise field so there are glades and thickets). */
	CONTACTSYSTEMS_API float CellDensity(int32 Seed, int32 CellX, int32 CellY);
}

enum class EContactFoliageKind : uint8 { Grass, Bush, TreeFoliage };

struct FContactFoliageInstance
{
	FVector LocalPos = FVector::ZeroVector;
	FRotator BaseRot = FRotator::ZeroRotator;
	FVector BaseScale = FVector::OneVector;
	float BendX = 0.f;   // lean toward +X (world), degrees
	float BendY = 0.f;   // lean toward +Y (world), degrees
	float VelX = 0.f;
	float VelY = 0.f;
	uint8 bActive = 0;
};

struct FContactFoliageLayer
{
	static constexpr int32 GridDim = 20;   // 20x20 buckets of 5 m across a 100 m cell
	TObjectPtr<class UHierarchicalInstancedStaticMeshComponent> Hism = nullptr;
	EContactFoliageKind Kind = EContactFoliageKind::Grass;
	TArray<FContactFoliageInstance> Instances;
	TArray<int32> ActiveIndices;
	TArray<int32> Grid[GridDim * GridDim];
	void RebuildGrid();
};

/** One cell of vegetation. */
UCLASS(NotPlaceable)
class CONTACTSYSTEMS_API AContactVegetationCell : public AActor
{
	GENERATED_BODY()
public:
	AContactVegetationCell();
	virtual void Tick(float DeltaSeconds) override;
	/** Remove grass/foliage instances inside a blast radius and keep interaction indices in sync. */
	void BlastClearAt(const FVector& Center, float RadiusCm);
	UPROPERTY(VisibleAnywhere, Category = "Contact") TObjectPtr<UProceduralMeshComponent> Mesh;
	/** Grass HISMs (kept for convenience; driven by FoliageLayers). */
	UPROPERTY() TArray<TObjectPtr<class UHierarchicalInstancedStaticMeshComponent>> GrassHisms;
	/** All bendable foliage HISMs (grass, bushes, ferns, tree canopies). */
	TArray<FContactFoliageLayer> FoliageLayers;
	int32 InstanceCount = 0;
	int32 TriangleCount = 0;           // procedural geometry only
	int32 ImportedInstanceCount = 0;   // instances drawn from imported CC0 meshes (hierarchical instanced meshes, Nanite)
	int64 ImportedSourceTriangles = 0; // source triangle count of those instances before Nanite/culling
	float WindPhase = 0.f;
};

	/** Builds the scenery when play begins (listen/dedicated servers and clients alike; it is deterministic). */
UCLASS()
class CONTACTSYSTEMS_API UContactVegetationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UContactVegetationSubsystem* Get(const UWorld* World);
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Spawns cells covering [InnerCm, OuterCm] from the origin; `Excluded` rejects points (the test range's footprint). Returns the number of plants. */
	/** Cells already built are skipped, so it can be called again from somewhere else (Centre, cm) to grow the wood: at most MaxNewCells new ones per call. */
	int32 Populate(int32 Seed, double InnerCm, double OuterCm, TFunction<double(double, double)> GroundZ, TFunction<bool(double, double)> Excluded, FVector2D Centre = FVector2D::ZeroVector, int32 MaxNewCells = MAX_int32,
		const FVector2D* GrassCentre = nullptr);   // where the grass carpet is laid, when that is not the centre of the woods
	/** Keeps the woods growing around where the local players are, and takes away those they have left far behind (the massive maps). Call every frame. */
	void StreamAround(int32 Seed, const TArray<FVector>& Viewers, double RadiusCm, TFunction<double(double, double)> GroundZ, TFunction<bool(double, double)> Excluded);
	/** Strip grass / small plants near a blast and leave nothing standing in the crater. */
	void BlastClear(const FVector& Center, float RadiusCm);
	int32 GetLiveCellCount() const { return CellActors.Num(); }
	int32 GetPlantCount() const { return PlantCount; }
	/** Triangles of the procedural fall-back plants only (imported plants are counted by GetImportedInstanceCount / GetImportedSourceTriangles). */
	int32 GetTriangleCount() const { return TriCount; }
	int32 GetImportedInstanceCount() const { return ImportedCount; }
	int64 GetImportedSourceTriangles() const { return ImportedTris; }
	/** Disable to force the procedural plants (tests of the fall-back path). */
	bool bUseImportedModels = true;

private:
	UPROPERTY() TArray<TObjectPtr<AContactVegetationCell>> Cells;
	TSet<FIntPoint> BuiltKeys;                                    // every cell that has been decided (built, or found empty)
	TMap<FIntPoint, TWeakObjectPtr<AContactVegetationCell>> CellActors;
public:
	bool bStreaming = false;
	int32 StreamSeed = 0;
	TFunction<double(double, double)> StreamGround;
	TFunction<bool(double, double)> StreamExcluded;
private:
	int32 PlantCount = 0;
	int32 TriCount = 0;
	int32 ImportedCount = 0;
	int64 ImportedTris = 0;
};
