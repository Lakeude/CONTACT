// CONTACT - ContactSystems: the Training Range's own fixtures. The ground, berms, roads and stock models come from the "training" layout
// (ContactMapScenery.cpp); this actor adds what no other map has: the armory with every weapon on its wall, the supply bench, the role board,
// the direction board, the water tower and the range flags. The ten shooting, driving and working stations are in ContactTrainingStations.cpp.
//
// It is only ever spawned by the "training" layout, on the machine that owns the (solo) game. Nothing on the range is an AI participant.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactBallistics.h"
#include "ContactTrainingRange.generated.h"

class AContactSoldier;
class UProceduralMeshComponent;
class UTextRenderComponent;
class USceneComponent;

UENUM()
enum class EContactRangeItem : uint8 { Weapon, Supplies, Roles, Control };

UCLASS()
class CONTACTSYSTEMS_API AContactTrainingRange : public AActor
{
	GENERATED_BODY()

public:
	AContactTrainingRange();

	/** Something in the armory that answers the interact key. */
	struct FItem
	{
		EContactRangeItem Type = EContactRangeItem::Weapon;
		EContactWeapon Kind = EContactWeapon::Carbine;   // Weapon only
		FVector At = FVector::ZeroVector;                // world
		float LookRadius = 50.f;                         // how close to it the line of sight has to pass
		UTextRenderComponent* Label = nullptr;           // owned by the actor's components
		// Control only: a button on a station's terminal.
		FName Id;
		TFunction<FString()> Text;
		TFunction<void(AContactSoldier*)> Press;
		FString Shown;                                   // what the label says now
	};

	static constexpr float ReachCm = 260.f;
	/** A dead player is back in the spawn yard after this long. */
	static constexpr float RespawnSeconds = 3.f;

	/** The range of this world (nullptr on every other map). */
	static AContactTrainingRange* Find(const UWorld* World);

	const TArray<FItem>& GetItems() const { return Items; }
	/** The item being looked at from within reach, or INDEX_NONE. */
	int32 ItemInView(const FVector& Eye, const FVector& Look) const;
	/** Authority: hand over a weapon or fill up. The role board is a screen, so the caller opens it. False when out of reach or nothing happened. */
	bool Use(AContactSoldier* Who, int32 Item);

	/** The button with this name ("lanes.reset"), or INDEX_NONE. */
	int32 FindControl(FName Id) const { return Items.IndexOfByPredicate([Id](const FItem& I) { return I.Type == EContactRangeItem::Control && I.Id == Id; }); }
	/** Everything a station's terminal says at the moment, one line under another. */
	FString GetBoardText(FName Terminal) const;

	/** How many magazines (or single rounds, for the launchers) a weapon is handed out with here. */
	static int32 MagazinesFor(EContactWeapon Kind);

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	// ---- stations (ContactTrainingStations.cpp) ----
	struct FStations;
	struct FTerminal { USceneComponent* At = nullptr; TArray<UTextRenderComponent*> Lines; TArray<FString> Says; int32 Buttons = 0; };
	void BuildStations();
	void TickStations(float DeltaSeconds);
	void BuildZeroing();
	void BuildRifleLanes();
	void BuildMarksmanHill();
	void BuildMachineGunLine();
	void BuildGrenades();
	void BuildAntiArmor();
	void BuildKillHouse();
	void BuildVehicleCourse();
	void BuildMedical();
	void BuildBuildingArea();
	void AddTerminal(FName Id, const FVector& At, float YawDeg, const TCHAR* Title, int32 Lines, int32 Buttons);
	void AddControl(FName Terminal, FName Id, TFunction<FString()> Text, TFunction<void(AContactSoldier*)> Press);
	void SetBoard(FName Terminal, int32 Line, const FString& Text);
	void AddSign(const FVector& At, float YawDeg, const FString& Text);
	void AddDistance(double X, double Y, const FString& Text);
	void GiveWeapon(AContactSoldier* Who, EContactWeapon Kind);
	void GiveSupplies(AContactSoldier* Who);
	TSharedPtr<FStations> Stations;
	TMap<FName, FTerminal> Terminals;
	float LabelClock = 0.f;

	void BuildArmory();
	void BuildWaterTower();
	void BuildDirectionBoard();
	void RaiseFlags();
	void AddWeapon(EContactWeapon Kind, const FVector& Local);
	UProceduralMeshComponent* AddMesh(const class FContactMeshKit& Kit, USceneComponent* Parent, bool bCollision, EContactSurface Surface);
	UTextRenderComponent* AddText(USceneComponent* Parent, const FString& Text, const FVector& Local, float YawDeg, float Size, const FColor& Colour, bool bCentre = true);
	USceneComponent* AddAnchor(USceneComponent* Parent, const FVector& Local, float YawDeg);
	FString IdleText(const FItem& Item) const;

	UPROPERTY() TObjectPtr<USceneComponent> ArmoryRoot;
	TArray<FItem> Items;
	int32 Highlighted = INDEX_NONE;
	bool bBuilt = false;
};
