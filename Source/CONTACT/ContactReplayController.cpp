// CONTACT - CoreGame: the replay viewer (see the header).

#include "ContactReplayController.h"
#include "ContactUIKit.h"
#include "ContactSoldier.h"
#include "ContactVehicle.h"
#include "ContactUserSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace ContactUIKit;

namespace
{
	FString Clock(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::RoundToInt(Seconds));
		return FString::Printf(TEXT("%02d:%02d"), S / 60, S % 60);
	}
}

AContactReplayController::AContactReplayController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShowMouseCursor = true;
}

UDemoNetDriver* AContactReplayController::Driver() const { return GetWorld() ? GetWorld()->GetDemoNetDriver() : nullptr; }
float AContactReplayController::GetTime() const { const UDemoNetDriver* D = Driver(); return D ? D->GetDemoCurrentTime() : 0.f; }
float AContactReplayController::GetTotal() const { const UDemoNetDriver* D = Driver(); return D ? D->GetDemoTotalTime() : 0.f; }

void AContactReplayController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	InitViewer();
}

void AContactReplayController::InitViewer()
{
	if (bViewerReady || !GetWorld()) { return; }
	bViewerReady = true;
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Cam = GetWorld()->SpawnActor<ACameraActor>(FVector(0, 0, 3000), FRotator::ZeroRotator, P);
	if (Cam) { Cam->GetCameraComponent()->SetFieldOfView(70.f); SetViewTarget(Cam); }
	FreeLocation = Cam ? Cam->GetActorLocation() : FVector::ZeroVector;
	BuildUi();
	FInputModeGameAndUI Mode; Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); Mode.SetHideCursorDuringCapture(false);
	SetInputMode(Mode);
	bShowMouseCursor = true;

	// A scripted screenshot run (-ContactShot=<file> [-ContactShotDelay=s] [-ContactShotQuit]) works here the same way it does in a match.
	FString ShotPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("-ContactShot="), ShotPath))
	{
		float Delay = 8.f; FParse::Value(FCommandLine::Get(), TEXT("-ContactShotDelay="), Delay);
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, ShotPath]()
		{
			FScreenshotRequest::RequestScreenshot(ShotPath, true, false);
			if (FParse::Param(FCommandLine::Get(), TEXT("ContactShotQuit"))) { FTimerHandle Q; GetWorldTimerManager().SetTimer(Q, []() { FPlatformMisc::RequestExit(false); }, 3.f, false); }
		}), Delay, false);
	}
}

void AContactReplayController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Root.IsValid() && GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(Root.ToSharedRef()); }
	Root.Reset();
	if (AWorldSettings* WS = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr) { WS->DemoPlayTimeDilation = 1.f; }
	Super::EndPlay(Reason);
}

// ---------------------------------------------------------------------------------------------------------------------------------- controls

void AContactReplayController::SeekTo(float Seconds)
{
	UDemoNetDriver* D = Driver();
	if (!D || D->IsLoadingCheckpoint()) { return; }
	D->GotoTimeInSeconds(FMath::Clamp(Seconds, 0.f, FMath::Max(0.f, D->GetDemoTotalTime() - 0.25f)));
}

void AContactReplayController::SeekBy(float Seconds) { SeekTo(GetTime() + Seconds); }

void AContactReplayController::SetSpeed(float NewSpeed) { Speed = FMath::Clamp(NewSpeed, 0.1f, 8.f); bPaused = false; }
void AContactReplayController::TogglePaused() { bPaused = !bPaused; }

void AContactReplayController::ToggleFreeCamera()
{
	bFree = !bFree;
	if (bFree && Cam) { FreeLocation = Cam->GetActorLocation(); const FRotator R = Cam->GetActorRotation(); Yaw = R.Yaw; Pitch = R.Pitch; }
}

void AContactReplayController::CycleTarget(int32 Direction)
{
	GatherTargets();
	if (Targets.Num() == 0) { return; }
	TargetIndex = (TargetIndex + Direction + Targets.Num() * 4) % Targets.Num();
	bFree = false;
}

void AContactReplayController::ExitToMenu()
{
	ClientTravel(TEXT("/Game/Maps/L_MainMenu"), TRAVEL_Absolute);
}

void AContactReplayController::GatherTargets()
{
	Targets.Reset();
	UWorld* World = GetWorld();
	if (!World) { return; }
	for (TActorIterator<AContactSoldier> It(World); It; ++It) { Targets.Add(*It); }
	for (TActorIterator<AContactVehicle> It(World); It; ++It) { Targets.Add(*It); }
	if (Targets.Num() > 0) { TargetIndex = FMath::Clamp(TargetIndex, 0, Targets.Num() - 1); }
}

FString AContactReplayController::DescribeTarget() const
{
	if (bFree) { return TEXT("FREE CAMERA"); }
	if (!Targets.IsValidIndex(TargetIndex) || !Targets[TargetIndex]) { return TEXT("NO ONE TO FOLLOW YET"); }
	const AActor* T = Targets[TargetIndex];
	if (const AContactSoldier* S = Cast<AContactSoldier>(T))
	{
		const APlayerState* PS = S->GetPlayerState();
		return FString::Printf(TEXT("%s%s"), PS ? *PS->GetPlayerName().ToUpper() : TEXT("SOLDIER"), S->IsIncapacitated() ? TEXT("  (down)") : TEXT(""));
	}
	if (const AContactVehicle* V = Cast<AContactVehicle>(T)) { return FString::Printf(TEXT("VEHICLE  %s  (%d aboard)"), *V->VehicleSlug.ToUpper(), V->GetOccupantCount()); }
	return T->GetName();
}

// ---------------------------------------------------------------------------------------------------------------------------------- per frame

void AContactReplayController::PlayerTick(float Dt)
{
	Super::PlayerTick(Dt);
	if (!bViewerReady) { return; }
	UWorld* World = GetWorld();
	// Hold at the very end instead of letting the engine throw the viewer back to the menu: scrub back, or press Exit.
	if (!bPaused && GetTotal() > 1.f && GetTime() >= GetTotal() - 0.4f) { bPaused = true; }
	if (AWorldSettings* WS = World ? World->GetWorldSettings() : nullptr) { WS->DemoPlayTimeDilation = bPaused ? 0.0001f : Speed; }

	if (WasInputKeyJustPressed(EKeys::SpaceBar)) { TogglePaused(); }
	const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	if (WasInputKeyJustPressed(EKeys::Right)) { SeekBy(bShift ? 30.f : 5.f); }
	if (WasInputKeyJustPressed(EKeys::Left)) { SeekBy(bShift ? -30.f : -5.f); }
	if (WasInputKeyJustPressed(EKeys::RightBracket)) { SetSpeed(Speed * 2.f); }
	if (WasInputKeyJustPressed(EKeys::LeftBracket)) { SetSpeed(Speed * 0.5f); }
	if (WasInputKeyJustPressed(EKeys::Tab)) { CycleTarget(bShift ? -1 : 1); }
	if (WasInputKeyJustPressed(EKeys::F)) { ToggleFreeCamera(); }
	if (WasInputKeyJustPressed(EKeys::Escape)) { ExitToMenu(); return; }

	// Look: hold the right mouse button.
	if (IsInputKeyDown(EKeys::RightMouseButton))
	{
		float Dx = 0.f, Dy = 0.f; GetInputMouseDelta(Dx, Dy);
		const UContactUserSettings* S = UContactUserSettings::Get();
		const float Sens = 0.12f * (S ? S->MouseSensitivity : 1.f);
		Yaw += Dx * Sens; Pitch = FMath::Clamp(Pitch + Dy * Sens, -85.f, 85.f);
	}
	if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Dist = FMath::Max(120.f, Dist * 0.85f); }
	if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Dist = FMath::Min(4000.f, Dist * 1.18f); }

	if (Targets.Num() == 0 || !Targets.IsValidIndex(TargetIndex) || !Targets[TargetIndex]) { GatherTargets(); }
	PlaceCamera(Dt);
}

void AContactReplayController::PlaceCamera(float Dt)
{
	if (!Cam) { return; }
	if (bFree)
	{
		const FRotator Look(Pitch, Yaw, 0.f);
		const FVector Fwd = Look.Vector(), Right = FRotationMatrix(Look).GetScaledAxis(EAxis::Y);
		FVector Move = FVector::ZeroVector;
		if (IsInputKeyDown(EKeys::W)) { Move += Fwd; }
		if (IsInputKeyDown(EKeys::S)) { Move -= Fwd; }
		if (IsInputKeyDown(EKeys::D)) { Move += Right; }
		if (IsInputKeyDown(EKeys::A)) { Move -= Right; }
		if (IsInputKeyDown(EKeys::E)) { Move += FVector::UpVector; }
		if (IsInputKeyDown(EKeys::Q)) { Move -= FVector::UpVector; }
		const float Rate = IsInputKeyDown(EKeys::LeftShift) ? 6000.f : (IsInputKeyDown(EKeys::LeftControl) ? 300.f : 1500.f);   // cm/s: 60 m/s, 3 m/s, 15 m/s
		// Free flying keeps its own clock: pausing the replay does not freeze the camera.
		FreeLocation += Move.GetSafeNormal() * Rate * FApp::GetDeltaTime();
		Cam->SetActorLocationAndRotation(FreeLocation, Look);
		return;
	}
	if (!Targets.IsValidIndex(TargetIndex) || !Targets[TargetIndex]) { return; }
	const AActor* T = Targets[TargetIndex];
	const FVector Pivot = T->GetActorLocation() + FVector(0, 0, 150.f);
	const FRotator Look(Pitch, Yaw, 0.f);
	FVector Pos = Pivot - Look.Vector() * Dist;
	// Do not put the lens inside the hill the soldier is walking over.
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(ReplayCam), false, T);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Pivot, Pos, ECC_Visibility, Q)) { Pos = Hit.Location + Hit.Normal * 25.f; }
	Cam->SetActorLocationAndRotation(Pos, (Pivot - Pos).Rotation());
}

// ---------------------------------------------------------------------------------------------------------------------------------- the bar

void AContactReplayController::BuildUi()
{
	if (!GEngine || !GEngine->GameViewport) { return; }
	TWeakObjectPtr<AContactReplayController> W(this);
	auto Do = [W](TFunction<void(AContactReplayController*)> F) { return FSimpleDelegate::CreateLambda([W, F]() { if (AContactReplayController* C = W.Get()) { PlayClick(); F(C); } }); };

	auto Small = [&](const FString& Text, FSimpleDelegate Click, TFunction<bool()> Selected = nullptr) -> TSharedRef<SWidget>
	{
		TSharedRef<SClickable> B = SNew(SClickable).OnClicked(Click).Selected_Lambda([Selected]() { return Selected && Selected(); });
		B->SetContent(SNew(SBox).MinDesiredWidth(54.f).HeightOverride(34.f).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(12, 0))[ Label(Text, 14, Ink, true) ]);
		return B;
	};
	auto SpeedBtn = [&](float S) { return Small(FString::Printf(TEXT("%gx"), S), Do([S](AContactReplayController* C) { C->SetSpeed(S); }), [W, S]() { const AContactReplayController* C = W.Get(); return C && !C->IsPausedNow() && FMath::IsNearlyEqual(C->GetSpeed(), S); }); };

	TSharedRef<SWidget> Timeline = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[ SNew(SBox).WidthOverride(58.f)[ LiveLabel([W]() { const AContactReplayController* C = W.Get(); return C ? Clock(C->GetTime()) : FString(); }, 15, Amber, true) ] ]
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
		[
			SNew(SSlider)
			.Value_Lambda([W]() { const AContactReplayController* C = W.Get(); if (!C) { return 0.f; } return C->bScrubbing ? C->ScrubFraction : (C->GetTotal() > 0.f ? C->GetTime() / C->GetTotal() : 0.f); })
			.OnMouseCaptureBegin_Lambda([W]() { if (AContactReplayController* C = W.Get()) { C->bScrubbing = true; C->ScrubFraction = C->GetTotal() > 0.f ? C->GetTime() / C->GetTotal() : 0.f; } })
			.OnValueChanged_Lambda([W](float V) { if (AContactReplayController* C = W.Get()) { C->ScrubFraction = V; } })
			.OnMouseCaptureEnd_Lambda([W]() { if (AContactReplayController* C = W.Get()) { C->SeekTo(C->ScrubFraction * C->GetTotal()); C->bScrubbing = false; } })
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)[ SNew(SBox).WidthOverride(58.f)[ LiveLabel([W]() { const AContactReplayController* C = W.Get(); return C ? Clock(C->GetTotal()) : FString(); }, 15, Dim, true) ] ];

	TSharedRef<SWidget> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ Small(TEXT("-10s"), Do([](AContactReplayController* C) { C->SeekBy(-10.f); })) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ Small(TEXT("PLAY / PAUSE"), Do([](AContactReplayController* C) { C->TogglePaused(); }), [W]() { const AContactReplayController* C = W.Get(); return C && C->IsPausedNow(); }) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 18, 0)[ Small(TEXT("+10s"), Do([](AContactReplayController* C) { C->SeekBy(10.f); })) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ SpeedBtn(0.25f) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ SpeedBtn(0.5f) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ SpeedBtn(1.f) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ SpeedBtn(2.f) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 18, 0)[ SpeedBtn(4.f) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ Small(TEXT("< PREV"), Do([](AContactReplayController* C) { C->CycleTarget(-1); })) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[ Small(TEXT("NEXT >"), Do([](AContactReplayController* C) { C->CycleTarget(1); })) ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 18, 0)[ Small(TEXT("FREE CAMERA"), Do([](AContactReplayController* C) { C->ToggleFreeCamera(); }), [W]() { const AContactReplayController* C = W.Get(); return C && C->IsFree(); }) ]
		+ SHorizontalBox::Slot().FillWidth(1.f)[ SNew(SBox) ]
		+ SHorizontalBox::Slot().AutoWidth()[ Small(TEXT("EXIT"), Do([](AContactReplayController* C) { C->ExitToMenu(); })) ];

	TSharedRef<SOverlay> Over = SNew(SOverlay)
		+ SOverlay::Slot()[ SNew(SViewfinder).Mode(TEXT("PLAY")).Seconds_Lambda([W]() { const AContactReplayController* C = W.Get(); return C ? static_cast<double>(C->GetTime()) : 0.0; })
			.Caption_Lambda([W]() { const AContactReplayController* C = W.Get(); return C ? FString::Printf(TEXT("REPLAY  |  %s"), *C->DescribeTarget()) : FString(); }) ]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 78, 0, 0)
		[ SNew(SBox).Visibility(EVisibility::HitTestInvisible)[ LiveLabel([W]() { const AContactReplayController* C = W.Get(); return C ? C->DescribeTarget() : FString(); }, 22, Ink, true) ] ]
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(60, 0, 60, 62)
		[
			Plate(SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Timeline ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[ Buttons ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[ Label(TEXT("Space pause   Left / Right seek 5 s (Shift 30 s)   [ ] speed   Tab next   F free camera (WASD, Q E, Shift fast)   hold right mouse to look   wheel zoom   Esc exit"), 11, Dim) ],
				FMargin(18, 12))
		];
	Root = Over;
	GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
}
