// CONTACT - ContactSystems: logistics. See ContactLogistics.h.
#include "ContactLogistics.h"
#include "ContactBuild.h"
#include "ContactVehicle.h"
#include "ContactVehicleSpec.h"
#include "ContactSoldier.h"
#include "ContactSquad.h"
#include "ContactMapScenery.h"
#include "ContactTerrain.h"
#include "ContactFactions.h"
#include "ContactMeshKit.h"
#include "ContactModels.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerState.h"

const TCHAR* ContactLogistics::SupplyName(EContactSupply Kind)
{
	switch (Kind)
	{
	case EContactSupply::Ammo: return TEXT("ammunition");
	case EContactSupply::Fuel: return TEXT("fuel");
	case EContactSupply::Medical: return TEXT("medical supplies");
	case EContactSupply::Parts: return TEXT("repair parts");
	default: return TEXT("supplies");
	}
}

int32 ContactLogistics::VehicleCapacity(const AContactVehicle* Vehicle, EContactSupply Kind)
{
	float Scale = 1.f;
	if (Vehicle)
	{
		if (const ContactVehicles::FSpec* S = ContactVehicles::Find(Vehicle->VehicleSlug))
		{
			if (Vehicle->VehicleSlug.Contains(TEXT("semi"))) { Scale = 2.f; }
			else if (S->Kind == ContactVehicles::EKind::Helicopter) { Scale = 1.2f; }
			else if (S->Kind == ContactVehicles::EKind::Aircraft) { Scale = 0.3f; }
		}
	}
	int32 Base = 60;
	switch (Kind)
	{
	case EContactSupply::Ammo: Base = 960; break;
	case EContactSupply::Fuel: Base = 400; break;
	case EContactSupply::Medical: Base = 60; break;
	case EContactSupply::Parts: Base = 240; break;
	default: break;
	}
	return FMath::RoundToInt(Base * Scale);
}

int32 ContactLogistics::GetCargo(const AContactVehicle* Vehicle, EContactSupply Kind)
{
	if (!Vehicle) { return 0; }
	switch (Kind)
	{
	case EContactSupply::Ammo: return Vehicle->AmmoCargo;
	case EContactSupply::Fuel: return Vehicle->FuelCargo;
	case EContactSupply::Medical: return Vehicle->MedicalCargo;
	case EContactSupply::Parts: return Vehicle->BuildCargo;
	default: return 0;
	}
}

void ContactLogistics::SetCargo(AContactVehicle* Vehicle, EContactSupply Kind, int32 Amount)
{
	if (!Vehicle) { return; }
	Amount = FMath::Max(0, Amount);
	switch (Kind)
	{
	case EContactSupply::Ammo: Vehicle->AmmoCargo = Amount; break;
	case EContactSupply::Fuel: Vehicle->FuelCargo = Amount; break;
	case EContactSupply::Medical: Vehicle->MedicalCargo = Amount; break;
	case EContactSupply::Parts: Vehicle->BuildCargo = Amount; break;
	default: break;
	}
}

AContactSupplyDepot* ContactLogistics::FindDepot(const UWorld* World, const FVector& Where, int32 Side, float Reach, bool bForwardOnly)
{
	if (!World) { return nullptr; }
	AContactSupplyDepot* Best = nullptr;
	double BestD = Reach;
	for (TActorIterator<AContactSupplyDepot> It(const_cast<UWorld*>(World)); It; ++It)
	{
		AContactSupplyDepot* D = *It;
		if (Side >= 0 && D->Side != Side) { continue; }
		if (bForwardOnly && D->bMainBase) { continue; }
		if (D->FobPiece && !IsValid(D->FobPiece)) { continue; }
		const double Dist = FVector::Dist2D(D->GetActorLocation(), Where);
		if (Dist <= BestD) { BestD = Dist; Best = D; }
	}
	return Best;
}

void ContactLogistics::SpawnMainBases(UWorld* World, FName Layout)
{
	if (!World || !World->GetAuthGameMode()) { return; }
	const ContactMaps::FLayout& L = ContactMaps::GetLayout(Layout);
	if (!L.bMassive) { return; }
	for (TActorIterator<AContactSupplyDepot> It(World); It; ++It)
	{
		if (It->bMainBase) { return; }
	}
	const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Layout);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const double Sgn = Side == 0 ? -1.0 : 1.0;
		// Beside the start camp's supply crates, behind the start line.
		const double X = Sgn * L.StartX + Sgn * 900.0;
		const double Y = -4600.0;
		const double Z = Info ? ContactTerrain::HeightAt(Info->TerrainSeed, X, Y) : 0.0;
		if (AContactSupplyDepot* D = AContactSupplyDepot::Spawn(World, FVector(X, Y, Z), Side, true))
		{
			D->Stock[0] = 20000;
			D->Stock[1] = 5000;
			D->Stock[2] = 500;
			D->Stock[3] = 3000;
		}
	}
}

bool ContactLogistics::PayForConstruction(AContactSoldier* Builder, const FVector& Where, int32 Parts, int32 Ammo, FString& OutWhy)
{
	if (!Builder || !Builder->Build || !Builder->HasAuthority()) { OutWhy = TEXT("Cannot build"); return false; }
	UContactBuildComponent* B = Builder->Build;
	const int32 Side = Builder->GetFaction().Side;
	UWorld* World = Builder->GetWorld();

	// Sources, in the order they are drawn on.
	TArray<AContactVehicle*> Vehicles;
	for (TActorIterator<AContactVehicle> It(World); It; ++It)
	{
		if (FVector::Dist2D(It->GetActorLocation(), Where) <= VehicleSupplyReachCm + It->DistanceToHull(It->GetActorLocation()) + 600.f
			|| It->DistanceToHull(Where) <= VehicleSupplyReachCm)
		{
			Vehicles.Add(*It);
		}
	}
	AContactSupplyDepot* Depot = FindDepot(World, Where, Side, DepotReachCm);

	int32 PartsAvailable = B->BuildPoints;
	int32 AmmoAvailable = 0;
	for (AContactVehicle* V : Vehicles) { PartsAvailable += V->BuildCargo; AmmoAvailable += V->AmmoCargo; }
	if (Depot) { PartsAvailable += Depot->Get(EContactSupply::Parts); AmmoAvailable += Depot->Get(EContactSupply::Ammo); }

	if (PartsAvailable < Parts || AmmoAvailable < Ammo)
	{
		OutWhy = FString::Printf(TEXT("Needs %d repair parts and %d rounds of ammunition (available: %d parts, %d rounds). Bring supplies from the main base by vehicle or helicopter."),
			Parts, Ammo, PartsAvailable, AmmoAvailable);
		return false;
	}

	int32 PartsLeft = Parts;
	const int32 FromCarried = FMath::Min(PartsLeft, B->BuildPoints);
	B->BuildPoints -= FromCarried;
	PartsLeft -= FromCarried;
	int32 AmmoLeft = Ammo;
	for (AContactVehicle* V : Vehicles)
	{
		const int32 P = FMath::Min(PartsLeft, V->BuildCargo);
		V->BuildCargo -= P;
		PartsLeft -= P;
		const int32 A = FMath::Min(AmmoLeft, V->AmmoCargo);
		V->AmmoCargo -= A;
		AmmoLeft -= A;
	}
	if (Depot)
	{
		if (PartsLeft > 0) { Depot->Take(EContactSupply::Parts, PartsLeft); }
		if (AmmoLeft > 0) { Depot->Take(EContactSupply::Ammo, AmmoLeft); }
	}
	return true;
}

bool ContactLogistics::ConsumeMedical(AContactSoldier* Treater)
{
	if (!Treater || !Treater->Build) { return true; }
	UContactBuildComponent* B = Treater->Build;
	if (B->MedicalSupplies > 0) { --B->MedicalSupplies; return true; }
	const FVector At = Treater->GetActorLocation();
	const int32 Side = Treater->GetFaction().Side;
	if (AContactSupplyDepot* Depot = FindDepot(Treater->GetWorld(), At, Side, DepotReachCm))
	{
		if (Depot->Take(EContactSupply::Medical, 1) > 0) { return true; }
	}
	for (TActorIterator<AContactVehicle> It(Treater->GetWorld()); It; ++It)
	{
		if (It->MedicalCargo > 0 && It->DistanceToHull(At) <= VehicleSupplyReachCm) { --It->MedicalCargo; return true; }
	}
	for (TActorIterator<AContactBuiltPiece> It(Treater->GetWorld()); It; ++It)
	{
		if (It->PieceId == FName(TEXT("medkit")) && FVector::Dist(It->GetActorLocation(), At) <= 600.f && It->AmmoLeft != -1)
		{
			// A placed first-aid kit holds a few treatments.
			if (It->AmmoLeft <= 0) { It->AmmoLeft = 5; }
			--It->AmmoLeft;
			if (It->AmmoLeft == 0) { It->AmmoLeft = -1; }
			return true;
		}
	}
	return false;
}

bool ContactLogistics::HasMedicalAvailable(const AContactSoldier* Treater)
{
	if (!Treater || !Treater->Build) { return true; }
	if (Treater->Build->MedicalSupplies > 0) { return true; }
	const FVector At = Treater->GetActorLocation();
	if (const AContactSupplyDepot* Depot = FindDepot(Treater->GetWorld(), At, Treater->GetFaction().Side, DepotReachCm))
	{
		if (Depot->Get(EContactSupply::Medical) > 0) { return true; }
	}
	for (TActorIterator<AContactVehicle> It(Treater->GetWorld()); It; ++It)
	{
		if (It->MedicalCargo > 0 && It->DistanceToHull(At) <= VehicleSupplyReachCm) { return true; }
	}
	for (TActorIterator<AContactBuiltPiece> It(Treater->GetWorld()); It; ++It)
	{
		if (It->PieceId == FName(TEXT("medkit")) && FVector::Dist(It->GetActorLocation(), At) <= 600.f && It->AmmoLeft != -1) { return true; }
	}
	return false;
}

bool ContactLogistics::FindBuiltSpawn(const UWorld* World, const AController* Player, int32 Side, FVector& OutWhere, FString* OutWhy)
{
	if (!World || !Player) { return false; }
	const AContactSquadInfo* Squad = nullptr;
	if (const UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(World)) { Squad = Squads->FindSquadOf(Player->PlayerState); }

	auto EnemyNear = [World, Side](const FVector& At)
	{
		for (TActorIterator<AContactSoldier> It(const_cast<UWorld*>(World)); It; ++It)
		{
			if (It->IsHidden() || It->GetFaction().Side == Side) { continue; }
			if (It->Medical && It->Medical->GetModel().IsDead()) { continue; }
			if (FVector::Dist2D(It->GetActorLocation(), At) < 5000.0) { return true; }
		}
		return false;
	};

	AContactBuiltPiece* Fob = nullptr;
	for (TActorIterator<AContactBuiltPiece> It(const_cast<UWorld*>(World)); It; ++It)
	{
		AContactBuiltPiece* P = *It;
		if (P->Side != Side || EnemyNear(P->GetActorLocation())) { continue; }
		if (P->PieceId == FName(TEXT("rally")) && Squad && P->Squad == Squad)
		{
			OutWhere = P->GetActorLocation() + P->GetActorRightVector() * 150.0;
			if (OutWhy) { *OutWhy = TEXT("at the squad rally point"); }
			return true;
		}
		if (P->PieceId == FName(TEXT("fob")) && !Fob) { Fob = P; }
	}
	if (Fob)
	{
		OutWhere = Fob->GetActorLocation() + FVector(250, 250, 0);
		if (OutWhy) { *OutWhy = TEXT("at the forward operating base"); }
		return true;
	}
	return false;
}

// ---------------------------------------------------------------- AContactSupplyDepot

AContactSupplyDepot::AContactSupplyDepot()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(1.f);
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AContactSupplyDepot::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactSupplyDepot, Side);
	DOREPLIFETIME(AContactSupplyDepot, bMainBase);
	DOREPLIFETIME(AContactSupplyDepot, Stock);
	DOREPLIFETIME(AContactSupplyDepot, FobPiece);
}

AContactSupplyDepot* AContactSupplyDepot::Spawn(UWorld* World, const FVector& Where, int32 Side, bool bMainBase)
{
	if (!World) { return nullptr; }
	const FTransform Xf(FRotator::ZeroRotator, Where);
	AContactSupplyDepot* D = World->SpawnActorDeferred<AContactSupplyDepot>(StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!D) { return nullptr; }
	D->Side = Side;
	D->bMainBase = bMainBase;
	D->FinishSpawning(Xf);
	return D;
}

int32 AContactSupplyDepot::Take(EContactSupply Kind, int32 Amount)
{
	if (!HasAuthority() || Amount <= 0) { return 0; }
	const int32 Got = FMath::Min(Amount, Get(Kind));
	Add(Kind, -Got);
	return Got;
}

void AContactSupplyDepot::BeginPlay()
{
	Super::BeginPlay();
	BuildVisual();
}

void AContactSupplyDepot::BuildVisual()
{
	if (bVisualBuilt || GetNetMode() == NM_DedicatedServer) { return; }
	bVisualBuilt = true;
	if (!bMainBase)
	{
		// A forward stockpile is the supplies stacked beside the FOB.
		ContactAssets::Spawn(this, GetRootComponent(), TEXT("pine-supply-crate"), ContactAssets::ECollision::Block);
		return;
	}
	// Main-base depot: rows of crates for ammunition, medical supplies and parts, and fuel drums.
	const TCHAR* Crates[] = { TEXT("pine-supply-crate"), TEXT("pine-supply-crate"), TEXT("ammo-can"), TEXT("first-aid-kit"), TEXT("pine-supply-crate") };
	for (int32 i = 0; i < 5; ++i)
	{
		FContactModelInstance Inst = ContactAssets::Spawn(this, GetRootComponent(), Crates[i], ContactAssets::ECollision::Block);
		(void)Inst;
	}
	Mesh = NewObject<UProceduralMeshComponent>(this, TEXT("Depot"));
	Mesh->SetupAttachment(GetRootComponent());
	Mesh->RegisterComponent();
	FContactMeshKit Kit;
	FContactMeshSection& Drums = Kit.Section(TEXT("Metal"));
	FContactMeshSection& Pallet = Kit.Section(TEXT("Wood"));
	for (int32 i = 0; i < 6; ++i)
	{
		const FVector P(-150.0 + (i % 3) * 75.0, 250.0 + (i / 3) * 75.0, 45.0);
		Drums.AddCylinder(FTransform(FRotator(90, 0, 0), P), -45, 45, 29, 29, 20);
	}
	Pallet.AddBox(FTransform(FVector(-75, 287, 4)), FVector(120, 80, 4));
	for (int32 i = 0; i < 4; ++i)
	{
		Pallet.AddBox(FTransform(FVector(250, -200 + i * 10, 30 + i * 55)), FVector(70, 50, 27));
	}
	Drums.MaterialName = TEXT("Metal");
	Pallet.MaterialName = TEXT("Wood");
	Kit.Build(Mesh, true);

	// Lay the imported crates out in a row.
	int32 Index = 0;
	TArray<USceneComponent*> Attached;
	GetRootComponent()->GetChildrenComponents(false, Attached);
	for (USceneComponent* C : Attached)
	{
		if (C == Mesh) { continue; }
		C->SetRelativeLocation(FVector(150.0 + (Index % 3) * 160.0, -150.0 + (Index / 3) * 170.0, 0.0));
		++Index;
	}
}

void AContactSupplyDepot::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) { return; }
	if (FobPiece && !IsValid(FobPiece)) { Destroy(); return; }
	if (!bMainBase) { return; }
	// The main base is resupplied from the rear over time, up to its capacity.
	RestockClock += DeltaSeconds;
	if (RestockClock < 10.f) { return; }
	RestockClock = 0.f;
	const int32 Cap[4] = { 20000, 5000, 500, 3000 };
	const int32 Rate[4] = { 400, 100, 10, 60 };
	for (int32 i = 0; i < 4; ++i) { Stock[i] = FMath::Min(Cap[i], Stock[i] + Rate[i]); }
}
