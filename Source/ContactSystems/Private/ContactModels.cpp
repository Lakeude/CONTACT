#include "ContactModels.h"
#include "ContactLog.h"
#include "ContactTerrain.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

const FContactModelNode* FContactModelDef::Find(FName InName) const
{
	for (const FContactModelNode& N : Nodes)
	{
		if (N.Name == InName) { return &N; }
	}
	return nullptr;
}

FBox FContactModelDef::Bounds() const
{
	FBox B(ForceInit);
	for (const FContactModelNode& N : Nodes)
	{
		if (!N.Mesh.IsNone()) { B += N.BoundsMinCm; B += N.BoundsMaxCm; }
	}
	return B;
}

FVector FContactModelInstance::MarkerWorld(FName Name, bool* bOk) const
{
	if (USceneComponent* P = Pivot(Name))
	{
		if (bOk) { *bOk = true; }
		return P->GetComponentLocation();
	}
	if (bOk) { *bOk = false; }
	return FVector::ZeroVector;
}

void FContactModelInstance::SetPivotRotation(FName Name, const FRotator& Relative) const
{
	if (USceneComponent* P = Pivot(Name)) { P->SetRelativeRotation(Relative); }
}

namespace ContactAssets
{
	static TMap<FString, FContactModelDef>& Cache()
	{
		static TMap<FString, FContactModelDef> C;
		return C;
	}

	// glTF metres -> centimetres; the converter already rotated into the model frame, Interchange maps (x, y, z) -> (x, z, y).
	static FVector ToModelFrameCm(const TArray<TSharedPtr<FJsonValue>>& A)
	{
		if (A.Num() < 3) { return FVector::ZeroVector; }
		return FVector(A[0]->AsNumber(), A[2]->AsNumber(), A[1]->AsNumber()) * 100.0;
	}

	FString PascalCase(const FString& Slug)
	{
		FString Out;
		TArray<FString> Parts;
		Slug.Replace(TEXT("_"), TEXT("-")).ParseIntoArray(Parts, TEXT("-"));
		for (FString& P : Parts)
		{
			if (P.Len() > 0) { Out += P.Left(1).ToUpper() + P.Mid(1).ToLower(); }
		}
		return Out;
	}

	const FContactModelDef& GetDef(const FString& Slug)
	{
		if (FContactModelDef* Hit = Cache().Find(Slug)) { return *Hit; }
		FContactModelDef Def;
		Def.Slug = Slug;
		FString Text;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Models") / (Slug + TEXT(".parts.json"));
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			TSharedPtr<FJsonObject> Obj;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
			{
				const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
				if (Obj->TryGetArrayField(TEXT("parts"), Parts))
				{
					for (const TSharedPtr<FJsonValue>& V : *Parts)
					{
						const TSharedPtr<FJsonObject> P = V->AsObject();
						if (!P.IsValid()) { continue; }
						FContactModelNode N;
						N.Name = FName(*P->GetStringField(TEXT("node")));
						FString Parent;
						if (P->TryGetStringField(TEXT("parent"), Parent) && !Parent.IsEmpty()) { N.Parent = FName(*Parent); }
						FString Mesh;
						if (P->TryGetStringField(TEXT("mesh"), Mesh) && !Mesh.IsEmpty()) { N.Mesh = FName(*Mesh); ++Def.MeshCount; }
						const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
						if (P->TryGetArrayField(TEXT("pivot"), Arr)) { N.PivotCm = ToModelFrameCm(*Arr); }
						if (P->TryGetArrayField(TEXT("boundsMin"), Arr)) { N.BoundsMinCm = ToModelFrameCm(*Arr); }
						if (P->TryGetArrayField(TEXT("boundsMax"), Arr)) { N.BoundsMaxCm = ToModelFrameCm(*Arr); }
						// ToModelFrameCm may leave min > max for swapped axes; normalise.
						const FVector A = N.BoundsMinCm, B = N.BoundsMaxCm;
						N.BoundsMinCm = A.ComponentMin(B);
						N.BoundsMaxCm = A.ComponentMax(B);
						Def.Nodes.Add(N);
					}
				}
			}
		}
		else
		{
			UE_LOG(LogContact, Warning, TEXT("ContactModels: no sidecar %s"), *Path);
		}
		return Cache().Add(Slug, MoveTemp(Def));
	}

	UStaticMesh* LoadMesh(const FString& Slug, FName MeshName, int32 MeshCountInModel)
	{
		const FString Pascal = PascalCase(Slug);
		const FString Base = FString::Printf(TEXT("/Game/Imported/%s/%s/StaticMeshes/"), *Pascal, *Slug);
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *(Base + MeshName.ToString() + TEXT(".") + MeshName.ToString()), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!M && MeshCountInModel == 1)
		{
			M = LoadObject<UStaticMesh>(nullptr, *(Base + Slug + TEXT(".") + Slug), nullptr, LOAD_NoWarn | LOAD_Quiet); // Interchange names single-mesh files after the file
		}
		return M;
	}

	EContactSurface SurfaceFor(const FString& Slug)
	{
		static const TMap<FString, EContactSurface> Table = {
			{ TEXT("assault-rifle"), EContactSurface::Metal }, { TEXT("service-pistol"), EContactSurface::Metal }, { TEXT("pump-shotgun"), EContactSurface::Metal },
			{ TEXT("rpg-7"), EContactSurface::Metal },
			{ TEXT("military-utility-vehicle"), EContactSurface::Metal }, { TEXT("offroad-4x4"), EContactSurface::Metal }, { TEXT("pickup-truck"), EContactSurface::Metal },
			{ TEXT("ambulance"), EContactSurface::Metal }, { TEXT("semi-truck"), EContactSurface::Metal }, { TEXT("main-battle-tank"), EContactSurface::Metal },
			{ TEXT("tracked-infantry-fighting-vehicle"), EContactSurface::Metal }, { TEXT("utility-helicopter"), EContactSurface::Metal },
			{ TEXT("light-helicopter"), EContactSurface::Metal }, { TEXT("vintage-prop-fighter"), EContactSurface::Metal },
			{ TEXT("scots-pine"), EContactSurface::Wood }, { TEXT("norway-spruce"), EContactSurface::Wood }, { TEXT("silver-birch"), EContactSurface::Wood },
			{ TEXT("european-beech"), EContactSurface::Wood }, { TEXT("aspen"), EContactSurface::Wood }, { TEXT("young-spruce"), EContactSurface::Wood },
			{ TEXT("dead-spruce"), EContactSurface::Wood }, { TEXT("hazel-shrub"), EContactSurface::Grass }, { TEXT("juniper-shrub"), EContactSurface::Grass },
			{ TEXT("bracken-fern"), EContactSurface::Grass }, { TEXT("grass-clump"), EContactSurface::Grass },
			{ TEXT("granite-boulder"), EContactSurface::Stone }, { TEXT("limestone-boulder-medium"), EContactSurface::Stone }, { TEXT("half-buried-boulder"), EContactSurface::Stone },
			{ TEXT("military-guard-tower"), EContactSurface::Wood }, { TEXT("timber-sandbag-bunker"), EContactSurface::Wood },
			{ TEXT("sandbag-wall-straight"), EContactSurface::Sand }, { TEXT("sandbag-wall-corner"), EContactSurface::Sand }, { TEXT("sandbag-firing-position"), EContactSurface::Sand },
			{ TEXT("concrete-block-barricade"), EContactSurface::Concrete }, { TEXT("road-barrier"), EContactSurface::Concrete },
			{ TEXT("shipping-container-40ft"), EContactSurface::Metal }, { TEXT("village-house"), EContactSurface::Wood },
			{ TEXT("warehouse"), EContactSurface::Concrete }, { TEXT("school-building"), EContactSurface::Concrete }, { TEXT("hospital-building"), EContactSurface::Concrete },
			{ TEXT("apartment-block"), EContactSurface::Concrete }, { TEXT("factory-hall"), EContactSurface::Concrete },
			{ TEXT("wooden-interior-door"), EContactSurface::Wood }, { TEXT("steel-security-door"), EContactSurface::Metal },
			{ TEXT("ammo-can"), EContactSurface::Metal }, { TEXT("pine-supply-crate"), EContactSurface::Wood }, { TEXT("outdoor-back-stretcher"), EContactSurface::Metal },
			{ TEXT("radio-mast-camp"), EContactSurface::Metal }, { TEXT("towed-howitzer"), EContactSurface::Metal }, { TEXT("camouflage-net-on-poles"), EContactSurface::Wood },
		};
		const EContactSurface* S = Table.Find(Slug);
		return S ? *S : EContactSurface::Default;
	}

	/** Replace flat Interchange glTF materials with textured MI_Obj_* (same path procedural guns/trucks already use). */
	void EnhanceImportedLook(UStaticMeshComponent* SMC, const FString& Slug, FName NodeName)
	{
		if (!SMC) { return; }
		SMC->SetCastShadow(true);
		SMC->bCastContactShadow = true;
		SMC->bAffectDistanceFieldLighting = true;
		SMC->SetReceivesDecals(true);

		const FString SlugL = Slug.ToLower();
		const FString NodeL = NodeName.ToString().ToLower();
		// Keep authored PBR (Poly Haven, tevy with maps). Only flat MWP / flat-pack shotgun get MI_Obj_* swaps.
		const bool bFlatPack = SlugL.Contains(TEXT("mwp-")) || SlugL.StartsWith(TEXT("ph-pump"));
		if (!bFlatPack) { return; }
		const bool bGun = true;
		const bool bVehicle = false;
		if (!bGun && !bVehicle) { return; }

		enum class ESurf : uint8 { GunMetal, Polymer, Rubber, Paint, Glass, Bark, Fabric, Chrome };
		auto Classify = [&](const FString& MatName) -> ESurf
		{
			const FString N = (MatName + TEXT(" ") + NodeL).ToLower();
			if (N.Contains(TEXT("glass")) || N.Contains(TEXT("optic")) || N.Contains(TEXT("lens")) || N.Contains(TEXT("window"))
				|| N.Contains(TEXT("windshield")) || N.Contains(TEXT("screen")) || N.Contains(TEXT("mirror"))) { return ESurf::Glass; }
			if (N.Contains(TEXT("rubber")) || N.Contains(TEXT("tyre")) || N.Contains(TEXT("tire")) || N.Contains(TEXT("grip"))
				|| N.Contains(TEXT("wheel")) || N.Contains(TEXT("track"))) { return ESurf::Rubber; }
			if (N.Contains(TEXT("leather")) || N.Contains(TEXT("interior")) || N.Contains(TEXT("seat")) || N.Contains(TEXT("fabric"))) { return ESurf::Fabric; }
			if (N.Contains(TEXT("wood")) || N.Contains(TEXT("timber")) || N.Contains(TEXT("bark"))) { return ESurf::Bark; }
			if (N.Contains(TEXT("polymer")) || N.Contains(TEXT("plastic")) || N.Contains(TEXT("stock")) || N.Contains(TEXT("handguard"))) { return ESurf::Polymer; }
			if (N.Contains(TEXT("chrome")) || N.Contains(TEXT("rim")) || N.Contains(TEXT("trim")) || N.Contains(TEXT("bright"))
				|| N.Contains(TEXT("steelbright")) || N.Contains(TEXT("brass")) || N.Contains(TEXT("copper"))) { return ESurf::Chrome; }
			if (N.Contains(TEXT("paint")) || N.Contains(TEXT("body")) || N.Contains(TEXT("chassis")) || N.Contains(TEXT("hull"))
				|| N.Contains(TEXT("cabin")) || N.Contains(TEXT("bumper")) || N.Contains(TEXT("bed")) || N.Contains(TEXT("panel"))) { return ESurf::Paint; }
			if (N.Contains(TEXT("metal")) || N.Contains(TEXT("gun")) || N.Contains(TEXT("steel")) || N.Contains(TEXT("alloy"))
				|| N.Contains(TEXT("iron")) || N.Contains(TEXT("barrel")) || N.Contains(TEXT("bolt")) || N.Contains(TEXT("slide"))
				|| N.Contains(TEXT("receiver")) || N.Contains(TEXT("ember"))) { return ESurf::GunMetal; }
			return bGun ? ESurf::GunMetal : ESurf::Paint;
		};

		auto LoadObj = [](const TCHAR* Short) -> UMaterialInterface*
		{
			return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), Short, Short), nullptr, LOAD_NoWarn | LOAD_Quiet);
		};

		for (int32 i = 0; i < SMC->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Old = SMC->GetMaterial(i);
			const FString MatName = Old ? Old->GetName() : FString();
			const FString MatL = MatName.ToLower();
			const ESurf Surf = Classify(MatName);

			const TCHAR* Short = TEXT("Obj_GunMetal");
			FLinearColor Tint(1.f, 1.f, 1.f, 1.f);
			float MetalScale = 1.f;
			float TileCm = 28.f;
			switch (Surf)
			{
			case ESurf::Glass:
				Short = TEXT("Obj_Glass");
				Tint = FLinearColor(0.55f, 0.68f, 0.78f, 1.f);
				MetalScale = 0.05f; TileCm = 400.f;
				break;
			case ESurf::Rubber:
				Short = TEXT("Obj_Rubber");
				Tint = FLinearColor(0.10f, 0.10f, 0.10f, 1.f);
				MetalScale = 0.f; TileCm = 36.f;
				break;
			case ESurf::Polymer:
				Short = TEXT("Obj_Polymer");
				Tint = FLinearColor(0.12f, 0.12f, 0.13f, 1.f);
				MetalScale = 0.02f; TileCm = 20.f;
				break;
			case ESurf::Bark:
				Short = TEXT("Obj_Bark");
				Tint = FLinearColor(0.42f, 0.28f, 0.14f, 1.f);
				MetalScale = 0.f; TileCm = 50.f;
				break;
			case ESurf::Fabric:
				Short = TEXT("Obj_Fabric");
				Tint = FLinearColor(0.22f, 0.20f, 0.16f, 1.f);
				MetalScale = 0.f; TileCm = 32.f;
				break;
			case ESurf::Paint:
				Short = TEXT("Obj_Paint");
				Tint = SlugL.Contains(TEXT("ambulance")) ? FLinearColor(0.92f, 0.92f, 0.94f, 1.f)
					: SlugL.Contains(TEXT("pickup")) ? FLinearColor(0.48f, 0.10f, 0.08f, 1.f)
					: SlugL.Contains(TEXT("fighter")) ? FLinearColor(0.55f, 0.58f, 0.50f, 1.f)
					: FLinearColor(0.16f, 0.20f, 0.09f, 1.f);
				MetalScale = 0.08f; TileCm = 64.f;
				break;
			case ESurf::Chrome:
				Short = TEXT("Obj_GunMetal");
				if (MatL.Contains(TEXT("brass"))) { Tint = FLinearColor(0.72f, 0.55f, 0.22f, 1.f); }
				else if (MatL.Contains(TEXT("copper"))) { Tint = FLinearColor(0.72f, 0.38f, 0.22f, 1.f); }
				else { Tint = FLinearColor(0.88f, 0.89f, 0.91f, 1.f); }
				MetalScale = 1.4f; TileCm = 48.f;
				break;
			case ESurf::GunMetal:
			default:
				Short = TEXT("Obj_GunMetal");
				Tint = MatL.Contains(TEXT("alloy")) ? FLinearColor(0.32f, 0.33f, 0.35f, 1.f) : FLinearColor(0.72f, 0.72f, 0.70f, 1.f);
				MetalScale = 1.15f; TileCm = 24.f;
				break;
			}

			UMaterialInterface* Parent = LoadObj(Short);
			if (!Parent) { Parent = LoadObj(TEXT("Obj_GunMetal")); }
			if (!Parent)
			{
				// Fallback: Interchange MetalRoughness factor names (previous enhance used wrong names).
				UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(Old);
				if (!Mid && Old) { Mid = UMaterialInstanceDynamic::Create(Old, SMC); }
				if (!Mid) { continue; }
				Mid->SetVectorParameterValue(TEXT("BaseColorFactor"), Tint);
				Mid->SetScalarParameterValue(TEXT("MetallicFactor"), MetalScale > 0.5f ? 0.85f : 0.05f);
				Mid->SetScalarParameterValue(TEXT("RoughnessFactor"), Surf == ESurf::Rubber ? 0.9f : (Surf == ESurf::Chrome ? 0.18f : 0.4f));
				SMC->SetMaterial(i, Mid);
				continue;
			}

			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Parent, SMC);
			if (!Mid) { continue; }
			Mid->SetVectorParameterValue(TEXT("Tint"), Tint);
			Mid->SetScalarParameterValue(TEXT("MetalScale"), MetalScale);
			Mid->SetScalarParameterValue(TEXT("TileCm"), TileCm);
			Mid->SetScalarParameterValue(TEXT("NormalStrength"), (Surf == ESurf::GunMetal || Surf == ESurf::Chrome) ? 1.3f : 1.05f);
			SMC->SetMaterial(i, Mid);
		}
	}

	FContactModelInstance Spawn(AActor* Owner, USceneComponent* AttachTo, const FString& Slug, ECollision Collision, bool bCastShadow)
	{
		FContactModelInstance Out;
		Out.Root = AttachTo;
		const FContactModelDef& Def = GetDef(Slug);
		if (!Owner || !AttachTo || !Def.IsValid()) { return Out; }

		TMap<FName, const FContactModelNode*> ByName;
		for (const FContactModelNode& N : Def.Nodes) { ByName.Add(N.Name, &N); }

		// A node's pivot component exists for every node (meshes hang off their group's pivot).
		TFunction<USceneComponent*(const FContactModelNode&)> EnsurePivot = [&](const FContactModelNode& N) -> USceneComponent*
		{
			if (USceneComponent** Hit = Out.Pivots.Find(N.Name)) { return *Hit; }
			USceneComponent* ParentComp = AttachTo;
			FVector ParentPivot = FVector::ZeroVector;
			if (!N.Parent.IsNone())
			{
				if (const FContactModelNode** PN = ByName.Find(N.Parent))
				{
					ParentComp = EnsurePivot(**PN);
					ParentPivot = (*PN)->PivotCm;
				}
			}
			USceneComponent* C = NewObject<USceneComponent>(Owner, MakeUniqueObjectName(Owner, USceneComponent::StaticClass(), FName(*FString::Printf(TEXT("Pivot_%s_%s"), *Slug, *N.Name.ToString()))));   // unique: two models on one actor (rifle and shotgun) share node names, and a repeated name would reuse the first one's component
			C->SetupAttachment(ParentComp);
			C->SetRelativeLocation(N.PivotCm - ParentPivot);
			C->RegisterComponent();
			Out.Pivots.Add(N.Name, C);
			return C;
		};

		for (const FContactModelNode& N : Def.Nodes)
		{
			USceneComponent* P = EnsurePivot(N);
			if (N.Mesh.IsNone()) { continue; }
			UStaticMesh* Mesh = LoadMesh(Slug, N.Mesh, Def.MeshCount);
			if (!Mesh) { ++Out.MissingMeshes; continue; }
			UStaticMeshComponent* SMC = NewObject<UStaticMeshComponent>(Owner, MakeUniqueObjectName(Owner, UStaticMeshComponent::StaticClass(), FName(*FString::Printf(TEXT("Mesh_%s_%s"), *Slug, *N.Name.ToString()))));
			SMC->SetStaticMesh(Mesh);
			SMC->SetupAttachment(P);
			SMC->SetRelativeLocation(-N.PivotCm); // vertices are baked in the model frame; the pivot sits at N.PivotCm
			SMC->SetCastShadow(bCastShadow);
			SMC->bDisallowNanite = true; // translucent glass + Nanite on handheld weapons has null-AV'd the editor
			SMC->SetCollisionEnabled(Collision == ECollision::None ? ECollisionEnabled::NoCollision : (Collision == ECollision::Query ? ECollisionEnabled::QueryOnly : ECollisionEnabled::QueryAndPhysics));
			SMC->SetCollisionResponseToAllChannels(ECR_Block);
			SMC->SetGenerateOverlapEvents(false);
			if (const EContactSurface Made = SurfaceFor(Slug); Made != EContactSurface::Default)
			{
				SMC->BodyInstance.SetPhysMaterialOverride(ContactMaterials::PhysicalFor(Made));   // what the ground/wall sounds like and stops
			}
			SMC->RegisterComponent();
			EnhanceImportedLook(SMC, Slug, N.Name);
			Out.Meshes.Add(SMC);
			if (Mesh->GetRenderData() && Mesh->GetRenderData()->LODResources.Num() > 0)
			{
				Out.TriangleCount += Mesh->GetRenderData()->LODResources[0].GetNumTriangles();
			}
		}
		return Out;
	}
}
