// CONTACT - ContactCamera

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "ContactChestRig.h"
#include "ContactChestCameraComponent.generated.h"

/**
 * The player's only view of the world: a camera physically mounted on the chest.
 * It does not tick on its own. The owning character feeds it a FContactBodyMotion every frame so the update order
 * (body -> camera) is explicit and deterministic.
 */
UCLASS(ClassGroup = (Contact), meta = (BlueprintSpawnableComponent))
class CONTACTCAMERA_API UContactChestCameraComponent : public UCameraComponent
{
	GENERATED_BODY()

public:
	UContactChestCameraComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chest Camera")
	FContactChestCameraSettings Settings;

	/** Apply the (possibly edited) settings to the rig and camera. */
	UFUNCTION(BlueprintCallable, Category = "Chest Camera")
	void ApplySettings(const FContactChestCameraSettings& NewSettings);

	/** Step the rig and move this component to the resulting world pose. */
	void UpdateFromBody(float DeltaTime, const FContactBodyMotion& Motion);

	const FContactChestRigOutput& GetLastOutput() const { return LastOutput; }

	virtual void BeginPlay() override;

private:
	FContactChestRig Rig;
	FContactChestRigOutput LastOutput;
};
