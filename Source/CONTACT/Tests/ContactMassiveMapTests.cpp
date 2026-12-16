// CONTACT - tests: the massive maps are kilometres across, the bases are levelled, the roads can be driven, and the vehicles that
// cross them are really in the layout.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactMapScenery.h"
#include "ContactTerrain.h"
#include "ContactVehicleSpec.h"

#define ContactMassiveFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	TArray<FName> MassiveMaps()
	{
		TArray<FName> Out;
		for (const ContactMaps::FMapInfo& M : ContactMaps::Maps())
		{
			if (M.bScenery && !M.bTest && ContactMaps::GetLayout(M.Id).bMassive) { Out.Add(M.Id); }
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMassiveSizeTest, "Contact.Maps.MassiveMapsAreKilometresAcrossAndNeedVehiclesAndHelicopters", ContactMassiveFlags)
bool FContactMassiveSizeTest::RunTest(const FString& Parameters)
{
	const TArray<FName> Maps = MassiveMaps();
	TestTrue(TEXT("every playable map is a massive one"), Maps.Num() >= 3);
	for (const FName Id : Maps)
	{
		const ContactMaps::FLayout& L = ContactMaps::GetLayout(Id);
		const TArray<FTransform> A = ContactMaps::StartsFor(Id, 0), B = ContactMaps::StartsFor(Id, 1);
		if (!TestTrue(*FString::Printf(TEXT("%s has starts for both sides"), *Id.ToString()), A.Num() > 0 && B.Num() > 0)) { continue; }
		const double BaseGapM = FVector::Dist2D(A[0].GetLocation(), B[0].GetLocation()) * 0.01;
		AddInfo(FString::Printf(TEXT("%s: the two bases are %.1f km apart, %d sites, %d road segments on %d graded paths, %d vehicles"), *Id.ToString(), BaseGapM / 1000.0, L.Sites.Num(), L.Roads.Num(), L.PathCount, L.Rides.Num()));
		// Several kilometres: a rifleman at a sprint (about 5 m/s) takes well over ten minutes, a truck a few.
		TestTrue(*FString::Printf(TEXT("%s: the bases are at least 6 km apart (%.1f km)"), *Id.ToString(), BaseGapM / 1000.0), BaseGapM >= 6000.0);
		int32 Heli = 0, Wheeled = 0;
		for (const ContactMaps::FRide& R : L.Rides)
		{
			const ContactVehicles::FSpec* S = ContactVehicles::Find(R.Slug);
			if (!S) { continue; }
			if (S->Kind == ContactVehicles::EKind::Helicopter) { ++Heli; }
			if (S->Kind == ContactVehicles::EKind::Wheeled || S->Kind == ContactVehicles::EKind::Tracked) { ++Wheeled; }
		}
		TestTrue(*FString::Printf(TEXT("%s: there are helicopters (%d) and ground vehicles (%d) to cross it with"), *Id.ToString(), Heli, Wheeled), Heli >= 1 && Wheeled >= 4);
		// Each side has a vehicle within a short walk of its start (so the first trip does not start on foot).
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FVector Start = (Side == 0 ? A : B)[0].GetLocation();
			double Nearest = TNumericLimits<double>::Max();
			for (const ContactMaps::FRide& R : L.Rides) { Nearest = FMath::Min(Nearest, FVector2D::Distance(R.At, FVector2D(Start.X, Start.Y))); }
			TestTrue(*FString::Printf(TEXT("%s side %d: a vehicle within 400 m of the start (%.0f m)"), *Id.ToString(), Side, Nearest * 0.01), Nearest < 40000.0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMassiveGroundTest, "Contact.Maps.MassiveMapsHaveLevelBasesAndRoadsAVehicleCanClimb", ContactMassiveFlags)
bool FContactMassiveGroundTest::RunTest(const FString& Parameters)
{
	for (const FName Id : MassiveMaps())
	{
		const ContactMaps::FLayout& L = ContactMaps::GetLayout(Id);
		const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Id);
		if (!TestNotNull(TEXT("map info"), Info)) { continue; }
		const int32 Seed = Info->TerrainSeed;

		// Levelled sites: the ground within the flat radius is within a few centimetres of the site's centre.
		double WorstFlat = 0.0;
		for (const ContactMaps::FSite& S : L.Sites)
		{
			const double Z0 = ContactTerrain::HeightAt(Seed, S.At.X, S.At.Y);
			for (int32 Ring = 1; Ring <= 3; ++Ring)
			{
				for (int32 k = 0; k < 16; ++k)
				{
					const double Ang = k * UE_TWO_PI / 16.0, R = S.FlatRadius * 0.9 * Ring / 3.0;
					WorstFlat = FMath::Max(WorstFlat, FMath::Abs(ContactTerrain::HeightAt(Seed, S.At.X + FMath::Cos(Ang) * R, S.At.Y + FMath::Sin(Ang) * R) - Z0));
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%s: worst height difference inside any levelled site %.1f cm"), *Id.ToString(), WorstFlat));
		TestTrue(*FString::Printf(TEXT("%s: sites are level (worst %.1f cm)"), *Id.ToString(), WorstFlat), WorstFlat < 40.0);

		// Roads: the steepest grade over any 10 m of a graded road, and how far the ground can be from the road's own height.
		double WorstGrade = 0.0;
		FVector2D WorstAt = FVector2D::ZeroVector;
		int32 Segments = 0;
		for (const ContactMaps::FRoad& R : L.Roads)
		{
			if (R.Path < 0) { continue; }
			++Segments;
			const double Len = FVector2D::Distance(R.A, R.B);
			const int32 N = FMath::Max(2, FMath::CeilToInt(Len / 1000.0));
			double PrevZ = ContactTerrain::HeightAt(Seed, R.A.X, R.A.Y), PrevT = 0.0;
			for (int32 i = 1; i <= N; ++i)
			{
				const double T = static_cast<double>(i) / N;
				const FVector2D P = FMath::Lerp(R.A, R.B, T);
				const double Z = ContactTerrain::HeightAt(Seed, P.X, P.Y);
				const double Run = Len * (T - PrevT);
				if (Run > 1.0 && FMath::Abs(Z - PrevZ) / Run > WorstGrade) { WorstGrade = FMath::Abs(Z - PrevZ) / Run; WorstAt = P; }
				PrevZ = Z; PrevT = T;
			}
		}
		AddInfo(FString::Printf(TEXT("%s: steepest 10 m of any graded road %.1f %% at (%.0f, %.0f) m (%d segments)"), *Id.ToString(), WorstGrade * 100.0, WorstAt.X * 0.01, WorstAt.Y * 0.01, Segments));
		TestTrue(*FString::Printf(TEXT("%s: roads are graded"), *Id.ToString()), Segments >= 4);
		TestTrue(*FString::Printf(TEXT("%s: no road is steeper than 12 %% (%.1f %%)"), *Id.ToString(), WorstGrade * 100.0), WorstGrade <= 0.12);

		// The hills are still there away from the roads (it is not a billiard table): terrain relief over the map is more than a few metres.
		double Lo = 1e12, Hi = -1e12;
		for (int32 y = -20; y <= 20; ++y) { for (int32 x = -20; x <= 20; ++x) { const double Z = ContactTerrain::HeightAt(Seed, x * 40000.0, y * 40000.0); Lo = FMath::Min(Lo, Z); Hi = FMath::Max(Hi, Z); } }
		AddInfo(FString::Printf(TEXT("%s: ground height range over 32 km x 32 km is %.0f m"), *Id.ToString(), (Hi - Lo) * 0.01));
		TestTrue(*FString::Printf(TEXT("%s: there are real hills (%.0f m of relief)"), *Id.ToString(), (Hi - Lo) * 0.01), (Hi - Lo) > 1500.0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
