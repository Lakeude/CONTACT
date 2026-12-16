// CONTACT - ContactSystems: seeded procedural buildings. See ContactProcBuilding.h.
#include "ContactProcBuilding.h"
#include "ContactDestruction.h"
#include "ContactMeshKit.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"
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
}

AContactProcBuilding* AContactProcBuilding::Spawn(UWorld* World, const FTransform& Where, int32 InSeed)
{
	if (!World) { return nullptr; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactProcBuilding* A = World->SpawnActorDeferred<AContactProcBuilding>(StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!A) { return nullptr; }
	A->Seed = InSeed;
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
	Rebuild();
}

AContactDestructible* AContactProcBuilding::SpawnWallPanel(const FTransform& Local, int32 CellsAlong, int32 CellsHigh, float AlongCm, float ThickCm, float HighCm, FName Material)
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
	// Masonry: failure energy scales with cell volume (thicker walls hold longer). Rifle chips; RPG opens a local bay.
	const float CellVol = Wall->CellCm.X * Wall->CellCm.Y * Wall->CellCm.Z;
	Wall->CellStrengthJ = FMath::Clamp(CellVol * 0.38f + ThickCm * 120.f, 8500.f, 24000.f);
	Wall->MaterialName = Material;
	Wall->FinishSpawning(WorldT);
	return Wall;
}

void AContactProcBuilding::Rebuild()
{
	if (bBuilt || !Shell) { return; }
	bBuilt = true;

	FRandomStream Rng(Seed);
	const float W = Rng.FRandRange(420.f, 900.f);     // width (Y)
	const float D = Rng.FRandRange(480.f, 1100.f);    // depth (X)
	const float H = Rng.FRandRange(280.f, 420.f);     // wall height
	const float Wall = Rng.FRandRange(22.f, 32.f);    // wall thickness
	const float DoorW = Rng.FRandRange(90.f, 130.f);
	const float DoorH = Rng.FRandRange(200.f, 230.f);
	const int32 WinCount = Rng.RandRange(1, 3);
	const float WinW = Rng.FRandRange(70.f, 110.f);
	const float WinH = Rng.FRandRange(80.f, 120.f);
	const float WinSill = Rng.FRandRange(90.f, 120.f);
	const float RoofOver = Rng.FRandRange(20.f, 55.f);
	const float RoofThick = Rng.FRandRange(14.f, 22.f);
	const bool bPitchRoof = Rng.FRand() > 0.35f;
	const float Pitch = bPitchRoof ? Rng.FRandRange(40.f, 90.f) : 0.f;
	const FName WallMat = TEXT("Obj_Brick");
	const FName WoodMat = TEXT("Obj_Wood");

	FContactMeshKit Kit;
	FContactMeshSection& Wood = Kit.Section(TEXT("Wood"));
	Wood.MaterialName = TEXT("Wood");

	const float Hx = D * 0.5f, Hy = W * 0.5f;

	// Floor + roof stay as a solid shell (walkable). Walls are cellular so they can blow out.
	Wood.AddBox(FTransform(FVector(0.f, 0.f, Wall * 0.5f)), FVector(Hx, Hy, Wall * 0.5f));
	if (bPitchRoof)
	{
		// Roll about X: opposite signs make a ridge (^). The old ±18 signs produced an inverted valley.
		const float Rise = Pitch;
		const float Ang = FMath::Clamp(Rise * 0.35f, 16.f, 32.f);
		const float RidgeZ = H + Rise * 0.55f;
		Wood.AddBox(FTransform(FRotator(0.f, 0.f, -Ang), FVector(0.f, -Hy * 0.28f, RidgeZ)), FVector(Hx + RoofOver, Hy * 0.58f, RoofThick * 0.5f));
		Wood.AddBox(FTransform(FRotator(0.f, 0.f, +Ang), FVector(0.f, +Hy * 0.28f, RidgeZ)), FVector(Hx + RoofOver, Hy * 0.58f, RoofThick * 0.5f));
	}
	else
	{
		Wood.AddBox(FTransform(FVector(0.f, 0.f, H + RoofThick * 0.5f)), FVector(Hx + RoofOver, Hy + RoofOver, RoofThick * 0.5f));
	}
	Kit.Build(Shell, true);
	Shell->SetCullDistance(20000.f);

	if (!HasAuthority()) { return; }

	auto Cells = [](float Len, float Prefer) -> int32 { return FMath::Clamp(FMath::RoundToInt(Len / Prefer), 2, 28); };

	// Front wall (−X): left / right of the door + lintel. Local X of a panel runs along the wall (world Y).
	{
		const float Side = (W - DoorW) * 0.5f;
		const int32 NZ = Cells(H, 28.f);
		if (Side > Wall)
		{
			const int32 NX = Cells(Side, 36.f);
			SpawnWallPanel(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-Hx + Wall * 0.5f, -(Hy - Side * 0.5f), 0.f)), NX, NZ, Side, Wall, H, WallMat);
			SpawnWallPanel(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-Hx + Wall * 0.5f, +(Hy - Side * 0.5f), 0.f)), NX, NZ, Side, Wall, H, WallMat);
		}
		const float Above = H - DoorH;
		if (Above > 16.f)
		{
			const int32 NX = Cells(DoorW, 36.f);
			const int32 NZa = Cells(Above, 28.f);
			SpawnWallPanel(FTransform(FRotator(0.f, 90.f, 0.f), FVector(-Hx + Wall * 0.5f, 0.f, DoorH)), NX, NZa, DoorW, Wall, Above, WallMat);
		}
	}

	// Back wall (+X)
	{
		const int32 NX = Cells(W, 36.f);
		const int32 NZ = Cells(H, 28.f);
		SpawnWallPanel(FTransform(FRotator(0.f, -90.f, 0.f), FVector(+Hx - Wall * 0.5f, 0.f, 0.f)), NX, NZ, W, Wall, H, WallMat);
	}

	// Side walls (−Y / +Y) with window gaps (sill + header + posts), same segmentation as the old solid shell.
	auto SideWithWindows = [&](float YSign)
	{
		const float Yc = YSign * (Hy - Wall * 0.5f);
		const float Yaw = YSign > 0.f ? 0.f : 180.f;
		TArray<float> WinCenters;
		for (int32 i = 0; i < WinCount; ++i)
		{
			WinCenters.Add(FMath::Lerp(-Hx + Wall + WinW, Hx - Wall - WinW, (i + 1.f) / (WinCount + 1.f)));
		}
		float Cursor = -Hx;
		const int32 NZ = Cells(H, 28.f);
		for (int32 i = 0; i <= WinCenters.Num(); ++i)
		{
			const float Next = (i < WinCenters.Num()) ? (WinCenters[i] - WinW * 0.5f) : Hx;
			const float Seg = Next - Cursor;
			if (Seg > 20.f)
			{
				const int32 NX = Cells(Seg, 36.f);
				SpawnWallPanel(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Cursor + Seg * 0.5f, Yc, 0.f)), NX, NZ, Seg, Wall, H, WallMat);
			}
			if (i < WinCenters.Num())
			{
				const float Cx = WinCenters[i];
				const int32 NXw = Cells(WinW, 36.f);
				const int32 NZs = Cells(WinSill, 28.f);
				SpawnWallPanel(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Cx, Yc, 0.f)), NXw, NZs, WinW, Wall, WinSill, WallMat);
				const float Top0 = WinSill + WinH, TopH = H - Top0;
				if (TopH > 16.f)
				{
					const int32 NZt = Cells(TopH, 28.f);
					SpawnWallPanel(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Cx, Yc, Top0)), NXw, NZt, WinW, Wall, TopH, WallMat);
				}
				Cursor = Cx + WinW * 0.5f;
			}
		}
	};
	SideWithWindows(-1.f);
	SideWithWindows(+1.f);

	(void)WoodMat;
}
