#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cards/TCG_CardDefinition.h"
#include "Engine/World.h"
#include "GameState/TCG_GameState.h"
#include "GameState/TCG_PresentationConstants.h"
#include "PlayerController/TCG_PlayerController.h"
#include "Tests/AutomationCommon.h"
#include "Visual/TCG_CardVisualActor.h"

namespace TCGBattlePresentationQueueTests
{
	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext
		| EAutomationTestFlags::EngineFilter;

	struct FScopedTestWorld
	{
		~FScopedTestWorld()
		{
			TestWorld.DestroyTestWorld(true);
		}

		UWorld* Create(FAutomationTestBase& Test)
		{
			if (!TestWorld.CreateTestWorld(EWorldType::Game))
			{
				Test.AddError(TEXT("Unable to create the temporary TCG test world."));
				TestWorld.ForwardErrorMessages(&Test);
				return nullptr;
			}
			return TestWorld.GetTestWorld();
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
		Definition->DisplayName = FText::FromName(CardDefinitionId);
		Definition->Element = ETCGCardElement::Fire;
		Definition->BaseAttack = Attack;
		Definition->BaseDefense = Defense;
		Definition->Cost = 1;
		GameState.DebugCardDefinitions.Add(Definition);
		return Definition;
	}

	FTCGCardInstance* AddBoardCard(
		ATCG_GameState& GameState,
		const UTCG_CardDefinition* Definition,
		const int32 OwnerPlayerIndex,
		const int32 FieldIndex,
		const FGuid& StackId)
	{
		FTCGCardInstance* Card = GameState.AddCardInstanceFromDefinition(
			Definition,
			OwnerPlayerIndex,
			ETCGCardLocation::Board);
		if (!Card)
		{
			return nullptr;
		}

		Card->ZoneId = ATCG_GameState::GetFieldZoneId(
			OwnerPlayerIndex,
			FieldIndex);
		Card->StackId = StackId;
		Card->StackIndex = 0;
		return Card;
	}

	bool ContainsStatSnapshot(
		const FTCGCardPresentationEvent& Event,
		const FGuid& CardInstanceId,
		const int32 ExpectedPreviousDefense)
	{
		return Event.StatChanges.ContainsByPredicate(
			[&](const FTCGCardStatChangePresentationSnapshot& Snapshot)
			{
				return Snapshot.CardInstanceId == CardInstanceId
					&& Snapshot.PreviousDefense == ExpectedPreviousDefense
					&& Snapshot.Defense == 0;
			});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGLethalAttackerPreservesImpactOrientationTest,
	"TCG.UI.Presentation.LethalAttackerPreservesImpactOrientation",
	TCGBattlePresentationQueueTests::TestFlags)

bool FTCGLethalAttackerPreservesImpactOrientationTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGBattlePresentationQueueTests;
	(void)Parameters;

	FScopedTestWorld Fixture;
	UWorld* World = Fixture.Create(*this);
	if (!World)
	{
		return false;
	}

	ATCG_CardVisualActor* Attacker = World->SpawnActor<ATCG_CardVisualActor>();
	if (!Attacker)
	{
		AddError(TEXT("Unable to spawn the attacker presentation fixture."));
		return false;
	}

	// The lightweight test world does not dispatch BeginPlay automatically. Do it
	// explicitly before enabling the actor's one-shot presentation tick.
	Attacker->DispatchBeginPlay();

	Attacker->SetActorLocationAndRotation(
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		false,
		nullptr,
		ETeleportType::TeleportPhysics);
	const FVector DefenderLocation(1000.0f, 0.0f, 0.0f);
	Attacker->PlayAttackPresentation(DefenderLocation, 1.0f, false);
	for (int32 TickIndex = 0; TickIndex < 5; ++TickIndex)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.10f);
	}

	const FVector ImpactLocation = Attacker->GetActorLocation();
	const FRotator ImpactRotation = Attacker->GetActorRotation();
	const float ImpactFaceRotation =
		Attacker->GetCurrentScreenFaceRotationDegrees();
	TestTrue(
		TEXT("The attacker stops at the fixed defender-relative impact gap"),
		FMath::IsNearlyEqual(
			FVector::Dist2D(ImpactLocation, DefenderLocation),
			TCGPresentationTiming::BattleAttackImpactStopDistance,
			0.1f));
	TestTrue(
		TEXT("The attacker is perpendicular at impact"),
		FMath::Abs(FMath::FindDeltaAngleDegrees(ImpactRotation.Yaw, -90.0f)) < 0.1f);
	TestTrue(
		TEXT("The screen-space card face matches the perpendicular actor"),
		FMath::Abs(FMath::FindDeltaAngleDegrees(ImpactFaceRotation, -90.0f)) < 0.1f);

	Attacker->PlayDeathPresentationFromCurrentTransform(0.50f);
	TestTrue(
		TEXT("Starting death does not move the attacker away from collision"),
		FVector::Dist(Attacker->GetActorLocation(), ImpactLocation) < 0.1f);
	TestTrue(
		TEXT("Starting death does not restore the board rotation"),
		FMath::Abs(FMath::FindDeltaAngleDegrees(
			Attacker->GetActorRotation().Yaw,
			ImpactRotation.Yaw)) < 0.1f);
	TestTrue(
		TEXT("Starting death retains the impact face angle"),
		FMath::Abs(FMath::FindDeltaAngleDegrees(
			Attacker->GetCurrentScreenFaceRotationDegrees(),
			ImpactFaceRotation)) < 0.1f);

	for (int32 TickIndex = 0; TickIndex < 6; ++TickIndex)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, 0.10f);
	}
	TestFalse(
		TEXT("The death presentation completes normally"),
		Attacker->IsPresentationAnimating());
	TestTrue(
		TEXT("The fractured card keeps its impact angle until grave travel owns it"),
		FMath::Abs(FMath::FindDeltaAngleDegrees(
			Attacker->GetCurrentScreenFaceRotationDegrees(),
			ImpactFaceRotation)) < 0.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGDeferredDuplicateBattleFinishDrainsTest,
	"TCG.UI.Presentation.DeferredDuplicateBattleFinishDrains",
	TCGBattlePresentationQueueTests::TestFlags)

bool FTCGDeferredDuplicateBattleFinishDrainsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TCGBattlePresentationQueueTests::FScopedTestWorld Fixture;
	UWorld* World = Fixture.Create(*this);
	if (!World)
	{
		return false;
	}

	ATCG_PlayerController* Controller = World->SpawnActor<ATCG_PlayerController>();
	if (!Controller)
	{
		AddError(TEXT("Unable to spawn ATCG_PlayerController."));
		return false;
	}

	Controller->bBattlePresentationActive = true;
	Controller->bLocalBattleMotionHoldActive = true;
	Controller->ClientFinishBattlePresentation_Implementation();
	Controller->ClientFinishBattlePresentation_Implementation();

	TestEqual(
		TEXT("Two reliable Finish messages are retained while local motion is busy"),
		Controller->DeferredBattlePresentationCommands.Num(),
		2);
	TestTrue(
		TEXT("Presentation remains active until the local motion hold releases"),
		Controller->bBattlePresentationActive);

	Controller->bLocalBattleMotionHoldActive = false;
	Controller->TryContinueDeferredBattlePresentation();
	TestEqual(
		TEXT("The first dequeued Finish commits instead of rotating behind the second"),
		Controller->DeferredBattlePresentationCommands.Num(),
		1);
	TestFalse(
		TEXT("A dequeued Finish clears the resolving presentation state"),
		Controller->bBattlePresentationActive);

	Controller->TryContinueDeferredBattlePresentation();
	TestEqual(
		TEXT("The duplicate Finish drains harmlessly"),
		Controller->DeferredBattlePresentationCommands.Num(),
		0);
	TestFalse(
		TEXT("Duplicate cleanup is idempotent"),
		Controller->bBattlePresentationActive);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGReplicatedPublicPileMovementDefersBoardActorTest,
	"TCG.UI.Presentation.ReplicatedPublicPileMovementDefersBoardActor",
	TCGBattlePresentationQueueTests::TestFlags)

bool FTCGReplicatedPublicPileMovementDefersBoardActorTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGBattlePresentationQueueTests;
	(void)Parameters;

	FScopedTestWorld Fixture;
	UWorld* World = Fixture.Create(*this);
	if (!World)
	{
		return false;
	}

	ATCG_PlayerController* Controller = World->SpawnActor<ATCG_PlayerController>();
	ATCG_CardVisualActor* CardActor = World->SpawnActor<ATCG_CardVisualActor>();
	if (!Controller || !CardActor)
	{
		AddError(TEXT("Unable to spawn replicated-movement presentation fixtures."));
		return false;
	}

	const FGuid CardInstanceId = FGuid::NewGuid();
	FTCGCardWidgetData BoardCardData;
	BoardCardData.CardInstanceId = CardInstanceId;
	BoardCardData.bIsOnBoard = true;
	BoardCardData.bIsTopCard = true;
	CardActor->SetCardData(BoardCardData);
	Controller->CardVisualActors.Add(CardInstanceId, CardActor);

	FTCGCardInstance ReplicatedCard;
	ReplicatedCard.CardInstanceId = CardInstanceId;
	ReplicatedCard.Location = ETCGCardLocation::Graveyard;

	TestTrue(
		TEXT("A replicated public-pile destination defers an existing board actor"),
		Controller->ShouldDeferReplicatedPublicPileMovement(ReplicatedCard));
	TestTrue(
		TEXT("The cross-channel bridge pins the card identity"),
		Controller->ReplicatedMovementDeferredCardIds.Contains(CardInstanceId));

	// Once established, the bridge remains sticky until the reliable CardMoved cue
	// takes ownership, even if an intermediate presentation refreshes widget data.
	BoardCardData.bIsOnBoard = false;
	CardActor->SetCardData(BoardCardData);
	TestTrue(
		TEXT("Repeated reconciliation cannot release the bridge early"),
		Controller->ShouldDeferReplicatedPublicPileMovement(ReplicatedCard));

	Controller->ReplicatedMovementDeferredCardIds.Remove(CardInstanceId);
	Controller->MovementPresentationOwnedCardIds.Add(CardInstanceId);
	TestFalse(
		TEXT("Movement ownership supersedes the pre-RPC bridge"),
		Controller->ShouldDeferReplicatedPublicPileMovement(ReplicatedCard));
	TestFalse(
		TEXT("Movement ownership cannot recreate a redundant deferred pin"),
		Controller->ReplicatedMovementDeferredCardIds.Contains(CardInstanceId));

	// Complete the ordered Board -> Graveyard cue. The production completion path
	// must stamp its destination before releasing movement ownership; otherwise the
	// next replicated-pile reconciliation sees the old bIsOnBoard widget snapshot
	// and recreates the pre-RPC bridge after the travel has already finished.
	BoardCardData.bIsOnBoard = true;
	CardActor->SetCardData(BoardCardData);
	FTCGCardWidgetData GraveyardCardData = BoardCardData;
	GraveyardCardData.bIsOnBoard = false;
	GraveyardCardData.bIsFaceDown = false;
	Controller->bCardPresentationActive = true;
	Controller->ActiveCardMovementEvent = FTCGCardPresentationEvent();
	Controller->ActiveCardMovementEvent.CardInstanceId = CardInstanceId;
	Controller->ActiveCardMovementEvent.SourceLocation = ETCGCardLocation::Board;
	Controller->ActiveCardMovementEvent.DestinationLocation =
		ETCGCardLocation::Graveyard;
	Controller->ActiveCardMovementEvent.bEndFaceDownForViewer = false;
	Controller->ActiveCardMovementCardData = GraveyardCardData;
	Controller->CompleteCardMovementPresentation();

	TestFalse(
		TEXT("A completed public-pile travel commits non-board actor data"),
		CardActor->GetCardData().bIsOnBoard);
	TestFalse(
		TEXT("Completing travel releases movement ownership"),
		Controller->MovementPresentationOwnedCardIds.Contains(CardInstanceId));
	TestFalse(
		TEXT("The consumed movement cannot re-arm the pre-RPC bridge"),
		Controller->ShouldDeferReplicatedPublicPileMovement(ReplicatedCard));
	TestFalse(
		TEXT("No deferred movement pin remains after completed travel"),
		Controller->ReplicatedMovementDeferredCardIds.Contains(CardInstanceId));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGLethalDefensePresentationPrecedesGraveTravelTest,
	"TCG.UI.Presentation.LethalDefensePrecedesGraveTravel",
	TCGBattlePresentationQueueTests::TestFlags)

bool FTCGLethalDefensePresentationPrecedesGraveTravelTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGBattlePresentationQueueTests;
	(void)Parameters;

	FScopedTestWorld Fixture;
	UWorld* World = Fixture.Create(*this);
	if (!World)
	{
		return false;
	}

	ATCG_GameState* GameState = World->SpawnActor<ATCG_GameState>();
	if (!GameState)
	{
		AddError(TEXT("Unable to spawn the presentation test GameState."));
		return false;
	}
	UTCG_CardDefinition* Definition = AddDefinition(
		*GameState,
		TEXT("PresentationTest_OneSidedLethal"),
		2,
		3);
	const FGuid StackId = FGuid::NewGuid();
	FTCGCardInstance* Card = AddBoardCard(*GameState, Definition, 1, 0, StackId);
	if (!Card)
	{
		AddError(TEXT("Unable to create the lethal presentation card."));
		return false;
	}
	const FGuid CardId = Card->CardInstanceId;
	GameState->StageLethalDefensePresentationPreviousValue(CardId, 3);
	Card->CurrentDefense = 0;

	TestTrue(
		TEXT("The lethal stack moves to the graveyard"),
		GameState->MoveStackToLocation(
			StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::BattleDestruction));
	TestEqual(
		TEXT("A lethal stat beat and its graveyard travel are both queued"),
		GameState->GetDebugCardPresentationEvents().Num(),
		2);
	if (GameState->GetDebugCardPresentationEvents().Num() == 2)
	{
		const FTCGCardPresentationEvent& StatEvent =
			GameState->GetDebugCardPresentationEvents()[0];
		const FTCGCardPresentationEvent& MoveEvent =
			GameState->GetDebugCardPresentationEvents()[1];
		TestEqual(
			TEXT("The zero-DEF pulse is the first cue"),
			StatEvent.Kind,
			ETCGCardPresentationKind::StatChangeBatch);
		TestTrue(
			TEXT("The lethal cue preserves the pre-hit DEF and presents zero"),
			ContainsStatSnapshot(StatEvent, CardId, 3));
		TestEqual(
			TEXT("The lethal cue runs the DEF pulse and fracture concurrently"),
			StatEvent.DurationSeconds,
			FMath::Max(
				TCGPresentationTiming::StatChangePulseDurationSeconds,
				TCGPresentationTiming::DeathExitPresentationDurationSeconds));
		TestEqual(
			TEXT("The graveyard travel follows the stat cue"),
			MoveEvent.Kind,
			ETCGCardPresentationKind::CardMoved);
		TestEqual(
			TEXT("The later movement lands in the graveyard"),
			MoveEvent.DestinationLocation,
			ETCGCardLocation::Graveyard);
		TestTrue(
			TEXT("The stat cue owns an earlier presentation serial"),
			StatEvent.SequenceSerial < MoveEvent.SequenceSerial);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGMutualLethalDefensePresentationBatchesBeforeGraveTravelTest,
	"TCG.UI.Presentation.MutualLethalDefenseBatchesBeforeGraveTravel",
	TCGBattlePresentationQueueTests::TestFlags)

bool FTCGMutualLethalDefensePresentationBatchesBeforeGraveTravelTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGBattlePresentationQueueTests;
	(void)Parameters;

	FScopedTestWorld Fixture;
	UWorld* World = Fixture.Create(*this);
	if (!World)
	{
		return false;
	}

	ATCG_GameState* GameState = World->SpawnActor<ATCG_GameState>();
	if (!GameState)
	{
		AddError(TEXT("Unable to spawn the mutual-lethal presentation test GameState."));
		return false;
	}
	UTCG_CardDefinition* AttackerDefinition = AddDefinition(
		*GameState,
		TEXT("PresentationTest_MutualAttacker"),
		4,
		2);
	UTCG_CardDefinition* DefenderDefinition = AddDefinition(
		*GameState,
		TEXT("PresentationTest_MutualDefender"),
		2,
		4);
	const FGuid AttackerStackId = FGuid::NewGuid();
	const FGuid DefenderStackId = FGuid::NewGuid();
	FTCGCardInstance* Attacker = AddBoardCard(
		*GameState, AttackerDefinition, 0, 0, AttackerStackId);
	const FGuid AttackerId = Attacker
		? Attacker->CardInstanceId
		: FGuid();
	FTCGCardInstance* Defender = AddBoardCard(
		*GameState, DefenderDefinition, 1, 0, DefenderStackId);
	const FGuid DefenderId = Defender
		? Defender->CardInstanceId
		: FGuid();
	if (!AttackerId.IsValid() || !DefenderId.IsValid())
	{
		AddError(TEXT("Unable to create both mutual-lethal presentation cards."));
		return false;
	}
	GameState->StageLethalDefensePresentationPreviousValue(AttackerId, 2);
	GameState->StageLethalDefensePresentationPreviousValue(DefenderId, 4);
	GameState->FindCardInstance(AttackerId)->CurrentDefense = 0;
	GameState->FindCardInstance(DefenderId)->CurrentDefense = 0;

	TestTrue(
		TEXT("Both lethal stacks move as one transaction"),
		GameState->MoveStacksToLocationSimultaneously(
			{ AttackerStackId, DefenderStackId },
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::BattleDestruction));
	TestEqual(
		TEXT("One shared stat beat precedes both graveyard travel cues"),
		GameState->GetDebugCardPresentationEvents().Num(),
		3);
	if (GameState->GetDebugCardPresentationEvents().Num() == 3)
	{
		const FTCGCardPresentationEvent& StatEvent =
			GameState->GetDebugCardPresentationEvents()[0];
		const FTCGCardPresentationEvent& FirstMove =
			GameState->GetDebugCardPresentationEvents()[1];
		const FTCGCardPresentationEvent& SecondMove =
			GameState->GetDebugCardPresentationEvents()[2];
		TestEqual(
			TEXT("Mutual death uses one simultaneous stat-change batch"),
			StatEvent.Kind,
			ETCGCardPresentationKind::StatChangeBatch);
		TestEqual(
			TEXT("Both dying Units are members of the same stat beat"),
			StatEvent.StatChanges.Num(),
			2);
		TestEqual(
			TEXT("Mutual death shares one concurrent stat-and-fracture window"),
			StatEvent.DurationSeconds,
			FMath::Max(
				TCGPresentationTiming::StatChangePulseDurationSeconds,
				TCGPresentationTiming::DeathExitPresentationDurationSeconds));
		TestTrue(
			TEXT("The attacker presents its final zero DEF frame"),
			ContainsStatSnapshot(StatEvent, AttackerId, 2));
		TestTrue(
			TEXT("The defender presents its final zero DEF frame"),
			ContainsStatSnapshot(StatEvent, DefenderId, 4));
		TestEqual(
			TEXT("The first grave movement follows the shared stat beat"),
			FirstMove.Kind,
			ETCGCardPresentationKind::CardMoved);
		TestEqual(
			TEXT("The second grave movement also follows the shared stat beat"),
			SecondMove.Kind,
			ETCGCardPresentationKind::CardMoved);
		TestTrue(
			TEXT("Neither grave movement can overtake the shared stat beat"),
			StatEvent.SequenceSerial < FirstMove.SequenceSerial
				&& StatEvent.SequenceSerial < SecondMove.SequenceSerial);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTCGCardEffectSendUsesFieldDeathPresentationTest,
	"TCG.UI.Presentation.CardEffectSendUsesFieldDeathPresentation",
	TCGBattlePresentationQueueTests::TestFlags)

bool FTCGCardEffectSendUsesFieldDeathPresentationTest::RunTest(
	const FString& Parameters)
{
	using namespace TCGBattlePresentationQueueTests;
	(void)Parameters;

	FScopedTestWorld Fixture;
	UWorld* World = Fixture.Create(*this);
	if (!World)
	{
		return false;
	}

	ATCG_GameState* GameState = World->SpawnActor<ATCG_GameState>();
	if (!GameState)
	{
		AddError(TEXT("Unable to spawn the card-effect death presentation GameState."));
		return false;
	}

	UTCG_CardDefinition* Definition = AddDefinition(
		*GameState,
		TEXT("PresentationTest_CardEffectDeath"),
		2,
		3);
	const FGuid StackId = FGuid::NewGuid();
	FTCGCardInstance* Card = AddBoardCard(*GameState, Definition, 1, 0, StackId);
	if (!Card)
	{
		AddError(TEXT("Unable to create the card-effect death presentation card."));
		return false;
	}
	const FGuid CardId = Card->CardInstanceId;

	TestTrue(
		TEXT("A card effect can send the Unit to the graveyard"),
		GameState->MoveStackToLocation(
			StackId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffectSend));
	TestEqual(
		TEXT("Effect destruction queues its death beat before grave travel"),
		GameState->GetDebugCardPresentationEvents().Num(),
		2);
	if (GameState->GetDebugCardPresentationEvents().Num() == 2)
	{
		const FTCGCardPresentationEvent& StatEvent =
			GameState->GetDebugCardPresentationEvents()[0];
		const FTCGCardPresentationEvent& MoveEvent =
			GameState->GetDebugCardPresentationEvents()[1];
		TestEqual(
			TEXT("Effect destruction starts with the shared lethal batch"),
			StatEvent.Kind,
			ETCGCardPresentationKind::StatChangeBatch);
		TestTrue(
			TEXT("Effect destruction visibly reduces the Unit from printed DEF to zero"),
			ContainsStatSnapshot(StatEvent, CardId, 3));
		TestEqual(
			TEXT("Effect destruction then travels to the graveyard"),
			MoveEvent.Kind,
			ETCGCardPresentationKind::CardMoved);
		TestEqual(
			TEXT("Effect-destroyed travel data keeps lethal DEF at zero"),
			MoveEvent.Defense,
			0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
