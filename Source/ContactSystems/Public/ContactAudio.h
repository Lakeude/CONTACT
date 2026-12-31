// CONTACT - ContactSystems: sound. A synthesiser (this file) is the fallback; real CC0 recordings (UContactAudioBank, below) are used when present.
//
// One-shots (rifle shot with muzzle blast, supersonic crack, footsteps per surface, impacts, explosions, radio squelch, UI clicks,
// breathing) are rendered to PCM by physical-ish models: filtered noise, damped resonators, decaying sine sweeps and a small room
// reverb. Loops (engine, wind and rain) are generated in real time from live parameters. The sound field is spatialised by the
// engine and delayed by the speed of sound (a rifle 343 m away is heard one second late; its supersonic crack arrives first).
// They are synthetic: they sound like stylised, convincing effects, not like microphone recordings.

#pragma once

#include "CoreMinimal.h"
#include "ContactTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Sound/SoundWaveProcedural.h"
#include "Tickable.h"
#include "ContactAudio.generated.h"

class UAudioComponent;
class USoundAttenuation;

namespace ContactAudio
{
	enum class ESound : uint8 { RifleShot, PistolShot, BulletCrack, Footstep, BulletImpact, Explosion, DebrisCrash, RadioSquelch, UIClick, Reload, Breath, Thunder, ShotgunShot, Ringing, BodyHit, BodyHurt, Count };

	struct FPcm
	{
		TArray<int16> Samples;
		int32 SampleRate = 32000;
		float Seconds() const { return SampleRate > 0 ? static_cast<float>(Samples.Num()) / SampleRate : 0.f; }
	};

	CONTACTSYSTEMS_API const TCHAR* Name(ESound Sound);
	CONTACTSYSTEMS_API FPcm Synthesize(ESound Sound, EContactSurface Surface = EContactSurface::Default, int32 Variant = 0);
	CONTACTSYSTEMS_API float RmsDb(const FPcm& P);
	CONTACTSYSTEMS_API float PeakDb(const FPcm& P);
	/** Brightness: the energy-weighted mean frequency. */
	CONTACTSYSTEMS_API float SpectralCentroidHz(const FPcm& P);
	/** 1 at the listener, falling with distance; gunshots stay audible farther than footsteps and reach silence at MaxHearCm. */
	CONTACTSYSTEMS_API float DistanceGain(ESound Sound, float DistanceCm);
	CONTACTSYSTEMS_API float ShotLoudness(ESound Sound);
	/** Adds the short reflections of a room. bFullRoom is the listener standing inside; otherwise only the source is indoors. */
	CONTACTSYSTEMS_API void ApplyHouseRoom(FPcm& Pcm, bool bFullRoom);
	CONTACTSYSTEMS_API bool SaveWav(const FPcm& P, const FString& Path);
	/** Read a 16-bit PCM WAV (mono, or stereo which is averaged to mono). */
	CONTACTSYSTEMS_API bool LoadWav(const FString& Path, FPcm& Out);

	using FPcmPtr = TSharedPtr<const FPcm, ESPMode::ThreadSafe>;

	/**
	 * The recorded sound bank: real CC0 recordings in Content/Audio (see manifest.json and Docs/AUDIO_CREDITS.md), chosen by sound, ground
	 * surface and distance. Clips are read from disk on first use. When a sound (or a surface for that sound) has no recording the caller
	 * falls back to the synthesiser.
	 */
	class CONTACTSYSTEMS_API FBank
	{
	public:
		static FBank& Get();
		bool IsAvailable();
		int32 ClipCount();
		/** How many recordings could play for this sound on this surface (after surface fall-back, at any distance). */
		int32 CountFor(ESound Sound, EContactSurface Surface);
		/** A random recording that suits the sound, the surface and the listener distance (never the same one twice in a row when there is a choice). PreferTag picks weapon-tagged clips first. */
		FPcmPtr Pick(ESound Sound, EContactSurface Surface, float DistanceCm, float* OutGain = nullptr, const TCHAR* PreferTag = nullptr);
		/** A named clip (loops, thunder): Group("Ambience", "wind_a"). */
		FPcmPtr Group(const FString& Sound, const FString& Name);
		/** Forget everything and read the manifest again (tests, or after rebuilding the bank). */
		void Reload();
		static FString Directory();

	private:
		struct FEntry { FString Sound; FString Name; FString Tag; EContactSurface Surface = EContactSurface::Default; bool bAnySurface = true; float Gain = 1.f; float MinDistCm = 0.f; float MaxDistCm = 0.f; FString File; FPcmPtr Pcm; bool bFailed = false; };
		void EnsureLoaded();
		FPcmPtr Load(FEntry& E);
		TArray<FEntry> Entries;
		TMap<uint32, int32> LastPicked;
		bool bLoaded = false;
		FCriticalSection Lock;
		uint32 Rng = 2463534242u;
	};

	/** A looping view of a recording read at an arbitrary rate (linear interpolation). Audio-thread only. */
	struct FLoopReader
	{
		FPcmPtr Clip;
		double Pos = 0.0;
		/** Switch clips without a jump: the play position keeps its fraction of the loop. */
		void SetClip(const FPcmPtr& InClip)
		{
			if (InClip == Clip) { return; }
			if (Clip.IsValid() && InClip.IsValid() && Clip->Samples.Num() > 0) { Pos = Pos / Clip->Samples.Num() * InClip->Samples.Num(); }
			Clip = InClip;
		}
		float Read(double Step)
		{
			if (!Clip.IsValid() || Clip->Samples.Num() < 2) { return 0.f; }
			const int32 N = Clip->Samples.Num();
			Pos += Step;
			while (Pos >= N) { Pos -= N; }
			const int32 I = static_cast<int32>(Pos);
			const float F = static_cast<float>(Pos - I);
			return (Clip->Samples[I] * (1.f - F) + Clip->Samples[(I + 1) % N] * F) * (1.f / 32768.f);
		}
	};

	/** Real-time engine: firing pulses of a 4-stroke V8 (or any cylinder count) at a given RPM, with intake and mechanical noise. Helicopters use a rotor/turbine model instead. */
	struct CONTACTSYSTEMS_API FEngineSynth
	{
		float Rpm = 800.f;
		float Throttle = 0.f;
		int32 Cylinders = 6;
		bool bHelicopter = false;
		/** Recorded engine loops (idle .. redline). When present they carry the low-end body; the synthesiser adds the firing pulses. */
		TArray<FPcmPtr> Loops;
		void Generate(int16* Out, int32 Count, int32 SampleRate);
	private:
		FLoopReader ReaderA, ReaderB;
		double Phase = 0.0;
		double RotorPhase = 0.0;
		double TailPhase = 0.0;
		float LP1 = 0.f, LP2 = 0.f;
		float RotorLP = 0.f;
		uint32 Rng = 12345;
	};

	/** Real-time wind and rain bed. */
	struct CONTACTSYSTEMS_API FAmbientSynth
	{
		float WindSpeedMS = 3.f;
		float RainMmPerHour = 0.f;
		/** 0 night .. 1 full day: birds by day, crickets by night (recorded beds only). */
		float Daylight = 1.f;
		/** Recorded loops (wind, rain, birds, crickets). Without them the wind and rain are synthesised. */
		FLoopReader WindA, WindB, RainLight, RainHeavy, Birds, Crickets;
		bool HasRecordings() const { return WindA.Clip.IsValid(); }
		void Generate(int16* Out, int32 Count, int32 SampleRate);
		/** Gains the recorded beds are mixed at for the current weather (exposed for tests). */
		struct FMix { float Wind, Rain, Birds, Crickets; };
		FMix MixForWeather() const;
	private:
		float SmoothWind = 0.f, SmoothRain = 0.f, SmoothBirds = 0.f, SmoothCrickets = 0.f;
		float LPa = 0.f, LPb = 0.f, HPz = 0.f;
		double GustPhase = 0.0;
		uint32 Rng = 777;
	};
}

UCLASS()
class CONTACTSYSTEMS_API UContactSynthWave : public USoundWaveProcedural
{
	GENERATED_BODY()
public:
	TFunction<void(int16*, int32)> Generator;
	void Fill(USoundWaveProcedural* Wave, int32 SamplesRequired);
	static UContactSynthWave* Create(int32 SampleRate, TFunction<void(int16*, int32)> InGenerator);
};

UCLASS()
class CONTACTSYSTEMS_API UContactAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static UContactAudioSubsystem* Get(const UWorld* World);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UContactAudioSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	/** Play a synthesised one-shot in the world. With bSpeedOfSound the sound is delayed by distance / 343 m/s from the listener. PreferTag selects a weapon-specific bank clip when present. */
	void PlayAt(ContactAudio::ESound Sound, const FVector& Location, float Volume = 1.f, EContactSurface Surface = EContactSurface::Default, bool bSpeedOfSound = true, float PitchScale = 1.f, const TCHAR* PreferTag = nullptr, float ExtraDelaySec = 0.f);
	/** 2D (UI) sound. */
	void PlayUI(ContactAudio::ESound Sound, float Volume = 1.f);

	/** Wind and rain follow the weather. Started on demand for the local listener. */
	void EnsureAmbience();
	/** An engine loop attached to an actor. Call UpdateEngine every frame with the live RPM. bHelicopter uses a rotor/turbine synth. */
	UAudioComponent* StartEngine(AActor* Owner, int32 Cylinders = 6, bool bHelicopter = false);
	void UpdateEngine(UAudioComponent* Component, float Rpm, float Throttle);

	float MasterVolume = 1.f;
	int32 GetPlayedCount() const { return PlayedCount; }
	/** How many of those played a real recording rather than the synthesiser. */
	int32 GetRecordedPlayCount() const { return RecordedPlayCount; }
	/** The ambience mixer (null until EnsureAmbience), for tests. */
	const ContactAudio::FAmbientSynth* GetAmbience() const { return Ambience.Get(); }
	int32 GetPendingCount() const { return Pending.Num(); }
	/** True when a roof is close overhead at this point. */
	bool IsIndoors(const FVector& Location) const;
	/** 0 when nothing stands between the listener and the source, up to 1 when walls block the sound. */
	float OcclusionBetween(const FVector& Listener, const FVector& Source) const;
	int32 GetLastOccludedPlayCount() const { return OccludedPlays; }
	int32 GetLastIndoorPlayCount() const { return IndoorPlays; }
	bool HasAudioDevice() const;

private:
	struct FPending { ContactAudio::ESound Sound; FVector Location; float Volume; EContactSurface Surface; float PitchScale; double PlayAt; FString PreferTag; };
	void PlayNow(const FPending& P);
	void PruneVoices();
	const ContactAudio::FPcm& Cached(ContactAudio::ESound Sound, EContactSurface Surface, int32 Variant, const FString& PreferTag = FString());

	TMap<uint64, ContactAudio::FPcm> Cache;
	TArray<FPending> Pending;
	UPROPERTY() TObjectPtr<USoundAttenuation> Attenuation;
	UPROPERTY() TObjectPtr<UAudioComponent> AmbienceComponent;
	UPROPERTY() TArray<TObjectPtr<UAudioComponent>> ActiveOneShots;
	TSharedPtr<ContactAudio::FAmbientSynth> Ambience;
	TMap<TWeakObjectPtr<UAudioComponent>, TSharedPtr<ContactAudio::FEngineSynth>> Engines;
	int32 PlayedCount = 0;
	int32 RecordedPlayCount = 0;
	int32 VariantCounter = 0;
	int32 OccludedPlays = 0;
	int32 IndoorPlays = 0;
	static constexpr int32 MaxPending = 512;
	static constexpr int32 MaxOneShots = 24;
};
