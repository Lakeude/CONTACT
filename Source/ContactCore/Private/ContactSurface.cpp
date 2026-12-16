// CONTACT - ContactCore

#include "ContactSurface.h"

namespace
{
	FContactSurfaceProfile Make(float Speed, float StepLen, float Bob, float Impact, float Vib, float Irreg, float Sink, float Energy)
	{
		FContactSurfaceProfile P;
		P.SpeedScale = Speed;
		P.StepLengthScale = StepLen;
		P.BobScale = Bob;
		P.ImpactScale = Impact;
		P.VibrationScale = Vib;
		P.StepIrregularity = Irreg;
		P.SinkDepthCm = Sink;
		P.EnergyCostScale = Energy;
		return P;
	}
}

namespace ContactSurface
{
	namespace
	{
		FRefiner& RefinerRef() { static FRefiner R; return R; }
	}
	void SetRefiner(FRefiner Fn) { RefinerRef() = MoveTemp(Fn); }
	EContactSurface Refine(const AActor* HitActor, const FVector& Location, const FVector& Normal, EContactSurface Current)
	{
		EContactSurface Out = Current;
		const FRefiner& R = RefinerRef();
		return (R && HitActor && R(HitActor, Location, Normal, Out)) ? Out : Current;
	}

	FContactSurfaceProfile GetProfile(EContactSurface Surface)
	{
		//                              speed  stepLen bob   impact vib   irreg  sink  energy
		switch (Surface)
		{
		case EContactSurface::Concrete:     return Make(1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 0.030f, 0.f, 1.00f);
		case EContactSurface::Asphalt:      return Make(1.00f, 1.00f, 1.00f, 0.95f, 1.00f, 0.030f, 0.f, 1.00f);
		case EContactSurface::Wood:         return Make(1.00f, 1.00f, 1.00f, 0.90f, 1.00f, 0.035f, 0.f, 1.00f);
		case EContactSurface::Metal:        return Make(1.00f, 1.00f, 1.00f, 1.05f, 1.10f, 0.030f, 0.f, 1.00f);
		case EContactSurface::Stone:        return Make(0.98f, 0.99f, 1.02f, 1.05f, 1.10f, 0.050f, 0.f, 1.05f);
		case EContactSurface::Gravel:       return Make(0.93f, 0.95f, 1.10f, 1.00f, 1.60f, 0.070f, 0.5f, 1.20f);
		case EContactSurface::Soil:         return Make(0.96f, 0.97f, 1.00f, 0.85f, 1.10f, 0.060f, 0.5f, 1.10f);
		case EContactSurface::Grass:        return Make(0.96f, 0.98f, 1.00f, 0.80f, 1.00f, 0.050f, 0.5f, 1.10f);
		case EContactSurface::Sand:         return Make(0.78f, 0.85f, 1.25f, 0.55f, 1.00f, 0.080f, 3.0f, 1.55f);
		case EContactSurface::Mud:          return Make(0.62f, 0.72f, 1.30f, 0.45f, 1.20f, 0.120f, 5.0f, 1.80f);
		case EContactSurface::Snow:         return Make(0.72f, 0.80f, 1.25f, 0.50f, 0.90f, 0.090f, 8.0f, 1.90f);
		case EContactSurface::ShallowWater: return Make(0.70f, 0.80f, 1.15f, 0.60f, 0.90f, 0.080f, 2.0f, 1.60f);
		case EContactSurface::Glass:        return Make(1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 0.040f, 0.f, 1.00f);
		case EContactSurface::Default:
		default:                            return Make(1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 0.040f, 0.f, 1.00f);
		}
	}

	EContactSurface FromPhysicalSurface(EPhysicalSurface PhysicalSurface)
	{
		const int32 Index = static_cast<int32>(PhysicalSurface);
		return (Index >= 0 && Index < static_cast<int32>(EContactSurface::Count))
			? static_cast<EContactSurface>(Index)
			: EContactSurface::Default;
	}

	EPhysicalSurface ToPhysicalSurface(EContactSurface Surface)
	{
		return static_cast<EPhysicalSurface>(static_cast<int32>(Surface));
	}

	const TCHAR* ToString(EContactSurface Surface)
	{
		switch (Surface)
		{
		case EContactSurface::Concrete:     return TEXT("Concrete");
		case EContactSurface::Asphalt:      return TEXT("Asphalt");
		case EContactSurface::Wood:         return TEXT("Wood");
		case EContactSurface::Metal:        return TEXT("Metal");
		case EContactSurface::Stone:        return TEXT("Stone");
		case EContactSurface::Gravel:       return TEXT("Gravel");
		case EContactSurface::Soil:         return TEXT("Soil");
		case EContactSurface::Grass:        return TEXT("Grass");
		case EContactSurface::Sand:         return TEXT("Sand");
		case EContactSurface::Mud:          return TEXT("Mud");
		case EContactSurface::Snow:         return TEXT("Snow");
		case EContactSurface::ShallowWater: return TEXT("ShallowWater");
		case EContactSurface::Glass:        return TEXT("Glass");
		default:                            return TEXT("Default");
		}
	}
}
