#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGForcedTargetSelectionTests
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

	FTCGCardInstance AddBoardTopCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			1,
			OwnerPlayerIndex,
			ETCGCardLocation::Board,
			1,
			3);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card;
	}

	FTCGEffectTargetFilter MakeBoardFilter(
		const ETCGEffectTargetMode OwnerMode)
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = OwnerMode;
		Filter.RequiredLocation = ETCGCardLocation::Board;
		Filter.bRequireTopCard = true;
		return Filter;
	}

	FTCGCardEffectRef MakeTargetThenBoostSourceEffect(
		const int32 RequiredTargetCount,
		const FTCGEffectTargetFilter& Filter,
		const bool bCanDecline = false)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

		FTCGEffectStep SelectStep;
		SelectStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		SelectStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		SelectStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		SelectStep.Value = RequiredTargetCount;
		SelectStep.bCanDecline = bCanDecline;
		SelectStep.TargetFilter = Filter;
		EffectRef.Steps.Add(SelectStep);

		FTCGEffectStep ResultStep;
		ResultStep.StepType = ETCGEffectStepType::ModifyAttack;
		ResultStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		ResultStep.Timing = ETCGEffectStepTiming::Resolution;
		ResultStep.Value = 1;
		EffectRef.Steps.Add(ResultStep);
		return EffectRef;
	}

	FTCGEffectChainEntry MakeEntry(
		const FTCGCardInstance& Source,
		const FTCGCardEffectRef& EffectRef)
	{
		FTCGEffectChainEntry Entry;
		Entry.SourceCardInstanceId = Source.CardInstanceId;
		Entry.TargetCardInstanceId = Source.CardInstanceId;
		Entry.SourceCardDefinitionId = Source.CardDefinitionId;
		Entry.ControllerPlayerIndex = Source.OwnerPlayerIndex;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		return Entry;
	}

	void SetActiveBurn(FTCGCardInstance& Card)
	{
		Card.BurnRemainingTurns = 2;
		Card.BurnDamagePerTick = 1;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMandatorySoleTargetAutoResolvesTest,
	"TCG.Effects.Targeting.ForcedChoice.MandatorySoleTargetAutoResolves",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGMandatorySoleTargetAutoResolvesTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("ForcedSoleSource"), 0, 0);
	AddBoardTopCard(*GameState, TEXT("ForcedSoleTarget"), 1, 0);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			1,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent)));

	TestTrue(
		TEXT("The effect has a complete mandatory target assignment"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("The forced target and its downstream effect resolve synchronously"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));
	TestFalse(
		TEXT("A mandatory one-of-one target does not open a picker"),
		GameState->PendingEffectTargetChoice.bIsPending);

	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestTrue(
		TEXT("Resolution continues after the forced declaration"),
		SourceAfter && SourceAfter->AttackModifier == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExactMultiTargetCountAutoResolvesTest,
	"TCG.Effects.Targeting.ForcedChoice.ExactThreeOfThreeAutoResolves",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGExactMultiTargetCountAutoResolvesTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("ForcedTripleSource"), 0, 0);
	for (int32 FieldIndex = 0; FieldIndex < 3; ++FieldIndex)
	{
		AddBoardTopCard(
			*GameState,
			*FString::Printf(TEXT("ForcedTripleTarget%d"), FieldIndex),
			1,
			FieldIndex);
	}
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			3,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent)));

	TestTrue(
		TEXT("Three distinct cards satisfy the required three-target declaration"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("Exactly three legal targets are declared automatically"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));
	TestFalse(
		TEXT("An exact three-of-three declaration opens no picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestTrue(
		TEXT("The effect continues only after all three declarations are complete"),
		SourceAfter && SourceAfter->AttackModifier == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExcessMultiTargetCountStillPromptsTest,
	"TCG.Effects.Targeting.ForcedChoice.MoreThanRequiredStillPrompts",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGExcessMultiTargetCountStillPromptsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("ExcessTripleSource"), 0, 0);
	for (int32 FieldIndex = 0; FieldIndex < 4; ++FieldIndex)
	{
		AddBoardTopCard(
			*GameState,
			*FString::Printf(TEXT("ExcessTripleTarget%d"), FieldIndex),
			1,
			FieldIndex);
	}
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			3,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent)));

	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestTrue(
		TEXT("Four legal targets for a three-target effect require a choice"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("A mandatory excess-target picker cannot be cancelled"),
		GameState->PendingEffectTargetChoice.bCanCancel);
	TestEqual(
		TEXT("The picker exposes all four legal candidates"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num(),
		4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeclinableSoleTargetStillPromptsTest,
	"TCG.Effects.Targeting.ForcedChoice.DeclinableSoleTargetStillPrompts",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGDeclinableSoleTargetStillPromptsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("DeclinableSoleSource"), 0, 0);
	const FTCGCardInstance Target =
		AddBoardTopCard(*GameState, TEXT("DeclinableSoleTarget"), 1, 0);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			1,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent),
			true));

	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestTrue(
		TEXT("A declinable choice is still presented even with one option"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestTrue(
		TEXT("The sole optional target can be declined"),
		GameState->PendingEffectTargetChoice.bCanCancel);
	TestTrue(
		TEXT("The sole legal card is exposed"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			Target.CardInstanceId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGIncompleteMultiTargetAssignmentRejectsActivationTest,
	"TCG.Effects.Targeting.Preflight.FewerThanRequiredTargetsRejectsActivation",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGIncompleteMultiTargetAssignmentRejectsActivationTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("IncompleteTripleSource"), 0, 0);
	AddBoardTopCard(*GameState, TEXT("IncompleteTripleTarget0"), 1, 0);
	AddBoardTopCard(*GameState, TEXT("IncompleteTripleTarget1"), 1, 1);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			3,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent)));

	TestFalse(
		TEXT("Two cards cannot satisfy a mandatory three-target declaration"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestFalse(
		TEXT("The incomplete effect never enters resolution"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));
	TestFalse(
		TEXT("Rejected activation opens no partial picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestTrue(
		TEXT("The rejected activation has no result"),
		SourceAfter && SourceAfter->AttackModifier == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGNotBurningTargetFilterExcludesActiveBurnTest,
	"TCG.Effects.Targeting.Filters.NotBurningExcludesActiveBurn",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGNotBurningTargetFilterExcludesActiveBurnTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("NotBurningFilterSource"), 0, 0);
	FTCGCardInstance BurningTarget =
		AddBoardTopCard(*GameState, TEXT("AlreadyBurningTarget"), 1, 0);
	const FTCGCardInstance CleanTarget =
		AddBoardTopCard(*GameState, TEXT("CleanTarget"), 1, 1);
	FTCGCardInstance* LiveBurningTarget =
		GameState->FindCardInstance(BurningTarget.CardInstanceId);
	if (!LiveBurningTarget)
	{
		return false;
	}
	SetActiveBurn(*LiveBurningTarget);

	FTCGEffectTargetFilter Filter =
		MakeBoardFilter(ETCGEffectTargetMode::Opponent);
	Filter.bRequireNotBurning = true;
	TestFalse(
		TEXT("An active Burn status fails the Not Burning filter"),
		GameState->IsCardEligibleForEffectTarget(
			*LiveBurningTarget,
			Filter,
			0,
			Source.CardInstanceId));
	TestTrue(
		TEXT("A clean Unit passes the Not Burning filter"),
		GameState->IsCardEligibleForEffectTarget(
			CleanTarget,
			Filter,
			0,
			Source.CardInstanceId));

	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(1, Filter, true));
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestEqual(
		TEXT("The picker exposes only the non-Burning Unit"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num(),
		1);
	TestTrue(
		TEXT("The clean Unit remains eligible"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			CleanTarget.CardInstanceId));
	TestFalse(
		TEXT("The Burning Unit is excluded"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			BurningTarget.CardInstanceId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDynamicBurnCountNeedsPositiveValueTest,
	"TCG.Effects.Targeting.Preflight.DynamicBurnCountRequiresActiveBurn",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGDynamicBurnCountNeedsPositiveValueTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("DynamicBurnSource"), 0, 0);
	const FTCGCardInstance Target =
		AddBoardTopCard(*GameState, TEXT("DynamicBurnTarget"), 1, 0);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	FTCGEffectStep SelectStep;
	SelectStep.StepType = ETCGEffectStepType::SelectTarget;
	SelectStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	SelectStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectStep.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectStep.TargetFilter = MakeBoardFilter(ETCGEffectTargetMode::Opponent);
	EffectRef.Steps.Add(SelectStep);
	FTCGEffectStep BoostStep;
	BoostStep.StepType = ETCGEffectStepType::ModifyAttack;
	BoostStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BoostStep.SelectedTargetStepIndex = 0;
	BoostStep.Timing = ETCGEffectStepTiming::Resolution;
	BoostStep.ValueMode = ETCGEffectValueMode::BurningCardsOnFieldAllPlayers;
	EffectRef.Steps.Add(BoostStep);
	const FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);

	TestFalse(
		TEXT("A Burn-count boost cannot activate while no Unit is Burning"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	FTCGCardInstance* LiveSource =
		GameState->FindCardInstance(Source.CardInstanceId);
	if (!LiveSource)
	{
		return false;
	}
	SetActiveBurn(*LiveSource);
	TestTrue(
		TEXT("The same effect can activate once the Burn count is positive"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("The sole target resolves automatically once the requirement is met"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));
	const FTCGCardInstance* TargetAfter =
		GameState->FindCardInstance(Target.CardInstanceId);
	TestTrue(
		TEXT("The target gains one ATK for the one Burning Unit"),
		TargetAfter && TargetAfter->AttackModifier == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDestroyAllBurningUnitsNeedsTargetTest,
	"TCG.Effects.Targeting.Preflight.DestroyAllBurningUnitsRequiresBurningUnit",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGDestroyAllBurningUnitsNeedsTargetTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("DestroyBurningSource"), 0, 0);
	const FTCGCardInstance Target =
		AddBoardTopCard(*GameState, TEXT("DestroyBurningTarget"), 1, 0);
	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	FTCGEffectStep DestroyStep;
	DestroyStep.StepType = ETCGEffectStepType::DestroyAllBurningUnits;
	DestroyStep.TargetMode = ETCGEffectTargetMode::AnyPlayer;
	EffectRef.Steps.Add(DestroyStep);
	const FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);

	TestFalse(
		TEXT("Destroy all Burning Units does not activate as a no-op"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	FTCGCardInstance* LiveTarget =
		GameState->FindCardInstance(Target.CardInstanceId);
	if (!LiveTarget)
	{
		return false;
	}
	SetActiveBurn(*LiveTarget);
	TestTrue(
		TEXT("A Burning Unit makes the destruction effect activation-legal"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGCompleteMultiTargetBatchSubmissionTest,
	"TCG.Effects.Targeting.Submission.CompleteThreeTargetBatchResolvesWithoutAnotherConfirmation",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGCompleteMultiTargetBatchSubmissionTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("BatchTripleSource"), 0, 0);
	TArray<FGuid> ChosenTargets;
	for (int32 FieldIndex = 0; FieldIndex < 4; ++FieldIndex)
	{
		const FTCGCardInstance Target = AddBoardTopCard(
			*GameState,
			*FString::Printf(TEXT("BatchTripleTarget%d"), FieldIndex),
			1,
			FieldIndex);
		if (FieldIndex < 3)
		{
			ChosenTargets.Add(Target.CardInstanceId);
		}
	}

	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			3,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent)));
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});

	TestTrue(
		TEXT("The three-target declaration opens one pending batch"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestEqual(
		TEXT("The pending declaration reports zero of three selected initially"),
		GameState->PendingEffectTargetChoice.PreviouslySelectedCardInstanceIds.Num(),
		0);
	TestEqual(
		TEXT("The pending declaration requires three simultaneous selections"),
		GameState->PendingEffectTargetChoice.RequiredCount,
		3);
	TestTrue(
		TEXT("Submitting the complete target set is accepted as one action"),
		GameState->SubmitPendingEffectTargetChoices(0, ChosenTargets));
	TestFalse(
		TEXT("A complete target set resolves without a follow-up confirmation"),
		GameState->PendingEffectTargetChoice.bIsPending);

	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestTrue(
		TEXT("The effect resolves after the complete batch is submitted"),
		SourceAfter && SourceAfter->AttackModifier == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDuplicateMultiTargetBatchRejectedAtomicallyTest,
	"TCG.Effects.Targeting.Submission.DuplicateTargetBatchIsRejectedAtomically",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGDuplicateMultiTargetBatchRejectedAtomicallyTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("DuplicateBatchSource"), 0, 0);
	TArray<FGuid> LegalTargets;
	for (int32 FieldIndex = 0; FieldIndex < 4; ++FieldIndex)
	{
		LegalTargets.Add(AddBoardTopCard(
			*GameState,
			*FString::Printf(TEXT("DuplicateBatchTarget%d"), FieldIndex),
			1,
			FieldIndex).CardInstanceId);
	}

	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetThenBoostSourceEffect(
			3,
			MakeBoardFilter(ETCGEffectTargetMode::Opponent)));
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});

	const TArray<FGuid> IncompleteBatch{
		LegalTargets[0],
		LegalTargets[1]};
	TestFalse(
		TEXT("The complete-batch API rejects fewer than the required targets"),
		GameState->SubmitPendingEffectTargetChoices(0, IncompleteBatch));
	TestTrue(
		TEXT("An incomplete batch leaves the original declaration pending"),
		GameState->PendingEffectTargetChoice.bIsPending);

	const TArray<FGuid> DuplicateBatch{
		LegalTargets[0],
		LegalTargets[0],
		LegalTargets[1]};
	TestFalse(
		TEXT("A target cannot occupy two slots in one declaration"),
		GameState->SubmitPendingEffectTargetChoices(0, DuplicateBatch));
	TestTrue(
		TEXT("A rejected batch leaves the original declaration pending"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestEqual(
		TEXT("A rejected batch accepts no partial targets"),
		GameState->PendingEffectTargetChoice.PreviouslySelectedCardInstanceIds.Num(),
		0);

	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestTrue(
		TEXT("A rejected batch does not resolve the effect"),
		SourceAfter && SourceAfter->AttackModifier == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGOrderedSequentialTargetBatchSubmissionTest,
	"TCG.Effects.Targeting.Submission.SequentialEnemyThenAllyPreservesAuthoredMeaning",
	TCGForcedTargetSelectionTests::TestFlags)

bool FTCGOrderedSequentialTargetBatchSubmissionTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGForcedTargetSelectionTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("OrderedScorchSource"), 0, 0);
	const FTCGCardInstance Ally =
		AddBoardTopCard(*GameState, TEXT("OrderedScorchAlly"), 0, 1);
	const FTCGCardInstance Enemy =
		AddBoardTopCard(*GameState, TEXT("OrderedScorchEnemy"), 1, 0);
	AddBoardTopCard(*GameState, TEXT("OrderedScorchOtherEnemy"), 1, 1);

	FTCGCardInstance* LiveAlly =
		GameState->FindCardInstance(Ally.CardInstanceId);
	if (!LiveAlly)
	{
		return false;
	}
	LiveAlly->CurrentDefense = 2;

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

	FTCGEffectStep SelectEnemy;
	SelectEnemy.StepType = ETCGEffectStepType::SelectTarget;
	SelectEnemy.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	SelectEnemy.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectEnemy.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectEnemy.Value = 1;
	SelectEnemy.TargetFilter = MakeBoardFilter(ETCGEffectTargetMode::Opponent);
	EffectRef.Steps.Add(SelectEnemy);

	FTCGEffectStep SelectAlly = SelectEnemy;
	SelectAlly.TargetFilter = MakeBoardFilter(ETCGEffectTargetMode::Controller);
	EffectRef.Steps.Add(SelectAlly);

	FTCGEffectStep BurnEnemy;
	BurnEnemy.StepType = ETCGEffectStepType::ApplyBurn;
	BurnEnemy.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BurnEnemy.SelectedTargetStepIndex = 0;
	BurnEnemy.Timing = ETCGEffectStepTiming::Resolution;
	BurnEnemy.Value = 2;
	EffectRef.Steps.Add(BurnEnemy);

	FTCGEffectStep HealAlly;
	HealAlly.StepType = ETCGEffectStepType::HealDefense;
	HealAlly.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	HealAlly.SelectedTargetStepIndex = 1;
	HealAlly.Timing = ETCGEffectStepTiming::Resolution;
	HealAlly.Value = 1;
	EffectRef.Steps.Add(HealAlly);

	GameState->ResolveEffectChain(
		TArray<FTCGEffectChainEntry>{MakeEntry(Source, EffectRef)});
	TestTrue(
		TEXT("The first declaration offers enemy Units only"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				Enemy.CardInstanceId)
			&& !GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				Ally.CardInstanceId));
	TestTrue(
		TEXT("One enemy click completes the first one-target declaration"),
		GameState->SubmitPendingEffectTargetChoices(
			0,
			TArray<FGuid>{Enemy.CardInstanceId}));
	TestTrue(
		TEXT("The next declaration advances to allied Units only"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				Ally.CardInstanceId)
			&& !GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				Enemy.CardInstanceId));
	TestTrue(
		TEXT("One ally click completes the second one-target declaration"),
		GameState->SubmitPendingEffectTargetChoices(
			0,
			TArray<FGuid>{Ally.CardInstanceId}));
	TestFalse(
		TEXT("The ordered effect needs no separate confirmation after the ally click"),
		GameState->PendingEffectTargetChoice.bIsPending);

	const FTCGCardInstance* EnemyAfter =
		GameState->FindCardInstance(Enemy.CardInstanceId);
	const FTCGCardInstance* AllyAfter =
		GameState->FindCardInstance(Ally.CardInstanceId);
	TestTrue(
		TEXT("The first selected Unit receives Burn"),
		EnemyAfter && EnemyAfter->BurnRemainingTurns == 2);
	TestTrue(
		TEXT("The second selected Unit receives the heal"),
		AllyAfter && AllyAfter->CurrentDefense == 3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
