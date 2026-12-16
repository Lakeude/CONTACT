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
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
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
	ModelRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ModelRoot"));
	ModelRoot->SetupAttachment(Chassis);
	ModelRoot->SetRelativeLocation(FVector(0.f, 0.f, -118.5f));   // the model's origin is its ground contact (ApplySpec sets the real value)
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
	DOREPLIFETIME(AContactVehicle, BuildCargo);
	DOREPLIFETIME(AContactVehicle, AmmoCargo);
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
			ContactModels::BuildTruckBody().Build(BodyMesh, false);
			const FContactMeshKit Wheel = ContactModels::BuildWheel(WheelRadiusCm, 30.f);
			for (int32 i = 0; i < 4; ++i)
			{
				Wheel.Build(WheelMesh[i], false);
			}
		}
		Recording->SetTargetCamera(DriverCamera);
	}
	Chassis->SetMassOverrideInKg(NAME_None, MassKg, true);
	ActivateCabinCamera();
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
	if (!HasAuthority() || !Spec || Spec->Kind != EKind::Helicopter) { return; }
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
	UE_LOG(LogContact, Display, TEXT("HELI %s: respawned after wreck"), *GetNameSafe(this));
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
			Model.SetPivotRotation(TEXT("main_rotor"), FRotator(0.f, RotorAngleDeg, 0.f));
			Model.SetPivotRotation(TEXT("tail_rotor"), FRotator(RotorAngleDeg * 4.5f, 0.f, 0.f));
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
		TurretYawDeg = Cur + FMath::Clamp(FMath::FindDeltaAngleDegrees(Cur, Want), -Spec->TurretTurnDegS * Dt, Spec->TurretTurnDegS * Dt);
		GunPitchDeg = FMath::FInterpTo(GunPitchDeg, FMath::Clamp(CR.Pitch, -8.f, 18.f), Dt, 4.f);
	}
}

void AContactVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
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
	if (HasAuthority() || IsLocallyControlled())
	{
		// The server owns the physics; a client only sends input.
		if (HasAuthority() && DeltaSeconds > 0.f) { StepPhysics(FMath::Min(DeltaSeconds, 0.05f)); }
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
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { EngineSound = A->StartEngine(this, bHeli ? 4 : 6); }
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
