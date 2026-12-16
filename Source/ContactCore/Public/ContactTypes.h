// CONTACT - ContactCore
// Shared enumerations used by every body/camera/audio module.

#pragma once

#include "CoreMinimal.h"
#include "ContactTypes.generated.h"

/** Discrete classification of the (continuous) stance level. The physical state is FContactBodyMotion::StanceLevel. */
UENUM(BlueprintType)
enum class EContactStance : uint8
{
	Standing,
	Crouching,
	Kneeling,
	Prone,
};

/** Requested locomotion intensity. Slow-walk / fast-walk / jog sub-gaits are NOT implemented yet (see Docs/STATUS.md). */
UENUM(BlueprintType)
enum class EContactGait : uint8
{
	Walk,
	Run,
	Sprint,
};

/**
 * Physical surface classes. The numeric value equals the engine EPhysicalSurface index
 * (SurfaceType1 == Concrete, ...), registered in Config/DefaultEngine.ini [/Script/Engine.PhysicsSettings].
 * Keep both lists in sync.
 */
UENUM(BlueprintType)
enum class EContactSurface : uint8
{
	Default = 0,
	Concrete,
	Asphalt,
	Wood,
	Metal,
	Stone,
	Gravel,
	Soil,
	Grass,
	Sand,
	Mud,
	Snow,
	ShallowWater,
	Glass,
	Count UMETA(Hidden),
};
