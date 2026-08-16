#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/TCGEffectTextFormatting.h"
#include "GameState/TCG_PresentationConstants.h"

namespace TCGEffectTextFormattingTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStructuredEffectTextFormattingTest,
	"TCG.UI.EffectText.StructuredBadges",
	TCGEffectTextFormattingTests::TestFlags)

bool FTCGStructuredEffectTextFormattingTest::RunTest(const FString& Parameters)
{
	FTCGUIEffectLine Effect;
	Effect.EffectText = FText::FromString(
		TEXT("When you play a Cost 0 Unit, you may target 1 Unit. "
			"Send 1 other Unit to the graveyard. Play 1 Unit on the target."));
	Effect.TimingText = FText::FromString(TEXT("WHEN YOU PLAY A COST 0 UNIT"));
	Effect.LeadText = FText::FromString(TEXT("You may target 1 Unit."));
	Effect.CostText = FText::FromString(TEXT("Send 1 other Unit to the graveyard."));
	Effect.OutcomeText = FText::FromString(TEXT("Play 1 Unit on the target."));

	const FString RichText = TCGEffectText::BuildRichEffectText(
		Effect, TEXT("Fire"), false).ToString();
	TestTrue(TEXT("Timing uses the inline timing badge"), RichText.Contains(
		TEXT("<onplay scale=\"detail\">WHEN YOU PLAY A COST 0 UNIT</>")));
	TestTrue(TEXT("Rules body follows the timing badge after a colon"), RichText.Contains(
		TEXT("WHEN YOU PLAY A COST 0 UNIT</>: You may target 1 Unit.")));
	TestTrue(TEXT("True activation cost uses the inline cost badge"), RichText.Contains(
		TEXT("<cost scale=\"detail\">COST</> Send 1 other Unit to the graveyard.")));

	const FString PlainText = TCGEffectText::BuildPlainEffectText(Effect).ToString();
	TestEqual(
		TEXT("Plain fallback preserves timing, declaration, cost, and outcome order"),
		PlainText,
		FString(TEXT("WHEN YOU PLAY A COST 0 UNIT: You may target 1 Unit. COST "
			"Send 1 other Unit to the graveyard. Play 1 Unit on the target.")));

	FTCGUIEffectLine EscapedEffect;
	EscapedEffect.EffectText = FText::FromString(TEXT("Gain <2 ATK & draw."));
	const FString EscapedRichText = TCGEffectText::BuildRichEffectText(
		EscapedEffect, TEXT("Fire"), true).ToString();
	TestEqual(
		TEXT("Authored rule symbols cannot become accidental rich-text markup"),
		EscapedRichText,
		FString(TEXT("Gain &lt;2 <atk>ATK</> &amp; draw.")));

	FTCGUIEffectLine PassiveEffect;
	PassiveEffect.TimingText = FText::FromString(TEXT("PASSIVE"));
	PassiveEffect.bPassive = true;
	PassiveEffect.LeadText = FText::FromString(
		TEXT("This Unit gains 1 ATK while you have 5 or more cards in your graveyard."));
	const FString PassiveRichText = TCGEffectText::BuildRichEffectText(
		PassiveEffect, TEXT("Water"), false).ToString();
	TestTrue(
		TEXT("Continuous rules use the distinct passive badge instead of an event timing badge"),
		PassiveRichText.StartsWith(TEXT("<passive scale=\"detail\">PASSIVE</>:")));

	FTCGUIEffectLine DeathwatchEffect;
	DeathwatchEffect.TimingText = FText::FromString(TEXT("DEATHWATCH"));
	DeathwatchEffect.TimingStyle = ETCGUIEffectTimingStyle::Deathwatch;
	DeathwatchEffect.LeadText = FText::FromString(
		TEXT("Burn a non-Burning enemy Unit and Heal (1) this Unit."));
	const FString DeathwatchRichText = TCGEffectText::BuildRichEffectText(
		DeathwatchEffect, TEXT("Wind"), false).ToString();
	TestTrue(TEXT("Deathwatch uses its dedicated timing badge"),
		DeathwatchRichText.StartsWith(
			TEXT("<deathwatch scale=\"detail\">DEATHWATCH</>:")));
	TestEqual(TEXT("Deathwatch has its own semantic classification"),
		TCGEffectText::ClassifyTimingBadge(
			FText::FromString(TEXT("DEATHWATCH")), false),
		TCGEffectText::EBadgeKind::Deathwatch);
	TestTrue(TEXT("Deathwatch tooltip explains the global death trigger"),
		TCGEffectText::GetTimingBadgeToolTip(
			TCGEffectText::EBadgeKind::Deathwatch).ToString().Contains(
				TEXT("whenever a Unit dies")));

	FTCGUIEffectLine ReactionEffect;
	ReactionEffect.TimingText = FText::FromString(TEXT("REACTION"));
	ReactionEffect.TimingStyle = ETCGUIEffectTimingStyle::Reaction;
	ReactionEffect.LeadText = FText::FromString(
		TEXT("Negate the attack and Burn the attacker."));
	const FString ReactionRichText = TCGEffectText::BuildRichEffectText(
		ReactionEffect, TEXT("Fire"), false).ToString();
	TestTrue(TEXT("Reaction uses its dedicated timing badge"),
		ReactionRichText.StartsWith(TEXT("<reaction scale=\"detail\">REACTION</>:")));
	TestEqual(TEXT("Reaction has semantic classification"),
		TCGEffectText::ClassifyTimingBadge(
			FText::FromString(TEXT("REACTION")), false),
		TCGEffectText::EBadgeKind::Reaction);
	TestTrue(TEXT("Reaction tooltip explains that it activates from hand"),
		TCGEffectText::GetTimingBadgeToolTip(
			TCGEffectText::EBadgeKind::Reaction).ToString().Contains(
				TEXT("from your hand")));

	FTCGUIEffectLine AfterburnEffect;
	AfterburnEffect.TimingText = FText::FromString(TEXT("AFTERBURN"));
	AfterburnEffect.TimingStyle = ETCGUIEffectTimingStyle::Afterburn;
	AfterburnEffect.LeadText = FText::FromString(
		TEXT("AFTERBURN: You may play this from your hand for 0 Aether in an empty zone, and also Burn an enemy Unit."));
	const FString AfterburnRichText = TCGEffectText::BuildRichEffectText(
		AfterburnEffect, TEXT("Fire"), true).ToString();
	TestTrue(TEXT("Afterburn uses its dedicated timing badge"),
		AfterburnRichText.StartsWith(TEXT("<afterburn scale=\"compact\">AFTERBURN</>:")));
	TestEqual(TEXT("A structured timing label is never repeated in its rules body"),
		AfterburnRichText.Replace(TEXT("<afterburn scale=\"compact\">AFTERBURN</>"), TEXT(""))
			.Contains(TEXT("AFTERBURN")),
		false);
	TestEqual(TEXT("The plain fallback also removes a repeated structured timing label"),
		TCGEffectText::BuildPlainEffectText(AfterburnEffect).ToString(),
		FString(TEXT("AFTERBURN: You may play this from your hand for 0 Aether in an empty zone, and also Burn an enemy Unit.")));
	TestEqual(TEXT("Afterburn has semantic classification"),
		TCGEffectText::ResolveTimingBadgeKind(AfterburnEffect),
		TCGEffectText::EBadgeKind::Afterburn);
	const FString AfterburnHint = TCGEffectText::GetTimingBadgeToolTip(
		TCGEffectText::EBadgeKind::Afterburn).ToString();
	TestTrue(TEXT("Afterburn tooltip names Burn destruction"),
		AfterburnHint.Contains(TEXT("destroyed by Burn")));

	FTCGUIEffectLine GlossaryEffect;
	GlossaryEffect.TimingText = FText::FromString(TEXT("ON DEATH"));
	GlossaryEffect.LeadText = FText::FromString(
		TEXT("Give an enemy Unit On Death: Burn adjacent allies, then Heal (1) its DEF and give it +1/+0."));
	const FString GlossaryRichText = TCGEffectText::BuildRichEffectText(
		GlossaryEffect, TEXT("Light"), false).ToString();
	TestTrue(TEXT("Death timings use the semantic death badge"),
		GlossaryRichText.StartsWith(TEXT("<ondeath scale=\"detail\">ON DEATH</>:")));
	TestTrue(TEXT("Nested death timing receives the same semantic markup"),
		GlossaryRichText.Contains(TEXT("<ondeath>ON DEATH</>")));
	TestTrue(TEXT("Default Burn becomes glossary markup without redundant values"),
		GlossaryRichText.Contains(TEXT("<burn>BURN</>")));
	TestTrue(TEXT("Canonical Heal values remain visible and become glossary markup"),
		GlossaryRichText.Contains(TEXT("<heal value=\"1\">HEAL (1)</>")));
	TestTrue(TEXT("DEF shorthand becomes glossary markup"),
		GlossaryRichText.Contains(TEXT("<def>DEF</>")));
	TestTrue(TEXT("Signed ATK/DEF pairs become value-aware glossary markup"),
		GlossaryRichText.Contains(TEXT("<statpair value=\"+1/+0\">+1/+0</>")));
	TestEqual(TEXT("On Play always uses fixed green independent of element"),
		TCGEffectText::GetTimingBadgeColor(TCGEffectText::EBadgeKind::OnPlay),
		FLinearColor(0.08f, 0.48f, 0.23f, 1.0f));
	TestFalse(TEXT("On Play and On Death never share a semantic color"),
		TCGEffectText::GetTimingBadgeColor(TCGEffectText::EBadgeKind::OnPlay)
			== TCGEffectText::GetTimingBadgeColor(TCGEffectText::EBadgeKind::OnDeath));
	TestFalse(TEXT("On Death and Passive never share a semantic color"),
		TCGEffectText::GetTimingBadgeColor(TCGEffectText::EBadgeKind::OnDeath)
			== TCGEffectText::GetTimingBadgeColor(TCGEffectText::EBadgeKind::Passive));
	FTCGUIEffectLine SemanticTimingEffect;
	SemanticTimingEffect.TimingText = FText::FromString(TEXT("A deliberately broad authored caption"));
	SemanticTimingEffect.TimingStyle = ETCGUIEffectTimingStyle::OnPlay;
	TestEqual(TEXT("Semantic timing data takes priority over authored caption classification"),
		TCGEffectText::ResolveTimingBadgeKind(SemanticTimingEffect),
		TCGEffectText::EBadgeKind::OnPlay);
	const FString BurnHint = TCGEffectText::GetGlossaryToolTip(
		FName(TEXT("burn")), FString()).ToString();
	TestTrue(TEXT("Default Burn glossary describes one damage"), BurnHint.Contains(TEXT("1 damage")));
	TestTrue(TEXT("Default Burn glossary describes its two-turn duration"), BurnHint.Contains(TEXT("2 turns")));
	TestTrue(TEXT("Default Burn glossary explains duration refresh"),
		BurnHint.Contains(TEXT("refreshes")));
	TestTrue(TEXT("Default Burn glossary explains that it does not stack"),
		BurnHint.Contains(TEXT("does not stack")));
	const FString DefenseHint = TCGEffectText::GetGlossaryToolTip(
		FName(TEXT("def")), FString()).ToString();
	TestTrue(TEXT("DEF glossary says damage persists across turns"),
		DefenseHint.Contains(TEXT("persists across turns")));
	TestTrue(TEXT("DEF glossary names healing or destruction as the endpoints"),
		DefenseHint.Contains(TEXT("healed or destroyed")));
	TestFalse(TEXT("DEF glossary no longer promises End Phase restoration"),
		DefenseHint.Contains(TEXT("End Phase")));
	TestTrue(TEXT("Heal value is included in its glossary hint"),
		TCGEffectText::GetGlossaryToolTip(FName(TEXT("heal")), TEXT("2")).ToString().Contains(TEXT("2")));
	const FString TauntRules =
		TCGEffectText::BuildRichRulesBody(TEXT("Taunt."));
	TestTrue(TEXT("Taunt is rendered as a glossary keyword"),
		TauntRules.Contains(TEXT("<taunt>TAUNT</>")));
	const FString TauntHint = TCGEffectText::GetGlossaryToolTip(
		FName(TEXT("taunt")), FString()).ToString();
	TestTrue(TEXT("Taunt explains its opposing and adjacent column reach"),
		TauntHint.Contains(TEXT("directly opposing or adjacent columns")));
	TestTrue(TEXT("Taunt explains how multiple applicable Units are chosen"),
		TauntHint.Contains(TEXT("several apply")));
	const FString ResonateRules =
		TCGEffectText::BuildRichRulesBody(TEXT("Resonate."));
	TestTrue(TEXT("Resonate is rendered as a glossary keyword"),
		ResonateRules.Contains(TEXT("<resonate>RESONATE</>")));
	TestTrue(TEXT("Burning uses canonical uppercase keyword text"),
		TCGEffectText::BuildRichRulesBody(TEXT("a Burning Unit"))
			.Contains(TEXT("<burn>BURNING</>")));
	const FString ResonateHint = TCGEffectText::GetGlossaryToolTip(
		FName(TEXT("resonate")), FString()).ToString();
	TestTrue(TEXT("Resonate explains that only cards beneath replay On Play"),
		ResonateHint.Contains(TEXT("On Play"))
			&& ResonateHint.Contains(TEXT("beneath")));
	TestTrue(TEXT("Resonate explicitly excludes On Death"),
		ResonateHint.Contains(TEXT("never activates On Death")));
	TestFalse(TEXT("Resonate has a distinct glossary color from Taunt"),
		TCGEffectText::GetGlossaryColor(FName(TEXT("resonate")))
			== TCGEffectText::GetGlossaryColor(FName(TEXT("taunt"))));
	const FString RuntimeBurnHint = TCGEffectText::GetRuntimeBurnStatusToolTip(2, 2).ToString();
	TestEqual(TEXT("Burn status icon uses the stable packaged path"),
		TCGEffectText::GetBurnStatusIconAssetPath().ToString(),
		FString(TEXT("/Game/UI/Status/T_Status_BurnIcon.T_Status_BurnIcon")));
	TestFalse(TEXT("Burn status icon has a deterministic missing-asset fallback"),
		TCGEffectText::GetBurnStatusIconFallbackText().IsEmpty());
	TestEqual(TEXT("Burn card badge names the status and shows total tick damage"),
		TCGEffectText::GetBurnStatusBadgeText(5).ToString(),
		FString(TEXT("BURN (5)")));
	TestEqual(TEXT("Status application and activation pulses last 1.5 seconds"),
		TCGPresentationTiming::StatusBadgeImpactDurationSeconds,
		1.5f);
	TestEqual(TEXT("Combat-stat changes pulse for 0.75 seconds"),
		TCGPresentationTiming::StatChangePulseDurationSeconds,
		0.75f);
	TestEqual(TEXT("Lethal cards hold the broken-glass cue for 0.5 seconds"),
		TCGPresentationTiming::DeathExitPresentationDurationSeconds,
		0.50f);
	TestEqual(TEXT("Lethal cards shake and fade in glass for 0.1 seconds"),
		TCGPresentationTiming::DeathShakeDurationSeconds,
		0.10f);
	TestEqual(TEXT("Combat-stat badges peak at 150 percent scale"),
		TCGPresentationMotion::StatChangePulsePeakScale,
		1.50f);
	TestTrue(TEXT("Runtime Burn tooltip includes damage per tick"),
		RuntimeBurnHint.Contains(TEXT("2 damage")));
	TestTrue(TEXT("Runtime Burn tooltip includes remaining duration"),
		RuntimeBurnHint.Contains(TEXT("2 turn")));
	TestTrue(TEXT("Runtime Burn tooltip explains refresh instead of stacking"),
		RuntimeBurnHint.Contains(TEXT("refreshes"))
			&& RuntimeBurnHint.Contains(TEXT("does not stack")));

	FTCGCardWidgetData BurnCard;
	FTCGBurnStatusStackData& FirstBurn = BurnCard.BurnStacks.AddDefaulted_GetRef();
	FirstBurn.DamagePerTick = 1;
	FirstBurn.RemainingTurns = 2;
	// A stale pre-rule-change payload must still present as one refreshable status.
	// Runtime producers now keep this compatibility array at one entry.
	FTCGBurnStatusStackData& DuplicateBurn = BurnCard.BurnStacks.AddDefaulted_GetRef();
	DuplicateBurn.DamagePerTick = 1;
	DuplicateBurn.RemainingTurns = 2;
	const TArray<FTCGBurnStatusStackData> NormalizedBurnStatuses =
		TCGEffectText::GetActiveBurnStatusStacks(BurnCard);
	TestEqual(TEXT("Burn presentation exposes only one active status"),
		NormalizedBurnStatuses.Num(), 1);
	TestEqual(TEXT("Burn presentation uses the single status damage"),
		TCGEffectText::GetTotalBurnDamagePerTick(BurnCard), 1);
	const FString BurnStatusHint =
		TCGEffectText::GetStackedBurnStatusToolTip(BurnCard).ToString();
	TestTrue(TEXT("Burn tooltip reports damage and remaining duration"),
		BurnStatusHint.Contains(TEXT("1 damage"))
			&& BurnStatusHint.Contains(TEXT("2 turn")));
	TestTrue(TEXT("Burn tooltip describes one refreshable, non-stacking status"),
		BurnStatusHint.Contains(TEXT("refreshes"))
			&& BurnStatusHint.Contains(TEXT("does not stack")));
	TestEqual(TEXT("Preview summary presents one Burn status"),
		TCGEffectText::GetStackedBurnStatusSummary(BurnCard).ToString(),
		FString(TEXT("1 DMG / 2T")));

	FTCGCardWidgetData BeforeLegacyDetectedTick;
	FTCGBurnStatusStackData& BeforeShortBurn =
		BeforeLegacyDetectedTick.BurnStacks.AddDefaulted_GetRef();
	BeforeShortBurn.DamagePerTick = 1;
	BeforeShortBurn.RemainingTurns = 2;
	FTCGCardWidgetData AfterLegacyDetectedTick;
	FTCGBurnStatusStackData& AfterShortBurn =
		AfterLegacyDetectedTick.BurnStacks.AddDefaulted_GetRef();
	AfterShortBurn.DamagePerTick = 1;
	AfterShortBurn.RemainingTurns = 1;
	TestTrue(TEXT("A one-turn duration decrement identifies a Burn tick"),
		TCGEffectText::DidBurnStacksTick(BeforeLegacyDetectedTick, AfterLegacyDetectedTick));
	TestFalse(TEXT("A Burn tick is never classified as a new application"),
		TCGEffectText::DidBurnStacksApply(BeforeLegacyDetectedTick, AfterLegacyDetectedTick));

	FTCGCardWidgetData BeforeBurnRefresh;
	FTCGBurnStatusStackData& BurnBeforeRefresh =
		BeforeBurnRefresh.BurnStacks.AddDefaulted_GetRef();
	BurnBeforeRefresh.DamagePerTick = 1;
	BurnBeforeRefresh.RemainingTurns = 1;
	FTCGCardWidgetData AfterBurnRefresh;
	FTCGBurnStatusStackData& BurnAfterRefresh =
		AfterBurnRefresh.BurnStacks.AddDefaulted_GetRef();
	BurnAfterRefresh.DamagePerTick = 1;
	BurnAfterRefresh.RemainingTurns = 2;
	TestFalse(TEXT("A single Burn duration refresh never looks like a tick"),
		TCGEffectText::DidBurnStacksTick(BeforeBurnRefresh, AfterBurnRefresh));
	TestTrue(TEXT("A single Burn duration refresh is detected as an application"),
		TCGEffectText::DidBurnStacksApply(BeforeBurnRefresh, AfterBurnRefresh));

	FTCGCardWidgetData BeforeSameDurationApplication = AfterBurnRefresh;
	BeforeSameDurationApplication.BurnAppliedSerial = 11;
	FTCGCardWidgetData AfterSameDurationApplication = BeforeSameDurationApplication;
	AfterSameDurationApplication.BurnAppliedSerial = 12;
	TestFalse(TEXT("A same-duration Burn application never looks like a tick"),
		TCGEffectText::DidBurnStacksTick(
			BeforeSameDurationApplication,
			AfterSameDurationApplication));
	TestTrue(TEXT("BurnAppliedSerial detects an application with no visible duration change"),
		TCGEffectText::DidBurnStacksApply(
			BeforeSameDurationApplication,
			AfterSameDurationApplication));
	FTCGCardWidgetData AfterApplicationSerialReset = BeforeSameDurationApplication;
	AfterApplicationSerialReset.BurnAppliedSerial = 0;
	TestFalse(TEXT("A Burn application serial reset never creates an application cue"),
		TCGEffectText::DidBurnStacksApply(
			BeforeSameDurationApplication,
			AfterApplicationSerialReset));

	FTCGCardWidgetData BeforeSerialTick = BeforeLegacyDetectedTick;
	BeforeSerialTick.BurnTickSerial = 7;
	FTCGCardWidgetData AfterFinalSerialTick;
	AfterFinalSerialTick.BurnTickSerial = 8;
	AfterFinalSerialTick.LastBurnTickDamage = 4;
	TestTrue(TEXT("The public tick serial identifies a final tick after Burn expires"),
		TCGEffectText::DidBurnStacksTick(BeforeSerialTick, AfterFinalSerialTick));
	TestEqual(TEXT("The UI snapshot preserves exact damage from the last Burn status"),
		AfterFinalSerialTick.LastBurnTickDamage, 4);
	FTCGCardWidgetData AfterSerialReset = BeforeLegacyDetectedTick;
	AfterSerialReset.BurnTickSerial = 0;
	TestFalse(TEXT("A lifecycle serial reset never creates a tick presentation"),
		TCGEffectText::DidBurnStacksTick(BeforeSerialTick, AfterSerialReset));

	FTCGCardWidgetData LegacyBurnCard;
	LegacyBurnCard.BurnDamagePerTick = 4;
	LegacyBurnCard.BurnRemainingTurns = 2;
	TestEqual(TEXT("Legacy Burn summaries remain presentable"),
		TCGEffectText::GetTotalBurnDamagePerTick(LegacyBurnCard), 4);
	TestTrue(TEXT("Legacy Burn duration remains visible"),
		TCGEffectText::GetStackedBurnStatusToolTip(LegacyBurnCard).ToString().Contains(TEXT("2 turn")));
	const FString RuntimeDeathmarkHint = TCGEffectText::GetRuntimeDeathmarkStatusToolTip(1, 2).ToString();
	TestTrue(TEXT("Runtime Deathmark tooltip names the default Burn it grants"),
		RuntimeDeathmarkHint.Contains(TEXT("receive Burn")));
	TestFalse(TEXT("Runtime Deathmark tooltip omits redundant default Burn values"),
		RuntimeDeathmarkHint.Contains(TEXT("Burn (")));
	TestFalse(TEXT("Runtime Deathmark tooltip omits redundant default Burn duration"),
		RuntimeDeathmarkHint.Contains(TEXT("turn")));
	const FString StatPairHint = TCGEffectText::GetGlossaryToolTip(
		FName(TEXT("statpair")), TEXT("-1/+0")).ToString();
	TestTrue(TEXT("Stat pair hint identifies ATK value"), StatPairHint.Contains(TEXT("ATK by -1")));
	TestTrue(TEXT("Stat pair hint identifies DEF value"), StatPairHint.Contains(TEXT("DEF by +0")));
	TestEqual(TEXT("Unsigned fractions remain ordinary prose"),
		TCGEffectText::BuildRichRulesBody(TEXT("Draw 1/2 of the cards.")),
		FString(TEXT("Draw 1/2 of the cards.")));
	TestTrue(TEXT("Signed negative pairs are recognized"),
		TCGEffectText::BuildRichRulesBody(TEXT("It gets -1/+0.")).Contains(
			TEXT("<statpair value=\"-1/+0\">-1/+0</>")));

	FTCGUIEffectLine MixedCaseTimingEffect;
	MixedCaseTimingEffect.TimingText = FText::FromString(TEXT("On play"));
	MixedCaseTimingEffect.TimingStyle = ETCGUIEffectTimingStyle::OnPlay;
	MixedCaseTimingEffect.LeadText = FText::FromString(TEXT("Heal (2) another Unit."));
	const FString MixedCaseRichText = TCGEffectText::BuildRichEffectText(
		MixedCaseTimingEffect, TEXT("Light"), true).ToString();
	TestTrue(TEXT("Timing badge captions use canonical uppercase independent of authored casing"),
		MixedCaseRichText.StartsWith(TEXT("<onplay scale=\"compact\">ON PLAY</>:")));
	TestTrue(TEXT("Highlighted keyword captions use canonical uppercase text"),
		MixedCaseRichText.Contains(TEXT("<heal value=\"2\">HEAL (2)</>")));

	return true;
}

#endif
