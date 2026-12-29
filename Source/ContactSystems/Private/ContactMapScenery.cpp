// CONTACT - ContactSystems

#include "ContactMapScenery.h"
#include "ContactObjectives.h"
#include "ContactModelProp.h"
#include "ContactProcBuilding.h"
#include "ContactVehicle.h"
#include "ContactTestDummy.h"
#include "ContactTrainingRange.h"
#include "ContactWeather.h"
#include "ContactTerrain.h"
#include "ContactFactions.h"
#include "ContactLog.h"
#include "ContactVegetation.h"
#include "ContactLogistics.h"
#include "GameFramework/PlayerController.h"
#include "Components/SceneComponent.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Components/TextRenderComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace ContactMaps
{
	const TArray<FMapInfo>& Maps()
	{
		static const TArray<FMapInfo> Table = []()
		{
			TArray<FMapInfo> T;
			auto Add = [&T](const TCHAR* Id, const TCHAR* Title, const TCHAR* Blurb, const TCHAR* Path, bool bScenery, bool bTest, int32 Seed)
			{
				FMapInfo M; M.Id = FName(Id); M.Title = Title; M.Blurb = Blurb; M.Path = Path; M.bScenery = bScenery; M.bTest = bTest; M.TerrainSeed = Seed;
				T.Add(M);
			};
			Add(TEXT("range"), TEXT("Developer range"), TEXT("Flat firing lanes, a building to clear, plates and a driving pad."), TEXT("/Game/Maps/L_TestRange"), false, false, 0);
			Add(TEXT("wilderness"), TEXT("Wilderness"), TEXT("Open streamed terrain and woods with a forward base. Nothing else."), TEXT("/Game/Maps/L_Wilderness"), false, false, 20260612);
			Add(TEXT("village"), TEXT("Kestrel Ridge"), TEXT("A farming village strung along one road. Houses, a school, barns. Cool morning."), TEXT("/Game/Maps/L_Kestrel"), true, false, 71011);
			Add(TEXT("industrial"), TEXT("Port Harrow"), TEXT("A container port and factory yard. Long sight lines, tight alleys. Late afternoon."), TEXT("/Game/Maps/L_Harrow"), true, false, 14093);
			Add(TEXT("town"), TEXT("Hollow Town"), TEXT("Apartment blocks, a hospital and a school around a crossroads. Rain."), TEXT("/Game/Maps/L_Hollow"), true, false, 90517);
			Add(TEXT("test"), TEXT("TEST"), TEXT("Developer sandbox: unarmed, non-combatant dummies to test face blur, the lens and the body. No weapons are used on them."), TEXT("/Game/Maps/L_Test"), true, true, 44001);
			Add(TEXT("training"), TEXT("Training Range"), TEXT("A military base to practise on alone: no enemies, no timer, no tickets."), TEXT("/Game/Maps/L_Training"), true, false, 52077);
			T.Last().bTraining = true;
			return T;
		}();
		return Table;
	}

	const FMapInfo* FindMap(FName Id)
	{
		for (const FMapInfo& M : Maps()) { if (M.Id == Id) { return &M; } }
		return nullptr;
	}

	void Footprint(const FString& Slug, FVector2D& OutHalf, FVector2D& OutCentre)
	{
		const FBox B = ContactAssets::GetDef(Slug).Bounds();
		if (!B.IsValid) { OutHalf = FVector2D(150.0, 150.0); OutCentre = FVector2D::ZeroVector; return; }
		OutHalf = FVector2D(B.GetExtent().X, B.GetExtent().Y);
		OutCentre = FVector2D(B.GetCenter().X, B.GetCenter().Y);
	}

	namespace
	{
		struct FBuild
		{
			FLayout& L;

			static FVector2D Rot(const FVector2D& V, double YawDeg)
			{
				const double R = FMath::DegreesToRadians(YawDeg), C = FMath::Cos(R), S = FMath::Sin(R);
				return FVector2D(V.X * C - V.Y * S, V.X * S + V.Y * C);
			}
			/** Places a model so the middle of its footprint is at (X, Y). */
			void AddCentred(const TCHAR* Slug, double X, double Y, double YawDeg, bool bBlocks = true)
			{
				FVector2D Half, Centre; Footprint(Slug, Half, Centre);
				const FVector2D O = FVector2D(X, Y) - Rot(Centre, YawDeg);
				L.Pieces.Add({ Slug, O, static_cast<float>(YawDeg), bBlocks });
			}
			/** Half-length of a model's footprint measured along a world direction. */
			static double Along(const TCHAR* Slug, double YawDeg, double DirDeg)
			{
				FVector2D Half, Centre; Footprint(Slug, Half, Centre);
				const double D = FMath::DegreesToRadians(DirDeg - YawDeg);
				return FMath::Abs(FMath::Cos(D)) * Half.X + FMath::Abs(FMath::Sin(D)) * Half.Y;
			}
			/** A row of models, end to end along DirDeg, centred on the line through Start. Returns the world position after the last one. */
			FVector2D Line(const TArray<const TCHAR*>& Slugs, int32 Count, FVector2D Start, double DirDeg, double YawDeg, double Gap, bool bBlocks = true)
			{
				const FVector2D Dir = Rot(FVector2D(1.0, 0.0), DirDeg);
				double Cursor = 0.0;
				for (int32 i = 0; i < Count; ++i)
				{
					const TCHAR* S = Slugs[i % Slugs.Num()];
					const double Half = Along(S, YawDeg, DirDeg);
					const FVector2D C = Start + Dir * (Cursor + Half);
					AddCentred(S, C.X, C.Y, YawDeg, bBlocks);
					Cursor += 2.0 * Half + Gap;
				}
				return Start + Dir * Cursor;
			}
			/** Total length a Line would occupy. */
			static double LineLength(const TArray<const TCHAR*>& Slugs, int32 Count, double YawDeg, double DirDeg, double Gap)
			{
				double Cursor = 0.0;
				for (int32 i = 0; i < Count; ++i) { Cursor += 2.0 * Along(Slugs[i % Slugs.Num()], YawDeg, DirDeg) + Gap; }
				return Cursor - Gap;
			}
			/** Same as Line but centred on Mid. */
			void Centred(const TArray<const TCHAR*>& Slugs, int32 Count, FVector2D Mid, double DirDeg, double YawDeg, double Gap, bool bBlocks = true)
			{
				const FVector2D Dir = Rot(FVector2D(1.0, 0.0), DirDeg);
				Line(Slugs, Count, Mid - Dir * (LineLength(Slugs, Count, YawDeg, DirDeg, Gap) * 0.5), DirDeg, YawDeg, Gap, bBlocks);
			}
			void Ride(const TCHAR* Slug, double X, double Y, double YawDeg) { L.Rides.Add({ Slug, FVector2D(X, Y), static_cast<float>(YawDeg) }); }
			void Road(double X0, double Y0, double X1, double Y1, double Width, bool bAsphalt) { L.Roads.Add({ FVector2D(X0, Y0), FVector2D(X1, Y1), static_cast<float>(Width), bAsphalt }); }

			/** Cover and kit around one side's start area: sandbags, a tent, supplies. Side 0 faces +X, side 1 faces -X. */
			void StartCamp(int32 Side, double StartX)
			{
				const double Sgn = Side == 0 ? -1.0 : 1.0;      // which end of the map
				const double Face = Side == 0 ? 0.0 : 180.0;
				const double BackX = StartX + Sgn * 1700.0;
				AddCentred(TEXT("camouflage-net-on-poles"), BackX, -2600.0, Face);
				AddCentred(TEXT("camping-tent"), BackX + Sgn * 100.0, 2600.0, Face + 15.0);
				AddCentred(TEXT("camping-tent"), BackX + Sgn * 100.0, 3600.0, Face - 10.0);
				AddCentred(TEXT("radio-mast-camp"), BackX, 4800.0, Face);
				AddCentred(TEXT("pine-supply-crate"), StartX + Sgn * 900.0, -3400.0, Face + 10.0);
				AddCentred(TEXT("pine-supply-crate"), StartX + Sgn * 900.0, -3700.0, Face - 5.0);
				AddCentred(TEXT("ammo-can"), StartX + Sgn * 700.0, -3500.0, 30.0, false);
				AddCentred(TEXT("first-aid-kit"), StartX + Sgn * 700.0, -3650.0, 0.0, false);
				AddCentred(TEXT("hiking-backpack"), StartX + Sgn * 650.0, -3300.0, 60.0, false);
				// A low sandbag line 12 m in front of the starts, with a gap to walk through.
				for (int32 i = -3; i <= 3; ++i)
				{
					if (i == 0) { continue; }
					AddCentred(TEXT("sandbag-wall-straight"), StartX - Sgn * 1300.0, i * 650.0 + (i > 0 ? 300.0 : -300.0), 90.0);
				}
				AddCentred(TEXT("timber-sandbag-bunker"), StartX - Sgn * 2400.0, -3900.0, Face + 90.0);
			}

			// ---- the massive maps ----
			void Site(const TCHAR* Name, double X, double Y, double Flat, double Blend, bool bBase = false)
			{
				FSite S; S.Name = FName(Name); S.At = FVector2D(X, Y); S.FlatRadius = static_cast<float>(Flat); S.BlendRadius = static_cast<float>(Blend); S.bBase = bBase;
				L.Sites.Add(S);
			}
			/** A long road made of straight stretches. The terrain is graded along it (see ContactTerrain). Returns its path number. */
			int32 Path(const TArray<FVector2D>& Pts, double Width, bool bAsphalt)
			{
				const int32 Id = L.PathCount++;
				for (int32 i = 0; i + 1 < Pts.Num(); ++i) { L.Roads.Add({ Pts[i], Pts[i + 1], static_cast<float>(Width), bAsphalt, Id }); }
				return Id;
			}
			/** A carved river / creek (cm). Depth digs below the hills; bases and roads still flatten on top where they cross. */
			void River(const TArray<FVector2D>& Pts, double HalfW, double Depth, double Blend = 0.0)
			{
				const float B = static_cast<float>(Blend > 0.0 ? Blend : HalfW * 2.2);
				for (int32 i = 0; i + 1 < Pts.Num(); ++i)
				{
					L.Rivers.Add({ Pts[i], Pts[i + 1], static_cast<float>(HalfW), static_cast<float>(Depth), B });
				}
			}
			static FVector2D Dir(double DegAlong) { return Rot(FVector2D(1.0, 0.0), DegAlong); }
			/** Houses in two rows facing each other across a street running along DirDeg through (X, Y). */
			void Hamlet(double X, double Y, double DirDeg, int32 PerSide, double Gap = 900.0)
			{
				const TArray<const TCHAR*> Houses = { TEXT("village-house") };
				const FVector2D Across = Rot(FVector2D(0.0, 1.0), DirDeg);
				Centred(Houses, PerSide, FVector2D(X, Y) - Across * 2300.0, DirDeg, DirDeg + 90.0, Gap);
				Centred(Houses, PerSide, FVector2D(X, Y) + Across * 2300.0, DirDeg, DirDeg - 90.0, Gap + 150.0);
			}
			/** A farmstead: a house and two barns round a yard. */
			void Farm(double X, double Y, double YawDeg)
			{
				const FVector2D F = Dir(YawDeg), R = Rot(FVector2D(0.0, 1.0), YawDeg);
				AddCentred(TEXT("village-house"), X + (F * -1800.0 + R * 0.0).X, Y + (F * -1800.0).Y, YawDeg);
				AddCentred(TEXT("warehouse"), X + (R * 3800.0 + F * 600.0).X, Y + (R * 3800.0 + F * 600.0).Y, YawDeg + 90.0);
				AddCentred(TEXT("warehouse"), X + (R * -3800.0 + F * 600.0).X, Y + (R * -3800.0 + F * 600.0).Y, YawDeg + 90.0);
				AddCentred(TEXT("pine-supply-crate"), X + F.X * 1500.0, Y + F.Y * 1500.0, YawDeg + 20.0);
			}
			/** A road checkpoint on a road running along DirDeg through (X, Y): a chicane of barricades, two towers and sandbags. */
			void Checkpoint(double X, double Y, double DirDeg)
			{
				const FVector2D Along = Dir(DirDeg), Across = Rot(FVector2D(0.0, 1.0), DirDeg);
				auto At = [&](double A, double C) { return FVector2D(X, Y) + Along * A + Across * C; };
				AddCentred(TEXT("concrete-block-barricade"), At(-600.0, 1300.0).X, At(-600.0, 1300.0).Y, DirDeg + 90.0);
				AddCentred(TEXT("concrete-block-barricade"), At(600.0, -1300.0).X, At(600.0, -1300.0).Y, DirDeg + 90.0);
				AddCentred(TEXT("military-guard-tower"), At(-1200.0, 2900.0).X, At(-1200.0, 2900.0).Y, DirDeg);
				AddCentred(TEXT("military-guard-tower"), At(1200.0, -2900.0).X, At(1200.0, -2900.0).Y, DirDeg + 180.0);
				AddCentred(TEXT("sandbag-firing-position"), At(-2600.0, -2300.0).X, At(-2600.0, -2300.0).Y, DirDeg);
				AddCentred(TEXT("sandbag-firing-position"), At(2600.0, 2300.0).X, At(2600.0, 2300.0).Y, DirDeg + 180.0);
				AddCentred(TEXT("road-barrier"), At(-4200.0, 0.0).X, At(-4200.0, 0.0).Y, DirDeg + 90.0);
				AddCentred(TEXT("road-barrier"), At(4200.0, 0.0).X, At(4200.0, 0.0).Y, DirDeg + 90.0);
			}
			/** A small camp beside a road or airfield: a net, tents, supplies, a radio mast. */
			void Outpost(double X, double Y, double FaceDeg)
			{
				const FVector2D F = Dir(FaceDeg), R = Rot(FVector2D(0.0, 1.0), FaceDeg);
				auto At = [&](double A, double C) { return FVector2D(X, Y) + F * A + R * C; };
				AddCentred(TEXT("camouflage-net-on-poles"), At(0.0, 0.0).X, At(0.0, 0.0).Y, FaceDeg);
				AddCentred(TEXT("camping-tent"), At(-200.0, 3400.0).X, At(-200.0, 3400.0).Y, FaceDeg + 15.0);
				AddCentred(TEXT("camping-tent"), At(-200.0, -3400.0).X, At(-200.0, -3400.0).Y, FaceDeg - 10.0);
				AddCentred(TEXT("radio-mast-camp"), At(-2600.0, 0.0).X, At(-2600.0, 0.0).Y, FaceDeg);
				AddCentred(TEXT("pine-supply-crate"), At(2400.0, 1200.0).X, At(2400.0, 1200.0).Y, FaceDeg + 10.0);
				AddCentred(TEXT("pine-supply-crate"), At(2400.0, -1200.0).X, At(2400.0, -1200.0).Y, FaceDeg - 5.0);
				AddCentred(TEXT("ammo-can"), At(2300.0, 0.0).X, At(2300.0, 0.0).Y, 30.0, false);
				AddCentred(TEXT("first-aid-kit"), At(2300.0, 300.0).X, At(2300.0, 300.0).Y, 0.0, false);
			}
			/** What waits at each end of the map: two road vehicles, a transport and a helicopter, parked inward of the start line on open ground. */
			void Fleet(int32 Side, const TCHAR* A, const TCHAR* B, const TCHAR* Transport, const TCHAR* Heli)
			{
				const double Sgn = Side == 0 ? -1.0 : 1.0, Yaw = Side == 0 ? 0.0 : 180.0, BaseX = Sgn * L.StartX;
				Ride(A, BaseX - Sgn * 5200.0, -2200.0, Yaw + 8.0);
				Ride(B, BaseX - Sgn * 5200.0, 2200.0, Yaw - 8.0);
				Ride(Transport, BaseX - Sgn * 7600.0, 0.0, Yaw);
				Ride(Heli, BaseX - Sgn * 11000.0, 0.0, Yaw);
			}
			/** The two bases, levelled, with their camps. */
			void Bases(double Flat = 11000.0)
			{
				Site(TEXT("West base"), -L.StartX + 3500.0, 0.0, Flat, 9000.0, true);
				Site(TEXT("East base"), L.StartX - 3500.0, 0.0, Flat, 9000.0, true);
				StartCamp(0, -L.StartX); StartCamp(1, L.StartX);
			}
		};

		FLayout MakeVillage()
		{
			FLayout L; L.Id = TEXT("village"); L.StartX = 420000.f; L.bMassive = true; L.Relief = 0.9f;   // bases 8.4 km apart; ridgeland hills
			FBuild B{ L };
			// One road along X. Houses back onto fields on either side, fronts toward the road (+Y side faces -Y and the reverse).
			const TArray<const TCHAR*> Houses = { TEXT("village-house") };
			B.Centred(Houses, 7, FVector2D(-300.0, -2300.0), 0.0, 90.0, 900.0);
			B.Centred(Houses, 7, FVector2D(300.0, 2300.0), 0.0, -90.0, 1100.0);
			// A school at the north end of the road, a barn row and the hospital's smaller cousin: warehouses used as barns.
			B.AddCentred(TEXT("school-building"), 2200.0, 6300.0, -90.0);
			B.AddCentred(TEXT("warehouse"), -4200.0, -6600.0, 90.0);
			B.AddCentred(TEXT("warehouse"), 1800.0, -6800.0, 90.0);
			B.AddCentred(TEXT("village-house"), -6800.0, 6200.0, -80.0);
			B.AddCentred(TEXT("village-house"), 6600.0, -6300.0, 100.0);
			B.AddCentred(TEXT("military-guard-tower"), -7600.0, 0.0, 0.0);
			B.AddCentred(TEXT("military-guard-tower"), 7600.0, 0.0, 180.0);
			// Road blocks and cover in the street.
			for (const double X : { -5200.0, 5200.0 }) { B.AddCentred(TEXT("concrete-block-barricade"), X, 400.0, 90.0); B.AddCentred(TEXT("concrete-block-barricade"), X, -400.0, 90.0); }
			B.AddCentred(TEXT("sandbag-firing-position"), -1500.0, 0.0, 0.0);
			B.AddCentred(TEXT("sandbag-firing-position"), 1500.0, 0.0, 180.0);
			B.AddCentred(TEXT("road-barrier"), -3200.0, 0.0, 90.0);
			B.AddCentred(TEXT("road-barrier"), 3200.0, 0.0, 90.0);
			B.Bases();
			B.Site(TEXT("Kestrel village"), 0.0, 0.0, 17000.0, 12000.0);
			B.Road(2200.0, 0.0, 2200.0, 5200.0, 500.0, false);          // the lane to the school
			B.Road(-4200.0, 0.0, -4200.0, -5600.0, 500.0, false);       // the track to the barns

			// The Ridge Road: 8.4 km from the west base to the east, through the places on this map.
			B.Path({ FVector2D(-420000, 0), FVector2D(-340000, -25000), FVector2D(-270000, -60000), FVector2D(-200000, -45000), FVector2D(-140000, -30000), FVector2D(-70000, -12000),
				FVector2D(-16000, 0), FVector2D(16000, 0), FVector2D(80000, -20000), FVector2D(140000, -40000), FVector2D(200000, -10000), FVector2D(250000, 60000),
				FVector2D(330000, 40000), FVector2D(420000, 0) }, 750.0, false);
			B.Site(TEXT("Chapel Hamlet"), -270000.0, -60000.0, 6500.0, 6000.0);
			B.Hamlet(-270000.0, -60000.0, 0.0, 3);
			B.Site(TEXT("Mill Farm"), -150000.0, 70000.0, 6000.0, 6000.0);
			B.Path({ FVector2D(-140000, -30000), FVector2D(-145000, 20000), FVector2D(-150000, 70000) }, 500.0, false);
			B.Farm(-150000.0, 70000.0, 90.0);
			B.Site(TEXT("Stone Bridge checkpoint"), 140000.0, -40000.0, 5000.0, 6000.0);
			B.Checkpoint(140000.0, -40000.0, 0.0);
			B.Site(TEXT("Hollin Farm"), 250000.0, 60000.0, 6000.0, 6000.0);
			B.Farm(250000.0, 66000.0, 270.0);
			// Ridge Airfield: a strip of levelled ground south of the road, with the only aircraft on the map apart from the bases' helicopters.
			B.Site(TEXT("Ridge Airfield (west end)"), -55000.0, -150000.0, 7500.0, 6000.0);
			B.Site(TEXT("Ridge Airfield (east end)"), -25000.0, -150000.0, 7500.0, 6000.0);
			B.Site(TEXT("Ridge Airfield (middle)"), -40000.0, -150000.0, 7500.0, 6000.0);
			B.Path({ FVector2D(-70000, -12000), FVector2D(-62000, -80000), FVector2D(-55000, -150000), FVector2D(-25000, -150000) }, 600.0, false);
			B.AddCentred(TEXT("warehouse"), -57000.0, -157500.0, 0.0);
			B.AddCentred(TEXT("warehouse"), -43000.0, -157500.0, 0.0);
			B.Outpost(-34000.0, -158500.0, 90.0);
			B.Ride(TEXT("vintage-prop-fighter"), -50000.0, -148000.0, 0.0);
			B.Ride(TEXT("utility-helicopter"), -30000.0, -146500.0, 90.0);
			B.Ride(TEXT("offroad-4x4"), -36000.0, -153000.0, 0.0);
			B.Ride(TEXT("pickup-truck"), -151000.0, 63000.0, 90.0);
			B.Ride(TEXT("offroad-4x4"), 138000.0, -34500.0, 10.0);
			B.Ride(TEXT("semi-truck"), 245000.0, 54000.0, 0.0);
			// The Harrow Beck: a farm river in the valley south of the Ridge Road, fording at Stone Bridge.
			B.River({ FVector2D(-420000, -130000), FVector2D(-300000, -110000), FVector2D(-200000, -85000), FVector2D(-80000, -55000),
				FVector2D(140000, -40000), FVector2D(250000, -75000), FVector2D(340000, -95000), FVector2D(420000, -110000) }, 1600.0, 1100.0, 3800.0);
			// A northern creek draining the ridge behind Chapel Hamlet / Mill Farm.
			B.River({ FVector2D(-320000, 140000), FVector2D(-220000, 90000), FVector2D(-150000, 70000), FVector2D(-60000, 25000), FVector2D(20000, -5000) }, 900.0, 700.0, 2600.0);
			B.Fleet(0, TEXT("pickup-truck"), TEXT("offroad-4x4"), TEXT("military-utility-vehicle"), TEXT("utility-helicopter"));
			B.Fleet(1, TEXT("offroad-4x4"), TEXT("ambulance"), TEXT("military-utility-vehicle"), TEXT("light-helicopter"));
			return L;
		}

		FLayout MakeIndustrial()
		{
			FLayout L; L.Id = TEXT("industrial"); L.StartX = 380000.f; L.bMassive = true; L.Relief = 0.7f;   // bases 7.6 km apart; coastal flats, inland hills
			FBuild B{ L };
			const TArray<const TCHAR*> Halls = { TEXT("factory-hall") };
			const TArray<const TCHAR*> Sheds = { TEXT("warehouse") };
			const TArray<const TCHAR*> Boxes = { TEXT("shipping-container-40ft") };
			B.Centred(Halls, 3, FVector2D(0.0, 5800.0), 0.0, -90.0, 1200.0);
			B.Centred(Sheds, 4, FVector2D(0.0, -6400.0), 0.0, 90.0, 900.0);
			// The container yard: four rows, the middle two turned a quarter turn to make alleys.
			B.Centred(Boxes, 6, FVector2D(0.0, -2000.0), 0.0, 0.0, 450.0);
			B.Centred(Boxes, 6, FVector2D(0.0, -1050.0), 0.0, 0.0, 450.0);
			B.Centred(Boxes, 5, FVector2D(-600.0, 1050.0), 0.0, 0.0, 450.0);
			B.Centred(Boxes, 5, FVector2D(-600.0, 2000.0), 0.0, 0.0, 450.0);
			for (const double X : { -6200.0, 6200.0 })
			{
				B.AddCentred(TEXT("military-guard-tower"), X, 0.0, X < 0.0 ? 0.0 : 180.0);
				B.AddCentred(TEXT("concrete-block-barricade"), X * 0.8, 450.0, 90.0);
				B.AddCentred(TEXT("concrete-block-barricade"), X * 0.8, -450.0, 90.0);
			}
			B.AddCentred(TEXT("shipping-container-40ft"), 5600.0, 3200.0, 90.0);
			B.AddCentred(TEXT("shipping-container-40ft"), -5600.0, -2900.0, 90.0);
			B.AddCentred(TEXT("pine-supply-crate"), 2400.0, 150.0, 10.0);
			B.AddCentred(TEXT("pine-supply-crate"), -2400.0, -150.0, -10.0);
			B.Bases();
			B.Site(TEXT("Harrow Docks"), 0.0, 0.0, 17000.0, 12000.0);
			B.Road(-15500.0, -4000.0, 15500.0, -4000.0, 700.0, true);   // the service road along the sheds

			// The Freight Road: 7.6 km of four-lane asphalt from the west base to the east.
			B.Path({ FVector2D(-380000, 0), FVector2D(-330000, 30000), FVector2D(-290000, 50000), FVector2D(-200000, 10000), FVector2D(-100000, -20000), FVector2D(-16000, 0),
				FVector2D(16000, 0), FVector2D(70000, 15000), FVector2D(130000, 40000), FVector2D(200000, 55000), FVector2D(270000, 0), FVector2D(330000, -20000), FVector2D(380000, 0) }, 1100.0, true);
			B.Site(TEXT("Outer Depot"), -290000.0, 50000.0, 7000.0, 6000.0);
			B.Centred({ TEXT("warehouse") }, 3, FVector2D(-290000.0, 56000.0), 0.0, -90.0, 900.0);
			B.AddCentred(TEXT("shipping-container-40ft"), -296000.0, 44500.0, 0.0);
			B.AddCentred(TEXT("shipping-container-40ft"), -286000.0, 44500.0, 0.0);
			B.Site(TEXT("Rail Yard"), -190000.0, -70000.0, 8000.0, 6000.0);
			B.Path({ FVector2D(-200000, 10000), FVector2D(-195000, -30000), FVector2D(-190000, -70000) }, 700.0, true);
			B.Centred({ TEXT("shipping-container-40ft") }, 5, FVector2D(-190000.0, -73500.0), 0.0, 0.0, 450.0);
			B.Centred({ TEXT("shipping-container-40ft") }, 5, FVector2D(-190000.0, -70500.0), 0.0, 0.0, 450.0);
			B.Centred({ TEXT("shipping-container-40ft") }, 5, FVector2D(-190000.0, -67500.0), 0.0, 0.0, 450.0);
			B.AddCentred(TEXT("warehouse"), -190000.0, -78500.0, 0.0);
			B.Site(TEXT("Refinery"), 160000.0, 100000.0, 8500.0, 7000.0);
			B.Path({ FVector2D(130000, 40000), FVector2D(145000, 70000), FVector2D(160000, 100000) }, 700.0, true);
			B.Centred({ TEXT("factory-hall") }, 2, FVector2D(160000.0, 106500.0), 0.0, -90.0, 1500.0);
			B.AddCentred(TEXT("shipping-container-40ft"), 168000.0, 94500.0, 90.0);
			B.AddCentred(TEXT("shipping-container-40ft"), 152000.0, 94500.0, 90.0);
			B.Site(TEXT("Customs Gate"), 270000.0, 0.0, 5500.0, 6000.0);
			B.Checkpoint(270000.0, 0.0, 0.0);
			B.Site(TEXT("Helipad"), 40000.0, -150000.0, 9000.0, 7000.0);
			B.Path({ FVector2D(16000, 0), FVector2D(30000, -70000), FVector2D(40000, -150000) }, 600.0, true);
			B.Outpost(46000.0, -159000.0, 90.0);
			B.Ride(TEXT("utility-helicopter"), 34000.0, -146000.0, 0.0);
			B.Ride(TEXT("light-helicopter"), 46000.0, -146000.0, 180.0);
			B.Ride(TEXT("semi-truck"), -293000.0, 62000.0, 0.0);
			B.Ride(TEXT("pickup-truck"), 262000.0, -5500.0, 180.0);
			B.Ride(TEXT("semi-truck"), 150000.0, 91000.0, 90.0);
			// Harbour channel along the docks' seaward side, then the estuary inland past the rail yard.
			B.River({ FVector2D(-380000, -90000), FVector2D(-250000, -100000), FVector2D(-190000, -70000), FVector2D(-80000, -45000),
				FVector2D(0, -25000), FVector2D(80000, -20000), FVector2D(200000, -40000), FVector2D(380000, -70000) }, 2200.0, 1400.0, 5000.0);
			// A drainage canal from the refinery downs to the estuary.
			B.River({ FVector2D(160000, 100000), FVector2D(120000, 40000), FVector2D(80000, -20000) }, 700.0, 600.0, 2000.0);
			B.Fleet(0, TEXT("pickup-truck"), TEXT("semi-truck"), TEXT("offroad-4x4"), TEXT("utility-helicopter"));
			B.Fleet(1, TEXT("tracked-infantry-fighting-vehicle"), TEXT("offroad-4x4"), TEXT("military-utility-vehicle"), TEXT("light-helicopter"));
			return L;
		}

		FLayout MakeTown()
		{
			FLayout L; L.Id = TEXT("town"); L.StartX = 400000.f; L.bMassive = true; L.Relief = 0.85f;   // bases 8 km apart; river town in rolling hills
			FBuild B{ L };
			const TArray<const TCHAR*> Blocks = { TEXT("apartment-block") };
			const TArray<const TCHAR*> Houses = { TEXT("village-house") };
			B.Centred(Blocks, 3, FVector2D(-1500.0, 4600.0), 0.0, -90.0, 1800.0);
			B.Centred(Blocks, 3, FVector2D(1500.0, -4600.0), 0.0, 90.0, 1800.0);
			B.Centred(Houses, 4, FVector2D(-5200.0, 1900.0), 0.0, -90.0, 800.0);
			B.Centred(Houses, 4, FVector2D(5200.0, -1900.0), 0.0, 90.0, 800.0);
			B.AddCentred(TEXT("hospital-building"), 0.0, 9500.0, -90.0);
			B.AddCentred(TEXT("school-building"), 0.0, -9300.0, 90.0);
			B.AddCentred(TEXT("military-guard-tower"), 0.0, 0.0, 0.0);
			for (const double X : { -3000.0, 3000.0 })
			{
				B.AddCentred(TEXT("concrete-block-barricade"), X, 500.0, 90.0);
				B.AddCentred(TEXT("concrete-block-barricade"), X, -500.0, 90.0);
				B.AddCentred(TEXT("road-barrier"), X * 1.9, 0.0, 90.0);
			}
			B.AddCentred(TEXT("sandbag-firing-position"), -800.0, 1500.0, 0.0);
			B.AddCentred(TEXT("sandbag-firing-position"), 800.0, -1500.0, 180.0);
			B.Bases();
			B.Site(TEXT("Hollow Town"), 0.0, 0.0, 17000.0, 12000.0);
			B.Road(-15500.0, 2750.0, 15500.0, 2750.0, 450.0, true);
			B.Road(-15500.0, -2750.0, 15500.0, -2750.0, 450.0, true);

			// The Old Highway: 8 km of asphalt from the west base to the east, through the town and the places around it.
			B.Path({ FVector2D(-400000, 0), FVector2D(-330000, 20000), FVector2D(-290000, 0), FVector2D(-200000, -25000), FVector2D(-120000, -10000), FVector2D(-60000, 5000),
				FVector2D(-16000, 0), FVector2D(16000, 0), FVector2D(70000, -15000), FVector2D(130000, -45000), FVector2D(190000, -50000), FVector2D(290000, 0), FVector2D(340000, 30000), FVector2D(400000, 0) }, 900.0, true);
			B.Site(TEXT("Checkpoint Alder"), -290000.0, 0.0, 5500.0, 6000.0);
			B.Checkpoint(-290000.0, 0.0, 0.0);
			B.Site(TEXT("Millbrook"), -170000.0, 45000.0, 8500.0, 7000.0);
			B.Path({ FVector2D(-200000, -25000), FVector2D(-180000, 10000), FVector2D(-170000, 45000) }, 500.0, true);
			B.Hamlet(-170000.0, 45000.0, 90.0, 4);
			B.Site(TEXT("Riverside Estates"), 140000.0, -75000.0, 9000.0, 7000.0);
			B.Path({ FVector2D(130000, -45000), FVector2D(135000, -60000), FVector2D(140000, -75000) }, 500.0, true);
			B.Hamlet(140000.0, -75000.0, 90.0, 3);
			B.Centred({ TEXT("apartment-block") }, 2, FVector2D(140000.0, -92000.0), 0.0, 90.0, 1800.0);
			B.Site(TEXT("Field Hospital"), -70000.0, 150000.0, 7500.0, 6000.0);
			B.Path({ FVector2D(-60000, 5000), FVector2D(-65000, 80000), FVector2D(-70000, 150000) }, 500.0, true);
			B.AddCentred(TEXT("hospital-building"), -70000.0, 157000.0, -90.0);
			B.Outpost(-70000.0, 143000.0, 270.0);
			B.Site(TEXT("Water Works"), 0.0, -180000.0, 7000.0, 6000.0);
			B.Path({ FVector2D(16000, 0), FVector2D(8000, -90000), FVector2D(0, -180000) }, 500.0, true);
			B.AddCentred(TEXT("factory-hall"), 0.0, -186000.0, 90.0);
			B.AddCentred(TEXT("shipping-container-40ft"), 5000.0, -176500.0, 90.0);
			B.Site(TEXT("Checkpoint Birch"), 290000.0, 0.0, 5500.0, 6000.0);
			B.Checkpoint(290000.0, 0.0, 0.0);
			B.Ride(TEXT("ambulance"), -70000.0, 150000.0 - 3500.0, 270.0);
			B.Ride(TEXT("offroad-4x4"), -287500.0, -5500.0, 0.0);
			B.Ride(TEXT("pickup-truck"), 287500.0, 5500.0, 180.0);
			B.Ride(TEXT("military-utility-vehicle"), 2000.0, -175500.0, 90.0);
			// The Hollow: a real river through Riverside Estates and past the Water Works, then east under the highway.
			B.River({ FVector2D(-400000, 80000), FVector2D(-250000, 40000), FVector2D(-100000, -20000), FVector2D(0, -90000),
				FVector2D(140000, -75000), FVector2D(220000, -60000), FVector2D(320000, -30000), FVector2D(400000, 20000) }, 1800.0, 1200.0, 4200.0);
			// Millbrook brook coming down from the northern hills into the Hollow.
			B.River({ FVector2D(-170000, 120000), FVector2D(-170000, 45000), FVector2D(-100000, -20000) }, 800.0, 650.0, 2400.0);
			B.Fleet(0, TEXT("pickup-truck"), TEXT("ambulance"), TEXT("military-utility-vehicle"), TEXT("utility-helicopter"));
			B.Fleet(1, TEXT("main-battle-tank"), TEXT("offroad-4x4"), TEXT("military-utility-vehicle"), TEXT("light-helicopter"));
			return L;
		}

		FLayout MakeTest()
		{
			FLayout L; L.Id = TEXT("test"); L.StartX = -300.f;   // both sides share one start area at this X (see StartsFor)
			FBuild B{ L };
			// A few things to stand behind, in front of and next to the dummies: the camera and its face blur see people against buildings, vehicles and open sky.
			B.AddCentred(TEXT("village-house"), 4200.0, -3600.0, 90.0);
			B.AddCentred(TEXT("village-house"), 6800.0, 3800.0, -90.0);
			B.AddCentred(TEXT("shipping-container-40ft"), 4500.0, 2200.0, 90.0);
			B.AddCentred(TEXT("concrete-block-barricade"), 2600.0, -1700.0, 90.0);
			B.AddCentred(TEXT("concrete-block-barricade"), 2600.0, 1700.0, 90.0);
			B.AddCentred(TEXT("military-guard-tower"), 9000.0, 0.0, 180.0);
			B.Ride(TEXT("pickup-truck"), -2600.0, -2600.0, 20.0);
			B.Ride(TEXT("offroad-4x4"), -2600.0, 2600.0, -20.0);
			// Twelve dummies in six rows, 11 to 59 m from the start area. Left of the line: a stander or a crouching one. Right of it: a walker or a jogger pacing across the view.
			const double Dist[6] = { 800.0, 1300.0, 2000.0, 3000.0, 4200.0, 5600.0 };
			for (int32 i = 0; i < 6; ++i)
			{
				L.Dummies.Add({ FVector2D(Dist[i], -700.0), 180.f, (i % 2 == 0) ? 0 : 1, i % ContactFactions::Count() });
				L.Dummies.Add({ FVector2D(Dist[i], 700.0), 90.f, (i % 2 == 0) ? 2 : 3, (i + 3) % ContactFactions::Count() });
			}
			return L;
		}

		/**
		 * The Training Range: an 800 x 600 m base inside earth berms. +X is downrange. The spawn yard is at the rear, the firing line at X = -24000,
		 * and the 600 m mark (X = 36000) falls just short of the backstop. Not a massive map, so it has no capture points, tickets or timer.
		 * The armory, water tower, flags and direction board are built by AContactTrainingRange.
		 */
		FLayout MakeTraining()
		{
			FLayout L; L.Id = TEXT("training"); L.StartX = -29500.f; L.bSharedStart = true;
			L.ClearHalf = FVector2D(43000.0, 33000.0);
			FBuild B{ L };
			B.Site(TEXT("Training Range"), 0.0, 0.0, 52000.0, 30000.0);

			// Earth: a 9 m backstop downrange, 4 m banks on the other three sides, and a gap at the rear for the gate.
			L.Berms.Add({ FVector2D(39500.0, -29500.0), FVector2D(39500.0, 29500.0), 900.f, 250.f, 2600.f });
			for (const double Y : { -29500.0, 29500.0 }) { L.Berms.Add({ FVector2D(-39500.0, Y), FVector2D(39500.0, Y), 400.f, 150.f, 1200.f }); }
			L.Berms.Add({ FVector2D(-39500.0, -29500.0), FVector2D(-39500.0, -2250.0), 400.f, 150.f, 1200.f });
			L.Berms.Add({ FVector2D(-39500.0, 2250.0), FVector2D(-39500.0, 29500.0), 400.f, 150.f, 1200.f });

			// The marksman hill, left of the lanes. The vehicle course at the right rear: two ramps, a mud run, and a ford with 80 cm of water in it.
			L.Berms.Add({ FVector2D(-20500.0, -19800.0), FVector2D(-20500.0, -18200.0), 900.f, 500.f, 3000.f });
			L.Berms.Add({ FVector2D(-30000.0, 17800.0), FVector2D(-30000.0, 19200.0), 200.f, 150.f, 900.f });
			L.Berms.Add({ FVector2D(-33000.0, 17800.0), FVector2D(-33000.0, 19200.0), 300.f, 150.f, 950.f });
			L.Muds.Add({ FVector2D(-35500.0, 20900.0), FVector2D(-35500.0, 23300.0), 450.f });
			L.Pits.Add({ FVector2D(-32600.0, 25500.0), FVector2D(-31400.0, 25500.0), 110.f, 380.f, 700.f });
			L.Ponds.Add({ FVector2D(-32600.0, 25500.0), FVector2D(-31400.0, 25500.0), 1100.f, -28.f });

			// Packed dirt yard, the gravel road in from the gate, the gravel road behind the firing line, and the vehicle park.
			B.Road(-34500.0, 0.0, -25700.0, 0.0, 13000.0, false); L.Roads.Last().bDirt = true;
			B.Road(-46000.0, 0.0, -34750.0, 0.0, 700.0, false);
			B.Road(-25000.0, -26000.0, -25000.0, 26000.0, 700.0, false);
			B.Road(-38000.0, 4000.0, -34350.0, 4000.0, 2800.0, false); L.Roads.Last().bDirt = true;

			// The gate.
			B.AddCentred(TEXT("sandbag-firing-position"), -38600.0, -750.0, 180.0);
			B.AddCentred(TEXT("concrete-block-barricade"), -37400.0, 650.0, 90.0);
			B.AddCentred(TEXT("concrete-block-barricade"), -36800.0, -650.0, 90.0);
			B.AddCentred(TEXT("military-guard-tower"), -37000.0, -2100.0, 180.0);

			// The camp down the right-hand side of the yard and behind it.
			B.AddCentred(TEXT("camouflage-net-on-poles"), -31800.0, 4600.0, 0.0);
			B.AddCentred(TEXT("camouflage-net-on-poles"), -31000.0, 4600.0, 0.0);
			for (int32 i = 0; i < 4; ++i) { B.AddCentred(TEXT("camping-tent"), -33600.0 + i * 350.0, -5700.0, i % 2 ? 4.0 : -3.0); }
			B.AddCentred(TEXT("shipping-container-40ft"), -32400.0, 6000.0, 0.0);
			B.AddCentred(TEXT("shipping-container-40ft"), -31000.0, 6000.0, 0.0);
			B.AddCentred(TEXT("shipping-container-40ft"), -29000.0, 6000.0, 4.0);
			B.AddCentred(TEXT("radio-mast-camp"), -35800.0, -8200.0, 0.0);
			B.AddCentred(TEXT("warehouse"), -34500.0, 12500.0, 90.0);
			for (const double X : { -30000.0, -29840.0, -29680.0 }) { B.AddCentred(TEXT("wooden-pallet"), X, 5200.0, 0.0, false); }
			B.AddCentred(TEXT("pine-supply-crate"), -28000.0, 5500.0, 12.0);
			B.AddCentred(TEXT("pine-supply-crate"), -27880.0, 5380.0, -8.0);
			B.AddCentred(TEXT("tyre-barrier"), -34600.0, 5900.0, 90.0);

			// The firing line: sandbags to rest a rifle on, with the control tower behind them.
			for (int32 i = 0; i < 12; ++i) { B.AddCentred(TEXT("sandbag-wall-straight"), -23900.0, -5500.0 + i * 1000.0, 0.0); }
			B.AddCentred(TEXT("military-guard-tower"), -26000.0, 8600.0, 0.0);
			for (const double Y : { -28000.0, 28000.0 }) { B.AddCentred(TEXT("wooden-palisade-watchtower"), -37200.0, Y * 0.95, 0.0); }

			B.Ride(TEXT("offroad-4x4"), -36500.0, 3100.0, 0.0);
			B.Ride(TEXT("pickup-truck"), -36500.0, 4000.0, 0.0);
			B.Ride(TEXT("military-utility-vehicle"), -36500.0, 4900.0, 0.0);
			return L;
		}
	}

	namespace
	{
		/** Moves the places of a massive map apart by Scale while every settlement, base and airfield keeps its own size and arrangement. */
		void SpreadLayout(FLayout& L, double Scale)
		{
			struct FAnchor { FVector2D At; double Inner = 0.0; int32 Count = 0; };
			TArray<FAnchor> Anchors;
			// Sites closer than 500 m belong to one place (the three levelled pieces of an airfield, for example) and move together.
			for (const FSite& S : L.Sites)
			{
				FAnchor* Found = nullptr;
				for (FAnchor& A : Anchors)
				{
					if (FVector2D::Distance(A.At / FMath::Max(A.Count, 1), S.At) < 50000.0) { Found = &A; break; }
				}
				if (!Found)
				{
					FAnchor A; A.At = FVector2D::ZeroVector;
					Anchors.Add(A);
					Found = &Anchors.Last();
				}
				Found->At += S.At;
				++Found->Count;
				Found->Inner = FMath::Max(Found->Inner, static_cast<double>(S.FlatRadius + S.BlendRadius) + 3000.0);
			}
			for (FAnchor& A : Anchors)
			{
				A.At /= FMath::Max(A.Count, 1);
			}
			// Sites in one cluster can sit away from its centre; keep all of each site inside the preserved area.
			for (const FSite& S : L.Sites)
			{
				FAnchor* Best = nullptr;
				double BestD = TNumericLimits<double>::Max();
				for (FAnchor& A : Anchors)
				{
					const double D = FVector2D::Distance(A.At, S.At);
					if (D < BestD) { BestD = D; Best = &A; }
				}
				if (Best) { Best->Inner = FMath::Max(Best->Inner, BestD + S.FlatRadius + S.BlendRadius + 3000.0); }
			}

			auto Warp = [&](const FVector2D& P) -> FVector2D
			{
				FVector2D Shift = FVector2D::ZeroVector;
				double Sum = 0.0;
				double Strongest = 0.0;
				for (const FAnchor& A : Anchors)
				{
					const double D = FVector2D::Distance(P, A.At);
					const double Outer = A.Inner + FMath::Max(A.Inner, 30000.0);
					const double T = FMath::Clamp((D - A.Inner) / FMath::Max(Outer - A.Inner, 1.0), 0.0, 1.0);
					const double W = 1.0 - T * T * (3.0 - 2.0 * T);
					if (W <= 0.0) { continue; }
					Shift += W * (1.0 - Scale) * (P - A.At);
					Sum += W;
					Strongest = FMath::Max(Strongest, W);
				}
				const double Global = 1.0 - Strongest;
				const double Denom = Global + Sum;
				if (Denom <= 1e-9) { return P * Scale; }
				return P * Scale + Shift / Denom;
			};

			// Long straight stretches are cut into short pieces first so a road or river follows the stretched ground between places.
			auto Subdivide = [&](auto& Segments, double Step)
			{
				using FSeg = typename std::decay_t<decltype(Segments)>::ElementType;
				TArray<FSeg> Out;
				for (const FSeg& Seg : Segments)
				{
					const int32 N = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(Seg.A, Seg.B) / Step));
					for (int32 i = 0; i < N; ++i)
					{
						FSeg Part = Seg;
						Part.A = FMath::Lerp(Seg.A, Seg.B, static_cast<double>(i) / N);
						Part.B = FMath::Lerp(Seg.A, Seg.B, static_cast<double>(i + 1) / N);
						Out.Add(Part);
					}
				}
				Segments = MoveTemp(Out);
			};
			Subdivide(L.Roads, 10000.0);
			Subdivide(L.Rivers, 10000.0);

			for (FSite& S : L.Sites) { S.At = Warp(S.At); }
			for (FPiece& P : L.Pieces) { P.At = Warp(P.At); }
			for (FRide& R : L.Rides) { R.At = Warp(R.At); }
			for (FRoad& R : L.Roads) { R.A = Warp(R.A); R.B = Warp(R.B); }
			for (FRiverSeg& R : L.Rivers) { R.A = Warp(R.A); R.B = Warp(R.B); }
			for (FDummySpot& D : L.Dummies) { D.At = Warp(D.At); }
			const FVector2D Start = Warp(FVector2D(L.StartX, 0.0));
			L.StartX = static_cast<float>(FMath::Abs(Start.X));
		}
	}

	const FLayout& GetLayout(FName Id)
	{
		// Held by pointer: callers keep the reference while other layouts are still being added, and a growing map moves its values.
		static TMap<FName, TUniquePtr<FLayout>> Cache;
		if (const TUniquePtr<FLayout>* Found = Cache.Find(Id)) { return **Found; }
		FLayout L;
		if (Id == TEXT("village")) { L = MakeVillage(); }
		else if (Id == TEXT("industrial")) { L = MakeIndustrial(); }
		else if (Id == TEXT("town")) { L = MakeTown(); }
		else if (Id == TEXT("test")) { L = MakeTest(); L.bSharedStart = true; }
		else if (Id == TEXT("training")) { L = MakeTraining(); }
		else { static const FLayout Empty; return Empty; }
		if (L.bMassive) { SpreadLayout(L, 10.0); }
		return *Cache.Add(Id, MakeUnique<FLayout>(MoveTemp(L)));
	}

	TArray<FTransform> StartsFor(FName Id, int32 Side)
	{
		const FLayout& L = GetLayout(Id);
		TArray<FTransform> Out;
		const bool bShared = L.bSharedStart;
		const double X = bShared ? L.StartX : (Side == 0 ? -L.StartX : L.StartX);
		const double Yaw = bShared ? 0.0 : (Side == 0 ? 0.0 : 180.0);
		const FMapInfo* Info = FindMap(Id);
		for (int32 i = 0; i < L.StartsPerSide; ++i)
		{
			const double Y = (i - (L.StartsPerSide - 1) * 0.5) * L.StartSpacing;
			// A massive map's bases are levelled hills: stand a capsule's height above the ground that is really there.
			const double Z = (L.bMassive && Info) ? ContactTerrain::HeightAt(Info->TerrainSeed, X, Y) + 100.0 : 100.0;
			Out.Add(FTransform(FRotator(0.0, Yaw, 0.0), FVector(X, Y, Z)));
		}
		return Out;
	}

	bool IsReserved(FName Id, double X, double Y)
	{
		const FLayout& L = GetLayout(Id);
		if (L.Pieces.Num() == 0) { return false; }
		if (FMath::Abs(X) < L.ClearHalf.X && FMath::Abs(Y) < L.ClearHalf.Y) { return true; }
		// The two start areas, wide enough to walk out of.
		const double SX = FMath::Abs(static_cast<double>(L.StartX));
		if (FMath::Abs(FMath::Abs(X) - SX) < 3200.0 && FMath::Abs(Y) < 6500.0) { return true; }
		// Circles (centre x, centre y, radius squared) around every piece and vehicle, measured once per layout.
		static TMap<FName, TArray<FVector>> Circles;
		TArray<FVector>* C = Circles.Find(Id);
		if (!C)
		{
			TArray<FVector> Built;
			for (const FPiece& P : L.Pieces)
			{
				FVector2D Half, Centre; Footprint(P.Slug, Half, Centre);
				const double R = Half.Size() + 350.0;
				const FVector2D Mid = P.At + FBuild::Rot(Centre, P.YawDeg);
				Built.Add(FVector(Mid.X, Mid.Y, R * R));
			}
			for (const FRide& R : L.Rides) { Built.Add(FVector(R.At.X, R.At.Y, 1400.0 * 1400.0)); }
			C = &Circles.Add(Id, MoveTemp(Built));
		}
		for (const FVector& Circle : *C)
		{
			const double DX = X - Circle.X, DY = Y - Circle.Y;
			if (DX * DX + DY * DY < Circle.Z) { return true; }
		}
		// Roads (and a verge either side) stay open.
		for (const FRoad& R : L.Roads)
		{
			const FVector2D AB = R.B - R.A, AP = FVector2D(X, Y) - R.A;
			const double T = FMath::Clamp(FVector2D::DotProduct(AP, AB) / FMath::Max(AB.SizeSquared(), 1.0), 0.0, 1.0);
			const double Reach = R.Width * 0.5 + 300.0;
			if (FVector2D::DistSquared(FVector2D(X, Y), R.A + AB * T) < Reach * Reach) { return true; }
		}
		return false;
	}

	bool IsCoveredByStructure(FName Id, double X, double Y)
	{
		const FLayout& L = GetLayout(Id);
		if (L.Pieces.Num() == 0) { return false; }
		static TMap<FName, TArray<FVector>> Circles;
		TArray<FVector>* C = Circles.Find(Id);
		if (!C)
		{
			TArray<FVector> Built;
			for (const FPiece& P : L.Pieces)
			{
				FVector2D Half, Centre; Footprint(P.Slug, Half, Centre);
				const double R = Half.Size() + 150.0;
				const FVector2D Mid = P.At + FBuild::Rot(Centre, P.YawDeg);
				Built.Add(FVector(Mid.X, Mid.Y, R * R));
			}
			for (const FRide& R : L.Rides) { Built.Add(FVector(R.At.X, R.At.Y, 900.0 * 900.0)); }
			C = &Circles.Add(Id, MoveTemp(Built));
		}
		for (const FVector& Circle : *C)
		{
			const double DX = X - Circle.X, DY = Y - Circle.Y;
			if (DX * DX + DY * DY < Circle.Z) { return true; }
		}
		for (const FRoad& R : L.Roads)
		{
			const FVector2D AB = R.B - R.A, AP = FVector2D(X, Y) - R.A;
			const double T = FMath::Clamp(FVector2D::DotProduct(AP, AB) / FMath::Max(AB.SizeSquared(), 1.0), 0.0, 1.0);
			const double Reach = R.Width * 0.5 + 300.0;
			if (FVector2D::DistSquared(FVector2D(X, Y), R.A + AB * T) < Reach * Reach) { return true; }
		}
		return false;
	}
}
AContactMapScenery::AContactMapScenery()
{
	PrimaryActorTick.bCanEverTick = true;   // only does anything on a massive map (grows the woods around the players)
	SetReplicates(false);   // each machine builds the weather itself; the models and vehicles it places are replicated actors
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Sign = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Sign"));
	Sign->SetupAttachment(Root);
	Sign->SetVisibility(false);
	Sign->SetCastShadow(false);
}

AContactMapScenery* AContactMapScenery::Find(const UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<AContactMapScenery> It(const_cast<UWorld*>(World)); It; ++It) { return *It; }
	return nullptr;
}

void AContactMapScenery::BeginPlay()
{
	Super::BeginPlay();
	ShapeWeather();
	BuildSign();
	BuildRoads();
	if (ContactMaps::GetLayout(Layout).bMassive)
	{
		for (TActorIterator<AContactTerrainStreamer> It(GetWorld()); It; ++It) { It->bAnchorUnattended = true; }
	}
	if (HasAuthority())
	{
		Populate();
		AContactMatchInfo::SetupFor(this);   // a massive map is a round: capture points at its named places
		ContactLogistics::SpawnMainBases(GetWorld(), Layout);
	}
}

void AContactMapScenery::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UContactVegetationSubsystem* Veg = GetWorld() ? GetWorld()->GetSubsystem<UContactVegetationSubsystem>() : nullptr;
	if (!Veg || !Veg->bStreaming) { return; }
	// The woods grow around everybody who is playing here (a client sees its own view; a server sees every player, for the trunks' collision).
	TArray<FVector> Viewers;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!PC) { continue; }
		if (PC->IsLocalController()) { FVector L; FRotator R; PC->GetPlayerViewPoint(L, R); Viewers.Add(L); }
		else if (PC->GetPawn()) { Viewers.Add(PC->GetPawn()->GetActorLocation()); }
	}
	if (Viewers.Num() == 0) { Viewers.Add(FVector::ZeroVector); }
	Veg->StreamAround(Veg->StreamSeed, Viewers, 28000.0, Veg->StreamGround, Veg->StreamExcluded);
}

double AContactMapScenery::GroundZ(double X, double Y) const
{
	if (!bSeedKnown)
	{
		bool bFound = false;
		for (TActorIterator<AContactTerrainStreamer> It(GetWorld()); It; ++It) { CachedSeed = It->Seed; bFound = true; break; }
		if (!bFound) { if (const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Layout)) { CachedSeed = Info->TerrainSeed; bFound = true; } }
		bSeedKnown = bFound;
		if (!bFound) { return 0.0; }
	}
	return ContactTerrain::HeightAt(CachedSeed, X, Y);
}

void AContactMapScenery::BuildSign()
{
	const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Layout);
	if (!Info || !Info->bTest || !Sign) { return; }
	// A big plain sign over the start area, readable from the spawn points.
	Sign->SetText(FText::FromString(TEXT("TEST")));
	Sign->SetWorldSize(520.f);
	Sign->SetHorizontalAlignment(EHTA_Center);
	Sign->SetTextRenderColor(FColor(255, 214, 40));
	Sign->SetWorldLocationAndRotation(FVector(-300.0, 0.0, 1500.0), FRotator(0.f, 180.f, 0.f));
	Sign->SetVisibility(true);
}

void AContactMapScenery::BuildRoads()
{
	const ContactMaps::FLayout& L = ContactMaps::GetLayout(Layout);
	if (L.Roads.Num() == 0 || GetNetMode() == NM_DedicatedServer || RoadMesh) { return; }
	RoadMesh = NewObject<UProceduralMeshComponent>(this, TEXT("Roads"));
	RoadMesh->SetupAttachment(GetRootComponent());
	RoadMesh->RegisterComponent();
	RoadMesh->SetCastShadow(true);

	// Sections: 0 gravel carriageway, 1 asphalt carriageway, 2 gravel shoulders, 3 asphalt edge/curb, 4 lane paint.
	if (L.bMassive) { GroundZ(0.0, 0.0); }   // resolves the terrain seed used to find the water under the roads
	auto GroundAt = [&](double X, double Y) -> double
	{
		return L.bMassive ? GroundZ(X, Y) : 0.0;
	};

	// Cross-section (5 verts / station): L-bot, L-top, crown, R-top, R-bot — thickness + camber, not a flat plane.
	constexpr int32 Cross = 5;
	auto AppendPrism = [&](TArray<FVector>& V, TArray<int32>& Tri, TArray<FVector>& Nrm, TArray<FVector2D>& UV,
		const ContactMaps::FRoad& R, double HalfW, double Thick, double Crown, double Lift)
	{
		const FVector2D Dir = (R.B - R.A).GetSafeNormal();
		if (Dir.IsNearlyZero()) { return; }
		const FVector2D Side(-Dir.Y, Dir.X);
		const double Len = FVector2D::Distance(R.A, R.B);
		const int32 Steps = FMath::Max(2, FMath::CeilToInt(Len / 280.0));
		const int32 Base = V.Num();

		// Where the road crosses a river, carry it over the water on a raised deck instead of letting it run along the riverbed.
		// The approaches rise and fall at a gentle grade so the deck joins the road on the banks without a step.
		TArray<double> Deck;
		Deck.SetNumUninitialized(Steps + 1);
		const bool bBridgeWater = L.bMassive && bSeedKnown;
		for (int32 i = 0; i <= Steps; ++i)
		{
			const FVector2D C = R.A + Dir * (Len * i / Steps);
			double Top = GroundAt(C.X, C.Y) + Lift;
			if (bBridgeWater)
			{
				for (const double Across : { -HalfW, 0.0, HalfW })
				{
					const FVector2D P = C + Side * Across;
					const double Ground = GroundAt(P.X, P.Y);
					double WaterZ = 0.0;
					if (ContactTerrain::WaterLevelAt(CachedSeed, P.X, P.Y, Ground, WaterZ) && WaterZ > Ground - 5.0)
					{
						Top = FMath::Max(Top, WaterZ + 180.0);
					}
				}
			}
			Deck[i] = Top;
		}
		if (bBridgeWater)
		{
			const double MaxRise = (Len / Steps) * 0.08;
			for (int32 i = 1; i <= Steps; ++i) { Deck[i] = FMath::Max(Deck[i], Deck[i - 1] - MaxRise); }
			for (int32 i = Steps - 1; i >= 0; --i) { Deck[i] = FMath::Max(Deck[i], Deck[i + 1] - MaxRise); }
		}

		for (int32 i = 0; i <= Steps; ++i)
		{
			const double Dist = Len * i / Steps;
			const FVector2D C = R.A + Dir * Dist;
			const FVector2D L2 = C - Side * HalfW;
			const FVector2D R2 = C + Side * HalfW;
			const double Top = Deck[i];
			const double Bot = Top - Thick;
			const FVector Pts[Cross] = {
				FVector(L2.X, L2.Y, Bot),
				FVector(L2.X, L2.Y, Top),
				FVector(C.X, C.Y, Top + Crown),
				FVector(R2.X, R2.Y, Top),
				FVector(R2.X, R2.Y, Bot),
			};
			const FVector Ns[Cross] = {
				(-FVector(Side.X, Side.Y, 0.f)).GetSafeNormal(),
				FVector::UpVector,
				FVector::UpVector,
				FVector::UpVector,
				FVector(Side.X, Side.Y, 0.f).GetSafeNormal(),
			};
			const double USpan = FMath::Max(HalfW * 2.0, 1.0);
			const FVector2D UVs[Cross] = {
				FVector2D(0.0, Dist / 250.0),
				FVector2D(0.0, Dist / 250.0),
				FVector2D(0.5, Dist / 250.0),
				FVector2D(USpan / 250.0, Dist / 250.0),
				FVector2D(USpan / 250.0, Dist / 250.0),
			};
			for (int32 k = 0; k < Cross; ++k) { V.Add(Pts[k]); Nrm.Add(Ns[k]); UV.Add(UVs[k]); }
			if (i > 0)
			{
				const int32 A0 = Base + (i - 1) * Cross;
				const int32 B0 = Base + i * Cross;
				auto Quad = [&](int32 A, int32 B, int32 C, int32 D)
				{
					Tri.Append({ A, B, C, A, C, D });
					Tri.Append({ A, C, B, A, D, C });   // both windings so underside/sides read from either face
				};
				// Top deck (L-top, crown, R-top).
				Quad(A0 + 1, B0 + 1, B0 + 2, A0 + 2);
				Quad(A0 + 2, B0 + 2, B0 + 3, A0 + 3);
				// Left wall, right wall, underside.
				Quad(A0 + 0, B0 + 0, B0 + 1, A0 + 1);
				Quad(A0 + 3, B0 + 3, B0 + 4, A0 + 4);
				Quad(A0 + 0, A0 + 4, B0 + 4, B0 + 0);
			}
		}
		// Cap the ends so the slab reads as a solid volume.
		if (Steps >= 1)
		{
			const int32 S0 = Base;
			const int32 S1 = Base + Steps * Cross;
			Tri.Append({ S0 + 0, S0 + 1, S0 + 2, S0 + 0, S0 + 2, S0 + 3, S0 + 0, S0 + 3, S0 + 4 });
			Tri.Append({ S1 + 0, S1 + 2, S1 + 1, S1 + 0, S1 + 3, S1 + 2, S1 + 0, S1 + 4, S1 + 3 });
		}
	};

	struct FPass { TArray<FVector> V; TArray<int32> T; TArray<FVector> N; TArray<FVector2D> UV; };
	FPass Passes[6];

	for (const ContactMaps::FRoad& R : L.Roads)
	{
		if (R.bDirt)
		{
			// Packed earth: a skin just over the ground and just under the gravel, with a ragged edge that sinks into the worn grass around it.
			FPass& P = Passes[5];
			const FVector2D Dir = (R.B - R.A).GetSafeNormal(), Side(-Dir.Y, Dir.X);
			const double Len = FVector2D::Distance(R.A, R.B), Half = R.Width * 0.5;
			const int32 Steps = FMath::Max(2, FMath::CeilToInt(Len / 150.0));
			const int32 Base = P.V.Num();
			for (int32 i = 0; i <= Steps; ++i)
			{
				const FVector2D C = R.A + Dir * (Len * i / Steps);
				auto Ragged = [&](double S) { return FMath::PerlinNoise1D(static_cast<float>(i * 0.21 + S * 37.0)) * 220.0 + FMath::PerlinNoise1D(static_cast<float>(i * 0.83 + S * 11.0)) * 70.0; };
				const double Left = Half + Ragged(1.0), Right = Half + Ragged(2.0);
				const double Across[4] = { -Left - 60.0, -Left, Right, Right + 60.0 };
				for (int32 k = 0; k < 4; ++k)
				{
					const FVector2D At = C + Side * Across[k];
					P.V.Add(FVector(At.X, At.Y, (k == 0 || k == 3) ? -2.0 : 3.0));
					P.N.Add(FVector::UpVector);
					P.UV.Add(At / 250.0);
				}
				if (i == 0) { continue; }
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 A = Base + (i - 1) * 4 + k, B = Base + i * 4 + k;
					P.T.Append({ A, B, B + 1, A, B + 1, A + 1, A, B + 1, B, A, A + 1, B + 1 });
				}
			}
			continue;
		}
		const bool bAsp = R.bAsphalt;
		const double Half = R.Width * 0.5;
		const double Thick = bAsp ? 18.0 : 14.0;
		const double Crown = bAsp ? 4.5 : 2.5;
		const double Lift = bAsp ? 8.0 : 6.0;
		AppendPrism(Passes[bAsp ? 1 : 0].V, Passes[bAsp ? 1 : 0].T, Passes[bAsp ? 1 : 0].N, Passes[bAsp ? 1 : 0].UV,
			R, Half, Thick, Crown, Lift);

		// Soft shoulders outside the carriageway.
		const double Shoulder = FMath::Clamp(R.Width * 0.22, 80.0, 220.0);
		ContactMaps::FRoad ShoulderL = R;
		ContactMaps::FRoad ShoulderR = R;
		// Build shoulders as offset parallel strips by temporarily widening via centre shift in AppendPrism — use half-width strips.
		{
			const FVector2D Dir = (R.B - R.A).GetSafeNormal();
			const FVector2D Side(-Dir.Y, Dir.X);
			const FVector2D Off = Side * (Half + Shoulder * 0.5);
			ShoulderL.A = R.A - Off; ShoulderL.B = R.B - Off; ShoulderL.Width = static_cast<float>(Shoulder);
			ShoulderR.A = R.A + Off; ShoulderR.B = R.B + Off; ShoulderR.Width = static_cast<float>(Shoulder);
			AppendPrism(Passes[2].V, Passes[2].T, Passes[2].N, Passes[2].UV, ShoulderL, Shoulder * 0.5, 10.0, 1.0, Lift - 3.0);
			AppendPrism(Passes[2].V, Passes[2].T, Passes[2].N, Passes[2].UV, ShoulderR, Shoulder * 0.5, 10.0, 1.0, Lift - 3.0);
		}

		if (bAsp)
		{
			// Concrete curb strips along asphalt edges.
			const FVector2D Dir = (R.B - R.A).GetSafeNormal();
			const FVector2D Side(-Dir.Y, Dir.X);
			const double CurbW = 18.0;
			ContactMaps::FRoad CurbL = R, CurbR = R;
			const FVector2D COff = Side * (Half + CurbW * 0.35);
			CurbL.A = R.A - COff; CurbL.B = R.B - COff; CurbL.Width = static_cast<float>(CurbW);
			CurbR.A = R.A + COff; CurbR.B = R.B + COff; CurbR.Width = static_cast<float>(CurbW);
			AppendPrism(Passes[3].V, Passes[3].T, Passes[3].N, Passes[3].UV, CurbL, CurbW * 0.5, 22.0, 0.0, Lift + 4.0);
			AppendPrism(Passes[3].V, Passes[3].T, Passes[3].N, Passes[3].UV, CurbR, CurbW * 0.5, 22.0, 0.0, Lift + 4.0);

			// Centre lane paint (thin raised plaster strip).
			ContactMaps::FRoad Paint = R;
			Paint.Width = 12.f;
			AppendPrism(Passes[4].V, Passes[4].T, Passes[4].N, Passes[4].UV, Paint, 6.0, 2.0, 0.0, Lift + Crown + 1.5);
		}
	}

	auto Emit = [&](int32 Section, FPass& P, UMaterialInterface* Mat)
	{
		if (P.V.Num() == 0 || !Mat) { return; }
		RoadMesh->CreateMeshSection(Section, P.V, P.T, P.N, P.UV, TArray<FColor>(), TArray<FProcMeshTangent>(), true);
		RoadMesh->SetMaterial(Section, Mat);
	};
	Emit(0, Passes[0], ContactMaterials::ForSurface(EContactSurface::Gravel));
	Emit(1, Passes[1], ContactMaterials::ForSurface(EContactSurface::Asphalt));
	Emit(2, Passes[2], ContactMaterials::ForSurface(EContactSurface::Gravel));
	Emit(3, Passes[3], ContactMaterials::ForSurface(EContactSurface::Concrete));
	Emit(4, Passes[4], LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_Plaster.MI_Plaster"), nullptr, LOAD_NoWarn | LOAD_Quiet));

	Emit(5, Passes[5], ContactMaterials::ForSurface(EContactSurface::Sand));   // the Soil texture is mossy forest floor

	RoadMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	RoadMesh->SetCollisionResponseToAllChannels(ECR_Block);
	RoadMesh->BodyInstance.SetPhysMaterialOverride(ContactMaterials::PhysicalFor(L.Roads[0].bAsphalt ? EContactSurface::Asphalt : EContactSurface::Gravel));
}

void AContactMapScenery::ShapeWeather()
{
	AContactWeatherActor* Weather = nullptr;
	for (TActorIterator<AContactWeatherActor> It(GetWorld()); It; ++It) { Weather = *It; break; }
	if (!Weather) { return; }
	FContactWeatherSettings S = Weather->Settings;
	if (Layout == TEXT("village")) { S.Seed = 7; S.StartHour = 7.4f; S.InitialState = EContactWeatherState::PartlyCloudy; S.BaseTemperatureC = 8.f; S.DayOfYear = 120; }
	else if (Layout == TEXT("industrial")) { S.Seed = 31; S.StartHour = 15.0f; S.InitialState = EContactWeatherState::PartlyCloudy; S.BaseTemperatureC = 12.f; S.DayOfYear = 255; }
	else if (Layout == TEXT("town")) { S.Seed = 53; S.StartHour = 13.f; S.InitialState = EContactWeatherState::Rain; S.BaseTemperatureC = 10.f; S.DayOfYear = 300; }
	else if (Layout == TEXT("test")) { S.Seed = 5; S.StartHour = 12.f; S.InitialState = EContactWeatherState::Clear; S.TimeScale = 0.f; S.StateChangeMinutes = 100000.f; }
	else if (Layout == TEXT("training")) { S.Seed = 11; S.StartHour = 10.f; S.InitialState = EContactWeatherState::Clear; S.TimeScale = 0.f; S.StateChangeMinutes = 100000.f; }
	else { return; }
	// Explicit command-line weather (captures, server operators) wins over the map's own time and weather.
	{
		FString Name; float Value = 0.f;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeather="), Name))
		{
			for (int32 i = 0; i < static_cast<int32>(EContactWeatherState::Count); ++i)
			{
				if (Name.Equals(LexToString(static_cast<EContactWeatherState>(i)), ESearchCase::IgnoreCase)) { S.InitialState = static_cast<EContactWeatherState>(i); }
			}
		}
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeatherHour="), Value)) { S.StartHour = Value; }
		if (FParse::Value(FCommandLine::Get(), TEXT("-ContactWeatherTemp="), Value)) { S.BaseTemperatureC = Value; }
		if (FParse::Param(FCommandLine::Get(), TEXT("ContactWeatherHold"))) { S.StateChangeMinutes = 100000.f; }
	}
	Weather->Settings = S;
	Weather->Model.Configure(S);
	Weather->ApplyToScene();
}

void AContactMapScenery::Populate()
{
	UWorld* World = GetWorld();
	if (!World || bPopulated) { return; }
	bPopulated = true;
	const ContactMaps::FLayout& L = ContactMaps::GetLayout(Layout);
	auto Ground = [this, &L](double X, double Y) { return L.bMassive ? GroundZ(X, Y) : 0.0; };
	for (const ContactMaps::FPiece& P : L.Pieces)
	{
		const FTransform At(FRotator(0.f, P.YawDeg, 0.f), FVector(P.At.X, P.At.Y, Ground(P.At.X, P.At.Y)));
		// Houses / apartments: unique hollow procedural shells (enterable) so no two are the same.
		if (P.Slug == TEXT("village-house") || P.Slug == TEXT("apartment-block"))
		{
			const int32 Seed = HashCombine(GetTypeHash(Layout), HashCombine(GetTypeHash(P.At.X), HashCombine(GetTypeHash(P.At.Y), GetTypeHash(P.YawDeg))));
			const bool bApt = P.Slug == TEXT("apartment-block");
			if (AContactProcBuilding::Spawn(World, At, Seed == 0 ? 1 : Seed, bApt)) { ++PlacedPieces; }
			continue;
		}
		if (AContactModelProp::Create(World, P.Slug, At, P.bBlocks)) { ++PlacedPieces; }
	}
	for (const ContactMaps::FRide& R : L.Rides)
	{
		if (AContactVehicle::SpawnVehicle(World, R.Slug, FVector(R.At.X, R.At.Y, Ground(R.At.X, R.At.Y)), FRotator(0.f, R.YawDeg, 0.f))) { ++PlacedRides; }
	}
	for (const ContactMaps::FDummySpot& D : L.Dummies)
	{
		if (AContactTestDummy::Spawn(World, FVector(D.At.X, D.At.Y, 0.0), D.YawDeg, static_cast<EContactDummyBehaviour>(D.Behaviour), D.Faction)) { ++PlacedDummies; }
	}
	const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Layout);
	if (Info && Info->bTraining) { World->SpawnActor<AContactTrainingRange>(FVector::ZeroVector, FRotator::ZeroRotator); }
	UE_LOG(LogContact, Display, TEXT("CONTACT: map '%s' placed %d models, %d vehicles, %d unarmed non-combatant dummies"), *Layout.ToString(), PlacedPieces, PlacedRides, PlacedDummies);
}
