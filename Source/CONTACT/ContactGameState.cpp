// CONTACT - CoreGame

#include "ContactGameState.h"
#include "ContactMapScenery.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

void AContactGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactGameState, MapMarks);
	DOREPLIFETIME(AContactGameState, bMapVoteActive);
	DOREPLIFETIME(AContactGameState, bMapVoteMajority);
	DOREPLIFETIME(AContactGameState, MapVoteEndsAt);
	DOREPLIFETIME(AContactGameState, MapVoteOptions);
	DOREPLIFETIME(AContactGameState, MapVoteWinner);
	DOREPLIFETIME(AContactGameState, bDeployReady);
}

FContactPopulationReport AContactGameState::GetPopulationReport() const
{
	if (UContactParticipationSubsystem* Guard = UContactParticipationSubsystem::Get(GetWorld()))
	{
		return Guard->Audit(false);
	}
	return FContactPopulationReport();
}

int32 AContactGameState::GetHumanPlayerCount() const
{
	return GetPopulationReport().HumanPlayerStates;
}

void AContactGameState::AddMapMark(const FVector& WorldLocation, uint8 FactionIndex)
{
	if (!HasAuthority()) { return; }
	int32 Count = 0;
	int32 Oldest = INDEX_NONE;
	for (int32 i = 0; i < MapMarks.Num(); ++i)
	{
		if (MapMarks[i].FactionIndex != FactionIndex) { continue; }
		++Count;
		if (Oldest == INDEX_NONE) { Oldest = i; }
	}
	if (Count >= MaxMarksPerFaction && Oldest != INDEX_NONE) { MapMarks.RemoveAt(Oldest); }
	FContactMapMark M;
	M.Location = WorldLocation;
	M.FactionIndex = FactionIndex;
	MapMarks.Add(M);
}

void AContactGameState::GetMapMarksForFaction(uint8 FactionIndex, TArray<FContactMapMark>& Out) const
{
	Out.Reset();
	for (const FContactMapMark& M : MapMarks)
	{
		if (M.FactionIndex == FactionIndex) { Out.Add(M); }
	}
}

void AContactGameState::BeginMapVote(float DurationSeconds)
{
	if (!HasAuthority() || !GetWorld()) { return; }
	MapVoteOptions.Reset();
	VoterChoices.Reset();
	MapVoteWinner = NAME_None;
	bDeployReady = false;
	for (const ContactMaps::FMapInfo& Info : ContactMaps::Maps())
	{
		if (!Info.InRotation()) { continue; }
		FContactMapVoteOption Opt;
		Opt.Id = Info.Id;
		Opt.Votes = 0;
		MapVoteOptions.Add(Opt);
	}
	if (MapVoteOptions.Num() == 0)
	{
		for (const ContactMaps::FMapInfo& Info : ContactMaps::Maps())
		{
			if (Info.bTest || Info.bTraining) { continue; }
			FContactMapVoteOption Opt;
			Opt.Id = Info.Id;
			Opt.Votes = 0;
			MapVoteOptions.Add(Opt);
		}
	}
	bMapVoteActive = MapVoteOptions.Num() > 0;
	bMapVoteMajority = false;
	MapVoteEndsAt = GetWorld()->GetTimeSeconds() + FMath::Max(DurationSeconds, 5.f);
}

bool AContactGameState::CastMapVote(int32 PlayerKey, FName MapId)
{
	if (!HasAuthority() || !bMapVoteActive || bMapVoteMajority || MapId.IsNone()) { return false; }
	int32 Opt = INDEX_NONE;
	for (int32 i = 0; i < MapVoteOptions.Num(); ++i) { if (MapVoteOptions[i].Id == MapId) { Opt = i; break; } }
	if (Opt == INDEX_NONE) { return false; }
	if (const FName* Prev = VoterChoices.Find(PlayerKey))
	{
		for (FContactMapVoteOption& O : MapVoteOptions) { if (O.Id == *Prev) { O.Votes = FMath::Max(0, O.Votes - 1); break; } }
	}
	VoterChoices.Add(PlayerKey, MapId);
	++MapVoteOptions[Opt].Votes;

	// Automatically pick the map as soon as strictly more than 50% of human players select it.
	const int32 TotalHumans = FMath::Max(1, GetHumanPlayerCount());
	if (MapVoteOptions[Opt].Votes * 2 > TotalHumans)
	{
		bMapVoteMajority = true;
		MapVoteWinner = MapId;
		if (UWorld* W = GetWorld()) { MapVoteEndsAt = W->GetTimeSeconds() + 1.5f; }
		return true;
	}
	return false;
}

FName AContactGameState::ResolveMapVote()
{
	if (!HasAuthority()) { return MapVoteWinner; }
	bMapVoteActive = false;
	int32 Best = 0, BestVotes = -1;
	for (int32 i = 0; i < MapVoteOptions.Num(); ++i)
	{
		if (MapVoteOptions[i].Votes > BestVotes) { BestVotes = MapVoteOptions[i].Votes; Best = i; }
	}
	MapVoteWinner = MapVoteOptions.IsValidIndex(Best) ? MapVoteOptions[Best].Id : NAME_None;
	if (MapVoteWinner.IsNone() && MapVoteOptions.Num() > 0) { MapVoteWinner = MapVoteOptions[0].Id; }
	return MapVoteWinner;
}
