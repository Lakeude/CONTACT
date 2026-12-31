// CONTACT - ContactSystems: shared casualty hit feedback.

#include "ContactHitFeedback.h"
#include "ContactAudio.h"
#include "ContactFx.h"
#include "ContactMedical.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"

namespace ContactHitFeedback
{
	void ResolveRegionTag(AActor* Victim, const FVector& WorldHit, uint8 MedicalRegion, const TCHAR*& OutTag, bool& bOutGargle)
	{
		OutTag = TEXT("Torso");
		bOutGargle = false;
		const EContactBodyRegion Reg = static_cast<EContactBodyRegion>(MedicalRegion);

		// Prefer actual head/neck bones when present so crouching, leaning, and ragdolled corpses match accurately.
		bool bResolvedBone = false;
		if (Victim)
		{
			TInlineComponentArray<USkeletalMeshComponent*> Skels(Victim);
			for (const USkeletalMeshComponent* SK : Skels)
			{
				if (!SK || !SK->GetSkeletalMeshAsset()) { continue; }
				auto DistBone = [SK, &WorldHit](FName Bone) -> float
				{
					const int32 Idx = SK->GetBoneIndex(Bone);
					if (Idx == INDEX_NONE) { return 1e9f; }
					return static_cast<float>(FVector::Dist(WorldHit, SK->GetBoneLocation(Bone, EBoneSpaces::WorldSpace)));
				};
				const float HeadD = FMath::Min(DistBone(TEXT("head")), DistBone(TEXT("Head")));
				const float NeckD = FMath::Min(DistBone(TEXT("neck_01")), DistBone(TEXT("Neck")));
				if (HeadD < 26.f && HeadD <= NeckD) { OutTag = TEXT("Head"); bResolvedBone = true; break; }
				if (NeckD < 24.f) { OutTag = TEXT("Neck"); bResolvedBone = true; break; }
			}
		}

		if (!bResolvedBone)
		{
			if (const ACharacter* C = Cast<ACharacter>(Victim))
			{
				if (const UCapsuleComponent* Cap = C->GetCapsuleComponent())
				{
					const float Half = Cap->GetScaledCapsuleHalfHeight();
					const FVector Local = Cap->GetComponentTransform().InverseTransformPosition(WorldHit);
					const float H = FMath::Clamp((static_cast<float>(Local.Z) + Half) / FMath::Max(2.f * Half, 1.f), 0.f, 1.f);
					if (H > 0.82f) { OutTag = TEXT("Head"); }
					else if (H > 0.72f) { OutTag = TEXT("Neck"); }
					else
					{
						switch (Reg)
						{
						case EContactBodyRegion::Head: OutTag = TEXT("Head"); break;
						case EContactBodyRegion::ArmL: OutTag = TEXT("ArmL"); break;
						case EContactBodyRegion::ArmR: OutTag = TEXT("ArmR"); break;
						case EContactBodyRegion::LegL: OutTag = TEXT("LegL"); break;
						case EContactBodyRegion::LegR: OutTag = TEXT("LegR"); break;
						default: OutTag = TEXT("Torso"); break;
						}
					}
				}
			}
			else
			{
				switch (Reg)
				{
				case EContactBodyRegion::Head: OutTag = TEXT("Head"); break;
				case EContactBodyRegion::ArmL: OutTag = TEXT("ArmL"); break;
				case EContactBodyRegion::ArmR: OutTag = TEXT("ArmR"); break;
				case EContactBodyRegion::LegL: OutTag = TEXT("LegL"); break;
				case EContactBodyRegion::LegR: OutTag = TEXT("LegR"); break;
				default: break;
				}
			}
		}
		if (FCString::Strcmp(OutTag, TEXT("Neck")) == 0 || FCString::Strcmp(OutTag, TEXT("Head")) == 0) { bOutGargle = true; }
	}

	void PlayImpact(UWorld* World, AActor* Victim, const FVector& Where, const FVector& ShotDir, float EnergyJ, uint8 MedicalRegion, bool bPlayHurt)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
		const FVector Dir = ShotDir.GetSafeNormal();
		const TCHAR* Tag = TEXT("Torso");
		bool bGargle = false;
		ResolveRegionTag(Victim, Where, MedicalRegion, Tag, bGargle);
		if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(World))
		{
			const float HitVol = FMath::Clamp(0.7f + EnergyJ / 3200.f, 0.7f, 1.55f);
			A->PlayAt(ContactAudio::ESound::BodyHit, Where, HitVol, EContactSurface::Default, true, 1.f, Tag);
			if (bPlayHurt)
			{
				const TCHAR* HurtTag = bGargle ? TEXT("Gargle") : Tag;
				// Delay gargle slightly past the muzzle blast transient and boost volume so it is clearly audible.
				A->PlayAt(ContactAudio::ESound::BodyHurt, Where, HitVol * (bGargle ? 1.95f : 1.35f), EContactSurface::Default, false, 1.f, HurtTag, bGargle ? 0.22f : 0.f);
			}
		}
		if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World))
		{
			Fx->BloodSpray(Where, -Dir, FMath::Clamp(EnergyJ / 1800.f, 0.35f, 2.2f));
		}
	}

	void PlayCorpseImpact(UWorld* World, AActor* Victim, const FVector& Where, const FVector& ShotDir, float EnergyJ, uint8 MedicalRegion)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
		const TCHAR* Tag = TEXT("Torso");
		bool bGargle = false;
		ResolveRegionTag(Victim, Where, MedicalRegion, Tag, bGargle);
		const bool bHeadOrNeck = FCString::Strcmp(Tag, TEXT("Head")) == 0 || FCString::Strcmp(Tag, TEXT("Neck")) == 0;
		if (bHeadOrNeck)
		{
			PlayImpact(World, Victim, Where, ShotDir, EnergyJ, MedicalRegion, true);
		}
		else if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(World))
		{
			Fx->BloodSpray(Where, -ShotDir.GetSafeNormal(), FMath::Clamp(EnergyJ / 2200.f, 0.2f, 1.4f));
		}
	}
}
