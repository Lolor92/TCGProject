#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"
#include "UObject/UObjectGlobals.h"

namespace TCGNewCatalogMechanicsTests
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

	FTCGCardEffectRef MakePassiveMarker(
		const TCHAR* EffectId,
		const ETCGEffectStepType StepType,
		const int32 Value = 0,
		const int32 BurnDamagePerTick = 1)
	{
		FTCGEffectStep Step;
		Step.StepType = StepType;
		Step.TargetMode = ETCGEffectTargetMode::SourceCard;
		Step.Value = Value;
		Step.BurnDamagePerTick = BurnDamagePerTick;

		FTCGCardEffectRef Effect;
		Effect.Trigger = ETCGEffectTrigger::None;
		Effect.EffectId = FName(EffectId);
		Effect.Steps.Add(Step);
		return Effect;
	}

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const TArray<FTCGCardEffectRef>& Effects = {},
		const int32 Defense = 5)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->Element = ETCGCardElement::Fire;
		Definition->Cost = 1;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = Defense;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddDefinitionCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const int32 OwnerPlayerIndex,
		const ETCGCardLocation Location = ETCGCardLocation::Board)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			OwnerPlayerIndex,
			Location);
		return Card ? Card->CardInstanceId : FGuid();
	}

	bool StageStack(
		ATCG_GameState& GameState,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex,
		const TArray<FGuid>& OrderedBottomToTopCardIds)
	{
		if (OrderedBottomToTopCardIds.IsEmpty())
		{
			return false;
		}

		const FGuid StackId = FGuid::NewGuid();
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		for (int32 StackIndex = 0;
			StackIndex < OrderedBottomToTopCardIds.Num();
			++StackIndex)
		{
			FTCGCardInstance* Card =
				GameState.FindCardInstance(OrderedBottomToTopCardIds[StackIndex]);
			if (!Card)
			{
				return false;
			}
			Card->OwnerPlayerIndex = OwnerPlayerIndex;
			Card->Location = ETCGCardLocation::Board;
			Card->LocationIndex = StackIndex;
			Card->ZoneId = ZoneId;
			Card->StackId = StackId;
			Card->StackIndex = StackIndex;
			Card->CurrentDefense = Card->BaseDefense;
		}
		return true;
	}

	FTCGEffectChainEntry MakeDamageContext(
		const ATCG_GameState& GameState,
		const FGuid& SourceCardInstanceId,
		const FGuid& TargetCardInstanceId)
	{
		const FTCGCardInstance* Source =
			GameState.FindCardInstance(SourceCardInstanceId);
		const FTCGCardInstance* Target =
			GameState.FindCardInstance(TargetCardInstanceId);

		FTCGEffectChainEntry Entry;
		Entry.SourceCardInstanceId = SourceCardInstanceId;
		Entry.SourceCardDefinitionId = Source
			? Source->CardDefinitionId
			: NAME_None;
		Entry.SourceLocationAtActivation = Source
			? Source->Location
			: ETCGCardLocation::None;
		Entry.SourceZoneIdAtActivation = Source ? Source->ZoneId : NAME_None;
		Entry.TargetCardInstanceId = TargetCardInstanceId;
		Entry.TargetZoneIdAtActivation = Target ? Target->ZoneId : NAME_None;
		Entry.ControllerPlayerIndex = Source
			? Source->OwnerPlayerIndex
			: INDEX_NONE;
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		return Entry;
	}

	UTCG_CardDefinition* LoadCatalogDefinition(
		FAutomationTestBase& Test,
		const TCHAR* AssetPath)
	{
		UTCG_CardDefinition* Definition = LoadObject<UTCG_CardDefinition>(
			nullptr,
			AssetPath);
		if (!Definition)
		{
			Test.AddError(*FString::Printf(
				TEXT("Unable to load catalog card definition %s."),
				AssetPath));
		}
		return Definition;
	}

	FTCGEffectChainEntry MakeAcceptedHandEffectEntry(
		const ATCG_GameState& GameState,
		const FGuid& SourceCardInstanceId,
		const FTCGCardEffectRef& EffectRef)
	{
		const FTCGCardInstance* Source =
			GameState.FindCardInstance(SourceCardInstanceId);

		FTCGEffectChainEntry Entry;
		Entry.ChainIndex = 1;
		Entry.ActivationId = FGuid::NewGuid();
		Entry.SourceCardInstanceId = SourceCardInstanceId;
		Entry.SourceLocationAtActivation = Source
			? Source->Location
			: ETCGCardLocation::None;
		Entry.SourceZoneIdAtActivation = Source ? Source->ZoneId : NAME_None;
		Entry.TargetCardInstanceId = SourceCardInstanceId;
		Entry.TargetZoneIdAtActivation = Source ? Source->ZoneId : NAME_None;
		Entry.SourceCardDefinitionId = Source
			? Source->CardDefinitionId
			: NAME_None;
		Entry.Trigger = EffectRef.Trigger;
		Entry.EffectId = EffectRef.EffectId;
		Entry.EffectRef = EffectRef;
		Entry.ControllerPlayerIndex = Source
			? Source->OwnerPlayerIndex
			: INDEX_NONE;
		Entry.bRequiresSourceOnBoard = false;
		Entry.bRequiresTargetOnBoard = false;
		Entry.bOptionalAcceptanceProcessed = true;
		Entry.bActivationPreparationProcessed = true;
		Entry.bActivationPresentationProcessed = true;
		Entry.bOpponentResponsesProcessed = true;
		return Entry;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnDamagerWhenDamagedPassiveTest,
	"TCG.CatalogMechanics.Cinderwake.InheritedPassiveBurnsEnemyDamagerOnly",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGBurnDamagerWhenDamagedPassiveTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardEffectRef DamagePassive = MakePassiveMarker(
		TEXT("Synthetic_BurnDamagerWhenDamaged"),
		ETCGEffectStepType::BurnDamagerWhenDamaged,
		2,
		1);
	UTCG_CardDefinition* PassiveDefinition = AddDefinition(
		*GameState,
		TEXT("CinderwakePassiveMaterial"),
		{ DamagePassive });
	UTCG_CardDefinition* TopDefinition = AddDefinition(
		*GameState,
		TEXT("CinderwakePassiveTop"));
	UTCG_CardDefinition* DamagerDefinition = AddDefinition(
		*GameState,
		TEXT("DamageSource"));

	const FGuid PassiveMaterialId = AddDefinitionCard(
		*GameState, *PassiveDefinition, 0);
	const FGuid TopUnitId = AddDefinitionCard(
		*GameState, *TopDefinition, 0);
	const FGuid EnemyDamagerId = AddDefinitionCard(
		*GameState, *DamagerDefinition, 1);
	const FGuid AlliedDamagerId = AddDefinitionCard(
		*GameState, *DamagerDefinition, 0);
	if (!PassiveMaterialId.IsValid()
		|| !TopUnitId.IsValid()
		|| !EnemyDamagerId.IsValid()
		|| !AlliedDamagerId.IsValid()
		|| !StageStack(*GameState, 0, 0, { PassiveMaterialId, TopUnitId })
		|| !StageStack(*GameState, 1, 0, { EnemyDamagerId })
		|| !StageStack(*GameState, 0, 1, { AlliedDamagerId }))
	{
		AddError(TEXT("Unable to stage the inherited damage-passive fixture."));
		return false;
	}

	TestTrue(
		TEXT("Enemy effect damage reaches the active Unit"),
		GameState->DealEffectDamageToCard(
			MakeDamageContext(*GameState, EnemyDamagerId, TopUnitId),
			TopUnitId,
			1));
	const FTCGCardInstance* EnemyDamager =
		GameState->FindCardInstance(EnemyDamagerId);
	TestNotNull(TEXT("The enemy damager remains available"), EnemyDamager);
	if (!EnemyDamager)
	{
		return false;
	}
	TestEqual(
		TEXT("The passive inherited from the lower card applies one Burn status"),
		EnemyDamager->BurnStacks.Num(),
		1);
	if (EnemyDamager->BurnStacks.Num() == 1)
	{
		TestEqual(
			TEXT("The retaliation Burn lasts two turns"),
			EnemyDamager->BurnStacks[0].RemainingTurns,
			2);
		TestEqual(
			TEXT("The retaliation Burn deals the default one damage per tick"),
			EnemyDamager->BurnStacks[0].DamagePerTick,
			1);
	}

	TestTrue(
		TEXT("Allied effect damage still resolves"),
		GameState->DealEffectDamageToCard(
			MakeDamageContext(*GameState, AlliedDamagerId, TopUnitId),
			TopUnitId,
			1));
	const FTCGCardInstance* AlliedDamager =
		GameState->FindCardInstance(AlliedDamagerId);
	TestNotNull(TEXT("The allied damager remains available"), AlliedDamager);
	if (AlliedDamager)
	{
		TestEqual(
			TEXT("Damage from an allied Unit does not trigger the retaliation"),
			AlliedDamager->BurnStacks.Num(),
			0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnDealsTwoDamageAuraTest,
	"TCG.CatalogMechanics.Galecall.BurnDamageReplacementIsFixedAndBurnDoesNotStack",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGBurnDealsTwoDamageAuraTest::RunTest(const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardEffectRef BurnMastery = MakePassiveMarker(
		TEXT("GalecallArchivist_BurnMastery"),
		ETCGEffectStepType::BurnDealsTwoDamage,
		2,
		1);
	UTCG_CardDefinition* AuraDefinition = AddDefinition(
		*GameState,
		TEXT("GalecallArchivist"),
		{ BurnMastery });
	UTCG_CardDefinition* PlainDefinition = AddDefinition(
		*GameState,
		TEXT("PlainBurnUnit"));

	const FGuid FirstAuraId = AddDefinitionCard(
		*GameState, *AuraDefinition, 0, ETCGCardLocation::Hand);
	const FGuid SecondAuraId = AddDefinitionCard(
		*GameState, *AuraDefinition, 0, ETCGCardLocation::Hand);
	const FGuid EssenceAuraId = AddDefinitionCard(
		*GameState, *AuraDefinition, 0);
	const FGuid EssenceTopId = AddDefinitionCard(
		*GameState, *PlainDefinition, 0);
	const FGuid BurnSourceId = AddDefinitionCard(*GameState, *PlainDefinition, 0);
	const FGuid PreAuraBurnTargetId = AddDefinitionCard(
		*GameState, *PlainDefinition, 1);
	const FGuid AuraLeavesBurnTargetId = AddDefinitionCard(
		*GameState, *PlainDefinition, 1);
	if (!FirstAuraId.IsValid()
		|| !SecondAuraId.IsValid()
		|| !EssenceAuraId.IsValid()
		|| !EssenceTopId.IsValid()
		|| !BurnSourceId.IsValid()
		|| !PreAuraBurnTargetId.IsValid()
		|| !AuraLeavesBurnTargetId.IsValid()
		|| !StageStack(*GameState, 0, 2, { BurnSourceId })
		|| !StageStack(
			*GameState, 0, 3, { EssenceAuraId, EssenceTopId })
		|| !StageStack(*GameState, 1, 0, { PreAuraBurnTargetId })
		|| !StageStack(*GameState, 1, 1, { AuraLeavesBurnTargetId }))
	{
		AddError(TEXT("Unable to stage the Burn-damage aura fixture."));
		return false;
	}
	TestEqual(
		TEXT("A Galecall used only as Essence does not replace Burn damage"),
		GameState->ResolveBurnDamagePerTickForController(0, 1),
		1);

	GameState->ActionTurnSerial = 20;
	TestTrue(
		TEXT("Burn can be applied before the aura enters the field"),
		GameState->ApplyBurnToCard(
			PreAuraBurnTargetId,
			2,
			1,
			BurnSourceId,
			0));
	const FTCGCardInstance* PreAuraTarget =
		GameState->FindCardInstance(PreAuraBurnTargetId);
	TestNotNull(TEXT("The pre-aura Burn target remains available"), PreAuraTarget);
	if (!PreAuraTarget || PreAuraTarget->BurnStacks.Num() != 1)
	{
		AddError(TEXT("The pre-aura Burn application did not create one stack."));
		return false;
	}
	TestEqual(
		TEXT("Burn initially retains its authored default one-damage value"),
		PreAuraTarget->BurnStacks[0].DamagePerTick,
		1);

	TestTrue(
		TEXT("The first aura enters the field"),
		StageStack(*GameState, 0, 0, { FirstAuraId }));
	TestTrue(
		TEXT("The second aura enters the field"),
		StageStack(*GameState, 0, 1, { SecondAuraId }));
	TestEqual(
		TEXT("Two active copies still replace Burn with exactly two damage"),
		GameState->ResolveBurnDamagePerTickForController(0, 1),
		2);
	TestTrue(
		TEXT("A previously applied Burn ticks for two while the aura is active"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	PreAuraTarget = GameState->FindCardInstance(PreAuraBurnTargetId);
	TestNotNull(TEXT("The upgraded Burn target survives its tick"), PreAuraTarget);
	if (!PreAuraTarget)
	{
		return false;
	}
	TestEqual(
		TEXT("The continuous aura upgrades the tick to two damage"),
		PreAuraTarget->CurrentDefense,
		3);
	TestEqual(
		TEXT("The replicated tick magnitude reports the upgraded value"),
		PreAuraTarget->LastBurnTickDamage,
		2);

	GameState->ActionTurnSerial = 21;
	TestTrue(
		TEXT("Burn applies while both aura copies are active"),
		GameState->ApplyBurnToCard(
			AuraLeavesBurnTargetId,
			2,
			1,
			BurnSourceId,
			0));
	TestTrue(
		TEXT("Reapplying Burn refreshes the same status"),
		GameState->ApplyBurnToCard(
			AuraLeavesBurnTargetId,
			2,
			1,
			BurnSourceId,
			0));
	const FTCGCardInstance* AuraLeavesTarget =
		GameState->FindCardInstance(AuraLeavesBurnTargetId);
	TestNotNull(TEXT("The Burn target remains available"), AuraLeavesTarget);
	if (!AuraLeavesTarget || AuraLeavesTarget->BurnStacks.Num() != 1)
	{
		AddError(TEXT("The under-aura Burn applications did not leave one status."));
		return false;
	}
	TestEqual(
		TEXT("The active aura is reflected in the stored presentation value"),
		AuraLeavesTarget->BurnStacks[0].DamagePerTick,
		2);
	TestEqual(
		TEXT("The status preserves its authored value for later continuous reevaluation"),
		AuraLeavesTarget->BurnStacks[0].AuthoredDamagePerTick,
		1);

	const FTCGCardInstance* FirstAura =
		GameState->FindCardInstance(FirstAuraId);
	const FTCGCardInstance* SecondAura =
		GameState->FindCardInstance(SecondAuraId);
	if (!FirstAura || !SecondAura)
	{
		AddError(TEXT("Unable to find both staged aura Units."));
		return false;
	}
	TestTrue(
		TEXT("Both aura Units can leave the field before the Burn tick"),
		GameState->MoveStacksToLocationSimultaneously(
			{ FirstAura->StackId, SecondAura->StackId },
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffectSend));
	TestEqual(
		TEXT("After every active Galecall leaves, its remaining Essence copy does not replace Burn"),
		GameState->ResolveBurnDamagePerTickForController(0, 1),
		1);
	TestTrue(
		TEXT("The Burn ticks after the aura has left"),
		GameState->ProcessEndOfPlacementTurnStatuses(1));
	AuraLeavesTarget = GameState->FindCardInstance(AuraLeavesBurnTargetId);
	TestNotNull(TEXT("The downgraded Burn target survives its tick"), AuraLeavesTarget);
	if (AuraLeavesTarget)
	{
		TestEqual(
			TEXT("Refreshed Burn deals one damage after every aura leaves"),
			AuraLeavesTarget->CurrentDefense,
			4);
		TestEqual(
			TEXT("The replicated tick magnitude reports the reverted value"),
			AuraLeavesTarget->LastBurnTickDamage,
			1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGInheritedAnyUnitDeathWatcherTest,
	"TCG.CatalogMechanics.Galecall.InheritedAnyUnitDeathWatcherFires",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGInheritedAnyUnitDeathWatcherTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGEffectStep DeterministicBoost;
	DeterministicBoost.StepType = ETCGEffectStepType::ModifyAttack;
	DeterministicBoost.TargetMode = ETCGEffectTargetMode::SourceCard;
	DeterministicBoost.Value = 2;
	FTCGCardEffectRef DeathWatcher;
	DeathWatcher.Trigger =
		ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard;
	DeathWatcher.EffectId = TEXT("Synthetic_InheritedAnyUnitDeathWatcher");
	DeathWatcher.GlobalDeckEventScope = ETCGGlobalDeckEventScope::AnyPlayer;
	DeathWatcher.bOncePerEvent = true;
	DeathWatcher.bDisplayAsPassive = true;
	DeathWatcher.Steps.Add(DeterministicBoost);

	UTCG_CardDefinition* WatcherDefinition = AddDefinition(
		*GameState,
		TEXT("InheritedDeathWatcherMaterial"),
		{ DeathWatcher });
	UTCG_CardDefinition* PlainDefinition = AddDefinition(
		*GameState,
		TEXT("InheritedDeathWatcherTop"));
	const FGuid WatcherMaterialId = AddDefinitionCard(
		*GameState, *WatcherDefinition, 0);
	const FGuid WatcherTopId = AddDefinitionCard(
		*GameState, *PlainDefinition, 0);
	const FGuid DyingUnitId = AddDefinitionCard(
		*GameState, *PlainDefinition, 1);
	if (!WatcherMaterialId.IsValid()
		|| !WatcherTopId.IsValid()
		|| !DyingUnitId.IsValid()
		|| !StageStack(
			*GameState, 0, 0, { WatcherMaterialId, WatcherTopId })
		|| !StageStack(*GameState, 1, 0, { DyingUnitId }))
	{
		AddError(TEXT("Unable to stage the inherited death-watcher fixture."));
		return false;
	}

	TestEqual(
		TEXT("The active top Unit starts at its printed ATK"),
		GameState->GetFinalAttack(WatcherTopId),
		1);
	TestTrue(
		TEXT("Another Unit is sent from the field to the graveyard"),
		GameState->MoveCardToLocation(
			DyingUnitId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(
		TEXT("The moved Unit reaches the graveyard"),
		GameState->FindCardInstance(DyingUnitId)->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(
		TEXT("The watcher inherited from the lower card fires on the active top Unit"),
		GameState->GetFinalAttack(WatcherTopId),
		3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDestroyAllBurningUnitsTest,
	"TCG.CatalogMechanics.Tideglass.DestroysBurningUnitsOnBothFieldsOnly",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGDestroyAllBurningUnitsTest::RunTest(const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* Definition = AddDefinition(
		*GameState,
		TEXT("DestroyBurningFixtureUnit"));
	const FGuid SourceId = AddDefinitionCard(*GameState, *Definition, 0);
	const FGuid BurningAllyId = AddDefinitionCard(*GameState, *Definition, 0);
	const FGuid SafeAllyId = AddDefinitionCard(*GameState, *Definition, 0);
	const FGuid BurningEnemyId = AddDefinitionCard(*GameState, *Definition, 1);
	const FGuid SafeEnemyId = AddDefinitionCard(*GameState, *Definition, 1);
	if (!SourceId.IsValid()
		|| !BurningAllyId.IsValid()
		|| !SafeAllyId.IsValid()
		|| !BurningEnemyId.IsValid()
		|| !SafeEnemyId.IsValid()
		|| !StageStack(*GameState, 0, 0, { SourceId })
		|| !StageStack(*GameState, 0, 1, { BurningAllyId })
		|| !StageStack(*GameState, 0, 2, { SafeAllyId })
		|| !StageStack(*GameState, 1, 0, { BurningEnemyId })
		|| !StageStack(*GameState, 1, 1, { SafeEnemyId }))
	{
		AddError(TEXT("Unable to stage the destroy-all-Burning fixture."));
		return false;
	}

	TestTrue(
		TEXT("The allied Unit becomes Burning"),
		GameState->ApplyBurnToCard(
			BurningAllyId, 2, 1, SourceId, 0));
	TestTrue(
		TEXT("The enemy Unit becomes Burning"),
		GameState->ApplyBurnToCard(
			BurningEnemyId, 2, 1, SourceId, 0));

	FTCGEffectChainEntry ChainEntry = MakeDamageContext(
		*GameState,
		SourceId,
		BurningEnemyId);
	ChainEntry.EffectId = TEXT("Synthetic_DestroyAllBurningUnits");
	TestTrue(
		TEXT("Destroy all Burning Units resolves"),
		GameState->DestroyAllBurningUnits(ChainEntry));

	const FTCGCardInstance* BurningAlly =
		GameState->FindCardInstance(BurningAllyId);
	const FTCGCardInstance* BurningEnemy =
		GameState->FindCardInstance(BurningEnemyId);
	const FTCGCardInstance* SafeAlly =
		GameState->FindCardInstance(SafeAllyId);
	const FTCGCardInstance* SafeEnemy =
		GameState->FindCardInstance(SafeEnemyId);
	TestNotNull(TEXT("The allied Burn target still exists in match state"), BurningAlly);
	TestNotNull(TEXT("The enemy Burn target still exists in match state"), BurningEnemy);
	TestNotNull(TEXT("The allied safe Unit still exists in match state"), SafeAlly);
	TestNotNull(TEXT("The enemy safe Unit still exists in match state"), SafeEnemy);
	if (!BurningAlly || !BurningEnemy || !SafeAlly || !SafeEnemy)
	{
		return false;
	}
	TestEqual(
		TEXT("The controller's Burning Unit is destroyed"),
		BurningAlly->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(
		TEXT("The opponent's Burning Unit is destroyed"),
		BurningEnemy->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(
		TEXT("The controller's non-Burning Unit remains on the field"),
		SafeAlly->Location,
		ETCGCardLocation::Board);
	TestEqual(
		TEXT("The opponent's non-Burning Unit remains on the field"),
		SafeEnemy->Location,
		ETCGCardLocation::Board);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGWildfireEffectiveCostReductionTest,
	"TCG.CatalogMechanics.Wildfire.CostReductionCountsBurningEnemyUnits",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGWildfireEffectiveCostReductionTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardEffectRef CostReduction = MakePassiveMarker(
		TEXT("Synthetic_CostReducedPerBurningEnemy"),
		ETCGEffectStepType::CostReducedPerBurningEnemyUnit,
		1,
		1);
	UTCG_CardDefinition* ReducedCostDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticWildfireJuggernaut"),
		{ CostReduction });
	UTCG_CardDefinition* PlainDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticBurningEnemy"));
	ReducedCostDefinition->Cost = 3;

	const FGuid ReducedCostCardId = AddDefinitionCard(
		*GameState,
		*ReducedCostDefinition,
		0,
		ETCGCardLocation::Hand);
	const FGuid FirstEnemyId = AddDefinitionCard(
		*GameState,
		*PlainDefinition,
		1);
	const FGuid SecondEnemyId = AddDefinitionCard(
		*GameState,
		*PlainDefinition,
		1);
	if (!ReducedCostCardId.IsValid()
		|| !FirstEnemyId.IsValid()
		|| !SecondEnemyId.IsValid()
		|| !StageStack(*GameState, 1, 0, { FirstEnemyId })
		|| !StageStack(*GameState, 1, 1, { SecondEnemyId }))
	{
		AddError(TEXT("Unable to stage the effective-Cost fixture."));
		return false;
	}

	TestEqual(TEXT("The hand card starts at its printed Cost"),
		GameState->GetEffectiveCardPlayCost(ReducedCostCardId),
		3);
	TestTrue(TEXT("The first enemy Unit becomes Burning"),
		GameState->ApplyBurnToCard(FirstEnemyId));
	TestEqual(TEXT("One Burning enemy reduces Cost by one"),
		GameState->GetEffectiveCardPlayCost(ReducedCostCardId),
		2);
	TestTrue(TEXT("Burn may be refreshed on the same enemy"),
		GameState->ApplyBurnToCard(FirstEnemyId));
	TestEqual(TEXT("Refreshing one enemy still counts as one Burning Unit"),
		GameState->GetEffectiveCardPlayCost(ReducedCostCardId),
		2);
	TestTrue(TEXT("The second enemy Unit becomes Burning"),
		GameState->ApplyBurnToCard(SecondEnemyId));
	TestEqual(TEXT("Two Burning enemies reduce Cost by two"),
		GameState->GetEffectiveCardPlayCost(ReducedCostCardId),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBlazeboundContinuousDefenseTest,
	"TCG.CatalogMechanics.Blazebound.DefenseTracksDistinctBurningUnits",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGBlazeboundContinuousDefenseTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FTCGCardEffectRef DefensePassive = MakePassiveMarker(
		TEXT("Synthetic_DefensePerBurningUnit"),
		ETCGEffectStepType::DefensePerBurningUnit,
		1,
		1);
	UTCG_CardDefinition* BastionDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticBlazeboundBastion"),
		{ DefensePassive },
		6);
	UTCG_CardDefinition* PlainDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticBurnCountUnit"));

	const FGuid BastionId = AddDefinitionCard(
		*GameState, *BastionDefinition, 0);
	const FGuid AlliedBurningId = AddDefinitionCard(
		*GameState, *PlainDefinition, 0);
	const FGuid EnemyBurningId = AddDefinitionCard(
		*GameState, *PlainDefinition, 1);
	if (!BastionId.IsValid()
		|| !AlliedBurningId.IsValid()
		|| !EnemyBurningId.IsValid()
		|| !StageStack(*GameState, 0, 0, { BastionId })
		|| !StageStack(*GameState, 0, 1, { AlliedBurningId })
		|| !StageStack(*GameState, 1, 0, { EnemyBurningId }))
	{
		AddError(TEXT("Unable to stage the continuous-DEF fixture."));
		return false;
	}

	GameState->RefreshContinuousBurningUnitBonuses();
	TestEqual(TEXT("Bastion begins at its printed DEF"),
		GameState->GetEffectiveMaximumDefense(BastionId),
		6);
	TestTrue(TEXT("An allied Unit becomes Burning"),
		GameState->ApplyBurnToCard(AlliedBurningId));
	const FTCGCardInstance* Bastion = GameState->FindCardInstance(BastionId);
	TestEqual(TEXT("One Burning Unit grants +0/+1"),
		GameState->GetEffectiveMaximumDefense(BastionId),
		7);
	TestEqual(TEXT("The continuous bonus also raises current DEF"),
		Bastion->CurrentDefense,
		7);
	TestTrue(TEXT("Burn can be refreshed on that allied Unit"),
		GameState->ApplyBurnToCard(AlliedBurningId));
	TestEqual(TEXT("Refreshing one Unit still grants only +0/+1"),
		GameState->GetEffectiveMaximumDefense(BastionId),
		7);

	TestTrue(TEXT("An enemy Unit becomes Burning"),
		GameState->ApplyBurnToCard(EnemyBurningId));
	Bastion = GameState->FindCardInstance(BastionId);
	TestEqual(TEXT("Two distinct Burning Units grant +0/+2"),
		GameState->GetEffectiveMaximumDefense(BastionId),
		8);
	TestEqual(TEXT("Current DEF follows the second continuous bonus"),
		Bastion->CurrentDefense,
		8);

	// Preserve three damage while one of the two continuous bonuses leaves play.
	GameState->FindCardInstance(BastionId)->CurrentDefense = 5;
	TestTrue(TEXT("The Burning enemy can leave the field"),
		GameState->MoveCardToLocation(
			EnemyBurningId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	Bastion = GameState->FindCardInstance(BastionId);
	TestEqual(TEXT("Removing one Burning Unit removes exactly one DEF bonus"),
		GameState->GetEffectiveMaximumDefense(BastionId),
		7);
	TestEqual(TEXT("Continuous reevaluation preserves damage already sustained"),
		Bastion->CurrentDefense,
		4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGEmbercrestBurningEnemyAetherTest,
	"TCG.CatalogMechanics.Embercrest.GainsAetherPerBurningEnemyUnit",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGEmbercrestBurningEnemyAetherTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGEffectStep GainStep;
	GainStep.StepType = ETCGEffectStepType::GainAether;
	GainStep.TargetMode = ETCGEffectTargetMode::Controller;
	GainStep.Value = 1;
	GainStep.ValueMode = ETCGEffectValueMode::BurningEnemyUnits;
	FTCGCardEffectRef GainEffect;
	GainEffect.Trigger = ETCGEffectTrigger::OnPlay;
	GainEffect.EffectId = TEXT("Synthetic_GainAetherPerBurningEnemy");
	GainEffect.Steps.Add(GainStep);

	UTCG_CardDefinition* SourceDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticEmbercrestChanneler"),
		{ GainEffect });
	UTCG_CardDefinition* EnemyDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticAetherBurnTarget"));
	const FGuid SourceId = AddDefinitionCard(
		*GameState, *SourceDefinition, 0);
	const FGuid FirstEnemyId = AddDefinitionCard(
		*GameState, *EnemyDefinition, 1);
	const FGuid SecondEnemyId = AddDefinitionCard(
		*GameState, *EnemyDefinition, 1);
	if (!SourceId.IsValid()
		|| !FirstEnemyId.IsValid()
		|| !SecondEnemyId.IsValid()
		|| !StageStack(*GameState, 0, 0, { SourceId })
		|| !StageStack(*GameState, 1, 0, { FirstEnemyId })
		|| !StageStack(*GameState, 1, 1, { SecondEnemyId }))
	{
		AddError(TEXT("Unable to stage the gain-Aether fixture."));
		return false;
	}

	TestTrue(TEXT("The first enemy Unit becomes Burning"),
		GameState->ApplyBurnToCard(FirstEnemyId));
	TestTrue(TEXT("The second enemy Unit becomes Burning"),
		GameState->ApplyBurnToCard(SecondEnemyId));
	GameState->RefreshAetherForPlacementTurn(0);
	TestEqual(TEXT("The first turn starts with one current Aether"),
		GameState->GetCurrentAether(0),
		1);

	FTCGEffectChainEntry Entry = MakeDamageContext(
		*GameState,
		SourceId,
		SourceId);
	Entry.Trigger = GainEffect.Trigger;
	Entry.EffectId = GainEffect.EffectId;
	Entry.EffectRef = GainEffect;
	TestTrue(TEXT("Gain Aether resolves from the dynamic Burning-enemy value"),
		GameState->ResolveEffectStep(Entry, GainStep, true, 0, false));
	TestEqual(TEXT("Two Burning enemies grant two Aether"),
		GameState->GetCurrentAether(0),
		3);
	TestEqual(TEXT("Effect Aether may exceed the unchanged maximum"),
		GameState->GetMaximumAether(0),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGBurnDeathVacatesZoneBeforeAfterburnPreflightTest,
	"TCG.CatalogMechanics.Pyreborn.BurnDeathVacatesZoneBeforeAfterburnPreflight",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGBurnDeathVacatesZoneBeforeAfterburnPreflightTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* PyrebornDefinition = LoadCatalogDefinition(
		*this,
		TEXT("/Game/Data/DA_PyrebornResponder.DA_PyrebornResponder"));
	if (!PyrebornDefinition || PyrebornDefinition->Effects.Num() != 1)
	{
		AddError(TEXT("Pyreborn must load with exactly one authored Afterburn effect."));
		return false;
	}
	GameState->DebugCardDefinitions.AddUnique(PyrebornDefinition);
	UTCG_CardDefinition* VictimDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticBurnVictim"),
		{},
		1);
	UTCG_CardDefinition* FillerDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticFieldFiller"));
	UTCG_CardDefinition* BurnerDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticEnemyBurner"));

	const FGuid PyrebornId = AddDefinitionCard(
		*GameState,
		*PyrebornDefinition,
		0,
		ETCGCardLocation::Hand);
	const FGuid VictimId = AddDefinitionCard(
		*GameState,
		*VictimDefinition,
		0);
	const FGuid FillerOneId = AddDefinitionCard(
		*GameState,
		*FillerDefinition,
		0);
	const FGuid FillerTwoId = AddDefinitionCard(
		*GameState,
		*FillerDefinition,
		0);
	const FGuid FillerThreeId = AddDefinitionCard(
		*GameState,
		*FillerDefinition,
		0);
	const FGuid BurnerId = AddDefinitionCard(
		*GameState,
		*BurnerDefinition,
		1);

	if (!PyrebornId.IsValid()
		|| !VictimId.IsValid()
		|| !FillerOneId.IsValid()
		|| !FillerTwoId.IsValid()
		|| !FillerThreeId.IsValid()
		|| !BurnerId.IsValid()
		|| !StageStack(*GameState, 0, 0, { VictimId })
		|| !StageStack(*GameState, 0, 1, { FillerOneId })
		|| !StageStack(*GameState, 0, 2, { FillerTwoId })
		|| !StageStack(*GameState, 0, 3, { FillerThreeId })
		|| !StageStack(*GameState, 1, 0, { BurnerId }))
	{
		AddError(TEXT("Unable to stage the full-field AFTERBURN fixture."));
		return false;
	}

	GameState->bAutoAcceptOptionalEffectsForPrototype = true;
	GameState->ActionTurnSerial = 50;
	TestTrue(
		TEXT("The lethal Burn is applied while every allied field zone is occupied"),
		GameState->ApplyBurnToCard(VictimId, 2, 1, BurnerId, 1));
	TestTrue(
		TEXT("The lethal Burn End Phase batch resolves"),
		GameState->ProcessEndOfPlacementTurnStatuses(0));
	const FName VacatedZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	TestTrue(
		TEXT("AFTERBURN offers the zone vacated by the Burn destruction"),
		GameState->PendingPlayToEmptyZoneChoice.bIsPending
			&& GameState->PendingPlayToEmptyZoneChoice.EligibleZoneIds.Contains(
				VacatedZoneId));
	TestTrue(
		TEXT("The responder can be played into the newly vacated zone"),
		GameState->SubmitPendingPlayToEmptyZoneChoice(0, VacatedZoneId));

	const FTCGCardInstance* VictimAfter = GameState->FindCardInstance(VictimId);
	const FTCGCardInstance* PyrebornAfter = GameState->FindCardInstance(PyrebornId);
	TestNotNull(TEXT("The Burned Unit remains represented in the match"), VictimAfter);
	TestNotNull(TEXT("The AFTERBURN responder remains represented in the match"), PyrebornAfter);
	if (!VictimAfter || !PyrebornAfter)
	{
		return false;
	}

	TestEqual(
		TEXT("Burn destroys the Unit and opens its field zone"),
		VictimAfter->Location,
		ETCGCardLocation::Graveyard);
	TestEqual(
		TEXT("AFTERBURN preflights after that vacancy exists and plays from hand"),
		PyrebornAfter->Location,
		ETCGCardLocation::Board);
	TestEqual(
		TEXT("The responder occupies the zone opened by the Burn destruction"),
		PyrebornAfter->ZoneId,
		VacatedZoneId);
	const FTCGCardInstance* BurnerAfter = GameState->FindCardInstance(BurnerId);
	TestTrue(
		TEXT("The actual Afterburn continuation Burns the sole enemy Unit"),
		BurnerAfter
			&& BurnerAfter->BurnStacks.Num() == 1
			&& BurnerAfter->BurnStacks[0].RemainingTurns == 2
			&& BurnerAfter->BurnStacks[0].DamagePerTick == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPyrebornAfterburnSoleEnemyTest,
	"TCG.CatalogMechanics.Pyreborn.AfterburnChosenZoneBurnsSoleEnemy",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGPyrebornAfterburnSoleEnemyTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* PyrebornDefinition = LoadCatalogDefinition(
		*this,
		TEXT("/Game/Data/DA_PyrebornResponder.DA_PyrebornResponder"));
	if (!PyrebornDefinition || PyrebornDefinition->Effects.Num() != 1)
	{
		AddError(TEXT("Pyreborn must load with exactly one authored Afterburn effect."));
		return false;
	}
	GameState->DebugCardDefinitions.AddUnique(PyrebornDefinition);

	UTCG_CardDefinition* EnemyDefinition = AddDefinition(
		*GameState,
		TEXT("SyntheticPyrebornBurnTarget"));
	const FGuid PyrebornId = AddDefinitionCard(
		*GameState,
		*PyrebornDefinition,
		0,
		ETCGCardLocation::Hand);
	const FGuid EnemyId = AddDefinitionCard(
		*GameState,
		*EnemyDefinition,
		1);
	if (!PyrebornId.IsValid()
		|| !EnemyId.IsValid()
		|| !StageStack(*GameState, 1, 0, { EnemyId }))
	{
		AddError(TEXT("Unable to stage the Pyreborn sole-enemy fixture."));
		return false;
	}

	const int32 AetherBefore = GameState->GetCurrentAether(0);
	const FName ChosenZoneId = ATCG_GameState::GetFieldZoneId(0, 2);
	const FTCGEffectChainEntry Entry = MakeAcceptedHandEffectEntry(
		*GameState,
		PyrebornId,
		PyrebornDefinition->Effects[0]);
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry });

	TestTrue(
		TEXT("Accepted Afterburn asks where to play Pyreborn"),
		GameState->PendingPlayToEmptyZoneChoice.bIsPending);
	TestTrue(
		TEXT("The selected empty lane is a legal Afterburn destination"),
		GameState->PendingPlayToEmptyZoneChoice.EligibleZoneIds.Contains(
			ChosenZoneId));
	if (!GameState->PendingPlayToEmptyZoneChoice.bIsPending)
	{
		return false;
	}

	TestTrue(
		TEXT("Submitting the empty lane completes Pyreborn's free play"),
		GameState->SubmitPendingPlayToEmptyZoneChoice(0, ChosenZoneId));
	const FTCGCardInstance* Pyreborn = GameState->FindCardInstance(PyrebornId);
	const FTCGCardInstance* Enemy = GameState->FindCardInstance(EnemyId);
	TestTrue(
		TEXT("Pyreborn enters the chosen empty lane"),
		Pyreborn
			&& Pyreborn->Location == ETCGCardLocation::Board
			&& Pyreborn->ZoneId == ChosenZoneId);
	TestNotNull(TEXT("The sole enemy remains available"), Enemy);
	if (!Enemy)
	{
		return false;
	}

	TestEqual(
		TEXT("The sole enemy receives exactly one Burn status"),
		Enemy->BurnStacks.Num(),
		1);
	if (Enemy->BurnStacks.Num() == 1)
	{
		TestEqual(
			TEXT("Pyreborn applies the default two-turn Burn"),
			Enemy->BurnStacks[0].RemainingTurns,
			2);
		TestEqual(
			TEXT("Pyreborn applies the default one-damage Burn"),
			Enemy->BurnStacks[0].DamagePerTick,
			1);
	}
	TestEqual(
		TEXT("Afterburn spends no Aether"),
		GameState->GetCurrentAether(0),
		AetherBefore);
	TestFalse(
		TEXT("A mandatory one-of-one enemy target is selected automatically"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("The completed Afterburn leaves no pending effect choice"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGPyrebornAfterburnNoEnemyTest,
	"TCG.CatalogMechanics.Pyreborn.AfterburnNoEnemyStillPlays",
	TCGNewCatalogMechanicsTests::TestFlags)

bool FTCGPyrebornAfterburnNoEnemyTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGNewCatalogMechanicsTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* PyrebornDefinition = LoadCatalogDefinition(
		*this,
		TEXT("/Game/Data/DA_PyrebornResponder.DA_PyrebornResponder"));
	if (!PyrebornDefinition || PyrebornDefinition->Effects.Num() != 1)
	{
		AddError(TEXT("Pyreborn must load with exactly one authored Afterburn effect."));
		return false;
	}
	GameState->DebugCardDefinitions.AddUnique(PyrebornDefinition);

	const FGuid PyrebornId = AddDefinitionCard(
		*GameState,
		*PyrebornDefinition,
		0,
		ETCGCardLocation::Hand);
	if (!PyrebornId.IsValid())
	{
		AddError(TEXT("Unable to add Pyreborn to the test hand."));
		return false;
	}

	const int32 AetherBefore = GameState->GetCurrentAether(0);
	const FName ChosenZoneId = ATCG_GameState::GetFieldZoneId(0, 3);
	const FTCGEffectChainEntry Entry = MakeAcceptedHandEffectEntry(
		*GameState,
		PyrebornId,
		PyrebornDefinition->Effects[0]);
	GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry });

	TestTrue(
		TEXT("Pyreborn's play remains available without an enemy Unit"),
		GameState->PendingPlayToEmptyZoneChoice.bIsPending);
	TestTrue(
		TEXT("The chosen empty lane remains a legal destination without enemies"),
		GameState->PendingPlayToEmptyZoneChoice.EligibleZoneIds.Contains(
			ChosenZoneId));
	if (!GameState->PendingPlayToEmptyZoneChoice.bIsPending)
	{
		return false;
	}

	TestTrue(
		TEXT("Pyreborn can complete its free play without a Burn target"),
		GameState->SubmitPendingPlayToEmptyZoneChoice(0, ChosenZoneId));
	const FTCGCardInstance* Pyreborn = GameState->FindCardInstance(PyrebornId);
	TestTrue(
		TEXT("Pyreborn still enters the chosen lane when no enemy can be Burned"),
		Pyreborn
			&& Pyreborn->Location == ETCGCardLocation::Board
			&& Pyreborn->ZoneId == ChosenZoneId);
	if (Pyreborn)
	{
		TestEqual(
			TEXT("Skipping the unavailable enemy branch applies no Burn to Pyreborn"),
			Pyreborn->BurnStacks.Num(),
			0);
	}
	TestEqual(
		TEXT("The targetless Afterburn still spends no Aether"),
		GameState->GetCurrentAether(0),
		AetherBefore);
	TestFalse(
		TEXT("No enemy means no target picker is opened"),
		GameState->PendingEffectTargetChoice.bIsPending);
	TestFalse(
		TEXT("The targetless Afterburn finishes without stranded effect UI"),
		GameState->HasAnyPendingEffectChoice());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
