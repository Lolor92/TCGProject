#include "GameState/TCG_BattleResolver.h"
#include "GameState/TCG_GameState.h"

namespace
{
	constexpr bool bLogBattleResolverFlow = false;

	static void ReindexEffectChain(TArray<FTCGEffectChainEntry>& Chain)
	{
		for (int32 Index = 0; Index < Chain.Num(); ++Index)
		{
			Chain[Index].ChainIndex = Index + 1;
		}
	}


static bool EffectRefHasStepForBattleResolver(const FTCGCardEffectRef& EffectRef, ETCGEffectStepType StepType)
{
for (const FTCGEffectStep& Step : EffectRef.Steps)
{
if (Step.StepType == StepType)
{
return true;
}
}

return false;
}

static bool EffectRefCanNegateOpponentAttackActivation(const FTCGCardEffectRef& EffectRef)
{
const bool bHasLegacyNegate =
EffectRefHasStepForBattleResolver(EffectRef, ETCGEffectStepType::BanishSourceNegateOpponentAttackEffectActivation);

const bool bHasGenericNegate =
EffectRefHasStepForBattleResolver(EffectRef, ETCGEffectStepType::BanishSource)
&& EffectRefHasStepForBattleResolver(EffectRef, ETCGEffectStepType::NegateActivation);

return bHasLegacyNegate || bHasGenericNegate;
}

	static int32 ResolveGraveyardNegatesForOpponentAttackEffects(ATCG_GameState* GameState, int32 AttackingPlayerIndex, TArray<FTCGEffectChainEntry>& Chain, const TArray<int32>& OpponentEffectEntryIndices)
	{
		if (!GameState || !GameState->IsValidPlayerIndex(AttackingPlayerIndex) || Chain.Num() <= 0 || OpponentEffectEntryIndices.Num() <= 0) return 0;

		TArray<FTCGCardInstance> GraveyardCards;
		GameState->GetCardsInLocation(AttackingPlayerIndex, ETCGCardLocation::Graveyard, GraveyardCards);
		if (GraveyardCards.Num() <= 0) return 0;

		TArray<int32> SortedEntryIndices = OpponentEffectEntryIndices;
		SortedEntryIndices.Sort();

		TSet<FGuid> UsedResponseCards;
		int32 NegatedCount = 0;

		for (int32 ReverseIndex = SortedEntryIndices.Num() - 1; ReverseIndex >= 0; --ReverseIndex)
		{
			const int32 ChainArrayIndex = SortedEntryIndices[ReverseIndex];
			if (!Chain.IsValidIndex(ChainArrayIndex)) continue;

			const FTCGEffectChainEntry TargetEntry = Chain[ChainArrayIndex];
			const FTCGCardInstance* TargetSourceCard = GameState->FindCardInstance(TargetEntry.SourceCardInstanceId);
			const FName TargetSourceDefinitionId = TargetSourceCard ? TargetSourceCard->CardDefinitionId : TargetEntry.SourceCardDefinitionId;

			for (const FTCGCardInstance& GraveyardCard : GraveyardCards)
			{
				if (UsedResponseCards.Contains(GraveyardCard.CardInstanceId)) continue;
				if (GraveyardCard.OwnerPlayerIndex != AttackingPlayerIndex || GraveyardCard.Location != ETCGCardLocation::Graveyard) continue;

				TArray<FTCGCardEffectRef> ResponseEffects;
				GameState->GetPrintedEffectRefsForCard(GraveyardCard, ResponseEffects);
				bool bHasNegateResponse = false;
				for (const FTCGCardEffectRef& ResponseEffect : ResponseEffects)
				{
					if (GameState->DoesCardEffectMatchTrigger(ResponseEffect, ETCGEffectTrigger::OnOpponentUnitEffectActivatedWhenYourUnitAttacks)
						&& EffectRefCanNegateOpponentAttackActivation(ResponseEffect))
					{
						bHasNegateResponse = true;
						break;
					}
				}

				if (!bHasNegateResponse) continue;

				const FName ResponseDefinitionId = GraveyardCard.CardDefinitionId;
				const bool bBanishedResponse = GameState->MoveCardToLocation(GraveyardCard.CardInstanceId, ETCGCardLocation::Banish);
				if (!bBanishedResponse) continue;

				Chain.RemoveAt(ChainArrayIndex);
				UsedResponseCards.Add(GraveyardCard.CardInstanceId);
				NegatedCount++;

				UE_LOG(LogTemp, Warning,
					TEXT("TCG Battle: Graveyard negate Player=%d Source=%s Negated=%s"),
					AttackingPlayerIndex,
					*ResponseDefinitionId.ToString(),
					TargetSourceDefinitionId.IsNone() ? TEXT("None") : *TargetSourceDefinitionId.ToString());
				break;
			}
		}

		if (NegatedCount > 0)
		{
			ReindexEffectChain(Chain);
		}

		return NegatedCount;
	}

	static void BuildDestroyedUnitHandResponseChain(
		ATCG_GameState* GameState,
		int32 DestroyedUnitOwnerPlayerIndex,
		const FGuid& DestroyerCardInstanceId,
		TArray<FTCGEffectChainEntry>& OutChain)
	{
		if (!GameState || !GameState->IsValidPlayerIndex(DestroyedUnitOwnerPlayerIndex) || !DestroyerCardInstanceId.IsValid()) return;

		const FTCGCardInstance* DestroyerCard = GameState->FindCardInstance(DestroyerCardInstanceId);
		if (!DestroyerCard) return;

		TArray<FTCGCardInstance> HandCards;
		GameState->GetCardsInHand(DestroyedUnitOwnerPlayerIndex, HandCards);
		if (HandCards.Num() <= 0) return;

		for (const FTCGCardInstance& HandCard : HandCards)
		{
			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnYourUnitDestroyedByBattle))
				{
					GameState->AddCardEffectRefToChain(OutChain, HandCard.CardInstanceId, DestroyerCardInstanceId, EffectRef);
				}
			}
		}
	}

	static void BuildAnyUnitDestroyedByBattleHandResponseChain(
		ATCG_GameState* GameState,
		const FTCGCardInstance& DestroyedUnitSnapshot,
		TArray<FTCGEffectChainEntry>& OutChain)
	{
		if (!GameState)
		{
			return;
		}

		for (const FTCGCardInstance& HandCard : GameState->MatchCards)
		{
			if (HandCard.Location != ETCGCardLocation::Hand)
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				if (!GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnAnyUnitDestroyedByBattle)
					|| !GameState->IsCardEligibleForEffectTarget(
						DestroyedUnitSnapshot,
						EffectRef.TriggerFilter,
						HandCard.OwnerPlayerIndex,
						HandCard.CardInstanceId))
				{
					continue;
				}

				GameState->AddCardEffectRefToChain(
					OutChain,
					HandCard.CardInstanceId,
					DestroyedUnitSnapshot.CardInstanceId,
					EffectRef);
			}
		}
	}

	static void BuildAlliedFireUnitAttackedHandResponseChain(
		ATCG_GameState* GameState,
		const FTCGCardInstance& DefenderCard,
		const FGuid& AttackerCardInstanceId,
		TArray<FTCGEffectChainEntry>& OutChain,
		TArray<int32>& OutResponseEntryIndices)
	{
		if (!GameState
			|| DefenderCard.Element != ETCGCardElement::Fire
			|| !GameState->IsValidPlayerIndex(DefenderCard.OwnerPlayerIndex))
		{
			return;
		}

		TArray<FTCGCardInstance> HandCards;
		GameState->GetCardsInHand(DefenderCard.OwnerPlayerIndex, HandCards);
		for (const FTCGCardInstance& HandCard : HandCards)
		{
			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				if (!GameState->DoesCardEffectMatchTrigger(
						EffectRef,
						ETCGEffectTrigger::OnAlliedFireUnitAttacked))
				{
					continue;
				}

				const int32 BeforeChainCount = OutChain.Num();
				if (GameState->AddCardEffectRefToChain(
						OutChain,
						HandCard.CardInstanceId,
						AttackerCardInstanceId,
						EffectRef)
					&& OutChain.Num() > BeforeChainCount)
				{
					OutResponseEntryIndices.Add(OutChain.Num() - 1);
				}
			}
		}
	}

	static bool FindFieldControllerAndIndex(
		const FName ZoneId,
		int32& OutPlayerIndex,
		int32& OutFieldIndex)
	{
		OutPlayerIndex = INDEX_NONE;
		OutFieldIndex = INDEX_NONE;

		for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
		{
			for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
			{
				if (ZoneId == ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex))
				{
					OutPlayerIndex = PlayerIndex;
					OutFieldIndex = FieldIndex;
					return true;
				}
			}
		}

		return false;
	}

	static const FTCGCardInstance* FindExpectedTopBattleCard(
		const ATCG_GameState* GameState,
		const FName ZoneId,
		const FGuid& ExpectedCardInstanceId)
	{
		if (!GameState || ZoneId.IsNone() || !ExpectedCardInstanceId.IsValid())
		{
			return nullptr;
		}

		const FTCGCardInstance* TopCard = GameState->FindTopCardInZone(ZoneId);
		return TopCard
			&& TopCard->Location == ETCGCardLocation::Board
			&& TopCard->CardInstanceId == ExpectedCardInstanceId
			? TopCard
			: nullptr;
	}

	static void PopulateBattleCueFlags(
		const ATCG_GameState* GameState,
		const FTCGCardInstance& AttackerCard,
		const FTCGCardInstance& DefenderCard,
		FTCGBattlePresentationEvent& OutEvent)
	{
		TArray<FGuid> AttackerEffectSourceIds;
		TArray<FTCGCardEffectRef> AttackerEffectRefs;
		GameState->GetInheritedEffectRefsForUnit(
			AttackerCard.CardInstanceId,
			AttackerEffectSourceIds,
			AttackerEffectRefs);
		for (const FTCGCardEffectRef& EffectRef : AttackerEffectRefs)
		{
			if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnAttack))
			{
				OutEvent.bAttackerEffectCue = true;
				break;
			}
		}

		TArray<FGuid> DefenderEffectSourceIds;
		TArray<FTCGCardEffectRef> DefenderEffectRefs;
		GameState->GetInheritedEffectRefsForUnit(
			DefenderCard.CardInstanceId,
			DefenderEffectSourceIds,
			DefenderEffectRefs);
		for (const FTCGCardEffectRef& EffectRef : DefenderEffectRefs)
		{
			if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnOpponentAttack))
			{
				OutEvent.bDefenderResponseCue = true;
				break;
			}
		}
	}

	static void PrepareSimultaneousTriggerBatch(
		TArray<FTCGEffectChainEntry>& Chain,
		int32 TurnPlayerIndex)
	{
		TArray<FTCGEffectChainEntry> TurnPlayerEntries;
		TArray<FTCGEffectChainEntry> NonTurnPlayerEntries;
		TArray<FTCGEffectChainEntry> OtherEntries;
		for (FTCGEffectChainEntry& Entry : Chain)
		{
			if (Entry.ControllerPlayerIndex == TurnPlayerIndex)
			{
				TurnPlayerEntries.Add(MoveTemp(Entry));
			}
			else if (Entry.ControllerPlayerIndex == 1 - TurnPlayerIndex)
			{
				NonTurnPlayerEntries.Add(MoveTemp(Entry));
			}
			else
			{
				OtherEntries.Add(MoveTemp(Entry));
			}
		}
		Chain = MoveTemp(TurnPlayerEntries);
		Chain.Append(MoveTemp(NonTurnPlayerEntries));
		Chain.Append(MoveTemp(OtherEntries));

		TArray<FTCGEffectChainEntry> MandatoryEntries;
		TArray<FTCGEffectChainEntry> OptionalEntries;
		MandatoryEntries.Reserve(Chain.Num());
		OptionalEntries.Reserve(Chain.Num());

		for (FTCGEffectChainEntry& Entry : Chain)
		{
			if (Entry.EffectRef.bOptional && !Entry.bOptionalAcceptanceProcessed)
			{
				OptionalEntries.Add(MoveTemp(Entry));
			}
			else
			{
				MandatoryEntries.Add(MoveTemp(Entry));
			}
		}

		Chain = MoveTemp(MandatoryEntries);
		Chain.Append(MoveTemp(OptionalEntries));
		for (int32 EntryIndex = 0; EntryIndex < Chain.Num(); ++EntryIndex)
		{
			FTCGEffectChainEntry& Entry = Chain[EntryIndex];
			Entry.ChainIndex = EntryIndex + 1;
			Entry.bIsSimultaneousTriggerBatchEntry = true;
			Entry.bSimultaneousTriggerBatchFinalized = false;
		}
	}

	struct FDestroyedCardOwnTriggerSnapshot
	{
		FGuid DestroyedCardInstanceId;
		FGuid DestroyerCardInstanceId;
		FName FormerSourceZoneId = NAME_None;
		TArray<FGuid> EffectSourceCardInstanceIds;
		TArray<FTCGCardEffectRef> EffectRefs;
	};

	static void CaptureDestroyedCardOwnTriggers(
		ATCG_GameState* GameState,
		const FGuid& DestroyedCardInstanceId,
		const FGuid& DestroyerCardInstanceId,
		FDestroyedCardOwnTriggerSnapshot& OutSnapshot)
	{
		OutSnapshot = FDestroyedCardOwnTriggerSnapshot();
		if (!GameState || !DestroyedCardInstanceId.IsValid() || !DestroyerCardInstanceId.IsValid())
		{
			return;
		}

		const FTCGCardInstance* DestroyedCard = GameState->FindCardInstance(DestroyedCardInstanceId);
		if (!DestroyedCard)
		{
			return;
		}

		OutSnapshot.DestroyedCardInstanceId = DestroyedCardInstanceId;
		OutSnapshot.DestroyerCardInstanceId = DestroyerCardInstanceId;
		OutSnapshot.FormerSourceZoneId = DestroyedCard->ZoneId;
		GameState->GetInheritedEffectRefsForUnit(
			DestroyedCardInstanceId,
			OutSnapshot.EffectSourceCardInstanceIds,
			OutSnapshot.EffectRefs);
	}

	static void BuildDestroyedCardOwnTriggerChain(
		ATCG_GameState* GameState,
		const FDestroyedCardOwnTriggerSnapshot& Snapshot,
		TArray<FTCGEffectChainEntry>& OutChain)
	{
		if (!GameState
			|| !Snapshot.DestroyedCardInstanceId.IsValid()
			|| !Snapshot.DestroyerCardInstanceId.IsValid()
			|| Snapshot.EffectSourceCardInstanceIds.Num() != Snapshot.EffectRefs.Num())
		{
			return;
		}

		for (int32 EffectIndex = 0; EffectIndex < Snapshot.EffectRefs.Num(); ++EffectIndex)
		{
			const FTCGCardEffectRef& EffectRef = Snapshot.EffectRefs[EffectIndex];
			if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnDestroyed)
				|| GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnDestroyedByBattle))
			{
				const int32 FirstAddedEntryIndex = OutChain.Num();
				const bool bAdded = GameState->AddCardEffectRefToChain(
					OutChain,
					Snapshot.EffectSourceCardInstanceIds[EffectIndex],
					Snapshot.DestroyerCardInstanceId,
					EffectRef);
				if (!bAdded)
				{
					continue;
				}

				// The link is created after the source reaches its trigger destination,
				// but field-relative resolution still belongs to the destroyed Unit's lane.
				for (int32 EntryIndex = FirstAddedEntryIndex;
					EntryIndex < OutChain.Num();
					++EntryIndex)
				{
					OutChain[EntryIndex].SourceZoneIdAtActivation =
						Snapshot.FormerSourceZoneId;
				}
			}
		}
	}

	static void BuildDestroyedUnitByBattleTriggerChain(
		ATCG_GameState* GameState,
		const FGuid& DestroyedCardInstanceId,
		const TArray<FGuid>& EffectSourceCardInstanceIds,
		const TArray<FTCGCardEffectRef>& EffectRefs,
		TArray<FTCGEffectChainEntry>& OutChain)
	{
		if (!GameState
			|| !DestroyedCardInstanceId.IsValid()
			|| EffectSourceCardInstanceIds.Num() != EffectRefs.Num())
		{
			return;
		}

		for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
		{
			const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
			if (GameState->DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnDestroyedUnitByBattle))
			{
				GameState->AddCardEffectRefToChain(
					OutChain,
					EffectSourceCardInstanceIds[EffectIndex],
					DestroyedCardInstanceId,
					EffectRef);
			}
		}
	}

}

bool UTCG_BattleResolver::BuildBattleDeclaration(
	const ATCG_GameState* GameState,
	int32 FieldIndex,
	FTCGBattlePresentationEvent& OutEvent)
{
	OutEvent = FTCGBattlePresentationEvent();
	if (!GameState || FieldIndex < 0 || FieldIndex >= ATCG_GameState::FieldZoneCount)
	{
		return false;
	}

	const int32 AttackerPlayerIndex = GameState->GetBattleStepPlayer();
	if (!GameState->IsValidPlayerIndex(AttackerPlayerIndex))
	{
		return false;
	}
	const FName AttackerZoneId = ATCG_GameState::GetFieldZoneId(AttackerPlayerIndex, FieldIndex);
	const FTCGCardInstance* AttackerCard = GameState->FindTopCardInZone(AttackerZoneId);
	if (!AttackerCard)
	{
		return false;
	}

	TArray<FGuid> LegalTargetCardInstanceIds;
	GameState->GetLegalBattleTargetsForAttacker(
		AttackerPlayerIndex,
		AttackerCard->CardInstanceId,
		LegalTargetCardInstanceIds);
	if (LegalTargetCardInstanceIds.IsEmpty())
	{
		return false;
	}

	return BuildBattleDeclaration(
		GameState,
		AttackerCard->CardInstanceId,
		LegalTargetCardInstanceIds[0],
		OutEvent);
}

bool UTCG_BattleResolver::BuildBattleDeclaration(
	const ATCG_GameState* GameState,
	const FGuid& AttackerCardInstanceId,
	const FGuid& DefenderCardInstanceId,
	FTCGBattlePresentationEvent& OutEvent)
{
	OutEvent = FTCGBattlePresentationEvent();
	if (!GameState
		|| !AttackerCardInstanceId.IsValid()
		|| !DefenderCardInstanceId.IsValid()
		|| AttackerCardInstanceId == DefenderCardInstanceId)
	{
		return false;
	}

	const FTCGCardInstance* AttackerCard = GameState->FindCardInstance(AttackerCardInstanceId);
	const FTCGCardInstance* DefenderCard = GameState->FindCardInstance(DefenderCardInstanceId);
	if (!AttackerCard
		|| AttackerCard->Location != ETCGCardLocation::Board
		|| !DefenderCard
		|| DefenderCard->Location != ETCGCardLocation::Board)
	{
		return false;
	}

	int32 AttackerPlayerIndex = INDEX_NONE;
	int32 AttackerFieldIndex = INDEX_NONE;
	int32 DefenderPlayerIndex = INDEX_NONE;
	int32 DefenderFieldIndex = INDEX_NONE;
	if (!FindFieldControllerAndIndex(AttackerCard->ZoneId, AttackerPlayerIndex, AttackerFieldIndex)
		|| !FindFieldControllerAndIndex(DefenderCard->ZoneId, DefenderPlayerIndex, DefenderFieldIndex)
		|| DefenderFieldIndex < 0
		|| AttackerPlayerIndex == DefenderPlayerIndex)
	{
		return false;
	}

	const FTCGCardInstance* AttackerTopCard = GameState->FindTopCardInZone(AttackerCard->ZoneId);
	const FTCGCardInstance* DefenderTopCard = GameState->FindTopCardInZone(DefenderCard->ZoneId);
	if (!AttackerTopCard
		|| AttackerTopCard->CardInstanceId != AttackerCardInstanceId
		|| !DefenderTopCard
		|| DefenderTopCard->CardInstanceId != DefenderCardInstanceId)
	{
		return false;
	}

	TArray<FGuid> LegalTargetCardInstanceIds;
	GameState->GetLegalBattleTargetsForAttacker(
		AttackerPlayerIndex,
		AttackerCardInstanceId,
		LegalTargetCardInstanceIds);
	if (!LegalTargetCardInstanceIds.Contains(DefenderCardInstanceId))
	{
		return false;
	}

	OutEvent.FieldIndex = AttackerFieldIndex;
	OutEvent.AttackerPlayerIndex = AttackerPlayerIndex;
	OutEvent.AttackerCardInstanceId = AttackerCardInstanceId;
	OutEvent.DefenderCardInstanceId = DefenderCardInstanceId;
	OutEvent.AttackerZoneId = AttackerCard->ZoneId;
	OutEvent.DefenderZoneId = DefenderCard->ZoneId;
	PopulateBattleCueFlags(GameState, *AttackerCard, *DefenderCard, OutEvent);
	return true;
}

bool UTCG_BattleResolver::ResolveBattleDeclaration(
	ATCG_GameState* GameState,
	const FTCGBattlePresentationEvent& Event)
{
	if (!GameState)
	{
		return false;
	}

	auto FinishDeclaration = [GameState](const bool bResult)
	{
		// A resumed effect may have moved or covered a combatant before this
		// function reaches the ordinary resume-consumption point. Never let that
		// stale marker make the next declaration skip its attack-trigger window.
		GameState->ConsumeBattleDeclarationComparisonResume();
		GameState->EndBattleDeclarationContext();
		return bResult;
	};

	if (Event.FieldIndex < 0
		|| Event.FieldIndex >= ATCG_GameState::FieldZoneCount
		|| !GameState->IsValidPlayerIndex(Event.AttackerPlayerIndex)
		|| Event.AttackerZoneId.IsNone()
		|| Event.DefenderZoneId.IsNone())
	{
		return FinishDeclaration(false);
	}

	const FTCGCardInstance* AttackerCard =
		GameState->FindTopCardInZone(Event.AttackerZoneId);
	const FTCGCardInstance* DefenderCard =
		GameState->FindTopCardInZone(Event.DefenderZoneId);
	if (!AttackerCard
		|| AttackerCard->CardInstanceId != Event.AttackerCardInstanceId
		|| !DefenderCard
		|| DefenderCard->CardInstanceId != Event.DefenderCardInstanceId)
	{
		return FinishDeclaration(false);
	}

	int32 AttackerPlayerIndex = INDEX_NONE;
	int32 AttackerFieldIndex = INDEX_NONE;
	int32 DefenderPlayerIndex = INDEX_NONE;
	int32 DefenderFieldIndex = INDEX_NONE;
	if (!FindFieldControllerAndIndex(
			Event.AttackerZoneId,
			AttackerPlayerIndex,
			AttackerFieldIndex)
		|| !FindFieldControllerAndIndex(
			Event.DefenderZoneId,
			DefenderPlayerIndex,
			DefenderFieldIndex)
		|| AttackerPlayerIndex != Event.AttackerPlayerIndex
		|| AttackerFieldIndex != Event.FieldIndex
		|| DefenderFieldIndex < 0
		|| DefenderPlayerIndex == AttackerPlayerIndex)
	{
		return FinishDeclaration(false);
	}

	const FGuid AttackerCardId = AttackerCard->CardInstanceId;
	const FGuid DefenderCardId = DefenderCard->CardInstanceId;

	bool bAttackChainResolved = false;
	const bool bResumeAfterAttackEffects =
		GameState->ConsumeBattleDeclarationComparisonResume();
	if (!bResumeAfterAttackEffects)
	{
		GameState->BeginBattleDestructionReplacementSequence();
		GameState->BeginBattleDeclarationContext(
			AttackerCardId,
			DefenderCardId);

		TArray<FTCGEffectChainEntry> AttackChain;
		TArray<FGuid> AttackEffectSourceIds;
		TArray<FTCGCardEffectRef> AttackEffectRefs;
		GameState->GetInheritedEffectRefsForUnit(
			AttackerCardId,
			AttackEffectSourceIds,
			AttackEffectRefs);
		for (int32 EffectIndex = 0; EffectIndex < AttackEffectRefs.Num(); ++EffectIndex)
		{
			const FTCGCardEffectRef& EffectRef = AttackEffectRefs[EffectIndex];
			if (GameState->DoesCardEffectMatchTrigger(
				EffectRef,
				ETCGEffectTrigger::OnAttack))
			{
				GameState->AddCardEffectRefToChain(
					AttackChain,
					AttackEffectSourceIds[EffectIndex],
					DefenderCardId,
					EffectRef);
			}
		}

		TArray<int32> OpponentAttackEffectEntryIndices;
		TArray<FGuid> DefenderEffectSourceIds;
		TArray<FTCGCardEffectRef> DefenderEffectRefs;
		GameState->GetInheritedEffectRefsForUnit(
			DefenderCardId,
			DefenderEffectSourceIds,
			DefenderEffectRefs);
		for (int32 EffectIndex = 0; EffectIndex < DefenderEffectRefs.Num(); ++EffectIndex)
		{
			const FTCGCardEffectRef& EffectRef = DefenderEffectRefs[EffectIndex];
			if (GameState->DoesCardEffectMatchTrigger(
				EffectRef,
				ETCGEffectTrigger::OnOpponentAttack))
			{
				const int32 BeforeChainCount = AttackChain.Num();
				if (GameState->AddCardEffectRefToChain(
						AttackChain,
						DefenderEffectSourceIds[EffectIndex],
						AttackerCardId,
						EffectRef)
					&& AttackChain.Num() > BeforeChainCount)
				{
					OpponentAttackEffectEntryIndices.Add(
						AttackChain.Num() - 1);
				}
			}
		}

		BuildAlliedFireUnitAttackedHandResponseChain(
			GameState,
			*DefenderCard,
			AttackerCardId,
			AttackChain,
			OpponentAttackEffectEntryIndices);

		ResolveGraveyardNegatesForOpponentAttackEffects(
			GameState,
			AttackerPlayerIndex,
			AttackChain,
			OpponentAttackEffectEntryIndices);
		PrepareSimultaneousTriggerBatch(
			AttackChain,
			GameState->IsValidPlayerIndex(GameState->CurrentTurnPlayerIndex)
				? GameState->CurrentTurnPlayerIndex
				: AttackerPlayerIndex);
		bAttackChainResolved = GameState->ResolveEffectChain(AttackChain);
		if (GameState->HasAnyPendingEffectChoice())
		{
			GameState->MarkBattleDeclarationPausedBeforeComparison();
			return false;
		}
	}
	else if (!GameState->IsActiveBattleDeclaration(
		AttackerCardId,
		DefenderCardId))
	{
		return FinishDeclaration(false);
	}

	if (GameState->IsActiveBattleDeclarationNegated())
	{
		if (bLogBattleResolverFlow)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Debug: Battle declaration negated Attacker=%s Defender=%s"),
				*AttackerCardId.ToString(),
				*DefenderCardId.ToString());
		}
		return FinishDeclaration(true);
	}

	const FTCGCardInstance* AttackerAfterAttackEffects =
		FindExpectedTopBattleCard(
			GameState,
			Event.AttackerZoneId,
			AttackerCardId);
	const FTCGCardInstance* DefenderAfterAttackEffects =
		FindExpectedTopBattleCard(
			GameState,
			Event.DefenderZoneId,
			DefenderCardId);
	if (!AttackerAfterAttackEffects || !DefenderAfterAttackEffects)
	{
		if (bLogBattleResolverFlow)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Debug: Battle damage skipped Field=%d Attacker=P%d OnAttackResolved=%s Reason=CombatantMovedOrCovered"),
				Event.FieldIndex,
				AttackerPlayerIndex,
				bAttackChainResolved ? TEXT("true") : TEXT("false"));
		}
		return FinishDeclaration(true);
	}

	const bool bRetaliationPrevented =
		GameState->IsRetaliationPreventedForActiveBattleDeclaration();
	int32 LockedAttackerDamage = 0;
	int32 LockedDefenderRetaliationDamage = 0;
	int32 LockedAttackerDefenseBeforeDamage = 0;
	int32 LockedDefenderDefenseBeforeDamage = 0;
	if (!GameState->GetLockedActiveBattleDamage(
			LockedAttackerDamage,
			LockedDefenderRetaliationDamage,
			LockedAttackerDefenseBeforeDamage,
			LockedDefenderDefenseBeforeDamage))
	{
		LockedAttackerDamage =
			FMath::Max(0, GameState->GetFinalAttack(AttackerCardId));
		LockedDefenderRetaliationDamage = bRetaliationPrevented
			? 0
			: FMath::Max(0, GameState->GetFinalAttack(DefenderCardId));
		LockedAttackerDefenseBeforeDamage =
			FMath::Max(0, AttackerAfterAttackEffects->CurrentDefense);
		LockedDefenderDefenseBeforeDamage =
			FMath::Max(0, DefenderAfterAttackEffects->CurrentDefense);
		GameState->LockActiveBattleDamage(
			LockedAttackerDamage,
			LockedDefenderRetaliationDamage,
			LockedAttackerDefenseBeforeDamage,
			LockedDefenderDefenseBeforeDamage);
	}

	const int64 LockedProjectedAttackerDefense =
		static_cast<int64>(LockedAttackerDefenseBeforeDamage)
		- static_cast<int64>(LockedDefenderRetaliationDamage);
	const int64 LockedProjectedDefenderDefense =
		static_cast<int64>(LockedDefenderDefenseBeforeDamage)
		- static_cast<int64>(LockedAttackerDamage);
	bool bAttackerDestructionPrevented = false;
	bool bDefenderDestructionPrevented = false;

	// Replacement attempts are serialized because an optional effect may suspend
	// the declaration. No DEF is changed until both lethal candidates have either
	// completed or declined their replacement window. Both damage amounts and both
	// pre-damage DEF values stay locked across every suspended replacement choice.
	if (LockedProjectedAttackerDefense <= 0)
	{
		bAttackerDestructionPrevented =
			GameState->TryResolveWouldBeDestroyedByBattle(
				AttackerCardId,
				DefenderCardId);
		if (GameState->HasAnyPendingEffectChoice())
		{
			GameState->MarkBattleDeclarationPausedBeforeComparison();
			return false;
		}
		if (!FindExpectedTopBattleCard(
				GameState,
				Event.AttackerZoneId,
				AttackerCardId)
			|| !FindExpectedTopBattleCard(
				GameState,
				Event.DefenderZoneId,
				DefenderCardId))
		{
			return FinishDeclaration(true);
		}
	}

	if (LockedProjectedDefenderDefense <= 0)
	{
		bDefenderDestructionPrevented =
			GameState->TryResolveWouldBeDestroyedByBattle(
				DefenderCardId,
				AttackerCardId);
		if (GameState->HasAnyPendingEffectChoice())
		{
			GameState->MarkBattleDeclarationPausedBeforeComparison();
			return false;
		}
		if (!FindExpectedTopBattleCard(
				GameState,
				Event.AttackerZoneId,
				AttackerCardId)
			|| !FindExpectedTopBattleCard(
				GameState,
				Event.DefenderZoneId,
				DefenderCardId))
		{
			return FinishDeclaration(true);
		}
	}

	const FTCGCardInstance* AttackerAfterReplacement =
		FindExpectedTopBattleCard(
			GameState,
			Event.AttackerZoneId,
			AttackerCardId);
	const FTCGCardInstance* DefenderAfterReplacement =
		FindExpectedTopBattleCard(
			GameState,
			Event.DefenderZoneId,
			DefenderCardId);
	if (!AttackerAfterReplacement || !DefenderAfterReplacement)
	{
		return FinishDeclaration(true);
	}

	const bool bDestroyAttacker =
		LockedProjectedAttackerDefense <= 0
		&& !bAttackerDestructionPrevented;
	const bool bDestroyDefender =
		LockedProjectedDefenderDefense <= 0
		&& !bDefenderDestructionPrevented;

	FTCGCardInstance* MutableAttacker =
		GameState->FindCardInstance(AttackerCardId);
	FTCGCardInstance* MutableDefender =
		GameState->FindCardInstance(DefenderCardId);
	if (!MutableAttacker || !MutableDefender)
	{
		return FinishDeclaration(true);
	}

	const int32 ResolvedAttackerDefense = LockedProjectedAttackerDefense > 0
		? static_cast<int32>(LockedProjectedAttackerDefense)
		: (bAttackerDestructionPrevented ? 1 : 0);
	const int32 ResolvedDefenderDefense = LockedProjectedDefenderDefense > 0
		? static_cast<int32>(LockedProjectedDefenderDefense)
		: (bDefenderDestructionPrevented ? 1 : 0);
	const bool bAttackerDefenseChanged =
		ResolvedAttackerDefense != LockedAttackerDefenseBeforeDamage;
	const bool bDefenderDefenseChanged =
		ResolvedDefenderDefense != LockedDefenderDefenseBeforeDamage;

	if (bAttackerDefenseChanged)
	{
		GameState->StageLethalDefensePresentationPreviousValue(
			AttackerCardId,
			LockedAttackerDefenseBeforeDamage);
	}
	if (bDefenderDefenseChanged)
	{
		GameState->StageLethalDefensePresentationPreviousValue(
			DefenderCardId,
			LockedDefenderDefenseBeforeDamage);
	}

	// These assignments have no callbacks between them: both sides observe one
	// simultaneous damage transaction.
	MutableAttacker->CurrentDefense = ResolvedAttackerDefense;
	MutableDefender->CurrentDefense = ResolvedDefenderDefense;

	// Immediate damage-response passives witness the simultaneous damage commit
	// before either lethal Unit moves. Retaliation prevented means the attacker
	// took no damage and therefore produces no response trigger.
	if (LockedDefenderRetaliationDamage > 0)
	{
		GameState->ApplyDamageResponsePassives(
			AttackerCardId,
			DefenderCardId);
	}
	if (LockedAttackerDamage > 0)
	{
		GameState->ApplyDamageResponsePassives(
			DefenderCardId,
			AttackerCardId);
	}

	const FTCGCardInstance AttackerResolvedSnapshot = *MutableAttacker;
	const FTCGCardInstance DefenderResolvedSnapshot = *MutableDefender;
	const FGuid AttackerStackId = MutableAttacker->StackId;
	const FGuid DefenderStackId = MutableDefender->StackId;
	GameState->EndBattleDeclarationContext();

	TArray<FTCGCardInstance> ChangedDefenseSnapshots;
	if (bAttackerDefenseChanged)
	{
		ChangedDefenseSnapshots.Add(AttackerResolvedSnapshot);
	}
	if (bDefenderDefenseChanged)
	{
		ChangedDefenseSnapshots.Add(DefenderResolvedSnapshot);
	}
	GameState->NotifyDefenseStatChangePresentation(
		ChangedDefenseSnapshots,
		true,
		false,
		nullptr);

	if (!bDestroyAttacker && !bDestroyDefender)
	{
		if (bLogBattleResolverFlow)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Debug: Battle damage Field=%d Attacker=P%d ATK=%d DefenderATK=%d AttackerDEF=%d DefenderDEF=%d RetaliationPrevented=%s"),
				Event.FieldIndex,
				AttackerPlayerIndex,
				LockedAttackerDamage,
				LockedDefenderRetaliationDamage,
				MutableAttacker->CurrentDefense,
				MutableDefender->CurrentDefense,
				bRetaliationPrevented ? TEXT("true") : TEXT("false"));
		}
		return true;
	}

	// Watchers already in the graveyard or hand must be captured before the newly
	// destroyed stacks arrive, otherwise a destroyed card could incorrectly answer
	// its own destruction event.
	TArray<FTCGEffectChainEntry> GraveyardResponseChain;
	TArray<FTCGEffectChainEntry> HandResponseChain;
	TArray<FTCGEffectChainEntry> AnyDestroyedBattleResponseChain;
	auto BuildPreMoveResponses = [&](
		const FTCGCardInstance& DestroyedSnapshot,
		const int32 DestroyedOwnerPlayerIndex,
		const FGuid& DestroyerCardInstanceId)
	{
		GameState->BuildYourUnitDestroyedGraveyardResponseChain(
			DestroyedOwnerPlayerIndex,
			DestroyedSnapshot.CardInstanceId,
			GraveyardResponseChain);
		BuildDestroyedUnitHandResponseChain(
			GameState,
			DestroyedOwnerPlayerIndex,
			DestroyerCardInstanceId,
			HandResponseChain);
		BuildAnyUnitDestroyedByBattleHandResponseChain(
			GameState,
			DestroyedSnapshot,
			AnyDestroyedBattleResponseChain);
	};
	if (bDestroyAttacker)
	{
		BuildPreMoveResponses(
			AttackerResolvedSnapshot,
			AttackerPlayerIndex,
			DefenderCardId);
	}
	if (bDestroyDefender)
	{
		BuildPreMoveResponses(
			DefenderResolvedSnapshot,
			DefenderPlayerIndex,
			AttackerCardId);
	}

	TArray<FGuid> OrderedDestroyedStackIds;
	if (bDestroyAttacker)
	{
		OrderedDestroyedStackIds.Add(AttackerStackId);
	}
	if (bDestroyDefender)
	{
		OrderedDestroyedStackIds.Add(DefenderStackId);
	}

	TArray<FTCGEffectChainEntry> MovementTriggerChain;
	FDestroyedCardOwnTriggerSnapshot AttackerDestroyedOwnTriggerSnapshot;
	if (bDestroyAttacker)
	{
		CaptureDestroyedCardOwnTriggers(
			GameState,
			AttackerCardId,
			DefenderCardId,
			AttackerDestroyedOwnTriggerSnapshot);
	}
	FDestroyedCardOwnTriggerSnapshot DefenderDestroyedOwnTriggerSnapshot;
	if (bDestroyDefender)
	{
		CaptureDestroyedCardOwnTriggers(
			GameState,
			DefenderCardId,
			AttackerCardId,
			DefenderDestroyedOwnTriggerSnapshot);
	}

	// A destroyer earns this event before simultaneous movement. Snapshot every
	// inherited physical effect source now so a mutually destroyed stack keeps the
	// trigger even after both the active card and its Essence enter the graveyard.
	TArray<FGuid> AttackerDestroyerEffectSourceIds;
	TArray<FTCGCardEffectRef> AttackerDestroyerEffectRefs;
	if (bDestroyDefender)
	{
		GameState->GetInheritedEffectRefsForUnit(
			AttackerCardId,
			AttackerDestroyerEffectSourceIds,
			AttackerDestroyerEffectRefs);
	}
	TArray<FGuid> DefenderDestroyerEffectSourceIds;
	TArray<FTCGCardEffectRef> DefenderDestroyerEffectRefs;
	if (bDestroyAttacker)
	{
		GameState->GetInheritedEffectRefsForUnit(
			DefenderCardId,
			DefenderDestroyerEffectSourceIds,
			DefenderDestroyerEffectRefs);
	}

	if (!GameState->MoveStacksToLocationSimultaneously(
			OrderedDestroyedStackIds,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::BattleDestruction,
			&MovementTriggerChain,
			true))
	{
		if (bDestroyAttacker)
		{
			GameState->ClearLethalDefensePresentationPreviousValue(AttackerCardId);
		}
		if (bDestroyDefender)
		{
			GameState->ClearLethalDefensePresentationPreviousValue(DefenderCardId);
		}
		UE_LOG(LogTemp, Error,
			TEXT("TCG Battle: Failed atomic destruction move Field=%d Stacks=%d"),
			Event.FieldIndex,
			OrderedDestroyedStackIds.Num());
		return true;
	}

	// Build source-owned destruction and destroyer triggers after the move so each
	// chain entry snapshots its actual post-transaction location. A Unit that also
	// died to retaliation still receives the destroyer trigger it earned.
	TArray<FTCGEffectChainEntry> DestroyedCardOwnChain;
	TArray<FTCGEffectChainEntry> DestroyerTriggerChain;
	if (bDestroyAttacker)
	{
		BuildDestroyedCardOwnTriggerChain(
			GameState,
			AttackerDestroyedOwnTriggerSnapshot,
			DestroyedCardOwnChain);
		GameState->AppendGrantedOnDeathEffects(
			AttackerCardId,
			DestroyedCardOwnChain);
		BuildDestroyedUnitByBattleTriggerChain(
			GameState,
			AttackerCardId,
			DefenderDestroyerEffectSourceIds,
			DefenderDestroyerEffectRefs,
			DestroyerTriggerChain);
	}
	if (bDestroyDefender)
	{
		BuildDestroyedCardOwnTriggerChain(
			GameState,
			DefenderDestroyedOwnTriggerSnapshot,
			DestroyedCardOwnChain);
		GameState->AppendGrantedOnDeathEffects(
			DefenderCardId,
			DestroyedCardOwnChain);
		BuildDestroyedUnitByBattleTriggerChain(
			GameState,
			DefenderCardId,
			AttackerDestroyerEffectSourceIds,
			AttackerDestroyerEffectRefs,
			DestroyerTriggerChain);
	}

	// Resolve the complete destruction event through one simultaneous APNAP batch.
	// Construction is the reverse of the ordinary resolution order because chains
	// resolve from their last entry toward their first.
	TArray<FTCGEffectChainEntry> DestructionEventChain;
	DestructionEventChain.Append(MoveTemp(DestroyerTriggerChain));
	DestructionEventChain.Append(MoveTemp(AnyDestroyedBattleResponseChain));
	DestructionEventChain.Append(MoveTemp(HandResponseChain));
	DestructionEventChain.Append(MoveTemp(GraveyardResponseChain));
	DestructionEventChain.Append(MoveTemp(DestroyedCardOwnChain));
	DestructionEventChain.Append(MoveTemp(MovementTriggerChain));
	if (!DestructionEventChain.IsEmpty())
	{
		PrepareSimultaneousTriggerBatch(
			DestructionEventChain,
			GameState->IsValidPlayerIndex(GameState->CurrentTurnPlayerIndex)
				? GameState->CurrentTurnPlayerIndex
				: AttackerPlayerIndex);
		GameState->ResolveEffectChain(DestructionEventChain);
	}

	if (bLogBattleResolverFlow)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Debug: Battle resolved Field=%d AttackerATK=%d DefenderATK=%d AttackerDEF=%d DefenderDEF=%d DestroyAttacker=%s DestroyDefender=%s"),
			Event.FieldIndex,
			LockedAttackerDamage,
			LockedDefenderRetaliationDamage,
			MutableAttacker->CurrentDefense,
			MutableDefender->CurrentDefense,
			bDestroyAttacker ? TEXT("true") : TEXT("false"),
			bDestroyDefender ? TEXT("true") : TEXT("false"));
	}
	return true;
}

bool UTCG_BattleResolver::ResolveBattleBetweenZones(
	ATCG_GameState* GameState,
	FName AttackerZoneId,
	FName DefenderZoneId)
{
	if (!GameState || AttackerZoneId.IsNone() || DefenderZoneId.IsNone())
	{
		return false;
	}

	const FTCGCardInstance* AttackerCard =
		GameState->FindTopCardInZone(AttackerZoneId);
	const FTCGCardInstance* DefenderCard =
		GameState->FindTopCardInZone(DefenderZoneId);
	if (!AttackerCard || !DefenderCard)
	{
		return false;
	}

	int32 AttackerPlayerIndex = INDEX_NONE;
	int32 AttackerFieldIndex = INDEX_NONE;
	int32 DefenderPlayerIndex = INDEX_NONE;
	int32 DefenderFieldIndex = INDEX_NONE;
	if (!FindFieldControllerAndIndex(
			AttackerZoneId,
			AttackerPlayerIndex,
			AttackerFieldIndex)
		|| !FindFieldControllerAndIndex(
			DefenderZoneId,
			DefenderPlayerIndex,
			DefenderFieldIndex)
		|| AttackerPlayerIndex == DefenderPlayerIndex)
	{
		return false;
	}

	// This compatibility entry point has an explicit direction: the first zone is
	// always the attacker. Delegate to the declaration resolver so legacy/debug
	// callers share attack triggers, replacement suspension, DEF damage, and death
	// handling with the live battle flow.
	FTCGBattlePresentationEvent Event;
	Event.FieldIndex = AttackerFieldIndex;
	Event.AttackerPlayerIndex = AttackerPlayerIndex;
	Event.AttackerCardInstanceId = AttackerCard->CardInstanceId;
	Event.DefenderCardInstanceId = DefenderCard->CardInstanceId;
	Event.AttackerZoneId = AttackerZoneId;
	Event.DefenderZoneId = DefenderZoneId;
	PopulateBattleCueFlags(GameState, *AttackerCard, *DefenderCard, Event);
	return ResolveBattleDeclaration(GameState, Event);
}

bool UTCG_BattleResolver::ResolveBattlePhase(ATCG_GameState* GameState)
{
	if (!GameState) return false;

	if (GameState->HasAnyPendingEffectChoice())
	{
		if (bLogBattleResolverFlow)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Battle phase paused PendingDiscard Player=%d Count=%d"), GameState->PendingDiscardChoice.PlayerIndex, GameState->PendingDiscardChoice.RequiredCount);
		}
		return false;
	}

	bool bResolvedAnyBattle = false;
	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		FTCGBattlePresentationEvent Event;
		if (BuildBattleDeclaration(GameState, FieldIndex, Event))
		{
			bResolvedAnyBattle |= ResolveBattleDeclaration(GameState, Event);
			if (GameState->HasAnyPendingEffectChoice())
			{
				// The legacy synchronous runner has no per-field continuation cursor.
				// Never let a later declaration consume or overwrite this declaration's
				// replacement/choice state.
				return bResolvedAnyBattle;
			}
		}
	}

	// A qualifying passive grants exactly one second declaration after the normal
	// lane sweep. Re-read the top card because the first battle may have changed it.
	const int32 AttackingPlayerIndex = GameState->GetBattleStepPlayer();
	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		const FTCGCardInstance* AdditionalAttacker = GameState->FindTopCardInZone(
			ATCG_GameState::GetFieldZoneId(AttackingPlayerIndex, FieldIndex));
		if (!AdditionalAttacker
			|| !GameState->CanCardAttackAdditionalTimeThisBattle(
				AdditionalAttacker->CardInstanceId))
		{
			continue;
		}

		FTCGBattlePresentationEvent Event;
		if (BuildBattleDeclaration(GameState, FieldIndex, Event))
		{
			bResolvedAnyBattle |= ResolveBattleDeclaration(GameState, Event);
			if (GameState->HasAnyPendingEffectChoice())
			{
				return bResolvedAnyBattle;
			}
		}
	}
	return bResolvedAnyBattle;
}
