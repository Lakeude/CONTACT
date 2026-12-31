// CONTACT - ContactSystems: logistics. Main bases hold ammo, fuel, medical supplies and repair parts. Supply vehicles and
// helicopters load there and carry the supplies to forward positions (FOBs), where squads spend them on field construction,
// refuelling, repairs, treatment and ammunition.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactLogistics.generated.h"

class AContactSoldier;
class AContactVehicle;
class AContactBuiltPiece;
class UProceduralMeshComponent;

UENUM()
enum class EContactSupply : uint8
{
	Ammo = 0,
	Fuel = 1,
	Medical = 2,
	Parts = 3,
	Count = 4
};

UENUM()
enum class EContactSupplyAction : uint8
{
	LoadAmmo,
	LoadFuel,
	LoadMedical,
	LoadParts,
	UnloadToForward,
	Refuel,
	Repair,
	TakeMedical,
	TakeParts
};

namespace ContactLogistics
{
	CONTACTSYSTEMS_API const TCHAR* SupplyName(EContactSupply Kind);
	/** How much of each supply a vehicle can carry. */
	CONTACTSYSTEMS_API int32 VehicleCapacity(const AContactVehicle* Vehicle, EContactSupply Kind);
	CONTACTSYSTEMS_API int32 GetCargo(const AContactVehicle* Vehicle, EContactSupply Kind);
	CONTACTSYSTEMS_API void SetCargo(AContactVehicle* Vehicle, EContactSupply Kind, int32 Amount);

	/** The nearest supply store of this side within Reach of Where. ForwardOnly skips the main bases. */
	CONTACTSYSTEMS_API AContactSupplyDepot* FindDepot(const UWorld* World, const FVector& Where, int32 Side, float Reach, bool bForwardOnly = false);

	/** Authority. Places the main-base supply depots of a massive map. */
	CONTACTSYSTEMS_API void SpawnMainBases(UWorld* World, FName Layout);

	/**
	 * Authority. Pays for a construction from, in order: the builder's carried construction supplies, a friendly vehicle within reach,
	 * or a friendly supply store within reach. Returns false and changes nothing when the supplies are not there.
	 */
	CONTACTSYSTEMS_API bool PayForConstruction(AContactSoldier* Builder, const FVector& Where, int32 Parts, int32 Ammo, FString& OutWhy);

	/** Authority. Uses one medical supply for a treatment: carried supplies first, then a friendly store or vehicle nearby. */
	CONTACTSYSTEMS_API bool ConsumeMedical(AContactSoldier* Treater);
	/** Whether a treatment could draw a medical supply from the soldier, a nearby store, a vehicle or a first-aid kit. */
	CONTACTSYSTEMS_API bool HasMedicalAvailable(const AContactSoldier* Treater);

	/** A built forward spawn for this player: the squad's rally point first, then a forward operating base of the side. */
	CONTACTSYSTEMS_API bool FindBuiltSpawn(const UWorld* World, const AController* Player, int32 Side, FVector& OutWhere, FString* OutWhy = nullptr);

	inline constexpr float DepotReachCm = 2500.f;
	/** Loading happens anywhere on the main base, where its vehicles and helicopters are parked. */
	inline constexpr float MainBaseReachCm = 18000.f;
	inline constexpr float VehicleSupplyReachCm = 1500.f;
	inline constexpr float FuelTankCapacity = 100.f;
}

/** A supply store: a main base, or the stockpile of a forward operating base. */
UCLASS()
class CONTACTSYSTEMS_API AContactSupplyDepot : public AActor
{
	GENERATED_BODY()
public:
	AContactSupplyDepot();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(Replicated) int32 Side = 0;
	UPROPERTY(Replicated) bool bMainBase = false;
	UPROPERTY(Replicated) int32 Stock[4] = { 0, 0, 0, 0 };
	/** The FOB this store belongs to, if it is a forward store. */
	UPROPERTY(Replicated) TObjectPtr<AContactBuiltPiece> FobPiece;

	int32 Get(EContactSupply Kind) const { return Stock[FMath::Clamp(static_cast<int32>(Kind), 0, 3)]; }
	void Add(EContactSupply Kind, int32 Amount) { Stock[FMath::Clamp(static_cast<int32>(Kind), 0, 3)] = FMath::Max(0, Get(Kind) + Amount); }
	/** Authority. Removes up to Amount and returns how much was removed. */
	int32 Take(EContactSupply Kind, int32 Amount);

	static AContactSupplyDepot* Spawn(UWorld* World, const FVector& Where, int32 Side, bool bMainBase);

private:
	void BuildVisual();
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Mesh;
	float RestockClock = 0.f;
	bool bVisualBuilt = false;
};
