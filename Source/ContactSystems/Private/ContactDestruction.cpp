// CONTACT - ContactSystems: destruction.

#include "ContactDestruction.h"
#include "ContactRangeTarget.h"
#include "ContactProcBuilding.h"
#include "ContactInteractiveDoor.h"
#include "ContactAudio.h"
#include "ContactMedical.h"
#include "ContactCharacter.h"
#include "ContactVehicle.h"
#include "ContactDamage.h"
#include "ContactVegetation.h"
#include "ContactTerrain.h"
#include "ContactTypes.h"
#include "ContactMeshKit.h"
#include "ProceduralMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "ContactFx.h"
#include "ContactFeedback.h"
#include "ContactAudio.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "PhysicsEngine/BodyInstance.h"
#include "CollisionQueryParams.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace
{
	TArray<TWeakObjectPtr<AActor>> GDebris;
	constexpr int32 MaxDebrisAlive = 220;
	constexpr int32 MaxDebrisPerEvent = 48;

	bool GetBit(const TArray<uint8>& Bits, int32 I) { return Bits.IsValidIndex(I >> 3) && (Bits[I >> 3] & (1 << (I & 7))) != 0; }
	void PutBit(TArray<uint8>& Bits, int32 I, bool b) { if (Bits.IsValidIndex(I >> 3)) { if (b) { Bits[I >> 3] |= (1 << (I & 7)); } else { Bits[I >> 3] &= ~(1 << (I & 7)); } } }

	void TrimDebris()
	{
		GDebris.RemoveAll([](const TWeakObjectPtr<AActor>& A) { return !A.IsValid(); });
		while (GDebris.Num() >= MaxDebrisAlive) { if (AActor* Old = GDebris[0].Get()) { Old->Destroy(); } GDebris.RemoveAt(0); }
	}

	/** Irregular rock / sod / rubble: simple-collision body for physics + lumpy visual mesh (complex collision cannot simulate). */
	AActor* SpawnChunk(UWorld* World, const FVector& At, const FRotator& Rot, const FVector& RadiiCm, FName MatName, UMaterialInterface* MatOverride, const FVector& Velocity, const FVector& AngDeg, float MassKg, float LifeS, int32 Seed)
	{
		if (!World) { return nullptr; }
		static UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube) { return nullptr; }
		TrimDebris();
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Piece = World->SpawnActor<AStaticMeshActor>(At, Rot, Params);
		if (!Piece) { return nullptr; }
		Piece->SetMobility(EComponentMobility::Movable);
		UStaticMeshComponent* Body = Piece->GetStaticMeshComponent();
		Body->SetStaticMesh(Cube);
		Body->SetWorldScale3D(RadiiCm * 0.018f);   // cube is 100 cm; scale to ~chunk AABB
		Body->SetVisibility(false);
		Body->SetHiddenInGame(true);
		Body->SetCollisionProfileName(TEXT("PhysicsActor"));
		Body->SetSimulatePhysics(true);
		Body->SetMassOverrideInKg(NAME_None, FMath::Max(0.2f, MassKg));
		Body->SetPhysicsLinearVelocity(Velocity);
		Body->SetPhysicsAngularVelocityInDegrees(AngDeg);

		UProceduralMeshComponent* Vis = NewObject<UProceduralMeshComponent>(Piece, TEXT("ChunkVis"));
		Vis->SetupAttachment(Body);
		Vis->SetMobility(EComponentMobility::Movable);
		Vis->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Vis->SetGenerateOverlapEvents(false);
		Vis->SetCastShadow(true);
		Vis->RegisterComponent();

		FContactMeshKit Kit;
		FContactMeshSection& S = Kit.Section(MatName);
		S.MaterialName = MatName;
		S.bCollide = false;
		const float Noise = 0.42f + (Seed % 7) * 0.035f;
		S.AddBlob(FTransform::Identity, RadiiCm, 5, 9, Noise, Seed, 0.1f);
		if ((Seed % 3) != 0)
		{
			const FVector Off(RadiiCm.X * 0.38f, RadiiCm.Y * -0.22f, RadiiCm.Z * 0.18f);
			S.AddBlob(FTransform(Off), RadiiCm * FVector(0.48f, 0.55f, 0.42f), 4, 7, Noise + 0.12f, Seed + 17, 0.f);
		}
		Kit.Build(Vis, false);
		if (MatOverride) { Vis->SetMaterial(0, MatOverride); }

		Piece->SetLifeSpan(LifeS);
		GDebris.Add(Piece);
		return Piece;
	}
}

AContactDestructible::AContactDestructible()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = false;
	SetNetCullDistanceSquared(400000.0 * 400000.0 / 100.0);

	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->bUseAsyncCooking = false;   // a hole must be a hole to the very next bullet
	Mesh->bUseComplexAsSimpleCollision = true;
	SetRootComponent(Mesh);
	Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
}

void AContactDestructible::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactDestructible, AliveBits);
	DOREPLIFETIME_CONDITION(AContactDestructible, Grid, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AContactDestructible, CellCm, COND_InitialOnly);
}

void AContactDestructible::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) { InitialiseCells(); }
	if (AliveBits.Num() > 0) { RebuildMesh(); }
	if (AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(GetOwner())) { Bldg->RefreshInteriorLiner(); }
	else if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AContactProcBuilding> It(World); It; ++It)
		{
			if (It->OwnsWallPanel(this)) { SetOwner(*It); It->RefreshInteriorLiner(); break; }
		}
	}
}

void AContactDestructible::InitialiseCells()
{
	const int32 N = GetCellCount();
	Strength.Init(CellStrengthJ, N);
	AliveBits.Init(0, (N + 7) / 8);
	for (int32 i = 0; i < N; ++i) { PutBit(AliveBits, i, true); }
	bInitialised = true;
}

void AContactDestructible::OnRep_Alive()
{
	RebuildMesh();
	if (AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(GetOwner())) { Bldg->RefreshInteriorLiner(); }
	else if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AContactProcBuilding> It(World); It; ++It)
		{
			if (It->OwnsWallPanel(this)) { SetOwner(*It); It->RefreshInteriorLiner(); break; }
		}
	}
}

bool AContactDestructible::IsCellAlive(int32 Index) const { return Index >= 0 && Index < GetCellCount() && GetBit(AliveBits, Index); }
bool AContactDestructible::IsCellAlive(int32 X, int32 Y, int32 Z) const
{
	return X >= 0 && Y >= 0 && Z >= 0 && X < Grid.X && Y < Grid.Y && Z < Grid.Z && GetBit(AliveBits, CellIndex(X, Y, Z));
}
int32 AContactDestructible::GetAliveCount() const { int32 N = 0; for (int32 i = 0; i < GetCellCount(); ++i) { N += GetBit(AliveBits, i) ? 1 : 0; } return N; }

FVector AContactDestructible::CellCenterWorld(int32 X, int32 Y, int32 Z) const
{
	const FVector Local((X + 0.5) * CellCm.X - Grid.X * CellCm.X * 0.5, (Y + 0.5) * CellCm.Y - Grid.Y * CellCm.Y * 0.5, (Z + 0.5) * CellCm.Z);
	return GetActorTransform().TransformPosition(Local);
}

int32 AContactDestructible::GetTriangleCount() const
{
	const FProcMeshSection* S = Mesh ? Mesh->GetProcMeshSection(0) : nullptr;
	return S ? S->ProcIndexBuffer.Num() / 3 : 0;
}

void AContactDestructible::RebuildMesh()
{
	if (!Mesh || Grid.X <= 0 || Grid.Y <= 0 || Grid.Z <= 0) { return; }
	TArray<FVector> V; TArray<int32> Tri; TArray<FVector> Nr; TArray<FVector2D> UV; TArray<FLinearColor> Col;
	const FVector Origin(-Grid.X * CellCm.X * 0.5, -Grid.Y * CellCm.Y * 0.5, 0.0);

	// Deterministic shared-corner jitter so interior blast-hole edges look like jagged crumbled masonry instead of crisp voxels.
	auto CornerJitter = [&](int32 CX, int32 CY, int32 CZ) -> FVector
	{
		// Keep outer perimeter boundaries perfectly flush so intact walls meet frames, floor, and roof seamlessly.
		if (CX <= 0 || CX >= Grid.X || CZ <= 0 || CZ >= Grid.Z) { return FVector::ZeroVector; }
		int32 AliveNear = 0, TotalNear = 0;
		for (int32 dz = -1; dz <= 0; ++dz)
		for (int32 dx = -1; dx <= 0; ++dx)
		{
			const int32 nx = CX + dx, nz = CZ + dz;
			if (nx >= 0 && nx < Grid.X && nz >= 0 && nz < Grid.Z)
			{
				++TotalNear;
				if (IsCellAlive(nx, 0, nz)) { ++AliveNear; }
			}
		}
		if (AliveNear == TotalNear || AliveNear == 0) { return FVector::ZeroVector; }
		auto H = [](int32 A, int32 B, int32 C, int32 S) -> float
		{
			uint32 U = static_cast<uint32>(A * 374761393 + B * 668265263 + C * 2246822519 + S * 3266489917);
			U = (U ^ (U >> 13)) * 1274126177u;
			return ((U ^ (U >> 16)) & 0xFFFFu) / 32767.5f - 1.f;
		};
		return FVector(H(CX, CY, CZ, 1) * CellCm.X * 0.24f, H(CX, CY, CZ, 2) * CellCm.Y * 0.16f, H(CX, CY, CZ, 3) * CellCm.Z * 0.26f);
	};

	for (int32 Z = 0; Z < Grid.Z; ++Z)
	for (int32 Y = 0; Y < Grid.Y; ++Y)
	for (int32 X = 0; X < Grid.X; ++X)
	{
		if (!IsCellAlive(X, Y, Z)) { continue; }
		const int32 Idx[3] = { X, Y, Z };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		for (int32 Sign = -1; Sign <= 1; Sign += 2)
		{
			int32 N[3] = { Idx[0], Idx[1], Idx[2] };
			N[Axis] += Sign;
			if (IsCellAlive(N[0], N[1], N[2])) { continue; }   // hidden face
			const bool bFracturedEdge = (N[0] >= 0 && N[0] < Grid.X && N[1] >= 0 && N[1] < Grid.Y && N[2] >= 0 && N[2] < Grid.Z);
			const int32 U = (Axis + 1) % 3, W = (Axis + 2) % 3;
			int32 C0[3] = { Idx[0], Idx[1], Idx[2] };
			if (Sign > 0) { C0[Axis] += 1; }
			auto Corner = [&](int32 du, int32 dw) -> FVector
			{
				int32 C[3] = { C0[0], C0[1], C0[2] };
				C[U] += du; C[W] += dw;
				return Origin + FVector(C[0] * CellCm.X, C[1] * CellCm.Y, C[2] * CellCm.Z) + CornerJitter(C[0], C[1], C[2]);
			};
			const FVector P00 = Corner(0, 0), P10 = Corner(1, 0), P11 = Corner(1, 1), P01 = Corner(0, 1);
			const FVector EdgeA = P10 - P00, EdgeB = P01 - P00;
			FVector Normal = (Sign < 0 ? FVector::CrossProduct(EdgeA, EdgeB) : FVector::CrossProduct(EdgeB, EdgeA)).GetSafeNormal();
			if (Normal.IsNearlyZero()) { Normal = FVector::ZeroVector; Normal[Axis] = static_cast<double>(Sign); }
			const FLinearColor Tint = bFracturedEdge ? FLinearColor(0.54f, 0.48f, 0.44f, 1.f) : FLinearColor::White;
			const int32 B = V.Num();
			if (Sign < 0) { V.Add(P00); V.Add(P10); V.Add(P11); V.Add(P01); }
			else          { V.Add(P00); V.Add(P01); V.Add(P11); V.Add(P10); }
			for (int32 k = 0; k < 4; ++k)
			{
				Nr.Add(Normal);
				const FVector& P = V[B + k];
				UV.Add(FVector2D(P[U] / 100.0, P[W] / 100.0));
				Col.Add(Tint);
			}
			Tri.Add(B); Tri.Add(B + 1); Tri.Add(B + 2);
			Tri.Add(B); Tri.Add(B + 2); Tri.Add(B + 3);
		}
	}

	Mesh->ClearAllMeshSections();
	if (V.Num() > 0)
	{
		Mesh->CreateMeshSection_LinearColor(0, V, Tri, Nr, UV, Col, TArray<FProcMeshTangent>(), true);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), *MaterialName.ToString(), *MaterialName.ToString())))
		{
			Mesh->SetMaterial(0, M);
		}
	}
	Mesh->SetCollisionEnabled(V.Num() > 0 ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

int32 AContactDestructible::FindCell(const FVector& WorldPoint, const FVector& Direction) const
{
	auto SearchNear = [this, &WorldPoint](const FVector& Sample) -> int32
	{
		const FVector Local = GetActorTransform().InverseTransformPosition(Sample);
		const int32 X = FMath::FloorToInt((Local.X + Grid.X * CellCm.X * 0.5) / CellCm.X);
		const int32 Y = FMath::FloorToInt((Local.Y + Grid.Y * CellCm.Y * 0.5) / CellCm.Y);
		const int32 Z = FMath::FloorToInt(Local.Z / CellCm.Z);
		int32 Best = INDEX_NONE; double BestD = 1e30;
		for (int32 dz = -2; dz <= 2; ++dz) for (int32 dy = -2; dy <= 2; ++dy) for (int32 dx = -2; dx <= 2; ++dx)
		{
			const int32 cx = X + dx, cy = Y + dy, cz = Z + dz;
			if (!IsCellAlive(cx, cy, cz)) { continue; }
			const double D = FVector::DistSquared(CellCenterWorld(cx, cy, cz), WorldPoint);
			if (D < BestD) { BestD = D; Best = CellIndex(cx, cy, cz); }
		}
		return Best;
	};
	const FVector Dir = Direction.GetSafeNormal();
	const float Nudge = FMath::Max(2.f, CellCm.GetMin() * 0.35f);
	int32 Best = SearchNear(WorldPoint + Dir * Nudge);
	if (Best == INDEX_NONE) { Best = SearchNear(WorldPoint - Dir * Nudge); }
	if (Best == INDEX_NONE) { Best = SearchNear(WorldPoint); }
	if (Best == INDEX_NONE)
	{
		double BestD = FMath::Square(90.0);
		for (int32 Z = 0; Z < Grid.Z; ++Z) for (int32 Y = 0; Y < Grid.Y; ++Y) for (int32 X = 0; X < Grid.X; ++X)
		{
			if (!IsCellAlive(X, Y, Z)) { continue; }
			const double D = FVector::DistSquared(CellCenterWorld(X, Y, Z), WorldPoint);
			if (D < BestD) { BestD = D; Best = CellIndex(X, Y, Z); }
		}
	}
	return Best;
}

void AContactDestructible::SetAlive(int32 Index, bool bAlive) { PutBit(AliveBits, Index, bAlive); }

void AContactDestructible::CollapseUnsupported(const FVector& Impulse, int32& OutDestroyed)
{
	// Flood fill from every living cell on the ground row through face neighbours.
	TArray<uint8> Supported; Supported.Init(0, GetCellCount());
	TArray<int32> Stack;
	for (int32 Y = 0; Y < Grid.Y; ++Y) for (int32 X = 0; X < Grid.X; ++X)
	{
		if (IsCellAlive(X, Y, 0)) { Supported[CellIndex(X, Y, 0)] = 1; Stack.Add(CellIndex(X, Y, 0)); }
	}
	while (Stack.Num() > 0)
	{
		const int32 I = Stack.Pop();
		const int32 X = I % Grid.X, Y = (I / Grid.X) % Grid.Y, Z = I / (Grid.X * Grid.Y);
		static const int32 D[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
		for (const auto& d : D)
		{
			const int32 nx = X + d[0], ny = Y + d[1], nz = Z + d[2];
			if (!IsCellAlive(nx, ny, nz)) { continue; }
			const int32 J = CellIndex(nx, ny, nz);
			if (!Supported[J]) { Supported[J] = 1; Stack.Add(J); }
		}
	}
	TArray<FVector_NetQuantize> Pieces;
	int32 Fallen = 0;
	for (int32 I = 0; I < GetCellCount(); ++I)
	{
		if (IsCellAlive(I) && !Supported[I])
		{
			SetAlive(I, false); ++Fallen;
			const int32 X = I % Grid.X, Y = (I / Grid.X) % Grid.Y, Z = I / (Grid.X * Grid.Y);
			Pieces.Add(CellCenterWorld(X, Y, Z));
		}
	}
	if (Fallen > 0)
	{
		OutDestroyed += Fallen; CollapsedTotal += Fallen;
		// Spread the visible debris out when a lot comes down at once.
		TArray<FVector_NetQuantize> Sample;
		const int32 Step = FMath::Max(1, Pieces.Num() / MaxDebrisPerEvent);
		for (int32 i = 0; i < Pieces.Num(); i += Step) { Sample.Add(Pieces[i]); }
		MulticastDebris(Sample, Impulse * 0.3);
	}
}

void AContactDestructible::KillCells(const TArray<int32>& Cells, const FVector& DebrisImpulse, int32& OutDestroyed)
{
	TArray<FVector_NetQuantize> Pieces;
	for (int32 I : Cells)
	{
		if (!IsCellAlive(I)) { continue; }
		SetAlive(I, false); ++OutDestroyed;
		const int32 X = I % Grid.X, Y = (I / Grid.X) % Grid.Y, Z = I / (Grid.X * Grid.Y);
		Pieces.Add(CellCenterWorld(X, Y, Z));
	}
	if (Pieces.Num() > 0)
	{
		TArray<FVector_NetQuantize> Sample;
		const int32 Step = FMath::Max(1, Pieces.Num() / MaxDebrisPerEvent);
		for (int32 i = 0; i < Pieces.Num(); i += Step) { Sample.Add(Pieces[i]); }
		MulticastDebris(Sample, DebrisImpulse);
	}
}

int32 AContactDestructible::ApplyImpact(const FVector& WorldPoint, const FVector& Direction, float EnergyJ)
{
	if (!HasAuthority() || !bInitialised) { return 0; }
	const int32 C = FindCell(WorldPoint, Direction);
	if (C == INDEX_NONE) { return 0; }
	Strength[C] -= EnergyJ;
	int32 Destroyed = 0;
	if (Strength[C] <= 0.f)
	{
		KillCells({ C }, Direction.GetSafeNormal() * 150.0, Destroyed);
		CollapseUnsupported(Direction.GetSafeNormal() * 100.0, Destroyed);
		RebuildMesh();
		ForceNetUpdate();
		AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(GetOwner());
		if (!Bldg)
		{
			for (TActorIterator<AContactProcBuilding> It(GetWorld()); It; ++It) { if (It->OwnsWallPanel(this)) { Bldg = *It; break; } }
		}
		if (Bldg)
		{
			Bldg->MirrorWallDamage(this, WorldPoint, FMath::Max(CellCm.X, CellCm.Z) * 0.85f);
			Bldg->NotifyWallDamaged(WorldPoint);
		}
	}
	return Destroyed;
}

int32 AContactDestructible::BreakCellsNear(const FVector& WorldPoint, float RadiusCm)
{
	if (!HasAuthority() || !bInitialised || RadiusCm <= 1.f) { return 0; }
	TArray<int32> Dead;
	for (int32 Z = 0; Z < Grid.Z; ++Z) for (int32 Y = 0; Y < Grid.Y; ++Y) for (int32 X = 0; X < Grid.X; ++X)
	{
		if (!IsCellAlive(X, Y, Z)) { continue; }
		if (FVector::Dist(CellCenterWorld(X, Y, Z), WorldPoint) <= RadiusCm) { Dead.Add(CellIndex(X, Y, Z)); }
	}
	int32 Destroyed = 0;
	if (Dead.Num() > 0)
	{
		KillCells(Dead, FVector::UpVector * 80.f, Destroyed);
		CollapseUnsupported(FVector::UpVector * 40.f, Destroyed);
		RebuildMesh();
		ForceNetUpdate();
		if (AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(GetOwner())) { Bldg->RefreshInteriorLiner(); }
		else if (UWorld* World = GetWorld())
		{
			for (TActorIterator<AContactProcBuilding> It(World); It; ++It)
			{
				if (It->OwnsWallPanel(this)) { SetOwner(*It); It->RefreshInteriorLiner(); break; }
			}
		}
	}
	return Destroyed;
}

int32 AContactDestructible::ApplyBlast(const FVector& WorldCenter, float RadiusCm, float EnergyJ)
{
	if (!HasAuthority() || !bInitialised) { return 0; }
	const float Wkg = EnergyJ / 4.184e6f;
	const float CubeRootW = FMath::Max(FMath::Pow(Wkg, 1.f / 3.f), 0.05f);
	// Face area of one cell (cm²) — thicker / larger bricks soak more before failing.
	const float FaceCm2 = FMath::Max(CellCm.X * CellCm.Z, 1.f);
	TArray<int32> Dead;
	FVector MeanDir = FVector::ZeroVector;
	for (int32 Z = 0; Z < Grid.Z; ++Z) for (int32 Y = 0; Y < Grid.Y; ++Y) for (int32 X = 0; X < Grid.X; ++X)
	{
		if (!IsCellAlive(X, Y, Z)) { continue; }
		const FVector P = CellCenterWorld(X, Y, Z);
		const float D = static_cast<float>(FVector::Dist(P, WorldCenter));
		if (D > RadiusCm) { continue; }
		const int32 I = CellIndex(X, Y, Z);
		// Hopkinson–Cranz scaled distance Z = R_m / W_kg^(1/3). Near-field impulse falls ~1/(1+Z²).
		const float Zscaled = (D * 0.01f) / CubeRootW;
		float Deposit = EnergyJ * 0.020f / (1.f + Zscaled * Zscaled * FMath::Square(CubeRootW) * 1.15f);
		// Thin walls: blast grazing along the face dumps less into a cell than a head-on hit.
		const FVector Out = GetActorTransform().TransformVectorNoScale(FVector(0.f, 1.f, 0.f)).GetSafeNormal();
		const FVector In = (WorldCenter - P).GetSafeNormal();
		const float Facing = FMath::Clamp(FMath::Abs(FVector::DotProduct(Out, In)), 0.35f, 1.f);
		// Organic per-cell strength/coupling jitter so blast breaches are ragged ovals instead of perfect circles.
		uint32 CellHash = static_cast<uint32>(X * 73856093 ^ Y * 19349663 ^ Z * 83492791);
		CellHash = (CellHash ^ (CellHash >> 13)) * 1274126177u;
		const float Ragged = FMath::Lerp(0.68f, 1.38f, ((CellHash ^ (CellHash >> 16)) & 0xFFFFu) / 65535.f);
		Deposit *= Facing * FMath::Clamp(FaceCm2 / 1200.f, 0.65f, 1.45f) * Ragged;
		Strength[I] -= Deposit;
		if (Strength[I] <= 0.f) { Dead.Add(I); MeanDir += (P - WorldCenter).GetSafeNormal(); }
	}
	int32 Destroyed = 0;
	const float Throw = FMath::Clamp(280.f + 420.f * CubeRootW, 350.f, 1100.f);
	if (Dead.Num() > 0)
	{
		KillCells(Dead, MeanDir.GetSafeNormal() * Throw, Destroyed);
	}
	CollapseUnsupported(FVector(0, 0, Throw * 0.2f), Destroyed);
	if (Destroyed > 0)
	{
		RebuildMesh();
		ForceNetUpdate();
		AContactProcBuilding* Bldg = Cast<AContactProcBuilding>(GetOwner());
		if (!Bldg)
		{
			for (TActorIterator<AContactProcBuilding> It(GetWorld()); It; ++It) { if (It->OwnsWallPanel(this)) { Bldg = *It; break; } }
		}
		if (Bldg)
		{
			Bldg->MirrorWallDamage(this, WorldCenter, RadiusCm);
			Bldg->NotifyWallDamaged(WorldCenter);
		}
	}
	return Destroyed;
}

void AContactDestructible::MulticastDebris_Implementation(const TArray<FVector_NetQuantize>& Positions, FVector_NetQuantize Impulse)
{
	SpawnDebris(Positions, Impulse);
	if (GetNetMode() != NM_DedicatedServer && Positions.Num() > 0)
	{
		if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { A->PlayAt(ContactAudio::ESound::DebrisCrash, Positions[0], 0.7f); }
	}
}

void AContactDestructible::SpawnDebris(const TArray<FVector_NetQuantize>& Positions, const FVector& Impulse)
{
	if (GetNetMode() == NM_DedicatedServer) { return; }
	UWorld* World = GetWorld();
	if (!World) { return; }
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), *MaterialName.ToString(), *MaterialName.ToString()));
	if (!Mat) { Mat = ContactMaterials::ForSurface(EContactSurface::Concrete); }
	FRandomStream Rand(static_cast<int32>(Positions.Num() * 7919 + (Positions.Num() ? Positions[0].X : 0)));
	const FVector Half = CellCm * 0.42f;
	for (const FVector& P : Positions)
	{
		const FVector Radii(
			Half.X * Rand.FRandRange(0.50f, 1.15f),
			Half.Y * Rand.FRandRange(0.45f, 1.05f),
			Half.Z * Rand.FRandRange(0.40f, 1.00f));
		const FVector Jitter(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-0.1f, 1.f));
		const float Mass = FMath::Max(1.4f, static_cast<float>(Radii.X * Radii.Y * Radii.Z) * 2.4e-3f);   // ~brick density
		if (SpawnChunk(World, P, GetActorRotation() + FRotator(Rand.FRandRange(-45.f, 45.f), Rand.FRandRange(0.f, 360.f), Rand.FRandRange(-35.f, 35.f)),
			Radii, MaterialName, Mat, Impulse * Rand.FRandRange(0.75f, 1.25f) + Jitter * 320.0, Jitter * 540.0, Mass, Rand.FRandRange(14.f, 26.f), Rand.RandRange(1, 99999)))
		{
			++DebrisSpawned;
		}
		// Secondary faster small brick/mortar chips for multi-scale realism.
		for (int32 c = 0; c < 2; ++c)
		{
			if (Rand.FRand() > 0.65f) { continue; }
			const FVector ChipR = Radii * Rand.FRandRange(0.24f, 0.46f);
			const FVector ChipJ(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(0.f, 1.f));
			SpawnChunk(World, P + ChipJ * 10.f, FRotator(Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f)),
				ChipR, MaterialName, Mat, Impulse * Rand.FRandRange(1.05f, 1.55f) + ChipJ * 460.0, ChipJ * 820.0, Mass * 0.18f, Rand.FRandRange(8.f, 16.f), Rand.RandRange(1, 99999));
		}
	}
	// Throw wood lath / rebar splinters from the breached interior on meaningful breaks.
	if (Positions.Num() >= 2)
	{
		const FVector Dir = Impulse.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Impulse.GetSafeNormal();
		ContactExplosion::SpawnWoodSplinters(World, Positions[Positions.Num() / 2], Dir, FMath::Clamp(Positions.Num() / 2, 4, 16), FMath::Clamp(static_cast<float>(Impulse.Size()) * 1.1f, 320.f, 880.f), true);
	}
}

// =====================================================================================================================
// Explosions
// =====================================================================================================================

AContactBlastMarker::AContactBlastMarker()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;
	SetReplicatingMovement(false);
	SetLifeSpan(4.f);
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Flash"));
	SetRootComponent(Light);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetCastShadows(false);
	Light->SetLightColor(FLinearColor(1.f, 0.6f, 0.25f));
	Light->SetAttenuationRadius(2500.f);
	Light->SetIntensity(0.f);
}

void AContactBlastMarker::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactBlastMarker, EnergyJ);
	DOREPLIFETIME(AContactBlastMarker, GroundDamageScale);
}

void AContactBlastMarker::BeginPlay()
{
	Super::BeginPlay();
	Age = 0.f;
	// Clients play the bang here; the machine that detonated it already did.
	if (GetNetMode() == NM_Client)
	{
		if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { A->PlayAt(ContactAudio::ESound::Explosion, GetActorLocation(), 1.f); }
	}
}

void AContactBlastMarker::Tick(float Dt)
{
	Super::Tick(Dt);
	Age += Dt;
		if (!bFxPlayed && EnergyJ > 0.f)   // EnergyJ is set just after spawn, so BeginPlay cannot read it
		{
			bFxPlayed = true;
			// Dig the crater on every machine (including dedicated server collision). Visual FX stay off dedicated.
			ContactExplosion::SpawnGroundBurst(GetWorld(), GetActorLocation(), EnergyJ, GroundDamageScale);
			if (GetNetMode() != NM_DedicatedServer)
			{
				const float Kg = EnergyJ / 4.184e6f;
				const float RadiusCm = FMath::Clamp(90.f * FMath::Pow(FMath::Max(Kg, 0.05f), 1.f / 3.f), 60.f, 900.f);
				if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld())) { Fx->Explosion(GetActorLocation(), RadiusCm); }
				if (UContactDamageSubsystem* Dmg = UContactDamageSubsystem::Get(GetWorld())) { Dmg->Scorch(GetActorLocation(), RadiusCm); }
				if (const APlayerController* PC = GetWorld()->GetFirstPlayerController()) { FVector L; FRotator R; PC->GetPlayerViewPoint(L, R); ContactFeedback::AddBlast(static_cast<float>(FVector::Dist(L, GetActorLocation())), Kg); if (ContactFeedback::GetDeafness() > 0.35f) { if (UContactAudioSubsystem* Au = UContactAudioSubsystem::Get(GetWorld())) { Au->PlayUI(ContactAudio::ESound::Ringing, 0.35f + 0.4f * ContactFeedback::GetDeafness()); } } }
			}
		}
	const float Peak = FMath::Clamp(EnergyJ / 4.184e6f, 0.05f, 6.f) * 400000.f;
	Light->SetIntensity(Peak * FMath::Exp(-Age / 0.12f));
}
namespace ContactExplosion
{
	float StructuralRadiusCm(float EnergyJ)
	{
		return 100.f * FMath::Sqrt(FMath::Max(0.f, EnergyJ * 0.02f / 500.f - 1.f));
	}

	void SpawnGlassShards(UWorld* World, const FVector& PaneCenter, const FRotator& PaneRot, float HalfW, float HalfH, const FVector& HitPoint, const FVector& HitDir, float SpeedCmS)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
		static UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		UMaterialInterface* GlassMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Obj_Glass.MI_Obj_Glass"));
		if (!Cube) { return; }

		FRandomStream Rand(static_cast<int32>(PaneCenter.X * 0.37f + PaneCenter.Y * 0.71f + PaneCenter.Z * 1.13f));
		const FQuat Q = PaneRot.Quaternion();
		const FVector Right = Q.GetRightVector();
		const FVector Up = Q.GetUpVector();
		const FVector Dir = HitDir.GetSafeNormal().IsNearlyZero() ? Q.GetForwardVector() : HitDir.GetSafeNormal();
		const float Drive = FMath::Clamp(SpeedCmS * 0.045f, 120.f, 520.f);
		const int32 Count = FMath::Clamp(FMath::RoundToInt((HalfW * HalfH) / 95.f), 14, 22);

		for (int32 i = 0; i < Count; ++i)
		{
			TrimDebris();
			const float U = Rand.FRandRange(-0.92f, 0.92f);
			const float Vp = Rand.FRandRange(-0.92f, 0.92f);
			const FVector Pos = PaneCenter + Right * (U * HalfW) + Up * (Vp * HalfH) + Dir * Rand.FRandRange(0.5f, 2.5f);
			const FVector FromHit = Pos - HitPoint;
			const float DistCm = static_cast<float>(FromHit.Size());
			const float Near01 = 1.f - FMath::Clamp(DistCm / FMath::Max(HalfW + HalfH, 20.f), 0.f, 1.f);
			const FVector Radial = FromHit.GetSafeNormal().IsNearlyZero() ? Right * Rand.FRandRange(-1.f, 1.f) + Up * Rand.FRandRange(-1.f, 1.f) : FromHit.GetSafeNormal();

			// Shards closest to the bullet/blast burst forward and radially; outer shards tumble and shower down.
			const FVector Vel = Dir * (Drive * (0.35f + 0.85f * Near01) * Rand.FRandRange(0.7f, 1.35f))
				+ Radial * (Rand.FRandRange(45.f, 185.f) * (0.4f + 0.6f * Near01))
				+ FVector(0.f, 0.f, Rand.FRandRange(-90.f, 70.f));
			const FVector AngDeg(Rand.FRandRange(-780.f, 780.f), Rand.FRandRange(-780.f, 780.f), Rand.FRandRange(-780.f, 780.f));

			const float SW = Rand.FRandRange(3.2f, 9.5f) * (0.75f + 0.45f * (1.f - Near01));
			const float SH = Rand.FRandRange(4.0f, 12.5f) * (0.75f + 0.45f * (1.f - Near01));
			const FRotator Rot = (Q * FRotator(Rand.FRandRange(-20.f, 20.f), Rand.FRandRange(-20.f, 20.f), Rand.FRandRange(0.f, 360.f)).Quaternion()).Rotator();

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AStaticMeshActor* Piece = World->SpawnActor<AStaticMeshActor>(Pos, Rot, Params);
			if (!Piece) { continue; }
			Piece->SetMobility(EComponentMobility::Movable);
			UStaticMeshComponent* Body = Piece->GetStaticMeshComponent();
			Body->SetStaticMesh(Cube);
			Body->SetWorldScale3D(FVector(0.012f, SW * 0.014f, SH * 0.014f));
			Body->SetVisibility(false);
			Body->SetHiddenInGame(true);
			Body->SetCollisionProfileName(TEXT("PhysicsActor"));
			Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			Body->SetSimulatePhysics(true);
			Body->SetMassOverrideInKg(NAME_None, 0.12f);
			Body->SetLinearDamping(0.25f);
			Body->SetPhysicsLinearVelocity(Vel);
			Body->SetPhysicsAngularVelocityInDegrees(AngDeg);

			// Jagged thin triangular/diamond glass shard mesh (compensate Body's non-uniform scale).
			UProceduralMeshComponent* Vis = NewObject<UProceduralMeshComponent>(Piece, TEXT("ShardVis"));
			Vis->SetupAttachment(Body);
			Vis->SetMobility(EComponentMobility::Movable);
			Vis->SetRelativeScale3D(FVector(1.f / FMath::Max(Body->GetComponentScale().X, 1e-3f), 1.f / FMath::Max(Body->GetComponentScale().Y, 1e-3f), 1.f / FMath::Max(Body->GetComponentScale().Z, 1e-3f)));
			Vis->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Vis->SetGenerateOverlapEvents(false);
			Vis->SetCastShadow(false);

			const FVector P0(0.f, -SW * Rand.FRandRange(0.3f, 0.6f), -SH * Rand.FRandRange(0.3f, 0.6f));
			const FVector P1(0.f, +SW * Rand.FRandRange(0.3f, 0.7f), -SH * Rand.FRandRange(0.05f, 0.4f));
			const FVector P2(0.f, +SW * Rand.FRandRange(-0.4f, 0.5f), +SH * Rand.FRandRange(0.4f, 0.8f));
			TArray<FVector> V = { P0, P1, P2 };
			TArray<int32> Tri = { 0, 1, 2, 0, 2, 1 };
			TArray<FVector> Nr = { FVector(1, 0, 0), FVector(1, 0, 0), FVector(1, 0, 0) };
			TArray<FVector2D> UV = { FVector2D(0, 0), FVector2D(1, 0), FVector2D(0.5f, 1) };
			if (Rand.FRand() < 0.45f)
			{
				V.Add(FVector(0.f, -SW * Rand.FRandRange(0.2f, 0.65f), +SH * Rand.FRandRange(0.1f, 0.5f)));
				Nr.Add(FVector(1, 0, 0));
				UV.Add(FVector2D(0, 1));
				Tri.Append({ 0, 2, 3, 0, 3, 2 });
			}
			TArray<FLinearColor> Col; TArray<FProcMeshTangent> Tan;
			Vis->CreateMeshSection_LinearColor(0, V, Tri, Nr, UV, Col, Tan, false);
			if (GlassMat) { Vis->SetMaterial(0, GlassMat); }
			Vis->RegisterComponent();

			Piece->SetLifeSpan(Rand.FRandRange(10.f, 18.f));
			GDebris.Add(Piece);
		}
	}

	void SpawnWoodSplinters(UWorld* World, const FVector& At, const FVector& Dir, int32 Count, float SpeedCmS, bool bIncludeMetalBits)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer || Count <= 0) { return; }
		UMaterialInterface* WoodMat = ContactMaterials::ForSurface(EContactSurface::Wood);
		if (!WoodMat) { WoodMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Wood.MI_Wood")); }
		UMaterialInterface* MetalMat = bIncludeMetalBits ? ContactMaterials::ForSurface(EContactSurface::Metal) : nullptr;
		FRandomStream Rand(static_cast<int32>(At.X * 0.53f + At.Y * 0.89f + At.Z * 1.37f) ^ Count);
		const FVector Fwd = Dir.GetSafeNormal().IsNearlyZero() ? FVector::ForwardVector : Dir.GetSafeNormal();
		FVector Right, Up;
		Fwd.FindBestAxisVectors(Right, Up);

		const int32 N = FMath::Clamp(Count, 1, 28);
		for (int32 i = 0; i < N; ++i)
		{
			const bool bMetal = bIncludeMetalBits && MetalMat && (i < 2);
			const FVector Pos = At + Right * Rand.FRandRange(-10.f, 10.f) + Up * Rand.FRandRange(-14.f, 14.f) + Fwd * Rand.FRandRange(1.f, 4.f);
			// Mostly spray through the breach (along Fwd), with a few chips kicking back toward the shooter.
			const float SideSign = (Rand.FRand() < 0.78f) ? 1.f : -0.45f;
			const FVector Cone = (Fwd * SideSign * Rand.FRandRange(0.55f, 1.25f)
				+ Right * Rand.FRandRange(-0.85f, 0.85f)
				+ Up * Rand.FRandRange(-0.65f, 0.95f)).GetSafeNormal();
			const FVector Vel = Cone * (SpeedCmS * Rand.FRandRange(0.45f, 1.35f)) + FVector(0.f, 0.f, Rand.FRandRange(20.f, 140.f));
			const FVector Ang(Rand.FRandRange(-920.f, 920.f), Rand.FRandRange(-920.f, 920.f), Rand.FRandRange(-920.f, 920.f));
			const FVector Radii = bMetal
				? FVector(Rand.FRandRange(1.2f, 2.2f), Rand.FRandRange(1.8f, 3.2f), Rand.FRandRange(0.8f, 1.5f))
				: FVector(Rand.FRandRange(0.9f, 1.9f), Rand.FRandRange(1.4f, 3.4f), Rand.FRandRange(6.5f, 20.f));
			SpawnChunk(World, Pos, FRotator(Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f)),
				Radii, bMetal ? TEXT("Metal") : TEXT("Wood"), bMetal ? MetalMat : WoodMat,
				Vel, Ang, bMetal ? 0.35f : 0.22f, Rand.FRandRange(12.f, 22.f), Rand.RandRange(1, 99999));
		}
	}

	void SpawnBreachedDoor(UWorld* World, const FTransform& LeafWorld, float LeafW, float LeafH, float LeafT, const FVector& HitPoint, const FVector& HitDir, float EnergyJ)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
		static UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube) { return; }
		TrimDebris();

		const FVector CentreWorld = LeafWorld.TransformPosition(FVector(0.f, LeafW * 0.5f, LeafH * 0.5f));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Piece = World->SpawnActor<AStaticMeshActor>(CentreWorld, LeafWorld.Rotator(), Params);
		if (!Piece) { return; }
		Piece->SetMobility(EComponentMobility::Movable);

		UStaticMeshComponent* Body = Piece->GetStaticMeshComponent();
		Body->SetStaticMesh(Cube);
		const FVector BodyScale(FMath::Max(LeafT, 3.f) * 0.01f, FMath::Max(LeafW, 40.f) * 0.01f, FMath::Max(LeafH, 100.f) * 0.01f);
		Body->SetWorldScale3D(BodyScale);
		Body->SetVisibility(false);
		Body->SetHiddenInGame(true);
		Body->SetCollisionProfileName(TEXT("PhysicsActor"));
		// Ignore pawns so players can rush straight into the breached room without snagging on the fallen slab.
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Body->SetSimulatePhysics(true);
		Body->SetEnableGravity(true);
		Body->SetMassOverrideInKg(NAME_None, 26.f);
		Body->SetLinearDamping(0.22f);
		Body->SetAngularDamping(0.40f);
		Body->SetAllPhysicsPosition(CentreWorld);
		Body->SetAllPhysicsRotation(LeafWorld.GetRotation());

		UProceduralMeshComponent* Vis = NewObject<UProceduralMeshComponent>(Piece, TEXT("BreachedDoorVis"));
		Vis->SetupAttachment(Body);
		Vis->SetMobility(EComponentMobility::Movable);
		Vis->SetRelativeScale3D(FVector(1.f / BodyScale.X, 1.f / BodyScale.Y, 1.f / BodyScale.Z));
		Vis->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Vis->SetGenerateOverlapEvents(false);
		Vis->SetCastShadow(true);

		FContactMeshKit Kit;
		FContactMeshSection& Wood = Kit.Section(TEXT("Wood"));
		Wood.MaterialName = TEXT("Wood");
		FContactMeshSection& Paint = Kit.Section(TEXT("Obj_Paint"));
		Paint.MaterialName = TEXT("Obj_Paint");
		FContactMeshSection& Metal = Kit.Section(TEXT("Metal"));
		Metal.MaterialName = TEXT("Metal");
		Wood.AddBox(FTransform::Identity, FVector(LeafT * 0.5f, LeafW * 0.5f, LeafH * 0.5f));
		Paint.AddBox(FTransform(FVector(LeafT * 0.55f, -LeafW * 0.08f, LeafH * 0.12f)), FVector(1.2f, LeafW * 0.28f, LeafH * 0.22f));
		Paint.AddBox(FTransform(FVector(LeafT * 0.55f, -LeafW * 0.08f, -LeafH * 0.18f)), FVector(1.2f, LeafW * 0.28f, LeafH * 0.22f));
		Metal.AddBox(FTransform(FVector(LeafT * 0.7f, LeafW * 0.35f, 0.f)), FVector(2.f, 2.5f, 8.f));
		Kit.Build(Vis, false);
		Vis->RegisterComponent();

		// Apply real 3D impulse at the exact shotgun/blast impact point for physical torque & tumbling.
		const FVector Fwd = HitDir.GetSafeNormal().IsNearlyZero() ? LeafWorld.GetUnitAxis(EAxis::X) : HitDir.GetSafeNormal();
		const float ImpulseMag = FMath::Clamp(EnergyJ * 2.1f, 9500.f, 28000.f);
		const FVector Impulse = Fwd * ImpulseMag + FVector(0.f, 0.f, FMath::Clamp(ImpulseMag * 0.28f, 2600.f, 7500.f));
		Body->WakeAllRigidBodies();
		Body->AddImpulseAtLocation(Impulse, HitPoint);

		Piece->SetLifeSpan(120.f);
		GDebris.Add(Piece);
	}

	void SpawnRoofCollapse(UWorld* World, const FTransform& BuildingWorld, const FVector2D& HalfSizeCm, float RoofBaseZ, float RoofThickCm, FName RoofMat, const FVector& BlastCenter, int32 Seed)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
		static UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube) { return; }
		FRandomStream Rng(Seed * 48271 + 19);
		const int32 Cols = FMath::Clamp(FMath::RoundToInt(HalfSizeCm.X / 170.f), 2, 4);
		const int32 Rows = FMath::Clamp(FMath::RoundToInt(HalfSizeCm.Y / 170.f), 2, 3);
		const float SlabX = (HalfSizeCm.X * 2.f) / Cols;
		const float SlabY = (HalfSizeCm.Y * 2.f) / Rows;
		const float SlabZ = FMath::Max(RoofThickCm, 16.f);

		for (int32 r = 0; r < Rows; ++r)
		for (int32 c = 0; c < Cols; ++c)
		{
			TrimDebris();
			const float LX = -HalfSizeCm.X + (c + 0.5f) * SlabX;
			const float LY = -HalfSizeCm.Y + (r + 0.5f) * SlabY;
			const FVector PosW = BuildingWorld.TransformPosition(FVector(LX, LY, RoofBaseZ + SlabZ * 0.5f));
			const FRotator RotW = BuildingWorld.Rotator() + FRotator(Rng.FRandRange(-8.f, 8.f), Rng.FRandRange(-6.f, 6.f), Rng.FRandRange(-8.f, 8.f));
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AStaticMeshActor* Piece = World->SpawnActor<AStaticMeshActor>(PosW, RotW, Params);
			if (!Piece) { continue; }
			Piece->SetMobility(EComponentMobility::Movable);

			const FVector Scale(SlabX * Rng.FRandRange(0.78f, 0.94f) * 0.01f, SlabY * Rng.FRandRange(0.78f, 0.94f) * 0.01f, SlabZ * 0.01f);
			UStaticMeshComponent* Body = Piece->GetStaticMeshComponent();
			Body->SetStaticMesh(Cube);
			Body->SetWorldScale3D(Scale);
			Body->SetVisibility(false);
			Body->SetHiddenInGame(true);
			Body->SetCollisionProfileName(TEXT("PhysicsActor"));
			Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			Body->SetSimulatePhysics(true);
			Body->SetEnableGravity(true);
			Body->SetMassOverrideInKg(NAME_None, FMath::Clamp(SlabX * SlabY * 0.012f, 80.f, 420.f));
			Body->SetLinearDamping(0.28f);
			Body->SetAngularDamping(0.45f);

			UProceduralMeshComponent* Vis = NewObject<UProceduralMeshComponent>(Piece, TEXT("RoofSlabVis"));
			Vis->SetupAttachment(Body);
			Vis->SetMobility(EComponentMobility::Movable);
			Vis->SetRelativeScale3D(FVector(1.f / Scale.X, 1.f / Scale.Y, 1.f / Scale.Z));
			Vis->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Vis->SetCastShadow(true);
			FContactMeshKit Kit;
			FContactMeshSection& Sec = Kit.Section(RoofMat);
			Sec.MaterialName = RoofMat;
			Sec.AddBox(FTransform::Identity, FVector(Scale.X * 50.f, Scale.Y * 50.f, Scale.Z * 50.f));
			Kit.Build(Vis, false);
			Vis->RegisterComponent();

			const FVector Away = (PosW - BlastCenter).GetSafeNormal();
			const FVector Vel = Away * Rng.FRandRange(90.f, 260.f) + FVector(0.f, 0.f, Rng.FRandRange(-140.f, 80.f));
			const FVector Ang(Rng.FRandRange(-95.f, 95.f), Rng.FRandRange(-95.f, 95.f), Rng.FRandRange(-45.f, 45.f));
			Body->SetPhysicsLinearVelocity(Vel);
			Body->SetPhysicsAngularVelocityInDegrees(Ang);
			Piece->SetLifeSpan(90.f);
			GDebris.Add(Piece);
		}
		const FVector RoofMid = BuildingWorld.TransformPosition(FVector(0.f, 0.f, RoofBaseZ));
		SpawnWoodSplinters(World, RoofMid, FVector::UpVector, 24, 520.f, true);
		if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World))
		{
			Audio->PlayAt(ContactAudio::ESound::DebrisCrash, RoofMid, 1.65f, EContactSurface::Concrete, true);
		}
	}

	void SpawnGroundBurst(UWorld* World, const FVector& Center, float EnergyJ, float GroundDamageScale)
	{
		if (!World || GroundDamageScale <= 0.02f) { return; }
		const float GroundScale = FMath::Clamp(GroundDamageScale, 0.f, 1.f);
		const float Kg = FMath::Max(EnergyJ / 4.184e6f, 0.02f);
		const float CubeRootKg = FMath::Pow(Kg, 1.f / 3.f);
		const float RadiusCm = FMath::Clamp(420.f * CubeRootKg, 280.f, 1600.f) * FMath::Lerp(0.40f, 1.f, GroundScale);
		const float DepthCm = FMath::Clamp(160.f + 130.f * CubeRootKg, 140.f, 420.f) * GroundScale;

		FHitResult Ground;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactCrater), false);
		FVector HitAt = Center;
		FVector HitN = FVector::UpVector;
		EContactSurface Surf = EContactSurface::Soil;
		int32 TerrainSeed = 0;
		AContactTerrainStreamer* TerrainActor = nullptr;
		for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It) { TerrainActor = *It; break; }
		bool bHitBuilding = false;
		if (World->LineTraceSingleByChannel(Ground, Center + FVector(0, 0, 400), Center - FVector(0, 0, 4000), ECC_Visibility, Q))
		{
			HitAt = Ground.ImpactPoint;
			HitN = Ground.ImpactNormal.GetSafeNormal();
			AActor* GA = Ground.GetActor();
			bHitBuilding = GA && (GA->IsA<AContactProcBuilding>() || GA->IsA<AContactDestructible>() || (GA->GetOwner() && GA->GetOwner()->IsA<AContactProcBuilding>()));
		}
		else if (TerrainActor)
		{
			HitAt = FVector(Center.X, Center.Y, ContactTerrain::HeightAt(TerrainActor->Seed, Center.X, Center.Y));
		}
		if (bHitBuilding) { return; }
		if (TerrainActor)
		{
			TerrainSeed = TerrainActor->Seed;
			Surf = ContactTerrain::LayersAt(TerrainSeed, HitAt.X, HitAt.Y, HitN, HitAt.Z).Dominant;
		}

		// Only dig terrain when the blast actually hits the ground. A wall/roof hit must not spawn a dirt bowl
		// (that mesh sat on the building and blocked the view).
		const bool bGroundHit = HitN.Z > 0.55f;
		if (bGroundHit)
		{
			ContactTerrain::AddCrater(HitAt.X, HitAt.Y, RadiusCm, DepthCm);
			for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It)
			{
				It->RebuildNear(HitAt, RadiusCm * 1.35f);
			}
		}

		if (World->GetNetMode() == NM_DedicatedServer) { return; }

		if (bGroundHit)
		{
			if (UContactVegetationSubsystem* Veg = UContactVegetationSubsystem::Get(World))
			{
				Veg->BlastClear(HitAt, RadiusCm * 1.15f);
			}
		}
		else
		{
			return; // building/wall: crater mesh and dirt chunks stay off — explosion FX come from the blast marker
		}

		// Flying chunks from the excavated soil (ground hits only).
		const int32 ChunkCount = FMath::Clamp(FMath::RoundToInt(14.f + CubeRootKg * 36.f + Kg * 10.f), 14, 80);
		const float MeanHalfCm = FMath::Clamp(9.f + CubeRootKg * 11.f, 9.f, 32.f);
		FRandomStream Rand(static_cast<int32>(Center.X * 0.13f + Center.Y * 0.07f + EnergyJ * 1e-4f));
		UMaterialInterface* SoilMat = ContactMaterials::ForSurface(Surf == EContactSurface::Grass ? EContactSurface::Soil : Surf);
		if (!SoilMat) { SoilMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Soil.MI_Soil")); }
		UMaterialInterface* RockMat = ContactMaterials::ForSurface(EContactSurface::Stone);
		const float ThrowScale = FMath::Clamp(0.55f + CubeRootKg * 0.85f, 0.6f, 2.8f);
		for (int32 i = 0; i < ChunkCount; ++i)
		{
			const float Scale = Rand.FRandRange(0.5f, 1.45f);
			const FVector R(
				MeanHalfCm * Scale * Rand.FRandRange(0.7f, 1.35f),
				MeanHalfCm * Scale * Rand.FRandRange(0.65f, 1.3f),
				MeanHalfCm * Scale * Rand.FRandRange(0.45f, 1.05f));
			const float Ang = Rand.FRandRange(0.f, 2.f * PI);
			const float Dist = Rand.FRandRange(RadiusCm * 0.05f, RadiusCm * 0.62f);
			const FVector P = HitAt + HitN * Rand.FRandRange(6.f, 36.f) + FVector(FMath::Cos(Ang) * Dist, FMath::Sin(Ang) * Dist, 0.f);
			const FVector Out = ((P - HitAt).GetSafeNormal() + HitN * Rand.FRandRange(0.55f, 1.4f)).GetSafeNormal();
			const FVector Vel = Out * Rand.FRandRange(220.f, 820.f) * ThrowScale;
			const FVector AngV(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f));
			const float Mass = FMath::Clamp(R.X * R.Y * R.Z * 1.6e-3f, 0.35f, 28.f);
			const bool bStone = Surf == EContactSurface::Stone || Surf == EContactSurface::Concrete || ((i % 7) == 0 && RockMat);
			FName MatName = TEXT("Soil");
			UMaterialInterface* Mat = SoilMat;
			if (bStone) { MatName = TEXT("Rock"); Mat = RockMat ? RockMat : SoilMat; }
			SpawnChunk(World, P, FRotator(Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f)),
				R, MatName, Mat, Vel, AngV * Rand.FRandRange(200.f, 720.f), Mass, Rand.FRandRange(9.f, 20.f), Rand.RandRange(1, 99999));
		}
	}

	FResult Detonate(UWorld* World, const FVector& Center, float EnergyJ, AActor* Instigator, float GroundDamageScale)
	{
		FResult R;
		if (!World || World->GetNetMode() == NM_Client) { return R; }
		const float Kg = EnergyJ / 4.184e6f;
		const float LethalCm = 300.f * FMath::Pow(FMath::Max(Kg, 1e-4f), 1.f / 3.f);

		// People first, while any wall between them and the charge is still standing.
		for (TActorIterator<AContactCharacter> It(World); It; ++It)
		{
			AContactCharacter* C = *It;
			UContactMedicalComponent* Med = C->FindComponentByClass<UContactMedicalComponent>();
			if (!Med) { continue; }
			const FVector At = C->GetActorLocation();
			const float D = static_cast<float>(FVector::Dist(At, Center));
			if (D > LethalCm * 5.f) { continue; }
			float Severity = FMath::Clamp(FMath::Pow(LethalCm / FMath::Max(D, 20.f), 1.5f), 0.f, 1.f);
			FHitResult Hit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactBlastLOS), false, C);
			if (World->LineTraceSingleByChannel(Hit, Center, At, ECC_Visibility, Q) && Hit.GetActor() != C) { Severity *= 0.25f; }
			if (Severity < 0.05f) { continue; }
			FContactMedicalModel& M = Med->GetModel();
			M.AddWound(EContactBodyRegion::Torso, EContactWoundKind::Blast, Severity);
			if (Severity > 0.25f) { M.AddWound(EContactBodyRegion::LegL, EContactWoundKind::Blast, Severity * 0.8f); }
			if (Severity > 0.5f) { M.AddWound(EContactBodyRegion::ArmR, EContactWoundKind::Blast, Severity * 0.7f); }
			++R.PeopleWounded;
		}

		const float Radius = StructuralRadiusCm(EnergyJ);
		for (TActorIterator<AContactDestructible> It(World); It; ++It)
		{
			const int32 N = It->ApplyBlast(Center, Radius, EnergyJ);
			if (N > 0) { R.CellsDestroyed += N; ++R.StructuresHit; }
		}
		// Blow out nearby house windows and rip hinged doors off their frames with the shockwave.
		const float GlassRadius = FMath::Max(Radius * 1.45f, 350.f);
		for (TActorIterator<AContactProcBuilding> It(World); It; ++It)
		{
			It->ShatterNear(Center, GlassRadius);
		}
		for (TActorIterator<AContactInteractiveDoor> It(World); It; ++It)
		{
			It->ApplyBlast(Center, GlassRadius, EnergyJ);
		}

		// Helicopters (and anything else that takes airframe damage): a close blast wrecks them.
		for (TActorIterator<AContactVehicle> It(World); It; ++It)
		{
			AContactVehicle* V = *It;
			if (!V || V == Instigator) { continue; }
			if (V->GetKind() == ContactVehicles::EKind::Wheeled || V->GetKind() == ContactVehicles::EKind::Tracked) { V->TakeBlast(Center, EnergyJ); continue; }
			const float D = static_cast<float>(FVector::Dist(V->GetActorLocation(), Center));
			if (D > LethalCm * 4.f) { continue; }
			const float Loss = FMath::Clamp(FMath::Pow(LethalCm / FMath::Max(D, 80.f), 1.25f), 0.f, 1.f);
			if (Loss < 0.08f) { continue; }
			if (V->GetKind() == ContactVehicles::EKind::Helicopter) { V->DamageHelicopter(Loss, Loss * 0.55f); }
		}

		for (TActorIterator<AContactRangeTarget> It(World); It; ++It) { It->TakeBlast(Center, LethalCm, Instigator); }

		FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AContactBlastMarker* Marker = World->SpawnActor<AContactBlastMarker>(Center, FRotator::ZeroRotator, P))
		{
			Marker->GroundDamageScale = FMath::Clamp(GroundDamageScale, 0.f, 1.f);
			Marker->EnergyJ = EnergyJ;
		}
		if (World->GetNetMode() != NM_DedicatedServer)
		{
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(World)) { A->PlayAt(ContactAudio::ESound::Explosion, Center, 1.f); }
		}
		return R;
	}
}
