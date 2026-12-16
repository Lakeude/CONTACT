// CONTACT - ContactSystems: field building. See ContactBuild.h.
#include "ContactBuild.h"
#include "ContactSoldier.h"
#include "ContactVehicle.h"
#include "ContactCarry.h"
#include "ContactTreat.h"
#include "ContactBallistics.h"
#include "ContactModels.h"
#include "ContactLog.h"
#include "ContactVehicleSpec.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "CollisionQueryParams.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

namespace ContactBuild
{
	static const FContactBuildPiece GCatalog[] = {
		// ---- fortifications (1..) ----
		{ TEXT("sandbag-straight"), TEXT("Sandbag wall"), EContactBuildCategory::Fortification, TEXT("sandbag-wall-straight"), 2, true, false, false },
		{ TEXT("sandbag-corner"), TEXT("Sandbag corner"), EContactBuildCategory::Fortification, TEXT("sandbag-wall-corner"), 2, true, false, false },
		{ TEXT("sandbag-curve"), TEXT("Sandbag curve"), EContactBuildCategory::Fortification, TEXT("sandbag-wall-curved"), 2, true, false, false },
		{ TEXT("sandbag-nest"), TEXT("Firing position"), EContactBuildCategory::Fortification, TEXT("sandbag-firing-position"), 4, true, false, false },
		{ TEXT("hesco"), TEXT("Earth barrier"), EContactBuildCategory::Fortification, TEXT("earth-filled-barrier-block"), 3, true, false, false },
		{ TEXT("concrete-block"), TEXT("Concrete barricade"), EContactBuildCategory::Fortification, TEXT("concrete-block-barricade"), 3, true, false, false },
		{ TEXT("concrete-wall"), TEXT("Concrete wall"), EContactBuildCategory::Fortification, TEXT("concrete-wall"), 4, true, false, false },
		{ TEXT("road-barrier"), TEXT("Road barrier"), EContactBuildCategory::Fortification, TEXT("road-barrier"), 1, true, false, false },
		{ TEXT("foam-barrier"), TEXT("Foam barrier"), EContactBuildCategory::Fortification, TEXT("foam-barrier"), 1, true, false, false },
		{ TEXT("tyre-barrier"), TEXT("Tyre barrier"), EContactBuildCategory::Fortification, TEXT("tyre-barrier"), 2, true, false, false },
		{ TEXT("tyre-pallet"), TEXT("Tyre & pallet"), EContactBuildCategory::Fortification, TEXT("tyre-and-pallet-barricade"), 3, true, false, false },
		{ TEXT("corrugated"), TEXT("Corrugated fence"), EContactBuildCategory::Fortification, TEXT("corrugated-sheet-barricade-fence"), 2, true, false, false },
		{ TEXT("car-door"), TEXT("Car-door shield"), EContactBuildCategory::Fortification, TEXT("car-door-shield-barricade"), 2, true, false, false },
		{ TEXT("crowd-barrier"), TEXT("Crowd barrier"), EContactBuildCategory::Fortification, TEXT("steel-crowd-control-barrier"), 1, true, false, false },
		{ TEXT("sawhorse-blue"), TEXT("Blue sawhorse"), EContactBuildCategory::Fortification, TEXT("blue-wooden-sawhorse-barrier"), 1, true, false, false },
		{ TEXT("sawhorse"), TEXT("Timber sawhorse"), EContactBuildCategory::Fortification, TEXT("timber-sawhorse"), 1, true, false, false },
		{ TEXT("bollard"), TEXT("Steel bollard"), EContactBuildCategory::Fortification, TEXT("black-steel-street-bollard"), 1, true, false, false },
		{ TEXT("bollard-fold"), TEXT("Folding bollard"), EContactBuildCategory::Fortification, TEXT("folding-steel-bollard"), 1, true, false, false },
		{ TEXT("bunker"), TEXT("Sandbag bunker"), EContactBuildCategory::Fortification, TEXT("timber-sandbag-bunker"), 8, true, false, false },
		{ TEXT("camo-net"), TEXT("Camouflage net"), EContactBuildCategory::Fortification, TEXT("camouflage-net-on-poles"), 2, false, false, false },
		// ---- structures ----
		{ TEXT("guard-tower"), TEXT("Guard tower"), EContactBuildCategory::Structure, TEXT("military-guard-tower"), 12, true, false, false },
		{ TEXT("palisade-tower"), TEXT("Palisade tower"), EContactBuildCategory::Structure, TEXT("wooden-palisade-watchtower"), 10, true, false, false },
		{ TEXT("tent"), TEXT("Camping tent"), EContactBuildCategory::Structure, TEXT("camping-tent"), 3, true, false, false },
		{ TEXT("container"), TEXT("Shipping container"), EContactBuildCategory::Structure, TEXT("shipping-container-40ft"), 14, true, false, false },
		{ TEXT("container-stack"), TEXT("Container stack"), EContactBuildCategory::Structure, TEXT("container-stack-20-ft-three-high"), 18, true, false, false },
		{ TEXT("bunker-door"), TEXT("Bunker blast door"), EContactBuildCategory::Structure, TEXT("cold-war-bunker-blast-door"), 6, true, false, false },
		{ TEXT("bunker-corridor"), TEXT("Bunker corridor"), EContactBuildCategory::Structure, TEXT("cold-war-bunker-corridor-straight"), 8, true, false, false },
		{ TEXT("bunker-corner"), TEXT("Bunker corner"), EContactBuildCategory::Structure, TEXT("cold-war-bunker-corridor-corner"), 8, true, false, false },
		{ TEXT("bunker-t"), TEXT("Bunker T-junction"), EContactBuildCategory::Structure, TEXT("cold-war-bunker-t-junction"), 8, true, false, false },
		{ TEXT("bunker-room"), TEXT("Bunker control room"), EContactBuildCategory::Structure, TEXT("cold-war-bunker-control-room"), 10, true, false, false },
		{ TEXT("bunker-stair"), TEXT("Bunker stair"), EContactBuildCategory::Structure, TEXT("cold-war-bunker-stair-down"), 8, true, false, false },
		{ TEXT("door-wood"), TEXT("Wooden door"), EContactBuildCategory::Structure, TEXT("wooden-interior-door"), 1, true, false, false },
		{ TEXT("door-steel"), TEXT("Steel door"), EContactBuildCategory::Structure, TEXT("steel-security-door"), 2, true, false, false },
		// ---- supply ----
		{ TEXT("ammo-can"), TEXT("Ammo can"), EContactBuildCategory::Supply, TEXT("ammo-can"), 2, false, true, false },
		{ TEXT("crate"), TEXT("Supply crate"), EContactBuildCategory::Supply, TEXT("pine-supply-crate"), 3, true, true, false },
		{ TEXT("medkit"), TEXT("First-aid kit"), EContactBuildCategory::Supply, TEXT("first-aid-kit"), 2, false, false, false },
		{ TEXT("backpack"), TEXT("Pack"), EContactBuildCategory::Supply, TEXT("hiking-backpack"), 1, false, false, false },
		{ TEXT("stretcher"), TEXT("Stretcher"), EContactBuildCategory::Supply, TEXT("outdoor-back-stretcher"), 2, false, false, false },
		{ TEXT("pallet"), TEXT("Wooden pallet"), EContactBuildCategory::Supply, TEXT("wooden-pallet"), 1, true, false, false },
		// ---- weapons (placed on a base; ammo still comes from Take Ammo) ----
		{ TEXT("howitzer"), TEXT("Howitzer"), EContactBuildCategory::Weapon, TEXT("towed-howitzer"), 20, true, false, true },
		{ TEXT("rifle-rack"), TEXT("Rifle (ground)"), EContactBuildCategory::Weapon, TEXT("assault-rifle"), 4, false, false, true },
		{ TEXT("pistol-rack"), TEXT("Pistol (ground)"), EContactBuildCategory::Weapon, TEXT("service-pistol"), 2, false, false, true },
		{ TEXT("shotgun-rack"), TEXT("Shotgun (ground)"), EContactBuildCategory::Weapon, TEXT("pump-shotgun"), 3, false, false, true },
		// ---- utility ----
		{ TEXT("radio-mast"), TEXT("Radio mast"), EContactBuildCategory::Utility, TEXT("radio-mast-camp"), 5, true, false, false },
		{ TEXT("floodlight"), TEXT("Floodlight"), EContactBuildCategory::Utility, TEXT("floodlight-mast"), 4, true, false, false },
		{ TEXT("yard-light"), TEXT("Yard floodlight"), EContactBuildCategory::Utility, TEXT("container-yard-floodlight-mast"), 3, true, false, false },
		{ TEXT("boulder"), TEXT("Granite boulder"), EContactBuildCategory::Utility, TEXT("granite-boulder"), 2, true, false, false },
		{ TEXT("boulder-lime"), TEXT("Limestone boulder"), EContactBuildCategory::Utility, TEXT("limestone-boulder-medium"), 2, true, false, false },
		{ TEXT("boulder-half"), TEXT("Half-buried boulder"), EContactBuildCategory::Utility, TEXT("half-buried-boulder"), 2, true, false, false },
	};

	TArrayView<const FContactBuildPiece> Catalog() { return MakeArrayView(GCatalog); }
	int32 CatalogCount() { return UE_ARRAY_COUNT(GCatalog); }
	const FContactBuildPiece* At(int32 Index)
	{
		const int32 N = CatalogCount();
		if (N <= 0) { return nullptr; }
		const int32 i = ((Index % N) + N) % N;
		return &GCatalog[i];
	}
	const FContactBuildPiece* Find(FName Id)
	{
		for (const FContactBuildPiece& P : GCatalog) { if (Id == FName(P.Id)) { return &P; } }
		return nullptr;
	}
	const TCHAR* CategoryName(EContactBuildCategory C)
	{
		switch (C)
		{
		case EContactBuildCategory::Fortification: return TEXT("Fortification");
		case EContactBuildCategory::Structure: return TEXT("Structure");
		case EContactBuildCategory::Supply: return TEXT("Supply");
		case EContactBuildCategory::Weapon: return TEXT("Weapon");
		case EContactBuildCategory::Utility: return TEXT("Utility");
		default: return TEXT("?");
		}
	}

	void DefaultCargo(const FString& Slug, int32& OutBuild, int32& OutAmmo)
	{
		OutBuild = 40; OutAmmo = 180;
		const ContactVehicles::FSpec* S = ContactVehicles::Find(Slug);
		if (!S) { return; }
		switch (S->Kind)
		{
		case ContactVehicles::EKind::Wheeled:
			OutBuild = Slug.Contains(TEXT("semi")) ? 120 : (Slug.Contains(TEXT("ambulance")) ? 50 : 70);
			OutAmmo = Slug.Contains(TEXT("semi")) ? 400 : 240;
			break;
		case ContactVehicles::EKind::Tracked: OutBuild = 30; OutAmmo = 320; break;
		case ContactVehicles::EKind::Helicopter: OutBuild = 25; OutAmmo = 200; break;
		case ContactVehicles::EKind::Aircraft: OutBuild = 5; OutAmmo = 80; break;
		default: break;
		}
	}
}

// ---------------------------------------------------------------- AContactBuiltPiece

AContactBuiltPiece::AContactBuiltPiece()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(0.5f);
	SetNetCullDistanceSquared(2'000'000.f * 2'000'000.f);
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AContactBuiltPiece::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AContactBuiltPiece, PieceId, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AContactBuiltPiece, bBlocks, COND_InitialOnly);
	DOREPLIFETIME(AContactBuiltPiece, AmmoLeft);
}

void AContactBuiltPiece::BeginPlay()
{
	Super::BeginPlay();
	Rebuild();
}

void AContactBuiltPiece::OnRep_Piece() { Rebuild(); }

void AContactBuiltPiece::Rebuild()
{
	if (bBuilt || PieceId.IsNone() || !GetRootComponent()) { return; }
	const FContactBuildPiece* P = Spec();
	if (!P) { return; }
	bBuilt = true;
	bBlocks = P->bBlocks;
	Instance = ContactAssets::Spawn(this, GetRootComponent(), P->ModelSlug, bBlocks ? ContactAssets::ECollision::Block : ContactAssets::ECollision::None);
}

AContactBuiltPiece* AContactBuiltPiece::SpawnAt(UWorld* World, FName PieceId, const FTransform& Where)
{
	if (!World) { return nullptr; }
	const FContactBuildPiece* P = ContactBuild::Find(PieceId);
	if (!P) { return nullptr; }
	AContactBuiltPiece* A = World->SpawnActorDeferred<AContactBuiltPiece>(AContactBuiltPiece::StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!A) { return nullptr; }
	A->PieceId = PieceId;
	A->bBlocks = P->bBlocks;
	A->AmmoLeft = P->bAmmoCrate ? 120 : 0;
	A->FinishSpawning(Where);
	return A;
}

int32 AContactBuiltPiece::TakeAmmo(AContactSoldier* Who)
{
	if (!HasAuthority() || !Who || AmmoLeft <= 0) { return 0; }
	const int32 Want = FMath::Min(AmmoLeft, ContactBuild::AmmoPerTake);
	AmmoLeft -= Want;
	if (UContactBuildComponent* B = Who->Build) { B->FeedWeapons(Want); }
	UE_LOG(LogContact, Display, TEXT("BUILD: %s took %d rounds from crate %s (%d left)"), *GetNameSafe(Who), Want, *PieceId.ToString(), AmmoLeft);
	return Want;
}

// ---------------------------------------------------------------- UContactBuildComponent

UContactBuildComponent::UContactBuildComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(true);
}

void UContactBuildComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UContactBuildComponent, BuildPoints);
	DOREPLIFETIME(UContactBuildComponent, AmmoPoints);
	DOREPLIFETIME(UContactBuildComponent, bBuilding);
	DOREPLIFETIME(UContactBuildComponent, SelectedIndex);
}

AContactSoldier* UContactBuildComponent::GetSoldier() const { return Cast<AContactSoldier>(GetOwner()); }

void UContactBuildComponent::RequestToggleBuild()
{
	if (!GetOwner()) { return; }
	if (GetOwner()->HasAuthority()) { ServerToggleBuild_Implementation(); } else { ServerToggleBuild(); }
}
void UContactBuildComponent::RequestCycle(int32 Delta)
{
	if (!GetOwner()) { return; }
	if (GetOwner()->HasAuthority()) { ServerCycle_Implementation(Delta); } else { ServerCycle(Delta); }
}
void UContactBuildComponent::RequestPlace()
{
	if (!bBuilding || !bHaveGhost) { return; }
	if (GetOwner()->HasAuthority()) { ServerPlace_Implementation(GhostXf.GetLocation(), GhostXf.Rotator().Yaw); }
	else { ServerPlace(GhostXf.GetLocation(), GhostXf.Rotator().Yaw); }
}
void UContactBuildComponent::RequestTakeBuild(AContactVehicle* From)
{
	if (!From) { return; }
	if (GetOwner()->HasAuthority()) { ServerTakeBuild_Implementation(From); } else { ServerTakeBuild(From); }
}
void UContactBuildComponent::RequestTakeAmmo(AContactVehicle* From)
{
	if (!From) { return; }
	if (GetOwner()->HasAuthority()) { ServerTakeAmmo_Implementation(From); } else { ServerTakeAmmo(From); }
}
void UContactBuildComponent::RequestTakeCrateAmmo(AContactBuiltPiece* Crate)
{
	if (!Crate) { return; }
	if (GetOwner()->HasAuthority()) { ServerTakeCrateAmmo_Implementation(Crate); } else { ServerTakeCrateAmmo(Crate); }
}

void UContactBuildComponent::ServerToggleBuild_Implementation()
{
	AContactSoldier* S = GetSoldier();
	if (!S || S->IsIncapacitated() || S->GetVehicle() || (S->Carry && S->Carry->IsCarrying()) || (S->Treat && S->Treat->IsTreating()))
	{
		bBuilding = false;
		return;
	}
	bBuilding = !bBuilding;
	if (bBuilding)
	{
		if (BuildPoints <= 0) { S->ClientNotice(TEXT("No build points yet — press F at a vehicle → Take Build")); }
		else { S->ClientNotice(FString::Printf(TEXT("Build mode: %d points  [ ] cycle  fire places  T exits"), BuildPoints)); }
	}
}

void UContactBuildComponent::ServerCycle_Implementation(int32 Delta)
{
	const int32 N = ContactBuild::CatalogCount();
	if (N <= 0) { return; }
	SelectedIndex = ((SelectedIndex + Delta) % N + N) % N;
}

void UContactBuildComponent::ServerPlace_Implementation(FVector_NetQuantize Where, float YawDeg)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !bBuilding || S->IsIncapacitated() || S->GetVehicle()) { return; }
	const FContactBuildPiece* P = Selected();
	if (!P) { return; }
	if (BuildPoints < P->CostBuild)
	{
		S->ClientNotice(FString::Printf(TEXT("Need %d build points (have %d)"), P->CostBuild, BuildPoints));
		return;
	}
	if (FVector::Dist(S->GetActorLocation(), Where) > ContactBuild::PlaceReachCm + 200.f) { return; }
	const FTransform Xf(FRotator(0.f, YawDeg, 0.f), Where);
	if (!AContactBuiltPiece::SpawnAt(GetWorld(), FName(P->Id), Xf)) { return; }
	BuildPoints -= P->CostBuild;
	UE_LOG(LogContact, Display, TEXT("BUILD: %s placed %s for %d (left %d)"), *GetNameSafe(S), P->Label, P->CostBuild, BuildPoints);
}

void UContactBuildComponent::ServerTakeBuild_Implementation(AContactVehicle* From)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !From || S->IsIncapacitated()) { return; }
	if (From->DistanceToHull(S->GetActorLocation()) > AContactVehicle::LoadReachCm) { S->ClientNotice(TEXT("Too far from the vehicle")); return; }
	int32 Taken = 0;
	if (!From->TakeBuildCargo(ContactBuild::BuildPerTake, Taken) || Taken <= 0) { S->ClientNotice(TEXT("No build supplies left in the vehicle")); return; }
	BuildPoints += Taken;
	S->ClientNotice(FString::Printf(TEXT("+%d build  (you have %d, vehicle %d)"), Taken, BuildPoints, From->GetBuildCargo()));
}

void UContactBuildComponent::ServerTakeAmmo_Implementation(AContactVehicle* From)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !From || S->IsIncapacitated()) { return; }
	if (From->DistanceToHull(S->GetActorLocation()) > AContactVehicle::LoadReachCm) { S->ClientNotice(TEXT("Too far from the vehicle")); return; }
	int32 Taken = 0;
	if (!From->TakeAmmoCargo(ContactBuild::AmmoPerTake, Taken) || Taken <= 0) { S->ClientNotice(TEXT("No ammo left in the vehicle")); return; }
	const int32 Fed = FeedWeapons(Taken);
	AmmoPoints += FMath::Max(0, Taken - Fed);   // leftovers stay as carried ammo points
	S->ClientNotice(FString::Printf(TEXT("+%d ammo into magazines (%d spare, vehicle %d)"), Fed, AmmoPoints, From->GetAmmoCargo()));
}

void UContactBuildComponent::ServerTakeCrateAmmo_Implementation(AContactBuiltPiece* Crate)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !Crate || S->IsIncapacitated()) { return; }
	if (FVector::Dist(S->GetActorLocation(), Crate->GetActorLocation()) > ContactBuild::PlaceReachCm) { return; }
	const int32 N = Crate->TakeAmmo(S);
	if (N <= 0) { S->ClientNotice(TEXT("That crate is empty")); }
	else { S->ClientNotice(FString::Printf(TEXT("+%d rounds from the crate"), N)); }
}

int32 UContactBuildComponent::FeedWeapons(int32 Rounds)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !S->Weapon || Rounds <= 0) { return 0; }
	// All of it goes into the weapon in hand's spare: that is what "base ammo" is for. Switching weapons keeps each kit's own store.
	S->Weapon->SetReserveFor(S->Weapon->GetActiveKind(), S->Weapon->GetReserveRounds() + Rounds);
	return Rounds;
}

void UContactBuildComponent::UpdateGhost()
{
	bHaveGhost = false;
	AContactSoldier* S = GetSoldier();
	if (!S || !bBuilding || !S->IsLocallyControlled()) { return; }
	APlayerController* PC = Cast<APlayerController>(S->GetController());
	if (!PC || !PC->PlayerCameraManager) { return; }
	FVector Eye; FRotator Look;
	PC->GetPlayerViewPoint(Eye, Look);
	const FVector End = Eye + Look.Vector() * ContactBuild::PlaceReachCm;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(BuildGhost), false, S);
	UWorld* World = GetWorld();
	FVector At = End;
	if (World && World->LineTraceSingleByChannel(Hit, Eye, End, ECC_Visibility, Q)) { At = Hit.ImpactPoint; }
	else if (World && World->LineTraceSingleByChannel(Hit, End + FVector(0, 0, ContactBuild::GhostGroundSnapCm), End - FVector(0, 0, ContactBuild::GhostGroundSnapCm * 2.f), ECC_WorldStatic, Q)) { At = Hit.ImpactPoint; }
	GhostYaw = Look.Yaw;
	GhostXf = FTransform(FRotator(0.f, GhostYaw, 0.f), At);
	bHaveGhost = true;
}

void UContactBuildComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bBuilding) { UpdateGhost(); }
	else { bHaveGhost = false; }
}
