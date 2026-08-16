#include "UI/TCGMatchHUDWidgetBase.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Framework/Application/SlateApplication.h"
#include "GameState/TCG_PresentationConstants.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "UI/TCGCardWidgetBase.h"
#include "UI/TCGCardDetailWidgetBase.h"
#include "UI/TCGHandWidgetBase.h"

namespace
{
const FLinearColor HUDInk(0.035f, 0.068f, 0.11f, 0.99f);
const FLinearColor HUDNavyRaised(0.065f, 0.12f, 0.19f, 1.0f);
const FLinearColor HUDPaper(0.955f, 0.91f, 0.82f, 0.98f);
const FLinearColor HUDAccent(0.72f, 0.38f, 0.16f, 1.0f);
const FLinearColor HUDGold(0.80f, 0.59f, 0.24f, 1.0f);
const FLinearColor HUDBrightGold(0.94f, 0.76f, 0.39f, 1.0f);
const FLinearColor HUDAetherBlue(0.30f, 0.76f, 0.98f, 1.0f);
const FLinearColor HUDAetherGlow(0.72f, 0.93f, 1.0f, 1.0f);
const FLinearColor HUDWardLostRing(0.44f, 0.37f, 0.27f, 0.48f);
const FLinearColor HUDWardLostCore(0.035f, 0.068f, 0.11f, 0.82f);
const FLinearColor HUDCardBack(0.035f, 0.068f, 0.11f, 1.0f);
const FLinearColor HUDCardBackInset(0.065f, 0.12f, 0.19f, 1.0f);
// Both centered hands use the original full-size presentation so the top and
// bottom silhouettes mirror one another around the four-zone board.
constexpr float LocalHandCardPresentationScale = 1.0f;
constexpr float LocalHandCardWidth = 146.0f * LocalHandCardPresentationScale;
constexpr float LocalHandCardHeight = 210.0f * LocalHandCardPresentationScale;
constexpr float LocalHandCardCellHeight = 242.0f * LocalHandCardPresentationScale;
constexpr float LocalHandFanMaximumDrop = 13.0f * LocalHandCardPresentationScale;
constexpr float LocalHandFanMaximumRotation = 5.0f;
constexpr float LocalHandHorizontalMargin = 34.0f;
constexpr float OpponentHandCardPresentationScale = 1.0f;
constexpr float OpponentHandCardWidth = 146.0f * OpponentHandCardPresentationScale;
constexpr float OpponentHandCardHeight = 210.0f * OpponentHandCardPresentationScale;
constexpr float OpponentHandFanMaximumDrop = 13.0f * OpponentHandCardPresentationScale;
// Match the compact deck/pile card visible on the board. A larger legacy proxy
// made draws briefly swell before settling into the hand fan.
constexpr float CompactDeckTravelWidth = 122.0f;
constexpr float CompactDeckTravelHeight = 175.0f;
constexpr float DrawCardArcControlOffset =
	130.0f * TCGPresentationMotion::CardToHandArcHeightMultiplier;
constexpr float LiveHandTrayWidth = 1120.0f;
constexpr float LocalHandTrayHeight = 280.0f;
constexpr float OpponentHandTrayHeight = 250.0f;
constexpr float OpponentHandHorizontalMargin = 34.0f;
constexpr float LiveHandCenterOffsetX = 0.0f;
constexpr float LocalHandBottomOffset = 22.0f;
constexpr float OpponentHandTopOffset = -64.0f;
constexpr float LiveHandFanBottomMargin = 8.0f;
constexpr float CentralPresentationRightOffset = 10.0f;
constexpr float CommandBarWidth = 900.0f;
constexpr float CommandBarHeight = 82.0f;
constexpr float SummaryPanelWidth = 390.0f;
constexpr float SummaryPanelHeight = 66.0f;

FSlateBrush MakeHUDRoundedBrush(const float CornerRadius, const FVector2f ImageSize = FVector2f::ZeroVector)
{
	FSlateBrush Brush;
	Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
	Brush.Tiling = ESlateBrushTileType::NoTile;
	Brush.ImageType = ESlateBrushImageType::NoImage;
	Brush.TintColor = FSlateColor(FLinearColor::White);
	Brush.SetImageSize(ImageSize);
	Brush.OutlineSettings = FSlateBrushOutlineSettings(CornerRadius);
	return Brush;
}

FSlateBrush MakeHUDChoicePanelBrush(
	const FVector2f ImageSize,
	const float FillOpacity)
{
	FSlateBrush Brush = MakeHUDRoundedBrush(8.0f, ImageSize);
	Brush.TintColor = FSlateColor(FLinearColor(HUDInk.R, HUDInk.G, HUDInk.B, FillOpacity));
	Brush.OutlineSettings = FSlateBrushOutlineSettings(
		8.0f,
		FSlateColor(HUDBrightGold),
		3.0f);
	return Brush;
}

UTextBlock* MakeHUDText(UWidgetTree& Tree, const FName Name, const float Size, const bool bBold, const FLinearColor& Color)
{
	UTextBlock* Text = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Text->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	Text->SetColorAndOpacity(FSlateColor(Color));
	return Text;
}

USizeBox* MakeHUDDiamond(UWidgetTree& Tree, const FName Name, const FLinearColor& Color)
{
	USizeBox* DiamondSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), Name);
	DiamondSize->SetWidthOverride(10.0f);
	DiamondSize->SetHeightOverride(10.0f);

	UBorder* Diamond = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	Diamond->SetBrush(MakeHUDRoundedBrush(1.5f, FVector2f(10.0f, 10.0f)));
	Diamond->SetBrushColor(Color);
	Diamond->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	Diamond->SetRenderTransformAngle(45.0f);
	DiamondSize->SetContent(Diamond);
	return DiamondSize;
}

USizeBox* MakeHUDAetherGem(UWidgetTree& Tree, const FName Name)
{
	USizeBox* GemSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), Name);
	GemSize->SetWidthOverride(18.0f);
	GemSize->SetHeightOverride(18.0f);

	UCanvasPanel* GemCanvas = Tree.ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), NAME_None);
	GemSize->SetContent(GemCanvas);

	UBorder* OuterGem = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	OuterGem->SetBrush(MakeHUDRoundedBrush(2.0f, FVector2f(13.0f, 13.0f)));
	OuterGem->SetBrushColor(HUDAetherBlue);
	OuterGem->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	OuterGem->SetRenderTransformAngle(45.0f);
	UCanvasPanelSlot* OuterSlot = GemCanvas->AddChildToCanvas(OuterGem);
	OuterSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	OuterSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	OuterSlot->SetPosition(FVector2D::ZeroVector);
	OuterSlot->SetSize(FVector2D(13.0f, 13.0f));

	UBorder* InnerGem = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	InnerGem->SetBrush(MakeHUDRoundedBrush(1.0f, FVector2f(5.0f, 5.0f)));
	InnerGem->SetBrushColor(HUDAetherGlow);
	InnerGem->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	InnerGem->SetRenderTransformAngle(45.0f);
	UCanvasPanelSlot* InnerSlot = GemCanvas->AddChildToCanvas(InnerGem);
	InnerSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	InnerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	InnerSlot->SetPosition(FVector2D::ZeroVector);
	InnerSlot->SetSize(FVector2D(5.0f, 5.0f));
	InnerSlot->SetZOrder(1);

	return GemSize;
}

USizeBox* MakeHUDWardPip(
	UWidgetTree& Tree,
	const FName Name,
	UBorder*& OutRing,
	UBorder*& OutCore)
{
	USizeBox* PipSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), Name);
	PipSize->SetWidthOverride(18.0f);
	PipSize->SetHeightOverride(18.0f);

	UCanvasPanel* PipCanvas = Tree.ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), NAME_None);
	PipSize->SetContent(PipCanvas);

	OutRing = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	OutRing->SetBrush(MakeHUDRoundedBrush(8.0f, FVector2f(16.0f, 16.0f)));
	OutRing->SetBrushColor(HUDBrightGold);
	UCanvasPanelSlot* OuterSlot = PipCanvas->AddChildToCanvas(OutRing);
	OuterSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	OuterSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	OuterSlot->SetPosition(FVector2D::ZeroVector);
	OuterSlot->SetSize(FVector2D(16.0f, 16.0f));

	OutCore = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	OutCore->SetBrush(MakeHUDRoundedBrush(5.0f, FVector2f(10.0f, 10.0f)));
	OutCore->SetBrushColor(HUDPaper);
	UCanvasPanelSlot* InnerSlot = PipCanvas->AddChildToCanvas(OutCore);
	InnerSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	InnerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	InnerSlot->SetPosition(FVector2D::ZeroVector);
	InnerSlot->SetSize(FVector2D(10.0f, 10.0f));
	InnerSlot->SetZOrder(1);

	return PipSize;
}

void RefreshHUDWardPips(
	const TArray<TObjectPtr<UBorder>>& Rings,
	const TArray<TObjectPtr<UBorder>>& Cores,
	const int32 CurrentWard)
{
	const int32 ActivePipCount = FMath::Clamp(CurrentWard, 0, Rings.Num());
	for (int32 PipIndex = 0; PipIndex < Rings.Num(); ++PipIndex)
	{
		const bool bActive = PipIndex < ActivePipCount;
		if (Rings[PipIndex])
		{
			Rings[PipIndex]->SetBrushColor(bActive ? HUDBrightGold : HUDWardLostRing);
			Rings[PipIndex]->SetRenderOpacity(bActive ? 1.0f : 0.56f);
		}
		if (Cores.IsValidIndex(PipIndex) && Cores[PipIndex])
		{
			Cores[PipIndex]->SetBrushColor(bActive ? HUDPaper : HUDWardLostCore);
			Cores[PipIndex]->SetRenderOpacity(bActive ? 1.0f : 0.44f);
		}
	}
}

FString MakePhaseTransitionSignature(const FText& PhaseText, const FText& TurnText)
{
	FString PhaseLine = PhaseText.IsEmpty()
		? TEXT("MATCH SETUP")
		: PhaseText.ToString();
	FString TurnLine = TurnText.IsEmpty()
		? TEXT("WAITING")
		: TurnText.ToString();
	PhaseLine.TrimStartAndEndInline();
	TurnLine.TrimStartAndEndInline();
	return PhaseLine + TEXT("\x1f") + TurnLine;
}

bool IsRoundDrawPresentationReason(const ETCGDrawPresentationReason Reason)
{
	return Reason == ETCGDrawPresentationReason::OpeningHand
		|| Reason == ETCGDrawPresentationReason::PlacementTurn;
}

struct FCardTravelStyleParameters
{
	float MaximumArcHeight = 95.0f;
	float SideBend = 12.0f;
	float AnticipationFraction = 0.10f;
	float AnticipationDistance = 10.0f;
	float AnticipationLift = 8.0f;
	float AnticipationScale = 0.025f;
	float FlightRotationDegrees = 10.0f;
	float FlightScale = 0.06f;
	/** Monotonic time remap that lets the card linger around its flight apex. */
	float ApexDwellStrength = 0.0f;
	float OpacityDip = 0.0f;
	float InitialOpacity = 1.0f;
	float ImpactScale = 0.04f;
	float ImpactGlow = 0.45f;
};

float RemapCardTravelAlphaForApexDwell(
	const float SmoothedAlpha,
	const float DwellStrength)
{
	return FMath::Clamp(
		SmoothedAlpha
			+ ((FMath::Clamp(DwellStrength, 0.0f, 0.99f) / (2.0f * PI))
				* FMath::Sin(2.0f * PI * SmoothedAlpha)),
		0.0f,
		1.0f);
}

FCardTravelStyleParameters GetCardTravelStyleParameters(
	const ETCGCardTravelVisualStyle VisualStyle)
{
	FCardTravelStyleParameters Parameters;
	switch (VisualStyle)
	{
	case ETCGCardTravelVisualStyle::PlayToField:
		Parameters.MaximumArcHeight = 150.0f;
		Parameters.SideBend = 18.0f;
		Parameters.AnticipationFraction = 0.12f;
		Parameters.AnticipationDistance = 14.0f;
		Parameters.AnticipationLift = 12.0f;
		Parameters.FlightRotationDegrees = 8.0f;
		Parameters.FlightScale = 0.09f;
		Parameters.ApexDwellStrength = 0.65f;
		Parameters.ImpactScale = 0.065f;
		Parameters.ImpactGlow = 0.72f;
		break;

	case ETCGCardTravelVisualStyle::Discard:
		Parameters.MaximumArcHeight = 72.0f;
		Parameters.SideBend = 26.0f;
		Parameters.AnticipationFraction = 0.09f;
		Parameters.AnticipationDistance = 9.0f;
		Parameters.FlightRotationDegrees = 18.0f;
		Parameters.FlightScale = 0.045f;
		Parameters.OpacityDip = 0.08f;
		Parameters.ImpactScale = 0.035f;
		Parameters.ImpactGlow = 0.30f;
		break;

	case ETCGCardTravelVisualStyle::Destroyed:
		Parameters.MaximumArcHeight = 105.0f;
		Parameters.SideBend = 34.0f;
		Parameters.AnticipationFraction = 0.14f;
		Parameters.AnticipationDistance = 16.0f;
		Parameters.AnticipationLift = 5.0f;
		Parameters.AnticipationScale = 0.07f;
		Parameters.FlightRotationDegrees = 30.0f;
		Parameters.FlightScale = 0.08f;
		Parameters.OpacityDip = 0.16f;
		Parameters.ImpactScale = 0.045f;
		Parameters.ImpactGlow = 0.35f;
		break;

	case ETCGCardTravelVisualStyle::Mill:
		Parameters.MaximumArcHeight = 56.0f;
		Parameters.SideBend = 10.0f;
		Parameters.AnticipationFraction = 0.0f;
		Parameters.AnticipationDistance = 0.0f;
		Parameters.AnticipationLift = 0.0f;
		Parameters.AnticipationScale = 0.0f;
		Parameters.FlightRotationDegrees = 13.0f;
		Parameters.FlightScale = 0.025f;
		Parameters.OpacityDip = 0.05f;
		Parameters.InitialOpacity = 0.76f;
		Parameters.ImpactScale = 0.025f;
		Parameters.ImpactGlow = 0.24f;
		break;

	case ETCGCardTravelVisualStyle::Banish:
		Parameters.MaximumArcHeight = 145.0f;
		Parameters.SideBend = 38.0f;
		Parameters.AnticipationFraction = 0.10f;
		Parameters.AnticipationDistance = 12.0f;
		Parameters.AnticipationLift = 14.0f;
		Parameters.FlightRotationDegrees = 36.0f;
		Parameters.FlightScale = 0.13f;
		Parameters.OpacityDip = 0.28f;
		Parameters.ImpactScale = 0.055f;
		Parameters.ImpactGlow = 0.82f;
		break;

	case ETCGCardTravelVisualStyle::ReturnToHand:
		Parameters.MaximumArcHeight = 138.0f;
		Parameters.SideBend = 20.0f;
		Parameters.AnticipationFraction = 0.07f;
		Parameters.AnticipationDistance = 8.0f;
		Parameters.AnticipationLift = 10.0f;
		Parameters.FlightRotationDegrees = 10.0f;
		Parameters.FlightScale = 0.10f;
		Parameters.ImpactScale = 0.045f;
		Parameters.ImpactGlow = 0.50f;
		break;

	case ETCGCardTravelVisualStyle::Recover:
		Parameters.MaximumArcHeight = 152.0f;
		Parameters.SideBend = 24.0f;
		Parameters.AnticipationFraction = 0.06f;
		Parameters.AnticipationDistance = 7.0f;
		Parameters.AnticipationLift = 16.0f;
		Parameters.FlightRotationDegrees = 12.0f;
		Parameters.FlightScale = 0.13f;
		Parameters.InitialOpacity = 0.62f;
		Parameters.ImpactScale = 0.055f;
		Parameters.ImpactGlow = 0.66f;
		break;

	case ETCGCardTravelVisualStyle::Revive:
		Parameters.MaximumArcHeight = 150.0f;
		Parameters.SideBend = 18.0f;
		Parameters.AnticipationFraction = 0.10f;
		Parameters.AnticipationDistance = 10.0f;
		Parameters.AnticipationLift = 20.0f;
		Parameters.FlightRotationDegrees = 10.0f;
		Parameters.FlightScale = 0.17f;
		Parameters.InitialOpacity = 0.58f;
		Parameters.ImpactScale = 0.085f;
		Parameters.ImpactGlow = 0.92f;
		break;

	case ETCGCardTravelVisualStyle::Attach:
		Parameters.MaximumArcHeight = 48.0f;
		Parameters.SideBend = 8.0f;
		Parameters.AnticipationFraction = 0.07f;
		Parameters.AnticipationDistance = 6.0f;
		Parameters.AnticipationLift = 6.0f;
		Parameters.FlightRotationDegrees = 8.0f;
		Parameters.FlightScale = 0.035f;
		Parameters.OpacityDip = 0.10f;
		Parameters.ImpactScale = 0.025f;
		Parameters.ImpactGlow = 0.38f;
		break;

	case ETCGCardTravelVisualStyle::Generic:
	default:
		break;
	}

	return Parameters;
}

bool GetHUDWidgetViewportPresentationAnchor(
	const UWidget* Widget,
	FVector2D& OutViewportCenter,
	FVector2D& OutViewportSize)
{
	OutViewportCenter = FVector2D::ZeroVector;
	OutViewportSize = FVector2D::ZeroVector;
	if (!Widget || !Widget->IsVisible())
	{
		return false;
	}

	const FGeometry& Geometry = Widget->GetCachedGeometry();
	const FVector2D LocalSize = Geometry.GetLocalSize();
	if (LocalSize.X <= 1.0f || LocalSize.Y <= 1.0f)
	{
		return false;
	}

	FVector2D UnusedPixelPosition;
	FVector2D ViewportOrigin;
	FVector2D ViewportXAxis;
	FVector2D ViewportYAxis;
	FVector2D ViewportCenter;
	UObject* WorldContext = const_cast<UWidget*>(Widget);
	USlateBlueprintLibrary::AbsoluteToViewport(
		WorldContext,
		Geometry.LocalToAbsolute(FVector2D::ZeroVector),
		UnusedPixelPosition,
		ViewportOrigin);
	USlateBlueprintLibrary::AbsoluteToViewport(
		WorldContext,
		Geometry.LocalToAbsolute(FVector2D(LocalSize.X, 0.0f)),
		UnusedPixelPosition,
		ViewportXAxis);
	USlateBlueprintLibrary::AbsoluteToViewport(
		WorldContext,
		Geometry.LocalToAbsolute(FVector2D(0.0f, LocalSize.Y)),
		UnusedPixelPosition,
		ViewportYAxis);
	USlateBlueprintLibrary::AbsoluteToViewport(
		WorldContext,
		Geometry.LocalToAbsolute(LocalSize * 0.5f),
		UnusedPixelPosition,
		ViewportCenter);

	OutViewportCenter = ViewportCenter;
	OutViewportSize = FVector2D(
		FVector2D::Distance(ViewportOrigin, ViewportXAxis),
		FVector2D::Distance(ViewportOrigin, ViewportYAxis));
	return OutViewportSize.X > 1.0f && OutViewportSize.Y > 1.0f;
}

void ConfigureCanvasSlot(
	UCanvasPanelSlot& Slot,
	const FAnchors& Anchors,
	const FVector2D& Alignment,
	const FVector2D& Position,
	const FVector2D& Size)
{
	Slot.SetAnchors(Anchors);
	Slot.SetAlignment(Alignment);
	Slot.SetPosition(Position);
	Slot.SetSize(Size);
}
}

TSharedRef<SWidget> UTCGMatchHUDWidgetBase::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		bUsingNativeLayout = true;
		SetVisibility(ESlateVisibility::SelfHitTestInvisible);

		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("NativeHUDCanvas"));
		RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativeHUDCanvas = RootCanvas;
		WidgetTree->RootWidget = RootCanvas;

		NativePhaseStrip_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativePhasePanel"));
		// The strip itself is decorative, but its End Turn child must remain clickable.
		NativePhaseStrip_Border->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativePhaseStrip_Border->SetBrush(MakeHUDRoundedBrush(10.0f, FVector2f(CommandBarWidth, CommandBarHeight)));
		NativePhaseStrip_Border->SetBrushColor(HUDGold);
		NativePhaseStrip_Border->SetPadding(FMargin(2.0f));
		NativePhaseStrip_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativePhaseStrip_Border->SetRenderOpacity(
			bPhaseStripHiddenForBattle ? 0.0f : 1.0f);
		UCanvasPanelSlot* PhaseCanvasSlot = RootCanvas->AddChildToCanvas(NativePhaseStrip_Border);
		// Keep the strip on the projected board axis so it overhangs the four
		// field columns evenly between the two side rails.
		ConfigureCanvasSlot(*PhaseCanvasSlot, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D(CentralPresentationRightOffset, 0.0f), FVector2D(CommandBarWidth, CommandBarHeight));
		PhaseCanvasSlot->SetZOrder(10);

		UBorder* PhaseInset = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativePhaseInset"));
		PhaseInset->SetBrush(MakeHUDRoundedBrush(8.0f));
		PhaseInset->SetBrushColor(HUDInk);
		PhaseInset->SetPadding(FMargin(14.0f, 10.0f));
		NativePhaseStrip_Border->SetContent(PhaseInset);

		UHorizontalBox* PhaseRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativePhaseRow"));
		PhaseInset->SetContent(PhaseRow);

		UHorizontalBoxSlot* LeftDiamondSlot = PhaseRow->AddChildToHorizontalBox(
			MakeHUDDiamond(*WidgetTree, TEXT("NativePhaseLeftDiamond"), HUDBrightGold));
		LeftDiamondSlot->SetVerticalAlignment(VAlign_Center);
		LeftDiamondSlot->SetPadding(FMargin(1.0f, 0.0f, 13.0f, 0.0f));

		// The left badge is the phase indicator itself. It intentionally contains
		// no round counter because matches no longer have a round limit.
		NativePhase_Text = MakeHUDText(*WidgetTree, TEXT("NativePhaseText"), 11.0f, true, HUDPaper);
		NativePhase_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		NativePhase_Text->SetJustification(ETextJustify::Center);
		NativePhase_Text->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		UBorder* PhaseLabelBadge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativePhaseLabelBadge"));
		PhaseLabelBadge->SetBrush(MakeHUDRoundedBrush(4.0f));
		PhaseLabelBadge->SetBrushColor(HUDNavyRaised);
		PhaseLabelBadge->SetPadding(FMargin(12.0f, 9.0f));
		PhaseLabelBadge->SetContent(NativePhase_Text);
		USizeBox* PhaseBadgeSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativePhaseBadgeSize"));
		PhaseBadgeSize->SetWidthOverride(92.0f);
		PhaseBadgeSize->SetContent(PhaseLabelBadge);
		UHorizontalBoxSlot* PhaseLabelSlot = PhaseRow->AddChildToHorizontalBox(PhaseBadgeSize);
		PhaseLabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		PhaseLabelSlot->SetVerticalAlignment(VAlign_Center);
		PhaseLabelSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));

		UBorder* TurnCountBadge = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeTurnCountBadge"));
		TurnCountBadge->SetBrush(MakeHUDRoundedBrush(5.0f));
		TurnCountBadge->SetBrushColor(HUDNavyRaised);
		TurnCountBadge->SetPadding(FMargin(9.0f, 8.0f));
		NativeTurnCount_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeTurnCountText"), 9.0f, true, HUDBrightGold);
		NativeTurnCount_Text->SetJustification(ETextJustify::Center);
		TurnCountBadge->SetContent(NativeTurnCount_Text);
		UHorizontalBoxSlot* TurnCountSlot = PhaseRow->AddChildToHorizontalBox(TurnCountBadge);
		TurnCountSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		TurnCountSlot->SetVerticalAlignment(VAlign_Center);
		TurnCountSlot->SetPadding(FMargin(0.0f, 0.0f, 7.0f, 0.0f));

		auto AddPlayerReadout = [this, PhaseRow](
			const FName BaseName,
			const FText& Label,
			TObjectPtr<UTextBlock>& OutAetherText,
			TArray<TObjectPtr<UBorder>>& OutRings,
			TArray<TObjectPtr<UBorder>>& OutCores)
		{
			UBorder* ReadoutBorder = WidgetTree->ConstructWidget<UBorder>(
				UBorder::StaticClass(),
				FName(*(BaseName.ToString() + TEXT("Badge"))));
			ReadoutBorder->SetBrush(MakeHUDRoundedBrush(5.0f));
			ReadoutBorder->SetBrushColor(HUDNavyRaised);
			ReadoutBorder->SetPadding(FMargin(7.0f, 7.0f));

			UHorizontalBox* ReadoutRow = WidgetTree->ConstructWidget<UHorizontalBox>(
				UHorizontalBox::StaticClass(),
				FName(*(BaseName.ToString() + TEXT("Row"))));
			ReadoutBorder->SetContent(ReadoutRow);
			UTextBlock* ReadoutLabel = MakeHUDText(
				*WidgetTree,
				FName(*(BaseName.ToString() + TEXT("Label"))),
				8.0f,
				true,
				HUDBrightGold);
			ReadoutLabel->SetText(Label);
			UHorizontalBoxSlot* ReadoutLabelSlot = ReadoutRow->AddChildToHorizontalBox(ReadoutLabel);
			ReadoutLabelSlot->SetVerticalAlignment(VAlign_Center);
			ReadoutLabelSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 0.0f));

			UHorizontalBoxSlot* AetherGemSlot = ReadoutRow->AddChildToHorizontalBox(
				MakeHUDAetherGem(
					*WidgetTree,
					FName(*(BaseName.ToString() + TEXT("AetherGem")))));
			AetherGemSlot->SetVerticalAlignment(VAlign_Center);
			AetherGemSlot->SetPadding(FMargin(0.0f, 0.0f, 3.0f, 0.0f));

			OutAetherText = MakeHUDText(
				*WidgetTree,
				FName(*(BaseName.ToString() + TEXT("AetherValue"))),
				9.0f,
				true,
				HUDPaper);
			OutAetherText->SetJustification(ETextJustify::Center);
			UHorizontalBoxSlot* AetherValueSlot = ReadoutRow->AddChildToHorizontalBox(OutAetherText);
			AetherValueSlot->SetVerticalAlignment(VAlign_Center);
			AetherValueSlot->SetPadding(FMargin(0.0f, 0.0f, 5.0f, 0.0f));

			OutRings.Reset();
			OutCores.Reset();
			for (int32 PipIndex = 0; PipIndex < 3; ++PipIndex)
			{
				UBorder* PipRing = nullptr;
				UBorder* PipCore = nullptr;
				USizeBox* Pip = MakeHUDWardPip(
					*WidgetTree,
					FName(*FString::Printf(TEXT("%sPip%d"), *BaseName.ToString(), PipIndex + 1)),
					PipRing,
					PipCore);
				OutRings.Add(PipRing);
				OutCores.Add(PipCore);
				UHorizontalBoxSlot* PipSlot = ReadoutRow->AddChildToHorizontalBox(Pip);
				PipSlot->SetVerticalAlignment(VAlign_Center);
				PipSlot->SetPadding(FMargin(0.0f, 0.0f, PipIndex < 2 ? 2.0f : 0.0f, 0.0f));
			}

			UHorizontalBoxSlot* ReadoutSlot = PhaseRow->AddChildToHorizontalBox(ReadoutBorder);
			ReadoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
			ReadoutSlot->SetVerticalAlignment(VAlign_Center);
			ReadoutSlot->SetPadding(FMargin(0.0f, 0.0f, 7.0f, 0.0f));
		};

		AddPlayerReadout(
			TEXT("NativeOpponentWard"),
			NSLOCTEXT("TCGNativeHUD", "OpponentWardLabel", "OPP"),
			NativeOpponentAether_Text,
			NativeOpponentWardOuterPips,
			NativeOpponentWardInnerPips);
		AddPlayerReadout(
			TEXT("NativeLocalWard"),
			NSLOCTEXT("TCGNativeHUD", "LocalWardLabel", "YOU"),
			NativeLocalAether_Text,
			NativeLocalWardOuterPips,
			NativeLocalWardInnerPips);

		USizeBox* PhaseFlexibleSpace = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativePhaseFlexibleSpace"));
		UHorizontalBoxSlot* PhaseFlexibleSpaceSlot = PhaseRow->AddChildToHorizontalBox(PhaseFlexibleSpace);
		PhaseFlexibleSpaceSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UBorder* TurnBadge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeTurnBadge"));
		TurnBadge->SetBrush(MakeHUDRoundedBrush(4.0f));
		TurnBadge->SetBrushColor(HUDAccent);
		TurnBadge->SetPadding(FMargin(12.0f, 10.0f));
		NativeTurnPlayer_Text = MakeHUDText(*WidgetTree, TEXT("NativeTurnPlayerText"), 10.0f, true, FLinearColor::White);
		NativeTurnPlayer_Text->SetJustification(ETextJustify::Center);
		TurnBadge->SetContent(NativeTurnPlayer_Text);
		UHorizontalBoxSlot* TurnBadgeSlot = PhaseRow->AddChildToHorizontalBox(TurnBadge);
		TurnBadgeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		TurnBadgeSlot->SetVerticalAlignment(VAlign_Center);
		TurnBadgeSlot->SetPadding(FMargin(8.0f, 0.0f, 8.0f, 0.0f));

		NativeEndTurn_GlowBorder = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeEndTurnGlow"));
		NativeEndTurn_GlowBorder->SetBrush(MakeHUDRoundedBrush(6.0f));
		NativeEndTurn_GlowBorder->SetBrushColor(FLinearColor::Transparent);
		NativeEndTurn_GlowBorder->SetPadding(FMargin(2.0f));
		NativeEndTurn_GlowBorder->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));

		NativeEndTurn_Button = WidgetTree->ConstructWidget<UButton>(
			UButton::StaticClass(), TEXT("NativeEndTurn"));
		NativeEndTurn_Button->SetVisibility(ESlateVisibility::Collapsed);
		// UButton's default brushes are grey, which multiplies and dulls a gold
		// BackgroundColor. White rounded brushes preserve the intended palette.
		const FSlateBrush EndTurnNormalBrush = MakeHUDRoundedBrush(4.0f);
		FSlateBrush EndTurnHoveredBrush = MakeHUDRoundedBrush(4.0f);
		EndTurnHoveredBrush.TintColor = FSlateColor(FLinearColor(1.0f, 0.98f, 0.90f, 1.0f));
		FSlateBrush EndTurnPressedBrush = MakeHUDRoundedBrush(4.0f);
		EndTurnPressedBrush.TintColor = FSlateColor(FLinearColor(0.86f, 0.86f, 0.86f, 1.0f));
		FSlateBrush EndTurnDisabledBrush = MakeHUDRoundedBrush(4.0f);
		EndTurnDisabledBrush.TintColor = FSlateColor(FLinearColor::White);
		FButtonStyle EndTurnStyle;
		EndTurnStyle
			.SetNormal(EndTurnNormalBrush)
			.SetHovered(EndTurnHoveredBrush)
			.SetPressed(EndTurnPressedBrush)
			.SetDisabled(EndTurnDisabledBrush);
		NativeEndTurn_Button->SetStyle(EndTurnStyle);
		NativeEndTurn_Button->SetBackgroundColor(HUDBrightGold);
		NativeEndTurn_Button->OnClicked.AddUniqueDynamic(
			this,
			&UTCGMatchHUDWidgetBase::HandleEndTurnClicked);
		NativeEndTurn_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeEndTurnText"), 10.0f, true, HUDInk);
		NativeEndTurn_Text->SetText(NSLOCTEXT("TCGNativeHUD", "EndTurn", "END TURN"));
		NativeEndTurn_Text->SetJustification(ETextJustify::Center);
		UBorder* EndTurnPadding = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeEndTurnPadding"));
		EndTurnPadding->SetBrushColor(FLinearColor::Transparent);
		EndTurnPadding->SetPadding(FMargin(14.0f, 8.0f));
		EndTurnPadding->SetContent(NativeEndTurn_Text);
		NativeEndTurn_Button->AddChild(EndTurnPadding);
		NativeEndTurn_GlowBorder->SetContent(NativeEndTurn_Button);
		UHorizontalBoxSlot* EndTurnSlot = PhaseRow->AddChildToHorizontalBox(NativeEndTurn_GlowBorder);
		EndTurnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		EndTurnSlot->SetVerticalAlignment(VAlign_Center);

		UHorizontalBoxSlot* RightDiamondSlot = PhaseRow->AddChildToHorizontalBox(
			MakeHUDDiamond(*WidgetTree, TEXT("NativePhaseRightDiamond"), HUDBrightGold));
		RightDiamondSlot->SetVerticalAlignment(VAlign_Center);
		RightDiamondSlot->SetPadding(FMargin(13.0f, 0.0f, 1.0f, 0.0f));

		UBorder* OpponentPanel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeOpponentSummary"));
		OpponentPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
		OpponentPanel->SetBrush(MakeHUDRoundedBrush(8.0f, FVector2f(SummaryPanelWidth, SummaryPanelHeight)));
		OpponentPanel->SetBrushColor(HUDGold);
		OpponentPanel->SetPadding(FMargin(2.0f));
		UCanvasPanelSlot* OpponentSlot = RootCanvas->AddChildToCanvas(OpponentPanel);
		ConfigureCanvasSlot(*OpponentSlot, FAnchors(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(22.0f, 22.0f), FVector2D(SummaryPanelWidth, SummaryPanelHeight));
		UBorder* OpponentInset = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeOpponentSummaryInset"));
		OpponentInset->SetBrush(MakeHUDRoundedBrush(6.0f));
		OpponentInset->SetBrushColor(HUDPaper);
		OpponentInset->SetPadding(FMargin(12.0f, 8.0f));
		OpponentPanel->SetContent(OpponentInset);

		UHorizontalBox* OpponentSummaryRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeOpponentSummaryRow"));
		OpponentInset->SetContent(OpponentSummaryRow);
		UHorizontalBoxSlot* OpponentDiamondSlot = OpponentSummaryRow->AddChildToHorizontalBox(
			MakeHUDDiamond(*WidgetTree, TEXT("NativeOpponentDiamond"), HUDGold));
		OpponentDiamondSlot->SetVerticalAlignment(VAlign_Center);
		OpponentDiamondSlot->SetPadding(FMargin(2.0f, 0.0f, 12.0f, 0.0f));

		NativeOpponentCounts_Text = MakeHUDText(*WidgetTree, TEXT("NativeOpponentCounts"), 10.0f, true, HUDInk);
		NativeOpponentCounts_Text->SetAutoWrapText(true);
		NativeOpponentCounts_Text->SetLineHeightPercentage(1.04f);
		UHorizontalBoxSlot* OpponentCountsSlot = OpponentSummaryRow->AddChildToHorizontalBox(NativeOpponentCounts_Text);
		OpponentCountsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		OpponentCountsSlot->SetVerticalAlignment(VAlign_Center);

		// Opponent cards are normally constructed from the public count only. A
		// separate effect-presentation event may replace exactly one back with the
		// activating card; it never supplies identities for the remaining hand.
		NativeOpponentHand_ScaleBox = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), TEXT("NativeOpponentHandScale"));
		NativeOpponentHand_ScaleBox->SetVisibility(ESlateVisibility::Collapsed);
		NativeOpponentHand_ScaleBox->SetStretch(EStretch::ScaleToFit);
		NativeOpponentHand_ScaleBox->SetStretchDirection(EStretchDirection::DownOnly);
		UCanvasPanelSlot* OpponentHandSlot = RootCanvas->AddChildToCanvas(NativeOpponentHand_ScaleBox);
		ConfigureCanvasSlot(
			*OpponentHandSlot,
			FAnchors(0.5f, 0.0f),
			FVector2D(0.5f, 0.0f),
			FVector2D(LiveHandCenterOffsetX, OpponentHandTopOffset),
			FVector2D(LiveHandTrayWidth, OpponentHandTrayHeight));
		OpponentHandSlot->SetZOrder(5);

		USizeBox* OpponentHandDesignSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), TEXT("NativeOpponentHandDesignSize"));
		OpponentHandDesignSize->SetWidthOverride(LiveHandTrayWidth);
		OpponentHandDesignSize->SetHeightOverride(OpponentHandTrayHeight);
		OpponentHandDesignSize->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeOpponentHand_ScaleBox->SetContent(OpponentHandDesignSize);

		NativeOpponentHand_Row = WidgetTree->ConstructWidget<UCanvasPanel>(
			UCanvasPanel::StaticClass(), TEXT("NativeOpponentHandRow"));
		NativeOpponentHand_Row->SetVisibility(ESlateVisibility::HitTestInvisible);
		OpponentHandDesignSize->SetContent(NativeOpponentHand_Row);

		UBorder* LocalPanel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeLocalSummary"));
		LocalPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
		LocalPanel->SetBrush(MakeHUDRoundedBrush(8.0f, FVector2f(SummaryPanelWidth, SummaryPanelHeight)));
		LocalPanel->SetBrushColor(HUDGold);
		LocalPanel->SetPadding(FMargin(2.0f));
		UCanvasPanelSlot* LocalSlot = RootCanvas->AddChildToCanvas(LocalPanel);
		// Mirror the opposing summary across the viewport. This keeps it clear of
		// the centered opponent fan and gives both count rails inspector width.
		ConfigureCanvasSlot(*LocalSlot, FAnchors(1.0f, 0.0f), FVector2D(1.0f, 0.0f), FVector2D(-22.0f, 22.0f), FVector2D(SummaryPanelWidth, SummaryPanelHeight));
		UBorder* LocalInset = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeLocalSummaryInset"));
		LocalInset->SetBrush(MakeHUDRoundedBrush(6.0f));
		LocalInset->SetBrushColor(HUDInk);
		LocalInset->SetPadding(FMargin(12.0f, 8.0f));
		LocalPanel->SetContent(LocalInset);

		UHorizontalBox* LocalSummaryRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeLocalSummaryRow"));
		LocalInset->SetContent(LocalSummaryRow);
		NativeLocalCounts_Text = MakeHUDText(*WidgetTree, TEXT("NativeLocalCounts"), 10.0f, true, HUDPaper);
		NativeLocalCounts_Text->SetAutoWrapText(true);
		NativeLocalCounts_Text->SetLineHeightPercentage(1.04f);
		NativeLocalCounts_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* LocalCountsSlot = LocalSummaryRow->AddChildToHorizontalBox(NativeLocalCounts_Text);
		LocalCountsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LocalCountsSlot->SetVerticalAlignment(VAlign_Center);

		UHorizontalBoxSlot* LocalDiamondSlot = LocalSummaryRow->AddChildToHorizontalBox(
			MakeHUDDiamond(*WidgetTree, TEXT("NativeLocalDiamond"), HUDBrightGold));
		LocalDiamondSlot->SetVerticalAlignment(VAlign_Center);
		LocalDiamondSlot->SetPadding(FMargin(12.0f, 0.0f, 2.0f, 0.0f));

		UTCGCardDetailWidgetBase* NativeDetail = WidgetTree->ConstructWidget<UTCGCardDetailWidgetBase>(
			UTCGCardDetailWidgetBase::StaticClass(), TEXT("NativeCardDetail"));
		NativeDetail->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		UCanvasPanelSlot* DetailSlot = RootCanvas->AddChildToCanvas(NativeDetail);
		ConfigureCanvasSlot(*DetailSlot, FAnchors(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FVector2D(22.0f, 168.0f), FVector2D(390.0f, 620.0f));
		// Keep the inspector readable while a card-pile browser is open. The modal
		// backdrop still owns every area outside the tray and this left-side panel.
		DetailSlot->SetZOrder(104);

		NativeManualActivation_Button = WidgetTree->ConstructWidget<UButton>(
			UButton::StaticClass(), TEXT("NativeManualActivation"));
		NativeManualActivation_Button->SetVisibility(ESlateVisibility::Collapsed);
		NativeManualActivation_Button->SetBackgroundColor(HUDGold);
		NativeManualActivation_Button->OnClicked.AddUniqueDynamic(
			this,
			&UTCGMatchHUDWidgetBase::HandleManualActivationClicked);
		NativeManualActivation_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeManualActivationText"), 11.0f, true, HUDInk);
		NativeManualActivation_Text->SetText(
			NSLOCTEXT("TCGNativeHUD", "ActivateCardEffect", "ACTIVATE EFFECT"));
		NativeManualActivation_Text->SetJustification(ETextJustify::Center);
		NativeManualActivation_Button->AddChild(NativeManualActivation_Text);
		UCanvasPanelSlot* ManualActivationSlot = RootCanvas->AddChildToCanvas(
			NativeManualActivation_Button);
		ConfigureCanvasSlot(
			*ManualActivationSlot,
			FAnchors(0.0f, 0.0f),
			FVector2D(0.0f, 0.0f),
			FVector2D(48.0f, 725.0f),
			FVector2D(338.0f, 42.0f));
		ManualActivationSlot->SetZOrder(107);

		UTCGHandWidgetBase* NativeHand = WidgetTree->ConstructWidget<UTCGHandWidgetBase>(
			UTCGHandWidgetBase::StaticClass(), TEXT("NativeHand"));
		NativeHand->SetCompactPresentation(true);
		NativeHand->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		UCanvasPanelSlot* HandSlot = RootCanvas->AddChildToCanvas(NativeHand);
		// Mirror the opponent fan on the true viewport centre. The positive bottom
		// offset leaves the same slight off-screen crop as the original layout.
		ConfigureCanvasSlot(
			*HandSlot,
			FAnchors(0.5f, 1.0f),
			FVector2D(0.5f, 1.0f),
			FVector2D(LiveHandCenterOffsetX, LocalHandBottomOffset),
			FVector2D(LiveHandTrayWidth, LocalHandTrayHeight));
		HandSlot->SetZOrder(15);

		BindHandWidget(NativeHand);
		BindCardDetailWidget(NativeDetail);

		NativeBattleCue_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeBattleCue"));
		NativeBattleCue_Border->SetVisibility(ESlateVisibility::Collapsed);
		NativeBattleCue_Border->SetBrush(MakeHUDRoundedBrush(5.0f));
		NativeBattleCue_Border->SetBrushColor(HUDAccent);
		NativeBattleCue_Border->SetPadding(FMargin(18.0f, 7.0f));
		UCanvasPanelSlot* BattleCueSlot = RootCanvas->AddChildToCanvas(NativeBattleCue_Border);
		ConfigureCanvasSlot(*BattleCueSlot, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D(CentralPresentationRightOffset, 68.0f), FVector2D(500.0f, 38.0f));
		BattleCueSlot->SetZOrder(20);
		NativeBattleCue_Text = MakeHUDText(*WidgetTree, TEXT("NativeBattleCueText"), 11.0f, true, FLinearColor::White);
		NativeBattleCue_Text->SetJustification(ETextJustify::Center);
		NativeBattleCue_Border->SetContent(NativeBattleCue_Text);

		NativeActionCue_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeActionCue"));
		NativeActionCue_Border->SetVisibility(ESlateVisibility::Collapsed);
		NativeActionCue_Border->SetBrush(MakeHUDRoundedBrush(8.0f));
		NativeActionCue_Border->SetBrushColor(HUDInk);
		NativeActionCue_Border->SetPadding(FMargin(22.0f, 12.0f));
		UCanvasPanelSlot* ActionCueSlot = RootCanvas->AddChildToCanvas(NativeActionCue_Border);
		ConfigureCanvasSlot(
			*ActionCueSlot,
			FAnchors(0.5f, 0.5f),
			FVector2D(0.5f, 0.5f),
			FVector2D(CentralPresentationRightOffset, 0.0f),
			FVector2D(560.0f, 96.0f));
		ActionCueSlot->SetZOrder(80);

		UVerticalBox* ActionCueColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NativeActionCueColumn"));
		NativeActionCue_Border->SetContent(ActionCueColumn);
		NativeActionCueHeading_Text = MakeHUDText(*WidgetTree, TEXT("NativeActionCueHeading"), 21.0f, true, FLinearColor::White);
		NativeActionCueHeading_Text->SetJustification(ETextJustify::Center);
		NativeActionCueHeading_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		UVerticalBoxSlot* ActionHeadingSlot = ActionCueColumn->AddChildToVerticalBox(NativeActionCueHeading_Text);
		ActionHeadingSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ActionHeadingSlot->SetHorizontalAlignment(HAlign_Fill);
		ActionHeadingSlot->SetVerticalAlignment(VAlign_Center);

		NativeActionCueDetail_Text = MakeHUDText(*WidgetTree, TEXT("NativeActionCueDetail"), 11.0f, true, FLinearColor(1.0f, 1.0f, 1.0f, 0.76f));
		NativeActionCueDetail_Text->SetJustification(ETextJustify::Center);
		NativeActionCueDetail_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		UVerticalBoxSlot* ActionDetailSlot = ActionCueColumn->AddChildToVerticalBox(NativeActionCueDetail_Text);
		ActionDetailSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ActionDetailSlot->SetHorizontalAlignment(HAlign_Fill);
		ActionDetailSlot->SetVerticalAlignment(VAlign_Center);
		ActionDetailSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));

		NativeCardBrowserBackdrop = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("NativeCardBrowserBackdrop"));
		NativeCardBrowserBackdrop->SetVisibility(ESlateVisibility::Collapsed);
		NativeCardBrowserBackdrop->SetBackgroundColor(FLinearColor(0.015f, 0.02f, 0.035f, 0.76f));
		NativeCardBrowserBackdrop->OnClicked.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleCardBrowserBackdropClicked);
		UCanvasPanelSlot* BackdropSlot = RootCanvas->AddChildToCanvas(NativeCardBrowserBackdrop);
		BackdropSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		BackdropSlot->SetOffsets(FMargin(0.0f));
		BackdropSlot->SetZOrder(100);

		UBorder* BrowserFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeCardBrowserFrame"));
		BrowserFrame->SetVisibility(ESlateVisibility::Collapsed);
		BrowserFrame->SetBrush(MakeHUDRoundedBrush(8.0f, FVector2f(820.0f, 320.0f)));
		BrowserFrame->SetBrushColor(HUDGold);
		BrowserFrame->SetPadding(FMargin(4.0f));
		NativeCardBrowserFrame = BrowserFrame;
		UCanvasPanelSlot* BrowserFrameSlot = RootCanvas->AddChildToCanvas(BrowserFrame);
		ConfigureCanvasSlot(*BrowserFrameSlot, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D::ZeroVector, FVector2D(820.0f, 320.0f));
		BrowserFrameSlot->SetZOrder(101);

		CardBrowserWidget = WidgetTree->ConstructWidget<UTCGHandWidgetBase>(
			UTCGHandWidgetBase::StaticClass(), TEXT("NativeCardBrowser"));
		CardBrowserWidget->SetVisibility(ESlateVisibility::Collapsed);
		CardBrowserWidget->OnHandCardSelected.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleCardBrowserCardSelected);
		CardBrowserWidget->OnHandCardHoverChanged.AddUniqueDynamic(
			this,
			&UTCGMatchHUDWidgetBase::HandleCardBrowserCardHoverChanged);
		UCanvasPanelSlot* BrowserTraySlot = RootCanvas->AddChildToCanvas(CardBrowserWidget);
		ConfigureCanvasSlot(*BrowserTraySlot, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D::ZeroVector, FVector2D(800.0f, 300.0f));
		BrowserTraySlot->SetZOrder(102);

		NativeCardBrowserCloseButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("NativeCardBrowserClose"));
		NativeCardBrowserCloseButton->SetVisibility(ESlateVisibility::Collapsed);
		NativeCardBrowserCloseButton->SetBackgroundColor(HUDInk);
		NativeCardBrowserCloseButton->OnClicked.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleCardBrowserCloseClicked);
		UTextBlock* CloseText = MakeHUDText(*WidgetTree, TEXT("NativeCardBrowserCloseText"), 13.0f, true, HUDBrightGold);
		CloseText->SetText(NSLOCTEXT("TCGNativeHUD", "CloseCardBrowser", "X"));
		CloseText->SetJustification(ETextJustify::Center);
		NativeCardBrowserCloseButton->AddChild(CloseText);
		UCanvasPanelSlot* CloseSlot = RootCanvas->AddChildToCanvas(NativeCardBrowserCloseButton);
		ConfigureCanvasSlot(*CloseSlot, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), FVector2D(388.0f, -138.0f), FVector2D(34.0f, 34.0f));
		CloseSlot->SetZOrder(103);

		// Keep the full effect context visible above the choice browser. This panel is
		// deliberately wide and shallow so it remains readable at both 1080p and 1440p
		// without covering the card inspector or the selectable cards.
		NativeChoicePanel_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeChoicePanel"));
		NativeChoicePanel_Border->SetVisibility(ESlateVisibility::Collapsed);
		NativeChoicePanel_Border->SetBrush(MakeHUDChoicePanelBrush(FVector2f(920.0f, 264.0f), 0.54f));
		NativeChoicePanel_Border->SetBrushColor(FLinearColor::White);
		NativeChoicePanel_Border->SetPadding(FMargin(4.0f));
		UCanvasPanelSlot* ChoicePanelSlot = RootCanvas->AddChildToCanvas(NativeChoicePanel_Border);
		ConfigureCanvasSlot(
			*ChoicePanelSlot,
			FAnchors(0.5f, 0.5f),
			FVector2D(0.5f, 0.5f),
			FVector2D(-100.0f, -312.0f),
			FVector2D(920.0f, 264.0f));
		ChoicePanelSlot->SetZOrder(106);

		UBorder* ChoiceInset = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeChoicePanelInset"));
		NativeChoicePanelInset_Border = ChoiceInset;
		ChoiceInset->SetBrush(MakeHUDRoundedBrush(6.0f));
		// The outer rounded brush owns the translucent fill and opaque gold outline.
		// Keeping the inset clear prevents two fills from compositing into an
		// effectively opaque panel.
		ChoiceInset->SetBrushColor(FLinearColor::Transparent);
		ChoiceInset->SetPadding(FMargin(20.0f, 13.0f));
		ChoiceInset->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativeChoicePanel_Border->SetContent(ChoiceInset);

		UVerticalBox* ChoiceColumn = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("NativeChoiceColumn"));
		ChoiceColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		ChoiceInset->SetContent(ChoiceColumn);

		NativeChoiceDragHandle_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeChoiceDragHandle"));
		NativeChoiceDragHandle_Border->SetBrush(MakeHUDRoundedBrush(4.0f));
		NativeChoiceDragHandle_Border->SetBrushColor(FLinearColor(
			HUDNavyRaised.R,
			HUDNavyRaised.G,
			HUDNavyRaised.B,
			0.28f));
		NativeChoiceDragHandle_Border->SetPadding(FMargin(10.0f, 5.0f));
		NativeChoiceDragHandle_Border->SetVisibility(ESlateVisibility::Visible);
		UVerticalBoxSlot* ChoiceDragHandleSlot =
			ChoiceColumn->AddChildToVerticalBox(NativeChoiceDragHandle_Border);
		ChoiceDragHandleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));

		UHorizontalBox* ChoiceHeadingRow = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("NativeChoiceHeadingRow"));
		ChoiceHeadingRow->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativeChoiceDragHandle_Border->SetContent(ChoiceHeadingRow);

		NativeChoiceHeading_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceHeading"), 15.0f, true, HUDBrightGold);
		NativeChoiceHeading_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		NativeChoiceHeading_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
		UHorizontalBoxSlot* ChoiceHeadingSlot =
			ChoiceHeadingRow->AddChildToHorizontalBox(NativeChoiceHeading_Text);
		ChoiceHeadingSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ChoiceHeadingSlot->SetVerticalAlignment(VAlign_Center);

		NativeChoiceDragHint_Text = MakeHUDText(
			*WidgetTree,
			TEXT("NativeChoiceDragHint"),
			8.0f,
			true,
			FLinearColor(HUDPaper.R, HUDPaper.G, HUDPaper.B, 0.66f));
		NativeChoiceDragHint_Text->SetText(
			NSLOCTEXT("TCGNativeHUD", "ChoiceDragHint", "DRAG TO MOVE  ⋮⋮"));
		NativeChoiceDragHint_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
		UHorizontalBoxSlot* ChoiceDragHintSlot =
			ChoiceHeadingRow->AddChildToHorizontalBox(NativeChoiceDragHint_Text);
		ChoiceDragHintSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceDragHintSlot->SetVerticalAlignment(VAlign_Center);
		ChoiceDragHintSlot->SetPadding(FMargin(12.0f, 0.0f, 1.0f, 0.0f));

		NativeChoiceContext_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeChoiceContext"));
		NativeChoiceContext_Border->SetBrush(MakeHUDRoundedBrush(5.0f));
		NativeChoiceContext_Border->SetBrushColor(HUDNavyRaised);
		NativeChoiceContext_Border->SetPadding(FMargin(12.0f, 8.0f));
		NativeChoiceContext_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
		UVerticalBoxSlot* ChoiceContextSlot = ChoiceColumn->AddChildToVerticalBox(NativeChoiceContext_Border);
		ChoiceContextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceContextSlot->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 0.0f));

		UHorizontalBox* ChoiceContextRow = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("NativeChoiceContextRow"));
		NativeChoiceContext_Border->SetContent(ChoiceContextRow);

		NativeChoiceSourceCard_Container = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), TEXT("NativeChoiceSourceCardContainer"));
		NativeChoiceSourceCard_Container->SetWidthOverride(62.0f);
		NativeChoiceSourceCard_Container->SetHeightOverride(89.0f);
		NativeChoiceSourceCard_Container->SetVisibility(ESlateVisibility::Collapsed);
		UHorizontalBoxSlot* ChoiceThumbnailSlot =
			ChoiceContextRow->AddChildToHorizontalBox(NativeChoiceSourceCard_Container);
		ChoiceThumbnailSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceThumbnailSlot->SetVerticalAlignment(VAlign_Center);
		ChoiceThumbnailSlot->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));

		UScaleBox* ChoiceThumbnailScale = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), TEXT("NativeChoiceSourceCardScale"));
		ChoiceThumbnailScale->SetStretch(EStretch::ScaleToFit);
		ChoiceThumbnailScale->SetStretchDirection(EStretchDirection::DownOnly);
		NativeChoiceSourceCard_Container->SetContent(ChoiceThumbnailScale);

		NativeChoiceSourceCard_Widget = WidgetTree->ConstructWidget<UTCGCardWidgetBase>(
			UTCGCardWidgetBase::StaticClass(), TEXT("NativeChoiceSourceCard"));
		NativeChoiceSourceCard_Widget->SetHoverPresentationEnabled(false);
		NativeChoiceSourceCard_Widget->SetPlayablePresentationEnabled(false);
		ChoiceThumbnailScale->AddChild(NativeChoiceSourceCard_Widget);

		UVerticalBox* ChoiceContextColumn = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("NativeChoiceContextColumn"));
		UHorizontalBoxSlot* ChoiceContextColumnSlot =
			ChoiceContextRow->AddChildToHorizontalBox(ChoiceContextColumn);
		ChoiceContextColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ChoiceContextColumnSlot->SetVerticalAlignment(VAlign_Center);

		NativeChoiceSource_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceSource"), 10.0f, true, HUDBrightGold);
		NativeChoiceSource_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		ChoiceContextColumn->AddChildToVerticalBox(NativeChoiceSource_Text);

		NativeChoiceEffectName_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceEffectName"), 13.0f, true, HUDPaper);
		NativeChoiceEffectName_Text->SetAutoWrapText(true);
		UVerticalBoxSlot* ChoiceEffectNameSlot = ChoiceContextColumn->AddChildToVerticalBox(NativeChoiceEffectName_Text);
		ChoiceEffectNameSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 0.0f));

		NativeChoiceEffectText_Text = MakeHUDText(
			*WidgetTree,
			TEXT("NativeChoiceEffectText"),
			11.0f,
			false,
			HUDPaper);
		NativeChoiceEffectText_Text->SetAutoWrapText(true);
		NativeChoiceEffectText_Text->SetLineHeightPercentage(1.04f);
		UVerticalBoxSlot* ChoiceEffectTextSlot = ChoiceContextColumn->AddChildToVerticalBox(NativeChoiceEffectText_Text);
		ChoiceEffectTextSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));

		NativeChoiceInstruction_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceInstruction"), 12.0f, true, HUDPaper);
		NativeChoiceInstruction_Text->SetAutoWrapText(true);
		NativeChoiceInstruction_Text->SetLineHeightPercentage(1.04f);
		UVerticalBoxSlot* ChoiceInstructionSlot = ChoiceColumn->AddChildToVerticalBox(NativeChoiceInstruction_Text);
		ChoiceInstructionSlot->SetPadding(FMargin(0.0f, 7.0f, 0.0f, 0.0f));

		NativeChoiceSequence_Text = MakeHUDText(
			*WidgetTree,
			TEXT("NativeChoiceSequence"),
			10.0f,
			true,
			FLinearColor(HUDBrightGold.R, HUDBrightGold.G, HUDBrightGold.B, 0.86f));
		NativeChoiceSequence_Text->SetAutoWrapText(true);
		NativeChoiceSequence_Text->SetLineHeightPercentage(1.02f);
		NativeChoiceSequence_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		UVerticalBoxSlot* ChoiceSequenceSlot = ChoiceColumn->AddChildToVerticalBox(NativeChoiceSequence_Text);
		ChoiceSequenceSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));

		// Rules choices originating outside the hand/field use the same proven
		// horizontally scrollable card tray as pile inspection, but keep it inside
		// the choice panel. This preserves the effect context, progress, and confirm
		// action in one movable surface instead of asking the player to click a tiny
		// graveyard or banish pile card in the 3D board.
		NativeChoiceCards_Widget = WidgetTree->ConstructWidget<UTCGHandWidgetBase>(
			UTCGHandWidgetBase::StaticClass(), TEXT("NativeChoiceCards"));
		NativeChoiceCards_Widget->SetTransparentTrayPresentation(true);
		NativeChoiceCards_Widget->SetVisibility(ESlateVisibility::Collapsed);
		NativeChoiceCards_Widget->SetTrayLabels(
			NSLOCTEXT("TCGNativeHUD", "ChoiceCandidatesTitle", "ELIGIBLE CARDS"),
			NSLOCTEXT("TCGNativeHUD", "ChoiceCandidatesHint", "Click to select or deselect - scroll sideways to see more"));
		NativeChoiceCards_Widget->OnHandCardSelected.AddUniqueDynamic(
			this,
			&UTCGMatchHUDWidgetBase::HandleChoiceBrowserCardSelected);
		NativeChoiceCards_Widget->OnHandCardHoverChanged.AddUniqueDynamic(
			this,
			&UTCGMatchHUDWidgetBase::HandleChoiceBrowserCardHoverChanged);
		UVerticalBoxSlot* ChoiceCardsSlot =
			ChoiceColumn->AddChildToVerticalBox(NativeChoiceCards_Widget);
		ChoiceCardsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceCardsSlot->SetHorizontalAlignment(HAlign_Center);
		ChoiceCardsSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));

		NativeChoiceFooter_Row = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("NativeChoiceFooterRow"));
		NativeChoiceFooter_Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		UVerticalBoxSlot* ChoiceFooterSlot =
			ChoiceColumn->AddChildToVerticalBox(NativeChoiceFooter_Row);
		ChoiceFooterSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceFooterSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));

		NativeChoiceProgress_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceProgress"), 10.0f, true, HUDBrightGold);
		UHorizontalBoxSlot* ChoiceProgressSlot =
			NativeChoiceFooter_Row->AddChildToHorizontalBox(NativeChoiceProgress_Text);
		ChoiceProgressSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ChoiceProgressSlot->SetVerticalAlignment(VAlign_Center);

		NativeChoiceCancel_Button = WidgetTree->ConstructWidget<UButton>(
			UButton::StaticClass(), TEXT("NativeChoiceCancel"));
		NativeChoiceCancel_Button->SetBackgroundColor(HUDNavyRaised);
		NativeChoiceCancel_Button->OnClicked.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleChoiceCancelClicked);
		NativeChoiceCancel_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceCancelText"), 10.0f, true, HUDPaper);
		NativeChoiceCancel_Text->SetText(NSLOCTEXT("TCGNativeHUD", "ChoiceCancel", "CANCEL"));
		NativeChoiceCancel_Text->SetJustification(ETextJustify::Center);
		UBorder* ChoiceCancelPadding = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeChoiceCancelPadding"));
		ChoiceCancelPadding->SetBrushColor(FLinearColor::Transparent);
		ChoiceCancelPadding->SetPadding(FMargin(18.0f, 8.0f));
		ChoiceCancelPadding->SetContent(NativeChoiceCancel_Text);
		NativeChoiceCancel_Button->AddChild(ChoiceCancelPadding);
		UHorizontalBoxSlot* ChoiceCancelSlot =
			NativeChoiceFooter_Row->AddChildToHorizontalBox(NativeChoiceCancel_Button);
		ChoiceCancelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceCancelSlot->SetVerticalAlignment(VAlign_Center);
		ChoiceCancelSlot->SetPadding(FMargin(10.0f, 0.0f, 5.0f, 0.0f));

		NativeChoiceConfirm_Button = WidgetTree->ConstructWidget<UButton>(
			UButton::StaticClass(), TEXT("NativeChoiceConfirm"));
		NativeChoiceConfirm_Button->SetBackgroundColor(HUDAccent);
		NativeChoiceConfirm_Button->OnPressed.AddUniqueDynamic(
			this,
			&UTCGMatchHUDWidgetBase::HandleChoiceConfirmPressed);
		NativeChoiceConfirm_Button->OnClicked.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleChoiceConfirmClicked);
		NativeChoiceConfirm_Text = MakeHUDText(
			*WidgetTree, TEXT("NativeChoiceConfirmText"), 10.0f, true, FLinearColor::White);
		NativeChoiceConfirm_Text->SetText(NSLOCTEXT("TCGNativeHUD", "ChoiceConfirm", "CONFIRM"));
		NativeChoiceConfirm_Text->SetJustification(ETextJustify::Center);
		UBorder* ChoiceConfirmPadding = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeChoiceConfirmPadding"));
		ChoiceConfirmPadding->SetBrushColor(FLinearColor::Transparent);
		ChoiceConfirmPadding->SetPadding(FMargin(18.0f, 8.0f));
		ChoiceConfirmPadding->SetContent(NativeChoiceConfirm_Text);
		NativeChoiceConfirm_Button->AddChild(ChoiceConfirmPadding);
		UHorizontalBoxSlot* ChoiceConfirmSlot =
			NativeChoiceFooter_Row->AddChildToHorizontalBox(NativeChoiceConfirm_Button);
		ChoiceConfirmSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ChoiceConfirmSlot->SetVerticalAlignment(VAlign_Center);
		ChoiceConfirmSlot->SetPadding(FMargin(5.0f, 0.0f, 0.0f, 0.0f));

		RefreshNativeCardBrowser();
		RefreshNativePlayerChoicePresentation();
		RefreshNativeManualActivationAction();
		RefreshNativeHUDText();
		RefreshNativeOpponentHand();
		RefreshNativeActionPresentation();
		ResetPhaseTransitionVisuals();
	}

	return Super::RebuildWidget();
}

void UTCGMatchHUDWidgetBase::SetHUDData(const FTCGMatchHUDWidgetData& InHUDData)
{
	// A travel proxy can finish before the replicated hand snapshot containing its
	// removal arrives. Keep that departed identity hidden until this authoritative
	// update actually omits it; never release the hold merely because travel ended.
	for (auto PendingDepartureIt = PendingOutboundLocalHandRemovalIds.CreateIterator();
		PendingDepartureIt;
		++PendingDepartureIt)
	{
		const FGuid PendingCardInstanceId = *PendingDepartureIt;
		const bool bStillInIncomingLocalHand = InHUDData.LocalHand.Cards.ContainsByPredicate(
			[PendingCardInstanceId](const FTCGCardWidgetData& CardData)
			{
				return CardData.CardInstanceId == PendingCardInstanceId;
			});
		if (!bStillInIncomingLocalHand)
		{
			PendingDepartureIt.RemoveCurrent();
		}
	}

	const FString IncomingPhaseTransitionSignature = MakePhaseTransitionSignature(
		GetDisplayedPhaseText(InHUDData),
		GetDisplayedTurnText(InHUDData));
	const bool bMeaningfulPhaseTransition =
		bPhaseTransitionSignatureInitialized
		&& !IncomingPhaseTransitionSignature.Equals(LastPhaseTransitionSignature, ESearchCase::CaseSensitive);
	LastPhaseTransitionSignature = IncomingPhaseTransitionSignature;
	bPhaseTransitionSignatureInitialized = true;

	HUDData = InHUDData;
	if (!bDisplayedOpponentHandInitialized)
	{
		DisplayedOpponentHandCount = HUDData.OpponentHandCount;
		TargetOpponentHandCount = HUDData.OpponentHandCount;
		bDisplayedOpponentHandInitialized = true;
	}
	else if (PendingOpponentDrawArrivals <= 0 && !bOpponentHandTravelCountOverride)
	{
		DisplayedOpponentHandCount = HUDData.OpponentHandCount;
		TargetOpponentHandCount = HUDData.OpponentHandCount;
	}
	else if (PendingOpponentDrawArrivals > 0)
	{
		TargetOpponentHandCount = FMath::Max(TargetOpponentHandCount, HUDData.OpponentHandCount);
	}

	RefreshDisplayedLocalHand();
	RefreshActiveLocalDrawDestinations();
	if (CardDetailWidget && HUDData.LocalHand.SelectedHandIndex == INDEX_NONE)
	{
		CardDetailWidget->ClearCardData();
		SetManualActivationAction(false, false);
	}

	RefreshNativeHUDText();
	RefreshNativeOpponentHand();
	RefreshHandPresentationAvailability();
	if (bMeaningfulPhaseTransition)
	{
		BeginPhaseTransitionAnimation();
	}
	BP_OnHUDDataChanged();
}

FText UTCGMatchHUDWidgetBase::GetDisplayedPhaseText(const FTCGMatchHUDWidgetData& Data) const
{
	if (bBattlePresentationActive)
	{
		return NSLOCTEXT("TCGNativeHUD", "AttackResolvingMainPhase", "MAIN");
	}

	if (Data.MatchPhase == ETCGMatchPhase::Placement
		&& !PlacementTurnDrawPresentationSerials.IsEmpty())
	{
		return NSLOCTEXT("TCGNativeHUD", "PlacementDrawPhase", "DRAW");
	}

	switch (Data.MatchPhase)
	{
	case ETCGMatchPhase::RoundStart:
		return NSLOCTEXT("TCGNativeHUD", "DrawPhaseShort", "DRAW");
	case ETCGMatchPhase::Placement:
	case ETCGMatchPhase::Battle:
		return NSLOCTEXT("TCGNativeHUD", "MainPhaseShort", "MAIN");
	case ETCGMatchPhase::RoundEnd:
		return NSLOCTEXT("TCGNativeHUD", "EndPhaseShort", "END");
	case ETCGMatchPhase::GameOver:
		return NSLOCTEXT("TCGNativeHUD", "GameOverShort", "GAME OVER");
	case ETCGMatchPhase::WaitingForPlayers:
	default:
		return NSLOCTEXT("TCGNativeHUD", "SetupPhaseShort", "SETUP");
	}
}

FText UTCGMatchHUDWidgetBase::GetDisplayedTurnText(const FTCGMatchHUDWidgetData& Data) const
{
	if (bBattlePresentationActive)
	{
		return NSLOCTEXT("TCGNativeHUD", "BattlePresentationResolving", "RESOLVING");
	}
	if (!PlacementTurnDrawPresentationSerials.IsEmpty())
	{
		return NSLOCTEXT("TCGNativeHUD", "PlayerDrawing", "DRAWING");
	}
	if (bChoicePresentationVisible && bChoiceLocalChooser && bChoiceConfirmOnPress)
	{
		return NSLOCTEXT("TCGNativeHUD", "LocalMulliganChoice", "YOUR CHOICE");
	}
	return Data.TurnPlayerText.IsEmpty()
		? NSLOCTEXT("TCGNativeHUD", "WaitingTurn", "WAITING")
		: Data.TurnPlayerText;
}

void UTCGMatchHUDWidgetBase::RefreshPhaseTransitionSignature(const bool bAnimateChange)
{
	const FString NewSignature = MakePhaseTransitionSignature(
		GetDisplayedPhaseText(HUDData),
		GetDisplayedTurnText(HUDData));
	const bool bChanged = bPhaseTransitionSignatureInitialized
		&& !NewSignature.Equals(LastPhaseTransitionSignature, ESearchCase::CaseSensitive);
	LastPhaseTransitionSignature = NewSignature;
	bPhaseTransitionSignatureInitialized = true;
	if (bAnimateChange && bChanged)
	{
		BeginPhaseTransitionAnimation();
	}
}

void UTCGMatchHUDWidgetBase::TryFinishPlacementDrawPresentation(const int32 PresentationSerial)
{
	if (!PlacementTurnDrawPresentationSerials.Contains(PresentationSerial)
		|| EmptyPlacementDrawPresentationSerials.Contains(PresentationSerial))
	{
		return;
	}

	const bool bStillDeferred = DeferredDrawPresentations.ContainsByPredicate(
		[PresentationSerial](const FTCGDeferredDrawPresentation& Presentation)
		{
			return Presentation.PresentationSerial == PresentationSerial;
		});
	const bool bStillActive = ActiveDrawPresentations.ContainsByPredicate(
		[PresentationSerial](const FTCGActiveDrawPresentation& Presentation)
		{
			return Presentation.PresentationSerial == PresentationSerial;
		});
	if (bStillDeferred || bStillActive)
	{
		return;
	}

	PlacementTurnDrawPresentationSerials.Remove(PresentationSerial);
	if (PlacementTurnDrawPresentationSerials.IsEmpty())
	{
		RefreshNativeHUDText();
		RefreshPhaseTransitionSignature(true);
	}
}

bool UTCGMatchHUDWidgetBase::StartCardTravelPresentation(
	const FTCGCardTravelPresentationRequest& Request)
{
	if (!NativeHUDCanvas
		|| ActiveCardTravelPresentation.IsSet()
		|| Request.StartCanvasCenter.ContainsNaN()
		|| Request.EndCanvasCenter.ContainsNaN()
		|| Request.StartCanvasSize.ContainsNaN()
		|| Request.EndCanvasSize.ContainsNaN())
	{
		return false;
	}

	FTCGCardWidgetData ProxyCardData = Request.CardData;
	ProxyCardData.HandIndex = INDEX_NONE;
	ProxyCardData.bIsFaceDown = Request.bStartFaceDown;
	ProxyCardData.bIsPlayable = false;
	ProxyCardData.bCanOverlay = false;
	ProxyCardData.bIsChoiceEligible = false;
	ProxyCardData.bIsChoiceSelected = false;
	ProxyCardData.bCanActivate = false;

	UTCGCardWidgetBase* TravelCard = CreateWidget<UTCGCardWidgetBase>(
		GetOwningPlayer(),
		UTCGCardWidgetBase::StaticClass());
	if (!TravelCard)
	{
		return false;
	}

	TravelCard->SetCardData(ProxyCardData);
	TravelCard->SetSelected(false);
	TravelCard->SetHoverPresentationEnabled(false);
	TravelCard->SetPlayablePresentationEnabled(false);
	// A destroyed card hands its already-visible fracture from the field actor to
	// this screen-space proxy. Keep it intact for the complete flight; the proxy
	// is removed only after reaching the graveyard endpoint.
	if (Request.VisualStyle == ETCGCardTravelVisualStyle::Destroyed)
	{
		TravelCard->SetDeathPresentationAmount(1.0f);
	}
	TravelCard->SetVisibility(ESlateVisibility::HitTestInvisible);
	TravelCard->SetRenderOpacity(1.0f);
	UScaleBox* TravelRoot = WidgetTree
		? WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), NAME_None)
		: nullptr;
	if (!TravelRoot)
	{
		TravelCard->RemoveFromParent();
		return false;
	}
	TravelRoot->SetStretch(EStretch::ScaleToFit);
	TravelRoot->SetStretchDirection(EStretchDirection::Both);
	TravelRoot->SetVisibility(ESlateVisibility::HitTestInvisible);
	TravelRoot->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	TravelRoot->SetContent(TravelCard);

	FTCGActiveCardTravelPresentation Presentation;
	Presentation.Request = Request;
	Presentation.Request.CardData = ProxyCardData;
	Presentation.Request.DurationSeconds = FMath::Max(0.05f, Request.DurationSeconds);
	Presentation.Request.StartCanvasSize.X = FMath::Max(8.0f, Request.StartCanvasSize.X);
	Presentation.Request.StartCanvasSize.Y = FMath::Max(8.0f, Request.StartCanvasSize.Y);
	Presentation.Request.EndCanvasSize.X = FMath::Max(8.0f, Request.EndCanvasSize.X);
	Presentation.Request.EndCanvasSize.Y = FMath::Max(8.0f, Request.EndCanvasSize.Y);
	Presentation.CardWidget = TravelCard;
	Presentation.ProxyRootWidget = TravelRoot;

	FVector2D TravelDirection =
		Presentation.Request.EndCanvasCenter - Presentation.Request.StartCanvasCenter;
	const float TravelDistance = TravelDirection.Size();
	if (!TravelDirection.Normalize())
	{
		TravelDirection = FVector2D(1.0f, 0.0f);
	}
	const FVector2D Perpendicular(-TravelDirection.Y, TravelDirection.X);
	const float SideSign = FMath::Abs(
		Presentation.Request.EndCanvasCenter.X - Presentation.Request.StartCanvasCenter.X) > 1.0f
		? FMath::Sign(
			Presentation.Request.EndCanvasCenter.X - Presentation.Request.StartCanvasCenter.X)
		: ((Request.PresentationSerial & 1) == 0 ? 1.0f : -1.0f);
	const FCardTravelStyleParameters Style =
		GetCardTravelStyleParameters(Presentation.Request.VisualStyle);
	float ArcHeight = FMath::Min(
		Style.MaximumArcHeight,
		FMath::Max(24.0f, TravelDistance * 0.30f));
	if (Presentation.Request.bEndsInHand)
	{
		ArcHeight *= TCGPresentationMotion::CardToHandArcHeightMultiplier;
	}
	if (Presentation.Request.bEndsAtPlacementSlamStart)
	{
		// A cubic approach lets the card curve toward the destination without
		// passing its highest point and descending again. Making the second
		// control point equal the endpoint also eases all lateral movement to
		// zero before the separate vertical slam takes ownership.
		Presentation.ControlCanvasCenter = FMath::Lerp(
			Presentation.Request.StartCanvasCenter,
			Presentation.Request.EndCanvasCenter,
			0.46f)
			+ (Perpendicular * Style.SideBend * SideSign);
		Presentation.ControlCanvasCenter.Y = FMath::Clamp(
			Presentation.ControlCanvasCenter.Y,
			FMath::Min(
				Presentation.Request.StartCanvasCenter.Y,
				Presentation.Request.EndCanvasCenter.Y),
			FMath::Max(
				Presentation.Request.StartCanvasCenter.Y,
				Presentation.Request.EndCanvasCenter.Y));
		Presentation.SecondControlCanvasCenter = Presentation.Request.EndCanvasCenter;
	}
	else
	{
		Presentation.ControlCanvasCenter =
			(Presentation.Request.StartCanvasCenter + Presentation.Request.EndCanvasCenter) * 0.5f
			+ FVector2D(0.0f, -ArcHeight)
			+ (Perpendicular * Style.SideBend * SideSign);
		Presentation.SecondControlCanvasCenter = Presentation.ControlCanvasCenter;
	}

	UCanvasPanelSlot* TravelSlot = NativeHUDCanvas->AddChildToCanvas(TravelRoot);
	if (!TravelSlot)
	{
		TravelRoot->RemoveFromParent();
		return false;
	}
	TravelSlot->SetAnchors(FAnchors(0.0f));
	TravelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	TravelSlot->SetPosition(Presentation.Request.StartCanvasCenter);
	TravelSlot->SetSize(Presentation.Request.StartCanvasSize);
	TravelSlot->SetZOrder(120);

	ActiveCardTravelPresentation.Emplace(MoveTemp(Presentation));
	return true;
}

void UTCGMatchHUDWidgetBase::CancelCardTravelPresentation(const bool bBroadcastCompletion)
{
	FinishCardTravelPresentation(bBroadcastCompletion);
}

void UTCGMatchHUDWidgetBase::BeginCardTravelHandStaging(
	const FGuid& LocalCardInstanceId,
	const bool bSuppressLocalCard,
	const bool bOverrideOpponentHandCount,
	const int32 OpponentStationaryCardCount)
{
	// A travel presentation is serialized, so a fresh staging request supersedes
	// any stale state left by an interrupted/watchdog-completed proxy.
	SuppressedLocalTravelCardIds.Reset();
	if (bSuppressLocalCard && LocalCardInstanceId.IsValid())
	{
		SuppressedLocalTravelCardIds.Add(LocalCardInstanceId);
	}

	bOpponentHandTravelCountOverride = bOverrideOpponentHandCount;
	OpponentHandTravelStationaryCount = FMath::Max(0, OpponentStationaryCardCount);
	if (bOpponentHandTravelCountOverride)
	{
		DisplayedOpponentHandCount = OpponentHandTravelStationaryCount;
		RenderedOpponentHandCount = INDEX_NONE;
	}

	RefreshDisplayedLocalHand();
	RefreshNativeOpponentHand();
	RefreshNativeHUDText();
	RefreshHandPresentationAvailability();
}

void UTCGMatchHUDWidgetBase::EndCardTravelHandStaging()
{
	SuppressedLocalTravelCardIds.Reset();
	bOpponentHandTravelCountOverride = false;
	OpponentHandTravelStationaryCount = 0;
	if (PendingOpponentDrawArrivals <= 0)
	{
		DisplayedOpponentHandCount = HUDData.OpponentHandCount;
		TargetOpponentHandCount = HUDData.OpponentHandCount;
	}
	RenderedOpponentHandCount = INDEX_NONE;

	RefreshDisplayedLocalHand();
	RefreshNativeOpponentHand();
	RefreshNativeHUDText();
	RefreshHandPresentationAvailability();
}

void UTCGMatchHUDWidgetBase::HoldLocalHandDepartureUntilReplicated(
	const FGuid& CardInstanceId)
{
	if (!CardInstanceId.IsValid())
	{
		return;
	}

	// If replication already won the race there is no stale hand card to hold and
	// no future HUD update should be required just to clean up an unnecessary id.
	const bool bStillInCurrentLocalHand = HUDData.LocalHand.Cards.ContainsByPredicate(
		[CardInstanceId](const FTCGCardWidgetData& CardData)
		{
			return CardData.CardInstanceId == CardInstanceId;
		});
	if (!bStillInCurrentLocalHand)
	{
		return;
	}

	PendingOutboundLocalHandRemovalIds.Add(CardInstanceId);
	RefreshDisplayedLocalHand();
}

bool UTCGMatchHUDWidgetBase::ConvertViewportWidgetPositionToHUDCanvasLocal(
	const FVector2D& ViewportWidgetPosition,
	FVector2D& OutCanvasLocalPosition) const
{
	OutCanvasLocalPosition = FVector2D::ZeroVector;
	if (!NativeHUDCanvas || ViewportWidgetPosition.ContainsNaN())
	{
		return false;
	}

	const FGeometry& HUDGeometry = GetCachedGeometry();
	const FGeometry& CanvasGeometry = NativeHUDCanvas->GetCachedGeometry();
	if (HUDGeometry.GetLocalSize().X <= 1.0f
		|| HUDGeometry.GetLocalSize().Y <= 1.0f
		|| CanvasGeometry.GetLocalSize().X <= 1.0f
		|| CanvasGeometry.GetLocalSize().Y <= 1.0f)
	{
		return false;
	}

	OutCanvasLocalPosition = CanvasGeometry.AbsoluteToLocal(
		HUDGeometry.LocalToAbsolute(ViewportWidgetPosition));
	return !OutCanvasLocalPosition.ContainsNaN();
}

bool UTCGMatchHUDWidgetBase::ConvertViewportWidgetSizeToHUDCanvasLocal(
	const FVector2D& ViewportCenter,
	const FVector2D& ViewportSize,
	FVector2D& OutCanvasSize) const
{
	OutCanvasSize = FVector2D::ZeroVector;
	FVector2D CanvasCenter;
	FVector2D CanvasRight;
	FVector2D CanvasDown;
	if (ViewportSize.X <= 1.0f
		|| ViewportSize.Y <= 1.0f
		|| !ConvertViewportWidgetPositionToHUDCanvasLocal(ViewportCenter, CanvasCenter)
		|| !ConvertViewportWidgetPositionToHUDCanvasLocal(
			ViewportCenter + FVector2D(ViewportSize.X * 0.5f, 0.0f),
			CanvasRight)
		|| !ConvertViewportWidgetPositionToHUDCanvasLocal(
			ViewportCenter + FVector2D(0.0f, ViewportSize.Y * 0.5f),
			CanvasDown))
	{
		return false;
	}

	OutCanvasSize = FVector2D(
		FVector2D::Distance(CanvasCenter, CanvasRight) * 2.0f,
		FVector2D::Distance(CanvasCenter, CanvasDown) * 2.0f);
	return OutCanvasSize.X > 1.0f && OutCanvasSize.Y > 1.0f;
}

bool UTCGMatchHUDWidgetBase::GetLocalHandCardPresentationAnchor(
	const FGuid& CardInstanceId,
	const int32 FallbackHandIndex,
	FVector2D& OutCanvasCenter,
	FVector2D& OutCanvasSize) const
{
	OutCanvasCenter = FVector2D::ZeroVector;
	OutCanvasSize = FVector2D::ZeroVector;
	if (!HandWidget)
	{
		return false;
	}

	FVector2D ViewportCenter;
	FVector2D ViewportSize;
	return HandWidget->GetCardPresentationAnchor(
			CardInstanceId,
			FallbackHandIndex,
			ViewportCenter,
			ViewportSize)
		&& ConvertViewportWidgetPositionToHUDCanvasLocal(ViewportCenter, OutCanvasCenter)
		&& ConvertViewportWidgetSizeToHUDCanvasLocal(
			ViewportCenter,
			ViewportSize,
			OutCanvasSize);
}

bool UTCGMatchHUDWidgetBase::GetOpponentHandSlotPresentationAnchor(
	const int32 HandIndex,
	FVector2D& OutCanvasCenter,
	FVector2D& OutCanvasSize) const
{
	OutCanvasCenter = FVector2D::ZeroVector;
	OutCanvasSize = FVector2D::ZeroVector;
	if (NativeOpponentHandCardLayoutWidgets.IsEmpty())
	{
		return false;
	}

	const int32 WidgetIndex = FMath::Clamp(
		HandIndex,
		0,
		NativeOpponentHandCardLayoutWidgets.Num() - 1);
	FVector2D ViewportCenter;
	FVector2D ViewportSize;
	return GetHUDWidgetViewportPresentationAnchor(
			NativeOpponentHandCardLayoutWidgets[WidgetIndex],
			ViewportCenter,
			ViewportSize)
		&& ConvertViewportWidgetPositionToHUDCanvasLocal(ViewportCenter, OutCanvasCenter)
		&& ConvertViewportWidgetSizeToHUDCanvasLocal(
			ViewportCenter,
			ViewportSize,
			OutCanvasSize);
}

void UTCGMatchHUDWidgetBase::QueueDrawPresentation(
	const int32 PresentationSerial,
	const bool bLocalPlayerDraw,
	const TArray<FTCGCardWidgetData>& VisibleCards,
	const int32 DrawCount,
	const int32 ResultingHandCount,
	const ETCGDrawPresentationReason PresentationReason,
	const FVector2D StartWidgetPosition)
{
	if (!NativeHUDCanvas || QueuedDrawPresentationSerials.Contains(PresentationSerial))
	{
		return;
	}

	QueuedDrawPresentationSerials.Add(PresentationSerial);
	if (IsRoundDrawPresentationReason(PresentationReason))
	{
		const bool bWasShowingPlacementDraw = !PlacementTurnDrawPresentationSerials.IsEmpty();
		PlacementTurnDrawPresentationSerials.Add(PresentationSerial);
		if (!bWasShowingPlacementDraw)
		{
			RefreshNativeHUDText();
			RefreshPhaseTransitionSignature(true);
		}
	}

	if (DrawCount <= 0)
	{
		if (IsRoundDrawPresentationReason(PresentationReason))
		{
			EmptyPlacementDrawPresentationSerials.Add(PresentationSerial);
			EmptyPlacementDrawHoldRemainingSeconds = FMath::Max(
				EmptyPlacementDrawHoldRemainingSeconds,
				0.65f);
		}
		RefreshHandPresentationAvailability();
		return;
	}

	const int32 CardsToAnimate = bLocalPlayerDraw
		? FMath::Min(DrawCount, VisibleCards.Num())
		: DrawCount;
	if (CardsToAnimate <= 0)
	{
		TryFinishPlacementDrawPresentation(PresentationSerial);
		return;
	}

	if (bLocalPlayerDraw)
	{
		for (int32 CardIndex = 0; CardIndex < CardsToAnimate; ++CardIndex)
		{
			if (VisibleCards[CardIndex].CardInstanceId.IsValid())
			{
				const FGuid CardInstanceId = VisibleCards[CardIndex].CardInstanceId;
				SuppressedLocalDrawCardIds.Add(CardInstanceId);
				PendingLocalDrawPlaceholderCards.FindOrAdd(CardInstanceId) = VisibleCards[CardIndex];
				PendingLocalDrawPlaceholderOrder.AddUnique(CardInstanceId);
			}
		}
		RefreshDisplayedLocalHand();
		RefreshActiveLocalDrawDestinations();
	}
	else
	{
		const int32 PreDrawHandCount = FMath::Max(0, ResultingHandCount - CardsToAnimate);
		if (PendingOpponentDrawArrivals <= 0)
		{
			DisplayedOpponentHandCount = PreDrawHandCount;
		}
		else
		{
			DisplayedOpponentHandCount = FMath::Min(DisplayedOpponentHandCount, PreDrawHandCount);
		}
		bDisplayedOpponentHandInitialized = true;
		PendingOpponentDrawArrivals += CardsToAnimate;
		TargetOpponentHandCount = FMath::Max(TargetOpponentHandCount, ResultingHandCount);
		RenderedOpponentHandCount = INDEX_NONE;
		RefreshNativeOpponentHand();
		RefreshNativeHUDText();
	}

	FTCGDeferredDrawPresentation& DeferredPresentation = DeferredDrawPresentations.AddDefaulted_GetRef();
	DeferredPresentation.PresentationSerial = PresentationSerial;
	DeferredPresentation.bLocalPlayerDraw = bLocalPlayerDraw;
	DeferredPresentation.bUseApexSlowdown =
		PresentationReason != ETCGDrawPresentationReason::OpeningHand;
	DeferredPresentation.CardsToAnimate = CardsToAnimate;
	DeferredPresentation.ResultingHandCount = FMath::Max(0, ResultingHandCount);
	DeferredPresentation.RequestedStartPosition = StartWidgetPosition;
	DeferredPresentation.VisibleCards = VisibleCards;
	TryStartDeferredDrawPresentations();
	// DUEL is server-authored after both players finish their mulligans. Do not
	// infer it from the initial four-card flight: doing so would cover the private
	// opening choice and could start normal turn presentation too early.
	RefreshHandPresentationAvailability();
}

void UTCGMatchHUDWidgetBase::TryStartDeferredDrawPresentations()
{
	if (!NativeHUDCanvas)
	{
		return;
	}

	const FVector2D CanvasSize = NativeHUDCanvas->GetCachedGeometry().GetLocalSize();
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f)
	{
		return;
	}

	while (!DeferredDrawPresentations.IsEmpty())
	{
		const FTCGDeferredDrawPresentation DeferredPresentation = MoveTemp(DeferredDrawPresentations[0]);
		DeferredDrawPresentations.RemoveAt(0);
		StartDrawPresentationFlights(DeferredPresentation);
	}
}

void UTCGMatchHUDWidgetBase::StartDrawPresentationFlights(
	const FTCGDeferredDrawPresentation& DeferredPresentation)
{
	if (!NativeHUDCanvas || DeferredPresentation.CardsToAnimate <= 0)
	{
		return;
	}

	const bool bLocalPlayerDraw = DeferredPresentation.bLocalPlayerDraw;
	const int32 CardsToAnimate = DeferredPresentation.CardsToAnimate;
	const FVector2D CanvasSize = NativeHUDCanvas->GetCachedGeometry().GetLocalSize();
	const FVector2D& RequestedStart = DeferredPresentation.RequestedStartPosition;
	const bool bHasProjectedStart =
		RequestedStart.X >= CanvasSize.X * 0.06f
		&& RequestedStart.X <= CanvasSize.X * 0.94f
		&& RequestedStart.Y >= 0.0f
		&& RequestedStart.Y <= CanvasSize.Y;
	const FVector2D FallbackStart(
		CanvasSize.X * (bLocalPlayerDraw ? 0.72f : 0.16f),
		CanvasSize.Y * (bLocalPlayerDraw ? 0.88f : 0.10f));
	const FVector2D StartPosition = bHasProjectedStart ? RequestedStart : FallbackStart;
	int32 DestinationHandCount = DeferredPresentation.ResultingHandCount;
	TArray<FGuid> LocalDestinationOrder;
	if (bLocalPlayerDraw)
	{
		LocalDestinationOrder.Reserve(
			HUDData.LocalHand.Cards.Num() + PendingLocalDrawPlaceholderOrder.Num());
		for (const FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
		{
			LocalDestinationOrder.Add(CardData.CardInstanceId);
		}
		for (const FGuid& CardInstanceId : PendingLocalDrawPlaceholderOrder)
		{
			if (!LocalDestinationOrder.Contains(CardInstanceId))
			{
				LocalDestinationOrder.Add(CardInstanceId);
			}
		}
		DestinationHandCount = FMath::Max(
			DestinationHandCount,
			LocalDestinationOrder.Num());
	}

	float BatchBaseDelay = 0.0f;
	for (const FTCGActiveDrawPresentation& ExistingPresentation : ActiveDrawPresentations)
	{
		if (ExistingPresentation.bLocalPlayerDraw != bLocalPlayerDraw)
		{
			continue;
		}
		BatchBaseDelay = FMath::Max(
			BatchBaseDelay,
			FMath::Max(
				0.0f,
				ExistingPresentation.StartDelaySeconds
					+ ExistingPresentation.DurationSeconds
					- ExistingPresentation.ElapsedSeconds) + 0.10f);
	}

	for (int32 CardIndex = 0; CardIndex < CardsToAnimate; ++CardIndex)
	{
		FTCGCardWidgetData FlyingCardData;
		if (bLocalPlayerDraw)
		{
			if (!DeferredPresentation.VisibleCards.IsValidIndex(CardIndex))
			{
				continue;
			}
			FlyingCardData = DeferredPresentation.VisibleCards[CardIndex];
			FlyingCardData.HandIndex = INDEX_NONE;
			FlyingCardData.bIsPlayable = false;
			FlyingCardData.bIsFaceDown = false;
		}
		else
		{
			FlyingCardData.bIsFaceDown = true;
			FlyingCardData.bIsPlayable = false;
		}

		UTCGCardWidgetBase* FlyingCard = CreateWidget<UTCGCardWidgetBase>(
			GetOwningPlayer(), UTCGCardWidgetBase::StaticClass());
		if (!FlyingCard)
		{
			if (bLocalPlayerDraw && FlyingCardData.CardInstanceId.IsValid())
			{
				SuppressedLocalDrawCardIds.Remove(FlyingCardData.CardInstanceId);
				PendingLocalDrawPlaceholderCards.Remove(FlyingCardData.CardInstanceId);
				PendingLocalDrawPlaceholderOrder.Remove(FlyingCardData.CardInstanceId);
				RefreshDisplayedLocalHand();
			}
			else if (!bLocalPlayerDraw)
			{
				PendingOpponentDrawArrivals = FMath::Max(0, PendingOpponentDrawArrivals - 1);
			}
			continue;
		}
		FlyingCard->SetCardData(FlyingCardData);
		FlyingCard->SetHoverPresentationEnabled(false);
		FlyingCard->SetPlayablePresentationEnabled(false);
		FlyingCard->SetVisibility(ESlateVisibility::HitTestInvisible);
		FlyingCard->SetRenderOpacity(0.0f);
		FlyingCard->SetRenderTransformPivot(
			bLocalPlayerDraw ? FVector2D(0.5f, 1.0f) : FVector2D(0.5f, 0.0f));

		UCanvasPanelSlot* FlyingSlot = NativeHUDCanvas->AddChildToCanvas(FlyingCard);
		if (!FlyingSlot)
		{
			FlyingCard->RemoveFromParent();
			if (bLocalPlayerDraw && FlyingCardData.CardInstanceId.IsValid())
			{
				SuppressedLocalDrawCardIds.Remove(FlyingCardData.CardInstanceId);
				PendingLocalDrawPlaceholderCards.Remove(FlyingCardData.CardInstanceId);
				PendingLocalDrawPlaceholderOrder.Remove(FlyingCardData.CardInstanceId);
				RefreshDisplayedLocalHand();
			}
			else if (!bLocalPlayerDraw)
			{
				PendingOpponentDrawArrivals = FMath::Max(0, PendingOpponentDrawArrivals - 1);
			}
			continue;
		}
		FlyingSlot->SetAnchors(FAnchors(0.0f));
		FlyingSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		FlyingSlot->SetPosition(StartPosition);
		FlyingSlot->SetSize(FVector2D(CompactDeckTravelWidth, CompactDeckTravelHeight));
		FlyingSlot->SetZOrder(72 + CardIndex);

		FTCGActiveDrawPresentation& Presentation = ActiveDrawPresentations.AddDefaulted_GetRef();
		Presentation.PresentationSerial = DeferredPresentation.PresentationSerial;
		Presentation.bLocalPlayerDraw = bLocalPlayerDraw;
		Presentation.bUseApexSlowdown = DeferredPresentation.bUseApexSlowdown;
		Presentation.ResultingHandCount = DeferredPresentation.ResultingHandCount;
		Presentation.LocalCardInstanceId = FlyingCardData.CardInstanceId;
		Presentation.StartDelaySeconds = BatchBaseDelay + (0.10f * static_cast<float>(CardIndex));
		Presentation.DurationSeconds = 0.55f
			+ (Presentation.bUseApexSlowdown
				? TCGPresentationTiming::CardToHandApexSlowdownSeconds
				: 0.0f);
		Presentation.StartPosition = StartPosition;
		int32 TargetHandIndex = FMath::Max(
			0,
			DeferredPresentation.ResultingHandCount - CardsToAnimate + CardIndex);
		if (bLocalPlayerDraw && FlyingCardData.CardInstanceId.IsValid())
		{
			const int32 ResolvedIndex = LocalDestinationOrder.IndexOfByKey(
				FlyingCardData.CardInstanceId);
			if (ResolvedIndex != INDEX_NONE)
			{
				TargetHandIndex = ResolvedIndex;
			}
		}
		Presentation.TargetHandIndex = TargetHandIndex;
		if (!GetDrawDestination(
			bLocalPlayerDraw,
			TargetHandIndex,
			DestinationHandCount,
			Presentation.EndPosition,
			Presentation.EndSize,
			Presentation.EndRotationDegrees))
		{
			Presentation.EndPosition = FVector2D(
				(CanvasSize.X * 0.5f) + LiveHandCenterOffsetX,
				bLocalPlayerDraw
					? CanvasSize.Y + LocalHandBottomOffset - LiveHandFanBottomMargin - (LocalHandCardHeight * 0.5f)
					: OpponentHandTopOffset + OpponentHandFanMaximumDrop + (OpponentHandCardHeight * 0.5f));
			Presentation.EndSize = bLocalPlayerDraw
				? FVector2D(LocalHandCardWidth, LocalHandCardHeight)
				: FVector2D(OpponentHandCardWidth, OpponentHandCardHeight);
			Presentation.EndRotationDegrees = 0.0f;
		}
		Presentation.ControlPosition = (Presentation.StartPosition + Presentation.EndPosition) * 0.5f;
		Presentation.ControlPosition.Y += bLocalPlayerDraw
			? -DrawCardArcControlOffset
			: DrawCardArcControlOffset;
		Presentation.CardWidget = FlyingCard;
	}
	if (!bLocalPlayerDraw && PendingOpponentDrawArrivals == 0)
	{
		DisplayedOpponentHandCount = HUDData.OpponentHandCount;
		TargetOpponentHandCount = HUDData.OpponentHandCount;
		RenderedOpponentHandCount = INDEX_NONE;
		RefreshNativeOpponentHand();
		RefreshNativeHUDText();
	}
	RefreshHandPresentationAvailability();

	TryFinishPlacementDrawPresentation(DeferredPresentation.PresentationSerial);
}

void UTCGMatchHUDWidgetBase::BeginPhaseTransitionAnimation()
{
	if (!bUsingNativeLayout || !NativePhaseStrip_Border || !NativePhase_Text)
	{
		return;
	}

	PhaseTransitionElapsedSeconds = 0.0f;
	UpdatePhaseTransitionAnimation(0.0f);
}

void UTCGMatchHUDWidgetBase::UpdatePhaseTransitionAnimation(const float InDeltaTime)
{
	if (PhaseTransitionElapsedSeconds < 0.0f || !NativePhaseStrip_Border || !NativePhase_Text)
	{
		return;
	}

	PhaseTransitionElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
	const float Alpha = FMath::Clamp(
		PhaseTransitionElapsedSeconds / FMath::Max(PhaseTransitionDurationSeconds, KINDA_SMALL_NUMBER),
		0.0f,
		1.0f);
	const float Pulse = FMath::Sin(Alpha * UE_PI);
	const float EntryCompression = FMath::Square(1.0f - Alpha);

	// The whole strip briefly gathers inward, lifts a few percent, then returns to
	// its exact layout scale. Render transforms keep neighbouring zones untouched.
	const float StripScale = 1.0f - (0.012f * EntryCompression) + (0.026f * Pulse);
	NativePhaseStrip_Border->SetRenderScale(FVector2D(StripScale, 1.0f + ((StripScale - 1.0f) * 0.62f)));
	NativePhaseStrip_Border->SetBrushColor(FLinearColor::LerpUsingHSV(
		HUDGold,
		HUDBrightGold,
		Pulse * 0.82f));

	// Emphasize the newly changed line slightly more than its frame without
	// changing font metrics, wrapping, or the scale-box allocation.
	const float TextScale = 1.0f - (0.018f * EntryCompression) + (0.052f * Pulse);
	NativePhase_Text->SetRenderScale(FVector2D(TextScale, TextScale));
	NativePhase_Text->SetColorAndOpacity(FSlateColor(FLinearColor::LerpUsingHSV(
		HUDPaper,
		HUDBrightGold,
		Pulse * 0.92f)));

	if (Alpha >= 1.0f)
	{
		ResetPhaseTransitionVisuals();
	}
}

void UTCGMatchHUDWidgetBase::ResetPhaseTransitionVisuals()
{
	PhaseTransitionElapsedSeconds = -1.0f;
	if (NativePhaseStrip_Border)
	{
		NativePhaseStrip_Border->SetRenderScale(FVector2D(1.0f, 1.0f));
		NativePhaseStrip_Border->SetBrushColor(HUDGold);
	}
	if (NativePhase_Text)
	{
		NativePhase_Text->SetRenderScale(FVector2D(1.0f, 1.0f));
		NativePhase_Text->SetColorAndOpacity(FSlateColor(HUDPaper));
	}
}

void UTCGMatchHUDWidgetBase::SetPhaseStripHiddenForBattle(const bool bHidden)
{
	bPhaseStripHiddenForBattle = bHidden;
	PhaseStripBattleFadeStartOpacity = NativePhaseStrip_Border
		? NativePhaseStrip_Border->GetRenderOpacity()
		: (bHidden ? 1.0f : 0.0f);
	PhaseStripBattleFadeTargetOpacity = bHidden ? 0.0f : 1.0f;
	PhaseStripBattleFadeElapsedSeconds = 0.0f;

	if (NativePhaseStrip_Border)
	{
		NativePhaseStrip_Border->SetRenderOpacity(
			PhaseStripBattleFadeStartOpacity);
	}
}

void UTCGMatchHUDWidgetBase::CompletePhaseStripBattleFade(const bool bHidden)
{
	bPhaseStripHiddenForBattle = bHidden;
	PhaseStripBattleFadeStartOpacity = bHidden ? 0.0f : 1.0f;
	PhaseStripBattleFadeTargetOpacity = PhaseStripBattleFadeStartOpacity;
	PhaseStripBattleFadeElapsedSeconds = -1.0f;
	if (NativePhaseStrip_Border)
	{
		NativePhaseStrip_Border->SetRenderOpacity(
			PhaseStripBattleFadeTargetOpacity);
	}
}

void UTCGMatchHUDWidgetBase::UpdatePhaseStripBattleFade(const float InDeltaTime)
{
	if (PhaseStripBattleFadeElapsedSeconds < 0.0f
		|| !NativePhaseStrip_Border)
	{
		return;
	}

	PhaseStripBattleFadeElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
	const float LinearAlpha = FMath::Clamp(
		PhaseStripBattleFadeElapsedSeconds
			/ FMath::Max(
				TCGPresentationTiming::BattlePhaseStripFadeDurationSeconds,
				KINDA_SMALL_NUMBER),
		0.0f,
		1.0f);
	const float FadeAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
	NativePhaseStrip_Border->SetRenderOpacity(FMath::Lerp(
		PhaseStripBattleFadeStartOpacity,
		PhaseStripBattleFadeTargetOpacity,
		FadeAlpha));

	if (LinearAlpha >= 1.0f)
	{
		NativePhaseStrip_Border->SetRenderOpacity(
			PhaseStripBattleFadeTargetOpacity);
		PhaseStripBattleFadeElapsedSeconds = -1.0f;
	}
}

void UTCGMatchHUDWidgetBase::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdatePhaseTransitionAnimation(InDeltaTime);
	UpdatePhaseStripBattleFade(InDeltaTime);
	UpdateEndTurnAttentionAnimation(InDeltaTime);
	TryStartDeferredDrawPresentations();
	if (EmptyPlacementDrawHoldRemainingSeconds >= 0.0f)
	{
		EmptyPlacementDrawHoldRemainingSeconds -= FMath::Max(0.0f, InDeltaTime);
		if (EmptyPlacementDrawHoldRemainingSeconds <= 0.0f)
		{
			EmptyPlacementDrawHoldRemainingSeconds = -1.0f;
			const TArray<int32> CompletedEmptyDraws = EmptyPlacementDrawPresentationSerials.Array();
			EmptyPlacementDrawPresentationSerials.Reset();
			for (const int32 PresentationSerial : CompletedEmptyDraws)
			{
				TryFinishPlacementDrawPresentation(PresentationSerial);
			}
		}
	}

	for (int32 PresentationIndex = ActiveDrawPresentations.Num() - 1; PresentationIndex >= 0; --PresentationIndex)
	{
		FTCGActiveDrawPresentation& Presentation = ActiveDrawPresentations[PresentationIndex];
		if (Presentation.bFlightComplete)
		{
			continue;
		}
		UTCGCardWidgetBase* FlyingCard = Presentation.CardWidget.Get();
		UCanvasPanelSlot* FlyingSlot = FlyingCard ? Cast<UCanvasPanelSlot>(FlyingCard->Slot) : nullptr;
		Presentation.ElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
		const float ActiveElapsed = Presentation.ElapsedSeconds - Presentation.StartDelaySeconds;
		if (ActiveElapsed < 0.0f)
		{
			continue;
		}

		const float LinearAlpha = FMath::Clamp(
			ActiveElapsed / FMath::Max(Presentation.DurationSeconds, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		const float SmoothedAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
		const float Alpha = Presentation.bUseApexSlowdown
			? RemapCardTravelAlphaForApexDwell(
				SmoothedAlpha,
				TCGPresentationTiming::CardToHandApexDwellStrength)
			: SmoothedAlpha;
		const float OneMinusAlpha = 1.0f - Alpha;
		const FVector2D Position =
			(OneMinusAlpha * OneMinusAlpha * Presentation.StartPosition)
			+ (2.0f * OneMinusAlpha * Alpha * Presentation.ControlPosition)
			+ (Alpha * Alpha * Presentation.EndPosition);

		if (FlyingCard)
		{
			FlyingCard->SetRenderOpacity(FMath::Clamp(LinearAlpha / 0.10f, 0.0f, 1.0f));
			const float StartAngle = FMath::Sign(Presentation.EndPosition.X - Presentation.StartPosition.X) * 8.0f;
			FlyingCard->SetRenderTransformAngle(FMath::Lerp(
				StartAngle,
				Presentation.EndRotationDegrees,
				Alpha));
		}
		if (FlyingSlot)
		{
			FlyingSlot->SetPosition(Position);
			const float HandArrivalScale = Presentation.bUseApexSlowdown
				? FMath::Lerp(
					1.0f,
					TCGPresentationMotion::CardToHandPeakScale,
					FMath::Sin(PI * Alpha))
				: 1.0f;
			FlyingSlot->SetSize(FMath::Lerp(
				FVector2D(CompactDeckTravelWidth, CompactDeckTravelHeight),
				Presentation.EndSize,
				Alpha) * HandArrivalScale);
		}

		if (LinearAlpha >= 1.0f || !FlyingCard || !FlyingSlot)
		{
			const int32 PresentationCountBeforeCompletion = ActiveDrawPresentations.Num();
			CompleteDrawPresentation(PresentationIndex);
			// Completing the last stagger atomically removes every proxy in its
			// serial. Only stop if that invalidated the array; otherwise finish any
			// other proxy that reached its destination on this same frame.
			if (ActiveDrawPresentations.Num() != PresentationCountBeforeCompletion)
			{
				break;
			}
		}
	}

	if (OpponentFanReflowElapsedSeconds >= 0.0f)
	{
		OpponentFanReflowElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
		const float LinearAlpha = FMath::Clamp(
			OpponentFanReflowElapsedSeconds
				/ FMath::Max(OpponentFanReflowDurationSeconds, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		const float ReflowAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
		for (int32 CardIndex = 0;
			CardIndex < NativeOpponentHandCardLayoutWidgets.Num();
			++CardIndex)
		{
			if (UWidget* LayoutWidget = NativeOpponentHandCardLayoutWidgets[CardIndex])
			{
				const FVector2D StartOffset = PendingOpponentFanReflowOffsets.IsValidIndex(CardIndex)
					? PendingOpponentFanReflowOffsets[CardIndex]
					: FVector2D::ZeroVector;
				LayoutWidget->SetRenderTranslation(StartOffset * (1.0f - ReflowAlpha));
			}
		}
		if (LinearAlpha >= 1.0f)
		{
			OpponentFanReflowElapsedSeconds = -1.0f;
			PendingOpponentFanReflowOffsets.Reset();
		}
	}

	UpdateCardTravelPresentation(InDeltaTime);

	if (bActionPresentationSlidingOut)
	{
		ActionPresentationSlideElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
		const float LinearAlpha = FMath::Clamp(
			ActionPresentationSlideElapsedSeconds
				/ FMath::Max(ActionPresentationSlideDurationSeconds, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		const float SlideAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
		const FVector2D CanvasSize = NativeHUDCanvas
			? NativeHUDCanvas->GetCachedGeometry().GetLocalSize()
			: MyGeometry.GetLocalSize();
		const float SlideDistance = FMath::Max(900.0f, (CanvasSize.X * 0.65f) + 350.0f);
		if (NativeActionCue_Border)
		{
			NativeActionCue_Border->SetRenderTranslation(FVector2D(SlideDistance * SlideAlpha, 0.0f));
			NativeActionCue_Border->SetRenderOpacity(
				1.0f - FMath::Clamp((LinearAlpha - 0.72f) / 0.28f, 0.0f, 1.0f));
		}
		if (LinearAlpha >= 1.0f)
		{
			FinishCurrentActionPresentation();
		}
	}

	// Opening DUEL waits on both deferred geometry work and every staggered flight.
	// Polling here also covers a draw widget that was deferred for its first layout pass.
	StartNextActionPresentation();
}

FReply UTCGMatchHUDWidgetBase::NativeOnMouseButtonDown(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent)
{
	if (bChoicePresentationVisible
		&& NativeChoiceDragHandle_Border
		&& InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const FGeometry& HandleGeometry = NativeChoiceDragHandle_Border->GetCachedGeometry();
		const FVector2D HandleLocalPosition =
			HandleGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		const FVector2D HandleSize = HandleGeometry.GetLocalSize();
		const bool bPointerOverHandle =
			HandleSize.X > 0.0f
			&& HandleSize.Y > 0.0f
			&& HandleLocalPosition.X >= 0.0f
			&& HandleLocalPosition.Y >= 0.0f
			&& HandleLocalPosition.X <= HandleSize.X
			&& HandleLocalPosition.Y <= HandleSize.Y;

		if (bPointerOverHandle)
		{
			bChoicePanelDragging = true;
			ChoicePanelDragStartPointerLocal = GetChoicePointerCanvasPosition(InMouseEvent);
			if (const UCanvasPanelSlot* ChoicePanelSlot =
				Cast<UCanvasPanelSlot>(NativeChoicePanel_Border->Slot))
			{
				ChoicePanelDragStartPosition = ChoicePanelSlot->GetPosition();
			}

			return FReply::Handled()
				.CaptureMouse(TakeWidget())
				.PreventThrottling();
		}
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UTCGMatchHUDWidgetBase::NativeOnMouseButtonUp(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent)
{
	if (bChoicePanelDragging
		&& InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		StopChoicePanelDrag();
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UTCGMatchHUDWidgetBase::NativeOnMouseMove(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent)
{
	if (bChoicePanelDragging && NativeChoicePanel_Border)
	{
		if (!InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
		{
			StopChoicePanelDrag();
			return FReply::Handled();
		}

		if (UCanvasPanelSlot* ChoicePanelSlot =
			Cast<UCanvasPanelSlot>(NativeChoicePanel_Border->Slot))
		{
			const FVector2D PointerPosition = GetChoicePointerCanvasPosition(InMouseEvent);
			const FVector2D PointerDelta =
				PointerPosition - ChoicePanelDragStartPointerLocal;
			ChoicePanelSlot->SetPosition(ClampChoicePanelPosition(
				ChoicePanelDragStartPosition + PointerDelta));
		}

		return FReply::Handled().PreventThrottling();
	}

	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

void UTCGMatchHUDWidgetBase::NativeOnMouseCaptureLost(
	const FCaptureLostEvent& CaptureLostEvent)
{
	StopChoicePanelDrag();
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

FVector2D UTCGMatchHUDWidgetBase::GetChoicePointerCanvasPosition(
	const FPointerEvent& PointerEvent) const
{
	if (NativeHUDCanvas)
	{
		const FGeometry& CanvasGeometry = NativeHUDCanvas->GetCachedGeometry();
		if (CanvasGeometry.GetLocalSize().X > 0.0f
			&& CanvasGeometry.GetLocalSize().Y > 0.0f)
		{
			return CanvasGeometry.AbsoluteToLocal(PointerEvent.GetScreenSpacePosition());
		}
	}

	return GetCachedGeometry().AbsoluteToLocal(PointerEvent.GetScreenSpacePosition());
}

FVector2D UTCGMatchHUDWidgetBase::ClampChoicePanelPosition(
	const FVector2D& DesiredPosition) const
{
	if (!NativeChoicePanel_Border)
	{
		return DesiredPosition;
	}

	const UCanvasPanelSlot* ChoicePanelSlot =
		Cast<UCanvasPanelSlot>(NativeChoicePanel_Border->Slot);
	if (!ChoicePanelSlot)
	{
		return DesiredPosition;
	}

	FVector2D CanvasSize = NativeHUDCanvas
		? NativeHUDCanvas->GetCachedGeometry().GetLocalSize()
		: GetCachedGeometry().GetLocalSize();
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f)
	{
		UObject* WorldContext = const_cast<UTCGMatchHUDWidgetBase*>(this);
		CanvasSize = UWidgetLayoutLibrary::GetViewportSize(WorldContext);
		const float ViewportScale = FMath::Max(
			UWidgetLayoutLibrary::GetViewportScale(WorldContext),
			KINDA_SMALL_NUMBER);
		CanvasSize /= ViewportScale;
	}

	const FVector2D PanelSize = ChoicePanelSlot->GetSize();
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f
		|| PanelSize.X <= 1.0f || PanelSize.Y <= 1.0f)
	{
		return DesiredPosition;
	}

	constexpr float EdgeMargin = 12.0f;
	const FVector2D AnchorPosition(CanvasSize.X * 0.5f, CanvasSize.Y * 0.5f);
	const FVector2D AlignmentOffset = PanelSize * ChoicePanelSlot->GetAlignment();
	FVector2D DesiredTopLeft = AnchorPosition + DesiredPosition - AlignmentOffset;

	const auto ClampAxis = [EdgeMargin](
		const float Desired,
		const float CanvasExtent,
		const float PanelExtent)
	{
		const float Minimum = EdgeMargin;
		const float Maximum = CanvasExtent - PanelExtent - EdgeMargin;
		return Maximum >= Minimum
			? FMath::Clamp(Desired, Minimum, Maximum)
			: (CanvasExtent - PanelExtent) * 0.5f;
	};

	DesiredTopLeft.X = ClampAxis(DesiredTopLeft.X, CanvasSize.X, PanelSize.X);
	DesiredTopLeft.Y = ClampAxis(DesiredTopLeft.Y, CanvasSize.Y, PanelSize.Y);
	return DesiredTopLeft - AnchorPosition + AlignmentOffset;
}

void UTCGMatchHUDWidgetBase::ResetChoicePanelPosition()
{
	StopChoicePanelDrag();
	if (NativeChoicePanel_Border)
	{
		if (UCanvasPanelSlot* ChoicePanelSlot =
			Cast<UCanvasPanelSlot>(NativeChoicePanel_Border->Slot))
		{
			ChoicePanelSlot->SetPosition(
				ClampChoicePanelPosition(
					bChoiceCardBrowserOpen
						? ChoicePanelBrowserPosition
						: ChoicePanelDefaultPosition));
		}
	}
}

void UTCGMatchHUDWidgetBase::StopChoicePanelDrag()
{
	const bool bHadActiveDrag = bChoicePanelDragging;
	bChoicePanelDragging = false;
	ChoicePanelDragStartPointerLocal = FVector2D::ZeroVector;
	if (bHadActiveDrag && HasMouseCapture() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().ReleaseMouseCapture();
	}
}

void UTCGMatchHUDWidgetBase::CompleteDrawPresentation(const int32 PresentationIndex)
{
	if (!ActiveDrawPresentations.IsValidIndex(PresentationIndex))
	{
		return;
	}

	FTCGActiveDrawPresentation& ArrivedPresentation = ActiveDrawPresentations[PresentationIndex];
	ArrivedPresentation.bFlightComplete = true;
	const int32 FinishedSerial = ArrivedPresentation.PresentationSerial;
	const bool bLocalPlayerDraw = ArrivedPresentation.bLocalPlayerDraw;

	// Park each proxy over its invisible final fan slot. Revealing one card and
	// rebuilding after every stagger was the source of the visible centre snap.
	const bool bBatchStillFlying = ActiveDrawPresentations.ContainsByPredicate(
		[FinishedSerial, bLocalPlayerDraw](const FTCGActiveDrawPresentation& Presentation)
		{
			return Presentation.PresentationSerial == FinishedSerial
				&& Presentation.bLocalPlayerDraw == bLocalPlayerDraw
				&& !Presentation.bFlightComplete;
		});
	if (bBatchStillFlying)
	{
		return;
	}

	TArray<FGuid> FinishedLocalCardIds;
	int32 FinishedOpponentCards = 0;
	int32 FinishedOpponentResultingHandCount = 0;
	for (int32 ActiveIndex = ActiveDrawPresentations.Num() - 1; ActiveIndex >= 0; --ActiveIndex)
	{
		const FTCGActiveDrawPresentation& Finished = ActiveDrawPresentations[ActiveIndex];
		if (Finished.PresentationSerial != FinishedSerial
			|| Finished.bLocalPlayerDraw != bLocalPlayerDraw)
		{
			continue;
		}
		if (UTCGCardWidgetBase* FlyingCard = Finished.CardWidget.Get())
		{
			FlyingCard->RemoveFromParent();
		}
		if (Finished.bLocalPlayerDraw)
		{
			FinishedLocalCardIds.Add(Finished.LocalCardInstanceId);
		}
		else
		{
			++FinishedOpponentCards;
			FinishedOpponentResultingHandCount = FMath::Max(
				FinishedOpponentResultingHandCount,
				Finished.ResultingHandCount);
		}
		ActiveDrawPresentations.RemoveAt(ActiveIndex);
	}

	if (bLocalPlayerDraw)
	{
		for (const FGuid& CardInstanceId : FinishedLocalCardIds)
		{
			SuppressedLocalDrawCardIds.Remove(CardInstanceId);
		}
		RefreshDisplayedLocalHand();
	}
	else
	{
		PendingOpponentDrawArrivals = FMath::Max(
			0,
			PendingOpponentDrawArrivals - FinishedOpponentCards);
		DisplayedOpponentHandCount = FMath::Max(
			DisplayedOpponentHandCount,
			FinishedOpponentResultingHandCount);
		if (PendingOpponentDrawArrivals == 0)
		{
			DisplayedOpponentHandCount = HUDData.OpponentHandCount;
			TargetOpponentHandCount = HUDData.OpponentHandCount;
		}
		RenderedOpponentHandCount = INDEX_NONE;
		RefreshNativeOpponentHand();
		RefreshNativeHUDText();
	}

	TryFinishPlacementDrawPresentation(FinishedSerial);
	StartNextActionPresentation();
	RefreshHandPresentationAvailability();
}

void UTCGMatchHUDWidgetBase::UpdateCardTravelPresentation(const float InDeltaTime)
{
	if (!ActiveCardTravelPresentation.IsSet())
	{
		return;
	}

	FTCGActiveCardTravelPresentation& Presentation = ActiveCardTravelPresentation.GetValue();
	UTCGCardWidgetBase* TravelCard = Presentation.CardWidget.Get();
	UWidget* ProxyRoot = Presentation.ProxyRootWidget.Get();
	UCanvasPanelSlot* TravelSlot = ProxyRoot
		? Cast<UCanvasPanelSlot>(ProxyRoot->Slot)
		: nullptr;
	if (!TravelCard || !ProxyRoot || !TravelSlot)
	{
		FinishCardTravelPresentation(true);
		return;
	}

	Presentation.ElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
	const float LinearAlpha = FMath::Clamp(
		Presentation.ElapsedSeconds
			/ FMath::Max(Presentation.Request.DurationSeconds, KINDA_SMALL_NUMBER),
		0.0f,
		1.0f);
	const FCardTravelStyleParameters Style =
		GetCardTravelStyleParameters(Presentation.Request.VisualStyle);
	const float AnticipationFraction = FMath::Clamp(
		Style.AnticipationFraction,
		0.0f,
		0.30f);

	FVector2D TravelDirection =
		Presentation.Request.EndCanvasCenter - Presentation.Request.StartCanvasCenter;
	if (!TravelDirection.Normalize())
	{
		TravelDirection = FVector2D(1.0f, 0.0f);
	}
	const float SideSign = FMath::Abs(
		Presentation.Request.EndCanvasCenter.X - Presentation.Request.StartCanvasCenter.X) > 1.0f
		? FMath::Sign(
			Presentation.Request.EndCanvasCenter.X - Presentation.Request.StartCanvasCenter.X)
		: ((Presentation.Request.PresentationSerial & 1) == 0 ? 1.0f : -1.0f);

	FVector2D Position = Presentation.Request.StartCanvasCenter;
	FVector2D ProxySize = Presentation.Request.StartCanvasSize;
	float RotationDegrees = 0.0f;
	float Opacity = Style.InitialOpacity;
	float ImpactEnvelope = 0.0f;

	if (AnticipationFraction > KINDA_SMALL_NUMBER && LinearAlpha < AnticipationFraction)
	{
		const float AnticipationAlpha = FMath::SmoothStep(
			0.0f,
			1.0f,
			LinearAlpha / AnticipationFraction);
		const float AnticipationEnvelope = FMath::Sin(PI * AnticipationAlpha);
		Position +=
			(-TravelDirection * Style.AnticipationDistance
				+ FVector2D(0.0f, -Style.AnticipationLift))
			* AnticipationEnvelope;
		ProxySize *= 1.0f + (Style.AnticipationScale * AnticipationEnvelope);
		RotationDegrees =
			-SideSign * Style.FlightRotationDegrees * 0.36f * AnticipationEnvelope;
	}
	else
	{
		const float TravelLinearAlpha = FMath::Clamp(
			(LinearAlpha - AnticipationFraction)
				/ FMath::Max(1.0f - AnticipationFraction, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		const float SmoothedTravelAlpha = FMath::SmoothStep(
			0.0f,
			1.0f,
			TravelLinearAlpha);
		// Slow through the crest without inserting a hard pause or changing the
		// endpoints. With strength below one this remap stays monotonic.
		const float ApexDwellStrength = Presentation.Request.bEndsInHand
			? TCGPresentationTiming::CardToHandApexDwellStrength
			: Style.ApexDwellStrength;
		const float TravelAlpha = Presentation.Request.bEndsAtPlacementSlamStart
			? SmoothedTravelAlpha
			: RemapCardTravelAlphaForApexDwell(
				SmoothedTravelAlpha,
				ApexDwellStrength);
		const float OneMinusAlpha = 1.0f - TravelAlpha;
		if (Presentation.Request.bEndsAtPlacementSlamStart)
		{
			const float OneMinusAlphaSquared = OneMinusAlpha * OneMinusAlpha;
			const float TravelAlphaSquared = TravelAlpha * TravelAlpha;
			Position =
				(OneMinusAlphaSquared * OneMinusAlpha
					* Presentation.Request.StartCanvasCenter)
				+ (3.0f * OneMinusAlphaSquared * TravelAlpha
					* Presentation.ControlCanvasCenter)
				+ (3.0f * OneMinusAlpha * TravelAlphaSquared
					* Presentation.SecondControlCanvasCenter)
				+ (TravelAlphaSquared * TravelAlpha
					* Presentation.Request.EndCanvasCenter);
		}
		else
		{
			Position =
				(OneMinusAlpha * OneMinusAlpha * Presentation.Request.StartCanvasCenter)
				+ (2.0f * OneMinusAlpha * TravelAlpha * Presentation.ControlCanvasCenter)
				+ (TravelAlpha * TravelAlpha * Presentation.Request.EndCanvasCenter);
		}

		const float FlightEnvelope = FMath::Sin(PI * TravelAlpha);
		const float ImpactAlpha = FMath::Clamp(
			(TravelAlpha - 0.78f) / 0.22f,
			0.0f,
			1.0f);
		ImpactEnvelope = FMath::Sin(PI * ImpactAlpha);
		const float ScaleMultiplier = Presentation.Request.bEndsAtPlacementSlamStart
			? FMath::Lerp(
				1.0f,
				TCGPresentationMotion::PlacementSlamPeakScale,
				FMath::SmoothStep(0.0f, 1.0f, TravelAlpha))
			: (Presentation.Request.bEndsInHand
				? FMath::Lerp(
					1.0f,
					TCGPresentationMotion::CardToHandPeakScale,
					FlightEnvelope)
				: 1.0f
					+ (Style.FlightScale * FlightEnvelope)
					+ (Style.ImpactScale * ImpactEnvelope));
		ProxySize = FMath::Lerp(
			Presentation.Request.StartCanvasSize,
			Presentation.Request.EndCanvasSize,
			TravelAlpha) * ScaleMultiplier;
		RotationDegrees = SideSign * Style.FlightRotationDegrees * FlightEnvelope;
		if (Presentation.Request.bEndsAtPlacementSlamStart)
		{
			RotationDegrees += FMath::Lerp(
				0.0f,
				TCGPresentationMotion::PlacementSlamStartFaceAngleDegrees,
				FMath::SmoothStep(0.0f, 1.0f, TravelAlpha));
		}

		const float EntryOpacityAlpha = FMath::SmoothStep(
			0.0f,
			1.0f,
			FMath::Clamp(TravelAlpha / 0.24f, 0.0f, 1.0f));
		Opacity = FMath::Lerp(Style.InitialOpacity, 1.0f, EntryOpacityAlpha)
			- (Style.OpacityDip * FlightEnvelope);
	}

	ProxyRoot->SetRenderOpacity(FMath::Clamp(Opacity, 0.15f, 1.0f));
	ProxyRoot->SetRenderTransformAngle(RotationDegrees);

	// A hidden departure becomes public early enough to read before landing. A
	// public departure headed into a hidden zone stays readable until late in the
	// flight. Pinching through zero avoids a one-frame card-face pop.
	float FaceFlipScaleX = 1.0f;
	if (Presentation.Request.bStartFaceDown != Presentation.Request.bEndFaceDown)
	{
		const float FaceFlipCenter = Presentation.Request.bStartFaceDown ? 0.45f : 0.68f;
		constexpr float FaceFlipHalfWidth = 0.075f;
		FaceFlipScaleX = FMath::Clamp(
			FMath::Abs(LinearAlpha - FaceFlipCenter) / FaceFlipHalfWidth,
			0.025f,
			1.0f);

		const bool bShouldShowEndFace = LinearAlpha >= FaceFlipCenter;
		if (bShouldShowEndFace != Presentation.bShowingEndFaceState)
		{
			Presentation.bShowingEndFaceState = bShouldShowEndFace;
			FTCGCardWidgetData UpdatedCardData = Presentation.Request.CardData;
			UpdatedCardData.HandIndex = INDEX_NONE;
			UpdatedCardData.bIsFaceDown = bShouldShowEndFace
				? Presentation.Request.bEndFaceDown
				: Presentation.Request.bStartFaceDown;
			UpdatedCardData.bIsPlayable = false;
			UpdatedCardData.bCanOverlay = false;
			UpdatedCardData.bIsChoiceEligible = false;
			UpdatedCardData.bIsChoiceSelected = false;
			UpdatedCardData.bCanActivate = false;
			TravelCard->SetCardData(UpdatedCardData);
			if (Presentation.Request.VisualStyle == ETCGCardTravelVisualStyle::Destroyed)
			{
				TravelCard->SetDeathPresentationAmount(1.0f);
			}
		}
	}
	ProxyRoot->SetRenderScale(FVector2D(FaceFlipScaleX, 1.0f));
	TravelCard->SetEffectActivationPresentationAmount(
		ImpactEnvelope * Style.ImpactGlow,
		false);
	TravelSlot->SetPosition(Position);
	TravelSlot->SetSize(ProxySize);

	if (LinearAlpha >= 1.0f)
	{
		FinishCardTravelPresentation(true);
	}
}

void UTCGMatchHUDWidgetBase::FinishCardTravelPresentation(const bool bBroadcastCompletion)
{
	if (!ActiveCardTravelPresentation.IsSet())
	{
		return;
	}

	FTCGActiveCardTravelPresentation& Presentation = ActiveCardTravelPresentation.GetValue();
	const int32 PresentationSerial = Presentation.Request.PresentationSerial;
	if (UTCGCardWidgetBase* TravelCard =
		Presentation.CardWidget.Get())
	{
		TravelCard->ClearEffectActivationPresentation();
		TravelCard->ClearDeathPresentation();
	}
	if (UWidget* ProxyRoot = Presentation.ProxyRootWidget.Get())
	{
		ProxyRoot->SetRenderScale(FVector2D(1.0f, 1.0f));
		ProxyRoot->RemoveFromParent();
	}
	ActiveCardTravelPresentation.Reset();

	if (bBroadcastCompletion)
	{
		CardTravelPresentationFinishedEvent.Broadcast(PresentationSerial);
	}
}

bool UTCGMatchHUDWidgetBase::GetDrawDestination(
	const bool bLocalPlayerDraw,
	const int32 HandIndex,
	const int32 ResultingHandCount,
	FVector2D& OutPosition,
	FVector2D& OutSize,
	float& OutRotationDegrees) const
{
	OutPosition = FVector2D::ZeroVector;
	OutSize = FVector2D::ZeroVector;
	OutRotationDegrees = 0.0f;
	if (ResultingHandCount <= 0)
	{
		return false;
	}

	FVector2D CanvasSize = NativeHUDCanvas
		? NativeHUDCanvas->GetCachedGeometry().GetLocalSize()
		: FVector2D::ZeroVector;
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f)
	{
		UObject* WorldContext = const_cast<UTCGMatchHUDWidgetBase*>(this);
		CanvasSize = UWidgetLayoutLibrary::GetViewportSize(WorldContext);
		const float ViewportScale = FMath::Max(
			UWidgetLayoutLibrary::GetViewportScale(WorldContext),
			KINDA_SMALL_NUMBER);
		CanvasSize /= ViewportScale;
	}
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f)
	{
		return false;
	}

	const float CardWidth = bLocalPlayerDraw ? LocalHandCardWidth : OpponentHandCardWidth;
	const float CardHeight = bLocalPlayerDraw ? LocalHandCardHeight : OpponentHandCardHeight;
	const float MaximumDrop = bLocalPlayerDraw
		? LocalHandFanMaximumDrop
		: OpponentHandFanMaximumDrop;
	const float HorizontalMargin = bLocalPlayerDraw
		? LocalHandHorizontalMargin
		: OpponentHandHorizontalMargin;
	const float CardScale = ResultingHandCount > 12
		? FMath::Clamp(12.0f / static_cast<float>(ResultingHandCount), 0.72f, 1.0f)
		: 1.0f;
	const float ScaledCardWidth = CardWidth * CardScale;
	const float ScaledCardHeight = CardHeight * CardScale;
	const float AvailableWidth = LiveHandTrayWidth - (HorizontalMargin * 2.0f);
	const float CardStep = ResultingHandCount > 1
		? FMath::Min(
			ScaledCardWidth * 0.86f,
			FMath::Max(
				24.0f,
				(AvailableWidth - ScaledCardWidth)
					/ static_cast<float>(ResultingHandCount - 1)))
		: 0.0f;
	const float FanWidth = ScaledCardWidth
		+ (CardStep * FMath::Max(ResultingHandCount - 1, 0));
	const float FanStartX = (LiveHandTrayWidth - FanWidth) * 0.5f;
	const int32 ClampedHandIndex = FMath::Clamp(HandIndex, 0, ResultingHandCount - 1);
	const float HalfSpan = FMath::Max(
		0.5f * static_cast<float>(ResultingHandCount - 1),
		1.0f);
	const float NormalizedPosition =
		(static_cast<float>(ClampedHandIndex)
			- (0.5f * static_cast<float>(ResultingHandCount - 1))) / HalfSpan;
	const float FanDrop = bLocalPlayerDraw
		? FMath::Square(NormalizedPosition) * MaximumDrop
		: (1.0f - FMath::Square(NormalizedPosition)) * MaximumDrop;
	const float TrayLeft = (CanvasSize.X * 0.5f) + LiveHandCenterOffsetX
		- (LiveHandTrayWidth * 0.5f);
	const float UnrotatedCardCenterX = TrayLeft + FanStartX
		+ (CardStep * static_cast<float>(ClampedHandIndex))
		+ (ScaledCardWidth * 0.5f);
	const float UnrotatedCardCenterY = bLocalPlayerDraw
		? CanvasSize.Y + LocalHandBottomOffset - LiveHandFanBottomMargin
			+ FanDrop - (ScaledCardHeight * 0.5f)
		: OpponentHandTopOffset + FanDrop + (ScaledCardHeight * 0.5f);

	OutSize = FVector2D(ScaledCardWidth, ScaledCardHeight);
	OutRotationDegrees = bLocalPlayerDraw
		? NormalizedPosition * LocalHandFanMaximumRotation
		: -NormalizedPosition * LocalHandFanMaximumRotation;

	// The real hand cells rotate around their bottom centre (local) or top centre
	// (opponent). Aim the proxy's slot centre at the correspondingly rotated card
	// centre so the last flight frame and revealed fan card share the same pose.
	const float RotationRadians = FMath::DegreesToRadians(OutRotationDegrees);
	const FVector2D PivotToCentre(
		0.0f,
		bLocalPlayerDraw ? -(ScaledCardHeight * 0.5f) : ScaledCardHeight * 0.5f);
	const FVector2D RotatedPivotToCentre(
		(PivotToCentre.X * FMath::Cos(RotationRadians))
			- (PivotToCentre.Y * FMath::Sin(RotationRadians)),
		(PivotToCentre.X * FMath::Sin(RotationRadians))
			+ (PivotToCentre.Y * FMath::Cos(RotationRadians)));
	OutPosition = FVector2D(UnrotatedCardCenterX, UnrotatedCardCenterY)
		+ (RotatedPivotToCentre - PivotToCentre);
	return true;
}

void UTCGMatchHUDWidgetBase::RefreshActiveLocalDrawDestinations()
{
	if (ActiveDrawPresentations.IsEmpty())
	{
		return;
	}

	TArray<FGuid> DestinationOrder;
	DestinationOrder.Reserve(
		HUDData.LocalHand.Cards.Num() + PendingLocalDrawPlaceholderOrder.Num());
	for (const FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
	{
		if (CardData.CardInstanceId.IsValid())
		{
			DestinationOrder.AddUnique(CardData.CardInstanceId);
		}
	}
	for (const FGuid& CardInstanceId : PendingLocalDrawPlaceholderOrder)
	{
		if (CardInstanceId.IsValid())
		{
			DestinationOrder.AddUnique(CardInstanceId);
		}
	}

	const int32 DestinationHandCount = DestinationOrder.Num();
	if (DestinationHandCount <= 0)
	{
		return;
	}

	for (FTCGActiveDrawPresentation& Presentation : ActiveDrawPresentations)
	{
		if (!Presentation.bLocalPlayerDraw || !Presentation.LocalCardInstanceId.IsValid())
		{
			continue;
		}

		const int32 ResolvedIndex = DestinationOrder.IndexOfByKey(
			Presentation.LocalCardInstanceId);
		if (ResolvedIndex == INDEX_NONE)
		{
			continue;
		}

		FVector2D UpdatedEndPosition;
		FVector2D UpdatedEndSize;
		float UpdatedEndRotationDegrees = 0.0f;
		if (!GetDrawDestination(
			true,
			ResolvedIndex,
			DestinationHandCount,
			UpdatedEndPosition,
			UpdatedEndSize,
			UpdatedEndRotationDegrees))
		{
			continue;
		}

		Presentation.TargetHandIndex = ResolvedIndex;
		Presentation.ResultingHandCount = FMath::Max(
			Presentation.ResultingHandCount,
			DestinationHandCount);
		Presentation.EndPosition = UpdatedEndPosition;
		Presentation.EndSize = UpdatedEndSize;
		Presentation.EndRotationDegrees = UpdatedEndRotationDegrees;
		Presentation.ControlPosition =
			(Presentation.StartPosition + Presentation.EndPosition) * 0.5f;
		Presentation.ControlPosition.Y -= DrawCardArcControlOffset;

		// A completed proxy is parked over its invisible placeholder. Move it to
		// the revised slot too, so an overlapping later draw cannot make it snap
		// when both batches reveal the final combined fan.
		if (Presentation.bFlightComplete)
		{
			if (UTCGCardWidgetBase* FlyingCard = Presentation.CardWidget.Get())
			{
				FlyingCard->SetRenderTransformAngle(Presentation.EndRotationDegrees);
				if (UCanvasPanelSlot* FlyingSlot = Cast<UCanvasPanelSlot>(FlyingCard->Slot))
				{
					FlyingSlot->SetPosition(Presentation.EndPosition);
					FlyingSlot->SetSize(Presentation.EndSize);
				}
			}
		}
	}
}

void UTCGMatchHUDWidgetBase::RefreshDisplayedLocalHand()
{
	if (!HandWidget)
	{
		return;
	}

	FTCGHandWidgetData DisplayedHand = HUDData.LocalHand;
	DisplayedHand.Cards.RemoveAll([this](const FTCGCardWidgetData& CardData)
	{
		return SuppressedLocalTravelCardIds.Contains(CardData.CardInstanceId)
			|| PendingOutboundLocalHandRemovalIds.Contains(CardData.CardInstanceId);
	});

	// If the reliable presentation RPC arrives before the replicated hand array,
	// append its immutable snapshots as hidden cells. Existing cards move directly
	// to the final fan once and every flight gets a real landing place.
	for (const FGuid& CardInstanceId : PendingLocalDrawPlaceholderOrder)
	{
		if (DisplayedHand.Cards.ContainsByPredicate(
				[CardInstanceId](const FTCGCardWidgetData& CardData)
				{
					return CardData.CardInstanceId == CardInstanceId;
				}))
		{
			continue;
		}
		if (const FTCGCardWidgetData* Placeholder =
			PendingLocalDrawPlaceholderCards.Find(CardInstanceId))
		{
			FTCGCardWidgetData PlaceholderData = *Placeholder;
			PlaceholderData.HandIndex = DisplayedHand.Cards.Num();
			PlaceholderData.bIsPlayable = false;
			DisplayedHand.Cards.Add(MoveTemp(PlaceholderData));
		}
	}
	if (!DisplayedHand.Cards.ContainsByPredicate([&DisplayedHand](const FTCGCardWidgetData& CardData)
	{
		return CardData.HandIndex == DisplayedHand.SelectedHandIndex;
	}))
	{
		DisplayedHand.SelectedHandIndex = INDEX_NONE;
	}
	HandWidget->SetHandData(DisplayedHand);
	HandWidget->SetPresentationSuppressedCardIds(SuppressedLocalDrawCardIds);

	// Once replication contains an arrived snapshot, its temporary copy is no
	// longer needed. Cleanup happens after construction so RPC-first delivery can
	// display the revealed placeholder until the authoritative array catches up.
	PendingLocalDrawPlaceholderOrder.RemoveAll([this](const FGuid& CardInstanceId)
	{
		const bool bReplicated = HUDData.LocalHand.Cards.ContainsByPredicate(
			[CardInstanceId](const FTCGCardWidgetData& CardData)
			{
				return CardData.CardInstanceId == CardInstanceId;
			});
		if (bReplicated && !SuppressedLocalDrawCardIds.Contains(CardInstanceId))
		{
			PendingLocalDrawPlaceholderCards.Remove(CardInstanceId);
			return true;
		}
		return false;
	});
}

void UTCGMatchHUDWidgetBase::RefreshHandPresentationAvailability()
{
	if (!HandWidget)
	{
		return;
	}

	const bool bCanPresentPlayableCards = HUDData.bLocalHandActionable
		&& !bBattlePresentationActive
		&& !bActionPresentationActive
		&& QueuedActionPresentations.IsEmpty()
		&& !bChoicePresentationVisible
		&& !bCardBrowserOpen
		&& DeferredDrawPresentations.IsEmpty()
		&& ActiveDrawPresentations.IsEmpty()
		&& PlacementTurnDrawPresentationSerials.IsEmpty()
		&& SuppressedLocalDrawCardIds.IsEmpty()
		&& SuppressedLocalTravelCardIds.IsEmpty()
		&& PendingOpponentDrawArrivals <= 0;
	HandWidget->SetPlayablePresentationActive(bCanPresentPlayableCards);
}

void UTCGMatchHUDWidgetBase::SelectHandCard(const int32 HandIndex)
{
	FTCGCardWidgetData SelectedCardData;
	if (!HUDData.LocalHand.Cards.IsValidIndex(HandIndex))
	{
		bool bFound = false;
		for (const FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
		{
			if (CardData.HandIndex == HandIndex)
			{
				SelectedCardData = CardData;
				bFound = true;
				break;
			}
		}

		if (!bFound)
		{
			return;
		}
	}
	else
	{
		SelectedCardData = HUDData.LocalHand.Cards[HandIndex];
	}

	HUDData.LocalHand.SelectedHandIndex = SelectedCardData.HandIndex;

	if (HandWidget)
	{
		HandWidget->SelectHandCard(SelectedCardData.HandIndex);
		return;
	}

	if (CardDetailWidget)
	{
		CardDetailWidget->SetCardData(SelectedCardData);
	}
	SetManualActivationAction(false, false);

	OnHUDHandCardSelected.Broadcast(SelectedCardData.HandIndex, SelectedCardData.SourceObject);
	BP_OnSelectionChanged(SelectedCardData.HandIndex, SelectedCardData.SourceObject);
}

void UTCGMatchHUDWidgetBase::HandleHandCardPressed(const int32 HandIndex, UObject* SourceObject)
{
	// The hand selects and broadcasts before this press event, so repeating selection here
	// would fire controller selection twice at the start of every drag.
	OnHUDHandCardPressed.Broadcast(HandIndex, SourceObject);
}

void UTCGMatchHUDWidgetBase::HandleHandCardReleased(const int32 HandIndex, UObject* SourceObject)
{
	OnHUDHandCardReleased.Broadcast(HandIndex, SourceObject);
}

void UTCGMatchHUDWidgetBase::ClearSelection()
{
	HUDData.LocalHand.SelectedHandIndex = INDEX_NONE;

	if (HandWidget)
	{
		HandWidget->ClearHandSelection();
	}

	if (CardDetailWidget)
	{
		CardDetailWidget->ClearCardData();
	}
	SetManualActivationAction(false, false);

	BP_OnSelectionChanged(INDEX_NONE, nullptr);
}

void UTCGMatchHUDWidgetBase::InspectCard(const FTCGCardWidgetData& InCardData)
{
	HUDData.LocalHand.SelectedHandIndex = INDEX_NONE;

	if (HandWidget)
	{
		HandWidget->ClearHandSelection();
	}

	if (CardDetailWidget)
	{
		CardDetailWidget->SetCardData(InCardData);
	}
	SetManualActivationAction(InCardData.bCanActivate, InCardData.bCanActivate);

	BP_OnSelectionChanged(INDEX_NONE, nullptr);
}

void UTCGMatchHUDWidgetBase::PreviewCard(const FTCGCardWidgetData& InCardData)
{
	// Never let an anonymous card back become an information channel. Local-hand
	// and public-pile widgets are face up, while concealed opponent cards remain
	// ineligible even if a Blueprint forwards a hover event here.
	if (InCardData.bIsFaceDown || !InCardData.CardInstanceId.IsValid())
	{
		return;
	}

	if (CardDetailWidget)
	{
		CardDetailWidget->SetCardData(InCardData);
	}
}

void UTCGMatchHUDWidgetBase::PlayHandEffectActivation(
	const FTCGCardWidgetData& CardData,
	const bool bLocalOwner,
	const float DurationSeconds,
	const int32 ChainSerial,
	const int32 ChainIndex,
	const bool bIsLatestChainLink)
{
	if (!CardData.CardInstanceId.IsValid())
	{
		return;
	}

	// Every public activation also becomes the current readable card preview.
	InspectCard(CardData);

	if (bLocalOwner)
	{
		ClearLocalHandEffectProxy();
		const bool bPlayedInRenderedHand = HandWidget
			&& HandWidget->PlayEffectActivationPresentation(
				CardData.CardInstanceId,
				DurationSeconds);
		if (bPlayedInRenderedHand && ChainSerial != INDEX_NONE && ChainIndex > 0)
		{
			HandWidget->SetChainLinkPresentation(
				CardData.CardInstanceId,
				ChainSerial,
				ChainIndex,
				bIsLatestChainLink);
		}
		if (!bPlayedInRenderedHand)
		{
			PlayLocalHandEffectProxy(CardData, DurationSeconds);
			if (NativeLocalHandEffectProxyWidget
				&& ChainSerial != INDEX_NONE
				&& ChainIndex > 0)
			{
				NativeLocalHandEffectProxyWidget->SetChainLinkPresentation(
					ChainSerial,
					ChainIndex,
					bIsLatestChainLink);
			}
		}
		return;
	}

	OpponentHandEffectRevealData = CardData;
	OpponentHandEffectRevealData.bIsFaceDown = false;
	OpponentHandEffectRevealData.bIsPlayable = false;
	OpponentHandEffectRevealData.bCanOverlay = false;
	if (OpponentHandEffectRevealData.HandIndex == INDEX_NONE)
	{
		// Presentation events normally carry the pre-resolution hand index. Keep a
		// sensible fallback for a card that left the hand before replication arrived.
		OpponentHandEffectRevealData.HandIndex = FMath::Max(0, DisplayedOpponentHandCount / 2);
	}

	bOpponentHandEffectRevealActive = true;
	OpponentHandEffectChainSerial = ChainSerial;
	OpponentHandEffectChainIndex = ChainIndex;
	bOpponentHandEffectLatestChainLink = bIsLatestChainLink;
	OpponentHandEffectRevealEndTimeSeconds = GetWorld()
		? GetWorld()->GetTimeSeconds() + FMath::Max(DurationSeconds, 0.05f)
		: FMath::Max(DurationSeconds, 0.05f);

	// The public count may be unchanged, but the contents of exactly one slot changed.
	RenderedOpponentHandCount = INDEX_NONE;
	RefreshNativeOpponentHand();
}

void UTCGMatchHUDWidgetBase::SetHandCardChainLinkPresentation(
	const FGuid& CardInstanceId,
	const int32 ChainSerial,
	const int32 ChainIndex,
	const bool bIsLatestChainLink)
{
	if (!CardInstanceId.IsValid())
	{
		return;
	}
	if (HandWidget)
	{
		HandWidget->SetChainLinkPresentation(
			CardInstanceId, ChainSerial, ChainIndex, bIsLatestChainLink);
	}
	if (NativeLocalHandEffectProxyWidget
		&& NativeLocalHandEffectProxyWidget->GetCardData().CardInstanceId == CardInstanceId)
	{
		NativeLocalHandEffectProxyWidget->SetChainLinkPresentation(
			ChainSerial, ChainIndex, bIsLatestChainLink);
	}
	if (NativeOpponentHandEffectCardWidget
		&& NativeOpponentHandEffectCardWidget->GetCardData().CardInstanceId == CardInstanceId)
	{
		OpponentHandEffectChainSerial = ChainSerial;
		OpponentHandEffectChainIndex = ChainIndex;
		bOpponentHandEffectLatestChainLink = bIsLatestChainLink;
		NativeOpponentHandEffectCardWidget->SetChainLinkPresentation(
			ChainSerial, ChainIndex, bIsLatestChainLink);
	}
}

void UTCGMatchHUDWidgetBase::SetTravelCardChainLinkPresentations(
	const FGuid& CardInstanceId,
	const TArray<FTCGChainLinkBadgePresentation>& Presentations)
{
	if (!ActiveCardTravelPresentation.IsSet()
		|| ActiveCardTravelPresentation->Request.CardData.CardInstanceId != CardInstanceId)
	{
		return;
	}

	if (UTCGCardWidgetBase* TravelCard = ActiveCardTravelPresentation->CardWidget.Get())
	{
		TravelCard->SetChainLinkPresentations(Presentations);
	}
}

void UTCGMatchHUDWidgetBase::ClearChainLinkPresentations()
{
	if (HandWidget)
	{
		HandWidget->ClearChainLinkPresentations();
	}
	if (NativeLocalHandEffectProxyWidget)
	{
		NativeLocalHandEffectProxyWidget->ClearChainLinkPresentation();
	}
	if (NativeOpponentHandEffectCardWidget)
	{
		NativeOpponentHandEffectCardWidget->ClearChainLinkPresentation();
	}
	if (ActiveCardTravelPresentation.IsSet())
	{
		if (UTCGCardWidgetBase* TravelCard = ActiveCardTravelPresentation->CardWidget.Get())
		{
			TravelCard->ClearChainLinkPresentation();
		}
	}
	OpponentHandEffectChainSerial = INDEX_NONE;
	OpponentHandEffectChainIndex = INDEX_NONE;
	bOpponentHandEffectLatestChainLink = false;
}

void UTCGMatchHUDWidgetBase::PlayLocalHandEffectProxy(
	const FTCGCardWidgetData& CardData,
	const float DurationSeconds)
{
	if (!CardData.CardInstanceId.IsValid())
	{
		return;
	}

	FTCGCardWidgetData ProxyData = CardData;
	ProxyData.bIsFaceDown = false;
	ProxyData.bIsPlayable = false;
	ProxyData.bCanOverlay = false;

	NativeLocalHandEffectProxyWidget = CreateWidget<UTCGCardWidgetBase>(
		GetOwningPlayer(),
		UTCGCardWidgetBase::StaticClass());
	if (!NativeLocalHandEffectProxyWidget)
	{
		return;
	}

	NativeLocalHandEffectProxyWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	NativeLocalHandEffectProxyWidget->SetCardData(ProxyData);
	NativeLocalHandEffectProxyWidget->SetSelected(false);
	NativeLocalHandEffectProxyWidget->SetHoverPresentationEnabled(false);
	NativeLocalHandEffectProxyWidget->SetPlayablePresentationEnabled(false);

	constexpr float HandDesignWidth = LiveHandTrayWidth;
	constexpr float HandDesignHeight = LocalHandTrayHeight;
	constexpr float HandCenterOffsetX = LiveHandCenterOffsetX;
	constexpr float HandBottomOffset = LocalHandBottomOffset;
	constexpr float HorizontalMargin = LocalHandHorizontalMargin;
	constexpr float CardWidth = LocalHandCardWidth;
	constexpr float CardHeight = LocalHandCardHeight;
	constexpr float CardCellHeight = LocalHandCardCellHeight;
	constexpr float FanBottomMargin = LiveHandFanBottomMargin;
	constexpr float MaximumFanRotation = LocalHandFanMaximumRotation;
	constexpr float MaximumFanDrop = LocalHandFanMaximumDrop;

	bool bCardStillInReplicatedHand = false;
	for (const FTCGCardWidgetData& HandCard : HUDData.LocalHand.Cards)
	{
		if (HandCard.CardInstanceId == CardData.CardInstanceId)
		{
			bCardStillInReplicatedHand = true;
			break;
		}
	}

	const int32 PresentationCardCount = FMath::Max(
		1,
		HUDData.LocalHand.Cards.Num() + (bCardStillInReplicatedHand ? 0 : 1));
	const int32 PresentationHandIndex = FMath::Clamp(
		CardData.HandIndex == INDEX_NONE ? PresentationCardCount / 2 : CardData.HandIndex,
		0,
		PresentationCardCount - 1);
	const float CardScale = PresentationCardCount > 12
		? FMath::Clamp(12.0f / static_cast<float>(PresentationCardCount), 0.72f, 1.0f)
		: 1.0f;
	const float ScaledCardWidth = CardWidth * CardScale;
	const float ScaledCardHeight = CardHeight * CardScale;
	const float ScaledCellHeight = CardCellHeight * CardScale;
	const float AvailableWidth = HandDesignWidth - (HorizontalMargin * 2.0f);
	const float FanWidthBudget = AvailableWidth;
	const float CardStep = PresentationCardCount > 1
		? FMath::Min(
			ScaledCardWidth * 0.86f,
			FMath::Max(
				24.0f,
				(FanWidthBudget - ScaledCardWidth) / static_cast<float>(PresentationCardCount - 1)))
		: 0.0f;
	const float FanWidth = ScaledCardWidth
		+ (CardStep * FMath::Max(PresentationCardCount - 1, 0));
	const float FanStartX = (HandDesignWidth - FanWidth) * 0.5f;
	const float HalfSpan = FMath::Max(
		0.5f * static_cast<float>(PresentationCardCount - 1),
		1.0f);
	const float NormalizedPosition =
		(static_cast<float>(PresentationHandIndex)
			- (0.5f * static_cast<float>(PresentationCardCount - 1))) / HalfSpan;
	const float ArchDrop = FMath::Square(NormalizedPosition) * MaximumFanDrop;
	const float LocalTop = HandDesignHeight
		- FanBottomMargin
		- ScaledCellHeight
		+ ArchDrop;

	if (NativeHUDCanvas && WidgetTree)
	{
		UScaleBox* CardScaleBox = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), NAME_None);
		CardScaleBox->SetStretch(EStretch::ScaleToFit);
		CardScaleBox->SetStretchDirection(EStretchDirection::DownOnly);
		CardScaleBox->SetVisibility(ESlateVisibility::HitTestInvisible);
		CardScaleBox->SetContent(NativeLocalHandEffectProxyWidget);
		if (UScaleBoxSlot* CardContentSlot = Cast<UScaleBoxSlot>(NativeLocalHandEffectProxyWidget->Slot))
		{
			CardContentSlot->SetHorizontalAlignment(HAlign_Center);
			CardContentSlot->SetVerticalAlignment(VAlign_Bottom);
		}

		NativeLocalHandEffectProxyContainer = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), NAME_None);
		NativeLocalHandEffectProxyContainer->SetWidthOverride(ScaledCardWidth);
		NativeLocalHandEffectProxyContainer->SetHeightOverride(ScaledCellHeight);
		NativeLocalHandEffectProxyContainer->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeLocalHandEffectProxyContainer->SetContent(CardScaleBox);
		NativeLocalHandEffectProxyContainer->SetRenderTransformPivot(FVector2D(0.5f, 1.0f));
		NativeLocalHandEffectProxyContainer->SetRenderTransformAngle(
			NormalizedPosition * MaximumFanRotation);

		UCanvasPanelSlot* ProxySlot = NativeHUDCanvas->AddChildToCanvas(
			NativeLocalHandEffectProxyContainer);
		ConfigureCanvasSlot(
			*ProxySlot,
			FAnchors(0.5f, 1.0f),
			FVector2D::ZeroVector,
			FVector2D(
				HandCenterOffsetX - (HandDesignWidth * 0.5f) + FanStartX
					+ (CardStep * static_cast<float>(PresentationHandIndex)),
				HandBottomOffset - HandDesignHeight + LocalTop),
			FVector2D(ScaledCardWidth, ScaledCellHeight));
		ProxySlot->SetZOrder(90);
	}
	else
	{
		// Blueprint-authored HUDs may not expose their panel hierarchy. A player-screen
		// proxy still provides the public cue without becoming interactive or requiring
		// a native-layout assumption.
		FVector2D ViewportSize = UWidgetLayoutLibrary::GetViewportSize(this);
		const float ViewportScale = FMath::Max(
			UWidgetLayoutLibrary::GetViewportScale(this),
			KINDA_SMALL_NUMBER);
		ViewportSize /= ViewportScale;
		NativeLocalHandEffectProxyWidget->SetAlignmentInViewport(FVector2D(0.5f, 1.0f));
		NativeLocalHandEffectProxyWidget->SetDesiredSizeInViewport(
			FVector2D(ScaledCardWidth, ScaledCardHeight));
		NativeLocalHandEffectProxyWidget->SetPositionInViewport(
			FVector2D(
				(ViewportSize.X * 0.5f) + HandCenterOffsetX,
				ViewportSize.Y + 18.0f),
			false);
		NativeLocalHandEffectProxyWidget->AddToPlayerScreen(90);
	}

	const float CueSeconds = FMath::Max(DurationSeconds, 0.05f);
	NativeLocalHandEffectProxyWidget->PlayEffectActivationPresentation(CueSeconds);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			LocalHandEffectProxyTimerHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				ClearLocalHandEffectProxy();
			}),
			CueSeconds,
			false);
	}
}

void UTCGMatchHUDWidgetBase::ClearLocalHandEffectProxy()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LocalHandEffectProxyTimerHandle);
	}
	if (NativeLocalHandEffectProxyContainer)
	{
		NativeLocalHandEffectProxyContainer->RemoveFromParent();
	}
	else if (NativeLocalHandEffectProxyWidget)
	{
		NativeLocalHandEffectProxyWidget->RemoveFromParent();
	}
	NativeLocalHandEffectProxyContainer = nullptr;
	NativeLocalHandEffectProxyWidget = nullptr;
}

void UTCGMatchHUDWidgetBase::ClearOpponentHandEffectReveal()
{
	if (!bOpponentHandEffectRevealActive && !NativeOpponentHandEffectCardWidget)
	{
		return;
	}

	bOpponentHandEffectRevealActive = false;
	OpponentHandEffectRevealData = FTCGCardWidgetData();
	OpponentHandEffectRevealEndTimeSeconds = -1.0f;
	OpponentHandEffectChainSerial = INDEX_NONE;
	OpponentHandEffectChainIndex = INDEX_NONE;
	bOpponentHandEffectLatestChainLink = false;
	NativeOpponentHandEffectCardWidget = nullptr;
	RenderedOpponentHandCount = INDEX_NONE;
	RefreshNativeOpponentHand();
}

void UTCGMatchHUDWidgetBase::OpenCardBrowser(FText Title, const TArray<FTCGCardWidgetData>& Cards)
{
	if (bBattlePresentationActive)
	{
		return;
	}

	InspectionCardBrowserTitle = MoveTemp(Title);
	InspectionCardBrowserCards = Cards;
	for (int32 CardIndex = 0; CardIndex < InspectionCardBrowserCards.Num(); ++CardIndex)
	{
		InspectionCardBrowserCards[CardIndex].HandIndex = CardIndex;
	}
	bInspectionCardBrowserOpen = true;
	RefreshNativeCardBrowser();
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::CloseCardBrowser()
{
	// This legacy/public API represents the optional pile inspector. A rules
	// browser belongs to the active effect and must survive until that choice is
	// explicitly cleared or replaced by the PlayerController.
	bInspectionCardBrowserOpen = false;
	InspectionCardBrowserTitle = FText::GetEmpty();
	InspectionCardBrowserCards.Reset();
	RefreshNativeCardBrowser();
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::OpenChoiceCardBrowser(
	FText Title,
	const TArray<FTCGCardWidgetData>& Cards,
	const TArray<FGuid>& SelectedCardInstanceIds)
{
	const bool bWasOpen = bChoiceCardBrowserOpen;
	ChoiceCardBrowserTitle = MoveTemp(Title);
	ChoiceCardBrowserCards = Cards;
	ChoiceSelectedCardInstanceIds.Reset();
	for (const FGuid& CardInstanceId : SelectedCardInstanceIds)
	{
		if (CardInstanceId.IsValid())
		{
			ChoiceSelectedCardInstanceIds.Add(CardInstanceId);
		}
	}
	for (int32 CardIndex = 0; CardIndex < ChoiceCardBrowserCards.Num(); ++CardIndex)
	{
		FTCGCardWidgetData& CardData = ChoiceCardBrowserCards[CardIndex];
		CardData.HandIndex = CardIndex;
		CardData.bIsChoiceSelected = ChoiceSelectedCardInstanceIds.Contains(CardData.CardInstanceId);
	}

	bChoiceCardBrowserOpen = true;
	RefreshNativeCardBrowser();
	RefreshNativePlayerChoicePresentation();
	if (!bWasOpen)
	{
		ResetChoicePanelPosition();
	}
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::ClearChoiceCardBrowser()
{
	const bool bWasOpen = bChoiceCardBrowserOpen;
	bChoiceCardBrowserOpen = false;
	ChoiceCardBrowserTitle = FText::GetEmpty();
	ChoiceCardBrowserCards.Reset();
	ChoiceSelectedCardInstanceIds.Reset();
	RefreshNativeCardBrowser();
	RefreshNativePlayerChoicePresentation();
	if (bWasOpen && bChoicePresentationVisible)
	{
		ResetChoicePanelPosition();
	}
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::UpdateChoiceCardSelection(
	const TArray<FGuid>& SelectedCardInstanceIds)
{
	ChoiceSelectedCardInstanceIds.Reset();
	for (const FGuid& CardInstanceId : SelectedCardInstanceIds)
	{
		if (CardInstanceId.IsValid())
		{
			ChoiceSelectedCardInstanceIds.Add(CardInstanceId);
		}
	}

	for (FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
	{
		CardData.bIsChoiceSelected = ChoiceSelectedCardInstanceIds.Contains(CardData.CardInstanceId);
	}
	for (FTCGCardWidgetData& CardData : ChoiceCardBrowserCards)
	{
		CardData.bIsChoiceSelected = ChoiceSelectedCardInstanceIds.Contains(CardData.CardInstanceId);
	}

	HUDData.LocalHand.SelectedHandIndex = INDEX_NONE;
	RefreshDisplayedLocalHand();
	RefreshNativePlayerChoicePresentation();
}

void UTCGMatchHUDWidgetBase::UpdateChoiceCardPresentation(
	const TArray<FGuid>& EligibleCardInstanceIds,
	const TArray<FGuid>& SelectedCardInstanceIds,
	const bool bShowTargetSelectionReticles)
{
	TSet<FGuid> EligibleCardIds;
	for (const FGuid& CardInstanceId : EligibleCardInstanceIds)
	{
		if (CardInstanceId.IsValid())
		{
			EligibleCardIds.Add(CardInstanceId);
		}
	}

	ChoiceSelectedCardInstanceIds.Reset();
	for (const FGuid& CardInstanceId : SelectedCardInstanceIds)
	{
		if (CardInstanceId.IsValid())
		{
			ChoiceSelectedCardInstanceIds.Add(CardInstanceId);
		}
	}

	for (FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
	{
		CardData.bIsChoiceEligible = EligibleCardIds.Contains(CardData.CardInstanceId);
		CardData.bIsChoiceSelected =
			ChoiceSelectedCardInstanceIds.Contains(CardData.CardInstanceId);
		CardData.bShowChoiceTargetReticle =
			bShowTargetSelectionReticles && CardData.bIsChoiceSelected;
	}
	for (FTCGCardWidgetData& CardData : ChoiceCardBrowserCards)
	{
		CardData.bIsChoiceEligible = EligibleCardIds.Contains(CardData.CardInstanceId);
		CardData.bIsChoiceSelected =
			ChoiceSelectedCardInstanceIds.Contains(CardData.CardInstanceId);
		CardData.bShowChoiceTargetReticle =
			bShowTargetSelectionReticles && CardData.bIsChoiceSelected;
	}

	HUDData.LocalHand.SelectedHandIndex = INDEX_NONE;
	RefreshDisplayedLocalHand();
	RefreshNativePlayerChoicePresentation();
}

void UTCGMatchHUDWidgetBase::SetPlayerChoicePresentation(
	const bool bVisible,
	const bool bLocalChooser,
	FText Heading,
	FText SourceCardLabel,
	const FTCGCardWidgetData& SourceCardData,
	const bool bHasSourceCardData,
	FText EffectName,
	FText EffectText,
	FText Instruction,
	FText SequenceInstruction,
	FText Progress,
	FText ConfirmLabel,
	FText CancelLabel,
	const bool bCanConfirm,
	const bool bCanCancel,
	const bool bConfirmOnPress)
{
	const bool bOpeningNewChoice = bVisible
		&& (!bChoicePresentationVisible
			|| bChoiceLocalChooser != bLocalChooser
			|| ChoiceSourceCardData.CardInstanceId != SourceCardData.CardInstanceId
			|| !ChoiceHeading.EqualTo(Heading)
			|| !ChoiceEffectName.EqualTo(EffectName));
	bChoicePresentationVisible = bVisible;
	bChoiceLocalChooser = bLocalChooser;
	bChoiceCanConfirm = bCanConfirm;
	bChoiceCanCancel = bCanCancel;
	bChoiceConfirmOnPress = bConfirmOnPress;
	if (bOpeningNewChoice || !bVisible || !bConfirmOnPress)
	{
		bChoiceConfirmPressConsumed = false;
	}
	ChoiceHeading = MoveTemp(Heading);
	ChoiceSourceCardLabel = MoveTemp(SourceCardLabel);
	ChoiceSourceCardData = SourceCardData;
	bChoiceHasSourceCardData = bHasSourceCardData;
	ChoiceEffectName = MoveTemp(EffectName);
	ChoiceEffectText = MoveTemp(EffectText);
	ChoiceInstruction = MoveTemp(Instruction);
	ChoiceSequenceInstruction = MoveTemp(SequenceInstruction);
	ChoiceProgress = MoveTemp(Progress);
	ChoiceConfirmLabel = MoveTemp(ConfirmLabel);
	ChoiceCancelLabel = MoveTemp(CancelLabel);
	RefreshNativePlayerChoicePresentation();
	RefreshNativeHUDText();
	if (bOpeningNewChoice || !bVisible)
	{
		ResetChoicePanelPosition();
	}
	RefreshNativeCardBrowser();
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::ClearPlayerChoicePresentation()
{
	StopChoicePanelDrag();
	bChoicePresentationVisible = false;
	bChoiceLocalChooser = false;
	bChoiceCanConfirm = false;
	bChoiceCanCancel = false;
	bChoiceConfirmOnPress = false;
	bChoiceConfirmPressConsumed = false;
	ChoiceHeading = FText::GetEmpty();
	ChoiceSourceCardLabel = FText::GetEmpty();
	ChoiceSourceCardData = FTCGCardWidgetData();
	bChoiceHasSourceCardData = false;
	ChoiceEffectName = FText::GetEmpty();
	ChoiceEffectText = FText::GetEmpty();
	ChoiceInstruction = FText::GetEmpty();
	ChoiceSequenceInstruction = FText::GetEmpty();
	ChoiceProgress = FText::GetEmpty();
	ChoiceConfirmLabel = FText::GetEmpty();
	ChoiceCancelLabel = FText::GetEmpty();
	ChoiceSelectedCardInstanceIds.Reset();
	for (FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
	{
		CardData.bIsChoiceEligible = false;
		CardData.bIsChoiceSelected = false;
		CardData.bShowChoiceTargetReticle = false;
	}
	ClearChoiceCardBrowser();
	RefreshDisplayedLocalHand();
	RefreshNativePlayerChoicePresentation();
	RefreshNativeHUDText();
	ResetChoicePanelPosition();
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::SetManualActivationAction(
	const bool bVisible,
	const bool bEnabled)
{
	bManualActivationVisible = bVisible;
	bManualActivationEnabled = bEnabled;
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::SetEndTurnAction(
	const bool bVisible,
	const bool bEnabled)
{
	bEndTurnVisible = bVisible;
	bEndTurnEnabled = bEnabled;
	RefreshNativeEndTurnAction();
}

void UTCGMatchHUDWidgetBase::UpdateEndTurnAttentionAnimation(const float InDeltaTime)
{
	if (!bEndTurnAttentionActive || !NativeEndTurn_Button || !NativeEndTurn_GlowBorder)
	{
		return;
	}

	EndTurnAttentionPulseSeconds += FMath::Max(0.0f, InDeltaTime);
	const float Wave = 0.5f + (0.5f * FMath::Sin(EndTurnAttentionPulseSeconds * 3.5f));
	const float Scale = 1.0f + (0.025f * Wave);
	NativeEndTurn_GlowBorder->SetRenderScale(FVector2D(Scale, Scale));
	NativeEndTurn_GlowBorder->SetBrushColor(FLinearColor(
		HUDBrightGold.R,
		HUDBrightGold.G,
		HUDBrightGold.B,
		0.18f + (0.62f * Wave)));
	NativeEndTurn_Button->SetBackgroundColor(FLinearColor::LerpUsingHSV(
		HUDGold,
		HUDBrightGold,
		Wave));
}

void UTCGMatchHUDWidgetBase::ResetEndTurnAttentionVisuals()
{
	EndTurnAttentionPulseSeconds = 0.0f;
	if (NativeEndTurn_GlowBorder)
	{
		NativeEndTurn_GlowBorder->SetRenderScale(FVector2D(1.0f, 1.0f));
		NativeEndTurn_GlowBorder->SetBrushColor(FLinearColor::Transparent);
	}
}

void UTCGMatchHUDWidgetBase::SetBattlePresentationActive(const bool bActive)
{
	const bool bChanged = bBattlePresentationActive != bActive;
	bBattlePresentationActive = bActive;
	if (bBattlePresentationActive)
	{
		CloseCardBrowser();
		ClearChoiceCardBrowser();
	}
	RefreshNativeHUDText();
	if (bChanged)
	{
		RefreshPhaseTransitionSignature(true);
	}
	RefreshHandPresentationAvailability();
	RefreshNativeManualActivationAction();
}

void UTCGMatchHUDWidgetBase::SetBattlePresentationCue(FText CueText, const bool bEffectCue)
{
	BattlePresentationCueText = MoveTemp(CueText);
	bBattlePresentationEffectCue = bEffectCue;
	RefreshNativeBattlePresentation();
}

void UTCGMatchHUDWidgetBase::QueueActionPresentation(
	FText Heading,
	FText Detail,
	const float DurationSeconds,
	const bool bGold)
{
	if (Heading.IsEmpty())
	{
		return;
	}
	const bool bOpeningDuel = Heading.ToString().Equals(TEXT("DUEL"), ESearchCase::IgnoreCase);
	if (bOpeningDuel && bOpeningDuelQueuedOrShown)
	{
		return;
	}
	bOpeningDuelQueuedOrShown |= bOpeningDuel;

	FTCGQueuedActionPresentation& Entry = QueuedActionPresentations.AddDefaulted_GetRef();
	Entry.Heading = MoveTemp(Heading);
	Entry.Detail = MoveTemp(Detail);
	Entry.DurationSeconds = FMath::Max(0.15f, DurationSeconds);
	Entry.bGold = bGold;
	Entry.bWaitForDrawPresentations = bOpeningDuel;
	Entry.bSlideOutRight = bOpeningDuel;
	StartNextActionPresentation();
}

void UTCGMatchHUDWidgetBase::EnsureOpeningDuelQueued()
{
	if (bOpeningDuelQueuedOrShown)
	{
		return;
	}

	QueueActionPresentation(
		NSLOCTEXT("TCGMatchPresentation", "OpeningDuel", "DUEL"),
		FText::GetEmpty(),
		2.0f,
		true);
}

void UTCGMatchHUDWidgetBase::ClearActionPresentations()
{
	QueuedActionPresentations.Reset();
	bActionPresentationActive = false;
	bCurrentActionPresentationSlidesRight = false;
	bActionPresentationSlidingOut = false;
	bOpeningDuelQueuedOrShown = false;
	ActionPresentationSlideElapsedSeconds = 0.0f;
	CurrentActionPresentationHeading = FText::GetEmpty();
	CurrentActionPresentationDetail = FText::GetEmpty();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ActionPresentationTimerHandle);
	}
	if (NativeActionCue_Border)
	{
		NativeActionCue_Border->SetRenderTranslation(FVector2D::ZeroVector);
		NativeActionCue_Border->SetRenderOpacity(1.0f);
	}
	RefreshNativeActionPresentation();
	RefreshHandPresentationAvailability();
}

void UTCGMatchHUDWidgetBase::StartNextActionPresentation()
{
	if (bActionPresentationActive || QueuedActionPresentations.IsEmpty())
	{
		return;
	}
	if (QueuedActionPresentations[0].bWaitForDrawPresentations && HasActiveDrawPresentation())
	{
		return;
	}

	const FTCGQueuedActionPresentation Entry = MoveTemp(QueuedActionPresentations[0]);
	QueuedActionPresentations.RemoveAt(0);
	CurrentActionPresentationHeading = Entry.Heading;
	CurrentActionPresentationDetail = Entry.Detail;
	bActionPresentationGold = Entry.bGold;
	bCurrentActionPresentationSlidesRight = Entry.bSlideOutRight;
	bActionPresentationSlidingOut = false;
	ActionPresentationSlideElapsedSeconds = 0.0f;
	bActionPresentationActive = true;
	if (NativeActionCue_Border)
	{
		NativeActionCue_Border->SetRenderTranslation(FVector2D::ZeroVector);
		NativeActionCue_Border->SetRenderOpacity(1.0f);
	}
	RefreshNativeActionPresentation();
	RefreshHandPresentationAvailability();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			ActionPresentationTimerHandle,
			this,
			&UTCGMatchHUDWidgetBase::HandleActionPresentationExpired,
			Entry.DurationSeconds,
			false);
	}
}

void UTCGMatchHUDWidgetBase::HandleActionPresentationExpired()
{
	if (bCurrentActionPresentationSlidesRight && !bActionPresentationSlidingOut)
	{
		bActionPresentationSlidingOut = true;
		ActionPresentationSlideElapsedSeconds = 0.0f;
		RefreshHandPresentationAvailability();
		return;
	}

	FinishCurrentActionPresentation();
}

void UTCGMatchHUDWidgetBase::FinishCurrentActionPresentation()
{
	bActionPresentationActive = false;
	bCurrentActionPresentationSlidesRight = false;
	bActionPresentationSlidingOut = false;
	ActionPresentationSlideElapsedSeconds = 0.0f;
	CurrentActionPresentationHeading = FText::GetEmpty();
	CurrentActionPresentationDetail = FText::GetEmpty();
	if (NativeActionCue_Border)
	{
		NativeActionCue_Border->SetRenderTranslation(FVector2D::ZeroVector);
		NativeActionCue_Border->SetRenderOpacity(1.0f);
	}
	RefreshNativeActionPresentation();
	StartNextActionPresentation();
	RefreshHandPresentationAvailability();
}

void UTCGMatchHUDWidgetBase::RefreshNativeActionPresentation()
{
	if (!bUsingNativeLayout)
	{
		return;
	}

	if (NativeActionCue_Border)
	{
		NativeActionCue_Border->SetVisibility(bActionPresentationActive
			? ESlateVisibility::HitTestInvisible
			: ESlateVisibility::Collapsed);
		NativeActionCue_Border->SetBrushColor(bActionPresentationGold ? HUDGold : HUDInk);
	}
	if (NativeActionCueHeading_Text)
	{
		NativeActionCueHeading_Text->SetText(CurrentActionPresentationHeading);
		NativeActionCueHeading_Text->SetColorAndOpacity(FSlateColor(
			bActionPresentationGold ? HUDInk : FLinearColor::White));
	}
	if (NativeActionCueDetail_Text)
	{
		NativeActionCueDetail_Text->SetText(CurrentActionPresentationDetail);
		NativeActionCueDetail_Text->SetColorAndOpacity(FSlateColor(
			bActionPresentationGold
				? FLinearColor(HUDInk.R, HUDInk.G, HUDInk.B, 0.76f)
				: FLinearColor(1.0f, 1.0f, 1.0f, 0.76f)));
	}
}

void UTCGMatchHUDWidgetBase::RefreshNativeCardBrowser()
{
	bCardBrowserOpen = bInspectionCardBrowserOpen || bChoiceCardBrowserOpen;
	// Rules candidates now live inside the choice panel. The standalone browser is
	// reserved for optional read-only pile inspection, which can still be opened
	// while a choice is pending without replacing its candidates.
	bChoiceBrowserMode = false;
	const bool bShowInspectionBrowser = bInspectionCardBrowserOpen;

	const ESlateVisibility BrowserVisibility = bShowInspectionBrowser
		? ESlateVisibility::Visible
		: ESlateVisibility::Collapsed;
	const FText& DisplayedTitle = InspectionCardBrowserTitle;
	const TArray<FTCGCardWidgetData>& DisplayedCards = InspectionCardBrowserCards;

	if (NativeCardBrowserBackdrop)
	{
		// Keep the optional pile inspector modal so an outside click can close it.
		// Effect choices must leave the board at full brightness: the highlighted
		// hand, field, graveyard, and banish targets are part of the decision and
		// should remain readable. The choice browser and panel keep their own hit
		// testing, so removing this full-screen layer does not affect selection.
		NativeCardBrowserBackdrop->SetVisibility(
			bInspectionCardBrowserOpen
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);
	}
	if (NativeCardBrowserFrame)
	{
		NativeCardBrowserFrame->SetVisibility(BrowserVisibility);
	}
	if (NativeCardBrowserCloseButton)
	{
		NativeCardBrowserCloseButton->SetVisibility(
			bShowInspectionBrowser
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);
	}
	if (CardBrowserWidget)
	{
		CardBrowserWidget->SetVisibility(bShowInspectionBrowser
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
		CardBrowserWidget->SetTrayLabels(
			DisplayedTitle.IsEmpty()
				? NSLOCTEXT("TCGNativeHUD", "CardBrowserTitle", "CARDS")
				: DisplayedTitle,
			NSLOCTEXT("TCGNativeHUD", "CardBrowserHint", "Select a card to inspect - scroll to see more"));

		FTCGHandWidgetData BrowserData;
		BrowserData.Cards = DisplayedCards;
		BrowserData.SelectedHandIndex = INDEX_NONE;
		CardBrowserWidget->SetHandData(BrowserData);
	}
}

void UTCGMatchHUDWidgetBase::RefreshNativePlayerChoicePresentation()
{
	const auto RefreshOptionalText = [](UTextBlock* TextWidget, const FText& TextValue)
	{
		if (!TextWidget)
		{
			return;
		}

		TextWidget->SetText(TextValue);
		TextWidget->SetVisibility(TextValue.IsEmpty()
			? ESlateVisibility::Collapsed
			: ESlateVisibility::HitTestInvisible);
	};

	if (NativeChoicePanel_Border)
	{
		// A remote player only needs a compact status notice. Keep the full panel for
		// the chooser, where effect context, instructions, and actions need the room.
		const FVector2D ChooserPanelSize(
			920.0f,
			bChoiceCardBrowserOpen ? 570.0f : 264.0f);
		const FVector2D WaitingPanelSize(330.0f, 48.0f);
		const FVector2D PanelSize = bChoiceLocalChooser ? ChooserPanelSize : WaitingPanelSize;
		if (UCanvasPanelSlot* ChoicePanelSlot = Cast<UCanvasPanelSlot>(NativeChoicePanel_Border->Slot))
		{
			ChoicePanelSlot->SetSize(PanelSize);
		}
		NativeChoicePanel_Border->SetBrush(MakeHUDChoicePanelBrush(
			FVector2f(static_cast<float>(PanelSize.X), static_cast<float>(PanelSize.Y)),
			bChoiceLocalChooser ? 0.54f : 0.48f));
		NativeChoicePanel_Border->SetBrushColor(FLinearColor::White);
		NativeChoicePanel_Border->SetVisibility(bChoicePresentationVisible
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (NativeChoicePanelInset_Border)
	{
		NativeChoicePanelInset_Border->SetBrushColor(FLinearColor::Transparent);
		NativeChoicePanelInset_Border->SetPadding(
			bChoiceLocalChooser ? FMargin(20.0f, 13.0f) : FMargin(4.0f, 3.0f));
	}

	RefreshOptionalText(NativeChoiceHeading_Text, ChoiceHeading);
	if (NativeChoiceHeading_Text)
	{
		NativeChoiceHeading_Text->SetJustification(
			bChoiceLocalChooser ? ETextJustify::Left : ETextJustify::Center);
	}
	if (NativeChoiceDragHint_Text)
	{
		// The compact public waiting notice remains draggable by its title strip,
		// but does not spend space explaining that secondary interaction.
		NativeChoiceDragHint_Text->SetVisibility(
			bChoiceLocalChooser
				? ESlateVisibility::HitTestInvisible
				: ESlateVisibility::Collapsed);
	}
	const bool bHasChoiceContext = !ChoiceSourceCardLabel.IsEmpty()
		|| !ChoiceEffectName.IsEmpty()
		|| !ChoiceEffectText.IsEmpty();
	if (NativeChoiceContext_Border)
	{
		// The panel and its context well reveal enough of the board to maintain
		// spatial awareness; labels and buttons remain fully opaque above them.
		NativeChoiceContext_Border->SetBrushColor(FLinearColor(
			HUDNavyRaised.R,
			HUDNavyRaised.G,
			HUDNavyRaised.B,
			0.22f));
		NativeChoiceContext_Border->SetVisibility(bHasChoiceContext
			? ESlateVisibility::HitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (NativeChoiceSourceCard_Container)
	{
		NativeChoiceSourceCard_Container->SetVisibility(
			bHasChoiceContext && bChoiceLocalChooser && bChoiceHasSourceCardData
				? ESlateVisibility::HitTestInvisible
				: ESlateVisibility::Collapsed);
	}
	if (NativeChoiceSourceCard_Widget && bChoiceLocalChooser && bChoiceHasSourceCardData)
	{
		FTCGCardWidgetData ThumbnailData = ChoiceSourceCardData;
		ThumbnailData.HandIndex = INDEX_NONE;
		ThumbnailData.SourceObject = nullptr;
		ThumbnailData.bIsFaceDown = false;
		ThumbnailData.bIsPlayable = false;
		ThumbnailData.bCanOverlay = false;
		ThumbnailData.bIsChoiceEligible = false;
		ThumbnailData.bIsChoiceSelected = false;
		ThumbnailData.bCanActivate = false;
		NativeChoiceSourceCard_Widget->SetCardData(ThumbnailData);
	}
	RefreshOptionalText(NativeChoiceSource_Text, ChoiceSourceCardLabel);
	RefreshOptionalText(NativeChoiceEffectName_Text, ChoiceEffectName);
	RefreshOptionalText(NativeChoiceEffectText_Text, ChoiceEffectText);
	RefreshOptionalText(NativeChoiceInstruction_Text, ChoiceInstruction);
	RefreshOptionalText(NativeChoiceSequence_Text, ChoiceSequenceInstruction);
	RefreshOptionalText(NativeChoiceProgress_Text, ChoiceProgress);
	if (NativeChoiceCards_Widget)
	{
		const bool bShowChoiceCards = bChoicePresentationVisible
			&& bChoiceLocalChooser
			&& bChoiceCardBrowserOpen;
		NativeChoiceCards_Widget->SetVisibility(
			bShowChoiceCards
				? ESlateVisibility::SelfHitTestInvisible
				: ESlateVisibility::Collapsed);
		if (bShowChoiceCards)
		{
			FTCGHandWidgetData CandidateData;
			CandidateData.Cards = ChoiceCardBrowserCards;
			CandidateData.SelectedHandIndex = INDEX_NONE;
			NativeChoiceCards_Widget->SetHandData(CandidateData);
		}
	}
	if (NativeChoiceFooter_Row)
	{
		NativeChoiceFooter_Row->SetVisibility(
			bChoiceLocalChooser
				? ESlateVisibility::SelfHitTestInvisible
				: ESlateVisibility::Collapsed);
	}

	if (NativeChoiceConfirm_Button)
	{
		NativeChoiceConfirm_Button->SetVisibility(
			bChoicePresentationVisible && bChoiceLocalChooser && !ChoiceConfirmLabel.IsEmpty()
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);
		NativeChoiceConfirm_Button->SetIsEnabled(bChoiceCanConfirm);
		NativeChoiceConfirm_Button->SetBackgroundColor(
			bChoiceCanConfirm ? HUDAccent : FLinearColor(0.17f, 0.19f, 0.22f, 0.92f));
	}
	if (NativeChoiceConfirm_Text)
	{
		NativeChoiceConfirm_Text->SetText(ChoiceConfirmLabel.IsEmpty()
			? NSLOCTEXT("TCGNativeHUD", "ChoiceConfirmFallback", "CONFIRM")
			: ChoiceConfirmLabel);
		NativeChoiceConfirm_Text->SetColorAndOpacity(FSlateColor(
			bChoiceCanConfirm ? FLinearColor::White : FLinearColor(1.0f, 1.0f, 1.0f, 0.45f)));
	}
	if (NativeChoiceCancel_Button)
	{
		NativeChoiceCancel_Button->SetVisibility(
			bChoicePresentationVisible && bChoiceLocalChooser && bChoiceCanCancel
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);
	}
	if (NativeChoiceCancel_Text)
	{
		NativeChoiceCancel_Text->SetText(ChoiceCancelLabel.IsEmpty()
			? NSLOCTEXT("TCGNativeHUD", "ChoiceCancelFallback", "CANCEL")
			: ChoiceCancelLabel);
	}
}

void UTCGMatchHUDWidgetBase::RefreshNativeManualActivationAction()
{
	if (!NativeManualActivation_Button)
	{
		return;
	}

	const bool bShowAction = bManualActivationVisible
		&& !bBattlePresentationActive
		&& !bChoicePresentationVisible
		&& !bCardBrowserOpen;
	NativeManualActivation_Button->SetVisibility(
		bShowAction ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	NativeManualActivation_Button->SetIsEnabled(bShowAction && bManualActivationEnabled);
	NativeManualActivation_Button->SetBackgroundColor(
		bManualActivationEnabled ? HUDGold : FLinearColor(0.17f, 0.19f, 0.22f, 0.92f));
	if (NativeManualActivation_Text)
	{
		NativeManualActivation_Text->SetColorAndOpacity(FSlateColor(
			bManualActivationEnabled
				? HUDInk
				: FLinearColor(HUDPaper.R, HUDPaper.G, HUDPaper.B, 0.45f)));
	}
	RefreshNativeEndTurnAction();
}

void UTCGMatchHUDWidgetBase::RefreshNativeEndTurnAction()
{
	if (!NativeEndTurn_Button)
	{
		return;
	}

	const bool bShowAction = bEndTurnVisible
		&& !bBattlePresentationActive
		&& !bChoicePresentationVisible
		&& !bCardBrowserOpen;
	const bool bEnableAction = bShowAction && bEndTurnEnabled;
	if (NativeEndTurn_GlowBorder)
	{
		NativeEndTurn_GlowBorder->SetVisibility(
			bShowAction ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	NativeEndTurn_Button->SetVisibility(ESlateVisibility::Visible);
	// Keep Slate's disabled treatment exclusively for the opponent turn. During
	// the local turn, bEndTurnEnabled still guards the click handler while a
	// submitted request or transient resolution is pending, without flashing grey.
	NativeEndTurn_Button->SetIsEnabled(bShowAction && HUDData.bIsLocalTurn);
	bEndTurnAttentionActive = bEnableAction && HUDData.bShouldEmphasizeEndTurn;
	if (bEndTurnAttentionActive)
	{
		// Apply a deterministic first frame immediately; NativeTick continues the
		// gentle loop without leaving the previous disabled tint visible for a frame.
		UpdateEndTurnAttentionAnimation(0.0f);
	}
	else
	{
		ResetEndTurnAttentionVisuals();
		NativeEndTurn_Button->SetBackgroundColor(
			HUDData.bIsLocalTurn
				? HUDBrightGold
				: FLinearColor(0.17f, 0.19f, 0.22f, 0.92f));
	}
	if (NativeEndTurn_Text)
	{
		NativeEndTurn_Text->SetColorAndOpacity(FSlateColor(
			HUDData.bIsLocalTurn
				? HUDInk
				: FLinearColor(HUDPaper.R, HUDPaper.G, HUDPaper.B, 0.45f)));
	}
}

void UTCGMatchHUDWidgetBase::RefreshNativeBattlePresentation()
{
	if (!bUsingNativeLayout)
	{
		return;
	}

	// Combat state still gates input and drives the authored card animation, but the
	// center-screen ATTACK/RESOLUTION banner duplicated information now recorded in
	// the duel log. Keep its native widget permanently collapsed.
	if (NativeBattleCue_Border)
	{
		NativeBattleCue_Border->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UTCGMatchHUDWidgetBase::HandleCardBrowserBackdropClicked()
{
	if (!bChoiceBrowserMode)
	{
		CloseCardBrowser();
	}
	else if (bChoiceCanCancel)
	{
		OnHUDChoiceCancelled.Broadcast();
	}
}

void UTCGMatchHUDWidgetBase::HandleCardBrowserCloseClicked()
{
	if (!bChoiceBrowserMode)
	{
		CloseCardBrowser();
	}
	else if (bChoiceCanCancel)
	{
		OnHUDChoiceCancelled.Broadcast();
	}
}

void UTCGMatchHUDWidgetBase::HandleCardBrowserCardSelected(const int32 HandIndex, UObject* SourceObject)
{
	FTCGCardWidgetData SelectedCardData;
	if (CardBrowserWidget && CardBrowserWidget->GetCardDataByHandIndex(HandIndex, SelectedCardData))
	{
		InspectCard(SelectedCardData);
		if (bChoiceBrowserMode && SelectedCardData.bIsChoiceEligible)
		{
			OnHUDChoiceCardToggled.Broadcast(SelectedCardData.CardInstanceId);
		}
		else if (bChoiceBrowserMode)
		{
			RefreshNativeCardBrowser();
		}
	}
}

void UTCGMatchHUDWidgetBase::HandleCardBrowserCardHoverChanged(
	const int32 HandIndex,
	UObject* SourceObject,
	const bool bIsHovered)
{
	(void)SourceObject;
	if (!bIsHovered || !bCardBrowserOpen || !CardBrowserWidget)
	{
		return;
	}

	FTCGCardWidgetData HoveredCardData;
	if (CardBrowserWidget->GetCardDataByHandIndex(HandIndex, HoveredCardData))
	{
		PreviewCard(HoveredCardData);
	}
}

void UTCGMatchHUDWidgetBase::HandleChoiceBrowserCardSelected(
	const int32 HandIndex,
	UObject* SourceObject)
{
	(void)SourceObject;
	if (!bChoicePresentationVisible || !bChoiceLocalChooser
		|| !bChoiceCardBrowserOpen || !NativeChoiceCards_Widget)
	{
		return;
	}

	FTCGCardWidgetData SelectedCardData;
	if (NativeChoiceCards_Widget->GetCardDataByHandIndex(HandIndex, SelectedCardData))
	{
		PreviewCard(SelectedCardData);
		if (SelectedCardData.bIsChoiceEligible)
		{
			OnHUDChoiceCardToggled.Broadcast(SelectedCardData.CardInstanceId);
		}
	}
}

void UTCGMatchHUDWidgetBase::HandleChoiceBrowserCardHoverChanged(
	const int32 HandIndex,
	UObject* SourceObject,
	const bool bIsHovered)
{
	(void)SourceObject;
	if (!bIsHovered || !bChoiceCardBrowserOpen || !NativeChoiceCards_Widget)
	{
		return;
	}

	FTCGCardWidgetData HoveredCardData;
	if (NativeChoiceCards_Widget->GetCardDataByHandIndex(HandIndex, HoveredCardData))
	{
		PreviewCard(HoveredCardData);
	}
}

void UTCGMatchHUDWidgetBase::HandleChoiceConfirmPressed()
{
	if (!bChoiceConfirmOnPress)
	{
		return;
	}

	const bool bCanSubmit = bChoicePresentationVisible
		&& bChoiceLocalChooser
		&& bChoiceCanConfirm
		&& !bChoiceConfirmPressConsumed;
	UE_LOG(LogTemp, Display,
		TEXT("TCG UI: Mulligan confirm pressed Visible=%s LocalChooser=%s CanConfirm=%s Consumed=%s"),
		bChoicePresentationVisible ? TEXT("true") : TEXT("false"),
		bChoiceLocalChooser ? TEXT("true") : TEXT("false"),
		bChoiceCanConfirm ? TEXT("true") : TEXT("false"),
		bChoiceConfirmPressConsumed ? TEXT("true") : TEXT("false"));
	if (!bCanSubmit)
	{
		return;
	}

	bChoiceConfirmPressConsumed = true;
	OnHUDChoiceConfirmed.Broadcast();
}

void UTCGMatchHUDWidgetBase::HandleChoiceConfirmClicked()
{
	// UButton emits OnClicked after OnPressed. A mulligan confirmation consumed on
	// press must not send a second RPC when the mouse is released over the button.
	if (bChoiceConfirmPressConsumed)
	{
		bChoiceConfirmPressConsumed = false;
		return;
	}

	if (bChoicePresentationVisible && bChoiceLocalChooser && bChoiceCanConfirm)
	{
		OnHUDChoiceConfirmed.Broadcast();
	}
}

void UTCGMatchHUDWidgetBase::HandleChoiceCancelClicked()
{
	if (bChoicePresentationVisible && bChoiceLocalChooser && bChoiceCanCancel)
	{
		OnHUDChoiceCancelled.Broadcast();
	}
}

void UTCGMatchHUDWidgetBase::HandleManualActivationClicked()
{
	if (bManualActivationVisible && bManualActivationEnabled
		&& !bBattlePresentationActive && !bChoicePresentationVisible)
	{
		OnHUDManualActivationRequested.Broadcast();
	}
}

void UTCGMatchHUDWidgetBase::HandleEndTurnClicked()
{
	if (bEndTurnVisible && bEndTurnEnabled
		&& !bBattlePresentationActive && !bChoicePresentationVisible && !bCardBrowserOpen)
	{
		// Disable immediately to prevent duplicate reliable requests while authority
		// advances the turn and sends the next replicated HUD snapshot.
		bEndTurnEnabled = false;
		RefreshNativeEndTurnAction();
		OnHUDEndTurnRequested.Broadcast();
	}
}

void UTCGMatchHUDWidgetBase::BindHandWidget(UTCGHandWidgetBase* InHandWidget)
{
	if (HandWidget)
	{
		HandWidget->OnHandCardSelected.RemoveDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardSelected);
		HandWidget->OnHandCardPressed.RemoveDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardPressed);
		HandWidget->OnHandCardReleased.RemoveDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardReleased);
		HandWidget->OnHandCardHoverChanged.RemoveDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardHoverChanged);
	}

	HandWidget = InHandWidget;

	if (HandWidget)
	{
		HandWidget->OnHandCardSelected.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardSelected);
		HandWidget->OnHandCardPressed.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardPressed);
		HandWidget->OnHandCardReleased.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardReleased);
		HandWidget->OnHandCardHoverChanged.AddUniqueDynamic(this, &UTCGMatchHUDWidgetBase::HandleHandCardHoverChanged);
		RefreshDisplayedLocalHand();
		RefreshHandPresentationAvailability();
	}
}

void UTCGMatchHUDWidgetBase::BindCardDetailWidget(UTCGCardDetailWidgetBase* InCardDetailWidget)
{
	CardDetailWidget = InCardDetailWidget;

	FTCGCardWidgetData SelectedCardData;
	bool bFoundSelectedCard = false;

	for (const FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
	{
		if (CardData.HandIndex == HUDData.LocalHand.SelectedHandIndex)
		{
			SelectedCardData = CardData;
			bFoundSelectedCard = true;
			break;
		}
	}

	if (CardDetailWidget)
	{
		if (bFoundSelectedCard)
		{
			CardDetailWidget->SetCardData(SelectedCardData);
		}
		else
		{
			CardDetailWidget->ClearCardData();
		}
	}
}

void UTCGMatchHUDWidgetBase::HandleHandCardSelected(const int32 HandIndex, UObject* SourceObject)
{
	FTCGCardWidgetData SelectedCardData;
	if (!HUDData.LocalHand.Cards.IsValidIndex(HandIndex))
	{
		bool bFound = false;
		for (const FTCGCardWidgetData& CardData : HUDData.LocalHand.Cards)
		{
			if (CardData.HandIndex == HandIndex)
			{
				SelectedCardData = CardData;
				bFound = true;
				break;
			}
		}

		if (!bFound)
		{
			return;
		}
	}
	else
	{
		SelectedCardData = HUDData.LocalHand.Cards[HandIndex];
	}

	HUDData.LocalHand.SelectedHandIndex = SelectedCardData.HandIndex;

	if (CardDetailWidget)
	{
		CardDetailWidget->SetCardData(SelectedCardData);
	}

	OnHUDHandCardSelected.Broadcast(SelectedCardData.HandIndex, SelectedCardData.SourceObject);
	BP_OnSelectionChanged(SelectedCardData.HandIndex, SelectedCardData.SourceObject);
}

void UTCGMatchHUDWidgetBase::HandleHandCardHoverChanged(
	const int32 HandIndex,
	UObject* SourceObject,
	const bool bIsHovered)
{
	(void)SourceObject;
	if (!bIsHovered || !HandWidget)
	{
		return;
	}

	FTCGCardWidgetData HoveredCardData;
	if (HandWidget->GetCardDataByHandIndex(HandIndex, HoveredCardData))
	{
		PreviewCard(HoveredCardData);
	}
}

void UTCGMatchHUDWidgetBase::RefreshNativeOpponentHand()
{
	if (!bUsingNativeLayout || !NativeOpponentHand_ScaleBox || !NativeOpponentHand_Row || !WidgetTree)
	{
		return;
	}

	const int32 PublicOpponentCardCount = FMath::Max(0, DisplayedOpponentHandCount);
	const int32 RevealedHandIndex = bOpponentHandEffectRevealActive
		? FMath::Max(0, OpponentHandEffectRevealData.HandIndex)
		: INDEX_NONE;
	// A hand-triggered effect may move its source before the client receives the
	// presentation RPC. Preserve its pre-resolution slot for the reveal, then fall
	// back to the replicated public count when the chain clears the presentation.
	const int32 OpponentCardCount = bOpponentHandEffectRevealActive
		? FMath::Max(PublicOpponentCardCount, RevealedHandIndex + 1)
		: PublicOpponentCardCount;
	NativeOpponentHand_ScaleBox->SetVisibility(
		OpponentCardCount > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	// HUD data can refresh several times around replication. Keep the existing widgets
	// when the public count did not change instead of rebuilding the row every refresh.
	if (RenderedOpponentHandCount == OpponentCardCount)
	{
		return;
	}

	const int32 PreviousRenderedOpponentHandCount = RenderedOpponentHandCount;
	for (UWidget* ExistingLayoutWidget : NativeOpponentHandCardLayoutWidgets)
	{
		if (ExistingLayoutWidget)
		{
			ExistingLayoutWidget->SetRenderTranslation(FVector2D::ZeroVector);
		}
	}
	RenderedOpponentHandCount = OpponentCardCount;
	NativeOpponentHandEffectCardWidget = nullptr;
	NativeOpponentHandCardLayoutWidgets.Reset();
	NativeOpponentHand_Row->ClearChildren();

	constexpr float HandDesignWidth = LiveHandTrayWidth;
	constexpr float HorizontalMargin = OpponentHandHorizontalMargin;
	// Opponent backs match the local hand's compact centered presentation.
	constexpr float CardBackWidth = OpponentHandCardWidth;
	constexpr float CardBackHeight = OpponentHandCardHeight;
	constexpr float MaximumFanRotation = 5.0f;
	constexpr float MaximumFanDrop = OpponentHandFanMaximumDrop;
	const float CardScale = OpponentCardCount > 12
		? FMath::Clamp(12.0f / static_cast<float>(OpponentCardCount), 0.72f, 1.0f)
		: 1.0f;
	const float ScaledCardWidth = CardBackWidth * CardScale;
	const float ScaledCardHeight = CardBackHeight * CardScale;
	const float AvailableWidth = HandDesignWidth - (HorizontalMargin * 2.0f);
	const float CardStep = OpponentCardCount > 1
		? FMath::Min(
			ScaledCardWidth * 0.86f,
			FMath::Max(24.0f, (AvailableWidth - ScaledCardWidth) / static_cast<float>(OpponentCardCount - 1)))
		: 0.0f;
	const float FanWidth = ScaledCardWidth + (CardStep * FMath::Max(OpponentCardCount - 1, 0));
	const float FanStartX = (HandDesignWidth - FanWidth) * 0.5f;
	PendingOpponentFanReflowOffsets.Reset();
	PendingOpponentFanReflowOffsets.SetNumZeroed(OpponentCardCount);
	if (PreviousRenderedOpponentHandCount >= 0
		&& PreviousRenderedOpponentHandCount != OpponentCardCount)
	{
		const float PreviousCardScale = PreviousRenderedOpponentHandCount > 12
			? FMath::Clamp(
				12.0f / static_cast<float>(PreviousRenderedOpponentHandCount),
				0.72f,
				1.0f)
			: 1.0f;
		const float PreviousCardWidth = CardBackWidth * PreviousCardScale;
		const float PreviousCardHeight = CardBackHeight * PreviousCardScale;
		const float PreviousCardStep = PreviousRenderedOpponentHandCount > 1
			? FMath::Min(
				PreviousCardWidth * 0.86f,
				FMath::Max(
					24.0f,
					(AvailableWidth - PreviousCardWidth)
						/ static_cast<float>(PreviousRenderedOpponentHandCount - 1)))
			: 0.0f;
		const float PreviousFanWidth = PreviousCardWidth
			+ (PreviousCardStep * FMath::Max(PreviousRenderedOpponentHandCount - 1, 0));
		const float PreviousFanStartX = (HandDesignWidth - PreviousFanWidth) * 0.5f;
		const float PreviousHalfSpan = FMath::Max(
			0.5f * static_cast<float>(PreviousRenderedOpponentHandCount - 1),
			1.0f);
		const int32 StationaryCardCount = FMath::Min(
			PreviousRenderedOpponentHandCount,
			OpponentCardCount);
		for (int32 CardIndex = 0; CardIndex < StationaryCardCount; ++CardIndex)
		{
			const float PreviousNormalizedPosition =
				(static_cast<float>(CardIndex)
					- (0.5f * static_cast<float>(PreviousRenderedOpponentHandCount - 1)))
				/ PreviousHalfSpan;
			const float PreviousFanDrop =
				(1.0f - FMath::Square(PreviousNormalizedPosition)) * MaximumFanDrop;
			const float NewHalfSpan = FMath::Max(
				0.5f * static_cast<float>(OpponentCardCount - 1),
				1.0f);
			const float NewNormalizedPosition =
				(static_cast<float>(CardIndex)
					- (0.5f * static_cast<float>(OpponentCardCount - 1)))
				/ NewHalfSpan;
			const float NewFanDrop =
				(1.0f - FMath::Square(NewNormalizedPosition)) * MaximumFanDrop;
			PendingOpponentFanReflowOffsets[CardIndex] = FVector2D(
				PreviousFanStartX + (PreviousCardStep * static_cast<float>(CardIndex))
					- FanStartX - (CardStep * static_cast<float>(CardIndex)),
				PreviousFanDrop - NewFanDrop);
		}
	}
	OpponentFanReflowElapsedSeconds = PendingOpponentFanReflowOffsets.ContainsByPredicate(
		[](const FVector2D& Offset)
		{
			return !Offset.IsNearlyZero(0.1f);
		})
		? 0.0f
		: -1.0f;

	for (int32 CardIndex = 0; CardIndex < OpponentCardCount; ++CardIndex)
	{
		USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), NAME_None);
		CardSize->SetWidthOverride(ScaledCardWidth);
		CardSize->SetHeightOverride(ScaledCardHeight);
		CardSize->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeOpponentHandCardLayoutWidgets.Add(CardSize);

		const bool bRevealThisCard = bOpponentHandEffectRevealActive
			&& CardIndex == RevealedHandIndex;
		if (bRevealThisCard)
		{
			FTCGCardWidgetData RevealedCardData = OpponentHandEffectRevealData;
			RevealedCardData.HandIndex = CardIndex;
			RevealedCardData.bIsFaceDown = false;
			RevealedCardData.bIsPlayable = false;
			RevealedCardData.bCanOverlay = false;

			NativeOpponentHandEffectCardWidget = CreateWidget<UTCGCardWidgetBase>(
				GetOwningPlayer(),
				UTCGCardWidgetBase::StaticClass());
			if (NativeOpponentHandEffectCardWidget)
			{
				NativeOpponentHandEffectCardWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
				NativeOpponentHandEffectCardWidget->SetCardData(RevealedCardData);
				NativeOpponentHandEffectCardWidget->SetSelected(false);
				NativeOpponentHandEffectCardWidget->SetHoverPresentationEnabled(false);
				NativeOpponentHandEffectCardWidget->SetPlayablePresentationEnabled(false);
				if (OpponentHandEffectChainSerial != INDEX_NONE
					&& OpponentHandEffectChainIndex > 0)
				{
					NativeOpponentHandEffectCardWidget->SetChainLinkPresentation(
						OpponentHandEffectChainSerial,
						OpponentHandEffectChainIndex,
						bOpponentHandEffectLatestChainLink);
				}

				UScaleBox* RevealedCardScale = WidgetTree->ConstructWidget<UScaleBox>(
					UScaleBox::StaticClass(), NAME_None);
				RevealedCardScale->SetStretch(EStretch::ScaleToFit);
				RevealedCardScale->SetStretchDirection(EStretchDirection::DownOnly);
				RevealedCardScale->SetVisibility(ESlateVisibility::HitTestInvisible);
				RevealedCardScale->SetContent(NativeOpponentHandEffectCardWidget);
				CardSize->SetContent(RevealedCardScale);

				const float RemainingCueSeconds = GetWorld()
					? OpponentHandEffectRevealEndTimeSeconds - GetWorld()->GetTimeSeconds()
					: OpponentHandEffectRevealEndTimeSeconds;
				if (RemainingCueSeconds > 0.0f)
				{
					// The opponent hand sits above the board, so its public reveal lifts
					// downward into view (the local hand uses the card widget's negative lift).
					NativeOpponentHandEffectCardWidget->PlayEffectActivationPresentation(
						RemainingCueSeconds,
						1.25f,
						54.0f);
				}
			}
		}
		else
		{
			UBorder* GoldFrame = WidgetTree->ConstructWidget<UBorder>(
				UBorder::StaticClass(), NAME_None);
			GoldFrame->SetBrush(MakeHUDRoundedBrush(5.0f, FVector2f(ScaledCardWidth, ScaledCardHeight)));
			GoldFrame->SetBrushColor(HUDGold);
			GoldFrame->SetPadding(FMargin(2.0f));
			GoldFrame->SetVisibility(ESlateVisibility::HitTestInvisible);
			CardSize->SetContent(GoldFrame);

			UBorder* BackPanel = WidgetTree->ConstructWidget<UBorder>(
				UBorder::StaticClass(), NAME_None);
			BackPanel->SetBrush(MakeHUDRoundedBrush(3.5f));
			BackPanel->SetBrushColor(HUDCardBack);
			BackPanel->SetPadding(FMargin(4.0f));
			BackPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
			GoldFrame->SetContent(BackPanel);

			UBorder* BackInset = WidgetTree->ConstructWidget<UBorder>(
				UBorder::StaticClass(), NAME_None);
			BackInset->SetBrush(MakeHUDRoundedBrush(2.5f));
			BackInset->SetBrushColor(HUDCardBackInset);
			BackInset->SetHorizontalAlignment(HAlign_Center);
			BackInset->SetVerticalAlignment(VAlign_Center);
			BackInset->SetVisibility(ESlateVisibility::HitTestInvisible);
			BackPanel->SetContent(BackInset);

			UTextBlock* BackMark = MakeHUDText(
				*WidgetTree,
				NAME_None,
				10.0f * CardScale,
				true,
				HUDGold);
			BackMark->SetText(NSLOCTEXT("TCGNativeHUD", "OpponentCardBackMark", "TCG"));
			BackMark->SetJustification(ETextJustify::Center);
			BackMark->SetVisibility(ESlateVisibility::HitTestInvisible);
			BackInset->SetContent(BackMark);
		}

		UCanvasPanelSlot* CardSlot = NativeOpponentHand_Row->AddChildToCanvas(CardSize);
		const float HalfSpan = FMath::Max(0.5f * static_cast<float>(OpponentCardCount - 1), 1.0f);
		const float NormalizedPosition =
			(static_cast<float>(CardIndex) - (0.5f * static_cast<float>(OpponentCardCount - 1))) / HalfSpan;
		// Mirror the local fan: the centre hangs slightly lower and the outside
		// cards turn inward from the top of the screen.
		const float FanDrop = (1.0f - FMath::Square(NormalizedPosition)) * MaximumFanDrop;
		CardSlot->SetPosition(FVector2D(
			FanStartX + (CardStep * static_cast<float>(CardIndex)),
			FanDrop));
		CardSlot->SetSize(FVector2D(ScaledCardWidth, ScaledCardHeight));
		CardSlot->SetZOrder(bRevealThisCard ? 2000 + CardIndex : CardIndex);
		CardSize->SetRenderTransformPivot(FVector2D(0.5f, 0.0f));
		CardSize->SetRenderTransformAngle(-NormalizedPosition * MaximumFanRotation);
		if (PendingOpponentFanReflowOffsets.IsValidIndex(CardIndex))
		{
			CardSize->SetRenderTranslation(PendingOpponentFanReflowOffsets[CardIndex]);
		}
	}
}

void UTCGMatchHUDWidgetBase::RefreshNativeHUDText()
{
	if (!bUsingNativeLayout)
	{
		return;
	}

	if (NativePhase_Text)
	{
		NativePhase_Text->SetText(GetDisplayedPhaseText(HUDData));
	}
	if (NativeTurnPlayer_Text)
	{
		NativeTurnPlayer_Text->SetText(GetDisplayedTurnText(HUDData));
	}
	if (NativeTurnCount_Text)
	{
		NativeTurnCount_Text->SetText(FText::Format(
			NSLOCTEXT("TCGNativeHUD", "TurnCount", "TURN {0}"),
			FText::AsNumber(FMath::Max(0, HUDData.TurnNumber))));
	}
	if (NativeLocalAether_Text)
	{
		NativeLocalAether_Text->SetText(FText::Format(
			NSLOCTEXT("TCGNativeHUD", "LocalAetherValue", "{0}/{1}"),
			FText::AsNumber(HUDData.LocalAether),
			FText::AsNumber(HUDData.LocalMaximumAether)));
	}
	if (NativeOpponentAether_Text)
	{
		NativeOpponentAether_Text->SetText(FText::Format(
			NSLOCTEXT("TCGNativeHUD", "OpponentAetherValue", "{0}/{1}"),
			FText::AsNumber(HUDData.OpponentAether),
			FText::AsNumber(HUDData.OpponentMaximumAether)));
	}
	RefreshHUDWardPips(
		NativeLocalWardOuterPips,
		NativeLocalWardInnerPips,
		HUDData.LocalWard);
	RefreshHUDWardPips(
		NativeOpponentWardOuterPips,
		NativeOpponentWardInnerPips,
		HUDData.OpponentWard);
	if (NativeLocalCounts_Text)
	{
		NativeLocalCounts_Text->SetText(FText::Format(
			NSLOCTEXT("TCGNativeHUD", "LocalCounts", "YOU   AETHER {0}/{1}   WARD {2}/{3}\nHAND {4}   DECK {5}   EXTRA {6}   GRAVE {7}   BANISH {8}"),
			FText::AsNumber(HUDData.LocalAether),
			FText::AsNumber(HUDData.LocalMaximumAether),
			FText::AsNumber(HUDData.LocalWard),
			FText::AsNumber(HUDData.LocalMaximumWard),
			FText::AsNumber(HUDData.LocalHand.Cards.Num()),
			FText::AsNumber(HUDData.LocalDeckCount),
			FText::AsNumber(HUDData.LocalExtraDeckCount),
			FText::AsNumber(HUDData.LocalGraveyardCount),
			FText::AsNumber(HUDData.LocalBanishedCount)));
	}
	if (NativeOpponentCounts_Text)
	{
		NativeOpponentCounts_Text->SetText(FText::Format(
			NSLOCTEXT("TCGNativeHUD", "OpponentCounts", "OPPONENT   AETHER {0}/{1}   WARD {2}/{3}\nHAND {4}   DECK {5}   EXTRA {6}   GRAVE {7}   BANISH {8}"),
			FText::AsNumber(HUDData.OpponentAether),
			FText::AsNumber(HUDData.OpponentMaximumAether),
			FText::AsNumber(HUDData.OpponentWard),
			FText::AsNumber(HUDData.OpponentMaximumWard),
			FText::AsNumber(DisplayedOpponentHandCount),
			FText::AsNumber(HUDData.OpponentDeckCount),
			FText::AsNumber(HUDData.OpponentExtraDeckCount),
			FText::AsNumber(HUDData.OpponentGraveyardCount),
			FText::AsNumber(HUDData.OpponentBanishedCount)));
	}

	RefreshNativeBattlePresentation();
}
