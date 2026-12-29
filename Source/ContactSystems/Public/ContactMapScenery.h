// CONTACT - ContactSystems: the playable maps and what stands on them.
//
// A map is a streamed-terrain level (its own noise seed and weather) plus one AContactMapScenery actor that names a layout. The layout is a
// pure data table (ContactMaps::GetLayout): imported building models, cover, vehicles and the two start areas. It is deterministic, so a
// client, a server and the test suite all read the same coordinates. Nothing here spawns a combatant; the only AI anywhere is the unarmed
// non-combatant dummies of the TEST map (ContactTestDummy.h).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactMapScenery.generated.h"

namespace ContactMaps
{
	/** One entry of the menu's map list. */
	struct FMapInfo
	{
		FName Id;                    // "village"
		const TCHAR* Title;          // "Kestrel Ridge"
		const TCHAR* Blurb;          // one line for the menu
		const TCHAR* Path;           // "/Game/Maps/L_Kestrel"
		bool bScenery = false;       // has an AContactMapScenery layout
		bool bTest = false;          // the TEST map (unarmed non-combatant dummies)
		int32 TerrainSeed = 20260612;
		bool bTraining = false;      // the solo Training Range: its own main-menu entry, never hosted or voted for
		/** A map a match can be played on: listed under PLAY and offered in the map vote. */
		bool InRotation() const { return bScenery && !bTest && !bTraining; }
	};

	CONTACTSYSTEMS_API const TArray<FMapInfo>& Maps();
	CONTACTSYSTEMS_API const FMapInfo* FindMap(FName Id);

	struct FPiece { FString Slug; FVector2D At; float YawDeg = 0.f; bool bBlocks = true; };
	struct FRide { FString Slug; FVector2D At; float YawDeg = 0.f; };
	/** One straight stretch of road. Segments with the same Path (>= 0) are consecutive stretches of one long road that the terrain is graded for. */
	struct FRoad { FVector2D A; FVector2D B; float Width = 700.f; bool bAsphalt = false; int32 Path = -1; bool bDirt = false; };
	/** A bank of earth raised out of the terrain along a line (cm): a range's backstop and boundary. */
	struct FBerm { FVector2D A; FVector2D B; float Height = 400.f; float CrestHalfWidth = 150.f; float SlopeWidth = 1200.f; };
	/** Standing water or mud along a line, HalfW either side of it. Level is the water's surface (world Z; unused for mud). */
	struct FPool { FVector2D A; FVector2D B; float HalfW = 400.f; float Level = -25.f; };
	/** One straight stretch of a named river / creek carved into the height field (cm). */
	struct FRiverSeg { FVector2D A; FVector2D B; float HalfW = 1400.f; float Depth = 900.f; float Blend = 3200.f; };
	struct FDummySpot { FVector2D At; float YawDeg = 0.f; int32 Behaviour = 0; int32 Faction = 0; };
	/** A place the terrain is levelled for (a base, a village, a farm, an airfield): flat within FlatRadius, easing back to the hills over BlendRadius. cm. */
	struct FSite { FName Name; FVector2D At; float FlatRadius = 6000.f; float BlendRadius = 5000.f; bool bBase = false; };

	struct FLayout
	{
		FName Id;
		/** A massive map: bases kilometres apart, vehicles and helicopters are how you cross it. */
		bool bMassive = false;
		/** Scales the terrain's hills so roads can be graded across them (1 = untouched). */
		float Relief = 1.f;
		TArray<FSite> Sites;         // the levelled places (also the map's named locations)
		int32 PathCount = 0;
		TArray<FPiece> Pieces;       // buildings, cover and loose props, ground level (z comes from the terrain)
		TArray<FRide> Rides;         // drivable vehicles
		TArray<FRoad> Roads;         // flat strips laid just over the terrain (gravel or asphalt)
		TArray<FRiverSeg> Rivers;    // carved watercourses (hills/mountains stay; bases still flatten on top)
		TArray<FDummySpot> Dummies;  // TEST map only
		TArray<FBerm> Berms;         // banks of earth (the training range)
		TArray<FBerm> Pits;          // the same shapes dug out of the ground instead
		TArray<FPool> Ponds;         // shallow standing water (put it in a pit)
		TArray<FPool> Muds;          // ground that is mud
		FVector2D ClearHalf = FVector2D::ZeroVector;   // no trees within this half-size rectangle round the origin (0: only keep them off the pieces)
		bool bSharedStart = false;   // both sides start together, facing +X
		float StartX = 12000.f;      // side 0 starts at -StartX, side 1 at +StartX (cm)
		float StartSpacing = 650.f;  // between neighbouring starts
		int32 StartsPerSide = 8;
	};

	/** The layout of a scenery map; an empty layout (no pieces) for an unknown id. */
	CONTACTSYSTEMS_API const FLayout& GetLayout(FName Id);

	/** Player start transforms for a side (0 or 1). Ground is the terrain's flat plateau, so Z is a fixed capsule height. */
	CONTACTSYSTEMS_API TArray<FTransform> StartsFor(FName Id, int32 Side);

	/** Ground footprint half-extents (cm) of a model, from its measured bounds, and where the footprint's centre lies relative to its origin. */
	CONTACTSYSTEMS_API void Footprint(const FString& Slug, FVector2D& OutHalf, FVector2D& OutCentre);

	/** True where vegetation must not grow: under any piece, vehicle or start area of the layout. */
	CONTACTSYSTEMS_API bool IsReserved(FName Id, double X, double Y);

	/** True under any piece, vehicle or road of the layout. Open ground in the start areas is allowed, so grass blades can cover it. */
	CONTACTSYSTEMS_API bool IsCoveredByStructure(FName Id, double X, double Y);
}

/** Placed once in a scenery level. Builds the layout on the server (models and vehicles replicate) and shapes the weather on every machine. */
UCLASS()
class CONTACTSYSTEMS_API AContactMapScenery : public AActor
{
	GENERATED_BODY()

public:
	AContactMapScenery();

	/** ContactMaps id of the layout ("village", "industrial", "town", "training", "test"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contact|Map")
	FName Layout = TEXT("village");

	/** The text over the TEST map's start area. */
	UPROPERTY() TObjectPtr<class UTextRenderComponent> Sign;
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> RoadMesh;

	int32 GetPlacedPieceCount() const { return PlacedPieces; }
	int32 GetPlacedRideCount() const { return PlacedRides; }
	int32 GetPlacedDummyCount() const { return PlacedDummies; }

	/** Ground height (cm) under a point of this map's terrain (0 when the world has no terrain and the map is not one that grades it). */
	double GroundZ(double X, double Y) const;

	/** Finds the scenery actor of a world (nullptr when it is a terrain-only or range level). */
	static AContactMapScenery* Find(const UWorld* World);

	/** Server: puts the layout's models, vehicles and (TEST map) dummies into the world. Idempotent. Public so tests can run it without play. */
	void Populate();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	void ShapeWeather();
	void BuildSign();
	void BuildRoads();

	mutable int32 CachedSeed = 0;
	mutable bool bSeedKnown = false;
	bool bPopulated = false;
	int32 PlacedPieces = 0;
	int32 PlacedRides = 0;
	int32 PlacedDummies = 0;
};
