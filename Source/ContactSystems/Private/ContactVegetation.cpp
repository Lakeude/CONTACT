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
		static const FSpeciesList Grass{ { TEXT("grass-clump"), TEXT("grass-clump"), TEXT("bracken-fern") }, 0.55f, 1.15f, true };
		switch (Kind)
		{
		case ContactVegetation::EKind::Deciduous: return Deciduous;
		case ContactVegetation::EKind::Conifer: return Conifer;
		case ContactVegetation::EKind::Bush: return Bush;
		case ContactVegetation::EKind::Grass: return Grass;
		default: return Rock;
		}
	}

	struct FBucket { TArray<FTransform> Transforms; bool bSolid = false; bool bSmall = false; bool bGrass = false; };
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

void AContactVegetationCell::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GrassHisms.Num() == 0) { return; }
	WindPhase += DeltaSeconds;
	const float Gust = FMath::Sin(WindPhase * 1.7f) * 4.5f + FMath::Sin(WindPhase * 0.55f + 1.3f) * 2.2f;
	for (UHierarchicalInstancedStaticMeshComponent* H : GrassHisms)
	{
		if (!H || H->GetInstanceCount() == 0) { continue; }
		const int32 N = H->GetInstanceCount();
		const int32 Step = FMath::Max(1, N / 80);   // lean a subset each frame so dense lawns stay cheap
		for (int32 i = (FMath::FloorToInt(WindPhase * 17.f) % Step); i < N; i += Step)
		{
			FTransform T;
			if (!H->GetInstanceTransform(i, T, true)) { continue; }
			FRotator R = T.Rotator();
			R.Pitch = Gust + FMath::Sin(WindPhase * 2.1f + i * 0.37f) * 3.f;
			R.Roll = FMath::Sin(WindPhase * 1.3f + i * 0.19f) * 2.f;
			T.SetRotation(R.Quaternion());
			H->UpdateInstanceTransform(i, T, true, false, true);
		}
		H->MarkRenderStateDirty();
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
		Populate(Seed, Layout != NAME_None ? 700.0 : 3500.0, 28000.0, [Seed](double X, double Y) { return ContactTerrain::HeightAt(Seed, X, Y); },
			[Layout](double X, double Y) { return Layout != NAME_None && ContactMaps::IsReserved(Layout, X, Y); });
	}
	else if (bRange)
	{
		// The range's lanes, building and pads occupy a rectangle; the open ground beyond it gets woods.
		Populate(20260613, 0.0, 30000.0, [](double, double) { return 0.0; },
			[](double X, double Y) { return X > -4200.0 && X < 13500.0 && Y > -6500.0 && Y < 7000.0; });
	}
}

int32 UContactVegetationSubsystem::Populate(int32 Seed, double InnerCm, double OuterCm, TFunction<double(double, double)> GroundZ, TFunction<bool(double, double)> Excluded, FVector2D Centre, int32 MaxNewCells)
{
	UWorld* World = GetWorld();
	if (!World) { return 0; }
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
				if (Kind == ContactVegetation::EKind::Grass) { return false; }   // lawn is always extruded blades (imported clumps alone look sparse)
				const FSpeciesList& List = SpeciesFor(Kind);
				FRandomStream RS(InstSeed);
				const FSpecies& Sp = GetSpecies(List.Slugs[RS.RandRange(0, List.Slugs.Num() - 1)]);
				if (!Sp.bLoaded) { return false; }
				float Scale = 1.f;
				if (List.bNativeScale) { Scale = RS.FRandRange(List.MinH, List.MaxH); }
				else if (Sp.HeightCm > 10.f) { Scale = RS.FRandRange(List.MinH, List.MaxH) / Sp.HeightCm; }
				const bool bRock = Kind == ContactVegetation::EKind::Rock;
				const FRotator Rot(bRock ? RS.FRandRange(-8.f, 8.f) : RS.FRandRange(-2.f, 2.f), RS.FRandRange(0.f, 360.f), bRock ? RS.FRandRange(-8.f, 8.f) : 0.f);
				const FTransform T(Rot, At.GetLocation(), FVector(Scale));
				for (int32 m = 0; m < Sp.Meshes.Num(); ++m)
				{
					FBucket& B = Buckets.FindOrAdd(Sp.Meshes[m]);
					B.bSolid = Sp.Solid[m] || bRock;
					B.bSmall = Kind == ContactVegetation::EKind::Bush;
					B.bGrass = false;
					B.Transforms.Add(T);
				}
				++ImportedHere;
				ImportedTrisHere += Sp.SourceTris;
				return true;
			};
			auto Scatter = [&](ContactVegetation::EKind Kind, int32 N, bool bKeepOutOfInner)
			{
				for (int32 i = 0; i < N; ++i)
				{
					const double X = CX * Cell + R.FRandRange(0.f, static_cast<float>(Cell)), Y = CY * Cell + R.FRandRange(0.f, static_cast<float>(Cell));
					const int32 InstSeed = R.RandRange(1, 1 << 24);
					if (Excluded(X, Y)) { continue; }
					if (bKeepOutOfInner && FMath::Sqrt(FMath::Square(X - Centre.X) + FMath::Square(Y - Centre.Y)) < InnerCm) { continue; }
					const double Z = GroundZ(X, Y);
					// Keep to ground that is not a steep cliff (rocks excepted).
					if (Kind != ContactVegetation::EKind::Rock && FMath::Abs(GroundZ(X + 150.0, Y) - Z) > 130.0) { continue; }
					const FTransform At(FVector(X - Origin.X, Y - Origin.Y, Z - Origin.Z));
					if (!TryImported(Kind, At, InstSeed)) { ContactVegetation::AppendInstance(Kit, Kind, At, InstSeed); }
					++Count;
				}
			};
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
				H->SetMobility(Pair.Value.bGrass ? EComponentMobility::Movable : EComponentMobility::Static);
				H->SetCastShadow(true);
				H->SetGenerateOverlapEvents(false);
				H->SetCollisionEnabled(Pair.Value.bSolid ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
				H->SetCollisionResponseToAllChannels(ECR_Block);
				if (Pair.Value.bSmall) { H->SetCullDistances(0, Pair.Value.bGrass ? 9000 : 14000); }
				H->RegisterComponent();
				H->AddInstances(Pair.Value.Transforms, false, false);
				if (Pair.Value.bGrass) { A->GrassHisms.Add(H); }
			}
			if (A->GrassHisms.Num() > 0)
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
	const float R2 = RadiusCm * RadiusCm;
	for (AContactVegetationCell* A : Cells)
	{
		if (!A) { continue; }
		for (UHierarchicalInstancedStaticMeshComponent* H : A->GrassHisms)
		{
			if (!H) { continue; }
			TArray<int32> Kill;
			const int32 N = H->GetInstanceCount();
			for (int32 i = 0; i < N; ++i)
			{
				FTransform T;
				if (!H->GetInstanceTransform(i, T, true)) { continue; }
				if (FVector::DistSquared(T.GetLocation(), Center) <= R2) { Kill.Add(i); }
			}
			for (int32 k = Kill.Num() - 1; k >= 0; --k) { H->RemoveInstance(Kill[k]); }
		}
		// Bushes / ferns living on non-grass HISMs: strip anything small and leafy near the blast.
		TArray<UHierarchicalInstancedStaticMeshComponent*> Hisms;
		A->GetComponents<UHierarchicalInstancedStaticMeshComponent>(Hisms);
		for (UHierarchicalInstancedStaticMeshComponent* H : Hisms)
		{
			if (!H || A->GrassHisms.Contains(H) || H->GetCollisionEnabled() != ECollisionEnabled::NoCollision) { continue; }
			TArray<int32> Kill;
			const int32 N = H->GetInstanceCount();
			for (int32 i = 0; i < N; ++i)
			{
				FTransform T;
				if (!H->GetInstanceTransform(i, T, true)) { continue; }
				if (FVector::DistSquared(T.GetLocation(), Center) <= R2 * 0.85f) { Kill.Add(i); }
			}
			for (int32 k = Kill.Num() - 1; k >= 0; --k) { H->RemoveInstance(Kill[k]); }
		}
	}
}
