#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGUnitPlayedResponseTests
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

	UTCG_CardDefinition* MakeCostZeroFieldWatcherDefinition(
		UObject* Outer,
		const FName CardDefinitionId,
		const FName EffectId)
	{
		UTCG_CardDefinition* WatcherDefinition =
			NewObject<UTCG_CardDefinition>(Outer);
		WatcherDefinition->CardDefinitionId = CardDefinitionId;
		WatcherDefinition->Element = ETCGCardElement::Fire;
		WatcherDefinition->Cost = 0;
		WatcherDefinition->BaseAttack = 1;

		FTCGCardEffectRef ResponseEffect;
		ResponseEffect.Trigger = ETCGEffectTrigger::OnYourUnitPlayed;
		ResponseEffect.EffectId = EffectId;
		ResponseEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		ResponseEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
		ResponseEffect.TriggerFilter.bRequireTopCard = true;
		// Deliberately leave the per-asset exclusion disabled: the engine-level
		// witness contract must still prevent the arriving Unit from seeing itself.
		ResponseEffect.TriggerFilter.bExcludeSourceCard = false;
		ResponseEffect.TriggerFilter.bRequireMinimumCost = true;
		ResponseEffect.TriggerFilter.MinimumCost = 0;
		ResponseEffect.TriggerFilter.bRequireMaximumCost = true;
		ResponseEffect.TriggerFilter.MaximumCost = 0;
		ResponseEffect.bUseSourceFilter = true;
		ResponseEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		ResponseEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Board;
		ResponseEffect.SourceFilter.bRequireTopCard = true;

		FTCGEffectStep BoostStep;
		BoostStep.StepType = ETCGEffectStepType::ModifyAttack;
		BoostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		BoostStep.Timing = ETCGEffectStepTiming::Resolution;
		BoostStep.Value = 1;
		ResponseEffect.Steps.Add(BoostStep);
		WatcherDefinition->Effects.Add(ResponseEffect);
		return WatcherDefinition;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGEffectPlayToEmptyZoneQueuesYourUnitPlayedWatcherTest,
	"TCG.Effects.UnitPlayed.EffectPlayToEmptyZoneQueuesControllerWatcher",
	TCGUnitPlayedResponseTests::TestFlags)

bool FTCGEffectPlayToEmptyZoneQueuesYourUnitPlayedWatcherTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGUnitPlayedResponseTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* WatcherDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	WatcherDefinition->CardDefinitionId = TEXT("UnitPlayedWatcher");
	WatcherDefinition->Element = ETCGCardElement::Fire;
	WatcherDefinition->Cost = 0;
	WatcherDefinition->BaseAttack = 1;

	FTCGCardEffectRef ResponseEffect;
	ResponseEffect.Trigger = ETCGEffectTrigger::OnYourUnitPlayed;
	ResponseEffect.EffectId = TEXT("UnitPlayedWatcher_Response");
	ResponseEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	ResponseEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
	ResponseEffect.TriggerFilter.bRequireElement = true;
	ResponseEffect.TriggerFilter.RequiredElement = ETCGCardElement::Fire;
	ResponseEffect.TriggerFilter.bRequireMinimumCost = true;
	ResponseEffect.TriggerFilter.MinimumCost = 0;
	ResponseEffect.TriggerFilter.bRequireMaximumCost = true;
	ResponseEffect.TriggerFilter.MaximumCost = 0;
	ResponseEffect.bUseSourceFilter = true;
	ResponseEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	ResponseEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Board;

	FTCGEffectStep BoostStep;
	BoostStep.StepType = ETCGEffectStepType::ModifyAttack;
	BoostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	BoostStep.Timing = ETCGEffectStepTiming::Resolution;
	BoostStep.Value = 1;
	ResponseEffect.Steps.Add(BoostStep);
	WatcherDefinition->Effects.Add(ResponseEffect);

	UTCG_CardDefinition* PlayedDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	PlayedDefinition->CardDefinitionId = TEXT("EffectPlayedCostZeroFire");
	PlayedDefinition->Element = ETCGCardElement::Fire;
	PlayedDefinition->Cost = 0;
	PlayedDefinition->BaseAttack = 1;

	GameState->DebugCardDefinitions.Add(WatcherDefinition);
	GameState->DebugCardDefinitions.Add(PlayedDefinition);

	FTCGCardInstance* Watcher = GameState->AddCardInstanceFromDefinition(
		WatcherDefinition,
		0,
		ETCGCardLocation::Board);
	FTCGCardInstance* PlayedCard = GameState->AddCardInstanceFromDefinition(
		PlayedDefinition,
		0,
		ETCGCardLocation::Graveyard);
	if (!Watcher || !PlayedCard)
	{
		AddError(TEXT("Unable to create the watcher and played-card instances."));
		return false;
	}

	Watcher->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Watcher->StackId = FGuid::NewGuid();
	Watcher->StackIndex = 0;
	const FGuid WatcherId = Watcher->CardInstanceId;
	const FGuid PlayedCardId = PlayedCard->CardInstanceId;

	TestTrue(
		TEXT("The Cost 0 Fire card can be played to an empty zone by effect"),
		GameState->PlaySourceCardToEmptyZone(
			PlayedCardId,
			ATCG_GameState::GetFieldZoneId(0, 1)));
	TestEqual(
		TEXT("The controller's OnYourUnitPlayed watcher resolves after the effect play"),
		GameState->GetFinalAttack(WatcherId),
		2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGNewlyPlayedWatcherDoesNotWitnessItselfTest,
	"TCG.Effects.UnitPlayed.NewlyPlayedWatcherDoesNotWitnessItself",
	TCGUnitPlayedResponseTests::TestFlags)

bool FTCGNewlyPlayedWatcherDoesNotWitnessItselfTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGUnitPlayedResponseTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* WatcherDefinition =
		MakeCostZeroFieldWatcherDefinition(
			GameState,
			TEXT("SelfExcludingCostZeroWatcher"),
			TEXT("SelfExcludingCostZeroWatcher_Response"));
	GameState->DebugCardDefinitions.Add(WatcherDefinition);

	FTCGCardInstance* Watcher = GameState->AddCardInstanceFromDefinition(
		WatcherDefinition,
		0,
		ETCGCardLocation::Hand);
	if (!Watcher)
	{
		AddError(TEXT("Unable to create the newly played watcher instance."));
		return false;
	}
	const FGuid WatcherId = Watcher->CardInstanceId;

	TestTrue(
		TEXT("The Cost 0 watcher can be played from hand"),
		GameState->PlayCardToZone(
			WatcherId,
			ATCG_GameState::GetFieldZoneId(0, 0)));
	TestEqual(
		TEXT("A newly played watcher does not witness its own play event"),
		GameState->GetFinalAttack(WatcherId),
		1);
	TestFalse(
		TEXT("Self-exclusion leaves no response-effect choice pending"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGExistingWatcherWitnessesAnotherCostZeroUnitTest,
	"TCG.Effects.UnitPlayed.ExistingWatcherWitnessesAnotherCostZeroUnit",
	TCGUnitPlayedResponseTests::TestFlags)

bool FTCGExistingWatcherWitnessesAnotherCostZeroUnitTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGUnitPlayedResponseTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* WatcherDefinition =
		MakeCostZeroFieldWatcherDefinition(
			GameState,
			TEXT("ExistingCostZeroWatcher"),
			TEXT("ExistingCostZeroWatcher_Response"));
	UTCG_CardDefinition* PlayedDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	PlayedDefinition->CardDefinitionId = TEXT("OtherPlayedCostZeroUnit");
	PlayedDefinition->Element = ETCGCardElement::Fire;
	PlayedDefinition->Cost = 0;
	PlayedDefinition->BaseAttack = 1;
	GameState->DebugCardDefinitions.Add(WatcherDefinition);
	GameState->DebugCardDefinitions.Add(PlayedDefinition);

	FTCGCardInstance* Watcher = GameState->AddCardInstanceFromDefinition(
		WatcherDefinition,
		0,
		ETCGCardLocation::Board);
	FTCGCardInstance* PlayedCard = GameState->AddCardInstanceFromDefinition(
		PlayedDefinition,
		0,
		ETCGCardLocation::Hand);
	if (!Watcher || !PlayedCard)
	{
		AddError(TEXT("Unable to create the existing watcher regression instances."));
		return false;
	}

	Watcher->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Watcher->StackId = FGuid::NewGuid();
	Watcher->StackIndex = 0;
	const FGuid WatcherId = Watcher->CardInstanceId;
	const FGuid PlayedCardId = PlayedCard->CardInstanceId;

	TestTrue(
		TEXT("The other Cost 0 Unit can be played beside the watcher"),
		GameState->PlayCardToZone(
			PlayedCardId,
			ATCG_GameState::GetFieldZoneId(0, 1)));
	TestEqual(
		TEXT("A watcher already on the field witnesses another Cost 0 Unit"),
		GameState->GetFinalAttack(WatcherId),
		2);
	const FTCGCardInstance* PlayedCardAfterPlay =
		GameState->FindCardInstance(PlayedCardId);
	TestTrue(
		TEXT("The witnessed Unit remains on the field after the response"),
		PlayedCardAfterPlay
			&& PlayedCardAfterPlay->Location == ETCGCardLocation::Board);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGalecallBurnsAndHealsOnEnemyUnitPlayedTest,
	"TCG.Effects.UnitPlayed.GalecallBurnsPlayedEnemyAndHealsSelf",
	TCGUnitPlayedResponseTests::TestFlags)

bool FTCGGalecallBurnsAndHealsOnEnemyUnitPlayedTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGUnitPlayedResponseTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* GalecallDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	GalecallDefinition->CardDefinitionId = TEXT("GalecallArchivist");
	GalecallDefinition->DisplayName = FText::FromString(TEXT("Galecall Archivist"));
	GalecallDefinition->Element = ETCGCardElement::Fire;
	GalecallDefinition->Cost = 3;
	GalecallDefinition->BaseAttack = 3;
	GalecallDefinition->BaseDefense = 7;

	FTCGCardEffectRef EnemyPlayEffect;
	EnemyPlayEffect.Trigger = ETCGEffectTrigger::OnOpponentUnitPlayed;
	EnemyPlayEffect.EffectId = TEXT("GalecallArchivist_SearingReception");
	EnemyPlayEffect.bDisplayAsPassive = true;
	EnemyPlayEffect.bUseSourceFilter = true;
	EnemyPlayEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	EnemyPlayEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Board;
	EnemyPlayEffect.SourceFilter.bRequireTopCard = true;
	EnemyPlayEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	EnemyPlayEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
	EnemyPlayEffect.TriggerFilter.bRequireTopCard = true;

	FTCGEffectStep BurnPlayedEnemy;
	BurnPlayedEnemy.StepType = ETCGEffectStepType::ApplyBurn;
	BurnPlayedEnemy.TargetMode = ETCGEffectTargetMode::TriggerTarget;
	BurnPlayedEnemy.Value = 2;
	BurnPlayedEnemy.BurnDamagePerTick = 1;
	EnemyPlayEffect.Steps.Add(BurnPlayedEnemy);

	FTCGEffectStep HealGalecall;
	HealGalecall.StepType = ETCGEffectStepType::HealDefense;
	HealGalecall.TargetMode = ETCGEffectTargetMode::SourceCard;
	HealGalecall.Value = 1;
	EnemyPlayEffect.Steps.Add(HealGalecall);
	GalecallDefinition->Effects.Add(EnemyPlayEffect);

	UTCG_CardDefinition* EnemyDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	EnemyDefinition->CardDefinitionId = TEXT("EnemyCostZeroUnit");
	EnemyDefinition->Element = ETCGCardElement::Water;
	EnemyDefinition->Cost = 0;
	EnemyDefinition->BaseAttack = 1;
	EnemyDefinition->BaseDefense = 5;
	GameState->DebugCardDefinitions.Add(GalecallDefinition);
	GameState->DebugCardDefinitions.Add(EnemyDefinition);

	FTCGCardInstance* Galecall = GameState->AddCardInstanceFromDefinition(
		GalecallDefinition,
		0,
		ETCGCardLocation::Board);
	if (!Galecall)
	{
		AddError(TEXT("Unable to create the Galecall fixture card."));
		return false;
	}
	const FGuid GalecallId = Galecall->CardInstanceId;
	FTCGCardInstance* Enemy = GameState->AddCardInstanceFromDefinition(
		EnemyDefinition,
		1,
		ETCGCardLocation::Hand);
	if (!Enemy)
	{
		AddError(TEXT("Unable to create the enemy fixture card."));
		return false;
	}

	const FGuid EnemyId = Enemy->CardInstanceId;
	Galecall = GameState->FindCardInstance(GalecallId);
	Galecall->ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Galecall->StackId = FGuid::NewGuid();
	Galecall->StackIndex = 0;
	Galecall->CurrentDefense = 5;

	TestTrue(
		TEXT("The enemy Unit can be played while Galecall is active"),
		GameState->PlayCardToZone(
			EnemyId,
			ATCG_GameState::GetFieldZoneId(1, 0)));

	const FTCGCardInstance* EnemyAfterPlay =
		GameState->FindCardInstance(EnemyId);
	const FTCGCardInstance* GalecallAfterPlay =
		GameState->FindCardInstance(GalecallId);
	TestTrue(
		TEXT("Galecall applies one two-turn Burn to the newly played enemy"),
		EnemyAfterPlay
			&& EnemyAfterPlay->BurnStacks.Num() == 1
			&& EnemyAfterPlay->BurnStacks[0].RemainingTurns == 2
			&& EnemyAfterPlay->BurnStacks[0].DamagePerTick == 1);
	TestTrue(
		TEXT("Galecall heals itself for one when the enemy Unit is played"),
		GalecallAfterPlay && GalecallAfterPlay->CurrentDefense == 6);
	TestFalse(
		TEXT("The automatic Galecall passive opens no target choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGGalecallEssenceGrantsNeitherPassiveTest,
	"TCG.Effects.UnitPlayed.GalecallEssenceGrantsNeitherPassive",
	TCGUnitPlayedResponseTests::TestFlags)

bool FTCGGalecallEssenceGrantsNeitherPassiveTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGUnitPlayedResponseTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* GalecallDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	GalecallDefinition->CardDefinitionId = TEXT("GalecallArchivist");
	GalecallDefinition->Element = ETCGCardElement::Fire;
	GalecallDefinition->Cost = 3;
	GalecallDefinition->BaseAttack = 3;
	GalecallDefinition->BaseDefense = 7;

	FTCGCardEffectRef EnemyPlayEffect;
	EnemyPlayEffect.Trigger = ETCGEffectTrigger::OnOpponentUnitPlayed;
	EnemyPlayEffect.EffectId = TEXT("GalecallArchivist_SearingReception");
	EnemyPlayEffect.bDisplayAsPassive = true;
	EnemyPlayEffect.bUseSourceFilter = true;
	EnemyPlayEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	EnemyPlayEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Board;
	EnemyPlayEffect.SourceFilter.bRequireTopCard = true;
	EnemyPlayEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	EnemyPlayEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::Board;
	EnemyPlayEffect.TriggerFilter.bRequireTopCard = true;
	FTCGEffectStep BurnPlayedEnemy;
	BurnPlayedEnemy.StepType = ETCGEffectStepType::ApplyBurn;
	BurnPlayedEnemy.TargetMode = ETCGEffectTargetMode::TriggerTarget;
	BurnPlayedEnemy.Value = 2;
	BurnPlayedEnemy.BurnDamagePerTick = 1;
	EnemyPlayEffect.Steps.Add(BurnPlayedEnemy);
	FTCGEffectStep HealGalecall;
	HealGalecall.StepType = ETCGEffectStepType::HealDefense;
	HealGalecall.TargetMode = ETCGEffectTargetMode::SourceCard;
	HealGalecall.Value = 1;
	EnemyPlayEffect.Steps.Add(HealGalecall);
	GalecallDefinition->Effects.Add(EnemyPlayEffect);

	FTCGCardEffectRef BurnMastery;
	BurnMastery.EffectId = TEXT("GalecallArchivist_BurnMastery");
	BurnMastery.bDisplayAsPassive = true;
	FTCGEffectStep BurnReplacement;
	BurnReplacement.StepType = ETCGEffectStepType::BurnDealsTwoDamage;
	BurnReplacement.TargetMode = ETCGEffectTargetMode::SourceCard;
	BurnReplacement.Value = 2;
	BurnMastery.Steps.Add(BurnReplacement);
	GalecallDefinition->Effects.Add(BurnMastery);

	UTCG_CardDefinition* TopDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	TopDefinition->CardDefinitionId = TEXT("PlainTopOverGalecall");
	TopDefinition->Element = ETCGCardElement::Fire;
	TopDefinition->Cost = 4;
	TopDefinition->BaseAttack = 4;
	TopDefinition->BaseDefense = 5;
	UTCG_CardDefinition* EnemyDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	EnemyDefinition->CardDefinitionId = TEXT("EnemyPlayedAgainstGalecallEssence");
	EnemyDefinition->Element = ETCGCardElement::Water;
	EnemyDefinition->Cost = 0;
	EnemyDefinition->BaseAttack = 1;
	EnemyDefinition->BaseDefense = 5;
	GameState->DebugCardDefinitions.Add(GalecallDefinition);
	GameState->DebugCardDefinitions.Add(TopDefinition);
	GameState->DebugCardDefinitions.Add(EnemyDefinition);

	FTCGCardInstance* Galecall = GameState->AddCardInstanceFromDefinition(
		GalecallDefinition, 0, ETCGCardLocation::Board);
	if (!Galecall)
	{
		AddError(TEXT("Unable to create the Galecall Essence fixture card."));
		return false;
	}
	const FGuid GalecallId = Galecall->CardInstanceId;
	FTCGCardInstance* Top = GameState->AddCardInstanceFromDefinition(
		TopDefinition, 0, ETCGCardLocation::Board);
	if (!Top)
	{
		AddError(TEXT("Unable to create the active top fixture card."));
		return false;
	}
	const FGuid TopId = Top->CardInstanceId;
	FTCGCardInstance* Enemy = GameState->AddCardInstanceFromDefinition(
		EnemyDefinition, 1, ETCGCardLocation::Hand);
	if (!Enemy)
	{
		AddError(TEXT("Unable to create the enemy fixture card."));
		return false;
	}
	const FGuid EnemyId = Enemy->CardInstanceId;

	const FGuid AlliedStackId = FGuid::NewGuid();
	const FName AlliedZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Galecall = GameState->FindCardInstance(GalecallId);
	Top = GameState->FindCardInstance(TopId);
	Galecall->ZoneId = AlliedZoneId;
	Galecall->StackId = AlliedStackId;
	Galecall->StackIndex = 0;
	Top->ZoneId = AlliedZoneId;
	Top->StackId = AlliedStackId;
	Top->StackIndex = 1;

	TestEqual(
		TEXT("Galecall as Essence does not replace its controller's Burn damage"),
		GameState->ResolveBurnDamagePerTickForController(0, 1),
		1);
	TestTrue(
		TEXT("An enemy Unit can be played while Galecall is only Essence"),
		GameState->PlayCardToZone(
			EnemyId,
			ATCG_GameState::GetFieldZoneId(1, 0)));
	const FTCGCardInstance* EnemyAfterPlay =
		GameState->FindCardInstance(EnemyId);
	TestTrue(
		TEXT("Galecall as Essence does not Burn the newly played enemy"),
		EnemyAfterPlay && EnemyAfterPlay->BurnStacks.IsEmpty());
	TestFalse(
		TEXT("The inactive Galecall opens no response or target choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
