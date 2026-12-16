// CONTACT - CoreGame

#include "ContactGameState.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

void AContactGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactGameState, MapMarks);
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
