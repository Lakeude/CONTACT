// CONTACT - ContactSystems: procedural PBR textures (written from scratch in code, no downloaded art).
//
// Every material below is synthesised from tileable noise: albedo, tangent-space normal (from a height field) and an
// "ORM" map (R = ambient occlusion, G = roughness, B = metallic). They are good, non-repeating-looking surface detail for a
// simulation, but they are not photographs: close-up they read as clean, stylised-realistic surfaces.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ContactProcTex.generated.h"

namespace ContactProcTex
{
	enum class EKind : uint8
	{
		Grass, Soil, Sand, Gravel, Concrete, Asphalt, Wood, Metal, Rock, Snow, Mud, Plaster, GunMetal, Polymer, Fabric, Rubber, Count
	};

	CONTACTSYSTEMS_API const TCHAR* KindName(EKind Kind);

	struct FMaps
	{
		int32 Size = 0;
		TArray<FColor> Albedo;   // sRGB
		TArray<FColor> Normal;   // tangent space, linear
		TArray<FColor> ORM;      // linear
	};

	/** Fully deterministic for a given (Kind, Size, Seed); tileable in both directions. */
	CONTACTSYSTEMS_API FMaps Generate(EKind Kind, int32 Size, int32 Seed = 1337);

	// Noise primitives (also used by the terrain).
	CONTACTSYSTEMS_API float Perlin(float X, float Y, int32 PeriodX, int32 PeriodY, int32 Seed);
	CONTACTSYSTEMS_API float Fbm(float X, float Y, int32 BasePeriod, int32 Octaves, int32 Seed);
	/** Non-periodic fractal noise in world space (for terrain). Range roughly -1..1. */
	CONTACTSYSTEMS_API float WorldFbm(double X, double Y, int32 Octaves, int32 Seed);
}

UCLASS()
class CONTACTSYSTEMS_API UContactProcTexLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Editor only: generates /Game/Textures/T_<Kind>_{BC,N,ORM} for every material and saves them. */
	UFUNCTION(BlueprintCallable, Category = "Contact")
	static int32 GenerateAllTextureAssets(int32 Size = 1024);
};
