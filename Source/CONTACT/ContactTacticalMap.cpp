// CONTACT - CoreGame: in-match tactical map (M).

#include "ContactMenu.h"
#include "ContactUIKit.h"
#include "ContactGameState.h"
#include "ContactPlayerController.h"
#include "ContactMapScenery.h"
#include "ContactSoldier.h"
#include "ContactFactions.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Brushes/SlateColorBrush.h"

namespace
{
	TSharedPtr<SWidget> GMapWidget;
	TWeakObjectPtr<APlayerController> GMapPC;

	FName ActiveLayout(UWorld* World)
	{
		if (const AContactMapScenery* Scenery = AContactMapScenery::Find(World)) { return Scenery->Layout; }
		return NAME_None;
	}

	TArray<FVector2D> MarksFor(APlayerController* PC)
	{
		TArray<FVector2D> Out;
		if (!PC) { return Out; }
		const AContactPlayerController* CPC = Cast<AContactPlayerController>(PC);
		const uint8 Faction = static_cast<uint8>(CPC ? ContactFactions::Sanitise(CPC->FactionIndex) : 0);
		if (const AContactGameState* GS = PC->GetWorld() ? PC->GetWorld()->GetGameState<AContactGameState>() : nullptr)
		{
			TArray<FContactMapMark> Marks;
			GS->GetMapMarksForFaction(Faction, Marks);
			for (const FContactMapMark& M : Marks) { Out.Add(FVector2D(M.Location.X, M.Location.Y)); }
		}
		return Out;
	}

	void TeammatesAndSelf(APlayerController* PC, TArray<FVector2D>& OutTeam, FVector2D& OutSelf)
	{
		OutTeam.Reset();
		OutSelf = FVector2D::ZeroVector;
		if (!PC || !PC->GetWorld()) { return; }
		const AContactPlayerController* CPC = Cast<AContactPlayerController>(PC);
		const int32 Faction = CPC ? ContactFactions::Sanitise(CPC->FactionIndex) : 0;
		if (APawn* Self = PC->GetPawn()) { OutSelf = FVector2D(Self->GetActorLocation().X, Self->GetActorLocation().Y); }
		for (TActorIterator<AContactSoldier> It(PC->GetWorld()); It; ++It)
		{
			if (It->GetFactionIndex() != Faction) { continue; }
			const FVector2D At(It->GetActorLocation().X, It->GetActorLocation().Y);
			if (FVector2D::DistSquared(At, OutSelf) < 250.0 * 250.0) { continue; }   // your own body (on foot or in a seat)
			OutTeam.Add(At);
		}
	}
}

namespace ContactUI
{
	bool IsMapOpen() { return GMapWidget.IsValid(); }

	void CloseMap(APlayerController* PC)
	{
		if (GMapWidget.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GMapWidget.ToSharedRef()); }
		GMapWidget.Reset();
		if (!PC) { PC = GMapPC.Get(); }
		GMapPC.Reset();
		if (PC)
		{
			PC->SetIgnoreLookInput(false);
			PC->bShowMouseCursor = false;
			FInputModeGameOnly Mode; PC->SetInputMode(Mode);
		}
	}

	void ToggleMap(APlayerController* PC)
	{
		if (!PC || !PC->IsLocalController() || !GEngine || !GEngine->GameViewport) { return; }
		if (IsMapOpen()) { CloseMap(PC); return; }
		if (IsPauseOpen()) { ClosePause(PC); }
		if (IsDeployOpen()) { CloseDeploy(PC); }

		TWeakObjectPtr<APlayerController> W(PC);
		GMapPC = PC;

		const FName CurId = ActiveLayout(PC->GetWorld());
		const ContactMaps::FMapInfo* CurInfo = ContactMaps::FindMap(CurId);
		const FString MapTitle = CurInfo ? FString(CurInfo->Title).ToUpper() : TEXT("OPERATIONS AREA");
		const FString MapBlurb = CurInfo ? FString(CurInfo->Blurb) : FString();

		auto LegendPip = [](const FLinearColor& Col, const FString& Name) -> TSharedRef<SWidget>
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 5, 0)
				[ SNew(SBox).WidthOverride(9.f).HeightOverride(9.f)[ SNew(SBorder).BorderImage(ContactUIKit::White()).BorderBackgroundColor(Col) ] ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)
				[ ContactUIKit::Label(Name, 11, ContactUIKit::Dim, true) ];
		};

		GMapWidget = SNew(SBorder)
			.BorderImage(ContactUIKit::White())
			.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.68f))
			.Padding(FMargin(44.f, 34.f))
			[
				ContactUIKit::FramePlate(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Bottom)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ ContactUIKit::Label(TEXT("TACTICAL MAP  //  "), 13, ContactUIKit::Amber, true) ]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ ContactUIKit::Label(MapTitle, 22, ContactUIKit::Ink, true) ]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
							[ ContactUIKit::Label(MapBlurb, 11, ContactUIKit::Dim) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()[ LegendPip(ContactUIKit::Green, TEXT("YOU")) ]
							+ SHorizontalBox::Slot().AutoWidth()[ LegendPip(ContactUIKit::Blue, TEXT("ALLY / WEST")) ]
							+ SHorizontalBox::Slot().AutoWidth()[ LegendPip(ContactUIKit::Red, TEXT("EAST")) ]
							+ SHorizontalBox::Slot().AutoWidth()[ LegendPip(ContactUIKit::Amber, TEXT("OBJ / MARK")) ]
						]
					]
					+ SVerticalBox::Slot().FillHeight(1.f)
					[
						SNew(STacticalMap)
						.MapId_Lambda([W]() { return ActiveLayout(W.IsValid() ? W->GetWorld() : nullptr); })
						.Marks_Lambda([W]() { return MarksFor(W.Get()); })
						.Teammates_Lambda([W]()
						{
							TArray<FVector2D> Team; FVector2D Self;
							TeammatesAndSelf(W.Get(), Team, Self);
							return Team;
						})
						.SelfAt_Lambda([W]()
						{
							TArray<FVector2D> Team; FVector2D Self;
							TeammatesAndSelf(W.Get(), Team, Self);
							return Self;
						})
						.OnMark([W](FVector2D WorldXY)
						{
							if (AContactPlayerController* CPC = Cast<AContactPlayerController>(W.Get()))
							{
								CPC->ServerAddMapMark(FVector(WorldXY.X, WorldXY.Y, 0.f));
							}
						})
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)
						[ ContactUIKit::Label(TEXT("LEFT-CLICK to place team mark  ·  1 km grid  ·  10 m / 50 m contours"), 11, ContactUIKit::Dim) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ ContactUIKit::Label(TEXT("M / ESC TO CLOSE"), 11, ContactUIKit::Amber, true) ]
					],
					FMargin(18.f, 14.f))
			];

		GEngine->GameViewport->AddViewportWidgetContent(GMapWidget.ToSharedRef(), 95);
		PC->SetIgnoreLookInput(true);
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
}
