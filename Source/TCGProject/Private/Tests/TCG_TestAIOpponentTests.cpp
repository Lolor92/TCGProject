#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "Engine/World.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGTestAIOpponentTests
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

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 Cost,
		const int32 Attack)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Fire;
		Definition->Cost = Cost;
		Definition->BaseAttack = Attack;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition* Definition,
		const int32 OwnerPlayerIndex,
		const ETCGCardLocation Location)
	{
		const FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			Location);
		return Card ? Card->CardInstanceId : FGuid();
	}

	bool PlaceAsTopUnit(
		ATCG_GameState& GameState,
		const FGuid& CardInstanceId,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance* Card = GameState.FindCardInstance(CardInstanceId);
		if (!Card)
		{
			return false;
		}

		Card->Location = ETCGCardLocation::Board;
		Card->ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card->StackId = FGuid::NewGuid();
		Card->StackIndex = 0;
		Card->LocationIndex = 0;
		return true;
	}

	bool StageStack(
		ATCG_GameState& GameState,
		const TArray<FGuid>& OrderedBottomToTopCardIds,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		if (OrderedBottomToTopCardIds.IsEmpty())
		{
			return false;
		}

		const FGuid StackId = FGuid::NewGuid();
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		for (int32 StackIndex = 0;
			StackIndex < OrderedBottomToTopCardIds.Num();
			++StackIndex)
		{
			FTCGCardInstance* Card = GameState.FindCardInstance(
				OrderedBottomToTopCardIds[StackIndex]);
			if (!Card || Card->OwnerPlayerIndex != OwnerPlayerIndex)
			{
				return false;
			}

			Card->Location = ETCGCardLocation::Board;
			Card->ZoneId = ZoneId;
			Card->StackId = StackId;
			Card->StackIndex = StackIndex;
			Card->LocationIndex = StackIndex;
			Card->CurrentDefense = Card->BaseDefense;
		}
		return true;
	}

	int32 CountCardsWithCost(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const ETCGCardLocation Location,
		const int32 Cost)
	{
		int32 Count = 0;
		for (const FTCGCardInstance& Card : GameState.MatchCards)
		{
			if (Card.OwnerPlayerIndex == PlayerIndex
				&& Card.Location == Location
				&& Card.Cost == Cost)
			{
				++Count;
			}
		}
		return Count;
	}

	void TickGameplayPresentation(UWorld& World)
	{
		// Test worlds clamp one oversized delta. Advance ordinary frames so the
		// authoritative presentation deadline and any timer-backed confirmation
		// genuinely finish before the next AI decision or state assertion.
		++GFrameCounter;
		World.Tick(LEVELTICK_All, 0.0f);
		for (int32 PresentationFrame = 0; PresentationFrame < 6; ++PresentationFrame)
		{
			++GFrameCounter;
			World.Tick(LEVELTICK_All, 0.50f);
		}
	}

	void AdvanceAetherToPersonalTurnWithoutCarry(
		ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const int32 PersonalTurn)
	{
		for (int32 Turn = 1; Turn <= PersonalTurn; ++Turn)
		{
			GameState.RefreshAetherForPlacementTurn(PlayerIndex);
			if (Turn < PersonalTurn)
			{
				GameState.SpendAether(
					PlayerIndex,
					GameState.GetCurrentAether(PlayerIndex));
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIMulliganValuesBurnMagnitudeTest,
	"TCG.TestAI.Mulligan.ValuesBurnMagnitudeAndDelay",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIMulliganValuesBurnMagnitudeTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->InitialHandSize = 2;
	GameState->RoundNumber = 1;
	GameState->TurnNumber = 1;
	GameState->OpeningDrawPhasePresentationSeconds = 0.0f;
	GameState->TestAIDecisionIntervalSeconds = 60.0f;

	UTCG_CardDefinition* HumanFiller = AddDefinition(
		*GameState, TEXT("AIBurnHumanFiller"), 1, 1);
	UTCG_CardDefinition* Replacement = AddDefinition(
		*GameState, TEXT("AIBurnReplacement"), 1, 4);
	UTCG_CardDefinition* BurnOne = AddDefinition(
		*GameState, TEXT("AIBurnOne"), 1, 0);
	UTCG_CardDefinition* BurnThree = AddDefinition(
		*GameState, TEXT("AIBurnThree"), 1, 0);
	if (!HumanFiller || !Replacement || !BurnOne || !BurnThree)
	{
		return false;
	}

	auto AddOnPlayBurn = [](UTCG_CardDefinition& Definition, const int32 DamagePerTick)
	{
		FTCGEffectStep BurnStep;
		BurnStep.StepType = ETCGEffectStepType::ApplyBurn;
		BurnStep.TargetMode = ETCGEffectTargetMode::Opponent;
		BurnStep.Value = 1;
		BurnStep.BurnDamagePerTick = DamagePerTick;

		FTCGCardEffectRef BurnEffect;
		BurnEffect.Trigger = ETCGEffectTrigger::OnPlay;
		BurnEffect.EffectId = FName(*FString::Printf(
			TEXT("TestAI_Burn%d"),
			DamagePerTick));
		BurnEffect.Steps.Add(BurnStep);
		Definition.Effects.Add(BurnEffect);
	};
	AddOnPlayBurn(*BurnOne, 1);
	AddOnPlayBurn(*BurnThree, 3);

	// Player 0 only needs a legal opening hand. Player 1's stronger replacement
	// cards are below the two Burn cards, so the latter form the staged opening.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		AddCard(*GameState, HumanFiller, 0, ETCGCardLocation::Deck);
		AddCard(*GameState, Replacement, 1, ETCGCardLocation::Deck);
	}
	const FGuid BurnOneId = AddCard(
		*GameState, BurnOne, 1, ETCGCardLocation::Deck);
	const FGuid BurnThreeId = AddCard(
		*GameState, BurnThree, 1, ETCGCardLocation::Deck);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("Opening draw reaches both mulligan choices"),
		GameState->BeginLiveRoundPlacement());
	TestTrue(TEXT("Player 1 has a pending mulligan"),
		GameState->IsMulliganPendingForPlayer(1));
	TestTrue(TEXT("The AI submits its Burn-aware mulligan"),
		GameState->RunTestAIOpponentDecisionNow());

	const TArray<FGuid> HumanCardsToReturn;
	TestTrue(TEXT("The human may keep its staged opening"),
		GameState->SubmitPendingMulliganChoice(0, HumanCardsToReturn));
	const FTCGCardInstance* WeakBurnCard = GameState->FindCardInstance(BurnOneId);
	const FTCGCardInstance* StrongBurnCard = GameState->FindCardInstance(BurnThreeId);
	TestTrue(TEXT("Burn (3) is kept despite sharing Burn (1)'s delayed duration"),
		StrongBurnCard
			&& StrongBurnCard->Location == ETCGCardLocation::Hand);
	TestTrue(TEXT("Burn (1) is exchanged for the stronger replacement pool"),
		WeakBurnCard
			&& WeakBurnCard->Location == ETCGCardLocation::Deck);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIMulliganKeepsHighestQualityRegardlessOfCostTest,
	"TCG.TestAI.Mulligan.KeepsHighestQualityRegardlessOfCost",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIMulliganKeepsHighestQualityRegardlessOfCostTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->InitialHandSize = 5;
	GameState->RoundNumber = 1;
	GameState->TurnNumber = 1;
	GameState->OpeningDrawPhasePresentationSeconds = 0.0f;
	GameState->TestAIDecisionIntervalSeconds = 60.0f;

	UTCG_CardDefinition* HighQualityCostThree = AddDefinition(
		*GameState, TEXT("AIHighQualityCostThree"), 3, 10);
	UTCG_CardDefinition* LowQualityCostZero = AddDefinition(
		*GameState, TEXT("AILowQualityCostZero"), 0, 0);
	UTCG_CardDefinition* ReplacementCostTwo = AddDefinition(
		*GameState, TEXT("AIReplacementCostTwo"), 2, 5);
	if (!HighQualityCostThree || !LowQualityCostZero || !ReplacementCostTwo)
	{
		return false;
	}

	// Player 0 only needs a legal five-card opening snapshot for the paired
	// mulligan transaction. Player 1's five medium-quality reserves are added
	// below its five opening cards, because the highest deck LocationIndex is
	// drawn first.
	for (int32 Index = 0; Index < 5; ++Index)
	{
		AddCard(*GameState, ReplacementCostTwo, 0, ETCGCardLocation::Deck);
		AddCard(*GameState, ReplacementCostTwo, 1, ETCGCardLocation::Deck);
	}

	TArray<FGuid> OpeningLowQualityIds;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		OpeningLowQualityIds.Add(AddCard(
			*GameState,
			LowQualityCostZero,
			1,
			ETCGCardLocation::Deck));
	}
	const FGuid OpeningHighQualityId = AddCard(
		*GameState,
		HighQualityCostThree,
		1,
		ETCGCardLocation::Deck);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("Opening draw reaches both mulligan choices"),
		GameState->BeginLiveRoundPlacement());
	TestTrue(TEXT("Player 1 has a pending mulligan"),
		GameState->IsMulliganPendingForPlayer(1));
	TestEqual(TEXT("The staged AI opening contains one high-quality Cost 3"),
		CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 3), 1);
	TestEqual(TEXT("The staged AI opening contains four low-quality Cost 0 cards"),
		CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 0), 4);

	TestTrue(TEXT("The AI submits its mulligan decision"),
		GameState->RunTestAIOpponentDecisionNow());
	TestFalse(TEXT("The AI mulligan is locked after one decision"),
		GameState->IsMulliganPendingForPlayer(1));
	TestTrue(TEXT("The AI completion bit is recorded privately"),
		(GameState->MulliganCompletedPlayerMask & (1u << 1)) != 0);
	const TArray<FGuid> HumanCardsToReturn;
	TestTrue(TEXT("The human may keep its staged opening"),
		GameState->SubmitPendingMulliganChoice(0, HumanCardsToReturn));

	const FTCGCardInstance* KeptHighQualityCard =
		GameState->FindCardInstance(OpeningHighQualityId);
	TestTrue(TEXT("The AI keeps the strongest opening card even though it is Cost 3"),
		KeptHighQualityCard
			&& KeptHighQualityCard->Location == ETCGCardLocation::Hand);
	for (const FGuid& LowQualityId : OpeningLowQualityIds)
	{
		const FTCGCardInstance* LowQualityCard =
			GameState->FindCardInstance(LowQualityId);
		TestTrue(TEXT("A lower-quality Cost 0 opening card is returned"),
			LowQualityCard
				&& LowQualityCard->Location == ETCGCardLocation::Deck);
	}
	TestEqual(TEXT("Four medium-quality Cost 2 replacements enter the AI hand"),
		CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 2), 4);
	TestEqual(TEXT("The completed mulligan still leaves exactly five cards in hand"),
		CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 0)
			+ CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 1)
			+ CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 2)
			+ CountCardsWithCost(*GameState, 1, ETCGCardLocation::Hand, 3),
		5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIPlacementCountersMirroredThreatTest,
	"TCG.TestAI.Placement.CountersMirroredThreat",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIPlacementCountersMirroredThreatTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* HumanThreat = AddDefinition(
		*GameState, TEXT("HumanLaneThreat"), 0, 3);
	UTCG_CardDefinition* StrongCounter = AddDefinition(
		*GameState, TEXT("AIStrongCounter"), 0, 4);
	UTCG_CardDefinition* WeakAlternative = AddDefinition(
		*GameState, TEXT("AIWeakAlternative"), 0, 1);
	if (!HumanThreat || !StrongCounter || !WeakAlternative)
	{
		return false;
	}

	const FGuid ThreatId = AddCard(
		*GameState, HumanThreat, 0, ETCGCardLocation::Board);
	const FGuid StrongCounterId = AddCard(
		*GameState, StrongCounter, 1, ETCGCardLocation::Hand);
	const FGuid WeakAlternativeId = AddCard(
		*GameState, WeakAlternative, 1, ETCGCardLocation::Hand);
	if (!ThreatId.IsValid() || !StrongCounterId.IsValid()
		|| !WeakAlternativeId.IsValid()
		|| !PlaceAsTopUnit(*GameState, ThreatId, 0, 0))
	{
		AddError(TEXT("Unable to stage the mirrored-lane placement fixture."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI owns the staged placement step"),
		GameState->CanPlayerActInPlacementStep(1));

	TestTrue(TEXT("The AI makes one legal placement"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* PlayedCounter =
		GameState->FindCardInstance(StrongCounterId);
	const FTCGCardInstance* UnplayedAlternative =
		GameState->FindCardInstance(WeakAlternativeId);
	TestTrue(TEXT("The stronger counter is played"),
		PlayedCounter && PlayedCounter->Location == ETCGCardLocation::Board);
	TestEqual(TEXT("The counter occupies the lane mirrored to Player 0 Lane 1"),
		PlayedCounter ? PlayedCounter->ZoneId : NAME_None,
		ATCG_GameState::GetFieldZoneId(
			1,
			ATCG_GameState::GetOpposingFieldZoneIndex(0)));
	TestTrue(TEXT("The weaker alternative remains in hand"),
		UnplayedAlternative
			&& UnplayedAlternative->Location == ETCGCardLocation::Hand);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIDiscardChoiceDrainsTest,
	"TCG.TestAI.Choices.DiscardsLowestValueCard",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIDiscardChoiceDrainsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* HighValueEngine = AddDefinition(
		*GameState, TEXT("AIHighValueEngine"), 3, 4);
	UTCG_CardDefinition* ExpendableFiller = AddDefinition(
		*GameState, TEXT("AIExpendableFiller"), 0, 0);
	if (!HighValueEngine || !ExpendableFiller)
	{
		return false;
	}

	const FGuid EngineId = AddCard(
		*GameState, HighValueEngine, 1, ETCGCardLocation::Hand);
	const FGuid FillerId = AddCard(
		*GameState, ExpendableFiller, 1, ETCGCardLocation::Hand);
	if (!EngineId.IsValid() || !FillerId.IsValid())
	{
		return false;
	}

	FTCGEffectChainEntry ChoiceContext;
	ChoiceContext.SourceCardInstanceId = EngineId;
	ChoiceContext.SourceCardDefinitionId = HighValueEngine->CardDefinitionId;
	ChoiceContext.ControllerPlayerIndex = 1;
	ChoiceContext.EffectId = TEXT("TestAI_DiscardCost");
	TestTrue(TEXT("The representative AI-owned discard choice opens"),
		GameState->BeginPendingDiscardChoice(1, 1, ChoiceContext));

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI drains the pending discard choice in one decision"),
		GameState->RunTestAIOpponentDecisionNow());
	TestFalse(TEXT("No discard choice remains pending"),
		GameState->HasPendingDiscardChoice());
	const FTCGCardInstance* Engine = GameState->FindCardInstance(EngineId);
	const FTCGCardInstance* Filler = GameState->FindCardInstance(FillerId);
	TestTrue(TEXT("The higher-quality Cost 3 engine is preserved"),
		Engine && Engine->Location == ETCGCardLocation::Hand);
	TestTrue(TEXT("The lower-quality Cost 0 filler pays the discard"),
		Filler && Filler->Location == ETCGCardLocation::Graveyard);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIUsesLegalOverlayPlacementTest,
	"TCG.TestAI.Placement.UsesLegalOverlay",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIUsesLegalOverlayPlacementTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* BaseDefinition = AddDefinition(
		*GameState, TEXT("AIOverlayCostOneBase"), 1, 2);
	UTCG_CardDefinition* StrongHighCostDefinition = AddDefinition(
		*GameState, TEXT("AIStrongCostTwoOverlay"), 2, 20);
	UTCG_CardDefinition* WeakAlternativeDefinition = AddDefinition(
		*GameState, TEXT("AIWeakCostOneAlternative"), 1, 1);
	UTCG_CardDefinition* EqualCostBlockerDefinition = AddDefinition(
		*GameState, TEXT("AIEqualCostOverlayBlocker"), 2, 1);
	if (!BaseDefinition || !StrongHighCostDefinition || !WeakAlternativeDefinition
		|| !EqualCostBlockerDefinition)
	{
		return false;
	}

	const FGuid BaseId = AddCard(
		*GameState, BaseDefinition, 1, ETCGCardLocation::Board);
	const FGuid StrongHighCostId = AddCard(
		*GameState, StrongHighCostDefinition, 1, ETCGCardLocation::Hand);
	const FGuid WeakAlternativeId = AddCard(
		*GameState, WeakAlternativeDefinition, 1, ETCGCardLocation::Hand);
	if (!BaseId.IsValid() || !StrongHighCostId.IsValid() || !WeakAlternativeId.IsValid()
		|| !PlaceAsTopUnit(*GameState, BaseId, 1, 0))
	{
		return false;
	}

	const FName OccupiedZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
	const FName EmptyZoneId = ATCG_GameState::GetFieldZoneId(1, 1);
	const FGuid BaseStackId = GameState->FindCardInstance(BaseId)->StackId;
	GameState->RoundNumber = 1;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 1, 2);
	TestTrue(TEXT("The higher-Cost same-element card can use the occupied zone"),
		GameState->CanPlayerPlayCardToZone(1, StrongHighCostId, OccupiedZoneId));
	TestTrue(TEXT("The same Cost 2 card is legal in an empty zone"),
		GameState->CanPlayerPlayCardToZone(1, StrongHighCostId, EmptyZoneId));

	// Fill every other field with an equal-Cost Unit. The Cost 2 candidate cannot
	// normally overlay any of those Units, leaving the Cost 1 base as the only
	// legal destination and proving that the AI can select an occupied zone.
	for (int32 FieldIndex = 1;
		FieldIndex < ATCG_GameState::FieldZoneCount;
		++FieldIndex)
	{
		const FGuid BlockerId = AddCard(
			*GameState,
			EqualCostBlockerDefinition,
			1,
			ETCGCardLocation::Board);
		if (!BlockerId.IsValid()
			|| !PlaceAsTopUnit(*GameState, BlockerId, 1, FieldIndex))
		{
			AddError(FString::Printf(
				TEXT("Unable to stage equal-Cost blocker in field %d."),
				FieldIndex));
			return false;
		}
	}

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI finds and makes a legal placement"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* StrongHighCostCard =
		GameState->FindCardInstance(StrongHighCostId);
	const FTCGCardInstance* WeakAlternativeCard =
		GameState->FindCardInstance(WeakAlternativeId);
	const FTCGCardInstance* BaseCard = GameState->FindCardInstance(BaseId);
	const FTCGCardInstance* BaseTop = GameState->FindTopCardInStack(BaseStackId);
	TestTrue(TEXT("The AI chooses the stronger Cost 2 card as an overlay"),
		StrongHighCostCard
			&& StrongHighCostCard->Location == ETCGCardLocation::Board
			&& StrongHighCostCard->ZoneId == OccupiedZoneId
			&& StrongHighCostCard->StackId.IsValid()
			&& StrongHighCostCard->StackId == BaseStackId
			&& StrongHighCostCard->StackIndex == 1);
	TestTrue(TEXT("The equal-Cost alternative remains in hand"),
		WeakAlternativeCard
			&& WeakAlternativeCard->Location == ETCGCardLocation::Hand);
	TestTrue(TEXT("The original Unit remains directly underneath the new active card"),
		BaseCard
			&& BaseTop
			&& BaseCard->StackId == BaseStackId
			&& BaseCard->StackIndex == 0
			&& BaseTop->CardInstanceId == StrongHighCostId
			&& GameState->GetCardsUnderneathCount(StrongHighCostId) == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIPrefersHigherDefenseUnitTest,
	"TCG.TestAI.Placement.PrefersHigherDefenseUnit",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIPrefersHigherDefenseUnitTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* LowDefenseDefinition = AddDefinition(
		*GameState, TEXT("AALowDefenseUnit"), 1, 2);
	UTCG_CardDefinition* HighDefenseDefinition = AddDefinition(
		*GameState, TEXT("ZZHighDefenseUnit"), 1, 2);
	if (!LowDefenseDefinition || !HighDefenseDefinition)
	{
		return false;
	}
	LowDefenseDefinition->BaseDefense = 1;
	HighDefenseDefinition->BaseDefense = 6;

	const FGuid LowDefenseId = AddCard(
		*GameState, LowDefenseDefinition, 1, ETCGCardLocation::Hand);
	const FGuid HighDefenseId = AddCard(
		*GameState, HighDefenseDefinition, 1, ETCGCardLocation::Hand);
	if (!LowDefenseId.IsValid() || !HighDefenseId.IsValid())
	{
		return false;
	}

	GameState->RoundNumber = 1;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	GameState->RefreshAetherForPlacementTurn(1);
	GameState->EnableTestAIOpponent(1);

	TestTrue(TEXT("The AI makes a placement between otherwise comparable Units"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* LowDefenseCard =
		GameState->FindCardInstance(LowDefenseId);
	const FTCGCardInstance* HighDefenseCard =
		GameState->FindCardInstance(HighDefenseId);
	TestTrue(TEXT("The higher-DEF Unit is played"),
		HighDefenseCard
			&& HighDefenseCard->Location == ETCGCardLocation::Board);
	TestTrue(TEXT("The lower-DEF tie-break trap remains in hand"),
		LowDefenseCard
			&& LowDefenseCard->Location == ETCGCardLocation::Hand);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIPrefersAetherEfficientOverlayTest,
	"TCG.TestAI.Placement.PrefersAetherEfficientOverlay",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIPrefersAetherEfficientOverlayTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* BaseDefinition = AddDefinition(
		*GameState, TEXT("AIEfficientOverlayBase"), 2, 1);
	UTCG_CardDefinition* UpgradeDefinition = AddDefinition(
		*GameState, TEXT("AIEfficientOverlayUpgrade"), 3, 4);
	UTCG_CardDefinition* FollowUpDefinition = AddDefinition(
		*GameState, TEXT("AIEfficientOverlayFollowUp"), 2, 0);
	if (!BaseDefinition || !UpgradeDefinition || !FollowUpDefinition)
	{
		return false;
	}
	BaseDefinition->BaseDefense = 4;
	UpgradeDefinition->BaseDefense = 5;
	FollowUpDefinition->BaseDefense = 2;

	const FGuid BaseId = AddCard(
		*GameState, BaseDefinition, 1, ETCGCardLocation::Board);
	const FGuid UpgradeId = AddCard(
		*GameState, UpgradeDefinition, 1, ETCGCardLocation::Hand);
	const FGuid FollowUpId = AddCard(
		*GameState, FollowUpDefinition, 1, ETCGCardLocation::Hand);
	if (!BaseId.IsValid()
		|| !UpgradeId.IsValid()
		|| !FollowUpId.IsValid()
		|| !PlaceAsTopUnit(*GameState, BaseId, 1, 0))
	{
		AddError(TEXT("Unable to stage the Aether-efficient overlay fixture."));
		return false;
	}

	GameState->RoundNumber = 3;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 1, 3);
	const FName OccupiedZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
	const FName EmptyZoneId = ATCG_GameState::GetFieldZoneId(1, 1);
	TestTrue(TEXT("The Cost 3 upgrade can be paid in full to an empty lane"),
		GameState->CanPlayerPlayCardToZone(1, UpgradeId, EmptyZoneId));
	TestTrue(TEXT("The same upgrade can use the Cost 2 Unit as two Aether of overlay value"),
		GameState->CanPlayerPlayCardToZone(1, UpgradeId, OccupiedZoneId));

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI commits its Aether-efficient placement"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* Upgrade = GameState->FindCardInstance(UpgradeId);
	const FTCGCardInstance* FollowUp = GameState->FindCardInstance(FollowUpId);
	TestTrue(TEXT("The AI overlays instead of consuming the follow-up's Aether in an empty lane"),
		Upgrade
			&& Upgrade->Location == ETCGCardLocation::Board
			&& Upgrade->ZoneId == OccupiedZoneId
			&& Upgrade->StackIndex == 1);
	TestTrue(TEXT("The planned Cost 2 follow-up remains in hand"),
		FollowUp && FollowUp->Location == ETCGCardLocation::Hand);
	TestEqual(TEXT("The discounted overlay spends only one Aether"),
		GameState->GetCurrentAether(1), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIExpandsBoardWhenOverlaySavingsCannotBeSpentTest,
	"TCG.TestAI.Placement.ExpandsBoardWhenOverlaySavingsCannotBeSpent",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIExpandsBoardWhenOverlaySavingsCannotBeSpentTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* BaseDefinition = AddDefinition(
		*GameState, TEXT("AIUnusedOverlayBase"), 2, 1);
	UTCG_CardDefinition* SecondUnitDefinition = AddDefinition(
		*GameState, TEXT("AIUnusedOverlaySecondUnit"), 2, 1);
	UTCG_CardDefinition* UpgradeDefinition = AddDefinition(
		*GameState, TEXT("AIUnusedOverlayUpgrade"), 3, 4);
	if (!BaseDefinition || !SecondUnitDefinition || !UpgradeDefinition)
	{
		return false;
	}
	BaseDefinition->BaseDefense = 4;
	SecondUnitDefinition->BaseDefense = 4;
	UpgradeDefinition->BaseDefense = 5;

	const FGuid BaseId = AddCard(
		*GameState, BaseDefinition, 1, ETCGCardLocation::Board);
	const FGuid SecondUnitId = AddCard(
		*GameState, SecondUnitDefinition, 1, ETCGCardLocation::Board);
	const FGuid UpgradeId = AddCard(
		*GameState, UpgradeDefinition, 1, ETCGCardLocation::Hand);
	if (!BaseId.IsValid()
		|| !SecondUnitId.IsValid()
		|| !UpgradeId.IsValid()
		|| !PlaceAsTopUnit(*GameState, BaseId, 1, 0)
		|| !PlaceAsTopUnit(*GameState, SecondUnitId, 1, 2))
	{
		AddError(TEXT("Unable to stage the unused-overlay-savings fixture."));
		return false;
	}

	GameState->RoundNumber = 3;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 1, 3);
	TestEqual(TEXT("The AI starts with exactly enough Aether for the upgrade"),
		GameState->GetCurrentAether(1), 3);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI makes its only hand placement"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* Upgrade = GameState->FindCardInstance(UpgradeId);
	const FTCGCardInstance* Base = GameState->FindCardInstance(BaseId);
	const FTCGCardInstance* SecondUnit = GameState->FindCardInstance(SecondUnitId);
	TestTrue(TEXT("With no follow-up, the upgrade expands into an empty lane"),
		Upgrade
			&& Upgrade->Location == ETCGCardLocation::Board
			&& Upgrade->StackIndex == 0
			&& Upgrade->ZoneId != ATCG_GameState::GetFieldZoneId(1, 0)
			&& Upgrade->ZoneId != ATCG_GameState::GetFieldZoneId(1, 2));
	TestTrue(TEXT("Neither existing Unit is consumed as needless overlay material"),
		Base && Base->StackIndex == 0
			&& SecondUnit && SecondUnit->StackIndex == 0);
	TestEqual(TEXT("The useful full-price play spends all three Aether"),
		GameState->GetCurrentAether(1), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAISequencesBurnBeforeDiscountPayoffTest,
	"TCG.TestAI.Placement.SequencesBurnBeforeDiscountPayoff",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAISequencesBurnBeforeDiscountPayoffTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* EnemyDefinition = AddDefinition(
		*GameState, TEXT("AIBurnComboEnemy"), 1, 2);
	UTCG_CardDefinition* BurnStarterDefinition = AddDefinition(
		*GameState, TEXT("AIBurnComboStarter"), 1, 1);
	UTCG_CardDefinition* DiscountPayoffDefinition = AddDefinition(
		*GameState, TEXT("AIBurnDiscountPayoff"), 3, 3);
	if (!EnemyDefinition || !BurnStarterDefinition || !DiscountPayoffDefinition)
	{
		return false;
	}
	EnemyDefinition->BaseDefense = 4;
	BurnStarterDefinition->BaseDefense = 2;
	DiscountPayoffDefinition->BaseDefense = 8;

	FTCGEffectStep SelectEnemy;
	SelectEnemy.StepType = ETCGEffectStepType::SelectTarget;
	SelectEnemy.TargetMode = ETCGEffectTargetMode::Opponent;
	SelectEnemy.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectEnemy.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectEnemy.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	SelectEnemy.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectEnemy.TargetFilter.bRequireTopCard = true;

	FTCGEffectStep BurnEnemy;
	BurnEnemy.StepType = ETCGEffectStepType::ApplyBurn;
	BurnEnemy.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BurnEnemy.SelectedTargetStepIndex = 0;
	BurnEnemy.Value = 2;
	BurnEnemy.BurnDamagePerTick = 1;
	BurnEnemy.bRequiresPreviousStepSuccess = true;
	FTCGCardEffectRef BurnOnPlay;
	BurnOnPlay.Trigger = ETCGEffectTrigger::OnPlay;
	BurnOnPlay.EffectId = TEXT("TestAI_BurnComboStarter");
	BurnOnPlay.Steps = { SelectEnemy, BurnEnemy };
	BurnStarterDefinition->Effects.Add(BurnOnPlay);

	FTCGEffectStep BurningEnemyDiscount;
	BurningEnemyDiscount.StepType = ETCGEffectStepType::CostReducedPerBurningEnemyUnit;
	BurningEnemyDiscount.TargetMode = ETCGEffectTargetMode::SourceCard;
	BurningEnemyDiscount.Value = 1;
	FTCGCardEffectRef DiscountPassive;
	DiscountPassive.Trigger = ETCGEffectTrigger::None;
	DiscountPassive.EffectId = TEXT("TestAI_BurningEnemyCostReduction");
	DiscountPassive.Steps.Add(BurningEnemyDiscount);
	DiscountPayoffDefinition->Effects.Add(DiscountPassive);

	const FGuid EnemyId = AddCard(
		*GameState, EnemyDefinition, 0, ETCGCardLocation::Board);
	const FGuid BurnStarterId = AddCard(
		*GameState, BurnStarterDefinition, 1, ETCGCardLocation::Hand);
	const FGuid DiscountPayoffId = AddCard(
		*GameState, DiscountPayoffDefinition, 1, ETCGCardLocation::Hand);
	if (!EnemyId.IsValid()
		|| !BurnStarterId.IsValid()
		|| !DiscountPayoffId.IsValid()
		|| !PlaceAsTopUnit(*GameState, EnemyId, 0, 1))
	{
		AddError(TEXT("Unable to stage the Burn sequencing fixture."));
		return false;
	}

	GameState->RoundNumber = 3;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 1, 3);
	TestEqual(TEXT("The payoff initially consumes all available Aether"),
		GameState->GetEffectiveCardPlayCost(DiscountPayoffId), 3);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI starts the two-card Burn line"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* BurnStarter = GameState->FindCardInstance(BurnStarterId);
	const FTCGCardInstance* DiscountPayoff = GameState->FindCardInstance(DiscountPayoffId);
	const FTCGCardInstance* Enemy = GameState->FindCardInstance(EnemyId);
	TestTrue(TEXT("The AI plays the Burn starter before the standalone Cost 3 payoff"),
		BurnStarter && BurnStarter->Location == ETCGCardLocation::Board);
	TestTrue(TEXT("The payoff remains ready in hand for the follow-up"),
		DiscountPayoff && DiscountPayoff->Location == ETCGCardLocation::Hand);
	TestTrue(TEXT("The starter establishes the Burning-enemy combo condition"),
		Enemy && Enemy->BurnRemainingTurns > 0);
	TestEqual(TEXT("Burn discounts the payoff into the two remaining Aether"),
		GameState->GetEffectiveCardPlayCost(DiscountPayoffId), 2);
	TestEqual(TEXT("The starter leaves exactly two Aether for that payoff"),
		GameState->GetCurrentAether(1), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAISequencesMultiBurnBeforeDeepDiscountPayoffTest,
	"TCG.TestAI.Placement.SequencesMultiBurnBeforeDeepDiscountPayoff",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAISequencesMultiBurnBeforeDeepDiscountPayoffTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* EnemyDefinition = AddDefinition(
		*GameState, TEXT("AIMultiBurnEnemy"), 1, 1);
	UTCG_CardDefinition* MultiBurnStarterDefinition = AddDefinition(
		*GameState, TEXT("AIMultiBurnStarter"), 3, 1);
	UTCG_CardDefinition* DeepDiscountPayoffDefinition = AddDefinition(
		*GameState, TEXT("AIDeepBurnDiscountPayoff"), 5, 3);
	if (!EnemyDefinition || !MultiBurnStarterDefinition
		|| !DeepDiscountPayoffDefinition)
	{
		return false;
	}
	EnemyDefinition->BaseDefense = 3;
	MultiBurnStarterDefinition->BaseDefense = 3;
	DeepDiscountPayoffDefinition->BaseDefense = 6;

	FTCGEffectStep SelectThreeEnemies;
	SelectThreeEnemies.StepType = ETCGEffectStepType::SelectTarget;
	SelectThreeEnemies.TargetMode = ETCGEffectTargetMode::Opponent;
	SelectThreeEnemies.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectThreeEnemies.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectThreeEnemies.Value = 3;
	SelectThreeEnemies.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	SelectThreeEnemies.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectThreeEnemies.TargetFilter.bRequireTopCard = true;

	FTCGEffectStep BurnThreeEnemies;
	BurnThreeEnemies.StepType = ETCGEffectStepType::ApplyBurn;
	BurnThreeEnemies.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BurnThreeEnemies.SelectedTargetStepIndex = 0;
	BurnThreeEnemies.Value = 2;
	BurnThreeEnemies.BurnDamagePerTick = 1;
	BurnThreeEnemies.bRequiresPreviousStepSuccess = true;

	FTCGCardEffectRef MultiBurnOnPlay;
	MultiBurnOnPlay.Trigger = ETCGEffectTrigger::OnPlay;
	MultiBurnOnPlay.EffectId = TEXT("TestAI_MultiBurnStarter");
	MultiBurnOnPlay.Steps = { SelectThreeEnemies, BurnThreeEnemies };
	MultiBurnStarterDefinition->Effects.Add(MultiBurnOnPlay);

	FTCGEffectStep BurningEnemyDiscount;
	BurningEnemyDiscount.StepType =
		ETCGEffectStepType::CostReducedPerBurningEnemyUnit;
	BurningEnemyDiscount.TargetMode = ETCGEffectTargetMode::SourceCard;
	BurningEnemyDiscount.Value = 1;
	FTCGCardEffectRef DiscountPassive;
	DiscountPassive.Trigger = ETCGEffectTrigger::None;
	DiscountPassive.EffectId = TEXT("TestAI_DeepBurningEnemyCostReduction");
	DiscountPassive.Steps.Add(BurningEnemyDiscount);
	DeepDiscountPayoffDefinition->Effects.Add(DiscountPassive);

	for (int32 FieldIndex = 0; FieldIndex < 3; ++FieldIndex)
	{
		const FGuid EnemyId = AddCard(
			*GameState, EnemyDefinition, 0, ETCGCardLocation::Board);
		if (!EnemyId.IsValid()
			|| !PlaceAsTopUnit(*GameState, EnemyId, 0, FieldIndex))
		{
			AddError(TEXT("Unable to stage a multi-Burn enemy Unit."));
			return false;
		}
	}
	const FGuid MultiBurnStarterId = AddCard(
		*GameState,
		MultiBurnStarterDefinition,
		1,
		ETCGCardLocation::Hand);
	const FGuid DeepDiscountPayoffId = AddCard(
		*GameState,
		DeepDiscountPayoffDefinition,
		1,
		ETCGCardLocation::Hand);
	if (!MultiBurnStarterId.IsValid() || !DeepDiscountPayoffId.IsValid())
	{
		return false;
	}

	GameState->RoundNumber = 3;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	AdvanceAetherToPersonalTurnWithoutCarry(*GameState, 1, 3);
	TestTrue(TEXT("Temporary surplus Aether is available for the two-card line"),
		GameState->GainAether(1, 2));
	TestEqual(TEXT("The deep payoff initially costs all five available Aether"),
		GameState->GetEffectiveCardPlayCost(DeepDiscountPayoffId), 5);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI recognizes and starts the three-Burn discount line"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* MultiBurnStarter =
		GameState->FindCardInstance(MultiBurnStarterId);
	const FTCGCardInstance* DeepDiscountPayoff =
		GameState->FindCardInstance(DeepDiscountPayoffId);
	TestTrue(TEXT("The multi-Burn starter is played before the Cost 5 payoff"),
		MultiBurnStarter
			&& MultiBurnStarter->Location == ETCGCardLocation::Board);
	TestTrue(TEXT("The deep-discount payoff remains ready for the next AI decision"),
		DeepDiscountPayoff
			&& DeepDiscountPayoff->Location == ETCGCardLocation::Hand);

	UWorld* World = Fixture.TestWorld.GetTestWorld();
	if (!World)
	{
		return false;
	}
	TickGameplayPresentation(*World);
	TestEqual(TEXT("All three forced targets become Burning"),
		GameState->CountBurningUnitsControlledBy(0), 3);
	TestEqual(TEXT("Three Burns reduce the Cost 5 payoff to the two remaining Aether"),
		GameState->GetEffectiveCardPlayCost(DeepDiscountPayoffId), 2);
	TestEqual(TEXT("The starter leaves exactly two Aether for the payoff"),
		GameState->GetCurrentAether(1), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIActivatesInheritedMainPhaseEffectTest,
	"TCG.TestAI.MainPhase.ActivatesInheritedEssenceEffect",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIActivatesInheritedMainPhaseEffectTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGEffectStep BoostActiveUnit;
	BoostActiveUnit.StepType = ETCGEffectStepType::ModifyAttack;
	BoostActiveUnit.TargetMode = ETCGEffectTargetMode::SourceCard;
	BoostActiveUnit.Value = 2;

	FTCGCardEffectRef InheritedActivation;
	InheritedActivation.Trigger = ETCGEffectTrigger::OnMainPhaseActivated;
	InheritedActivation.EffectId = TEXT("TestAI_InheritedMainPhaseBoost");
	InheritedActivation.Steps.Add(BoostActiveUnit);

	UTCG_CardDefinition* EssenceDefinition = AddDefinition(
		*GameState, TEXT("AIActivatedEssence"), 1, 1);
	UTCG_CardDefinition* ActiveTopDefinition = AddDefinition(
		*GameState, TEXT("AIActivatedStackTop"), 2, 3);
	if (!EssenceDefinition || !ActiveTopDefinition)
	{
		return false;
	}
	EssenceDefinition->BaseDefense = 4;
	EssenceDefinition->Effects.Add(InheritedActivation);
	ActiveTopDefinition->BaseDefense = 4;

	const FGuid EssenceId = AddCard(
		*GameState, EssenceDefinition, 1, ETCGCardLocation::Board);
	const FGuid ActiveTopId = AddCard(
		*GameState, ActiveTopDefinition, 1, ETCGCardLocation::Board);
	const TArray<FGuid> StackCardIds = { EssenceId, ActiveTopId };
	if (!EssenceId.IsValid()
		|| !ActiveTopId.IsValid()
		|| !StageStack(*GameState, StackCardIds, 1, 0))
	{
		AddError(TEXT("Unable to stage the inherited AI activation fixture."));
		return false;
	}

	GameState->TurnNumber = 1;
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The inherited main-phase effect is legal on the active top"),
		GameState->CanActivateMainPhaseCardEffect(1, ActiveTopId));

	TestTrue(TEXT("The AI chooses the inherited main-phase activation"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* Essence = GameState->FindCardInstance(EssenceId);
	const FTCGCardInstance* ActiveTop = GameState->FindCardInstance(ActiveTopId);
	TestTrue(TEXT("The physical Essence is not mistaken for the active Unit target"),
		Essence
			&& Essence->Location == ETCGCardLocation::Board
			&& Essence->AttackModifier == 0);
	TestTrue(TEXT("The inherited effect treats the active top as the Unit target"),
		ActiveTop
			&& ActiveTop->Location == ETCGCardLocation::Board
			&& ActiveTop->AttackModifier == 2
			&& GameState->GetFinalAttack(ActiveTopId) == 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIWaitsForPresentationBarrierTest,
	"TCG.TestAI.Presentation.WaitsForQueuedGameplayAnimations",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIWaitsForPresentationBarrierTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* AIPlayDefinition = AddDefinition(
		*GameState, TEXT("AIPresentationBarrierPlay"), 0, 2);
	if (!AIPlayDefinition)
	{
		return false;
	}
	AIPlayDefinition->BaseDefense = 2;

	const FGuid AIPlayId = AddCard(
		*GameState, AIPlayDefinition, 1, ETCGCardLocation::Deck);
	if (!AIPlayId.IsValid())
	{
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 1;
	GameState->SetCurrentTurnPlayer(1);
	GameState->EnableTestAIOpponent(1);

	// Effect draws use the same additive authority deadline as card flights,
	// effect activations, status impacts, and recoveries.
	TestTrue(TEXT("An effect draw starts a real gameplay presentation hold"),
		GameState->DrawCard(1, ETCGDrawPresentationReason::Effect));

	TestFalse(TEXT("The AI cannot act while queued gameplay animations remain"),
		GameState->RunTestAIOpponentDecisionNow());
	TestTrue(TEXT("The playable card remains in hand during its draw cue"),
		GameState->FindCardInstance(AIPlayId)
			&& GameState->FindCardInstance(AIPlayId)->Location
				== ETCGCardLocation::Hand);

	UWorld* World = Fixture.TestWorld.GetTestWorld();
	if (!World)
	{
		return false;
	}
	++GFrameCounter;
	World->Tick(LEVELTICK_All, 0.0f);
	// Test worlds clamp one oversized delta, so advance ordinary frames until the
	// complete draw/presentation deadline has genuinely elapsed.
	for (int32 PresentationFrame = 0; PresentationFrame < 6; ++PresentationFrame)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.50f);
	}
	TestTrue(TEXT("The AI may act after the complete presentation queue elapses"),
		GameState->RunTestAIOpponentDecisionNow());
	const FTCGCardInstance* PlayedCard = GameState->FindCardInstance(AIPlayId);
	TestTrue(TEXT("The deferred AI action then commits normally"),
		PlayedCard && PlayedCard->Location == ETCGCardLocation::Board);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIAutoResolvesForcedMartyrOnDeathAfterBattleTest,
	"TCG.TestAI.Presentation.AutoResolvesForcedMartyrOnDeathAfterBattle",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIAutoResolvesForcedMartyrOnDeathAfterBattleTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->RoundNumber = 2;
	GameState->ActionTurnSerial = 3;
	GameState->TurnNumber = 3;
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	GameState->BattleAttackPresentationSeconds = 0.20f;
	GameState->BattleResultPauseSeconds = 0.0f;
	// Keep the periodic opponent from taking an unrelated action while the forced
	// target and its presentation resolve on authority.
	GameState->TestAIDecisionIntervalSeconds = 60.0f;

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState, TEXT("AIMartyrBattleAttacker"), 1, 3);
	UTCG_CardDefinition* MartyrDefinition = AddDefinition(
		*GameState, TEXT("AICinderwakeMartyr"), 1, 2);
	if (!AttackerDefinition || !MartyrDefinition)
	{
		return false;
	}
	AttackerDefinition->BaseDefense = 3;
	MartyrDefinition->BaseDefense = 3;

	FTCGEffectStep SelectAdjacentEnemyStep;
	SelectAdjacentEnemyStep.StepType = ETCGEffectStepType::SelectTarget;
	SelectAdjacentEnemyStep.TargetMode = ETCGEffectTargetMode::Opponent;
	SelectAdjacentEnemyStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectAdjacentEnemyStep.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectAdjacentEnemyStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	SelectAdjacentEnemyStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectAdjacentEnemyStep.TargetFilter.bRequireTopCard = true;
	SelectAdjacentEnemyStep.TargetFilter.bRequireAdjacentToSourceZone = true;

	FTCGEffectStep ApplyBurnStep;
	ApplyBurnStep.StepType = ETCGEffectStepType::ApplyBurn;
	ApplyBurnStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	ApplyBurnStep.SelectedTargetStepIndex = 0;
	ApplyBurnStep.Value = 2;
	ApplyBurnStep.BurnDamagePerTick = 1;

	FTCGCardEffectRef MartyrOnDeathEffect;
	MartyrOnDeathEffect.Trigger = ETCGEffectTrigger::OnDestroyed;
	MartyrOnDeathEffect.EffectId = TEXT("TestAI_CinderwakeMartyrOnDeath");
	MartyrOnDeathEffect.bUseSourceFilter = true;
	MartyrOnDeathEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	MartyrOnDeathEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	MartyrOnDeathEffect.SourceFilter.bRequireTopCard = false;
	MartyrOnDeathEffect.Steps.Add(SelectAdjacentEnemyStep);
	MartyrOnDeathEffect.Steps.Add(ApplyBurnStep);
	MartyrDefinition->Effects.Add(MartyrOnDeathEffect);

	// Player 0 lane 1 faces Player 1 lane 2. The attacker survives retaliation,
	// remaining the mandatory adjacent target for the AI-owned On Death effect.
	const FGuid AttackerId = AddCard(
		*GameState, AttackerDefinition, 0, ETCGCardLocation::Board);
	const FGuid MartyrId = AddCard(
		*GameState, MartyrDefinition, 1, ETCGCardLocation::Board);
	if (!AttackerId.IsValid()
		|| !MartyrId.IsValid()
		|| !PlaceAsTopUnit(*GameState, AttackerId, 0, 1)
		|| !PlaceAsTopUnit(*GameState, MartyrId, 1, 2))
	{
		AddError(TEXT("Unable to stage the AI Martyr battle fixture."));
		return false;
	}

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The live Player 0 action turn opens"),
		GameState->BeginLiveRoundPlacement());
	TestTrue(TEXT("The attacker can be selected"),
		GameState->SubmitBattleCardSelection(0, AttackerId));
	TestTrue(TEXT("Selecting Cinderwake Martyr commits the attack"),
		GameState->SubmitBattleCardSelection(0, MartyrId));

	UWorld* World = Fixture.TestWorld.GetTestWorld();
	if (!World)
	{
		return false;
	}
	++GFrameCounter;
	World->Tick(LEVELTICK_All, 0.0f);
	for (int32 PresentationFrame = 0; PresentationFrame < 12; ++PresentationFrame)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.50f);
	}

	const FTCGCardInstance* MartyrAfterBattle =
		GameState->FindCardInstance(MartyrId);
	TestTrue(TEXT("Cinderwake Martyr is destroyed by the live battle"),
		MartyrAfterBattle
			&& MartyrAfterBattle->Location == ETCGCardLocation::Graveyard);
	TestFalse(TEXT("The AI-owned sole mandatory target opens no picker"),
		GameState->PendingEffectTargetChoice.bIsPending);

	// Let the resulting target-confirmation presentation drain. No AI decision is
	// needed because the target assignment was forced by the game state.
	for (int32 ConfirmationFrame = 0; ConfirmationFrame < 12; ++ConfirmationFrame)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.50f);
	}

	const FTCGCardInstance* AttackerAfterEffect =
		GameState->FindCardInstance(AttackerId);
	TestTrue(TEXT("Cinderwake Martyr applies Burn (1) for two turns"),
		AttackerAfterEffect
			&& AttackerAfterEffect->BurnDamagePerTick == 1
			&& AttackerAfterEffect->BurnRemainingTurns == 2);
	TestFalse(TEXT("The On Death chain does not remain stuck resolving"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIBuffsOwnUnitInsteadOfEnemyTest,
	"TCG.TestAI.Choices.BuffsOwnUnitInsteadOfEnemy",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIBuffsOwnUnitInsteadOfEnemyTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState, TEXT("AIFriendlyBuffSource"), 1, 1);
	UTCG_CardDefinition* FriendlyDefinition = AddDefinition(
		*GameState, TEXT("AIFriendlyBuffTarget"), 1, 2);
	UTCG_CardDefinition* EnemyDefinition = AddDefinition(
		*GameState, TEXT("AIEnemyBuffTrap"), 3, 12);
	if (!SourceDefinition || !FriendlyDefinition || !EnemyDefinition)
	{
		return false;
	}
	SourceDefinition->BaseDefense = 2;
	FriendlyDefinition->BaseDefense = 3;
	EnemyDefinition->BaseDefense = 12;

	const FGuid SourceId = AddCard(
		*GameState, SourceDefinition, 1, ETCGCardLocation::Board);
	const FGuid FriendlyId = AddCard(
		*GameState, FriendlyDefinition, 1, ETCGCardLocation::Board);
	const FGuid EnemyId = AddCard(
		*GameState, EnemyDefinition, 0, ETCGCardLocation::Board);
	if (!SourceId.IsValid()
		|| !FriendlyId.IsValid()
		|| !EnemyId.IsValid()
		|| !PlaceAsTopUnit(*GameState, SourceId, 1, 0)
		|| !PlaceAsTopUnit(*GameState, FriendlyId, 1, 1)
		|| !PlaceAsTopUnit(*GameState, EnemyId, 0, 0))
	{
		AddError(TEXT("Unable to stage the mixed-field buff fixture."));
		return false;
	}

	FTCGEffectStep SelectEitherUnit;
	SelectEitherUnit.StepType = ETCGEffectStepType::SelectTarget;
	SelectEitherUnit.TargetMode = ETCGEffectTargetMode::AnyPlayer;
	SelectEitherUnit.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectEitherUnit.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectEitherUnit.TargetFilter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
	SelectEitherUnit.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectEitherUnit.TargetFilter.bRequireTopCard = true;
	SelectEitherUnit.TargetFilter.bExcludeSourceCard = true;

	FTCGEffectStep BuffSelectedUnit;
	BuffSelectedUnit.StepType = ETCGEffectStepType::ModifyAttack;
	BuffSelectedUnit.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BuffSelectedUnit.SelectedTargetStepIndex = 0;
	BuffSelectedUnit.Value = 2;
	BuffSelectedUnit.bRequiresPreviousStepSuccess = true;

	FTCGCardEffectRef BuffEffect;
	BuffEffect.Trigger = ETCGEffectTrigger::OnPlay;
	BuffEffect.EffectId = TEXT("TestAI_BuffEitherField");
	BuffEffect.Steps = { SelectEitherUnit, BuffSelectedUnit };

	FTCGEffectChainEntry Entry;
	Entry.SourceCardInstanceId = SourceId;
	Entry.TargetCardInstanceId = SourceId;
	Entry.SourceCardDefinitionId = SourceDefinition->CardDefinitionId;
	Entry.SourceLocationAtActivation = ETCGCardLocation::Board;
	Entry.SourceZoneIdAtActivation = GameState->FindCardInstance(SourceId)->ZoneId;
	Entry.ControllerPlayerIndex = 1;
	Entry.Trigger = BuffEffect.Trigger;
	Entry.EffectId = BuffEffect.EffectId;
	Entry.EffectRef = BuffEffect;
	Entry.bRequiresSourceOnBoard = true;

	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry });
	TestTrue(TEXT("Both fields produce a real AI target decision"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(FriendlyId)
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(EnemyId));

	UWorld* World = Fixture.TestWorld.GetTestWorld();
	if (!World)
	{
		return false;
	}
	TickGameplayPresentation(*World);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI resolves the mixed-field buff choice"),
		GameState->RunTestAIOpponentDecisionNow());
	TickGameplayPresentation(*World);
	const FTCGCardInstance* FriendlyCard = GameState->FindCardInstance(FriendlyId);
	const FTCGCardInstance* EnemyCard = GameState->FindCardInstance(EnemyId);
	TestTrue(TEXT("The AI gives the beneficial attack modifier to its own Unit"),
		FriendlyCard && FriendlyCard->AttackModifier == 2);
	TestTrue(TEXT("The tempting high-value enemy Unit is not buffed"),
		EnemyCard && EnemyCard->AttackModifier == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTestAIBurnsFreshEnemyInsteadOfRefreshingFullBurnTest,
	"TCG.TestAI.Choices.BurnsFreshEnemyInsteadOfRefreshingFullBurn",
	TCGTestAIOpponentTests::TestFlags)

bool FTCGTestAIBurnsFreshEnemyInsteadOfRefreshingFullBurnTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGTestAIOpponentTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->TestAIDecisionIntervalSeconds = 60.0f;
	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState, TEXT("AIFreshBurnSource"), 1, 1);
	UTCG_CardDefinition* BurningThreatDefinition = AddDefinition(
		*GameState, TEXT("AIAlreadyBurningThreat"), 3, 12);
	UTCG_CardDefinition* FreshEnemyDefinition = AddDefinition(
		*GameState, TEXT("AIFreshBurnTarget"), 1, 2);
	UTCG_CardDefinition* LesserFreshEnemyDefinition = AddDefinition(
		*GameState, TEXT("AILesserFreshBurnTarget"), 1, 1);
	if (!SourceDefinition || !BurningThreatDefinition || !FreshEnemyDefinition
		|| !LesserFreshEnemyDefinition)
	{
		return false;
	}
	SourceDefinition->BaseDefense = 2;
	BurningThreatDefinition->BaseDefense = 12;
	FreshEnemyDefinition->BaseDefense = 3;
	LesserFreshEnemyDefinition->BaseDefense = 2;

	const FGuid SourceId = AddCard(
		*GameState, SourceDefinition, 1, ETCGCardLocation::Board);
	const FGuid BurningThreatId = AddCard(
		*GameState, BurningThreatDefinition, 0, ETCGCardLocation::Board);
	const FGuid FreshEnemyId = AddCard(
		*GameState, FreshEnemyDefinition, 0, ETCGCardLocation::Board);
	const FGuid LesserFreshEnemyId = AddCard(
		*GameState, LesserFreshEnemyDefinition, 0, ETCGCardLocation::Board);
	if (!SourceId.IsValid()
		|| !BurningThreatId.IsValid()
		|| !FreshEnemyId.IsValid()
		|| !LesserFreshEnemyId.IsValid()
		|| !PlaceAsTopUnit(*GameState, SourceId, 1, 0)
		|| !PlaceAsTopUnit(*GameState, BurningThreatId, 0, 0)
		|| !PlaceAsTopUnit(*GameState, FreshEnemyId, 0, 1)
		|| !PlaceAsTopUnit(*GameState, LesserFreshEnemyId, 0, 2))
	{
		AddError(TEXT("Unable to stage the fresh-Burn target fixture."));
		return false;
	}

	FTCGCardInstance* BurningThreat = GameState->FindCardInstance(BurningThreatId);
	if (!BurningThreat)
	{
		return false;
	}
	// Even a nearly expired Burn should not be refreshed while a clean enemy can
	// receive a new status. The already-Burning Unit is deliberately the largest
	// threat so raw threat scoring would otherwise select it.
	BurningThreat->BurnRemainingTurns = 1;
	BurningThreat->BurnDamagePerTick = 1;

	FTCGEffectStep SelectEnemy;
	SelectEnemy.StepType = ETCGEffectStepType::SelectTarget;
	SelectEnemy.TargetMode = ETCGEffectTargetMode::Opponent;
	SelectEnemy.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectEnemy.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectEnemy.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	SelectEnemy.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectEnemy.TargetFilter.bRequireTopCard = true;

	FTCGEffectStep BurnSelectedEnemy;
	BurnSelectedEnemy.StepType = ETCGEffectStepType::ApplyBurn;
	BurnSelectedEnemy.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BurnSelectedEnemy.SelectedTargetStepIndex = 0;
	BurnSelectedEnemy.Value = 2;
	BurnSelectedEnemy.BurnDamagePerTick = 1;
	BurnSelectedEnemy.bRequiresPreviousStepSuccess = true;

	FTCGCardEffectRef BurnEffect;
	BurnEffect.Trigger = ETCGEffectTrigger::OnPlay;
	BurnEffect.EffectId = TEXT("TestAI_BurnFreshEnemy");
	BurnEffect.Steps = { SelectEnemy, BurnSelectedEnemy };

	FTCGEffectChainEntry Entry;
	Entry.SourceCardInstanceId = SourceId;
	Entry.TargetCardInstanceId = SourceId;
	Entry.SourceCardDefinitionId = SourceDefinition->CardDefinitionId;
	Entry.SourceLocationAtActivation = ETCGCardLocation::Board;
	Entry.SourceZoneIdAtActivation = GameState->FindCardInstance(SourceId)->ZoneId;
	Entry.ControllerPlayerIndex = 1;
	Entry.Trigger = BurnEffect.Trigger;
	Entry.EffectId = BurnEffect.EffectId;
	Entry.EffectRef = BurnEffect;
	Entry.bRequiresSourceOnBoard = true;

	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry });
	TestTrue(TEXT("Both enemies are legal Burn targets"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				BurningThreatId)
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				FreshEnemyId)
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				LesserFreshEnemyId));

	UWorld* World = Fixture.TestWorld.GetTestWorld();
	if (!World)
	{
		return false;
	}
	TickGameplayPresentation(*World);

	GameState->EnableTestAIOpponent(1);
	TestTrue(TEXT("The AI resolves the Burn target choice"),
		GameState->RunTestAIOpponentDecisionNow());
	TickGameplayPresentation(*World);

	const FTCGCardInstance* FreshEnemy = GameState->FindCardInstance(FreshEnemyId);
	const FTCGCardInstance* LesserFreshEnemy = GameState->FindCardInstance(
		LesserFreshEnemyId);
	BurningThreat = GameState->FindCardInstance(BurningThreatId);
	TestTrue(TEXT("The higher-threat clean enemy receives the new Burn"),
		FreshEnemy
			&& FreshEnemy->BurnRemainingTurns == 2
			&& FreshEnemy->BurnDamagePerTick == 1);
	TestTrue(TEXT("Threat ranking is retained between clean enemies"),
		LesserFreshEnemy && LesserFreshEnemy->BurnRemainingTurns == 0);
	TestTrue(TEXT("The larger one-turn Burn threat is not refreshed"),
		BurningThreat && BurningThreat->BurnRemainingTurns == 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
