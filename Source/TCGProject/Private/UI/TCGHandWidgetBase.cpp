#include "UI/TCGHandWidgetBase.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "UI/TCGCardWidgetBase.h"

namespace
{
constexpr float StandardTrayWidth = 760.0f;
// The centered choice panel has 872px of usable width. Its scroll content fills
// that width when a short row fits, centering the four-card opening mulligan,
// while longer effect-choice rows retain their natural scrollable width.
constexpr float TransparentChoiceTrayWidth = 872.0f;
constexpr float StandardTrayHeight = 294.0f;
constexpr float CompactTrayWidth = 1120.0f;
constexpr float CompactTrayHeight = 280.0f;
// The four-zone layout has room for the authored hand-card size used by the
// original centered hand. Browsers and detail views remain unchanged.
constexpr float CompactHandCardPresentationScale = 1.0f;
constexpr float CompactCardWidth = 146.0f * CompactHandCardPresentationScale;
// The card itself resolves to 146 x 210. The remaining height is intentional
// paint space for its hover/selection lift rather than a visible tray header.
constexpr float CompactCardCellHeight = 242.0f * CompactHandCardPresentationScale;
constexpr float CompactFanHorizontalMargin = 34.0f;
constexpr float CompactFanMaximumRotation = 5.0f;
constexpr float CompactFanMaximumDrop = 13.0f * CompactHandCardPresentationScale;
constexpr float CompactFanBottomMargin = 8.0f;

FVector2D GetCompactFanSlotPosition(const int32 CardCount, const int32 CardIndex)
{
	if (CardCount <= 0)
	{
		return FVector2D::ZeroVector;
	}

	const float CardScale = CardCount > 12
		? FMath::Clamp(12.0f / static_cast<float>(CardCount), 0.72f, 1.0f)
		: 1.0f;
	const float CellWidth = CompactCardWidth * CardScale;
	const float CellHeight = CompactCardCellHeight * CardScale;
	const float AvailableWidth = CompactTrayWidth - (CompactFanHorizontalMargin * 2.0f);
	const float CardStep = CardCount > 1
		? FMath::Min(
			CellWidth * 0.86f,
			FMath::Max(
				24.0f,
				(AvailableWidth - CellWidth) / static_cast<float>(CardCount - 1)))
		: 0.0f;
	const float FanWidth = CellWidth + (CardStep * FMath::Max(CardCount - 1, 0));
	const float FanStartX = (CompactTrayWidth - FanWidth) * 0.5f;
	const float HalfSpan = FMath::Max(0.5f * static_cast<float>(CardCount - 1), 1.0f);
	const float NormalizedPosition =
		(static_cast<float>(CardIndex) - (0.5f * static_cast<float>(CardCount - 1))) / HalfSpan;
	const float ArchDrop = FMath::Square(NormalizedPosition) * CompactFanMaximumDrop;
	return FVector2D(
		FanStartX + (CardStep * static_cast<float>(CardIndex)),
		CompactTrayHeight - CompactFanBottomMargin - CellHeight + ArchDrop);
}

bool DoesHandWidgetLayoutMatch(
	const TArray<TObjectPtr<UTCGCardWidgetBase>>& SpawnedCardWidgets,
	const FTCGHandWidgetData& NewHandData)
{
	if (SpawnedCardWidgets.Num() != NewHandData.Cards.Num())
	{
		return false;
	}

	for (int32 CardIndex = 0; CardIndex < NewHandData.Cards.Num(); ++CardIndex)
	{
		const UTCGCardWidgetBase* ExistingCardWidget = SpawnedCardWidgets[CardIndex];
		if (!ExistingCardWidget)
		{
			return false;
		}

		const FTCGCardWidgetData& ExistingCardData = ExistingCardWidget->GetCardData();
		const FTCGCardWidgetData& NewCardData = NewHandData.Cards[CardIndex];

		if (ExistingCardData.HandIndex != NewCardData.HandIndex
			|| ExistingCardData.CardInstanceId != NewCardData.CardInstanceId)
		{
			return false;
		}
	}

	return true;
}

bool GetWidgetViewportPresentationAnchor(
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
}

TSharedRef<SWidget> UTCGHandWidgetBase::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		bUsingNativeLayout = true;

		NativeRoot_SizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativeHandSize"));
		NativeRoot_SizeBox->SetWidthOverride(bCompactPresentation
			? CompactTrayWidth
			: (bTransparentTrayPresentation ? TransparentChoiceTrayWidth : StandardTrayWidth));
		NativeRoot_SizeBox->SetHeightOverride(bCompactPresentation ? CompactTrayHeight : StandardTrayHeight);
		WidgetTree->RootWidget = NativeRoot_SizeBox;

		NativeHandTray_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeHandTray"));
		NativeHandTray_Border->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativeHandTray_Border->SetBrushColor(bCompactPresentation || bTransparentTrayPresentation
			? FLinearColor::Transparent
			: FLinearColor(0.965f, 0.945f, 0.90f, 0.97f));
		NativeHandTray_Border->SetPadding(bCompactPresentation
			? FMargin(0.0f)
			: FMargin(14.0f, 10.0f, 14.0f, 12.0f));
		NativeRoot_SizeBox->SetContent(NativeHandTray_Border);

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NativeHandColumn"));
		Column->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativeHandTray_Border->SetContent(Column);

		UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeHandHeader"));
		Header->SetVisibility(bCompactPresentation
			? ESlateVisibility::Collapsed
			: ESlateVisibility::HitTestInvisible);
		UVerticalBoxSlot* HeaderSlot = Column->AddChildToVerticalBox(Header);
		HeaderSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		HeaderSlot->SetPadding(FMargin(4.0f, 0.0f, 4.0f, 7.0f));

		NativeTitle_Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NativeHandTitle"));
		NativeTitle_Text->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12.0f));
		NativeTitle_Text->SetColorAndOpacity(FSlateColor(bTransparentTrayPresentation
			? FLinearColor(0.96f, 0.95f, 0.90f, 1.0f)
			: FLinearColor(0.055f, 0.075f, 0.12f, 1.0f)));
		NativeTitle_Text->SetText(bHasCustomTrayLabels
			? TrayTitle
			: NSLOCTEXT("TCGNativeHand", "Title", "YOUR HAND"));
		UHorizontalBoxSlot* TitleSlot = Header->AddChildToHorizontalBox(NativeTitle_Text);
		TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));

		NativeHint_Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NativeHandHint"));
		NativeHint_Text->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 10.0f));
		NativeHint_Text->SetColorAndOpacity(FSlateColor(bTransparentTrayPresentation
			? FLinearColor(0.74f, 0.78f, 0.82f, 1.0f)
			: FLinearColor(0.34f, 0.35f, 0.39f, 1.0f)));
		NativeHint_Text->SetJustification(ETextJustify::Center);
		NativeHint_Text->SetText(bHasCustomTrayLabels
			? TrayHint
			: NSLOCTEXT("TCGNativeHand", "Hint", "Select, then drag to a highlighted field zone"));
		UHorizontalBoxSlot* HintSlot = Header->AddChildToHorizontalBox(NativeHint_Text);
		HintSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		NativeHandCount_Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NativeHandCount"));
		NativeHandCount_Text->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 10.0f));
		NativeHandCount_Text->SetColorAndOpacity(FSlateColor(bTransparentTrayPresentation
			? FLinearColor(0.98f, 0.72f, 0.34f, 1.0f)
			: FLinearColor(0.86f, 0.35f, 0.18f, 1.0f)));
		NativeHandCount_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* CountSlot = Header->AddChildToHorizontalBox(NativeHandCount_Text);
		CountSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));

		if (bCompactPresentation)
		{
			// The local hand uses a free-positioned canvas so cards can overlap and form
			// a shallow fan. The canvas itself is transparent; the viewport edge acts
			// as the only visual crop, like a physical hand held just off screen.
			UCanvasPanel* FanCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(
				UCanvasPanel::StaticClass(), TEXT("CardContainer"));
			FanCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			CardContainer = FanCanvas;
			UVerticalBoxSlot* CardsSlot = Column->AddChildToVerticalBox(FanCanvas);
			CardsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			CardsSlot->SetHorizontalAlignment(HAlign_Fill);
			CardsSlot->SetVerticalAlignment(VAlign_Fill);
		}
		else
		{
			// Browsers retain the readable flat, full-size, horizontally scrollable tray.
			UScrollBox* CardScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("NativeCardScroll"));
			CardScroll->SetOrientation(EOrientation::Orient_Horizontal);
			CardScroll->SetScrollBarVisibility(ESlateVisibility::Collapsed);
			CardScroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
			CardScroll->SetAnimateWheelScrolling(true);
			UVerticalBoxSlot* CardsSlot = Column->AddChildToVerticalBox(CardScroll);
			CardsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			CardsSlot->SetHorizontalAlignment(HAlign_Fill);
			CardsSlot->SetVerticalAlignment(VAlign_Bottom);

			UHorizontalBox* Cards = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CardContainer"));
			Cards->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			CardContainer = Cards;
			CardScroll->AddChild(Cards);
			if (UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(Cards->Slot))
			{
				ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				ScrollSlot->SetHorizontalAlignment(HAlign_Center);
				ScrollSlot->SetVerticalAlignment(VAlign_Bottom);
			}
		}

		if (!CardWidgetClass)
		{
			CardWidgetClass = UTCGCardWidgetBase::StaticClass();
		}

		RebuildHandCards();
	}

	return Super::RebuildWidget();
}

void UTCGHandWidgetBase::SetCompactPresentation(const bool bInCompactPresentation)
{
	if (bCompactPresentation == bInCompactPresentation)
	{
		return;
	}

	bCompactPresentation = bInCompactPresentation;

	if (NativeRoot_SizeBox)
	{
		NativeRoot_SizeBox->SetWidthOverride(bCompactPresentation
			? CompactTrayWidth
			: (bTransparentTrayPresentation ? TransparentChoiceTrayWidth : StandardTrayWidth));
		NativeRoot_SizeBox->SetHeightOverride(bCompactPresentation ? CompactTrayHeight : StandardTrayHeight);
	}

	if (bUsingNativeLayout && bAutoRebuildCardWidgets)
	{
		RebuildHandCards();
	}
}

void UTCGHandWidgetBase::SetPlayablePresentationActive(const bool bInActive)
{
	if (bPlayablePresentationActive == bInActive)
	{
		return;
	}

	bPlayablePresentationActive = bInActive;
	for (UTCGCardWidgetBase* CardWidget : SpawnedCardWidgets)
	{
		if (CardWidget)
		{
			CardWidget->SetPlayablePresentationEnabled(bCompactPresentation && bPlayablePresentationActive);
		}
	}
}

void UTCGHandWidgetBase::SetTrayLabels(FText Title, FText Hint)
{
	TrayTitle = MoveTemp(Title);
	TrayHint = MoveTemp(Hint);
	bHasCustomTrayLabels = true;

	if (NativeTitle_Text)
	{
		NativeTitle_Text->SetText(TrayTitle);
	}
	if (NativeHint_Text)
	{
		NativeHint_Text->SetText(TrayHint);
	}
}

void UTCGHandWidgetBase::SetTransparentTrayPresentation(
	const bool bInTransparentTrayPresentation)
{
	bTransparentTrayPresentation = bInTransparentTrayPresentation;
	if (NativeRoot_SizeBox && !bCompactPresentation)
	{
		NativeRoot_SizeBox->SetWidthOverride(
			bTransparentTrayPresentation ? TransparentChoiceTrayWidth : StandardTrayWidth);
	}

	if (NativeHandTray_Border)
	{
		NativeHandTray_Border->SetBrushColor(
			bCompactPresentation || bTransparentTrayPresentation
				? FLinearColor::Transparent
				: FLinearColor(0.965f, 0.945f, 0.90f, 0.97f));
	}

	if (NativeTitle_Text)
	{
		NativeTitle_Text->SetColorAndOpacity(FSlateColor(bTransparentTrayPresentation
			? FLinearColor(0.96f, 0.95f, 0.90f, 1.0f)
			: FLinearColor(0.055f, 0.075f, 0.12f, 1.0f)));
	}
	if (NativeHint_Text)
	{
		NativeHint_Text->SetColorAndOpacity(FSlateColor(bTransparentTrayPresentation
			? FLinearColor(0.74f, 0.78f, 0.82f, 1.0f)
			: FLinearColor(0.34f, 0.35f, 0.39f, 1.0f)));
	}
	if (NativeHandCount_Text)
	{
		NativeHandCount_Text->SetColorAndOpacity(FSlateColor(bTransparentTrayPresentation
			? FLinearColor(0.98f, 0.72f, 0.34f, 1.0f)
			: FLinearColor(0.86f, 0.35f, 0.18f, 1.0f)));
	}
}

void UTCGHandWidgetBase::SetHandData(const FTCGHandWidgetData& InHandData)
{
	// Replication and presentation RPCs can arrive in either order. Preserve the
	// last real fan anchors before a rebuild so a mulliganed card can still depart
	// from the slot the player actually saw instead of snapping to tray centre.
	CacheCurrentCardPresentationAnchors();
	// A replication-only refresh may reuse these same widgets while a previous
	// reflow is in progress. Always clear its render-only offset before replacing
	// the animation state so no card can remain stranded between fan slots.
	for (UWidget* LayoutWidget : SpawnedCardLayoutWidgets)
	{
		if (LayoutWidget)
		{
			LayoutWidget->SetRenderTranslation(FVector2D::ZeroVector);
		}
	}
	const bool bCanReuseCardWidgets = bAutoRebuildCardWidgets
		&& DoesHandWidgetLayoutMatch(SpawnedCardWidgets, InHandData);
	PendingFanReflowOffsets.Reset();
	if (bCompactPresentation && !bCanReuseCardWidgets && !HandData.Cards.IsEmpty())
	{
		for (int32 NewCardIndex = 0; NewCardIndex < InHandData.Cards.Num(); ++NewCardIndex)
		{
			const FGuid CardInstanceId = InHandData.Cards[NewCardIndex].CardInstanceId;
			const int32 OldCardIndex = HandData.Cards.IndexOfByPredicate(
				[CardInstanceId](const FTCGCardWidgetData& CardData)
				{
					return CardData.CardInstanceId == CardInstanceId;
				});
			if (OldCardIndex == INDEX_NONE)
			{
				continue;
			}

			const FVector2D ReflowOffset =
				GetCompactFanSlotPosition(HandData.Cards.Num(), OldCardIndex)
				- GetCompactFanSlotPosition(InHandData.Cards.Num(), NewCardIndex);
			if (!ReflowOffset.IsNearlyZero(0.1f))
			{
				PendingFanReflowOffsets.Add(CardInstanceId, ReflowOffset);
			}
		}
	}
	FanReflowElapsedSeconds = PendingFanReflowOffsets.IsEmpty() ? -1.0f : 0.0f;

	HandData = InHandData;
	if (NativeHandCount_Text)
	{
		NativeHandCount_Text->SetText(FText::Format(
			NSLOCTEXT("TCGNativeHand", "CardCount", "{0} CARDS"),
			FText::AsNumber(HandData.Cards.Num())));
	}

	if (bCanReuseCardWidgets)
	{
		for (int32 CardIndex = 0; CardIndex < HandData.Cards.Num(); ++CardIndex)
		{
			UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets[CardIndex];
			if (!CardWidget)
			{
				continue;
			}

			const FTCGCardWidgetData& CardData = HandData.Cards[CardIndex];
			CardWidget->SetCardData(CardData);
			CardWidget->SetSelected(
				CardData.bIsChoiceSelected
				|| CardData.HandIndex == HandData.SelectedHandIndex);
		}
	}
	else if (bAutoRebuildCardWidgets)
	{
		RebuildHandCards();
	}
	RefreshCompactFanSelectionOrder();
	RefreshPresentationSuppression();

	BP_OnHandDataChanged();
	BP_OnHandSelectionChanged(HandData.SelectedHandIndex);
}

void UTCGHandWidgetBase::NativeTick(
	const FGeometry& MyGeometry,
	const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (FanReflowElapsedSeconds < 0.0f)
	{
		return;
	}

	FanReflowElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
	const float LinearAlpha = FMath::Clamp(
		FanReflowElapsedSeconds / FMath::Max(FanReflowDurationSeconds, KINDA_SMALL_NUMBER),
		0.0f,
		1.0f);
	const float ReflowAlpha = FMath::SmoothStep(0.0f, 1.0f, LinearAlpha);
	for (int32 CardIndex = 0; CardIndex < SpawnedCardWidgets.Num(); ++CardIndex)
	{
		UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets[CardIndex];
		UWidget* LayoutWidget = SpawnedCardLayoutWidgets.IsValidIndex(CardIndex)
			? SpawnedCardLayoutWidgets[CardIndex].Get()
			: nullptr;
		if (!CardWidget || !LayoutWidget)
		{
			continue;
		}

		const FVector2D* StartOffset = PendingFanReflowOffsets.Find(
			CardWidget->GetCardData().CardInstanceId);
		LayoutWidget->SetRenderTranslation(StartOffset
			? (*StartOffset * (1.0f - ReflowAlpha))
			: FVector2D::ZeroVector);
	}

	if (LinearAlpha >= 1.0f)
	{
		FanReflowElapsedSeconds = -1.0f;
		PendingFanReflowOffsets.Reset();
	}
}

void UTCGHandWidgetBase::SetPresentationSuppressedCardIds(
	const TSet<FGuid>& InCardInstanceIds)
{
	PresentationSuppressedCardInstanceIds = InCardInstanceIds;
	RefreshPresentationSuppression();
}

void UTCGHandWidgetBase::SetCardWidgetClass(TSubclassOf<UTCGCardWidgetBase> InCardWidgetClass)
{
	CardWidgetClass = InCardWidgetClass;

	if (bAutoRebuildCardWidgets)
	{
		RebuildHandCards();
	}
}

void UTCGHandWidgetBase::RebuildHandCards()
{
	SpawnedCardWidgets.Reset();
	SpawnedCardLayoutWidgets.Reset();

	if (!CardContainer)
	{
		return;
	}

	CardContainer->ClearChildren();

	if (!CardWidgetClass)
	{
		return;
	}

	const int32 CardCount = HandData.Cards.Num();
	const float CompactCardScale = CardCount > 12
		? FMath::Clamp(12.0f / static_cast<float>(CardCount), 0.72f, 1.0f)
		: 1.0f;
	const float CompactCellWidth = CompactCardWidth * CompactCardScale;
	const float CompactCellHeight = CompactCardCellHeight * CompactCardScale;
	const float CompactAvailableWidth = CompactTrayWidth - (CompactFanHorizontalMargin * 2.0f);
	const float CompactFanWidthBudget = CompactAvailableWidth;
	const float CompactCardStep = CardCount > 1
		? FMath::Min(
			CompactCellWidth * 0.86f,
			FMath::Max(24.0f, (CompactFanWidthBudget - CompactCellWidth) / static_cast<float>(CardCount - 1)))
		: 0.0f;
	const float CompactFanWidth = CompactCellWidth + (CompactCardStep * FMath::Max(CardCount - 1, 0));
	const float CompactFanStartX = (CompactTrayWidth - CompactFanWidth) * 0.5f;

	for (int32 CardIndex = 0; CardIndex < CardCount; ++CardIndex)
	{
		const FTCGCardWidgetData& CardData = HandData.Cards[CardIndex];
		UTCGCardWidgetBase* CardWidget = CreateWidget<UTCGCardWidgetBase>(GetOwningPlayer(), CardWidgetClass);
		if (!CardWidget)
		{
			continue;
		}

		CardWidget->SetCardData(CardData);
		CardWidget->SetSelected(
			CardData.bIsChoiceSelected
			|| CardData.HandIndex == HandData.SelectedHandIndex);
		CardWidget->SetPlayablePresentationEnabled(bCompactPresentation && bPlayablePresentationActive);
		CardWidget->SetHoverPresentationEnabled(bCompactPresentation);
		if (const FTCGHandChainLinkPresentationState* ChainState =
			ActiveChainLinkPresentations.Find(CardData.CardInstanceId))
		{
			CardWidget->SetChainLinkPresentation(
				ChainState->ChainSerial,
				ChainState->ChainIndex,
				ChainState->bIsLatestChainLink);
		}
		CardWidget->OnCardClicked.AddUniqueDynamic(this, &UTCGHandWidgetBase::HandleCardWidgetClicked);
		CardWidget->OnCardPressed.AddUniqueDynamic(this, &UTCGHandWidgetBase::HandleCardWidgetPressed);
		CardWidget->OnCardReleased.AddUniqueDynamic(this, &UTCGHandWidgetBase::HandleCardWidgetReleased);
		CardWidget->OnCardHoverChanged.AddUniqueDynamic(this, &UTCGHandWidgetBase::HandleCardWidgetHoverChanged);

		if (bUsingNativeLayout && WidgetTree)
		{
			// Render transforms do not contribute to desired size. Reserve the selected
			// card's lift plus scale growth inside the ScrollBox content geometry,
			// otherwise SScrollBox clips the painted top even when the tray itself is tall.
			USizeBox* CardLiftBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), NAME_None);
			CardLiftBox->SetHeightOverride(bCompactPresentation ? CompactCellHeight : 248.0f);
			CardLiftBox->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

			if (bCompactPresentation)
			{
				// Keep the shared card widget at its native size for field and browser use.
				// The fixed-width ScaleBox applies the local-hand presentation scale
				// without changing the shared card widget used by browsers and details.
				CardLiftBox->SetWidthOverride(CompactCellWidth);
				UScaleBox* CardScaleBox = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), NAME_None);
				CardScaleBox->SetStretch(EStretch::ScaleToFit);
				CardScaleBox->SetStretchDirection(EStretchDirection::DownOnly);
				CardScaleBox->SetContent(CardWidget);
				if (UScaleBoxSlot* CardScaleSlot = Cast<UScaleBoxSlot>(CardWidget->Slot))
				{
					CardScaleSlot->SetHorizontalAlignment(HAlign_Center);
					CardScaleSlot->SetVerticalAlignment(VAlign_Bottom);
				}
				CardLiftBox->SetContent(CardScaleBox);
			}
			else
			{
				CardLiftBox->SetContent(CardWidget);
				if (USizeBoxSlot* CardContentSlot = Cast<USizeBoxSlot>(CardWidget->Slot))
				{
					CardContentSlot->SetHorizontalAlignment(HAlign_Center);
					CardContentSlot->SetVerticalAlignment(VAlign_Bottom);
				}
			}

			if (bCompactPresentation)
			{
				if (UCanvasPanel* FanCanvas = Cast<UCanvasPanel>(CardContainer))
				{
					UCanvasPanelSlot* FanSlot = FanCanvas->AddChildToCanvas(CardLiftBox);
					const float HalfSpan = FMath::Max(0.5f * static_cast<float>(CardCount - 1), 1.0f);
					const float NormalizedPosition = (static_cast<float>(CardIndex) - (0.5f * static_cast<float>(CardCount - 1))) / HalfSpan;
					const float ArchDrop = FMath::Square(NormalizedPosition) * CompactFanMaximumDrop;
					const float TopPosition = CompactTrayHeight - CompactFanBottomMargin - CompactCellHeight + ArchDrop;

					FanSlot->SetPosition(FVector2D(
						CompactFanStartX + (CompactCardStep * static_cast<float>(CardIndex)),
						TopPosition));
					FanSlot->SetSize(FVector2D(CompactCellWidth, CompactCellHeight));
					// Preserve the left-to-right overlap direction: the exposed leading
					// strip keeps each following card's name and effect presentation clear.
					FanSlot->SetZOrder(CardIndex);
					CardLiftBox->SetRenderTransformPivot(FVector2D(0.5f, 1.0f));
					CardLiftBox->SetRenderTransformAngle(NormalizedPosition * CompactFanMaximumRotation);
				}
			}
			else
			{
				CardContainer->AddChild(CardLiftBox);
				if (UHorizontalBoxSlot* LiftSlot = Cast<UHorizontalBoxSlot>(CardLiftBox->Slot))
				{
					LiftSlot->SetPadding(FMargin(5.0f, 0.0f));
					LiftSlot->SetHorizontalAlignment(HAlign_Center);
					LiftSlot->SetVerticalAlignment(VAlign_Bottom);
					LiftSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
				}
			}
			SpawnedCardLayoutWidgets.Add(CardLiftBox);
			if (const FVector2D* ReflowOffset = PendingFanReflowOffsets.Find(CardData.CardInstanceId))
			{
				CardLiftBox->SetRenderTranslation(*ReflowOffset);
			}
		}
		else
		{
			CardContainer->AddChild(CardWidget);
			if (UHorizontalBoxSlot* CardSlot = Cast<UHorizontalBoxSlot>(CardWidget->Slot))
			{
				CardSlot->SetPadding(FMargin(5.0f, 0.0f));
				CardSlot->SetHorizontalAlignment(HAlign_Center);
				CardSlot->SetVerticalAlignment(VAlign_Bottom);
				CardSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
			}
		}
		SpawnedCardWidgets.Add(CardWidget);
	}

	RefreshCompactFanSelectionOrder();
	RefreshPresentationSuppression();
}

void UTCGHandWidgetBase::SelectHandCard(const int32 HandIndex)
{
	FTCGCardWidgetData SelectedCardData;
	if (!GetCardDataByHandIndex(HandIndex, SelectedCardData))
	{
		return;
	}

	HandData.SelectedHandIndex = HandIndex;

	for (UTCGCardWidgetBase* CardWidget : SpawnedCardWidgets)
	{
		if (CardWidget)
		{
			const FTCGCardWidgetData& CardData = CardWidget->GetCardData();
			CardWidget->SetSelected(
				CardData.bIsChoiceSelected
				|| CardData.HandIndex == HandData.SelectedHandIndex);
		}
	}
	RefreshCompactFanSelectionOrder();

	OnHandCardSelected.Broadcast(HandIndex, SelectedCardData.SourceObject);
	BP_OnHandSelectionChanged(HandData.SelectedHandIndex);
}

void UTCGHandWidgetBase::ClearHandSelection()
{
	if (HandData.SelectedHandIndex == INDEX_NONE)
	{
		return;
	}

	HandData.SelectedHandIndex = INDEX_NONE;

	for (UTCGCardWidgetBase* CardWidget : SpawnedCardWidgets)
	{
		if (CardWidget)
		{
			CardWidget->SetSelected(CardWidget->GetCardData().bIsChoiceSelected);
		}
	}
	RefreshCompactFanSelectionOrder();

	BP_OnHandSelectionChanged(HandData.SelectedHandIndex);
}

void UTCGHandWidgetBase::HandleCardWidgetClicked(const int32 HandIndex, UObject* SourceObject)
{
	if (PressSelectedHandIndex == HandIndex)
	{
		PressSelectedHandIndex = INDEX_NONE;
		return;
	}

	SelectHandCard(HandIndex);
}

void UTCGHandWidgetBase::HandleCardWidgetPressed(const int32 HandIndex, UObject* SourceObject)
{
	PressSelectedHandIndex = HandIndex;
	SelectHandCard(HandIndex);
	OnHandCardPressed.Broadcast(HandIndex, SourceObject);
}

void UTCGHandWidgetBase::HandleCardWidgetReleased(const int32 HandIndex, UObject* SourceObject)
{
	OnHandCardReleased.Broadcast(HandIndex, SourceObject);
}

void UTCGHandWidgetBase::HandleCardWidgetHoverChanged(const int32 HandIndex, const bool bIsHovered)
{
	// The card owns its visual pose. The hand only promotes it above overlapping
	// neighbours so the raised card is never cut by the fan's paint order.
	RefreshCompactFanSelectionOrder();

	FTCGCardWidgetData HoveredCardData;
	if (GetCardDataByHandIndex(HandIndex, HoveredCardData))
	{
		OnHandCardHoverChanged.Broadcast(
			HandIndex,
			HoveredCardData.SourceObject,
			bIsHovered);
	}
}

bool UTCGHandWidgetBase::GetCardDataByHandIndex(const int32 HandIndex, FTCGCardWidgetData& OutCardData) const
{
	for (const FTCGCardWidgetData& CardData : HandData.Cards)
	{
		if (CardData.HandIndex == HandIndex)
		{
			OutCardData = CardData;
			return true;
		}
	}

	return false;
}

bool UTCGHandWidgetBase::GetCardPresentationAnchor(
	const FGuid& CardInstanceId,
	const int32 FallbackHandIndex,
	FVector2D& OutViewportCenter,
	FVector2D& OutViewportSize) const
{
	OutViewportCenter = FVector2D::ZeroVector;
	OutViewportSize = FVector2D::ZeroVector;

	int32 WidgetIndex = INDEX_NONE;
	if (CardInstanceId.IsValid())
	{
		for (int32 CardIndex = 0; CardIndex < SpawnedCardWidgets.Num(); ++CardIndex)
		{
			const UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets[CardIndex];
			if (CardWidget && CardWidget->GetCardData().CardInstanceId == CardInstanceId)
			{
				WidgetIndex = CardIndex;
				break;
			}
		}

		// If the authoritative hand already removed this exact card, prefer its
		// previously painted slot over an unrelated surviving card at the same index.
		if (WidgetIndex == INDEX_NONE)
		{
			const FVector2D* CachedCenter = CachedCardPresentationCenters.Find(CardInstanceId);
			const FVector2D* CachedSize = CachedCardPresentationSizes.Find(CardInstanceId);
			if (CachedCenter && CachedSize && CachedSize->X > 1.0f && CachedSize->Y > 1.0f)
			{
				OutViewportCenter = *CachedCenter;
				OutViewportSize = *CachedSize;
				return true;
			}
		}
	}

	if (WidgetIndex == INDEX_NONE && FallbackHandIndex != INDEX_NONE)
	{
		for (int32 CardIndex = 0; CardIndex < SpawnedCardWidgets.Num(); ++CardIndex)
		{
			const UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets[CardIndex];
			if (CardWidget && CardWidget->GetCardData().HandIndex == FallbackHandIndex)
			{
				WidgetIndex = CardIndex;
				break;
			}
		}

		// A presentation RPC can arrive after the source has left the replicated
		// hand. The nearest surviving ordinal is still a better departure anchor
		// than the tray centre and does not require duplicating the fan formula.
		if (WidgetIndex == INDEX_NONE && !SpawnedCardWidgets.IsEmpty())
		{
			WidgetIndex = FMath::Clamp(FallbackHandIndex, 0, SpawnedCardWidgets.Num() - 1);
		}
	}

	if (GetCardPresentationAnchorAtWidgetIndex(
		WidgetIndex,
		OutViewportCenter,
		OutViewportSize))
	{
		return true;
	}

	return false;
}

bool UTCGHandWidgetBase::GetCardPresentationAnchorAtWidgetIndex(
	const int32 WidgetIndex,
	FVector2D& OutViewportCenter,
	FVector2D& OutViewportSize) const
{
	OutViewportCenter = FVector2D::ZeroVector;
	OutViewportSize = FVector2D::ZeroVector;
	if (!SpawnedCardWidgets.IsValidIndex(WidgetIndex))
	{
		return false;
	}

	if (GetWidgetViewportPresentationAnchor(
		SpawnedCardWidgets[WidgetIndex],
		OutViewportCenter,
		OutViewportSize))
	{
		return true;
	}

	return SpawnedCardLayoutWidgets.IsValidIndex(WidgetIndex)
		&& GetWidgetViewportPresentationAnchor(
			SpawnedCardLayoutWidgets[WidgetIndex],
			OutViewportCenter,
			OutViewportSize);
}

bool UTCGHandWidgetBase::PlayEffectActivationPresentation(
	const FGuid CardInstanceId,
	const float DurationSeconds)
{
	if (!CardInstanceId.IsValid())
	{
		return false;
	}

	for (UTCGCardWidgetBase* CardWidget : SpawnedCardWidgets)
	{
		if (!CardWidget || CardWidget->GetCardData().CardInstanceId != CardInstanceId)
		{
			continue;
		}

		CardWidget->PlayEffectActivationPresentation(DurationSeconds);
		ActiveEffectPresentationCardInstanceId = CardInstanceId;
		RefreshCompactFanSelectionOrder();

		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(EffectPresentationLayerTimerHandle);
			World->GetTimerManager().SetTimer(
				EffectPresentationLayerTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [this, CardInstanceId]()
				{
					if (ActiveEffectPresentationCardInstanceId == CardInstanceId)
					{
						ActiveEffectPresentationCardInstanceId.Invalidate();
						RefreshCompactFanSelectionOrder();
					}
				}),
				FMath::Max(DurationSeconds, 0.05f),
				false);
		}
		return true;
	}

	return false;
}

bool UTCGHandWidgetBase::SetChainLinkPresentation(
	const FGuid CardInstanceId,
	const int32 ChainSerial,
	const int32 ChainIndex,
	const bool bIsLatestChainLink)
{
	if (!CardInstanceId.IsValid())
	{
		return false;
	}
	FTCGHandChainLinkPresentationState& State = ActiveChainLinkPresentations.FindOrAdd(CardInstanceId);
	State.ChainSerial = ChainSerial;
	State.ChainIndex = ChainIndex;
	State.bIsLatestChainLink = bIsLatestChainLink;

	for (UTCGCardWidgetBase* CardWidget : SpawnedCardWidgets)
	{
		if (CardWidget && CardWidget->GetCardData().CardInstanceId == CardInstanceId)
		{
			CardWidget->SetChainLinkPresentation(ChainSerial, ChainIndex, bIsLatestChainLink);
			return true;
		}
	}
	return false;
}

void UTCGHandWidgetBase::ClearChainLinkPresentations()
{
	ActiveChainLinkPresentations.Reset();
	for (UTCGCardWidgetBase* CardWidget : SpawnedCardWidgets)
	{
		if (CardWidget)
		{
			CardWidget->ClearChainLinkPresentation();
		}
	}
}

void UTCGHandWidgetBase::RefreshCompactFanSelectionOrder()
{
	if (!bCompactPresentation)
	{
		return;
	}

	for (int32 CardIndex = 0; CardIndex < SpawnedCardLayoutWidgets.Num(); ++CardIndex)
	{
		UWidget* LayoutWidget = SpawnedCardLayoutWidgets[CardIndex];
		const UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets.IsValidIndex(CardIndex)
			? SpawnedCardWidgets[CardIndex]
			: nullptr;
		if (UCanvasPanelSlot* FanSlot = LayoutWidget ? Cast<UCanvasPanelSlot>(LayoutWidget->Slot) : nullptr)
		{
			const bool bHovered = CardWidget && CardWidget->IsHoverPresented();
			const bool bSelected = CardWidget && CardWidget->IsSelected();
			const bool bEffectPresented = CardWidget
				&& CardWidget->GetCardData().CardInstanceId == ActiveEffectPresentationCardInstanceId;
			FanSlot->SetZOrder(bEffectPresented
				? 3000 + CardIndex
				: (bHovered
				? 2000 + CardIndex
				: (bSelected ? 1000 + CardIndex : CardIndex)));
		}
	}
}

void UTCGHandWidgetBase::RefreshPresentationSuppression()
{
	for (int32 CardIndex = 0; CardIndex < SpawnedCardWidgets.Num(); ++CardIndex)
	{
		UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets[CardIndex];
		if (!CardWidget)
		{
			continue;
		}

		const bool bSuppressed = PresentationSuppressedCardInstanceIds.Contains(
			CardWidget->GetCardData().CardInstanceId);
		UWidget* PresentationWidget = SpawnedCardLayoutWidgets.IsValidIndex(CardIndex)
			? SpawnedCardLayoutWidgets[CardIndex].Get()
			: static_cast<UWidget*>(CardWidget);
		if (!PresentationWidget)
		{
			continue;
		}

		// HitTestInvisible retains the desired-size/layout contribution. Opacity owns
		// the visual hand-off from the arriving flight proxy to this real card.
		PresentationWidget->SetVisibility(bSuppressed
			? ESlateVisibility::HitTestInvisible
			: (SpawnedCardLayoutWidgets.IsValidIndex(CardIndex)
				? ESlateVisibility::SelfHitTestInvisible
				: ESlateVisibility::Visible));
		PresentationWidget->SetRenderOpacity(bSuppressed ? 0.0f : 1.0f);
	}
}

void UTCGHandWidgetBase::CacheCurrentCardPresentationAnchors()
{
	for (int32 CardIndex = 0; CardIndex < SpawnedCardWidgets.Num(); ++CardIndex)
	{
		const UTCGCardWidgetBase* CardWidget = SpawnedCardWidgets[CardIndex];
		if (!CardWidget || !CardWidget->GetCardData().CardInstanceId.IsValid())
		{
			continue;
		}

		FVector2D ViewportCenter;
		FVector2D ViewportSize;
		if (GetCardPresentationAnchorAtWidgetIndex(CardIndex, ViewportCenter, ViewportSize))
		{
			const FGuid CardInstanceId = CardWidget->GetCardData().CardInstanceId;
			CachedCardPresentationCenters.FindOrAdd(CardInstanceId) = ViewportCenter;
			CachedCardPresentationSizes.FindOrAdd(CardInstanceId) = ViewportSize;
		}
	}
}
