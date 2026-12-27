// CONTACT - ContactSystems: seeded procedural buildings. See ContactProcBuilding.h.
#include "ContactProcBuilding.h"
#include "ContactLog.h"
#include "ContactDestruction.h"
#include "ContactInteractiveDoor.h"
#include "ContactMeshKit.h"
#include "ContactTerrain.h"
#include "ContactAudio.h"
#include "ProceduralMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"

AContactProcBuilding::AContactProcBuilding()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = false;
	SetNetCullDistanceSquared(500000.0 * 500000.0 / 100.0);
	SetCanBeDamaged(false);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Shell = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Shell"));
	Shell->SetupAttachment(Root);
	Shell->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Shell->SetCollisionResponseToAllChannels(ECR_Block);
	Shell->SetGenerateOverlapEvents(false);
	Shell->bUseComplexAsSimpleCollision = true;
	RoofMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoofMesh"));
	RoofMesh->SetupAttachment(Root);
	RoofMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	RoofMesh->SetCollisionResponseToAllChannels(ECR_Block);
	RoofMesh->SetGenerateOverlapEvents(false);
	RoofMesh->bUseComplexAsSimpleCollision = true;
	InteriorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("InteriorMesh"));
	InteriorMesh->SetupAttachment(Root);
	InteriorMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	InteriorMesh->SetCollisionResponseToAllChannels(ECR_Block);
	InteriorMesh->SetGenerateOverlapEvents(false);
	InteriorMesh->bUseComplexAsSimpleCollision = true;
	InteriorMesh->SetCastShadow(true);
	InteriorMesh->bAffectDistanceFieldLighting = false;
	DecorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("DecorMesh"));
	DecorMesh->SetupAttachment(Root);
	DecorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DecorMesh->SetGenerateOverlapEvents(false);
	DecorMesh->SetCastShadow(false);
	DecorMesh->bAffectDistanceFieldLighting = false;
	DecorMesh->bAffectDynamicIndirectLighting = false;
	InteriorLinerMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("InteriorLinerMesh"));
	InteriorLinerMesh->SetupAttachment(Root);
	InteriorLinerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InteriorLinerMesh->SetGenerateOverlapEvents(false);
	InteriorLinerMesh->SetCastShadow(false);
	InteriorLinerMesh->bAffectDistanceFieldLighting = false;
}

AContactProcBuilding* AContactProcBuilding::Spawn(UWorld* World, const FTransform& Where, int32 InSeed, bool bInApartment)
{
	if (!World) { return nullptr; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactProcBuilding* A = World->SpawnActorDeferred<AContactProcBuilding>(StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!A) { return nullptr; }
	A->Seed = InSeed;
	A->bApartment = bInApartment;
	A->FinishSpawning(Where);
	return A;
}

void AContactProcBuilding::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Rebuild();
}

void AContactProcBuilding::BeginPlay()
{
	Super::BeginPlay();
	// OnConstruction can run before this actor has authority, which builds the rooms and skips the destructible walls.
	// A second build, or walls left from an earlier construction, stacks a second shell. The outer shell breaks and the inner face stays.
	if (HasAuthority())
	{
		float Hx = 0.f, Hy = 0.f;
		FootprintHalf(Hx, Hy);
		ClearWallPanelsInFootprint(Hx, Hy);
		WallPanels.Reset();
		TotalWallCells = 0;
		bBuilt = false;
		bFreshWallSpawn = true;
	}
	Rebuild();
	UE_LOG(LogContact, Display, TEXT("CONTACT building %s rebuilt panels %d authority %d foot %.0fx%.0f"), *GetName(), WallPanels.Num(), HasAuthority() ? 1 : 0, FootHalf.X, FootHalf.Y);
	BindWallOwners();
	UE_LOG(LogContact, Display, TEXT("CONTACT building %s bound panels %d"), *GetName(), WallPanels.Num());
	RefreshInteriorLiner();
}

AContactDestructible* AContactProcBuilding::SpawnWallPanel(const FTransform& Local, int32 CellsAlong, int32 CellsHigh, float AlongCm, float ThickCm, float HighCm, FName Material, float StrengthJ)
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority() || CellsAlong < 1 || CellsHigh < 1) { return nullptr; }
	const FTransform WorldT = Local * GetActorTransform();
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactDestructible* Wall = World->SpawnActorDeferred<AContactDestructible>(AContactDestructible::StaticClass(), WorldT, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Wall) { return nullptr; }
	Wall->Grid = FIntVector(CellsAlong, 1, CellsHigh);
	Wall->CellCm = FVector(AlongCm / CellsAlong, ThickCm, HighCm / CellsHigh);
	const float CellVol = Wall->CellCm.X * Wall->CellCm.Y * Wall->CellCm.Z;
	Wall->CellStrengthJ = StrengthJ > 0.f ? StrengthJ : FMath::Clamp(CellVol * 0.22f + ThickCm * 70.f, 4200.f, 12000.f);
	Wall->MaterialName = Material;
	Wall->FinishSpawning(WorldT);
	Wall->SetOwner(this);
	WallPanels.Add(Wall);
	TotalWallCells += CellsAlong * CellsHigh;
	return Wall;
}

void AContactProcBuilding::AddGlassPane(const FVector& LocalCenter, const FRotator& LocalRot, float HalfW, float HalfH)
{
	if (!Root || HalfW < 4.f || HalfH < 4.f) { return; }
	UProceduralMeshComponent* Comp = NewObject<UProceduralMeshComponent>(this);
	Comp->SetupAttachment(Root);
	Comp->SetMobility(Root->Mobility.GetValue());
	Comp->SetRelativeLocationAndRotation(LocalCenter, LocalRot);
	Comp->SetCastShadow(false);
	Comp->SetGenerateOverlapEvents(false);
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetCollisionObjectType(ECC_WorldStatic);
	Comp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
	Comp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Comp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Comp->bUseComplexAsSimpleCollision = true;
	Comp->SetCullDistance(24000.f);

	FContactMeshKit Kit;
	FContactMeshSection& Sec = Kit.Section(TEXT("Obj_Glass"));
	Sec.MaterialName = TEXT("Obj_Glass");
	Sec.bCollide = true;
	Sec.AddBox(FTransform::Identity, FVector(0.9f, HalfW, HalfH));
	Kit.Build(Comp, true);
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Obj_Glass.MI_Obj_Glass")))
	{
		Comp->SetMaterial(0, Mat);
	}
	if (UPhysicalMaterial* PM = ContactMaterials::PhysicalFor(EContactSurface::Glass))
	{
		Comp->BodyInstance.SetPhysMaterialOverride(PM);
	}
	Comp->RegisterComponent();

	FWindowPane Pane;
	Pane.LocalCenter = LocalCenter;
	Pane.LocalRot = LocalRot;
	Pane.HalfSize = FVector2D(HalfW, HalfH);
	Pane.Mesh = Comp;
	Pane.bBroken = false;
	WindowPanes.Add(Pane);
}

void AContactProcBuilding::ShatterPaneLocal(int32 PaneIdx, const FVector& HitPoint, const FVector& HitDir, float SpeedCmS)
{
	if (!WindowPanes.IsValidIndex(PaneIdx) || WindowPanes[PaneIdx].bBroken) { return; }
	FWindowPane& Pane = WindowPanes[PaneIdx];
	Pane.bBroken = true;
	const float HW = static_cast<float>(Pane.HalfSize.X);
	const float HH = static_cast<float>(Pane.HalfSize.Y);

	if (Pane.Mesh)
	{
		// Disable collision so the opening is clear, and replace the intact glass with jagged perimeter teeth clinging to the frame.
		Pane.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pane.Mesh->ClearAllMeshSections();

		FRandomStream Rng(Seed * 92821 + PaneIdx * 31337);
		TArray<FVector> V; TArray<int32> Tri; TArray<FVector> Nr; TArray<FVector2D> UV;
		TArray<FLinearColor> Col; TArray<FProcMeshTangent> Tan;
		auto AddTooth = [&](const FVector2D& A, const FVector2D& B, const FVector2D& Tip)
		{
			const int32 Base = V.Num();
			V.Add(FVector(0.6f, A.X, A.Y));
			V.Add(FVector(0.6f, B.X, B.Y));
			V.Add(FVector(0.6f, Tip.X, Tip.Y));
			Nr.Append({ FVector(1, 0, 0), FVector(1, 0, 0), FVector(1, 0, 0) });
			UV.Append({ FVector2D(0, 0), FVector2D(1, 0), FVector2D(0.5f, 1) });
			Tri.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 1 }); // double-sided
		};
		// Top & bottom frame teeth.
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float YEdge = Side * HH;
			const int32 Count = 3;
			for (int32 k = 0; k < Count; ++k)
			{
				if (Rng.FRand() < 0.25f) { continue; }
				const float X0 = FMath::Lerp(-HW, HW, (k + Rng.FRandRange(0.f, 0.2f)) / Count);
				const float X1 = FMath::Lerp(-HW, HW, (k + Rng.FRandRange(0.75f, 1.f)) / Count);
				const float Depth = HH * Rng.FRandRange(0.14f, 0.34f);
				AddTooth(FVector2D(X0, YEdge), FVector2D(X1, YEdge), FVector2D(FMath::Lerp(X0, X1, Rng.FRandRange(0.25f, 0.75f)), YEdge - Side * Depth));
			}
		}
		// Left & right frame teeth.
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float XEdge = Side * HW;
			const int32 Count = 4;
			for (int32 k = 0; k < Count; ++k)
			{
				if (Rng.FRand() < 0.30f) { continue; }
				const float Y0 = FMath::Lerp(-HH, HH, (k + Rng.FRandRange(0.f, 0.2f)) / Count);
				const float Y1 = FMath::Lerp(-HH, HH, (k + Rng.FRandRange(0.75f, 1.f)) / Count);
				const float Depth = HW * Rng.FRandRange(0.18f, 0.42f);
				AddTooth(FVector2D(XEdge, Y0), FVector2D(XEdge, Y1), FVector2D(XEdge - Side * Depth, FMath::Lerp(Y0, Y1, Rng.FRandRange(0.25f, 0.75f))));
			}
		}
		if (V.Num() >= 3)
		{
			Pane.Mesh->CreateMeshSection_LinearColor(0, V, Tri, Nr, UV, Col, Tan, false);
			if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Obj_Glass.MI_Obj_Glass")))
			{
				Pane.Mesh->SetMaterial(0, Mat);
			}
		}
		else
		{
			Pane.Mesh->SetVisibility(false);
		}
	}

	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	const FTransform WorldT = FTransform(Pane.LocalRot, Pane.LocalCenter) * GetActorTransform();
	ContactExplosion::SpawnGlassShards(World, WorldT.GetLocation(), WorldT.Rotator(), HW, HH, HitPoint, HitDir, SpeedCmS);
	if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World))
	{
		Audio->PlayAt(ContactAudio::ESound::BulletImpact, HitPoint, 1.25f, EContactSurface::Glass, true);
	}
}

bool AContactProcBuilding::TryShatterComponent(UPrimitiveComponent* HitComp, const FVector& HitPoint, const FVector& HitDir, float SpeedCmS)
{
	if (!HitComp) { return false; }
	for (int32 i = 0; i < WindowPanes.Num(); ++i)
	{
		if (!WindowPanes[i].bBroken && WindowPanes[i].Mesh == HitComp)
		{
			if (HasAuthority()) { MulticastShatterPane(i, HitPoint, HitDir.GetSafeNormal(), SpeedCmS); }
			else { ShatterPaneLocal(i, HitPoint, HitDir.GetSafeNormal(), SpeedCmS); }
			return true;
		}
	}
	return false;
}

void AContactProcBuilding::ShatterNear(const FVector& Center, float RadiusCm)
{
	if (RadiusCm <= 1.f) { return; }
	const float R2 = RadiusCm * RadiusCm;
	for (int32 i = 0; i < WindowPanes.Num(); ++i)
	{
		if (WindowPanes[i].bBroken) { continue; }
		const FVector PaneWorld = GetActorTransform().TransformPosition(WindowPanes[i].LocalCenter);
		const FVector Delta = PaneWorld - Center;
		if (Delta.SizeSquared() <= R2)
		{
			const FVector Dir = Delta.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Delta.GetSafeNormal();
			const float Speed = FMath::Lerp(680.f, 220.f, FMath::Clamp(static_cast<float>(Delta.Size()) / RadiusCm, 0.f, 1.f));
			if (HasAuthority()) { MulticastShatterPane(i, PaneWorld, Dir, Speed); }
			else { ShatterPaneLocal(i, PaneWorld, Dir, Speed); }
		}
	}
}

void AContactProcBuilding::MulticastShatterPane_Implementation(int32 PaneIdx, FVector_NetQuantize HitPoint, FVector_NetQuantizeNormal HitDir, float SpeedCmS)
{
	ShatterPaneLocal(PaneIdx, FVector(HitPoint), FVector(HitDir), SpeedCmS);
}

void AContactProcBuilding::RefreshInteriorLiner()
{
	if (!InteriorLinerMesh) { return; }
	InteriorLinerMesh->ClearAllMeshSections();
	TArray<FVector> V; TArray<int32> Tri; TArray<FVector> Nr; TArray<FVector2D> UV; TArray<FLinearColor> Col;
	const FTransform Inv = GetActorTransform().Inverse();
	const FVector BuildingCenter = GetActorLocation();
	auto AddFace = [&](const FVector& C, const FVector& X, const FVector& Y, const FVector& Z)
	{
		const int32 B = V.Num();
		const FVector Corners[4] = { C - X - Z, C + X - Z, C + X + Z, C - X + Z };
		const FVector Normal = FVector::CrossProduct(X, Z).GetSafeNormal();
		for (int32 k = 0; k < 4; ++k)
		{
			V.Add(Corners[k]);
			Nr.Add(Normal);
			UV.Add(FVector2D(Corners[k].X / 100.0, Corners[k].Z / 100.0));
			Col.Add(FLinearColor::White);
		}
		Tri.Add(B); Tri.Add(B + 1); Tri.Add(B + 2);
		Tri.Add(B); Tri.Add(B + 2); Tri.Add(B + 3);
		(void)Y;
	};
	if (UWorld* World = GetWorld())
	{
		if (WallPanels.Num() == 0)
		{
			for (TActorIterator<AContactDestructible> It(World); It; ++It)
			{
				if (It->GetOwner() == this) { WallPanels.Add(*It); }
			}
		}
		float Hx = FootHalf.X, Hy = FootHalf.Y;
		if (Hx < 1.f || Hy < 1.f) { FootprintHalf(Hx, Hy); }
		for (AContactDestructible* Panel : WallPanels)
		{
			if (!Panel || Panel->CellCm.Y < 18.f || !PanelInsideFootprint(Panel, Hx, Hy)) { continue; }   // exterior walls of this building only
			const FVector AxisX = Panel->GetActorTransform().GetUnitAxis(EAxis::X);
			const FVector AxisZ = Panel->GetActorTransform().GetUnitAxis(EAxis::Z);
			FVector Inward = Panel->GetActorTransform().GetUnitAxis(EAxis::Y);
			if (FVector::DotProduct(Inward, BuildingCenter - Panel->GetActorLocation()) < 0.f) { Inward = -Inward; }
			for (int32 Z = 0; Z < Panel->Grid.Z; ++Z)
			{
				for (int32 X = 0; X < Panel->Grid.X; ++X)
				{
					if (!Panel->IsCellAlive(X, 0, Z)) { continue; }
					const FVector WorldC = Panel->CellCenterWorld(X, 0, Z) + Inward * (Panel->CellCm.Y * 0.5f + 0.7f);
					const FVector LocalC = Inv.TransformPosition(WorldC);
					const FVector LocalX = Inv.TransformVector(AxisX * Panel->CellCm.X * 0.5f);
					const FVector LocalZ = Inv.TransformVector(AxisZ * Panel->CellCm.Z * 0.5f);
					AddFace(LocalC, LocalX, FVector::ZeroVector, LocalZ);
					AddFace(LocalC, -LocalX, FVector::ZeroVector, LocalZ);   // both sides so the plaster reads from inside
				}
			}
		}
	}
	if (V.Num() > 0)
	{
		InteriorLinerMesh->CreateMeshSection_LinearColor(0, V, Tri, Nr, UV, Col, TArray<FProcMeshTangent>(), false);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), *InteriorWallMaterial.ToString(), *InteriorWallMaterial.ToString())))
		{
			InteriorLinerMesh->SetMaterial(0, M);
		}
	}
	InteriorLinerMesh->SetCullDistance(6500.f);
}

bool AContactProcBuilding::OwnsWallPanel(const AContactDestructible* Panel) const
{
	if (!Panel) { return false; }
	if (Panel->GetOwner() == this) { return true; }
	for (const AContactDestructible* Owned : WallPanels)
	{
		if (Owned == Panel) { return true; }
	}
	return false;
}

void AContactProcBuilding::FootprintHalf(float& Hx, float& Hy) const
{
	FRandomStream Rng(Seed);
	const float W = bApartment ? Rng.FRandRange(900.f, 1600.f) : Rng.FRandRange(480.f, 980.f);
	const float D = bApartment ? Rng.FRandRange(700.f, 1200.f) : Rng.FRandRange(520.f, 1150.f);
	Hx = D * 0.5f;
	Hy = W * 0.5f;
}

bool AContactProcBuilding::PanelInsideFootprint(const AContactDestructible* Panel, float Hx, float Hy) const
{
	if (!Panel) { return false; }
	const FVector Local = GetActorTransform().InverseTransformPosition(Panel->GetActorLocation());
	return FMath::Abs(Local.X) < Hx + 80.f && FMath::Abs(Local.Y) < Hy + 80.f;
}

void AContactProcBuilding::ClearWallPanelsInFootprint(float Hx, float Hy)
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) { return; }
	TArray<AContactDestructible*> Drop;
	for (TActorIterator<AContactDestructible> It(World); It; ++It)
	{
		AContactDestructible* Panel = *It;
			if (!Panel || Panel->IsActorBeingDestroyed()) { continue; }
			const bool bInside = PanelInsideFootprint(Panel, Hx, Hy);
			const bool bMine = bInside && (Panel->GetOwner() == this || WallPanels.Contains(Panel));
			const bool bLooseInside = bInside && Panel->GetOwner() == nullptr;
			if (bMine || bLooseInside) { Drop.Add(Panel); }
	}
	for (AContactDestructible* Panel : Drop) { if (Panel) { Panel->Destroy(); } }
	UE_LOG(LogContact, Display, TEXT("CONTACT building %s cleared %d wall panels at %s"), *GetName(), Drop.Num(), *GetActorLocation().ToCompactString());
}

void AContactProcBuilding::BindWallOwners()
{
	float Hx = FootHalf.X, Hy = FootHalf.Y;
	if (Hx < 1.f || Hy < 1.f) { FootprintHalf(Hx, Hy); }
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AContactDestructible> It(World); It; ++It)
		{
			AContactDestructible* Panel = *It;
			if (!Panel || Panel->IsActorBeingDestroyed()) { continue; }
			if (Panel->GetOwner() == this && PanelInsideFootprint(Panel, Hx, Hy)) { WallPanels.AddUnique(Panel); }
		}
	}
	for (int32 i = WallPanels.Num() - 1; i >= 0; --i)
	{
		AContactDestructible* Panel = WallPanels[i];
		if (!Panel || Panel->IsActorBeingDestroyed()) { WallPanels.RemoveAt(i); continue; }
		if (WallPanels.Find(Panel) != i) { WallPanels.RemoveAt(i); continue; }
		if (!PanelInsideFootprint(Panel, Hx, Hy))
		{
			const FVector Local = GetActorTransform().InverseTransformPosition(Panel->GetActorLocation());
			UE_LOG(LogContact, Display, TEXT("CONTACT bind drop outside %s local %s foot %.0fx%.0f"), *Panel->GetName(), *Local.ToCompactString(), Hx, Hy);
			if (Panel->GetOwner() == this) { Panel->SetOwner(nullptr); }
			WallPanels.RemoveAt(i);
			continue;
		}
		Panel->SetOwner(this);
		const FVector PanelSize(Panel->Grid.X * Panel->CellCm.X, Panel->CellCm.Y, Panel->Grid.Z * Panel->CellCm.Z);
		for (int32 j = 0; j < i; ++j)
		{
			AContactDestructible* Other = WallPanels[j];
			if (!Other || Other == Panel) { continue; }
			const FVector OtherSize(Other->Grid.X * Other->CellCm.X, Other->CellCm.Y, Other->Grid.Z * Other->CellCm.Z);
			// Copies sit on top of each other. Window sills, headers, and neighbouring segments are farther apart than a stacked copy.
			const bool bSameWall = FVector::DistSquared(Other->GetActorLocation(), Panel->GetActorLocation()) < 28.f * 28.f
				&& FMath::Abs(OtherSize.X - PanelSize.X) < 40.f
				&& FMath::Abs(OtherSize.Z - PanelSize.Z) < 40.f
				&& FMath::IsNearlyEqual(Other->CellCm.Y, Panel->CellCm.Y, 8.f);
			if (bSameWall)
			{
				UE_LOG(LogContact, Display, TEXT("CONTACT bind drop stacked %s onto %s dist %.1f"), *Panel->GetName(), *Other->GetName(), FVector::Dist(Other->GetActorLocation(), Panel->GetActorLocation()));
				Panel->Destroy();
				WallPanels.RemoveAt(i);
				break;
			}
		}
	}
}

void AContactProcBuilding::AdoptLooseWallPanels(float Hx, float Hy)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	const FTransform Inv = GetActorTransform().Inverse();
	for (TActorIterator<AContactDestructible> It(World); It; ++It)
	{
		AContactDestructible* Panel = *It;
		if (!Panel || Panel->IsActorBeingDestroyed() || OwnsWallPanel(Panel)) { continue; }
		if (Panel->GetOwner() && Panel->GetOwner() != this) { continue; }
		const FVector Local = Inv.TransformPosition(Panel->GetActorLocation());
		const bool bInside = FMath::Abs(Local.X) < Hx - 8.f && FMath::Abs(Local.Y) < Hy - 8.f;
		const bool bOnShell = (FMath::Abs(FMath::Abs(Local.X) - Hx) < 70.f && FMath::Abs(Local.Y) < Hy + 30.f)
			|| (FMath::Abs(FMath::Abs(Local.Y) - Hy) < 70.f && FMath::Abs(Local.X) < Hx + 30.f);
		if (!bInside && !bOnShell) { continue; }
		Panel->SetOwner(this);
		WallPanels.AddUnique(Panel);
		TotalWallCells += Panel->GetCellCount();
	}
}

void AContactProcBuilding::MirrorWallDamage(AContactDestructible* Source, const FVector& Around, float RadiusCm)
{
	if (!Source || RadiusCm <= 1.f) { return; }
	static bool bMirroring = false;
	if (bMirroring) { return; }
	bMirroring = true;
	TArray<FVector> Holes;
	for (int32 Z = 0; Z < Source->Grid.Z; ++Z)
	{
		for (int32 X = 0; X < Source->Grid.X; ++X)
		{
			if (Source->IsCellAlive(X, 0, Z)) { continue; }
			const FVector C = Source->CellCenterWorld(X, 0, Z);
			if (FVector::DistSquared(C, Around) <= FMath::Square(RadiusCm + 40.f)) { Holes.Add(C); }
		}
	}
	const float HoleR = FMath::Max(Source->CellCm.X, Source->CellCm.Z) * 0.72f;
	TArray<AContactDestructible*> Targets = WallPanels;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AContactDestructible> It(World); It; ++It)
		{
			if (It->GetOwner() == this) { Targets.AddUnique(*It); }
		}
	}
	for (AContactDestructible* Panel : Targets)
	{
		if (!Panel || Panel == Source) { continue; }
		const FVector SrcSize(Source->Grid.X * Source->CellCm.X, Source->CellCm.Y, Source->Grid.Z * Source->CellCm.Z);
		const FVector PanelSize(Panel->Grid.X * Panel->CellCm.X, Panel->CellCm.Y, Panel->Grid.Z * Panel->CellCm.Z);
		const bool bStackedCopy = FVector::DistSquared(Panel->GetActorLocation(), Source->GetActorLocation()) < FMath::Square(90.f)
			&& FMath::Abs(PanelSize.X - SrcSize.X) < 40.f
			&& FMath::Abs(PanelSize.Z - SrcSize.Z) < 40.f
			&& FMath::IsNearlyEqual(Panel->CellCm.Y, Source->CellCm.Y, 8.f);
		if (!bStackedCopy) { continue; }
		for (const FVector& Hole : Holes) { Panel->BreakCellsNear(Hole, HoleR); }
	}
	bMirroring = false;
}

int32 AContactProcBuilding::GetInteriorLinerTriangleCount() const
{
	if (!InteriorLinerMesh) { return 0; }
	int32 Tris = 0;
	for (int32 s = 0; s < InteriorLinerMesh->GetNumSections(); ++s)
	{
		if (const FProcMeshSection* Sec = InteriorLinerMesh->GetProcMeshSection(s)) { Tris += Sec->ProcIndexBuffer.Num() / 3; }
	}
	return Tris;
}

void AContactProcBuilding::NotifyWallDamaged(const FVector& BlastCenter)
{
	RefreshInteriorLiner();
	if (!HasAuthority() || bRoofCollapsed || TotalWallCells <= 0) { return; }
	int32 Alive = 0;
	for (const AContactDestructible* Panel : WallPanels)
	{
		if (Panel) { Alive += Panel->GetAliveCount(); }
	}
	const float Surviving = static_cast<float>(Alive) / static_cast<float>(TotalWallCells);
	if (Surviving < 0.62f)
	{
		bRoofCollapsed = true;
		ShatterNear(GetActorTransform().TransformPosition(FVector(0.f, 0.f, RoofBaseZ * 0.5f)), 2200.f);
		MulticastCollapseRoof(BlastCenter);
	}
}

void AContactProcBuilding::MulticastCollapseRoof_Implementation(FVector_NetQuantize BlastCenter)
{
	CollapseRoofLocal(FVector(BlastCenter));
}

void AContactProcBuilding::CollapseRoofLocal(const FVector& BlastCenter)
{
	bRoofCollapsed = true;
	if (RoofMesh)
	{
		RoofMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		RoofMesh->SetVisibility(false, true);
	}
	if (UWorld* World = GetWorld())
	{
		ContactExplosion::SpawnRoofCollapse(World, GetActorTransform(), RoofHalfSize, RoofBaseZ, RoofThickCm, RoofMaterialName, BlastCenter, Seed);
	}
}

void AContactProcBuilding::Rebuild()
{
	if (bBuilt || !Shell) { return; }
	bBuilt = true;

	FRandomStream Rng(Seed);
	const bool bApt = bApartment;
	const float W = bApt ? Rng.FRandRange(900.f, 1600.f) : Rng.FRandRange(480.f, 980.f);
	const float D = bApt ? Rng.FRandRange(700.f, 1200.f) : Rng.FRandRange(520.f, 1150.f);
	const int32 Storeys = bApt ? Rng.RandRange(2, 4) : 1;
	const float StoreyH = bApt ? Rng.FRandRange(290.f, 330.f) : Rng.FRandRange(290.f, 380.f);
	const float H = StoreyH * Storeys;
	const float Wall = bApt ? Rng.FRandRange(28.f, 38.f) : Rng.FRandRange(24.f, 34.f);
	const float DoorW = Rng.FRandRange(95.f, 120.f);
	const float DoorH = Rng.FRandRange(205.f, 225.f);
	const int32 WinPerSide = bApt ? Rng.RandRange(2, 4) : Rng.RandRange(1, 3);
	const float WinW = bApt ? Rng.FRandRange(90.f, 130.f) : Rng.FRandRange(75.f, 115.f);
	const float WinH = bApt ? Rng.FRandRange(100.f, 130.f) : Rng.FRandRange(85.f, 120.f);
	const float WinSill = Rng.FRandRange(85.f, 110.f);
	const float RoofOver = bApt ? Rng.FRandRange(8.f, 20.f) : Rng.FRandRange(35.f, 70.f);
	const float RoofThick = bApt ? Rng.FRandRange(18.f, 26.f) : Rng.FRandRange(16.f, 24.f);
	const bool bPitchRoof = !bApt && Rng.FRand() > 0.22f;
	const float Pitch = bPitchRoof ? Rng.FRandRange(55.f, 110.f) : 0.f;
	const bool bChimney = !bApt && bPitchRoof && Rng.FRand() > 0.45f;
	const float FoundH = bApt ? Rng.FRandRange(28.f, 45.f) : Rng.FRandRange(18.f, 32.f);
	const float FoundOver = Rng.FRandRange(8.f, 18.f);
	const float Trim = Rng.FRandRange(8.f, 14.f);
	const FName WallMat = bApt ? TEXT("Concrete") : TEXT("Obj_Brick");
	const FName FloorMat = bApt ? TEXT("Concrete") : TEXT("Wood");
	const FName RoofMat = bApt ? TEXT("Concrete") : TEXT("Wood");

	FContactMeshKit Kit;
	FContactMeshSection& FloorSec = Kit.Section(FloorMat);
	FloorSec.MaterialName = FloorMat;
	FContactMeshSection& Conc = Kit.Section(TEXT("Concrete"));
	Conc.MaterialName = TEXT("Concrete");
	FContactMeshSection& Wood = Kit.Section(TEXT("Int_WoodOak"));
	Wood.MaterialName = TEXT("Int_WoodOak");
	FContactMeshSection& Brick = Kit.Section(TEXT("Obj_Brick"));
	Brick.MaterialName = TEXT("Obj_Brick");
	const float Hx = D * 0.5f, Hy = W * 0.5f;
	FootHalf = FVector2D(Hx, Hy);
	const float FloorZ = FoundH;

	// Foundation plinth (slightly proud of the walls).
	Conc.AddBox(FTransform(FVector(0.f, 0.f, FoundH * 0.5f)), FVector(Hx + FoundOver, Hy + FoundOver, FoundH * 0.5f));

	// Floor slab on top of the plinth.
	FloorSec.AddBox(FTransform(FVector(0.f, 0.f, FloorZ + Wall * 0.35f)), FVector(Hx - 2.f, Hy - 2.f, Wall * 0.35f));

	// Doorstep / porch slab at the front (−X).
	{
		const float StepD = Rng.FRandRange(55.f, 90.f);
		const float StepH = FMath::Max(10.f, FoundH * 0.55f);
		Conc.AddBox(FTransform(FVector(-Hx - StepD * 0.35f, 0.f, StepH * 0.5f)), FVector(StepD * 0.5f, DoorW * 0.55f + 20.f, StepH * 0.5f));
	}

	// Corner quoins — stop at the wall plate so they do not poke through the roof.
	{
		FContactMeshSection& Quoin = bApt ? Conc : Brick;
		const float QH = H * 0.48f;
		const float QZ = FloorZ + QH;
		for (int32 sx = -1; sx <= 1; sx += 2)
		{
			for (int32 sy = -1; sy <= 1; sy += 2)
			{
				Quoin.AddBox(FTransform(FVector(sx * (Hx - Wall * 0.25f), sy * (Hy - Wall * 0.25f), QZ)),
					FVector(Wall * 0.5f, Wall * 0.5f, QH));
			}
		}
	}

	// Door frame (wood jambs + head) sitting in the front opening.
	{
		const float Jamb = Trim;
		const float FrameZ0 = FloorZ;
		const float FrameDepth = Wall * 0.55f;
		const float FrameX = -Hx + Wall * 0.5f;
		Wood.AddBox(FTransform(FVector(FrameX, -(DoorW * 0.5f + Jamb * 0.5f), FrameZ0 + DoorH * 0.5f)),
			FVector(FrameDepth, Jamb * 0.5f, DoorH * 0.5f + Jamb));
		Wood.AddBox(FTransform(FVector(FrameX, +(DoorW * 0.5f + Jamb * 0.5f), FrameZ0 + DoorH * 0.5f)),
			FVector(FrameDepth, Jamb * 0.5f, DoorH * 0.5f + Jamb));
		Wood.AddBox(FTransform(FVector(FrameX, 0.f, FrameZ0 + DoorH + Jamb * 0.5f)),
			FVector(FrameDepth, DoorW * 0.5f + Jamb, Jamb * 0.5f));
	}

	// Door leaf — interactive hinged door (F to open/close). Spawned on the server only.
	if (HasAuthority() && GetWorld())
	{
		const float LeafT = 5.f;
		const float LeafW = DoorW - 6.f;
		const float LeafH = DoorH - 8.f;
		const float HingeY = -DoorW * 0.5f + 4.f;
		const FTransform LocalHinge(FRotator::ZeroRotator, FVector(-Hx + Wall * 0.15f, HingeY, FloorZ + 4.f));
		AContactInteractiveDoor::Spawn(GetWorld(), LocalHinge * GetActorTransform(), LeafW, LeafH, LeafT, this);
	}

	// Window frames + glass for each storey / side opening (visual only; wall gaps stay).
	auto AddWindowDressing = [&](float Cx, float Cy, float YawDeg, float SillZ, float WW, float WH)
	{
		const FRotator Yaw(0.f, YawDeg, 0.f);
		const FVector N = Yaw.RotateVector(FVector(1.f, 0.f, 0.f));
		const FVector Along = Yaw.RotateVector(FVector(0.f, 1.f, 0.f));
		const FVector C = FVector(Cx, Cy, SillZ + WH * 0.5f) + N * (Wall * 0.15f);
		const float Frame = Trim * 0.85f;
		// Frame: left, right, sill, head.
		Wood.AddBox(FTransform(Yaw, C + Along * (-WW * 0.5f)), FVector(Wall * 0.22f, Frame * 0.5f, WH * 0.5f + Frame));
		Wood.AddBox(FTransform(Yaw, C + Along * (+WW * 0.5f)), FVector(Wall * 0.22f, Frame * 0.5f, WH * 0.5f + Frame));
		Wood.AddBox(FTransform(Yaw, C + FVector(0.f, 0.f, -WH * 0.5f)), FVector(Wall * 0.22f, WW * 0.5f, Frame * 0.5f));
		Wood.AddBox(FTransform(Yaw, C + FVector(0.f, 0.f, +WH * 0.5f)), FVector(Wall * 0.22f, WW * 0.5f, Frame * 0.5f));
		// Mullion.
		Wood.AddBox(FTransform(Yaw, C), FVector(Wall * 0.18f, Frame * 0.35f, WH * 0.5f));
		// Individual shatterable glass panes (two lights).
		AddGlassPane(C + Along * (-WW * 0.22f), Yaw, WW * 0.18f, WH * 0.38f);
		AddGlassPane(C + Along * (+WW * 0.22f), Yaw, WW * 0.18f, WH * 0.38f);
		// Exterior sill ledge.
		Conc.AddBox(FTransform(Yaw, C + N * (Wall * 0.35f) + FVector(0.f, 0.f, -WH * 0.5f - Frame)), FVector(8.f, WW * 0.55f, 4.f));
	};

	TArray<float> SideWinCenters;
	for (int32 i = 0; i < WinPerSide; ++i)
	{
		SideWinCenters.Add(FMath::Lerp(-Hx + Wall + WinW, Hx - Wall - WinW, (i + 1.f) / (WinPerSide + 1.f)));
	}
	for (int32 Storey = 0; Storey < Storeys; ++Storey)
	{
		const float StoreyBase = FloorZ + Storey * StoreyH;
		const float Sill = StoreyBase + (Storey == 0 ? WinSill : 90.f);
		const float SideSigns[2] = { -1.f, +1.f };
		for (float Sign : SideSigns)
		{
			const float Yc = Sign * (Hy - Wall * 0.5f);
			// Dressing uses +X = outward: +Y face → 90°, −Y face → −90° (wall panels use a different axis).
			const float Yaw = Sign > 0.f ? 90.f : -90.f;
			for (float Cx : SideWinCenters)
			{
				AddWindowDressing(Cx, Yc, Yaw, Sill, WinW, WinH);
			}
		}
		// Occasional front/back windows (not on the door bay). Front −X → 180°, back +X → 0°.
		if (Storey > 0 || bApt)
		{
			const float FrontSill = Sill;
			AddWindowDressing(-Hx + Wall * 0.5f, -Hy * 0.35f, 180.f, FrontSill, WinW * 0.9f, WinH);
			AddWindowDressing(-Hx + Wall * 0.5f, +Hy * 0.35f, 180.f, FrontSill, WinW * 0.9f, WinH);
			AddWindowDressing(+Hx - Wall * 0.5f, 0.f, 0.f, FrontSill, WinW * 1.1f, WinH);
		}
	}

	// Roof, gables, and chimney live in their own mesh kit so they can collapse into tumbling slabs when walls fail.
	FContactMeshKit RoofKit;
	FContactMeshSection& RSec = RoofKit.Section(RoofMat);
	RSec.MaterialName = RoofMat;
	FContactMeshSection& RConc = RoofKit.Section(TEXT("Concrete"));
	RConc.MaterialName = TEXT("Concrete");
	FContactMeshSection& RWood = RoofKit.Section(TEXT("Wood"));
	RWood.MaterialName = TEXT("Wood");
	FContactMeshSection& RBrick = RoofKit.Section(TEXT("Obj_Brick"));
	RBrick.MaterialName = TEXT("Obj_Brick");

	const float WallTop = FloorZ + H;
	RoofHalfSize = FVector2D(Hx + RoofOver, Hy + RoofOver);
	RoofBaseZ = WallTop;
	RoofThickCm = RoofThick;
	RoofMaterialName = RoofMat;

	if (bPitchRoof)
	{
		const float Rise = FMath::Clamp(Pitch, 50.f, 100.f);
		const float SpanY = Hy + RoofOver;                         // horizontal run ridge → eave
		const float Ang = FMath::RadiansToDegrees(FMath::Atan2(Rise, SpanY));
		const float SlopeHalf = 0.5f * FMath::Sqrt(SpanY * SpanY + Rise * Rise);
		const float MidZ = WallTop + Rise * 0.5f;
		// Roll signs: left (−Y) uses −Ang, right uses +Ang so the high edges meet at the ridge (not a valley).
		RSec.AddBox(FTransform(FRotator(0.f, 0.f, -Ang), FVector(0.f, -SpanY * 0.5f, MidZ)),
			FVector(Hx + RoofOver, SlopeHalf, RoofThick * 0.5f));
		RSec.AddBox(FTransform(FRotator(0.f, 0.f, +Ang), FVector(0.f, +SpanY * 0.5f, MidZ)),
			FVector(Hx + RoofOver, SlopeHalf, RoofThick * 0.5f));
		// Ridge board along the peak.
		RWood.AddBox(FTransform(FVector(0.f, 0.f, WallTop + Rise + RoofThick * 0.35f)),
			FVector(Hx + RoofOver + 2.f, 8.f, 5.f));
		// Stepped gable fills under each pitch (front −X / back +X).
		auto FillGable = [&](float XSign)
		{
			const float Xc = XSign * (Hx - Wall * 0.45f);
			for (int32 Step = 0; Step < 5; ++Step)
			{
				const float T0 = static_cast<float>(Step) / 5.f;
				const float T1 = static_cast<float>(Step + 1) / 5.f;
				const float Z0 = WallTop + Rise * T0;
				const float Z1 = WallTop + Rise * T1;
				const float HalfY = Hy * (1.f - (T0 + T1) * 0.5f);
				if (HalfY < 12.f) { continue; }
				RBrick.AddBox(FTransform(FVector(Xc, 0.f, (Z0 + Z1) * 0.5f)),
					FVector(Wall * 0.4f, HalfY, (Z1 - Z0) * 0.5f));
			}
		};
		FillGable(-1.f);
		FillGable(+1.f);
		if (bChimney)
		{
			const float ChimX = Rng.FRandRange(-Hx * 0.25f, Hx * 0.25f);
			const float ChimY = (Hy * 0.35f) * (Rng.FRand() > 0.5f ? 1.f : -1.f);
			const float ChimBase = WallTop + Rise * 0.35f;
			const float ChimH = Rise * 0.75f + Rng.FRandRange(40.f, 80.f);
			RBrick.AddBox(FTransform(FVector(ChimX, ChimY, ChimBase + ChimH * 0.5f)), FVector(26.f, 26.f, ChimH * 0.5f));
			RConc.AddBox(FTransform(FVector(ChimX, ChimY, ChimBase + ChimH + 5.f)), FVector(32.f, 32.f, 7.f));
		}
	}
	else
	{
		// Flat roof deck + parapet sitting ON the deck edge (not floating outside it).
		const float DeckZ = WallTop + RoofThick * 0.5f;
		RSec.AddBox(FTransform(FVector(0.f, 0.f, DeckZ)), FVector(Hx + RoofOver, Hy + RoofOver, RoofThick * 0.5f));
		const float Para = Rng.FRandRange(32.f, 52.f);
		const float ParaZ = WallTop + RoofThick + Para * 0.5f;
		const float EdgeX = Hx + RoofOver - 6.f;
		const float EdgeY = Hy + RoofOver - 6.f;
		RConc.AddBox(FTransform(FVector(0.f, -EdgeY, ParaZ)), FVector(EdgeX + 6.f, 7.f, Para * 0.5f));
		RConc.AddBox(FTransform(FVector(0.f, +EdgeY, ParaZ)), FVector(EdgeX + 6.f, 7.f, Para * 0.5f));
		RConc.AddBox(FTransform(FVector(-EdgeX, 0.f, ParaZ)), FVector(7.f, EdgeY, Para * 0.5f));
		RConc.AddBox(FTransform(FVector(+EdgeX, 0.f, ParaZ)), FVector(7.f, EdgeY, Para * 0.5f));
	}

	Kit.Build(Shell, true);
	Shell->SetCullDistance(28000.f);
	if (RoofMesh)
	{
		RoofKit.Build(RoofMesh, true);
		RoofMesh->SetCullDistance(28000.f);
	}

	BuildInterior(Rng, Hx, Hy, Wall, FloorZ, StoreyH, Storeys, DoorW, DoorH, SideWinCenters, WinW, WinH, WinSill, bApt);

	if (!HasAuthority()) { return; }

	if (!bFreshWallSpawn) { AdoptLooseWallPanels(Hx, Hy); }
	if (bFreshWallSpawn)
	{
		// BeginPlay clears the old shell, but a wall that was still owned by this building can survive that sweep.
		// Those leftovers are the inner face that stays intact after the outer wall breaks.
		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<AContactDestructible> It(World); It; ++It)
			{
				AContactDestructible* Panel = *It;
				if (!Panel || Panel->IsActorBeingDestroyed() || Panel->CellCm.Y < 18.f) { continue; }
				if (Panel->GetOwner() != this && !WallPanels.Contains(Panel)) { continue; }
				if (!PanelInsideFootprint(Panel, Hx, Hy)) { continue; }
				UE_LOG(LogContact, Display, TEXT("CONTACT leftover exterior %s owner %s loc %s thick %.1f"),
					*Panel->GetName(), Panel->GetOwner() ? *Panel->GetOwner()->GetName() : TEXT("none"),
					*Panel->GetActorLocation().ToCompactString(), Panel->CellCm.Y);
				Panel->Destroy();
				WallPanels.Remove(Panel);
			}
		}
	}
	int32 ExistingExterior = 0;
	for (AContactDestructible* Panel : WallPanels)
	{
		if (Panel && !Panel->IsActorBeingDestroyed() && Panel->CellCm.Y >= 18.f) { ++ExistingExterior; }
	}
	UE_LOG(LogContact, Display, TEXT("CONTACT building %s before exterior spawn panels %d existingExterior %d fresh %d"), *GetName(), WallPanels.Num(), ExistingExterior, bFreshWallSpawn ? 1 : 0);
	if (bFreshWallSpawn)
	{
		for (AContactDestructible* Panel : WallPanels)
		{
			if (!Panel) { continue; }
			const FVector Local = GetActorTransform().InverseTransformPosition(Panel->GetActorLocation());
			UE_LOG(LogContact, Display, TEXT("CONTACT fresh panel %s thick %.1f dying %d inside %d owner %s local %s"),
				*Panel->GetName(), Panel->CellCm.Y, Panel->IsActorBeingDestroyed() ? 1 : 0,
				PanelInsideFootprint(Panel, Hx, Hy) ? 1 : 0,
				Panel->GetOwner() ? *Panel->GetOwner()->GetName() : TEXT("none"), *Local.ToCompactString());
		}
	}
	if (!bFreshWallSpawn && ExistingExterior > 0)
	{
		BindWallOwners();
		RefreshInteriorLiner();
		return;
	}
	bFreshWallSpawn = false;

	auto Cells = [](float Len, float Prefer) -> int32 { return FMath::Clamp(FMath::RoundToInt(Len / (Prefer * 0.74f)), 2, 32); };
	const float WallBaseZ = FloorZ;

	// Front wall (−X): leaves a door opening; lintel above. Wall panels sit on the foundation.
	{
		const float Side = (W - DoorW) * 0.5f;
		const int32 NZ = Cells(H, 28.f);
		if (Side > Wall)
		{
			const int32 NX = Cells(Side, 36.f);
			SpawnWallPanel(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-Hx + Wall * 0.5f, -(Hy - Side * 0.5f), WallBaseZ)), NX, NZ, Side, Wall, H, WallMat);
			SpawnWallPanel(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-Hx + Wall * 0.5f, +(Hy - Side * 0.5f), WallBaseZ)), NX, NZ, Side, Wall, H, WallMat);
		}
		const float Above = H - DoorH;
		if (Above > 16.f)
		{
			const int32 NX = Cells(DoorW, 36.f);
			const int32 NZa = Cells(Above, 28.f);
			SpawnWallPanel(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-Hx + Wall * 0.5f, 0.f, WallBaseZ + DoorH)), NX, NZa, DoorW, Wall, Above, WallMat);
		}
	}

	// Back wall (+X)
	{
		const int32 NX = Cells(W, 36.f);
		const int32 NZ = Cells(H, 28.f);
		SpawnWallPanel(FTransform(FRotator(0.f, -90.f, 0.f), FVector(+Hx - Wall * 0.5f, 0.f, WallBaseZ)), NX, NZ, W, Wall, H, WallMat);
	}

	// Side walls with window gaps per storey.
	auto SideWithWindows = [&](float YSign)
	{
		const float Yc = YSign * (Hy - Wall * 0.5f);
		const float Yaw = YSign > 0.f ? 0.f : 180.f;
		for (int32 Storey = 0; Storey < Storeys; ++Storey)
		{
			const float StoreyBase = WallBaseZ + Storey * StoreyH;
			const float ThisSill = Storey == 0 ? WinSill : 90.f;
			const float ThisWinH = WinH;
			float Cursor = -Hx;
			for (int32 i = 0; i <= SideWinCenters.Num(); ++i)
			{
				const float Next = (i < SideWinCenters.Num()) ? (SideWinCenters[i] - WinW * 0.5f) : Hx;
				const float Seg = Next - Cursor;
				if (Seg > 20.f)
				{
					const int32 NX = Cells(Seg, 36.f);
					const int32 NZ = Cells(StoreyH, 28.f);
					SpawnWallPanel(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Cursor + Seg * 0.5f, Yc, StoreyBase)), NX, NZ, Seg, Wall, StoreyH, WallMat);
				}
				if (i < SideWinCenters.Num())
				{
					const float Cx = SideWinCenters[i];
					const int32 NXw = Cells(WinW, 36.f);
					if (ThisSill > 12.f)
					{
						const int32 NZs = Cells(ThisSill, 28.f);
						SpawnWallPanel(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Cx, Yc, StoreyBase)), NXw, NZs, WinW, Wall, ThisSill, WallMat);
					}
					const float Top0 = ThisSill + ThisWinH;
					const float TopH = StoreyH - Top0;
					if (TopH > 16.f)
					{
						const int32 NZt = Cells(TopH, 28.f);
						SpawnWallPanel(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Cx, Yc, StoreyBase + Top0)), NXw, NZt, WinW, Wall, TopH, WallMat);
					}
					Cursor = Cx + WinW * 0.5f;
				}
			}
		}
	};
	SideWithWindows(-1.f);
	SideWithWindows(+1.f);
	UE_LOG(LogContact, Display, TEXT("CONTACT building %s after exterior spawn panels %d"), *GetName(), WallPanels.Num());
	RefreshInteriorLiner();
}

void AContactProcBuilding::BuildInterior(
	FRandomStream& Rng, float Hx, float Hy, float Wall, float FloorZ, float StoreyH, int32 Storeys,
	float DoorW, float DoorH, const TArray<float>& SideWinCenters, float WinW, float WinH, float WinSill, bool bApt)
{
	if (!InteriorMesh || !DecorMesh) { return; }

	// Clear any previously spawned lights on reconstruction.
	for (UPointLightComponent* L : InteriorLights)
	{
		if (L) { L->DestroyComponent(); }
	}
	InteriorLights.Reset();
	for (UStaticMeshComponent* P : InteriorProps)
	{
		if (P) { P->DestroyComponent(); }
	}
	InteriorProps.Reset();

	// Seeded per-building palette (all backed by native 4K photo-scanned CC0 PBR textures).
	static const TCHAR* WallChoices[] = { TEXT("Int_WallCream"), TEXT("Int_WallBeige"), TEXT("Int_WallSage"), TEXT("Int_WallSlate") };
	static const TCHAR* WoodChoices[] = { TEXT("Int_WoodOak"), TEXT("Int_WoodWalnut"), TEXT("Int_WoodDark") };
	static const TCHAR* SofaChoices[] = { TEXT("Int_SofaSlate"), TEXT("Int_SofaOlive"), TEXT("Int_SofaRust") };
	const FName WallName = WallChoices[Rng.RandRange(0, 3)];
	InteriorWallMaterial = WallName;
	const FName AccentWallName = WallChoices[(Rng.RandRange(0, 3) + 1) & 3];
	const FName FloorName = (bApt || Rng.FRand() > 0.5f) ? TEXT("Int_FloorParquet") : TEXT("Int_FloorOak");
	const FName WoodName = WoodChoices[Rng.RandRange(0, 2)];
	const FName SofaName = SofaChoices[Rng.RandRange(0, 2)];
	const FName RugName = (Rng.FRand() > 0.5f) ? TEXT("Int_RugRed") : TEXT("Int_RugBlue");

	// Sol = colliding architecture & heavy furniture (<= 17 sections).
	// Dec = non-colliding rugs, curtains, books, dishes, lamps, art, clutter (<= 18 sections).
	FContactMeshKit Sol, Dec;
	auto S = [&](FName N) -> FContactMeshSection& { return Sol.Section(N); };
	auto D = [&](FName N) -> FContactMeshSection&
	{
		FContactMeshSection& Sec = Dec.Section(N);
		Sec.bCollide = false;
		return Sec;
	};

	FContactMeshSection& sFloor   = S(FloorName);
	FContactMeshSection& sTile    = S(TEXT("Int_Tile"));
	FContactMeshSection& sTileB   = S(TEXT("Int_TileBath"));
	FContactMeshSection& sWall    = S(WallName);
	FContactMeshSection& sWall2   = S(AccentWallName);
	FContactMeshSection& sCeil    = S(TEXT("Int_Ceiling"));
	FContactMeshSection& sTrim    = S(TEXT("Int_TrimWhite"));
	FContactMeshSection& sWood    = S(WoodName);
	FContactMeshSection& sCab     = S(TEXT("Int_Cabinet"));
	FContactMeshSection& sCount   = S(TEXT("Int_Countertop"));
	FContactMeshSection& sSofa    = S(SofaName);
	FContactMeshSection& sLinen   = S(TEXT("Int_Linen"));
	FContactMeshSection& sSteel   = S(TEXT("Int_Steel"));
	FContactMeshSection& sBlack   = S(TEXT("Int_MatteBlack"));
	FContactMeshSection& sCeram   = S(TEXT("Int_Ceramic"));
	FContactMeshSection& sRad     = S(TEXT("Int_Radiator"));
	FContactMeshSection& sCard    = S(TEXT("Int_Cardboard"));

	FContactMeshSection& dWall    = D(WallName);
	FContactMeshSection& dRug     = D(RugName);
	FContactMeshSection& dCurtain = D(TEXT("Int_Curtain"));
	FContactMeshSection& dLinen   = D(TEXT("Int_Linen"));
	FContactMeshSection& dBlanket = D(TEXT("Int_BlanketNavy"));
	FContactMeshSection& dRust    = D(TEXT("Int_SofaRust"));
	FContactMeshSection& dOlive   = D(TEXT("Int_SofaOlive"));
	FContactMeshSection& dSlate   = D(TEXT("Int_SofaSlate"));
	FContactMeshSection& dWoodD   = D(TEXT("Int_WoodDark"));
	FContactMeshSection& dWoodO   = D(TEXT("Int_WoodOak"));
	FContactMeshSection& dSteel   = D(TEXT("Int_Steel"));
	FContactMeshSection& dBlack   = D(TEXT("Int_MatteBlack"));
	FContactMeshSection& dScreen  = D(TEXT("Int_Screen"));
	FContactMeshSection& dCeram   = D(TEXT("Int_Ceramic"));
	FContactMeshSection& dPlant   = D(TEXT("Int_Plant"));
	FContactMeshSection& dCard    = D(TEXT("Int_Cardboard"));
	FContactMeshSection& dLamp    = D(TEXT("Int_LampGlow"));
	FContactMeshSection& dArt     = D(TEXT("Int_ArtWarm"));
	FContactMeshSection* BookColors[4] = { &dRust, &dBlanket, &dOlive, &dArt };

	// Inner usable coordinates.
	const float InMinX = -Hx + Wall + 1.f;
	const float InMaxX = +Hx - Wall - 1.f;
	const float InMinY = -Hy + Wall + 1.f;
	const float InMaxY = +Hy - Wall - 1.f;
	const float InLenX = InMaxX - InMinX;
	const float InLenY = InMaxY - InMinY;
	if (InLenX < 280.f || InLenY < 260.f) { return; }

	const float BaseFloorTopZ = FloorZ + Wall * 0.70f;
	const float SlabT = 16.f;
	const float PartT = 14.f;
	const float IntDoorW = 112.f;
	const float IntDoorH = FMath::Min(212.f, StoreyH - 36.f);

	// Apartment stairwell sits along the front-left (-Y) wall, clear of the front door at Y=0.
	const bool bHasStairs = (Storeys >= 2) && (InLenX >= 480.f) && (InLenY >= 460.f);
	const float StairW = 104.f;
	const float StairRun = FMath::Clamp(InLenX * 0.42f, 260.f, 340.f);
	const float StairY0 = InMinY + 2.f;
	const float StairY1 = StairY0 + StairW;
	const float StairX0 = InMinX + 48.f;
	const float StairX1 = StairX0 + StairRun;

	// ---- Helper builders (local transform, Z = floor height under item, +X = front, ±Y = width) ----
	auto AddBoxLocal = [](FContactMeshSection& Sec, const FTransform& Base, const FVector& Offset, const FVector& Half)
	{
		Sec.AddBox(FTransform(Offset) * Base, Half);
	};

	// Cached loader for imported photo-scanned Poly Haven CC0 3D interior furniture meshes.
	auto LoadIntMesh = [](const TCHAR* Slug) -> UStaticMesh*
	{
		static TMap<FName, TWeakObjectPtr<UStaticMesh>> Cache;
		const FName Key(Slug);
		if (TWeakObjectPtr<UStaticMesh>* Found = Cache.Find(Key))
		{
			if (Found->IsValid()) { return Found->Get(); }
		}
		const FString Path = FString::Printf(TEXT("/Game/Imported/Interiors/%s/SM_Int_%s/StaticMeshes/SM_Int_%s.SM_Int_%s"), Slug, Slug, Slug, Slug);
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		Cache.Add(Key, M);
		return M;
	};

	// Spawns a real 3D furniture mesh grounded at LocalT.Z (or top-anchored for CeilingLamp).
	// Poly Haven glTF imports with width along UE X and front along UE +Y, so YawOffsetDeg = -90 faces LocalT's +X.
	// TargetDepthX / TargetWidthY / TargetHeightZ <= 0 preserves natural aspect ratio from the other axes.
	auto SpawnProp = [&](const TCHAR* Slug, const FTransform& LocalT, float TargetDepthX, float TargetWidthY, float TargetHeightZ,
		float YawOffsetDeg, bool bCollide, float CullDist = 11000.f, bool bTopAnchor = false) -> UStaticMeshComponent*
	{
		if (!GetWorld()) { return nullptr; }
		UStaticMesh* Mesh = LoadIntMesh(Slug);
		if (!Mesh) { return nullptr; }
		const FBox BB = Mesh->GetBoundingBox();
		const FVector Sz = BB.GetSize();
		if (Sz.X < 0.1f || Sz.Y < 0.1f || Sz.Z < 0.1f) { return nullptr; }

		const bool bSwapXY = FMath::IsNearlyEqual(FMath::Abs(FMath::Fmod(YawOffsetDeg, 180.f)), 90.f, 1.f);
		const float RawX = bSwapXY ? Sz.Y : Sz.X;
		const float RawY = bSwapXY ? Sz.X : Sz.Y;
		const float RawZ = Sz.Z;

		float Sx = TargetDepthX > 0.f ? TargetDepthX / RawX : 0.f;
		float Sy = TargetWidthY > 0.f ? TargetWidthY / RawY : 0.f;
		float SzS = TargetHeightZ > 0.f ? TargetHeightZ / RawZ : 0.f;
		float Uniform = 1.f;
		if (Sx > 0.f && Sy > 0.f) { Uniform = FMath::Min(Sx, Sy); }
		else if (Sx > 0.f) { Uniform = Sx; }
		else if (Sy > 0.f) { Uniform = Sy; }
		else if (SzS > 0.f) { Uniform = SzS; }
		const float Fx = Sx > 0.f ? Sx : Uniform;
		const float Fy = Sy > 0.f ? Sy : Uniform;
		const float Fz = SzS > 0.f ? SzS : Uniform;
		const FVector MeshScale = bSwapXY ? FVector(Fy, Fx, Fz) : FVector(Fx, Fy, Fz);

		UStaticMeshComponent* SMC = NewObject<UStaticMeshComponent>(this);
		if (!SMC) { return nullptr; }
		SMC->SetupAttachment(Root);
		SMC->SetStaticMesh(Mesh);
		const float ZShift = bTopAnchor ? (-BB.Max.Z * Fz) : (-BB.Min.Z * Fz);
		const FTransform Rel = FTransform(FRotator(0.f, YawOffsetDeg, 0.f), FVector(0.f, 0.f, ZShift), MeshScale) * LocalT;
		SMC->SetRelativeTransform(Rel);
		SMC->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		SMC->SetCastShadow(false);
		SMC->bCastContactShadow = true;
		SMC->bAffectDistanceFieldLighting = false;
		SMC->bAffectDynamicIndirectLighting = false;
		SMC->bUseAsOccluder = false;
		SMC->SetGenerateOverlapEvents(false);
		SMC->SetCanEverAffectNavigation(false);
		SMC->SetComponentTickEnabled(false);
		// Interior props live inside opaque buildings; cull aggressively outside viewing distance so high-poly 4K props
		// in distant houses don't rasterize or consume VRAM/VSM pages.
		const float EffectiveCull = FMath::Min(CullDist, bCollide ? 4000.f : 2200.f);
		SMC->LDMaxDrawDistance = EffectiveCull;
		SMC->CachedMaxDrawDistance = EffectiveCull;
		SMC->SetMobility(Root ? Root->Mobility.GetValue() : EComponentMobility::Static);
		SMC->RegisterComponent();
		InteriorProps.Add(SMC);
		return SMC;
	};

	auto AddPartitionWithDoor = [&](FContactMeshSection& Sec, float X0, float Y0, float X1, float Y1, float Z0, float H, bool bDoor, float DoorFrac)
	{
		const FVector A(X0, Y0, Z0), B(X1, Y1, Z0);
		const FVector Delta = B - A;
		const float Len = Delta.Size2D();
		if (Len < 30.f) { return; }
		const FRotator Yaw = Delta.Rotation();
		const FVector Dir = Delta.GetSafeNormal2D();
		const float HalfT = PartT * 0.5f;
		auto Seg = [&](float S0, float S1, float ZLow, float ZHigh)
		{
			if (S1 - S0 < 4.f || ZHigh - ZLow < 4.f) { return; }
			const FVector C = A + Dir * ((S0 + S1) * 0.5f) + FVector(0.f, 0.f, (ZLow + ZHigh) * 0.5f);
			Sec.AddBox(FTransform(Yaw, C), FVector((S1 - S0) * 0.5f, HalfT, (ZHigh - ZLow) * 0.5f));
			// Baseboards on both sides of floor-touching segments.
			if (ZLow <= 2.f)
			{
				const FVector N(-Dir.Y, Dir.X, 0.f);
				for (float sn : { -1.f, +1.f })
				{
					sTrim.AddBox(FTransform(Yaw, A + Dir * ((S0 + S1) * 0.5f) + N * sn * (HalfT + 1.2f) + FVector(0.f, 0.f, 6.f)),
						FVector((S1 - S0) * 0.5f, 1.2f, 6.f));
				}
			}
		};
		auto SpawnSeg = [&](float S0, float S1, float ZLow, float ZHigh)
		{
			if (!HasAuthority() || S1 - S0 < 16.f || ZHigh - ZLow < 16.f) { return; }
			const FVector C = A + Dir * ((S0 + S1) * 0.5f);
			const int32 NX = FMath::Clamp(FMath::RoundToInt((S1 - S0) / 28.f), 1, 24);
			const int32 NZ = FMath::Clamp(FMath::RoundToInt((ZHigh - ZLow) / 28.f), 1, 16);
			SpawnWallPanel(FTransform(Yaw, FVector(C.X, C.Y, Z0 + ZLow)), NX, NZ, S1 - S0, PartT, ZHigh - ZLow, Sec.MaterialName.IsNone() ? InteriorWallMaterial : Sec.MaterialName, 4200.f);
		};
		(void)Seg;
		if (!bDoor || Len < IntDoorW + 40.f)
		{
			SpawnSeg(0.f, Len, 0.f, H);
			return;
		}
		const float Dc = FMath::Clamp(Len * DoorFrac, IntDoorW * 0.5f + 22.f, Len - IntDoorW * 0.5f - 22.f);
		const float D0 = Dc - IntDoorW * 0.5f;
		const float D1 = Dc + IntDoorW * 0.5f;
		SpawnSeg(0.f, D0, 0.f, H);
		SpawnSeg(D1, Len, 0.f, H);
		SpawnSeg(D0, D1, IntDoorH, H);
		// Wood doorway casing.
		const FVector C0 = A + Dir * (D0 + 2.5f) + FVector(0.f, 0.f, IntDoorH * 0.5f);
		const FVector C1 = A + Dir * (D1 - 2.5f) + FVector(0.f, 0.f, IntDoorH * 0.5f);
		const FVector CT = A + Dir * Dc + FVector(0.f, 0.f, IntDoorH + 3.f);
		sWood.AddBox(FTransform(Yaw, C0), FVector(2.5f, HalfT + 2.2f, IntDoorH * 0.5f));
		sWood.AddBox(FTransform(Yaw, C1), FVector(2.5f, HalfT + 2.2f, IntDoorH * 0.5f));
		sWood.AddBox(FTransform(Yaw, CT), FVector(IntDoorW * 0.5f + 5.f, HalfT + 2.4f, 3.5f));
	};

	auto AddSofa = [&](const FTransform& T, float Width)
	{
		const TCHAR* Pick = (Rng.FRand() > 0.5f) ? TEXT("SofaA") : TEXT("SofaB");
		if (SpawnProp(Pick, T, 88.f, Width, 0.f, -90.f, true, 12000.f)) { return; }
		const float HW = Width * 0.5f;
		AddBoxLocal(sSofa, T, FVector(0.f, 0.f, 38.f), FVector(43.f, HW, 38.f));
	};

	auto AddCoffeeTable = [&](const FTransform& T)
	{
		const bool bA = Rng.FRand() > 0.5f;
		// CoffeeTableA is already wider along UE Y (60x120); CoffeeTableB is wider along UE X (154x97).
		if (SpawnProp(bA ? TEXT("CoffeeTableA") : TEXT("CoffeeTableB"), T, 60.f, 112.f, 0.f, bA ? 0.f : -90.f, true, 10000.f)) { return; }
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, 22.f), FVector(30.f, 54.f, 22.f));
	};

	auto AddTVStand = [&](const FTransform& T, float Width)
	{
		const float StandH = 52.f;
		if (SpawnProp(TEXT("TVStand"), T, 46.f, Width, StandH, -90.f, true, 12000.f))
		{
			const FTransform TopT = FTransform(FVector(0.f, 0.f, StandH)) * T;
			SpawnProp(TEXT("TV"), TopT, 0.f, FMath::Min(92.f, Width * 0.65f), 0.f, -90.f, false, 10000.f);
			return;
		}
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, 26.f), FVector(22.f, Width * 0.5f, 26.f));
	};

	auto AddChair = [&](const FTransform& T)
	{
		if (SpawnProp(TEXT("DiningChair"), T, 48.f, 44.f, 0.f, -90.f, false, 9500.f)) { return; }
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, 44.f), FVector(21.f, 21.f, 2.5f));
	};

	auto AddDiningSet = [&](const FTransform& T, int32 Seats)
	{
		const float TL = (Seats >= 4) ? 142.f : 102.f;
		const float TW = 84.f;
		if (!SpawnProp(TEXT("DiningTable"), T, TW, TL, 76.f, -90.f, true, 11000.f))
		{
			AddBoxLocal(sWood, T, FVector(0.f, 0.f, 74.f), FVector(TW * 0.5f, TL * 0.5f, 2.5f));
		}
		// Slightly offset real dining chairs for a lived-in feel.
		const int32 PerSide = FMath::Max(1, Seats / 2);
		for (int32 i = 0; i < PerSide; ++i)
		{
			const float Cy = (PerSide == 1) ? 0.f : ((i == 0 ? -1.f : 1.f) * TL * 0.27f);
			for (float sx : { -1.f, 1.f })
			{
				const float JitterX = Rng.FRandRange(50.f, 62.f);
				const float JitterYaw = Rng.FRandRange(-10.f, 10.f);
				const FRotator CRot(0.f, (sx > 0.f ? 180.f : 0.f) + JitterYaw, 0.f);
				AddChair(FTransform(CRot, FVector(sx * JitterX, Cy, 0.f)) * T);
			}
		}
	};

	auto AddBed = [&](const FTransform& T, bool bDouble)
	{
		const float BW = bDouble ? 156.f : 112.f;
		if (SpawnProp(TEXT("Bed"), T, 200.f, BW, 0.f, -90.f, true, 12000.f)) { return; }
		AddBoxLocal(sLinen, T, FVector(0.f, 0.f, 30.f), FVector(99.f, BW * 0.5f, 30.f));
	};

	auto AddNightstand = [&](const FTransform& T, bool bLamp)
	{
		const float NH = 56.f;
		if (SpawnProp(TEXT("Nightstand"), T, 42.f, 50.f, NH, -90.f, true, 10000.f))
		{
			if (bLamp)
			{
				SpawnProp(TEXT("DeskLamp"), FTransform(FVector(0.f, 0.f, NH)) * T, 0.f, 0.f, 44.f, -90.f, false, 8500.f);
			}
			return;
		}
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, 26.f), FVector(21.f, 24.f, 26.f));
	};

	auto AddWardrobe = [&](const FTransform& T, float Width, float Height)
	{
		const TCHAR* Pick = (Rng.FRand() > 0.45f) ? TEXT("Dresser") : TEXT("Cabinet");
		if (SpawnProp(Pick, T, 52.f, Width, FMath::Min(Height, 196.f), -90.f, true, 12000.f)) { return; }
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, Height * 0.5f), FVector(28.f, Width * 0.5f, Height * 0.5f));
	};

	auto AddBookshelf = [&](const FTransform& T, float Width, float Height)
	{
		if (SpawnProp(TEXT("Bookshelf"), T, 42.f, Width, FMath::Min(Height, 206.f), -90.f, true, 12000.f)) { return; }
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, Height * 0.5f), FVector(16.f, Width * 0.5f, Height * 0.5f));
	};

	auto AddDesk = [&](const FTransform& T)
	{
		const float DH = 76.f;
		if (SpawnProp(TEXT("Desk"), T, 68.f, 134.f, DH, -90.f, true, 11000.f))
		{
			SpawnProp(TEXT("DeskLamp"), FTransform(FVector(-12.f, 42.f, DH)) * T, 0.f, 0.f, 46.f, -120.f, false, 8500.f);
			const TCHAR* ChairPick = (Rng.FRand() > 0.5f) ? TEXT("ArmChairA") : TEXT("DiningChair");
			SpawnProp(ChairPick, FTransform(FRotator(0.f, 180.f + Rng.FRandRange(-14.f, 14.f), 0.f), FVector(56.f, -6.f, 0.f)) * T, 58.f, 56.f, 0.f, -90.f, false, 9500.f);
			return;
		}
		AddBoxLocal(sWood, T, FVector(0.f, 0.f, 74.f), FVector(32.f, 64.f, 2.2f));
	};

	auto AddPlant = [&](const FVector& Pos, float Scale)
	{
		if (SpawnProp(TEXT("Plant"), FTransform(Pos), 0.f, 0.f, 115.f * Scale, Rng.FRandRange(0.f, 360.f), false, 9000.f)) { return; }
		dCeram.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), Pos), 0.f, 26.f * Scale, 10.f * Scale, 15.f * Scale, 12, true);
	};

	auto AddFloorLamp = [&](const FVector& Pos)
	{
		// Place an accent armchair or tall potted plant in the corner instead of a boxy pole.
		const TCHAR* Pick = (Rng.FRand() > 0.5f) ? TEXT("Plant") : TEXT("ArmChairB");
		const float H = (Pick[0] == 'P') ? 130.f : 0.f;
		SpawnProp(Pick, FTransform(Pos), H > 0.f ? 0.f : 72.f, H > 0.f ? 0.f : 74.f, H, Rng.FRandRange(0.f, 360.f), false, 9500.f);
	};

	auto AddBoxStack = [&](const FVector& Pos, int32 Count)
	{
		float CurZ = Pos.Z;
		for (int32 i = 0; i < Count; ++i)
		{
			const float BH = Rng.FRandRange(28.f, 36.f) * (1.f - i * 0.10f);
			const FTransform BT(FRotator(0.f, Rng.FRandRange(-25.f, 25.f), 0.f), FVector(Pos.X + Rng.FRandRange(-4.f, 4.f), Pos.Y + Rng.FRandRange(-4.f, 4.f), CurZ));
			if (!SpawnProp(TEXT("Box"), BT, 0.f, 0.f, BH, 0.f, i == 0, 8500.f))
			{
				(i == 0 ? sCard : dCard).AddBox(BT, FVector(20.f, 20.f, BH * 0.5f));
			}
			CurZ += BH;
		}
	};

	auto AddWallArt = [&](const FTransform& T, float W, float H)
	{
		if (SpawnProp(TEXT("PictureFrame"), FTransform(FVector(2.2f, 0.f, -H * 0.5f)) * T, 0.f, W, H, -90.f, false, 8500.f)) { return; }
		AddBoxLocal(dWoodD, T, FVector(1.5f, 0.f, 0.f), FVector(1.5f, W * 0.5f + 3.f, H * 0.5f + 3.f));
	};

	auto AddCeilingLamp = [&](const FVector& CeilPos, bool bSpawnLight)
	{
		if (!SpawnProp(TEXT("CeilingLamp"), FTransform(CeilPos), 36.f, 36.f, 36.f, 0.f, false, 9000.f, true))
		{
			dSteel.AddBox(FTransform(CeilPos + FVector(0.f, 0.f, -12.f)), FVector(1.2f, 1.2f, 10.f));
			dLamp.AddBox(FTransform(CeilPos + FVector(0.f, 0.f, -22.f)), FVector(18.f, 18.f, 5.f));
		}
		if (bSpawnLight && GetWorld())
		{
			UPointLightComponent* PL = NewObject<UPointLightComponent>(this);
			if (PL)
			{
				PL->SetupAttachment(Root);
				PL->SetRelativeLocation(CeilPos + FVector(0.f, 0.f, -34.f));
				PL->SetIntensityUnits(ELightUnits::Candelas);
				PL->SetIntensity(42.f);
				PL->SetLightColor(FColor(255, 224, 182));
				PL->SetAttenuationRadius(780.f);
				PL->SetUseInverseSquaredFalloff(true);
				// Shadows and bounced light let the lamps shape the room: furniture casts shadows and walls pick up the lamp's colour.
				PL->SetCastShadows(true);
				PL->SetAffectGlobalIllumination(true);
				PL->SetAffectReflection(true);
				PL->ContactShadowLength = 0.05f;
				PL->SetSourceRadius(6.f);
				PL->SetSoftSourceRadius(10.f);
				PL->MaxDrawDistance = 3500.f;
				PL->MaxDistanceFadeRange = 1000.f;
				PL->RegisterComponent();
				InteriorLights.Add(PL);
			}
		}
	};

	auto AddKitchenRun = [&](const FTransform& T, float Length)
	{
		// Base counter + fridge on left (-Y) + stove in middle + sink on right (+Y).
		const float HL = Length * 0.5f;
		const float FridgeW = 72.f;
		const float StoveW = 64.f;
		// Fridge.
		const float Fy = -HL + FridgeW * 0.5f + 2.f;
		AddBoxLocal(sSteel, T, FVector(2.f, Fy, 96.f), FVector(32.f, FridgeW * 0.5f, 96.f));
		AddBoxLocal(dBlack, T, FVector(34.5f, Fy, 136.f), FVector(0.5f, FridgeW * 0.48f, 0.8f));
		AddBoxLocal(dBlack, T, FVector(35.5f, Fy + 26.f, 156.f), FVector(1.5f, 1.5f, 14.f));
		AddBoxLocal(dBlack, T, FVector(35.5f, Fy + 26.f, 104.f), FVector(1.5f, 1.5f, 20.f));

		const float RunStart = -HL + FridgeW + 8.f;
		const float RunLen = HL - RunStart;
		if (RunLen < 80.f) { return; }
		// Stove (real 3D electric range) placed flush beside the fridge, clear of the counter slab.
		const float Sy = RunStart + StoveW * 0.5f + 4.f;
		if (!SpawnProp(TEXT("Stove"), FTransform(FVector(2.f, Sy, 0.f)) * T, 64.f, StoveW, 90.f, -90.f, true, 11000.f))
		{
			AddBoxLocal(sBlack, T, FVector(2.f, Sy, 45.f), FVector(28.f, StoveW * 0.48f, 45.f));
		}
		const float CtrStart = Sy + StoveW * 0.5f + 2.f;
		const float CtrLen = HL - CtrStart;
		if (CtrLen > 24.f)
		{
			const float CtrMid = CtrStart + CtrLen * 0.5f;
			AddBoxLocal(sCab, T, FVector(0.f, CtrMid, 43.f), FVector(30.f, CtrLen * 0.5f, 43.f));
			AddBoxLocal(sCount, T, FVector(1.f, CtrMid, 88.f), FVector(32.f, CtrLen * 0.5f + 1.f, 2.5f));
		}
		// Upper cabinets along the whole run.
		const float RunMid = RunStart + RunLen * 0.5f;
		AddBoxLocal(sCab, T, FVector(-10.f, RunMid, 178.f), FVector(18.f, RunLen * 0.48f, 34.f));
		// Sink basin + faucet near right end.
		const float Sky = HL - 42.f;
		if (Sky > Sy + 52.f)
		{
			AddBoxLocal(sSteel, T, FVector(0.f, Sky, 91.f), FVector(20.f, 28.f, 0.8f));
			AddBoxLocal(dSteel, T, FVector(-20.f, Sky, 104.f), FVector(2.f, 2.f, 14.f));
			AddBoxLocal(dSteel, T, FVector(-14.f, Sky, 117.f), FVector(8.f, 2.f, 2.f));
		}
		// Microwave on counter.
		if (RunLen > 170.f)
		{
			const float My = (Sy + Sky) * 0.5f;
			SpawnProp(TEXT("Microwave"), FTransform(FVector(-6.f, My, 90.5f)) * T, 34.f, 48.f, 28.f, -90.f, false, 9000.f);
		}
	};

	auto AddBathroom = [&](float X0, float X1, float Y0, float Y1, float Z)
	{
		// Tile floor overlay.
		const float Cx = (X0 + X1) * 0.5f, Cy = (Y0 + Y1) * 0.5f;
		const float HxR = (X1 - X0) * 0.5f - 2.f, HyR = (Y1 - Y0) * 0.5f - 2.f;
		if (HxR < 65.f || HyR < 65.f) { return; }
		sTileB.AddBox(FTransform(FVector(Cx, Cy, Z + 1.2f)), FVector(HxR, HyR, 1.2f));
		// Bathtub along back (+X) wall.
		sCeram.AddBox(FTransform(FVector(X1 - 38.f, Cy, Z + 26.f)), FVector(34.f, FMath::Min(78.f, HyR - 8.f), 26.f));
		dScreen.AddBox(FTransform(FVector(X1 - 38.f, Cy, Z + 52.5f)), FVector(26.f, FMath::Min(70.f, HyR - 14.f), 0.5f));
		// Toilet along side wall.
		const float Ty = Y0 + 36.f;
		sCeram.AddBox(FTransform(FVector(X0 + 48.f, Ty - 10.f, Z + 38.f)), FVector(18.f, 10.f, 38.f));
		sCeram.AddBox(FTransform(FVector(X0 + 48.f, Ty + 14.f, Z + 20.f)), FVector(17.f, 20.f, 20.f));
		// Vanity + mirror on opposite wall.
		const float Vy = Y1 - 28.f;
		sCab.AddBox(FTransform(FVector(X0 + 54.f, Vy, Z + 40.f)), FVector(34.f, 24.f, 40.f));
		sCount.AddBox(FTransform(FVector(X0 + 54.f, Vy, Z + 82.f)), FVector(36.f, 26.f, 2.f));
		dCeram.AddBox(FTransform(FVector(X0 + 54.f, Vy, Z + 85.f)), FVector(20.f, 16.f, 1.2f));
		if (!SpawnProp(TEXT("Mirror"), FTransform(FVector(X0 + 54.f, Y1 - 2.5f, Z + 106.f)), 0.f, 52.f, 72.f, 180.f, false, 8500.f))
		{
			dScreen.AddBox(FTransform(FVector(X0 + 54.f, Y1 - 3.f, Z + 142.f)), FVector(32.f, 1.f, 36.f));
		}
	};

	// ---- Build every storey ----
	for (int32 Storey = 0; Storey < Storeys; ++Storey)
	{
		const float Z = BaseFloorTopZ + Storey * StoreyH;
		const float CeilZ = Z + StoreyH - (Storey == Storeys - 1 ? 8.f : SlabT);
		const float RoomH = CeilZ - Z;
		const bool bCutStairFloor = bHasStairs && (Storey > 0);
		const bool bCutStairCeil = bHasStairs && (Storey < Storeys - 1);

		// Helper to emit a horizontal slab spanning [InMinX..InMaxX] x [InMinY..InMaxY] with optional stairwell hole.
		auto AddFloorOrCeilSlab = [&](FContactMeshSection& Sec, float ZCenter, float HalfT, bool bHole)
		{
			if (!bHole)
			{
				Sec.AddBox(FTransform(FVector((InMinX + InMaxX) * 0.5f, (InMinY + InMaxY) * 0.5f, ZCenter)),
					FVector(InLenX * 0.5f, InLenY * 0.5f, HalfT));
				return;
			}
			// Right strip (Y > StairY1), full X.
			if (InMaxY > StairY1 + 2.f)
				Sec.AddBox(FTransform(FVector((InMinX + InMaxX) * 0.5f, (StairY1 + InMaxY) * 0.5f, ZCenter)),
					FVector(InLenX * 0.5f, (InMaxY - StairY1) * 0.5f, HalfT));
			// Front strip (X < StairX0, Y in [InMinY..StairY1]).
			if (StairX0 > InMinX + 2.f)
				Sec.AddBox(FTransform(FVector((InMinX + StairX0) * 0.5f, (InMinY + StairY1) * 0.5f, ZCenter)),
					FVector((StairX0 - InMinX) * 0.5f, (StairY1 - InMinY) * 0.5f, HalfT));
			// Back strip (X > StairX1, Y in [InMinY..StairY1]).
			if (InMaxX > StairX1 + 2.f)
				Sec.AddBox(FTransform(FVector((StairX1 + InMaxX) * 0.5f, (InMinY + StairY1) * 0.5f, ZCenter)),
					FVector((InMaxX - StairX1) * 0.5f, (StairY1 - InMinY) * 0.5f, HalfT));
		};

		// 4K wood/parquet floor finish (and solid structural slab for upper apartment storeys).
		AddFloorOrCeilSlab(sFloor, Storey == 0 ? Z + 0.6f : Z - SlabT * 0.5f, Storey == 0 ? 0.6f : SlabT * 0.5f, bCutStairFloor);
		// Flat plaster ceiling.
		AddFloorOrCeilSlab(sCeil, CeilZ + 3.f, 3.f, bCutStairCeil);

		// Interior window casing stays; the plaster liner is rebuilt from the live destructible wall cells so a breach opens the room.
		{
			const float StoreyBase = FloorZ + Storey * StoreyH;
			const float ThisSill = Storey == 0 ? WinSill : 90.f;
			const float WinBotZ = StoreyBase + ThisSill;
			const float WinTopZ = WinBotZ + WinH;
			for (float sy : { -1.f, +1.f })
			{
				const float Ty = sy > 0.f ? InMaxY - 1.0f : InMinY + 1.0f;
				for (int32 wi = 0; wi < SideWinCenters.Num(); ++wi)
				{
					const float Cx = SideWinCenters[wi];
					const float Cw = 4.0f;
					sTrim.AddBox(FTransform(FVector(Cx - WinW * 0.5f - Cw * 0.5f, Ty, (WinBotZ + WinTopZ) * 0.5f)), FVector(Cw * 0.5f, 1.0f, WinH * 0.5f + Cw));
					sTrim.AddBox(FTransform(FVector(Cx + WinW * 0.5f + Cw * 0.5f, Ty, (WinBotZ + WinTopZ) * 0.5f)), FVector(Cw * 0.5f, 1.0f, WinH * 0.5f + Cw));
					sTrim.AddBox(FTransform(FVector(Cx, Ty, WinBotZ - Cw * 0.5f)), FVector(WinW * 0.5f + Cw, 1.4f, Cw * 0.5f));
					sTrim.AddBox(FTransform(FVector(Cx, Ty, WinTopZ + Cw * 0.5f)), FVector(WinW * 0.5f + Cw, 1.0f, Cw * 0.5f));
				}
			}
		}

		// Perimeter baseboards & crown molding (skip front doorway on ground floor).
		for (float sy : { -1.f, +1.f })
		{
			const float Py = sy > 0.f ? InMaxY - 1.2f : InMinY + 1.2f;
			sTrim.AddBox(FTransform(FVector(0.f, Py, Z + 6.f)), FVector(InLenX * 0.5f, 1.2f, 6.f));
			sTrim.AddBox(FTransform(FVector(0.f, Py, CeilZ - 4.5f)), FVector(InLenX * 0.5f, 1.8f, 4.5f));
		}
		// Back wall (+X) trim.
		sTrim.AddBox(FTransform(FVector(InMaxX - 1.2f, 0.f, Z + 6.f)), FVector(1.2f, InLenY * 0.5f, 6.f));
		sTrim.AddBox(FTransform(FVector(InMaxX - 1.2f, 0.f, CeilZ - 4.5f)), FVector(1.8f, InLenY * 0.5f, 4.5f));
		// Front wall (-X) trim.
		sTrim.AddBox(FTransform(FVector(InMinX + 1.2f, 0.f, CeilZ - 4.5f)), FVector(1.8f, InLenY * 0.5f, 4.5f));
		if (Storey == 0)
		{
			const float HalfGap = DoorW * 0.5f + 10.f;
			for (float sy : { -1.f, +1.f })
			{
				const float SegLen = (InLenY * 0.5f) - HalfGap;
				if (SegLen > 10.f)
					sTrim.AddBox(FTransform(FVector(InMinX + 1.2f, sy * (HalfGap + SegLen * 0.5f), Z + 6.f)), FVector(1.2f, SegLen * 0.5f, 6.f));
			}
			// Entry doormat just inside the front door.
			dRug.AddBox(FTransform(FVector(InMinX + 38.f, 0.f, Z + 1.4f)), FVector(28.f, 44.f, 0.8f));
		}
		else
		{
			sTrim.AddBox(FTransform(FVector(InMinX + 1.2f, 0.f, Z + 6.f)), FVector(1.2f, InLenY * 0.5f, 6.f));
		}

		// Curtains & under-window radiators on side walls.
		const float SillLocal = Z + (Storey == 0 ? WinSill : 90.f);
		for (float sy : { -1.f, +1.f })
		{
			const float Wy = sy > 0.f ? InMaxY - 5.f : InMinY + 5.f;
			for (float Cx : SideWinCenters)
			{
				if (bHasStairs && sy < 0.f && Cx > StairX0 - 40.f && Cx < StairX1 + 40.f) { continue; }
				const float RodZ = SillLocal + WinH + 14.f;
				const float CurtH = (RodZ - Z) - 18.f;
				if (CurtH > 60.f && RodZ < CeilZ - 6.f)
				{
					dSteel.AddBox(FTransform(FVector(Cx, Wy, RodZ)), FVector(WinW * 0.5f + 22.f, 1.5f, 1.5f));
					for (float sx : { -1.f, +1.f })
						dCurtain.AddBox(FTransform(FVector(Cx + sx * (WinW * 0.5f + 10.f), Wy, RodZ - CurtH * 0.5f)), FVector(13.f, 3.5f, CurtH * 0.5f));
				}
				if (SillLocal - Z > 68.f)
				{
					sRad.AddBox(FTransform(FVector(Cx, sy > 0.f ? InMaxY - 7.f : InMinY + 7.f, Z + 38.f)), FVector(FMath::Min(54.f, WinW * 0.45f), 5.f, 28.f));
				}
			}
		}

		// Staircase rising from this storey to the next.
		if (bCutStairCeil)
		{
			const int32 Steps = 16;
			const float Rise = StoreyH / Steps;
			const float Tread = StairRun / Steps;
			for (int32 i = 0; i < Steps; ++i)
			{
				const float Sx = StairX0 + Tread * (i + 0.5f);
				const float Sz = Z + Rise * (i + 0.5f);
				sWood.AddBox(FTransform(FVector(Sx, (StairY0 + StairY1) * 0.5f, Sz)), FVector(Tread * 0.56f, StairW * 0.48f, Rise * 0.5f));
			}
			// Handrail posts & slanted rail along the inner (StairY1) edge.
			for (int32 i = 0; i <= 4; ++i)
			{
				const float Tfrac = float(i) / 4.f;
				const float Px = FMath::Lerp(StairX0 + 8.f, StairX1 - 8.f, Tfrac);
				const float Pz = Z + StoreyH * Tfrac + 46.f;
				sWood.AddBox(FTransform(FVector(Px, StairY1 - 4.f, Pz)), FVector(2.5f, 2.5f, 46.f));
			}
			const float SlopeAng = FMath::RadiansToDegrees(FMath::Atan2(StoreyH, StairRun));
			const float RailLen = FMath::Sqrt(StoreyH * StoreyH + StairRun * StairRun);
			sWood.AddBox(FTransform(FRotator(SlopeAng, 0.f, 0.f), FVector((StairX0 + StairX1) * 0.5f, StairY1 - 4.f, Z + StoreyH * 0.5f + 92.f)),
				FVector(RailLen * 0.5f, 3.2f, 3.2f));
		}
		// Guardrail along stairwell cutout on upper floors.
		if (bCutStairFloor)
		{
			sWood.AddBox(FTransform(FVector((StairX0 + StairX1) * 0.5f, StairY1 + 3.f, Z + 92.f)), FVector(StairRun * 0.5f, 3.f, 3.f));
			for (int32 i = 0; i <= 5; ++i)
			{
				const float Px = FMath::Lerp(StairX0 + 4.f, StairX1 - 4.f, float(i) / 5.f);
				sWood.AddBox(FTransform(FVector(Px, StairY1 + 3.f, Z + 46.f)), FVector(2.2f, 2.2f, 46.f));
			}
		}

		// ---- Room layout & furnishing ----
		const float FrontMinY = bHasStairs ? (StairY1 + 20.f) : InMinY;
		const bool bSplitX = (InLenX >= 560.f);
		const float SplitX = bSplitX ? FMath::Lerp(InMinX, InMaxX, bHasStairs ? 0.58f : 0.50f) : InMaxX;
		const bool bSplitBackY = bSplitX && (InLenY >= 520.f);
		const float SplitY = bSplitBackY ? FMath::Lerp(InMinY, InMaxY, 0.56f) : InMaxY;
		const float MainDoorY = bSplitX ? FMath::Lerp(InMinY, InMaxY, bSplitBackY ? 0.50f : 0.50f) : 0.f;
		const float DoorClearHalf = IntDoorW * 0.5f + 16.f;

		if (bSplitX)
		{
			AddPartitionWithDoor(sWall, SplitX, InMinY, SplitX, InMaxY, Z, RoomH, true, 0.50f);
			if (bSplitBackY)
			{
				AddPartitionWithDoor(sWall2, SplitX + PartT * 0.5f, SplitY, InMaxX, SplitY, Z, RoomH, true, 0.42f);
			}
		}

		// 1. FRONT ZONE: Living Room + Dining/Kitchen
		const float FX0 = InMinX, FX1 = bSplitX ? (SplitX - PartT * 0.5f) : InMaxX;
		const float FLenX = FX1 - FX0;
		const float FLenY = InMaxY - FrontMinY;
		const float FCx = (FX0 + FX1) * 0.5f;
		const float FCy = (FrontMinY + InMaxY) * 0.5f;

		// Living room area (right side +Y if wide enough, else center).
		if (FLenY >= 340.f && FLenX >= 260.f)
		{
			const float LivY = InMaxY - FMath::Min(175.f, FLenY * 0.36f);
			const float LivX = FMath::Lerp(FX0 + 135.f, FX1 - 110.f, 0.52f);
			dRug.AddBox(FTransform(FVector(LivX, LivY, Z + 1.4f)), FVector(FMath::Min(115.f, FLenX * 0.32f), 110.f, 0.7f));
			AddSofa(FTransform(FRotator(0.f, 0.f, 0.f), FVector(FX0 + 62.f, LivY, Z)), FMath::Min(195.f, FLenY * 0.38f));
			AddCoffeeTable(FTransform(FRotator(0.f, 0.f, 0.f), FVector(LivX + 18.f, LivY, Z)));
			const float TVMaxW = bSplitX ? FMath::Max(0.f, (InMaxY - (MainDoorY + DoorClearHalf)) - 24.f) : 150.f;
			const float TVW = FMath::Min(FMath::Min(150.f, FLenY * 0.32f), TVMaxW);
			if (TVW >= 80.f)
			{
				const float TVY = bSplitX ? FMath::Max(LivY, MainDoorY + DoorClearHalf + TVW * 0.5f + 12.f) : LivY;
				AddTVStand(FTransform(FRotator(0.f, 180.f, 0.f), FVector(FX1 - 28.f, TVY, Z)), TVW);
				AddWallArt(FTransform(FRotator(0.f, 180.f, 0.f), FVector(FX1 - 1.f, TVY, Z + 172.f)), FMath::Min(86.f, TVW * 0.65f), 54.f);
			}
			AddFloorLamp(FVector(FX0 + 42.f, InMaxY - 34.f, Z));
			AddPlant(FVector(FX1 - 36.f, InMaxY - 36.f, Z), 1.05f);
		}

		// Kitchen / Dining zone (left side -Y, clamped clear of the central doorway into the back rooms).
		const float KitY0 = FrontMinY;
		const float KitY1Max = bSplitX ? FMath::Min(InMaxY, MainDoorY - DoorClearHalf - 8.f) : InMaxY;
		const float KitSpanY = FMath::Min(KitY1Max - KitY0, bHasStairs ? (InMaxY - FrontMinY) * 0.44f : FMath::Min(280.f, InLenY * 0.44f));
		if (KitSpanY >= 190.f && FLenX >= 250.f)
		{
			const float KitLen = FMath::Clamp(KitSpanY - 24.f, 180.f, 290.f);
			const float KitCy = KitY0 + KitSpanY * 0.5f;
			// Ceramic tile patch under kitchen.
			sTile.AddBox(FTransform(FVector(FX1 - 85.f, KitCy, Z + 1.2f)), FVector(82.f, KitSpanY * 0.48f, 1.2f));
			AddKitchenRun(FTransform(FRotator(0.f, 180.f, 0.f), FVector(FX1 - 34.f, KitCy, Z)), KitLen);
			if (FLenX >= 340.f && KitCy - 70.f > InMinY)
			{
				AddDiningSet(FTransform(FRotator(0.f, 90.f, 0.f), FVector(FX0 + 135.f, KitCy, Z)), (KitSpanY >= 240.f) ? 4 : 2);
			}
			AddBoxStack(FVector(FX0 + 38.f, KitY0 + 36.f, Z), Rng.RandRange(2, 3));
		}
		else if (FLenX >= 260.f && FLenY >= 240.f)
		{
			// Compact studio cottage: sofa + coffee table + dining table + kitchen along back wall.
			AddKitchenRun(FTransform(FRotator(0.f, 180.f, 0.f), FVector(FX1 - 34.f, FCy, Z)), FMath::Clamp(FLenY - 40.f, 160.f, 260.f));
			AddDiningSet(FTransform(FRotator(0.f, 0.f, 0.f), FVector(FCx - 20.f, FCy, Z)), 2);
		}

		AddCeilingLamp(FVector(FCx, FCy, CeilZ), Storey < 2);

		// 2. BACK ZONE: Bedroom(s) + Study / Bathroom
		if (bSplitX)
		{
			const float BX0 = SplitX + PartT * 0.5f, BX1 = InMaxX;
			const float BLenX = BX1 - BX0;
			// Master bedroom: Y in [InMinY .. SplitY - PartT*0.5]
			const float MRY1 = bSplitBackY ? (SplitY - PartT * 0.5f) : InMaxY;
			const float MRLenY = MRY1 - InMinY;
			if (BLenX >= 240.f && MRLenY >= 220.f)
			{
				const float BedY = FMath::Lerp(InMinY + 95.f, MRY1 - 95.f, 0.45f);
				const bool bDouble = (MRLenY >= 290.f);
				AddBed(FTransform(FRotator(0.f, 180.f, 0.f), FVector(BX1 - 104.f, BedY, Z)), bDouble);
				if (BedY - InMinY > 118.f)
					AddNightstand(FTransform(FRotator(0.f, 180.f, 0.f), FVector(BX1 - 26.f, BedY - (bDouble ? 106.f : 78.f), Z)), true);
				if (MRY1 - BedY > 118.f)
					AddNightstand(FTransform(FRotator(0.f, 180.f, 0.f), FVector(BX1 - 26.f, BedY + (bDouble ? 106.f : 78.f), Z)), false);
				dRug.AddBox(FTransform(FVector(BX1 - 110.f, BedY, Z + 1.4f)), FVector(92.f, bDouble ? 112.f : 80.f, 0.7f));
				AddWardrobe(FTransform(FRotator(0.f, 0.f, 0.f), FVector(BX0 + 32.f, InMinY + 72.f, Z)), 120.f, FMath::Min(215.f, RoomH - 25.f));
				if (MRLenY >= 300.f)
					AddBookshelf(FTransform(FRotator(0.f, 90.f, 0.f), FVector(BX0 + 135.f, InMinY + 18.f, Z)), 96.f, FMath::Min(205.f, RoomH - 25.f));
				AddWallArt(FTransform(FRotator(0.f, 180.f, 0.f), FVector(BX1 - 1.f, BedY, Z + 162.f)), 96.f, 58.f);
				AddCeilingLamp(FVector((BX0 + BX1) * 0.5f, (InMinY + MRY1) * 0.5f, CeilZ), Storey == 0);
			}

			// Second back room: Bathroom (ground floor / every other storey) or Study/Office.
			if (bSplitBackY)
			{
				const float SRY0 = SplitY + PartT * 0.5f;
				const float SRLenY = InMaxY - SRY0;
				if (BLenX >= 190.f && SRLenY >= 190.f)
				{
					if (Storey == 0 || (Storey % 2 == 1 && bApt))
					{
						AddBathroom(BX0, BX1, SRY0, InMaxY, Z);
					}
					else
					{
						// Study / Home office / storage room.
						const float SCy = (SRY0 + InMaxY) * 0.5f;
						dRug.AddBox(FTransform(FVector((BX0 + BX1) * 0.5f, SCy, Z + 1.4f)), FVector(78.f, 88.f, 0.7f));
						AddDesk(FTransform(FRotator(0.f, 180.f, 0.f), FVector(BX1 - 36.f, SCy, Z)));
						AddBookshelf(FTransform(FRotator(0.f, -90.f, 0.f), FVector(BX0 + 70.f, InMaxY - 18.f, Z)), 105.f, FMath::Min(205.f, RoomH - 25.f));
						AddPlant(FVector(BX0 + 36.f, SRY0 + 36.f, Z), 0.9f);
						AddBoxStack(FVector(BX1 - 42.f, SRY0 + 40.f, Z), 2);
					}
					AddCeilingLamp(FVector((BX0 + BX1) * 0.5f, (SRY0 + InMaxY) * 0.5f, CeilZ), false);
				}
			}
		}
		else if (InLenY >= 360.f)
		{
			// Small unsplit house: tuck a single bed + bookshelf + lamp in the back-right corner.
			AddBed(FTransform(FRotator(0.f, 180.f, 0.f), FVector(InMaxX - 104.f, InMaxY - 62.f, Z)), false);
			AddBookshelf(FTransform(FRotator(0.f, -90.f, 0.f), FVector(InMinX + 68.f, InMaxY - 18.f, Z)), 90.f, FMath::Min(195.f, RoomH - 25.f));
			AddPlant(FVector(InMinX + 36.f, InMinY + 36.f, Z), 0.95f);
		}
	}

	Sol.Build(InteriorMesh, true);
	InteriorMesh->SetCullDistance(6500.f);
	Dec.Build(DecorMesh, false);
	DecorMesh->SetCullDistance(3800.f);
}
