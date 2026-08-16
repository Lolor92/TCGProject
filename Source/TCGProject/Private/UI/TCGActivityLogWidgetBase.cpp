#include "UI/TCGActivityLogWidgetBase.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "UI/TCGActivityLogEntryWidget.h"

namespace
{
// Same materials as the phase strip and the left card inspector.
const FLinearColor RailInk(0.035f, 0.068f, 0.11f, 1.0f);
const FLinearColor RailNavy(0.065f, 0.12f, 0.19f, 1.0f);
const FLinearColor RailPaper(0.96f, 0.92f, 0.84f, 0.99f);
const FLinearColor RailGold(0.80f, 0.59f, 0.24f, 1.0f);
const FLinearColor RailBrightGold(0.94f, 0.76f, 0.39f, 1.0f);
constexpr float ActivityLogWidth = 390.0f;
constexpr float ActivityLogHeight = 730.0f;

FSlateBrush MakeRailRoundedBrush(const float CornerRadius, const FVector2f ImageSize = FVector2f::ZeroVector)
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

UTextBlock* MakeRailText(
	UWidgetTree& Tree,
	const FName Name,
	const float Size,
	const bool bBold,
	const FLinearColor& Color)
{
	UTextBlock* Text = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Text->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	Text->SetColorAndOpacity(FSlateColor(Color));
	return Text;
}
}

TSharedRef<SWidget> UTCGActivityLogWidgetBase::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		// This widget occupies a full-screen viewport layer even though it only
		// paints the narrow right rail. Keep the outer SObjectWidget out of the hit
		// test grid so match-HUD buttons and scroll boxes underneath remain usable;
		// SelfHitTestInvisible still leaves the actual rail entries interactive.
		SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ActivityLogRootCanvas"));
		RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		WidgetTree->RootWidget = RootCanvas;

		NativePanelOuter_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityLogOuter"));
		NativePanelOuter_Border->SetBrush(MakeRailRoundedBrush(7.0f, FVector2f(ActivityLogWidth, ActivityLogHeight)));
		NativePanelOuter_Border->SetBrushColor(RailGold);
		NativePanelOuter_Border->SetPadding(FMargin(2.0f));
		UCanvasPanelSlot* PanelSlot = RootCanvas->AddChildToCanvas(NativePanelOuter_Border);
		PanelSlot->SetAnchors(FAnchors(1.0f, 0.0f));
		PanelSlot->SetAlignment(FVector2D(1.0f, 0.0f));
		// Keep the top aligned with the card inspector, then use the available lower
		// right rail so more duel events remain visible without scrolling.
		PanelSlot->SetPosition(FVector2D(-22.0f, 168.0f));
		PanelSlot->SetSize(FVector2D(ActivityLogWidth, ActivityLogHeight));
		PanelSlot->SetZOrder(1);

		NativePanelInner_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityLogInner"));
		NativePanelInner_Border->SetBrush(MakeRailRoundedBrush(6.0f));
		NativePanelInner_Border->SetBrushColor(RailPaper);
		NativePanelInner_Border->SetPadding(FMargin(5.0f, 7.0f, 3.0f, 7.0f));
		NativePanelOuter_Border->SetContent(NativePanelInner_Border);

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityLogColumn"));
		NativePanelInner_Border->SetContent(Column);

		UBorder* HeaderBand = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityLogHeaderBand"));
		HeaderBand->SetBrush(MakeRailRoundedBrush(4.0f));
		HeaderBand->SetBrushColor(RailNavy);
		HeaderBand->SetPadding(FMargin(9.0f, 6.0f));
		UVerticalBoxSlot* HeaderSlot = Column->AddChildToVerticalBox(HeaderBand);
		HeaderSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		HeaderSlot->SetPadding(FMargin(0.0f, 0.0f, 3.0f, 6.0f));

		UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ActivityLogHeader"));
		HeaderBand->SetContent(HeaderRow);

		UVerticalBox* HeaderTextColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityLogHeaderText"));
		UHorizontalBoxSlot* HeaderTextSlot = HeaderRow->AddChildToHorizontalBox(HeaderTextColumn);
		HeaderTextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		HeaderTextSlot->SetVerticalAlignment(VAlign_Center);

		UTextBlock* Heading = MakeRailText(*WidgetTree, TEXT("ActivityLogHeading"), 14.0f, true, RailPaper);
		Heading->SetText(NSLOCTEXT("TCGActivityLog", "Heading", "DUEL LOG"));
		Heading->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		HeaderTextColumn->AddChildToVerticalBox(Heading);

		UTextBlock* Subtitle = MakeRailText(
			*WidgetTree,
			TEXT("ActivityLogSubtitle"),
			7.5f,
			true,
			FLinearColor(RailPaper.R, RailPaper.G, RailPaper.B, 0.68f));
		Subtitle->SetText(NSLOCTEXT("TCGActivityLog", "Subtitle", "PLAYS  /  MOVES  /  EFFECTS  /  TARGETS  /  COSTS"));
		Subtitle->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		HeaderTextColumn->AddChildToVerticalBox(Subtitle);

		NativeCount_Text = MakeRailText(*WidgetTree, TEXT("ActivityLogCount"), 8.0f, true, RailBrightGold);
		NativeCount_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* CountSlot = HeaderRow->AddChildToHorizontalBox(NativeCount_Text);
		CountSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		CountSlot->SetVerticalAlignment(VAlign_Center);

		USizeBox* DividerSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ActivityLogDividerSize"));
		DividerSize->SetHeightOverride(1.0f);
		UBorder* Divider = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActivityLogDivider"));
		Divider->SetBrushColor(FLinearColor(RailGold.R, RailGold.G, RailGold.B, 0.58f));
		DividerSize->SetContent(Divider);
		UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(DividerSize);
		DividerSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		DividerSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 5.0f));

		NativeScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ActivityLogScroll"));
		NativeScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
		NativeScrollBox->SetScrollbarThickness(FVector2D(4.0f, 4.0f));
		NativeScrollBox->SetScrollbarPadding(FMargin(2.0f, 0.0f, 0.0f, 0.0f));
		NativeScrollBox->SetAnimateWheelScrolling(true);
		NativeScrollBox->SetWheelScrollMultiplier(34.0f);
		UVerticalBoxSlot* ScrollSlot = Column->AddChildToVerticalBox(NativeScrollBox);
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		NativeEntryList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ActivityLogEntryList"));
		if (UScrollBoxSlot* EntryListSlot = Cast<UScrollBoxSlot>(NativeScrollBox->AddChild(NativeEntryList)))
		{
			// Scroll-box children otherwise keep their desired width, which caused
			// the old log to collapse into narrow centered cards.
			EntryListSlot->SetHorizontalAlignment(HAlign_Fill);
			EntryListSlot->SetVerticalAlignment(VAlign_Top);
		}
	}

	RefreshActivityEntries(true);
	return Super::RebuildWidget();
}

int32 UTCGActivityLogWidgetBase::AddActivityEntry(const FTCGActivityLogEntryData& InEntryData)
{
	if (IsDuplicateEvent(InEntryData))
	{
		for (const FTCGActivityLogEntryData& Existing : ActivityEntries)
		{
			if (Existing.EventSerial == InEntryData.EventSerial && Existing.Kind == InEntryData.Kind)
			{
				return Existing.EntryId;
			}
		}
		return INDEX_NONE;
	}

	FTCGActivityLogEntryData Entry = InEntryData;
	Entry.EntryId = NextEntryId++;
	// A grouped draw/event can expose several public cards without a separate
	// primary thumbnail. Keep the row clickable by using the newest public card
	// as its preview target; draw rendering still uses the full compact strip.
	if (!Entry.bHasCardData && !Entry.RelatedCardData.IsEmpty())
	{
		Entry.bHasCardData = true;
		Entry.CardData = Entry.RelatedCardData.Last();
	}
	ActivityEntries.Add(MoveTemp(Entry));
	while (ActivityEntries.Num() > MaximumEntryCount)
	{
		ActivityEntries.RemoveAt(0);
	}
	RefreshActivityEntries(true);
	return ActivityEntries.IsEmpty() ? INDEX_NONE : ActivityEntries.Last().EntryId;
}

void UTCGActivityLogWidgetBase::SetEntryActive(const int32 EntryId, const bool bActive)
{
	bool bChanged = false;
	for (FTCGActivityLogEntryData& Entry : ActivityEntries)
	{
		if (Entry.EntryId == EntryId && Entry.bActive != bActive)
		{
			Entry.bActive = bActive;
			bChanged = true;
			break;
		}
	}
	if (bChanged)
	{
		RefreshActivityEntries(false);
	}
}

void UTCGActivityLogWidgetBase::SetChainActive(const int32 ChainSerial, const bool bActive)
{
	if (ChainSerial == INDEX_NONE)
	{
		return;
	}
	bool bChanged = false;
	for (FTCGActivityLogEntryData& Entry : ActivityEntries)
	{
		if (Entry.ChainSerial == ChainSerial && Entry.bActive != bActive)
		{
			Entry.bActive = bActive;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		RefreshActivityEntries(false);
	}
}

void UTCGActivityLogWidgetBase::ClearAllActiveEntries()
{
	bool bChanged = false;
	for (FTCGActivityLogEntryData& Entry : ActivityEntries)
	{
		if (Entry.bActive)
		{
			Entry.bActive = false;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		RefreshActivityEntries(false);
	}
}

bool UTCGActivityLogWidgetBase::GetActivityEntry(
	const int32 EntryId,
	FTCGActivityLogEntryData& OutEntryData) const
{
	if (const FTCGActivityLogEntryData* Entry = ActivityEntries.FindByPredicate(
		[EntryId](const FTCGActivityLogEntryData& Candidate)
		{
			return Candidate.EntryId == EntryId;
		}))
	{
		OutEntryData = *Entry;
		return true;
	}
	return false;
}

void UTCGActivityLogWidgetBase::ClearActivityLog()
{
	ActivityEntries.Reset();
	NextEntryId = 1;
	RefreshActivityEntries(false);
}

void UTCGActivityLogWidgetBase::HandleEntryClicked(const int32 EntryId)
{
	FTCGActivityLogEntryData Entry;
	if (GetActivityEntry(EntryId, Entry) && Entry.bHasCardData)
	{
		OnCardSelected.Broadcast(EntryId);
	}
}

void UTCGActivityLogWidgetBase::RefreshActivityEntries(const bool bScrollToNewest)
{
	if (NativeCount_Text)
	{
		NativeCount_Text->SetText(FText::Format(
			NSLOCTEXT("TCGActivityLog", "EntryCount", "{0} EVENTS"),
			FText::AsNumber(ActivityEntries.Num())));
	}
	if (!NativeEntryList)
	{
		return;
	}

	NativeEntryList->ClearChildren();
	NativeEntryWidgets.Reset();
	if (ActivityEntries.IsEmpty())
	{
		UTextBlock* EmptyText = MakeRailText(
			*WidgetTree,
			TEXT("ActivityLogEmpty"),
			11.0f,
			false,
			RailInk);
		EmptyText->SetText(NSLOCTEXT(
			"TCGActivityLog",
			"Empty",
			"Phase changes, card plays, effects, and battles will appear here."));
		EmptyText->SetAutoWrapText(true);
		EmptyText->SetJustification(ETextJustify::Center);
		UVerticalBoxSlot* EmptySlot = NativeEntryList->AddChildToVerticalBox(EmptyText);
		EmptySlot->SetPadding(FMargin(18.0f, 28.0f));
		return;
	}

	for (const FTCGActivityLogEntryData& EntryData : ActivityEntries)
	{
		UTCGActivityLogEntryWidget* EntryWidget = CreateWidget<UTCGActivityLogEntryWidget>(
			GetOwningPlayer(),
			UTCGActivityLogEntryWidget::StaticClass());
		if (!EntryWidget)
		{
			continue;
		}
		EntryWidget->SetEntryData(EntryData);
		EntryWidget->OnEntryClicked.AddUniqueDynamic(this, &UTCGActivityLogWidgetBase::HandleEntryClicked);
		UVerticalBoxSlot* EntrySlot = NativeEntryList->AddChildToVerticalBox(EntryWidget);
		EntrySlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		EntrySlot->SetHorizontalAlignment(HAlign_Fill);
		// Phase rows receive a little air above them and become unmistakable group
		// dividers, while actions within the phase remain a tight visual sequence.
		EntrySlot->SetPadding(EntryData.Kind == ETCGActivityLogKind::Phase
			? FMargin(0.0f, 6.0f, 2.0f, 4.0f)
			: FMargin(0.0f, 0.0f, 2.0f, 2.0f));
		NativeEntryWidgets.Add(EntryWidget);
	}
	if (NativeScrollBox && bScrollToNewest)
	{
		NativeScrollBox->ScrollToEnd();
	}
}

bool UTCGActivityLogWidgetBase::IsDuplicateEvent(const FTCGActivityLogEntryData& Candidate) const
{
	if (Candidate.EventSerial == INDEX_NONE)
	{
		return false;
	}
	return ActivityEntries.ContainsByPredicate(
		[&Candidate](const FTCGActivityLogEntryData& Existing)
		{
			return Existing.EventSerial == Candidate.EventSerial && Existing.Kind == Candidate.Kind;
		});
}
