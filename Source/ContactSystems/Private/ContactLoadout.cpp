// CONTACT - ContactSystems: loadout

#include "ContactLoadout.h"
#include "ContactCharacter.h"
#include "ContactMovementComponent.h"

namespace
{
	constexpr int32 R(EContactBodyRegion Region) { return static_cast<int32>(Region); }
	int32 SlotCapacity(EContactSlot S)
	{
		switch (S)
		{
		case EContactSlot::Head: return 1;
		case EContactSlot::Torso: return 2;
		case EContactSlot::Belt: return 6;
		case EContactSlot::Back: return 4;
		case EContactSlot::Hands: return 1;
		case EContactSlot::Feet: return 1;
		default: return 10;
		}
	}
}

FContactItem FContactItem::Rifle556() { FContactItem I; I.Name = TEXT("Rifle 5.56"); I.MassKg = 3.4f; I.Slot = EContactSlot::Hands; return I; }
FContactItem FContactItem::Magazine556Loaded() { FContactItem I; I.Name = TEXT("Magazine 5.56 x30"); I.MassKg = 0.47f; I.Slot = EContactSlot::Belt; return I; }
FContactItem FContactItem::Radio() { FContactItem I; I.Name = TEXT("VHF radio"); I.MassKg = 0.9f; I.Slot = EContactSlot::Torso; return I; }
FContactItem FContactItem::WaterLitre() { FContactItem I; I.Name = TEXT("Water 1 L"); I.MassKg = 1.05f; I.Slot = EContactSlot::Back; return I; }
FContactItem FContactItem::MedicalKit() { FContactItem I; I.Name = TEXT("Medical kit"); I.MassKg = 0.8f; I.Slot = EContactSlot::Belt; return I; }
FContactItem FContactItem::Boots() { FContactItem I; I.Name = TEXT("Boots"); I.MassKg = 1.5f; I.Slot = EContactSlot::Feet; return I; }
FContactItem FContactItem::PlateCarrier()
{
	FContactItem I; I.Name = TEXT("Plate carrier + plates"); I.MassKg = 7.5f; I.Slot = EContactSlot::Torso;
	I.AbsorbJoules[R(EContactBodyRegion::Torso)] = 3500.f; // stops 5.56 M855 at any range, not 7.62 AP
	return I;
}
FContactItem FContactItem::Helmet()
{
	FContactItem I; I.Name = TEXT("Helmet"); I.MassKg = 1.4f; I.Slot = EContactSlot::Head;
	I.AbsorbJoules[R(EContactBodyRegion::Head)] = 900.f;
	return I;
}

float FContactLoadout::TotalMassKg() const
{
	float M = 0.f;
	for (const FContactItem& I : Items) { M += I.MassKg; }
	return M;
}

FContactArmour FContactLoadout::BuildArmour() const
{
	FContactArmour A;
	for (const FContactItem& I : Items)
	{
		for (int32 r = 0; r < static_cast<int32>(EContactBodyRegion::Count); ++r) { A.AbsorbJoules[r] += I.AbsorbJoules[r]; }
	}
	return A;
}

bool FContactLoadout::IsValid(FString* OutReason) const
{
	int32 Count[static_cast<int32>(EContactSlot::Count)] = {};
	for (const FContactItem& I : Items) { ++Count[static_cast<int32>(I.Slot)]; }
	for (int32 s = 0; s < static_cast<int32>(EContactSlot::Count); ++s)
	{
		if (Count[s] > SlotCapacity(static_cast<EContactSlot>(s)))
		{
			if (OutReason) { *OutReason = FString::Printf(TEXT("slot %d holds %d items, capacity %d"), s, Count[s], SlotCapacity(static_cast<EContactSlot>(s))); }
			return false;
		}
	}
	return true;
}

FContactLoadout FContactLoadout::StandardRifleman()
{
	FContactLoadout L;
	L.Add(FContactItem::Rifle556()).Add(FContactItem::PlateCarrier()).Add(FContactItem::Helmet()).Add(FContactItem::Radio()).Add(FContactItem::Boots()).Add(FContactItem::MedicalKit());
	for (int32 i = 0; i < 6; ++i) { L.Add(FContactItem::Magazine556Loaded()); }
	// Belt holds 6: the medical kit counts, so keep to five magazines.
	L.Items.RemoveAt(L.Items.Num() - 1);
	L.Add(FContactItem::WaterLitre()).Add(FContactItem::WaterLitre());
	return L;
}

void FContactLoadout::ApplyTo(AContactCharacter* Character) const
{
	if (!Character)
	{
		return;
	}
	Character->LoadKg = TotalMassKg() + 6.0f; // + uniform, personal items
	if (UContactMovementComponent* Move = Character->GetContactMovement())
	{
		Move->Modifiers.LoadKg = Character->LoadKg;
	}
	Character->GetPhysiologyMutable().SetLoadKg(Character->LoadKg);
	if (UContactMedicalComponent* Med = Character->FindComponentByClass<UContactMedicalComponent>())
	{
		Med->Armour = BuildArmour();
	}
}
