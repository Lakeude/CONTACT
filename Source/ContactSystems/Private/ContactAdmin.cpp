// CONTACT - ContactSystems: server admin

#include "ContactAdmin.h"
#include "ContactParticipation.h"
#include "ContactLog.h"
#include "Common/TcpSocketBuilder.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

namespace
{
	TSet<FString>& BanSet()
	{
		static TSet<FString> Bans;
		static bool bLoaded = false;
		if (!bLoaded)
		{
			bLoaded = true;
			FString Text;
			if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectSavedDir() / TEXT("Contact/bans.txt"))))
			{
				TArray<FString> Lines;
				Text.ParseIntoArrayLines(Lines);
				for (const FString& L : Lines) { if (!L.IsEmpty()) { Bans.Add(L.ToLower()); } }
			}
		}
		return Bans;
	}
	void SaveBans()
	{
		FString Text;
		for (const FString& B : BanSet()) { Text += B + LINE_TERMINATOR; }
		FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("Contact/bans.txt")));
	}

	FString ToJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, W);
		return Out;
	}

	FString Reply(bool bOk, const FString& Message, TSharedPtr<FJsonObject> Data = nullptr)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetBoolField(TEXT("ok"), bOk);
		O->SetStringField(TEXT("message"), Message);
		if (Data.IsValid()) { O->SetObjectField(TEXT("data"), Data); }
		return ToJson(O);
	}

	APlayerController* FindPlayer(UWorld* World, const FString& NameOrIndex)
	{
		int32 Index = INDEX_NONE;
		const bool bNumeric = NameOrIndex.IsNumeric();
		if (bNumeric) { Index = FCString::Atoi(*NameOrIndex); }
		int32 I = 0;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It, ++I)
		{
			APlayerController* PC = It->Get();
			if (!PC) { continue; }
			if (bNumeric ? (I == Index) : (PC->PlayerState && PC->PlayerState->GetPlayerName().Equals(NameOrIndex, ESearchCase::IgnoreCase))) { return PC; }
		}
		return nullptr;
	}
}

namespace ContactAdmin
{
	bool IsBanned(const FString& PlayerName) { return BanSet().Contains(PlayerName.ToLower()); }
	void Ban(const FString& PlayerName) { BanSet().Add(PlayerName.ToLower()); SaveBans(); }
	bool Unban(const FString& PlayerName) { const bool b = BanSet().Remove(PlayerName.ToLower()) > 0; SaveBans(); return b; }
	TArray<FString> GetBans() { return BanSet().Array(); }
	void ResetBansForTests() { BanSet().Empty(); SaveBans(); }

	FString Execute(UWorld* World, const FString& Line)
	{
		TArray<FString> Parts;
		Line.TrimStartAndEnd().ParseIntoArray(Parts, TEXT(" "), true);
		if (Parts.Num() == 0) { return Reply(false, TEXT("empty command")); }
		const FString Cmd = Parts[0].ToLower();
		auto Rest = [&Parts](int32 From) { FString S; for (int32 i = From; i < Parts.Num(); ++i) { S += (i > From ? TEXT(" ") : TEXT("")) + Parts[i]; } return S; };

		if (Cmd == TEXT("help"))
		{
			return Reply(true, TEXT("status | players | say <text> | kick <name|index> [reason] | ban <name> | unban <name> | bans | help"));
		}
		if (!World) { return Reply(false, TEXT("no world")); }

		if (Cmd == TEXT("status"))
		{
			const UContactParticipationSubsystem* Guard = UContactParticipationSubsystem::Get(World);
			const FContactPopulationReport R = Guard ? const_cast<UContactParticipationSubsystem*>(Guard)->Audit(false) : FContactPopulationReport();
			TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>();
			D->SetStringField(TEXT("map"), World->GetMapName());
			D->SetNumberField(TEXT("uptime_s"), World->GetTimeSeconds());
			D->SetNumberField(TEXT("humans"), R.HumanPlayerStates);
			D->SetNumberField(TEXT("combatants"), R.CombatantPawns);
			D->SetNumberField(TEXT("ai_violations"), R.TotalViolations());
			D->SetBoolField(TEXT("population_clean"), R.IsClean());
			D->SetNumberField(TEXT("tick_ms"), World->GetDeltaSeconds() * 1000.0);
			return Reply(true, TEXT("status"), D);
		}
		if (Cmd == TEXT("players"))
		{
			TArray<TSharedPtr<FJsonValue>> Arr;
			int32 I = 0;
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It, ++I)
			{
				const APlayerController* PC = It->Get();
				if (!PC) { continue; }
				TSharedPtr<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetNumberField(TEXT("index"), I);
				P->SetStringField(TEXT("name"), PC->PlayerState ? PC->PlayerState->GetPlayerName() : TEXT("?"));
				P->SetNumberField(TEXT("ping_ms"), PC->PlayerState ? PC->PlayerState->GetPingInMilliseconds() : 0.0);
				Arr.Add(MakeShared<FJsonValueObject>(P));
			}
			TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>();
			D->SetArrayField(TEXT("players"), Arr);
			return Reply(true, FString::Printf(TEXT("%d players"), Arr.Num()), D);
		}
		if (Cmd == TEXT("say"))
		{
			const FString Text = Rest(1);
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				if (APlayerController* PC = It->Get()) { PC->ClientMessage(FString::Printf(TEXT("[ADMIN] %s"), *Text)); }
			}
			UE_LOG(LogContact, Display, TEXT("[ADMIN] say: %s"), *Text);
			return Reply(true, TEXT("sent"));
		}
		if (Cmd == TEXT("kick") && Parts.Num() >= 2)
		{
			APlayerController* PC = FindPlayer(World, Parts[1]);
			if (!PC) { return Reply(false, TEXT("no such player")); }
			const FString Reason = Parts.Num() > 2 ? Rest(2) : TEXT("Kicked by an administrator");
			AGameModeBase* GM = World->GetAuthGameMode();
			if (GM && GM->GameSession) { GM->GameSession->KickPlayer(PC, FText::FromString(Reason)); }
			else { PC->Destroy(); }
			UE_LOG(LogContact, Display, TEXT("[ADMIN] kicked %s (%s)"), *Parts[1], *Reason);
			return Reply(true, TEXT("kicked"));
		}
		if (Cmd == TEXT("ban") && Parts.Num() >= 2)
		{
			Ban(Parts[1]);
			if (APlayerController* PC = FindPlayer(World, Parts[1]))
			{
				AGameModeBase* GM = World->GetAuthGameMode();
				if (GM && GM->GameSession) { GM->GameSession->KickPlayer(PC, FText::FromString(TEXT("Banned"))); } else { PC->Destroy(); }
			}
			return Reply(true, TEXT("banned"));
		}
		if (Cmd == TEXT("unban") && Parts.Num() >= 2) { return Reply(Unban(Parts[1]), TEXT("unban")); }
		if (Cmd == TEXT("bans"))
		{
			TArray<TSharedPtr<FJsonValue>> Arr;
			for (const FString& B : GetBans()) { Arr.Add(MakeShared<FJsonValueString>(B)); }
			TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>();
			D->SetArrayField(TEXT("bans"), Arr);
			return Reply(true, TEXT("bans"), D);
		}
		return Reply(false, TEXT("unknown command; try help"));
	}
}

// ---------------------------------------------------------------------------------------------------------------------

bool FContactAdminServer::Start(int32 Port, const FString& InToken, const FString& BindAddress)
{
	if (Listener || InToken.IsEmpty())
	{
		return false; // never run an unauthenticated admin console
	}
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets) { return false; }
	FIPv4Address Addr;
	if (!FIPv4Address::Parse(BindAddress, Addr)) { return false; }
	Listener = FTcpSocketBuilder(TEXT("ContactAdmin")).AsNonBlocking().AsReusable().BoundToAddress(Addr).BoundToPort(Port).Listening(8).Build();
	if (!Listener) { return false; }
	TSharedRef<FInternetAddr> Local = Sockets->CreateInternetAddr();
	Listener->GetAddress(*Local);
	BoundPort = Local->GetPort();
	Token = InToken;
	UE_LOG(LogContact, Display, TEXT("Admin console listening on %s:%d"), *BindAddress, BoundPort);
	return true;
}

void FContactAdminServer::Stop()
{
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	for (FClient& C : Clients) { if (C.Socket) { C.Socket->Close(); if (Sockets) { Sockets->DestroySocket(C.Socket); } } }
	Clients.Reset();
	if (Listener) { Listener->Close(); if (Sockets) { Sockets->DestroySocket(Listener); } Listener = nullptr; }
}

void FContactAdminServer::Tick(UWorld* World)
{
	if (!Listener) { return; }
	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	bool bPending = false;
	while (Listener->HasPendingConnection(bPending) && bPending)
	{
		FSocket* S = Listener->Accept(TEXT("ContactAdminClient"));
		if (!S) { break; }
		S->SetNonBlocking(true);
		FClient C; C.Socket = S;
		Clients.Add(C);
	}
	for (int32 i = Clients.Num() - 1; i >= 0; --i)
	{
		FClient& C = Clients[i];
		uint32 Size = 0;
		bool bDrop = false;
		while (C.Socket->HasPendingData(Size) && Size > 0)
		{
			TArray<uint8> Buf; Buf.SetNumUninitialized(FMath::Min<uint32>(Size, 4096));
			int32 Read = 0;
			if (!C.Socket->Recv(Buf.GetData(), Buf.Num(), Read) || Read <= 0) { bDrop = true; break; }
			C.Pending += FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Buf.GetData()), Read));
			if (C.Pending.Len() > 8192) { bDrop = true; break; } // no unbounded lines
		}
		int32 NewLine;
		while (!bDrop && C.Pending.FindChar(TEXT('\n'), NewLine))
		{
			const FString Line = C.Pending.Left(NewLine).TrimStartAndEnd();
			C.Pending.RightChopInline(NewLine + 1);
			FString Out;
			if (!C.bAuthed)
			{
				if (Line.StartsWith(TEXT("AUTH ")) && Line.Mid(5) == Token) { C.bAuthed = true; Out = Reply(true, TEXT("authenticated")); }
				else { ++C.Failures; Out = Reply(false, TEXT("denied")); if (C.Failures >= 5) { bDrop = true; } }
			}
			else
			{
				Out = ContactAdmin::Execute(World, Line);
			}
			const FTCHARToUTF8 Utf8(*(Out + TEXT("\n")));
			int32 Sent = 0;
			C.Socket->Send(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length(), Sent);
		}
		ESocketConnectionState State = C.Socket->GetConnectionState();
		if (bDrop || State == SCS_ConnectionError)
		{
			C.Socket->Close();
			if (Sockets) { Sockets->DestroySocket(C.Socket); }
			Clients.RemoveAt(i);
		}
	}
}

void UContactAdminSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FString Token;
	if (!FParse::Value(FCommandLine::Get(), TEXT("-ContactAdminToken="), Token) || Token.IsEmpty())
	{
		return; // off by default
	}
	int32 Port = 7790;
	FParse::Value(FCommandLine::Get(), TEXT("-ContactAdminPort="), Port);
	FString Bind = TEXT("127.0.0.1");
	FParse::Value(FCommandLine::Get(), TEXT("-ContactAdminBind="), Bind);
	Server.Start(Port, Token, Bind);
}

void UContactAdminSubsystem::Deinitialize()
{
	Server.Stop();
	Super::Deinitialize();
}

void UContactAdminSubsystem::Tick(float DeltaTime)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		Server.Tick(GI->GetWorld());
	}
}
