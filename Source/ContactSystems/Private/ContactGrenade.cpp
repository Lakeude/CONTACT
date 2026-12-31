// CONTACT - ContactSystems: throwable grenades.

#include "ContactGrenade.h"
#include "ContactDestruction.h"
#include "ContactFx.h"
#include "ContactFeedback.h"
#include "ContactAudio.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/PlayerController.h"

AContactGrenade::AContactGrenade()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = true;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(6.f);
	Collision->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Collision->SetNotifyRigidBodyCollision(true);
	Collision->SetCanEverAffectNavigation(false);
	SetRootComponent(Collision);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.12f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded()) { Mesh->SetStaticMesh(Sphere.Object); }

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->InitialSpeed = 1800.f;
	Movement->MaxSpeed = 2800.f;
	Movement->bRotationFollowsVelocity = true;
	Movement->bShouldBounce = true;
	Movement->Bounciness = 0.35f;
	Movement->Friction = 0.4f;
	Movement->ProjectileGravityScale = 1.15f;
}

void AContactGrenade::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactGrenade, Kind);
	DOREPLIFETIME(AContactGrenade, FuseSeconds);
}

AContactGrenade* AContactGrenade::Throw(UWorld* World, AActor* InstigatorActor, EContactGrenadeKind InKind, const FVector& Start, const FVector& VelocityCmS, float InFuseSeconds)
{
	if (!World || World->GetNetMode() == NM_Client) { return nullptr; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	P.Instigator = Cast<APawn>(InstigatorActor);
	P.Owner = InstigatorActor;
	AContactGrenade* G = World->SpawnActor<AContactGrenade>(Start, VelocityCmS.Rotation(), P);
	if (!G) { return nullptr; }
	G->Kind = InKind;
	G->FuseSeconds = FMath::Clamp(InFuseSeconds, 0.6f, 6.f);
	if (G->Movement) { G->Movement->Velocity = VelocityCmS; }
	G->Arm();
	return G;
}

void AContactGrenade::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority() && !bArmed) { Arm(); }
}

void AContactGrenade::Arm()
{
	if (bArmed || !GetWorld()) { return; }
	bArmed = true;
	GetWorldTimerManager().SetTimer(FuseTimer, this, &AContactGrenade::Detonate, FuseSeconds, false);
}

void AContactGrenade::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bSmoking) { return; }
	SmokeSecondsLeft -= DeltaSeconds;
	SmokeEmitAccum += DeltaSeconds;
	if (SmokeEmitAccum >= 0.28f)
	{
		SmokeEmitAccum = 0.f;
		if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld()))
		{
			Fx->Smoke(GetActorLocation() + FVector(0.f, 0.f, 12.f), FVector(0.f, 0.f, 40.f), 90.f, 3.5f, FLinearColor(0.72f, 0.74f, 0.78f), 0.7f);
		}
	}
	if (SmokeSecondsLeft <= 0.f) { Destroy(); }
}

void AContactGrenade::Detonate()
{
	UWorld* World = GetWorld();
	if (!World) { Destroy(); return; }
	const FVector At = GetActorLocation();

	if (Kind == EContactGrenadeKind::Frag)
	{
		if (HasAuthority())
		{
			ContactExplosion::Detonate(World, At, 0.55e6f, GetInstigator() ? static_cast<AActor*>(GetInstigator()) : GetOwner());
			ContactExplosion::SpawnGroundBurst(World, At, 0.55e6f);
		}
		Destroy();
		return;
	}

	if (Kind == EContactGrenadeKind::Flash)
	{
		if (World->GetNetMode() != NM_DedicatedServer)
		{
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(World))
			{
				A->PlayAt(ContactAudio::ESound::Explosion, At, 0.55f, EContactSurface::Default, true, 1.6f);
			}
			if (const APlayerController* PC = World->GetFirstPlayerController())
			{
				FVector ViewLoc; FRotator ViewRot;
				PC->GetPlayerViewPoint(ViewLoc, ViewRot);
				const float Dist = static_cast<float>(FVector::Dist(ViewLoc, At));
				if (Dist < 900.f)
				{
					ContactFeedback::AddBlast(Dist, 0.15f);
					if (ContactFeedback::GetDeafness() > 0.2f)
					{
						if (UContactAudioSubsystem* Au = UContactAudioSubsystem::Get(World))
						{
							Au->PlayUI(ContactAudio::ESound::Ringing, 0.25f + 0.5f * ContactFeedback::GetDeafness());
						}
					}
				}
			}
		}
		if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World))
		{
			Fx->Smoke(At, FVector(0.f, 0.f, 80.f), 55.f, 0.6f, FLinearColor(1.f, 1.f, 0.92f), 0.9f);
		}
		Destroy();
		return;
	}

	// Smoke cloud: park the can and billow for ~14 s.
	if (Movement) { Movement->StopMovementImmediately(); Movement->SetActive(false); }
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetVisibility(false);
	bSmoking = true;
	SmokeSecondsLeft = 14.f;
	SmokeEmitAccum = 0.28f; // emit immediately
}
