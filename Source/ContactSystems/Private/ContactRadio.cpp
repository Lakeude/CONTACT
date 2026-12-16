// CONTACT - ContactSystems: radio

#include "ContactRadio.h"
#include "ContactAudio.h"
#include "ContactWeather.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "CollisionQueryParams.h"

namespace ContactRadio
{
	float FreeSpacePathLossDb(float DistanceKm, float FrequencyMHz)
	{
		return 20.f * FMath::LogX(10.f, FMath::Max(DistanceKm, 0.001f)) + 20.f * FMath::LogX(10.f, FMath::Max(FrequencyMHz, 1.f)) + 32.44f;
	}

	float RadioHorizonKm(float TxHeightM, float RxHeightM)
	{
		return 4.12f * (FMath::Sqrt(FMath::Max(TxHeightM, 0.f)) + FMath::Sqrt(FMath::Max(RxHeightM, 0.f)));
	}

	float IntelligibilityFromSnr(float SnrDb)
	{
		const float T = FMath::Clamp((SnrDb - (-2.f)) / 20.f, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	FContactRadioLink ComputeLink(const UWorld* World, const FVector& TxCm, const FVector& RxCm, float FrequencyMHz, float TxPowerWatts, float RainMmPerHour, const AActor* IgnoreA, const AActor* IgnoreB)
	{
		FContactRadioLink L;
		const double DistCm = (TxCm - RxCm).Size();
		L.DistanceM = static_cast<float>(DistCm * 0.01);
		const float Km = L.DistanceM * 0.001f;
		L.PathLossDb = FreeSpacePathLossDb(Km, FrequencyMHz);

		// Obstruction: each solid thing between the antennas costs signal (a few trees to a building wall), capped.
		int32 Blockers = 0;
		if (World)
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ContactRadio), false);
			if (IgnoreA) { Params.AddIgnoredActor(IgnoreA); }
			if (IgnoreB) { Params.AddIgnoredActor(IgnoreB); }
			TArray<FHitResult> Hits;
			World->LineTraceMultiByChannel(Hits, TxCm, RxCm, ECC_Visibility, Params);
			for (const FHitResult& H : Hits) { if (H.bBlockingHit) { ++Blockers; } }
		}
		L.bLineOfSight = Blockers == 0;
		L.ObstructionDb = FMath::Min(18.f * Blockers, 70.f);
		// Beyond the smooth-earth horizon only diffraction is left.
		const float HorizonKm = RadioHorizonKm(static_cast<float>(TxCm.Z) * 0.01f, static_cast<float>(RxCm.Z) * 0.01f);
		if (Km > HorizonKm)
		{
			L.ObstructionDb += 20.f + 1.5f * (Km - HorizonKm);
		}
		const float RainDb = 0.0005f * RainMmPerHour * FrequencyMHz * 0.01f * Km; // negligible at VHF, noticeable by UHF over distance
		const float TxDbm = 10.f * FMath::LogX(10.f, FMath::Max(TxPowerWatts, 1e-6f) * 1000.f);
		L.RxPowerDbm = TxDbm - L.PathLossDb - L.ObstructionDb - RainDb;
		const float NoiseFloorDbm = -112.f + 6.f; // thermal (12.5 kHz) + man-made noise
		L.SnrDb = L.RxPowerDbm - NoiseFloorDbm;
		L.Intelligibility = IntelligibilityFromSnr(L.SnrDb);
		return L;
	}
}

UContactRadioComponent::UContactRadioComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UContactRadioComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UContactRadioComponent, bTransmitting, COND_SkipOwner);
}

TArray<UContactRadioComponent::FListener> UContactRadioComponent::FindListeners(float MinIntelligibility) const
{
	TArray<FListener> Out;
	const UWorld* World = GetWorld();
	if (!World || !bPoweredOn || !GetOwner())
	{
		return Out;
	}
	const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(World);
	const float Rain = Env ? Env->GetEnvironment().PrecipitationMmPerHour : 0.f;
	const FVector Tx = GetOwner()->GetActorLocation() + FVector(0, 0, 60);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		if (A == GetOwner()) { continue; }
		UContactRadioComponent* Other = A->FindComponentByClass<UContactRadioComponent>();
		if (!Other || !Other->bPoweredOn || FMath::Abs(Other->FrequencyMHz - FrequencyMHz) > 0.0125f) { continue; }
		FListener L;
		L.Radio = Other;
		L.Link = ContactRadio::ComputeLink(World, Tx, A->GetActorLocation() + FVector(0, 0, 60), FrequencyMHz, TxPowerWatts, Rain, GetOwner(), A);
		if (L.Link.Intelligibility >= MinIntelligibility) { Out.Add(L); }
	}
	Out.Sort([](const FListener& X, const FListener& Y) { return X.Link.Intelligibility > Y.Link.Intelligibility; });
	return Out;
}


void UContactRadioComponent::SetPushToTalk(bool bOn)
{
	if (bOn == bTransmitting || !bPoweredOn) { return; }
	bTransmitting = bOn;
	if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { A->PlayUI(ContactAudio::ESound::RadioSquelch, 0.5f); }
	if (!GetOwner()->HasAuthority()) { ServerSetPushToTalk(bOn); } else { OnRep_Transmitting(); }
}

void UContactRadioComponent::ServerSetPushToTalk_Implementation(bool bOn) { bTransmitting = bOn; OnRep_Transmitting(); }

void UContactRadioComponent::OnRep_Transmitting()
{
	// A remote radio keyed up or released: if we are within its reach, we hear the squelch burst in our earpiece.
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	const APlayerController* PC = World->GetFirstPlayerController();
	const AActor* Me = PC ? PC->GetPawn() : nullptr;
	if (!Me || Me == GetOwner()) { return; }
	const UContactRadioComponent* Mine = Me->FindComponentByClass<UContactRadioComponent>();
	if (!Mine) { return; }
	for (const FListener& L : FindListeners())
	{
		if (L.Radio.Get() == Mine)
		{
			if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(World)) { A->PlayUI(ContactAudio::ESound::RadioSquelch, FMath::Clamp(L.Link.Intelligibility, 0.2f, 1.f) * 0.6f); }
			break;
		}
	}
}