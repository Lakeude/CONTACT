// CONTACT - tests: logistics supplies move from a main base into a supply vehicle and on to a forward base, and field works
// are paid for with those supplies.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactSoldier.h"
#include "ContactBuild.h"
#include "ContactVehicle.h"
#include "ContactLogistics.h"
#include "ContactMapScenery.h"
#include "ContactAudio.h"
#include "ContactProcBuilding.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "CollisionQueryParams.h"

#define ContactLogisticsFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLogisticsLoopTest, "Contact.Logistics.SuppliesTravelFromMainBaseToForwardBaseAndPayForFieldWorks", ContactLogisticsFlags)
bool FContactLogisticsLoopTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	AContactSoldier* S = T.SpawnAs<AContactSoldier>(FVector(0, 300, 0));
	APlayerController* PC = T.World->SpawnActor<APlayerController>();
	PC->Possess(S);
	const int32 Side = S->GetFaction().Side;

	AContactSupplyDepot* Base = AContactSupplyDepot::Spawn(T.World, FVector(0, -1500, 0), Side, true);
	Base->Stock[0] = 5000; Base->Stock[1] = 2000; Base->Stock[2] = 200; Base->Stock[3] = 1000;
	AContactVehicle* V = AContactVehicle::SpawnVehicle(T.World, TEXT("offroad-4x4"), FVector(0, 0, 0), FRotator::ZeroRotator);
	T.Tick(30);
	if (!TestNotNull(TEXT("vehicle"), V) || !TestNotNull(TEXT("base"), Base)) { return false; }
	V->BuildCargo = 0;
	V->AmmoCargo = 0;

	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::LoadAmmo);
	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::LoadFuel);
	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::LoadMedical);
	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::LoadParts);
	TestTrue(TEXT("ammo loaded from the main base"), V->AmmoCargo > 0 && Base->Get(EContactSupply::Ammo) < 5000);
	TestTrue(TEXT("fuel loaded from the main base"), V->FuelCargo > 0 && Base->Get(EContactSupply::Fuel) < 2000);
	TestTrue(TEXT("medical supplies loaded"), V->MedicalCargo > 0);
	TestTrue(TEXT("repair parts loaded"), V->BuildCargo > 0);

	// Away from any forward base there is nowhere to unload.
	const int32 AmmoAboard = V->AmmoCargo;
	V->SetActorLocation(FVector(200000, 0, 50));
	S->SetActorLocation(FVector(200000, 300, 100));
	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::UnloadToForward);
	TestEqual(TEXT("nothing unloaded without a forward base"), V->AmmoCargo, AmmoAboard);

	// Build a forward operating base there, paid from the vehicle's repair parts.
	const int32 PartsBefore = V->BuildCargo;
	S->Build->bBuilding = true;
	int32 FobIndex = INDEX_NONE;
	for (int32 i = 0; i < ContactBuild::CatalogCount(); ++i) { if (FName(ContactBuild::At(i)->Id) == FName(TEXT("fob"))) { FobIndex = i; } }
	S->Build->SelectedIndex = FobIndex;
	S->Build->ServerPlace_Implementation(S->GetActorLocation() + FVector(250, 0, -100), 0.f);
	AContactBuiltPiece* Fob = nullptr;
	for (TActorIterator<AContactBuiltPiece> It(T.World); It; ++It) { if (It->PieceId == FName(TEXT("fob"))) { Fob = *It; } }
	TestNotNull(TEXT("forward operating base built"), Fob);
	TestTrue(TEXT("building the forward base used repair parts from the vehicle"), V->BuildCargo < PartsBefore);
	T.Tick(5);

	AContactSupplyDepot* Forward = ContactLogistics::FindDepot(T.World, V->GetActorLocation(), Side, ContactLogistics::DepotReachCm, true);
	TestNotNull(TEXT("the forward base has a supply store"), Forward);
	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::UnloadToForward);
	if (Forward)
	{
		TestTrue(TEXT("ammunition delivered to the forward base"), Forward->Get(EContactSupply::Ammo) > 0);
		TestTrue(TEXT("fuel delivered to the forward base"), Forward->Get(EContactSupply::Fuel) > 0);
		TestTrue(TEXT("medical supplies delivered"), Forward->Get(EContactSupply::Medical) > 0);
		TestEqual(TEXT("vehicle unloaded"), V->AmmoCargo, 0);

		// Sandbags and razor wire beside the forward base draw on its delivered parts.
		const int32 ForwardParts = Forward->Get(EContactSupply::Parts);
		for (int32 i = 0; i < ContactBuild::CatalogCount(); ++i) { if (FName(ContactBuild::At(i)->Id) == FName(TEXT("razor-wire"))) { S->Build->SelectedIndex = i; } }
		S->Build->BuildPoints = 0;
		S->Build->ServerPlace_Implementation(S->GetActorLocation() + FVector(200, 150, -100), 0.f);
		int32 Wire = 0;
		for (TActorIterator<AContactBuiltPiece> It(T.World); It; ++It) { if (It->PieceId == FName(TEXT("razor-wire"))) { ++Wire; } }
		TestEqual(TEXT("razor wire built from delivered supplies"), Wire, 1);
		TestTrue(TEXT("forward store paid for the razor wire"), Forward->Get(EContactSupply::Parts) < ForwardParts);
	}

	FVector Where; FString Why;
	TestTrue(TEXT("the forward base is a spawn point for its side"), ContactLogistics::FindBuiltSpawn(T.World, PC, Side, Where, &Why));
	TestFalse(TEXT("the other side cannot spawn there"), ContactLogistics::FindBuiltSpawn(T.World, PC, 1 - Side, Where, &Why));

	// Refuelling uses delivered fuel.
	V->Fuel = 20.f;
	S->Build->ServerSupplyAction_Implementation(V, EContactSupplyAction::Refuel);
	TestTrue(TEXT("vehicle refuelled from supplies"), V->Fuel > 20.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactLogisticsCatalogTest, "Contact.Logistics.FieldWorksAreInTheBuildCatalog", ContactLogisticsFlags)
bool FContactLogisticsCatalogTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Id : { TEXT("sandbag-straight"), TEXT("razor-wire"), TEXT("ammo-station"), TEXT("mortar-pit"), TEXT("fob"), TEXT("rally") })
	{
		const FContactBuildPiece* P = ContactBuild::Find(Id);
		TestNotNull(*FString::Printf(TEXT("%s is buildable"), Id), P);
		if (P) { TestTrue(*FString::Printf(TEXT("%s costs logistics supplies"), Id), P->bLogistics && P->CostParts > 0); }
	}
	for (const FName Map : { FName(TEXT("village")), FName(TEXT("industrial")), FName(TEXT("town")) })
	{
		const ContactMaps::FLayout& L = ContactMaps::GetLayout(Map);
		AddInfo(FString::Printf(TEXT("%s: bases %.1f km from the centre"), *Map.ToString(), L.StartX * 0.00001));
		TestTrue(*FString::Printf(TEXT("%s is ten times its original size"), *Map.ToString()), L.StartX > 3000000.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAudioOcclusionTest, "Contact.Audio.WallsOccludeSoundAndRoofsMakeRooms", ContactLogisticsFlags)
bool FContactAudioOcclusionTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("audio"), Audio)) { return false; }
	const FVector Listener(0, 0, 160), Source(2000, 0, 160);
	TestEqual(TEXT("open ground does not occlude"), Audio->OcclusionBetween(Listener, Source), 0.f);
	TestFalse(TEXT("open ground is outdoors"), Audio->IsIndoors(Listener));
	T.AddBox(FVector(1000, 0, 200), FVector(40, 2000, 600));
	TestTrue(TEXT("a wall between listener and source occludes"), Audio->OcclusionBetween(Listener, Source) > 0.f);
	T.AddBox(FVector(0, 0, 400), FVector(1200, 1200, 30));
	TestTrue(TEXT("a roof overhead is indoors"), Audio->IsIndoors(Listener));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactHouseReverbTest, "Contact.Audio.HouseInteriorCountsAsIndoors", ContactLogisticsFlags)
bool FContactHouseReverbTest::RunTest(const FString& Parameters)
{
	FContactTestWorld T;
	T.AddFloor();
	UContactAudioSubsystem* Audio = UContactAudioSubsystem::Get(T.World);
	if (!TestNotNull(TEXT("audio"), Audio)) { return false; }

	AContactProcBuilding* House = AContactProcBuilding::Spawn(T.World, FTransform(FVector::ZeroVector), 11, false);
	if (!TestNotNull(TEXT("house"), House)) { return false; }
	T.Tick(8);

	const FVector Inside(0.f, 0.f, 160.f);
	const FVector Outside(1800.f, 0.f, 160.f);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ContactHouseIndoorProbe), true);
	FHitResult UpHit, DownHit;
	const bool bUp = T.World->LineTraceSingleByChannel(UpHit, Inside, Inside + FVector(0, 0, 1200), ECC_Visibility, Q);
	const bool bDown = T.World->LineTraceSingleByChannel(DownHit, Inside + FVector(0, 0, 1200), Inside, ECC_Visibility, Q);
	AddInfo(FString::Printf(TEXT("inside up hit %d actor %s comp %s z %.1f n %s"), bUp ? 1 : 0,
		UpHit.GetActor() ? *UpHit.GetActor()->GetName() : TEXT("none"),
		UpHit.GetComponent() ? *UpHit.GetComponent()->GetName() : TEXT("none"),
		UpHit.ImpactPoint.Z, *UpHit.ImpactNormal.ToCompactString()));
	AddInfo(FString::Printf(TEXT("inside down hit %d actor %s comp %s z %.1f n %s"), bDown ? 1 : 0,
		DownHit.GetActor() ? *DownHit.GetActor()->GetName() : TEXT("none"),
		DownHit.GetComponent() ? *DownHit.GetComponent()->GetName() : TEXT("none"),
		DownHit.ImpactPoint.Z, *DownHit.ImpactNormal.ToCompactString()));
	AddInfo(FString::Printf(TEXT("IsIndoors inside %d outside %d"), Audio->IsIndoors(Inside) ? 1 : 0, Audio->IsIndoors(Outside) ? 1 : 0));

	TestTrue(TEXT("standing inside a house is indoors"), Audio->IsIndoors(Inside));
	TestFalse(TEXT("standing well outside a house is outdoors"), Audio->IsIndoors(Outside));
	int32 IndoorSamples = 0, OutdoorSamples = 0;
	for (int32 ix = -2; ix <= 2; ++ix)
	{
		for (int32 iy = -2; iy <= 2; ++iy)
		{
			const FVector Sample(ix * 70.f, iy * 70.f, 160.f);
			if (Audio->IsIndoors(Sample)) { ++IndoorSamples; }
		}
	}
	for (const FVector& Sample : { FVector(1800.f, 0.f, 160.f), FVector(-1800.f, 400.f, 160.f), FVector(0.f, 1800.f, 160.f) })
	{
		if (!Audio->IsIndoors(Sample)) { ++OutdoorSamples; }
	}
	AddInfo(FString::Printf(TEXT("house grid indoors %d/25, open samples outdoors %d/3"), IndoorSamples, OutdoorSamples));
	TestTrue(TEXT("most places inside the house count as indoors"), IndoorSamples >= 16);
	TestEqual(TEXT("open ground around the house stays outdoors"), OutdoorSamples, 3);

	ContactAudio::FPcm Shot = ContactAudio::Synthesize(ContactAudio::ESound::RifleShot);
	const float DrySeconds = Shot.Seconds();
	ContactAudio::ApplyHouseRoom(Shot, true);
	AddInfo(FString::Printf(TEXT("house rifle %.2f s -> %.2f s, peak %.1f dB"), DrySeconds, Shot.Seconds(), ContactAudio::PeakDb(Shot)));
	TestTrue(TEXT("a house adds a short room tail"), Shot.Seconds() > DrySeconds + 0.2f && Shot.Seconds() < DrySeconds + 0.7f);
	TestTrue(TEXT("the house room does not clip"), ContactAudio::PeakDb(Shot) <= -0.1f);
	return true;
}

#endif
