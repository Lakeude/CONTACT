// CONTACT - CoreGame: the look shared by the main menu, the loadout screen and the replay viewer (Slate, built in code).
//
// The look is the chest camera's own screen: a letterboxed viewfinder with corner brackets, a REC light and a timecode, over a dark glass
// panel with an amber accent. Everything here is drawn by Slate itself (no texture assets), so it is sharp at any resolution.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateColor.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"

namespace ContactUIKit
{
	extern const FLinearColor Ink, Dim, Amber, AmberDeep, Olive, Red, Green, Blue, GlassTint;

	const FSlateBrush* White();            // a solid white brush: tint it with a colour
	const FSlateBrush* Glass();            // the dark panel
	FSlateFontInfo Font(int32 Size, bool bBold = false);
	TSharedRef<SWidget> Label(const FString& Text, int32 Size = 16, FLinearColor Color = Ink, bool bBold = false);
	TSharedRef<SWidget> LiveLabel(TFunction<FString()> Text, int32 Size = 16, FLinearColor Color = Ink, bool bBold = false);
	/** A small amber heading with a thin rule under it. */
	TSharedRef<SWidget> Heading(const FString& Text);
	/** Section label: left amber tick + tight uppercase type (VIDEO / AUDIO / CONTROLS). */
	TSharedRef<SWidget> Section(const FString& Text);
	TSharedRef<SWidget> Rule(FLinearColor Color = Amber, float Height = 1.f);
	/** A dark glass panel around some content. */
	TSharedRef<SWidget> Plate(TSharedRef<SWidget> Content, FMargin Padding = FMargin(20, 16));
	/** Glass panel with a thin amber frame — for cinematic overlays (vehicle menu, etc.). */
	TSharedRef<SWidget> FramePlate(TSharedRef<SWidget> Content, FMargin Padding = FMargin(22, 18));
	/** A click-through of the UI sound. */
	void PlayClick(float Volume = 0.6f);
	/** A wide solid button with a label, which brightens under the mouse (the main action of a page). */
	TSharedRef<SWidget> BigButton(const FString& Text, TFunction<void()> Click, float MinWidth = 220.f, bool bAmber = true);
	/** Quiet text action (Cancel): dim label, thin hover bar, no solid plate fill. */
	TSharedRef<SWidget> GhostButton(const FString& Text, TFunction<void()> Click, float MinWidth = 120.f);
}

/** Anything you can click: a menu entry, a card, a role. Draws its own highlight and slides its accent bar out when the mouse is over it. */
class SClickable : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SClickable) : _Selected(false), _Enabled(true) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
		SLATE_ATTRIBUTE(bool, Selected)
		SLATE_ATTRIBUTE(bool, Enabled)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetContent(TSharedRef<SWidget> Content);
	/** 0 (idle) to 1 (the mouse is on it), eased. */
	float GetHover() const { return Hover; }

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	FSimpleDelegate Clicked;
	TAttribute<bool> Selected;
	TAttribute<bool> Enabled;
	float Hover = 0.f;
	bool bOver = false;
	bool bPressed = false;
};

/** The chest camera's screen: letterbox bars, vignette, corner brackets, a blinking REC light, a timecode, battery and exposure read-outs, film grain. */
class SViewfinder : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SViewfinder) : _Mode(TEXT("REC")), _bBars(true) {}
		SLATE_ARGUMENT(FString, Mode)           // "REC" (blinking red dot) or "PLAY" (a play triangle)
		SLATE_ARGUMENT(bool, bBars)
		/** The timecode in seconds; unset = the time since the screen opened. */
		SLATE_ATTRIBUTE(double, Seconds)
		SLATE_ATTRIBUTE(FString, Caption)       // top right
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }

private:
	FString Mode;
	bool bBars = true;
	TAttribute<double> Seconds;
	TAttribute<FString> Caption;
	double Opened = 0.0;
};

/** A top-down sketch of a map: the roads, the levelled places with their names, both bases and every vehicle. Drawn from the layout data itself. */
class SMapSketch : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMapSketch) : _Width(600.f), _Height(300.f) {}
		SLATE_ATTRIBUTE(FName, MapId)
		SLATE_ARGUMENT(float, Width)
		SLATE_ARGUMENT(float, Height)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(W, H); }

private:
	TAttribute<FName> MapId;
	float W = 600.f, H = 300.f;
};

/** In-match tactical map: layout sketch plus team marks and teammate dots. Left-click places a mark. */
class STacticalMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STacticalMap) {}
		SLATE_ATTRIBUTE(FName, MapId)
		SLATE_ATTRIBUTE(TArray<FVector2D>, Marks)
		SLATE_ATTRIBUTE(TArray<FVector2D>, Teammates)
		SLATE_ATTRIBUTE(FVector2D, SelfAt)
		SLATE_ARGUMENT(TFunction<void(FVector2D)>, OnMark)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	bool Project(const FGeometry& G, FVector2D& OutLo, FVector2D& OutHi, double& OutScale, FVector2D& OutOrigin) const;
	TAttribute<FName> MapId;
	TAttribute<TArray<FVector2D>> Marks;
	TAttribute<TArray<FVector2D>> Teammates;
	TAttribute<FVector2D> SelfAt;
	TFunction<void(FVector2D)> OnMark;
};

/** The helicopter's instruments: the collective lever (with the hover mark), rotor speed, altitude, climb rate, airspeed, engine state and damage. */
class SHeliInstruments : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHeliInstruments) {}
		SLATE_ARGUMENT(TWeakObjectPtr<class AContactVehicle>, Heli)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) { Heli = InArgs._Heli; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }

private:
	TWeakObjectPtr<class AContactVehicle> Heli;
};

/** Ground vehicle dashboard: speedometer, tachometer, gear, brake / handbrake lamps. */
class SCarInstruments : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCarInstruments) {}
		SLATE_ARGUMENT(TWeakObjectPtr<class AContactVehicle>, Car)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) { Car = InArgs._Car; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }

private:
	TWeakObjectPtr<class AContactVehicle> Car;
};

/** The only things drawn on the infantry screen: a small marker when your round lands on a person, and (when you are hit) a red edge flash with an arrow
    toward where it came from. Both fade in a fraction of a second. Off in Settings > Controls ("Hit feedback"). */
class SHitFeedback : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHitFeedback) {}
		SLATE_ARGUMENT(TWeakObjectPtr<class APlayerController>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) { Owner = InArgs._Owner; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }

private:
	TWeakObjectPtr<class APlayerController> Owner;
};

/** Build mode: selected piece, cost, build/ammo points. Drawn only while building or when you are carrying supplies. */
class SBuildHud : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SBuildHud) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) {}
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }
};

/** Low on the screen: the progress of what you are doing to a casualty (or yourself), the breath you are holding, and a line of notice text. Drawn only when there is something to show. */
class STreatHud : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STreatHud) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) {}
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }
};

/** The round on a massive map: tickets for each side, and the capture points with who holds them. Drawn only when the map has points. */
class SObjectiveHud : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SObjectiveHud) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) {}
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.0, 10.0); }

private:
	mutable TWeakObjectPtr<class AContactMatchInfo> Match;
	mutable TArray<TWeakObjectPtr<class AContactCapturePoint>> Points;
	mutable double NextRefresh = 0.0;
};