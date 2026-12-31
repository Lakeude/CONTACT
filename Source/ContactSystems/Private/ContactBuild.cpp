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
#include "ProceduralMeshComponent.h"
#include "ContactMeshKit.h"
#include "ContactLogistics.h"
#include "ContactSquad.h"
#include "ContactDestruction.h"
#include "ContactAudio.h"
#include "ContactFactions.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ContactMapScenery.h"
#include "ContactTerrain.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "CollisionQueryParams.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

namespace ContactBuild
{
	static const FContactBuildPiece GCatalog[] = {
		// ---- fortifications (1..) ----
		{ TEXT("sandbag-straight"), TEXT("Sandbag wall"), EContactBuildCategory::Fortification, TEXT("sandbag-wall-straight"), 2, true, false, false, true, 2, 0, false },
		{ TEXT("sandbag-corner"), TEXT("Sandbag corner"), EContactBuildCategory::Fortification, TEXT("sandbag-wall-corner"), 2, true, false, false, true, 2, 0, false },
		{ TEXT("sandbag-curve"), TEXT("Sandbag curve"), EContactBuildCategory::Fortification, TEXT("sandbag-wall-curved"), 2, true, false, false, true, 2, 0, false },
		{ TEXT("sandbag-nest"), TEXT("Firing position"), EContactBuildCategory::Fortification, TEXT("sandbag-firing-position"), 4, true, false, false, true, 4, 0, false },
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
		// ---- squad field works, paid for with logistics supplies ----
		{ TEXT("razor-wire"), TEXT("Razor wire"), EContactBuildCategory::Fortification, TEXT(""), 3, false, false, false, true, 3, 0, true },
		{ TEXT("ammo-station"), TEXT("Ammo resupply station"), EContactBuildCategory::Supply, TEXT("pine-supply-crate"), 6, true, true, false, true, 4, 240, false },
		{ TEXT("mortar-pit"), TEXT("Mortar pit"), EContactBuildCategory::Weapon, TEXT(""), 12, true, false, false, true, 10, 60, true },
		{ TEXT("fob"), TEXT("Forward operating base"), EContactBuildCategory::Structure, TEXT(""), 20, false, false, false, true, 20, 0, true },
		{ TEXT("rally"), TEXT("Squad rally point"), EContactBuildCategory::Utility, TEXT(""), 6, false, false, false, true, 6, 0, true },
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
	PrimaryActorTick.bCanEverTick = true;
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
	DOREPLIFETIME(AContactBuiltPiece, Side);
	DOREPLIFETIME(AContactBuiltPiece, Squad);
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
	if (P->bProcedural) { BuildProcedural(PieceId); return; }
	Instance = ContactAssets::Spawn(this, GetRootComponent(), P->ModelSlug, bBlocks ? ContactAssets::ECollision::Block : ContactAssets::ECollision::None);
	if (PieceId == FName(TEXT("ammo-station")))
	{
		// The station is a supply crate with ammunition cans beside it.
		ContactAssets::Spawn(this, GetRootComponent(), TEXT("ammo-can"), ContactAssets::ECollision::None);
		AmmoLeft = 240;
	}
}

void AContactBuiltPiece::BuildProcedural(FName Id)
{
	ProcMesh = NewObject<UProceduralMeshComponent>(this, TEXT("FieldWork"));
	ProcMesh->SetupAttachment(GetRootComponent());
	ProcMesh->RegisterComponent();
	FContactMeshKit Kit;
	FContactMeshSection& Metal = Kit.Section(TEXT("Metal"));
	FContactMeshSection& Wood = Kit.Section(TEXT("Wood"));
	FContactMeshSection& Cloth = Kit.Section(TEXT("Fabric"));
	FContactMeshSection& Earth = Kit.Section(TEXT("Dirt"));

	if (Id == FName(TEXT("razor-wire")))
	{
		// Concertina wire: a coil of steel along X with barbs, held by stakes at both ends.
		const int32 Turns = 14;
		const int32 PerTurn = 16;
		const double Length = 400.0, CoilR = 38.0, CoilZ = 42.0;
		FVector Prev = FVector::ZeroVector;
		for (int32 i = 0; i <= Turns * PerTurn; ++i)
		{
			const double T = static_cast<double>(i) / (Turns * PerTurn);
			const double A = T * Turns * 2.0 * PI;
			const FVector P(-Length * 0.5 + Length * T, FMath::Cos(A) * CoilR, CoilZ + FMath::Sin(A) * CoilR);
			if (i > 0)
			{
				const FVector Mid = (Prev + P) * 0.5;
				const FVector D = P - Prev;
				const FTransform Xf(D.Rotation(), Mid);
				Metal.AddCylinder(Xf, -D.Size() * 0.5 - 0.5, D.Size() * 0.5 + 0.5, 1.3, 1.3, 5, false);
				if (i % 3 == 0)
				{
					const FVector Out = FVector(0, P.Y, P.Z - CoilZ).GetSafeNormal();
					Metal.AddBox(FTransform((Out ^ FVector::ForwardVector).Rotation(), P), FVector(0.6, 5.0, 0.6));
					Metal.AddBox(FTransform(FRotator(0, 0, 0), P), FVector(5.0, 0.6, 0.6));
				}
			}
			Prev = P;
		}
		for (double X : { -Length * 0.5, Length * 0.5 })
		{
			Metal.AddCylinder(FTransform(FRotator(90, 0, 0), FVector(X, 0, 55)), -55, 55, 3.0, 3.0, 8);
		}
		Metal.MaterialName = TEXT("Metal");
	}
	else if (Id == FName(TEXT("mortar-pit")))
	{
		// A dug pit ringed with sandbags, the base plate and the tube angled up, and ammunition boxes beside it.
		Earth.AddCylinder(FTransform(FRotator(90, 0, 0), FVector(0, 0, 2)), -2, 2, 230, 230, 32);
		for (int32 i = 0; i < 18; ++i)
		{
			const double A = i * 2.0 * PI / 18.0;
			if (i >= 7 && i <= 9) { continue; }   // the entrance
			for (int32 Layer = 0; Layer < 2; ++Layer)
			{
				const FVector P(FMath::Cos(A) * 210.0, FMath::Sin(A) * 210.0, 14.0 + Layer * 24.0 + (i % 2) * 2.0);
				Cloth.AddBox(FTransform(FRotator(0, FMath::RadiansToDegrees(A) + 90.0, 0), P), FVector(36, 17, 12));
			}
		}
		Metal.AddBox(FTransform(FVector(0, 0, 5)), FVector(30, 30, 4));
		const FRotator TubeRot(55, 0, 0);
		Metal.AddCylinder(FTransform(TubeRot, FVector(30, 0, 60)), -60, 60, 7, 7, 16);
		for (double LegSide : { -1.0, 1.0 })
		{
			Metal.AddCylinder(FTransform(FRotator(-60, LegSide * 25, 0), FVector(55, LegSide * 18, 35)), -42, 42, 2.2, 2.2, 6);
		}
		Wood.AddBox(FTransform(FVector(-110, 90, 14)), FVector(35, 18, 14));
		Wood.AddBox(FTransform(FVector(-110, 45, 14)), FVector(35, 18, 14));
		Earth.MaterialName = TEXT("Soil");
		Cloth.MaterialName = TEXT("Fabric");
		Metal.MaterialName = TEXT("Metal");
		Wood.MaterialName = TEXT("Wood");
	}
	else if (Id == FName(TEXT("fob")))
	{
		// Forward operating base: a tent, a flag on a mast, supply pallets and a sandbag ring around the command post.
		Cloth.AddBox(FTransform(FVector(0, 0, 110)), FVector(220, 160, 8));
		for (double X : { -210.0, 210.0 })
		{
			for (double Y : { -150.0, 150.0 }) { Wood.AddCylinder(FTransform(FRotator(90, 0, 0), FVector(X, Y, 55)), -55, 55, 4, 4, 8); }
		}
		Cloth.AddBox(FTransform(FRotator(0, 0, 35), FVector(0, -95, 70)), FVector(220, 4, 95));
		Cloth.AddBox(FTransform(FRotator(0, 0, -35), FVector(0, 95, 70)), FVector(220, 4, 95));
		Metal.AddCylinder(FTransform(FRotator(90, 0, 0), FVector(330, 0, 250)), -250, 250, 4, 3, 8);
		const FLinearColor Flag = Side == 1 ? FLinearColor(0.7f, 0.12f, 0.1f) : FLinearColor(0.1f, 0.25f, 0.7f);
		Cloth.AddBox(FTransform(FVector(390, 0, 450)), FVector(60, 2, 38));
		for (FLinearColor& C : Cloth.Colors) { C = FLinearColor::White; }
		(void)Flag;
		for (int32 i = 0; i < 3; ++i)
		{
			Wood.AddBox(FTransform(FVector(-330, -150 + i * 150, 8)), FVector(60, 50, 8));
			Wood.AddBox(FTransform(FVector(-330, -150 + i * 150, 45)), FVector(50, 40, 30));
		}
		for (int32 i = 0; i < 24; ++i)
		{
			const double A = i * 2.0 * PI / 24.0;
			if (FMath::Abs(FMath::Sin(A)) < 0.25 && FMath::Cos(A) > 0) { continue; }
			Cloth.AddBox(FTransform(FRotator(0, FMath::RadiansToDegrees(A) + 90, 0), FVector(FMath::Cos(A) * 520, FMath::Sin(A) * 520, 16)), FVector(62, 20, 16));
		}
		Cloth.MaterialName = TEXT("Fabric");
		Wood.MaterialName = TEXT("Wood");
		Metal.MaterialName = TEXT("Metal");
	}
	else if (Id == FName(TEXT("rally")))
	{
		// Squad rally point: a marker pole with a pennant, a radio set and a small stack of sandbags.
		Metal.AddCylinder(FTransform(FRotator(90, 0, 0), FVector(0, 0, 110)), -110, 110, 2.5, 2.5, 8);
		Cloth.AddBox(FTransform(FVector(30, 0, 195)), FVector(30, 1.5, 18));
		Metal.AddBox(FTransform(FVector(60, 40, 18)), FVector(18, 10, 18));
		Metal.AddCylinder(FTransform(FRotator(90, 0, 0), FVector(60, 40, 70)), -35, 35, 0.8, 0.8, 4);
		for (int32 i = 0; i < 4; ++i)
		{
			Cloth.AddBox(FTransform(FRotator(0, i * 20, 0), FVector(-70 + (i % 2) * 8, -60 + i * 4, 12 + (i / 2) * 22)), FVector(32, 16, 11));
		}
		Metal.MaterialName = TEXT("Metal");
		Cloth.MaterialName = TEXT("Fabric");
	}
	Kit.Build(ProcMesh, bBlocks);
	ProcMesh->SetCollisionEnabled(bBlocks ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly);
	if (Id == FName(TEXT("razor-wire")))
	{
		ProcMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		ProcMesh->SetCollisionResponseToAllChannels(ECR_Overlap);
	}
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
	A->AmmoLeft = P->bAmmoCrate ? (PieceId == FName(TEXT("ammo-station")) ? 240 : 120) : (PieceId == FName(TEXT("mortar-pit")) ? 60 : 0);
	A->FinishSpawning(Where);
	return A;
}

bool AContactBuiltPiece::FireMortar(const FVector& Target, AActor* FiredBy)
{
	if (!HasAuthority() || !IsMortar() || MortarCooldown > 0.f) { return false; }
	const double Range = FVector::Dist2D(GetActorLocation(), Target);
	if (Range < 6000.0 || Range > 150000.0) { return false; }
	// A round comes from the pit's own ammunition, or from a friendly supply store beside it.
	if (AmmoLeft > 0) { --AmmoLeft; }
	else
	{
		AContactSupplyDepot* Depot = ContactLogistics::FindDepot(GetWorld(), GetActorLocation(), Side, ContactLogistics::DepotReachCm);
		if (!Depot || Depot->Take(EContactSupply::Ammo, 1) <= 0) { return false; }
	}
	const float Flight = FMath::Clamp(static_cast<float>(Range / 12000.0) + 2.f, 3.f, 14.f);
	MortarRounds.Add({ Target, GetWorld()->GetTimeSeconds() + Flight, FiredBy });
	MortarCooldown = 3.f;
	if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { A->PlayAt(ContactAudio::ESound::ShotgunShot, GetActorLocation() + FVector(0, 0, 120), 1.2f, EContactSurface::Default, true, 0.55f); }
	return true;
}

void AContactBuiltPiece::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) { return; }
	MortarCooldown -= DeltaSeconds;
	if (MortarRounds.Num() > 0)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		for (int32 i = MortarRounds.Num() - 1; i >= 0; --i)
		{
			if (Now < MortarRounds[i].At) { continue; }
			FVector At = MortarRounds[i].Target;
			FHitResult Hit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(MortarImpact), false, this);
			if (GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 5000), At - FVector(0, 0, 5000), ECC_Visibility, Q)) { At = Hit.ImpactPoint; }
			ContactExplosion::Detonate(GetWorld(), At + FVector(0, 0, 30), 6.0e6f, MortarRounds[i].Instigator.Get());
			MortarRounds.RemoveAtSwap(i);
		}
	}
	if (PieceId == FName(TEXT("fob")) && !Stockpile)
	{
		Stockpile = AContactSupplyDepot::Spawn(GetWorld(), GetActorLocation() + FVector(0, 0, 10), Side, false);
		if (Stockpile) { Stockpile->FobPiece = this; }
	}
	if (PieceId != FName(TEXT("razor-wire"))) { return; }
	// Razor wire cuts and holds up anyone pushing through it.
	WireHurtClock -= DeltaSeconds;
	const FTransform Xf = GetActorTransform();
	for (TActorIterator<AContactSoldier> It(GetWorld()); It; ++It)
	{
		AContactSoldier* S = *It;
		if (S->IsHidden() || S->GetVehicle()) { continue; }
		const FVector Local = Xf.InverseTransformPosition(S->GetActorLocation());
		if (FMath::Abs(Local.X) > 210.0 || FMath::Abs(Local.Y) > 70.0 || Local.Z < -150.0 || Local.Z > 200.0) { continue; }
		if (UCharacterMovementComponent* Move = S->GetCharacterMovement())
		{
			const FVector V = Move->Velocity;
			if (V.Size2D() > 90.0) { Move->Velocity = FVector(V.X, V.Y, 0).GetClampedToMaxSize(90.0) + FVector(0, 0, V.Z); }
		}
		if (WireHurtClock <= 0.f && S->Medical)
		{
			S->Medical->ApplyBluntTrauma(S->GetActorLocation() - FVector(0, 0, 50), FVector::UpVector, 25.f);
		}
	}
	if (WireHurtClock <= 0.f) { WireHurtClock = 1.f; }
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
	DOREPLIFETIME(UContactBuildComponent, MedicalSupplies);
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

void UContactBuildComponent::RequestSupplyAction(AContactVehicle* Vehicle, EContactSupplyAction Action)
{
	if (!Vehicle) { return; }
	if (GetOwner()->HasAuthority()) { ServerSupplyAction_Implementation(Vehicle, Action); } else { ServerSupplyAction(Vehicle, Action); }
}

void UContactBuildComponent::RequestFireMortar(AContactBuiltPiece* Mortar, FVector Target)
{
	if (!Mortar) { return; }
	if (GetOwner()->HasAuthority()) { ServerFireMortar_Implementation(Mortar, Target); } else { ServerFireMortar(Mortar, Target); }
}

void UContactBuildComponent::ServerFireMortar_Implementation(AContactBuiltPiece* Mortar, FVector_NetQuantize Target)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !Mortar || S->IsIncapacitated()) { return; }
	if (FVector::Dist(S->GetActorLocation(), Mortar->GetActorLocation()) > 500.f) { return; }
	if (Mortar->Side >= 0 && Mortar->Side != S->GetFaction().Side) { S->ClientNotice(TEXT("That mortar belongs to the other side")); return; }
	if (!Mortar->FireMortar(Target, S))
	{
		S->ClientNotice(TEXT("Mortar: aim between 60 m and 1.5 km away, and keep it supplied with ammunition"));
		return;
	}
	S->ClientNotice(FString::Printf(TEXT("Mortar round away, %.0f m"), FVector::Dist2D(Mortar->GetActorLocation(), Target) * 0.01));
}

void UContactBuildComponent::ServerSupplyAction_Implementation(AContactVehicle* Vehicle, EContactSupplyAction Action)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !Vehicle || S->IsIncapacitated()) { return; }
	if (Vehicle->DistanceToHull(S->GetActorLocation()) > AContactVehicle::LoadReachCm + 250.f && S->GetVehicle() != Vehicle)
	{
		S->ClientNotice(TEXT("Too far from the vehicle"));
		return;
	}
	const int32 Side = S->GetFaction().Side;
	const FVector At = Vehicle->GetActorLocation();
	auto Notice = [S](const FString& Text) { S->ClientNotice(Text); };
	auto CargoLine = [Vehicle]()
	{
		return FString::Printf(TEXT("Cargo: ammo %d, fuel %d, medical %d, parts %d. Tank %.0f%%"), Vehicle->AmmoCargo, Vehicle->FuelCargo, Vehicle->MedicalCargo, Vehicle->BuildCargo, Vehicle->Fuel);
	};

	const bool bLoad = Action == EContactSupplyAction::LoadAmmo || Action == EContactSupplyAction::LoadFuel || Action == EContactSupplyAction::LoadMedical || Action == EContactSupplyAction::LoadParts;
	if (bLoad)
	{
		AContactSupplyDepot* Base = ContactLogistics::FindDepot(GetWorld(), At, Side, ContactLogistics::MainBaseReachCm);
		if (!Base || !Base->bMainBase)
		{
			Notice(TEXT("Supplies are loaded at your main base. Drive the vehicle to the main-base supply depot."));
			return;
		}
		const EContactSupply Kind = Action == EContactSupplyAction::LoadAmmo ? EContactSupply::Ammo
			: Action == EContactSupplyAction::LoadFuel ? EContactSupply::Fuel
			: Action == EContactSupplyAction::LoadMedical ? EContactSupply::Medical : EContactSupply::Parts;
		if (Kind == EContactSupply::Ammo) { Vehicle->RearmGun(); }
		const int32 Room = ContactLogistics::VehicleCapacity(Vehicle, Kind) - ContactLogistics::GetCargo(Vehicle, Kind);
		if (Room <= 0) { Notice(FString::Printf(TEXT("The vehicle is already full of %s. %s"), ContactLogistics::SupplyName(Kind), *CargoLine())); return; }
		const int32 Batch = Kind == EContactSupply::Ammo ? 240 : (Kind == EContactSupply::Fuel ? 100 : (Kind == EContactSupply::Parts ? 60 : 20));
		const int32 Got = Base->Take(Kind, FMath::Min(Room, Batch));
		if (Got <= 0) { Notice(FString::Printf(TEXT("The main base has no %s left right now"), ContactLogistics::SupplyName(Kind))); return; }
		ContactLogistics::SetCargo(Vehicle, Kind, ContactLogistics::GetCargo(Vehicle, Kind) + Got);
		Notice(FString::Printf(TEXT("Loaded %d %s from the main base. %s"), Got, ContactLogistics::SupplyName(Kind), *CargoLine()));
		return;
	}

	if (Action == EContactSupplyAction::UnloadToForward)
	{
		AContactSupplyDepot* Forward = ContactLogistics::FindDepot(GetWorld(), At, Side, ContactLogistics::DepotReachCm, true);
		if (!Forward)
		{
			Notice(TEXT("No forward operating base nearby. Build one with the shovel (T), then unload here."));
			return;
		}
		int32 Moved = 0;
		for (int32 i = 0; i < static_cast<int32>(EContactSupply::Count); ++i)
		{
			const EContactSupply Kind = static_cast<EContactSupply>(i);
			const int32 Amount = ContactLogistics::GetCargo(Vehicle, Kind);
			if (Amount <= 0) { continue; }
			Forward->Add(Kind, Amount);
			ContactLogistics::SetCargo(Vehicle, Kind, 0);
			Moved += Amount;
		}
		Notice(Moved > 0
			? FString::Printf(TEXT("Delivered supplies to the forward base: ammo %d, fuel %d, medical %d, parts %d in stock"), Forward->Get(EContactSupply::Ammo), Forward->Get(EContactSupply::Fuel), Forward->Get(EContactSupply::Medical), Forward->Get(EContactSupply::Parts))
			: FString(TEXT("The vehicle has no supplies to unload")));
		return;
	}

	AContactSupplyDepot* Near = ContactLogistics::FindDepot(GetWorld(), At, Side, ContactLogistics::DepotReachCm);
	if (Action == EContactSupplyAction::Refuel)
	{
		const float Need = ContactLogistics::FuelTankCapacity - Vehicle->Fuel;
		if (Need < 1.f) { Notice(TEXT("The tank is already full")); return; }
		int32 Available = Vehicle->FuelCargo + (Near ? Near->Get(EContactSupply::Fuel) : 0);
		if (Available <= 0) { Notice(TEXT("No fuel here. Load fuel at the main base or deliver it to a forward base.")); return; }
		int32 Use = FMath::Min(FMath::CeilToInt(Need), Available);
		const int32 FromCargo = FMath::Min(Use, Vehicle->FuelCargo);
		Vehicle->FuelCargo -= FromCargo;
		if (Near && Use > FromCargo) { Near->Take(EContactSupply::Fuel, Use - FromCargo); }
		Vehicle->Fuel = FMath::Min(ContactLogistics::FuelTankCapacity, Vehicle->Fuel + Use);
		Notice(FString::Printf(TEXT("Refuelled with %d litres. Tank %.0f%%"), Use, Vehicle->Fuel));
		return;
	}
	if (Action == EContactSupplyAction::Repair)
	{
		float WorstPart = Vehicle->GetAirframeHealth();
	for (int32 i = 1; i < static_cast<int32>(EContactVehiclePart::Count); ++i) { WorstPart = FMath::Min(WorstPart, Vehicle->GetPartHealth(static_cast<EContactVehiclePart>(i))); }
	if (WorstPart >= 0.999f && !Vehicle->IsWrecked()) { Notice(TEXT("The vehicle is not damaged")); return; }
		const int32 Cost = 5;
		int32 FromCargo = FMath::Min(Cost, Vehicle->BuildCargo);
		int32 FromDepot = 0;
		if (FromCargo < Cost && Near) { FromDepot = FMath::Min(Cost - FromCargo, Near->Get(EContactSupply::Parts)); }
		if (FromCargo + FromDepot < Cost) { Notice(FString::Printf(TEXT("Repairs need %d repair parts. Bring them from the main base."), Cost)); return; }
		Vehicle->BuildCargo -= FromCargo;
		if (Near && FromDepot > 0) { Near->Take(EContactSupply::Parts, FromDepot); }
		Vehicle->RepairAirframe(0.5f);
		Notice(FString::Printf(TEXT("Repaired with %d parts. Condition %.0f%%"), Cost, Vehicle->GetAirframeHealth() * 100.f));
		return;
	}
	if (Action == EContactSupplyAction::TakeMedical)
	{
		int32 Got = 0;
		if (Vehicle->MedicalCargo > 0) { Got = FMath::Min(3, Vehicle->MedicalCargo); Vehicle->MedicalCargo -= Got; }
		else if (Near) { Got = Near->Take(EContactSupply::Medical, 3); }
		if (Got <= 0) { Notice(TEXT("No medical supplies here")); return; }
		MedicalSupplies += Got;
		Notice(FString::Printf(TEXT("+%d medical supplies (you carry %d)"), Got, MedicalSupplies));
		return;
	}
	if (Action == EContactSupplyAction::TakeParts)
	{
		int32 Got = 0;
		if (!Vehicle->TakeBuildCargo(ContactBuild::BuildPerTake, Got) || Got <= 0)
		{
			if (Near) { Got = Near->Take(EContactSupply::Parts, ContactBuild::BuildPerTake); }
		}
		if (Got <= 0) { Notice(TEXT("No repair parts here")); return; }
		BuildPoints += Got;
		Notice(FString::Printf(TEXT("+%d repair parts for construction (you carry %d)"), Got, BuildPoints));
	}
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
		S->ClientNotice(FString::Printf(TEXT("Shovel: %d construction supplies carried  [ ] cycle  fire places  T exits. Field works use supplies delivered from the main base."), BuildPoints));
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
	if (FVector::Dist(S->GetActorLocation(), Where) > ContactBuild::PlaceReachCm + 200.f) { return; }
	AContactSquadInfo* Squad = nullptr;
	if (const UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(GetWorld()))
	{
		if (const AController* C = S->GetController()) { Squad = Squads->FindSquadOf(C->PlayerState); }
	}
	if (FName(P->Id) == FName(TEXT("rally")) && !Squad)
	{
		S->ClientNotice(TEXT("A rally point belongs to a squad. Join or create a squad first."));
		return;
	}
	if (FName(P->Id) == FName(TEXT("fob")))
	{
		// A forward base is forward: it cannot be built inside a main base.
		if (AContactSupplyDepot* Base = ContactLogistics::FindDepot(GetWorld(), Where, S->GetFaction().Side, 15000.f))
		{
			if (Base->bMainBase && FVector::Dist2D(Base->GetActorLocation(), Where) < ContactLogistics::MainBaseReachCm) { S->ClientNotice(TEXT("A forward operating base has to be built away from the main base.")); return; }
		}
	}
	if (P->bLogistics)
	{
		FString Why;
		if (!ContactLogistics::PayForConstruction(S, Where, P->CostParts, P->CostAmmo, Why))
		{
			S->ClientNotice(Why);
			return;
		}
	}
	else if (BuildPoints < P->CostBuild)
	{
		S->ClientNotice(FString::Printf(TEXT("Need %d build points (have %d)"), P->CostBuild, BuildPoints));
		return;
	}
	const FTransform Xf(FRotator(0.f, YawDeg, 0.f), Where);
	AContactBuiltPiece* Piece = AContactBuiltPiece::SpawnAt(GetWorld(), FName(P->Id), Xf);
	if (!Piece) { return; }
	Piece->Side = S->GetFaction().Side;
	if (FName(P->Id) == FName(TEXT("rally")))
	{
		Piece->Squad = Squad;
		// One rally point per squad: the new one replaces the old one.
		for (TActorIterator<AContactBuiltPiece> It(GetWorld()); It; ++It)
		{
			if (*It != Piece && It->PieceId == FName(TEXT("rally")) && It->Squad == Squad) { It->Destroy(); }
		}
	}
	if (!P->bLogistics) { BuildPoints -= P->CostBuild; }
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
	UpdateShovel();
}

void UContactBuildComponent::UpdateShovel()
{
	AContactSoldier* S = GetSoldier();
	if (!S || GetNetMode() == NM_DedicatedServer) { return; }
	if (bBuilding && !Shovel)
	{
		Shovel = NewObject<UProceduralMeshComponent>(S, TEXT("Shovel"));
		Shovel->SetupAttachment(S->GetRootComponent());
		Shovel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shovel->SetCastShadow(true);
		Shovel->RegisterComponent();
		FContactMeshKit Kit;
		FContactMeshSection& Handle = Kit.Section(TEXT("Wood"));
		FContactMeshSection& Blade = Kit.Section(TEXT("Metal"));
		// The handle runs along local X; the blade is at the far end.
		Handle.AddCylinder(FTransform::Identity, -55, 45, 1.8, 1.8, 10);
		Handle.AddCylinder(FTransform(FRotator(0, 90, 0), FVector(-55, 0, 0)), -7, 7, 1.6, 1.6, 8);
		Blade.AddBox(FTransform(FRotator(0, 0, 0), FVector(56, 0, 0)), FVector(12, 9, 0.8));
		Blade.AddBox(FTransform(FRotator(0, 0, 0), FVector(69, 0, 0)), FVector(3, 6, 0.7));
		Blade.AddCylinder(FTransform::Identity, 42, 48, 2.4, 2.0, 10);
		Kit.Build(Shovel, false);
	}
	if (!Shovel) { return; }
	Shovel->SetVisibility(bBuilding);
	if (!bBuilding) { return; }
	// Held in front of the soldier, angled down toward the ground where the piece goes.
	FVector Eye = S->GetActorLocation();
	FRotator Look = S->GetActorRotation();
	if (const APlayerController* PC = Cast<APlayerController>(S->GetController()))
	{
		if (PC->IsLocalController()) { PC->GetPlayerViewPoint(Eye, Look); }
	}
	const FRotator Yaw(0, Look.Yaw, 0);
	const FVector At = Eye + Yaw.RotateVector(FVector(45, 28, -45));
	Shovel->SetWorldLocationAndRotation(At, FRotator(-55.f + FMath::Sin(GetWorld()->GetTimeSeconds() * 3.f) * 6.f, Look.Yaw, 0));
}
