// CONTACT - CoreGame

#include "ContactGameMode.h"
#include "ContactGameState.h"
#include "ContactPlayerController.h"
#include "ContactTestRange.h"
#include "ContactTrainingRange.h"
#include "ContactCharacter.h"
#include "ContactSoldier.h"
#include "ContactMedical.h"
#include "ContactAdmin.h"
#include "ContactTerrain.h"
#include "ContactWeather.h"
#include "ContactVehicle.h"
#include "ContactDestruction.h"
#include "ContactCloth.h"
#include "ContactModelProp.h"
#include "ContactMapScenery.h"
#include "ContactFactions.h"
#include "ContactRoles.h"
#include "ContactReplayController.h"
#include "ContactUserSettings.h"
#include "ContactParticipation.h"
#include "ContactLog.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "ContactObjectives.h"
#include "ContactLogistics.h"
#include "ContactGameState.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

static TAutoConsoleVariable<float> CVarContactRespawnSeconds(TEXT("contact.respawn_seconds"), 10.f, TEXT("Seconds a dead player lies there before a new soldier is started for them. 0 turns respawning off (the player stays dead)."), ECVF_Default);

float AContactGameMode::GetRespawnSeconds()
{
	return CVarContactRespawnSeconds.GetValueOnGameThread();
}

float AContactGameMode::GetRespawnSecondsFor(const UWorld* World)
{
	const float Usual = GetRespawnSeconds();
	return AContactTrainingRange::Find(World) ? FMath::Min(Usual, AContactTrainingRange::RespawnSeconds) : Usual;   // 0 (off) stays off
}

AContactGameMode::AContactGameMode()
{
	DefaultPawnClass = AContactSoldier::StaticClass();
	PlayerControllerClass = AContactPlayerController::StaticClass();
	GameStateClass = AContactGameState::StaticClass();
	ReplaySpectatorPlayerControllerClass = AContactReplayController::StaticClass();   // a recorded match is watched through the replay viewer
}

void AContactGameMode::RejectBotRequest(const TCHAR* Source, const FString& Key)
{
	++RejectedBotRequests;
	UE_LOG(LogContactParticipation, Error,
		TEXT("Request for AI participants (%s '%s') REJECTED: CONTACT has a zero-bot architecture. Empty slots stay empty."), Source, *Key);
}

void AContactGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	// Every new deploy starts with intact ground (blast craters from the last session do not carry over).
	ContactTerrain::ClearCraters();

	FString OffendingKey;
	if (ContactParticipation::OptionsRequestBots(Options, &OffendingKey))
	{
		RejectBotRequest(TEXT("URL option"), OffendingKey);
	}
	int32 Ignored = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("NumBots="), Ignored) || FParse::Param(FCommandLine::Get(), TEXT("Bots")))
	{
		RejectBotRequest(TEXT("command line"), TEXT("NumBots/Bots"));
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bool bHasRange = false;
	for (TActorIterator<AContactTestRange> It(World); It; ++It)
	{
		bHasRange = true;
		break;
	}
	for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It)
	{
		bHasRange = true; // a streamed wilderness replaces the flat range
		break;
	}
	if (!bHasRange && bAutoSpawnTestRangeIfMissing && !UGameplayStatics::HasOption(Options, TEXT("NoRange")))
	{
		UE_LOG(LogContact, Log, TEXT("No test range in level; spawning one."));
		World->SpawnActor<AContactTestRange>(FVector::ZeroVector, FRotator::ZeroRotator);
	}

	EnsurePlayerStarts();
	SpawnShowcase();
	bMapVoteRequested = UGameplayStatics::HasOption(Options, TEXT("MapVote"))
		|| FParse::Param(FCommandLine::Get(), TEXT("ContactMapVote"));
}

void AContactGameMode::EnsurePlayerStarts()
{
	UWorld* World = GetWorld();
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		return; // the level provides its own
	}
	if (const AContactMapScenery* Scenery = AContactMapScenery::Find(World))
	{
		// A scenery map has two start areas, one per bloc. Every start is tagged with its side so ChoosePlayerStart can pick by faction.
		for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It) { It->BuildAround(FVector::ZeroVector, 60000.f, true); break; }
		for (int32 Side = 0; Side < 2; ++Side)
		{
			// On a massive map the bases are kilometres from the origin: the ground under each one has to exist (with collision) before anybody is put on it.
			const TArray<FTransform> Starts = ContactMaps::StartsFor(Scenery->Layout, Side);
			if (ContactMaps::GetLayout(Scenery->Layout).bMassive && Starts.Num() > 0)
			{
				for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It) { It->BuildAround(Starts[0].GetLocation(), 20000.f, true); break; }
			}
			for (const FTransform& T : Starts)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				if (APlayerStart* S = World->SpawnActor<APlayerStart>(T.GetLocation(), T.Rotator(), Params)) { S->PlayerStartTag = FName(*FString::Printf(TEXT("Side%d"), Side)); }
			}
		}
		return;
	}
	for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It)
	{
		It->BuildAround(FVector::ZeroVector, 60000.f, true);
		for (const FTransform& T : It->GetSpawnTransforms())
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->SpawnActor<APlayerStart>(T.GetLocation(), T.Rotator(), Params);
		}
		return;
	}
	for (TActorIterator<AContactTestRange> It(World); It; ++It)
	{
		for (const FTransform& T : AContactTestRange::GetSpawnTransforms(It->GetActorTransform()))
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->SpawnActor<APlayerStart>(T.GetLocation(), T.Rotator(), Params);
		}
		return;
	}
}

void AContactGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty() && ContactAdmin::IsBanned(UGameplayStatics::ParseOption(Options, TEXT("Name"))))
	{
		ErrorMessage = TEXT("You are banned from this server.");
	}
}


// A truck to drive, a wall to blow up and a flag in the wind, placed on open ground near where players start.
void AContactGameMode::SpawnShowcase()
{
	UWorld* World = GetWorld();
	if (!World || UGameplayStatics::HasOption(OptionsString, TEXT("NoProps"))) { return; }
	for (TActorIterator<AContactVehicle> It(World); It; ++It) { return; }   // the level already has its own
	if (AContactMapScenery::Find(World)) { return; }                      // a scenery map places its own buildings and vehicles

	const AContactTerrainStreamer* Terrain = nullptr;
	for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It) { Terrain = *It; break; }
	auto GroundAt = [Terrain](double X, double Y) { return Terrain ? ContactTerrain::HeightAt(Terrain->Seed, X, Y) : 0.0; };

	struct FSpot { double X, Y; double Yaw; };
	const bool bRange = Terrain == nullptr;
	const FSpot TruckSpot = bRange ? FSpot{ 4000, -3500, 0 } : FSpot{ 2600, 1600, 200 };
	const FSpot WallSpot = bRange ? FSpot{ 6000, 3000, 0 } : FSpot{ 2200, -1800, 90 };
	const FSpot FlagSpot = bRange ? FSpot{ 4500, 1400, 0 } : FSpot{ 1400, 700, 0 };

	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// Highest ground under a vehicle's footprint, so a long vehicle on a slope is not spawned inside the hill.
	auto FootprintGround = [&GroundAt](double X, double Y, double YawDeg)
	{
		const FRotator R(0.0, YawDeg, 0.0);
		double Hi = GroundAt(X, Y);
		for (const FVector& Q : { FVector(700, 0, 0), FVector(-700, 0, 0), FVector(0, 300, 0), FVector(0, -300, 0) }) { const FVector O = R.RotateVector(Q); Hi = FMath::Max(Hi, GroundAt(X + O.X, Y + O.Y)); }
		return Hi;
	};
	World->SpawnActor<AContactVehicle>(FVector(TruckSpot.X, TruckSpot.Y, GroundAt(TruckSpot.X, TruckSpot.Y) + 140.0), FRotator(0, TruckSpot.Yaw, 0), P);
	struct FRide { const TCHAR* Slug; double Fwd; double Right; double YawDeg; };
	static const FRide Rides[] =
	{
		{ TEXT("main-battle-tank"),                4200.0, -3000.0,  20.0 },
		{ TEXT("tracked-infantry-fighting-vehicle"), 4300.0, -600.0, 10.0 },
		{ TEXT("pickup-truck"),                    -400.0,  -3200.0, 330.0 },
		{ TEXT("offroad-4x4"),                      600.0,  -3500.0, 300.0 },
		{ TEXT("ambulance"),                      -1700.0,  -3400.0, 350.0 },
		{ TEXT("semi-truck"),                     -4200.0,  -2500.0,   0.0 },
		{ TEXT("utility-helicopter"),             -5600.0,   3000.0,  30.0 },
		{ TEXT("light-helicopter"),               -5600.0,   5200.0, -20.0 },
		{ TEXT("vintage-prop-fighter"),           -5800.0,    800.0,  80.0 },
	};
	{
		const FRotator Anchor(0.0, TruckSpot.Yaw, 0.0);
		int32 Rode = 0;
		for (const FRide& Ride : Rides)
		{
			const FVector Off = Anchor.RotateVector(FVector(Ride.Fwd, Ride.Right, 0.0));
			const double X = TruckSpot.X + Off.X, Y = TruckSpot.Y + Off.Y, Yaw = TruckSpot.Yaw + Ride.YawDeg;
			if (AContactVehicle::SpawnVehicle(World, Ride.Slug, FVector(X, Y, FootprintGround(X, Y, Yaw)), FRotator(0.0, Yaw, 0.0))) { ++Rode; }
		}
		UE_LOG(LogContact, Display, TEXT("CONTACT: showcase placed %d more drivable vehicles"), Rode);
	}
	World->SpawnActor<AContactDestructible>(FVector(WallSpot.X, WallSpot.Y, GroundAt(WallSpot.X, WallSpot.Y)), FRotator(0, WallSpot.Yaw, 0), P);
	World->SpawnActor<AContactCloth>(FVector(FlagSpot.X, FlagSpot.Y, GroundAt(FlagSpot.X, FlagSpot.Y)), FRotator(0, FlagSpot.Yaw, 0), P);

	// A forward operating base around the truck, built from imported CC0 models (Docs/ASSETS.md). All of it is static scenery:
	// the structures block movement and bullets. Every vehicle (below) is a real AContactVehicle that can be entered and driven or flown.
	struct FPiece { const TCHAR* Slug; double Fwd; double Right; double YawDeg; bool bBlocks; };
	static const FPiece Base[] =
	{
		{ TEXT("military-guard-tower"),           -1800.0,  1600.0,   0.0, true },
		{ TEXT("timber-sandbag-bunker"),          -1300.0, -1900.0,  90.0, true },
		{ TEXT("sandbag-wall-straight"),           -400.0,  1000.0,  90.0, true },
		{ TEXT("sandbag-wall-straight"),           -400.0,  1350.0,  90.0, true },
		{ TEXT("sandbag-wall-corner"),             -400.0,   650.0,   0.0, true },
		{ TEXT("sandbag-firing-position"),         1300.0, -2300.0, 180.0, true },
		{ TEXT("concrete-block-barricade"),        1800.0,  1500.0,  90.0, true },
		{ TEXT("concrete-block-barricade"),        1800.0, -1500.0,  90.0, true },
		{ TEXT("road-barrier"),                    2300.0,     0.0,  90.0, true },
		{ TEXT("shipping-container-40ft"),        -3000.0,  -700.0,   0.0, true },
		{ TEXT("shipping-container-40ft"),        -3000.0,   500.0,   0.0, true },
		{ TEXT("camouflage-net-on-poles"),          200.0,  3000.0,   0.0, true },
		{ TEXT("camping-tent"),                   -1500.0,  3400.0,  20.0, true },
		{ TEXT("camping-tent"),                   -2000.0,  4100.0, -15.0, true },
		{ TEXT("radio-mast-camp"),                -2600.0,  2300.0,   0.0, true },
		{ TEXT("pine-supply-crate"),               -900.0, -1300.0,  10.0, true },
		{ TEXT("pine-supply-crate"),               -900.0, -1100.0,  -5.0, true },
		{ TEXT("ammo-can"),                        -950.0,  -950.0,  30.0, false },
		{ TEXT("first-aid-kit"),                   -800.0,  -950.0,   0.0, false },
		{ TEXT("hiking-backpack"),                 -700.0, -1000.0,  60.0, false },
		{ TEXT("outdoor-back-stretcher"),         -1100.0,  2500.0,   0.0, false },
		{ TEXT("towed-howitzer"),                  3500.0,  3600.0, 120.0, true },
	};
	const FRotator AnchorRot(0.0, TruckSpot.Yaw, 0.0);
	int32 Placed = 0;
	for (const FPiece& Piece : Base)
	{
		const FVector Off = AnchorRot.RotateVector(FVector(Piece.Fwd, Piece.Right, 0.0));
		const double X = TruckSpot.X + Off.X, Y = TruckSpot.Y + Off.Y;
		if (AContactModelProp::Create(World, Piece.Slug, FTransform(FRotator(0.0, TruckSpot.Yaw + Piece.YawDeg, 0.0), FVector(X, Y, GroundAt(X, Y))), Piece.bBlocks)) { ++Placed; }
	}
	UE_LOG(LogContact, Display, TEXT("CONTACT: showcase base placed %d imported models"), Placed);
}

FString AContactGameMode::InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId, const FString& Options, const FString& Portal)
{
	const FString Result = Super::InitNewPlayer(NewPlayerController, UniqueId, Options, Portal);
	if (AContactPlayerController* PC = Cast<AContactPlayerController>(NewPlayerController))
	{
		int32 Index = 0;
		const FString Asked = UGameplayStatics::ParseOption(Options, TEXT("Faction"));
		FString FromCommandLine;
		const bool bFirstLocal = GetNetMode() != NM_DedicatedServer && GetNumPlayers() == 0;
		if (!Asked.IsEmpty())
		{
			Index = ContactFactions::Find(Asked);
			if (Index == INDEX_NONE) { Index = FCString::IsNumeric(*Asked) ? FCString::Atoi(*Asked) : 0; }
		}
		else if (bFirstLocal && FParse::Value(FCommandLine::Get(), TEXT("-ContactFaction="), FromCommandLine))
		{
			Index = ContactFactions::Find(FromCommandLine);
		}
		else if (bFirstLocal)
		{
			if (const UContactUserSettings* S = UContactUserSettings::Get()) { Index = S->Faction; }   // the host or a standalone player
		}
		PC->FactionIndex = ContactFactions::Sanitise(Index);   // anything that came off the network is clamped into the table

		// The role the player asked for (?Role=medic; or the saved choice for the local player). Squad leader is never handed out here: nobody has a squad yet.
		FString AskedRole = UGameplayStatics::ParseOption(Options, TEXT("Role"));
		if (AskedRole.IsEmpty() && NewPlayerController->IsLocalController() && GetNetMode() != NM_DedicatedServer)
		{
			if (!FParse::Value(FCommandLine::Get(), TEXT("-ContactRole="), AskedRole))
			{
				if (const UContactUserSettings* S = UContactUserSettings::Get()) { AskedRole = S->Role; }
			}
		}
		EContactRole Wanted = ContactRoles::FromId(AskedRole, EContactRole::Rifleman);
		if (!ContactRoles::CanChoose(Wanted, false)) { Wanted = EContactRole::Rifleman; }
		PC->RoleChoice = static_cast<uint8>(Wanted);
	}
	return Result;
}

AActor* AContactGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	UWorld* World = GetWorld();
	const AContactPlayerController* PC = Cast<AContactPlayerController>(Player);
	if (!World || !PC || !AContactMapScenery::Find(World)) { return Super::ChoosePlayerStart_Implementation(Player); }
	const FName WantedTag = FName(*FString::Printf(TEXT("Side%d"), ContactFactions::Get(PC->FactionIndex).Side));
	TArray<APlayerStart*> Free, All;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		APlayerStart* S = *It;
		if (S->PlayerStartTag != WantedTag) { continue; }
		All.Add(S);
		bool bTaken = false;
		for (TActorIterator<APawn> P(World); P; ++P)
		{
			if (FVector::DistSquared(P->GetActorLocation(), S->GetActorLocation()) < FMath::Square(180.0)) { bTaken = true; break; }
		}
		if (!bTaken) { Free.Add(S); }
	}
	const TArray<APlayerStart*>& From = Free.Num() > 0 ? Free : All;
	if (From.Num() == 0) { return Super::ChoosePlayerStart_Implementation(Player); }
	return From[FMath::RandRange(0, From.Num() - 1)];
}

void AContactGameMode::FinishRestartPlayer(AController* NewPlayer, const FRotator& StartRotation)
{
	Super::FinishRestartPlayer(NewPlayer, StartRotation);
	const AContactPlayerController* PC = Cast<AContactPlayerController>(NewPlayer);
	if (PC)
	{
		if (AContactSoldier* Soldier = Cast<AContactSoldier>(NewPlayer->GetPawn()))
		{
			Soldier->SetFaction(PC->FactionIndex);
			// The kit of the chosen role; squad leader only if the player still holds the leader seat of a squad.
			AContactPlayerController* Mutable = const_cast<AContactPlayerController*>(PC);
			EContactRole Chosen = ContactRoles::Sanitise(PC->RoleChoice);
			if (!ContactRoles::CanChoose(Chosen, GetWorld(), PC->PlayerState)) { Chosen = ContactRoles::FallbackFor(Chosen); Mutable->RoleChoice = static_cast<uint8>(Chosen); }
			ContactRoles::Apply(Soldier, Chosen);
			// Started again in a round with points: next to the squad leader, or at a point the side holds, instead of the far base.
			if (PendingForward.Contains(NewPlayer))
			{
				FVector Where; FString Why;
				if (ContactLogistics::FindBuiltSpawn(GetWorld(), NewPlayer, Soldier->GetFaction().Side, Where, &Why)
					|| AContactMatchInfo::FindForwardSpawn(GetWorld(), NewPlayer, Soldier->GetFaction().Side, Where, &Why))
				{
					FHitResult Hit; FCollisionQueryParams Q(SCENE_QUERY_STAT(ForwardSpawn), false, Soldier);
					if (GetWorld()->LineTraceSingleByChannel(Hit, Where + FVector(0, 0, 3000), Where - FVector(0, 0, 6000), ECC_Visibility, Q)) { Where.Z = Hit.ImpactPoint.Z; }
					Soldier->SetActorLocation(Where + FVector(0, 0, 110), false, nullptr, ETeleportType::TeleportPhysics);
					UE_LOG(LogContact, Display, TEXT("CONTACT: %s starts again %s"), *GetNameSafe(NewPlayer), *Why);
				}
			}
		}
	}
}

void AContactGameMode::StartPlay()
{
	Super::StartPlay();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RespawnTimer, this, &AContactGameMode::PollRespawns, 0.5f, true);
		StartMapVoteIfNeeded();
	}
}

void AContactGameMode::StartMapVoteIfNeeded()
{
	UWorld* World = GetWorld();
	AContactGameState* GS = GetGameState<AContactGameState>();
	if (!World || !GS || !HasAuthority()) { return; }
	const bool bTestMap = GetWorld()->GetMapName().Contains(TEXT("Test"));
	if (!bMapVoteRequested || bTestMap)
	{
		GS->bDeployReady = true;
		return;
	}
	GS->BeginMapVote(45.f);
	const float Remain = FMath::Max(1.f, GS->MapVoteEndsAt - World->GetTimeSeconds());
	World->GetTimerManager().SetTimer(MapVoteTimer, this, &AContactGameMode::ResolveMapVoteAndTravel, Remain, false);
	UE_LOG(LogContact, Display, TEXT("CONTACT: map vote open for %.0f s (%d maps)"), Remain, GS->MapVoteOptions.Num());
}

void AContactGameMode::AccelerateMapVoteForMajority()
{
	UWorld* World = GetWorld();
	AContactGameState* GS = GetGameState<AContactGameState>();
	if (!World || !GS || !HasAuthority() || !GS->bMapVoteActive) { return; }
	World->GetTimerManager().SetTimer(MapVoteTimer, this, &AContactGameMode::ResolveMapVoteAndTravel, 1.5f, false);
	UE_LOG(LogContact, Display, TEXT("CONTACT: map vote majority (>50%%) reached for %s — resolving in 1.5s"), *GS->MapVoteWinner.ToString());
}

void AContactGameMode::ResolveMapVoteAndTravel()
{
	UWorld* World = GetWorld();
	AContactGameState* GS = GetGameState<AContactGameState>();
	if (!World || !GS || !HasAuthority() || !GS->bMapVoteActive) { return; }
	const FName Winner = GS->ResolveMapVote();
	const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Winner);
	FName CurrentId;
	if (const AContactMapScenery* Scenery = AContactMapScenery::Find(World)) { CurrentId = Scenery->Layout; }
	if (Info && Winner != CurrentId)
	{
		FString Options;
		if (GetNetMode() != NM_Standalone) { Options = TEXT("listen"); }
		UE_LOG(LogContact, Display, TEXT("CONTACT: map vote won by %s -> travelling"), *Winner.ToString());
		World->ServerTravel(Options.IsEmpty() ? FString(Info->Path) : (FString(Info->Path) + TEXT("?") + Options), true);
		return;
	}
	GS->bDeployReady = true;
	UE_LOG(LogContact, Display, TEXT("CONTACT: map vote kept %s; deploy ready"), *Winner.ToString());
}

void AContactGameMode::PollRespawns()
{
	UWorld* World = GetWorld();
	const float Wait = GetRespawnSecondsFor(World);
	if (!World || Wait <= 0.f) { return; }
	const double Now = World->GetTimeSeconds();
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		AController* PC = It->Get();
		AContactSoldier* Body = PC ? Cast<AContactSoldier>(PC->GetPawn()) : nullptr;
		const UContactMedicalComponent* Med = Body ? Body->FindComponentByClass<UContactMedicalComponent>() : nullptr;
		if (!Body || !Med || !Med->GetModel().IsDead()) { DiedAt.Remove(PC); continue; }
		const double* Since = DiedAt.Find(PC);
		if (!Since) { DiedAt.Add(PC, Now); continue; }
		// A round with capture points sends the dead back in waves; otherwise as soon as the wait is over.
		const float Wave = AContactMatchInfo::Find(World) ? ContactObjectives::WaveSeconds : 0.f;
		if (Now < ContactObjectives::NextWaveTime(*Since, Wait, Wave)) { continue; }
		// The new soldier starts at a spawn point. The old body stays where it fell for a while, then goes.
		DiedAt.Remove(PC);
		PC->UnPossess();
		Body->SetLifeSpan(60.f);
		PendingForward.Add(PC);
		RestartPlayer(PC);
		PendingForward.Remove(PC);
		UE_LOG(LogContact, Display, TEXT("CONTACT: %s died and was started again (%.0f s)"), *GetNameSafe(PC), Wait);
	}
}