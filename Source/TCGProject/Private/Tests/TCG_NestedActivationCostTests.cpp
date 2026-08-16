#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGNestedActivationCostTests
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGActivationCostTriggerOrderingTest,
	"TCG.Effects.Timing.ActivationCostTriggersWaitForNextChain",
	TCGNestedActivationCostTests::TestFlags)

bool FTCGActivationCostTriggerOrderingTest::RunTest(const FString& Parameters)
{
	using namespace TCGNestedActivationCostTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* CostSourceDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	CostSourceDefinition->CardDefinitionId = TEXT("TimingNestedCostSource");
	CostSourceDefinition->DisplayName = FText::FromString(TEXT("Timing Nested Cost Source"));
	CostSourceDefinition->Element = ETCGCardElement::Water;
	CostSourceDefinition->BaseAttack = 1;

	FTCGCardEffectRef CostCreatedTrigger;
	CostCreatedTrigger.Trigger = ETCGEffectTrigger::OnSentToGraveyard;
	FTCGEffectStep TriggerDrawStep;
	TriggerDrawStep.StepType = ETCGEffectStepType::DrawCards;
	TriggerDrawStep.TargetMode = ETCGEffectTargetMode::Controller;
	TriggerDrawStep.Timing = ETCGEffectStepTiming::Resolution;
	TriggerDrawStep.Value = 1;
	CostCreatedTrigger.Steps.Add(TriggerDrawStep);
	CostSourceDefinition->Effects.Add(CostCreatedTrigger);
	GameState->DebugCardDefinitions.Add(CostSourceDefinition);

	FTCGCardInstance* CostSource = GameState->AddCardInstanceFromDefinition(
		CostSourceDefinition,
		0,
		ETCGCardLocation::Hand);
	TestNotNull(TEXT("The activation-cost source was created"), CostSource);
	if (!CostSource)
	{
		return false;
	}

	const FGuid LowerDeckCardId = GameState->AddCardInstance(
		TEXT("TimingParentDraw"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck).CardInstanceId;
	const FGuid TopDeckCardId = GameState->AddCardInstance(
		TEXT("TimingNestedTriggerDraw"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck).CardInstanceId;

	FTCGCardEffectRef ParentEffect;
	ParentEffect.Trigger = ETCGEffectTrigger::OnPlay;

	FTCGEffectStep DiscardAsCost;
	DiscardAsCost.StepType = ETCGEffectStepType::DiscardSource;
	DiscardAsCost.TargetMode = ETCGEffectTargetMode::SourceCard;
	DiscardAsCost.Timing = ETCGEffectStepTiming::ActivationCost;
	ParentEffect.Steps.Add(DiscardAsCost);

	FTCGEffectStep ParentDrawStep;
	ParentDrawStep.StepType = ETCGEffectStepType::DrawCards;
	ParentDrawStep.TargetMode = ETCGEffectTargetMode::Controller;
	ParentDrawStep.Timing = ETCGEffectStepTiming::Resolution;
	ParentDrawStep.Value = 1;
	ParentEffect.Steps.Add(ParentDrawStep);

	FTCGEffectChainEntry ParentEntry;
	ParentEntry.SourceCardInstanceId = CostSource->CardInstanceId;
	ParentEntry.TargetCardInstanceId = CostSource->CardInstanceId;
	ParentEntry.SourceCardDefinitionId = CostSource->CardDefinitionId;
	ParentEntry.ControllerPlayerIndex = 0;
	ParentEntry.Trigger = ParentEffect.Trigger;
	ParentEntry.EffectRef = ParentEffect;
	ParentEntry.bRequiresSourceOnBoard = false;
	ParentEntry.bRequiresTargetOnBoard = false;

	TArray<FTCGEffectChainEntry> ParentChain{ParentEntry};
	TestTrue(
		TEXT("The paid parent completes, followed by the deferred cost-created trigger chain"),
		GameState->ResolveEffectChain(ParentChain));

	const FTCGCardInstance* DiscardedSource =
		GameState->FindCardInstance(CostSource->CardInstanceId);
	const FTCGCardInstance* ParentDraw =
		GameState->FindCardInstance(TopDeckCardId);
	const FTCGCardInstance* DeferredTriggerDraw =
		GameState->FindCardInstance(LowerDeckCardId);
	TestNotNull(TEXT("The paid source still exists"), DiscardedSource);
	TestNotNull(TEXT("The parent draw still exists"), ParentDraw);
	TestNotNull(TEXT("The deferred-trigger draw still exists"), DeferredTriggerDraw);

	if (DiscardedSource)
	{
		TestEqual(
			TEXT("The activation cost remains paid"),
			DiscardedSource->Location,
			ETCGCardLocation::Graveyard);
	}
	if (ParentDraw)
	{
		TestEqual(
			TEXT("The paid parent resolves first and draws the former top card"),
			ParentDraw->Location,
			ETCGCardLocation::Hand);
		TestEqual(
			TEXT("The parent draw enters the hand first"),
			ParentDraw->LocationIndex,
			0);
	}
	if (DeferredTriggerDraw)
	{
		TestEqual(
			TEXT("The trigger created by the cost resolves in the next chain"),
			DeferredTriggerDraw->Location,
			ETCGCardLocation::Hand);
		TestEqual(
			TEXT("The deferred trigger draw enters the hand second"),
			DeferredTriggerDraw->LocationIndex,
			1);
	}
	TestFalse(
		TEXT("Nested activation-cost triggers do not strand a player choice"),
		GameState->HasPendingOptionalEffectChoice());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
