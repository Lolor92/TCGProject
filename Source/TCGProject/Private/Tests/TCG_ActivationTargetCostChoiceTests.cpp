#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGActivationTargetCostChoiceTests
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

	FTCGCardInstance& AddBoardTopCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			1,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card;
	}

	FGuid AddMaterialUnderBoardTop(
		ATCG_GameState& GameState,
		const FGuid& TopCardInstanceId)
	{
		FTCGCardInstance* TopCard =
			GameState.FindCardInstance(TopCardInstanceId);
		if (!TopCard)
		{
			return FGuid();
		}

		const FGuid StackId = TopCard->StackId;
		const FName ZoneId = TopCard->ZoneId;
		const int32 OwnerPlayerIndex = TopCard->OwnerPlayerIndex;
		TopCard->StackIndex = 1;

		FTCGCardInstance& Material = GameState.AddCardInstance(
			TEXT("TargetCostEssence"),
			ETCGCardElement::Water,
			1,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		Material.ZoneId = ZoneId;
		Material.StackId = StackId;
		Material.StackIndex = 0;
		return Material.CardInstanceId;
	}

	FTCGCardEffectRef MakeTargetBoundDetachCostEffect()
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

		FTCGEffectStep TargetStep;
		TargetStep.StepType = ETCGEffectStepType::SelectTarget;
		TargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		TargetStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		TargetStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		TargetStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
		TargetStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
		TargetStep.TargetFilter.bRequireTopCard = true;
		EffectRef.Steps.Add(TargetStep);

		FTCGEffectStep CostStep;
		CostStep.StepType = ETCGEffectStepType::DetachMaterials;
		CostStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		CostStep.Timing = ETCGEffectStepTiming::ActivationCost;
		CostStep.Value = 1;
		CostStep.SelectedTargetStepIndex = 0;
		EffectRef.Steps.Add(CostStep);

		FTCGEffectStep ResolutionStep;
		ResolutionStep.StepType = ETCGEffectStepType::ModifyAttack;
		ResolutionStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
		ResolutionStep.Value = 1;
		EffectRef.Steps.Add(ResolutionStep);
		return EffectRef;
	}

	FTCGEffectChainEntry MakeEntry(
		const FTCGCardInstance& Source,
		const FTCGCardEffectRef& EffectRef)
	{
		FTCGEffectChainEntry Entry;
		Entry.SourceCardInstanceId = Source.CardInstanceId;
		Entry.TargetCardInstanceId = Source.CardInstanceId;
		Entry.SourceCardDefinitionId = Source.CardDefinitionId;
		Entry.ControllerPlayerIndex = Source.OwnerPlayerIndex;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		return Entry;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGActivationTargetChoiceUsesBoundCostAffordabilityTest,
	"TCG.Effects.Timing.TargetChoice.FiltersAndRevalidatesBoundActivationCost",
	TCGActivationTargetCostChoiceTests::TestFlags)

bool FTCGActivationTargetChoiceUsesBoundCostAffordabilityTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGActivationTargetCostChoiceTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("TargetCostSource"), 0, 0);
	const FTCGCardInstance EmptyTarget =
		AddBoardTopCard(*GameState, TEXT("EmptyTarget"), 1, 0);
	const FTCGCardInstance PayableTarget =
		AddBoardTopCard(*GameState, TEXT("PayableTarget"), 1, 1);
	const FTCGCardInstance OtherPayableTarget =
		AddBoardTopCard(*GameState, TEXT("OtherPayableTarget"), 1, 2);
	const FGuid MaterialId = AddMaterialUnderBoardTop(
		*GameState,
		PayableTarget.CardInstanceId);
	AddMaterialUnderBoardTop(
		*GameState,
		OtherPayableTarget.CardInstanceId);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeTargetBoundDetachCostEffect());

	TestFalse(
		TEXT("A target without enough Essence cannot pay its bound cost"),
		UTCG_EffectResolver::CanPayActivationCostForTargetDeclaration(
			GameState,
			Entry,
			0,
			EmptyTarget.CardInstanceId));
	TestTrue(
		TEXT("A target with enough Essence can pay its bound cost"),
		UTCG_EffectResolver::CanPayActivationCostForTargetDeclaration(
			GameState,
			Entry,
			0,
			PayableTarget.CardInstanceId));

	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestTrue(
		TEXT("Activation pauses for the target declaration"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestEqual(
		TEXT("The picker exposes both targets that can pay the bound cost"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num(),
		2);
	TestTrue(
		TEXT("The payable target is the sole picker option"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			PayableTarget.CardInstanceId));
	TestTrue(
		TEXT("The second payable target is also offered so a real choice remains"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			OtherPayableTarget.CardInstanceId));
	TestFalse(
		TEXT("The unaffordable target is absent from the picker"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			EmptyTarget.CardInstanceId));

	TestTrue(
		TEXT("The payable target can become stale while the picker is open"),
		GameState->MoveCardsToLocationSimultaneously(
			{MaterialId},
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestFalse(
		TEXT("Submission rejects a target whose bound cost became unaffordable"),
		GameState->SubmitPendingEffectTargetChoice(
			0,
			PayableTarget.CardInstanceId));
	TestFalse(
		TEXT("A rejected stale choice closes its picker instead of locking the game"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("No pending effect choice remains after the activation fizzles"),
		GameState->HasAnyPendingEffectChoice());

	const FTCGCardInstance* SourceAfterFizzle =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestNotNull(TEXT("The source still exists"), SourceAfterFizzle);
	if (SourceAfterFizzle)
	{
		TestEqual(
			TEXT("The rejected activation never resolves its effect"),
			SourceAfterFizzle->AttackModifier,
			0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
