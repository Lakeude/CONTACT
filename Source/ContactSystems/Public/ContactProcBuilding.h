// CONTACT - ContactSystems: seeded procedural buildings. Every Seed yields a different hollow structure
// (foundation, floor, roof, door leaf, window frames/glass). Walls are AContactDestructible cell grids
// so RPG blasts can blow rooms open.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactProcBuilding.generated.h"

class UProceduralMeshComponent;
class UStaticMeshComponent;
class UPrimitiveComponent;
class UPointLightComponent;
class AContactDestructible;

UCLASS()
class CONTACTSYSTEMS_API AContactProcBuilding : public AActor
{
	GENERATED_BODY()

public:
	AContactProcBuilding();

	/** World placement + unique seed. bApartment makes a taller flat-roof block. Returns null if World is null. */
	static AContactProcBuilding* Spawn(UWorld* World, const FTransform& Where, int32 Seed, bool bApartment = false);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact") int32 Seed = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact") bool bApartment = false;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** If HitComp is an intact glass pane on this building, shatter it realistically (returns true if shattered). */
	bool TryShatterComponent(UPrimitiveComponent* HitComp, const FVector& HitPoint, const FVector& HitDir, float SpeedCmS);
	/** Shatter every intact glass pane whose centre is within RadiusCm of Center (blasts). */
	void ShatterNear(const FVector& Center, float RadiusCm);
	/** Authority. Called when one of this building's wall panels loses cells; collapses the roof once enough support is gone. */
	void NotifyWallDamaged(const FVector& BlastCenter);
	/** Rebuilds the interior plaster so holes in the destructible walls show through from inside. */
	void RefreshInteriorLiner();
	/** Triangles in the interior plaster liner (0 when every exterior cell is gone). */
	int32 GetInteriorLinerTriangleCount() const;
	bool OwnsWallPanel(const AContactDestructible* Panel) const;
	/** Opens the same hole in any stacked copy of this wall so the interior face breaks with the exterior. */
	void MirrorWallDamage(AContactDestructible* Source, const FVector& Around, float RadiusCm);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastShatterPane(int32 PaneIdx, FVector_NetQuantize HitPoint, FVector_NetQuantizeNormal HitDir, float SpeedCmS);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastCollapseRoof(FVector_NetQuantize BlastCenter);

private:
	struct FWindowPane
	{
		FVector LocalCenter = FVector::ZeroVector;
		FRotator LocalRot = FRotator::ZeroRotator;
		FVector2D HalfSize = FVector2D::ZeroVector;
		TObjectPtr<UProceduralMeshComponent> Mesh;
		bool bBroken = false;
	};

	void Rebuild();
	void BuildInterior(FRandomStream& Rng, float Hx, float Hy, float Wall, float FloorZ, float StoreyH, int32 Storeys, float DoorW, float DoorH, const TArray<float>& SideWinCenters, float WinW, float WinH, float WinSill, bool bApt);
	void AddGlassPane(const FVector& LocalCenter, const FRotator& LocalRot, float HalfW, float HalfH);
	void ShatterPaneLocal(int32 PaneIdx, const FVector& HitPoint, const FVector& HitDir, float SpeedCmS);
	void CollapseRoofLocal(const FVector& BlastCenter);
	AContactDestructible* SpawnWallPanel(const FTransform& Local, int32 CellsAlong, int32 CellsHigh, float AlongCm, float ThickCm, float HighCm, FName Material, float StrengthJ = -1.f);

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Shell;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> RoofMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> InteriorMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> DecorMesh;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> InteriorLinerMesh;
	FName InteriorWallMaterial = TEXT("Int_WallCream");
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> InteriorLights;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> InteriorProps;
	TArray<FWindowPane> WindowPanes;
	UPROPERTY() TArray<TObjectPtr<AContactDestructible>> WallPanels;
	void BindWallOwners();
	void AdoptLooseWallPanels(float Hx, float Hy);
	void FootprintHalf(float& Hx, float& Hy) const;
	bool PanelInsideFootprint(const AContactDestructible* Panel, float Hx, float Hy) const;
	void ClearWallPanelsInFootprint(float Hx, float Hy);
	FVector2D FootHalf = FVector2D::ZeroVector;
	int32 TotalWallCells = 0;
	FVector2D RoofHalfSize = FVector2D::ZeroVector;
	float RoofBaseZ = 0.f;
	float RoofThickCm = 20.f;
	FName RoofMaterialName = TEXT("Wood");
	bool bRoofCollapsed = false;
	bool bBuilt = false;
	bool bFreshWallSpawn = false;
};
