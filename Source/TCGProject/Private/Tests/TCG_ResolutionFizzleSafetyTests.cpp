#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_CardMovementService.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGResolutionFizzleSafetyTests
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

	FGuid AddStackCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex,
		const FGuid& StackId,
		const int32 StackIndex,
		const int32 Cost = 0)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			Cost + 1,
			OwnerPlayerIndex,
			ETCGCardLocation::Board,
			Cost);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card.StackId = StackId;
		Card.StackIndex = StackIndex;
		return Card.CardInstanceId;
	}

	FGuid AddLooseCard(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const ETCGCardLocation Location,
		const int32 Cost = 0)
	{
		return GameState.AddCardInstance(
			FName(DefinitionName),
			ETCGCardElement::Water,
			Cost + 1,
			0,
			Location,
			Cost).CardInstanceId;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGStaleUnitIdentityDoesNotMoveReplacementStackTest,
	"TCG.ResolutionFizzle.StaleUnitIdentityDoesNotMoveReplacementStack",
	TCGResolutionFizzleSafetyTests::TestFlags)

bool FTCGStaleUnitIdentityDoesNotMoveReplacementStackTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGResolutionFizzleSafetyTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid StackId = FGuid::NewGuid();
	const FGuid MaterialId = AddStackCard(
		*GameState,
		TEXT("FizzleMaterial"),
		0,
		0,
		StackId,
		0);
	const FGuid RecordedUnitId = AddStackCard(
		*GameState,
		TEXT("OriginallyTargetedUnit"),
		0,
		0,
		StackId,
		1,
		1);
	const FGuid ReplacementUnitId = AddStackCard(
		*GameState,
		TEXT("HigherChainReplacementUnit"),
		0,
		0,
		StackId,
		2,
		2);
	const FGuid GraveyardAttachSourceId = AddLooseCard(
		*GameState,
		TEXT("StaleTargetAttachSource"),
		ETCGCardLocation::Graveyard);
	const FGuid StackPlaySourceId = AddLooseCard(
		*GameState,
		TEXT("StaleTargetStackPlaySource"),
		ETCGCardLocation::Hand,
		3);

	TestFalse(
		TEXT("A recorded Unit that became Essence cannot detach from its replacement"),
		UTCG_CardMovementService::MoveBottomOverlayToGraveyard(
			GameState,
			RecordedUnitId));
	FTCGEffectChainEntry PendingChoiceEntry;
	PendingChoiceEntry.SourceCardInstanceId = ReplacementUnitId;
	PendingChoiceEntry.ControllerPlayerIndex = 0;
	TestFalse(
		TEXT("A stale Unit target cannot open a replacement material prompt"),
		GameState->BeginPendingRemoveMaterialChoice(
			0,
			RecordedUnitId,
			PendingChoiceEntry,
			ETCGCardMoveReason::CardEffect));
	TestFalse(
		TEXT("The stale material target leaves no pending choice"),
		GameState->HasPendingRemoveMaterialChoice());
	TestFalse(
		TEXT("A pending material choice cannot detach from a replacement Unit"),
		GameState->RemoveMaterialFromUnit(
			RecordedUnitId,
			MaterialId,
			ETCGCardMoveReason::CardEffect));
	TestFalse(
		TEXT("A stale Unit target cannot redirect an attachment to its replacement"),
		GameState->AttachSourceCardUnderWaterUnit(
			GraveyardAttachSourceId,
			RecordedUnitId));
	TestFalse(
		TEXT("A stale Unit target cannot receive an Attack modifier as Essence"),
		GameState->GrantBattlePhaseAttackToUnit(RecordedUnitId, 1));
	TestFalse(
		TEXT("A stale Unit target cannot redirect a stack play to its replacement"),
		GameState->PlayCardOnUnitByEffect(
			StackPlaySourceId,
			RecordedUnitId));
	TestFalse(
		TEXT("A recorded Unit that became Essence cannot return its replacement stack"),
		UTCG_CardMovementService::ReturnUnitStackToBottomDeckMaterialsToGraveyard(
			GameState,
			RecordedUnitId));

	int32 ReturnedMaterialCount = 99;
	TestFalse(
		TEXT("A stale Unit identity cannot return the replacement Unit to hand"),
		UTCG_CardMovementService::ReturnUnitStackToHandMaterialsToGraveyard(
			GameState,
			RecordedUnitId,
			ReturnedMaterialCount));
	TestEqual(
		TEXT("A fizzled return reports no moved Essence"),
		ReturnedMaterialCount,
		0);

	const FTCGCardInstance* Material = GameState->FindCardInstance(MaterialId);
	const FTCGCardInstance* RecordedUnit =
		GameState->FindCardInstance(RecordedUnitId);
	const FTCGCardInstance* ReplacementUnit =
		GameState->FindCardInstance(ReplacementUnitId);
	const FTCGCardInstance* GraveyardAttachSource =
		GameState->FindCardInstance(GraveyardAttachSourceId);
	const FTCGCardInstance* StackPlaySource =
		GameState->FindCardInstance(StackPlaySourceId);
	TestTrue(
		TEXT("The original Essence remains on the board"),
		Material && Material->Location == ETCGCardLocation::Board);
	TestTrue(
		TEXT("The stale target remains Essence in the same stack"),
		RecordedUnit
			&& RecordedUnit->Location == ETCGCardLocation::Board
			&& RecordedUnit->StackId == StackId
			&& RecordedUnit->StackIndex == 1);
	TestTrue(
		TEXT("The higher-chain replacement remains the active Unit"),
		ReplacementUnit
			&& ReplacementUnit->Location == ETCGCardLocation::Board
			&& ReplacementUnit->StackId == StackId
			&& ReplacementUnit->StackIndex == 2);
	TestTrue(
		TEXT("The failed attachment source remains in the graveyard"),
		GraveyardAttachSource
			&& GraveyardAttachSource->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The failed stack-play source remains in hand"),
		StackPlaySource
			&& StackPlaySource->Location == ETCGCardLocation::Hand);
	TestEqual(
		TEXT("The stale Essence receives no temporary Attack"),
		RecordedUnit ? RecordedUnit->AttackModifier : 0,
		0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFilteredGraveyardAttachDoesNotSubstituteTest,
	"TCG.ResolutionFizzle.FilteredGraveyardAttachDoesNotSubstitute",
	TCGResolutionFizzleSafetyTests::TestFlags)

bool FTCGFilteredGraveyardAttachDoesNotSubstituteTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGResolutionFizzleSafetyTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid SourceStackId = FGuid::NewGuid();
	const FGuid SourceUnitId = AddStackCard(
		*GameState,
		TEXT("AttachSourceUnit"),
		0,
		0,
		SourceStackId,
		0,
		1);
	const FGuid IllegalFirstCardId = AddLooseCard(
		*GameState,
		TEXT("IllegalFirstGraveCard"),
		ETCGCardLocation::Graveyard,
		0);
	const FGuid LegalCardId = AddLooseCard(
		*GameState,
		TEXT("AllowedGraveCard"),
		ETCGCardLocation::Graveyard,
		2);

	FTCGEffectTargetFilter Filter;
	Filter.OwnerMode = ETCGEffectTargetMode::Controller;
	Filter.RequiredLocation = ETCGCardLocation::Graveyard;
	Filter.bRequireTopCard = false;
	Filter.bRequireMinimumCost = true;
	Filter.MinimumCost = 1;
	Filter.NameContains = TEXT("Allowed");

	TestTrue(
		TEXT("The helper attaches the first card that satisfies the complete filter"),
		UTCG_CardMovementService::AttachGraveyardCardToSourceMaterial(
			GameState,
			0,
			SourceUnitId,
			Filter));

	const FTCGCardInstance* IllegalFirstCard =
		GameState->FindCardInstance(IllegalFirstCardId);
	const FTCGCardInstance* LegalCard = GameState->FindCardInstance(LegalCardId);
	const FTCGCardInstance* SourceUnit = GameState->FindCardInstance(SourceUnitId);
	TestTrue(
		TEXT("The unrelated earlier graveyard card is not substituted"),
		IllegalFirstCard
			&& IllegalFirstCard->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The matching exact card becomes Essence"),
		LegalCard
			&& LegalCard->Location == ETCGCardLocation::Board
			&& LegalCard->StackId == SourceStackId
			&& LegalCard->StackIndex == 0);
	TestTrue(
		TEXT("The source remains the active Unit above the attached card"),
		SourceUnit
			&& SourceUnit->Location == ETCGCardLocation::Board
			&& SourceUnit->StackId == SourceStackId
			&& SourceUnit->StackIndex == 1);

	FTCGEffectTargetFilter MissingFilter = Filter;
	MissingFilter.NameContains = TEXT("NoSuchCard");
	TestFalse(
		TEXT("No eligible card cleanly fizzles instead of attaching a substitute"),
		UTCG_CardMovementService::AttachGraveyardCardToSourceMaterial(
			GameState,
			0,
			SourceUnitId,
			MissingFilter));
	TestTrue(
		TEXT("The illegal graveyard card remains untouched after the fizzle"),
		IllegalFirstCard
			&& IllegalFirstCard->Location == ETCGCardLocation::Graveyard);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeclaredTargetDoesNotRetargetAtResolutionTest,
	"TCG.ResolutionFizzle.DeclaredTargetDoesNotRetargetAtResolution",
	TCGResolutionFizzleSafetyTests::TestFlags)

bool FTCGDeclaredTargetDoesNotRetargetAtResolutionTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGResolutionFizzleSafetyTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FGuid SourceStackId = FGuid::NewGuid();
	const FGuid SourceUnitId = AddStackCard(
		*GameState,
		TEXT("DeclaredTargetSource"),
		0,
		0,
		SourceStackId,
		0);
	const FGuid DeclaredTargetId = AddLooseCard(
		*GameState,
		TEXT("DeclaredGraveyardTarget"),
		ETCGCardLocation::Graveyard);
	const FGuid OtherLegalTargetId = AddLooseCard(
		*GameState,
		TEXT("OtherLegalGraveyardCard"),
		ETCGCardLocation::Graveyard);

	TestTrue(
		TEXT("The higher chain link moves the exact declared target first"),
		GameState->MoveCardToLocation(
			DeclaredTargetId,
			ETCGCardLocation::Banish,
			ETCGCardMoveReason::CardEffect));

	FTCGEffectChainEntry ChainEntry;
	ChainEntry.SourceCardInstanceId = SourceUnitId;
	ChainEntry.TargetCardInstanceId = SourceUnitId;
	ChainEntry.SourceCardDefinitionId = TEXT("DeclaredTargetSource");
	ChainEntry.ControllerPlayerIndex = 0;
	ChainEntry.DeclaredTargetsByStep.FindOrAdd(0).Add(DeclaredTargetId);
	// Deliberately seed the legacy compatibility cache with another legal card.
	// A step bound to the formal declaration must never fall back to it.
	ChainEntry.SelectedTargetCardInstanceIds.Add(OtherLegalTargetId);

	FTCGEffectStep MoveStep;
	MoveStep.StepType = ETCGEffectStepType::MoveSelectedTargetsToHand;
	MoveStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	MoveStep.Timing = ETCGEffectStepTiming::Resolution;
	MoveStep.SelectedTargetStepIndex = 0;
	MoveStep.Value = 1;
	MoveStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	MoveStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	MoveStep.TargetFilter.bRequireTopCard = false;

	TestFalse(
		TEXT("The lower chain link fizzles when its exact target changed location"),
		GameState->ResolveEffectStep(
			ChainEntry,
			MoveStep,
			true,
			1));
	TestFalse(
		TEXT("A stale exact target never opens a replacement prompt"),
		GameState->HasAnyPendingEffectChoice());

	const FTCGCardInstance* DeclaredTarget =
		GameState->FindCardInstance(DeclaredTargetId);
	const FTCGCardInstance* OtherLegalTarget =
		GameState->FindCardInstance(OtherLegalTargetId);
	TestTrue(
		TEXT("The moved exact target stays at the higher link's destination"),
		DeclaredTarget
			&& DeclaredTarget->Location == ETCGCardLocation::Banish);
	TestTrue(
		TEXT("The lower link does not retarget another legal card"),
		OtherLegalTarget
			&& OtherLegalTarget->Location == ETCGCardLocation::Graveyard);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
