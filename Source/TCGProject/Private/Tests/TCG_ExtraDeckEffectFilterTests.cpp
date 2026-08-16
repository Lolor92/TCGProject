#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGExtraDeckEffectFilterTests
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

	FTCGCardInstance& AddBoardTopCard(ATCG_GameState& GameState)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			TEXT("ExtraDeckFilterSource"),
			ETCGCardElement::Water,
			1,
			0,
			ETCGCardLocation::Board);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		return Card;
	}

	FTCGCardEffectRef MakeMoveEffect(
		const FTCGEffectTargetFilter& SelectionFilter,
		const ETCGEffectStepType MoveStepType)
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
		EffectRef.EffectId = TEXT("Test_ExtraDeckExplicitOptIn");

		FTCGEffectStep SelectStep;
		SelectStep.StepType = ETCGEffectStepType::SelectTarget;
		SelectStep.TargetMode = ETCGEffectTargetMode::Controller;
		SelectStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		SelectStep.Timing = ETCGEffectStepTiming::ActivationTarget;
		SelectStep.Value = 1;
		SelectStep.TargetFilter = SelectionFilter;
		EffectRef.Steps.Add(SelectStep);

		FTCGEffectStep MoveStep;
		MoveStep.StepType = MoveStepType;
		MoveStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
		MoveStep.SelectedTargetStepIndex = 0;
		MoveStep.Timing = ETCGEffectStepTiming::Resolution;
		MoveStep.Value = 1;
		MoveStep.TargetFilter = SelectionFilter;
		EffectRef.Steps.Add(MoveStep);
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExtraDeckEffectFilterOptInTest,
	"TCG.Effects.Filters.ExtraDeckRequiresExplicitOptIn",
	TCGExtraDeckEffectFilterTests::TestFlags)

bool FTCGExtraDeckEffectFilterOptInTest::RunTest(const FString& Parameters)
{
	using namespace TCGExtraDeckEffectFilterTests;

	FTCGEffectTargetFilter WildcardFilter;
	WildcardFilter.RequiredLocation = ETCGCardLocation::None;
	WildcardFilter.bRequireTopCard = false;
	TestTrue(
		TEXT("The ordinary wildcard still includes main-deck cards"),
		WildcardFilter.AllowsLocation(ETCGCardLocation::Deck));
	TestFalse(
		TEXT("The ordinary wildcard does not implicitly include Extra Deck cards"),
		WildcardFilter.AllowsLocation(ETCGCardLocation::ExtraDeck));

	FTCGEffectTargetFilter RequiredExtraDeckFilter = WildcardFilter;
	RequiredExtraDeckFilter.RequiredLocation = ETCGCardLocation::ExtraDeck;
	TestTrue(
		TEXT("RequiredLocation can explicitly opt into Extra Deck cards"),
		RequiredExtraDeckFilter.AllowsLocation(ETCGCardLocation::ExtraDeck));

	FTCGEffectTargetFilter AllowedExtraDeckFilter = WildcardFilter;
	AllowedExtraDeckFilter.AllowedLocations.Add(ETCGCardLocation::ExtraDeck);
	TestTrue(
		TEXT("AllowedLocations can explicitly opt into Extra Deck cards"),
		AllowedExtraDeckFilter.AllowsLocation(ETCGCardLocation::ExtraDeck));

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance Source = AddBoardTopCard(*GameState);
	const FTCGCardInstance ExtraDeckCard = GameState->AddCardInstance(
		TEXT("ExtraDeckFilterCandidate"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::ExtraDeck);
	FTCGEffectTargetFilter WildcardTargetFilter = WildcardFilter;
	WildcardTargetFilter.bExcludeSourceCard = true;
	const FTCGCardEffectRef WildcardMoveEffect = MakeMoveEffect(
		WildcardTargetFilter,
		ETCGEffectStepType::MoveSelectedTargetsToHand);
	TestFalse(
		TEXT("A generic wildcard target scan cannot use the otherwise eligible Extra Deck card"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, WildcardMoveEffect)));

	GameState->AddCardInstance(
		TEXT("ExtraDeckFilterDrawResource"),
		ETCGCardElement::Water,
		1,
		0,
		ETCGCardLocation::Deck);

	FTCGCardEffectRef SourceFilteredEffect;
	SourceFilteredEffect.Trigger = ETCGEffectTrigger::OnPlay;
	SourceFilteredEffect.EffectId = TEXT("Test_ExtraDeckSourceFilter");
	SourceFilteredEffect.bUseSourceFilter = true;
	SourceFilteredEffect.SourceFilter = WildcardFilter;
	FTCGEffectStep DrawStep;
	DrawStep.StepType = ETCGEffectStepType::DrawCards;
	DrawStep.TargetMode = ETCGEffectTargetMode::Controller;
	DrawStep.Timing = ETCGEffectStepTiming::Resolution;
	DrawStep.Value = 1;
	SourceFilteredEffect.Steps.Add(DrawStep);

	FTCGEffectChainEntry SourceFilteredEntry = MakeEntry(
		ExtraDeckCard,
		SourceFilteredEffect);
	SourceFilteredEntry.bRequiresSourceOnBoard = false;
	SourceFilteredEntry.bRequiresTargetOnBoard = false;
	TestFalse(
		TEXT("A wildcard source filter cannot activate from the Extra Deck"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			SourceFilteredEntry));

	SourceFilteredEffect.SourceFilter = RequiredExtraDeckFilter;
	SourceFilteredEntry.EffectRef = SourceFilteredEffect;
	TestTrue(
		TEXT("An explicitly authored Extra Deck source filter remains valid"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			SourceFilteredEntry));

	const FTCGCardEffectRef MoveToHandEffect = MakeMoveEffect(
		RequiredExtraDeckFilter,
		ETCGEffectStepType::MoveSelectedTargetsToHand);
	TestTrue(
		TEXT("Deterministic preflight accepts an explicitly targeted Extra Deck card moving to hand"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MoveToHandEffect)));

	const FTCGCardEffectRef MoveToGraveyardEffect = MakeMoveEffect(
		AllowedExtraDeckFilter,
		ETCGEffectStepType::MoveSelectedTargetsToGraveyard);
	TestTrue(
		TEXT("Deterministic preflight accepts AllowedLocations Extra Deck targets moving to graveyard"),
		UTCG_EffectResolver::CanActivateEffectChainEntry(
			GameState,
			MakeEntry(Source, MoveToGraveyardEffect)));
	return true;
}

#endif
