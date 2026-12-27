// CONTACT - ContactSystems: what the hands do with the rifle (reload, inspect), as keyframed procedural clips.
//
// There is no hand model in the chest camera's picture, so the thing you see is the rifle and its magazine moving. A clip describes, over time,
//   * where the rifle is held (view frame: X forward, Y right, Z up, cm from the chest, with a rotation relative to the view),
//   * where the magazine is: still in the rifle, drawn out of the well along its length, or free in the hand (view frame),
//   * whether the bolt is back, whether the magazine is in sight (a fresh one comes out of a pouch), whether the writing on it is readable,
//   * how far the left hand has left the foregrip to hold the magazine (the third-person body reaches for it).
// Pure data and maths (no actors): the soldier plays one back and the tests step it directly.
#pragma once

#include "CoreMinimal.h"

namespace ContactWeaponAnim
{
	enum class EClip : uint8 { None, Reload, Inspect };

	/** The rifle held at the hip (the pose every clip starts from and returns to), view frame, cm. */
	/** Low-ready in the chest-cam frame: far enough forward that the rifle and both hands sit in front of the lens, and low enough to read as a hip carry. */
	inline FVector HipOffset() { return FVector(29.5f, 3.5f, -22.f); }

	struct CONTACTSYSTEMS_API FPose
	{
		FVector RifleOffset = HipOffset();
		FRotator RifleRot = FRotator::ZeroRotator;
		float MagSlideCm = 0.f;      // the magazine drawn this far out of the well, along its own length
		float MagFree = 0.f;         // 0 = it travels with the rifle, 1 = it is in the hand at MagFreePos / MagFreeRot (view frame)
		FVector MagFreePos = FVector::ZeroVector;
		FRotator MagFreeRot = FRotator::ZeroRotator;
		float MagVisible = 1.f;      // 0 while the old magazine is stowed and the new one is still in its pouch
		float Bolt = 0.f;            // 0 = forward, 1 = fully back
		float LeftOnMag = 0.f;       // 0 = left hand on the foregrip, 1 = left hand holding the magazine
		float Read = 0.f;            // 1 = the writing on the magazine faces the lens and can be read
	};

	/** The length of the clip as authored, seconds (the pose is stretched to the duration actually played). */
	CONTACTSYSTEMS_API float NominalSeconds(EClip Clip);

	/** The pose Time seconds into a clip that lasts Duration seconds (Time is clamped into the clip). bFromEmpty: the bolt was locked back and is released. */
	CONTACTSYSTEMS_API FPose Sample(EClip Clip, float TimeSeconds, float DurationSeconds, bool bFromEmpty);

	/** Plays one clip: time, fade-in/out at the ends, and a quick fade when it is cancelled half way. */
	struct CONTACTSYSTEMS_API FClipPlayer
	{
		EClip Clip = EClip::None;
		float Time = 0.f;
		float Duration = 1.f;
		float Fade = 1.f;            // goes to 0 after Cancel()
		bool bCancelling = false;
		bool bFromEmpty = false;

		void Start(EClip InClip, float InDurationSeconds, bool bInFromEmpty = false);
		/** The pose is eased back to the carried one (the clip's own time stops). */
		void Cancel();
		/** Advances; returns true while the clip still has any effect. */
		bool Tick(float DeltaSeconds);
		bool IsPlaying() const { return Clip != EClip::None; }
		/** Playing and not being cancelled. */
		bool IsRunning() const { return Clip != EClip::None && !bCancelling; }
		float Phase() const { return Duration > 0.f ? FMath::Clamp(Time / Duration, 0.f, 1.f) : 0.f; }
		/** 0..1: how much of the clip's pose replaces the carried pose (eased in at the start, out at the end and on cancel). */
		float Weight() const;
		FPose CurrentPose() const { return IsPlaying() ? Sample(Clip, Time, Duration, bFromEmpty) : FPose(); }
	};
}
