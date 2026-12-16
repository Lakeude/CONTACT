// CONTACT - ContactSystems: voice chat between human players.
//
// Two channels, both push-to-talk:
//   Proximity - your own voice, heard in 3D by players within about 45 m, muffled with distance by the audio engine.
//   Radio     - your voice over the radio (ContactRadio): heard by every powered radio on your frequency that has a usable link,
//               band-limited to telephone bandwidth, with noise and dropouts that grow as the link's intelligibility falls.
//
// Path: microphone (UE Voice module, 16 kHz mono) -> Opus (UE's voice encoder) -> unreliable RPC to the server -> the server decides
// who can hear (distance / radio link, rate limit, conscious speaker) -> unreliable RPC to each listener -> jitter buffer -> Opus decode
// -> (radio effect) -> procedural sound wave in the world. The server never decodes audio; it only routes.
//
// What is tested here: Opus round trip, jitter buffer, radio filter, routing rules and the server's limits (Contact.Voice.*), and an
// end-to-end run with a synthetic tone in place of the microphone. A real microphone cannot be exercised by automated tests.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactVoice.generated.h"

class IVoiceCapture;
class IVoiceEncoder;
class IVoiceDecoder;
class UAudioComponent;
class USoundAttenuation;
class APlayerController;
class APlayerState;

namespace ContactVoice
{
	constexpr int32 SampleRate = 16000;
	constexpr int32 FrameSamples = 320;            // 20 ms
	constexpr int32 MaxPacketBytes = 1024;         // the server drops anything bigger
	constexpr float ProximityRangeM = 45.f;
	constexpr float MaxUplinkBytesPerSec = 6000.f; // ~48 kbit/s: three times what the encoder produces
	enum class EChannel : uint8 { Proximity = 0, Radio = 1 };

	/** 1 close up (within 2 m), falling with distance to 0 at ProximityRangeM. */
	CONTACTSYSTEMS_API float ProximityGain(float DistanceM);

	/** State of the radio voice filter (two biquads), kept per speaker so audio chunks join without clicks. */
	struct CONTACTSYSTEMS_API FRadioFilter
	{
		double X1[2] = { 0, 0 }, X2[2] = { 0, 0 }, Y1[2] = { 0, 0 }, Y2[2] = { 0, 0 };
	};
	/** Telephone band (300-3400 Hz), a little drive, hiss and dropouts as Intelligibility (0..1) falls. */
	CONTACTSYSTEMS_API void ApplyRadioVoice(TArray<int16>& Pcm, float Intelligibility, FRadioFilter& State, FRandomStream& Random);

	CONTACTSYSTEMS_API float Rms(const TArray<int16>& Pcm);
	/** Dominant frequency estimate from zero crossings (good for a tone, rough for speech). */
	CONTACTSYSTEMS_API float ZeroCrossingHz(const TArray<int16>& Pcm, int32 SampleRateHz = SampleRate);

	/** Puts packets back in order, drops late duplicates, and skips a gap once later packets are waiting. */
	class CONTACTSYSTEMS_API FJitterBuffer
	{
	public:
		void Push(uint16 Sequence, TArray<uint8>&& Data);
		bool Pop(TArray<uint8>& Out);
		int32 Num() const { return Held.Num(); }
		void Reset();
		int32 Late = 0;      // arrived after its turn had passed
		int32 Skipped = 0;   // never arrived
	private:
		TMap<uint16, TArray<uint8>> Held;
		uint16 Next = 0;
		bool bStarted = false;
	};

	/** Opus through the engine's voice module. */
	class CONTACTSYSTEMS_API FCodec
	{
	public:
		FCodec();
		~FCodec();
		bool Init(bool bEncoder, bool bDecoder);
		bool IsReady(bool bEncoder) const;
		/** Appends PCM and encodes every whole frame; partial frames wait for the next call. Returns true when Out has bytes. */
		bool Encode(const TArray<int16>& Pcm, TArray<uint8>& Out);
		bool Decode(const TArray<uint8>& Packet, TArray<int16>& OutPcm);
	private:
		TSharedPtr<IVoiceEncoder> Encoder;
		TSharedPtr<IVoiceDecoder> Decoder;
		TArray<uint8> Pending;
	};

	/** A listener the server decided can hear the speaker. */
	struct FRoute { APlayerController* To = nullptr; float Quality = 0.f; };
	/** Server-side routing: who hears this speaker on this channel, and how well (distance gain, or radio intelligibility). */
	CONTACTSYSTEMS_API void Route(const UWorld* World, const APawn* Speaker, EChannel Channel, TArray<FRoute>& Out);
}

struct FContactVoiceStats
{
	int32 PacketsSent = 0;
	int32 BytesSent = 0;
	int32 PacketsRouted = 0;     // server: forwarded
	int32 PacketsRefused = 0;    // server: too big, too fast, or the speaker cannot talk
	int32 PacketsReceived = 0;
	int32 LastDecodedSamples = 0;
	float LastRms = 0.f;
	float LastHz = 0.f;
};

UCLASS(ClassGroup = "Contact")
class CONTACTSYSTEMS_API UContactVoiceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UContactVoiceComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Local push-to-talk. Opens the microphone while any channel is held. */
	void SetTransmitting(ContactVoice::EChannel Channel, bool bOn);
	bool IsTransmitting(ContactVoice::EChannel Channel) const { return (TransmitMask & (1 << static_cast<int32>(Channel))) != 0; }

	/** Instead of the microphone, send a sine tone (development: lets two machines without microphones prove the network path). */
	void StartTestTone(ContactVoice::EChannel Channel, float Hz, float Seconds);

	/** Encodes and sends audio from the owner. The microphone and the test tone both end up here. */
	void SubmitPcm(ContactVoice::EChannel Channel, const TArray<int16>& Pcm);

	/** Client: handle one packet from the server (also how tests inject audio). */
	void ReceivePacket(ContactVoice::EChannel Channel, uint16 Sequence, AActor* Speaker, uint8 Quality, const TArray<uint8>& Data);

	UFUNCTION(Server, Unreliable) void ServerVoice(uint8 Channel, uint16 Sequence, const TArray<uint8>& Data);
	UFUNCTION(Client, Unreliable) void ClientVoice(uint8 Channel, uint16 Sequence, APlayerState* Speaker, uint8 Quality, const TArray<uint8>& Data);

	const FContactVoiceStats& GetStats() const { return Stats; }
	/** Number of remote speakers currently being played. */
	int32 GetActiveSpeakers() const;

	/** Listening volume, 0..2 (Settings > Audio). */
	float VoiceVolume = 1.f;

	/** Decodes whatever has arrived and feeds the speakers' sound waves. Runs every tick for a local controller; public so tests can drive it. */
	void PumpPlayback(float DeltaTime);

private:
	struct FSpeaker;
	void PumpMicrophone(float DeltaTime);
	void CloseMicrophone();
	TSharedPtr<FSpeaker> FindOrCreateSpeaker(ContactVoice::EChannel Channel, AActor* Speaker);

	uint8 TransmitMask = 0;
	uint16 TxSequence[2] = { 0, 0 };
	TSharedPtr<IVoiceCapture> Capture;
	bool bCaptureFailed = false;
	ContactVoice::FCodec TxCodec;
	TArray<uint8> MicScratch;

	float ToneHz = 0.f, ToneSecondsLeft = 0.f, TonePhase = 0.f;
	ContactVoice::EChannel ToneChannel = ContactVoice::EChannel::Proximity;

	// Server-side limit on what one client may send.
	double Tokens = ContactVoice::MaxUplinkBytesPerSec;
	double LastRefill = 0.0;

	TMap<TWeakObjectPtr<AActor>, TSharedPtr<FSpeaker>> Speakers[2];
	UPROPERTY() TObjectPtr<USoundAttenuation> ProximityAttenuation;
	FContactVoiceStats Stats;
	double LastStatLog = 0.0;
	int32 StatWindowPackets = 0;
};
