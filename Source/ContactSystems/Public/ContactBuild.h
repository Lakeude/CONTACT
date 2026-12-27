// CONTACT - ContactSystems: field building. Soldiers take BUILD and AMMO from a vehicle (the F menu), then place pieces with T.
// Build points pay for fortifications, tents, crates and weapons racks; ammo points refill magazines (and ammo crates on the ground refill you again).
// Every piece is an imported CC0 model (see Tools/Assets/models.json and Docs/ASSETS.md). The catalog has more than thirty entries.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactModels.h"
#include "ContactLogistics.h"
#include "ContactBuild.generated.h"

class AContactSoldier;
class AContactVehicle;
class AContactBuiltPiece;

UENUM()
enum class EContactBuildCategory : uint8
{
	Fortification = 0,
	Structure = 1,
	Supply = 2,
	Weapon = 3,
	Utility = 4,
};

struct CONTACTSYSTEMS_API FContactBuildPiece
{
	const TCHAR* Id = TEXT("");
	const TCHAR* Label = TEXT("");
	EContactBuildCategory Category = EContactBuildCategory::Fortification;
	const TCHAR* ModelSlug = TEXT("");
	int32 CostBuild = 1;          // build points spent to place one
	bool bBlocks = true;
	bool bAmmoCrate = false;      // walking up and taking ammo from it
	bool bWeaponProp = false;     // a weapon left on the ground (cosmetic + ammo bonus when "Ammo" is taken at a vehicle)
	bool bLogistics = false;      // paid for with logistics supplies (repair parts, and ammunition where noted)
	int32 CostParts = 0;
	int32 CostAmmo = 0;
	bool bProcedural = false;     // built from code because there is no imported model for it
};

namespace ContactBuild
{
	CONTACTSYSTEMS_API TArrayView<const FContactBuildPiece> Catalog();
	CONTACTSYSTEMS_API int32 CatalogCount();
	CONTACTSYSTEMS_API const FContactBuildPiece* Find(FName Id);
	CONTACTSYSTEMS_API const FContactBuildPiece* At(int32 Index);
	CONTACTSYSTEMS_API const TCHAR* CategoryName(EContactBuildCategory C);

	/** How much Build / Ammo a freshly spawned vehicle of this slug carries. */
	CONTACTSYSTEMS_API void DefaultCargo(const FString& VehicleSlug, int32& OutBuild, int32& OutAmmo);

	inline constexpr float PlaceReachCm = 450.f;
	inline constexpr float GhostGroundSnapCm = 400.f;
	inline constexpr int32 AmmoPerTake = 60;       // rounds moved from a vehicle (or crate) into the soldier's reserves per Take Ammo
	inline constexpr int32 BuildPerTake = 10;      // build points moved from a vehicle per Take Build
}

/** A piece the player placed (replicated). Same visual pipeline as AContactModelProp. */
UCLASS()
class CONTACTSYSTEMS_API AContactBuiltPiece : public AActor
{
	GENERATED_BODY()
public:
	AContactBuiltPiece();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;

	UPROPERTY(ReplicatedUsing = OnRep_Piece) FName PieceId;
	UPROPERTY(Replicated) bool bBlocks = true;
	UPROPERTY(Replicated) int32 AmmoLeft = 0;   // for ammo crates: rounds still in the box
	UPROPERTY(Replicated) int32 Side = -1;
	UPROPERTY(Replicated) TObjectPtr<class AContactSquadInfo> Squad;
	/** Authority. Fires the mortar pit toward Target, using a round from its ammunition. */
	bool FireMortar(const FVector& Target, AActor* FiredBy);
	bool IsMortar() const { return PieceId == FName(TEXT("mortar-pit")); }
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION() void OnRep_Piece();
	const FContactBuildPiece* Spec() const { return ContactBuild::Find(PieceId); }
	/** Authority. Puts AmmoPerTake into the soldier from this crate (or whatever is left). Returns how many rounds. */
	int32 TakeAmmo(AContactSoldier* Who);

	static AContactBuiltPiece* SpawnAt(UWorld* World, FName PieceId, const FTransform& Where);

private:
	void Rebuild();
	FContactModelInstance Instance;
	bool bBuilt = false;
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> ProcMesh;
	UPROPERTY() TObjectPtr<class AContactSupplyDepot> Stockpile;
	void BuildProcedural(FName Id);
	float WireHurtClock = 0.f;
	float MortarCooldown = 0.f;
	struct FMortarRound { FVector Target; double At; TWeakObjectPtr<AActor> Instigator; };
	TArray<FMortarRound> MortarRounds;
};

UCLASS(ClassGroup = (Contact), meta = (BlueprintSpawnableComponent))
class CONTACTSYSTEMS_API UContactBuildComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UContactBuildComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated) int32 BuildPoints = 0;
	UPROPERTY(Replicated) int32 AmmoPoints = 0;   // spare rounds the soldier is carrying as "base ammo" (fed into weapons when taken)
	UPROPERTY(Replicated) bool bBuilding = false;
	UPROPERTY(Replicated) int32 SelectedIndex = 0;
	/** Medical supplies the soldier carries for treatment. */
	UPROPERTY(Replicated) int32 MedicalSupplies = 4;

	/** Logistics actions at a vehicle: loading at a main base, unloading at a forward position, refuelling, repairs, taking supplies. */
	void RequestSupplyAction(AContactVehicle* Vehicle, EContactSupplyAction Action);
	UFUNCTION(Server, Reliable) void ServerSupplyAction(AContactVehicle* Vehicle, EContactSupplyAction Action);
	void RequestFireMortar(AContactBuiltPiece* Mortar, FVector Target);
	UFUNCTION(Server, Reliable) void ServerFireMortar(AContactBuiltPiece* Mortar, FVector_NetQuantize Target);

	void RequestToggleBuild();
	void RequestCycle(int32 Delta);
	void RequestPlace();
	void RequestTakeBuild(AContactVehicle* From);
	void RequestTakeAmmo(AContactVehicle* From);
	void RequestTakeCrateAmmo(AContactBuiltPiece* Crate);

	UFUNCTION(Server, Reliable) void ServerToggleBuild();
	UFUNCTION(Server, Reliable) void ServerCycle(int32 Delta);
	UFUNCTION(Server, Reliable) void ServerPlace(FVector_NetQuantize Where, float YawDeg);
	UFUNCTION(Server, Reliable) void ServerTakeBuild(AContactVehicle* From);
	UFUNCTION(Server, Reliable) void ServerTakeAmmo(AContactVehicle* From);
	UFUNCTION(Server, Reliable) void ServerTakeCrateAmmo(AContactBuiltPiece* Crate);

	/** Where the ghost sits (local only). */
	bool GetGhost(FTransform& Out) const { Out = GhostXf; return bHaveGhost; }
	const FContactBuildPiece* Selected() const { return ContactBuild::At(SelectedIndex); }

	/** Applies carried AmmoPoints into the weapon reserves (called after Take Ammo). Returns rounds moved. */
	int32 FeedWeapons(int32 Rounds);

private:
	AContactSoldier* GetSoldier() const;
	void UpdateGhost();
	FTransform GhostXf;
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> Shovel;
	void UpdateShovel();
	bool bHaveGhost = false;
	float GhostYaw = 0.f;
};
