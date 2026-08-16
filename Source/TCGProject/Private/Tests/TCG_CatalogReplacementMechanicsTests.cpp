#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGCatalogReplacementMechanicsTests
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
		const TCHAR* DefinitionId,
		const ETCGCardElement Element,
		const ETCGCardKind CardKind,
		const int32 Cost,
		const TArray<FTCGCardEffectRef>& Effects = {})
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionId);
		Definition->DisplayName = FText::FromString(DefinitionId);
		Definition->Element = Element;
		Definition->CardKind = CardKind;
		Definition->Cost = Cost;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = 2;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddDefinitionCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const ETCGCardLocation Location,
		const int32 OwnerPlayerIndex = 0)
	{
		const FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			OwnerPlayerIndex,
			Location);
		return Card ? Card->CardInstanceId : FGuid();
	}

	FTCGEffectTargetFilter MakeOwnGraveyardFilter()
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = ETCGEffectTargetMode::Controller;
		Filter.RequiredLocation = ETCGCardLocation::Graveyard;
		Filter.bRequireTopCard = false;
		return Filter;
	}

	FTCGEffectChainEntry MakeEntry(
		const FTCGCardInstance& Source,
		const FTCGCardEffectRef& EffectRef)
	{
		FTCGEffectChainEntry Entry;
		Entry.SourceCardInstanceId = Source.CardInstanceId;
		Entry.TargetCardInstanceId = Source.CardInstanceId;
		Entry.SourceCardDefinitionId = Source.CardDefinitionId;
		Entry.SourceLocationAtActivation = Source.Location;
		Entry.SourceZoneIdAtActivation = Source.ZoneId;
		Entry.ControllerPlayerIndex = Source.OwnerPlayerIndex;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = Source.Location == ETCGCardLocation::Board;
		Entry.bRequiresTargetOnBoard = Entry.bRequiresSourceOnBoard;
		return Entry;
	}

	FTCGCardEffectRef MakeDiscardThenReturnEffect()
	{
		FTCGCardEffectRef Effect;
		Effect.Trigger = ETCGEffectTrigger::OnPlay;
		Effect.EffectId = TEXT("Synthetic_DiscardThenReturn");

		FTCGEffectStep Discard;
		Discard.StepType = ETCGEffectStepType::DiscardCards;
		Discard.TargetMode = ETCGEffectTargetMode::Controller;
		Discard.Timing = ETCGEffectStepTiming::Resolution;
		Discard.SelectionMode = ETCGEffectSelectionMode::Automatic;
		Discard.Value = 1;
		Effect.Steps.Add(Discard);

		FTCGEffectStep SelectFromGraveyard;
		SelectFromGraveyard.StepType = ETCGEffectStepType::SelectTarget;
		SelectFromGraveyard.TargetMode = ETCGEffectTargetMode::Controller;
		SelectFromGraveyard.Timing = ETCGEffectStepTiming::Resolution;
		SelectFromGraveyard.SelectionMode = ETCGEffectSelectionMode::Automatic;
		SelectFromGraveyard.Value = 1;
		SelectFromGraveyard.TargetFilter = MakeOwnGraveyardFilter();
		SelectFromGraveyard.bRequiresPreviousStepSuccess = true;
		SelectFromGraveyard.bDeferTargetAvailabilityUntilResolution = true;
		Effect.Steps.Add(SelectFromGraveyard);

		FTCGEffectStep ReturnToHand;
		ReturnToHand.StepType = ETCGEffectStepType::MoveSelectedTargetsToHand;
		ReturnToHand.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		ReturnToHand.SelectedTargetStepIndex = 1;
		ReturnToHand.Timing = ETCGEffectStepTiming::Resolution;
		ReturnToHand.Value = 1;
		ReturnToHand.bRequiresPreviousStepSuccess = true;
		Effect.Steps.Add(ReturnToHand);
		return Effect;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeferredGraveyardTargetAfterDiscardTest,
	"TCG.CatalogReplacements.CinderwakeSalvager.DiscardCreatesReturnTarget",
	TCGCatalogReplacementMechanicsTests::TestFlags)

bool FTCGDeferredGraveyardTargetAfterDiscardTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGCatalogReplacementMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardEffectRef Effect = MakeDiscardThenReturnEffect();
	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticSalvager"),
		ETCGCardElement::Fire,
		ETCGCardKind::Unit,
		2,
		{ Effect });
	UTCG_CardDefinition* HandDefinition = AddDefinition(
		*GameState,
		TEXT("OnlyHandCard"),
		ETCGCardElement::Fire,
		ETCGCardKind::Unit,
		1);
	const FGuid SourceId = AddDefinitionCard(
		*GameState,
		*SourceDefinition,
		ETCGCardLocation::Board);
	const FGuid HandCardId = AddDefinitionCard(
		*GameState,
		*HandDefinition,
		ETCGCardLocation::Hand);
	FTCGCardInstance* Source = GameState->FindCardInstance(SourceId);
	if (!Source || !HandCardId.IsValid())
	{
		AddError(TEXT("Unable to stage the discard-and-return fixture."));
		return false;
	}
	Source->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Source->StackId = FGuid::NewGuid();
	Source->StackIndex = 0;

	const FTCGEffectChainEntry Entry = MakeEntry(*Source, Effect);
	TestTrue(
		TEXT("An empty graveyard is legal because the earlier discard creates the target"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("The ordered discard-and-return sequence resolves"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry }));

	const FTCGCardInstance* ReturnedCard =
		GameState->FindCardInstance(HandCardId);
	TestTrue(
		TEXT("The card discarded by the first step can be chosen and returned by the second"),
		ReturnedCard && ReturnedCard->Location == ETCGCardLocation::Hand);

	GameState->MoveCardToLocation(
		HandCardId,
		ETCGCardLocation::Graveyard,
		ETCGCardMoveReason::Unspecified);
	TestFalse(
		TEXT("The same effect is not offered when there is no card to discard"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidFireUnitGraveyardPlayTest,
	"TCG.CatalogReplacements.GravegateRekindler.PaysAndFiltersFireUnits",
	TCGCatalogReplacementMechanicsTests::TestFlags)

bool FTCGPaidFireUnitGraveyardPlayTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGCatalogReplacementMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* RekindlerDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticRekindler"),
		ETCGCardElement::Fire,
		ETCGCardKind::Unit,
		1);
	UTCG_CardDefinition* ExpensiveFireUnitDefinition = AddDefinition(
		*GameState,
		TEXT("ExpensiveFireUnit"),
		ETCGCardElement::Fire,
		ETCGCardKind::Unit,
		2);
	UTCG_CardDefinition* FireSupportDefinition = AddDefinition(
		*GameState,
		TEXT("FireSupport"),
		ETCGCardElement::Fire,
		ETCGCardKind::Support,
		1);
	UTCG_CardDefinition* WaterUnitDefinition = AddDefinition(
		*GameState,
		TEXT("WaterUnit"),
		ETCGCardElement::Water,
		ETCGCardKind::Unit,
		1);

	const FGuid RekindlerId = AddDefinitionCard(
		*GameState,
		*RekindlerDefinition,
		ETCGCardLocation::Graveyard);
	const FGuid ExpensiveId = AddDefinitionCard(
		*GameState,
		*ExpensiveFireUnitDefinition,
		ETCGCardLocation::Graveyard);
	const FGuid SupportId = AddDefinitionCard(
		*GameState,
		*FireSupportDefinition,
		ETCGCardLocation::Graveyard);
	const FGuid WaterId = AddDefinitionCard(
		*GameState,
		*WaterUnitDefinition,
		ETCGCardLocation::Graveyard);
	const FTCGCardInstance* Rekindler = GameState->FindCardInstance(RekindlerId);
	if (!Rekindler)
	{
		AddError(TEXT("Unable to stage the paid graveyard-play fixture."));
		return false;
	}

	GameState->RefreshAetherForPlacementTurn(0);
	TestEqual(TEXT("The fixture starts at 1/1 Aether"),
		GameState->GetCurrentAether(0), 1);
	FTCGEffectTargetFilter Filter = MakeOwnGraveyardFilter();
	Filter.bRequireElement = true;
	Filter.RequiredElement = ETCGCardElement::Fire;
	Filter.bRequireCardKind = true;
	Filter.RequiredCardKind = ETCGCardKind::Unit;
	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnDestroyed;
	FTCGEffectStep PlayStep;
	PlayStep.StepType =
		ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether;
	PlayStep.TargetFilter = Filter;
	Effect.Steps.Add(PlayStep);
	const FTCGEffectChainEntry Entry = MakeEntry(*Rekindler, Effect);

	TestTrue(
		TEXT("A paid Fire-Unit graveyard play is activation-legal when one option is affordable"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("The paid graveyard picker opens"),
		GameState->BeginPendingPlayGraveyardCardToEmptyZoneChoice(
			0,
			Filter,
			Entry,
			false,
			false,
			true));

	TArray<FGuid> CardOptions;
	TArray<FName> ZoneOptions;
	GameState->GetPendingPlayGraveyardCardToEmptyZoneCardOptions(CardOptions);
	GameState->GetPendingPlayGraveyardCardToEmptyZoneZoneOptions(ZoneOptions);
	TestTrue(TEXT("The destroyed Rekindler may replay itself"),
		CardOptions.Contains(RekindlerId));
	TestFalse(TEXT("An unaffordable Fire Unit is hidden"),
		CardOptions.Contains(ExpensiveId));
	TestFalse(TEXT("A Fire Support is not a Fire Unit"),
		CardOptions.Contains(SupportId));
	TestFalse(TEXT("A non-Fire Unit is excluded"),
		CardOptions.Contains(WaterId));
	if (ZoneOptions.IsEmpty())
	{
		AddError(TEXT("The paid graveyard picker exposed no empty field zone."));
		return false;
	}

	const FName ChosenZone = ZoneOptions[0];
	TestTrue(
		TEXT("The selected Fire Unit is played after paying its normal current cost"),
		GameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
			0,
			RekindlerId,
			ChosenZone));
	const FTCGCardInstance* RekindlerAfter =
		GameState->FindCardInstance(RekindlerId);
	TestTrue(TEXT("The replayed Unit occupies the selected zone"),
		RekindlerAfter
			&& RekindlerAfter->Location == ETCGCardLocation::Board
			&& RekindlerAfter->ZoneId == ChosenZone);
	TestEqual(TEXT("The paid play spends one current Aether"),
		GameState->GetCurrentAether(0), 0);
	TestEqual(TEXT("Paying never changes maximum Aether"),
		GameState->GetMaximumAether(0), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidGraveyardPlayStaleChoiceDoesNotSpendTest,
	"TCG.CatalogReplacements.GravegateRekindler.StaleChoiceDoesNotSpend",
	TCGCatalogReplacementMechanicsTests::TestFlags)

bool FTCGPaidGraveyardPlayStaleChoiceDoesNotSpendTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGCatalogReplacementMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* RekindlerDefinition = AddDefinition(
		*GameState,
		TEXT("StaleRekindler"),
		ETCGCardElement::Fire,
		ETCGCardKind::Unit,
		1);
	UTCG_CardDefinition* OccupierDefinition = AddDefinition(
		*GameState,
		TEXT("ZoneOccupier"),
		ETCGCardElement::Fire,
		ETCGCardKind::Unit,
		1);
	const FGuid RekindlerId = AddDefinitionCard(
		*GameState,
		*RekindlerDefinition,
		ETCGCardLocation::Graveyard);
	const FGuid OccupierId = AddDefinitionCard(
		*GameState,
		*OccupierDefinition,
		ETCGCardLocation::Hand);
	const FTCGCardInstance* Rekindler = GameState->FindCardInstance(RekindlerId);
	if (!Rekindler)
	{
		return false;
	}

	GameState->RefreshAetherForPlacementTurn(0);
	FTCGEffectTargetFilter Filter = MakeOwnGraveyardFilter();
	Filter.bRequireElement = true;
	Filter.RequiredElement = ETCGCardElement::Fire;
	Filter.bRequireCardKind = true;
	Filter.RequiredCardKind = ETCGCardKind::Unit;
	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnDestroyed;
	FTCGEffectChainEntry Entry = MakeEntry(*Rekindler, Effect);
	TestTrue(TEXT("The paid choice opens before its destination becomes stale"),
		GameState->BeginPendingPlayGraveyardCardToEmptyZoneChoice(
			0,
			Filter,
			Entry,
			false,
			false,
			true));
	TArray<FName> ZoneOptions;
	GameState->GetPendingPlayGraveyardCardToEmptyZoneZoneOptions(ZoneOptions);
	if (ZoneOptions.IsEmpty())
	{
		return false;
	}

	const FName StaleZone = ZoneOptions[0];
	TestTrue(TEXT("Another card can occupy the chosen destination before commit"),
		GameState->PlaceCardAsNewStack(OccupierId, StaleZone));
	const int32 AetherBeforeRejectedCommit = GameState->GetCurrentAether(0);
	TestFalse(TEXT("The stale paid graveyard choice is rejected"),
		GameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
			0,
			RekindlerId,
			StaleZone));
	TestEqual(TEXT("A rejected stale choice spends no Aether"),
		GameState->GetCurrentAether(0),
		AetherBeforeRejectedCommit);
	TestFalse(TEXT("The rejected stale choice cannot leave the game waiting"),
		GameState->HasPendingPlayGraveyardCardToEmptyZoneChoice());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
