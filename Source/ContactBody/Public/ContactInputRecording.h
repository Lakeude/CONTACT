// CONTACT - ContactBody: recording and deterministic replay of a soldier's input.
//
// A recording is the list of timestamped commands a human gave the character (move, look, sprint, walk/run, stance).
// Replaying the same commands into a fresh character with the same fixed timestep reproduces the same movement,
// because the body simulation is deterministic (see Contact.Replay.* tests). Visual replays of a whole networked match use the
// engine's replay system (UContactReplaySubsystem); this file is the lightweight per-player layer.

#pragma once

#include "CoreMinimal.h"

class AContactCharacter;

struct FContactInputEvent
{
	enum EType : uint8 { Move, Look, Sprint, WalkRun, Stance };
	float Time = 0.f;
	EType Type = Move;
	float A = 0.f;
	float B = 0.f;
};

class CONTACTBODY_API FContactInputRecording
{
public:
	TArray<FContactInputEvent> Events;
	double Duration = 0.0;

	void Add(float Time, FContactInputEvent::EType Type, float A = 0.f, float B = 0.f);
	bool SaveToFile(const FString& Path) const;
	bool LoadFromFile(const FString& Path);
	bool operator==(const FContactInputRecording& O) const;
};

/** Attach to a character to record what the human does with it. */
class CONTACTBODY_API FContactInputRecorder
{
public:
	void Begin(double StartTimeSeconds) { Start = StartTimeSeconds; Recording = FContactInputRecording(); bActive = true; }
	void End(double NowSeconds) { Recording.Duration = NowSeconds - Start; bActive = false; }
	bool IsActive() const { return bActive; }
	void Record(double NowSeconds, FContactInputEvent::EType Type, float A = 0.f, float B = 0.f)
	{
		if (bActive) { Recording.Add(static_cast<float>(NowSeconds - Start), Type, A, B); }
	}
	const FContactInputRecording& GetRecording() const { return Recording; }

private:
	FContactInputRecording Recording;
	double Start = 0.0;
	bool bActive = false;
};

/** Feeds a recording back into a character; call Advance every tick with the elapsed time since playback began. */
class CONTACTBODY_API FContactInputPlayer
{
public:
	void Begin(const FContactInputRecording* InRecording) { Recording = InRecording; Next = 0; }
	/** Applies every event with Time <= ElapsedSeconds. Returns true while events remain. */
	bool Advance(AContactCharacter* Character, double ElapsedSeconds);
	bool Finished() const { return !Recording || Next >= Recording->Events.Num(); }

private:
	const FContactInputRecording* Recording = nullptr;
	int32 Next = 0;
};
