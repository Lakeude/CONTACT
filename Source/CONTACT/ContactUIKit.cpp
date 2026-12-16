// CONTACT - CoreGame: shared Slate look (see ContactUIKit.h).

#include "ContactUIKit.h"
#include "ContactAudio.h"
#include "ContactMapScenery.h"
#include "ContactVehicleSpec.h"
#include "ContactVehicle.h"
#include "ContactFlight.h"
#include "ContactUserSettings.h"
#include "ContactFeedback.h"
#include "ContactObjectives.h"
#include "ContactSoldier.h"
#include "ContactTreat.h"
#include "ContactBuild.h"
#include "ContactHandling.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace ContactUIKit
{
	const FLinearColor Ink(0.93f, 0.94f, 0.92f), Dim(0.56f, 0.59f, 0.58f), Amber(1.00f, 0.60f, 0.10f), AmberDeep(0.62f, 0.34f, 0.04f),
		Olive(0.42f, 0.52f, 0.26f), Red(0.95f, 0.18f, 0.14f), Green(0.35f, 0.85f, 0.45f), Blue(0.35f, 0.62f, 0.95f), GlassTint(0.012f, 0.016f, 0.02f, 0.80f);

	const FSlateBrush* White() { static FSlateColorBrush B(FLinearColor::White); return &B; }
	const FSlateBrush* Glass() { static FSlateColorBrush B(GlassTint); return &B; }
	FSlateFontInfo Font(int32 Size, bool bBold) { return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size); }

	TSharedRef<SWidget> Label(const FString& Text, int32 Size, FLinearColor Color, bool bBold)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size, bBold)).ColorAndOpacity(FSlateColor(Color));
	}

	TSharedRef<SWidget> LiveLabel(TFunction<FString()> Text, int32 Size, FLinearColor Color, bool bBold)
	{
		return SNew(STextBlock).Text_Lambda([Text]() { return FText::FromString(Text()); }).Font(Font(Size, bBold)).ColorAndOpacity(FSlateColor(Color));
	}

	TSharedRef<SWidget> Rule(FLinearColor Color, float Height)
	{
		return SNew(SBox).HeightOverride(Height)[ SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Color) ];
	}

	TSharedRef<SWidget> Heading(const FString& Text)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ Label(Text.ToUpper(), 13, Amber, true) ]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[ Rule(FLinearColor(Amber.R, Amber.G, Amber.B, 0.45f), 1.f) ];
	}

	TSharedRef<SWidget> Section(const FString& Text)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
			[ SNew(SBox).WidthOverride(3.f).HeightOverride(12.f)[ SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Amber) ] ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Label(Text.ToUpper(), 12, Amber, true) ]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(12, 0, 0, 0)
			[ Rule(FLinearColor(Amber.R, Amber.G, Amber.B, 0.28f), 1.f) ];
	}

	TSharedRef<SWidget> Plate(TSharedRef<SWidget> Content, FMargin Padding)
	{
		return SNew(SBorder).BorderImage(Glass()).Padding(Padding)[ Content ];
	}

	TSharedRef<SWidget> FramePlate(TSharedRef<SWidget> Content, FMargin Padding)
	{
		const FLinearColor Edge(Amber.R, Amber.G, Amber.B, 0.55f);
		return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Edge).Padding(FMargin(1.f))
		[
			SNew(SBorder).BorderImage(Glass()).Padding(Padding)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Rule(FLinearColor(Amber.R, Amber.G, Amber.B, 0.85f), 2.f) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[ Content ]
			]
		];
	}

	void PlayClick(float Volume)
	{
		if (GEngine && GEngine->GameViewport) { if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GEngine->GameViewport->GetWorld())) { A->PlayUI(ContactAudio::ESound::UIClick, Volume); } }
	}

	TSharedRef<SWidget> BigButton(const FString& Text, TFunction<void()> Click, float MinWidth, bool bAmber)
	{
		TSharedRef<SClickable> B = SNew(SClickable).OnClicked(FSimpleDelegate::CreateLambda([Click]() { PlayClick(); if (Click) { Click(); } })).Selected(bAmber);
		B->SetContent(SNew(SBox).MinDesiredWidth(MinWidth).HeightOverride(46.f).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(22, 0))
			[ Label(Text.ToUpper(), 17, Ink, true) ]);
		return B;
	}

	TSharedRef<SWidget> GhostButton(const FString& Text, TFunction<void()> Click, float MinWidth)
	{
		TSharedRef<SClickable> B = SNew(SClickable).OnClicked(FSimpleDelegate::CreateLambda([Click]() { PlayClick(0.35f); if (Click) { Click(); } })).Selected(false);
		B->SetContent(SNew(SBox).MinDesiredWidth(MinWidth).HeightOverride(32.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[ Label(Text.ToUpper(), 12, Dim, true) ]);
		return B;
	}

	namespace
	{
		float TextWidth(const FString& T, const FSlateFontInfo& F)
		{
			return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(T, F).X : 0.f;
		}

		void PutRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Pos, FVector2f Size, const FLinearColor& C)
		{
			FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), White(), ESlateDrawEffect::None, C);
		}

		void PutText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Pos, const FString& T, const FSlateFontInfo& F, const FLinearColor& C)
		{
			FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2f(800.f, 40.f), FSlateLayoutTransform(Pos)), T, F, ESlateDrawEffect::None, C);
		}

		void PutLine(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f A, FVector2f B, const FLinearColor& C, float Thick)
		{
			TArray<FVector2f> P; P.Add(A); P.Add(B);
			FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), P, ESlateDrawEffect::None, C, true, Thick);
		}

		/** A band that fades from Opaque at one edge to nothing at the other (a vignette side). */
		void PutFade(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Pos, FVector2f Size, bool bHorizontal, bool bOpaqueFirst, float Alpha)
		{
			TArray<FSlateGradientStop> Stops;
			const FLinearColor A(0, 0, 0, Alpha), B(0, 0, 0, 0);
			const float Len = bHorizontal ? Size.X : Size.Y;
			Stops.Add(FSlateGradientStop(FVector2f(0, 0), bOpaqueFirst ? A : B));
			Stops.Add(FSlateGradientStop(bHorizontal ? FVector2f(Len, 0) : FVector2f(0, Len), bOpaqueFirst ? B : A));
			FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Stops, bHorizontal ? Orient_Vertical : Orient_Horizontal);
		}
	}
}

// =====================================================================================================================
// SClickable
// =====================================================================================================================

void SClickable::Construct(const FArguments& InArgs)
{
	Clicked = InArgs._OnClicked;
	Selected = InArgs._Selected;
	Enabled = InArgs._Enabled;
	ChildSlot[ InArgs._Content.Widget ];
}

void SClickable::SetContent(TSharedRef<SWidget> Content) { ChildSlot[ Content ]; }

void SClickable::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	Hover = FMath::FInterpTo(Hover, (bOver && Enabled.Get(true)) ? 1.f : 0.f, FMath::Min(InDeltaTime, 0.1f), 14.f);
}

int32 SClickable::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const FVector2f S = FVector2f(G.GetLocalSize());
	const bool bSel = Selected.Get(false), bOn = Enabled.Get(true);
	const float A = bOn ? 1.f : 0.35f;
	// The plate behind the content: dark, warming to amber when selected or hovered.
	FLinearColor Back = FMath::Lerp(FLinearColor(0.02f, 0.025f, 0.03f, 0.55f), FLinearColor(Amber.R * 0.40f, Amber.G * 0.24f, Amber.B * 0.05f, 0.85f), FMath::Max(bSel ? 0.75f : 0.f, Hover * 0.85f));
	Back.A *= A;
	PutRect(Out, LayerId, G, FVector2f(0, 0), S, Back);
	// The accent bar slides out on hover.
	const float BarW = 3.f + 5.f * Hover;
	PutRect(Out, LayerId + 1, G, FVector2f(0, 0), FVector2f(BarW, S.Y), FLinearColor(Amber.R, Amber.G, Amber.B, (bSel ? 1.f : 0.25f + 0.75f * Hover) * A));
	if (bSel || Hover > 0.01f)
	{
		PutRect(Out, LayerId + 1, G, FVector2f(0, S.Y - 1.f), FVector2f(S.X, 1.f), FLinearColor(Amber.R, Amber.G, Amber.B, 0.55f * FMath::Max(bSel ? 1.f : 0.f, Hover)));
	}
	return SCompoundWidget::OnPaint(Args, G, Cull, Out, LayerId + 2, Style, bParentEnabled && bOn);
}

void SClickable::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
	if (!bOver && Enabled.Get(true)) { ContactUIKit::PlayClick(0.12f); }
	bOver = true;
}

void SClickable::OnMouseLeave(const FPointerEvent& MouseEvent) { SCompoundWidget::OnMouseLeave(MouseEvent); bOver = false; bPressed = false; }

FReply SClickable::OnMouseButtonDown(const FGeometry&, const FPointerEvent& E)
{
	if (E.GetEffectingButton() != EKeys::LeftMouseButton || !Enabled.Get(true)) { return FReply::Unhandled(); }
	bPressed = true;
	return FReply::Handled().CaptureMouse(AsShared());
}

FReply SClickable::OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E)
{
	if (E.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed) { return FReply::Unhandled(); }
	bPressed = false;
	const bool bInside = G.IsUnderLocation(E.GetScreenSpacePosition());
	FReply R = FReply::Handled().ReleaseMouseCapture();
	if (bInside && Enabled.Get(true)) { Clicked.ExecuteIfBound(); }
	return R;
}

FCursorReply SClickable::OnCursorQuery(const FGeometry&, const FPointerEvent&) const
{
	return Enabled.Get(true) ? FCursorReply::Cursor(EMouseCursor::Hand) : FCursorReply::Unhandled();
}

// =====================================================================================================================
// SViewfinder
// =====================================================================================================================

void SViewfinder::Construct(const FArguments& InArgs)
{
	Mode = InArgs._Mode;
	bBars = InArgs._bBars;
	Seconds = InArgs._Seconds;
	Caption = InArgs._Caption;
	Opened = FPlatformTime::Seconds();
	SetVisibility(EVisibility::HitTestInvisible);
}

int32 SViewfinder::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const FVector2f S = FVector2f(G.GetLocalSize());
	const double Now = FPlatformTime::Seconds();
	const double Clock = Seconds.IsSet() ? Seconds.Get() : (Now - Opened);
	int32 L = LayerId;

	// Vignette: the edges fall off to black like a small lens.
	PutFade(Out, L, G, FVector2f(0, 0), FVector2f(S.X * 0.32f, S.Y), true, true, 0.70f);
	PutFade(Out, L, G, FVector2f(S.X * 0.68f, 0), FVector2f(S.X * 0.32f, S.Y), true, false, 0.70f);
	PutFade(Out, L, G, FVector2f(0, 0), FVector2f(S.X, S.Y * 0.28f), false, true, 0.55f);
	PutFade(Out, L, G, FVector2f(0, S.Y * 0.72f), FVector2f(S.X, S.Y * 0.28f), false, false, 0.65f);
	++L;

	// Film grain: a handful of faint specks that change every frame.
	for (int32 i = 0; i < 90; ++i)
	{
		PutRect(Out, L, G, FVector2f(FMath::FRand() * S.X, FMath::FRand() * S.Y), FVector2f(1.5f, 1.5f), FLinearColor(1, 1, 1, 0.03f + 0.05f * FMath::FRand()));
	}
	++L;

	// Letterbox bars.
	const float Bar = bBars ? FMath::Max(34.f, S.Y * 0.06f) : 0.f;
	if (bBars)
	{
		PutRect(Out, L, G, FVector2f(0, 0), FVector2f(S.X, Bar), FLinearColor(0, 0, 0, 0.92f));
		PutRect(Out, L, G, FVector2f(0, S.Y - Bar), FVector2f(S.X, Bar), FLinearColor(0, 0, 0, 0.92f));
		PutRect(Out, L, G, FVector2f(0, Bar - 1.f), FVector2f(S.X, 1.f), FLinearColor(Amber.R, Amber.G, Amber.B, 0.25f));
		PutRect(Out, L, G, FVector2f(0, S.Y - Bar), FVector2f(S.X, 1.f), FLinearColor(Amber.R, Amber.G, Amber.B, 0.25f));
	}
	++L;

	// Corner brackets.
	const float Inset = Bar + 22.f, Side = 28.f, Arm = 44.f;
	const FLinearColor Br(Ink.R, Ink.G, Ink.B, 0.70f);
	const float X0 = Side, X1 = S.X - Side, Y0 = Inset, Y1 = S.Y - Inset;
	for (int32 c = 0; c < 4; ++c)
	{
		const float X = (c & 1) ? X1 : X0, Y = (c & 2) ? Y1 : Y0;
		const float Dx = (c & 1) ? -Arm : Arm, Dy = (c & 2) ? -Arm : Arm;
		PutLine(Out, L, G, FVector2f(X, Y), FVector2f(X + Dx, Y), Br, 2.f);
		PutLine(Out, L, G, FVector2f(X, Y), FVector2f(X, Y + Dy), Br, 2.f);
	}
	// A tiny centre mark.
	PutLine(Out, L, G, FVector2f(S.X * 0.5f - 9.f, S.Y * 0.5f), FVector2f(S.X * 0.5f + 9.f, S.Y * 0.5f), FLinearColor(Ink.R, Ink.G, Ink.B, 0.35f), 1.f);
	PutLine(Out, L, G, FVector2f(S.X * 0.5f, S.Y * 0.5f - 9.f), FVector2f(S.X * 0.5f, S.Y * 0.5f + 9.f), FLinearColor(Ink.R, Ink.G, Ink.B, 0.35f), 1.f);
	++L;

	// The read-outs.
	const FSlateFontInfo F13 = Font(13, true), F12 = Font(12, false), F15 = Font(15, true);
	const float TextY = bBars ? (Bar - 18.f) * 0.5f : 18.f;
	const bool bRec = Mode == TEXT("REC");
	if (bRec)
	{
		if (FMath::Fmod(Now, 1.2) < 0.7) { static FSlateRoundedBoxBrush Dot(FLinearColor::White, 7.f); FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(FVector2f(14, 14), FSlateLayoutTransform(FVector2f(Side, TextY + 1.f))), &Dot, ESlateDrawEffect::None, Red); }
		PutText(Out, L, G, FVector2f(Side + 22.f, TextY), TEXT("REC"), F13, Ink);
	}
	else
	{
		TArray<FVector2f> Tri; const float Px = Side, Py = TextY + 1.f;
		Tri.Add(FVector2f(Px, Py)); Tri.Add(FVector2f(Px + 12.f, Py + 7.f)); Tri.Add(FVector2f(Px, Py + 14.f)); Tri.Add(FVector2f(Px, Py));
		FSlateDrawElement::MakeLines(Out, L, G.ToPaintGeometry(), Tri, ESlateDrawEffect::None, Amber, true, 2.f);
		PutText(Out, L, G, FVector2f(Side + 22.f, TextY), Mode, F13, Ink);
	}
	{
		const int32 Total = FMath::Max(0, FMath::FloorToInt(Clock));
		const int32 Frames = FMath::FloorToInt(FMath::Frac(Clock) * 30.0);
		const FString Tc = FString::Printf(TEXT("%02d:%02d:%02d:%02d"), Total / 3600, (Total / 60) % 60, Total % 60, Frames);
		PutText(Out, L, G, FVector2f(Side + 80.f, TextY), Tc, F13, Amber);
	}
	{
		const FString Cap = Caption.IsSet() ? Caption.Get() : FString(TEXT("CH-CAM 01  |  4K  |  30P"));
		const float W = TextWidth(Cap, F12);
		PutText(Out, L, G, FVector2f(S.X - Side - 64.f - W, TextY + 1.f), Cap, F12, Dim);
		// A battery: outline, nub and a charge level that ticks down slowly.
		const float Bx = S.X - Side - 48.f, By = TextY + 2.f;
		const FLinearColor Outline(Ink.R, Ink.G, Ink.B, 0.8f);
		PutRect(Out, L, G, FVector2f(Bx, By), FVector2f(34, 1.5f), Outline); PutRect(Out, L, G, FVector2f(Bx, By + 12.5f), FVector2f(34, 1.5f), Outline);
		PutRect(Out, L, G, FVector2f(Bx, By), FVector2f(1.5f, 14), Outline); PutRect(Out, L, G, FVector2f(Bx + 32.5f, By), FVector2f(1.5f, 14), Outline);
		PutRect(Out, L, G, FVector2f(Bx + 34.f, By + 4.f), FVector2f(3, 6), Outline);
		const float Charge = FMath::Clamp(0.86f - static_cast<float>(Clock) * 0.0004f, 0.1f, 1.f);
		PutRect(Out, L, G, FVector2f(Bx + 3.f, By + 3.f), FVector2f(28.f * Charge, 8), FLinearColor(Green.R, Green.G, Green.B, 0.9f));
	}
	if (bBars)
	{
		PutText(Out, L, G, FVector2f(Side, S.Y - Bar + (Bar - 18.f) * 0.5f), TEXT("ISO 400   1/60   f/2.8   WB 5600K"), F12, Dim);
		const FString Right = TEXT("MIC  |||||  AUDIO OK");
		PutText(Out, L, G, FVector2f(S.X - Side - TextWidth(Right, F12), S.Y - Bar + (Bar - 18.f) * 0.5f), Right, F12, Dim);
	}
	return L + 1;
}

// =====================================================================================================================
// SMapSketch
// =====================================================================================================================

void SMapSketch::Construct(const FArguments& InArgs)
{
	MapId = InArgs._MapId;
	W = InArgs._Width;
	H = InArgs._Height;
	SetVisibility(EVisibility::HitTestInvisible);
}

int32 SMapSketch::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const FVector2f S = FVector2f(G.GetLocalSize());
	int32 L = LayerId;
	PutRect(Out, L, G, FVector2f(0, 0), S, FLinearColor(0.012f, 0.02f, 0.02f, 0.92f));
	const FLinearColor Edge(Amber.R, Amber.G, Amber.B, 0.30f);
	PutRect(Out, L + 1, G, FVector2f(0, 0), FVector2f(S.X, 1), Edge); PutRect(Out, L + 1, G, FVector2f(0, S.Y - 1), FVector2f(S.X, 1), Edge);
	PutRect(Out, L + 1, G, FVector2f(0, 0), FVector2f(1, S.Y), Edge); PutRect(Out, L + 1, G, FVector2f(S.X - 1, 0), FVector2f(1, S.Y), Edge);

	const FName Id = MapId.Get(NAME_None);
	const ContactMaps::FLayout& Lay = ContactMaps::GetLayout(Id);
	if (Lay.Pieces.Num() == 0 && Lay.Sites.Num() == 0) { return L + 2; }
	const TArray<FTransform> Side0 = ContactMaps::StartsFor(Id, 0), Side1 = ContactMaps::StartsFor(Id, 1);

	FVector2D Lo(1e12, 1e12), Hi(-1e12, -1e12);
	auto Grow = [&](const FVector2D& P) { Lo.X = FMath::Min(Lo.X, P.X); Lo.Y = FMath::Min(Lo.Y, P.Y); Hi.X = FMath::Max(Hi.X, P.X); Hi.Y = FMath::Max(Hi.Y, P.Y); };
	for (const ContactMaps::FSite& Si : Lay.Sites) { Grow(Si.At); }
	for (const ContactMaps::FRoad& R : Lay.Roads) { Grow(R.A); Grow(R.B); }
	for (const FTransform& T : Side0) { Grow(FVector2D(T.GetLocation().X, T.GetLocation().Y)); }
	for (const FTransform& T : Side1) { Grow(FVector2D(T.GetLocation().X, T.GetLocation().Y)); }
	if (Hi.X <= Lo.X || Hi.Y <= Lo.Y) { return L + 2; }
	const double Margin = 26.0, Pad = 4000.0;
	Lo -= FVector2D(Pad, Pad); Hi += FVector2D(Pad, Pad);
	const double Scale = FMath::Min((S.X - 2 * Margin) / (Hi.X - Lo.X), (S.Y - 2 * Margin) / (Hi.Y - Lo.Y));
	const FVector2D Origin(S.X * 0.5 - (Hi.X + Lo.X) * 0.5 * Scale, S.Y * 0.5 - (Hi.Y + Lo.Y) * 0.5 * Scale);
	auto Px = [&](const FVector2D& P) { return FVector2f(static_cast<float>(Origin.X + P.X * Scale), static_cast<float>(Origin.Y + P.Y * Scale)); };

	// A kilometre grid.
	for (double X = FMath::CeilToDouble(Lo.X / 100000.0) * 100000.0; X < Hi.X; X += 100000.0) { PutLine(Out, L + 1, G, Px(FVector2D(X, Lo.Y)), Px(FVector2D(X, Hi.Y)), FLinearColor(1, 1, 1, 0.05f), 1.f); }
	for (double Y = FMath::CeilToDouble(Lo.Y / 100000.0) * 100000.0; Y < Hi.Y; Y += 100000.0) { PutLine(Out, L + 1, G, Px(FVector2D(Lo.X, Y)), Px(FVector2D(Hi.X, Y)), FLinearColor(1, 1, 1, 0.05f), 1.f); }
	++L;
	for (const ContactMaps::FRoad& R : Lay.Roads)
	{
		const FLinearColor C = R.bAsphalt ? FLinearColor(0.86f, 0.87f, 0.84f, 0.85f) : FLinearColor(0.68f, 0.56f, 0.36f, 0.85f);
		PutLine(Out, L + 1, G, Px(R.A), Px(R.B), C, R.bAsphalt ? 2.2f : 1.6f);
	}
	++L;
	const FSlateFontInfo F10 = Font(10, false);
	TSet<FString> Named;
	for (const ContactMaps::FSite& Si : Lay.Sites)
	{
		const FVector2f C = Px(Si.At);
		const float R = FMath::Clamp(static_cast<float>((Si.FlatRadius + Si.BlendRadius * 0.4) * Scale), 3.f, 14.f);
		TArray<FVector2f> Ring; for (int32 i = 0; i <= 18; ++i) { const float A = i * UE_TWO_PI / 18.f; Ring.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R); }
		FLinearColor Col = Si.bBase ? (Si.At.X < 0 ? Blue : Red) : Amber;
		if (Si.bBase) { PutRect(Out, L + 1, G, C - FVector2f(R * 0.7f, R * 0.7f), FVector2f(R * 1.4f, R * 1.4f), FLinearColor(Col.R, Col.G, Col.B, 0.5f)); }
		FSlateDrawElement::MakeLines(Out, L + 1, G.ToPaintGeometry(), Ring, ESlateDrawEffect::None, Col, true, 1.6f);
		FString Name = Si.Name.ToString();
		int32 Paren = INDEX_NONE; if (Name.FindChar(TEXT('('), Paren)) { Name = Name.Left(Paren).TrimEnd(); }
		if (!Named.Contains(Name)) { Named.Add(Name); PutText(Out, L + 2, G, C + FVector2f(R + 4.f, -6.f), Name, F10, FLinearColor(Ink.R, Ink.G, Ink.B, 0.85f)); }
	}
	++L;
	for (const ContactMaps::FRide& Ride : Lay.Rides)
	{
		const FVector2f C = Px(Ride.At);
		const ContactVehicles::FSpec* Sp = ContactVehicles::Find(Ride.Slug);
		const bool bAir = Sp && (Sp->Kind == ContactVehicles::EKind::Helicopter || Sp->Kind == ContactVehicles::EKind::Aircraft);
		if (bAir)
		{
			TArray<FVector2f> D; D.Add(C + FVector2f(0, -5)); D.Add(C + FVector2f(5, 0)); D.Add(C + FVector2f(0, 5)); D.Add(C + FVector2f(-5, 0)); D.Add(C + FVector2f(0, -5));
			FSlateDrawElement::MakeLines(Out, L + 1, G.ToPaintGeometry(), D, ESlateDrawEffect::None, Amber, true, 1.8f);
		}
		else { PutRect(Out, L + 1, G, C - FVector2f(1.5f, 1.5f), FVector2f(3, 3), FLinearColor(1, 1, 1, 0.9f)); }
	}
	// Both bases' starts.
	auto Starts = [&](const TArray<FTransform>& T, const FLinearColor& C)
	{
		if (T.Num() == 0) { return; }
		const FVector2f P = Px(FVector2D(T[0].GetLocation().X, T[0].GetLocation().Y));
		PutRect(Out, L + 2, G, P - FVector2f(3, 3), FVector2f(6, 6), C);
	};
	Starts(Side0, Blue); Starts(Side1, Red);
	++L;

	// Legend and scale.
	const double KmPx = 100000.0 * Scale;
	PutLine(Out, L + 1, G, FVector2f(14, S.Y - 14), FVector2f(14 + static_cast<float>(KmPx * 2.0), S.Y - 14), Ink, 2.f);
	PutText(Out, L + 1, G, FVector2f(14, S.Y - 32), TEXT("2 km"), F10, Dim);
	PutText(Out, L + 1, G, FVector2f(S.X - 250.f, S.Y - 24.f), TEXT("o place   - road   . vehicle   <> aircraft"), F10, Dim);
	return L + 2;
}

// =====================================================================================================================
// STacticalMap
// =====================================================================================================================

void STacticalMap::Construct(const FArguments& InArgs)
{
	MapId = InArgs._MapId;
	Marks = InArgs._Marks;
	Teammates = InArgs._Teammates;
	SelfAt = InArgs._SelfAt;
	OnMark = InArgs._OnMark;
	SetVisibility(EVisibility::Visible);
}

bool STacticalMap::Project(const FGeometry& G, FVector2D& OutLo, FVector2D& OutHi, double& OutScale, FVector2D& OutOrigin) const
{
	const FVector2f S = FVector2f(G.GetLocalSize());
	const FName Id = MapId.Get(NAME_None);
	const ContactMaps::FLayout& Lay = ContactMaps::GetLayout(Id);
	if (Lay.Pieces.Num() == 0 && Lay.Sites.Num() == 0) { return false; }
	const TArray<FTransform> Side0 = ContactMaps::StartsFor(Id, 0), Side1 = ContactMaps::StartsFor(Id, 1);
	FVector2D Lo(1e12, 1e12), Hi(-1e12, -1e12);
	auto Grow = [&](const FVector2D& P) { Lo.X = FMath::Min(Lo.X, P.X); Lo.Y = FMath::Min(Lo.Y, P.Y); Hi.X = FMath::Max(Hi.X, P.X); Hi.Y = FMath::Max(Hi.Y, P.Y); };
	for (const ContactMaps::FSite& Si : Lay.Sites) { Grow(Si.At); }
	for (const ContactMaps::FRoad& R : Lay.Roads) { Grow(R.A); Grow(R.B); }
	for (const FTransform& T : Side0) { Grow(FVector2D(T.GetLocation().X, T.GetLocation().Y)); }
	for (const FTransform& T : Side1) { Grow(FVector2D(T.GetLocation().X, T.GetLocation().Y)); }
	if (Hi.X <= Lo.X || Hi.Y <= Lo.Y) { return false; }
	const double Margin = 26.0, Pad = 4000.0;
	Lo -= FVector2D(Pad, Pad); Hi += FVector2D(Pad, Pad);
	OutScale = FMath::Min((S.X - 2 * Margin) / (Hi.X - Lo.X), (S.Y - 2 * Margin) / (Hi.Y - Lo.Y));
	OutOrigin = FVector2D(S.X * 0.5 - (Hi.X + Lo.X) * 0.5 * OutScale, S.Y * 0.5 - (Hi.Y + Lo.Y) * 0.5 * OutScale);
	OutLo = Lo; OutHi = Hi;
	return true;
}

FReply STacticalMap::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !OnMark) { return FReply::Unhandled(); }
	FVector2D Lo, Hi, Origin; double Scale = 1.0;
	if (!Project(MyGeometry, Lo, Hi, Scale, Origin) || Scale <= KINDA_SMALL_NUMBER) { return FReply::Unhandled(); }
	const FVector2D Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const FVector2D World((Local.X - Origin.X) / Scale, (Local.Y - Origin.Y) / Scale);
	OnMark(World);
	ContactUIKit::PlayClick(0.45f);
	return FReply::Handled();
}

FCursorReply STacticalMap::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	return FCursorReply::Cursor(EMouseCursor::Crosshairs);
}

int32 STacticalMap::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const FVector2f S = FVector2f(G.GetLocalSize());
	int32 L = LayerId;
	PutRect(Out, L, G, FVector2f(0, 0), S, FLinearColor(0.012f, 0.02f, 0.02f, 0.94f));
	const FLinearColor Edge(Amber.R, Amber.G, Amber.B, 0.35f);
	PutRect(Out, L + 1, G, FVector2f(0, 0), FVector2f(S.X, 1), Edge); PutRect(Out, L + 1, G, FVector2f(0, S.Y - 1), FVector2f(S.X, 1), Edge);
	PutRect(Out, L + 1, G, FVector2f(0, 0), FVector2f(1, S.Y), Edge); PutRect(Out, L + 1, G, FVector2f(S.X - 1, 0), FVector2f(1, S.Y), Edge);

	FVector2D Lo, Hi, Origin; double Scale = 1.0;
	if (!Project(G, Lo, Hi, Scale, Origin)) { return L + 2; }
	auto Px = [&](const FVector2D& P) { return FVector2f(static_cast<float>(Origin.X + P.X * Scale), static_cast<float>(Origin.Y + P.Y * Scale)); };

	const FName Id = MapId.Get(NAME_None);
	const ContactMaps::FLayout& Lay = ContactMaps::GetLayout(Id);
	const FSlateFontInfo F10 = Font(10, false);
	++L;
	for (const ContactMaps::FRoad& R : Lay.Roads)
	{
		const FLinearColor C = R.bAsphalt ? FLinearColor(0.86f, 0.87f, 0.84f, 0.85f) : FLinearColor(0.68f, 0.56f, 0.36f, 0.85f);
		PutLine(Out, L + 1, G, Px(R.A), Px(R.B), C, R.bAsphalt ? 2.2f : 1.6f);
	}
	++L;
	TSet<FString> Named;
	for (const ContactMaps::FSite& Si : Lay.Sites)
	{
		const FVector2f C = Px(Si.At);
		const float R = FMath::Clamp(static_cast<float>((Si.FlatRadius + Si.BlendRadius * 0.4) * Scale), 3.f, 14.f);
		FLinearColor Col = Si.bBase ? (Si.At.X < 0 ? Blue : Red) : Amber;
		if (Si.bBase) { PutRect(Out, L + 1, G, C - FVector2f(R * 0.7f, R * 0.7f), FVector2f(R * 1.4f, R * 1.4f), FLinearColor(Col.R, Col.G, Col.B, 0.5f)); }
		TArray<FVector2f> Ring; for (int32 i = 0; i <= 18; ++i) { const float A = i * UE_TWO_PI / 18.f; Ring.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R); }
		FSlateDrawElement::MakeLines(Out, L + 1, G.ToPaintGeometry(), Ring, ESlateDrawEffect::None, Col, true, 1.6f);
		FString Name = Si.Name.ToString();
		int32 Paren = INDEX_NONE; if (Name.FindChar(TEXT('('), Paren)) { Name = Name.Left(Paren).TrimEnd(); }
		if (!Named.Contains(Name)) { Named.Add(Name); PutText(Out, L + 2, G, C + FVector2f(R + 4.f, -6.f), Name, F10, FLinearColor(Ink.R, Ink.G, Ink.B, 0.85f)); }
	}
	++L;
	for (const FVector2D& M : Marks.Get())
	{
		const FVector2f C = Px(M);
		PutRect(Out, L + 1, G, C - FVector2f(4.f, 4.f), FVector2f(8.f, 8.f), FLinearColor(1.f, 0.82f, 0.2f, 0.95f));
		PutLine(Out, L + 1, G, C + FVector2f(0, -7), C + FVector2f(0, 7), Amber, 1.5f);
		PutLine(Out, L + 1, G, C + FVector2f(-7, 0), C + FVector2f(7, 0), Amber, 1.5f);
	}
	++L;
	for (const FVector2D& T : Teammates.Get())
	{
		const FVector2f C = Px(T);
		PutRect(Out, L + 1, G, C - FVector2f(3.f, 3.f), FVector2f(6.f, 6.f), FLinearColor(Blue.R, Blue.G, Blue.B, 0.9f));
	}
	{
		const FVector2f C = Px(SelfAt.Get());
		PutRect(Out, L + 2, G, C - FVector2f(4.5f, 4.5f), FVector2f(9.f, 9.f), FLinearColor(Green.R, Green.G, Green.B, 0.95f));
	}
	PutText(Out, L + 2, G, FVector2f(14.f, S.Y - 28.f), TEXT("Click to mark  ·  teammates see your marks  ·  Esc closes"), F10, Dim);
	return L + 3;
}

// =====================================================================================================================
// SHeliInstruments
// =====================================================================================================================

int32 SHeliInstruments::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const AContactVehicle* V = Heli.Get();
	if (!V) { return LayerId; }
	const ContactFlight::FHeliTuning& T = ContactFlight::Heli(V->VehicleSlug);
	const FVector2f S = G.GetLocalSize();
	const int32 L = LayerId;
	const float K = 1.45f;   // the panel is drawn at this multiple of its design size: the UI scales with the window height and 720p is small

	const float PanelW = 330.f * K, PanelH = 190.f * K;
	const FVector2f P(30.f, S.Y - PanelH - 60.f);
	PutRect(Out, L, G, P, FVector2f(PanelW, PanelH), GlassTint);
	PutRect(Out, L + 1, G, P, FVector2f(PanelW, 2.f), FLinearColor(Amber.R, Amber.G, Amber.B, 0.8f));

	const FSlateFontInfo F13 = Font(15, true), F12 = Font(14), F20 = Font(24, true);
	const float Coll = FMath::Clamp(V->GetCollective(), 0.f, 1.f), Nr = FMath::Clamp(V->GetRotorSpeed(), 0.f, 1.f);

	// A vertical bar: collective on the left (the hover mark is the tick where a level hover is held), rotor speed next to it.
	auto Bar = [&](float X, const TCHAR* Name, float Value, FLinearColor Col, float Mark)
	{
		const float Top = P.Y + 34.f * K, Hgt = 118.f * K, W = 18.f * K;
		PutRect(Out, L + 1, G, FVector2f(X, Top), FVector2f(W, Hgt), FLinearColor(1, 1, 1, 0.08f));
		PutRect(Out, L + 2, G, FVector2f(X, Top + Hgt * (1.f - Value)), FVector2f(W, Hgt * Value), Col);
		if (Mark > 0.f) { PutRect(Out, L + 3, G, FVector2f(X - 5.f, Top + Hgt * (1.f - Mark) - 1.f), FVector2f(W + 10.f, 2.f), Ink); }
		PutText(Out, L + 2, G, FVector2f(X - 2.f, P.Y + 10.f), Name, F12, Dim);
		PutText(Out, L + 2, G, FVector2f(X - 2.f, Top + Hgt + 5.f), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value * 100.f)), F12, Ink);
	};
	Bar(P.X + 22.f * K, TEXT("COLL"), Coll, Amber, T.HoverCollective);
	Bar(P.X + 92.f * K, TEXT("ROTOR"), Nr, Nr >= T.ReadyRotorFraction ? Green : Blue, 0.f);

	const float Agl = FMath::Max(0.f, V->GetAltitudeAglCm() * 0.01f), Climb = V->GetClimbRateMS(), Kmh = V->GetSpeedMS() * 3.6f;
	const float X = P.X + 168.f * K;
	PutText(Out, L + 2, G, FVector2f(X, P.Y + 10.f), TEXT("ALT AGL"), F12, Dim);
	PutText(Out, L + 2, G, FVector2f(X, P.Y + 10.f + 16.f), FString::Printf(TEXT("%.0f m"), Agl), F20, Ink);
	PutText(Out, L + 2, G, FVector2f(X, P.Y + 10.f + 52.f * K), TEXT("CLIMB"), F12, Dim);
	PutText(Out, L + 2, G, FVector2f(X, P.Y + 10.f + 52.f * K + 16.f), FString::Printf(TEXT("%+.1f m/s"), Climb), F20, FMath::Abs(Climb) > 6.f ? Red : Ink);
	PutText(Out, L + 2, G, FVector2f(X, P.Y + 10.f + 104.f * K), TEXT("SPEED"), F12, Dim);
	PutText(Out, L + 2, G, FVector2f(X, P.Y + 10.f + 104.f * K + 16.f), FString::Printf(TEXT("%.0f km/h"), Kmh), F20, Ink);

	const bool bWreck = V->IsWrecked();
	const UContactUserSettings* Us = UContactUserSettings::Get();
	const FString Ek = (Us ? Us->GetKey(FName(TEXT("HeliEngine"))) : FKey(TEXT("I"))).GetDisplayName().ToString();
	FString State; FLinearColor SC = Dim;
	if (bWreck) { State = TEXT("WRECKED"); SC = Red; }
	else if (V->IsEngineRequested()) { State = Nr >= T.ReadyRotorFraction ? FString::Printf(TEXT("ENGINE RUNNING   [%s] stop"), *Ek) : FString(TEXT("SPOOLING UP...")); SC = Nr >= T.ReadyRotorFraction ? Green : Amber; }
	else { State = Nr > 0.05f ? FString(TEXT("ENGINE OFF   rotor running down")) : FString::Printf(TEXT("ENGINE OFF   [%s] start"), *Ek); SC = Amber; }
	PutText(Out, L + 2, G, FVector2f(P.X + 16.f, P.Y + PanelH - 26.f), State, F13, SC);
	const float Air = V->GetAirframeHealth(), Rot = V->GetRotorHealth();
	if (Air < 0.95f || Rot < 0.95f)
	{
		PutText(Out, L + 2, G, FVector2f(P.X + 16.f, P.Y + PanelH - 46.f), FString::Printf(TEXT("DAMAGE  airframe %d%%  rotor %d%%"), FMath::RoundToInt(Air * 100.f), FMath::RoundToInt(Rot * 100.f)), F12, Rot < 0.5f || Air < 0.4f ? Red : Amber);
	}
	return L + 4;
}

// =====================================================================================================================
// SCarInstruments
// =====================================================================================================================

int32 SCarInstruments::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const AContactVehicle* V = Car.Get();
	if (!V) { return LayerId; }
	const FVector2f S = G.GetLocalSize();
	const int32 L = LayerId;
	const float K = FMath::Clamp(S.Y / 1080.f, 0.75f, 1.6f) * 1.2f;

	const float PanelW = 420.f * K, PanelH = 168.f * K;
	const FVector2f P(S.X * 0.5f - PanelW * 0.5f, S.Y - PanelH - 36.f * K);
	// Dark dash bezel with a thin amber lip (like a lit instrument cluster at night).
	PutRect(Out, L, G, P, FVector2f(PanelW, PanelH), FLinearColor(0.04f, 0.045f, 0.05f, 0.92f));
	PutRect(Out, L + 1, G, P, FVector2f(PanelW, 2.f * K), FLinearColor(Amber.R, Amber.G, Amber.B, 0.7f));
	PutRect(Out, L + 1, G, FVector2f(P.X, P.Y + PanelH - 2.f * K), FVector2f(PanelW, 2.f * K), FLinearColor(0.12f, 0.12f, 0.1f, 0.9f));

	const FSlateFontInfo F11 = Font(12), F13 = Font(14, true), F22 = Font(26, true), F28 = Font(34, true);
	const float Kmh = FMath::Abs(V->GetForwardSpeedMS()) * 3.6f;
	const float Rpm = V->GetEngineRpm();
	const float RpmFrac = FMath::Clamp((Rpm - 800.f) / FMath::Max(1.f, 5500.f - 800.f), 0.f, 1.f);
	const int32 Gear = V->GetGear();
	const bool bHb = V->IsHandbrakeOn();
	const bool bBr = V->GetBrakeInput() > 0.15f;
	const bool bWreck = V->IsWrecked();

	auto Gauge = [&](FVector2f C, float R, float Value01, const TCHAR* Label, const FString& Readout, FLinearColor NeedleCol)
	{
		TArray<FVector2f> Ring;
		for (int32 i = 0; i <= 32; ++i)
		{
			const float A = FMath::DegreesToRadians(-210.f + 240.f * (i / 32.f));
			Ring.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
		}
		FSlateDrawElement::MakeLines(Out, L + 1, G.ToPaintGeometry(), Ring, ESlateDrawEffect::None, FLinearColor(1, 1, 1, 0.18f), true, 2.2f * K);
		for (int32 t = 0; t <= 8; ++t)
		{
			const float A = FMath::DegreesToRadians(-210.f + 240.f * (t / 8.f));
			const FVector2f Dir(FMath::Cos(A), FMath::Sin(A));
			PutLine(Out, L + 2, G, C + Dir * (R - 10.f * K), C + Dir * R, FLinearColor(1, 1, 1, 0.35f), 1.5f * K);
		}
		const float NeedleA = FMath::DegreesToRadians(-210.f + 240.f * FMath::Clamp(Value01, 0.f, 1.f));
		const FVector2f NDir(FMath::Cos(NeedleA), FMath::Sin(NeedleA));
		PutLine(Out, L + 3, G, C, C + NDir * (R - 14.f * K), NeedleCol, 2.4f * K);
		PutRect(Out, L + 3, G, C - FVector2f(3.f * K, 3.f * K), FVector2f(6.f * K, 6.f * K), Ink);
		PutText(Out, L + 2, G, C + FVector2f(-18.f * K, R * 0.18f), Label, F11, Dim);
		PutText(Out, L + 2, G, C + FVector2f(-28.f * K, R * 0.42f), Readout, F13, Ink);
	};

	const FVector2f SpeedC(P.X + 95.f * K, P.Y + 78.f * K);
	const FVector2f RpmC(P.X + PanelW - 95.f * K, P.Y + 78.f * K);
	Gauge(SpeedC, 58.f * K, FMath::Clamp(Kmh / 160.f, 0.f, 1.f), TEXT("km/h"), FString::Printf(TEXT("%.0f"), Kmh), Amber);
	Gauge(RpmC, 58.f * K, RpmFrac, TEXT("x1000"), FString::Printf(TEXT("%.1f"), Rpm * 0.001f), RpmFrac > 0.88f ? Red : Green);

	// Centre cluster: gear, digital speed, lamps.
	const FVector2f Mid(P.X + PanelW * 0.5f, P.Y + 28.f * K);
	PutText(Out, L + 2, G, Mid + FVector2f(-22.f * K, 0.f), TEXT("SPD"), F11, Dim);
	PutText(Out, L + 2, G, Mid + FVector2f(-36.f * K, 16.f * K), FString::Printf(TEXT("%03.0f"), Kmh), F28, Ink);
	FString GearTxt = Gear < 0 ? TEXT("R") : (Gear == 0 ? TEXT("N") : FString::Printf(TEXT("%d"), Gear));
	PutText(Out, L + 2, G, Mid + FVector2f(-10.f * K, 58.f * K), TEXT("GEAR"), F11, Dim);
	PutText(Out, L + 2, G, Mid + FVector2f(-8.f * K, 74.f * K), GearTxt, F22, Amber);

	auto Lamp = [&](float X, const TCHAR* Name, bool bOn, FLinearColor OnCol)
	{
		const FLinearColor C = bOn ? OnCol : FLinearColor(0.2f, 0.2f, 0.2f, 0.55f);
		PutRect(Out, L + 2, G, FVector2f(X, P.Y + PanelH - 28.f * K), FVector2f(54.f * K, 16.f * K), FLinearColor(C.R, C.G, C.B, bOn ? 0.85f : 0.25f));
		PutText(Out, L + 3, G, FVector2f(X + 6.f * K, P.Y + PanelH - 26.f * K), Name, F11, bOn ? Ink : Dim);
	};
	Lamp(P.X + 24.f * K, TEXT("BRAKE"), bBr || bHb, Red);
	Lamp(P.X + 86.f * K, TEXT("H-BRK"), bHb, Amber);
	Lamp(P.X + PanelW - 140.f * K, TEXT("OIL"), false, Amber);
	Lamp(P.X + PanelW - 78.f * K, bWreck ? TEXT("FAULT") : TEXT("OK"), !bWreck, bWreck ? Red : Green);

	const float Air = V->GetAirframeHealth();
	if (Air < 0.95f)
	{
		PutText(Out, L + 2, G, Mid + FVector2f(-40.f * K, 108.f * K), FString::Printf(TEXT("HULL %d%%"), FMath::RoundToInt(Air * 100.f)), F11, Air < 0.4f ? Red : Amber);
	}
	return L + 4;
}

// =====================================================================================================================
// SHitFeedback
// =====================================================================================================================

int32 SHitFeedback::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const UContactUserSettings* Us = UContactUserSettings::Get();
	if (Us && !Us->bHitFeedback) { return LayerId; }
	const double Now = FPlatformTime::Seconds();
	const FVector2f S = G.GetLocalSize();
	const FVector2f C = S * 0.5f;
	const int32 L = LayerId;
	const float K = FMath::Clamp(S.Y / 1080.f, 0.7f, 2.f);

	// Hit markers (centre-screen ticks on a landed round) are intentionally not drawn — diegetic feedback only.

	// Suppressed (rounds going past, a blast near): the edges of the picture close in.
	{
		const float Sup = ContactFeedback::GetSuppression();
		if (Sup > 0.02f)
		{
			const float Edge = S.Y * FMath::Lerp(0.10f, 0.34f, Sup);
			const float A = Sup * 0.8f;
			auto Dark = [&](FVector2f Pos, FVector2f Size, bool bHorizontal, bool bFirstOpaque)
			{
				TArray<FSlateGradientStop> Stops;
				const FLinearColor O(0.f, 0.f, 0.f, A), Z(0.f, 0.f, 0.f, 0.f);
				const float Len = bHorizontal ? Size.X : Size.Y;
				Stops.Add(FSlateGradientStop(FVector2f(0, 0), bFirstOpaque ? O : Z));
				Stops.Add(FSlateGradientStop(bHorizontal ? FVector2f(Len, 0) : FVector2f(0, Len), bFirstOpaque ? Z : O));
				FSlateDrawElement::MakeGradient(Out, L, G.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Stops, bHorizontal ? Orient_Vertical : Orient_Horizontal);
			};
			Dark(FVector2f(0, 0), FVector2f(S.X, Edge), false, true);
			Dark(FVector2f(0, S.Y - Edge), FVector2f(S.X, Edge), false, false);
			Dark(FVector2f(0, 0), FVector2f(Edge * 1.4f, S.Y), true, true);
			Dark(FVector2f(S.X - Edge * 1.4f, 0), FVector2f(Edge * 1.4f, S.Y), true, false);
		}
	}
	// Being hit: the screen edges flush red, and an arrow on a ring points toward where it came from.
	float Flash = 0.f;
	const APlayerController* PC = Owner.Get();
	const float ViewYaw = (PC && PC->PlayerCameraManager) ? PC->PlayerCameraManager->GetCameraRotation().Yaw : 0.f;
	for (const ContactFeedback::FDamageEvent& E : ContactFeedback::RecentDamage())
	{
		const float A = ContactFeedback::DamageAlpha(Now, E.Time, E.Severity);
		if (A <= 0.f) { continue; }
		Flash = FMath::Max(Flash, A);
		const float Ang = FMath::DegreesToRadians(ContactFeedback::ScreenAngleDeg(E.FromWorld, ViewYaw));
		const FVector2f Dir(FMath::Sin(Ang), -FMath::Cos(Ang));   // 0 deg = straight ahead = up the screen
		const FVector2f Side(-Dir.Y, Dir.X);
		const float Ring = S.Y * 0.30f;
		const FVector2f Tip = C + Dir * (Ring + 44.f * K), Base = C + Dir * Ring;
		const FLinearColor Col(0.9f, 0.08f, 0.06f, FMath::Min(1.f, A * 1.4f));
		PutLine(Out, L + 1, G, Base + Side * 18.f * K, Tip, Col, 4.f * K);
		PutLine(Out, L + 1, G, Base - Side * 18.f * K, Tip, Col, 4.f * K);
		PutLine(Out, L + 1, G, Base + Side * 18.f * K, Base - Side * 18.f * K, FLinearColor(Col.R, Col.G, Col.B, Col.A * 0.6f), 2.f * K);
	}
	if (Flash > 0.f)
	{
		const float Edge = S.Y * 0.18f;
		const FLinearColor Red0(0.55f, 0.f, 0.f, Flash * 0.55f), Red1(0.55f, 0.f, 0.f, 0.f);
		auto Band = [&](FVector2f Pos, FVector2f Size, bool bHorizontal, bool bFirstOpaque)
		{
			TArray<FSlateGradientStop> Stops;
			const float Len = bHorizontal ? Size.X : Size.Y;
			Stops.Add(FSlateGradientStop(FVector2f(0, 0), bFirstOpaque ? Red0 : Red1));
			Stops.Add(FSlateGradientStop(bHorizontal ? FVector2f(Len, 0) : FVector2f(0, Len), bFirstOpaque ? Red1 : Red0));
			FSlateDrawElement::MakeGradient(Out, L, G.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Stops, bHorizontal ? Orient_Vertical : Orient_Horizontal);
		};
		Band(FVector2f(0, 0), FVector2f(S.X, Edge), false, true);
		Band(FVector2f(0, S.Y - Edge), FVector2f(S.X, Edge), false, false);
		Band(FVector2f(0, 0), FVector2f(Edge, S.Y), true, true);
		Band(FVector2f(S.X - Edge, 0), FVector2f(Edge, S.Y), true, false);
	}
	return L + 2;
}

// =====================================================================================================================
// SObjectiveHud
// =====================================================================================================================

int32 SBuildHud::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const AContactSoldier* Me = PC ? Cast<AContactSoldier>(PC->GetPawn()) : nullptr;
	if (!Me || !Me->Build) { return LayerId; }
	const UContactBuildComponent& B = *Me->Build;
	if (!B.bBuilding && B.BuildPoints <= 0 && B.AmmoPoints <= 0) { return LayerId; }
	const FVector2f S = G.GetLocalSize();
	const float K = FMath::Clamp(S.Y / 1080.f, 0.7f, 2.f);
	const int32 L = LayerId;
	const FSlateFontInfo F14 = Font(FMath::RoundToInt(15 * K), true), F12 = Font(FMath::RoundToInt(12 * K));
	const float X = 24.f * K, Y = S.Y * 0.55f;
	PutText(Out, L, G, FVector2f(X, Y), FString::Printf(TEXT("BUILD %d   AMMO %d"), B.BuildPoints, B.AmmoPoints), F14, Ink);
	if (B.bBuilding)
	{
		if (const FContactBuildPiece* P = B.Selected())
		{
			PutText(Out, L, G, FVector2f(X, Y + 22.f * K), FString::Printf(TEXT("%s  ·  %s  ·  cost %d"), ContactBuild::CategoryName(P->Category), P->Label, P->CostBuild), F14, Amber);
			PutText(Out, L, G, FVector2f(X, Y + 44.f * K), TEXT("[ ] cycle   fire places   T exits"), F12, Dim);
		}
	}
	return L + 1;
}

int32 STreatHud::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const AContactSoldier* Me = PC ? Cast<AContactSoldier>(PC->GetPawn()) : nullptr;
	const FVector2f S = G.GetLocalSize();
	const float K = FMath::Clamp(S.Y / 1080.f, 0.7f, 2.f);
	const int32 L = LayerId;
	const FSlateFontInfo F14 = Font(FMath::RoundToInt(15 * K), true), F12 = Font(FMath::RoundToInt(12 * K));
	float Y = S.Y * 0.74f;

	// What you are doing to somebody: a bar that fills over the seconds it takes.
	if (Me && Me->Treat && Me->Treat->IsTreating())
	{
		const UContactTreatComponent& T = *Me->Treat;
		const FString What = FString::Printf(TEXT("%s %s"), T.IsSelfAid() ? TEXT("TREATING YOURSELF:") : TEXT("TREATING CASUALTY:"), *ContactTreat::Describe(T.GetKind(), T.GetRegion()).ToUpper());
		const float W = 340.f * K, H = 10.f * K;
		const float X = (S.X - W) * 0.5f;
		PutText(Out, L, G, FVector2f(X, Y - 22.f * K), What, F12, Ink);
		PutRect(Out, L, G, FVector2f(X, Y), FVector2f(W, H), FLinearColor(0.02f, 0.03f, 0.03f, 0.7f));
		PutRect(Out, L + 1, G, FVector2f(X, Y), FVector2f(W * T.GetProgress(), H), FLinearColor(Green.R, Green.G, Green.B, 0.9f));
		PutText(Out, L, G, FVector2f(X, Y + 14.f * K), TEXT("stay still   [Treat] stops"), F12, Dim);
		Y += 44.f * K;
	}
	// Breath hold has no on-screen stamina bar — holding and gasping are felt through the camera/audio only.
	FString Notice; float A = 0.f;
	if (ContactFeedback::GetNotice(Notice, A))
	{
		const float W = TextWidth(Notice, F14);
		PutText(Out, L + 2, G, FVector2f((S.X - W) * 0.5f, Y), Notice, F14, FLinearColor(Amber.R, Amber.G, Amber.B, A));
	}
	return L + 3;
}

int32 SObjectiveHud::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace ContactUIKit;
	const double Now = FPlatformTime::Seconds();
	if (Now >= NextRefresh)
	{
		NextRefresh = Now + 1.0;
		const UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		Match = AContactMatchInfo::Find(World);
		Points.Reset();
		if (const AContactMatchInfo* M = Match.Get()) { for (AContactCapturePoint* P : M->GetPoints()) { Points.Add(P); } }
	}
	const AContactMatchInfo* M = Match.Get();
	if (!M) { return LayerId; }
	const FVector2f S = G.GetLocalSize();
	const float K = FMath::Clamp(S.Y / 1080.f, 0.7f, 2.f);
	const int32 L = LayerId;
	const FSlateFontInfo F14 = Font(FMath::RoundToInt(15 * K), true), F12 = Font(FMath::RoundToInt(12 * K));
	const FLinearColor SideBlue(0.35f, 0.58f, 1.f, 1.f), RedC(1.f, 0.36f, 0.32f, 1.f);

	const float W = 520.f * K, H = 30.f * K + (Points.Num() > 0 ? 38.f * K : 0.f);
	const FVector2f P((S.X - W) * 0.5f, 14.f * K);
	PutRect(Out, L, G, P, FVector2f(W, H), FLinearColor(0.02f, 0.03f, 0.03f, 0.55f));
	PutRect(Out, L + 1, G, P, FVector2f(W, 2.f), FLinearColor(Amber.R, Amber.G, Amber.B, 0.7f));
	const int32 Win = ContactObjectives::TicketsToWin;
	PutText(Out, L + 2, G, P + FVector2f(14.f * K, 5.f * K), FString::Printf(TEXT("BLUE  %d"), M->Tickets[0]), F14, SideBlue);
	PutText(Out, L + 2, G, P + FVector2f(W - 110.f * K, 5.f * K), FString::Printf(TEXT("%d  RED"), M->Tickets[1]), F14, RedC);
	const FString Mid = M->IsOver() ? FString::Printf(TEXT("ROUND WON BY %s"), M->Winner == 0 ? TEXT("BLUE") : TEXT("RED")) : FString::Printf(TEXT("first to %d"), Win);
	PutText(Out, L + 2, G, P + FVector2f(W * 0.5f - 48.f * K, 7.f * K), Mid, F12, M->IsOver() ? Amber : Dim);
	// the points
	const int32 N = Points.Num();
	for (int32 i = 0; i < N; ++i)
	{
		const AContactCapturePoint* Pt = Points[i].Get();
		if (!Pt) { continue; }
		const float Slot = W / FMath::Max(N, 1), X = P.X + Slot * (i + 0.5f), Y = P.Y + 34.f * K;
		FLinearColor C = Pt->OwnerSide == 0 ? SideBlue : (Pt->OwnerSide == 1 ? RedC : FLinearColor(0.75f, 0.75f, 0.75f, 1.f));
		if (Pt->bContested) { C = Amber; }
		PutRect(Out, L + 2, G, FVector2f(X - 9.f * K, Y), FVector2f(18.f * K, 6.f * K), FLinearColor(1, 1, 1, 0.12f));
		const float Ctl = Pt->GetControl();   // -1 side 0 .. +1 side 1: the bar fills from the middle toward the side that is taking it
		const float Half = 9.f * K;
		if (Ctl < 0.f) { PutRect(Out, L + 3, G, FVector2f(X - Half * (-Ctl) * 1.f, Y), FVector2f(Half * (-Ctl), 6.f * K), SideBlue); }
		else if (Ctl > 0.f) { PutRect(Out, L + 3, G, FVector2f(X, Y), FVector2f(Half * Ctl, 6.f * K), RedC); }
		PutRect(Out, L + 4, G, FVector2f(X - 1.f, Y - 2.f), FVector2f(2.f, 10.f * K), C);
		FString Name = Pt->PointName.ToString();
		PutText(Out, L + 2, G, FVector2f(X - 4.f * K * FMath::Min(Name.Len(), 12) * 0.9f, Y + 8.f * K), Name.Left(14), F12, Pt->bContested ? Amber : Ink);
	}
	return L + 5;
}