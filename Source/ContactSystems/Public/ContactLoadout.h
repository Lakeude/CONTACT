// CONTACT - ContactSystems: what a soldier carries and wears. Mass feeds physiology and movement; armour feeds wounds.
//
// Worn gear is drawn by AContactSoldier::DressBody (helmet, carrier, pack, belt, knee pads; not driven by the slot contents yet: every
// soldier wears the standard kit). Cloth simulation on clothing is NOT implemented. This file is the data and effects layer.

#pragma once

#include "CoreMinimal.h"
#include "ContactMedical.h"

enum class EContactSlot : uint8 { Head, Torso, Belt, Back, Hands, Feet, Pocket, Count };

struct CONTACTSYSTEMS_API FContactItem
{
	FName Name;
	float MassKg = 0.f;
	EContactSlot Slot = EContactSlot::Pocket;
	/** Energy this item can absorb on each body region (J). Zero for non-armour. */
	float AbsorbJoules[static_cast<int32>(EContactBodyRegion::Count)] = {};

	static FContactItem Rifle556();
	static FContactItem Magazine556Loaded();
	static FContactItem PlateCarrier();
	static FContactItem Helmet();
	static FContactItem Radio();
	static FContactItem WaterLitre();
	static FContactItem MedicalKit();
	static FContactItem Boots();
};

class CONTACTSYSTEMS_API FContactLoadout
{
public:
	TArray<FContactItem> Items;

	FContactLoadout& Add(const FContactItem& Item) { Items.Add(Item); return *this; }
	float TotalMassKg() const;
	FContactArmour BuildArmour() const;
	/** Items per slot are limited so nobody carries forty magazines in their helmet. */
	bool IsValid(FString* OutReason = nullptr) const;
	static FContactLoadout StandardRifleman();

	/** Push mass to the character's physiology/locomotion and armour to its medical component. */
	void ApplyTo(class AContactCharacter* Character) const;
};
