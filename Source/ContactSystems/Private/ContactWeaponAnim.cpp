// CONTACT - ContactSystems: reload and inspect clips (see ContactWeaponAnim.h).

#include "ContactWeaponAnim.h"

namespace ContactWeaponAnim
{
	namespace
	{
		struct FKey
		{
			float T;
			FVector Off; FRotator Rot;
			float Slide, Free; FVector FreePos; FRotator FreeRot;
			float Vis, Bolt, Left, Read;
		};

		const FVector Hip = HipOffset();
		const FRotator Up0(0.f, 0.f, 0.f);
		FVector Carry(const FVector& Authored)
		{
			return Authored + (HipOffset() - FVector(38.f, 8.f, -16.f));
		}

		// Times are seconds into the clip as authored (Reload 2.0 s, Inspect 3.0 s). The reload is laid out to line up with the recorded reload
		// sounds: the magazine comes out about 0.2 s in and goes home about 1.1 s in, with the bolt right behind it.
		const TArray<FKey>& ReloadKeys()
		{
			// The rifle is brought up toward the middle of the picture and rolled so the magazine well turns toward the lens; the old magazine drops
			// away down and to the left (the dump pouch, out of the picture), a fresh one comes up from the pouch, goes in, and the bolt is released.
			static const FVector RP = Carry(FVector(40.f, 5.f, 1.f));
			static const FRotator RR(8.f, -6.f, 60.f);
			static const TArray<FKey> K =
			{
				//  T     rifle offset              rifle rot                 slide free  free pos                  free rot           vis bolt left read
				{ 0.00f, Hip,                       Up0,                      0.f,  0.f, FVector(26,-14,-30),      Up0,               1.f, 0.f, 0.0f, 0.f },
				{ 0.26f, RP,                        RR,                       0.f,  0.f, FVector(26,-14,-30),      Up0,               1.f, 0.f, 0.6f, 0.f },
				{ 0.30f, RP,                        RR,                       3.f,  0.f, FVector(26,-14,-30),      Up0,               1.f, 0.f, 1.0f, 0.f },   // released: it drops a little
				{ 0.44f, RP,                        RR,                       14.f, 0.f, FVector(26,-14,-30),      Up0,               1.f, 0.f, 1.0f, 0.f },   // drawn out
				{ 0.56f, RP,                        RR,                       14.f, 1.f, FVector(26,-14,-30),      FRotator(0, 0, 8), 1.f, 0.f, 1.0f, 0.f },   // down and away
				{ 0.62f, RP,                        RR,                       14.f, 1.f, FVector(16,-16,-44),      FRotator(0, 0, 8), 0.f, 0.f, 1.0f, 0.f },   // into the dump pouch
				{ 0.74f, RP,                        RR,                       14.f, 1.f, FVector(16,-16,-44),      Up0,               0.f, 0.f, 1.0f, 0.f },
				{ 0.82f, RP,                        RR,                       14.f, 1.f, FVector(30,-12,-30),      Up0,               1.f, 0.f, 1.0f, 0.f },   // a fresh one out of its pouch
				{ 0.95f, RP,                        RR,                       14.f, 1.f, FVector(44, -4,-22),      FRotator(0, 0, 30), 1.f, 0.f, 1.0f, 0.f },
				{ 1.05f, RP,                        RR,                       13.f, 0.7f, FVector(44, 1,-17),      FRotator(0, 0, 42), 1.f, 0.f, 1.0f, 0.f },
				{ 1.10f, RP,                        RR,                       12.f, 0.f, FVector(44, 1,-17),       FRotator(0, 0, 60), 1.f, 0.f, 1.0f, 0.f },   // under the well
				{ 1.19f, Carry(FVector(40.6f, 5.f, -0.4f)), FRotator(5, -6, 60),    0.f,  0.f, FVector(44, 1,-17),       FRotator(0, 0, 60), 1.f, 0.f, 1.0f, 0.f },   // seated (the rifle takes the jolt)
				{ 1.26f, Carry(FVector(40.f, 5.f, 2.2f)),  FRotator(14, -6, 60),   0.f,  0.f, FVector(44, 1,-17),       FRotator(0, 0, 60), 1.f, 0.f, 0.6f, 0.f },   // a tug to be sure of it
				{ 1.40f, RP,                        RR,                       0.f,  0.f, FVector(44, 1,-17),       FRotator(0, 0, 60), 1.f, 0.f, 0.0f, 0.f },
				{ 1.70f, Carry(FVector(24, 9, -16)),       FRotator(3, -3, 18),      0.f,  0.f, FVector(44, 1,-17),       FRotator(0, 0, 60), 1.f, 0.f, 0.0f, 0.f },
				{ 2.00f, Hip,                       Up0,                      0.f,  0.f, FVector(44, 1,-17),       FRotator(0, 0, 60), 1.f, 0.f, 0.0f, 0.f },
			};
			return K;
		}

		const TArray<FKey>& InspectKeys()
		{
			// The rifle stays near the hip, where it can be seen at the edge of the picture, while the magazine is drawn out and held up in front of the lens.
			static const FVector R1 = Carry(FVector(22.f, 12.f, -20.5f));
			static const FRotator RR1(-3.f, -3.f, 10.f);
			static const FVector R2 = Carry(FVector(21.f, 13.f, -21.f));
			static const FRotator RR2(-6.f, -5.f, 12.f);
			static const FVector Hold(58.f, -2.f, -2.f);
			static const TArray<FKey> K =
			{
				{ 0.00f, Hip,                      Up0,                      0.f,  0.f, Hold,  FRotator(0, 95, 0),   1.f, 0.f, 0.0f, 0.f },
				{ 0.30f, R1,                       RR1,                      0.f,  0.f, Hold,  FRotator(0, 95, 0),   1.f, 0.f, 0.6f, 0.f },
				{ 0.55f, R1,                       RR1,                      9.f,  0.f, Hold,  FRotator(0, 95, 0),   1.f, 0.f, 1.0f, 0.f },   // released and eased out
				{ 0.90f, R2,                       RR2,                      14.f, 1.f, Hold,  FRotator(0, 95, 0),   1.f, 0.f, 1.0f, 1.f },   // up in front of the lens
				{ 1.35f, R2,                       RR2,                      14.f, 1.f, Hold,  FRotator(8, 78, -9),  1.f, 0.f, 1.0f, 1.f },   // turned over in the hand
				{ 1.80f, R2,                       RR2,                      14.f, 1.f, Hold,  FRotator(-4, 108, 8), 1.f, 0.f, 1.0f, 1.f },
				{ 2.10f, R2,                       RR2,                      14.f, 1.f, Hold,  FRotator(0, 95, 0),   1.f, 0.f, 1.0f, 1.f },
				{ 2.30f, R2,                       RR2,                      14.f, 1.f, FVector(50, 1, -5),  FRotator(0, 95, 0), 1.f, 0.f, 1.0f, 0.f },   // lowered: back toward the well
				{ 2.50f, R1,                       RR1,                      14.f, 0.f, FVector(36, 6,-28), FRotator(0, 95, 0), 1.f, 0.f, 1.0f, 0.f },
				{ 2.72f, Carry(FVector(22.3f, 12.f, -21.3f)), FRotator(-6, -3, 10), 0.f,  0.f, FVector(36, 6,-28), FRotator(0, 95, 0), 1.f, 0.f, 0.8f, 0.f },   // pushed home
				{ 3.00f, Hip,                      Up0,                      0.f,  0.f, FVector(36, 6,-28), FRotator(0, 95, 0), 1.f, 0.f, 0.0f, 0.f },
			};
			return K;
		}

		float SmoothStep01(float X)
		{
			X = FMath::Clamp(X, 0.f, 1.f);
			return X * X * (3.f - 2.f * X);
		}

		FQuat Q(const FRotator& R) { return R.Quaternion(); }
	}

	float NominalSeconds(EClip Clip)
	{
		switch (Clip)
		{
		case EClip::Reload: return ReloadKeys().Last().T;
		case EClip::Inspect: return InspectKeys().Last().T;
		default: return 1.f;
		}
	}

	FPose Sample(EClip Clip, float TimeSeconds, float DurationSeconds, bool bFromEmpty)
	{
		FPose P;
		if (Clip == EClip::None) { return P; }
		const TArray<FKey>& K = Clip == EClip::Reload ? ReloadKeys() : InspectKeys();
		const float Nominal = K.Last().T;
		const float T = FMath::Clamp(DurationSeconds > 0.f ? TimeSeconds / DurationSeconds * Nominal : 0.f, 0.f, Nominal);
		int32 I = 0;
		while (I + 2 < K.Num() && T >= K[I + 1].T) { ++I; }
		const FKey& A = K[I];
		const FKey& B = K[I + 1];
		const float S = SmoothStep01(B.T > A.T ? (T - A.T) / (B.T - A.T) : 1.f);

		P.RifleOffset = FMath::Lerp(A.Off, B.Off, S);
		P.RifleRot = FQuat::Slerp(Q(A.Rot), Q(B.Rot), S).Rotator();
		P.MagSlideCm = FMath::Lerp(A.Slide, B.Slide, S);
		P.MagFree = FMath::Lerp(A.Free, B.Free, S);
		P.MagFreePos = FMath::Lerp(A.FreePos, B.FreePos, S);
		P.MagFreeRot = FQuat::Slerp(Q(A.FreeRot), Q(B.FreeRot), S).Rotator();
		P.MagVisible = FMath::Lerp(A.Vis, B.Vis, S);
		P.Bolt = FMath::Lerp(A.Bolt, B.Bolt, S);
		P.LeftOnMag = FMath::Lerp(A.Left, B.Left, S);
		P.Read = FMath::Lerp(A.Read, B.Read, S);

		if (Clip == EClip::Reload && bFromEmpty)
		{
			// The bolt was locked back on the empty magazine: it stays back until the fresh one is home, then the release slaps it forward.
			P.Bolt = 1.f - SmoothStep01((T - 1.22f) / 0.07f);
		}
		return P;
	}

	void FClipPlayer::Start(EClip InClip, float InDurationSeconds, bool bInFromEmpty)
	{
		Clip = InClip;
		Time = 0.f;
		Duration = FMath::Max(InDurationSeconds, 0.1f);
		Fade = 1.f;
		bCancelling = false;
		bFromEmpty = bInFromEmpty;
	}

	void FClipPlayer::Cancel()
	{
		if (Clip != EClip::None) { bCancelling = true; }
	}

	bool FClipPlayer::Tick(float DeltaSeconds)
	{
		if (Clip == EClip::None) { return false; }
		if (bCancelling)
		{
			Fade -= DeltaSeconds / 0.18f;
			if (Fade <= 0.f) { Clip = EClip::None; Fade = 1.f; bCancelling = false; Time = 0.f; }
		}
		else
		{
			Time += DeltaSeconds;
			if (Time >= Duration) { Clip = EClip::None; Time = 0.f; }
		}
		return Clip != EClip::None;
	}

	float FClipPlayer::Weight() const
	{
		if (Clip == EClip::None) { return 0.f; }
		const float In = Time / 0.12f;
		const float Out = (Duration - Time) / 0.22f;
		return SmoothStep01(FMath::Min(In, Out)) * SmoothStep01(Fade);
	}
}
