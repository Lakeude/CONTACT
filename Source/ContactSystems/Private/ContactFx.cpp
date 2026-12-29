// CONTACT - ContactSystems: particles and spent cartridge cases (see ContactFx.h).

#include "ContactFx.h"
#include "ContactDamage.h"
#include "ContactLog.h"
#include "ContactWeather.h"
#include "ContactSurface.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	TAutoConsoleVariable<int32> CVarFxQuality(TEXT("contact.fx.quality"), 2, TEXT("Effects quality 0 (low) .. 3 (ultra): how many particles dust, smoke, fire and sparks make."), ECVF_Default);

	TAutoConsoleVariable<int32> CVarTracers(TEXT("contact.tracers"), 1, TEXT("Rounds drawn in flight on this machine: 0 none, 1 the tracer rounds a weapon is loaded with, 2 every round."), ECVF_Default);

	constexpr int32 kTracerPool = 64;
	constexpr int32 kAlphaPool = 1200;
	constexpr int32 kAddPool = 500;
	constexpr int32 kCasingPool = 96;
	constexpr TCHAR kParticleMaterial[] = TEXT("/Game/Materials/M_ContactParticle.M_ContactParticle");
	constexpr TCHAR kParticleAddMaterial[] = TEXT("/Game/Materials/M_ContactParticleAdd.M_ContactParticleAdd");

	FVector RandomUnit(FRandomStream& R) { return R.VRand(); }
	float Rf(FRandomStream& R, float A, float B) { return R.FRandRange(A, B); }
}

// -------------------------------------------------------------------------------------------------------------------- helpers
int32 ContactFx::Quality() { return FMath::Clamp(CVarFxQuality.GetValueOnAnyThread(), 0, 3); }

int32 ContactFx::TracerMode() { return FMath::Clamp(CVarTracers.GetValueOnAnyThread(), 0, 2); }

FVector ContactFx::FTracer::At(float T) const
{
	const float X = FMath::Clamp(T, 0.f, Flight);
	return FMath::Lerp(From, To, X / FMath::Max(Flight, 1e-4f)) + FVector(0.0, 0.0, 0.5 * 980.665 * X * (Flight - X));
}

int32 ContactFx::Scaled(int32 N)
{
	if (N <= 0) { return 0; }
	static const float Mult[4] = { 0.25f, 0.55f, 1.f, 1.5f };
	return FMath::Max(1, FMath::RoundToInt(N * Mult[Quality()]));
}

FLinearColor ContactFx::DustColour(EContactSurface Surface, float Wetness)
{
	const float Dry = 1.f - FMath::Clamp(Wetness, 0.f, 1.f) * 0.85f;   // wet ground throws little
	FLinearColor C(0.42f, 0.36f, 0.28f, 0.0f);
	switch (Surface)
	{
	case EContactSurface::Sand:     C = FLinearColor(0.62f, 0.52f, 0.34f, 0.55f); break;
	case EContactSurface::Soil:     C = FLinearColor(0.38f, 0.30f, 0.22f, 0.50f); break;
	case EContactSurface::Grass:    C = FLinearColor(0.36f, 0.33f, 0.24f, 0.30f); break;
	case EContactSurface::Gravel:   C = FLinearColor(0.50f, 0.47f, 0.42f, 0.42f); break;
	case EContactSurface::Stone:    C = FLinearColor(0.50f, 0.49f, 0.46f, 0.30f); break;
	case EContactSurface::Mud:      C = FLinearColor(0.24f, 0.19f, 0.14f, 0.12f); break;
	case EContactSurface::Snow:     C = FLinearColor(0.88f, 0.92f, 0.98f, 0.60f); break;
	case EContactSurface::Concrete: C = FLinearColor(0.58f, 0.58f, 0.56f, 0.20f); break;
	case EContactSurface::Asphalt:  C = FLinearColor(0.34f, 0.34f, 0.33f, 0.14f); break;
	case EContactSurface::ShallowWater: C = FLinearColor(0.80f, 0.86f, 0.90f, 0.30f); break;   // spray
	case EContactSurface::Wood:     C = FLinearColor(0.42f, 0.34f, 0.24f, 0.18f); break;
	default: C.A = 0.16f; break;
	}
	if (Surface != EContactSurface::ShallowWater && Surface != EContactSurface::Snow) { C.A *= Dry; }
	return C;
}

// -------------------------------------------------------------------------------------------------------------------- the subsystem
UContactFxSubsystem* UContactFxSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactFxSubsystem>() : nullptr;
}

bool UContactFxSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UContactFxSubsystem::Deinitialize()
{
	Holder = nullptr; AlphaComp = nullptr; AdditiveComp = nullptr; TracerComp = nullptr;
	CasingRifleComp = nullptr; CasingPistolComp = nullptr; CasingShotgunComp = nullptr;
	bRenderingReady = false;
	Super::Deinitialize();
}

void UContactFxSubsystem::Clear()
{
	for (ContactFx::FParticle& P : Alpha) { P.bAlive = false; }
	for (ContactFx::FParticle& P : Additive) { P.bAlive = false; }
	for (FCasing& C : Casings) { C.bAlive = false; }
	for (ContactFx::FTracer& T : Tracers) { T.bAlive = false; }
	AlphaLive = AdditiveLive = 0;
}

int32 UContactFxSubsystem::NumCasings() const { int32 N = 0; for (const FCasing& C : Casings) { N += C.bAlive ? 1 : 0; } return N; }
int32 UContactFxSubsystem::NumCasingsAtRest() const { int32 N = 0; for (const FCasing& C : Casings) { N += (C.bAlive && C.bAtRest) ? 1 : 0; } return N; }

bool UContactFxSubsystem::GetCasingExtents(float& OutMinZ, float& OutMaxZ) const
{
	bool bAny = false; OutMinZ = 1e9f; OutMaxZ = -1e9f;
	for (const FCasing& C : Casings)
	{
		if (!C.bAlive) { continue; }
		bAny = true; OutMinZ = FMath::Min(OutMinZ, static_cast<float>(C.Pos.Z)); OutMaxZ = FMath::Max(OutMaxZ, static_cast<float>(C.Pos.Z));
	}
	return bAny;
}

void UContactFxSubsystem::EnsureRendering()
{
	if (bRenderingReady) { return; }
	UWorld* World = GetWorld();
	if (!World) { return; }
	bRenderingReady = true;
	Alpha.SetNum(kAlphaPool); Additive.SetNum(kAddPool); Casings.SetNum(kCasingPool); Tracers.SetNum(kTracerPool);

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Holder = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!Holder) { return; }
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	Holder->SetActorEnableCollision(false);

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	auto Make = [this, Root](const TCHAR* Name, UStaticMesh* Mesh, int32 Count, int32 CustomFloats) -> UInstancedStaticMeshComponent*
	{
		if (!Mesh) { return nullptr; }
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Holder, Name);
		C->SetStaticMesh(Mesh);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->bAffectDynamicIndirectLighting = false;
		C->bAffectDistanceFieldLighting = false;
		C->bReceivesDecals = false;
		C->bUseAsOccluder = false;
		C->bNeverDistanceCull = true;
		C->SetCanEverAffectNavigation(false);
		C->NumCustomDataFloats = CustomFloats;
		C->SetupAttachment(Root);
		C->RegisterComponent();
		TArray<FTransform> Init;
		Init.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Count);
		C->AddInstances(Init, false, true);
		return C;
	};
	AlphaComp = Make(TEXT("Alpha"), Plane, kAlphaPool, 4);
	AdditiveComp = Make(TEXT("Additive"), Plane, kAddPool, 4);
	TracerComp = Make(TEXT("Tracers"), Plane, kTracerPool * 2, 4);   // two each: the streak, and the glowing base seen from behind
	// Imported CC0 cartridges (Flat Ammunition); cylinder fallback if the import has not been run yet.
	UStaticMesh* RifleMesh = LoadCasingMesh(ContactFx::ECasing::Rifle);
	UStaticMesh* PistolMesh = LoadCasingMesh(ContactFx::ECasing::Pistol);
	UStaticMesh* ShotgunMesh = LoadCasingMesh(ContactFx::ECasing::Shotgun);
	CasingRifleComp = Make(TEXT("CasingsRifle"), RifleMesh ? RifleMesh : Cylinder, kCasingPool, 0);
	CasingPistolComp = Make(TEXT("CasingsPistol"), PistolMesh ? PistolMesh : Cylinder, kCasingPool, 0);
	CasingShotgunComp = Make(TEXT("CasingsShotgun"), ShotgunMesh ? ShotgunMesh : Cylinder, kCasingPool, 0);
	if (CasingRifleComp) { CasingRifleComp->SetCastShadow(true); }
	if (CasingPistolComp) { CasingPistolComp->SetCastShadow(true); }
	if (CasingShotgunComp) { CasingShotgunComp->SetCastShadow(true); }
	bCasingRifleImported = RifleMesh != nullptr;
	bCasingPistolImported = PistolMesh != nullptr;
	bCasingShotgunImported = ShotgunMesh != nullptr;
	if (AlphaComp)
	{
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, kParticleMaterial, nullptr, LOAD_NoWarn)) { AlphaMaterial = UMaterialInstanceDynamic::Create(M, this); AlphaComp->SetMaterial(0, AlphaMaterial); }
		else
		{
			AlphaComp->SetVisibility(false);   // no material (not built on this machine): do not draw white squares
			UE_LOG(LogContact, Error, TEXT("CONTACT materials gate: M_ContactParticle missing — run Tools/Editor/BuildFx.py (dust/blood mist disabled)."));
		}
	}
	if (AdditiveComp)
	{
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, kParticleAddMaterial, nullptr, LOAD_NoWarn)) { AdditiveMaterial = UMaterialInstanceDynamic::Create(M, this); AdditiveComp->SetMaterial(0, AdditiveMaterial); if (TracerComp) { TracerComp->SetMaterial(0, AdditiveMaterial); } }
		else
		{
			AdditiveComp->SetVisibility(false);
			if (TracerComp) { TracerComp->SetVisibility(false); }
			UE_LOG(LogContact, Error, TEXT("CONTACT materials gate: M_ContactParticleAdd missing — run Tools/Editor/BuildFx.py (muzzle/sparks disabled)."));
		}
	}
	auto BrassFallback = [this](UInstancedStaticMeshComponent* Comp, bool bImported)
	{
		if (!Comp || bImported) { return; }
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), nullptr, LOAD_NoWarn))
		{
			UMaterialInstanceDynamic* Dyn = UMaterialInstanceDynamic::Create(M, this);
			Dyn->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.72f, 0.52f, 0.18f, 1.f));
			Comp->SetMaterial(0, Dyn);
		}
	};
	BrassFallback(CasingRifleComp, RifleMesh != nullptr);
	BrassFallback(CasingPistolComp, PistolMesh != nullptr);
	BrassFallback(CasingShotgunComp, ShotgunMesh != nullptr);
}

UStaticMesh* UContactFxSubsystem::LoadCasingMesh(ContactFx::ECasing Kind) const
{
	// Stable paths written by Tools/Editor/ImportCasings.py (CC0 Flat Ammunition loose rounds).
	const TCHAR* Path =
		Kind == ContactFx::ECasing::Pistol ? TEXT("/Game/Imported/Casings/SM_CasingPistol.SM_CasingPistol") :
		Kind == ContactFx::ECasing::Shotgun ? TEXT("/Game/Imported/Casings/SM_CasingShotgun.SM_CasingShotgun") :
		TEXT("/Game/Imported/Casings/SM_CasingRifle.SM_CasingRifle");
	return LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn);
}

ContactFx::FParticle& UContactFxSubsystem::Take(TArray<ContactFx::FParticle>& Pool, int32& Cursor)
{
	// Oldest first: a full pool recycles from where it last wrote, so a burst never fails to appear (it takes the place of the longest-lived).
	Cursor = (Cursor + 1) % FMath::Max(1, Pool.Num());
	return Pool[Cursor];
}

void UContactFxSubsystem::Emit(const ContactFx::FParticle& P, bool bAdditive)
{
	EnsureRendering();
	TArray<ContactFx::FParticle>& Pool = bAdditive ? Additive : Alpha;
	if (Pool.Num() == 0) { return; }
	ContactFx::FParticle& Slot = Take(Pool, bAdditive ? AdditiveCursor : AlphaCursor);
	Slot = P;
	Slot.bAlive = true;
	Slot.Age = 0.f;
	Slot.Life = FMath::Max(P.Life, 0.02f);
}

// -------------------------------------------------------------------------------------------------------------------- effects
void UContactFxSubsystem::Smoke(const FVector& Where, const FVector& Velocity, float SizeCm, float LifeS, const FLinearColor& Colour, float AlphaPeak)
{
	ContactFx::FParticle P;
	P.Pos = Where; P.Vel = Velocity; P.Life = LifeS; P.Size0 = SizeCm * 0.45f; P.Size1 = SizeCm * 1.5f;
	P.Roll = Rf(Random, 0.f, 360.f); P.RollRate = Rf(Random, -25.f, 25.f);
	P.Colour0 = Colour; P.Colour1 = Colour * 0.85f; P.Alpha = AlphaPeak; P.Drag = 1.1f; P.Rise = 30.f; P.Wind = 0.7f;
	Emit(P, false);
}

void UContactFxSubsystem::Dust(const FVector& Where, const FVector& Normal, float Strength, const FLinearColor& Tint)
{
	if (Tint.A <= 0.01f) { return; }
	const float S = FMath::Clamp(Strength, 0.f, 1.5f);
	const int32 N = ContactFx::Scaled(FMath::RoundToInt(6.f * S) + 1);
	for (int32 i = 0; i < N; ++i)
	{
		ContactFx::FParticle P;
		const FVector Side = (RandomUnit(Random) - Normal * FVector::DotProduct(RandomUnit(Random), Normal)).GetSafeNormal();
		P.Pos = Where + Normal * 4.f + Side * Rf(Random, 0.f, 25.f * S);
		P.Vel = Normal * Rf(Random, 80.f, 220.f) * S + Side * Rf(Random, 60.f, 260.f) * S;
		P.Life = Rf(Random, 0.9f, 1.8f);
		P.Size0 = Rf(Random, 14.f, 24.f); P.Size1 = Rf(Random, 70.f, 120.f) * (0.5f + 0.5f * S);
		P.Roll = Rf(Random, 0.f, 360.f); P.RollRate = Rf(Random, -40.f, 40.f);
		P.Colour0 = FLinearColor(Tint.R, Tint.G, Tint.B); P.Colour1 = FLinearColor(Tint.R, Tint.G, Tint.B) * 0.9f;
		P.Alpha = Tint.A * Rf(Random, 0.7f, 1.f);
		P.Drag = 2.4f; P.Rise = 18.f; P.Wind = 0.8f;
		Emit(P, false);
	}
}

void UContactFxSubsystem::Sparks(const FVector& Where, const FVector& Normal, int32 Count, float Speed)
{
	const int32 N = ContactFx::Scaled(Count);
	for (int32 i = 0; i < N; ++i)
	{
		ContactFx::FParticle P;
		const FVector Dir = (Normal + RandomUnit(Random) * 0.8f).GetSafeNormal();
		P.Pos = Where; P.Vel = Dir * Rf(Random, 0.4f, 1.f) * Speed;
		P.Life = Rf(Random, 0.12f, 0.4f);
		P.Size0 = Rf(Random, 1.4f, 2.8f); P.Size1 = 0.5f;
		P.Colour0 = FLinearColor(1.f, 0.78f, 0.35f); P.Colour1 = FLinearColor(1.f, 0.35f, 0.08f);
		P.Alpha = 1.f; P.Drag = 0.6f; P.Rise = -980.f; P.Wind = 0.f;
		Emit(P, true);
	}
}

void UContactFxSubsystem::MuzzleFlash(const FVector& Where, const FVector& Dir, float Scale)
{
	const FVector D = Dir.GetSafeNormal();
	const float S = FMath::Clamp(Scale, 0.2f, 3.f);
	{
		ContactFx::FParticle Core;   // the flash itself: bright, a few hundredths of a second
		Core.Pos = Where + D * 4.f * S; Core.Vel = D * 400.f; Core.Life = 0.05f;
		Core.Size0 = 8.f * S; Core.Size1 = 13.f * S; Core.Colour0 = FLinearColor(1.f, 0.88f, 0.55f); Core.Colour1 = FLinearColor(1.f, 0.55f, 0.18f);
		Core.Alpha = 1.f; Core.Drag = 2.f; Core.Wind = 0.f; Core.Roll = Rf(Random, 0.f, 360.f);
		Emit(Core, true);
		for (int32 i = 0; i < ContactFx::Scaled(3); ++i)   // the blast streaming ahead of it
		{
			ContactFx::FParticle Jet = Core;
			Jet.Pos = Where + D * (14.f + 14.f * i) * S; Jet.Vel = D * Rf(Random, 800.f, 1400.f) * S; Jet.Life = 0.04f + 0.01f * i;
			Jet.Size0 = (6.f - 1.f * i) * S; Jet.Size1 = (9.f - 1.5f * i) * S; Jet.Alpha = 0.6f - 0.15f * i; Jet.Roll = Rf(Random, 0.f, 360.f);
			Emit(Jet, true);
		}
	}
	// Gas: a grey puff that hangs and drifts.
	for (int32 i = 0; i < ContactFx::Scaled(2); ++i)
	{
		ContactFx::FParticle G;
		G.Pos = Where + D * Rf(Random, 6.f, 20.f); G.Vel = D * Rf(Random, 120.f, 320.f) * S + RandomUnit(Random) * 30.f;
		G.Life = Rf(Random, 0.5f, 1.0f); G.Size0 = 4.f * S; G.Size1 = Rf(Random, 14.f, 26.f) * S;
		G.Colour0 = FLinearColor(0.62f, 0.60f, 0.57f); G.Colour1 = FLinearColor(0.5f, 0.5f, 0.5f);
		G.Alpha = 0.14f; G.Drag = 3.0f; G.Rise = 20.f; G.Wind = 0.6f; G.RollRate = Rf(Random, -30.f, 30.f);
		Emit(G, false);
	}
	Sparks(Where + D * 8.f, D, 4, 700.f * S);
}

void UContactFxSubsystem::Explosion(const FVector& Where, float RadiusCm)
{
	const float R = FMath::Max(RadiusCm, 60.f);
	{
		ContactFx::FParticle Flash;   // the first instant: one huge white-yellow flash
		Flash.Pos = Where + FVector(0, 0, R * 0.2f); Flash.Life = 0.16f; Flash.Size0 = R * 1.2f; Flash.Size1 = R * 2.6f;
		Flash.Colour0 = FLinearColor(1.f, 0.9f, 0.6f); Flash.Colour1 = FLinearColor(1.f, 0.5f, 0.12f); Flash.Alpha = 1.f; Flash.Drag = 1.f; Flash.Wind = 0.f;
		Emit(Flash, true);
	}
	for (int32 i = 0, N = ContactFx::Scaled(16); i < N; ++i)   // the fireball
	{
		ContactFx::FParticle F;
		F.Pos = Where + RandomUnit(Random) * R * 0.25f + FVector(0, 0, R * 0.15f);
		F.Vel = (RandomUnit(Random) + FVector(0, 0, 0.5f)) * Rf(Random, 0.5f, 1.4f) * R;
		F.Life = Rf(Random, 0.35f, 0.85f); F.Size0 = R * 0.5f; F.Size1 = R * Rf(Random, 0.9f, 1.4f);
		F.Colour0 = FLinearColor(1.f, 0.75f, 0.3f); F.Colour1 = FLinearColor(0.7f, 0.18f, 0.03f);
		F.Alpha = 0.85f; F.Drag = 2.2f; F.Rise = 260.f; F.Wind = 0.2f; F.RollRate = Rf(Random, -90.f, 90.f);
		Emit(F, true);
	}
	for (int32 i = 0, N = ContactFx::Scaled(22); i < N; ++i)   // the smoke column, dark, rising for seconds
	{
		ContactFx::FParticle S;
		S.Pos = Where + RandomUnit(Random) * R * 0.3f; S.Vel = FVector(Rf(Random, -1.f, 1.f) * R * 0.4f, Rf(Random, -1.f, 1.f) * R * 0.4f, Rf(Random, 0.5f, 1.6f) * R);
		S.Life = Rf(Random, 3.5f, 7.f); S.Size0 = R * 0.5f; S.Size1 = R * Rf(Random, 1.6f, 2.6f);
		const float G = Rf(Random, 0.03f, 0.10f);
		S.Colour0 = FLinearColor(G, G * 0.95f, G * 0.9f); S.Colour1 = FLinearColor(G + 0.09f, G + 0.085f, G + 0.08f);
		S.Alpha = 0.75f; S.Drag = 1.3f; S.Rise = 90.f; S.Wind = 0.9f; S.RollRate = Rf(Random, -20.f, 20.f);
		Emit(S, false);
	}
	Sparks(Where + FVector(0, 0, R * 0.2f), FVector::UpVector, 30, R * 3.5f);
	// A ground shock: dust thrown out in a ring.
	for (int32 i = 0, N = ContactFx::Scaled(14); i < N; ++i)
	{
		const float A = 2.f * PI * i / FMath::Max(N, 1) + Rf(Random, 0.f, 0.4f);
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
		ContactFx::FParticle D;
		D.Pos = Where + Dir * R * 0.3f; D.Vel = Dir * R * Rf(Random, 2.0f, 3.2f) + FVector(0, 0, 60.f);
		D.Life = Rf(Random, 1.4f, 2.6f); D.Size0 = R * 0.3f; D.Size1 = R * 1.1f;
		D.Colour0 = FLinearColor(0.45f, 0.40f, 0.33f); D.Colour1 = FLinearColor(0.5f, 0.46f, 0.4f);
		D.Alpha = 0.4f; D.Drag = 2.8f; D.Rise = 15.f; D.Wind = 0.8f;
		Emit(D, false);
	}
}

void UContactFxSubsystem::Burning(const FVector& Where, float Intensity, float Dt)
{
	const float I = FMath::Clamp(Intensity, 0.f, 1.f);
	if (I <= 0.f) { return; }
	auto Count = [this, Dt](float PerSecond) { const float E = PerSecond * Dt * (0.25f + 0.25f * ContactFx::Quality()); int32 N = FMath::FloorToInt(E); if (Random.FRand() < E - N) { ++N; } return N; };
	for (int32 i = 0, N = Count(26.f * I); i < N; ++i)
	{
		ContactFx::FParticle S;
		S.Pos = Where + RandomUnit(Random) * 12.f; S.Vel = FVector(Rf(Random, -30.f, 30.f), Rf(Random, -30.f, 30.f), Rf(Random, 140.f, 260.f));
		S.Life = Rf(Random, 2.2f, 4.2f); S.Size0 = 22.f + 20.f * I; S.Size1 = 120.f + 90.f * I;
		const float G = Rf(Random, 0.03f, 0.1f);
		S.Colour0 = FLinearColor(G, G, G); S.Colour1 = FLinearColor(G + 0.12f, G + 0.12f, G + 0.12f);
		S.Alpha = 0.5f * I + 0.15f; S.Drag = 0.9f; S.Rise = 70.f; S.Wind = 0.9f; S.RollRate = Rf(Random, -25.f, 25.f);
		Emit(S, false);
	}
	for (int32 i = 0, N = Count(34.f * I); i < N; ++i)
	{
		ContactFx::FParticle F;
		F.Pos = Where + RandomUnit(Random) * 10.f; F.Vel = FVector(Rf(Random, -20.f, 20.f), Rf(Random, -20.f, 20.f), Rf(Random, 120.f, 240.f));
		F.Life = Rf(Random, 0.25f, 0.55f); F.Size0 = 26.f * (0.5f + I); F.Size1 = 6.f;
		F.Colour0 = FLinearColor(1.f, 0.62f, 0.2f); F.Colour1 = FLinearColor(0.8f, 0.15f, 0.02f);
		F.Alpha = 0.8f; F.Drag = 1.6f; F.Rise = 120.f; F.Wind = 0.3f;
		Emit(F, true);
	}
}

void UContactFxSubsystem::RotorWash(const FVector& Hub, float RotorRadiusCm, float Strength, float Dt, const FVector& AircraftVelocityCmS)
{
	UWorld* World = GetWorld();
	if (!World || Strength <= 0.02f) { return; }
	const float Reach = RotorRadiusCm * 2.6f;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(RotorWash), false);
	Q.bReturnPhysicalMaterial = true;
	if (!World->LineTraceSingleByChannel(Hit, Hub, Hub - FVector(0, 0, Reach + 800.f), ECC_Visibility, Q)) { return; }
	const float Height = static_cast<float>(Hub.Z - Hit.ImpactPoint.Z);
	if (Height > Reach) { return; }
	const float Closeness = FMath::Clamp(1.f - Height / Reach, 0.f, 1.f);
	const float S = Strength * Closeness * Closeness * 1.5f;
	EContactSurface Surface = Hit.PhysMaterial.IsValid() ? ContactSurface::FromPhysicalSurface(Hit.PhysMaterial->SurfaceType.GetValue()) : EContactSurface::Default;
	Surface = ContactSurface::Refine(Hit.GetActor(), Hit.ImpactPoint, Hit.ImpactNormal, Surface);
	RotorWashAt(Hit.ImpactPoint, Height, Surface, RotorRadiusCm, S, Dt, AircraftVelocityCmS);
}

void UContactFxSubsystem::RotorWashAt(const FVector& Down, float Height, EContactSurface Surface, float RotorRadiusCm, float S, float Dt, const FVector& AircraftVelocityCmS)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	float Wetness = 0.f;
	if (const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(World)) { Wetness = Env->GetEnvironment().Wetness; }
	const FLinearColor Tint = ContactFx::DustColour(Surface, Wetness);
	if (Tint.A <= 0.01f) { return; }

	// A surface that gives little dust (asphalt, wet ground) makes fewer puffs, not just fainter ones.
	const float E = 140.f * S * Dt * (0.3f + 0.25f * ContactFx::Quality()) * FMath::Clamp(Tint.A * 2.f, 0.3f, 1.2f);
	int32 N = FMath::FloorToInt(E);
	if (Random.FRand() < E - N) { ++N; }
	for (int32 i = 0; i < N; ++i)
	{
		const float A = Rf(Random, 0.f, 2.f * PI);
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
		const float Rr = Rf(Random, 0.15f, 0.85f) * RotorRadiusCm;
		ContactFx::FParticle P;
		P.Pos = Down + Dir * Rr + FVector(0, 0, 8.f);
		P.Vel = Dir * Rf(Random, 450.f, 1000.f) * FMath::Clamp(S, 0.3f, 1.4f) + FVector(AircraftVelocityCmS.X, AircraftVelocityCmS.Y, 0.f) * 0.3f + FVector(0, 0, Rf(Random, 30.f, 110.f));
		P.Life = Rf(Random, 1.6f, 3.0f);
		P.Size0 = Rf(Random, 30.f, 50.f); P.Size1 = Rf(Random, 150.f, 280.f);
		P.Roll = Rf(Random, 0.f, 360.f); P.RollRate = Rf(Random, -30.f, 30.f);
		P.Colour0 = FLinearColor(Tint.R, Tint.G, Tint.B); P.Colour1 = FLinearColor(Tint.R, Tint.G, Tint.B) * 0.95f;
		P.Alpha = FMath::Min(Tint.A * 1.1f, 0.6f) * FMath::Clamp(S, 0.4f, 1.f);
		P.Drag = 1.5f; P.Rise = 25.f; P.Wind = 0.9f;
		Emit(P, false);
	}
}

void UContactFxSubsystem::EjectCasing(const FVector& Where, const FVector& Velocity, ContactFx::ECasing Kind)
{
	EnsureRendering();
	if (Casings.Num() == 0) { return; }
	CasingCursor = (CasingCursor + 1) % Casings.Num();
	FCasing& C = Casings[CasingCursor];
	C = FCasing();
	C.bAlive = true;
	C.Kind = Kind;
	C.Pos = Where; C.Vel = Velocity;
	C.Rot = FQuat::MakeFromRotator(FRotator(Rf(Random, 0.f, 360.f), Rf(Random, 0.f, 360.f), Rf(Random, 0.f, 360.f)));
	C.Spin = RandomUnit(Random) * Rf(Random, 22.f, 48.f);
	switch (Kind)
	{
	case ContactFx::ECasing::Pistol:  C.LengthCm = 2.97f; C.DiameterCm = 1.0f; break;   // imported 9x19 mesh
	case ContactFx::ECasing::Rifle:   C.LengthCm = 5.74f; C.DiameterCm = 0.96f; break;  // imported 5.56x45 mesh
	case ContactFx::ECasing::Shotgun: C.LengthCm = 6.98f; C.DiameterCm = 2.25f; break;  // imported 12 gauge mesh
	}
}

void UContactFxSubsystem::Tracer(const FVector& Muzzle, const FVector& End, float FlightS)
{
	if (FVector::DistSquared(Muzzle, End) < FMath::Square(800.0)) { return; }   // the compound has not lit yet that close
	EnsureRendering();
	if (Tracers.Num() == 0) { return; }
	TracerCursor = (TracerCursor + 1) % Tracers.Num();
	ContactFx::FTracer& T = Tracers[TracerCursor];
	T = ContactFx::FTracer();
	T.From = Muzzle; T.To = End; T.Flight = FMath::Clamp(FlightS, 0.01f, 12.f); T.bAlive = true;
}

void UContactFxSubsystem::StepTracers(float Dt, const FVector& Camera)
{
	constexpr float StreakSeconds = 0.018f;      // how much of the path glows behind the round: what an eye or a shutter smears
	bool bAny = false;
	for (ContactFx::FTracer& T : Tracers)
	{
		if (!T.bAlive) { continue; }
		T.Age += Dt;
		// A short shot can land inside one frame: it is still shown once, at the end of its flight.
		if (T.Age >= T.Flight) { if (T.bDrawn) { T.bAlive = false; continue; } T.Age = T.Flight; }
		T.bDrawn = true;
		bAny = true;
	}
	if (!bAny && !bTracersDrawnLast) { return; }
	bTracersDrawnLast = bAny;
	if (!TracerComp || !TracerComp->IsRegistered()) { return; }

	const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	const float Glow[4] = { 9.f, 2.2f, 0.45f, 1.f };   // well over white: it has to read as burning against a midday sky
	const float Streak[4] = { 5.f, 1.1f, 0.2f, 1.f };
	TArray<FTransform> Xf;
	Xf.Init(Hidden, Tracers.Num() * 2);
	for (int32 i = 0; i < Tracers.Num(); ++i)
	{
		const ContactFx::FTracer& T = Tracers[i];
		if (!T.bAlive) { continue; }
		const FVector Head = T.At(T.Age), Tail = T.At(T.Age - StreakSeconds);
		if (FVector::DistSquared(Head, T.From) < FMath::Square(600.0)) { continue; }
		const FVector ToCam = Camera - Head;
		// Never thinner than about a pixel and a half, or a distant tracer would flicker in and out.
		const float Dist = static_cast<float>(ToCam.Size());
		const float Width = FMath::Max(3.f, Dist * 0.0025f);
		const FVector Along = Head - Tail;
		if (Along.SizeSquared() > 1.0 && !ToCam.IsNearlyZero())
		{
			Xf[i * 2] = FTransform(FRotationMatrix::MakeFromXZ(Along, ToCam).ToQuat(), (Head + Tail) * 0.5, FVector(Along.Size() / 100.0, Width / 100.0, 1.0));
		}
		Xf[i * 2 + 1] = FTransform(FRotationMatrix::MakeFromZ(ToCam.IsNearlyZero() ? FVector::UpVector : ToCam).ToQuat(), Head, FVector(FMath::Max(7.f, Dist * 0.0075f) / 100.0));
		TracerComp->SetCustomData(i * 2, MakeArrayView(Streak, 4), false);
		TracerComp->SetCustomData(i * 2 + 1, MakeArrayView(Glow, 4), false);
	}
	TracerComp->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}

// -------------------------------------------------------------------------------------------------------------------- simulation
void UContactFxSubsystem::Simulate(TArray<ContactFx::FParticle>& Pool, int32& Live, float Dt, const FVector& Wind)
{
	UWorld* World = GetWorld();
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactBloodDrop), false);
	Live = 0;
	for (ContactFx::FParticle& P : Pool)
	{
		if (!P.bAlive) { continue; }
		P.Age += Dt;
		if (P.Age >= P.Life) { P.bAlive = false; continue; }
		++Live;
		const FVector Target = Wind * P.Wind;
		P.Vel += FVector(0, 0, P.Rise) * Dt;
		P.Vel += (Target - P.Vel) * FMath::Clamp(P.Drag * Dt, 0.f, 1.f) * (P.Rise < -100.f ? 0.1f : 1.f);   // sparks (falling hard) only feel a little drag
		const FVector Next = P.Pos + P.Vel * Dt;
		if (P.bCollide && World)
		{
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, P.Pos, Next, ECC_Visibility, Q))
			{
				// Walls/slopes get a thin vertical trickle line; fast horizontal impacts splatter.
				// Slow vertical drips hitting flat ground stay clean because BloodTrail draws the continuous line.
				if (Hit.ImpactNormal.Z < 0.85f || P.Vel.SizeSquared2D() > FMath::Square(300.f))
				{
					if (UContactDamageSubsystem* Dmg = UContactDamageSubsystem::Get(World))
					{
						Dmg->BloodSmear(Hit.ImpactPoint, Hit.ImpactNormal, FMath::Clamp(P.Size0 / 4.f, 0.25f, 1.0f));
					}
				}
				P.bAlive = false;
				continue;
			}
		}
		P.Pos = Next;
		P.Roll += P.RollRate * Dt;
	}
}

void UContactFxSubsystem::Draw(TArray<ContactFx::FParticle>& Pool, UInstancedStaticMeshComponent* Comp, const FVector& Camera, bool bAdditive)
{
	if (!Comp || !Comp->IsRegistered()) { return; }
	TArray<FTransform> Transforms;
	Transforms.SetNumUninitialized(Pool.Num());
	for (int32 i = 0; i < Pool.Num(); ++i)
	{
		const ContactFx::FParticle& P = Pool[i];
		if (!P.bAlive) { Transforms[i] = FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector); continue; }
		const float T = P.Age / P.Life;
		const float Size = FMath::Lerp(P.Size0, P.Size1, FMath::Sqrt(T));
		FQuat Face;
		if (P.bFlatOnGround)
		{
			const FVector N = P.FlatNormal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : P.FlatNormal.GetSafeNormal();
			Face = FRotationMatrix::MakeFromZ(N).ToQuat() * FQuat(N, FMath::DegreesToRadians(P.Roll));
		}
		else
		{
			const FVector ToCam = (Camera - P.Pos).GetSafeNormal();
			Face = FRotationMatrix::MakeFromZ(ToCam.IsNearlyZero() ? FVector::UpVector : ToCam).ToQuat() * FQuat(FVector::UpVector, FMath::DegreesToRadians(P.Roll));
		}
		Transforms[i] = FTransform(Face, P.Pos, FVector(Size / 100.f));
		// Permanent ground blood: no age fade. Others fade in then out.
		const float Fade = P.bFlatOnGround ? 1.f : (FMath::Min(T / 0.1f, 1.f) * FMath::Pow(1.f - T, bAdditive ? 1.2f : 1.5f));
		const FLinearColor C = FMath::Lerp(P.Colour0, P.Colour1, T);
		const float Data[4] = { C.R, C.G, C.B, P.Alpha * Fade };
		Comp->SetCustomData(i, MakeArrayView(Data, 4), false);
	}
	Comp->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
}

void UContactFxSubsystem::StepCasings(float Dt)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	FCollisionQueryParams Q(SCENE_QUERY_STAT(CasingStep), false);
	for (FCasing& C : Casings)
	{
		if (!C.bAlive) { continue; }
		C.Age += Dt;
		if (C.bAtRest)
		{
			C.RestFor += Dt;
			if (C.RestFor > 40.f) { C.bAlive = false; }
			continue;
		}
		C.Vel += FVector(0, 0, -980.f) * Dt;
		const FVector To = C.Pos + C.Vel * Dt;
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, C.Pos, To, ECC_Visibility, Q))
		{
			const FVector N = Hit.ImpactNormal;
			const float Vn = static_cast<float>(FVector::DotProduct(C.Vel, N));
			FVector Tangent = C.Vel - N * Vn;
			C.Vel = Tangent * 0.62f - N * Vn * 0.38f;
			C.Pos = Hit.ImpactPoint + N * (C.DiameterCm * 0.45f);
			C.Spin = (C.Spin * 0.55f) + RandomUnit(Random) * Rf(Random, 4.f, 14.f);
			if (C.Vel.Size() < 55.f && N.Z > 0.45f)
			{
				// at rest: lying on its side — Interchange remaps glTF so the cartridge long axis is local Z
				C.bAtRest = true; C.Vel = FVector::ZeroVector; C.Spin = FVector::ZeroVector;
				const FVector Along = FVector::VectorPlaneProject(RandomUnit(Random), N).GetSafeNormal();
				C.Rot = FRotationMatrix::MakeFromZY(Along.IsNearlyZero() ? FVector::ForwardVector : Along, N).ToQuat();
				C.Pos = Hit.ImpactPoint + N * (C.DiameterCm * 0.5f);
			}
		}
		else
		{
			C.Pos = To;
			const float Rate = static_cast<float>(C.Spin.Size());
			if (Rate > 1e-3f) { C.Rot = FQuat(C.Spin / Rate, Rate * Dt) * C.Rot; C.Rot.Normalize(); }
		}
	}
}

void UContactFxSubsystem::DrawCasings()
{
	auto DrawPool = [this](UInstancedStaticMeshComponent* Comp, ContactFx::ECasing Kind, bool bFallbackCylinder)
	{
		if (!Comp || !Comp->IsRegistered()) { return false; }
		bool bAny = false;
		TArray<FTransform> T; T.SetNumUninitialized(Casings.Num());
		for (int32 i = 0; i < Casings.Num(); ++i)
		{
			const FCasing& C = Casings[i];
			if (!C.bAlive || C.Kind != Kind) { T[i] = FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector); continue; }
			bAny = true;
			const float Shrink = C.bAtRest ? FMath::Clamp((40.f - C.RestFor) / 3.f, 0.f, 1.f) : 1.f;
			// Imported meshes are authored in metres then Interchange-scaled to cm (unit scale ≈ 1). Cylinder fallback needs diameter/length scale.
			const FVector Scale = bFallbackCylinder
				? FVector(C.DiameterCm / 100.f, C.DiameterCm / 100.f, C.LengthCm / 100.f) * Shrink
				: FVector(Shrink);
			T[i] = FTransform(C.Rot, C.Pos, Scale);
		}
		if (bAny || bAnyDrawnLast) { Comp->BatchUpdateInstancesTransforms(0, T, true, true, true); }
		return bAny;
	};
	const bool bAny = DrawPool(CasingRifleComp, ContactFx::ECasing::Rifle, !bCasingRifleImported)
		| DrawPool(CasingPistolComp, ContactFx::ECasing::Pistol, !bCasingPistolImported)
		| DrawPool(CasingShotgunComp, ContactFx::ECasing::Shotgun, !bCasingShotgunImported);
	bAnyDrawnLast = bAny;
}

void UContactFxSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// Development (-ContactFxDemo): an explosion, a wreck burning and a dust cloud in front of the player, for screenshots.
	static const bool bDemo = FParse::Param(FCommandLine::Get(), TEXT("ContactFxDemo"));
	if (bDemo && GetWorld())
	{
		const double Now = GetWorld()->GetTimeSeconds();
		static bool bDemoFired = false;
		static const double DemoStart = Now;
		FVector Eye; FRotator View;
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0)) { PC->GetPlayerViewPoint(Eye, View); }
		else { Eye = FVector::ZeroVector; View = FRotator::ZeroRotator; }
		const FVector Fwd = FRotator(0.f, View.Yaw, 0.f).Vector(), Right = FRotationMatrix(FRotator(0.f, View.Yaw, 0.f)).GetScaledAxis(EAxis::Y);
		FHitResult Hit; FVector Ground = Eye - FVector(0, 0, 170);
		const FVector Probe = Eye + Fwd * 2200.f;
		if (GetWorld()->LineTraceSingleByChannel(Hit, Probe + FVector(0, 0, 3000), Probe - FVector(0, 0, 6000), ECC_Visibility)) { Ground = Hit.ImpactPoint; }
		static double LastDemo = -100.0;
		if (Now > DemoStart + 3.0 && Now - LastDemo > 1.2) { LastDemo = Now; bDemoFired = true; Explosion(Ground + FVector(0, 0, 20), 450.f); Dust(Ground + Right * 900.f, FVector::UpVector, 0.9f, FLinearColor(0.5f, 0.42f, 0.3f, 0.6f)); }
		if (Now > DemoStart + 3.0) { Burning(Ground - Right * 1100.f + FVector(0, 0, 60), 1.f, DeltaTime); }
		static double LastProbe = -100.0;
		if (Now > DemoStart + 2.0 && Now - LastProbe > 4.0)   // a long-lived additive sprite 15 m ahead, to see the additive material on its own
		{
			LastProbe = Now;
			ContactFx::FParticle P; P.Pos = Eye + Fwd * 1500.f + FVector(0, 0, 100.f) + Right * 500.f; P.Life = 6.f; P.Size0 = 300.f; P.Size1 = 300.f;
			P.Colour0 = P.Colour1 = FLinearColor(1.f, 0.55f, 0.15f); P.Alpha = 1.f; P.Drag = 5.f; P.Wind = 0.f;
			Emit(P, true);
		}
		static double LastLog = 0.0;
		if (Now - LastLog > 1.0) { LastLog = Now; UE_LOG(LogTemp, Display, TEXT("CONTACT: fx demo t=%.1f alpha=%d additive=%d casings=%d"), Now, NumAlpha(), NumAdditive(), NumCasings()); }
	}
	if (!bRenderingReady) { return; }   // nothing has been emitted yet
	const float Dt = FMath::Min(DeltaTime, 0.1f);
	UWorld* World = GetWorld();
	FVector Wind = FVector::ZeroVector;
	float Daylight = 1.f;
	if (const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(World))
	{
		Wind = Env->GetEnvironment().WindMS * 100.0;
		Daylight = FMath::Clamp(Env->GetEnvironment().SunElevationDeg / 14.f + 0.12f, 0.1f, 1.f) * FMath::Lerp(1.f, 0.7f, Env->GetEnvironment().CloudCover);
	}
	// unlit particles must be dimmed with the daylight, or smoke and dust would glow at night
	if (AlphaMaterial) { AlphaMaterial->SetScalarParameterValue(TEXT("Brightness"), Daylight * 1.35f); }
	if (AdditiveMaterial) { AdditiveMaterial->SetScalarParameterValue(TEXT("Brightness"), 3.2f); }

	const int32 BeforeA = AlphaLive, BeforeD = AdditiveLive;
	Simulate(Alpha, AlphaLive, Dt, Wind);
	Simulate(Additive, AdditiveLive, Dt, Wind);
	StepCasings(Dt);

	FVector Camera = FVector::ZeroVector;
	if (World)
	{
		if (const APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0)) { if (PC->PlayerCameraManager) { Camera = PC->PlayerCameraManager->GetCameraLocation(); } }
	}
	if (AlphaLive > 0 || BeforeA > 0) { Draw(Alpha, AlphaComp, Camera, false); }
	if (AdditiveLive > 0 || BeforeD > 0) { Draw(Additive, AdditiveComp, Camera, true); }
	DrawCasings();
	StepTracers(Dt, Camera);
}

void UContactFxSubsystem::Impact(const FVector& Where, const FVector& Normal, EContactSurface Surface, float Strength)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	float Wetness = 0.f;
	if (const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(World)) { Wetness = Env->GetEnvironment().Wetness; }
	const FLinearColor Tint = ContactFx::DustColour(Surface, Wetness);
	if (Tint.A > 0.01f) { Dust(Where, Normal, FMath::Clamp(Strength, 0.f, 1.f) * 0.5f, Tint); }
	if (Surface == EContactSurface::Metal) { Sparks(Where, Normal, ContactFx::Scaled(6), 500.f); }
	if (UContactDamageSubsystem* Dmg = UContactDamageSubsystem::Get(World)) { Dmg->BulletMark(Where, Normal, Surface, Strength); }
}

void UContactFxSubsystem::BloodSpray(const FVector& Where, const FVector& Normal, float Strength)
{
	const float S = FMath::Clamp(Strength, 0.15f, 2.5f);
	const FVector N = Normal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	const FLinearColor Arterial(0.55f, 0.02f, 0.04f);
	const FLinearColor Dark(0.22f, 0.01f, 0.02f);
	// Fine mist (stays airborne briefly).
	for (int32 i = 0, Count = ContactFx::Scaled(FMath::RoundToInt(10.f * S) + 4); i < Count; ++i)
	{
		ContactFx::FParticle P;
		const FVector Dir = (N + RandomUnit(Random) * 0.85f).GetSafeNormal();
		P.Pos = Where + Dir * Rf(Random, 1.f, 4.f);
		P.Vel = Dir * Rf(Random, 180.f, 520.f) * S + FVector(0, 0, Rf(Random, 40.f, 160.f));
		P.Life = Rf(Random, 0.25f, 0.7f);
		P.Size0 = Rf(Random, 2.5f, 5.5f); P.Size1 = Rf(Random, 10.f, 22.f) * S;
		P.Colour0 = Arterial; P.Colour1 = Dark;
		P.Alpha = Rf(Random, 0.55f, 0.9f); P.Drag = 3.2f; P.Rise = -220.f; P.Wind = 0.35f;
		P.Roll = Rf(Random, 0.f, 360.f); P.RollRate = Rf(Random, -90.f, 90.f);
		Emit(P, false);
	}
	// Heavy droplets with collision → ground stains.
	for (int32 i = 0, Count = ContactFx::Scaled(FMath::RoundToInt(8.f * S) + 3); i < Count; ++i)
	{
		ContactFx::FParticle P;
		const FVector Dir = (N * 0.35f + RandomUnit(Random)).GetSafeNormal();
		P.Pos = Where + Dir * Rf(Random, 2.f, 6.f);
		P.Vel = Dir * Rf(Random, 90.f, 340.f) * S + FVector(0, 0, Rf(Random, 20.f, 120.f));
		P.Life = Rf(Random, 0.8f, 1.8f);
		P.Size0 = Rf(Random, 1.8f, 3.6f); P.Size1 = Rf(Random, 3.f, 7.f);
		P.Colour0 = Dark; P.Colour1 = FLinearColor(0.12f, 0.005f, 0.01f);
		P.Alpha = 0.95f; P.Drag = 0.8f; P.Rise = -980.f; P.Wind = 0.1f;
		P.bCollide = true;
		Emit(P, false);
	}
}

void UContactFxSubsystem::BloodDrip(const FVector& Where, float Bleed01, float Dt)
{
	const float B = FMath::Clamp(Bleed01, 0.f, 1.5f);
	if (B < 0.04f || Dt <= 0.f) { return; }
	// Distinct falling droplets so blood visibly drips and leaves a discrete trail when moving.
	const float E = 9.5f * B * Dt * (0.4f + 0.2f * ContactFx::Quality());
	int32 N = FMath::FloorToInt(E);
	if (Random.FRand() < E - N) { ++N; }
	for (int32 i = 0; i < N; ++i)
	{
		ContactFx::FParticle P;
		P.Pos = Where + FVector(Rf(Random, -6.f, 6.f), Rf(Random, -6.f, 6.f), Rf(Random, -2.f, 4.f));
		P.Vel = FVector(Rf(Random, -14.f, 14.f), Rf(Random, -14.f, 14.f), Rf(Random, -55.f, -15.f));
		P.Life = Rf(Random, 0.9f, 1.9f);
		P.Size0 = Rf(Random, 1.2f, 2.4f); P.Size1 = Rf(Random, 1.8f, 3.6f);
		P.Colour0 = FLinearColor(0.38f, 0.015f, 0.025f); P.Colour1 = FLinearColor(0.16f, 0.005f, 0.01f);
		P.Alpha = 0.94f; P.Drag = 0.45f; P.Rise = -980.f; P.Wind = 0.04f;
		P.bCollide = true;
		Emit(P, false);
	}
}

void UContactFxSubsystem::BloodPoolGrow(const FVector& BodyWorld, float Bleed01, float Dt)
{
	const float B = FMath::Clamp(Bleed01, 0.f, 1.5f);
	if (B < 0.02f || Dt <= 0.f) { return; }
	// Instead of growing a large flat puddle, drip small scattered droplets/trails around the body.
	const float Q = 0.45f + 0.2f * ContactFx::Quality();
	const float E = 4.5f * B * Dt * Q;
	int32 N = FMath::FloorToInt(E);
	if (Random.FRand() < E - N) { ++N; }
	for (int32 i = 0; i < N; ++i)
	{
		const FVector Offset(Rf(Random, -18.f, 18.f), Rf(Random, -18.f, 18.f), Rf(Random, 4.f, 14.f));
		ContactFx::FParticle P;
		P.Pos = BodyWorld + Offset;
		P.Vel = FVector(Rf(Random, -10.f, 10.f), Rf(Random, -10.f, 10.f), Rf(Random, -45.f, -12.f));
		P.Life = Rf(Random, 0.6f, 1.4f);
		P.Size0 = Rf(Random, 1.1f, 2.2f); P.Size1 = Rf(Random, 1.6f, 3.2f);
		P.Colour0 = FLinearColor(0.34f, 0.012f, 0.02f); P.Colour1 = FLinearColor(0.13f, 0.004f, 0.008f);
		P.Alpha = 0.94f; P.Drag = 0.5f; P.Rise = -980.f; P.Wind = 0.02f;
		P.bCollide = true;
		Emit(P, false);
	}
}

void UContactFxSubsystem::BloodGroundSplat(const FVector& Where, const FVector& Normal, float SizeCm)
{
	// No particle planes — they rendered as green-outlined boxes. Puddles live in ContactDamage as solid red meshes.
	(void)Where;
	(void)Normal;
	(void)SizeCm;
}
