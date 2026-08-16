#pragma once

#include "CoreMinimal.h"
#include "UI/TCGUIDataTypes.h"

namespace TCGEffectText
{
	/** Presentation category for a printed timing badge. This deliberately does
	 * not depend on a card's element, so the same rules term is always the same
	 * color throughout the game. */
	enum class EBadgeKind : uint8
	{
		GenericTiming,
		OnPlay,
		OnDeath,
		Passive,
		Deathwatch,
		Reaction,
		Afterburn
	};

	/** Pure helpers shared by the formatter and automation coverage. */
	TCGPROJECT_API EBadgeKind ClassifyTimingBadge(
		const FText& TimingText,
		bool bPassive);
	TCGPROJECT_API EBadgeKind ResolveTimingBadgeKind(const FTCGUIEffectLine& Effect);
	TCGPROJECT_API FString GetTimingBadgeTag(EBadgeKind BadgeKind);
	TCGPROJECT_API FText GetTimingBadgeToolTip(EBadgeKind BadgeKind);
	TCGPROJECT_API FLinearColor GetTimingBadgeColor(EBadgeKind BadgeKind);
	TCGPROJECT_API FText GetGlossaryToolTip(FName Keyword, const FString& Value);
	TCGPROJECT_API FLinearColor GetGlossaryColor(FName Keyword);
	/** Stable packaged asset used by every Burn status surface. */
	TCGPROJECT_API FSoftObjectPath GetBurnStatusIconAssetPath();
	/** Stable transparent reticle used by public effect-target confirmation cues. */
	TCGPROJECT_API FSoftObjectPath GetEffectTargetReticleAssetPath();
	/** Green counterpart used when the confirmed target receives a beneficial effect. */
	TCGPROJECT_API FSoftObjectPath GetPositiveEffectTargetReticleAssetPath();
	/** Font-safe fallback used only when the packaged texture cannot be loaded. */
	TCGPROJECT_API FText GetBurnStatusIconFallbackText();
	/** Compact label displayed beside the flame on an active Unit. */
	TCGPROJECT_API FText GetBurnStatusBadgeText(int32 TotalDamagePerTick);
	TCGPROJECT_API FText GetRuntimeBurnStatusToolTip(int32 DamagePerTick, int32 RemainingTurns);
	TCGPROJECT_API TArray<FTCGBurnStatusStackData> GetActiveBurnStatusStacks(
		const FTCGCardWidgetData& CardData);
	TCGPROJECT_API int32 GetTotalBurnDamagePerTick(const FTCGCardWidgetData& CardData);
	/** True only for the ordinary replicated transition produced by a Burn tick.
	 * Applications and duration refreshes therefore never satisfy it. */
	TCGPROJECT_API bool DidBurnStacksTick(
		const FTCGCardWidgetData& Previous,
		const FTCGCardWidgetData& Current);
	/** True when a same-card snapshot gains or refreshes Burn.
	 * Tick-only duration changes and expiry never satisfy it. */
	TCGPROJECT_API bool DidBurnStacksApply(
		const FTCGCardWidgetData& Previous,
		const FTCGCardWidgetData& Current);
	/** Compatibility-named helpers for the single, non-stacking Burn status. */
	TCGPROJECT_API FText GetStackedBurnStatusToolTip(const FTCGCardWidgetData& CardData);
	TCGPROJECT_API FText GetStackedBurnStatusSummary(const FTCGCardWidgetData& CardData);
	TCGPROJECT_API FText GetRuntimeDeathmarkStatusToolTip(int32 BurnDamagePerTick, int32 BurnDurationTurns);
	TCGPROJECT_API FText GetRuntimeCurseStatusToolTip();
	TCGPROJECT_API FText GetRuntimeGrantedDeathwatchStatusToolTip(
		int32 AttackBonus,
		int32 DefenseBonus);

	/** Build escaped rich text for rules prose, decorating recognized glossary
	 * terms without ever interpreting arbitrary authored text as markup. */
	TCGPROJECT_API FString BuildRichRulesBody(const FString& RulesBody);

	/** Markup consumed by UTCGEffectBadgeDecorator. */
	TCGPROJECT_API FText BuildRichEffectText(
		const FTCGUIEffectLine& Effect,
		FName Element,
		bool bCompact);

	/** Plain equivalent used for adaptive-size measurement and non-rich fallbacks. */
	TCGPROJECT_API FText BuildPlainEffectText(const FTCGUIEffectLine& Effect);

	TCGPROJECT_API FText BuildRichEffectList(
		const TArray<FTCGUIEffectLine>& Effects,
		FName Element,
		bool bCompact);

	TCGPROJECT_API FText BuildPlainEffectList(const TArray<FTCGUIEffectLine>& Effects);
}
