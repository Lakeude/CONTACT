// CONTACT - ContactCamera

#include "ContactChestCameraComponent.h"
#include "HAL/IConsoleManager.h"

UContactChestCameraComponent::UContactChestCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bUsePawnControlRotation = false; // The view is the chest, never the controller.
	bConstrainAspectRatio = false;
	Rig.Configure(Settings, Settings.RandomSeed);
	FieldOfView = Settings.FieldOfViewDeg;
}

void UContactChestCameraComponent::BeginPlay()
{
	Super::BeginPlay();
	ApplySettings(Settings);
	// Clip geometry that would otherwise sit inside the lens (own sleeve interiors).
	if (IConsoleVariable* Near = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SetNearClipPlane")))
	{
		Near->Set(14.f, ECVF_SetByCode);
	}
}

void UContactChestCameraComponent::ApplySettings(const FContactChestCameraSettings& NewSettings)
{
	Settings = NewSettings;
	Rig.Configure(Settings, Settings.RandomSeed);
	SetFieldOfView(Settings.FieldOfViewDeg);
}

void UContactChestCameraComponent::UpdateFromBody(float DeltaTime, const FContactBodyMotion& Motion)
{
	Rig.Update(DeltaTime, Motion, LastOutput);
	SetWorldLocationAndRotationNoPhysics(LastOutput.Location, LastOutput.Rotation.Rotator());
}
