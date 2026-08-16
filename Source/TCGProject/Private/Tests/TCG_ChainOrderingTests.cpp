#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGChainOrderingTests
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

	FTCGCardInstance& AddBoardCard(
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
			ETCGCardLocation::Board);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(OwnerPlayerIndex, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card;
	}

	FTCGEffectChainEntry MakeBatchEntry(
		const FTCGCardInstance& SourceCard,
		const TCHAR* EffectName,
		const bool bOptional)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
		EffectRef.EffectId = FName(EffectName);
		EffectRef.bOptional = bOptional;

		FTCGEffectStep ResolutionStep;
		ResolutionStep.StepType = ETCGEffectStepType::ModifyAttack;
		ResolutionStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		ResolutionStep.Value = 1;
		ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
		EffectRef.Steps.Add(ResolutionStep);

		FTCGEffectChainEntry Entry;
		Entry.SourceCardInstanceId = SourceCard.CardInstanceId;
		Entry.TargetCardInstanceId = SourceCard.CardInstanceId;
		Entry.SourceCardDefinitionId = SourceCard.CardDefinitionId;
		Entry.ControllerPlayerIndex = SourceCard.OwnerPlayerIndex;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		Entry.bIsSimultaneousTriggerBatchEntry = true;
		Entry.bSimultaneousTriggerBatchFinalized = false;
		return Entry;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSimultaneousTriggerAPNAPChoiceTest,
	"TCG.Effects.ChainOrdering.SimultaneousTriggersUseAPNAPChoices",
	TCGChainOrderingTests::TestFlags)

bool FTCGSimultaneousTriggerAPNAPChoiceTest::RunTest(const FString& Parameters)
{
	using namespace TCGChainOrderingTests;
	FScopedTestGameState ScopedGameState;
	ATCG_GameState* GameState = ScopedGameState.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetCurrentTurnPlayer(0);
	FTCGCardInstance& TurnMandatory =
		AddBoardCard(*GameState, TEXT("APNAP_TurnMandatory"), 0, 0);
	FTCGCardInstance& TurnOptional =
		AddBoardCard(*GameState, TEXT("APNAP_TurnOptional"), 0, 1);
	FTCGCardInstance& NonTurnMandatory =
		AddBoardCard(*GameState, TEXT("APNAP_NonTurnMandatory"), 1, 0);
	FTCGCardInstance& NonTurnOptional =
		AddBoardCard(*GameState, TEXT("APNAP_NonTurnOptional"), 1, 1);

	// Deliberately scramble event input. The chooser must still begin with the
	// active player and move to the non-active player only after P0 finishes.
	TArray<FTCGEffectChainEntry> Chain;
	Chain.Add(MakeBatchEntry(NonTurnOptional, TEXT("P1_Optional"), true));
	Chain.Add(MakeBatchEntry(NonTurnMandatory, TEXT("P1_Mandatory"), false));
	Chain.Add(MakeBatchEntry(TurnOptional, TEXT("P0_Optional"), true));
	Chain.Add(MakeBatchEntry(TurnMandatory, TEXT("P0_Mandatory"), false));

	TestFalse(TEXT("The simultaneous chain pauses for ordering"),
		GameState->ResolveEffectChain(Chain));
	TestTrue(TEXT("The active player receives the first optional window"),
		GameState->PendingOptionalEffectChoice.bIsPending
		&& GameState->PendingOptionalEffectChoice.PlayerIndex == 0);
	TestEqual(TEXT("Only P0's optional is visible in P0's window"),
		GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num(), 1);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		return false;
	}

	const FGuid TurnOptionId =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
	TestTrue(TEXT("P0 accepts their optional link"),
		GameState->SubmitPendingOptionalEffectOrderChoice(0, TurnOptionId, false));
	TestTrue(TEXT("The chooser advances to the non-active player"),
		GameState->PendingOptionalEffectChoice.bIsPending
		&& GameState->PendingOptionalEffectChoice.PlayerIndex == 1);
	TestEqual(TEXT("Only P1's optional is visible in P1's window"),
		GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num(), 1);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		return false;
	}

	const FGuid NonTurnOptionId =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
	TestTrue(TEXT("P1 accepts their optional link"),
		GameState->SubmitPendingOptionalEffectOrderChoice(1, NonTurnOptionId, false));
	TestFalse(TEXT("Accepted APNAP optionals do not prompt a second time"),
		GameState->PendingOptionalEffectChoice.bIsPending);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGResonateOnPlayAcceptanceTest,
	"TCG.Effects.ChainOrdering.ResonateOnPlayOrderingAcceptsOptionals",
	TCGChainOrderingTests::TestFlags)

bool FTCGResonateOnPlayAcceptanceTest::RunTest(const FString& Parameters)
{
	using namespace TCGChainOrderingTests;
	FScopedTestGameState ScopedGameState;
	ATCG_GameState* GameState = ScopedGameState.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetCurrentTurnPlayer(0);
	FTCGCardInstance& First =
		AddBoardCard(*GameState, TEXT("InheritedOnPlay_First"), 0, 0);
	FTCGCardInstance& Second =
		AddBoardCard(*GameState, TEXT("InheritedOnPlay_Second"), 0, 1);
	TArray<FTCGEffectChainEntry> Chain;
	Chain.Add(MakeBatchEntry(First, TEXT("Inherited_First"), true));
	Chain.Add(MakeBatchEntry(Second, TEXT("Inherited_Second"), true));

	TestFalse(TEXT("Resonate On Play links pause for required ordering"),
		GameState->ResolveEffectChain(Chain));
	TestTrue(TEXT("The Resonate On Play ordering window is open"),
		GameState->PendingOptionalEffectChoice.bIsPending);
	TestTrue(TEXT("Optional inherited links may still be declined"),
		GameState->PendingOptionalEffectChoice.bCanDecline);

	for (int32 ChoiceIndex = 0; ChoiceIndex < 2; ++ChoiceIndex)
	{
		if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.IsEmpty())
		{
			AddError(TEXT("Expected another Resonate On Play ordering option."));
			return false;
		}
		const FGuid OptionId =
			GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
		TestTrue(TEXT("The Resonate On Play link is ordered"),
			GameState->SubmitPendingOptionalEffectOrderChoice(0, OptionId, false));
	}

	TestFalse(TEXT("Ordered optional On Play links resolve without a second prompt"),
		GameState->PendingOptionalEffectChoice.bIsPending);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMandatoryAPNAPOrderingTest,
	"TCG.Effects.ChainOrdering.MultipleMandatoryTriggersUseTurnPlayerPriority",
	TCGChainOrderingTests::TestFlags)

bool FTCGMandatoryAPNAPOrderingTest::RunTest(const FString& Parameters)
{
	using namespace TCGChainOrderingTests;
	FScopedTestGameState ScopedGameState;
	ATCG_GameState* GameState = ScopedGameState.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetCurrentTurnPlayer(0);
	const FTCGCardInstance TurnMandatoryA =
		AddBoardCard(*GameState, TEXT("MandatoryAPNAP_TurnA"), 0, 0);
	const FTCGCardInstance TurnMandatoryB =
		AddBoardCard(*GameState, TEXT("MandatoryAPNAP_TurnB"), 0, 1);
	const FTCGCardInstance NonTurnMandatory =
		AddBoardCard(*GameState, TEXT("MandatoryAPNAP_NonTurn"), 1, 0);
	const FTCGCardInstance TurnOptional =
		AddBoardCard(*GameState, TEXT("MandatoryAPNAP_TurnOptional"), 0, 2);

	TArray<FTCGEffectChainEntry> Chain;
	Chain.Add(MakeBatchEntry(NonTurnMandatory, TEXT("P1_Mandatory"), false));
	Chain.Add(MakeBatchEntry(TurnOptional, TEXT("P0_Optional"), true));
	Chain.Add(MakeBatchEntry(TurnMandatoryB, TEXT("P0_Mandatory_B"), false));
	Chain.Add(MakeBatchEntry(TurnMandatoryA, TEXT("P0_Mandatory_A"), false));

	TestFalse(TEXT("The simultaneous event pauses for mandatory ordering"),
		GameState->ResolveEffectChain(Chain));
	TestTrue(TEXT("The turn player orders their mandatory effects first"),
		GameState->PendingOptionalEffectChoice.bIsPending
		&& GameState->PendingOptionalEffectChoice.bOrderingRequiredEffects
		&& GameState->PendingOptionalEffectChoice.PlayerIndex == 0
		&& GameState->PendingOptionalEffectChoice.EligibleEffectIds.Num() == 2);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 2)
	{
		return false;
	}

	const FGuid FirstMandatoryOption =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[1];
	TestTrue(TEXT("The turn player assigns their chosen mandatory effect Chain Link 1"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			0,
			FirstMandatoryOption,
			false));
	TestTrue(TEXT("The turn player's remaining mandatory effect must also be placed"),
		GameState->PendingOptionalEffectChoice.bOrderingRequiredEffects
		&& GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() == 1);
	if (GameState->PendingOptionalEffectChoice.EligibleOptionIds.Num() != 1)
	{
		return false;
	}

	const FGuid SecondMandatoryOption =
		GameState->PendingOptionalEffectChoice.EligibleOptionIds[0];
	TestTrue(TEXT("The second turn-player mandatory effect becomes Chain Link 2"),
		GameState->SubmitPendingOptionalEffectOrderChoice(
			0,
			SecondMandatoryOption,
			false));
	TestTrue(TEXT("The non-turn singleton is fixed at Chain 3 before optionals open"),
		GameState->PendingOptionalEffectChoice.bIsPending
		&& !GameState->PendingOptionalEffectChoice.bOrderingRequiredEffects
		&& GameState->PendingOptionalEffectChoice.PlayerIndex == 0
		&& GameState->PendingOptionalEffectChoice.MandatoryChainLinkCount == 3
		&& GameState->PendingOptionalEffectChoice.EligibleEffectIds.Num() == 1
		&& GameState->PendingOptionalEffectChoice.EligibleEffectIds[0]
			== TEXT("P0_Optional"));

	TestTrue(TEXT("The optional group may be declined after all mandatory links"),
		GameState->SubmitPendingOptionalEffectOrderChoice(0, FGuid(), true));
	TestFalse(TEXT("The completed chain leaves no ordering prompt"),
		GameState->PendingOptionalEffectChoice.bIsPending);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
