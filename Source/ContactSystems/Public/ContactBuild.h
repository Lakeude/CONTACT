// CONTACT - ContactSystems: field building. Soldiers take BUILD and AMMO from a vehicle (the F menu), then place pieces with T.
// Build points pay for fortifications, tents, crates and weapons racks; ammo points refill magazines (and ammo crates on the ground refill you again).
// Every piece is an imported CC0 model (see Tools/Assets/models.json and Docs/ASSETS.md). The catalog has more than thirty entries.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactModels.h"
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

	UFUNCTION() void OnRep_Piece();
	const FContactBuildPiece* Spec() const { return ContactBuild::Find(PieceId); }
	/** Authority. Puts AmmoPerTake into the soldier from this crate (or whatever is left). Returns how many rounds. */
	int32 TakeAmmo(AContactSoldier* Who);

	static AContactBuiltPiece* SpawnAt(UWorld* World, FName PieceId, const FTransform& Where);

private:
	void Rebuild();
	FContactModelInstance Instance;
	bool bBuilt = false;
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
	bool bHaveGhost = false;
	float GhostYaw = 0.f;
};
