// CONTACT - ContactSystems: radio link model between human players.
//
// This is the physics of who can hear whom: free-space path loss, radio horizon, terrain/structure obstruction, rain fade, noise floor
// -> signal-to-noise -> intelligibility. The voice itself (microphone, Opus, network, playback) is in ContactVoice.h and uses this
// model to decide who hears whom and how clearly.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactRadio.generated.h"

struct FContactRadioLink
{
	float DistanceM = 0.f;
	float PathLossDb = 0.f;
	float ObstructionDb = 0.f;
	float RxPowerDbm = -200.f;
	float SnrDb = -100.f;
	float Intelligibility = 0.f;   // 0 (nothing) .. 1 (clear)
	bool bLineOfSight = true;
};

namespace ContactRadio
{
	CONTACTSYSTEMS_API float FreeSpacePathLossDb(float DistanceKm, float FrequencyMHz);
	/** Maximum smooth-earth radio line of sight for antenna heights in metres. */
	CONTACTSYSTEMS_API float RadioHorizonKm(float TxHeightM, float RxHeightM);
	CONTACTSYSTEMS_API float IntelligibilityFromSnr(float SnrDb);
	CONTACTSYSTEMS_API FContactRadioLink ComputeLink(const UWorld* World, const FVector& TxCm, const FVector& RxCm, float FrequencyMHz, float TxPowerWatts, float RainMmPerHour, const AActor* IgnoreA, const AActor* IgnoreB);
}

UCLASS(ClassGroup = "Contact")
class CONTACTSYSTEMS_API UContactRadioComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UContactRadioComponent();

	UPROPERTY(EditAnywhere, Category = "Radio") float FrequencyMHz = 150.f;
	UPROPERTY(EditAnywhere, Category = "Radio") float TxPowerWatts = 5.f;
	UPROPERTY(ReplicatedUsing = OnRep_Transmitting) bool bTransmitting = false;
	UFUNCTION() void OnRep_Transmitting();
	/** Push-to-talk (owner). Replicated; every radio that can hear this one plays the squelch burst. The voice follows in ContactVoice. */
	void SetPushToTalk(bool bOn);
	UFUNCTION(Server, Reliable) void ServerSetPushToTalk(bool bOn);
	UPROPERTY(EditAnywhere, Category = "Radio") bool bPoweredOn = true;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	struct FListener { TWeakObjectPtr<UContactRadioComponent> Radio; FContactRadioLink Link; };
	/** Every powered radio in the world on this frequency that can hear this one, best first. */
	TArray<FListener> FindListeners(float MinIntelligibility = 0.05f) const;
};
