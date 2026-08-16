#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGContinuationTargetScopingTests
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

	FTCGCardInstance AddBoardTopCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 Cost,
		const int32 FieldIndex)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			Cost + 1,
			0,
			ETCGCardLocation::Board,
			Cost);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(0, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card;
	}

	FTCGCardInstance AddLooseCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const ETCGCardLocation Location,
		const int32 Cost)
	{
		return GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			Cost + 1,
			0,
			Location,
			Cost);
	}

	FTCGEffectTargetFilter MakeControllerFilter(
		const ETCGCardLocation Location,
		const FString& NameContains = FString())
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = ETCGEffectTargetMode::Controller;
		Filter.RequiredLocation = Location;
		Filter.bRequireTopCard = Location == ETCGCardLocation::Board;
		Filter.NameContains = NameContains;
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
		Entry.ControllerPlayerIndex = Source.OwnerPlayerIndex;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		return Entry;
	}

	FTCGEffectStep MakeAndAlso()
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::AndAlso;
		return Step;
	}

	FTCGEffectStep MakeSuccessfulOpening()
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::ModifyAttack;
		Step.TargetMode = ETCGEffectTargetMode::SourceCard;
		Step.Value = 0;
		return Step;
	}

	FTCGEffectStep MakeThen()
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::Then;
		return Step;
	}

	FTCGEffectStep MakeTargetChoice(
		const FTCGEffectTargetFilter& Filter,
		const bool bCanDecline = true)
	{
		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::SelectTarget;
		Step.TargetMode = ETCGEffectTargetMode::Controller;
		Step.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		Step.TargetFilter = Filter;
		Step.bCanDecline = bCanDecline;
		Step.bRequiresPreviousStepSuccess = true;
		return Step;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGActivationTargetCandidatesRequireEmptyZoneTest,
	"TCG.Effects.Targets.ActivationCandidatesRequireEmptyZone",
	TCGContinuationTargetScopingTests::TestFlags)

bool FTCGActivationTargetCandidatesRequireEmptyZoneTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGContinuationTargetScopingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("ActivationZoneSource"), 0, 0);
	AddBoardTopCard(*GameState, TEXT("ActivationZoneOne"), 0, 1);
	AddBoardTopCard(*GameState, TEXT("ActivationZoneTwo"), 0, 2);
	const FName SoleEmptyZoneId = ATCG_GameState::GetFieldZoneId(0, 3);
	const FTCGCardInstance CostOneCandidate =
		AddLooseCard(*GameState, TEXT("ActivationCostOne"), ETCGCardLocation::Hand, 1);
	const FTCGCardInstance CostTwoCandidate =
		AddLooseCard(*GameState, TEXT("ActivationCostTwo"), ETCGCardLocation::Hand, 2);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	EffectRef.EffectId = TEXT("ActivationExactCandidatePlay");

	FTCGEffectStep SelectHand = MakeTargetChoice(
		MakeControllerFilter(ETCGCardLocation::Hand),
		false);
	SelectHand.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectHand.TargetFilter.bRequireMinimumCost = true;
	SelectHand.TargetFilter.MinimumCost = 1;
	EffectRef.Steps.Add(SelectHand);

	FTCGEffectStep PlaySelected;
	PlaySelected.StepType = ETCGEffectStepType::PlaySelectedTargetToZone;
	PlaySelected.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	PlaySelected.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	PlaySelected.bRequiresPreviousStepSuccess = true;
	EffectRef.Steps.Add(PlaySelected);

	GameState->ResolveEffectChain(
		TArray<FTCGEffectChainEntry>{MakeEntry(Source, EffectRef)});
	TestTrue(
		TEXT("Activation preparation opens the formal target picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestTrue(
		TEXT("The Cost 1 card is offered because an empty destination exists"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			CostOneCandidate.CardInstanceId));
	TestTrue(
		TEXT("The Cost 2 card uses that same empty destination without a Cost ladder"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			CostTwoCandidate.CardInstanceId));
	TestEqual(
		TEXT("Both exact playable candidates remain"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num(),
		2);
	TestTrue(
		TEXT("Selecting the Cost 2 card advances to its destination choice"),
		GameState->SubmitPendingEffectTargetChoice(0, CostTwoCandidate.CardInstanceId));
	TestTrue(
		TEXT("Only the sole empty zone is offered as that destination"),
		GameState->PendingPlayToEmptyZoneChoice.bIsPending
			&& GameState->PendingPlayToEmptyZoneChoice.EligibleZoneIds.Num() == 1
			&& GameState->PendingPlayToEmptyZoneChoice.EligibleZoneIds.Contains(
				SoleEmptyZoneId));
	TestTrue(
		TEXT("The selected Cost 2 card is played as a new Unit in the empty zone"),
		GameState->SubmitPendingPlayToEmptyZoneChoice(0, SoleEmptyZoneId));
	const FTCGCardInstance* PlayedCostTwo =
		GameState->FindCardInstance(CostTwoCandidate.CardInstanceId);
	const FTCGCardInstance* UnselectedCostOne =
		GameState->FindCardInstance(CostOneCandidate.CardInstanceId);
	TestTrue(
		TEXT("The played candidate starts its own one-card stack"),
		PlayedCostTwo
			&& PlayedCostTwo->Location == ETCGCardLocation::Board
			&& PlayedCostTwo->ZoneId == SoleEmptyZoneId
			&& PlayedCostTwo->StackId.IsValid()
			&& PlayedCostTwo->StackIndex == 0);
	TestTrue(
		TEXT("The unselected candidate remains in hand"),
		UnselectedCostOne
			&& UnselectedCostOne->Location == ETCGCardLocation::Hand);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGIndependentAcceptedBranchesUseOwnTargetsTest,
	"TCG.Effects.Targets.AndAlso.AcceptedBranchesUseOwnTargets",
	TCGContinuationTargetScopingTests::TestFlags)

bool FTCGIndependentAcceptedBranchesUseOwnTargetsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGContinuationTargetScopingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("BranchScopeSource"), 0, 0);
	const FTCGCardInstance FirstTarget = AddLooseCard(
		*GameState,
		TEXT("BranchScopeFirstTarget"),
		ETCGCardLocation::Graveyard,
		0);
	const FTCGCardInstance SecondTarget = AddLooseCard(
		*GameState,
		TEXT("BranchScopeSecondTarget"),
		ETCGCardLocation::Graveyard,
		0);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	EffectRef.EffectId = TEXT("IndependentAcceptedTargetBranches");
	EffectRef.Steps.Add(MakeSuccessfulOpening());
	EffectRef.Steps.Add(MakeAndAlso());
	EffectRef.Steps.Add(MakeTargetChoice(MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("BranchScopeFirstTarget"))));
	EffectRef.Steps.Add(MakeThen());
	FTCGEffectStep MoveFirst;
	MoveFirst.StepType = ETCGEffectStepType::MoveSelectedTargetsToHand;
	MoveFirst.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	MoveFirst.TargetFilter = MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("BranchScopeFirstTarget"));
	MoveFirst.Value = 1;
	MoveFirst.bRequiresPreviousStepSuccess = true;
	EffectRef.Steps.Add(MoveFirst);

	EffectRef.Steps.Add(MakeAndAlso());
	EffectRef.Steps.Add(MakeTargetChoice(MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("BranchScopeSecondTarget"))));
	EffectRef.Steps.Add(MakeThen());
	FTCGEffectStep MoveSecond = MoveFirst;
	MoveSecond.TargetFilter = MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("BranchScopeSecondTarget"));
	EffectRef.Steps.Add(MoveSecond);

	GameState->ResolveEffectChain(
		TArray<FTCGEffectChainEntry>{MakeEntry(Source, EffectRef)});
	TestTrue(
		TEXT("The first branch offers only its target"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num() == 1
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				FirstTarget.CardInstanceId));
	TestTrue(
		TEXT("Accepting the first branch succeeds"),
		GameState->SubmitPendingEffectTargetChoice(0, FirstTarget.CardInstanceId));
	TestTrue(
		TEXT("The second branch offers only its own target"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num() == 1
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				SecondTarget.CardInstanceId));
	TestTrue(
		TEXT("Accepting the second branch succeeds"),
		GameState->SubmitPendingEffectTargetChoice(0, SecondTarget.CardInstanceId));

	const FTCGCardInstance* FirstAfter =
		GameState->FindCardInstance(FirstTarget.CardInstanceId);
	const FTCGCardInstance* SecondAfter =
		GameState->FindCardInstance(SecondTarget.CardInstanceId);
	TestNotNull(TEXT("The first target still exists"), FirstAfter);
	TestNotNull(TEXT("The second target still exists"), SecondAfter);
	if (FirstAfter)
	{
		TestEqual(
			TEXT("The first consumer moved the first branch target"),
			FirstAfter->Location,
			ETCGCardLocation::Hand);
	}
	if (SecondAfter)
	{
		TestEqual(
			TEXT("The second consumer moved the second branch target"),
			SecondAfter->Location,
			ETCGCardLocation::Hand);
	}
	TestFalse(
		TEXT("Both branches finish without a pending choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAttachTargetExcludesSourceStackTest,
	"TCG.Effects.Targets.Attach.ExcludesSourceStack",
	TCGContinuationTargetScopingTests::TestFlags)

bool FTCGAttachTargetExcludesSourceStackTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGContinuationTargetScopingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("AttachScopeSource"), 1, 0);
	const FTCGCardInstance AttachableTarget =
		AddBoardTopCard(*GameState, TEXT("AttachScopeOtherUnit"), 0, 1);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	EffectRef.EffectId = TEXT("AttachScopeTargetFilter");
	EffectRef.Steps.Add(MakeSuccessfulOpening());
	EffectRef.Steps.Add(MakeAndAlso());
	EffectRef.Steps.Add(MakeTargetChoice(
		MakeControllerFilter(ETCGCardLocation::Board)));
	EffectRef.Steps.Add(MakeThen());
	FTCGEffectStep Attach;
	Attach.StepType = ETCGEffectStepType::AttachSelectedUnitToSourceMaterial;
	Attach.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	Attach.TargetFilter = MakeControllerFilter(ETCGCardLocation::Board);
	Attach.bRequiresPreviousStepSuccess = true;
	EffectRef.Steps.Add(Attach);

	GameState->ResolveEffectChain(
		TArray<FTCGEffectChainEntry>{MakeEntry(Source, EffectRef)});
	TestTrue(
		TEXT("A different top Unit is offered for attachment"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			AttachableTarget.CardInstanceId));
	TestFalse(
		TEXT("The source Unit cannot be selected from its own stack"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			Source.CardInstanceId));
	TestEqual(
		TEXT("Only the attachable stack is offered"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num(),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStaleSecondTargetFizzlesWithoutLockTest,
	"TCG.Effects.Targets.AndAlso.StaleSecondChoiceDoesNotLock",
	TCGContinuationTargetScopingTests::TestFlags)

bool FTCGStaleSecondTargetFizzlesWithoutLockTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGContinuationTargetScopingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("StaleSecondSource"), 0, 0);
	const FTCGCardInstance FirstTarget = AddLooseCard(
		*GameState,
		TEXT("StaleSecondFirstTarget"),
		ETCGCardLocation::Graveyard,
		0);
	const FTCGCardInstance SecondTarget = AddLooseCard(
		*GameState,
		TEXT("StaleSecondFinalTarget"),
		ETCGCardLocation::Graveyard,
		0);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	EffectRef.EffectId = TEXT("StaleSecondTargetBranch");
	EffectRef.Steps.Add(MakeSuccessfulOpening());
	EffectRef.Steps.Add(MakeAndAlso());
	EffectRef.Steps.Add(MakeTargetChoice(MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("StaleSecondFirstTarget"))));
	EffectRef.Steps.Add(MakeThen());
	EffectRef.Steps.Add(MakeTargetChoice(MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("StaleSecondFinalTarget"))));
	EffectRef.Steps.Add(MakeThen());
	FTCGEffectStep MoveSecond;
	MoveSecond.StepType = ETCGEffectStepType::MoveSelectedTargetsToHand;
	MoveSecond.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	MoveSecond.SelectedTargetStepIndex = 4;
	MoveSecond.TargetFilter = MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		TEXT("StaleSecondFinalTarget"));
	MoveSecond.Value = 1;
	MoveSecond.bRequiresPreviousStepSuccess = true;
	EffectRef.Steps.Add(MoveSecond);

	GameState->ResolveEffectChain(
		TArray<FTCGEffectChainEntry>{MakeEntry(Source, EffectRef)});
	TestTrue(
		TEXT("The first target can be accepted"),
		GameState->SubmitPendingEffectTargetChoice(0, FirstTarget.CardInstanceId));
	TestTrue(
		TEXT("The second target picker opens"),
		GameState->PendingEffectTargetChoice.bIsPending
			&& GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				SecondTarget.CardInstanceId));

	TestTrue(
		TEXT("The second target can become stale before submission"),
		GameState->MoveCardToLocation(
			SecondTarget.CardInstanceId,
			ETCGCardLocation::Deck,
			ETCGCardMoveReason::CardEffect));
	TestFalse(
		TEXT("Submitting the stale target is rejected"),
		GameState->SubmitPendingEffectTargetChoice(0, SecondTarget.CardInstanceId));
	TestFalse(
		TEXT("The stale second choice is cleared instead of locking the game"),
		GameState->HasAnyPendingEffectChoice());

	const FTCGCardInstance* FirstAfter =
		GameState->FindCardInstance(FirstTarget.CardInstanceId);
	const FTCGCardInstance* SecondAfter =
		GameState->FindCardInstance(SecondTarget.CardInstanceId);
	TestNotNull(TEXT("The first target remains available"), FirstAfter);
	TestNotNull(TEXT("The stale target remains in its new location"), SecondAfter);
	if (FirstAfter)
	{
		TestEqual(
			TEXT("The aborted branch did not consume the first target"),
			FirstAfter->Location,
			ETCGCardLocation::Graveyard);
	}
	if (SecondAfter)
	{
		TestEqual(
			TEXT("The stale target was not moved by the skipped consumer"),
			SecondAfter->Location,
			ETCGCardLocation::Deck);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
