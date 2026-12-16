// CONTACT - CoreGame tests: a throwaway game world with real physics, real collision and real characters.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/WorldSettings.h"
#include "EngineUtils.h"
#include "UObject/UObjectGlobals.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Actor.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ContactCharacter.h"
#include "ContactMovementComponent.h"
#include "ContactSurface.h"

class FContactTestWorld
{
public:
	FContactTestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("ContactTestWorld")));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		FURL URL;
		World->InitializeActorsForPlay(URL);
		World->BeginPlay();
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
	}

	~FContactTestWorld()
	{
		if (World)
		{
			World->BeginTearingDown();
			for (FActorIterator It(World); It; ++It)
			{
				It->RouteEndPlay(EEndPlayReason::EndPlayInEditor);
			}
			World->SetBegunPlay(false);
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			World = nullptr;
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}
	}

	AActor* AddBox(const FVector& Center, const FVector& Size, const FRotator& Rotation = FRotator::ZeroRotator, EContactSurface Surface = EContactSurface::Default)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(Center, Rotation, Params);
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("Box"));
		Box->SetBoxExtent(Size * 0.5, false);
		Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		UPhysicalMaterial* PM = NewObject<UPhysicalMaterial>(Actor);
		PM->SurfaceType = ContactSurface::ToPhysicalSurface(Surface);
		Box->BodyInstance.SetPhysMaterialOverride(PM);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();
		Actor->SetActorLocationAndRotation(Center, Rotation);
		return Actor;
	}

	/** A 500 m square floor whose top face is at Z = 0. */
	AActor* AddFloor(EContactSurface Surface = EContactSurface::Default)
	{
		return AddBox(FVector(0, 0, -50), FVector(50000, 50000, 100), FRotator::ZeroRotator, Surface);
	}

	AContactCharacter* SpawnSoldier(const FVector& FeetLocation, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		return SpawnAs<AContactCharacter>(FeetLocation, Rotation);
	}

	template <typename TCharacter>
	TCharacter* SpawnAs(const FVector& FeetLocation, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		TCharacter* C = World->SpawnActor<TCharacter>(FeetLocation + FVector(0, 0, 90.f), Rotation, Params);
		if (C)
		{
			C->bForceLocalSimulationForTests = true;
			if (UContactMovementComponent* Move = C->GetContactMovement())
			{
				Move->bRunPhysicsWithNoController = true;
				Move->SetDefaultMovementMode();
			}
		}
		return C;
	}

	/** One engine frame. GFrameCounter must advance or the tick manager skips tick functions it has already visited "this frame". */
	void Step(float Dt)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, Dt);
	}

	void Tick(int32 Frames, float Dt = 1.f / 60.f)
	{
		for (int32 i = 0; i < Frames; ++i)
		{
			Step(Dt);
		}
	}

	template <typename TFunc>
	void Tick(int32 Frames, TFunc PerFrame, float Dt = 1.f / 60.f)
	{
		for (int32 i = 0; i < Frames; ++i)
		{
			PerFrame(i);
			Step(Dt);
		}
	}

	UWorld* World = nullptr;
};

#endif // WITH_DEV_AUTOMATION_TESTS
