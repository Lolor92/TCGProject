#pragma once

#include "CoreMinimal.h"
#include "Cards/TCG_CardTypes.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "UObject/Object.h"

#include "TCG_CardMovementService.generated.h"

class ATCG_GameState;

UCLASS()
class TCGPROJECT_API UTCG_CardMovementService : public UObject
{
	GENERATED_BODY()

public:
	static bool MoveCardToLocation(
		ATCG_GameState* GameState,
		const FGuid& CardInstanceId,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified,
		bool bDeferMovementTriggers = false);

	/**
	 * Atomically commits standalone cards or Board Essence before resolving one
	 * simultaneous movement-trigger batch. Whole Board Units use the stack APIs.
	 */
	static bool MoveCardsToLocationSimultaneously(
		ATCG_GameState* GameState,
		const TArray<FGuid>& OrderedCardInstanceIds,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified);

	static int32 SendTopDeckCardsToGraveyard(
		ATCG_GameState* GameState,
		int32 PlayerIndex,
		int32 Count,
		ETCGCardMoveReason MoveReason,
		TArray<FGuid>* OutSentCardInstanceIds = nullptr);

	static bool SendTopDeckCardsToGraveyardForBothPlayers(
		ATCG_GameState* GameState,
		int32 Count,
		ETCGCardMoveReason MoveReason,
		TArray<FGuid>* OutPlayer0SentCardInstanceIds = nullptr,
		TArray<FGuid>* OutPlayer1SentCardInstanceIds = nullptr);

	static bool MoveStackToLocation(
		ATCG_GameState* GameState,
		const FGuid& StackId,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified);

	/**
	 * Atomically moves every ordered Board stack before dispatching any movement
	 * triggers. OrderedStackIds also defines deterministic trigger/presentation
	 * order; the entire operation fizzles if any stack is no longer valid.
	 */
	static bool MoveStacksToLocationSimultaneously(
		ATCG_GameState* GameState,
		const TArray<FGuid>& OrderedStackIds,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified,
		TArray<FTCGEffectChainEntry>* OutDeferredTriggerChain = nullptr,
		bool bSkipLethalDefensePresentation = false);

	static bool MoveBottomOverlayToGraveyard(
		ATCG_GameState* GameState,
		const FGuid& TargetCardInstanceId,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);

	static bool PlayGraveyardCardToEmptyZone(
		ATCG_GameState* GameState,
		const FGuid& CardInstanceId,
		FName ZoneId);

	static bool ReturnUnitStackToBottomDeckMaterialsToGraveyard(
		ATCG_GameState* GameState,
		const FGuid& TargetTopCardInstanceId);

	static bool ReturnUnitStackToHandMaterialsToGraveyard(
		ATCG_GameState* GameState,
		const FGuid& TargetTopCardInstanceId,
		int32& OutMaterialCount);

	static bool ResolveAttackMillTwoWaterBounceBattlingUnit(
		ATCG_GameState* GameState,
		const FGuid& SourceCardInstanceId,
		const FGuid& BattleTargetCardInstanceId);

	static int32 DiscardCardsFromHand(
		ATCG_GameState* GameState,
		int32 PlayerIndex,
		int32 Count,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);

	static bool MoveCardToTopOfDeck(
		ATCG_GameState* GameState,
		const FGuid& CardInstanceId);

	static bool MoveFirstHandCardToTopDeck(
		ATCG_GameState* GameState,
		int32 PlayerIndex);

	static bool AttachGraveyardCardToSourceMaterial(
		ATCG_GameState* GameState,
		int32 PlayerIndex,
		const FGuid& SourceCardInstanceId,
		const FTCGEffectTargetFilter& TargetFilter);
};
