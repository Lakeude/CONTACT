// CONTACT - ContactSystems: replay

#include "ContactReplay.h"
#include "ContactLog.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void UContactReplaySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FString Name;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactRecordReplay="), Name) && !Name.IsEmpty())
	{
		PendingAutoStart = Name;
		PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UContactReplaySubsystem::OnPostLoadMap);
	}
}

void UContactReplaySubsystem::OnPostLoadMap(UWorld* World)
{
	if (!PendingAutoStart.IsEmpty() && World && World->IsGameWorld() && World->GetNetMode() != NM_Client)
	{
		const FString Name = PendingAutoStart;
		PendingAutoStart.Empty();
		StartRecording(Name);
	}
}

bool UContactReplaySubsystem::StartRecording(const FString& Name, const FString& FriendlyName)
{
	UGameInstance* GI = GetGameInstance();
	if (!GI || bRecording)
	{
		return false;
	}
	GI->StartRecordingReplay(Name, FriendlyName.IsEmpty() ? Name : FriendlyName);
	bRecording = true;
	CurrentName = Name;
	UE_LOG(LogContact, Display, TEXT("Replay recording started: %s"), *Name);
	return true;
}

void UContactReplaySubsystem::StopRecording()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (bRecording)
		{
			GI->StopRecordingReplay();
			UE_LOG(LogContact, Display, TEXT("Replay recording stopped: %s"), *CurrentName);
		}
	}
	bRecording = false;
}

TArray<UContactReplaySubsystem::FReplayInfo> UContactReplaySubsystem::ListReplays()
{
	TArray<FReplayInfo> Out;
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Demos");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.replay")), true, false);
	for (const FString& F : Files)
	{
		const FString Full = Dir / F;
		FReplayInfo I;
		I.Name = FPaths::GetBaseFilename(F);
		I.Time = IFileManager::Get().GetTimeStamp(*Full);
		I.SizeBytes = IFileManager::Get().FileSize(*Full);
		Out.Add(I);
	}
	Out.Sort([](const FReplayInfo& A, const FReplayInfo& B) { return A.Time > B.Time; });
	return Out;
}

bool UContactReplaySubsystem::DeleteReplay(const FString& Name)
{
	// Only a plain file name: never a path (the name comes from a list on disk, but be strict about what is deleted).
	if (Name.IsEmpty() || Name.Contains(TEXT("/")) || Name.Contains(TEXT("\\")) || Name.Contains(TEXT(".."))) { return false; }
	return IFileManager::Get().Delete(*(FPaths::ProjectSavedDir() / TEXT("Demos") / (Name + TEXT(".replay"))), false, true, true);
}

bool UContactReplaySubsystem::IsWatchingReplay(const UWorld* World)
{
	return World && World->GetDemoNetDriver() && World->GetDemoNetDriver()->IsPlaying();
}

bool UContactReplaySubsystem::PlayReplay(const FString& Name)
{
	UGameInstance* GI = GetGameInstance();
	return GI && GI->PlayReplay(Name);
}
