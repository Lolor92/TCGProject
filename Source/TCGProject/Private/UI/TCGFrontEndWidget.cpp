#include "UI/TCGFrontEndWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"

namespace
{
const FLinearColor FrontInk(0.028f, 0.052f, 0.083f, 1.0f);
const FLinearColor FrontSlate(0.055f, 0.095f, 0.145f, 0.92f);
const FLinearColor FrontGlass(0.026f, 0.047f, 0.076f, 0.76f);
const FLinearColor FrontPaper(0.955f, 0.91f, 0.82f, 1.0f);
const FLinearColor FrontMutedPaper(0.70f, 0.72f, 0.70f, 1.0f);
const FLinearColor FrontGold(0.80f, 0.59f, 0.24f, 1.0f);
const FLinearColor FrontBrightGold(0.94f, 0.76f, 0.39f, 1.0f);

FSlateBrush MakeFrontRoundedBrush(
	const float CornerRadius,
	const FVector2f ImageSize = FVector2f::ZeroVector,
	const FLinearColor Tint = FLinearColor::White)
{
	FSlateBrush Brush;
	Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
	Brush.Tiling = ESlateBrushTileType::NoTile;
	Brush.ImageType = ESlateBrushImageType::NoImage;
	Brush.TintColor = FSlateColor(Tint);
	Brush.SetImageSize(ImageSize);
	Brush.OutlineSettings = FSlateBrushOutlineSettings(CornerRadius);
	return Brush;
}

FButtonStyle MakeFrontButtonStyle()
{
	FSlateBrush Normal = MakeFrontRoundedBrush(6.0f);
	FSlateBrush Hovered = MakeFrontRoundedBrush(
		6.0f,
		FVector2f::ZeroVector,
		FLinearColor(1.0f, 0.98f, 0.90f, 1.0f));
	FSlateBrush Pressed = MakeFrontRoundedBrush(
		6.0f,
		FVector2f::ZeroVector,
		FLinearColor(0.78f, 0.78f, 0.78f, 1.0f));
	FSlateBrush Disabled = MakeFrontRoundedBrush(
		6.0f,
		FVector2f::ZeroVector,
		FLinearColor(0.34f, 0.38f, 0.42f, 0.72f));

	FButtonStyle Style;
	Style.SetNormal(Normal)
		.SetHovered(Hovered)
		.SetPressed(Pressed)
		.SetDisabled(Disabled)
		.SetNormalPadding(FMargin(1.0f))
		.SetPressedPadding(FMargin(2.0f, 3.0f, 0.0f, 0.0f));
	return Style;
}

UTextBlock* MakeFrontText(
	UWidgetTree& Tree,
	const FName Name,
	const float FontSize,
	const bool bBold,
	const FLinearColor& Color)
{
	UTextBlock* Text = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Text->SetFont(FCoreStyle::GetDefaultFontStyle(
		bBold ? TEXT("Bold") : TEXT("Regular"),
		FontSize));
	Text->SetColorAndOpacity(FSlateColor(Color));
	return Text;
}

void ConfigureFrontCanvasSlot(
	UCanvasPanelSlot& CanvasSlot,
	const FAnchors& Anchors,
	const FVector2D& Alignment,
	const FVector2D& Position,
	const FVector2D& Size,
	const int32 ZOrder = 0)
{
	CanvasSlot.SetAnchors(Anchors);
	CanvasSlot.SetAlignment(Alignment);
	CanvasSlot.SetPosition(Position);
	CanvasSlot.SetSize(Size);
	CanvasSlot.SetZOrder(ZOrder);
}
}

TSharedRef<SWidget> UTCGFrontEndWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		bUsingNativeLayout = true;
		SetVisibility(ESlateVisibility::Visible);

		UScaleBox* RootScale = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), TEXT("FrontEndRootScale"));
		RootScale->SetStretch(EStretch::ScaleToFit);
		RootScale->SetStretchDirection(EStretchDirection::Both);
		WidgetTree->RootWidget = RootScale;

		USizeBox* DesignSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), TEXT("FrontEndDesignSize"));
		DesignSize->SetWidthOverride(1920.0f);
		DesignSize->SetHeightOverride(1080.0f);
		RootScale->SetContent(DesignSize);

		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(
			UCanvasPanel::StaticClass(), TEXT("FrontEndCanvas"));
		DesignSize->SetContent(Canvas);

		UBorder* Backdrop = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndBackdrop"));
		Backdrop->SetBrush(MakeFrontRoundedBrush(0.0f));
		Backdrop->SetBrushColor(FLinearColor(FrontInk.R, FrontInk.G, FrontInk.B, 0.94f));
		Backdrop->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* BackdropSlot = Canvas->AddChildToCanvas(Backdrop);
		BackdropSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		BackdropSlot->SetOffsets(FMargin(0.0f));

		// A broad translucent slate band lets the board remain faintly visible while
		// giving the central controls a deliberate front-end silhouette.
		UBorder* SlateBand = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndSlateBand"));
		SlateBand->SetBrush(MakeFrontRoundedBrush(0.0f));
		SlateBand->SetBrushColor(FLinearColor(FrontSlate.R, FrontSlate.G, FrontSlate.B, 0.56f));
		SlateBand->SetVisibility(ESlateVisibility::HitTestInvisible);
		ConfigureFrontCanvasSlot(
			*Canvas->AddChildToCanvas(SlateBand),
			FAnchors(0.0f, 0.5f, 1.0f, 0.5f),
			FVector2D(0.5f, 0.5f),
			FVector2D::ZeroVector,
			FVector2D(1920.0f, 610.0f),
			1);

		UBorder* TopRule = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndTopRule"));
		TopRule->SetBrushColor(FLinearColor(FrontBrightGold.R, FrontBrightGold.G, FrontBrightGold.B, 0.76f));
		TopRule->SetVisibility(ESlateVisibility::HitTestInvisible);
		ConfigureFrontCanvasSlot(
			*Canvas->AddChildToCanvas(TopRule),
			FAnchors(0.5f, 0.5f),
			FVector2D(0.5f, 0.5f),
			FVector2D(0.0f, -306.0f),
			FVector2D(1040.0f, 2.0f),
			2);

		UBorder* OuterFrame = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndOuterFrame"));
		OuterFrame->SetBrush(MakeFrontRoundedBrush(14.0f, FVector2f(700.0f, 540.0f)));
		OuterFrame->SetBrushColor(FrontGold);
		OuterFrame->SetPadding(FMargin(3.0f));
		ConfigureFrontCanvasSlot(
			*Canvas->AddChildToCanvas(OuterFrame),
			FAnchors(0.5f, 0.5f),
			FVector2D(0.5f, 0.5f),
			FVector2D::ZeroVector,
			FVector2D(700.0f, 540.0f),
			3);

		UBorder* InnerGlass = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndInnerGlass"));
		InnerGlass->SetBrush(MakeFrontRoundedBrush(11.0f));
		InnerGlass->SetBrushColor(FrontGlass);
		InnerGlass->SetPadding(FMargin(58.0f, 44.0f));
		OuterFrame->SetContent(InnerGlass);

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("FrontEndColumn"));
		InnerGlass->SetContent(Column);

		UTextBlock* Eyebrow = MakeFrontText(
			*WidgetTree, TEXT("FrontEndEyebrow"), 13.0f, true, FrontBrightGold);
		Eyebrow->SetText(NSLOCTEXT("TCGFrontEnd", "Eyebrow", "AETHERBOUND CARD GAME"));
		Eyebrow->SetJustification(ETextJustify::Center);
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Eyebrow))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 13.0f));
		}

		UTextBlock* Title = MakeFrontText(
			*WidgetTree, TEXT("FrontEndTitle"), 52.0f, true, FrontPaper);
		Title->SetText(NSLOCTEXT("TCGFrontEnd", "Title", "TCG"));
		Title->SetJustification(ETextJustify::Center);
		Title->SetShadowOffset(FVector2D(2.0f, 3.0f));
		Title->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f));
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Title))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
		}

		UTextBlock* Subtitle = MakeFrontText(
			*WidgetTree, TEXT("FrontEndSubtitle"), 15.0f, false, FrontMutedPaper);
		Subtitle->SetText(NSLOCTEXT(
			"TCGFrontEnd", "Subtitle", "BUILD YOUR DECK. COMMAND THE FIELD."));
		Subtitle->SetJustification(ETextJustify::Center);
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Subtitle))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 35.0f));
		}

		UBorder* StatusPanel = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndStatusPanel"));
		StatusPanel->SetBrush(MakeFrontRoundedBrush(7.0f));
		StatusPanel->SetBrushColor(FLinearColor(FrontSlate.R, FrontSlate.G, FrontSlate.B, 0.78f));
		StatusPanel->SetPadding(FMargin(16.0f, 13.0f));
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(StatusPanel))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 24.0f));
		}

		NativeStatusText = MakeFrontText(
			*WidgetTree, TEXT("FrontEndSavedDeckStatus"), 13.0f, true, FrontPaper);
		NativeStatusText->SetAutoWrapText(true);
		NativeStatusText->SetJustification(ETextJustify::Center);
		StatusPanel->SetContent(NativeStatusText);

		const FButtonStyle ActionButtonStyle = MakeFrontButtonStyle();
		NativePlayButton = WidgetTree->ConstructWidget<UButton>(
			UButton::StaticClass(), TEXT("FrontEndPlayButton"));
		NativePlayButton->SetStyle(ActionButtonStyle);
		NativePlayButton->SetBackgroundColor(FrontBrightGold);
		NativePlayButton->OnClicked.AddUniqueDynamic(this, &UTCGFrontEndWidget::HandlePlayClicked);
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(NativePlayButton))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetPadding(FMargin(55.0f, 0.0f, 55.0f, 14.0f));
		}

		UBorder* PlayPadding = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndPlayPadding"));
		PlayPadding->SetBrushColor(FLinearColor::Transparent);
		PlayPadding->SetPadding(FMargin(18.0f, 14.0f));
		NativePlayButton->AddChild(PlayPadding);
		NativePlayHintText = MakeFrontText(
			*WidgetTree, TEXT("FrontEndPlayText"), 18.0f, true, FrontInk);
		NativePlayHintText->SetText(NSLOCTEXT("TCGFrontEnd", "Play", "PLAY"));
		NativePlayHintText->SetJustification(ETextJustify::Center);
		PlayPadding->SetContent(NativePlayHintText);

		NativeDeckBuilderButton = WidgetTree->ConstructWidget<UButton>(
			UButton::StaticClass(), TEXT("FrontEndDeckBuilderButton"));
		NativeDeckBuilderButton->SetStyle(ActionButtonStyle);
		NativeDeckBuilderButton->SetBackgroundColor(FrontSlate);
		NativeDeckBuilderButton->OnClicked.AddUniqueDynamic(
			this, &UTCGFrontEndWidget::HandleDeckBuilderClicked);
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(NativeDeckBuilderButton))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetPadding(FMargin(55.0f, 0.0f));
		}

		UBorder* BuilderPadding = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("FrontEndBuilderPadding"));
		BuilderPadding->SetBrushColor(FLinearColor::Transparent);
		BuilderPadding->SetPadding(FMargin(18.0f, 14.0f));
		NativeDeckBuilderButton->AddChild(BuilderPadding);
		UTextBlock* BuilderText = MakeFrontText(
			*WidgetTree, TEXT("FrontEndDeckBuilderText"), 16.0f, true, FrontPaper);
		BuilderText->SetText(NSLOCTEXT("TCGFrontEnd", "DeckBuilder", "DECK BUILDER"));
		BuilderText->SetJustification(ETextJustify::Center);
		BuilderPadding->SetContent(BuilderText);

		UHorizontalBox* Footer = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("FrontEndFooter"));
		if (UVerticalBoxSlot* ChildSlot = Column->AddChildToVerticalBox(Footer))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetHorizontalAlignment(HAlign_Center);
			ChildSlot->SetVerticalAlignment(VAlign_Bottom);
			ChildSlot->SetPadding(FMargin(0.0f, 22.0f, 0.0f, 0.0f));
		}

		UTextBlock* FooterText = MakeFrontText(
			*WidgetTree, TEXT("FrontEndFooterText"), 10.0f, false, FrontMutedPaper);
		FooterText->SetText(NSLOCTEXT(
			"TCGFrontEnd", "Footer", "30 CARD MAIN DECK  /  3 CARD EXTRA DECK"));
		Footer->AddChildToHorizontalBox(FooterText);
	}

	return Super::RebuildWidget();
}

void UTCGFrontEndWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshPresentation();
}

void UTCGFrontEndWidget::SetSavedDeckStatus(FText InStatusMessage)
{
	SavedDeckStatus = MoveTemp(InStatusMessage);
	RefreshPresentation();
}

void UTCGFrontEndWidget::SetPlayEnabled(const bool bInPlayEnabled)
{
	bPlayEnabled = bInPlayEnabled;
	RefreshPresentation();
}

void UTCGFrontEndWidget::RefreshPresentation()
{
	if (NativePlayButton)
	{
		NativePlayButton->SetIsEnabled(bPlayEnabled);
		NativePlayButton->SetToolTipText(bPlayEnabled
			? NSLOCTEXT("TCGFrontEnd", "PlayReadyTip", "Start a match with the saved deck.")
			: NSLOCTEXT("TCGFrontEnd", "PlayLockedTip", "Save a complete 30-card Main Deck and 3-card Extra Deck first."));
	}

	if (NativeStatusText)
	{
		const FText DisplayStatus = SavedDeckStatus.IsEmpty()
			? (bPlayEnabled
				? NSLOCTEXT("TCGFrontEnd", "DefaultReadyStatus", "SAVED DECK READY  -  30 MAIN / 3 EXTRA")
				: NSLOCTEXT("TCGFrontEnd", "DefaultMissingStatus", "NO COMPLETE DECK SAVED  -  OPEN THE DECK BUILDER"))
			: SavedDeckStatus;
		NativeStatusText->SetText(DisplayStatus);
		NativeStatusText->SetColorAndOpacity(FSlateColor(
			bPlayEnabled ? FrontPaper : FLinearColor(0.98f, 0.69f, 0.34f, 1.0f)));
	}

	if (NativePlayHintText)
	{
		NativePlayHintText->SetColorAndOpacity(FSlateColor(
			bPlayEnabled ? FrontInk : FLinearColor(0.68f, 0.70f, 0.70f, 1.0f)));
	}
}

void UTCGFrontEndWidget::HandlePlayClicked()
{
	if (bPlayEnabled)
	{
		OnPlayRequested.Broadcast();
	}
}

void UTCGFrontEndWidget::HandleDeckBuilderClicked()
{
	OnDeckBuilderRequested.Broadcast();
}
