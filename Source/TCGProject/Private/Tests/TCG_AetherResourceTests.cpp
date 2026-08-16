#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGAetherResourceTests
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

	FGuid AddHandCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 PlayerIndex,
		const int32 Cost)
	{
		return GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Fire,
			FMath::Max(1, Cost),
			PlayerIndex,
			ETCGCardLocation::Hand,
			Cost,
			FMath::Max(2, Cost + 1)).CardInstanceId;
	}

	void BeginPlacementStep(
		ATCG_GameState& GameState,
		const int32 PlacementStepIndex,
		const int32 PlayerIndex)
	{
		(void)PlacementStepIndex;
		GameState.SetPhase(ETCGMatchPhase::Placement);
		// The unified round has one action turn per player. Older Aether fixtures
		// passed historical even-numbered placement cursors only to model successive
		// personal turns; keep them in Player 0's live action slot instead.
		GameState.PlacementStepIndex = PlayerIndex;
		GameState.SetCurrentTurnPlayer(PlayerIndex);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAetherProgressionRefreshAndOverchargeTest,
	"TCG.Aether.ProgressionGrantPreservesCurrentAndOvercharge",
	TCGAetherResourceTests::TestFlags)

bool FTCGAetherProgressionRefreshAndOverchargeTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAetherResourceTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->StartMatch();
	TestEqual(TEXT("Aether begins inactive before the first placement turn"),
		GameState->GetCurrentAether(0), 0);
	TestEqual(TEXT("The initial Aether maximum is zero before turn start"),
		GameState->GetMaximumAether(0), 0);

	GameState->RefreshAetherForPlacementTurn(0);
	TestEqual(TEXT("The first personal turn grants 1 Aether for 1/1"),
		GameState->GetCurrentAether(0), 1);
	TestEqual(TEXT("The first personal-turn maximum is 1"),
		GameState->GetMaximumAether(0), 1);
	TestTrue(TEXT("A Cost 1 payment succeeds"), GameState->SpendAether(0, 1));
	TestEqual(TEXT("The payment reduces current Aether"),
		GameState->GetCurrentAether(0), 0);

	TestTrue(TEXT("An effect may grant four current Aether"),
		GameState->GainAether(0, 4));
	TestEqual(TEXT("Effect-granted Aether may overcharge to 4/1"),
		GameState->GetCurrentAether(0), 4);
	TestEqual(TEXT("Overcharging does not raise the maximum"),
		GameState->GetMaximumAether(0), 1);

	GameState->RefreshAetherForPlacementTurn(0);
	TestEqual(TEXT("The second personal turn adds 2 without erasing overcharge"),
		GameState->GetCurrentAether(0), 6);
	TestEqual(TEXT("The second personal-turn maximum is 2"),
		GameState->GetMaximumAether(0), 2);

	GameState->RefreshAetherForPlacementTurn(0);
	TestEqual(TEXT("The third personal turn adds 3 more current Aether"),
		GameState->GetCurrentAether(0), 9);
	TestEqual(TEXT("The third personal-turn maximum is capped at 3"),
		GameState->GetMaximumAether(0), 3);
	TestTrue(TEXT("A later payment succeeds"), GameState->SpendAether(0, 2));
	GameState->RefreshAetherForPlacementTurn(0);
	TestEqual(TEXT("Every later personal turn adds the fixed maximum and preserves leftovers"),
		GameState->GetCurrentAether(0), 10);
	TestEqual(TEXT("Every later personal turn keeps the 3 maximum"),
		GameState->GetMaximumAether(0), 3);

	TestEqual(TEXT("Player 1 progresses independently"),
		GameState->GetCurrentAether(1), 0);
	GameState->RefreshAetherForPlacementTurn(1);
	TestEqual(TEXT("Player 1's own first turn also starts at 1/1"),
		GameState->GetCurrentAether(1), 1);
	TestFalse(TEXT("Negative effect grants are rejected"),
		GameState->GainAether(1, -1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAetherNormalPlayAffordabilityAndAtomicSpendTest,
	"TCG.Aether.NormalPlayAffordabilityAndAtomicSpend",
	TCGAetherResourceTests::TestFlags)

bool FTCGAetherNormalPlayAffordabilityAndAtomicSpendTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAetherResourceTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid Cost1Id = AddHandCard(*GameState, TEXT("AetherCost1"), 0, 1);
	const FGuid Cost2Id = AddHandCard(*GameState, TEXT("AetherCost2"), 0, 2);
	const FGuid Cost3Id = AddHandCard(*GameState, TEXT("AetherCost3"), 0, 3);
	if (!Cost1Id.IsValid() || !Cost2Id.IsValid() || !Cost3Id.IsValid())
	{
		AddError(TEXT("Unable to create the Aether play-test cards."));
		return false;
	}

	BeginPlacementStep(*GameState, 0, 0);
	GameState->RefreshAetherForPlacementTurn(0);
	const FName FirstZone = ATCG_GameState::GetFieldZoneId(0, 0);
	TestTrue(TEXT("A Cost 1 card is affordable on the first personal turn"),
		GameState->CanPlayerPlayCardToZone(0, Cost1Id, FirstZone));
	TestFalse(TEXT("A Cost 2 card is not affordable on the first personal turn"),
		GameState->CanPlayerPlayCardToZone(0, Cost2Id, FirstZone));
	TestTrue(TEXT("The affordable Cost 1 card plays normally"),
		GameState->PlayerPlayCardToZone(0, Cost1Id, FirstZone));
	TestEqual(TEXT("Playing the Cost 1 card spends its one Aether"),
		GameState->GetCurrentAether(0), 0);

	BeginPlacementStep(*GameState, 2, 0);
	GameState->RefreshAetherForPlacementTurn(0);
	const FName SecondZone = ATCG_GameState::GetFieldZoneId(0, 1);
	TestTrue(TEXT("A Cost 2 card is affordable on the second personal turn"),
		GameState->CanPlayerPlayCardToZone(0, Cost2Id, SecondZone));
	TestTrue(TEXT("The Cost 2 card spends the full 2/2 pool"),
		GameState->PlayerPlayCardToZone(0, Cost2Id, SecondZone));
	TestEqual(TEXT("The Cost 2 payment leaves zero current Aether"),
		GameState->GetCurrentAether(0), 0);

	// The compact fixture skips Player 1's intervening placement turns, so release
	// Player 0's lanes exactly as the live turn transition would.
	GameState->Player0PlacementFieldZonesUsedThisRound.Reset();
	BeginPlacementStep(*GameState, 4, 0);
	GameState->RefreshAetherForPlacementTurn(0);
	const FName OccupiedZone = FirstZone;
	TestTrue(TEXT("A Cost 3 card can overlay the same-element Cost 1 active card"),
		GameState->CanPlayerPlayCardToZone(0, Cost3Id, OccupiedZone));
	TestTrue(TEXT("The legal overlay commits"),
		GameState->PlayerPlayCardToZone(0, Cost3Id, OccupiedZone));
	TestEqual(TEXT("Cost 3 over Cost 1 spends the two-Aether difference"),
		GameState->GetCurrentAether(0), 1);
	const FTCGCardInstance* OverlayCard = GameState->FindCardInstance(Cost3Id);
	const FTCGCardInstance* UnderCard = GameState->FindCardInstance(Cost1Id);
	TestTrue(TEXT("The played card is active over the contributing card"),
		OverlayCard
			&& UnderCard
			&& OverlayCard->Location == ETCGCardLocation::Board
			&& OverlayCard->StackId == UnderCard->StackId
			&& OverlayCard->StackIndex == UnderCard->StackIndex + 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAetherOverlayDifferenceTableTest,
	"TCG.Aether.OverlayPaysPrintedCostDifference",
	TCGAetherResourceTests::TestFlags)

bool FTCGAetherOverlayDifferenceTableTest::RunTest(const FString& Parameters)
{
	using namespace TCGAetherResourceTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	struct FOverlayCase
	{
		int32 UnderCost = 0;
		int32 PlayedCost = 0;
		int32 ExpectedPayment = 0;
	};
	const TArray<FOverlayCase> Cases = {
		{1, 2, 1},
		{1, 3, 2},
		{2, 3, 1}
	};

	TArray<FGuid> PlayedCardIds;
	for (int32 CaseIndex = 0; CaseIndex < Cases.Num(); ++CaseIndex)
	{
		const FOverlayCase& OverlayCase = Cases[CaseIndex];
		const FGuid UnderCardId = AddHandCard(
			*GameState,
			*FString::Printf(TEXT("OverlayUnder%d"), CaseIndex),
			0,
			OverlayCase.UnderCost);
		const FGuid PlayedCardId = AddHandCard(
			*GameState,
			*FString::Printf(TEXT("OverlayPlayed%d"), CaseIndex),
			0,
			OverlayCase.PlayedCost);
		if (!UnderCardId.IsValid()
			|| !PlayedCardId.IsValid()
			|| !GameState->PlaceCardAsNewStack(
				UnderCardId,
				ATCG_GameState::GetFieldZoneId(0, CaseIndex)))
		{
			AddError(TEXT("Unable to stage an Aether overlay case."));
			return false;
		}
		PlayedCardIds.Add(PlayedCardId);
	}

	GameState->RefreshAetherForPlacementTurn(0);
	GameState->RefreshAetherForPlacementTurn(0);
	GameState->RefreshAetherForPlacementTurn(0);
	TestTrue(TEXT("The fixture can overcharge Aether for all overlay cases"),
		GameState->GainAether(0, 3));
	int32 ExpectedAether = 9;

	for (int32 CaseIndex = 0; CaseIndex < Cases.Num(); ++CaseIndex)
	{
		const FOverlayCase& OverlayCase = Cases[CaseIndex];
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(0, CaseIndex);
		BeginPlacementStep(*GameState, CaseIndex * 2, 0);

		int32 ComputedPayment = INDEX_NONE;
		TestTrue(TEXT("The overlay payment can be computed before movement"),
			GameState->TryGetAetherCostForPlayToZone(
				PlayedCardIds[CaseIndex],
				ZoneId,
				ComputedPayment));
		TestEqual(TEXT("The active card underneath contributes its printed Cost"),
			ComputedPayment,
			OverlayCase.ExpectedPayment);
		TestTrue(TEXT("The discounted overlay is legal"),
			GameState->CanPlayerPlayCardToZone(0, PlayedCardIds[CaseIndex], ZoneId));
		TestTrue(TEXT("The discounted overlay commits"),
			GameState->PlayerPlayCardToZone(0, PlayedCardIds[CaseIndex], ZoneId));
		ExpectedAether -= OverlayCase.ExpectedPayment;
		TestEqual(TEXT("Only the computed difference is spent"),
			GameState->GetCurrentAether(0),
			ExpectedAether);
	}

	const FGuid EqualCostUnderId = AddHandCard(
		*GameState, TEXT("EqualCostUnder"), 0, 3);
	const FGuid EqualCostPlayedId = AddHandCard(
		*GameState, TEXT("EqualCostPlayed"), 0, 3);
	const FName EqualCostZone = ATCG_GameState::GetFieldZoneId(0, 3);
	TestTrue(TEXT("The equal-Cost fixture base is staged"),
		GameState->PlaceCardAsNewStack(EqualCostUnderId, EqualCostZone));
	BeginPlacementStep(*GameState, 6, 0);
	int32 IllegalPayment = INDEX_NONE;
	TestFalse(TEXT("Cost 3 cannot normally overlay Cost 3"),
		GameState->TryGetAetherCostForPlayToZone(
			EqualCostPlayedId,
			EqualCostZone,
			IllegalPayment));
	const int32 AetherBeforeRejectedPlay = GameState->GetCurrentAether(0);
	TestFalse(TEXT("The equal-Cost overlay is rejected authoritatively"),
		GameState->PlayerPlayCardToZone(0, EqualCostPlayedId, EqualCostZone));
	TestEqual(TEXT("A rejected overlay spends no Aether"),
		GameState->GetCurrentAether(0),
		AetherBeforeRejectedPlay);
	const FTCGCardInstance* EqualCostUnder =
		GameState->FindCardInstance(EqualCostUnderId);
	TestTrue(TEXT("The completed equal-Cost fixture can free its field zone"),
		EqualCostUnder
			&& GameState->MoveStackToLocation(
				EqualCostUnder->StackId,
				ETCGCardLocation::Graveyard,
				ETCGCardMoveReason::Unspecified));

	const FGuid InsufficientUnderId = AddHandCard(
		*GameState, TEXT("InsufficientUnderCostTwo"), 0, 2);
	const FGuid InsufficientPlayedId = AddHandCard(
		*GameState, TEXT("InsufficientPlayedCostThree"), 0, 3);
	const FName InsufficientZone = EqualCostZone;
	TestTrue(TEXT("The insufficient-Aether fixture base is staged"),
		GameState->PlaceCardAsNewStack(InsufficientUnderId, InsufficientZone));
	TestTrue(TEXT("The fixture can exhaust its remaining Aether"),
		GameState->SpendAether(0, GameState->GetCurrentAether(0)));
	int32 InsufficientPayment = INDEX_NONE;
	TestTrue(TEXT("The legal Cost 3 over Cost 2 overlay costs one Aether"),
		GameState->TryGetAetherCostForPlayToZone(
			InsufficientPlayedId,
			InsufficientZone,
			InsufficientPayment));
	TestEqual(TEXT("The unaffordable overlay still reports its exact payment"),
		InsufficientPayment,
		1);
	TestFalse(TEXT("A player with zero Aether cannot pay the one-Aether difference"),
		GameState->CanPlayerPlayCardToZone(0, InsufficientPlayedId, InsufficientZone));
	TestFalse(TEXT("The unaffordable overlay does not commit"),
		GameState->PlayerPlayCardToZone(0, InsufficientPlayedId, InsufficientZone));
	TestEqual(TEXT("The rejected unaffordable overlay leaves Aether unchanged"),
		GameState->GetCurrentAether(0),
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAetherAllowsMultipleAffordablePlaysTest,
	"TCG.Aether.MultipleAffordablePlaysInOneActionTurn",
	TCGAetherResourceTests::TestFlags)

bool FTCGAetherAllowsMultipleAffordablePlaysTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGAetherResourceTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid FirstCost1Id = AddHandCard(*GameState, TEXT("FirstAetherCost1"), 0, 1);
	const FGuid SecondCost1Id = AddHandCard(*GameState, TEXT("SecondAetherCost1"), 0, 1);
	BeginPlacementStep(*GameState, 2, 0);
	const int32 ActionTurnCursorBeforePlays = GameState->PlacementStepIndex;
	GameState->RefreshAetherForPlacementTurn(0);
	GameState->RefreshAetherForPlacementTurn(0);
	TestTrue(TEXT("The first Cost 1 card can be played from the carried 3/2 pool"),
		GameState->PlayerPlayCardToZone(
			0,
			FirstCost1Id,
			ATCG_GameState::GetFieldZoneId(0, 0)));
	TestEqual(TEXT("Two Aether remain after the first Cost 1 play"),
		GameState->GetCurrentAether(0), 2);
	TestTrue(TEXT("The same player remains able to spend the remaining Aether"),
		GameState->CanPlayerPlayCardToZone(
			0,
			SecondCost1Id,
			ATCG_GameState::GetFieldZoneId(0, 1)));
	TestTrue(TEXT("A second affordable card commits during the same action turn"),
		GameState->PlayerPlayCardToZone(
			0,
			SecondCost1Id,
			ATCG_GameState::GetFieldZoneId(0, 1)));
	TestEqual(TEXT("Both Cost 1 plays preserve one carried Aether"),
		GameState->GetCurrentAether(0), 1);
	TestEqual(TEXT("Playing cards does not advance the action-turn cursor"),
		GameState->PlacementStepIndex, ActionTurnCursorBeforePlays);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
