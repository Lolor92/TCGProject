#include "GameState/TCG_GameState.h"
#include "GameState/TCG_CardMovementService.h"
#include "GameState/TCG_CardQueryService.h"
#include "GameState/TCG_PresentationConstants.h"

namespace
{
	const FName DebugCard_WaterRoundBonus = "Ripplemare";
}

int32 ATCG_GameState::SendTopDeckCardsToGraveyard(
	int32 PlayerIndex,
	int32 Count,
	TArray<FGuid>* OutSentCardInstanceIds)
{
	return UTCG_CardMovementService::SendTopDeckCardsToGraveyard(
		this,
		PlayerIndex,
		Count,
		ETCGCardMoveReason::CardEffect,
		OutSentCardInstanceIds);
}

bool ATCG_GameState::SendTopDeckCardsToGraveyardForBothPlayers(
	int32 Count,
	TArray<FGuid>* OutPlayer0SentCardInstanceIds,
	TArray<FGuid>* OutPlayer1SentCardInstanceIds)
{
	return UTCG_CardMovementService::SendTopDeckCardsToGraveyardForBothPlayers(
		this,
		Count,
		ETCGCardMoveReason::CardEffect,
		OutPlayer0SentCardInstanceIds,
		OutPlayer1SentCardInstanceIds);
}

bool ATCG_GameState::GrantTemporaryAttackToUnits(int32 PlayerIndex, const FTCGEffectTargetFilter& TargetFilter, int32 Amount)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Amount == 0) return false;
	int32 ChangedCount = 0;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex || Card.Location != ETCGCardLocation::Board) continue;
		if (TargetFilter.bRequireElement && Card.Element != TargetFilter.RequiredElement) continue;
		if (!UTCG_CardQueryService::DoesCardMatchKindFilter(this, Card, TargetFilter)) continue;
		if (TargetFilter.bRequireTopCard)
		{
			const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
			if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId) continue;
		}
		Card.AttackModifier += Amount;
		FTCGTemporaryAttackBoost Record;
		Record.TargetCardInstanceId = Card.CardInstanceId;
		Record.Amount = Amount;
		Record.RoundApplied = RoundNumber;
		Record.bExpiresAtEndOfBattlePhase = false;
		TemporaryAttackBoosts.Add(Record);
		ChangedCount++;
	}
	if (ChangedCount > 0)
	{
		RegisterConcurrentEffectPresentationHold(
			TCGPresentationTiming::StatChangePulseDurationSeconds);
	}
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Round attack bonus Player=%d Amount=%d Changed=%d Round=%d"), PlayerIndex, Amount, ChangedCount, RoundNumber);
	return ChangedCount > 0;
}

bool ATCG_GameState::GrantBattlePhaseAttackToUnits(
	int32 PlayerIndex,
	const FTCGEffectTargetFilter& TargetFilter,
	int32 Amount)
{
	if (!IsValidPlayerIndex(PlayerIndex) || Amount == 0)
	{
		return false;
	}

	int32 ChangedCount = 0;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex || Card.Location != ETCGCardLocation::Board)
		{
			continue;
		}
		if (TargetFilter.bRequireElement && Card.Element != TargetFilter.RequiredElement)
		{
			continue;
		}
		if (!UTCG_CardQueryService::DoesCardMatchKindFilter(this, Card, TargetFilter))
		{
			continue;
		}
		if (TargetFilter.bRequireTopCard)
		{
			const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
			if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
			{
				continue;
			}
		}

		Card.AttackModifier += Amount;

		FTCGTemporaryAttackBoost Record;
		Record.TargetCardInstanceId = Card.CardInstanceId;
		Record.Amount = Amount;
		Record.RoundApplied = RoundNumber;
		Record.bExpiresAtEndOfBattlePhase = true;
		TemporaryAttackBoosts.Add(Record);
		ChangedCount++;
	}
	if (ChangedCount > 0)
	{
		RegisterConcurrentEffectPresentationHold(
			TCGPresentationTiming::StatChangePulseDurationSeconds);
	}

	return ChangedCount > 0;
}

bool ATCG_GameState::GrantBattlePhaseAttackToUnit(
	const FGuid& TargetCardInstanceId,
	int32 Amount)
{
	if (Amount == 0)
	{
		return false;
	}

	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	if (!TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetCard->StackId.IsValid())
	{
		return false;
	}
	const FTCGCardInstance* CurrentTopCard = FindTopCardInStack(TargetCard->StackId);
	if (!CurrentTopCard || CurrentTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	TargetCard->AttackModifier += Amount;

	FTCGTemporaryAttackBoost Record;
	Record.TargetCardInstanceId = TargetCard->CardInstanceId;
	Record.Amount = Amount;
	Record.RoundApplied = RoundNumber;
	Record.bExpiresAtEndOfBattlePhase = true;
	TemporaryAttackBoosts.Add(Record);
	RegisterConcurrentEffectPresentationHold(
		TCGPresentationTiming::StatChangePulseDurationSeconds);
	return true;
}

void ATCG_GameState::ClearExpiredTemporaryAttackBoosts()
{
	bool bVisibleAttackChanged = false;
	for (int32 Index = TemporaryAttackBoosts.Num() - 1; Index >= 0; --Index)
	{
		const FTCGTemporaryAttackBoost Record = TemporaryAttackBoosts[Index];
		if (Record.RoundApplied == RoundNumber) continue;
		if (FTCGCardInstance* Card = FindCardInstance(Record.TargetCardInstanceId))
		{
			Card->AttackModifier -= Record.Amount;
			const FTCGCardInstance* TopCard =
				Card->Location == ETCGCardLocation::Board && Card->StackId.IsValid()
					? FindTopCardInStack(Card->StackId)
					: nullptr;
			bVisibleAttackChanged |= Record.Amount != 0
				&& TopCard
				&& TopCard->CardInstanceId == Card->CardInstanceId;
		}
		TemporaryAttackBoosts.RemoveAt(Index);
	}
	if (bVisibleAttackChanged)
	{
		RegisterConcurrentEffectPresentationHold(
			TCGPresentationTiming::StatChangePulseDurationSeconds);
	}
}

void ATCG_GameState::ClearBattlePhaseTemporaryAttackBoosts()
{
	bool bVisibleAttackChanged = false;
	for (int32 Index = TemporaryAttackBoosts.Num() - 1; Index >= 0; --Index)
	{
		const FTCGTemporaryAttackBoost Record = TemporaryAttackBoosts[Index];
		if (!Record.bExpiresAtEndOfBattlePhase)
		{
			continue;
		}

		if (FTCGCardInstance* Card = FindCardInstance(Record.TargetCardInstanceId))
		{
			Card->AttackModifier -= Record.Amount;
			const FTCGCardInstance* TopCard =
				Card->Location == ETCGCardLocation::Board && Card->StackId.IsValid()
					? FindTopCardInStack(Card->StackId)
					: nullptr;
			bVisibleAttackChanged |= Record.Amount != 0
				&& TopCard
				&& TopCard->CardInstanceId == Card->CardInstanceId;
		}
		TemporaryAttackBoosts.RemoveAt(Index);
	}
	if (bVisibleAttackChanged)
	{
		RegisterConcurrentEffectPresentationHold(
			TCGPresentationTiming::StatChangePulseDurationSeconds);
	}
}

void ATCG_GameState::RunDebugWaterGraveyardBoostScenario()
{
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: WaterRoundBonus scenario start"));
	MatchCards.Empty();
	StartMatch();
	SetPhase(ETCGMatchPhase::Placement);
	SetCurrentTurnPlayer(0);

	FTCGCardInstance& Watcher = AddDebugCardInstance(DebugCard_WaterRoundBonus, ETCGCardElement::Water, 2, 0, ETCGCardLocation::Board);
	Watcher.ZoneId = GetFieldZoneId(0, 0);
	Watcher.StackId = FGuid::NewGuid();
	Watcher.StackIndex = 0;
	const FGuid WatcherId = Watcher.CardInstanceId;

	FTCGCardInstance& Ally = AddCardInstance("Debug_Water_Ally", ETCGCardElement::Water, 3, 0, ETCGCardLocation::Board);
	Ally.ZoneId = GetFieldZoneId(0, 1);
	Ally.StackId = FGuid::NewGuid();
	Ally.StackIndex = 0;
	const FGuid AllyId = Ally.CardInstanceId;

	FTCGCardInstance& Other = AddCardInstance("Debug_Earth_Ally", ETCGCardElement::Earth, 5, 0, ETCGCardLocation::Board);
	Other.ZoneId = GetFieldZoneId(0, 2);
	Other.StackId = FGuid::NewGuid();
	Other.StackIndex = 0;
	const FGuid OtherId = Other.CardInstanceId;

	AddCardInstance("Debug_Water_Mill_A", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Deck);
	AddCardInstance("Debug_Water_Mill_B", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Deck);

	const int32 WatcherBefore = GetFinalAttack(WatcherId);
	const int32 AllyBefore = GetFinalAttack(AllyId);
	const int32 OtherBefore = GetFinalAttack(OtherId);
	const int32 SentCount = SendTopDeckCardsToGraveyard(0, 2);
	const int32 WatcherAfter = GetFinalAttack(WatcherId);
	const int32 AllyAfter = GetFinalAttack(AllyId);
	const int32 OtherAfter = GetFinalAttack(OtherId);

	RoundNumber++;
	ClearExpiredTemporaryAttackBoosts();

	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: WaterRoundBonus summary Sent=%d Watcher=%d/%d/%d Ally=%d/%d/%d Other=%d/%d/%d Temp=%d Round=%d"),
		SentCount,
		WatcherBefore, WatcherAfter, GetFinalAttack(WatcherId),
		AllyBefore, AllyAfter, GetFinalAttack(AllyId),
		OtherBefore, OtherAfter, GetFinalAttack(OtherId),
		TemporaryAttackBoosts.Num(),
		RoundNumber);
	EndMatch(ETCGMatchResult::Draw);
}
