// CONTACT - CoreGame: the replay viewer.
//
// While a recorded match plays back (UContactReplaySubsystem::PlayReplay, started from the main menu's Replays page or with -ContactPlayReplay=<name>)
// the engine spawns this controller as the viewer. It has no body: it watches through a camera that either follows a soldier or vehicle from behind
// (Tab cycles, hold the right mouse button to orbit, wheel to zoom) or flies free (F). A timeline bar pauses, scrubs and changes the speed.
//
// A replay holds what the server replicated, so it replays the soldiers, vehicles, shots' effects as they were REPLICATED. Anything the server
// never sends (the first-person camera view of a player, voice, cosmetic ragdolls simulated locally) is not in it.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ContactReplayController.generated.h"

class ACameraActor;
class UDemoNetDriver;
class SWidget;

UCLASS()
class CONTACT_API AContactReplayController : public APlayerController
{
	GENERATED_BODY()
public:
	AContactReplayController();
	virtual void ReceivedPlayer() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void SeekBy(float Seconds);
	void SeekTo(float Seconds);
	void SetSpeed(float NewSpeed);
	void TogglePaused();
	void CycleTarget(int32 Direction);
	void ToggleFreeCamera();
	void ExitToMenu();

	bool IsPausedNow() const { return bPaused; }
	float GetSpeed() const { return Speed; }
	bool IsFree() const { return bFree; }
	float GetTime() const;
	float GetTotal() const;
	FString DescribeTarget() const;

private:
	UDemoNetDriver* Driver() const;
	void InitViewer();
	void BuildUi();
	void GatherTargets();
	void PlaceCamera(float Dt);

	bool bViewerReady = false;
	bool bPaused = false;
	bool bFree = false;
	bool bScrubbing = false;
	float ScrubFraction = 0.f;
	float Speed = 1.f;
	float Yaw = 0.f, Pitch = -12.f, Dist = 460.f;
	FVector FreeLocation = FVector::ZeroVector;
	int32 TargetIndex = 0;

	UPROPERTY() TArray<TObjectPtr<AActor>> Targets;
	UPROPERTY() TObjectPtr<ACameraActor> Cam;
	TSharedPtr<SWidget> Root;
};
