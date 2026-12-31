// CONTACT - ContactSystems

#include "ContactTrainingRange.h"
#include "ContactCloth.h"
#include "ContactMeshKit.h"
#include "ContactModels.h"
#include "ContactSoldier.h"
#include "ContactTerrain.h"
#include "ContactUserSettings.h"
#include "ContactLog.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

namespace
{
	const FColor kInk(238, 236, 224), kAmber(255, 190, 60), kDim(150, 150, 140);

	// The armory stands on the left of the spawn yard with its open front facing the middle. In its own frame +X is out of the front, Y runs along the wall.
	const FVector kArmoryAt(-30000.0, -4400.0, 3.0);
	constexpr float kArmoryYaw = 90.f;
	constexpr double kHalfDepth = 300.0, kHalfWidth = 830.0, kHeight = 310.0, kFloor = 8.0;
	const FVector kBenchAt(110.0, 0.0, 0.0);
	const FVector kBoardAt(-28000.0, 750.0, 0.0);
	const FVector kTowerAt(-34000.0, 8300.0, 0.0);

	FTransform Upright(const FVector& At) { return FTransform(FRotator(90.f, 0.f, 0.f), At); }

	/** A round bar from A to B. */
	void Bar(FContactMeshSection& S, const FVector& A, const FVector& B, double Radius)
	{
		S.AddCylinder(FTransform(FRotationMatrix::MakeFromX(B - A).ToQuat(), A), 0.0, FVector::Dist(A, B), Radius, Radius, 10, true);
	}

	FString InteractKey()
	{
		const UContactUserSettings* S = UContactUserSettings::Get();
		return (S ? S->GetKey(TEXT("Interact")) : ContactKeybinds::DefaultKey(TEXT("Interact"))).GetDisplayName(false).ToString();
	}
}

AContactTrainingRange::AContactTrainingRange()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetCanBeDamaged(false);
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	ArmoryRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Armory"));
	ArmoryRoot->SetupAttachment(Root);
	ArmoryRoot->SetRelativeLocationAndRotation(kArmoryAt, FRotator(0.f, kArmoryYaw, 0.f));
}

AContactTrainingRange* AContactTrainingRange::Find(const UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<AContactTrainingRange> It(const_cast<UWorld*>(World)); It; ++It) { return *It; }
	return nullptr;
}

void AContactTrainingRange::BeginPlay()
{
	Super::BeginPlay();
	if (bBuilt) { return; }
	bBuilt = true;
	BuildArmory();
	BuildWaterTower();
	BuildDirectionBoard();
	RaiseFlags();
	BuildStations();
	UE_LOG(LogContact, Display, TEXT("CONTACT: training range ready, %d things to use"), Items.Num());
}

UProceduralMeshComponent* AContactTrainingRange::AddMesh(const FContactMeshKit& Kit, USceneComponent* Parent, bool bCollision, EContactSurface Surface)
{
	UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(this);
	M->SetupAttachment(Parent);
	M->RegisterComponent();
	Kit.Build(M, bCollision);
	if (bCollision)
	{
		M->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		M->SetCollisionResponseToAllChannels(ECR_Block);
		M->BodyInstance.SetPhysMaterialOverride(ContactMaterials::PhysicalFor(Surface));
	}
	else { M->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
	return M;
}

USceneComponent* AContactTrainingRange::AddAnchor(USceneComponent* Parent, const FVector& Local, float YawDeg)
{
	USceneComponent* A = NewObject<USceneComponent>(this);
	A->SetupAttachment(Parent);
	A->SetRelativeLocationAndRotation(Local, FRotator(0.f, YawDeg, 0.f));
	A->RegisterComponent();
	return A;
}

UTextRenderComponent* AContactTrainingRange::AddText(USceneComponent* Parent, const FString& Text, const FVector& Local, float YawDeg, float Size, const FColor& Colour, bool bCentre)
{
	UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
	T->SetupAttachment(Parent);
	T->SetRelativeLocationAndRotation(Local, FRotator(0.f, YawDeg, 0.f));
	T->SetText(FText::FromString(Text));
	T->SetWorldSize(Size);
	T->SetHorizontalAlignment(bCentre ? EHTA_Center : EHTA_Left);
	T->SetVerticalAlignment(EVRTA_TextCenter);
	T->SetTextRenderColor(Colour);
	T->SetCastShadow(false);
	T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	T->RegisterComponent();
	return T;
}

int32 AContactTrainingRange::MagazinesFor(EContactWeapon Kind)
{
	if (Kind == EContactWeapon::GrenadeLauncher) { return 13; }
	if (Kind == EContactWeapon::Rpg) { return 6; }
	return ContactWeapons::IsSidearm(Kind) ? 5 : 8;
}

FString AContactTrainingRange::IdleText(const FItem& Item) const
{
	switch (Item.Type)
	{
	case EContactRangeItem::Weapon: return ContactWeapons::DisplayName(Item.Kind);
	case EContactRangeItem::Supplies: return TEXT("AMMUNITION AND GRENADES");
	case EContactRangeItem::Control: return Item.Text ? Item.Text() : FString();
	default: return TEXT("ROLE AND LOADOUT");
	}
}

void AContactTrainingRange::AddWeapon(EContactWeapon Kind, const FVector& Local)
{
	// Muzzle to the viewer's left. The model hangs by the middle of its bounds, whatever its own origin is.
	const FString Slug = ContactWeapons::ModelSlug(Kind);
	USceneComponent* Hook = AddAnchor(ArmoryRoot, Local, 90.f);
	FBox Bounds(ForceInit);
	if (!Slug.IsEmpty() && ContactAssets::HasModel(Slug))
	{
		Bounds = ContactAssets::GetDef(Slug).Bounds();
		USceneComponent* Holder = AddAnchor(Hook, Bounds.IsValid ? -Bounds.GetCenter() : FVector::ZeroVector, 0.f);
		ContactAssets::Spawn(this, Holder, Slug, ContactAssets::ECollision::None, false);
	}
	else
	{
		const FContactMeshKit Kit = Kind == EContactWeapon::GrenadeLauncher ? ContactModels::BuildGrenadeLauncher() : (Kind == EContactWeapon::Rpg ? ContactModels::BuildRpg() : ContactModels::BuildRifle());
		Bounds = Kit.Bounds();
		AddMesh(Kit, AddAnchor(Hook, -Bounds.GetCenter(), 0.f), false, EContactSurface::Metal)->SetCastShadow(false);
	}

	FItem Item;
	Item.Type = EContactRangeItem::Weapon;
	Item.Kind = Kind;
	Item.At = ArmoryRoot->GetComponentTransform().TransformPosition(Local);
	Item.Label = AddText(ArmoryRoot, ContactWeapons::DisplayName(Kind), FVector(-kHalfDepth + 9.5, Local.Y, Local.Z - 20.0), 0.f, 6.5f, kInk);
	Items.Add(Item);
}

void AContactTrainingRange::BuildArmory()
{
	// ---- the hut: a plywood box with an open front, a tin roof and a black board on the back wall for the names ----
	FContactMeshKit Kit;
	FContactMeshSection& Ply = Kit.Section(TEXT("Wood"));
	FContactMeshSection& Frame = Kit.Section(TEXT("Int_WoodDark"));
	FContactMeshSection& Tin = Kit.Section(TEXT("Metal"));
	FContactMeshSection& Black = Kit.Section(TEXT("Int_MatteBlack"));
	auto Box = [](FContactMeshSection& S, const FVector& Min, const FVector& Max) { S.AddBox(FTransform((Min + Max) * 0.5), (Max - Min) * 0.5); };
	const double D = kHalfDepth, W = kHalfWidth, H = kHeight;
	Box(Ply, FVector(-D, -W, -20.0), FVector(D, W, kFloor));
	Box(Ply, FVector(-D - 6.0, -W, 0.0), FVector(-D, W, H));
	Box(Ply, FVector(-D, -W - 6.0, 0.0), FVector(D, -W, H));
	Box(Ply, FVector(-D, W, 0.0), FVector(D, W + 6.0, H));
	Tin.AddBox(FTransform(FRotator(3.f, 0.f, 0.f), FVector(20.0, 0.0, H + 20.0)), FVector(D + 70.0, W + 50.0, 3.0));   // rises toward the open front
	for (const double Y : { -W + 6.0, -W / 3.0, W / 3.0, W - 6.0 }) { Box(Frame, FVector(D - 12.0, Y - 6.0, 0.0), FVector(D, Y + 6.0, H + 26.0)); }
	for (int32 i = 0; i <= 6; ++i) { const double Y = -W + 6.0 + i * (2.0 * W - 12.0) / 6.0; Box(Frame, FVector(-D, Y - 4.0, kFloor), FVector(-D + 5.0, Y + 4.0, H)); }
	Box(Frame, FVector(D - 12.0, -W, H - 6.0), FVector(D, W, H + 22.0));
	// A name strip under each of the three rows of weapons.
	const double RowZ[3] = { 184.0, 132.0, 80.0 };
	for (const double Z : RowZ) { Box(Black, FVector(-D + 5.0, -W + 8.0, Z - 26.0), FVector(-D + 8.0, W - 8.0, Z - 14.0)); }
	Box(Black, FVector(D, -190.0, H - 34.0), FVector(D + 4.0, 190.0, H + 30.0));   // the sign over the front
	// The supply bench.
	const double BenchTop = kFloor + 84.0;
	Box(Ply, FVector(kBenchAt.X - 38.0, -130.0, BenchTop - 5.0), FVector(kBenchAt.X + 38.0, 130.0, BenchTop));
	for (const double SX : { -32.0, 32.0 }) { for (const double SY : { -122.0, 122.0 }) { Box(Frame, FVector(kBenchAt.X + SX - 4.0, SY - 4.0, kFloor), FVector(kBenchAt.X + SX + 4.0, SY + 4.0, BenchTop - 5.0)); } }
	Box(Black, FVector(kBenchAt.X - 41.0, -100.0, BenchTop - 26.0), FVector(kBenchAt.X - 38.0, 100.0, BenchTop - 8.0));
	Box(Black, FVector(kBenchAt.X + 38.0, -100.0, BenchTop - 26.0), FVector(kBenchAt.X + 41.0, 100.0, BenchTop - 8.0));
	// The role board on the end wall.
	Box(Black, FVector(-90.0, W - 5.0, 105.0), FVector(130.0, W, 215.0));
	AddMesh(Kit, ArmoryRoot, true, EContactSurface::Wood);
	AddText(ArmoryRoot, TEXT("ARMORY"), FVector(D + 5.0, 0.0, H - 2.0), 0.f, 62.f, kInk);

	// ---- three work lamps under the roof, so the names on the back wall can be read in its shade ----
	for (const double Y : { -W * 0.62, 0.0, W * 0.62 })
	{
		UPointLightComponent* Lamp = NewObject<UPointLightComponent>(this);
		Lamp->SetupAttachment(ArmoryRoot);
		Lamp->SetRelativeLocation(FVector(60.0, Y, H - 30.0));
		Lamp->SetIntensityUnits(ELightUnits::Candelas);
		Lamp->SetIntensity(90.f);
		Lamp->SetLightColor(FColor(255, 232, 200));
		Lamp->SetAttenuationRadius(900.f);
		Lamp->SetSourceRadius(8.f);
		Lamp->SetCastShadows(false);
		Lamp->MaxDrawDistance = 6000.f;
		Lamp->MaxDistanceFadeRange = 1500.f;
		Lamp->RegisterComponent();
	}

	// ---- every weapon in the game: long arms in two rows, sidearms along the bottom ----
	TArray<EContactWeapon> Long, Side;
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(i);
		(ContactWeapons::IsSidearm(K) ? Side : Long).Add(K);
	}
	auto Row = [&](const TArray<EContactWeapon>& Kinds, int32 First, int32 Count, double Z)
	{
		const double Step = (2.0 * W - 40.0) / FMath::Max(Count, 1);
		for (int32 i = 0; i < Count; ++i) { AddWeapon(Kinds[First + i], FVector(-D + 16.0, W - 20.0 - Step * (i + 0.5), Z)); }   // left to right as you face the wall
	};
	const int32 Top = (Long.Num() + 1) / 2;
	Row(Long, 0, Top, RowZ[0]);
	Row(Long, Top, Long.Num() - Top, RowZ[1]);
	Row(Side, 0, Side.Num(), RowZ[2]);

	// ---- supplies: one bench, labelled on both sides ----
	auto Prop = [&](const TCHAR* Slug, const FVector& Local, float Yaw) { ContactAssets::Spawn(this, AddAnchor(ArmoryRoot, Local, Yaw), Slug, ContactAssets::ECollision::Query, true); };
	Prop(TEXT("ammo-can"), FVector(kBenchAt.X, -95.0, BenchTop), 80.f);
	Prop(TEXT("ammo-can"), FVector(kBenchAt.X + 6.0, -60.0, BenchTop), 95.f);
	Prop(TEXT("first-aid-kit"), FVector(kBenchAt.X, 10.0, BenchTop), 10.f);
	Prop(TEXT("hiking-backpack"), FVector(kBenchAt.X, 85.0, BenchTop), 160.f);
	Prop(TEXT("pine-supply-crate"), FVector(-60.0, -W + 60.0, kFloor), 4.f);
	Prop(TEXT("pine-supply-crate"), FVector(30.0, -W + 58.0, kFloor), -6.f);
	AddText(ArmoryRoot, TEXT("AMMUNITION AND GRENADES"), FVector(kBenchAt.X + 42.0, 0.0, BenchTop - 17.0), 0.f, 9.f, kInk);
	{
		FItem Item;
		Item.Type = EContactRangeItem::Supplies;
		Item.At = ArmoryRoot->GetComponentTransform().TransformPosition(FVector(kBenchAt.X, 0.0, BenchTop));
		Item.LookRadius = 90.f;
		Item.Label = AddText(ArmoryRoot, IdleText(Item), FVector(kBenchAt.X - 42.0, 0.0, BenchTop - 17.0), 180.f, 9.f, kInk);
		Items.Add(Item);
	}

	// ---- the role board: opens the ordinary role and loadout screen ----
	{
		AddText(ArmoryRoot, TEXT("Rifleman, medic, engineer,"), FVector(20.0, W - 6.0, 160.0), -90.f, 10.f, kInk);
		AddText(ArmoryRoot, TEXT("marksman, anti-tank and the rest"), FVector(20.0, W - 6.0, 146.0), -90.f, 10.f, kInk);
		FItem Item;
		Item.Type = EContactRangeItem::Roles;
		Item.At = ArmoryRoot->GetComponentTransform().TransformPosition(FVector(20.0, W - 6.0, 160.0));
		Item.LookRadius = 100.f;
		Item.Label = AddText(ArmoryRoot, IdleText(Item), FVector(20.0, W - 6.0, 190.0), -90.f, 15.f, kAmber);
		Items.Add(Item);
	}
}

void AContactTrainingRange::BuildWaterTower()
{
	// A placeholder until there is a proper model: a tank on four braced legs, tall enough to steer by from anywhere on the range.
	FContactMeshKit Kit;
	FContactMeshSection& Steel = Kit.Section(TEXT("Metal"));
	FContactMeshSection& Paint = Kit.Section(TEXT("Obj_Paint"));
	const double TankZ = 1650.0;
	auto Leg = [&](int32 i, double Z) { const double R = FMath::Lerp(470.0, 300.0, Z / TankZ), A = FMath::DegreesToRadians(45.0 + 90.0 * i); return FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Z); };
	for (int32 i = 0; i < 4; ++i)
	{
		Bar(Steel, Leg(i, -20.0), Leg(i, TankZ), 14.0);
		for (const double Z : { 550.0, 1100.0 }) { Bar(Steel, Leg(i, Z), Leg(i + 1, Z), 7.0); }
		for (const double Z : { 0.0, 550.0, 1100.0 }) { Bar(Steel, Leg(i, Z), Leg(i + 1, Z + 550.0), 3.5); Bar(Steel, Leg(i + 1, Z), Leg(i, Z + 550.0), 3.5); }
	}
	Steel.AddCylinder(Upright(FVector(0, 0, TankZ)), 0.0, 12.0, 480.0, 480.0, 32, true);           // the walkway
	for (int32 i = 0; i < 16; ++i)
	{
		const double A = 2.0 * PI * i / 16.0, B = 2.0 * PI * (i + 1) / 16.0;
		const FVector P(FMath::Cos(A) * 470.0, FMath::Sin(A) * 470.0, TankZ + 12.0), Q(FMath::Cos(B) * 470.0, FMath::Sin(B) * 470.0, TankZ + 12.0);
		Bar(Steel, P, P + FVector(0, 0, 100.0), 2.5);
		Bar(Steel, P + FVector(0, 0, 100.0), Q + FVector(0, 0, 100.0), 2.5);
	}
	Paint.AddCylinder(Upright(FVector(0, 0, TankZ + 12.0)), 0.0, 620.0, 400.0, 400.0, 40, true);   // the tank
	Paint.AddCylinder(Upright(FVector(0, 0, TankZ + 632.0)), 0.0, 130.0, 415.0, 30.0, 40, true);   // its lid
	Bar(Steel, FVector(0, 0, -20.0), FVector(0, 0, TankZ), 22.0);                                 // the standpipe
	USceneComponent* At = AddAnchor(GetRootComponent(), kTowerAt, 0.f);
	AddMesh(Kit, At, true, EContactSurface::Metal);
	// Named on the side that faces the yard.
	const double Yaw = -60.0, R = FMath::DegreesToRadians(Yaw);
	AddText(At, TEXT("RANGE"), FVector(FMath::Cos(R) * 412.0, FMath::Sin(R) * 412.0, TankZ + 330.0), static_cast<float>(Yaw), 110.f, FColor(40, 44, 40));
}

void AContactTrainingRange::BuildDirectionBoard()
{
	struct FLine { const TCHAR* Arrow; const TCHAR* Name; bool bOpen; };
	static const FLine Lines[] =
	{
		{ TEXT("<"), TEXT("ARMORY"), true },
		{ TEXT("^"), TEXT("RIFLE LANES"), true },
		{ TEXT("<"), TEXT("ZEROING"), true },
		{ TEXT("<"), TEXT("MARKSMAN HILL"), true },
		{ TEXT("<"), TEXT("MEDICAL"), true },
		{ TEXT("<"), TEXT("KILL HOUSE"), true },
		{ TEXT("<"), TEXT("BUILDING AREA"), true },
		{ TEXT(">"), TEXT("MACHINE GUN LINE"), true },
		{ TEXT(">"), TEXT("GRENADES AND LAUNCHERS"), true },
		{ TEXT(">"), TEXT("ANTI-ARMOR"), true },
		{ TEXT(">"), TEXT("VEHICLE COURSE"), true },
	};
	constexpr double HalfW = 250.0, Bottom = 70.0, Step = 27.0;
	const double Top = Bottom + 24.0 + UE_ARRAY_COUNT(Lines) * Step + 62.0;
	FContactMeshKit Kit;
	FContactMeshSection& Frame = Kit.Section(TEXT("Int_WoodDark"));
	FContactMeshSection& Black = Kit.Section(TEXT("Int_MatteBlack"));
	Black.AddBox(FTransform(FVector(0.0, 0.0, (Bottom + Top) * 0.5)), FVector(3.0, HalfW, (Top - Bottom) * 0.5));
	for (const double Y : { -HalfW, HalfW }) { Frame.AddBox(FTransform(FVector(0.0, Y, Top * 0.5)), FVector(7.0, 7.0, Top * 0.5 + 12.0)); }
	for (const double Z : { Bottom, Top }) { Frame.AddBox(FTransform(FVector(0.0, 0.0, Z)), FVector(5.0, HalfW, 5.0)); }
	// Turned to face the spawn points: the reader stands at -X and looks along +X, so the text's own left is at -Y in the world.
	USceneComponent* At = AddAnchor(GetRootComponent(), kBoardAt, 180.f);
	AddMesh(Kit, At, true, EContactSurface::Wood);
	AddText(At, TEXT("TRAINING RANGE"), FVector(4.0, 0.0, Top - 32.0), 0.f, 42.f, kAmber);
	double Z = Top - 78.0;
	for (const FLine& L : Lines)
	{
		const FColor C = L.bOpen ? kInk : kDim;
		AddText(At, L.Arrow, FVector(4.0, HalfW - 32.0, Z), 0.f, 24.f, L.bOpen ? kAmber : kDim);
		AddText(At, L.Name, FVector(4.0, HalfW - 62.0, Z), 0.f, 22.f, C, false);
		AddText(At, L.bOpen ? TEXT("OPEN") : TEXT("CLOSED"), FVector(4.0, -HalfW + 62.0, Z), 0.f, 18.f, L.bOpen ? FColor(120, 220, 120) : kDim);
		Z -= Step;
	}
}

void AContactTrainingRange::RaiseFlags()
{
	// Flags along the firing line: the range is live, and they show the wind.
	FActorSpawnParameters P;
	P.Owner = this;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const double Y : { -12000.0, -6400.0, 6400.0, 12000.0 }) { GetWorld()->SpawnActor<AContactCloth>(FVector(-23900.0, Y, 0.0), FRotator::ZeroRotator, P); }
}

int32 AContactTrainingRange::ItemInView(const FVector& Eye, const FVector& Look) const
{
	const FVector Dir = Look.GetSafeNormal();
	int32 Best = INDEX_NONE;
	double BestMiss = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		const FVector To = Items[i].At - Eye;
		const double Along = FVector::DotProduct(To, Dir);
		if (Along <= 0.0 || To.SizeSquared() > FMath::Square(static_cast<double>(ReachCm))) { continue; }
		const double Miss = (To - Dir * Along).Size() / Items[i].LookRadius;
		if (Miss < 1.0 && Miss < BestMiss) { BestMiss = Miss; Best = i; }
	}
	return Best;
}

void AContactTrainingRange::GiveWeapon(AContactSoldier* Who, EContactWeapon Kind)
{
	if (!Who || !Who->Weapon) { return; }
	// One long arm and one sidearm: the new weapon goes in hand and takes the place of its own sort. The other is kept, and filled up.
	UContactWeaponComponent* Gun = Who->Weapon;
	const bool bSide = ContactWeapons::IsSidearm(Kind);
	TArray<UContactWeaponComponent::FKitEntry> Kit = { { Kind, MagazinesFor(Kind) } };
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(i);
		if (Gun->Carries(K) && ContactWeapons::IsSidearm(K) != bSide) { Kit.Add({ K, MagazinesFor(K) }); break; }
	}
	Gun->SetCarried(Kit);
	Who->ShowWeapon(Kind);
	Who->ClientNotice(FString::Printf(TEXT("%s, with full ammunition"), ContactWeapons::DisplayName(Kind)));
}

void AContactTrainingRange::GiveSupplies(AContactSoldier* Who)
{
	if (!Who || !Who->Weapon) { return; }
	for (int32 i = 0; i < static_cast<int32>(EContactWeapon::Count); ++i)
	{
		const EContactWeapon K = static_cast<EContactWeapon>(i);
		if (Who->Weapon->Carries(K)) { Who->Weapon->SetReserveFor(K, (MagazinesFor(K) - 1) * ContactWeapons::SpecFor(K).MagazineSize); }
	}
	Who->GiveGrenades(6, 4, 4);
	Who->ClientNotice(TEXT("Full ammunition, 6 frag, 4 smoke, 4 flash"));
}

bool AContactTrainingRange::Use(AContactSoldier* Who, int32 Index)
{
	if (!HasAuthority() || !Who || !Who->Weapon || !Items.IsValidIndex(Index)) { return false; }
	const FItem& Item = Items[Index];
	if (FVector::Dist(Who->GetActorLocation(), Item.At) > ReachCm + 100.f) { return false; }
	switch (Item.Type)
	{
	case EContactRangeItem::Weapon: GiveWeapon(Who, Item.Kind); return true;
	case EContactRangeItem::Supplies: GiveSupplies(Who); return true;
	case EContactRangeItem::Control:
		if (!Item.Press) { return false; }
		Item.Press(Who);
		LabelClock = 1.f;   // the button may say something else now
		return true;
	default: return false;
	}
}

void AContactTrainingRange::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TickStations(DeltaSeconds);
	LabelClock += DeltaSeconds;
	if (LabelClock < 0.08f) { return; }
	LabelClock = 0.f;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	int32 Now = INDEX_NONE;
	if (PC && PC->IsLocalController() && PC->GetPawn())
	{
		FVector Eye; FRotator Look;
		PC->GetPlayerViewPoint(Eye, Look);
		Now = ItemInView(Eye, Look.Vector());
	}
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		FItem& Item = Items[i];
		if (!Item.Label || (Item.Type != EContactRangeItem::Control && i != Now && i != Highlighted)) { continue; }
		const FString Text = i == Now ? FString::Printf(TEXT("[%s]  %s"), *InteractKey(), *IdleText(Item)) : IdleText(Item);
		if (Text == Item.Shown) { continue; }
		Item.Shown = Text;
		Item.Label->SetText(FText::FromString(Text));
		Item.Label->SetTextRenderColor(i == Now || Item.Type == EContactRangeItem::Roles ? kAmber : kInk);
	}
	Highlighted = Now;
}
