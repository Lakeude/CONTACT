// CONTACT - tests: voice chat. Everything except the physical microphone: codec, jitter, radio effect, routing, server limits.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactVoice.h"
#include "ContactRadio.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

#define ContactVoiceFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	TArray<int16> Tone(float Hz, float Seconds, float Amplitude = 9000.f)
	{
		TArray<int16> Pcm;
		const int32 N = static_cast<int32>(Seconds * ContactVoice::SampleRate);
		Pcm.SetNumUninitialized(N);
		for (int32 i = 0; i < N; ++i) { Pcm[i] = static_cast<int16>(Amplitude * FMath::Sin(2.0 * PI * Hz * i / ContactVoice::SampleRate)); }
		return Pcm;
	}

	/** A player: a soldier possessed by a real PlayerController with a voice component. */
	struct FPlayer
	{
		AContactSoldier* Soldier = nullptr;
		APlayerController* PC = nullptr;
		UContactVoiceComponent* Voice = nullptr;
	};

	FPlayer SpawnPlayer(FContactTestWorld& T, const FVector& Location, float FrequencyMHz = 150.f)
	{
		FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FPlayer Out;
		Out.Soldier = T.World->SpawnActor<AContactSoldier>(Location, FRotator::ZeroRotator, P);
		Out.PC = T.World->SpawnActor<APlayerController>(P);
		if (Out.Soldier && Out.PC)
		{
			Out.Soldier->bApplyStandardLoadout = true;
			Out.PC->PlayerState = T.World->SpawnActor<APlayerState>(P);   // the test world has no game mode to make one
			Out.PC->PlayerState = T.World->SpawnActor<APlayerState>(P);   // the test world has no game mode to make one
			Out.PC->Possess(Out.Soldier);
			Out.Soldier->Radio->FrequencyMHz = FrequencyMHz;
			Out.Voice = NewObject<UContactVoiceComponent>(Out.PC, TEXT("Voice"));
			Out.Voice->RegisterComponent();
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVoiceOpusTest, "Contact.Voice.OpusRoundTripKeepsTheVoiceAtALowBitrate", ContactVoiceFlags)
bool FContactVoiceOpusTest::RunTest(const FString& Parameters)
{
	ContactVoice::FCodec Enc, Dec;
	if (!TestTrue(TEXT("the engine's Opus encoder and decoder start"), Enc.Init(true, false) && Dec.Init(false, true))) { return false; }
	// Feed it the way the microphone does: a slice per frame, not one big block.
	const TArray<int16> In = Tone(440.f, 2.f);
	TArray<int16> Out;
	int32 Bytes = 0, Packets = 0;
	const int32 Slice = 256;
	for (int32 Pos = 0; Pos + Slice <= In.Num(); Pos += Slice)
	{
		TArray<int16> Chunk(In.GetData() + Pos, Slice);
		TArray<uint8> Packet;
		if (Enc.Encode(Chunk, Packet))
		{
			++Packets; Bytes += Packet.Num();
			TArray<int16> Pcm;
			if (Dec.Decode(Packet, Pcm)) { Out.Append(Pcm); }
		}
	}
	const float KbitPerSec = Bytes * 8.f / 2.f / 1000.f;
	AddInfo(FString::Printf(TEXT("2 s of a 440 Hz tone: %d packets, %d bytes (%.1f kbit/s); decoded %d samples, rms %.0f (input %.0f), ~%.0f Hz"),
		Packets, Bytes, KbitPerSec, Out.Num(), ContactVoice::Rms(Out), ContactVoice::Rms(In), ContactVoice::ZeroCrossingHz(Out)));
	TestTrue(TEXT("nearly all of the audio comes back out"), Out.Num() > In.Num() * 0.85f);
	TestTrue(TEXT("the decoded tone is still 440 Hz (within 5%)"), FMath::Abs(ContactVoice::ZeroCrossingHz(Out) - 440.f) < 22.f);
	TestTrue(TEXT("and is about as loud as it went in"), ContactVoice::Rms(Out) > ContactVoice::Rms(In) * 0.6f && ContactVoice::Rms(Out) < ContactVoice::Rms(In) * 1.5f);
	TestTrue(TEXT("it is compressed to a voice-chat bitrate (under 32 kbit/s, vs 256 kbit/s raw)"), KbitPerSec < 32.f);
	TestTrue(TEXT("no packet is near the server's size limit"), Bytes / FMath::Max(Packets, 1) < ContactVoice::MaxPacketBytes / 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVoiceJitterTest, "Contact.Voice.JitterBufferReordersDropsLateAndSkipsGaps", ContactVoiceFlags)
bool FContactVoiceJitterTest::RunTest(const FString& Parameters)
{
	auto Pkt = [](uint8 Tag) { TArray<uint8> D; D.Add(Tag); return D; };
	{
		ContactVoice::FJitterBuffer J;
		J.Push(10, Pkt(10)); J.Push(12, Pkt(12)); J.Push(11, Pkt(11));
		TArray<uint8> Out; TArray<uint8> Order;
		while (J.Pop(Out)) { Order.Add(Out[0]); }
		TestEqual(TEXT("out-of-order arrival comes out in order"), Order, TArray<uint8>({ 10, 11, 12 }));
		J.Push(11, Pkt(11));
		TestFalse(TEXT("a duplicate of something already played is not played again"), J.Pop(Out));
		TestEqual(TEXT("it is counted as late"), J.Late, 1);
	}
	{
		ContactVoice::FJitterBuffer J;
		J.Push(1, Pkt(1)); J.Push(3, Pkt(3));
		TArray<uint8> Out;
		TestTrue(TEXT("packet 1 plays"), J.Pop(Out));
		TestFalse(TEXT("2 is missing and only one later packet waits: keep waiting (it may be reordered)"), J.Pop(Out));
		J.Push(4, Pkt(4)); J.Push(5, Pkt(5));
		TestTrue(TEXT("with several later packets waiting, 2 is given up on and 3 plays"), J.Pop(Out) && Out[0] == 3);
		TestEqual(TEXT("one packet was skipped"), J.Skipped, 1);
	}
	{
		ContactVoice::FJitterBuffer J;
		J.Push(65534, Pkt(1)); J.Push(0, Pkt(3)); J.Push(65535, Pkt(2));
		TArray<uint8> Out; TArray<uint8> Order;
		while (J.Pop(Out)) { Order.Add(Out[0]); }
		TestEqual(TEXT("the 16-bit sequence number wraps cleanly"), Order, TArray<uint8>({ 1, 2, 3 }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVoiceRadioFilterTest, "Contact.Voice.RadioVoiceIsBandLimitedAndGetsNoisierAsTheLinkWeakens", ContactVoiceFlags)
bool FContactVoiceRadioFilterTest::RunTest(const FString& Parameters)
{
	auto Level = [](float Hz, float Intelligibility)
	{
		TArray<int16> Pcm = Tone(Hz, 1.f);
		ContactVoice::FRadioFilter F; FRandomStream R(5);
		ContactVoice::ApplyRadioVoice(Pcm, Intelligibility, F, R);
		Pcm.RemoveAt(0, 2000);   // let the filters settle
		return ContactVoice::Rms(Pcm);
	};
	const float Mid = Level(1000.f, 1.f), Low = Level(80.f, 1.f), High = Level(7000.f, 1.f);
	AddInfo(FString::Printf(TEXT("clear link: 1 kHz rms %.0f, 80 Hz rms %.0f, 7 kHz rms %.0f"), Mid, Low, High));
	TestTrue(TEXT("a 1 kHz tone passes"), Mid > 4000.f);
	TestTrue(TEXT("80 Hz rumble is cut by at least 12 dB"), Low < Mid * 0.25f);
	TestTrue(TEXT("7 kHz hiss is cut by at least 12 dB"), High < Mid * 0.25f);

	auto SilenceNoise = [](float Intelligibility)
	{
		TArray<int16> Pcm; Pcm.SetNumZeroed(ContactVoice::SampleRate);
		ContactVoice::FRadioFilter F; FRandomStream R(9);
		ContactVoice::ApplyRadioVoice(Pcm, Intelligibility, F, R);
		return ContactVoice::Rms(Pcm);
	};
	const float Clear = SilenceNoise(1.f), Poor = SilenceNoise(0.3f), Marginal = SilenceNoise(0.05f);
	AddInfo(FString::Printf(TEXT("hiss with no speech: clear %.0f, poor %.0f, marginal %.0f"), Clear, Poor, Marginal));
	TestTrue(TEXT("hiss grows as the link weakens"), Clear < Poor && Poor < Marginal);
	TestTrue(TEXT("a clear link is quiet"), Clear < 400.f);

	// A weak link also breaks the speech up: some 20 ms chunks are nearly silent.
	TArray<int16> Speech = Tone(1000.f, 1.f);
	ContactVoice::FRadioFilter F; FRandomStream R(3);
	ContactVoice::ApplyRadioVoice(Speech, 0.15f, F, R);
	int32 QuietFrames = 0;
	for (int32 i = 0; i + ContactVoice::FrameSamples <= Speech.Num(); i += ContactVoice::FrameSamples)
	{
		TArray<int16> Frame(Speech.GetData() + i, ContactVoice::FrameSamples);
		if (ContactVoice::Rms(Frame) < 1500.f) { ++QuietFrames; }
	}
	AddInfo(FString::Printf(TEXT("at intelligibility 0.15, %d of 50 frames dropped out"), QuietFrames));
	TestTrue(TEXT("a weak link drops frames"), QuietFrames >= 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVoiceProximityTest, "Contact.Voice.ProximityGainFallsWithDistanceToSilenceAtTheEdge", ContactVoiceFlags)
bool FContactVoiceProximityTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("full volume up close"), ContactVoice::ProximityGain(1.f), 1.f);
	TestEqual(TEXT("silent at the edge"), ContactVoice::ProximityGain(ContactVoice::ProximityRangeM), 0.f);
	TestEqual(TEXT("silent beyond it"), ContactVoice::ProximityGain(200.f), 0.f);
	float Last = 1.1f;
	for (float D = 2.f; D <= ContactVoice::ProximityRangeM; D += 1.f)
	{
		const float G = ContactVoice::ProximityGain(D);
		if (G > Last + 1e-4f) { AddError(FString::Printf(TEXT("gain rose from %.3f to %.3f at %.0f m"), Last, G, D)); break; }
		Last = G;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactVoiceRoutingTest, "Contact.Voice.ServerRoutesByDistanceAndRadioLinkAndEnforcesLimits", ContactVoiceFlags)
bool FContactVoiceRoutingTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	FPlayer Speaker = SpawnPlayer(T, FVector(0, 0, 100));
	FPlayer Near = SpawnPlayer(T, FVector(2000, 0, 100));          // 20 m
	FPlayer Far = SpawnPlayer(T, FVector(20000, 0, 100));          // 200 m
	FPlayer OtherNet = SpawnPlayer(T, FVector(2500, 500, 100), 155.f);   // 25 m, a different radio net
	if (!TestTrue(TEXT("four players exist"), Speaker.Voice && Near.Voice && Far.Voice && OtherNet.Voice)) { return false; }
	T.Tick(5);

	// ---- who is routed ----
	TArray<ContactVoice::FRoute> Routes;
	ContactVoice::Route(T.World, Speaker.Soldier, ContactVoice::EChannel::Proximity, Routes);
	TestEqual(TEXT("talking nearby reaches the 20 m and 25 m players, not the one 200 m away"), Routes.Num(), 2);
	for (const ContactVoice::FRoute& R : Routes) { TestTrue(TEXT("nearer is louder than the range edge"), R.Quality > 0.05f); }

	ContactVoice::Route(T.World, Speaker.Soldier, ContactVoice::EChannel::Radio, Routes);
	TestEqual(TEXT("with the radio key up nobody receives radio voice"), Routes.Num(), 0);
	Speaker.Soldier->Radio->SetPushToTalk(true);
	ContactVoice::Route(T.World, Speaker.Soldier, ContactVoice::EChannel::Radio, Routes);
	TArray<APlayerController*> Heard; for (const ContactVoice::FRoute& R : Routes) { Heard.Add(R.To); }
	AddInfo(FString::Printf(TEXT("radio keyed: %d listeners"), Routes.Num()));
	TestTrue(TEXT("radio reaches the near and the far player on the same frequency"), Heard.Contains(Near.PC) && Heard.Contains(Far.PC));
	TestFalse(TEXT("but not the player on another frequency"), Heard.Contains(OtherNet.PC));
	Speaker.Soldier->Radio->bPoweredOn = false;
	ContactVoice::Route(T.World, Speaker.Soldier, ContactVoice::EChannel::Radio, Routes);
	TestEqual(TEXT("a radio that is switched off transmits nothing"), Routes.Num(), 0);
	Speaker.Soldier->Radio->bPoweredOn = true;

	// ---- the whole path in one process: speaker -> server -> listener -> decoder ----
	Speaker.Voice->SubmitPcm(ContactVoice::EChannel::Proximity, Tone(440.f, 0.5f));
	TestTrue(TEXT("the speaker sent packets"), Speaker.Voice->GetStats().PacketsSent >= 4);
	TestTrue(TEXT("the server routed them to both nearby players"), Speaker.Voice->GetStats().PacketsRouted >= Speaker.Voice->GetStats().PacketsSent * 2 - 2);
	TestTrue(TEXT("the near player received them"), Near.Voice->GetStats().PacketsReceived == Speaker.Voice->GetStats().PacketsSent);
	TestEqual(TEXT("the far player received none"), Far.Voice->GetStats().PacketsReceived, 0);
	Near.Voice->PumpPlayback(0.02f);
	AddInfo(FString::Printf(TEXT("listener decoded: %d samples per packet, rms %.0f, ~%.0f Hz"), Near.Voice->GetStats().LastDecodedSamples, Near.Voice->GetStats().LastRms, Near.Voice->GetStats().LastHz));
	TestTrue(TEXT("the listener decoded audio"), Near.Voice->GetStats().LastDecodedSamples > 0);
	TestTrue(TEXT("and it is a tone near 440 Hz"), FMath::Abs(Near.Voice->GetStats().LastHz - 440.f) < 60.f);
	TestTrue(TEXT("at a real level"), Near.Voice->GetStats().LastRms > 3000.f);
	TestEqual(TEXT("one remote speaker is being played"), Near.Voice->GetActiveSpeakers(), 1);

	// ---- limits ----
	FContactVoiceStats Before = Speaker.Voice->GetStats();
	TArray<uint8> Huge; Huge.Init(1, ContactVoice::MaxPacketBytes + 1);
	Speaker.Voice->ServerVoice(0, 9999, Huge);
	TestEqual(TEXT("an oversize packet is refused"), Speaker.Voice->GetStats().PacketsRefused, Before.PacketsRefused + 1);

	TArray<uint8> Mid; Mid.Init(1, 900);
	Before = Speaker.Voice->GetStats();
	for (int32 i = 0; i < 40; ++i) { Speaker.Voice->ServerVoice(0, static_cast<uint16>(i), Mid); }   // 36 KB in an instant
	const int32 Refused = Speaker.Voice->GetStats().PacketsRefused - Before.PacketsRefused;
	AddInfo(FString::Printf(TEXT("flooding 40 x 900 bytes: %d refused by the rate limit"), Refused));
	TestTrue(TEXT("a client flooding the uplink is cut off"), Refused >= 20);

	// A speaker who is no longer conscious is not relayed.
	FPlayer Down = SpawnPlayer(T, FVector(500, 0, 100));
	Down.Soldier->Medical->GetModel().AddWound(EContactBodyRegion::Torso, EContactWoundKind::Gunshot, 1.f);
	Down.Soldier->Medical->GetModel().AddWound(EContactBodyRegion::Head, EContactWoundKind::Gunshot, 1.f);
	for (int32 i = 0; i < 60; ++i) { Down.Soldier->Medical->GetModel().Update(1.f); }
	const bool bAbleToTalk = Down.Soldier->Medical->GetModel().IsConscious();
	if (TestFalse(TEXT("the wounded soldier is down"), bAbleToTalk))
	{
		const int32 RefusedBefore = Down.Voice->GetStats().PacketsRefused;
		TArray<uint8> Small; Small.Init(1, 40);
		Down.Voice->ServerVoice(0, 1, Small);
		TestEqual(TEXT("his voice is not relayed"), Down.Voice->GetStats().PacketsRefused, RefusedBefore + 1);
	}
	return true;
}

#endif
