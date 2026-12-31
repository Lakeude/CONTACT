// CONTACT - tests: destruction, cloth, video files, settings.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactDestruction.h"
#include "ContactProcBuilding.h"
#include "ContactCloth.h"
#include "ContactBallistics.h"
#include "ContactMedical.h"
#include "ContactVideo.h"
#include "ContactUserSettings.h"
#include "ContactWeather.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "HAL/FileManager.h"
#include "EngineUtils.h"

#define ContactDCVFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// =====================================================================================================================
// Destruction
// =====================================================================================================================

namespace
{
	AContactDestructible* SpawnWall(FContactTestWorld& T, const FVector& At, float YawDeg = 90.f)
	{
		FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AContactDestructible* W = T.World->SpawnActor<AContactDestructible>(At, FRotator(0.f, YawDeg, 0.f), P);
		return W;
	}
	bool HitsWall(UWorld* World, const FVector& From, const FVector& To, AActor* Wall)
	{
		FHitResult Hit;
		return World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility) && Hit.GetActor() == Wall;
	}
	int32 PopCount(const TArray<uint8>& Bits, int32 N) { int32 C = 0; for (int32 i = 0; i < N; ++i) { C += (Bits[i >> 3] >> (i & 7)) & 1; } return C; }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDestructionBlastTest, "Contact.Destruction.BlastMakesAHoleAndUnsupportedPartsFall", ContactDCVFlags)
bool FContactDestructionBlastTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactDestructible* Wall = SpawnWall(T, FVector(1000, 0, 0));
	if (!TestNotNull(TEXT("wall spawned"), Wall)) { return false; }
	T.Tick(5);
	const int32 Total = Wall->GetCellCount();
	TestEqual(TEXT("a 12 x 1 x 8 wall has 96 cells, all standing"), Wall->GetAliveCount(), 96);
	TestEqual(TEXT("the replicated bitmask agrees with the cells"), PopCount(Wall->AliveBits, Total), 96);
	TestEqual(TEXT("the bitmask is ceil(96/8) bytes"), Wall->AliveBits.Num(), 12);
	const int32 TrisBefore = Wall->GetTriangleCount();
	AddInfo(FString::Printf(TEXT("intact wall: %d cells, %d triangles (hidden faces are not built)"), Total, TrisBefore));
	// 12 x 8 cells: 96 quads on each big face + 8 on each end + 12 on top and bottom = 232 quads = 464 triangles. A cube per cell would be 1152.
	TestEqual(TEXT("only exposed faces are meshed (232 quads = 464 triangles, not 1152)"), TrisBefore, 464);

	const FVector Mid(0, 0, 100), MidEnd(2000, 0, 100), Side(0, 280, 100), SideEnd(2000, 280, 100);
	TestTrue(TEXT("a ray through the middle of the wall hits it"), HitsWall(T.World, Mid, MidEnd, Wall));

	// 0.5 kg of TNT two metres in front of the wall's middle.
	const float EnergyJ = 0.5f * 4.184e6f;
	const ContactExplosion::FResult R = ContactExplosion::Detonate(T.World, FVector(800, 0, 100), EnergyJ);
	T.Tick(10);
	const int32 Alive = Wall->GetAliveCount();
	AddInfo(FString::Printf(TEXT("0.5 kg TNT at 2 m: %d cells destroyed (%d left of %d), %d debris pieces, structural radius %.1f m"), R.CellsDestroyed, Alive, Total, Wall->GetDebrisSpawned(), ContactExplosion::StructuralRadiusCm(EnergyJ) * 0.01f));
	TestEqual(TEXT("the detonation reports exactly the cells that are gone"), R.CellsDestroyed, Total - Alive);
	TestTrue(TEXT("a real hole, not the whole wall (6-60 cells)"), R.CellsDestroyed >= 6 && R.CellsDestroyed <= 60);
	TestEqual(TEXT("the bitmask follows"), PopCount(Wall->AliveBits, Total), Alive);
	TestFalse(TEXT("a ray through the hole now passes"), HitsWall(T.World, Mid, MidEnd, Wall));
	TestTrue(TEXT("a ray 2.8 m to the side still hits the standing wall"), HitsWall(T.World, Side, SideEnd, Wall));
	TestTrue(TEXT("the mesh was rebuilt with fewer triangles or at least changed"), Wall->GetTriangleCount() != TrisBefore);
	TestTrue(TEXT("the blast threw debris"), Wall->GetDebrisSpawned() > 0);

	// A blast too far away does nothing at all.
	AContactDestructible* Far = SpawnWall(T, FVector(1000, 6000, 0));
	T.Tick(3);
	ContactExplosion::Detonate(T.World, FVector(800, 6000 + 3500, 100), EnergyJ);
	TestEqual(TEXT("a blast 35 m away leaves the wall untouched"), Far->GetAliveCount(), 96);

	// Support: take out the whole ground row and everything above must come down.
	AContactDestructible* Tall = SpawnWall(T, FVector(1000, -6000, 0));
	T.Tick(3);
	int32 Gone = 0;
	for (int32 X = 0; X < 12; ++X) { Gone += Tall->ApplyImpact(Tall->CellCenterWorld(X, 0, 0), FVector(1, 0, 0), 1e6f); }
	AddInfo(FString::Printf(TEXT("ground row knocked out: %d cells in total came down, %d collapsed unsupported, %d debris pieces"), Gone, Tall->GetCollapsedCount(), Tall->GetDebrisSpawned()));
	TestEqual(TEXT("with no ground row the whole wall collapses"), Tall->GetAliveCount(), 0);
	TestEqual(TEXT("84 of the cells fell because nothing held them up"), Tall->GetCollapsedCount(), 84);
	TestFalse(TEXT("nothing left to hit"), HitsWall(T.World, FVector(0, -6000, 100), FVector(2000, -6000, 100), Tall));

	// A cut that leaves an arch keeps standing: only a severed piece falls.
	AContactDestructible* Arch = SpawnWall(T, FVector(1000, -12000, 0));
	T.Tick(3);
	for (int32 X = 4; X < 8; ++X) { Arch->ApplyImpact(Arch->CellCenterWorld(X, 0, 0), FVector(1, 0, 0), 1e6f); }
	TestEqual(TEXT("an opening in the bottom row leaves the wall above held by its neighbours"), Arch->GetAliveCount(), 92);
	TestEqual(TEXT("and nothing collapses"), Arch->GetCollapsedCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactHouseInteriorBreachTest, "Contact.Destruction.AHouseBreachOpensTheInteriorWallAndPartitions", ContactDCVFlags)
bool FContactHouseInteriorBreachTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactProcBuilding* House = AContactProcBuilding::Spawn(T.World, FTransform(FVector::ZeroVector), 11, false);
	if (!TestNotNull(TEXT("house spawned"), House)) { return false; }
	T.Tick(8);

	TArray<AContactDestructible*> Exterior;
	TArray<AContactDestructible*> Partitions;
	for (TActorIterator<AContactDestructible> It(T.World); It; ++It)
	{
		AContactDestructible* Panel = *It;
		if (!Panel || (!House->OwnsWallPanel(Panel) && Panel->GetOwner() != House)) { continue; }
		if (Panel->CellCm.Y >= 18.f) { Exterior.Add(Panel); }
		else { Partitions.Add(Panel); }
	}
	TestTrue(TEXT("the house has destructible exterior walls"), Exterior.Num() > 0);
	TestTrue(TEXT("the house has destructible interior partitions"), Partitions.Num() > 0);

	const int32 LinerBefore = House->GetInteriorLinerTriangleCount();
	AddInfo(FString::Printf(TEXT("interior plaster before the breach: %d triangles, %d exterior panels, %d partitions"), LinerBefore, Exterior.Num(), Partitions.Num()));
	TestTrue(TEXT("intact exterior walls carry an interior plaster liner"), LinerBefore > 12);

	AContactDestructible* Wall = Exterior[0];
	const int32 AliveBefore = Wall->GetAliveCount();
	const FVector Hit = Wall->CellCenterWorld(Wall->Grid.X / 2, 0, FMath::Max(1, Wall->Grid.Z / 2));
	const FVector Outward = Wall->GetActorTransform().GetUnitAxis(EAxis::Y);
	const int32 Lost = Wall->ApplyBlast(Hit + Outward * 90.f, 240.f, 1.1f * 4.184e6f);
	T.Tick(4);
	House->RefreshInteriorLiner();
	const int32 LinerAfter = House->GetInteriorLinerTriangleCount();
	AddInfo(FString::Printf(TEXT("breach: %d exterior cells gone (%d left of %d), liner %d -> %d triangles"), Lost, Wall->GetAliveCount(), AliveBefore, LinerBefore, LinerAfter));
	TestTrue(TEXT("the blast opens the exterior wall"), Wall->GetAliveCount() < AliveBefore);
	TestTrue(TEXT("the interior plaster opens with the breach"), LinerAfter < LinerBefore);

	AContactDestructible* Part = Partitions[0];
	const int32 PartAlive = Part->GetAliveCount();
	const FVector PartHit = Part->CellCenterWorld(Part->Grid.X / 2, 0, FMath::Max(0, Part->Grid.Z / 2));
	const int32 PartLost = Part->ApplyImpact(PartHit, Part->GetActorForwardVector(), 1e6f);
	AddInfo(FString::Printf(TEXT("partition hit: %d cells gone, %d left of %d"), PartLost, Part->GetAliveCount(), PartAlive));
	TestTrue(TEXT("an interior partition breaks when it is hit"), Part->GetAliveCount() < PartAlive);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDestructionBulletTest, "Contact.Destruction.BulletsChipAndPeopleAreHurtByBlasts", ContactDCVFlags)
bool FContactDestructionBulletTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactDestructible* Wall = SpawnWall(T, FVector(3000, 0, 0));
	AContactSoldier* Shooter = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(30);
	const FVector From(0, 0, 112);
	const FVector Dir(1, 0, 0);
	Shooter->Weapon->SimulateBullet(From, Dir, true, Shooter);
	const int32 AfterOne = Wall->GetAliveCount();
	for (int32 i = 0; i < 12; ++i) { Shooter->Weapon->SimulateBullet(From, Dir, true, Shooter); }
	const int32 AfterMany = Wall->GetAliveCount();
	AddInfo(FString::Printf(TEXT("cells standing after 1 round: %d, after 13 rounds: %d"), AfterOne, AfterMany));
	TestEqual(TEXT("one rifle round does not destroy a cell (it carries ~1.7 kJ; a cell takes 6 kJ)"), AfterOne, 96);
	TestTrue(TEXT("thirteen rounds into the same spot chip out at least one cell"), AfterMany < 96);
	TestTrue(TEXT("but a rifle does not demolish a wall"), AfterMany > 86);

	// People: a charge hurts those near it, spares those far away, and a wall in between helps.
	FContactTestWorld U;
	U.AddFloor();
	AContactSoldier* Near = U.SpawnAs<AContactSoldier>(FVector(300, 0, 0));
	AContactSoldier* Mid = U.SpawnAs<AContactSoldier>(FVector(0, 900, 0));
	AContactSoldier* Far = U.SpawnAs<AContactSoldier>(FVector(0, -4000, 0));
	AContactSoldier* Behind = U.SpawnAs<AContactSoldier>(FVector(0, 5000 + 900, 0));
	AContactDestructible* Shield = SpawnWall(U, FVector(0, 5000 + 300, 0), 0.f);
	U.Tick(60);
	const float OneKg = 4.184e6f;
	ContactExplosion::Detonate(U.World, FVector(0, 0, 100), OneKg);
	ContactExplosion::Detonate(U.World, FVector(0, 5000, 100), OneKg);
	const float NearBlood = Near->FindComponentByClass<UContactMedicalComponent>()->GetModel().GetBloodFraction();
	auto Wounds = [](AContactSoldier* S) { return S->FindComponentByClass<UContactMedicalComponent>()->GetModel().GetWounds().Num(); };
	AddInfo(FString::Printf(TEXT("1 kg TNT: soldier 3 m away has %d wounds (dead %d); 9 m away %d wounds; 40 m away %d wounds; 9 m away behind a wall %d wounds"),
		Wounds(Near), Near->FindComponentByClass<UContactMedicalComponent>()->GetModel().IsDead(), Wounds(Mid), Wounds(Far), Wounds(Behind)));
	TestTrue(TEXT("3 m from 1 kg of TNT is fatal or close to it"), Near->FindComponentByClass<UContactMedicalComponent>()->GetModel().IsDead() || NearBlood < 0.9f || Wounds(Near) >= 2);
	TestTrue(TEXT("9 m away is still hurt"), Wounds(Mid) > 0);
	TestEqual(TEXT("40 m away is untouched"), Wounds(Far), 0);
	TestTrue(TEXT("a wall between the charge and a person reduces the injury"), Wounds(Behind) <= Wounds(Mid));
	(void)Shield;
	return true;
}

// =====================================================================================================================
// Cloth
// =====================================================================================================================

namespace
{
	/** A curtain: 20 x 12 particles at 10 cm (190 x 110 cm), pinned along its top edge at Z = 300, hanging in the YZ plane. */
	void MakeCurtain(FContactClothSim& S, const FVector& Wind)
	{
		S.Init(20, 12, 10.f);
		S.WindMS = Wind;
		S.Reset(FVector(0, 0, 300), FVector(0, 1, 0), FVector(0, 0, -1));
		for (int32 c = 0; c < 20; ++c) { S.Pin(c, 0, FVector(0, c * 10.0, 300)); }
	}
	FVector Centroid(const FContactClothSim& S) { FVector C = FVector::ZeroVector; for (const FVector& P : S.Positions()) { C += P; } return C / S.Positions().Num(); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactClothTest, "Contact.Cloth.HangsStaysIntactCatchesTheWindAndCollides", ContactDCVFlags)
bool FContactClothTest::RunTest(const FString& Parameters)
{
	// ---- hangs from its pins and stays intact ----
	FContactClothSim Calm; MakeCurtain(Calm, FVector::ZeroVector);
	for (int32 i = 0; i < 60 * 6; ++i) { Calm.Step(1.f / 60.f); }
	bool bPinsStill = true;
	for (int32 c = 0; c < 20; ++c) { bPinsStill &= Calm.Positions()[Calm.Index(c, 0)].Equals(FVector(0, c * 10.0, 300), 0.01); }
	const FVector Hem = Calm.Positions()[Calm.Index(10, 11)];
	AddInfo(FString::Printf(TEXT("calm curtain: hem centre at Z %.1f (pinned at 300, rest length 110), max edge stretch %.3f, motion %.2f cm/s"), Hem.Z, Calm.MaxStretch(), Calm.KineticMeasure()));
	TestTrue(TEXT("pinned particles do not move"), bPinsStill);
	TestTrue(TEXT("no edge is stretched more than 5%"), Calm.MaxStretch() < 1.05f);
	TestTrue(TEXT("it hangs to about its full length (hem 180-196 cm)"), Hem.Z > 180.f && Hem.Z < 196.f);
	TestTrue(TEXT("it settles (motion < 1 cm/s)"), Calm.KineticMeasure() < 1.f);

	// ---- wind pushes it downwind, harder wind pushes harder ----
	auto Downwind = [](float Speed)
	{
		FContactClothSim S; MakeCurtain(S, FVector(Speed, 0, 0));    // blowing along +X, across the curtain
		float MaxStretch = 0.f;
		for (int32 i = 0; i < 60 * 6; ++i) { S.Step(1.f / 60.f); MaxStretch = FMath::Max(MaxStretch, S.MaxStretch()); }
		return TPair<float, float>(static_cast<float>(Centroid(S).X), MaxStretch);
	};
	const auto W0 = Downwind(0.f), W1 = Downwind(1.f), W2 = Downwind(2.f), W15 = Downwind(15.f);
	AddInfo(FString::Printf(TEXT("centroid displacement downwind: 0 m/s %.1f cm, 1 m/s %.1f cm, 2 m/s %.1f cm, 15 m/s %.1f cm (the curtain is 110 cm long, so it cannot go further than ~55 cm); worst stretch at 15 m/s %.3f"), W0.Key, W1.Key, W2.Key, W15.Key, W15.Value));
	TestTrue(TEXT("no wind, no sideways drift"), FMath::Abs(W0.Key) < 5.f);
	TestTrue(TEXT("a 1 m/s breeze pushes it downwind"), W1.Key > 3.f);
	TestTrue(TEXT("2 m/s pushes it further than 1 m/s"), W2.Key > W1.Key + 5.f);
	TestTrue(TEXT("a gale blows it out nearly horizontal (centroid > 45 cm)"), W15.Key > 45.f);
	TestTrue(TEXT("a gale does not tear it (stretch < 20%)"), W15.Value < 1.20f);

	// ---- the ground stops it ----
	FContactClothSim OnGround; OnGround.Init(10, 30, 10.f); OnGround.bGround = true; OnGround.GroundZ = 0.f;
	OnGround.Reset(FVector(0, 0, 100), FVector(0, 1, 0), FVector(0, 0, -1));
	for (int32 c = 0; c < 10; ++c) { OnGround.Pin(c, 0, FVector(0, c * 10.0, 100)); }
	for (int32 i = 0; i < 60 * 8; ++i) { OnGround.Step(1.f / 60.f); }
	float MinZ = 1e9f; for (const FVector& P : OnGround.Positions()) { MinZ = FMath::Min(MinZ, static_cast<float>(P.Z)); }
	AddInfo(FString::Printf(TEXT("a 3 m curtain hung from 1 m: lowest particle at Z %.2f cm"), MinZ));
	TestTrue(TEXT("nothing sinks through the ground"), MinZ >= -0.01f);

	// ---- a sphere stops it ----
	FContactClothSim OverBall; OverBall.Init(16, 16, 8.f); OverBall.bGround = true; OverBall.GroundZ = 0.f;
	OverBall.Reset(FVector(-60, -60, 90), FVector(1, 0, 0), FVector(0, 1, 0));   // a flat sheet above a ball
	OverBall.Spheres.Add({ FVector(0, 0, 40), 30.f });
	OverBall.Pin(0, 0, FVector(-60, -60, 90)); // one pinned corner so it does not simply lie flat on the ground
	for (int32 i = 0; i < 60 * 6; ++i) { OverBall.Step(1.f / 60.f); }
	float MinD = 1e9f; for (const FVector& P : OverBall.Positions()) { MinD = FMath::Min(MinD, static_cast<float>(FVector::Dist(P, FVector(0, 0, 40)))); }
	AddInfo(FString::Printf(TEXT("sheet dropped over a 30 cm ball: closest particle %.2f cm from its centre"), MinD));
	TestTrue(TEXT("no particle is inside the ball"), MinD >= 29.9f);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactClothActorTest, "Contact.Cloth.FlagActorFollowsTheWeatherSystemsWind", ContactDCVFlags)
bool FContactClothActorTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("environment subsystem"), Env)) { return false; }
	FContactEnvironment E; E.WindMS = FVector(0, 12, 0); Env->Publish(E);
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactCloth* Flag = T.World->SpawnActor<AContactCloth>(FVector(500, 0, 0), FRotator::ZeroRotator, P);
	if (!TestNotNull(TEXT("flag spawned"), Flag)) { return false; }
	T.Tick(240);
	const int32 N = Flag->Cols * Flag->Rows;
	const FProcMeshSection* Sec = Flag->ClothMesh->GetProcMeshSection(0);
	TestTrue(TEXT("the cloth has a mesh with a front and a back face per particle"), Sec && Sec->ProcVertexBuffer.Num() == N * 2);
	TestTrue(TEXT("and a pole"), Flag->PoleMesh->GetNumSections() > 0);
	FVector Mean = FVector::ZeroVector; for (const FVector& V : Flag->Sim.Positions()) { Mean += V; } Mean /= N;
	AddInfo(FString::Printf(TEXT("flag after 4 s in a 12 m/s wind from the weather system: centroid at %.1f, %.1f, %.1f (pole at 500, 0)"), Mean.X, Mean.Y, Mean.Z));
	TestTrue(TEXT("the flag turned on its pole and streams downwind (+Y)"), Mean.Y > 60.0);
	TestTrue(TEXT("its pinned edge stays on the pole"), FVector::Dist2D(Flag->Sim.Positions()[Flag->Sim.Index(0, 0)], FVector(500, 0, 0)) < 8.0);
	return true;
}

// =====================================================================================================================
// Video files
// =====================================================================================================================

namespace
{
	TArray<uint8> MakeJpeg(int32 W, int32 H, FColor Colour, int32 Quality = 90)
	{
		TArray<FColor> Px; Px.Init(Colour, W * H);
		for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x) { FColor& C = Px[y * W + x]; const int32 Shade = (x * 40 / W); C.R = static_cast<uint8>(FMath::Clamp<int32>(C.R + Shade - 20, 0, 255)); }
		IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::JPEG);
		Wrap->SetRaw(Px.GetData(), Px.Num() * sizeof(FColor), W, H, ERGBFormat::BGRA, 8);
		return TArray<uint8>(Wrap->GetCompressed(Quality));
	}
	FLinearColor MeanColour(const TArray<uint8>& Jpeg)
	{
		IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::JPEG);
		TArray<uint8> Raw;
		if (!Wrap->SetCompressed(Jpeg.GetData(), Jpeg.Num()) || !Wrap->GetRaw(ERGBFormat::BGRA, 8, Raw)) { return FLinearColor(-1, -1, -1); }
		double R = 0, G = 0, B = 0; const int32 N = Raw.Num() / 4;
		for (int32 i = 0; i < N; ++i) { B += Raw[i * 4]; G += Raw[i * 4 + 1]; R += Raw[i * 4 + 2]; }
		return FLinearColor(R / N, G / N, B / N);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAviTest, "Contact.Video.AviFileIsStructurallyValidAndDecodes", ContactDCVFlags)
bool FContactAviTest::RunTest(const FString& Parameters)
{
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Videos/test_synthetic.avi");
	IFileManager::Get().Delete(*Path);
	FContactAviWriter W;
	if (!TestTrue(TEXT("file opened"), W.Open(Path, 96, 64, 24))) { return false; }
	const int32 Frames = 36;
	for (int32 i = 0; i < Frames; ++i)
	{
		// Frames 0-11 red, 12-23 green, 24-35 blue (odd JPEG sizes exercise the word padding).
		const FColor C = i < 12 ? FColor(200, 30, 30) : (i < 24 ? FColor(30, 200, 30) : FColor(30, 30, 200));
		TestTrue(TEXT("frame accepted"), W.AddFrame(MakeJpeg(96, 64, C, 60 + i)));
	}
	TestTrue(TEXT("file closed"), W.Close());
	const int64 Size = IFileManager::Get().FileSize(*Path);
	const ContactAvi::FInfo Info = ContactAvi::Inspect(Path, Frames);
	AddInfo(FString::Printf(TEXT("%s: %lld bytes, %dx%d @ %d fps, %d frames, %d index entries, codec %s, problem '%s'"), *Path, Size, Info.Width, Info.Height, Info.Fps, Info.Frames, Info.IndexEntries, *Info.Codec, *Info.Problem));
	TestTrue(TEXT("the structure is valid (RIFF size, header counts, index entries all agree)"), Info.bValid);
	TestEqual(TEXT("width"), Info.Width, 96);
	TestEqual(TEXT("height"), Info.Height, 64);
	TestEqual(TEXT("frame rate"), Info.Fps, 24);
	TestEqual(TEXT("frame count"), Info.Frames, Frames);
	if (Info.FirstFrames.Num() == Frames)
	{
		const FLinearColor A = MeanColour(Info.FirstFrames[3]), B = MeanColour(Info.FirstFrames[15]), C = MeanColour(Info.FirstFrames[33]);
		AddInfo(FString::Printf(TEXT("decoded means: frame 3 (%.0f,%.0f,%.0f)  frame 15 (%.0f,%.0f,%.0f)  frame 33 (%.0f,%.0f,%.0f)"), A.R, A.G, A.B, B.R, B.G, B.B, C.R, C.G, C.B));
		TestTrue(TEXT("frame 3 decodes to red"), A.R > 150 && A.G < 80 && A.B < 80);
		TestTrue(TEXT("frame 15 decodes to green"), B.G > 150 && B.R < 80 && B.B < 80);
		TestTrue(TEXT("frame 33 decodes to blue"), C.B > 150 && C.R < 80 && C.G < 80);
	}

	// A truncated file must be reported as broken, not accepted.
	TArray<uint8> Bytes; FFileHelper::LoadFileToArray(Bytes, *Path);
	Bytes.SetNum(Bytes.Num() / 2);
	const FString Cut = FPaths::ProjectSavedDir() / TEXT("Videos/test_truncated.avi");
	FFileHelper::SaveArrayToFile(Bytes, *Cut);
	TestFalse(TEXT("a truncated file is rejected"), ContactAvi::Inspect(Cut).bValid);
	return true;
}

// =====================================================================================================================
// Settings
// =====================================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSettingsTest, "Contact.Settings.ValuesClampAndSurviveASaveAndLoad", ContactDCVFlags)
bool FContactSettingsTest::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("the engine's settings object is the CONTACT one"), UContactUserSettings::Get());

	UContactUserSettings* S = NewObject<UContactUserSettings>(GetTransientPackage());
	S->SetToDefaults();
	TestEqual(TEXT("default mouse sensitivity"), S->MouseSensitivity, 1.f);
	TestEqual(TEXT("default volume"), S->MasterVolume, 1.f);
	TestFalse(TEXT("defaults are legal"), S->ClampValues());

	S->MouseSensitivity = 99.f; S->MasterVolume = -3.f; S->RecordingFps = 500; S->RecordingJpegQuality = 3;
	TestTrue(TEXT("illegal values are corrected"), S->ClampValues());
	TestEqual(TEXT("sensitivity capped at 4"), S->MouseSensitivity, 4.f);
	TestEqual(TEXT("volume floored at 0"), S->MasterVolume, 0.f);
	TestEqual(TEXT("recording fps capped at 60"), S->RecordingFps, 60);
	TestEqual(TEXT("JPEG quality floored at 40"), S->RecordingJpegQuality, 40);
	S->MouseSensitivity = NAN; S->ClampValues();
	TestEqual(TEXT("NaN becomes the default"), S->MouseSensitivity, 1.f);

	// Save, then load into a fresh object.
	const FString Ini = FPaths::ProjectSavedDir() / TEXT("Config/ContactSettingsTest.ini");
	IFileManager::Get().Delete(*Ini);
	S->MouseSensitivity = 1.75f; S->bInvertY = true; S->MasterVolume = 0.35f; S->bShowFps = true; S->RecordingFps = 24; S->RecordingJpegQuality = 92;
	S->SaveConfig(CPF_Config, *Ini);
	UContactUserSettings* L = NewObject<UContactUserSettings>(GetTransientPackage());
	L->SetToDefaults();
	L->LoadConfig(UContactUserSettings::StaticClass(), *Ini);
	AddInfo(FString::Printf(TEXT("reloaded: sensitivity %.2f invertY %d volume %.2f showFps %d recording %d fps q%d"), L->MouseSensitivity, L->bInvertY, L->MasterVolume, L->bShowFps, L->RecordingFps, L->RecordingJpegQuality));
	TestEqual(TEXT("sensitivity survives"), L->MouseSensitivity, 1.75f);
	TestTrue(TEXT("invert survives"), L->bInvertY);
	TestEqual(TEXT("volume survives"), L->MasterVolume, 0.35f);
	TestTrue(TEXT("show-fps survives"), L->bShowFps);
	TestEqual(TEXT("recording fps survives"), L->RecordingFps, 24);
	TestEqual(TEXT("recording quality survives"), L->RecordingJpegQuality, 92);
	FString Norm = Ini; FConfigCacheIni::NormalizeConfigIniPath(Norm);
	GConfig->UnloadFile(Norm);
	IFileManager::Get().Delete(*Ini);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactKeybindTest, "Contact.Settings.KeyBindingsRebindSwapResetAndSurviveASaveAndLoad", ContactDCVFlags)
bool FContactKeybindTest::RunTest(const FString& Parameters)
{
	UContactUserSettings* S = NewObject<UContactUserSettings>(GetTransientPackage());
	S->SetToDefaults();
	TestEqual(TEXT("default fire key"), S->GetKey(TEXT("Fire")), EKeys::LeftMouseButton);
	TestEqual(TEXT("default reload key"), S->GetKey(TEXT("Reload")), EKeys::R);
	TestEqual(TEXT("default brake key"), S->GetKey(TEXT("VehicleBrake")), EKeys::SpaceBar);
	TestEqual(TEXT("no overrides by default"), S->KeyBindings.Num(), 0);

	const uint32 Rev0 = S->KeyRevision;
	TestTrue(TEXT("rebinding reload to G is accepted"), S->SetKey(TEXT("Reload"), EKeys::G));
	TestEqual(TEXT("reload is now G"), S->GetKey(TEXT("Reload")), EKeys::G);
	TestTrue(TEXT("a rebind bumps the revision so live controllers rebuild"), S->KeyRevision != Rev0);

	TestTrue(TEXT("binding crouch to the key reload now has is accepted"), S->SetKey(TEXT("Crouch"), EKeys::G));
	TestEqual(TEXT("crouch took G"), S->GetKey(TEXT("Crouch")), EKeys::G);
	TestEqual(TEXT("reload was given crouch's old key (swap, never two actions on one key)"), S->GetKey(TEXT("Reload")), EKeys::C);

	TestFalse(TEXT("Escape is reserved for the pause menu"), S->SetKey(TEXT("Fire"), EKeys::Escape));
	TestFalse(TEXT("the mouse axes cannot be bound to a button action"), S->SetKey(TEXT("Fire"), EKeys::MouseX));
	TestFalse(TEXT("an unknown action is rejected"), S->SetKey(TEXT("NoSuchAction"), EKeys::H));
	TestEqual(TEXT("a rejected rebind changes nothing"), S->GetKey(TEXT("Fire")), EKeys::LeftMouseButton);

	// No two actions may ever share a key, whatever sequence of rebinds happened.
	TestTrue(TEXT("mouse button 4"), S->SetKey(TEXT("Aim"), EKeys::ThumbMouseButton));
	TSet<FKey> Used;
	for (const ContactKeybinds::FAction& A : ContactKeybinds::Actions())
	{
		bool bDuplicate = false; Used.Add(S->GetKey(FName(A.Id)), &bDuplicate);
		TestFalse(*FString::Printf(TEXT("%s has a unique key"), A.Id), bDuplicate);
	}

	// Save, then load into a fresh object.
	const FString Ini = FPaths::ProjectSavedDir() / TEXT("Config/ContactKeybindTest.ini");
	IFileManager::Get().Delete(*Ini);
	S->SaveConfig(CPF_Config, *Ini);
	UContactUserSettings* L = NewObject<UContactUserSettings>(GetTransientPackage());
	L->SetToDefaults();
	L->LoadConfig(UContactUserSettings::StaticClass(), *Ini);
	TestEqual(TEXT("crouch survives a save/load"), L->GetKey(TEXT("Crouch")), EKeys::G);
	TestEqual(TEXT("reload survives a save/load"), L->GetKey(TEXT("Reload")), EKeys::C);
	TestEqual(TEXT("aim survives a save/load"), L->GetKey(TEXT("Aim")), EKeys::ThumbMouseButton);
	TestEqual(TEXT("untouched bindings keep their defaults"), L->GetKey(TEXT("Prone")), EKeys::Z);
	FString Norm = Ini; FConfigCacheIni::NormalizeConfigIniPath(Norm);
	GConfig->UnloadFile(Norm);
	IFileManager::Get().Delete(*Ini);

	// A corrupt saved entry falls back to the default instead of leaving the action unbound.
	TArray<FString> Bad = { TEXT("Fire=NotARealKey"), TEXT("Reload=Escape"), TEXT("garbage") };
	TestEqual(TEXT("an unknown key name falls back to the default"), ContactKeybinds::Resolve(Bad, TEXT("Fire")), EKeys::LeftMouseButton);
	TestEqual(TEXT("a reserved key in the file falls back to the default"), ContactKeybinds::Resolve(Bad, TEXT("Reload")), EKeys::R);

	S->ResetKeys();
	TestEqual(TEXT("reset restores crouch"), S->GetKey(TEXT("Crouch")), EKeys::C);
	TestEqual(TEXT("reset restores reload"), S->GetKey(TEXT("Reload")), EKeys::R);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
