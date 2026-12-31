// CONTACT - ContactSystems: rain and snow

#include "ContactPrecipitation.h"
#include "ContactWeather.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace ContactPrecip
{
	float IntensityFor(const FContactEnvironment& Env)
	{
		// 4 mm/h (steady rain) reads as a clear, moderate fall; 18 mm/h (storm) as a downpour.
		return FMath::Clamp(FMath::Pow(FMath::Max(Env.PrecipitationMmPerHour, 0.f) / 14.f, 0.55f), 0.f, 1.f);
	}

	EKind KindFor(const FContactEnvironment& Env)
	{
		if (IntensityFor(Env) < 0.04f) { return EKind::None; }
		return Env.TemperatureC <= 1.5f ? EKind::Snow : EKind::Rain;
	}

	float FallSpeedCmS(EKind Kind) { return Kind == EKind::Snow ? 120.f : 900.f; }

	FVector DriftCmS(EKind Kind, const FContactEnvironment& Env)
	{
		const FVector W(Env.WindMS.X * 100.f, Env.WindMS.Y * 100.f, 0.f);
		return W * (Kind == EKind::Snow ? 0.9f : 0.45f);
	}
}

static TAutoConsoleVariable<int32> CVarPrecipDebug(TEXT("contact.PrecipDebug"), 0, TEXT("1 = draw precipitation fully opaque and very bright (to see where it is)."), ECVF_Default);

namespace
{
	constexpr const TCHAR* kPrecipMaterial = TEXT("/Game/Materials/M_ContactPrecip.M_ContactPrecip");
	constexpr int32 kRainCount = 9000;
	constexpr int32 kSnowCount = 16000;
}

UContactPrecipitationComponent::UContactPrecipitationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCastShadow(false);
	bAffectDynamicIndirectLighting = false;
	bAffectDistanceFieldLighting = false;
	bReceivesDecals = false;
	bUseAsOccluder = false;
	bNeverDistanceCull = true;
	SetCanEverAffectNavigation(false);
	// The material moves every instance (wrapping it around the camera), so the CPU-side bounds must be generous.
	BoundsScale = 3.f;
	SetMobility(EComponentMobility::Movable);
}

void UContactPrecipitationComponent::Build(ContactPrecip::EKind InKind)
{
	if (InKind == ContactPrecip::EKind::None) { return; }
	Kind = InKind;
	ClearInstances();
	const bool bSnow = Kind == ContactPrecip::EKind::Snow;
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		SetStaticMesh(Mesh);
	}
	// Rain: a 0.6 cm wide, 60 cm long streak. Snow: a 10 cm cube that the material shrinks to a flake about a pixel and a half across (a 1 cm instance is culled as sub-pixel before its vertex offset runs).
	const FVector Scale = bSnow ? FVector(0.1f) : FVector(0.006f, 0.006f, 0.6f);
	FRandomStream Random(bSnow ? 7001 : 4001);
	const int32 Count = bSnow ? kSnowCount : kRainCount;
	// Each instance's rest position is also stored as custom data: the material needs it to move the instance (see M_ContactPrecip).
	NumCustomDataFloats = 3;
	TArray<FTransform> Instances;
	Instances.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector P(Random.FRandRange(-kHalfBoxCm, kHalfBoxCm), Random.FRandRange(-kHalfBoxCm, kHalfBoxCm), Random.FRandRange(-kHalfBoxCm, kHalfBoxCm));
		Instances.Add(FTransform(FRotator::ZeroRotator, P, Scale));
	}
	AddInstances(Instances, false);
	for (int32 i = 0; i < Instances.Num(); ++i)
	{
		const FVector P = Instances[i].GetLocation();
		const float Data[3] = { static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z) };
		SetCustomData(i, MakeArrayView(Data, 3), false);
	}
	MarkRenderStateDirty();
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, kPrecipMaterial, nullptr, LOAD_NoWarn))
	{
		Material = UMaterialInstanceDynamic::Create(Base, this);
		SetMaterial(0, Material);
	}
	UE_LOG(LogTemp, Display, TEXT("CONTACT: %s built %s pool: %d instances, material %s"), *GetOwner()->GetName(), bSnow ? TEXT("snow") : TEXT("rain"), GetInstanceCount(), Material ? *Material->GetBaseMaterial()->GetName() : TEXT("(none: M_ContactPrecip missing)"));
}

void UContactPrecipitationComponent::Update(const FVector& CameraLocation, const FContactEnvironment& Env)
{
	SetWorldLocation(CameraLocation);
	const ContactPrecip::EKind Wanted = ContactPrecip::KindFor(Env);
	// The pool for this kind only shows while this kind is falling.
	Intensity = (Wanted == Kind) ? ContactPrecip::IntensityFor(Env) : 0.f;
	SetVisibility(Intensity > 0.01f);
	if (Material)
	{
		Material->SetScalarParameterValue(TEXT("Intensity"), Intensity);
		// Unlit, so it must be dimmed with the daylight or rain would glow at night.
		const float Daylight = FMath::Clamp(Env.SunElevationDeg / 12.f, 0.f, 1.f);
		// Raindrops are transparent and only catch light from the sky, so streaks stay faint and slightly darker than the background haze.
		Material->SetScalarParameterValue(TEXT("Brightness"), Kind == ContactPrecip::EKind::Snow
			? FMath::Lerp(0.12f, 3.2f, Daylight) * FMath::Lerp(1.f, 0.55f, Env.CloudCover)
			: FMath::Lerp(0.06f, 1.1f, Daylight) * FMath::Lerp(1.f, 0.7f, Env.CloudCover));
		Material->SetScalarParameterValue(TEXT("Alpha"), Kind == ContactPrecip::EKind::Snow ? 1.f : 0.18f);
		if (CVarPrecipDebug.GetValueOnGameThread() != 0 || FParse::Param(FCommandLine::Get(), TEXT("ContactPrecipDebug")))
		{
			Material->SetScalarParameterValue(TEXT("Alpha"), 10.f);
			Material->SetScalarParameterValue(TEXT("Brightness"), 40.f);
		}
		Material->SetScalarParameterValue(TEXT("FallCmS"), ContactPrecip::FallSpeedCmS(Kind));
		Material->SetScalarParameterValue(TEXT("HalfBoxCm"), kHalfBoxCm);
		Material->SetScalarParameterValue(TEXT("MeshWidthCm"), Kind == ContactPrecip::EKind::Snow ? 10.f : 0.6f);
		Material->SetScalarParameterValue(TEXT("Flutter"), Kind == ContactPrecip::EKind::Snow ? 1.f : 0.f);
		const FVector Drift = ContactPrecip::DriftCmS(Kind, Env);
		Material->SetVectorParameterValue(TEXT("DriftCmS"), FLinearColor(Drift.X, Drift.Y, 0.f, 0.f));
		Material->SetVectorParameterValue(TEXT("CameraPos"), FLinearColor(CameraLocation.X, CameraLocation.Y, CameraLocation.Z, 0.f));
	}
}