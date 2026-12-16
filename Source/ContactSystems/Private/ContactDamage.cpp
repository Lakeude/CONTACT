// CONTACT - ContactSystems: persistent visual damage marks.

#include "ContactDamage.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr TCHAR kHolePath[] = TEXT("/Game/Materials/M_ContactDecalHole.M_ContactDecalHole");
	constexpr TCHAR kScorchPath[] = TEXT("/Game/Materials/M_ContactDecalScorch.M_ContactDecalScorch");
	constexpr TCHAR kEngineDecal[] = TEXT("/Engine/EngineMaterials/DefaultDeferredDecalMaterial.DefaultDeferredDecalMaterial");
}

UContactDamageSubsystem* UContactDamageSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactDamageSubsystem>() : nullptr;
}

bool UContactDamageSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (const UWorld* W = Cast<UWorld>(Outer)) { return W->IsGameWorld(); }
	return false;
}

void UContactDamageSubsystem::Deinitialize()
{
	Clear();
	if (Holder) { Holder->Destroy(); Holder = nullptr; }
	Super::Deinitialize();
}

void UContactDamageSubsystem::Ensure()
{
	if (bReady) { return; }
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { bReady = true; return; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	P.ObjectFlags |= RF_Transient;
	Holder = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	if (Holder)
	{
		USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();
		Holder->SetActorTickEnabled(false);
	}
	Pool.SetNum(MaxMarks);
	bReady = true;
}

UMaterialInterface* UContactDamageSubsystem::MaterialFor(EMark Kind)
{
	if (Kind == EMark::Hole)
	{
		if (!HoleMat)
		{
			HoleMat = LoadObject<UMaterialInterface>(nullptr, kHolePath);
			if (!HoleMat) { HoleMat = LoadObject<UMaterialInterface>(nullptr, kEngineDecal); }
		}
		return HoleMat;
	}
	if (!ScorchMat)
	{
		ScorchMat = LoadObject<UMaterialInterface>(nullptr, kScorchPath);
		if (!ScorchMat) { ScorchMat = LoadObject<UMaterialInterface>(nullptr, kEngineDecal); }
	}
	return ScorchMat;
}

void UContactDamageSubsystem::SpawnMark(EMark Kind, const FVector& Where, const FVector& Normal, float SizeCm, float LifeS)
{
	Ensure();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Holder) { return; }
	UMaterialInterface* Mat = MaterialFor(Kind);
	if (!Mat) { return; }

	FMark* Slot = nullptr;
	for (int32 i = 0; i < Pool.Num(); ++i)
	{
		const int32 Idx = (Cursor + i) % Pool.Num();
		if (!Pool[Idx].bAlive) { Slot = &Pool[Idx]; Cursor = (Idx + 1) % Pool.Num(); break; }
	}
	if (!Slot)
	{
		Slot = &Pool[Cursor];
		Cursor = (Cursor + 1) % Pool.Num();
		if (Slot->bAlive && Slot->Decal)
		{
			Slot->Decal->DestroyComponent();
			Slot->Decal = nullptr;
			Slot->bAlive = false;
			--Live;
		}
	}

	UDecalComponent* D = NewObject<UDecalComponent>(Holder, NAME_None, RF_Transient);
	D->SetupAttachment(Holder->GetRootComponent());
	D->SetDecalMaterial(Mat);
	// Deferred decals project along local −X; Size is (depth, width, height) in cm.
	D->DecalSize = FVector(FMath::Max(6.f, SizeCm * 0.4f), SizeCm, SizeCm);
	D->SetFadeScreenSize(0.0005f);
	D->SetLifeSpan(LifeS);
	const FVector N = Normal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	D->SetWorldLocationAndRotation(Where + N * 1.5f, FRotationMatrix::MakeFromX(-N).Rotator());
	D->RegisterComponent();

	Slot->Decal = D;
	Slot->Age = 0.f;
	Slot->bAlive = true;
	++Live;
}

void UContactDamageSubsystem::BulletMark(const FVector& Where, const FVector& Normal, EContactSurface Surface, float Strength)
{
	float Size = FMath::Lerp(4.f, 11.f, FMath::Clamp(Strength, 0.f, 1.f));
	switch (Surface)
	{
	case EContactSurface::Metal: Size *= 0.85f; break;
	case EContactSurface::Glass: Size *= 1.4f; break;
	case EContactSurface::Wood: Size *= 1.2f; break;
	case EContactSurface::Concrete:
	case EContactSurface::Stone: Size *= 1.1f; break;
	case EContactSurface::Soil:
	case EContactSurface::Sand:
	case EContactSurface::Mud: Size *= 1.5f; break;
	default: break;
	}
	SpawnMark(EMark::Hole, Where, Normal, Size, 240.f);
}

void UContactDamageSubsystem::Scorch(const FVector& Center, float RadiusCm)
{
	Ensure();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	const float R = FMath::Clamp(RadiusCm, 50.f, 1400.f);
	FHitResult Ground;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactScorch), false);
	if (World->LineTraceSingleByChannel(Ground, Center + FVector(0, 0, 120), Center - FVector(0, 0, R * 1.6f), ECC_Visibility, Q))
	{
		SpawnMark(EMark::Scorch, Ground.ImpactPoint, Ground.ImpactNormal, R * 1.15f, 300.f);
	}
	else
	{
		SpawnMark(EMark::Scorch, Center, FVector::UpVector, R, 300.f);
	}
	const int32 Rings = FMath::Clamp(FMath::RoundToInt(R / 160.f), 3, 8);
	for (int32 i = 0; i < Rings; ++i)
	{
		const float Ang = (i + 0.37f) * 2.399963f;
		const FVector Dir(FMath::Cos(Ang), FMath::Sin(Ang), 0.2f);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Center, Center + Dir.GetSafeNormal() * R, ECC_Visibility, Q))
		{
			SpawnMark(EMark::Scorch, Hit.ImpactPoint, Hit.ImpactNormal, FMath::Lerp(R * 0.4f, R * 0.12f, Hit.Time), 260.f);
			SpawnMark(EMark::Hole, Hit.ImpactPoint, Hit.ImpactNormal, FMath::Lerp(18.f, 7.f, Hit.Time), 240.f);
		}
	}
}

void UContactDamageSubsystem::Clear()
{
	for (FMark& M : Pool)
	{
		if (M.Decal) { M.Decal->DestroyComponent(); M.Decal = nullptr; }
		M.bAlive = false;
	}
	Live = 0;
}
