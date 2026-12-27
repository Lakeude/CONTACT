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

	FString SidecarPath(const FString& Slug)
	{
		return FPaths::ProjectContentDir() / TEXT("Models") / (Slug + TEXT(".parts.json"));
	}

	const FContactModelDef& GetDef(const FString& Slug)
	{
		if (FContactModelDef* Hit = Cache().Find(Slug)) { return *Hit; }
		FContactModelDef Def;
		Def.Slug = Slug;
		FString Text;
		const FString Path = SidecarPath(Slug);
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

	bool HasModel(const FString& Slug)
	{
		if (Slug.IsEmpty()) { return false; }
		// Asked about models that are meant to be missing (a gun whose pack has not been fetched yet), so look for the file
		// before GetDef does and warns about it.
		if (!IFileManager::Get().FileExists(*SidecarPath(Slug))) { return false; }
		const FContactModelDef& Def = GetDef(Slug);
		if (!Def.IsValid()) { return false; }
		// A sidecar with no imported meshes beside it is a half-finished fetch: the model would spawn as nothing at all.
		for (const FContactModelNode& N : Def.Nodes)
		{
			if (!N.Mesh.IsNone()) { return LoadMesh(Slug, N.Mesh, Def.MeshCount) != nullptr; }
		}
		return false;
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
		SMC->SetReceivesDecals(true);

		const FString SlugL = Slug.ToLower();
		const FString NodeL = NodeName.ToString().ToLower();
		// Keep authored PBR (RETROFLESHED Arsenal "rfa-", Poly Haven "ph-", tevy with maps): those ship base colour, normal and ORM maps,
		// and repainting them with MI_Obj_* would throw away the wear and the markings. Only the flat-shaded packs are swapped wholesale.
		// Scope / lens glass is the exception: Interchange imports Arsenal's BLEND glass as opaque, so ADS looks into a solid disc —
		// force those slots onto the translucent MI_Obj_Glass even when the rest of the gun keeps its PBR.
		const bool bVehicle = SlugL.Contains(TEXT("truck")) || SlugL.Contains(TEXT("ambulance")) || SlugL.Contains(TEXT("offroad"))
			|| SlugL.Contains(TEXT("vehicle")) || SlugL.Contains(TEXT("helicopter")) || SlugL.Contains(TEXT("tank"))
			|| SlugL.Contains(TEXT("fighter")) || SlugL.Contains(TEXT("semi"));
		// Only vehicle bodies need to occupy the global Lumen Mesh SDF atlas; skip spinning rotors and small handheld guns.
		const bool bRotor = NodeL.Contains(TEXT("rotor")) || NodeL.Contains(TEXT("blade"));
		SMC->bAffectDistanceFieldLighting = bVehicle && !bRotor;
		if (!bVehicle) { SMC->bAffectDynamicIndirectLighting = false; }
		// Newly imported online vehicles carry real embedded PBR/albedo textures; only swap flat-shaded tevy.dev vehicles.
		const bool bTexturedVehicle = SlugL == TEXT("utility-helicopter") || SlugL == TEXT("light-helicopter") || SlugL == TEXT("military-utility-vehicle") || SlugL == TEXT("pickup-truck");
		const bool bFlatPack = SlugL.Contains(TEXT("mwp-")) || SlugL.StartsWith(TEXT("ph-pump")) || (bVehicle && !bTexturedVehicle);
		const bool bGlassOnly = !bFlatPack;   // authored PBR packs: only force see-through glass/windshield
		const bool bGun = !bVehicle;
		if (!bGun && !bVehicle) { return; }

		if (bVehicle)
		{
			// Prevent offset-pivot multi-part doors/wheels/body from popping out from frustum culling up close.
			SMC->SetBoundsScale(1.65f);
		}

		enum class ESurf : uint8 { GunMetal, Polymer, Rubber, Paint, Glass, Bark, Fabric, Chrome, Emissive, Screen };
		auto Classify = [&](const FString& MatName) -> ESurf
		{
			const FString N = (MatName + TEXT(" ") + NodeL).ToLower();
			if (bVehicle && (N.Contains(TEXT("screen")) || N.Contains(TEXT("mfd")) || N.Contains(TEXT("gauge")))) { return ESurf::Screen; }
			if (bVehicle && (N.Contains(TEXT("lamp")) || N.Contains(TEXT("light_front")) || N.Contains(TEXT("light_rear"))
				|| N.Contains(TEXT("beacon")) || N.Contains(TEXT("strobe")) || N.Contains(TEXT("nav_red"))
				|| N.Contains(TEXT("nav_green")) || N.Contains(TEXT("backlight")) || N.Contains(TEXT("searchlight")))) { return ESurf::Emissive; }
			if (N.Contains(TEXT("mirror"))) { return ESurf::Chrome; }
			// Lens / window glass only — not optic housings (opt_tube / ScopeTube / "optic" mounts), mirrors, or colored nav lights.
			if (bVehicle && (MatName.ToLower() == TEXT("transparentred") || MatName.ToLower() == TEXT("transparentgreen"))) { return ESurf::Emissive; }
			if (N.Contains(TEXT("glass")) || N.Contains(TEXT("lens")) || N.Contains(TEXT("window"))
				|| N.Contains(TEXT("windshield")) || N.Contains(TEXT("windscreen")) || N.Contains(TEXT("canopy"))
				|| (bVehicle && (MatName.ToLower() == TEXT("transparent") || MatName.ToLower() == TEXT("transparentext")))) { return ESurf::Glass; }
			if (N.Contains(TEXT("rubber")) || N.Contains(TEXT("tyre")) || N.Contains(TEXT("tire")) || N.Contains(TEXT("grip"))
				|| N.Contains(TEXT("wheel")) || N.Contains(TEXT("track")) || N.Contains(TEXT("bedliner"))) { return ESurf::Rubber; }
			if (N.Contains(TEXT("leather")) || N.Contains(TEXT("interior")) || N.Contains(TEXT("seat")) || N.Contains(TEXT("fabric"))
				|| N.Contains(TEXT("cabin_trim"))) { return ESurf::Fabric; }
			if (N.Contains(TEXT("wood")) || N.Contains(TEXT("timber")) || N.Contains(TEXT("bark"))) { return ESurf::Bark; }
			if (N.Contains(TEXT("polymer")) || N.Contains(TEXT("plastic")) || N.Contains(TEXT("stock")) || N.Contains(TEXT("handguard"))) { return ESurf::Polymer; }
			if (N.Contains(TEXT("chrome")) || N.Contains(TEXT("rim")) || N.Contains(TEXT("trim")) || N.Contains(TEXT("bright"))
				|| N.Contains(TEXT("steelbright")) || N.Contains(TEXT("brass")) || N.Contains(TEXT("copper"))) { return ESurf::Chrome; }
			if (!MatName.ToLower().Contains(TEXT("metal")) && (N.Contains(TEXT("paint")) || N.Contains(TEXT("body")) || N.Contains(TEXT("chassis")) || N.Contains(TEXT("hull"))
				|| N.Contains(TEXT("cabin")) || N.Contains(TEXT("door")) || N.Contains(TEXT("bed")) || N.Contains(TEXT("panel"))
				|| N.Contains(TEXT("cowling")) || N.Contains(TEXT("skin")) || N.Contains(TEXT("fender")) || N.Contains(TEXT("hood")))) { return ESurf::Paint; }
			if (N.Contains(TEXT("metal")) || N.Contains(TEXT("gun")) || N.Contains(TEXT("steel")) || N.Contains(TEXT("alloy"))
				|| N.Contains(TEXT("iron")) || N.Contains(TEXT("barrel")) || N.Contains(TEXT("bolt")) || N.Contains(TEXT("slide"))
				|| N.Contains(TEXT("receiver")) || N.Contains(TEXT("ember")) || N.Contains(TEXT("bumper"))
				|| N.Contains(TEXT("exhaust")) || N.Contains(TEXT("grille")) || N.Contains(TEXT("blade"))
				|| N.Contains(TEXT("skid")) || N.Contains(TEXT("brake")) || N.Contains(TEXT("caliper"))
				|| N.Contains(TEXT("fittings")) || N.Contains(TEXT("hub"))) { return ESurf::GunMetal; }
			return bGun ? ESurf::GunMetal : ESurf::Paint;
		};

		auto LoadObj = [](const TCHAR* Short) -> UMaterialInterface*
		{
			return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), Short, Short), nullptr, LOAD_NoWarn | LOAD_Quiet);
		};
		auto LoadGlass = []() -> UMaterialInterface*
		{
			// Prefer the translucent master (BuildArt build_obj_glass); fall back to MI if only that exists.
			if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Obj_Glass.M_Obj_Glass"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				return M;
			}
			return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Obj_Glass.MI_Obj_Glass"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		};

		for (int32 i = 0; i < SMC->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Old = SMC->GetMaterial(i);
			const FString MatName = Old ? Old->GetName() : FString();
			const FString MatL = MatName.ToLower();
			ESurf Surf = Classify(MatName);
			const bool bLooksLikeGlass = Surf == ESurf::Glass
				|| NodeL.Contains(TEXT("glass")) || NodeL.Contains(TEXT("lens"))
				|| MatL.Contains(TEXT("glass")) || MatL.Contains(TEXT("lens"));
			if (bGlassOnly && !bLooksLikeGlass && !(bTexturedVehicle && Surf == ESurf::Emissive)) { continue; }   // leave authored PBR alone
			if (bGlassOnly && bLooksLikeGlass) { Surf = ESurf::Glass; }

			const TCHAR* Short = TEXT("Obj_GunMetal");
			FLinearColor Tint(1.f, 1.f, 1.f, 1.f);
			float MetalScale = 1.f;
			float TileCm = 28.f;
			switch (Surf)
			{
			case ESurf::Glass:
				Short = TEXT("Obj_Glass");
				Tint = bVehicle ? FLinearColor(0.24f, 0.34f, 0.38f, 1.f) : FLinearColor(0.55f, 0.68f, 0.78f, 1.f);
				MetalScale = 0.05f; TileCm = 400.f;
				break;
			case ESurf::Screen:
				Short = TEXT("Veh_MFD");
				break;
			case ESurf::Emissive:
				Short = TEXT("Veh_Lamp");
				Tint = (MatL.Contains(TEXT("red")) || MatL.Contains(TEXT("rear")) || MatL.Contains(TEXT("beacon")) || MatL.Contains(TEXT("backlight")))
					? FLinearColor(1.0f, 0.14f, 0.06f, 1.f)
					: MatL.Contains(TEXT("green")) ? FLinearColor(0.14f, 0.95f, 0.28f, 1.f)
					: MatL.Contains(TEXT("amber")) ? FLinearColor(1.0f, 0.62f, 0.10f, 1.f)
					: FLinearColor(1.0f, 0.94f, 0.78f, 1.f);
				break;
			case ESurf::Rubber:
				Short = bVehicle ? TEXT("Veh_Rubber") : TEXT("Obj_Rubber");
				Tint = FLinearColor(0.03f, 0.03f, 0.035f, 1.f);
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
				Short = bVehicle ? (MatL.Contains(TEXT("leather")) ? TEXT("Veh_DashLeather") : TEXT("Veh_SeatFabric")) : TEXT("Obj_Fabric");
				Tint = FLinearColor(0.22f, 0.20f, 0.16f, 1.f);
				MetalScale = 0.f; TileCm = 32.f;
				break;
			case ESurf::Paint:
				Short = TEXT("Obj_Paint");
				Tint = SlugL.Contains(TEXT("ambulance")) ? FLinearColor(0.88f, 0.89f, 0.91f, 1.f)
					: SlugL.Contains(TEXT("pickup")) ? FLinearColor(0.38f, 0.09f, 0.08f, 1.f)
					: SlugL.Contains(TEXT("semi")) ? FLinearColor(0.12f, 0.20f, 0.34f, 1.f)
					: SlugL.Contains(TEXT("offroad")) ? FLinearColor(0.26f, 0.24f, 0.20f, 1.f)
					: SlugL.Contains(TEXT("fighter")) ? FLinearColor(0.42f, 0.45f, 0.42f, 1.f)
					: SlugL.Contains(TEXT("light-helicopter")) ? (MatL.Contains(TEXT("white")) ? FLinearColor(0.86f, 0.88f, 0.90f, 1.f) : FLinearColor(0.10f, 0.16f, 0.26f, 1.f))
					: SlugL.Contains(TEXT("utility-helicopter")) ? FLinearColor(0.095f, 0.11f, 0.095f, 1.f)
					: FLinearColor(0.14f, 0.17f, 0.10f, 1.f);
				MetalScale = 0.24f; TileCm = 64.f;
				break;
			case ESurf::Chrome:
				Short = bVehicle ? TEXT("Veh_Chrome") : TEXT("Obj_GunMetal");
				if (MatL.Contains(TEXT("brass"))) { Tint = FLinearColor(0.72f, 0.55f, 0.22f, 1.f); }
				else if (MatL.Contains(TEXT("copper"))) { Tint = FLinearColor(0.72f, 0.38f, 0.22f, 1.f); }
				else { Tint = FLinearColor(0.88f, 0.89f, 0.91f, 1.f); }
				MetalScale = 1.4f; TileCm = 48.f;
				break;
			case ESurf::GunMetal:
			default:
				Short = bVehicle ? TEXT("Veh_BrushedMetal") : TEXT("Obj_GunMetal");
				Tint = MatL.Contains(TEXT("alloy")) ? FLinearColor(0.32f, 0.33f, 0.35f, 1.f) : FLinearColor(0.24f, 0.25f, 0.27f, 1.f);
				MetalScale = 1.15f; TileCm = 24.f;
				break;
			}

			UMaterialInterface* Parent = nullptr;
			if (Surf == ESurf::Glass) { Parent = LoadGlass(); }
			else if (Surf == ESurf::Emissive) { Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Veh_Lamp.M_Veh_Lamp"), nullptr, LOAD_NoWarn | LOAD_Quiet); }
			else if (bVehicle && Surf == ESurf::Paint) { Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Veh_Body.M_Veh_Body"), nullptr, LOAD_NoWarn | LOAD_Quiet); }
			if (!Parent) { Parent = LoadObj(Short); }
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
			if (Surf != ESurf::Screen && !(bVehicle && (Surf == ESurf::Rubber || Surf == ESurf::Fabric || Surf == ESurf::Chrome || Surf == ESurf::GunMetal)))
			{
				Mid->SetVectorParameterValue(TEXT("Tint"), Tint);
			}
			if (Surf == ESurf::Glass)
			{
				// Near-clear on rifle optics; realistic tinted automotive glass on vehicles (no solid interior shadow).
				Mid->SetScalarParameterValue(TEXT("Opacity"), bVehicle ? 0.22f : 0.03f);
				Mid->SetScalarParameterValue(TEXT("Roughness"), bVehicle ? 0.06f : 0.08f);
				Mid->SetScalarParameterValue(TEXT("Metallic"), 0.f);
				Mid->SetScalarParameterValue(TEXT("Specular"), bVehicle ? 0.85f : 0.65f);
				if (bVehicle && SMC->GetNumMaterials() == 1) { SMC->SetCastShadow(false); }
			}
			else if (Surf == ESurf::Emissive)
			{
				Mid->SetScalarParameterValue(TEXT("EmissiveStrength"), (MatL.Contains(TEXT("front")) || MatL.Contains(TEXT("search"))) ? 6.0f : 3.2f);
			}
			else if (bVehicle && Surf == ESurf::Paint)
			{
				const bool bMatteMil = SlugL.Contains(TEXT("military")) || SlugL.Contains(TEXT("tank")) || SlugL.Contains(TEXT("tracked")) || SlugL.Contains(TEXT("utility-helicopter"));
				// M_Veh_Body multiplies ORM.G (~0.58 avg) by Roughness, so 0.88 yields matte CARC (~0.51) and 0.48 yields satin-gloss (~0.28).
				Mid->SetScalarParameterValue(TEXT("Roughness"), bMatteMil ? 0.88f : 0.48f);
				Mid->SetScalarParameterValue(TEXT("Metallic"), bMatteMil ? 0.18f : 0.42f);
				Mid->SetScalarParameterValue(TEXT("NormalStrength"), bMatteMil ? 0.85f : 0.42f);
			}
			else if (Surf != ESurf::Screen)
			{
				Mid->SetScalarParameterValue(TEXT("MetalScale"), MetalScale);
				Mid->SetScalarParameterValue(TEXT("TileCm"), TileCm);
				Mid->SetScalarParameterValue(TEXT("NormalStrength"), (Surf == ESurf::GunMetal || Surf == ESurf::Chrome) ? 1.3f : 1.05f);
			}
			SMC->SetMaterial(i, Mid);
		}
	}

	/** Parts a model comes with that do not belong on a gun being carried. */
	static bool LeftOut(const FString& Slug, FName Node)
	{
		const FString Name = Node.ToString();
		if (Slug == TEXT("rfa-m24")) { return Name.EndsWith(TEXT("_Ammo_Visible")); }   // a loose round sticking out through the side of the stock
		if (Slug == TEXT("rfa-m249")) { return Name.EndsWith(TEXT("_Ammo_Visible")); }   // belt rounds coming up through the closed cover
		if (Slug == TEXT("rfa-mosin-scoped")) { return Name.EndsWith(TEXT("_Stripper_Clip")) || Name.EndsWith(TEXT("_Ammo_Visible")); }   // a loading clip left standing in the closed action
		return false;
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
			if (Slug == TEXT("rfa-m24") && N.Name.ToString().EndsWith(TEXT("_Bipod")))
			{
				// Modelled folded back under the fore-end, where the support hand goes. Stowed forward under the barrel, as it is carried.
				C->SetRelativeLocation(N.PivotCm - ParentPivot + FVector(0.0, 0.0, -0.6));
				C->SetRelativeRotation(FRotator(157.0, 0.0, 0.0));
			}
			C->RegisterComponent();
			Out.Pivots.Add(N.Name, C);
			return C;
		};

		for (const FContactModelNode& N : Def.Nodes)
		{
			USceneComponent* P = EnsurePivot(N);
			if (N.Mesh.IsNone() || LeftOut(Slug, N.Name)) { continue; }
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
