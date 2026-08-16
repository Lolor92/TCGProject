#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGAtomicCostTests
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
				Test.AddError(TEXT("Unable to spawn ATCG_GameState in the temporary test world."));
			}
			return GameState;
		}

		FTestWorldWrapper TestWorld;
	};

	FTCGCardInstance& AddStackCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const FGuid& StackId,
		const int32 StackIndex)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			1,
			0,
			ETCGCardLocation::Board);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		Card.StackId = StackId;
		Card.StackIndex = StackIndex;
		return Card;
	}

	FTCGCardInstance* AddOptionalGlobalMillWatcher(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const TCHAR* EffectName,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Water;
		Definition->BaseAttack = 1;

		FTCGCardEffectRef WatcherEffect;
		WatcherEffect.Trigger =
			ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard;
		WatcherEffect.EffectId = FName(EffectName);
		WatcherEffect.bOptional = true;
		WatcherEffect.bOncePerEvent = true;
		WatcherEffect.GlobalDeckEventScope = ETCGGlobalDeckEventScope::AnyPlayer;

		FTCGEffectStep MillStep;
		MillStep.StepType = ETCGEffectStepType::SendTopDeckCardToGraveyard;
		MillStep.TargetMode = ETCGEffectTargetMode::Controller;
		MillStep.Timing = ETCGEffectStepTiming::Resolution;
		MillStep.Value = 1;
		WatcherEffect.Steps.Add(MillStep);
		Definition->Effects.Add(WatcherEffect);
		GameState.DebugCardDefinitions.Add(Definition);

		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		if (Card)
		{
			Card->ZoneId = ATCG_GameState::GetFieldZoneId(
				OwnerPlayerIndex,
				FieldIndex);
			Card->StackId = FGuid::NewGuid();
			Card->StackIndex = 0;
		}
		return Card;
	}

	FTCGCardInstance* AddMandatoryGlobalAttackWatcher(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Water;
		Definition->BaseAttack = 1;

		FTCGCardEffectRef WatcherEffect;
		WatcherEffect.Trigger =
			ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard;
		WatcherEffect.EffectId = TEXT("Atomic_Mandatory_Global_Watcher");
		WatcherEffect.bOptional = false;
		WatcherEffect.bOncePerEvent = true;
		WatcherEffect.GlobalDeckEventScope = ETCGGlobalDeckEventScope::AnyPlayer;

		FTCGEffectStep AttackStep;
		AttackStep.StepType = ETCGEffectStepType::ModifyAttack;
		AttackStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		AttackStep.Timing = ETCGEffectStepTiming::Resolution;
		AttackStep.Value = 1;
		WatcherEffect.Steps.Add(AttackStep);
		Definition->Effects.Add(WatcherEffect);
		GameState.DebugCardDefinitions.Add(Definition);

		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		if (Card)
		{
			Card->ZoneId = ATCG_GameState::GetFieldZoneId(
				OwnerPlayerIndex,
				FieldIndex);
			Card->StackId = FGuid::NewGuid();
			Card->StackIndex = 0;
		}
		return Card;
	}

	FTCGCardInstance* AddOptionalDirectDeckTriggerCard(
		ATCG_GameState& GameState,
		const int32 OwnerPlayerIndex)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = TEXT("Atomic_Optional_Direct_Trigger");
		Definition->DisplayName = FText::FromString(
			TEXT("Atomic Optional Direct Trigger"));
		Definition->Element = ETCGCardElement::Water;
		Definition->BaseAttack = 1;

		FTCGCardEffectRef DirectEffect;
		DirectEffect.Trigger = ETCGEffectTrigger::OnSentFromDeckToGraveyard;
		DirectEffect.EffectId = TEXT("Atomic_Optional_Direct_Draw");
		DirectEffect.bOptional = true;

		FTCGEffectStep DrawStep;
		DrawStep.StepType = ETCGEffectStepType::DrawCards;
		DrawStep.TargetMode = ETCGEffectTargetMode::Controller;
		DrawStep.Timing = ETCGEffectStepTiming::Resolution;
		DrawStep.Value = 1;
		DirectEffect.Steps.Add(DrawStep);
		Definition->Effects.Add(DirectEffect);
		GameState.DebugCardDefinitions.Add(Definition);
		return GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Deck);
	}

	int32 CountCardsAtLocation(
		const ATCG_GameState& GameState,
		const int32 OwnerPlayerIndex,
		const ETCGCardLocation Location)
	{
		int32 Count = 0;
		for (const FTCGCardInstance& Card : GameState.MatchCards)
		{
			if (Card.OwnerPlayerIndex == OwnerPlayerIndex
				&& Card.Location == Location)
			{
				++Count;
			}
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGInvalidSimultaneousCostDoesNotPartiallySpendTest,
	"TCG.Effects.Timing.AtomicCost.InvalidBatchDoesNotPartiallySpend",
	TCGAtomicCostTests::TestFlags)

bool FTCGInvalidSimultaneousCostDoesNotPartiallySpendTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAtomicCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid FirstCardId = GameState->AddCardInstance(
		TEXT("AtomicDiscardA"), ETCGCardElement::Water, 1, 0,
		ETCGCardLocation::Hand).CardInstanceId;
	const FGuid SecondCardId = GameState->AddCardInstance(
		TEXT("AtomicDiscardB"), ETCGCardElement::Water, 1, 0,
		ETCGCardLocation::Hand).CardInstanceId;

	const TArray<FGuid> InvalidBatch{
		FirstCardId,
		FGuid::NewGuid(),
		SecondCardId};
	TestFalse(
		TEXT("A cost batch with one stale identity is rejected"),
		GameState->MoveCardsToLocationSimultaneously(
			InvalidBatch,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::ActivationCost));

	const FTCGCardInstance* FirstCard =
		GameState->FindCardInstance(FirstCardId);
	const FTCGCardInstance* SecondCard =
		GameState->FindCardInstance(SecondCardId);
	TestNotNull(TEXT("The first cost card still exists"), FirstCard);
	TestNotNull(TEXT("The second cost card still exists"), SecondCard);
	if (FirstCard)
	{
		TestEqual(TEXT("The first card was not partially spent"),
			FirstCard->Location, ETCGCardLocation::Hand);
	}
	if (SecondCard)
	{
		TestEqual(TEXT("The second card was not partially spent"),
			SecondCard->Location, ETCGCardLocation::Hand);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGInsufficientDiscardCostDoesNotPartiallySpendTest,
	"TCG.Effects.Timing.AtomicCost.InsufficientDiscardDoesNotPartiallySpend",
	TCGAtomicCostTests::TestFlags)

bool FTCGInsufficientDiscardCostDoesNotPartiallySpendTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAtomicCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid FirstCardId = GameState->AddCardInstance(
		TEXT("ShortDiscardA"), ETCGCardElement::Water, 1, 0,
		ETCGCardLocation::Hand).CardInstanceId;
	const FGuid SecondCardId = GameState->AddCardInstance(
		TEXT("ShortDiscardB"), ETCGCardElement::Water, 1, 0,
		ETCGCardLocation::Hand).CardInstanceId;

	TestEqual(
		TEXT("An unaffordable three-card discard spends zero cards"),
		GameState->DiscardCardsFromHand(
			0, 3, ETCGCardMoveReason::ActivationCost),
		0);
	TestEqual(TEXT("First card remains in hand"),
		GameState->FindCardInstance(FirstCardId)->Location,
		ETCGCardLocation::Hand);
	TestEqual(TEXT("Second card remains in hand"),
		GameState->FindCardInstance(SecondCardId)->Location,
		ETCGCardLocation::Hand);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMultiMaterialCostCommitsAndNormalizesStackTest,
	"TCG.Effects.Timing.AtomicCost.MultiMaterialPaymentIsOneTransaction",
	TCGAtomicCostTests::TestFlags)

bool FTCGMultiMaterialCostCommitsAndNormalizesStackTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAtomicCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid StackId = FGuid::NewGuid();
	const FGuid BottomMaterialId =
		AddStackCard(*GameState, TEXT("BottomEssence"), StackId, 0).CardInstanceId;
	const FGuid MiddleMaterialId =
		AddStackCard(*GameState, TEXT("MiddleEssence"), StackId, 1).CardInstanceId;
	const FGuid UpperMaterialId =
		AddStackCard(*GameState, TEXT("UpperEssence"), StackId, 2).CardInstanceId;
	const FGuid TopUnitId =
		AddStackCard(*GameState, TEXT("ActiveUnit"), StackId, 3).CardInstanceId;

	const TArray<FGuid> CostMaterials{BottomMaterialId, UpperMaterialId};
	TestTrue(
		TEXT("Two non-contiguous Essence cards commit as one cost"),
		GameState->MoveCardsToLocationSimultaneously(
			CostMaterials,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::ActivationCost));

	TestEqual(TEXT("Bottom Essence reached the graveyard"),
		GameState->FindCardInstance(BottomMaterialId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(TEXT("Upper Essence reached the graveyard"),
		GameState->FindCardInstance(UpperMaterialId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(TEXT("Remaining Essence stays on the Board"),
		GameState->FindCardInstance(MiddleMaterialId)->Location,
		ETCGCardLocation::Board);
	TestEqual(TEXT("Remaining Essence is normalized to index zero"),
		GameState->FindCardInstance(MiddleMaterialId)->StackIndex,
		0);
	TestEqual(TEXT("The active Unit is normalized directly above it"),
		GameState->FindCardInstance(TopUnitId)->StackIndex,
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDetachActivationCostCannotUsePartialSuccessTest,
	"TCG.Effects.Timing.AtomicCost.DetachCostCannotPayPartially",
	TCGAtomicCostTests::TestFlags)

bool FTCGDetachActivationCostCannotUsePartialSuccessTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAtomicCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid StackId = FGuid::NewGuid();
	const FGuid MaterialId =
		AddStackCard(*GameState, TEXT("OnlyEssence"), StackId, 0).CardInstanceId;
	const FTCGCardInstance TopUnit =
		AddStackCard(*GameState, TEXT("CostSourceUnit"), StackId, 1);

	FTCGEffectChainEntry Entry;
	Entry.SourceCardInstanceId = TopUnit.CardInstanceId;
	Entry.TargetCardInstanceId = TopUnit.CardInstanceId;
	Entry.SourceCardDefinitionId = TopUnit.CardDefinitionId;
	Entry.ControllerPlayerIndex = 0;

	FTCGEffectStep DetachCost;
	DetachCost.StepType = ETCGEffectStepType::DetachMaterials;
	DetachCost.TargetMode = ETCGEffectTargetMode::SourceCard;
	DetachCost.Timing = ETCGEffectStepTiming::ActivationCost;
	DetachCost.Value = 2;
	DetachCost.bAllowPartialSuccess = true;

	TestFalse(
		TEXT("A true activation cost cannot use partial-success semantics"),
		GameState->ResolveEffectStep(Entry, DetachCost, true, 0, true));
	TestEqual(TEXT("The lone Essence was not partially spent"),
		GameState->FindCardInstance(MaterialId)->Location,
		ETCGCardLocation::Board);
	TestEqual(TEXT("The active Unit remains above the unpaid Essence"),
		GameState->FindCardInstance(TopUnit.CardInstanceId)->StackIndex,
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMovementWatcherGuardsSurviveAPNAPOrderingTest,
	"TCG.Effects.Timing.AtomicCost.MovementWatcherGuardsSurviveAPNAPOrdering",
	TCGAtomicCostTests::TestFlags)

bool FTCGMovementWatcherGuardsSurviveAPNAPOrderingTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAtomicCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetCurrentTurnPlayer(0);
	TestNotNull(
		TEXT("The active player's watcher was created"),
		AddOptionalGlobalMillWatcher(
			*GameState,
			TEXT("Atomic_APNAP_P0_Watcher"),
			TEXT("Atomic_APNAP_P0_Mill"),
			0,
			0));
	TestNotNull(
		TEXT("The non-active player's watcher was created"),
		AddOptionalGlobalMillWatcher(
			*GameState,
			TEXT("Atomic_APNAP_P1_Watcher"),
			TEXT("Atomic_APNAP_P1_Mill"),
			1,
			0));

	const FGuid InitialMillId = GameState->AddCardInstance(
		TEXT("Atomic_APNAP_InitialMill"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck).CardInstanceId;
	GameState->AddCardInstance(
		TEXT("Atomic_APNAP_P0_DeckA"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck);
	GameState->AddCardInstance(
		TEXT("Atomic_APNAP_P0_DeckB"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck);
	GameState->AddCardInstance(
		TEXT("Atomic_APNAP_P1_DeckA"),
		ETCGCardElement::Water,
		1,
		1,
		ETCGCardLocation::Deck);
	GameState->AddCardInstance(
		TEXT("Atomic_APNAP_P1_DeckB"),
		ETCGCardElement::Water,
		1,
		1,
		ETCGCardLocation::Deck);

	TestTrue(
		TEXT("The initial movement commits"),
		GameState->MoveCardsToLocationSimultaneously(
			{InitialMillId},
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestTrue(
		TEXT("The combined watcher batch starts with the active player"),
		GameState->PendingOptionalEffectChoice.bIsPending
			&& GameState->PendingOptionalEffectChoice.PlayerIndex == 0);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		AddError(TEXT("Expected exactly one active-player watcher option."));
		return false;
	}

	const FGuid ActivePlayerOptionId =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
	TestTrue(
		TEXT("The active player accepts their watcher"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			0,
			ActivePlayerOptionId,
			false));
	TestTrue(
		TEXT("APNAP advances to the non-active player"),
		GameState->PendingOptionalEffectChoice.bIsPending
			&& GameState->PendingOptionalEffectChoice.PlayerIndex == 1);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		AddError(TEXT("Expected exactly one non-active-player watcher option."));
		return false;
	}

	const FGuid NonActivePlayerOptionId =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
	TestTrue(
		TEXT("The non-active player accepts their watcher"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			1,
			NonActivePlayerOptionId,
			false));

	TestFalse(
		TEXT("The accepted watcher batch resolves without recursively reopening"),
		GameState->PendingOptionalEffectChoice.bIsPending);
	TestEqual(
		TEXT("P0 paid exactly the initial mill plus its one watcher mill"),
		CountCardsAtLocation(*GameState, 0, ETCGCardLocation::Graveyard),
		2);
	TestEqual(
		TEXT("P1 paid exactly its one watcher mill"),
		CountCardsAtLocation(*GameState, 1, ETCGCardLocation::Graveyard),
		1);
	TestEqual(
		TEXT("P0 retains one un-milled deck card"),
		CountCardsAtLocation(*GameState, 0, ETCGCardLocation::Deck),
		1);
	TestEqual(
		TEXT("P1 retains one un-milled deck card"),
		CountCardsAtLocation(*GameState, 1, ETCGCardLocation::Deck),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDirectAndWatcherMovementTriggersShareAPNAPBatchTest,
	"TCG.Effects.Timing.AtomicCost.DirectAndWatcherMovementTriggersShareAPNAPBatch",
	TCGAtomicCostTests::TestFlags)

bool FTCGDirectAndWatcherMovementTriggersShareAPNAPBatchTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAtomicCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetCurrentTurnPlayer(0);
	FTCGCardInstance* MandatoryWatcher = AddMandatoryGlobalAttackWatcher(
		*GameState,
		TEXT("Atomic_APNAP_Mandatory_Watcher"),
		1,
		0);
	TestNotNull(TEXT("The mandatory field watcher was created"), MandatoryWatcher);
	if (!MandatoryWatcher)
	{
		return false;
	}
	const FGuid MandatoryWatcherId = MandatoryWatcher->CardInstanceId;

	FTCGCardInstance* DirectTriggerCard =
		AddOptionalDirectDeckTriggerCard(*GameState, 0);
	TestNotNull(TEXT("The optional direct-trigger card was created"), DirectTriggerCard);
	if (!DirectTriggerCard)
	{
		return false;
	}
	const FGuid DirectTriggerCardId = DirectTriggerCard->CardInstanceId;

	// The optional direct trigger needs one legal draw at resolution.
	GameState->AddCardInstance(
		TEXT("Atomic_Direct_Trigger_Draw"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck);

	TestTrue(
		TEXT("The direct-trigger card moves to the graveyard"),
		GameState->MoveCardsToLocationSimultaneously(
			{DirectTriggerCardId},
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestTrue(
		TEXT("Mixed direct and watcher links open one ordering window"),
		GameState->PendingOptionalEffectChoice.bIsPending
			&& GameState->PendingOptionalEffectChoice.bOrderingMultipleEffects);
	TestEqual(
		TEXT("The mandatory field watcher is fixed in the same batch"),
		GameState->PendingOptionalEffectChoice.MandatoryChainLinkCount,
		1);
	TestEqual(
		TEXT("The active player orders the direct optional link"),
		GameState->PendingOptionalEffectChoice.PlayerIndex,
		0);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		AddError(TEXT("Expected exactly one direct optional trigger."));
		return false;
	}

	const FGuid DirectOptionId =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
	TestTrue(
		TEXT("The direct optional trigger is accepted"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			0,
			DirectOptionId,
			false));
	TestFalse(
		TEXT("The combined movement batch finishes without a second prompt"),
		GameState->PendingOptionalEffectChoice.bIsPending);

	const FTCGCardInstance* ResolvedWatcher =
		GameState->FindCardInstance(MandatoryWatcherId);
	TestNotNull(TEXT("The mandatory watcher remains on the field"), ResolvedWatcher);
	if (ResolvedWatcher)
	{
		TestEqual(
			TEXT("The mandatory watcher resolved from the combined batch"),
			ResolvedWatcher->AttackModifier,
			1);
	}
	TestEqual(
		TEXT("The accepted direct trigger drew exactly one card"),
		CountCardsAtLocation(*GameState, 0, ETCGCardLocation::Hand),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBothPlayerMillMandatoryAPNAPTest,
	"TCG.Effects.Timing.AtomicCost.BothPlayerMillMandatoryTriggersUseTurnPriority",
	TCGAtomicCostTests::TestFlags)

bool FTCGBothPlayerMillMandatoryAPNAPTest::RunTest(const FString& Parameters)
{
	using namespace TCGAtomicCostTests;
	FScopedTestGameState ScopedGameState;
	ATCG_GameState* GameState = ScopedGameState.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetCurrentTurnPlayer(0);
	FTCGCardInstance* TurnWatcherA = AddMandatoryGlobalAttackWatcher(
		*GameState,
		TEXT("MillMandatory_TurnA"),
		0,
		0);
	const FGuid TurnWatcherAId = TurnWatcherA
		? TurnWatcherA->CardInstanceId
		: FGuid();
	FTCGCardInstance* TurnWatcherB = AddMandatoryGlobalAttackWatcher(
		*GameState,
		TEXT("MillMandatory_TurnB"),
		0,
		1);
	const FGuid TurnWatcherBId = TurnWatcherB
		? TurnWatcherB->CardInstanceId
		: FGuid();
	FTCGCardInstance* NonTurnWatcher = AddMandatoryGlobalAttackWatcher(
		*GameState,
		TEXT("MillMandatory_NonTurn"),
		1,
		0);
	const FGuid NonTurnWatcherId = NonTurnWatcher
		? NonTurnWatcher->CardInstanceId
		: FGuid();
	GameState->AddCardInstance(
		TEXT("MillMandatory_P0Deck"),
		ETCGCardElement::Water,
		0,
		0,
		ETCGCardLocation::Deck);
	GameState->AddCardInstance(
		TEXT("MillMandatory_P1Deck"),
		ETCGCardElement::Water,
		0,
		1,
		ETCGCardLocation::Deck);

	TestTrue(TEXT("Both players mill as one event"),
		GameState->SendTopDeckCardsToGraveyardForBothPlayers(1));
	TestTrue(TEXT("The turn player first orders their two mandatory mill triggers"),
		GameState->PendingOptionalEffectChoice.bIsPending
		&& GameState->PendingOptionalEffectChoice.bOrderingRequiredEffects
		&& GameState->PendingOptionalEffectChoice.PlayerIndex == 0
		&& GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() == 2);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 2)
	{
		return false;
	}

	TestTrue(TEXT("The turn player assigns mandatory mill Chain Link 1"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			0,
			GameState->PendingOptionalEffectChoice.EligibleOptionIds[1],
			false));
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		AddError(TEXT("Expected the turn player's second mandatory mill trigger."));
		return false;
	}
	TestTrue(TEXT("The turn player assigns mandatory mill Chain Link 2"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			0,
			GameState->PendingOptionalEffectChoice.EligibleOptionIds[0],
			false));
	TestFalse(TEXT("The opponent's singleton mandatory trigger is fixed as Chain Link 3"),
		GameState->PendingOptionalEffectChoice.bIsPending);

	const FTCGCardInstance* TurnWatcherAAfter =
		GameState->FindCardInstance(TurnWatcherAId);
	const FTCGCardInstance* TurnWatcherBAfter =
		GameState->FindCardInstance(TurnWatcherBId);
	const FTCGCardInstance* NonTurnWatcherAfter =
		GameState->FindCardInstance(NonTurnWatcherId);
	TestTrue(TEXT("All three mandatory mill effects resolve"),
		TurnWatcherAAfter && TurnWatcherAAfter->AttackModifier == 1
		&& TurnWatcherBAfter && TurnWatcherBAfter->AttackModifier == 1
		&& NonTurnWatcherAfter && NonTurnWatcherAfter->AttackModifier == 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
