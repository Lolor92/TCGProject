#include "UI/TCGEffectTextFormatting.h"

namespace
{
FString EscapeEffectRichText(FString Value)
{
	Value.ReplaceInline(TEXT("&"), TEXT("&amp;"));
	Value.ReplaceInline(TEXT("<"), TEXT("&lt;"));
	Value.ReplaceInline(TEXT(">"), TEXT("&gt;"));
	Value.ReplaceInline(TEXT("\""), TEXT("&quot;"));
	return Value;
}

bool IsEffectWordCharacter(const TCHAR Character)
{
	return FChar::IsAlnum(Character) || Character == TEXT('_');
}

bool IsEffectWordAt(
	const FString& Value,
	const int32 StartIndex,
	const TCHAR* Word)
{
	const int32 WordLength = FCString::Strlen(Word);
	if (StartIndex < 0 || StartIndex + WordLength > Value.Len()
		|| !Value.Mid(StartIndex, WordLength).Equals(Word, ESearchCase::IgnoreCase))
	{
		return false;
	}

	const bool bStartsAtWordBoundary = StartIndex == 0
		|| !IsEffectWordCharacter(Value[StartIndex - 1]);
	const bool bEndsAtWordBoundary = StartIndex + WordLength >= Value.Len()
		|| !IsEffectWordCharacter(Value[StartIndex + WordLength]);
	return bStartsAtWordBoundary && bEndsAtWordBoundary;
}

void AppendEscapedRuleSlice(
	FString& Result,
	const FString& Source,
	const int32 StartIndex,
	const int32 EndIndex)
{
	if (EndIndex > StartIndex)
	{
		Result += EscapeEffectRichText(Source.Mid(StartIndex, EndIndex - StartIndex));
	}
}

bool TryConsumeParenthesizedValue(
	const FString& Source,
	const int32 StartIndex,
	int32& OutEndIndex,
	FString& OutValue)
{
	int32 Cursor = StartIndex;
	while (Cursor < Source.Len() && FChar::IsWhitespace(Source[Cursor]))
	{
		++Cursor;
	}
	if (Cursor >= Source.Len() || Source[Cursor] != TEXT('('))
	{
		return false;
	}

	const int32 ValueStart = ++Cursor;
	while (Cursor < Source.Len() && FChar::IsWhitespace(Source[Cursor]))
	{
		++Cursor;
	}
	const int32 DigitStart = Cursor;
	while (Cursor < Source.Len() && FChar::IsDigit(Source[Cursor]))
	{
		++Cursor;
	}
	if (DigitStart == Cursor)
	{
		return false;
	}
	const int32 DigitEnd = Cursor;
	while (Cursor < Source.Len() && FChar::IsWhitespace(Source[Cursor]))
	{
		++Cursor;
	}
	if (Cursor >= Source.Len() || Source[Cursor] != TEXT(')'))
	{
		return false;
	}

	OutEndIndex = Cursor + 1;
	OutValue = Source.Mid(DigitStart, DigitEnd - DigitStart);
	return !OutValue.IsEmpty() && ValueStart <= DigitStart;
}

bool TryConsumeSignedStatPair(
	const FString& Source,
	const int32 StartIndex,
	int32& OutEndIndex,
	FString& OutAttackValue,
	FString& OutDefenseValue)
{
	if (StartIndex < 0 || StartIndex >= Source.Len()
		|| (Source[StartIndex] != TEXT('+') && Source[StartIndex] != TEXT('-'))
		|| (StartIndex > 0 && IsEffectWordCharacter(Source[StartIndex - 1])))
	{
		return false;
	}

	int32 Cursor = StartIndex + 1;
	const int32 AttackDigitsStart = Cursor;
	while (Cursor < Source.Len() && FChar::IsDigit(Source[Cursor]))
	{
		++Cursor;
	}
	if (AttackDigitsStart == Cursor || Cursor >= Source.Len() || Source[Cursor] != TEXT('/'))
	{
		return false;
	}

	const int32 SlashIndex = Cursor++;
	if (Cursor >= Source.Len()
		|| (Source[Cursor] != TEXT('+') && Source[Cursor] != TEXT('-')))
	{
		return false;
	}
	const int32 DefenseStart = Cursor++;
	const int32 DefenseDigitsStart = Cursor;
	while (Cursor < Source.Len() && FChar::IsDigit(Source[Cursor]))
	{
		++Cursor;
	}
	if (DefenseDigitsStart == Cursor
		|| (Cursor < Source.Len() && IsEffectWordCharacter(Source[Cursor])))
	{
		return false;
	}

	OutEndIndex = Cursor;
	OutAttackValue = Source.Mid(StartIndex, SlashIndex - StartIndex);
	OutDefenseValue = Source.Mid(DefenseStart, Cursor - DefenseStart);
	return true;
}

bool IsDeathTimingLabel(const FString& Timing)
{
	return Timing.Contains(TEXT("DEATH"), ESearchCase::IgnoreCase)
		|| Timing.Contains(TEXT("DESTROY"), ESearchCase::IgnoreCase);
}

bool IsPlayTimingLabel(const FString& Timing)
{
	return Timing.Contains(TEXT("ON PLAY"), ESearchCase::IgnoreCase)
		|| Timing.Contains(TEXT(" PLAYED"), ESearchCase::IgnoreCase)
		|| Timing.Contains(TEXT(" PLAY "), ESearchCase::IgnoreCase)
		|| Timing.Contains(TEXT(" PLAYS "), ESearchCase::IgnoreCase)
		|| Timing.EndsWith(TEXT(" PLAY"), ESearchCase::IgnoreCase)
		|| Timing.EndsWith(TEXT(" PLAYS"), ESearchCase::IgnoreCase);
}

void AppendEffectSegment(FString& Result, const FString& Segment)
{
	FString Trimmed = Segment;
	Trimmed.TrimStartAndEndInline();
	if (Trimmed.IsEmpty())
	{
		return;
	}

	if (!Result.IsEmpty() && !Result.EndsWith(TEXT("\n")))
	{
		Result += TEXT(" ");
	}
	Result += Trimmed;
}

FString StripRedundantTimingPrefix(FString Body, const FString& Timing)
{
	Body.TrimStartAndEndInline();
	if (Timing.IsEmpty() || Body.Len() < Timing.Len()
		|| !Body.StartsWith(Timing, ESearchCase::IgnoreCase))
	{
		return Body;
	}
	if (Body.Len() == Timing.Len())
	{
		return FString();
	}

	int32 Cursor = Timing.Len();
	while (Cursor < Body.Len() && FChar::IsWhitespace(Body[Cursor]))
	{
		++Cursor;
	}
	if (Cursor >= Body.Len()
		|| (Body[Cursor] != TEXT(':') && Body[Cursor] != TEXT(',')))
	{
		return Body;
	}

	Body.RightChopInline(Cursor + 1);
	Body.TrimStartAndEndInline();
	return Body;
}
}

TCGEffectText::EBadgeKind TCGEffectText::ClassifyTimingBadge(
	const FText& TimingText,
	const bool bPassive)
{
	if (bPassive)
	{
		return EBadgeKind::Passive;
	}

	const FString Timing = TimingText.ToString();
	if (Timing.Equals(TEXT("REACTION"), ESearchCase::IgnoreCase))
	{
		return EBadgeKind::Reaction;
	}
	if (Timing.Equals(TEXT("AFTERBURN"), ESearchCase::IgnoreCase))
	{
		return EBadgeKind::Afterburn;
	}
	if (Timing.Equals(TEXT("DEATHWATCH"), ESearchCase::IgnoreCase))
	{
		return EBadgeKind::Deathwatch;
	}
	if (IsPlayTimingLabel(Timing))
	{
		return EBadgeKind::OnPlay;
	}
	if (IsDeathTimingLabel(Timing))
	{
		return EBadgeKind::OnDeath;
	}
	return EBadgeKind::GenericTiming;
}

TCGEffectText::EBadgeKind TCGEffectText::ResolveTimingBadgeKind(
	const FTCGUIEffectLine& Effect)
{
	switch (Effect.TimingStyle)
	{
	case ETCGUIEffectTimingStyle::OnPlay: return EBadgeKind::OnPlay;
	case ETCGUIEffectTimingStyle::OnDeath: return EBadgeKind::OnDeath;
	case ETCGUIEffectTimingStyle::Passive: return EBadgeKind::Passive;
	case ETCGUIEffectTimingStyle::Deathwatch: return EBadgeKind::Deathwatch;
	case ETCGUIEffectTimingStyle::Reaction: return EBadgeKind::Reaction;
	case ETCGUIEffectTimingStyle::Afterburn: return EBadgeKind::Afterburn;
	default:
		// Other is also the default for temporary and legacy snapshots, so keep the
		// text classifier as a compatibility fallback until every producer has a
		// semantic timing style.
		return ClassifyTimingBadge(Effect.TimingText, Effect.bPassive);
	}
}

FString TCGEffectText::GetTimingBadgeTag(const EBadgeKind BadgeKind)
{
	switch (BadgeKind)
	{
	case EBadgeKind::OnPlay: return TEXT("onplay");
	case EBadgeKind::OnDeath: return TEXT("ondeath");
	case EBadgeKind::Passive: return TEXT("passive");
	case EBadgeKind::Deathwatch: return TEXT("deathwatch");
	case EBadgeKind::Reaction: return TEXT("reaction");
	case EBadgeKind::Afterburn: return TEXT("afterburn");
	default: return TEXT("timing");
	}
}

FText TCGEffectText::GetTimingBadgeToolTip(const EBadgeKind BadgeKind)
{
	switch (BadgeKind)
	{
	case EBadgeKind::OnPlay:
		return NSLOCTEXT("TCGEffectGlossary", "OnPlay", "Activates when this card is played.");
	case EBadgeKind::OnDeath:
		return NSLOCTEXT("TCGEffectGlossary", "OnDeath", "Activates when this card dies and is sent from the field to the graveyard.");
	case EBadgeKind::Passive:
		return NSLOCTEXT("TCGEffectGlossary", "Passive", "Always applies automatically while its stated condition is true.");
	case EBadgeKind::Deathwatch:
		return NSLOCTEXT("TCGEffectGlossary", "Deathwatch", "Activates whenever a Unit dies.");
	case EBadgeKind::Reaction:
		return NSLOCTEXT("TCGEffectGlossary", "Reaction", "May activate from your hand when its stated event occurs. Pay every listed cost to use it.");
	case EBadgeKind::Afterburn:
		return NSLOCTEXT("TCGEffectGlossary", "Afterburn", "May activate from your hand after a Unit is destroyed by Burn.");
	default:
		return NSLOCTEXT("TCGEffectGlossary", "Timing", "Shows when this effect activates.");
	}
}

FLinearColor TCGEffectText::GetTimingBadgeColor(const EBadgeKind BadgeKind)
{
	switch (BadgeKind)
	{
	case EBadgeKind::OnPlay: return FLinearColor(0.08f, 0.48f, 0.23f, 1.0f);
	case EBadgeKind::OnDeath: return FLinearColor(0.42f, 0.18f, 0.58f, 1.0f);
	case EBadgeKind::Passive: return FLinearColor(0.10f, 0.35f, 0.68f, 1.0f);
	case EBadgeKind::Deathwatch: return FLinearColor(0.55f, 0.12f, 0.34f, 1.0f);
	case EBadgeKind::Reaction: return FLinearColor(0.74f, 0.36f, 0.08f, 1.0f);
	case EBadgeKind::Afterburn: return FLinearColor(0.62f, 0.16f, 0.12f, 1.0f);
	default: return FLinearColor(0.16f, 0.29f, 0.36f, 1.0f);
	}
}

FText TCGEffectText::GetGlossaryToolTip(const FName Keyword, const FString& Value)
{
	const FString Tag = Keyword.ToString();
	if (Tag.Equals(TEXT("burn"), ESearchCase::IgnoreCase))
	{
		return Value.IsEmpty()
			? NSLOCTEXT("TCGEffectGlossary", "Burn", "Burn deals 1 damage to this Unit at the end of each turn for 2 turns. Applying Burn again refreshes it to 2 turns; it does not stack.")
			: FText::Format(NSLOCTEXT("TCGEffectGlossary", "BurnValue", "Burn ({0}) deals {0} damage at the end of each turn. Applying Burn again refreshes it to 2 turns; it does not stack."), FText::FromString(Value));
	}
	if (Tag.Equals(TEXT("curse"), ESearchCase::IgnoreCase))
	{
		return GetRuntimeCurseStatusToolTip();
	}
	if (Tag.Equals(TEXT("heal"), ESearchCase::IgnoreCase))
	{
		return Value.IsEmpty()
			? NSLOCTEXT("TCGEffectGlossary", "Heal", "Heal restores current DEF, up to the card's printed base DEF.")
			: FText::Format(NSLOCTEXT("TCGEffectGlossary", "HealValue", "Restore {0} current DEF, up to the card's printed base DEF."), FText::FromString(Value));
	}
	if (Tag.Equals(TEXT("taunt"), ESearchCase::IgnoreCase))
	{
		return NSLOCTEXT(
			"TCGEffectGlossary",
			"Taunt",
			"Enemy Units in the directly opposing or adjacent columns must attack an applicable Taunt Unit. If several apply, the attacker may choose among them.");
	}
	if (Tag.Equals(TEXT("resonate"), ESearchCase::IgnoreCase))
	{
		return NSLOCTEXT(
			"TCGEffectGlossary",
			"Resonate",
			"When this card is played over another card, also activate the On Play effects of the cards beneath it. Resonate never activates On Death effects.");
	}
	if (Tag.Equals(TEXT("atk"), ESearchCase::IgnoreCase))
	{
		return NSLOCTEXT("TCGEffectGlossary", "ATK", "ATK determines how much battle damage this Unit deals when it attacks or retaliates.");
	}
	if (Tag.Equals(TEXT("def"), ESearchCase::IgnoreCase))
	{
		return NSLOCTEXT(
			"TCGEffectGlossary",
			"DEF",
			"DEF is this Unit's durability, and the Unit dies at 0. Damage lowers current DEF and persists across turns until the Unit is healed or destroyed.");
	}
	if (Tag.Equals(TEXT("statpair"), ESearchCase::IgnoreCase))
	{
		FString AttackValue;
		FString DefenseValue;
		if (!Value.Split(TEXT("/"), &AttackValue, &DefenseValue))
		{
			return NSLOCTEXT("TCGEffectGlossary", "StatPair", "Stat pairs are written in ATK/DEF order.");
		}
		return FText::Format(
			NSLOCTEXT("TCGEffectGlossary", "StatPairValue", "{0}: Modify ATK by {1} and DEF by {2}. Stat pairs are always written in ATK/DEF order."),
			FText::FromString(Value),
			FText::FromString(AttackValue),
			FText::FromString(DefenseValue));
	}
	return FText::GetEmpty();
}

FLinearColor TCGEffectText::GetGlossaryColor(const FName Keyword)
{
	const FString Tag = Keyword.ToString();
	if (Tag.Equals(TEXT("burn"), ESearchCase::IgnoreCase)) return FLinearColor(0.72f, 0.10f, 0.08f, 1.0f);
	if (Tag.Equals(TEXT("curse"), ESearchCase::IgnoreCase)) return FLinearColor(0.48f, 0.16f, 0.68f, 1.0f);
	if (Tag.Equals(TEXT("heal"), ESearchCase::IgnoreCase)) return FLinearColor(0.08f, 0.48f, 0.40f, 1.0f);
	if (Tag.Equals(TEXT("taunt"), ESearchCase::IgnoreCase)) return FLinearColor(0.58f, 0.39f, 0.10f, 1.0f);
	if (Tag.Equals(TEXT("resonate"), ESearchCase::IgnoreCase)) return FLinearColor(0.34f, 0.24f, 0.68f, 1.0f);
	if (Tag.Equals(TEXT("atk"), ESearchCase::IgnoreCase)) return FLinearColor(0.62f, 0.22f, 0.10f, 1.0f);
	if (Tag.Equals(TEXT("def"), ESearchCase::IgnoreCase)) return FLinearColor(0.12f, 0.38f, 0.62f, 1.0f);
	if (Tag.Equals(TEXT("statpair"), ESearchCase::IgnoreCase)) return FLinearColor(0.24f, 0.32f, 0.58f, 1.0f);
	return FLinearColor(0.16f, 0.29f, 0.36f, 1.0f);
}

FSoftObjectPath TCGEffectText::GetBurnStatusIconAssetPath()
{
	return FSoftObjectPath(TEXT("/Game/UI/Status/T_Status_BurnIcon.T_Status_BurnIcon"));
}

FSoftObjectPath TCGEffectText::GetEffectTargetReticleAssetPath()
{
	return FSoftObjectPath(TEXT("/Game/UI/Targeting/T_TargetReticle.T_TargetReticle"));
}

FSoftObjectPath TCGEffectText::GetPositiveEffectTargetReticleAssetPath()
{
	return FSoftObjectPath(TEXT(
		"/Game/UI/Targeting/T_TargetReticle_Positive.T_TargetReticle_Positive"));
}

FText TCGEffectText::GetBurnStatusIconFallbackText()
{
	return NSLOCTEXT("TCGRuntimeStatus", "BurnIconFallback", "B");
}

FText TCGEffectText::GetBurnStatusBadgeText(const int32 TotalDamagePerTick)
{
	return FText::Format(
		NSLOCTEXT("TCGRuntimeStatus", "BurnStatusBadge", "BURN ({0})"),
		FText::AsNumber(FMath::Max(0, TotalDamagePerTick)));
}

FText TCGEffectText::GetRuntimeBurnStatusToolTip(
	const int32 DamagePerTick,
	const int32 RemainingTurns)
{
	return FText::Format(
		NSLOCTEXT(
			"TCGRuntimeStatus",
			"BurnStatusToolTip",
			"Burn: This Unit takes {0} damage at the end of each turn. {1} turn(s) remaining. Applying Burn again refreshes it to 2 turns; it does not stack."),
		FText::AsNumber(DamagePerTick > 0 ? DamagePerTick : 1),
		FText::AsNumber(FMath::Max(0, RemainingTurns)));
}

TArray<FTCGBurnStatusStackData> TCGEffectText::GetActiveBurnStatusStacks(
	const FTCGCardWidgetData& CardData)
{
	TArray<FTCGBurnStatusStackData> ActiveStacks;
	for (const FTCGBurnStatusStackData& Stack : CardData.BurnStacks)
	{
		if (Stack.DamagePerTick <= 0 || Stack.RemainingTurns <= 0)
		{
			continue;
		}

		FTCGBurnStatusStackData& ActiveStack = ActiveStacks.AddDefaulted_GetRef();
		ActiveStack.DamagePerTick = FMath::Max(1, Stack.DamagePerTick);
		ActiveStack.RemainingTurns = Stack.RemainingTurns;
		break;
	}

	// Retain compatibility with replays, Blueprint producers, and snapshots made
	// before the single Burn status was represented by the compatibility array.
	if (ActiveStacks.IsEmpty() && CardData.BurnRemainingTurns > 0)
	{
		FTCGBurnStatusStackData& LegacyStack = ActiveStacks.AddDefaulted_GetRef();
		LegacyStack.DamagePerTick = CardData.BurnDamagePerTick > 0
			? CardData.BurnDamagePerTick
			: 1;
		LegacyStack.RemainingTurns = CardData.BurnRemainingTurns;
	}

	return ActiveStacks;
}

int32 TCGEffectText::GetTotalBurnDamagePerTick(const FTCGCardWidgetData& CardData)
{
	const TArray<FTCGBurnStatusStackData> ActiveStacks =
		GetActiveBurnStatusStacks(CardData);
	return ActiveStacks.IsEmpty() ? 0 : ActiveStacks[0].DamagePerTick;
}

bool TCGEffectText::DidBurnStacksTick(
	const FTCGCardWidgetData& Previous,
	const FTCGCardWidgetData& Current)
{
	if (Current.BurnTickSerial > Previous.BurnTickSerial)
	{
		return true;
	}
	if (Current.BurnTickSerial != Previous.BurnTickSerial)
	{
		return false;
	}

	const TArray<FTCGBurnStatusStackData> PreviousStacks =
		GetActiveBurnStatusStacks(Previous);
	if (PreviousStacks.IsEmpty())
	{
		return false;
	}

	const TArray<FTCGBurnStatusStackData> CurrentStacks =
		GetActiveBurnStatusStacks(Current);
	int32 PreviousRemainingTurns = 0;
	for (const FTCGBurnStatusStackData& Stack : PreviousStacks)
	{
		PreviousRemainingTurns += Stack.RemainingTurns;
	}
	int32 CurrentRemainingTurns = 0;
	for (const FTCGBurnStatusStackData& Stack : CurrentStacks)
	{
		CurrentRemainingTurns += Stack.RemainingTurns;
	}
	return CurrentStacks.Num() <= PreviousStacks.Num()
		&& CurrentRemainingTurns < PreviousRemainingTurns;
}

bool TCGEffectText::DidBurnStacksApply(
	const FTCGCardWidgetData& Previous,
	const FTCGCardWidgetData& Current)
{
	// A replicated tick can change the status tuple or remove the expired status. Classify
	// that transition first so it can never masquerade as a new application.
	if (DidBurnStacksTick(Previous, Current))
	{
		return false;
	}
	if (Current.BurnAppliedSerial > Previous.BurnAppliedSerial)
	{
		return true;
	}

	const TArray<FTCGBurnStatusStackData> PreviousStacks =
		GetActiveBurnStatusStacks(Previous);
	const TArray<FTCGBurnStatusStackData> CurrentStacks =
		GetActiveBurnStatusStacks(Current);
	if (CurrentStacks.IsEmpty())
	{
		return false;
	}

	if (PreviousStacks.IsEmpty() || CurrentStacks.Num() > PreviousStacks.Num())
	{
		return true;
	}

	// Compatibility fallback for single-status snapshots that lack an application
	// serial. Reapplying Burn refreshes the existing status duration.
	return CurrentStacks.Num() == 1
		&& PreviousStacks.Num() == 1
		&& CurrentStacks[0].RemainingTurns > PreviousStacks[0].RemainingTurns;
}

FText TCGEffectText::GetStackedBurnStatusToolTip(const FTCGCardWidgetData& CardData)
{
	const TArray<FTCGBurnStatusStackData> ActiveStacks = GetActiveBurnStatusStacks(CardData);
	if (ActiveStacks.IsEmpty())
	{
		return FText::GetEmpty();
	}

	const FTCGBurnStatusStackData& Status = ActiveStacks[0];
	return GetRuntimeBurnStatusToolTip(
		Status.DamagePerTick,
		Status.RemainingTurns);
}

FText TCGEffectText::GetStackedBurnStatusSummary(const FTCGCardWidgetData& CardData)
{
	const TArray<FTCGBurnStatusStackData> ActiveStacks = GetActiveBurnStatusStacks(CardData);
	if (ActiveStacks.IsEmpty())
	{
		return FText::GetEmpty();
	}

	return FText::FromString(FString::Printf(
		TEXT("%d DMG / %dT"),
		ActiveStacks[0].DamagePerTick,
		ActiveStacks[0].RemainingTurns));
}

FText TCGEffectText::GetRuntimeDeathmarkStatusToolTip(
	const int32 BurnDamagePerTick,
	const int32 BurnDurationTurns)
{
	(void)BurnDamagePerTick;
	(void)BurnDurationTurns;
	return NSLOCTEXT(
		"TCGRuntimeStatus",
		"DeathmarkStatusToolTip",
		"Deathmark: When this Unit dies, its adjacent allies receive Burn.");
}

FText TCGEffectText::GetRuntimeCurseStatusToolTip()
{
	return NSLOCTEXT(
		"TCGRuntimeStatus",
		"CurseStatusToolTip",
		"Curse: When this Unit is destroyed, its owner loses 1 Aether. Curse does not stack.");
}

FText TCGEffectText::GetRuntimeGrantedDeathwatchStatusToolTip(
	const int32 AttackBonus,
	const int32 DefenseBonus)
{
	return FText::Format(
		NSLOCTEXT(
			"TCGRuntimeStatus",
			"GrantedDeathwatchStatusToolTip",
			"Granted Deathwatch: Whenever a Unit is destroyed, this Unit gains {0}."),
		FText::FromString(FString::Printf(
			TEXT("%+d/%+d"),
			AttackBonus,
			DefenseBonus)));
}

FString TCGEffectText::BuildRichRulesBody(const FString& RulesBody)
{
	FString Result;
	int32 PlainStart = 0;
	int32 Cursor = 0;
	while (Cursor < RulesBody.Len())
	{
		int32 StatPairEnd = INDEX_NONE;
		FString AttackValue;
		FString DefenseValue;
		if (TryConsumeSignedStatPair(
			RulesBody,
			Cursor,
			StatPairEnd,
			AttackValue,
			DefenseValue))
		{
			AppendEscapedRuleSlice(Result, RulesBody, PlainStart, Cursor);
			const FString VisiblePair = RulesBody.Mid(Cursor, StatPairEnd - Cursor);
			Result += FString::Printf(
				TEXT("<statpair value=\"%s/%s\">%s</>"),
				*EscapeEffectRichText(AttackValue),
				*EscapeEffectRichText(DefenseValue),
				*EscapeEffectRichText(VisiblePair));
			Cursor = StatPairEnd;
			PlainStart = Cursor;
			continue;
		}

		const TCHAR* Keyword = nullptr;
		const TCHAR* Tag = nullptr;
		int32 KeywordLength = 0;
		bool bCanHaveValue = false;

		if (IsEffectWordAt(RulesBody, Cursor, TEXT("On Death")))
		{
			Keyword = TEXT("On Death");
			Tag = TEXT("ondeath");
			KeywordLength = 8;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Burning")))
		{
			Keyword = TEXT("Burning");
			Tag = TEXT("burn");
			KeywordLength = 7;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Burn")))
		{
			Keyword = TEXT("Burn");
			Tag = TEXT("burn");
			KeywordLength = 4;
			bCanHaveValue = true;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Cursed")))
		{
			Keyword = TEXT("Cursed");
			Tag = TEXT("curse");
			KeywordLength = 6;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Curse")))
		{
			Keyword = TEXT("Curse");
			Tag = TEXT("curse");
			KeywordLength = 5;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Heal")))
		{
			Keyword = TEXT("Heal");
			Tag = TEXT("heal");
			KeywordLength = 4;
			bCanHaveValue = true;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Taunt")))
		{
			Keyword = TEXT("Taunt");
			Tag = TEXT("taunt");
			KeywordLength = 5;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("Resonate")))
		{
			Keyword = TEXT("Resonate");
			Tag = TEXT("resonate");
			KeywordLength = 8;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("ATK")))
		{
			Keyword = TEXT("ATK");
			Tag = TEXT("atk");
			KeywordLength = 3;
		}
		else if (IsEffectWordAt(RulesBody, Cursor, TEXT("DEF")))
		{
			Keyword = TEXT("DEF");
			Tag = TEXT("def");
			KeywordLength = 3;
		}

		if (!Keyword)
		{
			++Cursor;
			continue;
		}

		AppendEscapedRuleSlice(Result, RulesBody, PlainStart, Cursor);
		int32 TokenEnd = Cursor + KeywordLength;
		FString Value;
		if (bCanHaveValue)
		{
			TryConsumeParenthesizedValue(RulesBody, TokenEnd, TokenEnd, Value);
		}
		const FString VisibleToken = RulesBody.Mid(Cursor, TokenEnd - Cursor);
		const FString CanonicalVisibleToken = VisibleToken.ToUpper();
		if (Value.IsEmpty())
		{
			Result += FString::Printf(
				TEXT("<%s>%s</>"),
				Tag,
				*EscapeEffectRichText(CanonicalVisibleToken));
		}
		else
		{
			Result += FString::Printf(
				TEXT("<%s value=\"%s\">%s</>"),
				Tag,
				*EscapeEffectRichText(Value),
				*EscapeEffectRichText(CanonicalVisibleToken));
		}
		Cursor = TokenEnd;
		PlainStart = Cursor;
	}
	AppendEscapedRuleSlice(Result, RulesBody, PlainStart, RulesBody.Len());
	return Result;
}

namespace
{
FString GetStructuredLead(const FTCGUIEffectLine& Effect)
{
	FString Lead = Effect.LeadText.ToString();
	Lead.TrimStartAndEndInline();
	if (Lead.IsEmpty() && Effect.TimingText.IsEmpty() && Effect.CostText.IsEmpty())
	{
		Lead = Effect.EffectText.ToString();
		Lead.TrimStartAndEndInline();
	}
	return Lead;
}
}

FText TCGEffectText::BuildRichEffectText(
	const FTCGUIEffectLine& Effect,
	const FName /*Element*/,
	const bool bCompact)
{
	FString Result;
	FString Timing = Effect.TimingText.ToString();
	Timing.TrimStartAndEndInline();
	Timing.ToUpperInline();
	if (!Timing.IsEmpty())
	{
		const EBadgeKind BadgeKind = ResolveTimingBadgeKind(Effect);
		const FString BadgeTag = GetTimingBadgeTag(BadgeKind);
		Result += FString::Printf(
			TEXT("<%s scale=\"%s\">%s</>"),
			*BadgeTag,
			bCompact ? TEXT("compact") : TEXT("detail"),
			*EscapeEffectRichText(Timing));
	}

	const FString StructuredLead = StripRedundantTimingPrefix(
		GetStructuredLead(Effect),
		Timing);
	const bool bHasBody = !StructuredLead.IsEmpty()
		|| !Effect.CostText.IsEmpty()
		|| !Effect.OutcomeText.IsEmpty();
	if (!Timing.IsEmpty() && bHasBody)
	{
		Result += TEXT(":");
	}
	AppendEffectSegment(Result, BuildRichRulesBody(StructuredLead));

	FString Cost = Effect.CostText.ToString();
	Cost.TrimStartAndEndInline();
	if (!Cost.IsEmpty())
	{
		if (!Result.IsEmpty())
		{
			Result += TEXT(" ");
		}
		Result += FString::Printf(
			TEXT("<cost scale=\"%s\">COST</>"),
			bCompact ? TEXT("compact") : TEXT("detail"));
		AppendEffectSegment(Result, BuildRichRulesBody(Cost));
	}

	AppendEffectSegment(Result, BuildRichRulesBody(Effect.OutcomeText.ToString()));
	return FText::FromString(Result);
}

FText TCGEffectText::BuildPlainEffectText(const FTCGUIEffectLine& Effect)
{
	FString Result;
	FString Timing = Effect.TimingText.ToString();
	Timing.TrimStartAndEndInline();
	Timing.ToUpperInline();
	const FString Lead = StripRedundantTimingPrefix(
		GetStructuredLead(Effect),
		Timing);
	const bool bHasBody = !Lead.IsEmpty()
		|| !Effect.CostText.IsEmpty()
		|| !Effect.OutcomeText.IsEmpty();
	AppendEffectSegment(Result, Timing);
	if (!Timing.IsEmpty() && bHasBody)
	{
		Result += TEXT(":");
	}
	AppendEffectSegment(Result, Lead);
	if (!Effect.CostText.IsEmpty())
	{
		AppendEffectSegment(Result, TEXT("COST"));
		AppendEffectSegment(Result, Effect.CostText.ToString());
	}
	AppendEffectSegment(Result, Effect.OutcomeText.ToString());
	return FText::FromString(Result);
}

FText TCGEffectText::BuildRichEffectList(
	const TArray<FTCGUIEffectLine>& Effects,
	const FName Element,
	const bool bCompact)
{
	FString Result;
	for (const FTCGUIEffectLine& Effect : Effects)
	{
		const FString Line = BuildRichEffectText(Effect, Element, bCompact).ToString();
		if (Line.IsEmpty())
		{
			continue;
		}
		if (!Result.IsEmpty())
		{
			Result += TEXT("\n\n");
		}
		Result += Line;
	}
	return Result.IsEmpty()
		? NSLOCTEXT("TCGNativeCard", "UnitCardDescriptionRich", "No printed effect.")
		: FText::FromString(Result);
}

FText TCGEffectText::BuildPlainEffectList(const TArray<FTCGUIEffectLine>& Effects)
{
	FString Result;
	for (const FTCGUIEffectLine& Effect : Effects)
	{
		const FString Line = BuildPlainEffectText(Effect).ToString();
		if (Line.IsEmpty())
		{
			continue;
		}
		if (!Result.IsEmpty())
		{
			Result += TEXT("\n\n");
		}
		Result += Line;
	}
	return Result.IsEmpty()
		? NSLOCTEXT("TCGNativeCard", "UnitCardDescriptionPlain", "No printed effect.")
		: FText::FromString(Result);
}
