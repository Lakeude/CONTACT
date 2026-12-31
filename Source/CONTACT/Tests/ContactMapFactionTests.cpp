// CONTACT - tests: the playable maps, factions, the magazine inspection and the unarmed non-combatant dummies of the TEST map.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactMapScenery.h"
#include "ContactTestDummy.h"
#include "ContactFactions.h"
#include "ContactSoldier.h"
#include "ContactBallistics.h"
#include "ContactParticipation.h"
#include "ContactRecordingComponent.h"
#include "ContactVehicleSpec.h"
#include "ContactModels.h"
#include "ContactModelProp.h"
#include "ContactVehicle.h"
#include "ContactUserSettings.h"
#include "AIController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

#define ContactMapFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	struct FObb
	{
		FVector2D C; FVector2D Ax[2]; double H[2];
		static FObb Make(const FString& Slug, const FVector2D& At, double YawDeg, double Margin)
		{
			FVector2D Half, Centre; ContactMaps::Footprint(Slug, Half, Centre);
			const double R = FMath::DegreesToRadians(YawDeg), Cs = FMath::Cos(R), Sn = FMath::Sin(R);
			FObb B;
			B.C = At + FVector2D(Centre.X * Cs - Centre.Y * Sn, Centre.X * Sn + Centre.Y * Cs);
			B.Ax[0] = FVector2D(Cs, Sn); B.Ax[1] = FVector2D(-Sn, Cs);
			B.H[0] = Half.X + Margin; B.H[1] = Half.Y + Margin;
			return B;
		}
		bool Overlaps(const FObb& O) const
		{
			const FVector2D D = O.C - C;
			const FVector2D Axes[4] = { Ax[0], Ax[1], O.Ax[0], O.Ax[1] };
			for (const FVector2D& A : Axes)
			{
				const double Ra = H[0] * FMath::Abs(FVector2D::DotProduct(A, Ax[0])) + H[1] * FMath::Abs(FVector2D::DotProduct(A, Ax[1]));
				const double Rb = O.H[0] * FMath::Abs(FVector2D::DotProduct(A, O.Ax[0])) + O.H[1] * FMath::Abs(FVector2D::DotProduct(A, O.Ax[1]));
				if (FMath::Abs(FVector2D::DotProduct(A, D)) > Ra + Rb) { return false; }
			}
			return true;
		}
		bool Contains(const FVector2D& P) const
		{
			const FVector2D D = P - C;
			return FMath::Abs(FVector2D::DotProduct(D, Ax[0])) <= H[0] && FMath::Abs(FVector2D::DotProduct(D, Ax[1])) <= H[1];
		}
	};

	AContactMapScenery* SpawnScenery(FContactTestWorld& T, FName Layout)
	{
		AContactMapScenery* S = T.World->SpawnActorDeferred<AContactMapScenery>(AContactMapScenery::StaticClass(), FTransform::Identity);
		S->Layout = Layout;
		S->FinishSpawning(FTransform::Identity);   // BeginPlay builds the layout it was given
		return S;
	}

	const TArray<FName>& SceneryLayouts() { static const TArray<FName> L = { TEXT("village"), TEXT("industrial"), TEXT("town"), TEXT("test"), TEXT("training") }; return L; }
}

// -------------------------------------------------------------------------------------------------------------------- the maps
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMapLayoutsTest, "Contact.Maps.LayoutsUseRealModelsDoNotOverlapAndLeaveTheStartsClear", ContactMapFlags)
bool FContactMapLayoutsTest::RunTest(const FString& Parameters)
{
	for (const FName Id : SceneryLayouts())
	{
		const ContactMaps::FLayout& L = ContactMaps::GetLayout(Id);
		const FString N = Id.ToString();
		TestTrue(*FString::Printf(TEXT("%s has buildings or cover"), *N), L.Pieces.Num() >= 6);
		TestNotNull(*FString::Printf(TEXT("%s is in the menu's map list"), *N), ContactMaps::FindMap(Id));

		TArray<FObb> Boxes;
		int32 Missing = 0, Overlaps = 0, OutOfBounds = 0;
		FString FirstOverlap;
		for (const ContactMaps::FPiece& P : L.Pieces)
		{
			if (!ContactAssets::GetDef(P.Slug).IsValid()) { ++Missing; AddError(FString::Printf(TEXT("%s: model '%s' does not exist"), *N, *P.Slug)); continue; }
			const FObb B = FObb::Make(P.Slug, P.At, P.YawDeg, 30.0);   // 30 cm of air between neighbours at least
			for (int32 i = 0; i < Boxes.Num(); ++i)
			{
				if (Boxes[i].Overlaps(B)) { ++Overlaps; if (FirstOverlap.IsEmpty()) { FirstOverlap = FString::Printf(TEXT("%s overlaps piece #%d (%s) at %.0f,%.0f"), *P.Slug, i, *L.Pieces[i].Slug, B.C.X, B.C.Y); } }
			}
			Boxes.Add(B);
			if (FMath::Abs(B.C.X) > FMath::Abs(static_cast<double>(L.StartX)) + 3500.0 && !L.bSharedStart) { ++OutOfBounds; }   // beyond the starts' cover line
		}
		TestEqual(*FString::Printf(TEXT("%s: every model exists"), *N), Missing, 0);
		TestEqual(*FString::Printf(TEXT("%s: no two footprints overlap (%s)"), *N, *FirstOverlap), Overlaps, 0);

		// Both start areas are clear of buildings by at least 3 m, and every ride is clear of every building.
		int32 StartsBlocked = 0;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const TArray<FTransform> Starts = ContactMaps::StartsFor(Id, Side);
			TestEqual(*FString::Printf(TEXT("%s side %d has %d starts"), *N, Side, L.StartsPerSide), Starts.Num(), L.StartsPerSide);
			for (const FTransform& S : Starts)
			{
				for (const ContactMaps::FPiece& P : L.Pieces)
				{
					if (!ContactAssets::GetDef(P.Slug).IsValid()) { continue; }
					const FVector2D Pt(S.GetLocation().X, S.GetLocation().Y);
					if (FObb::Make(P.Slug, P.At, P.YawDeg, 300.0).Contains(Pt)) { ++StartsBlocked; }
				}
			}
		}
		TestEqual(*FString::Printf(TEXT("%s: nothing stands on or within 3 m of a start"), *N), StartsBlocked, 0);

		int32 RidesBlocked = 0, RidesUnknown = 0;
		for (const ContactMaps::FRide& R : L.Rides)
		{
			if (!ContactVehicles::Find(R.Slug)) { ++RidesUnknown; AddError(FString::Printf(TEXT("%s: vehicle '%s' is not in the vehicle table"), *N, *R.Slug)); continue; }
			for (const ContactMaps::FPiece& P : L.Pieces)
			{
				if (ContactAssets::GetDef(P.Slug).IsValid() && FObb::Make(P.Slug, P.At, P.YawDeg, 300.0).Contains(R.At)) { ++RidesBlocked; AddError(FString::Printf(TEXT("%s: %s parked inside %s"), *N, *R.Slug, *P.Slug)); }
			}
		}
		TestEqual(*FString::Printf(TEXT("%s: every ride is a real vehicle"), *N), RidesUnknown, 0);
		TestEqual(*FString::Printf(TEXT("%s: no ride is inside a building"), *N), RidesBlocked, 0);
		TestEqual(*FString::Printf(TEXT("%s: scenery stays within the start camps"), *N), OutOfBounds, 0);
		AddInfo(FString::Printf(TEXT("%s: %d models, %d rides, %d dummy spots"), *N, L.Pieces.Num(), L.Rides.Num(), L.Dummies.Num()));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMapStartsTest, "Contact.Maps.EachFactionBlocStartsAtItsOwnEnd", ContactMapFlags)
bool FContactMapStartsTest::RunTest(const FString& Parameters)
{
	for (const FName Id : { FName(TEXT("village")), FName(TEXT("industrial")), FName(TEXT("town")) })
	{
		for (const FTransform& T : ContactMaps::StartsFor(Id, 0)) { TestTrue(TEXT("side 0 starts west facing east"), T.GetLocation().X < -5000.0 && FMath::Abs(FRotator::NormalizeAxis(T.Rotator().Yaw)) < 1.0); }
		for (const FTransform& T : ContactMaps::StartsFor(Id, 1)) { TestTrue(TEXT("side 1 starts east facing west"), T.GetLocation().X > 5000.0 && FMath::Abs(FRotator::NormalizeAxis(T.Rotator().Yaw)) > 179.0); }
	}
	// Two players with different blocs never share an end; the same bloc does.
	const FContactFaction& A = ContactFactions::Get(ContactFactions::Find(TEXT("usa")));
	const FContactFaction& B = ContactFactions::Get(ContactFactions::Find(TEXT("rus")));
	TestNotEqual(TEXT("USA and Russia are opposite blocs"), A.Side, B.Side);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMapVegetationTest, "Contact.Maps.VegetationStaysOutOfBuildingsAndStarts", ContactMapFlags)
bool FContactMapVegetationTest::RunTest(const FString& Parameters)
{
	for (const FName Id : SceneryLayouts())
	{
		const ContactMaps::FLayout& L = ContactMaps::GetLayout(Id);
		int32 Wrong = 0;
		for (const ContactMaps::FPiece& P : L.Pieces)
		{
			FVector2D Half, Centre; ContactMaps::Footprint(P.Slug, Half, Centre);
			const FObb B = FObb::Make(P.Slug, P.At, P.YawDeg, 0.0);
			if (!ContactMaps::IsReserved(Id, B.C.X, B.C.Y)) { ++Wrong; }
		}
		TestEqual(*FString::Printf(TEXT("%s: no tree may grow in the middle of a building"), *Id.ToString()), Wrong, 0);
		TestTrue(*FString::Printf(TEXT("%s: the start area is kept clear"), *Id.ToString()), ContactMaps::IsReserved(Id, ContactMaps::StartsFor(Id, 0)[0].GetLocation().X, 0.0));
		TestFalse(*FString::Printf(TEXT("%s: far from everything trees still grow"), *Id.ToString()), ContactMaps::IsReserved(Id, 0.0, 60000.0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactMapPopulateTest, "Contact.Maps.SceneryPlacesEveryModelAndVehicle", ContactMapFlags)
bool FContactMapPopulateTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactMapScenery* Scenery = SpawnScenery(T, TEXT("village"));
	const ContactMaps::FLayout& L = ContactMaps::GetLayout(TEXT("village"));
	TestEqual(TEXT("all models placed"), Scenery->GetPlacedPieceCount(), L.Pieces.Num());
	TestEqual(TEXT("all vehicles placed"), Scenery->GetPlacedRideCount(), L.Rides.Num());
	TestEqual(TEXT("an ordinary map has no dummies"), Scenery->GetPlacedDummyCount(), 0);
	int32 Props = 0, Vehicles = 0;
	for (TActorIterator<AContactModelProp> It(T.World); It; ++It) { ++Props; }
	for (TActorIterator<AContactVehicle> It(T.World); It; ++It) { ++Vehicles; }
	TestEqual(TEXT("one prop actor per model"), Props, L.Pieces.Num());
	TestEqual(TEXT("one vehicle actor per ride"), Vehicles, L.Rides.Num());
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- the TEST map's dummies
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDummyTest, "Contact.Maps.TestMapDummiesAreUnarmedNonCombatantsAndDoNotTouchThePopulationReport", ContactMapFlags)
bool FContactDummyTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactMapScenery* Scenery = SpawnScenery(T, TEXT("test"));
	const ContactMaps::FLayout& L = ContactMaps::GetLayout(TEXT("test"));
	TestEqual(TEXT("every dummy spot got a dummy"), Scenery->GetPlacedDummyCount(), L.Dummies.Num());
	TestTrue(TEXT("a dozen of them"), L.Dummies.Num() >= 12);

	// A real human soldier alongside, to see the report keep them apart.
	AContactSoldier* Human = T.SpawnAs<AContactSoldier>(FVector(-300, 0, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->Possess(Human);
	T.Tick(240);

	int32 Dummies = 0, WithAi = 0, Combatant = 0, Tagged = 0, WithMarker = 0, WithStencil = 0, Walkers = 0, Moved = 0;
	for (TActorIterator<AContactTestDummy> It(T.World); It; ++It)
	{
		AContactTestDummy* D = *It;
		++Dummies;
		if (Cast<AAIController>(D->GetController())) { ++WithAi; }
		if (ContactParticipation::IsCombatant(D)) { ++Combatant; }
		if (D->ActorHasTag(ContactParticipation::NoncombatTag)) { ++Tagged; }
		if (D->FaceMarker) { ++WithMarker; if (D->FaceMarker->bRenderCustomDepth && D->FaceMarker->CustomDepthStencilValue == 1) { ++WithStencil; } }
		TestNull(TEXT("a dummy holds no weapon"), D->FindComponentByClass<UContactWeaponComponent>());
		if (D->Behaviour == EContactDummyBehaviour::Walk || D->Behaviour == EContactDummyBehaviour::Jog)
		{
			++Walkers;
			if (FVector::Dist2D(D->GetActorLocation(), FVector(D->GetActorLocation().X, 700.0, 0.0)) > 150.0) { ++Moved; }
		}
	}
	TestEqual(TEXT("dummy count"), Dummies, L.Dummies.Num());
	TestEqual(TEXT("each one is driven by an AI controller"), WithAi, Dummies);
	TestEqual(TEXT("none is a combatant"), Combatant, 0);
	TestEqual(TEXT("all carry the non-combatant tag"), Tagged, Dummies);
	TestEqual(TEXT("all carry the face marker the blur pass reads"), WithMarker, Dummies);
	TestEqual(TEXT("every face marker draws into stencil 1"), WithStencil, Dummies);
	TestTrue(TEXT("the walkers and joggers have left their spots (they pace across the view)"), Walkers > 0 && Moved > 0);

	UContactParticipationSubsystem* Audit = UContactParticipationSubsystem::Get(T.World);
	if (TestNotNull(TEXT("participation subsystem"), Audit))
	{
		const FContactPopulationReport R = Audit->Audit(false);
		TestTrue(*FString::Printf(TEXT("the audit stays clean with dummies present: %s"), *R.ToString()), R.IsClean());
		TestEqual(TEXT("the only combatant is the human"), R.CombatantPawns, 1);
		TestEqual(TEXT("no AI controller on a combatant"), R.AIControlledCombatants, 0);
		TestEqual(TEXT("no AI controller on anything that is not tagged"), R.AIControllersOnNonNoncombatPawns, 0);
		AddInfo(R.ToString());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactDummyRefusalTest, "Contact.Maps.DummiesRefuseToExistOutsideTheTestMap", ContactMapFlags)
bool FContactDummyRefusalTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("dummies only exist on the TEST map"), EAutomationExpectedErrorFlags::Contains, 1);   // the refusal is logged at Error level, once
	{
		FContactTestWorld T;   // no scenery at all
		T.AddFloor();
		TestNull(TEXT("the spawn helper refuses"), AContactTestDummy::Spawn(T.World, FVector(500, 0, 0), 0.f, EContactDummyBehaviour::Stand, 0));
		AContactTestDummy* D = T.World->SpawnActor<AContactTestDummy>(FVector(500, 0, 100), FRotator::ZeroRotator);
		T.Tick(10);
		TestTrue(TEXT("one forced into an ordinary world destroys itself"), !IsValid(D) || D->IsActorBeingDestroyed());
	}
	{
		FContactTestWorld T;   // a real map that is not the TEST map
		T.AddFloor();
		SpawnScenery(T, TEXT("town"));
		TestNull(TEXT("a combat map refuses too"), AContactTestDummy::Spawn(T.World, FVector(500, 0, 0), 0.f, EContactDummyBehaviour::Walk, 0));
	}
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- factions
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFactionTableTest, "Contact.Factions.TableIsValidAndClampsAnythingUntrusted", ContactMapFlags)
bool FContactFactionTableTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("at least six countries"), ContactFactions::Count() >= 6);
	TSet<FName> Ids; int32 Sides[2] = { 0, 0 };
	for (const FContactFaction& F : ContactFactions::All())
	{
		TestFalse(TEXT("ids are unique"), Ids.Contains(F.Id)); Ids.Add(F.Id);
		TestTrue(TEXT("side is 0 or 1"), F.Side == 0 || F.Side == 1);
		if (F.Side == 0 || F.Side == 1) { ++Sides[F.Side]; }
		TestEqual(*FString::Printf(TEXT("Find(%s) round-trips"), *F.Id.ToString()), ContactFactions::Get(ContactFactions::Find(F.Id.ToString())).Id, F.Id);
		TestEqual(TEXT("Find by short name"), ContactFactions::Find(F.Short) , ContactFactions::Find(F.Id.ToString()));
	}
	TestTrue(TEXT("both blocs have countries"), Sides[0] >= 2 && Sides[1] >= 2);
	TestEqual(TEXT("negative index clamps to the first"), ContactFactions::Sanitise(-5), 0);
	TestEqual(TEXT("huge index clamps to the first"), ContactFactions::Sanitise(100000), 0);
	TestEqual(TEXT("unknown name is not found"), ContactFactions::Find(TEXT("atlantis")), static_cast<int32>(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFactionUniformTest, "Contact.Factions.ASoldierWearsItsCountrysColours", ContactMapFlags)
bool FContactFactionUniformTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(5);
	auto Tint = [S](int32 Slot)
	{
		FLinearColor C(-1, -1, -1, -1);
		if (UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(S->GetMesh()->GetMaterial(Slot))) { D->GetVectorParameterValue(TEXT("Tint"), C); }
		return C;
	};
	for (const FName Id : { FName(TEXT("usa")), FName(TEXT("deu")), FName(TEXT("chn")) })
	{
		const int32 Index = ContactFactions::Find(Id.ToString());
		S->SetFaction(Index);
		T.Tick(2);
		TestEqual(TEXT("the soldier remembers it"), S->GetFactionIndex(), Index);
		const FLinearColor Got = Tint(0), Want = ContactFactions::Get(Index).Uniform;
		TestTrue(*FString::Printf(TEXT("%s: body cloth tint %s matches %s"), *Id.ToString(), *Got.ToString(), *Want.ToString()), Got.Equals(Want, 0.01f));
	}
	S->SetFaction(9999);
	TestEqual(TEXT("an out-of-range country is clamped"), S->GetFactionIndex(), 0);
	TestNotEqual(TEXT("USA and Russia are drawn in different colours"), ContactFactions::Get(0).Uniform, ContactFactions::Get(ContactFactions::Find(TEXT("rus"))).Uniform);
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- inspecting the magazine (there is no ammo counter on screen)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactInspectTest, "Contact.Weapon.AmmoIsOnlyReadableByInspectingTheRifle", ContactMapFlags)
bool FContactInspectTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(10);
	TestTrue(TEXT("nothing to read before inspecting"), S->GetInspectReadout().IsEmpty());
	S->Weapon->SetAmmoCount(17, 60);
	T.Tick(30);
	TestTrue(TEXT("still nothing: the count is never drawn on the screen"), S->GetInspectReadout().IsEmpty());

	S->StartInspect();
	TestTrue(TEXT("inspecting"), S->IsInspecting());
	T.Tick(6);
	TestTrue(TEXT("the rifle has not reached the lens yet, so the numbers cannot be read"), S->GetInspectReadout().IsEmpty());
	T.Tick(60);
	const FString Readout = S->GetInspectReadout();
	TestFalse(TEXT("after the rifle is turned over the magazine can be read"), Readout.IsEmpty());
	TestTrue(*FString::Printf(TEXT("it names the rounds in the magazine (17): '%s'"), *Readout), Readout.Contains(TEXT("17")));
	FString Rounds, Spare;
	TestTrue(TEXT("the magazine labels are readable"), S->GetMagazineLabels(Rounds, Spare));
	TestEqual(TEXT("the magazine itself shows the round count"), Rounds, FString(TEXT("17")));
	TestEqual(TEXT("and the spare magazines (60 rounds = 2 of 30)"), Spare, FString(TEXT("2 MAGS")));
	T.Tick(150);
	TestFalse(TEXT("the labels go away with the inspection"), S->GetMagazineLabels(Rounds, Spare));
	TestFalse(TEXT("the inspection ends by itself"), S->IsInspecting());
	TestTrue(TEXT("and the readout goes with it"), S->GetInspectReadout().IsEmpty());

	// Raising the sights cancels it, and a started inspection cannot begin while aiming.
	S->StartInspect(); T.Tick(40);
	S->SetAiming(true); T.Tick(5);
	TestFalse(TEXT("aiming cancels an inspection"), S->IsInspecting());
	S->StartInspect();
	TestFalse(TEXT("no inspecting down the sights"), S->IsInspecting());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAimViewTest, "Contact.Camera.AimingNarrowsTheLens", ContactMapFlags)
bool FContactAimViewTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 0, 0));
	T.Tick(10);
	UContactRecordingComponent* Rec = S->FindComponentByClass<UContactRecordingComponent>();
	if (!TestNotNull(TEXT("recording component"), Rec)) { return false; }
	Rec->SetAimBlend(0.f);
	const float Hip = Rec->GetCurrentFovDeg();
	Rec->SetAimBlend(1.f);
	const float Aimed = Rec->GetCurrentFovDeg();
	TestTrue(*FString::Printf(TEXT("hip FOV %.0f is wide, aimed FOV %.0f is narrow"), Hip, Aimed), Hip > 90.f && FMath::IsNearlyEqual(Aimed, UContactRecordingComponent::AimFovDeg, 0.5f));
	Rec->SetAimBlend(0.5f);
	const float Mid = Rec->GetCurrentFovDeg();
	TestTrue(TEXT("the blend is smooth between the two"), Mid < Hip && Mid > Aimed);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
