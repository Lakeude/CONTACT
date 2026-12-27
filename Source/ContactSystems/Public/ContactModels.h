// CONTACT - ContactSystems: loader for imported (CC0, see Docs/ASSETS.md) multi-part models.
//
// Models arrive as /Game/Imported/<Name>/<slug>/StaticMeshes/* plus a sidecar /Content/Models/<slug>.json written by
// ExternalAssets/tools/convert.mjs. The converter bakes every mesh into the model frame (X forward, Y right, Z up, centimetres
// after import) and records the pivot of every group node (wheel axles, door hinges, rotor hubs, ...). This loader rebuilds the
// hierarchy as scene components so parts can be rotated about their real pivots without any per-model hand placement.
#pragma once

#include "CoreMinimal.h"
#include "ContactTypes.h"

class AActor;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

struct CONTACTSYSTEMS_API FContactModelNode
{
	FName Name;
	FName Parent;
	FName Mesh;               // NAME_None for pure pivot/group/marker nodes
	FVector PivotCm = FVector::ZeroVector;
	FVector BoundsMinCm = FVector::ZeroVector;
	FVector BoundsMaxCm = FVector::ZeroVector;
};

struct CONTACTSYSTEMS_API FContactModelDef
{
	FString Slug;
	TArray<FContactModelNode> Nodes;
	int32 MeshCount = 0;

	bool IsValid() const { return Nodes.Num() > 0; }
	const FContactModelNode* Find(FName Name) const;
	/** Union of all mesh bounds, model frame, cm. */
	FBox Bounds() const;
};

struct CONTACTSYSTEMS_API FContactModelInstance
{
	USceneComponent* Root = nullptr;
	TMap<FName, USceneComponent*> Pivots;   // every node of the model, by node name
	TArray<UStaticMeshComponent*> Meshes;
	int32 TriangleCount = 0;
	int32 MissingMeshes = 0;

	USceneComponent* Pivot(FName Name) const { USceneComponent* const* P = Pivots.Find(Name); return P ? *P : nullptr; }
	/** World location of a marker node (e.g. "muzzle", "grip_offhand", "seat_driver"); ok=false when the model has no such node. */
	FVector MarkerWorld(FName Name, bool* bOk = nullptr) const;
	/** Rotates a node about its own pivot. */
	void SetPivotRotation(FName Name, const FRotator& Relative) const;
};

namespace ContactAssets
{
	CONTACTSYSTEMS_API const FContactModelDef& GetDef(const FString& Slug);
	CONTACTSYSTEMS_API FString PascalCase(const FString& Slug);
	CONTACTSYSTEMS_API UStaticMesh* LoadMesh(const FString& Slug, FName MeshName, int32 MeshCountInModel);

	/** True when this model has been fetched and imported (its sidecar is present and its first mesh loads). */
	CONTACTSYSTEMS_API bool HasModel(const FString& Slug);

	enum class ECollision : uint8 { None, Query, Block };

	/** What a model is made of, for footsteps, bullet impacts and penetration (Default when it is not one thing). */
	CONTACTSYSTEMS_API EContactSurface SurfaceFor(const FString& Slug);

	/**
	 * Creates components for the whole model under AttachTo. The model's own origin (its ground contact for buildings and props)
	 * is the AttachTo origin. Only call with a non-null Owner that is registered or about to be.
	 */
	CONTACTSYSTEMS_API FContactModelInstance Spawn(AActor* Owner, USceneComponent* AttachTo, const FString& Slug, ECollision Collision = ECollision::None, bool bCastShadow = true);
}
