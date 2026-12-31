// CONTACT - CoreGame: in-match deploy (role/loadout/squad) and the pre-match map vote screen.

#include "ContactMenu.h"
#include "ContactUIKit.h"
#include "ContactPlayerController.h"
#include "ContactGameState.h"
#include "ContactMapScenery.h"
#include "ContactRoles.h"
#include "ContactSquad.h"
#include "ContactUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace ContactUIKit;

namespace
{
	const TCHAR* SeatName(EContactSquadRole R)
	{
		switch (R)
		{
		case EContactSquadRole::Leader: return TEXT("Leader");
		case EContactSquadRole::AutoRifleman: return TEXT("Auto rifleman");
		case EContactSquadRole::Marksman: return TEXT("Marksman");
		case EContactSquadRole::Medic: return TEXT("Medic");
		default: return TEXT("Rifleman");
		}
	}

	TSharedPtr<SWidget> GDeployWidget;
	TWeakObjectPtr<APlayerController> GDeployPC;
	TSharedPtr<SWidget> GMapVoteWidget;
	TWeakObjectPtr<APlayerController> GMapVotePC;
}

namespace ContactUI
{
	TSharedRef<SWidget> MakeRoleList(TFunction<EContactRole()> Current, TFunction<bool(EContactRole, FString*)> Allowed, TFunction<void(EContactRole)> OnPick, TFunction<EContactRole()> Viewed)
	{
		TSharedRef<SVerticalBox> Col = SNew(SVerticalBox);
		for (int32 i = 0; i < static_cast<int32>(EContactRole::Count); ++i)
		{
			const EContactRole Role = static_cast<EContactRole>(i);
			const FContactRoleSpec& Spec = ContactRoles::Get(Role);
			TSharedRef<SClickable> Card = SNew(SClickable)
				// Highlight the previewed row only — "YOUR ROLE" already marks the active kit so both don't stick selected.
				.Selected_Lambda([Viewed, Role]() { return Viewed() == Role; })
				.OnClicked(FSimpleDelegate::CreateLambda([OnPick, Role]() { PlayClick(); OnPick(Role); }));
			Card->SetContent(SNew(SBox).Padding(FMargin(18, 9, 12, 9))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()
						[ SNew(STextBlock).Text(FText::FromString(Spec.Name.ToUpper())).Font(Font(16, true))
							.ColorAndOpacity_Lambda([Allowed, Current, Role]() { return FSlateColor(Allowed(Role, nullptr) ? (Current() == Role ? Amber : Ink) : Dim); }) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(10, 3, 0, 0)
						[ SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(FSlateColor(Red))
							.Text_Lambda([Allowed, Role]() { return Allowed(Role, nullptr) ? FText::GetEmpty() : FText::FromString(TEXT("LOCKED")); }) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(10, 3, 0, 0)
						[ SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(FSlateColor(Green))
							.Text_Lambda([Current, Role]() { return Current() == Role ? FText::FromString(TEXT("YOUR ROLE")) : FText::GetEmpty(); }) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)[ Label(Spec.Summary, 12, Dim) ]
				]);
			Col->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[ Card ];
		}
		return Col;
	}

	TSharedRef<SWidget> MakeKitDetail(EContactRole Role)
	{
		const FContactRoleSpec& Spec = ContactRoles::Get(Role);
		TSharedRef<SVerticalBox> Col = SNew(SVerticalBox);
		Col->AddSlot().AutoHeight()[ Label(Spec.Name.ToUpper(), 22, Ink, true) ];
		Col->AddSlot().AutoHeight().Padding(0, 2, 0, 8)[ Label(Spec.Summary, 13, Dim) ];
		Col->AddSlot().AutoHeight()[ Heading(TEXT("Weapons")) ];
		for (int32 i = 0; i < Spec.Weapons.Num(); ++i)
		{
			const UContactWeaponComponent::FKitEntry& W = Spec.Weapons[i];
			Col->AddSlot().AutoHeight().Padding(0, 5, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)[ Label(FString::Printf(TEXT("%s%s"), ContactWeapons::DisplayName(W.Kind), i == 0 ? TEXT("   (in hand)") : TEXT("")), 15, Ink) ]
				+ SHorizontalBox::Slot().AutoWidth()[ Label(FString::Printf(TEXT("%d magazines"), W.Magazines), 13, Dim) ]
			];
		}
		Col->AddSlot().AutoHeight().Padding(0, 12, 0, 0)[ Heading(TEXT("Worn and carried")) ];
		FString Gear;
		for (const FContactItem& It : Spec.Loadout.Items) { Gear += (Gear.IsEmpty() ? TEXT("") : TEXT(", ")) + It.Name.ToString(); }
		Col->AddSlot().AutoHeight().Padding(0, 5, 0, 0)[ SNew(STextBlock).Text(FText::FromString(Gear)).Font(Font(13)).ColorAndOpacity(FSlateColor(Ink)).AutoWrapText(true) ];
		const FContactArmour Armour = Spec.Loadout.BuildArmour();
		float Best = 0.f;
		for (int32 r = 0; r < static_cast<int32>(EContactBodyRegion::Count); ++r) { Best = FMath::Max(Best, Armour.AbsorbJoules[r]); }
		Col->AddSlot().AutoHeight().Padding(0, 6, 0, 0)
		[ Label(FString::Printf(TEXT("Carried mass %.1f kg   |   most protected region soaks %.0f J of a hit"), Spec.Loadout.TotalMassKg(), Best), 13, Dim) ];
		return Col;
	}
}

// =====================================================================================================================
// The in-match screen
// =====================================================================================================================

namespace
{
	class SLoadoutScreen : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLoadoutScreen) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, TWeakObjectPtr<APlayerController> InPC, TFunction<void()> InOnClose)
		{
			PC = InPC; OnClose = InOnClose;
			Viewed = Current();
			Rebuild();
			RegisterActiveTimer(0.2f, FWidgetActiveTimerDelegate::CreateSP(this, &SLoadoutScreen::Poll));
		}

	private:
		AContactPlayerController* Ctl() const { return Cast<AContactPlayerController>(PC.Get()); }
		EContactRole Current() const { const AContactPlayerController* C = Ctl(); return ContactRoles::Sanitise(C ? C->RoleChoice : 0); }
		AContactSquadInfo* MySquad() const
		{
			const AContactPlayerController* C = Ctl();
			UContactSquadSubsystem* Sq = C ? UContactSquadSubsystem::Get(C->GetWorld()) : nullptr;
			return (Sq && C->PlayerState) ? Sq->FindSquadOf(C->PlayerState) : nullptr;
		}

		FString Signature() const
		{
			FString S = FString::Printf(TEXT("%d|%d|"), static_cast<int32>(Current()), static_cast<int32>(Viewed));
			if (const AContactPlayerController* C = Ctl())
			{
				S += C->LastDeployMessage;
				if (UContactSquadSubsystem* Sq = UContactSquadSubsystem::Get(C->GetWorld()))
				{
					for (const AContactSquadInfo* Q : Sq->GetSquads())
					{
						if (!Q) { continue; }
						S += FString::Printf(TEXT("|%s:"), *Q->SquadName.ToString());
						for (const FContactSquadSlot& Slot : Q->Slots) { S += Slot.Player ? Slot.Player->GetPlayerName() : FString(TEXT("-")); S += TEXT(","); }
					}
				}
			}
			return S;
		}

		EActiveTimerReturnType Poll(double, float)
		{
			if (Signature() != Built) { Rebuild(); }
			return EActiveTimerReturnType::Continue;
		}

		void Pick(EContactRole Role)
		{
			Viewed = Role;
			AContactPlayerController* C = Ctl();
			if (!C) { return; }
			FString Why;
			if (!ContactRoles::CanChoose(Role, C->GetWorld(), C->PlayerState, &Why)) { C->LastDeployMessage = Why; return; }   // shown on the next refresh
			C->ServerChooseRole(static_cast<uint8>(Role));
			if (UContactUserSettings* S = UContactUserSettings::Get()) { if (!ContactRoles::Get(Role).bNeedsSquad) { S->Role = ContactRoles::Get(Role).Id.ToString(); S->SaveSettings(); } }
		}

		void Rebuild()
		{
			Built = Signature();
			AContactPlayerController* C = Ctl();
			TWeakObjectPtr<APlayerController> W = PC;
			TSharedRef<SWidget> Roles = ContactUI::MakeRoleList(
				[this]() { return Current(); },
				[W](EContactRole R, FString* Why) { const APlayerController* P = W.Get(); return P && ContactRoles::CanChoose(R, P->GetWorld(), P->PlayerState, Why); },
				[this](EContactRole R) { Pick(R); },
				[this]() { return Viewed; });

			// The squad column.
			TSharedRef<SVerticalBox> Squad = SNew(SVerticalBox);
			Squad->AddSlot().AutoHeight()[ Heading(TEXT("Squad")) ];
			AContactSquadInfo* Mine = MySquad();
			if (Mine)
			{
				Squad->AddSlot().AutoHeight().Padding(0, 6, 0, 4)[ Label(Mine->SquadName.ToString().ToUpper(), 16, Ink, true) ];
				for (int32 i = 0; i < Mine->Slots.Num(); ++i)
				{
					const FContactSquadSlot& Slot = Mine->Slots[i];
					const FString Who = Slot.Player ? Slot.Player->GetPlayerName() : FString(TEXT("vacant"));
					Squad->AddSlot().AutoHeight().Padding(0, 2, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(130.f)[ Label(SeatName(Slot.Role), 13, i == 0 ? Amber : Dim, i == 0) ] ]
						+ SHorizontalBox::Slot().FillWidth(1.f)[ Label(Who, 13, Slot.Player ? Ink : FLinearColor(Dim.R, Dim.G, Dim.B, 0.6f)) ]
					];
				}
				Squad->AddSlot().AutoHeight().Padding(0, 10, 0, 0)[ BigButton(TEXT("Leave squad"), [this]() { if (AContactPlayerController* P = Ctl()) { P->ServerLeaveSquad(); } }, 180.f, false) ];
			}
			else
			{
				Squad->AddSlot().AutoHeight().Padding(0, 6, 0, 6)[ SNew(STextBlock).Text(FText::FromString(TEXT("You are not in a squad. Make one to lead it (and unlock the Squad leader loadout), or join somebody's."))).Font(Font(13)).ColorAndOpacity(FSlateColor(Dim)).AutoWrapText(true) ];
				Squad->AddSlot().AutoHeight()[ BigButton(TEXT("Make a squad"), [this]() { if (AContactPlayerController* P = Ctl()) { P->ServerCreateSquad(); } }, 220.f) ];
				if (UContactSquadSubsystem* Sq = C ? UContactSquadSubsystem::Get(C->GetWorld()) : nullptr)
				{
					const TArray<TObjectPtr<AContactSquadInfo>>& All = Sq->GetSquads();
					for (int32 i = 0; i < All.Num(); ++i)
					{
						const AContactSquadInfo* Q = All[i];
						if (!Q) { continue; }
						const APlayerState* Lead = Q->GetLeader();
						const int32 Index = i;
						TSharedRef<SClickable> Row = SNew(SClickable).Enabled(Q->GetVacantCount() > 0)
							.OnClicked(FSimpleDelegate::CreateLambda([this, Index]() { PlayClick(); if (AContactPlayerController* P = Ctl()) { P->ServerJoinSquad(Index); } }));
						Row->SetContent(SNew(SBox).Padding(FMargin(16, 8, 10, 8))
							[ SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.f)[ Label(FString::Printf(TEXT("%s   led by %s"), *Q->SquadName.ToString(), Lead ? *Lead->GetPlayerName() : TEXT("nobody")), 13, Ink) ]
								+ SHorizontalBox::Slot().AutoWidth()[ Label(FString::Printf(TEXT("%d/%d   %s"), Q->GetOccupiedCount(), Q->Slots.Num(), Q->GetVacantCount() > 0 ? TEXT("JOIN") : TEXT("FULL")), 13, Q->GetVacantCount() > 0 ? Amber : Dim, true) ] ]);
						Squad->AddSlot().AutoHeight().Padding(0, 6, 0, 0)[ Row ];
					}
				}
			}

			FString Message = C ? C->LastDeployMessage : FString();
			const FString Why = [&]() { FString Out; if (C) { ContactRoles::CanChoose(Viewed, C->GetWorld(), C->PlayerState, &Out); } return Out; }();
			if (Message.IsEmpty()) { Message = Why; }

			ChildSlot
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.55f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(1080.f).HeightOverride(640.f)
					[
						Plate(SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.f)[ Label(TEXT("LOADOUT AND SQUAD"), 28, Ink, true) ]
								+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Label(TEXT("pick a role: its kit is issued at once at your spawn, otherwise when you next spawn"), 12, Dim) ]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 12)[ Rule(Amber, 2.f) ]
							+ SVerticalBox::Slot().FillHeight(1.f)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 22, 0)[ SNew(SBox).WidthOverride(380.f)[ SNew(SScrollBox) + SScrollBox::Slot()[ SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[ Heading(TEXT("Role")) ] + SVerticalBox::Slot().AutoHeight()[ Roles ] ] ] ]
								+ SHorizontalBox::Slot().FillWidth(1.f)
								[
									SNew(SScrollBox)
									+ SScrollBox::Slot()[ ContactUI::MakeKitDetail(Viewed) ]
									+ SScrollBox::Slot().Padding(0, 18, 0, 0)[ Squad ]
								]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ SNew(STextBlock).Text(FText::FromString(Message)).Font(Font(14, true)).ColorAndOpacity(FSlateColor(Amber)).AutoWrapText(true) ]
								+ SHorizontalBox::Slot().AutoWidth()[ BigButton(TEXT("Close"), [this]() { if (OnClose) { OnClose(); } }, 160.f, false) ]
							], FMargin(30, 24))
					]
				]
			];
		}

		TWeakObjectPtr<APlayerController> PC;
		TFunction<void()> OnClose;
		EContactRole Viewed = EContactRole::Rifleman;
		FString Built;
	};
}

namespace ContactUI
{
	bool IsDeployOpen() { return GDeployWidget.IsValid(); }

	void CloseDeploy(APlayerController* PC)
	{
		if (GDeployWidget.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GDeployWidget.ToSharedRef()); }
		GDeployWidget.Reset();
		if (!PC) { PC = GDeployPC.Get(); }
		GDeployPC.Reset();
		if (PC)
		{
			PC->SetIgnoreLookInput(false);
			PC->bShowMouseCursor = false;
			FInputModeGameOnly Mode; PC->SetInputMode(Mode);
		}
	}

	void ToggleDeploy(APlayerController* PC)
	{
		if (!PC || !PC->IsLocalController() || !GEngine || !GEngine->GameViewport) { return; }
		if (IsDeployOpen()) { CloseDeploy(PC); return; }
		if (IsMapVoteOpen()) { return; }   // vote first
		TWeakObjectPtr<APlayerController> W(PC);
		GDeployPC = PC;
		GDeployWidget = SNew(SLoadoutScreen, W, [W]() { CloseDeploy(W.Get()); });
		GEngine->GameViewport->AddViewportWidgetContent(GDeployWidget.ToSharedRef(), 90);
		PC->SetIgnoreLookInput(true);
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}

	bool IsMapVoteOpen() { return GMapVoteWidget.IsValid(); }

	void CloseMapVote(APlayerController* PC)
	{
		if (GMapVoteWidget.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GMapVoteWidget.ToSharedRef()); }
		GMapVoteWidget.Reset();
		if (!PC) { PC = GMapVotePC.Get(); }
		GMapVotePC.Reset();
		if (PC && !IsDeployOpen())
		{
			PC->SetIgnoreLookInput(false);
			PC->bShowMouseCursor = false;
			FInputModeGameOnly Mode; PC->SetInputMode(Mode);
		}
	}

	void ShowMapVote(APlayerController* PC)
	{
		if (!PC || !PC->IsLocalController() || !GEngine || !GEngine->GameViewport) { return; }
		if (IsMapVoteOpen()) { return; }
		if (IsDeployOpen()) { CloseDeploy(PC); }
		TWeakObjectPtr<APlayerController> W(PC);
		GMapVotePC = PC;

		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		const AContactGameState* GS0 = PC->GetWorld() ? PC->GetWorld()->GetGameState<AContactGameState>() : nullptr;
		const int32 N = GS0 ? GS0->MapVoteOptions.Num() : 0;
		for (int32 i = 0; i < N; ++i)
		{
			const FName Id = GS0->MapVoteOptions[i].Id;
			const ContactMaps::FMapInfo* Info = ContactMaps::FindMap(Id);
			const FString Title = Info ? FString(Info->Title).ToUpper() : Id.ToString().ToUpper();
			const FString Blurb = Info ? FString(Info->Blurb) : FString();
			const TArray<FTransform> S0 = ContactMaps::StartsFor(Id, 0), S1 = ContactMaps::StartsFor(Id, 1);
			const double GapKm = (S0.Num() > 0 && S1.Num() > 0) ? FVector::Dist2D(S0[0].GetLocation(), S1[0].GetLocation()) * 0.00001 : 0.0;

			TSharedRef<SClickable> Card = SNew(SClickable)
				.Selected_Lambda([W, Id]()
				{
					const AContactPlayerController* C = Cast<AContactPlayerController>(W.Get());
					return C && C->LocalMapVote == Id;
				})
				.OnClicked(FSimpleDelegate::CreateLambda([W, Id]()
				{
					PlayClick();
					if (AContactPlayerController* C = Cast<AContactPlayerController>(W.Get()))
					{
						C->LocalMapVote = Id;
						C->ServerVoteMap(Id);
					}
				}));
			Card->SetContent(SNew(SBox).Padding(FMargin(14, 12))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBox).HeightOverride(190.f)
						[ SNew(SMapSketch).MapId(Id).Width(300.f).Height(190.f) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ Label(Title, 17, Ink, true) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							LiveLabel([W, Id]()
							{
								const AContactPlayerController* C = Cast<AContactPlayerController>(W.Get());
								return (C && C->LocalMapVote == Id) ? FString(TEXT("VOTED")) : FString();
							}, 10, Green, true)
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
					[
						Label(GapKm > 0.1 ? FString::Printf(TEXT("%.1f km between bases"), GapKm) : TEXT("Tactical sector"), 11, Amber, true)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 10)
					[
						SNew(SBox).MinDesiredHeight(38.f)
						[ SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Blurb)).Font(Font(11)).ColorAndOpacity(FSlateColor(Dim)) ]
					]
					// Live vote share bar with 50% majority threshold tick.
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBox).HeightOverride(8.f)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()[ SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.08f, 0.10f, 0.12f, 0.95f)) ]
							+ SOverlay::Slot()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.FillWidth(TAttribute<float>::CreateLambda([W, Id]()
								{
									const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
									if (!GS) { return 0.f; }
									const int32 Total = FMath::Max(1, GS->GetHumanPlayerCount());
									for (const FContactMapVoteOption& O : GS->MapVoteOptions) { if (O.Id == Id) { return FMath::Clamp(float(O.Votes) / float(Total), 0.f, 1.f); } }
									return 0.f;
								}))
								[
									SNew(SBorder).BorderImage(White())
									.BorderBackgroundColor_Lambda([W, Id]() -> FSlateColor
									{
										const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
										if (GS && GS->bMapVoteMajority && GS->MapVoteWinner == Id) { return FSlateColor(Green); }
										return FSlateColor(Amber);
									})
								]
								+ SHorizontalBox::Slot()
								.FillWidth(TAttribute<float>::CreateLambda([W, Id]()
								{
									const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
									if (!GS) { return 1.f; }
									const int32 Total = FMath::Max(1, GS->GetHumanPlayerCount());
									for (const FContactMapVoteOption& O : GS->MapVoteOptions) { if (O.Id == Id) { return FMath::Clamp(1.f - float(O.Votes) / float(Total), 0.f, 1.f); } }
									return 1.f;
								}))
								[ SNullWidget::NullWidget ]
							]
							+ SOverlay::Slot().HAlign(HAlign_Center)
							[ SNew(SBox).WidthOverride(2.f)[ SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(1, 1, 1, 0.70f)) ] ]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)
						[
							LiveLabel([W, Id]()
							{
								const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
								if (!GS) { return FString(TEXT("0 votes")); }
								const int32 Total = FMath::Max(1, GS->GetHumanPlayerCount());
								int32 V = 0;
								for (const FContactMapVoteOption& O : GS->MapVoteOptions) { if (O.Id == Id) { V = O.Votes; break; } }
								return FString::Printf(TEXT("%d %s"), V, V == 1 ? TEXT("vote") : TEXT("votes"));
							}, 12, Ink, true)
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							LiveLabel([W, Id]()
							{
								const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
								if (!GS) { return FString(TEXT("0%")); }
								const int32 Total = FMath::Max(1, GS->GetHumanPlayerCount());
								int32 V = 0;
								for (const FContactMapVoteOption& O : GS->MapVoteOptions) { if (O.Id == Id) { V = O.Votes; break; } }
								return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(100.f * float(V) / float(Total)));
							}, 12, Amber, true)
						]
					]
				]);
			Row->AddSlot().FillWidth(1.f).Padding(i == 0 ? 0.f : 12.f, 0.f, 0.f, 0.f)[ Card ];
		}

		TSharedRef<SVerticalBox> Panel = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Bottom)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("NEXT OPERATION  //  MAP VOTE"), 12, Amber, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)[ Label(TEXT("SELECT BATTLEFIELD"), 32, Ink, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[
						LiveLabel([W]()
						{
							const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
							const int32 Total = GS ? FMath::Max(1, GS->GetHumanPlayerCount()) : 1;
							const int32 Need = (Total / 2) + 1;
							return FString::Printf(TEXT("Instant auto-pick when more than 50%% of players vote for a map (%d of %d needed)."), Need, Total);
						}, 12, Dim)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBorder).BorderImage(White())
					.BorderBackgroundColor_Lambda([W]() -> FSlateColor
					{
						const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
						return FSlateColor(GS && GS->bMapVoteMajority ? FLinearColor(0.08f, 0.30f, 0.14f, 0.92f) : FLinearColor(0.06f, 0.08f, 0.10f, 0.92f));
					})
					.Padding(FMargin(18, 10))
					[
						SNew(STextBlock)
						.Font(Font(16, true))
						.ColorAndOpacity_Lambda([W]() -> FSlateColor
						{
							const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
							return FSlateColor(GS && GS->bMapVoteMajority ? Green : Amber);
						})
						.Text_Lambda([W]()
						{
							const AContactGameState* GS = W.IsValid() && W->GetWorld() ? W->GetWorld()->GetGameState<AContactGameState>() : nullptr;
							if (!GS || !GS->bMapVoteActive) { return FText::FromString(TEXT("DEPLOYING…")); }
							const float Left = FMath::Max(0.f, GS->MapVoteEndsAt - W->GetWorld()->GetTimeSeconds());
							if (GS->bMapVoteMajority)
							{
								const ContactMaps::FMapInfo* WinInfo = ContactMaps::FindMap(GS->MapVoteWinner);
								const FString WName = WinInfo ? FString(WinInfo->Title).ToUpper() : GS->MapVoteWinner.ToString().ToUpper();
								return FText::FromString(FString::Printf(TEXT("MAJORITY: %s  ·  %.0f s"), *WName, Left));
							}
							return FText::FromString(FString::Printf(TEXT("%.0f s REMAINING"), Left));
						})
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 18)[ Rule(FLinearColor(Amber.R, Amber.G, Amber.B, 0.45f), 1.f) ]
			+ SVerticalBox::Slot().AutoHeight()[ Row ];

		GMapVoteWidget = SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.72f)).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(1060.f).Padding(FMargin(28, 32))
				[ FramePlate(Panel, FMargin(30, 24)) ]
			];
		GEngine->GameViewport->AddViewportWidgetContent(GMapVoteWidget.ToSharedRef(), 95);
		PC->SetIgnoreLookInput(true);
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
}
