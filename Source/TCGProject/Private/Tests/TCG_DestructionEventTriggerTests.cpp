#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGDestructionEventTriggerTests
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
		const int32 Attack = 1,
		const int32 Defense = 3)
	{
		UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->CardKind = ETCGCardKind::Unit;
		Definition->Element = ETCGCardElement::Dark;
		Definition->Cost = 1;
		Definition->BaseAttack = Attack;
		Definition->BaseDefense = Defense;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddBoardUnit(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const int32 PlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			PlayerIndex,
			ETCGCardLocation::Board);
		if (!Card)
		{
			return FGuid();
		}
		Card->ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
		Card->StackId = FGuid::NewGuid();
		Card->StackIndex = 0;
		return Card->CardInstanceId;
	}

	FGuid AddHandUnit(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const int32 PlayerIndex)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			PlayerIndex,
			ETCGCardLocation::Hand);
		return Card ? Card->CardInstanceId : FGuid();
	}

	FTCGEffectStep MakeSelfAttackBoostStep()
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::ModifyAttack;
		Step.TargetMode = ETCGEffectTargetMode::SourceCard;
		Step.Value = 1;
		return Step;
	}

	void ApplyLethalBurn(
		ATCG_GameState& GameState,
		const FGuid& CardInstanceId,
		const int32 ActionTurnSerial)
	{
		FTCGCardInstance* Card = GameState.FindCardInstance(CardInstanceId);
		if (!Card)
		{
			return;
		}
		FTCGBurnStack& Burn = Card->BurnStacks.AddDefaulted_GetRef();
		Burn.AuthoredDamagePerTick = 1;
		Burn.DamagePerTick = 1;
		Burn.RemainingTurns = 1;
		Burn.LastTickActionTurnSerial = ActionTurnSerial - 1;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGlobalDestructionWatcherEventScopeTest,
	"TCG.Effects.Triggers.GlobalDestructionWatcherOncePerEvent",
	TCGDestructionEventTriggerTests::TestFlags)

bool FTCGGlobalDestructionWatcherEventScopeTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDestructionEventTriggerTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef WatcherEffect;
	WatcherEffect.Trigger = ETCGEffectTrigger::OnAnyUnitDestroyed;
	WatcherEffect.EffectId = TEXT("Synthetic_GlobalDestructionWatcher");
	WatcherEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
	WatcherEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::None;
	WatcherEffect.TriggerFilter.bRequireTopCard = false;
	WatcherEffect.Steps.Add(MakeSelfAttackBoostStep());
	TestFalse(TEXT("The fixture intentionally omits the legacy opt-in flag"),
		WatcherEffect.bOncePerEvent);

	UTCG_CardDefinition* WatcherDefinition = AddDefinition(
		*GameState,
		TEXT("Synthetic_GlobalDestructionWatcherUnit"),
		{ WatcherEffect });
	UTCG_CardDefinition* VictimDefinition = AddDefinition(
		*GameState,
		TEXT("Synthetic_DestructionVictim"));
	const FGuid WatcherId = AddBoardUnit(
		*GameState, *WatcherDefinition, 0, 0);
	const FGuid FirstVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 0);
	const FGuid SecondVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 1);
	if (!WatcherId.IsValid()
		|| !FirstVictimId.IsValid()
		|| !SecondVictimId.IsValid())
	{
		AddError(TEXT("Unable to stage the destruction-event fixture."));
		return false;
	}

	const FGuid FirstStackId =
		GameState->FindCardInstance(FirstVictimId)->StackId;
	const FGuid SecondStackId =
		GameState->FindCardInstance(SecondVictimId)->StackId;
	TestTrue(TEXT("Two Units are destroyed in one atomic movement event"),
		GameState->MoveStacksToLocationSimultaneously(
			{ FirstStackId, SecondStackId },
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("The watcher activates once for the two-member event"),
		GameState->GetFinalAttack(WatcherId),
		2);

	const FGuid ThirdVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 2);
	const FGuid FourthVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 3);
	TestTrue(TEXT("A later first destruction event resolves"),
		GameState->MoveStackToLocation(
			GameState->FindCardInstance(ThirdVictimId)->StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestTrue(TEXT("A later second destruction event resolves"),
		GameState->MoveStackToLocation(
			GameState->FindCardInstance(FourthVictimId)->StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("Separate destruction events each activate the watcher"),
		GameState->GetFinalAttack(WatcherId),
		4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnDestructionBatchWatcherEventScopeTest,
	"TCG.Effects.Triggers.LethalBurnBatchOncePerEvent",
	TCGDestructionEventTriggerTests::TestFlags)

bool FTCGBurnDestructionBatchWatcherEventScopeTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDestructionEventTriggerTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef AfterburnWatcher;
	AfterburnWatcher.Trigger = ETCGEffectTrigger::OnAnyUnitDestroyedByBurn;
	AfterburnWatcher.EffectId = TEXT("Synthetic_AfterburnWatcher");
	AfterburnWatcher.bUseSourceFilter = true;
	AfterburnWatcher.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	AfterburnWatcher.SourceFilter.RequiredLocation = ETCGCardLocation::Hand;
	AfterburnWatcher.SourceFilter.bRequireTopCard = false;
	AfterburnWatcher.TriggerFilter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
	AfterburnWatcher.TriggerFilter.RequiredLocation = ETCGCardLocation::None;
	AfterburnWatcher.TriggerFilter.bRequireTopCard = false;
	FTCGEffectStep GainAetherStep;
	GainAetherStep.StepType = ETCGEffectStepType::GainAether;
	GainAetherStep.TargetMode = ETCGEffectTargetMode::None;
	GainAetherStep.Value = 1;
	AfterburnWatcher.Steps.Add(GainAetherStep);

	UTCG_CardDefinition* WatcherDefinition = AddDefinition(
		*GameState,
		TEXT("Synthetic_AfterburnResponder"),
		{ AfterburnWatcher });
	UTCG_CardDefinition* VictimDefinition = AddDefinition(
		*GameState,
		TEXT("Synthetic_LethalBurnVictim"),
		{},
		1,
		1);
	const FGuid WatcherId = AddHandUnit(
		*GameState, *WatcherDefinition, 0);
	const FGuid FirstVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 0);
	const FGuid SecondVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 1);
	if (!WatcherId.IsValid()
		|| !FirstVictimId.IsValid()
		|| !SecondVictimId.IsValid())
	{
		AddError(TEXT("Unable to stage the lethal Burn fixture."));
		return false;
	}

	GameState->ActionTurnSerial = 100;
	ApplyLethalBurn(*GameState, FirstVictimId, GameState->ActionTurnSerial);
	ApplyLethalBurn(*GameState, SecondVictimId, GameState->ActionTurnSerial);
	TestTrue(TEXT("One End Phase resolves both lethal Burn recipients"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	TestEqual(TEXT("Both Units reach the graveyard"),
		static_cast<int32>(
			GameState->FindCardInstance(FirstVictimId)->Location
				== ETCGCardLocation::Graveyard)
			+ static_cast<int32>(
				GameState->FindCardInstance(SecondVictimId)->Location
					== ETCGCardLocation::Graveyard),
		2);
	TestEqual(TEXT("The hand responder activates once for the shared Burn event"),
		GameState->GetCurrentAether(0),
		1);

	const FGuid LaterVictimId = AddBoardUnit(
		*GameState, *VictimDefinition, 1, 2);
	GameState->ActionTurnSerial = 101;
	ApplyLethalBurn(*GameState, LaterVictimId, GameState->ActionTurnSerial);
	TestTrue(TEXT("A later lethal Burn event resolves"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	TestEqual(TEXT("The later event activates the responder again"),
		GameState->GetCurrentAether(0),
		2);
	return true;
}

#endif
