#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"
#include "UObject/UObjectGlobals.h"

namespace TCGRequestedCardTests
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

	UTCG_CardDefinition* AddSyntheticUnitDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const ETCGCardElement Element)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = Element;
		Definition->CardKind = ETCGCardKind::Unit;
		Definition->Cost = 1;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = 2;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddDefinitionCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const int32 OwnerPlayerIndex)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		return Card ? Card->CardInstanceId : FGuid();
	}

	bool StageBoardTop(
		ATCG_GameState& GameState,
		const FGuid& CardInstanceId,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance* Card = GameState.FindCardInstance(CardInstanceId);
		if (!Card)
		{
			return false;
		}

		Card->OwnerPlayerIndex = OwnerPlayerIndex;
		Card->Location = ETCGCardLocation::Board;
		Card->LocationIndex = 0;
		Card->ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card->StackId = FGuid::NewGuid();
		Card->StackIndex = 0;
		Card->CurrentDefense = Card->BaseDefense;
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGloamtitheSupplicantOnPlayTest,
	"TCG.RequestedCards.GloamtitheSupplicant.OnPlayDestroysAlliedDarkAndGainsTwoAether",
	TCGRequestedCardTests::TestFlags)

bool FTCGGloamtitheSupplicantOnPlayTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGRequestedCardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* GloamtitheDefinition =
		LoadObject<UTCG_CardDefinition>(
			nullptr,
			TEXT("/Game/Data/Requested/DA_GloamtitheSupplicant.DA_GloamtitheSupplicant"));
	if (!GloamtitheDefinition || GloamtitheDefinition->Effects.Num() != 1)
	{
		AddError(TEXT("Gloamtithe Supplicant must load with exactly one authored effect."));
		return false;
	}
	GameState->DebugCardDefinitions.AddUnique(GloamtitheDefinition);

	UTCG_CardDefinition* AlliedDarkDefinition = AddSyntheticUnitDefinition(
		*GameState,
		TEXT("SyntheticAlliedDarkUnit"),
		ETCGCardElement::Dark);
	UTCG_CardDefinition* AlliedWaterDefinition = AddSyntheticUnitDefinition(
		*GameState,
		TEXT("SyntheticAlliedWaterUnit"),
		ETCGCardElement::Water);
	UTCG_CardDefinition* EnemyDarkDefinition = AddSyntheticUnitDefinition(
		*GameState,
		TEXT("SyntheticEnemyDarkUnit"),
		ETCGCardElement::Dark);

	const FGuid SourceId = AddDefinitionCard(
		*GameState,
		*GloamtitheDefinition,
		0);
	const FGuid AlliedDarkId = AddDefinitionCard(
		*GameState,
		*AlliedDarkDefinition,
		0);
	const FGuid AlliedWaterId = AddDefinitionCard(
		*GameState,
		*AlliedWaterDefinition,
		0);
	const FGuid EnemyDarkId = AddDefinitionCard(
		*GameState,
		*EnemyDarkDefinition,
		1);
	if (!SourceId.IsValid()
		|| !AlliedDarkId.IsValid()
		|| !AlliedWaterId.IsValid()
		|| !EnemyDarkId.IsValid()
		|| !StageBoardTop(*GameState, SourceId, 0, 0)
		|| !StageBoardTop(*GameState, AlliedDarkId, 0, 1)
		|| !StageBoardTop(*GameState, AlliedWaterId, 0, 2)
		|| !StageBoardTop(*GameState, EnemyDarkId, 1, 0))
	{
		AddError(TEXT("Unable to stage the Gloamtithe Supplicant fixture."));
		return false;
	}

	GameState->RefreshAetherForPlacementTurn(0);
	const int32 AetherBefore = GameState->GetCurrentAether(0);
	TArray<FTCGEffectChainEntry> OnPlayChain;
	TestEqual(
		TEXT("Gloamtithe Supplicant contributes one On Play effect"),
		GameState->BuildStackOnPlayEffectChain(SourceId, OnPlayChain),
		1);
	GameState->ResolveEffectChain(OnPlayChain);

	TestTrue(
		TEXT("The effect asks the controller to choose between allied Dark Units"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestEqual(
		TEXT("Exactly the source and the other allied Dark Unit are legal"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Num(),
		2);
	TestTrue(
		TEXT("The other allied Dark Unit is eligible"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			AlliedDarkId));
	TestTrue(
		TEXT("The source is also an allied Dark Unit and may target itself"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			SourceId));
	TestFalse(
		TEXT("An allied non-Dark Unit is ineligible"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			AlliedWaterId));
	TestFalse(
		TEXT("An enemy Dark Unit is ineligible"),
		GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
			EnemyDarkId));
	if (!GameState->PendingEffectTargetChoice.bIsPending)
	{
		return false;
	}

	TestTrue(
		TEXT("Choosing the allied Dark Unit completes the effect"),
		GameState->SubmitPendingEffectTargetChoice(0, AlliedDarkId));
	const FTCGCardInstance* SourceAfter =
		GameState->FindCardInstance(SourceId);
	const FTCGCardInstance* AlliedDarkAfter =
		GameState->FindCardInstance(AlliedDarkId);
	TestTrue(
		TEXT("The chosen allied Dark Unit is destroyed"),
		AlliedDarkAfter
			&& AlliedDarkAfter->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("Gloamtithe Supplicant remains on the Board"),
		SourceAfter && SourceAfter->Location == ETCGCardLocation::Board);
	TestEqual(
		TEXT("The controller gains exactly 2 Aether after the destruction"),
		GameState->GetCurrentAether(0),
		AetherBefore + 2);
	TestFalse(
		TEXT("The completed effect leaves no pending choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGRequestedOnDeathSourceLocationTest,
	"TCG.RequestedCards.Authoring.OnDeathSourcesActivateFromGraveyard",
	TCGRequestedCardTests::TestFlags)

bool FTCGRequestedOnDeathSourceLocationTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	struct FExpectedOnDeathCard
	{
		const TCHAR* AssetPath;
		const TCHAR* DefinitionName;
	};
	const FExpectedOnDeathCard ExpectedCards[] =
	{
		{
			TEXT("/Game/Data/Requested/DA_GravelineSpite.DA_GravelineSpite"),
			TEXT("Graveline Spite")
		},
		{
			TEXT("/Game/Data/Requested/DA_CurseboundReaper.DA_CurseboundReaper"),
			TEXT("Cursebound Reaper")
		},
		{
			TEXT("/Game/Data/Requested/DA_SepulcherDevourer.DA_SepulcherDevourer"),
			TEXT("Sepulcher Devourer")
		},
	};

	for (const FExpectedOnDeathCard& Expected : ExpectedCards)
	{
		const UTCG_CardDefinition* Definition =
			LoadObject<UTCG_CardDefinition>(nullptr, Expected.AssetPath);
		TestNotNull(
			*FString::Printf(TEXT("%s asset loads"), Expected.DefinitionName),
			Definition);
		if (!Definition)
		{
			continue;
		}

		const FTCGCardEffectRef* OnDeathEffect =
			Definition->Effects.FindByPredicate([](const FTCGCardEffectRef& Effect)
			{
				return Effect.Trigger == ETCGEffectTrigger::OnDestroyed;
			});
		TestNotNull(
			*FString::Printf(TEXT("%s has an On Death effect"), Expected.DefinitionName),
			OnDeathEffect);
		if (!OnDeathEffect)
		{
			continue;
		}

		TestTrue(
			*FString::Printf(TEXT("%s declares a source filter"), Expected.DefinitionName),
			OnDeathEffect->bUseSourceFilter);
		TestEqual(
			*FString::Printf(
				TEXT("%s activates after its source reaches the graveyard"),
				Expected.DefinitionName),
			OnDeathEffect->SourceFilter.RequiredLocation,
			ETCGCardLocation::Graveyard);
		TestFalse(
			*FString::Printf(
				TEXT("%s does not require graveyard cards to be field-stack tops"),
				Expected.DefinitionName),
			OnDeathEffect->SourceFilter.bRequireTopCard);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGSepulcherDevourerBattleOnDeathTest,
	"TCG.RequestedCards.SepulcherDevourer.BattleDeathOpensReviveChoice",
	TCGRequestedCardTests::TestFlags)

bool FTCGSepulcherDevourerBattleOnDeathTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGRequestedCardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* SepulcherDefinition =
		LoadObject<UTCG_CardDefinition>(
			nullptr,
			TEXT("/Game/Data/Requested/DA_SepulcherDevourer.DA_SepulcherDevourer"));
	if (!SepulcherDefinition || SepulcherDefinition->Effects.Num() != 1)
	{
		AddError(TEXT("Sepulcher Devourer must load with its authored On Death effect."));
		return false;
	}
	GameState->DebugCardDefinitions.AddUnique(SepulcherDefinition);

	UTCG_CardDefinition* AttackerDefinition = AddSyntheticUnitDefinition(
		*GameState,
		TEXT("SyntheticSepulcherAttacker"),
		ETCGCardElement::Fire);
	AttackerDefinition->BaseAttack = 6;
	AttackerDefinition->BaseDefense = 8;
	UTCG_CardDefinition* ReviveDefinition = AddSyntheticUnitDefinition(
		*GameState,
		TEXT("SyntheticSepulcherReviveTarget"),
		ETCGCardElement::Dark);
	ReviveDefinition->Cost = 3;

	const FGuid AttackerId = AddDefinitionCard(
		*GameState,
		*AttackerDefinition,
		0);
	const FGuid SepulcherId = AddDefinitionCard(
		*GameState,
		*SepulcherDefinition,
		1);
	FTCGCardInstance* CreatedReviveTarget =
		GameState->AddCardInstanceFromDefinition(
			ReviveDefinition,
			1,
			ETCGCardLocation::Graveyard);
	const FGuid ReviveTargetId = CreatedReviveTarget
		? CreatedReviveTarget->CardInstanceId
		: FGuid();
	if (!AttackerId.IsValid()
		|| !SepulcherId.IsValid()
		|| !ReviveTargetId.IsValid()
		|| !StageBoardTop(*GameState, AttackerId, 0, 0)
		|| !StageBoardTop(*GameState, SepulcherId, 1, 0))
	{
		AddError(TEXT("Unable to stage the Sepulcher Devourer battle fixture."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("The lethal battle resolves"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));
	const FTCGCardInstance* SepulcherAfter =
		GameState->FindCardInstance(SepulcherId);
	TestTrue(
		TEXT("Sepulcher Devourer reaches the graveyard"),
		SepulcherAfter
			&& SepulcherAfter->Location == ETCGCardLocation::Graveyard);
	const FTCGPendingOptionalEffectChoice& OptionalChoice =
		GameState->PendingOptionalEffectChoice;
	TestTrue(
		TEXT("Its On Death effect opens an optional activation for its controller"),
		OptionalChoice.bIsPending);
	TestFalse(
		TEXT("A single On Death effect uses the ordinary confirmation prompt"),
		OptionalChoice.bOrderingMultipleEffects);
	TestEqual(
		TEXT("The destroyed Unit's controller receives the prompt"),
		OptionalChoice.PlayerIndex,
		1);
	TestEqual(
		TEXT("The prompt belongs to Sepulcher Devourer"),
		OptionalChoice.SourceCardInstanceId,
		SepulcherId);
	TestEqual(
		TEXT("The prompt identifies Final Feast"),
		OptionalChoice.EffectId,
		SepulcherDefinition->Effects[0].EffectId);
	if (!OptionalChoice.bIsPending)
	{
		return false;
	}

	TestTrue(
		TEXT("The controller can accept Final Feast"),
		GameState->SubmitPendingOptionalEffectChoice(1, true));
	TestTrue(
		TEXT("Final Feast opens its graveyard play choice"),
		GameState->PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending);
	TestTrue(
		TEXT("The Cost 3 Unit is eligible to be revived"),
		GameState->PendingPlayGraveyardCardToEmptyZoneChoice
			.EligibleCardInstanceIds.Contains(ReviveTargetId));
	const FName ReviveZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
	TestTrue(
		TEXT("The controller can play the chosen Unit from the graveyard"),
		GameState->SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
			1,
			ReviveTargetId,
			ReviveZoneId));
	const FTCGCardInstance* ReviveTargetAfter =
		GameState->FindCardInstance(ReviveTargetId);
	TestNotNull(
		TEXT("The legal Cost 3 revive target still exists"),
		ReviveTargetAfter);
	if (!ReviveTargetAfter)
	{
		return false;
	}
	TestTrue(
		TEXT("The selected Cost 3 Unit is revived to its controller's field"),
		ReviveTargetAfter->Location == ETCGCardLocation::Board
			&& ReviveTargetAfter->ZoneId == ReviveZoneId
			&& ReviveTargetAfter->OwnerPlayerIndex == 1);
	TestFalse(
		TEXT("Resolving Final Feast leaves no pending effect choice"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
