// CONTACT - ContactSystems: factions (countries). A player picks one in the menu; it decides the uniform and flag patch they wear, the side
// of the map they start on and the name other players see. Factions are for humans only: nothing here creates or fills anything with AI.

#pragma once

#include "CoreMinimal.h"

class USkeletalMeshComponent;

struct FContactFaction
{
	FName Id;                      // "usa"
	const TCHAR* Name;             // "United States"
	const TCHAR* Short;            // "USA"
	int32 Side;                    // 0 or 1: which end of a map the faction starts on (blocs, not teams: any number may share a side)
	FLinearColor Uniform;          // tint multiplied into the camouflage cloth
	FLinearColor Vest;             // plate carrier, pack, belt
	FLinearColor Helmet;
	FLinearColor Flag[3];          // the flag patch, simplified to three bands
	bool bFlagVertical = false;    // bands run top-to-bottom (France) instead of left-to-right
};

namespace ContactFactions
{
	CONTACTSYSTEMS_API const TArray<FContactFaction>& All();
	CONTACTSYSTEMS_API int32 Count();
	/** Always valid: an out-of-range index gives faction 0. */
	CONTACTSYSTEMS_API const FContactFaction& Get(int32 Index);
	CONTACTSYSTEMS_API int32 Find(const FString& IdOrShortName);   // INDEX_NONE if unknown (case-insensitive)
	/** Clamp anything that came from the network or a config file into the table. */
	CONTACTSYSTEMS_API int32 Sanitise(int32 Index);

	/** Tints the mannequin's cloth materials (slots 0 and 1) for the faction. Client-side visuals only. */
	CONTACTSYSTEMS_API void ApplyUniform(USkeletalMeshComponent* Body, const FContactFaction& Faction);
}
