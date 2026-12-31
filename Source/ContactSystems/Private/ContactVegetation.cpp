// CONTACT - ContactSystems: procedural vegetation

#include "ContactVegetation.h"
#include "ContactMapScenery.h"
#include "ContactTerrain.h"
#include "ContactProcTex.h"
#include "ProceduralMeshComponent.h"
#include "ContactModels.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/NaniteResources.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

static TAutoConsoleVariable<int32> CVarContactVegetation(
	TEXT("contact.vegetation"), 1,
	TEXT("1 = scatter procedural trees, bushes and rocks around the play area (0 = bare ground)."),
	ECVF_Default);

namespace
{
	float HashF(int32 X, int32 Y, int32 Z, int32 Seed)
	{
		uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Z) * 2246822519u + static_cast<uint32>(Seed) * 3266489917u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return (H & 0xFFFFFF) / 16777216.f;
	}

	float ValueNoise3(const FVector& P, int32 Seed)
	{
		const int32 X = FMath::FloorToInt(P.X), Y = FMath::FloorToInt(P.Y), Z = FMath::FloorToInt(P.Z);
		const float FX = P.X - X, FY = P.Y - Y, FZ = P.Z - Z;
		auto S = [](float T) { return T * T * (3.f - 2.f * T); };
		const float U = S(FX), V = S(FY), W = S(FZ);
		auto C = [&](int32 A, int32 B, int32 D) { return HashF(X + A, Y + B, Z + D, Seed); };
		const float X00 = FMath::Lerp(C(0, 0, 0), C(1, 0, 0), U), X10 = FMath::Lerp(C(0, 1, 0), C(1, 1, 0), U);
		const float X01 = FMath::Lerp(C(0, 0, 1), C(1, 0, 1), U), X11 = FMath::Lerp(C(0, 1, 1), C(1, 1, 1), U);
		return FMath::Lerp(FMath::Lerp(X00, X10, V), FMath::Lerp(X01, X11, V), W);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------------------------------------------------

void FContactMeshSection::AddBlob(const FTransform& T, const FVector& Radii, int32 Rings, int32 Segs, float Noise, int32 Seed, float FlatBottom)
{
	const int32 Base = Vertices.Num();
	const FVector Off(Seed * 0.37f, Seed * 0.71f, Seed * 0.13f);
	for (int32 r = 0; r <= Rings; ++r)
	{
		const float Lat = PI * (static_cast<float>(r) / Rings - 0.5f);
		for (int32 s = 0; s <= Segs; ++s)
		{
			const float Lon = 2.f * PI * static_cast<float>(s % Segs) / Segs;
			const FVector D(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
			const float N = (ValueNoise3(D * 1.8f + Off, Seed) - 0.5f) * 2.f * 0.7f + (ValueNoise3(D * 4.6f + Off, Seed + 5) - 0.5f) * 2.f * 0.3f;
			const float Mod = 1.f + Noise * N;
			FVector P = FVector(D.X * Radii.X, D.Y * Radii.Y, D.Z * Radii.Z) * Mod;
			if (FlatBottom > 0.f && P.Z < -Radii.Z * (1.f - FlatBottom)) { P.Z = -Radii.Z * (1.f - FlatBottom); }
			Vertices.Add(T.TransformPosition(P));
			Normals.Add(T.TransformVectorNoScale(FVector(D.X / Radii.X, D.Y / Radii.Y, D.Z / Radii.Z).GetSafeNormal()));
			UV.Add(FVector2D(static_cast<double>(s) / Segs * 2.0, static_cast<double>(r) / Rings * 2.0));
			Colors.Add(FLinearColor::White);
		}
	}
	const int32 Row = Segs + 1;
	for (int32 r = 0; r < Rings; ++r)
	{
		for (int32 s = 0; s < Segs; ++s)
		{
			const int32 A = Base + r * Row + s, B = A + 1, C = A + Row, D = C + 1;
			Triangles.Append({ A, C, B, B, C, D });   // this engine's procedural meshes face the way the numeric winding points inward
		}
	}
}

namespace
{
	FTransform Along(const FTransform& Parent, const FVector& Origin, const FRotator& Rot)
	{
		return FTransform(Rot, Origin) * Parent;
	}
	// A local frame whose X axis points up (cylinders are extruded along X).
	FRotator UpAxis() { return FRotator(90.f, 0.f, 0.f); }
}

namespace ContactVegetation
{
	float CellDensity(int32 Seed, int32 CX, int32 CY)
	{
		const double N = ContactProcTex::WorldFbm((CX + 0.5) / 3.0, (CY + 0.5) / 3.0, 3, Seed + 99) * 0.5 + 0.5;
		return static_cast<float>(FMath::Clamp((N - 0.28) * 2.6, 0.0, 1.6));
	}

	void AppendInstance(FContactMeshKit& Kit, EKind Kind, const FTransform& At, int32 Seed)
	{
		FRandomStream R(Seed);
		FContactMeshSection& Bark = Kit.Section(TEXT("Obj_Bark"));
		FContactMeshSection& Leaf = Kit.Section(TEXT("Obj_Foliage"));
		FContactMeshSection& Pine = Kit.Section(TEXT("Obj_Conifer"));
		FContactMeshSection& Stone = Kit.Section(TEXT("Obj_Rock"));
		Leaf.bCollide = false;
		Pine.bCollide = false;
		switch (Kind)
		{
		case EKind::Deciduous:
		{
			const float H = R.FRandRange(650.f, 1100.f);
			const float R0 = H * R.FRandRange(0.024f, 0.032f);
			const float Lean = R.FRandRange(-4.f, 4.f);
			const float Yaw = R.FRandRange(0.f, 360.f);
			const FTransform Tree = FTransform(FRotator(Lean, Yaw, 0.f)) * At;
			Bark.AddCylinder(Along(Tree, FVector::ZeroVector, UpAxis()), -12.0, H * 0.62f, R0 * 1.6f, R0 * 0.45f, 9, true);   // flared base
			// Primary branches, each ending in a leaf clump.
			const int32 Branches = R.RandRange(5, 7);
			for (int32 i = 0; i < Branches; ++i)
			{
				const float Up = H * R.FRandRange(0.38f, 0.66f);
				const float A = 360.f * i / Branches + R.FRandRange(-25.f, 25.f);
				const float Pitch = R.FRandRange(38.f, 62.f);   // from horizontal
				const float L = H * R.FRandRange(0.26f, 0.40f);
				const FTransform Br = Along(Tree, FVector(0, 0, Up), FRotator(Pitch, A, 0.f));
				Bark.AddCylinder(Br, 0.0, L, R0 * 0.38f, R0 * 0.12f, 6, false);
				const FVector Tip = Br.TransformPosition(FVector(L, 0, 0));
				const float Rad = H * R.FRandRange(0.17f, 0.25f);
				Leaf.AddBlob(FTransform(FRotator(0.f, R.FRandRange(0.f, 360.f), 0.f), Tip), FVector(Rad, Rad, Rad * 0.78f), 9, 14, 0.42f, R.RandRange(1, 9999));
			}
			const float TopR = H * R.FRandRange(0.24f, 0.30f);
			Leaf.AddBlob(FTransform(FRotator(0.f, R.FRandRange(0.f, 360.f), 0.f), Tree.TransformPosition(FVector(0, 0, H * 0.82f))), FVector(TopR, TopR, TopR * 0.85f), 10, 16, 0.40f, R.RandRange(1, 9999));
			break;
		}
		case EKind::Conifer:
		{
			const float H = R.FRandRange(900.f, 1500.f);
			const float R0 = H * 0.022f;
			const FTransform Tree = FTransform(FRotator(R.FRandRange(-2.f, 2.f), R.FRandRange(0.f, 360.f), 0.f)) * At;
			Bark.AddCylinder(Along(Tree, FVector::ZeroVector, UpAxis()), -12.0, H * 0.9f, R0 * 1.5f, R0 * 0.3f, 8, true);
			const int32 Layers = 10;
			for (int32 i = 0; i < Layers; ++i)
			{
				const float T = static_cast<float>(i) / (Layers - 1);
				const float Z = H * (0.16f + 0.74f * T);
				const float Rad = H * (0.20f * (1.f - T * 0.82f)) * R.FRandRange(0.9f, 1.1f);
				const float Depth = H * 0.20f * (1.f - T * 0.35f);
				// A drooping skirt: a cone whose tip points up, tilted a little for an irregular silhouette.
				Pine.AddCylinder(Along(Tree, FVector(0, 0, Z), FRotator(90.f + R.FRandRange(-4.f, 4.f), R.FRandRange(0.f, 360.f), 0.f)), -Depth * 0.35, Depth * 0.65, Rad, 0.0, 12, true);
			}
			break;
		}
		case EKind::Bush:
		{
			const int32 Lumps = R.RandRange(3, 5);
			const float S = R.FRandRange(0.7f, 1.4f);
			for (int32 i = 0; i < Lumps; ++i)
			{
				const float Rad = R.FRandRange(45.f, 85.f) * S;
				const FVector P(R.FRandRange(-60.f, 60.f) * S, R.FRandRange(-60.f, 60.f) * S, Rad * 0.55f);
				Leaf.AddBlob(FTransform(FRotator(0.f, R.FRandRange(0.f, 360.f), 0.f), At.TransformPosition(P)), FVector(Rad, Rad, Rad * 0.72f), 7, 11, 0.42f, R.RandRange(1, 9999), 0.3f);
			}
			break;
		}
		case EKind::Rock:
		{
			const float Rad = R.FRandRange(30.f, 140.f);
			const FTransform Place = FTransform(FRotator(R.FRandRange(-12.f, 12.f), R.FRandRange(0.f, 360.f), R.FRandRange(-12.f, 12.f)), FVector(0, 0, Rad * 0.25f)) * At;
			Stone.AddBlob(Place, FVector(Rad * R.FRandRange(0.9f, 1.3f), Rad * R.FRandRange(0.7f, 1.0f), Rad * R.FRandRange(0.45f, 0.7f)), 6, 10, 0.34f, R.RandRange(1, 9999), 0.25f);
			break;
		}
		case EKind::Grass:
			// No 3D grass props — ground cover is the terrain texture only.
			break;
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Imported (CC0) species
// ---------------------------------------------------------------------------------------------------------------------

namespace
{
	struct FSpecies
	{
		FString Slug;
		TArray<UStaticMesh*> Meshes;
		TArray<bool> Solid;
		int64 SourceTris = 0;
		float HeightCm = 0.f;   // native height, for normalising to a target size
		bool bLoaded = false;
	};

	const FSpecies& GetSpecies(const FString& Slug)
	{
		static TMap<FString, FSpecies> Cache;
		if (FSpecies* Hit = Cache.Find(Slug)) { return *Hit; }
		FSpecies S;
		S.Slug = Slug;
		const FContactModelDef& Def = ContactAssets::GetDef(Slug);
		if (Def.IsValid())
		{
			bool bAll = true;
			for (const FContactModelNode& N : Def.Nodes)
			{
				if (N.Mesh.IsNone()) { continue; }
				UStaticMesh* M = ContactAssets::LoadMesh(Slug, N.Mesh, Def.MeshCount);
				if (!M) { bAll = false; continue; }
				M->AddToRoot();   // shared by every cell for the life of the process
				S.Meshes.Add(M);
				S.Solid.Add(N.Mesh == TEXT("trunk"));   // trunks block (boulders are made solid by their kind); foliage never does
				const FStaticMeshRenderData* RD = M->GetRenderData();
				if (RD && RD->HasValidNaniteData()) { S.SourceTris += RD->NaniteResourcesPtr->NumInputTriangles; }
				else if (RD && RD->LODResources.Num() > 0) { S.SourceTris += RD->LODResources[0].GetNumTriangles(); }
			}
			S.HeightCm = static_cast<float>(Def.Bounds().GetSize().Z);
			S.bLoaded = bAll && S.Meshes.Num() > 0;
		}
		return Cache.Add(Slug, MoveTemp(S));
	}

	struct FSpeciesList { TArray<FString> Slugs; float MinH; float MaxH; bool bNativeScale; };

	const FSpeciesList& SpeciesFor(ContactVegetation::EKind Kind)
	{
		static const FSpeciesList Deciduous{ { TEXT("silver-birch"), TEXT("european-beech"), TEXT("aspen"), TEXT("european-beech") }, 700.f, 1250.f, false };
		static const FSpeciesList Conifer{ { TEXT("scots-pine"), TEXT("norway-spruce"), TEXT("norway-spruce"), TEXT("young-spruce"), TEXT("dead-spruce") }, 900.f, 1700.f, false };
		static const FSpeciesList Bush{ { TEXT("hazel-shrub"), TEXT("juniper-shrub"), TEXT("bracken-fern") }, 80.f, 200.f, false };
		static const FSpeciesList Rock{ { TEXT("granite-boulder"), TEXT("limestone-boulder-medium"), TEXT("half-buried-boulder") }, 0.8f, 1.5f, true };
		// Bracken is about 2 m across at its native size; stretched as grass it became fronds several metres wide.
		static const FSpeciesList Grass{ { TEXT("grass-clump"), TEXT("grass-clump"), TEXT("grass-clump"), TEXT("grass-clump"), TEXT("grass-clump") }, 0.72f, 1.38f, true };
		switch (Kind)
		{
		case ContactVegetation::EKind::Deciduous: return Deciduous;
		case ContactVegetation::EKind::Conifer: return Conifer;
		case ContactVegetation::EKind::Bush: return Bush;
		case ContactVegetation::EKind::Grass: return Grass;
		default: return Rock;
		}
	}

	struct FBucket
	{
		TArray<FTransform> Transforms;
		bool bSolid = false;
		bool bSmall = false;
		bool bGrass = false;
		bool bInteractive = false;
		EContactFoliageKind FoliageKind = EContactFoliageKind::Grass;
	};
}

void FContactFoliageLayer::RebuildGrid()
{
	for (int32 b = 0; b < GridDim * GridDim; ++b) { Grid[b].Reset(); }
	// LocalPos is relative to cell center (Origin), spanning [-5000, +5000] cm.
	constexpr float HalfCell = 5000.f;
	constexpr float InvBucket = GridDim / 10000.f;
	for (int32 i = 0; i < Instances.Num(); ++i)
	{
		const FVector& P = Instances[i].LocalPos;
		const int32 GX = FMath::Clamp(FMath::FloorToInt((P.X + HalfCell) * InvBucket), 0, GridDim - 1);
		const int32 GY = FMath::Clamp(FMath::FloorToInt((P.Y + HalfCell) * InvBucket), 0, GridDim - 1);
		Grid[GY * GridDim + GX].Add(i);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Actors
// ---------------------------------------------------------------------------------------------------------------------

AContactVegetationCell::AContactVegetationCell()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Static);
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->SetCastShadow(true);
}

namespace
{
	struct FVegetationInteractor
	{
		FVector Pos;
		FVector Vel;
		float SpeedCmS;
		float RadiusBoost;
	};

	const TArray<FVegetationInteractor>& GatherInteractors(UWorld* World, FVector& OutCamPos, bool& bOutHasCam)
	{
		static uint64 CachedFrame = MAX_uint64;
		static TWeakObjectPtr<UWorld> CachedWorld;
		static TArray<FVegetationInteractor> List;
		static FVector CachedCam = FVector::ZeroVector;
		static bool bCachedCam = false;
		if (CachedFrame == GFrameCounter && CachedWorld.Get() == World)
		{
			OutCamPos = CachedCam;
			bOutHasCam = bCachedCam;
			return List;
		}
		CachedFrame = GFrameCounter;
		CachedWorld = World;
		List.Reset();
		bCachedCam = false;
		if (World)
		{
			if (const APlayerController* PC = World->GetFirstPlayerController())
			{
				FRotator Unused;
				PC->GetPlayerViewPoint(CachedCam, Unused);
				bCachedCam = true;
			}
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				const APawn* Pawn = *It;
				if (!IsValid(Pawn) || Pawn->IsHidden()) { continue; }
				const FVector Vel = Pawn->GetVelocity();
				const float Speed = Vel.Size2D();
				// Wider wake when sprinting or driving a larger pawn.
				const float SimpleR = FMath::Clamp(Pawn->GetSimpleCollisionRadius(), 30.f, 220.f);
				List.Add({ Pawn->GetActorLocation(), Vel, Speed, SimpleR + FMath::Clamp(Speed * 0.08f, 0.f, 45.f) });
			}
		}
		OutCamPos = CachedCam;
		bOutHasCam = bCachedCam;
		return List;
	}

	FQuat ComposeBendRotation(const FRotator& BaseRot, float BendXDeg, float BendYDeg)
	{
		// Tilt the plant away from the character in world XY without spinning its yaw.
		const float MagSq = BendXDeg * BendXDeg + BendYDeg * BendYDeg;
		const FQuat BaseQ = BaseRot.Quaternion();
		if (MagSq < 0.0004f) { return BaseQ; }
		const float MagDeg = FMath::Sqrt(MagSq);
		// Rotating +Z toward (BendX, BendY, 0) uses axis = cross(+Z, dir) = (-BendY, BendX, 0) / Mag.
		const FVector Axis(-BendYDeg / MagDeg, BendXDeg / MagDeg, 0.f);
		return FQuat(Axis, FMath::DegreesToRadians(MagDeg)) * BaseQ;
	}
}

void AContactVegetationCell::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (FoliageLayers.Num() == 0) { return; }
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }

	const float Dt = FMath::Clamp(DeltaSeconds, 0.001f, 0.05f);
	WindPhase += Dt;
	const FVector CellOrigin = GetActorLocation();

	FVector CamPos = FVector::ZeroVector;
	bool bHasCam = false;
	const TArray<FVegetationInteractor>& Interactors = GatherInteractors(World, CamPos, bHasCam);

	// Skip wind on distant cells; still update any cell that has active spring-back instances or a nearby pawn.
	const bool bNearCam = !bHasCam || FVector::DistSquared2D(CellOrigin, CamPos) < (7500.f * 7500.f);
	const float Gust = FMath::Sin(WindPhase * 1.7f) * 3.8f + FMath::Sin(WindPhase * 0.55f + 1.3f) * 1.9f;
	constexpr float HalfCell = 5000.f;
	constexpr float InvBucket = FContactFoliageLayer::GridDim / 10000.f;

	for (FContactFoliageLayer& Layer : FoliageLayers)
	{
		UHierarchicalInstancedStaticMeshComponent* H = Layer.Hism;
		const int32 N = Layer.Instances.Num();
		if (!H || N == 0 || H->GetInstanceCount() != N) { continue; }

		float BaseRadius = 110.f;
		float MaxBend = 68.f;
		float Stiffness = 26.f;
		float Damping = 5.4f;
		float FlattenZ = 0.42f;
		float MaxZDiff = 220.f;
		switch (Layer.Kind)
		{
		case EContactFoliageKind::Grass:
			BaseRadius = 105.f; MaxBend = 70.f; Stiffness = 22.f; Damping = 5.2f; FlattenZ = 0.45f; MaxZDiff = 200.f;
			break;
		case EContactFoliageKind::Bush:
			BaseRadius = 135.f; MaxBend = 46.f; Stiffness = 18.f; Damping = 4.2f; FlattenZ = 0.14f; MaxZDiff = 260.f;
			break;
		case EContactFoliageKind::TreeFoliage:
			BaseRadius = 155.f; MaxBend = 11.f; Stiffness = 14.f; Damping = 3.2f; FlattenZ = 0.02f; MaxZDiff = 340.f;
			break;
		}

		// 1. Push instances near any pawn using the spatial grid.
		for (const FVegetationInteractor& Actor : Interactors)
		{
			const FVector Rel = Actor.Pos - CellOrigin;
			const float Radius = BaseRadius + Actor.RadiusBoost;
			if (FMath::Abs(Rel.X) > HalfCell + Radius || FMath::Abs(Rel.Y) > HalfCell + Radius) { continue; }
			const int32 MinX = FMath::Clamp(FMath::FloorToInt((Rel.X - Radius + HalfCell) * InvBucket), 0, FContactFoliageLayer::GridDim - 1);
			const int32 MaxX = FMath::Clamp(FMath::FloorToInt((Rel.X + Radius + HalfCell) * InvBucket), 0, FContactFoliageLayer::GridDim - 1);
			const int32 MinY = FMath::Clamp(FMath::FloorToInt((Rel.Y - Radius + HalfCell) * InvBucket), 0, FContactFoliageLayer::GridDim - 1);
			const int32 MaxY = FMath::Clamp(FMath::FloorToInt((Rel.Y + Radius + HalfCell) * InvBucket), 0, FContactFoliageLayer::GridDim - 1);
			const float R2 = Radius * Radius;
			const float SpeedScale = 1.f + FMath::Clamp(Actor.SpeedCmS / 420.f, 0.f, 0.85f);

			for (int32 GY = MinY; GY <= MaxY; ++GY)
			{
				for (int32 GX = MinX; GX <= MaxX; ++GX)
				{
					const TArray<int32>& Bucket = Layer.Grid[GY * FContactFoliageLayer::GridDim + GX];
					for (int32 Idx : Bucket)
					{
						FContactFoliageInstance& Inst = Layer.Instances[Idx];
						if (FMath::Abs(Rel.Z - Inst.LocalPos.Z) > MaxZDiff) { continue; }
						const float DX = Inst.LocalPos.X - Rel.X;
						const float DY = Inst.LocalPos.Y - Rel.Y;
						const float D2 = DX * DX + DY * DY;
						if (D2 >= R2) { continue; }

						const float Dist = FMath::Sqrt(D2);
						const float Falloff = 1.f - (Dist / Radius);
						const float Smooth = Falloff * Falloff * (3.f - 2.f * Falloff);
						float DirX = 1.f, DirY = 0.f;
						if (Dist > 1.f) { DirX = DX / Dist; DirY = DY / Dist; }
						else if (Actor.SpeedCmS > 10.f)
						{
							// Directly underfoot: push forward/sideways along travel direction.
							DirX = static_cast<float>(Actor.Vel.X / Actor.SpeedCmS);
							DirY = static_cast<float>(Actor.Vel.Y / Actor.SpeedCmS);
						}
						const float TargetMag = FMath::Min(MaxBend, MaxBend * Smooth * SpeedScale);
						const float TargetX = DirX * TargetMag;
						const float TargetY = DirY * TargetMag;
						// Blend strongly toward target push so plants part immediately without snapping.
						const float PushRate = 1.f - FMath::Exp(-18.f * Dt);
						if (Layer.Kind == EContactFoliageKind::TreeFoliage)
						{
							// Trees shake when bumped/walked past rather than flattening.
							if (Actor.SpeedCmS > 35.f)
							{
								const float Shake = 0.5f + 0.5f * FMath::Sin(WindPhase * 11.f + Idx * 2.1f);
								Inst.VelX += DirX * TargetMag * 12.f * Shake * Dt;
								Inst.VelY += DirY * TargetMag * 12.f * Shake * Dt;
							}
						}
						else
						{
							Inst.BendX = FMath::Lerp(Inst.BendX, TargetX, PushRate);
							Inst.BendY = FMath::Lerp(Inst.BendY, TargetY, PushRate);
							Inst.VelX *= FMath::Exp(-6.f * Dt);
							Inst.VelY *= FMath::Exp(-6.f * Dt);
						}
						if (!Inst.bActive)
						{
							Inst.bActive = 1;
							Layer.ActiveIndices.Add(Idx);
						}
					}
				}
			}
		}

		bool bDirty = false;

		// 2. Integrate damped spring-back for all active bent/swaying instances.
		for (int32 a = Layer.ActiveIndices.Num() - 1; a >= 0; --a)
		{
			const int32 Idx = Layer.ActiveIndices[a];
			FContactFoliageInstance& Inst = Layer.Instances[Idx];
			const float AccX = -Stiffness * Inst.BendX - Damping * Inst.VelX;
			const float AccY = -Stiffness * Inst.BendY - Damping * Inst.VelY;
			Inst.VelX += AccX * Dt;
			Inst.VelY += AccY * Dt;
			Inst.BendX = FMath::Clamp(Inst.BendX + Inst.VelX * Dt, -MaxBend, MaxBend);
			Inst.BendY = FMath::Clamp(Inst.BendY + Inst.VelY * Dt, -MaxBend, MaxBend);

			const float BendSq = Inst.BendX * Inst.BendX + Inst.BendY * Inst.BendY;
			const float VelSq = Inst.VelX * Inst.VelX + Inst.VelY * Inst.VelY;
			if (BendSq < 0.04f && VelSq < 0.25f)
			{
				Inst.BendX = Inst.BendY = Inst.VelX = Inst.VelY = 0.f;
				Inst.bActive = 0;
				Layer.ActiveIndices.RemoveAtSwap(a);
				const FTransform RestT(Inst.BaseRot.Quaternion(), Inst.LocalPos, Inst.BaseScale);
				H->UpdateInstanceTransform(Idx, RestT, false, false, true);
				bDirty = true;
				continue;
			}

			const float Bend01 = FMath::Clamp(FMath::Sqrt(BendSq) / MaxBend, 0.f, 1.f);
			FVector Sc = Inst.BaseScale;
			Sc.Z *= FMath::Lerp(1.f, 1.f - FlattenZ, Bend01);
			const FQuat Q = ComposeBendRotation(Inst.BaseRot, Inst.BendX, Inst.BendY);
			H->UpdateInstanceTransform(Idx, FTransform(Q, Inst.LocalPos, Sc), false, false, true);
			bDirty = true;
		}

		// 3. Gentle wind sway on a rotating subset of nearby grass instances (never overwrites active bent ones).
		if (bNearCam && Layer.Kind == EContactFoliageKind::Grass)
		{
			const int32 Step = FMath::Max(1, N / 90);
			const int32 Start = FMath::FloorToInt(WindPhase * 19.f) % Step;
			for (int32 i = Start; i < N; i += Step)
			{
				const FContactFoliageInstance& Inst = Layer.Instances[i];
				if (Inst.bActive) { continue; }
				const float WX = Gust + FMath::Sin(WindPhase * 2.1f + i * 0.37f) * 2.6f;
				const float WY = FMath::Sin(WindPhase * 1.3f + i * 0.19f) * 1.8f;
				H->UpdateInstanceTransform(i, FTransform(ComposeBendRotation(Inst.BaseRot, WX, WY), Inst.LocalPos, Inst.BaseScale), false, false, true);
				bDirty = true;
			}
		}

		if (bDirty) { H->MarkRenderStateDirty(); }
	}
}

void AContactVegetationCell::BlastClearAt(const FVector& Center, float RadiusCm)
{
	const FVector LocalCenter = Center - GetActorLocation();
	const float GrassR2 = RadiusCm * RadiusCm;
	const float BushR2 = GrassR2 * 0.85f;
	for (FContactFoliageLayer& Layer : FoliageLayers)
	{
		if (Layer.Kind == EContactFoliageKind::TreeFoliage || !Layer.Hism) { continue; }
		const float R2 = (Layer.Kind == EContactFoliageKind::Grass) ? GrassR2 : BushR2;
		TArray<int32> Kill;
		for (int32 i = 0; i < Layer.Instances.Num(); ++i)
		{
			if (FVector::DistSquared(Layer.Instances[i].LocalPos, LocalCenter) <= R2) { Kill.Add(i); }
		}
		if (Kill.Num() == 0) { continue; }
		for (int32 k = Kill.Num() - 1; k >= 0; --k)
		{
			const int32 Idx = Kill[k];
			if (Layer.Hism->RemoveInstance(Idx))
			{
				Layer.Instances.RemoveAtSwap(Idx);
			}
		}
		// Reset active indices and rebuild spatial buckets to match the swapped HISM slots.
		Layer.ActiveIndices.Reset();
		for (int32 i = 0; i < Layer.Instances.Num(); ++i)
		{
			if (Layer.Instances[i].bActive) { Layer.ActiveIndices.Add(i); }
		}
		Layer.RebuildGrid();
	}
}

UContactVegetationSubsystem* UContactVegetationSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactVegetationSubsystem>() : nullptr;
}

bool UContactVegetationSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void UContactVegetationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (CVarContactVegetation.GetValueOnGameThread() == 0 || FParse::Param(FCommandLine::Get(), TEXT("ContactNoVegetation"))) { return; }

	const AContactTerrainStreamer* Terrain = nullptr;
	bool bRange = false;
	for (TActorIterator<AContactTerrainStreamer> It(&InWorld); It; ++It) { Terrain = *It; break; }
	if (!Terrain)
	{
		for (TActorIterator<AActor> It(&InWorld); It; ++It)
		{
			if (It->GetClass()->GetName().Contains(TEXT("ContactTestRange"))) { bRange = true; break; }
		}
	}
	if (Terrain)
	{
		const int32 Seed = Terrain->Seed;
		// A scenery map keeps trees out of its buildings, vehicles and start areas (the layout is data, so every machine agrees).
		const AContactMapScenery* Scenery = AContactMapScenery::Find(&InWorld);
		const FName Layout = Scenery ? Scenery->Layout : NAME_None;
		if (Layout != NAME_None && ContactMaps::GetLayout(Layout).bMassive)
		{
			// Kilometres of map: woods grow around the people on it (AContactMapScenery asks each frame) instead of all at once around the origin.
			bStreaming = true;
			StreamSeed = Seed;
			StreamGround = [Seed](double X, double Y) { return ContactTerrain::HeightAt(Seed, X, Y); };
			StreamExcluded = [Layout](double X, double Y) { return ContactMaps::IsReserved(Layout, X, Y); };
			return;
		}
		if (Layout != NAME_None && ContactMaps::GetLayout(Layout).ClearHalf.X > 0.0)
		{
			// A cleared range: woods round the outside of it, and the grass carpet where people start.
			const FVector2D Yard(ContactMaps::GetLayout(Layout).StartX, 0.0);
			Populate(Seed, 700.0, 58000.0, [Seed](double X, double Y) { return ContactTerrain::HeightAt(Seed, X, Y); },
				[Layout](double X, double Y) { return ContactMaps::IsReserved(Layout, X, Y); }, FVector2D::ZeroVector, MAX_int32, &Yard);
			return;
		}
		Populate(Seed, Layout != NAME_None ? 700.0 : 3500.0, 28000.0, [Seed](double X, double Y) { return ContactTerrain::HeightAt(Seed, X, Y); },
			[Layout](double X, double Y) { return Layout != NAME_None && ContactMaps::IsReserved(Layout, X, Y); });
	}
	else if (bRange)
	{
		// Keep trees/bushes/rocks outside the firing range; 3D grass grows on open ground inside it (skipping pads/lanes/building/walls).
		Populate(20260613, 0.0, 30000.0, [](double, double) { return 0.0; },
			[](double X, double Y) { return X > -4200.0 && X < 13500.0 && Y > -6500.0 && Y < 7000.0; });
	}
}

int32 UContactVegetationSubsystem::Populate(int32 Seed, double InnerCm, double OuterCm, TFunction<double(double, double)> GroundZ, TFunction<bool(double, double)> Excluded, FVector2D Centre, int32 MaxNewCells, const FVector2D* GrassCentre)
{
	UWorld* World = GetWorld();
	if (!World) { return 0; }
	bool bTerrainWater = false;
	for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It) { bTerrainWater = true; break; }
	constexpr double Cell = 10000.0;
	const int32 Max = FMath::CeilToInt(OuterCm / Cell);
	const int32 BaseX = FMath::FloorToInt(Centre.X / Cell), BaseY = FMath::FloorToInt(Centre.Y / Cell);
	int32 NewCells = 0;
	for (int32 CY = BaseY - Max; CY < BaseY + Max; ++CY)
	{
		for (int32 CX = BaseX - Max; CX < BaseX + Max; ++CX)
		{
			const double MidX = (CX + 0.5) * Cell, MidY = (CY + 0.5) * Cell;
			const double Dist = FMath::Sqrt(FMath::Square(MidX - Centre.X) + FMath::Square(MidY - Centre.Y));
			if (Dist > OuterCm || Dist < InnerCm - Cell * 0.7) { continue; }
			const FIntPoint CellKey(CX, CY);
			if (bStreaming && BuiltKeys.Contains(CellKey)) { continue; }   // only streaming remembers decided cells; a one-shot populate always scatters afresh
			if (NewCells >= MaxNewCells) { return PlantCount; }
			if (bStreaming) { BuiltKeys.Add(CellKey); }
			++NewCells;
			const float Density = ContactVegetation::CellDensity(Seed, CX, CY);
			// Sparse woodland cells still get a grass carpet so the ground never looks paved-bare.
			const bool bWoods = Density >= 0.05f;

			FRandomStream R(Seed * 7919 + CX * 104729 + CY * 1299709);
			FContactMeshKit Kit;
			int32 Count = 0;
			int32 ImportedHere = 0;
			int64 ImportedTrisHere = 0;
			TMap<UStaticMesh*, FBucket> Buckets;
			const FVector Origin(MidX, MidY, GroundZ(MidX, MidY));
			// Plants are drawn from the imported species when they are installed; otherwise from the procedural fall-back.
			auto TryImported = [&](ContactVegetation::EKind Kind, const FTransform& At, int32 InstSeed) -> bool
			{
				if (!bUseImportedModels) { return false; }
				const FSpeciesList& List = SpeciesFor(Kind);
				FRandomStream RS(InstSeed);
				const FSpecies& Sp = GetSpecies(List.Slugs[RS.RandRange(0, List.Slugs.Num() - 1)]);
				if (!Sp.bLoaded) { return false; }
				float Scale = 1.f;
				if (List.bNativeScale) { Scale = RS.FRandRange(List.MinH, List.MaxH); }
				else if (Sp.HeightCm > 10.f) { Scale = RS.FRandRange(List.MinH, List.MaxH) / Sp.HeightCm; }
				// A bracken fern is naturally about a metre tall and under two metres across. Keep it at that size.
				if (Sp.Slug == TEXT("bracken-fern")) { Scale = RS.FRandRange(0.4f, 0.7f); }
				const bool bRock = Kind == ContactVegetation::EKind::Rock;
				const bool bGrassKind = Kind == ContactVegetation::EKind::Grass;
				const bool bBushKind = Kind == ContactVegetation::EKind::Bush;
				const bool bTreeKind = Kind == ContactVegetation::EKind::Deciduous || Kind == ContactVegetation::EKind::Conifer;
				const FRotator Rot(bRock ? RS.FRandRange(-8.f, 8.f) : RS.FRandRange(-3.f, 3.f), RS.FRandRange(0.f, 360.f), bRock ? RS.FRandRange(-8.f, 8.f) : 0.f);
				const FTransform T(Rot, At.GetLocation(), bGrassKind ? FVector(Scale * RS.FRandRange(1.1f, 1.75f), Scale * RS.FRandRange(1.1f, 1.75f), Scale * RS.FRandRange(0.75f, 1.35f)) : FVector(Scale));
				for (int32 m = 0; m < Sp.Meshes.Num(); ++m)
				{
					FBucket& B = Buckets.FindOrAdd(Sp.Meshes[m]);
					const bool bMeshSolid = !bGrassKind && (Sp.Solid[m] || bRock);
					B.bSolid = bMeshSolid;
					B.bSmall = bBushKind || bGrassKind;
					B.bGrass = bGrassKind;
					B.bInteractive = !bMeshSolid && (bGrassKind || bBushKind || bTreeKind);
					B.FoliageKind = bGrassKind ? EContactFoliageKind::Grass : (bBushKind ? EContactFoliageKind::Bush : EContactFoliageKind::TreeFoliage);
					B.Transforms.Add(T);
				}
				++ImportedHere;
				ImportedTrisHere += Sp.SourceTris;
				return true;
			};
			auto Scatter = [&](ContactVegetation::EKind Kind, int32 N, bool bKeepOutOfInner)
			{
				const bool bIsGrass = Kind == ContactVegetation::EKind::Grass;
				int32 ClusterLeft = 0;
				double ClusterX = 0.0, ClusterY = 0.0;
				for (int32 i = 0; i < N; ++i)
				{
					double X, Y;
					if (bIsGrass && ClusterLeft > 0)
					{
						const float Ang = R.FRandRange(0.f, 2.f * PI);
						const float Rad = R.FRandRange(45.f, 240.f);
						X = FMath::Clamp(ClusterX + FMath::Cos(Ang) * Rad, CX * Cell + 5.0, (CX + 1) * Cell - 5.0);
						Y = FMath::Clamp(ClusterY + FMath::Sin(Ang) * Rad, CY * Cell + 5.0, (CY + 1) * Cell - 5.0);
						--ClusterLeft;
					}
					else
					{
						X = CX * Cell + R.FRandRange(0.f, static_cast<float>(Cell));
						Y = CY * Cell + R.FRandRange(0.f, static_cast<float>(Cell));
						if (bIsGrass && R.FRand() < 0.65f)
						{
							ClusterX = X;
							ClusterY = Y;
							ClusterLeft = R.RandRange(3, 6);
						}
					}
					const int32 InstSeed = R.RandRange(1, 1 << 24);
					if (Excluded(X, Y))
					{
						// On the two test maps, still allow 3D grass on open lawns while keeping structures, pads, and vehicles clear.
						if (!bIsGrass || (Seed != 20260613 && Seed != 44001)) { continue; }
						if (Seed == 20260613)
						{
							const bool bRangePads = (X > 1400.0 && X < 14500.0 && FMath::Abs(Y) < 620.0);
							const bool bRangeSlopes = (X > 400.0 && X < 2650.0 && Y < -1050.0 && Y > -4650.0);
							const bool bRangeStairs = (X > 400.0 && X < 1350.0 && Y > 1580.0 && Y < 2020.0);
							const bool bRangeWalls = (X < -650.0 && X > -2200.0 && FMath::Abs(Y) < 320.0);
							const bool bRangeTable = (X < -450.0 && X > -1150.0 && Y < -950.0 && Y > -1450.0);
							const bool bRangeBldg = (X < -1900.0 && X > -3100.0 && Y > 2000.0 && Y < 3000.0);
							const bool bRangeCont = (X > 2600.0 && X < 3400.0 && Y > 2800.0 && Y < 3200.0);
							const bool bSpawnClear = (FMath::Abs(X) < 350.0 && FMath::Abs(Y) < 350.0);
							if (bRangePads || bRangeSlopes || bRangeStairs || bRangeWalls || bRangeTable || bRangeBldg || bRangeCont || bSpawnClear) { continue; }
						}
						else
						{
							const bool bHouse1 = (FMath::Abs(X - 4200.0) < 750.0 && FMath::Abs(Y + 3600.0) < 750.0);
							const bool bHouse2 = (FMath::Abs(X - 6800.0) < 750.0 && FMath::Abs(Y - 3800.0) < 750.0);
							const bool bCont = (FMath::Abs(X - 4500.0) < 700.0 && FMath::Abs(Y - 2200.0) < 300.0);
							const bool bTower = (FMath::Abs(X - 9000.0) < 400.0 && FMath::Abs(Y) < 400.0);
							const bool bVeh = (FMath::Abs(X + 2600.0) < 450.0 && (FMath::Abs(Y + 2600.0) < 450.0 || FMath::Abs(Y - 2600.0) < 450.0));
							const bool bSpawn = (FMath::Abs(X + 300.0) < 350.0 && FMath::Abs(Y) < 350.0);
							if (bHouse1 || bHouse2 || bCont || bTower || bVeh || bSpawn) { continue; }
						}
					}
					if (bKeepOutOfInner && FMath::Sqrt(FMath::Square(X - Centre.X) + FMath::Square(Y - Centre.Y)) < InnerCm) { continue; }
					const double Z = GroundZ(X, Y);
					// Nothing grows in a river or lake: skip any spot where the water surface is above the ground.
					if (bTerrainWater)
					{
						double WaterZ = 0.0;
						if (ContactTerrain::WaterLevelAt(Seed, X, Y, Z, WaterZ) && WaterZ > Z - 5.0) { continue; }
					}
					// Keep to ground that is not a steep cliff (rocks excepted).
					if (Kind != ContactVegetation::EKind::Rock && FMath::Abs(GroundZ(X + 150.0, Y) - Z) > 130.0) { continue; }
					const FTransform At(FVector(X - Origin.X, Y - Origin.Y, Z - Origin.Z));
					if (!TryImported(Kind, At, InstSeed)) { ContactVegetation::AppendInstance(Kit, Kind, At, InstSeed); }
					++Count;
				}
			};
			// Lush, naturally clumped 3D grass in nearby cells (culled at 120 m in HISM, no shadow casting for frame rate).
			const double GrassDist = GrassCentre ? FVector2D::Distance(FVector2D(MidX, MidY), *GrassCentre) : Dist;
			const int32 GrassCount = (GrassDist < 26000.0) ? (bWoods ? FMath::RoundToInt(FMath::Lerp(1200.f, 1750.f, FMath::Clamp(Density, 0.f, 1.f))) : 1050) : 0;
			if (bWoods)
			{
				Scatter(ContactVegetation::EKind::Deciduous, FMath::RoundToInt(5.f * Density), true);
				Scatter(ContactVegetation::EKind::Conifer, FMath::RoundToInt(4.f * Density), true);
				Scatter(ContactVegetation::EKind::Bush, FMath::RoundToInt(10.f * Density), false);
				Scatter(ContactVegetation::EKind::Rock, FMath::RoundToInt(3.f + 2.f * Density), true);
			}
			else
			{
				Scatter(ContactVegetation::EKind::Bush, FMath::RoundToInt(8.f), false);
				Scatter(ContactVegetation::EKind::Rock, FMath::RoundToInt(3.f), true);
			}
			if (GrassCount > 0) { Scatter(ContactVegetation::EKind::Grass, GrassCount, false); }

			// A carpet of individual grass blades over the grass texture, dense enough that the ground reads as three-dimensional.
			// Only cells near the people on the map get it, and each patch is culled at 70 m.
			if (GrassDist < 12000.0 && bUseImportedModels)
			{
				constexpr int32 BladeCount = 9000;   // per 100 m cell: patches about 1.8 m across overlap into a continuous carpet
				const AContactMapScenery* BladeScenery = AContactMapScenery::Find(World);
				const FName BladeLayout = BladeScenery ? BladeScenery->Layout : NAME_None;
				FRandomStream BR(Seed * 6151 + CX * 389 + CY * 7691 + 17);
				const TCHAR* BladeSlugs[] = { TEXT("grass-blades-a"), TEXT("grass-blades-b"), TEXT("grass-blades-c") };
				for (int32 i = 0; i < BladeCount; ++i)
				{
					const double X = CX * Cell + BR.FRandRange(0.f, static_cast<float>(Cell));
					const double Y = CY * Cell + BR.FRandRange(0.f, static_cast<float>(Cell));
					const int32 Which = BR.RandRange(0, 2);
					const float Yaw = BR.FRandRange(0.f, 360.f);
					const float Scale = BR.FRandRange(0.85f, 1.3f);
					const float Lean = BR.FRandRange(-6.f, 6.f);
					if (BladeLayout != NAME_None && ContactMaps::IsCoveredByStructure(BladeLayout, X, Y)) { continue; }
					if (Excluded(X, Y) && BladeLayout == NAME_None)
					{
						if (Seed != 20260613 && Seed != 44001) { continue; }
						if (Seed == 20260613)
						{
							const bool bRangePads = (X > 1400.0 && X < 14500.0 && FMath::Abs(Y) < 620.0);
							const bool bRangeSlopes = (X > 400.0 && X < 2650.0 && Y < -1050.0 && Y > -4650.0);
							const bool bRangeStairs = (X > 400.0 && X < 1350.0 && Y > 1580.0 && Y < 2020.0);
							const bool bRangeWalls = (X < -650.0 && X > -2200.0 && FMath::Abs(Y) < 320.0);
							const bool bRangeTable = (X < -450.0 && X > -1150.0 && Y < -950.0 && Y > -1450.0);
							const bool bRangeBldg = (X < -1900.0 && X > -3100.0 && Y > 2000.0 && Y < 3000.0);
							const bool bRangeCont = (X > 2600.0 && X < 3400.0 && Y > 2800.0 && Y < 3200.0);
							const bool bSpawnClear = (FMath::Abs(X) < 350.0 && FMath::Abs(Y) < 350.0);
							if (bRangePads || bRangeSlopes || bRangeStairs || bRangeWalls || bRangeTable || bRangeBldg || bRangeCont || bSpawnClear) { continue; }
						}
						else
						{
							const bool bHouse1 = (FMath::Abs(X - 4200.0) < 750.0 && FMath::Abs(Y + 3600.0) < 750.0);
							const bool bHouse2 = (FMath::Abs(X - 6800.0) < 750.0 && FMath::Abs(Y - 3800.0) < 750.0);
							const bool bCont = (FMath::Abs(X - 4500.0) < 700.0 && FMath::Abs(Y - 2200.0) < 300.0);
							const bool bTower = (FMath::Abs(X - 9000.0) < 400.0 && FMath::Abs(Y) < 400.0);
							const bool bVeh = (FMath::Abs(X + 2600.0) < 450.0 && (FMath::Abs(Y + 2600.0) < 450.0 || FMath::Abs(Y - 2600.0) < 450.0));
							const bool bSpawn = (FMath::Abs(X + 300.0) < 350.0 && FMath::Abs(Y) < 350.0);
							if (bHouse1 || bHouse2 || bCont || bTower || bVeh || bSpawn) { continue; }
						}
					}
					const double Z = GroundZ(X, Y);
					if (bTerrainWater)
					{
						double WaterZ = 0.0;
						if (ContactTerrain::WaterLevelAt(Seed, X, Y, Z, WaterZ) && WaterZ > Z - 5.0) { continue; }
						const FVector N = ContactTerrain::NormalAt(Seed, X, Y);
						const ContactTerrain::FLayers L = ContactTerrain::LayersAt(Seed, X, Y, N, Z);
						// Blades grow on grass and on the soil patches mixed into it. Bare rock and mud stay clear.
						if (L.Dominant == EContactSurface::Stone || L.Dominant == EContactSurface::Mud || L.Dominant == EContactSurface::ShallowWater || L.Rock > 0.5f) { continue; }
					}
					if (FMath::Abs(GroundZ(X + 150.0, Y) - Z) > 130.0) { continue; }
					const FSpecies& Sp = GetSpecies(BladeSlugs[Which]);
					if (!Sp.bLoaded) { continue; }
					const FTransform T(FRotator(Lean, Yaw, Lean * 0.5f), FVector(X - Origin.X, Y - Origin.Y, Z - Origin.Z - 1.0),
						FVector(Scale, Scale, Scale * BR.FRandRange(0.8f, 1.15f)));
					for (UStaticMesh* M : Sp.Meshes)
					{
						FBucket& B = Buckets.FindOrAdd(M);
						B.bSolid = false;
						B.bSmall = true;
						B.bGrass = true;
						B.bInteractive = false;
						B.FoliageKind = EContactFoliageKind::Grass;
						B.Transforms.Add(T);
					}
					++Count;
					++ImportedHere;
				}
			}
			if (Count == 0) { continue; }

			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AContactVegetationCell* A = World->SpawnActor<AContactVegetationCell>(Origin, FRotator::ZeroRotator, P);
			if (!A) { continue; }
			if (Kit.TriangleCount() > 0) { Kit.Build(A->Mesh, true); }
			for (TPair<UStaticMesh*, FBucket>& Pair : Buckets)
			{
				UHierarchicalInstancedStaticMeshComponent* H = NewObject<UHierarchicalInstancedStaticMeshComponent>(A);
				H->SetStaticMesh(Pair.Key);
				H->SetupAttachment(A->Mesh);
				H->SetMobility(Pair.Value.bInteractive ? EComponentMobility::Movable : EComponentMobility::Static);
				H->SetCastShadow(!Pair.Value.bGrass);
				H->bAffectDistanceFieldLighting = !Pair.Value.bSmall;
				H->bAffectDynamicIndirectLighting = !Pair.Value.bGrass;
				if (Pair.Value.bInteractive && !Pair.Value.bGrass) { H->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Static; }
				H->SetGenerateOverlapEvents(false);
				H->SetCollisionEnabled(Pair.Value.bSolid ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
				H->SetCollisionResponseToAllChannels(ECR_Block);
				if (Pair.Value.bSmall) { H->SetCullDistances(0, Pair.Value.bGrass ? 12000 : 14000); }
				H->RegisterComponent();
				H->AddInstances(Pair.Value.Transforms, false, false);
				if (Pair.Value.bGrass) { A->GrassHisms.Add(H); }
				if (Pair.Value.bInteractive)
				{
					FContactFoliageLayer& Layer = A->FoliageLayers.AddDefaulted_GetRef();
					Layer.Hism = H;
					Layer.Kind = Pair.Value.FoliageKind;
					Layer.Instances.Reserve(Pair.Value.Transforms.Num());
					for (const FTransform& T : Pair.Value.Transforms)
					{
						FContactFoliageInstance Inst;
						Inst.LocalPos = T.GetLocation();
						Inst.BaseRot = T.Rotator();
						Inst.BaseScale = T.GetScale3D();
						Layer.Instances.Add(Inst);
					}
					Layer.RebuildGrid();
				}
			}
			if (A->FoliageLayers.Num() > 0)
			{
				A->WindPhase = R.FRandRange(0.f, 100.f);
				A->SetActorTickEnabled(true);
			}
			A->InstanceCount = Count;
			A->TriangleCount = Kit.TriangleCount();
			A->ImportedInstanceCount = ImportedHere;
			A->ImportedSourceTriangles = ImportedTrisHere;
			Cells.Add(A);
			CellActors.Add(CellKey, A);
			PlantCount += Count;
			TriCount += A->TriangleCount;
			ImportedCount += ImportedHere;
			ImportedTris += ImportedTrisHere;
		}
	}
	if (MaxNewCells == MAX_int32) { UE_LOG(LogTemp, Display, TEXT("CONTACT: vegetation: %d plants in %d cells, %d procedural triangles, %d imported instances (%lld source triangles)"), PlantCount, Cells.Num(), TriCount, ImportedCount, ImportedTris); }
	return PlantCount;
}

void UContactVegetationSubsystem::StreamAround(int32 Seed, const TArray<FVector>& Viewers, double RadiusCm, TFunction<double(double, double)> GroundZ, TFunction<bool(double, double)> Excluded)
{
	if (CVarContactVegetation.GetValueOnGameThread() == 0) { return; }
	for (const FVector& V : Viewers) { Populate(Seed, 0.0, RadiusCm, GroundZ, Excluded, FVector2D(V.X, V.Y), 2); }
	// Let go of the woods nobody is near any more.
	TArray<FIntPoint> Gone;
	for (const TPair<FIntPoint, TWeakObjectPtr<AContactVegetationCell>>& P : CellActors)
	{
		const FVector2D Mid((P.Key.X + 0.5) * 10000.0, (P.Key.Y + 0.5) * 10000.0);
		bool bNear = false;
		for (const FVector& V : Viewers) { if (FVector2D::Distance(Mid, FVector2D(V.X, V.Y)) < RadiusCm * 1.6) { bNear = true; break; } }
		if (!bNear) { Gone.Add(P.Key); }
	}
	for (const FIntPoint& K : Gone)
	{
		if (AContactVegetationCell* A = CellActors[K].Get()) { Cells.Remove(A); A->Destroy(); }
		CellActors.Remove(K);
		BuiltKeys.Remove(K);
	}
}

void UContactVegetationSubsystem::BlastClear(const FVector& Center, float RadiusCm)
{
	UWorld* World = GetWorld();
	if (!World || RadiusCm < 10.f) { return; }
	for (AContactVegetationCell* A : Cells)
	{
		if (A) { A->BlastClearAt(Center, RadiusCm); }
	}
}
