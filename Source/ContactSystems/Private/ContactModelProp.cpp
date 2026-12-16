#include "ContactModelProp.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AContactModelProp::AContactModelProp()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;                 // spawned by the server's game mode; clients build the same model from the replicated slug
	bNetLoadOnClient = true;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(0.2f);
	SetNetCullDistanceSquared(1500000.f * 1500000.f);
	SetCanBeDamaged(false);
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

AContactModelProp* AContactModelProp::Create(UWorld* World, const FString& Slug, const FTransform& Where, bool bBlocksPlayers)
{
	if (!World) { return nullptr; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactModelProp* A = World->SpawnActorDeferred<AContactModelProp>(AContactModelProp::StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!A) { return nullptr; }
	A->ModelSlug = Slug;
	A->bBlocks = bBlocksPlayers;
	A->FinishSpawning(Where);
	return A;
}

void AContactModelProp::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Build();
}

void AContactModelProp::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

void AContactModelProp::Build()
{
	if (bBuilt || ModelSlug.IsEmpty() || !GetRootComponent()) { return; }
	bBuilt = true;
	Instance = ContactAssets::Spawn(this, GetRootComponent(), ModelSlug, bBlocks ? ContactAssets::ECollision::Block : ContactAssets::ECollision::None);
}

void AContactModelProp::OnRep_Slug() { Build(); }

void AContactModelProp::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AContactModelProp, ModelSlug, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AContactModelProp, bBlocks, COND_InitialOnly);
}
