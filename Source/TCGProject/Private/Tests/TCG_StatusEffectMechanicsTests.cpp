#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGStatusEffectMechanicsTests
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

	FGuid AddBoardTopCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex,
		const int32 Attack = 1,
		const int32 Defense = 4)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Fire,
			Attack,
			OwnerPlayerIndex,
			ETCGCardLocation::Board,
			1,
			Defense);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(OwnerPlayerIndex, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card.CardInstanceId;
	}

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const TArray<FTCGCardEffectRef>& Effects,
		const int32 Attack = 1,
		const int32 Defense = 3)
	{
		UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Fire;
		Definition->Cost = 1;
		Definition->BaseAttack = Attack;
		Definition->BaseDefense = Defense;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddDefinitionCardToBoard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		if (!Card)
		{
			return FGuid();
		}
		Card->ZoneId = ATCG_GameState::GetFieldZoneId(OwnerPlayerIndex, FieldIndex);
		Card->StackId = FGuid::NewGuid();
		Card->StackIndex = 0;
		return Card->CardInstanceId;
	}

	FTCGEffectChainEntry MakePreparedEntry(
		const ATCG_GameState& GameState,
		const FGuid& SourceCardInstanceId,
		const FGuid& TargetCardInstanceId,
		const FTCGCardEffectRef& EffectRef)
	{
		const FTCGCardInstance* Source =
			GameState.FindCardInstance(SourceCardInstanceId);
		const FTCGCardInstance* Target =
			GameState.FindCardInstance(TargetCardInstanceId);

		FTCGEffectChainEntry Entry;
		Entry.ChainIndex = 1;
		Entry.ActivationId = FGuid::NewGuid();
		Entry.SourceCardInstanceId = SourceCardInstanceId;
		Entry.SourceLocationAtActivation = Source
			? Source->Location
			: ETCGCardLocation::None;
		Entry.SourceZoneIdAtActivation = Source ? Source->ZoneId : NAME_None;
		Entry.TargetCardInstanceId = TargetCardInstanceId;
		Entry.TargetZoneIdAtActivation = Target ? Target->ZoneId : NAME_None;
		Entry.SourceCardDefinitionId = Source
			? Source->CardDefinitionId
			: NAME_None;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.ControllerPlayerIndex = Source
			? Source->OwnerPlayerIndex
			: INDEX_NONE;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		Entry.bOptionalAcceptanceProcessed = true;
		Entry.bActivationPreparationProcessed = true;
		Entry.bActivationPresentationProcessed = true;
		Entry.bOpponentResponsesProcessed = true;
		return Entry;
	}

	bool ResolveSingleTargetStep(
		ATCG_GameState& GameState,
		const FGuid& SourceCardInstanceId,
		const FGuid& TargetCardInstanceId,
		const ETCGEffectStepType StepType,
		const int32 Value,
		const ETCGEffectValueMode ValueMode = ETCGEffectValueMode::Fixed)
	{
		FTCGEffectStep Step;
		Step.StepType = StepType;
		Step.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		Step.Value = Value;
		Step.ValueMode = ValueMode;

		FTCGCardEffectRef Effect;
		Effect.Trigger = ETCGEffectTrigger::OnPlay;
		Effect.EffectId = FName(*FString::Printf(
			TEXT("Synthetic_%d"),
			static_cast<int32>(StepType)));
		Effect.Steps.Add(Step);

		const FTCGEffectChainEntry Entry = MakePreparedEntry(
			GameState,
			SourceCardInstanceId,
			TargetCardInstanceId,
			Effect);
		return GameState.ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry });
	}

	FTCGEffectTargetFilter MakeAdjacentBoardFilter(
		const ETCGEffectTargetMode OwnerMode)
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = OwnerMode;
		Filter.RequiredLocation = ETCGCardLocation::Board;
		Filter.bRequireTopCard = true;
		Filter.bRequireAdjacentToSourceZone = true;
		return Filter;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnPlacementTurnTimingTest,
	"TCG.Status.Burn.TicksApplicationAndEveryPlayerEndPhase",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGBurnPlacementTurnTimingTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid Player0UnitId = AddBoardTopCard(
		*GameState, TEXT("BurnPlayer0Unit"), 0, 0, 1, 8);
	const FGuid Player1UnitId = AddBoardTopCard(
		*GameState, TEXT("BurnPlayer1Unit"), 1, 0, 1, 8);
	GameState->ActionTurnSerial = 5;

	TestTrue(TEXT("Burn is applied to Player 0 through an effect step"),
		ResolveSingleTargetStep(
			*GameState,
			Player0UnitId,
			Player0UnitId,
			ETCGEffectStepType::ApplyBurn,
			2));
	TestTrue(TEXT("Burn is applied to Player 1 through an effect step"),
		ResolveSingleTargetStep(
			*GameState,
			Player0UnitId,
			Player1UnitId,
			ETCGEffectStepType::ApplyBurn,
			2));

	TestTrue(TEXT("The application action-turn end phase resolves"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	TestEqual(TEXT("Player 0 Burn ticks at the end phase of its application turn"),
		GameState->FindCardInstance(Player0UnitId)->CurrentDefense,
		7);
	TestEqual(TEXT("Player 1 Burn also ticks regardless of Unit owner"),
		GameState->FindCardInstance(Player1UnitId)->CurrentDefense,
		7);
	TestEqual(TEXT("Application-turn tick consumes Player 0 Burn duration"),
		GameState->FindCardInstance(Player0UnitId)->BurnRemainingTurns,
		1);
	TestEqual(TEXT("Application-turn tick consumes Player 1 Burn duration"),
		GameState->FindCardInstance(Player1UnitId)->BurnRemainingTurns,
		1);

	GameState->ActionTurnSerial = 6;
	TestTrue(TEXT("The next action-turn end processes Burn"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	TestEqual(TEXT("Player 0 takes its second Burn damage at the opponent end phase"),
		GameState->FindCardInstance(Player0UnitId)->CurrentDefense,
		6);
	TestEqual(TEXT("Player 1 takes its second Burn damage at that same end phase"),
		GameState->FindCardInstance(Player1UnitId)->CurrentDefense,
		6);
	TestEqual(TEXT("Player 0 Burn expires after two consecutive player end phases"),
		GameState->FindCardInstance(Player0UnitId)->BurnRemainingTurns,
		0);
	TestEqual(TEXT("Player 1 Burn expires after two consecutive player end phases"),
		GameState->FindCardInstance(Player1UnitId)->BurnRemainingTurns,
		0);

	GameState->ActionTurnSerial = 7;
	TestTrue(TEXT("A later end phase safely processes expired Burn"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	TestEqual(TEXT("Player 0 takes exactly two total Burn damage"),
		GameState->FindCardInstance(Player0UnitId)->CurrentDefense,
		6);
	TestEqual(TEXT("Player 1 takes exactly two total Burn damage"),
		GameState->FindCardInstance(Player1UnitId)->CurrentDefense,
		6);
	GameState->ActionTurnSerial = 8;
	TestTrue(TEXT("An expired Burn status window is harmless"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	TestEqual(TEXT("Expired Burn does not deal extra Player 0 damage"),
		GameState->FindCardInstance(Player0UnitId)->CurrentDefense,
		6);
	TestEqual(TEXT("Expired Burn does not deal extra Player 1 damage"),
		GameState->FindCardInstance(Player1UnitId)->CurrentDefense,
		6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnReapplicationRefreshTest,
	"TCG.Status.Burn.RepeatedApplicationsRefreshOneStatus",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGBurnReapplicationRefreshTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid UnitId = AddBoardTopCard(
		*GameState, TEXT("StackingBurn"), 0, 0, 1, 20);
	GameState->ActionTurnSerial = 10;
	TestTrue(TEXT("The default Burn status applies"),
		GameState->ApplyBurnToCard(UnitId));
	TestTrue(TEXT("An identical Burn application refreshes the status"),
		GameState->ApplyBurnToCard(UnitId));
	TestTrue(TEXT("A third Burn application refreshes the same status"),
		GameState->ApplyBurnToCard(UnitId));

	const FTCGCardInstance* Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Repeated applications leave one Burn status"),
		Unit->BurnStacks.Num(), 1);
	TestEqual(TEXT("Repeated applications do not increase Burn damage"),
		Unit->BurnDamagePerTick, 1);
	TestEqual(TEXT("The default Burn duration remains two turns"),
		Unit->BurnRemainingTurns, 2);

	TestTrue(TEXT("Burn ticks at the application turn's end phase"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Repeated applications still deal one Burn damage"),
		Unit->CurrentDefense, 19);
	TestEqual(TEXT("The one Burn status remains active after its first tick"),
		Unit->BurnStacks.Num(), 1);
	TestEqual(TEXT("The first tick leaves one turn remaining"),
		Unit->BurnRemainingTurns, 1);
	TestEqual(TEXT("Application-turn tick emits one Burn tick serial"),
		Unit->BurnTickSerial, 1);
	TestEqual(TEXT("Application-turn tick records one Burn damage"),
		Unit->LastBurnTickDamage, 1);

	GameState->ActionTurnSerial = 11;
	TestTrue(TEXT("The remaining Burn status ticks on the next end step"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("The second end phase deals one more Burn damage"),
		Unit->CurrentDefense, 18);
	TestEqual(TEXT("The second end phase increments the Unit tick serial"),
		Unit->BurnTickSerial, 2);
	TestEqual(TEXT("The final tick records one Burn damage"),
		Unit->LastBurnTickDamage, 1);
	TestTrue(TEXT("Burn expires after two ticks"),
		Unit->BurnStacks.IsEmpty());

	GameState->ActionTurnSerial = 12;
	TestTrue(TEXT("Expired Burn remains harmless on a later end step"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Expired Burn deals no additional damage"), Unit->CurrentDefense, 18);
	TestEqual(TEXT("Expired Burn does not increment the serial"),
		Unit->BurnTickSerial, 2);
	TestEqual(TEXT("The most recent tick damage remains available for presentation"),
		Unit->LastBurnTickDamage, 1);
	TestEqual(TEXT("Expired Burn clears the compatibility damage summary"),
		Unit->BurnDamagePerTick, 0);
	TestEqual(TEXT("Expired Burn clears the compatibility duration summary"),
		Unit->BurnRemainingTurns, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGLegacyBurnStackCollapseTest,
	"TCG.Status.Burn.LegacyStacksCollapseToOneStatus",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGLegacyBurnStackCollapseTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid UnitId = AddBoardTopCard(
		*GameState, TEXT("LegacyDuplicateBurn"), 0, 0, 1, 20);
	FTCGCardInstance* Unit = GameState->FindCardInstance(UnitId);
	if (!Unit)
	{
		AddError(TEXT("Unable to stage the legacy duplicate Burn fixture."));
		return false;
	}

	const FGuid OlderSourceId = FGuid::NewGuid();
	const FGuid NewerSourceId = FGuid::NewGuid();
	FTCGBurnStack& OlderStatus = Unit->BurnStacks.AddDefaulted_GetRef();
	OlderStatus.AuthoredDamagePerTick = 1;
	OlderStatus.DamagePerTick = 1;
	OlderStatus.RemainingTurns = 2;
	OlderStatus.AppliedActionTurnSerial = 8;
	OlderStatus.SourceUnitCardInstanceId = OlderSourceId;
	OlderStatus.SourceControllerPlayerIndex = 0;
	FTCGBurnStack& NewerStatus = Unit->BurnStacks.AddDefaulted_GetRef();
	NewerStatus.AuthoredDamagePerTick = 1;
	NewerStatus.DamagePerTick = 1;
	NewerStatus.RemainingTurns = 1;
	NewerStatus.AppliedActionTurnSerial = 9;
	NewerStatus.SourceUnitCardInstanceId = NewerSourceId;
	NewerStatus.SourceControllerPlayerIndex = 1;
	// Stage the old combined compatibility summary to verify normalization
	// replaces it with the one surviving status rather than retaining its sum.
	Unit->BurnRemainingTurns = 2;
	Unit->BurnDamagePerTick = 2;

	GameState->ActionTurnSerial = 10;
	TestTrue(TEXT("Legacy duplicate Burn state processes"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Legacy duplicate entries collapse to one status"),
		Unit->BurnStacks.Num(), 1);
	TestEqual(TEXT("Legacy duplicate entries deal Burn damage only once"),
		Unit->CurrentDefense, 19);
	TestEqual(TEXT("The tick snapshot records one Burn damage"),
		Unit->LastBurnTickDamage, 1);
	TestEqual(TEXT("The collapsed status retains the longest duration"),
		Unit->BurnRemainingTurns, 1);
	if (Unit->BurnStacks.Num() == 1)
	{
		TestTrue(TEXT("The collapsed status uses the latest source attribution"),
			Unit->BurnStacks[0].SourceUnitCardInstanceId == NewerSourceId);
		TestEqual(TEXT("The collapsed status uses the latest controller attribution"),
			Unit->BurnStacks[0].SourceControllerPlayerIndex, 1);
	}

	GameState->ActionTurnSerial = 11;
	TestTrue(TEXT("The normalized status resolves its final tick"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("The remaining status deals one damage on the next end phase"),
		Unit->CurrentDefense, 18);
	TestTrue(TEXT("The remaining Burn status expires"),
		Unit->BurnStacks.IsEmpty());
	TestEqual(TEXT("Normalization emits one tick signal per end phase"),
		Unit->BurnTickSerial, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnEndPhaseBatchTest,
	"TCG.Status.Burn.EndPhaseUsesOneDirectStatusBatch",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGBurnEndPhaseBatchTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGEffectStep WatcherBoost;
	WatcherBoost.StepType = ETCGEffectStepType::ModifyAttack;
	WatcherBoost.TargetMode = ETCGEffectTargetMode::SourceCard;
	WatcherBoost.Value = 1;
	FTCGCardEffectRef WatcherEffect;
	WatcherEffect.Trigger = ETCGEffectTrigger::OnOpponentEffectActivated;
	WatcherEffect.EffectId = TEXT("Synthetic_BurnBatchWatcher");
	WatcherEffect.Steps.Add(WatcherBoost);

	UTCG_CardDefinition* WatcherDefinition = AddDefinition(
		*GameState,
		TEXT("BurnBatchWatcher"),
		{ WatcherEffect },
		1,
		4);
	if (!WatcherDefinition)
	{
		AddError(TEXT("Unable to create the synthetic Burn batch watcher."));
		return false;
	}
	const FGuid WatcherId = AddDefinitionCardToBoard(
		*GameState,
		*WatcherDefinition,
		0,
		0);
	const FGuid FirstBurningUnitId = AddBoardTopCard(
		*GameState, TEXT("BurnBatchTargetA"), 1, 0, 1, 6);
	const FGuid SecondBurningUnitId = AddBoardTopCard(
		*GameState, TEXT("BurnBatchTargetB"), 1, 1, 1, 2);
	if (!WatcherId.IsValid()
		|| !FirstBurningUnitId.IsValid()
		|| !SecondBurningUnitId.IsValid())
	{
		AddError(TEXT("Unable to create the synthetic Burn batch cards."));
		return false;
	}

	FTCGCardInstance* FirstBurningUnit =
		GameState->FindCardInstance(FirstBurningUnitId);
	FTCGCardInstance* SecondBurningUnit =
		GameState->FindCardInstance(SecondBurningUnitId);
	FTCGBurnStack& FirstStack = FirstBurningUnit->BurnStacks.AddDefaulted_GetRef();
	FirstStack.DamagePerTick = 1;
	FirstStack.RemainingTurns = 2;
	FirstStack.LastTickActionTurnSerial = INDEX_NONE;
	FTCGBurnStack& SecondStack = SecondBurningUnit->BurnStacks.AddDefaulted_GetRef();
	SecondStack.DamagePerTick = 2;
	SecondStack.RemainingTurns = 2;
	SecondStack.LastTickActionTurnSerial = INDEX_NONE;

	GameState->ActionTurnSerial = 40;
	TestTrue(TEXT("The shared End Phase Burn batch resolves"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	TestEqual(TEXT("The first Unit receives its own Burn amount"),
		GameState->FindCardInstance(FirstBurningUnitId)->CurrentDefense,
		5);
	TestEqual(TEXT("The second Unit receives its lethal Burn amount"),
		GameState->FindCardInstance(SecondBurningUnitId)->CurrentDefense,
		0);
	TestEqual(TEXT("Lethal Burn moves the Unit only after the shared stat batch"),
		GameState->FindCardInstance(SecondBurningUnitId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(TEXT("The direct Burn status batch creates no effect activation"),
		GameState->GetFinalAttack(WatcherId),
		1);

	int32 BurnPresentationBatchCount = 0;
	for (const FTCGCardPresentationEvent& Event :
		GameState->GetDebugCardPresentationEvents())
	{
		if (Event.Kind != ETCGCardPresentationKind::StatChangeBatch
			|| !Event.StatChanges.ContainsByPredicate(
				[](const FTCGCardStatChangePresentationSnapshot& Snapshot)
				{
					return Snapshot.BurnTickDamage > 0;
				}))
		{
			continue;
		}

		BurnPresentationBatchCount++;
		TestEqual(TEXT("One Burn presentation contains both changed Units"),
			Event.StatChanges.Num(),
			2);
	}
	TestEqual(TEXT("All due Burns emit one simultaneous presentation batch"),
		BurnPresentationBatchCount,
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGLegacyDurationOnlyBurnMigrationTest,
	"TCG.Status.Burn.LegacyDurationOnlyStateMigratesToDefaultDamageStack",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGLegacyDurationOnlyBurnMigrationTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid UnitId = AddBoardTopCard(
		*GameState, TEXT("LegacyDurationOnlyBurn"), 0, 0, 1, 8);
	FTCGCardInstance* Unit = GameState->FindCardInstance(UnitId);
	Unit->BurnRemainingTurns = 2;
	Unit->BurnDamagePerTick = 0;
	Unit->BurnAppliedPlacementStepIndex = INDEX_NONE;

	GameState->ActionTurnSerial = 30;
	TestTrue(TEXT("Legacy duration-only Burn processes"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Legacy duration-only Burn defaults to one damage"),
		Unit->CurrentDefense, 7);
	TestEqual(TEXT("Legacy Burn is promoted to one authoritative stack"),
		Unit->BurnStacks.Num(), 1);
	TestEqual(TEXT("Promoted legacy Burn records the default damage"),
		Unit->BurnStacks[0].DamagePerTick, 1);
	TestEqual(TEXT("Promoted legacy Burn has one turn remaining"),
		Unit->BurnStacks[0].RemainingTurns, 1);
	TestEqual(TEXT("Legacy compatibility damage becomes the derived value"),
		Unit->BurnDamagePerTick, 1);
	TestEqual(TEXT("The migrated tick increments the Unit serial once"),
		Unit->BurnTickSerial, 1);
	TestEqual(TEXT("The migrated tick records its actual damage"),
		Unit->LastBurnTickDamage, 1);

	TestTrue(TEXT("Same-serial legacy migration retry is harmless"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Same-serial retry cannot repeat migrated Burn damage"),
		Unit->CurrentDefense, 7);
	TestEqual(TEXT("Same-serial retry cannot consume migrated duration"),
		Unit->BurnRemainingTurns, 1);
	TestEqual(TEXT("Same-serial retry cannot repeat the tick signal"),
		Unit->BurnTickSerial, 1);
	TestEqual(TEXT("Same-serial retry preserves the most recent tick damage"),
		Unit->LastBurnTickDamage, 1);

	GameState->ActionTurnSerial = 31;
	TestTrue(TEXT("Migrated Burn resolves its final tick"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Migrated Burn deals exactly two total damage"),
		Unit->CurrentDefense, 6);
	TestTrue(TEXT("Migrated Burn expires normally"), Unit->BurnStacks.IsEmpty());
	TestEqual(TEXT("Migrated Burn clears its duration summary"),
		Unit->BurnRemainingTurns, 0);
	TestEqual(TEXT("Migrated Burn clears its damage summary"),
		Unit->BurnDamagePerTick, 0);
	TestEqual(TEXT("Migrated Burn emits one signal per ticking end step"),
		Unit->BurnTickSerial, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnReapplicationTimingTest,
	"TCG.Status.Burn.ReapplicationRefreshesWithoutDoubleTick",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGBurnReapplicationTimingTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid UnitId = AddBoardTopCard(
		*GameState, TEXT("RefreshableBurn"), 0, 0, 1, 12);
	GameState->ActionTurnSerial = 20;
	TestTrue(TEXT("The default Burn status applies"),
		GameState->ApplyBurnToCard(UnitId));
	TestTrue(TEXT("Its application end phase ticks immediately"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	const FTCGCardInstance* Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Burn deals damage on its application turn"), Unit->CurrentDefense, 11);
	TestEqual(TEXT("The first tick leaves one turn remaining"),
		Unit->BurnRemainingTurns, 1);

	GameState->ActionTurnSerial = 21;
	TestTrue(TEXT("Reapplying Burn refreshes the status to two turns"),
		GameState->ApplyBurnToCard(UnitId));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Reapplication keeps exactly one Burn status"),
		Unit->BurnStacks.Num(), 1);
	TestEqual(TEXT("Reapplication restores the default duration"),
		Unit->BurnRemainingTurns, 2);
	TestEqual(TEXT("Reapplication does not increase Burn damage"),
		Unit->BurnDamagePerTick, 1);
	TestTrue(TEXT("Another same-turn application refreshes the same status"),
		GameState->ApplyBurnToCard(UnitId));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Repeated application still leaves one status"),
		Unit->BurnStacks.Num(), 1);
	TestEqual(TEXT("Repeated application keeps the refreshed duration"),
		Unit->BurnRemainingTurns, 2);
	TestTrue(TEXT("The refreshed Burn processes once at the shared end step"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("The refreshed status deals one damage"),
		Unit->CurrentDefense, 10);
	TestEqual(TEXT("Both end phases emit one tick serial each"),
		Unit->BurnTickSerial, 2);
	TestEqual(TEXT("The shared tick records one damage"),
		Unit->LastBurnTickDamage, 1);
	TestEqual(TEXT("The refreshed status has one turn remaining"),
		Unit->BurnRemainingTurns, 1);
	TestTrue(TEXT("Retrying status processing in the same serial is harmless"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("Same-serial retry cannot deal Burn damage twice"),
		Unit->CurrentDefense, 10);
	TestEqual(TEXT("Same-serial retry cannot decrement Burn twice"),
		Unit->BurnRemainingTurns, 1);
	TestEqual(TEXT("Same-serial retry cannot increment the tick serial twice"),
		Unit->BurnTickSerial, 2);
	TestEqual(TEXT("Same-serial retry preserves exact tick damage"),
		Unit->LastBurnTickDamage, 1);

	GameState->ActionTurnSerial = 22;
	TestTrue(TEXT("Burn becomes eligible on the following end step"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	Unit = GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("The refreshed status deals its final tick"),
		Unit->CurrentDefense, 9);
	TestEqual(TEXT("The final tick records one damage"),
		Unit->LastBurnTickDamage, 1);
	TestTrue(TEXT("Burn expires after its final tick"),
		Unit->BurnStacks.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseHealingAndEffectDamageTest,
	"TCG.Status.Defense.HealCapAndEffectDamageLethality",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGDefenseHealingAndEffectDamageTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid SourceId = AddBoardTopCard(
		*GameState, TEXT("DefenseEffectSource"), 0, 0, 1, 4);
	const FGuid TargetId = AddBoardTopCard(
		*GameState, TEXT("DefenseEffectTarget"), 1, 0, 1, 4);
	GameState->FindCardInstance(TargetId)->CurrentDefense = 2;

	TestTrue(TEXT("Healing resolves through the generic effect step"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			TargetId,
			ETCGEffectStepType::HealDefense,
			1));
	TestEqual(TEXT("Healing restores current DEF"),
		GameState->FindCardInstance(TargetId)->CurrentDefense,
		3);

	TestTrue(TEXT("An oversized heal still resolves"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			TargetId,
			ETCGEffectStepType::HealDefense,
			10));
	TestEqual(TEXT("Healing cannot exceed printed base DEF"),
		GameState->FindCardInstance(TargetId)->CurrentDefense,
		4);

	TestTrue(TEXT("Nonlethal card-effect damage resolves"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			TargetId,
			ETCGEffectStepType::DealDamage,
			1));
	TestEqual(TEXT("Nonlethal damage reduces current DEF"),
		GameState->FindCardInstance(TargetId)->CurrentDefense,
		3);
	TestEqual(TEXT("A nonlethally damaged card remains on the board"),
		GameState->FindCardInstance(TargetId)->Location,
		ETCGCardLocation::Board);

	TestTrue(TEXT("Lethal card-effect damage resolves"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			TargetId,
			ETCGEffectStepType::DealDamage,
			3));
	TestEqual(TEXT("Lethal damage sends the card to the graveyard"),
		GameState->FindCardInstance(TargetId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(TEXT("The destroyed card records zero current DEF"),
		GameState->FindCardInstance(TargetId)->CurrentDefense,
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSelectedMultiTargetBurnTest,
	"TCG.Status.Burn.SelectedTargetCollectionAppliesToAll",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGSelectedMultiTargetBurnTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid SourceId = AddBoardTopCard(
		*GameState, TEXT("MultiBurnSource"), 0, 0);
	const FGuid Target0Id = AddBoardTopCard(
		*GameState, TEXT("MultiBurnTarget0"), 0, 1);
	const FGuid Target1Id = AddBoardTopCard(
		*GameState, TEXT("MultiBurnTarget1"), 1, 0);
	const FGuid Target2Id = AddBoardTopCard(
		*GameState, TEXT("MultiBurnTarget2"), 1, 1);
	const FGuid NonTargetId = AddBoardTopCard(
		*GameState, TEXT("MultiBurnNonTarget"), 1, 2);

	FTCGEffectStep SelectTargets;
	SelectTargets.StepType = ETCGEffectStepType::SelectTarget;
	SelectTargets.TargetMode = ETCGEffectTargetMode::AnyPlayer;
	SelectTargets.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectTargets.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectTargets.Value = 3;
	SelectTargets.TargetFilter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
	SelectTargets.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectTargets.TargetFilter.bRequireTopCard = true;
	SelectTargets.TargetFilter.bExcludeSourceCard = true;

	FTCGEffectStep ApplyBurn;
	ApplyBurn.StepType = ETCGEffectStepType::ApplyBurn;
	ApplyBurn.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	ApplyBurn.SelectedTargetStepIndex = 0;
	ApplyBurn.Value = 3;

	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnPlay;
	Effect.EffectId = TEXT("Synthetic_ThreeTargetBurn");
	Effect.Steps = { SelectTargets, ApplyBurn };

	FTCGEffectChainEntry Entry = MakePreparedEntry(
		*GameState,
		SourceId,
		Target0Id,
		Effect);
	const TArray<FGuid> DeclaredTargets = { Target0Id, Target1Id, Target2Id };
	Entry.TargetCardInstanceId = Target0Id;
	Entry.SecondaryTargetCardInstanceId = Target0Id;
	Entry.SelectedTargetCardInstanceIds = DeclaredTargets;
	Entry.DeclaredTargetsByStep.Add(0, DeclaredTargets);
	Entry.DeclaredActivationTargetCount = DeclaredTargets.Num();

	TestTrue(TEXT("The prepared three-target Burn link resolves"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry }));
	TestEqual(TEXT("The first selected card receives the full Burn duration"),
		GameState->FindCardInstance(Target0Id)->BurnRemainingTurns,
		3);
	TestEqual(TEXT("The second selected card receives the full Burn duration"),
		GameState->FindCardInstance(Target1Id)->BurnRemainingTurns,
		3);
	TestEqual(TEXT("The third selected card receives the full Burn duration"),
		GameState->FindCardInstance(Target2Id)->BurnRemainingTurns,
		3);
	TestEqual(TEXT("An unselected card receives no Burn"),
		GameState->FindCardInstance(NonTargetId)->BurnRemainingTurns,
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurningCardAttackValueTest,
	"TCG.Status.Burn.BurningFieldCountDrivesAttackValue",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGBurningCardAttackValueTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid SourceId = AddBoardTopCard(
		*GameState, TEXT("BurnCountSource"), 0, 0, 2, 3);
	const FGuid TargetId = AddBoardTopCard(
		*GameState, TEXT("BurnCountAttackTarget"), 1, 0, 2, 3);
	const FGuid BurningOwnId = AddBoardTopCard(
		*GameState, TEXT("BurnCountOwn"), 0, 1, 1, 3);
	const FGuid BurningOpponentId = AddBoardTopCard(
		*GameState, TEXT("BurnCountOpponent"), 1, 1, 1, 3);

	TestTrue(TEXT("The controller's field card starts burning"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			BurningOwnId,
			ETCGEffectStepType::ApplyBurn,
			2));
	TestTrue(TEXT("The opponent's field card starts burning"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			BurningOpponentId,
			ETCGEffectStepType::ApplyBurn,
			2));

	TestTrue(TEXT("The dynamic ATK step resolves"),
		ResolveSingleTargetStep(
			*GameState,
			SourceId,
			TargetId,
			ETCGEffectStepType::ModifyAttack,
			1,
			ETCGEffectValueMode::BurningCardsOnFieldAllPlayers));
	TestEqual(TEXT("One ATK is granted for each of both players' burning cards"),
		GameState->FindCardInstance(TargetId)->AttackModifier,
		2);
	TestEqual(TEXT("The target's final ATK includes the two-card Burn count"),
		GameState->GetFinalAttack(TargetId),
		4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAdjacentFormerZoneFilterTest,
	"TCG.Status.Targeting.AdjacencyUsesOwnAndMirroredFormerZone",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGAdjacentFormerZoneFilterTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid SourceId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneSource"), 0, 1);
	const FGuid OwnLeftId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneOwnLeft"), 0, 0);
	const FGuid OwnRightId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneOwnRight"), 0, 2);
	const FGuid OwnFarId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneOwnFar"), 0, 3);
	const FGuid EnemyFacingId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneEnemyFacing"), 1, 2);
	const FGuid EnemyFacingNeighborId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneEnemyNeighbor"), 1, 3);
	const FGuid EnemyFarId = AddBoardTopCard(
		*GameState, TEXT("FormerZoneEnemyFar"), 1, 0);

	const FGuid SourceStackId = GameState->FindCardInstance(SourceId)->StackId;
	TestTrue(TEXT("The source leaves its field zone through the movement API"),
		GameState->MoveStackToLocation(
			SourceStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("The source remembers its former field zone"),
		GameState->FindCardInstance(SourceId)->LastBoardZoneId,
		ATCG_GameState::GetFieldZoneId(0, 1));

	const FTCGEffectTargetFilter OwnFilter =
		MakeAdjacentBoardFilter(ETCGEffectTargetMode::Controller);
	TestTrue(TEXT("An immediately adjacent own lane remains eligible after source death"),
		GameState->IsCardEligibleForEffectTarget(
			*GameState->FindCardInstance(OwnLeftId),
			OwnFilter,
			0,
			SourceId));
	TestTrue(TEXT("The immediately adjacent own lane to the right remains eligible"),
		GameState->IsCardEligibleForEffectTarget(
			*GameState->FindCardInstance(OwnRightId),
			OwnFilter,
			0,
			SourceId));
	TestFalse(TEXT("A farther own lane is not adjacent"),
		GameState->IsCardEligibleForEffectTarget(
			*GameState->FindCardInstance(OwnFarId),
			OwnFilter,
			0,
			SourceId));

	const FTCGEffectTargetFilter OpponentFilter =
		MakeAdjacentBoardFilter(ETCGEffectTargetMode::Opponent);
	TestTrue(TEXT("The mirrored directly-facing enemy lane is eligible"),
		GameState->IsCardEligibleForEffectTarget(
			*GameState->FindCardInstance(EnemyFacingId),
			OpponentFilter,
			0,
			SourceId));
	TestTrue(TEXT("One horizontal step from the mirrored enemy lane is eligible"),
		GameState->IsCardEligibleForEffectTarget(
			*GameState->FindCardInstance(EnemyFacingNeighborId),
			OpponentFilter,
			0,
			SourceId));
	TestFalse(TEXT("An enemy lane farther than one step from facing is not eligible"),
		GameState->IsCardEligibleForEffectTarget(
			*GameState->FindCardInstance(EnemyFarId),
			OpponentFilter,
			0,
			SourceId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeathmarkLifecycleSerialTest,
	"TCG.Status.Deathmark.ApplicationAndActivationSerials",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGDeathmarkLifecycleSerialTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid CursedId = AddBoardTopCard(
		*GameState,
		TEXT("DeathmarkSerialCursedUnit"),
		0,
		1);
	const FTCGCardInstance* Cursed = GameState->FindCardInstance(CursedId);
	TestEqual(TEXT("Deathmark application serial starts at zero"),
		Cursed->DeathmarkAppliedSerial,
		0);
	TestEqual(TEXT("Deathmark activation serial starts at zero"),
		Cursed->DeathmarkActivatedSerial,
		0);

	TestTrue(TEXT("First Deathmark application succeeds"),
		GameState->GrantBurnAdjacentAlliesOnDeath(CursedId, 2));
	Cursed = GameState->FindCardInstance(CursedId);
	TestEqual(TEXT("First application advances its serial"),
		Cursed->DeathmarkAppliedSerial,
		1);
	TestEqual(TEXT("First application stores its duration"),
		Cursed->GrantedBurnAdjacentAlliesOnDeathTurns,
		2);

	TestTrue(TEXT("A shorter Deathmark reapplication still succeeds"),
		GameState->GrantBurnAdjacentAlliesOnDeath(CursedId, 1));
	Cursed = GameState->FindCardInstance(CursedId);
	TestEqual(TEXT("Every successful reapplication advances its serial"),
		Cursed->DeathmarkAppliedSerial,
		2);
	TestEqual(TEXT("A shorter reapplication does not reduce the active duration"),
		Cursed->GrantedBurnAdjacentAlliesOnDeathTurns,
		2);

	TestFalse(TEXT("An invalid zero-duration application fails"),
		GameState->GrantBurnAdjacentAlliesOnDeath(CursedId, 0));
	Cursed = GameState->FindCardInstance(CursedId);
	TestEqual(TEXT("A failed application does not advance its serial"),
		Cursed->DeathmarkAppliedSerial,
		2);

	// No adjacent allies are present. Deathmark still activates and consumes once
	// when the marked Unit dies; recipient count must not control lifecycle cues.
	TArray<FTCGEffectChainEntry> DeathChain;
	TestEqual(TEXT("Deathmark with no adjacent allies appends no Burn links"),
		GameState->AppendGrantedOnDeathEffects(CursedId, DeathChain),
		0);
	Cursed = GameState->FindCardInstance(CursedId);
	TestEqual(TEXT("Zero-recipient activation consumes the Deathmark"),
		Cursed->GrantedBurnAdjacentAlliesOnDeathTurns,
		0);
	TestEqual(TEXT("Zero-recipient activation advances exactly once"),
		Cursed->DeathmarkActivatedSerial,
		1);

	TestEqual(TEXT("A consumed Deathmark cannot append a second time"),
		GameState->AppendGrantedOnDeathEffects(CursedId, DeathChain),
		0);
	Cursed = GameState->FindCardInstance(CursedId);
	TestEqual(TEXT("Repeated processing does not advance activation again"),
		Cursed->DeathmarkActivatedSerial,
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGrantedBurnOnDeathTest,
	"TCG.Status.Burn.GrantedOnDeathBurnsOnlyAdjacentAllies",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGGrantedBurnOnDeathTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid EnemySourceId = AddBoardTopCard(
		*GameState, TEXT("DeathmarkEffectSource"), 1, 3, 1, 3);
	const FGuid OppositeOwnerAdjacentIndexId = AddBoardTopCard(
		*GameState, TEXT("DeathmarkOppositeOwnerAdjacentIndex"), 1, 0);
	const FGuid CursedId = AddBoardTopCard(
		*GameState, TEXT("DeathmarkCursedUnit"), 0, 1, 1, 1);
	const FGuid AdjacentLeftId = AddBoardTopCard(
		*GameState, TEXT("DeathmarkAdjacentLeft"), 0, 0);
	const FGuid AdjacentRightId = AddBoardTopCard(
		*GameState, TEXT("DeathmarkAdjacentRight"), 0, 2);
	const FGuid NonAdjacentId = AddBoardTopCard(
		*GameState, TEXT("DeathmarkNonAdjacent"), 0, 3);

	TestTrue(TEXT("The runtime On Death Burn is granted through its effect step"),
		ResolveSingleTargetStep(
			*GameState,
			EnemySourceId,
			CursedId,
			ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath,
			2));
	TestEqual(TEXT("The cursed card stores the two-turn deathmark"),
		GameState->FindCardInstance(CursedId)->GrantedBurnAdjacentAlliesOnDeathTurns,
		2);
	TestEqual(TEXT("Granting the deathmark does not Burn the source"),
		GameState->FindCardInstance(EnemySourceId)->BurnRemainingTurns,
		0);
	TestEqual(TEXT("Granting the deathmark does not Burn the cursed card"),
		GameState->FindCardInstance(CursedId)->BurnRemainingTurns,
		0);

	TestTrue(TEXT("Lethal damage destroys the cursed card through the effect pipeline"),
		ResolveSingleTargetStep(
			*GameState,
			EnemySourceId,
			CursedId,
			ETCGEffectStepType::DealDamage,
			1));
	TestEqual(TEXT("The cursed card is in the graveyard"),
		GameState->FindCardInstance(CursedId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(TEXT("The adjacent left ally burns"),
		GameState->FindCardInstance(AdjacentLeftId)->BurnRemainingTurns,
		2);
	TestEqual(TEXT("The adjacent right ally burns"),
		GameState->FindCardInstance(AdjacentRightId)->BurnRemainingTurns,
		2);
	TestEqual(TEXT("A nonadjacent ally does not burn"),
		GameState->FindCardInstance(NonAdjacentId)->BurnRemainingTurns,
		0);
	TestEqual(TEXT("An adjacent-index card owned by the opposing player does not burn"),
		GameState->FindCardInstance(OppositeOwnerAdjacentIndexId)->BurnRemainingTurns,
		0);
	TestEqual(TEXT("The one-shot granted deathmark is consumed"),
		GameState->FindCardInstance(CursedId)->GrantedBurnAdjacentAlliesOnDeathTurns,
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPrintedOnPlayWatcherFilterTest,
	"TCG.Status.Triggers.PrintedOnPlayWatcherFilter",
	TCGStatusEffectMechanicsTests::TestFlags)

bool FTCGPrintedOnPlayWatcherFilterTest::RunTest(const FString& Parameters)
{
	using namespace TCGStatusEffectMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGEffectStep WatcherBoost;
	WatcherBoost.StepType = ETCGEffectStepType::ModifyAttack;
	WatcherBoost.TargetMode = ETCGEffectTargetMode::SourceCard;
	WatcherBoost.Value = 1;
	FTCGCardEffectRef WatcherEffect;
	WatcherEffect.Trigger = ETCGEffectTrigger::OnYourUnitPlayed;
	WatcherEffect.EffectId = TEXT("Synthetic_OnPlayWatcher");
	WatcherEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	WatcherEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
	WatcherEffect.TriggerFilter.bRequireTopCard = true;
	WatcherEffect.TriggerFilter.bRequirePrintedOnPlayEffect = true;
	WatcherEffect.bResolveImmediatelyAsPassive = true;
	WatcherEffect.Steps.Add(WatcherBoost);

	FTCGEffectStep PrintedOnPlayStep;
	PrintedOnPlayStep.StepType = ETCGEffectStepType::ModifyAttack;
	PrintedOnPlayStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	PrintedOnPlayStep.Value = 1;
	FTCGCardEffectRef PrintedOnPlayEffect;
	PrintedOnPlayEffect.Trigger = ETCGEffectTrigger::OnPlay;
	PrintedOnPlayEffect.EffectId = TEXT("Synthetic_PrintedOnPlay");
	PrintedOnPlayEffect.Steps.Add(PrintedOnPlayStep);

	UTCG_CardDefinition* WatcherDefinition = AddDefinition(
		*GameState,
		TEXT("PrintedOnPlayWatcher"),
		{ WatcherEffect },
		2,
		4);
	UTCG_CardDefinition* PlainDefinition = AddDefinition(
		*GameState,
		TEXT("PlainPlayedUnit"),
		{});
	UTCG_CardDefinition* OnPlayDefinition = AddDefinition(
		*GameState,
		TEXT("OnPlayPlayedUnit"),
		{ PrintedOnPlayEffect });

	const FGuid WatcherId = AddDefinitionCardToBoard(
		*GameState, *WatcherDefinition, 0, 0);
	const FGuid PlainId = AddDefinitionCardToBoard(
		*GameState, *PlainDefinition, 0, 1);
	const FGuid OnPlayId = AddDefinitionCardToBoard(
		*GameState, *OnPlayDefinition, 0, 2);
	if (!WatcherId.IsValid() || !PlainId.IsValid() || !OnPlayId.IsValid())
	{
		AddError(TEXT("Unable to create the synthetic watcher cards."));
		return false;
	}

	TArray<FTCGEffectChainEntry> PlainResponses;
	TestEqual(TEXT("A card without On Play produces no filtered watcher response"),
		GameState->AppendUnitPlayedResponsesToEventChain(PlainId, PlainResponses),
		0);
	TestEqual(TEXT("The rejected plain event does not modify the watcher"),
		GameState->GetFinalAttack(WatcherId),
		2);

	TArray<FTCGEffectChainEntry> OnPlayChain;
	TestEqual(TEXT("The played card contributes its own On Play chain link"),
		GameState->BuildStackOnPlayEffectChain(OnPlayId, OnPlayChain),
		1);
	const int32 ChainSizeBeforePassive = OnPlayChain.Num();
	GameState->AppendUnitPlayedResponsesToEventChain(OnPlayId, OnPlayChain);
	TestEqual(TEXT("The passive watcher adds no effect-chain link"),
		OnPlayChain.Num(),
		ChainSizeBeforePassive);
	TestFalse(TEXT("No chain link is sourced by the passive watcher"),
		OnPlayChain.ContainsByPredicate(
			[WatcherId](const FTCGEffectChainEntry& Entry)
			{
				return Entry.SourceCardInstanceId == WatcherId;
			}));
	TestEqual(TEXT("The passive watcher gains ATK immediately"),
		GameState->GetFinalAttack(WatcherId),
		3);
	TestTrue(TEXT("The played card's ordinary On Play chain still resolves"),
		GameState->ResolveEffectChain(OnPlayChain));
	TestEqual(TEXT("Resolving the ordinary chain does not apply the passive twice"),
		GameState->GetFinalAttack(WatcherId),
		3);
	TestEqual(TEXT("The played card's own On Play effect resolves normally"),
		GameState->GetFinalAttack(OnPlayId),
		2);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
