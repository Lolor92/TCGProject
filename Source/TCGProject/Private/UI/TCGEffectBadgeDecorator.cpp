#include "UI/TCGEffectBadgeDecorator.h"
#include "UI/TCGEffectTextFormatting.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/RichTextBlock.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
TCGEffectText::EBadgeKind GetBadgeKind(const FString& Tag)
{
	if (Tag.Equals(TEXT("onplay"), ESearchCase::IgnoreCase)) return TCGEffectText::EBadgeKind::OnPlay;
	if (Tag.Equals(TEXT("ondeath"), ESearchCase::IgnoreCase)) return TCGEffectText::EBadgeKind::OnDeath;
	if (Tag.Equals(TEXT("passive"), ESearchCase::IgnoreCase)) return TCGEffectText::EBadgeKind::Passive;
	if (Tag.Equals(TEXT("deathwatch"), ESearchCase::IgnoreCase)) return TCGEffectText::EBadgeKind::Deathwatch;
	if (Tag.Equals(TEXT("reaction"), ESearchCase::IgnoreCase)) return TCGEffectText::EBadgeKind::Reaction;
	if (Tag.Equals(TEXT("afterburn"), ESearchCase::IgnoreCase)) return TCGEffectText::EBadgeKind::Afterburn;
	return TCGEffectText::EBadgeKind::GenericTiming;
}

bool IsKeywordTag(const FString& Tag)
{
	return Tag.Equals(TEXT("burn"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("curse"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("heal"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("taunt"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("resonate"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("atk"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("def"), ESearchCase::IgnoreCase)
		|| Tag.Equals(TEXT("statpair"), ESearchCase::IgnoreCase);
}

FText GetDecoratorToolTip(const FTextRunInfo& RunInfo)
{
	const FString& Tag = RunInfo.Name;
	const FString Value = RunInfo.MetaData.FindRef(TEXT("value"));
	if (Tag.Equals(TEXT("burn"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("burn")), Value);
	}
	if (Tag.Equals(TEXT("curse"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("curse")), Value);
	}
	if (Tag.Equals(TEXT("heal"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("heal")), Value);
	}
	if (Tag.Equals(TEXT("taunt"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("taunt")), Value);
	}
	if (Tag.Equals(TEXT("resonate"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("resonate")), Value);
	}
	if (Tag.Equals(TEXT("atk"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("atk")), Value);
	}
	if (Tag.Equals(TEXT("def"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("def")), Value);
	}
	if (Tag.Equals(TEXT("statpair"), ESearchCase::IgnoreCase))
	{
		return TCGEffectText::GetGlossaryToolTip(FName(TEXT("statpair")), Value);
	}
	if (Tag.Equals(TEXT("cost"), ESearchCase::IgnoreCase))
	{
		return NSLOCTEXT("TCGEffectGlossary", "Cost", "A payment required to activate this effect.");
	}
	return TCGEffectText::GetTimingBadgeToolTip(GetBadgeKind(Tag));
}

class FTCGEffectBadgeTextDecorator final : public FRichTextDecorator
{
public:
	explicit FTCGEffectBadgeTextDecorator(URichTextBlock* InOwner)
		: FRichTextDecorator(InOwner)
		, RoundedBrush(FLinearColor::White, 2.5f)
	{
	}

	virtual bool Supports(const FTextRunParseResults& RunParseResult, const FString& Text) const override
	{
		return RunParseResult.Name.Equals(TEXT("timing"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("onplay"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("ondeath"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("passive"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("deathwatch"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("reaction"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("afterburn"), ESearchCase::IgnoreCase)
			|| RunParseResult.Name.Equals(TEXT("cost"), ESearchCase::IgnoreCase)
			|| IsKeywordTag(RunParseResult.Name);
	}

protected:
	virtual TSharedPtr<SWidget> CreateDecoratorWidget(
		const FTextRunInfo& RunInfo,
		const FTextBlockStyle& DefaultTextStyle) const override
	{
		const bool bIsCost = RunInfo.Name.Equals(TEXT("cost"), ESearchCase::IgnoreCase);
		const bool bIsKeyword = IsKeywordTag(RunInfo.Name);
		const bool bCompact = RunInfo.MetaData.FindRef(TEXT("scale")).Equals(
			TEXT("compact"), ESearchCase::IgnoreCase)
			// Nested glossary/timing tags do not need to repeat the scale metadata.
			// The owning rich-text style is an authoritative fallback, so an inline
			// "On Death" badge on a card face cannot accidentally use detail sizing.
			|| DefaultTextStyle.Font.Size <= 7;
		const int32 BadgeCharacterCount = RunInfo.Content.ToString().Len();
		const bool bLongBadge = !bIsCost && !bIsKeyword && BadgeCharacterCount > (bCompact ? 24 : 38);
		const int32 FontReduction = bCompact
			? (bLongBadge ? 2 : 1)
			: (bLongBadge ? 3 : 2);

		FSlateFontInfo BadgeFont = FCoreStyle::GetDefaultFontStyle(
			TEXT("Bold"),
			FMath::Max(bCompact ? 3 : 7, DefaultTextStyle.Font.Size - FontReduction));
		FLinearColor Background = TCGEffectText::GetTimingBadgeColor(GetBadgeKind(RunInfo.Name));
		if (bIsCost) Background = FLinearColor(0.74f, 0.50f, 0.12f, 1.0f);
		else if (bIsKeyword) Background = TCGEffectText::GetGlossaryColor(FName(*RunInfo.Name));
		const float BadgeHeight = bCompact ? 9.0f : 15.0f;
		const float BadgeMaxWidth = bCompact ? 118.0f : 296.0f;
		const FMargin Padding = bIsKeyword
			? (bCompact ? FMargin(1.25f, 0.0f) : FMargin(2.5f, 0.0f))
			: (bCompact
				? FMargin(2.5f, 0.0f)
				: FMargin(bLongBadge ? 4.0f : 5.0f, 0.0f));

		// Every inline semantic token shares the same outer height at a given
		// presentation scale. Width remains content-driven; exceptionally long
		// timings scale down horizontally instead of creating a taller two-line pill.
		return SNew(SBox)
			.HeightOverride(BadgeHeight)
			.MaxDesiredWidth(BadgeMaxWidth)
			[
				SNew(SBorder)
				.BorderImage(&RoundedBrush)
				.BorderBackgroundColor(Background)
				.Padding(Padding)
				.VAlign(VAlign_Center)
				.ToolTipText(GetDecoratorToolTip(RunInfo))
				[
					SNew(SScaleBox)
					.Stretch(EStretch::ScaleToFit)
					.StretchDirection(EStretchDirection::DownOnly)
					[
						SNew(STextBlock)
						.Text(RunInfo.Content)
						.Font(BadgeFont)
						.AutoWrapText(false)
						.LineHeightPercentage(0.92f)
						.ColorAndOpacity(FLinearColor(1.0f, 0.97f, 0.88f, 1.0f))
					]
				]
			];
	}

private:
	FSlateRoundedBoxBrush RoundedBrush;
};
}

TSharedPtr<ITextDecorator> UTCGEffectBadgeDecorator::CreateDecorator(URichTextBlock* InOwner)
{
	return MakeShared<FTCGEffectBadgeTextDecorator>(InOwner);
}
