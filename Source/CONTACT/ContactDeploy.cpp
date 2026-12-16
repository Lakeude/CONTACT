// CONTACT - CoreGame: the role, loadout and squad screen (L in a match; the same role list is on the main menu's Deploy page).
//
// The server decides everything: this screen only asks (ServerChooseRole, ServerCreateSquad, ServerJoinSquad, ServerLeaveSquad) and shows what the
// replicated state says. Squad leader is greyed out until the player is the leader of a squad of their own.

#include "ContactMenu.h"
#include "ContactUIKit.h"
#include "ContactPlayerController.h"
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
		TWeakObjectPtr<APlayerController> W(PC);
		GDeployPC = PC;
		GDeployWidget = SNew(SLoadoutScreen, W, [W]() { CloseDeploy(W.Get()); });
		GEngine->GameViewport->AddViewportWidgetContent(GDeployWidget.ToSharedRef(), 90);
		PC->SetIgnoreLookInput(true);
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
}
