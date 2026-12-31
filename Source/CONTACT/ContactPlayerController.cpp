// CONTACT - CoreGame / PlayerController

#include "ContactPlayerController.h"
#include "ContactCharacter.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactAnimInstance.h"
#include "ContactVehicle.h"
#include "ContactInteractiveDoor.h"
#include "ContactTrainingRange.h"
#include "ContactLog.h"
#include "ContactRadio.h"
#include "ContactVoice.h"
#include "ContactMenu.h"
#include "ContactGameMode.h"
#include "ContactGameState.h"
#include "ContactFactions.h"
#include "ContactUserSettings.h"
#include "ContactVideo.h"
#include "ContactUIKit.h"
#include "ContactFlight.h"
#include "ContactFx.h"
#include "ContactFeedback.h"
#include "RHI.h"
#include "EngineUtils.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Misc/Paths.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputCoreTypes.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif
#include "Misc/CommandLine.h"
#include "ProceduralMeshComponent.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "ContactModelProp.h"
#include "ContactRoles.h"
#include "Components/PointLightComponent.h"
#include "ContactProcBuilding.h"
#include "ContactDestruction.h"
#include "ContactCarry.h"
#include "ContactTreat.h"
#include "ContactBuild.h"
#include "ContactSquad.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

AContactPlayerController::AContactPlayerController()
{
	bShowMouseCursor = false;
	Voice = CreateDefaultSubobject<UContactVoiceComponent>(TEXT("Voice"));
}

void AContactPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AContactPlayerController, RoleChoice, COND_OwnerOnly);
}

// -------------------------------------------------------------------------------------------------------------------- role and squad
bool AContactPlayerController::TryApplyRoleNow()
{
	AContactSoldier* Soldier = Cast<AContactSoldier>(GetPawn());
	UWorld* World = GetWorld();
	if (!HasAuthority() || !Soldier || !World || (Soldier->Medical && (Soldier->Medical->IsDeadAnywhere() || Soldier->Medical->IsUnconsciousAnywhere()))) { return false; }
	// Issue the kit immediately so changing class in the loadout screen always swaps weapons/gear.
	ContactRoles::Apply(Soldier, ContactRoles::Sanitise(RoleChoice));
	return true;
}

void AContactPlayerController::ServerChooseRole_Implementation(uint8 RoleId)
{
	const EContactRole Wanted = ContactRoles::Sanitise(RoleId);
	FString Why;
	if (!ContactRoles::CanChoose(Wanted, GetWorld(), PlayerState, &Why)) { ClientDeployMessage(Why); return; }
	RoleChoice = static_cast<uint8>(Wanted);
	const FContactRoleSpec& Spec = ContactRoles::Get(Wanted);
	ClientDeployMessage(TryApplyRoleNow()
		? FString::Printf(TEXT("%s: kit issued."), *Spec.Name)
		: FString::Printf(TEXT("%s: you will spawn with this kit."), *Spec.Name));
}

void AContactPlayerController::ServerCreateSquad_Implementation()
{
	UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(GetWorld());
	if (!Squads || !PlayerState) { return; }
	if (Squads->FindSquadOf(PlayerState)) { ClientDeployMessage(TEXT("You are already in a squad: leave it first.")); return; }
	const FString Name = FString::Printf(TEXT("Squad %d"), Squads->GetSquads().Num() + 1);
	AContactSquadInfo* Squad = Squads->CreateSquad(FName(*Name));
	if (!Squad || !Squads->Join(Squad, PlayerState, 0)) { ClientDeployMessage(TEXT("Could not make a squad.")); return; }
	ClientDeployMessage(FString::Printf(TEXT("%s made. You lead it: the Squad leader role is now yours to pick."), *Name));
}

void AContactPlayerController::ServerJoinSquad_Implementation(int32 SquadIndex)
{
	UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(GetWorld());
	if (!Squads || !PlayerState) { return; }
	if (Squads->FindSquadOf(PlayerState)) { ClientDeployMessage(TEXT("You are already in a squad.")); return; }
	if (!Squads->GetSquads().IsValidIndex(SquadIndex)) { ClientDeployMessage(TEXT("That squad is gone.")); return; }
	AContactSquadInfo* Squad = Squads->GetSquads()[SquadIndex];
	// The seat that fits the chosen role if it is free, else any free seat that is not the leader's.
	const EContactSquadRole Seat = ContactRoles::Get(ContactRoles::Sanitise(RoleChoice)).SquadSeat;
	int32 Pick = INDEX_NONE;
	for (int32 i = 1; i < Squad->Slots.Num() && Pick == INDEX_NONE; ++i) { if (!Squad->Slots[i].Player && Squad->Slots[i].Role == Seat) { Pick = i; } }
	for (int32 i = 1; i < Squad->Slots.Num() && Pick == INDEX_NONE; ++i) { if (!Squad->Slots[i].Player) { Pick = i; } }
	if (Pick == INDEX_NONE || !Squads->Join(Squad, PlayerState, Pick)) { ClientDeployMessage(TEXT("That squad is full.")); return; }
	ClientDeployMessage(FString::Printf(TEXT("Joined %s."), *Squad->SquadName.ToString()));
}

void AContactPlayerController::ServerLeaveSquad_Implementation()
{
	UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(GetWorld());
	AContactSquadInfo* Squad = Squads && PlayerState ? Squads->FindSquadOf(PlayerState) : nullptr;
	if (!Squad) { return; }
	Squads->Leave(Squad, PlayerState);
	FString Extra;
	const EContactRole Was = ContactRoles::Sanitise(RoleChoice);
	if (ContactRoles::Get(Was).bNeedsSquad) { RoleChoice = static_cast<uint8>(ContactRoles::FallbackFor(Was)); TryApplyRoleNow(); Extra = TEXT(" You are a rifleman again."); }
	ClientDeployMessage(TEXT("You left the squad.") + Extra);
}

void AContactPlayerController::ClientDeployMessage_Implementation(const FString& Text) { LastDeployMessage = Text; }

void AContactPlayerController::ServerVoteMap_Implementation(FName MapId)
{
	if (AContactGameState* GS = GetWorld() ? GetWorld()->GetGameState<AContactGameState>() : nullptr)
	{
		const int32 Key = PlayerState ? PlayerState->GetPlayerId() : GetUniqueID();
		if (GS->CastMapVote(Key, MapId))
		{
			if (AContactGameMode* GM = GetWorld()->GetAuthGameMode<AContactGameMode>())
			{
				GM->AccelerateMapVoteForMajority();
			}
		}
	}
}

void AContactPlayerController::PollMatchEntryUi()
{
	if (!IsLocalController()) { return; }
	const AContactGameState* GS = GetWorld() ? GetWorld()->GetGameState<AContactGameState>() : nullptr;
	if (!GS) { return; }
	if (GS->bMapVoteActive)
	{
		if (!bOpenedMapVote && !ContactUI::IsMapVoteOpen())
		{
			bOpenedMapVote = true;
			ContactUI::ShowMapVote(this);
		}
		return;
	}
	if (ContactUI::IsMapVoteOpen()) { ContactUI::CloseMapVote(this); }
	if (GS->bDeployReady && !bOpenedMatchDeploy && !ContactUI::IsDeployOpen())
	{
		bOpenedMatchDeploy = true;
		ContactUI::ToggleDeploy(this);
	}
}

bool AContactPlayerController::BindsKey(const FKey& Key)
{
	EnsureInputObjects();
	if (!Mapping) { return false; }
	for (const FEnhancedActionKeyMapping& M : Mapping->GetMappings()) { if (M.Key == Key) { return true; } }
	return false;
}

void AContactPlayerController::EnsureInputObjects()
{
	if (Mapping)
	{
		return;
	}

	Mapping = NewObject<UInputMappingContext>(this, TEXT("IMC_Contact"));

	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type) -> UInputAction*
	{
		UInputAction* A = NewObject<UInputAction>(this, Name);
		A->ValueType = Type;
		return A;
	};
	MoveAction = MakeAction(TEXT("IA_Move"), EInputActionValueType::Axis2D);
	LookAction = MakeAction(TEXT("IA_Look"), EInputActionValueType::Axis2D);
	SprintAction = MakeAction(TEXT("IA_Sprint"), EInputActionValueType::Boolean);
	WalkToggleAction = MakeAction(TEXT("IA_WalkToggle"), EInputActionValueType::Boolean);
	CrouchAction = MakeAction(TEXT("IA_Crouch"), EInputActionValueType::Boolean);
	KneelAction = MakeAction(TEXT("IA_Kneel"), EInputActionValueType::Boolean);
	ProneAction = MakeAction(TEXT("IA_Prone"), EInputActionValueType::Boolean);
	ClimbAction = MakeAction(TEXT("IA_Climb"), EInputActionValueType::Boolean);
	CarryAction = MakeAction(TEXT("IA_Carry"), EInputActionValueType::Boolean);
	CarryShoulderAction = MakeAction(TEXT("IA_CarryShoulder"), EInputActionValueType::Boolean);
	TreatAction = MakeAction(TEXT("IA_Treat"), EInputActionValueType::Boolean);
	LoadCasualtyAction = MakeAction(TEXT("IA_LoadCasualty"), EInputActionValueType::Boolean);
	SwitchSeatAction = MakeAction(TEXT("IA_SwitchSeat"), EInputActionValueType::Boolean);
	BuildModeAction = MakeAction(TEXT("IA_BuildMode"), EInputActionValueType::Boolean);
	BuildNextAction = MakeAction(TEXT("IA_BuildNext"), EInputActionValueType::Boolean);
	BuildPrevAction = MakeAction(TEXT("IA_BuildPrev"), EInputActionValueType::Boolean);
	DebugAction = MakeAction(TEXT("IA_Debug"), EInputActionValueType::Boolean);
	FireAction = MakeAction(TEXT("IA_Fire"), EInputActionValueType::Boolean);
	ReloadAction = MakeAction(TEXT("IA_Reload"), EInputActionValueType::Boolean);
	WeaponPrimaryAction = MakeAction(TEXT("IA_WeaponPrimary"), EInputActionValueType::Boolean);
	WeaponSidearmAction = MakeAction(TEXT("IA_WeaponSidearm"), EInputActionValueType::Boolean);
	WeaponNextAction = MakeAction(TEXT("IA_WeaponNext"), EInputActionValueType::Boolean);
	ThrowGrenadeAction = MakeAction(TEXT("IA_ThrowGrenade"), EInputActionValueType::Boolean);
	CycleGrenadeAction = MakeAction(TEXT("IA_CycleGrenade"), EInputActionValueType::Boolean);
	InspectAction = MakeAction(TEXT("IA_Inspect"), EInputActionValueType::Boolean);
	SightsUpAction = MakeAction(TEXT("IA_SightsUp"), EInputActionValueType::Boolean);
	SightsDownAction = MakeAction(TEXT("IA_SightsDown"), EInputActionValueType::Boolean);
	BipodAction = MakeAction(TEXT("IA_Bipod"), EInputActionValueType::Boolean);
	AimAction = MakeAction(TEXT("IA_Aim"), EInputActionValueType::Boolean);
	TalkAction = MakeAction(TEXT("IA_Talk"), EInputActionValueType::Boolean);
	VoiceAction = MakeAction(TEXT("IA_Voice"), EInputActionValueType::Boolean);
	InteractAction = MakeAction(TEXT("IA_Interact"), EInputActionValueType::Boolean);
	PauseAction = MakeAction(TEXT("IA_Pause"), EInputActionValueType::Boolean);
	LoadoutAction = MakeAction(TEXT("IA_Loadout"), EInputActionValueType::Boolean);
	MapAction = MakeAction(TEXT("IA_Map"), EInputActionValueType::Boolean);
	RecordAction = MakeAction(TEXT("IA_Record"), EInputActionValueType::Boolean);
	HeliWheelUpAction = MakeAction(TEXT("IA_HeliWheelUp"), EInputActionValueType::Boolean);
	HeliWheelDownAction = MakeAction(TEXT("IA_HeliWheelDown"), EInputActionValueType::Boolean);
	ApplyKeyBindings();
}

FKey AContactPlayerController::BoundKey(const TCHAR* ActionId) const
{
	const UContactUserSettings* S = UContactUserSettings::Get();
	return S ? S->GetKey(FName(ActionId)) : ContactKeybinds::DefaultKey(FName(ActionId));
}

// Fill the mapping context from the player's saved key bindings (defaults for anything not rebound).
void AContactPlayerController::ApplyKeyBindings()
{
	if (!Mapping)
	{
		return;
	}
	Mapping->UnmapAll();

	auto MapAxis = [this](const FKey& Key, bool bSwizzle, bool bNegate)
	{
		FEnhancedActionKeyMapping& M = Mapping->MapKey(MoveAction, Key);
		if (bSwizzle)
		{
			UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(Mapping);
			Swizzle->Order = EInputAxisSwizzle::YXZ;
			M.Modifiers.Add(Swizzle);
		}
		if (bNegate)
		{
			M.Modifiers.Add(NewObject<UInputModifierNegate>(Mapping));
		}
	};
	// Move value: X = right, Y = forward.
	MapAxis(BoundKey(TEXT("Forward")), true, false);
	MapAxis(BoundKey(TEXT("Backward")), true, true);
	MapAxis(BoundKey(TEXT("Right")), false, false);
	MapAxis(BoundKey(TEXT("Left")), false, true);

	{
		FEnhancedActionKeyMapping& M = Mapping->MapKey(LookAction, EKeys::Mouse2D);
		UInputModifierNegate* NegateY = NewObject<UInputModifierNegate>(Mapping);
		NegateY->bX = false;
		NegateY->bY = true;
		NegateY->bZ = false;
		M.Modifiers.Add(NegateY);
	}

	Mapping->MapKey(SprintAction, BoundKey(TEXT("Sprint")));
	Mapping->MapKey(WalkToggleAction, BoundKey(TEXT("WalkToggle")));
	Mapping->MapKey(CrouchAction, BoundKey(TEXT("Crouch")));
	Mapping->MapKey(KneelAction, BoundKey(TEXT("Kneel")));
	Mapping->MapKey(ProneAction, BoundKey(TEXT("Prone")));
	Mapping->MapKey(ClimbAction, BoundKey(TEXT("Climb")));
	Mapping->MapKey(CarryAction, BoundKey(TEXT("CarryToggle")));
	Mapping->MapKey(CarryShoulderAction, BoundKey(TEXT("CarryShoulder")));
	Mapping->MapKey(TreatAction, BoundKey(TEXT("Treat")));
	Mapping->MapKey(LoadCasualtyAction, BoundKey(TEXT("LoadCasualty")));
	Mapping->MapKey(SwitchSeatAction, BoundKey(TEXT("SwitchSeat")));
	Mapping->MapKey(BuildModeAction, BoundKey(TEXT("BuildMode")));
	Mapping->MapKey(BuildNextAction, BoundKey(TEXT("BuildNext")));
	Mapping->MapKey(BuildPrevAction, BoundKey(TEXT("BuildPrev")));
	Mapping->MapKey(DebugAction, BoundKey(TEXT("Debug")));
	Mapping->MapKey(FireAction, BoundKey(TEXT("Fire")));
	Mapping->MapKey(ReloadAction, BoundKey(TEXT("Reload")));
	Mapping->MapKey(WeaponPrimaryAction, BoundKey(TEXT("WeaponPrimary")));
	Mapping->MapKey(WeaponSidearmAction, BoundKey(TEXT("WeaponSidearm")));
	Mapping->MapKey(WeaponNextAction, BoundKey(TEXT("WeaponNext")));
	Mapping->MapKey(ThrowGrenadeAction, BoundKey(TEXT("ThrowGrenade")));
	Mapping->MapKey(CycleGrenadeAction, BoundKey(TEXT("CycleGrenade")));
	Mapping->MapKey(InspectAction, BoundKey(TEXT("Inspect")));
	Mapping->MapKey(SightsUpAction, BoundKey(TEXT("SightsUp")));
	Mapping->MapKey(SightsDownAction, BoundKey(TEXT("SightsDown")));
	Mapping->MapKey(BipodAction, BoundKey(TEXT("Bipod")));
	Mapping->MapKey(AimAction, BoundKey(TEXT("Aim")));
	Mapping->MapKey(TalkAction, BoundKey(TEXT("Talk")));
	Mapping->MapKey(VoiceAction, BoundKey(TEXT("Voice")));
	Mapping->MapKey(InteractAction, BoundKey(TEXT("Interact")));
	Mapping->MapKey(PauseAction, EKeys::Escape);   // fixed
	Mapping->MapKey(LoadoutAction, BoundKey(TEXT("Loadout")));
	Mapping->MapKey(MapAction, BoundKey(TEXT("Map")));
	Mapping->MapKey(RecordAction, BoundKey(TEXT("Record")));
	Mapping->MapKey(HeliWheelUpAction, EKeys::MouseScrollUp);       // the wheel moves a helicopter's collective (fixed; on foot the wheel still changes weapon)
	Mapping->MapKey(HeliWheelDownAction, EKeys::MouseScrollDown);

	// A gamepad plays the same game. These are fixed (the keybinds page rebinds the keyboard and mouse only).
	{
		FEnhancedActionKeyMapping& Move = Mapping->MapKey(MoveAction, EKeys::Gamepad_Left2D);   // X = right, Y = forward already
		UInputModifierDeadZone* MoveDead = NewObject<UInputModifierDeadZone>(Mapping);
		MoveDead->LowerThreshold = 0.2f;
		Move.Modifiers.Add(MoveDead);

		FEnhancedActionKeyMapping& Look = Mapping->MapKey(LookAction, EKeys::Gamepad_Right2D);
		UInputModifierDeadZone* LookDead = NewObject<UInputModifierDeadZone>(Mapping);
		LookDead->LowerThreshold = 0.15f;
		Look.Modifiers.Add(LookDead);
		UInputModifierScalar* LookScale = NewObject<UInputModifierScalar>(Mapping);
		LookScale->Scalar = FVector(1000.0, 1000.0, 1.0);   // a mouse reports counts per frame; a stick is a rate, so scale it to counts per second ...
		Look.Modifiers.Add(LookScale);
		Look.Modifiers.Add(NewObject<UInputModifierScaleByDeltaTime>(Mapping));   // ... and by the frame time
		UInputModifierNegate* LookNegateY = NewObject<UInputModifierNegate>(Mapping);
		LookNegateY->bX = false; LookNegateY->bY = true; LookNegateY->bZ = false;
		Look.Modifiers.Add(LookNegateY);
		// the mouse mapping above negates Y (screen-down is positive); the stick's up is positive, so it is negated the same way
	}
	Mapping->MapKey(FireAction, EKeys::Gamepad_RightTrigger);
	Mapping->MapKey(AimAction, EKeys::Gamepad_LeftTrigger);
	Mapping->MapKey(ReloadAction, EKeys::Gamepad_FaceButton_Left);
	Mapping->MapKey(WeaponNextAction, EKeys::Gamepad_DPad_Up);
	Mapping->MapKey(InspectAction, EKeys::Gamepad_FaceButton_Top);
	Mapping->MapKey(InteractAction, EKeys::Gamepad_FaceButton_Bottom);
	Mapping->MapKey(CrouchAction, EKeys::Gamepad_FaceButton_Right);
	Mapping->MapKey(ProneAction, EKeys::Gamepad_DPad_Down);
	Mapping->MapKey(ClimbAction, EKeys::Gamepad_RightThumbstick);	Mapping->MapKey(KneelAction, EKeys::Gamepad_DPad_Left);
	Mapping->MapKey(WalkToggleAction, EKeys::Gamepad_DPad_Right);
	Mapping->MapKey(SprintAction, EKeys::Gamepad_LeftThumbstick);
	Mapping->MapKey(TalkAction, EKeys::Gamepad_LeftShoulder);
	Mapping->MapKey(VoiceAction, EKeys::Gamepad_RightShoulder);
	Mapping->MapKey(PauseAction, EKeys::Gamepad_Special_Right);
	Mapping->MapKey(RecordAction, EKeys::Gamepad_Special_Left);

	if (const UContactUserSettings* S = UContactUserSettings::Get()) { AppliedKeyRevision = S->KeyRevision; }
	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->RequestRebuildControlMappings();
		}
	}
}

void AContactPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	EnsureInputObjects();

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent))
	{
		EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AContactPlayerController::OnMove);
		EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &AContactPlayerController::OnLook);
		EIC->BindAction(SprintAction, ETriggerEvent::Started, this, &AContactPlayerController::OnSprintStarted);
		EIC->BindAction(SprintAction, ETriggerEvent::Completed, this, &AContactPlayerController::OnSprintCompleted);
		EIC->BindAction(SprintAction, ETriggerEvent::Canceled, this, &AContactPlayerController::OnSprintCompleted);
		EIC->BindAction(WalkToggleAction, ETriggerEvent::Started, this, &AContactPlayerController::OnWalkToggle);
		EIC->BindAction(CrouchAction, ETriggerEvent::Started, this, &AContactPlayerController::OnCrouch);
		EIC->BindAction(KneelAction, ETriggerEvent::Started, this, &AContactPlayerController::OnKneel);
		EIC->BindAction(ProneAction, ETriggerEvent::Started, this, &AContactPlayerController::OnProne);
		EIC->BindAction(CarryAction, ETriggerEvent::Started, this, &AContactPlayerController::OnCarry);
		EIC->BindAction(CarryShoulderAction, ETriggerEvent::Started, this, &AContactPlayerController::OnCarryShoulder);
		EIC->BindAction(TreatAction, ETriggerEvent::Started, this, &AContactPlayerController::OnTreat);
		EIC->BindAction(LoadCasualtyAction, ETriggerEvent::Started, this, &AContactPlayerController::OnLoadCasualty);
		EIC->BindAction(SwitchSeatAction, ETriggerEvent::Started, this, &AContactPlayerController::OnSwitchSeat);
		EIC->BindAction(BuildModeAction, ETriggerEvent::Started, this, &AContactPlayerController::OnBuildMode);
		EIC->BindAction(BuildNextAction, ETriggerEvent::Started, this, &AContactPlayerController::OnBuildNext);
		EIC->BindAction(BuildPrevAction, ETriggerEvent::Started, this, &AContactPlayerController::OnBuildPrev);
		EIC->BindAction(ClimbAction, ETriggerEvent::Started, this, &AContactPlayerController::OnClimb);
		EIC->BindAction(ClimbAction, ETriggerEvent::Completed, this, &AContactPlayerController::OnClimbReleased);
		EIC->BindAction(ClimbAction, ETriggerEvent::Canceled, this, &AContactPlayerController::OnClimbReleased);
		EIC->BindAction(DebugAction, ETriggerEvent::Started, this, &AContactPlayerController::OnDebugToggle);
		EIC->BindAction(FireAction, ETriggerEvent::Triggered, this, &AContactPlayerController::OnFire);
		EIC->BindAction(FireAction, ETriggerEvent::Completed, this, &AContactPlayerController::OnFireReleased);
		EIC->BindAction(FireAction, ETriggerEvent::Canceled, this, &AContactPlayerController::OnFireReleased);
		EIC->BindAction(WeaponPrimaryAction, ETriggerEvent::Started, this, &AContactPlayerController::OnWeaponPrimary);
		EIC->BindAction(WeaponSidearmAction, ETriggerEvent::Started, this, &AContactPlayerController::OnWeaponSidearm);
		EIC->BindAction(WeaponNextAction, ETriggerEvent::Started, this, &AContactPlayerController::OnWeaponNext);
		EIC->BindAction(ThrowGrenadeAction, ETriggerEvent::Started, this, &AContactPlayerController::OnThrowGrenade);
		EIC->BindAction(CycleGrenadeAction, ETriggerEvent::Started, this, &AContactPlayerController::OnCycleGrenade);
		EIC->BindAction(ReloadAction, ETriggerEvent::Started, this, &AContactPlayerController::OnReload);
		EIC->BindAction(InspectAction, ETriggerEvent::Started, this, &AContactPlayerController::OnInspect);
		EIC->BindAction(SightsUpAction, ETriggerEvent::Started, this, &AContactPlayerController::OnSightsUp);
		EIC->BindAction(SightsDownAction, ETriggerEvent::Started, this, &AContactPlayerController::OnSightsDown);
		EIC->BindAction(BipodAction, ETriggerEvent::Started, this, &AContactPlayerController::OnBipod);
		EIC->BindAction(TalkAction, ETriggerEvent::Started, this, &AContactPlayerController::OnTalkStarted);
		EIC->BindAction(TalkAction, ETriggerEvent::Completed, this, &AContactPlayerController::OnTalkCompleted);
		EIC->BindAction(VoiceAction, ETriggerEvent::Started, this, &AContactPlayerController::OnVoiceStarted);
		EIC->BindAction(VoiceAction, ETriggerEvent::Completed, this, &AContactPlayerController::OnVoiceCompleted);
		EIC->BindAction(VoiceAction, ETriggerEvent::Canceled, this, &AContactPlayerController::OnVoiceCompleted);
		EIC->BindAction(AimAction, ETriggerEvent::Started, this, &AContactPlayerController::OnAimStarted);
		EIC->BindAction(AimAction, ETriggerEvent::Completed, this, &AContactPlayerController::OnAimCompleted);
		EIC->BindAction(AimAction, ETriggerEvent::Canceled, this, &AContactPlayerController::OnAimCompleted);
		EIC->BindAction(InteractAction, ETriggerEvent::Started, this, &AContactPlayerController::OnInteract);
		EIC->BindAction(PauseAction, ETriggerEvent::Started, this, &AContactPlayerController::OnPause);
		EIC->BindAction(LoadoutAction, ETriggerEvent::Started, this, &AContactPlayerController::OnLoadout);
		EIC->BindAction(MapAction, ETriggerEvent::Started, this, &AContactPlayerController::OnMap);
		EIC->BindAction(RecordAction, ETriggerEvent::Started, this, &AContactPlayerController::OnRecordToggle);
		EIC->BindAction(HeliWheelUpAction, ETriggerEvent::Started, this, &AContactPlayerController::OnHeliWheelUp);
		EIC->BindAction(HeliWheelDownAction, ETriggerEvent::Started, this, &AContactPlayerController::OnHeliWheelDown);
	}
}

void AContactPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	AddMappingContextIfLocal();
}

void AContactPlayerController::BeginPlay()
{
	Super::BeginPlay();
	AddMappingContextIfLocal();
	SetupScriptedCaptureFromCommandLine();
	StartRecordingFromCommandLine();
	EnterVehicleFromCommandLine();
	BreachHouseFromCommandLine();
	// Development: -ContactVoiceTone=<Hz> [-ContactVoiceDelay=<s>] [-ContactVoiceRadio] sends a tone in place of the microphone.
	float ToneHz = 0.f;
	if (IsLocalController() && Voice && FParse::Value(FCommandLine::Get(), TEXT("-ContactVoiceTone="), ToneHz) && ToneHz > 20.f)
	{
		float Delay = 12.f; FParse::Value(FCommandLine::Get(), TEXT("-ContactVoiceDelay="), Delay);
		const ContactVoice::EChannel Ch = FParse::Param(FCommandLine::Get(), TEXT("ContactVoiceRadio")) ? ContactVoice::EChannel::Radio : ContactVoice::EChannel::Proximity;
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, ToneHz, Ch]()
		{
			if (Ch == ContactVoice::EChannel::Radio)
			{
				if (APawn* P = GetPawn()) { if (UContactRadioComponent* R = P->FindComponentByClass<UContactRadioComponent>()) { R->SetPushToTalk(true); } }
			}
			Voice->StartTestTone(Ch, ToneHz, 8.f);
		}), Delay, false);
	}
	if (IsLocalController() && FParse::Param(FCommandLine::Get(), TEXT("ContactOpenPause")))
	{
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { ContactUI::TogglePause(this); }), 2.f, false);
	}
	if (IsLocalController())
	{
		// The main menu leaves the viewport in UI-only mode with a cursor; without this reset a level opened from
		// the menu would not take mouse/keyboard focus ("can't click back onto the game").
		bShowMouseCursor = false;
		SetIgnoreLookInput(false);
		SetIgnoreMoveInput(false);
		FInputModeGameOnly GameOnly;
		SetInputMode(GameOnly);
		ContactUI::ShowHud(this);
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactAim")))   // development capture: hold the sights up
		{
			FTimerHandle H;
			GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { OnAimStarted(); }), 1.f, false);
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactInspect")))   // development capture: check the magazine
		{
			FTimerHandle H;
			GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { OnInspect(); }), 1.f, false);
		}
		if (UContactUserSettings* S = UContactUserSettings::Get()) { S->ApplyAudio(); if (S->bShowFps) { ConsoleCommand(TEXT("stat fps")); } }
	}
}

// Development capture harness (headless-friendly, no human needed):
//   -ContactShot=<file.png>  -ContactShotDelay=<seconds>  [-ContactShotMove=<seconds of forward running before the shot>] [-ContactShotStance=1..3] [-ContactShotQuit]
void AContactPlayerController::SetupScriptedCaptureFromCommandLine()
{
	FString ShotPath;
	if (!IsLocalController() || !FParse::Value(FCommandLine::Get(), TEXT("-ContactShot="), ShotPath))
	{
		return;
	}
	int32 Chase = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactChase="), Chase) && Chase > 0)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.chase")))
		{
			CVar->Set(Chase);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactAim")))
	{
		// Keep the sights up for the capture. A single pulse can fire before the pawn is possessed.
		FTimerHandle AimHold;
		GetWorldTimerManager().SetTimer(AimHold, FTimerDelegate::CreateWeakLambda(this, [this]() { OnAimStarted(); }), 0.25f, true);
	}
	FString WeaponName;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeapon="), WeaponName))
	{
		// Take a carried weapon out (carbine | marksman | pistol | shotgun) once the soldier has its kit.
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, WeaponName]()
		{
			EContactWeapon K = EContactWeapon::Carbine;
			if (WeaponName == TEXT("marksman")) { K = EContactWeapon::Marksman; } else if (WeaponName == TEXT("pistol")) { K = EContactWeapon::Pistol; } else if (WeaponName == TEXT("shotgun")) { K = EContactWeapon::Shotgun; }
			else if (WeaponName == TEXT("rpg")) { K = EContactWeapon::Rpg; }
			else if (WeaponName == TEXT("launcher")) { K = EContactWeapon::GrenadeLauncher; }
			else if (WeaponName.IsNumeric()) { K = ContactWeapons::Sanitise(FCString::Atoi(*WeaponName)); }
			if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn()))
			{
				const bool bOk = S->Weapon && S->Weapon->SelectWeapon(K, GetWorld()->GetTimeSeconds());
				UE_LOG(LogTemp, Display, TEXT("CONTACT: -ContactWeapon=%s -> %s (carried: %d)"), *WeaponName, bOk ? TEXT("in hand") : TEXT("refused"), S->Weapon && S->Weapon->Carries(K) ? 1 : 0);
			}
		}), 1.0f, false);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactBipod")))
	{
		// Development: put the bipod down once the soldier has settled (use with -ContactShotStance=2 or 3).
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn()))
			{
				FString Why;
				const bool bCan = S->CanRestBipod(&Why);
				S->ToggleBipod();
				UE_LOG(LogTemp, Display, TEXT("CONTACT: -ContactBipod -> %s %s"), bCan ? TEXT("down") : TEXT("refused:"), *Why);
			}
		}), 7.0f, false);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactOpenLoadout")))
	{
		// Development: open the role and squad screen two seconds in, for a screenshot.
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { UE_LOG(LogTemp, Display, TEXT("CONTACT: -ContactOpenLoadout (already open: %d, local: %d)"), ContactUI::IsDeployOpen() ? 1 : 0, IsLocalController() ? 1 : 0); if (!ContactUI::IsDeployOpen()) { ContactUI::ToggleDeploy(this); } }), 2.0f, false);
	}
	FString Demo;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactClimbDemo="), Demo, false))
	{
		// height,depth (cm): a block appears in front of the soldier, who climbs or vaults it at 3 s (development screenshots).
		TArray<FString> Parts; Demo.ParseIntoArray(Parts, TEXT(","));
		const float Hgt = Parts.Num() > 0 ? FCString::Atof(*Parts[0]) : 100.f;
		const float Dep = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 20.f;
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Hgt, Dep]()
		{
			AContactCharacter* C = Cast<AContactCharacter>(GetPawn());
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!C || !Cube || !GetWorld()) { return; }
			const FVector Fwd = FRotator(0.f, C->GetActorRotation().Yaw, 0.f).Vector();
			const float FeetZ = static_cast<float>(C->GetActorLocation().Z - C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			const FVector Centre = C->GetActorLocation() + Fwd * (90.f + Dep * 0.5f);
			AStaticMeshActor* Block = GetWorld()->SpawnActor<AStaticMeshActor>(FVector(Centre.X, Centre.Y, FeetZ + Hgt * 0.5f), FRotator(0.f, C->GetActorRotation().Yaw, 0.f));
			if (Block)
			{
				Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				Block->GetStaticMeshComponent()->SetStaticMesh(Cube);
				Block->SetActorScale3D(FVector(Dep / 100.f, 6.f, Hgt / 100.f));
			}
			UE_LOG(LogTemp, Display, TEXT("CONTACT: climb demo block %.0f x %.0f cm placed"), Hgt, Dep);
		}), 1.0f, false);
		float JumpAt = 3.0f;
		FParse::Value(FCommandLine::Get(), TEXT("-ContactClimbAt="), JumpAt);
		FTimerHandle J;
		GetWorldTimerManager().SetTimer(J, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->Jump(); }
		}), 0.05f, false, FMath::Max(1.5f, JumpAt));
	}
	FString At;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotAt="), At, false))
	{
		// x,y,z,yaw: stand somewhere specific (development screenshots).
		TArray<FString> Parts; At.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() >= 4)
		{
			const FVector Where(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
			const float Yaw = FCString::Atof(*Parts[3]);
			FTimerHandle H;
			GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Where, Yaw]()
			{
				if (APawn* P = GetPawn()) { P->SetActorLocationAndRotation(Where, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics); SetControlRotation(FRotator(0.f, Yaw, 0.f)); }
			}), 1.5f, false);
		}
	}
	FString Then;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotThen="), Then, false))
	{
		// x,y,z,yaw,seconds: move to a second spot later on (how the camera reacts to a sudden change of light).
		TArray<FString> Parts; Then.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() >= 5)
		{
			const FVector Where(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
			const float Yaw = FCString::Atof(*Parts[3]);
			FTimerHandle H;
			GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Where, Yaw]()
			{
				if (APawn* P = GetPawn()) { P->SetActorLocationAndRotation(Where, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics); SetControlRotation(FRotator(0.f, Yaw, 0.f)); }
			}), FMath::Max(2.f, FCString::Atof(*Parts[4])), false);
		}
	}
	float TurnRate = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotTurn="), TurnRate) && TurnRate != 0.f)
	{
		// Keep turning at this many degrees a second (rolling shutter and motion blur captures).
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, TurnRate, Last = GetWorld()->GetTimeSeconds()]() mutable
		{
			const double Now = GetWorld()->GetTimeSeconds();
			FRotator R = GetControlRotation(); R.Yaw += TurnRate * (Now - Last); SetControlRotation(R);
			Last = Now;
		}), 0.001f, FTimerManagerTimerParameters{ .bLoop = true, .bMaxOncePerFrame = true, .FirstDelay = 2.f });
	}
	float HitAt = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotHit="), HitAt) && HitAt > 0.f)
	{
		// A survivable round from the front after this many seconds: how the player staggers (use with -ContactChase).
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			UContactMedicalComponent* Med = GetPawn() ? GetPawn()->FindComponentByClass<UContactMedicalComponent>() : nullptr;
			if (Med) { Med->ApplyProjectileHit(GetPawn()->GetActorLocation() + FVector(0.0, 0.0, 25.0), -GetPawn()->GetActorForwardVector(), 900.f); }
		}), HitAt, false);
	}
	float LookPitch = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotPitch="), LookPitch))
	{
		// Look up/down by this many degrees (negative = down) once the level has settled.
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, LookPitch]()
		{
			FRotator R = GetControlRotation(); R.Pitch = LookPitch; SetControlRotation(R);
		}), 1.5f, false);
	}
	float DummyDistance = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotDummy="), DummyDistance) && DummyDistance > 50.f)
	{
		// Development prop for camera tests: an unpossessed, motionless mannequin facing the player. It has no controller and no behaviour.
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, DummyDistance]()
		{
			APawn* P = GetPawn();
			if (!P) { return; }
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector Loc = P->GetActorLocation() + P->GetActorForwardVector() * DummyDistance;
			GetWorld()->SpawnActor<AContactCharacter>(Loc, FRotator(0.f, P->GetActorRotation().Yaw + 180.f, 0.f), Params);
		}), 1.8f, false);   // after -ContactShotAt has moved the player. Its torso aims along world yaw 0, so look along yaw 180 to see its face
	}
	FString ModelList;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactModels="), ModelList, false))
	{
		// Development gallery: lay imported models in a row in front of the player, three-quarter view.
		float Dist = 1800.f, YawOffset = 140.f;
		FParse::Value(FCommandLine::Get(), TEXT("-ContactModelsDist="), Dist);
		FParse::Value(FCommandLine::Get(), TEXT("-ContactModelsYaw="), YawOffset);
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, ModelList, Dist, YawOffset]()
		{
			APawn* P = GetPawn();
			if (!P) { return; }
			TArray<FString> Slugs; ModelList.ParseIntoArray(Slugs, TEXT(","));
			float Total = 0.f;
			TArray<float> Widths;
			for (const FString& S : Slugs)
			{
				const FBox B = ContactAssets::GetDef(S).Bounds();
				const float W = B.IsValid ? FMath::Max(B.GetSize().X, B.GetSize().Y) * 1.1f + 40.f : 200.f;
				Widths.Add(W); Total += W;
			}
			const FVector Fwd = FRotator(0.f, P->GetActorRotation().Yaw, 0.f).Vector();
			const FVector Right = FRotationMatrix(FRotator(0.f, P->GetActorRotation().Yaw, 0.f)).GetUnitAxis(EAxis::Y);
			const FVector GroundBase = P->GetActorLocation() - FVector(0, 0, 90.f) + Fwd * Dist;
			float Cursor = -Total * 0.5f;
			for (int32 i = 0; i < Slugs.Num(); ++i)
			{
				const FVector Where = GroundBase + Right * (Cursor + Widths[i] * 0.5f);
				Cursor += Widths[i];
				AContactModelProp* Prop = AContactModelProp::Create(GetWorld(), Slugs[i], FTransform(FRotator(0.f, P->GetActorRotation().Yaw + YawOffset, 0.f), Where), false);
				if (Prop) { UE_LOG(LogTemp, Display, TEXT("CONTACT: model %s meshes=%d missing=%d triangles=%d"), *Slugs[i], Prop->GetInstance().Meshes.Num(), Prop->GetInstance().MissingMeshes, Prop->GetTriangleCount()); }
			}
		}), 2.0f, false);
	}
	float Delay = 8.f;
	FParse::Value(FCommandLine::Get(), TEXT("-ContactShotDelay="), Delay);
	ScriptedShotPath = ShotPath;
	FString Tour;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeaponTour="), Tour, false))
	{
		// Development: every weapon in one launch. -ContactWeaponTour=all (or 0,2,14) with -ContactTourViews=9,9a,12 (a chase view; "a" is aimed).
		// Images are written beside the -ContactShot file as w<id>_<view>.png.
		struct FStop { int32 Kind; int32 View; bool bAim; };
		TSharedRef<TArray<FStop>> Stops = MakeShared<TArray<FStop>>();
		FString Views = TEXT("9,9a"); FParse::Value(FCommandLine::Get(), TEXT("-ContactTourViews="), Views, false);
		TArray<FString> Ks, Vs; Tour.ParseIntoArray(Ks, TEXT(",")); Views.ParseIntoArray(Vs, TEXT(","));
		if (Tour == TEXT("all")) { Ks.Reset(); for (int32 K = 0; K < static_cast<int32>(EContactWeapon::Count); ++K) { Ks.Add(FString::FromInt(K)); } }
		for (const FString& K : Ks) { for (const FString& V : Vs) { Stops->Add({ FCString::Atoi(*K), FCString::Atoi(*V), V.EndsWith(TEXT("a")) }); } }
		TSharedRef<int32> Step = MakeShared<int32>(0);
		const FString Folder = FPaths::GetPath(ShotPath);
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Stops, Step, Folder]()
		{
			// Each stop takes three beats: set it up, let it settle, take it.
			const int32 At = *Step / 3, Beat = *Step % 3;
#if WITH_EDITOR
			// An uncooked launch builds textures and shaders as they are first seen, and draws plain stand-ins until then.
			if (Beat == 2 && FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) { return; }
#endif
			++*Step;
			AContactSoldier* S = Cast<AContactSoldier>(GetPawn());
			if (!Stops->IsValidIndex(At) || !S || !S->Weapon) { FPlatformMisc::RequestExit(false); return; }
			if (At == 0 && Beat == 0)
			{
				// Open ground, so nothing stands between the soldier and the camera.
				const FVector Here = S->GetActorLocation();
				bool bMoved = false;
				for (int32 Ring = 0; Ring < 12 && !bMoved; ++Ring)
				{
					for (int32 Spoke = 0; Spoke < 12 && !bMoved; ++Spoke)
					{
						const FVector Try = Here + FRotator(0.f, Spoke * 30.f, 0.f).Vector() * (Ring * 300.f);
						FHitResult Ground;
						FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactTour), false, S);
						if (!GetWorld()->LineTraceSingleByChannel(Ground, Try + FVector(0, 0, 300.f), Try - FVector(0, 0, 600.f), ECC_Visibility, Q) || Ground.ImpactNormal.Z < 0.97f) { continue; }
						// By what is drawn, not by what collides: a truck's body need not block anything to be in the way of the camera.
						const FBox Clear = FBox::BuildAABB(Ground.ImpactPoint + FVector(0, 0, 160.f), FVector(330.f, 330.f, 120.f));
						bool bBlocked = false;
						for (TObjectIterator<UStaticMeshComponent> It; It && !bBlocked; ++It)
						{
							bBlocked = It->GetWorld() == GetWorld() && It->IsVisible() && It->GetOwner() != S && It->Bounds.SphereRadius < 3000.f && It->Bounds.GetBox().Intersect(Clear);
						}
						if (bBlocked) { continue; }
						bMoved = S->SetActorLocation(Ground.ImpactPoint + FVector(0, 0, S->GetSimpleCollisionHalfHeight() + 3.f), false, nullptr, ETeleportType::TeleportPhysics);
					}
				}
			}
			const FStop& Stop = (*Stops)[At];
			const EContactWeapon Kind = static_cast<EContactWeapon>(Stop.Kind);
			if (Beat == 0)
			{
				if (S->Weapon->GetActiveKind() != Kind) { S->Weapon->SetCarried({ UContactWeaponComponent::FKitEntry{ Kind, 4 } }); }
				if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.chase"))) { CVar->Set(Stop.View); }
			}
			if (Stop.bAim) { OnAimStarted(); } else { OnAimCompleted(); }
			if (Beat == 2)
			{
				UE_LOG(LogTemp, Display, TEXT("CONTACT tour w%d view %d aim %d model %s"), Stop.Kind, Stop.View, Stop.bAim ? 1 : 0, ContactWeapons::ModelSlug(Kind));
				FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("w%02d_%d%s.png"), Stop.Kind, Stop.View, Stop.bAim ? TEXT("a") : TEXT("")), false, false);
			}
		}), 0.6f, true, 6.f);
		return;
	}
	ScriptedStartFrame = GFrameCounter;
	ScriptedStartTime = FPlatformTime::Seconds();
	int32 Stance = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShotStance="), Stance) && Stance > 0)
	{
		if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn()))
		{
			C->ToggleStance(static_cast<EContactStance>(FMath::Clamp(Stance, 0, 3)));
		}
	}
	float MoveSeconds = 0.f;
	FParse::Value(FCommandLine::Get(), TEXT("-ContactShotMove="), MoveSeconds);
	ScriptedMoveUntil = MoveSeconds > 0.f ? GetWorld()->GetTimeSeconds() + MoveSeconds : 0.f;
	GetWorldTimerManager().SetTimer(ScriptedShotTimer, this, &AContactPlayerController::TakeScriptedShot, Delay, false);
	// Development: record what the audio device would actually play (the mixed master output) and fire the rifle on a timer, so sound can be measured without a human listening.
	FString AudioOut;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactAudioOut="), AudioOut))
	{
		UAudioMixerBlueprintLibrary::StartRecordingOutput(this, Delay, nullptr);
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, AudioOut]()
		{
			UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, FPaths::GetBaseFilename(AudioOut), FPaths::GetPath(AudioOut), nullptr);
			UE_LOG(LogTemp, Display, TEXT("CONTACT: wrote audio recording %s"), *AudioOut);
		}), FMath::Max(1.f, Delay - 0.5f), false);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactShotFire")))
	{
		float FireEvery = 0.7f;
		FParse::Value(FCommandLine::Get(), TEXT("ContactFireEvery="), FireEvery);   // development: a short interval holds the trigger down
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]() { if (ContactUI::IsDeployOpen()) { ContactUI::CloseDeploy(this); } OnFire(); }), FMath::Max(0.02f, FireEvery), true, 3.f);
	}
	if (ScriptedMoveUntil > 0.f)
	{
		GetWorldTimerManager().SetTimer(ScriptedMoveTimer, this, &AContactPlayerController::DriveScriptedMove, 0.016f, true);
	}
}

void AContactPlayerController::DriveScriptedMove()
{
	if (GetWorld()->GetTimeSeconds() > ScriptedMoveUntil)
	{
		GetWorldTimerManager().ClearTimer(ScriptedMoveTimer);
		return;
	}
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn()))
	{
		C->MoveInput(FVector2D(0.f, 1.f));
	}
}

void AContactPlayerController::TakeScriptedShot()
{
	FScreenshotRequest::RequestScreenshot(ScriptedShotPath, FParse::Param(FCommandLine::Get(), TEXT("ContactOpenPause")) || FParse::Param(FCommandLine::Get(), TEXT("ContactOpenLoadout")) || FParse::Param(FCommandLine::Get(), TEXT("ContactShowUI")), false);   // the pause and loadout overlays are UI: include them only when asked
	UE_LOG(LogTemp, Display, TEXT("CONTACT: requested screenshot %s"), *ScriptedShotPath);
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactShotFire")))
	{
		const AContactSoldier* S = Cast<AContactSoldier>(GetPawn());
		const UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld());
		UE_LOG(LogTemp, Display, TEXT("CONTACT: at the shot: %d rounds fired, %d tracers in flight, may fire %d, deploy screen %d"),
			S && S->Weapon ? S->Weapon->GetShotsFired() : -1, Fx ? Fx->NumTracers() : -1, S && S->CanUseWeapon() ? 1 : 0, ContactUI::IsDeployOpen() ? 1 : 0);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactAim")) && PlayerCameraManager)
	{
		FVector ViewLoc = FVector::ZeroVector;
		FRotator ViewRot = FRotator::ZeroRotator;
		PlayerCameraManager->GetCameraViewPoint(ViewLoc, ViewRot);
		const AContactCharacter* Body = Cast<AContactCharacter>(GetPawn());
		UE_LOG(LogTemp, Display, TEXT("CONTACT shot view %s fwd %s aim %.2f rifle %s"),
			*ViewLoc.ToCompactString(), *ViewRot.Vector().ToCompactString(),
			Body ? Body->GetAimBrace() : -1.f,
			Body ? *Body->HeldItemWorld.GetLocation().ToCompactString() : TEXT("none"));
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactLogPose")))
	{
		if (const AContactSoldier* S = Cast<AContactSoldier>(GetPawn()))
		{
			auto W = [](USkeletalMeshComponent* Mesh, const TCHAR* Name) -> FVector
			{
				return Mesh ? Mesh->GetBoneLocation(Name, EBoneSpaces::WorldSpace) : FVector::ZeroVector;
			};
			USkeletalMeshComponent* Body = S->SoldierBody;
			USkeletalMeshComponent* Drv = S->GetMesh();
			const FVector Head = W(Body, TEXT("Head"));
			const FVector Front = W(Body, TEXT("headfront"));
			const FVector Neck = W(Body, TEXT("neck"));
			const FVector Chest = W(Body, TEXT("Spine"));
			const FVector LSh = W(Body, TEXT("LeftShoulder"));
			const FVector RSh = W(Body, TEXT("RightShoulder"));
			FVector Across = LSh - RSh; Across.Z = 0.f;
			const FVector ChestFwd = FVector::CrossProduct(FVector::UpVector, Across).GetSafeNormal();
			const FVector HeadFwd = (Front - Head).GetSafeNormal();
			const float HeadYaw = FMath::RadiansToDegrees(FMath::Atan2(HeadFwd.Y, HeadFwd.X));
			const float ChestYaw = FMath::RadiansToDegrees(FMath::Atan2(ChestFwd.Y, ChestFwd.X));
			const float ActorYaw = S->GetActorRotation().Yaw;
			UE_LOG(LogTemp, Display, TEXT("CONTACT pose actor yaw %.1f head yaw %.1f chest yaw %.1f head-chest %.1f aim %.2f"),
				ActorYaw, HeadYaw, ChestYaw, FMath::FindDeltaAngleDegrees(ChestYaw, HeadYaw), S->GetAimBrace());
			UE_LOG(LogTemp, Display, TEXT("CONTACT pose sol head %s neck %s chest %s Lsh %s Rsh %s Larm %s Rarm %s Lhand %s Rhand %s"),
				*Head.ToCompactString(), *Neck.ToCompactString(), *Chest.ToCompactString(),
				*LSh.ToCompactString(), *RSh.ToCompactString(),
				*W(Body, TEXT("LeftArm")).ToCompactString(), *W(Body, TEXT("RightArm")).ToCompactString(),
				*W(Body, TEXT("LeftHand")).ToCompactString(), *W(Body, TEXT("RightHand")).ToCompactString());
			const FVector NeckUp = (Head - Neck).GetSafeNormal();
			UE_LOG(LogTemp, Display, TEXT("CONTACT pose elbows L %s R %s neck lean %.1f reach L %.1f R %.1f"),
				*W(Body, TEXT("LeftForeArm")).ToCompactString(), *W(Body, TEXT("RightForeArm")).ToCompactString(),
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(NeckUp.Z, -1.f, 1.f))),
				FVector::Dist(W(Body, TEXT("LeftArm")), W(Body, TEXT("LeftHand"))),
				FVector::Dist(W(Body, TEXT("RightArm")), W(Body, TEXT("RightHand"))));
			UE_LOG(LogTemp, Display, TEXT("CONTACT pose drv head %s neck1 %s neck2 %s spine5 %s clavL %s clavR %s armL %s armR %s"),
				*W(Drv, TEXT("head")).ToCompactString(), *W(Drv, TEXT("neck_01")).ToCompactString(), *W(Drv, TEXT("neck_02")).ToCompactString(),
				*W(Drv, TEXT("spine_05")).ToCompactString(), *W(Drv, TEXT("clavicle_l")).ToCompactString(), *W(Drv, TEXT("clavicle_r")).ToCompactString(),
				*W(Drv, TEXT("upperarm_l")).ToCompactString(), *W(Drv, TEXT("upperarm_r")).ToCompactString());
			if (const UContactAnimInstance* Anim = Drv ? Cast<UContactAnimInstance>(Drv->GetAnimInstance()) : nullptr)
			{
				UE_LOG(LogTemp, Display, TEXT("CONTACT pose inputs twist %.1f headrel %.1f pitch %.1f brace %.2f"),
					Anim->Inputs.TorsoTwistDeg, Anim->Inputs.HeadYawRelDeg, Anim->Inputs.HeadPitchDeg, Anim->Inputs.AimBrace);
			}
		}
	}
	{
		const uint64 Frames = GFrameCounter - ScriptedStartFrame;
		const double Secs = FPlatformTime::Seconds() - ScriptedStartTime;
		if (Frames > 0) { UE_LOG(LogTemp, Display, TEXT("CONTACT: measured %.1f fps (%.1f ms/frame) over %llu frames, %.1f s wall"), Frames / Secs, 1000.0 * Secs / Frames, Frames, Secs); }
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactShotQuit")))
	{
		FTimerHandle Quit;
		GetWorldTimerManager().SetTimer(Quit, []() { FPlatformMisc::RequestExit(false); }, 3.f, false);
	}
}

void AContactPlayerController::AddMappingContextIfLocal()
{
	if (bMappingAdded || !IsLocalController())
	{
		return;
	}
	EnsureInputObjects();
	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			Subsystem->AddMappingContext(Mapping, 0);
			bMappingAdded = true;
		}
	}
}

void AContactPlayerController::OnMove(const FInputActionValue& Value)
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn()))
	{
		C->MoveInput(Value.Get<FVector2D>());
	}
}

namespace
{
	TSharedPtr<SWidget> GHeliHud;
	TSharedPtr<SWidget> GCarHud;

	FKey KeyFromName(const FString& Name)
	{
		if (Name.IsEmpty()) { return FKey(); }
		return FKey(*Name);
	}

	float AnalogOf(const AContactPlayerController* PC, const FString& Name, bool& bUsed)
	{
		const FKey K = KeyFromName(Name);
		bUsed = K.IsValid();
		return K.IsValid() ? PC->GetInputAnalogKeyState(K) : 0.f;
	}
}

bool AContactPlayerController::IsMouseFlyingCyclic() const
{
	const AContactVehicle* V = Cast<AContactVehicle>(GetPawn());
	if (!V || V->GetKind() != ContactVehicles::EKind::Helicopter) { return false; }
	const UContactUserSettings* S = UContactUserSettings::Get();
	const int32 Pref = S ? S->HeliMouseCyclic : -1;
	return Pref < 0 ? ContactFlight::Controls().bMouseCyclic : Pref != 0;
}

void AContactPlayerController::ShowHeliHud(bool bShow)
{
	if (bShow == bHeliHudShown) { return; }
	bHeliHudShown = bShow;
	if (!GEngine || !GEngine->GameViewport) { return; }
	if (bShow)
	{
		if (GHeliHud.IsValid()) { GEngine->GameViewport->RemoveViewportWidgetContent(GHeliHud.ToSharedRef()); }
		GHeliHud = SNew(SHeliInstruments).Heli(Cast<AContactVehicle>(GetPawn()));
		GEngine->GameViewport->AddViewportWidgetContent(GHeliHud.ToSharedRef(), 4);
	}
	else if (GHeliHud.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(GHeliHud.ToSharedRef());
		GHeliHud.Reset();
	}
}

void AContactPlayerController::ShowCarHud(bool bShow)
{
	if (bShow == bCarHudShown) { return; }
	bCarHudShown = bShow;
	if (!GEngine || !GEngine->GameViewport) { return; }
	if (bShow)
	{
		if (GCarHud.IsValid()) { GEngine->GameViewport->RemoveViewportWidgetContent(GCarHud.ToSharedRef()); }
		GCarHud = SNew(SCarInstruments).Car(Cast<AContactVehicle>(GetPawn()));
		GEngine->GameViewport->AddViewportWidgetContent(GCarHud.ToSharedRef(), 4);
	}
	else if (GCarHud.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(GCarHud.ToSharedRef());
		GCarHud.Reset();
	}
}

// The pilot's hands: keyboard, mouse, joystick and gamepad become collective, cyclic and pedals (shaped by Config/ContactFlight.ini and the player's own settings).
void AContactPlayerController::DriveHelicopter(AContactVehicle* Heli, float DeltaTime)
{
	const ContactFlight::FControlTuning& C = ContactFlight::Controls();
	const UContactUserSettings* S = UContactUserSettings::Get();
	ContactFlight::FPilotRaw Raw;

	auto Down = [this](const TCHAR* Action) { return IsInputKeyDown(BoundKey(Action)) ? 1.f : 0.f; };
	const bool bMouseCyclic = IsMouseFlyingCyclic();
	// WASD flies the helicopter: with mouse-cyclic (default), W/S = collective and A/D = pedals. Without it, WASD is the cyclic stick.
	if (bMouseCyclic)
	{
		Raw.KeyPitch = 0.f;
		Raw.KeyRoll = 0.f;
		Raw.KeyPedal = Down(TEXT("Right")) - Down(TEXT("Left"));
		Raw.CollectiveKeys = Down(TEXT("Forward")) - Down(TEXT("Backward"));
	}
	else
	{
		Raw.KeyPitch = Down(TEXT("Forward")) - Down(TEXT("Backward"));
		Raw.KeyRoll = Down(TEXT("Right")) - Down(TEXT("Left"));
		Raw.KeyPedal = Down(TEXT("FlyUp")) - Down(TEXT("FlyDown"));
		Raw.CollectiveKeys = Down(TEXT("HeliCollectiveUp")) - Down(TEXT("HeliCollectiveDown"));
	}
	Raw.CollectiveWheel = static_cast<float>(HeliWheelNotches);
	HeliWheelNotches = 0;

	Raw.AxisPitch = AnalogOf(this, C.CyclicPitchAxis, Raw.bAxisPitch);
	Raw.AxisRoll = AnalogOf(this, C.CyclicRollAxis, Raw.bAxisRoll);
	Raw.AxisPedal = AnalogOf(this, C.PedalAxis, Raw.bAxisPedal);
	{
		bool bUp = false, bDn = false;
		Raw.CollectiveKeys += AnalogOf(this, C.CollectiveUpKey, bUp) - AnalogOf(this, C.CollectiveDownKey, bDn);
		Raw.CollectiveKeys = FMath::Clamp(Raw.CollectiveKeys, -1.f, 1.f);
		Raw.CollectiveAxis = AnalogOf(this, C.CollectiveAxis, Raw.bCollectiveAxis);
	}

	float DX = 0.f, DY = 0.f;
	GetInputMouseDelta(DX, DY);
	if (bMouseCyclic) { Raw.MouseDX = DX; Raw.MouseDY = DY; }
	else if (DX != 0.f || DY != 0.f)
	{
		const float Sens = LookSensitivity * (S ? S->MouseSensitivity : 1.f) * 2.5f;   // the same scale on foot gets (look value times the engine yaw scale)
		Heli->AddHeliLook(DX * Sens, DY * Sens * ((S && S->bInvertY) ? -1.f : 1.f));
	}
	if (WasInputKeyJustPressed(EKeys::MiddleMouseButton)) { Heli->CentreHeliLook(); }

	ContactFlight::FPilotPrefs Prefs;
	if (S)
	{
		Prefs.CyclicSensitivity = S->HeliCyclicSensitivity; Prefs.PedalSensitivity = S->HeliPedalSensitivity; Prefs.MouseSensitivity = S->HeliMouseSensitivity;
		Prefs.CyclicExpo = S->HeliCyclicExpo; Prefs.bInvertPitch = S->bHeliInvertPitch; Prefs.MouseCyclic = S->HeliMouseCyclic; Prefs.JoystickDeadzone = S->HeliJoystickDeadzone;
	}
	const ContactFlight::FPilotCommand Cmd = HeliStick.Step(DeltaTime, Raw, C, Prefs);
	static float DevLever = -2.f;   // development: -ContactHeliCollective=0.4 holds the lever there (for screenshots)
	if (DevLever < -1.5f) { DevLever = -1.f; FParse::Value(FCommandLine::Get(), TEXT("ContactHeliCollective="), DevLever); }
	Heli->SetHeliInput(Cmd.Pitch, Cmd.Roll, Cmd.Pedal, Cmd.CollectiveRate, DevLever >= 0.f ? DevLever : Cmd.CollectiveSet);

	// the engine switch (a key, or a gamepad button from the file)
	bool bAny = false;
	const bool bKey = WasInputKeyJustPressed(BoundKey(TEXT("HeliEngine")));
	const bool bPad = AnalogOf(this, C.EngineKey, bAny) > 0.5f;
	const bool bPadEdge = bPad && !bHeliEngineKeyWasDown;
	bHeliEngineKeyWasDown = bPad;
	if (bKey || bPadEdge) { Heli->ServerSetEngine(!Heli->IsEngineRequested()); }
}

void AContactPlayerController::OnLook(const FInputActionValue& Value)
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn()))
	{
		const UContactUserSettings* S = UContactUserSettings::Get();
		FVector2D V = Value.Get<FVector2D>() * LookSensitivity * (S ? S->MouseSensitivity : 1.f);
		if (S && S->bInvertY) { V.Y = -V.Y; }
		// Through the sights the picture is magnified (64 degrees against 100), so the same mouse movement must turn the view less, or the
		// aim jumps about. The scale follows the aim blend, so it eases in and out with the lens.
		if (const AContactSoldier* Soldier = Cast<AContactSoldier>(C)) { V *= FMath::Lerp(1.f, 0.62f, Soldier->GetAimAlpha()); }
		C->LookInput(V.X, V.Y);
	}
}

void AContactPlayerController::OnSprintStarted()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->SetSprintHeld(true); }
}

void AContactPlayerController::OnSprintCompleted()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->SetSprintHeld(false); }
}

void AContactPlayerController::OnWalkToggle()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->ToggleWalkRun(); }
}

void AContactPlayerController::OnCrouch()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->ToggleStance(EContactStance::Crouching); }
}

void AContactPlayerController::OnKneel()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->ToggleStance(EContactStance::Kneeling); }
}

void AContactPlayerController::OnProne()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->ToggleStance(EContactStance::Prone); }
}

void AContactPlayerController::OnCarry()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Carry) { S->Carry->RequestToggle(false); } }
}

void AContactPlayerController::OnCarryShoulder()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Carry) { S->Carry->RequestToggle(true); } }
}

void AContactPlayerController::OnTreat()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Treat) { S->Treat->RequestToggle(); } }
}

void AContactPlayerController::OnLoadCasualty() { ServerLoadCasualty(); }
void AContactPlayerController::OnSwitchSeat() { ServerSwitchSeat(); }

void AContactPlayerController::ServerLoadCasualty_Implementation()
{
	AContactSoldier* Me = Cast<AContactSoldier>(GetPawn());
	if (!Me) { return; }
	auto Say = [Me](const FString& Text) { Me->ClientNotice(Text); };
	AContactVehicle* Ride = Me->GetVehicle();   // somebody riding along can unload too
	AContactVehicle* Nearest = Ride;
	if (!Nearest)
	{
		float Best = AContactVehicle::LoadReachCm;
		for (TActorIterator<AContactVehicle> It(GetWorld()); It; ++It)
		{
			const float D = It->DistanceToHull(Me->GetActorLocation());
			if (D < Best) { Best = D; Nearest = *It; }
		}
	}
	if (!Nearest) { Say(TEXT("No vehicle within reach")); return; }
	if (Me->Carry && Me->Carry->IsCarrying())
	{
		AContactSoldier* Casualty = Cast<AContactSoldier>(Me->Carry->GetCarried());
		if (!Casualty) { Say(TEXT("Only a soldier can be loaded (not a dummy)")); return; }
		FString Why;
		if (Nearest->TryLoadCasualty(Casualty, &Why)) { Say(TEXT("Casualty loaded")); }
		else { Say(FString::Printf(TEXT("Cannot load: %s"), *Why)); }
		return;
	}
	if (Nearest->GetCasualtyCount() == 0) { Say(TEXT("No casualty aboard")); return; }
	if (AContactSoldier* Out = Nearest->UnloadCasualty()) { Say(FString::Printf(TEXT("%s unloaded"), *GetNameSafe(Out))); }
	else { Say(TEXT("Cannot unload while the aircraft is in the air")); }
}

void AContactPlayerController::ServerSwitchSeat_Implementation()
{
	AContactVehicle* V = Cast<AContactVehicle>(GetPawn());
	AContactCharacter* Who = V ? V->Seats[0].Get() : Cast<AContactCharacter>(GetPawn());
	if (!V)
	{
		if (AContactSoldier* S = Cast<AContactSoldier>(Who)) { V = S->GetVehicle(); }
	}
	if (!V || !Who) { return; }
	const int32 To = V->NextFreeSeat(V->FindSeatOf(Who));
	FString Why;
	if (To == INDEX_NONE) { Why = TEXT("no free seat"); }
	else if (V->SwitchSeat(Who, To, &Why)) { return; }
	UE_LOG(LogContact, Display, TEXT("SEAT: %s cannot change seat: %s"), *GetNameSafe(Who), *Why);
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->ClientNotice(FString::Printf(TEXT("Cannot change seat: %s"), *Why)); }
}

void AContactPlayerController::OnClimb()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->Jump(); }   // there is no jump: the key vaults or climbs what is in front
}

void AContactPlayerController::OnClimbReleased()
{
	if (AContactCharacter* C = Cast<AContactCharacter>(GetPawn())) { C->StopJumping(); }
}

void AContactPlayerController::OnFire()
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachShots")))
	{
		if (ContactUI::IsDeployOpen()) { ContactUI::CloseDeploy(this); }
		if (ContactUI::IsPauseOpen()) { ContactUI::ClosePause(this); }
		if (ContactUI::IsMapOpen()) { ContactUI::CloseMap(this); }
		if (ContactUI::IsMapVoteOpen()) { ContactUI::CloseMapVote(this); }
	}
	if (ContactUI::IsMapOpen() || ContactUI::IsDeployOpen() || ContactUI::IsPauseOpen())
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachShots")))
		{
			UE_LOG(LogContact, Display, TEXT("CONTACT breach fire blocked ui map %d deploy %d pause %d"),
				ContactUI::IsMapOpen() ? 1 : 0, ContactUI::IsDeployOpen() ? 1 : 0, ContactUI::IsPauseOpen() ? 1 : 0);
		}
		return;
	}
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn()))
	{
		if (S->Build && S->Build->bBuilding) { S->Build->RequestPlace(); return; }
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachShots")))
		{
			UE_LOG(LogContact, Display, TEXT("CONTACT breach fire can %d weapon %d"), S->CanUseWeapon() ? 1 : 0, S->Weapon ? 1 : 0);
		}
		if (S->CanUseWeapon()) { S->Weapon->PullTrigger(); }
	}
	else if (AContactVehicle* Driven = Cast<AContactVehicle>(GetPawn())) { Driven->RequestFireGun(); }
	else if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachShots")))
	{
		UE_LOG(LogContact, Display, TEXT("CONTACT breach fire pawn %s"), *GetNameSafe(GetPawn()));
	}
}

void AContactPlayerController::OnFireReleased()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->Weapon->ReleaseTrigger(); }
}

namespace
{
	void TakeOut(AContactSoldier* S, EContactWeapon Kind)
	{
		if (!S || !S->Weapon || (S->Medical && (S->Medical->IsDeadAnywhere() || S->Medical->IsUnconsciousAnywhere()))) { return; }
		if (S->Weapon->SelectWeapon(Kind, S->GetWorld()->GetTimeSeconds())) { S->SetAiming(false); }
	}
}

void AContactPlayerController::OnWeaponPrimary()
{
	AContactSoldier* S = Cast<AContactSoldier>(GetPawn());
	if (!S || !S->Weapon) { return; }
	// Prefer the long gun currently carried (MWP roles no longer use legacy Carbine/Marksman enums).
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		EContactWeapon K = static_cast<EContactWeapon>(i);
		if (!ContactWeapons::IsRifleFamily(K) || !S->Weapon->Carries(K)) { continue; }
		// Pressed again with that gun already in hand, somebody who also carries a grenade launcher takes that out instead.
		if (K == S->Weapon->GetActiveKind() && S->Weapon->Carries(EContactWeapon::GrenadeLauncher)) { K = EContactWeapon::GrenadeLauncher; }
		TakeOut(S, K);
		return;
	}
	if (S->Weapon->Carries(EContactWeapon::Shotgun)) { TakeOut(S, EContactWeapon::Shotgun); return; }
	if (S->Weapon->Carries(EContactWeapon::GrenadeLauncher)) { TakeOut(S, EContactWeapon::GrenadeLauncher); return; }
	if (S->Weapon->Carries(EContactWeapon::Rpg)) { TakeOut(S, EContactWeapon::Rpg); }
}

void AContactPlayerController::OnWeaponSidearm()
{
	AContactSoldier* S = Cast<AContactSoldier>(GetPawn());
	if (!S || !S->Weapon) { return; }
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(i);
		if (ContactWeapons::IsSidearm(K) && S->Weapon->Carries(K)) { TakeOut(S, K); return; }
	}
}

void AContactPlayerController::OnWeaponNext()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Weapon) { TakeOut(S, S->Weapon->NextCarried()); } }
}

void AContactPlayerController::OnThrowGrenade()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->ThrowGrenade(); }
}

void AContactPlayerController::OnCycleGrenade()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->CycleGrenade(); }
}

void AContactPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsLocalController()) { ContactUI::HideHud(); }
	Super::EndPlay(Reason);
}

void AContactPlayerController::OnTalkStarted()
{
	if (APawn* P = GetPawn()) { if (UContactRadioComponent* R = P->FindComponentByClass<UContactRadioComponent>()) { R->SetPushToTalk(true); } }
	if (Voice) { Voice->SetTransmitting(ContactVoice::EChannel::Radio, true); }
}

void AContactPlayerController::OnTalkCompleted()
{
	if (APawn* P = GetPawn()) { if (UContactRadioComponent* R = P->FindComponentByClass<UContactRadioComponent>()) { R->SetPushToTalk(false); } }
	if (Voice) { Voice->SetTransmitting(ContactVoice::EChannel::Radio, false); }
}

void AContactPlayerController::OnVoiceStarted() { if (Voice) { Voice->SetTransmitting(ContactVoice::EChannel::Proximity, true); } }
void AContactPlayerController::OnVoiceCompleted() { if (Voice) { Voice->SetTransmitting(ContactVoice::EChannel::Proximity, false); } }

void AContactPlayerController::OnAimStarted()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->SetAiming(true); }
}

void AContactPlayerController::OnAimCompleted()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->SetAiming(false); }
}

void AContactPlayerController::OnSightsUp()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Weapon) { S->Weapon->StepZero(1); } }
}

void AContactPlayerController::OnSightsDown()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Weapon) { S->Weapon->StepZero(-1); } }
}

void AContactPlayerController::OnBipod()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->ToggleBipod(); }
}

void AContactPlayerController::OnInspect()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { S->StartInspect(); }
}

void AContactPlayerController::OnReload()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn()))
	{
		const UContactWeaponComponent* W = S->Weapon;
		// A reload takes the rifle down from the shoulder: nothing to do if the magazine is full or there is nothing to put in.
		if (W && W->GetRoundsInMagazine() < W->Spec.MagazineSize && W->GetReserveRounds() > 0 && !W->IsReloading(GetWorld()->GetTimeSeconds())) { S->SetAiming(false); }
		if (S->HasAuthority()) { S->Weapon->StartReload(GetWorld()->GetTimeSeconds()); } else { S->Weapon->ServerRequestReload(); }
	}
}

void AContactPlayerController::OnDebugToggle()
{
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("contact.debug")))
	{
		CVar->Set(CVar->GetInt() ? 0 : 1);
	}
}

// -ContactBench=N: after a short warm-up, turns the view once round over N seconds and logs the frame rate it measured (average, 1 % and 0.1 % lows,
// the worst frame), the machine and the settings, then quits. The only figure the project quotes for performance comes from this.
void AContactPlayerController::RunBenchmark()
{
	static float BenchSeconds = -1.f;
	if (BenchSeconds < 0.f) { BenchSeconds = 0.f; FParse::Value(FCommandLine::Get(), TEXT("ContactBench="), BenchSeconds); }
	if (BenchSeconds <= 0.f) { return; }
	static bool bApplied = false;
	if (!bApplied)
	{
		bApplied = true;   // -ContactBenchQuality=N (0..4) and -ContactBenchScale=P (50..100): measure a setting without touching the saved file
		UContactUserSettings* Set = UContactUserSettings::Get();
		int32 Q = -1; float Scale = -1.f;
		FParse::Value(FCommandLine::Get(), TEXT("ContactBenchQuality="), Q); FParse::Value(FCommandLine::Get(), TEXT("ContactBenchScale="), Scale);
		if (Set && (Q >= 0 || Scale > 0.f))
		{
			if (Q >= 0) { Set->SetOverallScalabilityLevel(Q); }
			if (Scale > 0.f) { Set->SetResolutionScaleValueEx(Scale); }
			Set->ApplySettings(false);
		}
		FString Exec;
		if (FParse::Value(FCommandLine::Get(), TEXT("ContactBenchExec="), Exec))   // console commands separated by '|' (a '_' stands for a space), run once before measuring
		{
			TArray<FString> Cmds; Exec.ParseIntoArray(Cmds, TEXT("|"));
			for (const FString& Cmd : Cmds) { GEngine->Exec(GetWorld(), *Cmd.Replace(TEXT("_"), TEXT(" "))); }
		}
	}
	static const float Warmup = 12.f;
	static float Elapsed = 0.f, Clock = 0.f;
	static TArray<float> Frames;
	static bool bDone = false;
	if (bDone) { return; }
	const float Dt = FApp::GetDeltaTime();
	Clock += Dt;
	if (Clock < Warmup) { return; }
	Elapsed += Dt;
	Frames.Add(Dt);
	static bool bProfiled = false;
	if (!bProfiled && Elapsed > 3.f && FParse::Param(FCommandLine::Get(), TEXT("ContactBenchProfile"))) { bProfiled = true; GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); }   // the GPU cost per pass, into the log
	SetControlRotation(FRotator(-4.f, 360.f * FMath::Min(Elapsed / BenchSeconds, 1.f), 0.f));
	if (Elapsed < BenchSeconds) { return; }
	bDone = true;
	Frames.Sort();
	double Sum = 0.0; for (float F : Frames) { Sum += F; }
	const int32 N = Frames.Num();
	const double AvgMs = 1000.0 * Sum / FMath::Max(N, 1);
	auto Percentile = [&](float P) { return 1000.0 * Frames[FMath::Clamp(FMath::FloorToInt(P * (N - 1)), 0, N - 1)]; };
	const double P99 = Percentile(0.99f), P999 = Percentile(0.999f);
	const UContactUserSettings* S = UContactUserSettings::Get();
	UE_LOG(LogTemp, Display, TEXT("CONTACT: BENCH %d frames over %.1f s: avg %.1f fps (%.2f ms), 1%% low %.1f fps (%.2f ms), 0.1%% low %.1f fps, worst frame %.2f ms; GPU %s; %dx%d; scalability %d, effects %d, render scale %.0f%%; map %s"),
		N, Elapsed, 1000.0 / AvgMs, AvgMs, 1000.0 / P99, P99, 1000.0 / P999, 1000.0 * Frames.Last(), *GRHIAdapterName,
		GSystemResolution.ResX, GSystemResolution.ResY, S ? S->GetOverallScalabilityLevel() : -1, ContactFx::Quality(),
		S ? [S]() { float N = 1.f, V = 100.f, Lo = 0.f, Hi = 0.f; S->GetResolutionScaleInformationEx(N, V, Lo, Hi); return V; }() : -1.f, *GetWorld()->GetMapName());
	FPlatformMisc::RequestExit(false);
}

void AContactPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (IsLocalController()) { RunBenchmark(); PollMatchEntryUi(); }
	if (IsLocalController() && FParse::Param(FCommandLine::Get(), TEXT("ContactFeedbackDemo")))
	{
		// Development: raise the hit marker and a hit from the right every 0.3 s, to look at the screen feedback in a still.
		static double NextAt = 0.0;
		const double Now = FPlatformTime::Seconds();
		if (Now >= NextAt && GetWorld()->GetTimeSeconds() > 3.0)
		{
			NextAt = Now + 0.3;
			ContactFeedback::PushHitMarker(false);
			ContactFeedback::AddNearMiss(60.f, 1700.f);
			ContactFeedback::PushDamage(FRotationMatrix(FRotator(0.f, GetControlRotation().Yaw + 60.f, 0.f)).GetUnitAxis(EAxis::X), 0.9f);
		}
	}
	if (IsLocalController() && Mapping)
	{
		const UContactUserSettings* S = UContactUserSettings::Get();
		if (S && S->KeyRevision != AppliedKeyRevision) { ApplyKeyBindings(); }   // the player rebound a key
	}
	// On foot: lean round cover (Q / E) and hold the breath (steadies a shouldered weapon). The soldier decides whether either is allowed right now.
	if (IsLocalController())
	{
		if (AContactSoldier* Foot = Cast<AContactSoldier>(GetPawn()))
		{
			const bool bMenu = ContactUI::IsPauseOpen() || ContactUI::IsDeployOpen() || ContactUI::IsMapOpen();
			const float Lean = bMenu ? 0.f : (IsInputKeyDown(BoundKey(TEXT("LeanRight"))) ? 1.f : 0.f) - (IsInputKeyDown(BoundKey(TEXT("LeanLeft"))) ? 1.f : 0.f);
			Foot->SetLeanInput(Lean);
			Foot->SetHoldBreath(!bMenu && IsInputKeyDown(BoundKey(TEXT("HoldBreath"))));
		}
	}
	// Driving: the vehicle is the possessed pawn. Forward/backward throttle and reverse, left/right steer, brake and handbrake keys.
	AContactVehicle* Piloted = Cast<AContactVehicle>(GetPawn());
	const bool bFlyingHeli = IsLocalController() && Piloted && Piloted->GetKind() == ContactVehicles::EKind::Helicopter;
	const bool bDrivingGround = IsLocalController() && Piloted
		&& (Piloted->GetKind() == ContactVehicles::EKind::Wheeled || Piloted->GetKind() == ContactVehicles::EKind::Tracked);
	if (IsLocalController())
	{
		ShowHeliHud(bFlyingHeli);
		ShowCarHud(bDrivingGround);
	}
	if (!bFlyingHeli) { HeliWheelNotches = 0; HeliStick = ContactFlight::FPilotStick(); }
	if (bFlyingHeli)
	{
		DriveHelicopter(Piloted, DeltaTime);
	}
	else if (AContactVehicle* V = Piloted)
	{
		if (IsLocalController())
		{
			const float Throttle = (IsInputKeyDown(BoundKey(TEXT("Forward"))) ? 1.f : 0.f) - (IsInputKeyDown(BoundKey(TEXT("Backward"))) ? 1.f : 0.f);
			const float Steer = (IsInputKeyDown(BoundKey(TEXT("Right"))) ? 1.f : 0.f) - (IsInputKeyDown(BoundKey(TEXT("Left"))) ? 1.f : 0.f);
			// Up / down: helicopter collective, aircraft engine power.
			const float Lift = (IsInputKeyDown(BoundKey(TEXT("FlyUp"))) ? 1.f : 0.f) - (IsInputKeyDown(BoundKey(TEXT("FlyDown"))) ? 1.f : 0.f);
			V->SetDriveInput(Throttle, Steer, IsInputKeyDown(BoundKey(TEXT("VehicleBrake"))) ? 1.f : 0.f, IsInputKeyDown(BoundKey(TEXT("VehicleHandbrake"))), Lift);
		}
	}
}

void AContactPlayerController::OnInteract()
{
	if (ContactUI::IsVehicleMenuOpen()) { ContactUI::CloseVehicleMenu(this); return; }
	if (ContactUI::IsPauseOpen() || ContactUI::IsDeployOpen() || ContactUI::IsMapOpen() || ContactUI::IsMapVoteOpen()) { return; }
	// Local menu for a nearby vehicle: Get in / Take Build / Take Ammo. Exit when already aboard still goes straight to the server.
	if (IsLocalController() && !Cast<AContactVehicle>(GetPawn()))
	{
		if (AContactSoldier* Foot = Cast<AContactSoldier>(GetPawn()))
		{
			// Training Range: whatever is being looked at in the armory.
			if (const AContactTrainingRange* Range = AContactTrainingRange::Find(GetWorld()))
			{
				FVector Eye; FRotator Look;
				GetPlayerViewPoint(Eye, Look);
				const int32 Item = Range->ItemInView(Eye, Look.Vector());
				if (Item != INDEX_NONE)
				{
					if (Range->GetItems()[Item].Type == EContactRangeItem::Roles) { ContactUI::ToggleDeploy(this); }
					else { ServerUseArmory(Item); }
					return;
				}
			}

			// Ammo crate within reach: take rounds from it (no menu).
			AContactBuiltPiece* Crate = nullptr; float BestCrate = ContactBuild::PlaceReachCm;
			for (TActorIterator<AContactBuiltPiece> It(GetWorld()); It; ++It)
			{
				if (!It->Spec() || !It->Spec()->bAmmoCrate || It->AmmoLeft <= 0) { continue; }
				const float D = FVector::Dist(Foot->GetActorLocation(), It->GetActorLocation());
				if (D < BestCrate) { BestCrate = D; Crate = *It; }
			}
			if (Crate && Foot->Build) { Foot->Build->RequestTakeCrateAmmo(Crate); return; }

			// Mortar pit within reach: fire a round where you are looking.
			for (TActorIterator<AContactBuiltPiece> It(GetWorld()); It; ++It)
			{
				if (!It->IsMortar() || FVector::Dist(Foot->GetActorLocation(), It->GetActorLocation()) > 500.f || !Foot->Build) { continue; }
				FVector Eye; FRotator Look;
				GetPlayerViewPoint(Eye, Look);
				FHitResult Hit;
				FCollisionQueryParams Q(SCENE_QUERY_STAT(MortarAim), false, Foot);
				const FVector End = Eye + Look.Vector() * 150000.0;
				const FVector Target = GetWorld()->LineTraceSingleByChannel(Hit, Eye, End, ECC_Visibility, Q) ? Hit.ImpactPoint : End;
				Foot->Build->RequestFireMortar(*It, Target);
				return;
			}

			// Building door within reach: open / close (before the vehicle menu so F at a doorway always works).
			if (AContactInteractiveDoor* Door = AContactInteractiveDoor::FindNearest(GetWorld(), Foot->GetActorLocation()))
			{
				ServerToggleDoor(Door);
				return;
			}

			AContactVehicle* Nearest = nullptr; float Best = 350.f;
			bool bAboard = false;
			for (TActorIterator<AContactVehicle> It(GetWorld()); It; ++It)
			{
				for (AContactCharacter* S : It->Seats) { if (S == Foot) { bAboard = true; break; } }
				if (bAboard) { break; }
				const float D = It->DistanceToHull(Foot->GetActorLocation());
				if (D < Best) { Best = D; Nearest = *It; }
			}
			if (bAboard) { ServerInteract(); return; }
			if (Nearest) { ContactUI::OpenVehicleMenu(this, Nearest); return; }
		}
	}
	ServerInteract();
}

void AContactPlayerController::ServerEnterVehicle_Implementation(AContactVehicle* Vehicle)
{
	AContactCharacter* Me = Cast<AContactCharacter>(GetPawn());
	if (!Me || !Vehicle) { return; }
	if (Vehicle->DistanceToHull(Me->GetActorLocation()) > AContactVehicle::LoadReachCm) { return; }
	Vehicle->TryEnter(Me);
}

void AContactPlayerController::ServerUseArmory_Implementation(int32 Item)
{
	if (AContactTrainingRange* Range = AContactTrainingRange::Find(GetWorld())) { Range->Use(Cast<AContactSoldier>(GetPawn()), Item); }
}

void AContactPlayerController::ServerToggleDoor_Implementation(AContactInteractiveDoor* Door)
{
	AContactCharacter* Me = Cast<AContactCharacter>(GetPawn());
	if (!Me || !Door) { return; }
	if (FVector::Dist(Me->GetActorLocation(), Door->GetHandleLocation()) > AContactInteractiveDoor::ReachCm + 40.f) { return; }
	Door->ServerToggle();
}

void AContactPlayerController::ServerInteract_Implementation()
{
	if (AContactVehicle* Driven = Cast<AContactVehicle>(GetPawn()))
	{
		if (AContactCharacter* Driver = Driven->Seats[0]) { Driven->Exit(Driver); }
		return;
	}
	AContactCharacter* Me = Cast<AContactCharacter>(GetPawn());
	if (!Me) { return; }
	if (AContactInteractiveDoor* Door = AContactInteractiveDoor::FindNearest(GetWorld(), Me->GetActorLocation()))
	{
		Door->ServerToggle();
		return;
	}
	AContactVehicle* Nearest = nullptr;
	float Best = 350.f;   // cm from the vehicle's hull, not from its centre: a semi's cab is 7 m from the middle of the truck
	for (TActorIterator<AContactVehicle> It(GetWorld()); It; ++It)
	{
		for (AContactCharacter* S : It->Seats) { if (S == Me) { It->Exit(Me); return; } }
		const float D = It->DistanceToHull(Me->GetActorLocation());
		if (D < Best) { Best = D; Nearest = *It; }
	}
	if (Nearest) { Nearest->TryEnter(Me); }
}

void AContactPlayerController::OnBuildMode()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Build) { S->Build->RequestToggleBuild(); } }
}
void AContactPlayerController::OnBuildNext()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Build) { S->Build->RequestCycle(1); } }
}
void AContactPlayerController::OnBuildPrev()
{
	if (AContactSoldier* S = Cast<AContactSoldier>(GetPawn())) { if (S->Build) { S->Build->RequestCycle(-1); } }
}

void AContactPlayerController::OnPause()
{
	if (ContactUI::IsMapVoteOpen()) { return; }   // stay on the ballot until it resolves
	if (ContactUI::IsMapOpen()) { ContactUI::CloseMap(this); return; }
	if (ContactUI::IsDeployOpen()) { ContactUI::CloseDeploy(this); return; }   // Esc backs out of the loadout screen first
	ContactUI::TogglePause(this);
}

void AContactPlayerController::OnLoadout() { if (!ContactUI::IsPauseOpen() && !ContactUI::IsMapOpen() && !ContactUI::IsMapVoteOpen()) { ContactUI::ToggleDeploy(this); } }

void AContactPlayerController::OnMap()
{
	if (ContactUI::IsPauseOpen() || ContactUI::IsDeployOpen()) { return; }
	ContactUI::ToggleMap(this);
}

void AContactPlayerController::ServerAddMapMark_Implementation(FVector_NetQuantize Location)
{
	AContactGameState* GS = GetWorld() ? GetWorld()->GetGameState<AContactGameState>() : nullptr;
	if (!GS) { return; }
	const FVector At(Location.X, Location.Y, 0.f);
	GS->AddMapMark(At, static_cast<uint8>(ContactFactions::Sanitise(FactionIndex)));
}

void AContactPlayerController::OnRecordToggle()
{
	UContactVideoRecorder* Rec = UContactVideoRecorder::Get(GetWorld());
	if (!Rec) { return; }
	if (Rec->IsRecording()) { Rec->Stop(); return; }
	const UContactUserSettings* S = UContactUserSettings::Get();
	Rec->Start(FString(), S ? S->RecordingFps : 30, S ? S->RecordingJpegQuality : 85);
}

// -ContactRecordVideo=<file.avi> [-ContactRecordSeconds=N] [-ContactRecordFps=N]: record without a human (used to prove the recorder on a real GPU).
void AContactPlayerController::StartRecordingFromCommandLine()
{
	FString Path;
	if (!IsLocalController() || !FParse::Value(FCommandLine::Get(), TEXT("-ContactRecordVideo="), Path)) { return; }
	float Seconds = 6.f; int32 Fps = 30;
	FParse::Value(FCommandLine::Get(), TEXT("-ContactRecordSeconds="), Seconds);
	FParse::Value(FCommandLine::Get(), TEXT("-ContactRecordFps="), Fps);
	float Delay = 3.f;
	FParse::Value(FCommandLine::Get(), TEXT("-ContactRecordDelay="), Delay);
	FTimerHandle Begin;
	GetWorldTimerManager().SetTimer(Begin, FTimerDelegate::CreateWeakLambda(this, [this, Path, Seconds, Fps]()
	{
		UContactVideoRecorder* Rec = UContactVideoRecorder::Get(GetWorld());
		if (!Rec || !Rec->Start(Path, Fps, 85)) { return; }
		GetWorldTimerManager().SetTimer(RecordStopTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (UContactVideoRecorder* R = UContactVideoRecorder::Get(GetWorld())) { R->Stop(); }
			if (FParse::Param(FCommandLine::Get(), TEXT("ContactShotQuit"))) { FPlatformMisc::RequestExit(false); }
		}), Seconds, false);
	}), Delay, false);
}

// -ContactEnterVehicle=<slug> [-ContactEnterDelay=<s>]: walk up to that vehicle and get in (used to check each vehicle's seat and camera on a real GPU).
void AContactPlayerController::EnterVehicleFromCommandLine()
{
	FString Slug;
	if (!IsLocalController() || !HasAuthority() || !FParse::Value(FCommandLine::Get(), TEXT("-ContactEnterVehicle="), Slug)) { return; }
	float Delay = 4.f; FParse::Value(FCommandLine::Get(), TEXT("-ContactEnterDelay="), Delay);
	FTimerHandle H;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Slug]()
	{
		AContactCharacter* Me = Cast<AContactCharacter>(GetPawn());
		if (!Me) { return; }
		for (TActorIterator<AContactVehicle> It(GetWorld()); It; ++It)
		{
			if (It->VehicleSlug != Slug) { continue; }
			const int32 Seat = It->TryEnter(Me);
			UE_LOG(LogContact, Display, TEXT("CONTACT: -ContactEnterVehicle %s -> seat %d"), *Slug, Seat);
			if (Seat == 0 && FParse::Param(FCommandLine::Get(), TEXT("ContactHeliStart"))) { It->SetEngineRequested(true); float LY = 0.f, LP = 0.f; FParse::Value(FCommandLine::Get(), TEXT("ContactHeliLookYaw="), LY); FParse::Value(FCommandLine::Get(), TEXT("ContactHeliLookPitch="), LP); It->AddHeliLook(LY, LP); }   // development: start the engine for a screenshot, looking out of the side
			return;
		}
		UE_LOG(LogContact, Warning, TEXT("CONTACT: -ContactEnterVehicle: no vehicle '%s' in this level"), *Slug);
	}), Delay, false);
}

// -ContactBreachHouse [-ContactBreachNow]: stand inside the nearest house and look at an exterior wall.
// With ContactBreachNow a blast opens that wall a few seconds later so a screenshot can show the interior after the breach.
void AContactPlayerController::BreachHouseFromCommandLine()
{
	if (!IsLocalController() || !FParse::Param(FCommandLine::Get(), TEXT("ContactBreachHouse"))) { return; }
	FTimerHandle H;
	GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		APawn* Me = GetPawn();
		UWorld* World = GetWorld();
		if (!Me || !World) { return; }
		AContactProcBuilding* House = nullptr;
		float Best = 1.e12f;
		for (TActorIterator<AContactProcBuilding> It(World); It; ++It)
		{
			const float D = FVector::DistSquared(It->GetActorLocation(), FVector(4200.f, -3600.f, 0.f));
			if (D < Best) { Best = D; House = *It; }
		}
		if (!House) { UE_LOG(LogContact, Warning, TEXT("CONTACT: -ContactBreachHouse: no house")); return; }
		if (ContactUI::IsDeployOpen()) { ContactUI::CloseDeploy(this); }
		if (ContactUI::IsPauseOpen()) { ContactUI::ClosePause(this); }
		if (ContactUI::IsMapOpen()) { ContactUI::CloseMap(this); }
		if (ContactUI::IsMapVoteOpen()) { ContactUI::CloseMapVote(this); }
		OnAimStarted();
		FVector Look = House->GetActorForwardVector();
		Look.Z = 0.f;
		if (!Look.Normalize()) { Look = FVector::ForwardVector; }
		FVector Inside = House->GetActorLocation() + FVector(0.f, 0.f, 140.f) - Look * 40.f;
		FRotator Face = Look.Rotation();
		Me->SetActorLocationAndRotation(Inside, Face, false, nullptr, ETeleportType::TeleportPhysics);
		SetControlRotation(FRotator(-4.f, Face.Yaw, 0.f));
		if (UPointLightComponent* Fill = NewObject<UPointLightComponent>(Me))
		{
			Fill->SetupAttachment(Me->GetRootComponent());
			Fill->SetRelativeLocation(FVector(40.f, 0.f, 70.f));
			Fill->SetIntensityUnits(ELightUnits::Candelas);
			Fill->SetIntensity(900.f);
			Fill->SetAttenuationRadius(2200.f);
			Fill->SetCastShadows(false);
			Fill->RegisterComponent();
		}

		int32 Exterior = 0, Partitions = 0;
		for (TActorIterator<AContactDestructible> It(World); It; ++It)
		{
			if (!House->OwnsWallPanel(*It) && It->GetOwner() != House) { continue; }
			if (It->CellCm.Y >= 18.f) { ++Exterior; } else { ++Partitions; }
		}
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactBreachTrace), true, Me);
		FVector TraceStart = Inside + FVector(0.f, 0.f, 30.f);
		bool bHit = World->LineTraceSingleByChannel(Hit, TraceStart, TraceStart + Look * 900.f, ECC_Visibility, Q);
		AContactDestructible* Wall = bHit ? Cast<AContactDestructible>(Hit.GetActor()) : nullptr;
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachPartition")))
		{
			AContactDestructible* Partition = nullptr;
			float BestPart = 1.e12f;
			for (TActorIterator<AContactDestructible> It(World); It; ++It)
			{
				if (!House->OwnsWallPanel(*It) && It->GetOwner() != House) { continue; }
				if (It->CellCm.Y >= 18.f) { continue; }
				const float D = FVector::DistSquared(It->GetActorLocation(), House->GetActorLocation());
				if (D < BestPart) { BestPart = D; Partition = *It; }
			}
			if (Partition)
			{
				const FVector FaceN = Partition->GetActorTransform().GetUnitAxis(EAxis::Y);
				Inside = Partition->GetActorLocation() - FaceN * 140.f + FVector(0.f, 0.f, 40.f);
				Look = FaceN;
				Look.Z = 0.f;
				Look.Normalize();
				Face = Look.Rotation();
				Me->SetActorLocationAndRotation(Inside, Face, false, nullptr, ETeleportType::TeleportPhysics);
				SetControlRotation(FRotator(-4.f, Face.Yaw, 0.f));
				TraceStart = Inside + FVector(0.f, 0.f, 30.f);
				bHit = World->LineTraceSingleByChannel(Hit, TraceStart, TraceStart + Look * 400.f, ECC_Visibility, Q);
				Wall = bHit ? Cast<AContactDestructible>(Hit.GetActor()) : Partition;
				UE_LOG(LogContact, Display, TEXT("CONTACT partition target %s hit %s"), *Partition->GetName(), bHit && Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("none"));
			}
		}
		if (Wall)
		{
			// Stand close enough to the struck wall that the interior plaster fills the screenshot.
			FVector Away = -Look;
			Away.Z = 0.f;
			Inside = Hit.ImpactPoint + Away * 115.f;
			Inside.Z = House->GetActorLocation().Z + 155.f;
			Face = Look.Rotation();
			Me->SetActorLocationAndRotation(Inside, Face, false, nullptr, ETeleportType::TeleportPhysics);
			SetControlRotation(FRotator(-6.f, Face.Yaw, 0.f));
			// Keep the screenshot on the same interior face. A blast beside the pawn otherwise shoves the view off the wall.
			const FVector HoldAt = Inside;
			const FRotator HoldLook(-6.f, Face.Yaw, 0.f);
			FTimerHandle Hold;
			GetWorldTimerManager().SetTimer(Hold, FTimerDelegate::CreateWeakLambda(this, [this, HoldAt, HoldLook]()
			{
				if (APawn* Held = GetPawn())
				{
					Held->SetActorLocationAndRotation(HoldAt, HoldLook, false, nullptr, ETeleportType::TeleportPhysics);
					SetControlRotation(HoldLook);
				}
			}), 0.05f, true);
		}
		if (UProceduralMeshComponent* Liner = House->FindComponentByClass<UProceduralMeshComponent>())
		{
			TArray<UProceduralMeshComponent*> Meshes;
			House->GetComponents<UProceduralMeshComponent>(Meshes);
			for (UProceduralMeshComponent* M : Meshes)
			{
				if (M && M->GetName().Contains(TEXT("InteriorLiner")))
				{
					UE_LOG(LogContact, Display, TEXT("CONTACT liner vis %d hidden %d mat %s tris %d"),
						M->IsVisible() ? 1 : 0, M->bHiddenInGame ? 1 : 0,
						*GetNameSafe(M->GetMaterial(0)), House->GetInteriorLinerTriangleCount());
					M->SetVisibility(true);
				}
			}
		}
		UE_LOG(LogContact, Display, TEXT("CONTACT: house %s at %s interior liner %d tris, %d exterior panels, %d partitions; look-trace hit %s (%s) at %.0f cm owner %s owns %d hitLoc %s pawn %s"),
			*House->GetName(), *House->GetActorLocation().ToCompactString(),
			House->GetInteriorLinerTriangleCount(), Exterior, Partitions,
			bHit && Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("nothing"),
			bHit && Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("-"),
			bHit ? Hit.Distance : -1.f,
			Wall && Wall->GetOwner() ? *Wall->GetOwner()->GetName() : TEXT("none"),
			Wall && House->OwnsWallPanel(Wall) ? 1 : 0,
			bHit ? *Hit.ImpactPoint.ToCompactString() : TEXT("-"),
			*Me->GetActorLocation().ToCompactString());
		{
			TArray<AContactDestructible*> Panels;
			for (TActorIterator<AContactDestructible> It(World); It; ++It)
			{
				if (!House->OwnsWallPanel(*It) && It->GetOwner() != House) { continue; }
				if (It->CellCm.Y >= 18.f) { Panels.Add(*It); }
			}
			int32 NearHouse = 0, FarHouse = 0, Stacked = 0;
			const FVector HouseLoc = House->GetActorLocation();
			UE_LOG(LogContact, Display, TEXT("CONTACT house full loc %s"), *HouseLoc.ToString());
			for (AContactDestructible* Panel : Panels)
			{
				if (!Panel) { continue; }
				float Nearest = 1.e9f;
				FString NearName = TEXT("-");
				int32 NearCount = 0;
				for (AContactDestructible* Other : Panels)
				{
					if (!Other || Other == Panel) { continue; }
					const float Dist = FVector::Dist(Other->GetActorLocation(), Panel->GetActorLocation());
					if (Dist < Nearest) { Nearest = Dist; NearName = Other->GetName(); }
					if (Dist < 80.f) { ++NearCount; }
				}
				const float FromHouse = FVector::Dist2D(Panel->GetActorLocation(), HouseLoc);
				if (FromHouse < 1200.f) { ++NearHouse; } else { ++FarHouse; }
				if (NearCount > 0) { ++Stacked; }
				UE_LOG(LogContact, Display, TEXT("CONTACT wallpanel %s loc %s fromHouse %.0f size %.0fx%.0fx%.0f grid %dx%d alive %d nearest %s %.1f cm stack %d owner %s"),
					*Panel->GetName(), *Panel->GetActorLocation().ToCompactString(), FromHouse,
					Panel->Grid.X * Panel->CellCm.X, Panel->CellCm.Y, Panel->Grid.Z * Panel->CellCm.Z,
					Panel->Grid.X, Panel->Grid.Z, Panel->GetAliveCount(),
					*NearName, Nearest, NearCount, Panel->GetOwner() ? *Panel->GetOwner()->GetName() : TEXT("none"));
			}
			UE_LOG(LogContact, Display, TEXT("CONTACT wallpanel summary nearHouse %d farHouse %d stacked %d of %d"), NearHouse, FarHouse, Stacked, Panels.Num());
		}

		if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachNow")) && Wall)
		{
			const FVector HitPt = Hit.ImpactPoint;
			FTimerHandle Blast;
			GetWorldTimerManager().SetTimer(Blast, FTimerDelegate::CreateWeakLambda(this, [this, House, Wall, HitPt]()
			{
				if (!House || !Wall) { return; }
				const int32 AliveBefore = Wall->GetAliveCount();
				const int32 LinerBefore = House->GetInteriorLinerTriangleCount();
				const int32 Lost = Wall->ApplyBlast(HitPt, 180.f, 1.6f * 4.184e6f);
				House->RefreshInteriorLiner();
				int32 MidAlive = 0, MidTotal = 0;
				for (int32 Z = 0; Z < Wall->Grid.Z; ++Z) { for (int32 X = 0; X < Wall->Grid.X; ++X) { ++MidTotal; MidAlive += Wall->IsCellAlive(X, 0, Z) ? 1 : 0; } }
				UE_LOG(LogContact, Display, TEXT("CONTACT: house breach lost %d cells (%d left of %d); liner %d -> %d; wall thick %.1f owner %s mid-alive %d/%d"),
					Lost, Wall->GetAliveCount(), AliveBefore, LinerBefore, House->GetInteriorLinerTriangleCount(),
					Wall->CellCm.Y, Wall->GetOwner() ? *Wall->GetOwner()->GetName() : TEXT("none"), MidAlive, MidTotal);
			}), 5.0f, false);
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactBreachShots")) && Wall)
		{
			const int32 AliveBefore = Wall->GetAliveCount();
			const int32 LinerBefore = House->GetInteriorLinerTriangleCount();
			FTimerHandle Shots;
			GetWorldTimerManager().SetTimer(Shots, FTimerDelegate::CreateWeakLambda(this, [this, House, Wall, AliveBefore, LinerBefore]()
			{
				OnAimStarted();
				OnFire();
				if (House && Wall)
				{
					UE_LOG(LogContact, Display, TEXT("CONTACT: house rifle alive %d/%d liner %d (was %d/%d)"),
						Wall->GetAliveCount(), AliveBefore, House->GetInteriorLinerTriangleCount(), AliveBefore, LinerBefore);
				}
			}), 0.08f, true, 0.4f);
		}
	}), 2.5f, false);
}

