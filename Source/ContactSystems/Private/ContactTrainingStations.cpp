// CONTACT - ContactSystems: the ten stations of the Training Range. Each has a sign, and a terminal with buttons that answer the interact key.
//
// +X is downrange, the firing line is at X = -24000, and the player looks along +X, so left is -Y. A terminal's own +X is the side it is read from.
// Everything here is a board on a hinge, an empty vehicle or an unpossessed casualty: there is no AI on the range.

#include "ContactTrainingRange.h"
#include "ContactBuild.h"
#include "ContactLog.h"
#include "ContactLogistics.h"
#include "ContactMapScenery.h"
#include "ContactMedical.h"
#include "ContactMeshKit.h"
#include "ContactModelProp.h"
#include "ContactModels.h"
#include "ContactMovementComponent.h"
#include "ContactRangeTarget.h"
#include "ContactSoldier.h"
#include "ContactTerrain.h"
#include "ContactVehicle.h"
#include "Components/BoxComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"

namespace
{
	const FColor kWhite(238, 236, 224), kGold(255, 190, 60);
	constexpr double kLine = -24000.0;
	constexpr float kToShooter = 180.f;

	double GroundAt(double X, double Y)
	{
		static const int32 Seed = ContactMaps::FindMap(TEXT("training"))->TerrainSeed;
		return ContactTerrain::HeightAt(Seed, X, Y);
	}
	FVector OnGround(double X, double Y) { return FVector(X, Y, GroundAt(X, Y)); }

	/** A stock model with the middle of its footprint at (X, Y). */
	void Prop(UWorld* World, const TCHAR* Slug, double X, double Y, double YawDeg)
	{
		if (!ContactAssets::HasModel(Slug)) { return; }
		FVector2D Half, Centre;
		ContactMaps::Footprint(Slug, Half, Centre);
		const FVector Off = FRotator(0.0, YawDeg, 0.0).RotateVector(FVector(Centre.X, Centre.Y, 0.0));
		AContactModelProp::Create(World, Slug, FTransform(FRotator(0.0, YawDeg, 0.0), OnGround(X, Y) - Off), true);
	}

	void Block(FContactMeshSection& S, const FVector& Min, const FVector& Max) { S.AddBox(FTransform((Min + Max) * 0.5), (Max - Min) * 0.5); }

	const TCHAR* Offset(double V, const TCHAR* Plus, const TCHAR* Minus) { return V >= 0.0 ? Plus : Minus; }
}

struct AContactTrainingRange::FStations
{
	/** Targets that share a terminal: all standing, or showing themselves a few at a time. */
	struct FGroup
	{
		struct FOne { TWeakObjectPtr<AContactRangeTarget> Board; int32 Metres = 0; double DownAt = 0.0, UpUntil = 0.0; };
		struct FBand { FString Name; int32 Near = 0, Far = 100000; };
		TArray<FOne> All;
		TArray<FBand> Bands = { { TEXT("ALL"), 0, 100000 } };
		int32 Band = 0;
		bool bPopUp = false;
		float ReturnAfter = 0.f;   // standing targets come back after this long; 0 = they stay down until RESET
		int32 Hits = 0, Shown = 0;
		double NextPop = 0.0;

		bool InBand(const FOne& O) const { return O.Metres >= Bands[Band].Near && O.Metres <= Bands[Band].Far; }
		void Reset(double Now)
		{
			Hits = Shown = 0;
			NextPop = Now + 2.0;
			for (FOne& O : All) { if (AContactRangeTarget* T = O.Board.Get()) { T->ClearHits(); T->SetUp(!bPopUp && InBand(O)); } }
		}
		void Tick(double Now)
		{
			for (FOne& O : All)
			{
				AContactRangeTarget* T = O.Board.Get();
				if (!T || !InBand(O)) { continue; }
				if (bPopUp) { if (T->IsUp() && Now > O.UpUntil) { T->SetUp(false); } }
				else if (!T->IsUp() && ReturnAfter > 0.f && Now - O.DownAt > ReturnAfter) { T->SetUp(true); }
			}
			if (!bPopUp || Now < NextPop) { return; }
			NextPop = Now + FMath::FRandRange(1.5, 3.5);
			TArray<FOne*> Hidden;
			for (FOne& O : All) { if (O.Board.IsValid() && InBand(O) && !O.Board->IsUp() && Now - O.DownAt > 1.5) { Hidden.Add(&O); } }
			if (Hidden.Num() == 0) { return; }
			FOne* Next = Hidden[FMath::RandRange(0, Hidden.Num() - 1)];
			Next->Board->SetUp(true);
			Next->UpUntil = Now + 4.0 + Next->Metres * 0.01;   // longer the further off it is
			++Shown;
		}
		int32 CountUp() const { int32 N = 0; for (const FOne& O : All) { N += O.Board.IsValid() && O.Board->IsUp() ? 1 : 0; } return N; }
		int32 CountInBand() const { int32 N = 0; for (const FOne& O : All) { N += InBand(O) ? 1 : 0; } return N; }
		FString Score() const
		{
			return bPopUp ? FString::Printf(TEXT("HIT %d OF %d SHOWN"), Hits, Shown) : FString::Printf(TEXT("HITS %d     STANDING %d OF %d"), Hits, CountUp(), CountInBand());
		}
	};

	// 2 zeroing
	struct FBench { TWeakObjectPtr<AContactRangeTarget> Paper; UProceduralMeshComponent* Plot = nullptr; FName Terminal; double Y = 0.0; int32 Metres = 25; };
	FBench Benches[6];
	// 3, 4, 5, 6 and the gunnery lane of 9
	FGroup Lanes, Movers, Hill, Guns, Pits, Launchers, Gunnery, Samples;
	int32 MoverSpeed = 1;
	// 7 anti-armor
	struct FHulk { const TCHAR* Slug; const TCHAR* Name; double X, Y; float Yaw; TWeakObjectPtr<AContactVehicle> Car; };
	TArray<FHulk> Hulks;
	int32 HulkTurn = 0, SledSpeed = 1;
	double SledAt = 0.0, SledSign = 1.0;
	TArray<FString> Report;
	UProceduralMeshComponent* HitPlan = nullptr;
	// 8 kill house
	enum class ERun : uint8 { Idle, Armed, Running, Done };
	TArray<TWeakObjectPtr<AContactRangeTarget>> Rooms;
	ERun Run = ERun::Idle;
	int32 Hostiles = 6, HostilesLeft = 0, FriendliesHit = 0, RoomHits = 0, ShotsAtStart = 0;
	double RunStart = 0.0, RunTime = 0.0, Best = 0.0;
	// 9 vehicle course
	TArray<FHulk> Drives;
	int32 Leg = 0;
	double LapStart = 0.0, LastLap = 0.0, BestLap = 0.0;
	TWeakObjectPtr<AContactVehicle> Lapping;
	// 10 medical
	TArray<TWeakObjectPtr<AContactSoldier>> Hurt;
	bool bCasualtiesDue = true;
	// 11 building
	TWeakObjectPtr<AContactSupplyDepot> Depot;

	TWeakObjectPtr<AContactSoldier> Visitor;   // the player on foot (or the last person who pressed a button)
	double BoardClock = 0.0;
};

// --------------------------------------------------------------------------------------------------------------- terminals and signs
void AContactTrainingRange::AddTerminal(FName Id, const FVector& At, float YawDeg, const TCHAR* Title, int32 Lines, int32 Buttons)
{
	const int32 Rows = (Buttons + 1) / 2;
	const double ButtonsTop = 88.0 + Rows * 19.0, Top = ButtonsTop + 10.0 + Lines * 13.0 + 26.0;
	FContactMeshKit Kit;
	FContactMeshSection& Black = Kit.Section(TEXT("Int_MatteBlack"));
	FContactMeshSection& Frame = Kit.Section(TEXT("Int_WoodDark"));
	Block(Black, FVector(-3.0, -104.0, 80.0), FVector(3.0, 104.0, Top));
	for (const double Y : { -104.0, 104.0 }) { Block(Frame, FVector(-6.0, Y - 5.0, -20.0), FVector(6.0, Y + 5.0, Top + 8.0)); }
	Block(Frame, FVector(-5.0, -104.0, Top), FVector(5.0, 104.0, Top + 6.0));
	FTerminal& T = Terminals.Add(Id);
	T.At = AddAnchor(GetRootComponent(), At, YawDeg);
	AddMesh(Kit, T.At, true, EContactSurface::Wood);
	AddText(T.At, Title, FVector(4.0, 0.0, Top - 13.0), 0.f, 15.f, kGold);
	for (int32 i = 0; i < Lines; ++i) { T.Lines.Add(AddText(T.At, TEXT(""), FVector(4.0, 0.0, Top - 33.0 - i * 13.0), 0.f, 9.f, kWhite)); T.Says.AddDefaulted(); }
	T.Buttons = 0;
}

void AContactTrainingRange::AddControl(FName Terminal, FName Id, TFunction<FString()> Text, TFunction<void(AContactSoldier*)> Press)
{
	FTerminal* T = Terminals.Find(Terminal);
	if (!T) { return; }
	const int32 Slot = T->Buttons++;
	const FVector Local(4.0, Slot % 2 ? -50.0 : 50.0, 97.0 + (Slot / 2) * 19.0);
	FContactMeshKit Kit;
	Kit.Section(TEXT("Int_BlanketNavy")).AddBox(FTransform(Local), FVector(1.2, 47.0, 7.5));
	AddMesh(Kit, T->At, false, EContactSurface::Metal)->SetCastShadow(false);
	FItem Item;
	Item.Type = EContactRangeItem::Control;
	Item.At = T->At->GetComponentTransform().TransformPosition(Local);
	Item.LookRadius = 46.f;
	Item.Id = Id;
	Item.Text = MoveTemp(Text);
	Item.Press = MoveTemp(Press);
	Item.Shown = Item.Text();
	Item.Label = AddText(T->At, Item.Shown, Local + FVector(1.8, 0.0, 0.0), 0.f, 7.f, kWhite);
	Items.Add(MoveTemp(Item));
}

void AContactTrainingRange::SetBoard(FName Terminal, int32 Line, const FString& Text)
{
	FTerminal* T = Terminals.Find(Terminal);
	if (!T || !T->Lines.IsValidIndex(Line) || T->Says[Line] == Text) { return; }
	T->Says[Line] = Text;
	T->Lines[Line]->SetText(FText::FromString(Text));
}

FString AContactTrainingRange::GetBoardText(FName Terminal) const
{
	const FTerminal* T = Terminals.Find(Terminal);
	return T ? FString::Join(T->Says, TEXT("\n")) : FString();
}

void AContactTrainingRange::AddSign(const FVector& At, float YawDeg, const FString& Text)
{
	const double HalfW = FMath::Max(150.0, Text.Len() * 15.0 + 25.0);
	FContactMeshKit Kit;
	Block(Kit.Section(TEXT("Int_MatteBlack")), FVector(-3.0, -HalfW, 300.0), FVector(3.0, HalfW, 370.0));
	for (const double Y : { -HalfW + 12.0, HalfW - 12.0 }) { Block(Kit.Section(TEXT("Int_WoodDark")), FVector(-6.0, Y - 6.0, -20.0), FVector(6.0, Y + 6.0, 376.0)); }
	USceneComponent* A = AddAnchor(GetRootComponent(), At, YawDeg);
	AddMesh(Kit, A, true, EContactSurface::Wood);
	AddText(A, Text, FVector(4.0, 0.0, 335.0), 0.f, 44.f, kGold);
	AddText(A, Text, FVector(-4.0, 0.0, 335.0), 180.f, 44.f, kGold);
}

void AContactTrainingRange::AddDistance(double X, double Y, const FString& Text)
{
	// Large enough to read down the range: the board grows with the distance.
	const double Size = FMath::Clamp(60.0 + (X - kLine) * 0.0035, 60.0, 260.0);
	FContactMeshKit Kit;
	Block(Kit.Section(TEXT("Int_MatteBlack")), FVector(-4.0, -Size, 90.0), FVector(4.0, Size, 90.0 + Size * 1.15));
	for (const double S : { -0.8, 0.8 }) { Block(Kit.Section(TEXT("Int_WoodDark")), FVector(-9.0, S * Size - 5.0, -20.0), FVector(-4.0, S * Size + 5.0, 90.0 + Size)); }
	USceneComponent* A = AddAnchor(GetRootComponent(), OnGround(X, Y), kToShooter);
	AddMesh(Kit, A, true, EContactSurface::Wood);
	AddText(A, Text, FVector(5.0, 0.0, 90.0 + Size * 0.575), 0.f, static_cast<float>(Size), kWhite);
}

void AContactTrainingRange::BuildStations()
{
	Stations = MakeShared<FStations>();
	BuildZeroing();
	BuildRifleLanes();
	BuildMarksmanHill();
	BuildMachineGunLine();
	BuildGrenades();
	BuildAntiArmor();
	BuildKillHouse();
	BuildVehicleCourse();
	BuildMedical();
	BuildBuildingArea();
	TickStations(0.f);
}

namespace
{
	using FStandUp = TFunction<void(double, double, int32, float)>;
	double Now(const AActor* A) { return A->GetWorld()->GetTimeSeconds(); }
}

// Adds a board to a group and counts its hits.
#define CONTACT_ADD_TARGET(Group, X, Y, YawDeg, Face, Metres) \
	if (AContactRangeTarget* Board = AContactRangeTarget::Spawn(GetWorld(), OnGround(X, Y), YawDeg, Face)) \
	{ \
		const int32 Index = Group.All.Add({ Board, Metres }); \
		Board->OnHit.AddWeakLambda(this, [this, G = &Group, Index](AContactRangeTarget*, bool) { ++G->Hits; G->All[Index].DownAt = Now(this); }); \
	}

// The three buttons every group of targets has.
#define CONTACT_GROUP_CONTROLS(Terminal, Prefix, Group) \
	AddControl(Terminal, TEXT(Prefix ".reset"), [] { return FString(TEXT("RESET TARGETS")); }, [this, G = &Group](AContactSoldier*) { G->Reset(Now(this)); }); \
	AddControl(Terminal, TEXT(Prefix ".mode"), [G = &Group] { return FString(G->bPopUp ? TEXT("MODE: POP-UP") : TEXT("MODE: STANDING")); }, [this, G = &Group](AContactSoldier*) { G->bPopUp = !G->bPopUp; G->Reset(Now(this)); }); \
	AddControl(Terminal, TEXT(Prefix ".distance"), [G = &Group] { return TEXT("DISTANCE: ") + G->Bands[G->Band].Name; }, [this, G = &Group](AContactSoldier*) { G->Band = (G->Band + 1) % G->Bands.Num(); G->Reset(Now(this)); });

// --------------------------------------------------------------------------------------------------------------- 2 zeroing
void AContactTrainingRange::BuildZeroing()
{
	AddSign(OnGround(-24700.0, -9500.0), kToShooter, TEXT("2  ZEROING"));
	const int32 Metres[6] = { 25, 25, 50, 50, 100, 100 };
	for (int32 i = 0; i < 6; ++i)
	{
		FStations::FBench& B = Stations->Benches[i];
		B.Y = -11500.0 + i * 800.0;
		B.Metres = Metres[i];
		B.Terminal = FName(*FString::Printf(TEXT("zero%d"), i + 1));
		{
			// A shooting bench with a bag to rest the weapon on.
			FContactMeshKit Kit;
			FContactMeshSection& Wood = Kit.Section(TEXT("Wood"));
			Block(Wood, FVector(-45.0, -75.0, 78.0), FVector(45.0, 75.0, 84.0));
			for (const double X : { -36.0, 36.0 }) { for (const double Y : { -64.0, 64.0 }) { Block(Wood, FVector(X - 5.0, Y - 5.0, -10.0), FVector(X + 5.0, Y + 5.0, 78.0)); } }
			Block(Kit.Section(TEXT("Fabric")), FVector(18.0, -26.0, 84.0), FVector(38.0, 26.0, 97.0));
			AddMesh(Kit, AddAnchor(GetRootComponent(), OnGround(kLine, B.Y), 0.f), true, EContactSurface::Wood);
		}
		B.Paper = AContactRangeTarget::Spawn(GetWorld(), OnGround(kLine + B.Metres * 100.0, B.Y), kToShooter, EContactTargetFace::Paper);
		AddTerminal(B.Terminal, OnGround(kLine - 20.0, B.Y + 230.0), kToShooter, *FString::Printf(TEXT("BENCH %d"), i + 1), 3, 2);
		// The target drawn again beside the bench, with the holes on it.
		{
			FContactMeshKit Kit;
			Block(Kit.Section(TEXT("Int_MatteBlack")), FVector(-3.0, -44.0, 100.0), FVector(2.0, 44.0, 188.0));
			Block(Kit.Section(TEXT("Int_WoodDark")), FVector(-6.0, -4.0, -20.0), FVector(-3.0, 4.0, 180.0));
			USceneComponent* A = AddAnchor(Terminals[B.Terminal].At, FVector(0.0, -152.0, 0.0), 0.f);
			AddMesh(Kit, A, true, EContactSurface::Wood);
			B.Plot = NewObject<UProceduralMeshComponent>(this);
			B.Plot->SetupAttachment(A);
			B.Plot->RegisterComponent();
			B.Plot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			B.Plot->SetCastShadow(false);
		}
		FStations::FBench* Bench = &B;
		auto Draw = [Bench]()
		{
			AContactRangeTarget* Paper = Bench->Paper.Get();
			if (!Paper) { return; }
			constexpr double Scale = 0.82, Mid = 144.0;
			FContactMeshKit Kit;
			FContactMeshSection& White = Kit.Section(TEXT("Int_TrimWhite"));
			FContactMeshSection& Black = Kit.Section(TEXT("Int_MatteBlack"));
			auto Ring = [&](FContactMeshSection& S, double X, double R) { S.AddCylinder(FTransform(FVector(0.0, 0.0, Mid)), X - 0.2, X, R * Scale, R * Scale, 28, true); };
			Block(White, FVector(2.0, -41.0, Mid - 41.0), FVector(2.4, 41.0, Mid + 41.0));
			Ring(Black, 2.7, 25.0); Ring(White, 3.0, 15.0); Ring(Black, 3.3, 13.5); Ring(White, 3.6, 4.0);
			FContactMeshSection& Red = Kit.Section(TEXT("Int_RugRed"));
			for (const FVector2D& H : Paper->GetHits()) { Red.AddCylinder(FTransform(FVector(0.0, -H.X * Scale, H.Y * Scale + Mid)), 3.6, 4.4, 1.3, 1.3, 10, true); }
			Bench->Plot->ClearAllMeshSections();
			Kit.Build(Bench->Plot, false);
		};
		Draw();
		if (B.Paper.IsValid()) { B.Paper->OnHit.AddWeakLambda(this, [Draw](AContactRangeTarget*, bool) { Draw(); }); }
		AddControl(B.Terminal, FName(*(B.Terminal.ToString() + TEXT(".clear"))), [] { return FString(TEXT("NEW TARGET")); }, [Bench, Draw](AContactSoldier*) { if (Bench->Paper.IsValid()) { Bench->Paper->ClearHits(); } Draw(); });
		AddControl(B.Terminal, FName(*(B.Terminal.ToString() + TEXT(".distance"))), [Bench] { return FString::Printf(TEXT("DISTANCE: %d m"), Bench->Metres); }, [Bench, Draw](AContactSoldier*)
		{
			Bench->Metres = Bench->Metres == 25 ? 50 : (Bench->Metres == 50 ? 100 : 25);
			if (Bench->Paper.IsValid()) { Bench->Paper->MoveTo(OnGround(kLine + Bench->Metres * 100.0, Bench->Y)); Bench->Paper->ClearHits(); }
			Draw();
		});
	}
	for (const int32 M : { 25, 50, 100 }) { AddDistance(kLine + M * 100.0, -12200.0, FString::FromInt(M)); }
}

// --------------------------------------------------------------------------------------------------------------- 3 rifle lanes
void AContactTrainingRange::BuildRifleLanes()
{
	AddSign(OnGround(-24700.0, -4500.0), kToShooter, TEXT("3  RIFLE LANES"));
	FStations::FGroup& G = Stations->Lanes;
	G.Bands = { { TEXT("ALL") }, { TEXT("50-150 m"), 0, 150 }, { TEXT("200-300 m"), 160, 300 }, { TEXT("400-600 m"), 310, 600 } };
	G.ReturnAfter = 4.f;
	const int32 Rows[8] = { 50, 100, 150, 200, 300, 400, 500, 600 };
	for (int32 r = 0; r < 8; ++r)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			// Each row stands a little to the side of the one in front, so no target hides another.
			const double X = kLine + Rows[r] * 100.0, Y = -4700.0 + i * 2900.0 + ((r * 5) % 8) * 170.0 - 600.0;
			CONTACT_ADD_TARGET(G, X, Y, kToShooter, EContactTargetFace::Hostile, Rows[r]);
		}
		for (const double Y : { -6000.0, 6000.0 }) { AddDistance(kLine + Rows[r] * 100.0, Y, FString::FromInt(Rows[r])); }
	}
	FStations::FGroup& M = Stations->Movers;
	M.ReturnAfter = 4.f;
	const int32 Runs[3] = { 75, 175, 250 };
	for (int32 i = 0; i < 3; ++i)
	{
		const double X = kLine + Runs[i] * 100.0;
		CONTACT_ADD_TARGET(M, X, 0.0, kToShooter, EContactTargetFace::Hostile, Runs[i]);
		if (AContactRangeTarget* T = M.All.Num() ? M.All.Last().Board.Get() : nullptr) { T->SetRail(FVector(0.0, 1.0, 0.0), 1600.f + i * 500.f, 150.f); }
		FContactMeshKit Kit;
		Block(Kit.Section(TEXT("Metal")), FVector(4.0, -1650.0 - i * 500.0, -4.0), FVector(12.0, 1650.0 + i * 500.0, 5.0));   // the rail it runs on
		AddMesh(Kit, AddAnchor(GetRootComponent(), OnGround(X, 0.0), 0.f), false, EContactSurface::Metal);
	}
	const FName T(TEXT("lanes"));
	AddTerminal(T, OnGround(-24300.0, -6200.0), kToShooter, TEXT("RIFLE LANES"), 2, 6);
	CONTACT_GROUP_CONTROLS(T, "lanes", G);
	AddControl(T, TEXT("lanes.speed"), [this] { static const TCHAR* N[] = { TEXT("MOVERS: STOPPED"), TEXT("MOVERS: WALK"), TEXT("MOVERS: RUN"), TEXT("MOVERS: SPRINT") }; return FString(N[Stations->MoverSpeed]); }, [this](AContactSoldier*)
	{
		static const float Cm[] = { 0.f, 150.f, 350.f, 600.f };
		Stations->MoverSpeed = (Stations->MoverSpeed + 1) % 4;
		for (FStations::FGroup::FOne& O : Stations->Movers.All) { if (O.Board.IsValid()) { O.Board->SetRailSpeed(Cm[Stations->MoverSpeed]); } }
	});
	AddControl(T, TEXT("lanes.movers"), [] { return FString(TEXT("RESET MOVERS")); }, [this](AContactSoldier*) { Stations->Movers.Reset(Now(this)); });
	AddControl(T, TEXT("lanes.ammo"), [] { return FString(TEXT("FILL AMMUNITION")); }, [this](AContactSoldier* Who) { GiveSupplies(Who); });
	G.Reset(Now(this));
	M.Reset(Now(this));
}

// --------------------------------------------------------------------------------------------------------------- 4 marksman hill
void AContactTrainingRange::BuildMarksmanHill()
{
	AddSign(OnGround(-24600.0, -17000.0), kToShooter, TEXT("4  MARKSMAN HILL"));
	FStations::FGroup& G = Stations->Hill;
	G.Bands = { { TEXT("ALL") }, { TEXT("250-350 m"), 0, 360 }, { TEXT("450-550 m"), 361, 600 } };
	struct FSpot { int32 Metres; double Y; int32 Cover; };   // cover: 0 low wall, 1 half behind a panel, 2 a window
	static const FSpot Spots[] =
	{
		{ 250, -25500.0, 0 }, { 250, -20500.0, 1 }, { 250, -15000.0, 2 }, { 350, -23500.0, 2 }, { 350, -18500.0, 0 }, { 350, -13500.0, 1 },
		{ 450, -26000.0, 1 }, { 450, -21500.0, 2 }, { 450, -16500.0, 0 }, { 550, -24500.0, 0 }, { 550, -19000.0, 1 }, { 550, -14000.0, 2 },
	};
	for (const FSpot& S : Spots)
	{
		const double X = -20500.0 + S.Metres * 100.0;
		CONTACT_ADD_TARGET(G, X, S.Y, kToShooter, EContactTargetFace::Hostile, S.Metres);
		FContactMeshKit Kit;
		if (S.Cover == 0) { Block(Kit.Section(TEXT("Concrete")), FVector(-110.0, -160.0, -20.0), FVector(-80.0, 160.0, 98.0)); }
		else if (S.Cover == 1) { Block(Kit.Section(TEXT("Concrete")), FVector(-110.0, 2.0, -20.0), FVector(-80.0, 220.0, 230.0)); }
		else
		{
			FContactMeshSection& C = Kit.Section(TEXT("Concrete"));
			Block(C, FVector(-110.0, -200.0, -20.0), FVector(-80.0, 200.0, 95.0));
			Block(C, FVector(-110.0, -200.0, 190.0), FVector(-80.0, 200.0, 240.0));
			for (const double Side : { -1.0, 1.0 }) { Block(C, FVector(-110.0, Side > 0.0 ? 45.0 : -200.0, 95.0), FVector(-80.0, Side > 0.0 ? 200.0 : -45.0, 190.0)); }
		}
		AddMesh(Kit, AddAnchor(GetRootComponent(), OnGround(X, S.Y), 0.f), true, EContactSurface::Concrete);
	}
	for (const int32 M : { 250, 350, 450, 550 }) { AddDistance(-20500.0 + M * 100.0, -11300.0, FString::FromInt(M)); }
	for (const double Y : { -19700.0, -19000.0, -18300.0 }) { Prop(GetWorld(), TEXT("sandbag-wall-straight"), -20150.0, Y, 0.0); }
	const FName T(TEXT("hill"));
	AddTerminal(T, OnGround(-20650.0, -19950.0), kToShooter, TEXT("MARKSMAN HILL"), 2, 4);
	CONTACT_GROUP_CONTROLS(T, "hill", G);
	AddControl(T, TEXT("hill.ammo"), [] { return FString(TEXT("FILL AMMUNITION")); }, [this](AContactSoldier* Who) { GiveSupplies(Who); });
	G.Reset(Now(this));
}

// --------------------------------------------------------------------------------------------------------------- 5 machine gun line
void AContactTrainingRange::BuildMachineGunLine()
{
	AddSign(OnGround(-24700.0, 9500.0), kToShooter, TEXT("5  MACHINE GUN LINE"));
	FStations::FGroup& G = Stations->Guns;
	G.Bands = { { TEXT("ALL") }, { TEXT("100-200 m"), 0, 210 }, { TEXT("350-500 m"), 211, 600 } };
	G.ReturnAfter = 6.f;
	const int32 Rows[4] = { 100, 200, 350, 500 };
	const double Mid[4] = { 8400.0, 10700.0, 8900.0, 10400.0 };
	for (int32 r = 0; r < 4; ++r)
	{
		for (int32 i = 0; i < 6; ++i)
		{
			const double X = kLine + Rows[r] * 100.0 + (i % 2) * 220.0, Y = Mid[r] + (i - 2.5) * 130.0;
			CONTACT_ADD_TARGET(G, X, Y, kToShooter, EContactTargetFace::Hostile, Rows[r]);
		}
		AddDistance(kLine + Rows[r] * 100.0, 12400.0, FString::FromInt(Rows[r]));
	}
	for (const double Y : { 8200.0, 9500.0, 10800.0 }) { Prop(GetWorld(), TEXT("sandbag-wall-straight"), -23900.0, Y, 0.0); }
	// The gun with a bipod that holds the most.
	EContactWeapon Gun = EContactWeapon::Carbine;
	int32 Most = 0;
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(i);
		if (ContactWeapons::HasBipod(K) && ContactWeapons::SpecFor(K).MagazineSize > Most) { Most = ContactWeapons::SpecFor(K).MagazineSize; Gun = K; }
	}
	const FName T(TEXT("guns"));
	AddTerminal(T, OnGround(-24300.0, 7300.0), kToShooter, TEXT("MACHINE GUN LINE"), 3, 5);
	CONTACT_GROUP_CONTROLS(T, "guns", G);
	AddControl(T, TEXT("guns.take"), [] { return FString(TEXT("TAKE MACHINE GUN")); }, [this, Gun](AContactSoldier* Who) { GiveWeapon(Who, Gun); });
	AddControl(T, TEXT("guns.ammo"), [] { return FString(TEXT("FILL AMMUNITION")); }, [this](AContactSoldier* Who) { GiveSupplies(Who); });
	SetBoard(T, 1, TEXT("Rest the gun on the sandbags"));
	SetBoard(T, 2, TEXT("and put the bipod down"));
	G.Reset(Now(this));
}

// --------------------------------------------------------------------------------------------------------------- 6 grenades and launchers
void AContactTrainingRange::BuildGrenades()
{
	AddSign(OnGround(-24700.0, 15600.0), kToShooter, TEXT("6  GRENADES AND LAUNCHERS"));
	auto Walled = [this](FStations::FGroup& G, double X, double Y, int32 Metres)
	{
		FContactMeshKit Kit;
		Block(Kit.Section(TEXT("Concrete")), FVector(-135.0, -130.0, -20.0), FVector(-110.0, 130.0, 130.0));
		AddMesh(Kit, AddAnchor(GetRootComponent(), OnGround(X, Y), 0.f), true, EContactSurface::Concrete);
		CONTACT_ADD_TARGET(G, X, Y, kToShooter, EContactTargetFace::Hostile, Metres);
	};
	FStations::FGroup& P = Stations->Pits;
	for (const double Y : { 14300.0, 15500.0 })
	{
		// Chest-high on three sides, open behind.
		FContactMeshKit Kit;
		FContactMeshSection& C = Kit.Section(TEXT("Concrete"));
		Block(C, FVector(100.0, -170.0, -20.0), FVector(130.0, 170.0, 115.0));
		for (const double S : { -1.0, 1.0 }) { Block(C, FVector(-150.0, S * 155.0 - 15.0, -20.0), FVector(100.0, S * 155.0 + 15.0, 115.0)); }
		AddMesh(Kit, AddAnchor(GetRootComponent(), OnGround(kLine, Y), 0.f), true, EContactSurface::Concrete);
		for (const int32 M : { 15, 25, 35 }) { Walled(P, kLine + M * 100.0, Y + (M == 25 ? 180.0 : -120.0), M); }
	}
	for (const int32 M : { 15, 25, 35 }) { AddDistance(kLine + M * 100.0, 13600.0, FString::FromInt(M)); }

	FStations::FGroup& L = Stations->Launchers;
	L.Bands = { { TEXT("ALL") }, { TEXT("100-150 m"), 0, 160 }, { TEXT("200-300 m"), 161, 400 } };
	for (const int32 M : { 100, 150, 200, 300 })
	{
		for (int32 i = 0; i < 2; ++i) { Walled(L, kLine + M * 100.0 + i * 150.0, 16500.0 + i * 420.0 + (M % 100) * 6.0, M); }
		AddDistance(kLine + M * 100.0, 17900.0, FString::FromInt(M));
	}
	Prop(GetWorld(), TEXT("sandbag-wall-straight"), -23900.0, 16800.0, 0.0);

	// Fresh ground as well as fresh targets.
	auto Level = [this]()
	{
		ContactTerrain::ClearCraters();
		for (TActorIterator<AContactTerrainStreamer> It(GetWorld()); It; ++It) { It->RebuildNear(FVector(-14000.0, 17000.0, 0.0), 16000.f); }
	};
	const FName T(TEXT("grenades"));
	AddTerminal(T, OnGround(-24300.0, 13200.0), kToShooter, TEXT("GRENADES AND LAUNCHERS"), 2, 5);
	AddControl(T, TEXT("grenades.reset"), [] { return FString(TEXT("RESET TARGETS")); }, [this, Level](AContactSoldier*) { Stations->Pits.Reset(Now(this)); Stations->Launchers.Reset(Now(this)); Level(); });
	AddControl(T, TEXT("grenades.fill"), [] { return FString(TEXT("TAKE GRENADES")); }, [this](AContactSoldier* Who) { GiveSupplies(Who); });
	AddControl(T, TEXT("grenades.launcher"), [] { return FString(TEXT("TAKE LAUNCHER")); }, [this](AContactSoldier* Who) { GiveWeapon(Who, EContactWeapon::GrenadeLauncher); });
	AddControl(T, TEXT("grenades.distance"), [this] { const FStations::FGroup& G = Stations->Launchers; return TEXT("LAUNCHER: ") + G.Bands[G.Band].Name; }, [this](AContactSoldier*) { FStations::FGroup& G = Stations->Launchers; G.Band = (G.Band + 1) % G.Bands.Num(); G.Reset(Now(this)); });
	P.Reset(Now(this));
	L.Reset(Now(this));
}

// --------------------------------------------------------------------------------------------------------------- 7 anti-armor
namespace
{
	/** Takes everybody out and removes it. */
	void Scrap(TWeakObjectPtr<AContactVehicle>& Car)
	{
		AContactVehicle* V = Car.Get();
		if (!V) { return; }
		for (int32 i = 0; i < AContactVehicle::SeatCount; ++i) { if (AContactCharacter* C = V->Seats[i]) { V->Exit(C); } }
		V->Destroy();
		Car.Reset();
	}
	const FVector2D kSled(1000.0, 21500.0);
	constexpr double kSledHalf = 2500.0;
}

void AContactTrainingRange::BuildAntiArmor()
{
	AddSign(OnGround(-24700.0, 21500.0), kToShooter, TEXT("7  ANTI-ARMOR"));
	Stations->Hulks =
	{
		{ TEXT("pickup-truck"), TEXT("PICKUP"), -14000.0, 20000.0, 90.f },
		{ TEXT("military-utility-vehicle"), TEXT("UTILITY VEHICLE"), -9000.0, 22600.0, 180.f },
		{ TEXT("tracked-infantry-fighting-vehicle"), TEXT("IFV"), -4000.0, 20400.0, 180.f },
		{ TEXT("main-battle-tank"), TEXT("TANK"), 6000.0, 22400.0, 180.f },
		{ TEXT("offroad-4x4"), TEXT("MOVING 4X4"), kSled.X, kSled.Y, 90.f },
	};
	for (const int32 M : { 100, 150, 200, 250, 300 }) { AddDistance(kLine + M * 100.0, 18600.0, FString::FromInt(M)); }
	Prop(GetWorld(), TEXT("sandbag-wall-straight"), -23900.0, 21000.0, 0.0);
	Prop(GetWorld(), TEXT("sandbag-wall-straight"), -23900.0, 22200.0, 0.0);

	const FName T(TEXT("armor"));
	AddTerminal(T, OnGround(-24300.0, 19700.0), kToShooter, TEXT("ANTI-ARMOR"), 6, 5);
	{
		// Beside it, the vehicle that was hit seen from above, nose up, with a mark where the shot landed.
		FContactMeshKit Kit;
		Block(Kit.Section(TEXT("Int_MatteBlack")), FVector(-3.0, -44.0, 90.0), FVector(2.0, 44.0, 200.0));
		Block(Kit.Section(TEXT("Int_WoodDark")), FVector(-6.0, -4.0, -20.0), FVector(-3.0, 4.0, 190.0));
		Block(Kit.Section(TEXT("Int_SofaOlive")), FVector(2.0, -22.0, 105.0), FVector(2.6, 22.0, 180.0));
		Block(Kit.Section(TEXT("Int_TrimWhite")), FVector(2.0, -22.0, 180.0), FVector(2.6, 22.0, 183.0));
		USceneComponent* A = AddAnchor(Terminals[T].At, FVector(0.0, -156.0, 0.0), 0.f);
		AddMesh(Kit, A, true, EContactSurface::Wood);
		AddText(A, TEXT("FRONT"), FVector(3.0, 0.0, 191.0), 0.f, 9.f, kWhite);
		Stations->HitPlan = NewObject<UProceduralMeshComponent>(this);
		Stations->HitPlan->SetupAttachment(A);
		Stations->HitPlan->RegisterComponent();
		Stations->HitPlan->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	auto Place = [this]()
	{
		FStations& S = *Stations;
		S.Report.Reset();
		S.HitPlan->ClearAllMeshSections();
		S.SledAt = 0.0;
		for (int32 i = 0; i < S.Hulks.Num(); ++i)
		{
			FStations::FHulk& H = S.Hulks[i];
			Scrap(H.Car);
			const bool bSled = i == S.Hulks.Num() - 1;
			AContactVehicle* V = AContactVehicle::SpawnVehicle(GetWorld(), H.Slug, OnGround(H.X, H.Y), FRotator(0.f, H.Yaw + (bSled ? 0.f : S.HulkTurn * 90.f), 0.f));
			H.Car = V;
			if (!V) { continue; }
			V->bRespawnsAfterWreck = false;
			if (bSled) { V->SetOnSled(true); }
			V->OnPartHit.AddWeakLambda(this, [this, V, Name = H.Name](const FVector& Where, EContactVehiclePart Part, float Loss, bool bStopped)
			{
				FStations& St = *Stations;
				const FVector L = V->GetActorTransform().InverseTransformPosition(Where);
				const FVector Half = V->GetGeometry().BoxHalf;
				const double Nx = L.X / FMath::Max(Half.X, 1.0), Ny = L.Y / FMath::Max(Half.Y, 1.0);
				const TCHAR* Side = FMath::Abs(Nx) > FMath::Abs(Ny) ? Offset(Nx, TEXT("front"), TEXT("rear")) : Offset(Ny, TEXT("right"), TEXT("left"));
				const FString Did = bStopped ? FString(TEXT("stopped by the armor")) : FString::Printf(TEXT("-%d%%, %d%% left"), FMath::Max(1, FMath::RoundToInt(Loss * 100.f)), FMath::RoundToInt(V->GetPartHealth(Part) * 100.f));
				St.Report.Insert(FString::Printf(TEXT("%s, %s: %s %s"), Name, Side, V->PartName(Part), *Did), 0);
				St.Report.SetNum(FMath::Min(St.Report.Num(), 4));

				FContactMeshKit Dot;
				Dot.Section(TEXT("Int_RugRed")).AddCylinder(FTransform(FVector(0.0, -FMath::Clamp(Ny, -1.1, 1.1) * 22.0, 142.5 + FMath::Clamp(Nx, -1.1, 1.1) * 37.5)), 2.6, 3.8, 3.0, 3.0, 14, true);
				St.HitPlan->ClearAllMeshSections();
				Dot.Build(St.HitPlan, false);

				// And a red block on the vehicle itself, to be found through a sight.
				UProceduralMeshComponent* Mark = NewObject<UProceduralMeshComponent>(V);
				Mark->SetupAttachment(V->GetRootComponent());
				Mark->SetRelativeLocation(L);
				Mark->RegisterComponent();
				FContactMeshKit Red;
				Red.Section(TEXT("Int_RugRed")).AddBox(FTransform::Identity, FVector(9.0));
				Red.Build(Mark, false);
				Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			});
		}
	};
	Place();
	AddControl(T, TEXT("armor.reset"), [] { return FString(TEXT("RESET VEHICLES")); }, [Place](AContactSoldier*) { Place(); });
	AddControl(T, TEXT("armor.take"), [] { return FString(TEXT("TAKE RPG")); }, [this](AContactSoldier* Who) { GiveWeapon(Who, EContactWeapon::Rpg); });
	AddControl(T, TEXT("armor.turn"), [this] { static const TCHAR* N[] = { TEXT("FACING: FRONT"), TEXT("FACING: SIDE"), TEXT("FACING: REAR"), TEXT("FACING: OTHER SIDE") }; return FString(N[Stations->HulkTurn]); }, [this, Place](AContactSoldier*) { Stations->HulkTurn = (Stations->HulkTurn + 1) % 4; Place(); });
	AddControl(T, TEXT("armor.speed"), [this] { static const TCHAR* N[] = { TEXT("MOVER: STOPPED"), TEXT("MOVER: 20 km/h"), TEXT("MOVER: 40 km/h") }; return FString(N[Stations->SledSpeed]); }, [this](AContactSoldier*) { Stations->SledSpeed = (Stations->SledSpeed + 1) % 3; });
	AddControl(T, TEXT("armor.ammo"), [] { return FString(TEXT("FILL AMMUNITION")); }, [this](AContactSoldier* Who) { GiveSupplies(Who); });
}

// --------------------------------------------------------------------------------------------------------------- 8 kill house
namespace
{
	constexpr double kHx0 = -32900.0, kHx1 = -32300.0, kHx2 = -31700.0, kHx3 = -31100.0, kHyBack = -16200.0, kHyMid = -15500.0, kHyFront = -14800.0;
}

void AContactTrainingRange::BuildKillHouse()
{
	AddSign(OnGround(-32000.0, -14150.0), 90.f, TEXT("8  KILL HOUSE"));
	{
		FContactMeshKit Kit;
		FContactMeshSection& Ply = Kit.Section(TEXT("Wood"));
		constexpr double T = 4.0, H = 240.0, Door = 58.0;
		auto AlongX = [&](double Y, double X0, double X1, TArray<double> Doors)
		{
			double From = X0;
			for (const double D : Doors) { Block(Ply, FVector(From, Y - T, -20.0), FVector(D - Door, Y + T, H)); From = D + Door; }
			Block(Ply, FVector(From, Y - T, -20.0), FVector(X1, Y + T, H));
		};
		auto AlongY = [&](double X, double Y0, double Y1, TArray<double> Doors)
		{
			double From = Y0;
			for (const double D : Doors) { Block(Ply, FVector(X - T, From, -20.0), FVector(X + T, D - Door, H)); From = D + Door; }
			Block(Ply, FVector(X - T, From, -20.0), FVector(X + T, Y1, H));
		};
		AlongX(kHyFront, kHx0, kHx3, { -32600.0, -31400.0 });              // in on the left, out on the right
		AlongX(kHyBack, kHx0, kHx3, {});
		AlongX(kHyMid, kHx0, kHx3, { -32450.0, -32000.0, -31250.0 });
		AlongY(kHx0, kHyBack, kHyFront, {});
		AlongY(kHx3, kHyBack, kHyFront, {});
		AlongY(kHx1, kHyBack, kHyFront, { -15950.0 });
		AlongY(kHx2, kHyBack, kHyFront, { -15700.0, -15250.0 });
		AddMesh(Kit, AddAnchor(GetRootComponent(), FVector::ZeroVector, 0.f), true, EContactSurface::Wood);
	}
	USceneComponent* Over = AddAnchor(GetRootComponent(), FVector(0.0, 0.0, 0.0), 0.f);
	AddText(Over, TEXT("IN"), FVector(-32600.0, kHyFront + 6.0, 225.0), 90.f, 26.f, kGold);
	AddText(Over, TEXT("OUT"), FVector(-31400.0, kHyFront + 6.0, 225.0), 90.f, 26.f, kGold);

	struct FSpot { double X, Y; float Yaw; };
	static const FSpot Spots[12] =
	{
		{ -32780.0, -15400.0, 70.f }, { -32360.0, -15150.0, 140.f },     // first room
		{ -32800.0, -16080.0, 50.f }, { -32800.0, -15640.0, 0.f },       // behind it
		{ -31850.0, -16100.0, 165.f }, { -32220.0, -15590.0, -70.f },    // back middle
		{ -31200.0, -16100.0, 145.f }, { -31560.0, -16120.0, 105.f },    // back right
		{ -31590.0, -14890.0, -60.f }, { -31180.0, -14890.0, -95.f },    // the last room
		{ -32220.0, -15400.0, 20.f }, { -32200.0, -14900.0, -25.f },     // front middle
	};
	for (const FSpot& S : Spots)
	{
		AContactRangeTarget* B = AContactRangeTarget::Spawn(GetWorld(), OnGround(S.X, S.Y), S.Yaw, EContactTargetFace::Hostile, false);
		Stations->Rooms.Add(B);
		if (!B) { continue; }
		B->bHideWhenDown = true;
		B->OnHit.AddWeakLambda(this, [this](AContactRangeTarget* Hit, bool)
		{
			FStations& St = *Stations;
			if (St.Run != FStations::ERun::Running && St.Run != FStations::ERun::Armed) { return; }
			if (St.Run == FStations::ERun::Armed) { St.Run = FStations::ERun::Running; St.RunStart = Now(this); }   // shot from outside: the clock starts now
			++St.RoomHits;
			if (Hit->GetFace() == EContactTargetFace::Friendly) { ++St.FriendliesHit; return; }
			if (--St.HostilesLeft > 0) { return; }
			St.Run = FStations::ERun::Done;
			St.RunTime = Now(this) - St.RunStart + 5.0 * St.FriendliesHit;
			if (St.Best <= 0.0 || St.RunTime < St.Best) { St.Best = St.RunTime; }
		});
	}

	// One of each beside the terminal, to show which is which.
	Stations->Samples.ReturnAfter = 3.f;
	CONTACT_ADD_TARGET(Stations->Samples, -31820.0, -14450.0, 90.f, EContactTargetFace::Hostile, 0);
	CONTACT_ADD_TARGET(Stations->Samples, -31720.0, -14450.0, 90.f, EContactTargetFace::Friendly, 0);
	const FName T(TEXT("house"));
	AddTerminal(T, OnGround(-32000.0, -14450.0), 90.f, TEXT("KILL HOUSE"), 4, 4);
	AddControl(T, TEXT("house.start"), [this] { return FString(Stations->Run == FStations::ERun::Idle ? TEXT("START A RUN") : TEXT("START AGAIN")); }, [this](AContactSoldier* Who)
	{
		FStations& St = *Stations;
		TArray<int32> Order;
		for (int32 i = 0; i < St.Rooms.Num(); ++i) { Order.Add(i); }
		for (int32 i = Order.Num() - 1; i > 0; --i) { Order.Swap(i, FMath::RandRange(0, i)); }
		for (int32 i = 0; i < Order.Num(); ++i)
		{
			AContactRangeTarget* B = St.Rooms[Order[i]].Get();
			if (!B) { continue; }
			B->SetFace(i < St.Hostiles ? EContactTargetFace::Hostile : EContactTargetFace::Friendly);
			B->ClearHits();
			B->SetUp(i < St.Hostiles + 3);
		}
		St.HostilesLeft = St.Hostiles;
		St.FriendliesHit = St.RoomHits = 0;
		St.ShotsAtStart = Who->Weapon->GetShotsFired();
		St.Run = FStations::ERun::Armed;
	});
	AddControl(T, TEXT("house.reset"), [] { return FString(TEXT("RESET")); }, [this](AContactSoldier*)
	{
		Stations->Run = FStations::ERun::Idle;
		for (TWeakObjectPtr<AContactRangeTarget>& B : Stations->Rooms) { if (B.IsValid()) { B->SetUp(false); } }
	});
	AddControl(T, TEXT("house.hostiles"), [this] { return FString::Printf(TEXT("HOSTILES: %d"), Stations->Hostiles); }, [this](AContactSoldier*) { Stations->Hostiles = Stations->Hostiles >= 8 ? 4 : Stations->Hostiles + 2; });
	AddControl(T, TEXT("house.ammo"), [] { return FString(TEXT("FILL AMMUNITION")); }, [this](AContactSoldier* Who) { GiveSupplies(Who); });
}

// --------------------------------------------------------------------------------------------------------------- 9 vehicle course
namespace
{
	/** The course in order; the start line is also the finish. */
	struct FGate { const TCHAR* Name; FVector2D At; double Radius; };
	const FGate kCourse[] =
	{
		{ TEXT("START"), FVector2D(-28300.0, 18500.0), 350.0 },
		{ TEXT("FIRST SLOPE"), FVector2D(-30000.0, 18500.0), 500.0 },
		{ TEXT("SECOND SLOPE"), FVector2D(-33000.0, 18500.0), 500.0 },
		{ TEXT("MUD"), FVector2D(-35500.0, 22100.0), 600.0 },
		{ TEXT("WATER"), FVector2D(-32000.0, 25500.0), 600.0 },
		{ TEXT("GATES"), FVector2D(-28000.0, 25600.0), 350.0 },
	};
	constexpr int32 kGates = UE_ARRAY_COUNT(kCourse);
}

void AContactTrainingRange::BuildVehicleCourse()
{
	AddSign(OnGround(-26900.0, 16700.0), kToShooter, TEXT("9  VEHICLE COURSE"));
	{
		// Marker posts: the start line, the tight gates (330 cm between the posts) and the edges of the mud and the water.
		FContactMeshKit Kit;
		FContactMeshSection& Red = Kit.Section(TEXT("Int_RugRed"));
		FContactMeshSection& White = Kit.Section(TEXT("Int_TrimWhite"));
		auto Post = [&](double X, double Y)
		{
			const double Z = GroundAt(X, Y);
			Block(White, FVector(X - 7.0, Y - 7.0, Z - 20.0), FVector(X + 7.0, Y + 7.0, Z + 80.0));
			Block(Red, FVector(X - 7.0, Y - 7.0, Z + 80.0), FVector(X + 7.0, Y + 7.0, Z + 140.0));
		};
		for (const double Y : { 18150.0, 18850.0 }) { Post(-28300.0, Y); Post(-31500.0, Y); Post(-34500.0, Y); }
		for (const double X : { -36050.0, -34950.0 }) { Post(X, 20300.0); Post(X, 23900.0); }
		for (const double Y : { 24850.0, 26150.0 }) { Post(-33800.0, Y); Post(-30200.0, Y); }
		const FVector2D Tight[3] = { FVector2D(-29600.0, 25500.0), FVector2D(-28800.0, 25150.0), FVector2D(-28000.0, 25600.0) };
		for (const FVector2D& G : Tight) { Post(G.X, G.Y - 172.0); Post(G.X, G.Y + 172.0); }
		AddMesh(Kit, AddAnchor(GetRootComponent(), FVector::ZeroVector, 0.f), true, EContactSurface::Wood);
	}
	for (const ContactMaps::FPool& Mud : ContactMaps::GetLayout(TEXT("training")).Muds)
	{
		// The ground itself is mud there; this only shows it. No collision, or the wheels would feel this instead of the ground.
		const FVector2D Dir = (Mud.B - Mud.A).GetSafeNormal(), Side(-Dir.Y, Dir.X);
		const double Length = FVector2D::Distance(Mud.A, Mud.B) + 2.0 * Mud.HalfW;
		constexpr int32 Rows = 40, Columns = 6;
		TArray<FVector> V, N;
		TArray<int32> Tri;
		TArray<FVector2D> UV;
		for (int32 r = 0; r <= Rows; ++r)
		{
			const double Along = Length * r / Rows - Mud.HalfW, Past = FMath::Max3(-Along, Along - (Length - 2.0 * Mud.HalfW), 0.0);
			const double Half = FMath::Sqrt(FMath::Max(0.0, FMath::Square(static_cast<double>(Mud.HalfW)) - Past * Past));
			for (int32 c = 0; c <= Columns; ++c)
			{
				const double Ragged = 1.0 + 0.05 * FMath::Sin(r * 1.7 + (c < 3 ? 0.0 : 2.1)) + 0.03 * FMath::Sin(r * 3.9);
				const FVector2D At = Mud.A + Dir * Along + Side * (Half * Ragged * (c * 2.0 / Columns - 1.0));
				V.Add(FVector(At.X, At.Y, GroundAt(At.X, At.Y) + (c == 0 || c == Columns ? -1.0 : 2.5)));
				N.Add(FVector::UpVector);
				UV.Add(At / 250.0);
				if (r == 0 || c == 0) { continue; }
				const int32 D = V.Num() - 1, C = D - 1, B = D - Columns - 1, A = B - 1;
				Tri.Append({ A, C, D, A, D, B, A, D, C, A, B, D });
			}
		}
		UProceduralMeshComponent* Skin = NewObject<UProceduralMeshComponent>(this);
		Skin->SetupAttachment(GetRootComponent());
		Skin->RegisterComponent();
		Skin->CreateMeshSection(0, V, Tri, N, UV, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
		Skin->SetMaterial(0, ContactMaterials::ForSurface(EContactSurface::Mud));
		Skin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Skin->SetCastShadow(false);
	}
	FStations::FGroup& G = Stations->Gunnery;
	for (const int32 M : { 150, 250, 400 })
	{
		for (int32 i = 0; i < 2; ++i) { CONTACT_ADD_TARGET(G, kLine + M * 100.0, 25600.0 + i * 1500.0, kToShooter, EContactTargetFace::Vehicle, M); }
		AddDistance(kLine + M * 100.0, 24600.0, FString::FromInt(M));
	}
	Stations->Drives =
	{
		{ TEXT("military-utility-vehicle"), TEXT("UTILITY VEHICLE"), -27400.0, 18500.0, 180.f },
		{ TEXT("tracked-infantry-fighting-vehicle"), TEXT("IFV"), -26300.0, 26900.0, 0.f },
		{ TEXT("main-battle-tank"), TEXT("TANK"), -26300.0, 25000.0, 0.f },
	};
	auto Park = [this]()
	{
		for (FStations::FHulk& H : Stations->Drives)
		{
			Scrap(H.Car);
			H.Car = AContactVehicle::SpawnVehicle(GetWorld(), H.Slug, OnGround(H.X, H.Y), FRotator(0.f, H.Yaw, 0.f));
		}
		Stations->Leg = 0;
		Stations->Lapping.Reset();
	};
	Park();
	const FName T(TEXT("course"));
	AddTerminal(T, OnGround(-26700.0, 17300.0), kToShooter, TEXT("VEHICLE COURSE"), 4, 3);
	AddControl(T, TEXT("course.reset"), [] { return FString(TEXT("RESET VEHICLES")); }, [Park](AContactSoldier*) { Park(); });
	AddControl(T, TEXT("course.targets"), [] { return FString(TEXT("RESET GUN TARGETS")); }, [this](AContactSoldier*) { Stations->Gunnery.Reset(Now(this)); });
	AddControl(T, TEXT("course.rearm"), [] { return FString(TEXT("REARM VEHICLES")); }, [this](AContactSoldier*) { for (FStations::FHulk& H : Stations->Drives) { if (H.Car.IsValid()) { H.Car->RestoreCondition(); H.Car->Fuel = 100.f; } } });
	G.Reset(Now(this));
}

// --------------------------------------------------------------------------------------------------------------- 10 medical
void AContactTrainingRange::BuildMedical()
{
	AddSign(OnGround(-32500.0, -7700.0), 90.f, TEXT("10  MEDICAL"));
	FContactMeshKit Kit;
	for (int32 i = 0; i < 4; ++i)
	{
		const double X = -33400.0 + i * 600.0;
		Block(Kit.Section(TEXT("Int_BlanketNavy")), FVector(X - 110.0, -8640.0, 0.5), FVector(X + 110.0, -8560.0, 2.0));
	}
	AddMesh(Kit, AddAnchor(GetRootComponent(), FVector::ZeroVector, 0.f), false, EContactSurface::Default);
	const FName T(TEXT("medical"));
	AddTerminal(T, OnGround(-32500.0, -8000.0), 90.f, TEXT("MEDICAL"), 5, 2);
	AddControl(T, TEXT("medical.reset"), [] { return FString(TEXT("NEW CASUALTIES")); }, [this](AContactSoldier*) { Stations->bCasualtiesDue = true; });
	AddControl(T, TEXT("medical.take"), [] { return FString(TEXT("TAKE SUPPLIES")); }, [](AContactSoldier* Who) { if (Who->Build) { Who->Build->MedicalSupplies = 20; } Who->ClientNotice(TEXT("20 medical supplies")); });
}

// --------------------------------------------------------------------------------------------------------------- 11 building area
void AContactTrainingRange::BuildBuildingArea()
{
	AddSign(OnGround(-29500.0, -23200.0), 90.f, TEXT("11  BUILDING AREA"));
	Stations->Depot = AContactSupplyDepot::Spawn(GetWorld(), OnGround(-34500.0, -25000.0), 0, true);
	const FName T(TEXT("building"));
	AddTerminal(T, OnGround(-30000.0, -23600.0), 90.f, TEXT("BUILDING AREA"), 3, 2);
	AddControl(T, TEXT("building.take"), [] { return FString(TEXT("TAKE BUILD SUPPLIES")); }, [](AContactSoldier* Who) { if (Who->Build) { Who->Build->BuildPoints = 500; } Who->ClientNotice(TEXT("500 build points")); });
	AddControl(T, TEXT("building.clear"), [] { return FString(TEXT("CLEAR THE AREA")); }, [this](AContactSoldier*) { for (TActorIterator<AContactBuiltPiece> It(GetWorld()); It; ++It) { It->Destroy(); } });
	SetBoard(T, 0, TEXT("Take supplies, get out the shovel,"));
	SetBoard(T, 1, TEXT("and build on the open ground behind"));
}

// --------------------------------------------------------------------------------------------------------------- every frame
void AContactTrainingRange::TickStations(float Dt)
{
	if (!Stations) { return; }
	FStations& S = *Stations;
	UWorld* World = GetWorld();
	const double T = World->GetTimeSeconds();
	if (const APlayerController* PC = World->GetFirstPlayerController()) { if (AContactSoldier* Me = Cast<AContactSoldier>(PC->GetPawn())) { S.Visitor = Me; } }
	else if (!S.Visitor.IsValid()) { for (TActorIterator<AContactSoldier> It(World); It; ++It) { if (!S.Hurt.Contains(*It)) { S.Visitor = *It; break; } } }
	AContactSoldier* Me = S.Visitor.Get();

	for (FStations::FGroup* G : { &S.Lanes, &S.Movers, &S.Hill, &S.Guns, &S.Pits, &S.Launchers, &S.Gunnery, &S.Samples }) { G->Tick(T); }

	// The sled: it runs until its load can no longer drive.
	if (AContactVehicle* V = S.Hulks.Num() ? S.Hulks.Last().Car.Get() : nullptr; V && V->CanDrive() && S.SledSpeed > 0)
	{
		S.SledAt += S.SledSign * (S.SledSpeed == 1 ? 555.0 : 1110.0) * Dt;
		if (FMath::Abs(S.SledAt) > kSledHalf) { S.SledAt = FMath::Sign(S.SledAt) * kSledHalf; S.SledSign = -FMath::Sign(S.SledAt); }
		const FVector At = V->GetActorLocation();
		V->SetActorLocation(FVector(kSled.X, kSled.Y + S.SledAt, At.Z), false, nullptr, ETeleportType::TeleportPhysics);
	}

	// The kill house clock starts at the door.
	if (S.Run == FStations::ERun::Armed && Me)
	{
		const FVector At = Me->GetActorLocation();
		if (At.X > kHx0 && At.X < kHx3 && At.Y > kHyBack && At.Y < kHyFront) { S.Run = FStations::ERun::Running; S.RunStart = T; }
	}

	// The course: whichever vehicle crosses the start line is timed through every obstacle and back to the line.
	for (TActorIterator<AContactVehicle> It(World); It; ++It)
	{
		if (!It->Seats[0]) { continue; }
		const FVector2D At(It->GetActorLocation());
		auto Passed = [&At](int32 i) { return FVector2D::Distance(At, kCourse[i].At) < kCourse[i].Radius; };
		if (*It != S.Lapping.Get() || S.Leg == 0) { if (Passed(0)) { S.Lapping = *It; S.Leg = 1; S.LapStart = T; } continue; }
		if (S.Leg == 1 && Passed(0)) { S.LapStart = T; continue; }   // still on the line
		if (S.Leg < kGates && Passed(S.Leg)) { ++S.Leg; continue; }
		if (S.Leg == kGates && Passed(0))
		{
			S.LastLap = T - S.LapStart;
			if (S.BestLap <= 0.0 || S.LastLap < S.BestLap) { S.BestLap = S.LastLap; }
			S.Leg = 1; S.LapStart = T;
		}
	}

	// Casualties: put down once the ground is there to lie on. They bleed only while somebody is near enough to help.
	if (S.bCasualtiesDue && !AContactTerrainStreamer::AnyTerrainWithoutCollisionAt(World, FVector(-32500.0, -8600.0, 0.0)))
	{
		S.bCasualtiesDue = false;
		for (TWeakObjectPtr<AContactSoldier>& Old : S.Hurt) { if (Old.IsValid()) { Old->Destroy(); } }
		S.Hurt.Reset();
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		for (int32 i = 0; i < 4; ++i)
		{
			AContactSoldier* C = World->SpawnActor<AContactSoldier>(OnGround(-33400.0 + i * 600.0, -8600.0) + FVector(0.0, 0.0, 92.0), FRotator(0.f, 90.f, 0.f), P);
			S.Hurt.Add(C);
			if (!C || !C->Medical) { continue; }
			if (UContactMovementComponent* Move = C->GetContactMovement()) { Move->bRunPhysicsWithNoController = true; Move->SetDefaultMovementMode(); }
			if (Me) { C->SetFaction(Me->GetFactionIndex()); }
			FContactMedicalModel& M = C->Medical->GetModel();
			using R = EContactBodyRegion; using K = EContactWoundKind;
			if (i == 0) { M.AddWound(R::LegL, K::Gunshot, 0.55f); }
			else if (i == 1) { M.AddWound(R::ArmR, K::Gunshot, 0.35f); M.AddWound(R::Torso, K::Gunshot, 0.3f); }
			else if (i == 2) { M.AddWound(R::Torso, K::Blast, 0.5f); M.AddWound(R::LegR, K::Blast, 0.45f); }
			else { M.AddWound(R::Head, K::Cut, 0.25f); }
			M.Stun(3.f);
		}
	}
	for (TWeakObjectPtr<AContactSoldier>& W : S.Hurt)
	{
		AContactSoldier* C = W.Get();
		if (!C || !C->Medical) { continue; }
		FContactMedicalModel& M = C->Medical->GetModel();
		const bool bNear = Me && FVector::Dist(Me->GetActorLocation(), C->GetActorLocation()) < 1500.0;
		C->Medical->SetComponentTickEnabled(bNear || M.IsStabilised());
		if (!M.IsDead() && !M.IsStabilised()) { M.Stun(3.f); }   // out cold until the bleeding is dealt with, then they come round
	}

	// What the boards say, four times a second.
	S.BoardClock -= Dt;
	if (S.BoardClock > 0.0) { return; }
	S.BoardClock = 0.25;
	for (const FStations::FBench& B : S.Benches)
	{
		if (!B.Paper.IsValid()) { continue; }
		const TArray<FVector2D>& H = B.Paper->GetHits();
		SetBoard(B.Terminal, 0, FString::Printf(TEXT("%d ROUNDS AT %d m"), H.Num(), B.Metres));
		if (H.Num() == 0) { SetBoard(B.Terminal, 1, TEXT("Aim at the middle and fire a group")); SetBoard(B.Terminal, 2, TEXT("")); continue; }
		const FVector2D C = AContactRangeTarget::GroupCentre(H);
		SetBoard(B.Terminal, 1, H.Num() > 1 ? FString::Printf(TEXT("GROUP %.1f cm ACROSS"), AContactRangeTarget::GroupSizeCm(H)) : FString(TEXT("ONE HOLE")));
		SetBoard(B.Terminal, 2, FString::Printf(TEXT("CENTER %.1f cm %s, %.1f cm %s"), FMath::Abs(C.X), Offset(C.X, TEXT("right"), TEXT("left")), FMath::Abs(C.Y), Offset(C.Y, TEXT("high"), TEXT("low"))));
	}
	SetBoard(TEXT("lanes"), 0, S.Lanes.Score());
	SetBoard(TEXT("lanes"), 1, FString::Printf(TEXT("MOVING TARGETS HIT %d"), S.Movers.Hits));
	SetBoard(TEXT("hill"), 0, S.Hill.Score());
	SetBoard(TEXT("hill"), 1, TEXT("Distances are from the sandbags"));
	SetBoard(TEXT("guns"), 0, S.Guns.Score());
	SetBoard(TEXT("grenades"), 0, FString::Printf(TEXT("GRENADES: %d OF %d DOWN"), S.Pits.All.Num() - S.Pits.CountUp(), S.Pits.All.Num()));
	SetBoard(TEXT("grenades"), 1, FString::Printf(TEXT("LAUNCHER: %d HIT, %d STANDING"), S.Launchers.Hits, S.Launchers.CountUp()));

	for (int32 i = 0; i < 4; ++i) { SetBoard(TEXT("armor"), i, S.Report.IsValidIndex(i) ? S.Report[i] : (i == 0 ? FString(TEXT("No hits yet")) : FString())); }
	FString Out;
	for (const FStations::FHulk& H : S.Hulks) { if (H.Car.IsValid() && !H.Car->CanDrive()) { Out += (Out.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(H.Name) + (H.Car->IsWrecked() ? TEXT(" destroyed") : TEXT(" stopped")); } }
	SetBoard(TEXT("armor"), 5, Out);

	{
		using E = FStations::ERun;
		const int32 Shots = Me && Me->Weapon ? Me->Weapon->GetShotsFired() - S.ShotsAtStart : 0;
		if (S.Run == E::Idle) { SetBoard(TEXT("house"), 0, TEXT("Red: shoot. Blue: do not, 5 s penalty")); SetBoard(TEXT("house"), 1, TEXT("The clock starts at the door marked IN")); SetBoard(TEXT("house"), 2, TEXT("")); }
		else if (S.Run == E::Armed) { SetBoard(TEXT("house"), 0, TEXT("READY: GO IN")); SetBoard(TEXT("house"), 1, FString::Printf(TEXT("%d HOSTILES"), S.HostilesLeft)); SetBoard(TEXT("house"), 2, TEXT("")); }
		else if (S.Run == E::Running) { SetBoard(TEXT("house"), 0, FString::Printf(TEXT("TIME %.1f s"), T - S.RunStart)); SetBoard(TEXT("house"), 1, FString::Printf(TEXT("%d HOSTILES LEFT"), S.HostilesLeft)); SetBoard(TEXT("house"), 2, FString::Printf(TEXT("FRIENDLIES HIT %d"), S.FriendliesHit)); }
		else if (!S.Rooms.IsEmpty() && !GetBoardText(TEXT("house")).StartsWith(TEXT("CLEAR")))
		{
			// Written once, when the last hostile falls: shots fired afterwards do not count.
			SetBoard(TEXT("house"), 0, FString::Printf(TEXT("CLEAR IN %.1f s"), S.RunTime));
			SetBoard(TEXT("house"), 1, FString::Printf(TEXT("ACCURACY %d%%  (%d HITS, %d SHOTS)"), Shots > 0 ? FMath::Min(100, FMath::RoundToInt(100.f * S.RoomHits / Shots)) : 0, S.RoomHits, Shots));
			SetBoard(TEXT("house"), 2, FString::Printf(TEXT("FRIENDLIES HIT %d  (+%d s)"), S.FriendliesHit, S.FriendliesHit * 5));
		}
		SetBoard(TEXT("house"), 3, S.Best > 0.0 ? FString::Printf(TEXT("BEST %.1f s"), S.Best) : FString());
	}

	SetBoard(TEXT("course"), 0, S.Leg == 0 ? FString(TEXT("Drive through the start posts")) : FString::Printf(TEXT("TIME %.1f s   NEXT: %s"), T - S.LapStart, S.Leg < kGates ? kCourse[S.Leg].Name : TEXT("FINISH")));
	SetBoard(TEXT("course"), 1, S.LastLap > 0.0 ? FString::Printf(TEXT("LAST %.1f s   BEST %.1f s"), S.LastLap, S.BestLap) : FString(TEXT("Slopes, mud, water, gates, and back")));
	SetBoard(TEXT("course"), 2, FString::Printf(TEXT("GUN TARGETS HIT %d OF %d"), S.Gunnery.Hits, S.Gunnery.All.Num()));
	SetBoard(TEXT("course"), 3, TEXT("The IFV and the tank fire from the driver's seat"));

	for (int32 i = 0; i < 4; ++i)
	{
		const AContactSoldier* C = S.Hurt.IsValidIndex(i) ? S.Hurt[i].Get() : nullptr;
		FString Line = TEXT("-");
		if (C && C->Medical)
		{
			const FContactMedicalModel& M = C->Medical->GetModel();
			if (M.IsDead()) { Line = TEXT("DIED"); }
			else if (M.IsStabilised()) { Line = M.IsConscious() ? TEXT("STABLE AND AWAKE") : TEXT("STABLE, COMING ROUND"); }
			else
			{
				EContactBodyRegion Where = EContactBodyRegion::Torso;
				const EContactTreatment Next = M.NextTreatment(Where);
				Line = FString::Printf(TEXT("BLOOD %d%%, NEEDS %s: %s"), FMath::RoundToInt(M.GetBloodFraction() * 100.f), Next == EContactTreatment::Tourniquet ? TEXT("TOURNIQUET") : TEXT("DRESSING"), LexToString(Where));
			}
		}
		SetBoard(TEXT("medical"), i, FString::Printf(TEXT("%d  %s"), i + 1, *Line));
	}
	SetBoard(TEXT("medical"), 4, TEXT("They bleed only while you are near"));

	if (AContactSupplyDepot* D = S.Depot.Get())
	{
		if (Me) { D->Side = Me->GetFaction().Side; }
		for (int32 i = 0; i < 4; ++i) { D->Stock[i] = FMath::Max(D->Stock[i], 2000); }
	}
	int32 Built = 0;
	for (TActorIterator<AContactBuiltPiece> It(World); It; ++It) { ++Built; }
	SetBoard(TEXT("building"), 2, FString::Printf(TEXT("PIECES BUILT %d"), Built));
}
