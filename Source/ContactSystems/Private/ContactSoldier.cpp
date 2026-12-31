// CONTACT - ContactSystems

#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactAnimInstance.h"
#include "ContactTreat.h"
#include "ContactBuild.h"
#include "ContactVehicle.h"
#include "ContactLoadout.h"
#include "ContactGrenade.h"
#include "ContactAudio.h"
#include "Components/CapsuleComponent.h"
#include "ContactMeshKit.h"
#include "ContactStance.h"
#include "ProceduralMeshComponent.h"
#include "ContactMovementComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Net/UnrealNetwork.h"
#include "Components/PointLightComponent.h"
#include "ContactFx.h"
#include "ContactDamage.h"
#include "ContactFeedback.h"
#include "ContactHitFeedback.h"
#include "ContactLog.h"
#include "ContactSurface.h"
#include "ContactTerrain.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ContactRecordingComponent.h"
#include "ContactChestCameraComponent.h"
#include "ContactCarry.h"
#include "ContactVehicle.h"
#include "ContactModels.h"
#include "HAL/IConsoleManager.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "EngineUtils.h"

namespace
{
	/** Marker in model/local cm (X forward). Prefer the sidecar def so ADS never bakes a posed world delta. */
	bool MarkerLocal(const FString&Slug, FName Name, FVector& Out)
	{
		if (const FContactModelNode* N = ContactAssets::GetDef(Slug).Find(Name))
		{
			Out = N->PivotCm;
			return true;
		}
		return false;
	}

	FVector MarkerLocalOrWorld(USceneComponent* Anchor, const FContactModelInstance& Model, const FString& Slug, FName Name, bool* bOk)
	{
		FVector Local;
		if (!Slug.IsEmpty() && MarkerLocal(Slug, Name, Local))
		{
			if (bOk) { *bOk = true; }
			return Local;
		}
		if (!Anchor)
		{
			if (bOk) { *bOk = false; }
			return FVector::ZeroVector;
		}
		bool Ok = false;
		const FVector World = Model.MarkerWorld(Name, &Ok);
		if (bOk) { *bOk = Ok; }
		if (!Ok) { return FVector::ZeroVector; }
		return Anchor->GetComponentTransform().InverseTransformPosition(World);
	}

	float Percentile(TArray<float>& Values, float Alpha)
	{
		if (Values.Num() == 0) { return 0.f; }
		Values.Sort();
		const int32 Index = FMath::Clamp(FMath::RoundToInt(Alpha * float(Values.Num() - 1)), 0, Values.Num() - 1);
		return Values[Index];
	}

} // namespace

/** Measure the handguard and pistol grip from the spawned body mesh, in the weapon anchor frame. */
void AContactSoldier::MeasureHoldSurfaces(FWeaponVisual& V)
{
		V.bHoldMeasured = false;
		if (!V.Anchor || V.Model.Meshes.Num() == 0) { return; }
		const FTransform AnchorInv = V.Anchor->GetComponentTransform().Inverse();
		TArray<FVector> Points;
		for (UStaticMeshComponent* SMC : V.Model.Meshes)
		{
			if (!SMC || !SMC->GetStaticMesh()) { continue; }
			const FStaticMeshRenderData* RD = SMC->GetStaticMesh()->GetRenderData();
			if (!RD || RD->LODResources.Num() == 0) { continue; }
			const FPositionVertexBuffer& Pos = RD->LODResources[0].VertexBuffers.PositionVertexBuffer;
			const FTransform ToAnchor = SMC->GetComponentTransform() * AnchorInv;
			const int32 Num = static_cast<int32>(Pos.GetNumVertices());
			FVector LocalMin(1.e9f), LocalMax(-1.e9f);
			Points.Reserve(Points.Num() + Num);
			for (int32 i = 0; i < Num; ++i)
			{
				const FVector P = ToAnchor.TransformPosition(FVector(Pos.VertexPosition(i)));
				Points.Add(P);
				LocalMin = LocalMin.ComponentMin(P);
				LocalMax = LocalMax.ComponentMax(P);
			}
			const FVector Rel = ToAnchor.GetLocation();
			UE_LOG(LogContact, Display, TEXT("CONTACT holdmesh %s rel %s scale %s bounds %s .. %s verts %d"),
				*SMC->GetName(), *Rel.ToCompactString(), *ToAnchor.GetScale3D().ToCompactString(),
				*LocalMin.ToCompactString(), *LocalMax.ToCompactString(), Num);
		}
		if (Points.Num() < 30)
		{
			UE_LOG(LogContact, Warning, TEXT("CONTACT hold surfaces: only %d gun vertices were readable"), Points.Num());
			return;
		}

		// Each weapon is measured from its own mesh around its own grip markers, so the seat follows that gun's
		// grip, handguard, pump, foregrip or stock instead of one shared offset.
		const bool bSidearm = V.HoldClass == 1;
		const bool bRpg = V.HoldClass == 3;
		TArray<float> GuardYs, GuardZs, GuardBelow;
		TArray<float> GripXs, GripYs, GripZs;
		for (const FVector& P : Points)
		{
			const float SupportX = bSidearm ? static_cast<float>(V.RightGrip.X) : static_cast<float>(V.LeftGrip.X);
			const float SupportZ = bSidearm ? static_cast<float>(V.RightGrip.Z) : static_cast<float>(V.LeftGrip.Z);
			if (FMath::Abs(P.X - SupportX) <= 4.2f && P.Z >= SupportZ - 11.f && P.Z <= SupportZ + 8.f && FMath::Abs(P.Y) <= 5.5f)
			{
				GuardYs.Add(static_cast<float>(P.Y));
				GuardZs.Add(static_cast<float>(P.Z));
				if (P.Z < SupportZ - 2.5f) { GuardBelow.Add(static_cast<float>(P.Z)); }
			}
			if (FMath::Abs(P.X - V.RightGrip.X) <= 7.5f && P.Z <= V.RightGrip.Z + 3.0f && P.Z >= V.RightGrip.Z - 9.f && FMath::Abs(P.Y) <= 3.4f)
			{
				GripXs.Add(static_cast<float>(P.X));
				GripYs.Add(static_cast<float>(P.Y));
				GripZs.Add(static_cast<float>(P.Z));
			}
		}
		if (GripXs.Num() < 12) { return; }
		V.GripLeft = Percentile(GripYs, 0.04f);
		V.GripRight = Percentile(GripYs, 0.96f);
		V.GripBack = Percentile(GripXs, 0.12f);
		V.GripFront = Percentile(GripXs, 0.88f);
		V.GripBottom = Percentile(GripZs, 0.04f);
		V.GripTop = Percentile(GripZs, 0.96f);
		if (V.GripFront - V.GripBack < 1.2f || V.GripRight - V.GripLeft < 1.0f) { return; }

		// A pistol grip drops well below the trigger. A stock wrist (lever guns, some bolt rifles) stays shallow.
		// The pump shotgun and the wood-stocked rifles are held by the wrist of the stock, which lies along the stock
		// rather than dropping like a pistol grip.
		const FString& Slug = LoadedSlug[FMath::Clamp(V.HoldClass, 0, 3)];
		const bool bStockWristModel = Slug.Contains(TEXT("m1garand")) || Slug.Contains(TEXT("m1carbine")) || Slug.Contains(TEXT("mosin"))
			|| Slug.Contains(TEXT("winchester")) || Slug.Contains(TEXT("wood-stock")) || Slug.Contains(TEXT("tanker-carbine"))
			|| Slug.Contains(TEXT("lever-action")) || Slug.Contains(TEXT("wood-bolt"));
		V.bStockGrip = V.HoldClass == 2 || bStockWristModel || (!bSidearm && !bRpg && (static_cast<float>(V.RightGrip.Z) - V.GripBottom) < 3.2f);

		if (GuardZs.Num() >= 12 && !bSidearm)
		{
			V.GuardLeft = Percentile(GuardYs, 0.04f);
			V.GuardRight = Percentile(GuardYs, 0.96f);
			V.GuardBottom = Percentile(GuardZs, 0.06f);
			V.GuardTop = Percentile(GuardZs, 0.94f);
			// A vertical foregrip hangs below the handguard line around the support marker.
			// The AUG's forward grip is built into the rifle and hangs below its support marker.
			V.bVerticalForegrip = !bRpg && (Slug.Contains(TEXT("aug"))
				|| (GuardBelow.Num() >= 20 && (static_cast<float>(V.LeftGrip.Z) - Percentile(GuardBelow, 0.08f)) > 4.5f));
			if (V.bVerticalForegrip)
			{
				V.ForegripBottom = GuardBelow.Num() > 0 ? Percentile(GuardBelow, 0.08f) : V.GuardBottom;
			}
		}
		else if (bSidearm)
		{
			V.GuardLeft = V.GripLeft;
			V.GuardRight = V.GripRight;
			V.GuardBottom = V.GripBottom;
			V.GuardTop = V.GripTop;
			V.bVerticalForegrip = false;
		}
		else
		{
			return;
		}
		if (bRpg) { V.bVerticalForegrip = true; V.ForegripBottom = V.GuardBottom; }
		V.bHoldMeasured = true;
		UE_LOG(LogContact, Display, TEXT("CONTACT hold surfaces %s class %d guard Y %.2f..%.2f Z %.2f..%.2f grip X %.2f..%.2f Y %.2f..%.2f Z %.2f..%.2f stock %d vertical %d"),
			*LoadedSlug[FMath::Clamp(V.HoldClass == 1 ? 1 : V.HoldClass == 2 ? 2 : V.HoldClass == 3 ? 3 : 0, 0, 3)],
			V.HoldClass, V.GuardLeft, V.GuardRight, V.GuardBottom, V.GuardTop,
			V.GripBack, V.GripFront, V.GripLeft, V.GripRight, V.GripBottom, V.GripTop,
			V.bStockGrip ? 1 : 0, V.bVerticalForegrip ? 1 : 0);
	}

namespace
{
	/** The palm of the glove: distance along the fingers, across the knuckles (index to little finger), and how far it stands off the wrist line. */
	const FVector PalmPoints[] = {
		FVector(3.0, -2.0, 4.5), FVector(3.0, 1.0, 3.1), FVector(5.0, -1.0, 4.4), FVector(5.0, 2.0, 2.2), FVector(5.0, 4.0, 2.2),
		FVector(7.0, -1.0, 3.2), FVector(7.0, 2.0, 1.8), FVector(8.5, 0.0, 1.9), FVector(8.5, 3.0, 1.7) };
	constexpr float WristToKnuckleCm = 8.6f;

	/** Brings an open hand in along the way its palm faces, through Wrist, until the palm rests on the weapon. HeelGap: how near the back half of the palm may come, when that differs. Returns the wrist. */
	FVector SeatPalm(const FContactGripField& Field, const FVector& Through, const FVector& Finger, const FVector& Knuckle, bool bLeft, float Gap, float MaxCm, float HeelGap = -100.f)
	{
		if (HeelGap < -99.f) { HeelGap = Gap; }
		const FVector F = Finger.GetSafeNormal();
		const FVector K = (Knuckle - F * FVector::DotProduct(Knuckle, F)).GetSafeNormal();
		const FVector P = FVector::CrossProduct(F, K) * (bLeft ? 1.0 : -1.0);
		const FVector Wrist = Through - P * (MaxCm * 0.5);
		for (float T = 0.f; T <= MaxCm; T += 0.1f)
		{
			for (const FVector& Q : PalmPoints)
			{
				if (Field.Distance(Wrist + P * T + F * Q.X + K * Q.Y + P * Q.Z) <= (Q.X < 6.0 ? HeelGap : Gap)) { return Wrist + P * T; }
			}
		}
		return Wrist + P * (MaxCm * 0.5f);
	}
}

void AContactSoldier::BuildHold(FWeaponVisual& V, const FString& Slug)
{
	V.Hold = FContactHold();
	V.LeftSlideCm = 0.f;
	if (!V.Anchor || V.Model.Meshes.Num() == 0) { return; }
	const bool bSidearm = V.HoldClass == 1, bRpg = V.HoldClass == 3, bPump = V.HoldClass == 2;

	// The trigger is its own part of every model. Everything about the firing hand is placed from it.
	const FContactModelDef& Def = ContactAssets::GetDef(Slug);
	bool bTrigger = false;
	FVector T = FVector::ZeroVector;
	for (const FContactModelNode& Node : Def.Nodes)
	{
		if (Node.Name.ToString().EndsWith(TEXT("_Trigger"))) { T = (Node.BoundsMinCm + Node.BoundsMaxCm) * 0.5; bTrigger = true; break; }
	}
	FVector Main, Off;
	if (!bTrigger || !MarkerLocal(Slug, TEXT("grip_main"), Main)) { return; }
	if (!MarkerLocal(Slug, TEXT("grip_offhand"), Off)) { Off = V.LeftGrip + FVector(0.f, 0.f, 3.f); }
	const double Cy = T.Y;

	struct FShared { FContactHold Hold; FWeaponVisual::FSeat Seat[2]; FVector Anchor; float Slide; bool bStock; };
	static TMap<FString, FShared> Known;   // a gun is the same shape in everybody's hands
	if (const FShared* K = Known.Find(Slug))
	{
		V.Hold = K->Hold; V.Seat[0] = K->Seat[0]; V.Seat[1] = K->Seat[1]; V.HoldLeftAnchor = K->Anchor; V.LeftSlideCm = K->Slide; V.bStockGrip = K->bStock;
		return;
	}

	// ---- the surface, as points closer together than the field's cells ----
	const FBox RightBox(FVector(T.X - 17.0, Cy - 8.0, T.Z - 14.0), FVector(T.X + 7.0, Cy + 8.0, T.Z + 8.0));
	const FBox LeftBox(FVector(Off.X - 38.0, Cy - 8.0, Off.Z - 17.0), FVector(Off.X + 17.0, Cy + 8.0, Off.Z + 8.0));
	const FTransform AnchorInv = V.Anchor->GetComponentTransform().Inverse();
	TArray<USceneComponent*> Skip;
	for (const TPair<FName, USceneComponent*>& Pivot : V.Model.Pivots)
	{
		if (Pivot.Value && Pivot.Key.ToString().EndsWith(TEXT("_Trigger"))) { Skip.Add(Pivot.Value); }   // the finger goes to it, not around it
	}
	if (V.bMagHiddenAtRest && V.MagGeo) { Skip.Add(V.MagGeo); }
	TArray<FVector3f> RightPoints, LeftPoints;
	const bool bHandGuard = Slug.Contains(TEXT("aug"));   // the trigger guard goes round the whole hand, so the fingers are inside it
	const double GuardFrom = bHandGuard ? -2.8 : 0.8, GuardBelow = bHandGuard ? 1.0 : 3.0;
	for (UStaticMeshComponent* SMC : V.Model.Meshes)
	{
		if (!SMC || !SMC->GetStaticMesh() || Skip.ContainsByPredicate([SMC](USceneComponent* S) { return SMC == S || SMC->IsAttachedTo(S); })) { continue; }
		const FStaticMeshRenderData* RD = SMC->GetStaticMesh()->GetRenderData();
		if (!RD || RD->LODResources.Num() == 0) { continue; }
		const FStaticMeshLODResources& Lod = RD->LODResources[0];
		const FPositionVertexBuffer& Pos = Lod.VertexBuffers.PositionVertexBuffer;
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		const FTransform ToAnchor = SMC->GetComponentTransform() * AnchorInv;
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			const FVector A = ToAnchor.TransformPosition(FVector(Pos.VertexPosition(Indices[I]))), B = ToAnchor.TransformPosition(FVector(Pos.VertexPosition(Indices[I + 1]))), C = ToAnchor.TransformPosition(FVector(Pos.VertexPosition(Indices[I + 2])));
			FBox Tri(ForceInit); Tri += A; Tri += B; Tri += C;
			const bool bR = RightBox.Intersect(Tri), bL = !bSidearm && LeftBox.Intersect(Tri);
			if (!bR && !bL) { continue; }
			const int32 Nu = FMath::Clamp(FMath::CeilToInt(FVector::Dist(A, B) / 0.3), 1, 400), Nv = FMath::Clamp(FMath::CeilToInt(FVector::Dist(A, C) / 0.3), 1, 400);
			for (int32 U = 0; U <= Nu; ++U)
			{
				for (int32 W = 0; W <= Nv; ++W)
				{
					const double Fu = double(U) / Nu, Fv = (1.0 - Fu) * double(W) / Nv;
					const FVector P = A + (B - A) * Fu + (C - A) * Fv;
					// Below and ahead of the trigger there is only a magazine, or a guard around the whole hand: nothing these fingers close on.
					if (bR && RightBox.IsInsideOrOn(P) && !(P.X > T.X + GuardFrom && P.Z < T.Z - GuardBelow)) { RightPoints.Add(FVector3f(P)); }
					if (bL && LeftBox.IsInsideOrOn(P)) { LeftPoints.Add(FVector3f(P)); }
				}
			}
		}
	}
	TSharedPtr<FContactGripField, ESPMode::ThreadSafe> Right = MakeShared<FContactGripField, ESPMode::ThreadSafe>(), Left = MakeShared<FContactGripField, ESPMode::ThreadSafe>();
	if (!Right->Build(RightPoints, RightBox)) { return; }
	if (bSidearm)
	{
		// The support hand closes on the grip under the trigger guard; the guard and the frame above are not what it holds.
		LeftPoints = RightPoints.FilterByPredicate([&](const FVector3f& P) { return P.Z < T.Z - 2.7; });
		if (!Left->Build(LeftPoints, RightBox)) { return; }
	}
	else if (!Left->Build(LeftPoints, LeftBox)) { return; }

	FVector Hit;
	auto LeftSideAt = [&](const FContactGripField& Field, double X, double Z, double Otherwise)
	{
		return Field.March(FVector(X, Cy - 7.5, Z), FVector::RightVector, 8.f, 0.f, Hit) ? Hit.Y : Otherwise;
	};

	// ---- the firing hand ----
	// A pistol grip hangs close behind the trigger. The wrist of a stock runs back from it, about ten centimetres along.
	const bool bStock = !bSidearm && !bRpg && (T.X - Main.X) > 7.0 && (T.Z - Main.Z) < 2.6;
	V.bStockGrip = bStock;
	double Backstrap = T.X - 6.5, StockMid = Main.Z, StockLow = Main.Z - 2.2;
	if (bStock)
	{
		double Lo = Main.Z - 2.2, Hi = Main.Z + 2.2;
		if (Right->March(FVector(T.X - 7.5, Cy, T.Z - 13.5), FVector::UpVector, 21.f, 0.f, Hit)) { Lo = Hit.Z; }
		if (Right->March(FVector(T.X - 7.5, Cy, T.Z + 7.5), -FVector::UpVector, 21.f, 0.f, Hit)) { Hi = Hit.Z; }
		StockMid = Hi - Lo < 9.0 ? 0.5 * (Lo + Hi) : Lo + 2.6;
		// Some stocks drop into a half pistol grip here. The hand stays up behind the trigger, and only the fingers follow the drop.
		StockLow = FMath::Max(Lo, T.Z - 3.4);
		StockMid = FMath::Max(StockMid, StockLow + 2.0);
	}
	else if (Right->March(FVector(T.X - 16.5, Cy, T.Z - 3.2), FVector::ForwardVector, 14.f, 0.f, Hit)) { Backstrap = FMath::Clamp(Hit.X, T.X - 8.5, T.X - 4.8); }
	// The middle finger goes round the grip underneath the trigger guard, so a guard that hangs low takes the hand down with it.
	double UnderGuard = T.Z - 3.2;
	if (!bStock && !bHandGuard)
	{
		for (const double X : { -1.0, 0.0 })
		{
			if (Right->March(FVector(T.X + X, Cy, T.Z - 6.5), FVector::UpVector, 5.5f, 0.f, Hit)) { UnderGuard = FMath::Min(UnderGuard, FMath::Max(Hit.Z - 1.0, T.Z - 4.8)); }
		}
	}
	for (int32 Sights = 0; Sights < 2; ++Sights)
	{
		FWeaponVisual::FSeat& S = V.Seat[Sights];
		FVector Knuckles;
		if (bSidearm)
		{
			// The web of the hand goes behind the backstrap with the ball of the thumb round onto the left side, so the hand points along the barrel
			// and the wrist takes the angle of the forearm. Laid along the right side instead, the hand left the back of the grip bare.
			S.RightFinger = (Sights ? FVector(0.95, -0.05, 0.0) : FVector(0.95, 0.0, -0.14)).GetSafeNormal();
			S.RightKnuckle = FVector(-0.22, 0.0, -0.97).GetSafeNormal();
			const double Panel = Right->March(FVector(Backstrap + 3.0, Cy + 7.5, T.Z - 4.5), -FVector::RightVector, 7.5f, 0.f, Hit) ? Hit.Y : Cy + 1.5;
			const FVector F = S.RightFinger, K = (S.RightKnuckle - F * FVector::DotProduct(S.RightKnuckle, F)).GetSafeNormal(), P = -FVector::CrossProduct(F, K);
			// Pushed forward onto the grip until the ball of the thumb is against it, but never so far that the fingers start ahead of it.
			double Ahead = -1.0;
			auto Touches = [&](const FVector& Wrist)
			{
				for (const FVector& Q : PalmPoints) { if (Q.X < 6.0 && Q.Z > 3.0 && Right->Distance(Wrist + F * Q.X + K * Q.Y + P * Q.Z) <= -0.6f) { return true; } }
				return false;
			};
			do { S.RightWrist = FVector(Backstrap + Ahead, Panel + 1.6, UnderGuard) - F * WristToKnuckleCm; Ahead += 0.1; } while (Ahead <= 4.85 && !Touches(S.RightWrist));
			continue;
		}
		if (bStock)
		{
			// Low on the side of the stock and rolled a little under it, so the fingers close underneath and the thumb goes over the top.
			S.RightFinger = (Sights ? FVector(0.92, -0.38, -0.08) : FVector(0.93, -0.20, -0.27)).GetSafeNormal();
			S.RightKnuckle = (Sights ? FVector(-0.25, -0.42, -0.86) : FVector(-0.42, -0.38, -0.82)).GetSafeNormal();
			Knuckles = FVector(T.X - 5.7, Cy + 3.2, StockLow + 1.3);
		}
		else
		{
			// The forearm comes down onto the grip at the hip and up to it in the sights, so the hand pivots a little about its knuckles.
			const double Inward = Sights ? 0.37 : 0.19, Downward = Sights ? 0.08 : 0.18;
			S.RightFinger = FVector(0.95, -Inward, -Downward).GetSafeNormal();
			S.RightKnuckle = FVector(-0.22, 0.0, -0.97).GetSafeNormal();
			// The web of the hand is up against the backstrap, and the middle finger just under the trigger guard.
			// Turned inward for the sights, the index knuckle falls back from the trigger, so the hand sits a little farther forward to make up for it.
			Knuckles = FVector(FMath::Lerp(T.X - 2.8, Backstrap + 4.8, 0.75) + (Sights ? 0.8 : 0.0), Cy + 3.8, UnderGuard);
		}
		S.RightWrist = SeatPalm(*Right, Knuckles - S.RightFinger * WristToKnuckleCm, S.RightFinger, S.RightKnuckle, false, 0.f, 12.f);
	}
	if (bStock) { V.Hold.ThumbRest[1] = FVector(T.X - 6.0, LeftSideAt(*Right, T.X - 6.0, StockMid + 1.0, Cy - 2.0) - 0.9, StockMid + 1.2); }
	else if (bSidearm) { V.Hold.ThumbRest[1] = FVector(T.X - 1.0, LeftSideAt(*Right, T.X - 1.0, T.Z + 0.8, Cy - 1.5) - 1.0, T.Z + 0.8); }
	else { V.Hold.ThumbRest[1] = FVector(T.X - 4.0, LeftSideAt(*Right, T.X - 4.0, T.Z - 1.6, Cy - 1.5) - 1.0, T.Z - 1.6); }

	// ---- the support hand ----
	const bool bHanging = bRpg || Slug.Contains(TEXT("aug"));
	V.Hold.Support = bSidearm ? EContactSupportHold::OverFiringHand : bHanging ? EContactSupportHold::VerticalGrip : EContactSupportHold::UnderGuard;
	double Bottom = Off.Z - 2.0;
	if (V.Hold.Support == EContactSupportHold::UnderGuard)
	{
		// A shorter reach than the marker's: the hand holds as far back along the same underside as it can.
		auto Under = [&](double X, double& Out)
		{
			// Across the width of a palm: a folded bipod's legs lie either side of the middle.
			bool bAny = false;
			for (const double Side : { 0.0, -1.8, 1.8, -3.2, 3.2 })
			{
				if (Left->March(FVector(X, Cy + Side, Off.Z - 16.5), FVector::UpVector, 20.f, 0.f, Hit) && (!bAny || Hit.Z < Out)) { Out = Hit.Z; bAny = true; }
			}
			return bAny;
		};
		double Mid = Bottom;
		if (Under(Off.X, Mid) || Under(Off.X - 4.0, Mid)) { Bottom = Mid; }
		// The palm covers a hand's breadth behind the marker, and must lie on one level underside: not on a magazine, a trigger guard or a step.
		auto Level = [&](double Slide)
		{
			for (const double Back : { 10.5, 8.5, 6.5, 4.5, 2.5 })
			{
				double Z = 0.0;
				if (!Under(Off.X - Slide - Back, Z) || FMath::Abs(Z - Bottom) > 2.2) { return false; }
			}
			return true;
		};
		const double Comfortable = bPump ? 29.0 : 26.0;
		FString Profile;
		for (double X = Off.X + 8.0; X > T.X; X -= 1.5) { double Z = 0.0; Profile += Under(X, Z) ? FString::Printf(TEXT(" %.1f"), Z) : FString(TEXT(" -")); }
		UE_LOG(LogContact, Display, TEXT("CONTACT underside %s from %.1f back to the trigger at %.1f:%s"), *Slug, Off.X + 8.0, T.X, *Profile);
		if (Level(0.0))
		{
			for (double Slide = 0.5; Slide <= 17.0 && Off.X - Slide - Main.X >= Comfortable && Level(Slide); Slide += 0.5) { V.LeftSlideCm = static_cast<float>(Slide); }
		}
		else
		{
			// Something hangs down behind the marker: hold in front of it, or behind it if that is nearer.
			for (double Step = 0.5; Step <= 10.0; Step += 0.5)
			{
				if (Level(-Step)) { V.LeftSlideCm = static_cast<float>(-Step); break; }
				if (Off.X - Step - Main.X >= Comfortable && Level(Step)) { V.LeftSlideCm = static_cast<float>(Step); break; }
			}
		}
	}
	const double Lx = Off.X - V.LeftSlideCm;
	for (int32 Sights = 0; Sights < 2; ++Sights)
	{
		FWeaponVisual::FSeat& S = V.Seat[Sights];
		switch (V.Hold.Support)
		{
		case EContactSupportHold::OverFiringHand:
			// Closed over the firing hand's fingers from the left, its index finger under the trigger guard.
			// The heel of the palm fills the side of the grip the firing hand leaves open; only the front of it lies over that hand's fingertips.
			S.LeftFinger = (Sights ? FVector(0.88, 0.27, -0.08) : FVector(0.88, 0.22, -0.30)).GetSafeNormal();
			S.LeftKnuckle = (Sights ? FVector(-0.19, 0.0, -0.98) : FVector(-0.36, 0.0, -0.93)).GetSafeNormal();
			S.LeftWrist = SeatPalm(*Left, FVector(T.X - 9.5, Cy - 4.6, T.Z - 4.9 - S.LeftFinger.Z * WristToKnuckleCm), S.LeftFinger, S.LeftKnuckle, true, 1.2f, 14.f, -0.8f);
			break;
		case EContactSupportHold::VerticalGrip:
			// The launcher's rear grip is close to the chest: the forearm comes across the body and the hand closes on it from the front.
			S.LeftFinger = (bRpg ? FVector(0.25, 0.95, -0.15) : FVector(0.80, 0.50, -0.30)).GetSafeNormal();
			S.LeftKnuckle = (bRpg ? FVector(0.0, -0.15, -0.99) : FVector(-0.15, 0.0, -0.98)).GetSafeNormal();
			S.LeftWrist = SeatPalm(*Left, (bRpg ? FVector(Lx + 3.5, Cy + 1.6, Off.Z + 0.6) : FVector(Lx + 1.2, Cy - 3.2, Off.Z + 0.6)) - S.LeftFinger * WristToKnuckleCm, S.LeftFinger, S.LeftKnuckle, true, 0.f, 14.f);
			break;
		default:
			// The forearm arrives from the left, behind and below, so the hand crosses under at an angle: palm up against the underside,
			// fingers up the far side, thumb up the near side.
			S.LeftFinger = FVector(0.71, 0.70, 0.0).GetSafeNormal();
			S.LeftKnuckle = FVector(-0.70, 0.71, 0.0).GetSafeNormal();
			S.LeftWrist = SeatPalm(*Left, FVector(Lx - 11.8, Cy - 4.6, Bottom - 3.4), S.LeftFinger, S.LeftKnuckle, true, 0.f, 12.f);
			break;
		}
	}
	switch (V.Hold.Support)
	{
	case EContactSupportHold::OverFiringHand: V.Hold.ThumbRest[0] = FVector(T.X + 2.0, LeftSideAt(*Right, T.X + 2.0, T.Z + 1.0, Cy - 1.5) - 1.1, T.Z - 0.6); break;
	case EContactSupportHold::VerticalGrip: V.Hold.ThumbRest[0] = FVector(Lx + (bRpg ? -1.0 : 0.5), LeftSideAt(*Left, Lx + (bRpg ? -1.0 : 0.5), Off.Z + 2.5, Cy - 1.8) - 1.0, Off.Z + 2.5); break;
	default: V.Hold.ThumbRest[0] = FVector(Lx - 2.1, LeftSideAt(*Left, Lx - 2.1, Bottom + 2.8, Cy - 2.4) - 1.0, Bottom + 2.8); break;
	}
	V.HoldLeftAnchor = bSidearm ? FVector::ZeroVector : FVector(Lx, 0.0, Off.Z - 3.0);
	V.Hold.Field[0] = Left; V.Hold.Field[1] = Right;
	if (!bHandGuard)
	{
		// The hand has been placed clear of the trigger guard. What the lower fingers close on is the grip behind it, so the bow must not
		// stop them half way: they would be left pointing along it.
		const double BowFrom = T.X - (bStock ? 4.0 : 1.8), BowBelow = T.Z - (bStock ? 0.6 : 1.0);
		const TArray<FVector3f> GripPoints = RightPoints.FilterByPredicate([&](const FVector3f& P) { return !(P.X > BowFrom && P.Z < BowBelow); });
		TSharedPtr<FContactGripField, ESPMode::ThreadSafe> Grip = MakeShared<FContactGripField, ESPMode::ThreadSafe>();
		if (Grip->Build(GripPoints, RightBox)) { V.Hold.Field[1] = Grip; }
	}
	V.Hold.Trigger = T + FVector(0.2, 0.3, 0.0);
	V.Hold.FrameRest = T + FVector(4.3, 2.0, 2.4);
	{
		// The guard is a thin strap and the frame above it is not, so the first height that is thick all along the finger is the frame.
		auto RightSideAt = [&](double X, double Z) { return Right->March(FVector(X, Cy + 7.5, Z), -FVector::RightVector, 7.5f, 0.f, Hit) ? Hit.Y - Cy : 0.0; };
		for (double Up = 0.4; Up <= 5.0; Up += 0.3)
		{
			if (FMath::Min(RightSideAt(T.X + 2.0, T.Z + Up), RightSideAt(T.X + 4.3, T.Z + Up)) < 0.9) { continue; }
			const double Z = T.Z + Up + 0.8;
			V.Hold.FrameRest = FVector(T.X + 4.3, Cy + FMath::Clamp(FMath::Max(RightSideAt(T.X + 2.0, Z), RightSideAt(T.X + 4.3, Z)), 0.9, 3.4) + 0.9, Z);
			break;
		}
	}
	V.Hold.bStockGrip = bStock;
	V.Hold.bValid = true;
	Known.Add(Slug, FShared{ V.Hold, { V.Seat[0], V.Seat[1] }, V.HoldLeftAnchor, V.LeftSlideCm, bStock });
	UE_LOG(LogContact, Display, TEXT("CONTACT seat %s stock %d trigger %s knuckles %.1f backstrap %.1f stockmid %.1f wristR %s | support %d under %.1f slide %.1f wristL %s | thumbs R %s L %s | frame %s"),
		*Slug, bStock ? 1 : 0, *T.ToCompactString(), UnderGuard - T.Z, Backstrap - T.X, StockMid, *V.Seat[0].RightWrist.ToCompactString(), static_cast<int32>(V.Hold.Support), Bottom, V.LeftSlideCm,
		*V.Seat[0].LeftWrist.ToCompactString(), *V.Hold.ThumbRest[1].ToCompactString(), *V.Hold.ThumbRest[0].ToCompactString(), *(V.Hold.FrameRest - T).ToCompactString());
}

void AContactSoldier::ApplyHoldSeat(const FWeaponVisual& V, const FVector& RightGrip, const FVector& LeftGrip)
{
		bHasHoldSeat = false;
		HoldGuardLeft = V.bHoldMeasured ? V.GuardLeft : -2.4f;
		HoldGuardRight = V.bHoldMeasured ? V.GuardRight : 2.4f;
		HoldGuardBottom = V.bHoldMeasured ? V.GuardBottom : static_cast<float>(LeftGrip.Z) - 1.5f;
		HoldGuardTop = V.bHoldMeasured ? V.GuardTop : static_cast<float>(LeftGrip.Z) + 3.f;
		HoldGripLeft = V.bHoldMeasured ? V.GripLeft : static_cast<float>(RightGrip.Y) - 1.6f;
		HoldGripRight = V.bHoldMeasured ? V.GripRight : static_cast<float>(RightGrip.Y) + 1.6f;
		HoldGripBack = V.bHoldMeasured ? V.GripBack : static_cast<float>(RightGrip.X) - 2.4f;
		HoldGripFront = V.bHoldMeasured ? V.GripFront : static_cast<float>(RightGrip.X) + 2.4f;
		const float GripBottom = V.bHoldMeasured ? V.GripBottom : static_cast<float>(RightGrip.Z) - 5.f;
		const float GripTop = V.bHoldMeasured ? V.GripTop : static_cast<float>(RightGrip.Z) + 1.f;
		HoldGripBottom = GripBottom;
		HoldGripTop = GripTop;
		const float GripMidZ = 0.5f * (GripBottom + GripTop);
		const bool bSidearm = V.HoldClass == 1;
		const bool bRpg = V.HoldClass == 3;

		Hold = V.Hold;
		if (V.Hold.bValid)
		{
			const FWeaponVisual::FSeat& A = V.Seat[0];
			const FWeaponVisual::FSeat& B = V.Seat[1];
			const float Up = FMath::SmoothStep(0.f, 1.f, AimAlpha);
			const FVector Moved = bSidearm ? FVector::ZeroVector : FVector(LeftGrip.X - V.HoldLeftAnchor.X, 0.f, 0.f);   // the pump, worked back and forward
			HoldRightWristLocal = FMath::Lerp(A.RightWrist, B.RightWrist, Up);
			HoldRightFingerLocal = FMath::Lerp(A.RightFinger, B.RightFinger, Up).GetSafeNormal();
			HoldRightKnuckleLocal = FMath::Lerp(A.RightKnuckle, B.RightKnuckle, Up).GetSafeNormal();
			HoldLeftWristLocal = FMath::Lerp(A.LeftWrist, B.LeftWrist, Up) + Moved;
			HoldLeftFingerLocal = FMath::Lerp(A.LeftFinger, B.LeftFinger, Up).GetSafeNormal();
			HoldLeftKnuckleLocal = FMath::Lerp(A.LeftKnuckle, B.LeftKnuckle, Up).GetSafeNormal();
			Hold.FieldShift[0] = Moved;
			Hold.ThumbRest[0] += Moved;
			bHasHoldSeat = true;
			return;
		}

		// Without a measurable model (a dedicated server, or the procedural stand-ins) the hands go by the grip boxes.
		// Weapon frame: +X toward the muzzle, +Y to the shooter's right, +Z up.
		// The wrist bone is at the base of the hand, so it sits behind and outside the surface the palm touches.
		if (V.bHoldMeasured && V.bStockGrip)
		{
			// Stock wrist: the firing hand lies along the small of the stock, fingers curling underneath.
			HoldRightWristLocal = FVector(HoldGripBack - 5.2f, HoldGripRight + 2.0f, 0.5f * (GripBottom + GripTop));
			HoldRightFingerLocal = FVector(0.96f, -0.05f, 0.18f).GetSafeNormal();
			HoldRightKnuckleLocal = FVector(0.f, 0.15f, -1.f).GetSafeNormal();
		}
		else
		{
			// Pistol grip: wrist behind the backstrap and on the right, fingers forward around the front strap.
			// The glove's palm is about 3.5 cm in front of the wrist line and its knuckles are 8.6 cm ahead of the wrist.
			// The knuckles belong at the front right edge of the grip, so the fingers cross the front strap and the
			// middle finger sits just under the trigger guard with the index level with the trigger.
			const float WristX = FMath::Clamp(HoldGripFront - 9.0f, HoldGripBack - 3.5f, HoldGripBack + 0.8f);
			// The forearm comes down onto the grip at the hip and up to it in the sights, so the hand pivots a little about its knuckles.
			const float Sights = FMath::SmoothStep(0.f, 1.f, AimAlpha);
			const float Inward = FMath::Lerp(0.19f, 0.28f, Sights), Downward = FMath::Lerp(0.23f, 0.12f, Sights);
			HoldRightWristLocal = FVector(WristX, HoldGripRight + 2.4f + 8.6f * Inward, GripTop - 1.2f + 8.6f * Downward);
			HoldRightFingerLocal = FVector(0.95f, -Inward, -Downward).GetSafeNormal();
			HoldRightKnuckleLocal = FVector(-0.22f, 0.f, -0.97f).GetSafeNormal();
			if (bSidearm)
			{
				// Seat the firing hand higher on a pistol so the little finger stays on the grip
				// instead of hanging below its bottom.
				HoldRightWristLocal.Z = GripTop + 1.6f;
				HoldRightFingerLocal = FVector(0.97f, -0.06f, -0.10f).GetSafeNormal();
			}
		}

		if (bSidearm)
		{
			// Two-handed pistol grip: the support hand closes over the left side of the firing hand and the grip.
			// Seating the wrist at the top of the grip carried the support fingers up onto the slide.
			HoldLeftWristLocal = FVector(HoldGripBack + 1.0f, HoldGripLeft - 1.3f, GripTop + 1.15f);
			// The support fingers close around the front of the grip. A straight cross-hand aim left the
			// little finger out past the right side of the pistol, and a low wrist dropped the glove below it.
			HoldLeftFingerLocal = FVector(0.62f, 0.74f, 0.06f).GetSafeNormal();
			HoldLeftKnuckleLocal = FVector(0.02f, 0.f, -1.f).GetSafeNormal();
		}
		else if (bRpg || (V.bHoldMeasured && V.bVerticalForegrip))
		{
			// Vertical foregrip or launcher grip: the support hand wraps it from the left, like a pistol grip.
			const float Bottom = V.bHoldMeasured && V.bVerticalForegrip ? V.ForegripBottom : HoldGuardBottom;
			// The foregrip hangs from the rifle, and seating the wrist at the middle of that whole drop left the
			// hand hanging below the grip. Keep the wrist on the upper part of the foregrip, against the rifle.
			// Keep the wrist on the upper part of the foregrip so the fingers wrap the hanging grip
			// instead of closing in a fist underneath it. The thumb is brought down onto the grip after the wrap.
			HoldLeftWristLocal = FVector(LeftGrip.X - 4.8f, HoldGuardLeft - 2.2f, FMath::Lerp(Bottom, HoldGuardTop, 0.74f));
			HoldLeftFingerLocal = FVector(0.92f, 0.16f, -0.20f).GetSafeNormal();
			HoldLeftKnuckleLocal = FVector(0.20f, 0.f, -1.f).GetSafeNormal();
		}
		else
		{
			// Handguard, pump or forend: palm under the underside, fingers running forward along it toward the
			// muzzle and curling up against the sides of the handguard.
			// The forearm arrives from the left, behind and below, so the hand crosses under the handguard at an angle:
			// palm up against the underside, fingers up the far side, thumb up the near side.
			// The palm is 3.5 cm above the wrist line, so the wrist sits that far under the surface it touches.
			HoldLeftWristLocal = FVector(LeftGrip.X - 11.8f, 0.5f * (HoldGuardLeft + HoldGuardRight) - 4.6f, HoldGuardBottom - 3.4f);
			HoldLeftFingerLocal = FVector(0.71f, 0.70f, 0.f).GetSafeNormal();
			HoldLeftKnuckleLocal = FVector(-0.70f, 0.71f, 0.f).GetSafeNormal();
		}
		if (HoldLeftFingerLocal.IsNearlyZero() || HoldRightFingerLocal.IsNearlyZero()) { return; }
		bHasHoldSeat = true;
}

namespace
{
	/** Right pistol grip + left foregrip from sidecar markers (hard sockets; fallbacks log once per slug). */
	void ApplyGripMarkers(USceneComponent* Anchor, const FContactModelInstance& Model, const FString& Slug, FVector& OutRight, FVector& OutLeft, const FVector& FallbackRight, const FVector& FallbackLeft)
	{
		bool bMain = false, bOff = false;
		const FVector Main = MarkerLocalOrWorld(Anchor, Model, Slug, TEXT("grip_main"), &bMain);
		const FVector Off = MarkerLocalOrWorld(Anchor, Model, Slug, TEXT("grip_offhand"), &bOff);
		OutRight = bMain ? Main : FallbackRight;
		OutLeft = bOff ? Off : FallbackLeft;
		UE_LOG(LogContact, Display, TEXT("CONTACT grips %s main %s (%.2f, %.2f, %.2f) off %s (%.2f, %.2f, %.2f)"),
			*Slug, bMain ? TEXT("ok") : TEXT("fallback"), OutRight.X, OutRight.Y, OutRight.Z, bOff ? TEXT("ok") : TEXT("fallback"), OutLeft.X, OutLeft.Y, OutLeft.Z);
		if (!bMain || !bOff)
		{
			static TSet<FString> Logged;
			if (!Logged.Contains(Slug))
			{
				Logged.Add(Slug);
				UE_LOG(LogContact, Warning, TEXT("CONTACT weapon mounts: %s missing %s%s%s — using fallback grip vectors (hands may float)."),
					*Slug, !bMain ? TEXT("grip_main") : TEXT(""), (!bMain && !bOff) ? TEXT("+") : TEXT(""), !bOff ? TEXT("grip_offhand") : TEXT(""));
			}
		}
	}

	/** Seat the magazine in the gun anchor frame (nested pivots → world then inverse). */
	void SeatMagazine(USceneComponent* Anchor, const FContactModelInstance& Model, const FString& Slug, const TCHAR* GroupName, const TCHAR* GeoName,
		FVector& OutCentre, FVector& OutPivotRel, FVector& OutGeoRest, USceneComponent*& OutGeo, FVector& OutRounds, FVector& OutSpare)
	{
		OutGeo = Model.Pivot(GeoName);
		if (!OutGeo)
		{
			static TSet<FString> Logged;
			const FString Key = Slug + TEXT(":") + GeoName;
			if (!Logged.Contains(Key))
			{
				Logged.Add(Key);
				UE_LOG(LogContact, Warning, TEXT("CONTACT weapon mounts: %s missing %s — magazine seating will be wrong."), *Slug, GeoName);
			}
		}
		if (USceneComponent* Group = Model.Pivot(GroupName))
		{
			OutPivotRel = Anchor
				? Anchor->GetComponentTransform().InverseTransformPosition(Group->GetComponentLocation())
				: Group->GetRelativeLocation();
		}
		if (OutGeo)
		{
			OutGeoRest = OutGeo->GetRelativeLocation();
			OutCentre = Anchor
				? Anchor->GetComponentTransform().InverseTransformPosition(OutGeo->GetComponentLocation())
				: (OutPivotRel + OutGeoRest);
		}
		if (const FContactModelNode* Mag = ContactAssets::GetDef(Slug).Find(GeoName))
		{
			if (Mag->Mesh != NAME_None)
			{
				const double H = FMath::Max(Mag->BoundsMaxCm.Z - Mag->BoundsMinCm.Z, 2.0);
				const double HalfWidth = (Mag->BoundsMaxCm.Y - Mag->BoundsMinCm.Y) * 0.5;
				OutRounds = FVector(0.0, HalfWidth + 0.15, H * 0.12);
				OutSpare = FVector(0.0, HalfWidth + 0.15, -H * 0.26);
			}
		}
	}
}

AContactSoldier::AContactSoldier(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Medical = CreateDefaultSubobject<UContactMedicalComponent>(TEXT("Medical"));
	Weapon = CreateDefaultSubobject<UContactWeaponComponent>(TEXT("Weapon"));
	Radio = CreateDefaultSubobject<UContactRadioComponent>(TEXT("Radio"));
	Carry = CreateDefaultSubobject<UContactCarryComponent>(TEXT("Carry"));
	Treat = CreateDefaultSubobject<UContactTreatComponent>(TEXT("Treat"));
	Build = CreateDefaultSubobject<UContactBuildComponent>(TEXT("Build"));
	MuzzleLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("MuzzleLight"));
	MuzzleLight->SetupAttachment(GetRootComponent());
	MuzzleLight->SetMobility(EComponentMobility::Movable);
	MuzzleLight->SetCastShadows(false);
	MuzzleLight->SetIntensityUnits(ELightUnits::Candelas);
	MuzzleLight->SetIntensity(0.f);
	MuzzleLight->SetAttenuationRadius(800.f);
	MuzzleLight->SetLightColor(FLinearColor(1.f, 0.62f, 0.28f));
	MuzzleLight->SetVisibility(false);

	RifleMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RifleMesh"));
	RifleMesh->SetupAttachment(GetRootComponent());
	RifleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RifleMesh->SetCastShadow(true);
	RifleMesh->SetGenerateOverlapEvents(false);
	RifleMesh->SetCanEverAffectNavigation(false);
	// The rifle is positioned in world space every tick.
	RifleMesh->SetAbsolute(true, true, true);
	RifleAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("RifleAnchor"));
	RifleAnchor->SetupAttachment(GetRootComponent());
	RifleAnchor->SetAbsolute(true, true, true);
	PistolAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("PistolAnchor"));
	PistolAnchor->SetupAttachment(GetRootComponent());
	PistolAnchor->SetAbsolute(true, true, true);
	ShotgunAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("ShotgunAnchor"));
	ShotgunAnchor->SetupAttachment(GetRootComponent());
	ShotgunAnchor->SetAbsolute(true, true, true);
	RpgAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("RpgAnchor"));
	RpgAnchor->SetupAttachment(GetRootComponent());
	RpgAnchor->SetAbsolute(true, true, true);
	RpgMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RpgMesh"));
	RpgMesh->SetupAttachment(GetRootComponent());
	RpgMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RpgMesh->SetCastShadow(true);
	RpgMesh->SetGenerateOverlapEvents(false);
	RpgMesh->SetCanEverAffectNavigation(false);
	RpgMesh->SetAbsolute(true, true, true);
	RpgMesh->SetVisibility(false);
	LauncherMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("LauncherMesh"));
	LauncherMesh->SetupAttachment(GetRootComponent());
	LauncherMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LauncherMesh->SetCastShadow(true);
	LauncherMesh->SetGenerateOverlapEvents(false);
	LauncherMesh->SetCanEverAffectNavigation(false);
	LauncherMesh->SetAbsolute(true, true, true);
	LauncherMesh->SetVisibility(false);

	// The writing on the magazine: the number of rounds left in it, and under that the spare magazines. Only its owner sees it, and only while inspecting.
	auto MakeLabel = [this](const TCHAR* Name, float Size) -> UTextRenderComponent*
	{
		UTextRenderComponent* T = CreateDefaultSubobject<UTextRenderComponent>(Name);
		T->SetupAttachment(GetRootComponent());
		T->SetAbsolute(true, true, true);   // placed in world space every tick, like the rifle
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(Size);
		T->SetTextRenderColor(FColor(255, 240, 190));
		T->SetText(FText::GetEmpty());
		T->SetVisibility(false);
		T->SetOnlyOwnerSee(true);
		T->SetCastShadow(false);
		T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		T->SetGenerateOverlapEvents(false);
		T->SetCanEverAffectNavigation(false);
		return T;
	};
	MagRoundsLabel = MakeLabel(TEXT("MagRoundsLabel"), 3.2f);
	MagSpareLabel = MakeLabel(TEXT("MagSpareLabel"), 1.25f);
}

void AContactSoldier::BeginPlay()
{
	Super::BeginPlay();
	if (bApplyStandardLoadout)
	{
		ContactRoles::ApplyKit(this, GetRole());   // the rifleman kit until a role is chosen (replicated roles are re-applied by OnRep_Role)
	}
	DressBody();
	if (GetNetMode() != NM_DedicatedServer)
	{
		RifleModel = ContactAssets::Spawn(this, RifleAnchor, ContactWeapons::ModelSlug(EContactWeapon::Carbine), ContactAssets::ECollision::None, true);
		if (RifleModel.Meshes.Num() == 0)
		{
			ContactModels::BuildRifle().Build(RifleMesh, false);   // no imported asset available: the procedural stand-in
		}
		else if (USceneComponent* Bolt = RifleModel.Pivot(TEXT("bolt")))
		{
			BoltRestRelative = Bolt->GetRelativeLocation();
		}
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		OnFootstep.AddWeakLambda(this, [](AContactCharacter* C, EContactSurface Surface, float Loudness)
		{
			if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(C->GetWorld()))
			{
				Audio->PlayAt(ContactAudio::ESound::Footstep, C->GetActorLocation() - FVector(0, 0, C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), 0.55f * Loudness + 0.1f, Surface, true);
			}
		});
		if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld())) { Audio->EnsureAmbience(); }
	}
	if (UsesImportedRifle())
	{
		const FString CarbineSlug = ContactWeapons::ModelSlug(EContactWeapon::Carbine);
		bool bOk = false;
		const FVector Off = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("grip_offhand"), &bOk);
		bool bMuz = false;
		const FVector MuzOff = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("muzzle"), &bMuz);
		if (bMuz) { MuzzleLocal = MuzOff; }
		bool bSight = false;
		const FVector SightOff = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("sight"), &bSight);
		if (bSight) { OpticLocal = SanitizeOpticLocal(SightOff, MuzzleLocal, CarbineSlug); }
		else { OpticLocal = SanitizeOpticLocal(OpticLocal, MuzzleLocal, CarbineSlug); }
		StockBehindOpticCm = MeasureStockBehindOptic(CarbineSlug, OpticLocal);
		ActiveAds = AdsOffsetForOptic(OpticLocal, StockBehindOpticCm);
		bool bEj = false;
		const FVector EjOff = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("shell_eject"), &bEj);
		if (bEj) { EjectLocal = EjOff; }
		ApplyGripMarkers(RifleAnchor, RifleModel, CarbineSlug, HeldRightGripLocal, HeldLeftGripLocal, FVector(-4.5, 0, -7.5), bOk ? Off : FVector(22.0, 0, -0.5));
		HeldLeftGripLocal = bOk ? FVector(Off.X, 0.f, Off.Z - 3.f) : FVector(22.0, 0, -0.5);
	}
	else
	{
		HeldRightGripLocal = ContactModels::RifleRightGrip();
		HeldLeftGripLocal = ContactModels::RifleLeftGrip();
		MuzzleLocal = ContactModels::RifleMuzzle();
		bProceduralRifle = GetNetMode() != NM_DedicatedServer;
		OpticLocal = SanitizeOpticLocal(OpticLocal, MuzzleLocal, FString());
		StockBehindOpticCm = 28.f;
		ActiveAds = AdsOffsetForOptic(OpticLocal, StockBehindOpticCm);
	}

	// The magazine is its own part of the imported rifle: seated from the live pivot chain, then slid/drawn by clips.
	if (UsesImportedRifle())
	{
		SeatMagazine(RifleAnchor, RifleModel, ContactWeapons::ModelSlug(EContactWeapon::Carbine), TEXT("magazine"), TEXT("magazine_geo0"),
			MagCentreLocal, MagPivotRel, MagGeoRestRel, MagGeoPivot, MagRoundsRel, MagSpareRel);
	}

	BuildVisuals();

	// Development: hold a clip at one moment for a screenshot (-ContactAnimFreeze=inspect:0.5 | reload:0.6 | sprint).
	FString Freeze;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactAnimFreeze="), Freeze))
	{
		FString What, Phase;
		if (!Freeze.Split(TEXT(":"), &What, &Phase)) { What = Freeze; }
		FreezePhase = Phase.IsEmpty() ? 0.5f : FCString::Atof(*Phase);
		if (What == TEXT("inspect")) { FreezeClip = ContactWeaponAnim::EClip::Inspect; }
		else if (What == TEXT("reload")) { FreezeClip = ContactWeaponAnim::EClip::Reload; }
		else if (What == TEXT("sprint")) { bFreezeSprint = true; }
	}
}

// -------------------------------------------------------------------------------------------------------------------- the weapons in hand
int32 AContactSoldier::VisualIndexFor(EContactWeapon Kind)
{
	if (ContactWeapons::IsSidearm(Kind)) { return 1; }
	if (Kind == EContactWeapon::Shotgun || Kind == EContactWeapon::GrenadeLauncher) { return 2; }
	if (Kind == EContactWeapon::Rpg) { return 3; }
	return 0;
}

FVector AContactSoldier::SanitizeOpticLocal(FVector Optic, const FVector& Muzzle, const FString& Slug)
{
	const bool bRfa = Slug.StartsWith(TEXT("rfa-"));
	bool bHasOpticSocket = false;
	if (!Slug.IsEmpty())
	{
		bHasOpticSocket = ContactAssets::GetDef(Slug).Find(TEXT("Socket_Optic")) != nullptr;
	}

	// Legacy non-RFA packs occasionally placed "optic" connectors far back on the stock.
	// Do NOT override RFA sockets (e.g. M82/AWM optics sit naturally at X < -25 cm) and do NOT force Y to 0.
	if (!bRfa && Optic.X < -25.f && Optic.Z < 26.f)
	{
		Optic.X = FMath::Clamp(Muzzle.X * 0.12f, 2.f, 18.f);
	}

	// Prefer the glass centre of a compact elevated mesh (red-dot / scope tube) near the pack marker.
	// LensRear / *Glass / *Lens nodes win over the housing: ADS must look through the glass, not into the tube wall.
	if (!Slug.IsEmpty())
	{
		const FContactModelDef& Def = ContactAssets::GetDef(Slug);
		float BestScore = -1.f;
		FVector Best = Optic;
		for (const FContactModelNode& N : Def.Nodes)
		{
			if (N.Mesh.IsNone()) { continue; }
			const FString NameL = N.Name.ToString().ToLower();
			const bool bLens = NameL.Contains(TEXT("lens")) || NameL.Contains(TEXT("glass"));
			const FVector Mn = N.BoundsMinCm, Mx = N.BoundsMaxCm;
			const float MidX = 0.5f * (Mn.X + Mx.X);
			const float MidY = 0.5f * (Mn.Y + Mx.Y);
			const float MidZ = 0.5f * (Mn.Z + Mx.Z);
			const float H = Mx.Z - Mn.Z;
			const float L = Mx.X - Mn.X;
			const float W = Mx.Y - Mn.Y;
			// Allow low-mounted RFA lenses (e.g. VSS Z=6.36 cm, M24 Z=7.90 cm) while rejecting non-lens noise below 8 cm.
			if (MidZ < (bLens ? 1.f : 8.f) || H > 16.f) { continue; }
			if (!bLens && (L > 28.f || MidZ < 14.f)) { continue; }
			if (FMath::Abs(MidX - Optic.X) > (bLens ? 45.f : 22.f)) { continue; }

			// Long Arsenal "Glass" rods are solid scope fills: eye sits at the rear face, not the volume centre.
			FVector Point(MidX, MidY, MidZ);
			float LensBonus = bLens ? 80.f : 0.f;
			if (bLens && L > 8.f)
			{
				Point.X = Mn.X + 0.5f;
				LensBonus = 95.f;
			}
			else if (bLens && L > 4.f && W < 2.f)
			{
				continue;   // long thin strip is not a look-through disc
			}
			// Prefer the rear lens (closer to the stock / smaller X than the muzzle) so the eye sits behind the glass.
			const float RearBias = bLens ? (Muzzle.X - Point.X) * 0.05f : 0.f;
			const float Score = LensBonus + MidZ * 2.f - FMath::Abs(Point.X - Optic.X) * 0.15f - H + RearBias;
			if (Score > BestScore)
			{
				BestScore = Score;
				Best = Point;
			}
		}
		if (BestScore >= 0.f) { return Best; }
	}
	// RFA iron-sight sockets already sit directly on the authored sight line (aligned with the front sight post).
	// Only add the +3.5 cm rail-to-reticle offset for non-RFA packs or RFA optics that lack a lens mesh (e.g. SG550).
	if (!bRfa || bHasOpticSocket)
	{
		Optic.Z += 3.5f;
	}
	return Optic;
}

float AContactSoldier::AdsFovScaleForSlug(const FString& Slug)
{
	if (Slug.IsEmpty()) { return 0.90f; }
	const FContactModelDef& Def = ContactAssets::GetDef(Slug);
	if (!Def.IsValid()) { return 0.90f; }

	bool bLongGlass = false;
	bool bLpvo = false;
	bool bReflex = false;
	for (const FContactModelNode& N : Def.Nodes)
	{
		if (N.Mesh.IsNone()) { continue; }
		const FString NameL = N.Name.ToString().ToLower();
		const float L = N.BoundsMaxCm.X - N.BoundsMinCm.X;
		if (NameL.Contains(TEXT("opt_lpvo")) || NameL.Contains(TEXT("scopetube")) || NameL.Contains(TEXT("belllens")))
		{
			bLpvo = true;
		}
		if (NameL.Contains(TEXT("opt_tube")) || NameL.Contains(TEXT("opt_holo")) || NameL.Contains(TEXT("holo"))
			|| NameL.Contains(TEXT("lensfront")) || NameL.Contains(TEXT("lensrear")))
		{
			bReflex = true;
		}
		if ((NameL.Contains(TEXT("glass")) || NameL.Contains(TEXT("lens"))) && L > 12.f)
		{
			bLongGlass = true;
		}
	}
	if (bLongGlass) { return 0.28f; }   // magnified sniper / DMR glass
	if (bLpvo) { return 0.48f; }        // 1–6× style tube
	if (bReflex) { return 0.82f; }      // red-dot / holo: mild zoom, clear sight picture
	return 0.90f;                      // iron sights / bare pistols
}

float AContactSoldier::MeasureStockBehindOptic(const FString& Slug, const FVector& Optic)
{
	const FContactModelDef& Def = ContactAssets::GetDef(Slug);
	if (!Def.IsValid()) { return 36.f; }
	const FBox B = Def.Bounds();
	if (!B.IsValid) { return 36.f; }
	return FMath::Clamp(static_cast<float>(Optic.X - B.Min.X), 8.f, 95.f);
}

float AContactSoldier::AdsEyeReliefCm(float StockBehindCm)
{
	// A long gun held a full stock-length in front of the chest lens locks both elbows straight.
	// Seat the stock nearer the shoulder, and keep the optic far enough ahead of the lens that the
	// firing grip and the sight picture stay in front of the near clip.
	if (StockBehindCm > 20.f)
	{
		return FMath::Clamp(StockBehindCm - 1.f, 26.f, 34.f);
	}
	// Short guns still sit forward so the grip clears the lens.
	return FMath::Clamp(StockBehindCm + 10.f, 24.f, 48.f);
}

FVector AContactSoldier::AdsOffsetForOptic(const FVector& Optic, float StockBehindCm)
{
	const float EyeX = AdsEyeReliefCm(StockBehindCm);
	return FVector(EyeX - Optic.X, -Optic.Y, -Optic.Z);
}

AContactSoldier::FWeaponVisual AContactSoldier::SnapshotActive() const
{
	FWeaponVisual V;
	V.Optic = OpticLocal; V.Muzzle = MuzzleLocal; V.Eject = EjectLocal; V.MagCentre = MagCentreLocal; V.MagRounds = MagRoundsRel; V.MagSpare = MagSpareRel;
	V.MagPivotRel = MagPivotRel; V.MagGeoRestRel = MagGeoRestRel; V.MagGeo = MagGeoPivot; V.ActionRest = BoltRestRelative;
	V.AdsFovScale = Visuals[ShownVisual].AdsFovScale;
	V.RightGrip = HeldRightGripLocal; V.LeftGrip = HeldLeftGripLocal; V.Hip = ActiveHip; V.Ads = ActiveAds;
	V.StockBehindOpticCm = StockBehindOpticCm;
	return V;
}

void AContactSoldier::LoadActive(const FWeaponVisual& V)
{
	OpticLocal = V.Optic; MuzzleLocal = V.Muzzle; EjectLocal = V.Eject; MagCentreLocal = V.MagCentre; MagRoundsRel = V.MagRounds; MagSpareRel = V.MagSpare;
	MagPivotRel = V.MagPivotRel; MagGeoRestRel = V.MagGeoRestRel; MagGeoPivot = V.MagGeo; BoltRestRelative = V.ActionRest;
	HeldRightGripLocal = V.RightGrip; HeldLeftGripLocal = V.LeftGrip; ActiveHip = V.Hip; ActiveAds = V.Ads;
	StockBehindOpticCm = V.StockBehindOpticCm > 1.f ? V.StockBehindOpticCm : 36.f;
}

void AContactSoldier::BuildSidearmOrShotgunVisual(int32 Index, const TCHAR* Slug, USceneComponent* Anchor)
{
	FWeaponVisual& V = Visuals[Index];
	V.Anchor = Anchor;
	const bool bPistol = Index == 1;
	const bool bLauncher = Index == 2 && FCString::Strcmp(Slug, ContactWeapons::ModelSlug(EContactWeapon::GrenadeLauncher)) == 0;
	// What is known about each gun without its model (a dedicated server draws nothing but still places the muzzle): measured from the models' own markers.
	if (bPistol)
	{
		V.Optic = FVector(-2.9, 0, 5.7); V.Muzzle = FVector(15.2, 0, 3.6); V.RightGrip = FVector(-1.0, 0, -4.0); V.LeftGrip = FVector(1.5, -3.2, -4.6);
		V.Hip = FVector(44, 10, -16); V.MagCentre = FVector(-2.2, 0, -4.9); V.LabelScale = 0.6f;   // held out so the grip and hands clear the chest lens
	}
	else
	{
		V.Optic = FVector(7.0, 0, 7.7); V.Muzzle = FVector(69.0, 0, 4.7); V.RightGrip = FVector(-0.5, 0, -5.5); V.LeftGrip = FVector(44.5, 0, -1.25);
		V.Hip = FVector(38, 10, -22); V.MagCentre = FVector(17.2, 0.7, 5.0); V.LabelScale = 0.4f; V.bMagHiddenAtRest = true;
	}
	if (bLauncher)
	{
		V.Optic = ContactModels::LauncherSight(); V.Muzzle = ContactModels::LauncherMuzzle(); V.RightGrip = ContactModels::LauncherRightGrip(); V.LeftGrip = ContactModels::LauncherLeftGrip();
		V.MagPivotRel = V.MagGeoRestRel = FVector::ZeroVector;
		V.MagRounds = FVector(0, 1.7, 1.0); V.MagSpare = FVector(0, 1.7, -2.0);
		if (GetNetMode() != NM_DedicatedServer && LauncherMesh && LauncherMesh->GetNumSections() == 0) { ContactModels::BuildGrenadeLauncher().Build(LauncherMesh, false); }
		V.StockBehindOpticCm = 30.f;
		V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
		V.AdsFovScale = 0.90f;
		V.bValid = true;
		return;
	}
	if (GetNetMode() != NM_DedicatedServer) { V.Model = ContactAssets::Spawn(this, Anchor, Slug, ContactAssets::ECollision::None, true); }
	if (V.Model.Meshes.Num() > 0)
	{
		bool bOk = false;
		const FVector Muz = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("muzzle"), &bOk);
		if (bOk) { V.Muzzle = Muz; }
		const FVector Sight = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("sight"), &bOk);
		if (bOk) { V.Optic = SanitizeOpticLocal(Sight, V.Muzzle, Slug); }
		const FVector Ej = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("shell_eject"), &bOk);
		if (bOk) { V.Eject = Ej; }
		V.ActionPivot = V.Model.Pivot(bPistol ? TEXT("slide") : TEXT("pump"));
		if (V.ActionPivot) { V.ActionRest = V.ActionPivot->GetRelativeLocation(); }
		ApplyGripMarkers(Anchor, V.Model, Slug, V.RightGrip, V.LeftGrip, V.RightGrip, V.LeftGrip);
		if (bPistol) { V.LeftGrip = FVector(V.RightGrip.X + 1.0f, V.RightGrip.Y - 3.2f, V.RightGrip.Z - 1.5f); }
		else
		{
			bool bOff = false;
			const FVector Off = MarkerLocalOrWorld(Anchor, V.Model, Slug, TEXT("grip_offhand"), &bOff);
			if (bOff) { V.LeftGrip = FVector(Off.X, 0.f, Off.Z - 3.f); }
		}
		SeatMagazine(Anchor, V.Model, Slug, bPistol ? TEXT("magazine") : TEXT("shell"), bPistol ? TEXT("magazine_geo0") : TEXT("shell_geo0"),
			V.MagCentre, V.MagPivotRel, V.MagGeoRestRel, V.MagGeo, V.MagRounds, V.MagSpare);
	}
	else
	{
		V.MagRounds = FVector(0, 1.7, 1.0); V.MagSpare = FVector(0, 1.7, -2.0);
	}
	V.Optic = SanitizeOpticLocal(V.Optic, V.Muzzle, Slug);
	V.StockBehindOpticCm = (V.Model.Meshes.Num() > 0) ? MeasureStockBehindOptic(Slug, V.Optic) : (bPistol ? 12.f : 36.f);
	V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
	V.AdsFovScale = AdsFovScaleForSlug(Slug);
	V.bValid = true;
}

void AContactSoldier::BuildVisuals()
{
	Visuals[0] = SnapshotActive();
	Visuals[0].Model = RifleModel;
	Visuals[0].Anchor = RifleAnchor;
	Visuals[0].ActionPivot = RifleModel.Pivot(TEXT("bolt"));
	Visuals[0].StockBehindOpticCm = StockBehindOpticCm;
	Visuals[0].Ads = AdsOffsetForOptic(Visuals[0].Optic, Visuals[0].StockBehindOpticCm);
	Visuals[0].AdsFovScale = AdsFovScaleForSlug(ContactWeapons::ModelSlug(EContactWeapon::Carbine));
	if (RifleModel.Meshes.Num() > 0)
	{
		const FString CarbineSlug = ContactWeapons::ModelSlug(EContactWeapon::Carbine);
		ApplyGripMarkers(RifleAnchor, RifleModel, CarbineSlug, Visuals[0].RightGrip, Visuals[0].LeftGrip, Visuals[0].RightGrip, Visuals[0].LeftGrip);
		bool bOff = false;
		const FVector Off = MarkerLocalOrWorld(RifleAnchor, RifleModel, CarbineSlug, TEXT("grip_offhand"), &bOff);
		Visuals[0].LeftGrip = bOff ? FVector(Off.X, 0.f, Off.Z - 3.f) : FVector(22.0, 0, -0.5);
		HeldRightGripLocal = Visuals[0].RightGrip;
		HeldLeftGripLocal = Visuals[0].LeftGrip;
	}
	Visuals[0].bValid = true;
	LoadedSlug[0] = ContactWeapons::ModelSlug(EContactWeapon::Carbine);
	BuildSidearmOrShotgunVisual(1, ContactWeapons::ModelSlug(EContactWeapon::Pistol), PistolAnchor);
	LoadedSlug[1] = ContactWeapons::ModelSlug(EContactWeapon::Pistol);
	BuildSidearmOrShotgunVisual(2, ContactWeapons::ModelSlug(EContactWeapon::Shotgun), ShotgunAnchor);
	LoadedSlug[2] = ContactWeapons::ModelSlug(EContactWeapon::Shotgun);
	BuildRpgVisual();
	LoadedSlug[3] = ContactWeapons::ModelSlug(EContactWeapon::Rpg);
	ShowWeapon(Weapon ? Weapon->GetActiveKind() : EContactWeapon::Carbine);
	ShownAt = -100.0;   // the weapon you spawn with is already up
}

void AContactSoldier::BuildRpgVisual()
{
	FWeaponVisual& V = Visuals[3];
	V.Anchor = RpgAnchor;
	V.RightGrip = ContactModels::RpgRightGrip();
	V.LeftGrip = ContactModels::RpgLeftGrip();
	V.Muzzle = ContactModels::RpgMuzzle();
	V.Optic = ContactModels::RpgOptic();
	V.Eject = FVector(12.f, 3.f, 2.f);
	V.Hip = FVector(36.f, 12.f, -22.f);
	V.StockBehindOpticCm = 40.f;
	V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
	V.AdsFovScale = 0.90f;
	V.LabelScale = 0.35f;
	V.bMagHiddenAtRest = true;
	if (GetNetMode() != NM_DedicatedServer)
	{
		const TCHAR* Slug = ContactWeapons::ModelSlug(EContactWeapon::Rpg);
		if (Slug && *Slug) { V.Model = ContactAssets::Spawn(this, RpgAnchor, Slug, ContactAssets::ECollision::None, true); }
		if (V.Model.Meshes.Num() == 0 && RpgMesh)
		{
			ContactModels::BuildRpg().Build(RpgMesh, false);   // procedural RPG-7 (no imported launcher yet)
		}
		else if (V.Model.Meshes.Num() > 0)
		{
			bool bOk = false;
			const FVector Muz = MarkerLocalOrWorld(RpgAnchor, V.Model, Slug, TEXT("muzzle"), &bOk);
			if (bOk) { V.Muzzle = Muz; }
			const FVector Sight = MarkerLocalOrWorld(RpgAnchor, V.Model, Slug, TEXT("sight"), &bOk);
			if (bOk) { V.Optic = SanitizeOpticLocal(Sight, V.Muzzle, Slug); }
			else { V.Optic = SanitizeOpticLocal(V.Optic, V.Muzzle, Slug); }
			ApplyGripMarkers(RpgAnchor, V.Model, Slug, V.RightGrip, V.LeftGrip, V.RightGrip, V.LeftGrip);
			V.StockBehindOpticCm = MeasureStockBehindOptic(Slug, V.Optic);
			V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
			V.AdsFovScale = AdsFovScaleForSlug(Slug);
		}
	}
	V.bValid = true;
}

void AContactSoldier::EnsureVisualFor(EContactWeapon Kind)
{
	const int32 Index = VisualIndexFor(Kind);
	const TCHAR* Slug = ContactWeapons::ModelSlug(Kind);
	if (!Slug || !*Slug) { return; }
	if (LoadedSlug[Index] == Slug) { return; }
	LoadedSlug[Index] = Slug;
	// A different model has different grip surfaces; measure it again.
	Visuals[Index].bHoldTried = false;
	Visuals[Index].bShapeTried = false;
	Visuals[Index].bHoldMeasured = false;
	Visuals[Index].bStockGrip = false;
	Visuals[Index].bVerticalForegrip = false;

	auto TearDownAnchor = [](USceneComponent* Anchor)
	{
		if (!Anchor) { return; }
		TArray<USceneComponent*> Kids;
		Anchor->GetChildrenComponents(true, Kids);
		for (USceneComponent* C : Kids)
		{
			if (IsValid(C)) { C->DestroyComponent(); }
		}
	};

	if (Index == 0)
	{
		// Drop live pointers before DestroyComponent — Tick still reads MagGeoPivot / ActionPivot.
		MagGeoPivot = nullptr;
		FWeaponVisual& V = Visuals[0];
		V.MagGeo = nullptr;
		V.ActionPivot = nullptr;
		V.Model = FContactModelInstance();
		RifleModel = FContactModelInstance();
		TearDownAnchor(RifleAnchor);
		RifleModel = ContactAssets::Spawn(this, RifleAnchor, Slug, ContactAssets::ECollision::None, true);
		V.Model = RifleModel;
		V.Anchor = RifleAnchor;
		V.ActionPivot = RifleModel.Pivot(TEXT("bolt"));
		if (V.ActionPivot) { V.ActionRest = V.ActionPivot->GetRelativeLocation(); }
		SeatMagazine(RifleAnchor, RifleModel, Slug, TEXT("magazine"), TEXT("magazine_geo0"),
			V.MagCentre, V.MagPivotRel, V.MagGeoRestRel, V.MagGeo, V.MagRounds, V.MagSpare);
		MagGeoPivot = V.MagGeo;
		if (RifleModel.Meshes.Num() > 0)
		{
			bool bOk = false;
			const FVector Muz = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("muzzle"), &bOk);
			if (bOk) { V.Muzzle = Muz; }
			const FVector Sight = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("sight"), &bOk);
			if (bOk) { V.Optic = SanitizeOpticLocal(Sight, V.Muzzle, Slug); }
			else { V.Optic = SanitizeOpticLocal(V.Optic, V.Muzzle, Slug); }
			const FVector Ej = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("shell_eject"), &bOk);
			if (bOk) { V.Eject = Ej; }
			ApplyGripMarkers(RifleAnchor, RifleModel, Slug, V.RightGrip, V.LeftGrip, FVector(-4.5f, 0.f, -7.5f), FVector(22.f, 0.f, -0.5f));
			const FVector Off = MarkerLocalOrWorld(RifleAnchor, RifleModel, Slug, TEXT("grip_offhand"), &bOk);
			V.LeftGrip = bOk ? FVector(Off.X, 0.f, Off.Z - 3.f) : FVector(22.f, 0.f, -0.5f);
			V.Hip = ContactWeaponAnim::HipOffset();
			V.StockBehindOpticCm = MeasureStockBehindOptic(Slug, V.Optic);
			V.Ads = AdsOffsetForOptic(V.Optic, V.StockBehindOpticCm);
			V.AdsFovScale = AdsFovScaleForSlug(Slug);
			V.LabelScale = 1.f;
		}
		V.bValid = true;
	}
	else if (Index == 1 || Index == 2)
	{
		USceneComponent* Anchor = Index == 1 ? PistolAnchor : ShotgunAnchor;
		Visuals[Index].MagGeo = nullptr;
		Visuals[Index].ActionPivot = nullptr;
		Visuals[Index].Model = FContactModelInstance();
		TearDownAnchor(Anchor);
		BuildSidearmOrShotgunVisual(Index, Slug, Anchor);
	}
}

void AContactSoldier::ShowWeapon(EContactWeapon Kind)
{
	EnsureVisualFor(Kind);
	ShownKind = Kind;
	ShownVisual = VisualIndexFor(Kind);
	AdsCullState = -1;
	{
		// The models do not share an origin, so each gun is carried by its firing grip: the same place in front of the body for every one of its kind.
		FWeaponVisual& V = Visuals[ShownVisual];
		FVector Main;
		if (MarkerLocal(LoadedSlug[ShownVisual], TEXT("grip_main"), Main))
		{
			static const FVector GripAt[VisualCount] = { ContactWeaponAnim::HipOffset() + FVector(-13.7, 0.0, -4.8), FVector(31.0, 4.0, -20.0), ContactWeaponAnim::HipOffset() + FVector(-13.7, 0.0, -4.8), FVector(40.0, 7.0, -26.0) };
			V.Hip = GripAt[ShownVisual] - Main;
		}
	}
	LoadActive(Visuals[ShownVisual]);
	if (UWorld* World = GetWorld()) { ShownAt = World->GetTimeSeconds(); }
	for (int32 i = 0; i < VisualCount; ++i) { if (Visuals[i].Anchor) { Visuals[i].Anchor->SetVisibility(i == ShownVisual, true); } }
	if (RpgMesh) { RpgMesh->SetVisibility(ShownVisual == 3 && Visuals[3].Model.Meshes.Num() == 0); }
	if (LauncherMesh) { LauncherMesh->SetVisibility(ShownKind == EContactWeapon::GrenadeLauncher); }
	BipodAlpha = 0.f; BipodLegs = nullptr; BipodSlug.Reset();   // a gun is taken out with its legs folded
	if (HasAuthority()) { bBipodDown = false; }
	bRifleShown = true; bMagShown = true;
	if (MagRoundsLabel) { MagRoundsLabel->SetWorldSize(3.2f * Visuals[ShownVisual].LabelScale); }
	if (MagSpareLabel) { MagSpareLabel->SetWorldSize(1.25f * Visuals[ShownVisual].LabelScale); }
	CancelInspect();
}

float AContactSoldier::ActionBackCm(const FHandsFrame& Frame) const
{
	const bool bReloading = ReloadPlayer.IsPlaying();
	const bool bEmpty = Weapon && Weapon->GetRoundsInMagazine() <= 0 && !bReloading;
	switch (ShownKind)
	{
	case EContactWeapon::Pistol:
	case EContactWeapon::CompactPistol:
	case EContactWeapon::ServicePistolAlt:
	case EContactWeapon::LongSlidePistol:
	case EContactWeapon::SubcompactPistol:
	case EContactWeapon::MachinePistol:
	case EContactWeapon::TargetPistol:
	case EContactWeapon::ServiceRevolver:
	case EContactWeapon::MagnumRevolver:
	case EContactWeapon::SnubRevolver:
	case EContactWeapon::SingleActionRevolver:
	case EContactWeapon::BreakTopRevolver:
	case EContactWeapon::FlarePistol:
		return bEmpty ? 3.2f : FMath::Max(Kick * 3.2f, Frame.BoltBack * 3.2f);   // the slide cycles with the shot and locks back on an empty magazine
	case EContactWeapon::Shotgun:
	{
		// A pump gun is worked by hand after the shot: back, then forward again, about half a second.
		const float t = ActionBackSeconds;
		if (t >= 0.18f && t <= 0.78f) { return 9.f * FMath::Sin(PI * (t - 0.18f) / 0.6f); }
		return 0.f;
	}
	default:
		return bEmpty ? 4.5f : FMath::Max(Kick * 3.5f, Frame.BoltBack * 4.5f);
	}
}

float AContactSoldier::RiflePitchFromRaw(float RawPitchDeg)
{
	return FMath::Clamp(FRotator::NormalizeAxis(RawPitchDeg), -55.f, 65.f);
}

FTransform AContactSoldier::ComputeRifleTransform() const { return ComputeHands().Rifle; }

float AContactSoldier::SupportWristAheadCm() const
{
	const FWeaponVisual& V = Visuals[ShownVisual];
	// Where the hand really holds, which may be some way from its marker: in front of a magazine, or back along a long fore-end.
	if (V.Hold.bValid) { return static_cast<float>(V.Seat[1].LeftWrist.X - V.RightGrip.X); }
	return static_cast<float>(V.LeftGrip.X - V.RightGrip.X) - 10.9f;
}

void AContactSoldier::BuildScopeCuts(const FWeaponVisual& V, const FString& Slug)
{
	for (const FScopeCut& Cut : ScopeCuts) { if (Cut.Open.IsValid()) { Cut.Open->DestroyComponent(); } }
	ScopeCuts.Reset();
	if (ScopeEyepiece.IsValid()) { ScopeEyepiece->DestroyComponent(); }
	ScopeEyepiece.Reset();
	if (!V.Anchor) { return; }

	const FContactModelNode* Glass = nullptr;
	const FContactModelDef& Def = ContactAssets::GetDef(Slug);
	for (const FContactModelNode& N : Def.Nodes) { if (!N.Mesh.IsNone() && N.Name.ToString().EndsWith(TEXT("_Glass"))) { Glass = &N; break; } }
	if (!Glass) { return; }
	const FVector Mn = Glass->BoundsMinCm, Mx = Glass->BoundsMaxCm;
	const FVector2D Axis(0.5 * (Mn.Y + Mx.Y), 0.5 * (Mn.Z + Mx.Z));
	const FTransform AnchorInv = V.Anchor->GetComponentTransform().Inverse();

	struct FTri { FVector P[3]; };
	auto ForEachTri = [&](const UStaticMeshComponent* SMC, TFunctionRef<void(const FStaticMeshSection&, const FTri&, uint32, uint32, uint32)> Do)
	{
		const FStaticMeshRenderData* RD = SMC && SMC->GetStaticMesh() ? SMC->GetStaticMesh()->GetRenderData() : nullptr;
		if (!RD || RD->LODResources.Num() == 0) { return; }
		const FStaticMeshLODResources& Lod = RD->LODResources[0];
		const FPositionVertexBuffer& Pos = Lod.VertexBuffers.PositionVertexBuffer;
		if (Pos.GetNumVertices() == 0 || !Pos.GetVertexData()) { return; }
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		const FTransform ToAnchor = SMC->GetComponentTransform() * AnchorInv;
		for (const FStaticMeshSection& Section : Lod.Sections)
		{
			for (uint32 T = 0; T < Section.NumTriangles; ++T)
			{
				const uint32 I[3] = { Indices[Section.FirstIndex + T * 3], Indices[Section.FirstIndex + T * 3 + 1], Indices[Section.FirstIndex + T * 3 + 2] };
				FTri Tri;
				for (int32 K = 0; K < 3; ++K) { Tri.P[K] = ToAnchor.TransformPosition(FVector(Pos.VertexPosition(I[K]))); }
				Do(Section, Tri, I[0], I[1], I[2]);
			}
		}
	};
	auto Flat = [&](const FVector& P) { return FVector2D(P.Y, P.Z) - Axis; };
	/** How near a triangle comes to the sight line, seen along it. */
	auto Nearest = [&](const FTri& T)
	{
		const FVector2D A = Flat(T.P[0]), B = Flat(T.P[1]), C = Flat(T.P[2]);
		const double S0 = FVector2D::CrossProduct(A, B), S1 = FVector2D::CrossProduct(B, C), S2 = FVector2D::CrossProduct(C, A);
		if ((S0 > 0.0 && S1 > 0.0 && S2 > 0.0) || (S0 < 0.0 && S1 < 0.0 && S2 < 0.0)) { return 0.0; }
		auto Edge = [](const FVector2D& P, const FVector2D& Q)
		{
			const FVector2D D = Q - P;
			const double L = D.SizeSquared();
			return (P + D * (L > 1.e-9 ? FMath::Clamp(-FVector2D::DotProduct(P, D) / L, 0.0, 1.0) : 0.0)).Size();
		};
		return FMath::Min3(Edge(A, B), Edge(B, C), Edge(C, A));
	};

	// The rear lens sets how wide the view is, and the first thing across the sight line where the eyepiece is.
	double RearRadius = 0.0, RearX = Mn.X;
	for (const UStaticMeshComponent* SMC : V.Model.Meshes)
	{
		if (!SMC) { continue; }
		bool bGlass = false;
		for (const TPair<FName, USceneComponent*>& Pivot : V.Model.Pivots) { bGlass |= Pivot.Key == Glass->Name && Pivot.Value && (SMC == Pivot.Value || SMC->IsAttachedTo(Pivot.Value)); }
		ForEachTri(SMC, [&](const FStaticMeshSection&, const FTri& T, uint32, uint32, uint32)
		{
			const double X = (T.P[0].X + T.P[1].X + T.P[2].X) / 3.0;
			if (bGlass) { for (const FVector& P : T.P) { if (P.X < Mn.X + 1.0) { RearRadius = FMath::Max(RearRadius, Flat(P).Size()); } } }
			else if (X > Mn.X - 20.0 && X < Mx.X && Nearest(T) <= 0.05) { RearX = FMath::Min(RearX, X); }
		});
	}
	if (RearRadius < 0.4) { return; }
	const double Bore = 0.86 * RearRadius;
	// What the eye sees through the eyepiece is a widening cone, and everything of the gun inside it goes. The cut is made a little wider than the view, so its rough edge stays behind the rim.
	float Closer = 0.f;
	const double EyeX = OpticLocal.X - FMath::Max(AdsSightAheadCm(Closer), 20.f);
	const double EyeBack = FMath::Max(4.0, RearX - EyeX);
	constexpr double Hidden = 0.3;
	auto ConeAt = [&](double X) { return (Bore + Hidden) * (X - RearX + EyeBack) / EyeBack; };
	auto Inside = [&](const FVector& P) { return Flat(P).Size() < ConeAt(P.X); };

	struct FCorner { FVector Anchor, Local, Normal, Tangent; FVector2D UV; bool bFlip; };
	auto Mid = [](const FCorner& A, const FCorner& B)
	{
		return FCorner{ (A.Anchor + B.Anchor) * 0.5, (A.Local + B.Local) * 0.5, (A.Normal + B.Normal).GetSafeNormal(), (A.Tangent + B.Tangent).GetSafeNormal(), (A.UV + B.UV) * 0.5, A.bFlip };
	};

	for (UStaticMeshComponent* SMC : V.Model.Meshes)
	{
		if (!SMC || !SMC->GetStaticMesh()) { continue; }
		auto Clear = [&](const FTri& T) { return Nearest(T) >= ConeAt(FMath::Max3(T.P[0].X, T.P[1].X, T.P[2].X)); };
		int32 Cut = 0;
		ForEachTri(SMC, [&](const FStaticMeshSection&, const FTri& T, uint32, uint32, uint32) { Cut += Clear(T) ? 0 : 1; });
		if (Cut == 0) { continue; }

		UProceduralMeshComponent* Open = NewObject<UProceduralMeshComponent>(this);
		Open->SetupAttachment(SMC);
		Open->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Open->SetHiddenInGame(true);
		Open->RegisterComponent();
		const FStaticMeshLODResources& Lod = SMC->GetStaticMesh()->GetRenderData()->LODResources[0];
		const FStaticMeshVertexBuffer& Skin = Lod.VertexBuffers.StaticMeshVertexBuffer;
		int32 Index = 0;
		for (const FStaticMeshSection& Section : Lod.Sections)
		{
			TArray<FVector> Verts, Normals; TArray<int32> Tris; TArray<FVector2D> UVs; TArray<FProcMeshTangent> Tangents;
			TArray<TPair<TStaticArray<FCorner, 3>, int32>> Stack;
			ForEachTri(SMC, [&](const FStaticMeshSection& Of, const FTri& T, uint32 I0, uint32 I1, uint32 I2)
			{
				if (&Of != &Section) { return; }
				const uint32 I[3] = { I0, I1, I2 };
				TStaticArray<FCorner, 3> C;
				for (int32 K = 0; K < 3; ++K)
				{
					const FVector4f N = Skin.VertexTangentZ(I[K]), Tx = Skin.VertexTangentX(I[K]);
					C[K] = FCorner{ T.P[K], FVector(Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(I[K])), FVector(N.X, N.Y, N.Z), FVector(Tx.X, Tx.Y, Tx.Z), FVector2D(Skin.GetVertexUV(I[K], 0)), N.W < 0.f };
				}
				Stack.Reset();
				Stack.Emplace(C, 0);
				while (Stack.Num() > 0)
				{
					const TPair<TStaticArray<FCorner, 3>, int32> Top = Stack.Pop(EAllowShrinking::No);
					const TStaticArray<FCorner, 3>& Q = Top.Key;
					if (!Clear(FTri{ { Q[0].Anchor, Q[1].Anchor, Q[2].Anchor } }))
					{
						if (Inside(Q[0].Anchor) && Inside(Q[1].Anchor) && Inside(Q[2].Anchor)) { continue; }   // the cone is convex: all of it is in the way
						int32 Long = 0; double Longest = 0.0;
						for (int32 K = 0; K < 3; ++K) { const double L = FVector::Dist(Q[K].Anchor, Q[(K + 1) % 3].Anchor); if (L > Longest) { Longest = L; Long = K; } }
						const FVector Centre = (Q[0].Anchor + Q[1].Anchor + Q[2].Anchor) / 3.0;
						if (Top.Value < 20 && Longest > 0.15 * FMath::Max(1.0, (Centre.X - RearX + EyeBack) / EyeBack))
						{
							const FCorner& A = Q[Long]; const FCorner& B = Q[(Long + 1) % 3]; const FCorner& D = Q[(Long + 2) % 3];
							const FCorner M = Mid(A, B);
							TStaticArray<FCorner, 3> One, Two;
							One[0] = A; One[1] = M; One[2] = D;
							Two[0] = M; Two[1] = B; Two[2] = D;
							Stack.Emplace(One, Top.Value + 1);
							Stack.Emplace(Two, Top.Value + 1);
							continue;
						}
						if (Inside(Centre)) { continue; }
					}
					for (int32 K = 0; K < 3; ++K)
					{
						Tris.Add(Verts.Add(Q[K].Local));
						Normals.Add(Q[K].Normal); UVs.Add(Q[K].UV); Tangents.Add(FProcMeshTangent(Q[K].Tangent, Q[K].bFlip));
					}
				}
			});
			if (Tris.Num() == 0) { continue; }
			Open->CreateMeshSection_LinearColor(Index, Verts, Tris, Normals, UVs, TArray<FLinearColor>(), Tangents, false);
			Open->SetMaterial(Index++, SMC->GetMaterial(Section.MaterialIndex));
		}
		ScopeCuts.Add({ SMC, Open });
		UE_LOG(LogContact, Display, TEXT("CONTACT scope %s: %d triangles opened, eyepiece at %.1f, %.1f cm from the eye, view radius %.2f cm"), *Slug, Cut, RearX, RearX - EyeX, Bore);
	}
	if (ScopeCuts.Num() == 0) { return; }

	// The rim of the eyepiece, and a crosshair on the glass: fine lines in the middle, heavy posts toward the edge.
	FContactMeshKit Kit;
	FContactMeshSection& Black = Kit.Section(TEXT("Obj_Polymer"));
	// Never nearer than the camera draws (10 cm): with the eye right up to the scope the rim sits inside the tube, filling the same part of the view.
	const double RimX = FMath::Max(RearX - 0.15, EyeX + 11.5);
	const double RimScale = FMath::Max(1.0, (RimX - RearX + EyeBack) / EyeBack);
	const FTransform At(FQuat::Identity, FVector(RimX, Axis.X, Axis.Y), FVector(1.0, RimScale, RimScale));
	constexpr int32 Segments = 56;
	const int32 Base = Black.Vertices.Num();
	for (int32 I = 0; I <= Segments; ++I)
	{
		const double A = 2.0 * PI * I / Segments;
		for (const double R : { Bore, RearRadius + 0.35 })
		{
			Black.Vertices.Add(At.TransformPosition(FVector(0.0, R * FMath::Cos(A), R * FMath::Sin(A))));
			Black.Normals.Add(-FVector::ForwardVector); Black.UV.Add(FVector2D::ZeroVector); Black.Colors.Add(FLinearColor::White);
		}
	}
	for (int32 I = 0; I < Segments; ++I)
	{
		const int32 A = Base + I * 2;
		Black.Triangles.Append({ A, A + 1, A + 2, A + 1, A + 3, A + 2, A, A + 2, A + 1, A + 1, A + 2, A + 3 });   // both ways round
	}
	Black.AddBox(At, FVector(0.01, Bore, 0.006));
	Black.AddBox(At, FVector(0.01, 0.006, Bore));
	const double Post = 0.275 * Bore;
	Black.AddBox(FTransform(FVector(0.0, Bore - Post, 0.0)) * At, FVector(0.01, Post, 0.022));
	Black.AddBox(FTransform(FVector(0.0, Post - Bore, 0.0)) * At, FVector(0.01, Post, 0.022));
	Black.AddBox(FTransform(FVector(0.0, 0.0, Post - Bore)) * At, FVector(0.01, 0.022, Post));
	UProceduralMeshComponent* Eyepiece = NewObject<UProceduralMeshComponent>(this);
	Eyepiece->SetupAttachment(V.Anchor);
	Eyepiece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Eyepiece->SetCastShadow(false);
	Eyepiece->SetHiddenInGame(true);
	Eyepiece->RegisterComponent();
	Kit.Build(Eyepiece, false);
	if (UMaterialInterface* M = Eyepiece->GetMaterial(0))
	{
		UMaterialInstanceDynamic* Dark = UMaterialInstanceDynamic::Create(M, Eyepiece);
		Dark->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.002f, 0.002f, 0.002f, 1.f));
		Eyepiece->SetMaterial(0, Dark);
	}
	ScopeEyepiece = Eyepiece;
}

float AContactSoldier::AdsSightAheadCm(float& OutCloser) const
{
	// The sight sits anywhere from over the grip to the far end of the barrel, so its distance alone put some grips against the chest.
	// The firing grip keeps a shooter's distance, a little less when the support hand is far ahead of it, and the sight goes with it.
	const float SightAhead = static_cast<float>(OpticLocal.X - HeldRightGripLocal.X);
	OutCloser = ShownVisual == 0 || ShownVisual == 2 ? FMath::Clamp(27.f + SupportWristAheadCm() - 42.5f, 0.f, 9.f) : 0.f;
	const FVector2f GripRange = ShownVisual == 1 ? FVector2f(33.f, 36.f) : ShownVisual == 3 ? FVector2f(32.f, 36.f) : FVector2f(23.5f - OutCloser, 27.f - OutCloser);
	return FMath::Clamp(AdsEyeReliefCm(StockBehindOpticCm) - SightAhead, GripRange.X, GripRange.Y) + SightAhead;
}

FTransform AContactSoldier::ComputeAdsRifleTransform() const
{
	if (!ChestCamera) { return FTransform::Identity; }
	const FTransform Cam = ChestCamera->GetComponentTransform();
	const FQuat AdsQ = Cam.GetRotation();
	float Closer = 0.f;
	const float Ahead = AdsSightAheadCm(Closer);
	// Aimed upward, the grips swing up in front of the shoulders and fold the arms, so the gun is pushed out: less for one with a long reach, and not one its scope already holds out.
	const float PushOut = FMath::Clamp(static_cast<float>(AdsQ.Rotator().Pitch) / 25.f, 0.f, 1.4f) * 10.f * (Ahead < 20.f ? 0.f : 1.f - 0.4f * Closer / 9.f);
	const FVector WantOptic = Cam.GetLocation() + AdsQ.GetForwardVector() * (PushOut + FMath::Max(Ahead, 20.f));   // any nearer and the eyepiece of a scope mounted over the grip fills the picture
	return FTransform(AdsQ, WantOptic - AdsQ.RotateVector(OpticLocal));
}

AContactSoldier::FHandsFrame AContactSoldier::ComputeHands() const
{
	FHandsFrame Out;
	const FContactBodyMotion& M = GetBodyMotion();
	const FContactStanceProfile Prof = ContactStance::Sample(M.StanceLevel);
	const FVector Hip = M.FeetLocation + FVector(0.f, 0.f, Prof.HipHeight);
	const float SpinePitch = Prof.TorsoPitchBias + M.TorsoFlex;
	const float Theta = FMath::DegreesToRadians(-SpinePitch);
	const FQuat TorsoYaw(FVector::UpVector, FMath::DegreesToRadians(M.TorsoYaw));
	const FVector SpineDir = TorsoYaw.RotateVector(FVector(FMath::Sin(Theta), 0.f, FMath::Cos(Theta)));
	const FVector Chest = Hip + M.StaggerOffset + M.StaggerTilt.RotateVector(SpineDir * Prof.SpineLength * 0.92f)   // knocked off balance, the rifle goes with the trunk
		+ TorsoYaw.GetRightVector() * GetLeanOffsetCm();   // and so it does leaning out round a corner

	// Hipfire follows the head/torso. ADS hard-locks the optic onto the chest-camera look ray.
	const FRotator Head = IsLocallyControlled() ? M.HeadRotation : GetBaseAimRotation();
	// Control/replicated pitch is 0..360 (looking 10 degrees down arrives as 350); unwrapped, the clamp would throw the rifle up to +65.
	const float AimPitch = RiflePitchFromRaw(Head.Pitch);
	const FRotator AimRot(AimPitch, M.TorsoYaw, 0.f);
	const FQuat AimQ = (M.StaggerTilt * AimRot.Quaternion()).GetNormalized();
	FVector Offset = ActiveHip;
	const FVector FromCarbine = ActiveHip - ContactWeaponAnim::HipOffset();   // the running carry and the clips are written for the carbine's origin
	FQuat Rel = FQuat::Identity;   // the recoil movement of the weapon is added below, after the sights are blended in, so it shows while aiming too
	// Just taken out: the weapon comes up from low at the side.
	if (DrawLower > 0.001f)
	{
		const float D = FMath::InterpEaseInOut(0.f, 1.f, DrawLower, 2.f);
		Offset += FVector(-8.f, 4.f, -18.f) * D;
		Rel = FQuat::Slerp(Rel, FRotator(-35.f, 8.f, 0.f).Quaternion(), D);
	}
	// Running: the rifle is carried low across the body, muzzle down, instead of being held up ready.
	if (SprintAlpha > 0.001f)
	{
		const float S = FMath::InterpEaseInOut(0.f, 1.f, SprintAlpha, 2.f);
		Offset = FMath::Lerp(Offset, FVector(24.f, 10.f, -34.f) + FromCarbine, S);
		Rel = FQuat::Slerp(Rel, FRotator(-22.f, -10.f, 8.f).Quaternion(), S);
	}
	Offset += SwayOffset;

	// The clips (reload, inspect) take the rifle and the magazine over from the carried pose while they play, and hand them back at the end.
	float Slide = 0.f, Free = 0.f, Vis = 1.f, Bolt = 0.f, Left = 0.f, Read = 0.f;
	FVector FreePos = FVector::ZeroVector;
	FQuat FreeQ = FQuat::Identity;
	auto Apply = [&](const ContactWeaponAnim::FClipPlayer& P)
	{
		const float W = P.Weight();
		if (W <= 0.f) { return; }
		const ContactWeaponAnim::FPose Pose = P.CurrentPose();
		Offset = FMath::Lerp(Offset, Pose.RifleOffset + FromCarbine, W);
		Rel = FQuat::Slerp(Rel, Pose.RifleRot.Quaternion(), W);
		Slide = FMath::Lerp(Slide, Pose.MagSlideCm, W);
		Free = FMath::Lerp(Free, Pose.MagFree, W);
		FreePos = Pose.MagFreePos;
		FreeQ = Pose.MagFreeRot.Quaternion();
		Vis = FMath::Lerp(Vis, Pose.MagVisible, W);
		Bolt = FMath::Lerp(Bolt, Pose.Bolt, W);
		Left = FMath::Lerp(Left, Pose.LeftOnMag, W);
		Read = FMath::Lerp(Read, Pose.Read, W);
	};
	Apply(ReloadPlayer);
	Apply(InspectPlayer);

	const FTransform HipXf((AimQ * Rel).GetNormalized(), Chest + AimQ.RotateVector(Offset));
	FTransform RifleXf = HipXf;
	if (IsLocallyControlled() && ChestCamera && AimAlpha > 0.001f)
	{
		const FTransform AdsXf = ComputeAdsRifleTransform();
		const float AdsW = AimAlpha >= 0.92f ? 1.f : AimAlpha;
		RifleXf = FTransform(
			FQuat::Slerp(HipXf.GetRotation(), AdsXf.GetRotation(), AdsW),
			FMath::Lerp(HipXf.GetLocation(), AdsXf.GetLocation(), AdsW));
	}
	// A gun whose support grip is farther ahead than the carbine's is held a little closer, so the support arm is not locked straight.
	// Aimed weapons stay aligned with the optic.
	if (ShownVisual == 0 || ShownVisual == 2)
	{
		const float AdsBlend = (IsLocallyControlled() && ChestCamera) ? FMath::Clamp(AimAlpha >= 0.92f ? 1.f : AimAlpha, 0.f, 1.f) : 0.f;
		const float PullBack = FMath::Clamp(SupportWristAheadCm() - 17.2f, 0.f, 8.f) * (1.f - AdsBlend);
		// One whose fore-end hangs low beside its grip (a wooden stock) is carried a little higher, or the support arm is drawn down and in.
		const FWeaponVisual& Held = Visuals[ShownVisual];
		const float Low = Held.Hold.bValid ? 4.7f - static_cast<float>(Held.Seat[0].LeftWrist.Z - Held.RightGrip.Z) : 0.f;
		const float Raise = FMath::Clamp(Low * 0.5f, 0.f, 3.5f) * (1.f - AdsBlend) * (1.f - SprintAlpha);
		RifleXf.AddToTranslation(RifleXf.GetRotation().RotateVector(FVector(-PullBack, 0.f, Raise)));
	}
	// The barrel tip trails behind turns and changes of movement, by up to about 15 degrees. The weapon turns about the firing-hand grip,
	// so the hands stay on their grips and the muzzle is what moves.
	if (FMath::Abs(TipSwayDeg.X) > 0.001 || FMath::Abs(TipSwayDeg.Y) > 0.001)
	{
		const FVector PivotLocal = HeldRightGripLocal;
		const FVector PivotWorld = RifleXf.TransformPosition(PivotLocal);
		const FQuat SwayQ = FRotator(TipSwayDeg.X, TipSwayDeg.Y, TipSwayDeg.Y * 0.3f).Quaternion();
		const FQuat NewQ = (RifleXf.GetRotation() * SwayQ).GetNormalized();
		RifleXf = FTransform(NewQ, PivotWorld - NewQ.RotateVector(PivotLocal * RifleXf.GetScale3D()), RifleXf.GetScale3D());
	}
	// Recoil: the weapon is driven back toward the shoulder and turns about the firing-hand grip, so the muzzle rises and the hands stay on the grips.
	if (FMath::Abs(WeaponRecoilBack) > 0.001f || FMath::Abs(WeaponRecoilPitch) > 0.001f || FMath::Abs(WeaponRecoilYaw) > 0.001f
		|| FMath::Abs(WeaponRecoilRoll) > 0.001f || FMath::Abs(WeaponRecoilSide) > 0.001f)
	{
		const FQuat BaseQ = RifleXf.GetRotation();
		const FVector PivotLocal = HeldRightGripLocal;
		const FVector PivotWorld = RifleXf.TransformPosition(PivotLocal)
			+ BaseQ.RotateVector(FVector(-WeaponRecoilBack, WeaponRecoilSide, WeaponRecoilBack * 0.12f));
		const FQuat RecoilQ = FRotator(WeaponRecoilPitch, WeaponRecoilYaw, WeaponRecoilRoll).Quaternion();
		const FQuat NewQ = (BaseQ * RecoilQ).GetNormalized();
		RifleXf = FTransform(NewQ, PivotWorld - NewQ.RotateVector(PivotLocal * RifleXf.GetScale3D()), RifleXf.GetScale3D());
	}
	// Whatever it touches holds it back, down or aside.
	Out.FreeRifle = RifleXf;
	Out.Holder.Axis = M.FeetLocation + FVector(M.StaggerOffset.X, M.StaggerOffset.Y, 0.0);
	Out.Holder.Yaw = TorsoYaw;
	Out.Holder.ChestZ = static_cast<float>(Chest.Z);
	Out.Holder.FloorZ = static_cast<float>(M.FeetLocation.Z);
	Out.Holder.Radius = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleRadius() : 32.f;
	RifleXf = Contact.Place(Visuals[ShownVisual].Shape, RifleXf, Out.Holder);
	// Down, the weapon stays in the hand that held it; getting up it is brought back from there.
	if (LimpRifleAlpha > 0.f)
	{
		// It goes where the hand takes it until the arms are back in their usual hold, when the two are the same place.
		const float W = FMath::SmoothStep(0.f, 1.f, FMath::Min(1.f, LimpRifleAlpha * 5.f));
		RifleXf = FTransform(FQuat::Slerp(RifleXf.GetRotation(), LimpRifle.GetRotation(), W).GetNormalized(), FMath::Lerp(RifleXf.GetLocation(), LimpRifle.GetLocation(), W), RifleXf.GetScale3D());
	}
	Out.Rifle = RifleXf;

	// The magazine: in the well, drawn down out of it along its length, or free in the hand in the view frame; blended between the two.
	const FVector InWellPos = Out.Rifle.TransformPosition(MagCentreLocal - FVector(0.f, 0.f, Slide));
	const FVector HandPos = Chest + AimQ.RotateVector(FreePos);
	const FQuat HandRot = (AimQ * FreeQ).GetNormalized();
	Out.Magazine = FTransform(FQuat::Slerp(Out.Rifle.GetRotation(), HandRot, Free).GetNormalized(), FMath::Lerp(InWellPos, HandPos, Free));
	Out.bMagazineVisible = Vis > 0.5f;
	Out.BoltBack = Bolt;
	Out.LeftOnMagazine = Left;
	Out.Read = Read;
	Out.MagazineDrawnCm = Slide;
	Out.MagazineFree = Free;
	return Out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The weapon against the world
// ---------------------------------------------------------------------------------------------------------------------

void AContactSoldier::MeasureGunShape(FWeaponVisual& V, const FString& Slug) const
{
	TArray<FVector> Points;
	if (V.Anchor)
	{
		const FTransform AnchorInv = V.Anchor->GetComponentTransform().Inverse();
		for (const UStaticMeshComponent* SMC : V.Model.Meshes)
		{
			const FStaticMeshRenderData* RD = SMC && SMC->GetStaticMesh() ? SMC->GetStaticMesh()->GetRenderData() : nullptr;
			if (!RD || RD->LODResources.Num() == 0) { continue; }
			const FPositionVertexBuffer& Pos = RD->LODResources[0].VertexBuffers.PositionVertexBuffer;
			if (!Pos.GetVertexData()) { continue; }
			const FTransform ToAnchor = SMC->GetComponentTransform() * AnchorInv;
			const uint32 Num = Pos.GetNumVertices();
			Points.Reserve(Points.Num() + static_cast<int32>(Num));
			for (uint32 i = 0; i < Num; ++i) { Points.Add(ToAnchor.TransformPosition(FVector(Pos.VertexPosition(i)))); }
		}
	}
	if (Points.Num() == 0 && !Slug.IsEmpty())
	{
		// A dedicated server draws no models: the boxes round their parts are in the sidecar.
		for (const FContactModelNode& N : ContactAssets::GetDef(Slug).Nodes)
		{
			if (N.Mesh.IsNone()) { continue; }
			for (double X = N.BoundsMinCm.X; ; X += 2.0)
			{
				const double At = FMath::Min(X, static_cast<double>(N.BoundsMaxCm.X));
				Points.Add(FVector(At, 0.0, N.BoundsMinCm.Z));
				Points.Add(FVector(At, 0.0, N.BoundsMaxCm.Z));
				if (X >= N.BoundsMaxCm.X) { break; }
			}
		}
	}
	V.Shape.Build(Points, V.RightGrip, V.LeftGrip, V.Muzzle, V.HoldClass == 1);
	UE_LOG(LogContact, Display, TEXT("CONTACT gun shape %s: %d points, %.1f cm ahead of the grip, %d sweeps"), *Slug, Points.Num(), V.Shape.FrontX - V.Shape.Grip.X, V.Shape.Probes.Num());
}

FCollisionQueryParams AContactSoldier::ContactParams() const
{
	return FCollisionQueryParams(SCENE_QUERY_STAT(WeaponContact), true, this);
}

void AContactSoldier::UpdateSights(float DeltaSeconds)
{
	const bool bWant = bAiming && DrawLower < 0.5f;   // no sighting while the weapon is still coming up
	if (!bAiming || !IsLocallyControlled() || !ChestCamera || GetVehicle()) { bSightsBlocked = false; SightsCheckIn = 0.f; }
	else if ((SightsCheckIn -= DeltaSeconds) <= 0.f)
	{
		// Asked of the sighted pose itself, whether the sights are up or not: so the answer does not change because of what was done about it.
		SightsCheckIn = 0.08f;
		FTransform Sighted = ComputeAdsRifleTransform();
		Sighted.AddToTranslation(-GetLensPull());   // from where the lens is worn, not from where a wall has pressed it
		Sighted.AddToTranslation(Sighted.GetUnitAxis(EAxis::X) * (-16.0 * (1.0 - AimAlpha)));   // the lens settles back behind the sights as they come up (ContactChestRig.cpp)
		const float Needed = Contact.Required(GetWorld(), Visuals[ShownVisual].Shape, Sighted, ComputeHands().Holder, ContactParams());
		bSightsBlocked = Needed > (bSightsBlocked ? 0.06f : 0.2f);
	}
	AimMoveAlpha = FMath::FInterpTo(AimMoveAlpha, bWant ? 1.f : 0.f, DeltaSeconds, 9.f);
	AimAlpha = FMath::FInterpTo(AimAlpha, bWant && !bSightsBlocked ? 1.f : 0.f, DeltaSeconds, 9.f);
}

void AContactSoldier::UpdateWeaponContact(bool bGunOut, float DeltaSeconds)
{
	UWorld* World = GetWorld();
	bool bUse = bGunOut && World && !IsHidden() && !GetVehicle() && LimpRifleAlpha <= 0.f && !IsIncapacitated() && !(SoldierBody && SoldierBody->IsRagdoll());
	if (bUse && !HasAuthority() && !IsLocallyControlled())
	{
		// Somebody else, too far off for anyone here to see where the barrel is.
		const APlayerController* PC = World->GetFirstPlayerController();
		bUse = !PC || !PC->PlayerCameraManager || FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), GetActorLocation()) < FMath::Square(15000.0);
	}
	if (!bUse)
	{
		Contact.Release(DeltaSeconds);
		bContactOut = false;
		ContactWait = 0.f;
		ContactTurn = FQuat::Identity;
		ContactTurnDeg = 0.f;
		return;
	}
	if (bContactOut && !IsLocallyControlled())
	{
		// Far from anybody looking, a few times a second is enough to know whether a wall is in the way.
		const APlayerController* PC = World->GetFirstPlayerController();
		const bool bFar = PC && PC->PlayerCameraManager && FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), GetActorLocation()) > FMath::Square(3000.0);
		ContactWait += DeltaSeconds;
		if (bFar && ContactWait < 0.08f) { return; }
		DeltaSeconds = ContactWait;
	}
	ContactWait = 0.f;
	FWeaponVisual& V = Visuals[ShownVisual];
	if (!V.bShapeTried && V.bValid)
	{
		V.bShapeTried = true;
		V.HoldClass = ShownVisual;
		MeasureGunShape(V, LoadedSlug[ShownVisual]);
	}
	if ((VehicleCheckIn -= DeltaSeconds) <= 0.f)
	{
		VehicleCheckIn = 0.2f;
		for (TActorIterator<AContactVehicle> It(World); It; ++It)
		{
			if (It->DistanceToHull(GetActorLocation()) < 400.f) { It->KeepWeaponSolid(); }
		}
	}
	const FHandsFrame Frame = ComputeHands();
	const float Yaw = GetBodyMotion().TorsoYaw;
	const float YawRate = bContactOut && DeltaSeconds > 1.e-4f ? FMath::FindDeltaAngleDegrees(ContactYaw, Yaw) / DeltaSeconds : 0.f;
	ContactYaw = Yaw;
	Contact.Update(World, V.Shape, Frame.FreeRifle, Frame.Holder, GetVelocity(), YawRate, ContactParams(), DeltaSeconds, !bContactOut);
	bContactOut = true;
	const FQuat Held = Contact.Place(V.Shape, Frame.FreeRifle, Frame.Holder).GetRotation();
	ContactTurn = (Held * Frame.FreeRifle.GetRotation().Inverse()).GetNormalized();
	ContactTurnDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Held.GetForwardVector(), Frame.FreeRifle.GetUnitAxis(EAxis::X)), -1.0, 1.0))));
}

bool AContactSoldier::IsWeaponObstructed() const
{
	if (IsLocallyControlled()) { return ContactTurnDeg > MaxShotTurnDeg; }
	// Another player in the sights: their own machine knows where that weapon is, this one only draws it at the hip.
	if (bAiming && IsPlayerControlled()) { return false; }
	return ContactTurnDeg > (IsPlayerControlled() ? 2.f * MaxShotTurnDeg : MaxShotTurnDeg);   // and some allowance for what the network makes of where they stand
}

FVector AContactSoldier::TurnShotWithBarrel(const FVector& Aim) const
{
	if (ContactTurnDeg < 0.05f || (!IsLocallyControlled() && bAiming && IsPlayerControlled())) { return Aim; }
	return ContactTurn.RotateVector(Aim);
}

FVector AContactSoldier::GetMuzzleLocation() const
{
	return ComputeRifleTransform().TransformPosition(MuzzleLocal);
}

void AContactSoldier::UpdateWeaponRecoil(float DeltaSeconds)
{
	constexpr float Omega = 24.f;
	constexpr float Damping = 2.f * Omega * 0.78f;   // slightly underdamped: the weapon settles with a small return past its rest position
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaSeconds / 0.004f), 1, 32);
	const float H = DeltaSeconds / Steps;
	auto Step = [&](float& X, float& V)
	{
		for (int32 i = 0; i < Steps; ++i)
		{
			V += (-Omega * Omega * X - Damping * V) * H;
			X += V * H;
		}
		if (FMath::Abs(X) < 0.0005f && FMath::Abs(V) < 0.005f) { X = 0.f; V = 0.f; }
	};
	Step(WeaponRecoilBack, WeaponRecoilBackVel);
	Step(WeaponRecoilPitch, WeaponRecoilPitchVel);
	Step(WeaponRecoilYaw, WeaponRecoilYawVel);
	Step(WeaponRecoilRoll, WeaponRecoilRollVel);
	Step(WeaponRecoilSide, WeaponRecoilSideVel);
	WeaponRecoilBack = FMath::Clamp(WeaponRecoilBack, -2.f, 12.f);
	WeaponRecoilPitch = FMath::Clamp(WeaponRecoilPitch, -6.f, 18.f);
}

void AContactSoldier::NotifyShotFired()
{
	Kick = 1.f;
	{
		// How hard this weapon pushes, relative to the 5.56 carbine. Heavier rounds and lighter weapons move more.
		const float PitchDeg = Weapon ? Weapon->Spec.RecoilPitchDeg : 0.45f;
		float Power = FMath::Clamp(PitchDeg / 0.45f, 0.7f, 6.f);
		const bool bSidearm = ContactWeapons::IsSidearm(ShownKind);
		const float Stance = FMath::Clamp(GetCurrentStanceLevel() / ContactStance::MaxLevel, 0.f, 1.f);
		Power *= FMath::Lerp(1.f, 0.7f, Stance);
		Power *= FMath::Lerp(1.f, 0.72f, AimAlpha);
		Power *= FMath::Lerp(1.f, 0.45f, BipodAlpha);
		constexpr float Omega = 24.f;
		constexpr float PeakPerImpulse = 1.f / (Omega * 2.7182818f);
		const float BackCm = (bSidearm ? 1.6f : 2.6f) * FMath::Sqrt(Power);
		const float RiseDeg = (bSidearm ? 6.5f : ShownKind == EContactWeapon::Shotgun ? 5.5f : 3.4f) * FMath::Sqrt(Power);
		const float Side = FMath::FRandRange(-1.f, 1.f);
		WeaponRecoilBackVel += BackCm / PeakPerImpulse;
		WeaponRecoilPitchVel += RiseDeg / PeakPerImpulse;
		WeaponRecoilYawVel += Side * 0.9f * FMath::Sqrt(Power) / PeakPerImpulse;
		WeaponRecoilRollVel += (bSidearm ? -Side * 2.2f : Side * 1.1f) * FMath::Sqrt(Power) / PeakPerImpulse;
		WeaponRecoilSideVel += Side * 0.35f * FMath::Sqrt(Power) / PeakPerImpulse;
	}
	MuzzleFlash = 1.f;
	if (ShownKind == EContactWeapon::Shotgun) { ActionBackSeconds = 0.f; }
}

void AContactSoldier::PlayShotEffects()
{
	UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld());
	if (!Fx) { return; }
	const FTransform W = ComputeRifleTransform();
	const FVector Forward = W.GetRotation().GetForwardVector();
	float FlashScale = 1.f;
	ContactFx::ECasing Case = ContactFx::ECasing::Rifle;
	switch (ShownKind)
	{
	case EContactWeapon::Shotgun: FlashScale = 1.5f; Case = ContactFx::ECasing::Shotgun; break;
	case EContactWeapon::Rpg: FlashScale = 2.2f; break;
	case EContactWeapon::GrenadeLauncher: Fx->MuzzleFlash(W.TransformPosition(MuzzleLocal), Forward, 0.7f); return;   // the case stays in the breech until it is opened
	default:
		if (ContactWeapons::IsSidearm(ShownKind)) { FlashScale = 0.55f; Case = ContactFx::ECasing::Pistol; }
		else if (ShownKind == EContactWeapon::Marksman || ShownKind == EContactWeapon::AntiMaterielRifle
			|| ShownKind == EContactWeapon::WoodBoltSniper || ShownKind == EContactWeapon::ChassisBoltSniper
			|| ShownKind == EContactWeapon::HeavyBarrelSniper) { FlashScale = 1.15f; }
		break;
	}
	if (IsLocallyControlled()) { FlashScale *= FMath::Lerp(1.f, 0.5f, AimAlpha); }   // seen from behind the sights the flash is small: it must not hide the target
	Fx->MuzzleFlash(W.TransformPosition(MuzzleLocal), Forward, FlashScale);

	// The case leaves by the ejection port on the right of the receiver, up and back, carrying the shooter's own speed.
	const FVector PortLocal = EjectLocal;
	auto Eject = [this, PortLocal, Case]()
	{
		UContactFxSubsystem* F = UContactFxSubsystem::Get(GetWorld());
		if (!F) { return; }
		const FTransform T = ComputeRifleTransform();
		const FVector Local(FMath::FRandRange(-120.f, -40.f), FMath::FRandRange(300.f, 430.f), FMath::FRandRange(120.f, 240.f));
		F->EjectCasing(T.TransformPosition(PortLocal), T.TransformVectorNoScale(Local) + GetVelocity(), Case);
	};
	if (Case == ContactFx::ECasing::Shotgun)
	{
		// A pump gun throws the hull when the slide is worked, not when it fires.
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, Eject), 0.45f, false);
	}
	else { Eject(); }

	// The case lands a moment later: on hard ground it rings. This reuses the recorded metal-on-surface impact, quiet and pitched up (there is no
	// dedicated brass recording: Docs/ASSETS.md says so), and only when the shooter is close enough to hear it.
	if (!IsNetMode(NM_DedicatedServer))
	{
		FTimerHandle H;
		const float Delay = (Case == ContactFx::ECasing::Shotgun ? 0.45f : 0.f) + FMath::FRandRange(0.28f, 0.5f);
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			UWorld* World = GetWorld();
			UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(World);
			if (!World || !Audio) { return; }
			APlayerController* PC = World->GetFirstPlayerController();
			FVector L = FVector::ZeroVector; FRotator R;
			if (PC) { PC->GetPlayerViewPoint(L, R); }
			if (!PC || FVector::DistSquared(L, GetActorLocation()) > FMath::Square(1800.f)) { return; }
			FHitResult Hit;
			const FVector From = GetActorLocation() + GetActorRightVector() * 60.f - GetActorForwardVector() * 20.f;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(CaseLand), false, this);
			if (!World->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 400.f), ECC_Visibility, Q)) { return; }
			EContactSurface S = EContactSurface::Default;
			if (Hit.PhysMaterial.IsValid()) { S = ContactSurface::FromPhysicalSurface(Hit.PhysMaterial->SurfaceType.GetValue()); }
			if (S != EContactSurface::Concrete && S != EContactSurface::Asphalt && S != EContactSurface::Metal && S != EContactSurface::Wood) { return; }
			Audio->PlayAt(ContactAudio::ESound::BulletImpact, Hit.ImpactPoint, 0.16f, EContactSurface::Metal, true, FMath::FRandRange(1.5f, 1.9f));
		}), Delay, false);
	}
}

void AContactSoldier::DressBody()
{
	DressSkeleton(this, GetMesh(), WornGear, FlagStripes);
	ApplyFaction();
}

void AContactSoldier::DressSkeleton(AActor* Owner, USkeletalMeshComponent* SK, TArray<TObjectPtr<UProceduralMeshComponent>>& WornGear, TArray<TObjectPtr<UProceduralMeshComponent>>& FlagStripes)
{
	if (!WornGear.IsEmpty() || !Owner || Owner->GetNetMode() == NM_DedicatedServer || !SK || !SK->GetSkeletalMeshAsset()) { return; }
	// The Grab3D soldier mesh already includes helmet, carrier, pouches, belt and pads — no procedural extras.
	(void)FlagStripes;
	return;
#if 0
	const FReferenceSkeleton& Ref = SK->GetSkeletalMeshAsset()->GetRefSkeleton();
	const UContactSoldierBodyComponent* RealBody = Owner->FindComponentByClass<UContactSoldierBodyComponent>();
	const bool bRealBody = RealBody && RealBody->IsBound();

	// Everything is placed in the reference (T/A) pose: gear rides the bone from there, so it follows every animation.
	auto BoneRefComponentSpace = [&Ref](FName Bone, FTransform& Out) -> bool
	{
		const int32 Index = Ref.FindBoneIndex(Bone);
		if (Index == INDEX_NONE) { return false; }
		Out = FTransform::Identity;
		for (int32 B = Index; B != INDEX_NONE; B = Ref.GetParentIndex(B)) { Out = Out * Ref.GetRefBonePose()[B]; }
		return true;
	};
	struct FPiece { const TCHAR* Name; FName Bone; FVector OffsetActor; FRotator Extra; FContactMeshKit Kit; };
	// OffsetActor is in the character's frame (X forward, Y right, Z up) from the bone's reference position.
	const FPiece Pieces[] =
	{
		{ TEXT("Helmet"),       TEXT("head"),     FVector(1.0, 0.0, 9.0),   FRotator::ZeroRotator, ContactModels::BuildHelmet() },
		{ TEXT("PlateCarrier"), TEXT("spine_04"), FVector(0.0, 0.0, 0.0),   FRotator::ZeroRotator, ContactModels::BuildPlateCarrier() },
		{ TEXT("PatrolPack"),   TEXT("spine_04"), FVector(-24.0, 0.0, 0.0), FRotator::ZeroRotator, ContactModels::BuildPatrolPack() },
		{ TEXT("UtilityBelt"),  TEXT("pelvis"),   FVector(0.0, 0.0, 4.0),   FRotator::ZeroRotator, ContactModels::BuildUtilityBelt() },
		{ TEXT("KneePadL"),     TEXT("calf_l"),   FVector(6.0, 0.0, 0.0),   FRotator::ZeroRotator, ContactModels::BuildKneePad() },
		{ TEXT("KneePadR"),     TEXT("calf_r"),   FVector(6.0, 0.0, 0.0),   FRotator::ZeroRotator, ContactModels::BuildKneePad() },
	};
	for (const FPiece& P : Pieces)
	{
		FTransform BoneCS;
		if (!BoneRefComponentSpace(P.Bone, BoneCS))
		{
			UE_LOG(LogTemp, Warning, TEXT("Contact: gear %s skipped: bone %s is not on this skeleton"), P.Name, *P.Bone.ToString());
			continue;
		}
		// The body mesh is turned -90 degrees about Z inside the actor, so the character's forward (+X) is the mesh's +Y.
		const FVector OffsetMesh = FRotator(0.f, 90.f, 0.f).RotateVector(P.OffsetActor);
		const FTransform GearCS(FRotator(0.f, 90.f, 0.f) + P.Extra, BoneCS.GetLocation() + OffsetMesh);
		UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Owner, FName(P.Name));
		C->SetupAttachment(SK, P.Bone);
		C->RegisterComponent();
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(true);
		C->SetRelativeTransform(GearCS * BoneCS.Inverse());
		P.Kit.Build(C, false);
		// The real soldier model wears its own helmet, carrier, belt and pads: the code-built kit stays on the skeleton (the faction and tests use it) but is not drawn.
		if (bRealBody) { C->SetVisibility(false); C->SetCastShadow(false); }
		WornGear.Add(C);
		UE_LOG(LogTemp, Display, TEXT("CONTACT gear: %s on %s (bone at %s)"), P.Name, *P.Bone.ToString(), *BoneCS.GetLocation().ToString());
	}
	// The flag patch: three thin bands on the plate carrier (shape and colour are set by ApplyFaction).
	if (UProceduralMeshComponent* Carrier = WornGear.IsValidIndex(1) ? WornGear[1].Get() : nullptr)
	{
		for (int32 i = 0; i < 3; ++i)
		{
			UProceduralMeshComponent* S = NewObject<UProceduralMeshComponent>(Owner, FName(*FString::Printf(TEXT("FlagBand%d"), i)));
			S->SetupAttachment(Carrier);
			S->RegisterComponent();
			S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			S->SetGenerateOverlapEvents(false);
			S->SetCanEverAffectNavigation(false);
			S->SetCastShadow(false);
			FContactMeshKit Band;
			Band.Section(TEXT("Fabric")).AddBox(FTransform::Identity, FVector(0.3, 1.0, 1.0));
			Band.Build(S, false);
			FlagStripes.Add(S);
		}
	}

	// Mannequin-only FaceMarker placement (no soldier body). When a real body is bound, SyncFaceMarker runs every tick instead.
	if (!bRealBody)
	{
		FTransform HeadCS;
		if (BoneRefComponentSpace(TEXT("head"), HeadCS))
		{
			const FVector OffsetMesh = FRotator(0.f, 90.f, 0.f).RotateVector(FVector(2.0f, 0.0f, 1.0f));
			const FTransform FaceCS(FRotator::ZeroRotator, HeadCS.GetLocation() + OffsetMesh);
			const FTransform Rel = FaceCS * HeadCS.Inverse();
			TArray<UStaticMeshComponent*> Statics;
			Owner->GetComponents<UStaticMeshComponent>(Statics);
			for (UStaticMeshComponent* M : Statics)
			{
				if (M && M->GetFName() == TEXT("FaceMarker"))
				{
					M->SetRelativeLocation(Rel.GetLocation());
					M->SetRelativeScale3D(FVector(0.25f));
					M->SetCastShadow(false);
					M->bRenderInMainPass = false;
					M->bRenderInDepthPass = false;
					M->MarkRenderStateDirty();
				}
			}
		}
	}
#endif
}

void AContactSoldier::SyncFaceMarker(UStaticMeshComponent* Marker, UContactSoldierBodyComponent* Body, AActor* Owner)
{
	AContactCharacter::SyncFaceMarker(Marker, Body, Owner);
}

void AContactSoldier::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SyncFaceMarker(FaceMarker, SoldierBody, this);
	// Procedural kit (helmet / vest): hide from the owner in FP so looking up does not fill the lens with gear backs. Skinned head stays visible.
	if (WornGear.Num() > 0)
	{
		const bool bOwnerView = IsLocallyControlled();
		for (UProceduralMeshComponent* G : WornGear)
		{
			if (G) { G->SetOwnerNoSee(bOwnerView); }
		}
		for (UProceduralMeshComponent* S : FlagStripes) { if (S) { S->SetOwnerNoSee(bOwnerView); } }
	}
	Kick = FMath::Max(0.f, Kick - DeltaSeconds * 9.f);
	UpdateWeaponRecoil(DeltaSeconds);
	if (Weapon && Weapon->GetActiveKind() != ShownKind) { ShowWeapon(Weapon->GetActiveKind()); }   // took another weapon out (any machine: the choice is replicated)
	if (ActionBackSeconds >= 0.f) { ActionBackSeconds += DeltaSeconds; if (ActionBackSeconds > 1.2f) { ActionBackSeconds = -1.f; } }
	{
		const double NowS = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		const float DrawSec = Weapon ? FMath::Max(0.1f, Weapon->Spec.DrawSeconds) : 0.6f;
		DrawLower = FMath::Clamp(1.f - static_cast<float>(NowS - ShownAt) / DrawSec, 0.f, 1.f);
	}
	if (IsLocallyControlled() && FParse::Param(FCommandLine::Get(), TEXT("ContactAim"))) { bAiming = true; }
	if (bAiming && (!Medical || !Medical->GetModel().IsConscious() || ActionPose.IsActive() || IsLimp() || IsStaggering() || (Carry && Carry->IsCarrying()) || (GetContactMovement() && GetContactMovement()->bWantsSprint))) { bAiming = false; }
	UpdateSights(DeltaSeconds);
	UpdateBipod(DeltaSeconds);
	// Looking through the sight: narrower picture, less fisheye (only the owner's own camera).
	if (IsLocallyControlled() && Recording) { Recording->SetAimBlend(AimAlpha); }
	HoldLeanDeg = 0.f;
	if (IsLocallyControlled() && ChestCamera)
	{
		if (ShownVisual == 0 && Visuals[0].Hold.bValid)
		{
			// A scope over the grip keeps the gun farther out than the arms would like: the shoulders go to it.
			float Closer = 0.f;
			HoldLeanDeg = 0.9f * FMath::Clamp(20.f - AdsSightAheadCm(Closer), 0.f, 9.f) * AimAlpha;
		}
		const FWeaponVisual& Held = Visuals[ShownVisual];
		const float BaseFov = ChestCamera->Settings.FieldOfViewDeg;
		const float AdsFov = BaseFov * FMath::Clamp(Held.AdsFovScale, 0.18f, 0.95f);
		ChestCamera->SetFieldOfView(FMath::Lerp(BaseFov, AdsFov, AimAlpha));
		// Hide buttstock + every optic occluder while ADS. OwnerNoSee alone does not reliably hide
		// meshes from the chest camera, so use HiddenInGame for the local viewer's look-through path.
		const bool bCullAds = AimAlpha > 0.35f;
		auto IsOpticOccluderName = [](const FString& NameL) -> bool
		{
			return NameL.Contains(TEXT("glass")) || NameL.Contains(TEXT("lens")) || NameL.Contains(TEXT("holo"))
				|| NameL.Contains(TEXT("scopetube")) || NameL.Contains(TEXT("belllens"))
				|| NameL.Contains(TEXT("opt_tube")) || NameL.Contains(TEXT("opt_holo")) || NameL.Contains(TEXT("opt_lpvo"))
				|| NameL.Contains(TEXT("opt_sniper")) || NameL.Contains(TEXT("reticle"));
		};
		if (AdsOccluderSlug != LoadedSlug[ShownVisual])
		{
			AdsOccluderSlug = LoadedSlug[ShownVisual];
			AdsOccluderNodes.Reset();
			AdsCullState = -1;
			const FContactModelDef& Def = ContactAssets::GetDef(LoadedSlug[ShownVisual]);
			for (const FContactModelNode& N : Def.Nodes)
			{
				if (N.Mesh.IsNone()) { continue; }
				const FString NameL = N.Name.ToString().ToLower();
				// The stock and the like, close behind the sight. A magazine, a cylinder or a trigger hangs below the line of sight and stays in view.
				const bool bBelow = NameL.Contains(TEXT("mag")) || NameL.Contains(TEXT("cylinder")) || NameL.Contains(TEXT("trigger")) || NameL.Contains(TEXT("clip"));
				const bool bRear = !bBelow && N.BoundsMaxCm.X < OpticLocal.X - 1.f;
				if (bRear || IsOpticOccluderName(NameL)) { AdsOccluderNodes.Add(N.Name); }
			}
			BuildScopeCuts(Held, AdsOccluderSlug);
		}
		const int8 CullState = bCullAds ? 1 : 0;
		if (CullState != AdsCullState)
		{
			AdsCullState = CullState;
			for (UStaticMeshComponent* SMC : Held.Model.Meshes)
			{
				if (!SMC) { continue; }
				bool bHide = false;
				if (bCullAds)
				{
					const FString CompL = SMC->GetName().ToLower();
					if (IsOpticOccluderName(CompL)) { bHide = true; }
					else
					{
						for (USceneComponent* Walk = SMC->GetAttachParent(); Walk && Walk != Held.Anchor; Walk = Walk->GetAttachParent())
						{
							for (const TPair<FName, USceneComponent*>& Pair : Held.Model.Pivots)
							{
								if (Pair.Value == Walk && AdsOccluderNodes.Contains(Pair.Key)) { bHide = true; break; }
							}
							if (bHide) { break; }
						}
					}
				}
				for (const FScopeCut& Cut : ScopeCuts)
				{
					if (Cut.Whole != SMC || !Cut.Open.IsValid()) { continue; }
					Cut.Open->SetHiddenInGame(!bCullAds || bHide);
					bHide |= bCullAds;
				}
				SMC->SetHiddenInGame(bHide);
				SMC->SetOwnerNoSee(bHide);
			}
			if (ScopeEyepiece.IsValid()) { ScopeEyepiece->SetHiddenInGame(!bCullAds); }
		}
	}

	// Inspecting the magazine: the rifle comes up, rolls over, holds, and goes back. Any action cancels it.
	if (bInspecting)
	{
		const bool bBusy = bAiming || Kick > 0.2f || (Weapon && Weapon->IsReloading(GetWorld()->GetTimeSeconds())) || (GetContactMovement() && GetContactMovement()->bWantsSprint) || (Medical && !Medical->GetModel().IsConscious());
		if (bBusy) { CancelInspect(); }
	}
	InspectPlayer.Tick(DeltaSeconds);
	ReloadPlayer.Tick(DeltaSeconds);
	if (bInspecting && !InspectPlayer.IsRunning()) { CancelInspect(); }   // the clip has run its course: the magazine is back in

	// Sprinting: the rifle is carried low. (Judged from the speed, which every machine knows, so other players' rifles drop too.)
	{
		const FContactBodyMotion& BM = GetBodyMotion();
		const FContactStanceProfile SP = ContactStance::Sample(BM.StanceLevel);
		const bool bRunningFlat = BM.StanceLevel < 0.5f && SP.SprintSpeed > 0.f && BM.Speed2D > 0.5f * (SP.RunSpeed + SP.SprintSpeed);
		SprintAlpha = FMath::FInterpTo(SprintAlpha, (bRunningFlat && !bAiming) || bFreezeSprint ? 1.f : 0.f, DeltaSeconds, 7.f);

		// A quick turn of the view leaves the rifle a little behind (less when it is shouldered): up to a few centimetres, smoothed.
		const FRotator View = IsLocallyControlled() ? BM.HeadRotation : GetBaseAimRotation();
		const float ViewYaw = View.Yaw, ViewPitch = FRotator::NormalizeAxis(View.Pitch);
		FVector SwayTarget = FVector::ZeroVector;
		if (bHavePrevView && DeltaSeconds > 1e-4f)
		{
			const float YawRate = FMath::Clamp(FMath::FindDeltaAngleDegrees(PrevViewYaw, ViewYaw) / DeltaSeconds, -400.f, 400.f);
			const float PitchRate = FMath::Clamp((ViewPitch - PrevViewPitch) / DeltaSeconds, -400.f, 400.f);
			SwayTarget = FVector(0.f, -YawRate * 0.012f, -PitchRate * 0.012f) * FMath::Lerp(1.f, 0.2f, AimAlpha);
		}
		// Breathing: the muzzle never rests quite still. A slow figure of eight, a couple of millimetres held, a little more at the hip.
		{
			const float T = GetWorld()->GetTimeSeconds();
			// Held breath steadies it; tiredness and gasping after a hold make it wander. (Shouldered the swing is a few millimetres.)
			const float Heave = FMath::Lerp(0.30f, 0.40f, AimAlpha) * ContactHandling::SwayScale(Breath, BM.Fatigue) * FMath::Lerp(1.f, 0.2f, BipodAlpha);
			SwayTarget += FVector(0.f, FMath::Sin(T * 0.9f) * Heave, FMath::Sin(T * 1.8f + 0.6f) * Heave * 0.8f);
		}
		// Tip sway: the muzzle lags behind a turn of the view and behind starting, stopping or strafing, then settles with a small spring.
		{
			FVector2D TipTarget = FVector2D::ZeroVector;
			if (bHavePrevView && DeltaSeconds > 1e-4f)
			{
				const float YawRate = FMath::Clamp(FMath::FindDeltaAngleDegrees(PrevViewYaw, ViewYaw) / DeltaSeconds, -400.f, 400.f);
				const float PitchRate = FMath::Clamp((ViewPitch - PrevViewPitch) / DeltaSeconds, -400.f, 400.f);
				TipTarget.Y = FMath::Clamp(-YawRate * 0.10f, -15.f, 15.f);
				TipTarget.X = FMath::Clamp(-PitchRate * 0.10f, -15.f, 15.f);
			}
			// Sideways acceleration swings the muzzle sideways; speeding up or slowing down tips it.
			TipTarget.Y += FMath::Clamp(-BM.LocalAcceleration.Y * 0.011f, -7.f, 7.f);
			TipTarget.X += FMath::Clamp(BM.LocalAcceleration.X * 0.007f, -5.f, 5.f);
			// While walking or running the muzzle rocks with the stride.
			const float MoveAmount = FMath::Clamp(BM.Speed2D / 450.f, 0.f, 1.f) * BM.GaitDrive;
			const float Stride = BM.StridePhase * 2.f * PI;
			TipTarget.Y += FMath::Sin(Stride) * 3.0f * MoveAmount;
			TipTarget.X += FMath::Sin(Stride * 2.f) * 2.0f * MoveAmount;
			TipTarget.X = FMath::Clamp(TipTarget.X, -15.f, 15.f);
			TipTarget.Y = FMath::Clamp(TipTarget.Y, -15.f, 15.f);

			float Scale = FMath::Lerp(1.f, 0.3f, AimAlpha);
			if (ReloadPlayer.IsPlaying() || InspectPlayer.IsPlaying()) { Scale *= 0.35f; }
			TipTarget *= Scale;

			if (DeltaSeconds > 0.f && DeltaSeconds < 0.1f)
			{
				// Damped spring: stiffness 90, damping 13 (slightly under critical, so the tip overshoots a touch as it settles).
				const FVector2D Accel = (TipTarget - TipSwayDeg) * 90.f - TipSwayVel * 13.f;
				TipSwayVel += Accel * DeltaSeconds;
				TipSwayDeg += TipSwayVel * DeltaSeconds;
				TipSwayDeg.X = FMath::Clamp(TipSwayDeg.X, -15.f, 15.f);
				TipSwayDeg.Y = FMath::Clamp(TipSwayDeg.Y, -15.f, 15.f);
			}
			else
			{
				TipSwayDeg = TipTarget;
				TipSwayVel = FVector2D::ZeroVector;
			}
		}

		PrevViewYaw = ViewYaw; PrevViewPitch = ViewPitch; bHavePrevView = true;
		SwayOffset = FMath::VInterpTo(SwayOffset, SwayTarget, DeltaSeconds, 12.f);

		// Breath: both the owner and the server step it (the server needs it for the spread of the shot).
		if (IsLocallyControlled() || HasAuthority())
		{
			ContactHandling::StepBreath(Breath, bWantHoldBreath, bAiming && AimAlpha > 0.6f && CanUseWeapon(), BM.Fatigue, DeltaSeconds);
		}

		// Leaning: the owner decides (from the keys); everybody else follows the replicated value. Nothing while sprinting, climbing, prone, carrying or hurt.
		{
			const bool bBusy = IsIncapacitated() || IsMantling() || ActionPose.IsActive() || (Carry && Carry->IsCarrying()) || GetVehicle() != nullptr
				|| (GetContactMovement() && GetContactMovement()->bWantsSprint) || (Treat && Treat->IsTreating());
			float Target = 0.f;
			if (IsLocallyControlled())
			{
				Target = ContactHandling::LeanAllowed(LeanInput, BM.StanceLevel, bBusy);
				const int8 Q = static_cast<int8>(FMath::RoundToInt(Target * 20.f) * 5);   // 5% steps keep the traffic down
				if (Q != LastSentLeanQ)
				{
					LastSentLeanQ = Q;
					if (HasAuthority()) { RepLeanQ = Q; } else { ServerSetLean(Q); }
				}
			}
			else
			{
				Target = static_cast<float>(RepLeanQ) / 100.f;
				if (HasAuthority()) { Target = ContactHandling::LeanAllowed(Target, BM.StanceLevel, bBusy); }   // the server does not take a client's word for it: no peeking while prone or sprinting
			}
			LeanAlpha = FMath::FInterpTo(LeanAlpha, Target, DeltaSeconds, 9.f);		}
		if (IsLocallyControlled()) { ContactFeedback::TickSuppression(DeltaSeconds); }   // the player's own suppression and deafness fade
		UpdatePanic(DeltaSeconds);
	}

	// Development: hold a clip at one moment for a screenshot.
	if (FreezeClip != ContactWeaponAnim::EClip::None && IsLocallyControlled())
	{
		ContactWeaponAnim::FClipPlayer& P = FreezeClip == ContactWeaponAnim::EClip::Inspect ? InspectPlayer : ReloadPlayer;
		if (!P.IsPlaying()) { P.Start(FreezeClip, ContactWeaponAnim::NominalSeconds(FreezeClip), false); }
		P.Time = FreezePhase * P.Duration; P.bCancelling = false; P.Fade = 1.f;
		if (FreezeClip == ContactWeaponAnim::EClip::Inspect) { bInspecting = true; }
	}

	// Your own breathing, audible only to you, once effort makes it noticeable.
	if (IsLocallyControlled() && GetNetMode() != NM_DedicatedServer)
	{
		const FContactPhysiologyModel& Phys = GetPhysiology();
		const float Phase = Phys.GetBreathPhase();   // the same phase the chest camera heaves with, so sound and picture agree
		const bool bWrapped = Phase < BreathPhase;
		BreathPhase = Phase;
		// One recorded breath per breath cycle: deeper and faster as the effort grows, and the moment the legs give out (sprint
		// no longer possible) a hard gasp on top of it. Never closer together than a clip lasts.
		const bool bCanSprint = Phys.CanSprint();
		const double Now = GetWorld()->GetTimeSeconds();
		const float Depth = Phys.GetBreathDepth();
		const bool bWinded = bCouldSprint && !bCanSprint && Depth > 0.3f;
		bCouldSprint = bCanSprint;
		if ((bWrapped && Depth > 0.4f && Now - LastBreathSoundAt > 0.55) || bWinded)
		{
			if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld()))
			{
				const float Effort = FMath::Clamp((Phys.GetBreathRateHz() - 0.2f) / 0.65f, 0.f, 1.f);
				const float Volume = bWinded ? 1.f : FMath::Clamp(0.25f + 0.6f * Depth, 0.3f, 0.85f);
				const float Pitch = bWinded ? 0.92f : FMath::Lerp(0.94f, 1.1f, Effort);   // a shallow breath is slower and lower than a panting one
				Audio->PlayAt(ContactAudio::ESound::Breath, GetActorLocation() + FVector(0, 0, 50), Volume, EContactSurface::Default, false, Pitch);
				LastBreathSoundAt = Now;
			}
		}
	}
	if (UContactMovementComponent* Move = GetContactMovement())
	{
		Move->Modifiers.WeaponSpeedScale = FMath::Lerp(1.f, 0.62f, AimMoveAlpha);
		// Water physics: wading drag, sprint lockout in waist-deep water, and buoyancy/swimming in deep rivers.
		double WaterZ = 0.0;
		const FVector Feet = GetBodyMotion().FeetLocation;
		const float DepthCm = (!GetVehicle() && (!Medical || !Medical->IsDeadAnywhere()))
			? ContactTerrain::GetWaterDepthAt(GetWorld(), Feet, &WaterZ) : 0.f;
		if (DepthCm > 8.f)
		{
			const float Wade01 = FMath::Clamp((DepthCm - 8.f) / 115.f, 0.f, 1.f);
			Move->Modifiers.WaterSpeedScale = FMath::Lerp(0.95f, 0.40f, Wade01);
			Move->Modifiers.bWaterSprintAllowed = DepthCm < 48.f;
			// Splash when plunging into water fast or wading.
			const double NowW = GetWorld()->GetTimeSeconds();
			if (GetNetMode() != NM_DedicatedServer && (PrevWaterDepthCm <= 12.f && -Move->Velocity.Z > 160.f))
			{
				if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld()))
				{
					Audio->PlayAt(ContactAudio::ESound::BulletImpact, FVector(Feet.X, Feet.Y, WaterZ), FMath::Clamp(-Move->Velocity.Z / 360.f, 0.55f, 1.35f), EContactSurface::ShallowWater, true);
				}
				Move->Velocity.Z *= 0.35f;   // cushion impact on water entry
				LastWaterSplashAt = NowW;
			}
			else if (GetNetMode() != NM_DedicatedServer && Move->Velocity.Size2D() > 75.f && (NowW - LastWaterSplashAt) > FMath::Lerp(0.55, 0.28, Wade01))
			{
				if (UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(GetWorld()))
				{
					Audio->PlayAt(ContactAudio::ESound::BulletImpact, FVector(Feet.X, Feet.Y, WaterZ), 0.35f + 0.35f * Wade01, EContactSurface::ShallowWater, false);
				}
				LastWaterSplashAt = NowW;
			}
			// Deep water: buoyancy keeps the chest/head bobbing near the surface with smooth swim damping.
			if (DepthCm > 118.f)
			{
				const float TargetFeetZ = static_cast<float>(WaterZ) - 134.f + FMath::Sin(static_cast<float>(NowW) * 2.4f) * 3.5f;
				const float SubmergeErr = TargetFeetZ - static_cast<float>(Feet.Z);
				const float BuoyancyAccel = FMath::Clamp(SubmergeErr * 18.f, -350.f, 1650.f);
				Move->Velocity.Z += (BuoyancyAccel + 980.f) * DeltaSeconds;
				Move->Velocity.Z *= FMath::Exp(-4.8f * DeltaSeconds);
				if (bPressedJump) { Move->Velocity.Z = FMath::Max(Move->Velocity.Z, 190.0); }
				if (Move->IsMovingOnGround()) { Move->SetMovementMode(MOVE_Falling); }
			}
			else
			{
				// Subtle water drag on vertical motion in shallow/waist-deep water.
				Move->Velocity.Z *= FMath::Exp(-1.6f * Wade01 * DeltaSeconds);
			}
		}
		else
		{
			Move->Modifiers.WaterSpeedScale = 1.f;
			Move->Modifiers.bWaterSprintAllowed = true;
		}
		PrevWaterDepthCm = DepthCm;
	}
	MuzzleFlash = FMath::Max(0.f, MuzzleFlash - DeltaSeconds * 25.f);
	if (MuzzleLight)
	{
		const bool bOn = MuzzleFlash > 0.02f && GetNetMode() != NM_DedicatedServer;
		if (bOn != MuzzleLight->IsVisible()) { MuzzleLight->SetVisibility(bOn); }
		if (bOn)
		{
			MuzzleLight->SetWorldLocation(GetMuzzleLocation());
			MuzzleLight->SetIntensity(25000.f * MuzzleFlash * MuzzleFlash);
		}
	}

	const bool bAlive = !Medical || !Medical->IsDeadAnywhere();
	if (!bAlive && SoldierBody && SoldierBody->IsBound() && !SoldierBody->IsRagdoll())
	{
		// Dead: the body goes limp where it stands, shoved by the round that did it and carrying the speed it had.
		const bool bHaveHit = Medical->RepLastHitEnergyQ > 0 && !Medical->RepLastHitDirection.IsNearlyZero();
		const float EnergyJ = Medical->RepLastHitEnergyQ * 16.f;
		const FVector Impulse = bHaveHit ? FVector(Medical->RepLastHitDirection) * EnergyJ : FVector::ZeroVector;   // cosmetic: about four times the round's momentum, in cm kg/s
		const FVector At = bHaveHit ? FVector(Medical->RepLastHitLocation) : GetActorLocation();
		SoldierBody->StartRagdoll(Impulse, At, GetVelocity());
	}
	UpdateRagdollState(bAlive);
	UpdateHitReaction(DeltaSeconds);
	// Soft-share the limp pelvis for remote observers (cosmetic). Never leash Chaos — spring vs sim freezes corpses stiff.
	if (SoldierBody && SoldierBody->IsRagdoll())
	{
		SoldierBody->ClearLeash();
		if (HasAuthority())
		{
			PelvisRepClock += DeltaSeconds;
			if (PelvisRepClock >= 0.2f)
			{
				PelvisRepClock = 0.f;
				RepPelvis = SoldierBody->GetBodyLocation();
			}
		}
	}
	if (!ActionPose.IsActive() && Carry) { Carry->BuildPose(ActionPose); }
	const bool bShowGun = bAlive && !ActionPose.IsActive();   // while vaulting or dragging both hands are busy: the rifle is out of the picture (not slung)
	bHasHeldItem = bShowGun;
	UpdateWeaponContact(bShowGun, DeltaSeconds);
	const FHandsFrame Frame = ComputeHands();
	HeldItemWorld = Frame.Rifle;
	if (LimpRifleAlpha > 0.f && LimpRifleAlpha < 1.f)
	{
		// Getting up, his arms aim for the usual hold; the weapon that is drawn follows the hand on its way there.
		const float Kept = LimpRifleAlpha;
		LimpRifleAlpha = 0.f;
		HeldItemWorld = ComputeHands().Rifle;
		LimpRifleAlpha = Kept;
	}
	HandsRead = Frame.Read;

	// The left hand: tracks the shotgun pump while cycling, or goes to the magazine while reloading/inspecting, or the radio.
	{
		const bool bRadio = Radio && Radio->bTransmitting && !InspectPlayer.IsPlaying() && !ReloadPlayer.IsPlaying();
		RadioHandAlpha = FMath::FInterpTo(RadioHandAlpha, bRadio ? 1.f : 0.f, DeltaSeconds, 8.f);
		const float PumpBack = (ShownVisual == 2 && IsValid(Visuals[ShownVisual].ActionPivot)) ? ActionBackCm(Frame) : 0.f;
		if (Visuals[ShownVisual].bValid)
		{
			HeldRightGripLocal = Visuals[ShownVisual].RightGrip;
			HeldLeftGripLocal = Visuals[ShownVisual].LeftGrip - FVector(PumpBack, 0.f, 0.f);
			// The visible mesh is built in the sidecar model frame. Seat the hands on those markers even if a visual snapshot drifted.
			FVector Main, Off;
			const FString& Slug = LoadedSlug[ShownVisual];
			if (MarkerLocal(Slug, TEXT("grip_main"), Main)) { HeldRightGripLocal = Main; }
			if (ShownVisual == 1)
			{
				// Support hand of a sidearm sits on the left side of that pistol's own grip.
				HeldLeftGripLocal = FVector(HeldRightGripLocal.X + 1.0f, HeldRightGripLocal.Y - 3.2f, HeldRightGripLocal.Z - 1.5f);
			}
			else if (MarkerLocal(Slug, TEXT("grip_offhand"), Off))
			{
				// Original support-hand placement: on the offhand marker's length, centred, and 3 cm below it.
				HeldLeftGripLocal = FVector(Off.X, 0.f, Off.Z - 3.f) - FVector(PumpBack, 0.f, 0.f);
			}
		}
		Visuals[ShownVisual].HoldClass = ShownVisual;
		if (Visuals[ShownVisual].bValid && !Visuals[ShownVisual].bHoldTried && Visuals[ShownVisual].Model.Meshes.Num() > 0)
		{
			Visuals[ShownVisual].bHoldTried = true;
			MeasureHoldSurfaces(Visuals[ShownVisual]);
			BuildHold(Visuals[ShownVisual], LoadedSlug[ShownVisual]);
		}
		if (ShownVisual != 1) { HeldLeftGripLocal.X -= Visuals[ShownVisual].LeftSlideCm; }
		ApplyHoldSeat(Visuals[ShownVisual], HeldRightGripLocal, HeldLeftGripLocal);
		const FVector Grip = HeldItemWorld.TransformPosition(HeldLeftGripLocal);
		// Magazine mesh: length along -Y (body about Y -12.9 to -0.2), width along X, flat faces at Z ±1.5.
		// The old seat aimed the fingers up the length, so they ran off the top and closed beside the magazine.
		// Seat the wrist off one flat face, halfway down the body, and send the fingers across the width so they wrap the far edge.
		FVector OnMagazine = Frame.Magazine.TransformPosition(FVector(-6.2f, -6.6f, 3.5f));
		FQuat OverrideFrame = Frame.Magazine.GetRotation();
		FVector OverrideFingerLocal(0.97f, -0.02f, -0.18f);
		FVector OverrideKnuckleLocal(0.f, -1.f, 0.f);
		if (ShownVisual == 2)
		{
			// A pump shotgun is loaded one shell at a time through the port under the receiver. The shared reload
			// clip carries a detached magazine down to the pouch, and following it left the support hand in mid-air.
			// Keep that hand at the loading port, on the left side and just below the receiver.
			const float PortX = FMath::Lerp(static_cast<float>(HeldRightGripLocal.X), static_cast<float>(HeldLeftGripLocal.X), 0.42f);
			// The wrist is left of the receiver and close under it, so the palm reaches the loading port.
			OnMagazine = HeldItemWorld.TransformPosition(FVector(PortX - 0.4f, -3.2f, static_cast<float>(HeldRightGripLocal.Z) - 0.6f));
			OverrideFrame = HeldItemWorld.GetRotation();
			// The fingers cross under the receiver toward the loading port and close around a shell.
			OverrideFingerLocal = FVector(0.12f, 0.92f, 0.36f);
			OverrideKnuckleLocal = FVector(-1.f, 0.f, 0.f);
		}
		LeftOverrideFingerWorld = OverrideFrame.RotateVector(OverrideFingerLocal.GetSafeNormal());
		LeftOverrideKnuckleWorld = OverrideFrame.RotateVector(OverrideKnuckleLocal.GetSafeNormal());
		const FContactBodyMotion& BM = GetBodyMotion();
		const FVector Shoulder = BM.FeetLocation + FQuat(FVector::UpVector, FMath::DegreesToRadians(BM.TorsoYaw)).RotateVector(FVector(12.f, -14.f, ContactStance::Sample(BM.StanceLevel).HipHeight + 46.f));
		FVector Target = FMath::Lerp(Grip, OnMagazine, FMath::Clamp(Frame.LeftOnMagazine, 0.f, 1.f));
		Target = FMath::Lerp(Target, Shoulder, RadioHandAlpha);
		bHasLeftHandOverride = bAlive && (Frame.LeftOnMagazine > 0.01f || RadioHandAlpha > 0.01f);
		bLeftHandHoldsMagazine = bAlive && Frame.LeftOnMagazine > 0.01f && RadioHandAlpha < 0.5f;
		LeftHandOverrideWorld = Target;

		// The fingers: what each hand is doing decides how its fingers close (thumb, index, middle, ring, pinky), and they get there over a
		// tenth of a second, not instantly. The firing hand wraps the pistol grip with its index finger off the trigger until it fires or aims.
		static const float Relaxed[5] = { 0.22f, 0.18f, 0.24f, 0.30f, 0.36f };
		float Want[2][5];
		for (int32 f = 0; f < 5; ++f) { Want[0][f] = Relaxed[f]; Want[1][f] = Relaxed[f]; }
		if (bAlive)
		{
			const bool bTrigger = bAiming || Kick > 0.1f;
			const float R[5] = { 0.80f, bTrigger ? 0.58f : 0.40f, 0.78f, 0.82f, 0.86f };
			const float Fore[5] = { 0.64f, 0.80f, 0.88f, 0.90f, 0.92f };
			const float Mag[5] = { 0.72f, 0.88f, 0.92f, 0.92f, 0.94f };
			const float Handset[5] = { 0.45f, 0.58f, 0.62f, 0.66f, 0.70f };
			const float OnMag = FMath::Clamp(Frame.LeftOnMagazine, 0.f, 1.f);
			for (int32 f = 0; f < 5; ++f)
			{
				Want[1][f] = R[f];
				const float Left = FMath::Lerp(Fore[f], Mag[f], OnMag);
				Want[0][f] = FMath::Lerp(Left, Handset[f], FMath::Clamp(RadioHandAlpha, 0.f, 1.f));
			}
		}
		static const float ForcedCurl = []() { float V = -1.f; FParse::Value(FCommandLine::Get(), TEXT("-ContactFist="), V); return V; }();   // development: every finger at one value, for screenshots
		if (ForcedCurl >= 0.f) { for (int32 h = 0; h < 2; ++h) { for (int32 f = 0; f < 5; ++f) { Want[h][f] = ForcedCurl; } } }
		for (int32 h = 0; h < 2; ++h) { for (int32 f = 0; f < 5; ++f) { HandCurl[h][f] = FMath::FInterpTo(HandCurl[h][f], Want[h][f], DeltaSeconds, 14.f); } }
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		if (RifleMesh)
		{
			RifleMesh->SetVisibility(bShowGun && !UsesImportedRifle() && ShownVisual == 0);
			RifleMesh->SetWorldTransform(Frame.Rifle);
		}
		if (RpgMesh)
		{
			const bool bRpgProc = ShownVisual == 3 && Visuals[3].Model.Meshes.Num() == 0;
			RpgMesh->SetVisibility(bShowGun && bRpgProc);
			if (bRpgProc) { RpgMesh->SetWorldTransform(Frame.Rifle); }
		}
		if (LauncherMesh)
		{
			const bool bLauncher = ShownKind == EContactWeapon::GrenadeLauncher;
			LauncherMesh->SetVisibility(bShowGun && bLauncher);
			if (bLauncher) { LauncherMesh->SetWorldTransform(Frame.Rifle); }
		}
		PoseBipodLegs();
		const FWeaponVisual& Held = Visuals[ShownVisual];
		if (Held.Anchor && (Held.Model.Meshes.Num() > 0 || ShownVisual == 3))
		{
			Held.Anchor->SetWorldTransform(Frame.Rifle);
			if (bShowGun != bRifleShown) { Held.Anchor->SetVisibility(bShowGun && Held.Model.Meshes.Num() > 0, true); bRifleShown = bShowGun; bMagShown = bShowGun; }
			if (IsValid(Held.ActionPivot)) { Held.ActionPivot->SetRelativeLocation(BoltRestRelative - FVector(ActionBackCm(Frame), 0.f, 0.f)); }
			if (IsValid(MagGeoPivot))
			{
				const FTransform InRifle = Frame.Magazine.GetRelativeTransform(Frame.Rifle);
				if (USceneComponent* MagParent = MagGeoPivot->GetAttachParent())
				{
					const FVector TargetWorld = Frame.Rifle.TransformPosition(InRifle.GetLocation());
					const FQuat TargetWorldQ = (Frame.Rifle.GetRotation() * InRifle.GetRotation()).GetNormalized();
					const FTransform ParentWorld = MagParent->GetComponentTransform();
					MagGeoPivot->SetRelativeLocationAndRotation(
						ParentWorld.InverseTransformPosition(TargetWorld),
						(ParentWorld.GetRotation().Inverse() * TargetWorldQ).GetNormalized());
				}
				else
				{
					MagGeoPivot->SetRelativeLocationAndRotation(InRifle.GetLocation() - MagPivotRel, InRifle.GetRotation());
				}
				const bool bShowMag = bShowGun && Frame.bMagazineVisible && (!Held.bMagHiddenAtRest || Frame.MagazineFree > 0.02f);
				if (bShowMag != bMagShown) { MagGeoPivot->SetVisibility(bShowMag, true); bMagShown = bShowMag; }
				static bool bLoggedMag = false;
				if (!bLoggedMag && FreezeClip != ContactWeaponAnim::EClip::None && GetWorld() && GetWorld()->GetTimeSeconds() > 3.0 && SoldierBody && SoldierBody->IsBound())
				{
					bLoggedMag = true;
					const FTransform MeshXf = MagGeoPivot->GetComponentTransform();
					const FVector MagLocal = HeldItemWorld.InverseTransformPosition(MeshXf.GetLocation());
					const FVector AxisX = HeldItemWorld.InverseTransformVectorNoScale(MeshXf.GetUnitAxis(EAxis::X));
					const FVector AxisY = HeldItemWorld.InverseTransformVectorNoScale(MeshXf.GetUnitAxis(EAxis::Y));
					const FVector AxisZ = HeldItemWorld.InverseTransformVectorNoScale(MeshXf.GetUnitAxis(EAxis::Z));
					const FVector FrameY = HeldItemWorld.InverseTransformVectorNoScale(Frame.Magazine.GetUnitAxis(EAxis::Y));
					UE_LOG(LogContact, Display, TEXT("CONTACT magazine freeze free %.2f left %.2f slide %.1f magLocal %s well %s meshX %s meshY %s meshZ %s frameY %s"),
						Frame.MagazineFree, Frame.LeftOnMagazine, Frame.MagazineDrawnCm, *MagLocal.ToCompactString(), *MagCentreLocal.ToCompactString(),
						*AxisX.ToCompactString(), *AxisY.ToCompactString(), *AxisZ.ToCompactString(), *FrameY.ToCompactString());
					auto MeshBone = [&](const TCHAR* Label, FName Bone)
					{
						const FVector P = MeshXf.InverseTransformPosition(SoldierBody->GetBoneLocation(Bone, EBoneSpaces::WorldSpace));
						UE_LOG(LogContact, Display, TEXT("CONTACT magazine bone %s %s"), Label, *P.ToCompactString());
					};
					MeshBone(TEXT("wrist"), TEXT("LeftHand"));
					MeshBone(TEXT("thumb"), ContactFingers::SoldierBone(0, 0, 2));
					MeshBone(TEXT("index"), ContactFingers::SoldierBone(0, 1, 2));
					MeshBone(TEXT("middle"), ContactFingers::SoldierBone(0, 2, 2));
					MeshBone(TEXT("ring"), ContactFingers::SoldierBone(0, 3, 2));
					MeshBone(TEXT("pinky"), ContactFingers::SoldierBone(0, 4, 2));
					TArray<USceneComponent*> MagKids;
					MagGeoPivot->GetChildrenComponents(false, MagKids);
					for (int32 Kid = 0; Kid < MagKids.Num(); ++Kid)
					{
						if (!MagKids[Kid]) { continue; }
						const FRotator Rel = MagKids[Kid]->GetRelativeRotation();
						UE_LOG(LogContact, Display, TEXT("CONTACT magazine kid %d rel rot P%.1f Y%.1f R%.1f"), Kid, Rel.Pitch, Rel.Yaw, Rel.Roll);
					}
				}
			}
			else
			{
				MagGeoPivot = nullptr;
			}
		}
		UpdateMagazineLabels(Frame.Magazine);
		static bool bLoggedHold = false;
		if (!bLoggedHold && SoldierBody && SoldierBody->IsBound() && GetWorld() && GetWorld()->GetTimeSeconds() > 8.0 && FParse::Param(FCommandLine::Get(), TEXT("ContactShotQuit")))
		{
			bLoggedHold = true;
			auto Tip = [&](int32 Side, int32 Finger)
			{
				return HeldItemWorld.InverseTransformPosition(SoldierBody->GetBoneLocation(ContactFingers::SoldierBone(Side, Finger, 2), EBoneSpaces::WorldSpace));
			};
			const FVector WristR = HeldItemWorld.InverseTransformPosition(SoldierBody->GetBoneLocation(TEXT("RightHand"), EBoneSpaces::WorldSpace));
			const FVector WristL = HeldItemWorld.InverseTransformPosition(SoldierBody->GetBoneLocation(TEXT("LeftHand"), EBoneSpaces::WorldSpace));
			UE_LOG(LogContact, Display, TEXT("CONTACT hold tips visual %d aim %.2f wristR %s wristL %s seatR %s seatL %s Rthumb %s Rindex %s Rmid %s Rpinky %s Lthumb %s Lindex %s Lmid %s Lpinky %s guardY %.2f..%.2f guardZ %.2f..%.2f gripX %.2f..%.2f gripZ %.2f..%.2f"),
				ShownVisual, AimAlpha, *WristR.ToCompactString(), *WristL.ToCompactString(), *HoldRightWristLocal.ToCompactString(), *HoldLeftWristLocal.ToCompactString(),
				*Tip(1, 0).ToCompactString(), *Tip(1, 1).ToCompactString(), *Tip(1, 2).ToCompactString(), *Tip(1, 4).ToCompactString(),
				*Tip(0, 0).ToCompactString(), *Tip(0, 1).ToCompactString(), *Tip(0, 2).ToCompactString(), *Tip(0, 4).ToCompactString(),
				HoldGuardLeft, HoldGuardRight, HoldGuardBottom, HoldGuardTop, HoldGripBack, HoldGripFront, HoldGripBottom, HoldGripTop);
		}
	}
}

void AContactSoldier::UpdateMagazineLabels(const FTransform& MagazineWorld)
{
	if (!MagRoundsLabel || !MagSpareLabel) { return; }
	FString Rounds, Spare;
	const bool bShow = IsLocallyControlled() && GetMagazineLabels(Rounds, Spare);
	if (MagRoundsLabel->IsVisible() != bShow) { MagRoundsLabel->SetVisibility(bShow); MagSpareLabel->SetVisibility(bShow); }
	if (!bShow) { return; }
	// Printed on the right side of the magazine, facing out (+Y of the magazine), and it goes wherever the magazine goes.
	const FQuat FaceRight = FRotator(0.f, 90.f, 0.f).Quaternion();
	MagRoundsLabel->SetWorldLocationAndRotation(MagazineWorld.TransformPosition(MagRoundsRel), (MagazineWorld.GetRotation() * FaceRight).GetNormalized());
	MagSpareLabel->SetWorldLocationAndRotation(MagazineWorld.TransformPosition(MagSpareRel), (MagazineWorld.GetRotation() * FaceRight).GetNormalized());
	if (Rounds != ShownRounds) { ShownRounds = Rounds; MagRoundsLabel->SetText(FText::FromString(Rounds)); }
	if (Spare != ShownSpare) { ShownSpare = Spare; MagSpareLabel->SetText(FText::FromString(Spare)); }
}

bool AContactSoldier::GetMagazineLabels(FString& OutRounds, FString& OutSpare) const
{
	OutRounds.Reset(); OutSpare.Reset();
	if (!CanReadMagazine()) { return false; }
	const int32 InMag = Weapon->GetRoundsInMagazine();
	const int32 Spare = Weapon->GetReserveRounds();
	const int32 SpareMags = FMath::DivideAndRoundUp(Spare, FMath::Max(1, Weapon->Spec.MagazineSize));
	OutRounds = FString::FromInt(InMag);
	OutSpare = Spare <= 0 ? FString(TEXT("NO MAGS")) : FString::Printf(TEXT("%d MAG%s"), SpareMags, SpareMags == 1 ? TEXT("") : TEXT("S"));
	return true;
}


void AContactSoldier::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AContactSoldier, bAiming, COND_SkipOwner);
	DOREPLIFETIME(AContactSoldier, bBipodDown);
	DOREPLIFETIME(AContactSoldier, FactionIndex);
	DOREPLIFETIME(AContactSoldier, RoleIndex);
	DOREPLIFETIME_CONDITION(AContactSoldier, bRepInspecting, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AContactSoldier, RepLeanQ, COND_SkipOwner);
	DOREPLIFETIME(AContactSoldier, RepVehicle);
	DOREPLIFETIME(AContactSoldier, RepLimpSerial);
	DOREPLIFETIME(AContactSoldier, RepLimpTenths);
	DOREPLIFETIME(AContactSoldier, RepPelvis);
	DOREPLIFETIME(AContactSoldier, FragCount);
	DOREPLIFETIME(AContactSoldier, SmokeCount);
	DOREPLIFETIME(AContactSoldier, FlashCount);
	DOREPLIFETIME(AContactSoldier, SelectedGrenade);
}

// ---------------------------------------------------------------------------------------------------------------------
// Incapacitation, ragdoll and flinch
// ---------------------------------------------------------------------------------------------------------------------

bool AContactSoldier::IsLimp() const
{
	return GetWorld() && LimpUntil > GetWorld()->GetTimeSeconds();
}

bool AContactSoldier::IsIncapacitated() const
{
	return IsLimp() || (Medical && (Medical->IsDeadAnywhere() || Medical->IsUnconsciousAnywhere()));
}

bool AContactSoldier::CanUseWeapon() const
{
	if (IsIncapacitated() || GetDownLevel() > 1.2f || IsMantling() || (Carry && Carry->IsCarrying()) || (Treat && Treat->IsTreating()) || (Build && Build->bBuilding)) { return false; }
	if (const AContactVehicle* V = GetVehicle())
	{
		return V->CanFireFromSeat(V->FindSeatOf(this));   // out of a helicopter's door, yes; out of a truck's cab, no
	}
	return true;
}

void AContactSoldier::GoLimp(float Seconds, const FVector& LaunchVelocity)
{
	if (!HasAuthority() || Seconds <= 0.f || !GetWorld()) { return; }
	LimpUntil = GetWorld()->GetTimeSeconds() + Seconds;
	RepLimpTenths = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Seconds * 10.f), 1, 255));
	++RepLimpSerial;
	SeenLimpSerial = RepLimpSerial;
	if (Carry) { Carry->Drop(); }
	SetAiming(false);
	if (!LaunchVelocity.IsNearlyZero()) { LaunchCharacter(LaunchVelocity, true, true); }
}

void AContactSoldier::OnRep_Limp()
{
	if (RepLimpSerial == SeenLimpSerial || !GetWorld()) { return; }
	SeenLimpSerial = RepLimpSerial;
	LimpUntil = GetWorld()->GetTimeSeconds() + RepLimpTenths * 0.1;
}

void AContactSoldier::UpdateRagdollState(bool bAlive)
{
	UContactSoldierBodyComponent* B = SoldierBody;
	if (!B || !B->IsBound()) { return; }
	const bool bUncon = Medical && Medical->IsUnconsciousAnywhere();
	const bool bWantLimp = bAlive && (bUncon || IsLimp());
	if (bWantLimp && !B->IsRagdoll())
	{
		// Out cold (or thrown): the body goes limp where it stands, shoved by the round that did it, carrying the speed it had.
		FVector Impulse = FVector::ZeroVector;
		FVector At = GetActorLocation();
		if (Medical && Medical->RepLastHitEnergyQ > 0 && !Medical->RepLastHitDirection.IsNearlyZero())
		{
			Impulse = FVector(Medical->RepLastHitDirection) * (Medical->RepLastHitEnergyQ * 16.f * 0.4f);
			At = FVector(Medical->RepLastHitLocation);
		}
		// Losing his balance he is awake: his muscles let go of him gradually, and the round pushed him when it hit.
		const FTransform Hand(B->GetBoneQuaternion(TEXT("RightHand")), B->GetBoneLocation(TEXT("RightHand")));
		RifleInHand = FTransform(HeldItemWorld.GetRotation(), HeldItemWorld.GetLocation()).GetRelativeTransform(Hand);
		bStaggerFall = Balance.IsActive() && !bUncon;
		B->StartRagdoll(Impulse, At, GetVelocity(), bStaggerFall ? 1.f : 0.f);
		bTempRagdoll = B->IsRagdoll();
	}
	else if (!bWantLimp && bAlive && bTempRagdoll && B->IsRagdoll())
	{
		// Awake (or the throw is over): the body goes back to the capsule and gets up on the animation, from where and how it is lying.
		if (bStaggerFall && HasAuthority())
		{
			const FVector Off = B->GetBodyLocation() - GetActorLocation();
			AddActorWorldOffset(FVector(Off.X, Off.Y, 0.0).GetClampedToMaxSize(200.0), true);
		}
		B->StopRagdoll(0.85f);
		bTempRagdoll = false;
	}
	const bool bLyingLimp = bAlive && bTempRagdoll && B->IsRagdoll();
	DownTarget = bLyingLimp ? B->GetRiseStance(FRotator(0.f, GetActorRotation().Yaw, 0.f).Vector()) : 0.f;
	if (bLyingLimp || (bAlive && LimpRifleAlpha > 0.f))
	{
		LimpRifle = RifleInHand * FTransform(B->GetBoneQuaternion(TEXT("RightHand")), B->GetBoneLocation(TEXT("RightHand")));
	}
	LimpRifleAlpha = bLyingLimp ? 1.f : (bAlive ? FMath::Max(0.f, LimpRifleAlpha - GetWorld()->GetDeltaSeconds() / 1.f) : 0.f);
	if (B->IsRagdoll())
	{
		B->ClearLeash();
		if (!bAlive)
		{
			if (UCapsuleComponent* Cap = GetCapsuleComponent())
			{
				Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			if (UCharacterMovementComponent* Move = GetCharacterMovement())
			{
				Move->StopMovementImmediately();
				Move->DisableMovement();
			}
		}
	}
}

void AContactSoldier::OnRep_Pelvis()
{
	// Soft leash is applied in Tick while ragdolled; nothing to do here beyond receiving the value.
}

void AContactSoldier::UpdateHitReaction(float DeltaSeconds)
{
	if (!Medical) { return; }
	const bool bDown = Medical->IsDeadAnywhere() || Medical->IsUnconsciousAnywhere();
	if (!bHitSerialInit)
	{
		SeenHitSerial = Medical->RepHitSerial;
		bHitSerialInit = true;
	}
	else if (Medical->RepHitSerial != SeenHitSerial)
	{
		SeenHitSerial = Medical->RepHitSerial;
		const FVector At = FVector(Medical->RepLastHitLocation);
		const FVector Dir = FVector(Medical->RepLastHitDirection).GetSafeNormal();
		const float Energy = Medical->RepLastHitEnergyQ * 16.f;
		const uint8 RegQ = Medical->RepLastHitRegion;
		if (bDown)
		{
			// Corpse / unconscious: shove the ragdoll and share the same feedback path as TEST dummies.
			if (SoldierBody && SoldierBody->IsRagdoll() && !Dir.IsNearlyZero())
			{
				SoldierBody->PushRagdoll(Dir * Energy, At);
			}
			ContactHitFeedback::PlayCorpseImpact(GetWorld(), this, At, Dir, Energy, RegQ);
		}
		else
		{
			const FVector L = FRotator(0.f, GetActorRotation().Yaw, 0.f).UnrotateVector(Dir);
			HitReaction.Age = 0.f;
			HitReaction.StrengthDeg = FContactHitReaction::StrengthFromEnergy(Energy);
			HitReaction.PushHip = FVector2D(L.X, L.Y).GetSafeNormal();
			HitReaction.Region = RegQ;
			const EContactBodyRegion Reg = static_cast<EContactBodyRegion>(RegQ);
			const TCHAR* Tag = TEXT("Torso");
			bool bGargle = false;
			ContactHitFeedback::ResolveRegionTag(this, At, RegQ, Tag, bGargle);
			// Still alive and awake, so it was not a killing shot, wherever it landed (a helmet can stop one too).
			if (Energy > 350.f && !GetVehicle())
			{
				UContactMovementComponent* Move = GetContactMovement();
				if (Move && Move->IsMovingOnGround() && !IsLimp())
				{
					// On his feet he fights to stay there, and goes down all the same; kneeling or lying down there is nothing to fall from and he only flinches.
					if (Move->StanceLevel <= 1.5f)
					{
						FContactBalanceHit Round;
						Round.Location = At;
						Round.Direction = Dir;
						Round.EnergyJ = Energy;
						Round.Region = RegQ;
						Balance.Push(Round, FContactBalanceContext::For(*this, Move->StanceLevel));
						if (HasAuthority())
						{
							if (Carry) { Carry->Drop(); }
							SetAiming(false);
							Move->AddImpulse(Dir.GetSafeNormal2D() * (FContactBalance::ShoveFromEnergy(Energy) * FContactBalance::TravelShare), true);
						}
					}
				}
				else if (HasAuthority() && !IsLimp() && Reg != EContactBodyRegion::Head)
				{
					// Hit in the air or halfway over a wall: there is nothing under his feet to catch himself with.
					GoLimp(IsLimb(Reg) ? 0.85f : 1.15f, Dir * FMath::Clamp(Energy * 0.04f, 60.f, 220.f));
				}
			}
			(void)bGargle;
			ContactHitFeedback::PlayImpact(GetWorld(), this, At, Dir, Energy, RegQ, true);
			if (IsLocallyControlled())
			{
				ContactFeedback::PushDamage(-Dir, ContactFeedback::SeverityFromEnergy(Energy));
			}
			NotifyUnderFire(ContactFeedback::SeverityFromEnergy(Energy), true);
		}
	}
	HitReaction.Age = bDown ? 99.f : HitReaction.Age + DeltaSeconds;
	if (Balance.IsActive())
	{
		if (SoldierBody) { SoldierBody->TrackMotion(); }
		const bool bCanRagdoll = SoldierBody && SoldierBody->IsBound();
		if (bDown || IsLimp())
		{
			// The ragdoll has him now. It starts from the pose he is in, so the pose is kept until it has.
			if (!bCanRagdoll || SoldierBody->IsRagdoll()) { Balance.Reset(); }
		}
		else if (HasAuthority() && (Balance.HasLostBalance() || (GetContactMovement() && !GetContactMovement()->IsMovingOnGround())))
		{
			// He could not hold it (or stumbled off an edge): he goes down, still awake, the way he was being pushed.
			GoLimp(DownSeconds, Balance.GetFallDirection() * FMath::Clamp(static_cast<float>(Balance.GetShove().Size()) * 0.7f, 70.f, 220.f));
		}
	}
	// Ongoing drip + puddle on every machine (RepBleedQ), not only where the full medical model lives.
	const float Bleed01 = Medical->GetBleed01Anywhere();
	if (!IsNetMode(NM_DedicatedServer) && Bleed01 > 0.05f)
	{
		if (UContactFxSubsystem* Fx = UContactFxSubsystem::Get(GetWorld()))
		{
			const FVector BodyAt = (SoldierBody && SoldierBody->IsRagdoll())
				? SoldierBody->GetBodyLocation()
				: GetActorLocation() + FVector(0.f, 0.f, 18.f);
			// Visible falling droplets in the air + continuous blood line on the ground (breaks into splatters if moving very fast).
			Fx->BloodDrip(BodyAt, Bleed01 * 0.7f, DeltaSeconds);
			if (UContactDamageSubsystem* Dmg = UContactDamageSubsystem::Get(GetWorld()))
			{
				const float SpeedCmS = static_cast<float>(GetVelocity().Size2D());
				Dmg->BloodTrail(GetUniqueID(), BodyAt, SpeedCmS, Bleed01, DeltaSeconds);
			}
		}
	}
}

void AContactSoldier::SetAiming(bool bWantAim)
{
	if (bWantAim == bAiming) { return; }
	if (bWantAim && Medical && !Medical->GetModel().IsConscious()) { return; }
	bAiming = bWantAim;
	if (!HasAuthority()) { ServerSetAiming(bWantAim); }
}

void AContactSoldier::ServerSetAiming_Implementation(bool bWantAim) { bAiming = bWantAim; }

// -------------------------------------------------------------------------------------------------------------------- the bipod
void AContactSoldier::ToggleBipod()
{
	if (!IsLocallyControlled()) { return; }
	if (HasAuthority()) { ServerToggleBipod_Implementation(); } else { ServerToggleBipod(); }
}

void AContactSoldier::ServerToggleBipod_Implementation()
{
	if (bBipodDown) { bBipodDown = false; return; }
	FString Why;
	if (!CanRestBipod(&Why)) { ClientNotice(Why); return; }
	bBipodDown = true;
	BipodYaw = static_cast<float>(GetBaseAimRotation().Yaw);
	BipodStance = GetCurrentStanceLevel();
	BipodAt = GetActorLocation();
}

bool AContactSoldier::CanRestBipod(FString* OutWhy) const
{
	auto Refuse = [OutWhy](const TCHAR* Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	if (!Weapon || !ContactWeapons::HasBipod(Weapon->GetActiveKind())) { return Refuse(TEXT("This weapon has no bipod")); }
	if (!CanUseWeapon() || GetVehicle()) { return Refuse(TEXT("You cannot set a bipod down now")); }
	if (GetVelocity().Size2D() > 40.0) { return Refuse(TEXT("Stop moving to set the bipod down")); }
	if (GetCurrentStanceLevel() > 2.5f) { return true; }   // lying down: the ground is right there

	// Otherwise it needs something flat at chest height just ahead: a wall, sandbags, a window sill, a bonnet.
	const FVector Ahead = FRotator(0.f, static_cast<float>(GetBaseAimRotation().Yaw), 0.f).Vector();
	const FVector Eye = GetActorLocation() + FVector(0, 0, GetCurrentStanceLevel() < 0.5f ? 55.f : 25.f);
	for (const float Reach : { 45.f, 62.f, 80.f })
	{
		FHitResult Hit;
		const FVector Over = Eye + Ahead * Reach;
		if (GetWorld()->LineTraceSingleByChannel(Hit, Over, Over - FVector(0, 0, 60.f), ECC_Visibility, ContactParams()) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.7f) { return true; }
	}
	return Refuse(TEXT("Lie down, or find something to rest the bipod on"));
}

void AContactSoldier::UpdateBipod(float DeltaSeconds)
{
	if (HasAuthority() && bBipodDown)
	{
		// It holds the gun in one place: walking off, changing stance or turning well away picks it up.
		const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(BipodYaw, static_cast<float>(GetBaseAimRotation().Yaw)));
		if (!Weapon || !ContactWeapons::HasBipod(Weapon->GetActiveKind()) || !CanUseWeapon() || GetVehicle() || Turned > BipodArcDeg
			|| FMath::Abs(GetCurrentStanceLevel() - BipodStance) > 0.3f || FVector::DistSquared2D(GetActorLocation(), BipodAt) > FMath::Square(25.0))
		{
			bBipodDown = false;
		}
	}
	BipodAlpha = FMath::FInterpConstantTo(BipodAlpha, bBipodDown ? 1.f : 0.f, DeltaSeconds, 2.5f);
}

void AContactSoldier::PoseBipodLegs()
{
	const FWeaponVisual& Held = Visuals[ShownVisual];
	const FString& Slug = LoadedSlug[ShownVisual];
	// The hands are fitted to the gun as it is carried, so the legs stay folded until that has been measured.
	if (BipodSlug != Slug && Held.bHoldTried && Held.Model.Meshes.Num() > 0)
	{
		BipodSlug = Slug;
		BipodLegs = nullptr;
		const FContactModelDef& Def = ContactAssets::GetDef(Slug);
		for (const FContactModelNode& N : Def.Nodes)
		{
			if (!N.Name.ToString().EndsWith(TEXT("_Bipod"))) { continue; }
			FBox Legs(ForceInit);
			for (const FContactModelNode& Part : Def.Nodes)
			{
				bool bPart = false;
				const FContactModelNode* Up = &Part;
				for (int32 Depth = 0; Up && Depth < 16 && !bPart; ++Depth) { bPart = Up->Name == N.Name; Up = Up->Parent.IsNone() ? nullptr : Def.Find(Up->Parent); }
				if (bPart && !Part.Mesh.IsNone()) { Legs += Part.BoundsMinCm; Legs += Part.BoundsMaxCm; }
			}
			USceneComponent* Hinge = Held.Model.Pivot(N.Name);
			if (!Hinge || !Legs.IsValid) { break; }
			// The models carry their legs folded forward or back along the barrel. Swing them from wherever they point to straight down.
			const FVector Along = Legs.GetCenter() - N.PivotCm;
			const float Points = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Along.Z, Along.X)));
			BipodLegs = Hinge;
			BipodFolded = Hinge->GetRelativeRotation();
			BipodStanding = FRotator(FRotator::NormalizeAxis(-90.f - Points), 0.f, 0.f);
			break;
		}
	}
	if (BipodSlug == Slug && BipodLegs.IsValid())
	{
		const float Swing = FMath::SmoothStep(0.f, 1.f, BipodAlpha);
		const float From = static_cast<float>(BipodFolded.Pitch), Turn = FMath::FindDeltaAngleDegrees(From, static_cast<float>(BipodStanding.Pitch));
		BipodLegs->SetRelativeRotation(Swing <= 0.f ? BipodFolded : FRotator(From + Turn * Swing, 0.f, 0.f));
	}
}

void AContactSoldier::AddPanic(float Amount)
{
	if (!IsPlayerControlled() || Amount <= 0.f || IsIncapacitated()) { return; }
	Panic = FMath::Clamp(Panic + Amount, 0.f, 1.f);
}

float AContactSoldier::GetPanicSpreadDeg() const
{
	if (!IsPlayerControlled()) { return 0.f; }
	// Calm shots stay on the weapon's grouping. As panic builds, rounds leave in a widening cone and land all around the aim point.
	return 12.f * Panic * Panic + 2.f * Panic;
}

void AContactSoldier::NotifyUnderFire(float Strength, bool bStruck)
{
	if (!IsPlayerControlled() || IsIncapacitated()) { return; }
	Strength = FMath::Clamp(Strength, 0.f, 1.f);
	AddPanic(bStruck ? 0.35f + 0.25f * Strength : 0.12f + 0.25f * Strength);

	if (IsLocallyControlled())
	{
		// The flinch jerks the view sharply away and then lets it settle.
		const float Jerk = (bStruck ? 4.5f : 2.4f) * (0.55f + 0.45f * Strength);
		FlinchPitchVel += Jerk * FMath::FRandRange(0.6f, 1.3f) * 54.f;
		FlinchYawVel += Jerk * FMath::FRandRange(-1.f, 1.f) * 54.f;
	}

	// A startled hop. Only the server moves the body, and not again until the last hop has landed.
	if (HasAuthority() && HopCooldown <= 0.f && !IsLimp() && !Balance.IsActive() && GetCharacterMovement() && GetCharacterMovement()->IsMovingOnGround())
	{
		const float Hop = (bStruck ? 230.f : 150.f) * (0.7f + 0.3f * Strength);
		const FVector Side = GetActorRightVector() * FMath::FRandRange(-45.f, 45.f) * Strength;
		LaunchCharacter(FVector(Side.X, Side.Y, Hop), false, true);
		HopCooldown = 0.7f;
	}
}

void AContactSoldier::UpdatePanic(float DeltaSeconds)
{
	HopCooldown = FMath::Max(0.f, HopCooldown - DeltaSeconds);
	PanicTime += DeltaSeconds;
	Panic = FMath::Max(0.f, Panic - DeltaSeconds * 0.12f);

	if (!IsLocallyControlled() || !Controller) { return; }

	// Panic makes the aim wander: it keeps lurching to a new spot, and the weapon follows the view.
	PanicWanderClock -= DeltaSeconds;
	if (PanicWanderClock <= 0.f)
	{
		PanicWanderClock = FMath::FRandRange(0.12f, 0.32f);
		const float Reach = 7.f * Panic;
		PanicWanderTargetPitch = FMath::FRandRange(-Reach, Reach);
		PanicWanderTargetYaw = FMath::FRandRange(-Reach, Reach);
	}
	const float Follow = 1.f - FMath::Exp(-DeltaSeconds * 9.f);
	if (Panic <= 0.001f)
	{
		PanicWanderTargetPitch = 0.f;
		PanicWanderTargetYaw = 0.f;
	}
	PanicWanderPitch = FMath::Lerp(PanicWanderPitch, PanicWanderTargetPitch, Follow);
	PanicWanderYaw = FMath::Lerp(PanicWanderYaw, PanicWanderTargetYaw, Follow);

	// The flinch is a spring that snaps and returns.
	constexpr float Omega = 20.f;
	const float Damping = 2.f * Omega * 0.7f;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaSeconds / 0.004f), 1, 32);
	const float H = DeltaSeconds / Steps;
	for (int32 i = 0; i < Steps; ++i)
	{
		FlinchPitchVel += (-Omega * Omega * FlinchPitch - Damping * FlinchPitchVel) * H;
		FlinchYawVel += (-Omega * Omega * FlinchYaw - Damping * FlinchYawVel) * H;
		FlinchPitch += FlinchPitchVel * H;
		FlinchYaw += FlinchYawVel * H;
	}

	const float WantPitch = PanicWanderPitch + FlinchPitch;
	const float WantYaw = PanicWanderYaw + FlinchYaw;
	const float DeltaPitch = WantPitch - PanicViewPitch;
	const float DeltaYaw = WantYaw - PanicViewYaw;
	PanicViewPitch = WantPitch;
	PanicViewYaw = WantYaw;
	if (FMath::IsNearlyZero(DeltaPitch, 0.0001f) && FMath::IsNearlyZero(DeltaYaw, 0.0001f)) { return; }
	FRotator R = Controller->GetControlRotation();
	R.Pitch = FRotator::NormalizeAxis(R.Pitch) + DeltaPitch;
	R.Yaw = FRotator::NormalizeAxis(R.Yaw + DeltaYaw);
	if (const APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (PC->PlayerCameraManager) { R.Pitch = FMath::Clamp(R.Pitch, PC->PlayerCameraManager->ViewPitchMin, PC->PlayerCameraManager->ViewPitchMax); }
	}
	Controller->SetControlRotation(R);
}

float AContactSoldier::GetSpreadMultiplier() const
{
	// Shouldered and still: the weapon's rated grouping. From the hip: about 5x as wide. Moving adds more.
	const float Stance = FMath::Lerp(5.f, 1.f, AimAlpha);
	const float Speed = static_cast<float>(GetVelocity().Size2D());
	const float Handling = ContactHandling::SpreadScale(Breath, GetBodyMotion().Fatigue);   // a held breath tightens it; tired, panting hands loosen it
	return FMath::Lerp(1.f, 0.6f, BipodAlpha) * Handling * Stance * (1.f + FMath::Clamp(Speed / 350.f, 0.f, 1.f) * FMath::Lerp(1.2f, 0.6f, AimAlpha));
}

void AContactSoldier::SetHoldBreath(bool bHold)
{
	if (bWantHoldBreath == bHold) { return; }
	bWantHoldBreath = bHold;
	if (!HasAuthority()) { ServerSetHoldBreath(bHold); }
}

void AContactSoldier::ServerSetHoldBreath_Implementation(bool bHold) { bWantHoldBreath = bHold; }
void AContactSoldier::ClientNotice_Implementation(const FString& Text) { if (GetNetMode() != NM_DedicatedServer) { ContactFeedback::PushNotice(Text); } }
void AContactSoldier::ServerSetLean_Implementation(int8 Q) { RepLeanQ = FMath::Clamp<int8>(Q, -100, 100); }

int32 AContactSoldier::GetGrenadeCount(EContactGrenadeKind Kind) const
{
	switch (Kind)
	{
	case EContactGrenadeKind::Frag: return FragCount;
	case EContactGrenadeKind::Smoke: return SmokeCount;
	case EContactGrenadeKind::Flash: return FlashCount;
	default: return 0;
	}
}

void AContactSoldier::GiveGrenades(int32 Frag, int32 Smoke, int32 Flash)
{
	if (!HasAuthority()) { return; }
	FragCount = static_cast<uint8>(FMath::Clamp(Frag, 0, 9));
	SmokeCount = static_cast<uint8>(FMath::Clamp(Smoke, 0, 9));
	FlashCount = static_cast<uint8>(FMath::Clamp(Flash, 0, 9));
	SelectedGrenade = 0;
}

void AContactSoldier::CycleGrenade()
{
	if (!IsLocallyControlled()) { return; }
	if (HasAuthority()) { ServerCycleGrenade_Implementation(); }
	else { ServerCycleGrenade(); }
}

void AContactSoldier::ServerCycleGrenade_Implementation()
{
	for (int32 Step = 1; Step <= 3; ++Step)
	{
		const uint8 Next = static_cast<uint8>((SelectedGrenade + Step) % 3);
		if (GetGrenadeCount(static_cast<EContactGrenadeKind>(Next)) > 0)
		{
			SelectedGrenade = Next;
			const TCHAR* Name = Next == 0 ? TEXT("Frag") : Next == 1 ? TEXT("Smoke") : TEXT("Flash");
			ClientNotice(FString::Printf(TEXT("%s grenade (%d)"), Name, GetGrenadeCount(static_cast<EContactGrenadeKind>(Next))));
			return;
		}
	}
}

void AContactSoldier::ThrowGrenade()
{
	if (!IsLocallyControlled() || IsIncapacitated() || !CanUseWeapon()) { return; }
	const EContactGrenadeKind Kind = GetSelectedGrenade();
	if (GetGrenadeCount(Kind) <= 0)
	{
		CycleGrenade();
		if (GetGrenadeCount(GetSelectedGrenade()) <= 0) { ClientNotice(TEXT("No grenades")); return; }
	}
	FVector Start = GetActorLocation() + FVector(0.f, 0.f, 55.f);
	FVector Dir = GetBaseAimRotation().Vector();
	if (ChestCamera)
	{
		Start = ChestCamera->GetComponentLocation() + ChestCamera->GetForwardVector() * 25.f;
		Dir = ChestCamera->GetForwardVector();
	}
	{
		// Close to a wall it leaves the hand on this side of it.
		const FVector Body(GetActorLocation().X, GetActorLocation().Y, Start.Z);
		FHitResult Wall;
		if (GetWorld()->SweepSingleByChannel(Wall, Body, Start, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(5.f), ContactParams())) { Start = Wall.bStartPenetrating ? Body : FVector(Wall.Location); }
	}
	const FVector Vel = Dir * 1750.f + FVector(0.f, 0.f, 280.f) + GetVelocity() * 0.35f;
	if (HasAuthority()) { ServerThrowGrenade_Implementation(static_cast<uint8>(Kind), Start, Vel); }
	else { ServerThrowGrenade(static_cast<uint8>(Kind), Start, Vel); }
}

void AContactSoldier::ServerThrowGrenade_Implementation(uint8 KindQ, FVector_NetQuantize Start, FVector_NetQuantize Velocity)
{
	if (IsIncapacitated()) { return; }
	const EContactGrenadeKind Kind = static_cast<EContactGrenadeKind>(FMath::Clamp<uint8>(KindQ, 0, 2));
	uint8* Count = Kind == EContactGrenadeKind::Frag ? &FragCount : Kind == EContactGrenadeKind::Smoke ? &SmokeCount : &FlashCount;
	if (*Count == 0) { return; }
	--(*Count);
	SelectedGrenade = static_cast<uint8>(Kind);
	AContactGrenade::Throw(GetWorld(), this, Kind, FVector(Start), FVector(Velocity), Kind == EContactGrenadeKind::Smoke ? 1.4f : 3.2f);
}

// -------------------------------------------------------------------------------------------------------------------- inspect
void AContactSoldier::StartInspect()
{
	if (bInspecting) { CancelInspect(); return; }   // pressing the key again puts the rifle back
	if (bAiming || !Weapon || ReloadPlayer.IsPlaying()) { return; }
	BeginInspectLocal();
	if (HasAuthority()) { bRepInspecting = true; } else if (IsLocallyControlled()) { ServerSetInspecting(true); }
}

void AContactSoldier::BeginInspectLocal()
{
	if (bInspecting) { return; }
	bInspecting = true;
	InspectPlayer.Start(ContactWeaponAnim::EClip::Inspect, InspectSeconds);
}

void AContactSoldier::CancelInspect()
{
	if (!bInspecting) { return; }
	bInspecting = false;
	InspectPlayer.Cancel();   // the magazine slides back and the rifle comes back to the carry in a fraction of a second
	if (HasAuthority()) { bRepInspecting = false; }
	else if (IsLocallyControlled()) { ServerSetInspecting(false); }
}

void AContactSoldier::ServerSetInspecting_Implementation(bool bOn)
{
	if (bOn) { BeginInspectLocal(); }
	else if (bInspecting) { bInspecting = false; InspectPlayer.Cancel(); }
	bRepInspecting = bOn;
}

void AContactSoldier::OnRep_Inspecting()
{
	if (IsLocallyControlled()) { return; }   // the owner's own state is the truth
	if (bRepInspecting) { BeginInspectLocal(); }
	else if (bInspecting) { bInspecting = false; InspectPlayer.Cancel(); }
}

void AContactSoldier::NotifyReloadStarted(float Seconds, bool bFromEmpty)
{
	CancelInspect();
	ReloadPlayer.Start(ContactWeaponAnim::EClip::Reload, Seconds, bFromEmpty);
}

FString AContactSoldier::GetInspectReadout() const
{
	// The numbers are only readable while the magazine is turned toward the eye.
	if (!CanReadMagazine()) { return FString(); }
	const int32 InMag = Weapon->GetRoundsInMagazine();
	const int32 Spare = Weapon->GetReserveRounds();
	const int32 MagSize = FMath::Max(1, Weapon->Spec.MagazineSize);
	const int32 SpareMags = FMath::DivideAndRoundUp(Spare, MagSize);
	FString Mag = InMag <= 0 ? FString(TEXT("Magazine empty")) : FString::Printf(TEXT("%d round%s in the magazine"), InMag, InMag == 1 ? TEXT("") : TEXT("s"));
	FString Pouches = Spare <= 0 ? FString(TEXT("no spare magazines")) : FString::Printf(TEXT("%d spare magazine%s"), SpareMags, SpareMags == 1 ? TEXT("") : TEXT("s"));
	return Mag + TEXT(", ") + Pouches;
}

// -------------------------------------------------------------------------------------------------------------------- faction
void AContactSoldier::SetRole(EContactRole NewRole)
{
	if (!HasAuthority()) { return; }
	RoleIndex = static_cast<uint8>(NewRole);
	ContactRoles::ApplyKit(this, NewRole);
}

void AContactSoldier::OnRep_Role() { ContactRoles::ApplyKit(this, GetRole()); }

void AContactSoldier::SetFaction(int32 Index)
{
	const uint8 Clean = static_cast<uint8>(ContactFactions::Sanitise(Index));
	if (HasAuthority()) { FactionIndex = Clean; }
	ApplyFaction();
}

void AContactSoldier::OnRep_Faction() { ApplyFaction(); }

void AContactSoldier::ApplyFaction()
{
	if (GetNetMode() == NM_DedicatedServer) { return; }
	const FContactFaction& F = GetFaction();
	ContactFactions::ApplyUniform(GetMesh(), F);
	if (SoldierBody && SoldierBody->IsBound()) { SoldierBody->SetUniformTint(F.Uniform); }
	ApplyFactionKit(F, WornGear, FlagStripes);
}

void AContactSoldier::ApplyFactionKit(const FContactFaction& F, const TArray<TObjectPtr<UProceduralMeshComponent>>& WornGear, const TArray<TObjectPtr<UProceduralMeshComponent>>& FlagStripes)
{
	auto TintComponent = [](UProceduralMeshComponent* C, const FLinearColor& Fabric)
	{
		if (!C) { return; }
		for (int32 i = 0; i < C->GetNumMaterials(); ++i)
		{
			UMaterialInterface* M = C->GetMaterial(i);
			if (!M || !M->GetName().Contains(TEXT("Fabric"))) { continue; }
			UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(M);
			if (!D) { D = UMaterialInstanceDynamic::Create(M, C); C->SetMaterial(i, D); }
			D->SetVectorParameterValue(TEXT("Tint"), Fabric);
		}
	};
	for (UProceduralMeshComponent* G : WornGear) { if (G) { TintComponent(G, G->GetName() == TEXT("Helmet") ? F.Helmet : F.Vest); } }
	// The flag patch: three bands, 7 cm x 4.5 cm, on the right of the chest plate.
	for (int32 i = 0; i < FlagStripes.Num(); ++i)
	{
		UProceduralMeshComponent* S = FlagStripes[i];
		if (!S) { continue; }
		const float Step = i - 1.f;   // -1, 0, +1
		// The real soldier's chest stands further out than the code-built carrier the patch was sized for (its carrier component is hidden then).
		const bool bRealBody = WornGear.IsValidIndex(1) && WornGear[1] && !WornGear[1]->IsVisible();
		const float Out = bRealBody ? 19.5f : 13.9f, Side = bRealBody ? 9.5f : 11.5f, Up = bRealBody ? 13.f : 6.f;
		if (F.bFlagVertical) { S->SetRelativeLocation(FVector(Out, Side + Step * 2.33f, Up)); S->SetRelativeScale3D(FVector(1.f, 1.17f, 2.25f)); }
		else { S->SetRelativeLocation(FVector(Out, Side, Up - Step * 1.5f)); S->SetRelativeScale3D(FVector(1.f, 3.5f, 0.75f)); }
		TintComponent(S, F.Flag[i]);
	}
}