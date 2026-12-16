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

		GMapWidget = SNew(SBorder)
			.BorderImage(new FSlateColorBrush(FLinearColor(0.f, 0.f, 0.f, 0.55f)))
			.Padding(FMargin(40.f, 36.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("TACTICAL MAP")))
					.Font(ContactUIKit::Font(20, true))
					.ColorAndOpacity(FSlateColor(ContactUIKit::Amber))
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
			];

		GEngine->GameViewport->AddViewportWidgetContent(GMapWidget.ToSharedRef(), 95);
		PC->SetIgnoreLookInput(true);
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
}
