// CONTACT - ContactSystems: destruction.
//
// A destructible structure is a grid of cells (bricks / blocks). Each cell has its own strength in joules. Bullets chip
// cells, explosions destroy everything within a radius that its overpressure can beat, and anything that is no longer
// connected to the ground through neighbouring cells collapses. The server owns the damage; the set of surviving cells is a
// replicated bitmask, so every client rebuilds the same mesh (and the same collision) from it. Debris pieces are cosmetic
// physics bodies spawned locally on each machine.
//
// This is a cell-based model (the finest detail is one cell), not fracture of arbitrary geometry.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactDestruction.generated.h"

class UProceduralMeshComponent;

UCLASS()
class CONTACTSYSTEMS_API AContactDestructible : public AActor
{
	GENERATED_BODY()

public:
	AContactDestructible();
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Mesh;

	/** Cells along local X (width), Y (thickness) and Z (height). Set before BeginPlay (SpawnActorDeferred) or leave the defaults. */
	UPROPERTY(EditAnywhere, Replicated, Category = "Contact") FIntVector Grid = FIntVector(12, 1, 8);
	/** Size of one cell in centimetres. */
	UPROPERTY(EditAnywhere, Replicated, Category = "Contact") FVector CellCm = FVector(50.f, 30.f, 25.f);
	/** Energy a cell absorbs before it is destroyed (joules). A rifle round carries ~1.7 kJ. */
	UPROPERTY(EditAnywhere, Category = "Contact") float CellStrengthJ = 6000.f;
	UPROPERTY(EditAnywhere, Category = "Contact") FName MaterialName = TEXT("Obj_Brick");

	/** Authority. A projectile (or anything else) struck the point travelling along Direction. Returns the number of cells destroyed. */
	int32 ApplyImpact(const FVector& WorldPoint, const FVector& Direction, float EnergyJ);
	/** Authority. Explosion damage uses Hopkinson–Cranz scaled distance plus face-on coupling; nothing beyond RadiusCm is touched. Returns cells destroyed (including collapse). */
	int32 ApplyBlast(const FVector& WorldCenter, float RadiusCm, float EnergyJ);
	/** Authority. Destroys living cells whose centres lie within RadiusCm of WorldPoint. Does not notify the building. */
	int32 BreakCellsNear(const FVector& WorldPoint, float RadiusCm);

	int32 GetCellCount() const { return Grid.X * Grid.Y * Grid.Z; }
	int32 GetAliveCount() const;
	bool IsCellAlive(int32 Index) const;
	bool IsCellAlive(int32 X, int32 Y, int32 Z) const;
	int32 CellIndex(int32 X, int32 Y, int32 Z) const { return X + Grid.X * (Y + Grid.Y * Z); }
	FVector CellCenterWorld(int32 X, int32 Y, int32 Z) const;
	int32 GetDebrisSpawned() const { return DebrisSpawned; }
	int32 GetCollapsedCount() const { return CollapsedTotal; }
	/** Server and clients: the number of triangles currently in the visible mesh. */
	int32 GetTriangleCount() const;

	/** Bit i of the mask is cell i (server writes it; clients read it). Public so tests can read what the network would carry. */
	UPROPERTY(ReplicatedUsing = OnRep_Alive) TArray<uint8> AliveBits;

private:
	UFUNCTION() void OnRep_Alive();
	UFUNCTION(NetMulticast, Unreliable) void MulticastDebris(const TArray<FVector_NetQuantize>& Positions, FVector_NetQuantize Impulse);

	void InitialiseCells();
	void RebuildMesh();
	int32 FindCell(const FVector& WorldPoint, const FVector& Direction) const;
	void KillCells(const TArray<int32>& Cells, const FVector& DebrisImpulse, int32& OutDestroyed);
	void CollapseUnsupported(const FVector& Impulse, int32& OutDestroyed);
	void SpawnDebris(const TArray<FVector_NetQuantize>& Positions, const FVector& Impulse);
	void SetAlive(int32 Index, bool bAlive);

	TArray<float> Strength;     // remaining joules per cell (server only)
	bool bInitialised = false;
	int32 DebrisSpawned = 0;
	int32 CollapsedTotal = 0;
};

/** A short-lived replicated actor: tells every client an explosion happened here (bang and flash). */
UCLASS()
class CONTACTSYSTEMS_API AContactBlastMarker : public AActor
{
	GENERATED_BODY()
public:
	AContactBlastMarker();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	UPROPERTY(Replicated) float EnergyJ = 0.f;
	/** 0 = no ground crater/dirt burst (e.g. RPG hitting a house first), 0..1 = scaled scuff, 1 = full crater. */
	UPROPERTY(Replicated) float GroundDamageScale = 1.f;
	UPROPERTY() TObjectPtr<class UPointLightComponent> Light;
	float Age = 0.f;
	bool bFxPlayed = false;
};

/** Explosions: damage to structures, wounds to people, a bang to hear. */
namespace ContactExplosion
{
	struct FResult
	{
		int32 CellsDestroyed = 0;
		int32 PeopleWounded = 0;
		int32 StructuresHit = 0;
	};
	/** Authority only. EnergyJ is the TNT-equivalent energy (1 kg TNT = 4.184 MJ). */
	CONTACTSYSTEMS_API FResult Detonate(UWorld* World, const FVector& Center, float EnergyJ, AActor* Instigator = nullptr, float GroundDamageScale = 1.f);
	/** The distance (cm) at which an explosion of this energy is still able to damage a structure cell. */
	CONTACTSYSTEMS_API float StructuralRadiusCm(float EnergyJ);
	/** Client/listen visual: crater bowl in the ground plus flying dirt / grass / rubble chunks. */
	CONTACTSYSTEMS_API void SpawnGroundBurst(UWorld* World, const FVector& Center, float EnergyJ, float GroundDamageScale = 1.f);
	/** Spawns tumbling jagged translucent glass shards bursting radially from HitPoint on a shattered window pane. */
	CONTACTSYSTEMS_API void SpawnGlassShards(UWorld* World, const FVector& PaneCenter, const FRotator& PaneRot, float HalfW, float HalfH, const FVector& HitPoint, const FVector& HitDir, float SpeedCmS);
	/** Spawns tumbling jagged wood splinters (and optional metal hinge bits) for shotgun door breaching. */
	CONTACTSYSTEMS_API void SpawnWoodSplinters(UWorld* World, const FVector& At, const FVector& Dir, int32 Count, float SpeedCmS, bool bIncludeMetalBits = false);
	/** Spawns a full Chaos physics rigid-body door slab ripped off its hinges with impulse applied at HitPoint. */
	CONTACTSYSTEMS_API void SpawnBreachedDoor(UWorld* World, const FTransform& LeafWorld, float LeafW, float LeafH, float LeafT, const FVector& HitPoint, const FVector& HitDir, float EnergyJ);
	/** Spawns heavy tumbling physics slabs and wood/masonry debris when a damaged building's roof collapses. */
	CONTACTSYSTEMS_API void SpawnRoofCollapse(UWorld* World, const FTransform& BuildingWorld, const FVector2D& HalfSizeCm, float RoofBaseZ, float RoofThickCm, FName RoofMat, const FVector& BlastCenter, int32 Seed);
}
