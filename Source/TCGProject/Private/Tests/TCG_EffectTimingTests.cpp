#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGEffectTimingTests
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
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(OwnerPlayerIndex, FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card;
	}

	TArray<FGuid> AddMaterialsUnderBoardTop(
		ATCG_GameState& GameState,
		const FGuid& TopCardInstanceId,
		const int32 MaterialCount)
	{
		TArray<FGuid> MaterialIds;
		FTCGCardInstance* TopCard = GameState.FindCardInstance(TopCardInstanceId);
		if (!TopCard || TopCard->Location != ETCGCardLocation::Board)
		{
			return MaterialIds;
		}

		const FGuid StackId = TopCard->StackId;
		const FName ZoneId = TopCard->ZoneId;
		const int32 OwnerPlayerIndex = TopCard->OwnerPlayerIndex;
		TopCard->StackIndex = MaterialCount;

		for (int32 MaterialIndex = 0; MaterialIndex < MaterialCount; ++MaterialIndex)
		{
			FTCGCardInstance& Material = GameState.AddCardInstance(
				FName(*FString::Printf(
					TEXT("TimingMaterial_%s_%d"),
					*TopCardInstanceId.ToString(EGuidFormats::Digits),
					MaterialIndex)),
				ETCGCardElement::Water,
				1,
				OwnerPlayerIndex,
				ETCGCardLocation::Board);
			Material.ZoneId = ZoneId;
			Material.StackId = StackId;
			Material.StackIndex = MaterialIndex;
			MaterialIds.Add(Material.CardInstanceId);
		}

		return MaterialIds;
	}

	FTCGEffectTargetFilter MakeTargetFilter(
		const ETCGEffectTargetMode OwnerMode,
		const ETCGCardLocation RequiredLocation)
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = OwnerMode;
		Filter.RequiredLocation = RequiredLocation;
		Filter.bRequireTopCard = RequiredLocation == ETCGCardLocation::Board;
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
		Entry.EffectRef = EffectRef;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		return Entry;
	}

	FTCGEffectChainEntry MakePreparedTargetedEntry(
		const FTCGCardInstance& Source,
		const FTCGCardInstance& DeclaredTarget,
		const ETCGEffectStepType ResolutionStepType,
		const FTCGEffectTargetFilter& TargetFilter)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

		FTCGEffectStep DeclareTargetStep;
		DeclareTargetStep.StepType = ETCGEffectStepType::SelectTarget;
		DeclareTargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		DeclareTargetStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		DeclareTargetStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		DeclareTargetStep.TargetFilter = TargetFilter;
		EffectRef.Steps.Add(DeclareTargetStep);

		FTCGEffectStep ResolutionStep;
		ResolutionStep.StepType = ResolutionStepType;
		ResolutionStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
		ResolutionStep.TargetFilter = TargetFilter;
		EffectRef.Steps.Add(ResolutionStep);

		FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
		Entry.TargetCardInstanceId = DeclaredTarget.CardInstanceId;
		Entry.SecondaryTargetCardInstanceId = DeclaredTarget.CardInstanceId;
		Entry.SelectedTargetCardInstanceIds.Add(DeclaredTarget.CardInstanceId);
		Entry.DeclaredTargetsByStep.Add(
			0,
			TArray<FGuid>{DeclaredTarget.CardInstanceId});
		Entry.DeclaredActivationTargetCount = 1;
		Entry.bActivationPreparationProcessed = true;
		Entry.bOptionalAcceptanceProcessed = true;
		Entry.bActivationPresentationProcessed = true;
		Entry.bOpponentResponsesProcessed = true;
		return Entry;
	}

	FTCGCardEffectRef MakeSingleActivationCostEffect(
		const FTCGEffectStep& CostStep)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
		EffectRef.Steps.Add(CostStep);

		FTCGEffectStep ResultStep;
		ResultStep.StepType = ETCGEffectStepType::ModifyAttack;
		ResultStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		ResultStep.Timing = ETCGEffectStepTiming::Resolution;
		ResultStep.Value = 1;
		EffectRef.Steps.Add(ResultStep);
		return EffectRef;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGActivationRequirementTest,
	"TCG.Effects.Timing.ActivationRequirementMustBeMet",
	TCGEffectTimingTests::TestFlags)

bool FTCGActivationRequirementTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("TimingRequirementSource"), 0, 0);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	FTCGEffectStep RequirementStep;
	RequirementStep.StepType = ETCGEffectStepType::CheckSourceMaterialCountAtTrigger;
	RequirementStep.Timing = ETCGEffectStepTiming::ActivationRequirement;
	RequirementStep.Value = 1;
	EffectRef.Steps.Add(RequirementStep);
	FTCGEffectStep ResolutionStep;
	ResolutionStep.StepType = ETCGEffectStepType::ModifyAttack;
	ResolutionStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
	ResolutionStep.Value = 1;
	EffectRef.Steps.Add(ResolutionStep);

	FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	Entry.SourceMaterialCountAtTrigger = 0;
	TestFalse(
		TEXT("An unmet activation requirement rejects the candidate link"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	Entry.SourceMaterialCountAtTrigger = 1;
	TestTrue(
		TEXT("The same candidate is legal once its activation requirement is met"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeclaredTargetFizzleTest,
	"TCG.Effects.Timing.DeclaredTargetIsLockedAndFizzles",
	TCGEffectTimingTests::TestFlags)

bool FTCGDeclaredTargetFizzleTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("TargetLockSource"), 0, 0);
	const FTCGCardInstance LockedTarget = GameState->AddCardInstance(
		TEXT("LockedGraveyardTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	const FTCGCardInstance OtherLegalTarget = GameState->AddCardInstance(
		TEXT("OtherLegalGraveyardTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);

	const FTCGEffectTargetFilter GraveyardFilter =
		MakeTargetFilter(ETCGEffectTargetMode::Controller, ETCGCardLocation::Graveyard);
	FTCGEffectChainEntry Entry = MakePreparedTargetedEntry(
		Source,
		LockedTarget,
		ETCGEffectStepType::MoveSelectedTargetsToHand,
		GraveyardFilter);
	Entry.bRequiresTargetOnBoard = false;

	TestTrue(
		TEXT("The committed link can resolve while its exact declared target remains legal"),
		UTCG_EffectResolver::CanResolveEffectChainEntry(GameState, Entry));

	FTCGCardInstance* MovedLockedTarget =
		GameState->FindCardInstance(LockedTarget.CardInstanceId);
	TestNotNull(TEXT("The declared target still exists before it is moved"), MovedLockedTarget);
	if (!MovedLockedTarget)
	{
		return false;
	}
	MovedLockedTarget->Location = ETCGCardLocation::Banish;
	MovedLockedTarget->LocationIndex = 0;
	TestFalse(
		TEXT("Moving the declared target makes the link fizzle even when another legal target exists"),
		UTCG_EffectResolver::CanResolveEffectChainEntry(GameState, Entry));

	TArray<FTCGEffectChainEntry> Chain{Entry};
	TestFalse(
		TEXT("A fizzled link does not resolve by selecting a replacement target"),
		GameState->ResolveEffectChain(Chain));
	const FTCGCardInstance* UnchosenReplacement =
		GameState->FindCardInstance(OtherLegalTarget.CardInstanceId);
	TestNotNull(
		TEXT("The other legal card still exists after the link fizzles"),
		UnchosenReplacement);
	if (UnchosenReplacement)
	{
		TestEqual(
			TEXT("The resolver never retargets the effect to the other legal card"),
			UnchosenReplacement->Location,
			ETCGCardLocation::Graveyard);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGCommittedSourceMovementTest,
	"TCG.Effects.Timing.CommittedLinkSurvivesSourceMovement",
	TCGEffectTimingTests::TestFlags)

bool FTCGCommittedSourceMovementTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("CommittedSource"), 0, 0);
	const FTCGCardInstance DeclaredTarget = GameState->AddCardInstance(
		TEXT("CommittedSourceGraveyardTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);

	const FTCGEffectTargetFilter GraveyardFilter =
		MakeTargetFilter(ETCGEffectTargetMode::Controller, ETCGCardLocation::Graveyard);
	FTCGEffectChainEntry Entry = MakePreparedTargetedEntry(
		Source,
		DeclaredTarget,
		ETCGEffectStepType::MoveSelectedTargetsToHand,
		GraveyardFilter);
	Entry.bRequiresTargetOnBoard = false;

	FTCGCardInstance* MovedSource =
		GameState->FindCardInstance(Source.CardInstanceId);
	TestNotNull(TEXT("The committed effect source exists before it moves"), MovedSource);
	if (!MovedSource)
	{
		return false;
	}
	MovedSource->Location = ETCGCardLocation::Graveyard;
	MovedSource->LocationIndex = 1;
	MovedSource->ZoneId = NAME_None;
	MovedSource->StackId.Invalidate();
	MovedSource->StackIndex = INDEX_NONE;

	TestTrue(
		TEXT("Moving a committed link's source does not invalidate its still-legal declared target"),
		UTCG_EffectResolver::CanResolveEffectChainEntry(GameState, Entry));

	TArray<FTCGEffectChainEntry> Chain{Entry};
	TestTrue(
		TEXT("The committed effect resolves after its source leaves the field"),
		GameState->ResolveEffectChain(Chain));
	const FTCGCardInstance* ResolvedTarget =
		GameState->FindCardInstance(DeclaredTarget.CardInstanceId);
	TestNotNull(TEXT("The declared target still exists after resolution"), ResolvedTarget);
	if (ResolvedTarget)
	{
		TestEqual(
			TEXT("The committed effect moves its declared target to the hand"),
			ResolvedTarget->Location,
			ETCGCardLocation::Hand);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGUnactivatedGraveyardTriggerLocationChangeTest,
	"TCG.Effects.Timing.UnactivatedGraveyardTriggerNeedsOriginalLocation",
	TCGEffectTimingTests::TestFlags)

bool FTCGUnactivatedGraveyardTriggerLocationChangeTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardInstance& SourceRef = GameState->AddCardInstance(
		TEXT("SavedGraveyardTriggerSource"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	const FGuid SourceId = SourceRef.CardInstanceId;
	const FTCGCardInstance SourceSnapshot = SourceRef;
	GameState->AddCardInstance(
		TEXT("SavedGraveyardTriggerDrawTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnSentToGraveyard;
	FTCGEffectStep DrawStep;
	DrawStep.StepType = ETCGEffectStepType::DrawCards;
	DrawStep.TargetMode = ETCGEffectTargetMode::Controller;
	DrawStep.Timing = ETCGEffectStepTiming::Resolution;
	DrawStep.Value = 1;
	EffectRef.Steps.Add(DrawStep);

	FTCGEffectChainEntry Entry = MakeEntry(SourceSnapshot, EffectRef);
	Entry.SourceLocationAtActivation = ETCGCardLocation::Graveyard;
	Entry.bRequiresSourceOnBoard = false;
	Entry.bRequiresTargetOnBoard = false;
	TestTrue(
		TEXT("The saved graveyard trigger is legal while its source remains there"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	FTCGCardInstance* Source = GameState->FindCardInstance(SourceId);
	TestNotNull(TEXT("The saved trigger source still exists"), Source);
	if (!Source)
	{
		return false;
	}
	const TArray<ETCGCardLocation> OtherLocations{
		ETCGCardLocation::Hand,
		ETCGCardLocation::Deck,
		ETCGCardLocation::Board,
		ETCGCardLocation::Banish};
	for (const ETCGCardLocation NewLocation : OtherLocations)
	{
		Source->Location = NewLocation;
		TestFalse(
			*FString::Printf(
				TEXT("The saved graveyard trigger cannot activate after moving to location %d"),
				static_cast<int32>(NewLocation)),
			UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGRelationalDeclaredTargetFizzleTest,
	"TCG.Effects.Timing.RelationalDeclaredTargetsRevalidateTogether",
	TCGEffectTimingTests::TestFlags)

bool FTCGRelationalDeclaredTargetFizzleTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("RelationalTargetSource"), 0, 0);
	const FTCGCardInstance OpponentTarget =
		AddBoardTopCard(*GameState, TEXT("RelationalOpponentTarget"), 1, 0);
	const TArray<FGuid> SourceMaterials =
		AddMaterialsUnderBoardTop(*GameState, Source.CardInstanceId, 1);
	const TArray<FGuid> OpponentMaterials =
		AddMaterialsUnderBoardTop(*GameState, OpponentTarget.CardInstanceId, 1);
	TestEqual(
		TEXT("The own declared target fixture has one material"),
		SourceMaterials.Num(),
		1);
	TestEqual(
		TEXT("The opposing declared target fixture has one material"),
		OpponentMaterials.Num(),
		1);
	if (SourceMaterials.Num() != 1 || OpponentMaterials.Num() != 1)
	{
		return false;
	}

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

	FTCGEffectStep SelectOwnTarget;
	SelectOwnTarget.StepType = ETCGEffectStepType::SelectTarget;
	SelectOwnTarget.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	SelectOwnTarget.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectOwnTarget.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectOwnTarget.TargetFilter =
		MakeTargetFilter(ETCGEffectTargetMode::Controller, ETCGCardLocation::Board);
	EffectRef.Steps.Add(SelectOwnTarget);

	FTCGEffectStep SelectMatchingOpponentTarget;
	SelectMatchingOpponentTarget.StepType = ETCGEffectStepType::SelectTarget;
	SelectMatchingOpponentTarget.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	SelectMatchingOpponentTarget.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectMatchingOpponentTarget.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectMatchingOpponentTarget.TargetFilter =
		MakeTargetFilter(ETCGEffectTargetMode::Opponent, ETCGCardLocation::Board);
	SelectMatchingOpponentTarget.TargetFilter.bRequireSameMaterialCountAsFirstSelectedTarget = true;
	EffectRef.Steps.Add(SelectMatchingOpponentTarget);

	FTCGEffectStep ResolutionStep;
	ResolutionStep.StepType = ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount;
	ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
	EffectRef.Steps.Add(ResolutionStep);

	FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	Entry.TargetCardInstanceId = OpponentTarget.CardInstanceId;
	Entry.SecondaryTargetCardInstanceId = OpponentTarget.CardInstanceId;
	Entry.SelectedTargetCardInstanceIds = {
		Source.CardInstanceId,
		OpponentTarget.CardInstanceId};
	Entry.DeclaredTargetsByStep.Add(
		0,
		TArray<FGuid>{Source.CardInstanceId});
	Entry.DeclaredTargetsByStep.Add(
		1,
		TArray<FGuid>{OpponentTarget.CardInstanceId});
	Entry.DeclaredActivationTargetCount = 2;
	Entry.bActivationPreparationProcessed = true;
	Entry.bOptionalAcceptanceProcessed = true;
	Entry.bActivationPresentationProcessed = true;
	Entry.bOpponentResponsesProcessed = true;

	TestTrue(
		TEXT("The committed multi-target link is legal while both targets have matching material counts"),
		UTCG_EffectResolver::CanResolveEffectChainEntry(GameState, Entry));

	FTCGCardInstance* RemovedOpponentMaterial =
		GameState->FindCardInstance(OpponentMaterials[0]);
	TestNotNull(
		TEXT("The opponent material exists before the higher chain removes it"),
		RemovedOpponentMaterial);
	if (!RemovedOpponentMaterial)
	{
		return false;
	}
	RemovedOpponentMaterial->Location = ETCGCardLocation::Graveyard;
	RemovedOpponentMaterial->LocationIndex = 0;
	RemovedOpponentMaterial->ZoneId = NAME_None;
	RemovedOpponentMaterial->StackId.Invalidate();
	RemovedOpponentMaterial->StackIndex = INDEX_NONE;

	TestFalse(
		TEXT("Changing one declared target's material count makes the relational target contract fizzle"),
		UTCG_EffectResolver::CanResolveEffectChainEntry(GameState, Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPaidCostPersistenceTest,
	"TCG.Effects.Timing.PaidCostIsNotRecheckedAtResolution",
	TCGEffectTimingTests::TestFlags)

bool FTCGPaidCostPersistenceTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("PaidCostSource"), 0, 0);
	FTCGCardInstance& CardUsedToPay = GameState->AddCardInstance(
		TEXT("PaidDiscard"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Hand);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	FTCGEffectStep CostStep;
	CostStep.StepType = ETCGEffectStepType::DiscardCards;
	CostStep.TargetMode = ETCGEffectTargetMode::Controller;
	CostStep.Timing = ETCGEffectStepTiming::ActivationCost;
	CostStep.Value = 1;
	EffectRef.Steps.Add(CostStep);

	FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	TestTrue(
		TEXT("The activation is legal while its discard cost can be paid"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	CardUsedToPay.Location = ETCGCardLocation::Graveyard;
	CardUsedToPay.LocationIndex = 0;
	Entry.bActivationPreparationProcessed = true;
	Entry.bOptionalAcceptanceProcessed = true;
	TestFalse(
		TEXT("The same activation cost is no longer affordable after payment"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	TestTrue(
		TEXT("A committed link remains resolvable without charging or checking the paid cost again"),
		UTCG_EffectResolver::CanResolveEffectChainEntry(GameState, Entry));
	TestEqual(
		TEXT("The paid card remains in the graveyard"),
		CardUsedToPay.Location,
		ETCGCardLocation::Graveyard);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGReverseChainResolutionTest,
	"TCG.Effects.Timing.ChainResolvesLastInFirstOut",
	TCGEffectTimingTests::TestFlags)

bool FTCGReverseChainResolutionTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance ChainOneSource =
		AddBoardTopCard(*GameState, TEXT("ChainOneSource"), 0, 0);
	const FTCGCardInstance ChainTwoSource =
		AddBoardTopCard(*GameState, TEXT("ChainTwoSource"), 0, 1);
	const FTCGCardInstance Target =
		AddBoardTopCard(*GameState, TEXT("ContestedTarget"), 1, 0);
	const FGuid TargetId = Target.CardInstanceId;

	const FTCGEffectTargetFilter OpponentBoardFilter =
		MakeTargetFilter(ETCGEffectTargetMode::Opponent, ETCGCardLocation::Board);
	FTCGEffectChainEntry ChainOne = MakePreparedTargetedEntry(
		ChainOneSource,
		Target,
		ETCGEffectStepType::ReturnUnitToTopDeck,
		OpponentBoardFilter);
	FTCGEffectChainEntry ChainTwo = MakePreparedTargetedEntry(
		ChainTwoSource,
		Target,
		ETCGEffectStepType::SendUnitToGraveyard,
		OpponentBoardFilter);
	ChainOne.ChainIndex = 1;
	ChainTwo.ChainIndex = 2;

	TArray<FTCGEffectChainEntry> Chain;
	Chain.Add(ChainOne);
	Chain.Add(ChainTwo);
	TestTrue(
		TEXT("At least one committed chain link resolves"),
		GameState->ResolveEffectChain(Chain));

	const FTCGCardInstance* ResolvedTarget = GameState->FindCardInstance(TargetId);
	TestNotNull(TEXT("The contested target still exists after chain resolution"), ResolvedTarget);
	if (ResolvedTarget)
	{
		TestEqual(
			TEXT("Chain 2 sends the target to the graveyard before Chain 1 can return it to the deck"),
			ResolvedTarget->Location,
			ETCGCardLocation::Graveyard);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMultipleActivationCostsRejectedTest,
	"TCG.Effects.Timing.MultipleActivationCostsAreRejectedBeforeMutation",
	TCGEffectTimingTests::TestFlags)

bool FTCGMultipleActivationCostsRejectedTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("MultipleCostSource"), 0, 0);
	const TArray<FGuid> MaterialIds =
		AddMaterialsUnderBoardTop(*GameState, Source.CardInstanceId, 1);
	const FTCGCardInstance& HandCard = GameState->AddCardInstance(
		FName(TEXT("MultipleCostHandCard")),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Hand);
	const FGuid HandCardId = HandCard.CardInstanceId;

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

	FTCGEffectStep DetachCost;
	DetachCost.StepType = ETCGEffectStepType::DetachMaterials;
	DetachCost.TargetMode = ETCGEffectTargetMode::SourceCard;
	DetachCost.Timing = ETCGEffectStepTiming::ActivationCost;
	DetachCost.Value = 1;
	EffectRef.Steps.Add(DetachCost);

	FTCGEffectStep DiscardCost;
	DiscardCost.StepType = ETCGEffectStepType::DiscardCards;
	DiscardCost.TargetMode = ETCGEffectTargetMode::Controller;
	DiscardCost.Timing = ETCGEffectStepTiming::ActivationCost;
	DiscardCost.Value = 1;
	EffectRef.Steps.Add(DiscardCost);

	FTCGEffectStep ResolutionStep;
	ResolutionStep.StepType = ETCGEffectStepType::ModifyAttack;
	ResolutionStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
	ResolutionStep.Value = 1;
	EffectRef.Steps.Add(ResolutionStep);

	AddExpectedError(
		TEXT("Reason=MalformedStepTimingContract"),
		EAutomationExpectedErrorFlags::Contains,
		1);
	TestFalse(
		TEXT("A link with multiple mutating activation-cost steps is invalid"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));

	TArray<FTCGEffectChainEntry> Chain;
	TestFalse(
		TEXT("The malformed link is rejected before chain insertion"),
		UTCG_EffectResolver::AddCardEffectRefToChain(
			GameState,
			Chain,
			Source.CardInstanceId,
			Source.CardInstanceId,
			EffectRef));
	TestEqual(TEXT("No malformed link entered the chain"), Chain.Num(), 0);

	const FTCGCardInstance* UnpaidHandCard = GameState->FindCardInstance(HandCardId);
	TestNotNull(TEXT("The discard candidate still exists"), UnpaidHandCard);
	if (UnpaidHandCard)
	{
		TestEqual(
			TEXT("Rejecting the link did not discard a card"),
			UnpaidHandCard->Location,
			ETCGCardLocation::Hand);
	}
	TestEqual(
		TEXT("Rejecting the link did not detach a material"),
		GameState->GetCardsUnderneathCount(Source.CardInstanceId),
		1);
	if (MaterialIds.Num() == 1)
	{
		const FTCGCardInstance* UnpaidMaterial =
			GameState->FindCardInstance(MaterialIds[0]);
		TestNotNull(TEXT("The unpaid material still exists"), UnpaidMaterial);
		if (UnpaidMaterial)
		{
			TestEqual(
				TEXT("The unpaid material remains on the board"),
				UnpaidMaterial->Location,
				ETCGCardLocation::Board);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExplicitActivationTargetBindingTest,
	"TCG.Effects.Timing.MultipleDeclaredTargetsRequireExplicitBinding",
	TCGEffectTimingTests::TestFlags)

bool FTCGExplicitActivationTargetBindingTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("BoundTargetSource"), 0, 0);
	const FTCGCardInstance FirstTarget = GameState->AddCardInstance(
		TEXT("FirstBoundGraveyardTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	const FTCGCardInstance SecondTarget = GameState->AddCardInstance(
		TEXT("SecondBoundGraveyardTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	const FTCGEffectTargetFilter GraveyardFilter =
		MakeTargetFilter(ETCGEffectTargetMode::Controller, ETCGCardLocation::Graveyard);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	for (int32 SelectionIndex = 0; SelectionIndex < 2; ++SelectionIndex)
	{
		FTCGEffectStep SelectTargetStep;
		SelectTargetStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectTargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		SelectTargetStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		SelectTargetStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		SelectTargetStep.TargetFilter = GraveyardFilter;
		EffectRef.Steps.Add(SelectTargetStep);
	}

	FTCGEffectStep MoveTargetStep;
	MoveTargetStep.StepType = ETCGEffectStepType::MoveGraveyardCardToHand;
	MoveTargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	MoveTargetStep.Timing = ETCGEffectStepTiming::Resolution;
	MoveTargetStep.TargetFilter = GraveyardFilter;
	EffectRef.Steps.Add(MoveTargetStep);

	AddExpectedError(
		TEXT("Reason=MalformedStepTimingContract"),
		EAutomationExpectedErrorFlags::Contains,
		1);
	TestFalse(
		TEXT("A SelectedTarget result cannot ambiguously consume the last of multiple formal targets"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));

	EffectRef.Steps[2].SelectedTargetStepIndex = 0;
	TestTrue(
		TEXT("Binding the result to a valid formal target declaration makes the effect legal"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));

	FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	// Intentionally leave the legacy last-selected cache pointing at the second
	// target. The result must use its explicit declaration binding instead.
	Entry.SecondaryTargetCardInstanceId = SecondTarget.CardInstanceId;
	Entry.SelectedTargetCardInstanceIds = {
		FirstTarget.CardInstanceId,
		SecondTarget.CardInstanceId};
	Entry.DeclaredTargetsByStep.Add(
		0,
		TArray<FGuid>{FirstTarget.CardInstanceId});
	Entry.DeclaredTargetsByStep.Add(
		1,
		TArray<FGuid>{SecondTarget.CardInstanceId});
	Entry.DeclaredTargetMaterialCountsByStep.Add(0, TArray<int32>{0});
	Entry.DeclaredTargetMaterialCountsByStep.Add(1, TArray<int32>{0});
	Entry.DeclaredActivationTargetCount = 2;
	Entry.bActivationPreparationProcessed = true;
	Entry.bOptionalAcceptanceProcessed = true;
	Entry.bActivationPresentationProcessed = true;
	Entry.bOpponentResponsesProcessed = true;

	TArray<FTCGEffectChainEntry> Chain{Entry};
	TestTrue(TEXT("The explicitly bound link resolves"), GameState->ResolveEffectChain(Chain));
	const FTCGCardInstance* ResolvedFirst =
		GameState->FindCardInstance(FirstTarget.CardInstanceId);
	const FTCGCardInstance* UnconsumedSecond =
		GameState->FindCardInstance(SecondTarget.CardInstanceId);
	TestNotNull(TEXT("The first declared target still exists"), ResolvedFirst);
	TestNotNull(TEXT("The second declared target still exists"), UnconsumedSecond);
	if (ResolvedFirst)
	{
		TestEqual(
			TEXT("The result consumes its explicitly bound first target"),
			ResolvedFirst->Location,
			ETCGCardLocation::Hand);
	}
	if (UnconsumedSecond)
	{
		TestEqual(
			TEXT("The unrelated second declaration remains in the graveyard"),
			UnconsumedSecond->Location,
			ETCGCardLocation::Graveyard);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDistinctActivationTargetAssignmentTest,
	"TCG.Effects.Timing.RequiredTargetsNeedDistinctCompleteAssignment",
	TCGEffectTimingTests::TestFlags)

bool FTCGDistinctActivationTargetAssignmentTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("CompleteAssignmentSource"), 0, 0);
	GameState->AddCardInstance(
		TEXT("OnlySharedCandidate"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	for (int32 SelectionIndex = 0; SelectionIndex < 2; ++SelectionIndex)
	{
		FTCGEffectStep SelectTargetStep;
		SelectTargetStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectTargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		SelectTargetStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		SelectTargetStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		SelectTargetStep.TargetFilter = MakeTargetFilter(
			ETCGEffectTargetMode::Controller,
			ETCGCardLocation::Graveyard);
		EffectRef.Steps.Add(SelectTargetStep);
	}
	FTCGEffectStep ResolutionStep;
	ResolutionStep.StepType = ETCGEffectStepType::ModifyAttack;
	ResolutionStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	ResolutionStep.Timing = ETCGEffectStepTiming::Resolution;
	ResolutionStep.Value = 1;
	EffectRef.Steps.Add(ResolutionStep);

	TestFalse(
		TEXT("Two required declarations cannot both rely on one shared card"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));

	GameState->AddCardInstance(
		TEXT("SecondDistinctCandidate"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The same effect is legal once a complete distinct assignment exists"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGUnsupportedActivationCostRejectedTest,
	"TCG.Effects.Timing.UnsupportedActivationCostIsRejected",
	TCGEffectTimingTests::TestFlags)

bool FTCGUnsupportedActivationCostRejectedTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("UnsupportedCostSource"), 0, 0);
	GameState->AddCardInstance(
		TEXT("UnsupportedCostHandCard"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Hand);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
	FTCGEffectStep UnsupportedCost;
	UnsupportedCost.StepType = ETCGEffectStepType::MoveHandCardToTopDeck;
	UnsupportedCost.TargetMode = ETCGEffectTargetMode::Controller;
	UnsupportedCost.Timing = ETCGEffectStepTiming::ActivationCost;
	UnsupportedCost.Value = 1;
	EffectRef.Steps.Add(UnsupportedCost);

	AddExpectedError(
		TEXT("Reason=MalformedStepTimingContract"),
		EAutomationExpectedErrorFlags::Contains,
		1);
	TestFalse(
		TEXT("A movement primitive without ActivationCost semantics cannot be authored as a cost"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDirectActivationCostAffordabilityTest,
	"TCG.Effects.Timing.AtomicActivationCostsRequireAvailableResources",
	TCGEffectTimingTests::TestFlags)

bool FTCGDirectActivationCostAffordabilityTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("DirectCostSource"), 0, 0);

	auto CanActivateSourceCost = [GameState, &Source](
		const ETCGEffectStepType StepType,
		const int32 Value = 1,
		const bool bAllowPartial = false)
	{
		FTCGEffectStep CostStep;
		CostStep.StepType = StepType;
		CostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		CostStep.Timing = ETCGEffectStepTiming::ActivationCost;
		CostStep.Value = Value;
		CostStep.bAllowPartialSuccess = bAllowPartial;
		return UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSingleActivationCostEffect(CostStep)));
	};

	TestFalse(
		TEXT("DetachMaterials is not payable without enough Essence"),
		CanActivateSourceCost(ETCGEffectStepType::DetachMaterials));
	TestFalse(
		TEXT("MoveBottomOverlayToGraveyard is not payable without Essence"),
		CanActivateSourceCost(ETCGEffectStepType::MoveBottomOverlayToGraveyard));
	TestFalse(
		TEXT("RemoveMaterialFromTargetUnit is not payable without Essence"),
		CanActivateSourceCost(ETCGEffectStepType::RemoveMaterialFromTargetUnit));
	TestTrue(
		TEXT("DetachAllMaterials accepts a valid Unit even when its Essence set is empty"),
		CanActivateSourceCost(ETCGEffectStepType::DetachAllMaterials));

	AddMaterialsUnderBoardTop(*GameState, Source.CardInstanceId, 1);
	TestTrue(
		TEXT("DetachMaterials becomes payable when the required Essence exists"),
		CanActivateSourceCost(ETCGEffectStepType::DetachMaterials));
	TestFalse(
		TEXT("A non-partial two-Essence detach rejects a one-Essence stack"),
		CanActivateSourceCost(ETCGEffectStepType::DetachMaterials, 2));
	TestFalse(
		TEXT("An activation cost cannot use partial success to underpay Essence"),
		CanActivateSourceCost(ETCGEffectStepType::DetachMaterials, 2, true));
	TestTrue(
		TEXT("MoveBottomOverlayToGraveyard becomes payable when Essence exists"),
		CanActivateSourceCost(ETCGEffectStepType::MoveBottomOverlayToGraveyard));
	TestTrue(
		TEXT("RemoveMaterialFromTargetUnit becomes payable when Essence exists"),
		CanActivateSourceCost(ETCGEffectStepType::RemoveMaterialFromTargetUnit));

	FTCGEffectStep DiscardCost;
	DiscardCost.StepType = ETCGEffectStepType::DiscardCards;
	DiscardCost.TargetMode = ETCGEffectTargetMode::Controller;
	DiscardCost.Timing = ETCGEffectStepTiming::ActivationCost;
	DiscardCost.Value = 1;
	TestFalse(
		TEXT("DiscardCards is not payable from an empty hand"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSingleActivationCostEffect(DiscardCost))));
	GameState->AddCardInstance(
		TEXT("DirectCostDiscardOne"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Hand);
	TestTrue(
		TEXT("DiscardCards becomes payable when the hand has enough cards"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSingleActivationCostEffect(DiscardCost))));

	DiscardCost.StepType = ETCGEffectStepType::DiscardRandomCards;
	DiscardCost.Value = 2;
	TestFalse(
		TEXT("DiscardRandomCards validates its full requested count"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSingleActivationCostEffect(DiscardCost))));
	GameState->AddCardInstance(
		TEXT("DirectCostDiscardTwo"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Hand);
	TestTrue(
		TEXT("DiscardRandomCards becomes payable at the requested hand count"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSingleActivationCostEffect(DiscardCost))));

	FTCGCardInstance& HandSourceRef = GameState->AddCardInstance(
		TEXT("DiscardSourceInHand"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Hand);
	const FTCGCardInstance HandSource = HandSourceRef;
	FTCGEffectStep DiscardSourceCost;
	DiscardSourceCost.StepType = ETCGEffectStepType::DiscardSource;
	DiscardSourceCost.TargetMode = ETCGEffectTargetMode::SourceCard;
	DiscardSourceCost.Timing = ETCGEffectStepTiming::ActivationCost;
	FTCGCardEffectRef DiscardSourceEffect;
	DiscardSourceEffect.Trigger = ETCGEffectTrigger::OnPlay;
	DiscardSourceEffect.Steps.Add(DiscardSourceCost);
	FTCGEffectStep DiscardSourceDraw;
	DiscardSourceDraw.StepType = ETCGEffectStepType::DrawCards;
	DiscardSourceDraw.TargetMode = ETCGEffectTargetMode::Controller;
	DiscardSourceDraw.Timing = ETCGEffectStepTiming::Resolution;
	DiscardSourceDraw.Value = 1;
	DiscardSourceEffect.Steps.Add(DiscardSourceDraw);
	GameState->AddCardInstance(
		TEXT("DiscardSourceDrawTarget"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck);
	FTCGEffectChainEntry HandSourceEntry = MakeEntry(
		HandSource,
		DiscardSourceEffect);
	HandSourceEntry.bRequiresSourceOnBoard = false;
	HandSourceEntry.bRequiresTargetOnBoard = false;
	TestTrue(
		TEXT("DiscardSource is payable only while the owned source is in hand"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			HandSourceEntry));
	GameState->FindCardInstance(HandSource.CardInstanceId)->Location =
		ETCGCardLocation::Deck;
	TestFalse(
		TEXT("DiscardSource rejects a source that has left the hand"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			HandSourceEntry));

	FTCGEffectStep BanishSourceCost;
	BanishSourceCost.StepType = ETCGEffectStepType::BanishSource;
	BanishSourceCost.TargetMode = ETCGEffectTargetMode::SourceCard;
	BanishSourceCost.Timing = ETCGEffectStepTiming::ActivationCost;
	TestTrue(
		TEXT("BanishSource can pay from a controlled board source"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSingleActivationCostEffect(BanishSourceCost))));
	FTCGEffectChainEntry InvalidBanishEntry = MakeEntry(
		HandSource,
		MakeSingleActivationCostEffect(BanishSourceCost));
	InvalidBanishEntry.bRequiresSourceOnBoard = false;
	InvalidBanishEntry.bRequiresTargetOnBoard = false;
	TestFalse(
		TEXT("BanishSource rejects a source in an unsupported location"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			InvalidBanishEntry));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFilteredAndBoundActivationCostTest,
	"TCG.Effects.Timing.SelectedTargetCostsNeedAPayableAssignment",
	TCGEffectTimingTests::TestFlags)

bool FTCGFilteredAndBoundActivationCostTest::RunTest(const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("BoundCostSource"), 0, 0);
	const FTCGCardInstance EmptyOpponentTarget =
		AddBoardTopCard(*GameState, TEXT("EmptyBoundCostTarget"), 1, 0);

	auto MakeSelectedTargetCostEffect = [](
		const FTCGEffectStep& AuthoredCostStep)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;

		FTCGEffectStep TargetStep;
		TargetStep.StepType = ETCGEffectStepType::SelectTarget;
		TargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		TargetStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		TargetStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		TargetStep.TargetFilter = MakeTargetFilter(
			ETCGEffectTargetMode::Opponent,
			ETCGCardLocation::Board);
		EffectRef.Steps.Add(TargetStep);
		EffectRef.Steps.Add(AuthoredCostStep);

		FTCGEffectStep ResultStep;
		ResultStep.StepType = ETCGEffectStepType::ModifyAttack;
		ResultStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		ResultStep.Timing = ETCGEffectStepTiming::Resolution;
		ResultStep.Value = 1;
		EffectRef.Steps.Add(ResultStep);
		return EffectRef;
	};

	for (const ETCGEffectStepType StepType : {
		ETCGEffectStepType::DetachMaterials,
		ETCGEffectStepType::MoveBottomOverlayToGraveyard,
		ETCGEffectStepType::RemoveMaterialFromTargetUnit})
	{
		FTCGEffectStep CostStep;
		CostStep.StepType = StepType;
		CostStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		CostStep.Timing = ETCGEffectStepTiming::ActivationCost;
		CostStep.Value = 1;
		TestFalse(
			*FString::Printf(
				TEXT("Selected-target cost %d rejects a target without Essence"),
				static_cast<int32>(StepType)),
			UTCG_EffectResolver::CanActivateEffectChainEntry(
				GameState,
				MakeEntry(Source, MakeSelectedTargetCostEffect(CostStep))));
	}

	const FTCGCardInstance PayableOpponentTarget =
		AddBoardTopCard(*GameState, TEXT("PayableBoundCostTarget"), 1, 1);
	const TArray<FGuid> MaterialIds = AddMaterialsUnderBoardTop(
		*GameState,
		PayableOpponentTarget.CardInstanceId,
		2);
	for (const ETCGEffectStepType StepType : {
		ETCGEffectStepType::DetachMaterials,
		ETCGEffectStepType::MoveBottomOverlayToGraveyard,
		ETCGEffectStepType::RemoveMaterialFromTargetUnit})
	{
		FTCGEffectStep CostStep;
		CostStep.StepType = StepType;
		CostStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		CostStep.Timing = ETCGEffectStepTiming::ActivationCost;
		CostStep.Value = 1;
		TestTrue(
			*FString::Printf(
				TEXT("Selected-target cost %d finds the payable target assignment"),
				static_cast<int32>(StepType)),
			UTCG_EffectResolver::CanActivateEffectChainEntry(
				GameState,
				MakeEntry(Source, MakeSelectedTargetCostEffect(CostStep))));
	}

	FTCGEffectStep FilteredDetachCost;
	FilteredDetachCost.StepType = ETCGEffectStepType::DetachFilteredMaterials;
	FilteredDetachCost.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	FilteredDetachCost.Timing = ETCGEffectStepTiming::ActivationCost;
	FilteredDetachCost.Value = 2;
	FilteredDetachCost.TargetFilter.bRequireElement = true;
	FilteredDetachCost.TargetFilter.RequiredElement = ETCGCardElement::Water;
	FilteredDetachCost.SecondaryTargetFilter.bRequireElement = true;
	FilteredDetachCost.SecondaryTargetFilter.RequiredElement = ETCGCardElement::Earth;
	TestFalse(
		TEXT("DetachFilteredMaterials rejects a stack missing its distinct secondary Essence"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSelectedTargetCostEffect(FilteredDetachCost))));
	if (MaterialIds.Num() >= 2)
	{
		GameState->FindCardInstance(MaterialIds[1])->Element =
			ETCGCardElement::Earth;
	}
	TestTrue(
		TEXT("DetachFilteredMaterials accepts a stack with both required Essence cards"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSelectedTargetCostEffect(FilteredDetachCost))));

	FTCGEffectStep DetachAllCost;
	DetachAllCost.StepType = ETCGEffectStepType::DetachAllMaterials;
	DetachAllCost.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	DetachAllCost.Timing = ETCGEffectStepTiming::ActivationCost;
	TestTrue(
		TEXT("DetachAllMaterials can bind a valid board Unit even when another candidate is empty"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MakeSelectedTargetCostEffect(DetachAllCost))));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGArbitraryFilteredDetachActivationCostTest,
	"TCG.Effects.Timing.FilteredDetachCostRequiresExactArbitraryCount",
	TCGEffectTimingTests::TestFlags)

bool FTCGArbitraryFilteredDetachActivationCostTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source =
		AddBoardTopCard(*GameState, TEXT("ArbitraryFilteredDetachSource"), 0, 0);
	const TArray<FGuid> MaterialIds = AddMaterialsUnderBoardTop(
		*GameState,
		Source.CardInstanceId,
		4);
	if (MaterialIds.Num() != 4)
	{
		AddError(TEXT("The filtered detach fixture did not create four Essence cards."));
		return false;
	}

	GameState->FindCardInstance(MaterialIds[0])->Element = ETCGCardElement::Water;
	GameState->FindCardInstance(MaterialIds[1])->Element = ETCGCardElement::Earth;
	GameState->FindCardInstance(MaterialIds[2])->Element = ETCGCardElement::Fire;
	GameState->FindCardInstance(MaterialIds[3])->Element = ETCGCardElement::Wind;

	FTCGEffectStep CostStep;
	CostStep.StepType = ETCGEffectStepType::DetachFilteredMaterials;
	CostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	CostStep.Timing = ETCGEffectStepTiming::ActivationCost;
	CostStep.Value = 3;
	CostStep.bAllowPartialSuccess = true;
	CostStep.TargetFilter.bRequireElement = true;
	CostStep.TargetFilter.RequiredElement = ETCGCardElement::Water;
	CostStep.SecondaryTargetFilter.bRequireElement = true;
	CostStep.SecondaryTargetFilter.RequiredElement = ETCGCardElement::Earth;

	const FTCGCardEffectRef EffectRef = MakeSingleActivationCostEffect(CostStep);
	TestFalse(
		TEXT("A three-Essence filtered cost rejects one primary and only one secondary match"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));

	FTCGEffectChainEntry UnpayableEntry = MakeEntry(Source, EffectRef);
	TestFalse(
		TEXT("Execution cannot partially pay an underfunded three-Essence filtered cost"),
		GameState->ResolveEffectStep(
			UnpayableEntry,
			CostStep,
			true,
			0,
			true));
	for (const FGuid& MaterialId : MaterialIds)
	{
		TestEqual(
			TEXT("Rejected filtered payment leaves every Essence card on the Board"),
			GameState->FindCardInstance(MaterialId)->Location,
			ETCGCardLocation::Board);
	}

	GameState->FindCardInstance(MaterialIds[2])->Element = ETCGCardElement::Earth;
	TestTrue(
		TEXT("The same three-Essence filtered cost is legal with two distinct secondary matches"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, EffectRef)));

	FTCGEffectChainEntry PayableEntry = MakeEntry(Source, EffectRef);
	TestTrue(
		TEXT("Execution atomically pays all three authored filtered Essence cards"),
		GameState->ResolveEffectStep(
			PayableEntry,
			CostStep,
			true,
			0,
			true));
	for (int32 MaterialIndex = 0; MaterialIndex < 3; ++MaterialIndex)
	{
		TestEqual(
			TEXT("Every selected filtered Essence card reached the graveyard"),
			GameState->FindCardInstance(MaterialIds[MaterialIndex])->Location,
			ETCGCardLocation::Graveyard);
	}
	TestEqual(
		TEXT("Unselected Essence remains on the Board"),
		GameState->FindCardInstance(MaterialIds[3])->Location,
		ETCGCardLocation::Board);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBanishSourceAndTargetCostAffordabilityTest,
	"TCG.Effects.Timing.BanishSourceAndTargetCostRequiresBothCards",
	TCGEffectTimingTests::TestFlags)

bool FTCGBanishSourceAndTargetCostAffordabilityTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGEffectTimingTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source = GameState->AddCardInstance(
		TEXT("BanishPairSource"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	AddBoardTopCard(*GameState, TEXT("BanishPairAttackRecipient"), 0, 0);

	FTCGCardEffectRef EffectRef;
	EffectRef.Trigger = ETCGEffectTrigger::OnSentToGraveyard;
	FTCGEffectStep TargetStep;
	TargetStep.StepType = ETCGEffectStepType::SelectTarget;
	TargetStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	TargetStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	TargetStep.Timing = ETCGEffectStepTiming::ActivationTarget;
	TargetStep.bRevalidateTargetAtResolution = false;
	TargetStep.TargetFilter = MakeTargetFilter(
		ETCGEffectTargetMode::Controller,
		ETCGCardLocation::Graveyard);
	EffectRef.Steps.Add(TargetStep);

	FTCGEffectStep BanishCost;
	BanishCost.StepType = ETCGEffectStepType::BanishSourceAndSelectedTargets;
	BanishCost.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	BanishCost.Timing = ETCGEffectStepTiming::ActivationCost;
	BanishCost.Value = 1;
	EffectRef.Steps.Add(BanishCost);

	FTCGEffectStep ResultStep;
	ResultStep.StepType = ETCGEffectStepType::ModifyAttackAllOwnUnitsUntilBattleEnd;
	ResultStep.TargetMode = ETCGEffectTargetMode::Controller;
	ResultStep.Timing = ETCGEffectStepTiming::Resolution;
	ResultStep.Value = 1;
	EffectRef.Steps.Add(ResultStep);

	FTCGEffectChainEntry Entry = MakeEntry(Source, EffectRef);
	Entry.bRequiresSourceOnBoard = false;
	Entry.bRequiresTargetOnBoard = false;
	TestFalse(
		TEXT("The source cannot also satisfy its required other-card banish cost"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	GameState->AddCardInstance(
		TEXT("BanishPairOtherCard"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The simultaneous banish cost is payable when source and other card both exist"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	EffectRef.Steps[1].Value = 2;
	Entry.EffectRef = EffectRef;
	TestFalse(
		TEXT("A one-card declaration cannot pay a mandatory two-other-card banish cost"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));
	EffectRef.Steps[1].bAllowPartialSuccess = true;
	Entry.EffectRef = EffectRef;
	TestFalse(
		TEXT("A banish activation cost cannot be partially paid"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(GameState, Entry));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
