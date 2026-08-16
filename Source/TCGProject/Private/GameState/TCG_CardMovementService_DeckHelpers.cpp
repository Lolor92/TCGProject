#include "GameState/TCG_CardMovementService.h"
#include "GameState/TCG_GameState.h"

int32 UTCG_CardMovementService::DiscardCardsFromHand(
	ATCG_GameState* GameState,
	int32 PlayerIndex,
	int32 Count,
	ETCGCardMoveReason MoveReason)
{
	if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex) || Count <= 0) return 0;

	TArray<FTCGCardInstance> HandCards;
	GameState->GetCardsInHand(PlayerIndex, HandCards);
	if (HandCards.Num() < Count)
	{
		return 0;
	}

	TArray<FGuid> CardsToDiscard;
	CardsToDiscard.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		CardsToDiscard.Add(HandCards[Index].CardInstanceId);
	}

	return GameState->MoveCardsToLocationSimultaneously(
		CardsToDiscard,
		ETCGCardLocation::Graveyard,
		MoveReason)
		? Count
		: 0;
}

bool UTCG_CardMovementService::MoveCardToTopOfDeck(ATCG_GameState* GameState, const FGuid& CardInstanceId)
{
	if (!GameState) return false;

	FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
	if (!Card) return false;

	const FTCGCardInstance BeforeSnapshot = *Card;
	Card->Location = ETCGCardLocation::Deck;
	Card->LocationIndex = GameState->GetNextLocationIndex(Card->OwnerPlayerIndex, ETCGCardLocation::Deck);
	Card->ZoneId = NAME_None;
	Card->StackId.Invalidate();
	Card->StackIndex = INDEX_NONE;
	Card->BurnStacks.Reset();
	Card->BurnTickSerial = 0;
	Card->LastBurnTickDamage = 0;
	Card->BurnRemainingTurns = 0;
	Card->BurnDamagePerTick = 0;
	Card->BurnAppliedPlacementStepIndex = INDEX_NONE;
	GameState->NotifyCardMovementPresentation(
		BeforeSnapshot,
		*Card,
		ETCGCardMoveReason::CardEffect);
	return true;
}

bool UTCG_CardMovementService::MoveFirstHandCardToTopDeck(ATCG_GameState* GameState, int32 PlayerIndex)
{
	if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex)) return false;

	TArray<FTCGCardInstance> HandCards;
	GameState->GetCardsInHand(PlayerIndex, HandCards);
	if (HandCards.Num() <= 0) return false;

	return MoveCardToTopOfDeck(GameState, HandCards[0].CardInstanceId);
}

bool UTCG_CardMovementService::AttachGraveyardCardToSourceMaterial(ATCG_GameState* GameState, int32 PlayerIndex, const FGuid& SourceCardInstanceId, const FTCGEffectTargetFilter& TargetFilter)
{
	if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex)) return false;

	FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	if (!SourceCard || SourceCard->Location != ETCGCardLocation::Board || !SourceCard->StackId.IsValid()) return false;
	const FTCGCardInstance* SourceTopCard =
		GameState->FindTopCardInStack(SourceCard->StackId);
	if (!SourceTopCard || SourceTopCard->CardInstanceId != SourceCardInstanceId)
	{
		return false;
	}

	// This primitive always chooses from the graveyard. Preserve every other
	// authored restriction (owner, element, Cost, name, exclusions, etc.) instead
	// of silently replacing a stale/illegal candidate with the first grave card.
	FTCGEffectTargetFilter GraveyardFilter = TargetFilter;
	GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	GraveyardFilter.bRequireTopCard = false;

	FTCGCardInstance* ChosenGraveyardCard = nullptr;
	for (FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (!GameState->IsCardEligibleForEffectTarget(
			Card,
			GraveyardFilter,
			PlayerIndex,
			SourceCardInstanceId))
		{
			continue;
		}

		if (!ChosenGraveyardCard || Card.LocationIndex < ChosenGraveyardCard->LocationIndex)
		{
			ChosenGraveyardCard = &Card;
		}
	}

	if (!ChosenGraveyardCard) return false;

	// Revalidate both exact identities at the mutation boundary. This is cheap and
	// keeps the helper safe if it is later called from a path that can dispatch a
	// replacement or other callback between candidate discovery and commit.
	SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	ChosenGraveyardCard = GameState->FindCardInstance(
		ChosenGraveyardCard->CardInstanceId);
	if (!SourceCard
		|| SourceCard->Location != ETCGCardLocation::Board
		|| !SourceCard->StackId.IsValid()
		|| !ChosenGraveyardCard
		|| !GameState->IsCardEligibleForEffectTarget(
			*ChosenGraveyardCard,
			GraveyardFilter,
			PlayerIndex,
			SourceCardInstanceId))
	{
		return false;
	}
	SourceTopCard = GameState->FindTopCardInStack(SourceCard->StackId);
	if (!SourceTopCard || SourceTopCard->CardInstanceId != SourceCardInstanceId)
	{
		return false;
	}

	const FTCGCardInstance BeforeSnapshot = *ChosenGraveyardCard;
	ChosenGraveyardCard->BurnStacks.Reset();
	ChosenGraveyardCard->BurnTickSerial = 0;
	ChosenGraveyardCard->LastBurnTickDamage = 0;
	ChosenGraveyardCard->BurnRemainingTurns = 0;
	ChosenGraveyardCard->BurnDamagePerTick = 0;
	ChosenGraveyardCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
	ChosenGraveyardCard->Location = ETCGCardLocation::Board;
	ChosenGraveyardCard->ZoneId = SourceCard->ZoneId;
	ChosenGraveyardCard->StackId = SourceCard->StackId;
	ChosenGraveyardCard->StackIndex = SourceCard->StackIndex;

	SourceCard->StackIndex++;
	GameState->NotifyCardMovementPresentation(
		BeforeSnapshot,
		*ChosenGraveyardCard,
		ETCGCardMoveReason::CardEffect,
		ETCGCardTravelStyle::Attach);

	return true;
}
