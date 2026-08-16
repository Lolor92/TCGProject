#include "GameState/TCG_CardMovementService.h"
#include "GameState/TCG_CardQueryService.h"
#include "GameState/TCG_GameState.h"

namespace
{
static TSet<FString> ActiveGlobalGraveyardEffectKeys;

static void MarkSimultaneousTriggerBatch(TArray<FTCGEffectChainEntry>& Chain)
{
	for (FTCGEffectChainEntry& Entry : Chain)
	{
		Entry.bIsSimultaneousTriggerBatchEntry = true;
		Entry.bSimultaneousTriggerBatchFinalized = false;
	}
}

static FString MakeGlobalGraveyardEffectKey(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& SourceCard,
	const FTCGCardEffectRef& EffectRef,
	int32 EffectIndex)
{
	if (!EffectRef.EffectId.IsNone())
	{
		// EffectId identifies one authored watcher across every physical copy. This
		// blocks Undertow Echo from recursively triggering the opponent's copy while
		// the first Echo is still resolving, without suppressing unrelated watchers.
		return FString::Printf(
			TEXT("%p|%d|%s"),
			GameState,
			static_cast<int32>(EffectRef.Trigger),
			*EffectRef.EffectId.ToString());
	}

	// Legacy effects without an identity retain per-source recursion protection.
	return FString::Printf(
		TEXT("%p|%d|%s|Index_%d"),
		GameState,
		static_cast<int32>(EffectRef.Trigger),
		*SourceCard.CardInstanceId.ToString(),
		EffectIndex);
}

static bool IsGlobalGraveyardEffectGuarded(
	const ATCG_GameState* GameState,
	const FString& GuardKey)
{
	return ActiveGlobalGraveyardEffectKeys.Contains(GuardKey)
		|| (GameState && GameState->IsMovementRecursionGuardKeyActive(GuardKey));
}

static void PrepareGuardedMovementTriggerChain(
	TArray<FTCGEffectChainEntry>& CombinedChain,
	const TSet<FString>& CombinedGuardKeys)
{
	if (CombinedChain.IsEmpty())
	{
		return;
	}

	// Every direct and watched response to one movement event belongs to this same
	// simultaneous batch. Attach the complete watcher-guard union to every link so
	// it survives chain copies, APNAP ordering, and suspension. The static set also
	// protects the initial synchronous dispatch before a link begins executing.
	TArray<FString> CombinedGuardKeyList = CombinedGuardKeys.Array();
	CombinedGuardKeyList.Sort();
	for (FTCGEffectChainEntry& Entry : CombinedChain)
	{
		Entry.MovementRecursionGuardKeys = CombinedGuardKeyList;
	}
	MarkSimultaneousTriggerBatch(CombinedChain);
}

static void ResolveGuardedMovementTriggerChain(
	ATCG_GameState* GameState,
	TArray<FTCGEffectChainEntry>& CombinedChain,
	const TSet<FString>& CombinedGuardKeys)
{
	if (!GameState || CombinedChain.IsEmpty())
	{
		return;
	}

	PrepareGuardedMovementTriggerChain(CombinedChain, CombinedGuardKeys);
	for (const FString& GuardKey : CombinedGuardKeys)
	{
		ActiveGlobalGraveyardEffectKeys.Add(GuardKey);
	}

	GameState->ResolveEffectChain(CombinedChain);

	for (const FString& GuardKey : CombinedGuardKeys)
	{
		ActiveGlobalGraveyardEffectKeys.Remove(GuardKey);
	}
}

static void AppendControllerChainsAndGuardKeys(
	TArray<FTCGEffectChainEntry>* ControllerChains,
	TSet<FString>* ControllerGuardKeys,
	TArray<FTCGEffectChainEntry>& OutChain,
	TSet<FString>& OutGuardKeys)
{
	if (!ControllerChains || !ControllerGuardKeys)
	{
		return;
	}

	for (int32 ControllerPlayerIndex = 0; ControllerPlayerIndex < 2;
		++ControllerPlayerIndex)
	{
		OutChain.Append(ControllerChains[ControllerPlayerIndex]);
		for (const FString& GuardKey : ControllerGuardKeys[ControllerPlayerIndex])
		{
			OutGuardKeys.Add(GuardKey);
		}
	}
}

static void AppendCardsSentFromDeckToGraveyardEffects(
	ATCG_GameState* GameState,
	const TArray<FGuid>& SentCardInstanceIds,
	TArray<FTCGEffectChainEntry>& OutChain,
	TSet<FString>& OutGuardKeys)
{
	if (!GameState || SentCardInstanceIds.Num() <= 0)
	{
		return;
	}

	// Snapshot candidates because resolving one response can move cards and can
	// synchronously cause more Deck -> Graveyard events.
	TArray<FGuid> CandidateSourceIds;
	for (const FTCGCardInstance& Candidate : GameState->MatchCards)
	{
		// A card moved by this simultaneous mill was not yet in its destination when
		// the event began, so it cannot become a graveyard watcher for that same event.
		if (!SentCardInstanceIds.Contains(Candidate.CardInstanceId))
		{
			CandidateSourceIds.Add(Candidate.CardInstanceId);
		}
	}

	// A simultaneous mill is one event even when it moves several cards. Gather by
	// controller while discovering links, then combine both groups into one APNAP
	// batch. The resolver's bOncePerEvent check deduplicates an authored watcher,
	// while ordinary watchers append one link for every matching moved card.
	TArray<FTCGEffectChainEntry> ControllerChains[2];
	TSet<FString> ControllerGuardKeys[2];

	for (const FGuid& SentCardInstanceId : SentCardInstanceIds)
	{
		const FTCGCardInstance* SentCard = GameState->FindCardInstance(SentCardInstanceId);
		if (!SentCard)
		{
			continue;
		}

		for (const FGuid& SourceCardId : CandidateSourceIds)
		{
			const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardId);
			if (!SourceCard
				|| !GameState->IsValidPlayerIndex(SourceCard->OwnerPlayerIndex))
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(*SourceCard, EffectRefs);
			for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
			{
				const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
				if (!GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard))
				{
					continue;
				}

				if (!EffectRef.bUseSourceFilter)
				{
					// Every printed effect in an active stack is inherited by its Unit.
					// A legacy/default field watcher therefore remains live beneath a
					// higher-Cost active card instead of requiring the printed source top.
					if (SourceCard->Location != ETCGCardLocation::Board
						|| !SourceCard->StackId.IsValid())
					{
						continue;
					}
				}

				if (EffectRef.GlobalDeckEventScope == ETCGGlobalDeckEventScope::Controller
					&& SentCard->OwnerPlayerIndex != SourceCard->OwnerPlayerIndex)
				{
					continue;
				}

				if (EffectRef.GlobalDeckEventScope == ETCGGlobalDeckEventScope::Opponent
					&& SentCard->OwnerPlayerIndex == SourceCard->OwnerPlayerIndex)
				{
					continue;
				}

				const FString GuardKey = MakeGlobalGraveyardEffectKey(
					GameState,
					*SourceCard,
					EffectRef,
					EffectIndex);

				// A global mill response may itself mill cards. Do not enqueue another
				// copy of an authored watcher already inside a resolving global batch.
				// The live effect identity also covers an optional watcher that suspended
				// before its mill step and later resumed after the batch guard unwound.
				// Watchers outside that batch and moved cards' own triggers remain live.
				if (IsGlobalGraveyardEffectGuarded(GameState, GuardKey)
					|| (!EffectRef.EffectId.IsNone()
						&& EffectRef.EffectId == GameState->GetResolvingEffectIdForMovementEvent()))
				{
					continue;
				}

				TArray<FTCGEffectChainEntry>& ControllerChain =
					ControllerChains[SourceCard->OwnerPlayerIndex];
				if (GameState->AddCardEffectRefToChain(
					ControllerChain,
					SourceCardId,
					SentCardInstanceId,
					EffectRef))
				{
					ControllerGuardKeys[SourceCard->OwnerPlayerIndex].Add(GuardKey);
				}
			}
		}
	}

	AppendControllerChainsAndGuardKeys(
		ControllerChains,
		ControllerGuardKeys,
		OutChain,
		OutGuardKeys);
}

static bool DoesDestroyedUnitMatchTriggerFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& DestroyedUnit,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId);
static bool IsDefaultGraveyardTriggerFilter(
	const FTCGEffectTargetFilter& Filter);

static void AppendCardsSentFromBoardToGraveyardEffects(
	ATCG_GameState* GameState,
	const TArray<FGuid>& SentCardInstanceIds,
	const TArray<FGuid>& SentUnitInstanceIds,
	const ETCGCardMoveReason MoveReason,
	TArray<FTCGEffectChainEntry>& OutChain,
	TSet<FString>& OutGuardKeys)
{
	if (!GameState || SentCardInstanceIds.IsEmpty())
	{
		return;
	}

	TSet<FGuid> SentUnitIdSet;
	SentUnitIdSet.Append(SentUnitInstanceIds);
	const bool bSentByCardEffect = MoveReason == ETCGCardMoveReason::CardEffect
		|| MoveReason == ETCGCardMoveReason::CardEffectSend
		|| MoveReason == ETCGCardMoveReason::BurnDestruction;
	const bool bDestroyed = MoveReason == ETCGCardMoveReason::BattleDestruction
		|| MoveReason == ETCGCardMoveReason::CardEffect
		|| MoveReason == ETCGCardMoveReason::BurnDestruction;
	const bool bDestroyedByEffect = MoveReason == ETCGCardMoveReason::CardEffect
		|| MoveReason == ETCGCardMoveReason::BurnDestruction;
	const bool bDestroyedByBurn = MoveReason == ETCGCardMoveReason::BurnDestruction;

	// SourceFilter is authoritative for modern global watchers. This lets a Fire
	// response live in the hand or graveyard while preserving legacy field-only
	// behavior for the original unfiltered watcher.
	TArray<FGuid> CandidateSourceIds;
	for (const FTCGCardInstance& Candidate : GameState->MatchCards)
	{
		// Generic field-leave effects are witnesses, not self-triggers. A card moved
		// by this event was not in its authored source zone after the move began, so
		// it cannot become a graveyard watcher or retain a field watcher for the same
		// event. Direct "this card was sent" triggers are collected separately above.
		if (!SentCardInstanceIds.Contains(Candidate.CardInstanceId)
			&& !GameState->IsExcludedTriggerWitnessForCurrentDestructionEvent(
				Candidate.CardInstanceId))
		{
			CandidateSourceIds.Add(Candidate.CardInstanceId);
		}
	}

	TArray<FTCGEffectChainEntry> ControllerChains[2];
	TSet<FString> ControllerGuardKeys[2];
	for (const FGuid& SentCardInstanceId : SentCardInstanceIds)
	{
		const FTCGCardInstance* SentCard =
			GameState->FindCardInstance(SentCardInstanceId);
		if (!SentCard || SentCard->Location != ETCGCardLocation::Graveyard)
		{
			continue;
		}

		for (const FGuid& SourceCardId : CandidateSourceIds)
		{
			const FTCGCardInstance* SourceCard =
				GameState->FindCardInstance(SourceCardId);
			if (!SourceCard
				|| !GameState->IsValidPlayerIndex(SourceCard->OwnerPlayerIndex))
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(*SourceCard, EffectRefs);
			for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
			{
				const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
				const bool bIsDestroyedUnit =
					SentUnitIdSet.Contains(SentCardInstanceId) && bDestroyed;
				const bool bMatchesAnyCard = GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard);
				const bool bMatchesEffectSend = bSentByCardEffect
					&& GameState->DoesCardEffectMatchTrigger(
						EffectRef,
						ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect);
				const bool bMatchesAnyUnitDestroyed = bIsDestroyedUnit
					&& GameState->DoesCardEffectMatchTrigger(
						EffectRef,
						ETCGEffectTrigger::OnAnyUnitDestroyed);
				const bool bMatchesAnyUnitDestroyedByEffect = bIsDestroyedUnit
					&& bDestroyedByEffect
					&& GameState->DoesCardEffectMatchTrigger(
						EffectRef,
						ETCGEffectTrigger::OnAnyUnitDestroyedByEffect);
				const bool bMatchesAnyUnitDestroyedByBurn = bIsDestroyedUnit
					&& bDestroyedByBurn
					&& GameState->DoesCardEffectMatchTrigger(
						EffectRef,
						ETCGEffectTrigger::OnAnyUnitDestroyedByBurn);
				if (!bMatchesAnyCard
					&& !bMatchesEffectSend
					&& !bMatchesAnyUnitDestroyed
					&& !bMatchesAnyUnitDestroyedByEffect
					&& !bMatchesAnyUnitDestroyedByBurn)
				{
					continue;
				}
				if ((bMatchesAnyUnitDestroyed
						|| bMatchesAnyUnitDestroyedByEffect
						|| bMatchesAnyUnitDestroyedByBurn)
					&& (!EffectRef.bUseSourceFilter
						|| SourceCard->Location == ETCGCardLocation::Board
						|| (!IsDefaultGraveyardTriggerFilter(
								EffectRef.TriggerFilter)
							&& !DoesDestroyedUnitMatchTriggerFilter(
								GameState,
								*SentCard,
								EffectRef.TriggerFilter,
								SourceCard->OwnerPlayerIndex,
								SourceCardId))))
				{
					// Active field watchers are collected once through their complete
					// inherited Unit below. This branch is for explicit hand/graveyard
					// source filters such as optional self-play responders.
					continue;
				}
				if (bMatchesAnyCard
					&& !EffectRef.bUseSourceFilter
					&& (SourceCard->Location != ETCGCardLocation::Board
						|| !SourceCard->StackId.IsValid()))
				{
					continue;
				}
				if (EffectRef.GlobalDeckEventScope == ETCGGlobalDeckEventScope::Controller
					&& SentCard->OwnerPlayerIndex != SourceCard->OwnerPlayerIndex)
				{
					continue;
				}
				if (EffectRef.GlobalDeckEventScope == ETCGGlobalDeckEventScope::Opponent
					&& SentCard->OwnerPlayerIndex == SourceCard->OwnerPlayerIndex)
				{
					continue;
				}

				const FString GuardKey = MakeGlobalGraveyardEffectKey(
					GameState,
					*SourceCard,
					EffectRef,
					EffectIndex);
				const bool bExactDestructionTrigger =
					bMatchesAnyUnitDestroyed
					|| bMatchesAnyUnitDestroyedByEffect
					|| bMatchesAnyUnitDestroyedByBurn;
				if (!bExactDestructionTrigger
					&& (IsGlobalGraveyardEffectGuarded(GameState, GuardKey)
					|| (!EffectRef.EffectId.IsNone()
						&& EffectRef.EffectId
							== GameState->GetResolvingEffectIdForMovementEvent())))
				{
					continue;
				}

				TArray<FTCGEffectChainEntry>& ControllerChain =
					ControllerChains[SourceCard->OwnerPlayerIndex];
				if (GameState->AddCardEffectRefToChain(
					ControllerChain,
					SourceCardId,
					SentCardInstanceId,
					EffectRef))
				{
					if (!bExactDestructionTrigger)
					{
						ControllerGuardKeys[SourceCard->OwnerPlayerIndex].Add(GuardKey);
					}
				}
			}
		}

		// Unit-death watchers are inherited by the active top Unit. Scan each live
		// host once and use that host as the logical source, so a passive printed by
		// an underlying card remains active without being duplicated by every
		// physical card in the stack.
		if (SentUnitIdSet.Contains(SentCardInstanceId))
		{
			for (const FTCGCardInstance& HostCard : GameState->MatchCards)
			{
				if (SentCardInstanceIds.Contains(HostCard.CardInstanceId)
					|| GameState->IsExcludedTriggerWitnessForCurrentDestructionEvent(
						HostCard.CardInstanceId)
					|| HostCard.Location != ETCGCardLocation::Board
					|| !HostCard.StackId.IsValid()
					|| !GameState->IsValidPlayerIndex(HostCard.OwnerPlayerIndex))
				{
					continue;
				}
				const FTCGCardInstance* HostTopCard =
					GameState->FindTopCardInStack(HostCard.StackId);
				if (!HostTopCard
					|| HostTopCard->CardInstanceId != HostCard.CardInstanceId)
				{
					continue;
				}

				TArray<FGuid> InheritedSourceIds;
				TArray<FTCGCardEffectRef> InheritedEffects;
				GameState->GetInheritedEffectRefsForUnit(
					HostCard.CardInstanceId,
					InheritedSourceIds,
					InheritedEffects);
				for (int32 EffectIndex = 0;
					EffectIndex < InheritedEffects.Num();
					++EffectIndex)
				{
					const FTCGCardEffectRef& EffectRef = InheritedEffects[EffectIndex];
					const bool bMatchesLegacyUnitSend =
						GameState->DoesCardEffectMatchTrigger(
							EffectRef,
							ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard);
					const bool bMatchesDestroyed = bDestroyed
						&& GameState->DoesCardEffectMatchTrigger(
							EffectRef,
							ETCGEffectTrigger::OnAnyUnitDestroyed);
					const bool bMatchesDestroyedByEffect = bDestroyedByEffect
						&& GameState->DoesCardEffectMatchTrigger(
							EffectRef,
							ETCGEffectTrigger::OnAnyUnitDestroyedByEffect);
					const bool bMatchesDestroyedByBurn = bDestroyedByBurn
						&& GameState->DoesCardEffectMatchTrigger(
							EffectRef,
							ETCGEffectTrigger::OnAnyUnitDestroyedByBurn);
					if (!bMatchesLegacyUnitSend
						&& !bMatchesDestroyed
						&& !bMatchesDestroyedByEffect
						&& !bMatchesDestroyedByBurn)
					{
						continue;
					}
					if ((bMatchesDestroyed
							|| bMatchesDestroyedByEffect
							|| bMatchesDestroyedByBurn)
						&& !IsDefaultGraveyardTriggerFilter(
							EffectRef.TriggerFilter)
						&& !DoesDestroyedUnitMatchTriggerFilter(
							GameState,
							*SentCard,
							EffectRef.TriggerFilter,
							HostCard.OwnerPlayerIndex,
							HostCard.CardInstanceId))
					{
						continue;
					}
					if (EffectRef.GlobalDeckEventScope == ETCGGlobalDeckEventScope::Controller
						&& SentCard->OwnerPlayerIndex != HostCard.OwnerPlayerIndex)
					{
						continue;
					}
					if (EffectRef.GlobalDeckEventScope == ETCGGlobalDeckEventScope::Opponent
						&& SentCard->OwnerPlayerIndex == HostCard.OwnerPlayerIndex)
					{
						continue;
					}

					const FString GuardKey = MakeGlobalGraveyardEffectKey(
						GameState,
						HostCard,
						EffectRef,
						EffectIndex);
					const bool bExactDestructionTrigger =
						bMatchesDestroyed
						|| bMatchesDestroyedByEffect
						|| bMatchesDestroyedByBurn;
					if (!bExactDestructionTrigger
						&& (IsGlobalGraveyardEffectGuarded(GameState, GuardKey)
						|| (!EffectRef.EffectId.IsNone()
							&& EffectRef.EffectId
								== GameState->GetResolvingEffectIdForMovementEvent())))
					{
						continue;
					}

					TArray<FTCGEffectChainEntry>& ControllerChain =
						ControllerChains[HostCard.OwnerPlayerIndex];
					if (GameState->AddCardEffectRefToChain(
						ControllerChain,
						HostCard.CardInstanceId,
						SentCardInstanceId,
						EffectRef))
					{
						if (!bExactDestructionTrigger)
						{
							ControllerGuardKeys[HostCard.OwnerPlayerIndex].Add(GuardKey);
						}
					}
				}
			}
		}
	}

	AppendControllerChainsAndGuardKeys(
		ControllerChains,
		ControllerGuardKeys,
		OutChain,
		OutGuardKeys);
}

static bool DoesCardNameMatchGraveyardTriggerFilter(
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

	if (!Filter.NameContains.IsEmpty() && !ContainsName(Filter.NameContains))
	{
		return false;
	}

	if (Filter.NameContainsAny.Num() > 0)
	{
		bool bMatchesAnyRequiredName = false;
		for (const FString& RequiredName : Filter.NameContainsAny)
		{
			if (ContainsName(RequiredName))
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

	for (const FString& ExcludedName : Filter.ExcludedNameContainsAny)
	{
		if (ContainsName(ExcludedName))
		{
			return false;
		}
	}

	return true;
}

static bool IsDefaultGraveyardTriggerFilter(const FTCGEffectTargetFilter& Filter)
{
	return Filter.OwnerMode == ETCGEffectTargetMode::Controller
		&& Filter.RequiredLocation == ETCGCardLocation::Board
		&& Filter.bRequireTopCard
		&& !Filter.bRequireElement
		&& !Filter.bRequireCardKind
		&& !Filter.bExcludeSourceCard
		&& !Filter.bExcludeSourceUnit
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
		&& Filter.NameContainsAny.Num() <= 0
		&& Filter.ExcludedNameContainsAny.Num() <= 0;
}

static FTCGEffectTargetFilter ResolveGraveyardEventTriggerFilter(
	const FTCGCardEffectRef& EffectRef)
{
	if (!IsDefaultGraveyardTriggerFilter(EffectRef.TriggerFilter))
	{
		return EffectRef.TriggerFilter;
	}

	// Older assets authored this event's Water/name restriction on the affected
	// Unit step because TriggerFilter originally had no runtime consumer. Preserve
	// those assets while allowing all newly authored cards to use TriggerFilter.
	FTCGEffectTargetFilter EventFilter;
	EventFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	EventFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	EventFilter.bRequireTopCard = false;

	for (const FTCGEffectStep& Step : EffectRef.Steps)
	{
		const FTCGEffectTargetFilter& StepFilter = Step.TargetFilter;
		if (StepFilter.bRequireElement)
		{
			EventFilter.bRequireElement = true;
			EventFilter.RequiredElement = StepFilter.RequiredElement;
		}
		if (StepFilter.bRequireCardKind)
		{
			EventFilter.bRequireCardKind = true;
			EventFilter.RequiredCardKind = StepFilter.RequiredCardKind;
		}
		if (!StepFilter.NameContains.IsEmpty())
		{
			EventFilter.NameContains = StepFilter.NameContains;
		}
		if (StepFilter.NameContainsAny.Num() > 0)
		{
			EventFilter.NameContainsAny = StepFilter.NameContainsAny;
		}
		if (StepFilter.ExcludedNameContainsAny.Num() > 0)
		{
			EventFilter.ExcludedNameContainsAny = StepFilter.ExcludedNameContainsAny;
		}
		if (StepFilter.bRequireMaximumCost)
		{
			EventFilter.bRequireMaximumCost = true;
			EventFilter.MaximumCost = StepFilter.MaximumCost;
		}
		if (StepFilter.bRequireMinimumCost)
		{
			EventFilter.bRequireMinimumCost = true;
			EventFilter.MinimumCost = StepFilter.MinimumCost;
		}
	}

	return EventFilter;
}

static bool DoesCardMatchControllerGraveyardTriggerFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& SentCard,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState
		|| !GameState->IsValidPlayerIndex(ControllerPlayerIndex)
		|| SentCard.Location != ETCGCardLocation::Graveyard)
	{
		return false;
	}

	if (Filter.OwnerMode != ETCGEffectTargetMode::AnyPlayer)
	{
		const int32 RequiredOwner =
			Filter.OwnerMode == ETCGEffectTargetMode::Opponent
				? 1 - ControllerPlayerIndex
				: ControllerPlayerIndex;
		if (SentCard.OwnerPlayerIndex != RequiredOwner)
		{
			return false;
		}
	}

	if (Filter.RequiredLocation != ETCGCardLocation::None
		&& SentCard.Location != Filter.RequiredLocation)
	{
		return false;
	}
	if (Filter.bRequireTopCard)
	{
		return false;
	}
	if (Filter.bRequireElement && SentCard.Element != Filter.RequiredElement)
	{
		return false;
	}
	if (!UTCG_CardQueryService::DoesCardMatchKindFilter(GameState, SentCard, Filter))
	{
		return false;
	}
	if (Filter.bRequireCursed
		&& !SentCard.bCursed
		&& !SentCard.bWasCursedWhenDestroyed)
	{
		return false;
	}
	if (Filter.bExcludeSourceCard && SentCard.CardInstanceId == SourceCardInstanceId)
	{
		return false;
	}
	if (Filter.bRequireMinimumCost && SentCard.Cost < Filter.MinimumCost)
	{
		return false;
	}
	if (Filter.bRequireMaximumCost && SentCard.Cost > Filter.MaximumCost)
	{
		return false;
	}
	if (!DoesCardNameMatchGraveyardTriggerFilter(GameState, SentCard, Filter))
	{
		return false;
	}

	// Cards in a graveyard cannot have attached materials. Honor an explicit zero
	// requirement, but reject filters that require one or more materials.
	if (Filter.bRequireMaterialCount && Filter.RequiredMaterialCount != 0)
	{
		return false;
	}
	if (Filter.bRequireMinimumMaterialCount && Filter.MinimumMaterialCount > 0)
	{
		return false;
	}

	return true;
}

static void AppendCardsSentToControllerGraveyardEffects(
	ATCG_GameState* GameState,
	const TArray<FGuid>& SentCardInstanceIds,
	TArray<FTCGEffectChainEntry>* ControllerChains,
	TSet<FString>* ControllerGuardKeys)
{
	if (!GameState
		|| SentCardInstanceIds.IsEmpty()
		|| !ControllerChains
		|| !ControllerGuardKeys)
	{
		return;
	}

	TArray<FGuid> BoardSourceIds;
	for (const FTCGCardInstance& Candidate : GameState->MatchCards)
	{
		if (Candidate.Location == ETCGCardLocation::Board
			&& Candidate.StackId.IsValid())
		{
			BoardSourceIds.Add(Candidate.CardInstanceId);
		}
	}

	for (const FGuid& SentCardInstanceId : SentCardInstanceIds)
	{
		const FTCGCardInstance* SentCard = GameState->FindCardInstance(SentCardInstanceId);
		if (!SentCard
			|| SentCard->Location != ETCGCardLocation::Graveyard
			|| !GameState->IsValidPlayerIndex(SentCard->OwnerPlayerIndex))
		{
			continue;
		}

		for (const FGuid& SourceCardId : BoardSourceIds)
		{
			const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardId);
			if (!SourceCard
				|| SourceCard->Location != ETCGCardLocation::Board
				|| SourceCard->OwnerPlayerIndex != SentCard->OwnerPlayerIndex)
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(*SourceCard, EffectRefs);
			for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
			{
				const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
				if (!GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnCardSentToYourGraveyard))
				{
					continue;
				}

				const FTCGEffectTargetFilter EventFilter =
					ResolveGraveyardEventTriggerFilter(EffectRef);
				if (!DoesCardMatchControllerGraveyardTriggerFilter(
					GameState,
					*SentCard,
					EventFilter,
					SourceCard->OwnerPlayerIndex,
					SourceCardId))
				{
					continue;
				}

				const FString GuardKey = MakeGlobalGraveyardEffectKey(
					GameState,
					*SourceCard,
					EffectRef,
					EffectIndex);
				if (IsGlobalGraveyardEffectGuarded(GameState, GuardKey)
					|| (!EffectRef.EffectId.IsNone()
						&& EffectRef.EffectId == GameState->GetResolvingEffectIdForMovementEvent()))
				{
					continue;
				}

				TArray<FTCGEffectChainEntry>& ControllerChain =
					ControllerChains[SourceCard->OwnerPlayerIndex];
				if (GameState->AddCardEffectRefToChain(
					ControllerChain,
					SourceCardId,
					SentCardInstanceId,
					EffectRef))
				{
					ControllerGuardKeys[SourceCard->OwnerPlayerIndex].Add(GuardKey);
				}
			}
		}
	}
}

static void AppendCardsSentToControllerGraveyardWatchers(
	ATCG_GameState* GameState,
	const TArray<FGuid>& SentCardInstanceIds,
	TArray<FTCGEffectChainEntry>& OutChain,
	TSet<FString>& OutGuardKeys)
{
	if (!GameState || SentCardInstanceIds.IsEmpty())
	{
		return;
	}

	TArray<FTCGEffectChainEntry> ControllerChains[2];
	TSet<FString> ControllerGuardKeys[2];
	AppendCardsSentToControllerGraveyardEffects(
		GameState,
		SentCardInstanceIds,
		ControllerChains,
		ControllerGuardKeys);

	AppendControllerChainsAndGuardKeys(
		ControllerChains,
		ControllerGuardKeys,
		OutChain,
		OutGuardKeys);
}

static bool DoesDestroyedUnitMatchTriggerFilter(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& DestroyedUnit,
	const FTCGEffectTargetFilter& Filter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId)
{
	if (Filter.OwnerMode != ETCGEffectTargetMode::AnyPlayer)
	{
		const int32 RequiredOwner =
			Filter.OwnerMode == ETCGEffectTargetMode::Opponent
				? 1 - ControllerPlayerIndex
				: ControllerPlayerIndex;

		if (DestroyedUnit.OwnerPlayerIndex != RequiredOwner)
		{
			return false;
		}
	}

	if (Filter.RequiredLocation != ETCGCardLocation::None
		&& DestroyedUnit.Location != Filter.RequiredLocation)
	{
		return false;
	}

	if (Filter.bRequireElement && DestroyedUnit.Element != Filter.RequiredElement)
	{
		return false;
	}
	if (!UTCG_CardQueryService::DoesCardMatchKindFilter(GameState, DestroyedUnit, Filter))
	{
		return false;
	}
	if (Filter.bRequireCursed
		&& !DestroyedUnit.bCursed
		&& !DestroyedUnit.bWasCursedWhenDestroyed)
	{
		return false;
	}

	if (Filter.bExcludeSourceCard && DestroyedUnit.CardInstanceId == SourceCardInstanceId)
	{
		return false;
	}

	if (Filter.bRequireMinimumCost && DestroyedUnit.Cost < Filter.MinimumCost)
	{
		return false;
	}

	if (Filter.bRequireMaximumCost && DestroyedUnit.Cost > Filter.MaximumCost)
	{
		return false;
	}

	if (!Filter.NameContains.IsEmpty())
	{
		const FString CardDefinitionIdString = DestroyedUnit.CardDefinitionId.ToString();
		FString DisplayNameString;

		if (GameState)
		{
			if (const UTCG_CardDefinition* CardDefinition = GameState->FindDebugCardDefinitionById(DestroyedUnit.CardDefinitionId))
			{
				DisplayNameString = CardDefinition->DisplayName.ToString();
			}
		}

		const bool bMatchesDefinitionId =
			CardDefinitionIdString.Contains(Filter.NameContains, ESearchCase::IgnoreCase);

		const bool bMatchesDisplayName =
			DisplayNameString.Contains(Filter.NameContains, ESearchCase::IgnoreCase);

		if (!bMatchesDefinitionId && !bMatchesDisplayName)
		{
			return false;
		}
	}

	return true;
}

static void AppendCardMovedToGraveyardEffects(
	ATCG_GameState* GameState,
	const FGuid& CardInstanceId,
	ETCGCardLocation PreviousLocation,
	bool bWasMaterial,
	ETCGCardMoveReason MoveReason,
	TArray<FTCGEffectChainEntry>& OutChain)
{
	if (!GameState)
	{
		return;
	}
	if (PreviousLocation == ETCGCardLocation::Board)
	{
		if (const FTCGCardInstance* MovedCard = GameState->FindCardInstance(CardInstanceId))
		{
			GameState->RecordFieldCardSentToGraveyard(MovedCard->OwnerPlayerIndex);
		}
	}

	ETCGEffectTrigger SpecificGraveyardTrigger = ETCGEffectTrigger::None;
	if (PreviousLocation == ETCGCardLocation::Deck)
	{
		SpecificGraveyardTrigger = ETCGEffectTrigger::OnSentFromDeckToGraveyard;
	}
	else if (PreviousLocation == ETCGCardLocation::Hand)
	{
		SpecificGraveyardTrigger = ETCGEffectTrigger::OnSentFromHandToGraveyard;
	}
	else if (bWasMaterial)
	{
		SpecificGraveyardTrigger = ETCGEffectTrigger::OnSentFromMaterialToGraveyard;
	}
	else if (PreviousLocation == ETCGCardLocation::Board)
	{
		SpecificGraveyardTrigger = ETCGEffectTrigger::OnSentFromBoardToGraveyard;
	}

	const bool bSentByCardEffect = MoveReason == ETCGCardMoveReason::CardEffect
		|| MoveReason == ETCGCardMoveReason::CardEffectSend
		|| MoveReason == ETCGCardMoveReason::BurnDestruction;
	const bool bSentFromDeckByCardEffect =
		PreviousLocation == ETCGCardLocation::Deck
		&& bSentByCardEffect;
	const bool bSentFromBoardByCardEffect =
		PreviousLocation == ETCGCardLocation::Board
		&& !bWasMaterial
		&& bSentByCardEffect;
	const bool bDestroyedByEffect =
		PreviousLocation == ETCGCardLocation::Board
		&& !bWasMaterial
		&& (MoveReason == ETCGCardMoveReason::CardEffect
			|| MoveReason == ETCGCardMoveReason::BurnDestruction);

	const FTCGCardInstance* MovedCard = GameState->FindCardInstance(CardInstanceId);
	if (MovedCard)
	{
		TArray<FTCGCardEffectRef> EffectRefs;
		GameState->GetPrintedEffectRefsForCard(*MovedCard, EffectRefs);

		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (bDestroyedByEffect
				&& GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnDestroyedByEffect))
			{
				GameState->AddCardEffectRefToChain(
					OutChain,
					CardInstanceId,
					CardInstanceId,
					EffectRef);
			}

			if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnSentToGraveyard))
			{
				GameState->AddCardEffectRefToChain(OutChain, CardInstanceId, CardInstanceId, EffectRef);
			}

			if (SpecificGraveyardTrigger != ETCGEffectTrigger::None
				&& GameState->DoesCardEffectMatchTrigger(EffectRef, SpecificGraveyardTrigger))
			{
				GameState->AddCardEffectRefToChain(OutChain, CardInstanceId, CardInstanceId, EffectRef);
			}

			if (bSentFromDeckByCardEffect
				&& GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnSentFromDeckToGraveyardByCardEffect))
			{
				GameState->AddCardEffectRefToChain(OutChain, CardInstanceId, CardInstanceId, EffectRef);
			}

			if (bSentByCardEffect
				&& GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnSentToGraveyardByCardEffect))
			{
				GameState->AddCardEffectRefToChain(OutChain, CardInstanceId, CardInstanceId, EffectRef);
			}

			if (bSentFromBoardByCardEffect
				&& GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnSentFromBoardToGraveyardByCardEffect))
			{
				GameState->AddCardEffectRefToChain(OutChain, CardInstanceId, CardInstanceId, EffectRef);
			}
		}
	}
}

static void DispatchCardMovedToGraveyard(
	ATCG_GameState* GameState,
	const FGuid& CardInstanceId,
	ETCGCardLocation PreviousLocation,
	bool bWasMaterial,
	ETCGCardMoveReason MoveReason)
{
	if (!GameState)
	{
		return;
	}

	TArray<FTCGEffectChainEntry> GraveyardChain;
	AppendCardMovedToGraveyardEffects(
		GameState,
		CardInstanceId,
		PreviousLocation,
		bWasMaterial,
		MoveReason,
		GraveyardChain);

	TArray<FGuid> SentCardInstanceIds;
	SentCardInstanceIds.Add(CardInstanceId);
	TSet<FString> MovementGuardKeys;
	AppendCardsSentToControllerGraveyardWatchers(
		GameState,
		SentCardInstanceIds,
		GraveyardChain,
		MovementGuardKeys);
	if (PreviousLocation == ETCGCardLocation::Board)
	{
		AppendCardsSentFromBoardToGraveyardEffects(
			GameState,
			SentCardInstanceIds,
			bWasMaterial ? TArray<FGuid>() : SentCardInstanceIds,
			MoveReason,
			GraveyardChain,
			MovementGuardKeys);
	}

	if (PreviousLocation == ETCGCardLocation::Deck)
	{
		AppendCardsSentFromDeckToGraveyardEffects(
			GameState,
			SentCardInstanceIds,
			GraveyardChain,
			MovementGuardKeys);
	}

	// Direct card triggers and every field watcher observed one movement event. They
	// must enter one mandatory-first/APNAP ordering pass before anything resolves.
	ResolveGuardedMovementTriggerChain(
		GameState,
		GraveyardChain,
		MovementGuardKeys);

	if (PreviousLocation == ETCGCardLocation::Hand
		&& (MoveReason == ETCGCardMoveReason::CardEffect
			|| MoveReason == ETCGCardMoveReason::CardEffectSend
			|| MoveReason == ETCGCardMoveReason::ActivationCost
			|| MoveReason == ETCGCardMoveReason::BurnDestruction))
	{
		GameState->HandleCardDiscardedByEffect(CardInstanceId);
	}
}

static void AppendCardMovedToBanishEffects(
	ATCG_GameState* GameState,
	const FGuid& CardInstanceId,
	TArray<FTCGEffectChainEntry>& OutChain)
{
	if (!GameState)
	{
		return;
	}

	const FTCGCardInstance* BanishedCard =
		GameState->FindCardInstance(CardInstanceId);
	if (!BanishedCard || BanishedCard->Location != ETCGCardLocation::Banish)
	{
		return;
	}

	TArray<FTCGCardEffectRef> EffectRefs;
	GameState->GetPrintedEffectRefsForCard(*BanishedCard, EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (GameState->DoesCardEffectMatchTrigger(
			EffectRef,
			ETCGEffectTrigger::OnBanished))
		{
			GameState->AddCardEffectRefToChain(
				OutChain,
				CardInstanceId,
				CardInstanceId,
				EffectRef);
		}
	}
}

static void DispatchCardMovedToBanish(
	ATCG_GameState* GameState,
	const FGuid& CardInstanceId)
{
	if (!GameState)
	{
		return;
	}

	TArray<FTCGEffectChainEntry> BanishChain;
	AppendCardMovedToBanishEffects(GameState, CardInstanceId, BanishChain);

	// Banish-triggered effects use the identical mandatory-first construction,
	// optional ordering window, reverse resolution, and presentation ownership as
	// graveyard-triggered effects.
	MarkSimultaneousTriggerBatch(BanishChain);
	GameState->ResolveEffectChain(BanishChain);
}

static void DispatchCardAddedToHandByCardEffect(
	ATCG_GameState* GameState,
	const FGuid& CardInstanceId)
{
	if (!GameState)
	{
		return;
	}

	const FTCGCardInstance* AddedCard = GameState->FindCardInstance(CardInstanceId);
	if (!AddedCard || AddedCard->Location != ETCGCardLocation::Hand)
	{
		return;
	}

	TArray<FTCGEffectChainEntry> AddedToHandChain;
	TArray<FTCGCardEffectRef> EffectRefs;
	GameState->GetPrintedEffectRefsForCard(*AddedCard, EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (GameState->DoesCardEffectMatchTrigger(
			EffectRef,
			ETCGEffectTrigger::OnAddedToHandByCardEffect))
		{
			GameState->AddCardEffectRefToChain(
				AddedToHandChain,
				CardInstanceId,
				CardInstanceId,
				EffectRef);
		}
	}

	MarkSimultaneousTriggerBatch(AddedToHandChain);
	GameState->ResolveEffectChain(AddedToHandChain);
}
}

bool UTCG_CardMovementService::MoveCardToLocation(
	ATCG_GameState* GameState,
	const FGuid& CardInstanceId,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason,
	bool bDeferMovementTriggers)
{
	if (!GameState) return false;

	FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
	if (!Card) return false;

	const FTCGCardInstance BeforeSnapshot = *Card;
	const ETCGCardLocation PreviousLocation = Card->Location;
	const FTCGCardInstance* PreviousTopCard = nullptr;
	if (PreviousLocation == ETCGCardLocation::Board && Card->StackId.IsValid())
	{
		PreviousTopCard = GameState->FindTopCardInStack(Card->StackId);
	}

	const bool bWasMaterial =
		PreviousLocation == ETCGCardLocation::Board
		&& Card->StackId.IsValid()
		&& PreviousTopCard
		&& PreviousTopCard->CardInstanceId != CardInstanceId;

	if (PreviousLocation == NewLocation)
	{
		return true;
	}
	if (PreviousLocation == ETCGCardLocation::Board
		&& NewLocation == ETCGCardLocation::Graveyard
		&& !bWasMaterial)
	{
		TArray<FTCGCardInstance> LethalUnits;
		LethalUnits.Add(BeforeSnapshot);
		GameState->NotifyLethalDefensePresentation(LethalUnits);
	}

	if (PreviousLocation == ETCGCardLocation::Board
		&& NewLocation != ETCGCardLocation::Board
		&& Card->bReturnToOriginalOwnerWhenLeavingField
		&& GameState->IsValidPlayerIndex(Card->OriginalOwnerPlayerIndex))
	{
		Card->OwnerPlayerIndex = Card->OriginalOwnerPlayerIndex;
		Card->bReturnToOriginalOwnerWhenLeavingField = false;
	}
	Card->Location = NewLocation;
	Card->LocationIndex = GameState->GetNextLocationIndex(Card->OwnerPlayerIndex, NewLocation);

	if (NewLocation != ETCGCardLocation::Board)
	{
		if (PreviousLocation == ETCGCardLocation::Board)
		{
			Card->LastBoardZoneId = BeforeSnapshot.ZoneId;
		}
		Card->ZoneId = NAME_None;
		Card->StackId.Invalidate();
		Card->StackIndex = INDEX_NONE;
		Card->BurnStacks.Reset();
		Card->BurnTickSerial = 0;
		Card->LastBurnTickDamage = 0;
		Card->BurnRemainingTurns = 0;
		Card->BurnDamagePerTick = 0;
		Card->BurnAppliedPlacementStepIndex = INDEX_NONE;
		Card->bCursed = false;
		Card->bWasCursedWhenDestroyed = false;
		Card->GrantedDeathwatchAttackBonus = 0;
		Card->GrantedDeathwatchDefenseBonus = 0;
	}

	// Commit the immutable before/after cue before any movement-triggered effect can
	// enqueue its activation. Materials leaving a stack are not the destroyed Unit.
	GameState->NotifyCardMovementPresentation(
		BeforeSnapshot,
		*Card,
		MoveReason,
		bWasMaterial && NewLocation == ETCGCardLocation::Graveyard
			? ETCGCardTravelStyle::Generic
			: ETCGCardTravelStyle::Auto);

	if (NewLocation == ETCGCardLocation::Graveyard && PreviousLocation != ETCGCardLocation::Graveyard)
	{
		if (!bDeferMovementTriggers)
		{
			DispatchCardMovedToGraveyard(GameState, CardInstanceId, PreviousLocation, bWasMaterial, MoveReason);
		}
	}
	else if (NewLocation == ETCGCardLocation::Banish
		&& PreviousLocation != ETCGCardLocation::Banish)
	{
		if (!bDeferMovementTriggers)
		{
			DispatchCardMovedToBanish(GameState, CardInstanceId);
		}
	}
	else if (NewLocation == ETCGCardLocation::Hand
		&& PreviousLocation != ETCGCardLocation::Hand
		// Returning a Unit from the field is a bounce, not "added to hand".
		&& PreviousLocation != ETCGCardLocation::Board
		&& (MoveReason == ETCGCardMoveReason::CardEffect
			|| MoveReason == ETCGCardMoveReason::CardEffectSend
			|| MoveReason == ETCGCardMoveReason::BurnDestruction))
	{
		if (!bDeferMovementTriggers)
		{
			DispatchCardAddedToHandByCardEffect(GameState, CardInstanceId);
		}
	}

	return true;
}

bool UTCG_CardMovementService::MoveCardsToLocationSimultaneously(
	ATCG_GameState* GameState,
	const TArray<FGuid>& OrderedCardInstanceIds,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason)
{
	if (!GameState
		|| OrderedCardInstanceIds.IsEmpty()
		|| (NewLocation != ETCGCardLocation::Graveyard
			&& NewLocation != ETCGCardLocation::Banish))
	{
		return false;
	}

	struct FPreparedCardMove
	{
		FGuid CardInstanceId;
		FTCGCardInstance BeforeSnapshot;
		ETCGCardLocation PreviousLocation = ETCGCardLocation::None;
		bool bWasMaterial = false;
	};

	TArray<FPreparedCardMove> PreparedMoves;
	PreparedMoves.Reserve(OrderedCardInstanceIds.Num());
	TSet<FGuid> SeenIds;
	for (const FGuid& CardInstanceId : OrderedCardInstanceIds)
	{
		const FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
		if (!CardInstanceId.IsValid()
			|| SeenIds.Contains(CardInstanceId)
			|| !Card
			|| Card->Location == NewLocation)
		{
			return false;
		}

		bool bIsBoardMaterial = false;
		if (Card->Location == ETCGCardLocation::Board)
		{
			const FTCGCardInstance* TopCard = Card->StackId.IsValid()
				? GameState->FindTopCardInStack(Card->StackId)
				: nullptr;
			bIsBoardMaterial = TopCard
				&& TopCard->CardInstanceId != Card->CardInstanceId
				&& Card->StackIndex < TopCard->StackIndex;
			if (!bIsBoardMaterial)
			{
				// Whole Units must use MoveStack(s)ToLocation. This transaction only
				// admits standalone cards and Essence beneath an active Unit.
				return false;
			}
		}

		SeenIds.Add(CardInstanceId);
		FPreparedCardMove& Prepared = PreparedMoves.Emplace_GetRef();
		Prepared.CardInstanceId = CardInstanceId;
		Prepared.BeforeSnapshot = *Card;
		Prepared.PreviousLocation = Card->Location;
		Prepared.bWasMaterial = bIsBoardMaterial;
	}

	// Commit the complete transaction directly after prevalidation. There is no
	// fallible operation inside this loop, so an activation cost can never spend a
	// prefix of its cards and then fail on a later card.
	for (const FPreparedCardMove& Prepared : PreparedMoves)
	{
		FTCGCardInstance* Card = GameState->FindCardInstance(Prepared.CardInstanceId);
		check(Card);
		if (Prepared.PreviousLocation == ETCGCardLocation::Board
			&& Card->bReturnToOriginalOwnerWhenLeavingField
			&& GameState->IsValidPlayerIndex(Card->OriginalOwnerPlayerIndex))
		{
			Card->OwnerPlayerIndex = Card->OriginalOwnerPlayerIndex;
			Card->bReturnToOriginalOwnerWhenLeavingField = false;
		}
		Card->Location = NewLocation;
		Card->LocationIndex = GameState->GetNextLocationIndex(
			Card->OwnerPlayerIndex,
			NewLocation);
		if (Prepared.PreviousLocation == ETCGCardLocation::Board)
		{
			Card->LastBoardZoneId = Prepared.BeforeSnapshot.ZoneId;
		}
		Card->ZoneId = NAME_None;
		Card->StackId.Invalidate();
		Card->StackIndex = INDEX_NONE;
		Card->BurnStacks.Reset();
		Card->BurnTickSerial = 0;
		Card->LastBurnTickDamage = 0;
		Card->BurnRemainingTurns = 0;
		Card->BurnDamagePerTick = 0;
		Card->BurnAppliedPlacementStepIndex = INDEX_NONE;
		Card->bCursed = false;
		Card->bWasCursedWhenDestroyed = false;
		Card->GrantedDeathwatchAttackBonus = 0;
		Card->GrantedDeathwatchDefenseBonus = 0;
	}

	// Removing several Essence cards in one payment must leave every affected
	// stack contiguous. Normalize only after all removals, while the before-state
	// snapshots still preserve which movements count as material movements.
	TSet<FGuid> AffectedStackIds;
	for (const FPreparedCardMove& Prepared : PreparedMoves)
	{
		if (Prepared.bWasMaterial && Prepared.BeforeSnapshot.StackId.IsValid())
		{
			AffectedStackIds.Add(Prepared.BeforeSnapshot.StackId);
		}
	}
	for (const FGuid& StackId : AffectedStackIds)
	{
		TArray<FTCGCardInstance*> RemainingStackCards;
		for (FTCGCardInstance& Candidate : GameState->MatchCards)
		{
			if (Candidate.Location == ETCGCardLocation::Board
				&& Candidate.StackId == StackId)
			{
				RemainingStackCards.Add(&Candidate);
			}
		}
		RemainingStackCards.Sort([](const FTCGCardInstance& A, const FTCGCardInstance& B)
		{
			return A.StackIndex < B.StackIndex;
		});
		for (int32 StackIndex = 0; StackIndex < RemainingStackCards.Num(); ++StackIndex)
		{
			RemainingStackCards[StackIndex]->StackIndex = StackIndex;
		}
	}

	// Presentation and triggers are emitted only after the full state commit, so
	// clients and triggered effects always observe the cost as one event.
	for (const FPreparedCardMove& Prepared : PreparedMoves)
	{
		const FTCGCardInstance* Card = GameState->FindCardInstance(Prepared.CardInstanceId);
		check(Card);
		GameState->NotifyCardMovementPresentation(
			Prepared.BeforeSnapshot,
			*Card,
			MoveReason,
			Prepared.bWasMaterial && NewLocation == ETCGCardLocation::Graveyard
				? ETCGCardTravelStyle::Generic
				: ETCGCardTravelStyle::Auto);
	}

	TArray<FTCGEffectChainEntry> MovementChain;
	if (NewLocation == ETCGCardLocation::Graveyard)
	{
		TArray<FGuid> SentCardInstanceIds;
		TArray<FGuid> CardsSentFromDeck;
		TArray<FGuid> CardsSentFromBoard;
		TArray<FGuid> CardsDiscardedByEffect;
		for (const FPreparedCardMove& Prepared : PreparedMoves)
		{
			AppendCardMovedToGraveyardEffects(
				GameState,
				Prepared.CardInstanceId,
				Prepared.PreviousLocation,
				Prepared.bWasMaterial,
				MoveReason,
				MovementChain);
			SentCardInstanceIds.Add(Prepared.CardInstanceId);
			if (Prepared.PreviousLocation == ETCGCardLocation::Deck)
			{
				CardsSentFromDeck.Add(Prepared.CardInstanceId);
			}
			if (Prepared.PreviousLocation == ETCGCardLocation::Board)
			{
				CardsSentFromBoard.Add(Prepared.CardInstanceId);
			}
			if (Prepared.PreviousLocation == ETCGCardLocation::Hand
				&& (MoveReason == ETCGCardMoveReason::CardEffect
					|| MoveReason == ETCGCardMoveReason::CardEffectSend
					|| MoveReason == ETCGCardMoveReason::ActivationCost
					|| MoveReason == ETCGCardMoveReason::BurnDestruction))
			{
				CardsDiscardedByEffect.Add(Prepared.CardInstanceId);
			}
		}

		TSet<FString> MovementGuardKeys;
		AppendCardsSentToControllerGraveyardWatchers(
			GameState,
			SentCardInstanceIds,
			MovementChain,
			MovementGuardKeys);
		AppendCardsSentFromDeckToGraveyardEffects(
			GameState,
			CardsSentFromDeck,
			MovementChain,
			MovementGuardKeys);
		AppendCardsSentFromBoardToGraveyardEffects(
			GameState,
			CardsSentFromBoard,
			TArray<FGuid>(),
			MoveReason,
			MovementChain,
			MovementGuardKeys);
		ResolveGuardedMovementTriggerChain(
			GameState,
			MovementChain,
			MovementGuardKeys);

		// All cards in an atomic discard share one pre-event witness snapshot. A
		// card discarded in this batch cannot become a graveyard watcher for a
		// companion card from the same batch.
		GameState->HandleCardsDiscardedByEffect(CardsDiscardedByEffect);
	}
	else
	{
		for (const FPreparedCardMove& Prepared : PreparedMoves)
		{
			AppendCardMovedToBanishEffects(
				GameState,
				Prepared.CardInstanceId,
				MovementChain);
		}
		MarkSimultaneousTriggerBatch(MovementChain);
		GameState->ResolveEffectChain(MovementChain);
	}

	return true;
}

int32 UTCG_CardMovementService::SendTopDeckCardsToGraveyard(
	ATCG_GameState* GameState,
	int32 PlayerIndex,
	int32 Count,
	ETCGCardMoveReason MoveReason,
	TArray<FGuid>* OutSentCardInstanceIds)
{
	if (OutSentCardInstanceIds)
	{
		OutSentCardInstanceIds->Reset();
	}

	if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex) || Count <= 0)
	{
		return 0;
	}

	TArray<FTCGCardInstance> DeckCards;
	GameState->GetCardsInDeck(PlayerIndex, DeckCards);
	const int32 CardsToSend = FMath::Min(Count, DeckCards.Num());

	TArray<FGuid> SentCardInstanceIds;
	SentCardInstanceIds.Reserve(CardsToSend);
	for (int32 Index = 0; Index < CardsToSend; ++Index)
	{
		const FGuid CardInstanceId = DeckCards[Index].CardInstanceId;
		if (MoveCardToLocation(
			GameState,
			CardInstanceId,
			ETCGCardLocation::Graveyard,
			MoveReason,
			true))
		{
			SentCardInstanceIds.Add(CardInstanceId);
		}
	}

	// Build one simultaneous chain after the entire mill batch has moved. Entries
	// append in mill order, so mandatory triggers become Chain 1, Chain 2, ... and
	// resolve backward. Optional entries are ordered by their controller before this
	// aggregate chain resolves.
	TArray<FTCGEffectChainEntry> SimultaneousGraveyardChain;
	for (const FGuid& CardInstanceId : SentCardInstanceIds)
	{
		AppendCardMovedToGraveyardEffects(
			GameState,
			CardInstanceId,
			ETCGCardLocation::Deck,
			false,
			MoveReason,
			SimultaneousGraveyardChain);
	}
	TSet<FString> MovementGuardKeys;
	// "One or more cards" and global Deck watchers observe the complete mill in the
	// same event as every moved card's direct trigger. One combined chain is required
	// for mandatory-first and cross-player APNAP ordering.
	AppendCardsSentToControllerGraveyardWatchers(
		GameState,
		SentCardInstanceIds,
		SimultaneousGraveyardChain,
		MovementGuardKeys);
	AppendCardsSentFromDeckToGraveyardEffects(
		GameState,
		SentCardInstanceIds,
		SimultaneousGraveyardChain,
		MovementGuardKeys);
	ResolveGuardedMovementTriggerChain(
		GameState,
		SimultaneousGraveyardChain,
		MovementGuardKeys);

	if (OutSentCardInstanceIds)
	{
		*OutSentCardInstanceIds = SentCardInstanceIds;
	}

	return SentCardInstanceIds.Num();
}

bool UTCG_CardMovementService::SendTopDeckCardsToGraveyardForBothPlayers(
	ATCG_GameState* GameState,
	int32 Count,
	ETCGCardMoveReason MoveReason,
	TArray<FGuid>* OutPlayer0SentCardInstanceIds,
	TArray<FGuid>* OutPlayer1SentCardInstanceIds)
{
	if (OutPlayer0SentCardInstanceIds)
	{
		OutPlayer0SentCardInstanceIds->Reset();
	}
	if (OutPlayer1SentCardInstanceIds)
	{
		OutPlayer1SentCardInstanceIds->Reset();
	}

	if (!GameState || Count <= 0)
	{
		return false;
	}

	TArray<FTCGCardInstance> Player0DeckCards;
	TArray<FTCGCardInstance> Player1DeckCards;
	GameState->GetCardsInDeck(0, Player0DeckCards);
	GameState->GetCardsInDeck(1, Player1DeckCards);

	TArray<FGuid> Player0SnapshotIds;
	TArray<FGuid> Player1SnapshotIds;
	const int32 Player0CardsToSend = FMath::Min(Count, Player0DeckCards.Num());
	const int32 Player1CardsToSend = FMath::Min(Count, Player1DeckCards.Num());
	Player0SnapshotIds.Reserve(Player0CardsToSend);
	Player1SnapshotIds.Reserve(Player1CardsToSend);

	for (int32 Index = 0; Index < Player0CardsToSend; ++Index)
	{
		Player0SnapshotIds.Add(Player0DeckCards[Index].CardInstanceId);
	}
	for (int32 Index = 0; Index < Player1CardsToSend; ++Index)
	{
		Player1SnapshotIds.Add(Player1DeckCards[Index].CardInstanceId);
	}

	TArray<FGuid> Player0SentIds;
	TArray<FGuid> Player1SentIds;
	Player0SentIds.Reserve(Player0SnapshotIds.Num());
	Player1SentIds.Reserve(Player1SnapshotIds.Num());

	// Move both preselected batches before dispatching any movement triggers. This
	// preserves the meaning of "the top card of each deck" even when one of the
	// moved cards has an effect that mills or reorders the other player's deck.
	for (const FGuid& CardInstanceId : Player0SnapshotIds)
	{
		if (MoveCardToLocation(
			GameState,
			CardInstanceId,
			ETCGCardLocation::Graveyard,
			MoveReason,
			true))
		{
			Player0SentIds.Add(CardInstanceId);
		}
	}
	for (const FGuid& CardInstanceId : Player1SnapshotIds)
	{
		if (MoveCardToLocation(
			GameState,
			CardInstanceId,
			ETCGCardLocation::Graveyard,
			MoveReason,
			true))
		{
			Player1SentIds.Add(CardInstanceId);
		}
	}

	// Both decks were milled by one effect, so all direct triggers and field watchers
	// share one global simultaneous batch. Preserve P0 then P1 discovery order; the
	// resolver performs mandatory-first/APNAP construction across that whole batch.
	TArray<FTCGEffectChainEntry> SimultaneousGraveyardChain;
	for (const FGuid& CardInstanceId : Player0SentIds)
	{
		AppendCardMovedToGraveyardEffects(
			GameState,
			CardInstanceId,
			ETCGCardLocation::Deck,
			false,
			MoveReason,
			SimultaneousGraveyardChain);
	}
	for (const FGuid& CardInstanceId : Player1SentIds)
	{
		AppendCardMovedToGraveyardEffects(
			GameState,
			CardInstanceId,
			ETCGCardLocation::Deck,
			false,
			MoveReason,
			SimultaneousGraveyardChain);
	}
	TArray<FGuid> CombinedSentCardInstanceIds = Player0SentIds;
	CombinedSentCardInstanceIds.Append(Player1SentIds);
	TSet<FString> MovementGuardKeys;
	AppendCardsSentToControllerGraveyardWatchers(
		GameState,
		CombinedSentCardInstanceIds,
		SimultaneousGraveyardChain,
		MovementGuardKeys);
	AppendCardsSentFromDeckToGraveyardEffects(
		GameState,
		CombinedSentCardInstanceIds,
		SimultaneousGraveyardChain,
		MovementGuardKeys);
	ResolveGuardedMovementTriggerChain(
		GameState,
		SimultaneousGraveyardChain,
		MovementGuardKeys);

	if (OutPlayer0SentCardInstanceIds)
	{
		*OutPlayer0SentCardInstanceIds = Player0SentIds;
	}
	if (OutPlayer1SentCardInstanceIds)
	{
		*OutPlayer1SentCardInstanceIds = Player1SentIds;
	}

	return Player0SentIds.Num() == Count && Player1SentIds.Num() == Count;
}

bool UTCG_CardMovementService::MoveStackToLocation(
	ATCG_GameState* GameState,
	const FGuid& StackId,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason)
{
	TArray<FGuid> OrderedStackIds;
	OrderedStackIds.Add(StackId);
	return MoveStacksToLocationSimultaneously(
		GameState,
		OrderedStackIds,
		NewLocation,
		MoveReason);
}

bool UTCG_CardMovementService::MoveStacksToLocationSimultaneously(
	ATCG_GameState* GameState,
	const TArray<FGuid>& OrderedStackIds,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason,
	TArray<FTCGEffectChainEntry>* OutDeferredTriggerChain,
	const bool bSkipLethalDefensePresentation)
{
	if (!GameState || OrderedStackIds.IsEmpty())
	{
		return false;
	}

	struct FPreparedStackMove
	{
		FGuid StackId;
		TArray<FTCGCardInstance> StackCards;
		FTCGCardInstance TopCardSnapshot;
		TMap<FGuid, FTCGCardInstance> AfterSnapshots;
		TArray<FGuid> TriggerCardIds;
		TArray<FTCGEffectChainEntry> TriggerChain;
	};

	TArray<FPreparedStackMove> PreparedMoves;
	PreparedMoves.Reserve(OrderedStackIds.Num());
	TSet<FGuid> SeenStackIds;

	// Snapshot and validate the entire batch before changing any member. A tied
	// battle is one transaction: either every surviving destruction replacement
	// result leaves the board together, or none of those stacks moves.
	for (const FGuid& StackId : OrderedStackIds)
	{
		if (!StackId.IsValid() || SeenStackIds.Contains(StackId))
		{
			return false;
		}
		SeenStackIds.Add(StackId);

		FPreparedStackMove& PreparedMove = PreparedMoves.Emplace_GetRef();
		PreparedMove.StackId = StackId;
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.StackId == StackId && Card.Location == ETCGCardLocation::Board)
			{
				PreparedMove.StackCards.Add(Card);
			}
		}

		if (PreparedMove.StackCards.IsEmpty())
		{
			return false;
		}

		PreparedMove.StackCards.Sort([](const FTCGCardInstance& Left, const FTCGCardInstance& Right)
		{
			return Left.StackIndex < Right.StackIndex;
		});
		PreparedMove.TopCardSnapshot = PreparedMove.StackCards.Last();

		for (const FTCGCardInstance& StackCardSnapshot : PreparedMove.StackCards)
		{
			const FTCGCardInstance* CurrentCard =
				GameState->FindCardInstance(StackCardSnapshot.CardInstanceId);
			if (!CurrentCard
				|| CurrentCard->Location != ETCGCardLocation::Board
				|| CurrentCard->StackId != StackId)
			{
				return false;
			}
		}
	}

	if (NewLocation == ETCGCardLocation::Board)
	{
		return true;
	}
	const bool bIsUnitDestruction =
		NewLocation == ETCGCardLocation::Graveyard
		&& (MoveReason == ETCGCardMoveReason::BattleDestruction
			|| MoveReason == ETCGCardMoveReason::CardEffect
			|| MoveReason == ETCGCardMoveReason::BurnDestruction);

	for (const FPreparedStackMove& PreparedMove : PreparedMoves)
	{
		if (NewLocation == ETCGCardLocation::Graveyard
			&& MoveReason == ETCGCardMoveReason::BattleDestruction)
		{
			GameState->MarkCardDestroyedByBattle(
				PreparedMove.TopCardSnapshot.CardInstanceId);
		}
	}

	if (NewLocation == ETCGCardLocation::Graveyard
		&& !bSkipLethalDefensePresentation)
	{
		TArray<FTCGCardInstance> LethalUnits;
		LethalUnits.Reserve(PreparedMoves.Num());
		for (const FPreparedStackMove& PreparedMove : PreparedMoves)
		{
			LethalUnits.Add(PreparedMove.TopCardSnapshot);
		}
		// One batch means mutual battle destruction changes both DEF badges on the
		// same frame and neither Unit begins graveyard travel early.
		GameState->NotifyLethalDefensePresentation(LethalUnits);
	}

	// Commit every stack before any presentation or effect callback can inspect the
	// board. Cards remain bottom-to-top within each stack so the former Unit is the
	// newest/top destination card, matching the existing single-stack behavior.
	for (FPreparedStackMove& PreparedMove : PreparedMoves)
	{
		PreparedMove.AfterSnapshots.Reserve(PreparedMove.StackCards.Num());
		for (const FTCGCardInstance& StackCardSnapshot : PreparedMove.StackCards)
		{
			FTCGCardInstance* Card =
				GameState->FindCardInstance(StackCardSnapshot.CardInstanceId);
			check(Card);

			const bool bWasDestroyedTop = bIsUnitDestruction
				&& StackCardSnapshot.CardInstanceId
					== PreparedMove.TopCardSnapshot.CardInstanceId;
			Card->bWasCursedWhenDestroyed =
				bWasDestroyedTop && StackCardSnapshot.bCursed;
			if (Card->bWasCursedWhenDestroyed)
			{
				Card->CurseActivatedSerial = Card->CurseActivatedSerial < MAX_int32
					? Card->CurseActivatedSerial + 1
					: MAX_int32;
			}
			Card->bCursed = false;
			Card->GrantedDeathwatchAttackBonus = 0;
			Card->GrantedDeathwatchDefenseBonus = 0;
			if (Card->bReturnToOriginalOwnerWhenLeavingField
				&& GameState->IsValidPlayerIndex(Card->OriginalOwnerPlayerIndex))
			{
				Card->OwnerPlayerIndex = Card->OriginalOwnerPlayerIndex;
				Card->bReturnToOriginalOwnerWhenLeavingField = false;
			}
			Card->Location = NewLocation;
			Card->LocationIndex =
				GameState->GetNextLocationIndex(Card->OwnerPlayerIndex, NewLocation);
			Card->LastBoardZoneId = StackCardSnapshot.ZoneId;
			Card->ZoneId = NAME_None;
			Card->StackId.Invalidate();
			Card->StackIndex = INDEX_NONE;
			Card->BurnStacks.Reset();
			Card->BurnTickSerial = 0;
			Card->LastBurnTickDamage = 0;
			Card->BurnRemainingTurns = 0;
			Card->BurnDamagePerTick = 0;
			Card->BurnAppliedPlacementStepIndex = INDEX_NONE;
			PreparedMove.AfterSnapshots.Add(Card->CardInstanceId, *Card);
		}
	}

	if (bIsUnitDestruction)
	{
		for (const FPreparedStackMove& PreparedMove : PreparedMoves)
		{
			GameState->HandleCommittedUnitDestruction(
				PreparedMove.TopCardSnapshot,
				MoveReason);
		}
	}
	GameState->RefreshContinuousCursedUnitBonuses();

	// Enqueue all movement cues before any triggered chain is allowed to resolve.
	// The caller's order is used for the two Units; each Unit still leads its own
	// material peel-away sequence.
	for (const FPreparedStackMove& PreparedMove : PreparedMoves)
	{
		for (int32 StackIndex = PreparedMove.StackCards.Num() - 1;
			StackIndex >= 0;
			--StackIndex)
		{
			const FTCGCardInstance& BeforeSnapshot =
				PreparedMove.StackCards[StackIndex];
			const FTCGCardInstance* AfterSnapshot =
				PreparedMove.AfterSnapshots.Find(BeforeSnapshot.CardInstanceId);
			if (!AfterSnapshot)
			{
				continue;
			}

			const bool bWasMaterial = BeforeSnapshot.CardInstanceId
				!= PreparedMove.TopCardSnapshot.CardInstanceId;
			GameState->NotifyCardMovementPresentation(
				BeforeSnapshot,
				*AfterSnapshot,
				MoveReason,
				bWasMaterial && NewLocation == ETCGCardLocation::Graveyard
					? ETCGCardTravelStyle::Generic
					: ETCGCardTravelStyle::Auto);
		}
	}

	const bool bBuildDestroyedMaterialResponses =
		NewLocation == ETCGCardLocation::Graveyard
		&& MoveReason != ETCGCardMoveReason::CardEffectSend;

	// Build every local trigger chain while all batch members are still at their
	// committed destination. The first stack's effects therefore cannot invalidate
	// the second stack's own/material trigger snapshot before it is constructed.
	for (FPreparedStackMove& PreparedMove : PreparedMoves)
	{
		if (NewLocation == ETCGCardLocation::Graveyard)
		{
			PreparedMove.TriggerCardIds.Reserve(PreparedMove.StackCards.Num());
			for (int32 StackIndex = PreparedMove.StackCards.Num() - 1;
				StackIndex >= 0;
				--StackIndex)
			{
				const FTCGCardInstance& StackCardSnapshot =
					PreparedMove.StackCards[StackIndex];
				PreparedMove.TriggerCardIds.Add(StackCardSnapshot.CardInstanceId);
				const bool bWasMaterial = StackCardSnapshot.CardInstanceId
					!= PreparedMove.TopCardSnapshot.CardInstanceId;
				AppendCardMovedToGraveyardEffects(
					GameState,
					StackCardSnapshot.CardInstanceId,
					ETCGCardLocation::Board,
					bWasMaterial,
					MoveReason,
					PreparedMove.TriggerChain);
			}

			const int32 MaterialResponseStartIndex =
				PreparedMove.TriggerChain.Num();
			if (bBuildDestroyedMaterialResponses)
			{
				for (int32 StackIndex = PreparedMove.StackCards.Num() - 2;
					StackIndex >= 0;
					--StackIndex)
				{
					const FTCGCardInstance& StackCardSnapshot =
						PreparedMove.StackCards[StackIndex];
					const FTCGCardInstance* MovedMaterialCard =
						GameState->FindCardInstance(StackCardSnapshot.CardInstanceId);
					if (!MovedMaterialCard
						|| MovedMaterialCard->Location != ETCGCardLocation::Graveyard)
					{
						continue;
					}

					TArray<FTCGCardEffectRef> EffectRefs;
					GameState->GetPrintedEffectRefsForCard(*MovedMaterialCard, EffectRefs);
					for (const FTCGCardEffectRef& EffectRef : EffectRefs)
					{
						if (!GameState->DoesCardEffectMatchTrigger(
							EffectRef,
							ETCGEffectTrigger::OnMaterialOfDestroyedUnit))
						{
							continue;
						}

						if (!DoesDestroyedUnitMatchTriggerFilter(
							GameState,
							PreparedMove.TopCardSnapshot,
							EffectRef.TriggerFilter,
							MovedMaterialCard->OwnerPlayerIndex,
							MovedMaterialCard->CardInstanceId))
						{
							continue;
						}

						GameState->AddCardEffectRefToChain(
							PreparedMove.TriggerChain,
							MovedMaterialCard->CardInstanceId,
							PreparedMove.TopCardSnapshot.CardInstanceId,
							EffectRef);
					}
				}
			}

			const int32 MaterialResponseCount =
				PreparedMove.TriggerChain.Num() - MaterialResponseStartIndex;
			if (MaterialResponseCount > 0)
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG Effect: Material destroyed unit responses Count=%d Destroyed=%s"),
					MaterialResponseCount,
					*PreparedMove.TopCardSnapshot.CardDefinitionId.ToString());
			}
		}
		else if (NewLocation == ETCGCardLocation::Banish)
		{
			for (int32 StackIndex = PreparedMove.StackCards.Num() - 1;
				StackIndex >= 0;
				--StackIndex)
			{
				AppendCardMovedToBanishEffects(
					GameState,
					PreparedMove.StackCards[StackIndex].CardInstanceId,
					PreparedMove.TriggerChain);
			}
		}

		// Cards borrowed from an opposing graveyard restore pile ownership as soon
		// as they leave the field, but their leave-play triggers are controlled by
		// the player who controlled the Unit at the triggering moment.
		for (FTCGEffectChainEntry& TriggerEntry : PreparedMove.TriggerChain)
		{
			const FTCGCardInstance* SourceBeforeMove =
				PreparedMove.StackCards.FindByPredicate(
					[&TriggerEntry](const FTCGCardInstance& Snapshot)
					{
						return Snapshot.CardInstanceId
							== TriggerEntry.SourceCardInstanceId;
					});
			if (SourceBeforeMove
				&& GameState->IsValidPlayerIndex(SourceBeforeMove->OwnerPlayerIndex))
			{
				TriggerEntry.ControllerPlayerIndex =
					SourceBeforeMove->OwnerPlayerIndex;
			}
		}

	}

	TArray<FTCGEffectChainEntry> CombinedMovementChain;
	TArray<FGuid> CombinedTriggerCardIds;
	TArray<FGuid> CombinedTriggerUnitIds;
	for (const FPreparedStackMove& PreparedMove : PreparedMoves)
	{
		CombinedMovementChain.Append(PreparedMove.TriggerChain);
		CombinedTriggerCardIds.Append(PreparedMove.TriggerCardIds);
		CombinedTriggerUnitIds.Add(PreparedMove.TopCardSnapshot.CardInstanceId);
	}
	TSet<FString> MovementGuardKeys;
	if (NewLocation == ETCGCardLocation::Graveyard)
	{
		AppendCardsSentToControllerGraveyardWatchers(
			GameState,
			CombinedTriggerCardIds,
			CombinedMovementChain,
			MovementGuardKeys);
		AppendCardsSentFromBoardToGraveyardEffects(
			GameState,
			CombinedTriggerCardIds,
			CombinedTriggerUnitIds,
			MoveReason,
			CombinedMovementChain,
			MovementGuardKeys);
	}
	PrepareGuardedMovementTriggerChain(
		CombinedMovementChain,
		MovementGuardKeys);

	if (OutDeferredTriggerChain)
	{
		// The battle resolver owns one shared tied-destruction ordering window. Give
		// it one already-combined direct/material/watcher movement batch without
		// resolving any member here.
		OutDeferredTriggerChain->Append(CombinedMovementChain);
		return true;
	}

	// Immediate stack moves use the same single construction window as deferred
	// tied destructions. Equal battles pass the turn player's stack first.
	ResolveGuardedMovementTriggerChain(
		GameState,
		CombinedMovementChain,
		MovementGuardKeys);

	return true;
}

bool UTCG_CardMovementService::MoveBottomOverlayToGraveyard(
	ATCG_GameState* GameState,
	const FGuid& TargetCardInstanceId,
	ETCGCardMoveReason MoveReason)
{
	if (!GameState) return false;

	FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
	if (!TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetCard->StackId.IsValid())
	{
		return false;
	}

	// The recorded identity names the Unit that was targeted, not whichever Unit
	// happens to be on the same stack when this step eventually resolves. If a
	// higher chain link covered that card, the old target is now Essence and this
	// lower link must fizzle instead of detaching from the replacement Unit.
	const FTCGCardInstance* CurrentTopCard =
		GameState->FindTopCardInStack(TargetCard->StackId);
	if (!CurrentTopCard
		|| CurrentTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	FTCGCardInstance* BottomOverlayCard = nullptr;
	for (FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board) continue;
		if (Card.StackId != TargetCard->StackId) continue;
		if (Card.CardInstanceId == TargetCard->CardInstanceId) continue;
		if (Card.StackIndex >= TargetCard->StackIndex) continue;
		if (!BottomOverlayCard || Card.StackIndex < BottomOverlayCard->StackIndex)
		{
			BottomOverlayCard = &Card;
		}
	}

	return BottomOverlayCard && MoveCardToLocation(
		GameState,
		BottomOverlayCard->CardInstanceId,
		ETCGCardLocation::Graveyard,
		MoveReason);
}

bool UTCG_CardMovementService::PlayGraveyardCardToEmptyZone(ATCG_GameState* GameState, const FGuid& CardInstanceId, FName ZoneId)
{
	if (!GameState) return false;

	FTCGCardInstance* Card = GameState->FindCardInstance(CardInstanceId);
	if (!Card || Card->Location != ETCGCardLocation::Graveyard) return false;
	if (ZoneId.IsNone()) return false;

	FGuid ExistingStackId;
	if (GameState->FindStackIdInZone(ZoneId, ExistingStackId)) return false;

	return GameState->PlaySourceCardToEmptyZone(CardInstanceId, ZoneId);
}

bool UTCG_CardMovementService::ReturnUnitStackToBottomDeckMaterialsToGraveyard(ATCG_GameState* GameState, const FGuid& TargetTopCardInstanceId)
{
	if (!GameState) return false;

	const FTCGCardInstance* TargetTopCard = GameState->FindCardInstance(TargetTopCardInstanceId);
	if (!TargetTopCard || TargetTopCard->Location != ETCGCardLocation::Board || !TargetTopCard->StackId.IsValid()) return false;
	const FTCGCardInstance* CurrentTopCard =
		GameState->FindTopCardInStack(TargetTopCard->StackId);
	if (!CurrentTopCard
		|| CurrentTopCard->CardInstanceId != TargetTopCardInstanceId)
	{
		return false;
	}

	const FGuid StackId = TargetTopCard->StackId;
	const FGuid TopCardId = TargetTopCard->CardInstanceId;

	TArray<FGuid> MaterialIds;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board) continue;
		if (Card.StackId != StackId) continue;
		if (Card.CardInstanceId == TopCardId) continue;
		if (Card.StackIndex >= TargetTopCard->StackIndex) continue;
		MaterialIds.Add(Card.CardInstanceId);
	}

	bool bMovedMaterials = true;
	for (const FGuid& MaterialId : MaterialIds)
	{
		bMovedMaterials &= MoveCardToLocation(
			GameState,
			MaterialId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect);
	}

	const bool bMovedTop = GameState->MoveCardToBottomOfDeck(TopCardId);
	return bMovedMaterials && bMovedTop;
}

bool UTCG_CardMovementService::ReturnUnitStackToHandMaterialsToGraveyard(ATCG_GameState* GameState, const FGuid& TargetTopCardInstanceId, int32& OutMaterialCount)
{
	OutMaterialCount = 0;
	if (!GameState) return false;

	const FTCGCardInstance* TargetTopCard = GameState->FindCardInstance(TargetTopCardInstanceId);
	if (!TargetTopCard || TargetTopCard->Location != ETCGCardLocation::Board || !TargetTopCard->StackId.IsValid()) return false;
	const FTCGCardInstance* CurrentTopCard =
		GameState->FindTopCardInStack(TargetTopCard->StackId);
	if (!CurrentTopCard
		|| CurrentTopCard->CardInstanceId != TargetTopCardInstanceId)
	{
		return false;
	}

	const FGuid StackId = TargetTopCard->StackId;
	const FGuid TopCardId = TargetTopCard->CardInstanceId;

	TArray<FGuid> MaterialIds;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board) continue;
		if (Card.StackId != StackId) continue;
		if (Card.CardInstanceId == TopCardId) continue;
		if (Card.StackIndex >= TargetTopCard->StackIndex) continue;
		MaterialIds.Add(Card.CardInstanceId);
	}

	OutMaterialCount = MaterialIds.Num();

	bool bMovedMaterials = true;
	for (const FGuid& MaterialId : MaterialIds)
	{
		bMovedMaterials &= MoveCardToLocation(
			GameState,
			MaterialId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect);
	}

	const bool bMovedTop = GameState->MoveCardToLocation(TopCardId, ETCGCardLocation::Hand);
	return bMovedMaterials && bMovedTop;
}

bool UTCG_CardMovementService::ResolveAttackMillTwoWaterBounceBattlingUnit(ATCG_GameState* GameState, const FGuid& SourceCardInstanceId, const FGuid& BattleTargetCardInstanceId)
{
	if (!GameState) return false;

	FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	const FTCGCardInstance* BattleTarget = GameState->FindCardInstance(BattleTargetCardInstanceId);
	if (!SourceCard || SourceCard->Location != ETCGCardLocation::Board || !SourceCard->StackId.IsValid()) return false;
	if (!BattleTarget || BattleTarget->Location != ETCGCardLocation::Board || !BattleTarget->StackId.IsValid()) return false;
	const FTCGCardInstance* CurrentSourceTop =
		GameState->FindTopCardInStack(SourceCard->StackId);
	const FTCGCardInstance* CurrentBattleTargetTop =
		GameState->FindTopCardInStack(BattleTarget->StackId);
	if (!CurrentSourceTop
		|| CurrentSourceTop->CardInstanceId != SourceCardInstanceId
		|| !CurrentBattleTargetTop
		|| CurrentBattleTargetTop->CardInstanceId != BattleTargetCardInstanceId)
	{
		return false;
	}

	if (!MoveBottomOverlayToGraveyard(GameState, SourceCardInstanceId))
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Attack mill bounce failed Source=%s Reason=NoMaterial"), *SourceCard->CardDefinitionId.ToString());
		return false;
	}

	TArray<FTCGCardInstance> DeckCards;
	GameState->GetCardsInDeck(SourceCard->OwnerPlayerIndex, DeckCards);
	if (DeckCards.Num() < 2)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Attack mill bounce failed Player=%d Reason=DeckTooSmall Cards=%d"), SourceCard->OwnerPlayerIndex, DeckCards.Num());
		return false;
	}

	const FGuid FirstMilledId = DeckCards[0].CardInstanceId;
	const FGuid SecondMilledId = DeckCards[1].CardInstanceId;
	const bool bFirstWater = DeckCards[0].Element == ETCGCardElement::Water;
	const bool bSecondWater = DeckCards[1].Element == ETCGCardElement::Water;

	TArray<FGuid> MilledCardIds;
	MilledCardIds.Reserve(2);
	MilledCardIds.Add(FirstMilledId);
	MilledCardIds.Add(SecondMilledId);
	// A two-card mill is one event. Commit both cards before building either
	// movement-trigger chain so each card can see the complete graveyard state.
	// This is required for costs such as Foamwake Martyr banishing itself plus the
	// other Water card milled in the same event.
	const bool bBothSent = MoveCardsToLocationSimultaneously(
		GameState,
		MilledCardIds,
		ETCGCardLocation::Graveyard,
		ETCGCardMoveReason::CardEffect);
	const bool bBothWater = bFirstWater && bSecondWater;
	const bool bReturnedBattleTarget = bBothSent && bBothWater && ReturnUnitStackToBottomDeckMaterialsToGraveyard(GameState, BattleTargetCardInstanceId);

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Attack mill bounce Source=%s Target=%s Sent=%s BothWater=%s ReturnedTarget=%s"),
		*SourceCard->CardDefinitionId.ToString(),
		*BattleTarget->CardDefinitionId.ToString(),
		bBothSent ? TEXT("true") : TEXT("false"),
		bBothWater ? TEXT("true") : TEXT("false"),
		bReturnedBattleTarget ? TEXT("true") : TEXT("false"));

	return bBothSent;
}
