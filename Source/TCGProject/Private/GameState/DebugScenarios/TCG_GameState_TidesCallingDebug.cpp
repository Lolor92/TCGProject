#include "GameState/TCG_GameState.h"

namespace
{
	const FName DebugCard_TidesCalling = "Debug_Water_TidesCalling";
	const FName DebugCard_DreampoolMirechant = "Mirechant";
	const FName DebugCard_Draw2Return1 = "Shadewell";

	FTCGCardEffectRef MakeTidesCallingFromDeckToGraveyardEffect()
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnSentToGraveyard;
		EffectRef.bOptional = true;
		FTCGEffectStep PlayStep;
		PlayStep.StepType = ETCGEffectStepType::PlaySourceToEmptyZone;
		PlayStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		EffectRef.Steps.Add(PlayStep);
		return EffectRef;
	}

	FTCGCardEffectRef MakeTidesCallingOnPlayEffect()
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnPlay;
		EffectRef.bOptional = true;
		FTCGEffectStep MillStep;
		MillStep.StepType = ETCGEffectStepType::SendTopDeckCardToGraveyard;
		MillStep.TargetMode = ETCGEffectTargetMode::Controller;
		EffectRef.Steps.Add(MillStep);
		FTCGEffectStep ThenStep;
		ThenStep.StepType = ETCGEffectStepType::Then;
		EffectRef.Steps.Add(ThenStep);
		FTCGEffectStep RecycleStep;
		RecycleStep.StepType = ETCGEffectStepType::MoveGraveyardCardToBottomDeck;
		RecycleStep.TargetMode = ETCGEffectTargetMode::Controller;
		RecycleStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		RecycleStep.Value = 1;
		RecycleStep.bRequiresPreviousStepSuccess = true;
		EffectRef.Steps.Add(RecycleStep);
		return EffectRef;
	}

	FTCGCardEffectRef MakeMirechantFromDeckToGraveyardEffect()
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnSentToGraveyard;
		EffectRef.bOptional = true;
		FTCGEffectStep AttachStep;
		AttachStep.StepType = ETCGEffectStepType::AttachSourceToUnitMaterial;
		AttachStep.TargetMode = ETCGEffectTargetMode::Controller;
		AttachStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		AttachStep.TargetFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		AttachStep.TargetFilter.RequiredLocation = ETCGCardLocation::Board;
		AttachStep.TargetFilter.bRequireTopCard = true;
		AttachStep.TargetFilter.bRequireElement = true;
		AttachStep.TargetFilter.RequiredElement = ETCGCardElement::Water;
		EffectRef.Steps.Add(AttachStep);
		return EffectRef;
	}

	FTCGCardEffectRef MakeDraw2Return1FromDeckToGraveyardEffect()
	{
		FTCGCardEffectRef EffectRef;
		EffectRef.Trigger = ETCGEffectTrigger::OnSentToGraveyard;
		EffectRef.bOptional = true;

		FTCGEffectStep DrawStep;
		DrawStep.StepType = ETCGEffectStepType::DrawCards;
		DrawStep.TargetMode = ETCGEffectTargetMode::Controller;
		DrawStep.Value = 2;
		DrawStep.SelectionMode = ETCGEffectSelectionMode::Automatic;
		EffectRef.Steps.Add(DrawStep);

		FTCGEffectStep ThenStep;
		ThenStep.StepType = ETCGEffectStepType::Then;
		EffectRef.Steps.Add(ThenStep);

		FTCGEffectStep ReturnStep;
		ReturnStep.StepType = ETCGEffectStepType::MoveHandCardToTopDeck;
		ReturnStep.TargetMode = ETCGEffectTargetMode::Controller;
		ReturnStep.Value = 1;
		ReturnStep.SelectionMode = ETCGEffectSelectionMode::PlayerChoice;
		ReturnStep.bRequiresPreviousStepSuccess = true;
		EffectRef.Steps.Add(ReturnStep);

		return EffectRef;
	}

	bool IsTidesCallingCard(const FTCGCardInstance* Card)
	{
		return Card && Card->CardDefinitionId == DebugCard_TidesCalling;
	}

	bool IsMirechantCard(const FTCGCardInstance* Card)
	{
		return Card && Card->CardDefinitionId == DebugCard_DreampoolMirechant;
	}

	bool IsDraw2Return1Card(const FTCGCardInstance* Card)
	{
		return Card && Card->CardDefinitionId == DebugCard_Draw2Return1;
	}

	int32 GetContinuousAttackBonusForStack(ATCG_GameState* GameState, const FTCGCardInstance& TopCard)
	{
		if (!GameState || !TopCard.StackId.IsValid()) return 0;

		int32 Bonus = 0;
		TArray<FTCGCardInstance> StackCards;
		GameState->GetCardsInStack(TopCard.StackId, StackCards);
		for (const FTCGCardInstance& StackCard : StackCards)
		{
			if (StackCard.StackIndex > TopCard.StackIndex) continue;

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(StackCard, EffectRefs);
			if (EffectRefs.Num() <= 0 && IsMirechantCard(&StackCard))
			{
				FTCGCardEffectRef MirechantPassive;
				MirechantPassive.Trigger = ETCGEffectTrigger::None;
				FTCGEffectStep PassiveStep;
				PassiveStep.StepType = ETCGEffectStepType::ModifyAttack;
				PassiveStep.TargetMode = ETCGEffectTargetMode::SourceCard;
				PassiveStep.ValueMode = ETCGEffectValueMode::ElementCardsInControllerGraveyard;
				PassiveStep.TargetFilter.bRequireElement = true;
				PassiveStep.TargetFilter.RequiredElement = ETCGCardElement::Water;
				MirechantPassive.Steps.Add(PassiveStep);
				EffectRefs.Add(MirechantPassive);
			}

			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				if (EffectRef.Trigger != ETCGEffectTrigger::None) continue;
				for (const FTCGEffectStep& Step : EffectRef.Steps)
				{
					if (Step.StepType != ETCGEffectStepType::ModifyAttack) continue;
					if (Step.ValueMode == ETCGEffectValueMode::WaterCardsInControllerGraveyard)
					{
						Bonus += GameState->CountCardsInLocationByElement(TopCard.OwnerPlayerIndex, ETCGCardLocation::Graveyard, ETCGCardElement::Water);
					}
					else if (Step.ValueMode == ETCGEffectValueMode::ElementCardsInControllerGraveyard)
					{
						Bonus += GameState->CountCardsInLocationByElement(TopCard.OwnerPlayerIndex, ETCGCardLocation::Graveyard, Step.TargetFilter.RequiredElement);
					}
				}
			}
		}
		return Bonus;
	}

	int32 GetFinalAttackPreviewWithContinuousEffects(ATCG_GameState* GameState, const FGuid& CardInstanceId)
	{
		const FTCGCardInstance* Card = GameState ? GameState->FindCardInstance(CardInstanceId) : nullptr;
		if (!Card) return 0;
		return Card->BaseAttack + Card->AttackModifier + GetContinuousAttackBonusForStack(GameState, *Card);
	}

	void QueueOnPlayChainAfterCurrentChain(
		ATCG_GameState* GameState,
		const FGuid& SourceCardInstanceId,
		ETCGCardLocation PreviousLocation)
	{
		if (!GameState || !SourceCardInstanceId.IsValid()) return;
		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
		if (!SourceCard || SourceCard->Location != ETCGCardLocation::Board) return;

		TArray<FTCGEffectChainEntry> OnPlayChain;
		GameState->BuildStackOnPlayEffectChain(SourceCardInstanceId, OnPlayChain);
		if (OnPlayChain.Num() <= 0 && IsTidesCallingCard(SourceCard))
		{
			GameState->AddCardEffectRefToChain(
				OnPlayChain,
				SourceCardInstanceId,
				SourceCardInstanceId,
				MakeTidesCallingOnPlayEffect());
		}
		GameState->AppendUnitPlayedResponsesToEventChain(
			SourceCardInstanceId,
			OnPlayChain);
		if (PreviousLocation == ETCGCardLocation::Graveyard)
		{
			GameState->AppendCardPlayedFromGraveyardTriggersToEventChain(
				SourceCardInstanceId,
				OnPlayChain);
		}
		GameState->QueueEffectChainAfterCurrentResolution(OnPlayChain);
	}
}

int32 ATCG_GameState::CountCardsInLocationByElement(int32 PlayerIndex, ETCGCardLocation Location, ETCGCardElement Element) const
{
	if (!IsValidPlayerIndex(PlayerIndex)) return 0;
	int32 Count = 0;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == Location && Card.Element == Element) Count++;
	}
	return Count;
}

bool ATCG_GameState::MoveCardToBottomOfDeck(
	const FGuid& CardInstanceId,
	const ETCGCardMoveReason MoveReason)
{
	FTCGCardInstance* CardToMove = FindCardInstance(CardInstanceId);
	if (!CardToMove || !IsValidPlayerIndex(CardToMove->OwnerPlayerIndex)) return false;
	const FTCGCardInstance BeforeSnapshot = *CardToMove;
	const int32 PlayerIndex = CardToMove->OwnerPlayerIndex;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == ETCGCardLocation::Deck) Card.LocationIndex += 1;
	}
	CardToMove->Location = ETCGCardLocation::Deck;
	CardToMove->LocationIndex = 0;
	CardToMove->ZoneId = NAME_None;
	CardToMove->StackId.Invalidate();
	CardToMove->StackIndex = INDEX_NONE;
	CardToMove->BurnStacks.Reset();
	CardToMove->BurnTickSerial = 0;
	CardToMove->LastBurnTickDamage = 0;
	CardToMove->BurnRemainingTurns = 0;
	CardToMove->BurnDamagePerTick = 0;
	CardToMove->BurnAppliedPlacementStepIndex = INDEX_NONE;
	NotifyCardMovementPresentation(
		BeforeSnapshot,
		*CardToMove,
		MoveReason,
		MoveReason == ETCGCardMoveReason::Mulligan
			? ETCGCardTravelStyle::Return
			: ETCGCardTravelStyle::Recover);
	return true;
}

bool ATCG_GameState::AttachSourceCardUnderWaterUnit(const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId)
{
	FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	if (!SourceCard || !TargetCard) return false;
	if (SourceCard->Location != ETCGCardLocation::Graveyard) return false;
	if (TargetCard->Location != ETCGCardLocation::Board || !TargetCard->StackId.IsValid()) return false;
	if (SourceCard->OwnerPlayerIndex != TargetCard->OwnerPlayerIndex) return false;
	const FTCGCardInstance* CurrentTargetTop = FindTopCardInStack(TargetCard->StackId);
	if (!CurrentTargetTop || CurrentTargetTop->CardInstanceId != TargetCardInstanceId)
	{
		// A recorded Unit target is an exact identity. If a higher chain link
		// covered it, that card is now Essence and must not redirect the attach
		// to the replacement Unit occupying the same stack.
		return false;
	}

	const FGuid TargetStackId = TargetCard->StackId;
	const FName TargetZoneId = TargetCard->ZoneId;
	const FTCGCardInstance BeforeSnapshot = *SourceCard;
	SourceCard->BurnStacks.Reset();
	SourceCard->BurnTickSerial = 0;
	SourceCard->LastBurnTickDamage = 0;
	SourceCard->BurnRemainingTurns = 0;
	SourceCard->BurnDamagePerTick = 0;
	SourceCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board && Card.StackId == TargetStackId) Card.StackIndex += 1;
	}

	SourceCard->Location = ETCGCardLocation::Board;
	SourceCard->LocationIndex = INDEX_NONE;
	SourceCard->ZoneId = TargetZoneId;
	SourceCard->StackId = TargetStackId;
	SourceCard->StackIndex = 0;
	NotifyCardMovementPresentation(
		BeforeSnapshot,
		*SourceCard,
		ETCGCardMoveReason::CardEffect,
		ETCGCardTravelStyle::Attach);

	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Attached source as material Source=%s Target=%s Zone=%s"), *SourceCard->CardDefinitionId.ToString(), *TargetCard->CardDefinitionId.ToString(), *TargetZoneId.ToString());
	return true;
}

bool ATCG_GameState::PlaySourceCardToEmptyZone(const FGuid& SourceCardInstanceId, FName ZoneId)
{
	FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
	if (!SourceCard || !IsValidPlayerIndex(SourceCard->OwnerPlayerIndex) || ZoneId.IsNone()) return false;
	const ETCGCardLocation PreviousLocation = SourceCard->Location;
	if (!IsFieldZoneForPlayer(ZoneId, SourceCard->OwnerPlayerIndex)) return false;
	FGuid ExistingStackId;
	if (FindStackIdInZone(ZoneId, ExistingStackId)) return false;

	// This explicit card-effect play primitive follows the universal play rule:
	// any printed Cost may enter an empty zone as a new Unit.
	const FTCGCardInstance BeforeSnapshot = *SourceCard;
	if (BeforeSnapshot.Location != ETCGCardLocation::Board)
	{
		// Runtime Unit state belongs to one stay on the field. A card played back
		// from any off-field location starts as a fresh active Unit, while a
		// Board-to-Board relocation keeps the Unit's existing state intact.
		SourceCard->CurrentDefense = FMath::Max(
			0,
			SourceCard->BaseDefense + SourceCard->DefenseModifier);
		SourceCard->BurnStacks.Reset();
		SourceCard->BurnTickSerial = 0;
		SourceCard->LastBurnTickDamage = 0;
		SourceCard->BurnRemainingTurns = 0;
		SourceCard->BurnDamagePerTick = 0;
		SourceCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
		SourceCard->GrantedBurnAdjacentAlliesOnDeathTurns = 0;
		SourceCard->bCursed = false;
		SourceCard->bWasCursedWhenDestroyed = false;
		SourceCard->GrantedDeathwatchAttackBonus = 0;
		SourceCard->GrantedDeathwatchDefenseBonus = 0;
	}
	SourceCard->Location = ETCGCardLocation::Board;
	SourceCard->LocationIndex = INDEX_NONE;
	SourceCard->ZoneId = ZoneId;
	SourceCard->StackId = FGuid::NewGuid();
	SourceCard->StackIndex = 0;
	RefreshContinuousCursedUnitBonuses();
	SourceCard->EnteredFieldActionTurnSerial = ActionTurnSerial;
	SourceCard->bGrantedCanAttackTurnPlayed = false;
	NotifyCardMovementPresentation(
		BeforeSnapshot,
		*SourceCard,
		ETCGCardMoveReason::CardEffect);

	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Source played to empty zone Player=%d Zone=%s"), SourceCard->OwnerPlayerIndex, *ZoneId.ToString());
	ExecuteCardTrigger(SourceCardInstanceId, ETCGEffectTrigger::OnBecomingTopCard);
	QueueOnPlayChainAfterCurrentChain(this, SourceCardInstanceId, PreviousLocation);
	return true;
}

bool ATCG_GameState::PlaySourceCardToFirstEmptyZone(const FGuid& SourceCardInstanceId)
{
	FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
	if (!SourceCard || !IsValidPlayerIndex(SourceCard->OwnerPlayerIndex)) return false;
	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		const FName ZoneId = GetFieldZoneId(SourceCard->OwnerPlayerIndex, FieldIndex);
		FGuid ExistingStackId;
		if (FindStackIdInZone(ZoneId, ExistingStackId)) continue;
		return PlaySourceCardToEmptyZone(SourceCardInstanceId, ZoneId);
	}
	return false;
}

bool ATCG_GameState::SendTopDeckCardToGraveyard(int32 PlayerIndex)
{
	return SendTopDeckCardsToGraveyard(PlayerIndex, 1) == 1;
}

int32 ATCG_GameState::CountCardsOnFieldByElementAllPlayers(ETCGCardElement Element) const
{
	int32 Count = 0;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board && Card.Element == Element)
		{
			Count++;
		}
	}
	return Count;
}

bool ATCG_GameState::MoveFirstGraveyardCardToBottomDeck(int32 PlayerIndex)
{
	if (!IsValidPlayerIndex(PlayerIndex)) return false;
	FTCGCardInstance* GraveyardCard = nullptr;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex || Card.Location != ETCGCardLocation::Graveyard) continue;
		if (!GraveyardCard || Card.LocationIndex < GraveyardCard->LocationIndex) GraveyardCard = &Card;
	}
	if (!GraveyardCard) return false;
	const FName CardDefinitionId = GraveyardCard->CardDefinitionId;
	const bool bMoved = MoveCardToBottomOfDeck(GraveyardCard->CardInstanceId);
	if (bMoved) UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Moved graveyard card to bottom deck Player=%d Card=%s"), PlayerIndex, *CardDefinitionId.ToString());
	return bMoved;
}

void ATCG_GameState::RunDebugTidesCallingScenario()
{
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Tide's Calling scenario start"));
	MatchCards.Empty();
	StartMatch();
	SetPhase(ETCGMatchPhase::Placement);
	SetCurrentTurnPlayer(0);
	AddCardInstance("Debug_Water_Filler_A", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Deck);
	AddCardInstance("Debug_Water_Filler_B", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Deck);
	AddCardInstance(DebugCard_TidesCalling, ETCGCardElement::Water, 2, 0, ETCGCardLocation::Deck);
	AddCardInstance("Debug_Water_GraveyardSeed", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Graveyard);
	const bool bSentTopDeck = SendTopDeckCardToGraveyard(0);
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Tide's Calling scenario final summary SentTopDeck=%s"), bSentTopDeck ? TEXT("true") : TEXT("false"));
	EndMatch(ETCGMatchResult::Draw);
}

void ATCG_GameState::RunDebugDreampoolMirechantScenario()
{
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Dreampool Mirechant scenario start"));
	MatchCards.Empty();
	StartMatch();
	SetPhase(ETCGMatchPhase::Placement);
	SetCurrentTurnPlayer(0);

	FTCGCardInstance& WaterUnit = AddCardInstance("Debug_Water_TargetUnit", ETCGCardElement::Water, 3, 0, ETCGCardLocation::Board);
	WaterUnit.ZoneId = GetFieldZoneId(0, 0);
	WaterUnit.StackId = FGuid::NewGuid();
	WaterUnit.StackIndex = 0;
	const FGuid WaterUnitId = WaterUnit.CardInstanceId;
	const FGuid WaterStackId = WaterUnit.StackId;

	AddCardInstance("Debug_Water_Grave_A", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Graveyard);
	AddCardInstance("Debug_Water_Grave_B", ETCGCardElement::Water, 1, 0, ETCGCardLocation::Graveyard);
	AddCardInstance("Debug_Fire_Grave_C", ETCGCardElement::Fire, 1, 0, ETCGCardLocation::Graveyard);
	AddCardInstance(DebugCard_DreampoolMirechant, ETCGCardElement::Water, 3, 0, ETCGCardLocation::Deck);

	const int32 BeforeAttack = GetFinalAttack(WaterUnitId);
	const bool bSentTopDeck = SendTopDeckCardToGraveyard(0);
	const int32 AfterAttack = GetFinalAttack(WaterUnitId);
	TArray<FTCGCardInstance> StackCards;
	GetCardsInStack(WaterStackId, StackCards);
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Dreampool Mirechant summary SentTopDeck=%s StackCount=%d WaterGY=%d BeforeATK=%d AfterATK=%d"),
		bSentTopDeck ? TEXT("true") : TEXT("false"),
		StackCards.Num(),
		CountCardsInLocationByElement(0, ETCGCardLocation::Graveyard, ETCGCardElement::Water),
		BeforeAttack,
		AfterAttack);
	EndMatch(ETCGMatchResult::Draw);
}

void ATCG_GameState::RunDebugDraw2Return1Scenario()
{
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Draw2Return1 scenario start"));
	MatchCards.Empty();
	StartMatch();
	SetPhase(ETCGMatchPhase::Placement);
	SetCurrentTurnPlayer(0);

	const FGuid InitialHandCardId = AddCardInstance("Debug_Hand_Seed_A", ETCGCardElement::Wind, 1, 0, ETCGCardLocation::Hand).CardInstanceId;
	AddCardInstance("Debug_Draw_Target_A", ETCGCardElement::Earth, 1, 0, ETCGCardLocation::Deck);
	AddCardInstance("Debug_Draw_Target_B", ETCGCardElement::Fire, 1, 0, ETCGCardLocation::Deck);
	AddDebugCardInstance(DebugCard_Draw2Return1, ETCGCardElement::Water, 2, 0, ETCGCardLocation::Deck);

	TArray<FTCGCardInstance> HandBefore;
	TArray<FTCGCardInstance> DeckBefore;
	TArray<FTCGCardInstance> GraveyardBefore;
	GetCardsInHand(0, HandBefore);
	GetCardsInDeck(0, DeckBefore);
	GetCardsInLocation(0, ETCGCardLocation::Graveyard, GraveyardBefore);

	const bool bSentTopDeck = SendTopDeckCardToGraveyard(0);

	TArray<FTCGCardInstance> HandAfter;
	TArray<FTCGCardInstance> DeckAfter;
	TArray<FTCGCardInstance> GraveyardAfter;
	GetCardsInHand(0, HandAfter);
	GetCardsInDeck(0, DeckAfter);
	GetCardsInLocation(0, ETCGCardLocation::Graveyard, GraveyardAfter);

	const FTCGCardInstance* TopDeckCard = DeckAfter.Num() > 0 ? &DeckAfter[0] : nullptr;
	const bool bReturnedInitialHandCardToTopDeck = TopDeckCard && TopDeckCard->CardInstanceId == InitialHandCardId;
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Draw2Return1 summary SentTopDeck=%s HandBefore=%d HandAfter=%d DeckBefore=%d DeckAfter=%d GraveBefore=%d GraveAfter=%d TopDeck=%s ReturnedInitialHand=%s"),
		bSentTopDeck ? TEXT("true") : TEXT("false"),
		HandBefore.Num(),
		HandAfter.Num(),
		DeckBefore.Num(),
		DeckAfter.Num(),
		GraveyardBefore.Num(),
		GraveyardAfter.Num(),
		TopDeckCard ? *TopDeckCard->CardDefinitionId.ToString() : TEXT("None"),
		bReturnedInitialHandCardToTopDeck ? TEXT("true") : TEXT("false"));
	EndMatch(ETCGMatchResult::Draw);
}
