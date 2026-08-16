#include "UI/TCGCardDetailWidgetBase.h"

#include "UI/TCGCardWidgetBase.h"
#include "UI/TCGEffectBadgeDecorator.h"
#include "UI/TCGEffectTextFormatting.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/RichTextBlock.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"

namespace
{
const FLinearColor DetailInk(0.035f, 0.068f, 0.11f, 1.0f);
const FLinearColor DetailEffectGlass(0.90f, 0.84f, 0.72f, 0.58f);
const FLinearColor DetailPaper(0.96f, 0.92f, 0.84f, 0.99f);
const FLinearColor DetailMuted(0.31f, 0.34f, 0.35f, 1.0f);
const FLinearColor DetailTitle(0.99f, 0.95f, 0.84f, 1.0f);
const FLinearColor DetailGold(0.80f, 0.59f, 0.24f, 1.0f);
// Keep the complete card at its native aspect ratio while giving long effect
// text substantially more of the fixed-height inspector. This is exactly 80%
// of the previous 334 x 480 preview footprint.
const FVector2f DetailArtworkSize(267.2f, 384.0f);

FSlateBrush MakeDetailRoundedBrush(const float CornerRadius, const FVector2f ImageSize = FVector2f::ZeroVector)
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

FBox2f MakeDetailCoverUVRegion(
	const UTexture2D& Texture,
	const FVector2f TargetSize)
{
	const float SourceWidth = static_cast<float>(FMath::Max(Texture.GetSizeX(), 1));
	const float SourceHeight = static_cast<float>(FMath::Max(Texture.GetSizeY(), 1));
	const float SourceAspect = SourceWidth / SourceHeight;
	const float TargetAspect = FMath::Max(TargetSize.X, 1.0f) / FMath::Max(TargetSize.Y, 1.0f);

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
		Minimum.Y = (1.0f - VisibleHeight) * 0.5f;
		Maximum.Y = Minimum.Y + VisibleHeight;
	}

	return FBox2f(Minimum, Maximum);
}

FSlateBrush MakeDetailRoundedArtworkBrush(
	UTexture2D& Texture,
	const FVector2f TargetSize,
	const float CornerRadius)
{
	FSlateBrush Brush = MakeDetailRoundedBrush(CornerRadius, TargetSize);
	Brush.ImageType = ESlateBrushImageType::FullColor;
	Brush.SetResourceObject(&Texture);
	Brush.SetUVRegion(MakeDetailCoverUVRegion(Texture, TargetSize));
	return Brush;
}

FLinearColor GetDetailElementAccent(const FName Element)
{
	const FString ElementName = Element.ToString();
	if (ElementName.Equals(TEXT("Fire"), ESearchCase::IgnoreCase)) return FLinearColor(0.90f, 0.24f, 0.18f, 1.0f);
	if (ElementName.Equals(TEXT("Water"), ESearchCase::IgnoreCase)) return FLinearColor(0.08f, 0.54f, 0.72f, 1.0f);
	if (ElementName.Equals(TEXT("Wind"), ESearchCase::IgnoreCase)) return FLinearColor(0.16f, 0.66f, 0.49f, 1.0f);
	if (ElementName.Equals(TEXT("Earth"), ESearchCase::IgnoreCase)) return FLinearColor(0.67f, 0.43f, 0.16f, 1.0f);
	if (ElementName.Equals(TEXT("Light"), ESearchCase::IgnoreCase)) return FLinearColor(0.94f, 0.68f, 0.18f, 1.0f);
	if (ElementName.Equals(TEXT("Dark"), ESearchCase::IgnoreCase)) return FLinearColor(0.42f, 0.24f, 0.60f, 1.0f);
	return FLinearColor(0.26f, 0.46f, 0.58f, 1.0f);
}

UTexture2D* LoadDetailBurnStatusIcon()
{
	static TWeakObjectPtr<UTexture2D> CachedIcon;
	static bool bLoadAttempted = false;
	if (!bLoadAttempted)
	{
		bLoadAttempted = true;
		CachedIcon = Cast<UTexture2D>(TCGEffectText::GetBurnStatusIconAssetPath().TryLoad());
	}
	return CachedIcon.Get();
}

UTextBlock* MakeDetailText(UWidgetTree& Tree, const FName Name, const float Size, const bool bBold, const FLinearColor& Color)
{
	UTextBlock* Text = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Text->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	Text->SetColorAndOpacity(FSlateColor(Color));
	return Text;
}

UBorder* MakeRuntimeStatusRow(
	UWidgetTree& Tree,
	const FName Name,
	const FLinearColor& Background,
	UTexture2D* IconTexture,
	const FText& IconFallback,
	const FText& Title,
	const FText& Detail,
	const FText& ToolTip)
{
	UBorder* RowBorder = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
	RowBorder->SetBrush(MakeDetailRoundedBrush(4.0f));
	RowBorder->SetBrushColor(Background);
	RowBorder->SetPadding(FMargin(7.0f, 4.0f));
	RowBorder->SetToolTipText(ToolTip);

	UHorizontalBox* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), NAME_None);
	RowBorder->SetContent(Row);

	USizeBox* IconSize = Tree.ConstructWidget<USizeBox>(USizeBox::StaticClass(), NAME_None);
	const float IconExtent = IconTexture ? 22.0f : 18.0f;
	IconSize->SetWidthOverride(IconExtent);
	IconSize->SetHeightOverride(IconExtent);
	if (IconTexture)
	{
		UImage* IconImage = Tree.ConstructWidget<UImage>(UImage::StaticClass(), NAME_None);
		IconImage->SetBrushFromTexture(IconTexture, true);
		IconImage->SetColorAndOpacity(FLinearColor::White);
		IconImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		IconSize->SetContent(IconImage);
	}
	else
	{
		UTextBlock* IconText = MakeDetailText(
			Tree, NAME_None, 10.0f, true, FLinearColor(1.0f, 0.70f, 0.16f, 1.0f));
		IconText->SetText(IconFallback);
		IconText->SetJustification(ETextJustify::Center);
		IconSize->SetContent(IconText);
	}
	if (UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(IconSize))
	{
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.0f, 0.0f, 5.0f, 0.0f));
	}

	UTextBlock* TitleText = MakeDetailText(
		Tree, NAME_None, 10.0f, true, FLinearColor(1.0f, 0.97f, 0.90f, 1.0f));
	TitleText->SetText(Title);
	if (UHorizontalBoxSlot* TitleSlot = Row->AddChildToHorizontalBox(TitleText))
	{
		TitleSlot->SetVerticalAlignment(VAlign_Center);
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
	}

	UTextBlock* DetailText = MakeDetailText(
		Tree, NAME_None, 9.0f, false, FLinearColor(0.94f, 0.91f, 0.84f, 1.0f));
	DetailText->SetText(Detail);
	DetailText->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* DetailSlot = Row->AddChildToHorizontalBox(DetailText))
	{
		DetailSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		DetailSlot->SetVerticalAlignment(VAlign_Center);
	}

	return RowBorder;
}
}

TSharedRef<SWidget> UTCGCardDetailWidgetBase::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		bUsingNativeLayout = true;
		SetVisibility(ESlateVisibility::SelfHitTestInvisible);

		USizeBox* RootSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativeDetailSize"));
		RootSize->SetWidthOverride(390.0f);
		RootSize->SetHeightOverride(620.0f);
		WidgetTree->RootWidget = RootSize;

		NativeFrame_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeDetailFrame"));
		NativeFrame_Border->SetBrush(MakeDetailRoundedBrush(8.0f, FVector2f(390.0f, 620.0f)));
		NativeFrame_Border->SetBrushColor(DetailGold);
		NativeFrame_Border->SetPadding(FMargin(4.0f));
		RootSize->SetContent(NativeFrame_Border);

		UBorder* PaperPanel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeDetailPaper"));
		PaperPanel->SetBrush(MakeDetailRoundedBrush(7.0f, FVector2f(382.0f, 612.0f)));
		PaperPanel->SetBrushColor(DetailPaper);
		PaperPanel->SetPadding(FMargin(12.0f));
		NativeFrame_Border->SetContent(PaperPanel);

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NativeDetailColumn"));
		PaperPanel->SetContent(Column);

		USizeBox* ArtSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativeDetailArtSize"));
		ArtSize->SetWidthOverride(DetailArtworkSize.X);
		ArtSize->SetHeightOverride(DetailArtworkSize.Y);
		UVerticalBoxSlot* ArtSizeSlot = Column->AddChildToVerticalBox(ArtSize);
		ArtSizeSlot->SetHorizontalAlignment(HAlign_Center);
		ArtSizeSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));

		NativeArt_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeDetailArt"));
		NativeArt_Border->SetBrush(MakeDetailRoundedBrush(6.0f, DetailArtworkSize));
		NativeArt_Border->SetClipping(EWidgetClipping::ClipToBounds);
		ArtSize->SetContent(NativeArt_Border);

		UOverlay* ArtOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("NativeDetailArtOverlay"));
		NativeArt_Border->SetContent(ArtOverlay);

		UScaleBox* ArtworkScaleBox = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("NativeDetailArtworkScale"));
		ArtworkScaleBox->SetStretch(EStretch::ScaleToFit);
		ArtworkScaleBox->SetStretchDirection(EStretchDirection::Both);
		UOverlaySlot* ArtworkScaleSlot = ArtOverlay->AddChildToOverlay(ArtworkScaleBox);
		ArtworkScaleSlot->SetHorizontalAlignment(HAlign_Fill);
		ArtworkScaleSlot->SetVerticalAlignment(VAlign_Fill);

		// Use the real compact-card widget as the inspector face. Keeping one card-face
		// implementation means the enlarged preview always has the same full-art crop,
		// name, element, Cost/ATK/DEF badges, and translucent rules panel as hand/field cards.
		NativePreviewCard_Widget = WidgetTree->ConstructWidget<UTCGCardWidgetBase>(
			UTCGCardWidgetBase::StaticClass(), TEXT("NativeDetailPreviewCard"));
		NativePreviewCard_Widget->SetVisibility(ESlateVisibility::Collapsed);
		NativePreviewCard_Widget->SetInspectorPreviewPresentationEnabled(true);
		NativePreviewCard_Widget->SetHoverPresentationEnabled(false);
		NativePreviewCard_Widget->SetPlayablePresentationEnabled(false);
		ArtworkScaleBox->SetContent(NativePreviewCard_Widget);

		NativeArtMonogram_Text = MakeDetailText(*WidgetTree, TEXT("NativeDetailMonogram"), 72.0f, true, FLinearColor(1.0f, 1.0f, 1.0f, 0.58f));
		NativeArtMonogram_Text->SetJustification(ETextJustify::Center);
		UOverlaySlot* MonogramSlot = ArtOverlay->AddChildToOverlay(NativeArtMonogram_Text);
		MonogramSlot->SetHorizontalAlignment(HAlign_Center);
		MonogramSlot->SetVerticalAlignment(VAlign_Center);

		UHorizontalBox* MetaRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeDetailMeta"));
		UVerticalBoxSlot* MetaSlot = Column->AddChildToVerticalBox(MetaRow);
		MetaSlot->SetPadding(FMargin(2.0f, 0.0f, 2.0f, 10.0f));

		Zone_Text = MakeDetailText(*WidgetTree, TEXT("Zone_Text"), 9.0f, false, DetailMuted);
		Zone_Text->SetClipping(EWidgetClipping::ClipToBounds);
		UHorizontalBoxSlot* ZoneSlot = MetaRow->AddChildToHorizontalBox(Zone_Text);
		ZoneSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ZoneSlot->SetVerticalAlignment(VAlign_Center);

		Attack_Text = MakeDetailText(*WidgetTree, TEXT("Attack_Text"), 11.0f, true, DetailInk);
		Attack_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* AttackSlot = MetaRow->AddChildToHorizontalBox(Attack_Text);
		AttackSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		AttackSlot->SetVerticalAlignment(VAlign_Center);
		AttackSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));

		Defense_Text = MakeDetailText(*WidgetTree, TEXT("Defense_Text"), 11.0f, true, DetailInk);
		Defense_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* DefenseSlot = MetaRow->AddChildToHorizontalBox(Defense_Text);
		DefenseSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		DefenseSlot->SetVerticalAlignment(VAlign_Center);
		DefenseSlot->SetPadding(FMargin(0.0f, 0.0f, 14.0f, 0.0f));

		Cost_Text = MakeDetailText(*WidgetTree, TEXT("Cost_Text"), 11.0f, true, DetailGold);
		Cost_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* CostSlot = MetaRow->AddChildToHorizontalBox(Cost_Text);
		CostSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		CostSlot->SetVerticalAlignment(VAlign_Center);
		CostSlot->SetPadding(FMargin(0.0f, 0.0f, 14.0f, 0.0f));

		MaterialCount_Text = MakeDetailText(*WidgetTree, TEXT("MaterialCount_Text"), 11.0f, true, DetailMuted);
		MaterialCount_Text->SetJustification(ETextJustify::Right);
		UHorizontalBoxSlot* MaterialSlot = MetaRow->AddChildToHorizontalBox(MaterialCount_Text);
		MaterialSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
		MaterialSlot->SetVerticalAlignment(VAlign_Center);

		NativeEffectPanel_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeDetailEffectPanel"));
		NativeEffectPanel_Border->SetBrush(MakeDetailRoundedBrush(4.0f));
		NativeEffectPanel_Border->SetBrushColor(FLinearColor(DetailGold.R, DetailGold.G, DetailGold.B, 0.58f));
		NativeEffectPanel_Border->SetPadding(FMargin(1.0f));
		UVerticalBoxSlot* EffectPanelSlot = Column->AddChildToVerticalBox(NativeEffectPanel_Border);
		EffectPanelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UBorder* EffectSurface = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeDetailEffectSurface"));
		EffectSurface->SetBrush(MakeDetailRoundedBrush(3.0f));
		EffectSurface->SetBrushColor(DetailEffectGlass);
		EffectSurface->SetPadding(FMargin(11.0f, 9.0f));
		NativeEffectPanel_Border->SetContent(EffectSurface);

		UOverlay* EffectOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("NativeDetailEffectOverlay"));
		EffectSurface->SetContent(EffectOverlay);

		UVerticalBox* EffectColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NativeDetailEffectColumn"));
		UOverlaySlot* EffectColumnSlot = EffectOverlay->AddChildToOverlay(EffectColumn);
		EffectColumnSlot->SetHorizontalAlignment(HAlign_Fill);
		EffectColumnSlot->SetVerticalAlignment(VAlign_Fill);

		NativeRuntimeStatusLabel_Text = MakeDetailText(
			*WidgetTree,
			TEXT("NativeRuntimeStatusLabel"),
			9.0f,
			true,
			DetailMuted);
		NativeRuntimeStatusLabel_Text->SetText(NSLOCTEXT("TCGNativeDetail", "Status", "STATUS"));
		NativeRuntimeStatusLabel_Text->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* StatusLabelSlot = EffectColumn->AddChildToVerticalBox(NativeRuntimeStatusLabel_Text))
		{
			StatusLabelSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 3.0f));
		}
		NativeRuntimeStatus_Box = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("NativeRuntimeStatusBox"));
		NativeRuntimeStatus_Box->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* StatusBoxSlot = EffectColumn->AddChildToVerticalBox(NativeRuntimeStatus_Box))
		{
			StatusBoxSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
		}

		NativeRuntimeStatus_Text = MakeDetailText(
			*WidgetTree,
			TEXT("NativeRuntimeStatus"),
			10.0f,
			true,
			DetailInk);
		NativeRuntimeStatus_Text->SetAutoWrapText(true);
		NativeRuntimeStatus_Text->SetVisibility(ESlateVisibility::Collapsed);

		UTextBlock* EffectsLabel = MakeDetailText(*WidgetTree, TEXT("NativeEffectsLabel"), 9.0f, true, DetailMuted);
		EffectsLabel->SetText(NSLOCTEXT("TCGNativeDetail", "Effects", "PRINTED EFFECTS"));
		UVerticalBoxSlot* EffectsLabelSlot = EffectColumn->AddChildToVerticalBox(EffectsLabel);
		EffectsLabelSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 7.0f));

		UScrollBox* EffectsScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("NativeEffectsScroll"));
		UVerticalBoxSlot* EffectsScrollSlot = EffectColumn->AddChildToVerticalBox(EffectsScroll);
		EffectsScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UVerticalBox* EffectsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("EffectText_VerticalBox"));
		EffectText_VerticalBox = EffectsBox;
		EffectsScroll->AddChild(EffectsBox);

		NativeEmptyHint_Text = MakeDetailText(*WidgetTree, TEXT("NativeDetailEmptyHint"), 10.0f, false, DetailMuted);
		NativeEmptyHint_Text->SetAutoWrapText(true);
		NativeEmptyHint_Text->SetJustification(ETextJustify::Center);
		NativeEmptyHint_Text->SetText(NSLOCTEXT("TCGNativeDetail", "EmptyHintWithDefense", "Select a card to inspect its element, Cost, ATK, DEF, Essence, and effects."));
		UOverlaySlot* EmptyHintSlot = EffectOverlay->AddChildToOverlay(NativeEmptyHint_Text);
		EmptyHintSlot->SetHorizontalAlignment(HAlign_Center);
		EmptyHintSlot->SetVerticalAlignment(VAlign_Center);
		EmptyHintSlot->SetPadding(FMargin(14.0f));
	}

	return Super::RebuildWidget();
}

void UTCGCardDetailWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshCardDataText();
}

void UTCGCardDetailWidgetBase::SetCardData(const FTCGCardWidgetData& InCardData)
{
	CardData = InCardData;
	bHasCardData = true;
	RefreshCardDataText();
	BP_OnCardDataChanged();
}

void UTCGCardDetailWidgetBase::ClearCardData()
{
	CardData = FTCGCardWidgetData();
	bHasCardData = false;
	RefreshCardDataText();
	BP_OnCardDataCleared();
}

void UTCGCardDetailWidgetBase::RefreshCardDataText()
{
	const int32 PrintedAttack = CardData.PrintedAttack != 0 || CardData.Attack == 0
		? CardData.PrintedAttack
		: CardData.Attack;
	const int32 PrintedDefense = CardData.PrintedDefense != 0 || CardData.Defense == 0
		? CardData.PrintedDefense
		: CardData.Defense;
	if (CardName_Text)
	{
		CardName_Text->SetText(bHasCardData ? CardData.CardName : NSLOCTEXT("TCGCardDetail", "DefaultCardName", "Select a Card"));
	}

	if (Attack_Text)
	{
		if (bUsingNativeLayout || Defense_Text)
		{
			Attack_Text->SetText(bHasCardData
				? FText::Format(NSLOCTEXT("TCGCardDetail", "NativeAttackFormat", "ATK  {0}"), FText::AsNumber(PrintedAttack))
				: (bUsingNativeLayout
					? FText::GetEmpty()
					: NSLOCTEXT("TCGCardDetail", "NoAttack", "ATK  -")));
		}
		else
		{
			Attack_Text->SetText(bHasCardData
				? FText::Format(
					NSLOCTEXT("TCGCardDetail", "AttackDefenseFormat", "ATK  {0}   DEF  {1}"),
					FText::AsNumber(PrintedAttack),
					FText::AsNumber(PrintedDefense))
				: NSLOCTEXT("TCGCardDetail", "NoAttackDefense", "ATK  -   DEF  -"));
		}
	}

	if (Defense_Text)
	{
		Defense_Text->SetText(bHasCardData
			? FText::Format(
				NSLOCTEXT("TCGCardDetail", "DefenseFormat", "DEF  {0}"),
				FText::AsNumber(PrintedDefense))
			: (bUsingNativeLayout
				? FText::GetEmpty()
				: NSLOCTEXT("TCGCardDetail", "NoDefense", "DEF  -")));
	}

	if (Element_Text)
	{
		Element_Text->SetText(bHasCardData
			? FText::FromName(CardData.Element)
			: NSLOCTEXT("TCGCardDetail", "NoElement", "CARD DETAILS"));
		Element_Text->SetColorAndOpacity(FSlateColor(
			bHasCardData ? GetDetailElementAccent(CardData.Element) : DetailMuted));
	}

	if (Cost_Text)
	{
		Cost_Text->SetText(bHasCardData
			? FText::Format(NSLOCTEXT("TCGCardDetail", "CostFormat", "COST  {0}"), FText::AsNumber(CardData.Cost))
			: (bUsingNativeLayout
				? FText::GetEmpty()
				: NSLOCTEXT("TCGCardDetail", "NoCost", "COST  -")));
	}

	if (Zone_Text)
	{
		const FText ZoneLabel = CardData.ZoneLabel.IsEmpty() ? NSLOCTEXT("TCGCardDetail", "NoZoneLabel", "Hand") : CardData.ZoneLabel;
		Zone_Text->SetText(bHasCardData
			? FText::Format(NSLOCTEXT("TCGCardDetail", "ZoneFormat", "ZONE  {0}"), ZoneLabel)
			: FText::GetEmpty());
	}

	if (MaterialCount_Text)
	{
		MaterialCount_Text->SetText(bHasCardData
			? FText::Format(NSLOCTEXT("TCGCardDetail", "EssenceFormat", "{0} ESSENCE"), FText::AsNumber(CardData.MaterialCount))
			: FText::GetEmpty());
	}

	RefreshNativeDetailStyle();
}

void UTCGCardDetailWidgetBase::RefreshNativeDetailStyle()
{
	if (!bUsingNativeLayout)
	{
		if (EffectText_VerticalBox && !bHasCardData)
		{
			EffectText_VerticalBox->ClearChildren();
		}
		return;
	}

	const FLinearColor Accent = GetDetailElementAccent(CardData.Element);
	UTexture2D* Artwork = bHasCardData ? CardData.CardArt.Get() : nullptr;
	const bool bHasArtwork = Artwork != nullptr;
	if (NativeFrame_Border)
	{
		NativeFrame_Border->SetBrushColor(DetailGold);
	}
	if (Element_Text)
	{
		FSlateFontInfo ElementFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 8.0f);
		ElementFont.OutlineSettings = bHasArtwork
			? FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.72f))
			: FFontOutlineSettings();
		Element_Text->SetFont(ElementFont);
		Element_Text->SetColorAndOpacity(FSlateColor(bHasCardData ? Accent : DetailMuted));
		Element_Text->SetShadowOffset(bHasArtwork ? FVector2D(1.0f, 1.0f) : FVector2D::ZeroVector);
		Element_Text->SetShadowColorAndOpacity(bHasArtwork
			? FLinearColor(0.0f, 0.0f, 0.0f, 0.94f)
			: FLinearColor::Transparent);
	}
	if (CardName_Text)
	{
		FSlateFontInfo NameFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14.0f);
		NameFont.OutlineSettings = bHasArtwork
			? FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.80f))
			: FFontOutlineSettings();
		CardName_Text->SetFont(NameFont);
		CardName_Text->SetColorAndOpacity(FSlateColor(bHasArtwork ? DetailTitle : DetailInk));
		CardName_Text->SetShadowColorAndOpacity(bHasArtwork
			? FLinearColor(0.0f, 0.0f, 0.0f, 0.94f)
			: FLinearColor::Transparent);
	}
	if (Attack_Text)
	{
		Attack_Text->SetColorAndOpacity(FSlateColor(bHasCardData ? DetailInk : DetailMuted));
	}
	if (Defense_Text)
	{
		Defense_Text->SetColorAndOpacity(FSlateColor(bHasCardData ? DetailInk : DetailMuted));
	}
	if (Cost_Text)
	{
		Cost_Text->SetColorAndOpacity(FSlateColor(bHasCardData ? DetailGold : DetailMuted));
	}
	if (NativeArt_Border)
	{
		// The complete inspector card supplies its own frame and surface. Keeping a
		// second tinted art backing visible makes it read as a faded duplicate.
		NativeArt_Border->SetBrushColor(bHasCardData
			? FLinearColor::Transparent
			: FLinearColor(0.82f, 0.82f, 0.80f, 1.0f));
		NativeArt_Border->SetPadding(bHasCardData ? FMargin(0.0f) : FMargin(1.0f));
	}
	if (NativePreviewCard_Widget)
	{
		if (bHasCardData)
		{
			FTCGCardWidgetData PreviewData = CardData;
			PreviewData.HandIndex = INDEX_NONE;
			PreviewData.SourceObject = nullptr;
			PreviewData.bIsFaceDown = false;
			PreviewData.bIsPlayable = false;
			PreviewData.bCanOverlay = false;
			PreviewData.bIsChoiceEligible = false;
			PreviewData.bIsChoiceSelected = false;
			PreviewData.bCanActivate = false;

			NativePreviewCard_Widget->SetHoverPresentationEnabled(false);
			NativePreviewCard_Widget->SetPlayablePresentationEnabled(false);
			NativePreviewCard_Widget->SetInspectorPreviewPresentationEnabled(true);
			NativePreviewCard_Widget->ClearEffectActivationPresentation();
			NativePreviewCard_Widget->SetSelected(false);
			NativePreviewCard_Widget->SetCardData(PreviewData);
			// The preview itself is read-only, but status-badge children remain
			// hit-testable so their glossary tooltips can be inspected directly.
			NativePreviewCard_Widget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			NativePreviewCard_Widget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (NativeArtwork_Image)
	{
		if (Artwork)
		{
			NativeArtwork_Image->SetBrush(MakeDetailRoundedArtworkBrush(*Artwork, DetailArtworkSize, 6.0f));
			NativeArtwork_Image->SetColorAndOpacity(FLinearColor::White);
			NativeArtwork_Image->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			NativeArtwork_Image->SetBrush(FSlateBrush());
			NativeArtwork_Image->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (NativeArtMonogram_Text)
	{
		NativeArtMonogram_Text->SetText(NSLOCTEXT("TCGNativeDetail", "EmptyCardMark", "?"));
		NativeArtMonogram_Text->SetVisibility(bHasCardData
			? ESlateVisibility::Collapsed
			: ESlateVisibility::HitTestInvisible);
	}
	if (NativeEmptyHint_Text)
	{
		NativeEmptyHint_Text->SetVisibility(bHasCardData ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (NativeRuntimeStatus_Text)
	{
		const bool bHasRuntimeStatuses = bHasCardData
			&& (TCGEffectText::GetTotalBurnDamagePerTick(CardData) > 0
				|| CardData.GrantedBurnAdjacentAlliesOnDeathTurns > 0
				|| CardData.bCursed
				|| CardData.GrantedDeathwatchAttackBonus != 0
				|| CardData.GrantedDeathwatchDefenseBonus != 0);
		// Native layouts use distinct high-contrast, hoverable rows below. This
		// remains the readable fallback for existing Blueprint-authored inspectors.
		if (!NativeRuntimeStatus_Box)
		{
			TArray<FString> RuntimeStatuses;
			if (bHasCardData && TCGEffectText::GetTotalBurnDamagePerTick(CardData) > 0)
			{
				RuntimeStatuses.Add(
					TCGEffectText::GetStackedBurnStatusToolTip(CardData).ToString());
			}
			if (bHasCardData && CardData.GrantedBurnAdjacentAlliesOnDeathTurns > 0)
			{
				RuntimeStatuses.Add(FString::Printf(
					TEXT("DEATHMARK - Burn adjacent allies for %d turn(s) on death."),
					CardData.GrantedBurnAdjacentAlliesOnDeathTurns));
			}
			if (bHasCardData && CardData.bCursed)
			{
				RuntimeStatuses.Add(
					TCGEffectText::GetRuntimeCurseStatusToolTip().ToString());
			}
			if (bHasCardData
				&& (CardData.GrantedDeathwatchAttackBonus != 0
					|| CardData.GrantedDeathwatchDefenseBonus != 0))
			{
				RuntimeStatuses.Add(
					TCGEffectText::GetRuntimeGrantedDeathwatchStatusToolTip(
						CardData.GrantedDeathwatchAttackBonus,
						CardData.GrantedDeathwatchDefenseBonus).ToString());
			}
			NativeRuntimeStatus_Text->SetText(FText::FromString(FString::Join(RuntimeStatuses, TEXT("\n"))));
			NativeRuntimeStatus_Text->SetColorAndOpacity(FSlateColor(DetailInk));
			NativeRuntimeStatus_Text->SetToolTipText(FText::FromString(FString::Join(RuntimeStatuses, TEXT("\n"))));
			NativeRuntimeStatus_Text->SetVisibility(bHasRuntimeStatuses
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);
		}
		else
		{
			NativeRuntimeStatus_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeRuntimeStatusLabel_Text)
		{
			NativeRuntimeStatusLabel_Text->SetVisibility(!bHasRuntimeStatuses
				? ESlateVisibility::Collapsed
				: ESlateVisibility::HitTestInvisible);
		}
	}
	if (NativeRuntimeStatus_Box && WidgetTree)
	{
		NativeRuntimeStatus_Box->ClearChildren();
		if (bHasCardData && TCGEffectText::GetTotalBurnDamagePerTick(CardData) > 0)
		{
			const FText BurnToolTip = TCGEffectText::GetStackedBurnStatusToolTip(CardData);
			UBorder* BurnRow = MakeRuntimeStatusRow(
				*WidgetTree,
				TEXT("NativeDetailBurnStatus"),
				FLinearColor(0.38f, 0.045f, 0.025f, 0.97f),
				LoadDetailBurnStatusIcon(),
				TCGEffectText::GetBurnStatusIconFallbackText(),
				FText::Format(
					NSLOCTEXT("TCGNativeDetail", "BurnStatusTitle", "BURN ({0})"),
					FText::AsNumber(TCGEffectText::GetTotalBurnDamagePerTick(CardData))),
				TCGEffectText::GetStackedBurnStatusSummary(CardData),
				BurnToolTip);
			if (UVerticalBoxSlot* BurnSlot = NativeRuntimeStatus_Box->AddChildToVerticalBox(BurnRow))
			{
				BurnSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
			}
		}
		if (bHasCardData && CardData.GrantedBurnAdjacentAlliesOnDeathTurns > 0)
		{
			const FText DeathmarkToolTip = TCGEffectText::GetRuntimeDeathmarkStatusToolTip(
				1,
				CardData.GrantedBurnAdjacentAlliesOnDeathTurns);
			NativeRuntimeStatus_Box->AddChildToVerticalBox(MakeRuntimeStatusRow(
				*WidgetTree,
				TEXT("NativeDetailDeathmarkStatus"),
				FLinearColor(0.25f, 0.075f, 0.36f, 0.97f),
				nullptr,
				FText::FromString(TEXT("\u25C6")),
				NSLOCTEXT("TCGNativeDetail", "DeathmarkStatusTitle", "DEATHMARK"),
				FText::Format(
					NSLOCTEXT("TCGNativeDetail", "DeathmarkStatusTurns", "BURN FOR {0} TURN(S)"),
					FText::AsNumber(CardData.GrantedBurnAdjacentAlliesOnDeathTurns)),
				DeathmarkToolTip));
		}
		if (bHasCardData && CardData.bCursed)
		{
			UBorder* CurseRow = MakeRuntimeStatusRow(
				*WidgetTree,
				TEXT("NativeDetailCurseStatus"),
				FLinearColor(0.20f, 0.035f, 0.34f, 0.97f),
				nullptr,
				FText::FromString(TEXT("\u2726")),
				NSLOCTEXT("TCGNativeDetail", "CurseStatusTitle", "CURSED"),
				NSLOCTEXT("TCGNativeDetail", "CurseStatusSummary", "LOSE 1 AETHER WHEN DESTROYED"),
				TCGEffectText::GetRuntimeCurseStatusToolTip());
			if (UVerticalBoxSlot* CurseSlot = NativeRuntimeStatus_Box->AddChildToVerticalBox(CurseRow))
			{
				CurseSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
			}
		}
		if (bHasCardData
			&& (CardData.GrantedDeathwatchAttackBonus != 0
				|| CardData.GrantedDeathwatchDefenseBonus != 0))
		{
			const FString GrantedStats = FString::Printf(
				TEXT("%+d/%+d"),
				CardData.GrantedDeathwatchAttackBonus,
				CardData.GrantedDeathwatchDefenseBonus);
			UBorder* DeathwatchRow = MakeRuntimeStatusRow(
				*WidgetTree,
				TEXT("NativeDetailGrantedDeathwatchStatus"),
				FLinearColor(0.39f, 0.055f, 0.20f, 0.97f),
				nullptr,
				FText::FromString(TEXT("\u25C6")),
				NSLOCTEXT("TCGNativeDetail", "GrantedDeathwatchStatusTitle", "DEATHWATCH"),
				FText::Format(
					NSLOCTEXT(
						"TCGNativeDetail",
						"GrantedDeathwatchStatusSummary",
						"GAIN {0} WHEN A UNIT IS DESTROYED"),
					FText::FromString(GrantedStats)),
				TCGEffectText::GetRuntimeGrantedDeathwatchStatusToolTip(
					CardData.GrantedDeathwatchAttackBonus,
					CardData.GrantedDeathwatchDefenseBonus));
			if (UVerticalBoxSlot* DeathwatchSlot = NativeRuntimeStatus_Box->AddChildToVerticalBox(DeathwatchRow))
			{
				DeathwatchSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
			}
		}
		NativeRuntimeStatus_Box->SetVisibility(
			NativeRuntimeStatus_Box->GetChildrenCount() > 0
				? ESlateVisibility::Visible
				: ESlateVisibility::Collapsed);
	}

	if (!EffectText_VerticalBox || !WidgetTree)
	{
		return;
	}

	EffectText_VerticalBox->ClearChildren();
	if (!bHasCardData)
	{
		return;
	}

	if (CardData.Effects.Num() == 0)
	{
		UTextBlock* NoEffects = MakeDetailText(*WidgetTree, NAME_None, 11.0f, false, DetailMuted);
		NoEffects->SetAutoWrapText(true);
		NoEffects->SetText(NSLOCTEXT("TCGNativeDetail", "NoEffects", "No printed effect."));
		EffectText_VerticalBox->AddChild(NoEffects);
		return;
	}

	TSet<FString> SeenDescriptions;
	int32 AddedEffectCount = 0;
	for (const FTCGUIEffectLine& Effect : CardData.Effects)
	{
		FString Description = Effect.EffectText.ToString();
		Description.TrimStartAndEndInline();
		if (Description.IsEmpty())
		{
			continue;
		}

		FString EffectName = Effect.EffectName.ToString();
		EffectName.TrimStartAndEndInline();

		const FString DeduplicationKey = (EffectName + TEXT("|") + Description).ToLower();
		if (SeenDescriptions.Contains(DeduplicationKey))
		{
			continue;
		}
		SeenDescriptions.Add(DeduplicationKey);

		UVerticalBox* EffectGroup = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), NAME_None);
		if (!EffectName.IsEmpty())
		{
			UTextBlock* EffectTitle = MakeDetailText(*WidgetTree, NAME_None, 10.0f, true, DetailInk);
			EffectTitle->SetAutoWrapText(true);
			EffectTitle->SetText(FText::FromString(EffectName));
			if (UVerticalBoxSlot* TitleSlot = EffectGroup->AddChildToVerticalBox(EffectTitle))
			{
				TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 3.0f));
			}
		}

		URichTextBlock* RulesText = WidgetTree->ConstructWidget<URichTextBlock>(
			URichTextBlock::StaticClass(), NAME_None);
		FTextBlockStyle RulesStyle;
		RulesStyle.SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11.0f));
		RulesStyle.SetColorAndOpacity(FSlateColor(DetailInk));
		RulesText->SetDefaultTextStyle(RulesStyle);
		RulesText->SetDecorators({ UTCGEffectBadgeDecorator::StaticClass() });
		RulesText->SetAutoWrapText(true);
		RulesText->SetLineHeightPercentage(1.08f);
		RulesText->SetText(TCGEffectText::BuildRichEffectText(Effect, CardData.Element, false));
		EffectGroup->AddChildToVerticalBox(RulesText);
		if (UVerticalBoxSlot* EffectSlot = Cast<UVerticalBoxSlot>(EffectText_VerticalBox->AddChild(EffectGroup)))
		{
			// The bottom padding is the visual blank line between independent effects.
			EffectSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
		}
		++AddedEffectCount;
	}

	if (AddedEffectCount == 0)
	{
		UTextBlock* NoDescription = MakeDetailText(*WidgetTree, NAME_None, 11.0f, false, DetailMuted);
		NoDescription->SetAutoWrapText(true);
		NoDescription->SetText(NSLOCTEXT("TCGNativeDetail", "NoEffectDescription", "No effect description is available for this Unit."));
		EffectText_VerticalBox->AddChild(NoDescription);
	}
}
