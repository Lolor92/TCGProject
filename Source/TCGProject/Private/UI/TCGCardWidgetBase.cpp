#include "UI/TCGCardWidgetBase.h"

#include "UI/TCGEffectBadgeDecorator.h"
#include "UI/TCGEffectTextFormatting.h"
#include "GameState/TCG_PresentationConstants.h"

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RichTextBlock.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor Ink(0.022f, 0.027f, 0.036f, 1.0f);
const FLinearColor EffectGlass(0.025f, 0.031f, 0.043f, 0.74f);
const FLinearColor EffectInk(0.94f, 0.95f, 0.97f, 0.94f);
const FLinearColor Paper(0.965f, 0.945f, 0.90f, 1.0f);
const FLinearColor WarmArtworkText(1.0f, 0.965f, 0.86f, 1.0f);
// Playability is a shared game-state cue, so it deliberately does not inherit
// the card's element color. This warm gold matches the board's UI accents and
// stays readable over both bright and dark artwork without looking neon.
const FLinearColor PlayableGold(0.82f, 0.62f, 0.22f, 1.0f);
const FLinearColor CardBackNavy(0.025f, 0.055f, 0.105f, 1.0f);
const FLinearColor CardBackNavyInset(0.045f, 0.105f, 0.18f, 1.0f);
// Combat values use one shared neutral color across every element. Green and
// red are reserved for gameplay meaning: increased and reduced values.
const FLinearColor StatNeutral(0.94f, 0.95f, 0.97f, 1.0f);
const FLinearColor StatIncrease(0.18f, 0.90f, 0.35f, 1.0f);
const FLinearColor StatDecrease(0.96f, 0.20f, 0.16f, 1.0f);
constexpr float PlayableRestLift = -12.5f;
constexpr float SelectedLift = -28.0f;
constexpr float HoverLift = -42.0f;
constexpr float PresentationInterpSpeed = 13.0f;
constexpr float CompactHandInterpSpeed = PresentationInterpSpeed * 1.5f;
constexpr float PlayableBounceDuration = 0.62f;
constexpr float PlayableGlowPulseSpeed = 5.7f;
constexpr float StatusBadgeImpactRiseFraction = 0.22f;
constexpr float StatusBadgeImpactPeakScale = 3.0f;
constexpr float EffectRulesWrapWidth = 132.0f;
constexpr float EffectRulesContentHeight = 49.0f;
constexpr int32 InspectorRulesMaximumFontSize = 6;
constexpr int32 InspectorRulesMinimumFontSize = 1;

float GetEffectActivationEnvelope(const float Timeline)
{
	const float ClampedTimeline = FMath::Clamp(Timeline, 0.0f, 1.0f);
	if (ClampedTimeline < 0.42f)
	{
		return FMath::SmoothStep(0.0f, 1.0f, ClampedTimeline / 0.42f);
	}
	if (ClampedTimeline <= 0.58f)
	{
		return 1.0f;
	}

	return 1.0f - FMath::SmoothStep(0.0f, 1.0f, (ClampedTimeline - 0.58f) / 0.42f);
}

float GetStatusBadgeImpactEnvelope(const float Timeline)
{
	const float ClampedTimeline = FMath::Clamp(Timeline, 0.0f, 1.0f);
	return ClampedTimeline < StatusBadgeImpactRiseFraction
		? FMath::SmoothStep(
			0.0f,
			1.0f,
			ClampedTimeline / StatusBadgeImpactRiseFraction)
		: 1.0f - FMath::SmoothStep(
			0.0f,
			1.0f,
			(ClampedTimeline - StatusBadgeImpactRiseFraction)
				/ (1.0f - StatusBadgeImpactRiseFraction));
}

float GetStatChangePulseEnvelope(const float Timeline)
{
	const float ClampedTimeline = FMath::Clamp(Timeline, 0.0f, 1.0f);
	return ClampedTimeline < 0.5f
		? FMath::SmoothStep(0.0f, 1.0f, ClampedTimeline * 2.0f)
		: 1.0f - FMath::SmoothStep(0.0f, 1.0f, (ClampedTimeline - 0.5f) * 2.0f);
}

FLinearColor GetRestingStatValueColor(const int32 CurrentValue, const int32 PrintedValue)
{
	if (CurrentValue > PrintedValue)
	{
		return StatIncrease;
	}
	if (CurrentValue < PrintedValue)
	{
		return StatDecrease;
	}
	return StatNeutral;
}

FSlateBrush MakeRoundedBrush(const float CornerRadius, const FVector2f ImageSize = FVector2f::ZeroVector)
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

FBox2f MakeCardWidgetCoverUVRegion(
	const UTexture2D& Texture,
	const FVector2f TargetSize,
	const float VerticalSubjectCenter = 0.43f)
{
	const float SourceWidth = static_cast<float>(FMath::Max(Texture.GetSizeX(), 1));
	const float SourceHeight = static_cast<float>(FMath::Max(Texture.GetSizeY(), 1));
	const float SafeTargetWidth = FMath::Max(TargetSize.X, 1.0f);
	const float SafeTargetHeight = FMath::Max(TargetSize.Y, 1.0f);
	const float SourceAspect = SourceWidth / SourceHeight;
	const float TargetAspect = SafeTargetWidth / SafeTargetHeight;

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
		Minimum.Y = FMath::Clamp(
			VerticalSubjectCenter - (VisibleHeight * 0.5f),
			0.0f,
			1.0f - VisibleHeight);
		Maximum.Y = Minimum.Y + VisibleHeight;
	}

	return FBox2f(Minimum, Maximum);
}

FSlateBrush MakeRoundedArtworkBrush(
	UTexture2D& Texture,
	const FVector2f TargetSize,
	const float CornerRadius)
{
	FSlateBrush Brush = MakeRoundedBrush(CornerRadius, TargetSize);
	Brush.ImageType = ESlateBrushImageType::FullColor;
	Brush.SetResourceObject(&Texture);
	Brush.SetUVRegion(MakeCardWidgetCoverUVRegion(Texture, TargetSize));
	return Brush;
}

FLinearColor GetCardWidgetElementAccent(const FName Element)
{
	const FString ElementName = Element.ToString();
	if (ElementName.Equals(TEXT("Fire"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.90f, 0.24f, 0.18f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Water"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.08f, 0.54f, 0.72f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Wind"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.16f, 0.66f, 0.49f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Earth"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.67f, 0.43f, 0.16f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Light"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.94f, 0.68f, 0.18f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Dark"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.42f, 0.24f, 0.60f, 1.0f);
	}

	return FLinearColor(0.26f, 0.46f, 0.58f, 1.0f);
}

FLinearColor GetElementFrameColor(const FName Element)
{
	const FString ElementName = Element.ToString();
	if (ElementName.Equals(TEXT("Fire"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.67f, 0.12f, 0.09f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Water"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.05f, 0.34f, 0.55f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Wind"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.08f, 0.43f, 0.27f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Earth"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.43f, 0.26f, 0.11f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Light"), ESearchCase::IgnoreCase))
	{
		return FLinearColor(0.90f, 0.76f, 0.39f, 1.0f);
	}
	if (ElementName.Equals(TEXT("Dark"), ESearchCase::IgnoreCase))
	{
		return Ink;
	}

	return FLinearColor(0.19f, 0.30f, 0.36f, 1.0f);
}

UTexture2D* LoadBurnStatusIcon()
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

UTexture2D* LoadDeathBrokenGlassOverlay()
{
	static TWeakObjectPtr<UTexture2D> CachedOverlay;
	static bool bLoadAttempted = false;
	if (!bLoadAttempted)
	{
		bLoadAttempted = true;
		CachedOverlay = Cast<UTexture2D>(FSoftObjectPath(
			TEXT("/Game/UI/Effects/T_Death_BrokenGlass.T_Death_BrokenGlass")).TryLoad());
	}
	return CachedOverlay.Get();
}

FLinearColor GetEffectTargetGlowColor(
	const ETCGEffectTargetConfirmationTone Tone)
{
	return Tone == ETCGEffectTargetConfirmationTone::Beneficial
		? FLinearColor(0.035f, 1.0f, 0.16f, 1.0f)
		: FLinearColor(1.0f, 0.025f, 0.012f, 1.0f);
}

FLinearColor GetEffectTargetVeilColor(
	const ETCGEffectTargetConfirmationTone Tone)
{
	return Tone == ETCGEffectTargetConfirmationTone::Beneficial
		? FLinearColor(0.015f, 0.58f, 0.075f, 1.0f)
		: FLinearColor(0.74f, 0.01f, 0.008f, 1.0f);
}

UTexture2D* LoadEffectTargetReticle(
	const ETCGEffectTargetConfirmationTone Tone)
{
	static TWeakObjectPtr<UTexture2D> CachedHarmfulReticle;
	static TWeakObjectPtr<UTexture2D> CachedBeneficialReticle;
	static bool bHarmfulLoadAttempted = false;
	static bool bBeneficialLoadAttempted = false;
	const bool bBeneficial = Tone == ETCGEffectTargetConfirmationTone::Beneficial;
	TWeakObjectPtr<UTexture2D>& CachedReticle = bBeneficial
		? CachedBeneficialReticle
		: CachedHarmfulReticle;
	bool& bLoadAttempted = bBeneficial
		? bBeneficialLoadAttempted
		: bHarmfulLoadAttempted;
	if (!bLoadAttempted)
	{
		bLoadAttempted = true;
		CachedReticle = Cast<UTexture2D>(
			(bBeneficial
				? TCGEffectText::GetPositiveEffectTargetReticleAssetPath()
				: TCGEffectText::GetEffectTargetReticleAssetPath()).TryLoad());
	}
	return CachedReticle.Get();
}

UTextBlock* MakeText(UWidgetTree& Tree, const FName Name, const float Size, const bool bBold, const FLinearColor& Color)
{
	UTextBlock* Text = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
	Text->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	Text->SetColorAndOpacity(FSlateColor(Color));
	return Text;
}

int32 GetInspectorRulesFontSize(const FText& RulesText)
{
	for (int32 FontSize = InspectorRulesMaximumFontSize;
		FontSize >= InspectorRulesMinimumFontSize;
		--FontSize)
	{
		const TSharedRef<STextBlock> Probe = SNew(STextBlock)
			.Text(RulesText)
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), FontSize))
			.AutoWrapText(false)
			.WrapTextAt(EffectRulesWrapWidth)
			.LineHeightPercentage(0.90f);

		// Probe the same Slate widget and wrapping rules used by UTextBlock. This
		// keeps the real text width intact and adapts only the preview font size.
		Probe->SlatePrepass(1.0f);
		if (Probe->GetDesiredSize().Y <= EffectRulesContentHeight)
		{
			return FontSize;
		}
	}

	return InspectorRulesMinimumFontSize;
}

UBorder* MakeChainLink(
	UWidgetTree& Tree,
	const FName OuterName,
	const FName InnerName,
	const FLinearColor& LinkColor)
{
	UBorder* Outer = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), OuterName);
	Outer->SetBrush(MakeRoundedBrush(5.0f, FVector2f(24.0f, 11.0f)));
	Outer->SetBrushColor(LinkColor);
	Outer->SetPadding(FMargin(2.2f));
	Outer->SetVisibility(ESlateVisibility::HitTestInvisible);

	UBorder* Inner = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), InnerName);
	Inner->SetBrush(MakeRoundedBrush(3.0f, FVector2f(19.6f, 6.6f)));
	Inner->SetBrushColor(FLinearColor(0.018f, 0.055f, 0.075f, 0.96f));
	Inner->SetVisibility(ESlateVisibility::HitTestInvisible);
	Outer->SetContent(Inner);
	return Outer;
}

}

TSharedRef<SWidget> UTCGCardWidgetBase::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		bUsingNativeLayout = true;

		NativeRoot_SizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativeCardSize"));
		NativeRoot_SizeBox->SetWidthOverride(156.0f);
		NativeRoot_SizeBox->SetHeightOverride(224.0f);
		WidgetTree->RootWidget = NativeRoot_SizeBox;

		UOverlay* CardRootOverlay = WidgetTree->ConstructWidget<UOverlay>(
			UOverlay::StaticClass(), TEXT("NativeCardRootOverlay"));
		CardRootOverlay->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		NativeRoot_SizeBox->SetContent(CardRootOverlay);
		NativeCardRoot_Overlay = CardRootOverlay;

		NativePlayableGlow_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativePlayableGlow"));
		NativePlayableGlow_Border->SetBrush(MakeRoundedBrush(8.0f, FVector2f(156.0f, 224.0f)));
		NativePlayableGlow_Border->SetBrushColor(PlayableGold);
		NativePlayableGlow_Border->SetRenderOpacity(0.0f);
		NativePlayableGlow_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativePlayableGlow_Border->SetRenderScale(FVector2D(1.0275f, 1.02f));
		NativePlayableGlow_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
		UOverlaySlot* GlowSlot = CardRootOverlay->AddChildToOverlay(NativePlayableGlow_Border);
		GlowSlot->SetHorizontalAlignment(HAlign_Fill);
		GlowSlot->SetVerticalAlignment(VAlign_Fill);

		NativeBurnTickGlow_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeBurnTickGlow"));
		NativeBurnTickGlow_Border->SetBrush(
			MakeRoundedBrush(8.0f, FVector2f(156.0f, 224.0f)));
		NativeBurnTickGlow_Border->SetBrushColor(
			FLinearColor(1.0f, 0.025f, 0.012f, 1.0f));
		NativeBurnTickGlow_Border->SetRenderOpacity(0.0f);
		NativeBurnTickGlow_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeBurnTickGlow_Border->SetRenderScale(FVector2D(1.07f, 1.05f));
		NativeBurnTickGlow_Border->SetVisibility(ESlateVisibility::Collapsed);
		UOverlaySlot* BurnTickGlowSlot =
			CardRootOverlay->AddChildToOverlay(NativeBurnTickGlow_Border);
		BurnTickGlowSlot->SetHorizontalAlignment(HAlign_Fill);
		BurnTickGlowSlot->SetVerticalAlignment(VAlign_Fill);

		NativeTargetGlow_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeEffectTargetGlow"));
		NativeTargetGlow_Border->SetBrush(MakeRoundedBrush(8.0f, FVector2f(156.0f, 224.0f)));
		NativeTargetGlow_Border->SetBrushColor(FLinearColor(1.0f, 0.025f, 0.012f, 1.0f));
		NativeTargetGlow_Border->SetRenderOpacity(0.0f);
		NativeTargetGlow_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeTargetGlow_Border->SetRenderScale(FVector2D(1.07f, 1.05f));
		NativeTargetGlow_Border->SetVisibility(ESlateVisibility::Collapsed);
		UOverlaySlot* TargetGlowSlot = CardRootOverlay->AddChildToOverlay(NativeTargetGlow_Border);
		TargetGlowSlot->SetHorizontalAlignment(HAlign_Fill);
		TargetGlowSlot->SetVerticalAlignment(VAlign_Fill);

		NativeFrame_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeCardFrame"));
		NativeFrame_Border->SetBrush(MakeRoundedBrush(6.0f, FVector2f(156.0f, 224.0f)));
		NativeFrame_Border->SetPadding(FMargin(2.0f));
		NativeFrame_Border->SetBrushColor(Ink);
		UOverlaySlot* FrameSlot = CardRootOverlay->AddChildToOverlay(NativeFrame_Border);
		FrameSlot->SetHorizontalAlignment(HAlign_Fill);
		FrameSlot->SetVerticalAlignment(VAlign_Fill);

		NativeBody_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeCardBody"));
		NativeBody_Border->SetBrush(MakeRoundedBrush(5.0f, FVector2f(152.0f, 220.0f)));
		NativeBody_Border->SetPadding(FMargin(2.0f));
		NativeBody_Border->SetBrushColor(Ink);
		NativeFrame_Border->SetContent(NativeBody_Border);

		NativeArt_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeCardArt"));
		NativeArt_Border->SetBrush(MakeRoundedBrush(4.0f, FVector2f(148.0f, 216.0f)));
		NativeArt_Border->SetPadding(FMargin(0.0f));
		NativeBody_Border->SetContent(NativeArt_Border);

		UOverlay* ArtOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("NativeArtOverlay"));
		ArtOverlay->SetClipping(EWidgetClipping::ClipToBounds);
		NativeArt_Border->SetContent(ArtOverlay);

		NativeArtwork_Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("NativeArtworkImage"));
		NativeArtwork_Image->SetVisibility(ESlateVisibility::Collapsed);
		UOverlaySlot* ArtworkSlot = ArtOverlay->AddChildToOverlay(NativeArtwork_Image);
		ArtworkSlot->SetHorizontalAlignment(HAlign_Fill);
		ArtworkSlot->SetVerticalAlignment(VAlign_Fill);

		// This child is deliberately inserted immediately after the artwork. Overlay
		// paint order therefore keeps the fracture above the illustration but below
		// the name, Cost, statuses, rules panel, and ATK/DEF badges added afterward.
		NativeDeathOverlay_Image = WidgetTree->ConstructWidget<UImage>(
			UImage::StaticClass(), TEXT("NativeDeathBrokenGlassOverlay"));
		NativeDeathOverlay_Image->SetClipping(EWidgetClipping::ClipToBounds);
		NativeDeathOverlay_Image->SetColorAndOpacity(FLinearColor::White);
		NativeDeathOverlay_Image->SetRenderOpacity(0.0f);
		NativeDeathOverlay_Image->SetVisibility(ESlateVisibility::Collapsed);
		if (UTexture2D* DeathOverlayTexture = LoadDeathBrokenGlassOverlay())
		{
			NativeDeathOverlay_Image->SetBrushFromTexture(DeathOverlayTexture, false);
		}
		UOverlaySlot* DeathOverlaySlot = ArtOverlay->AddChildToOverlay(
			NativeDeathOverlay_Image);
		DeathOverlaySlot->SetHorizontalAlignment(HAlign_Fill);
		DeathOverlaySlot->SetVerticalAlignment(VAlign_Fill);

		NativeArtMonogram_Text = MakeText(*WidgetTree, TEXT("NativeArtMonogram"), 52.0f, true, FLinearColor(1.0f, 1.0f, 1.0f, 0.58f));
		NativeArtMonogram_Text->SetJustification(ETextJustify::Center);
		UOverlaySlot* MonogramSlot = ArtOverlay->AddChildToOverlay(NativeArtMonogram_Text);
		MonogramSlot->SetHorizontalAlignment(HAlign_Center);
		MonogramSlot->SetVerticalAlignment(VAlign_Center);

		NativeCardBackMark_Text = MakeText(
			*WidgetTree,
			TEXT("NativeCardBackMark"),
			16.0f,
			true,
			PlayableGold);
		NativeCardBackMark_Text->SetText(NSLOCTEXT("TCGNativeCard", "CardBackMark", "TCG"));
		NativeCardBackMark_Text->SetJustification(ETextJustify::Center);
		NativeCardBackMark_Text->SetShadowOffset(FVector2D(1.0f, 1.0f));
		NativeCardBackMark_Text->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f));
		NativeCardBackMark_Text->SetVisibility(ESlateVisibility::Collapsed);
		UOverlaySlot* CardBackMarkSlot = ArtOverlay->AddChildToOverlay(NativeCardBackMark_Text);
		CardBackMarkSlot->SetHorizontalAlignment(HAlign_Center);
		CardBackMarkSlot->SetVerticalAlignment(VAlign_Center);

		// Keep the name directly over the artwork, like a printed full-art card, rather
		// than reserving a separate opaque nameplate at the top.
		NativeHeader_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeCardHeader"));
		// Reserve the upper-right corner for the printed Cost badge so long names
		// ellipsize cleanly instead of drawing underneath it.
		NativeHeader_Border->SetPadding(FMargin(8.0f, 5.0f, 36.0f, 0.0f));
		NativeHeader_Border->SetBrushColor(FLinearColor::Transparent);
		UOverlaySlot* HeaderSlot = ArtOverlay->AddChildToOverlay(NativeHeader_Border);
		HeaderSlot->SetHorizontalAlignment(HAlign_Fill);
		HeaderSlot->SetVerticalAlignment(VAlign_Top);

		UVerticalBox* HeaderColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("NativeHeaderColumn"));
		NativeHeader_Border->SetContent(HeaderColumn);

		CardName_Text = MakeText(*WidgetTree, TEXT("CardName_Text"), 9.0f, true, WarmArtworkText);
		CardName_Text->SetAutoWrapText(false);
		CardName_Text->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		CardName_Text->SetClipping(EWidgetClipping::ClipToBounds);
		CardName_Text->SetShadowOffset(FVector2D(1.0f, 1.0f));
		CardName_Text->SetShadowColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.55f));
		HeaderColumn->AddChildToVerticalBox(CardName_Text);

		Element_Text = MakeText(*WidgetTree, TEXT("Element_Text"), 7.0f, true, Ink);
		Element_Text->SetTextTransformPolicy(ETextTransformPolicy::ToUpper);
		HeaderColumn->AddChildToVerticalBox(Element_Text);

		USizeBox* CostSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativeCostSize"));
		CostSize->SetWidthOverride(24.0f);
		CostSize->SetHeightOverride(24.0f);
		UOverlaySlot* CostSlot = ArtOverlay->AddChildToOverlay(CostSize);
		CostSlot->SetHorizontalAlignment(HAlign_Right);
		CostSlot->SetVerticalAlignment(VAlign_Top);
		CostSlot->SetPadding(FMargin(0.0f, 5.0f, 5.0f, 0.0f));

		NativeCost_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeCostBadge"));
		NativeCost_Border->SetBrush(MakeRoundedBrush(12.0f, FVector2f(24.0f, 24.0f)));
		NativeCost_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
		NativeCost_Border->SetPadding(FMargin(0.0f));
		NativeCost_Border->SetHorizontalAlignment(HAlign_Center);
		NativeCost_Border->SetVerticalAlignment(VAlign_Center);
		CostSize->SetContent(NativeCost_Border);

		Cost_Text = MakeText(*WidgetTree, TEXT("Cost_Text"), 10.0f, true, FLinearColor::White);
		Cost_Text->SetJustification(ETextJustify::Center);
		NativeCost_Border->SetContent(Cost_Text);

		NativeStatus_Text = MakeText(*WidgetTree, TEXT("NativeStatus"), 6.0f, true, Ink);
		NativeStatus_Text->SetJustification(ETextJustify::Center);
		UOverlaySlot* StatusSlot = ArtOverlay->AddChildToOverlay(NativeStatus_Text);
		StatusSlot->SetHorizontalAlignment(HAlign_Left);
		StatusSlot->SetVerticalAlignment(VAlign_Top);
		StatusSlot->SetPadding(FMargin(8.0f, 27.0f, 0.0f, 0.0f));

		NativeStatus_Column = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(), TEXT("NativeRuntimeStatusColumn"));
		UOverlaySlot* RuntimeStatusSlot = ArtOverlay->AddChildToOverlay(NativeStatus_Column);
		RuntimeStatusSlot->SetHorizontalAlignment(HAlign_Right);
		RuntimeStatusSlot->SetVerticalAlignment(VAlign_Top);
		RuntimeStatusSlot->SetPadding(FMargin(0.0f, 31.0f, 5.0f, 0.0f));

		NativeBurnStatus_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeBurnStatusBadge"));
		NativeBurnStatus_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeBurnStatus_Border->SetBrushColor(FLinearColor(0.42f, 0.035f, 0.018f, 0.96f));
		NativeBurnStatus_Border->SetPadding(FMargin(3.0f, 1.0f));
		NativeBurnStatus_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeBurnStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* BurnSlot = NativeStatus_Column->AddChildToVerticalBox(NativeBurnStatus_Border))
		{
			BurnSlot->SetHorizontalAlignment(HAlign_Right);
			BurnSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 2.0f));
		}

		UHorizontalBox* BurnRow = WidgetTree->ConstructWidget<UHorizontalBox>(
			UHorizontalBox::StaticClass(), TEXT("NativeBurnStatusRow"));
		NativeBurnStatus_Border->SetContent(BurnRow);
		USizeBox* BurnIconSize = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), TEXT("NativeBurnStatusIconSize"));
		BurnIconSize->SetWidthOverride(10.0f);
		BurnIconSize->SetHeightOverride(10.0f);
		if (UTexture2D* BurnIconTexture = LoadBurnStatusIcon())
		{
			NativeBurnStatusIcon_Image = WidgetTree->ConstructWidget<UImage>(
				UImage::StaticClass(), TEXT("NativeBurnStatusIcon"));
			NativeBurnStatusIcon_Image->SetBrushFromTexture(BurnIconTexture, true);
			NativeBurnStatusIcon_Image->SetColorAndOpacity(FLinearColor::White);
			NativeBurnStatusIcon_Image->SetVisibility(ESlateVisibility::HitTestInvisible);
			BurnIconSize->SetContent(NativeBurnStatusIcon_Image);
		}
		else
		{
			UTextBlock* BurnIconFallback = MakeText(
				*WidgetTree, TEXT("NativeBurnStatusIconFallback"), 6.0f, true,
				FLinearColor(1.0f, 0.64f, 0.12f, 1.0f));
			BurnIconFallback->SetText(TCGEffectText::GetBurnStatusIconFallbackText());
			BurnIconFallback->SetJustification(ETextJustify::Center);
			BurnIconSize->SetContent(BurnIconFallback);
		}
		if (UHorizontalBoxSlot* BurnIconSlot = BurnRow->AddChildToHorizontalBox(BurnIconSize))
		{
			BurnIconSlot->SetVerticalAlignment(VAlign_Center);
			BurnIconSlot->SetPadding(FMargin(0.0f, 0.0f, 2.0f, 0.0f));
		}
		NativeBurnStatus_Text = MakeText(
			*WidgetTree, TEXT("NativeBurnStatusText"), 6.0f, true,
			FLinearColor(1.0f, 0.95f, 0.84f, 1.0f));
		BurnRow->AddChildToHorizontalBox(NativeBurnStatus_Text);

		NativeCurseStatus_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeCurseStatusBadge"));
		NativeCurseStatus_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeCurseStatus_Border->SetBrushColor(FLinearColor(0.20f, 0.035f, 0.34f, 0.97f));
		NativeCurseStatus_Border->SetPadding(FMargin(3.0f, 1.0f));
		NativeCurseStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* CurseSlot = NativeStatus_Column->AddChildToVerticalBox(NativeCurseStatus_Border))
		{
			CurseSlot->SetHorizontalAlignment(HAlign_Right);
			CurseSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 2.0f));
		}
		NativeCurseStatus_Text = MakeText(
			*WidgetTree, TEXT("NativeCurseStatusText"), 5.0f, true,
			FLinearColor(0.96f, 0.88f, 1.0f, 1.0f));
		NativeCurseStatus_Border->SetContent(NativeCurseStatus_Text);

		NativeGrantedDeathwatchStatus_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeGrantedDeathwatchStatusBadge"));
		NativeGrantedDeathwatchStatus_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeGrantedDeathwatchStatus_Border->SetBrushColor(FLinearColor(0.39f, 0.055f, 0.20f, 0.97f));
		NativeGrantedDeathwatchStatus_Border->SetPadding(FMargin(3.0f, 1.0f));
		NativeGrantedDeathwatchStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* DeathwatchSlot = NativeStatus_Column->AddChildToVerticalBox(
			NativeGrantedDeathwatchStatus_Border))
		{
			DeathwatchSlot->SetHorizontalAlignment(HAlign_Right);
			DeathwatchSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 2.0f));
		}
		NativeGrantedDeathwatchStatus_Text = MakeText(
			*WidgetTree, TEXT("NativeGrantedDeathwatchStatusText"), 5.0f, true,
			FLinearColor(1.0f, 0.90f, 0.96f, 1.0f));
		NativeGrantedDeathwatchStatus_Border->SetContent(NativeGrantedDeathwatchStatus_Text);

		NativeDeathmarkStatus_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeDeathmarkStatusBadge"));
		NativeDeathmarkStatus_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeDeathmarkStatus_Border->SetBrushColor(FLinearColor(0.27f, 0.075f, 0.40f, 0.96f));
		NativeDeathmarkStatus_Border->SetPadding(FMargin(3.0f, 1.0f));
		NativeDeathmarkStatus_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeDeathmarkStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* DeathmarkSlot = NativeStatus_Column->AddChildToVerticalBox(NativeDeathmarkStatus_Border))
		{
			DeathmarkSlot->SetHorizontalAlignment(HAlign_Right);
		}
		NativeDeathmarkStatus_Text = MakeText(
			*WidgetTree, TEXT("NativeDeathmarkStatusText"), 5.0f, true,
			FLinearColor(1.0f, 0.95f, 1.0f, 1.0f));
		NativeDeathmarkStatus_Border->SetContent(NativeDeathmarkStatus_Text);

		USizeBox* EffectSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NativeEffectSize"));
		EffectSize->SetHeightOverride(64.0f);
		UOverlaySlot* EffectSlot = ArtOverlay->AddChildToOverlay(EffectSize);
		EffectSlot->SetHorizontalAlignment(HAlign_Fill);
		EffectSlot->SetVerticalAlignment(VAlign_Bottom);

		NativeEffect_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeEffectPanel"));
		NativeEffect_Border->SetBrush(MakeRoundedBrush(3.0f, FVector2f(148.0f, 64.0f)));
		NativeEffect_Border->SetBrushColor(EffectGlass);
		NativeEffect_Border->SetPadding(FMargin(8.0f, 7.0f));
		NativeEffect_Border->SetClipping(EWidgetClipping::ClipToBounds);
		NativeEffect_Border->SetHorizontalAlignment(HAlign_Fill);
		NativeEffect_Border->SetVerticalAlignment(VAlign_Top);
		EffectSize->SetContent(NativeEffect_Border);

		NativeEffect_Text = WidgetTree->ConstructWidget<URichTextBlock>(
			URichTextBlock::StaticClass(), TEXT("NativeEffectText"));
		FTextBlockStyle CompactEffectStyle;
		CompactEffectStyle.SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 7.0f));
		CompactEffectStyle.SetColorAndOpacity(FSlateColor(EffectInk));
		NativeEffect_Text->SetDefaultTextStyle(CompactEffectStyle);
		NativeEffect_Text->SetDecorators({ UTCGEffectBadgeDecorator::StaticClass() });
		// The border's 148-unit width minus 8 units of padding on each side leaves
		// exactly 132 units for rules. Preserve that full width at every font size.
		NativeEffect_Text->SetAutoWrapText(false);
		NativeEffect_Text->SetWrapTextAt(EffectRulesWrapWidth);
		NativeEffect_Text->SetMinDesiredWidth(EffectRulesWrapWidth);
		NativeEffect_Text->SetClipping(EWidgetClipping::ClipToBounds);
		NativeEffect_Border->SetContent(NativeEffect_Text);

		NativeAttack_Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NativeAttackBadge"));
		NativeAttack_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeAttack_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
		NativeAttack_Border->SetPadding(FMargin(0.0f));

		UHorizontalBox* StatsRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeCombatStatsRow"));
		NativeAttack_Border->SetContent(StatsRow);

		NativeAttackStat_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeAttackStatBadge"));
		NativeAttackStat_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeAttackStat_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
		NativeAttackStat_Border->SetPadding(FMargin(4.0f, 2.0f));
		NativeAttackStat_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		UHorizontalBoxSlot* AttackBadgeSlot = StatsRow->AddChildToHorizontalBox(NativeAttackStat_Border);
		AttackBadgeSlot->SetVerticalAlignment(VAlign_Center);

		UHorizontalBox* AttackRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeAttackRow"));
		NativeAttackStat_Border->SetContent(AttackRow);
		UTextBlock* AttackLabel = MakeText(*WidgetTree, TEXT("NativeAttackLabel"), 6.0f, true, FLinearColor(0.78f, 0.80f, 0.84f, 1.0f));
		AttackLabel->SetText(NSLOCTEXT("TCGNativeCard", "AttackLabel", "ATK"));
		UHorizontalBoxSlot* AttackLabelSlot = AttackRow->AddChildToHorizontalBox(AttackLabel);
		AttackLabelSlot->SetVerticalAlignment(VAlign_Center);
		AttackLabelSlot->SetPadding(FMargin(0.0f, 0.0f, 3.0f, 0.0f));

		Attack_Text = MakeText(*WidgetTree, TEXT("Attack_Text"), 10.0f, true, FLinearColor::White);
		Attack_Text->SetJustification(ETextJustify::Center);
		UHorizontalBoxSlot* AttackValueSlot = AttackRow->AddChildToHorizontalBox(Attack_Text);
		AttackValueSlot->SetVerticalAlignment(VAlign_Center);

		NativeDefenseStat_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeDefenseStatBadge"));
		NativeDefenseStat_Border->SetBrush(MakeRoundedBrush(3.0f));
		NativeDefenseStat_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
		NativeDefenseStat_Border->SetPadding(FMargin(4.0f, 2.0f));
		NativeDefenseStat_Border->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		UHorizontalBoxSlot* DefenseBadgeSlot = StatsRow->AddChildToHorizontalBox(NativeDefenseStat_Border);
		DefenseBadgeSlot->SetVerticalAlignment(VAlign_Center);

		UHorizontalBox* DefenseRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("NativeDefenseRow"));
		NativeDefenseStat_Border->SetContent(DefenseRow);

		UTextBlock* DefenseLabel = MakeText(*WidgetTree, TEXT("NativeDefenseLabel"), 6.0f, true, FLinearColor(0.78f, 0.80f, 0.84f, 1.0f));
		DefenseLabel->SetText(NSLOCTEXT("TCGNativeCard", "DefenseLabel", "DEF"));
		UHorizontalBoxSlot* DefenseLabelSlot = DefenseRow->AddChildToHorizontalBox(DefenseLabel);
		DefenseLabelSlot->SetVerticalAlignment(VAlign_Center);
		DefenseLabelSlot->SetPadding(FMargin(0.0f, 0.0f, 3.0f, 0.0f));

		Defense_Text = MakeText(*WidgetTree, TEXT("Defense_Text"), 10.0f, true, FLinearColor::White);
		Defense_Text->SetJustification(ETextJustify::Center);
		UHorizontalBoxSlot* DefenseValueSlot = DefenseRow->AddChildToHorizontalBox(Defense_Text);
		DefenseValueSlot->SetVerticalAlignment(VAlign_Center);

		UOverlaySlot* AttackSlot = ArtOverlay->AddChildToOverlay(NativeAttack_Border);
		AttackSlot->SetHorizontalAlignment(HAlign_Right);
		AttackSlot->SetVerticalAlignment(VAlign_Bottom);
		AttackSlot->SetPadding(FMargin(0.0f, 0.0f, 5.0f, 68.0f));

		// Confirmation visuals are independent of playability, choice, and source
		// activation. They sit above the printed card while chain badges remain the
		// highest layer. The 48px base reticle peaks at 72px with the shared 150% pulse.
		NativeTargetVeil_Border = WidgetTree->ConstructWidget<UBorder>(
			UBorder::StaticClass(), TEXT("NativeEffectTargetVeil"));
		NativeTargetVeil_Border->SetBrush(MakeRoundedBrush(6.0f, FVector2f(156.0f, 224.0f)));
		NativeTargetVeil_Border->SetBrushColor(FLinearColor(0.74f, 0.01f, 0.008f, 1.0f));
		NativeTargetVeil_Border->SetRenderOpacity(0.0f);
		NativeTargetVeil_Border->SetVisibility(ESlateVisibility::Collapsed);
		UOverlaySlot* TargetVeilSlot = CardRootOverlay->AddChildToOverlay(NativeTargetVeil_Border);
		TargetVeilSlot->SetHorizontalAlignment(HAlign_Fill);
		TargetVeilSlot->SetVerticalAlignment(VAlign_Fill);

		NativeTargetReticle_SizeBox = WidgetTree->ConstructWidget<USizeBox>(
			USizeBox::StaticClass(), TEXT("NativeEffectTargetReticleSize"));
		NativeTargetReticle_SizeBox->SetWidthOverride(48.0f);
		NativeTargetReticle_SizeBox->SetHeightOverride(48.0f);
		NativeTargetReticle_SizeBox->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		NativeTargetReticle_SizeBox->SetRenderOpacity(0.0f);
		NativeTargetReticle_SizeBox->SetVisibility(ESlateVisibility::Collapsed);
		UOverlaySlot* TargetReticleSlot = CardRootOverlay->AddChildToOverlay(
			NativeTargetReticle_SizeBox);
		TargetReticleSlot->SetHorizontalAlignment(HAlign_Center);
		TargetReticleSlot->SetVerticalAlignment(VAlign_Center);
		if (UTexture2D* TargetReticleTexture = LoadEffectTargetReticle(
			ETCGEffectTargetConfirmationTone::Harmful))
		{
			NativeTargetReticle_Image = WidgetTree->ConstructWidget<UImage>(
				UImage::StaticClass(), TEXT("NativeEffectTargetReticle"));
			NativeTargetReticle_Image->SetBrushFromTexture(TargetReticleTexture, true);
			NativeTargetReticle_Image->SetColorAndOpacity(FLinearColor::White);
			NativeTargetReticle_Image->SetVisibility(ESlateVisibility::HitTestInvisible);
			NativeTargetReticle_SizeBox->SetContent(NativeTargetReticle_Image);
		}
		else
		{
			UTextBlock* TargetReticleFallback = MakeText(
				*WidgetTree,
				TEXT("NativeEffectTargetReticleFallback"),
				58.0f,
				true,
				FLinearColor(0.96f, 0.08f, 0.035f, 1.0f));
			TargetReticleFallback->SetText(NSLOCTEXT(
				"TCGNativeCard", "EffectTargetReticleFallback", "+"));
			TargetReticleFallback->SetJustification(ETextJustify::Center);
			NativeTargetReticle_SizeBox->SetContent(TargetReticleFallback);
		}

		AddNativeChainBadgeVisual(0);

		SetRenderTransformPivot(FVector2D(0.5f, 1.0f));
	}

	return Super::RebuildWidget();
}

void UTCGCardWidgetBase::AddNativeChainBadgeVisual(const int32 VisualIndex)
{
	if (!WidgetTree || !NativeCardRoot_Overlay || VisualIndex < 0)
	{
		return;
	}

	const FString Suffix = FString::FromInt(VisualIndex);
	USizeBox* BadgeSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), FName(*FString::Printf(TEXT("NativeChainBadgeSize_%s"), *Suffix)));
	BadgeSize->SetWidthOverride(58.0f);
	BadgeSize->SetHeightOverride(58.0f);
	BadgeSize->SetVisibility(ESlateVisibility::Collapsed);
	UOverlaySlot* BadgeSlot = NativeCardRoot_Overlay->AddChildToOverlay(BadgeSize);
	BadgeSlot->SetHorizontalAlignment(HAlign_Right);
	BadgeSlot->SetVerticalAlignment(VAlign_Center);
	BadgeSlot->SetPadding(FMargin(0.0f, 0.0f, -7.0f, 0.0f));

	UOverlay* BadgeOverlay = WidgetTree->ConstructWidget<UOverlay>(
		UOverlay::StaticClass(), FName(*FString::Printf(TEXT("NativeChainBadgeOverlay_%s"), *Suffix)));
	BadgeOverlay->SetVisibility(ESlateVisibility::HitTestInvisible);
	BadgeSize->SetContent(BadgeOverlay);

	UBorder* Glow = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(), FName(*FString::Printf(TEXT("NativeChainGlow_%s"), *Suffix)));
	Glow->SetBrush(MakeRoundedBrush(29.0f, FVector2f(58.0f, 58.0f)));
	Glow->SetBrushColor(FLinearColor(0.10f, 0.78f, 1.0f, 0.92f));
	Glow->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	UOverlaySlot* GlowSlot = BadgeOverlay->AddChildToOverlay(Glow);
	GlowSlot->SetHorizontalAlignment(HAlign_Fill);
	GlowSlot->SetVerticalAlignment(VAlign_Fill);

	UBorder* Backdrop = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(), FName(*FString::Printf(TEXT("NativeChainBackdrop_%s"), *Suffix)));
	Backdrop->SetBrush(MakeRoundedBrush(25.0f, FVector2f(50.0f, 50.0f)));
	Backdrop->SetBrushColor(FLinearColor(0.012f, 0.035f, 0.055f, 0.96f));
	UOverlaySlot* BackdropSlot = BadgeOverlay->AddChildToOverlay(Backdrop);
	BackdropSlot->SetHorizontalAlignment(HAlign_Fill);
	BackdropSlot->SetVerticalAlignment(VAlign_Fill);
	BackdropSlot->SetPadding(FMargin(4.0f));

	UOverlay* Spinner = WidgetTree->ConstructWidget<UOverlay>(
		UOverlay::StaticClass(), FName(*FString::Printf(TEXT("NativeChainSpinner_%s"), *Suffix)));
	Spinner->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	UOverlaySlot* SpinnerSlot = BadgeOverlay->AddChildToOverlay(Spinner);
	SpinnerSlot->SetHorizontalAlignment(HAlign_Fill);
	SpinnerSlot->SetVerticalAlignment(VAlign_Fill);
	SpinnerSlot->SetPadding(FMargin(5.0f));

	const FLinearColor ChainCyan(0.18f, 0.82f, 1.0f, 1.0f);
	UBorder* FirstLink = MakeChainLink(
		*WidgetTree,
		FName(*FString::Printf(TEXT("NativeChainLinkA_%s"), *Suffix)),
		FName(*FString::Printf(TEXT("NativeChainLinkAHole_%s"), *Suffix)),
		ChainCyan);
	FirstLink->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	FirstLink->SetRenderTransformAngle(-38.0f);
	FirstLink->SetRenderTranslation(FVector2D(-8.0f, -7.0f));
	UOverlaySlot* FirstLinkSlot = Spinner->AddChildToOverlay(FirstLink);
	FirstLinkSlot->SetHorizontalAlignment(HAlign_Center);
	FirstLinkSlot->SetVerticalAlignment(VAlign_Center);

	UBorder* SecondLink = MakeChainLink(
		*WidgetTree,
		FName(*FString::Printf(TEXT("NativeChainLinkB_%s"), *Suffix)),
		FName(*FString::Printf(TEXT("NativeChainLinkBHole_%s"), *Suffix)),
		ChainCyan);
	SecondLink->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	SecondLink->SetRenderTransformAngle(-38.0f);
	SecondLink->SetRenderTranslation(FVector2D(8.0f, 7.0f));
	UOverlaySlot* SecondLinkSlot = Spinner->AddChildToOverlay(SecondLink);
	SecondLinkSlot->SetHorizontalAlignment(HAlign_Center);
	SecondLinkSlot->SetVerticalAlignment(VAlign_Center);

	USizeBox* NumberSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(), FName(*FString::Printf(TEXT("NativeChainNumberSize_%s"), *Suffix)));
	NumberSize->SetWidthOverride(31.0f);
	NumberSize->SetHeightOverride(31.0f);
	UOverlaySlot* NumberSizeSlot = BadgeOverlay->AddChildToOverlay(NumberSize);
	NumberSizeSlot->SetHorizontalAlignment(HAlign_Center);
	NumberSizeSlot->SetVerticalAlignment(VAlign_Center);

	UBorder* NumberBorder = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(), FName(*FString::Printf(TEXT("NativeChainNumberBadge_%s"), *Suffix)));
	NumberBorder->SetBrush(MakeRoundedBrush(15.5f, FVector2f(31.0f, 31.0f)));
	NumberBorder->SetBrushColor(FLinearColor(0.025f, 0.13f, 0.19f, 0.98f));
	NumberBorder->SetPadding(FMargin(0.0f));
	NumberBorder->SetHorizontalAlignment(HAlign_Center);
	NumberBorder->SetVerticalAlignment(VAlign_Center);
	NumberSize->SetContent(NumberBorder);

	UTextBlock* NumberText = MakeText(
		*WidgetTree,
		FName(*FString::Printf(TEXT("NativeChainNumberText_%s"), *Suffix)),
		17.0f,
		true,
		FLinearColor::White);
	NumberText->SetJustification(ETextJustify::Center);
	NumberText->SetShadowOffset(FVector2D(1.0f, 1.0f));
	NumberText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.9f));
	NumberBorder->SetContent(NumberText);

	NativeChainBadge_SizeBoxes.Add(BadgeSize);
	NativeChainGlow_Borders.Add(Glow);
	NativeChainSpinner_Overlays.Add(Spinner);
	NativeChainNumber_Borders.Add(NumberBorder);
	NativeChainNumber_Texts.Add(NumberText);
	ChainLinkRotationDegreesByVisual.Add(0.0f);
}

void UTCGCardWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();

	if (Root_Button)
	{
		// A disabled child applies Slate's disabled draw effect to the entire card,
		// washing out artwork on the field. Keep it enabled but non-hit-testable so
		// this UUserWidget continues to own hover, click, and drag input.
		Root_Button->SetIsEnabled(true);
		Root_Button->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	RefreshCardText();
	// CreateWidget callers may assign the chain link before Slate performs its
	// first rebuild. Reapply the retained state once the native badge exists.
	if (!ChainLinkPresentations.IsEmpty())
	{
		SetChainLinkPresentations(ChainLinkPresentations);
	}
}

void UTCGCardWidgetBase::QueueStatusBadgeImpact(
	float& ElapsedSeconds,
	int32& QueuedImpactCount)
{
	if (ElapsedSeconds >= 0.0f)
	{
		QueuedImpactCount = FMath::Min(QueuedImpactCount + 1, MAX_int32);
		return;
	}

	ElapsedSeconds = 0.0f;
}

float UTCGCardWidgetBase::TickStatusBadgeImpact(
	const float DeltaSeconds,
	float& ElapsedSeconds,
	int32& QueuedImpactCount,
	bool& bOutFinalImpactCompleted)
{
	bOutFinalImpactCompleted = false;
	if (ElapsedSeconds < 0.0f)
	{
		return 0.0f;
	}

	ElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);
	const float Timeline = FMath::Clamp(
		ElapsedSeconds / TCGPresentationTiming::StatusBadgeImpactDurationSeconds,
		0.0f,
		1.0f);
	const float ImpactAmount = GetStatusBadgeImpactEnvelope(Timeline);
	if (Timeline < 1.0f)
	{
		return ImpactAmount;
	}

	if (QueuedImpactCount > 0)
	{
		--QueuedImpactCount;
		ElapsedSeconds = 0.0f;
		return 0.0f;
	}

	ElapsedSeconds = -1.0f;
	bOutFinalImpactCompleted = true;
	return 0.0f;
}

void UTCGCardWidgetBase::ApplyStatusBadgeImpactVisual(
	UBorder* StatusBadge,
	const bool bBadgeVisible,
	const float ImpactAmount,
	const FLinearColor& RestingColor,
	const FLinearColor& FlareColor)
{
	if (!StatusBadge)
	{
		return;
	}

	const float BadgeScale = bBadgeVisible
		? FMath::Lerp(1.0f, StatusBadgeImpactPeakScale, ImpactAmount)
		: 1.0f;
	StatusBadge->SetRenderScale(FVector2D(BadgeScale, BadgeScale));
	StatusBadge->SetBrushColor(FMath::Lerp(
		RestingColor,
		FlareColor,
		ImpactAmount));
}

float UTCGCardWidgetBase::TickStatChangePulse(
	const float DeltaSeconds,
	float& ElapsedSeconds,
	int8& Direction)
{
	if (ElapsedSeconds < 0.0f || Direction == 0)
	{
		ElapsedSeconds = -1.0f;
		Direction = 0;
		return 0.0f;
	}

	ElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);
	const float Timeline = FMath::Clamp(
		ElapsedSeconds / TCGPresentationTiming::StatChangePulseDurationSeconds,
		0.0f,
		1.0f);
	const float PulseAmount = GetStatChangePulseEnvelope(Timeline);
	if (Timeline >= 1.0f)
	{
		ElapsedSeconds = -1.0f;
		Direction = 0;
		return 0.0f;
	}

	return PulseAmount;
}

void UTCGCardWidgetBase::ApplyStatChangePulseVisual(
	UBorder* StatBadge,
	UTextBlock* StatText,
	const float PulseAmount,
	const int8 Direction,
	const int32 CurrentValue,
	const int32 PrintedValue)
{
	const float StatScale = FMath::Lerp(
		1.0f,
		TCGPresentationMotion::StatChangePulsePeakScale,
		FMath::Clamp(PulseAmount, 0.0f, 1.0f));
	if (StatBadge)
	{
		StatBadge->SetRenderScale(FVector2D(StatScale, StatScale));
	}
	else if (StatText)
	{
		// Blueprint layouts without the native split badges still retain the same
		// value feedback without ever scaling the whole card.
		StatText->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		StatText->SetRenderScale(FVector2D(StatScale, StatScale));
	}

	if (StatText)
	{
		const FLinearColor ValueColor = Direction > 0
			? StatIncrease
			: (Direction < 0
				? StatDecrease
				: GetRestingStatValueColor(CurrentValue, PrintedValue));
		StatText->SetColorAndOpacity(FSlateColor(ValueColor));
	}
}

void UTCGCardWidgetBase::ClearStatChangePresentations()
{
	AttackStatPulseElapsedSeconds = -1.0f;
	DefenseStatPulseElapsedSeconds = -1.0f;
	AttackStatPulseDirection = 0;
	DefenseStatPulseDirection = 0;
	if (NativeAttackStat_Border)
	{
		NativeAttackStat_Border->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
	if (NativeDefenseStat_Border)
	{
		NativeDefenseStat_Border->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
	if (!NativeAttackStat_Border && Attack_Text)
	{
		Attack_Text->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
	if (!NativeDefenseStat_Border && Defense_Text)
	{
		Defense_Text->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
}

void UTCGCardWidgetBase::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	PresentationPulseSeconds += InDeltaTime;
	EffectTargetConfirmationAmount = 0.0f;
	if (EffectTargetConfirmationElapsedSeconds >= 0.0f)
	{
		EffectTargetConfirmationElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
		const float TargetTimeline = FMath::Clamp(
			EffectTargetConfirmationElapsedSeconds
				/ FMath::Max(EffectTargetConfirmationDurationSeconds, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		EffectTargetConfirmationAmount = FMath::Sin(TargetTimeline * PI);
		EffectTargetReticleRotationDegrees = FMath::Fmod(
			EffectTargetConfirmationElapsedSeconds
				* TCGPresentationMotion::EffectTargetReticleRotationDegreesPerSecond,
			360.0f);

		if (NativeTargetGlow_Border)
		{
			NativeTargetGlow_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
			NativeTargetGlow_Border->SetRenderOpacity(
				0.92f * EffectTargetConfirmationAmount);
		}
		if (NativeTargetVeil_Border)
		{
			NativeTargetVeil_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
			NativeTargetVeil_Border->SetRenderOpacity(
				0.20f * EffectTargetConfirmationAmount);
		}
		if (NativeTargetReticle_SizeBox)
		{
			NativeTargetReticle_SizeBox->SetVisibility(ESlateVisibility::HitTestInvisible);
			NativeTargetReticle_SizeBox->SetRenderOpacity(
				FMath::Clamp(EffectTargetConfirmationAmount * 1.8f, 0.0f, 1.0f));
			const float ReticleScale = FMath::Lerp(
				1.0f,
				TCGPresentationMotion::EffectTargetReticlePeakScale,
				EffectTargetConfirmationAmount);
			NativeTargetReticle_SizeBox->SetRenderScale(
				FVector2D(ReticleScale, ReticleScale));
			NativeTargetReticle_SizeBox->SetRenderTransformAngle(
				EffectTargetReticleRotationDegrees);
		}

		if (TargetTimeline >= 1.0f)
		{
			ClearEffectTargetConfirmationPresentation();
		}
	}
	bool bBurnFinalImpactCompleted = false;
	const float BurnBadgeImpactAmount = TickStatusBadgeImpact(
		InDeltaTime,
		BurnBadgeImpactElapsed,
		BurnBadgeQueuedImpactCount,
		bBurnFinalImpactCompleted);
	if (bBurnFinalImpactCompleted)
	{
		BurnBadgeImpactDisplayDamage = 0;
		BurnBadgeImpactToolTip = FText::GetEmpty();
		// The status disappears from the authoritative snapshot as its final turn ticks.
		// Re-evaluate visibility only after its one-shot presentation completes.
		RefreshCardText();
	}
	const bool bBurnImpactVisible = BurnBadgeImpactElapsed >= 0.0f
		&& BurnBadgeImpactDisplayDamage > 0;
	const bool bBurnBadgeActive = !CardData.bIsFaceDown
		&& (TCGEffectText::GetTotalBurnDamagePerTick(CardData) > 0 || bBurnImpactVisible);
	ApplyStatusBadgeImpactVisual(
		NativeBurnStatus_Border,
		bBurnBadgeActive,
		BurnBadgeImpactAmount,
		FLinearColor(0.42f, 0.035f, 0.018f, 0.96f),
		FLinearColor(1.0f, 0.22f, 0.035f, 1.0f));
	float BurnTickGlowAmount = 0.0f;
	if (CardData.bIsFaceDown)
	{
		BurnTickGlowElapsedSeconds = -1.0f;
	}
	else if (BurnTickGlowElapsedSeconds >= 0.0f)
	{
		BurnTickGlowElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
		const float BurnTickTimeline = FMath::Clamp(
			BurnTickGlowElapsedSeconds
				/ TCGPresentationTiming::StatusBadgeImpactDurationSeconds,
			0.0f,
			1.0f);
		BurnTickGlowAmount = GetStatusBadgeImpactEnvelope(BurnTickTimeline);
		if (BurnTickTimeline >= 1.0f)
		{
			BurnTickGlowElapsedSeconds = -1.0f;
			BurnTickGlowAmount = 0.0f;
		}
	}
	if (NativeBurnTickGlow_Border)
	{
		NativeBurnTickGlow_Border->SetVisibility(
			BurnTickGlowAmount > KINDA_SMALL_NUMBER
				? ESlateVisibility::HitTestInvisible
				: ESlateVisibility::Collapsed);
		NativeBurnTickGlow_Border->SetRenderOpacity(
			0.92f * BurnTickGlowAmount);
		const float BurnGlowScale = FMath::Lerp(
			1.035f,
			1.085f,
			BurnTickGlowAmount);
		NativeBurnTickGlow_Border->SetRenderScale(
			FVector2D(BurnGlowScale, BurnGlowScale));
	}

	bool bDeathmarkFinalImpactCompleted = false;
	const float DeathmarkBadgeImpactAmount = TickStatusBadgeImpact(
		InDeltaTime,
		DeathmarkBadgeImpactElapsed,
		DeathmarkBadgeQueuedImpactCount,
		bDeathmarkFinalImpactCompleted);
	if (bDeathmarkFinalImpactCompleted)
	{
		DeathmarkBadgeImpactDisplayTurns = 0;
		DeathmarkBadgeImpactToolTip = FText::GetEmpty();
		RefreshCardText();
	}
	const bool bDeathmarkImpactVisible = DeathmarkBadgeImpactElapsed >= 0.0f
		&& DeathmarkBadgeImpactDisplayTurns > 0;
	const bool bDeathmarkBadgeActive = !CardData.bIsFaceDown
		&& (CardData.GrantedBurnAdjacentAlliesOnDeathTurns > 0
			|| bDeathmarkImpactVisible);
	ApplyStatusBadgeImpactVisual(
		NativeDeathmarkStatus_Border,
		bDeathmarkBadgeActive,
		DeathmarkBadgeImpactAmount,
		FLinearColor(0.27f, 0.075f, 0.40f, 0.96f),
		FLinearColor(0.82f, 0.28f, 1.0f, 1.0f));
	// The flame remains completely static; all active and impact animation belongs
	// to the complete red status rectangle above.
	if (NativeBurnStatusIcon_Image)
	{
		NativeBurnStatusIcon_Image->SetRenderScale(FVector2D(1.0f, 1.0f));
		NativeBurnStatusIcon_Image->SetRenderOpacity(1.0f);
	}

	const int32 PrintedAttack = CardData.PrintedAttack != 0 || CardData.Attack == 0
		? CardData.PrintedAttack
		: CardData.Attack;
	const int32 PrintedDefense = CardData.PrintedDefense != 0 || CardData.Defense == 0
		? CardData.PrintedDefense
		: CardData.Defense;
	const float AttackStatPulseAmount = TickStatChangePulse(
		InDeltaTime,
		AttackStatPulseElapsedSeconds,
		AttackStatPulseDirection);
	ApplyStatChangePulseVisual(
		NativeAttackStat_Border,
		Attack_Text,
		AttackStatPulseAmount,
		AttackStatPulseDirection,
		CardData.Attack,
		PrintedAttack);
	const float DefenseStatPulseAmount = TickStatChangePulse(
		InDeltaTime,
		DefenseStatPulseElapsedSeconds,
		DefenseStatPulseDirection);
	ApplyStatChangePulseVisual(
		NativeDefenseStat_Border,
		Defense_Text,
		DefenseStatPulseAmount,
		DefenseStatPulseDirection,
		CardData.Defense,
		PrintedDefense);
	if (!ChainLinkPresentations.IsEmpty())
	{
		const float LatestPulse = 0.5f
			+ (0.5f * FMath::Sin(PresentationPulseSeconds * 7.5f));
		for (int32 VisualIndex = 0;
			VisualIndex < ChainLinkPresentations.Num();
			++VisualIndex)
		{
			const bool bLatest = ChainLinkPresentations[VisualIndex].bIsLatestChainLink;
			if (ChainLinkRotationDegreesByVisual.IsValidIndex(VisualIndex))
			{
				ChainLinkRotationDegreesByVisual[VisualIndex] = FMath::Fmod(
					ChainLinkRotationDegreesByVisual[VisualIndex]
						+ (InDeltaTime * (bLatest ? 145.0f : 82.0f)),
					360.0f);
				if (NativeChainSpinner_Overlays.IsValidIndex(VisualIndex)
					&& NativeChainSpinner_Overlays[VisualIndex])
				{
					NativeChainSpinner_Overlays[VisualIndex]->SetRenderTransformAngle(
						ChainLinkRotationDegreesByVisual[VisualIndex]);
				}
			}
			if (NativeChainGlow_Borders.IsValidIndex(VisualIndex)
				&& NativeChainGlow_Borders[VisualIndex])
			{
				NativeChainGlow_Borders[VisualIndex]->SetRenderOpacity(bLatest
					? FMath::Lerp(0.58f, 1.0f, LatestPulse)
					: 0.28f);
				const float GlowScale = bLatest
					? FMath::Lerp(1.02f, 1.13f, LatestPulse)
					: 1.0f;
				NativeChainGlow_Borders[VisualIndex]->SetRenderScale(
					FVector2D(GlowScale, GlowScale));
			}
			if (NativeChainNumber_Borders.IsValidIndex(VisualIndex)
				&& NativeChainNumber_Borders[VisualIndex])
			{
				NativeChainNumber_Borders[VisualIndex]->SetBrushColor(bLatest
					? FLinearColor::LerpUsingHSV(
						FLinearColor(0.025f, 0.16f, 0.23f, 0.98f),
						FLinearColor(0.10f, 0.62f, 0.88f, 1.0f),
						LatestPulse)
					: FLinearColor(0.025f, 0.10f, 0.14f, 0.98f));
			}
		}
	}
	if (EffectActivationElapsedSeconds >= 0.0f)
	{
		EffectActivationElapsedSeconds += FMath::Max(0.0f, InDeltaTime);
		const float Timeline = FMath::Clamp(
			EffectActivationElapsedSeconds / FMath::Max(EffectActivationDurationSeconds, KINDA_SMALL_NUMBER),
			0.0f,
			1.0f);
		EffectActivationAmount = GetEffectActivationEnvelope(Timeline);
		if (Timeline >= 1.0f)
		{
			EffectActivationElapsedSeconds = -1.0f;
			EffectActivationAmount = 0.0f;
		}
	}

	float BounceOffset = 0.0f;
	if (PlayableBounceElapsed >= 0.0f)
	{
		PlayableBounceElapsed += InDeltaTime;
		const float Alpha = FMath::Clamp(PlayableBounceElapsed / PlayableBounceDuration, 0.0f, 1.0f);
		// A short damped rise/settle makes the newly active hand readable without
		// delaying input or moving the actual hit-test geometry.
		BounceOffset = -13.0f * FMath::Sin(Alpha * 2.5f * PI) * FMath::Square(1.0f - Alpha);
		if (Alpha >= 1.0f)
		{
			PlayableBounceElapsed = -1.0f;
			BounceOffset = 0.0f;
		}
	}

	CurrentPresentationLift = FMath::FInterpTo(
		CurrentPresentationLift,
		TargetPresentationLift + BounceOffset,
		InDeltaTime,
		bHoverPresentationEnabled ? CompactHandInterpSpeed : PresentationInterpSpeed);
	CurrentPresentationScale = FMath::FInterpTo(
		CurrentPresentationScale,
		TargetPresentationScale,
		InDeltaTime,
		bHoverPresentationEnabled ? CompactHandInterpSpeed : PresentationInterpSpeed);
	const float EffectLift = bApplyEffectActivationWidgetTransform
		? EffectActivationLiftAmount * EffectActivationAmount
		: 0.0f;
	const float EffectScale = bApplyEffectActivationWidgetTransform
		? FMath::Lerp(1.0f, EffectActivationPeakScaleMultiplier, EffectActivationAmount)
		: 1.0f;
	SetRenderTranslation(FVector2D(0.0f, CurrentPresentationLift + EffectLift));
	SetRenderScale(FVector2D(
		CurrentPresentationScale * EffectScale,
		CurrentPresentationScale * EffectScale));

	if (NativePlayableGlow_Border)
	{
		const bool bShowPlayableGlow = bHoverPresentationEnabled
			&& bPlayablePresentationEnabled
			&& CardData.bIsPlayable
			&& !CardData.bIsFaceDown;
		const bool bShowChoiceGlow = !CardData.bIsFaceDown
			&& (CardData.bIsChoiceEligible || CardData.bCanActivate);
		const float Pulse = 0.5f + (0.5f * FMath::Sin(PresentationPulseSeconds * PlayableGlowPulseSpeed));
		const float PlayableGlowAmount = bShowPlayableGlow ? Pulse : 0.0f;
		const float ChoiceGlowAmount = CardData.bIsChoiceSelected
			? 1.0f
			: (bShowChoiceGlow ? Pulse : 0.0f);
		const float EffectGlowAmount = CardData.bIsFaceDown ? 0.0f : EffectActivationAmount;
		const float CombinedGlowAmount = FMath::Max3(
			PlayableGlowAmount,
			ChoiceGlowAmount,
			EffectGlowAmount);
		const float TargetGlowOpacity = CombinedGlowAmount > KINDA_SMALL_NUMBER
			? FMath::Lerp(0.16f, 0.94f, CombinedGlowAmount)
			: 0.0f;
		CurrentPlayableGlowOpacity = FMath::FInterpTo(
			CurrentPlayableGlowOpacity,
			TargetGlowOpacity,
			InDeltaTime,
			14.0f);
		NativePlayableGlow_Border->SetRenderOpacity(CurrentPlayableGlowOpacity);
		const float GlowScaleAlpha = CombinedGlowAmount;
		NativePlayableGlow_Border->SetRenderScale(FVector2D(
			FMath::Lerp(1.02f, 1.0525f, GlowScaleAlpha),
			FMath::Lerp(1.0125f, 1.0375f, GlowScaleAlpha)));

		// The halo sits behind opaque artwork, so also pulse the visible element frame.
		// This makes playability readable even where neighbouring fan cards cover the halo.
		if (NativeFrame_Border && !CardData.bIsFaceDown)
		{
			const FLinearColor FrameColor = GetElementFrameColor(CardData.Element);
			const FLinearColor BaseFrameColor = (bSelected || CardData.bIsChoiceSelected)
				? FLinearColor::LerpUsingHSV(FrameColor, FLinearColor::White, 0.42f)
				: FrameColor;
			const float GoldBlend = CombinedGlowAmount > KINDA_SMALL_NUMBER
				? FMath::Lerp(0.10f, 1.0f, CombinedGlowAmount)
				: 0.0f;
			NativeFrame_Border->SetBrushColor(
				FLinearColor::LerpUsingHSV(BaseFrameColor, PlayableGold, GoldBlend));
		}
	}
	if (NativeFrame_Border
		&& !CardData.bIsFaceDown
		&& EffectTargetConfirmationAmount > KINDA_SMALL_NUMBER)
	{
		NativeFrame_Border->SetBrushColor(FLinearColor::LerpUsingHSV(
			GetElementFrameColor(CardData.Element),
			GetEffectTargetGlowColor(EffectTargetConfirmationTone),
			EffectTargetConfirmationAmount));
	}
}

void UTCGCardWidgetBase::NativeDestruct()
{
	if (Root_Button)
	{
		Root_Button->SetIsEnabled(true);
		Root_Button->SetVisibility(ESlateVisibility::Visible);
	}

	Super::NativeDestruct();
}

void UTCGCardWidgetBase::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);

	if (bCardHovered)
	{
		return;
	}

	bCardHovered = true;
	if (bHoverPresentationEnabled)
	{
		RefreshNativeCardStyle();
	}
	OnCardHoverChanged.Broadcast(CardData.HandIndex, true);
}

void UTCGCardWidgetBase::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	if (!bCardHovered)
	{
		return;
	}

	bCardHovered = false;
	if (bHoverPresentationEnabled)
	{
		RefreshNativeCardStyle();
	}
	OnCardHoverChanged.Broadcast(CardData.HandIndex, false);
}

FReply UTCGCardWidgetBase::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		NotifyCardPressed();
		if (bDragDropInteractionEnabled)
		{
			bDragWasDetected = false;
			FEventReply DragReply = UWidgetBlueprintLibrary::DetectDragIfPressed(
				InMouseEvent,
				this,
				EKeys::LeftMouseButton);
			DragReply.NativeReply.PreventThrottling();
			return DragReply.NativeReply;
		}
		return FReply::Handled().PreventThrottling();
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		NotifyCardRightClicked();
		return FReply::Handled().PreventThrottling();
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UTCGCardWidgetBase::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		NotifyCardReleased();
		if (bDragDropInteractionEnabled && !bDragWasDetected)
		{
			// Native deck-browser cards deliberately leave their Root_Button
			// hit-test-invisible. Supply the expected click only for this opt-in
			// interaction mode so ordinary match-card press/release flow is intact.
			NotifyCardClicked();
		}
		bDragWasDetected = false;
		return FReply::Handled().PreventThrottling();
	}

	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UTCGCardWidgetBase::NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation)
{
	if (!bDragDropInteractionEnabled)
	{
		Super::NativeOnDragDetected(InGeometry, InMouseEvent, OutOperation);
		return;
	}

	bDragWasDetected = true;
	UDragDropOperation* DragOperation = NewObject<UDragDropOperation>(this);
	DragOperation->Payload = this;
	DragOperation->Tag = DragDropInteractionContext.ToString();
	DragOperation->Pivot = EDragPivot::MouseDown;

	// Use a separate native card face so the source remains in its layout and
	// the cursor carries a complete, readable copy throughout the drag.
	if (UTCGCardWidgetBase* DragVisual = CreateWidget<UTCGCardWidgetBase>(
		this,
		UTCGCardWidgetBase::StaticClass()))
	{
		DragVisual->SetCardData(CardData);
		DragVisual->SetHoverPresentationEnabled(false);
		DragVisual->SetPlayablePresentationEnabled(false);
		DragVisual->SetRenderOpacity(0.92f);
		DragVisual->SetVisibility(ESlateVisibility::HitTestInvisible);
		DragOperation->DefaultDragVisual = DragVisual;
	}

	OutOperation = DragOperation;
}

void UTCGCardWidgetBase::SetCardData(const FTCGCardWidgetData& InCardData)
{
	const bool bWasPlayable = bHasReceivedCardData && CardData.bIsPlayable;
	const bool bCardChanged = !bHasReceivedCardData || CardData.CardInstanceId != InCardData.CardInstanceId;
	const bool bCanPresentStatChanges = bHasReceivedCardData
		&& !bCardChanged
		&& !bInspectorPreviewPresentationEnabled
		&& !CardData.bIsFaceDown
		&& !InCardData.bIsFaceDown
		&& CardData.bIsOnBoard
		&& InCardData.bIsOnBoard
		&& CardData.bIsTopCard
		&& InCardData.bIsTopCard;
	const int8 NewAttackPulseDirection = bCanPresentStatChanges
		? static_cast<int8>(FMath::Sign(InCardData.Attack - CardData.Attack))
		: 0;
	const int8 NewDefensePulseDirection = bCanPresentStatChanges
		? static_cast<int8>(FMath::Sign(InCardData.Defense - CardData.Defense))
		: 0;
	const int32 PreviousBurnDamage = bHasReceivedCardData
		? TCGEffectText::GetTotalBurnDamagePerTick(CardData)
		: 0;
	const bool bBurnTickSerialAdvanced = bHasReceivedCardData
		&& InCardData.BurnTickSerial > CardData.BurnTickSerial;
	const bool bBurnTicked = bHasReceivedCardData
		&& !bCardChanged
		&& !CardData.bIsFaceDown
		&& !InCardData.bIsFaceDown
		&& TCGEffectText::DidBurnStacksTick(CardData, InCardData);
	const bool bBurnApplied = bHasReceivedCardData
		&& !bCardChanged
		&& !CardData.bIsFaceDown
		&& !InCardData.bIsFaceDown
		&& TCGEffectText::DidBurnStacksApply(CardData, InCardData);
	const bool bDeathmarkApplied = bHasReceivedCardData
		&& !bCardChanged
		&& !CardData.bIsFaceDown
		&& !InCardData.bIsFaceDown
		&& InCardData.DeathmarkAppliedSerial > CardData.DeathmarkAppliedSerial;
	const int32 PreviousDeathmarkTurns = CardData.GrantedBurnAdjacentAlliesOnDeathTurns;
	CardData = InCardData;
	bHasReceivedCardData = true;
	if (!bCanPresentStatChanges)
	{
		ClearStatChangePresentations();
	}
	else
	{
		if (NewAttackPulseDirection != 0)
		{
			AttackStatPulseElapsedSeconds = 0.0f;
			AttackStatPulseDirection = NewAttackPulseDirection;
		}
		if (NewDefensePulseDirection != 0)
		{
			DefenseStatPulseElapsedSeconds = 0.0f;
			DefenseStatPulseDirection = NewDefensePulseDirection;
		}
	}
	if (bBurnTicked && !bInspectorPreviewPresentationEnabled)
	{
		QueueStatusBadgeImpact(
			BurnBadgeImpactElapsed,
			BurnBadgeQueuedImpactCount);
		BurnBadgeImpactDisplayDamage = bBurnTickSerialAdvanced
			&& InCardData.LastBurnTickDamage > 0
			? InCardData.LastBurnTickDamage
			: PreviousBurnDamage;
		if (BurnBadgeImpactDisplayDamage <= 0)
		{
			BurnBadgeImpactElapsed = -1.0f;
		}
		const bool bAllBurnExpired = TCGEffectText::GetTotalBurnDamagePerTick(InCardData) <= 0;
		BurnBadgeImpactToolTip = bAllBurnExpired
			? FText::Format(
				NSLOCTEXT(
					"TCGRuntimeStatus",
					"BurnFinalTickFlareToolTip",
					"Burn tick: {0} damage dealt. Burn expired."),
				FText::AsNumber(BurnBadgeImpactDisplayDamage))
			: FText::Format(
				NSLOCTEXT(
					"TCGRuntimeStatus",
					"BurnTickFlareToolTip",
					"Burn tick: {0} damage dealt."),
				FText::AsNumber(BurnBadgeImpactDisplayDamage));
	}
	else if (bBurnApplied && !bInspectorPreviewPresentationEnabled)
	{
		QueueStatusBadgeImpact(
			BurnBadgeImpactElapsed,
			BurnBadgeQueuedImpactCount);
		BurnBadgeImpactDisplayDamage = TCGEffectText::GetTotalBurnDamagePerTick(InCardData);
		BurnBadgeImpactToolTip = TCGEffectText::GetStackedBurnStatusToolTip(InCardData);
	}
	else if (bCardChanged || CardData.bIsFaceDown)
	{
		BurnBadgeImpactElapsed = -1.0f;
		BurnBadgeQueuedImpactCount = 0;
		BurnBadgeImpactDisplayDamage = 0;
		BurnBadgeImpactToolTip = FText::GetEmpty();
	}
	if (bDeathmarkApplied && !bInspectorPreviewPresentationEnabled)
	{
		DeathmarkBadgeImpactDisplayTurns = FMath::Max(
			1,
			FMath::Max(
				InCardData.GrantedBurnAdjacentAlliesOnDeathTurns,
				PreviousDeathmarkTurns));
		DeathmarkBadgeImpactToolTip = TCGEffectText::GetRuntimeDeathmarkStatusToolTip(
			1,
			DeathmarkBadgeImpactDisplayTurns);
		QueueStatusBadgeImpact(
			DeathmarkBadgeImpactElapsed,
			DeathmarkBadgeQueuedImpactCount);
	}
	else if (bCardChanged || CardData.bIsFaceDown)
	{
		DeathmarkBadgeImpactElapsed = -1.0f;
		DeathmarkBadgeQueuedImpactCount = 0;
		DeathmarkBadgeImpactDisplayTurns = 0;
		DeathmarkBadgeImpactToolTip = FText::GetEmpty();
	}
	if (bHoverPresentationEnabled
		&& bPlayablePresentationEnabled
		&& CardData.bIsPlayable
		&& (bCardChanged || !bWasPlayable))
	{
		TriggerPlayableBounce();
	}
	else if (!CardData.bIsPlayable)
	{
		PlayableBounceElapsed = -1.0f;
	}
	RefreshCardText();
	BP_OnCardDataChanged();
}

void UTCGCardWidgetBase::SetSelected(const bool bInSelected)
{
	if (bSelected == bInSelected)
	{
		return;
	}

	bSelected = bInSelected;
	RefreshNativeCardStyle();
	BP_OnSelectedChanged(bSelected);
}

void UTCGCardWidgetBase::SetHoverPresentationEnabled(const bool bInEnabled)
{
	if (bHoverPresentationEnabled == bInEnabled)
	{
		return;
	}

	bHoverPresentationEnabled = bInEnabled;
	if (bHoverPresentationEnabled && bPlayablePresentationEnabled && CardData.bIsPlayable)
	{
		TriggerPlayableBounce();
	}
	RefreshNativeCardStyle();
}

void UTCGCardWidgetBase::SetPlayablePresentationEnabled(const bool bInEnabled)
{
	if (bPlayablePresentationEnabled == bInEnabled)
	{
		return;
	}

	bPlayablePresentationEnabled = bInEnabled;
	if (bPlayablePresentationEnabled && bHoverPresentationEnabled && CardData.bIsPlayable)
	{
		TriggerPlayableBounce();
	}
	else if (!bPlayablePresentationEnabled)
	{
		PlayableBounceElapsed = -1.0f;
	}
	RefreshNativeCardStyle();
}

void UTCGCardWidgetBase::SetDragDropInteractionEnabled(
	const bool bInEnabled,
	const FName InInteractionContext)
{
	bDragDropInteractionEnabled = bInEnabled;
	DragDropInteractionContext = bInEnabled ? InInteractionContext : NAME_None;
	bDragWasDetected = false;
}

void UTCGCardWidgetBase::SetInspectorPreviewPresentationEnabled(const bool bInEnabled)
{
	if (bInspectorPreviewPresentationEnabled == bInEnabled)
	{
		return;
	}

	bInspectorPreviewPresentationEnabled = bInEnabled;
	if (bInspectorPreviewPresentationEnabled)
	{
		ClearStatChangePresentations();
		BurnBadgeImpactElapsed = -1.0f;
		BurnBadgeQueuedImpactCount = 0;
		BurnBadgeImpactDisplayDamage = 0;
		BurnBadgeImpactToolTip = FText::GetEmpty();
		DeathmarkBadgeImpactElapsed = -1.0f;
		DeathmarkBadgeQueuedImpactCount = 0;
		DeathmarkBadgeImpactDisplayTurns = 0;
		DeathmarkBadgeImpactToolTip = FText::GetEmpty();
	}
	RefreshNativeCardStyle();
}

void UTCGCardWidgetBase::PlayEffectActivationPresentation(
	const float DurationSeconds,
	const float PeakScaleMultiplier,
	const float LiftAmount)
{
	EffectActivationDurationSeconds = FMath::Max(DurationSeconds, 0.05f);
	EffectActivationPeakScaleMultiplier = FMath::Max(PeakScaleMultiplier, 1.0f);
	EffectActivationLiftAmount = LiftAmount;
	bApplyEffectActivationWidgetTransform = true;
	EffectActivationElapsedSeconds = 0.0f;
	EffectActivationAmount = 0.0f;
}

void UTCGCardWidgetBase::SetEffectActivationPresentationAmount(
	const float NormalizedAmount,
	const bool bApplyWidgetTransform)
{
	EffectActivationElapsedSeconds = -1.0f;
	EffectActivationAmount = FMath::Clamp(NormalizedAmount, 0.0f, 1.0f);
	bApplyEffectActivationWidgetTransform = bApplyWidgetTransform;
}

void UTCGCardWidgetBase::ClearEffectActivationPresentation()
{
	EffectActivationElapsedSeconds = -1.0f;
	EffectActivationAmount = 0.0f;
	bApplyEffectActivationWidgetTransform = true;
}

void UTCGCardWidgetBase::PlayEffectTargetConfirmationPresentation(
	const float DurationSeconds,
	const ETCGEffectTargetConfirmationTone Tone)
{
	if (CardData.bIsFaceDown)
	{
		return;
	}

	EffectTargetConfirmationTone = Tone;
	EffectTargetConfirmationDurationSeconds = FMath::Max(DurationSeconds, 0.05f);
	EffectTargetConfirmationElapsedSeconds = 0.0f;
	EffectTargetConfirmationAmount = 0.0f;
	EffectTargetReticleRotationDegrees = 0.0f;
	if (NativeTargetGlow_Border)
	{
		NativeTargetGlow_Border->SetBrushColor(GetEffectTargetGlowColor(Tone));
		NativeTargetGlow_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeTargetGlow_Border->SetRenderOpacity(0.0f);
	}
	if (NativeTargetVeil_Border)
	{
		NativeTargetVeil_Border->SetBrushColor(GetEffectTargetVeilColor(Tone));
		NativeTargetVeil_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeTargetVeil_Border->SetRenderOpacity(0.0f);
	}
	if (NativeTargetReticle_Image)
	{
		if (UTexture2D* TargetReticleTexture = LoadEffectTargetReticle(Tone))
		{
			NativeTargetReticle_Image->SetBrushFromTexture(TargetReticleTexture, true);
		}
		NativeTargetReticle_Image->SetColorAndOpacity(FLinearColor::White);
	}
	if (NativeTargetReticle_SizeBox)
	{
		NativeTargetReticle_SizeBox->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeTargetReticle_SizeBox->SetRenderOpacity(0.0f);
		NativeTargetReticle_SizeBox->SetRenderScale(FVector2D(1.0f, 1.0f));
		NativeTargetReticle_SizeBox->SetRenderTransformAngle(0.0f);
	}
}

void UTCGCardWidgetBase::ClearEffectTargetConfirmationPresentation()
{
	EffectTargetConfirmationElapsedSeconds = -1.0f;
	EffectTargetConfirmationAmount = 0.0f;
	EffectTargetReticleRotationDegrees = 0.0f;
	if (NativeTargetGlow_Border)
	{
		NativeTargetGlow_Border->SetRenderOpacity(0.0f);
		NativeTargetGlow_Border->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (NativeTargetVeil_Border)
	{
		NativeTargetVeil_Border->SetRenderOpacity(0.0f);
		NativeTargetVeil_Border->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (NativeTargetReticle_SizeBox)
	{
		NativeTargetReticle_SizeBox->SetRenderOpacity(0.0f);
		NativeTargetReticle_SizeBox->SetRenderScale(FVector2D(1.0f, 1.0f));
		NativeTargetReticle_SizeBox->SetRenderTransformAngle(0.0f);
		NativeTargetReticle_SizeBox->SetVisibility(ESlateVisibility::Collapsed);
	}
	RefreshNativeCardStyle();
}

void UTCGCardWidgetBase::SetDeathPresentationAmount(const float NormalizedAmount)
{
	DeathPresentationAmount = CardData.bIsFaceDown
		? 0.0f
		: FMath::Clamp(NormalizedAmount, 0.0f, 1.0f);

	if (NativeDeathOverlay_Image)
	{
		if (!NativeDeathOverlay_Image->GetBrush().GetResourceObject())
		{
			if (UTexture2D* DeathOverlayTexture = LoadDeathBrokenGlassOverlay())
			{
				NativeDeathOverlay_Image->SetBrushFromTexture(DeathOverlayTexture, false);
			}
		}
		NativeDeathOverlay_Image->SetRenderOpacity(DeathPresentationAmount);
		NativeDeathOverlay_Image->SetVisibility(
			DeathPresentationAmount > KINDA_SMALL_NUMBER
				? ESlateVisibility::HitTestInvisible
				: ESlateVisibility::Collapsed);
	}
}

void UTCGCardWidgetBase::ClearDeathPresentation()
{
	SetDeathPresentationAmount(0.0f);
}

void UTCGCardWidgetBase::PlayBurnStatusImpactPresentation(const int32 Damage)
{
	if (bInspectorPreviewPresentationEnabled || CardData.bIsFaceDown || Damage <= 0)
	{
		return;
	}

	BurnBadgeImpactDisplayDamage = Damage;
	BurnBadgeImpactToolTip = FText::Format(
		NSLOCTEXT(
			"TCGRuntimeStatus",
			"DirectBurnTickFlareToolTip",
			"Burn tick: {0} damage dealt."),
		FText::AsNumber(Damage));
	QueueStatusBadgeImpact(
		BurnBadgeImpactElapsed,
		BurnBadgeQueuedImpactCount);
	BurnTickGlowElapsedSeconds = 0.0f;
	RefreshCardText();
}

void UTCGCardWidgetBase::PlayDeathmarkStatusImpactPresentation()
{
	if (bInspectorPreviewPresentationEnabled || CardData.bIsFaceDown)
	{
		return;
	}

	DeathmarkBadgeImpactDisplayTurns = FMath::Max(
		1,
		CardData.GrantedBurnAdjacentAlliesOnDeathTurns);
	DeathmarkBadgeImpactToolTip = NSLOCTEXT(
		"TCGRuntimeStatus",
		"DeathmarkActivatedImpactToolTip",
		"Deathmark activated.");
	QueueStatusBadgeImpact(
		DeathmarkBadgeImpactElapsed,
		DeathmarkBadgeQueuedImpactCount);
	RefreshCardText();
}

void UTCGCardWidgetBase::PlayDefenseStatChangePresentation(
	const int32 NewDefense,
	const bool bIncreased)
{
	if (bInspectorPreviewPresentationEnabled || CardData.bIsFaceDown)
	{
		return;
	}

	CardData.Defense = FMath::Max(0, NewDefense);
	DefenseStatPulseElapsedSeconds = 0.0f;
	DefenseStatPulseDirection = bIncreased ? 1 : -1;
	RefreshCardText();
	BP_OnCardDataChanged();
}

void UTCGCardWidgetBase::SetChainLinkPresentation(
	const int32 ChainSerial,
	const int32 ChainIndex,
	const bool bIsLatestChainLink)
{
	FTCGChainLinkBadgePresentation Presentation;
	Presentation.ChainSerial = ChainSerial;
	Presentation.ChainIndex = FMath::Max(1, ChainIndex);
	Presentation.bIsLatestChainLink = bIsLatestChainLink;
	TArray<FTCGChainLinkBadgePresentation> Presentations;
	Presentations.Add(Presentation);
	SetChainLinkPresentations(Presentations);
}

void UTCGCardWidgetBase::SetChainLinkPresentations(
	const TArray<FTCGChainLinkBadgePresentation>& Presentations)
{
	ChainLinkPresentations = Presentations;
	ChainLinkPresentations.RemoveAll([](const FTCGChainLinkBadgePresentation& Presentation)
	{
		return Presentation.ChainSerial == INDEX_NONE || Presentation.ChainIndex <= 0;
	});
	ChainLinkPresentations.Sort([](
		const FTCGChainLinkBadgePresentation& A,
		const FTCGChainLinkBadgePresentation& B)
	{
		if (A.ChainSerial != B.ChainSerial)
		{
			return A.ChainSerial < B.ChainSerial;
		}
		return A.ChainIndex < B.ChainIndex;
	});

	while (NativeCardRoot_Overlay
		&& NativeChainBadge_SizeBoxes.Num() < ChainLinkPresentations.Num())
	{
		AddNativeChainBadgeVisual(NativeChainBadge_SizeBoxes.Num());
	}
	for (int32 VisualIndex = 0; VisualIndex < NativeChainBadge_SizeBoxes.Num(); ++VisualIndex)
	{
		USizeBox* Badge = NativeChainBadge_SizeBoxes[VisualIndex];
		if (!Badge)
		{
			continue;
		}
		if (!ChainLinkPresentations.IsValidIndex(VisualIndex))
		{
			Badge->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}

		const FTCGChainLinkBadgePresentation& Presentation =
			ChainLinkPresentations[VisualIndex];
		const float CentredVisualIndex = static_cast<float>(VisualIndex)
			- (0.5f * static_cast<float>(ChainLinkPresentations.Num() - 1));
		Badge->SetRenderTranslation(FVector2D(0.0f, CentredVisualIndex * 52.0f));
		Badge->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (NativeChainNumber_Texts.IsValidIndex(VisualIndex)
			&& NativeChainNumber_Texts[VisualIndex])
		{
			NativeChainNumber_Texts[VisualIndex]->SetText(
				FText::AsNumber(Presentation.ChainIndex));
		}
	}

	if (!ChainLinkPresentations.IsEmpty())
	{
		const FTCGChainLinkBadgePresentation& Primary = ChainLinkPresentations.Last();
		ChainLinkPresentationSerial = Primary.ChainSerial;
		ChainLinkPresentationIndex = Primary.ChainIndex;
		bChainLinkPresentationLatest = Primary.bIsLatestChainLink;
	}
	else
	{
		ChainLinkPresentationSerial = INDEX_NONE;
		ChainLinkPresentationIndex = INDEX_NONE;
		bChainLinkPresentationLatest = false;
	}
}

void UTCGCardWidgetBase::ClearChainLinkPresentation()
{
	ChainLinkPresentationSerial = INDEX_NONE;
	ChainLinkPresentationIndex = INDEX_NONE;
	bChainLinkPresentationLatest = false;
	ChainLinkRotationDegrees = 0.0f;
	ChainLinkPresentations.Reset();
	for (int32 VisualIndex = 0; VisualIndex < NativeChainBadge_SizeBoxes.Num(); ++VisualIndex)
	{
		if (NativeChainBadge_SizeBoxes[VisualIndex])
		{
			NativeChainBadge_SizeBoxes[VisualIndex]->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (ChainLinkRotationDegreesByVisual.IsValidIndex(VisualIndex))
		{
			ChainLinkRotationDegreesByVisual[VisualIndex] = 0.0f;
		}
	}
}

void UTCGCardWidgetBase::TriggerPlayableBounce()
{
	PlayableBounceElapsed = 0.0f;
}

void UTCGCardWidgetBase::RefreshPresentationTargets()
{
	const bool bRaisedByHover = bHoverPresentationEnabled && bCardHovered;
	const bool bVisuallySelected = bSelected || CardData.bIsChoiceSelected;
	const bool bPlayableHandCard = bHoverPresentationEnabled
		&& bPlayablePresentationEnabled
		&& CardData.bIsPlayable;
	TargetPresentationLift = bRaisedByHover
		? HoverLift
		: (bVisuallySelected ? SelectedLift : (bPlayableHandCard ? PlayableRestLift : 0.0f));
	TargetPresentationScale = bRaisedByHover
		? 1.065f
		: (bVisuallySelected ? 1.045f : (bPlayableHandCard ? 1.012f : 1.0f));

	if (!bHoverPresentationEnabled)
	{
		// Field cards and browser entries keep their exact authored placement.
		CurrentPresentationLift = 0.0f;
		CurrentPresentationScale = 1.0f;
		SetRenderTranslation(FVector2D::ZeroVector);
		SetRenderScale(FVector2D(1.0f, 1.0f));
	}
}

void UTCGCardWidgetBase::NotifyCardClicked()
{
	OnCardClicked.Broadcast(CardData.HandIndex, CardData.SourceObject);
}

void UTCGCardWidgetBase::NotifyCardRightClicked()
{
	OnCardRightClicked.Broadcast(CardData.HandIndex, CardData.SourceObject);
}

void UTCGCardWidgetBase::NotifyCardPressed()
{
	OnCardPressed.Broadcast(CardData.HandIndex, CardData.SourceObject);
}

void UTCGCardWidgetBase::NotifyCardReleased()
{
	OnCardReleased.Broadcast(CardData.HandIndex, CardData.SourceObject);
}

void UTCGCardWidgetBase::HandleRootButtonClicked()
{
	NotifyCardClicked();
}

void UTCGCardWidgetBase::HandleRootButtonPressed()
{
	NotifyCardPressed();
}

void UTCGCardWidgetBase::HandleRootButtonReleased()
{
	NotifyCardReleased();
}

void UTCGCardWidgetBase::RefreshCardText()
{
	if (CardName_Text)
	{
		CardName_Text->SetText(CardData.CardName.IsEmpty()
			? NSLOCTEXT("TCGNativeCard", "UnknownUnit", "Unknown Unit")
			: CardData.CardName);
	}

	if (Attack_Text)
	{
		if (bUsingNativeLayout)
		{
			Attack_Text->SetText(FText::AsNumber(CardData.Attack));
		}
		else if (Defense_Text)
		{
			Attack_Text->SetText(FText::Format(
				NSLOCTEXT("TCGCardWidget", "AttackFormat", "ATK: {0}"),
				FText::AsNumber(CardData.Attack)));
		}
		else
		{
			// Existing Widget Blueprints expose only Attack_Text. Keep them compatible
			// while still presenting both combat stats next to one another.
			Attack_Text->SetText(FText::Format(
				NSLOCTEXT("TCGCardWidget", "AttackDefenseFormat", "ATK: {0}  DEF: {1}"),
				FText::AsNumber(CardData.Attack),
				FText::AsNumber(CardData.Defense)));
		}
	}

	if (Defense_Text)
	{
		Defense_Text->SetText(bUsingNativeLayout
			? FText::AsNumber(CardData.Defense)
			: FText::Format(
				NSLOCTEXT("TCGCardWidget", "DefenseFormat", "DEF: {0}"),
				FText::AsNumber(CardData.Defense)));
	}

	if (Cost_Text)
	{
		Cost_Text->SetText(bUsingNativeLayout
			? FText::AsNumber(CardData.Cost)
			: FText::Format(NSLOCTEXT("TCGCardWidget", "CostFormat", "COST {0}"), FText::AsNumber(CardData.Cost)));
	}

	if (Element_Text)
	{
		Element_Text->SetText(CardData.Element.IsNone()
			? NSLOCTEXT("TCGNativeCard", "Neutral", "Neutral")
			: FText::FromName(CardData.Element));
		Element_Text->SetColorAndOpacity(FSlateColor(GetCardWidgetElementAccent(CardData.Element)));
	}

	RefreshNativeCardStyle();
}

void UTCGCardWidgetBase::RefreshNativeCardStyle()
{
	RefreshPresentationTargets();
	const int32 PrintedAttack = CardData.PrintedAttack != 0 || CardData.Attack == 0
		? CardData.PrintedAttack
		: CardData.Attack;
	const int32 PrintedDefense = CardData.PrintedDefense != 0 || CardData.Defense == 0
		? CardData.PrintedDefense
		: CardData.Defense;
	if (Attack_Text)
	{
		const FLinearColor AttackColor = AttackStatPulseDirection > 0
			? StatIncrease
			: (AttackStatPulseDirection < 0
				? StatDecrease
				: GetRestingStatValueColor(CardData.Attack, PrintedAttack));
		Attack_Text->SetColorAndOpacity(FSlateColor(AttackColor));
	}
	if (Defense_Text)
	{
		const FLinearColor DefenseColor = DefenseStatPulseDirection > 0
			? StatIncrease
			: (DefenseStatPulseDirection < 0
				? StatDecrease
				: GetRestingStatValueColor(CardData.Defense, PrintedDefense));
		Defense_Text->SetColorAndOpacity(FSlateColor(DefenseColor));
	}

	if (!bUsingNativeLayout)
	{
		return;
	}

	if (CardData.bIsFaceDown)
	{
		// Deck cards never expose the top card's identity. A restrained two-tone
		// navy back and the shared warm-gold edge read clearly without any text.
		if (NativePlayableGlow_Border)
		{
			CurrentPlayableGlowOpacity = 0.0f;
			NativePlayableGlow_Border->SetRenderOpacity(0.0f);
			NativePlayableGlow_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeFrame_Border)
		{
			NativeFrame_Border->SetBrushColor(PlayableGold);
		}
		if (NativeBody_Border)
		{
			NativeBody_Border->SetBrushColor(CardBackNavy);
		}
		if (NativeArt_Border)
		{
			NativeArt_Border->SetBrushColor(CardBackNavyInset);
		}
		if (NativeHeader_Border)
		{
			NativeHeader_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (CardName_Text)
		{
			CardName_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Element_Text)
		{
			Element_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeArtwork_Image)
		{
			NativeArtwork_Image->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeArtMonogram_Text)
		{
			NativeArtMonogram_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeCardBackMark_Text)
		{
			NativeCardBackMark_Text->SetText(NSLOCTEXT("TCGNativeCard", "CardBackMark", "TCG"));
			NativeCardBackMark_Text->SetColorAndOpacity(FSlateColor(PlayableGold));
			NativeCardBackMark_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (NativeStatus_Text)
		{
			NativeStatus_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeBurnStatus_Border)
		{
			NativeBurnStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeDeathmarkStatus_Border)
		{
			NativeDeathmarkStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeCurseStatus_Border)
		{
			NativeCurseStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeGrantedDeathwatchStatus_Border)
		{
			NativeGrantedDeathwatchStatus_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeEffect_Border)
		{
			NativeEffect_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeEffect_Text)
		{
			NativeEffect_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeAttack_Border)
		{
			NativeAttack_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Attack_Text)
		{
			Attack_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Defense_Text)
		{
			Defense_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (NativeCost_Border)
		{
			NativeCost_Border->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (Cost_Text)
		{
			Cost_Text->SetVisibility(ESlateVisibility::Collapsed);
		}
		SetToolTipText(FText::GetEmpty());
		return;
	}

	// Restore every child hidden by the face-down branch in case a recycled
	// native widget is later assigned an ordinary card.
	if (NativePlayableGlow_Border)
	{
		NativePlayableGlow_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (NativeCardBackMark_Text)
	{
		NativeCardBackMark_Text->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (NativeHeader_Border)
	{
		NativeHeader_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (CardName_Text)
	{
		CardName_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Element_Text)
	{
		Element_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (NativeEffect_Border)
	{
		NativeEffect_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (NativeEffect_Text)
	{
		NativeEffect_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (NativeAttack_Border)
	{
		NativeAttack_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Attack_Text)
	{
		Attack_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Defense_Text)
	{
		Defense_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (NativeCost_Border)
	{
		NativeCost_Border->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Cost_Text)
	{
		Cost_Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	const FLinearColor Accent = GetCardWidgetElementAccent(CardData.Element);
	const FLinearColor FrameColor = GetElementFrameColor(CardData.Element);
	const FLinearColor ArtColor = FLinearColor::LerpUsingHSV(Accent, Paper, 0.38f);
	UTexture2D* Artwork = CardData.CardArt.Get();
	const bool bHasArtwork = Artwork != nullptr;

	if (NativeFrame_Border)
	{
		// A selected card gets a lighter outer edge while the inset edge keeps its
		// element color, so selection never erases the card's identity.
		NativeFrame_Border->SetBrushColor((bSelected || CardData.bIsChoiceSelected)
			? FLinearColor::LerpUsingHSV(FrameColor, FLinearColor::White, 0.42f)
			: FrameColor);
	}
	if (NativePlayableGlow_Border)
	{
		NativePlayableGlow_Border->SetBrushColor(PlayableGold);
	}
	if (EffectTargetConfirmationElapsedSeconds < 0.0f
		&& NativeTargetReticle_SizeBox)
	{
		const bool bShowChoiceReticle = !CardData.bIsFaceDown
			&& CardData.bShowChoiceTargetReticle;
		if (bShowChoiceReticle && NativeTargetReticle_Image)
		{
			if (UTexture2D* TargetReticleTexture = LoadEffectTargetReticle(
				ETCGEffectTargetConfirmationTone::Harmful))
			{
				NativeTargetReticle_Image->SetBrushFromTexture(
					TargetReticleTexture,
					true);
			}
			NativeTargetReticle_Image->SetColorAndOpacity(FLinearColor::White);
		}
		NativeTargetReticle_SizeBox->SetRenderOpacity(
			bShowChoiceReticle ? 0.92f : 0.0f);
		NativeTargetReticle_SizeBox->SetRenderScale(FVector2D(0.82f, 0.82f));
		NativeTargetReticle_SizeBox->SetRenderTransformAngle(0.0f);
		NativeTargetReticle_SizeBox->SetVisibility(
			bShowChoiceReticle
				? ESlateVisibility::HitTestInvisible
				: ESlateVisibility::Collapsed);
	}
	if (NativeBody_Border)
	{
		NativeBody_Border->SetBrushColor(FrameColor);
	}
	if (NativeHeader_Border)
	{
		NativeHeader_Border->SetBrushColor(FLinearColor::Transparent);
	}
	if (NativeArt_Border)
	{
		NativeArt_Border->SetBrushColor(ArtColor);
	}
	if (NativeArtwork_Image)
	{
		if (Artwork)
		{
			NativeArtwork_Image->SetBrush(MakeRoundedArtworkBrush(*Artwork, FVector2f(148.0f, 216.0f), 4.0f));
			NativeArtwork_Image->SetColorAndOpacity(FLinearColor::White);
			NativeArtwork_Image->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			NativeArtwork_Image->SetBrush(FSlateBrush());
			NativeArtwork_Image->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (NativeAttack_Border)
	{
		NativeAttack_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
	}
	if (NativeAttackStat_Border)
	{
		NativeAttackStat_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
	}
	if (NativeDefenseStat_Border)
	{
		NativeDefenseStat_Border->SetBrushColor(FLinearColor(0.018f, 0.022f, 0.030f, 0.90f));
	}
	if (Element_Text)
	{
		FSlateFontInfo ElementFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 7.0f);
		ElementFont.OutlineSettings = bHasArtwork
			? FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.82f))
			: FFontOutlineSettings();
		Element_Text->SetFont(ElementFont);
		Element_Text->SetColorAndOpacity(FSlateColor(Accent));
		Element_Text->SetShadowOffset(bHasArtwork ? FVector2D(1.0f, 1.0f) : FVector2D::ZeroVector);
		Element_Text->SetShadowColorAndOpacity(bHasArtwork
			? FLinearColor(0.0f, 0.0f, 0.0f, 0.92f)
			: FLinearColor::Transparent);
	}
	if (CardName_Text)
	{
		FSlateFontInfo NameFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 9.0f);
		NameFont.OutlineSettings = bHasArtwork
			? FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.78f))
			: FFontOutlineSettings();
		CardName_Text->SetFont(NameFont);
		CardName_Text->SetColorAndOpacity(FSlateColor(bHasArtwork ? WarmArtworkText : Ink));
		CardName_Text->SetShadowColorAndOpacity(bHasArtwork
			? FLinearColor(0.0f, 0.0f, 0.0f, 0.92f)
			: FLinearColor(1.0f, 1.0f, 1.0f, 0.55f));
	}
	if (NativeArtMonogram_Text)
	{
		const FString ElementName = CardData.Element.IsNone() ? TEXT("U") : CardData.Element.ToString().Left(1).ToUpper();
		NativeArtMonogram_Text->SetText(FText::FromString(ElementName));
		NativeArtMonogram_Text->SetVisibility(bHasArtwork
			? ESlateVisibility::Collapsed
			: ESlateVisibility::HitTestInvisible);
	}
	if (NativeStatus_Text)
	{
		if (CardData.bIsChoiceSelected)
		{
			NativeStatus_Text->SetText(NSLOCTEXT("TCGNativeCard", "ChoiceSelected", "SELECTED"));
		}
		else if (CardData.bIsChoiceEligible)
		{
			NativeStatus_Text->SetText(NSLOCTEXT("TCGNativeCard", "ChoiceEligible", "SELECT"));
		}
		else if (CardData.bCanActivate)
		{
			NativeStatus_Text->SetText(NSLOCTEXT("TCGNativeCard", "CanActivate", "ACTIVATE"));
		}
		else
		{
			NativeStatus_Text->SetText(NSLOCTEXT("TCGNativeCard", "Playable", "PLAYABLE"));
		}
		NativeStatus_Text->SetColorAndOpacity(FSlateColor(bHasArtwork ? WarmArtworkText : Ink));
		NativeStatus_Text->SetShadowOffset(bHasArtwork ? FVector2D(1.0f, 1.0f) : FVector2D::ZeroVector);
		NativeStatus_Text->SetShadowColorAndOpacity(bHasArtwork
			? FLinearColor(0.0f, 0.0f, 0.0f, 0.90f)
			: FLinearColor::Transparent);
		NativeStatus_Text->SetVisibility((CardData.bIsPlayable
			|| CardData.bIsChoiceEligible
			|| CardData.bIsChoiceSelected
			|| CardData.bCanActivate)
			? ESlateVisibility::HitTestInvisible
			: ESlateVisibility::Collapsed);
	}
	if (NativeBurnStatus_Border)
	{
		const int32 TotalBurnDamage = TCGEffectText::GetTotalBurnDamagePerTick(CardData);
		const bool bShowBurnBadgeImpact = BurnBadgeImpactElapsed >= 0.0f
			&& BurnBadgeImpactDisplayDamage > 0;
		const bool bShowFinalTickFlare = TotalBurnDamage <= 0 && bShowBurnBadgeImpact;
		const int32 DisplayBurnDamage = bShowFinalTickFlare
			? BurnBadgeImpactDisplayDamage
			: TotalBurnDamage;
		const bool bShowBurn = DisplayBurnDamage > 0;
		if (NativeBurnStatus_Text)
		{
			NativeBurnStatus_Text->SetText(
				TCGEffectText::GetBurnStatusBadgeText(DisplayBurnDamage));
		}
		NativeBurnStatus_Border->SetToolTipText(
			bShowBurnBadgeImpact
				? BurnBadgeImpactToolTip
				: TCGEffectText::GetStackedBurnStatusToolTip(CardData));
		NativeBurnStatus_Border->SetVisibility(
			bShowBurn ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (NativeDeathmarkStatus_Border)
	{
		const bool bShowDeathmarkImpact = DeathmarkBadgeImpactElapsed >= 0.0f
			&& DeathmarkBadgeImpactDisplayTurns > 0;
		const int32 DisplayDeathmarkTurns = CardData.GrantedBurnAdjacentAlliesOnDeathTurns > 0
			? CardData.GrantedBurnAdjacentAlliesOnDeathTurns
			: DeathmarkBadgeImpactDisplayTurns;
		const bool bShowDeathmark = DisplayDeathmarkTurns > 0;
		if (NativeDeathmarkStatus_Text)
		{
			NativeDeathmarkStatus_Text->SetText(
				NSLOCTEXT("TCGNativeCard", "DeathmarkBadge", "DEATHMARK"));
		}
		NativeDeathmarkStatus_Border->SetToolTipText(
			bShowDeathmarkImpact && !DeathmarkBadgeImpactToolTip.IsEmpty()
				? DeathmarkBadgeImpactToolTip
				: TCGEffectText::GetRuntimeDeathmarkStatusToolTip(
					1,
					DisplayDeathmarkTurns));
		NativeDeathmarkStatus_Border->SetVisibility(
			bShowDeathmark && bInspectorPreviewPresentationEnabled
				? ESlateVisibility::Visible
				: (bShowDeathmark ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed));
	}
	if (NativeCurseStatus_Border)
	{
		if (NativeCurseStatus_Text)
		{
			NativeCurseStatus_Text->SetText(
				NSLOCTEXT("TCGNativeCard", "CurseBadge", "CURSED"));
		}
		NativeCurseStatus_Border->SetToolTipText(
			TCGEffectText::GetRuntimeCurseStatusToolTip());
		NativeCurseStatus_Border->SetVisibility(
			CardData.bCursed && bInspectorPreviewPresentationEnabled
				? ESlateVisibility::Visible
				: (CardData.bCursed
					? ESlateVisibility::HitTestInvisible
					: ESlateVisibility::Collapsed));
	}
	if (NativeGrantedDeathwatchStatus_Border)
	{
		const bool bHasGrantedDeathwatch = CardData.GrantedDeathwatchAttackBonus != 0
			|| CardData.GrantedDeathwatchDefenseBonus != 0;
		if (NativeGrantedDeathwatchStatus_Text)
		{
			NativeGrantedDeathwatchStatus_Text->SetText(FText::FromString(FString::Printf(
				TEXT("DEATHWATCH %+d/%+d"),
				CardData.GrantedDeathwatchAttackBonus,
				CardData.GrantedDeathwatchDefenseBonus)));
		}
		NativeGrantedDeathwatchStatus_Border->SetToolTipText(
			TCGEffectText::GetRuntimeGrantedDeathwatchStatusToolTip(
				CardData.GrantedDeathwatchAttackBonus,
				CardData.GrantedDeathwatchDefenseBonus));
		NativeGrantedDeathwatchStatus_Border->SetVisibility(
			bHasGrantedDeathwatch && bInspectorPreviewPresentationEnabled
				? ESlateVisibility::Visible
				: (bHasGrantedDeathwatch
					? ESlateVisibility::HitTestInvisible
					: ESlateVisibility::Collapsed));
	}
	if (NativeEffect_Text)
	{
		const FText CompactEffectText = TCGEffectText::BuildRichEffectList(
			CardData.Effects, CardData.Element, true);
		const FText PlainEffectText = TCGEffectText::BuildPlainEffectList(CardData.Effects);
		const int32 RulesFontSize = bInspectorPreviewPresentationEnabled
			? GetInspectorRulesFontSize(PlainEffectText)
			: 7;
		NativeEffect_Text->SetText(CompactEffectText);
		NativeEffect_Text->SetDefaultFont(FCoreStyle::GetDefaultFontStyle(
			TEXT("Regular"), RulesFontSize));
		NativeEffect_Text->SetDefaultColorAndOpacity(FSlateColor(EffectInk));
		NativeEffect_Text->SetLineHeightPercentage(
			bInspectorPreviewPresentationEnabled ? 0.90f : 1.0f);
		NativeEffect_Text->RefreshTextLayout();
	}

	SetToolTipText(FText::Format(
		NSLOCTEXT("TCGNativeCard", "TooltipWithDefense", "{0}  |  {1}  |  COST {2}  |  ATK {3}  |  DEF {4}"),
		CardData.CardName,
		FText::FromName(CardData.Element),
		FText::AsNumber(CardData.Cost),
		FText::AsNumber(CardData.Attack),
		FText::AsNumber(CardData.Defense)));
}
