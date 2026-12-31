// CONTACT - CoreGame: main menu, settings and pause menu.

#include "ContactMenu.h"
#include "ContactUserSettings.h"
#include "ContactTerrain.h"
#include "ContactVehicle.h"
#include "ContactFlight.h"
#include "ContactDestruction.h"
#include "ContactCloth.h"
#include "ContactVideo.h"
#include "ContactSoldier.h"
#include "ContactFactions.h"
#include "ContactMapScenery.h"
#include "ContactAudio.h"
#include "ContactUIKit.h"
#include "ContactReplay.h"
#include "ContactRoles.h"
#include "ContactVehicleSpec.h"
#include "ContactBuild.h"
#include "ContactLogistics.h"
#include "ContactPlayerController.h"
#include "Engine/GameInstance.h"
#include "Misc/DateTime.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "TimerManager.h"
#include "RHI.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Brushes/SlateColorBrush.h"

#define USE_KIT using ContactUIKit::Amber; using ContactUIKit::Red; using ContactUIKit::Green; using ContactUIKit::PlayClick; using ContactUIKit::Heading; using ContactUIKit::Section; using ContactUIKit::Plate; using ContactUIKit::FramePlate; using ContactUIKit::BigButton; using ContactUIKit::GhostButton; using ContactUIKit::LiveLabel; using ContactUIKit::Rule;

// The ink, the type and the plain label are the kit's, not this file's: a second set here reads the same but is a different symbol, and
// any translation unit that also pulls the kit in wholesale (ContactDeploy, ContactReplayController) then cannot tell the two apart.
// Keep this file out of the CONTACT unity blob (adaptive build) so those usings do not collide.
using ContactUIKit::Ink;
using ContactUIKit::Dim;
using ContactUIKit::Font;
using ContactUIKit::Label;

namespace
{
	const FLinearColor Accent(0.42f, 0.52f, 0.26f), Idle(0.10f, 0.115f, 0.11f), Hot(0.30f, 0.38f, 0.19f);

	const FSlateBrush* PanelBrush() { static FSlateColorBrush B(FLinearColor(0.015f, 0.02f, 0.02f, 0.80f)); return &B; }
	const FSlateBrush* DimBrush() { static FSlateColorBrush B(FLinearColor(0.f, 0.f, 0.f, 0.55f)); return &B; }

	TSharedRef<SWidget> Button(const FString& Text, TFunction<void()> Click, TFunction<bool()> Selected = nullptr, float MinWidth = 0.f)
	{
		return SNew(SBox).MinDesiredWidth(MinWidth).HeightOverride(40.f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ButtonColorAndOpacity_Lambda([Selected]() { return FSlateColor((Selected && Selected()) ? Hot : Idle); })
			.OnClicked_Lambda([Click]() { if (GEngine && GEngine->GameViewport) { if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GEngine->GameViewport->GetWorld())) { A->PlayUI(ContactAudio::ESound::UIClick, 0.6f); } } if (Click) { Click(); } return FReply::Handled(); })
			[ SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(16)).ColorAndOpacity(FSlateColor(Ink)) ]
		];
	}

	TSharedRef<SWidget> Row(const FString& Name, TSharedRef<SWidget> Control)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 6, 16, 6)[ SNew(SBox).WidthOverride(230.f)[ Label(Name, 15, Dim) ] ]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ Control ];
	}

	TSharedRef<SWidget> SliderRow(const FString& Name, float Min, float Max, TFunction<float()> Get, TFunction<void(float)> Set)
	{
		return Row(Name, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[ SNew(SBox).WidthOverride(260.f).HeightOverride(24.f)
				[ SNew(SSlider).Value_Lambda([=]() { return (Get() - Min) / (Max - Min); }).OnValueChanged_Lambda([=](float V) { Set(Min + V * (Max - Min)); }) ] ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(14, 0, 0, 0).VAlign(VAlign_Center)
			[ SNew(STextBlock).Text_Lambda([=]() { return FText::FromString(FString::Printf(TEXT("%.2f"), Get())); }).Font(Font(15)).ColorAndOpacity(FSlateColor(Ink)) ]);
	}

	TSharedRef<SWidget> CheckRow(const FString& Name, TFunction<bool()> Get, TFunction<void(bool)> Set)
	{
		return Row(Name, SNew(SCheckBox).IsChecked_Lambda([=]() { return Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([=](ECheckBoxState S) { Set(S == ECheckBoxState::Checked); }));
	}

	TSharedRef<SWidget> ChoiceRow(const FString& Name, const TArray<TPair<FString, TFunction<void()>>>& Choices, TFunction<int32()> Current)
	{
		TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
		for (int32 i = 0; i < Choices.Num(); ++i)
		{
			Box->AddSlot().AutoWidth().Padding(0, 0, 6, 0)[ Button(Choices[i].Key, Choices[i].Value, [Current, i]() { return Current() == i; }, 72.f) ];
		}
		return Row(Name, Box);
	}

	/** A button that shows the key bound to an action; click it, then press the new key (Esc cancels). */
	class SKeyBindButton : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKeyBindButton) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, FName InAction)
		{
			Action = InAction;
			ChildSlot
			[
				SNew(SBox).MinDesiredWidth(190.f).HeightOverride(32.f)
				[
					SNew(SButton).HAlign(HAlign_Center).VAlign(VAlign_Center)
					.ButtonColorAndOpacity_Lambda([this]() { return FSlateColor(bListening ? Hot : Idle); })
					.OnClicked_Lambda([this]()
					{
						if (bListening) { Assign(EKeys::LeftMouseButton); }
						else { bListening = true; FSlateApplication::Get().SetKeyboardFocus(AsShared()); }
						return FReply::Handled();
					})
					[ SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(bListening ? FString(TEXT("press a key...")) : CurrentName()); }).Font(Font(14)).ColorAndOpacity(FSlateColor(Ink)) ]
				]
			];
		}

		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual void OnFocusLost(const FFocusEvent&) override { bListening = false; }
		virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent& E) override
		{
			if (!bListening) { return FReply::Unhandled(); }
			if (E.GetKey() == EKeys::Escape) { bListening = false; return FReply::Handled(); }
			Assign(E.GetKey());
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& E) override
		{
			if (!bListening || E.GetEffectingButton() == EKeys::LeftMouseButton) { return FReply::Unhandled(); }
			Assign(E.GetEffectingButton());
			return FReply::Handled();
		}

	private:
		FString CurrentName() const
		{
			const UContactUserSettings* S = UContactUserSettings::Get();
			return S ? S->GetKey(Action).GetDisplayName().ToString() : FString();
		}
		void Assign(const FKey& K)
		{
			bListening = false;
			if (UContactUserSettings* S = UContactUserSettings::Get()) { S->SetKey(Action, K); }
		}
		FName Action;
		bool bListening = false;
	};

	TSharedPtr<SWidget> GPauseWidget;
	TSharedPtr<SWidget> GPauseRoot;
	TWeakObjectPtr<APlayerController> GPausePC;
}

// =====================================================================================================================
// Settings
// =====================================================================================================================

namespace ContactUI
{
	TSharedRef<SWidget> MakeSettingsPanel(TFunction<void()> OnBack)
	{
		using ContactUIKit::Amber;
		using ContactUIKit::Rule;
		UContactUserSettings* S = UContactUserSettings::Get();
		if (!S)
		{
			return SNew(SBorder).BorderImage(PanelBrush()).Padding(30)[ Label(TEXT("Settings are not available."), 18) ];
		}

		// Resolutions the display offers (>= 1280 wide), deduplicated.
		TArray<FIntPoint> Resolutions;
		{
			FScreenResolutionArray All;
			if (RHIGetAvailableResolutions(All, true))
			{
				for (const FScreenResolutionRHI& R : All) { if (R.Width >= 1280 && R.Height >= 720) { Resolutions.AddUnique(FIntPoint(R.Width, R.Height)); } }
			}
			if (Resolutions.Num() == 0) { Resolutions = { FIntPoint(1280, 720), FIntPoint(1920, 1080) }; }
			Resolutions.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X * A.Y < B.X * B.Y; });
			while (Resolutions.Num() > 7) { Resolutions.RemoveAt(1); }
		}

		TArray<TPair<FString, TFunction<void()>>> Modes = {
			{ TEXT("Windowed"), [S]() { S->SetFullscreenMode(EWindowMode::Windowed); S->ApplyResolutionSettings(false); } },
			{ TEXT("Borderless"), [S]() { S->SetFullscreenMode(EWindowMode::WindowedFullscreen); S->ApplyResolutionSettings(false); } },
			// Exclusive fullscreen mode-switches on every Alt-Tab and thrashes the GPU/audio device — use borderless instead.
			{ TEXT("Fullscreen"), [S]() { S->SetFullscreenMode(EWindowMode::WindowedFullscreen); S->ApplyResolutionSettings(false); } } };
		TArray<TPair<FString, TFunction<void()>>> Res;
		for (const FIntPoint& R : Resolutions)
		{
			Res.Add({ FString::Printf(TEXT("%dx%d"), R.X, R.Y), [S, R]() { S->SetScreenResolution(R); S->ApplyResolutionSettings(false); } });
		}
		auto ResIndex = [S, Resolutions]() { const FIntPoint Now = S->GetScreenResolution(); return Resolutions.IndexOfByKey(Now); };
		TArray<TPair<FString, TFunction<void()>>> Quality;
		static const TCHAR* QNames[] = { TEXT("Performance"), TEXT("Balanced"), TEXT("High"), TEXT("Ultra Realism"), TEXT("Cinematic") };
		for (int32 i = 0; i < 5; ++i) { Quality.Add({ QNames[i], [S, i]() { S->SetOverallScalabilityLevel(i); S->ApplySettings(false); } }); }
		// Per-area quality (the overall level above sets all of these; each can then be moved on its own).
		auto Levels = [S](TFunction<void(int32)> Set, bool bWithCinematic) {
			TArray<TPair<FString, TFunction<void()>>> Out;
			const int32 N = bWithCinematic ? 5 : 4;
			for (int32 i = 0; i < N; ++i) { Out.Add({ QNames[i], [S, Set, i]() { Set(i); S->ApplySettings(false); } }); }
			return Out;
		};
		TArray<TPair<FString, TFunction<void()>>> Shadows = Levels([S](int32 L) { S->SetShadowQuality(L); }, true);
		TArray<TPair<FString, TFunction<void()>>> GI = Levels([S](int32 L) { S->SetGlobalIlluminationQuality(L); }, true);
		TArray<TPair<FString, TFunction<void()>>> Reflect = Levels([S](int32 L) { S->SetReflectionQuality(L); }, true);
		TArray<TPair<FString, TFunction<void()>>> Foliage = Levels([S](int32 L) { S->SetFoliageQuality(L); }, true);
		TArray<TPair<FString, TFunction<void()>>> Post = Levels([S](int32 L) { S->SetPostProcessingQuality(L); }, true);
		TArray<TPair<FString, TFunction<void()>>> DynTarget = {
			{ TEXT("30"), [S]() { S->DynamicResolutionTargetFps = 30; S->ApplyNonResolutionSettings(); } }, { TEXT("60"), [S]() { S->DynamicResolutionTargetFps = 60; S->ApplyNonResolutionSettings(); } },
			{ TEXT("90"), [S]() { S->DynamicResolutionTargetFps = 90; S->ApplyNonResolutionSettings(); } }, { TEXT("120"), [S]() { S->DynamicResolutionTargetFps = 120; S->ApplyNonResolutionSettings(); } } };
		TArray<TPair<FString, TFunction<void()>>> Fx = {
			{ TEXT("Low"), [S]() { S->EffectsQuality = 0; S->ApplyNonResolutionSettings(); } }, { TEXT("Medium"), [S]() { S->EffectsQuality = 1; S->ApplyNonResolutionSettings(); } },
			{ TEXT("High"), [S]() { S->EffectsQuality = 2; S->ApplyNonResolutionSettings(); } }, { TEXT("Ultra"), [S]() { S->EffectsQuality = 3; S->ApplyNonResolutionSettings(); } } };
		TArray<TPair<FString, TFunction<void()>>> Limit = {
			{ TEXT("30"), [S]() { S->SetFrameRateLimit(30.f); S->ApplySettings(false); } }, { TEXT("60"), [S]() { S->SetFrameRateLimit(60.f); S->ApplySettings(false); } },
			{ TEXT("120"), [S]() { S->SetFrameRateLimit(120.f); S->ApplySettings(false); } }, { TEXT("Off"), [S]() { S->SetFrameRateLimit(0.f); S->ApplySettings(false); } } };
		TArray<TPair<FString, TFunction<void()>>> RecFps = {
			{ TEXT("24"), [S]() { S->RecordingFps = 24; } }, { TEXT("30"), [S]() { S->RecordingFps = 30; } }, { TEXT("60"), [S]() { S->RecordingFps = 60; } } };
		TArray<TPair<FString, TFunction<void()>>> RecQ = {
			{ TEXT("Small"), [S]() { S->RecordingJpegQuality = 60; } }, { TEXT("Good"), [S]() { S->RecordingJpegQuality = 85; } }, { TEXT("Best"), [S]() { S->RecordingJpegQuality = 95; } } };

		TArray<TPair<FString, TFunction<void()>>> Look = {
			{ TEXT("Clean"), [S]() { S->CameraLook = 0; S->ApplyNonResolutionSettings(); } }, { TEXT("Natural"), [S]() { S->CameraLook = 1; S->ApplyNonResolutionSettings(); } },
			{ TEXT("Footage"), [S]() { S->CameraLook = 2; S->ApplyNonResolutionSettings(); } } };

		auto MakePage = []() -> TSharedRef<SVerticalBox>
		{
			return SNew(SVerticalBox);
		};
		auto Add = [](TSharedRef<SVerticalBox> Box, TSharedRef<SWidget> W, float PadTop = 0.f)
		{
			Box->AddSlot().AutoHeight().Padding(0, PadTop, 0, 0)[ W ];
		};

		TSharedRef<SVerticalBox> PageControls = MakePage();
		Add(PageControls, ContactUIKit::Section(TEXT("Controls")), 2);
		Add(PageControls, Label(TEXT("Mouse, look and combat feedback"), 12, Dim), 6);
		Add(PageControls, SliderRow(TEXT("Mouse sensitivity"), 0.1f, 4.f, [S]() { return S->MouseSensitivity; }, [S](float V) { S->MouseSensitivity = V; }), 10);
		Add(PageControls, CheckRow(TEXT("Invert vertical look"), [S]() { return S->bInvertY; }, [S](bool b) { S->bInvertY = b; }));
		Add(PageControls, CheckRow(TEXT("Hit and suppression feedback (red flash and arrow, dark edges and ringing ears under fire)"), [S]() { return S->bHitFeedback; }, [S](bool b) { S->bHitFeedback = b; }));

		TSharedRef<SVerticalBox> PageHeli = MakePage();
		Add(PageHeli, ContactUIKit::Section(TEXT("Helicopter")), 2);
		Add(PageHeli, Label(TEXT("Personal adjustments - base flight values live in Config/ContactFlight.ini"), 12, Dim), 6);
		Add(PageHeli, SliderRow(TEXT("Cyclic sensitivity"), 0.2f, 3.f, [S]() { return S->HeliCyclicSensitivity; }, [S](float V) { S->HeliCyclicSensitivity = V; }), 10);
		Add(PageHeli, SliderRow(TEXT("Cyclic curve (0 = linear, 1 = fine near the centre)"), 0.f, 1.f,
			[S]() { return S->HeliCyclicExpo < 0.f ? ContactFlight::Controls().Cyclic.Expo : S->HeliCyclicExpo; }, [S](float V) { S->HeliCyclicExpo = V; }));
		Add(PageHeli, SliderRow(TEXT("Pedal sensitivity"), 0.2f, 3.f, [S]() { return S->HeliPedalSensitivity; }, [S](float V) { S->HeliPedalSensitivity = V; }));
		Add(PageHeli, SliderRow(TEXT("Joystick dead zone"), 0.f, 0.4f,
			[S]() { return S->HeliJoystickDeadzone < 0.f ? ContactFlight::Controls().Cyclic.Deadzone : S->HeliJoystickDeadzone; }, [S](float V) { S->HeliJoystickDeadzone = V; }));
		Add(PageHeli, CheckRow(TEXT("Mouse flies the cyclic (otherwise it looks round)"),
			[S]() { return S->HeliMouseCyclic < 0 ? ContactFlight::Controls().bMouseCyclic : S->HeliMouseCyclic != 0; }, [S](bool b) { S->HeliMouseCyclic = b ? 1 : 0; }));
		Add(PageHeli, SliderRow(TEXT("Mouse cyclic sensitivity"), 0.2f, 4.f, [S]() { return S->HeliMouseSensitivity; }, [S](float V) { S->HeliMouseSensitivity = V; }));
		Add(PageHeli, CheckRow(TEXT("Invert cyclic pitch (stick back = nose down)"), [S]() { return S->bHeliInvertPitch; }, [S](bool b) { S->bHeliInvertPitch = b; }));

		TSharedRef<SVerticalBox> PageKeys = MakePage();
		Add(PageKeys, ContactUIKit::Section(TEXT("Key bindings")), 2);
		Add(PageKeys, Label(TEXT("Click a key, then press the new one · Esc cancels · a key already in use is swapped"), 12, Dim), 6);
		{
			FString LastGroup;
			for (const ContactKeybinds::FAction& A : ContactKeybinds::Actions())
			{
				if (LastGroup != A.Group) { LastGroup = A.Group; Add(PageKeys, Label(FString(A.Group).ToUpper(), 11, Accent, true), 12); }
				Add(PageKeys, Row(A.Label, SNew(SHorizontalBox) + SHorizontalBox::Slot().AutoWidth()[ SNew(SKeyBindButton, FName(A.Id)) ]), 2);
			}
			Add(PageKeys, Label(TEXT("Esc (pause) and the mouse look are fixed."), 12, Dim), 10);
			Add(PageKeys, Button(TEXT("Reset key bindings"), [S]() { S->ResetKeys(); }, nullptr, 190.f), 8);
		}

		TSharedRef<SVerticalBox> PageAudio = MakePage();
		Add(PageAudio, ContactUIKit::Section(TEXT("Audio")), 2);
		Add(PageAudio, Label(TEXT("Master mix and voice chat"), 12, Dim), 6);
		Add(PageAudio, SliderRow(TEXT("Master volume"), 0.f, 1.f, [S]() { return S->MasterVolume; }, [S](float V) { S->MasterVolume = V; S->ApplyAudio(); }), 10);
		Add(PageAudio, SliderRow(TEXT("Voice chat volume"), 0.f, 2.f, [S]() { return S->VoiceVolume; }, [S](float V) { S->VoiceVolume = V; }));

		TSharedRef<SVerticalBox> PageVideo = MakePage();
		Add(PageVideo, ContactUIKit::Section(TEXT("Display")), 2);
		Add(PageVideo, Label(TEXT("Window, resolution and frame pacing"), 12, Dim), 6);
		Add(PageVideo, ChoiceRow(TEXT("Window mode"), Modes, [S]() { switch (S->GetFullscreenMode()) { case EWindowMode::Windowed: return 0; case EWindowMode::WindowedFullscreen: return 1; default: return 2; } }), 10);
		Add(PageVideo, ChoiceRow(TEXT("Resolution"), Res, ResIndex));
		Add(PageVideo, ChoiceRow(TEXT("Graphics quality"), Quality, [S]() { return S->GetOverallScalabilityLevel(); }));
		Add(PageVideo, SliderRow(TEXT("Render scale (percent of the screen resolution; lower is faster)"), 50.f, 100.f, [S]() { float N = 1.f, V = 100.f, Lo = 50.f, Hi = 100.f; S->GetResolutionScaleInformationEx(N, V, Lo, Hi); return V; }, [S](float V) { S->SetResolutionScaleValueEx(V); S->ApplySettings(false); }));
		Add(PageVideo, CheckRow(TEXT("Dynamic resolution (lowers the render scale to hold the frame rate)"), [S]() { return S->bDynamicResolution; }, [S](bool b) { S->bDynamicResolution = b; S->ApplyNonResolutionSettings(); }));
		Add(PageVideo, ChoiceRow(TEXT("Frame rate to hold"), DynTarget, [S]() { return S->DynamicResolutionTargetFps <= 30 ? 0 : (S->DynamicResolutionTargetFps <= 60 ? 1 : (S->DynamicResolutionTargetFps <= 90 ? 2 : 3)); }));
		Add(PageVideo, ContactUIKit::Section(TEXT("Quality")), 16);
		Add(PageVideo, ChoiceRow(TEXT("Shadows"), Shadows, [S]() { return S->GetShadowQuality(); }), 10);
		Add(PageVideo, ChoiceRow(TEXT("Global illumination (Lumen)"), GI, [S]() { return S->GetGlobalIlluminationQuality(); }));
		Add(PageVideo, ChoiceRow(TEXT("Reflections"), Reflect, [S]() { return S->GetReflectionQuality(); }));
		Add(PageVideo, ChoiceRow(TEXT("Vegetation"), Foliage, [S]() { return S->GetFoliageQuality(); }));
		Add(PageVideo, ChoiceRow(TEXT("Post-processing"), Post, [S]() { return S->GetPostProcessingQuality(); }));
		Add(PageVideo, ChoiceRow(TEXT("Effects (dust, smoke, fire, sparks)"), Fx, [S]() { return FMath::Clamp(S->EffectsQuality, 0, 3); }));
		Add(PageVideo, ContactUIKit::Section(TEXT("Picture")), 16);
		Add(PageVideo, ChoiceRow(TEXT("Camera picture (Natural = bodycam default; Footage = raw body-worn camera)"), Look, [S]() { return FMath::Clamp(S->CameraLook, 0, 2); }), 10);
		Add(PageVideo, CheckRow(TEXT("Vertical sync"), [S]() { return S->IsVSyncEnabled(); }, [S](bool b) { S->SetVSyncEnabled(b); S->ApplySettings(false); }));
		Add(PageVideo, ChoiceRow(TEXT("Frame-rate limit"), Limit, [S]() { const float L = S->GetFrameRateLimit(); return L <= 0.f ? 3 : (L <= 30.f ? 0 : (L <= 60.f ? 1 : 2)); }));
		Add(PageVideo, CheckRow(TEXT("Show frame rate"), [S]() { return S->bShowFps; }, [S](bool b) { S->bShowFps = b; if (GEngine && GEngine->GameViewport) { GEngine->Exec(GEngine->GameViewport->GetWorld(), b ? TEXT("stat fps") : TEXT("stat none")); } }));

		TSharedRef<SVerticalBox> PageRec = MakePage();
		Add(PageRec, ContactUIKit::Section(TEXT("Recording")), 2);
		Add(PageRec, Label(TEXT("F9 saves the chest-camera picture to a video file"), 12, Dim), 6);
		Add(PageRec, ChoiceRow(TEXT("Recording frame rate"), RecFps, [S]() { return S->RecordingFps <= 24 ? 0 : (S->RecordingFps <= 30 ? 1 : 2); }), 10);
		Add(PageRec, ChoiceRow(TEXT("Recording quality"), RecQ, [S]() { return S->RecordingJpegQuality <= 60 ? 0 : (S->RecordingJpegQuality <= 85 ? 1 : 2); }));

		TSharedRef<SWidgetSwitcher> Pages = SNew(SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()[ PageControls ]
			+ SWidgetSwitcher::Slot()[ PageHeli ]
			+ SWidgetSwitcher::Slot()[ PageKeys ]
			+ SWidgetSwitcher::Slot()[ PageAudio ]
			+ SWidgetSwitcher::Slot()[ PageVideo ]
			+ SWidgetSwitcher::Slot()[ PageRec ];

		struct FRailTab { const TCHAR* Code; const TCHAR* Name; };
		static const FRailTab Tabs[] = {
			{ TEXT("01"), TEXT("CONTROLS") },
			{ TEXT("02"), TEXT("HELICOPTER") },
			{ TEXT("03"), TEXT("KEYS") },
			{ TEXT("04"), TEXT("AUDIO") },
			{ TEXT("05"), TEXT("VIDEO") },
			{ TEXT("06"), TEXT("RECORD") },
		};
		TSharedRef<SVerticalBox> Rail = SNew(SVerticalBox);
		for (int32 i = 0; i < UE_ARRAY_COUNT(Tabs); ++i)
		{
			const int32 Index = i;
			TSharedRef<SClickable> Tab = SNew(SClickable)
				.Selected_Lambda([Pages, Index]() { return Pages->GetActiveWidgetIndex() == Index; })
				.OnClicked(FSimpleDelegate::CreateLambda([Pages, Index]()
				{
					ContactUIKit::PlayClick();
					Pages->SetActiveWidgetIndex(Index);
				}));
			Tab->SetContent(SNew(SBox).MinDesiredWidth(132.f).HeightOverride(38.f).Padding(FMargin(12, 0))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)[ Label(Tabs[i].Code, 11, Amber, true) ]
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ Label(Tabs[i].Name, 13, Ink, true) ]
				]);
			Rail->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[ Tab ];
		}

		TSharedRef<SHorizontalBox> Footer = SNew(SHorizontalBox);
		Footer->AddSlot().AutoWidth().Padding(0, 0, 10, 0)[ Button(TEXT("Save and go back"), [S, OnBack]() { S->ClampValues(); S->ApplySettings(false); S->SaveSettings(); if (OnBack) { OnBack(); } }, nullptr, 190.f) ];
		Footer->AddSlot().AutoWidth()[ Button(TEXT("Restore defaults"), [S]() { S->SetToDefaults(); S->ApplySettings(false); }, nullptr, 170.f) ];

		return ContactUIKit::FramePlate(
			SNew(SBox).MinDesiredWidth(820.f).MaxDesiredWidth(920.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Label(TEXT("SETTINGS"), 28, Ink, true) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(14, 0, 0, 4)[ Label(TEXT("CFG"), 12, Amber, true) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[ Label(TEXT("video · audio · controls · recording"), 13, Dim) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 14)[ SNew(SBox).WidthOverride(160.f)[ Rule(Amber, 2.f) ] ]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 22, 0)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("SECTION"), 10, Dim, true) ]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[ Rail ]
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 18, 0)
					[ SNew(SBox).WidthOverride(1.f)[ SNew(SBorder).BorderImage(ContactUIKit::White()).BorderBackgroundColor(FLinearColor(Amber.R, Amber.G, Amber.B, 0.35f)) ] ]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						SNew(SBox).MaxDesiredHeight(480.f)
						[
							SNew(SScrollBox)
							+ SScrollBox::Slot()[ Pages ]
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)[ Rule(FLinearColor(Amber.R, Amber.G, Amber.B, 0.25f), 1.f) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[ Footer ]
			],
			FMargin(28, 22));
	}
}

// =====================================================================================================================
// Menu level
// =====================================================================================================================

AContactMenuGameMode::AContactMenuGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AContactMenuController::StaticClass();
}

AContactMenuController::AContactMenuController()
{
	bShowMouseCursor = true;
	PrimaryActorTick.bCanEverTick = true;
}

void AContactMenuController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) { return; }
	UWorld* World = GetWorld();

	// The backdrop: the streamed wilderness seen from a slowly orbiting camera.
	int32 Seed = 20260612;
	for (TActorIterator<AContactTerrainStreamer> It(World); It; ++It) { Seed = It->Seed; It->BuildAround(FVector::ZeroVector, 160000.f, true); break; }
	auto Ground = [Seed](double X, double Y) { return ContactTerrain::HeightAt(Seed, X, Y); };
	OrbitCenter = FVector(0.0, 0.0, Ground(0.0, 0.0) + 150.0);
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// A little forward camp to look at: a truck, a helicopter, a wall and a flag.
	World->SpawnActor<AContactVehicle>(FVector(0, 0, Ground(0, 0) + 140.0), FRotator(0, 25, 0), P);
	AContactVehicle::SpawnVehicle(World, TEXT("utility-helicopter"), FVector(-1400, -1100, Ground(-1400, -1100)), FRotator(0, 60, 0));
	World->SpawnActor<AContactCloth>(FVector(-350, 650, Ground(-350, 650)), FRotator(0, 0, 0), P);
	OrbitCamera = World->SpawnActor<ACameraActor>(OrbitCenter + FVector(6000, 0, 500), FRotator::ZeroRotator, P);
	if (OrbitCamera) { OrbitCamera->GetCameraComponent()->SetFieldOfView(52.f); SetViewTarget(OrbitCamera); }

	FString PageArg, ReplayName;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactPlayReplay="), ReplayName) && !ReplayName.IsEmpty())
	{
		if (UContactReplaySubsystem* R = GetGameInstance()->GetSubsystem<UContactReplaySubsystem>()) { R->PlayReplay(ReplayName); return; }
	}
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactMenuPage="), PageArg))
	{
		if (PageArg.Equals(TEXT("settings"), ESearchCase::IgnoreCase)) { ShowPage(EMenuPage::Settings); }
		else if (PageArg.Equals(TEXT("join"), ESearchCase::IgnoreCase)) { ShowPage(EMenuPage::Join); }
		else if (PageArg.Equals(TEXT("replays"), ESearchCase::IgnoreCase)) { ShowPage(EMenuPage::Replays); }
		else { ShowPage(EMenuPage::Play); }
	}
	else { ShowMain(); }

	FInputModeUIOnly Mode; SetInputMode(Mode);
	FString ShotPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShot="), ShotPath))
	{
		float Delay = 8.f; FParse::Value(FCommandLine::Get(), TEXT("-ContactShotDelay="), Delay);
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [ShotPath]()
		{
			FScreenshotRequest::RequestScreenshot(ShotPath, true, false);
			if (FParse::Param(FCommandLine::Get(), TEXT("ContactShotQuit"))) { FTimerHandle Q; GWorld->GetTimerManager().SetTimer(Q, []() { FPlatformMisc::RequestExit(false); }, 3.f, false); }
		}), Delay, false);
	}
	if (UContactUserSettings* S = UContactUserSettings::Get()) { S->ApplyAudio(); }
}

void AContactMenuController::EndPlay(const EEndPlayReason::Type Reason)
{
	Clear();
	Super::EndPlay(Reason);
}

void AContactMenuController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!OrbitCamera) { return; }
	Angle += DeltaSeconds * 0.028f;
	// A slow, low pass around the camp, like footage walked past it: a little handheld sway on top.
	const double T = FPlatformTime::Seconds();
	const float R = 2500.f + 260.f * FMath::Sin(Angle * 2.1f);
	const FVector Pos = OrbitCenter + FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, 120.f + 70.f * FMath::Sin(Angle * 3.f)) + FVector(0.f, 0.f, 3.f * FMath::Sin(static_cast<float>(T) * 5.3f));
	const FRotator Aim = (OrbitCenter + FVector(0, 0, 60) - Pos).Rotation();
	OrbitCamera->SetActorLocationAndRotation(Pos, Aim + FRotator(0.6f * FMath::Sin(static_cast<float>(T) * 1.7f), 0.8f * FMath::Sin(static_cast<float>(T) * 1.1f), 0.f));
}

void AContactMenuController::Clear()
{
	if (Root.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(Root.ToSharedRef()); }
	Root.Reset();
	PageHolder.Reset();
}

void AContactMenuController::Travel(const FString& MapOptions)
{
	UGameplayStatics::OpenLevel(this, FName(*MapOptions.Left(MapOptions.Find(TEXT("?")) == INDEX_NONE ? MapOptions.Len() : MapOptions.Find(TEXT("?")))), true, MapOptions.Contains(TEXT("?")) ? MapOptions.Mid(MapOptions.Find(TEXT("?")) + 1) : FString());
}

void AContactMenuController::JoinAddress(const FString& Address)
{
	const UContactUserSettings* S = UContactUserSettings::Get();
	const FString Country = ContactFactions::Get(S ? S->Faction : 0).Id.ToString();
	if (!Address.IsEmpty()) { ClientTravel(Address + (Address.Contains(TEXT("?")) ? TEXT("") : *FString::Printf(TEXT("?Faction=%s"), *Country)), TRAVEL_Absolute); }
}

void AContactMenuController::PlayMap(const FString& MapPath, bool bMapVote)
{
	const UContactUserSettings* S = UContactUserSettings::Get();
	const FString Country = ContactFactions::Get(S ? S->Faction : 0).Id.ToString();
	FString Opts = FString::Printf(TEXT("?Faction=%s"), *Country);
	if (bHostNext) { Opts += TEXT("?listen"); }
	if (bMapVote) { Opts += TEXT("?MapVote"); }
	Travel(MapPath + Opts);
}

void AContactMenuController::HostMatch()
{
	const ContactMaps::FMapInfo* First = nullptr;
	for (const ContactMaps::FMapInfo& M : ContactMaps::Maps())
	{
		if (M.InRotation() && ContactMaps::GetLayout(M.Id).bMassive) { First = &M; break; }
	}
	if (!First) { for (const ContactMaps::FMapInfo& M : ContactMaps::Maps()) { if (M.InRotation()) { First = &M; break; } } }
	if (First) { bHostNext = true; PlayMap(First->Path, true); }
}

void AContactMenuController::PlayTraining()
{
	// Solo and offline whatever was chosen on the PLAY page: no listen server and no map vote.
	const UContactUserSettings* S = UContactUserSettings::Get();
	if (const ContactMaps::FMapInfo* M = ContactMaps::FindMap(TEXT("training")))
	{
		Travel(FString::Printf(TEXT("%s?Faction=%s"), M->Path, *ContactFactions::Get(S ? S->Faction : 0).Id.ToString()));
	}
}

void AContactMenuController::ShowSettings() { ShowPage(EMenuPage::Settings); }
void AContactMenuController::ShowMain() { ShowPage(EMenuPage::Play); }

namespace
{
	/** Kilometres between the two bases of a layout. */
	double BaseGapKm(FName Id)
	{
		const TArray<FTransform> A = ContactMaps::StartsFor(Id, 0), B = ContactMaps::StartsFor(Id, 1);
		return (A.Num() > 0 && B.Num() > 0) ? FVector::Dist2D(A[0].GetLocation(), B[0].GetLocation()) * 0.00001 : 0.0;
	}

	TSharedRef<SClickable> Chip(const FString& Text, FSimpleDelegate Click, TAttribute<bool> Selected, float MinWidth = 60.f)
	{
		TSharedRef<SClickable> C = SNew(SClickable).OnClicked(Click).Selected(Selected);
		C->SetContent(SNew(SBox).MinDesiredWidth(MinWidth).HeightOverride(34.f).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(14, 0))[ ContactUIKit::Label(Text, 14, ContactUIKit::Ink, true) ]);
		return C;
	}
}

void AContactMenuController::BuildShell()
{
	USE_KIT
	if (Root.IsValid()) { return; }
	TWeakObjectPtr<AContactMenuController> Self(this);

	auto Nav = [Self](const FString& Num, const FString& Text, const FString& Hint, TFunction<void(AContactMenuController*)> Act, TFunction<bool(const AContactMenuController*)> Active) -> TSharedRef<SWidget>
	{
		TSharedRef<SClickable> Item = SNew(SClickable)
			.Selected_Lambda([Self, Active]() { const AContactMenuController* C = Self.Get(); return C && Active && Active(C); })
			.OnClicked(FSimpleDelegate::CreateLambda([Self, Act]() { PlayClick(); if (AContactMenuController* C = Self.Get()) { Act(C); } }));
		TWeakPtr<SClickable> WI = Item;
		TSharedRef<SVerticalBox> Words = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[ Label(Text, 22, Ink, true) ];
		if (!Hint.IsEmpty()) { Words->AddSlot().AutoHeight()[ Label(Hint, 11, Dim) ]; }
		Item->SetContent(SNew(SBox).MinDesiredWidth(340.f)
			.Padding_Lambda([WI]() { const float H = WI.IsValid() ? WI.Pin()->GetHover() : 0.f; return FMargin(18.f + 16.f * H, 9.f, 12.f, 9.f); })
			[ SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)[ Label(Num, 12, Amber, true) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Words ] ]);
		return SNew(SBox).Padding(FMargin(0, 0, 0, 5))[ Item ];
	};
	auto IsPage = [](EMenuPage P) { return [P](const AContactMenuController* C) { return C->Page == P; }; };

	TSharedRef<SVerticalBox> Left = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[ SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[ Label(TEXT("CONTACT"), 74, Ink, true) ]
			+ SHorizontalBox::Slot().AutoWidth()[ Label(TEXT("!"), 74, Amber, true) ] ]
		+ SVerticalBox::Slot().AutoHeight().Padding(4, 0, 0, 0)[ Label(TEXT("LARGE-SCALE MILITARY SIMULATION"), 14, Dim) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[ Label(TEXT("Chest-camera. Hours-long fights. Human players only."), 12, Amber) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 22)[ SNew(SBox).WidthOverride(160.f)[ Rule(Amber, 3.f) ] ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("01"), TEXT("PLAY"), TEXT("host a match — vote the map, then deploy"), [](AContactMenuController* C) { C->ShowPage(EMenuPage::Play); }, IsPage(EMenuPage::Play)) ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("02"), TEXT("JOIN"), TEXT("connect to a hosted server"), [](AContactMenuController* C) { C->ShowPage(EMenuPage::Join); }, IsPage(EMenuPage::Join)) ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("03"), TEXT("REPLAYS"), TEXT("watch a recorded match"), [](AContactMenuController* C) { C->ShowPage(EMenuPage::Replays); }, IsPage(EMenuPage::Replays)) ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("04"), TEXT("TRAINING RANGE"), TEXT("solo and offline - every weapon, no enemies"), [](AContactMenuController* C) { C->PlayTraining(); }, [](const AContactMenuController*) { return false; }) ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("05"), TEXT("TEST RANGE"), TEXT("camera sandbox with unarmed non-combatant dummies"), [](AContactMenuController* C) { C->PlayMap(TEXT("/Game/Maps/L_Test"), false); }, [](const AContactMenuController*) { return false; }) ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("06"), TEXT("SETTINGS"), TEXT("video, audio, key bindings"), [](AContactMenuController* C) { C->ShowPage(EMenuPage::Settings); }, IsPage(EMenuPage::Settings)) ]
		+ SVerticalBox::Slot().AutoHeight()[ Nav(TEXT("07"), TEXT("QUIT"), TEXT(""), [](AContactMenuController* C) { C->ConsoleCommand(TEXT("quit")); }, [](const AContactMenuController*) { return false; }) ]
		+ SVerticalBox::Slot().FillHeight(1.f)[ SNew(SBox) ];

	PageHolder = SNew(SBox);
	Root = SNew(SOverlay)
		+ SOverlay::Slot()[ SNew(SViewfinder).Mode(TEXT("REC")).Caption(FString(TEXT("CONTACT  |  MAIN MENU  |  4K  30P"))) ]
		+ SOverlay::Slot().Padding(FMargin(74, 96, 40, 86))
		[ SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[ Left ]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(46, 0, 0, 0))[ PageHolder.ToSharedRef() ] ];
	if (FString(FCommandLine::Get()).Contains(TEXT("-ContactShot="))) { Root->SetVisibility(EVisibility::HitTestInvisible); }   // a scripted screenshot run ignores stray clicks
	if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10); }
}

void AContactMenuController::ShowPage(EMenuPage NewPage)
{
	BuildShell();
	Page = NewPage;
	TWeakObjectPtr<AContactMenuController> Self(this);
	TSharedRef<SWidget> Content = SNullWidget::NullWidget;
	switch (NewPage)
	{
	case EMenuPage::Play: Content = MakePlayPage(); break;
	case EMenuPage::Join: Content = MakeJoinPage(); break;
	case EMenuPage::Replays: Content = MakeReplaysPage(); break;
	case EMenuPage::Settings:
		Content = ContactUI::MakeSettingsPanel([Self]() { if (Self.IsValid()) { Self->ShowPage(EMenuPage::Play); } });
		break;
	}
	if (PageHolder.IsValid()) { PageHolder->SetContent(SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Center)[ Content ]); }
}

TSharedRef<SWidget> AContactMenuController::MakePlayPage()
{
	USE_KIT
	TWeakObjectPtr<AContactMenuController> Self(this);

	TSharedRef<SHorizontalBox> Flags = SNew(SHorizontalBox);
	for (int32 i = 0; i < ContactFactions::Count(); ++i)
	{
		Flags->AddSlot().AutoWidth().Padding(0, 0, 4, 0)
		[ Chip(ContactFactions::Get(i).Short, FSimpleDelegate::CreateLambda([i]() { PlayClick(); if (UContactUserSettings* S = UContactUserSettings::Get()) { S->Faction = i; S->SaveSettings(); } }),
			TAttribute<bool>::CreateLambda([i]() { const UContactUserSettings* S = UContactUserSettings::Get(); return S && ContactFactions::Sanitise(S->Faction) == i; }), 58.f) ];
	}

	TSharedRef<SHorizontalBox> MapCards = SNew(SHorizontalBox);
	int32 CardIdx = 0;
	for (const ContactMaps::FMapInfo& M : ContactMaps::Maps())
	{
		if (!M.InRotation()) { continue; }
		const FName Id = M.Id;
		const double Gap = BaseGapKm(Id);
		const FString Tag = ContactMaps::GetLayout(Id).bMassive
			? FString::Printf(TEXT("%.1f km"), Gap)
			: TEXT("SECTOR");
		TSharedRef<SWidget> Card = SNew(SBorder)
			.BorderImage(ContactUIKit::White())
			.BorderBackgroundColor(FLinearColor(0.24f, 0.29f, 0.32f, 0.55f))
			.Padding(FMargin(1.f))
			[
				SNew(SBorder)
				.BorderImage(ContactUIKit::White())
				.BorderBackgroundColor(FLinearColor(0.018f, 0.024f, 0.030f, 0.92f))
				.Padding(FMargin(10.f, 10.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBox).HeightOverride(140.f)
						[ SNew(SMapSketch).MapId(Id).Width(240.f).Height(140.f) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ Label(FString(M.Title).ToUpper(), 14, Ink, true) ]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Label(Tag, 10, Amber, true) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[ SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(M.Blurb)).Font(Font(11)).ColorAndOpacity(FSlateColor(Dim)) ]
				]
			];
		MapCards->AddSlot().FillWidth(1.f).Padding(CardIdx == 0 ? 0.f : 10.f, 0.f, 0.f, 0.f)[ Card ];
		++CardIdx;
	}

	return SNew(SBox).WidthOverride(920.f)
		[ FramePlate(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[ Label(TEXT("PLAY"), 34, Ink, true) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(14, 0, 0, 5)[ Label(TEXT("HOST OPERATION"), 12, Amber, true) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
			[ Label(TEXT("Enter a match. Players vote on the battlefield (>50% majority auto-picks), then pick role and loadout on the deploy screen."), 12, Dim) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 18, 0, 0)[ Heading(TEXT("Your country")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[ Flags ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[ SNew(STextBlock).Font(Font(12)).ColorAndOpacity(FSlateColor(Dim)).Text_Lambda([]()
				{
					const UContactUserSettings* S = UContactUserSettings::Get();
					const FContactFaction& F = ContactFactions::Get(S ? S->Faction : 0);
					return FText::FromString(FString::Printf(TEXT("%s — you start at the %s end of the map"), F.Name, F.Side == 0 ? TEXT("west") : TEXT("east")));
				}) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 0)[ Heading(TEXT("Maps in the rotation")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[ MapCards ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)[ Rule(FLinearColor(Amber.R, Amber.G, Amber.B, 0.28f), 1.f) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[ BigButton(TEXT("Host match  >"), [Self]() { if (AContactMenuController* C = Self.Get()) { C->HostMatch(); } }, 260.f) ]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(22, 0, 0, 0)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("40,000 TICKETS  ·  >50% MAJORITY AUTO-PICK  ·  NO BOTS"), 11, Amber, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
					[ Label(TEXT("Or use Join to connect to someone already hosting."), 11, Dim) ]
				]
			]
		, FMargin(30, 24)) ];
}

TSharedRef<SWidget> AContactMenuController::MakeJoinPage()
{
	USE_KIT
	TWeakObjectPtr<AContactMenuController> Self(this);
	return SNew(SBox).WidthOverride(640.f)
		[ Plate(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("JOIN GAME"), 34, Ink, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)[ Label(TEXT("Connect to a server somebody is hosting: its address and port."), 13, Dim) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 22, 0, 0)[ Heading(TEXT("Server address")) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
			[ SNew(SBox).HeightOverride(44.f)[ SNew(SEditableTextBox).Text(FText::FromString(JoinText)).Font(Font(18)).OnTextChanged_Lambda([Self](const FText& T) { if (AContactMenuController* C = Self.Get()) { C->JoinText = T.ToString(); } }) ] ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[ Label(TEXT("e.g. 192.168.0.20:7777. You join as the country picked on Play. Map vote and deploy happen in the match."), 12, Dim) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 22, 0, 0)[ BigButton(TEXT("Join  >"), [Self]() { if (AContactMenuController* C = Self.Get()) { C->JoinAddress(C->JoinText); } }, 220.f) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 18, 0, 0)[ Label(TEXT("To host instead: use Play. Nobody is added to fill empty places — there are no bots."), 12, Dim) ], FMargin(30, 24)) ];
}

TSharedRef<SWidget> AContactMenuController::MakeReplaysPage()
{
	USE_KIT
	TWeakObjectPtr<AContactMenuController> Self(this);
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	const TArray<UContactReplaySubsystem::FReplayInfo> Replays = UContactReplaySubsystem::ListReplays();
	if (Replays.Num() == 0)
	{
		List->AddSlot().AutoHeight().Padding(0, 14, 0, 0)
		[ SNew(STextBlock).AutoWrapText(true).Font(Font(14)).ColorAndOpacity(FSlateColor(Dim))
			.Text(FText::FromString(TEXT("No replays yet. In a match, press Esc and choose Record replay (the host or a single player records it); or start the game with -ContactRecordReplay=<name>. Stop it from the same menu."))) ];
	}
	for (const UContactReplaySubsystem::FReplayInfo& R : Replays)
	{
		const FString Name = R.Name;
		TSharedRef<SClickable> Row = SNew(SClickable).OnClicked(FSimpleDelegate::CreateLambda([Self, Name]()
		{
			PlayClick();
			if (AContactMenuController* C = Self.Get()) { if (UContactReplaySubsystem* S = C->GetGameInstance()->GetSubsystem<UContactReplaySubsystem>()) { S->PlayReplay(Name); } }
		}));
		Row->SetContent(SNew(SBox).Padding(FMargin(18, 10, 12, 10))
			[ SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ Label(Name, 17, Ink, true) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 22, 0)[ Label(FString::Printf(TEXT("%s   %.1f MB"), *R.Time.ToString(TEXT("%Y-%m-%d  %H:%M")), static_cast<double>(R.SizeBytes) / (1024.0 * 1024.0)), 12, Dim) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Label(TEXT("WATCH  >"), 14, Amber, true) ] ]);
		TSharedRef<SClickable> Del = SNew(SClickable).OnClicked(FSimpleDelegate::CreateLambda([Self, Name]()
		{
			PlayClick();
			if (UContactReplaySubsystem::DeleteReplay(Name)) { if (AContactMenuController* C = Self.Get()) { C->ShowPage(EMenuPage::Replays); } }
		}));
		Del->SetContent(SNew(SBox).WidthOverride(46.f).VAlign(VAlign_Center).HAlign(HAlign_Center)[ Label(TEXT("DEL"), 12, Red, true) ]);
		List->AddSlot().AutoHeight().Padding(0, 6, 0, 0)
		[ SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.f)[ Row ] + SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)[ Del ] ];
	}
	return SNew(SBox).WidthOverride(760.f).MaxDesiredHeight(720.f)
		[ Plate(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("REPLAYS"), 34, Ink, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 8)[ Label(TEXT("Recorded matches: scrub, change speed, follow anybody or fly free. A replay holds what the server replicated."), 13, Dim) ]
			+ SVerticalBox::Slot().FillHeight(1.f)[ SNew(SScrollBox) + SScrollBox::Slot()[ List ] ], FMargin(30, 24)) ];
}


// =====================================================================================================================
// Pause overlay
// =====================================================================================================================

namespace ContactUI
{
	bool IsPauseOpen() { return GPauseWidget.IsValid(); }

	void ClosePause(APlayerController* PC)
	{
		if (GPauseWidget.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GPauseWidget.ToSharedRef()); }
		GPauseWidget.Reset(); GPauseRoot.Reset();
		if (PC)
		{
			PC->SetIgnoreLookInput(false); PC->SetIgnoreMoveInput(false);
			PC->bShowMouseCursor = false;
			FInputModeGameOnly Mode; PC->SetInputMode(Mode);
		}
	}

	static void BuildPause(APlayerController* PC);

	static void ShowPauseMain(APlayerController* PC)
	{
		TWeakObjectPtr<APlayerController> W(PC);
		TSharedRef<SVerticalBox> Col = SNew(SVerticalBox);
		auto Add = [&Col](TSharedRef<SWidget> Wd, float Top = 0.f) { Col->AddSlot().AutoHeight().Padding(0, Top, 0, 0)[ Wd ]; };
		Add(Label(TEXT("PAUSED"), 34, Ink, true));
		Add(Label(TEXT("The match keeps running: other players are not paused."), 13, Dim));
		Add(Button(TEXT("Resume"), [W]() { ClosePause(W.Get()); }, nullptr, 320.f), 22);
		Add(Button(TEXT("Settings"), [W]()
		{
			if (!GPauseRoot.IsValid()) { return; }
			TSharedPtr<SBorder> Holder = StaticCastSharedPtr<SBorder>(GPauseRoot);
			Holder->SetContent(MakeSettingsPanel([W]() { if (APlayerController* P = W.Get()) { ClosePause(P); TogglePause(P); } }));
		}, nullptr, 320.f), 8);
		Add(Button(TEXT("Start / stop video recording (F9)"), [W]()
		{
			if (APlayerController* P = W.Get())
			{
				if (UContactVideoRecorder* Rec = UContactVideoRecorder::Get(P->GetWorld())) { if (Rec->IsRecording()) { Rec->Stop(); } else { UContactUserSettings* S = UContactUserSettings::Get(); Rec->Start(FString(), S ? S->RecordingFps : 30, S ? S->RecordingJpegQuality : 85); } }
				ClosePause(P);
			}
		}, nullptr, 320.f), 8);
		Add(Button(TEXT("Loadout and squad (L)"), [W]() { if (APlayerController* P = W.Get()) { ClosePause(P); ToggleDeploy(P); } }, nullptr, 320.f), 8);
		{
			UContactReplaySubsystem* Rep = (PC && PC->GetGameInstance()) ? PC->GetGameInstance()->GetSubsystem<UContactReplaySubsystem>() : nullptr;
			const bool bRecordingReplay = Rep && Rep->IsRecording();
			const bool bClient = PC && PC->GetNetMode() == NM_Client;
			Add(Button(bRecordingReplay ? TEXT("Stop replay recording") : (bClient ? TEXT("Replay recording (the server records)") : TEXT("Record a replay of this match")), [W]()
			{
				APlayerController* P = W.Get();
				UContactReplaySubsystem* R = (P && P->GetGameInstance()) ? P->GetGameInstance()->GetSubsystem<UContactReplaySubsystem>() : nullptr;
				if (!R || P->GetNetMode() == NM_Client) { return; }
				if (R->IsRecording()) { R->StopRecording(); }
				else { R->StartRecording(FDateTime::Now().ToString(TEXT("Match_%Y%m%d_%H%M%S"))); }
				ClosePause(P);
			}, nullptr, 320.f), 8);
		}
		Add(Button(TEXT("Leave to main menu"), [W]() { if (APlayerController* P = W.Get()) { ClosePause(P); P->ClientTravel(TEXT("/Game/Maps/L_MainMenu"), TRAVEL_Absolute); } }, nullptr, 320.f), 22);
		Add(Button(TEXT("Quit game"), [W]() { if (APlayerController* P = W.Get()) { P->ConsoleCommand(TEXT("quit")); } }, nullptr, 320.f), 8);
		if (GPauseRoot.IsValid()) { StaticCastSharedPtr<SBorder>(GPauseRoot)->SetContent(SNew(SBox).MinDesiredWidth(380.f)[ Col ]); }
	}

	static void BuildPause(APlayerController* PC)
	{
		TSharedRef<SBorder> Holder = SNew(SBorder).BorderImage(PanelBrush()).Padding(FMargin(40, 34));
		GPauseRoot = Holder;
		GPauseWidget = SNew(SBorder).BorderImage(DimBrush()).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Holder ];
		ShowPauseMain(PC);
		if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->AddViewportWidgetContent(GPauseWidget.ToSharedRef(), 100); }
		PC->SetIgnoreLookInput(true);
		PC->bShowMouseCursor = true;
		FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}

	void TogglePause(APlayerController* PC)
	{
		if (!PC || !PC->IsLocalController()) { return; }
		if (IsPauseOpen()) { ClosePause(PC); } else { BuildPause(PC); }
	}
}


namespace ContactUI
{
	namespace
	{
		TSharedPtr<SWidget> GHudWidget;
		TWeakObjectPtr<APlayerController> GHudOwner;
		TSharedPtr<SWidget> GVehicleMenu;
		TWeakObjectPtr<APlayerController> GVehicleMenuOwner;
		TWeakObjectPtr<::AContactVehicle> GVehicleMenuTarget;
	}

	void HideHud()
	{
		if (GHudWidget.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GHudWidget.ToSharedRef()); }
		GHudWidget.Reset();
		GHudOwner.Reset();
	}

	void ShowHud(APlayerController* PC)
	{
		if (!PC || !GEngine || !GEngine->GameViewport || GHudWidget.IsValid()) { return; }
		GHudOwner = PC;
		// There is no text on the screen at all: no ammunition counter, no reticle. The rounds left are printed on the magazine itself (a world-space
		// label that only shows while you inspect the rifle), and aiming is done through the rifle's own sights.
		// Optional damage/suppression flash (Settings > Controls > Hit feedback), plus treat/objective/build overlays.
		TSharedRef<SOverlay> Root = SNew(SOverlay).Visibility(EVisibility::HitTestInvisible)
			+ SOverlay::Slot()[ SNew(SHitFeedback).Owner(PC) ]
			+ SOverlay::Slot()[ SNew(SObjectiveHud) ]
			+ SOverlay::Slot()[ SNew(STreatHud) ]
			+ SOverlay::Slot()[ SNew(SBuildHud) ];
		GHudWidget = Root;
		GEngine->GameViewport->AddViewportWidgetContent(Root, 5);
	}

	bool IsVehicleMenuOpen() { return GVehicleMenu.IsValid(); }

	void CloseVehicleMenu(APlayerController* PC)
	{
		if (GVehicleMenu.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GVehicleMenu.ToSharedRef()); }
		GVehicleMenu.Reset();
		GVehicleMenuOwner.Reset();
		GVehicleMenuTarget.Reset();
		if (PC) { PC->SetInputMode(FInputModeGameOnly()); PC->bShowMouseCursor = false; }
	}

	void OpenVehicleMenu(APlayerController* PC, ::AContactVehicle* Vehicle)
	{
		if (!PC || !PC->IsLocalController() || !Vehicle || !GEngine || !GEngine->GameViewport) { return; }
		CloseVehicleMenu(PC);
		if (IsPauseOpen()) { return; }
		GVehicleMenuOwner = PC;
		GVehicleMenuTarget = Vehicle;
		TWeakObjectPtr<APlayerController> WPC = PC;
		TWeakObjectPtr<::AContactVehicle> WV = Vehicle;
		auto Do = [WPC, WV](auto Fn)
		{
			return [WPC, WV, Fn]()
			{
				APlayerController* P = WPC.Get();
				::AContactVehicle* V = WV.Get();
				if (!P || !V) { return; }
				Fn(P, V);
				CloseVehicleMenu(P);
			};
		};
		USE_KIT
		auto VehicleTitle = [WV]() -> FString
		{
			const ::AContactVehicle* V = WV.Get();
			if (!V) { return TEXT("VEHICLE"); }
			if (const ContactVehicles::FSpec* Spec = ContactVehicles::Find(V->VehicleSlug))
			{
				const FString Name = Spec->Label && *Spec->Label ? FString(Spec->Label) : V->VehicleSlug;
				return Name.ToUpper();
			}
			return V->VehicleSlug.ToUpper();
		};
		auto KindTag = [WV]() -> FString
		{
			const ::AContactVehicle* V = WV.Get();
			if (!V) { return TEXT("UNIT"); }
			if (const ContactVehicles::FSpec* Spec = ContactVehicles::Find(V->VehicleSlug))
			{
				switch (Spec->Kind)
				{
				case ContactVehicles::EKind::Helicopter: return TEXT("HELICOPTER");
				case ContactVehicles::EKind::Aircraft: return TEXT("AIRCRAFT");
				case ContactVehicles::EKind::Tracked: return TEXT("ARMOUR");
				default: return TEXT("VEHICLE");
				}
			}
			return TEXT("VEHICLE");
		};

		TSharedRef<SWidget> StatusStrip =
			SNew(SBorder).BorderImage(ContactUIKit::White()).BorderBackgroundColor(FLinearColor(0.04f, 0.05f, 0.045f, 0.92f)).Padding(FMargin(12, 8))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("BUILD"), 10, Dim, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
					[ LiveLabel([WV]()
					{
						const ::AContactVehicle* V = WV.Get();
						return V ? FString::Printf(TEXT("%d"), V->GetBuildCargo()) : TEXT("-");
					}, 18, Ink, true) ]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(10, 0)
				[ SNew(SBox).WidthOverride(1.f).HeightOverride(36.f)[ SNew(SBorder).BorderImage(ContactUIKit::White()).BorderBackgroundColor(FLinearColor(Amber.R, Amber.G, Amber.B, 0.35f)) ] ]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[ Label(TEXT("AMMO"), 10, Dim, true) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
					[ LiveLabel([WV]()
					{
						const ::AContactVehicle* V = WV.Get();
						return V ? FString::Printf(TEXT("%d"), V->GetAmmoCargo()) : TEXT("-");
					}, 18, Ink, true) ]
				]
			];

		TSharedRef<SVerticalBox> List = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Label(TEXT("VEHICLE"), 11, Amber, true) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
				[ LiveLabel(KindTag, 11, Dim, true) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
			[ LiveLabel(VehicleTitle, 22, ContactUIKit::Ink, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[ StatusStrip ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
			[ BigButton(TEXT("Get in"), Do([](APlayerController* P, ::AContactVehicle* V)
			{
				if (AContactPlayerController* C = Cast<AContactPlayerController>(P)) { C->ServerEnterVehicle(V); }
			}), 300.f, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 5, 0)
				[ BigButton(TEXT("Take Build"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestTakeBuild(V); } }
				}), 0.f, false) ]
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(5, 0, 0, 0)
				[ BigButton(TEXT("Take Ammo"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestTakeAmmo(V); } }
				}), 0.f, false) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
			[ Label(TEXT("LOGISTICS"), 11, Amber, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
			[ LiveLabel([WV]()
			{
				const ::AContactVehicle* V = WV.Get();
				return V ? FString::Printf(TEXT("Fuel cargo %d   Medical %d   Parts %d   Tank %.0f%%"), V->FuelCargo, V->MedicalCargo, V->GetBuildCargo(), V->GetFuel()) : TEXT("-");
			}, 13, Ink, false) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[ BigButton(TEXT("Load Ammo"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::LoadAmmo); } }
				}), 0.f, false) ]
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4, 0, 4, 0)
				[ BigButton(TEXT("Load Fuel"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::LoadFuel); } }
				}), 0.f, false) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[ BigButton(TEXT("Load Medical"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::LoadMedical); } }
				}), 0.f, false) ]
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4, 0, 4, 0)
				[ BigButton(TEXT("Load Parts"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::LoadParts); } }
				}), 0.f, false) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
			[ BigButton(TEXT("Unload Supplies at Forward Base"), Do([](APlayerController* P, ::AContactVehicle* V)
			{
				if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::UnloadToForward); } }
			}), 0.f, false) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[ BigButton(TEXT("Refuel"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::Refuel); } }
				}), 0.f, false) ]
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4, 0, 4, 0)
				[ BigButton(TEXT("Repair"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::Repair); } }
				}), 0.f, false) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[ BigButton(TEXT("Take Medical"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::TakeMedical); } }
				}), 0.f, false) ]
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4, 0, 4, 0)
				[ BigButton(TEXT("Take Parts"), Do([](APlayerController* P, ::AContactVehicle* V)
				{
					if (AContactSoldier* S = Cast<AContactSoldier>(P->GetPawn())) { if (S->Build) { S->Build->RequestSupplyAction(V, EContactSupplyAction::TakeParts); } }
				}), 0.f, false) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0).HAlign(HAlign_Center)
			[ GhostButton(TEXT("Cancel"), [WPC]() { if (APlayerController* P = WPC.Get()) { CloseVehicleMenu(P); } }, 140.f) ];

		TSharedRef<SWidget> Panel = FramePlate(SNew(SBox).WidthOverride(360.f)[ List ], FMargin(24, 18));
		TSharedRef<SOverlay> Overlay = SNew(SOverlay)
			+ SOverlay::Slot()[ SNew(SBorder).BorderImage(DimBrush()).OnMouseButtonDown_Lambda([WPC](const FGeometry&, const FPointerEvent&) { if (APlayerController* P = WPC.Get()) { CloseVehicleMenu(P); } return FReply::Handled(); }) ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[ Panel ];
		GVehicleMenu = Overlay;
		GEngine->GameViewport->AddViewportWidgetContent(Overlay, 50);
		PC->SetInputMode(FInputModeUIOnly());
		PC->bShowMouseCursor = true;
	}
}



