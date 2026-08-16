#include "GameState/TCG_GameState.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_PresentationConstants.h"

#include "Engine/World.h"
#include "PlayerController/TCG_PlayerController.h"

namespace
{
bool DoesEventScopeMatch(
	ETCGGlobalDeckEventScope Scope,
	int32 SourceControllerPlayerIndex,
	int32 EventOwnerPlayerIndex)
{
	if (Scope == ETCGGlobalDeckEventScope::Controller)
	{
		return SourceControllerPlayerIndex == EventOwnerPlayerIndex;
	}
	if (Scope == ETCGGlobalDeckEventScope::Opponent)
	{
		return SourceControllerPlayerIndex != EventOwnerPlayerIndex;
	}
	return true;
}

FString MakeManualEffectUsageKey(const FGuid& SourceCardInstanceId, int32 EffectIndex)
{
	return FString::Printf(TEXT("%s|%d"), *SourceCardInstanceId.ToString(), EffectIndex);
}

bool IsLegacyDefaultGlobalTriggerFilter(const FTCGEffectTargetFilter& Filter)
{
	return Filter.OwnerMode == ETCGEffectTargetMode::Controller
		&& Filter.RequiredLocation == ETCGCardLocation::Board
		&& Filter.bRequireTopCard
		&& !Filter.bRequireElement
		&& !Filter.bRequireCardKind
		&& !Filter.bExcludeSourceCard
		&& !Filter.bRequireSameMaterialCountAsFirstSelectedTarget
		&& !Filter.bRequireMaterialCount
		&& !Filter.bRequireMinimumMaterialCount
		&& !Filter.bRequireMinimumCost
		&& !Filter.bRequireMaximumCost
		&& !Filter.bRequireAdjacentToSourceZone
		&& !Filter.bRequirePrintedOnPlayEffect
		&& !Filter.bRequireNotBurning
		&& !Filter.bRequireCursed
		&& Filter.NameContains.IsEmpty()
		&& Filter.NameContainsAny.Num() == 0
		&& Filter.ExcludedNameContainsAny.Num() == 0;
}

void MarkSimultaneousEventChain(TArray<FTCGEffectChainEntry>& Chain)
{
	if (Chain.Num() <= 1)
	{
		return;
	}
	for (int32 EntryIndex = 0; EntryIndex < Chain.Num(); ++EntryIndex)
	{
		FTCGEffectChainEntry& Entry = Chain[EntryIndex];
		Entry.ChainIndex = EntryIndex + 1;
		Entry.bIsSimultaneousTriggerBatchEntry = true;
		Entry.bSimultaneousTriggerBatchFinalized = false;
	}
}

bool HasValidImmediateDiscardPassiveContract(
	const FTCGCardEffectRef& EffectRef)
{
	if (!EffectRef.bResolveImmediatelyAsPassive
		|| EffectRef.bOptional
		|| EffectRef.bOncePerTurn
		|| EffectRef.Trigger != ETCGEffectTrigger::OnCardDiscardedByEffect
		|| EffectRef.Steps.Num() != 1)
	{
		return false;
	}

	const FTCGEffectStep& Step = EffectRef.Steps[0];
	return Step.Timing == ETCGEffectStepTiming::Resolution
		&& (Step.StepType == ETCGEffectStepType::ModifyAttack
			|| Step.StepType == ETCGEffectStepType::ModifyDefense)
		&& Step.TargetMode == ETCGEffectTargetMode::SourceCard
		&& Step.ValueMode == ETCGEffectValueMode::Fixed
		&& Step.SelectionMode == ETCGEffectSelectionMode::Automatic;
}

/**
 * Resolves a discard watcher as a silent stat passive. Returning true consumes
 * every immediate-passive declaration, including malformed authoring that must
 * never fall back to an answerable chain link.
 */
bool TryResolveImmediateDiscardPassive(
	ATCG_GameState* GameState,
	const FTCGCardInstance& SourceCard,
	const FGuid& DiscardedCardInstanceId,
	const FTCGCardEffectRef& EffectRef)
{
	if (!EffectRef.bResolveImmediatelyAsPassive)
	{
		return false;
	}

	if (!HasValidImmediateDiscardPassiveContract(EffectRef))
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Passive: Rejected malformed immediate discard passive Source=%s Effect=%s"),
			*SourceCard.CardDefinitionId.ToString(),
			EffectRef.EffectId.IsNone()
				? TEXT("None")
				: *EffectRef.EffectId.ToString());
		return true;
	}

	TArray<FTCGEffectChainEntry> PassiveEntries;
	if (!GameState->AddCardEffectRefToChain(
		PassiveEntries,
		SourceCard.CardInstanceId,
		DiscardedCardInstanceId,
		EffectRef))
	{
		return true;
	}

	if (PassiveEntries.Num() != 1
		|| !GameState->ResolveModularEffectChainEntry(PassiveEntries[0]))
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Passive: Immediate discard passive failed Source=%s Effect=%s"),
			*SourceCard.CardDefinitionId.ToString(),
			EffectRef.EffectId.IsNone()
				? TEXT("None")
				: *EffectRef.EffectId.ToString());
		return true;
	}

	GameState->ForceNetUpdate();
	return true;
}
}

ETCGCardElement ATCG_GameState::GetDeckElementForPlayer(int32 PlayerIndex) const
{
	// The legacy prototype switch deliberately mirrors the same Water element
	// for both players. Keeping this as a rule switch also overrides stale serialized
	// Blueprint defaults left over from the earlier Water-vs-Dark test setup.
	if (bUseSharedWaterPrototypeDecks)
	{
		return ETCGCardElement::Water;
	}
	return PlayerIndex == 1 ? Player1DeckElement : Player0DeckElement;
}

void ATCG_GameState::MarkCardDestroyedByBattle(const FGuid& CardInstanceId)
{
	if (CardInstanceId.IsValid())
	{
		CardsDestroyedByBattleThisRound.Add(CardInstanceId);
	}
}

bool ATCG_GameState::WasCardDestroyedByBattleThisRound(const FGuid& CardInstanceId) const
{
	return CardInstanceId.IsValid() && CardsDestroyedByBattleThisRound.Contains(CardInstanceId);
}

int32 ATCG_GameState::BuildGlobalEventChain(
	ETCGEffectTrigger Trigger,
	const FGuid& EventCardInstanceId,
	TArray<FTCGEffectChainEntry>& OutChain,
	const TSet<FGuid>* ExcludedWitnessSourceIds)
{
	OutChain.Reset();
	const FTCGCardInstance* EventCard = FindCardInstance(EventCardInstanceId);
	if (!EventCard)
	{
		return 0;
	}

	TArray<FGuid> SourceSnapshot;
	SourceSnapshot.Reserve(MatchCards.Num());
	for (const FTCGCardInstance& Card : MatchCards)
	{
		SourceSnapshot.Add(Card.CardInstanceId);
	}

	for (const FGuid& SourceCardInstanceId : SourceSnapshot)
	{
		const FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
		if (!SourceCard)
		{
			continue;
		}
		const bool bRequiresPreExistingWitness =
			Trigger == ETCGEffectTrigger::OnAnyCardPlayedFromGraveyard
			|| Trigger == ETCGEffectTrigger::OnCardDiscardedByEffect;
		if (bRequiresPreExistingWitness
			&& (SourceCardInstanceId == EventCardInstanceId
				|| (ExcludedWitnessSourceIds
					&& ExcludedWitnessSourceIds->Contains(SourceCardInstanceId))))
		{
			// Global "a card" events never let the event card become its own
			// watcher. A simultaneous event also excludes every other card that
			// entered the source zone in that batch. Explicit self behavior uses
			// OnPlayedFromGraveyard or a direct movement trigger such as
			// OnSentFromHandToGraveyard.
			continue;
		}
		if (Trigger == ETCGEffectTrigger::OnPlayedFromGraveyard
			&& SourceCardInstanceId != EventCardInstanceId)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GetPrintedEffectRefsForCard(*SourceCard, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (!DoesCardEffectMatchTrigger(EffectRef, Trigger)
				|| !DoesEventScopeMatch(
					EffectRef.GlobalDeckEventScope,
					SourceCard->OwnerPlayerIndex,
					EventCard->OwnerPlayerIndex))
			{
				continue;
			}
			if (!IsLegacyDefaultGlobalTriggerFilter(EffectRef.TriggerFilter)
				&& !IsCardEligibleForEffectTarget(
					*EventCard,
					EffectRef.TriggerFilter,
					SourceCard->OwnerPlayerIndex,
					SourceCardInstanceId))
			{
				continue;
			}
			if (Trigger == ETCGEffectTrigger::OnCardDiscardedByEffect
				&& TryResolveImmediateDiscardPassive(
					this,
					*SourceCard,
					EventCardInstanceId,
					EffectRef))
			{
				continue;
			}

			AddCardEffectRefToChain(
				OutChain,
				SourceCardInstanceId,
				EventCardInstanceId,
				EffectRef);
		}
	}

	MarkSimultaneousEventChain(OutChain);
	return OutChain.Num();
}

void ATCG_GameState::HandleCardPlayedFromGraveyard(const FGuid& PlayedCardInstanceId)
{
	TArray<FTCGEffectChainEntry> EventChain;
	AppendCardPlayedFromGraveyardTriggersToEventChain(
		PlayedCardInstanceId,
		EventChain);
	ResolveEffectChain(EventChain);
}

void ATCG_GameState::QueueEffectChainAfterCurrentResolution(
	const TArray<FTCGEffectChainEntry>& Chain)
{
	TArray<FTCGEffectChainEntry> EventScopedChain = Chain;
	UTCG_EffectResolver::PrepareEventScopedChain(
		EventScopedChain,
		GetTriggerEventIdForChainConstruction());
	if (EventScopedChain.IsEmpty())
	{
		return;
	}
	if (EffectChainResolutionDepth <= 0 && !bHasSuspendedEffectResolution)
	{
		ResolveEffectChain(EventScopedChain);
		return;
	}
	DeferredEffectChains.Add(MoveTemp(EventScopedChain));
}

void ATCG_GameState::QueueCardPlayedFromGraveyardTriggers(
	const FGuid& PlayedCardInstanceId)
{
	TArray<FTCGEffectChainEntry> EventChain;
	AppendCardPlayedFromGraveyardTriggersToEventChain(
		PlayedCardInstanceId,
		EventChain);
	QueueEffectChainAfterCurrentResolution(EventChain);
}

int32 ATCG_GameState::AppendCardPlayedFromGraveyardTriggersToEventChain(
	const FGuid& PlayedCardInstanceId,
	TArray<FTCGEffectChainEntry>& InOutChain)
{
	TArray<FTCGEffectChainEntry> TriggerChain;
	BuildGlobalEventChain(
		ETCGEffectTrigger::OnAnyCardPlayedFromGraveyard,
		PlayedCardInstanceId,
		TriggerChain);
	InOutChain.Append(MoveTemp(TriggerChain));

	BuildGlobalEventChain(
		ETCGEffectTrigger::OnPlayedFromGraveyard,
		PlayedCardInstanceId,
		TriggerChain);
	InOutChain.Append(MoveTemp(TriggerChain));
	MarkSimultaneousEventChain(InOutChain);
	return InOutChain.Num();
}

void ATCG_GameState::HandleCardDiscardedByEffect(const FGuid& DiscardedCardInstanceId)
{
	TArray<FGuid> DiscardedCardInstanceIds;
	DiscardedCardInstanceIds.Add(DiscardedCardInstanceId);
	HandleCardsDiscardedByEffect(DiscardedCardInstanceIds);
}

void ATCG_GameState::HandleCardsDiscardedByEffect(
	const TArray<FGuid>& DiscardedCardInstanceIds)
{
	TSet<FGuid> ExcludedWitnessSourceIds;
	ExcludedWitnessSourceIds.Append(DiscardedCardInstanceIds);

	TArray<FTCGEffectChainEntry> Chain;
	for (const FGuid& DiscardedCardInstanceId : DiscardedCardInstanceIds)
	{
		TArray<FTCGEffectChainEntry> EventChain;
		BuildGlobalEventChain(
			ETCGEffectTrigger::OnCardDiscardedByEffect,
			DiscardedCardInstanceId,
			EventChain,
			&ExcludedWitnessSourceIds);
		Chain.Append(MoveTemp(EventChain));
	}
	MarkSimultaneousEventChain(Chain);
	// A discard is commonly a cost inside another resolving chain. Queue its
	// reactions behind that chain so a second player choice cannot overwrite the
	// first chain's suspension state. Outside a chain this resolves immediately.
	QueueEffectChainAfterCurrentResolution(Chain);
}

void ATCG_GameState::ResolveEndPhaseEffects()
{
	TArray<FTCGEffectChainEntry> Chain;
	TArray<FGuid> SourceSnapshot;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		SourceSnapshot.Add(Card.CardInstanceId);
	}

	for (const FGuid& SourceCardInstanceId : SourceSnapshot)
	{
		const FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
		if (!SourceCard)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GetPrintedEffectRefsForCard(*SourceCard, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnEndPhase))
			{
				AddCardEffectRefToChain(
					Chain,
					SourceCardInstanceId,
					SourceCardInstanceId,
					EffectRef);
			}
		}
	}

	MarkSimultaneousEventChain(Chain);
	ResolveEffectChain(Chain);
}

void ATCG_GameState::ResolveControllerTurnEndEffects(
	const int32 EndingPlayerIndex)
{
	if (!HasAuthority()
		|| !IsValidPlayerIndex(EndingPlayerIndex)
		|| LastResolvedControllerTurnEndActionTurnSerial == ActionTurnSerial)
	{
		return;
	}

	// Set the guard before resolving: a target/optional choice resumes the same
	// placement transition and must never rebuild this trigger window.
	LastResolvedControllerTurnEndActionTurnSerial = ActionTurnSerial;
	TArray<FTCGEffectChainEntry> Chain;
	TArray<FGuid> ActiveSourceSnapshot;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != EndingPlayerIndex
			|| Card.Location != ETCGCardLocation::Board
			|| !Card.StackId.IsValid())
		{
			continue;
		}
		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		if (TopCard && TopCard->CardInstanceId == Card.CardInstanceId)
		{
			ActiveSourceSnapshot.Add(Card.CardInstanceId);
		}
	}

	for (const FGuid& SourceCardInstanceId : ActiveSourceSnapshot)
	{
		const FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
		if (!SourceCard
			|| SourceCard->Location != ETCGCardLocation::Board
			|| SourceCard->OwnerPlayerIndex != EndingPlayerIndex)
		{
			continue;
		}

		TArray<FGuid> EffectSourceIds;
		TArray<FTCGCardEffectRef> EffectRefs;
		GetInheritedEffectRefsForUnit(
			SourceCardInstanceId,
			EffectSourceIds,
			EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (!DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnControllerTurnEnd)
				|| (EffectRef.bRequireUnitDestroyedThisActionTurn
					&& LastUnitDestroyedActionTurnSerial != ActionTurnSerial))
			{
				continue;
			}

			AddCardEffectRefToChain(
				Chain,
				SourceCardInstanceId,
				SourceCardInstanceId,
				EffectRef);
		}
	}

	MarkSimultaneousEventChain(Chain);
	ResolveEffectChain(Chain);
}

bool ATCG_GameState::ActivateMainPhaseCardEffect(
	int32 PlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!HasAuthority()
		|| !IsValidPlayerIndex(PlayerIndex)
		|| !CanPlayerActInCurrentPhase(PlayerIndex))
	{
		return false;
	}

	const FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
	if (!SourceCard
		|| SourceCard->OwnerPlayerIndex != PlayerIndex
		|| SourceCard->Location != ETCGCardLocation::Board)
	{
		return false;
	}

	const FTCGCardInstance* TopCard = FindTopCardInStack(SourceCard->StackId);
	if (!TopCard || TopCard->CardInstanceId != SourceCardInstanceId)
	{
		return false;
	}

	TArray<FTCGEffectChainEntry> Chain;
	TArray<FTCGCardInstance> StackCards;
	GetCardsInStack(SourceCard->StackId, StackCards);
	for (const FTCGCardInstance& EffectSourceCard : StackCards)
	{
		if (EffectSourceCard.StackIndex > TopCard->StackIndex)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GetPrintedEffectRefsForCard(EffectSourceCard, EffectRefs);
		for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
		{
			FTCGCardEffectRef EffectRef = EffectRefs[EffectIndex];
			if (!DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnMainPhaseActivated))
			{
				continue;
			}

			const FString UsageKey = MakeManualEffectUsageKey(
				EffectSourceCard.CardInstanceId,
				EffectIndex);
			if (EffectRef.bOncePerTurn
				&& ManualEffectLastActivatedTurn.FindRef(UsageKey) == TurnNumber)
			{
				continue;
			}

			const bool bInheritedFromEssence =
				EffectSourceCard.CardInstanceId != SourceCardInstanceId;
			if (bInheritedFromEssence)
			{
				// The trigger belongs to the complete active Unit even though its printed
				// source identity remains the physical Essence card. Explicit SourceFilter
				// requirements are still authoritative and are not weakened here.
				EffectRef.TriggerFilter.bRequireTopCard = false;
			}

			if (AddCardEffectRefToChain(
				Chain,
				EffectSourceCard.CardInstanceId,
				SourceCardInstanceId,
				EffectRef))
			{
				FTCGEffectChainEntry& Entry = Chain.Last();
				Entry.ManualEffectUsageKey = UsageKey;
				if (bInheritedFromEssence)
				{
					Entry.bRequiresSourceInTargetStack = true;
					Entry.bRequiresSourceUnderTarget = true;
				}
			}
		}
	}

	if (Chain.Num() <= 0)
	{
		return false;
	}

	const bool bResolved = ResolveEffectChain(Chain) || HasAnyPendingEffectChoice();
	if (bResolved && !HasAnyPendingEffectChoice())
	{
		// Manual effects can move or destroy Units, so refresh attack readiness before
		// returning control to the same open action turn.
		PrepareCurrentBattleSelection();
	}
	return bResolved;
}

bool ATCG_GameState::CanActivateMainPhaseCardEffect(
	int32 PlayerIndex,
	const FGuid& SourceCardInstanceId) const
{
	if (!IsValidPlayerIndex(PlayerIndex)
		|| !CanPlayerActInCurrentPhase(PlayerIndex))
	{
		return false;
	}

	const FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId);
	const FTCGCardInstance* TopCard = SourceCard && SourceCard->StackId.IsValid()
		? FindTopCardInStack(SourceCard->StackId)
		: nullptr;
	if (!SourceCard
		|| SourceCard->OwnerPlayerIndex != PlayerIndex
		|| SourceCard->Location != ETCGCardLocation::Board
		|| !TopCard
		|| TopCard->CardInstanceId != SourceCardInstanceId)
	{
		return false;
	}

	TArray<FTCGCardInstance> StackCards;
	GetCardsInStack(SourceCard->StackId, StackCards);
	for (const FTCGCardInstance& EffectSourceCard : StackCards)
	{
		if (EffectSourceCard.StackIndex > TopCard->StackIndex)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GetPrintedEffectRefsForCard(EffectSourceCard, EffectRefs);
		for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
		{
			FTCGCardEffectRef EffectRef = EffectRefs[EffectIndex];
			if (!DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnMainPhaseActivated))
			{
				continue;
			}
			const FString UsageKey = MakeManualEffectUsageKey(
				EffectSourceCard.CardInstanceId,
				EffectIndex);
			if (EffectRef.bOncePerTurn
				&& ManualEffectLastActivatedTurn.FindRef(UsageKey) == TurnNumber)
			{
				continue;
			}

			const bool bInheritedFromEssence =
				EffectSourceCard.CardInstanceId != SourceCardInstanceId;
			if (bInheritedFromEssence)
			{
				EffectRef.TriggerFilter.bRequireTopCard = false;
			}

			TArray<FTCGEffectChainEntry> CandidateChain;
			if (!UTCG_EffectResolver::AddCardEffectRefToChain(
					const_cast<ATCG_GameState*>(this),
					CandidateChain,
					EffectSourceCard.CardInstanceId,
					SourceCardInstanceId,
					EffectRef)
				|| CandidateChain.IsEmpty())
			{
				continue;
			}
			FTCGEffectChainEntry& Candidate = CandidateChain.Last();
			if (bInheritedFromEssence)
			{
				Candidate.bRequiresSourceInTargetStack = true;
				Candidate.bRequiresSourceUnderTarget = true;
			}
			if (UTCG_EffectResolver::CanActivateEffectChainEntry(this, Candidate))
			{
				return true;
			}
		}
	}
	return false;
}

int32 ATCG_GameState::BuildOpponentEffectActivatedResponseChain(
	const FTCGEffectChainEntry& ActivatedEntry,
	TArray<FTCGEffectChainEntry>& OutChain)
{
	OutChain.Reset();
	if (ActivatedEntry.Trigger == ETCGEffectTrigger::OnOpponentEffectActivated
		|| !IsValidPlayerIndex(ActivatedEntry.ControllerPlayerIndex))
	{
		return 0;
	}

	TArray<FGuid> DeclaredOpponentTargetIds;
	for (const TPair<int32, TArray<FGuid>>& DeclaredTargets :
		ActivatedEntry.DeclaredTargetsByStep)
	{
		if (!ActivatedEntry.EffectRef.Steps.IsValidIndex(DeclaredTargets.Key)
			|| ActivatedEntry.EffectRef.Steps[DeclaredTargets.Key].Timing
				!= ETCGEffectStepTiming::ActivationTarget)
		{
			continue;
		}
		for (const FGuid& TargetId : DeclaredTargets.Value)
		{
			DeclaredOpponentTargetIds.AddUnique(TargetId);
		}
	}

	for (const FTCGCardInstance& SourceCard : MatchCards)
	{
		if (SourceCard.OwnerPlayerIndex == ActivatedEntry.ControllerPlayerIndex)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GetPrintedEffectRefsForCard(SourceCard, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (DoesCardEffectMatchTrigger(
				EffectRef,
				ETCGEffectTrigger::OnOpponentEffectActivated))
			{
				const int32 PreviousEntryCount = OutChain.Num();
				if (AddCardEffectRefToChain(
					OutChain,
					SourceCard.CardInstanceId,
					ActivatedEntry.SourceCardInstanceId,
					EffectRef))
				{
					for (int32 EntryIndex = PreviousEntryCount; EntryIndex < OutChain.Num(); ++EntryIndex)
					{
						OutChain[EntryIndex].RespondingToActivationId = ActivatedEntry.ActivationId;
					}
				}
			}

			if (!DoesCardEffectMatchTrigger(
				EffectRef,
				ETCGEffectTrigger::OnYourCardTargetedByOpponentEffect))
			{
				continue;
			}

			for (const FGuid& TargetId : DeclaredOpponentTargetIds)
			{
				const FTCGCardInstance* TargetCard = FindCardInstance(TargetId);
				if (!TargetCard
					|| TargetCard->OwnerPlayerIndex != SourceCard.OwnerPlayerIndex
					|| TargetCard->Location != ETCGCardLocation::Board)
				{
					continue;
				}

				const int32 PreviousEntryCount = OutChain.Num();
				if (AddCardEffectRefToChain(
					OutChain,
					SourceCard.CardInstanceId,
					TargetCard->CardInstanceId,
					EffectRef))
				{
					for (int32 EntryIndex = PreviousEntryCount;
						EntryIndex < OutChain.Num();
						++EntryIndex)
					{
						OutChain[EntryIndex].RespondingToActivationId =
							ActivatedEntry.ActivationId;
					}
					break;
				}
			}
		}
	}
	return OutChain.Num();
}

bool ATCG_GameState::HasAnyPendingEffectChoice() const
{
	return HasPendingOptionalEffectChoice()
		|| PendingEffectTargetChoice.bIsPending
		|| HasPendingDiscardChoice()
		|| HasPendingGraveyardToDeckChoice()
		|| HasPendingHandToTopDeckChoice()
		|| HasPendingPlayToEmptyZoneChoice()
		|| HasPendingAttachSourceToWaterUnitChoice()
		|| HasPendingRevealDeckChoice()
		|| HasPendingPlayGraveyardCardToEmptyZoneChoice()
		|| HasPendingGraveyardCardsToHandAndTopDeckChoice()
		|| HasPendingRemoveMaterialChoice()
		|| HasPendingSwapOpponentUnitZonesChoice()
		|| HasPendingExtraDeckToHandChoice();
}

bool ATCG_GameState::GetActivePendingChoiceEffectContext(
	FTCGEffectChainEntry& OutEntry) const
{
	OutEntry = FTCGEffectChainEntry();
	if (!bHasSuspendedEffectResolution
		|| bSuspendedForOptionalEffectOrdering
		|| !HasAnyPendingEffectChoice())
	{
		return false;
	}

	OutEntry = SuspendedEffectChainEntry;
	return true;
}

void ATCG_GameState::SuspendEffectResolution(
	const FTCGEffectChainEntry& WorkingEntry,
	int32 NextStepIndex,
	bool bPreviousStepSucceeded,
	bool bActivationPreparation)
{
	bHasSuspendedEffectResolution = true;
	bSuspendedForActivationPreparation = bActivationPreparation;
	SuspendedEffectChainEntry = WorkingEntry;
	SuspendedEffectNextStepIndex = NextStepIndex;
	bSuspendedPreviousStepSucceeded = bPreviousStepSucceeded;
	bSuspendedSkipEntryOnDecline = false;
	bSuspendedNeedsActivationPresentation = false;

	// Pending choices are server-only state. Push a sanitized owner presentation
	// immediately when resolution suspends instead of waiting for controller polling;
	// otherwise a fast client can still route its next click through normal play input.
	if (HasAuthority() && GetWorld())
	{
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (ATCG_PlayerController* TCGPlayerController = Cast<ATCG_PlayerController>(It->Get()))
			{
				TCGPlayerController->PushServerPlayerChoicePresentation();
			}
		}
	}
}

bool ATCG_GameState::SubmitPendingOptionalEffectChoice(int32 PlayerIndex, bool bAccept)
{
	if (!PendingOptionalEffectChoice.bIsPending
		|| PendingOptionalEffectChoice.PlayerIndex != PlayerIndex)
	{
		return false;
	}
	PendingOptionalEffectChoice.Reset();
	ResumeSuspendedEffectResolution(bAccept);
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::SubmitPendingEffectTargetChoice(
	const int32 PlayerIndex,
	const FGuid& ChosenCardInstanceId)
{
	return SubmitPendingEffectTargetChoicesInternal(
		PlayerIndex,
		TArray<FGuid>{ChosenCardInstanceId},
		false);
}

bool ATCG_GameState::SubmitPendingEffectTargetChoices(
	const int32 PlayerIndex,
	const TArray<FGuid>& ChosenCardInstanceIds)
{
	return SubmitPendingEffectTargetChoicesInternal(
		PlayerIndex,
		ChosenCardInstanceIds,
		true);
}

bool ATCG_GameState::SubmitPendingEffectTargetChoicesInternal(
	const int32 PlayerIndex,
	const TArray<FGuid>& ChosenCardInstanceIds,
	const bool bRequireCompleteDeclaration)
{
	const int32 PendingRequiredCount =
		FMath::Max(1, PendingEffectTargetChoice.RequiredCount);
	if (!PendingEffectTargetChoice.bIsPending
		|| PendingEffectTargetChoice.PlayerIndex != PlayerIndex
		|| !bHasSuspendedEffectResolution
		|| ChosenCardInstanceIds.IsEmpty()
		|| (bRequireCompleteDeclaration
			? ChosenCardInstanceIds.Num() != PendingRequiredCount
			: ChosenCardInstanceIds.Num() > PendingRequiredCount))
	{
		return false;
	}
	TSet<FGuid> UniqueChosenIds;
	for (const FGuid& ChosenCardInstanceId : ChosenCardInstanceIds)
	{
		if (!ChosenCardInstanceId.IsValid()
			|| !PendingEffectTargetChoice.EligibleCardInstanceIds.Contains(
				ChosenCardInstanceId)
			|| UniqueChosenIds.Contains(ChosenCardInstanceId))
		{
			return false;
		}
		UniqueChosenIds.Add(ChosenCardInstanceId);
	}

	// SuspendEffectResolution resumes immediately after the authored SelectTarget
	// step, during both activation preparation and resolution. Retain that exact
	// declaration identity so later consumers cannot accidentally read a target
	// chosen by a different SelectTarget step in the same generic effect.
	const int32 TargetDeclarationStepIndex =
		SuspendedEffectNextStepIndex > 0
			? SuspendedEffectNextStepIndex - 1
			: INDEX_NONE;
	for (const FGuid& ChosenCardInstanceId : ChosenCardInstanceIds)
	{
		const FTCGCardInstance* ChosenCard = FindCardInstance(ChosenCardInstanceId);
		const bool bStillMatchesAuthoredFilter = ChosenCard
			&& IsCardEligibleForEffectTarget(
				*ChosenCard,
				PendingEffectTargetChoice.TargetFilter,
				PendingEffectTargetChoice.PlayerIndex,
				PendingEffectTargetChoice.SourceCardInstanceId);
		const bool bStillMatchesDynamicMaterialCount =
			PendingEffectTargetChoice.RequiredSameMaterialCount == INDEX_NONE
			|| (ChosenCard
				&& GetCardsUnderneathCount(ChosenCardInstanceId)
					== PendingEffectTargetChoice.RequiredSameMaterialCount);
		const bool bCanStillPayBoundActivationCost =
			!bSuspendedForActivationPreparation
			|| (TargetDeclarationStepIndex != INDEX_NONE
				&& UTCG_EffectResolver::CanPayActivationCostForTargetDeclaration(
					this,
					SuspendedEffectChainEntry,
					TargetDeclarationStepIndex,
					ChosenCardInstanceId));
		if (!bStillMatchesAuthoredFilter
			|| !bStillMatchesDynamicMaterialCount
			|| !bCanStillPayBoundActivationCost)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Pending target choice fizzled Player=%d Reason=%s"),
				PlayerIndex,
				bCanStillPayBoundActivationCost
					? TEXT("TargetNoLongerLegal")
					: TEXT("BoundActivationCostNoLongerPayable"));
			PendingEffectTargetChoice.Reset();
			ResumeSuspendedEffectResolution(false);
			ForceNetUpdate();
			return false;
		}
	}

	for (const FGuid& ChosenCardInstanceId : ChosenCardInstanceIds)
	{
		SuspendedEffectChainEntry.SecondaryTargetCardInstanceId =
			ChosenCardInstanceId;
		SuspendedEffectChainEntry.SelectedTargetCardInstanceIds.Add(
			ChosenCardInstanceId);
		if (TargetDeclarationStepIndex != INDEX_NONE)
		{
			SuspendedEffectChainEntry.DeclaredTargetsByStep.FindOrAdd(
				TargetDeclarationStepIndex).Add(ChosenCardInstanceId);
			SuspendedEffectChainEntry.DeclaredTargetMaterialCountsByStep.FindOrAdd(
				TargetDeclarationStepIndex).Add(
				GetCardsUnderneathCount(ChosenCardInstanceId));
		}
	}

	const int32 RequiredTargetCount =
		SuspendedEffectChainEntry.EffectRef.Steps.IsValidIndex(
			TargetDeclarationStepIndex)
			? FMath::Max(
				1,
				SuspendedEffectChainEntry.EffectRef.Steps[
					TargetDeclarationStepIndex].Value <= 0
						? 1
						: SuspendedEffectChainEntry.EffectRef.Steps[
							TargetDeclarationStepIndex].Value)
			: 1;
	const int32 AcceptedTargetCount = TargetDeclarationStepIndex != INDEX_NONE
		? SuspendedEffectChainEntry.DeclaredTargetsByStep.FindOrAdd(
			TargetDeclarationStepIndex).Num()
		: 1;
	const bool bNeedsAnotherTarget = AcceptedTargetCount < RequiredTargetCount;
	if (bNeedsAnotherTarget)
	{
		// Resume at the same authored declaration. Its already accepted targets are
		// retained on the suspended entry and excluded from the next picker.
		SuspendedEffectNextStepIndex = TargetDeclarationStepIndex;
	}
	PendingEffectTargetChoice.Reset();
	if (!bNeedsAnotherTarget)
	{
		bool bHasLaterUnfulfilledActivationTarget = false;
		if (bSuspendedForActivationPreparation
			&& TargetDeclarationStepIndex != INDEX_NONE)
		{
			for (int32 CandidateStepIndex = TargetDeclarationStepIndex + 1;
				CandidateStepIndex
					< SuspendedEffectChainEntry.EffectRef.Steps.Num();
				++CandidateStepIndex)
			{
				const FTCGEffectStep& CandidateStep =
					SuspendedEffectChainEntry.EffectRef.Steps[CandidateStepIndex];
				if (CandidateStep.StepType != ETCGEffectStepType::SelectTarget
					|| CandidateStep.Timing
						!= ETCGEffectStepTiming::ActivationTarget)
				{
					continue;
				}

				const int32 CandidateRequiredCount = FMath::Max(
					1,
					CandidateStep.Value <= 0 ? 1 : CandidateStep.Value);
				const TArray<FGuid>* CandidateTargets =
					SuspendedEffectChainEntry.DeclaredTargetsByStep.Find(
						CandidateStepIndex);
				if (!CandidateTargets
					|| CandidateTargets->Num() < CandidateRequiredCount)
				{
					bHasLaterUnfulfilledActivationTarget = true;
					break;
				}
			}
		}

		// Activation targets belong to one declared effect, even when the player
		// chooses them through consecutive pickers. Hold the public cue until the
		// final declaration, then start every red/green target together.
		if (!bHasLaterUnfulfilledActivationTarget)
		{
			TMap<int32, TArray<FGuid>> ConfirmedTargetsByDeclaration;
			if (bSuspendedForActivationPreparation)
			{
				for (const TPair<int32, TArray<FGuid>>& DeclaredTargetEntry :
					SuspendedEffectChainEntry.DeclaredTargetsByStep)
				{
					if (!SuspendedEffectChainEntry.EffectRef.Steps.IsValidIndex(
						DeclaredTargetEntry.Key))
					{
						continue;
					}
					const FTCGEffectStep& DeclarationStep =
						SuspendedEffectChainEntry.EffectRef.Steps[
							DeclaredTargetEntry.Key];
					if (DeclarationStep.StepType == ETCGEffectStepType::SelectTarget
						&& DeclarationStep.Timing
							== ETCGEffectStepTiming::ActivationTarget)
					{
						ConfirmedTargetsByDeclaration.Add(
							DeclaredTargetEntry.Key,
							DeclaredTargetEntry.Value);
					}
				}
			}
			else if (TargetDeclarationStepIndex != INDEX_NONE)
			{
				if (const TArray<FGuid>* DeclaredTargets =
					SuspendedEffectChainEntry.DeclaredTargetsByStep.Find(
						TargetDeclarationStepIndex))
				{
					ConfirmedTargetsByDeclaration.Add(
						TargetDeclarationStepIndex,
						*DeclaredTargets);
				}
			}
			if (ConfirmedTargetsByDeclaration.IsEmpty())
			{
				ConfirmedTargetsByDeclaration.FindOrAdd(TargetDeclarationStepIndex)
					.Append(ChosenCardInstanceIds);
			}

			// No game mutation after the complete target declaration is allowed to
			// outrun this cue. The matching authority timer resumes all consumers.
			const bool bPresentedToClients = NotifyTargetSelectionPresentation(
				PlayerIndex,
				SuspendedEffectChainEntry,
				ConfirmedTargetsByDeclaration);
			if (bPresentedToClients && GetWorld())
			{
				bEffectTargetConfirmationPending = true;
				GetWorldTimerManager().ClearTimer(
					EffectTargetConfirmationTimerHandle);
				GetWorldTimerManager().SetTimer(
					EffectTargetConfirmationTimerHandle,
					this,
					&ATCG_GameState::CompleteEffectTargetConfirmationPresentation,
					TCGPresentationTiming::EffectTargetConfirmationDurationSeconds,
					false);
				ForceNetUpdate();
				return true;
			}
		}
	}
	ResumeSuspendedEffectResolution(true);
	ForceNetUpdate();
	return true;
}

void ATCG_GameState::CompleteEffectTargetConfirmationPresentation()
{
	if (!bEffectTargetConfirmationPending)
	{
		return;
	}

	bEffectTargetConfirmationPending = false;
	GetWorldTimerManager().ClearTimer(EffectTargetConfirmationTimerHandle);
	ResumeSuspendedEffectResolution(true);
	ForceNetUpdate();
}

bool ATCG_GameState::CancelPendingEffectTargetChoice(int32 PlayerIndex)
{
	if (!PendingEffectTargetChoice.bIsPending
		|| !PendingEffectTargetChoice.bCanCancel
		|| PendingEffectTargetChoice.PlayerIndex != PlayerIndex)
	{
		return false;
	}
	PendingEffectTargetChoice.Reset();
	ResumeSuspendedEffectResolution(false);
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::ContinueModularEffectChainEntry(
	FTCGEffectChainEntry& WorkingEntry,
	int32 StartStepIndex,
	bool bPreviousMeaningfulStepSucceeded,
	bool bActivationPreparation,
	bool* bOutSequenceSucceeded)
{
	bool bResolvedAnyStep = false;
	// THEN and AND ALSO are authored dependency boundaries. Once resolution has
	// crossed either connector, a failed/stale step invalidates the rest of that
	// connector range even when an asset forgot to set
	// bRequiresPreviousStepSuccess on every downstream step.
	bool bInsideDependentContinuation = false;
	if (!bActivationPreparation && StartStepIndex > 0)
	{
		for (int32 PriorStepIndex = StartStepIndex - 1;
			PriorStepIndex >= 0;
			--PriorStepIndex)
		{
			const ETCGEffectStepType PriorStepType =
				WorkingEntry.EffectRef.Steps[PriorStepIndex].StepType;
			if (PriorStepType == ETCGEffectStepType::AndAlso
				|| PriorStepType == ETCGEffectStepType::Then)
			{
				bInsideDependentContinuation = true;
				break;
			}
		}
	}
	if (bOutSequenceSucceeded)
	{
		*bOutSequenceSucceeded = bPreviousMeaningfulStepSucceeded;
	}
	for (int32 StepIndex = FMath::Max(0, StartStepIndex);
		StepIndex < WorkingEntry.EffectRef.Steps.Num();
		++StepIndex)
	{
		const FTCGEffectStep& Step = WorkingEntry.EffectRef.Steps[StepIndex];
		if (Step.StepType == ETCGEffectStepType::AndAlso)
		{
			// AND ALSO is a true branch boundary, not a decorative divider. Its
			// downstream requirements are deliberately absent from activation
			// preflight and are checked together only after the opening has resolved.
			if (!bActivationPreparation)
			{
				bInsideDependentContinuation = true;
				int32 NextConnectorIndex = WorkingEntry.EffectRef.Steps.Num();
				const bool bContinuationAvailable =
					UTCG_EffectResolver::CanBeginAndAlsoContinuation(
						this,
						WorkingEntry,
						StepIndex,
						NextConnectorIndex);
				// Each AND ALSO range is independent of both the mandatory opening and
				// any preceding optional range. Enter it with a clean success baseline
				// so its first requires-previous step can run. An unavailable range is
				// itself a successful no-op and must not poison a later connector.
				bPreviousMeaningfulStepSucceeded = true;
				if (!bContinuationAvailable)
				{
					// Preserve the mandatory opening's success while skipping every
					// step in this unavailable continuation. The next connector, if
					// present, represents a new independently evaluated continuation.
					StepIndex = FMath::Max(StepIndex, NextConnectorIndex - 1);
				}
			}
			continue;
		}
		if (Step.StepType == ETCGEffectStepType::Then)
		{
			if (!bActivationPreparation)
			{
				bInsideDependentContinuation = true;
			}
			continue;
		}
		if (!bActivationPreparation
			&& bInsideDependentContinuation
			&& !bPreviousMeaningfulStepSucceeded)
		{
			// Failure, decline, or stale submission invalidates the continuation
			// atomically. Skip every remaining step even if an author forgot to set
			// bRequiresPreviousStepSuccess. A later AND ALSO starts a fresh branch.
			int32 NextConnectorIndex = WorkingEntry.EffectRef.Steps.Num();
			for (int32 CandidateIndex = StepIndex;
				CandidateIndex < WorkingEntry.EffectRef.Steps.Num();
				++CandidateIndex)
			{
				if (WorkingEntry.EffectRef.Steps[CandidateIndex].StepType
					== ETCGEffectStepType::AndAlso)
				{
					NextConnectorIndex = CandidateIndex;
					break;
				}
			}
			bPreviousMeaningfulStepSucceeded = true;
			StepIndex = FMath::Max(StepIndex, NextConnectorIndex - 1);
			continue;
		}
		const bool bIsActivationStep =
			Step.Timing != ETCGEffectStepTiming::Resolution;
		if (bIsActivationStep != bActivationPreparation)
		{
			continue;
		}
		if (Step.StepType == ETCGEffectStepType::None)
		{
			continue;
		}
		if (Step.bRequiresPreviousStepSuccess && !bPreviousMeaningfulStepSucceeded)
		{
			bPreviousMeaningfulStepSucceeded = false;
			continue;
		}

		const bool bHadPendingChoice = HasAnyPendingEffectChoice();
		const TArray<FGuid>* DeclaredTargetsBeforeStep =
			WorkingEntry.DeclaredTargetsByStep.Find(StepIndex);
		const int32 DeclaredTargetCountBeforeStep = DeclaredTargetsBeforeStep
			? DeclaredTargetsBeforeStep->Num()
			: 0;
		// Movement-triggered watchers run synchronously inside ResolveEffectStep. Keep
		// both the authored identity and the complete originating-event guard set live
		// for this exact step. The entry carries those guards through APNAP ordering and
		// suspension, so resuming one watcher cannot recursively enqueue a sibling from
		// the same simultaneous movement event.
		const FName PreviousResolvingEffectId = ResolvingEffectIdForMovementEvent;
		TSet<FString> PreviousMovementRecursionGuardKeys =
			MoveTemp(ResolvingMovementRecursionGuardKeys);
		ResolvingEffectIdForMovementEvent = WorkingEntry.EffectRef.EffectId;
		ResolvingMovementRecursionGuardKeys.Reset();
		for (const FString& GuardKey : WorkingEntry.MovementRecursionGuardKeys)
		{
			ResolvingMovementRecursionGuardKeys.Add(GuardKey);
		}
		const bool bStepSucceeded = ResolveEffectStep(
			WorkingEntry,
			Step,
			bPreviousMeaningfulStepSucceeded,
			StepIndex,
			bActivationPreparation);
		ResolvingEffectIdForMovementEvent = PreviousResolvingEffectId;
		ResolvingMovementRecursionGuardKeys =
			MoveTemp(PreviousMovementRecursionGuardKeys);
		const bool bOpenedPendingChoice = !bHadPendingChoice && HasAnyPendingEffectChoice();
		if (bOpenedPendingChoice)
		{
			SuspendEffectResolution(
				WorkingEntry,
				StepIndex + 1,
				false,
				bActivationPreparation);
			if (bOutSequenceSucceeded)
			{
				*bOutSequenceSucceeded = false;
			}
			return bResolvedAnyStep;
		}

		const TArray<FGuid>* DeclaredTargetsAfterStep =
			WorkingEntry.DeclaredTargetsByStep.Find(StepIndex);
		const int32 DeclaredTargetCountAfterStep = DeclaredTargetsAfterStep
			? DeclaredTargetsAfterStep->Num()
			: 0;
		const bool bForcedTargetsWereAutomaticallyDeclared =
			Step.StepType == ETCGEffectStepType::SelectTarget
			&& Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice
			&& !Step.bCanDecline
			&& bStepSucceeded
			&& DeclaredTargetCountAfterStep > DeclaredTargetCountBeforeStep;
		if (bForcedTargetsWereAutomaticallyDeclared)
		{
			bool bHasLaterUnfulfilledActivationTarget = false;
			if (bActivationPreparation)
			{
				for (int32 CandidateStepIndex = StepIndex + 1;
					CandidateStepIndex < WorkingEntry.EffectRef.Steps.Num();
					++CandidateStepIndex)
				{
					const FTCGEffectStep& CandidateStep =
						WorkingEntry.EffectRef.Steps[CandidateStepIndex];
					if (CandidateStep.StepType != ETCGEffectStepType::SelectTarget
						|| CandidateStep.Timing
							!= ETCGEffectStepTiming::ActivationTarget)
					{
						continue;
					}

					const int32 CandidateRequiredCount = FMath::Max(
						1,
						CandidateStep.Value <= 0 ? 1 : CandidateStep.Value);
					const TArray<FGuid>* CandidateTargets =
						WorkingEntry.DeclaredTargetsByStep.Find(CandidateStepIndex);
					if (!CandidateTargets
						|| CandidateTargets->Num() < CandidateRequiredCount)
					{
						bHasLaterUnfulfilledActivationTarget = true;
						break;
					}
				}
			}

			if (!bHasLaterUnfulfilledActivationTarget)
			{
				TMap<int32, TArray<FGuid>> ConfirmedTargetsByDeclaration;
				if (bActivationPreparation)
				{
					for (const TPair<int32, TArray<FGuid>>& DeclaredTargetEntry :
						WorkingEntry.DeclaredTargetsByStep)
					{
						if (!WorkingEntry.EffectRef.Steps.IsValidIndex(
							DeclaredTargetEntry.Key))
						{
							continue;
						}
						const FTCGEffectStep& DeclarationStep =
							WorkingEntry.EffectRef.Steps[DeclaredTargetEntry.Key];
						if (DeclarationStep.StepType == ETCGEffectStepType::SelectTarget
							&& DeclarationStep.Timing
								== ETCGEffectStepTiming::ActivationTarget)
						{
							ConfirmedTargetsByDeclaration.Add(
								DeclaredTargetEntry.Key,
								DeclaredTargetEntry.Value);
						}
					}
				}
				else if (DeclaredTargetsAfterStep)
				{
					ConfirmedTargetsByDeclaration.Add(
						StepIndex,
						*DeclaredTargetsAfterStep);
				}

				const bool bPresentedToClients = NotifyTargetSelectionPresentation(
					WorkingEntry.ControllerPlayerIndex,
					WorkingEntry,
					ConfirmedTargetsByDeclaration);
				if (bPresentedToClients && GetWorld())
				{
					SuspendEffectResolution(
						WorkingEntry,
						StepIndex + 1,
						true,
						bActivationPreparation);
					bEffectTargetConfirmationPending = true;
					GetWorldTimerManager().ClearTimer(
						EffectTargetConfirmationTimerHandle);
					GetWorldTimerManager().SetTimer(
						EffectTargetConfirmationTimerHandle,
						this,
						&ATCG_GameState::CompleteEffectTargetConfirmationPresentation,
						TCGPresentationTiming::EffectTargetConfirmationDurationSeconds,
						false);
					if (bOutSequenceSucceeded)
					{
						*bOutSequenceSucceeded = false;
					}
					ForceNetUpdate();
					return bResolvedAnyStep;
				}
			}
		}

		bPreviousMeaningfulStepSucceeded = bStepSucceeded;
		bResolvedAnyStep |= bStepSucceeded;
		if (bActivationPreparation && !bStepSucceeded)
		{
			if (bOutSequenceSucceeded)
			{
				*bOutSequenceSucceeded = false;
			}
			return bResolvedAnyStep;
		}
	}
	if (bOutSequenceSucceeded)
	{
		*bOutSequenceSucceeded = bPreviousMeaningfulStepSucceeded;
	}
	return bResolvedAnyStep;
}

void ATCG_GameState::ResumeSuspendedEffectResolution(bool bChoiceSucceeded)
{
	if (!bHasSuspendedEffectResolution)
	{
		return;
	}

	const FTCGEffectChainEntry Entry = SuspendedEffectChainEntry;
	const int32 NextStepIndex = SuspendedEffectNextStepIndex;
	const int32 ChainPresentationSerial = SuspendedEffectPresentationSerial;
	const bool bWasActivationPreparation =
		bSuspendedForActivationPreparation;
	const bool bWasEffectOrderingActivation =
		bSuspendedForEffectOrderingActivation;
	const bool bSkipEntryOnDecline = bSuspendedSkipEntryOnDecline;
	const bool bNeedsActivationPresentation =
		bSuspendedNeedsActivationPresentation;
	TArray<FTCGEffectChainEntry> RemainingEntries = SuspendedRemainingEffectChainEntries;
	TArray<FTCGEffectChainEntry> ActivationChain =
		MoveTemp(SuspendedActivationChainEntries);
	const int32 ActivationEntryIndex = SuspendedActivationChainEntryIndex;
	UE_LOG(LogTemp, Warning,
		TEXT("TCG ChainTrace: ResumeSuspended Serial=%d Chain=%d Source=%s Effect=%s ChoiceSucceeded=%s ActivationPreparation=%s SkipOnDecline=%s NextStep=%d RemainingLinks=%d"),
		ChainPresentationSerial,
		Entry.ChainIndex,
		*Entry.SourceCardDefinitionId.ToString(),
		Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString(),
		bChoiceSucceeded ? TEXT("true") : TEXT("false"),
		bWasActivationPreparation ? TEXT("true") : TEXT("false"),
		bSkipEntryOnDecline ? TEXT("true") : TEXT("false"),
		NextStepIndex,
		RemainingEntries.Num());

	bHasSuspendedEffectResolution = false;
	bSuspendedForActivationPreparation = false;
	bSuspendedForEffectOrderingActivation = false;
	SuspendedEffectNextStepIndex = INDEX_NONE;
	bSuspendedPreviousStepSucceeded = bChoiceSucceeded;
	bSuspendedSkipEntryOnDecline = false;
	bSuspendedNeedsActivationPresentation = false;
	SuspendedRemainingEffectChainEntries.Reset();
	SuspendedActivationChainEntries.Reset();
	SuspendedActivationChainEntryIndex = INDEX_NONE;
	// The old suspension serial is now held locally. Clear the shared owner slot so
	// a newly opened optional-ordering suspension cannot be mistaken for the same
	// direct suspension and strand this serial without a finish notification.
	SuspendedEffectPresentationSerial = INDEX_NONE;

	if (bWasEffectOrderingActivation)
	{
		FTCGEffectChainEntry ResumedEntry = Entry;
		bool bActivationSequenceSucceeded = bChoiceSucceeded;
		if (bChoiceSucceeded)
		{
			ResumedEntry.ActivationNextStepIndex =
				FMath::Max(0, NextStepIndex);
			ResumedEntry.bActivationPreviousStepSucceeded = true;
			ContinueModularEffectChainEntry(
				ResumedEntry,
				ResumedEntry.ActivationNextStepIndex,
				true,
				true,
				&bActivationSequenceSucceeded);
			if (bSuspendedForActivationPreparation && HasAnyPendingEffectChoice())
			{
				bSuspendedForEffectOrderingActivation = true;
				SuspendedEffectPresentationSerial = ChainPresentationSerial;
				return;
			}
		}

		CompletePendingEffectOrderingActivation(
			MoveTemp(ResumedEntry),
			bActivationSequenceSucceeded);
		return;
	}

	if (bWasActivationPreparation)
	{
		if (ActivationChain.IsValidIndex(ActivationEntryIndex))
		{
			if (!bChoiceSucceeded)
			{
				// A declined optional activation or failed target/cost declaration
				// never becomes a chain link and spends no later costs.
				ActivationChain.RemoveAt(ActivationEntryIndex);
			}
			else
			{
				FTCGEffectChainEntry ResumedEntry = Entry;
				if (bSkipEntryOnDecline)
				{
					ResumedEntry.bOptionalAcceptanceProcessed = true;
					// Accepting the optional effect commits its activation. Show the
					// animation and chain badge before target/cost selection continues.
					if (!ResumedEntry.bActivationPresentationProcessed)
					{
						NotifyEffectActivationPresentation(
							ResumedEntry,
							ChainPresentationSerial);
						ResumedEntry.bActivationPresentationProcessed = true;
					}
				}
				ResumedEntry.ActivationNextStepIndex =
					FMath::Max(0, NextStepIndex);
				ResumedEntry.bActivationPreviousStepSucceeded = true;
				ActivationChain[ActivationEntryIndex] = MoveTemp(ResumedEntry);
			}
		}

		if (ActivationChain.IsEmpty())
		{
			// Declining the only optional link empties this activation chain, but
			// gameplay events raised while its prompt was open may already have
			// queued response chains. Drain those responses before returning to live
			// flow; otherwise field watchers such as Ashen Rekindler are stranded.
			while (!bHasSuspendedEffectResolution
				&& ResolveNextDeferredEffectWindow())
			{
				if (bHasSuspendedEffectResolution)
				{
					if (ChainPresentationSerial != INDEX_NONE
						&& SuspendedEffectPresentationSerial
							!= ChainPresentationSerial)
					{
						DeferredParentEffectPresentationSerials.AddUnique(
							ChainPresentationSerial);
					}
					return;
				}
			}
			if (ChainPresentationSerial != INDEX_NONE)
			{
				NotifyEffectChainPresentationFinished(ChainPresentationSerial);
			}
			ResumeLiveFlowAfterEffectChoice();
			return;
		}

		ResolveEffectChainWithPresentationSerial(
			ActivationChain,
			ChainPresentationSerial);
		if (!bHasSuspendedEffectResolution)
		{
			ResumeLiveFlowAfterEffectChoice();
		}
		return;
	}

	// Choices can resolve steps which emit more trigger chains. Keep the normal
	// nesting guard active until this resumed entry and its untouched siblings
	// have completed so a nested choice cannot overwrite this continuation.
	bool bSuspendedDuringContinuedEntry = false;
	EffectChainResolutionDepth++;
	if (bSkipEntryOnDecline)
	{
		TArray<FTCGEffectChainEntry> ResumeEntries = RemainingEntries;
		if (bChoiceSucceeded)
		{
			FTCGEffectChainEntry AcceptedEntry = Entry;
			AcceptedEntry.bOptionalAcceptanceProcessed = true;
			if (bNeedsActivationPresentation
				&& !AcceptedEntry.bActivationPresentationProcessed)
			{
				// Accepted optional effects announce before opponent-response processing.
				// Mark the copied entry so the normal resolver cannot emit the cue twice.
				NotifyEffectActivationPresentation(
					AcceptedEntry,
					ChainPresentationSerial);
				AcceptedEntry.bActivationPresentationProcessed = true;
			}
			// The resolver walks from the end toward zero, so append the accepted
			// entry to run it before the untouched prefix of the original chain.
			ResumeEntries.Add(MoveTemp(AcceptedEntry));
		}
		if (ResumeEntries.Num() > 0)
		{
			ResolveEffectChainEntriesWithPresentation(
				ResumeEntries,
				ChainPresentationSerial);
		}
		if (!bChoiceSucceeded)
		{
			NotifyEffectChainLinkPresentationFinished(
				ChainPresentationSerial,
				Entry.ChainIndex);
		}
	}
	else
	{
		FTCGEffectChainEntry ContinuedEntry = Entry;
		ContinueModularEffectChainEntry(
			ContinuedEntry,
			NextStepIndex,
			bChoiceSucceeded);
		bSuspendedDuringContinuedEntry = bHasSuspendedEffectResolution;
		if (!bSuspendedDuringContinuedEntry)
		{
			NotifyEffectChainLinkPresentationFinished(
				ChainPresentationSerial,
				ContinuedEntry.ChainIndex);
		}
		if (!bSuspendedDuringContinuedEntry && RemainingEntries.Num() > 0)
		{
			ResolveEffectChainEntriesWithPresentation(
				RemainingEntries,
				ChainPresentationSerial);
		}
	}
	EffectChainResolutionDepth--;

	if (bHasSuspendedEffectResolution)
	{
		// A continued modular entry does not know about the untouched prefix. The
		// entry-pipeline path records it itself, so only fill an empty snapshot.
		if (bSuspendedDuringContinuedEntry)
		{
			SuspendedRemainingEffectChainEntries = MoveTemp(RemainingEntries);
		}
		SuspendedEffectPresentationSerial = ChainPresentationSerial;
		return;
	}

	while (!bHasSuspendedEffectResolution
		&& ResolveNextDeferredEffectWindow())
	{
		if (bHasSuspendedEffectResolution)
		{
			if (ChainPresentationSerial != INDEX_NONE
				&& SuspendedEffectPresentationSerial != ChainPresentationSerial)
			{
				DeferredParentEffectPresentationSerials.AddUnique(ChainPresentationSerial);
			}
			return;
		}
	}

	FinalizeActiveBattleDestructionReplacementAttempt();
	if (ChainPresentationSerial != INDEX_NONE)
	{
		NotifyEffectChainPresentationFinished(ChainPresentationSerial);
	}
	for (int32 ParentIndex = DeferredParentEffectPresentationSerials.Num() - 1;
		ParentIndex >= 0;
		--ParentIndex)
	{
		NotifyEffectChainPresentationFinished(
			DeferredParentEffectPresentationSerials[ParentIndex]);
	}
	DeferredParentEffectPresentationSerials.Reset();
	SuspendedEffectPresentationSerial = INDEX_NONE;

	ResumeLiveFlowAfterEffectChoice();
}
