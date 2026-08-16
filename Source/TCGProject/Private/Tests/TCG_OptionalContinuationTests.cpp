#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGOptionalContinuationTests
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
		const int32 MinimumCost,
		const int32 MaximumCost)
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = ETCGEffectTargetMode::Controller;
		Filter.RequiredLocation = Location;
		Filter.bRequireTopCard = Location == ETCGCardLocation::Board;
		Filter.bRequireMinimumCost = true;
		Filter.MinimumCost = MinimumCost;
		Filter.bRequireMaximumCost = true;
		Filter.MaximumCost = MaximumCost;
		return Filter;
	}

	FTCGCardEffectRef MakeMillAndAttachEffect(
		const ETCGEffectStepType ContinuationConnector)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
		EffectRef.EffectId = ContinuationConnector == ETCGEffectStepType::AndAlso
			? TEXT("GenericOptionalMillAttach")
			: TEXT("GenericRequiredMillAttach");

		FTCGEffectStep MillStep;
		MillStep.StepType = ETCGEffectStepType::SendTopDeckCardsToGraveyard;
		MillStep.TargetMode = ETCGEffectTargetMode::Controller;
		MillStep.Value = 2;
		EffectRef.Steps.Add(MillStep);

		FTCGEffectStep ContinuationStep;
		ContinuationStep.StepType = ContinuationConnector;
		EffectRef.Steps.Add(ContinuationStep);

		FTCGEffectStep SelectGraveyardCardStep;
		SelectGraveyardCardStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectGraveyardCardStep.TargetMode = ETCGEffectTargetMode::Controller;
		SelectGraveyardCardStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		SelectGraveyardCardStep.bCanDecline =
			ContinuationConnector == ETCGEffectStepType::AndAlso;
		SelectGraveyardCardStep.bRequiresPreviousStepSuccess = true;
		SelectGraveyardCardStep.TargetFilter = MakeControllerFilter(
			ETCGCardLocation::Graveyard,
			0,
			0);
		EffectRef.Steps.Add(SelectGraveyardCardStep);

		FTCGEffectStep ThenStep;
		ThenStep.StepType = ETCGEffectStepType::Then;
		EffectRef.Steps.Add(ThenStep);

		FTCGEffectStep SelectUnitStep;
		SelectUnitStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectUnitStep.TargetMode = ETCGEffectTargetMode::Controller;
		SelectUnitStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		SelectUnitStep.bRequiresPreviousStepSuccess = true;
		SelectUnitStep.TargetFilter = MakeControllerFilter(
			ETCGCardLocation::Board,
			1,
			MAX_int32);
		EffectRef.Steps.Add(SelectUnitStep);

		EffectRef.Steps.Add(ThenStep);

		FTCGEffectStep AttachStep;
		AttachStep.StepType =
			ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial;
		AttachStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		AttachStep.SelectedTargetStepIndex = 4;
		AttachStep.SecondarySelectedTargetStepIndex = 2;
		AttachStep.Value = 1;
		AttachStep.bRequiresPreviousStepSuccess = true;
		EffectRef.Steps.Add(AttachStep);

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
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		return Entry;
	}

	bool IsPendingTargetChoiceExactly(
		const ATCG_GameState& GameState,
		const FGuid& ExpectedCardId)
	{
		return GameState.PendingEffectTargetChoice.bIsPending
			&& GameState.PendingEffectTargetChoice.EligibleCardInstanceIds.Num() == 1
			&& GameState.PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				ExpectedCardId);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGThenUnavailableTargetBlocksOpeningTest,
	"TCG.Effects.Timing.Then.RequiredDownstreamTargetBlocksOpening",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGThenUnavailableTargetBlocksOpeningTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("RequiredSourceCostZero"), 0, 0);
	const FTCGCardInstance GraveyardCandidate = AddLooseCard(
		*GameState,
		TEXT("RequiredGraveyardCostZero"),
		ETCGCardLocation::Graveyard,
		0);
	const FTCGCardInstance FirstDeckCard = AddLooseCard(
		*GameState,
		TEXT("RequiredDeckCardOne"),
		ETCGCardLocation::Deck,
		2);
	const FTCGCardInstance SecondDeckCard = AddLooseCard(
		*GameState,
		TEXT("RequiredDeckCardTwo"),
		ETCGCardLocation::Deck,
		2);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeMillAndAttachEffect(ETCGEffectStepType::Then));

	TestFalse(
		TEXT("A required continuation without its Cost 1+ Unit target blocks activation"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestFalse(
		TEXT("The invalid required effect does not enter resolution"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));

	const FTCGCardInstance* FirstDeckCardAfter =
		GameState->FindCardInstance(FirstDeckCard.CardInstanceId);
	const FTCGCardInstance* SecondDeckCardAfter =
		GameState->FindCardInstance(SecondDeckCard.CardInstanceId);
	const FTCGCardInstance* GraveyardCandidateAfter =
		GameState->FindCardInstance(GraveyardCandidate.CardInstanceId);
	TestNotNull(TEXT("The first opening deck card still exists"), FirstDeckCardAfter);
	TestNotNull(TEXT("The second opening deck card still exists"), SecondDeckCardAfter);
	TestNotNull(TEXT("The graveyard candidate still exists"), GraveyardCandidateAfter);
	if (FirstDeckCardAfter)
	{
		TestEqual(
			TEXT("The rejected effect does not mill its first opening card"),
			FirstDeckCardAfter->Location,
			ETCGCardLocation::Deck);
	}
	if (SecondDeckCardAfter)
	{
		TestEqual(
			TEXT("The rejected effect does not mill its second opening card"),
			SecondDeckCardAfter->Location,
			ETCGCardLocation::Deck);
	}
	if (GraveyardCandidateAfter)
	{
		TestEqual(
			TEXT("The rejected effect does not consume its graveyard candidate"),
			GraveyardCandidateAfter->Location,
			ETCGCardLocation::Graveyard);
	}
	TestFalse(
		TEXT("The rejected required continuation opens no target picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("The rejected required continuation leaves no pending effect UI"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAndAlsoUnavailableBranchSkipsWithoutPromptTest,
	"TCG.Effects.Timing.AndAlso.UnavailableBranchSkipsWithoutPrompt",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGAndAlsoUnavailableBranchSkipsWithoutPromptTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("OptionalSourceCostZero"), 0, 0);
	const FTCGCardInstance GraveyardCandidate = AddLooseCard(
		*GameState,
		TEXT("OptionalGraveyardCostZero"),
		ETCGCardLocation::Graveyard,
		0);
	const FTCGCardInstance FirstDeckCard = AddLooseCard(
		*GameState,
		TEXT("OptionalDeckCardOne"),
		ETCGCardLocation::Deck,
		2);
	const FTCGCardInstance SecondDeckCard = AddLooseCard(
		*GameState,
		TEXT("OptionalDeckCardTwo"),
		ETCGCardLocation::Deck,
		2);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeMillAndAttachEffect(ETCGEffectStepType::AndAlso));

	TestTrue(
		TEXT("An unavailable AndAlso branch does not block its complete opening"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("The mandatory opening resolves even when the AndAlso branch is unavailable"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));

	const FTCGCardInstance* FirstDeckCardAfter =
		GameState->FindCardInstance(FirstDeckCard.CardInstanceId);
	const FTCGCardInstance* SecondDeckCardAfter =
		GameState->FindCardInstance(SecondDeckCard.CardInstanceId);
	const FTCGCardInstance* GraveyardCandidateAfter =
		GameState->FindCardInstance(GraveyardCandidate.CardInstanceId);
	TestNotNull(TEXT("The first milled card still exists"), FirstDeckCardAfter);
	TestNotNull(TEXT("The second milled card still exists"), SecondDeckCardAfter);
	TestNotNull(TEXT("The skipped branch candidate still exists"), GraveyardCandidateAfter);
	if (FirstDeckCardAfter)
	{
		TestEqual(
			TEXT("The opening mills its first card"),
			FirstDeckCardAfter->Location,
			ETCGCardLocation::Graveyard);
	}
	if (SecondDeckCardAfter)
	{
		TestEqual(
			TEXT("The opening mills its second card"),
			SecondDeckCardAfter->Location,
			ETCGCardLocation::Graveyard);
	}
	if (GraveyardCandidateAfter)
	{
		TestEqual(
			TEXT("The unavailable branch does not attach its graveyard card"),
			GraveyardCandidateAfter->Location,
			ETCGCardLocation::Graveyard);
	}
	TestFalse(
		TEXT("The unavailable complete branch opens no partial target picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("The unavailable complete branch leaves no pending effect UI"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAndAlsoValidBranchChoosesAndAttachesTest,
	"TCG.Effects.Timing.AndAlso.ValidBranchChoosesAndAttaches",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGAndAlsoValidBranchChoosesAndAttachesTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("ValidSourceCostZero"), 0, 0);
	const FTCGCardInstance TargetUnit =
		AddBoardTopCard(*GameState, TEXT("ValidTargetUnitCostOne"), 1, 1);
	const FTCGCardInstance GraveyardCandidate = AddLooseCard(
		*GameState,
		TEXT("ValidGraveyardCostZero"),
		ETCGCardLocation::Graveyard,
		0);
	AddLooseCard(
		*GameState,
		TEXT("ValidDeckCardOne"),
		ETCGCardLocation::Deck,
		2);
	AddLooseCard(
		*GameState,
		TEXT("ValidDeckCardTwo"),
		ETCGCardLocation::Deck,
		2);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeMillAndAttachEffect(ETCGEffectStepType::AndAlso));

	TestTrue(
		TEXT("The effect is legal when its complete AndAlso branch is available"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestTrue(
		TEXT("The first branch picker exposes only the matching graveyard card"),
		IsPendingTargetChoiceExactly(*GameState, GraveyardCandidate.CardInstanceId));

	TestTrue(
		TEXT("The controller can select the matching graveyard card"),
		GameState->SubmitPendingEffectTargetChoice(
			0,
			GraveyardCandidate.CardInstanceId));
	TestFalse(
		TEXT("The sole Cost 1+ Unit is assigned automatically"),
		GameState->PendingEffectTargetChoice.bIsPending);
	const FTCGCardInstance* AttachedCard =
		GameState->FindCardInstance(GraveyardCandidate.CardInstanceId);
	const FTCGCardInstance* TargetUnitAfter =
		GameState->FindCardInstance(TargetUnit.CardInstanceId);
	TestNotNull(TEXT("The attached graveyard card still exists"), AttachedCard);
	TestNotNull(TEXT("The target Unit still exists"), TargetUnitAfter);
	if (AttachedCard && TargetUnitAfter)
	{
		TestEqual(
			TEXT("The selected graveyard card becomes board Essence"),
			AttachedCard->Location,
			ETCGCardLocation::Board);
		TestEqual(
			TEXT("The attached card shares the target Unit stack"),
			AttachedCard->StackId,
			TargetUnitAfter->StackId);
		TestEqual(
			TEXT("The attached card shares the target Unit zone"),
			AttachedCard->ZoneId,
			TargetUnitAfter->ZoneId);
		TestTrue(
			TEXT("The selected Unit remains above the attached Essence"),
			TargetUnitAfter->StackIndex > AttachedCard->StackIndex);
	}
	TestEqual(
		TEXT("The selected Unit gains exactly one Essence"),
		GameState->GetCardsUnderneathCount(TargetUnit.CardInstanceId),
		1);
	TestFalse(
		TEXT("The completed branch closes its target picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("The completed branch leaves no pending effect UI"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAndAlsoOpeningCreatesTargetTest,
	"TCG.Effects.Timing.AndAlso.OpeningCanCreateBranchTarget",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGAndAlsoOpeningCreatesTargetTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("CreatedTargetSourceCostZero"), 0, 0);
	const FTCGCardInstance TargetUnit =
		AddBoardTopCard(*GameState, TEXT("CreatedTargetUnitCostOne"), 1, 1);
	const FTCGCardInstance IneligibleDeckCard = AddLooseCard(
		*GameState,
		TEXT("CreatedTargetDeckCostTwo"),
		ETCGCardLocation::Deck,
		2);
	const FTCGCardInstance CreatedGraveyardTarget = AddLooseCard(
		*GameState,
		TEXT("CreatedTargetDeckCostZero"),
		ETCGCardLocation::Deck,
		0);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeMillAndAttachEffect(ETCGEffectStepType::AndAlso));

	TestTrue(
		TEXT("The optional branch does not require its graveyard target before the opening runs"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});

	const FTCGCardInstance* CreatedTargetAfterMill =
		GameState->FindCardInstance(CreatedGraveyardTarget.CardInstanceId);
	const FTCGCardInstance* IneligibleCardAfterMill =
		GameState->FindCardInstance(IneligibleDeckCard.CardInstanceId);
	TestNotNull(TEXT("The newly eligible card still exists"), CreatedTargetAfterMill);
	TestNotNull(TEXT("The ineligible milled card still exists"), IneligibleCardAfterMill);
	if (CreatedTargetAfterMill)
	{
		TestEqual(
			TEXT("The opening creates the branch target in the graveyard"),
			CreatedTargetAfterMill->Location,
			ETCGCardLocation::Graveyard);
	}
	if (IneligibleCardAfterMill)
	{
		TestEqual(
			TEXT("The other opening card is also milled"),
			IneligibleCardAfterMill->Location,
			ETCGCardLocation::Graveyard);
	}
	TestTrue(
		TEXT("The branch picker sees the Cost 0 card created by its opening"),
		IsPendingTargetChoiceExactly(*GameState, CreatedGraveyardTarget.CardInstanceId));
	TestFalse(
		TEXT("The Cost 2 milled card is not offered by the Cost 0 picker"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			IneligibleDeckCard.CardInstanceId));

	TestTrue(
		TEXT("The newly created target can be selected"),
		GameState->SubmitPendingEffectTargetChoice(
			0,
			CreatedGraveyardTarget.CardInstanceId));
	TestFalse(
		TEXT("The sole valid Unit is assigned automatically"),
		GameState->PendingEffectTargetChoice.bIsPending);

	const FTCGCardInstance* AttachedCard =
		GameState->FindCardInstance(CreatedGraveyardTarget.CardInstanceId);
	const FTCGCardInstance* TargetUnitAfter =
		GameState->FindCardInstance(TargetUnit.CardInstanceId);
	TestNotNull(TEXT("The newly attached card still exists"), AttachedCard);
	TestNotNull(TEXT("The selected Unit still exists"), TargetUnitAfter);
	if (AttachedCard && TargetUnitAfter)
	{
		TestEqual(
			TEXT("The opening-created target becomes Essence"),
			AttachedCard->Location,
			ETCGCardLocation::Board);
		TestEqual(
			TEXT("The opening-created target joins the selected Unit stack"),
			AttachedCard->StackId,
			TargetUnitAfter->StackId);
	}
	TestFalse(
		TEXT("Completing the branch leaves no pending effect UI"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAndAlsoStaleFirstChoiceFizzlesWithoutLockTest,
	"TCG.Effects.Timing.AndAlso.StaleChoiceFizzlesWithoutLock",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGAndAlsoStaleFirstChoiceFizzlesWithoutLockTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("StaleSourceCostZero"), 0, 0);
	AddBoardTopCard(*GameState, TEXT("StaleTargetUnitCostOne"), 1, 1);
	const FTCGCardInstance GraveyardCandidate = AddLooseCard(
		*GameState,
		TEXT("StaleGraveyardCostZero"),
		ETCGCardLocation::Graveyard,
		0);
	AddLooseCard(*GameState, TEXT("StaleDeckCardOne"), ETCGCardLocation::Deck, 2);
	AddLooseCard(*GameState, TEXT("StaleDeckCardTwo"), ETCGCardLocation::Deck, 2);
	const FTCGEffectChainEntry Entry = MakeEntry(
		Source,
		MakeMillAndAttachEffect(ETCGEffectStepType::AndAlso));

	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestTrue(
		TEXT("The branch opens its first target picker"),
		IsPendingTargetChoiceExactly(*GameState, GraveyardCandidate.CardInstanceId));
	TestTrue(
		TEXT("The offered card can leave the graveyard before submission"),
		GameState->MoveCardToLocation(
			GraveyardCandidate.CardInstanceId,
			ETCGCardLocation::Banish,
			ETCGCardMoveReason::CardEffect));
	TestFalse(
		TEXT("Submitting a stale optional target is rejected"),
		GameState->SubmitPendingEffectTargetChoice(
			0,
			GraveyardCandidate.CardInstanceId));
	TestFalse(
		TEXT("A stale optional target closes rather than locking its picker"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("A stale optional continuation leaves no pending effect UI"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAndAlsoBranchesAreIndependentTest,
	"TCG.Effects.Timing.AndAlso.MultipleBranchesAreIndependent",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGAndAlsoBranchesAreIndependentTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("MultiBranchSource"), 0, 0);
	const FTCGCardInstance DeclinedCandidate = AddLooseCard(
		*GameState,
		TEXT("MultiBranchCostZero"),
		ETCGCardLocation::Graveyard,
		0);
	const FTCGCardInstance AcceptedCandidate = AddLooseCard(
		*GameState,
		TEXT("MultiBranchCostOne"),
		ETCGCardLocation::Graveyard,
		1);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	EffectRef.EffectId = TEXT("GenericIndependentOptionalBranches");

	FTCGEffectStep OpeningStep;
	OpeningStep.StepType = ETCGEffectStepType::ModifyAttack;
	OpeningStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	OpeningStep.Value = 1;
	EffectRef.Steps.Add(OpeningStep);

	FTCGEffectStep AndAlsoStep;
	AndAlsoStep.StepType = ETCGEffectStepType::AndAlso;
	EffectRef.Steps.Add(AndAlsoStep);

	FTCGEffectStep SelectFirstStep;
	SelectFirstStep.StepType = ETCGEffectStepType::SelectTarget;
	SelectFirstStep.TargetMode = ETCGEffectTargetMode::Controller;
	SelectFirstStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectFirstStep.bCanDecline = true;
	SelectFirstStep.bRequiresPreviousStepSuccess = true;
	SelectFirstStep.TargetFilter = MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		0,
		0);
	EffectRef.Steps.Add(SelectFirstStep);

	FTCGEffectStep ThenStep;
	ThenStep.StepType = ETCGEffectStepType::Then;
	EffectRef.Steps.Add(ThenStep);

	FTCGEffectStep MoveFirstStep;
	MoveFirstStep.StepType = ETCGEffectStepType::MoveSelectedTargetsToHand;
	MoveFirstStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	MoveFirstStep.Value = 1;
	// Intentionally omit bRequiresPreviousStepSuccess. The AND ALSO connector
	// itself owns atomic continuation suppression after a declined/stale step.
	MoveFirstStep.bRequiresPreviousStepSuccess = false;
	MoveFirstStep.TargetFilter = MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		0,
		MAX_int32);
	EffectRef.Steps.Add(MoveFirstStep);

	EffectRef.Steps.Add(AndAlsoStep);

	FTCGEffectStep SelectSecondStep = SelectFirstStep;
	SelectSecondStep.TargetFilter = MakeControllerFilter(
		ETCGCardLocation::Graveyard,
		1,
		1);
	EffectRef.Steps.Add(SelectSecondStep);
	EffectRef.Steps.Add(ThenStep);
	EffectRef.Steps.Add(MoveFirstStep);

	const FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	TestTrue(
		TEXT("The opening and both independent branches are activation-legal"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry});
	TestTrue(
		TEXT("The first independent branch opens first"),
		IsPendingTargetChoiceExactly(*GameState, DeclinedCandidate.CardInstanceId));
	TestTrue(
		TEXT("The first independent branch can be declined"),
		GameState->CancelPendingEffectTargetChoice(0));
	TestTrue(
		TEXT("Declining the first branch does not suppress the second branch"),
		IsPendingTargetChoiceExactly(*GameState, AcceptedCandidate.CardInstanceId));
	TestTrue(
		TEXT("The second independent branch can resolve"),
		GameState->SubmitPendingEffectTargetChoice(
			0,
			AcceptedCandidate.CardInstanceId));

	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(Source.CardInstanceId);
	const FTCGCardInstance* DeclinedAfter =
		GameState->FindCardInstance(DeclinedCandidate.CardInstanceId);
	const FTCGCardInstance* AcceptedAfter =
		GameState->FindCardInstance(AcceptedCandidate.CardInstanceId);
	TestNotNull(TEXT("The source remains after its effect"), SourceAfter);
	TestNotNull(TEXT("The declined branch card remains"), DeclinedAfter);
	TestNotNull(TEXT("The accepted branch card remains"), AcceptedAfter);
	if (SourceAfter)
	{
		TestEqual(TEXT("The mandatory opening resolves"), SourceAfter->AttackModifier, 1);
	}
	if (DeclinedAfter)
	{
		TestEqual(
			TEXT("The declined branch performs no movement"),
			DeclinedAfter->Location,
			ETCGCardLocation::Graveyard);
	}
	if (AcceptedAfter)
	{
		TestEqual(
			TEXT("The later independent branch still moves its target"),
			AcceptedAfter->Location,
			ETCGCardLocation::Hand);
	}
	TestFalse(
		TEXT("Completing the independent branches leaves no pending UI"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGThenPlaySelectedTargetNeedsEmptyZoneTest,
	"TCG.Effects.Timing.Then.PlaySelectedTargetRequiresEmptyZone",
	TCGOptionalContinuationTests::TestFlags)

bool FTCGThenPlaySelectedTargetNeedsEmptyZoneTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGOptionalContinuationTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("StrictPlaySource"), 0, 0);
	AddBoardTopCard(*GameState, TEXT("StrictPlayZoneOneCostZero"), 0, 1);
	AddBoardTopCard(*GameState, TEXT("StrictPlayZoneTwoCostZero"), 0, 2);
	AddBoardTopCard(*GameState, TEXT("StrictPlayZoneThreeCostZero"), 0, 3);
	AddLooseCard(
		*GameState,
		TEXT("StrictPlayHandCostTwo"),
		ETCGCardLocation::Hand,
		2);
	const FTCGCardInstance OpponentDeckCardOne = GameState->AddCardInstance(
		TEXT("StrictPlayOpponentDeckOne"),
		ETCGCardElement::Water,
		1,
		1,
		ETCGCardLocation::Deck,
		0);
	const FTCGCardInstance OpponentDeckCardTwo = GameState->AddCardInstance(
		TEXT("StrictPlayOpponentDeckTwo"),
		ETCGCardElement::Water,
		1,
		1,
		ETCGCardLocation::Deck,
		0);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard;
	EffectRef.EffectId = TEXT("StrictThenMillAndPlay");

	FTCGEffectStep MillStep;
	MillStep.StepType = ETCGEffectStepType::SendTopDeckCardsToGraveyard;
	MillStep.TargetMode = ETCGEffectTargetMode::Opponent;
	MillStep.Value = 2;
	EffectRef.Steps.Add(MillStep);

	FTCGEffectStep ThenStep;
	ThenStep.StepType = ETCGEffectStepType::Then;
	EffectRef.Steps.Add(ThenStep);

	FTCGEffectStep SelectHandStep;
	SelectHandStep.StepType = ETCGEffectStepType::SelectTarget;
	SelectHandStep.TargetMode = ETCGEffectTargetMode::Controller;
	SelectHandStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectHandStep.bCanDecline = true;
	SelectHandStep.bRequiresPreviousStepSuccess = true;
	SelectHandStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	SelectHandStep.TargetFilter.RequiredLocation = ETCGCardLocation::Hand;
	SelectHandStep.TargetFilter.bRequireMinimumCost = true;
	SelectHandStep.TargetFilter.MinimumCost = 1;
	EffectRef.Steps.Add(SelectHandStep);
	EffectRef.Steps.Add(ThenStep);

	FTCGEffectStep PlayStep;
	PlayStep.StepType = ETCGEffectStepType::PlaySelectedTargetToZone;
	PlayStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	PlayStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	PlayStep.bRequiresPreviousStepSuccess = true;
	EffectRef.Steps.Add(PlayStep);

	const FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	TestFalse(
		TEXT("A strict THEN continuation rejects a hand card when every zone is occupied"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestFalse(
		TEXT("The invalid strict continuation never enters resolution"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{Entry}));

	const FTCGCardInstance* OpponentDeckCardOneAfter =
		GameState->FindCardInstance(OpponentDeckCardOne.CardInstanceId);
	const FTCGCardInstance* OpponentDeckCardTwoAfter =
		GameState->FindCardInstance(OpponentDeckCardTwo.CardInstanceId);
	TestNotNull(TEXT("The opponent's first deck card remains"), OpponentDeckCardOneAfter);
	TestNotNull(TEXT("The opponent's second deck card remains"), OpponentDeckCardTwoAfter);
	if (OpponentDeckCardOneAfter)
	{
		TestEqual(
			TEXT("The rejected strict effect does not mill opponent card one"),
			OpponentDeckCardOneAfter->Location,
			ETCGCardLocation::Deck);
	}
	if (OpponentDeckCardTwoAfter)
	{
		TestEqual(
			TEXT("The rejected strict effect does not mill opponent card two"),
			OpponentDeckCardTwoAfter->Location,
			ETCGCardLocation::Deck);
	}
	TestFalse(
		TEXT("The rejected strict effect opens no target or zone picker"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
