#include "GameState/TCG_CardQueryService.h"
#include "GameState/TCG_GameState.h"

namespace
{
bool DoesCardMatchPassiveValueFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Candidate,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ControllerPlayerIndex))
	{
		return false;
	}

	if (Filter.OwnerMode != ETCGEffectTargetMode::AnyPlayer)
	{
		const int32 RequiredOwner = Filter.OwnerMode == ETCGEffectTargetMode::Opponent
			? 1 - ControllerPlayerIndex
			: ControllerPlayerIndex;
		if (Candidate.OwnerPlayerIndex != RequiredOwner)
		{
			return false;
		}
	}
	if (!Filter.AllowsLocation(Candidate.Location)
		|| (Filter.bRequireElement && Candidate.Element != Filter.RequiredElement)
		|| !UTCG_CardQueryService::DoesCardMatchKindFilter(
			GameState,
			Candidate,
			Filter)
		|| (Filter.bRequireNotBurning && Candidate.BurnRemainingTurns > 0)
		|| (Filter.bRequireCursed && !Candidate.bCursed)
		|| (Filter.bExcludeSourceCard && Candidate.CardInstanceId == SourceCardInstanceId)
		|| (Filter.bRequireMinimumCost && Candidate.Cost < Filter.MinimumCost)
		|| (Filter.bRequireMaximumCost && Candidate.Cost > Filter.MaximumCost))
	{
		return false;
	}
	if (Filter.bExcludeSourceUnit && Candidate.Location == ETCGCardLocation::Board)
	{
		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
		if (SourceCard
			&& SourceCard->Location == ETCGCardLocation::Board
			&& SourceCard->StackId.IsValid()
			&& Candidate.StackId == SourceCard->StackId)
		{
			return false;
		}
	}

	if (Filter.bRequireTopCard)
	{
		if (Candidate.Location != ETCGCardLocation::Board || !Candidate.StackId.IsValid())
		{
			return false;
		}
		const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(Candidate.StackId);
		if (!TopCard || TopCard->CardInstanceId != Candidate.CardInstanceId)
		{
			return false;
		}
	}

	const int32 MaterialCount = Candidate.Location == ETCGCardLocation::Board
		? GameState->GetCardsUnderneathCount(Candidate.CardInstanceId)
		: 0;
	if ((Filter.bRequireMaterialCount && MaterialCount != Filter.RequiredMaterialCount)
		|| (Filter.bRequireMinimumMaterialCount && MaterialCount < Filter.MinimumMaterialCount))
	{
		return false;
	}

	FString DisplayName;
	if (const UTCG_CardDefinition* Definition =
		GameState->FindDebugCardDefinitionById(Candidate.CardDefinitionId))
	{
		DisplayName = Definition->DisplayName.ToString();
	}
	const FString DefinitionId = Candidate.CardDefinitionId.ToString();
	auto ContainsName = [&DefinitionId, &DisplayName](const FString& NamePart)
	{
		return !NamePart.IsEmpty()
			&& (DefinitionId.Contains(NamePart, ESearchCase::IgnoreCase)
				|| DisplayName.Contains(NamePart, ESearchCase::IgnoreCase));
	};
	if (!Filter.NameContains.IsEmpty() && !ContainsName(Filter.NameContains))
	{
		return false;
	}
	if (Filter.NameContainsAny.Num() > 0
		&& !Filter.NameContainsAny.ContainsByPredicate(ContainsName))
	{
		return false;
	}
	if (Filter.ExcludedNameContainsAny.ContainsByPredicate(ContainsName))
	{
		return false;
	}
	return true;
}

int32 CountCardsMatchingPassiveValueFilter(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	int32 Count = 0;
	for (const FTCGCardInstance& Candidate : GameState->MatchCards)
	{
		if (DoesCardMatchPassiveValueFilter(
			GameState,
			Candidate,
			Filter,
			ControllerPlayerIndex,
			SourceCardInstanceId))
		{
			++Count;
		}
	}
	return Count;
}
}

FTCGCardInstance* UTCG_CardQueryService::FindCardInstance(ATCG_GameState* GameState, const FGuid& CardInstanceId)
{
	if (!GameState) return nullptr;

	for (FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.CardInstanceId == CardInstanceId) return &Card;
	}
	return nullptr;
}

const FTCGCardInstance* UTCG_CardQueryService::FindCardInstance(const ATCG_GameState* GameState, const FGuid& CardInstanceId)
{
	if (!GameState) return nullptr;

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.CardInstanceId == CardInstanceId) return &Card;
	}
	return nullptr;
}

FTCGCardInstance* UTCG_CardQueryService::FindTopCardInStack(ATCG_GameState* GameState, const FGuid& StackId)
{
	if (!GameState || !StackId.IsValid()) return nullptr;

	FTCGCardInstance* TopCard = nullptr;
	for (FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board || Card.StackId != StackId) continue;
		if (!TopCard || Card.StackIndex > TopCard->StackIndex) TopCard = &Card;
	}
	return TopCard;
}

const FTCGCardInstance* UTCG_CardQueryService::FindTopCardInStack(const ATCG_GameState* GameState, const FGuid& StackId)
{
	if (!GameState || !StackId.IsValid()) return nullptr;

	const FTCGCardInstance* TopCard = nullptr;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board || Card.StackId != StackId) continue;
		if (!TopCard || Card.StackIndex > TopCard->StackIndex) TopCard = &Card;
	}
	return TopCard;
}

bool UTCG_CardQueryService::DoesPlayerHaveAnyCardOnBoard(const ATCG_GameState* GameState, int32 PlayerIndex)
{
	if (!GameState) return false;

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == ETCGCardLocation::Board) return true;
	}
	return false;
}

int32 UTCG_CardQueryService::GetCardsUnderneathCount(const ATCG_GameState* GameState, const FGuid& CardInstanceId)
{
	const FTCGCardInstance* TargetCard = FindCardInstance(GameState, CardInstanceId);
	if (!TargetCard || !TargetCard->StackId.IsValid() || TargetCard->StackIndex <= 0) return 0;

	int32 Count = 0;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board && Card.StackId == TargetCard->StackId && Card.StackIndex < TargetCard->StackIndex)
		{
			Count++;
		}
	}

	return Count;
}

int32 UTCG_CardQueryService::GetFinalAttack(const ATCG_GameState* GameState, const FGuid& CardInstanceId)
{
	const FTCGCardInstance* Card = FindCardInstance(GameState, CardInstanceId);
	if (!GameState || !Card) return 0;

	// Essence does not grant an inherent ATK bonus. Effects may still explicitly
	// count Essence through the CardsUnderneath value modes handled below.
	int32 FinalAttack = Card->BaseAttack + Card->AttackModifier;

	if (!Card->StackId.IsValid())
	{
		return FinalAttack;
	}

	TArray<FTCGCardInstance> StackCards;
	GetCardsInStack(GameState, Card->StackId, StackCards);

	for (const FTCGCardInstance& StackCard : StackCards)
	{
		if (StackCard.StackIndex > Card->StackIndex)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GameState->GetPrintedEffectRefsForCard(StackCard, EffectRefs);

		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (EffectRef.Trigger != ETCGEffectTrigger::None)
			{
				continue;
			}

			for (const FTCGEffectStep& Step : EffectRef.Steps)
			{
				if (Step.StepType != ETCGEffectStepType::ModifyAttack)
				{
					continue;
				}

				const int32 DynamicMultiplier = Step.Value == 0 ? 1 : Step.Value;
				if (Step.ValueMode == ETCGEffectValueMode::Fixed)
				{
					FinalAttack += Step.Value;
				}
				else if (Step.ValueMode == ETCGEffectValueMode::CardsUnderneathSource)
				{
					FinalAttack += DynamicMultiplier * GetCardsUnderneathCount(GameState, StackCard.CardInstanceId);
				}
				else if (Step.ValueMode == ETCGEffectValueMode::CardsUnderneathTarget)
				{
					FinalAttack += DynamicMultiplier * GetCardsUnderneathCount(GameState, CardInstanceId);
				}
				else if (Step.ValueMode == ETCGEffectValueMode::ElementCardsInControllerGraveyard)
				{
					FinalAttack += DynamicMultiplier * GameState->CountCardsInLocationByElement(
						Card->OwnerPlayerIndex,
						ETCGCardLocation::Graveyard,
						Step.TargetFilter.RequiredElement);
				}
				else if (Step.ValueMode == ETCGEffectValueMode::ElementCardsOnFieldAllPlayers)
				{
					FinalAttack += DynamicMultiplier * GameState->CountCardsOnFieldByElementAllPlayers(
						Step.TargetFilter.RequiredElement);
				}
				else if (Step.ValueMode == ETCGEffectValueMode::CardsMatchingTargetFilter)
				{
					FinalAttack += DynamicMultiplier * CountCardsMatchingPassiveValueFilter(
						GameState,
						Step.TargetFilter,
						Card->OwnerPlayerIndex,
						StackCard.CardInstanceId);
				}
				else if (Step.ValueMode == ETCGEffectValueMode::FixedIfCardsMatchingTargetFilterAtLeast)
				{
					const int32 MatchingCardCount = CountCardsMatchingPassiveValueFilter(
						GameState,
						Step.TargetFilter,
						Card->OwnerPlayerIndex,
						StackCard.CardInstanceId);
					if (MatchingCardCount >= FMath::Max(0, Step.MinimumMatchingCardCount))
					{
						FinalAttack += Step.Value;
					}
				}
			}
		}
	}

	return FinalAttack;
}

bool UTCG_CardQueryService::DoesCardMatchKindFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Card,
	const FTCGEffectTargetFilter& Filter)
{
	if (!Filter.bRequireCardKind)
	{
		return true;
	}

	const UTCG_CardDefinition* Definition = GameState
		? GameState->FindDebugCardDefinitionById(Card.CardDefinitionId)
		: nullptr;
	return Definition && Definition->CardKind == Filter.RequiredCardKind;
}

int32 UTCG_CardQueryService::GetCurrentDefense(const ATCG_GameState* GameState, const FGuid& CardInstanceId)
{
	const FTCGCardInstance* Card = FindCardInstance(GameState, CardInstanceId);
	return Card ? Card->CurrentDefense : 0;
}

bool UTCG_CardQueryService::FindStackIdInZone(const ATCG_GameState* GameState, FName ZoneId, FGuid& OutStackId)
{
	OutStackId.Invalidate();
	if (!GameState) return false;

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board || Card.ZoneId != ZoneId || !Card.StackId.IsValid()) continue;

		OutStackId = Card.StackId;
		return true;
	}

	return false;
}

void UTCG_CardQueryService::GetCardsInStack(const ATCG_GameState* GameState, const FGuid& StackId, TArray<FTCGCardInstance>& OutCards)
{
	OutCards.Reset();
	if (!GameState) return;

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board && Card.StackId == StackId) OutCards.Add(Card);
	}

	OutCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.StackIndex < B.StackIndex;
	});
}

void UTCG_CardQueryService::GetCardsInZone(const ATCG_GameState* GameState, FName ZoneId, TArray<FTCGCardInstance>& OutCards)
{
	OutCards.Reset();
	if (!GameState) return;

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board && Card.ZoneId == ZoneId) OutCards.Add(Card);
	}

	OutCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.StackIndex < B.StackIndex;
	});
}

const FTCGCardInstance* UTCG_CardQueryService::FindTopCardInZone(const ATCG_GameState* GameState, FName ZoneId)
{
	if (!GameState) return nullptr;

	const FTCGCardInstance* TopCard = nullptr;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board || Card.ZoneId != ZoneId) continue;
		if (!TopCard || Card.StackIndex > TopCard->StackIndex) TopCard = &Card;
	}

	return TopCard;
}

void UTCG_CardQueryService::GetCardsInLocation(const ATCG_GameState* GameState, int32 PlayerIndex, ETCGCardLocation Location, TArray<FTCGCardInstance>& OutCards)
{
	OutCards.Reset();
	if (!GameState) return;

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == Location) OutCards.Add(Card);
	}
}

void UTCG_CardQueryService::GetCardsInHand(const ATCG_GameState* GameState, int32 PlayerIndex, TArray<FTCGCardInstance>& OutCards)
{
	GetCardsInLocation(GameState, PlayerIndex, ETCGCardLocation::Hand, OutCards);

	OutCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.LocationIndex < B.LocationIndex;
	});
}

void UTCG_CardQueryService::GetCardsInDeck(const ATCG_GameState* GameState, int32 PlayerIndex, TArray<FTCGCardInstance>& OutCards)
{
	GetCardsInLocation(GameState, PlayerIndex, ETCGCardLocation::Deck, OutCards);

	OutCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.LocationIndex > B.LocationIndex;
	});
}

int32 UTCG_CardQueryService::GetNextLocationIndex(const ATCG_GameState* GameState, int32 PlayerIndex, ETCGCardLocation Location)
{
	if (!GameState) return 0;

	int32 HighestIndex = INDEX_NONE;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == Location)
		{
			HighestIndex = FMath::Max(HighestIndex, Card.LocationIndex);
		}
	}

	return HighestIndex + 1;
}
