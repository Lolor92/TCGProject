#include "UI/TCGDeckBuilderWidget.h"

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetTree.h"
#include "Cards/TCG_CardDefinition.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "UI/TCGCardDetailWidgetBase.h"
#include "UI/TCGCardWidgetBase.h"

namespace
{
const FLinearColor BuilderInk(0.022f, 0.039f, 0.063f, 1.0f);
const FLinearColor BuilderSlate(0.050f, 0.086f, 0.130f, 0.95f);
const FLinearColor BuilderGlass(0.030f, 0.055f, 0.086f, 0.88f);
const FLinearColor BuilderRaisedGlass(0.073f, 0.112f, 0.158f, 0.94f);
const FLinearColor BuilderPaper(0.955f, 0.910f, 0.820f, 1.0f);
const FLinearColor BuilderMutedPaper(0.66f, 0.69f, 0.69f, 1.0f);
const FLinearColor BuilderGold(0.80f, 0.59f, 0.24f, 1.0f);
const FLinearColor BuilderBrightGold(0.95f, 0.77f, 0.39f, 1.0f);
const FLinearColor BuilderWarning(0.98f, 0.59f, 0.28f, 1.0f);
const FName CatalogDragContext(TEXT("Catalog"));
const FName MainDeckDragContext(TEXT("MainDeck"));
const FName ExtraDeckDragContext(TEXT("ExtraDeck"));

FSlateBrush MakeBuilderRoundedBrush(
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

FButtonStyle MakeBuilderButtonStyle()
{
	FButtonStyle Style;
	Style.SetNormal(MakeBuilderRoundedBrush(5.0f))
		.SetHovered(MakeBuilderRoundedBrush(
			5.0f,
			FVector2f::ZeroVector,
			FLinearColor(1.0f, 0.98f, 0.90f, 1.0f)))
		.SetPressed(MakeBuilderRoundedBrush(
			5.0f,
			FVector2f::ZeroVector,
			FLinearColor(0.78f, 0.78f, 0.78f, 1.0f)))
		.SetDisabled(MakeBuilderRoundedBrush(
			5.0f,
			FVector2f::ZeroVector,
			FLinearColor(0.31f, 0.34f, 0.37f, 0.68f)))
		.SetNormalPadding(FMargin(1.0f))
		.SetPressedPadding(FMargin(2.0f, 3.0f, 0.0f, 0.0f));
	return Style;
}

UTextBlock* MakeBuilderText(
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

void ConfigureBuilderCanvasSlot(
	UCanvasPanelSlot& CanvasSlot,
	const FVector2D& Position,
	const FVector2D& Size,
	const int32 ZOrder = 0)
{
	CanvasSlot.SetAnchors(FAnchors(0.0f, 0.0f));
	CanvasSlot.SetAlignment(FVector2D::ZeroVector);
	CanvasSlot.SetPosition(Position);
	CanvasSlot.SetSize(Size);
	CanvasSlot.SetZOrder(ZOrder);
}

UBorder* AddBuilderPanel(
	UWidgetTree& Tree,
	UCanvasPanel& Canvas,
	const FName Name,
	const FVector2D& Position,
	const FVector2D& Size,
	const float Padding = 14.0f)
{
	UBorder* Outer = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
	Outer->SetBrush(MakeBuilderRoundedBrush(9.0f));
	Outer->SetBrushColor(FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.78f));
	Outer->SetPadding(FMargin(2.0f));
	ConfigureBuilderCanvasSlot(*Canvas.AddChildToCanvas(Outer), Position, Size, 2);

	UBorder* Inner = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	Inner->SetBrush(MakeBuilderRoundedBrush(7.0f));
	Inner->SetBrushColor(BuilderGlass);
	Inner->SetPadding(FMargin(Padding));
	Outer->SetContent(Inner);
	return Inner;
}

UButton* MakeBuilderButton(
	UWidgetTree& Tree,
	const FName Name,
	const FText& Label,
	const FLinearColor& Background,
	const FLinearColor& Foreground = BuilderPaper,
	UTextBlock** OutLabel = nullptr)
{
	UButton* Button = Tree.ConstructWidget<UButton>(UButton::StaticClass(), Name);
	Button->SetStyle(MakeBuilderButtonStyle());
	Button->SetBackgroundColor(Background);

	UBorder* Padding = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
	Padding->SetBrushColor(FLinearColor::Transparent);
	Padding->SetPadding(FMargin(14.0f, 9.0f));
	Button->AddChild(Padding);

	UTextBlock* Text = MakeBuilderText(Tree, NAME_None, 12.0f, true, Foreground);
	Text->SetText(Label);
	Text->SetJustification(ETextJustify::Center);
	Padding->SetContent(Text);
	if (OutLabel)
	{
		*OutLabel = Text;
	}
	return Button;
}

FString GetElementString(const ETCGCardElement Element)
{
	switch (Element)
	{
	case ETCGCardElement::Fire:
		return TEXT("Fire");
	case ETCGCardElement::Wind:
		return TEXT("Wind");
	case ETCGCardElement::Earth:
		return TEXT("Earth");
	case ETCGCardElement::Water:
		return TEXT("Water");
	case ETCGCardElement::Light:
		return TEXT("Light");
	case ETCGCardElement::Dark:
		return TEXT("Dark");
	default:
		return TEXT("Unknown");
	}
}

FString GetKindString(const ETCGCardKind Kind)
{
	return Kind == ETCGCardKind::Support ? TEXT("Support") : TEXT("Unit");
}

bool TryParseTimingPrefix(
	const FString& FullRulesText,
	FString& OutTiming,
	FString& OutBody,
	ETCGUIEffectTimingStyle& OutStyle)
{
	const int32 ColonIndex = FullRulesText.Find(TEXT(":"), ESearchCase::CaseSensitive);
	if (ColonIndex == INDEX_NONE)
	{
		return false;
	}

	FString Prefix = FullRulesText.Left(ColonIndex);
	Prefix.TrimStartAndEndInline();
	const FString UpperPrefix = Prefix.ToUpper();
	if (UpperPrefix == TEXT("ON PLAY"))
	{
		OutTiming = TEXT("ON PLAY");
		OutStyle = ETCGUIEffectTimingStyle::OnPlay;
	}
	else if (UpperPrefix == TEXT("ON DEATH")
		|| UpperPrefix == TEXT("WHEN DESTROYED")
		|| UpperPrefix == TEXT("WHEN THIS UNIT IS DESTROYED"))
	{
		OutTiming = TEXT("ON DEATH");
		OutStyle = ETCGUIEffectTimingStyle::OnDeath;
	}
	else if (UpperPrefix == TEXT("PASSIVE"))
	{
		OutTiming = TEXT("PASSIVE");
		OutStyle = ETCGUIEffectTimingStyle::Passive;
	}
	else if (UpperPrefix == TEXT("DEATHWATCH"))
	{
		OutTiming = TEXT("DEATHWATCH");
		OutStyle = ETCGUIEffectTimingStyle::Deathwatch;
	}
	else if (UpperPrefix == TEXT("REACTION"))
	{
		OutTiming = TEXT("REACTION");
		OutStyle = ETCGUIEffectTimingStyle::Reaction;
	}
	else if (UpperPrefix == TEXT("AFTERBURN"))
	{
		OutTiming = TEXT("AFTERBURN");
		OutStyle = ETCGUIEffectTimingStyle::Afterburn;
	}
	else
	{
		return false;
	}

	OutBody = FullRulesText.Mid(ColonIndex + 1);
	OutBody.TrimStartAndEndInline();
	return true;
}

void ApplyTriggerTimingFallback(
	const FTCGCardEffectRef& Effect,
	FString& OutTiming,
	ETCGUIEffectTimingStyle& OutStyle,
	bool& bOutPassive)
{
	bOutPassive = Effect.bResolveImmediatelyAsPassive || Effect.bDisplayAsPassive;
	if (bOutPassive)
	{
		OutTiming = TEXT("PASSIVE");
		OutStyle = ETCGUIEffectTimingStyle::Passive;
		return;
	}

	switch (Effect.Trigger)
	{
	case ETCGEffectTrigger::OnPlay:
		OutTiming = TEXT("ON PLAY");
		OutStyle = ETCGUIEffectTimingStyle::OnPlay;
		break;
	case ETCGEffectTrigger::OnDestroyed:
	case ETCGEffectTrigger::OnDestroyedByBattle:
	case ETCGEffectTrigger::OnDestroyedByEffect:
		OutTiming = TEXT("ON DEATH");
		OutStyle = ETCGUIEffectTimingStyle::OnDeath;
		break;
	case ETCGEffectTrigger::None:
		// Triggerless authored markers such as Taunt are standalone keywords. Do
		// not incorrectly badge them as PASSIVE unless the asset says they are.
		break;
	default:
		break;
	}
}

bool DefinitionSortsBefore(
	const UTCG_CardDefinition* Left,
	const UTCG_CardDefinition* Right)
{
	if (!Left)
	{
		return false;
	}
	if (!Right)
	{
		return true;
	}
	if (Left->Cost != Right->Cost)
	{
		return Left->Cost < Right->Cost;
	}
	return Left->DisplayName.ToString().Compare(
		Right->DisplayName.ToString(), ESearchCase::IgnoreCase) < 0;
}
}

TSharedRef<SWidget> UTCGDeckBuilderWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		bUsingNativeLayout = true;
		SetVisibility(ESlateVisibility::Visible);

		UScaleBox* RootScale = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), TEXT("DeckBuilderRootScale"));
		RootScale->SetStretch(EStretch::ScaleToFit);
		RootScale->SetStretchDirection(EStretchDirection::Both);
		WidgetTree->RootWidget = RootScale;

		USizeBox* DesignSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), TEXT("DeckBuilderDesignSize"));
		DesignSize->SetWidthOverride(1920.0f);
		DesignSize->SetHeightOverride(1080.0f);
		RootScale->SetContent(DesignSize);

		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(
			UCanvasPanel::StaticClass(), TEXT("DeckBuilderCanvas"));
		DesignSize->SetContent(Canvas);

		UBorder* Backdrop = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderBackdrop"));
		Backdrop->SetBrush(MakeBuilderRoundedBrush(0.0f));
		Backdrop->SetBrushColor(FLinearColor(BuilderInk.R, BuilderInk.G, BuilderInk.B, 0.965f));
		Backdrop->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* BackdropSlot = Canvas->AddChildToCanvas(Backdrop);
		BackdropSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		BackdropSlot->SetOffsets(FMargin(0.0f));

		UBorder* HeaderPanel = AddBuilderPanel(
			*WidgetTree,
			*Canvas,
			TEXT("DeckBuilderHeaderPanel"),
			FVector2D(24.0f, 18.0f),
			FVector2D(1872.0f, 74.0f),
			14.0f);
		UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderHeaderRow"));
		HeaderPanel->SetContent(HeaderRow);

		UTextBlock* HeaderTitle = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderHeaderTitle"), 27.0f, true, BuilderPaper);
		HeaderTitle->SetText(NSLOCTEXT("TCGDeckBuilder", "HeaderTitle", "DECK BUILDER"));
		if (UHorizontalBoxSlot* ChildSlot = HeaderRow->AddChildToHorizontalBox(HeaderTitle))
		{
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}

		UTextBlock* HeaderSubtitle = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderHeaderSubtitle"), 11.0f, false, BuilderMutedPaper);
		HeaderSubtitle->SetText(NSLOCTEXT(
			"TCGDeckBuilder",
			"HeaderSubtitle",
			"  BUILD A 30-CARD MAIN DECK AND A 3-CARD EXTRA DECK"));
		if (UHorizontalBoxSlot* ChildSlot = HeaderRow->AddChildToHorizontalBox(HeaderSubtitle))
		{
			ChildSlot->SetVerticalAlignment(VAlign_Center);
			ChildSlot->SetPadding(FMargin(18.0f, 4.0f, 0.0f, 0.0f));
		}

		USpacer* HeaderSpacer = WidgetTree->ConstructWidget<USpacer>(
			USpacer::StaticClass(), TEXT("DeckBuilderHeaderSpacer"));
		if (UHorizontalBoxSlot* ChildSlot = HeaderRow->AddChildToHorizontalBox(HeaderSpacer))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		UTextBlock* HeaderRule = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderHeaderRule"), 12.0f, true, BuilderBrightGold);
		HeaderRule->SetText(NSLOCTEXT(
			"TCGDeckBuilder",
			"HeaderRule",
			"DRAG CARDS  /  RIGHT-CLICK FOR QUICK BUILD  /  MAX 3 COPIES"));
		if (UHorizontalBoxSlot* ChildSlot = HeaderRow->AddChildToHorizontalBox(HeaderRule))
		{
			ChildSlot->SetVerticalAlignment(VAlign_Center);
			ChildSlot->SetPadding(FMargin(12.0f, 0.0f));
		}

		// Left, upper: named local deck library. The editable name is deliberately
		// separate from the selector so NEW can remain an unsaved draft until Save.
		UBorder* LibraryPanel = AddBuilderPanel(
			*WidgetTree,
			*Canvas,
			TEXT("DeckBuilderLibraryPanel"),
			FVector2D(24.0f, 108.0f),
			FVector2D(340.0f, 176.0f),
			14.0f);
		UVerticalBox* LibraryColumn = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("DeckBuilderLibraryColumn"));
		LibraryPanel->SetContent(LibraryColumn);

		UHorizontalBox* LibraryHeader = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderLibraryHeader"));
		if (UVerticalBoxSlot* ChildSlot = LibraryColumn->AddChildToVerticalBox(LibraryHeader))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 5.0f));
		}
		UTextBlock* LibraryHeading = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderLibraryHeading"), 15.0f, true, BuilderBrightGold);
		LibraryHeading->SetText(NSLOCTEXT("TCGDeckBuilder", "LibraryHeading", "DECK LIBRARY"));
		LibraryHeader->AddChildToHorizontalBox(LibraryHeading);
		USpacer* LibraryHeaderSpacer = WidgetTree->ConstructWidget<USpacer>(
			USpacer::StaticClass(), NAME_None);
		if (UHorizontalBoxSlot* ChildSlot = LibraryHeader->AddChildToHorizontalBox(LibraryHeaderSpacer))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		NativeDeckLibraryCountText = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderLibraryCount"), 10.0f, true, BuilderMutedPaper);
		if (UHorizontalBoxSlot* ChildSlot = LibraryHeader->AddChildToHorizontalBox(NativeDeckLibraryCountText))
		{
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}

		UBorder* DeckNameFrame = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderNameFrame"));
		DeckNameFrame->SetBrush(MakeBuilderRoundedBrush(5.0f));
		DeckNameFrame->SetBrushColor(FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.55f));
		DeckNameFrame->SetPadding(FMargin(1.0f));
		if (UVerticalBoxSlot* ChildSlot = LibraryColumn->AddChildToVerticalBox(DeckNameFrame))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
		}
		NativeDeckNameBox = WidgetTree->ConstructWidget<UEditableTextBox>(
			UEditableTextBox::StaticClass(), TEXT("DeckBuilderNameBox"));
		NativeDeckNameBox->SetHintText(NSLOCTEXT(
			"TCGDeckBuilder", "DeckNameHint", "Enter a deck name..."));
		NativeDeckNameBox->SetText(FText::FromString(EditingDeckName));
		NativeDeckNameBox->SetForegroundColor(BuilderInk);
		NativeDeckNameBox->OnTextChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleDeckNameChanged);
		DeckNameFrame->SetContent(NativeDeckNameBox);

		NativeDeckSelector = WidgetTree->ConstructWidget<UComboBoxString>(
			UComboBoxString::StaticClass(), TEXT("DeckBuilderDeckSelector"));
		NativeDeckSelector->OnSelectionChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleDeckSelectionChanged);
		if (UVerticalBoxSlot* ChildSlot = LibraryColumn->AddChildToVerticalBox(NativeDeckSelector))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
		}

		UHorizontalBox* LibraryActions = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderLibraryActions"));
		LibraryColumn->AddChildToVerticalBox(LibraryActions);

		UButton* NewDeckButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderNewDeckButton"),
			NSLOCTEXT("TCGDeckBuilder", "NewDeck", "NEW"),
			BuilderGold,
			BuilderInk);
		NewDeckButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleNewDeckClicked);
		if (UHorizontalBoxSlot* ChildSlot = LibraryActions->AddChildToHorizontalBox(NewDeckButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 0.0f));
		}

		NativeDeleteDeckButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderDeleteDeckButton"),
			NSLOCTEXT("TCGDeckBuilder", "DeleteDeck", "DELETE"),
			FLinearColor(0.25f, 0.10f, 0.10f, 1.0f));
		NativeDeleteDeckButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleDeleteDeckClicked);
		if (UHorizontalBoxSlot* ChildSlot = LibraryActions->AddChildToHorizontalBox(NativeDeleteDeckButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f));
		}

		// Left, lower: the existing enlarged card-detail UI, keeping card
		// presentation consistent with the in-match inspector.
		UBorder* PreviewPanel = AddBuilderPanel(
			*WidgetTree,
			*Canvas,
			TEXT("DeckBuilderPreviewPanel"),
			FVector2D(24.0f, 300.0f),
			FVector2D(340.0f, 756.0f),
			17.0f);
		UVerticalBox* PreviewColumn = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("DeckBuilderPreviewColumn"));
		PreviewPanel->SetContent(PreviewColumn);

		UTextBlock* PreviewHeading = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderPreviewHeading"), 17.0f, true, BuilderBrightGold);
		PreviewHeading->SetText(NSLOCTEXT("TCGDeckBuilder", "PreviewHeading", "CARD PREVIEW"));
		PreviewColumn->AddChildToVerticalBox(PreviewHeading);

		UTextBlock* PreviewHint = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderPreviewHint"), 10.0f, false, BuilderMutedPaper);
		PreviewHint->SetText(NSLOCTEXT(
			"TCGDeckBuilder", "PreviewHint", "HOVER OR SELECT ANY CARD"));
		if (UVerticalBoxSlot* ChildSlot = PreviewColumn->AddChildToVerticalBox(PreviewHint))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 14.0f));
		}

		UScaleBox* PreviewScale = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), TEXT("DeckBuilderPreviewScale"));
		PreviewScale->SetStretch(EStretch::ScaleToFit);
		PreviewScale->SetStretchDirection(EStretchDirection::Both);
		if (UVerticalBoxSlot* ChildSlot = PreviewColumn->AddChildToVerticalBox(PreviewScale))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetVerticalAlignment(VAlign_Fill);
		}
		NativeCardPreview = WidgetTree->ConstructWidget<UTCGCardDetailWidgetBase>(
			UTCGCardDetailWidgetBase::StaticClass(), TEXT("DeckBuilderCardPreview"));
		PreviewScale->SetContent(NativeCardPreview);

		UTextBlock* PreviewFooter = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderPreviewFooter"), 10.0f, false, BuilderMutedPaper);
		PreviewFooter->SetText(NSLOCTEXT(
			"TCGDeckBuilder",
			"PreviewFooter",
			"LEFT-CLICK TO PREVIEW  /  RIGHT-CLICK OR DRAG OUT TO REMOVE"));
		PreviewFooter->SetJustification(ETextJustify::Center);
		PreviewFooter->SetAutoWrapText(true);
		if (UVerticalBoxSlot* ChildSlot = PreviewColumn->AddChildToVerticalBox(PreviewFooter))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetPadding(FMargin(0.0f, 13.0f, 0.0f, 0.0f));
		}

		// Center: fixed 3x10 main-deck slots and a centered row of three Extra slots.
		UBorder* DeckPanel = AddBuilderPanel(
			*WidgetTree,
			*Canvas,
			TEXT("DeckBuilderDeckPanel"),
			FVector2D(380.0f, 108.0f),
			FVector2D(945.0f, 948.0f),
			12.0f);
		UCanvasPanel* DeckCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(
			UCanvasPanel::StaticClass(), TEXT("DeckBuilderDeckCanvas"));
		DeckPanel->SetContent(DeckCanvas);

		UTextBlock* MainHeading = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderMainHeading"), 17.0f, true, BuilderPaper);
		MainHeading->SetText(NSLOCTEXT("TCGDeckBuilder", "MainHeading", "MAIN DECK"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(MainHeading),
			FVector2D(8.0f, 0.0f), FVector2D(300.0f, 34.0f));

		NativeMainCountText = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderMainCount"), 16.0f, true, BuilderBrightGold);
		NativeMainCountText->SetJustification(ETextJustify::Right);
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(NativeMainCountText),
			FVector2D(720.0f, 0.0f), FVector2D(175.0f, 34.0f));

		UBorder* MainRule = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderMainRule"));
		MainRule->SetBrushColor(FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.70f));
		MainRule->SetVisibility(ESlateVisibility::HitTestInvisible);
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(MainRule),
			FVector2D(8.0f, 34.0f), FVector2D(887.0f, 2.0f));

		NativeMainDeckGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(
			UUniformGridPanel::StaticClass(), TEXT("DeckBuilderMainGrid"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(NativeMainDeckGrid),
			FVector2D(6.0f, 45.0f), FVector2D(891.0f, 402.0f));

		UTextBlock* MainHint = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderMainHint"), 10.0f, false, BuilderMutedPaper);
		MainHint->SetText(NSLOCTEXT(
			"TCGDeckBuilder",
			"MainHint",
			"DROP COST 0-3 HERE  /  DRAG BETWEEN DECKS OR OUT TO REMOVE"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(MainHint),
			FVector2D(8.0f, 448.0f), FVector2D(500.0f, 24.0f));

		UTextBlock* ExtraHeading = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderExtraHeading"), 16.0f, true, BuilderPaper);
		ExtraHeading->SetText(NSLOCTEXT("TCGDeckBuilder", "ExtraHeading", "EXTRA DECK"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(ExtraHeading),
			FVector2D(8.0f, 480.0f), FVector2D(300.0f, 32.0f));

		NativeExtraCountText = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderExtraCount"), 15.0f, true, BuilderBrightGold);
		NativeExtraCountText->SetJustification(ETextJustify::Right);
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(NativeExtraCountText),
			FVector2D(720.0f, 480.0f), FVector2D(175.0f, 32.0f));

		NativeExtraDeckGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(
			UUniformGridPanel::StaticClass(), TEXT("DeckBuilderExtraGrid"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(NativeExtraDeckGrid),
			FVector2D(255.0f, 518.0f), FVector2D(383.0f, 178.0f));

		UBorder* ActionRule = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderActionRule"));
		ActionRule->SetBrushColor(FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.42f));
		ActionRule->SetVisibility(ESlateVisibility::HitTestInvisible);
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(ActionRule),
			FVector2D(8.0f, 710.0f), FVector2D(887.0f, 1.0f));

		NativeSelectedCardText = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderSelectedCard"), 12.0f, true, BuilderPaper);
		NativeSelectedCardText->SetText(NSLOCTEXT(
			"TCGDeckBuilder", "NoSelection", "NO CARD SELECTED"));
		NativeSelectedCardText->SetAutoWrapText(true);
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(NativeSelectedCardText),
			FVector2D(10.0f, 724.0f), FVector2D(515.0f, 42.0f));

		UHorizontalBox* AddButtons = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderAddButtons"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(AddButtons),
			FVector2D(535.0f, 718.0f), FVector2D(360.0f, 48.0f));

		NativeAddMainButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderAddMainButton"),
			NSLOCTEXT("TCGDeckBuilder", "AddMain", "ADD MAIN"),
			BuilderGold,
			BuilderInk);
		NativeAddMainButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleAddMainClicked);
		if (UHorizontalBoxSlot* ChildSlot = AddButtons->AddChildToHorizontalBox(NativeAddMainButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 5.0f, 0.0f));
		}

		NativeAddExtraButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderAddExtraButton"),
			NSLOCTEXT("TCGDeckBuilder", "AddExtra", "ADD EXTRA"),
			BuilderSlate);
		NativeAddExtraButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleAddExtraClicked);
		if (UHorizontalBoxSlot* ChildSlot = AddButtons->AddChildToHorizontalBox(NativeAddExtraButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(5.0f, 0.0f, 0.0f, 0.0f));
		}

		UBorder* StatusPanel = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderStatusPanel"));
		StatusPanel->SetBrush(MakeBuilderRoundedBrush(5.0f));
		StatusPanel->SetBrushColor(BuilderRaisedGlass);
		StatusPanel->SetPadding(FMargin(12.0f, 9.0f));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(StatusPanel),
			FVector2D(8.0f, 777.0f), FVector2D(887.0f, 52.0f));

		NativeStatusText = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderStatusText"), 11.0f, true, BuilderPaper);
		NativeStatusText->SetAutoWrapText(true);
		NativeStatusText->SetJustification(ETextJustify::Center);
		StatusPanel->SetContent(NativeStatusText);

		UHorizontalBox* BottomButtons = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderBottomButtons"));
		ConfigureBuilderCanvasSlot(
			*DeckCanvas->AddChildToCanvas(BottomButtons),
			FVector2D(8.0f, 842.0f), FVector2D(887.0f, 54.0f));

		NativeBackButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderBackButton"),
			NSLOCTEXT("TCGDeckBuilder", "Back", "BACK"),
			BuilderSlate);
		NativeBackButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleBackClicked);
		if (UHorizontalBoxSlot* ChildSlot = BottomButtons->AddChildToHorizontalBox(NativeBackButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 5.0f, 0.0f));
		}

		NativeClearButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderClearButton"),
			NSLOCTEXT("TCGDeckBuilder", "Clear", "CLEAR DECK"),
			FLinearColor(0.25f, 0.10f, 0.10f, 1.0f));
		NativeClearButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleClearClicked);
		if (UHorizontalBoxSlot* ChildSlot = BottomButtons->AddChildToHorizontalBox(NativeClearButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(5.0f));
		}

		UTextBlock* SaveButtonText = nullptr;
		NativeSaveButton = MakeBuilderButton(
			*WidgetTree,
			TEXT("DeckBuilderSaveButton"),
			NSLOCTEXT("TCGDeckBuilder", "Save", "SAVE DECK"),
			BuilderBrightGold,
			BuilderInk,
			&SaveButtonText);
		NativeSaveButtonText = SaveButtonText;
		NativeSaveButton->OnClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleSaveClicked);
		if (UHorizontalBoxSlot* ChildSlot = BottomButtons->AddChildToHorizontalBox(NativeSaveButton))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetPadding(FMargin(5.0f, 0.0f, 0.0f, 0.0f));
		}

		// Right: searchable/filterable card catalog.
		UBorder* CatalogPanel = AddBuilderPanel(
			*WidgetTree,
			*Canvas,
			TEXT("DeckBuilderCatalogPanel"),
			FVector2D(1341.0f, 108.0f),
			FVector2D(555.0f, 948.0f),
			15.0f);
		UVerticalBox* CatalogColumn = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("DeckBuilderCatalogColumn"));
		CatalogPanel->SetContent(CatalogColumn);

		UHorizontalBox* CatalogHeader = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderCatalogHeader"));
		if (UVerticalBoxSlot* ChildSlot = CatalogColumn->AddChildToVerticalBox(CatalogHeader))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
		}
		UTextBlock* CatalogHeading = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderCatalogHeading"), 17.0f, true, BuilderPaper);
		CatalogHeading->SetText(NSLOCTEXT("TCGDeckBuilder", "CatalogHeading", "CARD CATALOG"));
		CatalogHeader->AddChildToHorizontalBox(CatalogHeading);

		USpacer* CatalogHeaderSpacer = WidgetTree->ConstructWidget<USpacer>(
			USpacer::StaticClass(), NAME_None);
		if (UHorizontalBoxSlot* ChildSlot = CatalogHeader->AddChildToHorizontalBox(CatalogHeaderSpacer))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		NativeCatalogCountText = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderCatalogCount"), 11.0f, true, BuilderBrightGold);
		if (UHorizontalBoxSlot* ChildSlot = CatalogHeader->AddChildToHorizontalBox(NativeCatalogCountText))
		{
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}

		UBorder* SearchFrame = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderSearchFrame"));
		SearchFrame->SetBrush(MakeBuilderRoundedBrush(5.0f));
		SearchFrame->SetBrushColor(FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.48f));
		SearchFrame->SetPadding(FMargin(1.0f));
		if (UVerticalBoxSlot* ChildSlot = CatalogColumn->AddChildToVerticalBox(SearchFrame))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
		}

		NativeSearchBox = WidgetTree->ConstructWidget<UEditableTextBox>(
			UEditableTextBox::StaticClass(), TEXT("DeckBuilderSearchBox"));
		NativeSearchBox->SetHintText(NSLOCTEXT(
			"TCGDeckBuilder", "SearchHint", "Search name, ID, or trait..."));
		NativeSearchBox->SetForegroundColor(BuilderInk);
		NativeSearchBox->OnTextChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleSearchTextChanged);
		SearchFrame->SetContent(NativeSearchBox);

		UTextBlock* FilterHeading = MakeBuilderText(
			*WidgetTree, TEXT("DeckBuilderFilterHeading"), 10.0f, true, BuilderMutedPaper);
		FilterHeading->SetText(NSLOCTEXT(
			"TCGDeckBuilder",
			"Filters",
			"FILTERS  /  RIGHT-CLICK A CARD TO QUICK-ADD"));
		if (UVerticalBoxSlot* ChildSlot = CatalogColumn->AddChildToVerticalBox(FilterHeading))
		{
			ChildSlot->SetPadding(FMargin(1.0f, 0.0f, 0.0f, 5.0f));
		}

		UHorizontalBox* FilterRow = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("DeckBuilderFilterRow"));
		if (UVerticalBoxSlot* ChildSlot = CatalogColumn->AddChildToVerticalBox(FilterRow))
		{
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
		}

		NativeElementFilter = WidgetTree->ConstructWidget<UComboBoxString>(
			UComboBoxString::StaticClass(), TEXT("DeckBuilderElementFilter"));
		NativeElementFilter->AddOption(TEXT("All Elements"));
		NativeElementFilter->AddOption(TEXT("Fire"));
		NativeElementFilter->AddOption(TEXT("Wind"));
		NativeElementFilter->AddOption(TEXT("Earth"));
		NativeElementFilter->AddOption(TEXT("Water"));
		NativeElementFilter->AddOption(TEXT("Light"));
		NativeElementFilter->AddOption(TEXT("Dark"));
		NativeElementFilter->SetSelectedOption(SelectedElementFilter);
		NativeElementFilter->OnSelectionChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleElementFilterChanged);
		if (UHorizontalBoxSlot* ChildSlot = FilterRow->AddChildToHorizontalBox(NativeElementFilter))
		{
			FSlateChildSize ElementFilterSize(ESlateSizeRule::Fill);
			ElementFilterSize.Value = 1.22f;
			ChildSlot->SetSize(ElementFilterSize);
			ChildSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 0.0f));
		}

		NativeCostFilter = WidgetTree->ConstructWidget<UComboBoxString>(
			UComboBoxString::StaticClass(), TEXT("DeckBuilderCostFilter"));
		NativeCostFilter->AddOption(TEXT("All Costs"));
		NativeCostFilter->AddOption(TEXT("0"));
		NativeCostFilter->AddOption(TEXT("1"));
		NativeCostFilter->AddOption(TEXT("2"));
		NativeCostFilter->AddOption(TEXT("3"));
		NativeCostFilter->AddOption(TEXT("4+"));
		NativeCostFilter->SetSelectedOption(SelectedCostFilter);
		NativeCostFilter->OnSelectionChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleCostFilterChanged);
		if (UHorizontalBoxSlot* ChildSlot = FilterRow->AddChildToHorizontalBox(NativeCostFilter))
		{
			FSlateChildSize CostFilterSize(ESlateSizeRule::Fill);
			CostFilterSize.Value = 0.88f;
			ChildSlot->SetSize(CostFilterSize);
			ChildSlot->SetPadding(FMargin(4.0f));
		}

		NativeTypeFilter = WidgetTree->ConstructWidget<UComboBoxString>(
			UComboBoxString::StaticClass(), TEXT("DeckBuilderTypeFilter"));
		NativeTypeFilter->AddOption(TEXT("All Types"));
		NativeTypeFilter->AddOption(TEXT("Unit"));
		NativeTypeFilter->AddOption(TEXT("Support"));
		NativeTypeFilter->SetSelectedOption(SelectedTypeFilter);
		NativeTypeFilter->OnSelectionChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleTypeFilterChanged);
		if (UHorizontalBoxSlot* ChildSlot = FilterRow->AddChildToHorizontalBox(NativeTypeFilter))
		{
			FSlateChildSize TypeFilterSize(ESlateSizeRule::Fill);
			TypeFilterSize.Value = 0.90f;
			ChildSlot->SetSize(TypeFilterSize);
			ChildSlot->SetPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f));
		}

		UBorder* CatalogWell = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("DeckBuilderCatalogWell"));
		CatalogWell->SetBrush(MakeBuilderRoundedBrush(5.0f));
		CatalogWell->SetBrushColor(FLinearColor(BuilderInk.R, BuilderInk.G, BuilderInk.B, 0.70f));
		CatalogWell->SetPadding(FMargin(6.0f));
		if (UVerticalBoxSlot* ChildSlot = CatalogColumn->AddChildToVerticalBox(CatalogWell))
		{
			ChildSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ChildSlot->SetHorizontalAlignment(HAlign_Fill);
			ChildSlot->SetVerticalAlignment(VAlign_Fill);
		}

		NativeCatalogScroll = WidgetTree->ConstructWidget<UScrollBox>(
			UScrollBox::StaticClass(), TEXT("DeckBuilderCatalogScroll"));
		NativeCatalogScroll->SetOrientation(EOrientation::Orient_Vertical);
		NativeCatalogScroll->SetScrollBarVisibility(ESlateVisibility::Visible);
		CatalogWell->SetContent(NativeCatalogScroll);

		NativeCatalogGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(
			UUniformGridPanel::StaticClass(), TEXT("DeckBuilderCatalogGrid"));
		if (UScrollBoxSlot* GridSlot = Cast<UScrollBoxSlot>(
			NativeCatalogScroll->AddChild(NativeCatalogGrid)))
		{
			// Fill the well so four fixed-aspect cards are distributed across its
			// width instead of leaving two large empty gutters at the sides.
			GridSlot->SetHorizontalAlignment(HAlign_Fill);
		}
	}

	return Super::RebuildWidget();
}

void UTCGDeckBuilderWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshDeckLibraryControls();
	ApplyCatalogFilters();
	RebuildDeckGrids();
	RefreshSelectedPreview();
	UpdateDefaultStatusFromDeck();
	RefreshCountsAndActions();
}

bool UTCGDeckBuilderWidget::NativeOnDrop(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	UTCGCardWidgetBase* DraggedCard = InOperation
		? Cast<UTCGCardWidgetBase>(InOperation->Payload)
		: nullptr;
	if (!DraggedCard || !InOperation)
	{
		return Super::NativeOnDrop(InGeometry, InDragDropEvent, InOperation);
	}

	const FName SourceContext(*InOperation->Tag);
	const bool bRecognizedContext = SourceContext == CatalogDragContext
		|| SourceContext == MainDeckDragContext
		|| SourceContext == ExtraDeckDragContext;
	if (!bRecognizedContext)
	{
		return Super::NativeOnDrop(InGeometry, InDragDropEvent, InOperation);
	}

	const bool bDroppedOverMain = NativeMainDeckGrid
		&& NativeMainDeckGrid->GetCachedGeometry().IsUnderLocation(
			InDragDropEvent.GetScreenSpacePosition());
	const bool bDroppedOverExtra = NativeExtraDeckGrid
		&& NativeExtraDeckGrid->GetCachedGeometry().IsUnderLocation(
			InDragDropEvent.GetScreenSpacePosition());
	const FName CardDefinitionId = DraggedCard->GetCardData().CardDefinitionId;
	const int32 SourceDeckIndex = DraggedCard->GetCardData().HandIndex;
	if (CardDefinitionId.IsNone())
	{
		StatusMessage = NSLOCTEXT(
			"TCGDeckBuilder", "DroppedCardMissingId", "That card has no usable deck ID.");
		RefreshCountsAndActions();
		return true;
	}

	SelectedCardDefinitionId = CardDefinitionId;
	if (SourceContext == CatalogDragContext)
	{
		if (bDroppedOverMain || bDroppedOverExtra)
		{
			FText ResultMessage;
			if (TryAddCardToDeck(CardDefinitionId, bDroppedOverExtra, ResultMessage))
			{
				StatusMessage = ResultMessage;
				FinishDeckMutation();
			}
			else
			{
				StatusMessage = ResultMessage;
				RefreshSelectedPreview();
				RefreshCountsAndActions();
			}
		}
		else
		{
			RefreshSelectedPreview();
			RefreshCountsAndActions();
		}
		return true;
	}

	const bool bSourceIsExtra = SourceContext == ExtraDeckDragContext;
	const bool bDroppedInSourceSection = bSourceIsExtra
		? bDroppedOverExtra
		: bDroppedOverMain;
	if (bDroppedInSourceSection)
	{
		RefreshSelectedPreview();
		RebuildCatalogGrid();
		RefreshCountsAndActions();
		return true;
	}

	FName RemovedCardId = NAME_None;
	FText RemoveMessage;
	if (!TryRemoveCardFromDeck(
		SourceDeckIndex,
		bSourceIsExtra,
		RemovedCardId,
		RemoveMessage))
	{
		StatusMessage = RemoveMessage;
		RefreshCountsAndActions();
		return true;
	}

	const bool bDroppedInOtherSection = bSourceIsExtra
		? bDroppedOverMain
		: bDroppedOverExtra;
	if (bDroppedInOtherSection)
	{
		FText AddMessage;
		const bool bTargetIsExtra = !bSourceIsExtra;
		if (TryAddCardToDeck(RemovedCardId, bTargetIsExtra, AddMessage))
		{
			const UTCG_CardDefinition* Definition = FindDefinitionById(RemovedCardId);
			StatusMessage = FText::Format(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"MovedDeckCard",
					"Moved {0} to {1}."),
				Definition ? Definition->DisplayName : FText::FromName(RemovedCardId),
				bTargetIsExtra
					? NSLOCTEXT("TCGDeckBuilder", "ExtraDeckLabel", "Extra Deck")
					: NSLOCTEXT("TCGDeckBuilder", "MainDeckLabel", "Main Deck"));
		}
		else
		{
			// Moving is transactional: a failed destination check restores the
			// source copy at its original position.
			TArray<FName>& SourceDeck = bSourceIsExtra
				? ExtraDeckCardIds
				: MainDeckCardIds;
			SourceDeck.Insert(
				RemovedCardId,
				FMath::Clamp(SourceDeckIndex, 0, SourceDeck.Num()));
			StatusMessage = AddMessage;
		}
	}
	else
	{
		StatusMessage = RemoveMessage;
	}

	FinishDeckMutation();
	return true;
}

void UTCGDeckBuilderWidget::SetCatalog(const TArray<UTCG_CardDefinition*>& InCatalog)
{
	Catalog.Reset();
	TSet<FName> SeenIds;
	for (UTCG_CardDefinition* Definition : InCatalog)
	{
		if (!IsValid(Definition)
			|| Definition->CardDefinitionId.IsNone()
			|| SeenIds.Contains(Definition->CardDefinitionId))
		{
			continue;
		}

		SeenIds.Add(Definition->CardDefinitionId);
		Catalog.Add(Definition);
	}

	// A compact insertion sort avoids pointer-wrapper comparator surprises and
	// gives every catalog refresh a stable Cost-then-name order.
	for (int32 Index = 1; Index < Catalog.Num(); ++Index)
	{
		const TObjectPtr<UTCG_CardDefinition> Item = Catalog[Index];
		int32 Destination = Index;
		while (Destination > 0
			&& DefinitionSortsBefore(Item.Get(), Catalog[Destination - 1].Get()))
		{
			Catalog[Destination] = Catalog[Destination - 1];
			--Destination;
		}
		Catalog[Destination] = Item;
	}

	if (!SelectedCardDefinitionId.IsNone()
		&& !FindDefinitionById(SelectedCardDefinitionId))
	{
		SelectedCardDefinitionId = NAME_None;
	}

	ApplyCatalogFilters();
	RebuildDeckGrids();
	RefreshSelectedPreview();
	UpdateDefaultStatusFromDeck();
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::SetDeck(
	const TArray<FName>& InMainDeckCardIds,
	const TArray<FName>& InExtraDeckCardIds)
{
	MainDeckCardIds.Reset();
	for (const FName CardId : InMainDeckCardIds)
	{
		if (!CardId.IsNone() && MainDeckCardIds.Num() < MainDeckCapacity)
		{
			MainDeckCardIds.Add(CardId);
		}
	}

	ExtraDeckCardIds.Reset();
	for (const FName CardId : InExtraDeckCardIds)
	{
		if (!CardId.IsNone() && ExtraDeckCardIds.Num() < ExtraDeckCapacity)
		{
			ExtraDeckCardIds.Add(CardId);
		}
	}

	RebuildDeckGrids();
	UpdateDefaultStatusFromDeck();
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::SetDeckLibrary(
	const TArray<FString>& InDeckNames,
	const FString& InSelectedDeckName)
{
	DeckLibraryNames.Reset();
	for (const FString& Name : InDeckNames)
	{
		const FString TrimmedName = Name.TrimStartAndEnd();
		if (TrimmedName.IsEmpty())
		{
			continue;
		}

		const bool bAlreadyPresent = DeckLibraryNames.ContainsByPredicate(
			[&TrimmedName](const FString& ExistingName)
			{
				return ExistingName.Equals(TrimmedName, ESearchCase::IgnoreCase);
			});
		if (!bAlreadyPresent)
		{
			DeckLibraryNames.Add(TrimmedName);
		}
	}

	ActiveSavedDeckName.Reset();
	for (const FString& Name : DeckLibraryNames)
	{
		if (Name.Equals(InSelectedDeckName.TrimStartAndEnd(), ESearchCase::IgnoreCase))
		{
			ActiveSavedDeckName = Name;
			break;
		}
	}
	RefreshDeckLibraryControls();
}

void UTCGDeckBuilderWidget::SetEditingDeck(
	const FString& InDeckName,
	const TArray<FName>& InMainDeckCardIds,
	const TArray<FName>& InExtraDeckCardIds,
	const bool bInIsSavedDeck)
{
	EditingDeckName = InDeckName.TrimStartAndEnd();
	if (EditingDeckName.IsEmpty())
	{
		EditingDeckName = MakeUniqueDraftName();
	}
	ActiveSavedDeckName = bInIsSavedDeck ? EditingDeckName : FString();

	bUpdatingDeckLibraryControls = true;
	if (NativeDeckNameBox)
	{
		NativeDeckNameBox->SetText(FText::FromString(EditingDeckName));
	}
	bUpdatingDeckLibraryControls = false;

	SetDeck(InMainDeckCardIds, InExtraDeckCardIds);
	RefreshDeckLibraryControls();
}

void UTCGDeckBuilderWidget::BeginNewDeckDraft()
{
	SetEditingDeck(MakeUniqueDraftName(), TArray<FName>(), TArray<FName>(), false);
	SelectedCardDefinitionId = NAME_None;
	StatusMessage = NSLOCTEXT(
		"TCGDeckBuilder",
		"NewDeckDraftStatus",
		"NEW DECK  -  GIVE IT A NAME, BUILD 30 MAIN + 3 EXTRA, THEN SAVE");
	RefreshSelectedPreview();
	RefreshCountsAndActions();
}

FString UTCGDeckBuilderWidget::GetDeckName() const
{
	FString Result = NativeDeckNameBox
		? NativeDeckNameBox->GetText().ToString()
		: EditingDeckName;
	Result.TrimStartAndEndInline();
	return Result;
}

void UTCGDeckBuilderWidget::SetStatusMessage(FText InStatusMessage)
{
	StatusMessage = MoveTemp(InStatusMessage);
	RefreshCountsAndActions();
}

bool UTCGDeckBuilderWidget::IsDeckComplete() const
{
	return ValidateDeck(nullptr);
}

FTCGCardWidgetData UTCGDeckBuilderWidget::BuildCardDataFromDefinition(
	const UTCG_CardDefinition* Definition,
	const int32 PresentationIndex) const
{
	FTCGCardWidgetData CardData;
	if (!Definition)
	{
		return CardData;
	}

	CardData.CardDefinitionId = Definition->CardDefinitionId;
	CardData.CardName = Definition->DisplayName.IsEmpty()
		? FText::FromName(Definition->CardDefinitionId)
		: Definition->DisplayName;
	CardData.CardArt = Definition->CardArt.Get();
	if (!CardData.CardArt && !Definition->CardArt.IsNull())
	{
		CardData.CardArt = Definition->CardArt.LoadSynchronous();
	}
	CardData.Attack = Definition->BaseAttack;
	CardData.PrintedAttack = Definition->BaseAttack;
	const int32 PrintedDefense = Definition->BaseDefense > 0
		? Definition->BaseDefense
		: FMath::Max(1, Definition->BaseAttack);
	CardData.Defense = PrintedDefense;
	CardData.PrintedDefense = PrintedDefense;
	CardData.Cost = Definition->Cost;
	CardData.Element = FName(*GetElementString(Definition->Element));
	CardData.HandIndex = PresentationIndex;
	CardData.SourceObject = const_cast<UTCG_CardDefinition*>(Definition);
	CardData.ZoneLabel = NSLOCTEXT("TCGDeckBuilder", "CatalogZone", "Deck Builder");
	CardData.bIsTopCard = true;
	CardData.bIsFaceDown = false;
	CardData.bIsPlayable = false;

	for (const FTCGCardEffectRef& Effect : Definition->Effects)
	{
		FTCGUIEffectLine Line;
		Line.EffectName = Effect.DisplayName;
		Line.TriggerName = Effect.EffectId;
		const FText FullRulesText = !Effect.RulesText.IsEmpty()
			? Effect.RulesText
			: Definition->Description;
		Line.EffectText = FullRulesText;

		FString RulesString = FullRulesText.ToString();
		RulesString.ReplaceInline(TEXT("\r"), TEXT(""));
		RulesString.TrimStartAndEndInline();
		FString Timing;
		FString Body;
		ETCGUIEffectTimingStyle Style = ETCGUIEffectTimingStyle::Other;
		const bool bParsedTiming = TryParseTimingPrefix(RulesString, Timing, Body, Style);
		bool bPassive = false;
		if (!bParsedTiming)
		{
			Body = RulesString;
			ApplyTriggerTimingFallback(Effect, Timing, Style, bPassive);
		}
		else
		{
			bPassive = Style == ETCGUIEffectTimingStyle::Passive;
		}

		Line.TimingText = FText::FromString(Timing);
		Line.TimingStyle = Style;
		Line.bPassive = bPassive;
		Line.LeadText = FText::FromString(Body);
		CardData.Effects.Add(MoveTemp(Line));
	}

	if (CardData.Effects.IsEmpty() && !Definition->Description.IsEmpty())
	{
		FTCGUIEffectLine& DescriptionLine = CardData.Effects.AddDefaulted_GetRef();
		DescriptionLine.EffectText = Definition->Description;
		DescriptionLine.LeadText = Definition->Description;
	}

	return CardData;
}

UTCG_CardDefinition* UTCGDeckBuilderWidget::FindDefinitionById(
	const FName CardDefinitionId) const
{
	if (CardDefinitionId.IsNone())
	{
		return nullptr;
	}

	for (UTCG_CardDefinition* Definition : Catalog)
	{
		if (IsValid(Definition) && Definition->CardDefinitionId == CardDefinitionId)
		{
			return Definition;
		}
	}
	return nullptr;
}

int32 UTCGDeckBuilderWidget::GetCombinedCopyCount(const FName CardDefinitionId) const
{
	int32 CopyCount = 0;
	for (const FName MainCardId : MainDeckCardIds)
	{
		CopyCount += MainCardId == CardDefinitionId ? 1 : 0;
	}
	for (const FName ExtraCardId : ExtraDeckCardIds)
	{
		CopyCount += ExtraCardId == CardDefinitionId ? 1 : 0;
	}
	return CopyCount;
}

bool UTCGDeckBuilderWidget::ValidateDeck(FText* OutReason) const
{
	auto Fail = [OutReason](const FText& Reason)
	{
		if (OutReason)
		{
			*OutReason = Reason;
		}
		return false;
	};

	if (MainDeckCardIds.Num() != MainDeckCapacity)
	{
		return Fail(FText::Format(
			NSLOCTEXT(
				"TCGDeckBuilder",
				"MainIncomplete",
				"Main Deck needs exactly {0} cards ({1}/{0})."),
			FText::AsNumber(MainDeckCapacity),
			FText::AsNumber(MainDeckCardIds.Num())));
	}
	if (ExtraDeckCardIds.Num() != ExtraDeckCapacity)
	{
		return Fail(FText::Format(
			NSLOCTEXT(
				"TCGDeckBuilder",
				"ExtraIncomplete",
				"Extra Deck needs exactly {0} cards ({1}/{0})."),
			FText::AsNumber(ExtraDeckCapacity),
			FText::AsNumber(ExtraDeckCardIds.Num())));
	}

	TMap<FName, int32> CopyCounts;
	for (const FName CardId : MainDeckCardIds)
	{
		const UTCG_CardDefinition* Definition = FindDefinitionById(CardId);
		if (!Definition)
		{
			return Fail(FText::Format(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"MissingMainDefinition",
					"Main Deck contains an unavailable card: {0}."),
				FText::FromName(CardId)));
		}
		if (Definition->Cost >= 4)
		{
			return Fail(FText::Format(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"HighCostMainCard",
					"{0} costs {1}; Main Deck cards must cost 0-3."),
				Definition->DisplayName,
				FText::AsNumber(Definition->Cost)));
		}
		++CopyCounts.FindOrAdd(CardId);
	}

	for (const FName CardId : ExtraDeckCardIds)
	{
		const UTCG_CardDefinition* Definition = FindDefinitionById(CardId);
		if (!Definition)
		{
			return Fail(FText::Format(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"MissingExtraDefinition",
					"Extra Deck contains an unavailable card: {0}."),
				FText::FromName(CardId)));
		}
		++CopyCounts.FindOrAdd(CardId);
	}

	for (const TPair<FName, int32>& Pair : CopyCounts)
	{
		if (Pair.Value > MaximumCopiesPerCard)
		{
			const UTCG_CardDefinition* Definition = FindDefinitionById(Pair.Key);
			return Fail(FText::Format(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"TooManyCopies",
					"{0} has {1} copies across both decks; the maximum is {2}."),
				Definition ? Definition->DisplayName : FText::FromName(Pair.Key),
				FText::AsNumber(Pair.Value),
				FText::AsNumber(MaximumCopiesPerCard)));
		}
	}

	if (OutReason)
	{
		*OutReason = NSLOCTEXT(
			"TCGDeckBuilder", "DeckValid", "Deck is complete and ready to save.");
	}
	return true;
}

void UTCGDeckBuilderWidget::ApplyCatalogFilters()
{
	FilteredCatalog.Reset();
	FString TrimmedSearch = SearchFilter;
	TrimmedSearch.TrimStartAndEndInline();

	for (UTCG_CardDefinition* Definition : Catalog)
	{
		if (!IsValid(Definition))
		{
			continue;
		}

		if (!SelectedElementFilter.Equals(TEXT("All Elements"))
			&& !SelectedElementFilter.Equals(
				GetElementString(Definition->Element), ESearchCase::IgnoreCase))
		{
			continue;
		}

		bool bMatchesCost = SelectedCostFilter.Equals(TEXT("All Costs"));
		if (!bMatchesCost)
		{
			if (SelectedCostFilter.Equals(TEXT("4+")))
			{
				bMatchesCost = Definition->Cost >= 4;
			}
			else
			{
				bMatchesCost = Definition->Cost == FCString::Atoi(*SelectedCostFilter);
			}
		}
		if (!bMatchesCost)
		{
			continue;
		}

		if (!SelectedTypeFilter.Equals(TEXT("All Types"))
			&& !SelectedTypeFilter.Equals(
				GetKindString(Definition->CardKind), ESearchCase::IgnoreCase))
		{
			continue;
		}

		if (!TrimmedSearch.IsEmpty())
		{
			bool bMatchesSearch = Definition->DisplayName.ToString().Contains(
				TrimmedSearch, ESearchCase::IgnoreCase)
				|| Definition->CardDefinitionId.ToString().Contains(
					TrimmedSearch, ESearchCase::IgnoreCase);
			for (const FName Trait : Definition->Traits)
			{
				bMatchesSearch |= Trait.ToString().Contains(
					TrimmedSearch, ESearchCase::IgnoreCase);
			}
			if (!bMatchesSearch)
			{
				continue;
			}
		}

		FilteredCatalog.Add(Definition);
	}

	RebuildCatalogGrid();
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::RebuildCatalogGrid()
{
	constexpr int32 CatalogColumnCount = 4;
	constexpr float CatalogCardWidth = 120.0f;
	// Match the native 156 x 224 card face so catalog entries are never stretched.
	constexpr float CatalogCardHeight = CatalogCardWidth * (224.0f / 156.0f);

	if (!NativeCatalogGrid || !WidgetTree)
	{
		return;
	}

	NativeCatalogGrid->ClearChildren();
	for (int32 CatalogIndex = 0; CatalogIndex < FilteredCatalog.Num(); ++CatalogIndex)
	{
		UTCG_CardDefinition* Definition = FilteredCatalog[CatalogIndex];
		if (!Definition)
		{
			continue;
		}

		USizeBox* CellSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), NAME_None);
		CellSize->SetWidthOverride(CatalogCardWidth);
		CellSize->SetHeightOverride(CatalogCardHeight);

		UBorder* SelectionFrame = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), NAME_None);
		SelectionFrame->SetBrush(MakeBuilderRoundedBrush(4.0f));
		SelectionFrame->SetBrushColor(
			Definition->CardDefinitionId == SelectedCardDefinitionId
				? BuilderBrightGold
				: FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.30f));
		SelectionFrame->SetPadding(FMargin(
			Definition->CardDefinitionId == SelectedCardDefinitionId ? 2.0f : 1.0f));
		CellSize->SetContent(SelectionFrame);

		UOverlay* Layer = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), NAME_None);
		SelectionFrame->SetContent(Layer);

		UScaleBox* CardScale = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), NAME_None);
		CardScale->SetStretch(EStretch::ScaleToFit);
		CardScale->SetStretchDirection(EStretchDirection::Both);
		Layer->AddChildToOverlay(CardScale);

		UTCGCardWidgetBase* CardWidget = WidgetTree->ConstructWidget<UTCGCardWidgetBase>(
			UTCGCardWidgetBase::StaticClass(), NAME_None);
		CardWidget->SetCardData(BuildCardDataFromDefinition(Definition, CatalogIndex));
		CardWidget->SetSelected(Definition->CardDefinitionId == SelectedCardDefinitionId);
		CardWidget->SetHoverPresentationEnabled(false);
		CardWidget->SetPlayablePresentationEnabled(false);
		CardWidget->SetDragDropInteractionEnabled(true, CatalogDragContext);
		CardWidget->SetToolTipText(NSLOCTEXT(
			"TCGDeckBuilder",
			"CatalogCardTooltip",
			"Left-click to preview. Right-click to quick-add. Drag to Main or Extra."));
		CardWidget->OnCardClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleCatalogCardClicked);
		CardWidget->OnCardRightClicked.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleCatalogCardRightClicked);
		CardWidget->OnCardHoverChanged.AddUniqueDynamic(
			this, &UTCGDeckBuilderWidget::HandleCatalogCardHoverChanged);
		CardScale->SetContent(CardWidget);

		const int32 CopyCount = GetCombinedCopyCount(Definition->CardDefinitionId);
		if (CopyCount > 0)
		{
			UBorder* CountBadge = WidgetTree->ConstructWidget<UBorder>(
				UBorder::StaticClass(), NAME_None);
			CountBadge->SetBrush(MakeBuilderRoundedBrush(12.0f));
			CountBadge->SetBrushColor(BuilderBrightGold);
			CountBadge->SetPadding(FMargin(5.0f, 2.0f));
			if (UOverlaySlot* ChildSlot = Layer->AddChildToOverlay(CountBadge))
			{
				ChildSlot->SetHorizontalAlignment(HAlign_Right);
				ChildSlot->SetVerticalAlignment(VAlign_Top);
				ChildSlot->SetPadding(FMargin(0.0f, 3.0f, 3.0f, 0.0f));
			}
			UTextBlock* CountText = MakeBuilderText(
				*WidgetTree, NAME_None, 9.0f, true, BuilderInk);
			CountText->SetText(FText::Format(
				NSLOCTEXT("TCGDeckBuilder", "CopyBadge", "x{0}"),
				FText::AsNumber(CopyCount)));
			CountBadge->SetContent(CountText);
		}

		if (UUniformGridSlot* ChildSlot = NativeCatalogGrid->AddChildToUniformGrid(
			CellSize,
			CatalogIndex / CatalogColumnCount,
			CatalogIndex % CatalogColumnCount))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Center);
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
}

void UTCGDeckBuilderWidget::RebuildDeckGrids()
{
	if (!WidgetTree)
	{
		return;
	}

	auto AddEmptySlot = [this](
		UUniformGridPanel* Grid,
		const int32 SlotIndex,
		const int32 Row,
		const int32 Column,
		const float Width,
		const float Height,
		const bool bExtra)
	{
		USizeBox* CellSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), NAME_None);
		CellSize->SetWidthOverride(Width);
		CellSize->SetHeightOverride(Height);
		UBorder* Empty = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
		Empty->SetBrush(MakeBuilderRoundedBrush(4.0f));
		Empty->SetBrushColor(FLinearColor(
			BuilderRaisedGlass.R, BuilderRaisedGlass.G, BuilderRaisedGlass.B, 0.56f));
		Empty->SetPadding(FMargin(2.0f));
		CellSize->SetContent(Empty);

		UTextBlock* Number = MakeBuilderText(
			*WidgetTree, NAME_None, bExtra ? 18.0f : 12.0f, true,
			FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.34f));
		Number->SetText(FText::AsNumber(SlotIndex + 1));
		Number->SetJustification(ETextJustify::Center);
		Empty->SetContent(Number);
		if (UUniformGridSlot* ChildSlot = Grid->AddChildToUniformGrid(CellSize, Row, Column))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Center);
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}
	};

	auto AddDeckCard = [this](
		UUniformGridPanel* Grid,
		UTCG_CardDefinition* Definition,
		const FName CardId,
		const int32 DeckIndex,
		const int32 Row,
		const int32 Column,
		const float Width,
		const float Height,
		const bool bExtra)
	{
		USizeBox* CellSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), NAME_None);
		CellSize->SetWidthOverride(Width);
		CellSize->SetHeightOverride(Height);

		UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), NAME_None);
		Frame->SetBrush(MakeBuilderRoundedBrush(4.0f));
		Frame->SetBrushColor(FLinearColor(BuilderGold.R, BuilderGold.G, BuilderGold.B, 0.58f));
		Frame->SetPadding(FMargin(1.0f));
		CellSize->SetContent(Frame);

		UScaleBox* CardScale = WidgetTree->ConstructWidget<UScaleBox>(
			UScaleBox::StaticClass(), NAME_None);
		CardScale->SetStretch(EStretch::ScaleToFit);
		CardScale->SetStretchDirection(EStretchDirection::Both);
		Frame->SetContent(CardScale);

		UTCGCardWidgetBase* CardWidget = WidgetTree->ConstructWidget<UTCGCardWidgetBase>(
			UTCGCardWidgetBase::StaticClass(), NAME_None);
		FTCGCardWidgetData CardData;
		if (Definition)
		{
			CardData = BuildCardDataFromDefinition(Definition, DeckIndex);
		}
		else
		{
			CardData.CardDefinitionId = CardId;
			CardData.CardName = FText::Format(
				NSLOCTEXT("TCGDeckBuilder", "MissingCardName", "Missing: {0}"),
				FText::FromName(CardId));
			CardData.Defense = 1;
			CardData.PrintedDefense = 1;
			CardData.HandIndex = DeckIndex;
			CardData.ZoneLabel = bExtra
				? NSLOCTEXT("TCGDeckBuilder", "ExtraDeckZone", "Extra Deck")
				: NSLOCTEXT("TCGDeckBuilder", "MainDeckZone", "Main Deck");
		}
		CardData.HandIndex = DeckIndex;
		CardWidget->SetCardData(CardData);
		CardWidget->SetHoverPresentationEnabled(false);
		CardWidget->SetPlayablePresentationEnabled(false);
		if (bExtra)
		{
			CardWidget->SetDragDropInteractionEnabled(true, ExtraDeckDragContext);
			CardWidget->SetToolTipText(NSLOCTEXT(
				"TCGDeckBuilder",
				"ExtraDeckCardTooltip",
				"Left-click to preview. Right-click or drag outside the decks to remove. Drag to Main to move."));
			CardWidget->OnCardClicked.AddUniqueDynamic(
				this, &UTCGDeckBuilderWidget::HandleExtraDeckCardClicked);
			CardWidget->OnCardRightClicked.AddUniqueDynamic(
				this, &UTCGDeckBuilderWidget::HandleExtraDeckCardRightClicked);
			CardWidget->OnCardHoverChanged.AddUniqueDynamic(
				this, &UTCGDeckBuilderWidget::HandleExtraDeckCardHoverChanged);
		}
		else
		{
			CardWidget->SetDragDropInteractionEnabled(true, MainDeckDragContext);
			CardWidget->SetToolTipText(NSLOCTEXT(
				"TCGDeckBuilder",
				"MainDeckCardTooltip",
				"Left-click to preview. Right-click or drag outside the decks to remove. Drag to Extra to move."));
			CardWidget->OnCardClicked.AddUniqueDynamic(
				this, &UTCGDeckBuilderWidget::HandleMainDeckCardClicked);
			CardWidget->OnCardRightClicked.AddUniqueDynamic(
				this, &UTCGDeckBuilderWidget::HandleMainDeckCardRightClicked);
			CardWidget->OnCardHoverChanged.AddUniqueDynamic(
				this, &UTCGDeckBuilderWidget::HandleMainDeckCardHoverChanged);
		}
		CardScale->SetContent(CardWidget);

		if (UUniformGridSlot* ChildSlot = Grid->AddChildToUniformGrid(CellSize, Row, Column))
		{
			ChildSlot->SetHorizontalAlignment(HAlign_Center);
			ChildSlot->SetVerticalAlignment(VAlign_Center);
		}
	};

	if (NativeMainDeckGrid)
	{
		NativeMainDeckGrid->ClearChildren();
		for (int32 SlotIndex = 0; SlotIndex < MainDeckCapacity; ++SlotIndex)
		{
			const int32 Row = SlotIndex / 10;
			const int32 Column = SlotIndex % 10;
			if (MainDeckCardIds.IsValidIndex(SlotIndex))
			{
				const FName CardId = MainDeckCardIds[SlotIndex];
				AddDeckCard(
					NativeMainDeckGrid,
					FindDefinitionById(CardId),
					CardId,
					SlotIndex,
					Row,
					Column,
					87.0f,
					125.0f,
					false);
			}
			else
			{
				AddEmptySlot(
					NativeMainDeckGrid,
					SlotIndex,
					Row,
					Column,
					87.0f,
					125.0f,
					false);
			}
		}
	}

	if (NativeExtraDeckGrid)
	{
		NativeExtraDeckGrid->ClearChildren();
		for (int32 SlotIndex = 0; SlotIndex < ExtraDeckCapacity; ++SlotIndex)
		{
			if (ExtraDeckCardIds.IsValidIndex(SlotIndex))
			{
				const FName CardId = ExtraDeckCardIds[SlotIndex];
				AddDeckCard(
					NativeExtraDeckGrid,
					FindDefinitionById(CardId),
					CardId,
					SlotIndex,
					0,
					SlotIndex,
					119.0f,
					170.0f,
					true);
			}
			else
			{
				AddEmptySlot(
					NativeExtraDeckGrid,
					SlotIndex,
					0,
					SlotIndex,
					119.0f,
					170.0f,
					true);
			}
		}
	}

	RebuildCatalogGrid();
}

void UTCGDeckBuilderWidget::RefreshCountsAndActions()
{
	if (NativeMainCountText)
	{
		NativeMainCountText->SetText(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "MainCount", "{0} / {1}"),
			FText::AsNumber(MainDeckCardIds.Num()),
			FText::AsNumber(MainDeckCapacity)));
	}
	if (NativeExtraCountText)
	{
		NativeExtraCountText->SetText(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "ExtraCount", "{0} / {1}"),
			FText::AsNumber(ExtraDeckCardIds.Num()),
			FText::AsNumber(ExtraDeckCapacity)));
	}
	if (NativeCatalogCountText)
	{
		NativeCatalogCountText->SetText(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "CatalogCount", "{0} CARDS"),
			FText::AsNumber(FilteredCatalog.Num())));
	}

	UTCG_CardDefinition* SelectedDefinition = FindDefinitionById(SelectedCardDefinitionId);
	if (NativeSelectedCardText)
	{
		if (SelectedDefinition)
		{
			NativeSelectedCardText->SetText(FText::Format(
				NSLOCTEXT(
					"TCGDeckBuilder",
					"SelectedCardSummary",
					"{0}  /  COST {1}  /  {2}  /  {3}  /  {4} OF 3"),
				SelectedDefinition->DisplayName,
				FText::AsNumber(SelectedDefinition->Cost),
				FText::FromString(GetElementString(SelectedDefinition->Element).ToUpper()),
				FText::FromString(GetKindString(SelectedDefinition->CardKind).ToUpper()),
				FText::AsNumber(GetCombinedCopyCount(SelectedCardDefinitionId))));
		}
		else
		{
			NativeSelectedCardText->SetText(NSLOCTEXT(
				"TCGDeckBuilder", "NoSelection", "NO CARD SELECTED"));
		}
	}

	const bool bCanAddCopy = SelectedDefinition
		&& GetCombinedCopyCount(SelectedCardDefinitionId) < MaximumCopiesPerCard;
	if (NativeAddMainButton)
	{
		const bool bCanAddMain = bCanAddCopy
			&& MainDeckCardIds.Num() < MainDeckCapacity
			&& SelectedDefinition->Cost < 4;
		NativeAddMainButton->SetIsEnabled(bCanAddMain);
		NativeAddMainButton->SetToolTipText(SelectedDefinition && SelectedDefinition->Cost >= 4
			? NSLOCTEXT(
				"TCGDeckBuilder", "MainCostTooltip", "Cost 4+ cards cannot enter the Main Deck.")
			: NSLOCTEXT(
				"TCGDeckBuilder",
				"AddMainTooltip",
				"Add one selected card to Main. You can also drag it here or right-click a Cost 0-3 catalog card."));
	}
	if (NativeAddExtraButton)
	{
		NativeAddExtraButton->SetIsEnabled(
			bCanAddCopy && ExtraDeckCardIds.Num() < ExtraDeckCapacity);
		NativeAddExtraButton->SetToolTipText(NSLOCTEXT(
			"TCGDeckBuilder",
			"AddExtraTooltip",
			"Add any selected card to Extra. You can also drag it here; Cost 4+ catalog cards right-click here automatically."));
	}
	if (NativeSaveButton)
	{
		const bool bCanSave = ValidateDeck(nullptr) && ValidateDeckName(nullptr);
		NativeSaveButton->SetIsEnabled(bCanSave);
		NativeSaveButton->SetToolTipText(bCanSave
			? NSLOCTEXT("TCGDeckBuilder", "SaveReadyTooltip", "Save this deck for Play and AI use.")
			: NSLOCTEXT(
				"TCGDeckBuilder", "SaveLockedTooltip", "Enter a 1-32 character name and complete a valid 30/3 deck before saving."));
	}
	if (NativeClearButton)
	{
		NativeClearButton->SetIsEnabled(
			!MainDeckCardIds.IsEmpty() || !ExtraDeckCardIds.IsEmpty());
	}
	if (NativeStatusText)
	{
		NativeStatusText->SetText(StatusMessage.IsEmpty()
			? NSLOCTEXT(
				"TCGDeckBuilder", "DefaultStatus", "Select a catalog card to begin building.")
			: StatusMessage);
		NativeStatusText->SetColorAndOpacity(FSlateColor(
			ValidateDeck(nullptr) && ValidateDeckName(nullptr) ? BuilderPaper : BuilderWarning));
	}
}

void UTCGDeckBuilderWidget::RefreshDeckLibraryControls()
{
	if (NativeDeckLibraryCountText)
	{
		NativeDeckLibraryCountText->SetText(FText::Format(
			NSLOCTEXT("TCGDeckBuilder", "SavedDeckCount", "{0} SAVED"),
			FText::AsNumber(DeckLibraryNames.Num())));
	}

	bUpdatingDeckLibraryControls = true;
	if (NativeDeckSelector)
	{
		NativeDeckSelector->ClearOptions();
		for (const FString& Name : DeckLibraryNames)
		{
			NativeDeckSelector->AddOption(Name);
		}
		if (!ActiveSavedDeckName.IsEmpty())
		{
			NativeDeckSelector->SetSelectedOption(ActiveSavedDeckName);
		}
		else
		{
			NativeDeckSelector->ClearSelection();
		}
		NativeDeckSelector->SetIsEnabled(!DeckLibraryNames.IsEmpty());
	}
	if (NativeDeckNameBox
		&& !NativeDeckNameBox->GetText().ToString().Equals(EditingDeckName, ESearchCase::CaseSensitive))
	{
		NativeDeckNameBox->SetText(FText::FromString(EditingDeckName));
	}
	bUpdatingDeckLibraryControls = false;

	if (NativeDeleteDeckButton)
	{
		NativeDeleteDeckButton->SetIsEnabled(!ActiveSavedDeckName.IsEmpty());
		NativeDeleteDeckButton->SetToolTipText(ActiveSavedDeckName.IsEmpty()
			? NSLOCTEXT("TCGDeckBuilder", "DeleteDraftTooltip", "Save this draft before it can be deleted.")
			: NSLOCTEXT("TCGDeckBuilder", "DeleteDeckTooltip", "Delete the selected saved deck."));
	}
	if (NativeSaveButtonText)
	{
		NativeSaveButtonText->SetText(ActiveSavedDeckName.IsEmpty()
			? NSLOCTEXT("TCGDeckBuilder", "CreateDeck", "CREATE DECK")
			: NSLOCTEXT("TCGDeckBuilder", "Save", "SAVE DECK"));
	}
}

FString UTCGDeckBuilderWidget::MakeUniqueDraftName() const
{
	const auto IsAvailable = [this](const FString& Candidate)
	{
		return !DeckLibraryNames.ContainsByPredicate(
			[&Candidate](const FString& ExistingName)
			{
				return ExistingName.Equals(Candidate, ESearchCase::IgnoreCase);
			});
	};

	if (IsAvailable(TEXT("New Deck")))
	{
		return TEXT("New Deck");
	}
	for (int32 Suffix = 2; Suffix < 10000; ++Suffix)
	{
		const FString Candidate = FString::Printf(TEXT("New Deck %d"), Suffix);
		if (IsAvailable(Candidate))
		{
			return Candidate;
		}
	}
	return TEXT("New Deck Copy");
}

bool UTCGDeckBuilderWidget::ValidateDeckName(FText* OutReason) const
{
	const FString Name = GetDeckName();
	if (Name.IsEmpty() || Name.Len() > 32)
	{
		if (OutReason)
		{
			*OutReason = NSLOCTEXT(
				"TCGDeckBuilder", "InvalidDeckName", "Enter a deck name from 1 to 32 characters.");
		}
		return false;
	}
	for (const FString& SavedName : DeckLibraryNames)
	{
		if (SavedName.Equals(Name, ESearchCase::IgnoreCase)
			&& !SavedName.Equals(ActiveSavedDeckName, ESearchCase::IgnoreCase))
		{
			if (OutReason)
			{
				*OutReason = NSLOCTEXT(
					"TCGDeckBuilder", "DuplicateDeckName", "That deck name is already in use.");
			}
			return false;
		}
	}
	return true;
}

void UTCGDeckBuilderWidget::RefreshSelectedPreview()
{
	if (!NativeCardPreview)
	{
		return;
	}

	if (UTCG_CardDefinition* Definition = FindDefinitionById(SelectedCardDefinitionId))
	{
		NativeCardPreview->SetCardData(BuildCardDataFromDefinition(Definition, INDEX_NONE));
	}
	else
	{
		NativeCardPreview->ClearCardData();
	}
}

void UTCGDeckBuilderWidget::RestorePreviewAfterHover()
{
	RefreshSelectedPreview();
}

void UTCGDeckBuilderWidget::UpdateDefaultStatusFromDeck()
{
	FText Reason;
	if (ValidateDeck(&Reason))
	{
		StatusMessage = NSLOCTEXT(
			"TCGDeckBuilder", "ReadyToSave", "DECK COMPLETE  -  READY TO SAVE");
		return;
	}

	const int32 MainRemaining = MainDeckCapacity - MainDeckCardIds.Num();
	const int32 ExtraRemaining = ExtraDeckCapacity - ExtraDeckCardIds.Num();
	if (MainRemaining > 0 || ExtraRemaining > 0)
	{
		StatusMessage = FText::Format(
			NSLOCTEXT(
				"TCGDeckBuilder",
				"CardsRemaining",
				"ADD {0} MAIN CARD(S) AND {1} EXTRA CARD(S)"),
			FText::AsNumber(FMath::Max(0, MainRemaining)),
			FText::AsNumber(FMath::Max(0, ExtraRemaining)));
	}
	else
	{
		StatusMessage = Reason;
	}
}

void UTCGDeckBuilderWidget::SelectCard(const FName CardDefinitionId)
{
	SelectedCardDefinitionId = CardDefinitionId;
	RefreshSelectedPreview();
	RebuildCatalogGrid();
	RefreshCountsAndActions();
}

bool UTCGDeckBuilderWidget::TryAddCardToDeck(
	const FName CardDefinitionId,
	const bool bToExtraDeck,
	FText& OutMessage)
{
	UTCG_CardDefinition* Definition = FindDefinitionById(CardDefinitionId);
	if (!Definition)
	{
		OutMessage = NSLOCTEXT(
			"TCGDeckBuilder", "SelectBeforeAdd", "Select an available catalog card first.");
		return false;
	}

	TArray<FName>& TargetDeck = bToExtraDeck ? ExtraDeckCardIds : MainDeckCardIds;
	const int32 Capacity = bToExtraDeck ? ExtraDeckCapacity : MainDeckCapacity;
	if (TargetDeck.Num() >= Capacity)
	{
		OutMessage = bToExtraDeck
			? NSLOCTEXT("TCGDeckBuilder", "ExtraFull", "Extra Deck is already full.")
			: NSLOCTEXT("TCGDeckBuilder", "MainFull", "Main Deck is already full.");
		return false;
	}
	if (!bToExtraDeck && Definition->Cost >= 4)
	{
		OutMessage = NSLOCTEXT(
			"TCGDeckBuilder", "CannotAddHighCost", "Cost 4+ cards cannot enter the Main Deck.");
		return false;
	}
	if (GetCombinedCopyCount(CardDefinitionId) >= MaximumCopiesPerCard)
	{
		OutMessage = NSLOCTEXT(
			"TCGDeckBuilder", "CopyLimit", "That card already has 3 copies across both decks.");
		return false;
	}

	TargetDeck.Add(CardDefinitionId);
	OutMessage = FText::Format(
		bToExtraDeck
			? NSLOCTEXT("TCGDeckBuilder", "AddedExtra", "Added {0} to Extra Deck.")
			: NSLOCTEXT("TCGDeckBuilder", "AddedMain", "Added {0} to Main Deck."),
		Definition->DisplayName);
	return true;
}

bool UTCGDeckBuilderWidget::TryRemoveCardFromDeck(
	const int32 DeckIndex,
	const bool bFromExtraDeck,
	FName& OutRemovedCardId,
	FText& OutMessage)
{
	TArray<FName>& SourceDeck = bFromExtraDeck ? ExtraDeckCardIds : MainDeckCardIds;
	if (!SourceDeck.IsValidIndex(DeckIndex))
	{
		OutRemovedCardId = NAME_None;
		OutMessage = NSLOCTEXT(
			"TCGDeckBuilder", "RemoveCardMissing", "That deck card is no longer available.");
		return false;
	}

	OutRemovedCardId = SourceDeck[DeckIndex];
	SourceDeck.RemoveAt(DeckIndex);
	const UTCG_CardDefinition* Definition = FindDefinitionById(OutRemovedCardId);
	OutMessage = FText::Format(
		bFromExtraDeck
			? NSLOCTEXT(
				"TCGDeckBuilder", "RemovedExtra", "Removed 1 copy of {0} from Extra Deck.")
			: NSLOCTEXT(
				"TCGDeckBuilder", "RemovedMain", "Removed 1 copy of {0} from Main Deck."),
		Definition ? Definition->DisplayName : FText::FromName(OutRemovedCardId));
	return true;
}

void UTCGDeckBuilderWidget::FinishDeckMutation()
{
	RebuildDeckGrids();
	RefreshSelectedPreview();
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::HandleSearchTextChanged(const FText& NewText)
{
	SearchFilter = NewText.ToString();
	ApplyCatalogFilters();
}

void UTCGDeckBuilderWidget::HandleElementFilterChanged(
	FString SelectedItem,
	ESelectInfo::Type SelectionType)
{
	SelectedElementFilter = MoveTemp(SelectedItem);
	ApplyCatalogFilters();
}

void UTCGDeckBuilderWidget::HandleCostFilterChanged(
	FString SelectedItem,
	ESelectInfo::Type SelectionType)
{
	SelectedCostFilter = MoveTemp(SelectedItem);
	ApplyCatalogFilters();
}

void UTCGDeckBuilderWidget::HandleTypeFilterChanged(
	FString SelectedItem,
	ESelectInfo::Type SelectionType)
{
	SelectedTypeFilter = MoveTemp(SelectedItem);
	ApplyCatalogFilters();
}

void UTCGDeckBuilderWidget::HandleDeckNameChanged(const FText& NewText)
{
	if (bUpdatingDeckLibraryControls)
	{
		return;
	}
	EditingDeckName = NewText.ToString();
	FText NameReason;
	if (!ValidateDeckName(&NameReason))
	{
		StatusMessage = NameReason;
	}
	else
	{
		UpdateDefaultStatusFromDeck();
	}
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::HandleDeckSelectionChanged(
	FString SelectedItem,
	ESelectInfo::Type SelectionType)
{
	if (bUpdatingDeckLibraryControls || SelectedItem.IsEmpty())
	{
		return;
	}
	if (SelectedItem.Equals(ActiveSavedDeckName, ESearchCase::IgnoreCase))
	{
		return;
	}
	OnDeckSelectionRequested.Broadcast(SelectedItem);
}

void UTCGDeckBuilderWidget::HandleNewDeckClicked()
{
	BeginNewDeckDraft();
}

void UTCGDeckBuilderWidget::HandleDeleteDeckClicked()
{
	if (!ActiveSavedDeckName.IsEmpty())
	{
		OnDeleteDeckRequested.Broadcast(ActiveSavedDeckName);
	}
}

void UTCGDeckBuilderWidget::HandleCatalogCardClicked(
	const int32 CatalogIndex,
	UObject* SourceObject)
{
	if (const UTCG_CardDefinition* Definition = Cast<UTCG_CardDefinition>(SourceObject))
	{
		SelectCard(Definition->CardDefinitionId);
		return;
	}
	if (FilteredCatalog.IsValidIndex(CatalogIndex) && FilteredCatalog[CatalogIndex])
	{
		SelectCard(FilteredCatalog[CatalogIndex]->CardDefinitionId);
	}
}

void UTCGDeckBuilderWidget::HandleCatalogCardRightClicked(
	const int32 CatalogIndex,
	UObject* SourceObject)
{
	UTCG_CardDefinition* Definition = Cast<UTCG_CardDefinition>(SourceObject);
	if (!Definition && FilteredCatalog.IsValidIndex(CatalogIndex))
	{
		Definition = FilteredCatalog[CatalogIndex];
	}
	if (!Definition)
	{
		return;
	}

	SelectedCardDefinitionId = Definition->CardDefinitionId;
	FText ResultMessage;
	const bool bQuickAddToExtra = Definition->Cost >= 4;
	if (TryAddCardToDeck(
		Definition->CardDefinitionId,
		bQuickAddToExtra,
		ResultMessage))
	{
		StatusMessage = ResultMessage;
		FinishDeckMutation();
	}
	else
	{
		StatusMessage = ResultMessage;
		RefreshSelectedPreview();
		RebuildCatalogGrid();
		RefreshCountsAndActions();
	}
}

void UTCGDeckBuilderWidget::HandleCatalogCardHoverChanged(
	const int32 CatalogIndex,
	const bool bIsHovered)
{
	if (!NativeCardPreview)
	{
		return;
	}
	if (bIsHovered && FilteredCatalog.IsValidIndex(CatalogIndex)
		&& FilteredCatalog[CatalogIndex])
	{
		NativeCardPreview->SetCardData(BuildCardDataFromDefinition(
			FilteredCatalog[CatalogIndex], INDEX_NONE));
	}
	else if (!bIsHovered)
	{
		RestorePreviewAfterHover();
	}
}

void UTCGDeckBuilderWidget::HandleMainDeckCardClicked(
	const int32 DeckIndex,
	UObject* SourceObject)
{
	if (!MainDeckCardIds.IsValidIndex(DeckIndex))
	{
		return;
	}
	SelectedCardDefinitionId = MainDeckCardIds[DeckIndex];
	const UTCG_CardDefinition* Definition = FindDefinitionById(SelectedCardDefinitionId);
	StatusMessage = FText::Format(
		NSLOCTEXT(
			"TCGDeckBuilder",
			"SelectedMainCard",
			"Selected {0}. Right-click or drag it outside the decks to remove it."),
		Definition ? Definition->DisplayName : FText::FromName(SelectedCardDefinitionId));
	RefreshSelectedPreview();
	RebuildCatalogGrid();
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::HandleMainDeckCardRightClicked(
	const int32 DeckIndex,
	UObject* SourceObject)
{
	FName RemovedCardId = NAME_None;
	FText ResultMessage;
	if (!TryRemoveCardFromDeck(DeckIndex, false, RemovedCardId, ResultMessage))
	{
		StatusMessage = ResultMessage;
		RefreshCountsAndActions();
		return;
	}

	SelectedCardDefinitionId = RemovedCardId;
	StatusMessage = ResultMessage;
	FinishDeckMutation();
}

void UTCGDeckBuilderWidget::HandleMainDeckCardHoverChanged(
	const int32 DeckIndex,
	const bool bIsHovered)
{
	if (!NativeCardPreview)
	{
		return;
	}
	if (bIsHovered && MainDeckCardIds.IsValidIndex(DeckIndex))
	{
		if (UTCG_CardDefinition* Definition = FindDefinitionById(MainDeckCardIds[DeckIndex]))
		{
			NativeCardPreview->SetCardData(BuildCardDataFromDefinition(Definition, INDEX_NONE));
		}
	}
	else if (!bIsHovered)
	{
		RestorePreviewAfterHover();
	}
}

void UTCGDeckBuilderWidget::HandleExtraDeckCardClicked(
	const int32 DeckIndex,
	UObject* SourceObject)
{
	if (!ExtraDeckCardIds.IsValidIndex(DeckIndex))
	{
		return;
	}
	SelectedCardDefinitionId = ExtraDeckCardIds[DeckIndex];
	const UTCG_CardDefinition* Definition = FindDefinitionById(SelectedCardDefinitionId);
	StatusMessage = FText::Format(
		NSLOCTEXT(
			"TCGDeckBuilder",
			"SelectedExtraCard",
			"Selected {0}. Right-click or drag it outside the decks to remove it."),
		Definition ? Definition->DisplayName : FText::FromName(SelectedCardDefinitionId));
	RefreshSelectedPreview();
	RebuildCatalogGrid();
	RefreshCountsAndActions();
}

void UTCGDeckBuilderWidget::HandleExtraDeckCardRightClicked(
	const int32 DeckIndex,
	UObject* SourceObject)
{
	FName RemovedCardId = NAME_None;
	FText ResultMessage;
	if (!TryRemoveCardFromDeck(DeckIndex, true, RemovedCardId, ResultMessage))
	{
		StatusMessage = ResultMessage;
		RefreshCountsAndActions();
		return;
	}

	SelectedCardDefinitionId = RemovedCardId;
	StatusMessage = ResultMessage;
	FinishDeckMutation();
}

void UTCGDeckBuilderWidget::HandleExtraDeckCardHoverChanged(
	const int32 DeckIndex,
	const bool bIsHovered)
{
	if (!NativeCardPreview)
	{
		return;
	}
	if (bIsHovered && ExtraDeckCardIds.IsValidIndex(DeckIndex))
	{
		if (UTCG_CardDefinition* Definition = FindDefinitionById(ExtraDeckCardIds[DeckIndex]))
		{
			NativeCardPreview->SetCardData(BuildCardDataFromDefinition(Definition, INDEX_NONE));
		}
	}
	else if (!bIsHovered)
	{
		RestorePreviewAfterHover();
	}
}

void UTCGDeckBuilderWidget::HandleAddMainClicked()
{
	FText ResultMessage;
	if (TryAddCardToDeck(SelectedCardDefinitionId, false, ResultMessage))
	{
		StatusMessage = ResultMessage;
		FinishDeckMutation();
	}
	else
	{
		SetStatusMessage(ResultMessage);
	}
}

void UTCGDeckBuilderWidget::HandleAddExtraClicked()
{
	FText ResultMessage;
	if (TryAddCardToDeck(SelectedCardDefinitionId, true, ResultMessage))
	{
		StatusMessage = ResultMessage;
		FinishDeckMutation();
	}
	else
	{
		SetStatusMessage(ResultMessage);
	}
}

void UTCGDeckBuilderWidget::HandleSaveClicked()
{
	FText Reason;
	if (!ValidateDeckName(&Reason) || !ValidateDeck(&Reason))
	{
		SetStatusMessage(Reason);
		return;
	}

	StatusMessage = NSLOCTEXT(
		"TCGDeckBuilder", "SaveRequested", "SAVING COMPLETE DECK...");
	RefreshCountsAndActions();
	OnSaveRequested.Broadcast();
}

void UTCGDeckBuilderWidget::HandleBackClicked()
{
	OnBackRequested.Broadcast();
}

void UTCGDeckBuilderWidget::HandleClearClicked()
{
	MainDeckCardIds.Reset();
	ExtraDeckCardIds.Reset();
	StatusMessage = NSLOCTEXT(
		"TCGDeckBuilder", "DeckCleared", "Deck cleared. Select a catalog card to rebuild it.");
	RebuildDeckGrids();
	RefreshCountsAndActions();
}
