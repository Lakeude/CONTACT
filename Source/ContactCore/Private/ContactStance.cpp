// CONTACT - ContactCore

#include "ContactStance.h"

namespace
{
	FContactStanceProfile MakeRung(float HalfHeight, float Radius, float Hip, float Spine, float Bias, float MinFlex, float MaxFlex,
		float Walk, float Run, float Sprint, float Energy)
	{
		FContactStanceProfile P;
		P.CapsuleHalfHeight = HalfHeight;
		P.CapsuleRadius = Radius;
		P.HipHeight = Hip;
		P.SpineLength = Spine;
		P.TorsoPitchBias = Bias;
		P.MinTorsoFlex = MinFlex;
		P.MaxTorsoFlex = MaxFlex;
		P.WalkSpeed = Walk;
		P.RunSpeed = Run;
		P.SprintSpeed = Sprint;
		P.EnergyCostScale = Energy;
		return P;
	}

	const FContactStanceProfile& Rung(int32 Index)
	{
		//                                       hh    r     hip   spine bias   minF   maxF   walk  run   sprint energy
		static const FContactStanceProfile Rungs[4] =
		{
			MakeRung(88.f, 32.f, 95.f, 38.f,   0.f, -45.f, 25.f, 140.f, 290.f, 580.f, 1.00f), // Standing
			MakeRung(62.f, 32.f, 62.f, 38.f, -14.f, -35.f, 25.f, 100.f, 170.f,   0.f, 1.35f), // Crouching
			MakeRung(52.f, 32.f, 55.f, 38.f,  -8.f, -35.f, 25.f,  50.f,  60.f,   0.f, 1.60f), // Kneeling
			MakeRung(28.f, 28.f, 14.f, 38.f, -45.f, -20.f, 30.f,  25.f,  40.f,   0.f, 2.50f), // Prone
		};
		return Rungs[FMath::Clamp(Index, 0, 3)];
	}

	FContactStanceProfile Lerp(const FContactStanceProfile& A, const FContactStanceProfile& B, float T)
	{
		FContactStanceProfile R;
		R.CapsuleHalfHeight = FMath::Lerp(A.CapsuleHalfHeight, B.CapsuleHalfHeight, T);
		R.CapsuleRadius = FMath::Lerp(A.CapsuleRadius, B.CapsuleRadius, T);
		R.HipHeight = FMath::Lerp(A.HipHeight, B.HipHeight, T);
		R.SpineLength = FMath::Lerp(A.SpineLength, B.SpineLength, T);
		R.TorsoPitchBias = FMath::Lerp(A.TorsoPitchBias, B.TorsoPitchBias, T);
		R.MinTorsoFlex = FMath::Lerp(A.MinTorsoFlex, B.MinTorsoFlex, T);
		R.MaxTorsoFlex = FMath::Lerp(A.MaxTorsoFlex, B.MaxTorsoFlex, T);
		R.WalkSpeed = FMath::Lerp(A.WalkSpeed, B.WalkSpeed, T);
		R.RunSpeed = FMath::Lerp(A.RunSpeed, B.RunSpeed, T);
		R.SprintSpeed = FMath::Lerp(A.SprintSpeed, B.SprintSpeed, T);
		R.EnergyCostScale = FMath::Lerp(A.EnergyCostScale, B.EnergyCostScale, T);
		return R;
	}
}

namespace ContactStance
{
	FContactStanceProfile Sample(float Level)
	{
		const float L = FMath::Clamp(Level, 0.f, MaxLevel);
		const int32 Lower = FMath::Min(FMath::FloorToInt(L), 2);
		return Lerp(Rung(Lower), Rung(Lower + 1), L - static_cast<float>(Lower));
	}

	FContactStanceProfile GetRung(EContactStance Stance)
	{
		return Rung(static_cast<int32>(Stance));
	}

	float ToLevel(EContactStance Stance)
	{
		return static_cast<float>(static_cast<int32>(Stance));
	}

	EContactStance Classify(float Level)
	{
		return static_cast<EContactStance>(FMath::Clamp(FMath::RoundToInt(Level), 0, 3));
	}

	const TCHAR* ToString(EContactStance Stance)
	{
		switch (Stance)
		{
		case EContactStance::Crouching: return TEXT("Crouching");
		case EContactStance::Kneeling:  return TEXT("Kneeling");
		case EContactStance::Prone:     return TEXT("Prone");
		default:                        return TEXT("Standing");
		}
	}
}
