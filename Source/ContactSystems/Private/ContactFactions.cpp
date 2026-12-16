// CONTACT - ContactSystems: the faction table.

#include "ContactFactions.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace ContactFactions
{
	namespace
	{
		FLinearColor C(float R, float G, float B) { return FLinearColor(R, G, B, 1.f); }

		TArray<FContactFaction> Build()
		{
			TArray<FContactFaction> T;
			auto Add = [&T](const TCHAR* Id, const TCHAR* Name, const TCHAR* Short, int32 Side, FLinearColor Uniform, FLinearColor Vest, FLinearColor Helmet, FLinearColor F0, FLinearColor F1, FLinearColor F2, bool bVertical)
			{
				FContactFaction F;
				F.Id = FName(Id); F.Name = Name; F.Short = Short; F.Side = Side;
				F.Uniform = Uniform; F.Vest = Vest; F.Helmet = Helmet;
				F.Flag[0] = F0; F.Flag[1] = F1; F.Flag[2] = F2; F.bFlagVertical = bVertical;
				T.Add(F);
			};
			// Tints are multiplied into a grey-green camouflage texture, so they are "how much of each colour the cloth keeps".
			Add(TEXT("usa"), TEXT("United States"), TEXT("USA"), 0, C(0.62f, 0.54f, 0.36f), C(0.55f, 0.50f, 0.38f), C(0.52f, 0.47f, 0.36f), C(0.70f, 0.08f, 0.10f), C(0.92f, 0.92f, 0.92f), C(0.10f, 0.15f, 0.45f), false);
			Add(TEXT("gbr"), TEXT("United Kingdom"), TEXT("UK"), 0, C(0.46f, 0.40f, 0.26f), C(0.40f, 0.36f, 0.26f), C(0.38f, 0.34f, 0.25f), C(0.08f, 0.12f, 0.40f), C(0.92f, 0.92f, 0.92f), C(0.72f, 0.08f, 0.12f), false);
			Add(TEXT("deu"), TEXT("Germany"), TEXT("GER"), 0, C(0.26f, 0.38f, 0.20f), C(0.22f, 0.30f, 0.18f), C(0.24f, 0.32f, 0.20f), C(0.04f, 0.04f, 0.04f), C(0.75f, 0.05f, 0.05f), C(0.95f, 0.75f, 0.10f), false);
			Add(TEXT("fra"), TEXT("France"), TEXT("FRA"), 0, C(0.42f, 0.46f, 0.28f), C(0.36f, 0.40f, 0.26f), C(0.34f, 0.38f, 0.25f), C(0.08f, 0.12f, 0.50f), C(0.92f, 0.92f, 0.92f), C(0.75f, 0.08f, 0.12f), true);
			Add(TEXT("rus"), TEXT("Russia"), TEXT("RUS"), 1, C(0.36f, 0.42f, 0.36f), C(0.30f, 0.34f, 0.30f), C(0.28f, 0.33f, 0.28f), C(0.92f, 0.92f, 0.92f), C(0.10f, 0.20f, 0.60f), C(0.75f, 0.08f, 0.10f), false);
			Add(TEXT("chn"), TEXT("China"), TEXT("CHN"), 1, C(0.34f, 0.50f, 0.28f), C(0.28f, 0.38f, 0.24f), C(0.26f, 0.36f, 0.22f), C(0.78f, 0.06f, 0.08f), C(0.95f, 0.80f, 0.10f), C(0.78f, 0.06f, 0.08f), false);
			return T;
		}
	}

	const TArray<FContactFaction>& All() { static const TArray<FContactFaction> Table = Build(); return Table; }
	int32 Count() { return All().Num(); }
	int32 Sanitise(int32 Index) { return (Index >= 0 && Index < Count()) ? Index : 0; }
	const FContactFaction& Get(int32 Index) { return All()[Sanitise(Index)]; }

	int32 Find(const FString& Key)
	{
		for (int32 i = 0; i < Count(); ++i)
		{
			if (Key.Equals(All()[i].Id.ToString(), ESearchCase::IgnoreCase) || Key.Equals(All()[i].Short, ESearchCase::IgnoreCase) || Key.Equals(All()[i].Name, ESearchCase::IgnoreCase)) { return i; }
		}
		return INDEX_NONE;
	}

	void ApplyUniform(USkeletalMeshComponent* Body, const FContactFaction& Faction)
	{
		if (!Body) { return; }
		const int32 Slots = Body->GetNumMaterials();
		for (int32 i = 0; i < Slots && i < 2; ++i)
		{
			if (UMaterialInterface* M = Body->GetMaterial(i))
			{
				UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(M);
				if (!D) { D = UMaterialInstanceDynamic::Create(M, Body); Body->SetMaterial(i, D); }
				D->SetVectorParameterValue(TEXT("Tint"), Faction.Uniform * (i == 0 ? 1.f : 0.92f));
			}
		}
	}
}
