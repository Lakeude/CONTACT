// CONTACT - ContactSystems: synthesised audio

#include "ContactAudio.h"
#include "ContactFeedback.h"
#include "ContactWeather.h"
#include "ContactLog.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Sound/SoundAttenuation.h"
#include "CollisionQueryParams.h"
#include "GameFramework/Pawn.h"
#include "EngineUtils.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Class.h"
#include "ContactVegetation.h"

namespace ContactAudio
{
	namespace
	{
		constexpr int32 kRate = 32000;

		struct FRng
		{
			uint32 S;
			explicit FRng(uint32 Seed) : S(Seed * 2654435761u + 12345u) {}
			float Next() { S = S * 1664525u + 1013904223u; return static_cast<float>(S >> 8) / 8388608.f - 1.f; }
			float Unit() { return Next() * 0.5f + 0.5f; }
		};

		struct FLP
		{
			float A = 0.f, Z = 0.f;
			explicit FLP(float Cutoff = 1000.f, int32 Rate = kRate) { A = 1.f - FMath::Exp(-2.f * PI * Cutoff / Rate); }
			float Process(float X) { Z += A * (X - Z); return Z; }
		};
		struct FHP
		{
			FLP L;
			explicit FHP(float Cutoff = 1000.f, int32 Rate = kRate) : L(Cutoff, Rate) {}
			float Process(float X) { return X - L.Process(X); }
		};

		// Small Schroeder reverb: four combs and two all-passes.
		struct FReverb
		{
			struct FComb { TArray<float> Buf; int32 I = 0; float Fb; FComb(int32 N, float F) : Fb(F) { Buf.SetNumZeroed(N); } float Process(float X) { const float Y = Buf[I]; Buf[I] = X + Y * Fb; I = (I + 1) % Buf.Num(); return Y; } };
			struct FAllpass { TArray<float> Buf; int32 I = 0; FAllpass(int32 N) { Buf.SetNumZeroed(N); } float Process(float X) { const float B = Buf[I]; const float Y = -X + B; Buf[I] = X + B * 0.5f; I = (I + 1) % Buf.Num(); return Y; } };
			FComb C[4]; FAllpass A[2];
			FReverb(float Decay, float Size = 1.f)
				: C{ FComb(static_cast<int32>(0.0297f * kRate * Size), Decay), FComb(static_cast<int32>(0.0371f * kRate * Size), Decay * 0.98f), FComb(static_cast<int32>(0.0411f * kRate * Size), Decay * 0.96f), FComb(static_cast<int32>(0.0437f * kRate * Size), Decay * 0.94f) }
				, A{ FAllpass(static_cast<int32>(0.005f * kRate)), FAllpass(static_cast<int32>(0.0017f * kRate)) } {}
			float Process(float X)
			{
				float S = 0.f;
				for (FComb& Cb : C) { S += Cb.Process(X); }
				S *= 0.25f;
				for (FAllpass& Ap : A) { S = Ap.Process(S); }
				return S;
			}
		};

		FPcm ToPcm(const TArray<float>& F, float Peak = 0.9f)
		{
			FPcm P; P.SampleRate = kRate;
			float Max = 1e-6f;
			for (float V : F) { Max = FMath::Max(Max, FMath::Abs(V)); }
			const float G = Peak / Max;
			P.Samples.SetNumUninitialized(F.Num());
			const int32 Fade = FMath::Min(F.Num(), kRate / 60);   // ~16 ms fade-out so no sound ends on a click
			for (int32 i = 0; i < F.Num(); ++i)
			{
				const float Tail = i >= F.Num() - Fade ? static_cast<float>(F.Num() - 1 - i) / Fade : 1.f;
				P.Samples[i] = static_cast<int16>(FMath::Clamp(F[i] * G * Tail, -1.f, 1.f) * 32767.f);
			}
			return P;
		}

		FORCEINLINE float T(int32 N) { return static_cast<float>(N) / kRate; }

		TArray<float> Firearm(bool bRifle, int32 Variant)
		{
			FRng R(1000 + Variant);
			const float Len = bRifle ? 1.15f : 0.7f;
			const int32 N = static_cast<int32>(Len * kRate);
			TArray<float> Dry, Out;
			Dry.SetNumZeroed(N); Out.SetNumZeroed(N);
			FHP Crack(bRifle ? 2400.f : 2000.f); FLP Blast(bRifle ? 900.f : 1300.f); FHP Click(3200.f);
			double BoomPhase = 0.0;
			const float CrackTau = bRifle ? 0.0034f : 0.0030f, BlastTau = bRifle ? 0.045f : 0.020f, BoomTau = bRifle ? 0.15f : 0.07f;
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Noise = R.Next();
				float S = Crack.Process(Noise) * FMath::Exp(-t / CrackTau) * (bRifle ? 2.4f : 1.2f);
				S += Blast.Process(Noise) * FMath::Exp(-t / BlastTau) * (bRifle ? 1.4f : 0.9f);
				const float F = (bRifle ? 36.f + 80.f * FMath::Exp(-t / 0.03f) : 70.f + 90.f * FMath::Exp(-t / 0.02f));
				BoomPhase += 2.0 * PI * F / kRate;
				S += static_cast<float>(FMath::Sin(BoomPhase)) * FMath::Exp(-t / BoomTau) * (bRifle ? 1.0f : 0.5f);
				if (t > 0.012f) { S += Click.Process(Noise) * FMath::Exp(-(t - 0.012f) / 0.002f) * 0.12f; }
				Dry[n] = FMath::Tanh(S * 1.4f);
			}
			FReverb Rev(bRifle ? 0.66f : 0.58f, bRifle ? 1.3f : 1.0f);   // open ground: a short slap and tail, not a hall
			for (int32 n = 0; n < N; ++n) { Out[n] = Dry[n] * 0.85f + Rev.Process(Dry[n]) * (bRifle ? 0.55f : 0.4f); }
			return Out;
		}

		/** 12 gauge: a much bigger, slower blast than a rifle (a large bore venting a big powder charge), a deep boom and a heavier slap off the ground.
		    SYNTHESISED: the recorded firearm library holds no shotgun, so there is no recording behind this sound (Docs/ASSETS.md says so). */
		TArray<float> Shotgun(int32 Variant)
		{
			FRng R(3000 + Variant);
			const int32 N = static_cast<int32>(1.4f * kRate);
			TArray<float> Dry, Out;
			Dry.SetNumZeroed(N); Out.SetNumZeroed(N);
			FHP Crack(1800.f); FLP Blast(650.f); FLP Mid(2200.f);
			double BoomPhase = 0.0;
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Noise = R.Next();
				float S = Crack.Process(Noise) * FMath::Exp(-t / 0.0045f) * 2.2f;
				S += Mid.Process(Noise) * FMath::Exp(-t / 0.022f) * 1.2f;
				S += Blast.Process(Noise) * FMath::Exp(-t / 0.07f) * 2.0f;
				const float F = 30.f + 70.f * FMath::Exp(-t / 0.04f);
				BoomPhase += 2.0 * PI * F / kRate;
				S += static_cast<float>(FMath::Sin(BoomPhase)) * FMath::Exp(-t / 0.2f) * 1.5f;
				Dry[n] = FMath::Tanh(S * 1.3f);
			}
			FReverb Rev(0.68f, 1.4f);
			for (int32 n = 0; n < N; ++n) { Out[n] = Dry[n] * 0.85f + Rev.Process(Dry[n]) * 0.55f; }
			return Out;
		}

		TArray<float> Crack(int32 Variant)
		{
			FRng R(2000 + Variant);
			const int32 N = static_cast<int32>(0.22f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FHP H(3500.f); FLP L(9000.f);
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				float S = L.Process(H.Process(R.Next())) * FMath::Exp(-t / 0.0011f);
				// the N-wave: a positive then negative pressure pulse
				S += 0.6f * FMath::Sin(2.f * PI * 1800.f * t) * FMath::Exp(-t / 0.0007f);
				S += 0.08f * R.Next() * FMath::Exp(-t / 0.05f);
				Out[n] = S;
			}
			return Out;
		}

		TArray<float> Step(EContactSurface Surface, int32 Variant)
		{
			FRng R(3000 + Variant * 7 + static_cast<int32>(Surface));
			const int32 N = static_cast<int32>(0.34f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			const float Weight = 0.85f + 0.3f * R.Unit();
			FLP Body(600.f), BodyHi(2500.f), Slosh(600.f); FHP Hi(2500.f); FHP Rustle(4000.f);
			double P1 = 0.0, P2 = 0.0, P3 = 0.0;
			float Stone = 0.f;
			const float F1 = 380.f * (0.9f + 0.2f * R.Unit()), F2 = 1100.f * (0.9f + 0.2f * R.Unit()), F3 = 2300.f * (0.9f + 0.2f * R.Unit());
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Noise = R.Next();
				float S = 0.f;
				switch (Surface)
				{
				case EContactSurface::Concrete: case EContactSurface::Asphalt: case EContactSurface::Stone:
					S = Hi.Process(Noise) * FMath::Exp(-t / 0.014f) * 1.8f + FMath::Sin(2.f * PI * 115.f * t) * FMath::Exp(-t / 0.03f) * 0.12f + Body.Process(Noise) * FMath::Exp(-t / 0.015f) * 0.12f;
					break;
				case EContactSurface::Metal:
					P1 += 2.0 * PI * F1 / kRate; P2 += 2.0 * PI * F2 / kRate; P3 += 2.0 * PI * F3 / kRate;
					S = static_cast<float>(FMath::Sin(P1)) * FMath::Exp(-t / 0.11f) * 0.7f + static_cast<float>(FMath::Sin(P2)) * FMath::Exp(-t / 0.09f) * 1.1f + static_cast<float>(FMath::Sin(P3)) * FMath::Exp(-t / 0.07f) * 1.4f + Hi.Process(Noise) * FMath::Exp(-t / 0.006f) * 1.0f + FMath::Sin(2.f * PI * 130.f * t) * FMath::Exp(-t / 0.04f) * 0.1f;
					break;
				case EContactSurface::Wood:
					S = Body.Process(Noise) * FMath::Exp(-t / 0.05f) * 1.0f + FMath::Sin(2.f * PI * 190.f * t) * FMath::Exp(-t / 0.06f) * 0.8f + FMath::Sin(2.f * PI * 520.f * t) * FMath::Exp(-t / 0.025f) * 0.35f;
					break;
				case EContactSurface::Gravel:
				{
					S = FMath::Sin(2.f * PI * 90.f * t) * FMath::Exp(-t / 0.05f) * 0.5f;
					// a spray of tiny stones
					if (R.Unit() < 0.012f) { Stone = 0.6f + 0.4f * R.Unit(); }
					S += Hi.Process(Noise) * Stone * 0.9f; Stone *= 0.92f;
					S *= FMath::Exp(-t / 0.13f);
					break;
				}
				case EContactSurface::Sand: case EContactSurface::Snow:
					S = Body.Process(Noise) * (0.5f + 0.5f * FMath::Sin(t * 60.f)) * FMath::Exp(-t / 0.09f) * 0.8f + Rustle.Process(Noise) * FMath::Exp(-t / 0.05f) * (Surface == EContactSurface::Snow ? 0.7f : 0.3f);
					break;
				case EContactSurface::Mud: case EContactSurface::ShallowWater:
				{
					Slosh.A = 1.f - FMath::Exp(-2.f * PI * (120.f + 260.f * FMath::Exp(-t / 0.08f)) / kRate);
					S = Slosh.Process(Noise) * 2.2f * FMath::Exp(-t / 0.10f) + FMath::Sin(2.f * PI * (70.f + 40.f * FMath::Exp(-t / 0.05f)) * t) * FMath::Exp(-t / 0.05f) * 0.5f;
					if (Surface == EContactSurface::ShallowWater) { S += Hi.Process(Noise) * FMath::Exp(-t / 0.12f) * 0.5f; }
					break;
				}
				default: // grass / soil: soft thud + rustle
					S = Body.Process(Noise) * FMath::Exp(-t / 0.04f) * 1.1f + FMath::Sin(2.f * PI * 85.f * t) * FMath::Exp(-t / 0.05f) * 0.7f + Rustle.Process(Noise) * FMath::Exp(-t / 0.08f) * 0.18f;
					break;
				}
				// A soft attack so it is a footstep, not a click.
				S *= FMath::Min(1.f, t / 0.003f);
				Out[n] = S * Weight;
			}
			return Out;
		}

		TArray<float> Impact(EContactSurface Surface, int32 Variant)
		{
			TArray<float> S = Step(Surface, Variant + 40);
			FRng R(4000 + Variant);
			FHP Spall(2200.f);
			for (int32 n = 0; n < S.Num(); ++n)
			{
				const float t = T(n);
				S[n] = S[n] * 1.6f + Spall.Process(R.Next()) * FMath::Exp(-t / 0.006f) * 0.9f;
			}
			return S;
		}

		TArray<float> Explosion(int32 Variant)
		{
			FRng R(5000 + Variant);
			const int32 N = static_cast<int32>(4.2f * kRate);
			TArray<float> Dry, Out; Dry.SetNumZeroed(N); Out.SetNumZeroed(N);
			FLP Low(180.f), Mid(900.f); FHP Crackle(2500.f);
			double Ph = 0.0;
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Noise = R.Next();
				Ph += 2.0 * PI * (28.f + 70.f * FMath::Exp(-t / 0.10f)) / kRate;
				float S = static_cast<float>(FMath::Sin(Ph)) * FMath::Exp(-t / 0.55f) * 2.2f;
				S += Low.Process(Noise) * FMath::Exp(-t / 0.35f) * 2.4f + Mid.Process(Noise) * FMath::Exp(-t / 0.12f) * 0.35f;
				S += Crackle.Process(Noise) * FMath::Exp(-t / 0.012f) * 0.2f;
				// falling debris
				if (t > 0.3f && R.Unit() < 0.0015f * FMath::Exp(-(t - 0.3f) / 1.2f)) { Dry[FMath::Min(N - 1, n)] += 0.f; S += R.Next() * 0.6f; }
				Dry[n] = FMath::Tanh(S * 0.9f);
			}
			FReverb Rev(0.9f, 1.8f);
			for (int32 n = 0; n < N; ++n) { Out[n] = Dry[n] * 0.7f + Rev.Process(Dry[n]) * 0.7f; }
			return Out;
		}

		TArray<float> Debris(int32 Variant)
		{
			FRng R(6000 + Variant);
			const int32 N = static_cast<int32>(1.1f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FHP H(1200.f); FLP L(4500.f);
			float Hit = 0.f;
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				if (R.Unit() < 0.004f * FMath::Exp(-t / 0.5f) + (n < 40 ? 0.2f : 0.f)) { Hit = 0.4f + 0.6f * R.Unit(); }
				Out[n] = L.Process(H.Process(R.Next())) * Hit * 1.5f + FMath::Sin(2.f * PI * (110.f + 80.f * R.Unit()) * t) * Hit * 0.2f;
				Hit *= 0.9f;
			}
			return Out;
		}

		TArray<float> Squelch(int32 Variant)
		{
			FRng R(7000 + Variant);
			const int32 N = static_cast<int32>(0.3f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FHP H(300.f); FLP L(3000.f);
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				float S = L.Process(H.Process(R.Next())) * FMath::Exp(-t / 0.07f) * 1.4f;
				if (t > 0.03f && t < 0.09f) { S += FMath::Sin(2.f * PI * 1250.f * t) * 0.35f * FMath::Min(1.f, (0.09f - t) / 0.01f); }
				Out[n] = S;
			}
			return Out;
		}

		/** The ring in the ears after a blast: two high tones that swell in and die away over about three seconds. Synthesised (no recording). */
		TArray<float> Ringing()
		{
			const int32 N = static_cast<int32>(3.2f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Env = (1.f - FMath::Exp(-t / 0.08f)) * FMath::Exp(-t / 1.1f);
				Out[n] = Env * (FMath::Sin(2.f * PI * 4100.f * t) + 0.45f * FMath::Sin(2.f * PI * 6350.f * t + 0.7f));
			}
			return Out;
		}
		TArray<float> Click()
		{
			const int32 N = static_cast<int32>(0.07f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			for (int32 n = 0; n < N; ++n) { const float t = T(n); Out[n] = FMath::Sin(2.f * PI * 1850.f * t) * FMath::Exp(-t / 0.012f) + 0.3f * FMath::Sin(2.f * PI * 3700.f * t) * FMath::Exp(-t / 0.006f); }
			return Out;
		}

		TArray<float> Reload(int32 Variant)
		{
			FRng R(8000 + Variant);
			const int32 N = static_cast<int32>(1.1f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FHP H(2000.f); FLP L(700.f);
			auto Event = [&](float At, float Amp, float Ring)
			{
				for (int32 n = static_cast<int32>(At * kRate); n < N; ++n)
				{
					const float t = T(n) - At;
					if (t > 0.2f) { break; }
					Out[n] += (H.Process(R.Next()) * FMath::Exp(-t / 0.003f) + L.Process(R.Next()) * FMath::Exp(-t / 0.02f) * 0.6f + FMath::Sin(2.f * PI * Ring * t) * FMath::Exp(-t / 0.05f) * 0.3f) * Amp;
				}
			};
			Event(0.05f, 0.7f, 900.f);   // magazine release
			Event(0.30f, 0.5f, 1300.f);  // magazine out
			Event(0.62f, 0.9f, 700.f);   // magazine in
			Event(0.88f, 1.0f, 1500.f);  // bolt
			return Out;
		}

		TArray<float> Breath(int32 Variant)
		{
			FRng R(9000 + Variant);
			const int32 N = static_cast<int32>(1.9f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FLP L(1700.f); FHP H(350.f);
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float In = t < 0.8f ? FMath::Sin(PI * t / 0.8f) : 0.f;
				const float Ex = (t > 0.95f && t < 1.85f) ? FMath::Sin(PI * (t - 0.95f) / 0.9f) : 0.f;
				Out[n] = L.Process(H.Process(R.Next())) * (In * 0.6f + Ex * 0.9f);
			}
			return Out;
		}

		/** Fallback thunder: a sharp crack that falls into a long, low, rolling rumble. */
		TArray<float> Thunder(int32 Variant)
		{
			FRng R(9500 + Variant);
			const int32 N = static_cast<int32>(6.f * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FLP Rumble(110.f), Body(380.f); FHP Crack(1800.f);
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Roll = 0.55f + 0.45f * FMath::Sin(2.f * PI * (0.9f + 0.3f * Variant) * t + Variant);
				const float Env = FMath::Exp(-t / 1.9f) * Roll;
				Out[n] = Rumble.Process(R.Next()) * 5.f * Env + Body.Process(R.Next()) * 1.2f * FMath::Exp(-t / 0.7f) + Crack.Process(R.Next()) * 0.5f * FMath::Exp(-t / 0.05f);
			}
			return Out;
		}

		/** Flesh impact of a round. PreferTag = Head/Neck/Torso/ArmL/ArmR/LegL/LegR. Sharp crack + wet thud. */
		TArray<float> BodyHit(int32 Variant, const FString& Region)
		{
			const uint32 RegionSeed = GetTypeHash(Region.IsEmpty() ? FString(TEXT("Torso")) : Region);
			FRng R(11000 + Variant * 97 + (RegionSeed & 0xffff));
			const bool bHead = Region.Contains(TEXT("Head"));
			const bool bNeck = Region.Contains(TEXT("Neck"));
			const bool bLimb = Region.Contains(TEXT("Arm")) || Region.Contains(TEXT("Leg"));
			const float BodyHz = bHead ? 480.f : (bNeck ? 220.f : (bLimb ? 260.f : 140.f));
			const float CrackHz = bHead ? 4800.f : (bNeck ? 3600.f : (bLimb ? 3000.f : 2200.f));
			const float Len = bHead ? 0.20f : (bNeck ? 0.26f : (bLimb ? 0.30f : 0.38f));
			const int32 N = static_cast<int32>(Len * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FLP Meat(BodyHz); FLP Thud(70.f + 20.f * R.Unit()); FHP Crack(CrackHz); FHP Spray(5500.f + 80.f * (Variant % 5));
			const float Wet = 0.55f + 0.40f * R.Unit();
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float Noise = R.Next();
				// Sub hit (bullet stopping in tissue) + mid meat slap + bright entry crack + short blood spray.
				float S = Thud.Process(Noise) * FMath::Exp(-t / 0.028f) * (1.8f + 0.6f * Wet);
				S += Meat.Process(Noise) * FMath::Exp(-t / (0.045f + 0.025f * Wet)) * (1.5f + Wet);
				S += Crack.Process(Noise) * FMath::Exp(-t / 0.006f) * (bHead ? 1.35f : 0.95f);
				S += Spray.Process(Noise) * FMath::Exp(-t / 0.035f) * Wet * 0.55f;
				if (t < 0.010f) { S += FMath::Sin(2.f * PI * (110.f + 40.f * R.Unit()) * t) * FMath::Exp(-t / 0.0045f) * 1.1f; }
				S *= FMath::Min(1.f, t / 0.0012f);
				Out[n] = S;
			}
			return Out;
		}

		/** Wet gargle / liquid throat — PreferTag Gargle (neck always; head by chance at the call site). */
		TArray<float> BodyGargle(int32 Variant)
		{
			FRng R(17000 + Variant * 149);
			const float Len = 0.7f + 0.55f * R.Unit();
			const float BubbleHz = 11.f + 9.f * R.Unit();
			const float BaseF0 = 70.f + 45.f * R.Unit();
			const float Gain = 1.15f + 0.35f * R.Unit();
			const int32 N = static_cast<int32>(Len * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FLP Throat(380.f + 100.f * R.Unit()); FLP Wet(160.f); FHP Splash(2400.f + 600.f * R.Unit()); FHP Foam(4800.f);
			double Ph = 0.0;
			float NextPop = 0.03f + 0.05f * R.Unit();
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				// Slow throat warble + faster bubble modulation (gargling water).
				const float Gargle = 0.55f + 0.45f * FMath::Sin(2.f * PI * BubbleHz * t + 0.7f * FMath::Sin(2.f * PI * 3.2f * t));
				const float F0 = BaseF0 * (0.85f + 0.35f * Gargle);
				Ph += 2.0 * PI * F0 / kRate;
				const float Pulse = FMath::Max(0.f, static_cast<float>(FMath::Sin(Ph)));
				float S = Throat.Process(Pulse * Pulse * Pulse) * Gargle;
				S += Wet.Process(R.Next()) * (0.45f + 0.4f * Gargle);
				S += Splash.Process(R.Next()) * 0.28f * Gargle;
				S += Foam.Process(R.Next()) * 0.12f * Gargle;
				if (t >= NextPop && t < NextPop + 0.035f)
				{
					const float U = (t - NextPop) / 0.035f;
					S += R.Next() * FMath::Sin(PI * U) * 1.1f; // bubble burst
					if (U > 0.92f) { NextPop = t + 0.04f + 0.09f * R.Unit(); }
				}
				const float Env = FMath::Min(1.f, t / 0.04f) * FMath::Exp(-FMath::Max(0.f, t - Len * 0.6f) / 0.2f);
				Out[n] = S * Env * Gain;
			}
			return Out;
		}

		/** Hurt vocalisation. PreferTag Gargle → wet gargle; else pain cry. */
		TArray<float> BodyHurt(int32 Variant, const FString& Region)
		{
			const uint32 RegionSeed = GetTypeHash(Region.IsEmpty() ? FString(TEXT("Torso")) : Region);
			FRng R(13000 + Variant * 131 + (RegionSeed & 0xffff));
			if (Region.Contains(TEXT("Gargle")) || Region.Contains(TEXT("Neck")))
			{
				return BodyGargle(Variant);
			}
			const bool bHead = Region.Contains(TEXT("Head"));
			const bool bLimb = Region.Contains(TEXT("Arm")) || Region.Contains(TEXT("Leg"));
			// Harsh, strained pain: higher pitch, longer cry, rough harmonics, breath noise — much more agonised than a short grunt.
			const float Fund = bHead ? (420.f + 120.f * R.Unit()) : (bLimb ? (280.f + 110.f * R.Unit()) : (210.f + 95.f * R.Unit()));
			const float Len = 0.55f + 0.55f * R.Unit() + (bHead ? 0.25f : 0.12f);
			const float Gain = 1.55f + 0.55f * R.Unit();
			const int32 N = static_cast<int32>(Len * kRate);
			TArray<float> Out; Out.SetNumZeroed(N);
			FLP Form(Fund * 1.55f); FLP Chest(110.f); FHP Air(2800.f + 400.f * R.Unit()); FHP Edge(5200.f);
			double Ph = 0.0;
			const float Vibr = 7.f + 10.f * R.Unit();
			const float Rough = 28.f + 40.f * R.Unit();
			for (int32 n = 0; n < N; ++n)
			{
				const float t = T(n);
				const float U = FMath::Clamp(t / Len, 0.f, 1.f);
				const float Env = FMath::Sin(PI * FMath::Pow(U, 0.65f)) * FMath::Exp(-t / (0.28f + 0.22f * R.Unit()));
				const float Strain = 1.f + 0.18f * FMath::Sin(2.f * PI * Vibr * t) + 0.22f * FMath::Exp(-t / 0.08f);
				const float F0 = Fund * Strain;
				Ph += 2.0 * PI * F0 / kRate;
				float S = static_cast<float>(FMath::Sin(Ph)) * 0.5f;
				S += static_cast<float>(FMath::Sin(Ph * 2.0)) * 0.32f + static_cast<float>(FMath::Sin(Ph * 3.0)) * 0.18f;
				S += static_cast<float>(FMath::Sin(Ph * 4.5)) * 0.08f;
				S *= 1.f + 0.35f * FMath::Sin(2.f * PI * Rough * t); // roughness / vocal fry
				S = Form.Process(S) + Chest.Process(R.Next()) * 0.25f * Env;
				S += Air.Process(R.Next()) * 0.22f * Env + Edge.Process(R.Next()) * 0.1f * Env;
				Out[n] = S * Env * Gain;
			}
			return Out;
		}

		void FFT(TArray<TPair<float, float>>& A)
		{
			const int32 N = A.Num();
			for (int32 i = 1, j = 0; i < N; ++i)
			{
				int32 Bit = N >> 1;
				for (; j & Bit; Bit >>= 1) { j ^= Bit; }
				j ^= Bit;
				if (i < j) { Swap(A[i], A[j]); }
			}
			for (int32 Len = 2; Len <= N; Len <<= 1)
			{
				const float Ang = -2.f * PI / Len;
				const float Wr = FMath::Cos(Ang), Wi = FMath::Sin(Ang);
				for (int32 i = 0; i < N; i += Len)
				{
					float Cr = 1.f, Ci = 0.f;
					for (int32 k = 0; k < Len / 2; ++k)
					{
						const TPair<float, float> U = A[i + k];
						const TPair<float, float> V(A[i + k + Len / 2].Key * Cr - A[i + k + Len / 2].Value * Ci, A[i + k + Len / 2].Key * Ci + A[i + k + Len / 2].Value * Cr);
						A[i + k] = TPair<float, float>(U.Key + V.Key, U.Value + V.Value);
						A[i + k + Len / 2] = TPair<float, float>(U.Key - V.Key, U.Value - V.Value);
						const float Nr = Cr * Wr - Ci * Wi; Ci = Cr * Wi + Ci * Wr; Cr = Nr;
					}
				}
			}
		}
	}

	const TCHAR* Name(ESound S)
	{
		static const TCHAR* N[] = { TEXT("RifleShot"), TEXT("PistolShot"), TEXT("BulletCrack"), TEXT("Footstep"), TEXT("BulletImpact"), TEXT("Explosion"), TEXT("DebrisCrash"), TEXT("RadioSquelch"), TEXT("UIClick"), TEXT("Reload"), TEXT("Breath"), TEXT("Thunder"), TEXT("ShotgunShot"), TEXT("Ringing"), TEXT("BodyHit"), TEXT("BodyHurt") };
		return N[static_cast<int32>(S)];
	}

	float ShotLoudness(ESound Sound)
	{
		switch (Sound)
		{
		case ESound::RifleShot: case ESound::PistolShot: case ESound::ShotgunShot: return 5.60f;
		case ESound::BulletCrack: case ESound::Explosion: return 1.62f;
		default: return 1.f;
		}
	}

	float DistanceGain(ESound Sound, float DistanceCm)
	{
		const bool bShot = Sound == ESound::RifleShot || Sound == ESound::PistolShot || Sound == ESound::ShotgunShot || Sound == ESound::BulletCrack || Sound == ESound::Explosion;
		const float NearCm = bShot ? 1200.f : 400.f;          // full level inside 12 m for a gunshot, 4 m otherwise
		const float FarCm = bShot ? 58000.f : 22000.f;        // gunshots fade out by 580 m; smaller sounds by 220 m
		if (DistanceCm <= NearCm) { return 1.f; }
		if (DistanceCm >= FarCm) { return 0.f; }
		const float T = (DistanceCm - NearCm) / (FarCm - NearCm);
		// Inverse-distance falloff: a street away is clearly quieter, a couple of hundred metres is a faint report, past ~580 m it is gone.
		const float Inv = FMath::Pow(NearCm / FMath::Max(DistanceCm, 1.f), 1.05f);
		const float Tail = FMath::Square(1.f - T);
		return FMath::Clamp(FMath::Lerp(Inv, Tail, 0.22f), 0.f, 1.f);
	}

	static FPcm SynthesizeTagged(ESound Sound, EContactSurface Surface, int32 Variant, const FString& PreferTag)
	{
		switch (Sound)
		{
		case ESound::RifleShot: return ToPcm(Firearm(true, Variant));
		case ESound::PistolShot: return ToPcm(Firearm(false, Variant), 0.8f);
		case ESound::BulletCrack: return ToPcm(Crack(Variant), 0.75f);
		case ESound::Footstep: return ToPcm(Step(Surface, Variant), 0.6f);
		case ESound::BulletImpact: return ToPcm(Impact(Surface, Variant), 0.8f);
		case ESound::Explosion: return ToPcm(Explosion(Variant), 0.95f);
		case ESound::DebrisCrash: return ToPcm(Debris(Variant), 0.8f);
		case ESound::RadioSquelch: return ToPcm(Squelch(Variant), 0.6f);
		case ESound::UIClick: return ToPcm(Click(), 0.5f);
		case ESound::Reload: return ToPcm(Reload(Variant), 0.7f);
		case ESound::Thunder: return ToPcm(Thunder(Variant), 0.9f);
		case ESound::ShotgunShot: return ToPcm(Shotgun(Variant), 0.95f);
		case ESound::Ringing: return ToPcm(Ringing(), 0.35f);
		case ESound::BodyHit: return ToPcm(BodyHit(Variant, PreferTag), 1.05f);
		case ESound::BodyHurt: return ToPcm(BodyHurt(Variant, PreferTag), 1.15f);
		default: return ToPcm(Breath(Variant), 0.4f);
		}
	}

	FPcm Synthesize(ESound Sound, EContactSurface Surface, int32 Variant)
	{
		return SynthesizeTagged(Sound, Surface, Variant, FString());
	}

	float RmsDb(const FPcm& P)
	{
		if (P.Samples.Num() == 0) { return -120.f; }
		double S = 0; for (int16 V : P.Samples) { S += static_cast<double>(V) * V; }
		return 20.f * FMath::LogX(10.f, FMath::Max(static_cast<float>(FMath::Sqrt(S / P.Samples.Num()) / 32768.0), 1e-6f));
	}
	float PeakDb(const FPcm& P)
	{
		int32 M = 0; for (int16 V : P.Samples) { M = FMath::Max(M, FMath::Abs(static_cast<int32>(V))); }
		return 20.f * FMath::LogX(10.f, FMath::Max(M / 32768.f, 1e-6f));
	}
	float SpectralCentroidHz(const FPcm& P)
	{
		// Welch average of the power spectrum over the whole sound (Hann windows of 4096 samples, 50% overlap), then the power-weighted mean frequency.
		const int32 N = 4096;
		if (P.Samples.Num() < N) { return 0.f; }
		TArray<double> Power; Power.SetNumZeroed(N / 2);
		for (int32 Start = 0; Start + N <= P.Samples.Num(); Start += N / 2)
		{
			TArray<TPair<float, float>> A; A.SetNum(N);
			for (int32 i = 0; i < N; ++i) { const float W = 0.5f - 0.5f * FMath::Cos(2.f * PI * i / (N - 1)); A[i] = TPair<float, float>(P.Samples[Start + i] * W, 0.f); }
			FFT(A);
			for (int32 k = 1; k < N / 2; ++k) { Power[k] += static_cast<double>(A[k].Key) * A[k].Key + static_cast<double>(A[k].Value) * A[k].Value; }
		}
		double Num = 0, Den = 0;
		for (int32 k = 1; k < N / 2; ++k) { Num += Power[k] * k * P.SampleRate / N; Den += Power[k]; }
		return Den > 0 ? static_cast<float>(Num / Den) : 0.f;
	}
	bool SaveWav(const FPcm& P, const FString& Path)
	{
		TArray<uint8> B;
		auto W32 = [&B](uint32 V) { B.Append(reinterpret_cast<uint8*>(&V), 4); };
		auto W16 = [&B](uint16 V) { B.Append(reinterpret_cast<uint8*>(&V), 2); };
		const uint32 DataBytes = P.Samples.Num() * 2;
		B.Append(reinterpret_cast<const uint8*>("RIFF"), 4); W32(36 + DataBytes);
		B.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8); W32(16); W16(1); W16(1); W32(P.SampleRate); W32(P.SampleRate * 2); W16(2); W16(16);
		B.Append(reinterpret_cast<const uint8*>("data"), 4); W32(DataBytes);
		B.Append(reinterpret_cast<const uint8*>(P.Samples.GetData()), DataBytes);
		return FFileHelper::SaveArrayToFile(B, *Path);
	}

	bool LoadWav(const FString& Path, FPcm& Out)
	{
		TArray<uint8> B;
		if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 44 || FMemory::Memcmp(B.GetData(), "RIFF", 4) != 0 || FMemory::Memcmp(B.GetData() + 8, "WAVE", 4) != 0) { return false; }
		auto R16 = [&B](int32 O) { return static_cast<uint16>(B[O] | (B[O + 1] << 8)); };
		auto R32 = [&B](int32 O) { return static_cast<uint32>(B[O] | (B[O + 1] << 8) | (B[O + 2] << 16) | (static_cast<uint32>(B[O + 3]) << 24)); };
		int32 Channels = 0, Bits = 0, Rate = 0, Format = 0;
		int32 Pos = 12;
		while (Pos + 8 <= B.Num())
		{
			const uint32 Size = R32(Pos + 4);
			if (FMemory::Memcmp(B.GetData() + Pos, "fmt ", 4) == 0 && Pos + 8 + 16 <= B.Num())
			{
				Format = R16(Pos + 8); Channels = R16(Pos + 10); Rate = static_cast<int32>(R32(Pos + 12)); Bits = R16(Pos + 22);
			}
			else if (FMemory::Memcmp(B.GetData() + Pos, "data", 4) == 0)
			{
				if (Format != 1 || Bits != 16 || Channels < 1 || Channels > 2 || Rate < 4000) { return false; }
				const int32 Avail = FMath::Min<int64>(Size, B.Num() - (Pos + 8));
				const int32 Frames = Avail / (2 * Channels);
				Out.SampleRate = Rate;
				Out.Samples.SetNumUninitialized(Frames);
				for (int32 i = 0; i < Frames; ++i)
				{
					int32 Sum = 0;
					for (int32 c = 0; c < Channels; ++c) { Sum += static_cast<int16>(R16(Pos + 8 + (i * Channels + c) * 2)); }
					Out.Samples[i] = static_cast<int16>(Sum / Channels);
				}
				return Frames > 0;
			}
			Pos += 8 + static_cast<int32>((Size + 1) & ~1u);
		}
		return false;
	}

	FBank& FBank::Get()
	{
		static FBank Instance;
		return Instance;
	}

	FString FBank::Directory() { return FPaths::ProjectContentDir() / TEXT("Audio"); }

	void FBank::EnsureLoaded()
	{
		FScopeLock L(&Lock);
		if (bLoaded) { return; }
		bLoaded = true;
		Entries.Reset();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *(Directory() / TEXT("manifest.json")))) { return; }
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()) { return; }
		const TArray<TSharedPtr<FJsonValue>>* Clips = nullptr;
		if (!Root->TryGetArrayField(TEXT("clips"), Clips)) { return; }
		const UEnum* SurfaceEnum = StaticEnum<EContactSurface>();
		for (const TSharedPtr<FJsonValue>& V : *Clips)
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (!V->TryGetObject(O)) { continue; }
			FEntry E;
			FString SurfaceName;
			(*O)->TryGetStringField(TEXT("sound"), E.Sound);
			(*O)->TryGetStringField(TEXT("surface"), SurfaceName);
			(*O)->TryGetStringField(TEXT("file"), E.File);
			(*O)->TryGetStringField(TEXT("tag"), E.Tag);
			double D = 0;
			if ((*O)->TryGetNumberField(TEXT("gain"), D)) { E.Gain = static_cast<float>(D); }
			if ((*O)->TryGetNumberField(TEXT("minDistCm"), D)) { E.MinDistCm = static_cast<float>(D); }
			if ((*O)->TryGetNumberField(TEXT("maxDistCm"), D)) { E.MaxDistCm = static_cast<float>(D); }
			E.Name = FPaths::GetBaseFilename(E.File);
			E.bAnySurface = SurfaceName == TEXT("*");
			if (!E.bAnySurface)
			{
				const int64 Val = SurfaceEnum ? SurfaceEnum->GetValueByNameString(SurfaceName) : INDEX_NONE;
				if (Val == INDEX_NONE) { continue; }
				E.Surface = static_cast<EContactSurface>(Val);
			}
			if (!E.Sound.IsEmpty() && !E.File.IsEmpty()) { Entries.Add(MoveTemp(E)); }
		}
	}

	bool FBank::IsAvailable() { EnsureLoaded(); return Entries.Num() > 0; }
	int32 FBank::ClipCount() { EnsureLoaded(); return Entries.Num(); }

	void FBank::Reload()
	{
		FScopeLock L(&Lock);
		bLoaded = false;
		Entries.Reset();
		LastPicked.Reset();
	}

	FPcmPtr FBank::Load(FEntry& E)
	{
		if (E.Pcm.IsValid() || E.bFailed) { return E.Pcm; }
		TSharedRef<FPcm, ESPMode::ThreadSafe> P = MakeShared<FPcm, ESPMode::ThreadSafe>();
		if (LoadWav(Directory() / E.File, *P)) { E.Pcm = P; }
		else { E.bFailed = true; UE_LOG(LogContact, Warning, TEXT("Audio: could not read %s"), *E.File); }
		return E.Pcm;
	}

	namespace
	{
		// Where a surface has no recording of its own, the nearest one that has.
		void SurfaceChain(EContactSurface In, TArray<EContactSurface, TInlineAllocator<4>>& Out)
		{
			Out.Add(In);
			switch (In)
			{
			case EContactSurface::Asphalt: Out.Add(EContactSurface::Concrete); Out.Add(EContactSurface::Stone); break;
			case EContactSurface::Concrete: Out.Add(EContactSurface::Stone); break;
			case EContactSurface::Default: Out.Add(EContactSurface::Soil); break;
			case EContactSurface::Grass: Out.Add(EContactSurface::Soil); break;
			case EContactSurface::Mud: Out.Add(EContactSurface::Soil); break;
			case EContactSurface::Snow: Out.Add(EContactSurface::Soil); break;
			case EContactSurface::Glass: Out.Add(EContactSurface::Metal); break;
			case EContactSurface::Wood: Out.Add(EContactSurface::Soil); break;
			default: break;
			}
		}
	}

	int32 FBank::CountFor(ESound Sound, EContactSurface Surface)
	{
		EnsureLoaded();
		FScopeLock L(&Lock);
		TArray<EContactSurface, TInlineAllocator<4>> Chain; SurfaceChain(Surface, Chain);
		const FString SoundName = Name(Sound);
		for (EContactSurface S : Chain)
		{
			int32 N = 0;
			for (const FEntry& E : Entries) { if (E.Sound == SoundName && !E.bAnySurface && E.Surface == S) { ++N; } }
			if (N > 0) { return N; }
		}
		int32 N = 0;
		for (const FEntry& E : Entries) { if (E.Sound == SoundName && E.bAnySurface) { ++N; } }
		return N;
	}

	FPcmPtr FBank::Pick(ESound Sound, EContactSurface Surface, float DistanceCm, float* OutGain, const TCHAR* PreferTag)
	{
		EnsureLoaded();
		FScopeLock L(&Lock);
		TArray<EContactSurface, TInlineAllocator<4>> Chain; SurfaceChain(Surface, Chain);
		const FString SoundName = Name(Sound);
		const FString Tag = PreferTag ? FString(PreferTag) : FString();
		TArray<int32> Candidates;
		auto Collect = [&](bool bAny, EContactSurface S, bool bFilterDistance, bool bRequireTag)
		{
			Candidates.Reset();
			for (int32 i = 0; i < Entries.Num(); ++i)
			{
				const FEntry& E = Entries[i];
				if (E.Sound != SoundName || E.bFailed || E.bAnySurface != bAny || (!bAny && E.Surface != S)) { continue; }
				if (bRequireTag && (Tag.IsEmpty() || E.Tag != Tag)) { continue; }
				if (!bRequireTag && !E.Tag.IsEmpty() && !Tag.IsEmpty()) { continue; }   // untagged pool when looking for generics
				if (bFilterDistance && (DistanceCm < E.MinDistCm || (E.MaxDistCm > 0.f && DistanceCm > E.MaxDistCm))) { continue; }
				Candidates.Add(i);
			}
		};
		auto TryPool = [&](bool bRequireTag) -> bool
		{
			for (EContactSurface S : Chain)
			{
				Collect(false, S, true, bRequireTag);
				if (Candidates.Num() == 0) { Collect(false, S, false, bRequireTag); }
				if (Candidates.Num() > 0) { return true; }
			}
			Collect(true, EContactSurface::Default, true, bRequireTag);
			if (Candidates.Num() == 0) { Collect(true, EContactSurface::Default, false, bRequireTag); }
			return Candidates.Num() > 0;
		};
		if (!Tag.IsEmpty()) { TryPool(true); }
		if (Candidates.Num() == 0) { TryPool(false); }
		if (Candidates.Num() == 0) { return nullptr; }

		const uint32 Key = (static_cast<uint32>(Sound) << 8) | static_cast<uint32>(Surface) ^ GetTypeHash(Tag);
		int32 PickIdx = Candidates[0];
		Rng = Rng * 1664525u + 1013904223u;
		if (Candidates.Num() > 1)
		{
			const int32* Last = LastPicked.Find(Key);
			do { Rng = Rng * 1664525u + 1013904223u; PickIdx = Candidates[(Rng >> 8) % Candidates.Num()]; } while (Last && PickIdx == *Last);
		}
		LastPicked.Add(Key, PickIdx);
		FEntry& E = Entries[PickIdx];
		FPcmPtr P = Load(E);
		if (!P.IsValid()) { return nullptr; }
		if (OutGain) { *OutGain = E.Gain; }
		return P;
	}

	FPcmPtr FBank::Group(const FString& Sound, const FString& NameOnly)
	{
		EnsureLoaded();
		FScopeLock L(&Lock);
		for (FEntry& E : Entries) { if (E.Sound == Sound && E.Name == NameOnly) { return Load(E); } }
		return nullptr;
	}

	void FEngineSynth::Generate(int16* Out, int32 Count, int32 Rate)
	{
		if (bHelicopter)
		{
			// Turbine whine + main-rotor blade slap + light tail-rotor buzz. Rpm is mapped from rotor speed (idle..redline).
			const float RotorNorm = FMath::Clamp((Rpm - 700.f) / 4500.f, 0.f, 1.f);
			const float BladeHz = FMath::Lerp(12.f, 28.f, RotorNorm);     // ~4 blades * rev/s
			const float TurbineHz = FMath::Lerp(280.f, 920.f, RotorNorm);
			const float TailHz = FMath::Lerp(55.f, 140.f, RotorNorm);
			const float Cut = FMath::Lerp(900.f, 3800.f, RotorNorm + Throttle * 0.2f);
			const float A = 1.f - FMath::Exp(-2.f * PI * Cut / Rate);
			const float Amp = 0.35f + 0.55f * RotorNorm + 0.2f * Throttle;
			for (int32 i = 0; i < Count; ++i)
			{
				RotorPhase += BladeHz / Rate;
				TailPhase += TailHz / Rate;
				Phase += TurbineHz / Rate;
				if (RotorPhase > 1e6) { RotorPhase -= 1e6; }
				if (TailPhase > 1e6) { TailPhase -= 1e6; }
				if (Phase > 1e6) { Phase -= 1e6; }
				Rng = Rng * 1664525u + 1013904223u;
				const float Noise = static_cast<float>(Rng >> 8) / 8388608.f - 1.f;
				const float Slap = FMath::Pow(FMath::Abs(FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(RotorPhase)))), 8.f);
				const float Whoosh = FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(RotorPhase))) * 0.15f;
				const float Turbine = FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(Phase))) * 0.35f
					+ 0.18f * FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(Phase * 2.0)))
					+ 0.08f * FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(Phase * 3.0)));
				const float Tail = FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(TailPhase))) * 0.12f;
				float S = Slap * 0.85f + Whoosh + Turbine + Tail + Noise * (0.08f + 0.18f * RotorNorm);
				LP1 += A * (S - LP1);
				RotorLP += (1.f - FMath::Exp(-2.f * PI * 180.f / Rate)) * (Slap - RotorLP);
				float Mixed = (LP1 * 0.75f + RotorLP * 0.55f) * Amp;
				Out[i] = static_cast<int16>(FMath::Clamp(Mixed, -1.f, 1.f) * 28000.f);
			}
			return;
		}
		// Recorded body: the two loops either side of the current RPM, each pitched to the RPM and cross-faded.
		const int32 NLoops = Loops.Num();
		const bool bRecorded = NLoops >= 2 && Loops[0].IsValid();
		float Frac = 0.f; double StepA = 0.0, StepB = 0.0;
		if (bRecorded)
		{
			const float T = FMath::Clamp((Rpm - 800.f) / 4700.f, 0.f, 1.f) * (NLoops - 1);
			const int32 I = FMath::Min(static_cast<int32>(T), NLoops - 2);
			Frac = T - I;
			ReaderA.SetClip(Loops[I]); ReaderB.SetClip(Loops[I + 1]);
			auto Nominal = [NLoops](int32 K) { return 800.f + 4700.f * K / (NLoops - 1); };
			StepA = static_cast<double>(Loops[I]->SampleRate) / Rate * FMath::Clamp(Rpm / Nominal(I), 0.5f, 2.5f);
			StepB = static_cast<double>(Loops[I + 1]->SampleRate) / Rate * FMath::Clamp(Rpm / Nominal(I + 1), 0.5f, 2.5f);
		}
		const float Fire = FMath::Max(Rpm, 300.f) / 60.f * Cylinders * 0.5f;
		const float Cut = FMath::Lerp(600.f, 3200.f, FMath::Clamp((Rpm - 700.f) / 4500.f, 0.f, 1.f) + Throttle * 0.3f);
		const float A = 1.f - FMath::Exp(-2.f * PI * Cut / Rate);
		const float Amp = 0.25f + 0.5f * Throttle + 0.15f * FMath::Clamp(Rpm / 6000.f, 0.f, 1.f);
		for (int32 i = 0; i < Count; ++i)
		{
			Phase += Fire / Rate;
			if (Phase > 1e6) { Phase -= 1e6; }
			float S = 0.f;
			for (int32 k = 1; k <= 12; ++k) { S += FMath::Sin(2.f * PI * static_cast<float>(FMath::Frac(Phase * k)) + k * 0.7f) / FMath::Pow(static_cast<float>(k), 0.85f); }
			Rng = Rng * 1664525u + 1013904223u;
			const float Noise = static_cast<float>(Rng >> 8) / 8388608.f - 1.f;
			S = S * 0.25f + Noise * (0.05f + 0.25f * Throttle);
			LP1 += A * (S - LP1);
			LP2 += A * (LP1 - LP2);
			float Mixed = LP2 * Amp;
			if (bRecorded)
			{
				const float Real = ReaderA.Read(StepA) * (1.f - Frac) + ReaderB.Read(StepB) * Frac;
				Mixed = Mixed * 0.55f + Real * (0.55f + 0.45f * Throttle);
			}
			Out[i] = static_cast<int16>(FMath::Clamp(Mixed, -1.f, 1.f) * 28000.f);
		}
	}

	FAmbientSynth::FMix FAmbientSynth::MixForWeather() const
	{
		const float W = FMath::Clamp(WindSpeedMS / 15.f, 0.f, 1.f);
		const float R = FMath::Clamp(RainMmPerHour / 10.f, 0.f, 1.f);
		const float Calm = (1.f - W) * (1.f - FMath::Clamp(RainMmPerHour / 1.5f, 0.f, 1.f));   // birds and insects fall silent in wind and rain
		FMix M;
		M.Wind = 0.10f + 0.90f * FMath::Pow(W, 0.8f);
		M.Rain = R;
		M.Birds = FMath::Clamp(Daylight, 0.f, 1.f) * FMath::Square(Calm) * 0.55f;
		M.Crickets = (1.f - FMath::Clamp(Daylight, 0.f, 1.f)) * Calm * 0.55f;
		return M;
	}

	void FAmbientSynth::Generate(int16* Out, int32 Count, int32 Rate)
	{
		if (HasRecordings())
		{
			const FMix M = MixForWeather();
			const float HeavyFrac = FMath::Clamp((RainMmPerHour - 3.f) / 8.f, 0.f, 1.f);
			const float WindFrac = 0.5f + 0.5f * FMath::Sin(static_cast<float>(GustPhase) * 0.05f);   // the two wind takes drift into each other
			const float K = 1.f - FMath::Exp(-1.f / (1.2f * Rate));                                      // ~1.2 s smoothing of the gains
			for (int32 i = 0; i < Count; ++i)
			{
				GustPhase += 1.0 / Rate;
				SmoothWind += K * (M.Wind - SmoothWind); SmoothRain += K * (M.Rain - SmoothRain);
				SmoothBirds += K * (M.Birds - SmoothBirds); SmoothCrickets += K * (M.Crickets - SmoothCrickets);
				auto Step = [Rate](const FLoopReader& R) { return R.Clip.IsValid() ? static_cast<double>(R.Clip->SampleRate) / Rate : 0.0; };
				float S = (WindA.Read(Step(WindA)) * (1.f - WindFrac) + WindB.Read(Step(WindB)) * WindFrac) * SmoothWind * 5.f;
				S += (RainLight.Read(Step(RainLight)) * (1.f - HeavyFrac) + RainHeavy.Read(Step(RainHeavy)) * HeavyFrac) * SmoothRain * 6.f;
				S += Birds.Read(Step(Birds)) * SmoothBirds * 5.f + Crickets.Read(Step(Crickets)) * SmoothCrickets * 5.f;
				Out[i] = static_cast<int16>(FMath::Clamp(S, -1.f, 1.f) * 28000.f);
			}
			return;
		}
		const float Wind = FMath::Clamp(WindSpeedMS / 20.f, 0.f, 1.f);
		const float CutW = FMath::Lerp(120.f, 1100.f, Wind);
		const float Aw = 1.f - FMath::Exp(-2.f * PI * CutW / Rate);
		const float Ah = 1.f - FMath::Exp(-2.f * PI * 3500.f / Rate);
		const float RainAmt = FMath::Clamp(RainMmPerHour / 12.f, 0.f, 1.f);
		for (int32 i = 0; i < Count; ++i)
		{
			GustPhase += 1.0 / Rate;
			const float Gust = 0.65f + 0.25f * FMath::Sin(static_cast<float>(GustPhase) * 0.45f) + 0.1f * FMath::Sin(static_cast<float>(GustPhase) * 1.7f);
			Rng = Rng * 1664525u + 1013904223u;
			const float N1 = static_cast<float>(Rng >> 8) / 8388608.f - 1.f;
			Rng = Rng * 1664525u + 1013904223u;
			const float N2 = static_cast<float>(Rng >> 8) / 8388608.f - 1.f;
			LPa += Aw * (N1 - LPa);
			LPb += Aw * (LPa - LPb);
			float S = LPb * 3.2f * Wind * Gust;
			HPz += Ah * (N2 - HPz);
			const float Hiss = N2 - HPz;
			const float Drop = (Rng & 0x3FF) < static_cast<uint32>(30 + RainAmt * 400) ? 1.f : 0.f;
			S += Hiss * 0.35f * RainAmt + Drop * (N1 * 0.25f) * RainAmt;
			Out[i] = static_cast<int16>(FMath::Clamp(S, -1.f, 1.f) * 20000.f);
		}
	}

	void ApplyHouseRoom(FPcm& Pcm, bool bFullRoom)
	{
		if (Pcm.Samples.Num() < 2) { return; }
		const int32 Rate = FMath::Max(Pcm.SampleRate, 1);
		const int32 DryCount = Pcm.Samples.Num();
		// A furnished room answers for a few tenths of a second. The old delay train ran past a second and
		// stacked full-scale copies, which clipped and turned a house into a slapback hall.
		const float TailSec = bFullRoom ? 0.48f : 0.28f;
		const int32 Total = DryCount + static_cast<int32>(Rate * TailSec);
		TArray<float> Dry, Wet;
		Dry.SetNumZeroed(Total);
		Wet.SetNumZeroed(Total);
		for (int32 i = 0; i < DryCount; ++i) { Dry[i] = static_cast<float>(Pcm.Samples[i]) / 32768.f; }

		const float EarlyMs[] = { 6.f, 11.f, 17.f, 24.f, 33.f };
		const float EarlyGain[] = { 0.22f, -0.16f, 0.13f, -0.10f, 0.08f };
		for (int32 Tap = 0; Tap < 5; ++Tap)
		{
			const int32 Offset = static_cast<int32>(EarlyMs[Tap] * 0.001f * Rate);
			const float Gain = EarlyGain[Tap] * (bFullRoom ? 1.f : 0.55f);
			for (int32 i = 0; i < DryCount && i + Offset < Total; ++i) { Wet[i + Offset] += Dry[i] * Gain; }
		}

		// Comb lengths are authored at kRate. Scale the room so a 44.1 or 48 kHz clip keeps the same delay times.
		const float SizeScale = static_cast<float>(Rate) / static_cast<float>(kRate);
		FReverb Rev(bFullRoom ? 0.52f : 0.40f, (bFullRoom ? 0.78f : 0.62f) * SizeScale);
		FLP Dark(bFullRoom ? 4200.f : 3200.f, Rate);
		const float WetGain = bFullRoom ? 0.34f : 0.18f;
		for (int32 i = 0; i < Total; ++i)
		{
			Wet[i] += Dark.Process(Rev.Process(Dry[i])) * WetGain;
		}

		Pcm.Samples.SetNumUninitialized(Total);
		const int32 Fade = FMath::Min(Total, Rate / 25);
		for (int32 i = 0; i < Total; ++i)
		{
			float S = Dry[i] * 0.94f + Wet[i];
			S = FMath::Tanh(S * 1.05f) / 1.05f;
			if (i >= Total - Fade) { S *= static_cast<float>(Total - 1 - i) / Fade; }
			Pcm.Samples[i] = static_cast<int16>(FMath::Clamp(S, -1.f, 1.f) * 32767.f);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------

void UContactSynthWave::Fill(USoundWaveProcedural* Wave, int32 SamplesRequired)
{
	TArray<int16> Buf;
	Buf.SetNumUninitialized(SamplesRequired);
	if (Generator) { Generator(Buf.GetData(), SamplesRequired); } else { FMemory::Memzero(Buf.GetData(), SamplesRequired * sizeof(int16)); }
	Wave->QueueAudio(reinterpret_cast<const uint8*>(Buf.GetData()), SamplesRequired * sizeof(int16));
}

UContactSynthWave* UContactSynthWave::Create(int32 SampleRate, TFunction<void(int16*, int32)> InGenerator)
{
	UContactSynthWave* W = NewObject<UContactSynthWave>(GetTransientPackage());
	W->SetSampleRate(SampleRate);
	W->NumChannels = 1;
	W->Duration = INDEFINITELY_LOOPING_DURATION;
	W->SoundGroup = SOUNDGROUP_Default;
	W->bLooping = false;
	W->Generator = MoveTemp(InGenerator);
	W->OnSoundWaveProceduralUnderflow.BindUObject(W, &UContactSynthWave::Fill);
	return W;
}

UContactAudioSubsystem* UContactAudioSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactAudioSubsystem>() : nullptr;
}

void UContactAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Attenuation = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& A = Attenuation->Attenuation;
	A.bAttenuate = false;   // PlayNow applies ContactAudio::DistanceGain so every one-shot falls off with listener distance
	A.bSpatialize = true;
	A.AttenuationShape = EAttenuationShape::Sphere;
	A.AttenuationShapeExtents = FVector(2500.f, 0.f, 0.f);
	A.FalloffDistance = 75000.f;
	A.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	A.bAttenuateWithLPF = true;
	A.LPFRadiusMin = 4000.f;
	A.LPFRadiusMax = 90000.f;
	A.LPFFrequencyAtMin = 20000.f;
	A.LPFFrequencyAtMax = 1800.f;
}

bool UContactAudioSubsystem::HasAudioDevice() const
{
	return GEngine && GEngine->GetMainAudioDevice().IsValid();
}

const ContactAudio::FPcm& UContactAudioSubsystem::Cached(ContactAudio::ESound Sound, EContactSurface Surface, int32 Variant, const FString& PreferTag)
{
	const int32 VariantMask = (Sound == ContactAudio::ESound::BodyHit || Sound == ContactAudio::ESound::BodyHurt) ? 31 : 3;
	const uint64 TagHash = PreferTag.IsEmpty() ? 0ull : (static_cast<uint64>(GetTypeHash(PreferTag)) & 0xffffull);
	const uint64 Key = (static_cast<uint64>(Sound) << 40) | (TagHash << 16) | (static_cast<uint64>(Surface) << 8) | static_cast<uint64>(Variant & VariantMask);
	if (const ContactAudio::FPcm* F = Cache.Find(Key)) { return *F; }
	return Cache.Add(Key, ContactAudio::SynthesizeTagged(Sound, Surface, Variant & VariantMask, PreferTag));
}

void UContactAudioSubsystem::PlayAt(ContactAudio::ESound Sound, const FVector& Location, float Volume, EContactSurface Surface, bool bSpeedOfSound, float PitchScale, const TCHAR* PreferTag, float ExtraDelaySec)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	double Delay = FMath::Max(0.0, static_cast<double>(ExtraDelaySec));
	if (bSpeedOfSound)
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			FVector L; FRotator R; PC->GetPlayerViewPoint(L, R);
			Delay += FVector::Dist(L, Location) / 34300.0;
		}
	}
	FPending P{ Sound, Location, Volume, Surface, PitchScale, World->GetTimeSeconds() + Delay, PreferTag ? FString(PreferTag) : FString() };
	if (Delay < 0.03) { PlayNow(P); }
	else
	{
		if (Pending.Num() >= MaxPending) { Pending.RemoveAt(0, Pending.Num() - MaxPending + 1, EAllowShrinking::No); }
		Pending.Add(P);
	}
}

void UContactAudioSubsystem::PruneVoices()
{
	for (int32 i = ActiveOneShots.Num() - 1; i >= 0; --i)
	{
		UAudioComponent* C = ActiveOneShots[i];
		if (!C || !C->IsPlaying()) { ActiveOneShots.RemoveAtSwap(i); }
	}
	while (ActiveOneShots.Num() >= MaxOneShots)
	{
		if (UAudioComponent* Oldest = ActiveOneShots[0]) { Oldest->Stop(); }
		ActiveOneShots.RemoveAt(0);
	}
}

bool UContactAudioSubsystem::IsIndoors(const FVector& Location) const
{
	const UWorld* World = GetWorld();
	if (!World) { return false; }
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactAudioIndoors), true);
	for (TActorIterator<APawn> It(const_cast<UWorld*>(World)); It; ++It)
	{
		Q.AddIgnoredActor(*It);
		TArray<AActor*> Attached;
		It->GetAttachedActors(Attached);
		for (AActor* Child : Attached) { Q.AddIgnoredActor(Child); }
	}
	TArray<FHitResult> Hits;
	// A ceiling within 12 m overhead means a room, a hangar or a tunnel.
	// Walk every hit: a wardrobe top or a lamp housing can sit under the plaster, and a single trace
	// that stops on the first face would miss the room when that face is not a ceiling.
	if (!World->LineTraceMultiByChannel(Hits, Location, Location + FVector(0, 0, 1200), ECC_Visibility, Q)) { return false; }
	for (const FHitResult& Hit : Hits)
	{
		if (!Hit.bBlockingHit || Hit.ImpactPoint.Z <= Location.Z + 40.f) { continue; }
		// Trees and walls are not rooms. A ceiling or roof underside is a mostly horizontal face.
		if (Hit.GetActor() && Hit.GetActor()->IsA(AContactVegetationCell::StaticClass())) { continue; }
		if (FMath::Abs(Hit.ImpactNormal.Z) >= 0.45f) { return true; }
	}
	return false;
}

float UContactAudioSubsystem::OcclusionBetween(const FVector& Listener, const FVector& Source) const
{
	const UWorld* World = GetWorld();
	if (!World || FVector::DistSquared(Listener, Source) < FMath::Square(150.0)) { return 0.f; }
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactAudioOcclusion), false);
	for (TActorIterator<APawn> It(const_cast<UWorld*>(World)); It; ++It) { Q.AddIgnoredActor(*It); }
	TArray<FHitResult> Hits;
	World->LineTraceMultiByChannel(Hits, Listener, Source, ECC_Visibility, Q);
	int32 Blocking = 0;
	for (const FHitResult& H : Hits)
	{
		if (H.bBlockingHit) { ++Blocking; }
	}
	if (Blocking == 0) { return 0.f; }
	return FMath::Clamp(0.55f + 0.2f * (Blocking - 1), 0.f, 0.9f);
}

void UContactAudioSubsystem::PlayNow(const FPending& P)
{
	++PlayedCount;
	UWorld* World = GetWorld();
	if (!World || !HasAudioDevice()) { return; }
	float Distance = 0.f;
	FVector Listener = P.Location;
	bool bHaveListener = false;
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		FVector L; FRotator R; PC->GetPlayerViewPoint(L, R);
		Listener = L;
		bHaveListener = true;
		Distance = static_cast<float>(FVector::Dist(L, P.Location));
	}
	float Gain = 1.f;
	ContactAudio::FPcmPtr Recorded = ContactAudio::FBank::Get().Pick(P.Sound, P.Surface, Distance, &Gain, P.PreferTag.IsEmpty() ? nullptr : *P.PreferTag);
	const ContactAudio::FPcm& Source = Recorded.IsValid() ? *Recorded : Cached(P.Sound, P.Surface, VariantCounter, P.PreferTag);
	++VariantCounter;
	if (Source.Samples.Num() < 2) { return; }

	// Occlusion and the room the listener is in. Walls between the listener and the source muffle it; a roof overhead
	// adds the close reflections and longer tail of a room, while open ground keeps the short outdoor tail.
	const bool bAcoustic = P.Sound != ContactAudio::ESound::UIClick && P.Sound != ContactAudio::ESound::Breath && P.Sound != ContactAudio::ESound::RadioSquelch;
	const float Occlusion = (bAcoustic && bHaveListener) ? OcclusionBetween(Listener, P.Location) : 0.f;
	const bool bListenerIndoors = bAcoustic && bHaveListener && IsIndoors(Listener);
	const bool bSourceIndoors = bAcoustic && bHaveListener && IsIndoors(P.Location + FVector(0, 0, 50));
	if (Occlusion > 0.f) { ++OccludedPlays; }
	if (bListenerIndoors) { ++IndoorPlays; }

	ContactAudio::FPcm Processed;
	const ContactAudio::FPcm* Use = &Source;
	if (Occlusion > 0.f || bListenerIndoors || bSourceIndoors)
	{
		Processed.SampleRate = Source.SampleRate;
		Processed.Samples = Source.Samples;
		const int32 Rate = FMath::Max(Source.SampleRate, 1);
		if (Occlusion > 0.f)
		{
			// Walls take the high frequencies first.
			const float Cutoff = FMath::Lerp(20000.f, 500.f, Occlusion);
			const float A = 1.f - FMath::Exp(-2.f * PI * Cutoff / Rate);
			float Z1 = 0.f, Z2 = 0.f;
			for (int16& S : Processed.Samples)
			{
				Z1 += A * (static_cast<float>(S) - Z1);
				Z2 += A * (Z1 - Z2);
				S = static_cast<int16>(FMath::Clamp(Z2, -32767.f, 32767.f));
			}
		}
		if (bListenerIndoors || bSourceIndoors)
		{
			ContactAudio::ApplyHouseRoom(Processed, bListenerIndoors);
		}
		Use = &Processed;
	}
	const ContactAudio::FPcm& Pcm = *Use;
	if (Recorded.IsValid()) { ++RecordedPlayCount; }
	PruneVoices();
	USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
	W->SetSampleRate(Pcm.SampleRate);
	W->NumChannels = 1;
	W->Duration = Pcm.Seconds();
	W->SoundGroup = SOUNDGROUP_Default;
	W->bLooping = false;
	W->QueueAudio(reinterpret_cast<const uint8*>(Pcm.Samples.GetData()), Pcm.Samples.Num() * sizeof(int16));
	const bool bGargle = P.Sound == ContactAudio::ESound::BodyHurt && P.PreferTag == TEXT("Gargle");
	const float Hearing = bGargle ? FMath::Max(0.85f, ContactFeedback::HearingGain(ContactFeedback::GetDeafness())) : ContactFeedback::HearingGain(ContactFeedback::GetDeafness());
	const float DistGain = ContactAudio::DistanceGain(P.Sound, Distance);
	if (DistGain <= 0.001f) { return; }
	const float Vol = P.Volume * Gain * ContactAudio::ShotLoudness(P.Sound) * DistGain * (bGargle ? 1.45f : 1.f) * MasterVolume * Hearing * FMath::Lerp(1.f, 0.35f, Occlusion);
	const float Pitch = P.PitchScale * (0.96f + 0.08f * ((VariantCounter * 37) % 100) / 100.f);
	if (UAudioComponent* Comp = UGameplayStatics::SpawnSoundAtLocation(World, W, P.Location, FRotator::ZeroRotator, Vol, Pitch, 0.f, Attenuation, nullptr, true))
	{
		if (Occlusion > 0.f)
		{
			Comp->SetLowPassFilterEnabled(true);
			Comp->SetLowPassFilterFrequency(FMath::Lerp(20000.f, 700.f, Occlusion));
		}
		ActiveOneShots.Add(Comp);
	}
}

void UContactAudioSubsystem::PlayUI(ContactAudio::ESound Sound, float Volume)
{
	++PlayedCount;
	UWorld* World = GetWorld();
	if (!World || !HasAudioDevice()) { return; }
	float Gain = 1.f;
	ContactAudio::FPcmPtr Recorded = ContactAudio::FBank::Get().Pick(Sound, EContactSurface::Default, 0.f, &Gain);
	const ContactAudio::FPcm& Pcm = Recorded.IsValid() ? *Recorded : Cached(Sound, EContactSurface::Default, 0);
	if (Pcm.Samples.Num() < 2) { return; }
	if (Recorded.IsValid()) { ++RecordedPlayCount; }
	Volume *= Gain;
	USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
	W->SetSampleRate(Pcm.SampleRate);
	W->NumChannels = 1;
	W->Duration = Pcm.Seconds();
	W->bLooping = false;
	W->QueueAudio(reinterpret_cast<const uint8*>(Pcm.Samples.GetData()), Pcm.Samples.Num() * sizeof(int16));
	UGameplayStatics::PlaySound2D(World, W, Volume * MasterVolume);
}

void UContactAudioSubsystem::EnsureAmbience()
{
	UWorld* World = GetWorld();
	if (AmbienceComponent || !World || World->GetNetMode() == NM_DedicatedServer || !HasAudioDevice()) { return; }
	Ambience = MakeShared<ContactAudio::FAmbientSynth>();
	ContactAudio::FBank& Bank = ContactAudio::FBank::Get();
	Ambience->WindA.Clip = Bank.Group(TEXT("Ambience"), TEXT("wind_a"));
	Ambience->WindB.Clip = Bank.Group(TEXT("Ambience"), TEXT("wind_b"));
	Ambience->RainLight.Clip = Bank.Group(TEXT("Ambience"), TEXT("rain_light"));
	Ambience->RainHeavy.Clip = Bank.Group(TEXT("Ambience"), TEXT("rain_heavy"));
	Ambience->Birds.Clip = Bank.Group(TEXT("Ambience"), TEXT("birds"));
	Ambience->Crickets.Clip = Bank.Group(TEXT("Ambience"), TEXT("crickets"));
	if (!(Ambience->WindB.Clip && Ambience->RainLight.Clip && Ambience->RainHeavy.Clip && Ambience->Birds.Clip && Ambience->Crickets.Clip)) { Ambience->WindA.Clip.Reset(); }   // an incomplete bank: synthesise instead
	TSharedPtr<ContactAudio::FAmbientSynth> Synth = Ambience;
	UContactSynthWave* W = UContactSynthWave::Create(32000, [Synth](int16* Out, int32 N) { Synth->Generate(Out, N, 32000); });
	AmbienceComponent = UGameplayStatics::SpawnSound2D(World, W, 0.5f * MasterVolume);
}

UAudioComponent* UContactAudioSubsystem::StartEngine(AActor* Owner, int32 Cylinders, bool bHelicopter)
{
	UWorld* World = GetWorld();
	if (!Owner || !World || World->GetNetMode() == NM_DedicatedServer || !HasAudioDevice()) { return nullptr; }
	TSharedPtr<ContactAudio::FEngineSynth> Synth = MakeShared<ContactAudio::FEngineSynth>();
	Synth->Cylinders = Cylinders;
	Synth->bHelicopter = bHelicopter;
	if (!bHelicopter)
	{
		for (int32 K = 0; K < 6; ++K)
		{
			if (ContactAudio::FPcmPtr L = ContactAudio::FBank::Get().Group(TEXT("EngineLoop"), FString::Printf(TEXT("loop_%d"), K))) { Synth->Loops.Add(L); }
		}
	}
	UContactSynthWave* W = UContactSynthWave::Create(24000, [Synth](int16* Out, int32 N) { Synth->Generate(Out, N, 24000); });
	UAudioComponent* C = UGameplayStatics::SpawnSoundAttached(W, Owner->GetRootComponent(), NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, false, MasterVolume, 1.f, 0.f, Attenuation, nullptr, true);
	if (C) { Engines.Add(C, Synth); }
	return C;
}

void UContactAudioSubsystem::UpdateEngine(UAudioComponent* C, float Rpm, float Throttle)
{
	if (const TSharedPtr<ContactAudio::FEngineSynth>* S = Engines.Find(C))
	{
		(*S)->Rpm = Rpm;
		(*S)->Throttle = Throttle;
	}
}

void UContactAudioSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	const double Now = World->GetTimeSeconds();
	for (int32 i = Pending.Num() - 1; i >= 0; --i)
	{
		if (Now >= Pending[i].PlayAt) { const FPending P = Pending[i]; Pending.RemoveAtSwap(i); PlayNow(P); }
	}
	if (Ambience.IsValid())
	{
		if (const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(World))
		{
			Ambience->WindSpeedMS = static_cast<float>(Env->GetEnvironment().WindMS.Size());
			Ambience->RainMmPerHour = Env->GetEnvironment().PrecipitationMmPerHour;
			Ambience->Daylight = FMath::Clamp((Env->GetEnvironment().SunElevationDeg + 4.f) / 12.f, 0.f, 1.f);
		}
	}
}
