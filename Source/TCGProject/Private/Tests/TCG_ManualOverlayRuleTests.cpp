#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGEmptyZonePlacementRuleTests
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
		const ETCGCardElement Element = ETCGCardElement::Fire)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = Element;
		Definition->Cost = Cost;
		Definition->BaseAttack = FMath::Max(1, Cost + 1);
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
		Card->ZoneId = ATCG_GameState::GetFieldZoneId(OwnerPlayerIndex, FieldIndex);
		Card->StackId = FGuid::NewGuid();
		Card->StackIndex = 0;
		Card->LocationIndex = 0;
		return true;
	}

	void BeginPlayerPlacement(
		ATCG_GameState& GameState,
		const int32 PlacementStepIndex,
		const int32 PlayerIndex)
	{
		GameState.SetPhase(ETCGMatchPhase::Placement);
		GameState.PlacementStepIndex = PlacementStepIndex;
		GameState.SetCurrentTurnPlayer(PlayerIndex);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAllCostsPlayToEmptyZonesTest,
	"TCG.Placement.EmptyZones.AllAffordableCostsAllowed",
	TCGEmptyZonePlacementRuleTests::TestFlags)

bool FTCGAllCostsPlayToEmptyZonesTest::RunTest(const FString& Parameters)
{
	using namespace TCGEmptyZonePlacementRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const TArray<int32> CostsToTest = {0, 1, 3, 7};
	TArray<FGuid> CardIds;
	for (const int32 Cost : CostsToTest)
	{
		UTCG_CardDefinition* Definition = AddDefinition(
			*GameState,
			*FString::Printf(TEXT("EmptyZoneCost%d"), Cost),
			Cost);
		CardIds.Add(AddCard(*GameState, Definition, 0, ETCGCardLocation::Hand));
	}

	if (CardIds.ContainsByPredicate([](const FGuid& CardId) { return !CardId.IsValid(); }))
	{
		AddError(TEXT("Unable to create every Cost test card."));
		return false;
	}

	GameState->RoundNumber = 1;
	// Empty-zone placement still has no Cost ladder, but normal plays now pay
	// Aether. The four cards cost 11 total, so stage exactly 1 turn-start Aether
	// plus 10 effect-granted Aether for the authoritative player-play path.
	GameState->RefreshAetherForPlacementTurn(0);
	TestTrue(TEXT("The fixture can stage exactly 11 Aether for all four plays"),
		GameState->GainAether(0, 10));
	BeginPlayerPlacement(*GameState, 0, 0);
	for (int32 CardIndex = 0; CardIndex < CardIds.Num(); ++CardIndex)
	{
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(0, CardIndex);
		const FString CostLabel = FString::Printf(TEXT("Cost %d"), CostsToTest[CardIndex]);

		TestTrue(
			*FString::Printf(TEXT("Affordable %s is legal in an empty zone"), *CostLabel),
			GameState->CanPlayerPlayCardToZone(0, CardIds[CardIndex], ZoneId));
		TestTrue(
			*FString::Printf(TEXT("%s can be played as a new Unit"), *CostLabel),
			GameState->PlayerPlayCardToZone(0, CardIds[CardIndex], ZoneId));

		const FTCGCardInstance* PlayedCard = GameState->FindCardInstance(CardIds[CardIndex]);
		TestTrue(
			*FString::Printf(TEXT("%s becomes the sole active card in its zone"), *CostLabel),
			PlayedCard
				&& PlayedCard->Location == ETCGCardLocation::Board
				&& PlayedCard->ZoneId == ZoneId
				&& PlayedCard->StackId.IsValid()
				&& PlayedCard->StackIndex == 0);
	}
	TestEqual(TEXT("All four printed Costs consume the staged 11 Aether"),
		GameState->GetCurrentAether(0), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGNormalOverlayAndEffectBypassTest,
	"TCG.Placement.Overlay.NormalRulesAndEffectBypass",
	TCGEmptyZonePlacementRuleTests::TestFlags)

bool FTCGNormalOverlayAndEffectBypassTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGEmptyZonePlacementRuleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* BaseDefinition = AddDefinition(
		*GameState,
		TEXT("OverlayCostOneBase"),
		1,
		ETCGCardElement::Fire);
	UTCG_CardDefinition* ManualPlayDefinition = AddDefinition(
		*GameState,
		TEXT("OverlayCostTwoActive"),
		2,
		ETCGCardElement::Fire);
	UTCG_CardDefinition* EqualCostDefinition = AddDefinition(
		*GameState,
		TEXT("RejectedEqualCostOverlay"),
		1,
		ETCGCardElement::Fire);
	UTCG_CardDefinition* WrongElementDefinition = AddDefinition(
		*GameState,
		TEXT("RejectedWrongElementOverlay"),
		3,
		ETCGCardElement::Wind);
	UTCG_CardDefinition* EffectPlayDefinition = AddDefinition(
		*GameState,
		TEXT("EffectBypassOverlay"),
		1,
		ETCGCardElement::Earth);

	const FGuid BaseId = AddCard(
		*GameState, BaseDefinition, 0, ETCGCardLocation::Board);
	const FGuid ManualPlayId = AddCard(
		*GameState, ManualPlayDefinition, 0, ETCGCardLocation::Hand);
	const FGuid EqualCostPlayId = AddCard(
		*GameState, EqualCostDefinition, 0, ETCGCardLocation::Hand);
	const FGuid WrongElementPlayId = AddCard(
		*GameState, WrongElementDefinition, 0, ETCGCardLocation::Hand);
	const FGuid EffectPlayId = AddCard(
		*GameState, EffectPlayDefinition, 0, ETCGCardLocation::Graveyard);
	if (!BaseId.IsValid()
		|| !ManualPlayId.IsValid()
		|| !EqualCostPlayId.IsValid()
		|| !WrongElementPlayId.IsValid()
		|| !EffectPlayId.IsValid()
		|| !PlaceAsTopUnit(*GameState, BaseId, 0, 0))
	{
		AddError(TEXT("Unable to stage the occupied-zone fixture."));
		return false;
	}

	const FTCGCardInstance* BaseBefore = GameState->FindCardInstance(BaseId);
	const FGuid BaseStackId = BaseBefore ? BaseBefore->StackId : FGuid();
	const FName OccupiedZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	BeginPlayerPlacement(*GameState, 0, 0);
	GameState->RefreshAetherForPlacementTurn(0);

	TestTrue(
		TEXT("A same-element card with a higher Cost can overlay the active card"),
		GameState->CanPlayerPlayCardToZone(0, ManualPlayId, OccupiedZoneId));
	TestFalse(
		TEXT("A same-Cost card cannot normally overlay"),
		GameState->CanPlaceCardOnStack(EqualCostPlayId, BaseStackId));
	TestFalse(
		TEXT("A different-element card cannot normally overlay"),
		GameState->CanPlaceCardOnStack(WrongElementPlayId, BaseStackId));
	TestTrue(
		TEXT("The authoritative normal-play call commits the legal overlay"),
		GameState->PlayerPlayCardToZone(0, ManualPlayId, OccupiedZoneId));
	const FTCGCardInstance* ManualCardAfter = GameState->FindCardInstance(ManualPlayId);
	TestTrue(
		TEXT("The normal play becomes the active card in the existing stack"),
		ManualCardAfter
			&& ManualCardAfter->Location == ETCGCardLocation::Board
			&& ManualCardAfter->ZoneId == OccupiedZoneId
			&& ManualCardAfter->StackId == BaseStackId
			&& ManualCardAfter->StackIndex == 1);
	TestEqual(
		TEXT("Cost 2 over Cost 1 spends one Aether"),
		GameState->GetCurrentAether(0),
		0);

	TestTrue(
		TEXT("An effect may explicitly bypass both the element and Cost restrictions"),
		GameState->PlayCardOnUnitByEffect(EffectPlayId, ManualPlayId, true, true));
	const FTCGCardInstance* EffectCardAfterPlay =
		GameState->FindCardInstance(EffectPlayId);
	TestTrue(
		TEXT("The effect-play card becomes active without paying Aether"),
		EffectCardAfterPlay
			&& EffectCardAfterPlay->Location == ETCGCardLocation::Board
			&& EffectCardAfterPlay->ZoneId == OccupiedZoneId
			&& EffectCardAfterPlay->StackId == BaseStackId
			&& EffectCardAfterPlay->StackIndex == 2
			&& GameState->GetCurrentAether(0) == 0);

	const FTCGCardInstance* BaseAfterPlays = GameState->FindCardInstance(BaseId);
	const FTCGCardInstance* TopAfterPlays =
		GameState->FindTopCardInStack(BaseStackId);
	TestTrue(
		TEXT("Both earlier active cards remain underneath the effect-play card"),
		BaseAfterPlays
			&& TopAfterPlays
			&& BaseAfterPlays->Location == ETCGCardLocation::Board
			&& BaseAfterPlays->StackIndex == 0
			&& TopAfterPlays->CardInstanceId == EffectPlayId
			&& GameState->GetCardsUnderneathCount(EffectPlayId) == 2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
