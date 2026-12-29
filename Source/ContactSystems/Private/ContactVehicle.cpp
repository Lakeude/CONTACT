// CONTACT - ContactSystems: vehicle (body, model, seats, cameras). The dynamics of each kind are in ContactVehicleDynamics.cpp.

#include "ContactVehicle.h"
#include "ContactCharacter.h"
#include "ContactSoldier.h"
#include "ContactCarry.h"
#include "ContactTreat.h"
#include "ContactBuild.h"
#include "ContactMedical.h"
#include "ContactTerrain.h"
#include "ContactMovementComponent.h"
#include "ContactMeshKit.h"
#include "ContactAudio.h"
#include "ContactFlight.h"
#include "ContactFx.h"
#include "ContactSurface.h"
#include "ContactDestruction.h"
#include "ContactDamage.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ContactRecordingComponent.h"
#include "ContactWeather.h"
#include "ContactLog.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"

using namespace ContactVehicles;

AContactVehicle::AContactVehicle()
{
	AutoPossessAI = EAutoPossessAI::Disabled;   // a vehicle is driven by a human or not at all; the engine must never give it an AI controller
	AIControllerClass = nullptr;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	bReplicates = true;
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(60.f);

	Chassis = CreateDefaultSubobject<UBoxComponent>(TEXT("Chassis"));
	Chassis->SetBoxExtent(FVector(280.f, 98.f, 38.f));
	Chassis->SetCollisionProfileName(TEXT("PhysicsActor"));
	Chassis->SetSimulatePhysics(true);
	Chassis->SetLinearDamping(0.0f); // air and rolling drag are modelled explicitly
	Chassis->SetAngularDamping(0.8f);
	Chassis->SetMassOverrideInKg(NAME_None, MassKg, true);
	Chassis->BodyInstance.COMNudge = FVector(20.f, 0.f, -26.f);
	Chassis->SetNotifyRigidBodyCollision(true);
	SetRootComponent(Chassis);

	BodyMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(Chassis);
	BodyMesh->SetRelativeLocation(FVector(0.f, 0.f, -30.f));
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InteriorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("InteriorMesh"));
	InteriorMesh->SetupAttachment(Chassis);
	InteriorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InteriorMesh->SetCastShadow(true);
	InteriorWheelMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("InteriorWheelMesh"));
	InteriorWheelMesh->SetupAttachment(Chassis);
	InteriorWheelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InteriorWheelMesh->SetCastShadow(true);
	CabinLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("CabinLight"));
	CabinLight->SetupAttachment(Chassis);
	CabinLight->SetIntensityUnits(ELightUnits::Candelas);
	CabinLight->SetIntensity(0.22f);
	CabinLight->SetLightColor(FColor(198, 224, 212));
	CabinLight->SetAttenuationRadius(145.f);
	CabinLight->SetSourceRadius(16.f);
	CabinLight->SetCastShadows(false);
	CabinLight->SetVisibility(false);
	ModelRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ModelRoot"));
	ModelRoot->SetupAttachment(Chassis);
	ModelRoot->SetRelativeLocation(FVector(0.f, 0.f, -118.5f));   // the model's origin is its ground contact (ApplySpec sets the real value)
	HeliHullMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("HeliHullMesh"));
	HeliHullMesh->SetupAttachment(ModelRoot);
	HeliHullMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeliMainRotorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("HeliMainRotorMesh"));
	HeliMainRotorMesh->SetupAttachment(ModelRoot);
	HeliMainRotorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeliTailRotorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("HeliTailRotorMesh"));
	HeliTailRotorMesh->SetupAttachment(ModelRoot);
	HeliTailRotorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	for (int32 i = 0; i < 4; ++i)
	{
		WheelMesh[i] = CreateDefaultSubobject<UProceduralMeshComponent>(*FString::Printf(TEXT("Wheel%d"), i));
		WheelMesh[i]->SetupAttachment(Chassis);
		WheelMesh[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	DriverCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("DriverCamera"));
	DriverCamera->SetupAttachment(Chassis);
	DriverCamera->SetRelativeLocation(FVector(70.f, -38.f, 58.f));
	DriverCamera->bUsePawnControlRotation = true;
	DriverCamera->SetAutoActivate(false);
	Recording = CreateDefaultSubobject<UContactRecordingComponent>(TEXT("Recording"));
}

void AContactVehicle::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactVehicle, Seats);
	DOREPLIFETIME(AContactVehicle, VehicleSlug);
	DOREPLIFETIME(AContactVehicle, RotorSpeed);
	DOREPLIFETIME(AContactVehicle, Collective);
	DOREPLIFETIME(AContactVehicle, bEngineRequested);
	DOREPLIFETIME(AContactVehicle, AirframeHealth);
	DOREPLIFETIME(AContactVehicle, RotorHealth);
	DOREPLIFETIME(AContactVehicle, PartHealth);
	DOREPLIFETIME_CONDITION(AContactVehicle, GunRounds, COND_OwnerOnly);
	DOREPLIFETIME(AContactVehicle, BuildCargo);
	DOREPLIFETIME(AContactVehicle, AmmoCargo);
	DOREPLIFETIME(AContactVehicle, FuelCargo);
	DOREPLIFETIME(AContactVehicle, MedicalCargo);
	DOREPLIFETIME(AContactVehicle, Fuel);
}

AContactVehicle* AContactVehicle::SpawnVehicle(UWorld* World, const FString& Slug, const FVector& GroundLocation, const FRotator& Rotation)
{
	if (!World) { return nullptr; }
	const FSpec* S = ContactVehicles::Find(Slug);
	if (!S) { UE_LOG(LogContact, Warning, TEXT("Vehicle: no vehicle called '%s'"), *Slug); return nullptr; }
	const ContactVehicles::FGeometry G = BuildGeometry(*S);
	const float Rest = G.bValid ? static_cast<float>(G.OriginModelCm.Z) : 120.f;
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactVehicle* V = World->SpawnActorDeferred<AContactVehicle>(StaticClass(), FTransform(Rotation, GroundLocation + FVector(0, 0, Rest + 25.f)), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!V) { return nullptr; }
	V->VehicleSlug = Slug;
	V->ApplySpec();
	// The chassis origin is the centre of the collision box, which is not the model origin: put the box where the model's yaw says it is.
	const FVector Off = FRotator(0, Rotation.Yaw, 0).RotateVector(FVector(G.bValid ? static_cast<float>(G.OriginModelCm.X) : 0.f, 0.f, 0.f));
	V->FinishSpawning(FTransform(Rotation, GroundLocation + Off + FVector(0, 0, Rest + 25.f)));
	V->SpawnXform = V->GetActorTransform();   // pad for heli respawn after a wreck
	// On a streamed terrain a vehicle may be spawned kilometres from anybody, where the ground has no collision yet: it waits, weightless, until it does.
	if (V->HasAuthority() && AContactTerrainStreamer::AnyTerrainWithoutCollisionAt(World, V->GetActorLocation()))
	{
		V->bAwaitingGround = true;
		V->Chassis->SetSimulatePhysics(false);
	}
	return V;
}

void AContactVehicle::ApplySpec()
{
	if (bSpecApplied) { return; }
	Spec = ContactVehicles::Find(VehicleSlug);
	if (!Spec) { Spec = ContactVehicles::Find(TEXT("military-utility-vehicle")); }
	Geo = BuildGeometry(*Spec);
	if (!Geo.bValid)
	{
		// No sidecar for the model (not imported on this machine): the cargo truck's own numbers, so it still drives.
		Geo.BoxHalf = FVector(280, 98, 38);
		Geo.OriginModelCm = FVector(0, 0, 118.5f);
		Geo.ModelRootZ = -118.5f;
		Geo.ComLocal = FVector(20, 0, -26);
		const float FrontX = 155.f, RearX = -170.f, Y = 93.f;
		for (int32 i = 0; i < 4; ++i)
		{
			FWheelDef W; W.ModelCm = FVector(i < 2 ? FrontX : RearX, (i % 2 == 0) ? -Y : Y, 47.f); W.RadiusCm = 47.f; W.bSteer = i < 2; W.bDriven = i >= 2; W.LoadShare = 0.25f;
			Geo.Wheels.Add(W);
		}
		Geo.bValid = true;
	}
	bSpecApplied = true;

	// tuning
	MassKg = Spec->MassKg;
	EngineTorqueMaxNm = Spec->EngineTorqueNm; IdleRpm = Spec->IdleRpm; RedlineRpm = Spec->RedlineRpm; GovernorMS = Spec->GovernorMS; DragCdA = Spec->DragCdA;
	GearRatios = Spec->Gears; FinalDrive = Spec->FinalDrive; ReverseRatio = Spec->ReverseRatio;
	MaxSteerDeg = Spec->MaxSteerDeg; TyreFriction = Spec->TyreFriction;
	SuspensionRestCm = ContactVehicles::SuspensionRestCm; SuspensionTravelCm = ContactVehicles::SuspensionTravelCm;
	EngineRpm = IdleRpm;
	const int32 N = Geo.Wheels.Num();
	MaxBrakeForcePerWheelN = Spec->BrakePerWheelN > 0.f ? Spec->BrakePerWheelN : (N > 0 ? MassKg * 0.9f * 9.81f / N : 0.f);
	WheelRadiusCm = N > 0 ? Geo.Wheels[0].RadiusCm : 47.f;
	SpringRateNPerM = Spec->SpringRateNPerM; DamperNsPerM = Spec->DamperNsPerM;

	Wheels.Reset();
	for (const FWheelDef& D : Geo.Wheels)
	{
		FWheel W;
		W.RadiusCm = D.RadiusCm;
		W.MountLocal = FVector(D.ModelCm.X - Geo.OriginModelCm.X, D.ModelCm.Y, D.RadiusCm + MountAboveWheelCm - Geo.OriginModelCm.Z);
		W.bFront = D.bSteer; W.bDriven = D.bDriven; W.Side = D.Side;
		const float Share = D.LoadShare > 0.f ? D.LoadShare : 1.f / FMath::Max(1, N);
		W.SpringN = Spec->SpringRateNPerM > 0.f ? Spec->SpringRateNPerM : Share * MassKg * 9.81f / (SettledCompressionCm * 0.01f);
		W.DamperN = Spec->DamperNsPerM > 0.f ? Spec->DamperNsPerM : 0.8f * FMath::Sqrt(W.SpringN * Share * MassKg);
		Wheels.Add(W);
	}

	// the body
	Chassis->SetBoxExtent(Geo.BoxHalf);
	Chassis->BodyInstance.COMNudge = Geo.ComLocal;
	Chassis->SetMassOverrideInKg(NAME_None, MassKg, true);
	// A helicopter's own rate holding comes from the flight model (StepHelicopter); the engine's damping is only what the air does to a hull.
	Chassis->SetAngularDamping(Spec->Kind == EKind::Helicopter ? 0.15f : (Spec->Kind == EKind::Aircraft ? 0.3f : (Spec->Kind == EKind::Tracked ? 1.0f : 0.8f)));
	ModelRoot->SetRelativeLocation(FVector(-Geo.OriginModelCm.X, 0.f, Geo.ModelRootZ));
	DriverCamera->SetRelativeLocation(Geo.ToLocal(Spec->EyeCm));
	if (Spec->Kind == EKind::Helicopter)
	{
		const ContactFlight::FHeliTuning& H = ContactFlight::Heli(Spec->Slug);
		HeliRotorRadiusCm = H.RotorRadiusCm > 0.f ? H.RotorRadiusCm : 480.f;
		const FContactModelNode* Hub = ContactAssets::GetDef(Spec->Slug).Find(TEXT("main_rotor"));
		HeliHubLocal = Hub ? Geo.ToLocal(Hub->PivotCm) : FVector(0.f, 0.f, Geo.BoxHalf.Z + 100.f);
		if (H.RotorHubHeightCm > 0.f) { HeliHubLocal.Z = Geo.ToLocal(FVector(0.f, 0.f, H.RotorHubHeightCm)).Z; }
		// The pilot's eyes are bolted to the airframe: the horizon must tilt when the aircraft does (that is the whole feedback of cyclic
		// flight), so the view does not follow the control rotation. Looking about is an offset from the aircraft (AddHeliLook).
		DriverCamera->bUsePawnControlRotation = false;
	}
}

bool AContactVehicle::TakeBuildCargo(int32 Amount, int32& OutTaken)
{
	OutTaken = 0;
	if (!HasAuthority() || Amount <= 0 || BuildCargo <= 0) { return false; }
	OutTaken = FMath::Min(Amount, BuildCargo);
	BuildCargo -= OutTaken;
	return OutTaken > 0;
}

bool AContactVehicle::TakeAmmoCargo(int32 Amount, int32& OutTaken)
{
	OutTaken = 0;
	if (!HasAuthority() || Amount <= 0 || AmmoCargo <= 0) { return false; }
	OutTaken = FMath::Min(Amount, AmmoCargo);
	AmmoCargo -= OutTaken;
	return OutTaken > 0;
}

void AContactVehicle::BeginPlay()
{
	Super::BeginPlay();
	ApplySpec();
	SpawnXform = GetActorTransform();
	RearmGun();
	if (HasAuthority() && BuildCargo == 0 && AmmoCargo == 0)
	{
		ContactBuild::DefaultCargo(VehicleSlug, BuildCargo, AmmoCargo);
	}
	bForceDoorsOpen = FParse::Param(FCommandLine::Get(), TEXT("ContactOpenDoors"));
	if (GetNetMode() != NM_DedicatedServer)
	{
		Model = ContactAssets::Spawn(this, ModelRoot, Spec->Slug, ContactAssets::ECollision::None, true);
		WheelBaseRel.Init(FVector::ZeroVector, Wheels.Num());
		SteerPivotOf.Init(NAME_None, Wheels.Num());
		bool bAllWheels = Model.Meshes.Num() > 0 && Model.MissingMeshes == 0;
		for (int32 i = 0; i < Wheels.Num(); ++i)
		{
			const FName Pivot = Geo.Wheels[i].Pivot;
			USceneComponent* P = Pivot.IsNone() ? nullptr : Model.Pivot(Pivot);
			if (P)
			{
				WheelBaseRel[i] = P->GetRelativeLocation();
				const FString Name = Pivot.ToString();
				if (Wheels[i].bFront && Name.Len() >= 2)
				{
					const FName Steer(*(TEXT("steer_") + Name.Right(2)));
					if (Model.Pivot(Steer)) { SteerPivotOf[i] = Steer; }
				}
			}
			else if (!Pivot.IsNone()) { bAllWheels = false; }
		}
		if (!bAllWheels && Spec->Slug == TEXT("military-utility-vehicle"))
		{
			// Imported model unavailable or incomplete: tear it down and use the procedural truck.
			for (UStaticMeshComponent* M : Model.Meshes) { if (M) { M->DestroyComponent(); } }
			Model = FContactModelInstance();
			ContactModels::BuildTruckBody().Build(BodyMesh, true);   // (switched on only for weapons: KeepWeaponSolid)
			const FContactMeshKit Wheel = ContactModels::BuildWheel(WheelRadiusCm, 30.f);
			for (int32 i = 0; i < 4; ++i)
			{
				Wheel.Build(WheelMesh[i], false);
			}
		}
		// Imported helicopters (Mil Mi-8 & Mil Mi-24 Hind) have their own textured cockpits & single-sided hulls.
		if (Spec->Slug != TEXT("utility-helicopter") && Spec->Slug != TEXT("light-helicopter"))
		{
			BuildInterior();
		}
		Recording->SetTargetCamera(DriverCamera);
	}
	Chassis->SetMassOverrideInKg(NAME_None, MassKg, true);
	ActivateCabinCamera();
}

void AContactVehicle::BuildInterior()
{
	if (!InteriorMesh || !Spec || GetNetMode() == NM_DedicatedServer) { return; }
	FContactMeshKit Kit;
	auto MakeSec = [&](FName Name) -> FContactMeshSection&
	{
		FContactMeshSection& S = Kit.Section(Name);
		S.MaterialName = Name;
		S.bCollide = false;
		return S;
	};
	FContactMeshSection& Leather   = MakeSec(TEXT("Veh_DashLeather"));  // 4K pebbled charcoal dash, bolsters, steering rim
	FContactMeshSection& Perf      = MakeSec(TEXT("Veh_PerfLeather"));  // 4K ventilated perforated leather (seat centers, grips)
	FContactMeshSection& Fabric    = MakeSec(TEXT("Veh_SeatFabric"));   // 4K woven dark olive/charcoal upholstery & inserts
	FContactMeshSection& Headliner = MakeSec(TEXT("Veh_Headliner"));    // 4K soft lighter-grey cloth roof liner & sun visors
	FContactMeshSection& Rubber    = MakeSec(TEXT("Veh_Rubber"));       // 4K ribbed floor mats, pedal pads, shifter boot, seals
	FContactMeshSection& Metal     = MakeSec(TEXT("Veh_BrushedMetal")); // 4K brushed aluminum bezels, column, switches, frames
	FContactMeshSection& Chrome    = MakeSec(TEXT("Veh_Chrome"));       // mirror chrome handles, latches, rings, badges
	FContactMeshSection& Stitch    = MakeSec(TEXT("Veh_Stitch"));       // contrast tan double-stitching piping along seams
	FContactMeshSection& Gauges    = MakeSec(TEXT("Veh_Gauges"));       // 4K backlit 3-dial instrument cluster (tach/speedo/temp)
	FContactMeshSection& Mfd       = MakeSec(TEXT("Veh_MFD"));          // 4K glowing tactical green MFD / GPS screen
	FContactMeshSection& Climate   = MakeSec(TEXT("Veh_Climate"));      // 4K backlit dual-zone HVAC / 4WD / switch panel
	FContactMeshSection& Dome      = MakeSec(TEXT("Veh_DomeLamp"));     // subtle warm dome/console glow (overridden below)
	FContactMeshSection& StartBtn  = MakeSec(TEXT("Veh_StartBtn"));     // illuminated red push-to-start ignition button

	const FVector Eye = Geo.ToLocal(Spec->EyeCm);
	const float CabHalfW = FMath::Clamp(static_cast<float>(Geo.BoxHalf.Y) * 0.76f, 54.f, 96.f);
	const bool bTracked = (Spec->Kind == EKind::Tracked);
	const bool bHeli = (Spec->Kind == EKind::Helicopter);
	const float FloorZ = Eye.Z - 92.f;

	// Floor pan, ribbed rubber floor mats, & transmission tunnel.
	const float CabFrontX = Eye.X + (bTracked ? 46.f : (bHeli ? 74.f : 60.f));
	float CabRearX = Eye.X - 68.f;
	for (const FVector& SModel : Spec->Seats)
	{
		const FVector SL = Geo.ToLocal(SModel);
		CabRearX = FMath::Min(CabRearX, static_cast<float>(SL.X) - 36.f);
	}
	const float CabLen = FMath::Clamp(CabFrontX - CabRearX, 115.f, bHeli ? 400.f : 270.f);
	const float CabMidX = CabFrontX - CabLen * 0.5f;
	Rubber.AddBox(FTransform(FVector(CabMidX, 0.f, FloorZ)), FVector(CabLen * 0.5f, CabHalfW, 2.5f));
	// Raised ribbed rubber footwell mats + textured tread strips on driver & passenger sides.
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const float MatY = Side * (CabHalfW * 0.48f);
		Rubber.AddBox(FTransform(FVector(Eye.X + 26.f, MatY, FloorZ + 2.8f)), FVector(24.f, 20.f, 0.7f));
		for (int32 r = -4; r <= 4; ++r)
		{
			Rubber.AddBox(FTransform(FVector(Eye.X + 26.f + r * 4.5f, MatY, FloorZ + 3.6f)), FVector(0.8f, 17.5f, 0.35f));
		}
	}
	// Sloped firewall toe-board at the very front of the footwell.
	Rubber.AddBox(FTransform(FRotator(-34.f, 0.f, 0.f), FVector(CabFrontX + 2.f, 0.f, FloorZ + 18.f)), FVector(2.5f, CabHalfW - 2.f, 22.f));

	// Rear bulkhead wall behind the cabin (closes off the back so you never see through into empty space).
	if (!bHeli)
	{
		Leather.AddBox(FTransform(FVector(CabRearX, 0.f, FloorZ + 36.f)), FVector(2.5f, CabHalfW - 1.f, 36.f));
		// Rear window sill trim.
		Rubber.AddBox(FTransform(FVector(CabRearX + 2.f, 0.f, FloorZ + 72.f)), FVector(3.5f, CabHalfW - 2.f, 2.2f));
	}

	// Contoured bucket seats (slide rails, padded base, thigh bolsters, lumbar & shoulder wings, dual headrest rods, seatbelts).
	for (int32 si = 0; si < Spec->Seats.Num(); ++si)
	{
		const FVector SL = Geo.ToLocal(Spec->Seats[si]);
		const float SZ = static_cast<float>(SL.Z) - 18.f;
		const float RailH = FMath::Max(6.f, (SZ - FloorZ) * 0.44f);
		const float RailZ = (SZ + FloorZ) * 0.5f;
		// Twin steel seat-slide rails + pedestal crossbar.
		for (int32 r = -1; r <= 1; r += 2)
		{
			Metal.AddBox(FTransform(FVector(SL.X + 2.f, SL.Y + r * 14.f, RailZ)), FVector(19.f, 1.8f, RailH));
		}
		Metal.AddBox(FTransform(FVector(SL.X + 2.f, SL.Y, RailZ + RailH * 0.35f)), FVector(14.f, 15.f, 2.f));
		// Seat cushion center insert (4K perforated ventilated leather) + sculpted rounded leather thigh bolsters + contrast stitching.
		Perf.AddProfile(FTransform(FRotator(3.f, 0.f, 0.f), FVector(SL.X + 4.f, SL.Y, SZ)), -20.0, 21.0, 16.5, 4.8, 17.5, 5.2, 4.5, 16, true);
		for (int32 r = -1; r <= 1; r += 2)
		{
			Leather.AddProfile(FTransform(FRotator(4.f, 0.f, 0.f), FVector(SL.X + 4.f, SL.Y + r * 18.5f, SZ + 2.2f)), -19.0, 20.0, 4.2, 5.2, 4.5, 5.8, 3.0, 12, true);
			Stitch.AddBox(FTransform(FRotator(4.f, 0.f, 0.f), FVector(SL.X + 4.f, SL.Y + r * 15.6f, SZ + 5.6f)), FVector(18.5f, 0.28f, 0.25f));
		}
		// Backrest angled 12 deg back: perforated center panel + quilted horizontal ribs + lumbar cushion + side bolsters + shoulder wings.
		const FTransform BackT(FRotator(-12.f, 0.f, 0.f), FVector(SL.X - 18.f, SL.Y, SZ + 27.f));
		Perf.AddBox(BackT, FVector(4.6f, 15.5f, 25.f));
		Fabric.AddBox(BackT * FTransform(FVector(2.2f, 0.f, -10.f)), FVector(2.8f, 14.f, 7.5f)); // lumbar pad
		for (int32 q = -2; q <= 2; ++q)
		{
			Stitch.AddBox(BackT * FTransform(FVector(4.7f, 0.f, q * 7.2f)), FVector(0.22f, 13.8f, 0.25f));
		}
		for (int32 r = -1; r <= 1; r += 2)
		{
			Leather.AddBox(BackT * FTransform(FVector(2.5f, r * 17.5f, -2.f)), FVector(5.8f, 4.2f, 22.f));
			Stitch.AddBox(BackT * FTransform(FVector(5.8f, r * 14.6f, -2.f)), FVector(0.24f, 0.26f, 21.f));
			Leather.AddBox(BackT * FTransform(FVector(1.8f, r * 14.5f, 20.f)), FVector(4.8f, 5.5f, 5.f)); // shoulder wing
		}
		// Dual chrome headrest support rods + contoured leather headrest.
		for (int32 r = -1; r <= 1; r += 2)
		{
			Chrome.AddCylinder(FTransform(FRotator(78.f, 0.f, 0.f), FVector(SL.X - 22.f, SL.Y + r * 6.f, SZ + 51.f)), 0.0, 7.5, 0.75, 0.75, 8, true);
		}
		Leather.AddProfile(FTransform(FRotator(-6.f, 0.f, 0.f), FVector(SL.X - 22.f, SL.Y, SZ + 61.f)), -4.5, 4.8, 10.5, 7.5, 9.5, 6.8, 3.5, 14, true);
		// Red/dark seatbelt buckle & shoulder webbing hint on outer edge.
		const float OuterSign = (SL.Y < 0.f) ? -1.f : 1.f;
		Metal.AddBox(FTransform(FVector(SL.X - 6.f, SL.Y - OuterSign * 21.f, SZ + 6.f)), FVector(2.5f, 1.4f, 4.f));
		Rubber.AddBox(BackT * FTransform(FVector(5.2f, OuterSign * 11.f, 8.f)), FVector(0.5f, 2.2f, 18.f));
	}

	// Sculpted door cards (kept below Eye.Z so side windows stay wide open; open troop-bay sides left clear on Black Hawk).
	const float DoorTopZ = Eye.Z - (bTracked ? 14.f : 31.f);
	const float DoorH = FMath::Max(16.f, DoorTopZ - FloorZ);
	const float DoorFrontX = CabFrontX - 4.f;
	const float DoorRearX = (bHeli && bCustomHeliMesh) ? (Eye.X - 58.f) : (CabRearX + 2.f);
	const float DoorLen = FMath::Max(40.f, DoorFrontX - DoorRearX);
	const float DoorMidX = DoorFrontX - DoorLen * 0.5f;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const float WallY = Side * (CabHalfW - 2.f);
		// Main leather door card + brushed-metal accent strip + perforated leather inset + rubber sill weatherseal.
		Leather.AddBox(FTransform(FVector(DoorMidX, WallY, FloorZ + DoorH * 0.5f)), FVector(DoorLen * 0.5f, 2.4f, DoorH * 0.5f));
		Perf.AddBox(FTransform(FVector(DoorMidX, WallY - Side * 2.4f, DoorTopZ - 11.f)), FVector(DoorLen * 0.44f, 0.8f, 8.f));
		Metal.AddBox(FTransform(FVector(DoorMidX, WallY - Side * 2.8f, DoorTopZ - 3.2f)), FVector(DoorLen * 0.46f, 0.6f, 1.3f));
		Rubber.AddBox(FTransform(FVector(DoorMidX, WallY - Side * 1.8f, DoorTopZ + 0.8f)), FVector(DoorLen * 0.5f, 3.2f, 1.4f));
		// Padded armrest with window-switch bezel, lower map pocket, round speaker grille, & chrome pull handle.
		Leather.AddProfile(FTransform(FVector(Eye.X - 4.f, WallY - Side * 5.8f, DoorTopZ - 16.f)), -19.0, 19.0, 3.8, 3.0, 3.8, 3.0, 3.5, 12, true);
		Metal.AddBox(FTransform(FVector(Eye.X + 7.f, WallY - Side * 6.0f, DoorTopZ - 12.6f)), FVector(5.5f, 1.8f, 0.5f));
		Leather.AddBox(FTransform(FVector(Eye.X + 4.f, WallY - Side * 4.5f, FloorZ + 11.f)), FVector(20.f, 2.4f, 7.5f));
		Metal.AddDisc(FTransform(FVector(Eye.X + 28.f, WallY - Side * 2.8f, FloorZ + 14.f)), -0.6, 0.6, 8.2, 16);
		Rubber.AddDisc(FTransform(FVector(Eye.X + 28.f, WallY - Side * 3.1f, FloorZ + 14.f)), -0.3, 0.3, 6.8, 14);
		Chrome.AddBox(FTransform(FVector(Eye.X + 18.f, WallY - Side * 4.2f, DoorTopZ - 6.5f)), FVector(6.5f, 1.2f, 1.5f));
		Metal.AddBox(FTransform(FVector(Eye.X + 18.f, WallY - Side * 3.0f, DoorTopZ - 6.5f)), FVector(8.5f, 0.9f, 3.2f));
	}

	// Soft cloth headliner + overhead console with map lights + dual hinged sun visors.
	const float RoofZ = Eye.Z + (bHeli ? 32.f : 23.f);
	Headliner.AddBox(FTransform(FVector(CabMidX - 6.f, 0.f, RoofZ)), FVector(CabLen * 0.45f, CabHalfW - 2.f, 2.2f));
	Leather.AddBox(FTransform(FVector(Eye.X + 14.f, 0.f, RoofZ - 3.6f)), FVector(20.f, 11.f, 2.2f));
	for (int32 s = -1; s <= 1; s += 2)
	{
		Dome.AddBox(FTransform(FVector(Eye.X + 20.f, s * 4.5f, RoofZ - 5.9f)), FVector(2.2f, 2.2f, 0.35f));
		Headliner.AddBox(FTransform(FRotator(-22.f, 0.f, 0.f), FVector(Eye.X + 34.f, s * (CabHalfW * 0.46f), RoofZ - 4.2f)), FVector(7.5f, 19.f, 0.9f));
	}
	if (bHeli)
	{
		// Helicopter overhead breaker/avionics switch panel with toggle switches.
		Metal.AddBox(FTransform(FRotator(10.f, 0.f, 0.f), FVector(Eye.X + 22.f, 0.f, RoofZ - 6.2f)), FVector(24.f, 14.f, 1.4f));
		for (int32 r = 0; r < 5; ++r)
		{
			for (int32 c = -2; c <= 2; ++c)
			{
				Chrome.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X + 6.f + r * 7.f, c * 4.4f, RoofZ - 8.2f)), 0.0, 1.8, 0.35, 0.35, 6, true);
			}
		}
	}

	// Layered sculpted dashboard (kept strictly below Eye.Z - 26 so forward windshield sightline is wide open).
	const float DashX = Eye.X + (bTracked ? 34.f : (bHeli ? 46.f : 44.f));
	const float DashZ = Eye.Z - (bTracked ? 20.f : (bHeli ? 28.f : 30.f));
	Leather.AddProfile(FTransform(FVector(DashX, 0.f, DashZ)), -17.0, 18.0, CabHalfW - 1.f, 12.5, CabHalfW - 1.f, 13.5, 4.5, 16, true);
	// Sloped glare-shield upper dash cowl + contrast tan stitching seam + brushed-metal horizontal accent inlay strip.
	Leather.AddBox(FTransform(FRotator(-8.f, 0.f, 0.f), FVector(DashX + 2.f, 0.f, DashZ + 12.2f)), FVector(16.5f, CabHalfW - 2.f, 2.4f));
	Stitch.AddBox(FTransform(FRotator(-8.f, 0.f, 0.f), FVector(DashX - 13.8f, 0.f, DashZ + 14.3f)), FVector(0.28f, CabHalfW - 3.f, 0.25f));
	Metal.AddBox(FTransform(FVector(DashX - 16.5f, 0.f, DashZ + 4.5f)), FVector(0.9f, CabHalfW - 3.f, 2.2f));
	// Windshield defroster vent grille & resting wiper blades just past the dash brow.
	Rubber.AddBox(FTransform(FVector(DashX + 12.f, 0.f, DashZ + 13.2f)), FVector(2.8f, CabHalfW - 14.f, 0.5f));
	if (!bTracked && !bHeli)
	{
		for (int32 w = 0; w < 2; ++w)
		{
			Rubber.AddBox(FTransform(FRotator(0.f, 4.f, 0.f), FVector(DashX + 19.f, (w == 0 ? -24.f : 18.f), DashZ + 13.5f)), FVector(0.8f, 22.f, 0.8f));
		}
	}
	// Lower knee bolster & passenger-side glovebox + chrome latch + rugged grab handle.
	Leather.AddBox(FTransform(FRotator(14.f, 0.f, 0.f), FVector(DashX - 11.f, 0.f, DashZ - 14.f)), FVector(6.f, CabHalfW - 3.f, 6.f));
	const float PassSign = (Eye.Y < 0.f) ? 1.f : -1.f;
	const float PassY = PassSign * (CabHalfW * 0.48f);
	Leather.AddBox(FTransform(FVector(DashX - 16.2f, PassY, DashZ - 5.f)), FVector(1.5f, 19.f, 7.f));
	Chrome.AddBox(FTransform(FVector(DashX - 17.8f, PassY - PassSign * 8.f, DashZ + 0.2f)), FVector(0.9f, 3.8f, 1.1f));
	Leather.AddCylinder(FTransform(FRotator(0.f, 90.f, 0.f), FVector(DashX - 20.5f, PassY - 12.f, DashZ + 9.2f)), 0.0, 24.0, 1.7, 1.7, 10, true);
	for (int32 e = -1; e <= 1; e += 2)
	{
		Metal.AddBox(FTransform(FVector(DashX - 18.f, PassY + e * 12.f, DashZ + 9.2f)), FVector(3.f, 1.8f, 2.2f));
	}
	// 4 slatted HVAC air vents across the dash.
	for (const float Vy : { -(CabHalfW - 12.f), -16.f, 16.f, (CabHalfW - 12.f) })
	{
		Rubber.AddBox(FTransform(FVector(DashX - 16.8f, Vy, DashZ + 7.f)), FVector(0.9f, 4.8f, 2.6f));
		for (int32 s = -1; s <= 1; ++s)
		{
			Metal.AddBox(FTransform(FVector(DashX - 17.7f, Vy, DashZ + 7.f + s * 1.1f)), FVector(0.35f, 4.2f, 0.28f));
		}
	}

	// Instrument binnacle hood + 4K backlit 3-dial gauge cluster (Veh_Gauges) + aligned chrome bezel rings.
	Leather.AddProfile(FTransform(FVector(DashX - 5.f, Eye.Y, DashZ + 14.5f)), -12.0, 11.0, 19.5, 6.4, 20.5, 5.4, 3.2, 16, true);
	Stitch.AddBox(FTransform(FVector(DashX - 16.5f, Eye.Y, DashZ + 19.8f)), FVector(0.24f, 17.5f, 0.22f));
	Gauges.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 16.2f, Eye.Y, DashZ + 12.0f)), FVector(0.45f, 16.0f, 6.2f));
	for (int32 g = -1; g <= 1; ++g)
	{
		const double R = (g == 0) ? 4.4 : 3.4;
		Chrome.AddCylinder(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 17.0f, Eye.Y + g * 10.3f, DashZ + 11.8f)), -0.65, 0.65, R, R, 18, false);
	}
	if (bHeli)
	{
		// Co-pilot instrument binnacle + second glowing MFD on helicopter flight deck.
		Leather.AddProfile(FTransform(FVector(DashX - 5.f, -Eye.Y, DashZ + 14.5f)), -12.0, 11.0, 19.5, 6.2, 20.5, 5.2, 3.2, 16, true);
		Gauges.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 16.2f, -Eye.Y, DashZ + 11.8f)), FVector(0.45f, 15.8f, 5.6f));
		Mfd.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 16.6f, Eye.Y + 21.f, DashZ + 1.5f)), FVector(0.45f, 7.5f, 6.0f));
	}

	// Center console + padded lid with stitching + 4K tactical MFD + 4K backlit HVAC/4WD panel + rotary knobs + push-to-start + cupholders.
	Leather.AddBox(FTransform(FVector(Eye.X + 4.f, 0.f, FloorZ + 17.f)), FVector(46.f, 12.5f, 17.f));
	Leather.AddProfile(FTransform(FVector(Eye.X - 24.f, 0.f, FloorZ + 35.5f)), -18.0, 18.0, 11.8, 3.0, 11.8, 3.0, 3.8, 12, true);
	for (int32 s = -1; s <= 1; s += 2)
	{
		Stitch.AddBox(FTransform(FVector(Eye.X - 24.f, s * 9.8f, FloorZ + 38.6f)), FVector(16.5f, 0.24f, 0.22f));
	}
	Metal.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 15.6f, 0.f, DashZ + 1.5f)), FVector(1.4f, 12.4f, 10.6f));
	Mfd.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 17.1f, 0.f, DashZ + 4.8f)), FVector(0.32f, 10.8f, 5.4f));
	Climate.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 17.0f, 0.f, DashZ - 4.8f)), FVector(0.32f, 9.8f, 4.2f));
	for (int32 k = -1; k <= 1; k += 2)
	{
		Chrome.AddCylinder(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 16.8f, k * 10.8f, DashZ - 4.8f)), -1.5, 0.6, 1.8, 1.6, 14, true);
		Rubber.AddCylinder(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 17.6f, k * 10.8f, DashZ - 4.8f)), -0.6, 0.3, 1.3, 1.3, 12, true);
	}
	// Illuminated red push-to-start button with chrome bezel to the right of the steering column.
	Chrome.AddCylinder(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 16.8f, Eye.Y + 14.5f, DashZ + 4.5f)), -0.8, 0.4, 2.0, 2.0, 14, false);
	StartBtn.AddCylinder(FTransform(FRotator(18.f, 0.f, 0.f), FVector(DashX - 17.2f, Eye.Y + 14.5f, DashZ + 4.5f)), -0.4, 0.3, 1.4, 1.4, 14, true);
	for (int32 c = -1; c <= 1; c += 2)
	{
		Rubber.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X - 2.f, c * 4.8f, FloorZ + 34.f)), -2.0, 0.5, 3.8, 3.8, 14, false);
		Chrome.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X - 2.f, c * 4.8f, FloorZ + 34.3f)), -0.2, 0.35, 4.1, 4.1, 14, false);
	}

	// Pedals with steel arms & ribbed rubber pads.
	for (int32 p = 0; p < 2; ++p)
	{
		const float Py = Eye.Y + (p == 0 ? -6.5f : 6.0f);
		Metal.AddCylinder(FTransform(FRotator(68.f, 0.f, 0.f), FVector(DashX + 5.f, Py, FloorZ + 12.f)), 0.0, 18.0, 0.9, 0.9, 8, true);
		Rubber.AddBox(FTransform(FRotator(28.f, 0.f, 0.f), FVector(DashX + 4.f, Py, FloorZ + 11.f)), FVector(1.1f, p == 0 ? 4.2f : 2.8f, p == 0 ? 5.2f : 6.6f));
		Chrome.AddBox(FTransform(FRotator(28.f, 0.f, 0.f), FVector(DashX + 3.1f, Py, FloorZ + 11.f)), FVector(0.3f, p == 0 ? 3.2f : 2.0f, p == 0 ? 4.0f : 5.2f));
	}

	if (bHeli)
	{
		// Helicopter cyclic stick (with rubber gaiter boot & trigger grip) and collective lever (with twist throttle & head).
		Rubber.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X + 16.f, Eye.Y, FloorZ + 2.5f)), 0.0, 9.0, 6.0, 2.6, 12, true);
		Metal.AddCylinder(FTransform(FRotator(80.f, 0.f, 0.f), FVector(Eye.X + 16.f, Eye.Y, FloorZ + 9.f)), 0.0, 46.0, 1.5, 1.4, 10, true);
		Leather.AddCylinder(FTransform(FRotator(70.f, 0.f, 0.f), FVector(Eye.X + 10.f, Eye.Y, FloorZ + 52.f)), 0.0, 13.0, 2.3, 2.6, 10, true);
		Metal.AddBox(FTransform(FVector(Eye.X + 13.f, Eye.Y, FloorZ + 62.f)), FVector(2.2f, 2.8f, 2.0f)); // cyclic hat switch head
		Metal.AddCylinder(FTransform(FRotator(25.f, 0.f, 0.f), FVector(Eye.X - 6.f, Eye.Y - 26.f, FloorZ + 22.f)), 0.0, 42.0, 1.4, 1.4, 10, true);
		Rubber.AddCylinder(FTransform(FRotator(25.f, 0.f, 0.f), FVector(Eye.X + 22.f, Eye.Y - 26.f, FloorZ + 36.f)), 0.0, 13.0, 2.6, 2.6, 10, true);
		Metal.AddBox(FTransform(FVector(Eye.X + 34.f, Eye.Y - 26.f, FloorZ + 43.f)), FVector(4.5f, 3.8f, 3.2f)); // collective switch box
	}
	else if (bTracked)
	{
		// Armored dual steering tillers & thick periscope brow framing the vision slot.
		for (int32 s = -1; s <= 1; s += 2)
		{
			Rubber.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X + 20.f, Eye.Y + s * 14.f, FloorZ + 2.5f)), 0.0, 8.0, 5.2, 2.5, 10, true);
			Metal.AddCylinder(FTransform(FRotator(78.f, 0.f, 0.f), FVector(Eye.X + 20.f, Eye.Y + s * 14.f, FloorZ + 10.f)), 0.0, 46.0, 1.6, 1.6, 10, true);
			Leather.AddCylinder(FTransform(FRotator(78.f, 0.f, 0.f), FVector(Eye.X + 12.f, Eye.Y + s * 14.f, FloorZ + 52.f)), 0.0, 11.0, 2.4, 2.4, 10, true);
		}
		Leather.AddBox(FTransform(FVector(DashX - 2.f, Eye.Y, Eye.Z + 12.f)), FVector(12.f, 44.f, 6.f));
		Metal.AddBox(FTransform(FVector(DashX - 10.f, Eye.Y - 28.f, Eye.Z)), FVector(4.f, 3.f, 12.f));
		Metal.AddBox(FTransform(FVector(DashX - 10.f, Eye.Y + 28.f, Eye.Z)), FVector(4.f, 3.f, 12.f));
	}
	else
	{
		// Gear shifter (pleated rubber boot + chrome shaft + leather shift knob), secondary 4WD transfer lever, & handbrake.
		Rubber.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X + 14.f, -2.5f, FloorZ + 33.f)), 0.0, 8.0, 5.5, 2.4, 12, true);
		Chrome.AddCylinder(FTransform(FRotator(78.f, 0.f, 0.f), FVector(Eye.X + 14.f, -2.5f, FloorZ + 39.f)), 0.0, 14.0, 1.0, 1.0, 10, true);
		Leather.AddProfile(FTransform(FVector(Eye.X + 11.f, -2.5f, FloorZ + 53.f)), -2.8, 2.8, 2.6, 3.2, 2.4, 2.8, 2.2, 12, true);
		Rubber.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(Eye.X + 20.f, 5.8f, FloorZ + 33.f)), 0.0, 5.0, 3.2, 1.6, 10, true);
		Metal.AddCylinder(FTransform(FRotator(72.f, 0.f, 0.f), FVector(Eye.X + 20.f, 5.8f, FloorZ + 37.f)), 0.0, 9.5, 0.85, 0.85, 8, true);
		Rubber.AddProfile(FTransform(FVector(Eye.X + 17.5f, 5.8f, FloorZ + 46.5f)), -2.0, 2.0, 1.9, 2.2, 1.8, 2.0, 2.0, 10, true);
		Metal.AddBox(FTransform(FRotator(22.f, 0.f, 0.f), FVector(Eye.X - 6.f, 5.5f, FloorZ + 36.f)), FVector(12.f, 1.5f, 1.8f));
		Chrome.AddCylinder(FTransform(FRotator(22.f, 0.f, 0.f), FVector(Eye.X + 6.f, 5.5f, FloorZ + 40.5f)), 0.0, 1.6, 0.85, 0.85, 8, true);
		// Slim A-pillars (with rugged assist grab handles) & B-pillars (with chrome seatbelt shoulder anchors) + rearview mirror.
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			Headliner.AddBox(FTransform(FRotator(-28.f, 0.f, 0.f), FVector(DashX + 4.f, Side * (CabHalfW - 4.f), Eye.Z - 4.f)), FVector(3.2f, 3.2f, 30.f));
			Leather.AddCylinder(FTransform(FRotator(62.f, 0.f, 0.f), FVector(DashX - 1.5f, Side * (CabHalfW - 8.2f), Eye.Z - 11.f)), 0.0, 20.0, 1.35, 1.35, 10, true);
			Leather.AddBox(FTransform(FVector(Eye.X - 34.f, Side * (CabHalfW - 3.f), Eye.Z - 8.f)), FVector(4.5f, 3.0f, 34.f));
			Chrome.AddBox(FTransform(FVector(Eye.X - 31.f, Side * (CabHalfW - 6.0f), Eye.Z + 8.f)), FVector(2.2f, 0.9f, 3.2f));
			Rubber.AddBox(FTransform(FRotator(16.f, 0.f, Side * -8.f), FVector(Eye.X - 24.f, Side * (CabHalfW - 7.5f), Eye.Z - 24.f)), FVector(0.4f, 2.2f, 32.f));
		}
		Metal.AddCylinder(FTransform(FRotator(55.f, 0.f, 0.f), FVector(DashX - 5.f, 0.f, RoofZ - 2.f)), -10.0, 2.0, 0.8, 0.8, 8, true);
		Leather.AddBox(FTransform(FVector(DashX - 7.f, 0.f, Eye.Z + 14.5f)), FVector(1.3f, 12.2f, 3.6f));
		Chrome.AddBox(FTransform(FVector(DashX - 8.1f, 0.f, Eye.Z + 14.5f)), FVector(0.35f, 11.2f, 2.8f));
		// Steering column shroud + dual turn-signal / wiper stalks + sculpted procedural wheel.
		const FVector WheelPos(DashX - 18.f, Eye.Y, DashZ + 8.f);
		Leather.AddCylinder(FTransform(FRotator(-26.f, 0.f, 0.f), WheelPos + FVector(10.f, 0.f, -4.f)), -10.0, 17.0, 4.2, 5.2, 12, true);
		for (int32 s = -1; s <= 1; s += 2)
		{
			Rubber.AddCylinder(FTransform(FRotator(0.f, 90.f, 0.f), WheelPos + FVector(7.f, s * 4.5f, 0.f)), 0.0, s * 11.5, 0.85, 1.15, 8, true);
		}
		if (InteriorWheelMesh && !Model.Pivot(TEXT("steering_wheel")))
		{
			FContactMeshKit WKit;
			FContactMeshSection& WLeather = WKit.Section(TEXT("Veh_DashLeather")); WLeather.MaterialName = TEXT("Veh_DashLeather"); WLeather.bCollide = false;
			FContactMeshSection& WPerf = WKit.Section(TEXT("Veh_PerfLeather")); WPerf.MaterialName = TEXT("Veh_PerfLeather"); WPerf.bCollide = false;
			FContactMeshSection& WMet = WKit.Section(TEXT("Veh_BrushedMetal")); WMet.MaterialName = TEXT("Veh_BrushedMetal"); WMet.bCollide = false;
			FContactMeshSection& WChr = WKit.Section(TEXT("Veh_Chrome")); WChr.MaterialName = TEXT("Veh_Chrome"); WChr.bCollide = false;
			// Padded airbag horn pad + chrome center ring + 3 sporty brushed-metal spokes + 24-segment leather/perforated rim with thumb grips.
			WLeather.AddProfile(FTransform::Identity, -2.6, 2.4, 6.2, 5.6, 5.8, 5.2, 3.0, 14, true);
			WChr.AddCylinder(FTransform(FVector(-2.7f, 0.f, 0.f)), -0.35, 0.35, 2.4, 2.4, 14, false);
			constexpr int32 Segs = 24;
			constexpr float RimR = 17.2f;
			for (int32 s = 0; s < Segs; ++s)
			{
				const float A0 = 2.f * PI * s / Segs;
				const float A1 = 2.f * PI * (s + 1) / Segs;
				const float Am = 0.5f * (A0 + A1);
				const float Deg = FMath::RadiansToDegrees(Am);
				const float SegLen = RimR * (A1 - A0) * 0.58f;
				const bool bSideGrip = (Deg < 42.f || Deg > 318.f || (Deg > 138.f && Deg < 222.f));
				const float ThumbBoost = (FMath::Abs(Deg - 18.f) < 14.f || FMath::Abs(Deg - 162.f) < 14.f) ? 1.28f : 1.f;
				(bSideGrip ? WPerf : WLeather).AddBox(FTransform(FRotator(0.f, 0.f, Deg), FVector(0.f, FMath::Cos(Am) * RimR, FMath::Sin(Am) * RimR)), FVector(1.9f * ThumbBoost, 1.9f * ThumbBoost, SegLen));
			}
			for (const float SpokeDeg : { 0.f, 180.f, 270.f })
			{
				const float Rad = FMath::DegreesToRadians(SpokeDeg);
				WMet.AddBox(FTransform(FRotator(0.f, 0.f, SpokeDeg), FVector(0.4f, FMath::Cos(Rad) * 10.8f, FMath::Sin(Rad) * 10.8f)), FVector(1.1f, 6.4f, 2.0f));
			}
			WKit.Build(InteriorWheelMesh, false);
			InteriorWheelMesh->SetRelativeLocationAndRotation(WheelPos, FRotator(-26.f, 0.f, 0.f));
		}
	}

	Kit.Build(InteriorMesh, false);
	// Warm subtle glow on overhead dome map lamps & red push-to-start ignition button.
	if (UMaterialInterface* LampParent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Veh_Lamp.M_Veh_Lamp"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		for (int32 i = 0; i < Kit.Sections.Num(); ++i)
		{
			const FName N = Kit.Sections[i].MaterialName;
			if (N == TEXT("Veh_DomeLamp") || N == TEXT("Veh_StartBtn"))
			{
				if (UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(LampParent, InteriorMesh))
				{
					Mid->SetVectorParameterValue(TEXT("Tint"), N == TEXT("Veh_StartBtn") ? FLinearColor(1.0f, 0.14f, 0.08f, 1.f) : FLinearColor(1.0f, 0.90f, 0.72f, 1.f));
					Mid->SetScalarParameterValue(TEXT("EmissiveStrength"), N == TEXT("Veh_StartBtn") ? 3.4f : 2.2f);
					InteriorMesh->SetMaterial(i, Mid);
				}
			}
		}
	}
	if (CabinLight)
	{
		CabinLight->SetRelativeLocation(FVector(DashX - 24.f, 0.f, Eye.Z + 4.f));
		CabinLight->SetVisibility(true);
	}
}

void AContactVehicle::BuildBlackHawkMesh()
{
	if (!HeliHullMesh || !HeliMainRotorMesh || !HeliTailRotorMesh || GetNetMode() == NM_DedicatedServer) { return; }
	// Hide the imported white/navy civilian rescue chopper meshes (keep Model & its pivots alive for UsesImportedModel() & flight tests).
	for (UStaticMeshComponent* M : Model.Meshes)
	{
		if (M)
		{
			M->SetVisibility(false, true);
			M->SetCastShadow(false);
		}
	}
	bCustomHeliMesh = true;

	// All coordinates are in ModelRoot space (ground at Z = 0, forward +X, right +Y, pilot eye at (300, -45, 192)).
	FContactMeshKit Kit;
	auto Sec = [&](FName Name) -> FContactMeshSection&
	{
		FContactMeshSection& S = Kit.Section(Name);
		S.MaterialName = Name;
		S.bCollide = false;
		return S;
	};
	FContactMeshSection& Hull      = Sec(TEXT("Veh_BlackHawk"));    // matte CARC olive-charcoal stealth armor
	FContactMeshSection& Metal     = Sec(TEXT("Veh_BrushedMetal")); // titanium struts, mast, gun mounts, intakes, rocket pods
	FContactMeshSection& Rubber    = Sec(TEXT("Veh_Rubber"));       // tires, HIRSS exhausts, window gaskets, rotor grips
	FContactMeshSection& Chrome    = Sec(TEXT("Veh_Chrome"));       // oleo shock pistons, pitot tubes, wire-cutter edges
	FContactMeshSection& Leather   = Sec(TEXT("Veh_DashLeather"));  // dark tactical inner bulkheads & troop-bay padding
	FContactMeshSection& LampRed   = Sec(TEXT("LampRed"));
	FContactMeshSection& LampGreen = Sec(TEXT("LampGreen"));
	FContactMeshSection& LampWhite = Sec(TEXT("LampWhite"));

	// 1. Chiseled nose cone + pitot probes + FLIR chin sensor turret.
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 114.f)), 375.0, 505.0, 98.0, 44.0, 38.0, 22.0, 3.6, 18, true);
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 112.f)), 505.0, 538.0, 38.0, 22.0, 10.0, 8.0, 2.2, 14, true);
	Hull.AddBox(FTransform(FRotator(18.f, 0.f, 0.f), FVector(430.f, 0.f, 148.f)), FVector(52.f, 82.f, 10.f)); // sloped upper nose glare deck
	for (int32 s = -1; s <= 1; s += 2)
	{
		Chrome.AddCylinder(FTransform(FVector(0.f, s * 28.f, 128.f)), 515.0, 565.0, 0.8, 0.5, 8, true);
	}
	// Chin FLIR turret ball + dual optical lenses.
	Metal.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(462.f, 0.f, 74.f)), -10.0, 10.0, 12.0, 14.0, 12, true);
	Rubber.AddProfile(FTransform(FVector(462.f, 0.f, 56.f)), -16.0, 16.0, 15.0, 14.0, 15.0, 14.0, 2.0, 16, true);
	Chrome.AddCylinder(FTransform(FVector(476.f, -5.f, 56.f)), 0.0, 4.0, 4.2, 4.2, 12, true);
	Chrome.AddCylinder(FTransform(FVector(476.f, 5.f, 56.f)), 0.0, 3.5, 2.8, 2.8, 12, true);
	// Twin chin landing lights.
	for (int32 s = -1; s <= 1; s += 2)
	{
		LampWhite.AddCylinder(FTransform(FVector(415.f, s * 42.f, 72.f)), 0.0, 3.5, 5.5, 5.5, 12, true);
	}

	// 2. Cockpit armored lower tub + slim windshield & canopy pillars (wide open glass view around Eye=(300,-45,192)).
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 108.f)), 215.0, 382.0, 118.0, 44.0, 98.0, 44.0, 5.0, 18, true);
	// Center windshield spine & upper brow + left/right raked A-pillars + wire-cutter blades.
	Hull.AddBox(FTransform(FRotator(-38.f, 0.f, 0.f), FVector(374.f, 0.f, 198.f)), FVector(6.f, 5.5f, 48.f));
	Hull.AddBox(FTransform(FVector(338.f, 0.f, 236.f)), FVector(22.f, 104.f, 7.f));
	for (int32 s = -1; s <= 1; s += 2)
	{
		Hull.AddBox(FTransform(FRotator(-36.f, 0.f, 0.f), FVector(366.f, s * 96.f, 196.f)), FVector(7.f, 6.f, 48.f));
		Hull.AddBox(FTransform(FVector(216.f, s * 114.f, 190.f)), FVector(9.f, 5.f, 48.f));
		// Armored cockpit lower door panel (kept below Z=156 so side windows stay clear).
		Hull.AddBox(FTransform(FVector(294.f, s * 112.f, 122.f)), FVector(72.f, 4.f, 34.f));
	}
	// Upper & lower wire-strike protection blades.
	Metal.AddBox(FTransform(FRotator(-22.f, 0.f, 0.f), FVector(364.f, 0.f, 256.f)), FVector(12.f, 1.4f, 16.f));
	Chrome.AddBox(FTransform(FRotator(-22.f, 0.f, 0.f), FVector(375.f, 0.f, 256.f)), FVector(1.5f, 0.6f, 16.f));
	Metal.AddBox(FTransform(FRotator(24.f, 0.f, 0.f), FVector(392.f, 0.f, 56.f)), FVector(10.f, 1.4f, 12.f));

	// 3. Main troop cabin belly, roof deck, & open framed sliding-door troop bay (with parked aft sliding doors & door-gun mounts).
	Hull.AddBox(FTransform(FVector(32.f, 0.f, 74.f)), FVector(188.f, 118.f, 14.f));   // armored belly floor
	Hull.AddBox(FTransform(FVector(32.f, 0.f, 248.f)), FVector(195.f, 116.f, 12.f)); // cabin roof deck
	Leather.AddBox(FTransform(FVector(-148.f, 0.f, 160.f)), FVector(6.f, 112.f, 80.f)); // rear cabin bulkhead
	for (int32 s = -1; s <= 1; s += 2)
	{
		// Vertical door frame posts & sliding-door rails.
		Hull.AddBox(FTransform(FVector(-90.f, s * 114.f, 162.f)), FVector(10.f, 5.f, 78.f));
		Metal.AddBox(FTransform(FVector(-45.f, s * 120.f, 86.f)), FVector(140.f, 2.2f, 2.5f));
		Metal.AddBox(FTransform(FVector(-45.f, s * 120.f, 238.f)), FVector(140.f, 2.2f, 2.5f));
		// Sliding cargo door parked aft-open with recessed gunner window frame.
		Hull.AddBox(FTransform(FVector(-148.f, s * 123.f, 160.f)), FVector(62.f, 3.8f, 72.f));
		Rubber.AddBox(FTransform(FVector(-148.f, s * 127.f, 178.f)), FVector(28.f, 1.2f, 20.f));
		// Forward crew-chief door-gun pintle mount (M134/M240 silhouette).
		Metal.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(168.f, s * 122.f, 115.f)), 0.0, 38.0, 2.2, 2.0, 8, true);
		Rubber.AddBox(FTransform(FRotator(0.f, s * 12.f, 0.f), FVector(168.f, s * 136.f, 155.f)), FVector(18.f, 6.f, 7.f));
		Metal.AddCylinder(FTransform(FRotator(0.f, s * 90.f, 0.f), FVector(168.f, s * 140.f, 156.f)), 0.0, 48.0, 1.4, 1.2, 8, true);
	}

	// 4. Aft fuselage transition tapering into octagonal tail boom + swept vertical stabilizer + low horizontal stabilator.
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 168.f)), -310.0, -142.0, 52.0, 46.0, 116.0, 92.0, 4.2, 18, true);
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 186.f)), -620.0, -305.0, 34.0, 34.0, 52.0, 46.0, 4.0, 14, true);
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 198.f)), -895.0, -615.0, 20.0, 26.0, 34.0, 34.0, 4.0, 12, true);
	// Swept vertical tail pylon (canted back ~32 deg) & tail gearbox pod.
	Hull.AddBox(FTransform(FRotator(-32.f, 0.f, 0.f), FVector(-892.f, 0.f, 298.f)), FVector(64.f, 12.f, 108.f));
	Hull.AddBox(FTransform(FRotator(-32.f, 0.f, 0.f), FVector(-925.f, 0.f, 392.f)), FVector(42.f, 10.f, 14.f));
	Metal.AddCylinder(FTransform(FRotator(0.f, 90.f, 18.f), FVector(-925.f, 12.f, 372.f)), 0.0, 28.0, 14.0, 11.0, 12, true);
	// Signature low-mounted UH-60 horizontal stabilator.
	Hull.AddBox(FTransform(FRotator(4.f, 0.f, 0.f), FVector(-895.f, 0.f, 184.f)), FVector(46.f, 178.f, 6.f));
	// Red anti-collision strobe beacons atop tail fin & under belly.
	LampRed.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(-936.f, 0.f, 408.f)), 0.0, 7.0, 5.0, 4.0, 10, true);
	LampRed.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(-200.f, 0.f, 114.f)), -6.0, 0.0, 4.5, 4.5, 10, true);
	// Communications whip antennas & dorsal towel-bar HF antenna.
	for (const float Ax : { -420.f, -540.f })
	{
		Metal.AddCylinder(FTransform(FRotator(-18.f, 0.f, 0.f), FVector(Ax, 10.f, 224.f)), 0.0, 62.0, 0.7, 0.4, 6, true);
	}

	// 5. Twin-turbine engine deck, doghouse fairing, flared intakes, & HIRSS infrared exhaust suppressors.
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 288.f)), -140.0, 250.0, 62.0, 34.0, 54.0, 30.0, 3.8, 16, true);
	Hull.AddProfile(FTransform(FVector(0.f, 0.f, 282.f)), 245.0, 330.0, 54.0, 30.0, 16.0, 12.0, 3.2, 12, true); // forward aerodynamic fairing
	for (int32 s = -1; s <= 1; s += 2)
	{
		Hull.AddProfile(FTransform(FVector(0.f, s * 64.f, 280.f)), -110.0, 175.0, 32.0, 28.0, 28.0, 26.0, 3.2, 14, true);
		Metal.AddCylinder(FTransform(FVector(176.f, s * 64.f, 280.f)), -2.0, 8.0, 22.0, 24.0, 16, false); // turbine intake lip
		Rubber.AddCylinder(FTransform(FVector(172.f, s * 64.f, 280.f)), -4.0, 2.0, 20.0, 20.0, 14, true); // dark compressor face
		// HIRSS angled exhaust suppressor box.
		Rubber.AddBox(FTransform(FRotator(0.f, s * 18.f, 0.f), FVector(-82.f, s * 96.f, 280.f)), FVector(46.f, 16.f, 18.f));
		Metal.AddBox(FTransform(FRotator(0.f, s * 18.f, 0.f), FVector(-118.f, s * 106.f, 280.f)), FVector(12.f, 12.f, 14.f));
	}
	// Rotor mast & swashplate collar.
	Metal.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(45.f, 0.f, 318.f)), 0.0, 64.0, 14.0, 11.0, 16, true);
	Rubber.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(45.f, 0.f, 344.f)), 0.0, 10.0, 26.0, 24.0, 16, true);

	// 6. ESSS stub wings + 2x external auxiliary fuel tanks + 2x 19-tube Hydra-70 rocket pods + wingtip nav lights.
	for (int32 s = -1; s <= 1; s += 2)
	{
		Hull.AddBox(FTransform(FRotator(0.f, s * -6.f, s * 5.f), FVector(52.f, s * 196.f, 222.f)), FVector(48.f, 84.f, 8.f));
		// Inner pylon + external auxiliary fuel tank.
		Metal.AddBox(FTransform(FVector(52.f, s * 176.f, 204.f)), FVector(34.f, 6.f, 16.f));
		Hull.AddProfile(FTransform(FVector(46.f, s * 176.f, 168.f)), -95.0, 105.0, 24.0, 24.0, 26.0, 26.0, 2.0, 16, true);
		Hull.AddProfile(FTransform(FVector(46.f, s * 176.f, 168.f)), 105.0, 152.0, 26.0, 26.0, 4.0, 4.0, 2.0, 14, true);
		Hull.AddProfile(FTransform(FVector(46.f, s * 176.f, 168.f)), -142.0, -95.0, 6.0, 6.0, 24.0, 24.0, 2.0, 14, true);
		// Outer pylon + 19-tube Hydra-70 rocket pod.
		Metal.AddBox(FTransform(FVector(46.f, s * 248.f, 200.f)), FVector(28.f, 5.f, 14.f));
		Metal.AddCylinder(FTransform(FVector(46.f, s * 248.f, 172.f)), -78.0, 78.0, 16.0, 16.0, 16, true);
		Rubber.AddCylinder(FTransform(FVector(126.f, s * 248.f, 172.f)), -2.0, 3.0, 14.5, 14.5, 16, true);
		// Wingtip nav light (red port / green starboard).
		(s < 0 ? LampRed : LampGreen).AddBox(FTransform(FVector(46.f, s * 282.f, 214.f)), FVector(8.f, 4.f, 4.f));
	}

	// 7. Heavy-duty trailing-arm tricycle (taildragger) wheeled landing gear touching Z = 0.
	for (int32 s = -1; s <= 1; s += 2)
	{
		// Main trailing-arm strut + chrome oleo shock + chunky rubber tire (R=36 cm, hub at Z=36).
		Metal.AddBox(FTransform(FRotator(34.f, 0.f, s * 22.f), FVector(205.f, s * 130.f, 64.f)), FVector(38.f, 6.f, 8.f));
		Chrome.AddCylinder(FTransform(FRotator(64.f, 0.f, s * 20.f), FVector(214.f, s * 142.f, 46.f)), 0.0, 62.0, 4.5, 4.2, 10, true);
		Rubber.AddDisc(FTransform(FVector(226.f, s * 158.f, 36.f)), -12.0, 12.0, 36.0, 24);
		Metal.AddDisc(FTransform(FVector(226.f, s * 158.f, 36.f)), -13.0, 13.0, 16.0, 16);
	}
	// Aft tailwheel strut + rubber tailwheel (R=22 cm, hub at Z=22).
	Metal.AddCylinder(FTransform(FRotator(72.f, 0.f, 0.f), FVector(-832.f, 0.f, 32.f)), 0.0, 142.0, 5.0, 4.5, 10, true);
	Chrome.AddCylinder(FTransform(FRotator(72.f, 0.f, 0.f), FVector(-836.f, 0.f, 24.f)), 0.0, 38.0, 3.6, 3.6, 10, true);
	Rubber.AddDisc(FTransform(FVector(-844.f, 0.f, 22.f)), -7.5, 7.5, 22.0, 18);
	Metal.AddDisc(FTransform(FVector(-844.f, 0.f, 22.f)), -8.2, 8.2, 10.0, 12);

	for (FContactMeshSection& S : Kit.Sections) { S.bCollide = true; }   // (switched on only for weapons: KeepWeaponSolid)
	Kit.Build(HeliHullMesh, true);
	HeliHullMesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	HeliHullMesh->SetBoundsScale(1.8f);
	if (UMaterialInterface* LampParent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Veh_Lamp.M_Veh_Lamp"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		for (int32 i = 0; i < Kit.Sections.Num(); ++i)
		{
			const FName N = Kit.Sections[i].MaterialName;
			if (N == TEXT("LampRed") || N == TEXT("LampGreen") || N == TEXT("LampWhite"))
			{
				if (UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(LampParent, HeliHullMesh))
				{
					Mid->SetVectorParameterValue(TEXT("Tint"), N == TEXT("LampRed") ? FLinearColor(1.0f, 0.08f, 0.04f, 1.f)
						: N == TEXT("LampGreen") ? FLinearColor(0.08f, 1.0f, 0.22f, 1.f) : FLinearColor(1.0f, 0.94f, 0.80f, 1.f));
					Mid->SetScalarParameterValue(TEXT("EmissiveStrength"), N == TEXT("LampWhite") ? 8.0f : 5.5f);
					HeliHullMesh->SetMaterial(i, Mid);
				}
			}
		}
	}

	// 8. 4-blade swept-tip main rotor (R = 680 cm, hub at (45, 0, 382)).
	{
		FContactMeshKit RKit;
		FContactMeshSection& RMet = RKit.Section(TEXT("Veh_BrushedMetal")); RMet.MaterialName = TEXT("Veh_BrushedMetal"); RMet.bCollide = false;
		FContactMeshSection& RBlade = RKit.Section(TEXT("Veh_BlackHawk")); RBlade.MaterialName = TEXT("Veh_BlackHawk"); RBlade.bCollide = false;
		FContactMeshSection& RTip = RKit.Section(TEXT("Veh_Chrome")); RTip.MaterialName = TEXT("Veh_Chrome"); RTip.bCollide = false;
		RMet.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector::ZeroVector), -10.0, 14.0, 28.0, 24.0, 16, true);
		for (int32 b = 0; b < 4; ++b)
		{
			const float Yaw = b * 90.f;
			const FTransform BT(FRotator(0.f, Yaw, 0.f));
			RMet.AddBox(BT * FTransform(FVector(46.f, 0.f, 0.f)), FVector(34.f, 10.f, 8.f)); // blade grip
			RBlade.AddBox(BT * FTransform(FRotator(-1.5f, 0.f, 0.f), FVector(330.f, 0.f, -2.f)), FVector(265.f, 22.f, 2.8f)); // main airfoil
			RBlade.AddBox(BT * FTransform(FRotator(-5.f, -18.f, 0.f), FVector(632.f, -14.f, -8.f)), FVector(52.f, 20.f, 2.4f)); // swept anhedral tip
			RTip.AddBox(BT * FTransform(FRotator(-5.f, -18.f, 0.f), FVector(668.f, -25.f, -11.f)), FVector(12.f, 19.f, 2.6f)); // high-vis tip band
		}
		RKit.Build(HeliMainRotorMesh, false);
		HeliMainRotorMesh->SetRelativeLocation(FVector(45.f, 0.f, 382.f));
		HeliMainRotorMesh->SetBoundsScale(1.8f);
	}

	// 9. Canted 4-blade anti-torque tail rotor (R = 135 cm, hub at (-925, 42, 376), canted 18 deg).
	{
		FContactMeshKit TKit;
		FContactMeshSection& TMet = TKit.Section(TEXT("Veh_BrushedMetal")); TMet.MaterialName = TEXT("Veh_BrushedMetal"); TMet.bCollide = false;
		FContactMeshSection& TBlade = TKit.Section(TEXT("Veh_BlackHawk")); TBlade.MaterialName = TEXT("Veh_BlackHawk"); TBlade.bCollide = false;
		TMet.AddDisc(FTransform::Identity, -6.0, 8.0, 12.0, 14);
		for (int32 b = 0; b < 4; ++b)
		{
			const float Pitch = b * 90.f + (b % 2 == 0 ? 0.f : 28.f); // classic asymmetric X-scissors low-noise Black Hawk tail rotor
			const FTransform TT(FRotator(Pitch, 0.f, 0.f));
			TBlade.AddBox(TT * FTransform(FVector(72.f, 0.f, 0.f)), FVector(64.f, 1.8f, 9.5f));
		}
		TKit.Build(HeliTailRotorMesh, false);
		HeliTailRotorMesh->SetRelativeLocationAndRotation(FVector(-925.f, 42.f, 376.f), FRotator(0.f, 0.f, 18.f));
		HeliTailRotorMesh->SetBoundsScale(1.8f);
	}
}

// The view is always the person's own eyes inside the vehicle: there is no outside / chase camera.
void AContactVehicle::ActivateCabinCamera()
{
	if (GetController() && IsLocallyControlled() && DriverCamera) { DriverCamera->SetActive(true); }
}

void AContactVehicle::SetDriveInput(float Throttle, float Steer, float Brake, bool bHandbrake, float Lift)
{
	Input.Throttle = FMath::Clamp(Throttle, -1.f, 1.f);
	Input.Steer = FMath::Clamp(Steer, -1.f, 1.f);
	Input.Brake = FMath::Clamp(Brake, 0.f, 1.f);
	Input.bHandbrake = bHandbrake;
	Input.Lift = FMath::Clamp(Lift, -1.f, 1.f);
	if (!HasAuthority() && IsLocallyControlled()) { ServerSetDriveInput(Input); }
}

bool AContactVehicle::ServerSetDriveInput_Validate(FContactVehicleInput In) { return true; }
void AContactVehicle::ServerSetDriveInput_Implementation(FContactVehicleInput In)
{
	// Only the driver's controller may drive.
	Input.Throttle = FMath::Clamp(In.Throttle, -1.f, 1.f);
	Input.Steer = FMath::Clamp(In.Steer, -1.f, 1.f);
	Input.Brake = FMath::Clamp(In.Brake, 0.f, 1.f);
	Input.bHandbrake = In.bHandbrake;
	Input.Lift = FMath::Clamp(In.Lift, -1.f, 1.f);
	Input.CyclicPitch = FMath::Clamp(In.CyclicPitch, -1.f, 1.f);
	Input.CyclicRoll = FMath::Clamp(In.CyclicRoll, -1.f, 1.f);
	Input.Pedal = FMath::Clamp(In.Pedal, -1.f, 1.f);
	Input.CollectiveRate = FMath::Clamp(In.CollectiveRate, -3.f, 3.f);
	Input.CollectiveSet = In.CollectiveSet < 0.f ? -1.f : FMath::Clamp(In.CollectiveSet, 0.f, 1.f);
}

void AContactVehicle::SetHeliInput(float CyclicPitch, float CyclicRoll, float Pedal, float CollectiveRate, float CollectiveSet)
{
	Input.CyclicPitch = FMath::Clamp(CyclicPitch, -1.f, 1.f);
	Input.CyclicRoll = FMath::Clamp(CyclicRoll, -1.f, 1.f);
	Input.Pedal = FMath::Clamp(Pedal, -1.f, 1.f);
	Input.CollectiveRate = FMath::Clamp(CollectiveRate, -3.f, 3.f);
	Input.CollectiveSet = CollectiveSet < 0.f ? -1.f : FMath::Clamp(CollectiveSet, 0.f, 1.f);
	if (!HasAuthority() && IsLocallyControlled()) { ServerSetDriveInput(Input); }
}

void AContactVehicle::SetEngineRequested(bool bOn)
{
	if (!HasAuthority() || !Spec || Spec->Kind != EKind::Helicopter) { return; }
	if (bOn && (AirframeHealth <= 0.f || RotorHealth <= 0.f || !Seats[0])) { return; }   // a wreck does not start, and nobody starts it from the back
	bEngineRequested = bOn;
}

void AContactVehicle::ServerSetEngine_Implementation(bool bOn)
{
	// only the pilot's controller may start or stop it
	if (GetController() && Seats[0]) { SetEngineRequested(bOn); }
}

void AContactVehicle::DamageHelicopter(float AirframeLoss, float RotorLoss)
{
	if (!HasAuthority()) { return; }
	AirframeHealth = FMath::Clamp(AirframeHealth - FMath::Max(AirframeLoss, 0.f), 0.f, 1.f);
	RotorHealth = FMath::Clamp(RotorHealth - FMath::Max(RotorLoss, 0.f), 0.f, 1.f);
}

void AContactVehicle::RespawnHelicopter()
{
	if (!HasAuthority() || !Spec || Spec->Kind == EKind::Aircraft) { return; }
	RestoreCondition();
	for (int32 i = 0; i < SeatCount; ++i)
	{
		if (AContactCharacter* C = Seats[i]) { Exit(C); }
	}
	AirframeHealth = 1.f;
	RotorHealth = 1.f;
	bWreckAnnounced = false;
	bEngineRequested = false;
	RotorSpeed = 0.f;
	Collective = 0.f;
	ThrottleSetting = 0.f;
	HeliVelHistory.Reset();
	HeliImpactCooldown = 0.f;
	RotorStrikeCooldown = 0.f;
	SetActorTransform(SpawnXform, false, nullptr, ETeleportType::TeleportPhysics);
	if (Chassis)
	{
		Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Chassis->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	}
	UE_LOG(LogContact, Display, TEXT("VEHICLE %s: respawned after wreck"), *GetNameSafe(this));
}

void AContactVehicle::MulticastHeliEvent_Implementation(uint8 Kind, FVector Where, float Magnitude)
{
	OnHeliEvent.Broadcast(Kind, Where, Magnitude);
	if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld()))
	{
		if (Kind == 2)
		{
			Fx->Explosion(Where, 420.f);
			if (UContactDamageSubsystem* Dmg = UContactDamageSubsystem::Get(GetWorld())) { Dmg->Scorch(Where, 420.f); }
		}
		else { Fx->Sparks(Where, FVector::UpVector, ContactFx::Scaled(Kind == 1 ? 24 : 14), Kind == 1 ? 900.f : 500.f); if (Kind == 0) { Fx->Dust(Where, FVector::UpVector, FMath::Clamp(Magnitude, 0.2f, 1.f), FLinearColor(0.55f, 0.48f, 0.38f, 0.8f)); } }
	}
	// Heard by everyone near: a hard landing and a rotor strike are crunches of metal and debris, a wreck is a blast.
	if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld()))
	{
		A->PlayAt(Kind == 2 ? ContactAudio::ESound::Explosion : ContactAudio::ESound::DebrisCrash, Where, FMath::Clamp(0.35f + Magnitude, 0.35f, 1.f));
	}
}

float AContactVehicle::GetClimbRateMS() const { return static_cast<float>(Chassis->GetPhysicsLinearVelocity().Z * 0.01); }
float AContactVehicle::GetSpeedMS() const { return static_cast<float>(Chassis->GetPhysicsLinearVelocity().Size() * 0.01); }
float AContactVehicle::GetForwardSpeedMS() const { return static_cast<float>(FVector::DotProduct(Chassis->GetPhysicsLinearVelocity(), GetActorForwardVector()) * 0.01); }
bool AContactVehicle::IsUpright() const { return GetActorUpVector().Z > 0.5f; }
int32 AContactVehicle::GetWheelsOnGround() const { int32 N = 0; for (const FWheel& W : Wheels) { N += W.bGrounded ? 1 : 0; } return N; }

float AContactVehicle::GetAltitudeAglCm() const
{
	UWorld* World = GetWorld();
	if (!World) { return 0.f; }
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(VehicleAgl), false, this);
	const FVector From = GetActorLocation();
	if (World->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 200000.f), ECC_WorldStatic, Q)) { return static_cast<float>(Hit.Distance - Geo.BoxHalf.Z); }
	return 200000.f;
}

float AContactVehicle::DistanceToHull(const FVector& Point) const
{
	// distance to the oriented collision box (it spans the vehicle's length, so a 20 m truck's door is close to it)
	const FVector Local = Chassis->GetComponentTransform().InverseTransformPosition(Point);
	const FBox Box(-Geo.BoxHalf, Geo.BoxHalf);
	return static_cast<float>(FMath::Sqrt(Box.ComputeSquaredDistanceToPoint(Local)));
}

// -------------------------------------------------------------------------------------------------------------------- visuals

void AContactVehicle::UpdateEffects(float Dt)
{
	UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld());
	if (!Fx || !Spec || !Chassis) { return; }
	const FVector Velocity = Chassis->GetPhysicsLinearVelocity();
	if (Spec->Kind == EKind::Helicopter)
	{
		const ContactFlight::FHeliTuning& H = ContactFlight::Heli(Spec->Slug);
		const FVector Hub = GetActorTransform().TransformPosition(HeliHubLocal);
		// The air a rotor drives down is its thrust: the lever (every machine has it) times the rotor speed squared.
		const float Nr = FMath::Clamp(RotorSpeed, 0.f, 1.2f);
		const float Lift = FMath::Clamp(Collective / FMath::Max(H.HoverCollective, 0.1f), 0.2f, 1.5f);
		Fx->RotorWash(Hub, HeliRotorRadiusCm, FMath::Clamp(Nr * Nr * Lift * 0.8f, 0.f, 1.2f), Dt, Velocity);

		const FVector Engine = GetActorTransform().TransformPosition(HeliHubLocal - FVector(0.f, 0.f, 60.f));
		if (IsWrecked()) { Fx->Burning(Engine, 1.f, Dt); }
		else if (AirframeHealth < H.SmokeBelowHealth)
		{
			// Damaged: a grey-to-black trail from the engine deck that thickens as the airframe gets worse.
			const float Bad = 1.f - AirframeHealth / FMath::Max(H.SmokeBelowHealth, 0.05f);
			HeliSmokeAccum += Dt * FMath::Lerp(4.f, 14.f, Bad);
			while (HeliSmokeAccum >= 1.f)
			{
				HeliSmokeAccum -= 1.f;
				const FLinearColor Col = FLinearColor::LerpUsingHSV(FLinearColor(0.42f, 0.42f, 0.42f), FLinearColor(0.04f, 0.04f, 0.04f), Bad);
				Fx->Smoke(Engine, Velocity * 0.6f + FVector(0.f, 0.f, 120.f), FMath::Lerp(40.f, 90.f, Bad), FMath::Lerp(2.2f, 3.6f, Bad), Col, FMath::Lerp(0.45f, 0.8f, Bad));
			}
		}
		return;
	}
	// Ground vehicles: a rolling vehicle throws up what is on the ground behind its wheels.
	if (Spec->Kind == EKind::Wheeled || Spec->Kind == EKind::Tracked)
	{
		const FVector Deck = GetActorTransform().TransformPosition(FVector(Geo.BoxHalf.X * (Spec->bEngineFront ? 0.7f : -0.7f), 0.f, Geo.BoxHalf.Z));
		const float Sound = GetPartHealth(EContactVehiclePart::Engine);
		if (IsWrecked()) { Fx->Burning(Deck, 1.f, Dt); }
		else if (Sound < 0.6f && (PartSmokeAccum += Dt * FMath::Lerp(12.f, 3.f, Sound / 0.6f)) >= 1.f)
		{
			PartSmokeAccum = 0.f;
			Fx->Smoke(Deck, Velocity * 0.5f + FVector(0.f, 0.f, 110.f), 55.f, 2.6f, FLinearColor(0.12f, 0.12f, 0.12f), 0.6f);
		}
	}
	const float SpeedMS = static_cast<float>(Velocity.Size() * 0.01);
	if (SpeedMS < 4.f || (Spec->Kind != EKind::Wheeled && Spec->Kind != EKind::Tracked)) { return; }
	WheelDustAccum += Dt * FMath::Clamp(SpeedMS * 1.2f, 0.f, 30.f);
	if (WheelDustAccum < 1.f) { return; }
	WheelDustAccum = 0.f;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(VehicleDust), false, this);
	const FVector Rear = GetActorTransform().TransformPosition(FVector(-Geo.BoxHalf.X * 0.8f, 0.f, 0.f));
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Rear, Rear - FVector(0, 0, 220.f), ECC_Visibility, Q)) { return; }
	EContactSurface Surface = EContactSurface::Default;
	if (Hit.PhysMaterial.IsValid()) { Surface = ContactSurface::FromPhysicalSurface(Hit.PhysMaterial->SurfaceType.GetValue()); }
	float Wetness = 0.f;
	if (const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(GetWorld())) { Wetness = Env->GetEnvironment().Wetness; }
	const FLinearColor Tint = ContactFx::DustColour(Surface, Wetness);
	if (Tint.A > 0.01f) { Fx->Dust(Hit.ImpactPoint, FVector::UpVector, FMath::Clamp(SpeedMS / 25.f, 0.1f, 0.7f), Tint); }
}

void AContactVehicle::UpdateVisuals(float Dt)
{
	if (UsesImportedModel())
	{
		// wheels / road wheels ride the suspension and spin
		const float RestDown = SuspensionRestCm + SuspensionTravelCm - SettledCompressionCm;
		for (int32 i = 0; i < Wheels.Num() && i < Geo.Wheels.Num(); ++i)
		{
			const FWheel& W = Wheels[i];
			USceneComponent* P = Geo.Wheels[i].Pivot.IsNone() ? nullptr : Model.Pivot(Geo.Wheels[i].Pivot);
			if (!P) { continue; }
			const float Down = W.bGrounded ? FMath::Max(SuspensionRestCm + SuspensionTravelCm - W.CompressionCm, 0.f) : SuspensionRestCm + SuspensionTravelCm * 0.4f;
			P->SetRelativeLocation(WheelBaseRel[i] + FVector(0.f, 0.f, RestDown - Down));   // the wheel rides the suspension
			const bool bOwnSteer = W.bFront && SteerPivotOf[i].IsNone();
			P->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(W.SpinRad) * -1.f, bOwnSteer ? SteerAngleDeg : 0.f, 0.f));
		}
		if (Spec->Kind == EKind::Wheeled)
		{
			Model.SetPivotRotation(TEXT("steer_FL"), FRotator(0.f, SteerAngleDeg, 0.f));
			Model.SetPivotRotation(TEXT("steer_FR"), FRotator(0.f, SteerAngleDeg, 0.f));
			Model.SetPivotRotation(TEXT("steering_wheel"), FRotator(0.f, 0.f, SteerAngleDeg * 8.f));
			if (InteriorWheelMesh && !Model.Pivot(TEXT("steering_wheel")))
			{
				InteriorWheelMesh->SetRelativeRotation(FRotator(-26.f, 0.f, SteerAngleDeg * 8.f));
			}
		}
		else if (Spec->Kind == EKind::Tracked)
		{
			// the turret follows where the driver looks (rate-limited), the gun elevates to the look pitch
			TurretYawDeg = FMath::FindDeltaAngleDegrees(0.f, TurretYawDeg);
			Model.SetPivotRotation(TEXT("turret"), FRotator(0.f, TurretYawDeg, 0.f));
			Model.SetPivotRotation(TEXT("gun"), FRotator(GunPitchDeg, 0.f, 0.f));
		}
		else if (Spec->Kind == EKind::Helicopter)
		{
			RotorAngleDeg = FMath::Fmod(RotorAngleDeg + RotorSpeed * 2200.f * Dt, 360.f);   // ~370 rpm when fully spun up
			if (bCustomHeliMesh)
			{
				if (HeliMainRotorMesh) { HeliMainRotorMesh->SetRelativeRotation(FRotator(0.f, RotorAngleDeg, 0.f)); }
				if (HeliTailRotorMesh) { HeliTailRotorMesh->SetRelativeRotation(FRotator(RotorAngleDeg * 4.5f, 0.f, 18.f)); }
			}
			else
			{
				Model.SetPivotRotation(TEXT("main_rotor"), FRotator(0.f, RotorAngleDeg, 0.f));
				Model.SetPivotRotation(TEXT("tail_rotor"), FRotator(RotorAngleDeg * 4.5f, 0.f, 0.f));
			}
		}
		else if (Spec->Kind == EKind::Aircraft)
		{
			PropAngleDeg = FMath::Fmod(PropAngleDeg + (Seats[0] ? (400.f + ThrottleSetting * 2600.f) : 0.f) * Dt * 6.f, 360.f);
			Model.SetPivotRotation(TEXT("propeller"), FRotator(0.f, 0.f, PropAngleDeg));
			const float Elev = Input.Throttle * -18.f, Ail = Input.Steer * 16.f;
			Model.SetPivotRotation(TEXT("elevator_L"), FRotator(Elev, 0.f, 0.f));
			Model.SetPivotRotation(TEXT("elevator_R"), FRotator(Elev, 0.f, 0.f));
			Model.SetPivotRotation(TEXT("aileron_L"), FRotator(Ail, 0.f, 0.f));
			Model.SetPivotRotation(TEXT("aileron_R"), FRotator(-Ail, 0.f, 0.f));
			Model.SetPivotRotation(TEXT("rudder"), FRotator(0.f, Input.Steer * 18.f, 0.f));
		}
		return;
	}
	for (int32 i = 0; i < Wheels.Num() && i < 4; ++i)
	{
		const FWheel& W = Wheels[i];
		// Wheel centre: mount minus the current spring length (rest length minus the extra compression).
		const float Down = W.bGrounded ? FMath::Max(SuspensionRestCm + SuspensionTravelCm - W.CompressionCm, 0.f) : SuspensionRestCm + SuspensionTravelCm * 0.4f;
		const FVector Local = FVector(W.MountLocal.X, W.MountLocal.Y, -30.f) - FVector(0, 0, Down);
		WheelMesh[i]->SetRelativeLocation(Local);
		WheelMesh[i]->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(W.SpinRad) * -1.f, W.bFront ? SteerAngleDeg : 0.f, 0.f));
	}
}

TArray<FName> AContactVehicle::DoorNames(int32 Slot)
{
	switch (Slot)
	{
	case 0: return { TEXT("door_FL"), TEXT("door_L"), TEXT("door_cockpit_L"), TEXT("door_cabin_L") };
	case 1: return { TEXT("door_FR"), TEXT("door_R"), TEXT("door_cockpit_R"), TEXT("door_cabin_R") };
	case 2: return { TEXT("door_RL"), TEXT("door_rear_L"), TEXT("door_cabin_L") };
	default: return { TEXT("door_RR"), TEXT("door_rear_R"), TEXT("door_cabin_R") };
	}
}

float AContactVehicle::GetDoorOpen(int32 Slot) const
{
	if (!UsesImportedModel() || Slot < 0 || Slot > 3) { return 0.f; }
	bool bHas = false;
	for (const FName& N : DoorNames(Slot)) { if (Model.Pivot(N)) { bHas = true; break; } }
	if (!bHas) { return 0.f; }
	if (bForceDoorsOpen) { return 1.f; }
	const float Left = DoorSecondsLeft[Slot];
	if (Left <= 0.f) { return 0.f; }
	const float X = FMath::Clamp(FMath::Min((DoorOpenSeconds - Left) / 0.35f, Left / 0.45f), 0.f, 1.f);   // swings open quickly, waits, shuts a little slower
	return X * X * (3.f - 2.f * X);
}

void AContactVehicle::UpdateDoors(float Dt)
{
	if (!UsesImportedModel() || !Spec) { return; }
	// Somebody got in or out: the door by their seat (front or rear row, left or right of the vehicle) swings open.
	for (int32 i = 0; i < SeatCount; ++i)
	{
		const bool bNow = Seats[i] != nullptr;
		if (bNow == bSeatWasOccupied[i]) { continue; }
		bSeatWasOccupied[i] = bNow;
		if (!bDoorsSynced || i >= GetSeatCount()) { continue; }   // somebody already aboard when this machine first saw the vehicle: nothing opens
		const bool bRight = SeatLocalLocation(i).Y > 0.f;
		int32 Slot = (bRight ? 1 : 0) + (i >= 2 ? 2 : 0);
		if (GetDoorOpen(Slot) <= 0.f && DoorSecondsLeft[Slot] <= 0.f)
		{
			bool bHas = false;
			for (const FName& N : DoorNames(Slot)) { if (Model.Pivot(N)) { bHas = true; break; } }
			if (!bHas) { Slot = bRight ? 1 : 0; }   // no rear door on this model: the front one serves
		}
		DoorSecondsLeft[Slot] = DoorOpenSeconds;
	}
	bDoorsSynced = true;
	for (int32 Slot = 0; Slot < 4; ++Slot)
	{
		DoorSecondsLeft[Slot] = FMath::Max(0.f, DoorSecondsLeft[Slot] - Dt);
		const float Open = GetDoorOpen(Slot);
		const bool bRight = (Slot & 1) != 0;
		for (const FName& N : DoorNames(Slot))
		{
			if (Model.Pivot(N)) { Model.SetPivotRotation(N, FRotator(0.f, (bRight ? -1.f : 1.f) * DoorMaxDeg * Open, 0.f)); break; }
		}
	}
}

void AContactVehicle::AddHeliLook(float DYawDeg, float DPitchDeg)
{
	HeliLookYaw = FMath::Clamp(HeliLookYaw + DYawDeg, -120.f, 120.f);
	HeliLookPitch = FMath::Clamp(HeliLookPitch + DPitchDeg, -60.f, 45.f);
}

void AContactVehicle::UpdateCameras(float Dt)
{
	AController* C = GetController();
	if (!C || !IsLocallyControlled()) { return; }
	if (!DriverCamera->IsActive()) { ActivateCabinCamera(); }   // a client learns it is driving only by being given the pawn
	// The view turns with the vehicle (a mouse offset from straight ahead is kept), as it would for a person sitting in it.
	const float Yaw = GetActorRotation().Yaw;
	if (!bYawInit) { PrevYawDeg = Yaw; bYawInit = true; }
	const float D = FMath::FindDeltaAngleDegrees(PrevYawDeg, Yaw);
	PrevYawDeg = Yaw;
	FRotator CR = C->GetControlRotation();
	if (!FMath::IsNearlyZero(D)) { CR.Yaw += D; C->SetControlRotation(CR); }
	if (Spec->Kind == EKind::Helicopter) { DriverCamera->SetRelativeRotation(FRotator(HeliLookPitch, HeliLookYaw, 0.f)); }

	if (Spec->Kind == EKind::Tracked)
	{
		// turret toward the look direction at a limited rate
		const float Want = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, CR.Yaw);
		const float Cur = TurretYawDeg;
		if (GetPartHealth(EContactVehiclePart::Turret) > 0.f) { TurretYawDeg = Cur + FMath::Clamp(FMath::FindDeltaAngleDegrees(Cur, Want), -Spec->TurretTurnDegS * Dt, Spec->TurretTurnDegS * Dt); }
		GunPitchDeg = FMath::FInterpTo(GunPitchDeg, FMath::Clamp(CR.Pitch, -8.f, 18.f), Dt, 4.f);
	}
}

void AContactVehicle::KeepWeaponSolid()
{
	if (!bWeaponSolidFound)
	{
		bWeaponSolidFound = true;
		if (bCustomHeliMesh) { WeaponSolid.Add(HeliHullMesh); }
		else
		{
			for (UStaticMeshComponent* M : Model.Meshes)
			{
				bool bTurning = false;   // blades and propellers are not something to lean a rifle on
				for (const TCHAR* Name : { TEXT("main_rotor"), TEXT("tail_rotor"), TEXT("propeller") })
				{
					const USceneComponent* P = Model.Pivot(Name);
					bTurning |= P && M && (M == P || M->IsAttachedTo(P));
				}
				if (M && !bTurning) { WeaponSolid.Add(M); }
			}
		}
		if (BodyMesh && BodyMesh->GetNumSections() > 0) { WeaponSolid.Add(BodyMesh); }
		for (const TWeakObjectPtr<UPrimitiveComponent>& P : WeaponSolid)
		{
			P->BodyInstance.bAutoWeld = false;   // no part of the rigid body: it weighs nothing and touches nothing
			P->SetCollisionObjectType(WeaponSolidChannel);
			P->SetCollisionResponseToAllChannels(ECR_Ignore);
			P->SetGenerateOverlapEvents(false);
		}
	}
	if (WeaponSolidLeft <= 0.f) { for (const TWeakObjectPtr<UPrimitiveComponent>& P : WeaponSolid) { if (P.IsValid()) { P->SetCollisionEnabled(ECollisionEnabled::QueryOnly); } } }
	WeaponSolidLeft = 1.f;
}

void AContactVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (WeaponSolidLeft > 0.f && (WeaponSolidLeft -= DeltaSeconds) <= 0.f)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& P : WeaponSolid) { if (P.IsValid()) { P->SetCollisionEnabled(ECollisionEnabled::NoCollision); } }
	}
	if (bAwaitingGround)
	{
		if (!AContactTerrainStreamer::AnyTerrainWithoutCollisionAt(GetWorld(), GetActorLocation()))
		{
			bAwaitingGround = false;
			Chassis->SetSimulatePhysics(true);
			SpawnXform = GetActorTransform();   // settled pad once the ground exists
		}
		else { return; }
	}
	if (HasAuthority())
	{
		// Fuel burns while the vehicle is driven. With an empty tank the engine gives no power.
		const bool bDriven = Seats[0] != nullptr;
		if (bDriven && Fuel > 0.f)
		{
			const float Speed = GetSpeedMS();
			const float Load = 0.15f + FMath::Clamp(Speed / 20.f, 0.f, 1.5f) + FMath::Abs(Input.Throttle) * 0.35f;
			const bool bAir = Spec && (Spec->Kind == ContactVehicles::EKind::Helicopter || Spec->Kind == ContactVehicles::EKind::Aircraft);
			Fuel = FMath::Max(0.f, Fuel - DeltaSeconds * Load * (bAir ? 0.07f : 0.05f));
		}
		if (Fuel <= 0.f)
		{
			Input.Throttle = 0.f;
			Input.Lift = 0.f;
			if (Spec && Spec->Kind == ContactVehicles::EKind::Helicopter) { Collective = 0.f; bEngineRequested = false; }
		}
	}
	if (HasAuthority() || IsLocallyControlled())
	{
		// The server owns the physics; a client only sends input.
		if (HasAuthority() && DeltaSeconds > 0.f)
		{
			const float StepDt = FMath::Min(DeltaSeconds, 0.05f);
			StepPhysics(StepDt);
			// 4-corner water buoyancy & hydrodynamic drag for vehicles driving into rivers.
			if (Chassis && Chassis->IsSimulatingPhysics())
			{
				const FTransform T = GetActorTransform();
				const FVector Corners[4] =
				{
					FVector(Geo.BoxHalf.X * 0.72f, -Geo.BoxHalf.Y * 0.72f, -Geo.BoxHalf.Z),
					FVector(Geo.BoxHalf.X * 0.72f,  Geo.BoxHalf.Y * 0.72f, -Geo.BoxHalf.Z),
					FVector(-Geo.BoxHalf.X * 0.72f, -Geo.BoxHalf.Y * 0.72f, -Geo.BoxHalf.Z),
					FVector(-Geo.BoxHalf.X * 0.72f,  Geo.BoxHalf.Y * 0.72f, -Geo.BoxHalf.Z),
				};
				float MaxDepth = 0.f;
				int32 SubCount = 0;
				const float FullSubCm = FMath::Max(static_cast<float>(Geo.BoxHalf.Z) * 2.2f, 120.f);
				for (const FVector& C : Corners)
				{
					const FVector WPos = T.TransformPosition(C);
					const float D = ContactTerrain::GetWaterDepthAt(GetWorld(), WPos);
					if (D <= 1.f) { continue; }
					++SubCount;
					MaxDepth = FMath::Max(MaxDepth, D);
					const float Frac = FMath::Clamp(D / FullSubCm, 0.f, 1.25f);
					// Buoyancy force in UE units (kg * cm / s^2): slightly buoyant hull floats high enough to bob/wade.
					const float BuoyN = (MassKg * 980.f * 0.34f) * Frac;
					Chassis->AddForceAtLocation(FVector(0.f, 0.f, BuoyN), WPos);
				}
				if (SubCount > 0)
				{
					const float SubFrac = FMath::Clamp((MaxDepth / FullSubCm) * (SubCount * 0.25f), 0.f, 1.f);
					const FVector LinV = Chassis->GetPhysicsLinearVelocity();
					const FVector AngV = Chassis->GetPhysicsAngularVelocityInRadians();
					if (!bWasInWater && LinV.Size() > 220.f && GetNetMode() != NM_DedicatedServer)
					{
						if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld()))
						{
							Audio->PlayAt(ContactAudio::ESound::DebrisCrash, GetActorLocation(), FMath::Clamp(LinV.Size() / 650.f, 0.6f, 1.4f), EContactSurface::ShallowWater, true);
						}
					}
					bWasInWater = true;
					Chassis->SetPhysicsLinearVelocity(LinV * FMath::Exp(-1.85f * SubFrac * StepDt));
					Chassis->SetPhysicsAngularVelocityInRadians(AngV * FMath::Exp(-2.6f * SubFrac * StepDt));
				}
				else
				{
					bWasInWater = false;
				}
			}
		}
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateCameras(DeltaSeconds);
		UpdateVisuals(DeltaSeconds);
		UpdateEffects(DeltaSeconds);
		UpdateDoors(DeltaSeconds);
		const bool bHeli = Spec->Kind == EKind::Helicopter;
		const bool bSounding = bHeli ? RotorSpeed > 0.03f : Seats[0] != nullptr;   // a helicopter keeps sounding while its rotor runs down with nobody in it
		if (bSounding && !EngineSound)
		{
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { EngineSound = A->StartEngine(this, bHeli ? 4 : 6, bHeli); }
		}
		if (EngineSound)
		{
			if (bHeli) { EngineRpm = FMath::Lerp(IdleRpm, RedlineRpm, RotorSpeed * (0.8f + 0.2f * Collective)); }   // every machine knows the rotor speed and the lever
			EngineSound->SetVolumeMultiplier(bHeli ? FMath::Clamp(RotorSpeed * 1.4f, 0.f, 1.f) : (Seats[0] ? 1.f : 0.f));   // a parked, empty vehicle is silent
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { A->UpdateEngine(EngineSound, EngineRpm, bHeli ? Collective : FMath::Abs(Input.Throttle)); }
		}
	}
	if (HasAuthority())
	{
		// Occupants ride along.
		for (int32 i = 0; i < SeatCount; ++i)
		{
			if (AContactCharacter* C = Seats[i]) { C->SetActorLocationAndRotation(GetActorTransform().TransformPosition(SeatLocalLocation(i)), GetActorRotation() + FRotator(0, 0, 0), false, nullptr, ETeleportType::TeleportPhysics); }
		}
		// Nobody driving: let go of the controls.
		if (!Seats[0])
		{
			Input = FContactVehicleInput(); Input.Brake = 0.3f;
			if (Spec->Kind == EKind::Helicopter) { bEngineRequested = false; Collective = 0.f; }   // the pilot got out: engine off, lever down
		}
		StepCrew(DeltaSeconds);
	}
}

FVector AContactVehicle::SeatLocalLocation(int32 Seat) const
{
	if (!Spec || Spec->Seats.Num() == 0) { return FVector(70.f, -38.f, 25.f); }
	return Geo.ToLocal(Spec->Seats[FMath::Clamp(Seat, 0, Spec->Seats.Num() - 1)]);
}

int32 AContactVehicle::GetOccupantCount() const { int32 N = 0; for (const AContactCharacter* S : Seats) { N += S ? 1 : 0; } return N; }

int32 AContactVehicle::FindSeatOf(const AContactCharacter* C) const
{
	if (!C) { return INDEX_NONE; }
	for (int32 i = 0; i < SeatCount; ++i) { if (Seats[i] == C) { return i; } }
	return INDEX_NONE;
}

bool AContactVehicle::CanFireFromSeat(int32 Seat) const
{
	return Spec && Spec->Kind == EKind::Helicopter && Seat >= 2 && Seat < GetSeatCount();   // seat 0 flies, seat 1 is the co-pilot's: the cabin seats have the open doors
}

int32 AContactVehicle::NextFreeSeat(int32 From) const
{
	const int32 N = FMath::Min(GetSeatCount(), SeatCount);
	for (int32 Step = 1; Step <= N; ++Step)
	{
		const int32 j = ((From < 0 ? 0 : From) + Step) % N;
		if (!Seats[j]) { return j; }
	}
	return INDEX_NONE;
}

bool AContactVehicle::SwitchSeat(AContactCharacter* C, int32 To, FString* OutWhy)
{
	auto Refuse = [OutWhy](const TCHAR* Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	if (!HasAuthority() || !C) { return Refuse(TEXT("not the server")); }
	const int32 From = FindSeatOf(C);
	if (From == INDEX_NONE) { return Refuse(TEXT("not aboard")); }
	if (To == From) { return Refuse(TEXT("already there")); }
	if (To < 0 || To >= FMath::Min(GetSeatCount(), SeatCount)) { return Refuse(TEXT("no such seat")); }
	if (Seats[To]) { return Refuse(TEXT("that seat is taken")); }
	if ((From == 0 || To == 0) && !CanExitNow()) { return Refuse(TEXT("the pilot's seat cannot be changed in the air")); }   // a flying helicopter with nobody at the controls would fall
	Seats[From] = nullptr;
	Seats[To] = C;
	if (LoadedSeats & (1 << From)) { LoadedSeats = static_cast<uint8>((LoadedSeats & ~(1 << From)) | (1 << To)); }
	if (From == 0)
	{
		// The pilot steps back into the cabin: the vehicle lets go of the controls and the person gets their own body back.
		if (AController* PC = GetController()) { PC->UnPossess(); PC->Possess(C); }
	}
	else if (To == 0)
	{
		if (AController* PC = C->GetController()) { PC->UnPossess(); PC->Possess(this); }
	}
	C->SetActorLocationAndRotation(GetActorTransform().TransformPosition(SeatLocalLocation(To)), GetActorRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	UE_LOG(LogContact, Display, TEXT("SEAT: %s moves from seat %d to seat %d of %s"), *GetNameSafe(C), From, To, *GetNameSafe(this));
	return true;
}

int32 AContactVehicle::GetCasualtyCount() const
{
	int32 N = 0;
	for (const AContactCharacter* C : Seats)
	{
		const AContactSoldier* S = Cast<AContactSoldier>(C);
		if (S && S->Medical && (S->Medical->IsDeadAnywhere() || S->Medical->IsUnconsciousAnywhere())) { ++N; }
	}
	return N;
}

bool AContactVehicle::TryLoadCasualty(AContactSoldier* Casualty, FString* OutWhy)
{
	auto Refuse = [OutWhy](const TCHAR* Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	if (!HasAuthority()) { return Refuse(TEXT("not the server")); }
	if (!Casualty || !Casualty->Medical) { return Refuse(TEXT("nobody to load")); }
	if (FindSeatOf(Casualty) != INDEX_NONE) { return Refuse(TEXT("already aboard")); }
	if (!ContactCarry::IsCasualty(Casualty)) { return Refuse(TEXT("they are not a casualty")); }
	if (DistanceToHull(Casualty->GetActorLocation()) > LoadReachCm) { return Refuse(TEXT("too far from the vehicle")); }
	// The stabilise-then-move rule: somebody still bleeding badly dies on the way. Dead bodies can be taken (to bury or to count) without it.
	if (!Casualty->Medical->IsDeadAnywhere() && !Casualty->Medical->GetModel().IsStabilised()) { return Refuse(TEXT("still bleeding: treat them first")); }
	int32 Free = INDEX_NONE;
	for (int32 i = 1; i < FMath::Min(GetSeatCount(), SeatCount); ++i) { if (!Seats[i]) { Free = i; break; } }
	if (Free == INDEX_NONE) { return Refuse(TEXT("no free seat")); }

	if (UContactCarryComponent* Holder = UContactCarryComponent::FindHolder(Casualty)) { Holder->Drop(); }
	if (Casualty->Treat) { Casualty->Treat->Cancel(TEXT("loaded")); }
	Seats[Free] = Casualty;
	LoadedSeats |= static_cast<uint8>(1 << Free);
	Casualty->GetCharacterMovement()->StopMovementImmediately();
	Casualty->GetCharacterMovement()->DisableMovement();
	Casualty->SetActorEnableCollision(false);
	Casualty->SetActorHiddenInGame(true);
	Casualty->SetVehicle(this);
	Casualty->SetActorLocationAndRotation(GetActorTransform().TransformPosition(SeatLocalLocation(Free)), GetActorRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	UE_LOG(LogContact, Display, TEXT("MEDEVAC: %s is loaded into seat %d of %s"), *GetNameSafe(Casualty), Free, *GetNameSafe(this));
	return true;
}

AContactSoldier* AContactVehicle::UnloadCasualty()
{
	if (!HasAuthority() || !CanExitNow()) { return nullptr; }
	for (int32 i = 1; i < SeatCount; ++i)
	{
		AContactSoldier* S = Cast<AContactSoldier>(Seats[i]);
		if (S && S->Medical && (S->Medical->IsDeadAnywhere() || S->Medical->IsUnconsciousAnywhere()))
		{
			if (Exit(S)) { return S; }
		}
	}
	return nullptr;
}

int32 AContactVehicle::TryEnter(AContactCharacter* C)
{
	if (!HasAuthority() || !C || C->GetController() == nullptr) { return INDEX_NONE; }
	for (int32 i = 0; i < SeatCount; ++i) { if (Seats[i] == C) { return i; } }
	if (const AContactSoldier* Carrier = Cast<AContactSoldier>(C)) { if (Carrier->Carry && Carrier->Carry->IsCarrying()) { return INDEX_NONE; } }   // load the casualty first (or put them down)
	const int32 N = FMath::Min(GetSeatCount(), SeatCount);
	for (int32 i = 0; i < N; ++i)
	{
		if (Seats[i]) { continue; }
		Seats[i] = C;
		C->GetCharacterMovement()->DisableMovement();
		C->SetActorEnableCollision(false);
		C->SetActorHiddenInGame(true);   // there is no seated pose: occupants are not drawn (a standing soldier would stand through the roof)
		if (AContactSoldier* Sv = Cast<AContactSoldier>(C)) { Sv->SetVehicle(this); }
		AController* PC = C->GetController();
		if (i == 0 && PC)
		{
			PC->UnPossess();
			PC->Possess(this);
		}
		return i;
	}
	return INDEX_NONE;
}

bool AContactVehicle::CanExitNow() const
{
	if (Spec->Kind != EKind::Helicopter && Spec->Kind != EKind::Aircraft) { return true; }
	if (Spec->Kind == EKind::Helicopter) { return GetAltitudeAglCm() < 90.f && GetSpeedMS() < 3.f; }   // on its skids: a helicopter hovering at head height is still flying
	return GetAltitudeAglCm() < 250.f && GetSpeedMS() < 6.f;   // never out of a flying aircraft
}

bool AContactVehicle::Exit(AContactCharacter* C)
{
	if (!HasAuthority() || !C) { return false; }
	for (int32 i = 0; i < SeatCount; ++i)
	{
		if (Seats[i] != C) { continue; }
		if (!CanExitNow()) { return false; }
		Seats[i] = nullptr;
		LoadedSeats &= static_cast<uint8>(~(1 << i));
		// Out of the door on this seat's side, beyond the hull's own width, at the seat's own fore/aft position.
		const FVector Seat = SeatLocalLocation(i);
		const float Side = Seat.Y <= 0.f ? -1.f : 1.f;
		const float Out = static_cast<float>(Geo.BoxHalf.Y) + Spec->ExitSideCm;
		FVector Where = GetActorTransform().TransformPosition(FVector(Seat.X, Side * Out, 0.f));
		// ground under that spot (the capsule is set down on it)
		FHitResult Hit; FCollisionQueryParams Q(SCENE_QUERY_STAT(VehicleExit), false, this);
		float CapsuleHalf = 90.f;
		if (const UCapsuleComponent* Cap = C->GetCapsuleComponent()) { CapsuleHalf = Cap->GetScaledCapsuleHalfHeight(); }
		if (GetWorld()->LineTraceSingleByChannel(Hit, Where + FVector(0, 0, 600), Where - FVector(0, 0, 3000), ECC_Visibility, Q)
			|| GetWorld()->LineTraceSingleByChannel(Hit, Where + FVector(0, 0, 600), Where - FVector(0, 0, 3000), ECC_WorldStatic, Q)) { Where.Z = Hit.ImpactPoint.Z + CapsuleHalf + 5.f; }
		else { Where.Z = GetActorLocation().Z; }
		C->SetActorLocation(Where, false, nullptr, ETeleportType::TeleportPhysics);
		C->SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
		C->SetActorEnableCollision(true);
		C->SetActorHiddenInGame(false);
		if (AContactSoldier* Sv = Cast<AContactSoldier>(C)) { Sv->SetVehicle(nullptr); }
		C->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		if (i == 0 && GetController())
		{
			AController* PC = GetController();
			PC->UnPossess();
			PC->Possess(C);
			// somebody else still aboard takes the controls only by walking to the seat and pressing the key; the vehicle just idles
		}
		return true;
	}
	return false;
}

bool AContactVehicle::Eject(AContactCharacter* C, const FVector& VelocityCmS, float LimpSeconds)
{
	if (!HasAuthority() || !C) { return false; }
	for (int32 i = 0; i < SeatCount; ++i)
	{
		if (Seats[i] != C) { continue; }
		Seats[i] = nullptr;
		LoadedSeats &= static_cast<uint8>(~(1 << i));
		const FVector Seat = SeatLocalLocation(i);
		const float Side = Seat.Y <= 0.f ? -1.f : 1.f;
		float CapsuleHalf = 90.f, CapsuleR = 34.f;
		if (const UCapsuleComponent* Cap = C->GetCapsuleComponent()) { CapsuleHalf = Cap->GetScaledCapsuleHalfHeight(); CapsuleR = Cap->GetScaledCapsuleRadius(); }
		// Out through the side of the hull, at the seat's own height (a roof or a door is in the way of nothing: the body has already left).
		const FVector Local(Seat.X, Side * (static_cast<float>(Geo.BoxHalf.Y) + CapsuleR + 25.f), FMath::Max(Seat.Z, 0.f) + 20.f);
		C->SetActorLocation(GetActorTransform().TransformPosition(Local), false, nullptr, ETeleportType::TeleportPhysics);
		C->SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
		C->SetActorEnableCollision(true);
		C->SetActorHiddenInGame(false);
		if (AContactSoldier* Sv = Cast<AContactSoldier>(C)) { Sv->SetVehicle(nullptr); }
		C->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		if (i == 0 && GetController())
		{
			AController* PC = GetController();
			PC->UnPossess();
			PC->Possess(C);
		}
		if (AContactSoldier* S = Cast<AContactSoldier>(C)) { S->GoLimp(LimpSeconds, VelocityCmS); }
		UE_LOG(LogContact, Display, TEXT("EJECT %s from %s seat %d at %.0f km/h"), *GetNameSafe(C), *GetNameSafe(this), i, VelocityCmS.Size() * 0.036);
		return true;
	}
	return false;
}

void AContactVehicle::CrashCrew(float DeltaVMS, const FVector& OldVelocityCmS)
{
	if (!HasAuthority()) { return; }
	LastCrashDeltaVMS = FMath::Max(LastCrashDeltaVMS, DeltaVMS);
	if (DeltaVMS <= RestrainedDeltaVMS) { return; }
	// The crew carry on at the vehicle's old velocity until the belt, the dash or the windscreen stops them: only the excess over what a belt takes up hurts.
	const float Excess = DeltaVMS - RestrainedDeltaVMS;
	const float Energy = 0.5f * 30.f * Excess * Excess;       // 30 kg of head and trunk
	const bool bEject = DeltaVMS >= EjectionDeltaVMS;
	const FVector Dir = OldVelocityCmS.GetSafeNormal();
	TArray<AContactCharacter*> Crew;
	for (AContactCharacter* C : Seats) { if (C) { Crew.Add(C); } }
	UE_LOG(LogContact, Display, TEXT("CRASH %s: %.1f m/s change of speed, %.0f J to each of %d crew%s"), *GetNameSafe(this), DeltaVMS, Energy, Crew.Num(), bEject ? TEXT(", they are thrown out") : TEXT(""));
	for (AContactCharacter* C : Crew)
	{
		AContactSoldier* S = Cast<AContactSoldier>(C);
		if (S && S->Medical)
		{
			S->Medical->ApplyBluntTrauma(S->GetActorLocation() + FVector(0, 0, 40), Dir, Energy);
		}
		if (bEject)
		{
			const FVector Launch = (OldVelocityCmS * 0.6 + FVector(0, 0, 200)).GetClampedToMaxSize(2000.0);
			Eject(C, Launch, FMath::Clamp(2.5f + 0.1f * DeltaVMS, 3.f, 6.f));
		}
	}
}

void AContactVehicle::StepCrew(float Dt)
{
	if (!HasAuthority() || Dt <= 0.f || !Chassis) { return; }
	CrashCooldown = FMath::Max(0.f, CrashCooldown - Dt);
	const FVector V = Chassis->GetPhysicsLinearVelocity();
	VelHistory.Add(V);
	while (VelHistory.Num() > 7) { VelHistory.RemoveAt(0); }   // roughly a tenth of a second
	if (GetOccupantCount() > 0 && CrashCooldown <= 0.f && VelHistory.Num() > 1)
	{
		// The biggest change of velocity between now and any moment in the last tenth of a second.
		float Biggest = 0.f; FVector From = V;
		for (const FVector& Old : VelHistory)
		{
			const float D = static_cast<float>((V - Old).Size() * 0.01);
			if (D > Biggest) { Biggest = D; From = Old; }
		}
		LastCrashDeltaVMS = FMath::Max(LastCrashDeltaVMS, Biggest);
		if (Biggest > RestrainedDeltaVMS)
		{
			CrashCrew(Biggest, From);
			CrashCooldown = 0.6f;
			VelHistory.Reset();
		}
	}
	// On its roof: the crew are not going to be sat in it.
	// (An aircraft rolling in the air is not a crash: the crew stay strapped in until it hits something.)
	const bool bFlying = (Spec->Kind == EKind::Helicopter || Spec->Kind == EKind::Aircraft) && GetAltitudeAglCm() > 250.f;
	UpsideDownSeconds = (IsUpright() || bFlying) ? 0.f : UpsideDownSeconds + Dt;
	if (UpsideDownSeconds > 1.f && GetOccupantCount() > 0) { CrashCrew(EjectionDeltaVMS, V); UpsideDownSeconds = -1000.f; }

	// Somebody who is dead or out cold does not sit at the wheel: they slump out of the door (not out of a flying aircraft: they stay strapped in).
	for (int32 i = 0; i < SeatCount; ++i)
	{
		AContactSoldier* S = Cast<AContactSoldier>(Seats[i].Get());
		if (S && S->IsIncapacitated() && !S->IsLimp() && CanExitNow() && CrashCooldown <= 0.f && !(LoadedSeats & (1 << i))) { Exit(S); }
	}
}

void AContactVehicle::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	bYawInit = false;
	if (NewController) { NewController->SetControlRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f)); }
	ActivateCabinCamera();
}

void AContactVehicle::UnPossessed()
{
	Super::UnPossessed();
	if (DriverCamera) { DriverCamera->SetActive(false); }
	Input = FContactVehicleInput();
}
