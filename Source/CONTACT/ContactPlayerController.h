// CONTACT - CoreGame / PlayerController

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "ContactFlight.h"
#include "ContactPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class UContactVoiceComponent;
struct FInputActionValue;

/**
 * Human player controller. Input actions and the mapping context are built in code so the project needs no input assets yet.
 * Key bindings come from UContactUserSettings (Settings > Controls > Key bindings); the defaults are:
 *
 *   WASD move (relative to the CHEST) | Mouse = head | Shift sprint | X walk/run | C crouch | V kneel | Z prone | F3 diagnostics
 */
UCLASS()
class CONTACT_API AContactPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AContactPlayerController();

	virtual void SetupInputComponent() override;
	virtual void ReceivedPlayer() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void PlayerTick(float DeltaTime) override;
	void RunBenchmark();

	/** Extra multiplier on top of the per-axis sensitivity in Project Settings > Input (0.07 deg/count by default). */
	UPROPERTY(EditAnywhere, Category = "Contact|Input") float LookSensitivity = 1.0f;

	/** Voice chat (proximity and radio): see ContactVoice.h. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UContactVoiceComponent> Voice;

	/** Server: enter the nearest vehicle within reach, leave one, or toggle a nearby door. */
	UFUNCTION(Server, Reliable) void ServerInteract();
	/** Server: open or close this door (from F when standing next to it). */
	UFUNCTION(Server, Reliable) void ServerToggleDoor(class AContactInteractiveDoor* Door);
	/** Training Range only: take the weapon or supplies being looked at in the armory. */
	UFUNCTION(Server, Reliable) void ServerUseArmory(int32 Item);
	/** Server: get into this vehicle (from the F menu's "Get in"). */
	UFUNCTION(Server, Reliable) void ServerEnterVehicle(class AContactVehicle* Vehicle);
	/** Server: with a casualty on your back or in tow, put them into the nearest vehicle's crew seat; otherwise take the first one aboard out. */
	UFUNCTION(Server, Reliable) void ServerLoadCasualty();
	/** Server: move to the next free seat of the vehicle you are in (a helicopter crew changes seats on the ground; passengers any time). */
	UFUNCTION(Server, Reliable) void ServerSwitchSeat();
	/** Which country the player chose (ContactFactions index). Read from the travel URL (?Faction=) on the server, or from the player's settings. */
	int32 FactionIndex = 0;

	/** True if this key (keyboard, mouse or gamepad) is mapped to some action. */
	bool BindsKey(const FKey& Key);

	// ---- role and squad (Deploy screen) ----
	/** The role this player will spawn as (a ContactRoles::EContactRole value). The server's copy is the truth; the owner sees it replicated. */
	UPROPERTY(Replicated) uint8 RoleChoice = 0;
	/** Asks for a role. Squad leader is refused unless the player holds the leader seat of a squad (checked on the server). Taken now if still at the spawn, else at the next spawn. */
	UFUNCTION(Server, Reliable) void ServerChooseRole(uint8 RoleId);
	/** Makes a new squad with this player as its leader. Refused if they are already in one. */
	UFUNCTION(Server, Reliable) void ServerCreateSquad();
	/** Joins squad number SquadIndex (the order of the squads in the world) in a free seat that is not the leader's. */
	UFUNCTION(Server, Reliable) void ServerJoinSquad(int32 SquadIndex);
	UFUNCTION(Server, Reliable) void ServerLeaveSquad();
	/** Place a tactical-map mark teammates on your side can see (M map click). */
	UFUNCTION(Server, Reliable) void ServerAddMapMark(FVector_NetQuantize Location);
	/** What the server did with the last request (shown on the Deploy screen). */
	UFUNCTION(Client, Reliable) void ClientDeployMessage(const FString& Text);
	FString LastDeployMessage;
	/** Server: cast or change this player's map vote during the pre-match ballot. */
	UFUNCTION(Server, Reliable) void ServerVoteMap(FName MapId);
	/** Local: which map this client last voted for (UI highlight). */
	FName LocalMapVote;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifeProps) const override;
	/** Server: hands the chosen role's kit to the pawn if it is alive and still near a spawn; returns true if it did. */
	bool TryApplyRoleNow();

private:
	void EnsureInputObjects();
	/** (Re)build the mapping context from the saved key bindings. */
	void ApplyKeyBindings();
	FKey BoundKey(const TCHAR* ActionId) const;
	uint32 AppliedKeyRevision = 0;
	void AddMappingContextIfLocal();

	void OnMove(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnSprintStarted();
	void OnSprintCompleted();
	void OnWalkToggle();
	void OnCrouch();
	void OnKneel();
	void OnProne();
	void OnClimb();
	void OnCarry();
	void OnCarryShoulder();
	void OnTreat();
	void OnLoadCasualty();
	void OnSwitchSeat();
	void OnBuildMode();
	void OnBuildNext();
	void OnBuildPrev();
	void OnClimbReleased();
	void OnDebugToggle();
	void OnFire();
	void OnFireReleased();
	void OnWeaponPrimary();
	void OnWeaponSidearm();
	void OnWeaponNext();
	void OnThrowGrenade();
	void OnCycleGrenade();
	UPROPERTY() TObjectPtr<UInputAction> WeaponPrimaryAction;
	UPROPERTY() TObjectPtr<UInputAction> WeaponSidearmAction;
	UPROPERTY() TObjectPtr<UInputAction> WeaponNextAction;
	UPROPERTY() TObjectPtr<UInputAction> ThrowGrenadeAction;
	UPROPERTY() TObjectPtr<UInputAction> CycleGrenadeAction;
	void OnReload();
	void OnInspect();
	void OnSightsUp();
	void OnSightsDown();
	void OnBipod();
	void OnTalkStarted();
	void OnTalkCompleted();
	void OnVoiceStarted();
	void OnVoiceCompleted();
	UPROPERTY() TObjectPtr<UInputAction> VoiceAction;
	void OnAimStarted();
	void OnAimCompleted();
	void OnInteract();
	void OnPause();
	void OnLoadout();
	UPROPERTY() TObjectPtr<UInputAction> LoadoutAction;
	void OnMap();
	UPROPERTY() TObjectPtr<UInputAction> MapAction;
	void OnRecordToggle();
	void StartRecordingFromCommandLine();
	void EnterVehicleFromCommandLine();
	UPROPERTY() TObjectPtr<UInputAction> PauseAction;
	UPROPERTY() TObjectPtr<UInputAction> RecordAction;
	FTimerHandle RecordStopTimer;
	UPROPERTY() TObjectPtr<UInputAction> InteractAction;
	UPROPERTY() TObjectPtr<UInputAction> FireAction;
	UPROPERTY() TObjectPtr<UInputAction> ReloadAction;
	UPROPERTY() TObjectPtr<UInputAction> InspectAction;
	UPROPERTY() TObjectPtr<UInputAction> SightsUpAction;
	UPROPERTY() TObjectPtr<UInputAction> SightsDownAction;
	UPROPERTY() TObjectPtr<UInputAction> BipodAction;
	UPROPERTY() TObjectPtr<UInputAction> AimAction;
	UPROPERTY() TObjectPtr<UInputAction> TalkAction;

	UPROPERTY() TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY() TObjectPtr<UInputAction> MoveAction;
	UPROPERTY() TObjectPtr<UInputAction> LookAction;
	UPROPERTY() TObjectPtr<UInputAction> SprintAction;
	UPROPERTY() TObjectPtr<UInputAction> WalkToggleAction;
	UPROPERTY() TObjectPtr<UInputAction> CrouchAction;
	UPROPERTY() TObjectPtr<UInputAction> KneelAction;
	UPROPERTY() TObjectPtr<UInputAction> ProneAction;
	UPROPERTY() TObjectPtr<UInputAction> ClimbAction;
	UPROPERTY() TObjectPtr<UInputAction> CarryAction;
	UPROPERTY() TObjectPtr<UInputAction> CarryShoulderAction;
	UPROPERTY() TObjectPtr<UInputAction> TreatAction;
	UPROPERTY() TObjectPtr<UInputAction> LoadCasualtyAction;
	UPROPERTY() TObjectPtr<UInputAction> SwitchSeatAction;
	UPROPERTY() TObjectPtr<UInputAction> BuildModeAction;
	UPROPERTY() TObjectPtr<UInputAction> BuildNextAction;
	UPROPERTY() TObjectPtr<UInputAction> BuildPrevAction;
	UPROPERTY() TObjectPtr<UInputAction> DebugAction;

	void SetupScriptedCaptureFromCommandLine();
	void BreachHouseFromCommandLine();
	void DriveScriptedMove();
	void TakeScriptedShot();

	FString ScriptedShotPath;
	uint64 ScriptedStartFrame = 0;
	double ScriptedStartTime = 0.0;
	float ScriptedMoveUntil = 0.f;
	FTimerHandle ScriptedShotTimer;
	FTimerHandle ScriptedMoveTimer;

	bool bMappingAdded = false;

	// ---- piloting a helicopter (collective, cyclic, pedals: see ContactFlight.h) ----
	void DriveHelicopter(class AContactVehicle* Heli, float DeltaTime);
	void OnHeliWheelUp() { ++HeliWheelNotches; }
	void OnHeliWheelDown() { --HeliWheelNotches; }
	ContactFlight::FPilotStick HeliStick;
	int32 HeliWheelNotches = 0;
	UPROPERTY() TObjectPtr<UInputAction> HeliWheelUpAction;
	UPROPERTY() TObjectPtr<UInputAction> HeliWheelDownAction;
	float HeliMouseDX = 0.f, HeliMouseDY = 0.f;   // look input this frame, kept for the mouse-as-cyclic mode
	bool bHeliEngineKeyWasDown = false;
	bool bHeliHudShown = false;
	bool bCarHudShown = false;
	bool bOpenedMatchDeploy = false;
	bool bOpenedMapVote = false;
	void PollMatchEntryUi();
	void ShowHeliHud(bool bShow);
	void ShowCarHud(bool bShow);
public:
	/** True while this controller is flying a helicopter with the mouse as the cyclic stick (the mouse then does not turn the view). */
	bool IsMouseFlyingCyclic() const;
};
