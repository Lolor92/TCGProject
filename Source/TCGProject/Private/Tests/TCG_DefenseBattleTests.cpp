#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_BattleResolver.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGDefenseBattleTests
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

	UTCG_CardDefinition* AddDefinition(
		ATCG_GameState& GameState,
		const FName CardDefinitionId,
		const int32 Attack,
		const int32 Defense)
	{
		UTCG_CardDefinition* Definition =
			NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = CardDefinitionId;
		Definition->Element = ETCGCardElement::Fire;
		Definition->BaseAttack = Attack;
		Definition->BaseDefense = Defense;
		Definition->Cost = 0;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FGuid AddBoardCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition* Definition,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex,
		const FGuid& StackId,
		const int32 StackIndex)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		if (!Card)
		{
			return FGuid();
		}

		Card->ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card->StackId = StackId;
		Card->StackIndex = StackIndex;
		return Card->CardInstanceId;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseAttackAndRetaliationDamageTest,
	"TCG.Battle.Defense.AttackAndRetaliationDamage",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseAttackAndRetaliationDamageTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_Attacker"),
		1,
		2);
	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_Defender"),
		1,
		2);
	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		0,
		FGuid::NewGuid(),
		0);
	const FGuid DefenderId = AddBoardCard(
		*GameState,
		DefenderDefinition,
		1,
		0,
		FGuid::NewGuid(),
		0);
	if (!AttackerId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct both battle cards."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	const FName AttackerZone = ATCG_GameState::GetFieldZoneId(0, 0);
	const FName DefenderZone = ATCG_GameState::GetFieldZoneId(1, 0);
	TestTrue(
		TEXT("The attack resolves"),
		GameState->ResolveBattleBetweenZones(AttackerZone, DefenderZone));
	TestEqual(
		TEXT("The attacker's one ATK removes one DEF from the defender"),
		GameState->GetCurrentDefense(DefenderId),
		1);
	TestEqual(
		TEXT("The defender retaliates and removes one DEF from the attacker"),
		GameState->GetCurrentDefense(AttackerId),
		1);
	const FTCGCardInstance* AttackerAfter = GameState->FindCardInstance(AttackerId);
	const FTCGCardInstance* DefenderAfter = GameState->FindCardInstance(DefenderId);
	TestTrue(
		TEXT("The attacker stays on the board with DEF remaining"),
		AttackerAfter && AttackerAfter->Location == ETCGCardLocation::Board);
	TestTrue(
		TEXT("The defender stays on the board with DEF remaining"),
		DefenderAfter && DefenderAfter->Location == ETCGCardLocation::Board);

	const TArray<FTCGCardPresentationEvent>& PresentationEvents =
		GameState->GetDebugCardPresentationEvents();
	TestEqual(
		TEXT("Retaliation emits one simultaneous collision stat batch"),
		PresentationEvents.Num(),
		1);
	if (PresentationEvents.Num() == 1)
	{
		const FTCGCardPresentationEvent& ImpactEvent = PresentationEvents[0];
		TestEqual(
			TEXT("The collision cue is a stat-change batch"),
			ImpactEvent.Kind,
			ETCGCardPresentationKind::StatChangeBatch);
		TestTrue(
			TEXT("The stat batch is marked for the airborne battle impact"),
			ImpactEvent.bBattleImpact);
		TestEqual(
			TEXT("Both combatants pulse in the same collision beat"),
			ImpactEvent.StatChanges.Num(),
			2);
		for (const FTCGCardStatChangePresentationSnapshot& Snapshot :
			ImpactEvent.StatChanges)
		{
			TestEqual(TEXT("Each combatant presents its exact pre-hit DEF"),
				Snapshot.PreviousDefense, 2);
			TestEqual(TEXT("Each combatant presents its committed post-hit DEF"),
				Snapshot.Defense, 1);
			TestFalse(TEXT("Neither surviving combatant starts the death cue"),
				Snapshot.bLethal);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefensePreventRetaliationEffectTest,
	"TCG.Battle.Defense.PreventRetaliationEffect",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefensePreventRetaliationEffectTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_NoRetaliationAttacker"),
		1,
		2);
	FTCGCardEffectRef PreventRetaliationEffect;
	PreventRetaliationEffect.Trigger = ETCGEffectTrigger::OnAttack;
	PreventRetaliationEffect.EffectId = TEXT("DefenseTest_PreventRetaliation");
	FTCGEffectStep PreventRetaliationStep;
	PreventRetaliationStep.StepType = ETCGEffectStepType::PreventRetaliation;
	PreventRetaliationEffect.Steps.Add(PreventRetaliationStep);
	AttackerDefinition->Effects.Add(PreventRetaliationEffect);

	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_NoRetaliationDefender"),
		1,
		2);
	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		0,
		FGuid::NewGuid(),
		0);
	const FGuid DefenderId = AddBoardCard(
		*GameState,
		DefenderDefinition,
		1,
		0,
		FGuid::NewGuid(),
		0);
	if (!AttackerId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct the retaliation-prevention battle."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("The attack with a retaliation-prevention effect resolves"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));
	TestEqual(
		TEXT("The defender still takes the attacker's damage"),
		GameState->GetCurrentDefense(DefenderId),
		1);
	TestEqual(
		TEXT("The attacker takes no retaliation damage for this declaration"),
		GameState->GetCurrentDefense(AttackerId),
		2);

	// Disable the authored effect and repeat the same battle. Prevention is scoped
	// to one declaration and must not become a persistent property of the Unit.
	AttackerDefinition->Effects.Reset();
	TestTrue(
		TEXT("A later declaration without the effect still resolves"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));
	TestEqual(
		TEXT("Retaliation prevention does not leak into the next declaration"),
		GameState->GetCurrentDefense(AttackerId),
		1);
	const FTCGCardInstance* DefenderAfterSecondBattle =
		GameState->FindCardInstance(DefenderId);
	TestTrue(
		TEXT("The second attack still deals lethal damage to the defender"),
		DefenderAfterSecondBattle
			&& DefenderAfterSecondBattle->Location == ETCGCardLocation::Graveyard);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseFizzledResumeClearsComparisonMarkerTest,
	"TCG.Battle.Defense.FizzledResumeClearsComparisonMarker",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseFizzledResumeClearsComparisonMarkerTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	GameState->MarkBattleDeclarationPausedBeforeComparison();
	const FTCGBattlePresentationEvent InvalidEvent;
	TestFalse(
		TEXT("A declaration whose combatants no longer exist fizzles"),
		UTCG_BattleResolver::ResolveBattleDeclaration(
			GameState,
			InvalidEvent));
	TestFalse(
		TEXT("The fizzled declaration cannot leak its resume marker into the next attack"),
		GameState->ConsumeBattleDeclarationComparisonResume());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseDamageAccumulatesWithinTurnTest,
	"TCG.Battle.Defense.DamageAccumulatesAcrossBattlesWithinTurn",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseDamageAccumulatesWithinTurnTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_PersistentAttacker"),
		2,
		6);
	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_PersistentDefender"),
		1,
		7);
	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		0,
		FGuid::NewGuid(),
		0);
	const FGuid DefenderId = AddBoardCard(
		*GameState,
		DefenderDefinition,
		1,
		0,
		FGuid::NewGuid(),
		0);
	if (!AttackerId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct both persistent-damage cards."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	const FName AttackerZone = ATCG_GameState::GetFieldZoneId(0, 0);
	const FName DefenderZone = ATCG_GameState::GetFieldZoneId(1, 0);
	TestTrue(
		TEXT("The first battle resolves"),
		GameState->ResolveBattleBetweenZones(AttackerZone, DefenderZone));
	TestEqual(
		TEXT("The attacker's DEF retains the first retaliation damage"),
		GameState->GetCurrentDefense(AttackerId),
		5);
	TestEqual(
		TEXT("The defender's DEF retains the first attack damage"),
		GameState->GetCurrentDefense(DefenderId),
		5);

	TestTrue(
		TEXT("The second battle resolves"),
		GameState->ResolveBattleBetweenZones(AttackerZone, DefenderZone));
	TestEqual(
		TEXT("Retaliation damage accumulates across battles"),
		GameState->GetCurrentDefense(AttackerId),
		4);
	TestEqual(
		TEXT("Attack damage accumulates across battles"),
		GameState->GetCurrentDefense(DefenderId),
		3);
	const FTCGCardInstance* DefenderAfter = GameState->FindCardInstance(DefenderId);
	TestEqual(
		TEXT("Accumulated damage does not change the printed DEF baseline"),
		DefenderAfter ? DefenderAfter->BaseDefense : INDEX_NONE,
		7);
	TestTrue(
		TEXT("A card with accumulated DEF remaining stays on the board for the turn"),
		DefenderAfter && DefenderAfter->Location == ETCGCardLocation::Board);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseOneSidedLethalDestroysDefendingStackTest,
	"TCG.Battle.Defense.OneSidedLethalDestroysDefendingStack",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseOneSidedLethalDestroysDefendingStackTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_LethalAttacker"),
		5,
		6);
	UTCG_CardDefinition* MaterialDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_Material"),
		1,
		1);
	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_ExactDefense"),
		1,
		5);

	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		0,
		FGuid::NewGuid(),
		0);
	const FGuid DefenderStackId = FGuid::NewGuid();
	const FGuid MaterialId = AddBoardCard(
		*GameState,
		MaterialDefinition,
		1,
		0,
		DefenderStackId,
		0);
	const FGuid DefenderId = AddBoardCard(
		*GameState,
		DefenderDefinition,
		1,
		0,
		DefenderStackId,
		1);
	if (!AttackerId.IsValid() || !MaterialId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct the lethal battle stack."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("Exact lethal damage resolves"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));

	const FTCGCardInstance* AttackerAfter = GameState->FindCardInstance(AttackerId);
	const FTCGCardInstance* DefenderAfter = GameState->FindCardInstance(DefenderId);
	const FTCGCardInstance* MaterialAfter = GameState->FindCardInstance(MaterialId);
	TestTrue(
		TEXT("The attacker stays on the board after surviving retaliation"),
		AttackerAfter && AttackerAfter->Location == ETCGCardLocation::Board);
	TestEqual(
		TEXT("The surviving attacker still takes the defender's retaliation damage"),
		GameState->GetCurrentDefense(AttackerId),
		5);
	TestTrue(
		TEXT("A defender reduced to exactly zero DEF dies"),
		DefenderAfter && DefenderAfter->Location == ETCGCardLocation::Graveyard);
	TestEqual(
		TEXT("Lethal battle damage records zero remaining DEF"),
		GameState->GetCurrentDefense(DefenderId),
		0);
	TestTrue(
		TEXT("The destroyed Unit's material follows its stack to the graveyard"),
		MaterialAfter && MaterialAfter->Location == ETCGCardLocation::Graveyard);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseInheritedDestroyedUnitByBattleTriggerTest,
	"TCG.Battle.Defense.InheritedDestroyedUnitByBattleTrigger",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseInheritedDestroyedUnitByBattleTriggerTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* EssenceDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_InheritedDestroyerEssence"),
		1,
		2);
	FTCGCardEffectRef DestroyerEffect;
	DestroyerEffect.Trigger = ETCGEffectTrigger::OnDestroyedUnitByBattle;
	DestroyerEffect.EffectId = TEXT("DefenseTest_InheritedDestroyerBoost");
	FTCGEffectStep BoostStep;
	BoostStep.StepType = ETCGEffectStepType::ModifyAttack;
	BoostStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	BoostStep.Value = 2;
	DestroyerEffect.Steps.Add(BoostStep);
	EssenceDefinition->Effects.Add(DestroyerEffect);
	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_InheritedDestroyerTop"),
		3,
		3);
	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_InheritedDestroyerTarget"),
		1,
		2);

	const FGuid AttackerStackId = FGuid::NewGuid();
	const FGuid EssenceId = AddBoardCard(
		*GameState, EssenceDefinition, 0, 0, AttackerStackId, 0);
	const FGuid AttackerId = AddBoardCard(
		*GameState, AttackerDefinition, 0, 0, AttackerStackId, 1);
	const FGuid DefenderId = AddBoardCard(
		*GameState, DefenderDefinition, 1, 0, FGuid::NewGuid(), 0);
	if (!EssenceId.IsValid() || !AttackerId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct the inherited destroyer-trigger battle."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(TEXT("The active Unit destroys the weaker defender"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));
	const FTCGCardInstance* Essence = GameState->FindCardInstance(EssenceId);
	const FTCGCardInstance* Attacker = GameState->FindCardInstance(AttackerId);
	const FTCGCardInstance* Defender = GameState->FindCardInstance(DefenderId);
	TestTrue(TEXT("The defender dies while the complete attacking stack survives"),
		Essence
			&& Attacker
			&& Defender
			&& Essence->Location == ETCGCardLocation::Board
			&& Attacker->Location == ETCGCardLocation::Board
			&& Defender->Location == ETCGCardLocation::Graveyard);
	TestTrue(TEXT("The Essence trigger boosts the active Unit, not its physical source"),
		Essence
			&& Attacker
			&& Essence->AttackModifier == 0
			&& Attacker->AttackModifier == 2
			&& GameState->GetFinalAttack(AttackerId) == 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseSimultaneousLethalDestroysBothStacksTest,
	"TCG.Battle.Defense.SimultaneousLethalDestroysBothStacks",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseSimultaneousLethalDestroysBothStacksTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_MutualLethalAttacker"),
		5,
		1);
	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_MutualLethalDefender"),
		1,
		5);
	UTCG_CardDefinition* MaterialDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_MutualLethalMaterial"),
		0,
		1);

	const FGuid AttackerStackId = FGuid::NewGuid();
	const FGuid AttackerMaterialId = AddBoardCard(
		*GameState,
		MaterialDefinition,
		0,
		0,
		AttackerStackId,
		0);
	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		0,
		AttackerStackId,
		1);
	const FGuid DefenderStackId = FGuid::NewGuid();
	const FGuid DefenderMaterialId = AddBoardCard(
		*GameState,
		MaterialDefinition,
		1,
		0,
		DefenderStackId,
		0);
	const FGuid DefenderId = AddBoardCard(
		*GameState,
		DefenderDefinition,
		1,
		0,
		DefenderStackId,
		1);
	if (!AttackerMaterialId.IsValid()
		|| !AttackerId.IsValid()
		|| !DefenderMaterialId.IsValid()
		|| !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct both mutually lethal stacks."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("The mutually lethal battle resolves"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));

	const FTCGCardInstance* AttackerAfter = GameState->FindCardInstance(AttackerId);
	const FTCGCardInstance* AttackerMaterialAfter = GameState->FindCardInstance(AttackerMaterialId);
	const FTCGCardInstance* DefenderAfter = GameState->FindCardInstance(DefenderId);
	const FTCGCardInstance* DefenderMaterialAfter = GameState->FindCardInstance(DefenderMaterialId);
	TestEqual(
		TEXT("The attacker reaches exactly zero DEF from retaliation"),
		GameState->GetCurrentDefense(AttackerId),
		0);
	TestEqual(
		TEXT("The defender reaches exactly zero DEF from the attack"),
		GameState->GetCurrentDefense(DefenderId),
		0);
	TestTrue(
		TEXT("The mutually destroyed attacker enters the graveyard"),
		AttackerAfter && AttackerAfter->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The attacker's material follows its stack to the graveyard"),
		AttackerMaterialAfter && AttackerMaterialAfter->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The mutually destroyed defender enters the graveyard"),
		DefenderAfter && DefenderAfter->Location == ETCGCardLocation::Graveyard);
	TestTrue(
		TEXT("The defender's material follows its stack to the graveyard"),
		DefenderMaterialAfter && DefenderMaterialAfter->Location == ETCGCardLocation::Graveyard);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseBattleDestructionPreventionSavesRetaliatingAttackerTest,
	"TCG.Battle.Defense.BattleDestructionPreventionSavesRetaliatingAttacker",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseBattleDestructionPreventionSavesRetaliatingAttackerTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_PreventedAttacker"),
		2,
		1);
	FTCGCardEffectRef PreventDestructionEffect;
	PreventDestructionEffect.Trigger =
		ETCGEffectTrigger::OnWouldBeDestroyedByBattle;
	PreventDestructionEffect.EffectId =
		TEXT("DefenseTest_PreventBattleDestruction");
	FTCGEffectStep PreventDestructionStep;
	PreventDestructionStep.StepType =
		ETCGEffectStepType::PreventBattleDestruction;
	PreventDestructionEffect.Steps.Add(PreventDestructionStep);
	AttackerDefinition->Effects.Add(PreventDestructionEffect);

	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_DestructionPreventionDefender"),
		1,
		4);
	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		0,
		FGuid::NewGuid(),
		0);
	const FGuid DefenderId = AddBoardCard(
		*GameState,
		DefenderDefinition,
		1,
		0,
		FGuid::NewGuid(),
		0);
	if (!AttackerId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to construct the battle-destruction prevention test."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("Lethal retaliation with a replacement resolves"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 0),
			ATCG_GameState::GetFieldZoneId(1, 0)));
	const FTCGCardInstance* AttackerAfter =
		GameState->FindCardInstance(AttackerId);
	TestTrue(
		TEXT("Battle-destruction prevention keeps the attacker on the field"),
		AttackerAfter && AttackerAfter->Location == ETCGCardLocation::Board);
	TestEqual(
		TEXT("The prevented attacker remains at one current DEF"),
		GameState->GetCurrentDefense(AttackerId),
		1);
	TestEqual(
		TEXT("The defender still takes the already-determined attack damage"),
		GameState->GetCurrentDefense(DefenderId),
		2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefenseResetsWhenCardReentersPlayTest,
	"TCG.Battle.Defense.ResetsWhenCardReentersPlay",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefenseResetsWhenCardReentersPlayTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* Definition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_Reentry"),
		3,
		7);
	FTCGCardInstance* Card = GameState->AddCardInstanceFromDefinition(
		Definition,
		0,
		ETCGCardLocation::Hand);
	if (!Card)
	{
		AddError(TEXT("Unable to create the re-entry card."));
		return false;
	}

	const FGuid CardId = Card->CardInstanceId;
	const FName FirstZone = ATCG_GameState::GetFieldZoneId(0, 0);
	TestTrue(
		TEXT("The card can enter play as a new stack"),
		GameState->PlaceCardAsNewStack(CardId, FirstZone));
	Card = GameState->FindCardInstance(CardId);
	if (!Card)
	{
		AddError(TEXT("The re-entry card disappeared after placement."));
		return false;
	}
	Card->CurrentDefense = 2;
	TestTrue(TEXT("A Burn stack can be applied before the card leaves play"),
		GameState->ApplyBurnToCard(CardId, 2, 1));
	Card->GrantedBurnAdjacentAlliesOnDeathTurns = 2;
	const FGuid FirstStackId = Card->StackId;
	TestTrue(
		TEXT("The damaged stack can leave the board"),
		GameState->MoveStackToLocation(
			FirstStackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect));
	TestEqual(
		TEXT("Moving out of play does not silently rewrite the damage snapshot"),
		GameState->GetCurrentDefense(CardId),
		2);

	TestTrue(
		TEXT("A card effect can play the card into an empty zone again"),
		GameState->PlaySourceCardToEmptyZone(
			CardId,
			ATCG_GameState::GetFieldZoneId(0, 1)));
	TestEqual(
		TEXT("Re-entering play restores printed base DEF"),
		GameState->GetCurrentDefense(CardId),
		7);
	Card = GameState->FindCardInstance(CardId);
	TestTrue(
		TEXT("Re-entering play clears Burn and runtime On Death status"),
		Card
			&& Card->BurnStacks.IsEmpty()
			&& Card->BurnTickSerial == 0
			&& Card->LastBurnTickDamage == 0
			&& Card->BurnRemainingTurns == 0
			&& Card->BurnAppliedPlacementStepIndex == INDEX_NONE
			&& Card->GrantedBurnAdjacentAlliesOnDeathTurns == 0);
	if (!Card)
	{
		return false;
	}

	Card->CurrentDefense = 4;
	GameState->ActionTurnSerial = GameState->PlacementStepIndex + 17;
	TestTrue(TEXT("A Burn stack can be reapplied after re-entry"),
		GameState->ApplyBurnToCard(CardId, 3, 2));
	Card->GrantedBurnAdjacentAlliesOnDeathTurns = 2;
	TestTrue(
		TEXT("Relocating the active Unit to another empty zone succeeds"),
		GameState->PlaySourceCardToEmptyZone(
			CardId,
			ATCG_GameState::GetFieldZoneId(0, 2)));
	Card = GameState->FindCardInstance(CardId);
	TestTrue(
		TEXT("Board-to-Board relocation preserves the active Unit's runtime state"),
		Card
			&& Card->CurrentDefense == 4
			&& Card->BurnStacks.Num() == 1
			&& Card->BurnStacks[0].DamagePerTick == 2
			&& Card->BurnStacks[0].RemainingTurns == 3
			&& Card->LastBurnTickDamage == 0
			&& Card->BurnRemainingTurns == 3
			&& Card->BurnAppliedPlacementStepIndex
				== GameState->ActionTurnSerial
			&& Card->GrantedBurnAdjacentAlliesOnDeathTurns == 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDefensePrintedOnDeathUsesFormerLaneAfterDestructionTest,
	"TCG.Battle.Defense.PrintedOnDeathUsesFormerLaneAfterDestruction",
	TCGDefenseBattleTests::TestFlags)

bool FTCGDefensePrintedOnDeathUsesFormerLaneAfterDestructionTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGDefenseBattleTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_LastSparkTarget"),
		3,
		4);
	UTCG_CardDefinition* MartyrDefinition = AddDefinition(
		*GameState,
		TEXT("DefenseTest_LastSparkMartyr"),
		1,
		3);

	FTCGCardEffectRef LastSparkEffect;
	LastSparkEffect.Trigger = ETCGEffectTrigger::OnDestroyed;
	LastSparkEffect.EffectId = TEXT("DefenseTest_LastSpark");
	LastSparkEffect.bUseSourceFilter = true;
	LastSparkEffect.SourceFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	LastSparkEffect.SourceFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	LastSparkEffect.SourceFilter.bRequireTopCard = false;

	FTCGEffectStep SelectAdjacentEnemyStep;
	SelectAdjacentEnemyStep.StepType = ETCGEffectStepType::SelectTarget;
	SelectAdjacentEnemyStep.TargetMode = ETCGEffectTargetMode::Opponent;
	SelectAdjacentEnemyStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
	SelectAdjacentEnemyStep.Timing = ETCGEffectStepTiming::ActivationTarget;
	SelectAdjacentEnemyStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
	SelectAdjacentEnemyStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
	SelectAdjacentEnemyStep.TargetFilter.bRequireTopCard = true;
	SelectAdjacentEnemyStep.TargetFilter.bRequireAdjacentToSourceZone = true;
	LastSparkEffect.Steps.Add(SelectAdjacentEnemyStep);

	FTCGEffectStep ApplyBurnStep;
	ApplyBurnStep.StepType = ETCGEffectStepType::ApplyBurn;
	ApplyBurnStep.TargetMode = ETCGEffectTargetMode::SelectedTarget;
	ApplyBurnStep.SelectedTargetStepIndex = 0;
	ApplyBurnStep.Value = 2;
	LastSparkEffect.Steps.Add(ApplyBurnStep);
	MartyrDefinition->Effects.Add(LastSparkEffect);

	// Player 0 lane 1 directly faces Player 1 lane 2. The surviving attacker is
	// therefore a legal adjacent enemy relative to the Martyr's former lane.
	const FGuid AttackerId = AddBoardCard(
		*GameState,
		AttackerDefinition,
		0,
		1,
		FGuid::NewGuid(),
		0);
	const FGuid MartyrId = AddBoardCard(
		*GameState,
		MartyrDefinition,
		1,
		2,
		FGuid::NewGuid(),
		0);
	if (!AttackerId.IsValid() || !MartyrId.IsValid())
	{
		AddError(TEXT("Unable to construct the printed On Death battle test."));
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Battle);
	TestTrue(
		TEXT("The lethal battle reaches the destruction trigger window"),
		GameState->ResolveBattleBetweenZones(
			ATCG_GameState::GetFieldZoneId(0, 1),
			ATCG_GameState::GetFieldZoneId(1, 2)));
	const FTCGCardInstance* MartyrAfter = GameState->FindCardInstance(MartyrId);
	TestTrue(
		TEXT("The printed On Death source reaches its authored graveyard location"),
		MartyrAfter && MartyrAfter->Location == ETCGCardLocation::Graveyard);
	TestFalse(
		TEXT("The sole surviving adjacent enemy is declared automatically"),
		GameState->PendingEffectTargetChoice.bIsPending);

	const FTCGCardInstance* AttackerAfter = GameState->FindCardInstance(AttackerId);
	TestTrue(
		TEXT("Last Spark applies two turns of Burn to the forced adjacent enemy"),
		AttackerAfter
			&& AttackerAfter->BurnDamagePerTick == 1
			&& AttackerAfter->BurnRemainingTurns == 2);
	TestFalse(
		TEXT("Resolving Last Spark clears the activation target choice"),
		GameState->HasAnyPendingEffectChoice());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
