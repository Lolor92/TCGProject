#include "UI/TCGActivityLogEntryWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"

namespace
{
// Keep this palette in lockstep with the native HUD/card inspector. The log is
// deliberately parchment-first, with navy reserved for phase dividers, rather
// than reading as an unrelated dark application panel.
const FLinearColor LogInk(0.035f, 0.068f, 0.11f, 1.0f);
const FLinearColor LogNavy(0.065f, 0.12f, 0.19f, 1.0f);
const FLinearColor LogPaper(0.96f, 0.92f, 0.84f, 0.99f);
const FLinearColor LogPaperRaised(0.985f, 0.955f, 0.89f, 1.0f);
const FLinearColor LogGold(0.80f, 0.59f, 0.24f, 1.0f);
const FLinearColor LogBrightGold(0.94f, 0.76f, 0.39f, 1.0f);
const FLinearColor LogGoldInk(0.47f, 0.29f, 0.085f, 1.0f);
const FLinearColor LogMuted(0.31f, 0.34f, 0.35f, 1.0f);
const FLinearColor LogBattle(0.72f, 0.38f, 0.16f, 1.0f);
const FLinearColor CardBackBlue(0.035f, 0.068f, 0.11f, 1.0f);

FSlateBrush MakeLogRoundedBrush(
	const float CornerRadius,
	const FVector2f ImageSize = FVector2f::ZeroVector)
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

UTextBlock* MakeLogText(
	UWidgetTree& Tree,
	const FName Name,
	const float Size,
	const bool bBold,
	const FLinearColor& Color,
	const bool bAllowWrap = false)
{
	UTextBlock* Text = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Text->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	Text->SetColorAndOpacity(FSlateColor(Color));
	Text->SetAutoWrapText(bAllowWrap);
	if (!bAllowWrap)
	{
		Text->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	}
	return Text;
}

FLinearColor GetElementAccent(const FName Element)
{
	const FString Name = Element.ToString();
	if (Name.Equals(TEXT("Fire"), ESearchCase::IgnoreCase)) return FLinearColor(0.88f, 0.25f, 0.18f, 1.0f);
	if (Name.Equals(TEXT("Water"), ESearchCase::IgnoreCase)) return FLinearColor(0.08f, 0.62f, 0.84f, 1.0f);
	if (Name.Equals(TEXT("Wind"), ESearchCase::IgnoreCase)) return FLinearColor(0.18f, 0.72f, 0.45f, 1.0f);
	if (Name.Equals(TEXT("Earth"), ESearchCase::IgnoreCase)) return FLinearColor(0.70f, 0.47f, 0.20f, 1.0f);
	if (Name.Equals(TEXT("Light"), ESearchCase::IgnoreCase)) return FLinearColor(0.96f, 0.80f, 0.39f, 1.0f);
	if (Name.Equals(TEXT("Dark"), ESearchCase::IgnoreCase)) return FLinearColor(0.54f, 0.33f, 0.74f, 1.0f);
	return LogGold;
}

FLinearColor GetKindAccent(const ETCGActivityLogKind Kind)
{
	switch (Kind)
	{
	case ETCGActivityLogKind::Draw:
		return FLinearColor(0.20f, 0.40f, 0.56f, 1.0f);
	case ETCGActivityLogKind::CardPlayed:
		return LogGold;
	case ETCGActivityLogKind::EffectActivated:
		return FLinearColor(0.24f, 0.44f, 0.55f, 1.0f);
	case ETCGActivityLogKind::Target:
		return FLinearColor(0.12f, 0.53f, 0.67f, 1.0f);
	case ETCGActivityLogKind::Cost:
		return FLinearColor(0.70f, 0.30f, 0.18f, 1.0f);
	case ETCGActivityLogKind::Movement:
		return FLinearColor(0.35f, 0.43f, 0.48f, 1.0f);
	case ETCGActivityLogKind::Battle:
		return LogBattle;
	case ETCGActivityLogKind::Resolution:
		return FLinearColor(0.43f, 0.40f, 0.34f, 1.0f);
	default:
		return LogGold;
	}
}

FBox2f MakeCoverUVRegion(const UTexture2D& Texture, const FVector2f TargetSize)
{
	const float SourceWidth = static_cast<float>(FMath::Max(Texture.GetSizeX(), 1));
	const float SourceHeight = static_cast<float>(FMath::Max(Texture.GetSizeY(), 1));
	const float SourceAspect = SourceWidth / SourceHeight;
	const float TargetAspect = TargetSize.X / FMath::Max(TargetSize.Y, 1.0f);
	FVector2f Minimum(0.0f, 0.0f);
	FVector2f Maximum(1.0f, 1.0f);
	if (SourceAspect > TargetAspect)
	{
		const float VisibleWidth = FMath::Clamp(TargetAspect / SourceAspect, 0.0f, 1.0f);
		Minimum.X = (1.0f - VisibleWidth) * 0.5f;
		Maximum.X = Minimum.X + VisibleWidth;
	}
	else if (SourceAspect < TargetAspect)
	{
		const float VisibleHeight = FMath::Clamp(SourceAspect / TargetAspect, 0.0f, 1.0f);
		Minimum.Y = FMath::Clamp(0.43f - (VisibleHeight * 0.5f), 0.0f, 1.0f - VisibleHeight);
		Maximum.Y = Minimum.Y + VisibleHeight;
	}
	return FBox2f(Minimum, Maximum);
}

FLinearColor GetRowFill(const ETCGActivityLogKind Kind, const bool bActive)
{
	if (bActive)
	{
		return FLinearColor(0.985f, 0.91f, 0.70f, 1.0f);
	}

	switch (Kind)
	{
	case ETCGActivityLogKind::Phase:
		return LogNavy;
	case ETCGActivityLogKind::Draw:
		return FLinearColor(0.91f, 0.91f, 0.86f, 1.0f);
	case ETCGActivityLogKind::Battle:
		return FLinearColor(0.955f, 0.875f, 0.78f, 1.0f);
	case ETCGActivityLogKind::Resolution:
		return FLinearColor(0.91f, 0.88f, 0.81f, 1.0f);
	case ETCGActivityLogKind::EffectActivated:
		return FLinearColor(0.90f, 0.92f, 0.91f, 1.0f);
	case ETCGActivityLogKind::Target:
		return FLinearColor(0.88f, 0.93f, 0.94f, 1.0f);
	case ETCGActivityLogKind::Cost:
		return FLinearColor(0.96f, 0.88f, 0.80f, 1.0f);
	case ETCGActivityLogKind::Movement:
		return FLinearColor(0.91f, 0.91f, 0.88f, 1.0f);
	default:
		return LogPaperRaised;
	}
}

void ConfigureCompactText(UTextBlock* Text)
{
	if (Text)
	{
		Text->SetClipping(EWidgetClipping::ClipToBounds);
		Text->SetMinDesiredWidth(1.0f);
	}
}
}

TSharedRef<SWidget> UTCGActivityLogEntryWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		NativeRoot_SizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ActivityEntrySize"));
		// A concrete width is intentional here. A UUserWidget hosted directly by a
		// ScrollBox otherwise reports only its text's desired width and produces the
		// narrow, staggered cards seen in the old log.
		NativeRoot_SizeBox->SetWidthOverride(350.0f);
		WidgetTree->RootWidget = NativeRoot_SizeBox;

		NativeRoot_Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ActivityEntryButton"));
		NativeRoot_Button->SetBackgroundColor(FLinearColor::Transparent);
		NativeRoot_Button->OnClicked.AddUniqueDynamic(this, &UTCGActivityLogEntryWidget::HandleRootClicked);
		NativeRoot_SizeBox->SetContent(NativeRoot_Button);

		NativeOuter_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityEntryOuter"));
		NativeOuter_Border->SetBrush(MakeLogRoundedBrush(4.0f));
		NativeOuter_Border->SetBrushColor(FLinearColor(LogGold.R, LogGold.G, LogGold.B, 0.44f));
		NativeOuter_Border->SetPadding(FMargin(1.0f));
		NativeOuter_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeRoot_Button->AddChild(NativeOuter_Border);
		if (UButtonSlot* ButtonContentSlot = Cast<UButtonSlot>(NativeOuter_Border->Slot))
		{
			// UButton content defaults to desired-size alignment. That left the
			// border centered inside a full-width entry, so every row appeared to
			// have a different, narrow width based on its text. The clickable row
			// and its visible background should both consume the complete rail.
			ButtonContentSlot->SetHorizontalAlignment(HAlign_Fill);
			ButtonContentSlot->SetVerticalAlignment(VAlign_Fill);
			ButtonContentSlot->SetPadding(FMargin(0.0f));
		}

		NativeInner_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityEntryInner"));
		NativeInner_Border->SetBrush(MakeLogRoundedBrush(3.0f));
		NativeInner_Border->SetBrushColor(LogPaperRaised);
		NativeInner_Border->SetPadding(FMargin(0.0f));
		NativeOuter_Border->SetContent(NativeInner_Border);

		UOverlay* ContentSwitcher = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("ActivityEntryContent"));
		NativeInner_Border->SetContent(ContentSwitcher);

		// Phase entries are section separators rather than boxed event cards.
		NativePhase_Container = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityPhaseContainer"));
		UOverlaySlot* PhaseSlot = ContentSwitcher->AddChildToOverlay(NativePhase_Container);
		PhaseSlot->SetHorizontalAlignment(HAlign_Fill);
		PhaseSlot->SetVerticalAlignment(VAlign_Fill);

		UHorizontalBox* PhaseHeader = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActivityPhaseHeader"));
		UVerticalBoxSlot* PhaseHeaderSlot = NativePhase_Container->AddChildToVerticalBox(PhaseHeader);
		PhaseHeaderSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		PhaseHeaderSlot->SetHorizontalAlignment(HAlign_Fill);

		USizeBox* PhaseMarkerSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ActivityPhaseMarkerSize"));
		PhaseMarkerSize->SetWidthOverride(3.0f);
		PhaseMarkerSize->SetHeightOverride(15.0f);
		UBorder* PhaseMarker = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityPhaseMarker"));
		PhaseMarker->SetBrushColor(LogBrightGold);
		PhaseMarkerSize->SetContent(PhaseMarker);
		UHorizontalBoxSlot* PhaseMarkerSlot = PhaseHeader->AddChildToHorizontalBox(PhaseMarkerSize);
		PhaseMarkerSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		PhaseMarkerSlot->SetVerticalAlignment(VAlign_Center);
		PhaseMarkerSlot->SetPadding(FMargin(0.0f, 0.0f, 7.0f, 0.0f));

		NativePhaseTitle_Text = MakeLogText(*WidgetTree, TEXT("ActivityPhaseTitle"), 12.0f, true, LogPaper);
		NativePhaseTitle_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		ConfigureCompactText(NativePhaseTitle_Text);
		UHorizontalBoxSlot* PhaseTitleSlot = PhaseHeader->AddChildToHorizontalBox(NativePhaseTitle_Text);
		PhaseTitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		PhaseTitleSlot->SetVerticalAlignment(VAlign_Center);

		NativePhaseTurn_Text = MakeLogText(*WidgetTree, TEXT("ActivityPhaseTurn"), 8.5f, true, LogBrightGold);
		NativePhaseTurn_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		ConfigureCompactText(NativePhaseTurn_Text);
		UHorizontalBoxSlot* PhaseTurnSlot = PhaseHeader->AddChildToHorizontalBox(NativePhaseTurn_Text);
		PhaseTurnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		PhaseTurnSlot->SetVerticalAlignment(VAlign_Center);
		PhaseTurnSlot->SetPadding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));

		NativePhaseDetail_Text = MakeLogText(
			*WidgetTree,
			TEXT("ActivityPhaseDetail"),
			8.0f,
			false,
			FLinearColor(LogPaper.R, LogPaper.G, LogPaper.B, 0.72f),
			true);
		ConfigureCompactText(NativePhaseDetail_Text);
		UVerticalBoxSlot* PhaseDetailSlot = NativePhase_Container->AddChildToVerticalBox(NativePhaseDetail_Text);
		PhaseDetailSlot->SetPadding(FMargin(10.0f, 1.0f, 0.0f, 0.0f));

		// Standard event entry.
		NativeEvent_Container = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityEventContainer"));
		UOverlaySlot* EventSlot = ContentSwitcher->AddChildToOverlay(NativeEvent_Container);
		EventSlot->SetHorizontalAlignment(HAlign_Fill);
		EventSlot->SetVerticalAlignment(VAlign_Fill);

		UHorizontalBox* EventBody = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActivityEventBody"));
		UVerticalBoxSlot* EventBodySlot = NativeEvent_Container->AddChildToVerticalBox(EventBody);
		EventBodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		EventBodySlot->SetHorizontalAlignment(HAlign_Fill);

		USizeBox* AccentSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ActivityAccentSize"));
		AccentSize->SetWidthOverride(4.0f);
		NativeAccent_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityAccent"));
		NativeAccent_Border->SetBrushColor(LogGold);
		AccentSize->SetContent(NativeAccent_Border);
		UHorizontalBoxSlot* AccentSlot = EventBody->AddChildToHorizontalBox(AccentSize);
		AccentSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		AccentSlot->SetVerticalAlignment(VAlign_Fill);

		UVerticalBox* EventContent = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityEventContent"));
		UHorizontalBoxSlot* EventContentSlot = EventBody->AddChildToHorizontalBox(EventContent);
		EventContentSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		EventContentSlot->SetPadding(FMargin(7.0f, 4.0f, 7.0f, 4.0f));

		UHorizontalBox* MainRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActivityEventMainRow"));
		UVerticalBoxSlot* MainRowSlot = EventContent->AddChildToVerticalBox(MainRow);
		MainRowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		MainRowSlot->SetHorizontalAlignment(HAlign_Fill);
		MainRowSlot->SetVerticalAlignment(VAlign_Center);

		NativeThumbnail_Container = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ActivityThumbnailSize"));
		NativeThumbnail_Container->SetWidthOverride(34.0f);
		NativeThumbnail_Container->SetHeightOverride(48.0f);
		UHorizontalBoxSlot* ThumbnailSlot = MainRow->AddChildToHorizontalBox(NativeThumbnail_Container);
		ThumbnailSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ThumbnailSlot->SetVerticalAlignment(VAlign_Center);
		ThumbnailSlot->SetPadding(FMargin(0.0f, 0.0f, 7.0f, 0.0f));

		NativeThumbnail_Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityThumbnailFrame"));
		NativeThumbnail_Frame->SetBrush(MakeLogRoundedBrush(2.0f, FVector2f(34.0f, 48.0f)));
		NativeThumbnail_Frame->SetPadding(FMargin(1.0f));
		NativeThumbnail_Frame->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeThumbnail_Container->SetContent(NativeThumbnail_Frame);

		UOverlay* ThumbnailOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("ActivityThumbnailOverlay"));
		NativeThumbnail_Frame->SetContent(ThumbnailOverlay);

		NativeThumbnail_Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ActivityThumbnailImage"));
		UOverlaySlot* ImageSlot = ThumbnailOverlay->AddChildToOverlay(NativeThumbnail_Image);
		ImageSlot->SetHorizontalAlignment(HAlign_Fill);
		ImageSlot->SetVerticalAlignment(VAlign_Fill);

		NativeThumbnailFallback_Text = MakeLogText(*WidgetTree, TEXT("ActivityThumbnailFallback"), 8.0f, true, LogPaper);
		NativeThumbnailFallback_Text->SetJustification(ETextJustify::Center);
		UOverlaySlot* FallbackSlot = ThumbnailOverlay->AddChildToOverlay(NativeThumbnailFallback_Text);
		FallbackSlot->SetHorizontalAlignment(HAlign_Fill);
		FallbackSlot->SetVerticalAlignment(VAlign_Center);

		UVerticalBox* TextColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityEntryTextColumn"));
		UHorizontalBoxSlot* TextColumnSlot = MainRow->AddChildToHorizontalBox(TextColumn);
		TextColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TextColumnSlot->SetVerticalAlignment(VAlign_Center);

		UHorizontalBox* MetaRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActivityMetaRow"));
		TextColumn->AddChildToVerticalBox(MetaRow);

		NativeEyebrow_Text = MakeLogText(*WidgetTree, TEXT("ActivityEyebrow"), 8.0f, true, LogGoldInk);
		NativeEyebrow_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		ConfigureCompactText(NativeEyebrow_Text);
		UHorizontalBoxSlot* EyebrowSlot = MetaRow->AddChildToHorizontalBox(NativeEyebrow_Text);
		EyebrowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		EyebrowSlot->SetVerticalAlignment(VAlign_Center);

		USizeBox* ActionSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ActivityActionSize"));
		ActionSize->SetMaxDesiredWidth(126.0f);
		NativeAction_Text = MakeLogText(*WidgetTree, TEXT("ActivityAction"), 8.0f, true, LogGoldInk, true);
		NativeAction_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		NativeAction_Text->SetJustification(ETextJustify::Right);
		NativeAction_Text->SetLineHeightPercentage(0.95f);
		ConfigureCompactText(NativeAction_Text);
		ActionSize->SetContent(NativeAction_Text);
		UHorizontalBoxSlot* ActionSlot = MetaRow->AddChildToHorizontalBox(ActionSize);
		ActionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		ActionSlot->SetVerticalAlignment(VAlign_Center);
		ActionSlot->SetPadding(FMargin(5.0f, 0.0f, 0.0f, 0.0f));

		NativeTitle_Text = MakeLogText(*WidgetTree, TEXT("ActivityTitle"), 11.0f, true, LogInk, true);
		NativeTitle_Text->SetLineHeightPercentage(0.95f);
		ConfigureCompactText(NativeTitle_Text);
		UVerticalBoxSlot* TitleSlot = TextColumn->AddChildToVerticalBox(NativeTitle_Text);
		TitleSlot->SetPadding(FMargin(0.0f, 1.0f, 0.0f, 0.0f));

		NativeDetail_Text = MakeLogText(*WidgetTree, TEXT("ActivityDetail"), 8.25f, false, LogMuted, true);
		NativeDetail_Text->SetLineHeightPercentage(0.95f);
		ConfigureCompactText(NativeDetail_Text);
		UVerticalBoxSlot* DetailSlot = TextColumn->AddChildToVerticalBox(NativeDetail_Text);
		DetailSlot->SetPadding(FMargin(0.0f, 1.0f, 0.0f, 0.0f));

		NativeCardStrip = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActivityCardStrip"));
		UVerticalBoxSlot* StripSlot = EventContent->AddChildToVerticalBox(NativeCardStrip);
		StripSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		StripSlot->SetHorizontalAlignment(HAlign_Left);
		StripSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 0.0f));
	}

	RefreshEntryPresentation();
	return Super::RebuildWidget();
}

void UTCGActivityLogEntryWidget::SetEntryData(const FTCGActivityLogEntryData& InEntryData)
{
	EntryData = InEntryData;
	ActivePulseSeconds = 0.0f;
	RefreshEntryPresentation();
}

void UTCGActivityLogEntryWidget::SetEntryActive(const bool bInActive)
{
	EntryData.bActive = bInActive;
	ActivePulseSeconds = 0.0f;
	RefreshEntryPresentation();
}

void UTCGActivityLogEntryWidget::NativeTick(
	const FGeometry& MyGeometry,
	const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!EntryData.bActive || !NativeOuter_Border)
	{
		return;
	}

	ActivePulseSeconds += InDeltaTime;
	const float Wave = 0.5f + (0.5f * FMath::Sin(ActivePulseSeconds * 5.4f));
	NativeOuter_Border->SetBrushColor(FLinearColor(
		LogGold.R,
		LogGold.G,
		LogGold.B,
		FMath::Lerp(0.46f, 1.0f, Wave)));
	NativeOuter_Border->SetRenderScale(FVector2D(
		1.0f + (0.006f * Wave),
		1.0f + (0.006f * Wave)));
	if (NativeAccent_Border)
	{
		NativeAccent_Border->SetBrushColor(FMath::Lerp(
			GetKindAccent(EntryData.Kind),
			LogBrightGold,
			0.25f + (0.55f * Wave)));
	}
	if (NativeThumbnail_Frame && EntryData.bHasCardData)
	{
		const FLinearColor ElementAccent = GetElementAccent(EntryData.CardData.Element);
		NativeThumbnail_Frame->SetBrushColor(FMath::Lerp(ElementAccent, LogGold, 0.45f + (0.45f * Wave)));
		NativeThumbnail_Frame->SetRenderScale(FVector2D(
			1.0f + (0.018f * Wave),
			1.0f + (0.018f * Wave)));
	}
}

void UTCGActivityLogEntryWidget::HandleRootClicked()
{
	if ((EntryData.bHasCardData || !EntryData.RelatedCardData.IsEmpty())
		&& EntryData.EntryId != INDEX_NONE)
	{
		OnEntryClicked.Broadcast(EntryData.EntryId);
	}
}

void UTCGActivityLogEntryWidget::RefreshEntryPresentation()
{
	const bool bIsPhase = EntryData.Kind == ETCGActivityLogKind::Phase;
	const bool bHasStrip = !EntryData.RelatedCardData.IsEmpty() || EntryData.HiddenCardCount > 0;
	const bool bShowPrimaryThumbnail = EntryData.bHasCardData && !bIsPhase && EntryData.Kind != ETCGActivityLogKind::Draw;

	if (NativeRoot_SizeBox)
	{
		// Use a compact floor, not a hard ceiling. Wrapped card/effect details can
		// now contribute their desired height, while short rows retain the same
		// dense rhythm and draw rows still reserve room for their card strip.
		NativeRoot_SizeBox->ClearHeightOverride();
		NativeRoot_SizeBox->SetMinDesiredHeight(bIsPhase ? 44.0f : (bHasStrip ? 80.0f : 62.0f));
	}
	if (NativeOuter_Border)
	{
		NativeOuter_Border->SetBrushColor(EntryData.bActive
			? LogBrightGold
			: FLinearColor(LogGold.R, LogGold.G, LogGold.B, bIsPhase ? 0.82f : 0.46f));
		NativeOuter_Border->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
	if (NativeInner_Border)
	{
		NativeInner_Border->SetBrushColor(GetRowFill(EntryData.Kind, EntryData.bActive));
		NativeInner_Border->SetPadding(bIsPhase ? FMargin(8.0f, 4.0f) : FMargin(0.0f));
	}
	if (NativeAccent_Border)
	{
		NativeAccent_Border->SetBrushColor(EntryData.bActive
			? LogBrightGold
			: GetKindAccent(EntryData.Kind));
	}
	if (NativePhase_Container)
	{
		NativePhase_Container->SetVisibility(bIsPhase ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (NativeEvent_Container)
	{
		NativeEvent_Container->SetVisibility(!bIsPhase ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (NativePhaseTitle_Text)
	{
		NativePhaseTitle_Text->SetText(EntryData.Title);
	}
	if (NativePhaseTurn_Text)
	{
		NativePhaseTurn_Text->SetText(EntryData.ActionText);
		NativePhaseTurn_Text->SetVisibility(
			EntryData.ActionText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (NativePhaseDetail_Text)
	{
		NativePhaseDetail_Text->SetText(EntryData.DetailText);
		NativePhaseDetail_Text->SetVisibility(
			EntryData.DetailText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	if (NativeThumbnail_Container)
	{
		NativeThumbnail_Container->SetVisibility(
			bShowPrimaryThumbnail ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (NativeThumbnail_Frame && EntryData.bHasCardData)
	{
		NativeThumbnail_Frame->SetBrushColor(GetElementAccent(EntryData.CardData.Element));
		NativeThumbnail_Frame->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
	if (NativeThumbnail_Image)
	{
		if (bShowPrimaryThumbnail && EntryData.CardData.CardArt)
		{
			FSlateBrush ArtBrush;
			ArtBrush.DrawAs = ESlateBrushDrawType::Image;
			ArtBrush.ImageType = ESlateBrushImageType::FullColor;
			ArtBrush.SetImageSize(FVector2f(32.0f, 46.0f));
			ArtBrush.SetResourceObject(EntryData.CardData.CardArt);
			ArtBrush.SetUVRegion(MakeCoverUVRegion(*EntryData.CardData.CardArt, FVector2f(32.0f, 46.0f)));
			NativeThumbnail_Image->SetBrush(ArtBrush);
			NativeThumbnail_Image->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			NativeThumbnail_Image->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (NativeThumbnailFallback_Text)
	{
		const bool bShowFallback = bShowPrimaryThumbnail && !EntryData.CardData.CardArt;
		NativeThumbnailFallback_Text->SetVisibility(
			bShowFallback ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		NativeThumbnailFallback_Text->SetText(bShowFallback
			? FText::FromName(EntryData.CardData.Element)
			: FText::GetEmpty());
	}

	if (NativeEyebrow_Text)
	{
		NativeEyebrow_Text->SetText(EntryData.Eyebrow);
		NativeEyebrow_Text->SetColorAndOpacity(FSlateColor(LogGoldInk));
	}
	if (NativeTitle_Text)
	{
		NativeTitle_Text->SetText(EntryData.Title);
	}
	if (NativeAction_Text)
	{
		NativeAction_Text->SetText(EntryData.ActionText);
		NativeAction_Text->SetColorAndOpacity(FSlateColor(GetKindAccent(EntryData.Kind)));
		NativeAction_Text->SetVisibility(
			EntryData.ActionText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (NativeDetail_Text)
	{
		NativeDetail_Text->SetText(EntryData.DetailText);
		NativeDetail_Text->SetVisibility(
			EntryData.DetailText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	RefreshCardStrip();
}

void UTCGActivityLogEntryWidget::RefreshCardStrip()
{
	if (!NativeCardStrip || !WidgetTree)
	{
		return;
	}

	NativeCardStrip->ClearChildren();
	const int32 TotalCards = EntryData.RelatedCardData.Num() + FMath::Max(EntryData.HiddenCardCount, 0);
	if (TotalCards <= 0)
	{
		NativeCardStrip->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	NativeCardStrip->SetVisibility(ESlateVisibility::HitTestInvisible);
	constexpr int32 MaxVisibleCards = 7;
	constexpr float StripCardWidth = 20.0f;
	constexpr float StripCardHeight = 29.0f;
	int32 RenderedCards = 0;

	auto AddStripCard = [this, &RenderedCards](const FTCGCardWidgetData* CardData)
	{
		const FString Suffix = FString::FromInt(RenderedCards);
		USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(),
			FName(*FString::Printf(TEXT("ActivityStripCardSize_%s"), *Suffix)));
		CardSize->SetWidthOverride(StripCardWidth);
		CardSize->SetHeightOverride(StripCardHeight);

		UBorder* CardFrame = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(),
			FName(*FString::Printf(TEXT("ActivityStripCardFrame_%s"), *Suffix)));
		CardFrame->SetBrush(MakeLogRoundedBrush(1.5f));
		CardFrame->SetBrushColor(CardData ? GetElementAccent(CardData->Element) : LogGold);
		CardFrame->SetPadding(FMargin(1.0f));
		CardSize->SetContent(CardFrame);

		if (CardData && CardData->CardArt)
		{
			UImage* Art = WidgetTree->ConstructWidget<UImage>(
				UImage::StaticClass(),
				FName(*FString::Printf(TEXT("ActivityStripCardArt_%s"), *Suffix)));
			FSlateBrush ArtBrush;
			ArtBrush.DrawAs = ESlateBrushDrawType::Image;
			ArtBrush.ImageType = ESlateBrushImageType::FullColor;
			ArtBrush.SetResourceObject(CardData->CardArt);
			ArtBrush.SetImageSize(FVector2f(StripCardWidth - 2.0f, StripCardHeight - 2.0f));
			ArtBrush.SetUVRegion(MakeCoverUVRegion(
				*CardData->CardArt,
				FVector2f(StripCardWidth - 2.0f, StripCardHeight - 2.0f)));
			Art->SetBrush(ArtBrush);
			CardFrame->SetContent(Art);
		}
		else
		{
			UBorder* CardBack = WidgetTree->ConstructWidget<UBorder>(
				UBorder::StaticClass(),
				FName(*FString::Printf(TEXT("ActivityStripCardBack_%s"), *Suffix)));
			CardBack->SetBrush(MakeLogRoundedBrush(1.0f));
			CardBack->SetBrushColor(CardBackBlue);
			CardBack->SetPadding(FMargin(1.0f));

			UTextBlock* BackMark = MakeLogText(
				*WidgetTree,
				FName(*FString::Printf(TEXT("ActivityStripCardBackMark_%s"), *Suffix)),
				5.5f,
				true,
				LogBrightGold);
			BackMark->SetText(NSLOCTEXT("TCGActivityLog", "CardBackMark", "TCG"));
			BackMark->SetJustification(ETextJustify::Center);
			CardBack->SetContent(BackMark);
			CardFrame->SetContent(CardBack);
		}

		UHorizontalBoxSlot* CardSlot = NativeCardStrip->AddChildToHorizontalBox(CardSize);
		CardSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		CardSlot->SetPadding(FMargin(0.0f, 0.0f, 3.0f, 0.0f));
		RenderedCards++;
	};

	for (const FTCGCardWidgetData& Card : EntryData.RelatedCardData)
	{
		if (RenderedCards >= MaxVisibleCards)
		{
			break;
		}
		AddStripCard(&Card);
	}
	for (int32 Index = 0; Index < EntryData.HiddenCardCount && RenderedCards < MaxVisibleCards; ++Index)
	{
		AddStripCard(nullptr);
	}

	if (TotalCards > RenderedCards)
	{
		UTextBlock* MoreText = MakeLogText(*WidgetTree, TEXT("ActivityStripMore"), 7.0f, true, LogGoldInk);
		MoreText->SetText(FText::Format(
			NSLOCTEXT("TCGActivityLog", "MoreCards", "+{0}"),
			FText::AsNumber(TotalCards - RenderedCards)));
		UHorizontalBoxSlot* MoreSlot = NativeCardStrip->AddChildToHorizontalBox(MoreText);
		MoreSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		MoreSlot->SetVerticalAlignment(VAlign_Center);
		MoreSlot->SetPadding(FMargin(2.0f, 0.0f, 0.0f, 0.0f));
	}
}
