// CONTACT - CoreGame: main menu, settings and pause menu (Slate, built in code).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "ContactMenu.generated.h"

class SWidget;
class ACameraActor;
class AContactVehicle;   // at global scope: declaring it inside namespace ContactUI below would make a second, unrelated type

namespace ContactUI
{
	/** The settings page. OnBack is called when the player leaves it (settings are saved first). */
	CONTACT_API TSharedRef<SWidget> MakeSettingsPanel(TFunction<void()> OnBack);
}

/** Game mode of the menu level: nobody spawns, nobody can be hurt. */
UCLASS()
class CONTACT_API AContactMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AContactMenuGameMode();
};

/** Shows the main menu over a slowly orbiting camera. */
UCLASS()
class CONTACT_API AContactMenuController : public APlayerController
{
	GENERATED_BODY()
public:
	AContactMenuController();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void ShowMain();
	void ShowSettings();
	enum class EMenuPage : uint8 { Play, Join, Replays, Settings };
	void ShowPage(EMenuPage NewPage);
	void Travel(const FString& MapOptions);
	void JoinAddress(const FString& Address);
	/** Opens a map path with the chosen country (and as a listen server when "Host" is ticked). MapVote asks players to pick the map in-match. */
	void PlayMap(const FString& MapPath, bool bMapVote = false);
	/** Host: enter a match lobby (map vote then deploy). */
	void HostMatch();
	/** The Training Range: always solo and offline. */
	void PlayTraining();
	bool bHostNext = true;
	EMenuPage Page = EMenuPage::Play;

private:
	void Clear();
	void BuildShell();
	TSharedRef<SWidget> MakePlayPage();
	TSharedRef<SWidget> MakeJoinPage();
	TSharedRef<SWidget> MakeReplaysPage();
	TSharedPtr<SWidget> Root;
	TSharedPtr<class SBox> PageHolder;
	UPROPERTY() TObjectPtr<ACameraActor> OrbitCamera;
	float Angle = 0.f;
	FVector OrbitCenter = FVector::ZeroVector;
	FString JoinText = TEXT("127.0.0.1:7777");
};

/** In-game pause overlay (Esc). The game keeps running: this is a multiplayer game. */
namespace ContactUI
{
	CONTACT_API void TogglePause(APlayerController* PC);
	CONTACT_API bool IsPauseOpen();
	CONTACT_API void ClosePause(APlayerController* PC);
	/** Minimal in-game readout: ammunition, stance, and a red-dot reticle while sighted. Call from a local controller. */
	CONTACT_API void ShowHud(APlayerController* PC);
	/** F near a vehicle: Get in / Take Build / Take Ammo. Nothing changes on Discord-style; this is an in-game slate menu. */
	CONTACT_API void OpenVehicleMenu(APlayerController* PC, AContactVehicle* Vehicle);
	CONTACT_API void CloseVehicleMenu(APlayerController* PC);
	CONTACT_API bool IsVehicleMenuOpen();
	CONTACT_API void HideHud();

	/** The role / loadout / squad screen (L). Esc closes it. Opens automatically once a match is ready. */
	CONTACT_API void ToggleDeploy(APlayerController* PC);
	CONTACT_API bool IsDeployOpen();
	CONTACT_API void CloseDeploy(APlayerController* PC);

	/** Pre-match map ballot. Opens automatically when the server starts a vote. */
	CONTACT_API void ShowMapVote(APlayerController* PC);
	CONTACT_API bool IsMapVoteOpen();
	CONTACT_API void CloseMapVote(APlayerController* PC);

	/** Tactical map (M): click to place a mark teammates on your side can see. Esc closes it. */
	CONTACT_API void ToggleMap(APlayerController* PC);
	CONTACT_API bool IsMapOpen();
	CONTACT_API void CloseMap(APlayerController* PC);
}

enum class EContactRole : uint8;
namespace ContactUI
{
	/** The list of role cards (in-match deploy screen). */
	TSharedRef<SWidget> MakeRoleList(TFunction<EContactRole()> Current, TFunction<bool(EContactRole, FString*)> Allowed, TFunction<void(EContactRole)> OnPick, TFunction<EContactRole()> Viewed);
	/** What a role carries: weapons, gear, mass, protection. */
	TSharedRef<SWidget> MakeKitDetail(EContactRole Role);
}
