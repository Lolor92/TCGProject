#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardTypes.h"
#include "Cards/TCG_CardDefinition.h"
#include "GameState/TCG_GameState.h"
#include "Tests/AutomationCommon.h"

namespace TCGFourZoneBoardTests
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

	FGuid AddBoardUnit(
		ATCG_GameState& GameState,
		const FName DefinitionId,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex)
	{
		FTCGCardInstance& Card = GameState.AddCardInstance(
			DefinitionId,
			ETCGCardElement::Fire,
			1,
			OwnerPlayerIndex,
			ETCGCardLocation::Board,
			0,
			2);
		Card.ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card.StackId = FGuid::NewGuid();
		Card.StackIndex = 0;
		Card.LocationIndex = 0;
		return Card.CardInstanceId;
	}

	UTCG_CardDefinition* AddTauntDefinition(
		ATCG_GameState& GameState,
		const FName DefinitionId)
	{
		UTCG_CardDefinition* Definition = NewObject<UTCG_CardDefinition>(&GameState);
		Definition->CardDefinitionId = DefinitionId;
		Definition->DisplayName = FText::FromName(DefinitionId);
		Definition->Element = ETCGCardElement::Earth;
		Definition->Cost = 2;
		Definition->BaseAttack = 1;
		Definition->BaseDefense = 5;

		FTCGCardEffectRef TauntEffect;
		TauntEffect.Trigger = ETCGEffectTrigger::None;
		TauntEffect.RulesText = FText::FromString(TEXT("Taunt."));
		FTCGEffectStep TauntStep;
		TauntStep.StepType = ETCGEffectStepType::Taunt;
		TauntStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		TauntEffect.Steps.Add(TauntStep);
		Definition->Effects.Add(TauntEffect);
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFourZonePlacementBoundsTest,
	"TCG.Board.FourZones.PlacementBounds",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGFourZonePlacementBoundsTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	TestEqual(TEXT("The board exposes four field zones per player"),
		ATCG_GameState::FieldZoneCount,
		4);

	const FName LastLegalZoneId = ATCG_GameState::GetFieldZoneId(0, 3);
	const FName FirstIllegalZoneId = ATCG_GameState::GetFieldZoneId(0, 4);
	TestTrue(TEXT("Field index 3 is a Player 0 field zone"),
		GameState->IsFieldZoneForPlayer(LastLegalZoneId, 0));
	TestFalse(TEXT("Field index 4 is outside Player 0's field"),
		GameState->IsFieldZoneForPlayer(FirstIllegalZoneId, 0));
	TestTrue(TEXT("Placement accepts field index 3"),
		GameState->CanPlayerPlaceInFieldZone(0, 3));
	TestFalse(TEXT("Placement rejects field index 4"),
		GameState->CanPlayerPlaceInFieldZone(0, 4));

	FTCGCardInstance& HandCard = GameState->AddCardInstance(
		TEXT("FourZonePlacementCard"),
		ETCGCardElement::Fire,
		1,
		0,
		ETCGCardLocation::Hand,
		0,
		2);
	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 0;
	GameState->SetCurrentTurnPlayer(0);
	TestTrue(TEXT("A Cost 0 hand card can legally target field index 3"),
		GameState->CanPlayerPlayCardToZone(
			0,
			HandCard.CardInstanceId,
			LastLegalZoneId));
	TestFalse(TEXT("A Cost 0 hand card cannot target field index 4"),
		GameState->CanPlayerPlayCardToZone(
			0,
			HandCard.CardInstanceId,
			FirstIllegalZoneId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFourZoneExactOppositeTargetingTest,
	"TCG.Battle.Targeting.FourZones.ExactOpposites",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGFourZoneExactOppositeTargetingTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	struct FOppositeCase
	{
		int32 AttackerFieldIndex;
		int32 DefenderFieldIndex;
		FGuid AttackerCardInstanceId;
		FGuid DefenderCardInstanceId;
	};

	TArray<FOppositeCase> Cases = {
		{0, 3, FGuid(), FGuid()},
		{1, 2, FGuid(), FGuid()},
		{2, 1, FGuid(), FGuid()},
		{3, 0, FGuid(), FGuid()}
	};

	for (FOppositeCase& Case : Cases)
	{
		Case.AttackerCardInstanceId = AddBoardUnit(
			*GameState,
			FName(*FString::Printf(
				TEXT("FourZoneAttacker_%d"),
				Case.AttackerFieldIndex)),
			0,
			Case.AttackerFieldIndex);
		Case.DefenderCardInstanceId = AddBoardUnit(
			*GameState,
			FName(*FString::Printf(
				TEXT("FourZoneDefender_%d"),
				Case.DefenderFieldIndex)),
			1,
			Case.DefenderFieldIndex);
		if (!Case.AttackerCardInstanceId.IsValid()
			|| !Case.DefenderCardInstanceId.IsValid())
		{
			AddError(TEXT("Unable to stage an exact-opposite targeting pair."));
			return false;
		}
	}

	for (const FOppositeCase& Case : Cases)
	{
		TArray<FGuid> LegalTargets;
		GameState->GetLegalBattleTargetsForAttacker(
			0,
			Case.AttackerCardInstanceId,
			LegalTargets);
		const FString Context = FString::Printf(
			TEXT("Attacker index %d selects exact opposite index %d"),
			Case.AttackerFieldIndex,
			Case.DefenderFieldIndex);
		TestTrue(*Context,
			LegalTargets.Contains(Case.DefenderCardInstanceId));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFourZoneAnyOpposingUnitTest,
	"TCG.Battle.Targeting.FourZones.AnyOpposingUnit",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGFourZoneAnyOpposingUnitTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	// Attacker index 0 faces defender index 3. Both a nearby Unit and the Unit at
	// the far end of the opposing field must remain selectable.
	const FGuid AttackerId = AddBoardUnit(
		*GameState,
		TEXT("FourZoneAnyTargetAttacker"),
		0,
		0);
	const FGuid FarDefenderId = AddBoardUnit(
		*GameState,
		TEXT("FourZoneFarDefender"),
		1,
		0);
	const FGuid NearDefenderId = AddBoardUnit(
		*GameState,
		TEXT("FourZoneNearDefender"),
		1,
		2);
	if (!AttackerId.IsValid()
		|| !NearDefenderId.IsValid()
		|| !FarDefenderId.IsValid())
	{
		AddError(TEXT("Unable to stage the unrestricted-targeting fixture."));
		return false;
	}

	TArray<FGuid> LegalTargets;
	GameState->GetLegalBattleTargetsForAttacker(0, AttackerId, LegalTargets);
	TestEqual(TEXT("Every opposing Unit is selectable regardless of distance"),
		LegalTargets.Num(),
		2);
	TestTrue(TEXT("The nearby opposing Unit is legal"),
		LegalTargets.Contains(NearDefenderId));
	TestTrue(TEXT("The far opposing Unit is legal"),
		LegalTargets.Contains(FarDefenderId));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFourZoneCompleteOpponentFieldTest,
	"TCG.Battle.Targeting.FourZones.CompleteOpponentField",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGFourZoneCompleteOpponentFieldTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	// Player 0 index 1 faces Player 1 index 2, but all four occupied opponent
	// zones are legal targets rather than only the facing/adjacent zones.
	const FGuid AttackerId = AddBoardUnit(
		*GameState, TEXT("CompleteFieldAttacker"), 0, 1);
	const FGuid FarId = AddBoardUnit(
		*GameState, TEXT("CompleteFieldFar"), 1, 0);
	const FGuid LeftId = AddBoardUnit(
		*GameState, TEXT("CompleteFieldLeft"), 1, 1);
	const FGuid FrontId = AddBoardUnit(
		*GameState, TEXT("CompleteFieldFront"), 1, 2);
	const FGuid RightId = AddBoardUnit(
		*GameState, TEXT("CompleteFieldRight"), 1, 3);

	TArray<FGuid> LegalTargets;
	GameState->GetLegalBattleTargetsForAttacker(0, AttackerId, LegalTargets);
	TestEqual(TEXT("All four opposing Units are selectable"),
		LegalTargets.Num(), 4);
	TestTrue(TEXT("The farthest opposing Unit is legal"),
		LegalTargets.Contains(FarId));
	TestTrue(TEXT("The Unit left of the facing Unit is legal"),
		LegalTargets.Contains(LeftId));
	TestTrue(TEXT("The directly facing Unit is legal"),
		LegalTargets.Contains(FrontId));
	TestTrue(TEXT("The Unit right of the facing Unit is legal"),
		LegalTargets.Contains(RightId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGFourZoneSparseOpponentFieldTest,
	"TCG.Battle.Targeting.FourZones.SparseOpponentField",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGFourZoneSparseOpponentFieldTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	// Empty zones between an attacker and opposing Units do not restrict which of
	// those Units the player can target.
	const FGuid AttackerId = AddBoardUnit(
		*GameState, TEXT("FallbackAttacker"), 0, 0);
	const FGuid NearestId = AddBoardUnit(
		*GameState, TEXT("FallbackNearest"), 1, 1);
	const FGuid FarId = AddBoardUnit(
		*GameState, TEXT("FallbackFar"), 1, 0);

	TArray<FGuid> LegalTargets;
	GameState->GetLegalBattleTargetsForAttacker(0, AttackerId, LegalTargets);
	TestEqual(TEXT("Both opposing Units are selectable across empty zones"),
		LegalTargets.Num(), 2);
	TestTrue(TEXT("The nearer opposing Unit is legal"),
		LegalTargets.Contains(NearestId));
	TestTrue(TEXT("The farther opposing Unit is also legal"),
		LegalTargets.Contains(FarId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGTauntColumnRestrictionTest,
	"TCG.Battle.Targeting.Taunt.ColumnRestriction",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGTauntColumnRestrictionTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FName TauntDefinitionId(TEXT("ColumnTaunt"));
	AddTauntDefinition(*GameState, TauntDefinitionId);
	const FGuid TauntId = AddBoardUnit(
		*GameState, TauntDefinitionId, 1, 3);
	const FGuid NormalDefenderId = AddBoardUnit(
		*GameState, TEXT("ColumnTauntNormalDefender"), 1, 1);
	const FGuid DirectAttackerId = AddBoardUnit(
		*GameState, TEXT("ColumnTauntDirectAttacker"), 0, 0);
	const FGuid AdjacentAttackerId = AddBoardUnit(
		*GameState, TEXT("ColumnTauntAdjacentAttacker"), 0, 1);
	const FGuid OutsideAttackerId = AddBoardUnit(
		*GameState, TEXT("ColumnTauntOutsideAttacker"), 0, 2);

	auto TestForcedToTaunt = [this, GameState, TauntId, NormalDefenderId](
		const TCHAR* Context,
		const FGuid& AttackerId)
	{
		TArray<FGuid> LegalTargets;
		GameState->GetLegalBattleTargetsForAttacker(0, AttackerId, LegalTargets);
		TestEqual(*FString::Printf(TEXT("%s has exactly one legal target"), Context),
			LegalTargets.Num(), 1);
		TestTrue(*FString::Printf(TEXT("%s must choose the Taunt Unit"), Context),
			LegalTargets.Contains(TauntId));
		TestFalse(*FString::Printf(TEXT("%s cannot bypass Taunt"), Context),
			LegalTargets.Contains(NormalDefenderId));
	};

	TestForcedToTaunt(TEXT("A directly opposing attacker"), DirectAttackerId);
	TestForcedToTaunt(TEXT("An attacker in an adjacent column"), AdjacentAttackerId);

	TArray<FGuid> OutsideTargets;
	GameState->GetLegalBattleTargetsForAttacker(0, OutsideAttackerId, OutsideTargets);
	TestEqual(TEXT("An attacker outside Taunt's reach remains unrestricted"),
		OutsideTargets.Num(), 2);
	TestTrue(TEXT("The out-of-range attacker may still voluntarily target Taunt"),
		OutsideTargets.Contains(TauntId));
	TestTrue(TEXT("The out-of-range attacker may target another Unit"),
		OutsideTargets.Contains(NormalDefenderId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMultipleInheritedTauntTargetsTest,
	"TCG.Battle.Targeting.Taunt.MultipleAndInherited",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGMultipleInheritedTauntTargetsTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	const FName TauntDefinitionId(TEXT("InheritedTauntMaterial"));
	AddTauntDefinition(*GameState, TauntDefinitionId);
	const FGuid AttackerId = AddBoardUnit(
		*GameState, TEXT("MultipleTauntAttacker"), 0, 1);
	const FGuid MaterialTauntId = AddBoardUnit(
		*GameState, TauntDefinitionId, 1, 1);
	const FGuid ActiveTopId = AddBoardUnit(
		*GameState, TEXT("InheritedTauntActiveTop"), 1, 1);
	FTCGCardInstance* MaterialTaunt = GameState->FindCardInstance(MaterialTauntId);
	FTCGCardInstance* ActiveTop = GameState->FindCardInstance(ActiveTopId);
	if (!MaterialTaunt || !ActiveTop)
	{
		AddError(TEXT("Unable to stage the inherited Taunt stack."));
		return false;
	}
	ActiveTop->StackId = MaterialTaunt->StackId;
	ActiveTop->StackIndex = 1;

	const FGuid PrintedTauntId = AddBoardUnit(
		*GameState, TauntDefinitionId, 1, 2);
	const FGuid NormalDefenderId = AddBoardUnit(
		*GameState, TEXT("MultipleTauntNormalDefender"), 1, 3);

	TArray<FGuid> LegalTargets;
	GameState->GetLegalBattleTargetsForAttacker(0, AttackerId, LegalTargets);
	TestEqual(TEXT("Both applicable Taunt Units remain valid choices"),
		LegalTargets.Num(), 2);
	TestTrue(TEXT("Taunt inherited from a material applies to the active Unit"),
		LegalTargets.Contains(ActiveTopId));
	TestTrue(TEXT("A printed applicable Taunt remains selectable"),
		LegalTargets.Contains(PrintedTauntId));
	TestFalse(TEXT("A non-Taunt Unit is excluded while applicable Taunts exist"),
		LegalTargets.Contains(NormalDefenderId));
	TestFalse(TEXT("The underlying material is never itself a battle target"),
		LegalTargets.Contains(MaterialTauntId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGAttackTurnPlayedEligibilityTest,
	"TCG.Battle.AttackEligibility.TurnPlayedAndExceptions",
	TCGFourZoneBoardTests::TestFlags)

bool FTCGAttackTurnPlayedEligibilityTest::RunTest(const FString& Parameters)
{
	using namespace TCGFourZoneBoardTests;
	(void)Parameters;

	FScopedTestGameState Fixture;
	ATCG_GameState* GameState = Fixture.Create(*this);
	if (!GameState)
	{
		return false;
	}

	GameState->SetPhase(ETCGMatchPhase::Placement);
	GameState->PlacementStepIndex = 0;
	GameState->SetCurrentTurnPlayer(0);
	GameState->ActionTurnSerial = 7;
	AddBoardUnit(*GameState, TEXT("AttackEligibilityTarget"), 1, 0);

	const FGuid ReadyId = AddBoardUnit(
		*GameState, TEXT("PreviouslyPlayedAttacker"), 0, 0);
	const FGuid FreshId = AddBoardUnit(
		*GameState, TEXT("FreshAttacker"), 0, 1);
	const FGuid GrantedId = AddBoardUnit(
		*GameState, TEXT("GrantedFreshAttacker"), 0, 2);
	GameState->FindCardInstance(ReadyId)->EnteredFieldActionTurnSerial = 6;
	GameState->FindCardInstance(FreshId)->EnteredFieldActionTurnSerial = 7;
	GameState->FindCardInstance(GrantedId)->EnteredFieldActionTurnSerial = 7;
	GameState->FindCardInstance(GrantedId)->bGrantedCanAttackTurnPlayed = true;

	TestTrue(TEXT("A Unit played before the active action turn can attack"),
		GameState->CanCardAttackThisTurn(0, ReadyId));
	TestFalse(TEXT("A Unit played during the active action turn cannot attack"),
		GameState->CanCardAttackThisTurn(0, FreshId));
	TestTrue(TEXT("A runtime-granted exception lets a freshly played Unit attack"),
		GameState->CanCardAttackThisTurn(0, GrantedId));

	FTCGCardEffectRef PrintedPermission;
	PrintedPermission.Trigger = ETCGEffectTrigger::None;
	FTCGEffectStep PermissionStep;
	PermissionStep.StepType = ETCGEffectStepType::CanAttackTurnPlayed;
	PermissionStep.TargetMode = ETCGEffectTargetMode::SourceCard;
	PrintedPermission.Steps.Add(PermissionStep);

	UTCG_CardDefinition* PermissionDefinition =
		NewObject<UTCG_CardDefinition>(GameState);
	PermissionDefinition->CardDefinitionId = TEXT("PrintedFreshAttackPermission");
	PermissionDefinition->Element = ETCGCardElement::Fire;
	PermissionDefinition->Cost = 1;
	PermissionDefinition->BaseAttack = 1;
	PermissionDefinition->BaseDefense = 2;
	PermissionDefinition->Effects.Add(PrintedPermission);
	GameState->DebugCardDefinitions.Add(PermissionDefinition);

	FTCGCardInstance* PrintedPermissionCard =
		GameState->AddCardInstanceFromDefinition(
			PermissionDefinition,
			0,
			ETCGCardLocation::Board);
	if (!PrintedPermissionCard)
	{
		AddError(TEXT("Unable to create the printed attack-permission Unit."));
		return false;
	}
	PrintedPermissionCard->ZoneId = ATCG_GameState::GetFieldZoneId(0, 3);
	PrintedPermissionCard->StackId = FGuid::NewGuid();
	PrintedPermissionCard->StackIndex = 0;
	PrintedPermissionCard->LocationIndex = 0;
	PrintedPermissionCard->EnteredFieldActionTurnSerial = 7;
	TestTrue(TEXT("An inherited-capable passive lets a freshly played Unit attack"),
		GameState->CanCardAttackThisTurn(
			0,
			PrintedPermissionCard->CardInstanceId));
	return true;
}

#endif
