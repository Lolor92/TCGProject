#include "GameState/TCG_GameState.h"

#include "Engine/World.h"
#include "PlayerController/TCG_PlayerController.h"
#include "TimerManager.h"

namespace
{
	constexpr float TestAIImpossibleScore = -1000000.0f;

	struct FTestAICardChoice
	{
		FGuid CardInstanceId;
		FName ZoneId = NAME_None;
		float Score = TestAIImpossibleScore;
		FString StableKey;
	};

	static bool IsTestAIBetterChoice(
		const float CandidateScore,
		const FString& CandidateKey,
		const float BestScore,
		const FString& BestKey)
	{
		return CandidateScore > BestScore + KINDA_SMALL_NUMBER
			|| (FMath::IsNearlyEqual(CandidateScore, BestScore)
				&& (BestKey.IsEmpty() || CandidateKey < BestKey));
	}

	static FString MakeTestAICardStableKey(const FTCGCardInstance& Card)
	{
		return FString::Printf(
			TEXT("%s|%08d|%s"),
			*Card.CardDefinitionId.ToString(),
			FMath::Max(0, Card.LocationIndex),
			*Card.CardInstanceId.ToString(EGuidFormats::Digits));
	}

	static float TestAIScoreProjectedBattleExchange(
		const int32 AttackerAttack,
		const int32 AttackerDefense,
		const int32 DefenderAttack,
		const int32 DefenderDefense,
		const float AttackerUnitValue,
		const float DefenderUnitValue,
		const bool bRetaliationPrevented)
	{
		const int32 ClampedAttackerAttack = FMath::Max(0, AttackerAttack);
		const int32 ClampedAttackerDefense = FMath::Max(0, AttackerDefense);
		const int32 ClampedDefenderAttack = bRetaliationPrevented
			? 0
			: FMath::Max(0, DefenderAttack);
		const int32 ClampedDefenderDefense = FMath::Max(0, DefenderDefense);
		const int32 DamageToDefender = FMath::Min(
			ClampedAttackerAttack,
			ClampedDefenderDefense);
		const int32 DamageToAttacker = FMath::Min(
			ClampedDefenderAttack,
			ClampedAttackerDefense);
		const int32 AttackerDefenseRemaining = FMath::Max(
			0,
			ClampedAttackerDefense - ClampedDefenderAttack);
		const int32 DefenderDefenseRemaining = FMath::Max(
			0,
			ClampedDefenderDefense - ClampedAttackerAttack);
		const bool bAttackerDestroyed = AttackerDefenseRemaining <= 0;
		const bool bDefenderDestroyed = DefenderDefenseRemaining <= 0;

		float Score = 10.0f * DamageToDefender
			- 6.0f * DamageToAttacker
			- 2.5f * DefenderDefenseRemaining
			+ AttackerDefenseRemaining;
		if (bDefenderDestroyed)
		{
			Score += 68.0f + 6.0f * DefenderUnitValue;
		}
		if (bAttackerDestroyed)
		{
			Score -= 62.0f + 5.0f * AttackerUnitValue;
		}
		return Score;
	}

	static bool TestAIProjectsRetaliationPrevention(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& AttackerCard)
	{
		TArray<FTCGCardEffectRef> EffectRefs;
		const FTCGCardInstance* ActiveTop =
			AttackerCard.Location == ETCGCardLocation::Board
				&& AttackerCard.StackId.IsValid()
			? GameState.FindTopCardInStack(AttackerCard.StackId)
			: nullptr;
		if (ActiveTop
			&& ActiveTop->CardInstanceId == AttackerCard.CardInstanceId)
		{
			TArray<FGuid> EffectSourceCardInstanceIds;
			GameState.GetInheritedEffectRefsForUnit(
				AttackerCard.CardInstanceId,
				EffectSourceCardInstanceIds,
				EffectRefs);
		}
		else
		{
			// Hand-card battle projections have no stack yet, so only the card's
			// own printed effects can be guaranteed at this point.
			GameState.GetPrintedEffectRefsForCard(AttackerCard, EffectRefs);
		}
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			// Only claim prevention when it is unconditional. Costed, filtered,
			// optional, gated, or multi-step effects require a future stateful
			// predictor and must remain conservatively uncounted here.
			if (EffectRef.Trigger != ETCGEffectTrigger::OnAttack
				|| EffectRef.bOptional
				|| EffectRef.bOncePerTurn
				|| EffectRef.bUseSourceFilter
				|| (EffectRef.PhaseRequirement != ETCGEffectPhaseRequirement::Any
					&& EffectRef.PhaseRequirement != ETCGEffectPhaseRequirement::Battle)
				|| EffectRef.MinimumControllerFieldCardsSentToGraveyardThisRound > 0
				|| EffectRef.MinimumControllerFieldCardsSentToGraveyardDuringBattle > 0
				|| EffectRef.Steps.Num() != 1)
			{
				continue;
			}

			const FTCGEffectStep& Step = EffectRef.Steps[0];
			if (Step.StepType == ETCGEffectStepType::PreventRetaliation
				&& Step.Timing == ETCGEffectStepTiming::Resolution
				&& !Step.bRequiresPreviousStepSuccess)
			{
				return true;
			}
		}
		return false;
	}

	static bool TestAIEffectSourceAllowsLocation(
		const FTCGCardEffectRef& EffectRef,
		const ETCGCardLocation Location)
	{
		return EffectRef.bUseSourceFilter
			&& EffectRef.SourceFilter.AllowsLocation(Location);
	}

	static bool TestAIIsPlayStep(const ETCGEffectStepType StepType)
	{
		switch (StepType)
		{
		case ETCGEffectStepType::PlaySourceToEmptyZone:
		case ETCGEffectStepType::PlayCardToEmptyZone:
		case ETCGEffectStepType::PlayHandCardToEmptyZone:
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZone:
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether:
		case ETCGEffectStepType::PlayGraveyardCardToZonePayAether:
		case ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether:
		case ETCGEffectStepType::PlaySourceToZone:
		case ETCGEffectStepType::PlayGraveyardCardToZone:
		case ETCGEffectStepType::PlaySelectedTargetToZone:
		case ETCGEffectStepType::MoveSelectedTargetToHandOrPlayToEmptyZone:
		case ETCGEffectStepType::PlaySelectedTargetToSourceZone:
		case ETCGEffectStepType::PlaySourceToTriggerTargetZone:
		case ETCGEffectStepType::PlaySelectedTargetToEmptyZone:
			return true;
		default:
			return false;
		}
	}

	static bool TestAIIsMoveToHandStep(const ETCGEffectStepType StepType)
	{
		switch (StepType)
		{
		case ETCGEffectStepType::MoveDeckCardToHand:
		case ETCGEffectStepType::MoveGraveyardCardToHand:
		case ETCGEffectStepType::MoveSelectedTargetsToHand:
		case ETCGEffectStepType::MoveGraveyardCardsToHandAndTopDeck:
		case ETCGEffectStepType::MoveSourceToHand:
		case ETCGEffectStepType::MoveSelectedTargetToHandOrPlayToEmptyZone:
			return true;
		default:
			return false;
		}
	}

	static bool TestAIIsMoveToDeckStep(const ETCGEffectStepType StepType)
	{
		switch (StepType)
		{
		case ETCGEffectStepType::MoveGraveyardCardToBottomDeck:
		case ETCGEffectStepType::MoveGraveyardCardToTopDeck:
		case ETCGEffectStepType::MoveGraveyardCardsToTopDeck:
		case ETCGEffectStepType::MoveSelectedTargetsToBottomDeck:
		case ETCGEffectStepType::ReturnUnitToBottomDeck:
		case ETCGEffectStepType::ReturnUnitToTopDeck:
			return true;
		default:
			return false;
		}
	}

	static bool TestAIIsMoveToGraveyardStep(const ETCGEffectStepType StepType)
	{
		switch (StepType)
		{
		case ETCGEffectStepType::DiscardCards:
		case ETCGEffectStepType::DiscardSource:
		case ETCGEffectStepType::SendUnitToGraveyard:
		case ETCGEffectStepType::MoveSelectedTargetsToGraveyard:
		case ETCGEffectStepType::DestroyUnit:
		case ETCGEffectStepType::DestroyTargetUnitByCardEffect:
			return true;
		default:
			return false;
		}
	}

	static int32 TestAICountTopUnits(const ATCG_GameState& GameState, const int32 PlayerIndex)
	{
		int32 UnitCount = 0;
		for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
		{
			if (GameState.FindTopCardInZone(ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex)))
			{
				UnitCount++;
			}
		}
		return UnitCount;
	}

	static int32 TestAICountEmptyZones(const ATCG_GameState& GameState, const int32 PlayerIndex)
	{
		return ATCG_GameState::FieldZoneCount - TestAICountTopUnits(GameState, PlayerIndex);
	}

	static int32 TestAICountOwnGraveyardPayoffs(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex)
	{
		int32 PayoffCount = 0;
		for (const FTCGCardInstance& Card : GameState.MatchCards)
		{
			if (Card.OwnerPlayerIndex != PlayerIndex)
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				const bool bLiveInGraveyard = Card.Location == ETCGCardLocation::Graveyard
					&& TestAIEffectSourceAllowsLocation(EffectRef, ETCGCardLocation::Graveyard);
				const bool bLiveFieldWatcher = Card.Location == ETCGCardLocation::Board
					&& TestAIEffectSourceAllowsLocation(EffectRef, ETCGCardLocation::Board)
					&& (EffectRef.Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard
						|| EffectRef.Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect
						|| EffectRef.Trigger == ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard
						|| EffectRef.Trigger == ETCGEffectTrigger::OnCardSentToYourGraveyard);
				if (bLiveInGraveyard || bLiveFieldWatcher)
				{
					PayoffCount++;
					break;
				}
			}
		}
		return PayoffCount;
	}

	static float TestAIScoreBurnStepBenefit(const FTCGEffectStep& Step)
	{
		const int32 DurationTurns = FMath::Max(1, Step.Value);
		const int32 DamagePerTick = Step.BurnDamagePerTick > 0
			? Step.BurnDamagePerTick
			: 1;
		// Burn can damage the target in the action turn's End Phase. Value that
		// first tick fully, then discount later ticks because the target has another
		// opportunity to leave play before each subsequent tick resolves.
		constexpr float FirstTickWeight = 1.0f;
		constexpr float LaterTickRetention = 0.75f;
		const float WeightedTickCount = FirstTickWeight
			* (1.0f - FMath::Pow(
				LaterTickRetention,
				static_cast<float>(DurationTurns)))
			/ (1.0f - LaterTickRetention);
		return 11.0f * DamagePerTick * WeightedTickCount;
	}

	static float TestAIScoreEffectStepBenefit(
		const ATCG_GameState& GameState,
		const FTCGEffectStep& Step,
		const int32 PlayerIndex)
	{
		const int32 Value = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		switch (Step.StepType)
		{
		case ETCGEffectStepType::DrawCards:
			return 19.0f * Value;
		case ETCGEffectStepType::DrawCardsForBothPlayers:
			return 4.0f * Value;
		case ETCGEffectStepType::MoveDeckCardToHand:
		case ETCGEffectStepType::MoveGraveyardCardToHand:
		case ETCGEffectStepType::MoveSelectedTargetsToHand:
			return 23.0f * Value;
		case ETCGEffectStepType::RevealTopDeckCardsAddElementToHand:
		case ETCGEffectStepType::RevealTopDeckCardsAddOneRestBottom:
			return 24.0f;
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom:
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestToGraveyard:
			return 34.0f;
		case ETCGEffectStepType::PlayHandCardOnUnit:
		case ETCGEffectStepType::PlayGraveyardCardOnUnit:
		case ETCGEffectStepType::PlaySelectedCardOnSelectedUnit:
		case ETCGEffectStepType::PlaySourceOnSelectedUnit:
			return 0.0f;
		case ETCGEffectStepType::PlaySourceToEmptyZone:
		case ETCGEffectStepType::PlayCardToEmptyZone:
		case ETCGEffectStepType::PlayHandCardToEmptyZone:
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZone:
		case ETCGEffectStepType::PlaySourceToZone:
		case ETCGEffectStepType::PlayGraveyardCardToZone:
		case ETCGEffectStepType::PlaySelectedTargetToZone:
		case ETCGEffectStepType::PlaySelectedTargetToSourceZone:
		case ETCGEffectStepType::PlaySourceToTriggerTargetZone:
		case ETCGEffectStepType::PlaySelectedTargetToEmptyZone:
			return 36.0f;
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether:
		case ETCGEffectStepType::PlayGraveyardCardToZonePayAether:
		case ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether:
			return 30.0f;
		case ETCGEffectStepType::MoveSelectedTargetToHandOrPlayToEmptyZone:
			return 31.0f;
		case ETCGEffectStepType::ModifyAttack:
		case ETCGEffectStepType::ModifyDefense:
		case ETCGEffectStepType::ModifyAttackUntilBattleEnd:
			return 7.0f * FMath::Max(0, Step.Value);
		case ETCGEffectStepType::ApplyBurn:
			return TestAIScoreBurnStepBenefit(Step);
		case ETCGEffectStepType::DealDamage:
			return 13.0f * Value;
		case ETCGEffectStepType::HealDefense:
			return 10.0f * Value;
		case ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath:
			return 18.0f;
		case ETCGEffectStepType::ModifyAttackAllOwnUnits:
		case ETCGEffectStepType::ModifyAttackAllOwnUnitsUntilBattleEnd:
		case ETCGEffectStepType::BoostAllOwnUnitsThisRound:
			return 7.0f * FMath::Max(1, TestAICountTopUnits(GameState, PlayerIndex))
				* FMath::Max(1, Step.Value);
		case ETCGEffectStepType::GrantAdditionalBattleAttack:
			return 16.0f;
		case ETCGEffectStepType::DestroyTargetUnitByCardEffect:
		case ETCGEffectStepType::DestroyUnit:
			return Step.TargetMode == ETCGEffectTargetMode::Opponent ? 42.0f : 8.0f;
		case ETCGEffectStepType::DestroyAllBurningUnits:
		{
			float Score = 0.0f;
			for (const FTCGCardInstance& Card : GameState.MatchCards)
			{
				const bool bHasActiveBurn = Card.BurnRemainingTurns > 0
					|| Card.BurnStacks.ContainsByPredicate([](const FTCGBurnStack& Status)
					{
						return Status.RemainingTurns > 0
							&& (Status.DamagePerTick > 0
								|| Status.AuthoredDamagePerTick > 0);
					});
				if (Card.Location != ETCGCardLocation::Board
					|| !Card.StackId.IsValid()
					|| !bHasActiveBurn)
				{
					continue;
				}
				const FTCGCardInstance* TopCard =
					GameState.FindTopCardInStack(Card.StackId);
				if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
				{
					continue;
				}
				Score += Card.OwnerPlayerIndex == PlayerIndex ? -30.0f : 42.0f;
			}
			return Score;
		}
		case ETCGEffectStepType::DetachMaterials:
		case ETCGEffectStepType::DetachFilteredMaterials:
		case ETCGEffectStepType::RemoveMaterialFromTargetUnit:
			return Step.TargetMode == ETCGEffectTargetMode::SourceCard ? -8.0f * Value : 15.0f * Value;
		case ETCGEffectStepType::MoveSelectedTargetsToGraveyard:
			if (Step.TargetFilter.OwnerMode == ETCGEffectTargetMode::Opponent)
			{
				return 42.0f * Value;
			}
			if (Step.TargetFilter.RestrictsToSingleLocation(ETCGCardLocation::Deck))
			{
				return 8.0f * Value + 3.0f * TestAICountOwnGraveyardPayoffs(GameState, PlayerIndex);
			}
			return -5.0f * Value + 4.0f * TestAICountOwnGraveyardPayoffs(GameState, PlayerIndex);
		case ETCGEffectStepType::SendUnitToGraveyard:
			return Step.TargetMode == ETCGEffectTargetMode::Opponent ? 42.0f : -20.0f;
		case ETCGEffectStepType::DiscardCards:
			return -8.0f * Value + 3.0f * TestAICountOwnGraveyardPayoffs(GameState, PlayerIndex);
		case ETCGEffectStepType::MoveGraveyardCardToBottomDeck:
		case ETCGEffectStepType::MoveGraveyardCardsToTopDeck:
		case ETCGEffectStepType::MoveSelectedTargetsToBottomDeck:
			return 4.0f * Value;
		case ETCGEffectStepType::AttachSourceToUnitMaterial:
		case ETCGEffectStepType::AttachGraveyardCardToSourceMaterial:
		case ETCGEffectStepType::AttachSelectedGraveyardCardToSourceMaterial:
		case ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial:
		case ETCGEffectStepType::AttachSelectedUnitToSourceMaterial:
		case ETCGEffectStepType::AttachTopDeckCardToSourceMaterial:
			return 12.0f;
		case ETCGEffectStepType::CannotBeDestroyedByCardEffects:
		case ETCGEffectStepType::PreventBattleDestruction:
			return 24.0f;
		case ETCGEffectStepType::PreventRetaliation:
			return 20.0f;
		case ETCGEffectStepType::NegateActivation:
			return 30.0f;
		case ETCGEffectStepType::SelectTarget:
		case ETCGEffectStepType::Then:
		case ETCGEffectStepType::AndAlso:
		case ETCGEffectStepType::None:
			return 0.0f;
		default:
			return 3.0f;
		}
	}

	static float TestAIScoreEffectIntrinsic(
		const ATCG_GameState& GameState,
		const FTCGCardEffectRef& EffectRef,
		const int32 PlayerIndex)
	{
		float Score = 0.0f;
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.Timing == ETCGEffectStepTiming::Resolution)
			{
				Score += TestAIScoreEffectStepBenefit(GameState, Step, PlayerIndex);
			}
		}
		return Score;
	}

	static float TestAIScoreCardInHand(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const int32 PlayerIndex)
	{
		// A Unit's printed durability is real card value even before a concrete
		// lane or opposing attacker is known. Weight it below ATK, but strongly
		// enough that otherwise comparable sturdier Units are preserved.
		const int32 ProjectedDefense = FMath::Max(
			0,
			Card.BaseDefense + Card.DefenseModifier);
		float Score = 11.0f + 3.5f * Card.BaseAttack
			+ 2.0f * ProjectedDefense;

		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (EffectRef.Trigger == ETCGEffectTrigger::OnPlay)
			{
				Score += 4.0f + 0.28f * FMath::Max(0.0f,
					TestAIScoreEffectIntrinsic(GameState, EffectRef, PlayerIndex));
			}
			if (TestAIEffectSourceAllowsLocation(EffectRef, ETCGCardLocation::Hand))
			{
				Score += 13.0f + 0.12f * FMath::Max(0.0f,
					TestAIScoreEffectIntrinsic(GameState, EffectRef, PlayerIndex));
			}
		}
		return Score;
	}

	static float TestAIScoreCardInGraveyard(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const int32 PlayerIndex)
	{
		float Score = 4.0f;
		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (TestAIEffectSourceAllowsLocation(EffectRef, ETCGCardLocation::Graveyard))
			{
				Score += 18.0f + 0.18f * FMath::Max(0.0f,
					TestAIScoreEffectIntrinsic(GameState, EffectRef, PlayerIndex));
			}
		}
		return Score;
	}

	static float TestAIScoreProjectedBoardCard(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const int32 PlayerIndex)
	{
		const int32 ProjectedDefense = FMath::Max(
			0,
			Card.BaseDefense + Card.DefenseModifier);
		float Score = 24.0f + 7.0f * (Card.BaseAttack + Card.AttackModifier)
			+ 3.0f * ProjectedDefense
			+ 4.0f * Card.Cost;
		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (EffectRef.Trigger == ETCGEffectTrigger::None)
			{
				Score += 11.0f;
			}
			else if (TestAIEffectSourceAllowsLocation(EffectRef, ETCGCardLocation::Board)
				&& EffectRef.Trigger != ETCGEffectTrigger::OnPlay)
			{
				Score += 8.0f + 0.10f * FMath::Max(0.0f,
					TestAIScoreEffectIntrinsic(GameState, EffectRef, PlayerIndex));
			}
		}
		return Score;
	}

	static float TestAIScoreCardAtCurrentLocation(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const int32 PlayerIndex)
	{
		switch (Card.Location)
		{
		case ETCGCardLocation::Hand:
			return TestAIScoreCardInHand(GameState, Card, PlayerIndex);
		case ETCGCardLocation::Graveyard:
			return TestAIScoreCardInGraveyard(GameState, Card, PlayerIndex);
		case ETCGCardLocation::Board:
			return 24.0f + 7.0f * GameState.GetFinalAttack(Card.CardInstanceId)
				+ 5.0f * GameState.GetCardsUnderneathCount(Card.CardInstanceId);
		case ETCGCardLocation::Banish:
			return 1.0f;
		case ETCGCardLocation::Deck:
			return 4.0f;
		default:
			return 0.0f;
		}
	}

	static bool TestAIHasEmptyZonePlayPayoff(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex)
	{
		for (const FTCGCardInstance& Card : GameState.MatchCards)
		{
			if (Card.OwnerPlayerIndex != PlayerIndex
				|| (Card.Location != ETCGCardLocation::Hand
					&& Card.Location != ETCGCardLocation::Graveyard))
			{
				continue;
			}
			TArray<FTCGCardEffectRef> EffectRefs;
			GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				for (const FTCGEffectStep& Step : EffectRef.Steps)
				{
					if (Step.StepType == ETCGEffectStepType::PlaySourceToEmptyZone
						|| Step.StepType == ETCGEffectStepType::PlaySourceToZone
						|| Step.StepType == ETCGEffectStepType::PlayGraveyardCardToEmptyZone
						|| Step.StepType == ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether
						|| Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZonePayAether
						|| Step.StepType == ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether
						|| Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZone
						|| Step.StepType == ETCGEffectStepType::PlaySelectedTargetToEmptyZone
						|| Step.StepType == ETCGEffectStepType::PlaySelectedTargetToZone
						|| Step.StepType == ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	static int32 TestAIGetFieldIndexForZone(
		const int32 PlayerIndex,
		const FName ZoneId)
	{
		for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
		{
			if (ZoneId == ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex))
			{
				return FieldIndex;
			}
		}
		return INDEX_NONE;
	}

	static int32 TestAIGetCardStepValue(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const ETCGEffectStepType StepType,
		const bool bOnPlayOnly)
	{
		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
		int32 TotalValue = 0;
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (bOnPlayOnly && EffectRef.Trigger != ETCGEffectTrigger::OnPlay)
			{
				continue;
			}
			for (const FTCGEffectStep& Step : EffectRef.Steps)
			{
				if (Step.StepType == StepType)
				{
					TotalValue += FMath::Max(1, Step.Value);
				}
			}
		}
		return TotalValue;
	}

	static int32 TestAIGetOnPlayEnemyBurnCapacity(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card)
	{
		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
		int32 BurnCapacity = 0;
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (EffectRef.Trigger != ETCGEffectTrigger::OnPlay)
			{
				continue;
			}

			TSet<int32> CountedDeclarationStepIndices;
			for (int32 StepIndex = 0; StepIndex < EffectRef.Steps.Num(); ++StepIndex)
			{
				const FTCGEffectStep& BurnStep = EffectRef.Steps[StepIndex];
				if (BurnStep.StepType != ETCGEffectStepType::ApplyBurn)
				{
					continue;
				}

				if (BurnStep.TargetMode == ETCGEffectTargetMode::Opponent)
				{
					++BurnCapacity;
					continue;
				}
				if (BurnStep.TargetMode != ETCGEffectTargetMode::SelectedTarget)
				{
					continue;
				}

				int32 DeclarationStepIndex = BurnStep.SelectedTargetStepIndex;
				if (DeclarationStepIndex == INDEX_NONE)
				{
					for (int32 CandidateIndex = StepIndex - 1;
						CandidateIndex >= 0;
						--CandidateIndex)
					{
						if (EffectRef.Steps[CandidateIndex].StepType
							== ETCGEffectStepType::SelectTarget)
						{
							DeclarationStepIndex = CandidateIndex;
							break;
						}
					}
				}
				if (!EffectRef.Steps.IsValidIndex(DeclarationStepIndex)
					|| CountedDeclarationStepIndices.Contains(DeclarationStepIndex))
				{
					continue;
				}

				const FTCGEffectStep& DeclarationStep =
					EffectRef.Steps[DeclarationStepIndex];
				const bool bCanSelectOpponent =
					DeclarationStep.TargetMode == ETCGEffectTargetMode::Opponent
					|| DeclarationStep.TargetMode == ETCGEffectTargetMode::AnyPlayer
					|| DeclarationStep.TargetFilter.OwnerMode
						== ETCGEffectTargetMode::Opponent
					|| DeclarationStep.TargetFilter.OwnerMode
						== ETCGEffectTargetMode::AnyPlayer;
				if (DeclarationStep.StepType == ETCGEffectStepType::SelectTarget
					&& bCanSelectOpponent)
				{
					CountedDeclarationStepIndices.Add(DeclarationStepIndex);
					BurnCapacity += FMath::Max(1, DeclarationStep.Value);
				}
			}
		}
		return BurnCapacity;
	}

	static int32 TestAIGetBurnCostReductionPerEnemy(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card)
	{
		return TestAIGetCardStepValue(
			GameState,
			Card,
			ETCGEffectStepType::CostReducedPerBurningEnemyUnit,
			false);
	}

	static int32 TestAICountBurnPayoffCards(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex)
	{
		int32 PayoffCount = 0;
		for (const FTCGCardInstance& Card : GameState.MatchCards)
		{
			if (Card.OwnerPlayerIndex != PlayerIndex
				|| (Card.Location != ETCGCardLocation::Hand
					&& Card.Location != ETCGCardLocation::Board))
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
			bool bIsPayoff = false;
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				bIsPayoff |= EffectRef.Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByBurn;
				for (const FTCGEffectStep& Step : EffectRef.Steps)
				{
					bIsPayoff |= Step.StepType == ETCGEffectStepType::BurnDealsTwoDamage
						|| Step.StepType == ETCGEffectStepType::DefensePerBurningUnit
						|| Step.StepType == ETCGEffectStepType::CostReducedPerBurningEnemyUnit
						|| Step.StepType == ETCGEffectStepType::DestroyAllBurningUnits;
				}
			}
			PayoffCount += bIsPayoff ? 1 : 0;
		}
		return PayoffCount;
	}

	static int32 TestAIGetPlacementPaidAetherCost(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const FName ZoneId)
	{
		int32 PaidCost = GameState.GetEffectiveCardPlayCost(Card.CardInstanceId);
		if (const FTCGCardInstance* ExistingTop = GameState.FindTopCardInZone(ZoneId))
		{
			PaidCost = FMath::Max(0, PaidCost - ExistingTop->Cost);
		}
		return FMath::Max(0, PaidCost);
	}

	static float TestAIScoreAetherPlanForPlacement(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const FTCGCardInstance& Card,
		const FName ZoneId)
	{
		const int32 CurrentAether = GameState.GetCurrentAether(PlayerIndex);
		const int32 EffectiveCost = GameState.GetEffectiveCardPlayCost(Card.CardInstanceId);
		const int32 PaidCost = TestAIGetPlacementPaidAetherCost(GameState, Card, ZoneId);
		const int32 RemainingAether = FMath::Max(0, CurrentAether - PaidCost);
		const int32 SavedAether = FMath::Max(0, EffectiveCost - PaidCost);

		const int32 OpponentPlayerIndex = 1 - PlayerIndex;
		const int32 UnburnedEnemyCount = FMath::Max(
			0,
			TestAICountTopUnits(GameState, OpponentPlayerIndex)
				- GameState.CountBurningUnitsControlledBy(OpponentPlayerIndex));
		const int32 ProjectedNewEnemyBurnCount = FMath::Min(
			UnburnedEnemyCount,
			TestAIGetOnPlayEnemyBurnCapacity(GameState, Card));
		const bool bAddsNewEnemyBurn = ProjectedNewEnemyBurnCount > 0;

		int32 BestFollowUpSpend = 0;
		int32 BestUsefulSavedAether = 0;
		int32 BestUnlockedBurnDiscount = 0;
		const int32 RemainingAetherWithoutOverlaySavings = FMath::Max(
			0,
			CurrentAether - EffectiveCost);
		for (const FTCGCardInstance& OtherCard : GameState.MatchCards)
		{
			if (OtherCard.OwnerPlayerIndex != PlayerIndex
				|| OtherCard.Location != ETCGCardLocation::Hand
				|| OtherCard.CardInstanceId == Card.CardInstanceId)
			{
				continue;
			}

			const int32 NewBurnReduction = bAddsNewEnemyBurn
				? ProjectedNewEnemyBurnCount
					* TestAIGetBurnCostReductionPerEnemy(GameState, OtherCard)
				: 0;
			for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
			{
				const FName OtherZoneId = ATCG_GameState::GetFieldZoneId(
					PlayerIndex,
					FieldIndex);
				// The first play consumes its lane for this action turn. Do not count an
				// impossible same-lane follow-up in the resource plan.
				if (OtherZoneId == ZoneId
					|| !GameState.CanPlayerPlayCardToZone(
						PlayerIndex,
						OtherCard.CardInstanceId,
						OtherZoneId))
				{
					continue;
				}

				const int32 CurrentFollowUpCost = TestAIGetPlacementPaidAetherCost(
					GameState,
					OtherCard,
					OtherZoneId);
				const int32 PlannedFollowUpCost = FMath::Max(
					0,
					CurrentFollowUpCost - NewBurnReduction);
				if (PlannedFollowUpCost <= RemainingAether)
				{
					BestFollowUpSpend = FMath::Max(
						BestFollowUpSpend,
						PlannedFollowUpCost);
					BestUsefulSavedAether = FMath::Max(
						BestUsefulSavedAether,
						FMath::Min(
							SavedAether,
							FMath::Max(
								0,
								PlannedFollowUpCost
									- RemainingAetherWithoutOverlaySavings)));
					if (NewBurnReduction > 0
						&& CurrentFollowUpCost > RemainingAether)
					{
						BestUnlockedBurnDiscount = FMath::Max(
							BestUnlockedBurnDiscount,
							NewBurnReduction);
					}
				}
			}
		}

		const int32 PlannedUnspentAether = FMath::Max(
			0,
			RemainingAether - BestFollowUpSpend);
		float Score = 5.0f * PaidCost
			+ 20.0f * BestUsefulSavedAether
			+ 8.0f * BestFollowUpSpend
			- 8.0f * PlannedUnspentAether;
		if (BestUnlockedBurnDiscount > 0)
		{
			// Prefer the setup play when it converts an otherwise unaffordable
			// payoff into a legal follow-up. Deeper discounts represent longer,
			// higher-value combo lines and should scale accordingly.
			Score += 48.0f * BestUnlockedBurnDiscount;
		}
		if (bAddsNewEnemyBurn)
		{
			Score += 7.0f * ProjectedNewEnemyBurnCount
				* TestAICountBurnPayoffCards(GameState, PlayerIndex);
		}
		return Score;
	}

	static float TestAIScoreZoneForCard(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const FTCGCardInstance& Card,
		const FName ZoneId)
	{
		const int32 FieldIndex = TestAIGetFieldIndexForZone(PlayerIndex, ZoneId);
		if (FieldIndex == INDEX_NONE)
		{
			return TestAIImpossibleScore;
		}

		const FTCGCardInstance* ExistingTop = GameState.FindTopCardInZone(ZoneId);
		if (ExistingTop
			&& (!ExistingTop->StackId.IsValid()
				|| !GameState.CanPlaceCardOnStack(
					Card.CardInstanceId,
					ExistingTop->StackId)))
		{
			return TestAIImpossibleScore;
		}

		const int32 OwnUnitCount = TestAICountTopUnits(GameState, PlayerIndex);
		const int32 EmptyZoneCount = TestAICountEmptyZones(GameState, PlayerIndex);
		float Score = TestAIScoreProjectedBoardCard(GameState, Card, PlayerIndex);
		if (ExistingTop)
		{
			// Overlaying preserves the lane and all inherited effects, but consumes the
			// existing Unit as material. Prefer it when the upgrade is meaningful while
			// retaining a modest bias toward growing a sparse board horizontally first.
			const float ExistingUnitValue = TestAIScoreProjectedBoardCard(
				GameState,
				*ExistingTop,
				PlayerIndex);
			Score += 0.35f * ExistingUnitValue;
			Score += OwnUnitCount >= 4 ? 34.0f : 8.0f;
		}
		else
		{
			Score += OwnUnitCount < 2 ? 62.0f : 26.0f;
		}
		if (EmptyZoneCount <= 1 && TestAIHasEmptyZonePlayPayoff(GameState, PlayerIndex))
		{
			Score -= 38.0f;
		}

		const int32 OpponentPlayerIndex = 1 - PlayerIndex;
		const int32 OpposingFieldIndex =
			ATCG_GameState::GetOpposingFieldZoneIndex(FieldIndex);
		const FTCGCardInstance* OpposingTop = GameState.FindTopCardInZone(
			ATCG_GameState::GetFieldZoneId(OpponentPlayerIndex, OpposingFieldIndex));
		if (OpposingTop)
		{
			const int32 ProjectedAttack = FMath::Max(0, Card.BaseAttack + Card.AttackModifier);
			const int32 ProjectedDefense = FMath::Max(0, Card.BaseDefense);
			const int32 OpposingAttack = FMath::Max(
				0,
				GameState.GetFinalAttack(OpposingTop->CardInstanceId));
			const int32 OpposingDefense = FMath::Max(
				0,
				GameState.GetCurrentDefense(OpposingTop->CardInstanceId));
			const bool bProjectedRetaliationPrevented =
				TestAIProjectsRetaliationPrevention(GameState, Card);
			Score += TestAIScoreProjectedBattleExchange(
				ProjectedAttack,
				ProjectedDefense,
				OpposingAttack,
				OpposingDefense,
				Card.Cost,
				OpposingTop->Cost
					+ GameState.GetCardsUnderneathCount(OpposingTop->CardInstanceId),
				bProjectedRetaliationPrevented);
		}
		else
		{
			Score += 10.0f;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(Card, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if (EffectRef.Trigger == ETCGEffectTrigger::OnPlay)
			{
				Score += 0.42f * TestAIScoreEffectIntrinsic(GameState, EffectRef, PlayerIndex);
			}
		}
		Score += TestAIScoreAetherPlanForPlacement(
			GameState,
			PlayerIndex,
			Card,
			ZoneId);
		return Score;
	}

	static bool TestAIFindEffectRef(
		const ATCG_GameState& GameState,
		const FGuid& SourceCardInstanceId,
		const FName EffectId,
		const ETCGEffectTrigger Trigger,
		FTCGEffectChainEntry& OutEntry)
	{
		const FTCGCardInstance* SourceCard = GameState.FindCardInstance(SourceCardInstanceId);
		if (!SourceCard)
		{
			return false;
		}

		TArray<FTCGCardEffectRef> EffectRefs;
		GameState.GetPrintedEffectRefsForCard(*SourceCard, EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			if ((!EffectId.IsNone() && EffectRef.EffectId != EffectId)
				|| (Trigger != ETCGEffectTrigger::None && EffectRef.Trigger != Trigger))
			{
				continue;
			}
			OutEntry = FTCGEffectChainEntry();
			OutEntry.SourceCardInstanceId = SourceCardInstanceId;
			OutEntry.SourceCardDefinitionId = SourceCard->CardDefinitionId;
			OutEntry.SourceLocationAtActivation = SourceCard->Location;
			OutEntry.SourceZoneIdAtActivation = SourceCard->ZoneId;
			OutEntry.ControllerPlayerIndex = SourceCard->OwnerPlayerIndex;
			OutEntry.EffectId = EffectRef.EffectId;
			OutEntry.Trigger = EffectRef.Trigger;
			OutEntry.EffectRef = EffectRef;
			return true;
		}
		return false;
	}

	static float TestAIFindLowestOwnBoardValue(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex)
	{
		float LowestValue = 45.0f;
		for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
		{
			if (const FTCGCardInstance* TopCard = GameState.FindTopCardInZone(
				ATCG_GameState::GetFieldZoneId(PlayerIndex, FieldIndex)))
			{
				LowestValue = FMath::Min(
					LowestValue,
					TestAIScoreCardAtCurrentLocation(GameState, *TopCard, PlayerIndex));
			}
		}
		return LowestValue;
	}

	static float TestAIScoreEffectOpportunity(
		const ATCG_GameState& GameState,
		const FTCGEffectChainEntry& Entry,
		const int32 PlayerIndex)
	{
		float Score = 5.0f;
		bool bWouldRemoveOwnBoardUnitAsCost = false;
		for (const FTCGEffectStep& Step : Entry.EffectRef.Steps)
		{
			if (Step.Timing == ETCGEffectStepTiming::Resolution)
			{
				Score += TestAIScoreEffectStepBenefit(GameState, Step, PlayerIndex);
				continue;
			}

			const int32 Value = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
			switch (Step.StepType)
			{
			case ETCGEffectStepType::DiscardSource:
			case ETCGEffectStepType::BanishSource:
			{
				const FTCGCardInstance* SourceCard = GameState.FindCardInstance(Entry.SourceCardInstanceId);
				if (SourceCard)
				{
					Score -= TestAIScoreCardAtCurrentLocation(GameState, *SourceCard, PlayerIndex);
					bWouldRemoveOwnBoardUnitAsCost |= SourceCard->Location == ETCGCardLocation::Board;
				}
				break;
			}
			case ETCGEffectStepType::DiscardCards:
				Score -= 13.0f * Value;
				break;
			case ETCGEffectStepType::SendUnitToGraveyard:
			{
				const FTCGCardInstance* CostCard = nullptr;
				if (Step.TargetMode == ETCGEffectTargetMode::SourceCard)
				{
					CostCard = GameState.FindCardInstance(Entry.SourceCardInstanceId);
				}
				else if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
				{
					CostCard = GameState.FindCardInstance(Entry.TargetCardInstanceId);
				}
				if (CostCard && CostCard->OwnerPlayerIndex == PlayerIndex)
				{
					Score -= TestAIScoreCardAtCurrentLocation(GameState, *CostCard, PlayerIndex);
					Score += TestAIScoreCardInGraveyard(GameState, *CostCard, PlayerIndex);
					bWouldRemoveOwnBoardUnitAsCost |= CostCard->Location == ETCGCardLocation::Board;
				}
				else
				{
					Score -= TestAIFindLowestOwnBoardValue(GameState, PlayerIndex);
					bWouldRemoveOwnBoardUnitAsCost = true;
				}
				break;
			}
			case ETCGEffectStepType::DetachMaterials:
			case ETCGEffectStepType::DetachFilteredMaterials:
			case ETCGEffectStepType::MoveBottomOverlayToGraveyard:
				Score -= 9.0f * Value;
				break;
			default:
				Score -= 3.0f;
				break;
			}
		}

		const FString EffectName = Entry.EffectId.ToString();
		if (EffectName.Contains(TEXT("CinderlinkFamiliar_CostZeroCycle")))
		{
			const int32 BoardCount = TestAICountTopUnits(GameState, PlayerIndex);
			if (BoardCount <= 1)
			{
				return -100.0f;
			}
			Score += 7.0f * TestAICountOwnGraveyardPayoffs(GameState, PlayerIndex);
			if (BoardCount >= 3)
			{
				Score += 15.0f;
			}
		}
		else if (EffectName.Contains(TEXT("CindersealImp_CostOneEssenceBreak")))
		{
			const FTCGCardInstance* OpponentCard = GameState.FindCardInstance(Entry.TargetCardInstanceId);
			const int32 MaterialCount = OpponentCard
				? GameState.GetCardsUnderneathCount(OpponentCard->CardInstanceId)
				: 0;
			if (MaterialCount <= 0 || TestAICountTopUnits(GameState, PlayerIndex) <= 1)
			{
				return -100.0f;
			}
			Score += 22.0f * MaterialCount;
		}

		if (bWouldRemoveOwnBoardUnitAsCost
			&& TestAICountTopUnits(GameState, PlayerIndex) <= 1)
		{
			Score -= 90.0f;
		}
		return Score;
	}

	static float TestAIGetOrderingPriority(
		const ATCG_GameState& GameState,
		const FTCGEffectChainEntry& Entry,
		const int32 PlayerIndex)
	{
		float ProducerScore = 0.0f;
		float ConsumerScore = 0.0f;
		for (const FTCGEffectStep& Step : Entry.EffectRef.Steps)
		{
			if (TestAIIsMoveToGraveyardStep(Step.StepType))
			{
				ProducerScore += 1.0f;
			}
			if (TestAIIsPlayStep(Step.StepType)
				|| TestAIIsMoveToHandStep(Step.StepType)
				|| TestAIIsMoveToDeckStep(Step.StepType))
			{
				ConsumerScore += 1.0f;
			}
		}
		// Chains resolve last-in-first-out. Submit consumers first and graveyard
		// producers later so the producer is the first link to resolve.
		return TestAIScoreEffectOpportunity(GameState, Entry, PlayerIndex)
			+ 24.0f * ConsumerScore - 20.0f * ProducerScore;
	}

	struct FTestAITargetUse
	{
		bool bMoveToHand = false;
		bool bMoveToDeck = false;
		bool bMoveToGraveyard = false;
		bool bPlay = false;
		bool bAttach = false;
		bool bDamageOrBurn = false;
		bool bBurn = false;
		bool bHeal = false;
		bool bPositiveStatChange = false;
		bool bNegativeStatChange = false;
		bool bProtect = false;
		bool bGrantBurnOnDeath = false;
	};

	static FTestAITargetUse TestAIGetTargetUse(
		const FTCGEffectChainEntry& Entry,
		const int32 DeclarationStepIndex)
	{
		FTestAITargetUse Result;
		for (int32 StepIndex = DeclarationStepIndex + 1;
			StepIndex < Entry.EffectRef.Steps.Num();
			++StepIndex)
		{
			const FTCGEffectStep& Step = Entry.EffectRef.Steps[StepIndex];
			if (Step.StepType == ETCGEffectStepType::AndAlso)
			{
				break;
			}
			if (Step.TargetMode != ETCGEffectTargetMode::SelectedTarget)
			{
				continue;
			}
			if (Step.SelectedTargetStepIndex != INDEX_NONE
				&& Step.SelectedTargetStepIndex != DeclarationStepIndex)
			{
				continue;
			}
			Result.bMoveToHand |= TestAIIsMoveToHandStep(Step.StepType);
			Result.bMoveToDeck |= TestAIIsMoveToDeckStep(Step.StepType);
			Result.bMoveToGraveyard |= TestAIIsMoveToGraveyardStep(Step.StepType);
			Result.bPlay |= TestAIIsPlayStep(Step.StepType);
			Result.bAttach |= Step.StepType == ETCGEffectStepType::AttachSelectedGraveyardCardToSourceMaterial
				|| Step.StepType == ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial
				|| Step.StepType == ETCGEffectStepType::AttachSelectedUnitToSourceMaterial;
			Result.bDamageOrBurn |= Step.StepType == ETCGEffectStepType::DealDamage
				|| Step.StepType == ETCGEffectStepType::ApplyBurn;
			if (Step.StepType == ETCGEffectStepType::ApplyBurn)
			{
				Result.bBurn = true;
			}
			Result.bHeal |= Step.StepType == ETCGEffectStepType::HealDefense;
			const bool bModifiesStats = Step.StepType == ETCGEffectStepType::ModifyAttack
				|| Step.StepType == ETCGEffectStepType::ModifyDefense
				|| Step.StepType == ETCGEffectStepType::ModifyAttackUntilBattleEnd;
			Result.bPositiveStatChange |= bModifiesStats && Step.Value > 0;
			Result.bNegativeStatChange |= bModifiesStats && Step.Value < 0;
			Result.bProtect |= Step.StepType == ETCGEffectStepType::GrantAdditionalBattleAttack
				|| Step.StepType == ETCGEffectStepType::CannotBeDestroyedByCardEffects
				|| Step.StepType == ETCGEffectStepType::PreventBattleDestruction
				|| Step.StepType == ETCGEffectStepType::PreventRetaliation;
			Result.bGrantBurnOnDeath |= Step.StepType
				== ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath;
		}
		return Result;
	}

	static int32 TestAIGetActiveBurnTurns(const FTCGCardInstance& Card)
	{
		int32 ActiveBurnTurns = FMath::Max(0, Card.BurnRemainingTurns);
		for (const FTCGBurnStack& BurnStatus : Card.BurnStacks)
		{
			if (BurnStatus.RemainingTurns > 0
				&& (BurnStatus.DamagePerTick > 0
					|| BurnStatus.AuthoredDamagePerTick > 0))
			{
				ActiveBurnTurns = FMath::Max(
					ActiveBurnTurns,
					BurnStatus.RemainingTurns);
			}
		}
		return ActiveBurnTurns;
	}

	static float TestAIScoreTargetCandidate(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const FTCGEffectChainEntry& Context,
		const int32 DeclarationStepIndex,
		const FTCGCardInstance& Card,
		const bool bHasFreshEnemyBurnTarget)
	{
		const FTestAITargetUse Use = TestAIGetTargetUse(Context, DeclarationStepIndex);
		const bool bOpponentCard = Card.OwnerPlayerIndex != PlayerIndex;
		const bool bBeneficialUse = Use.bHeal
			|| Use.bPositiveStatChange
			|| Use.bProtect;
		const bool bHarmfulUse = Use.bDamageOrBurn
			|| Use.bGrantBurnOnDeath
			|| Use.bNegativeStatChange;
		if (bOpponentCard)
		{
			// Some effects deliberately allow either field, but that legality should
			// not make the opponent's largest Unit look like the best recipient of a
			// buff, heal, extra attack, or protection effect.
			if (bBeneficialUse && !bHarmfulUse)
			{
				return -90.0f;
			}
			if (bHarmfulUse && !bBeneficialUse)
			{
				float Score = 45.0f
					+ 10.0f * GameState.GetFinalAttack(Card.CardInstanceId)
					+ 5.0f * FMath::Max(0, Card.CurrentDefense);
				if (Use.bBurn)
				{
					const int32 ActiveBurnTurns = TestAIGetActiveBurnTurns(Card);
					// Burn does not stack. Prefer spreading it to a clean enemy over
					// refreshing any active Burn, even one that is about to expire.
					// Threat ranking remains unchanged inside each freshness category.
					if (bHasFreshEnemyBurnTarget
						&& ActiveBurnTurns > 0)
					{
						Score -= 1000.0f;
					}
				}
				return Score;
			}
			return Card.Location == ETCGCardLocation::Board
				? 30.0f + 10.0f * GameState.GetFinalAttack(Card.CardInstanceId)
					+ 7.0f * GameState.GetCardsUnderneathCount(Card.CardInstanceId)
				: 10.0f + 4.0f * Card.Cost;
		}

		const float CurrentValue = TestAIScoreCardAtCurrentLocation(GameState, Card, PlayerIndex);
		float Score = CurrentValue;
		if (bHarmfulUse && !bBeneficialUse)
		{
			Score = -CurrentValue;
		}
		else if (Use.bHeal)
		{
			Score = 14.0f * FMath::Max(
				0,
				GameState.GetEffectiveMaximumDefense(Card.CardInstanceId)
					- Card.CurrentDefense);
		}
		else if (Use.bPositiveStatChange || Use.bProtect)
		{
			// Invest reusable buffs and protection in the AI's most valuable active
			// Unit. A small fixed ownership premium also keeps every friendly option
			// ahead of an otherwise tempting enemy target.
			Score = 24.0f + CurrentValue;
		}
		else if (Use.bNegativeStatChange)
		{
			Score = -CurrentValue;
		}
		else if (Use.bMoveToGraveyard)
		{
			Score = -CurrentValue
				+ 1.35f * TestAIScoreCardInGraveyard(GameState, Card, PlayerIndex);
		}
		else if (Use.bMoveToDeck)
		{
			Score = -TestAIScoreCardInGraveyard(GameState, Card, PlayerIndex)
				+ 0.15f * TestAIScoreCardInHand(GameState, Card, PlayerIndex);
		}
		else if (Use.bPlay)
		{
			Score = TestAIScoreProjectedBoardCard(GameState, Card, PlayerIndex)
				- 0.25f * CurrentValue;
		}
		else if (Use.bMoveToHand)
		{
			Score = TestAIScoreCardInHand(GameState, Card, PlayerIndex)
				- 0.20f * CurrentValue;
		}
		else if (Use.bAttach)
		{
			Score = 0.55f * TestAIScoreProjectedBoardCard(GameState, Card, PlayerIndex);
		}

		// Hearthsift's first hand target determines the Cost of its later deck mill.
		// Never choose a Cost that has no matching Fire card left in the AI's deck.
		if (Context.EffectId == FName(TEXT("HearthsiftAdept_OnPlayMatchCostMill"))
			&& Card.Location == ETCGCardLocation::Hand)
		{
			bool bHasMatchingDeckCard = false;
			for (const FTCGCardInstance& DeckCard : GameState.MatchCards)
			{
				if (DeckCard.OwnerPlayerIndex == PlayerIndex
					&& DeckCard.Location == ETCGCardLocation::Deck
					&& DeckCard.Element == ETCGCardElement::Fire
					&& DeckCard.Cost == Card.Cost)
				{
					bHasMatchingDeckCard = true;
					break;
				}
			}
			if (!bHasMatchingDeckCard)
			{
				return TestAIImpossibleScore;
			}
		}
		return Score;
	}

	static bool TestAIIsEffectZoneLegalForCard(
		const ATCG_GameState& GameState,
		const int32 PlayerIndex,
		const FTCGCardInstance& Card,
		const FName ZoneId,
		const bool bAllowOccupiedZones)
	{
		if (!GameState.IsFieldZoneForPlayer(ZoneId, PlayerIndex))
		{
			return false;
		}
		FGuid ExistingStackId;
		const bool bOccupied = GameState.FindStackIdInZone(ZoneId, ExistingStackId);
		return !bOccupied
			|| (bAllowOccupiedZones
				&& GameState.CanPlaceCardOnStack(
					Card.CardInstanceId,
					ExistingStackId));
	}

	static int32 TestAICountEffectsWithSourceLocation(
		const ATCG_GameState& GameState,
		const FTCGCardInstance& Card,
		const ETCGCardLocation Location)
	{
		TArray<FTCGCardEffectRef> Effects;
		GameState.GetPrintedEffectRefsForCard(Card, Effects);
		int32 Count = 0;
		for (const FTCGCardEffectRef& Effect : Effects)
		{
			Count += TestAIEffectSourceAllowsLocation(Effect, Location) ? 1 : 0;
		}
		return Count;
	}
}

void ATCG_GameState::EnableTestAIOpponent(const int32 PlayerIndex)
{
	if (!HasAuthority() || !IsValidPlayerIndex(PlayerIndex))
	{
		return;
	}

	bTestAIOpponentEnabled = true;
	TestAIOpponentPlayerIndex = PlayerIndex;
	bTestAIDecisionInProgress = false;
	TestAIManualActivationAttemptTurnByCard.Reset();

	if (UWorld* World = GetWorld())
	{
		const float ThinkInterval = FMath::Max(0.05f, TestAIDecisionIntervalSeconds);
		GetWorldTimerManager().ClearTimer(TestAIDecisionTimerHandle);
		GetWorldTimerManager().SetTimer(
			TestAIDecisionTimerHandle,
			this,
			&ATCG_GameState::HandleTestAIDecisionTimer,
			ThinkInterval,
			true,
			ThinkInterval);
	}

	UE_LOG(LogTemp, Display,
		TEXT("TCG TestAI: Enabled authoritative opponent for Player %d."),
		PlayerIndex);
}

void ATCG_GameState::DisableTestAIOpponent()
{
	if (GetWorld())
	{
		GetWorldTimerManager().ClearTimer(TestAIDecisionTimerHandle);
	}
	bTestAIOpponentEnabled = false;
	bTestAIDecisionInProgress = false;
	TestAIOpponentPlayerIndex = INDEX_NONE;
	TestAIManualActivationAttemptTurnByCard.Reset();
}

void ATCG_GameState::HandleTestAIDecisionTimer()
{
	RunTestAIOpponentDecisionNow();
}

bool ATCG_GameState::RunTestAIOpponentDecisionNow()
{
	if (!HasAuthority()
		|| !bTestAIOpponentEnabled
		|| !IsValidPlayerIndex(TestAIOpponentPlayerIndex)
		|| bTestAIDecisionInProgress
		|| IsMatchOver())
	{
		return false;
	}

	// The test opponent acts on an authority timer, independently of each
	// client's presentation queue. Respect every expiring authority-side
	// presentation barrier before making a decision, including a required
	// target/cost choice. Do not gate choices on PendingLiveBattleEvent itself:
	// destruction effects can suspend that declaration until their controller
	// answers, so doing so would make the battle and the AI wait on each other.
	const bool bPresentationFlowTimerActive = GetWorld()
		&& (GetWorldTimerManager().IsTimerActive(PlacementAdvanceTimerHandle)
			|| GetWorldTimerManager().IsTimerActive(RoundDrawTransitionTimerHandle)
			|| GetWorldTimerManager().IsTimerActive(LiveBattleSequenceTimerHandle)
			|| GetWorldTimerManager().IsTimerActive(RoundEndTransitionTimerHandle)
			|| GetWorldTimerManager().IsTimerActive(
				EffectTargetConfirmationTimerHandle));
	if (GetRemainingEffectPresentationHoldSeconds() > KINDA_SMALL_NUMBER
		|| bEffectTargetConfirmationPending
		|| bPlacementTransitionPending
		|| bPlacementTurnDrawPending
		|| bPresentationFlowTimerActive)
	{
		return false;
	}

	TGuardValue<bool> DecisionGuard(bTestAIDecisionInProgress, true);
	bool bActed = TrySubmitTestAIMulligan();
	if (!bActed)
	{
		bActed = TryResolveTestAIPendingChoice();
	}
	if (!bActed && !HasAnyPendingMulliganChoice() && !HasAnyPendingEffectChoice())
	{
		bActed = TryMakeTestAIBattleSelection();
	}
	if (!bActed && !HasAnyPendingMulliganChoice() && !HasAnyPendingEffectChoice())
	{
		bActed = TryActivateTestAIMainPhaseEffect();
	}
	if (!bActed && !HasAnyPendingMulliganChoice() && !HasAnyPendingEffectChoice())
	{
		bActed = TryMakeTestAIPlacement();
	}
	if (!bActed && !HasAnyPendingMulliganChoice() && !HasAnyPendingEffectChoice())
	{
		// An action turn remains open after a play or an attack. Only pass once every
		// higher-priority action above has declined to act, and let the authoritative
		// end-turn query reject transient presentation/choice locks.
		bActed = TryEndTestAIActionTurn();
	}

	if (bActed)
	{
		ForceNetUpdate();
		RefreshClientsAfterTestAIAction();
	}
	return bActed;
}

bool ATCG_GameState::TrySubmitTestAIMulligan()
{
	const int32 PlayerIndex = TestAIOpponentPlayerIndex;
	if (!IsMulliganPendingForPlayer(PlayerIndex))
	{
		return false;
	}

	TArray<FGuid> OptionIds;
	GetPendingMulliganChoiceOptions(PlayerIndex, OptionIds);
	TArray<FTCGCardInstance> OpeningCards;
	for (const FGuid& OptionId : OptionIds)
	{
		if (const FTCGCardInstance* Card = FindCardInstance(OptionId))
		{
			OpeningCards.Add(*Card);
		}
	}
	OpeningCards.Sort([](const FTCGCardInstance& Left, const FTCGCardInstance& Right)
	{
		return MakeTestAICardStableKey(Left) < MakeTestAICardStableKey(Right);
	});

	int32 DeckCardCount = 0;
	float DeckCardValueTotal = 0.0f;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex == PlayerIndex && Card.Location == ETCGCardLocation::Deck)
		{
			DeckCardCount++;
			DeckCardValueTotal += TestAIScoreCardInHand(*this, Card, PlayerIndex);
		}
	}

	float BestScore = TestAIImpossibleScore;
	uint32 BestKeepMask = 0;
	const uint32 CombinationCount = 1u << FMath::Min(OpeningCards.Num(), 30);
	for (uint32 KeepMask = 0; KeepMask < CombinationCount; ++KeepMask)
	{
		float Score = 0.0f;
		float ReturnedCardValueTotal = 0.0f;
		int32 ReturnCount = 0;
		for (int32 CardIndex = 0; CardIndex < OpeningCards.Num(); ++CardIndex)
		{
			const FTCGCardInstance& Card = OpeningCards[CardIndex];
			if ((KeepMask & (1u << CardIndex)) != 0)
			{
				Score += 0.38f * TestAIScoreCardInHand(*this, Card, PlayerIndex);
			}
			else
			{
				ReturnCount++;
				ReturnedCardValueTotal += TestAIScoreCardInHand(*this, Card, PlayerIndex);
			}
		}

		if (ReturnCount > 0)
		{
			const float ReplacementPoolSize =
				static_cast<float>(FMath::Max(1, DeckCardCount + ReturnCount));
			const float ExpectedReplacementValue =
				(DeckCardValueTotal + ReturnedCardValueTotal) / ReplacementPoolSize;
			Score += 0.38f * ReturnCount * ExpectedReplacementValue;
		}
		Score -= 1.5f * ReturnCount;

		if (Score > BestScore + KINDA_SMALL_NUMBER
			|| (FMath::IsNearlyEqual(Score, BestScore)
				&& FMath::CountBits(KeepMask) > FMath::CountBits(BestKeepMask)))
		{
			BestScore = Score;
			BestKeepMask = KeepMask;
		}
	}

	TArray<FGuid> CardsToReturn;
	for (int32 CardIndex = 0; CardIndex < OpeningCards.Num(); ++CardIndex)
	{
		if ((BestKeepMask & (1u << CardIndex)) == 0)
		{
			CardsToReturn.Add(OpeningCards[CardIndex].CardInstanceId);
		}
	}

	UE_LOG(LogTemp, Display,
		TEXT("TCG TestAI: Player %d mulligan returns %d/%d cards (plan score %.1f)."),
		PlayerIndex,
		CardsToReturn.Num(),
		OpeningCards.Num(),
		BestScore);
	SubmitPendingMulliganChoice(PlayerIndex, CardsToReturn);
	// A stale submission can clear/resume while returning false. The attempt still
	// consumed this think tick; always re-poll authoritative state next time.
	return true;
}

bool ATCG_GameState::TryResolveTestAIPendingChoice()
{
	const int32 PlayerIndex = TestAIOpponentPlayerIndex;
	if (PendingExtraDeckToHandChoice.bIsPending
		&& PendingExtraDeckToHandChoice.PlayerIndex == PlayerIndex)
	{
		FGuid BestCardId;
		float BestScore = TestAIImpossibleScore;
		FString BestKey;
		for (const FGuid& OptionId : PendingExtraDeckToHandChoice.EligibleCardInstanceIds)
		{
			const FTCGCardInstance* Card = FindCardInstance(OptionId);
			if (!Card)
			{
				continue;
			}
			const float Score = TestAIScoreCardInHand(*this, *Card, PlayerIndex);
			const FString Key = MakeTestAICardStableKey(*Card);
			if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
			{
				BestCardId = OptionId;
				BestScore = Score;
				BestKey = Key;
			}
		}
		if (!BestCardId.IsValid()
			&& !PendingExtraDeckToHandChoice.EligibleCardInstanceIds.IsEmpty())
		{
			BestCardId = PendingExtraDeckToHandChoice.EligibleCardInstanceIds[0];
		}
		if (BestCardId.IsValid())
		{
			SubmitExtraDeckToHandChoice(PlayerIndex, BestCardId);
		}
		return true;
	}
	if (PendingOptionalEffectChoice.bIsPending
		&& PendingOptionalEffectChoice.PlayerIndex == PlayerIndex)
	{
		if (PendingOptionalEffectChoice.bOrderingMultipleEffects)
		{
			float BestScore = TestAIImpossibleScore;
			FGuid BestOptionId;
			FString BestKey;
			for (int32 OptionIndex = 0;
				OptionIndex < PendingOptionalEffectChoice.EligibleOptionIds.Num();
				++OptionIndex)
			{
				if (!PendingOptionalEffectChoice.EligibleSourceCardInstanceIds.IsValidIndex(OptionIndex)
					|| !PendingOptionalEffectChoice.EligibleEffectIds.IsValidIndex(OptionIndex)
					|| !PendingOptionalEffectChoice.EligibleTriggers.IsValidIndex(OptionIndex))
				{
					continue;
				}
				// The authority keeps the full triggering context alongside the sanitized
				// chooser snapshot. Prefer it so response effects can evaluate the actual
				// trigger target/materials instead of a definition-only reconstruction.
				FTCGEffectChainEntry Entry;
				if (OptionalEffectOrderingCandidateEntries.IsValidIndex(OptionIndex))
				{
					Entry = OptionalEffectOrderingCandidateEntries[OptionIndex];
				}
				else if (!TestAIFindEffectRef(
					*this,
					PendingOptionalEffectChoice.EligibleSourceCardInstanceIds[OptionIndex],
					PendingOptionalEffectChoice.EligibleEffectIds[OptionIndex],
					PendingOptionalEffectChoice.EligibleTriggers[OptionIndex],
					Entry))
				{
					continue;
				}
				const float Score = TestAIGetOrderingPriority(*this, Entry, PlayerIndex);
				const FString Key = FString::Printf(
					TEXT("%s|%s"),
					*Entry.SourceCardDefinitionId.ToString(),
					*Entry.EffectId.ToString());
				if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
				{
					BestScore = Score;
					BestOptionId = PendingOptionalEffectChoice.EligibleOptionIds[OptionIndex];
					BestKey = Key;
				}
			}

			const bool bMayFinish = PendingOptionalEffectChoice.bCanDecline
				&& !PendingOptionalEffectChoice.bOrderingRequiredEffects;
			if ((!BestOptionId.IsValid() || BestScore <= 0.0f) && bMayFinish)
			{
				SubmitPendingOptionalEffectOrderChoice(PlayerIndex, FGuid(), true);
			}
			else if (BestOptionId.IsValid())
			{
				SubmitPendingOptionalEffectOrderChoice(PlayerIndex, BestOptionId, false);
			}
			else if (!PendingOptionalEffectChoice.EligibleOptionIds.IsEmpty())
			{
				// Mandatory ordering must never wait forever because presentation metadata
				// was incomplete. These opaque IDs were authored and validated by the server.
				SubmitPendingOptionalEffectOrderChoice(
					PlayerIndex,
					PendingOptionalEffectChoice.EligibleOptionIds[0],
					false);
			}
			return true;
		}

		FTCGEffectChainEntry Context;
		const bool bHasContext = GetActivePendingChoiceEffectContext(Context);
		const float OpportunityScore = bHasContext
			? TestAIScoreEffectOpportunity(*this, Context, PlayerIndex)
			: 1.0f;
		const bool bAccept = !PendingOptionalEffectChoice.bCanDecline
			|| OpportunityScore > 0.0f;
		UE_LOG(LogTemp, Display,
			TEXT("TCG TestAI: Player %d %s optional effect %s (score %.1f)."),
			PlayerIndex,
			bAccept ? TEXT("accepts") : TEXT("declines"),
			*PendingOptionalEffectChoice.EffectId.ToString(),
			OpportunityScore);
		SubmitPendingOptionalEffectChoice(PlayerIndex, bAccept);
		return true;
	}

	if (PendingEffectTargetChoice.bIsPending
		&& PendingEffectTargetChoice.PlayerIndex == PlayerIndex)
	{
		FTCGEffectChainEntry Context;
		GetActivePendingChoiceEffectContext(Context);
		const int32 DeclarationStepIndex = SuspendedEffectNextStepIndex > 0
			? SuspendedEffectNextStepIndex - 1
			: INDEX_NONE;
		const FTestAITargetUse TargetUse = TestAIGetTargetUse(
			Context,
			DeclarationStepIndex);
		bool bHasFreshEnemyBurnTarget = false;
		if (TargetUse.bBurn)
		{
			for (const FGuid& OptionId : PendingEffectTargetChoice.EligibleCardInstanceIds)
			{
				const FTCGCardInstance* Candidate = FindCardInstance(OptionId);
				if (Candidate
					&& Candidate->OwnerPlayerIndex != PlayerIndex
					&& TestAIGetActiveBurnTurns(*Candidate) <= 0)
				{
					bHasFreshEnemyBurnTarget = true;
					break;
				}
			}
		}
		float BestScore = TestAIImpossibleScore;
		FGuid BestCardId;
		FString BestKey;
		for (const FGuid& OptionId : PendingEffectTargetChoice.EligibleCardInstanceIds)
		{
			const FTCGCardInstance* Card = FindCardInstance(OptionId);
			if (!Card)
			{
				continue;
			}
			const float Score = TestAIScoreTargetCandidate(
				*this,
				PlayerIndex,
				Context,
				DeclarationStepIndex,
				*Card,
				bHasFreshEnemyBurnTarget);
			const FString Key = MakeTestAICardStableKey(*Card);
			if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
			{
				BestScore = Score;
				BestCardId = OptionId;
				BestKey = Key;
			}
		}
		if (BestCardId.IsValid())
		{
			SubmitPendingEffectTargetChoice(PlayerIndex, BestCardId);
		}
		else if (PendingEffectTargetChoice.bCanCancel)
		{
			CancelPendingEffectTargetChoice(PlayerIndex);
		}
		else if (!PendingEffectTargetChoice.EligibleCardInstanceIds.IsEmpty())
		{
			SubmitPendingEffectTargetChoice(
				PlayerIndex,
				PendingEffectTargetChoice.EligibleCardInstanceIds[0]);
		}
		return true;
	}

	if (PendingDiscardChoice.bIsPending
		&& PendingDiscardChoice.PlayerIndex == PlayerIndex)
	{
		struct FDiscardOption
		{
			FGuid Id;
			float Cost = 0.0f;
			bool bMatchesRequiredFilter = false;
			FString Key;
		};
		TArray<FDiscardOption> Options;
		for (const FGuid& OptionId : PendingDiscardChoice.EligibleCardInstanceIds)
		{
			const FTCGCardInstance* Card = FindCardInstance(OptionId);
			if (!Card)
			{
				continue;
			}
			FDiscardOption& Option = Options.AddDefaulted_GetRef();
			Option.Id = OptionId;
			Option.Key = MakeTestAICardStableKey(*Card);
			Option.bMatchesRequiredFilter = IsCardEligibleForEffectTarget(
				*Card,
				PendingDiscardChoice.RequiredCardFilter,
				PlayerIndex,
				PendingDiscardChoice.SourceCardInstanceId);
			Option.Cost = TestAIScoreCardInHand(*this, *Card, PlayerIndex)
				- TestAIScoreCardInGraveyard(*this, *Card, PlayerIndex);
			if (PendingDiscardChoice.MoveReason == ETCGCardMoveReason::CardEffect)
			{
				Option.Cost -= 7.0f * TestAICountEffectsWithSourceLocation(
					*this, *Card, ETCGCardLocation::Graveyard);
			}
		}
		Options.Sort([](const FDiscardOption& Left, const FDiscardOption& Right)
		{
			return Left.Cost < Right.Cost - KINDA_SMALL_NUMBER
				|| (FMath::IsNearlyEqual(Left.Cost, Right.Cost) && Left.Key < Right.Key);
		});

		TArray<FGuid> ChosenIds;
		for (const FDiscardOption& Option : Options)
		{
			if (ChosenIds.Num() >= PendingDiscardChoice.RequiredFilteredSelectionCount)
			{
				break;
			}
			if (Option.bMatchesRequiredFilter)
			{
				ChosenIds.Add(Option.Id);
			}
		}
		for (const FDiscardOption& Option : Options)
		{
			if (ChosenIds.Num() >= PendingDiscardChoice.RequiredCount)
			{
				break;
			}
			ChosenIds.AddUnique(Option.Id);
		}
		SubmitPendingDiscardChoice(PlayerIndex, ChosenIds);
		return true;
	}

	if (PendingGraveyardToDeckChoice.bIsPending
		&& PendingGraveyardToDeckChoice.PlayerIndex == PlayerIndex)
	{
		TArray<FTestAICardChoice> Options;
		for (const FGuid& OptionId : PendingGraveyardToDeckChoice.EligibleCardInstanceIds)
		{
			if (const FTCGCardInstance* Card = FindCardInstance(OptionId))
			{
				FTestAICardChoice& Option = Options.AddDefaulted_GetRef();
				Option.CardInstanceId = OptionId;
				Option.StableKey = MakeTestAICardStableKey(*Card);
				Option.Score = PendingGraveyardToDeckChoice.Destination == ETCGDeckPlacementDestination::Top
					? -TestAIScoreCardInHand(*this, *Card, PlayerIndex)
					: TestAIScoreCardInGraveyard(*this, *Card, PlayerIndex);
			}
		}
		Options.Sort([](const FTestAICardChoice& Left, const FTestAICardChoice& Right)
		{
			return Left.Score < Right.Score - KINDA_SMALL_NUMBER
				|| (FMath::IsNearlyEqual(Left.Score, Right.Score) && Left.StableKey < Right.StableKey);
		});
		const int32 ChoiceCount = PendingGraveyardToDeckChoice.bAllowPartialSelection
			? PendingGraveyardToDeckChoice.MinimumCount
			: PendingGraveyardToDeckChoice.RequiredCount;
		TArray<FGuid> ChosenIds;
		for (int32 Index = 0; Index < Options.Num() && Index < ChoiceCount; ++Index)
		{
			ChosenIds.Add(Options[Index].CardInstanceId);
		}
		SubmitPendingGraveyardToDeckChoice(PlayerIndex, ChosenIds);
		return true;
	}

	if (PendingHandToTopDeckChoice.bIsPending
		&& PendingHandToTopDeckChoice.PlayerIndex == PlayerIndex)
	{
		TArray<FTestAICardChoice> Options;
		for (const FGuid& OptionId : PendingHandToTopDeckChoice.EligibleCardInstanceIds)
		{
			if (const FTCGCardInstance* Card = FindCardInstance(OptionId))
			{
				FTestAICardChoice& Option = Options.AddDefaulted_GetRef();
				Option.CardInstanceId = OptionId;
				Option.Score = TestAIScoreCardInHand(*this, *Card, PlayerIndex);
				Option.StableKey = MakeTestAICardStableKey(*Card);
			}
		}
		Options.Sort([](const FTestAICardChoice& Left, const FTestAICardChoice& Right)
		{
			return Left.Score < Right.Score - KINDA_SMALL_NUMBER
				|| (FMath::IsNearlyEqual(Left.Score, Right.Score) && Left.StableKey < Right.StableKey);
		});
		TArray<FGuid> ChosenIds;
		for (int32 Index = 0;
			Index < Options.Num() && Index < PendingHandToTopDeckChoice.RequiredCount;
			++Index)
		{
			ChosenIds.Add(Options[Index].CardInstanceId);
		}
		SubmitPendingHandToTopDeckChoice(PlayerIndex, ChosenIds);
		return true;
	}

	if (PendingPlayToEmptyZoneChoice.bIsPending
		&& PendingPlayToEmptyZoneChoice.PlayerIndex == PlayerIndex)
	{
		const FGuid CardId = PendingPlayToEmptyZoneChoice.CardToPlayInstanceId.IsValid()
			? PendingPlayToEmptyZoneChoice.CardToPlayInstanceId
			: PendingPlayToEmptyZoneChoice.SourceCardInstanceId;
		const FTCGCardInstance* Card = FindCardInstance(CardId);
		float BestScore = PendingPlayToEmptyZoneChoice.bCanAddToHandInstead && Card
			? TestAIScoreCardInHand(*this, *Card, PlayerIndex) + 8.0f
			: TestAIImpossibleScore;
		FName BestZoneId = NAME_None;
		FString BestKey = TEXT("HAND");
		if (Card)
		{
			for (const FName ZoneId : PendingPlayToEmptyZoneChoice.EligibleZoneIds)
			{
				const float Score = TestAIScoreZoneForCard(*this, PlayerIndex, *Card, ZoneId);
				const FString Key = ZoneId.ToString();
				if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
				{
					BestScore = Score;
					BestZoneId = ZoneId;
					BestKey = Key;
				}
			}
		}
		SubmitPendingPlayToEmptyZoneChoice(PlayerIndex, BestZoneId);
		return true;
	}

	if (PendingAttachSourceToWaterUnitChoice.bIsPending
		&& PendingAttachSourceToWaterUnitChoice.PlayerIndex == PlayerIndex)
	{
		float BestScore = TestAIImpossibleScore;
		FGuid BestCardId;
		FString BestKey;
		for (const FGuid& OptionId : PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds)
		{
			const FTCGCardInstance* Card = FindCardInstance(OptionId);
			if (!Card)
			{
				continue;
			}
			const float Score = TestAIScoreCardAtCurrentLocation(*this, *Card, PlayerIndex);
			const FString Key = MakeTestAICardStableKey(*Card);
			if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
			{
				BestScore = Score;
				BestCardId = OptionId;
				BestKey = Key;
			}
		}
		if (!BestCardId.IsValid()
			&& !PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds.IsEmpty())
		{
			BestCardId = PendingAttachSourceToWaterUnitChoice.EligibleTargetCardInstanceIds[0];
		}
		SubmitPendingAttachSourceToWaterUnitChoice(PlayerIndex, BestCardId);
		return true;
	}

	if (PendingRevealDeckChoice.bIsPending
		&& PendingRevealDeckChoice.PlayerIndex == PlayerIndex)
	{
		float BestScore = TestAIImpossibleScore;
		FGuid BestCardId;
		FString BestKey;
		for (const FGuid& OptionId : PendingRevealDeckChoice.EligibleCardInstanceIds)
		{
			const FTCGCardInstance* Card = FindCardInstance(OptionId);
			if (!Card)
			{
				continue;
			}
			const float Score = PendingRevealDeckChoice.bPlayChosenCardAndBottomRest
				? TestAIScoreProjectedBoardCard(*this, *Card, PlayerIndex)
				: TestAIScoreCardInHand(*this, *Card, PlayerIndex);
			const FString Key = MakeTestAICardStableKey(*Card);
			if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
			{
				BestScore = Score;
				BestCardId = OptionId;
				BestKey = Key;
			}
		}
		if (!BestCardId.IsValid()
			&& !PendingRevealDeckChoice.EligibleCardInstanceIds.IsEmpty())
		{
			BestCardId = PendingRevealDeckChoice.EligibleCardInstanceIds[0];
		}
		SubmitPendingRevealDeckChoice(PlayerIndex, BestCardId);
		return true;
	}

	if (PendingPlayGraveyardCardToEmptyZoneChoice.bIsPending
		&& PendingPlayGraveyardCardToEmptyZoneChoice.PlayerIndex == PlayerIndex)
	{
		FTestAICardChoice BestChoice;
		for (int32 PairIndex = 0;
			PairIndex < PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairCardInstanceIds.Num();
			++PairIndex)
		{
			if (!PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairZoneIds.IsValidIndex(PairIndex))
			{
				continue;
			}
			const FGuid CardId =
				PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairCardInstanceIds[PairIndex];
			const FName ZoneId =
				PendingPlayGraveyardCardToEmptyZoneChoice.EligiblePairZoneIds[PairIndex];
			const FTCGCardInstance* Card = FindCardInstance(CardId);
			if (!Card)
			{
				continue;
			}
			if (!TestAIIsEffectZoneLegalForCard(
				*this,
				PlayerIndex,
				*Card,
				ZoneId,
				PendingPlayGraveyardCardToEmptyZoneChoice.bAllowOccupiedZones))
			{
				continue;
			}

			int32 PaidAetherCost = GetEffectiveCardPlayCost(CardId);
			FGuid ExistingStackId;
			if (FindStackIdInZone(ZoneId, ExistingStackId))
			{
				if (const FTCGCardInstance* CurrentActiveCard =
					FindTopCardInStack(ExistingStackId))
				{
					PaidAetherCost = FMath::Max(
						0,
						PaidAetherCost - CurrentActiveCard->Cost);
				}
			}
			const float AetherPaymentPenalty =
				PendingPlayGraveyardCardToEmptyZoneChoice.bPayAetherCost
					? 8.0f * PaidAetherCost
					: 0.0f;
			const float Score = TestAIScoreZoneForCard(*this, PlayerIndex, *Card, ZoneId)
				- 0.25f * TestAIScoreCardInGraveyard(*this, *Card, PlayerIndex)
				- AetherPaymentPenalty;
			const FString Key =
				MakeTestAICardStableKey(*Card) + TEXT("|") + ZoneId.ToString();
			if (IsTestAIBetterChoice(Score, Key, BestChoice.Score, BestChoice.StableKey))
			{
				BestChoice.CardInstanceId = CardId;
				BestChoice.ZoneId = ZoneId;
				BestChoice.Score = Score;
				BestChoice.StableKey = Key;
			}
		}
		if (BestChoice.CardInstanceId.IsValid() && !BestChoice.ZoneId.IsNone())
		{
			SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
				PlayerIndex,
				BestChoice.CardInstanceId,
				BestChoice.ZoneId);
		}
		else if (PendingPlayGraveyardCardToEmptyZoneChoice.bCanCancel)
		{
			CancelPendingPlayGraveyardCardToEmptyZoneChoice(PlayerIndex);
		}
		return true;
	}

	if (PendingGraveyardCardsToHandAndTopDeckChoice.bIsPending
		&& PendingGraveyardCardsToHandAndTopDeckChoice.PlayerIndex == PlayerIndex)
	{
		TArray<FTestAICardChoice> Options;
		for (const FGuid& OptionId : PendingGraveyardCardsToHandAndTopDeckChoice.EligibleCardInstanceIds)
		{
			if (const FTCGCardInstance* Card = FindCardInstance(OptionId))
			{
				FTestAICardChoice& Option = Options.AddDefaulted_GetRef();
				Option.CardInstanceId = OptionId;
				Option.Score = TestAIScoreCardInHand(*this, *Card, PlayerIndex);
				Option.StableKey = MakeTestAICardStableKey(*Card);
			}
		}
		Options.Sort([](const FTestAICardChoice& Left, const FTestAICardChoice& Right)
		{
			return Left.Score > Right.Score + KINDA_SMALL_NUMBER
				|| (FMath::IsNearlyEqual(Left.Score, Right.Score) && Left.StableKey < Right.StableKey);
		});
		if (Options.Num() >= 2)
		{
			SubmitPendingGraveyardCardsToHandAndTopDeckChoice(
				PlayerIndex,
				Options[0].CardInstanceId,
				Options[1].CardInstanceId);
		}
		return true;
	}

	if (PendingRemoveMaterialChoice.bIsPending
		&& PendingRemoveMaterialChoice.PlayerIndex == PlayerIndex)
	{
		float BestScore = TNumericLimits<float>::Max();
		FGuid BestCardId;
		FString BestKey;
		for (const FGuid& OptionId : PendingRemoveMaterialChoice.EligibleMaterialCardInstanceIds)
		{
			const FTCGCardInstance* Card = FindCardInstance(OptionId);
			if (!Card)
			{
				continue;
			}
			const float Score = TestAIScoreProjectedBoardCard(*this, *Card, PlayerIndex)
				+ 10.0f * TestAICountEffectsWithSourceLocation(*this, *Card, ETCGCardLocation::Board);
			const FString Key = MakeTestAICardStableKey(*Card);
			if (Score < BestScore - KINDA_SMALL_NUMBER
				|| (FMath::IsNearlyEqual(Score, BestScore) && (BestKey.IsEmpty() || Key < BestKey)))
			{
				BestScore = Score;
				BestCardId = OptionId;
				BestKey = Key;
			}
		}
		if (!BestCardId.IsValid()
			&& !PendingRemoveMaterialChoice.EligibleMaterialCardInstanceIds.IsEmpty())
		{
			BestCardId = PendingRemoveMaterialChoice.EligibleMaterialCardInstanceIds[0];
		}
		SubmitPendingRemoveMaterialChoice(PlayerIndex, BestCardId);
		return true;
	}

	if (PendingSwapOpponentUnitZonesChoice.bIsPending
		&& PendingSwapOpponentUnitZonesChoice.PlayerIndex == PlayerIndex)
	{
		float BestScore = TestAIImpossibleScore;
		FGuid FirstId;
		FGuid SecondId;
		FString BestKey;
		const TArray<FGuid>& Options = PendingSwapOpponentUnitZonesChoice.EligibleTargetCardInstanceIds;
		for (int32 FirstIndex = 0; FirstIndex < Options.Num(); ++FirstIndex)
		{
			for (int32 SecondIndex = FirstIndex + 1; SecondIndex < Options.Num(); ++SecondIndex)
			{
				const FTCGCardInstance* First = FindCardInstance(Options[FirstIndex]);
				const FTCGCardInstance* Second = FindCardInstance(Options[SecondIndex]);
				if (!First || !Second)
				{
					continue;
				}
				const float Score = FMath::Abs(
					static_cast<float>(GetFinalAttack(First->CardInstanceId)
						- GetFinalAttack(Second->CardInstanceId)));
				const FString Key = MakeTestAICardStableKey(*First)
					+ TEXT("|") + MakeTestAICardStableKey(*Second);
				if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
				{
					BestScore = Score;
					FirstId = First->CardInstanceId;
					SecondId = Second->CardInstanceId;
					BestKey = Key;
				}
			}
		}
		if ((!FirstId.IsValid() || !SecondId.IsValid()) && Options.Num() >= 2)
		{
			FirstId = Options[0];
			SecondId = Options[1];
		}
		SubmitPendingSwapOpponentUnitZonesChoice(PlayerIndex, FirstId, SecondId);
		return true;
	}

	return false;
}

bool ATCG_GameState::TryMakeTestAIBattleSelection()
{
	const int32 PlayerIndex = TestAIOpponentPlayerIndex;
	if (!IsAwaitingBattleSelectionForPlayer(PlayerIndex)
		|| BattleEligibleCardInstanceIds.IsEmpty())
	{
		return false;
	}

	const FTCGCardInstance* SelectedAttacker = FindCardInstance(
		SelectedBattleAttackerCardInstanceId);
	float BestScore = TestAIImpossibleScore;
	FGuid BestCardId;
	FString BestKey;
	for (const FGuid& OptionId : BattleEligibleCardInstanceIds)
	{
		const FTCGCardInstance* Card = FindCardInstance(OptionId);
		if (!Card)
		{
			continue;
		}

		float Score = 0.0f;
		if (BattleSelectionStage == ETCGBattleSelectionStage::ChooseAttacker)
		{
			Score = 10.0f * GetFinalAttack(OptionId)
				+ 5.0f * GetCurrentDefense(OptionId)
				+ 4.0f * GetCardsUnderneathCount(OptionId);
		}
		else if (BattleSelectionStage == ETCGBattleSelectionStage::ChooseTarget
			&& SelectedAttacker)
		{
			const int32 AttackerAttack = FMath::Max(
				0,
				GetFinalAttack(SelectedAttacker->CardInstanceId));
			const int32 AttackerDefense = FMath::Max(
				0,
				GetCurrentDefense(SelectedAttacker->CardInstanceId));
			const int32 TargetAttack = FMath::Max(0, GetFinalAttack(OptionId));
			const int32 TargetDefense = FMath::Max(0, GetCurrentDefense(OptionId));
			const bool bProjectedRetaliationPrevented =
				TestAIProjectsRetaliationPrevention(*this, *SelectedAttacker);
			Score = TestAIScoreProjectedBattleExchange(
				AttackerAttack,
				AttackerDefense,
				TargetAttack,
				TargetDefense,
				SelectedAttacker->Cost
					+ GetCardsUnderneathCount(SelectedAttacker->CardInstanceId),
				Card->Cost + GetCardsUnderneathCount(OptionId),
				bProjectedRetaliationPrevented);
		}

		const FString Key = MakeTestAICardStableKey(*Card);
		if (IsTestAIBetterChoice(Score, Key, BestScore, BestKey))
		{
			BestScore = Score;
			BestCardId = OptionId;
			BestKey = Key;
		}
	}

	if (!BestCardId.IsValid())
	{
		BestCardId = BattleEligibleCardInstanceIds[0];
	}
	return SubmitBattleCardSelection(PlayerIndex, BestCardId);
}

bool ATCG_GameState::TryActivateTestAIMainPhaseEffect()
{
	const int32 PlayerIndex = TestAIOpponentPlayerIndex;
	if (CurrentPhase != ETCGMatchPhase::Placement
		|| CurrentTurnPlayerIndex != PlayerIndex
		|| !CanPlayerActInPlacementStep(PlayerIndex))
	{
		return false;
	}

	FTestAICardChoice BestChoice;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex
			|| TestAIManualActivationAttemptTurnByCard.FindRef(Card.CardInstanceId) == TurnNumber
			|| !CanActivateMainPhaseCardEffect(PlayerIndex, Card.CardInstanceId))
		{
			continue;
		}
		TArray<FGuid> EffectSourceCardInstanceIds;
		TArray<FTCGCardEffectRef> EffectRefs;
		GetInheritedEffectRefsForUnit(
			Card.CardInstanceId,
			EffectSourceCardInstanceIds,
			EffectRefs);
		for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
		{
			if (!EffectSourceCardInstanceIds.IsValidIndex(EffectIndex))
			{
				continue;
			}

			const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
			if (EffectRef.Trigger != ETCGEffectTrigger::OnMainPhaseActivated)
			{
				continue;
			}
			const FTCGCardInstance* EffectSourceCard = FindCardInstance(
				EffectSourceCardInstanceIds[EffectIndex]);
			if (!EffectSourceCard)
			{
				continue;
			}

			FTCGEffectChainEntry Entry;
			Entry.SourceCardInstanceId = EffectSourceCard->CardInstanceId;
			Entry.SourceCardDefinitionId = EffectSourceCard->CardDefinitionId;
			Entry.SourceLocationAtActivation = EffectSourceCard->Location;
			Entry.SourceZoneIdAtActivation = EffectSourceCard->ZoneId;
			Entry.ControllerPlayerIndex = PlayerIndex;
			Entry.TargetCardInstanceId = Card.CardInstanceId;
			Entry.TargetZoneIdAtActivation = Card.ZoneId;
			Entry.EffectId = EffectRef.EffectId;
			Entry.Trigger = EffectRef.Trigger;
			Entry.EffectRef = EffectRef;
			const float Score = TestAIScoreEffectOpportunity(*this, Entry, PlayerIndex);
			const FString Key = FString::Printf(
				TEXT("%s|%s|%s|%08d"),
				*MakeTestAICardStableKey(Card),
				*MakeTestAICardStableKey(*EffectSourceCard),
				*EffectRef.EffectId.ToString(),
				EffectIndex);
			if (IsTestAIBetterChoice(Score, Key, BestChoice.Score, BestChoice.StableKey))
			{
				BestChoice.CardInstanceId = Card.CardInstanceId;
				BestChoice.Score = Score;
				BestChoice.StableKey = Key;
			}
		}
	}

	if (!BestChoice.CardInstanceId.IsValid() || BestChoice.Score <= 0.0f)
	{
		return false;
	}
	TestAIManualActivationAttemptTurnByCard.Add(BestChoice.CardInstanceId, TurnNumber);
	return ActivateMainPhaseCardEffect(PlayerIndex, BestChoice.CardInstanceId);
}

bool ATCG_GameState::TryMakeTestAIPlacement()
{
	const int32 PlayerIndex = TestAIOpponentPlayerIndex;
	if (!CanPlayerActInPlacementStep(PlayerIndex))
	{
		return false;
	}

	TArray<FTCGCardInstance> HandCards;
	GetCardsInHand(PlayerIndex, HandCards);
	FTestAICardChoice BestChoice;
	for (const FTCGCardInstance& Card : HandCards)
	{
		for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
		{
			const FName ZoneId = GetFieldZoneId(PlayerIndex, FieldIndex);
			// This authoritative query enforces both new-Unit and discounted overlay
			// legality together with the per-turn lane lock.
			if (!CanPlayerPlayCardToZone(PlayerIndex, Card.CardInstanceId, ZoneId))
			{
				continue;
			}
			const float Score = TestAIScoreZoneForCard(*this, PlayerIndex, Card, ZoneId);
			const FString Key = MakeTestAICardStableKey(Card) + TEXT("|") + ZoneId.ToString();
			if (IsTestAIBetterChoice(Score, Key, BestChoice.Score, BestChoice.StableKey))
			{
				BestChoice.CardInstanceId = Card.CardInstanceId;
				BestChoice.ZoneId = ZoneId;
				BestChoice.Score = Score;
				BestChoice.StableKey = Key;
			}
		}
	}

	if (!BestChoice.CardInstanceId.IsValid() || BestChoice.ZoneId.IsNone())
	{
		return false;
	}

	const FTCGCardInstance* ChosenCard = FindCardInstance(BestChoice.CardInstanceId);
	UE_LOG(LogTemp, Display,
		TEXT("TCG TestAI: Player %d plays %s to %s (score %.1f)."),
		PlayerIndex,
		ChosenCard ? *ChosenCard->CardDefinitionId.ToString() : TEXT("Unknown"),
		*BestChoice.ZoneId.ToString(),
		BestChoice.Score);
	return PlayerPlayCardToZone(
		PlayerIndex,
		BestChoice.CardInstanceId,
		BestChoice.ZoneId,
		true);
}

bool ATCG_GameState::TryEndTestAIActionTurn()
{
	const int32 PlayerIndex = TestAIOpponentPlayerIndex;
	if (!CanPlayerEndTurn(PlayerIndex))
	{
		return false;
	}

	UE_LOG(LogTemp, Display,
		TEXT("TCG TestAI: Player %d ends its action turn."),
		PlayerIndex);
	return EndPlayerTurn(PlayerIndex);
}

void ATCG_GameState::RefreshClientsAfterTestAIAction() const
{
	if (!GetWorld())
	{
		return;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientRefreshMatchHUD();
			Controller->PushServerPlayerChoicePresentation();
		}
	}
}
