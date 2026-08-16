#include "GameState/TCG_GameState.h"

namespace
{
	const FName DebugCard_BattleDestroyReveal = "Abyssoth";

	FTCGCardInstance* FindTopDeckCard(ATCG_GameState* GameState, int32 PlayerIndex)
	{
		if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex)) return nullptr;

		FTCGCardInstance* TopDeckCard = nullptr;
		for (FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.OwnerPlayerIndex != PlayerIndex || Card.Location != ETCGCardLocation::Deck) continue;
			if (!TopDeckCard || Card.LocationIndex > TopDeckCard->LocationIndex) TopDeckCard = &Card;
		}
		return TopDeckCard;
	}

	TArray<FGuid> GetTopDeckCardIds(ATCG_GameState* GameState, int32 PlayerIndex, int32 Count)
	{
		TArray<FTCGCardInstance> DeckCards;
		GameState->GetCardsInDeck(PlayerIndex, DeckCards);

		TArray<FGuid> RevealedCardIds;
		for (int32 Index = 0; Index < DeckCards.Num() && RevealedCardIds.Num() < Count; ++Index)
		{
			RevealedCardIds.Add(DeckCards[Index].CardInstanceId);
		}
		return RevealedCardIds;
	}

	int32 CountPlayerCardsInLocation(ATCG_GameState* GameState, int32 PlayerIndex, ETCGCardLocation Location)
	{
		int32 Count = 0;
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == Location) Count++;
		}
		return Count;
	}

	bool HasExactLegalRevealPlayZone(
		const ATCG_GameState* GameState,
		const int32 PlayerIndex,
		const FGuid& CardInstanceId,
		const bool bAllowOccupiedZones)
	{
		if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex))
		{
			return false;
		}

		const FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
		if (!Card || Card->OwnerPlayerIndex != PlayerIndex || Card->Location != ETCGCardLocation::Deck)
		{
			return false;
		}
		(void)bAllowOccupiedZones;

		for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
		{
			const FName ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
			FGuid ExistingStackId;
			const bool bOccupied = GameState->FindStackIdInZone(ZoneId, ExistingStackId);
			if (!bOccupied)
			{
				return true;
			}
		}
		return false;
	}

	bool MoveRevealedCardsWithChoice(ATCG_GameState* GameState, int32 PlayerIndex, const TArray<FGuid>& RevealedCardIds, const FGuid& ChosenCardId)
	{
		if (!GameState || !ChosenCardId.IsValid()) return false;

		const FTCGCardInstance* ChosenCardBeforeMove = GameState->FindCardInstance(ChosenCardId);
		const FName ChosenCardDefinitionId = ChosenCardBeforeMove ? ChosenCardBeforeMove->CardDefinitionId : NAME_None;

		if (!GameState->MoveCardToLocation(ChosenCardId, ETCGCardLocation::Hand)) return false;

		int32 SentOtherCount = 0;
		for (const FGuid& RevealedCardId : RevealedCardIds)
		{
			if (RevealedCardId == ChosenCardId) continue;
			const FTCGCardInstance* OtherCardBeforeMove = GameState->FindCardInstance(RevealedCardId);
			const FName OtherCardDefinitionId = OtherCardBeforeMove ? OtherCardBeforeMove->CardDefinitionId : NAME_None;
			if (GameState->MoveCardToLocation(RevealedCardId, ETCGCardLocation::Graveyard, ETCGCardMoveReason::CardEffect))
			{
				SentOtherCount++;
				UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Reveal sent other card to graveyard Player=%d Card=%s"), PlayerIndex, *OtherCardDefinitionId.ToString());
			}
		}

		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Reveal added chosen card to hand Player=%d Card=%s SentOther=%d"),
			PlayerIndex,
			*ChosenCardDefinitionId.ToString(),
			SentOtherCount);

		return true;
	}
}

bool ATCG_GameState::RevealTopDeckCardsAddElementToHand(int32 PlayerIndex, int32 Count, const FTCGEffectTargetFilter& TargetFilter)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Count <= 0) return false;

	const TArray<FGuid> RevealedCardIds = GetTopDeckCardIds(this, PlayerIndex, Count);
	if (RevealedCardIds.Num() <= 0) return false;

	FTCGEffectTargetFilter RevealedCardFilter = TargetFilter;
	RevealedCardFilter.RequiredLocation = ETCGCardLocation::Deck;
	RevealedCardFilter.bRequireTopCard = false;
	FGuid ChosenCardId;
	for (const FGuid& RevealedCardId : RevealedCardIds)
	{
		const FTCGCardInstance* RevealedCard = FindCardInstance(RevealedCardId);
		if (!RevealedCard) continue;

		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Revealed top deck card Player=%d Card=%s Element=%d"),
			PlayerIndex,
			*RevealedCard->CardDefinitionId.ToString(),
			static_cast<int32>(RevealedCard->Element));

		if (!ChosenCardId.IsValid()
			&& IsCardEligibleForEffectTarget(
				*RevealedCard,
				RevealedCardFilter,
				PlayerIndex,
				FGuid()))
		{
			ChosenCardId = RevealedCardId;
		}
	}

	if (!ChosenCardId.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Reveal found no matching card, cards stay on top deck in same order Player=%d Revealed=%d"), PlayerIndex, RevealedCardIds.Num());
		return false;
	}

	return MoveRevealedCardsWithChoice(this, PlayerIndex, RevealedCardIds, ChosenCardId);
}

bool ATCG_GameState::BeginPendingRevealDeckChoice(
	int32 PlayerIndex,
	int32 Count,
	const FTCGEffectTargetFilter& TargetFilter,
	const FTCGEffectChainEntry& ChainEntry,
	bool bPlayChosenCardAndBottomRest,
	ETCGCardLocation UnchosenCardDestination,
	bool bAddChosenCardToHandAndBottomRest,
	bool bBottomAllWhenNoEligibleCard)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Count <= 0 || PendingRevealDeckChoice.bIsPending) return false;

	const TArray<FGuid> RevealedCardIds = GetTopDeckCardIds(this, PlayerIndex, Count);
	if (RevealedCardIds.Num() <= 0) return false;

	PendingRevealDeckChoice.Reset();
	PendingRevealDeckChoice.bIsPending = true;
	PendingRevealDeckChoice.PlayerIndex = PlayerIndex;
	PendingRevealDeckChoice.RequiredCount = 1;
	PendingRevealDeckChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
	PendingRevealDeckChoice.ChainIndex = ChainEntry.ChainIndex;
	PendingRevealDeckChoice.RevealedCardInstanceIds = RevealedCardIds;
	PendingRevealDeckChoice.bPlayChosenCardAndBottomRest = bPlayChosenCardAndBottomRest;
	PendingRevealDeckChoice.bAddChosenCardToHandAndBottomRest =
		bAddChosenCardToHandAndBottomRest;
	PendingRevealDeckChoice.UnchosenCardDestination = UnchosenCardDestination;

	FTCGEffectTargetFilter RevealedCardFilter = TargetFilter;
	RevealedCardFilter.RequiredLocation = ETCGCardLocation::Deck;
	RevealedCardFilter.bRequireTopCard = false;
	PendingRevealDeckChoice.TargetFilter = RevealedCardFilter;
	const bool bAllowOccupiedZones = false;

	for (const FGuid& RevealedCardId : RevealedCardIds)
	{
		const FTCGCardInstance* RevealedCard = FindCardInstance(RevealedCardId);
		if (!RevealedCard) continue;

		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Revealed top deck card Player=%d Card=%s Element=%d"),
			PlayerIndex,
			*RevealedCard->CardDefinitionId.ToString(),
			static_cast<int32>(RevealedCard->Element));

		if (IsCardEligibleForEffectTarget(
			*RevealedCard,
			RevealedCardFilter,
			PlayerIndex,
			ChainEntry.SourceCardInstanceId)
			&& (!bPlayChosenCardAndBottomRest
				|| HasExactLegalRevealPlayZone(
					this,
					PlayerIndex,
					RevealedCardId,
					bAllowOccupiedZones)))
		{
			PendingRevealDeckChoice.EligibleCardInstanceIds.Add(RevealedCardId);
		}
	}

	if (PendingRevealDeckChoice.EligibleCardInstanceIds.Num() <= 0)
	{
		if (bBottomAllWhenNoEligibleCard)
		{
			const TArray<FGuid> CardsToBottom =
				PendingRevealDeckChoice.RevealedCardInstanceIds;
			ClearPendingRevealDeckChoice();
			bool bMovedAll = CardsToBottom.Num() == RevealedCardIds.Num();
			for (const FGuid& CardId : CardsToBottom)
			{
				bMovedAll &= MoveCardToBottomOfDeck(
					CardId,
					ETCGCardMoveReason::CardEffect);
			}
			UE_LOG(LogTemp, Display,
				TEXT("TCG Effect: Reveal found no eligible card; bottomed full group Player=%d Count=%d Success=%s"),
				PlayerIndex,
				CardsToBottom.Num(),
				bMovedAll ? TEXT("true") : TEXT("false"));
			return bMovedAll;
		}
		ClearPendingRevealDeckChoice();
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Reveal choice fizzled Player=%d Reason=NoEligiblePlayableRevealedCard Revealed=%d"),
			PlayerIndex,
			RevealedCardIds.Num());
		return false;
	}

	UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Pending reveal deck choice started Player=%d Revealed=%d Eligible=%d"),
		PlayerIndex,
		PendingRevealDeckChoice.RevealedCardInstanceIds.Num(),
		PendingRevealDeckChoice.EligibleCardInstanceIds.Num());

	return true;
}

bool ATCG_GameState::SubmitPendingRevealDeckChoice(int32 PlayerIndex, const FGuid& ChosenCardInstanceId)
{
	if (!PendingRevealDeckChoice.bIsPending || PendingRevealDeckChoice.PlayerIndex != PlayerIndex) return false;
	if (!ChosenCardInstanceId.IsValid() || !PendingRevealDeckChoice.EligibleCardInstanceIds.Contains(ChosenCardInstanceId)) return false;

	const TArray<FGuid> RevealedCardIds = PendingRevealDeckChoice.RevealedCardInstanceIds;
	const bool bPlayChosenCardAndBottomRest = PendingRevealDeckChoice.bPlayChosenCardAndBottomRest;
	const bool bAddChosenCardToHandAndBottomRest =
		PendingRevealDeckChoice.bAddChosenCardToHandAndBottomRest;
	const ETCGCardLocation UnchosenCardDestination =
		PendingRevealDeckChoice.UnchosenCardDestination;
	const FTCGCardInstance* ChosenCard = FindCardInstance(ChosenCardInstanceId);
	const bool bAllowOccupiedZones = false;
	if (!ChosenCard
		|| !IsCardEligibleForEffectTarget(
			*ChosenCard,
			PendingRevealDeckChoice.TargetFilter,
			PlayerIndex,
			PendingRevealDeckChoice.SourceCardInstanceId)
		|| (bPlayChosenCardAndBottomRest
			&& !HasExactLegalRevealPlayZone(
				this,
				PlayerIndex,
				ChosenCardInstanceId,
				bAllowOccupiedZones)))
	{
		ClearPendingRevealDeckChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}
	if (bPlayChosenCardAndBottomRest)
	{
		TArray<FGuid> UnchosenCardIds;
		for (const FGuid& RevealedCardId : RevealedCardIds)
		{
			if (RevealedCardId != ChosenCardInstanceId)
			{
				UnchosenCardIds.Add(RevealedCardId);
			}
		}

		ClearPendingRevealDeckChoice();
		const bool bZoneChoiceStarted = BeginPendingPlayToEmptyZoneChoice(
				PlayerIndex,
				SuspendedEffectChainEntry,
				bAllowOccupiedZones,
				ChosenCardInstanceId);
		if (!bZoneChoiceStarted)
		{
			ResumeSuspendedEffectResolution(false);
			return false;
		}

		// Preserve the revealed group until the player chooses a zone. The selected
		// card must enter play first so its inherited/global watchers can see
		// the subsequent Deck -> Graveyard event from the remaining revealed cards.
		PendingPlayToEmptyZoneChoice.DeferredCardInstanceIds = MoveTemp(UnchosenCardIds);
		PendingPlayToEmptyZoneChoice.DeferredCardDestination = UnchosenCardDestination;
		ForceNetUpdate();
		return true;
	}
	if (bAddChosenCardToHandAndBottomRest)
	{
		bool bMovedAll = MoveCardToLocation(
			ChosenCardInstanceId,
			ETCGCardLocation::Hand,
			ETCGCardMoveReason::CardEffect);
		for (const FGuid& RevealedCardId : RevealedCardIds)
		{
			if (RevealedCardId == ChosenCardInstanceId)
			{
				continue;
			}
			bMovedAll &= MoveCardToBottomOfDeck(
				RevealedCardId,
				ETCGCardMoveReason::CardEffect);
		}
		ClearPendingRevealDeckChoice();
		ResumeSuspendedEffectResolution(bMovedAll);
		return bMovedAll;
	}
	const bool bMoved = MoveRevealedCardsWithChoice(this, PlayerIndex, RevealedCardIds, ChosenCardInstanceId);
	if (!bMoved)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending reveal choice fizzled Player=%d Reason=RevealedCardNoLongerAvailable"),
			PlayerIndex);
		ClearPendingRevealDeckChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}

	ClearPendingRevealDeckChoice();
	ResumeSuspendedEffectResolution(true);
	return true;
}

bool ATCG_GameState::HasPendingRevealDeckChoice() const { return PendingRevealDeckChoice.bIsPending; }
void ATCG_GameState::GetPendingRevealDeckChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingRevealDeckChoice.EligibleCardInstanceIds; }
void ATCG_GameState::GetPendingRevealDeckChoiceRevealedCards(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingRevealDeckChoice.RevealedCardInstanceIds; }
void ATCG_GameState::ClearPendingRevealDeckChoice() { PendingRevealDeckChoice.Reset(); }

namespace
{
	bool SendTopDeckCardToGraveyardAndResolveSelfMill(ATCG_GameState* GameState, int32 PlayerIndex)
	{
		FTCGCardInstance* TopDeckCard = FindTopDeckCard(GameState, PlayerIndex);
		if (!TopDeckCard) return false;

		const FGuid SentCardId = TopDeckCard->CardInstanceId;
		const FName SentCardDefinitionId = TopDeckCard->CardDefinitionId;
		const bool bWasBattleDestroyRevealCard = SentCardDefinitionId == DebugCard_BattleDestroyReveal;

		if (!GameState->MoveCardToLocation(SentCardId, ETCGCardLocation::Graveyard, ETCGCardMoveReason::CardEffect)) return false;

		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Battle destroy effect sent top deck card to graveyard Player=%d Card=%s"),
			PlayerIndex,
			*SentCardDefinitionId.ToString());

		if (bWasBattleDestroyRevealCard)
		{
			FTCGEffectTargetFilter WaterFilter;
			WaterFilter.bRequireElement = true;
			WaterFilter.RequiredElement = ETCGCardElement::Water;
			GameState->RevealTopDeckCardsAddElementToHand(PlayerIndex, 2, WaterFilter);
		}
		return true;
	}
}

void RunDebugBattleDestroyRevealScenario(ATCG_GameState* GameState)
{
	if (!GameState) return;

	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: BattleDestroyReveal scenario start"));
	GameState->MatchCards.Empty();
	GameState->StartMatch();
	GameState->SetPhase(ETCGMatchPhase::Battle);

	FTCGCardInstance& Attacker = GameState->AddCardInstance("Debug_Water_BattleWinner", ETCGCardElement::Water, 5, 0, ETCGCardLocation::Board);
	Attacker.ZoneId = ATCG_GameState::GetFieldZoneId(0, 0);
	Attacker.StackId = FGuid::NewGuid();
	Attacker.StackIndex = 0;

	FTCGCardInstance& Defender = GameState->AddCardInstance("Debug_Fire_BattleLoser", ETCGCardElement::Fire, 1, 1, ETCGCardLocation::Board);
	Defender.ZoneId = ATCG_GameState::GetFieldZoneId(1, 0);
	Defender.StackId = FGuid::NewGuid();
	Defender.StackIndex = 0;

	GameState->AddCardInstance("Debug_Earth_RevealOther", ETCGCardElement::Earth, 1, 0, ETCGCardLocation::Deck);
	GameState->AddCardInstance("Debug_Water_RevealPick", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Deck);
	GameState->AddCardInstance(DebugCard_BattleDestroyReveal, ETCGCardElement::Water, 2, 0, ETCGCardLocation::Deck);

	const int32 HandBefore = CountPlayerCardsInLocation(GameState, 0, ETCGCardLocation::Hand);
	const int32 GraveBefore = CountPlayerCardsInLocation(GameState, 0, ETCGCardLocation::Graveyard);
	const int32 DeckBefore = CountPlayerCardsInLocation(GameState, 0, ETCGCardLocation::Deck);

	const bool bBattleResolved = GameState->ResolveBattleBetweenZones(Attacker.ZoneId, Defender.ZoneId);
	const bool bDefenderDestroyed = !GameState->FindTopCardInZone(Defender.ZoneId);
	const bool bMillResolved = bBattleResolved && bDefenderDestroyed && SendTopDeckCardToGraveyardAndResolveSelfMill(GameState, 0);

	const int32 HandAfter = CountPlayerCardsInLocation(GameState, 0, ETCGCardLocation::Hand);
	const int32 GraveAfter = CountPlayerCardsInLocation(GameState, 0, ETCGCardLocation::Graveyard);
	const int32 DeckAfter = CountPlayerCardsInLocation(GameState, 0, ETCGCardLocation::Deck);

	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: BattleDestroyReveal summary Battle=%s DefenderDestroyed=%s Mill=%s Deck=%d/%d Hand=%d/%d Grave=%d/%d"),
		bBattleResolved ? TEXT("true") : TEXT("false"),
		bDefenderDestroyed ? TEXT("true") : TEXT("false"),
		bMillResolved ? TEXT("true") : TEXT("false"),
		DeckBefore,
		DeckAfter,
		HandBefore,
		HandAfter,
		GraveBefore,
		GraveAfter);

	GameState->EndMatch(ETCGMatchResult::Draw);
	GameState->RunDebugDestroyedRecoveryScenario();
}
