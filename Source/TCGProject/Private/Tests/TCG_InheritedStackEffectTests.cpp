#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGInheritedStackEffectTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	struct FScopedTestGameState
	{
		~FScopedTestGameState()
		{
			TestWorld.DestroyTestWorld(true);
		}

		ATCG_GameState* Create(FAutomationTestBase& Test)
		{
			if (!TestWorld.CreateTestWorld(EWorldType::Game))
			{
				Test.AddError(TEXT("Unable to create the temporary TCG test world."));
				TestWorld.ForwardErrorMessages(&Test);
				return nullptr;
			}

			ATCG_GameState* GameState =
				TestWorld.GetTestWorld()->SpawnActor<ATCG_GameState>();
			if (!GameState)
			{
				Test.AddError(TEXT("Unable to spawn ATCG_GameState."));
			}
			return GameState;
		}

		FTestWorldWrapper TestWorld;
	};

	FTCGCardEffectRef MakeAttackEffect(
		const ETCGEffectTrigger Trigger,
		const TCHAR* EffectId,
		const int32 AttackDelta)
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::ModifyAttack;
		Step.TargetMode = ETCGEffectTargetMode::SourceCard;
		Step.Value = AttackDelta;

		FTCGCardEffectRef Effect;
		Effect.Trigger = Trigger;
		Effect.EffectId = FName(EffectId);
		Effect.Steps.Add(Step);
		return Effect;
	}

	FTCGCardEffectRef MakeKeywordEffect(
		const ETCGEffectStepType StepType,
		const TCHAR* EffectId,
		const TCHAR* RulesText)
	{
		FTCGEffectStep Step;
		Step.StepType = StepType;
		Step.TargetMode = ETCGEffectTargetMode::SourceCard;

		FTCGCardEffectRef Effect;
		Effect.Trigger = ETCGEffectTrigger::None;
		Effect.EffectId = FName(EffectId);
		Effect.RulesText = FText::FromString(RulesText);
		Effect.Steps.Add(Step);
		return Effect;
	}

	FTCGCardEffectRef MakeBattleDeathAttackMarkerEffect(
		const ETCGEffectTrigger Trigger,
		const TCHAR* EffectId,
		const int32 AttackDelta)
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::ModifyAttack;
		Step.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		Step.Value = AttackDelta;

		FTCGCardEffectRef Effect;
		Effect.Trigger = Trigger;
		Effect.EffectId = FName(EffectId);
		Effect.bUseSourceFilter = true;
		Effect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		Effect.SourceFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		Effect.SourceFilter.bRequireTopCard = false;
		Effect.Steps.Add(Step);
		return Effect;
	}

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 Cost,
		const int32 BaseAttack,
		const TArray<FTCGCardEffectRef>& Effects)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Fire;
		Definition->Cost = Cost;
		Definition->BaseAttack = BaseAttack;
		Definition->BaseDefense = 4;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddDefinitionCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			0,
			ETCGCardLocation::Board);
		return Card ? Card->CardInstanceId : FGuid();
	}

	bool StageStack(
		ATCG_GameState& GameState,
		const TArray<FGuid>& OrderedBottomToTopCardIds)
	{
		if (OrderedBottomToTopCardIds.IsEmpty())
		{
			return false;
		}

		const FGuid StackId = FGuid::NewGuid();
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		for (int32 StackIndex = 0;
			StackIndex < OrderedBottomToTopCardIds.Num();
			++StackIndex)
		{
			FTCGCardInstance* Card =
				GameState.FindCardInstance(OrderedBottomToTopCardIds[StackIndex]);
			if (!Card)
			{
				return false;
			}
			Card->Location = ETCGCardLocation::Board;
			Card->LocationIndex = StackIndex;
			Card->ZoneId = ZoneId;
			Card->StackId = StackId;
			Card->StackIndex = StackIndex;
			Card->CurrentDefense = Card->BaseDefense;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGChainedStackOnPlayInheritanceTest,
	"TCG.Effects.Inheritance.ResonateControlsChainedStackOnPlay",
	TCGInheritedStackEffectTests::TestFlags)

bool FTCGChainedStackOnPlayInheritanceTest::RunTest(const FString& Parameters)
{
	using namespace TCGInheritedStackEffectTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* CostOneDefinition = AddDefinition(
		*GameState,
		TEXT("InheritedBottomCostOne"),
		1,
		1,
		{
			MakeAttackEffect(ETCGEffectTrigger::OnPlay, TEXT("BottomOnPlay"), 1),
			MakeAttackEffect(ETCGEffectTrigger::OnDestroyed, TEXT("BottomOnDeath"), 1000),
			MakeAttackEffect(ETCGEffectTrigger::OnDestroyedByBattle, TEXT("BottomBattleOnDeath"), 1000),
			MakeKeywordEffect(ETCGEffectStepType::Resonate, TEXT("BottomResonate"), TEXT("Resonate.")),
			MakeKeywordEffect(ETCGEffectStepType::CanAttackTurnPlayed, TEXT("BottomPassive"), TEXT("PASSIVE: This Unit can attack the turn it is played."))
		});
	UTCG_CardDefinition* CostTwoDefinition = AddDefinition(
		*GameState,
		TEXT("InheritedMiddleCostTwo"),
		2,
		2,
		{ MakeAttackEffect(ETCGEffectTrigger::OnPlay, TEXT("MiddleOnPlay"), 10) });
	UTCG_CardDefinition* CostThreeDefinition = AddDefinition(
		*GameState,
		TEXT("InheritedTopCostThree"),
		3,
		3,
		{
			MakeAttackEffect(ETCGEffectTrigger::OnPlay, TEXT("TopOnPlay"), 100),
			MakeKeywordEffect(ETCGEffectStepType::Resonate, TEXT("TopResonate"), TEXT("Resonate.")),
			MakeAttackEffect(ETCGEffectTrigger::OnDestroyed, TEXT("TopOnDeath"), 2000)
		});

	const FGuid BottomId = AddDefinitionCard(*GameState, *CostOneDefinition);
	const FGuid MiddleId = AddDefinitionCard(*GameState, *CostTwoDefinition);
	const FGuid TopId = AddDefinitionCard(*GameState, *CostThreeDefinition);
	if (!BottomId.IsValid()
		|| !MiddleId.IsValid()
		|| !TopId.IsValid())
	{
		AddError(TEXT("Unable to create the three-card inheritance fixture."));
		return false;
	}

	TArray<FTCGEffectChainEntry> Chain;
	const TArray<FGuid> CostOneStack = { BottomId };
	if (!StageStack(*GameState, CostOneStack))
	{
		AddError(TEXT("Unable to stage the first overlay level."));
		return false;
	}
	TestEqual(
		TEXT("The original Cost 1 play contributes its own On Play effect once"),
		GameState->BuildStackOnPlayEffectChain(BottomId, Chain),
		1);
	TestTrue(
		TEXT("The original play is sourced by the Cost 1 card"),
		Chain.Num() == 1 && Chain[0].SourceCardInstanceId == BottomId);

	const TArray<FGuid> CostTwoStack = { BottomId, MiddleId };
	if (!StageStack(*GameState, CostTwoStack))
	{
		AddError(TEXT("Unable to stage the second overlay level."));
		return false;
	}
	TestEqual(
		TEXT("An ordinary overlay runs only the newly played top card's On Play"),
		GameState->BuildStackOnPlayEffectChain(MiddleId, Chain),
		1);
	TestTrue(
		TEXT("Resonate printed beneath the top does not grant replay permission"),
		Chain.Num() == 1
			&& Chain[0].SourceCardInstanceId == MiddleId
			&& Chain[0].EffectId == FName(TEXT("MiddleOnPlay")));

	TArray<FGuid> MiddleInheritedSourceIds;
	TArray<FTCGCardEffectRef> MiddleInheritedEffects;
	GameState->GetInheritedEffectRefsForUnit(
		MiddleId,
		MiddleInheritedSourceIds,
		MiddleInheritedEffects);
	TestTrue(
		TEXT("Ordinary overlay still inherits the lower card's non-death passive"),
		MiddleInheritedEffects.ContainsByPredicate([](const FTCGCardEffectRef& Effect)
		{
			return Effect.EffectId == FName(TEXT("BottomPassive"));
		}));
	TestFalse(
		TEXT("Essence On Death is not inherited by the active Unit"),
		MiddleInheritedEffects.ContainsByPredicate([](const FTCGCardEffectRef& Effect)
		{
			return Effect.EffectId == FName(TEXT("BottomOnDeath"))
				|| Effect.EffectId == FName(TEXT("BottomBattleOnDeath"));
		}));

	const TArray<FGuid> CostThreeStack = { BottomId, MiddleId, TopId };
	if (!StageStack(*GameState, CostThreeStack))
	{
		AddError(TEXT("Unable to stage the third overlay level."));
		return false;
	}
	TestEqual(
		TEXT("A top card with Resonate replays every On Play beneath it and its own once"),
		GameState->BuildStackOnPlayEffectChain(TopId, Chain),
		3);
	if (Chain.Num() != 3)
	{
		return false;
	}

	const TArray<FGuid> ExpectedSourceIds = { BottomId, MiddleId, TopId };
	const TArray<FName> ExpectedEffectIds = {
		TEXT("BottomOnPlay"),
		TEXT("MiddleOnPlay"),
		TEXT("TopOnPlay")
	};
	TSet<FGuid> UniqueSources;
	for (int32 EntryIndex = 0; EntryIndex < Chain.Num(); ++EntryIndex)
	{
		const FTCGEffectChainEntry& Entry = Chain[EntryIndex];
		UniqueSources.Add(Entry.SourceCardInstanceId);
		TestTrue(
			*FString::Printf(TEXT("Link %d retains its printed physical source"), EntryIndex),
			Entry.SourceCardInstanceId == ExpectedSourceIds[EntryIndex]);
		TestEqual(
			*FString::Printf(TEXT("Link %d retains its printed effect identity"), EntryIndex),
			Entry.EffectId,
			ExpectedEffectIds[EntryIndex]);
		TestTrue(
			*FString::Printf(TEXT("Link %d treats the active card as the played Unit"), EntryIndex),
			Entry.TargetCardInstanceId == TopId);
	}
	TestEqual(TEXT("No inherited On Play source is duplicated"), UniqueSources.Num(), 3);
	TestFalse(
		TEXT("Resonate never adds an inherited or top-card On Death effect to the play chain"),
		Chain.ContainsByPredicate([](const FTCGEffectChainEntry& Entry)
		{
			return Entry.Trigger == ETCGEffectTrigger::OnDestroyed
				|| Entry.Trigger == ETCGEffectTrigger::OnDestroyedByBattle;
		}));
	TestTrue(
		TEXT("The two inherited links require their Essence source to remain under the top"),
		Chain[0].bRequiresSourceInTargetStack
			&& Chain[0].bRequiresSourceUnderTarget
			&& Chain[1].bRequiresSourceInTargetStack
			&& Chain[1].bRequiresSourceUnderTarget);
	TestFalse(
		TEXT("The active card's own On Play link is not mislabeled as inherited"),
		Chain[2].bRequiresSourceInTargetStack
			|| Chain[2].bRequiresSourceUnderTarget);

	// Resolve the entries directly to isolate targeting semantics from the optional
	// simultaneous-chain ordering UI. SourceCard means the active Unit for an
	// inherited Unit effect, so all three bonuses must land on the current top.
	for (const FTCGEffectChainEntry& Entry : Chain)
	{
		TestTrue(TEXT("Each inherited On Play link is legal to activate after construction"),
			UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
		FTCGEffectChainEntry PreparedEntry = Entry;
		PreparedEntry.bActivationPreparationProcessed = true;
		TestTrue(TEXT("Each committed inherited On Play link remains legal to resolve"),
			GameState->CanResolveEffectChainEntry(PreparedEntry));
		TestTrue(TEXT("Each inherited On Play link resolves"),
			GameState->ResolveEffectChainEntry(PreparedEntry));
	}

	const FTCGCardInstance* Bottom = GameState->FindCardInstance(BottomId);
	const FTCGCardInstance* Middle = GameState->FindCardInstance(MiddleId);
	const FTCGCardInstance* Top = GameState->FindCardInstance(TopId);
	TestTrue(TEXT("All On Play modifiers resolve onto the active top only"),
		Bottom
			&& Middle
			&& Top
			&& Bottom->AttackModifier == 0
			&& Middle->AttackModifier == 0
			&& Top->AttackModifier == 111);
	TestEqual(TEXT("The active Unit receives every inherited On Play bonus once"),
		GameState->GetFinalAttack(TopId),
		114);

	TArray<FGuid> TopInheritedSourceIds;
	TArray<FTCGCardEffectRef> TopInheritedEffects;
	GameState->GetInheritedEffectRefsForUnit(
		TopId,
		TopInheritedSourceIds,
		TopInheritedEffects);
	TestTrue(
		TEXT("The active top card keeps its own On Death effect"),
		TopInheritedEffects.ContainsByPredicate([](const FTCGCardEffectRef& Effect)
		{
			return Effect.EffectId == FName(TEXT("TopOnDeath"));
		}));
	TestFalse(
		TEXT("The lower card's On Death remains excluded after a Resonate overlay"),
		TopInheritedEffects.ContainsByPredicate([](const FTCGCardEffectRef& Effect)
		{
			return Effect.EffectId == FName(TEXT("BottomOnDeath"))
				|| Effect.EffectId == FName(TEXT("BottomBattleOnDeath"));
		}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGEssenceOnDeathDoesNotFireThroughBattleTest,
	"TCG.Effects.Inheritance.EssenceOnDeathDoesNotFireThroughBattle",
	TCGInheritedStackEffectTests::TestFlags)

bool FTCGEssenceOnDeathDoesNotFireThroughBattleTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGInheritedStackEffectTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("EssenceDeathPipelineAttacker"),
		1,
		5,
		{});
	UTCG_CardDefinition* EssenceDefinition = AddDefinition(
		*GameState,
		TEXT("EssenceDeathPipelineBottom"),
		1,
		1,
		{
			MakeBattleDeathAttackMarkerEffect(
				ETCGEffectTrigger::OnDestroyed,
				TEXT("EssencePrintedOnDeath"),
				1000),
			MakeBattleDeathAttackMarkerEffect(
				ETCGEffectTrigger::OnDestroyedByBattle,
				TEXT("EssencePrintedBattleOnDeath"),
				10000)
		});
	UTCG_CardDefinition* TopDefinition = AddDefinition(
		*GameState,
		TEXT("EssenceDeathPipelineTop"),
		2,
		1,
		{
			MakeKeywordEffect(
				ETCGEffectStepType::Resonate,
				TEXT("TopResonateDoesNotGrantDeath"),
				TEXT("Resonate.")),
			MakeBattleDeathAttackMarkerEffect(
				ETCGEffectTrigger::OnDestroyed,
				TEXT("TopPrintedOnDeath"),
				100)
		});

	FTCGCardInstance* CreatedAttacker = GameState->AddCardInstanceFromDefinition(
		AttackerDefinition,
		0,
		ETCGCardLocation::Board);
	if (!CreatedAttacker)
	{
		AddError(TEXT("Unable to create the battle attacker."));
		return false;
	}
	const FGuid AttackerId = CreatedAttacker->CardInstanceId;

	FTCGCardInstance* CreatedEssence = GameState->AddCardInstanceFromDefinition(
		EssenceDefinition,
		1,
		ETCGCardLocation::Board);
	if (!CreatedEssence)
	{
		AddError(TEXT("Unable to create the Essence card."));
		return false;
	}
	const FGuid EssenceId = CreatedEssence->CardInstanceId;

	FTCGCardInstance* CreatedTop = GameState->AddCardInstanceFromDefinition(
		TopDefinition,
		1,
		ETCGCardLocation::Board);
	if (!CreatedTop)
	{
		AddError(TEXT("Unable to create the active top card."));
		return false;
	}
	const FGuid TopId = CreatedTop->CardInstanceId;

	FTCGCardInstance* Attacker = GameState->FindCardInstance(AttackerId);
	FTCGCardInstance* Essence = GameState->FindCardInstance(EssenceId);
	FTCGCardInstance* Top = GameState->FindCardInstance(TopId);
	if (!Attacker || !Essence || !Top)
	{
		AddError(TEXT("Unable to reacquire the stacked battle-death fixture."));
		return false;
	}
	const FGuid DefenderStackId = FGuid::NewGuid();
	const FName AttackerZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	const FName DefenderZoneId = ATCG_GameState::GetFieldZoneId(1, 0);

	Attacker->ZoneId = AttackerZoneId;
	Attacker->StackId = FGuid::NewGuid();
	Attacker->StackIndex = 0;
	Attacker->LocationIndex = 0;
	Attacker->CurrentDefense = Attacker->BaseDefense;

	Essence->ZoneId = DefenderZoneId;
	Essence->StackId = DefenderStackId;
	Essence->StackIndex = 0;
	Essence->LocationIndex = 0;
	Essence->CurrentDefense = Essence->BaseDefense;

	Top->ZoneId = DefenderZoneId;
	Top->StackId = DefenderStackId;
	Top->StackIndex = 1;
	Top->LocationIndex = 1;
	Top->CurrentDefense = Top->BaseDefense;

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("The real battle pipeline destroys the active stacked Unit"),
		GameState->ResolveBattleBetweenZones(AttackerZoneId, DefenderZoneId));

	const FTCGCardInstance* AttackerAfter =
		GameState->FindCardInstance(AttackerId);
	const FTCGCardInstance* EssenceAfter =
		GameState->FindCardInstance(EssenceId);
	const FTCGCardInstance* TopAfter = GameState->FindCardInstance(TopId);
	TestTrue(
		TEXT("The top and its Essence travel through stack destruction together"),
		EssenceAfter
			&& TopAfter
			&& EssenceAfter->Location == ETCGCardLocation::Graveyard
			&& TopAfter->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("Only the active top Unit's On Death marker resolves"),
		AttackerAfter
			&& AttackerAfter->Location == ETCGCardLocation::Board
			&& AttackerAfter->AttackModifier == 100);
	TestFalse(
		TEXT("Stack destruction leaves no unresolved Essence death choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStackMainPhaseActivationInheritanceTest,
	"TCG.Effects.Inheritance.MainPhaseActivatedFromEssence",
	TCGInheritedStackEffectTests::TestFlags)

bool FTCGStackMainPhaseActivationInheritanceTest::RunTest(const FString& Parameters)
{
	using namespace TCGInheritedStackEffectTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef InheritedActivation = MakeAttackEffect(
		ETCGEffectTrigger::OnMainPhaseActivated,
		TEXT("InheritedMainPhaseBoost"),
		2);
	InheritedActivation.bOncePerTurn = true;
	UTCG_CardDefinition* BottomDefinition = AddDefinition(
		*GameState,
		TEXT("ActivatedEssenceBottom"),
		1,
		1,
		{ InheritedActivation });
	UTCG_CardDefinition* TopDefinition = AddDefinition(
		*GameState,
		TEXT("ActivatedEssenceTop"),
		2,
		3,
		{});
	const FGuid BottomId = AddDefinitionCard(*GameState, *BottomDefinition);
	const FGuid TopId = AddDefinitionCard(*GameState, *TopDefinition);
	const TArray<FGuid> OrderedCardIds = { BottomId, TopId };
	if (!BottomId.IsValid()
		|| !TopId.IsValid()
		|| !StageStack(*GameState, OrderedCardIds))
	{
		AddError(TEXT("Unable to stage the manual-activation inheritance stack."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->TurnNumber = 1;
	GameState->SetCurrentTurnPlayer(0);
	TestTrue(TEXT("The active Unit can activate an effect inherited from Essence"),
		GameState->CanActivateMainPhaseCardEffect(0, TopId));
	TestTrue(TEXT("The inherited manual effect activates through the active Unit"),
		GameState->ActivateMainPhaseCardEffect(0, TopId));
	const FTCGCardInstance* Bottom = GameState->FindCardInstance(BottomId);
	const FTCGCardInstance* Top = GameState->FindCardInstance(TopId);
	TestTrue(TEXT("The inherited effect modifies only the active top card"),
		Bottom
			&& Top
			&& Bottom->AttackModifier == 0
			&& Top->AttackModifier == 2
			&& GameState->GetFinalAttack(TopId) == 5);
	TestFalse(TEXT("The same inherited once-per-turn effect cannot activate twice"),
		GameState->CanActivateMainPhaseCardEffect(0, TopId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStackInheritedActivationDetachSourceTest,
	"TCG.Effects.Inheritance.MainPhaseEssenceDetachStillTargetsTop",
	TCGInheritedStackEffectTests::TestFlags)

bool FTCGStackInheritedActivationDetachSourceTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGInheritedStackEffectTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef InheritedActivation = MakeAttackEffect(
		ETCGEffectTrigger::OnMainPhaseActivated,
		TEXT("DetachEssenceThenBoostUnit"),
		2);
	InheritedActivation.bOncePerTurn = true;

	FTCGEffectStep DetachEssenceCost;
	DetachEssenceCost.StepType = ETCGEffectStepType::DetachMaterials;
	DetachEssenceCost.TargetMode = ETCGEffectTargetMode::SourceCard;
	DetachEssenceCost.Timing = ETCGEffectStepTiming::ActivationCost;
	DetachEssenceCost.Value = 1;
	InheritedActivation.Steps.Insert(DetachEssenceCost, 0);

	UTCG_CardDefinition* BottomDefinition = AddDefinition(
		*GameState,
		TEXT("DetachingActivatedEssence"),
		1,
		1,
		{ InheritedActivation });
	UTCG_CardDefinition* TopDefinition = AddDefinition(
		*GameState,
		TEXT("DetachingActivationTop"),
		2,
		3,
		{});
	const FGuid BottomId = AddDefinitionCard(*GameState, *BottomDefinition);
	const FGuid TopId = AddDefinitionCard(*GameState, *TopDefinition);
	const TArray<FGuid> OrderedCardIds = { BottomId, TopId };
	if (!BottomId.IsValid()
		|| !TopId.IsValid()
		|| !StageStack(*GameState, OrderedCardIds))
	{
		AddError(TEXT("Unable to stage the detaching inherited-activation stack."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->TurnNumber = 1;
	GameState->SetCurrentTurnPlayer(0);
	TestTrue(TEXT("The active Unit can pay its inherited effect cost with the lower Essence"),
		GameState->CanActivateMainPhaseCardEffect(0, TopId));
	TestTrue(TEXT("The inherited effect activates after committing the Essence detach cost"),
		GameState->ActivateMainPhaseCardEffect(0, TopId));

	const FTCGCardInstance* Bottom = GameState->FindCardInstance(BottomId);
	const FTCGCardInstance* Top = GameState->FindCardInstance(TopId);
	TestTrue(TEXT("The printed physical source is detached as the activation cost"),
		Bottom
			&& Bottom->Location == ETCGCardLocation::Graveyard
			&& Bottom->AttackModifier == 0);
	TestTrue(TEXT("The later SourceCard step still resolves on the active top Unit"),
		Top
			&& Top->Location == ETCGCardLocation::Board
			&& Top->AttackModifier == 2
			&& GameState->GetFinalAttack(TopId) == 5);

	// Restaging the same physical Essence isolates the usage key from its location:
	// the inherited activation remains spent for this source/effect index this turn.
	TestTrue(TEXT("The detached physical Essence can be restaged for the usage-key check"),
		StageStack(*GameState, OrderedCardIds));
	TestFalse(TEXT("Restaging does not erase this physical effect's once-per-turn usage"),
		GameState->CanActivateMainPhaseCardEffect(0, TopId));

	GameState->TurnNumber = 2;
	TestTrue(TEXT("That same inherited effect becomes available on the next turn"),
		GameState->CanActivateMainPhaseCardEffect(0, TopId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStackPassiveAttackInheritanceTest,
	"TCG.Effects.Inheritance.PassiveAttackFromEveryEssence",
	TCGInheritedStackEffectTests::TestFlags)

bool FTCGStackPassiveAttackInheritanceTest::RunTest(const FString& Parameters)
{
	using namespace TCGInheritedStackEffectTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* BottomDefinition = AddDefinition(
		*GameState,
		TEXT("PassiveBottom"),
		1,
		1,
		{ MakeAttackEffect(ETCGEffectTrigger::None, TEXT("BottomPassive"), 2) });
	UTCG_CardDefinition* MiddleDefinition = AddDefinition(
		*GameState,
		TEXT("PassiveMiddle"),
		2,
		2,
		{ MakeAttackEffect(ETCGEffectTrigger::None, TEXT("MiddlePassive"), 3) });
	UTCG_CardDefinition* TopDefinition = AddDefinition(
		*GameState,
		TEXT("PassiveTop"),
		3,
		4,
		{});

	const FGuid BottomId = AddDefinitionCard(*GameState, *BottomDefinition);
	const FGuid MiddleId = AddDefinitionCard(*GameState, *MiddleDefinition);
	const FGuid TopId = AddDefinitionCard(*GameState, *TopDefinition);
	const TArray<FGuid> OrderedCardIds = { BottomId, MiddleId, TopId };
	if (!BottomId.IsValid()
		|| !MiddleId.IsValid()
		|| !TopId.IsValid()
		|| !StageStack(*GameState, OrderedCardIds))
	{
		AddError(TEXT("Unable to stage the passive inheritance stack."));
		return false;
	}

	TestEqual(
		TEXT("The active Unit inherits each lower card's passive ATK effect once"),
		GameState->GetFinalAttack(TopId),
		9);
	TestEqual(
		TEXT("An Essence card queried directly does not inherit effects printed above it"),
		GameState->GetFinalAttack(BottomId),
		3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
