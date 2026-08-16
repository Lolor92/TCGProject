#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGDarkCardRuntimeTests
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

	UTCG_CardDefinition* AddUnitDefinition(
		ATCG_GameState& GameState,
		const TCHAR* DefinitionName,
		const int32 Attack = 1,
		const int32 Defense = 3,
		const int32 Cost = 1,
		const TArray<FTCGCardEffectRef>& Effects = TArray<FTCGCardEffectRef>())
	{
		UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = FName(DefinitionName);
		Definition->DisplayName = FText::FromString(DefinitionName);
		Definition->CardKind = ETCGCardKind::Unit;
		Definition->Element = ETCGCardElement::Dark;
		Definition->Cost = Cost;
		Definition->BaseAttack = Attack;
		Definition->BaseDefense = Defense;
		Definition->Effects = Effects;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddBoardUnit(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition& Definition,
		const int32 ControllerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			&Definition,
			ControllerPlayerIndex,
			ETCGCardLocation::Hand);
		if (!Card)
		{
			return FGuid();
		}

		const FGuid CardInstanceId = Card->CardInstanceId;
		return GameState.PlaceCardAsNewStack(
			CardInstanceId,
			ATCG_GameState::GetFieldZoneId(ControllerPlayerIndex, FieldIndex))
			? CardInstanceId
			: FGuid();
	}

	FTCGEffectChainEntry MakePreparedEntry(
		const ATCG_GameState& GameState,
		const FGuid& SourceCardInstanceId,
		const FGuid& TargetCardInstanceId)
	{
		const FTCGCardInstance* Source =
			GameState.FindCardInstance(SourceCardInstanceId);
		const FTCGCardInstance* Target =
			GameState.FindCardInstance(TargetCardInstanceId);

		FTCGEffectChainEntry Entry;
		Entry.ChainIndex = 1;
		Entry.ActivationId = FGuid::NewGuid();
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
		Entry.Trigger = ETCGEffectTrigger::OnPlay;
		Entry.EffectId = TEXT("Synthetic_Dark_Runtime_Test");
		Entry.bRequiresSourceOnBoard = true;
		Entry.bRequiresTargetOnBoard = true;
		Entry.bOptionalAcceptanceProcessed = true;
		Entry.bActivationPreparationProcessed = true;
		Entry.bActivationPresentationProcessed = true;
		Entry.bOpponentResponsesProcessed = true;
		return Entry;
	}

	FTCGEffectTargetFilter MakeAnyCursedUnitFilter()
	{
		FTCGEffectTargetFilter Filter;
		Filter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
		Filter.RequiredLocation = ETCGCardLocation::Board;
		Filter.bRequireTopCard = true;
		Filter.bRequireCardKind = true;
		Filter.RequiredCardKind = ETCGCardKind::Unit;
		Filter.bRequireCursed = true;
		return Filter;
	}

	FTCGCardEffectRef MakeCursedCountPassive()
	{
		FTCGCardEffectRef Effect;
		Effect.Trigger = ETCGEffectTrigger::None;
		Effect.EffectId = TEXT("Test_Cursed_Count_Passive");

		FTCGEffectStep AttackStep;
		AttackStep.StepType = ETCGEffectStepType::ModifyAttack;
		AttackStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		AttackStep.Value = 3;
		AttackStep.ValueMode = ETCGEffectValueMode::CardsMatchingTargetFilter;
		AttackStep.TargetFilter = MakeAnyCursedUnitFilter();
		Effect.Steps.Add(AttackStep);

		FTCGEffectStep DefenseStep;
		DefenseStep.StepType = ETCGEffectStepType::ModifyDefense;
		DefenseStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		DefenseStep.Value = 3;
		DefenseStep.ValueMode = ETCGEffectValueMode::CardsMatchingTargetFilter;
		DefenseStep.TargetFilter = MakeAnyCursedUnitFilter();
		Effect.Steps.Add(DefenseStep);
		return Effect;
	}

	FTCGCardEffectRef MakeDestroyedByEffectAetherWatcher()
	{
		FTCGCardEffectRef Effect;
		Effect.Trigger = ETCGEffectTrigger::OnAnyUnitDestroyedByEffect;
		Effect.EffectId = TEXT("Test_Destroyed_By_Effect_Aether_Watcher");
		Effect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
		Effect.TriggerFilter.RequiredLocation = ETCGCardLocation::None;
		Effect.TriggerFilter.bRequireTopCard = false;
		Effect.TriggerFilter.bRequireCardKind = true;
		Effect.TriggerFilter.RequiredCardKind = ETCGCardKind::Unit;

		FTCGEffectStep Step;
		Step.StepType = ETCGEffectStepType::GainAether;
		Step.TargetMode = ETCGEffectTargetMode::None;
		Step.Value = 1;
		Effect.Steps.Add(Step);
		return Effect;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkCurseLifecycleTest,
	"TCG.Dark.Runtime.Curse.NonStackingAndDestructionPenalty",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkCurseLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* UnitDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Curse_Lifecycle_Unit"));
	const FGuid FirstUnitId = AddBoardUnit(*GameState, *UnitDefinition, 0, 0);
	const FGuid SecondUnitId = AddBoardUnit(*GameState, *UnitDefinition, 0, 1);
	if (!FirstUnitId.IsValid() || !SecondUnitId.IsValid())
	{
		AddError(TEXT("Unable to stage the Curse lifecycle Units."));
		return false;
	}

	TestTrue(TEXT("The owner starts with one Aether for the first penalty"),
		GameState->GainAether(0, 1));
	TestTrue(TEXT("CURSE applies the first time"),
		GameState->ApplyCurseToCard(FirstUnitId));
	TestTrue(TEXT("Reapplying CURSE succeeds for presentation"),
		GameState->ApplyCurseToCard(FirstUnitId));
	const FTCGCardInstance* FirstBeforeDeath =
		GameState->FindCardInstance(FirstUnitId);
	TestTrue(TEXT("CURSE remains a single boolean status"),
		FirstBeforeDeath && FirstBeforeDeath->bCursed);
	TestEqual(TEXT("Each application advances the presentation serial"),
		FirstBeforeDeath ? FirstBeforeDeath->CurseAppliedSerial : INDEX_NONE,
		2);

	const FGuid FirstStackId = FirstBeforeDeath
		? FirstBeforeDeath->StackId
		: FGuid();
	TestTrue(TEXT("A CURSED Unit can be destroyed by a card effect"),
		GameState->MoveStackToLocation(
			FirstStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	const FTCGCardInstance* FirstAfterDeath =
		GameState->FindCardInstance(FirstUnitId);
	TestEqual(TEXT("A CURSED destruction costs exactly one Aether despite reapplication"),
		GameState->GetCurrentAether(0),
		0);
	TestTrue(TEXT("The graveyard snapshot remembers that the Unit was CURSED"),
		FirstAfterDeath && FirstAfterDeath->bWasCursedWhenDestroyed);
	TestFalse(TEXT("CURSE is cleared after the Unit leaves play"),
		FirstAfterDeath && FirstAfterDeath->bCursed);
	TestEqual(TEXT("The CURSE activation serial advances exactly once"),
		FirstAfterDeath ? FirstAfterDeath->CurseActivatedSerial : INDEX_NONE,
		1);

	TestTrue(TEXT("A second Unit can be CURSED at zero Aether"),
		GameState->ApplyCurseToCard(SecondUnitId));
	const FTCGCardInstance* SecondBeforeDeath =
		GameState->FindCardInstance(SecondUnitId);
	TestTrue(TEXT("The second CURSED Unit is destroyed"),
		SecondBeforeDeath
		&& GameState->MoveStackToLocation(
			SecondBeforeDeath->StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("The CURSE penalty cannot reduce Aether below zero"),
		GameState->GetCurrentAether(0),
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkDestroyedByEffectClassificationTest,
	"TCG.Dark.Runtime.DestroyedByEffect.ExactMovementReasons",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkDestroyedByEffectClassificationTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const TArray<FTCGCardEffectRef> WatcherEffects{
		MakeDestroyedByEffectAetherWatcher()
	};
	UTCG_CardDefinition* WatcherDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Destroyed_By_Effect_Watcher"),
		1,
		4,
		1,
		WatcherEffects);
	UTCG_CardDefinition* VictimDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Destroyed_By_Effect_Victim"));
	const FGuid WatcherId = AddBoardUnit(
		*GameState,
		*WatcherDefinition,
		0,
		0);
	if (!WatcherId.IsValid())
	{
		AddError(TEXT("Unable to stage the destroyed-by-effect watcher."));
		return false;
	}

	const auto MoveFreshVictim = [GameState, VictimDefinition](
		const int32 FieldIndex,
		const ETCGCardMoveReason MoveReason)
	{
		const FGuid VictimId = AddBoardUnit(
			*GameState,
			*VictimDefinition,
			1,
			FieldIndex);
		const FTCGCardInstance* Victim = GameState->FindCardInstance(VictimId);
		return Victim
			&& GameState->MoveStackToLocation(
				Victim->StackId,
				ETCGCardLocation::Graveyard,
				MoveReason);
	};

	TestTrue(TEXT("Card-effect destruction commits"),
		MoveFreshVictim(0, ETCGCardMoveReason::CardEffect));
	TestEqual(TEXT("CardEffect raises destroyed-by-effect exactly once"),
		GameState->GetCurrentAether(0),
		1);
	TestTrue(TEXT("Burn destruction commits"),
		MoveFreshVictim(1, ETCGCardMoveReason::BurnDestruction));
	TestEqual(TEXT("BurnDestruction also raises destroyed-by-effect"),
		GameState->GetCurrentAether(0),
		2);
	TestTrue(TEXT("Battle destruction commits"),
		MoveFreshVictim(2, ETCGCardMoveReason::BattleDestruction));
	TestEqual(TEXT("BattleDestruction is excluded from destroyed-by-effect"),
		GameState->GetCurrentAether(0),
		2);
	TestTrue(TEXT("A non-destruction card-effect send commits"),
		MoveFreshVictim(3, ETCGCardMoveReason::CardEffectSend));
	TestEqual(TEXT("CardEffectSend is excluded from destroyed-by-effect"),
		GameState->GetCurrentAether(0),
		2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkCursedCountContinuousStatsTest,
	"TCG.Dark.Runtime.Curse.CursedCountContinuousStats",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkCursedCountContinuousStatsTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const TArray<FTCGCardEffectRef> ColossusEffects{
		MakeCursedCountPassive()
	};
	UTCG_CardDefinition* ColossusDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Cursed_Count_Colossus"),
		3,
		3,
		2,
		ColossusEffects);
	UTCG_CardDefinition* UnitDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Cursed_Count_Unit"));
	const FGuid ColossusId = AddBoardUnit(
		*GameState,
		*ColossusDefinition,
		0,
		0);
	const FGuid AlliedUnitId = AddBoardUnit(
		*GameState,
		*UnitDefinition,
		0,
		1);
	const FGuid OpposingUnitId = AddBoardUnit(
		*GameState,
		*UnitDefinition,
		1,
		0);
	if (!ColossusId.IsValid()
		|| !AlliedUnitId.IsValid()
		|| !OpposingUnitId.IsValid())
	{
		AddError(TEXT("Unable to stage the continuous CURSE-count fixture."));
		return false;
	}

	TestTrue(TEXT("The allied Unit becomes CURSED"),
		GameState->ApplyCurseToCard(AlliedUnitId));
	TestTrue(TEXT("The opposing Unit becomes CURSED"),
		GameState->ApplyCurseToCard(OpposingUnitId));
	TestTrue(TEXT("The Colossus can count itself when it is CURSED"),
		GameState->ApplyCurseToCard(ColossusId));
	TestEqual(TEXT("Both fields contribute to the total CURSED Unit count"),
		GameState->CountCursedUnitsControlledBy(0)
			+ GameState->CountCursedUnitsControlledBy(1),
		3);
	TestEqual(TEXT("Three CURSED Units grant +9 ATK"),
		GameState->GetFinalAttack(ColossusId),
		12);
	TestEqual(TEXT("Three CURSED Units grant +9 maximum DEF"),
		GameState->GetEffectiveMaximumDefense(ColossusId),
		12);
	TestEqual(TEXT("The live DEF grows with the continuous maximum"),
		GameState->GetCurrentDefense(ColossusId),
		12);

	FTCGCardInstance* Colossus = GameState->FindCardInstance(ColossusId);
	if (!Colossus)
	{
		AddError(TEXT("The continuous-stat source disappeared unexpectedly."));
		return false;
	}
	Colossus->CurrentDefense = 10;
	const FTCGCardInstance* AlliedUnit =
		GameState->FindCardInstance(AlliedUnitId);
	TestTrue(TEXT("A non-destruction send removes one CURSED Unit"),
		AlliedUnit
		&& GameState->MoveStackToLocation(
			AlliedUnit->StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffectSend));
	TestEqual(TEXT("Losing one CURSED Unit removes exactly +3 ATK"),
		GameState->GetFinalAttack(ColossusId),
		9);
	TestEqual(TEXT("Losing one CURSED Unit removes exactly +3 maximum DEF"),
		GameState->GetEffectiveMaximumDefense(ColossusId),
		9);
	TestEqual(TEXT("Continuous DEF loss preserves the two damage already sustained"),
		GameState->GetCurrentDefense(ColossusId),
		7);
	TestFalse(TEXT("A sent card no longer carries CURSE"),
		GameState->FindCardInstance(AlliedUnitId)->bCursed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkDamageCurseBeforeLethalTest,
	"TCG.Dark.Runtime.Curse.DamageAppliesBeforeLethalMovement",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkDamageCurseBeforeLethalTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef DamageCursePassive;
	DamageCursePassive.Trigger = ETCGEffectTrigger::None;
	DamageCursePassive.EffectId = TEXT("Test_Curse_Unit_Damaged_By_This");
	FTCGEffectStep MarkerStep;
	MarkerStep.StepType = ETCGEffectStepType::CurseUnitDamagedByThis;
	DamageCursePassive.Steps.Add(MarkerStep);
	const TArray<FTCGCardEffectRef> SourceEffects{ DamageCursePassive };
	UTCG_CardDefinition* SourceDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Damage_Curse_Source"),
		2,
		2,
		1,
		SourceEffects);
	UTCG_CardDefinition* VictimDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Damage_Curse_Victim"),
		1,
		1);
	const FGuid SourceId = AddBoardUnit(
		*GameState,
		*SourceDefinition,
		0,
		0);
	const FGuid VictimId = AddBoardUnit(
		*GameState,
		*VictimDefinition,
		1,
		0);
	if (!SourceId.IsValid() || !VictimId.IsValid())
	{
		AddError(TEXT("Unable to stage the lethal damage CURSE fixture."));
		return false;
	}

	TestTrue(TEXT("The victim owner starts with one Aether"),
		GameState->GainAether(1, 1));
	const FTCGEffectChainEntry DamageContext = MakePreparedEntry(
		*GameState,
		SourceId,
		VictimId);
	TestTrue(TEXT("Lethal effect damage resolves"),
		GameState->DealEffectDamageToCard(DamageContext, VictimId, 1));
	const FTCGCardInstance* VictimAfterDamage =
		GameState->FindCardInstance(VictimId);
	TestEqual(TEXT("The lethally damaged Unit reaches the graveyard"),
		VictimAfterDamage ? VictimAfterDamage->Location : ETCGCardLocation::None,
		ETCGCardLocation::Graveyard);
	TestTrue(TEXT("The destruction snapshot proves CURSE applied before movement"),
		VictimAfterDamage && VictimAfterDamage->bWasCursedWhenDestroyed);
	TestEqual(TEXT("The lethal CURSE is consumed once"),
		VictimAfterDamage ? VictimAfterDamage->CurseActivatedSerial : INDEX_NONE,
		1);
	TestEqual(TEXT("The newly applied CURSE charges the victim owner"),
		GameState->GetCurrentAether(1),
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkGrantedDeathwatchLifecycleTest,
	"TCG.Dark.Runtime.Deathwatch.GrantAccumulatesTriggersAndClears",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkGrantedDeathwatchLifecycleTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* WatcherDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Granted_Deathwatch_Watcher"),
		1,
		4,
		2);
	UTCG_CardDefinition* VictimDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Granted_Deathwatch_Victim"));
	const FGuid WatcherId = AddBoardUnit(
		*GameState,
		*WatcherDefinition,
		0,
		0);
	const FGuid VictimId = AddBoardUnit(
		*GameState,
		*VictimDefinition,
		1,
		0);
	if (!WatcherId.IsValid() || !VictimId.IsValid())
	{
		AddError(TEXT("Unable to stage the granted Deathwatch fixture."));
		return false;
	}

	TestTrue(TEXT("The first +2/+2 Deathwatch grant applies"),
		GameState->GrantDeathwatchStatBoost(WatcherId, 2, 2));
	TestTrue(TEXT("A second +2/+2 Deathwatch grant accumulates"),
		GameState->GrantDeathwatchStatBoost(WatcherId, 2, 2));
	const FTCGCardInstance* WatcherBeforeTrigger =
		GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("The stored granted ATK amount accumulates"),
		WatcherBeforeTrigger
			? WatcherBeforeTrigger->GrantedDeathwatchAttackBonus
			: INDEX_NONE,
		4);
	TestEqual(TEXT("The stored granted DEF amount accumulates"),
		WatcherBeforeTrigger
			? WatcherBeforeTrigger->GrantedDeathwatchDefenseBonus
			: INDEX_NONE,
		4);

	const FTCGCardInstance* Victim = GameState->FindCardInstance(VictimId);
	TestTrue(TEXT("A later Unit destruction commits"),
		Victim
		&& GameState->MoveStackToLocation(
			Victim->StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::BattleDestruction));
	const FTCGCardInstance* WatcherAfterTrigger =
		GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("The accumulated granted Deathwatch adds +4 ATK per death"),
		WatcherAfterTrigger ? WatcherAfterTrigger->AttackModifier : INDEX_NONE,
		4);
	TestEqual(TEXT("The accumulated granted Deathwatch adds +4 DEF per death"),
		WatcherAfterTrigger ? WatcherAfterTrigger->DefenseModifier : INDEX_NONE,
		4);
	TestEqual(TEXT("The Deathwatch DEF increase also raises current DEF"),
		WatcherAfterTrigger ? WatcherAfterTrigger->CurrentDefense : INDEX_NONE,
		8);

	const FGuid WatcherStackId = WatcherAfterTrigger
		? WatcherAfterTrigger->StackId
		: FGuid();
	TestTrue(TEXT("The granted Unit can leave the field"),
		GameState->MoveStackToLocation(
			WatcherStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffectSend));
	const FTCGCardInstance* WatcherAfterLeaving =
		GameState->FindCardInstance(WatcherId);
	TestEqual(TEXT("Granted Deathwatch ATK clears when the field stay ends"),
		WatcherAfterLeaving
			? WatcherAfterLeaving->GrantedDeathwatchAttackBonus
			: INDEX_NONE,
		0);
	TestEqual(TEXT("Granted Deathwatch DEF clears when the field stay ends"),
		WatcherAfterLeaving
			? WatcherAfterLeaving->GrantedDeathwatchDefenseBonus
			: INDEX_NONE,
		0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkTemporaryControlOwnerRestorationTest,
	"TCG.Dark.Runtime.Control.RestoresOriginalOwnerAndCursePenalty",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkTemporaryControlOwnerRestorationTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* UnitDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Temporarily_Controlled_Unit"));
	const FGuid UnitId = AddBoardUnit(*GameState, *UnitDefinition, 0, 0);
	FTCGCardInstance* Unit = GameState->FindCardInstance(UnitId);
	if (!Unit)
	{
		AddError(TEXT("Unable to stage the temporary-control fixture."));
		return false;
	}

	// This is the exact state produced after playing an opponent-owned graveyard
	// card under the effect controller. The movement invariant is intentionally
	// tested without going through a pending zone-choice UI.
	Unit->OwnerPlayerIndex = 0;
	Unit->OriginalOwnerPlayerIndex = 1;
	Unit->bReturnToOriginalOwnerWhenLeavingField = true;
	TestTrue(TEXT("The controller starts with one Aether"),
		GameState->GainAether(0, 1));
	TestTrue(TEXT("The original owner starts with one Aether"),
		GameState->GainAether(1, 1));
	TestTrue(TEXT("The temporarily controlled Unit becomes CURSED"),
		GameState->ApplyCurseToCard(UnitId));
	const FGuid UnitStackId = Unit->StackId;
	TestTrue(TEXT("The temporarily controlled Unit is destroyed"),
		GameState->MoveStackToLocation(
			UnitStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	const FTCGCardInstance* UnitAfterDeath =
		GameState->FindCardInstance(UnitId);
	TestEqual(TEXT("The card returns to its original owner off the field"),
		UnitAfterDeath ? UnitAfterDeath->OwnerPlayerIndex : INDEX_NONE,
		1);
	TestFalse(TEXT("The temporary ownership-restoration flag is consumed"),
		UnitAfterDeath
			&& UnitAfterDeath->bReturnToOriginalOwnerWhenLeavingField);
	TestEqual(TEXT("CURSE charges the original owner, not the field controller"),
		GameState->GetCurrentAether(1),
		0);
	TestEqual(TEXT("The temporary field controller does not pay that CURSE"),
		GameState->GetCurrentAether(0),
		1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkStrictActualDestructionStepTest,
	"TCG.Dark.Runtime.Destruction.StrictActualDestructionRequirement",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkStrictActualDestructionStepTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	FTCGCardEffectRef ProtectionEffect;
	ProtectionEffect.Trigger = ETCGEffectTrigger::None;
	ProtectionEffect.EffectId = TEXT("Test_Cannot_Be_Destroyed_By_Card_Effects");
	FTCGEffectStep ProtectionMarker;
	ProtectionMarker.StepType =
		ETCGEffectStepType::CannotBeDestroyedByCardEffects;
	ProtectionEffect.Steps.Add(ProtectionMarker);
	const TArray<FTCGCardEffectRef> ProtectionEffects{ ProtectionEffect };
	UTCG_CardDefinition* SourceDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Strict_Destroy_Source"));
	UTCG_CardDefinition* ProtectedDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Strict_Destroy_Protected"),
		1,
		4,
		1,
		ProtectionEffects);
	UTCG_CardDefinition* OrdinaryDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Strict_Destroy_Ordinary"));
	const FGuid SourceId = AddBoardUnit(
		*GameState,
		*SourceDefinition,
		0,
		0);
	const FGuid ProtectedId = AddBoardUnit(
		*GameState,
		*ProtectedDefinition,
		1,
		0);
	const FGuid OrdinaryId = AddBoardUnit(
		*GameState,
		*OrdinaryDefinition,
		1,
		1);
	if (!SourceId.IsValid()
		|| !ProtectedId.IsValid()
		|| !OrdinaryId.IsValid())
	{
		AddError(TEXT("Unable to stage the strict destruction fixture."));
		return false;
	}

	FTCGEffectStep StrictDestroyStep;
	StrictDestroyStep.StepType = ETCGEffectStepType::DestroyUnit;
	StrictDestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
	StrictDestroyStep.bRequireActualDestruction = true;
	FTCGEffectChainEntry ProtectedEntry = MakePreparedEntry(
		*GameState,
		SourceId,
		ProtectedId);
	TestFalse(TEXT("A protected target makes strict destruction fail"),
		GameState->ResolveEffectStep(
			ProtectedEntry,
			StrictDestroyStep,
			true));
	TestEqual(TEXT("The protected target remains on the field"),
		GameState->FindCardInstance(ProtectedId)->Location,
		ETCGCardLocation::Board);

	FTCGEffectChainEntry OrdinaryEntry = MakePreparedEntry(
		*GameState,
		SourceId,
		OrdinaryId);
	TestTrue(TEXT("Strict destruction succeeds when the target reaches the graveyard"),
		GameState->ResolveEffectStep(
			OrdinaryEntry,
			StrictDestroyStep,
			true));
	TestEqual(TEXT("The ordinary target actually reaches the graveyard"),
		GameState->FindCardInstance(OrdinaryId)->Location,
		ETCGCardLocation::Graveyard);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDarkOpponentGraveyardOverlayControlTransferTest,
	"TCG.Dark.Runtime.Control.OpponentGraveyardOverlayChoiceRestoresOwner",
	TCGDarkCardRuntimeTests::TestFlags)

bool FTCGDarkOpponentGraveyardOverlayControlTransferTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDarkCardRuntimeTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* CostOneDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Graveyard_Overlay_Base"),
		1,
		3,
		1);
	UTCG_CardDefinition* RevivedDefinition = AddUnitDefinition(
		*GameState,
		TEXT("Test_Opponent_Graveyard_Overlay"),
		3,
		4,
		2);
	TArray<FGuid> ControllerUnitIds;
	for (int32 FieldIndex = 0;
		FieldIndex < ATCG_GameState::FieldZoneCount;
		++FieldIndex)
	{
		ControllerUnitIds.Add(AddBoardUnit(
			*GameState,
			*CostOneDefinition,
			0,
			FieldIndex));
	}
	if (ControllerUnitIds.Contains(FGuid()))
	{
		AddError(TEXT("Unable to occupy every controller field zone."));
		return false;
	}

	FTCGCardInstance* RevivedCard = GameState->AddCardInstanceFromDefinition(
		RevivedDefinition,
		1,
		ETCGCardLocation::Graveyard);
	if (!RevivedCard)
	{
		AddError(TEXT("Unable to stage the opponent graveyard card."));
		return false;
	}
	const FGuid RevivedCardId = RevivedCard->CardInstanceId;

	FTCGCardEffectRef Effect;
	Effect.Trigger = ETCGEffectTrigger::OnPlay;
	Effect.EffectId = TEXT("Test_Play_Opponent_Graveyard_Unit");
	FTCGEffectStep SelectStep;
	SelectStep.StepType = ETCGEffectStepType::SelectTarget;
	SelectStep.TargetMode = ETCGEffectTargetMode::Opponent;
	SelectStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectStep.bCanDecline = false;
	SelectStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	SelectStep.TargetFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	SelectStep.TargetFilter.bRequireTopCard = false;
	SelectStep.TargetFilter.bRequireCardKind = true;
	SelectStep.TargetFilter.RequiredCardKind = ETCGCardKind::Unit;
	Effect.Steps.Add(SelectStep);

	FTCGEffectStep PlayStep;
	PlayStep.StepType = ETCGEffectStepType::PlaySelectedTargetToZone;
	PlayStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	PlayStep.SelectedTargetStepIndex = 0;
	PlayStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	PlayStep.bRequiresPreviousStepSuccess = true;
	PlayStep.bAllowOccupiedPlayZones = true;
	PlayStep.bTransferControlToEffectController = true;
	Effect.Steps.Add(PlayStep);

	FTCGEffectChainEntry Entry = MakePreparedEntry(
		*GameState,
		ControllerUnitIds[0],
		ControllerUnitIds[0]);
	Entry.EffectId = Effect.EffectId;
	Entry.EffectRef = Effect;
	TestTrue(TEXT("The real effect chain opens the opponent-graveyard picker"),
		GameState->ResolveEffectChain(TArray<FTCGEffectChainEntry>{ Entry }));
	if (GameState->PendingEffectTargetChoice.bIsPending)
	{
		TestTrue(TEXT("The opponent-owned graveyard Unit is a legal target"),
			GameState->PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				RevivedCardId));
		TestTrue(TEXT("Selecting it advances to the destination-zone choice"),
			GameState->SubmitPendingEffectTargetChoice(0, RevivedCardId));
	}
	else
	{
		TestTrue(TEXT("A sole legal graveyard target advances directly to the zone choice"),
			GameState->PendingPlayToEmptyZoneChoice.bIsPending);
	}

	TArray<FName> ZoneOptions;
	GameState->GetPendingPlayToEmptyZoneChoiceOptions(ZoneOptions);
	const FName ChosenOccupiedZoneId = ATCG_GameState::GetFieldZoneId(0, 1);
	TestEqual(TEXT("Every legal destination is occupied in this fixture"),
		ZoneOptions.Num(),
		ATCG_GameState::FieldZoneCount);
	TestTrue(TEXT("An occupied same-element lower-Cost zone is offered"),
		ZoneOptions.Contains(ChosenOccupiedZoneId));
	TestTrue(TEXT("The actual zone-choice submission performs the overlay"),
		GameState->SubmitPendingPlayToEmptyZoneChoice(
			0,
			ChosenOccupiedZoneId));

	const FTCGCardInstance* RevivedOnField =
		GameState->FindCardInstance(RevivedCardId);
	TestTrue(TEXT("The opponent card becomes the active controller-owned overlay"),
		RevivedOnField
		&& RevivedOnField->Location == ETCGCardLocation::Board
		&& RevivedOnField->ZoneId == ChosenOccupiedZoneId
		&& RevivedOnField->StackIndex == 1
		&& RevivedOnField->OwnerPlayerIndex == 0
		&& RevivedOnField->OriginalOwnerPlayerIndex == 1
		&& RevivedOnField->bReturnToOriginalOwnerWhenLeavingField);
	if (!RevivedOnField)
	{
		return false;
	}

	TestTrue(TEXT("The temporary controller starts with one Aether"),
		GameState->GainAether(0, 1));
	TestTrue(TEXT("The original owner starts with one Aether"),
		GameState->GainAether(1, 1));
	TestTrue(TEXT("The temporarily controlled overlay becomes CURSED"),
		GameState->ApplyCurseToCard(RevivedCardId));
	const FGuid RevivedStackId = RevivedOnField->StackId;
	TestTrue(TEXT("The occupied stack leaves through a destruction movement"),
		GameState->MoveStackToLocation(
			RevivedStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	const FTCGCardInstance* RevivedAfterDeath =
		GameState->FindCardInstance(RevivedCardId);
	TestTrue(TEXT("The revived card returns to its original owner in the graveyard"),
		RevivedAfterDeath
		&& RevivedAfterDeath->Location == ETCGCardLocation::Graveyard
		&& RevivedAfterDeath->OwnerPlayerIndex == 1
		&& !RevivedAfterDeath->bReturnToOriginalOwnerWhenLeavingField);
	TestEqual(TEXT("CURSE charges the original owner"),
		GameState->GetCurrentAether(1),
		0);
	TestEqual(TEXT("CURSE does not charge the temporary controller"),
		GameState->GetCurrentAether(0),
		1);
	return true;
}

#endif
