#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "Engine/World.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGWardRuleTests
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
				return nullptr;
			}

			// Keep End Phase parked during tests that finish Player 1's action turn.
			GameState->CardsDrawnPerPlayerAtRoundStart = 0;
			GameState->RoundDrawPhasePresentationSeconds = 0.0f;
			GameState->RoundEndPresentationSeconds = 60.0f;
			return GameState;
		}

		FTestWorldWrapper TestWorld;
	};

	void StageActionTurn(ATCG_GameState& GameState, const int32 PlayerIndex)
	{
		GameState.SetPhase(ETCGMatchPhase::Placement);
		GameState.PlacementStepIndex = PlayerIndex;
		GameState.SetCurrentTurnPlayer(PlayerIndex);
	}

	void TickPresentationBarrier(UWorld& World, const float DurationSeconds)
	{
		// Promote timers in a fresh automation world, then advance the same
		// presentation clock that gates Ward assessment in a live match.
		++GFrameCounter;
		World.Tick(LEVELTICK_All, 0.0f);
		const int32 TickCount = FMath::Max(1, FMath::CeilToInt(DurationSeconds / 0.25f));
		for (int32 TickIndex = 0; TickIndex < TickCount; ++TickIndex)
		{
			++GFrameCounter;
			World.Tick(LEVELTICK_All, 0.25f);
		}
	}

	FGuid AddBoardUnit(
		ATCG_GameState& GameState,
		const FName DefinitionId,
		const int32 PlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			DefinitionId,
			ETCGCardElement::Fire,
			1,
			PlayerIndex,
			ETCGCardLocation::Board,
			1,
			2);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		Card.LocationIndex = 0;
		return Card.CardInstanceId;
	}

	void AddDeckCards(
		ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const int32 Count,
		const TCHAR* DefinitionPrefix)
	{
		for (int32 CardIndex = 0; CardIndex < Count; ++CardIndex)
		{
			GameState.AddCardInstance(
				FName(*FString::Printf(TEXT("%s%d"), DefinitionPrefix, CardIndex)),
				ETCGCardElement::Fire,
				1,
				PlayerIndex,
				ETCGCardLocation::Deck,
				1,
				2);
		}
	}

	void AddExtraDeckCards(
		ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const int32 Count,
		const TCHAR* DefinitionPrefix)
	{
		for (int32 CardIndex = 0; CardIndex < Count; ++CardIndex)
		{
			GameState.AddCardInstance(
				FName(*FString::Printf(TEXT("%s%d"), DefinitionPrefix, CardIndex)),
				ETCGCardElement::Water,
				1,
				PlayerIndex,
				ETCGCardLocation::ExtraDeck,
				1,
				1);
		}
	}

	int32 CountCards(
		ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const ETCGCardLocation Location)
	{
		TArray<FTCGCardInstance> Cards;
		GameState.GetCardsInLocation(PlayerIndex, Location, Cards);
		return Cards.Num();
	}

	void MarkPlayerTurnCompleted(
		ATCG_GameState& GameState,
		const int32 PlayerIndex)
	{
		(void)GameState.ApplyEmptyBoardWardLossAfterTurn(PlayerIndex);
		GameState.ActionTurnSerial++;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardOpeningTurnCannotChallengeUnstartedOpponentTest,
	"TCG.Ward.OpeningTurnCannotChallengeUnstartedOpponent",
	TCGWardRuleTests::TestFlags)

bool FTCGWardOpeningTurnCannotChallengeUnstartedOpponentTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddDeckCards(*GameState, 1, 2, TEXT("OpeningSafeDeck"));
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("Opening Player 0 can end the staged action turn"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("Player 1 keeps all Ward before completing a turn"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints);
	TestEqual(TEXT("Player 1 receives only the ordinary incoming-turn Aether grant"),
		GameState->GetMaximumAether(1), 1);
	TestEqual(TEXT("Player 1 current Aether has no Ward-break reward"),
		GameState->GetCurrentAether(1), 1);
	TestEqual(TEXT("Player 1 has no permanent Ward-break Aether bonus"),
		GameState->Player1Aether.WardBreakMaximumBonus, 0);
	TestEqual(TEXT("Opening Player 0 is now recorded as having completed a turn"),
		GameState->Player0Aether.ActionTurnsCompleted, 1);
	TestEqual(TEXT("Player 1 has not yet completed an action turn"),
		GameState->Player1Aether.ActionTurnsCompleted, 0);
	TestEqual(TEXT("No Ward-break card is drawn"),
		CountCards(*GameState, 1, ETCGCardLocation::Hand), 0);
	TestEqual(TEXT("The deck is untouched"),
		CountCards(*GameState, 1, ETCGCardLocation::Deck), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardBreakRewardExactlyOnceTest,
	"TCG.Ward.BreakRewardsAetherAndDrawExactlyOnce",
	TCGWardRuleTests::TestFlags)

bool FTCGWardBreakRewardExactlyOnceTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddDeckCards(*GameState, 1, 2, TEXT("WardRewardDeck"));
	AddExtraDeckCards(*GameState, 1, 2, TEXT("WardRewardExtra"));
	GameState->RefreshAetherForPlacementTurn(0);
	GameState->RefreshAetherForPlacementTurn(1);
	TestTrue(TEXT("The challenged player can be marked as having completed a turn"),
		!GameState->ApplyEmptyBoardWardLossAfterTurn(1));
	GameState->ActionTurnSerial++;
	TestTrue(TEXT("Overcharge setup succeeds"), GameState->GainAether(1, 3));
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("An eligible empty field loses one Ward"),
		GameState->ApplyEmptyBoardWardLossAfterTurn(0));
	TestEqual(TEXT("Ward decreases exactly once"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints - 1);
	TestEqual(TEXT("Maximum Aether gains exactly one"),
		GameState->GetMaximumAether(1), 2);
	TestEqual(TEXT("Current Aether preserves overcharge and gains exactly one"),
		GameState->GetCurrentAether(1), 5);
	TestTrue(TEXT("Ward loss opens the Extra Deck selection"),
		GameState->HasPendingExtraDeckToHandChoice());
	TestEqual(TEXT("The Main Deck is not drawn from"),
		CountCards(*GameState, 1, ETCGCardLocation::Deck), 2);
	TestEqual(TEXT("No card enters hand before selection"),
		CountCards(*GameState, 1, ETCGCardLocation::Hand), 0);
	TArray<FGuid> RewardOptions;
	GameState->GetPendingExtraDeckToHandChoiceOptions(RewardOptions);
	TestEqual(TEXT("Both remaining Extra Deck cards are options"), RewardOptions.Num(), 2);
	TestTrue(TEXT("The chosen reward moves to hand"),
		RewardOptions.Num() == 2
			&& GameState->SubmitExtraDeckToHandChoice(1, RewardOptions[0]));
	TestEqual(TEXT("Exactly one selected card enters hand"),
		CountCards(*GameState, 1, ETCGCardLocation::Hand), 1);
	TestEqual(TEXT("Exactly one card remains in the Extra Deck"),
		CountCards(*GameState, 1, ETCGCardLocation::ExtraDeck), 1);

	TestFalse(TEXT("Re-entry for the same ending player and round is rejected"),
		GameState->ApplyEmptyBoardWardLossAfterTurn(0));
	TestEqual(TEXT("Duplicate assessment cannot remove another Ward"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints - 1);
	TestEqual(TEXT("Duplicate assessment cannot add maximum Aether"),
		GameState->GetMaximumAether(1), 2);
	TestEqual(TEXT("Duplicate assessment cannot add current Aether"),
		GameState->GetCurrentAether(1), 5);
	TestEqual(TEXT("Duplicate assessment cannot add another reward"),
		CountCards(*GameState, 1, ETCGCardLocation::Hand), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardRewardWaitsForPresentationTest,
	"TCG.Ward.ExtraDeckRewardWaitsForPresentation",
	TCGWardRuleTests::TestFlags)

bool FTCGWardRewardWaitsForPresentationTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddExtraDeckCards(*GameState, 1, 2, TEXT("DeferredWardReward"));
	MarkPlayerTurnCompleted(*GameState, 1);
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("The live End Turn is accepted"), GameState->EndPlayerTurn(0));
	TestEqual(TEXT("Ward damage is committed before its presentation"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints - 1);
	TestFalse(TEXT("The Extra Deck choice does not cover the Ward cue"),
		GameState->HasPendingExtraDeckToHandChoice());

	TickPresentationBarrier(*Fixture.TestWorld.GetTestWorld(), 2.0f);
	TestTrue(TEXT("The Extra Deck choice opens after the Ward cue finishes"),
		GameState->HasPendingExtraDeckToHandChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGNonFinalLethalWardEndTurnAcceptedTest,
	"TCG.Ward.NonFinalLethalEndTurnIsAccepted",
	TCGWardRuleTests::TestFlags)

bool FTCGNonFinalLethalWardEndTurnAcceptedTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	MarkPlayerTurnCompleted(*GameState, 1);
	GameState->Player1WardPoints = 1;
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("A lethal non-final End Turn is still reported as accepted"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("The challenged player's final Ward breaks"),
		GameState->GetCurrentWard(1), 0);
	TestTrue(TEXT("The successful End Turn ends the match"),
		GameState->MatchResult == ETCGMatchResult::Player0Wins);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardBreakEmptyDeckStillRewardsAetherTest,
	"TCG.Ward.EmptyDeckStillRewardsAether",
	TCGWardRuleTests::TestFlags)

bool FTCGWardBreakEmptyDeckStillRewardsAetherTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->RefreshAetherForPlacementTurn(0);
	GameState->RefreshAetherForPlacementTurn(1);
	TestFalse(TEXT("Player 1's first completed turn does not hit unstarted Player 0"),
		GameState->ApplyEmptyBoardWardLossAfterTurn(1));
	GameState->ActionTurnSerial++;
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("Ward still breaks with an empty Extra Deck"),
		GameState->ApplyEmptyBoardWardLossAfterTurn(0));
	TestEqual(TEXT("Maximum Aether reward does not depend on drawing"),
		GameState->GetMaximumAether(1), 2);
	TestEqual(TEXT("Current Aether reward does not depend on drawing"),
		GameState->GetCurrentAether(1), 2);
	TestEqual(TEXT("No card appears when the Extra Deck is empty"),
		CountCards(*GameState, 1, ETCGCardLocation::Hand), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardBreakBonusPersistsThroughRefreshTest,
	"TCG.Ward.AetherMaximumBonusPersistsThroughRefresh",
	TCGWardRuleTests::TestFlags)

bool FTCGWardBreakBonusPersistsThroughRefreshTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->RefreshAetherForPlacementTurn(0);
	GameState->RefreshAetherForPlacementTurn(1);
	MarkPlayerTurnCompleted(*GameState, 1);
	TestTrue(TEXT("The eligible empty player loses one Ward"),
		GameState->ApplyEmptyBoardWardLossAfterTurn(0));
	TestEqual(TEXT("The first Ward break raises the initial pool to 2/2"),
		GameState->GetCurrentAether(1), 2);
	TestEqual(TEXT("The first Ward break raises maximum to two"),
		GameState->GetMaximumAether(1), 2);

	GameState->RefreshAetherForPlacementTurn(1);
	TestEqual(TEXT("The next turn adds the new 3 maximum to the existing 2 current"),
		GameState->GetCurrentAether(1), 5);
	TestEqual(TEXT("The permanent bonus remains in the next turn-start grant"),
		GameState->GetMaximumAether(1), 3);
	GameState->RefreshAetherForPlacementTurn(1);
	TestEqual(TEXT("The following turn adds the 4 maximum without removing carried Aether"),
		GameState->GetCurrentAether(1), 9);
	TestEqual(TEXT("Base progression caps at three without capping Ward bonuses"),
		GameState->GetMaximumAether(1), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardPlayerZeroEndTurnChecksPlayerOneTest,
	"TCG.Ward.PlayerZeroEndTurnChecksPlayerOne",
	TCGWardRuleTests::TestFlags)

bool FTCGWardPlayerZeroEndTurnChecksPlayerOneTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddBoardUnit(*GameState, TEXT("WardPlayerZeroUnit"), 0, 0);
	MarkPlayerTurnCompleted(*GameState, 1);
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("Player 0 can end the staged action turn"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("The ending player is not charged"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints);
	TestEqual(TEXT("Empty challenged Player 1 loses exactly one Ward"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints - 1);
	TestTrue(TEXT("The first Ward loss leaves the match active"),
		GameState->MatchResult == ETCGMatchResult::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardOccupiedBoardIsSafeTest,
	"TCG.Ward.OccupiedChallengedBoardIsSafe",
	TCGWardRuleTests::TestFlags)

bool FTCGWardOccupiedBoardIsSafeTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddBoardUnit(*GameState, TEXT("WardSafePlayer0Unit"), 0, 0);
	AddBoardUnit(*GameState, TEXT("WardSafePlayer1Unit"), 1, 3);
	MarkPlayerTurnCompleted(*GameState, 1);
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("Player 0 can end the staged action turn"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("Player 0 keeps every Ward"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints);
	TestEqual(TEXT("An occupied challenged board loses no Ward"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints);
	TestTrue(TEXT("No winner is declared"),
		GameState->MatchResult == ETCGMatchResult::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardMirroredPlayerOneEndTurnTest,
	"TCG.Ward.PlayerOneEndTurnChecksPlayerZero",
	TCGWardRuleTests::TestFlags)

bool FTCGWardMirroredPlayerOneEndTurnTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddBoardUnit(*GameState, TEXT("WardMirroredPlayer1Unit"), 1, 0);
	MarkPlayerTurnCompleted(*GameState, 0);
	StageActionTurn(*GameState, 1);

	TestTrue(TEXT("Player 1 can end the staged action turn"),
		GameState->EndPlayerTurn(1));
	TestEqual(TEXT("Player 0 loses one Ward for its empty board"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints - 1);
	TestEqual(TEXT("Player 1 is not checked at the end of its own turn"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints);
	TestTrue(TEXT("The first Ward loss does not end the match"),
		GameState->MatchResult == ETCGMatchResult::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardThirdLossEndsMatchTest,
	"TCG.Ward.ThirdLossEndsMatch",
	TCGWardRuleTests::TestFlags)

bool FTCGWardThirdLossEndsMatchTest::RunTest(const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	AddBoardUnit(*GameState, TEXT("WardThreeStrikePlayer0Unit"), 0, 0);
	AddExtraDeckCards(*GameState, 1, ATCG_GameState::ExtraDeckSize, TEXT("WardFinalRewardExtra"));
	GameState->RefreshAetherForPlacementTurn(1);
	MarkPlayerTurnCompleted(*GameState, 1);

	for (int32 LossNumber = 1; LossNumber <= ATCG_GameState::StartingWardPoints; ++LossNumber)
	{
		if (LossNumber > 1)
		{
			GameState->RoundNumber++;
		}
		StageActionTurn(*GameState, 0);
		TestTrue(
			*FString::Printf(TEXT("Empty-board Ward loss %d is assessed"), LossNumber),
			GameState->ApplyEmptyBoardWardLossAfterTurn(0));
		TestEqual(
			*FString::Printf(TEXT("Ward total after loss %d"), LossNumber),
			GameState->GetCurrentWard(1),
			ATCG_GameState::StartingWardPoints - LossNumber);
		TestEqual(
			*FString::Printf(TEXT("Maximum Aether reward after loss %d"), LossNumber),
			GameState->GetMaximumAether(1),
			1 + LossNumber);
		TestEqual(
			*FString::Printf(TEXT("Current Aether reward after loss %d"), LossNumber),
			GameState->GetCurrentAether(1),
			1 + LossNumber);
		if (LossNumber < ATCG_GameState::StartingWardPoints)
		{
			TArray<FGuid> RewardOptions;
			GameState->GetPendingExtraDeckToHandChoiceOptions(RewardOptions);
			TestTrue(TEXT("A nonlethal Ward break offers an Extra Deck reward"),
				!RewardOptions.IsEmpty());
			if (!RewardOptions.IsEmpty())
			{
				TestTrue(TEXT("The Ward reward can be selected"),
					GameState->SubmitExtraDeckToHandChoice(1, RewardOptions[0]));
			}
		}
		TestEqual(
			*FString::Printf(TEXT("Ward reward hand count after loss %d"), LossNumber),
			CountCards(*GameState, 1, ETCGCardLocation::Hand),
			FMath::Min(LossNumber, ATCG_GameState::StartingWardPoints - 1));
		GameState->ActionTurnSerial++;

		if (LossNumber < ATCG_GameState::StartingWardPoints)
		{
			TestTrue(TEXT("The first two Ward losses leave the match active"),
				GameState->MatchResult == ETCGMatchResult::None);
			TestFalse(TEXT("The first two Ward losses do not enter Game Over"),
				GameState->CurrentPhase == ETCGMatchPhase::GameOver);
		}
	}

	TestTrue(TEXT("The third loss awards Player 0 the match"),
		GameState->MatchResult == ETCGMatchResult::Player0Wins);
	TestTrue(TEXT("Reaching zero Wards enters Game Over"),
		GameState->CurrentPhase == ETCGMatchPhase::GameOver);
	TestEqual(TEXT("The winning player retains all Wards"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardAlternatingRoundsAssessBothDirectionsTest,
	"TCG.Ward.AlternatingRoundsAssessBothDirections",
	TCGWardRuleTests::TestFlags)

bool FTCGWardAlternatingRoundsAssessBothDirectionsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->RoundNumber = 1;
	GameState->ActionTurnSerial = 1;
	GameState->TurnNumber = 1;
	GameState->RoundEndPresentationSeconds = 0.0f;
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("Round 1 Player 0 can end the opening action turn"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("Opening grace protects Player 1 before its first completed turn"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints);
	TestEqual(TEXT("The live flow advances to Player 1"),
		GameState->CurrentTurnPlayerIndex, 1);

	TestTrue(TEXT("Round 1 Player 1 can end the final action turn"),
		GameState->EndPlayerTurn(1));
	TestEqual(TEXT("Player 1's final action challenges empty Player 0"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints - 1);

	// Let the Ward cue and normal round transition finish. Crucially, the next
	// assessment is still identified by round/ending player rather than the older
	// action-turn serial guard.
	TickPresentationBarrier(*Fixture.TestWorld.GetTestWorld(), 3.0f);
	TestEqual(TEXT("The next live round is Round 2"),
		GameState->RoundNumber, 2);
	TestEqual(TEXT("Round 2 opens with Player 0's action turn"),
		GameState->CurrentTurnPlayerIndex, 0);
	TestTrue(TEXT("Round 2 Player 0 can end its consecutive live action turn"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("Player 0's next-round action challenges empty Player 1"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints - 1);
	TestEqual(TEXT("The ending Player 0 is not charged by its own assessment"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints - 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardBothBoardsEmptyChallengesOpponentOnlyTest,
	"TCG.Ward.BothBoardsEmptyChallengesOpponentOnly",
	TCGWardRuleTests::TestFlags)

bool FTCGWardBothBoardsEmptyChallengesOpponentOnlyTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	MarkPlayerTurnCompleted(*GameState, 1);
	StageActionTurn(*GameState, 0);
	TestTrue(TEXT("Player 0 can end with both boards empty"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("Only challenged Player 1 loses a Ward"),
		GameState->GetCurrentWard(1), ATCG_GameState::StartingWardPoints - 1);
	TestEqual(TEXT("Ending Player 0 does not lose a Ward in the same check"),
		GameState->GetCurrentWard(0), ATCG_GameState::StartingWardPoints);
	TestTrue(TEXT("Both empty boards no longer cause an immediate draw"),
		GameState->MatchResult == ETCGMatchResult::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWardEndPhaseEffectsResolveBeforeAssessmentTest,
	"TCG.Ward.EndPhaseEffectsResolveBeforeEmptyBoardAssessment",
	TCGWardRuleTests::TestFlags)

bool FTCGWardEndPhaseEffectsResolveBeforeAssessmentTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGWardRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	// Player 1's End Phase effect removes Player 0's final Unit. Ward must inspect
	// the resulting board, not the occupied board that existed when End Turn was
	// accepted.
	UTCG_CardDefinition* EndPhaseSourceDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	EndPhaseSourceDefinition->CardDefinitionId = TEXT("WardEndPhaseSource");
	EndPhaseSourceDefinition->DisplayName = FText::FromString(TEXT("Ward End Phase Source"));
	EndPhaseSourceDefinition->Element = ETCGCardElement::Fire;
	EndPhaseSourceDefinition->Cost = 1;
	EndPhaseSourceDefinition->BaseAttack = 1;
	EndPhaseSourceDefinition->BaseDefense = 2;

	FTCGEffectStep LethalDamageStep;
	LethalDamageStep.StepType = ETCGEffectStepType::DealDamage;
	LethalDamageStep.TargetMode = ETCGEffectTargetMode::OppositeZoneUnit;
	LethalDamageStep.Value = 99;

	FTCGCardEffectRef EndPhaseEffect;
	EndPhaseEffect.DisplayName = FText::FromString(TEXT("End Phase Lethal"));
	EndPhaseEffect.Trigger = ETCGEffectTrigger::OnEndPhase;
	EndPhaseEffect.EffectId = TEXT("Test_EndPhaseLethal");
	EndPhaseEffect.Steps.Add(LethalDamageStep);
	EndPhaseSourceDefinition->Effects.Add(EndPhaseEffect);
	GameState->DebugCardDefinitions.Add(EndPhaseSourceDefinition);

	const int32 SourceFieldIndex = 0;
	const int32 TargetFieldIndex =
		ATCG_GameState::GetOpposingFieldZoneIndex(SourceFieldIndex);
	const FGuid TargetCardId = AddBoardUnit(
		*GameState,
		TEXT("WardEndPhaseTarget"),
		0,
		TargetFieldIndex);
	FTCGCardInstance* SourceCard = GameState->AddCardInstanceFromDefinition(
		EndPhaseSourceDefinition,
		1,
		ETCGCardLocation::Board);
	if (!SourceCard)
	{
		AddError(TEXT("Unable to add the End Phase effect source."));
		return false;
	}
	SourceCard->ZoneId = ATCG_GameState::GetFieldZoneId(1, SourceFieldIndex);
	SourceCard->StackId = FGuid::NewGuid();
	SourceCard->StackIndex = 0;
	SourceCard->LocationIndex = 0;

	// Player 0 must have completed a turn before its Ward can be challenged.
	MarkPlayerTurnCompleted(*GameState, 0);
	StageActionTurn(*GameState, 1);

	TestTrue(TEXT("Player 1 can end the staged final action turn"),
		GameState->EndPlayerTurn(1));
	TickPresentationBarrier(*Fixture.TestWorld.GetTestWorld(), 8.0f);
	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardId);
	TestTrue(TEXT("The End Phase effect resolves before transition"),
		TargetCard && TargetCard->Location == ETCGCardLocation::Graveyard);
	TestEqual(TEXT("Ward assesses the board after the lethal End Phase effect"),
		GameState->GetCurrentWard(0),
		ATCG_GameState::StartingWardPoints - 1);
	TestEqual(TEXT("The ending player is not charged"),
		GameState->GetCurrentWard(1),
		ATCG_GameState::StartingWardPoints);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
