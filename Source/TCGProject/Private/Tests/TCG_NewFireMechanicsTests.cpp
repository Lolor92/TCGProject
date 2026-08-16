#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_CardMovementService.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGNewFireMechanicsTests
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
		const TArray<FTCGCardEffectRef>& Effects = {},
		const int32 Cost = 0)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Fire;
		Definition->Cost = Cost;
		Definition->BaseAttack = 1;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FTCGCardInstance* AddCard(
		ATCG_GameState& GameState,
		UTCG_CardDefinition* Definition,
		const int32 OwnerPlayerIndex,
		const ETCGCardLocation Location)
	{
		return GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			Location);
	}

	void PlaceAsTopUnit(
		FTCGCardInstance& Card,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex,
		const FGuid& StackId = FGuid())
	{
		Card.Location = ETCGCardLocation::Board;
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card.StackId = StackId.IsValid() ? StackId : FGuid::NewGuid();
		Card.StackIndex = 0;
	}

	FTCGEffectTargetFilter MakeControllerFilter(
		const ETCGCardLocation Location)
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = ETCGEffectTargetMode::Controller;
		Filter.RequiredLocation = Location;
		Filter.bRequireTopCard = Location == ETCGCardLocation::Board;
		return Filter;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSameCostDeckSelectionTest,
	"TCG.Fire.NewCards.SameCostDeckSelection",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGSameCostDeckSelectionTest::RunTest(const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnPlay;
	Effect.EffectId = TEXT("Test_SameCostSift");
	FTCGEffectStep SelectHand;
	SelectHand.StepType = ETCGEffectStepType::SelectTarget;
	SelectHand.TargetMode = ETCGEffectTargetMode::Controller;
	SelectHand.TargetFilter = MakeControllerFilter(ETCGCardLocation::Hand);
	Effect.Steps.Add(SelectHand);
	FTCGEffectStep SendHand;
	SendHand.StepType = ETCGEffectStepType::MoveSelectedTargetsToGraveyard;
	SendHand.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	SendHand.SelectedTargetStepIndex = 0;
	SendHand.Value = 1;
	Effect.Steps.Add(SendHand);
	FTCGEffectStep SelectDeck;
	SelectDeck.StepType = ETCGEffectStepType::SelectTarget;
	SelectDeck.TargetMode = ETCGEffectTargetMode::Controller;
	SelectDeck.TargetFilter = MakeControllerFilter(ETCGCardLocation::Deck);
	SelectDeck.TargetFilter.bRequireElement = true;
	SelectDeck.TargetFilter.RequiredElement = ETCGCardElement::Fire;
	SelectDeck.TargetFilter.bRequireSameCostAsFirstSelectedTarget = true;
	Effect.Steps.Add(SelectDeck);
	FTCGEffectStep SendDeck = SendHand;
	SendDeck.SelectedTargetStepIndex = 2;
	SendDeck.TargetFilter = SelectDeck.TargetFilter;
	Effect.Steps.Add(SendDeck);

	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState, TEXT("SameCostSource"), {Effect});
	UTCG_CardDefinition* CostTwoDefinition = AddDefinition(
		*GameState, TEXT("SameCostTwo"), {}, 2);
	UTCG_CardDefinition* CostOneDefinition = AddDefinition(
		*GameState, TEXT("WrongCostOne"), {}, 1);
	FTCGCardInstance* Source = AddCard(
		*GameState, SourceDefinition, 0, ETCGCardLocation::Board);
	FTCGCardInstance* HandCard = AddCard(
		*GameState, CostTwoDefinition, 0, ETCGCardLocation::Hand);
	FTCGCardInstance* MatchingDeckCard = AddCard(
		*GameState, CostTwoDefinition, 0, ETCGCardLocation::Deck);
	FTCGCardInstance* WrongDeckCard = AddCard(
		*GameState, CostOneDefinition, 0, ETCGCardLocation::Deck);
	if (!Source || !HandCard || !MatchingDeckCard || !WrongDeckCard)
	{
		return false;
	}
	const FGuid SourceId = Source->CardInstanceId;
	const FGuid MatchingId = MatchingDeckCard->CardInstanceId;
	const FGuid WrongId = WrongDeckCard->CardInstanceId;
	PlaceAsTopUnit(*GameState->FindCardInstance(SourceId), 0, 0);

	TArray<FTCGEffectChainEntry> Chain;
	TestTrue(TEXT("The same-Cost sift effect enters the chain"),
		GameState->AddCardEffectRefToChain(Chain, SourceId, SourceId, Effect));
	TestTrue(TEXT("The same-Cost sift effect resolves"),
		GameState->ResolveEffectChain(Chain));
	TestEqual(TEXT("The matching Cost 2 Fire card is sent"),
		GameState->FindCardInstance(MatchingId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(TEXT("The nonmatching Cost 1 card stays in deck"),
		GameState->FindCardInstance(WrongId)->Location,
		ETCGCardLocation::Deck);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFireFieldSendCountersAndSourceRecycleTest,
	"TCG.Fire.NewCards.FieldSendCountersAndSourceRecycle",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGFireFieldSendCountersAndSourceRecycleTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef Passive;
	Passive.Trigger = ETCGEffectTrigger::None;
	Passive.MinimumControllerFieldCardsSentToGraveyardThisRound = 2;
	FTCGEffectStep AdditionalAttack;
	AdditionalAttack.StepType = ETCGEffectStepType::GrantAdditionalBattleAttack;
	AdditionalAttack.TargetMode = ETCGEffectTargetMode::SourceCard;
	Passive.Steps.Add(AdditionalAttack);
	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState, TEXT("AdditionalAttacker"), {Passive}, 3);
	UTCG_CardDefinition* LooseDefinition = AddDefinition(
		*GameState, TEXT("FieldSendFuel"));
	FTCGCardInstance* Attacker = AddCard(
		*GameState, AttackerDefinition, 0, ETCGCardLocation::Board);
	FTCGCardInstance* FirstFuel = AddCard(
		*GameState, LooseDefinition, 0, ETCGCardLocation::Board);
	FTCGCardInstance* SecondFuel = AddCard(
		*GameState, LooseDefinition, 0, ETCGCardLocation::Board);
	if (!Attacker || !FirstFuel || !SecondFuel)
	{
		return false;
	}
	const FGuid AttackerId = Attacker->CardInstanceId;
	const FGuid FirstFuelId = FirstFuel->CardInstanceId;
	const FGuid SecondFuelId = SecondFuel->CardInstanceId;
	PlaceAsTopUnit(*GameState->FindCardInstance(AttackerId), 0, 0);
	PlaceAsTopUnit(*GameState->FindCardInstance(FirstFuelId), 0, 1);
	PlaceAsTopUnit(*GameState->FindCardInstance(SecondFuelId), 0, 2);
	TestFalse(TEXT("The additional attack starts gated"),
		GameState->CanCardAttackAdditionalTimeThisBattle(AttackerId));
	TestTrue(TEXT("The first field card moves to graveyard"),
		GameState->MoveCardToLocation(
			FirstFuelId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestTrue(TEXT("The second field card moves to graveyard"),
		GameState->MoveCardToLocation(
			SecondFuelId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("Two controller field sends are counted"),
		GameState->GetFieldCardsSentToGraveyardThisRound(0), 2);
	TestTrue(TEXT("The additional attack unlocks at two sends"),
		GameState->CanCardAttackAdditionalTimeThisBattle(AttackerId));

	FTCGCardEffectRef Recycle;
	Recycle.Trigger = ETCGEffectTrigger::OnCardDiscardedByEffect;
	FTCGEffectStep RecycleSource;
	RecycleSource.StepType = ETCGEffectStepType::MoveGraveyardCardToBottomDeck;
	RecycleSource.TargetMode = ETCGEffectTargetMode::SourceCard;
	RecycleSource.Value = 1;
	Recycle.Steps.Add(RecycleSource);
	UTCG_CardDefinition* RecycleDefinition = AddDefinition(
		*GameState, TEXT("SelfRecycle"), {Recycle}, 1);
	FTCGCardInstance* Recycler = AddCard(
		*GameState, RecycleDefinition, 0, ETCGCardLocation::Graveyard);
	if (!Recycler)
	{
		return false;
	}
	const FGuid RecyclerId = Recycler->CardInstanceId;
	TArray<FTCGEffectChainEntry> RecycleChain;
	TestTrue(TEXT("The source recycle enters the chain"),
		GameState->AddCardEffectRefToChain(
			RecycleChain, RecyclerId, RecyclerId, Recycle));
	TestTrue(TEXT("The source recycle resolves"),
		GameState->ResolveEffectChain(RecycleChain));
	TestEqual(TEXT("The effect source moves to deck bottom"),
		GameState->FindCardInstance(RecyclerId)->Location,
		ETCGCardLocation::Deck);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSelectedCardsMoveBetweenPilesTest,
	"TCG.Fire.NewCards.SelectedCardsMoveBetweenPiles",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGSelectedCardsMoveBetweenPilesTest::RunTest(const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef SendEffect;
	SendEffect.Trigger = ETCGEffectTrigger::OnPlay;
	SendEffect.EffectId = TEXT("Test_SelectedHandToGraveyard");
	FTCGEffectStep SelectHand;
	SelectHand.StepType = ETCGEffectStepType::SelectTarget;
	SelectHand.TargetMode = ETCGEffectTargetMode::Controller;
	SelectHand.TargetFilter = MakeControllerFilter(ETCGCardLocation::Hand);
	SendEffect.Steps.Add(SelectHand);
	FTCGEffectStep SendSelected;
	SendSelected.StepType = ETCGEffectStepType::MoveSelectedTargetsToGraveyard;
	SendSelected.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	SendSelected.SelectedTargetStepIndex = 0;
	SendSelected.TargetFilter = SelectHand.TargetFilter;
	SendSelected.Value = 1;
	SendEffect.Steps.Add(SendSelected);

	UTCG_CardDefinition* SendSourceDefinition = AddDefinition(
		*GameState,
		TEXT("SelectedSendSource"),
		{SendEffect});
	UTCG_CardDefinition* LooseDefinition = AddDefinition(
		*GameState,
		TEXT("SelectedMoveTarget"));
	FTCGCardInstance* SendSource = AddCard(
		*GameState,
		SendSourceDefinition,
		0,
		ETCGCardLocation::Board);
	const FGuid SendSourceId = SendSource
		? SendSource->CardInstanceId
		: FGuid();
	FTCGCardInstance* HandTarget = AddCard(
		*GameState,
		LooseDefinition,
		0,
		ETCGCardLocation::Hand);
	const FGuid HandTargetId = HandTarget
		? HandTarget->CardInstanceId
		: FGuid();
	if (!SendSource || !HandTarget)
	{
		return false;
	}
	PlaceAsTopUnit(*GameState->FindCardInstance(SendSourceId), 0, 0);

	TArray<FTCGEffectChainEntry> SendChain;
	TestTrue(TEXT("The selected hand card effect enters the chain"),
		GameState->AddCardEffectRefToChain(
			SendChain,
			SendSourceId,
			SendSourceId,
			SendEffect));
	TestTrue(TEXT("The selected hand card effect resolves"),
		GameState->ResolveEffectChain(SendChain));
	const FTCGCardInstance* SentCard = GameState->FindCardInstance(HandTargetId);
	TestTrue(TEXT("The selected hand card is sent to the graveyard"),
		SentCard && SentCard->Location == ETCGCardLocation::Graveyard);

	FTCGCardEffectRef RecycleEffect;
	RecycleEffect.Trigger = ETCGEffectTrigger::OnPlay;
	RecycleEffect.EffectId = TEXT("Test_SelectTwoRecycle");
	FTCGEffectStep SelectTwo;
	SelectTwo.StepType = ETCGEffectStepType::SelectTarget;
	SelectTwo.TargetMode = ETCGEffectTargetMode::Controller;
	SelectTwo.TargetFilter = MakeControllerFilter(ETCGCardLocation::Graveyard);
	SelectTwo.Value = 2;
	RecycleEffect.Steps.Add(SelectTwo);
	FTCGEffectStep RecycleTwo;
	RecycleTwo.StepType = ETCGEffectStepType::MoveSelectedTargetsToBottomDeck;
	RecycleTwo.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	RecycleTwo.SelectedTargetStepIndex = 0;
	RecycleTwo.Value = 2;
	RecycleEffect.Steps.Add(RecycleTwo);

	UTCG_CardDefinition* RecycleSourceDefinition = AddDefinition(
		*GameState,
		TEXT("SelectTwoRecycleSource"),
		{RecycleEffect});
	FTCGCardInstance* RecycleSource = AddCard(
		*GameState,
		RecycleSourceDefinition,
		0,
		ETCGCardLocation::Board);
	const FGuid RecycleSourceId = RecycleSource
		? RecycleSource->CardInstanceId
		: FGuid();
	FTCGCardInstance* SecondGraveTarget = AddCard(
		*GameState,
		LooseDefinition,
		0,
		ETCGCardLocation::Graveyard);
	const FGuid SecondGraveTargetId = SecondGraveTarget
		? SecondGraveTarget->CardInstanceId
		: FGuid();
	if (!RecycleSource || !SecondGraveTarget)
	{
		return false;
	}
	PlaceAsTopUnit(*GameState->FindCardInstance(RecycleSourceId), 0, 1);

	TArray<FTCGEffectChainEntry> RecycleChain;
	TestTrue(TEXT("The two-target recycle effect enters the chain"),
		GameState->AddCardEffectRefToChain(
			RecycleChain,
			RecycleSourceId,
			RecycleSourceId,
			RecycleEffect));
	TestTrue(TEXT("The two-target recycle effect resolves"),
		GameState->ResolveEffectChain(RecycleChain));
	const FTCGCardInstance* FirstRecycled = GameState->FindCardInstance(HandTargetId);
	const FTCGCardInstance* SecondRecycled =
		GameState->FindCardInstance(SecondGraveTargetId);
	TestTrue(TEXT("The first selected graveyard card reaches the deck"),
		FirstRecycled && FirstRecycled->Location == ETCGCardLocation::Deck);
	TestTrue(TEXT("The second selected graveyard card reaches the deck"),
		SecondRecycled && SecondRecycled->Location == ETCGCardLocation::Deck);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAnyFieldToGraveyardOncePerEventTest,
	"TCG.Fire.NewCards.AnyFieldToGraveyardOncePerEvent",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGAnyFieldToGraveyardOncePerEventTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef WatcherEffect;
	WatcherEffect.Trigger =
		ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard;
	WatcherEffect.EffectId = TEXT("Test_AnyFieldWatcher");
	WatcherEffect.bOncePerEvent = true;
	FTCGEffectStep BoostStep;
	BoostStep.StepType = ETCGEffectStepType::ModifyAttack;
	BoostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	BoostStep.Value = 1;
	WatcherEffect.Steps.Add(BoostStep);

	UTCG_CardDefinition* WatcherDefinition = AddDefinition(
		*GameState,
		TEXT("AnyFieldWatcher"),
		{WatcherEffect});
	UTCG_CardDefinition* OpponentDefinition = AddDefinition(
		*GameState,
		TEXT("OpponentStackCard"));
	FTCGCardInstance* Watcher = AddCard(
		*GameState,
		WatcherDefinition,
		0,
		ETCGCardLocation::Board);
	const FGuid WatcherId = Watcher
		? Watcher->CardInstanceId
		: FGuid();
	FTCGCardInstance* OpponentMaterial = AddCard(
		*GameState,
		OpponentDefinition,
		1,
		ETCGCardLocation::Board);
	const FGuid OpponentMaterialId = OpponentMaterial
		? OpponentMaterial->CardInstanceId
		: FGuid();
	FTCGCardInstance* OpponentUnit = AddCard(
		*GameState,
		OpponentDefinition,
		1,
		ETCGCardLocation::Board);
	const FGuid OpponentUnitId = OpponentUnit
		? OpponentUnit->CardInstanceId
		: FGuid();
	if (!Watcher || !OpponentMaterial || !OpponentUnit)
	{
		return false;
	}
	PlaceAsTopUnit(*GameState->FindCardInstance(WatcherId), 0, 0);
	const FGuid OpponentStackId = FGuid::NewGuid();
	FTCGCardInstance* CurrentOpponentMaterial =
		GameState->FindCardInstance(OpponentMaterialId);
	FTCGCardInstance* CurrentOpponentUnit =
		GameState->FindCardInstance(OpponentUnitId);
	PlaceAsTopUnit(*CurrentOpponentMaterial, 1, 0, OpponentStackId);
	CurrentOpponentMaterial->StackIndex = 0;
	PlaceAsTopUnit(*CurrentOpponentUnit, 1, 0, OpponentStackId);
	CurrentOpponentUnit->StackIndex = 1;

	TestTrue(TEXT("The opponent stack is sent to the graveyard"),
		UTCG_CardMovementService::MoveStackToLocation(
			GameState,
			OpponentStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffectSend));
	const FTCGCardInstance* UpdatedWatcher =
		GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("Two cards leaving one stack create one watcher activation"),
		UpdatedWatcher ? UpdatedWatcher->AttackModifier : INDEX_NONE,
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFieldfallWatcherMustPreExistTest,
	"TCG.Fire.Witnesses.FieldfallWatcherMustPreExist",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGFieldfallWatcherMustPreExistTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef WitnessEffect;
	WitnessEffect.Trigger =
		ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect;
	WitnessEffect.EffectId = TEXT("Test_GraveyardFieldfallWitness");
	WitnessEffect.bUseSourceFilter = true;
	WitnessEffect.SourceFilter = MakeControllerFilter(ETCGCardLocation::Graveyard);
	WitnessEffect.SourceFilter.bRequireTopCard = false;
	FTCGEffectStep RecycleStep;
	RecycleStep.StepType = ETCGEffectStepType::MoveGraveyardCardToBottomDeck;
	RecycleStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	RecycleStep.Value = 1;
	WitnessEffect.Steps.Add(RecycleStep);

	UTCG_CardDefinition* WitnessDefinition = AddDefinition(
		*GameState, TEXT("GraveyardFieldfallWitness"), {WitnessEffect});
	UTCG_CardDefinition* OtherDefinition = AddDefinition(
		*GameState, TEXT("OtherFieldfallCard"));
	FTCGCardInstance* NewlySentWitness = AddCard(
		*GameState, WitnessDefinition, 0, ETCGCardLocation::Board);
	FTCGCardInstance* OtherFieldCard = AddCard(
		*GameState, OtherDefinition, 0, ETCGCardLocation::Board);
	if (!NewlySentWitness || !OtherFieldCard)
	{
		return false;
	}

	const FGuid NewlySentWitnessId = NewlySentWitness->CardInstanceId;
	const FGuid OtherFieldCardId = OtherFieldCard->CardInstanceId;
	PlaceAsTopUnit(*GameState->FindCardInstance(NewlySentWitnessId), 0, 0);
	PlaceAsTopUnit(*GameState->FindCardInstance(OtherFieldCardId), 0, 1);

	TestTrue(TEXT("The would-be watcher is sent from the field by an effect"),
		GameState->MoveCardToLocation(
			NewlySentWitnessId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("A newly graveyarded card cannot witness its own fieldfall event"),
		GameState->FindCardInstance(NewlySentWitnessId)->Location,
		ETCGCardLocation::Graveyard);
	TestTrue(TEXT("A second field card is sent by an effect"),
		GameState->MoveCardToLocation(
			OtherFieldCardId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("The first card can witness later, separate fieldfall events"),
		GameState->FindCardInstance(NewlySentWitnessId)->Location,
		ETCGCardLocation::Deck);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDiscardWatcherMustPreExistTest,
	"TCG.Fire.Witnesses.DiscardWatcherMustPreExist",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGDiscardWatcherMustPreExistTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef WitnessEffect;
	WitnessEffect.Trigger = ETCGEffectTrigger::OnCardDiscardedByEffect;
	WitnessEffect.EffectId = TEXT("Test_GraveyardDiscardWitness");
	WitnessEffect.GlobalDeckEventScope = ETCGGlobalDeckEventScope::Controller;
	WitnessEffect.bUseSourceFilter = true;
	WitnessEffect.SourceFilter = MakeControllerFilter(ETCGCardLocation::Graveyard);
	WitnessEffect.SourceFilter.bRequireTopCard = false;
	FTCGEffectStep RecycleStep;
	RecycleStep.StepType = ETCGEffectStepType::MoveGraveyardCardToBottomDeck;
	RecycleStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	RecycleStep.Value = 1;
	WitnessEffect.Steps.Add(RecycleStep);

	UTCG_CardDefinition* WitnessDefinition = AddDefinition(
		*GameState, TEXT("GraveyardDiscardWitness"), {WitnessEffect});
	UTCG_CardDefinition* OtherDefinition = AddDefinition(
		*GameState, TEXT("OtherDiscardedFire"));
	FTCGCardInstance* NewlyDiscardedWitness = AddCard(
		*GameState, WitnessDefinition, 0, ETCGCardLocation::Hand);
	FTCGCardInstance* OtherHandCard = AddCard(
		*GameState, OtherDefinition, 0, ETCGCardLocation::Hand);
	if (!NewlyDiscardedWitness || !OtherHandCard)
	{
		return false;
	}

	const FGuid NewlyDiscardedWitnessId = NewlyDiscardedWitness->CardInstanceId;
	const FGuid OtherHandCardId = OtherHandCard->CardInstanceId;

	TestTrue(TEXT("The would-be watcher is discarded by an effect"),
		GameState->MoveCardToLocation(
			NewlyDiscardedWitnessId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("A newly discarded card cannot witness its own discard event"),
		GameState->FindCardInstance(NewlyDiscardedWitnessId)->Location,
		ETCGCardLocation::Graveyard);
	TestTrue(TEXT("Another Fire card is discarded by an effect"),
		GameState->MoveCardToLocation(
			OtherHandCardId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("The first card can witness later, separate discards"),
		GameState->FindCardInstance(NewlyDiscardedWitnessId)->Location,
		ETCGCardLocation::Deck);

	FTCGCardInstance* BatchDiscardedWatcher = AddCard(
		*GameState, WitnessDefinition, 0, ETCGCardLocation::Hand);
	FTCGCardInstance* BatchDiscardedOther = AddCard(
		*GameState, OtherDefinition, 0, ETCGCardLocation::Hand);
	if (!BatchDiscardedWatcher || !BatchDiscardedOther)
	{
		return false;
	}
	const FGuid BatchDiscardedWatcherId = BatchDiscardedWatcher->CardInstanceId;
	const FGuid BatchDiscardedOtherId = BatchDiscardedOther->CardInstanceId;
	TestTrue(TEXT("Two hand cards are discarded as one atomic event"),
		GameState->MoveCardsToLocationSimultaneously(
			{BatchDiscardedWatcherId, BatchDiscardedOtherId},
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("A watcher cannot observe a companion discarded in its own batch"),
		GameState->FindCardInstance(BatchDiscardedWatcherId)->Location,
		ETCGCardLocation::Graveyard);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnDamageHealAndDurationTest,
	"TCG.Fire.NewCards.BurnDamageHealAndDuration",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGBurnDamageHealAndDurationTest::RunTest(const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState) return false;

	UTCG_CardDefinition* Definition = AddDefinition(*GameState, TEXT("Test_BurnUnit"));
	Definition->BaseDefense = 4;
	FTCGCardInstance* Unit = AddCard(*GameState, Definition, 0, ETCGCardLocation::Hand);
	if (!Unit) return false;
	const FGuid UnitId = Unit->CardInstanceId;
	TestTrue(TEXT("Unit enters field"), GameState->PlaceCardAsNewStack(
		UnitId,
		ATCG_GameState::GetFieldZoneId(0, 0)));

	GameState->ActionTurnSerial = 2;
	TestTrue(TEXT("Burn applies"), GameState->ApplyBurnToCard(UnitId, 2));
	TestTrue(TEXT("Burn applied this turn ticks at the immediate End Phase"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Immediate End Phase deals Burn damage"), Unit->CurrentDefense, 3);
	TestEqual(TEXT("Immediate End Phase consumes one Burn turn"), Unit->BurnRemainingTurns, 1);

	GameState->ActionTurnSerial = 3;
	TestTrue(TEXT("The next End Phase ticks the remaining duration"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("The second Burn tick also persists"), Unit->CurrentDefense, 2);
	TestEqual(TEXT("Burn expires after its second tick"), Unit->BurnRemainingTurns, 0);
	TestTrue(TEXT("Heal works"), GameState->HealCardDefense(UnitId, 2));
	TestEqual(TEXT("Heal caps at printed DEF"), Unit->CurrentDefense, 4);

	FTCGEffectChainEntry DamageContext;
	DamageContext.SourceCardInstanceId = UnitId;
	DamageContext.TargetCardInstanceId = UnitId;
	DamageContext.ControllerPlayerIndex = 0;
	TestTrue(TEXT("Direct effect damage resolves"),
		GameState->DealEffectDamageToCard(DamageContext, UnitId, 2));
	TestEqual(TEXT("Direct effect damage persists"),
		GameState->GetCurrentDefense(UnitId),
		2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGrantedDeathmarkAdjacencyTest,
	"TCG.Fire.NewCards.GrantedDeathmarkAdjacency",
	TCGNewFireMechanicsTests::TestFlags)

bool FTCGGrantedDeathmarkAdjacencyTest::RunTest(const FString& Parameters)
{
	using namespace TCGNewFireMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState) return false;

	UTCG_CardDefinition* Definition = AddDefinition(*GameState, TEXT("Test_DeathmarkUnit"));
	Definition->BaseDefense = 3;
	auto AddBoardUnit = [&](const int32 FieldIndex) -> FTCGCardInstance*
	{
		FTCGCardInstance* Card = AddCard(*GameState, Definition, 0, ETCGCardLocation::Hand);
		if (Card)
		{
			GameState->PlaceCardAsNewStack(
				Card->CardInstanceId,
				ATCG_GameState::GetFieldZoneId(0, FieldIndex));
		}
		return Card;
	};
	FTCGCardInstance* Marked = AddBoardUnit(1);
	FTCGCardInstance* Left = AddBoardUnit(0);
	FTCGCardInstance* Right = AddBoardUnit(2);
	FTCGCardInstance* Far = AddBoardUnit(3);
	if (!Marked || !Left || !Right || !Far) return false;

	const FGuid MarkedId = Marked->CardInstanceId;
	const FGuid LeftId = Left->CardInstanceId;
	const FGuid RightId = Right->CardInstanceId;
	const FGuid FarId = Far->CardInstanceId;
	const FGuid MarkedStackId = Marked->StackId;
	TestTrue(TEXT("Deathmark grants runtime status"),
		GameState->GrantBurnAdjacentAlliesOnDeath(MarkedId, 2));
	TArray<FTCGEffectChainEntry> DeathChain;
	TestEqual(TEXT("Only immediately adjacent allies receive links"),
		GameState->AppendGrantedOnDeathEffects(MarkedId, DeathChain),
		2);
	TestEqual(TEXT("Two burn links are appended"), DeathChain.Num(), 2);
	GameState->MoveStackToLocation(
		MarkedStackId,
		ETCGCardLocation::Graveyard,
		ETCGCardMoveReason::CardEffect);
	TestTrue(TEXT("Committed deathmark links resolve after source moves"),
		GameState->ResolveEffectChain(DeathChain));
	TestEqual(TEXT("Left ally burns"),
		GameState->FindCardInstance(LeftId)->BurnRemainingTurns,
		2);
	TestEqual(TEXT("Right ally burns"),
		GameState->FindCardInstance(RightId)->BurnRemainingTurns,
		2);
	TestEqual(TEXT("Far ally is not burned"),
		GameState->FindCardInstance(FarId)->BurnRemainingTurns,
		0);
	return true;
}

#endif
