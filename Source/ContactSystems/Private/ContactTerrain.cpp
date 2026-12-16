// CONTACT - ContactSystems: materials and terrain streaming

#include "ContactTerrain.h"
#include "ContactProcTex.h"
#include "ContactSurface.h"
#include "ContactMapScenery.h"
#include "ContactLog.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerStart.h"
#include "ContactVehicle.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Engine/CollisionProfile.h"

namespace ContactMaterials
{
	UMaterialInterface* ForSurface(EContactSurface Surface)
	{
		const TCHAR* Name = TEXT("Grass");
		switch (Surface)
		{
		case EContactSurface::Concrete: Name = TEXT("Concrete"); break;
		case EContactSurface::Asphalt: Name = TEXT("Asphalt"); break;
		case EContactSurface::Wood: Name = TEXT("Wood"); break;
		case EContactSurface::Metal: Name = TEXT("Metal"); break;
		case EContactSurface::Stone: Name = TEXT("Rock"); break;
		case EContactSurface::Gravel: Name = TEXT("Gravel"); break;
		case EContactSurface::Soil: Name = TEXT("Soil"); break;
		case EContactSurface::Sand: Name = TEXT("Sand"); break;
		case EContactSurface::Mud: Name = TEXT("Mud"); break;
		case EContactSurface::Snow: Name = TEXT("Snow"); break;
		case EContactSurface::ShallowWater: Name = TEXT("Mud"); break;
		case EContactSurface::Glass: Name = TEXT("Plaster"); break;
		default: break;
		}
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), Name, Name));
	}

	UMaterialInterface* Terrain()
	{
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_ContactTerrain.M_ContactTerrain"));
	}

	UPhysicalMaterial* PhysicalFor(EContactSurface Surface)
	{
		static TMap<EContactSurface, TObjectPtr<UPhysicalMaterial>> Cache;
		if (TObjectPtr<UPhysicalMaterial>* F = Cache.Find(Surface)) { return F->Get(); }
		UPhysicalMaterial* PM = NewObject<UPhysicalMaterial>(GetTransientPackage());
		PM->AddToRoot();
		PM->SurfaceType = ContactSurface::ToPhysicalSurface(Surface);
		PM->Friction = 0.8f;
		Cache.Add(Surface, PM);
		return PM;
	}
}

namespace ContactTerrain
{
	namespace
	{
		FORCEINLINE double Smooth(double A, double B, double X) { const double T = FMath::Clamp((X - A) / (B - A), 0.0, 1.0); return T * T * (3.0 - 2.0 * T); }
	}

	// ---------------------------------------------------------------------------------------------------------------------
	// Graded ground: the massive maps level the terrain under their bases, villages and airfields, and cut a gentle road
	// across the hills between them, so a truck can actually be driven from one end of the map to the other.
	// ---------------------------------------------------------------------------------------------------------------------
	namespace
	{
		struct FFeatures
		{
			struct FSiteG { FVector2D C; double Flat = 0.0, Blend = 0.0, Z = 0.0; };
			struct FSeg { FVector2D A, B; double ZA = 0.0, ZB = 0.0, HalfW = 0.0, Blend = 0.0; };
			struct FWater { FVector2D A, B; double HalfW = 0.0, Blend = 0.0, Depth = 0.0; };
			double Relief = 1.0;
			TArray<FSiteG> Sites;
			TArray<FSeg> Segs;
			TArray<FWater> Waters;
			TMap<int64, TArray<int32>> Grid;
			TMap<int64, TArray<int32>> WaterGrid;
			static constexpr double CellCm = 12000.0;

			static int64 Key(int32 CX, int32 CY) { return (static_cast<int64>(CX) << 32) ^ static_cast<int64>(static_cast<uint32>(CY)); }

			double Apply(double X, double Y, double H) const
			{
				// Named rivers dig first so valleys exist before roads are graded across them.
				if (Waters.Num() > 0)
				{
					const int32 CX = FMath::FloorToInt(X / CellCm), CY = FMath::FloorToInt(Y / CellCm);
					if (const TArray<int32>* Cell = WaterGrid.Find(Key(CX, CY)))
					{
						double Dig = 0.0;
						for (const int32 Idx : *Cell)
						{
							const FWater& W = Waters[Idx];
							const FVector2D AB = W.B - W.A, AP = FVector2D(X, Y) - W.A;
							const double U = FMath::Clamp(FVector2D::DotProduct(AP, AB) / FMath::Max(AB.SizeSquared(), 1.0), 0.0, 1.0);
							const double D = FVector2D::Distance(FVector2D(X, Y), W.A + AB * U);
							if (D >= W.HalfW + W.Blend) { continue; }
							const double T = 1.0 - Smooth(W.HalfW, W.HalfW + W.Blend, D);
							Dig = FMath::Max(Dig, W.Depth * T);
						}
						H -= Dig;
					}
				}
				// Roads (where two of them meet their heights are averaged by how close each is, so there is no step at a junction)...
				if (Segs.Num() > 0)
				{
					const int32 CX = FMath::FloorToInt(X / CellCm), CY = FMath::FloorToInt(Y / CellCm);
					if (const TArray<int32>* Cell = Grid.Find(Key(CX, CY)))
					{
						double MaxT = 0.0, SumW = 0.0, SumWZ = 0.0;
						for (const int32 Idx : *Cell)
						{
							const FSeg& S = Segs[Idx];
							const FVector2D AB = S.B - S.A, AP = FVector2D(X, Y) - S.A;
							const double U = FMath::Clamp(FVector2D::DotProduct(AP, AB) / FMath::Max(AB.SizeSquared(), 1.0), 0.0, 1.0);
							const double D = FVector2D::Distance(FVector2D(X, Y), S.A + AB * U);
							if (D >= S.HalfW + S.Blend) { continue; }
							const double T = 1.0 - Smooth(S.HalfW, S.HalfW + S.Blend, D);
							MaxT = FMath::Max(MaxT, T);
							SumW += T; SumWZ += T * FMath::Lerp(S.ZA, S.ZB, U);
						}
						if (MaxT > 0.0 && SumW > 0.0) { H = FMath::Lerp(H, SumWZ / SumW, MaxT); }
					}
				}
				// ...then the levelled places, which win over everything inside their flat radius.
				for (const FSiteG& S : Sites)
				{
					const double D = FVector2D::Distance(FVector2D(X, Y), S.C);
					if (D >= S.Flat + S.Blend) { continue; }
					const double T = 1.0 - Smooth(S.Flat, S.Flat + S.Blend, D);
					H = FMath::Lerp(H, S.Z, T);
				}
				return H;
			}
		};

		double RawHeight(int32 Seed, double X, double Y);

		const FFeatures* FeaturesFor(int32 Seed)
		{
			static const TMap<int32, TSharedPtr<FFeatures>> All = []()
			{
				TMap<int32, TSharedPtr<FFeatures>> Out;
				for (const ContactMaps::FMapInfo& Info : ContactMaps::Maps())
				{
					if (!Info.bScenery) { continue; }
					const ContactMaps::FLayout& L = ContactMaps::GetLayout(Info.Id);
					if (!L.bMassive) { continue; }
					TSharedPtr<FFeatures> F = MakeShared<FFeatures>();
					F->Relief = L.Relief;
					const int32 S = Info.TerrainSeed;
					auto Base = [&](double X, double Y) { return RawHeight(S, X, Y) * F->Relief; };
					for (const ContactMaps::FSite& Site : L.Sites)
					{
						F->Sites.Add({ Site.At, Site.FlatRadius, Site.BlendRadius, Base(Site.At.X, Site.At.Y) });
					}
					// Sites whose flat ground touches (an airfield is several of them end to end) share one level, or the strip would have a step in it.
					{
						TArray<int32> Group; for (int32 i = 0; i < F->Sites.Num(); ++i) { Group.Add(i); }
						for (int32 Pass = 0; Pass < F->Sites.Num(); ++Pass)
						{
							for (int32 i = 0; i < F->Sites.Num(); ++i)
							{
								for (int32 k = i + 1; k < F->Sites.Num(); ++k)
								{
									if (FVector2D::Distance(F->Sites[i].C, F->Sites[k].C) < F->Sites[i].Flat + F->Sites[k].Flat + 3000.0)
									{
										const int32 G = FMath::Min(Group[i], Group[k]); Group[i] = G; Group[k] = G;
									}
								}
							}
						}
						for (int32 G = 0; G < F->Sites.Num(); ++G)
						{
							double Sum = 0.0; int32 N = 0;
							for (int32 i = 0; i < F->Sites.Num(); ++i) { if (Group[i] == G) { Sum += F->Sites[i].Z; ++N; } }
							if (N > 1) { for (int32 i = 0; i < F->Sites.Num(); ++i) { if (Group[i] == G) { F->Sites[i].Z = Sum / N; } } }
						}
					}
					// Each road path: sample the hills along it, smooth them into gentle grades, and hold the level where it passes through a levelled place.
					TArray<TPair<FVector2D, double>> Done;   // the samples of the roads already laid
					for (int32 Path = 0; Path < L.PathCount; ++Path)
					{
						TArray<FVector2D> Pts; double Width = 700.0;
						for (const ContactMaps::FRoad& R : L.Roads)
						{
							if (R.Path != Path) { continue; }
							if (Pts.Num() == 0) { Pts.Add(R.A); }
							Pts.Add(R.B);
							Width = FMath::Max<double>(Width, R.Width);
						}
						if (Pts.Num() < 2) { continue; }
						// Resample every 20 m.
						TArray<FVector2D> P; 
						for (int32 i = 0; i + 1 < Pts.Num(); ++i)
						{
							const double Len = FVector2D::Distance(Pts[i], Pts[i + 1]);
							const int32 N = FMath::Max(1, FMath::CeilToInt(Len / 2000.0));
							for (int32 k = 0; k < N; ++k) { P.Add(FMath::Lerp(Pts[i], Pts[i + 1], static_cast<double>(k) / N)); }
						}
						P.Add(Pts.Last());
						TArray<double> Z; for (const FVector2D& Q : P) { Z.Add(Base(Q.X, Q.Y)); }
						for (int32 Pass = 0; Pass < 6; ++Pass)   // 6 passes of a +-5 sample (+-100 m) average: grades of a few percent
						{
							TArray<double> Next = Z;
							for (int32 i = 0; i < Z.Num(); ++i)
							{
								double Sum = 0.0; int32 Cnt = 0;
								for (int32 k = FMath::Max(0, i - 5); k <= FMath::Min(Z.Num() - 1, i + 5); ++k) { Sum += Z[k]; ++Cnt; }
								Next[i] = Sum / Cnt;
							}
							Z = Next;
						}
						// Where this road meets one laid before it, take that road's height (fading over ~150 m) so the junction has no step.
						for (int32 i = 0; i < P.Num(); ++i)
						{
							double Best = TNumericLimits<double>::Max(), BestZ = 0.0;
							for (int32 k = 0; k < Done.Num(); ++k)
							{
								const double D = FVector2D::Distance(P[i], Done[k].Key);
								if (D < Best) { Best = D; BestZ = Done[k].Value; }
							}
							if (Best < 15000.0) { Z[i] = FMath::Lerp(Z[i], BestZ, 1.0 - Smooth(1500.0, 15000.0, Best)); }
						}
						// A light smoothing so the pinned stretch blends into the rest.
						for (int32 Pass = 0; Pass < 3; ++Pass)
						{
							TArray<double> Next = Z;
							for (int32 i = 1; i + 1 < Z.Num(); ++i) { Next[i] = (Z[i - 1] + Z[i] * 2.0 + Z[i + 1]) * 0.25; }
							Z = Next;
						}
						// A levelled place wins where the road crosses it.
						for (int32 i = 0; i < P.Num(); ++i)
						{
							for (const FFeatures::FSiteG& Site : F->Sites)
							{
								const double D = FVector2D::Distance(P[i], Site.C);
								// The road eases onto the site's level over a few hundred metres (a long, gentle ramp, not a step).
								const double Reach = Site.Flat + Site.Blend + 20000.0;
								if (D < Reach) { Z[i] = FMath::Lerp(Z[i], Site.Z, 1.0 - Smooth(Site.Flat * 0.6, Reach, D)); }
							}
						}
						for (int32 i = 0; i < P.Num(); ++i) { Done.Add(TPair<FVector2D, double>(P[i], Z[i])); }
						for (int32 i = 0; i + 1 < P.Num(); ++i)
						{
							FFeatures::FSeg Seg{ P[i], P[i + 1], Z[i], Z[i + 1], Width * 0.5 + 500.0, 3500.0 };
							const int32 Idx = F->Segs.Add(Seg);
							const double Reach = Seg.HalfW + Seg.Blend + 50.0;
							const int32 X0 = FMath::FloorToInt((FMath::Min(Seg.A.X, Seg.B.X) - Reach) / FFeatures::CellCm), X1 = FMath::FloorToInt((FMath::Max(Seg.A.X, Seg.B.X) + Reach) / FFeatures::CellCm);
							const int32 Y0 = FMath::FloorToInt((FMath::Min(Seg.A.Y, Seg.B.Y) - Reach) / FFeatures::CellCm), Y1 = FMath::FloorToInt((FMath::Max(Seg.A.Y, Seg.B.Y) + Reach) / FFeatures::CellCm);
							for (int32 cy = Y0; cy <= Y1; ++cy) { for (int32 cx = X0; cx <= X1; ++cx) { F->Grid.FindOrAdd(FFeatures::Key(cx, cy)).Add(Idx); } }
						}
					}
					// Named rivers / creeks from the layout (valleys between the bases and settlements).
					for (const ContactMaps::FRiverSeg& R : L.Rivers)
					{
						FFeatures::FWater W{ R.A, R.B, R.HalfW, R.Blend, R.Depth };
						const int32 Idx = F->Waters.Add(W);
						const double Reach = W.HalfW + W.Blend + 50.0;
						const int32 X0 = FMath::FloorToInt((FMath::Min(W.A.X, W.B.X) - Reach) / FFeatures::CellCm), X1 = FMath::FloorToInt((FMath::Max(W.A.X, W.B.X) + Reach) / FFeatures::CellCm);
						const int32 Y0 = FMath::FloorToInt((FMath::Min(W.A.Y, W.B.Y) - Reach) / FFeatures::CellCm), Y1 = FMath::FloorToInt((FMath::Max(W.A.Y, W.B.Y) + Reach) / FFeatures::CellCm);
						for (int32 cy = Y0; cy <= Y1; ++cy) { for (int32 cx = X0; cx <= X1; ++cx) { F->WaterGrid.FindOrAdd(FFeatures::Key(cx, cy)).Add(Idx); } }
					}
					Out.Add(S, F);
				}
				return Out;
			}();
			const TSharedPtr<FFeatures>* F = All.Find(Seed);
			return F ? F->Get() : nullptr;
		}
	}

	double HeightRaw(int32 Seed, double X, double Y) { return RawHeight(Seed, X, Y); }

	namespace
	{
		struct FCraterCarve { double X = 0, Y = 0, R = 0, Depth = 0; };
		TArray<FCraterCarve>& CraterList()
		{
			static TArray<FCraterCarve> List;
			return List;
		}

		double CraterDelta(double X, double Y)
		{
			double Dig = 0.0;
			for (const FCraterCarve& C : CraterList())
			{
				const double Dx = X - C.X, Dy = Y - C.Y;
				const double D2 = Dx * Dx + Dy * Dy;
				const double R2 = C.R * C.R;
				if (D2 >= R2 || C.R <= 1.0 || C.Depth <= 0.0) { continue; }
				const double T = FMath::Sqrt(D2) / C.R;
				// Smooth bowl: full depth at center, flush with ground at the rim (no raised lip).
				const double Bowl = FMath::Square(1.0 - T * T);
				Dig = FMath::Min(Dig, -C.Depth * Bowl);
			}
			return Dig;
		}
	}

	void AddCrater(double X, double Y, double RadiusCm, double DepthCm)
	{
		TArray<FCraterCarve>& List = CraterList();
		List.Add({ X, Y, FMath::Max(40.0, RadiusCm), FMath::Max(20.0, DepthCm) });
		if (List.Num() > 96) { List.RemoveAt(0, List.Num() - 96); }
	}

	void ClearCraters() { CraterList().Reset(); }

	namespace
	{
		/** Domain-warped fold distance used for procedural rivers (metres in XY). Lower = closer to the channel. */
		double RiverFold(int32 Seed, double Xm, double Ym)
		{
			const double WarpX = Xm + ContactProcTex::WorldFbm(Xm / 2500.0, Ym / 2500.0, 3, Seed + 11) * 900.0;
			const double WarpY = Ym + ContactProcTex::WorldFbm(Xm / 2500.0 + 3.3, Ym / 2500.0 - 1.7, 3, Seed + 12) * 900.0;
			return FMath::Abs(ContactProcTex::WorldFbm(WarpX / 9000.0, WarpY / 9000.0, 3, Seed + 13));
		}
	}

	float RiverWetness(int32 Seed, double X, double Y)
	{
		const double Fold = RiverFold(Seed, X * 0.01, Y * 0.01);
		return static_cast<float>(1.0 - Smooth(0.02, 0.14, Fold));
	}

	double HeightAt(int32 Seed, double X, double Y)
	{
		const FFeatures* F = FeaturesFor(Seed);
		const double Base = F ? F->Apply(X, Y, RawHeight(Seed, X, Y) * F->Relief) : RawHeight(Seed, X, Y);
		return Base + CraterDelta(X, Y);
	}

	namespace
	{
	double RawHeight(int32 Seed, double X, double Y)
	{
		const double Xm = X * 0.01, Ym = Y * 0.01;
		// Broad hills, mid-scale rolling country, fine bumps (metres).
		const double Hills = ContactProcTex::WorldFbm(Xm / 2800.0, Ym / 2800.0, 5, Seed) * 220.0;
		const double Rolling = ContactProcTex::WorldFbm(Xm / 480.0 + 7.1, Ym / 480.0 - 3.3, 4, Seed + 1) * 32.0;
		const double Detail = ContactProcTex::WorldFbm(Xm / 55.0, Ym / 55.0, 3, Seed + 2) * 1.5;
		// Mountain belts and sharper peaks where the large-scale mask allows them.
		const double MountainMask = Smooth(0.08, 0.42, ContactProcTex::WorldFbm(Xm / 16000.0 + 2.2, Ym / 16000.0 + 9.7, 3, Seed + 3));
		const double Ridge = FMath::Square(1.0 - FMath::Abs(ContactProcTex::WorldFbm(Xm / 4800.0, Ym / 4800.0, 5, Seed + 4))) * 640.0 * MountainMask;
		const double PeakMask = Smooth(0.18, 0.55, ContactProcTex::WorldFbm(Xm / 22000.0 - 4.0, Ym / 22000.0 + 1.5, 2, Seed + 5));
		const double Peaks = FMath::Square(FMath::Max(0.0, ContactProcTex::WorldFbm(Xm / 3200.0, Ym / 3200.0, 4, Seed + 6))) * 420.0 * PeakMask;
		double H = Hills + Rolling + Detail + Ridge + Peaks;

		// Procedural river network: carve a main stem and a floodplain, plus smaller creeks.
		const double Fold = RiverFold(Seed, Xm, Ym);
		const double Channel = 1.0 - Smooth(0.015, 0.09, Fold);
		const double Flood = 1.0 - Smooth(0.05, 0.22, Fold);
		H -= Channel * 58.0 + Flood * 20.0;
		const double WarpX = Xm + ContactProcTex::WorldFbm(Xm / 2500.0, Ym / 2500.0, 3, Seed + 11) * 900.0;
		const double WarpY = Ym + ContactProcTex::WorldFbm(Xm / 2500.0 + 3.3, Ym / 2500.0 - 1.7, 3, Seed + 12) * 900.0;
		const double Fold2 = FMath::Abs(ContactProcTex::WorldFbm(WarpX / 3500.0 + 8.0, WarpY / 3500.0, 2, Seed + 14));
		const double Creek = 1.0 - Smooth(0.02, 0.11, Fold2);
		H -= Creek * 14.0 * (1.0 - Channel);

		// A flatter plateau around the origin so the immediate start stays walkable.
		const double R = FMath::Sqrt(Xm * Xm + Ym * Ym);
		const double Flat = Smooth(180.0, 550.0, R);
		H = H * Flat;
		return H * 100.0; // cm
	}
	}   // namespace

	FVector NormalAt(int32 Seed, double X, double Y)
	{
		const double E = 150.0;
		const double Hx = HeightAt(Seed, X + E, Y) - HeightAt(Seed, X - E, Y);
		const double Hy = HeightAt(Seed, X, Y + E) - HeightAt(Seed, X, Y - E);
		return FVector(-Hx, -Hy, 2.0 * E).GetSafeNormal();
	}

	FLayers LayersAt(int32 Seed, double X, double Y, const FVector& N, double Height)
	{
		const double Slope = 1.0 - N.Z; // 0 flat .. 1 vertical
		float Rock = static_cast<float>(Smooth(0.10, 0.28, Slope));
		Rock = FMath::Max(Rock, static_cast<float>(Smooth(22000.0, 32000.0, Height)));
		const double Patch = ContactProcTex::WorldFbm(X * 0.01 / 70.0, Y * 0.01 / 70.0, 4, Seed + 8) * 0.5 + 0.5;
		const double Fine = ContactProcTex::WorldFbm(X * 0.01 / 18.0, Y * 0.01 / 18.0, 3, Seed + 21) * 0.5 + 0.5;
		const double Low = 1.0 - Smooth(-500.0, 600.0, Height);
		const float Wet = RiverWetness(Seed, X, Y);
		float Soil = static_cast<float>(FMath::Clamp(Smooth(0.55, 0.72, Patch) * 0.85 + Low * 0.55 + Smooth(0.05, 0.14, Slope) * 0.4 + Smooth(0.65, 0.85, Fine) * 0.25 + Wet * 0.55, 0.0, 1.0));
		float Grass = FMath::Max(0.f, 1.f - Soil * 0.85f) * (1.f - Rock) * (1.f - Wet * 0.85f);
		Soil *= (1.f - Rock);
		FLayers L{ Grass, Soil, Rock, EContactSurface::Grass };
		if (Wet > 0.72f && Rock < 0.35f) { L.Dominant = EContactSurface::ShallowWater; }
		else if (Wet > 0.45f && Rock < 0.4f) { L.Dominant = EContactSurface::Mud; }
		else if (Rock >= Grass && Rock >= Soil) { L.Dominant = EContactSurface::Stone; }
		else if (Soil > Grass) { L.Dominant = EContactSurface::Soil; }
		return L;
	}
}

AContactTerrainStreamer::AContactTerrainStreamer()
{
	// A terrain tile is one physics body hundreds of metres across, but the ground changes (grass, bare soil, rock) within it: footsteps,
	// movement and bullet impacts ask the terrain what is under the exact point instead of using the tile's dominant material.
	ContactSurface::SetRefiner([](const AActor* HitActor, const FVector& Location, const FVector& Normal, EContactSurface& InOut)
	{
		const AContactTerrainStreamer* T = Cast<AContactTerrainStreamer>(HitActor);
		if (!T || Normal.Z < 0.2f) { return false; }
		InOut = ContactTerrain::LayersAt(T->Seed, Location.X, Location.Y, Normal.GetSafeNormal(), Location.Z).Dominant;
		return true;
	});
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

FIntPoint AContactTerrainStreamer::TileOf(const FVector& L, float TileSizeCm)
{
	return FIntPoint(FMath::FloorToInt(L.X / TileSizeCm), FMath::FloorToInt(L.Y / TileSizeCm));
}

int32 AContactTerrainStreamer::LodForDistance(float D)
{
	if (D < 60000.f) { return 0; }    // 600 m: 4 m spacing
	if (D < 140000.f) { return 1; }   // 8 m
	if (D < 260000.f) { return 2; }   // 16 m
	return 3;                          // 32 m
}

bool AContactTerrainStreamer::HasTileAt(const FVector& L) const { return Tiles.Contains(TileOf(L, TileSizeCm)); }

bool AContactTerrainStreamer::HasCollisionAt(const FVector& L) const
{
	const FTile* T = Tiles.Find(TileOf(L, TileSizeCm));
	return T && T->bCollision;
}

bool AContactTerrainStreamer::AnyTerrainWithoutCollisionAt(const UWorld* World, const FVector& L)
{
	if (!World) { return false; }
	for (TActorIterator<AContactTerrainStreamer> It(const_cast<UWorld*>(World)); It; ++It) { return It->bAnchorUnattended && !It->HasCollisionAt(L); }
	return false;
}

void AContactTerrainStreamer::CollectAnchors(TArray<FVector>& Out) const
{
	const UWorld* World = GetWorld();
	if (!World || GetNetMode() == NM_Client) { return; }
	for (TActorIterator<AContactVehicle> It(const_cast<UWorld*>(World)); It; ++It) { Out.Add(It->GetActorLocation()); }
	for (TActorIterator<APlayerStart> It(const_cast<UWorld*>(World)); It; ++It) { Out.Add(It->GetActorLocation()); }
}

int32 AContactTerrainStreamer::GetCollisionTileCount() const
{
	int32 N = 0;
	for (const auto& P : Tiles) { N += P.Value.bCollision ? 1 : 0; }
	return N;
}

TArray<FTransform> AContactTerrainStreamer::GetSpawnTransforms() const
{
	TArray<FTransform> Out;
	for (int32 i = 0; i < 16; ++i)
	{
		const float A = i * 2.f * PI / 16.f;
		const FVector P(FMath::Cos(A) * 1500.f, FMath::Sin(A) * 1500.f, 0.f);
		Out.Add(FTransform(FRotator(0.f, FMath::RadiansToDegrees(A) + 180.f, 0.f), FVector(P.X, P.Y, ContactTerrain::HeightAt(Seed, P.X, P.Y) + 120.f)));
	}
	return Out;
}

void AContactTerrainStreamer::CollectViewers(TArray<FVector>& Out) const
{
	const UWorld* World = GetWorld();
	if (!World) { return; }
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!PC) { continue; }
		if (PC->IsLocalController())
		{
			FVector Loc; FRotator Rot;
			PC->GetPlayerViewPoint(Loc, Rot);
			Out.Add(Loc);
		}
		else if (bUseAllPlayers && PC->GetPawn())
		{
			Out.Add(PC->GetPawn()->GetActorLocation());
		}
	}
	if (Out.Num() == 0) { Out.Add(FVector::ZeroVector); } // empty server: keep the spawn area alive
}

void AContactTerrainStreamer::BuildTile(const FIntPoint& Id, int32 Lod, bool bCollision)
{
	static const int32 Quads[] = { 64, 32, 16, 8 };
	const int32 N = Quads[FMath::Clamp(Lod, 0, 3)];
	const double Step = TileSizeCm / N;
	const double OX = Id.X * static_cast<double>(TileSizeCm), OY = Id.Y * static_cast<double>(TileSizeCm);

	FTile& Tile = Tiles.FindOrAdd(Id);
	if (!Tile.Mesh)
	{
		Tile.Mesh = NewObject<UProceduralMeshComponent>(this);
		Tile.Mesh->bUseAsyncCooking = !bSyncCooking;
		Tile.Mesh->SetMobility(EComponentMobility::Static);
		Tile.Mesh->SetupAttachment(GetRootComponent());
		Tile.Mesh->SetRelativeLocation(FVector(OX, OY, 0)); // before registration: static components cannot move afterwards
		Tile.Mesh->SetCastShadow(Lod <= 1);
		Tile.Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Tile.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Tile.Mesh->bUseComplexAsSimpleCollision = true;
		Tile.Mesh->RegisterComponent();
	}

	const int32 Row = N + 1;
	TArray<FVector> V; TArray<FVector> Nr; TArray<FVector2D> UV; TArray<FLinearColor> Col; TArray<int32> Tri; TArray<FProcMeshTangent> Tan;
	V.Reserve(Row * Row + 4 * Row); Nr.Reserve(Row * Row + 4 * Row); UV.Reserve(Row * Row + 4 * Row); Col.Reserve(Row * Row + 4 * Row);
	EContactSurface Dominant = EContactSurface::Grass;
	float BestW = -1.f;
	for (int32 j = 0; j <= N; ++j)
	{
		for (int32 i = 0; i <= N; ++i)
		{
			const double X = OX + i * Step, Y = OY + j * Step;
			const double H = ContactTerrain::HeightAt(Seed, X, Y);
			const FVector Normal = ContactTerrain::NormalAt(Seed, X, Y);
			const ContactTerrain::FLayers L = ContactTerrain::LayersAt(Seed, X, Y, Normal, H);
			// Vertices are local to the actor so the tile is precise at any distance from the origin.
			V.Add(FVector(i * Step, j * Step, H));
			Nr.Add(Normal);
			UV.Add(FVector2D(i, j));
			Col.Add(FLinearColor(L.Grass, L.Soil, L.Rock, 1.f));
			if (i == N / 2 && j == N / 2) { Dominant = L.Dominant; BestW = 1.f; }
		}
	}
	(void)BestW;
	for (int32 j = 0; j < N; ++j)
	{
		for (int32 i = 0; i < N; ++i)
		{
			const int32 A = j * Row + i, B = A + 1, C = A + Row, D = C + 1;
			// Alternate the diagonal so the mesh has no visible grain.
			if (((i + j) & 1) == 0) { Tri.Append({ A, C, D, A, D, B }); } else { Tri.Append({ A, C, B, B, C, D }); }
		}
	}
	// Skirts: hide cracks where a tile meets a coarser neighbour.
	const double Skirt = FMath::Max(Step * 1.6, 600.0);
	auto AddSkirt = [&](const TArray<int32>& Edge)
	{
		const int32 Base = V.Num();
		for (int32 Idx : Edge)
		{
			const FVector Pv = V[Idx] - FVector(0, 0, Skirt); const FVector Pn = Nr[Idx]; const FVector2D Pu = UV[Idx]; const FLinearColor Pc = Col[Idx];
			V.Add(Pv); Nr.Add(Pn); UV.Add(Pu); Col.Add(Pc);
		}
		for (int32 k = 0; k < Edge.Num() - 1; ++k)
		{
			const int32 A = Edge[k], B = Edge[k + 1], C = Base + k, D = Base + k + 1;
			Tri.Append({ A, B, C, B, D, C, A, C, B, B, C, D }); // double-sided
		}
	};
	{
		TArray<int32> E0, E1, E2, E3;
		for (int32 i = 0; i <= N; ++i) { E0.Add(i); E1.Add(N * Row + i); E2.Add(i * Row); E3.Add(i * Row + N); }
		AddSkirt(E0); AddSkirt(E1); AddSkirt(E2); AddSkirt(E3);
	}

	Tile.Mesh->ClearAllMeshSections();
	Tile.Mesh->CreateMeshSection_LinearColor(0, V, Tri, Nr, UV, Col, Tan, bCollision);
	Tile.Mesh->SetCollisionEnabled(bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Tile.Mesh->BodyInstance.SetPhysMaterialOverride(ContactMaterials::PhysicalFor(Dominant));
	if (UMaterialInterface* M = ContactMaterials::Terrain()) { Tile.Mesh->SetMaterial(0, M); }
	Tile.Lod = Lod;
	Tile.bCollision = bCollision;
	++BuiltTotal;
}

void AContactTerrainStreamer::DestroyTile(const FIntPoint& Id)
{
	if (FTile* T = Tiles.Find(Id))
	{
		if (T->Mesh) { T->Mesh->DestroyComponent(); }
		Tiles.Remove(Id);
		++DestroyedTotal;
	}
}

int32 AContactTerrainStreamer::BuildAround(const FVector& Center, float Radius, bool bWithCollision)
{
	TGuardValue<bool> Sync(bSyncCooking, true); // collision must exist the moment this returns
	int32 Built = 0;
	const FIntPoint C = TileOf(Center, TileSizeCm);
	const int32 R = FMath::CeilToInt(Radius / TileSizeCm) + 1;
	for (int32 y = -R; y <= R; ++y)
	{
		for (int32 x = -R; x <= R; ++x)
		{
			const FIntPoint Id(C.X + x, C.Y + y);
			const FVector TileCenter((Id.X + 0.5) * TileSizeCm, (Id.Y + 0.5) * TileSizeCm, 0);
			const float D = static_cast<float>(FVector::Dist2D(TileCenter, Center));
			if (D > Radius + TileSizeCm * 0.7f) { continue; }
			const int32 Lod = LodForDistance(D);
			FTile* Existing = Tiles.Find(Id);
			if (!Existing || Existing->Lod != Lod || (bWithCollision && !Existing->bCollision))
			{
				BuildTile(Id, Lod, bWithCollision && D < CollisionDistanceCm);
				++Built;
			}
		}
	}
	return Built;
}

void AContactTerrainStreamer::RebuildNear(const FVector& Center, float RadiusCm)
{
	TGuardValue<bool> Sync(bSyncCooking, true);
	const FIntPoint C = TileOf(Center, TileSizeCm);
	const int32 R = FMath::CeilToInt(RadiusCm / TileSizeCm) + 1;
	for (int32 y = -R; y <= R; ++y)
	{
		for (int32 x = -R; x <= R; ++x)
		{
			const FIntPoint Id(C.X + x, C.Y + y);
			const FVector TileCenter((Id.X + 0.5) * TileSizeCm, (Id.Y + 0.5) * TileSizeCm, 0);
			const float D = static_cast<float>(FVector::Dist2D(TileCenter, Center));
			if (D > RadiusCm + TileSizeCm * 0.75f) { continue; }
			if (FTile* Existing = Tiles.Find(Id))
			{
				BuildTile(Id, Existing->Lod, Existing->bCollision);
			}
			else
			{
				BuildTile(Id, LodForDistance(D), D < CollisionDistanceCm);
			}
		}
	}
}

void AContactTerrainStreamer::BeginPlay()
{
	Super::BeginPlay();
	ReviveTerrain();
}

void AContactTerrainStreamer::ReviveTerrain()
{
	ContactTerrain::ClearCraters();
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(TEXT("ContactCrater"))) { It->Destroy(); }
		}
	}
	TGuardValue<bool> Sync(bSyncCooking, true);
	TArray<TPair<FIntPoint, FTile>> Snapshot;
	Snapshot.Reserve(Tiles.Num());
	for (const auto& P : Tiles) { Snapshot.Add(P); }
	for (const auto& P : Snapshot)
	{
		BuildTile(P.Key, P.Value.Lod, P.Value.bCollision);
	}
}

void AContactTerrainStreamer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TArray<FVector> Viewers;
	CollectViewers(Viewers);
	const bool bDedicated = GetNetMode() == NM_DedicatedServer;

	struct FWant { FIntPoint Id; int32 Lod; bool bCollision; float Dist; };
	TMap<FIntPoint, FWant> Want;
	for (const FVector& Viewer : Viewers)
	{
		const FIntPoint C = TileOf(Viewer, TileSizeCm);
		const float Draw = bDedicated ? CollisionDistanceCm : DrawDistanceCm; // a dedicated server never renders
		const int32 R = FMath::CeilToInt(Draw / TileSizeCm) + 1;
		for (int32 y = -R; y <= R; ++y)
		{
			for (int32 x = -R; x <= R; ++x)
			{
				const FIntPoint Id(C.X + x, C.Y + y);
				const FVector TC((Id.X + 0.5) * TileSizeCm, (Id.Y + 0.5) * TileSizeCm, 0);
				const float D = static_cast<float>(FVector::Dist2D(TC, Viewer));
				if (D > Draw + TileSizeCm * 0.5f) { continue; }
				FWant W{ Id, LodForDistance(D), D < CollisionDistanceCm, D };
				if (FWant* E = Want.Find(Id)) { if (W.Dist < E->Dist) { *E = W; } else if (W.bCollision) { E->bCollision = true; } }
				else { Want.Add(Id, W); }
			}
		}
	}
	// Ground under things that are not near anybody: parked vehicles and the start areas (the authority only; a client never needs another place's collision).
	if (bAnchorUnattended && GetNetMode() != NM_Client)
	{
		TArray<FVector> Anchors;
		CollectAnchors(Anchors);
		for (const FVector& A : Anchors)
		{
			const FIntPoint C = TileOf(A, TileSizeCm);
			for (int32 y = -1; y <= 1; ++y)
			{
				for (int32 x = -1; x <= 1; ++x)
				{
					const FIntPoint Id(C.X + x, C.Y + y);
					// Distance from the anchor to this tile's rectangle.
					const double MinX = Id.X * static_cast<double>(TileSizeCm), MinY = Id.Y * static_cast<double>(TileSizeCm);
					const double DX = FMath::Max(MinX - A.X, FMath::Max(0.0, A.X - (MinX + TileSizeCm)));
					const double DY = FMath::Max(MinY - A.Y, FMath::Max(0.0, A.Y - (MinY + TileSizeCm)));
					if (DX * DX + DY * DY > static_cast<double>(AnchorRadiusCm) * AnchorRadiusCm) { continue; }
					FWant W{ Id, 0, true, 0.f };
					if (FWant* E = Want.Find(Id)) { *E = W; } else { Want.Add(Id, W); }
				}
			}
		}
	}
	// Unload what nobody needs (with hysteresis so a tile on the border does not flicker).
	TArray<FIntPoint> ToDrop;
	for (const auto& P : Tiles) { if (!Want.Contains(P.Key)) { ToDrop.Add(P.Key); } }
	for (const FIntPoint& Id : ToDrop) { DestroyTile(Id); }

	// Build the nearest first.
	TArray<FWant> Pending;
	for (const auto& P : Want)
	{
		const FTile* T = Tiles.Find(P.Key);
		if (!T || T->Lod != P.Value.Lod || (P.Value.bCollision && !T->bCollision)) { Pending.Add(P.Value); }
	}
	Pending.Sort([](const FWant& A, const FWant& B) { return A.Dist < B.Dist; });
	for (int32 i = 0; i < FMath::Min(TilesPerTick, Pending.Num()); ++i)
	{
		BuildTile(Pending[i].Id, Pending[i].Lod, Pending[i].bCollision);
	}
}

void AContactTerrainStreamer::EndPlay(const EEndPlayReason::Type Reason)
{
	Tiles.Empty();
	Super::EndPlay(Reason);
}
