// CONTACT - ContactSystems: persistent visual damage on the world (bullet holes, blast scorch, blood).
//
// Cosmetic only: every machine that hears a shot or sees a blast marker draws the marks. They are pooled deferred
// decals so they project onto terrain, vehicles, buildings and any other mesh that receives decals.
// Blood puddles are multi-lobe organic decals that grow over time (not square mesh planes).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tickable.h"
#include "ContactTypes.h"
#include "ContactDamage.generated.h"

UCLASS()
class CONTACTSYSTEMS_API UContactDamageSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UContactDamageSubsystem* Get(const UWorld* World);
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UContactDamageSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate() && BloodPuddles.Num() > 0; }

	/** A bullet or pellet striking a surface. Strength 0..1 scales size. */
	void BulletMark(const FVector& Where, const FVector& Normal, EContactSurface Surface, float Strength = 0.7f);
	/** A blood smear / drip stain on a surface. Stays for the whole match. Strength 0..1 scales size. */
	void BloodSmear(const FVector& Where, const FVector& Normal, float Strength = 0.7f);
	/** Continuous blood trail line for a bleeding actor (breaks into scattered puddles/drops when moving very fast). */
	void BloodTrail(uint32 SourceId, const FVector& BodyWorld, float SpeedCmS, float Bleed01, float Dt);
	/** Legacy puddle entrypoint (kept for API compatibility; emits a thin smear/drip instead of a big puddle). */
	void BloodPuddle(const FVector& Where, float AmountCm, const FVector& PreferNormal = FVector::UpVector);
	/** A blast scar on the ground / walls around Center. */
	void Scorch(const FVector& Center, float RadiusCm);
	/** Clears every mark (tests). */
	void Clear();
	int32 NumMarks() const { return Live + BloodMarks.Num(); }
	int32 NumBloodPuddles() const { return BloodPuddles.Num(); }

private:
	enum class EMark : uint8 { Hole, Scorch, Blood, BloodLine };

	struct FMark
	{
		TObjectPtr<class UDecalComponent> Decal;
		float Age = 0.f;
		bool bAlive = false;
		bool bPermanent = false;   // blood: never recycled until Clear / match end
	};

	struct FBloodLobe
	{
		FVector Offset = FVector::ZeroVector;   // world offset from puddle centre (on the surface plane)
		float RadiusScale = 1.f;
		float RollDeg = 0.f;
		TObjectPtr<class UDecalComponent> Decal;
	};

	struct FBloodPuddle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		float Volume = 0.f;
		float TargetRadiusCm = 0.f;
		float ShownRadiusCm = 0.f;
		float Seed = 0.f;
		int32 BuiltLobes = 0;
		TArray<FBloodLobe> Lobes;
	};

	void Ensure();
	void SpawnMark(EMark Kind, const FVector& Where, const FVector& Normal, float SizeCm, float LifeS, float LengthScale = 1.f, const FVector* AlongWorld = nullptr);
	UMaterialInterface* MaterialFor(EMark Kind);
	void RefreshPuddle(FBloodPuddle& P);
	void EnsureLobes(FBloodPuddle& P);
	static FVector SurfaceAxes(const FVector& N, FVector& OutT, FVector& OutB);

	struct FBloodTrailState
	{
		FVector LastPos = FVector::ZeroVector;
		FVector LastJitterPos = FVector::ZeroVector;
		FVector TricklePos = FVector::ZeroVector;
		double LastTimeS = -10.0;
		float StillTimeS = 0.f;
		float TrickleAccumCm = 0.f;
		float TrickleLengthCm = 0.f;
		uint32 StepIdx = 0;
		bool bValid = false;
	};

	UPROPERTY() TObjectPtr<AActor> Holder;
	UPROPERTY() TObjectPtr<UMaterialInterface> HoleMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> ScorchMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> BloodMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> BloodLineMat;
	TArray<FMark> Pool;
	/** Match-persistent blood decals (lines & splatters); never recycled until Clear(). */
	TArray<TObjectPtr<class UDecalComponent>> BloodMarks;
	TArray<FBloodPuddle> BloodPuddles;
	TMap<uint32, FBloodTrailState> BloodTrails;
	int32 Cursor = 0;
	int32 Live = 0;
	bool bReady = false;
	bool bLoggedMissingBloodMat = false;
	static constexpr int32 MaxMarks = 768;
	static int32 MaxBloodPuddlesBudget();
	static constexpr int32 MaxLobesPerPuddle = 4;
};
