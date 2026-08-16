#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGPermanentStatModifierTests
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

	FTCGCardInstance* AddImmediateDiscardWatcher(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const ETCGEffectStepType StatStepType)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Dark;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = 2;

		FTCGCardEffectRef WatcherEffect;
		WatcherEffect.Trigger = ETCGEffectTrigger::OnCardDiscardedByEffect;
		WatcherEffect.EffectId = FName(*FString::Printf(
			TEXT("%s_DiscardWatcher"),
			DefinitionName));
		WatcherEffect.GlobalDeckEventScope = ETCGGlobalDeckEventScope::Controller;
		WatcherEffect.bUseSourceFilter = true;
		WatcherEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		WatcherEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Board;
		WatcherEffect.SourceFilter.bRequireTopCard = true;
		WatcherEffect.bResolveImmediatelyAsPassive = true;

		FTCGEffectStep StatStep;
		StatStep.StepType = StatStepType;
		StatStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		StatStep.ValueMode = ETCGEffectValueMode::Fixed;
		StatStep.Value = 1;
		StatStep.SelectionMode = ETCGEffectSelectionMode::Automatic;
		StatStep.Timing = ETCGEffectStepTiming::Resolution;
		WatcherEffect.Steps.Add(StatStep);
		Definition->Effects.Add(WatcherEffect);
		GameState.DebugCardDefinitions.Add(Definition);

		FTCGCardInstance* Watcher = GameState.AddCardInstanceFromDefinition(
			Definition,
			0,
			ETCGCardLocation::Board);
		if (Watcher)
		{
			Watcher->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
			Watcher->StackId = FGuid::NewGuid();
			Watcher->StackIndex = 0;
		}
		return Watcher;
	}

	FGuid AddDiscardableCard(ATCG_GameState& GameState, const TCHAR* Name)
	{
		return GameState.AddCardInstance(
			FName(Name),
			ETCGCardElement::Dark,
			1,
			0,
			ETCGCardLocation::Hand,
			1,
			1).CardInstanceId;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGImmediateDiscardDefenseWatcherTest,
	"TCG.Stats.PersistentModifiers.DiscardWatcherGainsDefenseImmediately",
	TCGPermanentStatModifierTests::TestFlags)

bool FTCGImmediateDiscardDefenseWatcherTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPermanentStatModifierTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardInstance* Watcher = AddImmediateDiscardWatcher(
		*GameState,
		TEXT("Synthetic_DefenseDiscardWatcher"),
		ETCGEffectStepType::ModifyDefense);
	if (!Watcher)
	{
		return false;
	}
	const FGuid WatcherId = Watcher->CardInstanceId;
	const FGuid FirstDiscardId = AddDiscardableCard(
		*GameState,
		TEXT("Synthetic_DefenseDiscardA"));
	const FGuid SecondDiscardId = AddDiscardableCard(
		*GameState,
		TEXT("Synthetic_DefenseDiscardB"));

	TestTrue(TEXT("Two cards are discarded as one effect event"),
		GameState->MoveCardsToLocationSimultaneously(
			{ FirstDiscardId, SecondDiscardId },
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));

	Watcher = GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("The passive resolves once for each discarded card"),
		Watcher ? Watcher->DefenseModifier : INDEX_NONE,
		2);
	TestEqual(TEXT("Permanent DEF raises the effective maximum"),
		GameState->GetEffectiveMaximumDefense(WatcherId),
		4);
	TestEqual(TEXT("Permanent DEF raises current DEF while preserving damage"),
		Watcher ? Watcher->CurrentDefense : INDEX_NONE,
		4);
	TestEqual(TEXT("The DEF watcher does not change ATK"),
		Watcher ? Watcher->AttackModifier : INDEX_NONE,
		0);
	TestFalse(TEXT("The immediate passive opens no player choice"),
		GameState->HasAnyPendingEffectChoice());

	if (Watcher)
	{
		Watcher->CurrentDefense = 1;
	}
	TestTrue(TEXT("The modified Unit can be healed"),
		GameState->HealCardDefense(WatcherId, 99));
	TestEqual(TEXT("Healing caps at the modified maximum DEF"),
		GameState->GetCurrentDefense(WatcherId),
		4);

	TestTrue(TEXT("The modified Unit can leave the field"),
		GameState->MoveCardToLocation(
			WatcherId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestTrue(TEXT("The modified Unit can re-enter an empty field zone"),
		GameState->PlaceCardAsNewStack(
			WatcherId,
			ATCG_GameState::GetFieldZoneId(0, 0)));
	Watcher = GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("Permanent DEF survives leaving and re-entering play"),
		Watcher ? Watcher->DefenseModifier : INDEX_NONE,
		2);
	TestEqual(TEXT("Re-entry resets current DEF to the modified maximum"),
		Watcher ? Watcher->CurrentDefense : INDEX_NONE,
		4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGImmediateDiscardAttackWatcherTest,
	"TCG.Stats.PersistentModifiers.DiscardWatcherGainsAttackForActivationCost",
	TCGPermanentStatModifierTests::TestFlags)

bool FTCGImmediateDiscardAttackWatcherTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGPermanentStatModifierTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardInstance* Watcher = AddImmediateDiscardWatcher(
		*GameState,
		TEXT("Synthetic_AttackDiscardWatcher"),
		ETCGEffectStepType::ModifyAttack);
	if (!Watcher)
	{
		return false;
	}
	const FGuid WatcherId = Watcher->CardInstanceId;
	const FGuid DiscardId = AddDiscardableCard(
		*GameState,
		TEXT("Synthetic_ActivationCostDiscard"));

	TestTrue(TEXT("A hand card can be discarded as an activation cost"),
		GameState->MoveCardToLocation(
			DiscardId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::ActivationCost));

	Watcher = GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("An activation-cost discard triggers the passive exactly once"),
		Watcher ? Watcher->AttackModifier : INDEX_NONE,
		1);
	TestEqual(TEXT("The +1/0 passive updates final ATK"),
		GameState->GetFinalAttack(WatcherId),
		2);
	TestEqual(TEXT("The ATK watcher does not change permanent DEF"),
		Watcher ? Watcher->DefenseModifier : INDEX_NONE,
		0);
	TestFalse(TEXT("The activation-cost watcher opens no chain choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
