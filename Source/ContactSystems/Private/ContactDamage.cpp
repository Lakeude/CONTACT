// CONTACT - ContactSystems: persistent visual damage marks.

#include "ContactDamage.h"
#include "ContactFx.h"
#include "ContactLog.h"
#include "ContactSurface.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace
{
	constexpr TCHAR kHolePath[] = TEXT("/Game/Materials/M_ContactDecalHole.M_ContactDecalHole");
	constexpr TCHAR kScorchPath[] = TEXT("/Game/Materials/M_ContactDecalScorch.M_ContactDecalScorch");
	constexpr TCHAR kBloodPath[] = TEXT("/Game/Materials/M_ContactDecalBlood.M_ContactDecalBlood");
	constexpr TCHAR kBloodLinePath[] = TEXT("/Game/Materials/M_ContactDecalBloodLine.M_ContactDecalBloodLine");
	constexpr TCHAR kEngineDecal[] = TEXT("/Engine/EngineMaterials/DefaultDeferredDecalMaterial.DefaultDeferredDecalMaterial");
}

int32 UContactDamageSubsystem::MaxBloodPuddlesBudget()
{
	static const int32 ByQ[4] = { 16, 28, 40, 48 };
	return ByQ[ContactFx::Quality()];
}

UContactDamageSubsystem* UContactDamageSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<UContactDamageSubsystem>() : nullptr;
}

bool UContactDamageSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (const UWorld* W = Cast<UWorld>(Outer)) { return W->IsGameWorld(); }
	return false;
}

void UContactDamageSubsystem::Deinitialize()
{
	Clear();
	if (Holder) { Holder->Destroy(); Holder = nullptr; }
	Super::Deinitialize();
}

void UContactDamageSubsystem::Ensure()
{
	if (bReady) { return; }
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { bReady = true; return; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	P.ObjectFlags |= RF_Transient;
	Holder = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, P);
	if (Holder)
	{
		USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();
		Holder->SetActorTickEnabled(false);
	}
	Pool.SetNum(MaxMarks);
	bReady = true;
}

UMaterialInterface* UContactDamageSubsystem::MaterialFor(EMark Kind)
{
	if (Kind == EMark::BloodLine)
	{
		if (!BloodLineMat)
		{
			BloodLineMat = LoadObject<UMaterialInterface>(nullptr, kBloodLinePath, nullptr, LOAD_NoWarn);
		}
		if (BloodLineMat) { return BloodLineMat; }
		Kind = EMark::Blood;
	}
	if (Kind == EMark::Blood)
	{
		if (!BloodMat)
		{
			BloodMat = LoadObject<UMaterialInterface>(nullptr, kBloodPath, nullptr, LOAD_NoWarn);
			if (!BloodMat && !bLoggedMissingBloodMat)
			{
				bLoggedMissingBloodMat = true;
				UE_LOG(LogContact, Error, TEXT("CONTACT materials gate: M_ContactDecalBlood missing — run Tools/Editor/BuildDamage.py (puddles disabled)."));
			}
		}
		return BloodMat;
	}
	if (Kind == EMark::Hole)
	{
		if (!HoleMat)
		{
			HoleMat = LoadObject<UMaterialInterface>(nullptr, kHolePath, nullptr, LOAD_NoWarn);
			if (!HoleMat) { HoleMat = LoadObject<UMaterialInterface>(nullptr, kEngineDecal, nullptr, LOAD_NoWarn); }
		}
		return HoleMat;
	}
	if (!ScorchMat)
	{
		ScorchMat = LoadObject<UMaterialInterface>(nullptr, kScorchPath, nullptr, LOAD_NoWarn);
		if (!ScorchMat) { ScorchMat = LoadObject<UMaterialInterface>(nullptr, kEngineDecal, nullptr, LOAD_NoWarn); }
	}
	return ScorchMat;
}

void UContactDamageSubsystem::SpawnMark(EMark Kind, const FVector& Where, const FVector& Normal, float SizeCm, float LifeS, float LengthScale, const FVector* AlongWorld)
{
	Ensure();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Holder) { return; }
	UMaterialInterface* Mat = MaterialFor(Kind);
	if (!Mat) { return; }
	const bool bIsBlood = Kind == EMark::Blood || Kind == EMark::BloodLine;
	const bool bPermanent = bIsBlood || LifeS <= 0.f;

	FMark* Slot = nullptr;
	if (!bIsBlood)
	{
		for (int32 i = 0; i < Pool.Num(); ++i)
		{
			const int32 Idx = (Cursor + i) % Pool.Num();
			if (!Pool[Idx].bAlive) { Slot = &Pool[Idx]; Cursor = (Idx + 1) % Pool.Num(); break; }
		}
		if (!Slot)
		{
			for (int32 i = 0; i < Pool.Num(); ++i)
			{
				const int32 Idx = (Cursor + i) % Pool.Num();
				if (Pool[Idx].bAlive && !Pool[Idx].bPermanent)
				{
					Slot = &Pool[Idx];
					Cursor = (Idx + 1) % Pool.Num();
					break;
				}
			}
			if (!Slot)
			{
				Slot = &Pool[Cursor];
				Cursor = (Cursor + 1) % Pool.Num();
			}
			if (Slot->bAlive && Slot->Decal)
			{
				Slot->Decal->DestroyComponent();
				Slot->Decal = nullptr;
				Slot->bAlive = false;
				--Live;
			}
		}
	}

	UDecalComponent* D = NewObject<UDecalComponent>(Holder, NAME_None, RF_Transient);
	D->SetupAttachment(Holder->GetRootComponent());
	D->SetDecalMaterial(Mat);
	const float Len = FMath::Max(0.5f, LengthScale);
	D->DecalSize = FVector(FMath::Max(6.f, SizeCm * 0.4f), SizeCm, SizeCm * Len);
	// Blood stays visible for the entire match and never fades out early at distance.
	D->SetFadeScreenSize(bIsBlood ? 0.f : 0.0005f);
	if (!bPermanent && LifeS > 0.f) { D->SetLifeSpan(LifeS); }
	const FVector N = Normal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	FRotator Rot;
	if (AlongWorld && !AlongWorld->IsNearlyZero())
	{
		const FVector Proj = FVector::VectorPlaneProject(*AlongWorld, N).GetSafeNormal();
		Rot = Proj.IsNearlyZero() ? FRotationMatrix::MakeFromX(-N).Rotator() : FRotationMatrix::MakeFromXZ(-N, Proj).Rotator();
	}
	else
	{
		Rot = FRotationMatrix::MakeFromX(-N).Rotator();
		Rot.Roll += FMath::Frac(Where.X * 0.371f + Where.Y * 0.619f + Where.Z * 0.137f) * 360.f;
	}
	D->SetWorldLocationAndRotation(Where + N * 1.2f, Rot);
	D->RegisterComponent();

	if (bIsBlood)
	{
		BloodMarks.Add(D);
		return;
	}

	Slot->Decal = D;
	Slot->Age = 0.f;
	Slot->bAlive = true;
	Slot->bPermanent = bPermanent;
	++Live;
}

void UContactDamageSubsystem::BulletMark(const FVector& Where, const FVector& Normal, EContactSurface Surface, float Strength)
{
	float Size = FMath::Lerp(4.f, 11.f, FMath::Clamp(Strength, 0.f, 1.f));
	switch (Surface)
	{
	case EContactSurface::Metal: Size *= 0.85f; break;
	case EContactSurface::Glass: Size *= 1.4f; break;
	case EContactSurface::Wood: Size *= 1.2f; break;
	case EContactSurface::Concrete:
	case EContactSurface::Stone: Size *= 1.1f; break;
	case EContactSurface::Soil:
	case EContactSurface::Sand:
	case EContactSurface::Mud: Size *= 1.5f; break;
	default: break;
	}
	SpawnMark(EMark::Hole, Where, Normal, Size, 240.f);
}

FVector UContactDamageSubsystem::SurfaceAxes(const FVector& N, FVector& OutT, FVector& OutB)
{
	const FVector Normal = N.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : N.GetSafeNormal();
	OutT = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) > 0.9f ? FVector::RightVector : FVector::UpVector).GetSafeNormal();
	OutB = FVector::CrossProduct(Normal, OutT).GetSafeNormal();
	return Normal;
}

void UContactDamageSubsystem::BloodSmear(const FVector& Where, const FVector& Normal, float Strength)
{
	const float S = FMath::Clamp(Strength, 0.05f, 1.5f);
	const FVector N = Normal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	const FVector Downhill = FVector::VectorPlaneProject(FVector(0.f, 0.f, -1.f), N);
	const float Slope = 1.f - FMath::Clamp(N.Z, 0.f, 1.f);
	if (Slope > 0.12f && !Downhill.IsNearlyZero())
	{
		// Wall or slope hit: thin vertical/downhill trickle line.
		const float WidthCm = FMath::Lerp(2.4f, 4.4f, FMath::Min(S, 1.f));
		const float Streak = FMath::Lerp(2.8f, 6.0f, FMath::Clamp(Slope * 1.15f, 0.f, 1.f));
		const FVector Dir = Downhill.GetSafeNormal();
		SpawnMark(EMark::BloodLine, Where + Dir * (WidthCm * Streak * 0.45f), N, WidthCm, 0.f, Streak, &Dir);
	}
	else
	{
		// Fast-moving / high-energy impact splatter on flat ground.
		const float SizeCm = FMath::Lerp(2.8f, 5.8f, FMath::Min(S, 1.f));
		const float Hash = FMath::Frac(Where.X * 0.193f + Where.Y * 0.417f + Where.Z * 0.089f);
		SpawnMark(EMark::Blood, Where, N, SizeCm, 0.f, FMath::Lerp(1.1f, 1.65f, Hash), nullptr);
	}
}

void UContactDamageSubsystem::BloodTrail(uint32 SourceId, const FVector& BodyWorld, float SpeedCmS, float Bleed01, float Dt)
{
	const float B = FMath::Clamp(Bleed01, 0.f, 1.5f);
	if (B < 0.04f || Dt <= 0.f) { return; }
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }

	FHitResult Ground;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactBloodTrail), false);
	if (!World->LineTraceSingleByChannel(Ground, BodyWorld + FVector(0.f, 0.f, 50.f), BodyWorld - FVector(0.f, 0.f, 240.f), ECC_Visibility, Q))
	{
		return;
	}
	const FVector At = Ground.ImpactPoint;
	const FVector N = Ground.ImpactNormal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Ground.ImpactNormal.GetSafeNormal();
	const double Now = World->GetTimeSeconds();

	FBloodTrailState& State = BloodTrails.FindOrAdd(SourceId);
	if (!State.bValid || (Now - State.LastTimeS) > 2.5 || FVector::DistSquared(State.LastPos, At) > FMath::Square(260.f))
	{
		State.LastPos = At;
		State.LastJitterPos = At;
		State.TricklePos = At;
		State.LastTimeS = Now;
		State.StillTimeS = 0.f;
		State.TrickleAccumCm = 0.f;
		State.TrickleLengthCm = 0.f;
		State.StepIdx = 0;
		State.bValid = true;
		return;
	}
	State.LastTimeS = Now;

	const FVector Delta = At - State.LastPos;
	const float Dist = static_cast<float>(Delta.Size());
	constexpr float FastSpeedCmS = 380.f;   // above a jog/walk: line breaks into scattered splatters/puddles

	if (SpeedCmS > FastSpeedCmS)
	{
		State.StillTimeS = 0.f;
		if (Dist >= 26.f)
		{
			const FVector Dir = Delta / Dist;
			const float SizeCm = FMath::Lerp(3.0f, 6.0f, FMath::Min(B, 1.f));
			const float Stretch = FMath::Lerp(1.25f, 1.95f, FMath::Clamp((SpeedCmS - FastSpeedCmS) / 300.f, 0.f, 1.f));
			SpawnMark(EMark::Blood, At, N, SizeCm, 0.f, Stretch, &Dir);
			State.LastPos = At;
			State.LastJitterPos = At;
			State.TricklePos = At;
			State.TrickleLengthCm = 0.f;
		}
		return;
	}

	auto TrailHash = [&](uint32 Salt) -> float
	{
		uint32 H = SourceId * 747796405u + State.StepIdx * 2891336453u + Salt * 277803737u;
		H = ((H >> ((H >> 28u) + 4u)) ^ H) * 277803737u;
		H = (H >> 22u) ^ H;
		return (H & 0xFFFFFFu) / 16777216.f;
	};
	const float StepThresh = FMath::Lerp(7.5f, 14.5f, TrailHash(1));
	if (Dist >= StepThresh)
	{
		// Imperfect, organic walking blood trail: lateral stride sway, random jitter, uneven thickness,
		// occasional broken gaps (dripping drops instead of a continuous ribbon), and side spatter.
		const FVector Dir = Delta / Dist;
		const FVector Right = FVector::CrossProduct(Dir, N).GetSafeNormal();
		const float Sway = FMath::Sin(State.StepIdx * 0.72f) * 5.5f + (TrailHash(2) - 0.5f) * 7.5f;
		const FVector JitterAt = At + Right * Sway;
		const FVector SegDelta = JitterAt - State.LastJitterPos;
		const float SegDist = static_cast<float>(SegDelta.Size());
		const FVector SegDir = (SegDist > 0.5f ? SegDelta / SegDist : Dir);
		const float YawJitter = (TrailHash(3) - 0.5f) * 26.f;
		const FVector TiltedDir = FQuat(N, FMath::DegreesToRadians(YawJitter)).RotateVector(SegDir);
		const float BaseWidth = FMath::Lerp(2.4f, 4.9f, FMath::Min(B, 1.f));
		const float WidthCm = BaseWidth * FMath::Lerp(0.52f, 1.55f, TrailHash(4));

		const float GapRoll = TrailHash(5);
		if (GapRoll < 0.24f)
		{
			// Brief natural break in the streak: 1-2 irregular drops instead of a solid line.
			const float DropSize = FMath::Lerp(2.0f, 4.4f, TrailHash(6)) * FMath::Lerp(0.8f, 1.25f, FMath::Min(B, 1.f));
			SpawnMark(EMark::Blood, JitterAt, N, DropSize, 0.f, FMath::Lerp(1.05f, 1.45f, TrailHash(7)), &TiltedDir);
			if (TrailHash(8) < 0.5f)
			{
				const FVector MidDrop = FMath::Lerp(State.LastJitterPos, JitterAt, 0.45f) + Right * ((TrailHash(9) - 0.5f) * 6.f);
				SpawnMark(EMark::Blood, MidDrop, N, DropSize * 0.65f, 0.f, 1.2f, &TiltedDir);
			}
		}
		else
		{
			const FVector Mid = (State.LastJitterPos + JitterAt) * 0.5f;
			const float Overlap = FMath::Lerp(0.46f, 0.78f, TrailHash(10));
			const float HalfLenCm = FMath::Max(SegDist * Overlap, WidthCm * 0.8f);
			SpawnMark(EMark::BloodLine, Mid, N, WidthCm, 0.f, HalfLenCm / FMath::Max(WidthCm, 0.5f), &TiltedDir);
		}

		// Occasional small satellite spatter flicked off to the side by a swinging foot/limb.
		if (TrailHash(11) < 0.34f)
		{
			const float SideSign = TrailHash(12) < 0.5f ? -1.f : 1.f;
			const FVector SpatPos = JitterAt + Right * (SideSign * FMath::Lerp(4.5f, 16.f, TrailHash(13))) + Dir * ((TrailHash(14) - 0.5f) * 6.f);
			const float SpatSize = FMath::Lerp(1.1f, 2.7f, TrailHash(15));
			SpawnMark(EMark::Blood, SpatPos, N, SpatSize, 0.f, FMath::Lerp(1.1f, 1.6f, TrailHash(16)), &Dir);
		}

		State.LastPos = At;
		State.LastJitterPos = JitterAt;
		State.TricklePos = At;
		State.StillTimeS = 0.f;
		State.TrickleAccumCm = 0.f;
		State.TrickleLengthCm = 0.f;
		++State.StepIdx;
		return;
	}

	// Stationary bleeding: trickle briefly, then switch to a growing puddle if staying in the same spot too long.
	if (SpeedCmS < 25.f && B > 0.08f)
	{
		State.StillTimeS += Dt;
		constexpr float PuddleDelayS = 2.0f;
		if (State.StillTimeS >= PuddleDelayS)
		{
			BloodPuddle(At, (1.4f + 3.2f * B) * Dt, N);
			return;
		}
	}

	if (SpeedCmS < 25.f && B > 0.1f && State.TrickleLengthCm < 55.f)
	{
		State.TrickleAccumCm += FMath::Lerp(3.5f, 10.f, FMath::Min(B, 1.f)) * Dt;
		if (State.TrickleAccumCm >= 5.f)
		{
			const float Step = 5.f;
			FVector Dir = FVector::VectorPlaneProject(FVector(0.f, 0.f, -1.f), N);
			if (Dir.SizeSquared() < 0.002f)
			{
				const float BaseAng = static_cast<float>(SourceId % 360) * (PI / 180.f);
				const float Curve = FMath::Sin(State.TrickleLengthCm * 0.14f + BaseAng) * 0.45f;
				FVector T, Bt;
				SurfaceAxes(N, T, Bt);
				Dir = (T * FMath::Cos(BaseAng + Curve) + Bt * FMath::Sin(BaseAng + Curve)).GetSafeNormal();
			}
			else
			{
				Dir.Normalize();
			}
			FVector Next = State.TricklePos + Dir * Step;
			FVector NextN = N;
			FHitResult StepHit;
			if (World->LineTraceSingleByChannel(StepHit, Next + N * 30.f, Next - N * 80.f, ECC_Visibility, Q))
			{
				Next = StepHit.ImpactPoint;
				NextN = StepHit.ImpactNormal.GetSafeNormal().IsNearlyZero() ? N : StepHit.ImpactNormal.GetSafeNormal();
			}
			const FVector Seg = Next - State.TricklePos;
			const float SegLen = static_cast<float>(Seg.Size());
			if (SegLen >= 1.f)
			{
				const float T01 = FMath::Clamp(State.TrickleLengthCm / 55.f, 0.f, 1.f);
				const float WidthCm = FMath::Lerp(3.4f, 1.5f, T01) * FMath::Lerp(0.75f, 1.15f, FMath::Min(B, 1.f));
				const FVector SegDir = Seg / SegLen;
				SpawnMark(EMark::BloodLine, (State.TricklePos + Next) * 0.5f, NextN, WidthCm, 0.f, (SegLen * 0.65f) / FMath::Max(WidthCm, 0.5f), &SegDir);
				State.TricklePos = Next;
				State.TrickleLengthCm += SegLen;
			}
			State.TrickleAccumCm -= Step;
		}
	}
}

void UContactDamageSubsystem::EnsureLobes(FBloodPuddle& P)
{
	if (!Holder) { return; }
	UMaterialInterface* Mat = MaterialFor(EMark::Blood);
	if (!Mat) { return; }

	FRandomStream Rng(FMath::FloorToInt(P.Seed * 100000.f) ^ 0xB100D);
	const int32 Want = FMath::Clamp(1 + FMath::FloorToInt(P.ShownRadiusCm / 16.f), 1, MaxLobesPerPuddle);

	FVector T, B;
	const FVector N = SurfaceAxes(P.Normal, T, B);

	while (P.Lobes.Num() < Want)
	{
		const int32 Idx = P.Lobes.Num();
		FBloodLobe& L = P.Lobes.AddDefaulted_GetRef();
		if (Idx == 0)
		{
			L.Offset = FVector::ZeroVector;
			L.RadiusScale = 1.f;
			L.RollDeg = Rng.FRandRange(0.f, 360.f);
		}
		else
		{
			const float Ang = Rng.FRandRange(0.f, 2.f * PI);
			const float Dist = Rng.FRandRange(0.25f, 0.85f);
			L.Offset = (T * FMath::Cos(Ang) + B * FMath::Sin(Ang)) * Dist; // scaled by ShownRadius later
			L.RadiusScale = Rng.FRandRange(0.28f, 0.62f);
			L.RollDeg = Rng.FRandRange(0.f, 360.f);
		}

		UDecalComponent* D = NewObject<UDecalComponent>(Holder, NAME_None, RF_Transient);
		D->SetupAttachment(Holder->GetRootComponent());
		D->SetDecalMaterial(Mat);
		D->SetFadeScreenSize(0.f);
		D->RegisterComponent();
		L.Decal = D;
	}
	P.BuiltLobes = P.Lobes.Num();
	(void)N;
}

void UContactDamageSubsystem::RefreshPuddle(FBloodPuddle& P)
{
	if (!Holder || P.ShownRadiusCm < 1.f) { return; }
	EnsureLobes(P);

	FVector T, B;
	const FVector N = SurfaceAxes(P.Normal, T, B);
	const float R = P.ShownRadiusCm;

	for (int32 i = 0; i < P.Lobes.Num(); ++i)
	{
		FBloodLobe& L = P.Lobes[i];
		if (!L.Decal) { continue; }
		const FVector Offset = (i == 0) ? FVector::ZeroVector : L.Offset * R;
		const float LobeR = R * L.RadiusScale * (i == 0 ? 1.f : 1.f);
		const FVector At = P.Pos + Offset + N * 1.4f;
		// Deferred decals project along local −X; width/height are the blot on the surface.
		L.Decal->DecalSize = FVector(FMath::Max(4.f, LobeR * 0.35f), LobeR * 1.55f, LobeR * 1.55f);
		FRotator Rot = FRotationMatrix::MakeFromX(-N).Rotator();
		Rot.Roll += L.RollDeg;
		L.Decal->SetWorldLocationAndRotation(At, Rot);
	}
}

void UContactDamageSubsystem::BloodPuddle(const FVector& Where, float AmountCm, const FVector& PreferNormal)
{
	Ensure();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !Holder || AmountCm <= 0.01f) { return; }
	if (!MaterialFor(EMark::Blood)) { return; }

	FVector At = Where;
	FVector N = PreferNormal.GetSafeNormal();
	FHitResult Ground;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactBloodPuddle), false);
	if (World->LineTraceSingleByChannel(Ground, Where + FVector(0, 0, 40.f), Where - FVector(0, 0, 220.f), ECC_Visibility, Q))
	{
		At = Ground.ImpactPoint;
		N = Ground.ImpactNormal;
	}
	else if (N.IsNearlyZero()) { N = FVector::UpVector; }

	const auto RadiusFromVol = [](float Vol)
	{
		return FMath::Clamp(6.f + FMath::Pow(FMath::Max(Vol, 0.f), 0.45f) * 3.0f, 6.f, 44.f);
	};

	const float MergeCm = 35.f;
	int32 Best = INDEX_NONE;
	float BestDist = MergeCm;
	for (int32 i = 0; i < BloodPuddles.Num(); ++i)
	{
		const float D = static_cast<float>(FVector::Dist(BloodPuddles[i].Pos, At));
		const float Reach = FMath::Max(BloodPuddles[i].TargetRadiusCm, BloodPuddles[i].ShownRadiusCm) + 12.f;
		if (D < BestDist && D < Reach) { BestDist = D; Best = i; }
	}

	if (Best == INDEX_NONE)
	{
		// Never evict puddles mid-match; they persist until Clear().
		FBloodPuddle& NewP = BloodPuddles.AddDefaulted_GetRef();
		NewP.Pos = At;
		NewP.Normal = N;
		NewP.Volume = AmountCm;
		NewP.TargetRadiusCm = RadiusFromVol(NewP.Volume);
		NewP.ShownRadiusCm = FMath::Min(7.f, NewP.TargetRadiusCm * 0.55f);
		NewP.Seed = FMath::Frac(At.X * 0.173f + At.Y * 0.291f + At.Z * 0.071f);
		RefreshPuddle(NewP);
		return;
	}

	FBloodPuddle& P = BloodPuddles[Best];
	P.Pos = FMath::Lerp(P.Pos, At, 0.08f);
	P.Normal = (P.Normal * 0.85f + N * 0.15f).GetSafeNormal();
	P.Volume += AmountCm;
	P.TargetRadiusCm = RadiusFromVol(P.Volume);
}

void UContactDamageSubsystem::Tick(float DeltaTime)
{
	if (BloodPuddles.Num() == 0 || DeltaTime <= 0.f) { return; }
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }

	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactBloodFlow), false);
	for (FBloodPuddle& P : BloodPuddles)
	{
		const bool bGrowing = P.ShownRadiusCm + 0.05f < P.TargetRadiusCm;
		if (bGrowing)
		{
			// Viscous spread: faster at first, then slows as the blot gets large.
			const float Speed = FMath::Lerp(14.f, 4.f, FMath::Clamp(P.ShownRadiusCm / 48.f, 0.f, 1.f));
			P.ShownRadiusCm = FMath::FInterpConstantTo(P.ShownRadiusCm, P.TargetRadiusCm, DeltaTime, Speed);
		}

		bool bMoved = false;
		// Slight downhill creep on slopes so pools feel liquid, not stamped.
		FVector T, B;
		const FVector N = SurfaceAxes(P.Normal, T, B);
		const FVector Downhill = FVector::VectorPlaneProject(FVector(0, 0, -1), N).GetSafeNormal();
		if (!Downhill.IsNearlyZero() && N.Z < 0.98f)
		{
			const float Creep = (1.2f + P.ShownRadiusCm * 0.015f) * DeltaTime;
			const FVector Next = P.Pos + Downhill * Creep;
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, Next + N * 30.f, Next - N * 80.f, ECC_Visibility, Q))
			{
				P.Pos = Hit.ImpactPoint;
				P.Normal = Hit.ImpactNormal;
				bMoved = true;
			}
		}

		if (bGrowing || bMoved) { RefreshPuddle(P); }
	}
}

void UContactDamageSubsystem::Scorch(const FVector& Center, float RadiusCm)
{
	Ensure();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
	const float R = FMath::Clamp(RadiusCm, 50.f, 1400.f);
	FHitResult Ground;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactScorch), false);
	if (World->LineTraceSingleByChannel(Ground, Center + FVector(0, 0, 120), Center - FVector(0, 0, R * 1.6f), ECC_Visibility, Q))
	{
		SpawnMark(EMark::Scorch, Ground.ImpactPoint, Ground.ImpactNormal, R * 1.15f, 300.f);
	}
	else
	{
		SpawnMark(EMark::Scorch, Center, FVector::UpVector, R, 300.f);
	}
	const int32 Rings = FMath::Clamp(FMath::RoundToInt(R / 160.f), 3, 8);
	for (int32 i = 0; i < Rings; ++i)
	{
		const float Ang = (i + 0.37f) * 2.399963f;
		const FVector Dir(FMath::Cos(Ang), FMath::Sin(Ang), 0.2f);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Center, Center + Dir.GetSafeNormal() * R, ECC_Visibility, Q))
		{
			SpawnMark(EMark::Scorch, Hit.ImpactPoint, Hit.ImpactNormal, FMath::Lerp(R * 0.4f, R * 0.12f, Hit.Time), 260.f);
			SpawnMark(EMark::Hole, Hit.ImpactPoint, Hit.ImpactNormal, FMath::Lerp(18.f, 7.f, Hit.Time), 240.f);
		}
	}
}

void UContactDamageSubsystem::Clear()
{
	for (FMark& M : Pool)
	{
		if (M.Decal) { M.Decal->DestroyComponent(); M.Decal = nullptr; }
		M.bAlive = false;
		M.bPermanent = false;
	}
	for (TObjectPtr<UDecalComponent>& D : BloodMarks)
	{
		if (D) { D->DestroyComponent(); D = nullptr; }
	}
	BloodMarks.Reset();
	for (FBloodPuddle& P : BloodPuddles)
	{
		for (FBloodLobe& L : P.Lobes)
		{
			if (L.Decal) { L.Decal->DestroyComponent(); L.Decal = nullptr; }
		}
	}
	BloodPuddles.Reset();
	BloodTrails.Reset();
	Live = 0;
}
