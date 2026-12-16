// CONTACT - ContactSystems: voice chat (see ContactVoice.h for the path a word takes)

#include "ContactVoice.h"
#include "ContactAudio.h"
#include "ContactRadio.h"
#include "ContactSoldier.h"
#include "ContactUserSettings.h"
#include "VoiceModule.h"
#include "Interfaces/VoiceCapture.h"
#include "Interfaces/VoiceCodec.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundAttenuation.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogContactVoice, Log, All);

// ---------------------------------------------------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------------------------------------------------

namespace ContactVoice
{
	float ProximityGain(float DistanceM)
	{
		if (DistanceM <= 2.f) { return 1.f; }
		if (DistanceM >= ProximityRangeM) { return 0.f; }
		const float T = (DistanceM - 2.f) / (ProximityRangeM - 2.f);
		return FMath::Clamp(1.f - FMath::Sqrt(T), 0.f, 1.f) * 0.97f + 0.03f * (1.f - T);
	}

	namespace
	{
		struct FBiquad { double B0, B1, B2, A1, A2; };

		// RBJ cookbook, Butterworth Q.
		FBiquad MakeBiquad(bool bHighPass, double Hz, double Rate)
		{
			const double W = 2.0 * PI * Hz / Rate, C = FMath::Cos(W), S = FMath::Sin(W), Q = 0.7071, Alpha = S / (2.0 * Q);
			const double A0 = 1.0 + Alpha;
			FBiquad F;
			if (bHighPass) { F.B0 = (1.0 + C) / 2.0 / A0; F.B1 = -(1.0 + C) / A0; F.B2 = (1.0 + C) / 2.0 / A0; }
			else { F.B0 = (1.0 - C) / 2.0 / A0; F.B1 = (1.0 - C) / A0; F.B2 = (1.0 - C) / 2.0 / A0; }
			F.A1 = -2.0 * C / A0;
			F.A2 = (1.0 - Alpha) / A0;
			return F;
		}
	}

	void ApplyRadioVoice(TArray<int16>& Pcm, float Intelligibility, FRadioFilter& State, FRandomStream& Random)
	{
		const float I = FMath::Clamp(Intelligibility, 0.f, 1.f);
		static const FBiquad Stages[2] = { MakeBiquad(true, 300.0, SampleRate), MakeBiquad(false, 3400.0, SampleRate) };
		const float Weak = 1.f - I;
		const float Hiss = (0.01f + 0.30f * FMath::Pow(Weak, 1.6f)) * 9000.f;
		const float SignalGain = FMath::Lerp(0.45f, 1.f, FMath::Sqrt(I));
		// A weak link breaks up in 20 ms bursts.
		const float DropChance = I < 0.5f ? (0.5f - I) * 1.2f : 0.f;
		bool bDropped = false;
		for (int32 i = 0; i < Pcm.Num(); ++i)
		{
			if ((i % FrameSamples) == 0) { bDropped = Random.FRand() < DropChance; }
			double X = Pcm[i];
			for (int32 s = 0; s < 2; ++s)
			{
				const FBiquad& F = Stages[s];
				const double Y = F.B0 * X + F.B1 * State.X1[s] + F.B2 * State.X2[s] - F.A1 * State.Y1[s] - F.A2 * State.Y2[s];
				State.X2[s] = State.X1[s]; State.X1[s] = X;
				State.Y2[s] = State.Y1[s]; State.Y1[s] = Y;
				X = Y;
			}
			// A little drive: radios clip, they do not distort smoothly.
			X = FMath::Tanh(X * SignalGain * 1.6 / 12000.0) * 12000.0;
			if (bDropped) { X *= 0.05; }
			X += (Random.FRand() * 2.f - 1.f) * Hiss;
			Pcm[i] = static_cast<int16>(FMath::Clamp(X, -32000.0, 32000.0));
		}
	}

	float Rms(const TArray<int16>& Pcm)
	{
		if (Pcm.IsEmpty()) { return 0.f; }
		double Sum = 0.0;
		for (int16 S : Pcm) { Sum += static_cast<double>(S) * S; }
		return static_cast<float>(FMath::Sqrt(Sum / Pcm.Num()));
	}

	float ZeroCrossingHz(const TArray<int16>& Pcm, int32 Rate)
	{
		if (Pcm.Num() < 8) { return 0.f; }
		int32 Crossings = 0;
		for (int32 i = 1; i < Pcm.Num(); ++i) { if ((Pcm[i - 1] < 0) != (Pcm[i] < 0)) { ++Crossings; } }
		return 0.5f * Crossings * Rate / static_cast<float>(Pcm.Num());
	}

	void FJitterBuffer::Reset() { Held.Reset(); bStarted = false; Late = 0; Skipped = 0; }

	void FJitterBuffer::Push(uint16 Seq, TArray<uint8>&& Data)
	{
		if (!bStarted) { bStarted = true; Next = Seq; }
		const int16 Ahead = static_cast<int16>(Seq - Next);
		if (Ahead < 0) { ++Late; return; }
		if (Ahead > 400) { return; }   // a stream that jumped far ahead: ignore the stray, the next real packet resynchronises
		Held.Add(Seq, MoveTemp(Data));
	}

	bool FJitterBuffer::Pop(TArray<uint8>& Out)
	{
		if (TArray<uint8>* Found = Held.Find(Next))
		{
			Out = MoveTemp(*Found);
			Held.Remove(Next);
			++Next;
			return true;
		}
		// The packet we want is missing. Wait for it unless several later ones are already here: then it is not coming.
		if (Held.Num() >= 3)
		{
			int32 BestAhead = MAX_int32; uint16 BestKey = Next;
			for (const TPair<uint16, TArray<uint8>>& P : Held)
			{
				const int32 Ahead = static_cast<int16>(P.Key - Next);
				if (Ahead >= 0 && Ahead < BestAhead) { BestAhead = Ahead; BestKey = P.Key; }
			}
			if (BestAhead != MAX_int32)
			{
				Skipped += BestAhead;
				Next = BestKey;
				return Pop(Out);
			}
		}
		return false;
	}

	FCodec::FCodec() {}
	FCodec::~FCodec()
	{
		if (Encoder.IsValid()) { Encoder->Destroy(); }
		if (Decoder.IsValid()) { Decoder->Destroy(); }
	}

	bool FCodec::Init(bool bEncoder, bool bDecoder)
	{
		if (!FVoiceModule::IsAvailable()) { FModuleManager::Get().LoadModule("Voice"); }
		if (!FVoiceModule::IsAvailable()) { return false; }
		FVoiceModule& Voice = FVoiceModule::Get();
		if (bEncoder && !Encoder.IsValid())
		{
			Encoder = Voice.CreateVoiceEncoder(SampleRate, 1, EAudioEncodeHint::VoiceEncode_Voice);
			if (Encoder.IsValid()) { Encoder->SetBitrate(16000); Encoder->SetVBR(false); }
		}
		if (bDecoder && !Decoder.IsValid()) { Decoder = Voice.CreateVoiceDecoder(SampleRate, 1); }
		return (!bEncoder || Encoder.IsValid()) && (!bDecoder || Decoder.IsValid());
	}

	bool FCodec::IsReady(bool bEncoder) const { return bEncoder ? Encoder.IsValid() : Decoder.IsValid(); }

	bool FCodec::Encode(const TArray<int16>& Pcm, TArray<uint8>& Out)
	{
		Out.Reset();
		if (!Encoder.IsValid() || Pcm.IsEmpty()) { return false; }
		const int32 Old = Pending.Num();
		Pending.AddUninitialized(Pcm.Num() * sizeof(int16));
		FMemory::Memcpy(Pending.GetData() + Old, Pcm.GetData(), Pcm.Num() * sizeof(int16));
		Out.SetNumUninitialized(MaxPacketBytes);
		uint32 OutSize = Out.Num();
		const int32 Remainder = Encoder->Encode(Pending.GetData(), Pending.Num(), Out.GetData(), OutSize);
		const int32 Consumed = Pending.Num() - FMath::Clamp(Remainder, 0, Pending.Num());
		Pending.RemoveAt(0, Consumed, EAllowShrinking::No);
		Out.SetNum(static_cast<int32>(OutSize));
		return OutSize > 0;
	}

	bool FCodec::Decode(const TArray<uint8>& Packet, TArray<int16>& OutPcm)
	{
		OutPcm.Reset();
		if (!Decoder.IsValid() || Packet.IsEmpty()) { return false; }
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(SampleRate * 2);   // up to a second of audio from one packet
		uint32 RawSize = Raw.Num();
		Decoder->Decode(Packet.GetData(), Packet.Num(), Raw.GetData(), RawSize);
		const int32 Samples = static_cast<int32>(RawSize) / 2;
		OutPcm.SetNumUninitialized(Samples);
		if (Samples > 0) { FMemory::Memcpy(OutPcm.GetData(), Raw.GetData(), Samples * sizeof(int16)); }
		return Samples > 0;
	}

	void Route(const UWorld* World, const APawn* Speaker, EChannel Channel, TArray<FRoute>& Out)
	{
		Out.Reset();
		if (!World || !Speaker) { return; }
		if (Channel == EChannel::Proximity)
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
				if (!PC || !Pawn || Pawn == Speaker) { continue; }
				const float Gain = ProximityGain(FVector::Dist(Pawn->GetActorLocation(), Speaker->GetActorLocation()) / 100.f);
				if (Gain > 0.02f) { Out.Add({ PC, Gain }); }
			}
			return;
		}
		const UContactRadioComponent* Radio = Speaker->FindComponentByClass<UContactRadioComponent>();
		if (!Radio || !Radio->bPoweredOn || !Radio->bTransmitting) { return; }
		for (const UContactRadioComponent::FListener& L : Radio->FindListeners())
		{
			const APawn* Pawn = L.Radio.IsValid() ? Cast<APawn>(L.Radio->GetOwner()) : nullptr;
			APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
			if (PC && Pawn != Speaker) { Out.Add({ PC, L.Link.Intelligibility }); }
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Remote speaker playback
// ---------------------------------------------------------------------------------------------------------------------

namespace
{
	/** Audio the render thread consumes; the game thread fills it. */
	struct FVoiceFifo
	{
		FCriticalSection Lock;
		TArray<int16> Samples;
		bool bPrimed = false;

		int32 Num() { FScopeLock L(&Lock); return Samples.Num(); }
		void Add(const TArray<int16>& In) { FScopeLock L(&Lock); Samples.Append(In); }
		void Pull(int16* Out, int32 N)
		{
			FScopeLock L(&Lock);
			// Start only once a little is banked, so a stream that is arriving in bursts does not stutter on every packet.
			if (!bPrimed && Samples.Num() >= ContactVoice::FrameSamples * 3) { bPrimed = true; }
			if (!bPrimed) { FMemory::Memzero(Out, N * sizeof(int16)); return; }
			const int32 Take = FMath::Min(N, Samples.Num());
			if (Take > 0) { FMemory::Memcpy(Out, Samples.GetData(), Take * sizeof(int16)); Samples.RemoveAt(0, Take, EAllowShrinking::No); }
			if (Take < N) { FMemory::Memzero(Out + Take, (N - Take) * sizeof(int16)); bPrimed = false; }
		}
	};
}

struct UContactVoiceComponent::FSpeaker
{
	TWeakObjectPtr<AActor> Source;
	ContactVoice::EChannel Channel = ContactVoice::EChannel::Proximity;
	ContactVoice::FJitterBuffer Jitter;
	ContactVoice::FCodec Codec;
	ContactVoice::FRadioFilter Filter;
	FRandomStream Random;
	TSharedPtr<FVoiceFifo, ESPMode::ThreadSafe> Fifo;
	TStrongObjectPtr<UContactSynthWave> Wave;
	TStrongObjectPtr<UAudioComponent> Audio;
	float Quality = 1.f;
	double LastPacketTime = 0.0;
};

// ---------------------------------------------------------------------------------------------------------------------
// The component
// ---------------------------------------------------------------------------------------------------------------------

UContactVoiceComponent::UContactVoiceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(true);
}

void UContactVoiceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	CloseMicrophone();
	for (int32 c = 0; c < 2; ++c)
	{
		for (TPair<TWeakObjectPtr<AActor>, TSharedPtr<FSpeaker>>& P : Speakers[c])
		{
			if (P.Value.IsValid() && P.Value->Audio.IsValid()) { P.Value->Audio->Stop(); }
		}
		Speakers[c].Reset();
	}
	Super::EndPlay(Reason);
}

void UContactVoiceComponent::CloseMicrophone()
{
	if (Capture.IsValid())
	{
		Capture->Stop();
		Capture->Shutdown();
		Capture.Reset();
	}
}

void UContactVoiceComponent::SetTransmitting(ContactVoice::EChannel Channel, bool bOn)
{
	const uint8 Bit = static_cast<uint8>(1 << static_cast<int32>(Channel));
	const uint8 Before = TransmitMask;
	TransmitMask = bOn ? (TransmitMask | Bit) : (TransmitMask & ~Bit);
	if (TransmitMask != Before && TransmitMask == 0) { CloseMicrophone(); }
}

void UContactVoiceComponent::StartTestTone(ContactVoice::EChannel Channel, float Hz, float Seconds)
{
	ToneHz = Hz; ToneSecondsLeft = Seconds; ToneChannel = Channel; TonePhase = 0.f;
	UE_LOG(LogContactVoice, Display, TEXT("CONTACT voice: sending a %.0f Hz test tone for %.1f s on the %s channel"), Hz, Seconds, Channel == ContactVoice::EChannel::Radio ? TEXT("radio") : TEXT("proximity"));
}

void UContactVoiceComponent::SubmitPcm(ContactVoice::EChannel Channel, const TArray<int16>& Pcm)
{
	if (!TxCodec.IsReady(true) && !TxCodec.Init(true, false))
	{
		if (!bCaptureFailed) { bCaptureFailed = true; UE_LOG(LogContactVoice, Warning, TEXT("CONTACT voice: the Opus encoder is unavailable; nothing will be sent")); }
		return;
	}
	// After a hitch there may be a lot of audio waiting: send it in packets of at most six frames (120 ms), far under the size limit.
	const int32 Slice = ContactVoice::FrameSamples * 6;
	for (int32 Pos = 0; Pos < Pcm.Num(); Pos += Slice)
	{
		TArray<int16> Part(Pcm.GetData() + Pos, FMath::Min(Slice, Pcm.Num() - Pos));
		TArray<uint8> Packet;
		if (!TxCodec.Encode(Part, Packet)) { continue; }
		const uint16 Seq = TxSequence[static_cast<int32>(Channel)]++;
		++Stats.PacketsSent;
		Stats.BytesSent += Packet.Num();
		ServerVoice(static_cast<uint8>(Channel), Seq, Packet);
	}
}

void UContactVoiceComponent::PumpMicrophone(float DeltaTime)
{
	if (ToneSecondsLeft > 0.f)
	{
		const int32 N = FMath::Clamp(FMath::RoundToInt(DeltaTime * ContactVoice::SampleRate), 1, ContactVoice::SampleRate / 2);
		TArray<int16> Pcm; Pcm.SetNumUninitialized(N);
		const float Step = 2.f * PI * ToneHz / ContactVoice::SampleRate;
		for (int32 i = 0; i < N; ++i) { Pcm[i] = static_cast<int16>(FMath::Sin(TonePhase) * 9000.f); TonePhase = FMath::Fmod(TonePhase + Step, 2.f * PI); }
		ToneSecondsLeft -= DeltaTime;
		SubmitPcm(ToneChannel, Pcm);
		return;
	}
	if (TransmitMask == 0) { return; }
	const ContactVoice::EChannel Channel = (TransmitMask & 2) ? ContactVoice::EChannel::Radio : ContactVoice::EChannel::Proximity;   // radio wins if both are held
	if (!Capture.IsValid() && !bCaptureFailed)
	{
		if (!FVoiceModule::IsAvailable()) { FModuleManager::Get().LoadModule("Voice"); }
		if (FVoiceModule::IsAvailable() && FVoiceModule::Get().DoesPlatformSupportVoiceCapture())
		{
			Capture = FVoiceModule::Get().CreateVoiceCapture(FString(), ContactVoice::SampleRate, 1);
		}
		if (!Capture.IsValid() || !Capture->Start())
		{
			bCaptureFailed = true;
			Capture.Reset();
			UE_LOG(LogContactVoice, Warning, TEXT("CONTACT voice: no microphone could be opened; push-to-talk will do nothing. Check the Windows microphone privacy setting and the default input device."));
		}
	}
	if (!Capture.IsValid()) { return; }
	uint32 Available = 0;
	if (Capture->GetCaptureState(Available) != EVoiceCaptureState::Ok || Available == 0) { return; }
	MicScratch.SetNumUninitialized(static_cast<int32>(FMath::Min<uint32>(Available, 64 * 1024)));
	uint32 Written = 0;
	if (Capture->GetVoiceData(MicScratch.GetData(), MicScratch.Num(), Written) != EVoiceCaptureState::Ok || Written < 2) { return; }
	TArray<int16> Pcm; Pcm.SetNumUninitialized(Written / 2);
	FMemory::Memcpy(Pcm.GetData(), MicScratch.GetData(), Pcm.Num() * sizeof(int16));
	SubmitPcm(Channel, Pcm);
}

void UContactVoiceComponent::ServerVoice_Implementation(uint8 Channel, uint16 Seq, const TArray<uint8>& Data)
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Speaker = PC ? PC->GetPawn() : nullptr;
	if (!World || !Speaker || Channel > 1 || Data.IsEmpty() || Data.Num() > ContactVoice::MaxPacketBytes) { ++Stats.PacketsRefused; return; }

	// One client cannot flood the server: a token bucket sized for the codec's real output with generous headroom.
	const double Now = FPlatformTime::Seconds();
	if (LastRefill == 0.0) { LastRefill = Now; }
	Tokens = FMath::Min<double>(ContactVoice::MaxUplinkBytesPerSec * 2.0, Tokens + (Now - LastRefill) * ContactVoice::MaxUplinkBytesPerSec);
	LastRefill = Now;
	if (Tokens < Data.Num()) { ++Stats.PacketsRefused; return; }
	Tokens -= Data.Num();

	// The dead and the unconscious do not talk.
	if (const AContactSoldier* Soldier = Cast<AContactSoldier>(Speaker))
	{
		if (Soldier->Medical && !Soldier->Medical->GetModel().IsConscious()) { ++Stats.PacketsRefused; return; }
	}

	TArray<ContactVoice::FRoute> Routes;
	ContactVoice::Route(World, Speaker, static_cast<ContactVoice::EChannel>(Channel), Routes);
	for (const ContactVoice::FRoute& R : Routes)
	{
		if (UContactVoiceComponent* Other = R.To ? R.To->FindComponentByClass<UContactVoiceComponent>() : nullptr)
		{
			Other->ClientVoice(Channel, Seq, PC->PlayerState, static_cast<uint8>(FMath::Clamp(R.Quality, 0.f, 1.f) * 255.f), Data);
			++Stats.PacketsRouted;
		}
	}
}

void UContactVoiceComponent::ClientVoice_Implementation(uint8 Channel, uint16 Seq, APlayerState* Speaker, uint8 Quality, const TArray<uint8>& Data)
{
	if (Channel > 1) { return; }
	ReceivePacket(static_cast<ContactVoice::EChannel>(Channel), Seq, Speaker, Quality, Data);
}

TSharedPtr<UContactVoiceComponent::FSpeaker> UContactVoiceComponent::FindOrCreateSpeaker(ContactVoice::EChannel Channel, AActor* Source)
{
	TSharedPtr<FSpeaker>& Slot = Speakers[static_cast<int32>(Channel)].FindOrAdd(Source);
	if (Slot.IsValid()) { return Slot; }
	Slot = MakeShared<FSpeaker>();
	FSpeaker& S = *Slot;
	S.Source = Source;
	S.Channel = Channel;
	S.Random.Initialize(static_cast<int32>(Source ? Source->GetUniqueID() : 1));
	S.Fifo = MakeShared<FVoiceFifo, ESPMode::ThreadSafe>();
	S.Codec.Init(false, true);
	TSharedPtr<FVoiceFifo, ESPMode::ThreadSafe> Fifo = S.Fifo;
	S.Wave.Reset(UContactSynthWave::Create(ContactVoice::SampleRate, [Fifo](int16* Out, int32 N) { Fifo->Pull(Out, N); }));
	UWorld* World = GetWorld();
	if (Channel == ContactVoice::EChannel::Proximity)
	{
		if (!ProximityAttenuation)
		{
			ProximityAttenuation = NewObject<USoundAttenuation>(this);
			FSoundAttenuationSettings& A = ProximityAttenuation->Attenuation;
			A.bAttenuate = true;
			A.bSpatialize = true;
			A.AttenuationShape = EAttenuationShape::Sphere;
			A.AttenuationShapeExtents = FVector(300.f, 0.f, 0.f);                       // full volume within 3 m
			A.FalloffDistance = ContactVoice::ProximityRangeM * 100.f - 300.f;           // silent at the edge of the range
			A.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			A.bAttenuateWithLPF = true;
			A.LPFRadiusMin = 500.f;
			A.LPFRadiusMax = 4500.f;
			A.LPFFrequencyAtMin = 8000.f;
			A.LPFFrequencyAtMax = 1800.f;
		}
		const APawn* SpeakerPawn = Cast<APlayerState>(Source) ? Cast<APlayerState>(Source)->GetPawn() : nullptr;
		const FVector At = SpeakerPawn ? SpeakerPawn->GetActorLocation() + FVector(0, 0, 150) : FVector::ZeroVector;
		S.Audio.Reset(UGameplayStatics::SpawnSoundAtLocation(World, S.Wave.Get(), At, FRotator::ZeroRotator, 1.f, 1.f, 0.f, ProximityAttenuation, nullptr, false));
	}
	else
	{
		S.Audio.Reset(UGameplayStatics::SpawnSound2D(World, S.Wave.Get(), 1.f, 1.f, 0.f, nullptr, false, false));   // in the earpiece, not in the room
	}
	return Slot;
}

void UContactVoiceComponent::ReceivePacket(ContactVoice::EChannel Channel, uint16 Seq, AActor* Source, uint8 Quality, const TArray<uint8>& Data)
{
	if (!Source || Data.IsEmpty() || Data.Num() > ContactVoice::MaxPacketBytes) { return; }
	++Stats.PacketsReceived;
	++StatWindowPackets;
	TSharedPtr<FSpeaker> S = FindOrCreateSpeaker(Channel, Source);
	S->Quality = Quality / 255.f;
	S->LastPacketTime = FPlatformTime::Seconds();
	TArray<uint8> Copy = Data;
	S->Jitter.Push(Seq, MoveTemp(Copy));
}

int32 UContactVoiceComponent::GetActiveSpeakers() const
{
	return Speakers[0].Num() + Speakers[1].Num();
}

void UContactVoiceComponent::PumpPlayback(float DeltaTime)
{
	const double Now = FPlatformTime::Seconds();
	for (int32 c = 0; c < 2; ++c)
	{
		for (auto It = Speakers[c].CreateIterator(); It; ++It)
		{
			FSpeaker& S = *It.Value();
			TArray<uint8> Packet;
			while (S.Fifo->Num() < ContactVoice::SampleRate / 2 && S.Jitter.Pop(Packet))
			{
				TArray<int16> Pcm;
				if (!S.Codec.Decode(Packet, Pcm)) { continue; }
				Stats.LastDecodedSamples = Pcm.Num();
				if (S.Channel == ContactVoice::EChannel::Radio) { ContactVoice::ApplyRadioVoice(Pcm, S.Quality, S.Filter, S.Random); }
				Stats.LastRms = ContactVoice::Rms(Pcm);
				Stats.LastHz = ContactVoice::ZeroCrossingHz(Pcm);
				const float Gain = FMath::Clamp(VoiceVolume, 0.f, 2.f);
				if (!FMath::IsNearlyEqual(Gain, 1.f)) { for (int16& V : Pcm) { V = static_cast<int16>(FMath::Clamp(V * Gain, -32000.f, 32000.f)); } }
				S.Fifo->Add(Pcm);
			}
			if (S.Channel == ContactVoice::EChannel::Proximity && S.Audio.IsValid() && S.Source.IsValid())
			{
				// The voice comes from the speaker's head (the player state is always known to us; their body only while it is relevant).
				if (const APlayerState* PS = Cast<APlayerState>(S.Source.Get()))
				{
					if (const APawn* P = PS->GetPawn()) { S.Audio->SetWorldLocation(P->GetActorLocation() + FVector(0, 0, 150)); }
				}
			}
			// A speaker who has been quiet for a few seconds is released.
			if (!S.Source.IsValid() || (Now - S.LastPacketTime > 4.0 && S.Fifo->Num() == 0))
			{
				if (S.Audio.IsValid()) { S.Audio->Stop(); }
				It.RemoveCurrent();
			}
		}
	}
	if (StatWindowPackets > 0 && Now - LastStatLog > 1.0)
	{
		LastStatLog = Now;
		UE_LOG(LogContactVoice, Display, TEXT("CONTACT voice rx: %d packets total, last decode %d samples, rms %.0f, ~%.0f Hz, %d speaker(s)"), Stats.PacketsReceived, Stats.LastDecodedSamples, Stats.LastRms, Stats.LastHz, GetActiveSpeakers());
		StatWindowPackets = 0;
	}
}

void UContactVoiceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !GetWorld() || GetNetMode() == NM_DedicatedServer) { return; }
	if (!PC->IsLocalController()) { return; }
	if (const UContactUserSettings* Settings = UContactUserSettings::Get()) { VoiceVolume = Settings->VoiceVolume; }
	PumpMicrophone(DeltaTime);
	PumpPlayback(DeltaTime);
	if (GEngine && (TransmitMask != 0 || ToneSecondsLeft > 0.f))
	{
		const bool bRadio = (TransmitMask & 2) || (ToneSecondsLeft > 0.f && ToneChannel == ContactVoice::EChannel::Radio);
		const TCHAR* Text = bCaptureFailed ? TEXT("VOICE: no microphone available") : (bRadio ? TEXT("TRANSMITTING (radio)") : TEXT("TALKING (nearby players hear you)"));
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(0xC0DE0001), 0.2f, bCaptureFailed ? FColor::Orange : FColor(120, 220, 120), Text);
	}
}
