// CONTACT - CoreGame / development test range

#include "ContactTestRange.h"
#include "ContactSurface.h"
#include "Components/StaticMeshComponent.h"
#include "ContactWeather.h"
#include "ContactTerrain.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	UStaticMesh* LoadCube()
	{
		static TWeakObjectPtr<UStaticMesh> Cached;
		if (!Cached.IsValid())
		{
			Cached = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		}
		return Cached.Get();
	}
}

AContactTestRange::AContactTestRange()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

TArray<FTransform> AContactTestRange::GetSpawnTransforms(const FTransform& RangeTransform)
{
	TArray<FTransform> Out;
	for (int32 i = 0; i < 8; ++i)
	{
		const float Y = (i - 3.5f) * 300.f;
		Out.Add(FTransform(FRotator(0.f, 0.f, 0.f), RangeTransform.TransformPosition(FVector(-300.f, Y, 100.f))));
	}
	return Out;
}

UPhysicalMaterial* AContactTestRange::GetOrCreatePhysicalMaterial(EContactSurface Surface)
{
	if (TObjectPtr<UPhysicalMaterial>* Found = PhysicalMaterials.Find(Surface))
	{
		return Found->Get();
	}
	UPhysicalMaterial* PM = NewObject<UPhysicalMaterial>(this);
	PM->SurfaceType = ContactSurface::ToPhysicalSurface(Surface);
	PM->Friction = 0.8f;
	PM->Restitution = 0.f;
	PhysicalMaterials.Add(Surface, PM);
	return PM;
}

UStaticMeshComponent* AContactTestRange::AddBox(const FName& Name, const FVector& Center, const FVector& Size, const FRotator& Rotation, EContactSurface Surface, const FLinearColor& Color)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, Name);
	C->SetMobility(EComponentMobility::Static);
	C->SetStaticMesh(LoadCube());
	C->SetupAttachment(GetRootComponent());
	C->SetRelativeLocationAndRotation(Center, Rotation);
	C->SetRelativeScale3D(Size / 100.f); // the engine cube is 100 uu
	C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	C->BodyInstance.SetPhysMaterialOverride(GetOrCreatePhysicalMaterial(Surface));
	C->SetCastShadow(true);
	C->RegisterComponent();

	UMaterialInterface* Art = (GetNetMode() != NM_DedicatedServer) ? ContactMaterials::ForSurface(Surface) : nullptr;
	if (Art)
	{
		C->SetMaterial(0, Art);
	}
	else if (BaseMaterial)
	{
		if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMaterial, this))
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			C->SetMaterial(0, MID);
		}
	}
	return C;
}

void AContactTestRange::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	BuildGeometry();
	if (bBuildLighting && GetNetMode() != NM_DedicatedServer)
	{
		BuildLighting();
	}
}

void AContactTestRange::BuildGeometry()
{
	BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	// ---- Ground ----
	AddBox(TEXT("Ground"), FVector(0, 0, -50), FVector(80000, 80000, 100), FRotator::ZeroRotator, EContactSurface::Grass, FLinearColor(0.08f, 0.14f, 0.05f));

	// ---- Surface lane (+X): same footing, different ground ----
	struct FPad { const TCHAR* Name; EContactSurface Surface; FLinearColor Color; };
	const FPad Pads[] =
	{
		{ TEXT("Pad_Concrete"),     EContactSurface::Concrete,     FLinearColor(0.35f, 0.35f, 0.34f) },
		{ TEXT("Pad_Asphalt"),      EContactSurface::Asphalt,      FLinearColor(0.07f, 0.07f, 0.08f) },
		{ TEXT("Pad_Gravel"),       EContactSurface::Gravel,       FLinearColor(0.30f, 0.28f, 0.25f) },
		{ TEXT("Pad_Soil"),         EContactSurface::Soil,         FLinearColor(0.16f, 0.10f, 0.06f) },
		{ TEXT("Pad_Sand"),         EContactSurface::Sand,         FLinearColor(0.55f, 0.46f, 0.28f) },
		{ TEXT("Pad_Mud"),          EContactSurface::Mud,          FLinearColor(0.09f, 0.06f, 0.04f) },
		{ TEXT("Pad_Snow"),         EContactSurface::Snow,         FLinearColor(0.85f, 0.88f, 0.92f) },
		{ TEXT("Pad_ShallowWater"), EContactSurface::ShallowWater, FLinearColor(0.05f, 0.12f, 0.18f) },
	};
	for (int32 i = 0; i < UE_ARRAY_COUNT(Pads); ++i)
	{
		AddBox(Pads[i].Name, FVector(1500.f + 750.f + i * 1600.f, 0, 2), FVector(1500, 1000, 4), FRotator::ZeroRotator, Pads[i].Surface, Pads[i].Color);
	}

	// ---- Slopes (-Y lane): 10, 20, 30, 40 degrees ----
	const float SlopeAngles[] = { 10.f, 20.f, 30.f, 40.f };
	for (int32 i = 0; i < UE_ARRAY_COUNT(SlopeAngles); ++i)
	{
		const float A = FMath::DegreesToRadians(SlopeAngles[i]);
		const float L = 2000.f, T = 40.f;
		const FVector Start(500.f, -1500.f - i * 900.f, 0.f);
		const FVector Center = Start + FVector(0.5f * L * FMath::Cos(A) + 0.5f * T * FMath::Sin(A), 0.f, 0.5f * L * FMath::Sin(A) - 0.5f * T * FMath::Cos(A));
		AddBox(*FString::Printf(TEXT("Slope_%d"), static_cast<int32>(SlopeAngles[i])), Center, FVector(L, 600, T), FRotator(SlopeAngles[i], 0, 0), EContactSurface::Soil, FLinearColor(0.2f, 0.2f, 0.12f));
	}

	// ---- Stairs (+Y lane): 18 cm rise, 30 cm run ----
	for (int32 i = 0; i < 14; ++i)
	{
		const float Rise = 18.f * (i + 1);
		AddBox(*FString::Printf(TEXT("Stair_%d"), i), FVector(500.f + 15.f + i * 30.f, 1800.f, Rise * 0.5f), FVector(30, 220, Rise), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.4f, 0.4f, 0.4f));
	}
	AddBox(TEXT("StairLanding"), FVector(500.f + 14 * 30.f + 150.f, 1800.f, 18.f * 14 * 0.5f), FVector(300, 220, 18.f * 14), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.4f, 0.4f, 0.4f));

	// ---- Step-over walls ----
	const float WallHeights[] = { 40.f, 80.f, 120.f, 160.f };
	for (int32 i = 0; i < UE_ARRAY_COUNT(WallHeights); ++i)
	{
		AddBox(*FString::Printf(TEXT("Wall_%d"), static_cast<int32>(WallHeights[i])), FVector(-800.f - i * 400.f, 0, WallHeights[i] * 0.5f), FVector(30, 400, WallHeights[i]), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.3f, 0.3f, 0.3f));
	}

	// ---- Crawl-under table: underside at 60 cm. Prone passes, kneeling (104 cm) and crouching (124 cm) cannot ----
	AddBox(TEXT("Table_Top"), FVector(-800.f, -1200.f, 70), FVector(500, 300, 20), FRotator::ZeroRotator, EContactSurface::Wood, FLinearColor(0.25f, 0.15f, 0.07f));
	AddBox(TEXT("Table_LegA"), FVector(-800.f, -1075.f, 30), FVector(500, 20, 60), FRotator::ZeroRotator, EContactSurface::Wood, FLinearColor(0.25f, 0.15f, 0.07f));
	AddBox(TEXT("Table_LegB"), FVector(-800.f, -1325.f, 30), FVector(500, 20, 60), FRotator::ZeroRotator, EContactSurface::Wood, FLinearColor(0.25f, 0.15f, 0.07f));

	// ---- Container ----
	AddBox(TEXT("Container"), FVector(3000, 3000, 130), FVector(600, 240, 260), FRotator::ZeroRotator, EContactSurface::Metal, FLinearColor(0.12f, 0.2f, 0.3f));

	// ---- Building with a doorway (interior for exposure/audio work later) ----
	const FVector B(-2500.f, 2500.f, 0.f);
	const float H = 280.f, Wt = 25.f;
	AddBox(TEXT("Bldg_Floor"), B + FVector(0, 0, 5), FVector(1000, 800, 10), FRotator::ZeroRotator, EContactSurface::Wood, FLinearColor(0.2f, 0.14f, 0.08f));
	AddBox(TEXT("Bldg_North"), B + FVector(500.f - Wt * 0.5f, 0, H * 0.5f), FVector(Wt, 800, H), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.5f, 0.48f, 0.44f));
	AddBox(TEXT("Bldg_East"), B + FVector(0, 400.f - Wt * 0.5f, H * 0.5f), FVector(1000, Wt, H), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.5f, 0.48f, 0.44f));
	AddBox(TEXT("Bldg_West"), B + FVector(0, -400.f + Wt * 0.5f, H * 0.5f), FVector(1000, Wt, H), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.5f, 0.48f, 0.44f));
	// South wall (faces the range spawn) split around a 120 x 210 cm door.
	AddBox(TEXT("Bldg_South_A"), B + FVector(-500.f + Wt * 0.5f, -230.f, H * 0.5f), FVector(Wt, 340, H), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.5f, 0.48f, 0.44f));
	AddBox(TEXT("Bldg_South_B"), B + FVector(-500.f + Wt * 0.5f, 230.f, H * 0.5f), FVector(Wt, 340, H), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.5f, 0.48f, 0.44f));
	AddBox(TEXT("Bldg_South_Lintel"), B + FVector(-500.f + Wt * 0.5f, 0, 210.f + (H - 210.f) * 0.5f), FVector(Wt, 120, H - 210.f), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.5f, 0.48f, 0.44f));
	AddBox(TEXT("Bldg_Roof"), B + FVector(0, 0, H + 12.f), FVector(1000, 800, 25), FRotator::ZeroRotator, EContactSurface::Concrete, FLinearColor(0.3f, 0.3f, 0.3f));
}

void AContactTestRange::BuildLighting()
{
	// Sun, sky and fog belong to the weather system: time of day and weather drive them.
	// Only in a running game: spawning in the editor world saved a new weather actor into the map every time it was opened.
	if (UWorld* World = GetWorld(); World && World->IsGameWorld())
	{
		const TActorIterator<AContactWeatherActor> Existing(World);
		if (!Existing)
		{
			World->SpawnActor<AContactWeatherActor>();
		}
	}
}
