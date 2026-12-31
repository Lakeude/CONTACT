// CONTACT - ContactSystems: surface materials and a streamed, deterministic, effectively unlimited terrain.
//
// The terrain is a pure function of (seed, x, y): every machine computes identical ground, so nothing about it is replicated.
// Tiles are built around every player (server: for collision; clients: for rendering and collision) and thrown away behind them.
// Near tiles are dense and have collision; far tiles are coarse render-only meshes with skirts to hide LOD cracks.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactTypes.h"
#include "ContactTerrain.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
class UPhysicalMaterial;

namespace ContactMaterials
{
	/** The generated PBR material for a surface (nullptr if the art has not been generated yet). */
	CONTACTSYSTEMS_API UMaterialInterface* ForSurface(EContactSurface Surface);
	CONTACTSYSTEMS_API UMaterialInterface* Terrain();
	CONTACTSYSTEMS_API UPhysicalMaterial* PhysicalFor(EContactSurface Surface);
}

namespace ContactTerrain
{
	/** Ground height in cm at world X, Y (cm). */
	CONTACTSYSTEMS_API double HeightAt(int32 Seed, double X, double Y);
	/** The hills alone, before a massive map levels its bases and grades its roads (and before its relief scaling). */
	CONTACTSYSTEMS_API double HeightRaw(int32 Seed, double X, double Y);
	CONTACTSYSTEMS_API FVector NormalAt(int32 Seed, double X, double Y);
	struct FLayers { float Grass, Soil, Rock; EContactSurface Dominant; };
	CONTACTSYSTEMS_API FLayers LayersAt(int32 Seed, double X, double Y, const FVector& Normal, double Height);
	/** Dig a blast crater into the height field (negative Z). Clients and server share the same carve so collision matches. */
	CONTACTSYSTEMS_API void AddCrater(double X, double Y, double RadiusCm, double DepthCm);
	/** Wipe every blast crater (called at the start of each deploy so the ground comes back intact). */
	CONTACTSYSTEMS_API void ClearCraters();
	/** 0..1 how wet a procedural river channel is at this point (for mud / shallow water layers). */
	CONTACTSYSTEMS_API float RiverWetness(int32 Seed, double X, double Y);
	/** True when a water surface exists at (X, Y) (above or slightly under the bank). OutWaterZ is world Z in cm. */
	CONTACTSYSTEMS_API bool WaterLevelAt(int32 Seed, double X, double Y, double TerrainH, double& OutWaterZ);
	/** Returns water depth (cm, > 0 when submerged) at WorldPos using the world's active terrain streamer, or 0 if dry. */
	CONTACTSYSTEMS_API float GetWaterDepthAt(const UWorld* World, const FVector& WorldPos, double* OutWaterZ = nullptr);
}

UCLASS()
class CONTACTSYSTEMS_API AContactTerrainStreamer : public AActor
{
	GENERATED_BODY()
public:
	AContactTerrainStreamer();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY(EditAnywhere, Category = "Terrain") int32 Seed = 20260612;
	/** Edge of one tile in cm. */
	UPROPERTY(EditAnywhere, Category = "Terrain") float TileSizeCm = 25600.f;
	/** Tiles are drawn out to this distance (cm). */
	UPROPERTY(EditAnywhere, Category = "Terrain") float DrawDistanceCm = 350000.f;
	/** Tiles within this distance of a player get collision (cm). */
	UPROPERTY(EditAnywhere, Category = "Terrain") float CollisionDistanceCm = 70000.f;
	/** Tiles created per tick at most. */
	UPROPERTY(EditAnywhere, Category = "Terrain") int32 TilesPerTick = 3;

	/** Build everything within Radius of Center right now (tests, spawn). Returns the number of tiles built. */
	int32 BuildAround(const FVector& Center, float RadiusCm, bool bWithCollision);
	/** Remesh loaded tiles that overlap a blast so HeightAt craters show up in the mesh and collision. */
	void RebuildNear(const FVector& Center, float RadiusCm);
	/** Clear blast digs and remesh every loaded tile (fresh ground for a new deploy). */
	void ReviveTerrain();
	virtual void BeginPlay() override;
	int32 GetLoadedTileCount() const { return Tiles.Num(); }
	int32 GetCollisionTileCount() const;
	int32 GetTilesBuiltTotal() const { return BuiltTotal; }
	int32 GetTilesDestroyedTotal() const { return DestroyedTotal; }
	bool HasTileAt(const FVector& Location) const;
	/** The ground under this point has collision right now. */
	bool HasCollisionAt(const FVector& Location) const;
	/** True when the world has a streamed terrain and it has no collision under Location yet (something placed there would fall through). False with no terrain at all. */
	static bool AnyTerrainWithoutCollisionAt(const UWorld* World, const FVector& Location);
	/** Server: how far from a vehicle or a start the ground is kept solid, so a parked vehicle never sinks and a spawning player never drops (cm). */
	UPROPERTY(EditAnywhere, Category = "Terrain") float AnchorRadiusCm = 14000.f;
	/** Keep the ground solid under vehicles and starts nobody is near (the massive maps turn this on), and make vehicles wait for it. */
	bool bAnchorUnattended = false;
	static FIntPoint TileOf(const FVector& Location, float TileSizeCm);
	/** Flat start area transforms. */
	TArray<FTransform> GetSpawnTransforms() const;

	/** If false the streamer follows the local view only (clients render, they do not need other players' collision). */
	bool bUseAllPlayers = true;

private:
	struct FTile { TObjectPtr<UProceduralMeshComponent> Mesh; TObjectPtr<UProceduralMeshComponent> WaterMesh; int32 Lod = -1; bool bCollision = false; };
	void CollectViewers(TArray<FVector>& Out) const;
	void CollectAnchors(TArray<FVector>& Out) const;
	static int32 LodForDistance(float DistCm);
	void BuildTile(const FIntPoint& Id, int32 Lod, bool bCollision);
	void DestroyTile(const FIntPoint& Id);

	TMap<FIntPoint, FTile> Tiles;
	int32 BuiltTotal = 0;
	bool bSyncCooking = false;
	int32 DestroyedTotal = 0;
};
