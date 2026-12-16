// CONTACT - ContactSystems: match replays (server-side) built on the engine's replay system (DemoNetDriver).
//
// A recording captures everything the server replicates, so any viewpoint can be replayed later. Start it with
//   -ContactRecordReplay=<name>          (dedicated server / standalone)
// or call UContactReplaySubsystem::StartRecording. The per-player deterministic input layer is FContactInputRecording (ContactBody).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ContactReplay.generated.h"

class UWorld;

UCLASS()
class CONTACTSYSTEMS_API UContactReplaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	bool StartRecording(const FString& Name, const FString& FriendlyName = FString());
	void StopRecording();
	bool PlayReplay(const FString& Name);
	bool IsRecording() const { return bRecording; }
	FString GetCurrentName() const { return CurrentName; }

	/** A replay file on disk (Saved/Demos/<Name>.replay), newest first from ListReplays. */
	struct FReplayInfo { FString Name; FDateTime Time; int64 SizeBytes = 0; };
	static TArray<FReplayInfo> ListReplays();
	/** Delete one saved replay by name. */
	static bool DeleteReplay(const FString& Name);
	/** True while this world is a replay being watched (not a live match). */
	static bool IsWatchingReplay(const UWorld* World);

private:
	void OnPostLoadMap(UWorld* World);
	FString PendingAutoStart;
	FString CurrentName;
	bool bRecording = false;
	FDelegateHandle PostLoadHandle;
};
