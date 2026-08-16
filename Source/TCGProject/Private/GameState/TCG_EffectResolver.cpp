#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_CardQueryService.h"

namespace
{
	constexpr bool bLogEffectResolverChainHelpers = false;

	const FName ResolverLegacyDebugEffect_Draw1 = "Debug_Draw1";
	const FName ResolverLegacyDebugEffect_GainAttackForCardsUnderneath = "Debug_GainAttackForCardsUnderneath";
	const FName ResolverLegacyDebugEffect_RemoveBottomOverlay = "Debug_RemoveBottomOverlay";

	static bool DoesEffectPhaseRequirementMatch(
		const ATCG_GameState* GameState,
		const FTCGCardEffectRef& EffectRef)
	{
		if (!GameState)
		{
			return false;
		}

		return EffectRef.PhaseRequirement == ETCGEffectPhaseRequirement::Any
			|| (EffectRef.PhaseRequirement == ETCGEffectPhaseRequirement::Battle
				&& (GameState->CurrentPhase == ETCGMatchPhase::Battle
					|| GameState->IsAttackDeclarationInProgress()))
			|| (EffectRef.PhaseRequirement == ETCGEffectPhaseRequirement::Main
				&& GameState->CurrentPhase == ETCGMatchPhase::Placement)
			|| (EffectRef.PhaseRequirement == ETCGEffectPhaseRequirement::End
				&& GameState->CurrentPhase == ETCGMatchPhase::RoundEnd);
	}

	static bool ConvertEffectResolverLegacyDebugEffectToSteps(FTCGCardEffectRef& EffectRef)
	{
		if (EffectRef.Steps.Num() > 0 || EffectRef.EffectId.IsNone()) return false;
		if (EffectRef.EffectId == ResolverLegacyDebugEffect_Draw1)
		{
			FTCGEffectStep DrawStep;
			DrawStep.StepType = ETCGEffectStepType::DrawCards;
			DrawStep.TargetMode = ETCGEffectTargetMode::Controller;
			DrawStep.Value = 1;
			EffectRef.Steps.Add(DrawStep);
			return true;
		}
		if (EffectRef.EffectId == ResolverLegacyDebugEffect_GainAttackForCardsUnderneath)
		{
			FTCGEffectStep GainAttackStep;
			GainAttackStep.StepType = ETCGEffectStepType::ModifyAttack;
			GainAttackStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
			GainAttackStep.ValueMode = ETCGEffectValueMode::CardsUnderneathTarget;
			EffectRef.Steps.Add(GainAttackStep);
			return true;
		}
		if (EffectRef.EffectId == ResolverLegacyDebugEffect_RemoveBottomOverlay)
		{
			FTCGEffectStep MoveOverlayStep;
			MoveOverlayStep.StepType = ETCGEffectStepType::MoveBottomOverlayToGraveyard;
			MoveOverlayStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
			EffectRef.Steps.Add(MoveOverlayStep);
			return true;
		}
		return false;
	}
static bool IsHandAttachToPlayedUnitEffect(const FTCGCardEffectRef& EffectRef)
{
for (const FTCGEffectStep& Step : EffectRef.Steps)
{
if (Step.StepType == ETCGEffectStepType::AttachSourceToUnitMaterial
&& Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
{
return true;
}
}

return false;
}

static int32 CountMaterialsUnderUnitForActivationCheck(
const ATCG_GameState* GameState,
const FGuid& TopCardInstanceId)
{
if (!GameState || !TopCardInstanceId.IsValid())
{
return 0;
}

const FTCGCardInstance* TopCard = GameState->FindCardInstance(TopCardInstanceId);
if (!TopCard || TopCard->Location != ETCGCardLocation::Board || !TopCard->StackId.IsValid())
{
return 0;
}

int32 Count = 0;
for (const FTCGCardInstance& Card : GameState->MatchCards)
{
if (Card.Location == ETCGCardLocation::Board
&& Card.StackId == TopCard->StackId
&& Card.CardInstanceId != TopCard->CardInstanceId
&& Card.StackIndex < TopCard->StackIndex)
{
Count++;
}
}

return Count;
}

static const FTCGCardInstance* FindActiveTopUnitForActivationCheck(
	const ATCG_GameState* GameState,
	const FGuid& PrintedCardInstanceId)
{
	if (!GameState)
	{
		return nullptr;
	}

	const FTCGCardInstance* PrintedCard =
		GameState->FindCardInstance(PrintedCardInstanceId);
	if (!PrintedCard
		|| PrintedCard->Location != ETCGCardLocation::Board
		|| !PrintedCard->StackId.IsValid())
	{
		return nullptr;
	}

	return GameState->FindTopCardInStack(PrintedCard->StackId);
}

static FGuid ResolveActiveUnitCardIdForActivationCheck(
	const ATCG_GameState* GameState,
	const FGuid& PrintedCardInstanceId)
{
	const FTCGCardInstance* ActiveUnit =
		FindActiveTopUnitForActivationCheck(GameState, PrintedCardInstanceId);
	return ActiveUnit ? ActiveUnit->CardInstanceId : PrintedCardInstanceId;
}

static bool HasActiveBurnForActivationCheck(const FTCGCardInstance& Card)
{
	return Card.BurnRemainingTurns > 0
		|| Card.BurnStacks.ContainsByPredicate([](const FTCGBurnStack& Status)
		{
			return Status.RemainingTurns > 0
				&& (Status.DamagePerTick > 0
					|| Status.AuthoredDamagePerTick > 0);
		});
}

static bool DoesCardNameMatchFilterForActivationCheck(
const ATCG_GameState* GameState,
const FTCGCardInstance& Card,
const FTCGEffectTargetFilter& Filter)
{
const FString CardDefinitionIdString = Card.CardDefinitionId.ToString();
	FString DisplayNameString;
	if (GameState)
	{
		if (const UTCG_CardDefinition* CardDefinition =
			GameState->FindDebugCardDefinitionById(Card.CardDefinitionId))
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

if (!Filter.NameContains.IsEmpty()
	&& !ContainsName(Filter.NameContains))
{
return false;
}

	if (Filter.NameContainsAny.Num() > 0)
{
		bool bMatchesRequiredName = false;
		for (const FString& NameOption : Filter.NameContainsAny)
		{
			if (ContainsName(NameOption))
			{
				bMatchesRequiredName = true;
				break;
			}
		}
		if (!bMatchesRequiredName)
		{
			return false;
		}
}

	for (const FString& ExcludedName : Filter.ExcludedNameContainsAny)
{
		if (ContainsName(ExcludedName))
		{
			return false;
		}
}

	return true;
}

static bool DoesCardMatchActivationFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Card,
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
		const int32 RequiredOwner =
			Filter.OwnerMode == ETCGEffectTargetMode::Opponent
				? 1 - ControllerPlayerIndex
				: ControllerPlayerIndex;
		if (Card.OwnerPlayerIndex != RequiredOwner) return false;
	}
	if (!Filter.AllowsLocation(Card.Location)) return false;
	if (Filter.bRequireElement && Card.Element != Filter.RequiredElement) return false;
	if (!UTCG_CardQueryService::DoesCardMatchKindFilter(GameState, Card, Filter)) return false;
	if (Filter.bRequireNotBurning && HasActiveBurnForActivationCheck(Card)) return false;
	if (Filter.bRequireCursed && !Card.bCursed) return false;
	if (Filter.bExcludeSourceCard && Card.CardInstanceId == SourceCardInstanceId) return false;
	if (Filter.bExcludeSourceUnit && Card.Location == ETCGCardLocation::Board)
	{
		const FTCGCardInstance* SourceCard =
			GameState->FindCardInstance(SourceCardInstanceId);
		if (SourceCard
			&& SourceCard->Location == ETCGCardLocation::Board
			&& SourceCard->StackId.IsValid()
			&& Card.StackId == SourceCard->StackId)
		{
			return false;
		}
	}
	if (Filter.bRequireMinimumCost && Card.Cost < Filter.MinimumCost) return false;
	if (Filter.bRequireMaximumCost && Card.Cost > Filter.MaximumCost) return false;
	if (!DoesCardNameMatchFilterForActivationCheck(GameState, Card, Filter)) return false;

	if (Filter.bRequirePrintedOnPlayEffect)
	{
		TArray<FTCGCardEffectRef> PrintedEffectRefs;
		GameState->GetPrintedEffectRefsForCard(Card, PrintedEffectRefs);
		const bool bHasOnPlayEffect = PrintedEffectRefs.ContainsByPredicate(
			[GameState](const FTCGCardEffectRef& EffectRef)
			{
				return GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnPlay);
			});
		if (!bHasOnPlayEffect)
		{
			return false;
		}
	}

	if (Filter.bRequireAdjacentToSourceZone)
	{
		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
		if (!SourceCard || Card.Location != ETCGCardLocation::Board)
		{
			return false;
		}

		auto ResolveFieldIndex = [](const FTCGCardInstance& ZoneCard, const FName ZoneId) -> int32
		{
			for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
			{
				if (ZoneId == ATCG_GameState::GetFieldZoneId(ZoneCard.OwnerPlayerIndex, FieldIndex))
				{
					return FieldIndex;
				}
			}
			return INDEX_NONE;
		};

		const FName SourceZoneId = SourceCard->Location == ETCGCardLocation::Board
			? SourceCard->ZoneId
			: SourceCard->LastBoardZoneId;
		const int32 SourceFieldIndex = ResolveFieldIndex(*SourceCard, SourceZoneId);
		const int32 CandidateFieldIndex = ResolveFieldIndex(Card, Card.ZoneId);
		if (SourceFieldIndex == INDEX_NONE || CandidateFieldIndex == INDEX_NONE)
		{
			return false;
		}

		if (Card.OwnerPlayerIndex == SourceCard->OwnerPlayerIndex)
		{
			if (ATCG_GameState::GetFieldZoneGridDistance(
					SourceFieldIndex,
					CandidateFieldIndex) != 1)
			{
				return false;
			}
		}
		else
		{
			const int32 FacingFieldIndex =
				ATCG_GameState::GetOpposingFieldZoneIndex(SourceFieldIndex);
			if (Card.OwnerPlayerIndex != 1 - SourceCard->OwnerPlayerIndex
				|| ATCG_GameState::GetFieldZoneGridDistance(
					CandidateFieldIndex,
					FacingFieldIndex) > 1)
			{
				return false;
			}
		}
	}

	if (Filter.bRequireTopCard)
	{
		if (Card.Location != ETCGCardLocation::Board || !Card.StackId.IsValid())
		{
			return false;
		}
		const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(Card.StackId);
		if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
		{
			return false;
		}
	}

	const int32 MaterialCount =
		Card.Location == ETCGCardLocation::Board
			? CountMaterialsUnderUnitForActivationCheck(GameState, Card.CardInstanceId)
			: 0;
	if (Filter.bRequireMaterialCount
		&& MaterialCount != Filter.RequiredMaterialCount)
	{
		return false;
	}
	if (Filter.bRequireMinimumMaterialCount
		&& MaterialCount < Filter.MinimumMaterialCount)
	{
		return false;
	}

	return true;
}

static bool DoesTopBoardUnitMatchActivationFilter(
const ATCG_GameState* GameState,
const FTCGCardInstance& Card,
const FTCGEffectTargetFilter& Filter,
int32 ControllerPlayerIndex,
const FGuid& SourceCardInstanceId)
{
if (!GameState)
{
return false;
}

	if (Card.Location != ETCGCardLocation::Board || !Card.StackId.IsValid())
	{
		return false;
	}

	FTCGEffectTargetFilter BoardFilter = Filter;
	if (BoardFilter.RequiredLocation == ETCGCardLocation::None)
	{
		BoardFilter.RequiredLocation = ETCGCardLocation::Board;
	}

	return DoesCardMatchActivationFilter(
		GameState,
		Card,
		BoardFilter,
		ControllerPlayerIndex,
		SourceCardInstanceId);
}

static bool HasAnyCardMatchingActivationFilter(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return false;
	}

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (DoesCardMatchActivationFilter(
			GameState,
			Card,
			Filter,
			ControllerPlayerIndex,
			SourceCardInstanceId))
		{
			return true;
		}
	}

	return false;
}

static int32 CountCardsMatchingActivationFilter(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return 0;
	}

	int32 MatchCount = 0;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (DoesCardMatchActivationFilter(
			GameState,
			Card,
			Filter,
			ControllerPlayerIndex,
			SourceCardInstanceId))
		{
			++MatchCount;
		}
	}
	return MatchCount;
}

static bool HasLegalFieldZoneForActivationCheck(
	const ATCG_GameState* GameState,
	int32 PlayerIndex,
	const bool bAllowOccupiedZones,
	const FGuid& CardToPlayInstanceId = FGuid(),
	const bool bAllowNonzeroCostInEmptyZone = false)
{
	if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex))
	{
		return false;
	}
	// Every Cost may start a Unit in an empty zone. Only explicitly opted-in
	// effects may use an occupied zone, and that exact card/host pair must obey
	// the normal same-element, strictly-higher-Cost overlay rules.
	(void)bAllowNonzeroCostInEmptyZone;

	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		FGuid ExistingStackId;
		const FName ZoneId = ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex);
		if (!GameState->FindStackIdInZone(ZoneId, ExistingStackId))
		{
			return true;
		}
		if (bAllowOccupiedZones
			&& CardToPlayInstanceId.IsValid()
			&& GameState->CanPlaceCardOnStack(
				CardToPlayInstanceId,
				ExistingStackId))
		{
			return true;
		}
	}
	return false;
}

static FTCGEffectTargetFilter MakeTypedLocationFilterForActivationCheck(
	const FTCGEffectTargetFilter& AuthoredFilter,
	const ETCGCardLocation RequiredLocation)
{
	FTCGEffectTargetFilter Filter = AuthoredFilter;
	// Typed primitives define their source pile. Preserve every other authored
	// condition, but do not inherit FTCGEffectTargetFilter's Board/top defaults.
	Filter.OwnerMode = ETCGEffectTargetMode::Controller;
	Filter.RequiredLocation = RequiredLocation;
	Filter.AllowedLocations.Reset();
	Filter.bRequireTopCard = false;
	return Filter;
}

static bool HasMeaningfulTypedFilterConstraintForActivationCheck(
	const FTCGEffectTargetFilter& Filter)
{
	return Filter.bRequireElement
		|| Filter.bRequireCardKind
		|| Filter.bExcludeSourceCard
		|| Filter.bRequireAdjacentToSourceZone
		|| Filter.bRequirePrintedOnPlayEffect
		|| Filter.bRequireNotBurning
		|| Filter.bRequireCursed
		|| Filter.bRequireMaterialCount
		|| Filter.bRequireMinimumMaterialCount
		|| Filter.bRequireMinimumCost
		|| Filter.bRequireMaximumCost
		|| !Filter.NameContains.IsEmpty()
		|| Filter.NameContainsAny.Num() > 0
		|| Filter.ExcludedNameContainsAny.Num() > 0;
}

static int32 CountTypedCardsMatchingActivationFilter(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& AuthoredFilter,
	const ETCGCardLocation RequiredLocation,
	const int32 ActingPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	return CountCardsMatchingActivationFilter(
		GameState,
		MakeTypedLocationFilterForActivationCheck(
			AuthoredFilter,
			RequiredLocation),
		ActingPlayerIndex,
		SourceCardInstanceId);
}

static bool HasPlayableTypedCardForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& AuthoredFilter,
	const ETCGCardLocation RequiredLocation,
	const int32 ActingPlayerIndex,
	const bool bAllowOccupiedZones,
	const FGuid& SourceCardInstanceId,
	const bool bAllowNonzeroCostInEmptyZone = false,
	const bool bRequireAffordableAetherCost = false)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ActingPlayerIndex))
	{
		return false;
	}

	const FTCGEffectTargetFilter Filter =
		MakeTypedLocationFilterForActivationCheck(
			AuthoredFilter,
			RequiredLocation);
	for (const FTCGCardInstance& Candidate : GameState->MatchCards)
	{
		if (!DoesCardMatchActivationFilter(
			GameState,
			Candidate,
			Filter,
			ActingPlayerIndex,
			SourceCardInstanceId))
		{
			continue;
		}

		const int32 EffectiveCost =
			GameState->GetEffectiveCardPlayCost(Candidate.CardInstanceId);
		for (int32 FieldIndex = 0;
			FieldIndex < ATCG_GameState::FieldZoneCount;
			++FieldIndex)
		{
			const FName ZoneId =
				ATCG_GameState::GetFieldZoneId(ActingPlayerIndex, FieldIndex);
			FGuid ExistingStackId;
			if (!GameState->FindStackIdInZone(ZoneId, ExistingStackId))
			{
				if (!bRequireAffordableAetherCost
					|| GameState->CanPlayerAffordAetherCost(
						ActingPlayerIndex,
						EffectiveCost))
				{
					return true;
				}
				continue;
			}

			if (!bAllowOccupiedZones
				|| !GameState->CanPlaceCardOnStack(
					Candidate.CardInstanceId,
					ExistingStackId))
			{
				continue;
			}

			const FTCGCardInstance* CurrentActiveCard =
				GameState->FindTopCardInStack(ExistingStackId);
			if (!CurrentActiveCard)
			{
				continue;
			}
			const int32 OverlayAetherCost =
				FMath::Max(0, EffectiveCost - CurrentActiveCard->Cost);
			if (!bRequireAffordableAetherCost
				|| GameState->CanPlayerAffordAetherCost(
					ActingPlayerIndex,
					OverlayAetherCost))
			{
				return true;
			}
		}
	}
	return false;
}

static bool HasPlayableTypedCardOnMatchingHostForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& AuthoredCardFilter,
	const ETCGCardLocation CardLocation,
	const FTCGEffectTargetFilter& AuthoredHostFilter,
	const int32 ActingPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const bool bIgnoreElementRestriction,
	const bool bIgnoreCostRestriction)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ActingPlayerIndex))
	{
		return false;
	}

	const FTCGEffectTargetFilter CardFilter =
		MakeTypedLocationFilterForActivationCheck(
			AuthoredCardFilter,
			CardLocation);
	for (const FTCGCardInstance& CandidateCard : GameState->MatchCards)
	{
		if (!DoesCardMatchActivationFilter(
			GameState,
			CandidateCard,
			CardFilter,
			ActingPlayerIndex,
			SourceCardInstanceId))
		{
			continue;
		}

		for (const FTCGCardInstance& CandidateHost : GameState->MatchCards)
		{
			if (CandidateHost.CardInstanceId == CandidateCard.CardInstanceId
				|| CandidateHost.OwnerPlayerIndex != ActingPlayerIndex
				|| CandidateHost.Location != ETCGCardLocation::Board
				|| !CandidateHost.StackId.IsValid()
				|| !DoesTopBoardUnitMatchActivationFilter(
					GameState,
					CandidateHost,
					AuthoredHostFilter,
					ActingPlayerIndex,
					SourceCardInstanceId))
			{
				continue;
			}

			if ((bIgnoreElementRestriction
					|| CandidateCard.Element == CandidateHost.Element)
				&& (bIgnoreCostRestriction
					|| CandidateCard.Cost > CandidateHost.Cost))
			{
				return true;
			}
		}
	}
	return false;
}

static bool HasPlayableTypedCardOnFixedHostForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& AuthoredCardFilter,
	const ETCGCardLocation CardLocation,
	const int32 ActingPlayerIndex,
	const FGuid& HostCardInstanceId,
	const FGuid& SourceCardInstanceId,
	const bool bIgnoreElementRestriction,
	const bool bIgnoreCostRestriction)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ActingPlayerIndex))
	{
		return false;
	}

	const FTCGCardInstance* HostCard =
		GameState->FindCardInstance(HostCardInstanceId);
	if (!HostCard
		|| HostCard->OwnerPlayerIndex != ActingPlayerIndex
		|| HostCard->Location != ETCGCardLocation::Board
		|| !HostCard->StackId.IsValid())
	{
		return false;
	}
	const FTCGCardInstance* TopHost =
		GameState->FindTopCardInStack(HostCard->StackId);
	if (!TopHost || TopHost->CardInstanceId != HostCardInstanceId)
	{
		return false;
	}

	const FTCGEffectTargetFilter CardFilter =
		MakeTypedLocationFilterForActivationCheck(
			AuthoredCardFilter,
			CardLocation);
	for (const FTCGCardInstance& CandidateCard : GameState->MatchCards)
	{
		if (DoesCardMatchActivationFilter(
				GameState,
				CandidateCard,
				CardFilter,
				ActingPlayerIndex,
				SourceCardInstanceId)
			&& (bIgnoreElementRestriction
				|| CandidateCard.Element == TopHost->Element)
			&& (bIgnoreCostRestriction
				|| CandidateCard.Cost > TopHost->Cost))
		{
			return true;
		}
	}
	return false;
}

static bool CanPlaySpecificCardOnSpecificHostForActivationCheck(
	const ATCG_GameState* GameState,
	const FGuid& CardInstanceId,
	const FGuid& HostCardInstanceId,
	const int32 ActingPlayerIndex,
	const bool bIgnoreElementRestriction,
	const bool bIgnoreCostRestriction)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ActingPlayerIndex))
	{
		return false;
	}

	const FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
	const FTCGCardInstance* Host = GameState->FindCardInstance(HostCardInstanceId);
	if (!Card
		|| Card->OwnerPlayerIndex != ActingPlayerIndex
		|| (Card->Location != ETCGCardLocation::Hand
			&& Card->Location != ETCGCardLocation::Graveyard)
		|| CardInstanceId == HostCardInstanceId
		|| !Host
		|| Host->OwnerPlayerIndex != ActingPlayerIndex
		|| Host->Location != ETCGCardLocation::Board
		|| !Host->StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* TopHost =
		GameState->FindTopCardInStack(Host->StackId);
	return TopHost
		&& TopHost->CardInstanceId == HostCardInstanceId
		&& (bIgnoreElementRestriction || Card->Element == TopHost->Element)
		&& (bIgnoreCostRestriction || Card->Cost > TopHost->Cost);
}

static bool HasMatchingCardAmongTopDeckCardsForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& AuthoredFilter,
	const int32 ActingPlayerIndex,
	const int32 RevealCount,
	const bool bMustHaveLegalPlayDestination,
	const bool bAllowOccupiedPlayZones,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ActingPlayerIndex))
	{
		return false;
	}

	TArray<FTCGCardInstance> DeckCards;
	GameState->GetCardsInDeck(ActingPlayerIndex, DeckCards);
	if (DeckCards.Num() < RevealCount)
	{
		return false;
	}

	const FTCGEffectTargetFilter DeckFilter =
		MakeTypedLocationFilterForActivationCheck(
			AuthoredFilter,
			ETCGCardLocation::Deck);
	for (int32 DeckIndex = 0; DeckIndex < RevealCount; ++DeckIndex)
	{
		const FTCGCardInstance& Candidate = DeckCards[DeckIndex];
		if (!DoesCardMatchActivationFilter(
			GameState,
			Candidate,
			DeckFilter,
			ActingPlayerIndex,
			SourceCardInstanceId))
		{
			continue;
		}
		if (!bMustHaveLegalPlayDestination
			|| HasLegalFieldZoneForActivationCheck(
				GameState,
				ActingPlayerIndex,
				bAllowOccupiedPlayZones,
				Candidate.CardInstanceId))
		{
			return true;
		}
	}
	return false;
}

static bool CanAttachTopDeckCardToSourceForActivationCheck(
	const ATCG_GameState* GameState,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* SourceCard =
		FindActiveTopUnitForActivationCheck(GameState, SourceCardInstanceId);
	if (!SourceCard
		|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex)
	{
		return false;
	}

	return GameState->MatchCards.ContainsByPredicate(
		[ControllerPlayerIndex](const FTCGCardInstance& Card)
		{
			return Card.OwnerPlayerIndex == ControllerPlayerIndex
				&& Card.Location == ETCGCardLocation::Deck;
		});
}

static int32 CountCardsInDeckForActivationCheck(
	const ATCG_GameState* GameState,
	const int32 PlayerIndex)
{
	if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}

	int32 CardCount = 0;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex
			&& Card.Location == ETCGCardLocation::Deck)
		{
			++CardCount;
		}
	}
	return CardCount;
}

static bool HasOppositeZoneUnitForActivationCheck(
	const ATCG_GameState* GameState,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	if (!SourceCard
		|| SourceCard->Location != ETCGCardLocation::Board
		|| !GameState->IsValidPlayerIndex(SourceCard->OwnerPlayerIndex))
	{
		return false;
	}

	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		if (SourceCard->ZoneId == ATCG_GameState::GetFieldZoneId(SourceCard->OwnerPlayerIndex, FieldIndex))
		{
			return GameState->FindTopCardInZone(
				ATCG_GameState::GetFieldZoneId(
					1 - SourceCard->OwnerPlayerIndex,
					ATCG_GameState::GetOpposingFieldZoneIndex(FieldIndex))) != nullptr;
		}
	}

	return false;
}

static int32 ResolveDiscardCountForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectStep& Step,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& SelectedTargetCardInstanceId = FGuid())
{
	if (!GameState)
	{
		return 0;
	}

	if (Step.ValueMode == ETCGEffectValueMode::Fixed)
	{
		return Step.Value + Step.ValueOffset;
	}

	const int32 Multiplier = Step.Value == 0 ? 1 : Step.Value;
	int32 DynamicCount = 0;
	switch (Step.ValueMode)
	{
	case ETCGEffectValueMode::CardsUnderneathSource:
		DynamicCount = CountMaterialsUnderUnitForActivationCheck(
			GameState,
			ResolveActiveUnitCardIdForActivationCheck(
				GameState,
				SourceCardInstanceId));
		break;
	case ETCGEffectValueMode::CardsUnderneathTarget:
		DynamicCount = CountMaterialsUnderUnitForActivationCheck(
			GameState,
			SelectedTargetCardInstanceId);
		break;
	case ETCGEffectValueMode::WaterCardsInControllerGraveyard:
	{
		FTCGEffectTargetFilter GraveyardFilter;
		GraveyardFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		GraveyardFilter.bRequireTopCard = false;
		GraveyardFilter.bRequireElement = true;
		GraveyardFilter.RequiredElement = ETCGCardElement::Water;
		DynamicCount = CountCardsMatchingActivationFilter(
			GameState,
			GraveyardFilter,
			ControllerPlayerIndex,
			SourceCardInstanceId);
		break;
	}
	case ETCGEffectValueMode::ElementCardsInControllerGraveyard:
	{
		FTCGEffectTargetFilter GraveyardFilter;
		GraveyardFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		GraveyardFilter.bRequireTopCard = false;
		GraveyardFilter.bRequireElement = true;
		GraveyardFilter.RequiredElement = Step.TargetFilter.RequiredElement;
		DynamicCount = CountCardsMatchingActivationFilter(
			GameState,
			GraveyardFilter,
			ControllerPlayerIndex,
			SourceCardInstanceId);
		break;
	}
	case ETCGEffectValueMode::ElementCardsOnFieldAllPlayers:
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.Location == ETCGCardLocation::Board
				&& Card.Element == Step.TargetFilter.RequiredElement)
			{
				++DynamicCount;
			}
		}
		break;
	case ETCGEffectValueMode::CardsMatchingTargetFilter:
		DynamicCount = CountCardsMatchingActivationFilter(
			GameState,
			Step.TargetFilter,
			ControllerPlayerIndex,
			SourceCardInstanceId);
		break;
	case ETCGEffectValueMode::TriggerTargetCost:
	{
		const FTCGCardInstance* TriggerTarget = GameState->FindCardInstance(SelectedTargetCardInstanceId);
		DynamicCount = TriggerTarget ? FMath::Max(0, TriggerTarget->Cost) : 0;
		break;
	}
	case ETCGEffectValueMode::FixedIfCardsMatchingTargetFilterAtLeast:
		return CountCardsMatchingActivationFilter(
			GameState,
			Step.TargetFilter,
			ControllerPlayerIndex,
			SourceCardInstanceId) >= FMath::Max(0, Step.MinimumMatchingCardCount)
			? Step.Value
			: 0;
	case ETCGEffectValueMode::BurningCardsOnFieldAllPlayers:
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.Location != ETCGCardLocation::Board
				|| Card.BurnRemainingTurns <= 0
				|| !Card.StackId.IsValid())
			{
				continue;
			}
			const FTCGCardInstance* TopCard =
				GameState->FindTopCardInStack(Card.StackId);
			DynamicCount += TopCard
				&& TopCard->CardInstanceId == Card.CardInstanceId
				? 1
				: 0;
		}
		break;
	case ETCGEffectValueMode::BurningEnemyUnits:
		DynamicCount = GameState->CountBurningUnitsControlledBy(
			1 - ControllerPlayerIndex);
		break;
	default:
		break;
	}

	return (Multiplier * DynamicCount) + Step.ValueOffset;
}

static bool CanPayDiscardForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectStep& Step,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& SelectedTargetCardInstanceId = FGuid())
{
	if (!GameState)
	{
		return false;
	}

	const int32 RequiredDiscardCount = FMath::Max(
		0,
		ResolveDiscardCountForActivationCheck(
			GameState,
			Step,
			ControllerPlayerIndex,
			SourceCardInstanceId,
			SelectedTargetCardInstanceId));
	if (RequiredDiscardCount <= 0)
	{
		return false;
	}

	int32 DiscardingPlayerIndex =
		Step.TargetMode == ETCGEffectTargetMode::Opponent
			? 1 - ControllerPlayerIndex
			: ControllerPlayerIndex;
	if (Step.ChoicePlayer == ETCGEffectChoicePlayer::TargetOwner)
	{
		const FTCGCardInstance* SelectedTarget =
			GameState->FindCardInstance(SelectedTargetCardInstanceId);
		if (!SelectedTarget
			|| !GameState->IsValidPlayerIndex(SelectedTarget->OwnerPlayerIndex))
		{
			return false;
		}
		DiscardingPlayerIndex = SelectedTarget->OwnerPlayerIndex;
	}
	TArray<FTCGCardInstance> HandCards;
	GameState->GetCardsInHand(DiscardingPlayerIndex, HandCards);
	if (HandCards.Num() < RequiredDiscardCount)
	{
		return false;
	}

	const int32 RequiredFilteredCount = FMath::Clamp(
		Step.RequiredFilteredSelectionCount,
		0,
		RequiredDiscardCount);
	if (RequiredFilteredCount <= 0)
	{
		return true;
	}

	int32 MatchingFilteredCardCount = 0;
	for (const FTCGCardInstance& HandCard : HandCards)
	{
		if (DoesCardMatchActivationFilter(
			GameState,
			HandCard,
			Step.TargetFilter,
			DiscardingPlayerIndex,
			SourceCardInstanceId))
		{
			++MatchingFilteredCardCount;
		}
	}

	return MatchingFilteredCardCount >= RequiredFilteredCount;
}

static const FTCGEffectStep* FindNearestPrecedingTargetSelection(
	const FTCGCardEffectRef& EffectRef,
	const int32 BeforeStepIndex)
{
	for (int32 StepIndex = BeforeStepIndex - 1; StepIndex >= 0; --StepIndex)
	{
		const FTCGEffectStep& Candidate = EffectRef.Steps[StepIndex];
		if (Candidate.StepType == ETCGEffectStepType::SelectTarget)
		{
			return &Candidate;
		}
	}
	return nullptr;
}

static int32 FindSingleActivationTargetStepIndex(const FTCGCardEffectRef& EffectRef)
{
	int32 SingleStepIndex = INDEX_NONE;
	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Candidate = EffectRef.Steps[StepIndex];
		if (Candidate.Timing != ETCGEffectStepTiming::ActivationTarget
			|| Candidate.StepType != ETCGEffectStepType::SelectTarget)
		{
			continue;
		}

		if (SingleStepIndex != INDEX_NONE)
		{
			return INDEX_NONE;
		}
		SingleStepIndex = StepIndex;
	}
	return SingleStepIndex;
}

static int32 ResolveBoundTargetSelectionStepIndex(
	const FTCGCardEffectRef& EffectRef,
	const int32 ConsumerStepIndex)
{
	if (!EffectRef.Steps.IsValidIndex(ConsumerStepIndex))
	{
		return INDEX_NONE;
	}

	const FTCGEffectStep& ConsumerStep = EffectRef.Steps[ConsumerStepIndex];
	if (ConsumerStep.SelectedTargetStepIndex != INDEX_NONE)
	{
		return ConsumerStep.SelectedTargetStepIndex;
	}

	const int32 SingleActivationTargetStepIndex =
		FindSingleActivationTargetStepIndex(EffectRef);
	if (SingleActivationTargetStepIndex != INDEX_NONE)
	{
		return SingleActivationTargetStepIndex;
	}

	// Preserve resolution-time SelectTarget sequences that predate formal
	// activation declarations. They still communicate through the legacy runtime
	// selected-target list and bind to their nearest preceding choice.
	const FTCGEffectStep* LegacySelection =
		FindNearestPrecedingTargetSelection(EffectRef, ConsumerStepIndex);
	return LegacySelection
		? static_cast<int32>(LegacySelection - EffectRef.Steps.GetData())
		: INDEX_NONE;
}

static const FTCGEffectStep* FindBoundTargetSelection(
	const FTCGCardEffectRef& EffectRef,
	const int32 ConsumerStepIndex)
{
	const int32 SelectionStepIndex =
		ResolveBoundTargetSelectionStepIndex(EffectRef, ConsumerStepIndex);
	return EffectRef.Steps.IsValidIndex(SelectionStepIndex)
		? &EffectRef.Steps[SelectionStepIndex]
		: nullptr;
}

static FGuid FindOppositeZoneUnitForActivationCostCheck(
	const ATCG_GameState* GameState,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return FGuid();
	}

	const FTCGCardInstance* SourceCard =
		GameState->FindCardInstance(SourceCardInstanceId);
	if (!SourceCard
		|| SourceCard->Location != ETCGCardLocation::Board
		|| !GameState->IsValidPlayerIndex(SourceCard->OwnerPlayerIndex))
	{
		return FGuid();
	}

	for (int32 FieldIndex = 0;
		FieldIndex < ATCG_GameState::FieldZoneCount;
		++FieldIndex)
	{
		if (SourceCard->ZoneId
			!= ATCG_GameState::GetFieldZoneId(
				SourceCard->OwnerPlayerIndex,
				FieldIndex))
		{
			continue;
		}

		const FTCGCardInstance* OppositeUnit = GameState->FindTopCardInZone(
			ATCG_GameState::GetFieldZoneId(
				1 - SourceCard->OwnerPlayerIndex,
				ATCG_GameState::GetOpposingFieldZoneIndex(FieldIndex)));
		return OppositeUnit ? OppositeUnit->CardInstanceId : FGuid();
	}

	return FGuid();
}

static FGuid ResolveActivationCostUnitTargetForCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectStep& CostStep,
	const FGuid& SourceCardInstanceId,
	const FGuid& TriggerTargetCardInstanceId,
	const FGuid& BoundSelectedTargetCardInstanceId)
{
	switch (CostStep.TargetMode)
	{
	case ETCGEffectTargetMode::None:
	case ETCGEffectTargetMode::SourceCard:
	{
		return ResolveActiveUnitCardIdForActivationCheck(
			GameState,
			SourceCardInstanceId);
	}
	case ETCGEffectTargetMode::SelectedTarget:
		return BoundSelectedTargetCardInstanceId;
	case ETCGEffectTargetMode::OppositeZoneUnit:
		return FindOppositeZoneUnitForActivationCostCheck(
			GameState,
			SourceCardInstanceId);
	default:
		return TriggerTargetCardInstanceId;
	}
}

static bool HasFilteredMaterialConstraintForActivationCostCheck(
	const FTCGEffectTargetFilter& MaterialFilter)
{
	return MaterialFilter.bRequireElement
		|| MaterialFilter.bRequireCardKind
		|| MaterialFilter.bExcludeSourceCard
		|| MaterialFilter.bRequireMinimumCost
		|| MaterialFilter.bRequireMaximumCost
		|| !MaterialFilter.NameContains.IsEmpty()
		|| MaterialFilter.NameContainsAny.Num() > 0
		|| MaterialFilter.ExcludedNameContainsAny.Num() > 0;
}

static bool DoesMaterialMatchFilterForActivationCostCheck(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Card,
	const FTCGEffectTargetFilter& MaterialFilter,
	const FGuid& SourceCardInstanceId)
{
	return (!MaterialFilter.bRequireElement
			|| Card.Element == MaterialFilter.RequiredElement)
		&& UTCG_CardQueryService::DoesCardMatchKindFilter(
			GameState,
			Card,
			MaterialFilter)
		&& (!MaterialFilter.bRequireMinimumCost
			|| Card.Cost >= MaterialFilter.MinimumCost)
		&& (!MaterialFilter.bRequireMaximumCost
			|| Card.Cost <= MaterialFilter.MaximumCost)
		&& (!MaterialFilter.bExcludeSourceCard
			|| Card.CardInstanceId != SourceCardInstanceId)
		&& DoesCardNameMatchFilterForActivationCheck(
			GameState,
			Card,
			MaterialFilter);
}

static bool CanPayFilteredDetachForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectStep& CostStep,
	const FGuid& TargetCardInstanceId,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* TopCard =
		GameState->FindCardInstance(TargetCardInstanceId);
	if (!TopCard
		|| TopCard->Location != ETCGCardLocation::Board
		|| !TopCard->StackId.IsValid())
	{
		return false;
	}

	const int32 AuthoredCount = FMath::Max(
		1,
		CostStep.Value <= 0 ? 1 : CostStep.Value);
	const int32 RequiredMaterialCount = FMath::Max(
		AuthoredCount,
		HasFilteredMaterialConstraintForActivationCostCheck(
			CostStep.SecondaryTargetFilter) ? 2 : 1);

	TArray<const FTCGCardInstance*> Materials;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board
			&& Card.StackId == TopCard->StackId
			&& Card.CardInstanceId != TopCard->CardInstanceId
			&& Card.StackIndex < TopCard->StackIndex)
		{
			Materials.Add(&Card);
		}
	}
	Materials.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
	{
		return A.StackIndex < B.StackIndex;
	});

	// Try every legal primary payment so an overlapping primary filter cannot
	// greedily consume a card needed to satisfy the remaining secondary slots.
	for (const FTCGCardInstance* PrimaryMaterial : Materials)
	{
		if (!PrimaryMaterial
			|| !DoesMaterialMatchFilterForActivationCostCheck(
				GameState,
				*PrimaryMaterial,
				CostStep.TargetFilter,
				SourceCardInstanceId))
		{
			continue;
		}

		int32 SelectedCount = 1;
		for (const FTCGCardInstance* SecondaryMaterial : Materials)
		{
			if (SelectedCount >= RequiredMaterialCount)
			{
				break;
			}
			if (!SecondaryMaterial
				|| SecondaryMaterial->CardInstanceId
					== PrimaryMaterial->CardInstanceId
				|| !DoesMaterialMatchFilterForActivationCostCheck(
					GameState,
					*SecondaryMaterial,
					CostStep.SecondaryTargetFilter,
					SourceCardInstanceId))
			{
				continue;
			}
			++SelectedCount;
		}

		if (SelectedCount == RequiredMaterialCount)
		{
			return true;
		}
	}

	return false;
}

static bool EffectHasMatchingMaterialDestroyStep(
	const FTCGCardEffectRef& EffectRef);
static bool HasValidMatchingMaterialDestroyPairForActivation(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId);

/**
 * Checks whether the single atomic activation cost can be paid from the current
 * state. Formal target declarations have not happened yet, so selected-target
 * costs receive the candidate identity chosen by the assignment search below.
 */
static bool CanPayAtomicActivationCostForCheck(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	const int32 CostStepIndex,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& TriggerTargetCardInstanceId,
	const TMap<int32, FGuid>& AssignedTargetsByStep)
{
	if (!GameState || !EffectRef.Steps.IsValidIndex(CostStepIndex))
	{
		return false;
	}

	const FTCGEffectStep& CostStep = EffectRef.Steps[CostStepIndex];
	FGuid BoundSelectedTargetCardInstanceId;
	if (CostStep.TargetMode == ETCGEffectTargetMode::SelectedTarget)
	{
		const int32 SelectionStepIndex = ResolveBoundTargetSelectionStepIndex(
			EffectRef,
			CostStepIndex);
		const FGuid* AssignedTarget =
			AssignedTargetsByStep.Find(SelectionStepIndex);
		if (!AssignedTarget || !AssignedTarget->IsValid())
		{
			return false;
		}
		BoundSelectedTargetCardInstanceId = *AssignedTarget;
	}

	const FGuid UnitTargetCardInstanceId =
		ResolveActivationCostUnitTargetForCheck(
			GameState,
			CostStep,
			SourceCardInstanceId,
			TriggerTargetCardInstanceId,
			BoundSelectedTargetCardInstanceId);

	switch (CostStep.StepType)
	{
	case ETCGEffectStepType::SpendAether:
	{
		const int32 Amount = FMath::Max(
			0,
			ResolveDiscardCountForActivationCheck(
				GameState,
				CostStep,
				ControllerPlayerIndex,
				SourceCardInstanceId,
				UnitTargetCardInstanceId));
		return GameState->CanPlayerAffordAetherCost(
			ControllerPlayerIndex,
			Amount);
	}

	case ETCGEffectStepType::DiscardCards:
	case ETCGEffectStepType::DiscardRandomCards:
		return CanPayDiscardForActivationCheck(
			GameState,
			CostStep,
			ControllerPlayerIndex,
			SourceCardInstanceId,
			UnitTargetCardInstanceId);

	case ETCGEffectStepType::DiscardSource:
	{
		const FTCGCardInstance* SourceCard =
			GameState->FindCardInstance(SourceCardInstanceId);
		return SourceCard
			&& SourceCard->OwnerPlayerIndex == ControllerPlayerIndex
			&& SourceCard->Location == ETCGCardLocation::Hand;
	}

	case ETCGEffectStepType::DetachMaterials:
	{
		const int32 AvailableMaterials = CountMaterialsUnderUnitForActivationCheck(
			GameState,
			UnitTargetCardInstanceId);
		const int32 RequiredMaterials = FMath::Max(
			1,
			CostStep.Value <= 0 ? 1 : CostStep.Value);
		// Activation costs are exact payments. bAllowPartialSuccess only applies
		// to resolution outcomes; it can never make an underpaid cost legal.
		return AvailableMaterials >= RequiredMaterials;
	}

	case ETCGEffectStepType::DetachFilteredMaterials:
		return CanPayFilteredDetachForActivationCheck(
			GameState,
			CostStep,
			UnitTargetCardInstanceId,
			SourceCardInstanceId);

	case ETCGEffectStepType::DetachAllMaterials:
	{
		const FTCGCardInstance* TargetCard =
			GameState->FindCardInstance(UnitTargetCardInstanceId);
		// Detaching the empty set is deliberately legal, matching the execution
		// primitive's "detach all" semantics.
		return TargetCard
			&& TargetCard->Location == ETCGCardLocation::Board
			&& TargetCard->StackId.IsValid();
	}

	case ETCGEffectStepType::MoveBottomOverlayToGraveyard:
	case ETCGEffectStepType::RemoveMaterialFromTargetUnit:
		return CountMaterialsUnderUnitForActivationCheck(
			GameState,
			UnitTargetCardInstanceId) >= 1;

	case ETCGEffectStepType::BanishSource:
	{
		const FTCGCardInstance* SourceCard =
			GameState->FindCardInstance(SourceCardInstanceId);
		return SourceCard
			&& SourceCard->OwnerPlayerIndex == ControllerPlayerIndex
			&& (SourceCard->Location == ETCGCardLocation::Hand
				|| SourceCard->Location == ETCGCardLocation::Graveyard
				|| SourceCard->Location == ETCGCardLocation::Board);
	}

	case ETCGEffectStepType::BanishSourceAndSelectedTargets:
	{
		const FTCGCardInstance* SourceCard =
			GameState->FindCardInstance(SourceCardInstanceId);
		const FTCGCardInstance* OtherCard =
			GameState->FindCardInstance(BoundSelectedTargetCardInstanceId);
		if (!SourceCard
			|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex
			|| SourceCard->Location != ETCGCardLocation::Graveyard
			|| !OtherCard
			|| OtherCard->CardInstanceId == SourceCardInstanceId
			|| OtherCard->OwnerPlayerIndex != ControllerPlayerIndex
			|| OtherCard->Location != ETCGCardLocation::Graveyard)
		{
			return false;
		}

		// One SelectTarget declaration supplies one identity. A larger payment is
		// not representable by this atomic primitive, and activation costs never
		// accept partial payment.
		const int32 RequestedOtherCount = FMath::Max(
			1,
			CostStep.Value <= 0 ? 1 : CostStep.Value);
		return RequestedOtherCount == 1;
	}

	case ETCGEffectStepType::SendUnitToGraveyard:
	{
		const FTCGCardInstance* UnitCard =
			GameState->FindCardInstance(UnitTargetCardInstanceId);
		if (!UnitCard
			|| UnitCard->OwnerPlayerIndex != ControllerPlayerIndex
			|| UnitCard->Location != ETCGCardLocation::Board
			|| !UnitCard->StackId.IsValid())
		{
			return false;
		}

		const FTCGCardInstance* TopCard =
			GameState->FindTopCardInStack(UnitCard->StackId);
		return TopCard
			&& TopCard->CardInstanceId == UnitTargetCardInstanceId;
	}

	default:
		return false;
	}
}

static bool DoesActivationDiscardDependOnSelectedTarget(
	const FTCGEffectStep& Step)
{
	return Step.Timing == ETCGEffectStepTiming::ActivationCost
		&& (Step.StepType == ETCGEffectStepType::DiscardCards
			|| Step.StepType == ETCGEffectStepType::DiscardRandomCards)
		&& Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
		&& (Step.ChoicePlayer == ETCGEffectChoicePlayer::TargetOwner
			|| Step.ValueMode == ETCGEffectValueMode::CardsUnderneathTarget
			|| Step.ValueMode == ETCGEffectValueMode::TriggerTargetCost);
}

static bool HasAffordableTargetDependentDiscardForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	const int32 DiscardStepIndex,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState || !EffectRef.Steps.IsValidIndex(DiscardStepIndex))
	{
		return false;
	}

	const FTCGEffectStep& DiscardStep = EffectRef.Steps[DiscardStepIndex];
	const FTCGEffectStep* SelectionStep = FindBoundTargetSelection(
		EffectRef,
		DiscardStepIndex);
	if (!SelectionStep)
	{
		return false;
	}

	for (const FTCGCardInstance& CandidateTarget : GameState->MatchCards)
	{
		if (!DoesCardMatchActivationFilter(
			GameState,
			CandidateTarget,
			SelectionStep->TargetFilter,
			ControllerPlayerIndex,
			SourceCardInstanceId))
		{
			continue;
		}

		if (CanPayDiscardForActivationCheck(
			GameState,
			DiscardStep,
			ControllerPlayerIndex,
			SourceCardInstanceId,
			CandidateTarget.CardInstanceId))
		{
			return true;
		}
	}

	return false;
}

static bool AreSelectedCardOnUnitPlaysCompatibleForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const TMap<int32, FGuid>& AssignedTargetsByStep)
{
	if (!GameState)
	{
		return false;
	}

	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.StepType == ETCGEffectStepType::PlaySourceOnSelectedUnit)
		{
			const int32 HostSelectionStepIndex =
				ResolveBoundTargetSelectionStepIndex(EffectRef, StepIndex);
			const FGuid* HostCardInstanceId =
				AssignedTargetsByStep.Find(HostSelectionStepIndex);
			if (!HostCardInstanceId
				|| !CanPlaySpecificCardOnSpecificHostForActivationCheck(
					GameState,
					SourceCardInstanceId,
					*HostCardInstanceId,
					ControllerPlayerIndex,
					Step.bIgnorePlacementElementRestriction,
					Step.bIgnorePlacementCostRestriction))
			{
				return false;
			}
			continue;
		}

		if (Step.StepType == ETCGEffectStepType::PlaySelectedTargetToEmptyZone)
		{
			if (!HasLegalFieldZoneForActivationCheck(
				GameState,
				ControllerPlayerIndex,
				false,
				SourceCardInstanceId))
			{
				return false;
			}
			continue;
		}

		if (Step.StepType != ETCGEffectStepType::PlaySelectedCardOnSelectedUnit)
		{
			continue;
		}

		const FGuid* HostCardInstanceId =
			AssignedTargetsByStep.Find(Step.SelectedTargetStepIndex);
		const FGuid* CardToPlayInstanceId =
			AssignedTargetsByStep.Find(Step.SecondarySelectedTargetStepIndex);
		if (!HostCardInstanceId
			|| !CardToPlayInstanceId
			|| !CanPlaySpecificCardOnSpecificHostForActivationCheck(
				GameState,
				*CardToPlayInstanceId,
				*HostCardInstanceId,
				ControllerPlayerIndex,
				Step.bIgnorePlacementElementRestriction,
				Step.bIgnorePlacementCostRestriction))
		{
			return false;
		}
	}

	return true;
}

static bool HasCompleteRequiredActivationTargetAssignment(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& TriggerTargetCardInstanceId)
{
	if (!GameState)
	{
		return false;
	}

	int32 ActivationCostStepIndex = INDEX_NONE;
	int32 CostBoundTargetStepIndex = INDEX_NONE;
	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.Timing != ETCGEffectStepTiming::ActivationCost)
		{
			continue;
		}

		ActivationCostStepIndex = StepIndex;
		if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
		{
			CostBoundTargetStepIndex = ResolveBoundTargetSelectionStepIndex(
				EffectRef,
				StepIndex);
			if (CostBoundTargetStepIndex == INDEX_NONE)
			{
				return false;
			}
		}
		break;
	}

	TArray<int32> RequiredTargetStepIndices;
	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.StepType == ETCGEffectStepType::SelectTarget
			&& (Step.Timing == ETCGEffectStepTiming::ActivationTarget
				|| (Step.Timing == ETCGEffectStepTiming::Resolution
					&& !Step.bDeferTargetAvailabilityUntilResolution)))
		{
			// THEN is strict: every downstream target must have a complete,
			// mutually compatible assignment when the activation is offered. The
			// ability to decline a presented choice is not a substitute for AND ALSO.
			const int32 RequiredTargetCount = FMath::Max(
				1,
				Step.Value <= 0 ? 1 : Step.Value);
			for (int32 TargetIndex = 0;
				TargetIndex < RequiredTargetCount;
				++TargetIndex)
			{
				RequiredTargetStepIndices.Add(StepIndex);
			}
		}
	}

	TArray<FGuid> AssignedTargetIds;
	TMap<int32, FGuid> AssignedTargetsByStep;
	TFunction<bool(int32)> CanAssignFrom = [&](const int32 AssignmentIndex)
	{
		if (AssignmentIndex >= RequiredTargetStepIndices.Num())
		{
			return AreSelectedCardOnUnitPlaysCompatibleForActivationCheck(
					GameState,
					EffectRef,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					AssignedTargetsByStep)
				&& (ActivationCostStepIndex == INDEX_NONE
					|| CanPayAtomicActivationCostForCheck(
					GameState,
					EffectRef,
					ActivationCostStepIndex,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					TriggerTargetCardInstanceId,
					AssignedTargetsByStep));
		}

		const int32 TargetStepIndex = RequiredTargetStepIndices[AssignmentIndex];
		const FTCGEffectStep& TargetStep = EffectRef.Steps[TargetStepIndex];
		for (const FTCGCardInstance& Candidate : GameState->MatchCards)
		{
			if (AssignedTargetIds.Contains(Candidate.CardInstanceId)
				|| !DoesCardMatchActivationFilter(
					GameState,
					Candidate,
					TargetStep.TargetFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId))
			{
				continue;
			}

			if (TargetStep.TargetFilter.bRequireSameMaterialCountAsFirstSelectedTarget)
			{
				if (AssignedTargetIds.IsEmpty()
					|| CountMaterialsUnderUnitForActivationCheck(
						GameState,
						Candidate.CardInstanceId)
						!= CountMaterialsUnderUnitForActivationCheck(
							GameState,
							AssignedTargetIds[0]))
				{
					continue;
				}
			}
			if (TargetStep.TargetFilter.bRequireSameCostAsFirstSelectedTarget)
			{
				const FTCGCardInstance* FirstAssignedTarget =
					AssignedTargetIds.IsEmpty()
						? nullptr
						: GameState->FindCardInstance(AssignedTargetIds[0]);
				if (!FirstAssignedTarget || Candidate.Cost != FirstAssignedTarget->Cost)
				{
					continue;
				}
			}

			bool bCanPayBoundTargetCost = true;
			for (int32 CostStepIndex = TargetStepIndex + 1;
				CostStepIndex < EffectRef.Steps.Num();
				++CostStepIndex)
			{
				const FTCGEffectStep& CostStep = EffectRef.Steps[CostStepIndex];
				if (!DoesActivationDiscardDependOnSelectedTarget(CostStep)
					|| ResolveBoundTargetSelectionStepIndex(
						EffectRef,
						CostStepIndex) != TargetStepIndex)
				{
					continue;
				}

				if (!CanPayDiscardForActivationCheck(
					GameState,
					CostStep,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					Candidate.CardInstanceId))
				{
					bCanPayBoundTargetCost = false;
					break;
				}
			}
			if (!bCanPayBoundTargetCost)
			{
				continue;
			}

			AssignedTargetIds.Add(Candidate.CardInstanceId);
			const bool bStepAlreadyAssigned =
				AssignedTargetsByStep.Contains(TargetStepIndex);
			if (!bStepAlreadyAssigned)
			{
				AssignedTargetsByStep.Add(
					TargetStepIndex,
					Candidate.CardInstanceId);
			}
			if (CanAssignFrom(AssignmentIndex + 1))
			{
				return true;
			}
			if (!bStepAlreadyAssigned)
			{
				AssignedTargetsByStep.Remove(TargetStepIndex);
			}
			AssignedTargetIds.Pop(EAllowShrinking::No);
		}

		return false;
	};

	return CanAssignFrom(0);
}

static bool IsSourceTopBoardUnitForActivationCheck(
	const ATCG_GameState* GameState,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	if (!SourceCard
		|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex
		|| SourceCard->Location != ETCGCardLocation::Board
		|| !SourceCard->StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(SourceCard->StackId);
	return TopCard && TopCard->CardInstanceId == SourceCardInstanceId;
}

static bool IsSourceActiveBoardUnitForActivationCheck(
	const ATCG_GameState* GameState,
	const int32 ControllerPlayerIndex,
	const FGuid& PrintedCardInstanceId)
{
	const FTCGCardInstance* ActiveUnit =
		FindActiveTopUnitForActivationCheck(GameState, PrintedCardInstanceId);
	return ActiveUnit
		&& ActiveUnit->OwnerPlayerIndex == ControllerPlayerIndex;
}

static bool IsSupportedAttachSourceLocationForActivationCheck(
	const FTCGCardInstance* SourceCard,
	const int32 ControllerPlayerIndex)
{
	return SourceCard
		&& SourceCard->OwnerPlayerIndex == ControllerPlayerIndex
		&& (SourceCard->Location == ETCGCardLocation::Hand
			|| SourceCard->Location == ETCGCardLocation::Graveyard
			|| SourceCard->Location == ETCGCardLocation::Board);
}

static bool HasAttachableTopBoardUnitForActivationCheck(
	const ATCG_GameState* GameState,
	const FTCGEffectTargetFilter& AuthoredFilter,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& RequiredCardInstanceId = FGuid())
{
	if (!GameState || !GameState->IsValidPlayerIndex(ControllerPlayerIndex))
	{
		return false;
	}

	FTCGEffectTargetFilter BoardFilter = AuthoredFilter;
	BoardFilter.RequiredLocation = ETCGCardLocation::Board;
	BoardFilter.AllowedLocations.Reset();
	BoardFilter.bRequireTopCard = true;
	for (const FTCGCardInstance& Candidate : GameState->MatchCards)
	{
		if (Candidate.CardInstanceId == SourceCardInstanceId
			|| (RequiredCardInstanceId.IsValid()
				&& Candidate.CardInstanceId != RequiredCardInstanceId)
			|| !DoesCardMatchActivationFilter(
				GameState,
				Candidate,
				BoardFilter,
				ControllerPlayerIndex,
				SourceCardInstanceId))
		{
			continue;
		}

		return true;
	}

	return false;
}

struct FDeterministicActivationResourceState
{
	int32 DeckCards[2] = { 0, 0 };
	int32 HandCards[2] = { 0, 0 };
	int32 GraveyardCards[2] = { 0, 0 };
	int32 BanishCards[2] = { 0, 0 };
	int32 ExtraDeckCards[2] = { 0, 0 };
};

static FDeterministicActivationResourceState BuildDeterministicActivationResourceState(
	const ATCG_GameState* GameState)
{
	FDeterministicActivationResourceState State;
	if (!GameState)
	{
		return State;
	}

	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (!GameState->IsValidPlayerIndex(Card.OwnerPlayerIndex))
		{
			continue;
		}

		switch (Card.Location)
		{
		case ETCGCardLocation::Deck:
			++State.DeckCards[Card.OwnerPlayerIndex];
			break;
		case ETCGCardLocation::Hand:
			++State.HandCards[Card.OwnerPlayerIndex];
			break;
		case ETCGCardLocation::Graveyard:
			++State.GraveyardCards[Card.OwnerPlayerIndex];
			break;
		case ETCGCardLocation::Banish:
			++State.BanishCards[Card.OwnerPlayerIndex];
			break;
		case ETCGCardLocation::ExtraDeck:
			++State.ExtraDeckCards[Card.OwnerPlayerIndex];
			break;
		default:
			break;
		}
	}

	return State;
}

static int32 ResolveDeterministicResourcePlayerIndex(
	const FTCGEffectStep& Step,
	const int32 ControllerPlayerIndex)
{
	if (Step.TargetMode == ETCGEffectTargetMode::Opponent
		|| (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
			&& Step.TargetFilter.OwnerMode == ETCGEffectTargetMode::Opponent))
	{
		return 1 - ControllerPlayerIndex;
	}
	return ControllerPlayerIndex;
}

static int32 ResolveDeterministicResourceCount(
	const ATCG_GameState* GameState,
	const FTCGEffectStep& Step,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& TriggerTargetCardInstanceId,
	const int32 FixedDefault)
{
	if (Step.ValueMode == ETCGEffectValueMode::Fixed)
	{
		return Step.Value > 0 ? Step.Value : FixedDefault;
	}

	return FMath::Max(
		0,
		ResolveDiscardCountForActivationCheck(
			GameState,
			Step,
			ControllerPlayerIndex,
			SourceCardInstanceId,
			TriggerTargetCardInstanceId));
}

static bool ConsumeDeterministicResource(int32& AvailableCount, const int32 RequiredCount)
{
	if (RequiredCount <= 0 || AvailableCount < RequiredCount)
	{
		return false;
	}
	AvailableCount -= RequiredCount;
	return true;
}

/**
 * Simulates only deterministic hand/deck/graveyard count changes in authored
 * order. This is deliberately an activation-time snapshot: another chain link
 * may still change those resources before resolution, in which case the normal
 * step resolver fizzles rather than inventing cards.
 *
 * AndAlso branches are removed before this helper is called. A declinable picker
 * is only a UI choice; it does not weaken THEN's activation requirements.
 */
static bool HasDeterministicActivationResources(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	const int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& TriggerTargetCardInstanceId)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ControllerPlayerIndex))
	{
		return false;
	}

	FDeterministicActivationResourceState State =
		BuildDeterministicActivationResourceState(GameState);
	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.StepType == ETCGEffectStepType::None
			|| Step.StepType == ETCGEffectStepType::Then
			|| Step.StepType == ETCGEffectStepType::AndAlso)
		{
			continue;
		}

		if (Step.StepType == ETCGEffectStepType::SelectTarget)
		{
			continue;
		}

		const int32 ActingPlayerIndex = ResolveDeterministicResourcePlayerIndex(
			Step,
			ControllerPlayerIndex);
		if (!GameState->IsValidPlayerIndex(ActingPlayerIndex))
		{
			return false;
		}

		switch (Step.StepType)
		{
		case ETCGEffectStepType::DrawCards:
		{
			const int32 Count = ResolveDeterministicResourceCount(
				GameState,
				Step,
				ControllerPlayerIndex,
				SourceCardInstanceId,
				TriggerTargetCardInstanceId,
				0);
			if (!ConsumeDeterministicResource(State.DeckCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.HandCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::DrawCardsForBothPlayers:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
			{
				if (!ConsumeDeterministicResource(State.DeckCards[PlayerIndex], Count))
				{
					return false;
				}
				State.HandCards[PlayerIndex] += Count;
			}
			break;
		}

		case ETCGEffectStepType::DiscardCards:
		case ETCGEffectStepType::DiscardRandomCards:
		{
			const int32 Count = ResolveDeterministicResourceCount(
				GameState,
				Step,
				ControllerPlayerIndex,
				SourceCardInstanceId,
				TriggerTargetCardInstanceId,
				0);
			if (!ConsumeDeterministicResource(State.HandCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.GraveyardCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::MoveHandCardToTopDeck:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			if (!ConsumeDeterministicResource(State.HandCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.DeckCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::SendTopDeckCardToGraveyard:
		case ETCGEffectStepType::SendTopDeckCardsToGraveyard:
		case ETCGEffectStepType::MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement:
		{
			const int32 Count = Step.StepType == ETCGEffectStepType::SendTopDeckCardToGraveyard
				? 1
				: ResolveDeterministicResourceCount(
					GameState,
					Step,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					TriggerTargetCardInstanceId,
					1);
			// The runtime step reports zero cards sent as failure, so do not offer a
			// dynamic zero-card activation (for example against a Cost 0 Unit).
			if (Count <= 0)
			{
				return false;
			}
			if (!ConsumeDeterministicResource(State.DeckCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.GraveyardCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::SendTopDeckCardsToGraveyardForBothPlayers:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
			{
				if (!ConsumeDeterministicResource(State.DeckCards[PlayerIndex], Count))
				{
					return false;
				}
				State.GraveyardCards[PlayerIndex] += Count;
			}
			break;
		}

		case ETCGEffectStepType::MoveGraveyardCardToBottomDeck:
		case ETCGEffectStepType::MoveGraveyardCardToTopDeck:
		case ETCGEffectStepType::MoveGraveyardCardsToTopDeck:
		case ETCGEffectStepType::MoveSelectedTargetsToBottomDeck:
		{
			const int32 RequestedCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			const int32 Count = Step.bAllowPartialSuccess
				? 1
				: RequestedCount;
			if (!ConsumeDeterministicResource(State.GraveyardCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.DeckCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::MoveGraveyardCardToHand:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			if (!ConsumeDeterministicResource(State.GraveyardCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.HandCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::MoveSelectedTargetsToHand:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			const FTCGEffectStep* SelectionStep = FindBoundTargetSelection(
				EffectRef,
				StepIndex);
			if (!SelectionStep)
			{
				return false;
			}

			const FTCGEffectTargetFilter& SelectionFilter = SelectionStep->TargetFilter;
			int32 RemainingCount = Count;
			auto ConsumeAllowedPile = [&RemainingCount](
				int32& AvailableCount,
				const bool bAllowed)
			{
				if (!bAllowed || RemainingCount <= 0)
				{
					return;
				}
				const int32 ConsumedCount = FMath::Min(AvailableCount, RemainingCount);
				AvailableCount -= ConsumedCount;
				RemainingCount -= ConsumedCount;
			};

			// Selected-to-hand is location-agnostic. Consume from the exact authored
			// source pile(s), rather than assuming every selected card came from the
			// graveyard. This keeps deck searches and graveyard/banishment/Extra Deck
			// recovery under the same reusable primitive and activation preflight.
			ConsumeAllowedPile(
				State.DeckCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::Deck));
			ConsumeAllowedPile(
				State.GraveyardCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::Graveyard));
			ConsumeAllowedPile(
				State.BanishCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::Banish));
			ConsumeAllowedPile(
				State.ExtraDeckCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::ExtraDeck));

			if (RemainingCount > 0)
			{
				return false;
			}
			State.HandCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::MoveSelectedTargetsToGraveyard:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			const FTCGEffectStep* SelectionStep = FindBoundTargetSelection(
				EffectRef,
				StepIndex);
			if (!SelectionStep)
			{
				return false;
			}

			const FTCGEffectTargetFilter& SelectionFilter = SelectionStep->TargetFilter;
			int32 RemainingCount = Count;
			auto ConsumeAllowedPile = [&RemainingCount](
				int32& AvailableCount,
				const bool bAllowed)
			{
				if (!bAllowed || RemainingCount <= 0)
				{
					return;
				}
				const int32 ConsumedCount = FMath::Min(AvailableCount, RemainingCount);
				AvailableCount -= ConsumedCount;
				RemainingCount -= ConsumedCount;
			};

			ConsumeAllowedPile(
				State.DeckCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::Deck));
			ConsumeAllowedPile(
				State.HandCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::Hand));
			ConsumeAllowedPile(
				State.BanishCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::Banish));
			ConsumeAllowedPile(
				State.ExtraDeckCards[ActingPlayerIndex],
				SelectionFilter.AllowsLocation(ETCGCardLocation::ExtraDeck));

			if (RemainingCount > 0)
			{
				return false;
			}
			State.GraveyardCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::MoveGraveyardCardsToHandAndTopDeck:
			if (!ConsumeDeterministicResource(State.GraveyardCards[ActingPlayerIndex], 2))
			{
				return false;
			}
			++State.HandCards[ActingPlayerIndex];
			++State.DeckCards[ActingPlayerIndex];
			break;

		case ETCGEffectStepType::MoveDeckCardToHand:
		{
			const int32 Count = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			if (!ConsumeDeterministicResource(State.DeckCards[ActingPlayerIndex], Count))
			{
				return false;
			}
			State.HandCards[ActingPlayerIndex] += Count;
			break;
		}

		case ETCGEffectStepType::AttachTopDeckCardToSourceMaterial:
			if (!ConsumeDeterministicResource(State.DeckCards[ControllerPlayerIndex], 1))
			{
				return false;
			}
			break;

		case ETCGEffectStepType::RevealTopDeckCardsAddElementToHand:
		{
			const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 2 : Step.Value);
			if (State.DeckCards[ActingPlayerIndex] < RevealCount)
			{
				return false;
			}
			// One revealed match enters the hand; the other cards remain in the deck.
			--State.DeckCards[ActingPlayerIndex];
			++State.HandCards[ActingPlayerIndex];
			break;
		}

		case ETCGEffectStepType::RevealTopDeckCardsAddOneRestBottom:
		{
			const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
			if (State.DeckCards[ActingPlayerIndex] < RevealCount)
			{
				return false;
			}
			// The revealed group stays in the deck when no eligible card exists. If a
			// matching card exists among the exact top group, one must enter the hand.
			if (HasMatchingCardAmongTopDeckCardsForActivationCheck(
				GameState,
				Step.TargetFilter,
				ActingPlayerIndex,
				RevealCount,
				false,
				false,
				SourceCardInstanceId))
			{
				--State.DeckCards[ActingPlayerIndex];
				++State.HandCards[ActingPlayerIndex];
			}
			break;
		}

		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom:
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestToGraveyard:
		{
			const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
			if (State.DeckCards[ActingPlayerIndex] < RevealCount)
			{
				return false;
			}
			if (Step.StepType == ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom)
			{
				// One card is played; the unchosen cards return to the deck.
				--State.DeckCards[ActingPlayerIndex];
			}
			else
			{
				// One required matching card is played first; every other revealed card
				// then goes to the graveyard as the same resolution segment.
				State.DeckCards[ActingPlayerIndex] -= RevealCount;
				State.GraveyardCards[ActingPlayerIndex] += FMath::Max(0, RevealCount - 1);
			}
			break;
		}

		case ETCGEffectStepType::RevealTopDeckCardChooseTopOrBottom:
			if (State.DeckCards[ActingPlayerIndex] <= 0)
			{
				return false;
			}
			break;

		case ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether:
		case ETCGEffectStepType::PlaySourceToEmptyZone:
		case ETCGEffectStepType::PlaySourceToZone:
		case ETCGEffectStepType::PlaySourceToTriggerTargetZone:
		case ETCGEffectStepType::PlaySourceOnSelectedUnit:
		{
			const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
			if (SourceCard && SourceCard->Location == ETCGCardLocation::Hand)
			{
				if (!ConsumeDeterministicResource(State.HandCards[ControllerPlayerIndex], 1))
				{
					return false;
				}
			}
			else if (SourceCard && SourceCard->Location == ETCGCardLocation::Graveyard)
			{
				if (!ConsumeDeterministicResource(State.GraveyardCards[ControllerPlayerIndex], 1))
				{
					return false;
				}
			}
			break;
		}

		case ETCGEffectStepType::PlayHandCardOnUnit:
		case ETCGEffectStepType::PlayGraveyardCardOnUnit:
			// These typed actions select their exact card only when this resolution
			// step runs. Their pair preflight below proves one currently exists; do
			// not subtract an arbitrary pile count and accidentally double-count the
			// same card with an unrelated deterministic action.
			break;

		case ETCGEffectStepType::PlaySelectedCardOnSelectedUnit:
		{
			const FTCGEffectStep* CardSelectionStep =
				EffectRef.Steps.IsValidIndex(
					Step.SecondarySelectedTargetStepIndex)
					? &EffectRef.Steps[
						Step.SecondarySelectedTargetStepIndex]
					: nullptr;
			if (!CardSelectionStep)
			{
				return false;
			}

			if (CardSelectionStep->TargetFilter.RestrictsToSingleLocation(
				ETCGCardLocation::Hand))
			{
				if (!ConsumeDeterministicResource(
					State.HandCards[ControllerPlayerIndex],
					1))
				{
					return false;
				}
			}
			else if (CardSelectionStep->TargetFilter.RestrictsToSingleLocation(
				ETCGCardLocation::Graveyard))
			{
				if (!ConsumeDeterministicResource(
					State.GraveyardCards[ControllerPlayerIndex],
					1))
				{
					return false;
				}
			}
			break;
		}

		case ETCGEffectStepType::PlaySelectedTargetToZone:
		case ETCGEffectStepType::PlaySelectedTargetToSourceZone:
		case ETCGEffectStepType::PlaySelectedTargetToEmptyZone:
		{
			const FTCGEffectStep* SelectionStep = FindBoundTargetSelection(
				EffectRef,
				StepIndex);
			if (SelectionStep
				&& SelectionStep->TargetFilter.RestrictsToSingleLocation(
					ETCGCardLocation::Hand))
			{
				if (!ConsumeDeterministicResource(State.HandCards[ActingPlayerIndex], 1))
				{
					return false;
				}
			}
			else if (SelectionStep
				&& SelectionStep->TargetFilter.RestrictsToSingleLocation(
					ETCGCardLocation::Graveyard))
			{
				if (!ConsumeDeterministicResource(State.GraveyardCards[ActingPlayerIndex], 1))
				{
					return false;
				}
			}
			break;
		}

		case ETCGEffectStepType::DiscardSource:
		{
			const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
			if (!SourceCard || SourceCard->Location != ETCGCardLocation::Hand
				|| !ConsumeDeterministicResource(State.HandCards[ControllerPlayerIndex], 1))
			{
				return false;
			}
			++State.GraveyardCards[ControllerPlayerIndex];
			break;
		}

		case ETCGEffectStepType::MoveSourceToHand:
		{
			const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
			if (!SourceCard || SourceCard->Location != ETCGCardLocation::Graveyard
				|| !ConsumeDeterministicResource(State.GraveyardCards[ControllerPlayerIndex], 1))
			{
				return false;
			}
			++State.HandCards[ControllerPlayerIndex];
			break;
		}

		default:
			break;
		}
	}

	return true;
}

/**
 * Validates opening costs/checks/choices before an effect is offered or publicly
 * activated. Deterministic hand/deck changes are simulated first; the structural
 * walk below can still stop at a state-changing step without losing later resource
 * requirements such as Brinewisp's topdeck-then-mill sequence.
 */
static bool CanEffectBeginResolving(
	const ATCG_GameState* GameState,
	const FTCGCardEffectRef& EffectRef,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId,
	const FGuid& TriggerTargetCardInstanceId,
	int32 SourceMaterialCountAtTrigger = INDEX_NONE)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ControllerPlayerIndex))
	{
		return false;
	}
	// AND ALSO is an explicit activation boundary. Only the mandatory opening is
	// considered here; each continuation is preflighted from live state when its
	// connector is reached during resolution. Recursing with the prefix keeps all
	// existing generic requirement/resource checks in one place.
	const int32 FirstAndAlsoIndex = EffectRef.Steps.IndexOfByPredicate(
		[](const FTCGEffectStep& Step)
		{
			return Step.StepType == ETCGEffectStepType::AndAlso;
		});
	if (FirstAndAlsoIndex != INDEX_NONE)
	{
		FTCGCardEffectRef OpeningEffectRef = EffectRef;
		OpeningEffectRef.Steps.SetNum(FirstAndAlsoIndex, EAllowShrinking::No);
		return CanEffectBeginResolving(
			GameState,
			OpeningEffectRef,
			ControllerPlayerIndex,
			SourceCardInstanceId,
			TriggerTargetCardInstanceId,
			SourceMaterialCountAtTrigger);
	}
	if (!HasCompleteRequiredActivationTargetAssignment(
		GameState,
		EffectRef,
		ControllerPlayerIndex,
		SourceCardInstanceId,
		TriggerTargetCardInstanceId))
	{
		return false;
	}
	if (!HasDeterministicActivationResources(
		GameState,
		EffectRef,
		ControllerPlayerIndex,
		SourceCardInstanceId,
		TriggerTargetCardInstanceId))
	{
		return false;
	}
	if (EffectHasMatchingMaterialDestroyStep(EffectRef)
		&& !HasValidMatchingMaterialDestroyPairForActivation(
			GameState,
			EffectRef,
			ControllerPlayerIndex,
			SourceCardInstanceId))
	{
		return false;
	}

	// Preflight requirements that may appear after an authored cost. These must be
	// legal before the activation is offered, otherwise the player could pay a cost
	// only to discover the effect never had a valid target or enough cards.
	for (int32 PreflightStepIndex = 0;
		PreflightStepIndex < EffectRef.Steps.Num();
		++PreflightStepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[PreflightStepIndex];
		if ((Step.ValueMode == ETCGEffectValueMode::BurningCardsOnFieldAllPlayers
				|| Step.ValueMode == ETCGEffectValueMode::BurningEnemyUnits)
			&& ResolveDiscardCountForActivationCheck(
				GameState,
				Step,
				ControllerPlayerIndex,
				SourceCardInstanceId,
				TriggerTargetCardInstanceId) <= 0)
		{
			// Dynamic effects that scale from active Burn have no legal activation
			// while that count is zero; do not ask for a target for a zero result.
			return false;
		}
		if (Step.StepType == ETCGEffectStepType::DestroyAllBurningUnits)
		{
			const bool bHasBurningUnit = GameState->MatchCards.ContainsByPredicate(
				[GameState](const FTCGCardInstance& Card)
				{
					if (Card.Location != ETCGCardLocation::Board
						|| !Card.StackId.IsValid()
						|| !HasActiveBurnForActivationCheck(Card))
					{
						return false;
					}
					const FTCGCardInstance* TopCard =
						GameState->FindTopCardInStack(Card.StackId);
					return TopCard
						&& TopCard->CardInstanceId == Card.CardInstanceId;
				});
			if (!bHasBurningUnit)
			{
				return false;
			}
		}
		if ((Step.StepType == ETCGEffectStepType::ReturnUnitToBottomDeck
				|| Step.StepType == ETCGEffectStepType::ReturnUnitToTopDeck
				|| Step.StepType == ETCGEffectStepType::SendUnitToGraveyard
				|| Step.StepType == ETCGEffectStepType::DestroyUnit)
			&& Step.TargetMode == ETCGEffectTargetMode::OppositeZoneUnit
			&& !HasOppositeZoneUnitForActivationCheck(GameState, SourceCardInstanceId))
		{
			return false;
		}

		if (Step.StepType == ETCGEffectStepType::AttachSelectedGraveyardCardToSourceMaterial
			|| Step.StepType == ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial)
		{
			bool bHasPrecedingSelection = false;
			for (int32 SelectionIndex = 0;
				SelectionIndex < PreflightStepIndex;
				++SelectionIndex)
			{
				const FTCGEffectStep& SelectionStep = EffectRef.Steps[SelectionIndex];
				if (SelectionStep.StepType == ETCGEffectStepType::SelectTarget)
				{
					bHasPrecedingSelection = true;
					break;
				}
			}
			// Selected-target consumers inherit their legality from the complete
			// assignment search above. Their own filters are often intentionally
			// empty because the preceding SelectTarget steps own that contract.
			if (bHasPrecedingSelection)
			{
				continue;
			}

			FTCGEffectTargetFilter GraveyardFilter = Step.TargetFilter;
			GraveyardFilter.OwnerMode = ETCGEffectTargetMode::Controller;
			GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
			GraveyardFilter.AllowedLocations.Reset();
			GraveyardFilter.bRequireTopCard = false;
			const int32 RequiredCardCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			if (CountCardsMatchingActivationFilter(
				GameState,
				GraveyardFilter,
				ControllerPlayerIndex,
				SourceCardInstanceId) < RequiredCardCount)
			{
				return false;
			}

			if (Step.StepType == ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial)
			{
				FTCGEffectTargetFilter UnitFilter = Step.SecondaryTargetFilter;
				UnitFilter.OwnerMode = ETCGEffectTargetMode::Controller;
				UnitFilter.RequiredLocation = ETCGCardLocation::Board;
				UnitFilter.AllowedLocations.Reset();
				UnitFilter.bRequireTopCard = true;
				if (!HasAnyCardMatchingActivationFilter(
					GameState,
					UnitFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId))
				{
					return false;
				}
			}
		}

	}

	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];

		if (DoesActivationDiscardDependOnSelectedTarget(Step)
			&& !HasAffordableTargetDependentDiscardForActivationCheck(
				GameState,
				EffectRef,
				StepIndex,
				ControllerPlayerIndex,
				SourceCardInstanceId))
		{
			return false;
		}

		if (Step.StepType == ETCGEffectStepType::RevealTopDeckCardsAddElementToHand)
		{
			const int32 ActingPlayerIndex =
				Step.TargetMode == ETCGEffectTargetMode::Opponent
					? 1 - ControllerPlayerIndex
					: ControllerPlayerIndex;
			const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 2 : Step.Value);
			if (!HasMatchingCardAmongTopDeckCardsForActivationCheck(
				GameState,
				Step.TargetFilter,
				ActingPlayerIndex,
				RevealCount,
				false,
				false,
				SourceCardInstanceId))
			{
				return false;
			}
		}

		if (Step.StepType == ETCGEffectStepType::RevealTopDeckCardsAddOneRestBottom)
		{
			const int32 ActingPlayerIndex =
				Step.TargetMode == ETCGEffectTargetMode::Opponent
					? 1 - ControllerPlayerIndex
					: ControllerPlayerIndex;
			const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
			// Looking at exactly three cards is the only activation requirement. A
			// missing Cost 0 Fire match is a valid resolution that bottoms all three.
			if (CountCardsInDeckForActivationCheck(GameState, ActingPlayerIndex)
				< RevealCount)
			{
				return false;
			}
		}

		if (Step.StepType == ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom
			|| Step.StepType == ETCGEffectStepType::RevealTopDeckCardsPlayOneRestToGraveyard)
		{
			const int32 ActingPlayerIndex =
				Step.TargetMode == ETCGEffectTargetMode::Opponent
					? 1 - ControllerPlayerIndex
					: ControllerPlayerIndex;
			const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
			if (CountCardsInDeckForActivationCheck(GameState, ActingPlayerIndex) < RevealCount)
			{
				return false;
			}
			if (!HasMatchingCardAmongTopDeckCardsForActivationCheck(
					GameState,
					Step.TargetFilter,
					ActingPlayerIndex,
					RevealCount,
					true,
					false,
					SourceCardInstanceId))
			{
				return false;
			}
		}

		if (Step.StepType == ETCGEffectStepType::PlaySelectedTargetToZone)
		{
			const FTCGEffectStep* SelectionStep = FindBoundTargetSelection(
				EffectRef,
				StepIndex);
			if (!SelectionStep)
			{
				return false;
			}

			const bool bHasPlayableSelectedTarget = GameState->MatchCards.ContainsByPredicate(
				[&](const FTCGCardInstance& Candidate)
				{
					return DoesCardMatchActivationFilter(
							GameState,
							Candidate,
							SelectionStep->TargetFilter,
							ControllerPlayerIndex,
							SourceCardInstanceId)
						&& HasLegalFieldZoneForActivationCheck(
							GameState,
							ControllerPlayerIndex,
							false,
							Candidate.CardInstanceId);
				});
			if (!bHasPlayableSelectedTarget)
			{
				return false;
			}
		}

		if (Step.StepType == ETCGEffectStepType::PlayCardToEmptyZone)
		{
			bool bHasPlayableTarget = false;
			if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
			{
				const FTCGEffectStep* SelectionStep =
					FindBoundTargetSelection(EffectRef, StepIndex);
				if (SelectionStep)
				{
					for (const FTCGCardInstance& Candidate : GameState->MatchCards)
					{
						if (Candidate.OwnerPlayerIndex == ControllerPlayerIndex
							&& Candidate.Location != ETCGCardLocation::Board
							&& DoesCardMatchActivationFilter(
								GameState,
								Candidate,
								SelectionStep->TargetFilter,
								ControllerPlayerIndex,
								SourceCardInstanceId)
							&& HasLegalFieldZoneForActivationCheck(
								GameState,
								ControllerPlayerIndex,
								false,
								Candidate.CardInstanceId))
						{
							bHasPlayableTarget = true;
							break;
						}
					}
				}
			}
			else
			{
				const FGuid TargetCardInstanceId =
					(Step.TargetMode == ETCGEffectTargetMode::SourceCard
						|| Step.TargetMode == ETCGEffectTargetMode::None)
						? SourceCardInstanceId
						: TriggerTargetCardInstanceId;
				const FTCGCardInstance* TargetCard =
					GameState->FindCardInstance(TargetCardInstanceId);
				bHasPlayableTarget = TargetCard
					&& TargetCard->OwnerPlayerIndex == ControllerPlayerIndex
					&& TargetCard->Location != ETCGCardLocation::Board
					&& HasLegalFieldZoneForActivationCheck(
						GameState,
						ControllerPlayerIndex,
						false,
						TargetCardInstanceId);
			}
			if (!bHasPlayableTarget)
			{
				return false;
			}
		}

		if (Step.StepType == ETCGEffectStepType::AttachSelectedUnitToSourceMaterial)
		{
			const FTCGEffectStep* SelectionStep = FindBoundTargetSelection(
				EffectRef,
				StepIndex);
			const FTCGCardInstance* SourceCard =
				FindActiveTopUnitForActivationCheck(GameState, SourceCardInstanceId);
			if (!SelectionStep
				|| !SourceCard
				|| !IsSourceActiveBoardUnitForActivationCheck(
					GameState,
					ControllerPlayerIndex,
					SourceCardInstanceId))
			{
				return false;
			}

			bool bHasAttachableTarget = false;
			for (const FTCGCardInstance& CandidateTarget : GameState->MatchCards)
			{
				if (CandidateTarget.Location == ETCGCardLocation::Board
					&& CandidateTarget.StackId.IsValid()
					&& CandidateTarget.StackId != SourceCard->StackId
					&& DoesCardMatchActivationFilter(
						GameState,
						CandidateTarget,
						SelectionStep->TargetFilter,
						ControllerPlayerIndex,
						SourceCardInstanceId)
					&& DoesCardMatchActivationFilter(
						GameState,
						CandidateTarget,
						Step.TargetFilter,
						ControllerPlayerIndex,
						SourceCardInstanceId))
				{
					bHasAttachableTarget = true;
					break;
				}
			}
			if (!bHasAttachableTarget)
			{
				return false;
			}
		}

		if (Step.StepType == ETCGEffectStepType::PlayGraveyardCardOnUnit)
		{
			bool bHasLegalCardHostPair = false;
			if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
			{
				const FTCGEffectStep* HostSelection =
					FindBoundTargetSelection(EffectRef, StepIndex);
				bHasLegalCardHostPair = HostSelection
					&& HasPlayableTypedCardOnMatchingHostForActivationCheck(
						GameState,
						Step.TargetFilter,
						ETCGCardLocation::Graveyard,
						HostSelection->TargetFilter,
						ControllerPlayerIndex,
						SourceCardInstanceId,
						Step.bIgnorePlacementElementRestriction,
						Step.bIgnorePlacementCostRestriction);
			}
			else
			{
				const FGuid HostCardInstanceId =
					(Step.TargetMode == ETCGEffectTargetMode::SourceCard
						|| Step.TargetMode == ETCGEffectTargetMode::None)
						? SourceCardInstanceId
						: TriggerTargetCardInstanceId;
				bHasLegalCardHostPair =
					HasPlayableTypedCardOnFixedHostForActivationCheck(
						GameState,
						Step.TargetFilter,
						ETCGCardLocation::Graveyard,
						ControllerPlayerIndex,
						HostCardInstanceId,
						SourceCardInstanceId,
						Step.bIgnorePlacementElementRestriction,
						Step.bIgnorePlacementCostRestriction);
			}
			if (!bHasLegalCardHostPair)
			{
				return false;
			}
		}

		if (Step.Timing == ETCGEffectStepTiming::Resolution
			&& Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
			&& (Step.StepType == ETCGEffectStepType::RemoveMaterialFromTargetUnit
				|| Step.StepType == ETCGEffectStepType::DetachMaterials
				|| Step.StepType == ETCGEffectStepType::DetachFilteredMaterials
				|| Step.StepType == ETCGEffectStepType::DetachAllMaterials
				|| Step.StepType == ETCGEffectStepType::MoveBottomOverlayToGraveyard
				|| Step.StepType == ETCGEffectStepType::CheckMaterialCount))
		{
			const FTCGEffectStep* SelectionStep =
				FindBoundTargetSelection(EffectRef, StepIndex);
			bool bHasLegalMaterialTarget = false;
			if (SelectionStep)
			{
				for (const FTCGCardInstance& Candidate : GameState->MatchCards)
				{
					if (!DoesCardMatchActivationFilter(
						GameState,
						Candidate,
						SelectionStep->TargetFilter,
						ControllerPlayerIndex,
						SourceCardInstanceId))
					{
						continue;
					}

					const int32 AvailableMaterials =
						CountMaterialsUnderUnitForActivationCheck(
							GameState,
							Candidate.CardInstanceId);
					if (Step.StepType == ETCGEffectStepType::CheckMaterialCount)
					{
						bHasLegalMaterialTarget =
							AvailableMaterials == FMath::Max(0, Step.Value);
					}
					else if (Step.StepType == ETCGEffectStepType::DetachFilteredMaterials)
					{
						bHasLegalMaterialTarget =
							CanPayFilteredDetachForActivationCheck(
								GameState,
								Step,
								Candidate.CardInstanceId,
								SourceCardInstanceId);
					}
					else
					{
						const int32 RequiredMaterials =
							Step.StepType == ETCGEffectStepType::DetachMaterials
								? FMath::Max(1, Step.Value)
								: 1;
						bHasLegalMaterialTarget =
							AvailableMaterials >= RequiredMaterials
							|| (Step.StepType == ETCGEffectStepType::DetachMaterials
								&& Step.bAllowPartialSuccess
								&& AvailableMaterials > 0);
					}
					if (bHasLegalMaterialTarget)
					{
						break;
					}
				}
			}
			if (!bHasLegalMaterialTarget)
			{
				return false;
			}
		}

		if (Step.StepType != ETCGEffectStepType::MoveSelectedTargetsToBottomDeck
			&& Step.StepType != ETCGEffectStepType::MoveSelectedTargetsToHand
			&& Step.StepType != ETCGEffectStepType::MoveSelectedTargetsToGraveyard
			&& Step.StepType != ETCGEffectStepType::BanishSourceAndSelectedTargets
			&& Step.StepType != ETCGEffectStepType::PlaySelectedTargetToEmptyZone
			&& Step.StepType != ETCGEffectStepType::PlaySourceOnSelectedUnit)
		{
			continue;
		}
		// These steps consume the chain entry's accumulated selections. Their own
		// TargetFilter is not the selection contract (and an unauthored filter keeps
		// the legacy Board defaults), so requiring it to match a preceding selection
		// silently rejects valid graveyard effects such as Foamwake Martyr. Validate
		// the authored selection topology itself instead.
		int32 PrecedingSelectionCount = 0;
		for (int32 SelectionIndex = 0; SelectionIndex < StepIndex; ++SelectionIndex)
		{
			const FTCGEffectStep& SelectionStep = EffectRef.Steps[SelectionIndex];
			if (SelectionStep.StepType == ETCGEffectStepType::SelectTarget)
			{
				PrecedingSelectionCount += FMath::Max(
					1,
					SelectionStep.Value <= 0 ? 1 : SelectionStep.Value);
			}
		}

		const int32 RequiredSelectionCount = Step.bAllowPartialSuccess
			? 1
			: (Step.Value > 0 ? Step.Value : 1);
		if (PrecedingSelectionCount < RequiredSelectionCount)
		{
			return false;
		}
	}

	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.StepType == ETCGEffectStepType::None
			|| Step.StepType == ETCGEffectStepType::Then)
		{
			continue;
		}

		switch (Step.StepType)
		{
		case ETCGEffectStepType::SpendAether:
		{
			if (Step.Timing != ETCGEffectStepTiming::ActivationRequirement
				&& Step.Timing != ETCGEffectStepTiming::ActivationCost)
			{
				return false;
			}
			const int32 Amount = FMath::Max(
				0,
				ResolveDiscardCountForActivationCheck(
					GameState,
					Step,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					TriggerTargetCardInstanceId));
			if (!GameState->CanPlayerAffordAetherCost(
					ControllerPlayerIndex,
					Amount))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::CheckControllerControlsNoUnits:
		{
			for (const FTCGCardInstance& Card : GameState->MatchCards)
			{
				if (Card.OwnerPlayerIndex == ControllerPlayerIndex
					&& Card.Location == ETCGCardLocation::Board)
				{
					return false;
				}
			}
			// This check does not mutate state; validate the next opening step too.
			continue;
		}
		case ETCGEffectStepType::CheckSourceMaterialCountAtTrigger:
		{
			const int32 MaterialCount = SourceMaterialCountAtTrigger != INDEX_NONE
				? SourceMaterialCountAtTrigger
				: GameState->GetCardsUnderneathCount(
					ResolveActiveUnitCardIdForActivationCheck(
						GameState,
						SourceCardInstanceId));
			if (MaterialCount < FMath::Max(0, Step.Value))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::SelectTarget:
			if (Step.Timing == ETCGEffectStepTiming::Resolution
				&& Step.bDeferTargetAvailabilityUntilResolution)
			{
				// Earlier ordered resolution steps may create this target. The live
				// picker revalidates the authored filter when execution reaches it.
				continue;
			}
			if (CountCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId)
				< FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value))
			{
				return false;
			}
			// Consecutive target steps are all opening requirements. Keep checking
			// instead of accepting the effect after only its first legal target.
			continue;

		case ETCGEffectStepType::DiscardCards:
			// A selected-target-dependent payer/count was exhaustively preflighted
			// against the preceding target declaration above. No identity is locked
			// yet during this structural walk, so do not accidentally recheck it as
			// an invalid empty target.
			if (Step.Timing != ETCGEffectStepTiming::ActivationCost
				|| DoesActivationDiscardDependOnSelectedTarget(Step))
			{
				// Ordered resolution-resource feasibility (including draw-then-discard)
				// was already proven by HasDeterministicActivationResources.
				continue;
			}
			{
				FGuid PayerTargetCardInstanceId;
				if (Step.TargetMode == ETCGEffectTargetMode::SourceCard)
				{
					PayerTargetCardInstanceId = SourceCardInstanceId;
				}
				else if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
				{
					PayerTargetCardInstanceId = TriggerTargetCardInstanceId;
				}
				if (!CanPayDiscardForActivationCheck(
					GameState,
					Step,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					PayerTargetCardInstanceId))
				{
					return false;
				}
				continue;
			}
		case ETCGEffectStepType::MoveHandCardToTopDeck:
			// The ordered resource simulator accounts for cards drawn by earlier steps.
			// A typed filter, however, is an identity requirement and cannot be
			// satisfied by merely counting an unknown future draw.
			if (HasMeaningfulTypedFilterConstraintForActivationCheck(Step.TargetFilter)
				&& CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Hand,
					ResolveDeterministicResourcePlayerIndex(Step, ControllerPlayerIndex),
					SourceCardInstanceId) < FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value))
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::MoveGraveyardCardToBottomDeck:
		case ETCGEffectStepType::MoveGraveyardCardToTopDeck:
		case ETCGEffectStepType::MoveGraveyardCardsToTopDeck:
			// The ordered resource simulator accounts for cards milled by earlier steps.
			if (HasMeaningfulTypedFilterConstraintForActivationCheck(Step.TargetFilter))
			{
				const int32 RequestedCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
				const int32 RequiredCount = Step.bAllowPartialSuccess ? 1 : RequestedCount;
				if (CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Graveyard,
					ResolveDeterministicResourcePlayerIndex(Step, ControllerPlayerIndex),
					SourceCardInstanceId) < RequiredCount)
				{
					return false;
				}
			}
			continue;
		case ETCGEffectStepType::MoveGraveyardCardToHand:
			if (HasMeaningfulTypedFilterConstraintForActivationCheck(Step.TargetFilter)
				&& CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Graveyard,
					ResolveDeterministicResourcePlayerIndex(Step, ControllerPlayerIndex),
					SourceCardInstanceId) < FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value))
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::MoveGraveyardCardsToHandAndTopDeck:
			// The ordered resource simulator accounts for cards milled by earlier steps.
			if (HasMeaningfulTypedFilterConstraintForActivationCheck(Step.TargetFilter)
				&& CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Graveyard,
					ResolveDeterministicResourcePlayerIndex(Step, ControllerPlayerIndex),
					SourceCardInstanceId) < 2)
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::MoveDeckCardToHand:
			if (HasMeaningfulTypedFilterConstraintForActivationCheck(Step.TargetFilter)
				&& CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Deck,
					ResolveDeterministicResourcePlayerIndex(Step, ControllerPlayerIndex),
					SourceCardInstanceId) < FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value))
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::PlaySourceToEmptyZone:
		{
			const bool bWillVacateOwnZone =
				(EffectRef.Trigger == ETCGEffectTrigger::OnDestroyed
					|| EffectRef.Trigger == ETCGEffectTrigger::OnDestroyedByBattle
					|| EffectRef.Trigger == ETCGEffectTrigger::OnDestroyedByEffect)
				&& IsSourceTopBoardUnitForActivationCheck(
					GameState,
					ControllerPlayerIndex,
					SourceCardInstanceId);
			if (!bWillVacateOwnZone
				&& !HasLegalFieldZoneForActivationCheck(
					GameState,
					ControllerPlayerIndex,
					false,
					SourceCardInstanceId))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::PlaySourceToZone:
		{
			const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
			if (!SourceCard
				|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex
				|| (SourceCard->Location != ETCGCardLocation::Hand
					&& SourceCard->Location != ETCGCardLocation::Graveyard)
				|| !HasLegalFieldZoneForActivationCheck(
					GameState,
					ControllerPlayerIndex,
					Step.bAllowOccupiedPlayZones,
					SourceCardInstanceId))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom:
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestToGraveyard:
		case ETCGEffectStepType::RevealTopDeckCardsAddElementToHand:
		case ETCGEffectStepType::RevealTopDeckCardsAddOneRestBottom:
		case ETCGEffectStepType::PlaySelectedTargetToZone:
		case ETCGEffectStepType::PlaySelectedTargetToEmptyZone:
		case ETCGEffectStepType::PlaySelectedTargetToSourceZone:
		case ETCGEffectStepType::PlaySourceToTriggerTargetZone:
		case ETCGEffectStepType::PlaySourceOnSelectedUnit:
		case ETCGEffectStepType::MoveSelectedTargetToHandOrPlayToEmptyZone:
		case ETCGEffectStepType::MoveSelectedTargetsToHand:
		case ETCGEffectStepType::MoveSelectedTargetsToGraveyard:
		case ETCGEffectStepType::AttachSelectedUnitToSourceMaterial:
		case ETCGEffectStepType::BanishSourceAndSelectedTargets:
		case ETCGEffectStepType::PlaySelectedCardOnSelectedUnit:
			// These generic steps have their deck/zone/source and authored selection
			// topology validated in the structural preflight pass above.
			continue;

		case ETCGEffectStepType::PlayGraveyardCardToZonePayAether:
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether:
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZone:
		case ETCGEffectStepType::PlayGraveyardCardToZone:
		{
			if (Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZonePayAether
				&& Step.bDeferTargetAvailabilityUntilResolution)
			{
				// An earlier ordered resolution step may create the graveyard card
				// (for example, discard it). The live picker revalidates afterward.
				continue;
			}
			const bool bPayAetherCost =
				Step.StepType == ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether
				|| Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZonePayAether;
			const int32 ActingPlayerIndex =
				!bPayAetherCost && Step.TargetMode == ETCGEffectTargetMode::Opponent
					? 1 - ControllerPlayerIndex
					: ControllerPlayerIndex;
			FTCGEffectTargetFilter GraveyardFilter = Step.TargetFilter;
			GraveyardFilter.OwnerMode = ETCGEffectTargetMode::Controller;
			GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
			GraveyardFilter.AllowedLocations.Reset();
			const bool bAllowOccupiedZones =
				Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZonePayAether
				|| Step.bAllowOccupiedPlayZones;
			if (!HasPlayableTypedCardForActivationCheck(
				GameState,
				GraveyardFilter,
				ETCGCardLocation::Graveyard,
					ActingPlayerIndex,
					bAllowOccupiedZones,
					SourceCardInstanceId,
					!bAllowOccupiedZones,
					bPayAetherCost))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether:
		{
			const FTCGCardInstance* SourceCard =
				GameState->FindCardInstance(SourceCardInstanceId);
			if (!SourceCard
				|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex
				|| SourceCard->Location != ETCGCardLocation::Graveyard
				|| !GameState->CanPlayerAffordAetherCost(
					ControllerPlayerIndex,
					GameState->GetEffectiveCardPlayCost(SourceCardInstanceId))
				|| !HasLegalFieldZoneForActivationCheck(
					GameState,
					ControllerPlayerIndex,
					Step.bAllowOccupiedPlayZones,
					SourceCardInstanceId))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::PlayHandCardToEmptyZone:
			if (!HasPlayableTypedCardForActivationCheck(
				GameState,
				Step.TargetFilter,
				ETCGCardLocation::Hand,
				ControllerPlayerIndex,
				false,
				SourceCardInstanceId))
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::PlayHandCardOnUnit:
			if (!HasPlayableTypedCardOnMatchingHostForActivationCheck(
				GameState,
				Step.TargetFilter,
				ETCGCardLocation::Hand,
				Step.SecondaryTargetFilter,
				ControllerPlayerIndex,
				SourceCardInstanceId,
				Step.bIgnorePlacementElementRestriction,
				Step.bIgnorePlacementCostRestriction))
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::AttachSourceToWaterUnitMaterial:
		case ETCGEffectStepType::AttachSourceToUnitMaterial:
		{
			const FTCGCardInstance* SourceCard =
				GameState->FindCardInstance(SourceCardInstanceId);
			if (!IsSupportedAttachSourceLocationForActivationCheck(
					SourceCard,
					ControllerPlayerIndex))
			{
				return false;
			}

			FGuid RequiredHostCardInstanceId;
			if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
			{
				RequiredHostCardInstanceId = TriggerTargetCardInstanceId;
			}
			if (!HasAttachableTopBoardUnitForActivationCheck(
					GameState,
					Step.TargetFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					RequiredHostCardInstanceId))
			{
				return false;
			}

			if (EffectRef.Trigger == ETCGEffectTrigger::OnYourUnitPlayed
				&& Step.TargetMode == ETCGEffectTargetMode::TriggerTarget
				&& SourceCard->Location != ETCGCardLocation::Hand)
			{
				return false;
			}
			continue;
		}

		case ETCGEffectStepType::AttachGraveyardCardToSourceMaterial:
		{
			if (CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Graveyard,
					ControllerPlayerIndex,
					SourceCardInstanceId) < 1)
			{
				return false;
			}

			if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
			{
				const FTCGEffectStep* HostSelection =
					FindBoundTargetSelection(EffectRef, StepIndex);
				if (!HostSelection
					|| !HasAttachableTopBoardUnitForActivationCheck(
						GameState,
						HostSelection->TargetFilter,
						ControllerPlayerIndex,
						SourceCardInstanceId))
				{
					return false;
				}
				continue;
			}

			const FGuid PrintedHostId =
				Step.TargetMode == ETCGEffectTargetMode::TriggerTarget
					? TriggerTargetCardInstanceId
					: SourceCardInstanceId;
			const FTCGCardInstance* ActiveHost =
				FindActiveTopUnitForActivationCheck(GameState, PrintedHostId);
			if (!ActiveHost
				|| ActiveHost->OwnerPlayerIndex != ControllerPlayerIndex)
			{
				return false;
			}
			continue;
		}

		case ETCGEffectStepType::AttachTopDeckCardToSourceMaterial:
			if (!CanAttachTopDeckCardToSourceForActivationCheck(
				GameState,
				ControllerPlayerIndex,
				SourceCardInstanceId))
			{
				return false;
			}
			continue;

		case ETCGEffectStepType::ModifyAttack:
		case ETCGEffectStepType::ModifyDefense:
		case ETCGEffectStepType::ModifyAttackUntilBattleEnd:
		{
			if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
			{
				// A preceding SelectTarget step supplies this target at resolution.
				continue;
			}

			FGuid TargetCardInstanceId = TriggerTargetCardInstanceId;
			if (Step.TargetMode == ETCGEffectTargetMode::SourceCard
				|| Step.TargetMode == ETCGEffectTargetMode::None)
			{
				const FTCGCardInstance* PrintedSource =
					GameState->FindCardInstance(SourceCardInstanceId);
				const FTCGCardInstance* ActiveSourceUnit =
					PrintedSource
					&& PrintedSource->Location == ETCGCardLocation::Board
					&& PrintedSource->StackId.IsValid()
						? GameState->FindTopCardInStack(PrintedSource->StackId)
						: nullptr;
				TargetCardInstanceId = ActiveSourceUnit
					? ActiveSourceUnit->CardInstanceId
					: SourceCardInstanceId;
			}
			else if (Step.TargetMode == ETCGEffectTargetMode::OppositeZoneUnit)
			{
				TargetCardInstanceId.Invalidate();
				const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
				if (!SourceCard
					|| SourceCard->Location != ETCGCardLocation::Board
					|| !GameState->IsValidPlayerIndex(SourceCard->OwnerPlayerIndex))
				{
					return false;
				}

				for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
				{
					if (SourceCard->ZoneId != ATCG_GameState::GetFieldZoneId(SourceCard->OwnerPlayerIndex, FieldIndex))
					{
						continue;
					}
					const FTCGCardInstance* OppositeUnit = GameState->FindTopCardInZone(
						ATCG_GameState::GetFieldZoneId(
							1 - SourceCard->OwnerPlayerIndex,
							ATCG_GameState::GetOpposingFieldZoneIndex(FieldIndex)));
					if (!OppositeUnit)
					{
						return false;
					}
					TargetCardInstanceId = OppositeUnit->CardInstanceId;
					break;
				}
				if (!TargetCardInstanceId.IsValid())
				{
					return false;
				}
			}

			const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
			if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board)
			{
				return false;
			}
			continue;
		}

		case ETCGEffectStepType::BoostAllOwnUnitsThisRound:
		case ETCGEffectStepType::ModifyAttackAllOwnUnits:
		case ETCGEffectStepType::ModifyAttackAllOwnUnitsUntilBattleEnd:
		{
			FTCGEffectTargetFilter UnitFilter = Step.TargetFilter;
			UnitFilter.OwnerMode = ETCGEffectTargetMode::Controller;
			UnitFilter.RequiredLocation = ETCGCardLocation::Board;
			UnitFilter.AllowedLocations.Reset();
			UnitFilter.bRequireTopCard = true;
			if (!HasAnyCardMatchingActivationFilter(
				GameState,
				UnitFilter,
				ControllerPlayerIndex,
				SourceCardInstanceId))
			{
				return false;
			}
			continue;
		}

		case ETCGEffectStepType::DestroyUnit:
		case ETCGEffectStepType::SendUnitToGraveyard:
		case ETCGEffectStepType::ReturnUnitToHand:
		case ETCGEffectStepType::ReturnUnitToBottomDeck:
		case ETCGEffectStepType::ReturnUnitToTopDeck:
		case ETCGEffectStepType::ApplyBurn:
		case ETCGEffectStepType::DealDamage:
		case ETCGEffectStepType::HealDefense:
		case ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath:
		case ETCGEffectStepType::GrantCanAttackTurnPlayed:
		{
			if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
			{
				// A formal/legacy selection is validated by the complete assignment
				// pass above and revalidated again when the link resolves.
				continue;
			}

			FGuid TargetCardInstanceId = TriggerTargetCardInstanceId;
			if (Step.TargetMode == ETCGEffectTargetMode::SourceCard
				|| Step.TargetMode == ETCGEffectTargetMode::None)
			{
				TargetCardInstanceId = ResolveActiveUnitCardIdForActivationCheck(
					GameState,
					SourceCardInstanceId);
			}
			else if (Step.TargetMode == ETCGEffectTargetMode::OppositeZoneUnit)
			{
				TargetCardInstanceId = FindOppositeZoneUnitForActivationCostCheck(
					GameState,
					SourceCardInstanceId);
			}

			const FTCGCardInstance* TargetCard =
				GameState->FindCardInstance(TargetCardInstanceId);
			const FTCGCardInstance* TargetTopCard =
				TargetCard && TargetCard->StackId.IsValid()
					? GameState->FindTopCardInStack(TargetCard->StackId)
					: nullptr;
			if (!TargetCard
				|| TargetCard->Location != ETCGCardLocation::Board
				|| !TargetTopCard
				|| TargetTopCard->CardInstanceId != TargetCardInstanceId)
			{
				return false;
			}
			continue;
		}

		case ETCGEffectStepType::RemoveMaterialFromTargetUnit:
		case ETCGEffectStepType::DetachMaterials:
		case ETCGEffectStepType::DetachFilteredMaterials:
		case ETCGEffectStepType::DetachAllMaterials:
		case ETCGEffectStepType::MoveBottomOverlayToGraveyard:
		case ETCGEffectStepType::CheckMaterialCount:
		{
			FGuid TargetCardInstanceId = TriggerTargetCardInstanceId;
			if (Step.TargetMode == ETCGEffectTargetMode::SourceCard
				|| Step.TargetMode == ETCGEffectTargetMode::None)
			{
				TargetCardInstanceId = ResolveActiveUnitCardIdForActivationCheck(
					GameState,
					SourceCardInstanceId);
			}
			else if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
			{
				// The structural pass above validates the selected target together
				// with this consumer's exact material requirement.
				continue;
			}
			if (Step.StepType == ETCGEffectStepType::CheckMaterialCount)
			{
				if (CountMaterialsUnderUnitForActivationCheck(
					GameState,
					TargetCardInstanceId) != FMath::Max(0, Step.Value))
				{
					return false;
				}
				continue;
			}
			if (Step.StepType == ETCGEffectStepType::DetachFilteredMaterials)
			{
				if (!CanPayFilteredDetachForActivationCheck(
					GameState,
					Step,
					TargetCardInstanceId,
					SourceCardInstanceId))
				{
					return false;
				}
				continue;
			}
			const int32 RequiredMaterials =
				Step.StepType == ETCGEffectStepType::DetachAllMaterials
					? 0
					: (Step.StepType == ETCGEffectStepType::DetachMaterials
						? FMath::Max(1, Step.Value)
						: 1);
			const int32 AvailableMaterials =
				CountMaterialsUnderUnitForActivationCheck(GameState, TargetCardInstanceId);
			if (AvailableMaterials < RequiredMaterials
				&& !(Step.StepType == ETCGEffectStepType::DetachMaterials
					&& Step.bAllowPartialSuccess
					&& AvailableMaterials > 0))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::DiscardSource:
		{
			const FTCGCardInstance* SourceCard =
				GameState->FindCardInstance(SourceCardInstanceId);
			if (!SourceCard
				|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex
				|| SourceCard->Location != ETCGCardLocation::Hand)
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::BanishSource:
		{
			const FTCGCardInstance* SourceCard =
				GameState->FindCardInstance(SourceCardInstanceId);
			if (!IsSupportedAttachSourceLocationForActivationCheck(
					SourceCard,
					ControllerPlayerIndex))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::StealMaterials:
		{
			if (!IsSourceActiveBoardUnitForActivationCheck(
					GameState,
					ControllerPlayerIndex,
					SourceCardInstanceId))
			{
				return false;
			}

			FTCGEffectTargetFilter MaterialHostFilter = Step.TargetFilter;
			MaterialHostFilter.RequiredLocation = ETCGCardLocation::Board;
			MaterialHostFilter.AllowedLocations.Reset();
			MaterialHostFilter.bRequireTopCard = true;
			MaterialHostFilter.bRequireMinimumMaterialCount = true;
			MaterialHostFilter.MinimumMaterialCount = FMath::Max(
				1,
				Step.bAllowPartialSuccess ? 1 : FMath::Max(1, Step.Value));
			FGuid RequiredFromUnitId;
			if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
			{
				RequiredFromUnitId = TriggerTargetCardInstanceId;
			}
			if (!HasAttachableTopBoardUnitForActivationCheck(
					GameState,
					MaterialHostFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId,
					RequiredFromUnitId))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::SwapUnitZones:
		case ETCGEffectStepType::SwapTwoOpponentUnitsZones:
		{
			FTCGEffectTargetFilter OpponentUnitFilter = Step.TargetFilter;
			OpponentUnitFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
			OpponentUnitFilter.RequiredLocation = ETCGCardLocation::Board;
			OpponentUnitFilter.AllowedLocations.Reset();
			OpponentUnitFilter.bRequireTopCard = true;
			if (CountCardsMatchingActivationFilter(
					GameState,
					OpponentUnitFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId) < 2)
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::PreventBattleDestruction:
			if (!GameState->IsAttackDeclarationInProgress()
				|| !FindActiveTopUnitForActivationCheck(
					GameState,
					SourceCardInstanceId))
			{
				return false;
			}
			continue;
		case ETCGEffectStepType::PreventRetaliation:
		{
			const FGuid ActiveAttackerId =
				ResolveActiveUnitCardIdForActivationCheck(
					GameState,
					SourceCardInstanceId);
			if (!GameState->IsAttackDeclarationInProgress()
				|| EffectRef.Trigger != ETCGEffectTrigger::OnAttack
				|| !GameState->IsActiveBattleDeclaration(
					ActiveAttackerId,
					TriggerTargetCardInstanceId))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEnd:
		{
			FTCGEffectTargetFilter OwnUnitFilter = Step.SecondaryTargetFilter;
			OwnUnitFilter.OwnerMode = ETCGEffectTargetMode::Controller;
			OwnUnitFilter.RequiredLocation = ETCGCardLocation::Board;
			OwnUnitFilter.AllowedLocations.Reset();
			OwnUnitFilter.bRequireTopCard = true;
			if (!GameState->IsAttackDeclarationInProgress()
				|| CountTypedCardsMatchingActivationFilter(
					GameState,
					Step.TargetFilter,
					ETCGCardLocation::Hand,
					ControllerPlayerIndex,
					SourceCardInstanceId) < 1
				|| !HasAnyCardMatchingActivationFilter(
					GameState,
					OwnUnitFilter,
					ControllerPlayerIndex,
					SourceCardInstanceId))
			{
				return false;
			}
			continue;
		}
		case ETCGEffectStepType::MoveSourceToHand:
		{
			const FTCGCardInstance* SourceCard =
				GameState->FindCardInstance(SourceCardInstanceId);
			if (!SourceCard
				|| SourceCard->OwnerPlayerIndex != ControllerPlayerIndex
				|| SourceCard->Location != ETCGCardLocation::Graveyard)
			{
				return false;
			}
			continue;
		}

		// These primitives have no additional identity/phase requirement beyond
		// the ordered resource simulation, complete target assignment, or dedicated
		// relational preflight performed above. Listing them explicitly keeps this
		// activation matrix exhaustive as new serialized step types are appended.
		case ETCGEffectStepType::DrawCards:
		case ETCGEffectStepType::SendTopDeckCardToGraveyard:
		case ETCGEffectStepType::SendTopDeckCardsToGraveyard:
		case ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount:
		case ETCGEffectStepType::DrawCardsForBothPlayers:
		case ETCGEffectStepType::DiscardRandomCards:
		case ETCGEffectStepType::CannotBeDestroyedByCardEffects:
		case ETCGEffectStepType::CanAttackTurnPlayed:
		case ETCGEffectStepType::Taunt:
		case ETCGEffectStepType::BurnDamagerWhenDamaged:
		case ETCGEffectStepType::BurnDealsTwoDamage:
		case ETCGEffectStepType::Resonate:
		case ETCGEffectStepType::DefensePerBurningUnit:
		case ETCGEffectStepType::CostReducedPerBurningEnemyUnit:
		case ETCGEffectStepType::DestroyAllBurningUnits:
		case ETCGEffectStepType::GainAether:
		case ETCGEffectStepType::NegateAttack:
		case ETCGEffectStepType::MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement:
		case ETCGEffectStepType::SendTopDeckCardsToGraveyardForBothPlayers:
		case ETCGEffectStepType::RevealTopDeckCardChooseTopOrBottom:
			continue;
		default:
			// This step may change the state. Its own resolver will fizzle safely;
			// keep walking so later independent requirements are still preflighted.
			continue;
		}
	}

	return true;
}

static bool CanBeginAndAlsoContinuationInternal(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const int32 AndAlsoStepIndex,
	int32& OutNextConnectorIndex)
{
	OutNextConnectorIndex = ChainEntry.EffectRef.Steps.Num();
	if (!GameState
		|| !ChainEntry.EffectRef.Steps.IsValidIndex(AndAlsoStepIndex)
		|| ChainEntry.EffectRef.Steps[AndAlsoStepIndex].StepType
			!= ETCGEffectStepType::AndAlso)
	{
		return false;
	}

	for (int32 StepIndex = AndAlsoStepIndex + 1;
		StepIndex < ChainEntry.EffectRef.Steps.Num();
		++StepIndex)
	{
		if (ChainEntry.EffectRef.Steps[StepIndex].StepType
			== ETCGEffectStepType::AndAlso)
		{
			OutNextConnectorIndex = StepIndex;
			break;
		}
	}

	const int32 ContinuationStartIndex = AndAlsoStepIndex + 1;
	if (ContinuationStartIndex >= OutNextConnectorIndex)
	{
		return false;
	}

	FTCGCardEffectRef ContinuationEffectRef = ChainEntry.EffectRef;
	ContinuationEffectRef.Steps.Reset(OutNextConnectorIndex - ContinuationStartIndex);
	bool bHasMeaningfulStep = false;
	for (int32 OriginalStepIndex = ContinuationStartIndex;
		OriginalStepIndex < OutNextConnectorIndex;
		++OriginalStepIndex)
	{
		FTCGEffectStep ContinuationStep =
			ChainEntry.EffectRef.Steps[OriginalStepIndex];
		if (ContinuationStep.StepType != ETCGEffectStepType::None
			&& ContinuationStep.StepType != ETCGEffectStepType::Then)
		{
			bHasMeaningfulStep = true;
		}

		// Explicit target bindings inside the branch retain their authored identity
		// after the range is copied. A branch may not depend on a target declaration
		// outside itself; that would no longer be an independent continuation.
		if (ContinuationStep.SelectedTargetStepIndex != INDEX_NONE)
		{
			if (ContinuationStep.SelectedTargetStepIndex < ContinuationStartIndex
				|| ContinuationStep.SelectedTargetStepIndex >= OutNextConnectorIndex)
			{
				return false;
			}
			ContinuationStep.SelectedTargetStepIndex -= ContinuationStartIndex;
		}
		if (ContinuationStep.SecondarySelectedTargetStepIndex != INDEX_NONE)
		{
			if (ContinuationStep.SecondarySelectedTargetStepIndex < ContinuationStartIndex
				|| ContinuationStep.SecondarySelectedTargetStepIndex >= OutNextConnectorIndex)
			{
				return false;
			}
			ContinuationStep.SecondarySelectedTargetStepIndex -= ContinuationStartIndex;
		}
		ContinuationEffectRef.Steps.Add(MoveTemp(ContinuationStep));
	}

	return bHasMeaningfulStep
		&& CanEffectBeginResolving(
			GameState,
			ContinuationEffectRef,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId,
			ChainEntry.TargetCardInstanceId,
			ChainEntry.SourceMaterialCountAtTrigger);
}

static bool EffectHasMatchingMaterialDestroyStep(const FTCGCardEffectRef& EffectRef)
{
for (const FTCGEffectStep& Step : EffectRef.Steps)
{
if (Step.StepType == ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount)
{
return true;
}
}

return false;
}

static bool HasValidMatchingMaterialDestroyPairForActivation(
const ATCG_GameState* GameState,
const FTCGCardEffectRef& EffectRef,
int32 ControllerPlayerIndex,
const FGuid& SourceCardInstanceId)
{
if (!GameState)
{
return false;
}

for (const FTCGEffectStep& Step : EffectRef.Steps)
{
if (Step.StepType != ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount)
{
continue;
}

FTCGEffectTargetFilter OwnFilter = Step.TargetFilter;
OwnFilter.OwnerMode = ETCGEffectTargetMode::Controller;
OwnFilter.RequiredLocation = ETCGCardLocation::Board;
OwnFilter.AllowedLocations.Reset();
OwnFilter.bRequireTopCard = true;

FTCGEffectTargetFilter OpponentFilter = Step.SecondaryTargetFilter;
OpponentFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
OpponentFilter.RequiredLocation = ETCGCardLocation::Board;
OpponentFilter.AllowedLocations.Reset();
OpponentFilter.bRequireTopCard = true;

for (const FTCGCardInstance& OwnCard : GameState->MatchCards)
{
if (!DoesTopBoardUnitMatchActivationFilter(
GameState,
OwnCard,
OwnFilter,
ControllerPlayerIndex,
SourceCardInstanceId))
{
continue;
}

const int32 OwnMaterialCount = CountMaterialsUnderUnitForActivationCheck(
GameState,
OwnCard.CardInstanceId);

for (const FTCGCardInstance& OpponentCard : GameState->MatchCards)
{
if (!DoesTopBoardUnitMatchActivationFilter(
GameState,
OpponentCard,
OpponentFilter,
ControllerPlayerIndex,
SourceCardInstanceId))
{
continue;
}

const int32 OpponentMaterialCount = CountMaterialsUnderUnitForActivationCheck(
GameState,
OpponentCard.CardInstanceId);

if (OpponentMaterialCount == OwnMaterialCount)
{
return true;
}
}
}

return false;
}

return true;
}

static bool DoesSourceCardMatchSourceFilterForEffect(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& SourceCard,
	const FTCGCardEffectRef& EffectRef,
	const FGuid& TriggerTargetCardInstanceId,
	const TArray<FGuid>* SelectedTargetCardInstanceIds = nullptr)
{
	if (!EffectRef.bUseSourceFilter)
	{
		return true;
	}

	const FTCGEffectTargetFilter& Filter = EffectRef.SourceFilter;
	const FTCGCardInstance* ActiveSourceUnit =
		FindActiveTopUnitForActivationCheck(GameState, SourceCard.CardInstanceId);
	const bool bDestroyedSourceWillMoveToGraveyard =
		(EffectRef.Trigger == ETCGEffectTrigger::OnDestroyed
			|| EffectRef.Trigger == ETCGEffectTrigger::OnDestroyedByBattle
			|| EffectRef.Trigger == ETCGEffectTrigger::OnDestroyedByEffect)
		&& SourceCard.Location == ETCGCardLocation::Board
		&& Filter.AllowsLocation(ETCGCardLocation::Graveyard);
	FTCGCardInstance SourceAtTriggerDestination = SourceCard;
	if (bDestroyedSourceWillMoveToGraveyard)
	{
		SourceAtTriggerDestination.Location = ETCGCardLocation::Graveyard;
		SourceAtTriggerDestination.ZoneId = NAME_None;
		SourceAtTriggerDestination.StackId.Invalidate();
		SourceAtTriggerDestination.StackIndex = INDEX_NONE;
	}
	// Printed identity constraints (Element, Cost, name) still belong to the
	// physical Essence. Unit-topology constraints belong to the active stack top.
	FTCGEffectTargetFilter PrintedIdentityFilter = Filter;
	if (ActiveSourceUnit
		&& ActiveSourceUnit->CardInstanceId != SourceCard.CardInstanceId)
	{
		PrintedIdentityFilter.bRequireTopCard = false;
		PrintedIdentityFilter.bRequireMaterialCount = false;
		PrintedIdentityFilter.bRequireMinimumMaterialCount = false;
	}
	const FTCGCardInstance& SourceForFilter = bDestroyedSourceWillMoveToGraveyard
		? SourceAtTriggerDestination
		: SourceCard;
	if (!DoesCardMatchActivationFilter(
		GameState,
		SourceForFilter,
		PrintedIdentityFilter,
		SourceCard.OwnerPlayerIndex,
		SourceCard.CardInstanceId))
	{
		return false;
	}
	if (ActiveSourceUnit
		&& ActiveSourceUnit->CardInstanceId != SourceCard.CardInstanceId)
	{
		const int32 ActiveMaterialCount =
			CountMaterialsUnderUnitForActivationCheck(
				GameState,
				ActiveSourceUnit->CardInstanceId);
		if ((Filter.bRequireTopCard
				&& ActiveSourceUnit->Location != ETCGCardLocation::Board)
			|| (Filter.bRequireMaterialCount
				&& ActiveMaterialCount != Filter.RequiredMaterialCount)
			|| (Filter.bRequireMinimumMaterialCount
				&& ActiveMaterialCount < Filter.MinimumMaterialCount))
		{
			return false;
		}
	}

	if (Filter.bRequireSameMaterialCountAsFirstSelectedTarget)
	{
		FGuid ReferenceTargetId = TriggerTargetCardInstanceId;
		if (SelectedTargetCardInstanceIds && SelectedTargetCardInstanceIds->Num() > 0)
		{
			ReferenceTargetId = (*SelectedTargetCardInstanceIds)[0];
		}

		if (!ReferenceTargetId.IsValid()
			|| CountMaterialsUnderUnitForActivationCheck(
				GameState,
				ActiveSourceUnit
					? ActiveSourceUnit->CardInstanceId
					: SourceCard.CardInstanceId)
				!= CountMaterialsUnderUnitForActivationCheck(GameState, ReferenceTargetId))
		{
			return false;
		}
	}

	return true;
}

static bool IsLegacyDefaultTriggerFilter(const FTCGEffectTargetFilter& Filter)
{
	return Filter.OwnerMode == ETCGEffectTargetMode::Controller
		&& Filter.RequiredLocation == ETCGCardLocation::Board
		&& Filter.AllowedLocations.IsEmpty()
		&& Filter.bRequireTopCard
		&& !Filter.bRequireElement
		&& !Filter.bRequireCardKind
		&& !Filter.bExcludeSourceCard
		&& !Filter.bRequireSameMaterialCountAsFirstSelectedTarget
		&& !Filter.bRequireSameCostAsFirstSelectedTarget
		&& !Filter.bRequireMaterialCount
		&& !Filter.bRequireMinimumMaterialCount
		&& !Filter.bRequireMinimumCost
		&& !Filter.bRequireMaximumCost
		&& !Filter.bRequireAdjacentToSourceZone
		&& !Filter.bRequirePrintedOnPlayEffect
		&& !Filter.bRequireNotBurning
		&& !Filter.bRequireCursed
		&& Filter.NameContains.IsEmpty()
		&& Filter.NameContainsAny.IsEmpty()
		&& Filter.ExcludedNameContainsAny.IsEmpty();
}

static bool DoesOpponentActivationMatchTriggerFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& ResponseSourceCard,
	const FTCGCardEffectRef& EffectRef,
	const FGuid& ActivatedSourceCardInstanceId)
{
	if (EffectRef.Trigger != ETCGEffectTrigger::OnOpponentEffectActivated
		|| IsLegacyDefaultTriggerFilter(EffectRef.TriggerFilter))
	{
		// Older Dark cards did not author an activation-source filter. Preserve
		// their established wildcard behavior while making explicit filters exact.
		return true;
	}

	const FTCGCardInstance* ActivatedSourceCard =
		GameState ? GameState->FindCardInstance(ActivatedSourceCardInstanceId) : nullptr;
	return ActivatedSourceCard
		&& DoesCardMatchActivationFilter(
			GameState,
			*ActivatedSourceCard,
			EffectRef.TriggerFilter,
			ResponseSourceCard.OwnerPlayerIndex,
			ResponseSourceCard.CardInstanceId);
}
}

bool UTCG_EffectResolver::CanBeginAndAlsoContinuation(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const int32 AndAlsoStepIndex,
	int32& OutNextConnectorIndex)
{
	return CanBeginAndAlsoContinuationInternal(
		GameState,
		ChainEntry,
		AndAlsoStepIndex,
		OutNextConnectorIndex);
}

bool UTCG_EffectResolver::DoesCardEffectMatchTrigger(const FTCGCardEffectRef& EffectRef, ETCGEffectTrigger Trigger)
{
	return Trigger != ETCGEffectTrigger::None
		&& EffectRef.Trigger == Trigger
		&& (!EffectRef.EffectId.IsNone() || EffectRef.Steps.Num() > 0);
}

bool UTCG_EffectResolver::IsOncePerDestructionEventTrigger(
	const ETCGEffectTrigger Trigger)
{
	switch (Trigger)
	{
	case ETCGEffectTrigger::OnYourUnitDestroyedByBattle:
	case ETCGEffectTrigger::OnYourUnitDestroyed:
	case ETCGEffectTrigger::OnYourUnitDestroyedByOpponentCardEffect:
	case ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard:
	case ETCGEffectTrigger::OnAnyUnitDestroyedByBattle:
	case ETCGEffectTrigger::OnAnyUnitDestroyedByBurn:
	case ETCGEffectTrigger::OnAnyUnitDestroyed:
	case ETCGEffectTrigger::OnAnyUnitDestroyedByEffect:
		return true;
	default:
		return false;
	}
}

void UTCG_EffectResolver::PrepareEventScopedChain(
	TArray<FTCGEffectChainEntry>& Chain,
	const FGuid& PreferredEventId)
{
	if (Chain.IsEmpty())
	{
		return;
	}

	TSet<FGuid> ExistingEventIds;
	for (const FTCGEffectChainEntry& Entry : Chain)
	{
		if (Entry.TriggerEventId.IsValid())
		{
			ExistingEventIds.Add(Entry.TriggerEventId);
		}
	}

	FGuid EventIdForUnscopedEntries = PreferredEventId;
	if (!EventIdForUnscopedEntries.IsValid() && ExistingEventIds.Num() == 1)
	{
		EventIdForUnscopedEntries = ExistingEventIds.Array()[0];
	}
	if (!EventIdForUnscopedEntries.IsValid())
	{
		EventIdForUnscopedEntries = FGuid::NewGuid();
	}

	TSet<FString> SeenOncePerEventEffects;
	TArray<FTCGEffectChainEntry> PreparedChain;
	PreparedChain.Reserve(Chain.Num());
	for (FTCGEffectChainEntry& Entry : Chain)
	{
		if (!Entry.TriggerEventId.IsValid())
		{
			Entry.TriggerEventId = EventIdForUnscopedEntries;
		}

		if (IsOncePerDestructionEventTrigger(Entry.Trigger))
		{
			// Destruction observers describe the event, not every member moved by
			// that event. Apply the rule even to older assets that predate the
			// authored bOncePerEvent flag.
			Entry.EffectRef.bOncePerEvent = true;
		}

		if (Entry.EffectRef.bOncePerEvent)
		{
			const FName EffectIdentity = !Entry.EffectId.IsNone()
				? Entry.EffectId
				: Entry.EffectRef.EffectId;
			const FString AuthoredIdentity = !EffectIdentity.IsNone()
				? EffectIdentity.ToString()
				: FString::Printf(
					TEXT("Trigger_%d|Name_%s"),
					static_cast<int32>(Entry.Trigger),
					*Entry.EffectRef.DisplayName.ToString());
			const FString EventEffectKey = FString::Printf(
				TEXT("%s|%s|%s"),
				*Entry.TriggerEventId.ToString(EGuidFormats::Digits),
				*Entry.SourceCardInstanceId.ToString(EGuidFormats::Digits),
				*AuthoredIdentity);
			if (SeenOncePerEventEffects.Contains(EventEffectKey))
			{
				continue;
			}
			SeenOncePerEventEffects.Add(EventEffectKey);
		}

		PreparedChain.Add(MoveTemp(Entry));
	}

	Chain = MoveTemp(PreparedChain);
	for (int32 EntryIndex = 0; EntryIndex < Chain.Num(); ++EntryIndex)
	{
		Chain[EntryIndex].ChainIndex = EntryIndex + 1;
	}
}

bool UTCG_EffectResolver::AddCardTriggerToChain(ATCG_GameState* GameState, TArray<FTCGEffectChainEntry>& Chain, const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId, ETCGEffectTrigger Trigger, FName EffectId)
{
	FTCGCardEffectRef LegacyEffectRef;
	LegacyEffectRef.Trigger = Trigger;
	LegacyEffectRef.EffectId = EffectId;
	return AddCardEffectRefToChain(GameState, Chain, SourceCardInstanceId, TargetCardInstanceId, LegacyEffectRef);
}

void UTCG_EffectResolver::ApplyDebugEffectChainEntryRequirements(ATCG_GameState* GameState, FTCGEffectChainEntry& ChainEntry)
{
	if (!GameState) return;

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);
	if (!SourceCard || !TargetCard) return;

	ChainEntry.bRequiresSourceOnBoard = true;
	ChainEntry.bRequiresTargetOnBoard = true;
	ChainEntry.bRequiresSourceInTargetStack = false;
	ChainEntry.bRequiresSourceUnderTarget = false;

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnSentToGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentFromDeckToGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentFromDeckToGraveyardByCardEffect
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentFromHandToGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentFromBoardToGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentFromBoardToGraveyardByCardEffect
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentFromMaterialToGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnMaterialOfDestroyedUnit
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnSentToGraveyardByCardEffect
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnBanished)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnYourUnitDestroyedByBattle)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		// In a tied battle the destroyer is destroyed simultaneously. The response
		// still happened because one of this player's Units was destroyed by battle.
		ChainEntry.bRequiresTargetOnBoard = false;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyedUnitByBattle)
	{
		// The destroyer can also die to simultaneous retaliation and still earned
		// this trigger before both stacks left the board.
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyed)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyedByBattle)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyedByEffect)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard)
	{
		// Explicit SourceFilter location is authoritative. Legacy watchers without
		// one keep the original top-Unit-on-board requirement.
		ChainEntry.bRequiresSourceOnBoard = !ChainEntry.EffectRef.bUseSourceFilter;
		ChainEntry.bRequiresTargetOnBoard = false;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard)
	{
		ChainEntry.bRequiresSourceOnBoard = !ChainEntry.EffectRef.bUseSourceFilter;
		ChainEntry.bRequiresTargetOnBoard = false;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByBattle
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyed
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByEffect)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnYourCardTargetedByOpponentEffect)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = true;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnCardSentToYourGraveyard)
	{
		ChainEntry.bRequiresSourceOnBoard = true;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnAnyCardPlayedFromGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnPlayedFromGraveyard
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnCardDiscardedByEffect
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnAddedToHandByCardEffect
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnEndPhase
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnOpponentEffectActivated
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnMainPhaseActivated
		|| ((ChainEntry.Trigger == ETCGEffectTrigger::OnYourUnitPlayed
				|| ChainEntry.Trigger == ETCGEffectTrigger::OnOpponentUnitPlayed)
			&& ChainEntry.EffectRef.bUseSourceFilter))
	{
		// Authored SourceFilter determines whether these global/manual effects live
		// in hand, graveyard, or on the board.
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnYourUnitDestroyed)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnAlliedFireUnitAttacked)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = true;
	}
	if (ChainEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByBurn)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnYourUnitDestroyedByOpponentCardEffect)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = true;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnOpponentDrawsByCardEffect)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect)
	{
		ChainEntry.bRequiresSourceOnBoard = false;
		ChainEntry.bRequiresTargetOnBoard = false;
	}

	if (ChainEntry.Trigger == ETCGEffectTrigger::OnYourUnitPlayed
&& IsHandAttachToPlayedUnitEffect(ChainEntry.EffectRef))
{
ChainEntry.bRequiresSourceOnBoard = false;
ChainEntry.bRequiresTargetOnBoard = true;
}
if (ChainEntry.EffectId == ResolverLegacyDebugEffect_Draw1 && SourceCard->CardInstanceId != TargetCard->CardInstanceId)
	{
		ChainEntry.bRequiresSourceInTargetStack = true;
		ChainEntry.bRequiresSourceUnderTarget = true;
	}
}

static bool DoesEffectStepTimingContractHold(const FTCGCardEffectRef& EffectRef);

bool UTCG_EffectResolver::CanActivateEffectChainEntry(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry)
{
	if (!GameState) return false;
	if (!DoesEffectStepTimingContractHold(ChainEntry.EffectRef))
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Effect: Candidate rejected Source=%s Effect=%s Reason=MalformedStepTimingContract"),
			*ChainEntry.SourceCardDefinitionId.ToString(),
			ChainEntry.EffectId.IsNone() ? TEXT("None") : *ChainEntry.EffectId.ToString());
		return false;
	}

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);

	if (!SourceCard || !TargetCard) return false;
	// Trigger effects are saved only until their next activation opportunity. If
	// the printed source has changed location since the triggering event (field,
	// graveyard, hand, banishment, or deck), the unactivated trigger is no longer
	// legal. Once activation preparation completes, resolution deliberately uses
	// CanResolveEffectChainEntry instead and the committed link survives movement.
	const bool bSourceMovedAsItsTriggerEvent =
		ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyed
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyedByBattle
		|| ChainEntry.Trigger == ETCGEffectTrigger::OnDestroyedByEffect;
	if (!bSourceMovedAsItsTriggerEvent
		&& ChainEntry.SourceLocationAtActivation != ETCGCardLocation::None
		&& SourceCard->Location != ChainEntry.SourceLocationAtActivation)
	{
		return false;
	}
	if (!DoesEffectPhaseRequirementMatch(GameState, ChainEntry.EffectRef)) return false;
	if (ChainEntry.EffectRef.MinimumControllerFieldCardsSentToGraveyardThisRound
		> GameState->GetFieldCardsSentToGraveyardThisRound(ChainEntry.ControllerPlayerIndex)
		|| ChainEntry.EffectRef.MinimumControllerFieldCardsSentToGraveyardDuringBattle
			> GameState->GetFieldCardsSentToGraveyardDuringBattle(ChainEntry.ControllerPlayerIndex))
	{
		return false;
	}
	if (!DoesSourceCardMatchSourceFilterForEffect(
		GameState,
		*SourceCard,
		ChainEntry.EffectRef,
		ChainEntry.TargetCardInstanceId,
		&ChainEntry.SelectedTargetCardInstanceIds)) return false;
	if (!CanEffectBeginResolving(
		GameState,
		ChainEntry.EffectRef,
		ChainEntry.ControllerPlayerIndex,
		ChainEntry.SourceCardInstanceId,
		ChainEntry.TargetCardInstanceId,
		ChainEntry.SourceMaterialCountAtTrigger)) return false;
	if (ChainEntry.EffectRef.bRequireSourceDestroyedByBattleThisRound
		&& !GameState->WasCardDestroyedByBattleThisRound(SourceCard->CardInstanceId)) return false;
	if (ChainEntry.bRequiresSourceOnBoard && SourceCard->Location != ETCGCardLocation::Board) return false;
	if (ChainEntry.bRequiresTargetOnBoard && TargetCard->Location != ETCGCardLocation::Board) return false;
	if (ChainEntry.bRequiresSourceInTargetStack && (!SourceCard->StackId.IsValid() || SourceCard->StackId != TargetCard->StackId)) return false;
	if (ChainEntry.bRequiresSourceUnderTarget && (SourceCard->CardInstanceId == TargetCard->CardInstanceId || SourceCard->StackIndex >= TargetCard->StackIndex)) return false;
	return true;
}

bool UTCG_EffectResolver::CanPayActivationCostForTargetDeclaration(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const int32 TargetStepIndex,
	const FGuid& CandidateTargetCardInstanceId)
{
	if (!GameState
		|| !CandidateTargetCardInstanceId.IsValid()
		|| !GameState->FindCardInstance(CandidateTargetCardInstanceId)
		|| !ChainEntry.EffectRef.Steps.IsValidIndex(TargetStepIndex))
	{
		return false;
	}

	const FTCGEffectStep& TargetStep =
		ChainEntry.EffectRef.Steps[TargetStepIndex];
	if (TargetStep.Timing != ETCGEffectStepTiming::ActivationTarget
		|| TargetStep.StepType != ETCGEffectStepType::SelectTarget)
	{
		return false;
	}

	TMap<int32, FGuid> AssignedTargetsByStep;
	for (const TPair<int32, TArray<FGuid>>& Declaration :
		ChainEntry.DeclaredTargetsByStep)
	{
		if (!Declaration.Value.IsEmpty()
			&& Declaration.Value[0].IsValid())
		{
			AssignedTargetsByStep.Add(
				Declaration.Key,
				Declaration.Value[0]);
		}
	}
	AssignedTargetsByStep.Add(
		TargetStepIndex,
		CandidateTargetCardInstanceId);

	for (int32 CostStepIndex = 0;
		CostStepIndex < ChainEntry.EffectRef.Steps.Num();
		++CostStepIndex)
	{
		const FTCGEffectStep& CostStep =
			ChainEntry.EffectRef.Steps[CostStepIndex];
		if (CostStep.Timing != ETCGEffectStepTiming::ActivationCost
			|| CostStep.TargetMode != ETCGEffectTargetMode::SelectedTarget)
		{
			continue;
		}

		const int32 BoundTargetStepIndex =
			ResolveBoundTargetSelectionStepIndex(
				ChainEntry.EffectRef,
				CostStepIndex);
		if (BoundTargetStepIndex == INDEX_NONE)
		{
			return false;
		}
		if (BoundTargetStepIndex != TargetStepIndex)
		{
			continue;
		}

		if (!CanPayAtomicActivationCostForCheck(
			GameState,
			ChainEntry.EffectRef,
			CostStepIndex,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId,
			ChainEntry.TargetCardInstanceId,
			AssignedTargetsByStep))
		{
			return false;
		}
	}

	return true;
}

static bool AreDeclaredActivationTargetsStillLegal(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry)
{
	if (!GameState)
	{
		return false;
	}

	int32 FirstDeclaredMaterialCount = INDEX_NONE;
	for (int32 StepIndex = 0;
		StepIndex < ChainEntry.EffectRef.Steps.Num();
		++StepIndex)
	{
		const FTCGEffectStep& Step = ChainEntry.EffectRef.Steps[StepIndex];
		if (Step.Timing != ETCGEffectStepTiming::ActivationTarget)
		{
			continue;
		}

		const TArray<FGuid>* DeclaredIds =
			ChainEntry.DeclaredTargetsByStep.Find(StepIndex);
		if (!DeclaredIds || DeclaredIds->IsEmpty())
		{
			return false;
		}

		const TArray<int32>* DeclaredMaterialCounts =
			ChainEntry.DeclaredTargetMaterialCountsByStep.Find(StepIndex);
		for (int32 DeclaredIndex = 0;
			DeclaredIndex < DeclaredIds->Num();
			++DeclaredIndex)
		{
			const FGuid& DeclaredId = (*DeclaredIds)[DeclaredIndex];
			const FTCGCardInstance* DeclaredCard =
				GameState->FindCardInstance(DeclaredId);
			if (Step.bRevalidateTargetAtResolution
				&& (!DeclaredCard
				|| !DoesCardMatchActivationFilter(
					GameState,
					*DeclaredCard,
					Step.TargetFilter,
					ChainEntry.ControllerPlayerIndex,
					ChainEntry.SourceCardInstanceId)))
			{
				return false;
			}

			const int32 SnapshotMaterialCount =
				DeclaredMaterialCounts
				&& DeclaredMaterialCounts->IsValidIndex(DeclaredIndex)
					? (*DeclaredMaterialCounts)[DeclaredIndex]
					: 0;
			const int32 DeclaredMaterialCount =
				Step.bRevalidateTargetAtResolution
				&& DeclaredCard
				&& DeclaredCard->Location == ETCGCardLocation::Board
					? CountMaterialsUnderUnitForActivationCheck(
						GameState,
						DeclaredCard->CardInstanceId)
					: SnapshotMaterialCount;
			if (FirstDeclaredMaterialCount == INDEX_NONE)
			{
				FirstDeclaredMaterialCount = DeclaredMaterialCount;
			}
			else if (Step.TargetFilter.bRequireSameMaterialCountAsFirstSelectedTarget
				&& DeclaredMaterialCount != FirstDeclaredMaterialCount)
			{
				return false;
			}
		}
	}

	return true;
}

static bool IsSupportedAtomicActivationCostStepType(
	const ETCGEffectStepType StepType)
{
	switch (StepType)
	{
	case ETCGEffectStepType::SpendAether:
	case ETCGEffectStepType::DiscardCards:
	case ETCGEffectStepType::DiscardRandomCards:
	case ETCGEffectStepType::DiscardSource:
	case ETCGEffectStepType::DetachMaterials:
	case ETCGEffectStepType::DetachFilteredMaterials:
	case ETCGEffectStepType::DetachAllMaterials:
	case ETCGEffectStepType::MoveBottomOverlayToGraveyard:
	case ETCGEffectStepType::RemoveMaterialFromTargetUnit:
	case ETCGEffectStepType::BanishSource:
	case ETCGEffectStepType::BanishSourceAndSelectedTargets:
	case ETCGEffectStepType::SendUnitToGraveyard:
		return true;
	default:
		return false;
	}
}

/**
 * Activation metadata is authored in data assets, so reject malformed timing
 * layouts before they can mutate the match. Requirements are pure predicates,
 * targets only lock identities, costs pay resources, and every actual outcome
 * belongs to resolution. Keeping the stages ordered also makes the printed
 * "requirement, target/cost: effect" grammar match the runtime contract.
 */
static bool DoesEffectStepTimingContractHold(const FTCGCardEffectRef& EffectRef)
{
	TArray<int32> ActivationTargetStepIndices;
	TArray<int32> AllTargetStepIndices;
	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.StepType != ETCGEffectStepType::SelectTarget)
		{
			continue;
		}

		AllTargetStepIndices.Add(StepIndex);
		if (Step.Timing == ETCGEffectStepTiming::ActivationTarget)
		{
			ActivationTargetStepIndices.Add(StepIndex);
		}
	}

	auto IsEarlierTargetInSameBranch =
		[&EffectRef, &AllTargetStepIndices](
			const int32 TargetStepIndex,
			const int32 ConsumerStepIndex)
	{
		if (TargetStepIndex == INDEX_NONE
			|| TargetStepIndex >= ConsumerStepIndex
			|| !AllTargetStepIndices.Contains(TargetStepIndex))
		{
			return false;
		}

		for (int32 StepIndex = TargetStepIndex + 1;
			StepIndex < ConsumerStepIndex;
			++StepIndex)
		{
			if (EffectRef.Steps[StepIndex].StepType
				== ETCGEffectStepType::AndAlso)
			{
				return false;
			}
		}
		return true;
	};

	bool bSawActivationTarget = false;
	bool bSawActivationCost = false;
	bool bSawResolutionAction = false;
	int32 ActivationCostStepCount = 0;

	for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
	{
		const FTCGEffectStep& Step = EffectRef.Steps[StepIndex];
		if (Step.StepType == ETCGEffectStepType::None
			|| Step.StepType == ETCGEffectStepType::Then)
		{
			continue;
		}
		if (Step.StepType == ETCGEffectStepType::AndAlso)
		{
			// A continuation boundary belongs to resolution and must follow a real
			// opening action. This also prevents a branch from smuggling activation
			// targets or costs after resolution has begun.
			if (Step.Timing != ETCGEffectStepTiming::Resolution
				|| !bSawResolutionAction)
			{
				return false;
			}
			continue;
		}

		const bool bConsumesSelectedTarget =
			Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
			&& Step.StepType != ETCGEffectStepType::SelectTarget;
		if (Step.SelectedTargetStepIndex != INDEX_NONE)
		{
			if (!bConsumesSelectedTarget
				|| !IsEarlierTargetInSameBranch(
					Step.SelectedTargetStepIndex,
					StepIndex))
			{
				return false;
			}
		}
		else if (bConsumesSelectedTarget)
		{
			int32 SameBranchTargetCount = 0;
			for (const int32 TargetStepIndex : AllTargetStepIndices)
			{
				SameBranchTargetCount += IsEarlierTargetInSameBranch(
					TargetStepIndex,
					StepIndex) ? 1 : 0;
			}
			if (SameBranchTargetCount > 1
				|| (SameBranchTargetCount == 0
					&& ActivationTargetStepIndices.Num() > 1))
			{
				// SecondaryTargetCardInstanceId is only a legacy last-selection
				// cache. It cannot identify which of several declarations this
				// action consumes, so ambiguous links never enter the chain.
				return false;
			}
		}

		const bool bConsumesTwoSelectedTargets =
			Step.StepType
				== ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial
			|| Step.StepType
				== ETCGEffectStepType::PlaySelectedCardOnSelectedUnit;
		if (bConsumesTwoSelectedTargets)
		{
			if (!bConsumesSelectedTarget
				|| Step.SelectedTargetStepIndex == INDEX_NONE
				|| Step.SecondarySelectedTargetStepIndex == INDEX_NONE
				|| Step.SelectedTargetStepIndex
					== Step.SecondarySelectedTargetStepIndex
				|| !IsEarlierTargetInSameBranch(
					Step.SecondarySelectedTargetStepIndex,
					StepIndex))
			{
				return false;
			}
		}
		else if (Step.SecondarySelectedTargetStepIndex != INDEX_NONE)
		{
			return false;
		}

		switch (Step.Timing)
		{
		case ETCGEffectStepTiming::ActivationRequirement:
			if (bSawActivationTarget || bSawActivationCost || bSawResolutionAction
				|| (Step.StepType != ETCGEffectStepType::CheckControllerControlsNoUnits
					&& Step.StepType != ETCGEffectStepType::CheckSourceMaterialCountAtTrigger
					&& Step.StepType != ETCGEffectStepType::SpendAether))
			{
				return false;
			}
			break;

		case ETCGEffectStepTiming::ActivationTarget:
			if (bSawActivationCost || bSawResolutionAction
				|| Step.StepType != ETCGEffectStepType::SelectTarget)
			{
				return false;
			}
			bSawActivationTarget = true;
			break;

		case ETCGEffectStepTiming::ActivationCost:
			if (bSawResolutionAction
				|| ++ActivationCostStepCount > 1
				|| !IsSupportedAtomicActivationCostStepType(Step.StepType))
			{
				return false;
			}
			bSawActivationCost = true;
			break;

		case ETCGEffectStepTiming::Resolution:
			bSawResolutionAction = true;
			break;

		default:
			return false;
		}
	}

	return true;
}

bool UTCG_EffectResolver::CanResolveEffectChainEntry(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry)
{
	if (!GameState || !ChainEntry.bActivationPreparationProcessed)
	{
		return false;
	}

	const FTCGCardInstance* SourceCard =
		GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
	const FTCGCardInstance* TargetCard =
		GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);
	if (!SourceCard || !TargetCard)
	{
		return false;
	}

	// Activation requirements and paid costs are deliberately not checked here.
	// A committed link keeps its paid costs. Formal targets, however, are locked
	// identities and must still satisfy their declared contract when this link
	// begins resolving; otherwise the entire link fizzles without retargeting.
	if (!AreDeclaredActivationTargetsStillLegal(GameState, ChainEntry))
	{
		return false;
	}

	// The remaining source/trigger/stack flags describe activation legality. Once
	// the link is committed, moving its source or changing that triggering state
	// does not undo the activation. Individual resolution actions still validate
	// the state they actually need when they execute.
	return true;
}

bool UTCG_EffectResolver::AddCardEffectRefToChain(ATCG_GameState* GameState, TArray<FTCGEffectChainEntry>& Chain, const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId, const FTCGCardEffectRef& EffectRef)
{
	if (!GameState) return false;

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	if (!SourceCard || EffectRef.Trigger == ETCGEffectTrigger::None) return false;
	if (!DoesEffectPhaseRequirementMatch(GameState, EffectRef)) return false;
	if (EffectRef.MinimumControllerFieldCardsSentToGraveyardThisRound
		> GameState->GetFieldCardsSentToGraveyardThisRound(SourceCard->OwnerPlayerIndex)
		|| EffectRef.MinimumControllerFieldCardsSentToGraveyardDuringBattle
			> GameState->GetFieldCardsSentToGraveyardDuringBattle(SourceCard->OwnerPlayerIndex))
	{
		return false;
	}

	FTCGCardEffectRef ResolvedEffectRef = EffectRef;
	const bool bConvertedLegacyEffect = ConvertEffectResolverLegacyDebugEffectToSteps(ResolvedEffectRef);
	if (ResolvedEffectRef.Steps.Num() <= 0) return false;
	if (IsOncePerDestructionEventTrigger(ResolvedEffectRef.Trigger))
	{
		ResolvedEffectRef.bOncePerEvent = true;
	}
	// Activation-cost steps currently mutate while the link is prepared. Until
	// cost preparation is transactional, the timing contract permits exactly one
	// atomic cost step so a later failure can never leave an earlier cost paid.
	if (!DoesEffectStepTimingContractHold(ResolvedEffectRef))
	{
		if (bLogEffectResolverChainHelpers)
		{
			UE_LOG(LogTemp, Error,
				TEXT("TCG Effect: Chain skip Source=%s Reason=InvalidTimingContract"),
				*SourceCard->CardDefinitionId.ToString());
		}
		return false;
	}
	if (ResolvedEffectRef.bOncePerEvent)
	{
		const bool bAlreadyAddedForEvent = Chain.ContainsByPredicate(
			[&ResolvedEffectRef, &SourceCardInstanceId](const FTCGEffectChainEntry& ExistingEntry)
			{
				if (ExistingEntry.SourceCardInstanceId != SourceCardInstanceId
					|| !ExistingEntry.EffectRef.bOncePerEvent)
				{
					return false;
				}

				if (!ResolvedEffectRef.EffectId.IsNone()
					&& !ExistingEntry.EffectRef.EffectId.IsNone())
				{
					return ExistingEntry.EffectRef.EffectId == ResolvedEffectRef.EffectId;
				}

				return ExistingEntry.EffectRef.Trigger == ResolvedEffectRef.Trigger
					&& ExistingEntry.EffectRef.DisplayName.EqualTo(ResolvedEffectRef.DisplayName);
			});
		if (bAlreadyAddedForEvent)
		{
			if (bLogEffectResolverChainHelpers)
			{
				UE_LOG(LogTemp, Verbose,
					TEXT("TCG Effect: Chain skip Source=%s Reason=OncePerEventAlreadyAdded"),
					*SourceCard->CardDefinitionId.ToString());
			}
			return false;
		}
	}
	if (!DoesSourceCardMatchSourceFilterForEffect(
		GameState,
		*SourceCard,
		ResolvedEffectRef,
		TargetCardInstanceId)) return false;
	if (!DoesOpponentActivationMatchTriggerFilter(
		GameState,
		*SourceCard,
		ResolvedEffectRef,
		TargetCardInstanceId)) return false;
	// An inherited effect keeps the physical Essence card as its source identity,
	// while material-based "this Unit" values belong to the active stack top.
	const FGuid SourceUnitContextId =
		ResolveActiveUnitCardIdForActivationCheck(GameState, SourceCardInstanceId);
	const int32 SourceUnitMaterialCountAtActivation =
		GameState->GetCardsUnderneathCount(SourceUnitContextId);
	if (!CanEffectBeginResolving(
		GameState,
		ResolvedEffectRef,
		SourceCard->OwnerPlayerIndex,
		SourceCardInstanceId,
		TargetCardInstanceId,
		SourceUnitMaterialCountAtActivation))
	{
		if (bLogEffectResolverChainHelpers)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Chain skip Source=%s Reason=OpeningRequirementUnavailable"),
				*SourceCard->CardDefinitionId.ToString());
		}
		return false;
	}

	if (EffectHasMatchingMaterialDestroyStep(ResolvedEffectRef)
		&& !HasValidMatchingMaterialDestroyPairForActivation(
			GameState,
			ResolvedEffectRef,
			SourceCard->OwnerPlayerIndex,
			SourceCardInstanceId))
	{
		if (bLogEffectResolverChainHelpers)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Chain skip Source=%s Reason=NoValidMatchingMaterialDestroyPair"),
				*SourceCard->CardDefinitionId.ToString());
		}

		return false;
	}

	if (ResolvedEffectRef.Trigger == ETCGEffectTrigger::OnPlay
		&& ResolvedEffectRef.TriggerFilter.bRequireTopCard
		&& SourceCard->Location == ETCGCardLocation::Board)
	{
		const FTCGCardInstance* CurrentTopCard = GameState->FindTopCardInStack(SourceCard->StackId);
		if (!CurrentTopCard || CurrentTopCard->CardInstanceId != SourceCard->CardInstanceId)
		{
			if (bLogEffectResolverChainHelpers)
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG Effect: Chain skip Source=%s Trigger=OnPlay Reason=OnPlaySourceNotTopCard"),
					*SourceCard->CardDefinitionId.ToString());
			}

			return false;
		}
	}

	FTCGEffectChainEntry NewEntry;
	NewEntry.ChainIndex = Chain.Num() + 1;
	NewEntry.ActivationId = FGuid::NewGuid();
	NewEntry.SourceCardInstanceId = SourceCardInstanceId;
	NewEntry.SourceLocationAtActivation = SourceCard->Location;
	NewEntry.SourceZoneIdAtActivation = SourceCard->ZoneId;
	NewEntry.TargetCardInstanceId = TargetCardInstanceId;
	if (const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId))
	{
		NewEntry.TargetZoneIdAtActivation = TargetCard->ZoneId;
	}
	NewEntry.SourceCardDefinitionId = SourceCard->CardDefinitionId;
	NewEntry.Trigger = ResolvedEffectRef.Trigger;
	NewEntry.EffectId = ResolvedEffectRef.EffectId;
	NewEntry.EffectRef = ResolvedEffectRef;
	NewEntry.ControllerPlayerIndex = SourceCard->OwnerPlayerIndex;
	NewEntry.SourceMaterialCountAtTrigger =
		SourceUnitMaterialCountAtActivation;
	ApplyDebugEffectChainEntryRequirements(GameState, NewEntry);
	if (NewEntry.Trigger == ETCGEffectTrigger::OnDestroyed)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnDestroyedByBattle)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnDestroyedByEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnSentFromBoardToGraveyardByCardEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard)
	{
		NewEntry.bRequiresSourceOnBoard = !NewEntry.EffectRef.bUseSourceFilter;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard)
	{
		NewEntry.bRequiresSourceOnBoard = !NewEntry.EffectRef.bUseSourceFilter;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect
		|| NewEntry.Trigger == ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard
		|| NewEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByBattle
		|| NewEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyed
		|| NewEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnYourCardTargetedByOpponentEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = true;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnCardSentToYourGraveyard)
	{
		NewEntry.bRequiresSourceOnBoard = true;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnAnyCardPlayedFromGraveyard
		|| NewEntry.Trigger == ETCGEffectTrigger::OnPlayedFromGraveyard
		|| NewEntry.Trigger == ETCGEffectTrigger::OnCardDiscardedByEffect
		|| NewEntry.Trigger == ETCGEffectTrigger::OnAddedToHandByCardEffect
		|| NewEntry.Trigger == ETCGEffectTrigger::OnEndPhase
		|| NewEntry.Trigger == ETCGEffectTrigger::OnOpponentEffectActivated
		|| NewEntry.Trigger == ETCGEffectTrigger::OnMainPhaseActivated
		|| ((NewEntry.Trigger == ETCGEffectTrigger::OnYourUnitPlayed
				|| NewEntry.Trigger == ETCGEffectTrigger::OnOpponentUnitPlayed)
			&& NewEntry.EffectRef.bUseSourceFilter))
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnYourUnitDestroyedByBattle)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnDestroyedUnitByBattle)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnYourUnitDestroyed)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnAlliedFireUnitAttacked)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = true;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByBurn)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}

	if (NewEntry.Trigger == ETCGEffectTrigger::OnYourUnitDestroyedByOpponentCardEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = true;
	}

	if (NewEntry.Trigger == ETCGEffectTrigger::OnOpponentDrawsByCardEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}

	if (NewEntry.Trigger == ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect)
	{
		NewEntry.bRequiresSourceOnBoard = false;
		NewEntry.bRequiresTargetOnBoard = false;
	}
	if (NewEntry.Trigger == ETCGEffectTrigger::OnYourUnitPlayed
&& IsHandAttachToPlayedUnitEffect(NewEntry.EffectRef))
{
NewEntry.bRequiresSourceOnBoard = false;
NewEntry.bRequiresTargetOnBoard = true;
}
Chain.Add(NewEntry);

	if (bLogEffectResolverChainHelpers)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Chain add %d Source=%s EffectId=%s Steps=%d Optional=%s ConvertedLegacy=%s"), NewEntry.ChainIndex, *NewEntry.SourceCardDefinitionId.ToString(), NewEntry.EffectId.IsNone() ? TEXT("None") : *NewEntry.EffectId.ToString(), NewEntry.EffectRef.Steps.Num(), NewEntry.EffectRef.bOptional ? TEXT("true") : TEXT("false"), bConvertedLegacyEffect ? TEXT("true") : TEXT("false"));
	}
	return true;
}

