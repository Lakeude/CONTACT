// CONTACT - ContactSystems: server administration.
//
// A line-based TCP console for the operator: connect, send "AUTH <token>", then commands (status, players, say, kick, ban, unban, bans, help).
// Replies are one JSON object per line. Off unless a token is configured (-ContactAdminToken=...). Binds to localhost unless
// -ContactAdminBind=<ip> is given. Five failed authentications drop the connection. The token travels in clear text: put it behind
// an SSH tunnel or VPN; TLS is not implemented.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "ContactAdmin.generated.h"

class FSocket;

namespace ContactAdmin
{
	/** Ban list (player names for now; account ids once an identity provider exists). Persisted in Saved/Contact/bans.txt. */
	CONTACTSYSTEMS_API bool IsBanned(const FString& PlayerName);
	CONTACTSYSTEMS_API void Ban(const FString& PlayerName);
	CONTACTSYSTEMS_API bool Unban(const FString& PlayerName);
	CONTACTSYSTEMS_API TArray<FString> GetBans();
	CONTACTSYSTEMS_API void ResetBansForTests();

	/** Runs one operator command against a world and returns the JSON reply. */
	CONTACTSYSTEMS_API FString Execute(UWorld* World, const FString& CommandLine);
}

class CONTACTSYSTEMS_API FContactAdminServer
{
public:
	~FContactAdminServer() { Stop(); }
	bool Start(int32 Port, const FString& Token, const FString& BindAddress = TEXT("127.0.0.1"));
	void Stop();
	bool IsRunning() const { return Listener != nullptr; }
	int32 GetPort() const { return BoundPort; }
	/** Accept, authenticate and answer (game thread). */
	void Tick(UWorld* World);

private:
	struct FClient { FSocket* Socket = nullptr; FString Pending; bool bAuthed = false; int32 Failures = 0; };
	FSocket* Listener = nullptr;
	int32 BoundPort = 0;
	FString Token;
	TArray<FClient> Clients;
};

UCLASS()
class CONTACTSYSTEMS_API UContactAdminSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return Server.IsRunning(); }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UContactAdminSubsystem, STATGROUP_Tickables); }

private:
	FContactAdminServer Server;
};
