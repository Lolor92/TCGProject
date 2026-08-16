#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "Engine/World.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGActionTurnFlowTests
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

	void StageActionTurn(ATCG_GameState& GameState, const int32 PlayerIndex)
	{
		GameState.SetPhase(ETCGMatchPhase::Placement);
		GameState.PlacementStepIndex = PlayerIndex;
		GameState.SetCurrentTurnPlayer(PlayerIndex);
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
			10);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		Card.LocationIndex = 0;
		return Card.CardInstanceId;
	}

	void TickActionPresentation(UWorld& World)
	{
		// A fresh automation world has not ticked its timer manager yet, so first
		// promote pending timers, then advance the attack and result frames.
		++GFrameCounter;
		World.Tick(LEVELTICK_All, 0.0f);
		for (int32 PresentationFrame = 0; PresentationFrame < 4; ++PresentationFrame)
		{
			++GFrameCounter;
			World.Tick(LEVELTICK_All, 0.50f);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExplicitEndTurnAlternatesPlayerTest,
	"TCG.TurnFlow.ExplicitEndTurnAlternatesPlayer",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGExplicitEndTurnAlternatesPlayerTest::RunTest(const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("Player 0 may explicitly end the open action turn"),
		GameState->CanPlayerEndTurn(0));
	TestTrue(TEXT("Player 0's End Turn request commits"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("The next action turn belongs to Player 1"),
		GameState->CurrentTurnPlayerIndex, 1);
	TestEqual(TEXT("The action-turn cursor advances exactly once"),
		GameState->PlacementStepIndex, 1);
	TestEqual(TEXT("The monotonic turn serial advances exactly once"),
		GameState->ActionTurnSerial, 2);
	TestTrue(TEXT("The match remains in the unified Main Phase"),
		GameState->CurrentPhase == ETCGMatchPhase::Placement);
	TestFalse(TEXT("The player who just ended cannot act again"),
		GameState->CanPlayerEndTurn(0));
	TestTrue(TEXT("Player 1 can choose when to end their action turn"),
		GameState->CanPlayerEndTurn(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSurvivingDefensePersistsAcrossTurnsTest,
	"TCG.TurnFlow.EndTurn.SurvivingDefensePersistsAcrossTurns",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGSurvivingDefensePersistsAcrossTurnsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	StageActionTurn(*GameState, 0);

	const FGuid Player0UnitId = AddBoardUnit(
		*GameState, TEXT("PersistentDamagePlayer0Unit"), 0, 0);
	const FGuid Player1UnitId = AddBoardUnit(
		*GameState, TEXT("PersistentDamagePlayer1Unit"), 1, 3);
	FTCGCardInstance* Player0Unit = GameState->FindCardInstance(Player0UnitId);
	FTCGCardInstance* Player1Unit = GameState->FindCardInstance(Player1UnitId);
	TestNotNull(TEXT("The outgoing player's surviving Unit is staged"), Player0Unit);
	TestNotNull(TEXT("The opponent's surviving Unit is staged"), Player1Unit);
	if (!Player0Unit || !Player1Unit)
	{
		return false;
	}

	Player0Unit->CurrentDefense = 4;
	Player1Unit->CurrentDefense = 6;
	TestTrue(TEXT("The outgoing player commits the non-final End Turn"),
		GameState->EndPlayerTurn(0));

	TestEqual(TEXT("The outgoing player's damage persists after their End Turn"),
		GameState->FindCardInstance(Player0UnitId)->CurrentDefense,
		4);
	TestEqual(TEXT("The opponent's existing damage also persists"),
		GameState->FindCardInstance(Player1UnitId)->CurrentDefense,
		6);
	TestEqual(TEXT("The outgoing player's Unit remains on the Board"),
		GameState->FindCardInstance(Player0UnitId)->Location,
		ETCGCardLocation::Board);
	TestEqual(TEXT("The opponent's Unit remains on the Board"),
		GameState->FindCardInstance(Player1UnitId)->Location,
		ETCGCardLocation::Board);

	TestEqual(TEXT("The next player begins without a DEF-restoration presentation"),
		GameState->CurrentTurnPlayerIndex,
		1);

	TestTrue(TEXT("The second player commits the round's final End Turn"),
		GameState->EndPlayerTurn(1));
	TestEqual(TEXT("Player 0's damaged DEF persists through the full End Phase"),
		GameState->FindCardInstance(Player0UnitId)->CurrentDefense,
		4);
	TestEqual(TEXT("Player 1's damaged DEF persists through the full End Phase"),
		GameState->FindCardInstance(Player1UnitId)->CurrentDefense,
		6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGLethalBurnPersistsThroughEndTurnTest,
	"TCG.TurnFlow.EndTurn.LethalBurnPersistsThroughEndTurn",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGLethalBurnPersistsThroughEndTurnTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	StageActionTurn(*GameState, 0);

	AddBoardUnit(*GameState, TEXT("EndTurnBurnSource"), 0, 0);
	const FGuid BurnTargetId = AddBoardUnit(
		*GameState, TEXT("EndTurnBurnTarget"), 1, 3);
	FTCGCardInstance* BurnTarget = GameState->FindCardInstance(BurnTargetId);
	TestNotNull(TEXT("The lethal Burn target is staged"), BurnTarget);
	if (!BurnTarget)
	{
		return false;
	}

	BurnTarget->CurrentDefense = 1;
	TestTrue(TEXT("Default Burn is applied before End Turn"),
		GameState->ApplyBurnToCard(BurnTargetId));
	TestTrue(TEXT("The outgoing player commits End Turn with lethal Burn pending"),
		GameState->EndPlayerTurn(0));

	BurnTarget = GameState->FindCardInstance(BurnTargetId);
	TestNotNull(TEXT("The destroyed Burn target remains queryable in its Graveyard"),
		BurnTarget);
	if (!BurnTarget)
	{
		return false;
	}
	TestEqual(TEXT("Burn commits lethal DEF during End Turn"),
		BurnTarget->CurrentDefense,
		0);
	TestEqual(TEXT("Lethal Burn moves the Unit to the Graveyard"),
		BurnTarget->Location,
		ETCGCardLocation::Graveyard);
	bool bFoundLethalBurnPresentation = false;
	for (const FTCGCardPresentationEvent& Event :
		GameState->GetDebugCardPresentationEvents())
	{
		if (Event.Kind != ETCGCardPresentationKind::StatChangeBatch)
		{
			continue;
		}

		bFoundLethalBurnPresentation = Event.StatChanges.ContainsByPredicate(
			[BurnTargetId](const FTCGCardStatChangePresentationSnapshot& Snapshot)
			{
				return Snapshot.CardInstanceId == BurnTargetId
					&& Snapshot.BurnTickDamage == 1
					&& Snapshot.bLethal;
			});
		if (bFoundLethalBurnPresentation)
		{
			break;
		}
	}
	TestTrue(TEXT("The lethal presentation records the default one Burn damage"),
		bFoundLethalBurnPresentation);
	TestEqual(TEXT("Moving to the Graveyard clears transient Burn presentation state"),
		BurnTarget->LastBurnTickDamage,
		0);

	// Advance past the Burn/stat/death cues and every deferred End Turn continuation.
	// The dead card must remain dead after every deferred End Turn stage runs.
	TickActionPresentation(*Fixture.TestWorld.GetTestWorld());
	TickActionPresentation(*Fixture.TestWorld.GetTestWorld());
	BurnTarget = GameState->FindCardInstance(BurnTargetId);
	TestEqual(TEXT("A lethal Burn target remains at zero DEF"),
		BurnTarget->CurrentDefense,
		0);
	TestEqual(TEXT("The lethal Burn target remains in the Graveyard"),
		BurnTarget->Location,
		ETCGCardLocation::Graveyard);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGActionRoundEndsAfterBothPlayersTest,
	"TCG.TurnFlow.RoundEndsOnlyAfterBothPlayersEnd",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGActionRoundEndsAfterBothPlayersTest::RunTest(const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	GameState->RoundEndPresentationSeconds = 60.0f;
	StageActionTurn(*GameState, 0);
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		FTCGCardInstance& Unit = GameState->AddCardInstance(
			PlayerIndex == 0 ? TEXT("RoundFlowPlayer0Unit") : TEXT("RoundFlowPlayer1Unit"),
			ETCGCardElement::Fire,
			1,
			PlayerIndex,
			ETCGCardLocation::Board,
			1,
			2);
		Unit.ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, 0);
		Unit.StackId = FGuid::NewGuid();
		Unit.StackIndex = 0;
		Unit.LocationIndex = 0;
	}

	TestTrue(TEXT("The first player can end their action turn"),
		GameState->EndPlayerTurn(0));
	TestTrue(TEXT("One ended action turn does not end the round"),
		GameState->CurrentPhase == ETCGMatchPhase::Placement
			&& GameState->RoundNumber == 1
			&& GameState->CurrentTurnPlayerIndex == 1);
	TestTrue(TEXT("The second player can end their action turn"),
		GameState->EndPlayerTurn(1));
	TestTrue(TEXT("The round enters End Phase only after both players end"),
		GameState->CurrentPhase == ETCGMatchPhase::RoundEnd);
	TestEqual(TEXT("Both action turns are recorded as complete"),
		GameState->PlacementStepIndex, 2);
	TestEqual(TEXT("The round number does not advance before the End Phase hold"),
		GameState->RoundNumber, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGHighRoundDoesNotEndMatchTest,
	"TCG.TurnFlow.HighRoundDoesNotEndMatch",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGHighRoundDoesNotEndMatchTest::RunTest(const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	// Keep a non-zero legacy value to prove it no longer terminates live play.
	GameState->MaxRoundNumber = 1;
	GameState->RoundNumber = 100;
	GameState->ActionTurnSerial = 199;
	GameState->TurnNumber = 199;
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	GameState->RoundEndPresentationSeconds = 60.0f;
	StageActionTurn(*GameState, 0);
	AddBoardUnit(*GameState, TEXT("UnlimitedRoundsPlayer0Unit"), 0, 0);
	AddBoardUnit(*GameState, TEXT("UnlimitedRoundsPlayer1Unit"), 1, 3);

	TestTrue(TEXT("Player 0 can end the high-numbered round action turn"),
		GameState->EndPlayerTurn(0));
	TestTrue(TEXT("Player 1 can complete the high-numbered round"),
		GameState->EndPlayerTurn(1));
	TestTrue(TEXT("A legacy maximum-round value does not end the match"),
		GameState->MatchResult == ETCGMatchResult::None);
	TestTrue(TEXT("The match remains in End Phase awaiting the next unlimited round"),
		GameState->CurrentPhase == ETCGMatchPhase::RoundEnd);
	TestEqual(TEXT("The high round number remains valid"), GameState->RoundNumber, 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPlayedUnitReadyOnNextOwnTurnTest,
	"TCG.TurnFlow.SummoningSicknessExpiresByNextOwnTurn",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGPlayedUnitReadyOnNextOwnTurnTest::RunTest(const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	GameState->CardsDrawnPerPlayerAtRoundStart = 0;
	GameState->RoundDrawPhasePresentationSeconds = 0.0f;
	GameState->RoundEndPresentationSeconds = 0.0f;
	StageActionTurn(*GameState, 0);

	const FGuid PlayedCardId = GameState->AddCardInstance(
		TEXT("SummoningSicknessUnit"),
		ETCGCardElement::Fire,
		1,
		0,
		ETCGCardLocation::Hand,
		1,
		2).CardInstanceId;
	FTCGCardInstance& TargetCard = GameState->AddCardInstance(
		TEXT("SummoningSicknessTarget"),
		ETCGCardElement::Fire,
		1,
		1,
		ETCGCardLocation::Board,
		1,
		2);
	TargetCard.ZoneId = ATCG_GameState::GetFieldZoneId(1, 3);
	TargetCard.StackId = FGuid::NewGuid();
	TargetCard.StackIndex = 0;
	TargetCard.LocationIndex = 0;

	GameState->RefreshAetherForPlacementTurn(0);
	TestTrue(TEXT("The Unit can be played during Player 0's action turn"),
		GameState->PlayerPlayCardToZone(
			0,
			PlayedCardId,
			ATCG_GameState::GetFieldZoneId(0, 0)));
	TestFalse(TEXT("A newly played Unit cannot attack during that same turn"),
		GameState->CanCardAttackThisTurn(0, PlayedCardId));

	// Stage that controller's next action turn without relying on live round timers;
	// eligibility is keyed to the monotonic action-turn serial.
	GameState->ActionTurnSerial++;
	GameState->TurnNumber = GameState->ActionTurnSerial;

	TestTrue(TEXT("The Unit is ready when its controller's next turn begins"),
		GameState->CanCardAttackThisTurn(0, PlayedCardId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGActionsInterleaveUntilExplicitEndTurnTest,
	"TCG.TurnFlow.AttacksAndPlaysInterleaveUntilExplicitEndTurn",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGActionsInterleaveUntilExplicitEndTurnTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	GameState->BattleAttackPresentationSeconds = 0.40f;
	GameState->BattleResultPauseSeconds = 0.0f;

	const FGuid FirstAttackerId = AddBoardUnit(
		*GameState, TEXT("InterleaveFirstAttacker"), 0, 0);
	const FGuid SecondAttackerId = AddBoardUnit(
		*GameState, TEXT("InterleaveSecondAttacker"), 0, 2);
	const FGuid FirstDefenderId = AddBoardUnit(
		*GameState, TEXT("InterleaveFirstDefender"), 1, 3);
	const FGuid SecondDefenderId = AddBoardUnit(
		*GameState, TEXT("InterleaveSecondDefender"), 1, 1);
	const FGuid HandCardId = GameState->AddCardInstance(
		TEXT("InterleaveHandCard"),
		ETCGCardElement::Fire,
		1,
		0,
		ETCGCardLocation::Hand,
		1,
		2).CardInstanceId;

	TestTrue(TEXT("The unified action turn opens"),
		GameState->BeginLiveRoundPlacement());
	TestTrue(TEXT("The first ready Unit can be selected"),
		GameState->SubmitBattleCardSelection(0, FirstAttackerId));
	TestTrue(TEXT("Its highlighted target commits the first attack"),
		GameState->SubmitBattleCardSelection(0, FirstDefenderId));
	TickActionPresentation(*Fixture.TestWorld.GetTestWorld());
	TestFalse(TEXT("The same Unit cannot attack a second time this action turn"),
		GameState->CanCardAttackThisTurn(0, FirstAttackerId));

	const FName PlayZone = ATCG_GameState::GetFieldZoneId(0, 1);
	TestTrue(TEXT("A card remains playable after an attack resolves"),
		GameState->CanPlayerPlayCardToZone(0, HandCardId, PlayZone));
	TestTrue(TEXT("The card can be played without ending the action turn"),
		GameState->PlayerPlayCardToZone(0, HandCardId, PlayZone));
	TestEqual(TEXT("Attack and play preserve the same action-turn serial"),
		GameState->ActionTurnSerial, 3);
	TestEqual(TEXT("The active player is unchanged after attack and play"),
		GameState->CurrentTurnPlayerIndex, 0);

	TestTrue(TEXT("Another ready Unit can attack after that card play"),
		GameState->SubmitBattleCardSelection(0, SecondAttackerId));
	TestTrue(TEXT("The second highlighted target commits the next attack"),
		GameState->SubmitBattleCardSelection(0, SecondDefenderId));
	TickActionPresentation(*Fixture.TestWorld.GetTestWorld());

	TestTrue(TEXT("The player explicitly ends only after completing those actions"),
		GameState->EndPlayerTurn(0));
	TestEqual(TEXT("With no End Phase effect presentation, End Turn immediately hands control to Player 1"),
		GameState->CurrentTurnPlayerIndex, 1);
	TickActionPresentation(*Fixture.TestWorld.GetTestWorld());
	TestEqual(TEXT("Player 1 remains active after the presentation clock advances"),
		GameState->CurrentTurnPlayerIndex, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGEndTurnEmphasisTracksRemainingActionsTest,
	"TCG.TurnFlow.EndTurnEmphasisTracksRemainingActions",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGEndTurnEmphasisTracksRemainingActionsTest::RunTest(const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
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
	StageActionTurn(*GameState, 0);

	TestTrue(TEXT("No remaining action emphasizes End Turn"),
		GameState->ShouldEmphasizeEndTurn(0));
	TestFalse(TEXT("The inactive opponent never receives End Turn emphasis"),
		GameState->ShouldEmphasizeEndTurn(1));

	const FGuid AffordableCardId = GameState->AddCardInstance(
		TEXT("EndTurnAffordableCard"),
		ETCGCardElement::Fire,
		1,
		0,
		ETCGCardLocation::Hand,
		1,
		2).CardInstanceId;
	GameState->RefreshAetherForPlacementTurn(0);
	TestFalse(TEXT("An affordable legal hand play suppresses emphasis"),
		GameState->ShouldEmphasizeEndTurn(0));

	FTCGCardInstance* AffordableCard = GameState->FindCardInstance(AffordableCardId);
	TestNotNull(TEXT("The affordable test card remains available"), AffordableCard);
	if (!AffordableCard)
	{
		return false;
	}
	AffordableCard->Cost = 3;
	TestTrue(TEXT("An unaffordable hand card does not count as a remaining action"),
		GameState->ShouldEmphasizeEndTurn(0));

	AffordableCard->Location = ETCGCardLocation::Banish;
	AffordableCard->LocationIndex = 0;
	const FGuid AttackerId = AddBoardUnit(*GameState, TEXT("EndTurnReadyAttacker"), 0, 0);
	AddBoardUnit(*GameState, TEXT("EndTurnDefender"), 1, 3);
	TestTrue(TEXT("The staged attacker has a legal target"),
		GameState->CanCardAttackThisTurn(0, AttackerId));
	TestFalse(TEXT("A remaining legal attack suppresses emphasis"),
		GameState->ShouldEmphasizeEndTurn(0));

	FTCGCardInstance* Attacker = GameState->FindCardInstance(AttackerId);
	TestNotNull(TEXT("The attacker remains available"), Attacker);
	if (!Attacker)
	{
		return false;
	}
	Attacker->EnteredFieldActionTurnSerial = GameState->ActionTurnSerial;
	TestFalse(TEXT("A freshly played Unit is summoning-sick"),
		GameState->CanCardAttackThisTurn(0, AttackerId));
	TestTrue(TEXT("A summoning-sick Unit does not prevent emphasis"),
		GameState->ShouldEmphasizeEndTurn(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBattleChoiceResumeSupersedesStaleTimerTest,
	"TCG.TurnFlow.Battle.ChoiceResumeSupersedesStaleTimer",
	TCGActionTurnFlowTests::TestFlags)

bool FTCGBattleChoiceResumeSupersedesStaleTimerTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGActionTurnFlowTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UWorld* World = Fixture.TestWorld.GetTestWorld();
	StageActionTurn(*GameState, 0);
	GameState->bLiveBattleSequenceActive = true;
	GameState->bBattleDeclarationResultPendingAfterChoice = true;
	GameState->bPendingLiveBattleResolved = false;
	GameState->EffectPresentationHoldUntilSeconds = 0.0;
	GameState->PendingLiveBattleEvent.AttackerCardInstanceId = FGuid::NewGuid();
	const int32 InitialBattleStepIndex = GameState->BattleStepIndex;

	// Reproduce the deadlock: a presentation callback still owns the shared timer
	// when a post-battle choice finishes and its resumed chain link cannot resolve.
	FTimerDelegate StalePresentationCallback;
	StalePresentationCallback.BindLambda([]() {});
	World->GetTimerManager().SetTimer(
		GameState->LiveBattleSequenceTimerHandle,
		StalePresentationCallback,
		30.0f,
		false);
	TestTrue(TEXT("The stale presentation timer is active before choice resume"),
		World->GetTimerManager().IsTimerActive(
			GameState->LiveBattleSequenceTimerHandle));

	GameState->ResumeLiveFlowAfterEffectChoice();

	TestFalse(TEXT("Choice resume consumes the pending battle-result continuation"),
		GameState->bBattleDeclarationResultPendingAfterChoice);
	TestFalse(TEXT("Choice resume completes and clears the pending declaration"),
		GameState->PendingLiveBattleEvent.AttackerCardInstanceId.IsValid());
	TestEqual(TEXT("The completed declaration advances exactly once"),
		GameState->BattleStepIndex,
		InitialBattleStepIndex + 1);
	const float ReplacementTimerRemaining = World->GetTimerManager().GetTimerRemaining(
		GameState->LiveBattleSequenceTimerHandle);
	TestTrue(TEXT("The stale 30-second callback is replaced by normal battle flow"),
		ReplacementTimerRemaining >= 0.0f
			&& ReplacementTimerRemaining < 1.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
