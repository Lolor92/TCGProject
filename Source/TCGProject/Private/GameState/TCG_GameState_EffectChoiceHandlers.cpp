#include "GameState/TCG_GameState.h"

namespace
{
bool DoesCardNameMatchChoiceFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Card,
	const FTCGEffectTargetFilter& TargetFilter)
{
	const FString CardDefinitionIdString = Card.CardDefinitionId.ToString();
	FString DisplayNameString;
	if (GameState)
	{
		if (const UTCG_CardDefinition* CardDefinition = GameState->FindDebugCardDefinitionById(Card.CardDefinitionId))
		{
			DisplayNameString = CardDefinition->DisplayName.ToString();
		}
	}

	auto ContainsName = [&CardDefinitionIdString, &DisplayNameString](const FString& NamePart)
	{
		return !NamePart.IsEmpty()
			&& (CardDefinitionIdString.Contains(NamePart, ESearchCase::IgnoreCase)
				|| DisplayNameString.Contains(NamePart, ESearchCase::IgnoreCase));
	};

	if (!TargetFilter.NameContains.IsEmpty() && !ContainsName(TargetFilter.NameContains))
	{
		return false;
	}

	if (TargetFilter.NameContainsAny.Num() > 0)
	{
		bool bMatchesAnyRequiredName = false;
		for (const FString& NameOption : TargetFilter.NameContainsAny)
		{
			if (ContainsName(NameOption))
			{
				bMatchesAnyRequiredName = true;
				break;
			}
		}

		if (!bMatchesAnyRequiredName)
		{
			return false;
		}
	}

	for (const FString& ExcludedName : TargetFilter.ExcludedNameContainsAny)
	{
		if (ContainsName(ExcludedName))
		{
			return false;
		}
	}

	return true;
}

FTCGEffectTargetFilter MakeTypedLocationChoiceFilter(
	const FTCGEffectTargetFilter& TargetFilter,
	const ETCGCardLocation RequiredLocation,
	const TOptional<ETCGEffectTargetMode> ForcedOwnerMode = TOptional<ETCGEffectTargetMode>())
{
	FTCGEffectTargetFilter NormalizedFilter = TargetFilter;
	NormalizedFilter.RequiredLocation = RequiredLocation;
	NormalizedFilter.bRequireTopCard = false;
	if (ForcedOwnerMode.IsSet())
	{
		NormalizedFilter.OwnerMode = ForcedOwnerMode.GetValue();
	}
	return NormalizedFilter;
}

bool IsExactCardLegalForEffectZone(
	const ATCG_GameState* GameState,
	const int32 ZoneOwnerPlayerIndex,
	const FGuid& CardInstanceId,
	const FName ZoneId,
	const bool bAllowOccupiedZones,
	const bool bTransferControlToZoneOwner = false)
{
	if (!GameState || ZoneId.IsNone())
	{
		return false;
	}

	const FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
	if (!Card
		|| (!bTransferControlToZoneOwner
			&& Card->OwnerPlayerIndex != ZoneOwnerPlayerIndex)
		|| !GameState->IsFieldZoneForPlayer(ZoneId, ZoneOwnerPlayerIndex))
	{
		return false;
	}

	FGuid ExistingStackId;
	const bool bOccupied = GameState->FindStackIdInZone(ZoneId, ExistingStackId);
	if (!bOccupied)
	{
		return true;
	}
	if (!bAllowOccupiedZones)
	{
		return false;
	}
	if (!bTransferControlToZoneOwner
		|| Card->OwnerPlayerIndex == ZoneOwnerPlayerIndex)
	{
		return GameState->CanPlaceCardOnStack(CardInstanceId, ExistingStackId);
	}

	const FTCGCardInstance* CurrentActiveCard =
		GameState->FindTopCardInStack(ExistingStackId);
	return CurrentActiveCard
		&& Card->Location != ETCGCardLocation::Board
		&& CurrentActiveCard->Location == ETCGCardLocation::Board
		&& CurrentActiveCard->OwnerPlayerIndex == ZoneOwnerPlayerIndex
		&& GameState->IsFieldZoneForPlayer(
			CurrentActiveCard->ZoneId,
			ZoneOwnerPlayerIndex)
		&& Card->Element == CurrentActiveCard->Element
		&& Card->Cost > CurrentActiveCard->Cost;
}

bool TryGetAetherCostForExactEffectZone(
	const ATCG_GameState* GameState,
	const int32 ZoneOwnerPlayerIndex,
	const FGuid& CardInstanceId,
	const FName ZoneId,
	const bool bAllowOccupiedZones,
	int32& OutAetherCost,
	const bool bTransferControlToZoneOwner = false)
{
	OutAetherCost = INDEX_NONE;
	if (!IsExactCardLegalForEffectZone(
		GameState,
		ZoneOwnerPlayerIndex,
		CardInstanceId,
		ZoneId,
		bAllowOccupiedZones,
		bTransferControlToZoneOwner))
	{
		return false;
	}

	const int32 EffectiveCost = GameState->GetEffectiveCardPlayCost(CardInstanceId);
	FGuid ExistingStackId;
	if (!GameState->FindStackIdInZone(ZoneId, ExistingStackId))
	{
		OutAetherCost = EffectiveCost;
		return true;
	}

	const FTCGCardInstance* CurrentActiveCard =
		GameState->FindTopCardInStack(ExistingStackId);
	if (!CurrentActiveCard)
	{
		return false;
	}

	OutAetherCost = FMath::Max(0, EffectiveCost - CurrentActiveCard->Cost);
	return true;
}

void GetExactLegalEffectZonesForCard(
	const ATCG_GameState* GameState,
	const int32 ZoneOwnerPlayerIndex,
	const FGuid& CardInstanceId,
	const bool bAllowOccupiedZones,
	TArray<FName>& OutZoneIds,
	const bool bTransferControlToZoneOwner = false)
{
	OutZoneIds.Reset();
	if (!GameState)
	{
		return;
	}

	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(ZoneOwnerPlayerIndex, FieldIndex);
		if (IsExactCardLegalForEffectZone(
			GameState,
			ZoneOwnerPlayerIndex,
			CardInstanceId,
			ZoneId,
			bAllowOccupiedZones,
			bTransferControlToZoneOwner))
		{
			OutZoneIds.Add(ZoneId);
		}
	}
}
}

bool ATCG_GameState::BeginExtraDeckToHandChoice(const int32 PlayerIndex)
{
	if (!HasAuthority()
		|| !IsValidPlayerIndex(PlayerIndex)
		|| PendingExtraDeckToHandChoice.bIsPending)
	{
		return false;
	}

	TArray<FTCGCardInstance> ExtraDeckCards;
	GetCardsInLocation(PlayerIndex, ETCGCardLocation::ExtraDeck, ExtraDeckCards);
	ExtraDeckCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.LocationIndex < B.LocationIndex;
	});
	if (ExtraDeckCards.IsEmpty())
	{
		return false;
	}

	PendingExtraDeckToHandChoice.Reset();
	PendingExtraDeckToHandChoice.bIsPending = true;
	PendingExtraDeckToHandChoice.PlayerIndex = PlayerIndex;
	for (const FTCGCardInstance& Card : ExtraDeckCards)
	{
		PendingExtraDeckToHandChoice.EligibleCardInstanceIds.Add(Card.CardInstanceId);
	}
	ForceNetUpdate();
	PushPendingChoicePresentationToClients();
	return true;
}

bool ATCG_GameState::SubmitExtraDeckToHandChoice(
	const int32 PlayerIndex,
	const FGuid& ChosenCardInstanceId)
{
	if (!HasAuthority()
		|| !PendingExtraDeckToHandChoice.bIsPending
		|| PendingExtraDeckToHandChoice.PlayerIndex != PlayerIndex
		|| !ChosenCardInstanceId.IsValid()
		|| !PendingExtraDeckToHandChoice.EligibleCardInstanceIds.Contains(ChosenCardInstanceId))
	{
		return false;
	}

	const FTCGCardInstance* ChosenCard = FindCardInstance(ChosenCardInstanceId);
	if (!ChosenCard
		|| ChosenCard->OwnerPlayerIndex != PlayerIndex
		|| ChosenCard->Location != ETCGCardLocation::ExtraDeck)
	{
		return false;
	}

	const bool bMoved = MoveCardToLocation(
		ChosenCardInstanceId,
		ETCGCardLocation::Hand,
		ETCGCardMoveReason::WardReward);
	if (!bMoved)
	{
		return false;
	}

	ClearPendingExtraDeckToHandChoice();
	ForceNetUpdate();
	ResumeLiveFlowAfterEffectChoice();
	return true;
}

void ATCG_GameState::ClearPendingExtraDeckToHandChoice()
{
	PendingExtraDeckToHandChoice.Reset();
}

bool ATCG_GameState::BeginPendingDiscardChoice(
	int32 PlayerIndex,
	int32 Count,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectTargetFilter& RequiredCardFilter,
	int32 RequiredFilteredSelectionCount,
	ETCGCardMoveReason MoveReason)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Count <= 0 || PendingDiscardChoice.bIsPending) return false;
	TArray<FTCGCardInstance> HandCards;
	GetCardsInHand(PlayerIndex, HandCards);
	if (HandCards.Num() < Count) return false;
	const int32 ClampedFilteredCount = FMath::Clamp(RequiredFilteredSelectionCount, 0, Count);
	int32 MatchingFilteredCardCount = 0;
	for (const FTCGCardInstance& Card : HandCards)
	{
		if (IsCardEligibleForEffectTarget(
			Card,
			RequiredCardFilter,
			PlayerIndex,
			ChainEntry.SourceCardInstanceId))
		{
			MatchingFilteredCardCount++;
		}
	}
	if (MatchingFilteredCardCount < ClampedFilteredCount) return false;
	PendingDiscardChoice.Reset();
	PendingDiscardChoice.bIsPending = true;
	PendingDiscardChoice.PlayerIndex = PlayerIndex;
	PendingDiscardChoice.RequiredCount = Count;
	PendingDiscardChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
	PendingDiscardChoice.ChainIndex = ChainEntry.ChainIndex;
	PendingDiscardChoice.RequiredCardFilter = RequiredCardFilter;
	PendingDiscardChoice.RequiredFilteredSelectionCount = ClampedFilteredCount;
	PendingDiscardChoice.MoveReason = MoveReason;
	for (const FTCGCardInstance& Card : HandCards) PendingDiscardChoice.EligibleCardInstanceIds.Add(Card.CardInstanceId);
	return PendingDiscardChoice.EligibleCardInstanceIds.Num() >= Count;
}

bool ATCG_GameState::SubmitPendingDiscardChoice(int32 PlayerIndex, const TArray<FGuid>& ChosenCardInstanceIds)
{
	if (!PendingDiscardChoice.bIsPending || PendingDiscardChoice.PlayerIndex != PlayerIndex) return false;
	if (ChosenCardInstanceIds.Num() != PendingDiscardChoice.RequiredCount) return false;
	TSet<FGuid> UniqueChosenIds;
	int32 MatchingFilteredSelectionCount = 0;
	for (const FGuid& ChosenId : ChosenCardInstanceIds)
	{
		if (!ChosenId.IsValid() || UniqueChosenIds.Contains(ChosenId)) return false;
		if (!PendingDiscardChoice.EligibleCardInstanceIds.Contains(ChosenId)) return false;
		const FTCGCardInstance* Card = FindCardInstance(ChosenId);
		if (!Card || Card->OwnerPlayerIndex != PlayerIndex || Card->Location != ETCGCardLocation::Hand)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Pending discard choice fizzled Player=%d Reason=EligibleCardNoLongerInHand"),
				PlayerIndex);
			ClearPendingDiscardChoice();
			ResumeSuspendedEffectResolution(false);
			return false;
		}
		if (IsCardEligibleForEffectTarget(
			*Card,
			PendingDiscardChoice.RequiredCardFilter,
			PlayerIndex,
			PendingDiscardChoice.SourceCardInstanceId))
		{
			MatchingFilteredSelectionCount++;
		}
		UniqueChosenIds.Add(ChosenId);
	}
	if (MatchingFilteredSelectionCount < PendingDiscardChoice.RequiredFilteredSelectionCount)
	{
		return false;
	}
	// Revalidate the complete selection above, then commit it as one semantic
	// discard/cost event. No card is spent if any member became illegal.
	const bool bDiscardedAll = MoveCardsToLocationSimultaneously(
		ChosenCardInstanceIds,
		ETCGCardLocation::Graveyard,
		PendingDiscardChoice.MoveReason);
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Pending discard choice submitted Player=%d Count=%d Success=%s"),
		PlayerIndex,
		ChosenCardInstanceIds.Num(),
		bDiscardedAll ? TEXT("true") : TEXT("false"));
	ClearPendingDiscardChoice();
	ResumeSuspendedEffectResolution(bDiscardedAll);
	return bDiscardedAll;
}

bool ATCG_GameState::HasPendingDiscardChoice() const { return PendingDiscardChoice.bIsPending; }
void ATCG_GameState::GetPendingDiscardChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingDiscardChoice.EligibleCardInstanceIds; }
void ATCG_GameState::ClearPendingDiscardChoice() { PendingDiscardChoice.Reset(); }

bool ATCG_GameState::BeginPendingGraveyardToDeckChoice(
	int32 PlayerIndex,
	int32 Count,
	const FTCGEffectTargetFilter& TargetFilter,
	ETCGDeckPlacementDestination Destination,
	const FTCGEffectChainEntry& ChainEntry,
	bool bAllowPartialSelection)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Count <= 0 || PendingGraveyardToDeckChoice.bIsPending) return false;
	const int32 RequiredOwnerPlayerIndex =
		TargetFilter.OwnerMode == ETCGEffectTargetMode::Opponent
			? 1 - PlayerIndex
			: PlayerIndex;
	TArray<FTCGCardInstance> GraveyardCards;
	GetCardsInLocation(RequiredOwnerPlayerIndex, ETCGCardLocation::Graveyard, GraveyardCards);
	GraveyardCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B){ return A.LocationIndex < B.LocationIndex; });
	PendingGraveyardToDeckChoice.Reset();
	PendingGraveyardToDeckChoice.bIsPending = true;
	PendingGraveyardToDeckChoice.PlayerIndex = PlayerIndex;
	PendingGraveyardToDeckChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
	PendingGraveyardToDeckChoice.ChainIndex = ChainEntry.ChainIndex;
	PendingGraveyardToDeckChoice.TargetFilter = TargetFilter;
	PendingGraveyardToDeckChoice.Destination = Destination;
	const FTCGEffectTargetFilter GraveyardFilter = MakeTypedLocationChoiceFilter(
		TargetFilter,
		ETCGCardLocation::Graveyard);
	PendingGraveyardToDeckChoice.TargetFilter = GraveyardFilter;
	for (const FTCGCardInstance& Card : GraveyardCards)
	{
		if (!IsCardEligibleForEffectTarget(
			Card,
			GraveyardFilter,
			PlayerIndex,
			ChainEntry.SourceCardInstanceId))
		{
			continue;
		}
		PendingGraveyardToDeckChoice.EligibleCardInstanceIds.Add(Card.CardInstanceId);
	}

	const int32 EligibleCount = PendingGraveyardToDeckChoice.EligibleCardInstanceIds.Num();
	const int32 MinimumCount = bAllowPartialSelection ? 1 : Count;
	if (EligibleCount < MinimumCount)
	{
		PendingGraveyardToDeckChoice.Reset();
		return false;
	}

	PendingGraveyardToDeckChoice.bAllowPartialSelection = bAllowPartialSelection;
	PendingGraveyardToDeckChoice.MinimumCount = MinimumCount;
	PendingGraveyardToDeckChoice.RequiredCount = bAllowPartialSelection
		? FMath::Min(Count, EligibleCount)
		: Count;

	return true;
}

bool ATCG_GameState::SubmitPendingGraveyardToDeckChoice(int32 PlayerIndex, const TArray<FGuid>& ChosenCardInstanceIds)
{
	if (!PendingGraveyardToDeckChoice.bIsPending || PendingGraveyardToDeckChoice.PlayerIndex != PlayerIndex) return false;
	const int32 ChosenCount = ChosenCardInstanceIds.Num();
	const bool bValidSelectionCount = PendingGraveyardToDeckChoice.bAllowPartialSelection
		? ChosenCount >= PendingGraveyardToDeckChoice.MinimumCount
			&& ChosenCount <= PendingGraveyardToDeckChoice.RequiredCount
		: ChosenCount == PendingGraveyardToDeckChoice.RequiredCount;
	if (!bValidSelectionCount) return false;
	const int32 RequiredOwnerPlayerIndex =
		PendingGraveyardToDeckChoice.TargetFilter.OwnerMode == ETCGEffectTargetMode::Opponent
			? 1 - PlayerIndex
			: PlayerIndex;
	TSet<FGuid> UniqueChosenIds;
	for (const FGuid& ChosenId : ChosenCardInstanceIds)
	{
		if (!ChosenId.IsValid() || UniqueChosenIds.Contains(ChosenId)) return false;
		if (!PendingGraveyardToDeckChoice.EligibleCardInstanceIds.Contains(ChosenId)) return false;
		const FTCGCardInstance* Card = FindCardInstance(ChosenId);
		if (!Card
			|| Card->OwnerPlayerIndex != RequiredOwnerPlayerIndex
			|| !IsCardEligibleForEffectTarget(
				*Card,
				PendingGraveyardToDeckChoice.TargetFilter,
				PlayerIndex,
				PendingGraveyardToDeckChoice.SourceCardInstanceId))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Pending graveyard-to-deck choice fizzled Player=%d Reason=EligibleCardNoLongerInGraveyard"),
				PlayerIndex);
			ClearPendingGraveyardToDeckChoice();
			ResumeSuspendedEffectResolution(false);
			return false;
		}
		UniqueChosenIds.Add(ChosenId);
	}

	bool bMovedAllCards = true;
	if (PendingGraveyardToDeckChoice.Destination == ETCGDeckPlacementDestination::Top)
	{
		// Preserve the submitted order from top to bottom: moving in reverse means
		// the first selected card receives the highest deck location index.
		for (int32 Index = ChosenCardInstanceIds.Num() - 1; Index >= 0; --Index)
		{
			bMovedAllCards &= MoveCardToTopOfDeck(ChosenCardInstanceIds[Index]);
		}
	}
	else
	{
		for (const FGuid& ChosenId : ChosenCardInstanceIds)
		{
			bMovedAllCards &= MoveCardToBottomOfDeck(ChosenId);
		}
	}

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Pending graveyard-to-deck choice submitted Player=%d Count=%d Destination=%s Success=%s"),
		PlayerIndex,
		ChosenCardInstanceIds.Num(),
		PendingGraveyardToDeckChoice.Destination == ETCGDeckPlacementDestination::Top ? TEXT("Top") : TEXT("Bottom"),
		bMovedAllCards ? TEXT("true") : TEXT("false"));
	ClearPendingGraveyardToDeckChoice();
	ResumeSuspendedEffectResolution(bMovedAllCards);
	return bMovedAllCards;
}

bool ATCG_GameState::HasPendingGraveyardToDeckChoice() const { return PendingGraveyardToDeckChoice.bIsPending; }
void ATCG_GameState::GetPendingGraveyardToDeckChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingGraveyardToDeckChoice.EligibleCardInstanceIds; }
void ATCG_GameState::ClearPendingGraveyardToDeckChoice() { PendingGraveyardToDeckChoice.Reset(); }

bool ATCG_GameState::BeginPendingHandToTopDeckChoice(
	int32 PlayerIndex,
	int32 Count,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectTargetFilter& TargetFilter)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Count <= 0 || PendingHandToTopDeckChoice.bIsPending) return false;
	TArray<FTCGCardInstance> HandCards;
	GetCardsInHand(PlayerIndex, HandCards);
	PendingHandToTopDeckChoice.Reset();
	PendingHandToTopDeckChoice.bIsPending = true;
	PendingHandToTopDeckChoice.PlayerIndex = PlayerIndex;
	PendingHandToTopDeckChoice.RequiredCount = Count;
	PendingHandToTopDeckChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
	PendingHandToTopDeckChoice.ChainIndex = ChainEntry.ChainIndex;
	PendingHandToTopDeckChoice.TargetFilter = MakeTypedLocationChoiceFilter(
		TargetFilter,
		ETCGCardLocation::Hand,
		ETCGEffectTargetMode::Controller);
	for (const FTCGCardInstance& Card : HandCards)
	{
		if (IsCardEligibleForEffectTarget(
			Card,
			PendingHandToTopDeckChoice.TargetFilter,
			PlayerIndex,
			ChainEntry.SourceCardInstanceId))
		{
			PendingHandToTopDeckChoice.EligibleCardInstanceIds.Add(Card.CardInstanceId);
		}
	}
	if (PendingHandToTopDeckChoice.EligibleCardInstanceIds.Num() < Count)
	{
		ClearPendingHandToTopDeckChoice();
		return false;
	}
	return true;
}

bool ATCG_GameState::SubmitPendingHandToTopDeckChoice(int32 PlayerIndex, const TArray<FGuid>& ChosenCardInstanceIds)
{
	if (!PendingHandToTopDeckChoice.bIsPending || PendingHandToTopDeckChoice.PlayerIndex != PlayerIndex) return false;
	if (ChosenCardInstanceIds.Num() != PendingHandToTopDeckChoice.RequiredCount) return false;
	TSet<FGuid> UniqueChosenIds;
	for (const FGuid& ChosenId : ChosenCardInstanceIds)
	{
		if (!ChosenId.IsValid() || UniqueChosenIds.Contains(ChosenId)) return false;
		if (!PendingHandToTopDeckChoice.EligibleCardInstanceIds.Contains(ChosenId)) return false;
		const FTCGCardInstance* Card = FindCardInstance(ChosenId);
		if (!Card
			|| !IsCardEligibleForEffectTarget(
				*Card,
				PendingHandToTopDeckChoice.TargetFilter,
				PlayerIndex,
				PendingHandToTopDeckChoice.SourceCardInstanceId))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Pending hand-to-deck choice fizzled Player=%d Reason=EligibleCardNoLongerInHand"),
				PlayerIndex);
			ClearPendingHandToTopDeckChoice();
			ResumeSuspendedEffectResolution(false);
			return false;
		}
		UniqueChosenIds.Add(ChosenId);
	}
	bool bMovedAll = true;
	for (const FGuid& ChosenId : ChosenCardInstanceIds)
	{
		bMovedAll &= MoveCardToTopOfDeck(ChosenId);
	}
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Pending hand-to-top-deck choice submitted Player=%d Count=%d Success=%s"),
		PlayerIndex,
		ChosenCardInstanceIds.Num(),
		bMovedAll ? TEXT("true") : TEXT("false"));
	ClearPendingHandToTopDeckChoice();
	ResumeSuspendedEffectResolution(bMovedAll);
	return bMovedAll;
}

bool ATCG_GameState::HasPendingHandToTopDeckChoice() const { return PendingHandToTopDeckChoice.bIsPending; }
void ATCG_GameState::GetPendingHandToTopDeckChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingHandToTopDeckChoice.EligibleCardInstanceIds; }
void ATCG_GameState::ClearPendingHandToTopDeckChoice() { PendingHandToTopDeckChoice.Reset(); }

bool ATCG_GameState::BeginPendingPlayToEmptyZoneChoice(
	int32 PlayerIndex,
	const FTCGEffectChainEntry& ChainEntry,
	const bool bAllowOccupiedZones,
	const FGuid& CardToPlayInstanceId,
	const bool bCanAddToHandInstead,
	const bool bPayAetherCost,
	const bool bTransferControlToPlayer)
{
	if (!IsValidPlayerIndex(PlayerIndex) || PendingPlayToEmptyZoneChoice.bIsPending) return false;
	const FTCGCardInstance* SourceCard = FindCardInstance(ChainEntry.SourceCardInstanceId);
	const FGuid ResolvedCardToPlayId = CardToPlayInstanceId.IsValid()
		? CardToPlayInstanceId
		: ChainEntry.SourceCardInstanceId;
	const FTCGCardInstance* CardToPlay = FindCardInstance(ResolvedCardToPlayId);
	if (!SourceCard
		|| !CardToPlay
		|| (!bTransferControlToPlayer
			&& CardToPlay->OwnerPlayerIndex != PlayerIndex)) return false;
	const ETCGCardLocation RequiredCardToPlayLocation =
		ResolvedCardToPlayId == ChainEntry.SourceCardInstanceId
		&& ChainEntry.SourceLocationAtActivation != ETCGCardLocation::None
			? ChainEntry.SourceLocationAtActivation
			: CardToPlay->Location;
	if (CardToPlay->Location != RequiredCardToPlayLocation) return false;
	PendingPlayToEmptyZoneChoice.Reset();
	PendingPlayToEmptyZoneChoice.bIsPending = true;
	PendingPlayToEmptyZoneChoice.PlayerIndex = PlayerIndex;
	PendingPlayToEmptyZoneChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
	PendingPlayToEmptyZoneChoice.CardToPlayInstanceId = ResolvedCardToPlayId;
	PendingPlayToEmptyZoneChoice.RequiredCardToPlayLocation = RequiredCardToPlayLocation;
	PendingPlayToEmptyZoneChoice.ChainIndex = ChainEntry.ChainIndex;
	PendingPlayToEmptyZoneChoice.bAllowOccupiedZones = bAllowOccupiedZones;
	PendingPlayToEmptyZoneChoice.bPayAetherCost = bPayAetherCost;
	PendingPlayToEmptyZoneChoice.bTransferControlToPlayer = bTransferControlToPlayer;
	PendingPlayToEmptyZoneChoice.bCanAddToHandInstead = bCanAddToHandInstead;
	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		const FName ZoneId = GetFieldZoneId(PlayerIndex, FieldIndex);
		int32 AetherCost = INDEX_NONE;
		if (TryGetAetherCostForExactEffectZone(
				this,
				PlayerIndex,
				ResolvedCardToPlayId,
				ZoneId,
				bAllowOccupiedZones,
				AetherCost,
				bTransferControlToPlayer)
			&& (!bPayAetherCost
				|| CanPlayerAffordAetherCost(PlayerIndex, AetherCost)))
		{
			PendingPlayToEmptyZoneChoice.EligibleZoneIds.Add(ZoneId);
		}
	}
	if (PendingPlayToEmptyZoneChoice.EligibleZoneIds.Num() <= 0
		&& !bCanAddToHandInstead)
	{
		ClearPendingPlayToEmptyZoneChoice();
		return false;
	}
	return true;
}

bool ATCG_GameState::SubmitPendingPlayToEmptyZoneChoice(int32 PlayerIndex, FName ChosenZoneId)
{
	if (!PendingPlayToEmptyZoneChoice.bIsPending || PendingPlayToEmptyZoneChoice.PlayerIndex != PlayerIndex) return false;
	const bool bAddToHand = ChosenZoneId.IsNone()
		&& PendingPlayToEmptyZoneChoice.bCanAddToHandInstead;
	if (!bAddToHand
		&& (ChosenZoneId.IsNone()
			|| !PendingPlayToEmptyZoneChoice.EligibleZoneIds.Contains(ChosenZoneId)))
	{
		return false;
	}
	const FGuid SourceCardId = PendingPlayToEmptyZoneChoice.SourceCardInstanceId;
	const FGuid CardToPlayId = PendingPlayToEmptyZoneChoice.CardToPlayInstanceId.IsValid()
		? PendingPlayToEmptyZoneChoice.CardToPlayInstanceId
		: SourceCardId;
	const bool bAllowOccupiedZones = PendingPlayToEmptyZoneChoice.bAllowOccupiedZones;
	const bool bPayAetherCost = PendingPlayToEmptyZoneChoice.bPayAetherCost;
	const bool bTransferControlToPlayer =
		PendingPlayToEmptyZoneChoice.bTransferControlToPlayer;
	const bool bCanAddToHandInstead = PendingPlayToEmptyZoneChoice.bCanAddToHandInstead;
	const ETCGCardLocation RequiredCardToPlayLocation =
		PendingPlayToEmptyZoneChoice.RequiredCardToPlayLocation;
	const TArray<FGuid> DeferredCardIds = PendingPlayToEmptyZoneChoice.DeferredCardInstanceIds;
	const ETCGCardLocation DeferredCardDestination =
		PendingPlayToEmptyZoneChoice.DeferredCardDestination;
	FGuid ExistingStackId;
	const bool bZoneOccupied = !bAddToHand
		&& FindStackIdInZone(ChosenZoneId, ExistingStackId);
	const FTCGCardInstance* CardToPlay = FindCardInstance(CardToPlayId);
	const bool bCardStillLegal = CardToPlay
		&& (bTransferControlToPlayer
			|| CardToPlay->OwnerPlayerIndex == PlayerIndex)
		&& (RequiredCardToPlayLocation == ETCGCardLocation::None
			|| CardToPlay->Location == RequiredCardToPlayLocation);
	const bool bLegalEffectZone = !bAddToHand
		&& IsExactCardLegalForEffectZone(
			this,
			PlayerIndex,
			CardToPlayId,
			ChosenZoneId,
			bAllowOccupiedZones,
			bTransferControlToPlayer);
	const bool bLegalHandDestination = bAddToHand && bCanAddToHandInstead;
	if (!bCardStillLegal
		|| (!bLegalHandDestination && !bLegalEffectZone))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending play-to-zone choice fizzled Player=%d Zone=%s Reason=CardLocationOrDestinationChanged"),
			PlayerIndex,
			*ChosenZoneId.ToString());
		ClearPendingPlayToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}

	int32 AetherCost = 0;
	if (!bLegalHandDestination
		&& bPayAetherCost
		&& (!TryGetAetherCostForExactEffectZone(
				this,
				PlayerIndex,
				CardToPlayId,
				ChosenZoneId,
				bAllowOccupiedZones,
				AetherCost,
				bTransferControlToPlayer)
			|| !CanPlayerAffordAetherCost(PlayerIndex, AetherCost)))
	{
		ClearPendingPlayToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}
	const bool bAetherSpent = !bPayAetherCost
		|| bLegalHandDestination
		|| SpendAether(PlayerIndex, AetherCost);
	if (!bAetherSpent)
	{
		ClearPendingPlayToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}

	FTCGCardInstance* MutableCardToPlay = FindCardInstance(CardToPlayId);
	const int32 PreviousControllerPlayerIndex = MutableCardToPlay
		? MutableCardToPlay->OwnerPlayerIndex
		: INDEX_NONE;
	const int32 PreviousOriginalOwnerPlayerIndex = MutableCardToPlay
		? MutableCardToPlay->OriginalOwnerPlayerIndex
		: INDEX_NONE;
	const bool bPreviousReturnToOriginalOwner = MutableCardToPlay
		? MutableCardToPlay->bReturnToOriginalOwnerWhenLeavingField
		: false;
	const bool bTransferredControl = !bLegalHandDestination
		&& bTransferControlToPlayer
		&& MutableCardToPlay
		&& MutableCardToPlay->OwnerPlayerIndex != PlayerIndex;
	if (bTransferredControl)
	{
		MutableCardToPlay->OriginalOwnerPlayerIndex =
			MutableCardToPlay->OwnerPlayerIndex;
		MutableCardToPlay->bReturnToOriginalOwnerWhenLeavingField = true;
		MutableCardToPlay->OwnerPlayerIndex = PlayerIndex;
	}

	bool bPlayed = false;
	if (bLegalHandDestination)
	{
		bPlayed = MoveCardToLocation(
			CardToPlayId,
			ETCGCardLocation::Hand,
			ETCGCardMoveReason::CardEffect);
	}
	else if (!bZoneOccupied)
	{
		bPlayed = PlaySourceCardToEmptyZone(CardToPlayId, ChosenZoneId);
	}
	else if (bAllowOccupiedZones)
	{
		const FTCGCardInstance* CurrentActiveCard =
			FindTopCardInStack(ExistingStackId);
		bPlayed = CurrentActiveCard
			&& PlayCardOnUnitByEffect(
				CardToPlayId,
				CurrentActiveCard->CardInstanceId);
	}
	if (!bPlayed)
	{
		if (bTransferredControl && MutableCardToPlay)
		{
			MutableCardToPlay->OwnerPlayerIndex = PreviousControllerPlayerIndex;
			MutableCardToPlay->OriginalOwnerPlayerIndex =
				PreviousOriginalOwnerPlayerIndex;
			MutableCardToPlay->bReturnToOriginalOwnerWhenLeavingField =
				bPreviousReturnToOriginalOwner;
		}
		if (bPayAetherCost && !bLegalHandDestination && AetherCost > 0)
		{
			GainAether(PlayerIndex, AetherCost);
		}
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending play-to-zone choice fizzled Player=%d Zone=%s AllowOccupied=%s Reason=ZoneOrSourceNoLongerValid"),
			PlayerIndex,
			*ChosenZoneId.ToString(),
			bAllowOccupiedZones ? TEXT("true") : TEXT("false"));
		ClearPendingPlayToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}
	const FString DestinationLabel = bAddToHand
		? TEXT("Hand")
		: ChosenZoneId.ToString();
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Pending card-destination choice submitted Player=%d Destination=%s Occupied=%s PaidAether=%d"),
		PlayerIndex,
		*DestinationLabel,
		bZoneOccupied ? TEXT("true") : TEXT("false"),
		bPayAetherCost ? AetherCost : 0);

	// The played card is already on the board before this deferred movement. This
	// ordering is gameplay-significant: its watchers may now trigger when the rest
	// of a revealed group is sent from the deck to the graveyard.
	bool bMovedDeferredCards = true;
	if (!DeferredCardIds.IsEmpty())
	{
		if (DeferredCardDestination == ETCGCardLocation::Graveyard)
		{
			bMovedDeferredCards = MoveCardsToLocationSimultaneously(
				DeferredCardIds,
				ETCGCardLocation::Graveyard,
				ETCGCardMoveReason::CardEffectSend);
		}
		else
		{
			for (const FGuid& DeferredCardId : DeferredCardIds)
			{
				bMovedDeferredCards &= MoveCardToBottomOfDeck(DeferredCardId);
			}
		}
	}
	ClearPendingPlayToEmptyZoneChoice();
	ResumeSuspendedEffectResolution(bMovedDeferredCards);
	return bMovedDeferredCards;
}

bool ATCG_GameState::HasPendingPlayToEmptyZoneChoice() const { return PendingPlayToEmptyZoneChoice.bIsPending; }
void ATCG_GameState::GetPendingPlayToEmptyZoneChoiceOptions(TArray<FName>& OutZoneIds) const { OutZoneIds = PendingPlayToEmptyZoneChoice.EligibleZoneIds; }
void ATCG_GameState::ClearPendingPlayToEmptyZoneChoice() { PendingPlayToEmptyZoneChoice.Reset(); }

bool ATCG_GameState::BeginPendingAttachSourceToWaterUnitChoice(int32 PlayerIndex, const FTCGEffectChainEntry& ChainEntry)
{
	if (!IsValidPlayerIndex(PlayerIndex) || PendingAttachSourceToWaterUnitChoice.bIsPending) return false;
	const FTCGCardInstance* SourceCard = FindCardInstance(ChainEntry.SourceCardInstanceId);
	if (!SourceCard) return false;
	PendingAttachSourceToWaterUnitChoice.Reset();
	PendingAttachSourceToWaterUnitChoice.bIsPending = true;
	PendingAttachSourceToWaterUnitChoice.PlayerIndex = PlayerIndex;
	PendingAttachSourceToWaterUnitChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
	PendingAttachSourceToWaterUnitChoice.ChainIndex = ChainEntry.ChainIndex;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex) continue;
		if (Card.Location != ETCGCardLocation::Board) continue;
		if (Card.CardInstanceId == ChainEntry.SourceCardInstanceId) continue;
		if (Card.Element != ETCGCardElement::Water) continue;
		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId) continue;
		PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds.Add(Card.CardInstanceId);
	}
	if (PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds.Num() <= 0)
	{
		ClearPendingAttachSourceToWaterUnitChoice();
		return false;
	}
	return true;
}

bool ATCG_GameState::SubmitPendingAttachSourceToWaterUnitChoice(int32 PlayerIndex, const FGuid& ChosenTargetCardInstanceId)
{
	if (!PendingAttachSourceToWaterUnitChoice.bIsPending || PendingAttachSourceToWaterUnitChoice.PlayerIndex != PlayerIndex) return false;
	if (!ChosenTargetCardInstanceId.IsValid() || !PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds.Contains(ChosenTargetCardInstanceId)) return false;
	const bool bAttached = AttachSourceCardUnderWaterUnit(PendingAttachSourceToWaterUnitChoice.SourceCardInstanceId, ChosenTargetCardInstanceId);
	if (!bAttached)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending attach-source choice fizzled Player=%d Reason=SourceOrTargetNoLongerValid"),
			PlayerIndex);
		ClearPendingAttachSourceToWaterUnitChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Pending attach source to unit choice submitted Player=%d"), PlayerIndex);
	ClearPendingAttachSourceToWaterUnitChoice();
	ResumeSuspendedEffectResolution(true);
	return true;
}

bool ATCG_GameState::HasPendingAttachSourceToWaterUnitChoice() const { return PendingAttachSourceToWaterUnitChoice.bIsPending; }
void ATCG_GameState::GetPendingAttachSourceToWaterUnitChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds; }
void ATCG_GameState::ClearPendingAttachSourceToWaterUnitChoice() { PendingAttachSourceToWaterUnitChoice.Reset(); }

bool ATCG_GameState::BeginPendingPlayGraveyardCardToEmptyZoneChoice(
int32 PlayerIndex,
const FTCGEffectTargetFilter& TargetFilter,
const FTCGEffectChainEntry& ChainEntry,
const bool bCanCancel,
const bool bAllowOccupiedZones,
const bool bPayAetherCost)
{
ClearPendingPlayGraveyardCardToEmptyZoneChoice();

if (!IsValidPlayerIndex(PlayerIndex))
{
return false;
}

PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending = true;
PendingPlayGraveyardCardToEmptyZoneChoice.PlayerIndex = PlayerIndex;
PendingPlayGraveyardCardToEmptyZoneChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
PendingPlayGraveyardCardToEmptyZoneChoice.ChainIndex = ChainEntry.ChainIndex;
PendingPlayGraveyardCardToEmptyZoneChoice.bCanCancel = bCanCancel;
PendingPlayGraveyardCardToEmptyZoneChoice.bAllowOccupiedZones = bAllowOccupiedZones;
PendingPlayGraveyardCardToEmptyZoneChoice.bPayAetherCost = bPayAetherCost;

const int32 RequiredOwnerPlayerIndex =
TargetFilter.OwnerMode == ETCGEffectTargetMode::Opponent
? 1 - PlayerIndex
: PlayerIndex;

FTCGEffectTargetFilter GraveyardFilter = MakeTypedLocationChoiceFilter(
TargetFilter,
ETCGCardLocation::Graveyard);
PendingPlayGraveyardCardToEmptyZoneChoice.TargetFilter = GraveyardFilter;

TMap<FGuid, TArray<FName>> LegalZonesByCard;

for (const FTCGCardInstance& Card : MatchCards)
{
	if (Card.OwnerPlayerIndex != RequiredOwnerPlayerIndex
		|| !IsCardEligibleForEffectTarget(
			Card,
			GraveyardFilter,
			PlayerIndex,
			ChainEntry.SourceCardInstanceId))
	{
		continue;
	}

	TArray<FName> LegalZoneIds;
	GetExactLegalEffectZonesForCard(
		this,
		RequiredOwnerPlayerIndex,
		Card.CardInstanceId,
		bAllowOccupiedZones,
		LegalZoneIds);
	if (bPayAetherCost)
	{
		LegalZoneIds.RemoveAll(
			[this,
				PlayerIndex,
				RequiredOwnerPlayerIndex,
				CardInstanceId = Card.CardInstanceId,
				bAllowOccupiedZones](const FName ZoneId)
			{
				int32 AetherCost = INDEX_NONE;
				return !TryGetAetherCostForExactEffectZone(
						this,
						RequiredOwnerPlayerIndex,
						CardInstanceId,
						ZoneId,
						bAllowOccupiedZones,
						AetherCost)
					|| !CanPlayerAffordAetherCost(PlayerIndex, AetherCost);
			});
	}
	if (!LegalZoneIds.IsEmpty())
	{
		LegalZonesByCard.Add(Card.CardInstanceId, MoveTemp(LegalZoneIds));
	}
}

// The chooser is two-stage: select the graveyard card first, then select one
// of that exact card's destinations. Preserve the full legal pair relation so
// a cheaper candidate cannot hide a valid discounted overlay for another card.
TArray<FGuid> CandidateCardIds;
LegalZonesByCard.GetKeys(CandidateCardIds);
CandidateCardIds.Sort(
	[this](const FGuid& A, const FGuid& B)
	{
		const FTCGCardInstance* CardA = FindCardInstance(A);
		const FTCGCardInstance* CardB = FindCardInstance(B);
		return CardA && CardB
			? CardA->LocationIndex < CardB->LocationIndex
			: A.ToString() < B.ToString();
	});
for (const FGuid& CandidateCardId : CandidateCardIds)
{
	PendingPlayGraveyardCardToEmptyZoneChoice.EligibleCardInstanceIds.Add(
		CandidateCardId);
	for (const FName ZoneId : LegalZonesByCard.FindChecked(CandidateCardId))
	{
		PendingPlayGraveyardCardToEmptyZoneChoice.EligibleZoneIds.AddUnique(ZoneId);
		PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairCardInstanceIds.Add(
			CandidateCardId);
		PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairZoneIds.Add(ZoneId);
	}
}

const bool bStarted =
PendingPlayGraveyardCardToEmptyZoneChoice.EligibleCardInstanceIds.Num() > 0
&& PendingPlayGraveyardCardToEmptyZoneChoice.EligibleZoneIds.Num() > 0;

if (!bStarted)
{
ClearPendingPlayGraveyardCardToEmptyZoneChoice();
return false;
}

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Pending play graveyard card to zone choice started Player=%d Cards=%d Zones=%d AllowOccupied=%s"),
PlayerIndex,
PendingPlayGraveyardCardToEmptyZoneChoice.EligibleCardInstanceIds.Num(),
PendingPlayGraveyardCardToEmptyZoneChoice.EligibleZoneIds.Num(),
bAllowOccupiedZones ? TEXT("true") : TEXT("false"));

return true;
}

bool ATCG_GameState::SubmitPendingPlayGraveyardCardToEmptyZoneChoice(int32 PlayerIndex, const FGuid& ChosenCardInstanceId, FName ChosenZoneId)
{
	if (!PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending || PendingPlayGraveyardCardToEmptyZoneChoice.PlayerIndex != PlayerIndex) return false;
	if (!ChosenCardInstanceId.IsValid() || !PendingPlayGraveyardCardToEmptyZoneChoice.EligibleCardInstanceIds.Contains(ChosenCardInstanceId)) return false;
	if (ChosenZoneId.IsNone() || !PendingPlayGraveyardCardToEmptyZoneChoice.EligibleZoneIds.Contains(ChosenZoneId)) return false;
	bool bWasExposedAsLegalPair = false;
	for (int32 PairIndex = 0;
		PairIndex < PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairCardInstanceIds.Num();
		++PairIndex)
	{
		if (PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairZoneIds.IsValidIndex(PairIndex)
			&& PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairCardInstanceIds[PairIndex]
				== ChosenCardInstanceId
			&& PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairZoneIds[PairIndex]
				== ChosenZoneId)
		{
			bWasExposedAsLegalPair = true;
			break;
		}
	}
	if (!bWasExposedAsLegalPair) return false;
	const bool bAllowOccupiedZones =
		PendingPlayGraveyardCardToEmptyZoneChoice.bAllowOccupiedZones;
	const FTCGCardInstance* ChosenCard = FindCardInstance(ChosenCardInstanceId);
	if (!ChosenCard
		|| !IsCardEligibleForEffectTarget(
			*ChosenCard,
			PendingPlayGraveyardCardToEmptyZoneChoice.TargetFilter,
			PlayerIndex,
			PendingPlayGraveyardCardToEmptyZoneChoice.SourceCardInstanceId)
		|| !IsExactCardLegalForEffectZone(
			this,
			ChosenCard->OwnerPlayerIndex,
			ChosenCardInstanceId,
			ChosenZoneId,
			bAllowOccupiedZones))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending graveyard-play choice fizzled Player=%d Zone=%s Reason=CardZonePairNoLongerLegal"),
			PlayerIndex,
			*ChosenZoneId.ToString());
		ClearPendingPlayGraveyardCardToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}

	const bool bPayAetherCost =
		PendingPlayGraveyardCardToEmptyZoneChoice.bPayAetherCost;
	int32 AetherCost = 0;
	if (bPayAetherCost
		&& (!TryGetAetherCostForExactEffectZone(
				this,
				ChosenCard->OwnerPlayerIndex,
				ChosenCardInstanceId,
				ChosenZoneId,
				bAllowOccupiedZones,
				AetherCost)
			|| !CanPlayerAffordAetherCost(PlayerIndex, AetherCost)))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending paid graveyard-play choice fizzled Player=%d Cost=%d Reason=CannotAffordCurrentCost"),
			PlayerIndex,
			AetherCost);
		ClearPendingPlayGraveyardCardToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}

	FGuid ExistingStackId;
	const bool bZoneOccupied = FindStackIdInZone(ChosenZoneId, ExistingStackId);
	const bool bAetherSpent = !bPayAetherCost || SpendAether(PlayerIndex, AetherCost);
	if (!bAetherSpent)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending paid graveyard-play choice fizzled Player=%d Cost=%d Reason=SpendFailed"),
			PlayerIndex,
			AetherCost);
		ClearPendingPlayGraveyardCardToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}

	bool bPlayed = false;
	if (!bZoneOccupied)
	{
		bPlayed = PlayGraveyardCardToEmptyZone(ChosenCardInstanceId, ChosenZoneId);
	}
	else if (bAllowOccupiedZones)
	{
		const FTCGCardInstance* CurrentActiveCard =
			FindTopCardInStack(ExistingStackId);
		bPlayed = CurrentActiveCard
			&& PlayCardOnUnitByEffect(
				ChosenCardInstanceId,
				CurrentActiveCard->CardInstanceId);
	}
	if (!bPlayed)
	{
		if (bPayAetherCost && !GainAether(PlayerIndex, AetherCost))
		{
			UE_LOG(LogTemp, Error,
				TEXT("TCG Effect: Failed to refund paid graveyard-play choice Player=%d Cost=%d"),
				PlayerIndex,
				AetherCost);
		}
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Pending graveyard-play choice fizzled Player=%d Zone=%s AllowOccupied=%s Reason=CardOrZoneNoLongerValid"),
			PlayerIndex,
			*ChosenZoneId.ToString(),
			bAllowOccupiedZones ? TEXT("true") : TEXT("false"));
		ClearPendingPlayGraveyardCardToEmptyZoneChoice();
		ResumeSuspendedEffectResolution(false);
		return false;
	}
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Pending play graveyard card to zone choice submitted Player=%d Zone=%s Occupied=%s PaidAether=%d"),
		PlayerIndex,
		*ChosenZoneId.ToString(),
		bZoneOccupied ? TEXT("true") : TEXT("false"),
		bPayAetherCost ? AetherCost : 0);
	ClearPendingPlayGraveyardCardToEmptyZoneChoice();
	ResumeSuspendedEffectResolution(true);
	return true;
}

bool ATCG_GameState::CancelPendingPlayGraveyardCardToEmptyZoneChoice(const int32 PlayerIndex)
{
	if (!PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending
		|| !PendingPlayGraveyardCardToEmptyZoneChoice.bCanCancel
		|| PendingPlayGraveyardCardToEmptyZoneChoice.PlayerIndex != PlayerIndex)
	{
		return false;
	}

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Pending graveyard play declined Player=%d"),
		PlayerIndex);
	ClearPendingPlayGraveyardCardToEmptyZoneChoice();
	ResumeSuspendedEffectResolution(false);
	return true;
}

bool ATCG_GameState::HasPendingPlayGraveyardCardToEmptyZoneChoice() const { return PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending; }
void ATCG_GameState::GetPendingPlayGraveyardCardToEmptyZoneCardOptions(TArray<FGuid>& OutCardInstanceIds) const { OutCardInstanceIds = PendingPlayGraveyardCardToEmptyZoneChoice.EligibleCardInstanceIds; }
void ATCG_GameState::GetPendingPlayGraveyardCardToEmptyZoneZoneOptions(TArray<FName>& OutZoneIds) const { OutZoneIds = PendingPlayGraveyardCardToEmptyZoneChoice.EligibleZoneIds; }
void ATCG_GameState::ClearPendingPlayGraveyardCardToEmptyZoneChoice() { PendingPlayGraveyardCardToEmptyZoneChoice.Reset(); }
