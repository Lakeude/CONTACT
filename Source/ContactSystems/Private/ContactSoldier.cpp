// CONTACT - ContactSystems

#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactTreat.h"
#include "ContactBuild.h"
#include "ContactVehicle.h"
#include "ContactLoadout.h"
#include "ContactAudio.h"
#include "Components/CapsuleComponent.h"
#include "ContactMeshKit.h"
#include "ContactStance.h"
#include "ProceduralMeshComponent.h"
#include "ContactMovementComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Net/UnrealNetwork.h"
#include "Components/PointLightComponent.h"
#include "ContactFx.h"
#include "ContactFeedback.h"
#include "ContactSurface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "GameFramework/PlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ContactRecordingComponent.h"
#include "ContactChestCameraComponent.h"
#include "ContactCarry.h"
#include "ContactVehicle.h"
#include "ContactModels.h"
#include "HAL/IConsoleManager.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"

namespace
{
	/** Marker in model/local cm (X forward). Prefer the sidecar def so ADS never bakes a posed world delta. */
	bool MarkerLocal(const FString&Slug, FName Name, FVector& Out)
	{
		if (const FContactModelNode* N = ContactAssets::GetDef(Slug).Find(Name))
		{
			Out = N->PivotCm;
			return true;
		}
		return false;
	}

	FVector MarkerLocalOrWorld(USceneComponent* Anchor, const FContactModelInstance& Model, const FString& Slug, FName Name, bool* bOk)
	{
		FVector Local;
		if (!Slug.IsEmpty() && MarkerLocal(Slug, Name, Local))
		{
			if (bOk) { *bOk = true; }
			return Local;
		}
		if (!Anchor)
		{
			if (bOk) { *bOk = false; }
			return FVector::ZeroVector;
		}
		bool Ok = false;
		const FVector World = Model.MarkerWorld(Name, &Ok);
		if (bOk) { *bOk = Ok; }
		if (!Ok) { return FVector::ZeroVector; }
		return Anchor->GetComponentTransform().InverseTransformPosition(World);
	}
}

AContactSoldier::AContactSoldier(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Medical = CreateDefaultSubobject<UContactMedicalComponent>(TEXT("Medical"));
	Weapon = CreateDefaultSubobject<UContactWeaponComponent>(TEXT("Weapon"));
	Radio = CreateDefaultSubobject<UContactRadioComponent>(TEXT("Radio"));
	Carry = CreateDefaultSubobject<UContactCarryComponent>(TEXT("Carry"));
	Treat = CreateDefaultSubobject<UContactTreatComponent>(TEXT("Treat"));
	Build = CreateDefaultSubobject<UContactBuildComponent>(TEXT("Build"));
	MuzzleLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("MuzzleLight"));
	MuzzleLight->SetupAttachment(GetRootComponent());
	MuzzleLight->SetMobility(EComponentMobility::Movable);
	MuzzleLight->SetCastShadows(false);
	MuzzleLight->SetIntensityUnits(ELightUnits::Candelas);
	MuzzleLight->SetIntensity(0.f);
	MuzzleLight->SetAttenuationRadius(800.f);
	MuzzleLight->SetLightColor(FLinearColor(1.f, 0.62f, 0.28f));
	MuzzleLight->SetVisibility(false);

	RifleMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RifleMesh"));
	RifleMesh->SetupAttachment(GetRootComponent());
	RifleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RifleMesh->SetCastShadow(true);
	RifleMesh->SetGenerateOverlapEvents(false);
	RifleMesh->SetCanEverAffectNavigation(false);
	// The rifle is positioned in world space every tick.
	RifleMesh->SetAbsolute(true, true, true);
	RifleAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("RifleAnchor"));
	RifleAnchor->SetupAttachment(GetRootComponent());
	RifleAnchor->SetAbsolute(true, true, true);
	PistolAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("PistolAnchor"));
	PistolAnchor->SetupAttachment(GetRootComponent());
	PistolAnchor->SetAbsolute(true, true, true);
	ShotgunAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("ShotgunAnchor"));
	ShotgunAnchor->SetupAttachment(GetRootComponent());
	ShotgunAnchor->SetAbsolute(true, true, true);
	RpgAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("RpgAnchor"));
	RpgAnchor->SetupAttachment(GetRootComponent());
	RpgAnchor->SetAbsolute(true, true, true);
	RpgMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RpgMesh"));
	RpgMesh->SetupAttachment(GetRootComponent());
	RpgMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RpgMesh->SetCastShadow(true);
	RpgMesh->SetGenerateOverlapEvents(false);
	RpgMesh->SetCanEverAffectNavigation(false);
	RpgMesh->SetAbsolute(true, true, true);
	RpgMesh->SetVisibility(false);

	// The writing on the magazine: the number of rounds left in it, and under that the spare magazines. Only its owner sees it, and only while inspecting.
	auto MakeLabel = [this](const TCHAR* Name, float Size) -> UTextRenderComponent*
	{
		UTextRenderComponent* T = CreateDefaultSubobject<UTextRenderComponent>(Name);
		T->SetupAttachment(GetRootComponent());
		T->SetAbsolute(true, true, true);   // placed in world space every tick, like the rifle
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(Size);
		T->SetTextRenderColor(FColor(255, 240, 190));
		T->SetText(FText::GetEmpty());
		T->SetVisibility(false);
		T->SetOnlyOwnerSee(true);
		T->SetCastShadow(false);
		T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		T->SetGenerateOverlapEvents(false);
		T->SetCanEverAffectNavigation(false);
		return T;
	};
	MagRoundsLabel = MakeLabel(TEXT("MagRoundsLabel"), 3.2f);
	MagSpareLabel = MakeLabel(TEXT("MagSpareLabel"), 1.25f);
}

void AContactSoldier::BeginPlay()
{
	Super::BeginPlay();
	if (bApplyStandardLoadout)
	{
		ContactRoles::ApplyKit(this, GetRole());   // the rifleman kit until a role is chosen (replicated roles are re-applied by OnRep_Role)
	}
	DressBody();
	if (GetNetMode() != NM_DedicatedServer)
	{
		RifleModel = ContactAssets::Spawn(this, RifleAnchor, ContactWeapons::ModelSlug(EContactWeapon::Carbine), ContactAssets::ECollision::None, true);
		if (RifleModel.Meshes.Num() == 0)
		{
			ContactModels::BuildRifle().Build(RifleMesh, false);   // no imported asset available: the procedural stand-in
		}
		else if (USceneComponent* Bolt = RifleModel.Pivot(TEXT("bolt")))
		{
			BoltRestRelative = Bolt->GetRelativeLocation();
		}
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		OnFootstep.AddWeakLambda(this, [](AContactCharacter* C, EContactSurface Surface, float Loudness)
		{
			if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(C->GetWorld()))
			{
				Audio->PlayAt(ContactAudio::ESound::Footstep, C->GetActorLocation() - FVector(0, 0, C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), 0.55f * Loudness + 0.1f, Surface, true);
			}
		});
		if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld())) { Audio->EnsureAmbience(); }
	}
	if (UsesImportedRifle())
	{
		const FString CarbineSlug = ContactWeapons::ModelSlug(EContactWeapon::Carbine);
		bool bOk = false;
		const FVector Off = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("grip_offhand"), &bOk);
		bool bMuz = false;
		const FVector MuzOff = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("muzzle"), &bMuz);
		if (bMuz) { MuzzleLocal = MuzOff; }
		bool bSight = false;
		const FVector SightOff = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("sight"), &bSight);
		if (bSight) { OpticLocal = SanitizeOpticLocal(SightOff, MuzzleLocal, CarbineSlug); }
		else { OpticLocal = SanitizeOpticLocal(OpticLocal, MuzzleLocal, CarbineSlug); }
		StockBehindOpticCm = MeasureStockBehindOptic(CarbineSlug, OpticLocal);
		ActiveAds = AdsOffsetForOptic(OpticLocal, StockBehindOpticCm);
		bool bEj = false;
		const FVector EjOff = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("shell_eject"), &bEj);
		if (bEj) { EjectLocal = EjOff; }
		HeldRightGripLocal = FVector(-4.5, 0, -7.5);
		HeldLeftGripLocal = bOk ? FVector(Off.X, 0.f, Off.Z - 3.f) : FVector(22.0, 0, -0.5);
	}
	else
	{
		HeldRightGripLocal = ContactModels::RifleRightGrip();
		HeldLeftGripLocal = ContactModels::RifleLeftGrip();
		MuzzleLocal = ContactModels::RifleMuzzle();
		bProceduralRifle = GetNetMode() != NM_DedicatedServer;
		OpticLocal = SanitizeOpticLocal(OpticLocal, MuzzleLocal, FString());
		StockBehindOpticCm = 28.f;
		ActiveAds = AdsOffsetForOptic(OpticLocal, StockBehindOpticCm);
	}

	// The magazine is its own part of the imported rifle: it is moved about its own centre when it is drawn out. The writing goes on the flat of
	// its right side, relative to that centre, so it travels with the magazine.
	if (UsesImportedRifle())
	{
		if (USceneComponent* MagGroup = RifleModel.Pivot(TEXT("magazine"))) { MagPivotRel = MagGroup->GetRelativeLocation(); }
		MagGeoPivot = RifleModel.Pivot(TEXT("magazine_geo0"));
		if (MagGeoPivot) { MagGeoRestRel = MagGeoPivot->GetRelativeLocation(); }
		const FContactModelNode* Mag = ContactAssets::GetDef(ContactWeapons::ModelSlug(EContactWeapon::Carbine)).Find(TEXT("magazine_geo0"));
		if (Mag && Mag->Mesh != NAME_None)
		{
			const FVector C = (Mag->BoundsMinCm + Mag->BoundsMaxCm) * 0.5;
			const double H = FMath::Max(Mag->BoundsMaxCm.Z - Mag->BoundsMinCm.Z, 6.0);
			const double HalfWidth = (Mag->BoundsMaxCm.Y - Mag->BoundsMinCm.Y) * 0.5;
			MagCentreLocal = C;
			MagRoundsRel = FVector(0.0, HalfWidth + 0.15, H * 0.12);
			MagSpareRel = FVector(0.0, HalfWidth + 0.15, -H * 0.26);
		}
		// The magazine is turned about its own pivot, so that is the point the clips move.
		if (MagGeoPivot) { MagCentreLocal = MagPivotRel + MagGeoRestRel; }
	}

	BuildVisuals();

	// Development: hold a clip at one moment for a screenshot (-ContactAnimFreeze=inspect:0.5 | reload:0.6 | sprint).
	FString Freeze;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactAnimFreeze="), Freeze))
	{
		FString What, Phase;
		if (!Freeze.Split(TEXT(":"), &What, &Phase)) { What = Freeze; }
		FreezePhase = Phase.IsEmpty() ? 0.5f : FCString::Atof(*Phase);
		if (What == TEXT("inspect")) { FreezeClip = ContactWeaponAnim::EClip::Inspect; }
		else if (What == TEXT("reload")) { FreezeClip = ContactWeaponAnim::EClip::Reload; }
		else if (What == TEXT("sprint")) { bFreezeSprint = true; }
	}
}

// -------------------------------------------------------------------------------------------------------------------- the weapons in hand
int32 AContactSoldier::VisualIndexFor(EContactWeapon Kind)
{
	if (ContactWeapons::IsSidearm(Kind)) { return 1; }
	if (Kind == EContactWeapon::Shotgun) { return 2; }
	if (Kind == EContactWeapon::Rpg) { return 3; }
	return 0;
}

FVector AContactSoldier::SanitizeOpticLocal(FVector Optic, const FVector& Muzzle, const FString& Slug)
{
	// Pack "optic" connectors sit on the mount / front of the tube — not the look-through point.
	// Do NOT force Y to 0: Mega Weapon Pack guns are often built a couple cm off the model centreline
	// (standard rifle optic MidY ≈ -2.2). Zeroing Y puts the red-dot left of screen centre.
	if (Optic.X < -25.f && Optic.Z < 26.f)
	{
		Optic.X = FMath::Clamp(Muzzle.X * 0.12f, 2.f, 18.f);
	}

	// Prefer the glass centre of a compact elevated mesh (red-dot / scope tube) near the pack marker.
	if (!Slug.IsEmpty())
	{
		const FContactModelDef& Def = ContactAssets::GetDef(Slug);
		float BestScore = -1.f;
		FVector Best = Optic;
		for (const FContactModelNode& N : Def.Nodes)
		{
			if (N.Mesh.IsNone()) { continue; }
			const FVector Mn = N.BoundsMinCm, Mx = N.BoundsMaxCm;
			const float MidX = 0.5f * (Mn.X + Mx.X);
			const float MidY = 0.5f * (Mn.Y + Mx.Y);
			const float MidZ = 0.5f * (Mn.Z + Mx.Z);
			const float H = Mx.Z - Mn.Z;
			const float L = Mx.X - Mn.X;
			if (MidZ < 14.f || H > 14.f || L > 28.f) { continue; }
			if (FMath::Abs(MidX - Optic.X) > 22.f) { continue; }
			const float Score = MidZ * 2.f - FMath::Abs(MidX - Optic.X) * 0.15f - H;
			if (Score > BestScore)
			{
				BestScore = Score;
				// Glass centre (not rear face only) so the housing and red-dot sit on the look ray.
				Best = FVector(MidX, MidY, MidZ);
			}
		}
		if (BestScore >= 0.f) { return Best; }
	}
	// No optic mesh found: raise the pack marker toward a typical red-dot centre; keep its lateral Y.
	Optic.Z += 3.5f;
	return Optic;
}

float AContactSoldier::MeasureStockBehindOptic(const FString& Slug, const FVector& Optic)
{
	const FContactModelDef& Def = ContactAssets::GetDef(Slug);
	if (!Def.IsValid()) { return 36.f; }
	const FBox B = Def.Bounds();
	if (!B.IsValid) { return 36.f; }
	return FMath::Clamp(static_cast<float>(Optic.X - B.Min.X), 8.f, 95.f);
}

float AContactSoldier::AdsEyeReliefCm(float StockBehindCm)
{
	// Short relief: optic just past the ADS near clip (~6 cm). Stock extends behind the camera and leaves the view.
	// Cap so long rifles do not sit halfway across the map; floor so pistols clear the lens.
	constexpr float AdsNearCm = 6.f;
	constexpr float PastNearCm = 4.f;
	const float HiddenStock = StockBehindCm - 4.f; // stock tip at least 4 cm behind the lens
	return FMath::Clamp(FMath::Min(HiddenStock, 28.f), AdsNearCm + PastNearCm, 36.f);
}

FVector AContactSoldier::AdsOffsetForOptic(const FVector& Optic, float StockBehindCm)
{
	const float EyeX = AdsEyeReliefCm(StockBehindCm);
	return FVector(EyeX - Optic.X, -Optic.Y, -Optic.Z);
}

AContactSoldier::FWeaponVisual AContactSoldier::SnapshotActive() const
{
	FWeaponVisual V;
	V.Optic = OpticLocal; V.Muzzle = MuzzleLocal; V.Eject = EjectLocal; V.MagCentre = MagCentreLocal; V.MagRounds = MagRoundsRel; V.MagSpare = MagSpareRel;
	V.MagPivotRel = MagPivotRel; V.MagGeoRestRel = MagGeoRestRel; V.MagGeo = MagGeoPivot; V.ActionRest = BoltRestRelative;
	V.RightGrip = HeldRightGripLocal; V.LeftGrip = HeldLeftGripLocal; V.Hip = ActiveHip; V.Ads = ActiveAds;
	V.StockBehindOpticCm = StockBehindOpticCm;
	return V;
}

void AContactSoldier::LoadActive(const FWeaponVisual& V)
{
	OpticLocal = V.Optic; MuzzleLocal = V.Muzzle; EjectLocal = V.Eject; MagCentreLocal = V.MagCentre; MagRoundsRel = V.MagRounds; MagSpareRel = V.MagSpare;
	MagPivotRel = V.MagPivotRel; MagGeoRestRel = V.MagGeoRestRel; MagGeoPivot = V.MagGeo; BoltRestRelative = V.ActionRest;
	HeldRightGripLocal = V.RightGrip; HeldLeftGripLocal = V.LeftGrip; ActiveHip = V.Hip; ActiveAds = V.Ads;
	StockBehindOpticCm = V.StockBehindOpticCm > 1.f ? V.StockBehindOpticCm : 36.f;
}

void AContactSoldier::BuildSidearmOrShotgunVisual(int32 Index, const TCHAR* Slug, USceneComponent* Anchor)
{
	FWeaponVisual& V = Visuals[Index];
	V.Anchor = Anchor;
	const bool bPistol = Index == 1;
	// What is known about each gun without its model (a dedicated server draws nothing but still places the muzzle): measured from the models' own markers.
	if (bPistol)
	{
		V.Optic = FVector(-2.9, 0, 5.7); V.Muzzle = FVector(15.2, 0, 3.6); V.RightGrip = FVector(-1.0, 0, -4.0); V.LeftGrip = FVector(1.5, -3.2, -4.6);
		V.Hip = FVector(30, 9, -10); V.MagCentre = FVector(-2.2, 0, -4.9); V.LabelScale = 0.6f;
	}
	else
	{
		V.Optic = FVector(7.0, 0, 7.7); V.Muzzle = FVector(69.0, 0, 4.7); V.RightGrip = FVector(-0.5, 0, -5.5); V.LeftGrip = FVector(44.5, 0, -1.25);
		V.Hip = FVector(22, 10, -13); V.MagCentre = FVector(17.2, 0.7, 5.0); V.LabelScale = 0.4f; V.bMagHiddenAtRest = true;
	}
	if (GetNetMode() != NM_DedicatedServer) { V.Model = ContactAssets::Spawn(this, Anchor, Slug, ContactAssets::ECollision::None, true); }
	if (V.Model.Meshes.Num() > 0)
	{
		bool bOk = false;
		const FVector Muz = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("muzzle"), &bOk);
		if (bOk) { V.Muzzle = Muz; }
		const FVector Sight = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("sight"), &bOk);
		if (bOk) { V.Optic = SanitizeOpticLocal(Sight, V.Muzzle, Slug); }
		const FVector Ej = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("shell_eject"), &bOk);
		if (bOk) { V.Eject = Ej; }
		V.ActionPivot = V.Model.Pivot(bPistol ? TEXT("slide") : TEXT("pump"));
		if (V.ActionPivot) { V.ActionRest = V.ActionPivot->GetRelativeLocation(); }
		V.MagGeo = V.Model.Pivot(bPistol ? TEXT("magazine_geo0") : TEXT("shell_geo0"));
		if (USceneComponent* Group = V.Model.Pivot(bPistol ? TEXT("magazine") : TEXT("shell"))) { V.MagPivotRel = Group->GetRelativeLocation(); }
		if (V.MagGeo) { V.MagGeoRestRel = V.MagGeo->GetRelativeLocation(); }
		const FContactModelNode* Mag = ContactAssets::GetDef(Slug).Find(bPistol ? TEXT("magazine_geo0") : TEXT("shell_geo0"));
		if (Mag && Mag->Mesh != NAME_None)
		{
			const FVector C = (Mag->BoundsMinCm + Mag->BoundsMaxCm) * 0.5;
			const double H = FMath::Max(Mag->BoundsMaxCm.Z - Mag->BoundsMinCm.Z, 2.0);
			const double HalfWidth = (Mag->BoundsMaxCm.Y - Mag->BoundsMinCm.Y) * 0.5;
			V.MagCentre = C;
			V.MagRounds = FVector(0.0, HalfWidth + 0.15, H * 0.12);
			V.MagSpare = FVector(0.0, HalfWidth + 0.15, -H * 0.26);
		}
		if (V.MagGeo) { V.MagCentre = V.MagPivotRel + V.MagGeoRestRel; }
	}
	else
	{
		V.MagRounds = FVector(0, 1.7, 1.0); V.MagSpare = FVector(0, 1.7, -2.0);
	}
	V.Optic = SanitizeOpticLocal(V.Optic, V.Muzzle, Slug);
	V.StockBehindOpticCm = (V.Model.Meshes.Num() > 0) ? MeasureStockBehindOptic(Slug, V.Optic) : (bPistol ? 12.f : 36.f);
	V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
	V.bValid = true;
}

void AContactSoldier::BuildVisuals()
{
	Visuals[0] = SnapshotActive();
	Visuals[0].Model = RifleModel;
	Visuals[0].Anchor = RifleAnchor;
	Visuals[0].ActionPivot = RifleModel.Pivot(TEXT("bolt"));
	Visuals[0].StockBehindOpticCm = StockBehindOpticCm;
	Visuals[0].Ads = AdsOffsetForOptic(Visuals[0].Optic, Visuals[0].StockBehindOpticCm);
	Visuals[0].bValid = true;
	LoadedSlug[0] = ContactWeapons::ModelSlug(EContactWeapon::Carbine);
	BuildSidearmOrShotgunVisual(1, ContactWeapons::ModelSlug(EContactWeapon::Pistol), PistolAnchor);
	LoadedSlug[1] = ContactWeapons::ModelSlug(EContactWeapon::Pistol);
	BuildSidearmOrShotgunVisual(2, ContactWeapons::ModelSlug(EContactWeapon::Shotgun), ShotgunAnchor);
	LoadedSlug[2] = ContactWeapons::ModelSlug(EContactWeapon::Shotgun);
	BuildRpgVisual();
	LoadedSlug[3] = ContactWeapons::ModelSlug(EContactWeapon::Rpg);
	ShowWeapon(Weapon ? Weapon->GetActiveKind() : EContactWeapon::Carbine);
	ShownAt = -100.0;   // the weapon you spawn with is already up
}

void AContactSoldier::BuildRpgVisual()
{
	FWeaponVisual& V = Visuals[3];
	V.Anchor = RpgAnchor;
	V.RightGrip = ContactModels::RpgRightGrip();
	V.LeftGrip = ContactModels::RpgLeftGrip();
	V.Muzzle = ContactModels::RpgMuzzle();
	V.Optic = ContactModels::RpgOptic();
	V.Eject = FVector(12.f, 3.f, 2.f);
	V.Hip = FVector(18.f, 12.f, -16.f);
	V.StockBehindOpticCm = 40.f;
	V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
	V.LabelScale = 0.35f;
	V.bMagHiddenAtRest = true;
	if (GetNetMode() != NM_DedicatedServer)
	{
		const TCHAR* Slug = ContactWeapons::ModelSlug(EContactWeapon::Rpg);
		if (Slug && *Slug) { V.Model = ContactAssets::Spawn(this, RpgAnchor, Slug, ContactAssets::ECollision::None, true); }
		if (V.Model.Meshes.Num() == 0 && RpgMesh)
		{
			ContactModels::BuildRpg().Build(RpgMesh, false);   // procedural RPG-7 (no imported launcher yet)
		}
		else if (V.Model.Meshes.Num() > 0)
		{
			bool bOk = false;
			const FVector Muz = MarkerLocalOrWorld(RpgAnchor, V.Model, Slug, TEXT("muzzle"), &bOk);
			if (bOk) { V.Muzzle = Muz; }
			const FVector Sight = MarkerLocalOrWorld(RpgAnchor, V.Model, Slug, TEXT("sight"), &bOk);
			if (bOk) { V.Optic = SanitizeOpticLocal(Sight, V.Muzzle, Slug); }
			else { V.Optic = SanitizeOpticLocal(V.Optic, V.Muzzle, Slug); }
			V.StockBehindOpticCm = MeasureStockBehindOptic(Slug, V.Optic);
			V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
		}
	}
	V.bValid = true;
}

void AContactSoldier::EnsureVisualFor(EContactWeapon Kind)
{
	const int32 Index = VisualIndexFor(Kind);
	const TCHAR* Slug = ContactWeapons::ModelSlug(Kind);
	if (!Slug || !*Slug) { return; }
	if (LoadedSlug[Index] == Slug) { return; }
	LoadedSlug[Index] = Slug;

	auto TearDownAnchor = [](USceneComponent* Anchor)
	{
		if (!Anchor) { return; }
		TArray<USceneComponent*> Kids;
		Anchor->GetChildrenComponents(true, Kids);
		for (USceneComponent* C : Kids)
		{
			if (IsValid(C)) { C->DestroyComponent(); }
		}
	};

	if (Index == 0)
	{
		// Drop live pointers before DestroyComponent — Tick still reads MagGeoPivot / ActionPivot.
		MagGeoPivot = nullptr;
		FWeaponVisual& V = Visuals[0];
		V.MagGeo = nullptr;
		V.ActionPivot = nullptr;
		V.Model = FContactModelInstance();
		RifleModel = FContactModelInstance();
		TearDownAnchor(RifleAnchor);
		RifleModel = ContactAssets::Spawn(this, RifleAnchor, Slug, ContactAssets::ECollision::None, true);
		V.Model = RifleModel;
		V.Anchor = RifleAnchor;
		V.ActionPivot = RifleModel.Pivot(TEXT("bolt"));
		if (V.ActionPivot) { V.ActionRest = V.ActionPivot->GetRelativeLocation(); }
		V.MagGeo = RifleModel.Pivot(TEXT("magazine_geo0"));
		if (USceneComponent* Group = RifleModel.Pivot(TEXT("magazine"))) { V.MagPivotRel = Group->GetRelativeLocation(); }
		if (V.MagGeo) { V.MagGeoRestRel = V.MagGeo->GetRelativeLocation(); MagGeoPivot = V.MagGeo; }
		if (RifleModel.Meshes.Num() > 0)
		{
			bool bOk = false;
			const FVector Muz = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("muzzle"), &bOk);
			if (bOk) { V.Muzzle = Muz; }
			const FVector Sight = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("sight"), &bOk);
			if (bOk) { V.Optic = SanitizeOpticLocal(Sight, V.Muzzle, Slug); }
			else { V.Optic = SanitizeOpticLocal(V.Optic, V.Muzzle, Slug); }
			const FVector Ej = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("shell_eject"), &bOk);
			if (bOk) { V.Eject = Ej; }
			const FVector Off = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("grip_offhand"), &bOk);
			V.RightGrip = FVector(-4.5f, 0.f, -7.5f);
			V.LeftGrip = bOk ? FVector(Off.X, 0.f, Off.Z - 3.f) : FVector(22.f, 0.f, -0.5f);
			V.Hip = FVector(22.f, 11.f, -19.f);
			V.StockBehindOpticCm = MeasureStockBehindOptic(Slug, V.Optic);
			V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
			V.LabelScale = 1.f;
		}
		V.bValid = true;
	}
	else if (Index == 1 || Index == 2)
	{
		USceneComponent* Anchor = Index == 1 ? PistolAnchor : ShotgunAnchor;
		Visuals[Index].MagGeo = nullptr;
		Visuals[Index].ActionPivot = nullptr;
		Visuals[Index].Model = FContactModelInstance();
		TearDownAnchor(Anchor);
		BuildSidearmOrShotgunVisual(Index, Slug, Anchor);
	}
}

void AContactSoldier::ShowWeapon(EContactWeapon Kind)
{
	EnsureVisualFor(Kind);
	ShownKind = Kind;
	ShownVisual = VisualIndexFor(Kind);
	LoadActive(Visuals[ShownVisual]);
	if (UWorld* World = GetWorld()) { ShownAt = World->GetTimeSeconds(); }
	for (int32 i = 0; i < VisualCount; ++i) { if (Visuals[i].Anchor) { Visuals[i].Anchor->SetVisibility(i == ShownVisual, true); } }
	if (RpgMesh) { RpgMesh->SetVisibility(ShownVisual == 3 && Visuals[3].Model.Meshes.Num() == 0); }
	bRifleShown = true; bMagShown = true;
	if (MagRoundsLabel) { MagRoundsLabel->SetWorldSize(3.2f * Visuals[ShownVisual].LabelScale); }
	if (MagSpareLabel) { MagSpareLabel->SetWorldSize(1.25f * Visuals[ShownVisual].LabelScale); }
	CancelInspect();
}

float AContactSoldier::ActionBackCm(const FHandsFrame& Frame) const
{
	const bool bReloading = ReloadPlayer.IsPlaying();
	const bool bEmpty = Weapon && Weapon->GetRoundsInMagazine() <= 0 && !bReloading;
	switch (ShownKind)
	{
	case EContactWeapon::Pistol:
	case EContactWeapon::CompactPistol:
	case EContactWeapon::ServicePistolAlt:
	case EContactWeapon::LongSlidePistol:
	case EContactWeapon::SubcompactPistol:
	case EContactWeapon::MachinePistol:
	case EContactWeapon::TargetPistol:
	case EContactWeapon::ServiceRevolver:
	case EContactWeapon::MagnumRevolver:
	case EContactWeapon::SnubRevolver:
	case EContactWeapon::SingleActionRevolver:
	case EContactWeapon::BreakTopRevolver:
	case EContactWeapon::FlarePistol:
		return bEmpty ? 3.2f : FMath::Max(Kick * 3.2f, Frame.BoltBack * 3.2f);   // the slide cycles with the shot and locks back on an empty magazine
	case EContactWeapon::Shotgun:
	{
		// A pump gun is worked by hand after the shot: back, then forward again, about half a second.
		const float t = ActionBackSeconds;
		if (t >= 0.18f && t <= 0.78f) { return 9.f * FMath::Sin(PI * (t - 0.18f) / 0.6f); }
		return 0.f;
	}
	default:
		return bEmpty ? 4.5f : FMath::Max(Kick * 3.5f, Frame.BoltBack * 4.5f);
	}
}

float AContactSoldier::RiflePitchFromRaw(float RawPitchDeg)
{
	return FMath::Clamp(FRotator::NormalizeAxis(RawPitchDeg), -55.f, 65.f);
}

FTransform AContactSoldier::ComputeRifleTransform() const { return ComputeHands().Rifle; }

AContactSoldier::FHandsFrame AContactSoldier::ComputeHands() const
{
	FHandsFrame Out;
	const FContactBodyMotion& M = GetBodyMotion();
	const FContactStanceProfile Prof = ContactStance::Sample(M.StanceLevel);
	const FVector Hip = M.FeetLocation + FVector(0.f, 0.f, Prof.HipHeight);
	const float SpinePitch = Prof.TorsoPitchBias + M.TorsoFlex;
	const float Theta = FMath::DegreesToRadians(-SpinePitch);
	const FQuat TorsoYaw(FVector::UpVector, FMath::DegreesToRadians(M.TorsoYaw));
	const FVector SpineDir = TorsoYaw.RotateVector(FVector(FMath::Sin(Theta), 0.f, FMath::Cos(Theta)));
	const FVector Chest = Hip + SpineDir * Prof.SpineLength * 0.92f;

	// Hipfire follows the head/torso. ADS hard-locks the optic onto the chest-camera look ray.
	const FRotator Head = IsLocallyControlled() ? M.HeadRotation : GetBaseAimRotation();
	// Control/replicated pitch is 0..360 (looking 10 degrees down arrives as 350); unwrapped, the clamp would throw the rifle up to +65.
	const float AimPitch = RiflePitchFromRaw(Head.Pitch);
	const FRotator AimRot(AimPitch, M.TorsoYaw, 0.f);
	const FQuat AimQ = AimRot.Quaternion();
	const float K = Kick * FMath::Lerp(1.f, 0.45f, AimAlpha);
	FVector Offset = ActiveHip + FVector(-K * 7.f, 0.f, K * 1.5f);
	const float KickPitch = ContactWeapons::IsSidearm(ShownKind) ? 1.6f : ShownKind == EContactWeapon::Shotgun ? 1.8f : 1.f;
	FQuat Rel = FRotator(K * 4.f * KickPitch, 0.f, 0.f).Quaternion();   // the recoil kick tips the muzzle up
	// Just taken out: the weapon comes up from low at the side.
	if (DrawLower > 0.001f)
	{
		const float D = FMath::InterpEaseInOut(0.f, 1.f, DrawLower, 2.f);
		Offset += FVector(-8.f, 4.f, -18.f) * D;
		Rel = FQuat::Slerp(Rel, FRotator(-35.f, 8.f, 0.f).Quaternion(), D);
	}
	// Running: the rifle is carried low across the body, muzzle down, instead of being held up ready.
	if (SprintAlpha > 0.001f)
	{
		const float S = FMath::InterpEaseInOut(0.f, 1.f, SprintAlpha, 2.f);
		Offset = FMath::Lerp(Offset, FVector(19.f, 13.f, -22.f), S);
		Rel = FQuat::Slerp(Rel, FRotator(-18.f, -10.f, 8.f).Quaternion(), S);
	}
	Offset += SwayOffset;

	// The clips (reload, inspect) take the rifle and the magazine over from the carried pose while they play, and hand them back at the end.
	float Slide = 0.f, Free = 0.f, Vis = 1.f, Bolt = 0.f, Left = 0.f, Read = 0.f;
	FVector FreePos = FVector::ZeroVector;
	FQuat FreeQ = FQuat::Identity;
	auto Apply = [&](const ContactWeaponAnim::FClipPlayer& P)
	{
		const float W = P.Weight();
		if (W <= 0.f) { return; }
		const ContactWeaponAnim::FPose Pose = P.CurrentPose();
		Offset = FMath::Lerp(Offset, Pose.RifleOffset, W);
		Rel = FQuat::Slerp(Rel, Pose.RifleRot.Quaternion(), W);
		Slide = FMath::Lerp(Slide, Pose.MagSlideCm, W);
		Free = FMath::Lerp(Free, Pose.MagFree, W);
		FreePos = Pose.MagFreePos;
		FreeQ = Pose.MagFreeRot.Quaternion();
		Vis = FMath::Lerp(Vis, Pose.MagVisible, W);
		Bolt = FMath::Lerp(Bolt, Pose.Bolt, W);
		Left = FMath::Lerp(Left, Pose.LeftOnMag, W);
		Read = FMath::Lerp(Read, Pose.Read, W);
	};
	Apply(ReloadPlayer);
	Apply(InspectPlayer);

	const FTransform HipXf((AimQ * Rel).GetNormalized(), Chest + AimQ.RotateVector(Offset));
	FTransform RifleXf = HipXf;
	if (IsLocallyControlled() && ChestCamera && AimAlpha > 0.001f)
	{
		const FTransform Cam = ChestCamera->GetComponentTransform();
		const FQuat AdsQ = Cam.GetRotation();
		const float EyeReliefCm = AdsEyeReliefCm(StockBehindOpticCm);
		const FVector WantOptic = Cam.GetLocation() + Cam.GetRotation().GetForwardVector() * EyeReliefCm;
		const FTransform AdsXf(AdsQ, WantOptic - AdsQ.RotateVector(OpticLocal));
		const float AdsW = AimAlpha >= 0.92f ? 1.f : AimAlpha;
		RifleXf = FTransform(
			FQuat::Slerp(HipXf.GetRotation(), AdsXf.GetRotation(), AdsW),
			FMath::Lerp(HipXf.GetLocation(), AdsXf.GetLocation(), AdsW));
	}
	Out.Rifle = RifleXf;

	// The magazine: in the well, drawn down out of it along its length, or free in the hand in the view frame; blended between the two.
	const FVector InWellPos = Out.Rifle.TransformPosition(MagCentreLocal - FVector(0.f, 0.f, Slide));
	const FVector HandPos = Chest + AimQ.RotateVector(FreePos);
	const FQuat HandRot = (AimQ * FreeQ).GetNormalized();
	Out.Magazine = FTransform(FQuat::Slerp(Out.Rifle.GetRotation(), HandRot, Free).GetNormalized(), FMath::Lerp(InWellPos, HandPos, Free));
	Out.bMagazineVisible = Vis > 0.5f;
	Out.BoltBack = Bolt;
	Out.LeftOnMagazine = Left;
	Out.Read = Read;
	Out.MagazineDrawnCm = Slide;
	Out.MagazineFree = Free;
	return Out;
}

FVector AContactSoldier::GetMuzzleLocation() const
{
	return ComputeRifleTransform().TransformPosition(MuzzleLocal);
}

void AContactSoldier::NotifyShotFired()
{
	Kick = 1.f;
	MuzzleFlash = 1.f;
	if (ShownKind == EContactWeapon::Shotgun) { ActionBackSeconds = 0.f; }
}

void AContactSoldier::PlayShotEffects()
{
	UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld());
	if (!Fx) { return; }
	const FTransform W = ComputeRifleTransform();
	const FVector Forward = W.GetRotation().GetForwardVector();
	float FlashScale = 1.f;
	ContactFx::ECasing Case = ContactFx::ECasing::Rifle;
	switch (ShownKind)
	{
	case EContactWeapon::Shotgun: FlashScale = 1.5f; Case = ContactFx::ECasing::Shotgun; break;
	case EContactWeapon::Rpg: FlashScale = 2.2f; break;
	default:
		if (ContactWeapons::IsSidearm(ShownKind)) { FlashScale = 0.55f; Case = ContactFx::ECasing::Pistol; }
		else if (ShownKind == EContactWeapon::Marksman || ShownKind == EContactWeapon::AntiMaterielRifle
			|| ShownKind == EContactWeapon::WoodBoltSniper || ShownKind == EContactWeapon::ChassisBoltSniper
			|| ShownKind == EContactWeapon::HeavyBarrelSniper) { FlashScale = 1.15f; }
		break;
	}
	if (IsLocallyControlled()) { FlashScale *= FMath::Lerp(1.f, 0.5f, AimAlpha); }   // seen from behind the sights the flash is small: it must not hide the target
	Fx->MuzzleFlash(W.TransformPosition(MuzzleLocal), Forward, FlashScale);

	// The case leaves by the ejection port on the right of the receiver, up and back, carrying the shooter's own speed.
	const FVector PortLocal = EjectLocal;
	auto Eject = [this, PortLocal, Case]()
	{
		UContactFxSubsystem* F = UContactFxSubsystem::Get(GetWorld());
		if (!F) { return; }
		const FTransform T = ComputeRifleTransform();
		const FVector Local(FMath::FRandRange(-120.f, -40.f), FMath::FRandRange(300.f, 430.f), FMath::FRandRange(120.f, 240.f));
		F->EjectCasing(T.TransformPosition(PortLocal), T.TransformVectorNoScale(Local) + GetVelocity(), Case);
	};
	if (Case == ContactFx::ECasing::Shotgun)
	{
		// A pump gun throws the hull when the slide is worked, not when it fires.
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, Eject), 0.45f, false);
	}
	else { Eject(); }

	// The case lands a moment later: on hard ground it rings. This reuses the recorded metal-on-surface impact, quiet and pitched up (there is no
	// dedicated brass recording: Docs/ASSETS.md says so), and only when the shooter is close enough to hear it.
	if (!IsNetMode(NM_DedicatedServer))
	{
		FTimerHandle H;
		const float Delay = (Case == ContactFx::ECasing::Shotgun ? 0.45f : 0.f) + FMath::FRandRange(0.28f, 0.5f);
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			UWorld* World = GetWorld();
			UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World);
			if (!World || !Audio) { return; }
			APlayerController* PC = World->GetFirstPlayerController();
			FVector L = FVector::ZeroVector; FRotator R;
			if (PC) { PC->GetPlayerViewPoint(L, R); }
			if (!PC || FVector::DistSquared(L, GetActorLocation()) > FMath::Square(1800.f)) { return; }
			FHitResult Hit;
			const FVector From = GetActorLocation() + GetActorRightVector() * 60.f - GetActorForwardVector() * 20.f;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(CaseLand), false, this);
			if (!World->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 400.f), ECC_Visibility, Q)) { return; }
			EContactSurface S = EContactSurface::Default;
			if (Hit.PhysMaterial.IsValid()) { S = ContactSurface::FromPhysicalSurface(Hit.PhysMaterial->SurfaceType.GetValue()); }
			if (S != EContactSurface::Concrete && S != EContactSurface::Asphalt && S != EContactSurface::Metal && S != EContactSurface::Wood) { return; }
			Audio->PlayAt(ContactAudio::ESound::BulletImpact, Hit.ImpactPoint, 0.16f, EContactSurface::Metal, true, FMath::FRandRange(1.5f, 1.9f));
		}), Delay, false);
	}
}

void AContactSoldier::DressBody()
{
	DressSkeleton(this, GetMesh(), WornGear, FlagStripes);
	ApplyFaction();
}

void AContactSoldier::DressSkeleton(AActor* Owner, USkeletalMeshComponent* SK, TArray<TObjectPtr<UProceduralMeshComponent>>& WornGear, TArray<TObjectPtr<UProceduralMeshComponent>>& FlagStripes)
{
	if (!WornGear.IsEmpty() || !Owner || Owner->GetNetMode() == NM_DedicatedServer || !SK || !SK->GetSkeletalMeshAsset()) { return; }
	// The Grab3D soldier mesh already includes helmet, carrier, pouches, belt and pads — no procedural extras.
	(void)FlagStripes;
	return;
#if 0
	const FReferenceSkeleton& Ref = SK->GetSkeletalMeshAsset()->GetRefSkeleton();
	const UContactSoldierBodyComponent* RealBody = Owner->FindComponentByClass<UContactSoldierBodyComponent>();
	const bool bRealBody = RealBody && RealBody->IsBound();

	// Everything is placed in the reference (T/A) pose: gear rides the bone from there, so it follows every animation.
	auto BoneRefComponentSpace = [&Ref](FName Bone, FTransform& Out) -> bool
	{
		const int32 Index = Ref.FindBoneIndex(Bone);
		if (Index == INDEX_NONE) { return false; }
		Out = FTransform::Identity;
		for (int32 B = Index; B != INDEX_NONE; B = Ref.GetParentIndex(B)) { Out = Out * Ref.GetRefBonePose()[B]; }
		return true;
	};
	struct FPiece { const TCHAR* Name; FName Bone; FVector OffsetActor; FRotator Extra; FContactMeshKit Kit; };
	// OffsetActor is in the character's frame (X forward, Y right, Z up) from the bone's reference position.
	const FPiece Pieces[] =
	{
		{ TEXT("Helmet"),       TEXT("head"),     FVector(1.0, 0.0, 9.0),   FRotator::ZeroRotator, ContactModels::BuildHelmet() },
		{ TEXT("PlateCarrier"), TEXT("spine_04"), FVector(0.0, 0.0, 0.0),   FRotator::ZeroRotator, ContactModels::BuildPlateCarrier() },
		{ TEXT("PatrolPack"),   TEXT("spine_04"), FVector(-24.0, 0.0, 0.0), FRotator::ZeroRotator, ContactModels::BuildPatrolPack() },
		{ TEXT("UtilityBelt"),  TEXT("pelvis"),   FVector(0.0, 0.0, 4.0),   FRotator::ZeroRotator, ContactModels::BuildUtilityBelt() },
		{ TEXT("KneePadL"),     TEXT("calf_l"),   FVector(6.0, 0.0, 0.0),   FRotator::ZeroRotator, ContactModels::BuildKneePad() },
		{ TEXT("KneePadR"),     TEXT("calf_r"),   FVector(6.0, 0.0, 0.0),   FRotator::ZeroRotator, ContactModels::BuildKneePad() },
	};
	for (const FPiece& P : Pieces)
	{
		FTransform BoneCS;
		if (!BoneRefComponentSpace(P.Bone, BoneCS))
		{
			UE_LOG(LogTemp, Warning, TEXT("Contact: gear %s skipped: bone %s is not on this skeleton"), P.Name, *P.Bone.ToString());
			continue;
		}
		// The body mesh is turned -90 degrees about Z inside the actor, so the character's forward (+X) is the mesh's +Y.
		const FVector OffsetMesh = FRotator(0.f, 90.f, 0.f).RotateVector(P.OffsetActor);
		const FTransform GearCS(FRotator(0.f, 90.f, 0.f) + P.Extra, BoneCS.GetLocation() + OffsetMesh);
		UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Owner, FName(P.Name));
		C->SetupAttachment(SK, P.Bone);
		C->RegisterComponent();
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(true);
		C->SetRelativeTransform(GearCS * BoneCS.Inverse());
		P.Kit.Build(C, false);
		// The real soldier model wears its own helmet, carrier, belt and pads: the code-built kit stays on the skeleton (the faction and tests use it) but is not drawn.
		if (bRealBody) { C->SetVisibility(false); C->SetCastShadow(false); }
		WornGear.Add(C);
		UE_LOG(LogTemp, Display, TEXT("CONTACT gear: %s on %s (bone at %s)"), P.Name, *P.Bone.ToString(), *BoneCS.GetLocation().ToString());
	}
	// The flag patch: three thin bands on the plate carrier (shape and colour are set by ApplyFaction).
	if (UProceduralMeshComponent* Carrier = WornGear.IsValidIndex(1) ? WornGear[1].Get() : nullptr)
	{
		for (int32 i = 0; i < 3; ++i)
		{
			UProceduralMeshComponent* S = NewObject<UProceduralMeshComponent>(Owner, FName(*FString::Printf(TEXT("FlagBand%d"), i)));
			S->SetupAttachment(Carrier);
			S->RegisterComponent();
			S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			S->SetGenerateOverlapEvents(false);
			S->SetCanEverAffectNavigation(false);
			S->SetCastShadow(false);
			FContactMeshKit Band;
			Band.Section(TEXT("Fabric")).AddBox(FTransform::Identity, FVector(0.3, 1.0, 1.0));
			Band.Build(S, false);
			FlagStripes.Add(S);
		}
	}

	// Mannequin-only FaceMarker placement (no soldier body). When a real body is bound, SyncFaceMarker runs every tick instead.
	if (!bRealBody)
	{
		FTransform HeadCS;
		if (BoneRefComponentSpace(TEXT("head"), HeadCS))
		{
			const FVector OffsetMesh = FRotator(0.f, 90.f, 0.f).RotateVector(FVector(2.0f, 0.0f, 1.0f));
			const FTransform FaceCS(FRotator::ZeroRotator, HeadCS.GetLocation() + OffsetMesh);
			const FTransform Rel = FaceCS * HeadCS.Inverse();
			TArray<UStaticMeshComponent*> Statics;
			Owner->GetComponents<UStaticMeshComponent>(Statics);
			for (UStaticMeshComponent* M : Statics)
			{
				if (M && M->GetFName() == TEXT("FaceMarker"))
				{
					M->SetRelativeLocation(Rel.GetLocation());
					M->SetRelativeScale3D(FVector(0.25f));
					M->SetCastShadow(false);
					M->bRenderInMainPass = false;
					M->bRenderInDepthPass = false;
					M->MarkRenderStateDirty();
				}
			}
		}
	}
#endif
}

void AContactSoldier::SyncFaceMarker(UStaticMeshComponent* Marker, UContactSoldierBodyComponent* Body, AActor* Owner)
{
	if (!Marker) { return; }
	Marker->bRenderInMainPass = false;
	Marker->bRenderInDepthPass = false;
	if (!Body || !Body->IsBound() || !Owner) { return; }
	if (Body->GetBoneIndex(TEXT("Head")) == INDEX_NONE) { return; }
	// Visible face is on the retargeted soldier, not the mannequin — track that Head in world space.
	const FVector Head = Body->GetBoneLocation(TEXT("Head"), EBoneSpaces::WorldSpace);
	const FVector Face = Head + Owner->GetActorForwardVector() * 7.f + Owner->GetActorUpVector() * 1.5f;
	if (Marker->GetAttachParent())
	{
		Marker->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	}
	Marker->SetWorldLocation(Face);
	Marker->SetWorldScale3D(FVector(0.18f));
	Marker->SetCastShadow(false);
}

void AContactSoldier::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SyncFaceMarker(FaceMarker, SoldierBody, this);
	// Procedural kit (helmet / vest): hide from the owner in FP so looking up does not fill the lens with gear backs. Skinned head stays visible.
	if (WornGear.Num() > 0)
	{
		const bool bOwnerView = IsLocallyControlled();
		for (UProceduralMeshComponent* G : WornGear)
		{
			if (G) { G->SetOwnerNoSee(bOwnerView); }
		}
		for (UProceduralMeshComponent* S : FlagStripes) { if (S) { S->SetOwnerNoSee(bOwnerView); } }
	}
	Kick = FMath::Max(0.f, Kick - DeltaSeconds * 9.f);
	if (Weapon && Weapon->GetActiveKind() != ShownKind) { ShowWeapon(Weapon->GetActiveKind()); }   // took another weapon out (any machine: the choice is replicated)
	if (ActionBackSeconds >= 0.f) { ActionBackSeconds += DeltaSeconds; if (ActionBackSeconds > 1.2f) { ActionBackSeconds = -1.f; } }
	{
		const double NowS = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		const float DrawSec = Weapon ? FMath::Max(0.1f, Weapon->Spec.DrawSeconds) : 0.6f;
		DrawLower = FMath::Clamp(1.f - static_cast<float>(NowS - ShownAt) / DrawSec, 0.f, 1.f);
	}
	if (bAiming && (!Medical || !Medical->GetModel().IsConscious() || ActionPose.IsActive() || IsLimp() || (Carry && Carry->IsCarrying()) || (GetContactMovement() && GetContactMovement()->bWantsSprint))) { bAiming = false; }
	AimAlpha = FMath::FInterpTo(AimAlpha, bAiming && DrawLower < 0.5f ? 1.f : 0.f, DeltaSeconds, 9.f);   // no sighting while the weapon is still coming up
	// Looking through the sight: narrower picture, less fisheye (only the owner's own camera).
	if (IsLocallyControlled() && Recording) { Recording->SetAimBlend(AimAlpha); }
	if (IsLocallyControlled() && ChestCamera)
	{
		const float BaseFov = ChestCamera->Settings.FieldOfViewDeg;
		ChestCamera->SetFieldOfView(FMath::Lerp(BaseFov, BaseFov * 0.70f, AimAlpha));
		// ADS: pull the near plane in so a short eye-relief can hide the stock behind the lens without eating the optic.
		if (IConsoleVariable* Near = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SetNearClipPlane")))
		{
			Near->Set(FMath::Lerp(14.f, 6.f, AimAlpha), ECVF_SetByCode);
		}
		// Hide mesh parts that sit entirely behind the optic (butt / rear furniture) from the owner's view while ADS.
		const bool bCullRear = AimAlpha > 0.55f;
		const FWeaponVisual& Held = Visuals[ShownVisual];
		const FContactModelDef& Def = ContactAssets::GetDef(LoadedSlug[ShownVisual]);
		for (const FContactModelNode& N : Def.Nodes)
		{
			if (N.Mesh.IsNone()) { continue; }
			const bool bRear = N.BoundsMaxCm.X < OpticLocal.X - 1.f;
			if (USceneComponent* Pivot = Held.Model.Pivot(N.Name))
			{
				TArray<USceneComponent*> Kids;
				Pivot->GetChildrenComponents(true, Kids);
				for (USceneComponent* C : Kids)
				{
					if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(C))
					{
						Prim->SetOwnerNoSee(bCullRear && bRear);
					}
				}
			}
		}
	}

	// Inspecting the magazine: the rifle comes up, rolls over, holds, and goes back. Any action cancels it.
	if (bInspecting)
	{
		const bool bBusy = bAiming || Kick > 0.2f || (Weapon && Weapon->IsReloading(GetWorld()->GetTimeSeconds())) || (GetContactMovement() && GetContactMovement()->bWantsSprint) || (Medical && !Medical->GetModel().IsConscious());
		if (bBusy) { CancelInspect(); }
	}
	InspectPlayer.Tick(DeltaSeconds);
	ReloadPlayer.Tick(DeltaSeconds);
	if (bInspecting && !InspectPlayer.IsRunning()) { CancelInspect(); }   // the clip has run its course: the magazine is back in

	// Sprinting: the rifle is carried low. (Judged from the speed, which every machine knows, so other players' rifles drop too.)
	{
		const FContactBodyMotion& BM = GetBodyMotion();
		const FContactStanceProfile SP = ContactStance::Sample(BM.StanceLevel);
		const bool bRunningFlat = BM.StanceLevel < 0.5f && SP.SprintSpeed > 0.f && BM.Speed2D > 0.5f * (SP.RunSpeed + SP.SprintSpeed);
		SprintAlpha = FMath::FInterpTo(SprintAlpha, (bRunningFlat && !bAiming) || bFreezeSprint ? 1.f : 0.f, DeltaSeconds, 7.f);

		// A quick turn of the view leaves the rifle a little behind (less when it is shouldered): up to a few centimetres, smoothed.
		const FRotator View = IsLocallyControlled() ? BM.HeadRotation : GetBaseAimRotation();
		const float ViewYaw = View.Yaw, ViewPitch = FRotator::NormalizeAxis(View.Pitch);
		FVector SwayTarget = FVector::ZeroVector;
		if (bHavePrevView && DeltaSeconds > 1e-4f)
		{
			const float YawRate = FMath::Clamp(FMath::FindDeltaAngleDegrees(PrevViewYaw, ViewYaw) / DeltaSeconds, -400.f, 400.f);
			const float PitchRate = FMath::Clamp((ViewPitch - PrevViewPitch) / DeltaSeconds, -400.f, 400.f);
			SwayTarget = FVector(0.f, -YawRate * 0.012f, -PitchRate * 0.012f) * FMath::Lerp(1.f, 0.2f, AimAlpha);
		}
		// Breathing: the muzzle never rests quite still. A slow figure of eight, a couple of millimetres held, a little more at the hip.
		{
			const float T = GetWorld()->GetTimeSeconds();
			// Held breath steadies it; tiredness and gasping after a hold make it wander. (Shouldered the swing is a few millimetres.)
			const float Heave = FMath::Lerp(0.30f, 0.40f, AimAlpha) * ContactHandling::SwayScale(Breath, BM.Fatigue);
			SwayTarget += FVector(0.f, FMath::Sin(T * 0.9f) * Heave, FMath::Sin(T * 1.8f + 0.6f) * Heave * 0.8f);
		}
		PrevViewYaw = ViewYaw; PrevViewPitch = ViewPitch; bHavePrevView = true;
		SwayOffset = FMath::VInterpTo(SwayOffset, SwayTarget, DeltaSeconds, 12.f);

		// Breath: both the owner and the server step it (the server needs it for the spread of the shot).
		if (IsLocallyControlled() || HasAuthority())
		{
			ContactHandling::StepBreath(Breath, bWantHoldBreath, bAiming && AimAlpha > 0.6f && CanUseWeapon(), BM.Fatigue, DeltaSeconds);
		}

		// Leaning: the owner decides (from the keys); everybody else follows the replicated value. Nothing while sprinting, climbing, prone, carrying or hurt.
		{
			const bool bBusy = IsIncapacitated() || IsMantling() || ActionPose.IsActive() || (Carry && Carry->IsCarrying()) || GetVehicle() != nullptr
				|| (GetContactMovement() && GetContactMovement()->bWantsSprint) || (Treat && Treat->IsTreating());
			float Target = 0.f;
			if (IsLocallyControlled())
			{
				Target = ContactHandling::LeanAllowed(LeanInput, BM.StanceLevel, bBusy);
				const int8 Q = static_cast<int8>(FMath::RoundToInt(Target * 20.f) * 5);   // 5% steps keep the traffic down
				if (Q != LastSentLeanQ)
				{
					LastSentLeanQ = Q;
					if (HasAuthority()) { RepLeanQ = Q; } else { ServerSetLean(Q); }
				}
			}
			else
			{
				Target = static_cast<float>(RepLeanQ) / 100.f;
				if (HasAuthority()) { Target = ContactHandling::LeanAllowed(Target, BM.StanceLevel, bBusy); }   // the server does not take a client's word for it: no peeking while prone or sprinting
			}
			LeanAlpha = FMath::FInterpTo(LeanAlpha, Target, DeltaSeconds, 9.f);		}
		if (IsLocallyControlled()) { ContactFeedback::TickSuppression(DeltaSeconds); }   // the player's own suppression and deafness fade
	}

	// Development: hold a clip at one moment for a screenshot.
	if (FreezeClip != ContactWeaponAnim::EClip::None && IsLocallyControlled())
	{
		ContactWeaponAnim::FClipPlayer& P = FreezeClip == ContactWeaponAnim::EClip::Inspect ? InspectPlayer : ReloadPlayer;
		if (!P.IsPlaying()) { P.Start(FreezeClip, ContactWeaponAnim::NominalSeconds(FreezeClip), false); }
		P.Time = FreezePhase * P.Duration; P.bCancelling = false; P.Fade = 1.f;
		if (FreezeClip == ContactWeaponAnim::EClip::Inspect) { bInspecting = true; }
	}

	// Your own breathing, audible only to you, once effort makes it noticeable.
	if (IsLocallyControlled() && GetNetMode() != NM_DedicatedServer)
	{
		const FContactPhysiologyModel& Phys = GetPhysiology();
		const float Phase = Phys.GetBreathPhase();   // the same phase the chest camera heaves with, so sound and picture agree
		const bool bWrapped = Phase < BreathPhase;
		BreathPhase = Phase;
		// One recorded breath per breath cycle: deeper and faster as the effort grows, and the moment the legs give out (sprint
		// no longer possible) a hard gasp on top of it. Never closer together than a clip lasts.
		const bool bCanSprint = Phys.CanSprint();
		const double Now = GetWorld()->GetTimeSeconds();
		const float Depth = Phys.GetBreathDepth();
		const bool bWinded = bCouldSprint && !bCanSprint && Depth > 0.3f;
		bCouldSprint = bCanSprint;
		if ((bWrapped && Depth > 0.4f && Now - LastBreathSoundAt > 0.55) || bWinded)
		{
			if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld()))
			{
				const float Effort = FMath::Clamp((Phys.GetBreathRateHz() - 0.2f) / 0.65f, 0.f, 1.f);
				const float Volume = bWinded ? 1.f : FMath::Clamp(0.25f + 0.6f * Depth, 0.3f, 0.85f);
				const float Pitch = bWinded ? 0.92f : FMath::Lerp(0.94f, 1.1f, Effort);   // a shallow breath is slower and lower than a panting one
				Audio->PlayAt(ContactAudio::ESound::Breath, GetActorLocation() + FVector(0, 0, 50), Volume, EContactSurface::Default, false, Pitch);
				LastBreathSoundAt = Now;
			}
		}
	}
	if (UContactMovementComponent* Move = GetContactMovement()) { Move->Modifiers.WeaponSpeedScale = FMath::Lerp(1.f, 0.62f, AimAlpha); }
	MuzzleFlash = FMath::Max(0.f, MuzzleFlash - DeltaSeconds * 25.f);
	if (MuzzleLight)
	{
		const bool bOn = MuzzleFlash > 0.02f && GetNetMode() != NM_DedicatedServer;
		if (bOn != MuzzleLight->IsVisible()) { MuzzleLight->SetVisibility(bOn); }
		if (bOn)
		{
			MuzzleLight->SetWorldLocation(GetMuzzleLocation());
			MuzzleLight->SetIntensity(25000.f * MuzzleFlash * MuzzleFlash);
		}
	}

	const bool bAlive = !Medical || !Medical->IsDeadAnywhere();
	if (!bAlive && SoldierBody && SoldierBody->IsBound() && !SoldierBody->IsRagdoll())
	{
		// Dead: the body goes limp where it stands, shoved by the round that did it and carrying the speed it had.
		const bool bHaveHit = Medical->RepLastHitEnergyQ > 0 && !Medical->RepLastHitDirection.IsNearlyZero();
		const float EnergyJ = Medical->RepLastHitEnergyQ * 16.f;
		const FVector Impulse = bHaveHit ? FVector(Medical->RepLastHitDirection) * EnergyJ : FVector::ZeroVector;   // cosmetic: about four times the round's momentum, in cm kg/s
		const FVector At = bHaveHit ? FVector(Medical->RepLastHitLocation) : GetActorLocation();
		SoldierBody->StartRagdoll(Impulse, At, GetVelocity());
	}
	UpdateRagdollState(bAlive);
	UpdateHitReaction(DeltaSeconds);
	if (!ActionPose.IsActive() && Carry) { Carry->BuildPose(ActionPose); }
	const bool bShowGun = bAlive && !ActionPose.IsActive();   // while vaulting or dragging both hands are busy: the rifle is out of the picture (not slung)
	bHasHeldItem = bShowGun;
	const FHandsFrame Frame = ComputeHands();
	HeldItemWorld = Frame.Rifle;
	HandsRead = Frame.Read;

	// The left hand: on the foregrip, or on the magazine while it is out of the rifle, or at the shoulder while the radio is keyed.
	{
		const bool bRadio = Radio && Radio->bTransmitting && !InspectPlayer.IsPlaying() && !ReloadPlayer.IsPlaying();
		RadioHandAlpha = FMath::FInterpTo(RadioHandAlpha, bRadio ? 1.f : 0.f, DeltaSeconds, 8.f);
		const FVector Grip = HeldItemWorld.TransformPosition(HeldLeftGripLocal);
		const FVector OnMagazine = Frame.Magazine.TransformPosition(FVector(0.f, -2.5f, -5.f));   // the palm wraps the magazine, the wrist below it
		const FContactBodyMotion& BM = GetBodyMotion();
		const FVector Shoulder = BM.FeetLocation + FQuat(FVector::UpVector, FMath::DegreesToRadians(BM.TorsoYaw)).RotateVector(FVector(12.f, -14.f, ContactStance::Sample(BM.StanceLevel).HipHeight + 46.f));
		FVector Target = FMath::Lerp(Grip, OnMagazine, FMath::Clamp(Frame.LeftOnMagazine, 0.f, 1.f));
		Target = FMath::Lerp(Target, Shoulder, RadioHandAlpha);
		bHasLeftHandOverride = bAlive && (Frame.LeftOnMagazine > 0.01f || RadioHandAlpha > 0.01f);
		LeftHandOverrideWorld = Target;

		// The fingers: what each hand is doing decides how its fingers close (thumb, index, middle, ring, pinky), and they get there over a
		// tenth of a second, not instantly. The firing hand wraps the pistol grip with its index finger off the trigger until it fires or aims.
		static const float Relaxed[5] = { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f };
		float Want[2][5];
		for (int32 f = 0; f < 5; ++f) { Want[0][f] = Relaxed[f]; Want[1][f] = Relaxed[f]; }
		if (bAlive)
		{
			const bool bTrigger = bAiming || Kick > 0.1f;
			const float R[5] = { 0.55f, bTrigger ? 0.52f : 0.14f, 0.80f, 0.86f, 0.90f };
			const float Fore[5] = { 0.38f, 0.62f, 0.70f, 0.72f, 0.75f };
			const float Mag[5] = { 0.50f, 0.74f, 0.78f, 0.78f, 0.80f };
			const float Handset[5] = { 0.45f, 0.58f, 0.62f, 0.66f, 0.70f };
			const float OnMag = FMath::Clamp(Frame.LeftOnMagazine, 0.f, 1.f);
			for (int32 f = 0; f < 5; ++f)
			{
				Want[1][f] = R[f];
				const float Left = FMath::Lerp(Fore[f], Mag[f], OnMag);
				Want[0][f] = FMath::Lerp(Left, Handset[f], FMath::Clamp(RadioHandAlpha, 0.f, 1.f));
			}
		}
		static const float ForcedCurl = []() { float V = -1.f; FParse::Value(FCommandLine::Get(), TEXT("-ContactFist="), V); return V; }();   // development: every finger at one value, for screenshots
		if (ForcedCurl >= 0.f) { for (int32 h = 0; h < 2; ++h) { for (int32 f = 0; f < 5; ++f) { Want[h][f] = ForcedCurl; } } }
		for (int32 h = 0; h < 2; ++h) { for (int32 f = 0; f < 5; ++f) { HandCurl[h][f] = FMath::FInterpTo(HandCurl[h][f], Want[h][f], DeltaSeconds, 14.f); } }
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		if (RifleMesh)
		{
			RifleMesh->SetVisibility(bShowGun && !UsesImportedRifle() && ShownVisual == 0);
			RifleMesh->SetWorldTransform(HeldItemWorld);
		}
		if (RpgMesh)
		{
			const bool bRpgProc = ShownVisual == 3 && Visuals[3].Model.Meshes.Num() == 0;
			RpgMesh->SetVisibility(bShowGun && bRpgProc);
			if (bRpgProc) { RpgMesh->SetWorldTransform(HeldItemWorld); }
		}
		const FWeaponVisual& Held = Visuals[ShownVisual];
		if (Held.Anchor && (Held.Model.Meshes.Num() > 0 || ShownVisual == 3))
		{
			Held.Anchor->SetWorldTransform(HeldItemWorld);
			if (bShowGun != bRifleShown) { Held.Anchor->SetVisibility(bShowGun && Held.Model.Meshes.Num() > 0, true); bRifleShown = bShowGun; bMagShown = bShowGun; }
			if (IsValid(Held.ActionPivot)) { Held.ActionPivot->SetRelativeLocation(BoltRestRelative - FVector(ActionBackCm(Frame), 0.f, 0.f)); }
			if (IsValid(MagGeoPivot))
			{
				const FTransform InRifle = Frame.Magazine.GetRelativeTransform(Frame.Rifle);
				MagGeoPivot->SetRelativeLocationAndRotation(InRifle.GetLocation() - MagPivotRel, InRifle.GetRotation());
				const bool bShowMag = bShowGun && Frame.bMagazineVisible && (!Held.bMagHiddenAtRest || Frame.MagazineFree > 0.02f);
				if (bShowMag != bMagShown) { MagGeoPivot->SetVisibility(bShowMag, true); bMagShown = bShowMag; }
			}
			else
			{
				MagGeoPivot = nullptr;
			}
		}
		UpdateMagazineLabels(Frame.Magazine);
	}
}

void AContactSoldier::UpdateMagazineLabels(const FTransform& MagazineWorld)
{
	if (!MagRoundsLabel || !MagSpareLabel) { return; }
	FString Rounds, Spare;
	const bool bShow = IsLocallyControlled() && GetMagazineLabels(Rounds, Spare);
	if (MagRoundsLabel->IsVisible() != bShow) { MagRoundsLabel->SetVisibility(bShow); MagSpareLabel->SetVisibility(bShow); }
	if (!bShow) { return; }
	// Printed on the right side of the magazine, facing out (+Y of the magazine), and it goes wherever the magazine goes.
	const FQuat FaceRight = FRotator(0.f, 90.f, 0.f).Quaternion();
	MagRoundsLabel->SetWorldLocationAndRotation(MagazineWorld.TransformPosition(MagRoundsRel), (MagazineWorld.GetRotation() * FaceRight).GetNormalized());
	MagSpareLabel->SetWorldLocationAndRotation(MagazineWorld.TransformPosition(MagSpareRel), (MagazineWorld.GetRotation() * FaceRight).GetNormalized());
	if (Rounds != ShownRounds) { ShownRounds = Rounds; MagRoundsLabel->SetText(FText::FromString(Rounds)); }
	if (Spare != ShownSpare) { ShownSpare = Spare; MagSpareLabel->SetText(FText::FromString(Spare)); }
}

bool AContactSoldier::GetMagazineLabels(FString& OutRounds, FString& OutSpare) const
{
	OutRounds.Reset(); OutSpare.Reset();
	if (!CanReadMagazine()) { return false; }
	const int32 InMag = Weapon->GetRoundsInMagazine();
	const int32 Spare = Weapon->GetReserveRounds();
	const int32 SpareMags = FMath::DivideAndRoundUp(Spare, FMath::Max(1, Weapon->Spec.MagazineSize));
	OutRounds = FString::FromInt(InMag);
	OutSpare = Spare <= 0 ? FString(TEXT("NO MAGS")) : FString::Printf(TEXT("%d MAG%s"), SpareMags, SpareMags == 1 ? TEXT("") : TEXT("S"));
	return true;
}


void AContactSoldier::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AContactSoldier, bAiming, COND_SkipOwner);
	DOREPLIFETIME(AContactSoldier, FactionIndex);
	DOREPLIFETIME(AContactSoldier, RoleIndex);
	DOREPLIFETIME_CONDITION(AContactSoldier, bRepInspecting, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AContactSoldier, RepLeanQ, COND_SkipOwner);
	DOREPLIFETIME(AContactSoldier, RepVehicle);
	DOREPLIFETIME(AContactSoldier, RepLimpSerial);
	DOREPLIFETIME(AContactSoldier, RepLimpTenths);
}

// ---------------------------------------------------------------------------------------------------------------------
// Incapacitation, ragdoll and flinch
// ---------------------------------------------------------------------------------------------------------------------

bool AContactSoldier::IsLimp() const
{
	return GetWorld() && LimpUntil > GetWorld()->GetTimeSeconds();
}

bool AContactSoldier::IsIncapacitated() const
{
	return IsLimp() || (Medical && (Medical->IsDeadAnywhere() || Medical->IsUnconsciousAnywhere()));
}

bool AContactSoldier::CanUseWeapon() const
{
	if (IsIncapacitated() || IsMantling() || (Carry && Carry->IsCarrying()) || (Treat && Treat->IsTreating()) || (Build && Build->bBuilding)) { return false; }
	if (const AContactVehicle* V = GetVehicle())
	{
		return V->CanFireFromSeat(V->FindSeatOf(this));   // out of a helicopter's door, yes; out of a truck's cab, no
	}
	return true;
}

void AContactSoldier::GoLimp(float Seconds, const FVector& LaunchVelocity)
{
	if (!HasAuthority() || Seconds <= 0.f || !GetWorld()) { return; }
	LimpUntil = GetWorld()->GetTimeSeconds() + Seconds;
	RepLimpTenths = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Seconds * 10.f), 1, 255));
	++RepLimpSerial;
	SeenLimpSerial = RepLimpSerial;
	if (Carry) { Carry->Drop(); }
	SetAiming(false);
	if (!LaunchVelocity.IsNearlyZero()) { LaunchCharacter(LaunchVelocity, true, true); }
}

void AContactSoldier::OnRep_Limp()
{
	if (RepLimpSerial == SeenLimpSerial || !GetWorld()) { return; }
	SeenLimpSerial = RepLimpSerial;
	LimpUntil = GetWorld()->GetTimeSeconds() + RepLimpTenths * 0.1;
}

void AContactSoldier::UpdateRagdollState(bool bAlive)
{
	UContactSoldierBodyComponent* B = SoldierBody;
	if (!B || !B->IsBound()) { return; }
	const bool bUncon = Medical && Medical->IsUnconsciousAnywhere();
	const bool bWantLimp = bAlive && (bUncon || IsLimp());
	if (bWantLimp && !B->IsRagdoll())
	{
		// Out cold (or thrown): the body goes limp where it stands, shoved by the round that did it, carrying the speed it had.
		FVector Impulse = FVector::ZeroVector;
		FVector At = GetActorLocation();
		if (Medical && Medical->RepLastHitEnergyQ > 0 && !Medical->RepLastHitDirection.IsNearlyZero())
		{
			Impulse = FVector(Medical->RepLastHitDirection) * (Medical->RepLastHitEnergyQ * 16.f * 0.4f);
			At = FVector(Medical->RepLastHitLocation);
		}
		B->StartRagdoll(Impulse, At, GetVelocity());
		bTempRagdoll = B->IsRagdoll();
	}
	else if (!bWantLimp && bAlive && bTempRagdoll && B->IsRagdoll())
	{
		B->StopRagdoll();   // awake (or the throw is over): the body is brought back to the capsule and stands on the animation again
		bTempRagdoll = false;
	}
	if (B->IsRagdoll()) { B->SetLeash(GetActorLocation(), 90.f); }
}

void AContactSoldier::UpdateHitReaction(float DeltaSeconds)
{
	if (!Medical) { return; }
	const bool bDown = Medical->IsDeadAnywhere() || Medical->IsUnconsciousAnywhere();
	if (!bHitSerialInit)
	{
		SeenHitSerial = Medical->RepHitSerial;
		bHitSerialInit = true;
	}
	else if (Medical->RepHitSerial != SeenHitSerial)
	{
		SeenHitSerial = Medical->RepHitSerial;
		if (!bDown)
		{
			const FVector L = FRotator(0.f, GetActorRotation().Yaw, 0.f).UnrotateVector(FVector(Medical->RepLastHitDirection));
			HitReaction.Age = 0.f;
			HitReaction.StrengthDeg = FContactHitReaction::StrengthFromEnergy(Medical->RepLastHitEnergyQ * 16.f);
			HitReaction.PushHip = FVector2D(L.X, L.Y).GetSafeNormal();
			HitReaction.Region = Medical->RepLastHitRegion;
			if (IsLocallyControlled() && !IsNetMode(NM_DedicatedServer))
			{
				// Where it came from: the opposite of the way the round was travelling.
				ContactFeedback::PushDamage(-FVector(Medical->RepLastHitDirection), ContactFeedback::SeverityFromEnergy(Medical->RepLastHitEnergyQ * 16.f));
			}
		}
	}
	HitReaction.Age = bDown ? 99.f : HitReaction.Age + DeltaSeconds;
}

void AContactSoldier::SetAiming(bool bWantAim)
{
	if (bWantAim == bAiming) { return; }
	if (bWantAim && Medical && !Medical->GetModel().IsConscious()) { return; }
	bAiming = bWantAim;
	if (!HasAuthority()) { ServerSetAiming(bWantAim); }
}

void AContactSoldier::ServerSetAiming_Implementation(bool bWantAim) { bAiming = bWantAim; }

float AContactSoldier::GetSpreadMultiplier() const
{
	// Shouldered and still: the weapon's rated grouping. From the hip: about 5x as wide. Moving adds more.
	const float Stance = FMath::Lerp(5.f, 1.f, AimAlpha);
	const float Speed = static_cast<float>(GetVelocity().Size2D());
	const float Handling = ContactHandling::SpreadScale(Breath, GetBodyMotion().Fatigue);   // a held breath tightens it; tired, panting hands loosen it
	return Handling * Stance * (1.f + FMath::Clamp(Speed / 350.f, 0.f, 1.f) * FMath::Lerp(1.2f, 0.6f, AimAlpha));
}

void AContactSoldier::SetHoldBreath(bool bHold)
{
	if (bWantHoldBreath == bHold) { return; }
	bWantHoldBreath = bHold;
	if (!HasAuthority()) { ServerSetHoldBreath(bHold); }
}

void AContactSoldier::ServerSetHoldBreath_Implementation(bool bHold) { bWantHoldBreath = bHold; }
void AContactSoldier::ClientNotice_Implementation(const FString& Text) { if (GetNetMode() != NM_DedicatedServer) { ContactFeedback::PushNotice(Text); } }
void AContactSoldier::ServerSetLean_Implementation(int8 Q) { RepLeanQ = FMath::Clamp<int8>(Q, -100, 100); }

// -------------------------------------------------------------------------------------------------------------------- inspect
void AContactSoldier::StartInspect()
{
	if (bInspecting) { CancelInspect(); return; }   // pressing the key again puts the rifle back
	if (bAiming || !Weapon || ReloadPlayer.IsPlaying()) { return; }
	BeginInspectLocal();
	if (HasAuthority()) { bRepInspecting = true; } else if (IsLocallyControlled()) { ServerSetInspecting(true); }
}

void AContactSoldier::BeginInspectLocal()
{
	if (bInspecting) { return; }
	bInspecting = true;
	InspectPlayer.Start(ContactWeaponAnim::EClip::Inspect, InspectSeconds);
}

void AContactSoldier::CancelInspect()
{
	if (!bInspecting) { return; }
	bInspecting = false;
	InspectPlayer.Cancel();   // the magazine slides back and the rifle comes back to the carry in a fraction of a second
	if (HasAuthority()) { bRepInspecting = false; }
	else if (IsLocallyControlled()) { ServerSetInspecting(false); }
}

void AContactSoldier::ServerSetInspecting_Implementation(bool bOn)
{
	if (bOn) { BeginInspectLocal(); }
	else if (bInspecting) { bInspecting = false; InspectPlayer.Cancel(); }
	bRepInspecting = bOn;
}

void AContactSoldier::OnRep_Inspecting()
{
	if (IsLocallyControlled()) { return; }   // the owner's own state is the truth
	if (bRepInspecting) { BeginInspectLocal(); }
	else if (bInspecting) { bInspecting = false; InspectPlayer.Cancel(); }
}

void AContactSoldier::NotifyReloadStarted(float Seconds, bool bFromEmpty)
{
	CancelInspect();
	ReloadPlayer.Start(ContactWeaponAnim::EClip::Reload, Seconds, bFromEmpty);
}

FString AContactSoldier::GetInspectReadout() const
{
	// The numbers are only readable while the magazine is turned toward the eye.
	if (!CanReadMagazine()) { return FString(); }
	const int32 InMag = Weapon->GetRoundsInMagazine();
	const int32 Spare = Weapon->GetReserveRounds();
	const int32 MagSize = FMath::Max(1, Weapon->Spec.MagazineSize);
	const int32 SpareMags = FMath::DivideAndRoundUp(Spare, MagSize);
	FString Mag = InMag <= 0 ? FString(TEXT("Magazine empty")) : FString::Printf(TEXT("%d round%s in the magazine"), InMag, InMag == 1 ? TEXT("") : TEXT("s"));
	FString Pouches = Spare <= 0 ? FString(TEXT("no spare magazines")) : FString::Printf(TEXT("%d spare magazine%s"), SpareMags, SpareMags == 1 ? TEXT("") : TEXT("s"));
	return Mag + TEXT(", ") + Pouches;
}

// -------------------------------------------------------------------------------------------------------------------- faction
void AContactSoldier::SetRole(EContactRole NewRole)
{
	if (!HasAuthority()) { return; }
	RoleIndex = static_cast<uint8>(NewRole);
	ContactRoles::ApplyKit(this, NewRole);
}

void AContactSoldier::OnRep_Role() { ContactRoles::ApplyKit(this, GetRole()); }

void AContactSoldier::SetFaction(int32 Index)
{
	const uint8 Clean = static_cast<uint8>(ContactFactions::Sanitise(Index));
	if (HasAuthority()) { FactionIndex = Clean; }
	ApplyFaction();
}

void AContactSoldier::OnRep_Faction() { ApplyFaction(); }

void AContactSoldier::ApplyFaction()
{
	if (GetNetMode() == NM_DedicatedServer) { return; }
	const FContactFaction& F = GetFaction();
	ContactFactions::ApplyUniform(GetMesh(), F);
	if (SoldierBody && SoldierBody->IsBound()) { SoldierBody->SetUniformTint(F.Uniform); }
	ApplyFactionKit(F, WornGear, FlagStripes);
}

void AContactSoldier::ApplyFactionKit(const FContactFaction& F, const TArray<TObjectPtr<UProceduralMeshComponent>>& WornGear, const TArray<TObjectPtr<UProceduralMeshComponent>>& FlagStripes)
{
	auto TintComponent = [](UProceduralMeshComponent* C, const FLinearColor& Fabric)
	{
		if (!C) { return; }
		for (int32 i = 0; i < C->GetNumMaterials(); ++i)
		{
			UMaterialInterface* M = C->GetMaterial(i);
			if (!M || !M->GetName().Contains(TEXT("Fabric"))) { continue; }
			UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(M);
			if (!D) { D = UMaterialInstanceDynamic::Create(M, C); C->SetMaterial(i, D); }
			D->SetVectorParameterValue(TEXT("Tint"), Fabric);
		}
	};
	for (UProceduralMeshComponent* G : WornGear) { if (G) { TintComponent(G, G->GetName() == TEXT("Helmet") ? F.Helmet : F.Vest); } }
	// The flag patch: three bands, 7 cm x 4.5 cm, on the right of the chest plate.
	for (int32 i = 0; i < FlagStripes.Num(); ++i)
	{
		UProceduralMeshComponent* S = FlagStripes[i];
		if (!S) { continue; }
		const float Step = i - 1.f;   // -1, 0, +1
		// The real soldier's chest stands further out than the code-built carrier the patch was sized for (its carrier component is hidden then).
		const bool bRealBody = WornGear.IsValidIndex(1) && WornGear[1] && !WornGear[1]->IsVisible();
		const float Out = bRealBody ? 19.5f : 13.9f, Side = bRealBody ? 9.5f : 11.5f, Up = bRealBody ? 13.f : 6.f;
		if (F.bFlagVertical) { S->SetRelativeLocation(FVector(Out, Side + Step * 2.33f, Up)); S->SetRelativeScale3D(FVector(1.f, 1.17f, 2.25f)); }
		else { S->SetRelativeLocation(FVector(Out, Side, Up - Step * 1.5f)); S->SetRelativeScale3D(FVector(1.f, 3.5f, 0.75f)); }
		TintComponent(S, F.Flag[i]);
	}
}