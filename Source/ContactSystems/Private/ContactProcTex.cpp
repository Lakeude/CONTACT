// CONTACT - ContactSystems: procedural textures

#include "ContactProcTex.h"
#include "Async/ParallelFor.h"
#include "Math/UnrealMathUtility.h"
#include "ContactLog.h"

#if WITH_EDITOR
#include "Engine/Texture2D.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#endif

namespace ContactProcTex
{
	namespace
	{
		FORCEINLINE uint32 Hash(int32 X, int32 Y, int32 Seed)
		{
			uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2147483647u;
			H = (H ^ (H >> 13)) * 1274126177u;
			return H ^ (H >> 16);
		}
		FORCEINLINE float Hash01(int32 X, int32 Y, int32 Seed) { return (Hash(X, Y, Seed) & 0xFFFFFF) / 16777216.f; }
		FORCEINLINE float Fade(float T) { return T * T * T * (T * (T * 6.f - 15.f) + 10.f); }
		FORCEINLINE int32 Wrap(int32 V, int32 P) { const int32 M = V % P; return M < 0 ? M + P : M; }

		float Grad(int32 IX, int32 IY, float DX, float DY, int32 Seed)
		{
			const float A = Hash01(IX, IY, Seed) * 6.2831853f;
			return FMath::Cos(A) * DX + FMath::Sin(A) * DY;
		}

		// Periodic worley: returns F1 and F2 distances (in cell units) for a lattice with Period cells across.
		void Worley(float X, float Y, int32 Period, int32 Seed, float& F1, float& F2, int32& CellId)
		{
			const int32 CX = FMath::FloorToInt(X), CY = FMath::FloorToInt(Y);
			F1 = F2 = 1e9f;
			CellId = 0;
			for (int32 j = -1; j <= 1; ++j)
			{
				for (int32 i = -1; i <= 1; ++i)
				{
					const int32 NX = CX + i, NY = CY + j;
					const int32 WX = Wrap(NX, Period), WY = Wrap(NY, Period);
					const float PX = NX + Hash01(WX, WY, Seed) * 0.9f + 0.05f;
					const float PY = NY + Hash01(WX, WY, Seed + 77) * 0.9f + 0.05f;
					const float D = FMath::Sqrt((PX - X) * (PX - X) + (PY - Y) * (PY - Y));
					if (D < F1) { F2 = F1; F1 = D; CellId = static_cast<int32>(Hash(WX, WY, Seed + 5)); }
					else if (D < F2) { F2 = D; }
				}
			}
		}

		FORCEINLINE float Sat(float V) { return FMath::Clamp(V, 0.f, 1.f); }
		FORCEINLINE FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T) { return FLinearColor::LerpUsingHSV(A, B, 0.f) * 0.f + (A + (B - A) * Sat(T)); }
		FORCEINLINE FColor ToSRGB(const FLinearColor& C) { return FLinearColor(Sat(C.R), Sat(C.G), Sat(C.B), 1.f).ToFColor(true); }

		struct FTexel { FLinearColor Albedo; float Height = 0.5f; float Rough = 0.8f; float Metal = 0.f; float AO = 1.f; };
	}

	const TCHAR* KindName(EKind Kind)
	{
		static const TCHAR* Names[] = { TEXT("Grass"), TEXT("Soil"), TEXT("Sand"), TEXT("Gravel"), TEXT("Concrete"), TEXT("Asphalt"), TEXT("Wood"), TEXT("Metal"), TEXT("Rock"), TEXT("Snow"), TEXT("Mud"), TEXT("Plaster"), TEXT("GunMetal"), TEXT("Polymer"), TEXT("Fabric"), TEXT("Rubber") };
		return Names[static_cast<int32>(Kind)];
	}

	float Perlin(float X, float Y, int32 PX, int32 PY, int32 Seed)
	{
		const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
		const float FX = X - X0, FY = Y - Y0;
		const int32 W0 = Wrap(X0, PX), W1 = Wrap(X0 + 1, PX), V0 = Wrap(Y0, PY), V1 = Wrap(Y0 + 1, PY);
		const float N00 = Grad(W0, V0, FX, FY, Seed), N10 = Grad(W1, V0, FX - 1.f, FY, Seed);
		const float N01 = Grad(W0, V1, FX, FY - 1.f, Seed), N11 = Grad(W1, V1, FX - 1.f, FY - 1.f, Seed);
		const float U = Fade(FX), V = Fade(FY);
		return FMath::Lerp(FMath::Lerp(N00, N10, U), FMath::Lerp(N01, N11, U), V) * 1.41f;
	}

	float Fbm(float X, float Y, int32 BasePeriod, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		int32 Period = BasePeriod;
		for (int32 o = 0; o < Octaves; ++o)
		{
			Sum += Amp * Perlin(X * Period, Y * Period, Period, Period, Seed + o * 31);
			Norm += Amp;
			Amp *= 0.5f;
			Period *= 2;
		}
		return Sum / FMath::Max(Norm, 1e-4f);
	}

	float WorldFbm(double X, double Y, int32 Octaves, int32 Seed)
	{
		// Non-periodic: a huge period makes the lattice effectively infinite.
		constexpr int32 Big = 1 << 20;
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f, Freq = 1.f;
		for (int32 o = 0; o < Octaves; ++o)
		{
			Sum += Amp * Perlin(static_cast<float>(FMath::Fmod(X * Freq, static_cast<double>(Big))), static_cast<float>(FMath::Fmod(Y * Freq, static_cast<double>(Big))), Big, Big, Seed + o * 17);
			Norm += Amp;
			Amp *= 0.5f;
			Freq *= 2.03f;
		}
		return Sum / FMath::Max(Norm, 1e-4f);
	}

	namespace
	{
		FTexel Shade(EKind Kind, float U, float V, int32 Seed)
		{
			FTexel T;
			auto F = [&](float Fr, int32 Oct, int32 S) { return Fbm(U, V, FMath::Max(1, static_cast<int32>(Fr)), Oct, Seed + S); };
			switch (Kind)
			{
			case EKind::Grass:
			{
				// Flat ground cover (no blade streaks): mottled turf, moss and bare earth patches.
				const float Macro = F(4, 5, 1) * 0.5f + 0.5f;
				const float Patch = F(9, 4, 7) * 0.5f + 0.5f;
				const float Fine = Perlin(U * 380.f, V * 380.f, 380, 380, Seed + 4) * 0.5f + 0.5f;
				const float Dry = Sat((F(5, 4, 9) * 0.5f + 0.5f - 0.52f) * 3.5f);
				float F1, F2; int32 Id;
				Worley(U * 28.f, V * 28.f, 28, Seed + 11, F1, F2, Id);
				const float Bare = Sat((0.22f - F1) * 6.f);
				const float Moss = Sat((Patch - 0.55f) * 3.f) * (1.f - Bare);
				FLinearColor Turf = Mix(FLinearColor(0.04f, 0.09f, 0.025f), FLinearColor(0.11f, 0.17f, 0.045f), Macro);
				Turf = Mix(Turf, FLinearColor(0.16f, 0.14f, 0.06f), Dry * 0.75f);
				Turf = Mix(Turf, FLinearColor(0.03f, 0.08f, 0.03f), Moss * 0.55f);
				const FLinearColor Earth(0.09f, 0.055f, 0.028f);
				T.Albedo = Mix(Turf, Earth, Bare * 0.85f) * (0.82f + 0.28f * Fine);
				T.Height = Macro * 0.35f + Fine * 0.4f + Bare * 0.25f;
				T.Rough = 0.78f + 0.16f * Fine - Moss * 0.1f;
				T.AO = 0.7f + 0.25f * Fine - Bare * 0.15f;
				break;
			}
			case EKind::Soil:
			{
				const float M = F(5, 5, 1) * 0.5f + 0.5f;
				float F1, F2; int32 Id;
				Worley(U * 22.f, V * 22.f, 22, Seed + 2, F1, F2, Id);
				const float Pebble = Sat((0.28f - F1) * 5.f) * (0.3f + 0.7f * Hash01(Id & 255, (Id >> 8) & 255, 4));
				const float Crack = Sat((0.08f - (F2 - F1)) * 14.f) * 0.5f;
				const float Fine = Perlin(U * 400.f, V * 400.f, 400, 400, Seed + 6) * 0.5f + 0.5f;
				T.Albedo = Mix(FLinearColor(0.045f, 0.027f, 0.015f), FLinearColor(0.115f, 0.075f, 0.040f), M) * (0.8f + 0.4f * Fine);
				T.Albedo = Mix(T.Albedo, FLinearColor(0.16f, 0.14f, 0.12f), Pebble * 0.6f);
				T.Albedo *= 1.f - Crack * 0.5f;
				T.Height = M * 0.35f + Pebble * 0.5f + Fine * 0.15f - Crack * 0.3f;
				T.Rough = 0.9f - Pebble * 0.2f;
				T.AO = 1.f - Crack * 0.6f - (1.f - M) * 0.15f;
				break;
			}
			case EKind::Sand:
			{
				const float Grain = Perlin(U * 700.f, V * 700.f, 700, 700, Seed + 1) * 0.5f + 0.5f;
				const float Ripple = FMath::Sin((V + 0.04f * F(4, 3, 2)) * 6.2831853f * 24.f) * 0.5f + 0.5f;
				const float M = F(4, 4, 5) * 0.5f + 0.5f;
				T.Albedo = Mix(FLinearColor(0.34f, 0.26f, 0.14f), FLinearColor(0.52f, 0.42f, 0.26f), M) * (0.88f + 0.24f * Grain);
				T.Height = Ripple * 0.3f + Grain * 0.15f + M * 0.1f;
				T.Rough = 0.92f; T.AO = 0.85f + 0.15f * Ripple;
				break;
			}
			case EKind::Gravel:
			{
				float F1, F2; int32 Id;
				Worley(U * 16.f, V * 16.f, 16, Seed + 3, F1, F2, Id);
				const float Tone = 0.25f + 0.55f * Hash01(Id & 255, (Id >> 8) & 255, 9);
				const float Hue = Hash01((Id >> 4) & 255, Id & 127, 12);
				FLinearColor Stone = Mix(FLinearColor(0.10f, 0.095f, 0.09f), FLinearColor(0.30f, 0.26f, 0.21f), Hue) * Tone * 1.6f;
				const float Dome = Sat(1.f - F1 * 2.1f);
				const float Crev = Sat((F2 - F1) * 6.f);
				T.Albedo = Stone * (0.55f + 0.5f * Dome) * (0.45f + 0.55f * Crev);
				T.Height = Dome * Crev;
				T.Rough = 0.78f; T.AO = 0.3f + 0.7f * Crev;
				break;
			}
			case EKind::Concrete:
			{
				const float M = F(3, 5, 1) * 0.5f + 0.5f;
				const float Grain = Perlin(U * 600.f, V * 600.f, 600, 600, Seed + 2) * 0.5f + 0.5f;
				const float Stain = Sat((F(4, 4, 7) * 0.5f + 0.5f - 0.55f) * 3.f);
				float F1, F2; int32 Id;
				Worley(U * 90.f, V * 90.f, 90, Seed + 8, F1, F2, Id);
				const float Hole = (Id & 15) == 0 ? Sat((0.13f - F1) * 14.f) : 0.f;
				const float PanelU = Sat(1.f - FMath::Abs(FMath::Fmod(U * 2.f, 1.f) - 0.5f) * 0.f) * 1.f;
				const float Groove = Sat((0.006f - FMath::Min(FMath::Abs(FMath::Fmod(U * 2.f + 0.5f, 1.f) - 0.5f), FMath::Abs(FMath::Fmod(V * 2.f + 0.5f, 1.f) - 0.5f)) * 0.5f) * 150.f);
				(void)PanelU;
				T.Albedo = FLinearColor(0.20f, 0.20f, 0.19f) * (0.7f + 0.5f * M) * (0.88f + 0.24f * Grain);
				T.Albedo = Mix(T.Albedo, FLinearColor(0.07f, 0.065f, 0.06f), Stain * 0.6f);
				T.Albedo *= 1.f - Hole * 0.7f - Groove * 0.5f;
				T.Height = M * 0.2f + Grain * 0.15f - Hole * 0.6f - Groove * 0.5f + 0.5f;
				T.Rough = 0.82f + 0.1f * Grain; T.AO = 1.f - Hole * 0.8f - Groove * 0.7f;
				break;
			}
			case EKind::Asphalt:
			{
				float F1, F2; int32 Id;
				Worley(U * 70.f, V * 70.f, 70, Seed + 4, F1, F2, Id);
				const float Agg = Sat((0.3f - F1) * 4.f) * Hash01(Id & 255, (Id >> 8) & 255, 3);
				const float M = F(4, 4, 6) * 0.5f + 0.5f;
				const float Fine = Perlin(U * 500.f, V * 500.f, 500, 500, Seed + 9) * 0.5f + 0.5f;
				T.Albedo = FLinearColor(0.028f, 0.028f, 0.03f) * (0.7f + 0.6f * M) * (0.85f + 0.3f * Fine);
				T.Albedo = Mix(T.Albedo, FLinearColor(0.16f, 0.16f, 0.16f), Agg * 0.7f);
				const float Crack = Sat((0.03f - FMath::Abs(Perlin(U * 5.f, V * 5.f, 5, 5, Seed + 12))) * 20.f);
				T.Albedo *= 1.f - Crack * 0.6f;
				T.Height = Agg * 0.5f + Fine * 0.3f - Crack * 0.5f + 0.4f;
				T.Rough = 0.88f - Agg * 0.2f; T.AO = 1.f - Crack * 0.7f;
				break;
			}
			case EKind::Wood:
			{
				const int32 Plank = FMath::FloorToInt(V * 6.f);
				const float Tone = Hash01(Plank, 3, Seed + 1);
				const float LocalV = FMath::Frac(V * 6.f);
				const float Warp = F(3, 4, 2) * 0.12f;
				const float Rings = FMath::Sin((LocalV * 5.f + Warp + Tone * 3.f) * 6.2831853f * 3.f + F(8, 3, 4) * 3.f) * 0.5f + 0.5f;
				const float Fibre = Perlin(U * 6.f, V * 400.f, 6, 400, Seed + 5) * 0.5f + 0.5f;
				const float Gap = Sat((FMath::Min(LocalV, 1.f - LocalV) - 0.012f) * 90.f);
				FLinearColor Base = Mix(FLinearColor(0.20f, 0.105f, 0.045f), FLinearColor(0.40f, 0.24f, 0.11f), Tone);
				T.Albedo = Base * (0.62f + 0.4f * Rings) * (0.88f + 0.2f * Fibre) * (0.25f + 0.75f * Gap);
				T.Height = Fibre * 0.2f + Rings * 0.1f + Gap * 0.5f;
				T.Rough = 0.62f + 0.2f * Fibre; T.AO = 0.3f + 0.7f * Gap;
				break;
			}
			case EKind::Metal:
			{
				const float Brush = Perlin(U * 3.f, V * 350.f, 3, 350, Seed + 1) * 0.5f + 0.5f;
				const float Rust = Sat((F(5, 5, 8) * 0.5f + 0.5f - 0.58f) * 5.f);
				const float Scratch = Sat((Perlin(U * 40.f, V * 2.f, 40, 2, Seed + 3) - 0.5f) * 4.f) * Brush;
				FLinearColor Steel = FLinearColor(0.45f, 0.46f, 0.48f) * (0.8f + 0.3f * Brush) + FLinearColor(Scratch * 0.1f, Scratch * 0.1f, Scratch * 0.1f);
				const FLinearColor RustCol = Mix(FLinearColor(0.18f, 0.07f, 0.025f), FLinearColor(0.32f, 0.14f, 0.05f), F(30, 3, 2) * 0.5f + 0.5f);
				T.Albedo = Mix(Steel, RustCol, Rust);
				T.Metal = 1.f - Rust; T.Rough = FMath::Lerp(0.28f + 0.25f * Brush, 0.92f, Rust);
				T.Height = Brush * 0.1f + Rust * 0.4f; T.AO = 1.f - Rust * 0.35f;
				break;
			}
			case EKind::Rock:
			{
				float F1, F2; int32 Id;
				Worley(U * 7.f, V * 7.f, 7, Seed + 2, F1, F2, Id);
				const float Ridge = 1.f - FMath::Abs(F(6, 5, 4));
				const float Strata = FMath::Sin((V + 0.08f * F(3, 3, 6)) * 6.2831853f * 14.f) * 0.5f + 0.5f;
				const float Edge = Sat((F2 - F1) * 5.f);
				const float Tone = F(5, 5, 9) * 0.5f + 0.5f;
				T.Albedo = Mix(FLinearColor(0.10f, 0.095f, 0.09f), FLinearColor(0.26f, 0.23f, 0.19f), Tone * 0.7f + Ridge * 0.3f) * (0.75f + 0.25f * Strata) * (0.55f + 0.45f * Edge);
				T.Height = Ridge * 0.5f + Edge * 0.4f + Strata * 0.1f;
				T.Rough = 0.88f; T.AO = 0.35f + 0.65f * Edge;
				break;
			}
			case EKind::Snow:
			{
				const float M = F(5, 5, 1) * 0.5f + 0.5f;
				const float Spark = Sat((Perlin(U * 800.f, V * 800.f, 800, 800, Seed + 3) - 0.75f) * 8.f);
				T.Albedo = Mix(FLinearColor(0.60f, 0.65f, 0.72f), FLinearColor(0.86f, 0.88f, 0.92f), M) + FLinearColor(Spark, Spark, Spark) * 0.3f;
				T.Height = M * 0.5f; T.Rough = 0.55f - 0.3f * Spark; T.AO = 0.85f + 0.15f * M;
				break;
			}
			case EKind::Mud:
			{
				const float M = F(4, 5, 1) * 0.5f + 0.5f;
				const float Puddle = Sat((F(3, 3, 5) * 0.5f + 0.5f - 0.55f) * 5.f);
				const float Rut = FMath::Sin((U + 0.1f * F(3, 3, 2)) * 6.2831853f * 6.f) * 0.5f + 0.5f;
				T.Albedo = Mix(FLinearColor(0.035f, 0.022f, 0.012f), FLinearColor(0.085f, 0.055f, 0.030f), M) * (1.f - Puddle * 0.35f);
				T.Height = M * 0.4f + Rut * 0.3f - Puddle * 0.4f + 0.3f;
				T.Rough = FMath::Lerp(0.55f, 0.08f, Puddle); T.AO = 0.7f + 0.3f * M;
				break;
			}
			case EKind::Plaster:
			{
				const float M = F(3, 5, 1) * 0.5f + 0.5f;
				const float Grain = Perlin(U * 300.f, V * 300.f, 300, 300, Seed + 2) * 0.5f + 0.5f;
				const float Crack = Sat((0.025f - FMath::Abs(Perlin(U * 4.f, V * 4.f, 4, 4, Seed + 7))) * 25.f);
				const float Dirt = Sat((F(4, 4, 3) * 0.5f + 0.5f - 0.5f) * 2.5f);
				T.Albedo = Mix(FLinearColor(0.50f, 0.46f, 0.38f), FLinearColor(0.20f, 0.17f, 0.13f), Dirt * 0.6f) * (0.85f + 0.2f * M) * (0.92f + 0.12f * Grain) * (1.f - Crack * 0.5f);
				T.Height = Grain * 0.3f + M * 0.2f - Crack * 0.5f + 0.4f; T.Rough = 0.9f; T.AO = 1.f - Crack * 0.6f;
				break;
			}
			case EKind::GunMetal:
			{
				const float Grain = Perlin(U * 500.f, V * 500.f, 500, 500, Seed + 1) * 0.5f + 0.5f;
				const float Wear = Sat((F(6, 4, 3) * 0.5f + 0.5f - 0.6f) * 4.f);
				T.Albedo = Mix(FLinearColor(0.022f, 0.023f, 0.025f) * (0.8f + 0.4f * Grain), FLinearColor(0.35f, 0.35f, 0.37f), Wear * 0.5f);
				T.Metal = 0.85f + 0.15f * Wear; T.Rough = 0.42f + 0.25f * Grain - 0.2f * Wear; T.Height = Grain * 0.2f; T.AO = 1.f;
				break;
			}
			case EKind::Polymer:
			{
				float F1, F2; int32 Id;
				Worley(U * 120.f, V * 120.f, 120, Seed + 1, F1, F2, Id);
				const float Stipple = Sat(1.f - F1 * 2.5f);
				T.Albedo = FLinearColor(0.018f, 0.018f, 0.017f) * (0.8f + 0.5f * Stipple);
				T.Height = Stipple * 0.8f; T.Rough = 0.5f + 0.3f * (1.f - Stipple); T.AO = 0.7f + 0.3f * Stipple;
				break;
			}
			case EKind::Fabric:
			{
				const float Weave = (FMath::Sin(U * 6.2831853f * 160.f) * FMath::Sin(V * 6.2831853f * 160.f)) * 0.5f + 0.5f;
				const float A = F(3, 5, 2), B = F(4, 5, 8);
				FLinearColor Olive(0.045f, 0.05f, 0.02f), Tan(0.18f, 0.14f, 0.075f), Brown(0.06f, 0.035f, 0.02f), Dark(0.015f, 0.022f, 0.01f);
				FLinearColor C = Olive;
				if (A > 0.12f) { C = Tan; }
				if (B > 0.22f) { C = Brown; }
				if (A < -0.22f && B < 0.f) { C = Dark; }
				T.Albedo = C * (0.8f + 0.35f * Weave);
				T.Height = Weave; T.Rough = 0.92f; T.AO = 0.6f + 0.4f * Weave;
				break;
			}
			default: // Rubber
			{
				const float Fine = Perlin(U * 300.f, V * 300.f, 300, 300, Seed + 1) * 0.5f + 0.5f;
				T.Albedo = FLinearColor(0.012f, 0.012f, 0.013f) * (0.8f + 0.5f * Fine);
				T.Height = Fine; T.Rough = 0.82f; T.AO = 1.f;
				break;
			}
			}
			return T;
		}
	}

	FMaps Generate(EKind Kind, int32 Size, int32 Seed)
	{
		FMaps M;
		M.Size = Size;
		const int32 N = Size * Size;
		M.Albedo.SetNumUninitialized(N);
		M.Normal.SetNumUninitialized(N);
		M.ORM.SetNumUninitialized(N);
		TArray<float> Height;
		Height.SetNumUninitialized(N);
		ParallelFor(Size, [&](int32 Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const FTexel T = Shade(Kind, (X + 0.5f) / Size, (Y + 0.5f) / Size, Seed);
				const int32 I = Y * Size + X;
				M.Albedo[I] = ToSRGB(T.Albedo);
				Height[I] = T.Height;
				M.ORM[I] = FColor(static_cast<uint8>(Sat(T.AO) * 255.f), static_cast<uint8>(Sat(T.Rough) * 255.f), static_cast<uint8>(Sat(T.Metal) * 255.f), 255);
			}
		});
		const float Strength = (Kind == EKind::Rock || Kind == EKind::Gravel || Kind == EKind::Concrete || Kind == EKind::Wood) ? 5.f : 3.f;
		ParallelFor(Size, [&](int32 Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				auto H = [&](int32 Xi, int32 Yi) { return Height[Wrap(Yi, Size) * Size + Wrap(Xi, Size)]; };
				const float DX = (H(X + 1, Y) - H(X - 1, Y)) * Strength;
				const float DY = (H(X, Y + 1) - H(X, Y - 1)) * Strength;
				FVector3f Nrm(-DX, -DY, 1.f);
				Nrm.Normalize();
				M.Normal[Y * Size + X] = FColor(static_cast<uint8>((Nrm.X * 0.5f + 0.5f) * 255.f), static_cast<uint8>((Nrm.Y * 0.5f + 0.5f) * 255.f), static_cast<uint8>((Nrm.Z * 0.5f + 0.5f) * 255.f), 255);
			}
		});
		return M;
	}
}

int32 UContactProcTexLibrary::GenerateAllTextureAssets(int32 Size)
{
#if WITH_EDITOR
	using namespace ContactProcTex;
	int32 Saved = 0;
	auto Save = [&](const FString& Name, const TArray<FColor>& Pixels, bool bSRGB, bool bNormal) -> bool
	{
		const FString PackageName = FString::Printf(TEXT("/Game/Textures/%s"), *Name);
		const FString ObjectPath = PackageName + TEXT(".") + Name;
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *ObjectPath);
		UPackage* Package = Tex ? Tex->GetPackage() : CreatePackage(*PackageName);
		if (!Tex)
		{
			Tex = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(Tex);
		}
		Tex->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Tex->SRGB = bSRGB;
		Tex->CompressionSettings = bNormal ? TC_Normalmap : (bSRGB ? TC_Default : TC_Masks);
		Tex->MipGenSettings = TMGS_FromTextureGroup;
		Tex->AddressX = TA_Wrap;
		Tex->AddressY = TA_Wrap;
		Tex->LODGroup = bNormal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		Tex->PostEditChange();
		Package->MarkPackageDirty();
		const FString File = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(Package, Tex, *File, Args);
	};
	for (int32 K = 0; K < static_cast<int32>(EKind::Count); ++K)
	{
		const EKind Kind = static_cast<EKind>(K);
		const FMaps Maps = Generate(Kind, Size, 1337 + K * 101);
		const FString Base = FString::Printf(TEXT("T_%s"), KindName(Kind));
		Saved += Save(Base + TEXT("_BC"), Maps.Albedo, true, false) ? 1 : 0;
		Saved += Save(Base + TEXT("_N"), Maps.Normal, false, true) ? 1 : 0;
		Saved += Save(Base + TEXT("_ORM"), Maps.ORM, false, false) ? 1 : 0;
		UE_LOG(LogContact, Display, TEXT("Generated textures for %s"), KindName(Kind));
	}
	return Saved;
#else
	return 0;
#endif
}
