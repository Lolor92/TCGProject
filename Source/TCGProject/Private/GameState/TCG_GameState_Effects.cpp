#include "GameState/TCG_GameState.h"
#include "GameState/TCG_CardQueryService.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_PresentationConstants.h"

static bool DoesCardNameMatchFilterForEffect(
const ATCG_GameState* GameState,
const FTCGCardInstance& Card,
const FTCGEffectTargetFilter& Filter);

static bool DoesCardMatchGenericEffectFilter(
const ATCG_GameState* GameState,
const FTCGCardInstance& Card,
const FTCGEffectTargetFilter& Filter,
int32 ControllerPlayerIndex,
const FGuid& SourceCardInstanceId);

static int32 ResolveFieldIndexForCardZone(
	const FTCGCardInstance& Card,
	const FName ZoneId)
{
	for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
	{
		if (ZoneId == ATCG_GameState::GetFieldZoneId(Card.OwnerPlayerIndex, FieldIndex))
		{
			return FieldIndex;
		}
	}
	return INDEX_NONE;
}

static bool IsCardAdjacentToEffectSource(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Card,
	const FGuid& SourceCardInstanceId)
{
	if (!GameState || Card.Location != ETCGCardLocation::Board)
	{
		return false;
	}

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
	if (!SourceCard)
	{
		return false;
	}

	const FName SourceZoneId = SourceCard->Location == ETCGCardLocation::Board
		? SourceCard->ZoneId
		: SourceCard->LastBoardZoneId;
	const int32 SourceFieldIndex = ResolveFieldIndexForCardZone(*SourceCard, SourceZoneId);
	const int32 CandidateFieldIndex = ResolveFieldIndexForCardZone(Card, Card.ZoneId);
	if (SourceFieldIndex == INDEX_NONE || CandidateFieldIndex == INDEX_NONE)
	{
		return false;
	}

	if (Card.OwnerPlayerIndex == SourceCard->OwnerPlayerIndex)
	{
		return ATCG_GameState::GetFieldZoneGridDistance(
			SourceFieldIndex,
			CandidateFieldIndex) == 1;
	}

	if (Card.OwnerPlayerIndex != 1 - SourceCard->OwnerPlayerIndex)
	{
		return false;
	}

	const int32 FacingFieldIndex = ATCG_GameState::GetOpposingFieldZoneIndex(SourceFieldIndex);
	return ATCG_GameState::GetFieldZoneGridDistance(
		CandidateFieldIndex,
		FacingFieldIndex) <= 1;
}

static bool DoesCardPrintOnPlayEffect(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& Card)
{
	if (!GameState)
	{
		return false;
	}

	TArray<FTCGCardEffectRef> EffectRefs;
	GameState->GetPrintedEffectRefsForCard(Card, EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnPlay))
		{
			return true;
		}
	}
	return false;
}

namespace
{
	static void NormalizeBurnStatus(FTCGCardInstance& Card)
	{
		Card.BurnStacks.RemoveAll([](const FTCGBurnStack& Status)
		{
			return Status.RemainingTurns <= 0;
		});

		// Burn is a single non-stacking status. Collapse legacy saves that contain
		// several entries without combining their damage. The latest application
		// owns attribution, while the longest remaining duration and latest tick
		// serial keep normalization from shortening or double-processing the status.
		if (Card.BurnStacks.Num() > 1)
		{
			int32 LatestStatusIndex = 0;
			int32 LongestRemainingTurns = 0;
			int32 LatestTickActionTurnSerial = INDEX_NONE;
			for (int32 StatusIndex = 0;
				StatusIndex < Card.BurnStacks.Num();
				++StatusIndex)
			{
				const FTCGBurnStack& Status = Card.BurnStacks[StatusIndex];
				LongestRemainingTurns = FMath::Max(
					LongestRemainingTurns,
					Status.RemainingTurns);
				LatestTickActionTurnSerial = FMath::Max(
					LatestTickActionTurnSerial,
					Status.LastTickActionTurnSerial);
				if (Status.AppliedActionTurnSerial
					>= Card.BurnStacks[LatestStatusIndex].AppliedActionTurnSerial)
				{
					LatestStatusIndex = StatusIndex;
				}
			}

			FTCGBurnStack ConsolidatedStatus =
				Card.BurnStacks[LatestStatusIndex];
			ConsolidatedStatus.RemainingTurns = LongestRemainingTurns;
			ConsolidatedStatus.LastTickActionTurnSerial =
				LatestTickActionTurnSerial;
			Card.BurnStacks.Reset(1);
			Card.BurnStacks.Add(MoveTemp(ConsolidatedStatus));
		}

		Card.BurnRemainingTurns = 0;
		Card.BurnDamagePerTick = 0;
		Card.BurnAppliedPlacementStepIndex = INDEX_NONE;
		for (FTCGBurnStack& Status : Card.BurnStacks)
		{
			// A missing authored value identifies legacy data. Preserve an explicit
			// current magnitude when possible; otherwise migrate it to ordinary Burn(1).
			Status.AuthoredDamagePerTick = Status.AuthoredDamagePerTick > 0
				? Status.AuthoredDamagePerTick
				: (Status.DamagePerTick > 0 ? Status.DamagePerTick : 1);
			Status.DamagePerTick = Status.DamagePerTick > 0
				? Status.DamagePerTick
				: Status.AuthoredDamagePerTick;
			Card.BurnRemainingTurns = FMath::Max(
				Card.BurnRemainingTurns,
				Status.RemainingTurns);
			Card.BurnDamagePerTick = Status.DamagePerTick;
			Card.BurnAppliedPlacementStepIndex = FMath::Max(
				Card.BurnAppliedPlacementStepIndex,
				Status.AppliedActionTurnSerial);
		}
	}

	static bool HasActiveBurnStatus(const FTCGCardInstance& Card)
	{
		return Card.BurnRemainingTurns > 0
			|| Card.BurnStacks.ContainsByPredicate([](const FTCGBurnStack& Status)
			{
				return Status.RemainingTurns > 0
					&& (Status.DamagePerTick > 0
						|| Status.AuthoredDamagePerTick > 0);
			});
	}

	static int32 ResolveSelectedTargetDeclarationStepIndex(
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectStep& Step);

	static FGuid ResolveSingleSelectedTargetForEffectStep(
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectStep& Step);

	static const TArray<FGuid>* ResolveSelectedTargetCollectionForEffectStep(
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectStep& Step);

	static FGuid ResolveUnitTargetForEffect(
		ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectStep& Step);

	static FGuid ResolveSourceUnitContextForEffect(
		const ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry);

	static bool DiscardSourcePreventMaterialLossByCardEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry);

static bool TryHandMaterialLossReplacementForCardEffect(
ATCG_GameState* GameState,
const FGuid& TargetTopCardInstanceId);

static bool AttackDetachTwoStealOneMaterial(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry);

static int32 ResolveOpponentDrawsByCardEffectResponses(
ATCG_GameState* GameState,
int32 DrawingPlayerIndex,
const FGuid& DrawEffectSourceCardId);


constexpr bool bLogEffectResolution = false;
	constexpr bool bAutoSubmitDebugDiscardChoice = false;
	constexpr bool bAutoSubmitDebugGraveyardToDeckChoice = false;
	constexpr bool bAutoSubmitDebugHandToTopDeckChoice = false;
	constexpr bool bAutoSubmitDebugPlayToEmptyZoneChoice = false;
	constexpr bool bAutoSubmitDebugAttachSourceToUnitChoice = false;
	constexpr bool bAutoSubmitDebugPlayGraveyardCardToEmptyZoneChoice = false;
	constexpr bool bAutoSubmitDebugDestroyedRecoveryChoice = false;
	constexpr bool bAutoSubmitDebugSwapOpponentUnitZonesChoice = false;

	const FName LegacyDebugEffect_Draw1 = "Debug_Draw1";
	const FName LegacyDebugEffect_GainAttackForCardsUnderneath = "Debug_GainAttackForCardsUnderneath";
	const FName LegacyDebugEffect_RemoveBottomOverlay = "Debug_RemoveBottomOverlay";

	static const TCHAR* GetTCGEffectStepDebugName(ETCGEffectStepType StepType)
	{
		switch (StepType)
		{
		case ETCGEffectStepType::Then: return TEXT("Then");
		case ETCGEffectStepType::AndAlso: return TEXT("AndAlso");
		case ETCGEffectStepType::DrawCards: return TEXT("DrawCards");
		case ETCGEffectStepType::DiscardCards: return TEXT("DiscardCards");
		case ETCGEffectStepType::ModifyAttack: return TEXT("ModifyAttack");
		case ETCGEffectStepType::ModifyDefense: return TEXT("ModifyDefense");
		case ETCGEffectStepType::SelectTarget: return TEXT("SelectTarget");
		case ETCGEffectStepType::MoveBottomOverlayToGraveyard: return TEXT("MoveBottomOverlayToGraveyard");
case ETCGEffectStepType::PlaySourceToEmptyZone: return TEXT("PlaySourceToEmptyZone");
		case ETCGEffectStepType::SendTopDeckCardToGraveyard: return TEXT("SendTopDeckCardToGraveyard");
		case ETCGEffectStepType::MoveGraveyardCardToHand: return TEXT("MoveGraveyardCardToHand");
		case ETCGEffectStepType::MoveGraveyardCardToTopDeck: return TEXT("MoveGraveyardCardToTopDeck");
		case ETCGEffectStepType::MoveGraveyardCardsToTopDeck: return TEXT("MoveGraveyardCardsToTopDeck");
		case ETCGEffectStepType::MoveGraveyardCardToBottomDeck: return TEXT("MoveGraveyardCardToBottomDeck");
		case ETCGEffectStepType::MoveHandCardToTopDeck: return TEXT("MoveHandCardToTopDeck");
		case ETCGEffectStepType::AttachSourceToWaterUnitMaterial: return TEXT("AttachSourceToWaterUnitMaterialLegacy");
		case ETCGEffectStepType::AttachSourceToUnitMaterial: return TEXT("AttachSourceToUnitMaterial");
		case ETCGEffectStepType::AttachGraveyardCardToSourceMaterial: return TEXT("AttachGraveyardCardToSourceMaterial");
		case ETCGEffectStepType::SendTopDeckCardsToGraveyard: return TEXT("SendTopDeckCardsToGraveyard");
		case ETCGEffectStepType::BoostAllOwnUnitsThisRound: return TEXT("BoostAllOwnUnitsThisRound");
		case ETCGEffectStepType::RevealTopDeckCardsAddElementToHand: return TEXT("RevealTopDeckCardsAddElementToHand");
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZone: return TEXT("PlayGraveyardCardToEmptyZone");
		case ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether: return TEXT("PlayGraveyardCardToEmptyZonePayAether");
		case ETCGEffectStepType::PlayGraveyardCardToZonePayAether: return TEXT("PlayGraveyardCardToZonePayAether");
		case ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether: return TEXT("PlaySourceFromGraveyardToEmptyZonePayAether");
            case ETCGEffectStepType::PlayGraveyardCardOnUnit: return TEXT("PlayGraveyardCardOnUnit");
            case ETCGEffectStepType::CannotBeDestroyedByCardEffects: return TEXT("CannotBeDestroyedByCardEffects");
		case ETCGEffectStepType::MoveGraveyardCardsToHandAndTopDeck: return TEXT("MoveGraveyardCardsToHandAndTopDeck");
		case ETCGEffectStepType::RemoveMaterialFromTargetUnit: return TEXT("RemoveMaterialFromTargetUnit");
		case ETCGEffectStepType::AttackMillTwoWaterBounceBattlingUnit: return TEXT("AttackMillTwoWaterBounceBattlingUnit");
		case ETCGEffectStepType::DiscardSourceDetachUpToTwoMaterialsFromTarget: return TEXT("DiscardSourceDetachUpToTwoMaterialsFromTarget");
		case ETCGEffectStepType::DestroyTargetUnitByCardEffect: return TEXT("DestroyTargetUnitByCardEffect");
		case ETCGEffectStepType::DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials: return TEXT("DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials");
		case ETCGEffectStepType::BanishSourceReturnTwoGraveyardCardsToBottomDeckBothDraw: return TEXT("BanishSourceReturnTwoGraveyardCardsToBottomDeckBothDraw");
		case ETCGEffectStepType::SwapTwoOpponentUnitsZones: return TEXT("SwapTwoOpponentUnitsZones");
		case ETCGEffectStepType::SwapUnitZones: return TEXT("SwapUnitZones");
		case ETCGEffectStepType::CheckMaterialCount: return TEXT("CheckMaterialCount");
		case ETCGEffectStepType::DiscardRandomCards: return TEXT("DiscardRandomCards");
		case ETCGEffectStepType::PlayCardToEmptyZone: return TEXT("PlayCardToEmptyZone");
		case ETCGEffectStepType::PlayHandCardToEmptyZone: return TEXT("PlayHandCardToEmptyZone");
case ETCGEffectStepType::MoveDeckCardToHand: return TEXT("MoveDeckCardToHand");
		case ETCGEffectStepType::PlayHandCardOnUnit: return TEXT("PlayHandCardOnUnit");
		case ETCGEffectStepType::DiscardSourcePreventMaterialLossByCardEffect: return TEXT("DiscardSourcePreventMaterialLossByCardEffect");
		case ETCGEffectStepType::DetachMaterials: return TEXT("DetachMaterials");
		case ETCGEffectStepType::DetachFilteredMaterials: return TEXT("DetachFilteredMaterials");
		case ETCGEffectStepType::StealMaterials: return TEXT("StealMaterials");
		case ETCGEffectStepType::DiscardSource: return TEXT("DiscardSource");
		case ETCGEffectStepType::DestroyUnit: return TEXT("DestroyUnit");
		case ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount: return TEXT("DestroyUnitsWithMatchingMaterialCount");
		case ETCGEffectStepType::ReturnUnitToHand: return TEXT("ReturnUnitToHand");
		case ETCGEffectStepType::BanishSource: return TEXT("BanishSource");
		case ETCGEffectStepType::DrawCardsForBothPlayers: return TEXT("DrawCardsForBothPlayers");
		case ETCGEffectStepType::ReturnUnitToBottomDeck: return TEXT("ReturnUnitToBottomDeck");
		case ETCGEffectStepType::NegateActivation: return TEXT("NegateActivation");
case ETCGEffectStepType::AttackDetachTwoStealOneMaterial: return TEXT("AttackDetachTwoStealOneMaterial");
		case ETCGEffectStepType::MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement: return TEXT("MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement");
		case ETCGEffectStepType::DetachAllMaterials: return TEXT("DetachAllMaterials");
		case ETCGEffectStepType::SendTopDeckCardsToGraveyardForBothPlayers: return TEXT("SendTopDeckCardsToGraveyardForBothPlayers");
		case ETCGEffectStepType::PreventBattleDestruction: return TEXT("PreventBattleDestruction");
		case ETCGEffectStepType::PreventRetaliation: return TEXT("PreventRetaliation");
		case ETCGEffectStepType::ApplyBurn: return TEXT("ApplyBurn");
		case ETCGEffectStepType::DealDamage: return TEXT("DealDamage");
		case ETCGEffectStepType::HealDefense: return TEXT("HealDefense");
		case ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath: return TEXT("GrantBurnAdjacentAlliesOnDeath");
		case ETCGEffectStepType::CanAttackTurnPlayed: return TEXT("CanAttackTurnPlayed");
		case ETCGEffectStepType::GrantCanAttackTurnPlayed: return TEXT("GrantCanAttackTurnPlayed");
		case ETCGEffectStepType::Taunt: return TEXT("Taunt");
		case ETCGEffectStepType::BurnDamagerWhenDamaged: return TEXT("BurnDamagerWhenDamaged");
		case ETCGEffectStepType::BurnDealsTwoDamage: return TEXT("BurnDealsTwoDamage");
		case ETCGEffectStepType::DestroyAllBurningUnits: return TEXT("DestroyAllBurningUnits");
		case ETCGEffectStepType::Resonate: return TEXT("Resonate");
		case ETCGEffectStepType::NegateAttack: return TEXT("NegateAttack");
		case ETCGEffectStepType::SpendAether: return TEXT("SpendAether");
		case ETCGEffectStepType::DefensePerBurningUnit: return TEXT("DefensePerBurningUnit");
		case ETCGEffectStepType::CostReducedPerBurningEnemyUnit: return TEXT("CostReducedPerBurningEnemyUnit");
		case ETCGEffectStepType::GainAether: return TEXT("GainAether");
		case ETCGEffectStepType::RevealTopDeckCardChooseTopOrBottom: return TEXT("RevealTopDeckCardChooseTopOrBottom");
		case ETCGEffectStepType::DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEnd: return TEXT("DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEnd");
		case ETCGEffectStepType::CheckControllerControlsNoUnits: return TEXT("CheckControllerControlsNoUnits");
		case ETCGEffectStepType::MoveSourceToHand: return TEXT("MoveSourceToHand");
		case ETCGEffectStepType::ModifyAttackAllOwnUnits: return TEXT("ModifyAttackAllOwnUnits");
		case ETCGEffectStepType::AttachSelectedGraveyardCardToSourceMaterial: return TEXT("AttachSelectedGraveyardCardToSourceMaterial");
		case ETCGEffectStepType::ModifyAttackUntilBattleEnd: return TEXT("ModifyAttackUntilBattleEnd");
		case ETCGEffectStepType::ModifyAttackAllOwnUnitsUntilBattleEnd: return TEXT("ModifyAttackAllOwnUnitsUntilBattleEnd");
		case ETCGEffectStepType::PlaySourceToZone: return TEXT("PlaySourceToZone");
		case ETCGEffectStepType::PlayGraveyardCardToZone: return TEXT("PlayGraveyardCardToZone");
		case ETCGEffectStepType::AttachTopDeckCardToSourceMaterial: return TEXT("AttachTopDeckCardToSourceMaterial");
		case ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial: return TEXT("AttachSelectedGraveyardCardToSelectedUnitMaterial");
		case ETCGEffectStepType::MoveSelectedTargetsToBottomDeck: return TEXT("MoveSelectedTargetsToBottomDeck");
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom: return TEXT("RevealTopDeckCardsPlayOneRestBottom");
		case ETCGEffectStepType::PlaySelectedTargetToZone: return TEXT("PlaySelectedTargetToZone");
		case ETCGEffectStepType::MoveSelectedTargetToHandOrPlayToEmptyZone: return TEXT("MoveSelectedTargetToHandOrPlayToEmptyZone");
		case ETCGEffectStepType::AttachSelectedUnitToSourceMaterial: return TEXT("AttachSelectedUnitToSourceMaterial");
		case ETCGEffectStepType::MoveSelectedTargetsToHand: return TEXT("MoveSelectedTargetsToHand");
		case ETCGEffectStepType::SendUnitToGraveyard: return TEXT("SendUnitToGraveyard");
		case ETCGEffectStepType::BanishSourceAndSelectedTargets: return TEXT("BanishSourceAndSelectedTargets");
		case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestToGraveyard: return TEXT("RevealTopDeckCardsPlayOneRestToGraveyard");
		case ETCGEffectStepType::CheckSourceMaterialCountAtTrigger: return TEXT("CheckSourceMaterialCountAtTrigger");
		case ETCGEffectStepType::ReturnUnitToTopDeck: return TEXT("ReturnUnitToTopDeck");
		case ETCGEffectStepType::PlaySelectedCardOnSelectedUnit: return TEXT("PlaySelectedCardOnSelectedUnit");
		case ETCGEffectStepType::RevealTopDeckCardsAddOneRestBottom: return TEXT("RevealTopDeckCardsAddOneRestBottom");
		case ETCGEffectStepType::PlaySelectedTargetToSourceZone: return TEXT("PlaySelectedTargetToSourceZone");
		case ETCGEffectStepType::MoveSelectedTargetsToGraveyard: return TEXT("MoveSelectedTargetsToGraveyard");
		case ETCGEffectStepType::PlaySourceToTriggerTargetZone: return TEXT("PlaySourceToTriggerTargetZone");
		case ETCGEffectStepType::PlaySourceOnSelectedUnit: return TEXT("PlaySourceOnSelectedUnit");
		case ETCGEffectStepType::PlaySelectedTargetToEmptyZone: return TEXT("PlaySelectedTargetToEmptyZone");
		case ETCGEffectStepType::ApplyCurse: return TEXT("ApplyCurse");
		case ETCGEffectStepType::CurseUnitDamagedByThis: return TEXT("CurseUnitDamagedByThis");
		case ETCGEffectStepType::GrantDeathwatchStatBoost: return TEXT("GrantDeathwatchStatBoost");
	default: return TEXT("None");
		}
	}

	static const TCHAR* GetTCGEffectTargetModeDebugName(ETCGEffectTargetMode TargetMode)
	{
		switch (TargetMode)
		{
		case ETCGEffectTargetMode::Controller: return TEXT("Controller");
		case ETCGEffectTargetMode::Opponent: return TEXT("Opponent");
		case ETCGEffectTargetMode::SourceCard: return TEXT("SourceCard");
		case ETCGEffectTargetMode::TriggerTarget: return TEXT("TriggerTarget");
		case ETCGEffectTargetMode::SelectedTarget: return TEXT("SelectedTarget");
		case ETCGEffectTargetMode::OppositeZoneUnit: return TEXT("OppositeZoneUnit");
		default: return TEXT("None");
		}
	}

	static const TCHAR* GetTCGEffectValueModeDebugName(ETCGEffectValueMode ValueMode)
	{
		switch (ValueMode)
		{
		case ETCGEffectValueMode::CardsUnderneathSource: return TEXT("CardsUnderneathSource");
		case ETCGEffectValueMode::CardsUnderneathTarget: return TEXT("CardsUnderneathTarget");
		case ETCGEffectValueMode::WaterCardsInControllerGraveyard: return TEXT("WaterCardsInControllerGraveyardLegacy");
		case ETCGEffectValueMode::ElementCardsInControllerGraveyard: return TEXT("ElementCardsInControllerGraveyard");
		case ETCGEffectValueMode::ElementCardsOnFieldAllPlayers: return TEXT("ElementCardsOnFieldAllPlayers");
		case ETCGEffectValueMode::CardsMatchingTargetFilter: return TEXT("CardsMatchingTargetFilter");
		case ETCGEffectValueMode::TriggerTargetCost: return TEXT("TriggerTargetCost");
		case ETCGEffectValueMode::FixedIfCardsMatchingTargetFilterAtLeast: return TEXT("FixedIfCardsMatchingTargetFilterAtLeast");
		case ETCGEffectValueMode::BurningCardsOnFieldAllPlayers: return TEXT("BurningCardsOnFieldAllPlayers");
		case ETCGEffectValueMode::BurningEnemyUnits: return TEXT("BurningEnemyUnits");
		default: return TEXT("Fixed");
		}
	}

	static const TCHAR* GetTCGEffectSelectionModeDebugName(ETCGEffectSelectionMode SelectionMode)
	{
		switch (SelectionMode)
		{
		case ETCGEffectSelectionMode::PlayerChoice: return TEXT("PlayerChoice");
		default: return TEXT("Automatic");
		}
	}

	static bool ConvertLegacyDebugEffectToSteps(FTCGCardEffectRef& EffectRef)
	{
		if (EffectRef.Steps.Num() > 0 || EffectRef.EffectId.IsNone()) return false;
		if (EffectRef.EffectId == LegacyDebugEffect_Draw1)
		{
			FTCGEffectStep DrawStep;
			DrawStep.StepType = ETCGEffectStepType::DrawCards;
			DrawStep.TargetMode = ETCGEffectTargetMode::Controller;
			DrawStep.Value = 1;
			EffectRef.Steps.Add(DrawStep);
			return true;
		}
		if (EffectRef.EffectId == LegacyDebugEffect_GainAttackForCardsUnderneath)
		{
			FTCGEffectStep GainAttackStep;
			GainAttackStep.StepType = ETCGEffectStepType::ModifyAttack;
			GainAttackStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
			GainAttackStep.ValueMode = ETCGEffectValueMode::CardsUnderneathTarget;
			EffectRef.Steps.Add(GainAttackStep);
			return true;
		}
		if (EffectRef.EffectId == LegacyDebugEffect_RemoveBottomOverlay)
		{
			FTCGEffectStep MoveOverlayStep;
			MoveOverlayStep.StepType = ETCGEffectStepType::MoveBottomOverlayToGraveyard;
			MoveOverlayStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
			EffectRef.Steps.Add(MoveOverlayStep);
			return true;
		}
		return false;
	}

	static void GetFilteredGraveyardCards(ATCG_GameState* GameState, int32 PlayerIndex, const FTCGEffectTargetFilter& TargetFilter, const FTCGEffectChainEntry& ChainEntry, TArray<FGuid>& OutCardIds)
	{
		OutCardIds.Reset();
		if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex)) return;

		FTCGEffectTargetFilter GraveyardFilter = TargetFilter;
		GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
		GraveyardFilter.AllowedLocations.Reset();
		GraveyardFilter.bRequireTopCard = false;
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (GameState->IsCardEligibleForEffectTarget(
				Card,
				GraveyardFilter,
				PlayerIndex,
				ChainEntry.SourceCardInstanceId))
			{
				OutCardIds.Add(Card.CardInstanceId);
			}
		}
	}

	static void GetFilteredControllerHandCards(
		ATCG_GameState* GameState,
		const int32 PlayerIndex,
		const FTCGEffectTargetFilter& TargetFilter,
		const FTCGEffectChainEntry& ChainEntry,
		TArray<FGuid>& OutCardIds)
	{
		OutCardIds.Reset();
		if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex))
		{
			return;
		}

		FTCGEffectTargetFilter HandFilter = TargetFilter;
		HandFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		HandFilter.RequiredLocation = ETCGCardLocation::Hand;
		HandFilter.AllowedLocations.Reset();
		HandFilter.bRequireTopCard = false;
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (GameState->IsCardEligibleForEffectTarget(
				Card,
				HandFilter,
				PlayerIndex,
				ChainEntry.SourceCardInstanceId))
			{
				OutCardIds.Add(Card.CardInstanceId);
			}
		}
	}

	static bool MoveFirstFilteredGraveyardCardToHand(ATCG_GameState* GameState, int32 PlayerIndex, const FTCGEffectTargetFilter& TargetFilter, const FTCGEffectChainEntry& ChainEntry)
	{
		TArray<FGuid> Options;
		GetFilteredGraveyardCards(GameState, PlayerIndex, TargetFilter, ChainEntry, Options);
		if (Options.Num() <= 0) return false;
		return GameState->MoveCardToLocation(Options[0], ETCGCardLocation::Hand);
	}

	static bool MoveFirstFilteredGraveyardCardToTopDeck(ATCG_GameState* GameState, int32 PlayerIndex, const FTCGEffectTargetFilter& TargetFilter, const FTCGEffectChainEntry& ChainEntry)
	{
		TArray<FGuid> Options;
		GetFilteredGraveyardCards(GameState, PlayerIndex, TargetFilter, ChainEntry, Options);
		if (Options.Num() <= 0) return false;
		return GameState->MoveCardToTopOfDeck(Options[0]);
	}

	static bool MoveFirstFilteredGraveyardCardToBottomDeck(
		ATCG_GameState* GameState,
		const int32 PlayerIndex,
		const FTCGEffectTargetFilter& TargetFilter,
		const FTCGEffectChainEntry& ChainEntry)
	{
		TArray<FGuid> Options;
		GetFilteredGraveyardCards(GameState, PlayerIndex, TargetFilter, ChainEntry, Options);
		if (Options.IsEmpty())
		{
			return false;
		}
		return GameState->MoveCardToBottomOfDeck(Options[0]);
	}

	static bool MoveFirstFilteredHandCardToTopDeck(
		ATCG_GameState* GameState,
		const int32 PlayerIndex,
		const FTCGEffectTargetFilter& TargetFilter,
		const FTCGEffectChainEntry& ChainEntry)
	{
		TArray<FGuid> Options;
		GetFilteredControllerHandCards(
			GameState,
			PlayerIndex,
			TargetFilter,
			ChainEntry,
			Options);
		if (Options.IsEmpty())
		{
			return false;
		}
		return GameState->MoveCardToTopOfDeck(Options[0]);
	}

	static bool DiscardSourceDetachUpToTwoMaterialsFromTarget(ATCG_GameState* GameState, const FTCGEffectChainEntry& ChainEntry)
	{
		if (!GameState) return false;

		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
		const FTCGCardInstance* TargetCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);
		if (!SourceCard || SourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex || SourceCard->Location != ETCGCardLocation::Hand)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Discard source detach failed Source=%s Reason=SourceNotInHand"), ChainEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ChainEntry.SourceCardDefinitionId.ToString());
			return false;
		}
		if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Discard source detach failed Source=%s Reason=TargetNotOnBoard"), *SourceCard->CardDefinitionId.ToString());
			return false;
		}

		const FGuid TargetCardId = ChainEntry.TargetCardInstanceId;
		const FName SourceDefinitionId = SourceCard->CardDefinitionId;
		const FName TargetDefinitionId = TargetCard->CardDefinitionId;
		
if (TryHandMaterialLossReplacementForCardEffect(GameState, TargetCardId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Discard source detach prevented Target=%s"),
*TargetDefinitionId.ToString());

return true;
}

const bool bDiscardedSource = GameState->MoveCardToLocation(ChainEntry.SourceCardInstanceId, ETCGCardLocation::Graveyard, ETCGCardMoveReason::CardEffect);
		if (!bDiscardedSource)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Discard source detach failed Source=%s Reason=DiscardFailed"), *SourceDefinitionId.ToString());
			return false;
		}

		int32 DetachedCount = 0;
		for (int32 MaterialIndex = 0; MaterialIndex < 2; ++MaterialIndex)
		{
			if (!GameState->MoveBottomOverlayToGraveyard(TargetCardId)) break;
			DetachedCount++;
		}

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Discard source detach Source=%s Target=%s Discarded=true Detached=%d"),
			*SourceDefinitionId.ToString(),
			*TargetDefinitionId.ToString(),
			DetachedCount);

		return true;
	}

	static bool ReturnUnitToHandMaterialsToGraveyard(ATCG_GameState* GameState, const FGuid& TargetTopCardInstanceId, int32& OutMaterialCount)
	{
		OutMaterialCount = 0;
		if (!GameState) return false;

		const FTCGCardInstance* TargetTopCard = GameState->FindCardInstance(TargetTopCardInstanceId);
		if (!TargetTopCard || TargetTopCard->Location != ETCGCardLocation::Board || !TargetTopCard->StackId.IsValid()) return false;
		const FTCGCardInstance* CurrentTopCard = GameState->FindTopCardInStack(TargetTopCard->StackId);
		if (!CurrentTopCard || CurrentTopCard->CardInstanceId != TargetTopCardInstanceId) return false;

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
			bMovedMaterials &= GameState->MoveCardToLocation(MaterialId, ETCGCardLocation::Graveyard, ETCGCardMoveReason::CardEffect);
		}

		const bool bMovedTop = GameState->MoveCardToLocation(TopCardId, ETCGCardLocation::Hand);
		return bMovedMaterials && bMovedTop;
	}

	
	static bool ReturnUnitToHandGeneric(
		ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectStep& Step)
	{
		if (!GameState)
		{
			return false;
		}

		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);

		const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
		if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: ReturnUnitToHand failed Target=%s Reason=TargetInvalid"),
				TargetCard ? *TargetCard->CardDefinitionId.ToString() : TEXT("None"));
			return false;
		}

		const FName TargetDefinitionId = TargetCard->CardDefinitionId;

		int32 MaterialCount = 0;
		const bool bReturnedUnit = ReturnUnitToHandMaterialsToGraveyard(GameState, TargetCardInstanceId, MaterialCount);

		const int32 DrawThreshold = Step.Value;
		const int32 DrawnCount =
			bReturnedUnit && DrawThreshold > 0 && MaterialCount >= DrawThreshold
				? GameState->DrawCards(ChainEntry.ControllerPlayerIndex, 1)
				: 0;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: ReturnUnitToHand Target=%s Returned=%s Materials=%d DrawThreshold=%d Drawn=%d"),
			*TargetDefinitionId.ToString(),
			bReturnedUnit ? TEXT("true") : TEXT("false"),
			MaterialCount,
			DrawThreshold,
			DrawnCount);

		return bReturnedUnit;
	}

static bool ReturnUnitToBottomDeckGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);

	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
	if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: ReturnUnitToBottomDeck failed Target=%s Reason=TargetInvalid"),
			TargetCard ? *TargetCard->CardDefinitionId.ToString() : TEXT("None"));
		return false;
	}

	const FName TargetDefinitionId = TargetCard->CardDefinitionId;
	const bool bReturned = GameState->ReturnUnitStackToBottomDeckMaterialsToGraveyard(TargetCardInstanceId);

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: ReturnUnitToBottomDeck Target=%s Returned=%s"),
		*TargetDefinitionId.ToString(),
		bReturned ? TEXT("true") : TEXT("false"));

	return bReturned;
}

static bool ReturnUnitToTopDeckGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);
	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
	if (!TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetCard->StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(TargetCard->StackId);
	if (!TopCard || TopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	const FGuid StackId = TargetCard->StackId;
	const int32 TopStackIndex = TargetCard->StackIndex;
	TArray<FGuid> MaterialIds;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board
			&& Card.StackId == StackId
			&& Card.StackIndex < TopStackIndex)
		{
			MaterialIds.Add(Card.CardInstanceId);
		}
	}

	bool bMovedMaterials = true;
	for (const FGuid& MaterialId : MaterialIds)
	{
		bMovedMaterials &= GameState->MoveCardToLocation(
			MaterialId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect);
	}

	return bMovedMaterials && GameState->MoveCardToTopOfDeck(TargetCardInstanceId);
}

static bool SendUnitToGraveyardGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const ETCGCardMoveReason MoveReason)
{
	if (!GameState)
	{
		return false;
	}

	const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);
	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
	if (!TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetCard->StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(TargetCard->StackId);
	if (!TopCard || TopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	return GameState->MoveStackToLocation(
		TargetCard->StackId,
		ETCGCardLocation::Graveyard,
		MoveReason == ETCGCardMoveReason::ActivationCost
			? ETCGCardMoveReason::ActivationCost
			: ETCGCardMoveReason::CardEffectSend);
}

static bool CanPlayCardOnUnitForEffect(
	const ATCG_GameState* GameState,
	const FTCGCardInstance& CardToPlay,
	const FTCGCardInstance& TargetUnit,
	const int32 ControllerPlayerIndex,
	const FTCGEffectStep& Step)
{
	if (!GameState
		|| CardToPlay.OwnerPlayerIndex != ControllerPlayerIndex
		|| (CardToPlay.Location != ETCGCardLocation::Hand
			&& CardToPlay.Location != ETCGCardLocation::Graveyard)
		|| TargetUnit.OwnerPlayerIndex != ControllerPlayerIndex
		|| TargetUnit.Location != ETCGCardLocation::Board
		|| !TargetUnit.StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* ActiveUnit =
		GameState->FindTopCardInStack(TargetUnit.StackId);
	return ActiveUnit
		&& ActiveUnit->CardInstanceId == TargetUnit.CardInstanceId
		&& (Step.bIgnorePlacementElementRestriction
			|| CardToPlay.Element == ActiveUnit->Element)
		&& (Step.bIgnorePlacementCostRestriction
			|| CardToPlay.Cost > ActiveUnit->Cost);
}

static bool PlaySelectedCardOnSelectedUnitGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	const FTCGEffectStep* UnitTargetDeclaration =
		ChainEntry.EffectRef.Steps.IsValidIndex(Step.SelectedTargetStepIndex)
			? &ChainEntry.EffectRef.Steps[Step.SelectedTargetStepIndex]
			: nullptr;
	const FTCGEffectStep* CardTargetDeclaration =
		ChainEntry.EffectRef.Steps.IsValidIndex(
			Step.SecondarySelectedTargetStepIndex)
			? &ChainEntry.EffectRef.Steps[
				Step.SecondarySelectedTargetStepIndex]
			: nullptr;
	const TArray<FGuid>* UnitTargetIds =
		ChainEntry.DeclaredTargetsByStep.Find(Step.SelectedTargetStepIndex);
	const TArray<FGuid>* CardTargetIds =
		ChainEntry.DeclaredTargetsByStep.Find(
			Step.SecondarySelectedTargetStepIndex);
	if (!UnitTargetDeclaration
		|| UnitTargetDeclaration->StepType != ETCGEffectStepType::SelectTarget
		|| !CardTargetDeclaration
		|| CardTargetDeclaration->StepType != ETCGEffectStepType::SelectTarget
		|| !UnitTargetIds
		|| UnitTargetIds->Num() != 1
		|| !CardTargetIds
		|| CardTargetIds->Num() != 1)
	{
		return false;
	}

	const FTCGCardInstance* TargetUnit =
		GameState->FindCardInstance((*UnitTargetIds)[0]);
	const FTCGCardInstance* CardToPlay =
		GameState->FindCardInstance((*CardTargetIds)[0]);
	if (!TargetUnit
		|| !CardToPlay
		|| !GameState->IsCardEligibleForEffectTarget(
			*TargetUnit,
			UnitTargetDeclaration->TargetFilter,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId)
		|| !GameState->IsCardEligibleForEffectTarget(
			*CardToPlay,
			CardTargetDeclaration->TargetFilter,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId)
		|| !CanPlayCardOnUnitForEffect(
			GameState,
			*CardToPlay,
			*TargetUnit,
			ChainEntry.ControllerPlayerIndex,
			Step))
	{
		return false;
	}

	return GameState->PlayCardOnUnitByEffect(
		CardToPlay->CardInstanceId,
		TargetUnit->CardInstanceId,
		Step.bIgnorePlacementElementRestriction,
		Step.bIgnorePlacementCostRestriction);
}

static bool DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials(ATCG_GameState* GameState, const FTCGEffectChainEntry& ChainEntry)
	{
		if (!GameState) return false;

		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
		const FTCGCardInstance* TargetCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);
		if (!SourceCard || SourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex || SourceCard->Location != ETCGCardLocation::Hand)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Unit save failed Source=%s Reason=SourceNotInHand"), ChainEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ChainEntry.SourceCardDefinitionId.ToString());
			return false;
		}
		if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board || TargetCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Unit save failed Source=%s Reason=TargetInvalid"), *SourceCard->CardDefinitionId.ToString());
			return false;
		}

		const FName SourceDefinitionId = SourceCard->CardDefinitionId;
		const FName TargetDefinitionId = TargetCard->CardDefinitionId;
		const bool bDiscardedSource = GameState->MoveCardToLocation(ChainEntry.SourceCardInstanceId, ETCGCardLocation::Graveyard, ETCGCardMoveReason::CardEffect);
		if (!bDiscardedSource)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Unit save failed Source=%s Reason=DiscardFailed"), *SourceDefinitionId.ToString());
			return false;
		}

		int32 MaterialCount = 0;
		const bool bReturnedUnit = ReturnUnitToHandMaterialsToGraveyard(GameState, ChainEntry.TargetCardInstanceId, MaterialCount);
		const int32 DrawnCount = bReturnedUnit && MaterialCount >= 2 ? GameState->DrawCards(ChainEntry.ControllerPlayerIndex, 1) : 0;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Unit save Source=%s Target=%s Discarded=true Returned=%s Materials=%d Drawn=%d"),
			*SourceDefinitionId.ToString(),
			*TargetDefinitionId.ToString(),
			bReturnedUnit ? TEXT("true") : TEXT("false"),
			MaterialCount,
			DrawnCount);

		return bReturnedUnit;
	}

	static bool BanishSourceGeneric(
		ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry,
		ETCGCardMoveReason MoveReason)
	{
		if (!GameState)
		{
			return false;
		}

		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
		if (!SourceCard)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: BanishSource failed Source=%s Reason=SourceMissing"),
				ChainEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ChainEntry.SourceCardDefinitionId.ToString());
			return false;
		}

		const FName SourceDefinitionId = SourceCard->CardDefinitionId;

		if (SourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: BanishSource failed Source=%s Reason=WrongController"),
				*SourceDefinitionId.ToString());
			return false;
		}

		const bool bSourceInValidLocation =
			SourceCard->Location == ETCGCardLocation::Hand
			|| SourceCard->Location == ETCGCardLocation::Graveyard
			|| SourceCard->Location == ETCGCardLocation::Board;

		if (!bSourceInValidLocation)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: BanishSource failed Source=%s Reason=InvalidLocation"),
				*SourceDefinitionId.ToString());
			return false;
		}

		const bool bBanished = GameState->MoveCardToLocation(
			ChainEntry.SourceCardInstanceId,
			ETCGCardLocation::Banish,
			MoveReason);

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: BanishSource Source=%s Banished=%s"),
			*SourceDefinitionId.ToString(),
			bBanished ? TEXT("true") : TEXT("false"));

		return bBanished;
	}

	static bool DrawCardsForBothPlayersGeneric(
		ATCG_GameState* GameState,
		const FTCGEffectStep& Step,
		const FTCGEffectChainEntry* ChainEntry = nullptr)
	{
		if (!GameState)
		{
			return false;
		}

		const int32 DrawCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		const int32 Player0Drawn = GameState->DrawCards(0, DrawCount);
		const int32 Player1Drawn = GameState->DrawCards(1, DrawCount);

		if (ChainEntry)
		{
			if (Player0Drawn > 0)
			{
				ResolveOpponentDrawsByCardEffectResponses(GameState, 0, ChainEntry->SourceCardInstanceId);
			}

			if (Player1Drawn > 0)
			{
				ResolveOpponentDrawsByCardEffectResponses(GameState, 1, ChainEntry->SourceCardInstanceId);
			}
		}

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: DrawCardsForBothPlayers Requested=%d Drawn=%d/%d"),
			DrawCount,
			Player0Drawn,
			Player1Drawn);

		return Player0Drawn == DrawCount && Player1Drawn == DrawCount;
	}

	static bool BanishSourceReturnTwoGraveyardCardsToBottomDeckBothDraw(
		ATCG_GameState* GameState,
		const FTCGEffectChainEntry& ChainEntry)
	{
		if (!GameState || !GameState->IsValidPlayerIndex(ChainEntry.ControllerPlayerIndex))
		{
			return false;
		}

		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
		if (!SourceCard
			|| SourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
			|| SourceCard->Location != ETCGCardLocation::Graveyard)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Graveyard recycle both draw failed Source=%s Reason=SourceNotInGraveyard"),
				ChainEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ChainEntry.SourceCardDefinitionId.ToString());

			return false;
		}

		TArray<FGuid> GraveyardCardIds;
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex) continue;
			if (Card.Location != ETCGCardLocation::Graveyard) continue;
			if (Card.CardInstanceId == ChainEntry.SourceCardInstanceId) continue;

			GraveyardCardIds.Add(Card.CardInstanceId);
		}

		if (GraveyardCardIds.Num() < 2)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Graveyard recycle both draw failed Source=%s Reason=NotEnoughGraveyardCards Count=%d"),
				*SourceCard->CardDefinitionId.ToString(),
				GraveyardCardIds.Num());

			return false;
		}

		const FName SourceDefinitionId = SourceCard->CardDefinitionId;

		if (!GameState->MoveCardToLocation(ChainEntry.SourceCardInstanceId, ETCGCardLocation::Banish))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Graveyard recycle both draw failed Source=%s Reason=BanishFailed"),
				*SourceDefinitionId.ToString());

			return false;
		}

		int32 ReturnedCount = 0;
		for (int32 Index = 0; Index < GraveyardCardIds.Num() && ReturnedCount < 2; ++Index)
		{
			if (GameState->MoveCardToBottomOfDeck(GraveyardCardIds[Index]))
			{
				ReturnedCount++;
			}
		}

		const int32 Player0Drawn = GameState->DrawCards(0, 1);
		const int32 Player1Drawn = GameState->DrawCards(1, 1);

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Graveyard recycle both draw Source=%s Banished=true Returned=%d Drawn=%d/%d"),
			*SourceDefinitionId.ToString(),
			ReturnedCount,
			Player0Drawn,
			Player1Drawn);

		return ReturnedCount == 2 && Player0Drawn == 1 && Player1Drawn == 1;
	}

	static bool EffectRefHasStep(const FTCGCardEffectRef& EffectRef, ETCGEffectStepType StepType)
	{
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.StepType == StepType)
			{
				return true;
			}
		}

		return false;
	}static bool DiscardSourcePreventMaterialLossByCardEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry)
{
if (!GameState)
{
return false;
}

const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
const FTCGCardInstance* TargetCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);

if (!SourceCard
|| SourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
|| SourceCard->Location != ETCGCardLocation::Hand)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Material loss save failed Source=%s Reason=SourceNotInHand"),
ChainEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ChainEntry.SourceCardDefinitionId.ToString());

return false;
}

if (!TargetCard
|| TargetCard->Location != ETCGCardLocation::Board
|| TargetCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Material loss save failed Source=%s Reason=TargetInvalid"),
*SourceCard->CardDefinitionId.ToString());

return false;
}

const FName SourceDefinitionId = SourceCard->CardDefinitionId;
const FName TargetDefinitionId = TargetCard->CardDefinitionId;

const bool bDiscardedSource = GameState->MoveCardToLocation(
ChainEntry.SourceCardInstanceId,
ETCGCardLocation::Graveyard,
ETCGCardMoveReason::CardEffect);

if (!bDiscardedSource)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Material loss save failed Source=%s Reason=DiscardFailed"),
*SourceDefinitionId.ToString());

return false;
}

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Material loss save Source=%s Target=%s Discarded=true Prevented=true"),
*SourceDefinitionId.ToString(),
*TargetDefinitionId.ToString());

return true;
}

static bool TryHandMaterialLossReplacementForCardEffect(
ATCG_GameState* GameState,
const FGuid& TargetTopCardInstanceId)
{
if (!GameState)
{
return false;
}

const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetTopCardInstanceId);
if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board)
{
return false;
}

TArray<FTCGCardInstance> HandCards;
GameState->GetCardsInHand(TargetCard->OwnerPlayerIndex, HandCards);

for (const FTCGCardInstance& HandCard : HandCards)
{
TArray<FTCGCardEffectRef> EffectRefs;
GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
if (!GameState->DoesCardEffectMatchTrigger(
EffectRef,
ETCGEffectTrigger::OnYourUnitWouldLoseMaterialByCardEffect))
{
continue;
}

if (!EffectRefHasStep(
EffectRef,
ETCGEffectStepType::DiscardSourcePreventMaterialLossByCardEffect))
{
continue;
}

FTCGEffectChainEntry ReplacementEntry;
ReplacementEntry.ChainIndex = 1;
ReplacementEntry.SourceCardInstanceId = HandCard.CardInstanceId;
ReplacementEntry.TargetCardInstanceId = TargetTopCardInstanceId;
ReplacementEntry.SourceCardDefinitionId = HandCard.CardDefinitionId;
ReplacementEntry.Trigger = ETCGEffectTrigger::OnYourUnitWouldLoseMaterialByCardEffect;
ReplacementEntry.EffectRef = EffectRef;
ReplacementEntry.ControllerPlayerIndex = HandCard.OwnerPlayerIndex;
ReplacementEntry.bRequiresSourceOnBoard = false;
ReplacementEntry.bRequiresTargetOnBoard = true;

return DiscardSourcePreventMaterialLossByCardEffect(GameState, ReplacementEntry);
}
}

return false;
}



	static bool TryHandSaveReplacementForCardEffect(ATCG_GameState* GameState, const FGuid& TargetTopCardInstanceId)
	{
		if (!GameState) return false;

		const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetTopCardInstanceId);
		if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board)
		{
			return false;
		}

		TArray<FTCGCardInstance> HandCards;
		GameState->GetCardsInHand(TargetCard->OwnerPlayerIndex, HandCards);

		for (const FTCGCardInstance& HandCard : HandCards)
		{
			TArray<FTCGCardEffectRef> EffectRefs;
			GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);

			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				if (!GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnYourUnitWouldBeDestroyedByCardEffect))
				{
					continue;
				}

				const bool bHasLegacySaveStep =
					EffectRefHasStep(EffectRef, ETCGEffectStepType::DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials);

				const bool bHasGenericSaveSteps =
					EffectRefHasStep(EffectRef, ETCGEffectStepType::DiscardSource)
					&& EffectRefHasStep(EffectRef, ETCGEffectStepType::ReturnUnitToHand);

				if (!bHasLegacySaveStep && !bHasGenericSaveSteps)
				{
					continue;
				}

				FTCGEffectChainEntry ReplacementEntry;
				ReplacementEntry.ChainIndex = 1;
				ReplacementEntry.SourceCardInstanceId = HandCard.CardInstanceId;
				ReplacementEntry.TargetCardInstanceId = TargetTopCardInstanceId;
				ReplacementEntry.SourceCardDefinitionId = HandCard.CardDefinitionId;
				ReplacementEntry.Trigger = ETCGEffectTrigger::OnYourUnitWouldBeDestroyedByCardEffect;
				ReplacementEntry.EffectRef = EffectRef;
				ReplacementEntry.ControllerPlayerIndex = HandCard.OwnerPlayerIndex;
				ReplacementEntry.bRequiresSourceOnBoard = false;
				ReplacementEntry.bRequiresTargetOnBoard = true;

				if (bHasLegacySaveStep)
				{
					return DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials(GameState, ReplacementEntry);
				}

				const FTCGCardInstance* ReplacementSourceCard = GameState->FindCardInstance(ReplacementEntry.SourceCardInstanceId);
				if (!ReplacementSourceCard
					|| ReplacementSourceCard->OwnerPlayerIndex != ReplacementEntry.ControllerPlayerIndex
					|| ReplacementSourceCard->Location != ETCGCardLocation::Hand)
				{
					UE_LOG(LogTemp, Warning,
						TEXT("TCG Effect: DiscardSource failed Source=%s Reason=SourceNotInHand"),
						ReplacementEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ReplacementEntry.SourceCardDefinitionId.ToString());
					return false;
				}

				const FName ReplacementSourceDefinitionId = ReplacementSourceCard->CardDefinitionId;
				const bool bDiscardedSource = GameState->MoveCardToLocation(ReplacementEntry.SourceCardInstanceId, ETCGCardLocation::Graveyard, ETCGCardMoveReason::CardEffect);

				UE_LOG(LogTemp, Warning,
					TEXT("TCG Effect: DiscardSource Source=%s Discarded=%s"),
					*ReplacementSourceDefinitionId.ToString(),
					bDiscardedSource ? TEXT("true") : TEXT("false"));

				if (!bDiscardedSource)
				{
					return false;
				}

				FTCGEffectStep ReturnStep;
				ReturnStep.StepType = ETCGEffectStepType::ReturnUnitToHand;
				ReturnStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
				ReturnStep.Value = 2;

				return ReturnUnitToHandGeneric(GameState, ReplacementEntry, ReturnStep);
			}
		}

		return false;
	}

	
static FTCGCardInstance* FindBottomMaterialUnderUnitForEffect(
ATCG_GameState* GameState,
const FGuid& TopCardInstanceId)
{
if (!GameState)
{
return nullptr;
}

FTCGCardInstance* TopCard = GameState->FindCardInstance(TopCardInstanceId);
if (!TopCard || TopCard->Location != ETCGCardLocation::Board || !TopCard->StackId.IsValid())
{
return nullptr;
}

FTCGCardInstance* BottomMaterial = nullptr;
for (FTCGCardInstance& Card : GameState->MatchCards)
{
if (Card.Location != ETCGCardLocation::Board) continue;
if (Card.StackId != TopCard->StackId) continue;
if (Card.CardInstanceId == TopCard->CardInstanceId) continue;
if (Card.StackIndex >= TopCard->StackIndex) continue;

if (!BottomMaterial || Card.StackIndex < BottomMaterial->StackIndex)
{
BottomMaterial = &Card;
}
}

return BottomMaterial;
}

static int32 CountMaterialsUnderUnitForEffect(
const ATCG_GameState* GameState,
const FGuid& TopCardInstanceId)
{
if (!GameState)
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
if (Card.Location != ETCGCardLocation::Board) continue;
if (Card.StackId != TopCard->StackId) continue;
if (Card.CardInstanceId == TopCard->CardInstanceId) continue;
if (Card.StackIndex >= TopCard->StackIndex) continue;

Count++;
}

return Count;
}

static bool GatherOrderedMaterialsUnderUnitForEffect(
	const ATCG_GameState* GameState,
	const FGuid& TopCardInstanceId,
	TArray<FGuid>& OutMaterialIds)
{
	OutMaterialIds.Reset();
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* TopCard =
		GameState->FindCardInstance(TopCardInstanceId);
	if (!TopCard
		|| TopCard->Location != ETCGCardLocation::Board
		|| !TopCard->StackId.IsValid())
	{
		return false;
	}
	const FTCGCardInstance* ActiveTopCard =
		GameState->FindTopCardInStack(TopCard->StackId);
	if (!ActiveTopCard || ActiveTopCard->CardInstanceId != TopCardInstanceId)
	{
		return false;
	}

	TArray<FTCGCardInstance> StackCards;
	GameState->GetCardsInStack(TopCard->StackId, StackCards);
	for (const FTCGCardInstance& Card : StackCards)
	{
		if (Card.CardInstanceId != TopCardInstanceId
			&& Card.StackIndex < TopCard->StackIndex)
		{
			OutMaterialIds.Add(Card.CardInstanceId);
		}
	}
	return true;
}

static bool DiscardSourceGeneric(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
ETCGCardMoveReason MoveReason)
{
if (!GameState)
{
return false;
}

const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
if (!SourceCard)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DiscardSource failed Source=%s Reason=SourceMissing"),
ChainEntry.SourceCardDefinitionId.IsNone() ? TEXT("None") : *ChainEntry.SourceCardDefinitionId.ToString());

return false;
}

const FName SourceDefinitionId = SourceCard->CardDefinitionId;

if (SourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DiscardSource failed Source=%s Reason=WrongController"),
*SourceDefinitionId.ToString());

return false;
}

if (SourceCard->Location != ETCGCardLocation::Hand)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DiscardSource failed Source=%s Reason=SourceNotInHand"),
*SourceDefinitionId.ToString());

return false;
}

const bool bDiscarded = GameState->MoveCardToLocation(
ChainEntry.SourceCardInstanceId,
ETCGCardLocation::Graveyard,
MoveReason);

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DiscardSource Source=%s Discarded=%s"),
*SourceDefinitionId.ToString(),
bDiscarded ? TEXT("true") : TEXT("false"));

return bDiscarded;
}

static int32 ResolveSelectedTargetDeclarationStepIndex(
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (Step.SelectedTargetStepIndex != INDEX_NONE)
	{
		return Step.SelectedTargetStepIndex;
	}

	// Resolution-time target declarations are authored in the same step array as
	// their consumers. Bind an implicit SelectedTarget consumer to the nearest
	// preceding declaration in its own AND ALSO branch. This keeps independent
	// continuations from reading an earlier branch's mutable/global selection.
	int32 ConsumerStepIndex = INDEX_NONE;
	for (int32 StepIndex = 0;
		StepIndex < ChainEntry.EffectRef.Steps.Num();
		++StepIndex)
	{
		if (&ChainEntry.EffectRef.Steps[StepIndex] == &Step)
		{
			ConsumerStepIndex = StepIndex;
			break;
		}
	}
	if (ConsumerStepIndex != INDEX_NONE)
	{
		for (int32 StepIndex = ConsumerStepIndex - 1; StepIndex >= 0; --StepIndex)
		{
			const FTCGEffectStep& Candidate =
				ChainEntry.EffectRef.Steps[StepIndex];
			if (Candidate.StepType == ETCGEffectStepType::AndAlso)
			{
				break;
			}
			if (Candidate.StepType == ETCGEffectStepType::SelectTarget)
			{
				return StepIndex;
			}
		}
	}

	// Legacy activation-authored effects omitted an explicit binding when there
	// was exactly one formal target declaration. Preserve that unambiguous path.
	int32 SingleDeclarationStepIndex = INDEX_NONE;
	for (int32 StepIndex = 0;
		StepIndex < ChainEntry.EffectRef.Steps.Num();
		++StepIndex)
	{
		const FTCGEffectStep& Candidate = ChainEntry.EffectRef.Steps[StepIndex];
		if (Candidate.Timing != ETCGEffectStepTiming::ActivationTarget
			|| Candidate.StepType != ETCGEffectStepType::SelectTarget)
		{
			continue;
		}

		if (SingleDeclarationStepIndex != INDEX_NONE)
		{
			return INDEX_NONE;
		}
		SingleDeclarationStepIndex = StepIndex;
	}
	return SingleDeclarationStepIndex;
}

static FGuid ResolveSingleSelectedTargetForEffectStep(
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	const int32 DeclarationStepIndex =
		ResolveSelectedTargetDeclarationStepIndex(ChainEntry, Step);
	if (DeclarationStepIndex != INDEX_NONE)
	{
		const TArray<FGuid>* BoundTargetIds =
			ChainEntry.DeclaredTargetsByStep.Find(DeclarationStepIndex);
		return BoundTargetIds && BoundTargetIds->Num() > 0
			? (*BoundTargetIds)[0]
			: FGuid();
	}

	// No authored declaration means this is a genuinely legacy resolution-time
	// choice. Only that path may fall back to the mutable compatibility cache.
	if (ChainEntry.SecondaryTargetCardInstanceId.IsValid())
	{
		return ChainEntry.SecondaryTargetCardInstanceId;
	}
	return ChainEntry.SelectedTargetCardInstanceIds.Num() > 0
		? ChainEntry.SelectedTargetCardInstanceIds.Last()
		: FGuid();
}

static const TArray<FGuid>* ResolveSelectedTargetCollectionForEffectStep(
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	const int32 DeclarationStepIndex =
		ResolveSelectedTargetDeclarationStepIndex(ChainEntry, Step);
	if (DeclarationStepIndex != INDEX_NONE)
	{
		return ChainEntry.DeclaredTargetsByStep.Find(DeclarationStepIndex);
	}

	if (Step.TargetMode != ETCGEffectTargetMode::SelectedTarget)
	{
		return &ChainEntry.SelectedTargetCardInstanceIds;
	}

	return &ChainEntry.SelectedTargetCardInstanceIds;
}

static const FTCGEffectTargetFilter& ResolveSelectedTargetFilterForEffectStep(
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	const int32 DeclarationStepIndex =
		ResolveSelectedTargetDeclarationStepIndex(ChainEntry, Step);
	if (ChainEntry.EffectRef.Steps.IsValidIndex(DeclarationStepIndex))
	{
		const FTCGEffectStep& DeclarationStep =
			ChainEntry.EffectRef.Steps[DeclarationStepIndex];
		if (DeclarationStep.StepType == ETCGEffectStepType::SelectTarget)
		{
			// The declaration owns target legality. Consumer steps commonly retain
			// the legacy default Board filter, which must not invalidate a formally
			// selected graveyard (or other off-board) card at resolution.
			return DeclarationStep.TargetFilter;
		}
	}

	return Step.TargetFilter;
}

static FGuid ResolveSourceUnitContextForEffect(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry)
{
	const FTCGCardInstance* PrintedSource = GameState
		? GameState->FindCardInstance(ChainEntry.SourceCardInstanceId)
		: nullptr;
	if (PrintedSource
		&& PrintedSource->Location == ETCGCardLocation::Board
		&& PrintedSource->StackId.IsValid())
	{
		if (const FTCGCardInstance* ActiveUnit =
			GameState->FindTopCardInStack(PrintedSource->StackId))
		{
			return ActiveUnit->CardInstanceId;
		}
	}

	// Activation costs may detach the physical Essence source. A committed
	// inherited link retains the active top as its captured Unit context.
	if (GameState
		&& ChainEntry.SourceCardInstanceId != ChainEntry.TargetCardInstanceId)
	{
		const FTCGCardInstance* CapturedUnit =
			GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);
		const FTCGCardInstance* CapturedTop = CapturedUnit
			&& CapturedUnit->Location == ETCGCardLocation::Board
			&& CapturedUnit->StackId.IsValid()
				? GameState->FindTopCardInStack(CapturedUnit->StackId)
				: nullptr;
		if (CapturedUnit
			&& CapturedTop
			&& CapturedUnit->OwnerPlayerIndex == ChainEntry.ControllerPlayerIndex
			&& CapturedTop->CardInstanceId == CapturedUnit->CardInstanceId)
		{
			return CapturedUnit->CardInstanceId;
		}
	}

	return ChainEntry.SourceCardInstanceId;
}

static FGuid ResolveUnitTargetForEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (Step.TargetMode == ETCGEffectTargetMode::SourceCard
		|| Step.TargetMode == ETCGEffectTargetMode::None)
	{
		return ResolveSourceUnitContextForEffect(GameState, ChainEntry);
	}

	if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
	{
		return ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
	}

	if (Step.TargetMode == ETCGEffectTargetMode::OppositeZoneUnit && GameState)
	{
		const FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
		const int32 SourceControllerPlayerIndex =
			GameState->IsValidPlayerIndex(ChainEntry.ControllerPlayerIndex)
				? ChainEntry.ControllerPlayerIndex
				: (SourceCard ? SourceCard->OwnerPlayerIndex : INDEX_NONE);
		const FName SourceZoneId = SourceCard
			&& SourceCard->Location == ETCGCardLocation::Board
				? SourceCard->ZoneId
				: (!ChainEntry.SourceZoneIdAtActivation.IsNone()
					? ChainEntry.SourceZoneIdAtActivation
					: (SourceCard ? SourceCard->LastBoardZoneId : NAME_None));
		if (!SourceCard
			|| SourceZoneId.IsNone()
			|| !GameState->IsValidPlayerIndex(SourceControllerPlayerIndex))
		{
			return FGuid();
		}

		for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
		{
			if (SourceZoneId != ATCG_GameState::GetFieldZoneId(SourceControllerPlayerIndex, FieldIndex))
			{
				continue;
			}

			const FName OppositeZoneId = ATCG_GameState::GetFieldZoneId(
				1 - SourceControllerPlayerIndex,
				ATCG_GameState::GetOpposingFieldZoneIndex(FieldIndex));
			const FTCGCardInstance* OppositeUnit = GameState->FindTopCardInZone(OppositeZoneId);
			return OppositeUnit ? OppositeUnit->CardInstanceId : FGuid();
		}

		return FGuid();
	}

	return ChainEntry.TargetCardInstanceId;
}

static int32 ResolveEffectStepPlayerIndex(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const FGuid& ResolvedTargetCardInstanceId)
{
	if (Step.ChoicePlayer == ETCGEffectChoicePlayer::TargetOwner && GameState)
	{
		if (const FTCGCardInstance* TargetCard =
			GameState->FindCardInstance(ResolvedTargetCardInstanceId))
		{
			if (GameState->IsValidPlayerIndex(TargetCard->OwnerPlayerIndex))
			{
				return TargetCard->OwnerPlayerIndex;
			}
		}
	}

	return Step.TargetMode == ETCGEffectTargetMode::Opponent
		? 1 - ChainEntry.ControllerPlayerIndex
		: ChainEntry.ControllerPlayerIndex;
}

static bool DetachMaterialsGeneric(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step,
ETCGCardMoveReason MoveReason)
{
if (!GameState)
{
return false;
}

const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);
const int32 DetachCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);

const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board || !TargetCard->StackId.IsValid())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachMaterials failed TargetMode=%s Reason=TargetInvalid"),
GetTCGEffectTargetModeDebugName(Step.TargetMode));

return false;
}

const FName TargetDefinitionId = TargetCard->CardDefinitionId;

TArray<FGuid> OrderedMaterialIds;
if (!GatherOrderedMaterialsUnderUnitForEffect(
	GameState,
	TargetCardInstanceId,
	OrderedMaterialIds))
{
	return false;
}
const int32 AvailableMaterialCount = OrderedMaterialIds.Num();
if (AvailableMaterialCount <= 0)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachMaterials failed Target=%s Requested=%d Reason=NoMaterials"),
*TargetDefinitionId.ToString(),
DetachCount);

return false;
}

const bool bMayPartiallyDetach =
	MoveReason != ETCGCardMoveReason::ActivationCost
	&& Step.bAllowPartialSuccess;
if (!bMayPartiallyDetach && AvailableMaterialCount < DetachCount)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachMaterials failed Target=%s Requested=%d Available=%d Reason=NotEnoughMaterials"),
*TargetDefinitionId.ToString(),
DetachCount,
AvailableMaterialCount);

return false;
}

const int32 ActualDetachCount = bMayPartiallyDetach
? FMath::Min(DetachCount, AvailableMaterialCount)
: DetachCount;

if (MoveReason != ETCGCardMoveReason::ActivationCost
	&& TryHandMaterialLossReplacementForCardEffect(GameState, TargetCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachMaterials prevented Target=%s Requested=%d Actual=%d"),
*TargetDefinitionId.ToString(),
DetachCount,
ActualDetachCount);

return false;
}

TArray<FGuid> MaterialIdsToDetach;
MaterialIdsToDetach.Append(OrderedMaterialIds.GetData(), ActualDetachCount);
const bool bDetachedTransaction = GameState->MoveCardsToLocationSimultaneously(
	MaterialIdsToDetach,
	ETCGCardLocation::Graveyard,
	MoveReason);
const int32 DetachedCount = bDetachedTransaction ? ActualDetachCount : 0;

const bool bStepSuccess = bMayPartiallyDetach
? DetachedCount > 0
: DetachedCount == DetachCount;

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachMaterials Target=%s Requested=%d Actual=%d Detached=%d PartialAllowed=%s Success=%s"),
*TargetDefinitionId.ToString(),
DetachCount,
ActualDetachCount,
DetachedCount,
bMayPartiallyDetach ? TEXT("true") : TEXT("false"),
bStepSuccess ? TEXT("true") : TEXT("false"));

return bStepSuccess;
}

static bool DetachAllMaterialsGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	ETCGCardMoveReason MoveReason)
{
	if (!GameState)
	{
		return false;
	}

	const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);
	const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
	if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board || !TargetCard->StackId.IsValid())
	{
		return false;
	}

	TArray<FGuid> MaterialIds;
	if (!GatherOrderedMaterialsUnderUnitForEffect(
		GameState,
		TargetCardInstanceId,
		MaterialIds))
	{
		return false;
	}
	const int32 MaterialCount = MaterialIds.Num();
	if (MaterialCount <= 0)
	{
		// "Detach all" is still fully performed when the set is empty.
		return true;
	}

	if (MoveReason != ETCGCardMoveReason::ActivationCost
		&& TryHandMaterialLossReplacementForCardEffect(GameState, TargetCardInstanceId))
	{
		return false;
	}

	return GameState->MoveCardsToLocationSimultaneously(
		MaterialIds,
		ETCGCardLocation::Graveyard,
		MoveReason);
}

static bool RevealTopDeckCardChooseTopOrBottomGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState || !GameState->IsValidPlayerIndex(ChainEntry.ControllerPlayerIndex))
	{
		return false;
	}

	TArray<FTCGCardInstance> DeckCards;
	GameState->GetCardsInDeck(ChainEntry.ControllerPlayerIndex, DeckCards);
	if (DeckCards.Num() <= 0)
	{
		return false;
	}

	const FGuid RevealedCardId = DeckCards[0].CardInstanceId;
	// PlayerChoice is currently auto-resolved to "top", matching the rest of the
	// prototype choice system. Automatic mode can author Value=1 for bottom.
	const bool bPutOnBottom =
		Step.SelectionMode == ETCGEffectSelectionMode::Automatic
		&& Step.Value > 0;
	const bool bResolved = !bPutOnBottom || GameState->MoveCardToBottomOfDeck(RevealedCardId);

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: Reveal top card Player=%d Card=%s Destination=%s Success=%s"),
		ChainEntry.ControllerPlayerIndex,
		*DeckCards[0].CardDefinitionId.ToString(),
		bPutOnBottom ? TEXT("Bottom") : TEXT("Top"),
		bResolved ? TEXT("true") : TEXT("false"));

	return bResolved;
}

static bool DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEndGeneric(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState
		|| !GameState->IsValidPlayerIndex(ChainEntry.ControllerPlayerIndex)
		|| !GameState->IsAttackDeclarationInProgress())
	{
		return false;
	}

	TArray<FTCGCardInstance> HandCards;
	GameState->GetCardsInHand(ChainEntry.ControllerPlayerIndex, HandCards);

	TArray<FGuid> ChosenCardIds;
	for (const FTCGCardInstance& Card : HandCards)
	{
		if (DoesCardMatchGenericEffectFilter(
			GameState,
			Card,
			Step.TargetFilter,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId))
		{
			ChosenCardIds.Add(Card.CardInstanceId);
		}
	}

	int32 DiscardedCount = 0;
	for (const FGuid& CardId : ChosenCardIds)
	{
		if (GameState->MoveCardToLocation(
			CardId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect))
		{
			DiscardedCount++;
		}
	}

	if (DiscardedCount <= 0)
	{
		// Zero is a legal "any number" choice.
		return true;
	}

	FTCGEffectTargetFilter UnitFilter = Step.SecondaryTargetFilter;
	UnitFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	UnitFilter.RequiredLocation = ETCGCardLocation::Board;
	UnitFilter.AllowedLocations.Reset();
	const int32 PerCardAmount = Step.Value == 0 ? 2 : Step.Value;
	return GameState->GrantBattlePhaseAttackToUnits(
		ChainEntry.ControllerPlayerIndex,
		UnitFilter,
		PerCardAmount * DiscardedCount);
}

static bool HasFilteredMaterialConstraintForEffect(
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

static bool DoesMaterialMatchFilterForEffect(
	ATCG_GameState* GameState,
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
		&& DoesCardNameMatchFilterForEffect(GameState, Card, MaterialFilter);
}

static bool TrySelectFilteredMaterialsForEffect(
	ATCG_GameState* GameState,
	const FGuid& TopCardInstanceId,
	const FTCGEffectStep& Step,
	const FGuid& SourceCardInstanceId,
	TArray<FGuid>& OutMaterialIds)
{
	OutMaterialIds.Reset();
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* TopCard =
		GameState->FindCardInstance(TopCardInstanceId);
	if (!TopCard
		|| TopCard->Location != ETCGCardLocation::Board
		|| !TopCard->StackId.IsValid())
	{
		return false;
	}

	const int32 AuthoredCount = FMath::Max(
		1,
		Step.Value <= 0 ? 1 : Step.Value);
	const int32 RequiredMaterialCount = FMath::Max(
		AuthoredCount,
		HasFilteredMaterialConstraintForEffect(Step.SecondaryTargetFilter)
			? 2
			: 1);

	TArray<FTCGCardInstance*> Materials;
	for (FTCGCardInstance& Card : GameState->MatchCards)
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

	for (const FTCGCardInstance* PrimaryMaterial : Materials)
	{
		if (!PrimaryMaterial
			|| !DoesMaterialMatchFilterForEffect(
				GameState,
				*PrimaryMaterial,
				Step.TargetFilter,
				SourceCardInstanceId))
		{
			continue;
		}

		TArray<FGuid> CandidateMaterialIds;
		CandidateMaterialIds.Add(PrimaryMaterial->CardInstanceId);
		for (const FTCGCardInstance* SecondaryMaterial : Materials)
		{
			if (CandidateMaterialIds.Num() >= RequiredMaterialCount)
			{
				break;
			}
			if (!SecondaryMaterial
				|| SecondaryMaterial->CardInstanceId
					== PrimaryMaterial->CardInstanceId
				|| !DoesMaterialMatchFilterForEffect(
					GameState,
					*SecondaryMaterial,
					Step.SecondaryTargetFilter,
					SourceCardInstanceId))
			{
				continue;
			}
			CandidateMaterialIds.Add(SecondaryMaterial->CardInstanceId);
		}

		if (CandidateMaterialIds.Num() == RequiredMaterialCount)
		{
			OutMaterialIds = MoveTemp(CandidateMaterialIds);
			return true;
		}
	}

	return false;
}

static bool DetachFilteredMaterialsGeneric(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step,
ETCGCardMoveReason MoveReason)
{
if (!GameState)
{
return false;
}

const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);
const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board || !TargetCard->StackId.IsValid())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachFilteredMaterials failed TargetMode=%s Reason=TargetInvalid"),
GetTCGEffectTargetModeDebugName(Step.TargetMode));

return false;
}

const FName TargetDefinitionId = TargetCard->CardDefinitionId;

TArray<FGuid> ChosenMaterialIds;
if (!TrySelectFilteredMaterialsForEffect(
	GameState,
	TargetCardInstanceId,
	Step,
	ChainEntry.SourceCardInstanceId,
	ChosenMaterialIds))
{
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: DetachFilteredMaterials failed Target=%s Requested=%d Reason=ExactFilteredPaymentMissing"),
		*TargetDefinitionId.ToString(),
		FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value));
	return false;
}

if (MoveReason != ETCGCardMoveReason::ActivationCost
	&& TryHandMaterialLossReplacementForCardEffect(GameState, TargetCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachFilteredMaterials prevented Target=%s"),
*TargetDefinitionId.ToString());

return false;
}

const bool bDetachedTransaction = GameState->MoveCardsToLocationSimultaneously(
	ChosenMaterialIds,
	ETCGCardLocation::Graveyard,
	MoveReason);
const int32 DetachedCount = bDetachedTransaction ? ChosenMaterialIds.Num() : 0;

const bool bSuccess = DetachedCount == ChosenMaterialIds.Num();

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DetachFilteredMaterials Target=%s Requested=%d Detached=%d Success=%s"),
*TargetDefinitionId.ToString(),
ChosenMaterialIds.Num(),
DetachedCount,
bSuccess ? TEXT("true") : TEXT("false"));

return bSuccess;
}

static bool StealMaterialsGeneric(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
if (!GameState)
{
return false;
}

const FGuid FromUnitCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);
const FGuid ToUnitCardInstanceId =
	ResolveSourceUnitContextForEffect(GameState, ChainEntry);
const int32 StealCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);

FTCGCardInstance* FromUnitCard = GameState->FindCardInstance(FromUnitCardInstanceId);
FTCGCardInstance* ToUnitCard = GameState->FindCardInstance(ToUnitCardInstanceId);

if (!FromUnitCard || FromUnitCard->Location != ETCGCardLocation::Board || !FromUnitCard->StackId.IsValid())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: StealMaterials failed FromMode=%s Reason=FromInvalid"),
GetTCGEffectTargetModeDebugName(Step.TargetMode));

return false;
}

if (!ToUnitCard || ToUnitCard->Location != ETCGCardLocation::Board || !ToUnitCard->StackId.IsValid())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: StealMaterials failed Reason=ToInvalid"));

return false;
}

const FName FromDefinitionId = FromUnitCard->CardDefinitionId;
const FName ToDefinitionId = ToUnitCard->CardDefinitionId;

if (!FindBottomMaterialUnderUnitForEffect(GameState, FromUnitCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: StealMaterials From=%s To=%s Requested=%d FromHasNoMaterial=true"),
*FromDefinitionId.ToString(),
*ToDefinitionId.ToString(),
StealCount);

return true;
}

if (TryHandMaterialLossReplacementForCardEffect(GameState, FromUnitCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: StealMaterials From=%s To=%s Requested=%d MaterialLossPrevented=true"),
*FromDefinitionId.ToString(),
*ToDefinitionId.ToString(),
StealCount);

return true;
}

int32 StolenCount = 0;
for (int32 Index = 0; Index < StealCount; ++Index)
{
FTCGCardInstance* MaterialToSteal = FindBottomMaterialUnderUnitForEffect(GameState, FromUnitCardInstanceId);
ToUnitCard = GameState->FindCardInstance(ToUnitCardInstanceId);

if (!MaterialToSteal || !ToUnitCard || ToUnitCard->Location != ETCGCardLocation::Board || !ToUnitCard->StackId.IsValid())
{
break;
}

const FTCGCardInstance BeforeSnapshot = *MaterialToSteal;
MaterialToSteal->OwnerPlayerIndex = ToUnitCard->OwnerPlayerIndex;
MaterialToSteal->BurnStacks.Reset();
MaterialToSteal->BurnTickSerial = 0;
MaterialToSteal->LastBurnTickDamage = 0;
MaterialToSteal->BurnRemainingTurns = 0;
MaterialToSteal->BurnDamagePerTick = 0;
MaterialToSteal->BurnAppliedPlacementStepIndex = INDEX_NONE;
MaterialToSteal->Location = ETCGCardLocation::Board;
MaterialToSteal->ZoneId = ToUnitCard->ZoneId;
MaterialToSteal->StackId = ToUnitCard->StackId;
MaterialToSteal->StackIndex = ToUnitCard->StackIndex;

ToUnitCard->StackIndex++;
GameState->NotifyCardMovementPresentation(
	BeforeSnapshot,
	*MaterialToSteal,
	ETCGCardMoveReason::CardEffect,
	ETCGCardTravelStyle::Attach);
StolenCount++;
}

const bool bStoleAny = StolenCount > 0;

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: StealMaterials From=%s To=%s Requested=%d Stolen=%d Success=%s"),
*FromDefinitionId.ToString(),
*ToDefinitionId.ToString(),
StealCount,
StolenCount,
bStoleAny ? TEXT("true") : TEXT("false"));

return bStoleAny;
}

static bool AttackDetachTwoStealOneMaterial(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry)
{
if (!GameState)
{
return false;
}

FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
FTCGCardInstance* TargetCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);

if (!SourceCard || SourceCard->Location != ETCGCardLocation::Board || !SourceCard->StackId.IsValid())
{
return false;
}

if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board || !TargetCard->StackId.IsValid())
{
return false;
}

const FName SourceDefinitionId = SourceCard->CardDefinitionId;
const FName TargetDefinitionId = TargetCard->CardDefinitionId;

if (CountMaterialsUnderUnitForEffect(GameState, ChainEntry.SourceCardInstanceId) < 2)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Attack detach steal failed Source=%s Reason=SourceNeedsTwoMaterials"),
*SourceDefinitionId.ToString());

return false;
}

if (TryHandMaterialLossReplacementForCardEffect(GameState, ChainEntry.SourceCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Attack detach steal source material loss prevented Source=%s"),
*SourceDefinitionId.ToString());

return false;
}

int32 SourceDetachedCount = 0;
for (int32 Index = 0; Index < 2; ++Index)
{
if (GameState->MoveBottomOverlayToGraveyard(ChainEntry.SourceCardInstanceId))
{
SourceDetachedCount++;
}
}

if (SourceDetachedCount < 2)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Attack detach steal failed Source=%s Reason=DetachFailed Detached=%d"),
*SourceDefinitionId.ToString(),
SourceDetachedCount);

return false;
}

if (!FindBottomMaterialUnderUnitForEffect(GameState, ChainEntry.TargetCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Attack detach steal Source=%s Target=%s Detached=2 TargetHasNoMaterial=true"),
*SourceDefinitionId.ToString(),
*TargetDefinitionId.ToString());

return true;
}

if (TryHandMaterialLossReplacementForCardEffect(GameState, ChainEntry.TargetCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Attack detach steal Source=%s Target=%s Detached=2 TargetMaterialLossPrevented=true"),
*SourceDefinitionId.ToString(),
*TargetDefinitionId.ToString());

return true;
}

FTCGCardInstance* MaterialToSteal = FindBottomMaterialUnderUnitForEffect(GameState, ChainEntry.TargetCardInstanceId);
SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);

if (!MaterialToSteal || !SourceCard || SourceCard->Location != ETCGCardLocation::Board || !SourceCard->StackId.IsValid())
{
return false;
}

const FName StolenMaterialDefinitionId = MaterialToSteal->CardDefinitionId;

const FTCGCardInstance BeforeSnapshot = *MaterialToSteal;
MaterialToSteal->OwnerPlayerIndex = SourceCard->OwnerPlayerIndex;
MaterialToSteal->BurnStacks.Reset();
MaterialToSteal->BurnTickSerial = 0;
MaterialToSteal->LastBurnTickDamage = 0;
MaterialToSteal->BurnRemainingTurns = 0;
MaterialToSteal->BurnDamagePerTick = 0;
MaterialToSteal->BurnAppliedPlacementStepIndex = INDEX_NONE;
MaterialToSteal->Location = ETCGCardLocation::Board;
MaterialToSteal->ZoneId = SourceCard->ZoneId;
MaterialToSteal->StackId = SourceCard->StackId;
MaterialToSteal->StackIndex = SourceCard->StackIndex;

SourceCard->StackIndex++;
GameState->NotifyCardMovementPresentation(
	BeforeSnapshot,
	*MaterialToSteal,
	ETCGCardMoveReason::CardEffect,
	ETCGCardTravelStyle::Attach);

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Attack detach steal Source=%s Target=%s Detached=2 Stolen=%s"),
*SourceDefinitionId.ToString(),
*TargetDefinitionId.ToString(),
*StolenMaterialDefinitionId.ToString());

return true;
}

static int32 BuildYourUnitDestroyedByCardEffectHandResponseChainForEffect(
ATCG_GameState* GameState,
int32 DestroyedUnitOwnerPlayerIndex,
const FGuid& DestroyedTopCardInstanceId,
TArray<FTCGEffectChainEntry>& OutChain)
{
if (!GameState || !GameState->IsValidPlayerIndex(DestroyedUnitOwnerPlayerIndex))
{
return 0;
}

TArray<FTCGCardInstance> HandCards;
GameState->GetCardsInHand(DestroyedUnitOwnerPlayerIndex, HandCards);

for (const FTCGCardInstance& HandCard : HandCards)
{
TArray<FTCGCardEffectRef> EffectRefs;
GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
if (!GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnYourUnitDestroyed))
{
continue;
}

GameState->AddCardEffectRefToChain(
OutChain,
HandCard.CardInstanceId,
DestroyedTopCardInstanceId,
EffectRef);
}
}

return OutChain.Num();
}


static bool DestroyTargetUnitByCardEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const bool bSkipLethalDefensePresentation = false,
	const bool bDestructionProtectionsAlreadyEvaluated = false,
	const bool bDestroyedByBurn = false)
{
if (!GameState) return false;

const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(GameState, ChainEntry, Step);

const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);
if (!TargetCard || TargetCard->Location != ETCGCardLocation::Board || !TargetCard->StackId.IsValid())
{
return false;
}
const FTCGCardInstance* CurrentTopCard = GameState->FindTopCardInStack(TargetCard->StackId);
if (!CurrentTopCard || CurrentTopCard->CardInstanceId != TargetCardInstanceId)
{
return false;
}

if (!bDestructionProtectionsAlreadyEvaluated
	&& GameState->DoesUnitHaveInheritedCannotBeDestroyedByCardEffects(TargetCardInstanceId))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyTargetUnitByCardEffect prevented Target=%s Reason=InheritedCannotBeDestroyedByCardEffects"),
*TargetCard->CardDefinitionId.ToString());

return true;
}

if (!bDestructionProtectionsAlreadyEvaluated
	&& TryHandSaveReplacementForCardEffect(GameState, TargetCardInstanceId))
{
return true;
}

const int32 DestroyedUnitOwnerPlayerIndex = TargetCard->OwnerPlayerIndex;
const FGuid DestroyedStackId = TargetCard->StackId;
const int32 DestroyedTopStackIndex = TargetCard->StackIndex;

struct FDestroyedMaterialCardEffectInfo
{
FGuid CardInstanceId;
FName CardDefinitionId = NAME_None;
int32 MaterialCountUnderThisCard = 0;
};

TArray<FDestroyedMaterialCardEffectInfo> DestroyedMaterialInfos;

for (const FTCGCardInstance& CandidateMaterial : GameState->MatchCards)
{
if (CandidateMaterial.Location != ETCGCardLocation::Board) continue;
if (CandidateMaterial.StackId != DestroyedStackId) continue;
if (CandidateMaterial.CardInstanceId == TargetCardInstanceId) continue;
if (CandidateMaterial.StackIndex >= DestroyedTopStackIndex) continue;

FDestroyedMaterialCardEffectInfo Info;
Info.CardInstanceId = CandidateMaterial.CardInstanceId;
Info.CardDefinitionId = CandidateMaterial.CardDefinitionId;

for (const FTCGCardInstance& CardUnderMaterial : GameState->MatchCards)
{
if (CardUnderMaterial.Location != ETCGCardLocation::Board) continue;
if (CardUnderMaterial.StackId != DestroyedStackId) continue;
if (CardUnderMaterial.CardInstanceId == CandidateMaterial.CardInstanceId) continue;
if (CardUnderMaterial.StackIndex < CandidateMaterial.StackIndex)
{
Info.MaterialCountUnderThisCard++;
}
}

DestroyedMaterialInfos.Add(Info);
}

TArray<FTCGEffectChainEntry> DestroyedResponseChain;
GameState->BuildYourUnitDestroyedGraveyardResponseChain(
DestroyedUnitOwnerPlayerIndex,
TargetCardInstanceId,
DestroyedResponseChain);

// Capture every On Death response inherited by the active Unit before moving
// its stack. Each link keeps the physical card that printed the effect as its
// source while "this Unit" continues to mean the active top card.
TArray<FGuid> DestroyedEffectSourceCardInstanceIds;
TArray<FTCGCardEffectRef> DestroyedCardEffectRefs;
GameState->GetInheritedEffectRefsForUnit(
	TargetCardInstanceId,
	DestroyedEffectSourceCardInstanceIds,
	DestroyedCardEffectRefs);
for (int32 EffectIndex = 0; EffectIndex < DestroyedCardEffectRefs.Num(); ++EffectIndex)
{
	const FTCGCardEffectRef& EffectRef = DestroyedCardEffectRefs[EffectIndex];
if (!GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnDestroyed))
{
continue;
}

GameState->AddCardEffectRefToChain(
DestroyedResponseChain,
DestroyedEffectSourceCardInstanceIds[EffectIndex],
ChainEntry.SourceCardInstanceId,
EffectRef);
}

BuildYourUnitDestroyedByCardEffectHandResponseChainForEffect(
GameState,
DestroyedUnitOwnerPlayerIndex,
TargetCardInstanceId,
DestroyedResponseChain);

TArray<FTCGEffectChainEntry> OpponentCardEffectDestroyedResponseChain;
GameState->BuildYourUnitDestroyedByOpponentCardEffectGraveyardResponseChain(
DestroyedUnitOwnerPlayerIndex,
TargetCardInstanceId,
ChainEntry.SourceCardInstanceId,
OpponentCardEffectDestroyedResponseChain);

const bool bDestroyed = GameState->MoveStacksToLocationSimultaneously(
	TArray<FGuid>{ DestroyedStackId },
	ETCGCardLocation::Graveyard,
	bDestroyedByBurn
		? ETCGCardMoveReason::BurnDestruction
		: ETCGCardMoveReason::CardEffect,
	nullptr,
	bSkipLethalDefensePresentation);

if (bDestroyed)
{
	// Burn-destruction observers, including AFTERBURN, are collected by the generic
	// movement event alongside every other global destruction watcher.
	// Preserve the remaining response order: ordinary On Death/owner hand
	// responses, opponent-effect responses, then granted On Death.
	DestroyedResponseChain.Append(OpponentCardEffectDestroyedResponseChain);

GameState->AppendGrantedOnDeathEffects(
	TargetCardInstanceId,
	DestroyedResponseChain);

TArray<FTCGEffectChainEntry> MaterialDestroyedByCardEffectChain;

for (const FDestroyedMaterialCardEffectInfo& MaterialInfo : DestroyedMaterialInfos)
{
const FTCGCardInstance* DestroyedMaterialCard = GameState->FindCardInstance(MaterialInfo.CardInstanceId);
if (!DestroyedMaterialCard
|| DestroyedMaterialCard->Location != ETCGCardLocation::Graveyard)
{
continue;
}

TArray<FTCGCardEffectRef> EffectRefs;
GameState->GetPrintedEffectRefsForCard(*DestroyedMaterialCard, EffectRefs);

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
if (!GameState->DoesCardEffectMatchTrigger(
EffectRef,
ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect))
{
continue;
}

if (EffectRef.TriggerFilter.bRequireMaterialCount
&& MaterialInfo.MaterialCountUnderThisCard != EffectRef.TriggerFilter.RequiredMaterialCount)
{
continue;
}

GameState->AddCardEffectRefToChain(
MaterialDestroyedByCardEffectChain,
MaterialInfo.CardInstanceId,
TargetCardInstanceId,
EffectRef);
}
}

if (MaterialDestroyedByCardEffectChain.Num() > 0)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Material destroyed by card effect responses Count=%d"),
MaterialDestroyedByCardEffectChain.Num());

DestroyedResponseChain.Append(MaterialDestroyedByCardEffectChain);
}
}

if (bDestroyed && DestroyedResponseChain.Num() > 0)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Card effect destruction graveyard responses Player=%d Count=%d"),
DestroyedUnitOwnerPlayerIndex,
DestroyedResponseChain.Num());

GameState->ResolveEffectChain(DestroyedResponseChain);
}

return bDestroyed;
}

}

bool ATCG_GameState::ApplyBurnToCard(
	const FGuid& TargetCardInstanceId,
	const int32 DurationTurns,
	const int32 DamagePerTick,
	const FGuid& SourceCardInstanceId,
	const int32 SourceControllerPlayerIndex)
{
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	const FTCGCardInstance* TargetTopCard =
		TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
	if (DurationTurns <= 0
		|| DamagePerTick <= 0
		|| !TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetTopCard
		|| TargetTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	FGuid SourceUnitCardInstanceId;
	int32 ResolvedSourceControllerPlayerIndex = SourceControllerPlayerIndex;
	if (const FTCGCardInstance* SourceCard = FindCardInstance(SourceCardInstanceId))
	{
		if (!IsValidPlayerIndex(ResolvedSourceControllerPlayerIndex))
		{
			ResolvedSourceControllerPlayerIndex = SourceCard->OwnerPlayerIndex;
		}
		if (SourceCard->Location == ETCGCardLocation::Board
			&& SourceCard->StackId.IsValid())
		{
			if (const FTCGCardInstance* SourceTopCard =
				FindTopCardInStack(SourceCard->StackId))
			{
				SourceUnitCardInstanceId = SourceTopCard->CardInstanceId;
			}
		}
	}
	const int32 ResolvedDamagePerTick = ResolveBurnDamagePerTickForController(
		ResolvedSourceControllerPlayerIndex,
		DamagePerTick);

	// Burn never stacks. Reapplication refreshes the one active status without
	// shortening a longer authored duration, and transfers attribution to the
	// most recent source. Preserve its last-tick serial so a same-End-Phase
	// reapplication cannot deal damage twice.
	NormalizeBurnStatus(*TargetCard);
	FTCGBurnStack& BurnStatus = TargetCard->BurnStacks.IsEmpty()
		? TargetCard->BurnStacks.AddDefaulted_GetRef()
		: TargetCard->BurnStacks[0];
	BurnStatus.AuthoredDamagePerTick = DamagePerTick;
	BurnStatus.DamagePerTick = ResolvedDamagePerTick;
	BurnStatus.RemainingTurns = FMath::Max(
		BurnStatus.RemainingTurns,
		DurationTurns);
	BurnStatus.AppliedActionTurnSerial = ActionTurnSerial;
	BurnStatus.SourceUnitCardInstanceId = SourceUnitCardInstanceId;
	BurnStatus.SourceControllerPlayerIndex = ResolvedSourceControllerPlayerIndex;

	NormalizeBurnStatus(*TargetCard);
	TargetCard->BurnAppliedSerial = TargetCard->BurnAppliedSerial < MAX_int32
		? TargetCard->BurnAppliedSerial + 1
		: MAX_int32;
	RefreshContinuousBurningUnitBonuses();
	// The badge pulse begins from the replicated status change and may run in
	// parallel with the source effect cue. Keep all authority actions behind it
	// without serialising another duplicate 1.5-second beat.
	RegisterConcurrentEffectPresentationHold(
		TCGPresentationTiming::StatusBadgeImpactDurationSeconds);
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::ApplyCurseToCard(
	const FGuid& TargetCardInstanceId,
	const FGuid& SourceCardInstanceId)
{
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	const FTCGCardInstance* TargetTopCard =
		TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
	if (!TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetTopCard
		|| TargetTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	// CURSE is a single boolean status. Reapplication does not stack the Aether
	// penalty, but the serial still advances so presentation can replay its cue.
	TargetCard->bCursed = true;
	TargetCard->bWasCursedWhenDestroyed = false;
	TargetCard->CurseAppliedSerial = TargetCard->CurseAppliedSerial < MAX_int32
		? TargetCard->CurseAppliedSerial + 1
		: MAX_int32;
	RefreshContinuousCursedUnitBonuses();
	RegisterConcurrentEffectPresentationHold(
		TCGPresentationTiming::StatusBadgeImpactDurationSeconds);
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::GrantDeathwatchStatBoost(
	const FGuid& TargetCardInstanceId,
	const int32 AttackAmount,
	const int32 DefenseAmount)
{
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	const FTCGCardInstance* TargetTopCard =
		TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
	if (!TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetTopCard
		|| TargetTopCard->CardInstanceId != TargetCardInstanceId
		|| (AttackAmount == 0 && DefenseAmount == 0))
	{
		return false;
	}

	TargetCard->GrantedDeathwatchAttackBonus = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(TargetCard->GrantedDeathwatchAttackBonus) + AttackAmount,
		static_cast<int64>(MIN_int32),
		static_cast<int64>(MAX_int32)));
	TargetCard->GrantedDeathwatchDefenseBonus = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(TargetCard->GrantedDeathwatchDefenseBonus) + DefenseAmount,
		static_cast<int64>(MIN_int32),
		static_cast<int64>(MAX_int32)));
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::DoesUnitHaveInheritedEffectStep(
	const FGuid& TopCardInstanceId,
	const ETCGEffectStepType StepType) const
{
	TArray<FGuid> EffectSourceIds;
	TArray<FTCGCardEffectRef> EffectRefs;
	GetInheritedEffectRefsForUnit(
		TopCardInstanceId,
		EffectSourceIds,
		EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.StepType == StepType)
			{
				return true;
			}
		}
	}
	return false;
}

int32 ATCG_GameState::ResolveBurnDamagePerTickForController(
	const int32 ControllerPlayerIndex,
	const int32 AuthoredDamagePerTick) const
{
	// A positive authored value remains available for future card-specific Burn
	// variants. Missing/legacy values use the ordinary Burn(1) default.
	const int32 SanitizedDamage = AuthoredDamagePerTick > 0
		? AuthoredDamagePerTick
		: 1;
	if (!IsValidPlayerIndex(ControllerPlayerIndex))
	{
		return SanitizedDamage;
	}

	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != ControllerPlayerIndex
			|| Card.Location != ETCGCardLocation::Board
			|| !Card.StackId.IsValid())
		{
			continue;
		}
		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
		{
			continue;
		}
		TArray<FGuid> EffectSourceIds;
		TArray<FTCGCardEffectRef> EffectRefs;
		GetInheritedEffectRefsForUnit(
			Card.CardInstanceId,
			EffectSourceIds,
			EffectRefs);
		for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
		{
			const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
			for (const FTCGEffectStep& Step : EffectRef.Steps)
			{
				if (Step.StepType != ETCGEffectStepType::BurnDealsTwoDamage)
				{
					continue;
				}
				// Galecall's continuous Burn replacement belongs only to Galecall
				// while it is the active Unit. The ordinary inherited-effect query also
				// returns effects printed on Essence, so explicitly reject an underlay
				// carrying this marker instead of letting it grant Burn(2) invisibly.
				static const FName GalecallBurnMasteryEffectId(
					TEXT("GalecallArchivist_BurnMastery"));
				if (EffectRef.EffectId == GalecallBurnMasteryEffectId
					&& (!EffectSourceIds.IsValidIndex(EffectIndex)
						|| EffectSourceIds[EffectIndex] != Card.CardInstanceId))
				{
					continue;
				}

				// Keep the serialized enum symbol, but treat every active copy as the
				// same fixed replacement. Additional Galecalls never add more damage.
				return 2;
			}
		}
	}
	return SanitizedDamage;
}

int32 ATCG_GameState::ApplyDamageResponsePassives(
	const FGuid& DamagedCardInstanceId,
	const FGuid& DamagingCardInstanceId)
{
	const FTCGCardInstance* DamagedCard = FindCardInstance(DamagedCardInstanceId);
	const FTCGCardInstance* DamagingCard = FindCardInstance(DamagingCardInstanceId);
	const FTCGCardInstance* DamagedTopCard = DamagedCard && DamagedCard->StackId.IsValid()
		? FindTopCardInStack(DamagedCard->StackId)
		: nullptr;
	const FTCGCardInstance* DamagingTopCard = DamagingCard && DamagingCard->StackId.IsValid()
		? FindTopCardInStack(DamagingCard->StackId)
		: nullptr;
	if (!DamagedCard
		|| !DamagingCard
		|| DamagedCard->Location != ETCGCardLocation::Board
		|| DamagingCard->Location != ETCGCardLocation::Board
		|| !DamagedTopCard
		|| !DamagingTopCard
		|| DamagedTopCard->CardInstanceId != DamagedCardInstanceId
		|| DamagedCard->OwnerPlayerIndex == DamagingCard->OwnerPlayerIndex)
	{
		return 0;
	}

	TArray<FGuid> EffectSourceIds;
	TArray<FTCGCardEffectRef> EffectRefs;
	GetInheritedEffectRefsForUnit(
		DamagedCardInstanceId,
		EffectSourceIds,
		EffectRefs);
	int32 AppliedCount = 0;
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (EffectRef.Trigger != ETCGEffectTrigger::None)
		{
			continue;
		}
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.StepType != ETCGEffectStepType::BurnDamagerWhenDamaged)
			{
				continue;
			}
			AppliedCount += ApplyBurnToCard(
				DamagingTopCard->CardInstanceId,
				FMath::Max(1, Step.Value),
				Step.BurnDamagePerTick > 0
					? Step.BurnDamagePerTick
					: 1,
				DamagedCardInstanceId,
				DamagedCard->OwnerPlayerIndex)
				? 1
				: 0;
		}
	}

	EffectSourceIds.Reset();
	EffectRefs.Reset();
	GetInheritedEffectRefsForUnit(
		DamagingTopCard->CardInstanceId,
		EffectSourceIds,
		EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (EffectRef.Trigger != ETCGEffectTrigger::None)
		{
			continue;
		}
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.StepType == ETCGEffectStepType::CurseUnitDamagedByThis)
			{
				AppliedCount += ApplyCurseToCard(
					DamagedTopCard->CardInstanceId,
					DamagingTopCard->CardInstanceId)
					? 1
					: 0;
			}
		}
	}
	return AppliedCount;
}

bool ATCG_GameState::DestroyAllBurningUnits(
	const FTCGEffectChainEntry& ChainEntry)
{
	struct FDestroyedMaterialInfo
	{
		FGuid CardInstanceId;
		int32 MaterialCountUnderThisCard = 0;
	};
	struct FPendingBurningDestruction
	{
		FGuid TopCardInstanceId;
		FGuid StackId;
		int32 OwnerPlayerIndex = INDEX_NONE;
		TArray<FDestroyedMaterialInfo> Materials;
		TArray<FTCGEffectChainEntry> CardEffectResponses;
	};

	TArray<FGuid> BurningUnitIds;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board
			|| !Card.StackId.IsValid()
			|| !HasActiveBurnStatus(Card))
		{
			continue;
		}
		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		if (TopCard && TopCard->CardInstanceId == Card.CardInstanceId)
		{
			BurningUnitIds.Add(Card.CardInstanceId);
		}
	}

	// Evaluate every replacement and protection before committing any destruction.
	// The surviving targets then leave as one movement event, so no death watcher
	// can enter or leave play between members of the "destroy all" batch.
	TArray<FPendingBurningDestruction> PendingDestructions;
	TArray<FGuid> StackIdsToDestroy;
	for (const FGuid& BurningUnitId : BurningUnitIds)
	{
		const FTCGCardInstance* BurningUnit = FindCardInstance(BurningUnitId);
		if (!BurningUnit
			|| BurningUnit->Location != ETCGCardLocation::Board
			|| !BurningUnit->StackId.IsValid())
		{
			continue;
		}
		if (DoesUnitHaveInheritedCannotBeDestroyedByCardEffects(BurningUnitId))
		{
			continue;
		}
		if (TryHandSaveReplacementForCardEffect(this, BurningUnitId))
		{
			continue;
		}

		BurningUnit = FindCardInstance(BurningUnitId);
		if (!BurningUnit
			|| BurningUnit->Location != ETCGCardLocation::Board
			|| !BurningUnit->StackId.IsValid())
		{
			continue;
		}

		FPendingBurningDestruction& Pending =
			PendingDestructions.Emplace_GetRef();
		Pending.TopCardInstanceId = BurningUnitId;
		Pending.StackId = BurningUnit->StackId;
		Pending.OwnerPlayerIndex = BurningUnit->OwnerPlayerIndex;
		StackIdsToDestroy.Add(Pending.StackId);

		BuildYourUnitDestroyedGraveyardResponseChain(
			Pending.OwnerPlayerIndex,
			BurningUnitId,
			Pending.CardEffectResponses);

		TArray<FGuid> InheritedEffectSourceIds;
		TArray<FTCGCardEffectRef> InheritedEffectRefs;
		GetInheritedEffectRefsForUnit(
			BurningUnitId,
			InheritedEffectSourceIds,
			InheritedEffectRefs);
		for (int32 EffectIndex = 0;
			EffectIndex < InheritedEffectRefs.Num();
			++EffectIndex)
		{
			const FTCGCardEffectRef& EffectRef = InheritedEffectRefs[EffectIndex];
			if (DoesCardEffectMatchTrigger(
				EffectRef,
				ETCGEffectTrigger::OnDestroyed))
			{
				AddCardEffectRefToChain(
					Pending.CardEffectResponses,
					InheritedEffectSourceIds[EffectIndex],
					ChainEntry.SourceCardInstanceId,
					EffectRef);
			}
		}

		BuildYourUnitDestroyedByCardEffectHandResponseChainForEffect(
			this,
			Pending.OwnerPlayerIndex,
			BurningUnitId,
			Pending.CardEffectResponses);
		TArray<FTCGEffectChainEntry> OpponentCardEffectResponses;
		BuildYourUnitDestroyedByOpponentCardEffectGraveyardResponseChain(
			Pending.OwnerPlayerIndex,
			BurningUnitId,
			ChainEntry.SourceCardInstanceId,
			OpponentCardEffectResponses);
		Pending.CardEffectResponses.Append(OpponentCardEffectResponses);

		for (const FTCGCardInstance& CandidateMaterial : MatchCards)
		{
			if (CandidateMaterial.Location != ETCGCardLocation::Board
				|| CandidateMaterial.StackId != Pending.StackId
				|| CandidateMaterial.CardInstanceId == BurningUnitId
				|| CandidateMaterial.StackIndex >= BurningUnit->StackIndex)
			{
				continue;
			}

			FDestroyedMaterialInfo& Material = Pending.Materials.Emplace_GetRef();
			Material.CardInstanceId = CandidateMaterial.CardInstanceId;
			for (const FTCGCardInstance& CardUnderMaterial : MatchCards)
			{
				if (CardUnderMaterial.Location == ETCGCardLocation::Board
					&& CardUnderMaterial.StackId == Pending.StackId
					&& CardUnderMaterial.CardInstanceId
						!= CandidateMaterial.CardInstanceId
					&& CardUnderMaterial.StackIndex
						< CandidateMaterial.StackIndex)
				{
					Material.MaterialCountUnderThisCard++;
				}
			}
		}
	}

	// "Destroy all" remains a legal no-op when no Units are Burning or every
	// Burning Unit was protected/replaced.
	if (StackIdsToDestroy.IsEmpty())
	{
		return true;
	}

	TArray<FTCGEffectChainEntry> CombinedResponseChain;
	if (!MoveStacksToLocationSimultaneously(
		StackIdsToDestroy,
		ETCGCardLocation::Graveyard,
		ETCGCardMoveReason::CardEffect,
		&CombinedResponseChain))
	{
		return false;
	}

	for (FPendingBurningDestruction& Pending : PendingDestructions)
	{
		AppendGrantedOnDeathEffects(
			Pending.TopCardInstanceId,
			Pending.CardEffectResponses);

		for (const FDestroyedMaterialInfo& Material : Pending.Materials)
		{
			const FTCGCardInstance* DestroyedMaterialCard =
				FindCardInstance(Material.CardInstanceId);
			if (!DestroyedMaterialCard
				|| DestroyedMaterialCard->Location
					!= ETCGCardLocation::Graveyard)
			{
				continue;
			}

			TArray<FTCGCardEffectRef> EffectRefs;
			GetPrintedEffectRefsForCard(*DestroyedMaterialCard, EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				if (!DoesCardEffectMatchTrigger(
					EffectRef,
					ETCGEffectTrigger::OnMaterialOfUnitDestroyedByCardEffect)
					|| (EffectRef.TriggerFilter.bRequireMaterialCount
						&& Material.MaterialCountUnderThisCard
							!= EffectRef.TriggerFilter.RequiredMaterialCount))
				{
					continue;
				}

				AddCardEffectRefToChain(
					Pending.CardEffectResponses,
					Material.CardInstanceId,
					Pending.TopCardInstanceId,
					EffectRef);
			}
		}

		for (FTCGEffectChainEntry& ResponseEntry : Pending.CardEffectResponses)
		{
			ResponseEntry.bIsSimultaneousTriggerBatchEntry = true;
			ResponseEntry.bSimultaneousTriggerBatchFinalized = false;
		}
		CombinedResponseChain.Append(Pending.CardEffectResponses);
	}

	if (!CombinedResponseChain.IsEmpty())
	{
		ResolveEffectChain(CombinedResponseChain);
	}

	return true;
}

bool ATCG_GameState::HealCardDefense(
	const FGuid& TargetCardInstanceId,
	const int32 HealAmount)
{
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	const FTCGCardInstance* TargetTopCard =
		TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
	if (HealAmount <= 0
		|| !TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetTopCard
		|| TargetTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	const int32 DefenseBeforeHeal = TargetCard->CurrentDefense;
	TargetCard->CurrentDefense = FMath::Clamp(
		DefenseBeforeHeal + HealAmount,
		0,
		GetEffectiveMaximumDefense(TargetCardInstanceId));
	if (TargetCard->CurrentDefense != DefenseBeforeHeal)
	{
		RegisterConcurrentEffectPresentationHold(
			TCGPresentationTiming::StatChangePulseDurationSeconds);
	}
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::GrantBurnAdjacentAlliesOnDeath(
	const FGuid& TargetCardInstanceId,
	const int32 DurationTurns)
{
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	const FTCGCardInstance* TargetTopCard =
		TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
	if (DurationTurns <= 0
		|| !TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetTopCard
		|| TargetTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	TargetCard->GrantedBurnAdjacentAlliesOnDeathTurns = FMath::Max(
		TargetCard->GrantedBurnAdjacentAlliesOnDeathTurns,
		DurationTurns);
	// Reapplying an equal or shorter Deathmark is still a successful status
	// application and must produce a fresh presentation cue.
	TargetCard->DeathmarkAppliedSerial = TargetCard->DeathmarkAppliedSerial < MAX_int32
		? TargetCard->DeathmarkAppliedSerial + 1
		: MAX_int32;
	RegisterConcurrentEffectPresentationHold(
		TCGPresentationTiming::StatusBadgeImpactDurationSeconds);
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::DealEffectDamageToCard(
	const FTCGEffectChainEntry& ChainEntry,
	const FGuid& TargetCardInstanceId,
	const int32 DamageAmount)
{
	FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
	const FTCGCardInstance* TargetTopCard =
		TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
	if (DamageAmount <= 0
		|| !TargetCard
		|| TargetCard->Location != ETCGCardLocation::Board
		|| !TargetTopCard
		|| TargetTopCard->CardInstanceId != TargetCardInstanceId)
	{
		return false;
	}

	const int32 DefenseBeforeDamage = TargetCard->CurrentDefense;
	const int32 DefenseAfterDamage =
		FMath::Max(0, DefenseBeforeDamage - DamageAmount);
	TargetCard->CurrentDefense = DefenseAfterDamage;
	// Damage-response passives are committed while both Units are still active,
	// including when this damage is lethal. This preserves the actual enemy Unit
	// that dealt the damage instead of trying to infer it after graveyard movement.
	ApplyDamageResponsePassives(
		TargetCardInstanceId,
		ChainEntry.SourceCardInstanceId);
	if (DefenseAfterDamage > 0)
	{
		if (DefenseAfterDamage != DefenseBeforeDamage)
		{
			RegisterConcurrentEffectPresentationHold(
				TCGPresentationTiming::StatChangePulseDurationSeconds);
		}
		ForceNetUpdate();
		return true;
	}

	StageLethalDefensePresentationPreviousValue(
		TargetCardInstanceId,
		DefenseBeforeDamage);
	FTCGEffectChainEntry DestroyEntry = ChainEntry;
	DestroyEntry.TargetCardInstanceId = TargetCardInstanceId;
	FTCGEffectStep DestroyStep;
	DestroyStep.StepType = ETCGEffectStepType::DestroyUnit;
	DestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
	const bool bDestructionResolved =
		DestroyTargetUnitByCardEffect(this, DestroyEntry, DestroyStep);

	// A card-effect destruction shield prevents lethal damage from leaving a live
	// Unit at zero DEF. Hand-save replacements have already left the field and are
	// restored normally on their next entry.
	TargetCard = FindCardInstance(TargetCardInstanceId);
	if (TargetCard && TargetCard->Location == ETCGCardLocation::Board)
	{
		ClearLethalDefensePresentationPreviousValue(TargetCardInstanceId);
		TargetCard->CurrentDefense = FMath::Max(1, TargetCard->CurrentDefense);
		const FTCGCardInstance* SurvivingTopCard = TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
		if (SurvivingTopCard
			&& SurvivingTopCard->CardInstanceId == TargetCardInstanceId
			&& TargetCard->CurrentDefense != DefenseBeforeDamage)
		{
			RegisterConcurrentEffectPresentationHold(
				TCGPresentationTiming::StatChangePulseDurationSeconds);
		}
	}
	if (!TargetCard || TargetCard->Location != ETCGCardLocation::Graveyard)
	{
		// Hand-save/banish replacements never emit the lethal Board -> Grave cue.
		ClearLethalDefensePresentationPreviousValue(TargetCardInstanceId);
	}
	ForceNetUpdate();
	return bDestructionResolved;
}

int32 ATCG_GameState::AppendGrantedOnDeathEffects(
	const FGuid& DestroyedCardInstanceId,
	TArray<FTCGEffectChainEntry>& InOutChain)
{
	FTCGCardInstance* DestroyedCard = FindCardInstance(DestroyedCardInstanceId);
	if (!DestroyedCard
		|| DestroyedCard->GrantedBurnAdjacentAlliesOnDeathTurns <= 0
		|| !IsValidPlayerIndex(DestroyedCard->OwnerPlayerIndex))
	{
		return 0;
	}

	const int32 BurnDuration =
		DestroyedCard->GrantedBurnAdjacentAlliesOnDeathTurns;
	// Consume and signal the granted effect before looking for recipients. A
	// Deathmark activates once when its Unit dies even if there are no adjacent
	// allies to receive Burn (or its former lane can no longer be resolved).
	DestroyedCard->GrantedBurnAdjacentAlliesOnDeathTurns = 0;
	DestroyedCard->DeathmarkActivatedSerial =
		DestroyedCard->DeathmarkActivatedSerial < MAX_int32
			? DestroyedCard->DeathmarkActivatedSerial + 1
			: MAX_int32;
	ForceNetUpdate();
	const FName SourceZoneId = DestroyedCard->Location == ETCGCardLocation::Board
		? DestroyedCard->ZoneId
		: DestroyedCard->LastBoardZoneId;
	const int32 SourceFieldIndex =
		ResolveFieldIndexForCardZone(*DestroyedCard, SourceZoneId);
	if (SourceFieldIndex == INDEX_NONE)
	{
		return 0;
	}

	int32 AppendedCount = 0;
	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		if (GetFieldZoneGridDistance(SourceFieldIndex, FieldIndex) != 1)
		{
			continue;
		}

		const FTCGCardInstance* AdjacentAlly = FindTopCardInZone(
			GetFieldZoneId(DestroyedCard->OwnerPlayerIndex, FieldIndex));
		if (!AdjacentAlly)
		{
			continue;
		}

		FTCGEffectStep BurnStep;
		BurnStep.StepType = ETCGEffectStepType::ApplyBurn;
		BurnStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		BurnStep.Value = BurnDuration;

		FTCGCardEffectRef RuntimeEffect;
		RuntimeEffect.DisplayName = NSLOCTEXT(
			"TCGRuntimeEffects",
			"GrantedBurnAdjacentAlliesOnDeath",
			"Burning Deathmark");
		RuntimeEffect.RulesText = NSLOCTEXT(
			"TCGRuntimeEffects",
			"GrantedBurnAdjacentAlliesOnDeathRules",
			"On death, burn adjacent allies.");
		RuntimeEffect.Trigger = ETCGEffectTrigger::OnDestroyed;
		RuntimeEffect.EffectId = FName(TEXT("Runtime_GrantedBurnAdjacentAlliesOnDeath"));
		RuntimeEffect.Steps.Add(BurnStep);

		FTCGEffectChainEntry RuntimeEntry;
		RuntimeEntry.ChainIndex = InOutChain.Num() + 1;
		RuntimeEntry.ActivationId = FGuid::NewGuid();
		RuntimeEntry.SourceCardInstanceId = DestroyedCardInstanceId;
		RuntimeEntry.SourceLocationAtActivation = DestroyedCard->Location;
		RuntimeEntry.SourceZoneIdAtActivation = SourceZoneId;
		RuntimeEntry.TargetCardInstanceId = AdjacentAlly->CardInstanceId;
		RuntimeEntry.TargetZoneIdAtActivation = AdjacentAlly->ZoneId;
		RuntimeEntry.SourceCardDefinitionId = DestroyedCard->CardDefinitionId;
		RuntimeEntry.Trigger = RuntimeEffect.Trigger;
		RuntimeEntry.EffectId = RuntimeEffect.EffectId;
		RuntimeEntry.EffectRef = RuntimeEffect;
		RuntimeEntry.ControllerPlayerIndex = DestroyedCard->OwnerPlayerIndex;
		RuntimeEntry.bRequiresSourceOnBoard = false;
		RuntimeEntry.bRequiresTargetOnBoard = true;
	RuntimeEntry.bOptionalAcceptanceProcessed = true;
	RuntimeEntry.bActivationPreparationProcessed = true;
	RuntimeEntry.ActivationNextStepIndex = RuntimeEffect.Steps.Num();
	// Deathmark is one status activation even when several adjacent allies are
	// affected. Only the first generated link owns the badge pulse; later links
	// still resolve and log normally without replaying the same status cue.
	RuntimeEntry.bActivationPresentationProcessed = AppendedCount > 0;
	InOutChain.Add(MoveTemp(RuntimeEntry));
		++AppendedCount;
	}

	return AppendedCount;
}

bool ATCG_GameState::ProcessEndOfPlacementTurnStatuses(
	const int32 EndingPlayerIndex)
{
	struct FPendingBurnTick
	{
		FGuid CardInstanceId;
		int32 DefenseBeforeDamage = 0;
		int32 ProjectedDefense = 0;
		bool bDestructionPrevented = false;
		bool bHandSaveReplacementApplied = false;
		TArray<FGuid> DamagingUnitCardInstanceIds;
	};

	TArray<FPendingBurnTick> PendingBurnTicks;
	TMap<FGuid, int32> BurnTickDamageByCard;
	FTCGCardInstance BatchSourceSnapshot;
	bool bHasBatchSource = false;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board
			|| !Card.StackId.IsValid())
		{
			continue;
		}

		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
		{
			continue;
		}

		// Older serialized/test cards may still carry only the compatibility status.
		// Promote it once, then normalize any legacy duplicates to one Burn status.
		if (Card.BurnStacks.IsEmpty()
			&& Card.BurnRemainingTurns > 0)
		{
			FTCGBurnStack& LegacyStack = Card.BurnStacks.AddDefaulted_GetRef();
			LegacyStack.AuthoredDamagePerTick = Card.BurnDamagePerTick > 0
				? Card.BurnDamagePerTick
				: 1;
			LegacyStack.DamagePerTick = LegacyStack.AuthoredDamagePerTick;
			LegacyStack.RemainingTurns = Card.BurnRemainingTurns;
			LegacyStack.AppliedActionTurnSerial = Card.BurnAppliedPlacementStepIndex;
			LegacyStack.LastTickActionTurnSerial = INDEX_NONE;
		}
		NormalizeBurnStatus(Card);

		int64 TotalBurnDamage = 0;
		bool bBurnTicked = false;
		TArray<FGuid> PendingTickSourceIds;
		for (FTCGBurnStack& Stack : Card.BurnStacks)
		{
			if (Stack.RemainingTurns <= 0
				|| Stack.LastTickActionTurnSerial == ActionTurnSerial)
			{
				continue;
			}
			// Burn mastery is a continuous passive, so resolve its replacement at
			// the moment Burn deals damage. The authored value lets the status
			// upgrade when the passive enters play and revert when it leaves.
			if (Stack.AuthoredDamagePerTick <= 0)
			{
				Stack.AuthoredDamagePerTick = Stack.DamagePerTick > 0
					? Stack.DamagePerTick
					: 1;
			}
			Stack.DamagePerTick = ResolveBurnDamagePerTickForController(
				Stack.SourceControllerPlayerIndex,
				Stack.AuthoredDamagePerTick);

			TotalBurnDamage = FMath::Min<int64>(
				TotalBurnDamage + Stack.DamagePerTick,
				static_cast<int64>(MAX_int32));
			if (Stack.SourceUnitCardInstanceId.IsValid())
			{
				PendingTickSourceIds.AddUnique(Stack.SourceUnitCardInstanceId);
			}
			Stack.RemainingTurns--;
			Stack.LastTickActionTurnSerial = ActionTurnSerial;
			bBurnTicked = true;
		}
		NormalizeBurnStatus(Card);
		if (!bBurnTicked || TotalBurnDamage <= 0)
		{
			continue;
		}
		Card.BurnTickSerial = Card.BurnTickSerial < MAX_int32
			? Card.BurnTickSerial + 1
			: MAX_int32;
		const int32 BurnDamagePerTick = static_cast<int32>(TotalBurnDamage);
		Card.LastBurnTickDamage = BurnDamagePerTick;

		FPendingBurnTick& PendingTick = PendingBurnTicks.Emplace_GetRef();
		PendingTick.CardInstanceId = Card.CardInstanceId;
		PendingTick.DefenseBeforeDamage = Card.CurrentDefense;
		PendingTick.ProjectedDefense = FMath::Max(
			0,
			Card.CurrentDefense - BurnDamagePerTick);
		PendingTick.DamagingUnitCardInstanceIds = MoveTemp(PendingTickSourceIds);
		BurnTickDamageByCard.Add(Card.CardInstanceId, BurnDamagePerTick);
		if (!bHasBatchSource)
		{
			BatchSourceSnapshot = Card;
			bHasBatchSource = true;
		}
	}

	if (PendingBurnTicks.IsEmpty())
	{
		RefreshContinuousBurningUnitBonuses();
		ForceNetUpdate();
		return true;
	}

	// Burn is an End Phase status batch, not an effect activation. Keep the resolver
	// depth raised across protection checks, the complete damage commit, and every
	// resulting destruction so movement/On Death chains cannot start between ticks.
	EffectChainResolutionDepth++;
	for (FPendingBurnTick& PendingTick : PendingBurnTicks)
	{
		if (PendingTick.ProjectedDefense > 0)
		{
			continue;
		}

		const FTCGCardInstance* TargetCard = FindCardInstance(
			PendingTick.CardInstanceId);
		const FTCGCardInstance* TargetTopCard =
			TargetCard && TargetCard->StackId.IsValid()
				? FindTopCardInStack(TargetCard->StackId)
				: nullptr;
		if (!TargetCard
			|| TargetCard->Location != ETCGCardLocation::Board
			|| !TargetTopCard
			|| TargetTopCard->CardInstanceId != PendingTick.CardInstanceId)
		{
			continue;
		}

		if (DoesUnitHaveInheritedCannotBeDestroyedByCardEffects(
			PendingTick.CardInstanceId))
		{
			PendingTick.bDestructionPrevented = true;
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Burn: Destruction prevented Target=%s Reason=InheritedCannotBeDestroyedByCardEffects"),
				*TargetCard->CardDefinitionId.ToString());
			continue;
		}

		PendingTick.bHandSaveReplacementApplied =
			TryHandSaveReplacementForCardEffect(
				this,
				PendingTick.CardInstanceId);
	}

	TArray<FTCGCardInstance> ChangedUnitSnapshots;
	ChangedUnitSnapshots.Reserve(PendingBurnTicks.Num());
	TArray<FGuid> LethalBurnTargetIds;
	LethalBurnTargetIds.Reserve(PendingBurnTicks.Num());
	for (const FPendingBurnTick& PendingTick : PendingBurnTicks)
	{
		if (PendingTick.bHandSaveReplacementApplied)
		{
			continue;
		}

		FTCGCardInstance* TargetCard = FindCardInstance(
			PendingTick.CardInstanceId);
		const FTCGCardInstance* TargetTopCard =
			TargetCard && TargetCard->StackId.IsValid()
				? FindTopCardInStack(TargetCard->StackId)
				: nullptr;
		if (!TargetCard
			|| TargetCard->Location != ETCGCardLocation::Board
			|| !TargetTopCard
			|| TargetTopCard->CardInstanceId != PendingTick.CardInstanceId)
		{
			continue;
		}

		StageLethalDefensePresentationPreviousValue(
			PendingTick.CardInstanceId,
			PendingTick.DefenseBeforeDamage);
		TargetCard->CurrentDefense = PendingTick.bDestructionPrevented
			? FMath::Max(1, PendingTick.ProjectedDefense)
			: PendingTick.ProjectedDefense;
		ChangedUnitSnapshots.Add(*TargetCard);
		if (TargetCard->CurrentDefense <= 0)
		{
			LethalBurnTargetIds.Add(PendingTick.CardInstanceId);
		}
	}

	// Each Burn tick is one simultaneous damage event. A damage-response passive
	// answers each distinct active enemy Unit that contributed damage, while every
	// lethal recipient is still present on the field.
	for (const FPendingBurnTick& PendingTick : PendingBurnTicks)
	{
		for (const FGuid& DamagingUnitId : PendingTick.DamagingUnitCardInstanceIds)
		{
			ApplyDamageResponsePassives(
				PendingTick.CardInstanceId,
				DamagingUnitId);
		}
	}

	// Replicate every final DEF value before any lethal movement. One presentation
	// event lets all Burn badges impact together while lethal DEF, glass, and shake
	// begin in the same beat.
	ForceNetUpdate();
	NotifyDefenseStatChangePresentation(
		ChangedUnitSnapshots,
		false,
		false,
		&BurnTickDamageByCard);

	// Every lethal result of this one Burn tick is one destruction event even
	// though the existing single-target destruction helper commits each stack in
	// sequence. The shared identity lets the deferred trigger window aggregate and
	// deduplicate global death watchers across all lethal recipients.
	const FGuid BurnDestructionTriggerEventId = LethalBurnTargetIds.IsEmpty()
		? FGuid()
		: BeginSimultaneousDestructionTriggerEvent(LethalBurnTargetIds);
	for (const FGuid& LethalTargetId : LethalBurnTargetIds)
	{
		const FTCGCardInstance* TargetCard = FindCardInstance(LethalTargetId);
		if (!TargetCard
			|| TargetCard->Location != ETCGCardLocation::Board
			|| !TargetCard->StackId.IsValid())
		{
			continue;
		}

		FTCGEffectChainEntry DestroyEntry;
		DestroyEntry.SourceCardInstanceId = BatchSourceSnapshot.CardInstanceId;
		DestroyEntry.SourceLocationAtActivation =
			BatchSourceSnapshot.Location;
		DestroyEntry.SourceZoneIdAtActivation = BatchSourceSnapshot.ZoneId;
		DestroyEntry.TargetCardInstanceId = LethalTargetId;
		DestroyEntry.TargetZoneIdAtActivation = TargetCard->ZoneId;
		DestroyEntry.SourceCardDefinitionId =
			BatchSourceSnapshot.CardDefinitionId;
		DestroyEntry.Trigger = ETCGEffectTrigger::OnEndPhase;
		DestroyEntry.ControllerPlayerIndex = IsValidPlayerIndex(EndingPlayerIndex)
			? EndingPlayerIndex
			: BatchSourceSnapshot.OwnerPlayerIndex;
		DestroyEntry.bRequiresSourceOnBoard = false;
		DestroyEntry.bRequiresTargetOnBoard = true;

		FTCGEffectStep DestroyStep;
		DestroyStep.StepType = ETCGEffectStepType::DestroyUnit;
		DestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
		if (!DestroyTargetUnitByCardEffect(
			this,
			DestroyEntry,
			DestroyStep,
			true,
			true,
			true))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Burn: Lethal destruction failed Target=%s"),
				*LethalTargetId.ToString());
		}
	}
	if (BurnDestructionTriggerEventId.IsValid())
	{
		EndSimultaneousDestructionTriggerEvent(
			BurnDestructionTriggerEventId);
	}

	EffectChainResolutionDepth--;
	RefreshContinuousBurningUnitBonuses();
	ForceNetUpdate();
	if (!bHasSuspendedEffectResolution && EffectChainResolutionDepth == 0)
	{
		while (!bHasSuspendedEffectResolution
			&& ResolveNextDeferredEffectWindow())
		{
		}
	}
	return true;
}

namespace
{

static bool TryDestroySpecificUnitByCardEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FGuid& UnitToDestroyId)
{
if (!GameState || !UnitToDestroyId.IsValid())
{
return false;
}

FTCGEffectChainEntry DestroyEntry = ChainEntry;
DestroyEntry.TargetCardInstanceId = UnitToDestroyId;

FTCGEffectStep DestroyStep;
DestroyStep.StepType = ETCGEffectStepType::DestroyUnit;
DestroyStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;

return DestroyTargetUnitByCardEffect(GameState, DestroyEntry, DestroyStep);
}

static FTCGCardInstance* FindFirstFilteredTopUnitForMatchingMaterialEffect(
ATCG_GameState* GameState,
const FTCGEffectTargetFilter& Filter,
int32 ControllerPlayerIndex,
const FGuid& SourceCardInstanceId,
int32 RequiredMaterialCount,
bool bUseRequiredMaterialCount)
{
if (!GameState)
{
return nullptr;
}

for (FTCGCardInstance& Card : GameState->MatchCards)
{
if (!DoesCardMatchGenericEffectFilter(
GameState,
Card,
Filter,
ControllerPlayerIndex,
SourceCardInstanceId))
{
continue;
}

if (Card.Location != ETCGCardLocation::Board || !Card.StackId.IsValid())
{
continue;
}

if (bUseRequiredMaterialCount
&& CountMaterialsUnderUnitForEffect(GameState, Card.CardInstanceId) != RequiredMaterialCount)
{
continue;
}

return &Card;
}

return nullptr;
}

static bool DestroyUnitsWithMatchingMaterialCountGeneric(
ATCG_GameState* GameState,
FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
if (!GameState)
{
return false;
}

auto IsValidTopUnitForOwner = [GameState](const FTCGCardInstance* Unit, int32 OwnerPlayerIndex)
{
if (!Unit
|| Unit->OwnerPlayerIndex != OwnerPlayerIndex
|| Unit->Location != ETCGCardLocation::Board
|| !Unit->StackId.IsValid())
{
return false;
}

const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(Unit->StackId);
return TopCard && TopCard->CardInstanceId == Unit->CardInstanceId;
};

FTCGCardInstance* OwnUnit = nullptr;
FTCGCardInstance* OpponentUnit = nullptr;

if (ChainEntry.SelectedTargetCardInstanceIds.Num() >= 2)
{
OwnUnit = GameState->FindCardInstance(ChainEntry.SelectedTargetCardInstanceIds[0]);
OpponentUnit = GameState->FindCardInstance(ChainEntry.SelectedTargetCardInstanceIds[1]);

const int32 OpponentPlayerIndex = 1 - ChainEntry.ControllerPlayerIndex;

if (!IsValidTopUnitForOwner(OwnUnit, ChainEntry.ControllerPlayerIndex))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Reason=InvalidSelectedOwnUnit"));

return false;
}

if (!IsValidTopUnitForOwner(OpponentUnit, OpponentPlayerIndex))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Own=%s Reason=InvalidSelectedOpponentUnit"),
OwnUnit ? *OwnUnit->CardDefinitionId.ToString() : TEXT("None"));

return false;
}

const int32 OwnSelectedMaterialCount = CountMaterialsUnderUnitForEffect(GameState, OwnUnit->CardInstanceId);
const int32 OpponentSelectedMaterialCount = CountMaterialsUnderUnitForEffect(GameState, OpponentUnit->CardInstanceId);

if (OwnSelectedMaterialCount != OpponentSelectedMaterialCount)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Own=%s Opponent=%s OwnMaterials=%d OpponentMaterials=%d Reason=SelectedMaterialCountMismatch"),
*OwnUnit->CardDefinitionId.ToString(),
*OpponentUnit->CardDefinitionId.ToString(),
OwnSelectedMaterialCount,
OpponentSelectedMaterialCount);

return false;
}
}
else
{
const bool bRequiresExactOwnUnit =
	Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
	|| ResolveSelectedTargetDeclarationStepIndex(ChainEntry, Step) != INDEX_NONE;
const FGuid BoundSelectedTargetId =
	ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
if (bRequiresExactOwnUnit)
{
if (!BoundSelectedTargetId.IsValid())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Reason=MissingBoundOwnUnit"));

return false;
}

FTCGCardInstance* SelectedUnit = GameState->FindCardInstance(BoundSelectedTargetId);
if (!IsValidTopUnitForOwner(SelectedUnit, ChainEntry.ControllerPlayerIndex))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Reason=InvalidBoundOwnUnit"));

return false;
}

OwnUnit = SelectedUnit;
}

if (!bRequiresExactOwnUnit)
{
FTCGEffectTargetFilter OwnFilter = Step.TargetFilter;
OwnFilter.OwnerMode = ETCGEffectTargetMode::Controller;
OwnFilter.RequiredLocation = ETCGCardLocation::Board;
OwnFilter.AllowedLocations.Reset();
OwnFilter.bRequireTopCard = true;

OwnUnit = FindFirstFilteredTopUnitForMatchingMaterialEffect(
GameState,
OwnFilter,
ChainEntry.ControllerPlayerIndex,
ChainEntry.SourceCardInstanceId,
0,
false);
}

if (!OwnUnit)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Reason=NoOwnUnit"));

return false;
}

const int32 MatchingMaterialCountForAutoTarget = CountMaterialsUnderUnitForEffect(GameState, OwnUnit->CardInstanceId);

FTCGEffectTargetFilter OpponentFilter = Step.SecondaryTargetFilter;
OpponentFilter.OwnerMode = ETCGEffectTargetMode::Opponent;
OpponentFilter.RequiredLocation = ETCGCardLocation::Board;
OpponentFilter.AllowedLocations.Reset();
OpponentFilter.bRequireTopCard = true;

OpponentUnit = FindFirstFilteredTopUnitForMatchingMaterialEffect(
GameState,
OpponentFilter,
ChainEntry.ControllerPlayerIndex,
ChainEntry.SourceCardInstanceId,
MatchingMaterialCountForAutoTarget,
true);

if (!OpponentUnit)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount failed Own=%s Materials=%d Reason=NoOpponentUnitWithSameMaterials"),
*OwnUnit->CardDefinitionId.ToString(),
MatchingMaterialCountForAutoTarget);

return false;
}
}

const FGuid OwnUnitId = OwnUnit->CardInstanceId;
const FGuid OpponentUnitId = OpponentUnit->CardInstanceId;
const FName OwnDefinitionId = OwnUnit->CardDefinitionId;
const FName OpponentDefinitionId = OpponentUnit->CardDefinitionId;
const int32 MatchingMaterialCount = CountMaterialsUnderUnitForEffect(GameState, OwnUnitId);

const bool bOwnDestroyResolved = TryDestroySpecificUnitByCardEffect(
GameState,
ChainEntry,
OwnUnitId);

const bool bOpponentDestroyResolved = TryDestroySpecificUnitByCardEffect(
GameState,
ChainEntry,
OpponentUnitId);

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: DestroyMatchingMaterialCount Own=%s Opponent=%s Materials=%d OwnResolved=%s OpponentResolved=%s Success=%s"),
*OwnDefinitionId.ToString(),
*OpponentDefinitionId.ToString(),
MatchingMaterialCount,
bOwnDestroyResolved ? TEXT("true") : TEXT("false"),
bOpponentDestroyResolved ? TEXT("true") : TEXT("false"),
(bOwnDestroyResolved && bOpponentDestroyResolved) ? TEXT("true") : TEXT("false"));

return bOwnDestroyResolved && bOpponentDestroyResolved;
}
}

bool ATCG_GameState::AddCardEffectRefToChain(TArray<FTCGEffectChainEntry>& Chain, const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId, const FTCGCardEffectRef& EffectRef)
{
	return UTCG_EffectResolver::AddCardEffectRefToChain(this, Chain, SourceCardInstanceId, TargetCardInstanceId, EffectRef);
}

bool ATCG_GameState::ResolveEffectChainEntry(const FTCGEffectChainEntry& ChainEntry)
{
	if (ChainEntry.EffectRef.Steps.Num() <= 0)
	{
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Chain entry has no modular steps Chain=%d Source=%s"), ChainEntry.ChainIndex, *ChainEntry.SourceCardDefinitionId.ToString());
		return false;
	}
	return ResolveModularEffectChainEntry(ChainEntry);
}

bool ATCG_GameState::ResolveModularEffectChainEntry(const FTCGEffectChainEntry& ChainEntry)
{
	if (ChainEntry.EffectRef.Steps.Num() <= 0) return false;

	if (bLogEffectResolution)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Resolve modular chain %d Source=%s Steps=%d"),
			ChainEntry.ChainIndex,
			*ChainEntry.SourceCardDefinitionId.ToString(),
			ChainEntry.EffectRef.Steps.Num());
	}
	FTCGEffectChainEntry WorkingEntry = ChainEntry;
	return ContinueModularEffectChainEntry(WorkingEntry, 0, true);
}

bool ATCG_GameState::TryResolveWouldBeDestroyedByBattle(
	const FGuid& CardInstanceId,
	const FGuid& DestroyerCardInstanceId)
{
	if (const bool* CachedResult = BattleReplacementResults.Find(CardInstanceId))
	{
		return *CachedResult;
	}
	// The replacement chain is still waiting on a player or a nested reaction.
	// Its result is finalized by the common effect-resume path before battle is
	// allowed to compare these cards again.
	if (BattleReplacementAttemptedCards.Contains(CardInstanceId))
	{
		return false;
	}

	if (!IsAttackDeclarationInProgress())
	{
		return false;
	}

	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* Destroyer = FindCardInstance(DestroyerCardInstanceId);
	if (!Card
		|| Card->Location != ETCGCardLocation::Board
		|| !Destroyer
		|| Destroyer->Location != ETCGCardLocation::Board)
	{
		return false;
	}

	TArray<FTCGEffectChainEntry> ReplacementChain;
	TArray<FGuid> EffectSourceCardInstanceIds;
	TArray<FTCGCardEffectRef> EffectRefs;
	GetInheritedEffectRefsForUnit(
		CardInstanceId,
		EffectSourceCardInstanceIds,
		EffectRefs);
	for (int32 EffectIndex = 0; EffectIndex < EffectRefs.Num(); ++EffectIndex)
	{
		const FTCGCardEffectRef& EffectRef = EffectRefs[EffectIndex];
		if (!DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnWouldBeDestroyedByBattle))
		{
			continue;
		}
		AddCardEffectRefToChain(
			ReplacementChain,
			EffectSourceCardInstanceIds[EffectIndex],
			DestroyerCardInstanceId,
			EffectRef);
	}

	BattleReplacementAttemptedCards.Add(CardInstanceId);
	if (ReplacementChain.Num() <= 0)
	{
		BattleReplacementResults.Add(CardInstanceId, false);
		return false;
	}

	ActiveBattleReplacementCardInstanceId = CardInstanceId;
	bActiveBattleReplacementAttempt = true;
	bActiveBattleReplacementPrevented = false;
	ResolveEffectChain(ReplacementChain);
	if (EffectChainResolutionDepth == 0
		&& !HasAnyPendingEffectChoice()
		&& !bHasSuspendedEffectResolution)
	{
		FinalizeActiveBattleDestructionReplacementAttempt();
	}
	return BattleReplacementResults.FindRef(CardInstanceId);
}


static bool ResolveSwapUnitZonesStep(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
bool bAutoSubmitDebugSwapChoice)
{
if (!GameState)
{
return false;
}

const bool bChoiceStarted = GameState->BeginPendingSwapOpponentUnitZonesChoice(
ChainEntry.ControllerPlayerIndex,
ChainEntry);

bool bAutoSubmittedChoice = false;

if (bChoiceStarted && bAutoSubmitDebugSwapChoice)
{
TArray<FGuid> ChoiceOptions;
GameState->GetPendingSwapOpponentUnitZonesChoiceOptions(ChoiceOptions);

if (ChoiceOptions.Num() >= 2)
{
bAutoSubmittedChoice = GameState->SubmitPendingSwapOpponentUnitZonesChoice(
ChainEntry.ControllerPlayerIndex,
ChoiceOptions[0],
ChoiceOptions[1]);
}
}

return bAutoSubmittedChoice;
}

static int32 DiscardRandomCardsFromPlayerHandByEffect(
ATCG_GameState* GameState,
int32 PlayerIndex,
int32 DiscardCount,
ETCGCardMoveReason MoveReason)
{
if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex) || DiscardCount <= 0)
{
return 0;
}

TArray<FTCGCardInstance> HandCards;
GameState->GetCardsInHand(PlayerIndex, HandCards);

if (HandCards.Num() < DiscardCount)
{
return 0;
}

TArray<FGuid> CardsToDiscard;
TArray<FName> DiscardedDefinitionIds;
CardsToDiscard.Reserve(DiscardCount);
DiscardedDefinitionIds.Reserve(DiscardCount);
while (CardsToDiscard.Num() < DiscardCount)
{
const int32 RandomIndex = FMath::RandRange(0, HandCards.Num() - 1);
CardsToDiscard.Add(HandCards[RandomIndex].CardInstanceId);
DiscardedDefinitionIds.Add(HandCards[RandomIndex].CardDefinitionId);
HandCards.RemoveAtSwap(RandomIndex);
}

if (!GameState->MoveCardsToLocationSimultaneously(
	CardsToDiscard,
	ETCGCardLocation::Graveyard,
	MoveReason))
{
	return 0;
}

for (const FName& CardDefinitionId : DiscardedDefinitionIds)
{
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: DiscardRandomCards Player=%d Card=%s"),
		PlayerIndex,
		*CardDefinitionId.ToString());
}

return DiscardCount;
}

namespace
{
static int32 ResolveOpponentDrawsByCardEffectResponses(
ATCG_GameState* GameState,
int32 DrawingPlayerIndex,
const FGuid& DrawEffectSourceCardId)
{
if (!GameState || !GameState->IsValidPlayerIndex(DrawingPlayerIndex))
{
return 0;
}

const int32 RespondingPlayerIndex = 1 - DrawingPlayerIndex;

TArray<FTCGCardInstance> HandCards;
GameState->GetCardsInHand(RespondingPlayerIndex, HandCards);

TArray<FTCGEffectChainEntry> ResponseChain;
for (const FTCGCardInstance& HandCard : HandCards)
{
TArray<FTCGCardEffectRef> EffectRefs;
GameState->GetPrintedEffectRefsForCard(HandCard, EffectRefs);

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
if (GameState->DoesCardEffectMatchTrigger(
EffectRef,
ETCGEffectTrigger::OnOpponentDrawsByCardEffect))
{
GameState->AddCardEffectRefToChain(
ResponseChain,
HandCard.CardInstanceId,
DrawEffectSourceCardId.IsValid() ? DrawEffectSourceCardId : HandCard.CardInstanceId,
EffectRef);
}
}
}

if (ResponseChain.Num() <= 0)
{
return 0;
}

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Opponent draw by card effect responses DrawingPlayer=%d RespondingPlayer=%d Count=%d"),
DrawingPlayerIndex,
RespondingPlayerIndex,
ResponseChain.Num());

GameState->ResolveEffectChain(ResponseChain);
return ResponseChain.Num();
}
}


static FGuid ResolveCardTargetForGenericPlayStep(
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
if (Step.TargetMode == ETCGEffectTargetMode::SourceCard || Step.TargetMode == ETCGEffectTargetMode::None)
{
return ChainEntry.SourceCardInstanceId;
}

return ChainEntry.TargetCardInstanceId;
}

static bool PlayTargetCardToFirstEmptyZoneForEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
if (!GameState)
{
return false;
}

const FGuid TargetCardInstanceId = ResolveCardTargetForGenericPlayStep(ChainEntry, Step);
const FTCGCardInstance* TargetCard = GameState->FindCardInstance(TargetCardInstanceId);

if (!TargetCard)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayCardToEmptyZone failed TargetMode=%s Reason=TargetMissing"),
GetTCGEffectTargetModeDebugName(Step.TargetMode));

return false;
}

const FName TargetDefinitionId = TargetCard->CardDefinitionId;

if (TargetCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayCardToEmptyZone failed Target=%s Reason=WrongController"),
*TargetDefinitionId.ToString());

return false;
}

if (TargetCard->Location == ETCGCardLocation::Board)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayCardToEmptyZone failed Target=%s Reason=AlreadyOnBoard"),
*TargetDefinitionId.ToString());

return false;
}

FName ChosenZoneId = NAME_None;
for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
{
const FName CandidateZoneId = ATCG_GameState::GetFieldZoneId(ChainEntry.ControllerPlayerIndex, FieldIndex);

FGuid ExistingStackId;
if (!GameState->FindStackIdInZone(CandidateZoneId, ExistingStackId))
{
ChosenZoneId = CandidateZoneId;
break;
}
}

if (ChosenZoneId.IsNone())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayCardToEmptyZone failed Target=%s Reason=NoEmptyZone"),
*TargetDefinitionId.ToString());

return false;
}

const bool bPlayed = GameState->PlaySourceCardToEmptyZone(
	TargetCardInstanceId,
	ChosenZoneId);

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayCardToEmptyZone Target=%s Zone=%s Played=%s"),
*TargetDefinitionId.ToString(),
*ChosenZoneId.ToString(),
bPlayed ? TEXT("true") : TEXT("false"));

return bPlayed;
}


static bool DoesCardNameMatchFilterForEffect(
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

for (const FString& ExcludedName : Filter.ExcludedNameContainsAny)
{
if (ContainsName(ExcludedName))
{
return false;
}
}

if (Filter.NameContainsAny.Num() <= 0)
{
return true;
}

for (const FString& NameOption : Filter.NameContainsAny)
{
if (ContainsName(NameOption))
{
return true;
}
}

return false;
}

static bool DoesCardMatchGenericEffectFilter(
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
if (Filter.bRequireNotBurning && HasActiveBurnStatus(Card)) return false;
if (Filter.bRequireCursed && !Card.bCursed) return false;
if (Filter.bExcludeSourceCard && Card.CardInstanceId == SourceCardInstanceId) return false;
if (Filter.bExcludeSourceUnit && Card.Location == ETCGCardLocation::Board)
{
const FTCGCardInstance* SourceCard = GameState->FindCardInstance(SourceCardInstanceId);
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
if (!DoesCardNameMatchFilterForEffect(GameState, Card, Filter)) return false;
if (Filter.bRequireAdjacentToSourceZone
	&& !IsCardAdjacentToEffectSource(GameState, Card, SourceCardInstanceId)) return false;
if (Filter.bRequirePrintedOnPlayEffect
	&& !DoesCardPrintOnPlayEffect(GameState, Card)) return false;

if (Filter.bRequireTopCard)
{
if (Card.Location != ETCGCardLocation::Board || !Card.StackId.IsValid()) return false;
const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(Card.StackId);
if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
{
return false;
}
}

if (Filter.bRequireMaterialCount)
{
if (Card.Location != ETCGCardLocation::Board || !Card.StackId.IsValid())
{
return false;
}

if (CountMaterialsUnderUnitForEffect(GameState, Card.CardInstanceId) != Filter.RequiredMaterialCount)
{
return false;
}
}

if (Filter.bRequireMinimumMaterialCount)
{
if (Card.Location != ETCGCardLocation::Board || !Card.StackId.IsValid())
{
return false;
}

if (CountMaterialsUnderUnitForEffect(GameState, Card.CardInstanceId) < Filter.MinimumMaterialCount)
{
return false;
}
}

return true;
}

static int32 CountCardsMatchingValueFilter(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectTargetFilter& Filter)
{
	if (!GameState)
	{
		return 0;
	}

	int32 Count = 0;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (DoesCardMatchGenericEffectFilter(
			GameState,
			Card,
			Filter,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId))
		{
			Count++;
		}
	}
	return Count;
}

static int32 ResolveEffectStepNumericValue(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const FGuid& ResolvedTargetCardInstanceId = FGuid())
{
	if (!GameState || Step.ValueMode == ETCGEffectValueMode::Fixed)
	{
		return Step.Value + Step.ValueOffset;
	}

	const int32 Multiplier = Step.Value == 0 ? 1 : Step.Value;
	int32 DynamicCount = 0;
	switch (Step.ValueMode)
	{
	case ETCGEffectValueMode::CardsUnderneathSource:
		DynamicCount = GameState->GetCardsUnderneathCount(
			ResolveSourceUnitContextForEffect(
				GameState,
				ChainEntry));
		break;
	case ETCGEffectValueMode::CardsUnderneathTarget:
		DynamicCount = GameState->GetCardsUnderneathCount(ResolvedTargetCardInstanceId);
		break;
	case ETCGEffectValueMode::WaterCardsInControllerGraveyard:
		DynamicCount = GameState->CountCardsInLocationByElement(
			ChainEntry.ControllerPlayerIndex,
			ETCGCardLocation::Graveyard,
			ETCGCardElement::Water);
		break;
	case ETCGEffectValueMode::ElementCardsInControllerGraveyard:
		DynamicCount = GameState->CountCardsInLocationByElement(
			ChainEntry.ControllerPlayerIndex,
			ETCGCardLocation::Graveyard,
			Step.TargetFilter.RequiredElement);
		break;
	case ETCGEffectValueMode::ElementCardsOnFieldAllPlayers:
		DynamicCount = GameState->CountCardsOnFieldByElementAllPlayers(
			Step.TargetFilter.RequiredElement);
		break;
	case ETCGEffectValueMode::CardsMatchingTargetFilter:
		DynamicCount = CountCardsMatchingValueFilter(GameState, ChainEntry, Step.TargetFilter);
		break;
	case ETCGEffectValueMode::TriggerTargetCost:
	{
		const FGuid TargetId = ResolvedTargetCardInstanceId.IsValid()
			? ResolvedTargetCardInstanceId
			: ChainEntry.TargetCardInstanceId;
		const FTCGCardInstance* TriggerTarget = GameState->FindCardInstance(TargetId);
		DynamicCount = TriggerTarget ? FMath::Max(0, TriggerTarget->Cost) : 0;
		break;
	}
	case ETCGEffectValueMode::FixedIfCardsMatchingTargetFilterAtLeast:
		return CountCardsMatchingValueFilter(GameState, ChainEntry, Step.TargetFilter)
			>= FMath::Max(0, Step.MinimumMatchingCardCount)
			? Step.Value
			: 0;
	case ETCGEffectValueMode::BurningCardsOnFieldAllPlayers:
		for (const FTCGCardInstance& Card : GameState->MatchCards)
		{
			if (Card.Location != ETCGCardLocation::Board
				|| !HasActiveBurnStatus(Card)
				|| !Card.StackId.IsValid())
			{
				continue;
			}
			const FTCGCardInstance* TopCard = GameState->FindTopCardInStack(Card.StackId);
			if (TopCard && TopCard->CardInstanceId == Card.CardInstanceId)
			{
				++DynamicCount;
			}
		}
		break;
	case ETCGEffectValueMode::BurningEnemyUnits:
		DynamicCount = GameState->CountBurningUnitsControlledBy(
			1 - ChainEntry.ControllerPlayerIndex);
		break;
	default:
		break;
	}
	return (Multiplier * DynamicCount) + Step.ValueOffset;
}

static bool CanAttachSelectedUnitToSourceAsEssence(
	const ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const FTCGCardInstance& CandidateTarget)
{
	if (!GameState)
	{
		return false;
	}

	const FTCGCardInstance* SourceCard = GameState->FindCardInstance(
		ResolveSourceUnitContextForEffect(GameState, ChainEntry));
	if (!SourceCard
		|| SourceCard->Location != ETCGCardLocation::Board
		|| CandidateTarget.Location != ETCGCardLocation::Board
		|| !SourceCard->StackId.IsValid()
		|| !CandidateTarget.StackId.IsValid()
		|| SourceCard->StackId == CandidateTarget.StackId)
	{
		return false;
	}

	const FTCGCardInstance* SourceTop =
		GameState->FindTopCardInStack(SourceCard->StackId);
	const FTCGCardInstance* TargetTop =
		GameState->FindTopCardInStack(CandidateTarget.StackId);
	return SourceTop
		&& TargetTop
		&& SourceTop->CardInstanceId == SourceCard->CardInstanceId
		&& TargetTop->CardInstanceId == CandidateTarget.CardInstanceId
		&& DoesCardMatchGenericEffectFilter(
			GameState,
			CandidateTarget,
			Step.TargetFilter,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId);
}

static bool AttachSelectedUnitToSourceAsEssence(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	FTCGCardInstance* SourceCard = GameState->FindCardInstance(
		ResolveSourceUnitContextForEffect(GameState, ChainEntry));
	const FGuid BoundTargetCardInstanceId =
		ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
	FTCGCardInstance* TargetCard = GameState->FindCardInstance(BoundTargetCardInstanceId);
	if (!SourceCard
		|| !TargetCard
		|| !CanAttachSelectedUnitToSourceAsEssence(
			GameState,
			ChainEntry,
			Step,
			*TargetCard))
	{
		return false;
	}

	const FGuid OldTargetStackId = TargetCard->StackId;
	TArray<FGuid> FormerEssenceIds;
	for (const FTCGCardInstance& Card : GameState->MatchCards)
	{
		if (Card.Location == ETCGCardLocation::Board
			&& Card.StackId == OldTargetStackId
			&& Card.CardInstanceId != TargetCard->CardInstanceId)
		{
			FormerEssenceIds.Add(Card.CardInstanceId);
		}
	}

	bool bMovedFormerEssence = true;
	for (const FGuid& EssenceId : FormerEssenceIds)
	{
		bMovedFormerEssence &= GameState->MoveCardToLocation(
			EssenceId,
			ETCGCardLocation::Graveyard,
			ETCGCardMoveReason::CardEffect);
	}
	if (!bMovedFormerEssence)
	{
		return false;
	}

	SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
	TargetCard = GameState->FindCardInstance(BoundTargetCardInstanceId);
	if (!SourceCard || !TargetCard || SourceCard->Location != ETCGCardLocation::Board)
	{
		return false;
	}

	const FTCGCardInstance BeforeSnapshot = *TargetCard;
	TargetCard->BurnStacks.Reset();
	TargetCard->BurnTickSerial = 0;
	TargetCard->LastBurnTickDamage = 0;
	TargetCard->BurnRemainingTurns = 0;
	TargetCard->BurnDamagePerTick = 0;
	TargetCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
	// Preserve the captured card's owner. Its current stack/zone expresses control,
	// while future detach or stack-leave movement still returns it to its owner.
	TargetCard->Location = ETCGCardLocation::Board;
	TargetCard->LocationIndex = INDEX_NONE;
	TargetCard->ZoneId = SourceCard->ZoneId;
	TargetCard->StackId = SourceCard->StackId;
	TargetCard->StackIndex = SourceCard->StackIndex;
	SourceCard->StackIndex++;
	GameState->NotifyCardMovementPresentation(
		BeforeSnapshot,
		*TargetCard,
		ETCGCardMoveReason::CardEffect,
		ETCGCardTravelStyle::Attach);
	return true;
}

static bool MoveSelectedTargetsToHandForEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	const int32 MaximumCount = Step.Value > 0 ? Step.Value : MAX_int32;
	const FTCGEffectTargetFilter& SelectedTargetFilter =
		ResolveSelectedTargetFilterForEffectStep(ChainEntry, Step);
	TArray<FGuid> SelectedIds;
	TSet<FGuid> SeenIds;
	const TArray<FGuid>* TargetIds =
		ResolveSelectedTargetCollectionForEffectStep(ChainEntry, Step);
	if (!TargetIds)
	{
		return false;
	}
	for (const FGuid& SelectedId : *TargetIds)
	{
		if (!SelectedId.IsValid() || SeenIds.Contains(SelectedId))
		{
			continue;
		}
		const FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		if (!SelectedCard
			|| !DoesCardMatchGenericEffectFilter(
				GameState,
				*SelectedCard,
				SelectedTargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId))
		{
			continue;
		}
		SeenIds.Add(SelectedId);
		SelectedIds.Add(SelectedId);
		if (SelectedIds.Num() >= MaximumCount)
		{
			break;
		}
	}

	if (SelectedIds.Num() <= 0)
	{
		return Step.bAllowPartialSuccess;
	}
	if (!Step.bAllowPartialSuccess && Step.Value > 0 && SelectedIds.Num() < Step.Value)
	{
		return false;
	}

	bool bMovedAll = true;
	for (const FGuid& SelectedId : SelectedIds)
	{
		bMovedAll &= GameState->MoveCardToLocation(
			SelectedId,
			ETCGCardLocation::Hand,
			ETCGCardMoveReason::CardEffect);
	}
	return bMovedAll;
}

static bool MoveSelectedTargetsToGraveyardForEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const ETCGCardMoveReason MoveReason)
{
	if (!GameState)
	{
		return false;
	}

	const int32 RequiredCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
	const FTCGEffectTargetFilter& SelectedTargetFilter =
		ResolveSelectedTargetFilterForEffectStep(ChainEntry, Step);
	const TArray<FGuid>* TargetIds =
		ResolveSelectedTargetCollectionForEffectStep(ChainEntry, Step);
	if (!TargetIds)
	{
		return false;
	}

	TArray<FGuid> SelectedIds;
	TSet<FGuid> SeenIds;
	for (const FGuid& SelectedId : *TargetIds)
	{
		if (!SelectedId.IsValid() || SeenIds.Contains(SelectedId))
		{
			continue;
		}
		const FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		if (!SelectedCard
			|| SelectedCard->Location == ETCGCardLocation::Board
			|| SelectedCard->Location == ETCGCardLocation::Graveyard
			|| !DoesCardMatchGenericEffectFilter(
				GameState,
				*SelectedCard,
				SelectedTargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId))
		{
			continue;
		}

		SeenIds.Add(SelectedId);
		SelectedIds.Add(SelectedId);
		if (SelectedIds.Num() >= RequiredCount)
		{
			break;
		}
	}

	if (SelectedIds.Num() != RequiredCount)
	{
		return false;
	}

	return GameState->MoveCardsToLocationSimultaneously(
		SelectedIds,
		ETCGCardLocation::Graveyard,
		MoveReason == ETCGCardMoveReason::ActivationCost
			? ETCGCardMoveReason::ActivationCost
			: ETCGCardMoveReason::CardEffectSend);
}

bool ATCG_GameState::IsCardEligibleForEffectTarget(
	const FTCGCardInstance& Card,
	const FTCGEffectTargetFilter& TargetFilter,
	int32 ControllerPlayerIndex,
	const FGuid& SourceCardInstanceId) const
{
	return DoesCardMatchGenericEffectFilter(
		this,
		Card,
		TargetFilter,
		ControllerPlayerIndex,
		SourceCardInstanceId);
}

static bool AttachSourceToFirstFilteredUnitMaterialForEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
if (!GameState)
{
return false;
}

FTCGCardInstance* SourceCard = GameState->FindCardInstance(ChainEntry.SourceCardInstanceId);
if (!SourceCard)
{
return false;
}

FTCGCardInstance* TargetTopCard = nullptr;

if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
{
TargetTopCard = GameState->FindCardInstance(
	ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step));
}
else if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
{
TargetTopCard = GameState->FindCardInstance(ChainEntry.TargetCardInstanceId);
}
else
{
for (FTCGCardInstance& Card : GameState->MatchCards)
{
if (!DoesCardMatchGenericEffectFilter(
GameState,
Card,
Step.TargetFilter,
ChainEntry.ControllerPlayerIndex,
ChainEntry.SourceCardInstanceId))
{
continue;
}

if (Card.CardInstanceId == ChainEntry.SourceCardInstanceId)
{
continue;
}

TargetTopCard = &Card;
break;
}
}

if (!TargetTopCard
	|| TargetTopCard->Location != ETCGCardLocation::Board
	|| !TargetTopCard->StackId.IsValid()
	|| TargetTopCard->CardInstanceId == ChainEntry.SourceCardInstanceId
	|| !GameState->FindTopCardInStack(TargetTopCard->StackId)
	|| GameState->FindTopCardInStack(TargetTopCard->StackId)->CardInstanceId != TargetTopCard->CardInstanceId
	|| (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
		&& !DoesCardMatchGenericEffectFilter(
			GameState,
			*TargetTopCard,
			Step.TargetFilter,
			ChainEntry.ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId)))
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: AttachSourceToUnitMaterial failed Source=%s Reason=NoFilteredTarget"),
SourceCard ? *SourceCard->CardDefinitionId.ToString() : TEXT("None"));

return false;
}

if (ChainEntry.Trigger == ETCGEffectTrigger::OnYourUnitPlayed
&& Step.TargetMode == ETCGEffectTargetMode::TriggerTarget
&& SourceCard->Location != ETCGCardLocation::Hand)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: AttachSourceToUnitMaterial failed Source=%s Reason=SourceNotInHand"),
*SourceCard->CardDefinitionId.ToString());

return false;
}

const FName SourceDefinitionId = SourceCard->CardDefinitionId;
const FName TargetDefinitionId = TargetTopCard->CardDefinitionId;

const FTCGCardInstance BeforeSnapshot = *SourceCard;
SourceCard->OwnerPlayerIndex = TargetTopCard->OwnerPlayerIndex;
SourceCard->BurnStacks.Reset();
SourceCard->BurnTickSerial = 0;
SourceCard->LastBurnTickDamage = 0;
SourceCard->BurnRemainingTurns = 0;
SourceCard->BurnDamagePerTick = 0;
SourceCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
SourceCard->Location = ETCGCardLocation::Board;
SourceCard->LocationIndex = INDEX_NONE;
SourceCard->ZoneId = TargetTopCard->ZoneId;
SourceCard->StackId = TargetTopCard->StackId;
SourceCard->StackIndex = TargetTopCard->StackIndex;

TargetTopCard->StackIndex++;
GameState->NotifyCardMovementPresentation(
	BeforeSnapshot,
	*SourceCard,
	ETCGCardMoveReason::CardEffect,
	ETCGCardTravelStyle::Attach);

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: AttachSourceToUnitMaterial Source=%s Target=%s Attached=true"),
*SourceDefinitionId.ToString(),
*TargetDefinitionId.ToString());

return true;
}

static bool AttachSelectedGraveyardCardsToUnitMaterialForEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const FGuid& TargetUnitCardInstanceId,
	const int32 RequestedCount,
	const TArray<FGuid>* ExplicitGraveyardTargetIds,
	const FTCGEffectTargetFilter* GraveyardTargetFilter)
{
	if (!GameState || !TargetUnitCardInstanceId.IsValid())
	{
		return false;
	}

	FTCGCardInstance* TargetUnit = GameState->FindCardInstance(TargetUnitCardInstanceId);
	if (!TargetUnit
		|| TargetUnit->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
		|| TargetUnit->Location != ETCGCardLocation::Board
		|| !TargetUnit->StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* TargetTopCard = GameState->FindTopCardInStack(TargetUnit->StackId);
	if (!TargetTopCard || TargetTopCard->CardInstanceId != TargetUnit->CardInstanceId)
	{
		return false;
	}

	TArray<FGuid> SelectedGraveyardCardIds;
	TSet<FGuid> UniqueIds;
	const TArray<FGuid>* TargetIds = ExplicitGraveyardTargetIds
		? ExplicitGraveyardTargetIds
		: ResolveSelectedTargetCollectionForEffectStep(ChainEntry, Step);
	if (!TargetIds)
	{
		return false;
	}
	for (const FGuid& SelectedId : *TargetIds)
	{
		if (!SelectedId.IsValid()
			|| SelectedId == TargetUnitCardInstanceId
			|| UniqueIds.Contains(SelectedId))
		{
			continue;
		}

		const FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		if (!SelectedCard
			|| SelectedCard->Location != ETCGCardLocation::Graveyard
			|| (GraveyardTargetFilter
				? !GameState->IsCardEligibleForEffectTarget(
					*SelectedCard,
					*GraveyardTargetFilter,
					ChainEntry.ControllerPlayerIndex,
					ChainEntry.SourceCardInstanceId)
				: SelectedCard->OwnerPlayerIndex
					!= ChainEntry.ControllerPlayerIndex))
		{
			continue;
		}

		UniqueIds.Add(SelectedId);
		SelectedGraveyardCardIds.Add(SelectedId);
	}

	const int32 AttachCount = FMath::Max(1, RequestedCount);
	if (SelectedGraveyardCardIds.Num() < AttachCount)
	{
		return false;
	}

	// The most recently selected graveyard targets belong to this step sequence.
	if (SelectedGraveyardCardIds.Num() > AttachCount)
	{
		SelectedGraveyardCardIds.RemoveAt(
			0,
			SelectedGraveyardCardIds.Num() - AttachCount,
			EAllowShrinking::No);
	}

	// Validate the complete group before moving anything so a stale target cannot
	// leave a partially attached result.
	for (const FGuid& SelectedId : SelectedGraveyardCardIds)
	{
		const FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		if (!SelectedCard
			|| SelectedCard->Location != ETCGCardLocation::Graveyard
			|| (GraveyardTargetFilter
				? !GameState->IsCardEligibleForEffectTarget(
					*SelectedCard,
					*GraveyardTargetFilter,
					ChainEntry.ControllerPlayerIndex,
					ChainEntry.SourceCardInstanceId)
				: SelectedCard->OwnerPlayerIndex
					!= ChainEntry.ControllerPlayerIndex))
		{
			return false;
		}
	}

	for (const FGuid& SelectedId : SelectedGraveyardCardIds)
	{
		FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		const FTCGCardInstance BeforeSnapshot = *SelectedCard;
		SelectedCard->BurnStacks.Reset();
		SelectedCard->BurnTickSerial = 0;
		SelectedCard->LastBurnTickDamage = 0;
		SelectedCard->BurnRemainingTurns = 0;
		SelectedCard->BurnDamagePerTick = 0;
		SelectedCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
		SelectedCard->Location = ETCGCardLocation::Board;
		SelectedCard->LocationIndex = INDEX_NONE;
		SelectedCard->ZoneId = TargetUnit->ZoneId;
		SelectedCard->StackId = TargetUnit->StackId;
		SelectedCard->StackIndex = TargetUnit->StackIndex;
		TargetUnit->StackIndex++;
		GameState->NotifyCardMovementPresentation(
			BeforeSnapshot,
			*SelectedCard,
			ETCGCardMoveReason::CardEffect,
			ETCGCardTravelStyle::Attach);
	}

	return true;
}

static bool MoveSelectedGraveyardTargetsToBottomDeckForEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	const int32 RequestedCount,
	const bool bUseAllWhenCountIsZero,
	const bool bAllowPartialSuccess)
{
	if (!GameState)
	{
		return false;
	}

	TArray<FGuid> SelectedGraveyardCardIds;
	TSet<FGuid> UniqueIds;
	const TArray<FGuid>* TargetIds =
		ResolveSelectedTargetCollectionForEffectStep(ChainEntry, Step);
	if (!TargetIds)
	{
		return false;
	}
	for (const FGuid& SelectedId : *TargetIds)
	{
		if (!SelectedId.IsValid() || UniqueIds.Contains(SelectedId))
		{
			continue;
		}

		const FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		if (!SelectedCard || SelectedCard->Location != ETCGCardLocation::Graveyard)
		{
			continue;
		}

		UniqueIds.Add(SelectedId);
		SelectedGraveyardCardIds.Add(SelectedId);
	}

	int32 MoveCount = RequestedCount;
	if (MoveCount <= 0)
	{
		MoveCount = bUseAllWhenCountIsZero ? SelectedGraveyardCardIds.Num() : 1;
	}

	if (MoveCount <= 0 || SelectedGraveyardCardIds.Num() <= 0)
	{
		return false;
	}

	if (SelectedGraveyardCardIds.Num() < MoveCount)
	{
		if (!bAllowPartialSuccess)
		{
			return false;
		}
		MoveCount = SelectedGraveyardCardIds.Num();
	}

	// Value consumes the most recently selected graveyard targets. Value zero on
	// MoveSelectedTargetsToBottomDeck intentionally means all selected targets.
	if (SelectedGraveyardCardIds.Num() > MoveCount)
	{
		SelectedGraveyardCardIds.RemoveAt(
			0,
			SelectedGraveyardCardIds.Num() - MoveCount,
			EAllowShrinking::No);
	}

	for (const FGuid& SelectedId : SelectedGraveyardCardIds)
	{
		const FTCGCardInstance* SelectedCard = GameState->FindCardInstance(SelectedId);
		if (!SelectedCard || SelectedCard->Location != ETCGCardLocation::Graveyard)
		{
			return false;
		}
	}

	bool bMovedAll = true;
	for (const FGuid& SelectedId : SelectedGraveyardCardIds)
	{
		bMovedAll &= GameState->MoveCardToBottomOfDeck(SelectedId);
	}
	return bMovedAll;
}

static bool PlayFirstFilteredHandCardToEmptyZoneForEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
if (!GameState)
{
return false;
}

FName ChosenZoneId = NAME_None;
for (int32 FieldIndex = 0; FieldIndex < ATCG_GameState::FieldZoneCount; ++FieldIndex)
{
const FName CandidateZoneId = ATCG_GameState::GetFieldZoneId(ChainEntry.ControllerPlayerIndex, FieldIndex);

FGuid ExistingStackId;
if (!GameState->FindStackIdInZone(CandidateZoneId, ExistingStackId))
{
ChosenZoneId = CandidateZoneId;
break;
}
}

if (ChosenZoneId.IsNone())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayHandCardToEmptyZone failed Player=%d Reason=NoEmptyZone"),
ChainEntry.ControllerPlayerIndex);

return false;
}

FTCGEffectTargetFilter HandFilter = Step.TargetFilter;
HandFilter.OwnerMode = ETCGEffectTargetMode::Controller;
HandFilter.RequiredLocation = ETCGCardLocation::Hand;
HandFilter.AllowedLocations.Reset();
HandFilter.bRequireTopCard = false;

FGuid CardToPlayId;
FName CardToPlayDefinitionId = NAME_None;
for (const FTCGCardInstance& Card : GameState->MatchCards)
{
if (!DoesCardMatchGenericEffectFilter(
		GameState,
		Card,
		HandFilter,
		ChainEntry.ControllerPlayerIndex,
		ChainEntry.SourceCardInstanceId))
{
continue;
}

CardToPlayId = Card.CardInstanceId;
CardToPlayDefinitionId = Card.CardDefinitionId;
break;
}

if (!CardToPlayId.IsValid())
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayHandCardToEmptyZone failed Player=%d Reason=NoFilteredHandCard"),
ChainEntry.ControllerPlayerIndex);

return false;
}

const bool bPlayed = GameState->PlayCardToZone(CardToPlayId, ChosenZoneId);

UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: PlayHandCardToEmptyZone Card=%s Zone=%s Played=%s"),
*CardToPlayDefinitionId.ToString(),
*ChosenZoneId.ToString(),
bPlayed ? TEXT("true") : TEXT("false"));

return bPlayed;
}


static bool PlayFirstFilteredHandCardOnFirstFilteredUnitForEffect(
	ATCG_GameState* GameState,
	const FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	FTCGEffectTargetFilter HandFilter = Step.TargetFilter;
	HandFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	HandFilter.RequiredLocation = ETCGCardLocation::Hand;
	HandFilter.AllowedLocations.Reset();
	HandFilter.bRequireTopCard = false;

	FTCGEffectTargetFilter UnitFilter = Step.SecondaryTargetFilter;
	UnitFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	UnitFilter.RequiredLocation = ETCGCardLocation::Board;
	UnitFilter.AllowedLocations.Reset();
	UnitFilter.bRequireTopCard = true;

	for (const FTCGCardInstance& CardToPlay : GameState->MatchCards)
	{
		if (!DoesCardMatchGenericEffectFilter(
				GameState,
				CardToPlay,
				HandFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId))
		{
			continue;
		}

		for (const FTCGCardInstance& TargetUnit : GameState->MatchCards)
		{
			if (!DoesCardMatchGenericEffectFilter(
					GameState,
					TargetUnit,
					UnitFilter,
					ChainEntry.ControllerPlayerIndex,
					ChainEntry.SourceCardInstanceId)
				|| !CanPlayCardOnUnitForEffect(
					GameState,
					CardToPlay,
					TargetUnit,
					ChainEntry.ControllerPlayerIndex,
					Step))
			{
				continue;
			}

			return GameState->PlayCardOnUnitByEffect(
				CardToPlay.CardInstanceId,
				TargetUnit.CardInstanceId,
				Step.bIgnorePlacementElementRestriction,
				Step.bIgnorePlacementCostRestriction);
		}
	}

	return false;
}

static bool PlayFirstFilteredGraveyardCardOnUnitForEffect(
ATCG_GameState* GameState,
const FTCGEffectChainEntry& ChainEntry,
const FTCGEffectStep& Step)
{
	if (!GameState)
	{
		return false;
	}

	FGuid TargetUnitId;
	if (Step.TargetMode == ETCGEffectTargetMode::SourceCard
		|| Step.TargetMode == ETCGEffectTargetMode::None)
	{
		TargetUnitId = ChainEntry.SourceCardInstanceId;
	}
	else if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
	{
		TargetUnitId = ChainEntry.TargetCardInstanceId;
	}
	else if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
	{
		TargetUnitId = ResolveSingleSelectedTargetForEffectStep(
			ChainEntry,
			Step);
	}

	const FTCGCardInstance* TargetUnit =
		GameState->FindCardInstance(TargetUnitId);
	if (!TargetUnit)
	{
		return false;
	}

	if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
	{
		const int32 SelectionStepIndex =
			ResolveSelectedTargetDeclarationStepIndex(ChainEntry, Step);
		const FTCGEffectStep* SelectionStep =
			ChainEntry.EffectRef.Steps.IsValidIndex(SelectionStepIndex)
				? &ChainEntry.EffectRef.Steps[SelectionStepIndex]
				: nullptr;
		if (!SelectionStep
			|| !GameState->IsCardEligibleForEffectTarget(
				*TargetUnit,
				SelectionStep->TargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId))
		{
			return false;
		}
	}

	FTCGEffectTargetFilter GraveyardFilter = Step.TargetFilter;
	GraveyardFilter.OwnerMode = ETCGEffectTargetMode::Controller;
	GraveyardFilter.RequiredLocation = ETCGCardLocation::Graveyard;
	GraveyardFilter.AllowedLocations.Reset();
	GraveyardFilter.bRequireTopCard = false;
	for (const FTCGCardInstance& CardToPlay : GameState->MatchCards)
	{
		if (!DoesCardMatchGenericEffectFilter(
				GameState,
				CardToPlay,
				GraveyardFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId)
			|| !CanPlayCardOnUnitForEffect(
				GameState,
				CardToPlay,
				*TargetUnit,
				ChainEntry.ControllerPlayerIndex,
				Step))
		{
			continue;
		}

		return GameState->PlayCardOnUnitByEffect(
			CardToPlay.CardInstanceId,
			TargetUnit->CardInstanceId,
			Step.bIgnorePlacementElementRestriction,
			Step.bIgnorePlacementCostRestriction);
	}

	return false;
}

static bool MoveFirstFilteredDeckCardToHandForEffect(
    ATCG_GameState* GameState,
    const FTCGEffectChainEntry& ChainEntry,
    const FTCGEffectStep& Step)
{
    if (!GameState)
    {
        return false;
    }

	const int32 ControllerPlayerIndex = ChainEntry.ControllerPlayerIndex;
	const int32 WantedOwnerPlayerIndex =
		Step.TargetFilter.OwnerMode == ETCGEffectTargetMode::Opponent
			? 1 - ControllerPlayerIndex
			: ControllerPlayerIndex;
	FTCGEffectTargetFilter DeckFilter = Step.TargetFilter;
	DeckFilter.RequiredLocation = ETCGCardLocation::Deck;
	DeckFilter.AllowedLocations.Reset();
	DeckFilter.bRequireTopCard = false;

	FTCGCardInstance* ChosenCard = nullptr;
	for (FTCGCardInstance& CandidateCard : GameState->MatchCards)
	{
		if (!DoesCardMatchGenericEffectFilter(
			GameState,
			CandidateCard,
			DeckFilter,
			ControllerPlayerIndex,
			ChainEntry.SourceCardInstanceId))
		{
			continue;
		}

		if (!ChosenCard || CandidateCard.LocationIndex > ChosenCard->LocationIndex)
		{
			ChosenCard = &CandidateCard;
		}
	}

    if (!ChosenCard)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("TCG Effect: MoveDeckCardToHand NoMatchingCard Player=%d NameContains=%s"),
            WantedOwnerPlayerIndex,
            *Step.TargetFilter.NameContains);

        return false;
    }

    const FName MovedCardDefinitionId = ChosenCard->CardDefinitionId;

	const FGuid ChosenCardInstanceId = ChosenCard->CardInstanceId;
	const bool bMoved = GameState->MoveCardToLocation(
		ChosenCardInstanceId,
		ETCGCardLocation::Hand,
		ETCGCardMoveReason::CardEffect);

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Effect: MoveDeckCardToHand Card=%s Moved=%s"),
		*MovedCardDefinitionId.ToString(),
		bMoved ? TEXT("true") : TEXT("false"));

	return bMoved;
}

bool ATCG_GameState::ResolveEffectStep(
	FTCGEffectChainEntry& ChainEntry,
	const FTCGEffectStep& Step,
	bool bPreviousStepSucceeded,
	int32 AuthoredStepIndex,
	bool bActivationPreparation)
{
	bool bStepSucceeded = false;
	const ETCGCardMoveReason StepMoveReason =
		Step.Timing == ETCGEffectStepTiming::ActivationCost
			? ETCGCardMoveReason::ActivationCost
			: ETCGCardMoveReason::CardEffect;
	switch (Step.StepType)
	{
	case ETCGEffectStepType::PlayHandCardOnUnit:
	{
		bStepSucceeded = PlayFirstFilteredHandCardOnFirstFilteredUnitForEffect(this, ChainEntry, Step);
		break;
	}
    case ETCGEffectStepType::MoveDeckCardToHand:
    {
        bStepSucceeded = MoveFirstFilteredDeckCardToHandForEffect(this, ChainEntry, Step);
        break;
    }

	case ETCGEffectStepType::DrawCards:
	{
		const int32 DrawCount = FMath::Max(0, Step.Value);
		const int32 DrawnCount = DrawCards(ChainEntry.ControllerPlayerIndex, DrawCount);
		bStepSucceeded = DrawnCount == DrawCount && DrawCount > 0;

		if (DrawnCount > 0)
		{
			ResolveOpponentDrawsByCardEffectResponses(
				this,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId);
		}

		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step DrawCards Player=%d Requested=%d Drawn=%d Success=%s"), ChainEntry.ControllerPlayerIndex, DrawCount, DrawnCount, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::DrawCardsForBothPlayers:
{
bStepSucceeded = DrawCardsForBothPlayersGeneric(this, Step, &ChainEntry);
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step DrawCardsForBothPlayers Requested=%d Success=%s"),
FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value),
bStepSucceeded ? TEXT("true") : TEXT("false"));
}
break;
}
	case ETCGEffectStepType::SpendAether:
	{
		const int32 Amount = FMath::Max(
			0,
			ResolveEffectStepNumericValue(
				this,
				ChainEntry,
				Step,
				ChainEntry.TargetCardInstanceId));
		if (Step.Timing == ETCGEffectStepTiming::ActivationRequirement)
		{
			// Requirements are pure affordability predicates. A separately authored
			// ActivationCost step performs the actual payment.
			bStepSucceeded = CanPlayerAffordAetherCost(
				ChainEntry.ControllerPlayerIndex,
				Amount);
		}
		else if (Step.Timing == ETCGEffectStepTiming::ActivationCost)
		{
			bStepSucceeded = Amount == 0
				|| SpendAether(ChainEntry.ControllerPlayerIndex, Amount);
		}
		else
		{
			bStepSucceeded = false;
		}
		break;
	}
	case ETCGEffectStepType::GainAether:
	{
		const int32 Amount = FMath::Max(
			0,
			ResolveEffectStepNumericValue(
				this,
				ChainEntry,
				Step,
				ChainEntry.TargetCardInstanceId));
		bStepSucceeded = Amount > 0
			&& GainAether(ChainEntry.ControllerPlayerIndex, Amount);
		break;
	}
	case ETCGEffectStepType::NegateAttack:
	{
		bStepSucceeded = NegateActiveBattleDeclaration(
			ChainEntry.TargetCardInstanceId,
			ActiveBattleDefenderCardInstanceId);
		break;
	}
	case ETCGEffectStepType::NegateActivation:
	{
		if (ChainEntry.RespondingToActivationId.IsValid())
		{
			NegatedEffectActivationIds.Add(ChainEntry.RespondingToActivationId);
			bStepSucceeded = true;
		}

		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step NegateActivation Response=%s TargetActivation=%s Success=%s"),
				*ChainEntry.ActivationId.ToString(),
				*ChainEntry.RespondingToActivationId.ToString(),
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::DiscardCards:
	{
		const FGuid DynamicTargetCardInstanceId = ResolveUnitTargetForEffect(this, ChainEntry, Step);
		const int32 DiscardCount = FMath::Max(
			0,
			ResolveEffectStepNumericValue(
				this,
				ChainEntry,
				Step,
				DynamicTargetCardInstanceId));
		const int32 DiscardingPlayerIndex = ResolveEffectStepPlayerIndex(
			this,
			ChainEntry,
			Step,
			DynamicTargetCardInstanceId);
		if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice)
		{
			const bool bChoiceStarted = BeginPendingDiscardChoice(
				DiscardingPlayerIndex,
				DiscardCount,
				ChainEntry,
				Step.TargetFilter,
				Step.RequiredFilteredSelectionCount,
				StepMoveReason);
			bool bAutoSubmittedChoice = false;
			if (bChoiceStarted && bAutoSubmitDebugDiscardChoice)
			{
				TArray<FGuid> ChoiceOptions;
				GetPendingDiscardChoiceOptions(ChoiceOptions);
				TArray<FGuid> DebugChosenCards;
				for (int32 Index = 0; Index < ChoiceOptions.Num() && DebugChosenCards.Num() < DiscardCount; ++Index) DebugChosenCards.Add(ChoiceOptions[Index]);
				bAutoSubmittedChoice = SubmitPendingDiscardChoice(DiscardingPlayerIndex, DebugChosenCards);
			}
			if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step DiscardCards Player=%d Requested=%d Mode=%s Pending=%s AutoSubmitted=%s"), DiscardingPlayerIndex, DiscardCount, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"));
			bStepSucceeded = bAutoSubmittedChoice;
			break;
		}
		const int32 DiscardedCount = DiscardCardsFromHand(
			DiscardingPlayerIndex,
			DiscardCount,
			StepMoveReason);
		bStepSucceeded = DiscardedCount == DiscardCount && DiscardCount > 0;
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step DiscardCards Player=%d Requested=%d Discarded=%d Mode=%s Success=%s"), DiscardingPlayerIndex, DiscardCount, DiscardedCount, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::DiscardRandomCards:
	{
		const int32 DiscardCount = FMath::Max(0, Step.Value);
		const FGuid DynamicTargetCardInstanceId = ResolveUnitTargetForEffect(this, ChainEntry, Step);
		const int32 TargetPlayerIndex = ResolveEffectStepPlayerIndex(
			this,
			ChainEntry,
			Step,
			DynamicTargetCardInstanceId);

		const int32 DiscardedCount = DiscardRandomCardsFromPlayerHandByEffect(
			this,
			TargetPlayerIndex,
			DiscardCount,
			StepMoveReason);

		bStepSucceeded = DiscardedCount == DiscardCount && DiscardCount > 0;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Step DiscardRandomCards Controller=%d TargetPlayer=%d Requested=%d Discarded=%d Success=%s"),
			ChainEntry.ControllerPlayerIndex,
			TargetPlayerIndex,
			DiscardCount,
			DiscardedCount,
			bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::ModifyAttack:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(this, ChainEntry, Step);
		const int32 AttackDelta = ResolveEffectStepNumericValue(
			this,
			ChainEntry,
			Step,
			TargetCardInstanceId);
		FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
		const FTCGCardInstance* TargetTopCard = TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
		if (TargetCard
			&& TargetCard->Location == ETCGCardLocation::Board
			&& TargetTopCard
			&& TargetTopCard->CardInstanceId == TargetCardInstanceId)
		{
			TargetCard->AttackModifier += AttackDelta;
			bStepSucceeded = true;
			if (AttackDelta != 0)
			{
				RegisterConcurrentEffectPresentationHold(
					TCGPresentationTiming::StatChangePulseDurationSeconds);
			}
		}
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step ModifyAttack TargetMode=%s ValueMode=%s Amount=%d Success=%s"), GetTCGEffectTargetModeDebugName(Step.TargetMode), GetTCGEffectValueModeDebugName(Step.ValueMode), AttackDelta, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::ModifyDefense:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(
			this,
			ChainEntry,
			Step);
		const int32 DefenseDelta = ResolveEffectStepNumericValue(
			this,
			ChainEntry,
			Step,
			TargetCardInstanceId);
		FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
		const FTCGCardInstance* TargetTopCard =
			TargetCard && TargetCard->StackId.IsValid()
				? FindTopCardInStack(TargetCard->StackId)
				: nullptr;
		if (TargetCard
			&& TargetCard->Location == ETCGCardLocation::Board
			&& TargetTopCard
			&& TargetTopCard->CardInstanceId == TargetCardInstanceId)
		{
			const int32 OldMaximum = GetEffectiveMaximumDefense(
				TargetCardInstanceId);
			const int32 SustainedDamage = FMath::Max(
				0,
				OldMaximum - TargetCard->CurrentDefense);
			TargetCard->DefenseModifier += DefenseDelta;
			const int32 NewMaximum = GetEffectiveMaximumDefense(
				TargetCardInstanceId);
			TargetCard->CurrentDefense = FMath::Clamp(
				NewMaximum - SustainedDamage,
				NewMaximum > 0 ? 1 : 0,
				NewMaximum);
			bStepSucceeded = true;
			if (DefenseDelta != 0)
			{
				RegisterConcurrentEffectPresentationHold(
					TCGPresentationTiming::StatChangePulseDurationSeconds);
			}
		}
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step ModifyDefense TargetMode=%s ValueMode=%s Amount=%d Success=%s"),
				GetTCGEffectTargetModeDebugName(Step.TargetMode),
				GetTCGEffectValueModeDebugName(Step.ValueMode),
				DefenseDelta,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::ApplyCurse:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(
			this,
			ChainEntry,
			Step);
		bStepSucceeded = ApplyCurseToCard(
			TargetCardInstanceId,
			ChainEntry.SourceCardInstanceId);
		break;
	}
	case ETCGEffectStepType::GrantDeathwatchStatBoost:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(
			this,
			ChainEntry,
			Step);
		const int32 DefenseAmount = Step.ValueOffset != 0
			? Step.ValueOffset
			: Step.Value;
		bStepSucceeded = GrantDeathwatchStatBoost(
			TargetCardInstanceId,
			Step.Value,
			DefenseAmount);
		break;
	}
	case ETCGEffectStepType::ModifyAttackUntilBattleEnd:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(this, ChainEntry, Step);
		const int32 AttackDelta = ResolveEffectStepNumericValue(
			this,
			ChainEntry,
			Step,
			TargetCardInstanceId);
		const FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
		const FTCGCardInstance* TargetTopCard = TargetCard && TargetCard->StackId.IsValid()
			? FindTopCardInStack(TargetCard->StackId)
			: nullptr;
		bStepSucceeded = TargetCard
			&& TargetCard->Location == ETCGCardLocation::Board
			&& TargetTopCard
			&& TargetTopCard->CardInstanceId == TargetCardInstanceId
			&& GrantBattlePhaseAttackToUnit(TargetCardInstanceId, AttackDelta);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step ModifyAttackUntilBattleEnd TargetMode=%s ValueMode=%s Amount=%d Success=%s"), GetTCGEffectTargetModeDebugName(Step.TargetMode), GetTCGEffectValueModeDebugName(Step.ValueMode), AttackDelta, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::ApplyBurn:
	case ETCGEffectStepType::DealDamage:
	case ETCGEffectStepType::HealDefense:
	case ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath:
	case ETCGEffectStepType::GrantCanAttackTurnPlayed:
	{
		TArray<FGuid> TargetCardInstanceIds;
		if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
		{
			if (const TArray<FGuid>* SelectedTargets =
				ResolveSelectedTargetCollectionForEffectStep(ChainEntry, Step))
			{
				TargetCardInstanceIds = *SelectedTargets;
			}
		}
		else
		{
			const FGuid ResolvedTargetId =
				ResolveUnitTargetForEffect(this, ChainEntry, Step);
			if (ResolvedTargetId.IsValid())
			{
				TargetCardInstanceIds.Add(ResolvedTargetId);
			}
		}

		int32 SucceededTargetCount = 0;
		for (const FGuid& TargetCardInstanceId : TargetCardInstanceIds)
		{
			const int32 Amount = FMath::Max(
				0,
				ResolveEffectStepNumericValue(
					this,
					ChainEntry,
					Step,
					TargetCardInstanceId));
			bool bTargetSucceeded = false;
			switch (Step.StepType)
			{
			case ETCGEffectStepType::ApplyBurn:
				bTargetSucceeded = ApplyBurnToCard(
					TargetCardInstanceId,
					Amount > 0 ? Amount : 2,
					Step.BurnDamagePerTick > 0
						? Step.BurnDamagePerTick
						: 1,
					ChainEntry.SourceCardInstanceId,
					ChainEntry.ControllerPlayerIndex);
				break;
			case ETCGEffectStepType::DealDamage:
				bTargetSucceeded = DealEffectDamageToCard(
					ChainEntry,
					TargetCardInstanceId,
					Amount);
				break;
			case ETCGEffectStepType::HealDefense:
				bTargetSucceeded = HealCardDefense(TargetCardInstanceId, Amount);
				break;
			case ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath:
				bTargetSucceeded = GrantBurnAdjacentAlliesOnDeath(
					TargetCardInstanceId,
					Amount);
				break;
			case ETCGEffectStepType::GrantCanAttackTurnPlayed:
			{
				FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
				const FTCGCardInstance* TargetTopCard =
					TargetCard && TargetCard->StackId.IsValid()
						? FindTopCardInStack(TargetCard->StackId)
						: nullptr;
				bTargetSucceeded = TargetCard
					&& TargetCard->Location == ETCGCardLocation::Board
					&& TargetTopCard
					&& TargetTopCard->CardInstanceId == TargetCardInstanceId;
				if (bTargetSucceeded)
				{
					TargetCard->bGrantedCanAttackTurnPlayed = true;
				}
				break;
			}
			default:
				break;
			}

			SucceededTargetCount += bTargetSucceeded ? 1 : 0;
		}

		bStepSucceeded = TargetCardInstanceIds.Num() > 0
			&& SucceededTargetCount == TargetCardInstanceIds.Num();
		if (bStepSucceeded
			&& Step.StepType == ETCGEffectStepType::GrantCanAttackTurnPlayed)
		{
			ForceNetUpdate();
		}
		break;
	}
	case ETCGEffectStepType::CanAttackTurnPlayed:
	case ETCGEffectStepType::Taunt:
	case ETCGEffectStepType::BurnDamagerWhenDamaged:
	case ETCGEffectStepType::CurseUnitDamagedByThis:
	case ETCGEffectStepType::BurnDealsTwoDamage:
	case ETCGEffectStepType::Resonate:
	case ETCGEffectStepType::DefensePerBurningUnit:
	case ETCGEffectStepType::CostReducedPerBurningEnemyUnit:
	{
		// These are continuously inspected rules markers. Should legacy/debug data
		// place one on a resolving chain, it succeeds without mutating match state.
		bStepSucceeded = true;
		break;
	}
	case ETCGEffectStepType::DestroyAllBurningUnits:
	{
		bStepSucceeded = DestroyAllBurningUnits(ChainEntry);
		break;
	}
	case ETCGEffectStepType::SelectTarget:
	{
		const bool bNeedsSameMaterialCount =
			Step.TargetFilter.bRequireSameMaterialCountAsFirstSelectedTarget;
		const bool bNeedsSameCost =
			Step.TargetFilter.bRequireSameCostAsFirstSelectedTarget;
		TSet<FGuid> SelectedIdsInCurrentBranch;
		TArray<FGuid> OrderedSelectedIdsInCurrentBranch;
		if (AuthoredStepIndex != INDEX_NONE)
		{
			int32 BranchStartStepIndex = 0;
			for (int32 StepIndex = AuthoredStepIndex - 1; StepIndex >= 0; --StepIndex)
			{
				if (ChainEntry.EffectRef.Steps[StepIndex].StepType
					== ETCGEffectStepType::AndAlso)
				{
					BranchStartStepIndex = StepIndex + 1;
					break;
				}
			}
			for (int32 StepIndex = BranchStartStepIndex;
				StepIndex < AuthoredStepIndex;
				++StepIndex)
			{
				if (const TArray<FGuid>* DeclaredIds =
					ChainEntry.DeclaredTargetsByStep.Find(StepIndex))
				{
					for (const FGuid& DeclaredId : *DeclaredIds)
					{
						if (DeclaredId.IsValid()
							&& !SelectedIdsInCurrentBranch.Contains(DeclaredId))
						{
							SelectedIdsInCurrentBranch.Add(DeclaredId);
							OrderedSelectedIdsInCurrentBranch.Add(DeclaredId);
						}
					}
				}
			}

			// A SelectTarget declaration may intentionally request more than one
			// card. When a player-choice suspension resumes the same authored step,
			// retain and exclude the cards already locked by this declaration.
			if (const TArray<FGuid>* CurrentDeclarationIds =
				ChainEntry.DeclaredTargetsByStep.Find(AuthoredStepIndex))
			{
				for (const FGuid& DeclaredId : *CurrentDeclarationIds)
				{
					if (DeclaredId.IsValid()
						&& !SelectedIdsInCurrentBranch.Contains(DeclaredId))
					{
						SelectedIdsInCurrentBranch.Add(DeclaredId);
						OrderedSelectedIdsInCurrentBranch.Add(DeclaredId);
					}
				}
			}
		}
		else
		{
			for (const FGuid& SelectedId : ChainEntry.SelectedTargetCardInstanceIds)
			{
				if (SelectedId.IsValid()
					&& !SelectedIdsInCurrentBranch.Contains(SelectedId))
				{
					SelectedIdsInCurrentBranch.Add(SelectedId);
					OrderedSelectedIdsInCurrentBranch.Add(SelectedId);
				}
			}
		}

		const FTCGCardInstance* FirstSelectedTarget = nullptr;
		int32 FirstSelectedMaterialCount = INDEX_NONE;

		if (bNeedsSameMaterialCount || bNeedsSameCost)
		{
			if (OrderedSelectedIdsInCurrentBranch.IsEmpty())
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG Effect: Step SelectTarget failed Reason=RelationalFilterNeedsFirstSelectedTarget"));
				bStepSucceeded = false;
				break;
			}

			FirstSelectedTarget =
				FindCardInstance(OrderedSelectedIdsInCurrentBranch[0]);
			if (!FirstSelectedTarget)
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG Effect: Step SelectTarget failed Reason=InvalidFirstSelectedTarget"));
				bStepSucceeded = false;
				break;
			}

			if (bNeedsSameMaterialCount)
			{
				if (FirstSelectedTarget->Location != ETCGCardLocation::Board
					|| !FirstSelectedTarget->StackId.IsValid())
				{
					UE_LOG(LogTemp, Warning,
						TEXT("TCG Effect: Step SelectTarget failed Reason=FirstSelectedTargetIsNotAUnit"));
					bStepSucceeded = false;
					break;
				}
				FirstSelectedMaterialCount = CountMaterialsUnderUnitForEffect(
					this,
					FirstSelectedTarget->CardInstanceId);
			}
		}

		TArray<FGuid> EligibleTargetIds;
		for (const FTCGCardInstance& Card : MatchCards)
		{
			if (SelectedIdsInCurrentBranch.Contains(Card.CardInstanceId)) continue;

			if (!IsCardEligibleForEffectTarget(
				Card,
				Step.TargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId))
			{
				continue;
			}

			if (bActivationPreparation
				&& AuthoredStepIndex != INDEX_NONE
				&& !UTCG_EffectResolver::CanPayActivationCostForTargetDeclaration(
					this,
					ChainEntry,
					AuthoredStepIndex,
					Card.CardInstanceId))
			{
				continue;
			}

			if (bNeedsSameMaterialCount
				&& CountMaterialsUnderUnitForEffect(this, Card.CardInstanceId) != FirstSelectedMaterialCount)
			{
				continue;
			}
			if (bNeedsSameCost && Card.Cost != FirstSelectedTarget->Cost)
			{
				continue;
			}

			// Target declarations offer only candidates that their bound downstream
			// consumer can actually use. This applies during activation preparation as
			// well as resolution, so formal target UI cannot choose a card that passes
			// the filter but has no legal Cost destination or cannot be attached.
			bool bCandidateCompatibleWithDownstreamConsumer = true;
			if (AuthoredStepIndex != INDEX_NONE)
			{
				int32 MostRecentSelectionStepIndex = AuthoredStepIndex;
				for (int32 ConsumerStepIndex = AuthoredStepIndex + 1;
					ConsumerStepIndex < ChainEntry.EffectRef.Steps.Num();
					++ConsumerStepIndex)
				{
					const FTCGEffectStep& ConsumerStep =
						ChainEntry.EffectRef.Steps[ConsumerStepIndex];
					if (ConsumerStep.StepType == ETCGEffectStepType::AndAlso)
					{
						break;
					}
					if (ConsumerStep.StepType == ETCGEffectStepType::SelectTarget)
					{
						MostRecentSelectionStepIndex = ConsumerStepIndex;
						continue;
					}
					if (ConsumerStep.StepType != ETCGEffectStepType::PlaySelectedTargetToZone
						&& ConsumerStep.StepType
							!= ETCGEffectStepType::PlaySelectedTargetToEmptyZone
						&& ConsumerStep.StepType
							!= ETCGEffectStepType::PlaySelectedTargetToSourceZone
						&& ConsumerStep.StepType
							!= ETCGEffectStepType::PlaySourceOnSelectedUnit
						&& ConsumerStep.StepType
							!= ETCGEffectStepType::AttachSelectedUnitToSourceMaterial)
					{
						continue;
					}

					const int32 ConsumedSelectionStepIndex =
						ConsumerStep.SelectedTargetStepIndex != INDEX_NONE
							? ConsumerStep.SelectedTargetStepIndex
							: MostRecentSelectionStepIndex;
					if (ConsumedSelectionStepIndex != AuthoredStepIndex)
					{
						continue;
					}

					if (ConsumerStep.StepType
						== ETCGEffectStepType::PlaySelectedTargetToSourceZone)
					{
						// The activation cost sends the source Unit away and vacates this
						// exact zone. Do not reject the target merely because that zone is
						// still occupied while activation targets are being declared.
						bCandidateCompatibleWithDownstreamConsumer =
							IsFieldZoneForPlayer(
								ChainEntry.SourceZoneIdAtActivation,
								ChainEntry.ControllerPlayerIndex);
					}
					else if (ConsumerStep.StepType
						== ETCGEffectStepType::PlaySelectedTargetToZone
						|| ConsumerStep.StepType
							== ETCGEffectStepType::PlaySelectedTargetToEmptyZone)
					{
						bCandidateCompatibleWithDownstreamConsumer = false;
						const bool bCanTransferCandidate =
							ConsumerStep.bTransferControlToEffectController;
						const bool bOwnershipCompatible =
							Card.OwnerPlayerIndex == ChainEntry.ControllerPlayerIndex
							|| bCanTransferCandidate;
						for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
						{
							if (!bOwnershipCompatible)
							{
								break;
							}
							const FName CandidateZoneId = GetFieldZoneId(
								ChainEntry.ControllerPlayerIndex,
								FieldIndex);
							FGuid ExistingStackId;
							const bool bOccupied = FindStackIdInZone(
								CandidateZoneId,
								ExistingStackId);
							if (!bOccupied)
							{
								bCandidateCompatibleWithDownstreamConsumer = true;
								break;
							}
							if (ConsumerStep.StepType
									!= ETCGEffectStepType::PlaySelectedTargetToZone
								|| !ConsumerStep.bAllowOccupiedPlayZones)
							{
								continue;
							}

							const FTCGCardInstance* CurrentActiveCard =
								FindTopCardInStack(ExistingStackId);
							const bool bLegalOverlay = CurrentActiveCard
								&& CurrentActiveCard->OwnerPlayerIndex
									== ChainEntry.ControllerPlayerIndex
								&& Card.Location != ETCGCardLocation::Board
								&& Card.Element == CurrentActiveCard->Element
								&& Card.Cost > CurrentActiveCard->Cost;
							if (bLegalOverlay)
							{
								bCandidateCompatibleWithDownstreamConsumer = true;
								break;
							}
						}
					}
					else if (ConsumerStep.StepType
						== ETCGEffectStepType::PlaySourceOnSelectedUnit)
					{
						const FTCGCardInstance* SourceCard =
							FindCardInstance(ChainEntry.SourceCardInstanceId);
						bCandidateCompatibleWithDownstreamConsumer =
							SourceCard
							&& CanPlayCardOnUnitForEffect(
								this,
								*SourceCard,
								Card,
								ChainEntry.ControllerPlayerIndex,
								ConsumerStep);
					}
					else
					{
						bCandidateCompatibleWithDownstreamConsumer =
							CanAttachSelectedUnitToSourceAsEssence(
								this,
								ChainEntry,
								ConsumerStep,
								Card);
					}

					if (!bCandidateCompatibleWithDownstreamConsumer)
					{
						break;
					}
				}
			}
			if (!bCandidateCompatibleWithDownstreamConsumer)
			{
				continue;
			}

			EligibleTargetIds.Add(Card.CardInstanceId);
		}

		const int32 RequiredTargetCount = FMath::Max(
			1,
			Step.Value <= 0 ? 1 : Step.Value);
		const int32 CurrentDeclarationCount = AuthoredStepIndex != INDEX_NONE
			? ChainEntry.DeclaredTargetsByStep.FindOrAdd(AuthoredStepIndex).Num()
			: 0;
		const int32 RemainingTargetCount = FMath::Max(
			0,
			RequiredTargetCount - CurrentDeclarationCount);

		if (RemainingTargetCount == 0)
		{
			bStepSucceeded = true;
		}
		else if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice
			&& !bAutoResolveEffectTargetsForPrototype
			&& EligibleTargetIds.Num() >= RemainingTargetCount
			&& (Step.bCanDecline
				|| EligibleTargetIds.Num() > RemainingTargetCount))
		{
			PendingEffectTargetChoice.Reset();
			PendingEffectTargetChoice.bIsPending = true;
			// Most effect targets are mandatory after activation. An authored
			// bCanDecline target remains cancellable without cancelling the chain.
			PendingEffectTargetChoice.bCanCancel = Step.bCanDecline;
			PendingEffectTargetChoice.PlayerIndex = ChainEntry.ControllerPlayerIndex;
			PendingEffectTargetChoice.SourceCardInstanceId = ChainEntry.SourceCardInstanceId;
			PendingEffectTargetChoice.EligibleCardInstanceIds = EligibleTargetIds;
			PendingEffectTargetChoice.RequiredCount = RemainingTargetCount;
			for (const TPair<int32, TArray<FGuid>>& DeclaredTargetEntry :
				ChainEntry.DeclaredTargetsByStep)
			{
				for (const FGuid& DeclaredTargetId : DeclaredTargetEntry.Value)
				{
					PendingEffectTargetChoice.PreviouslySelectedCardInstanceIds.AddUnique(
						DeclaredTargetId);
				}
			}
			PendingEffectTargetChoice.TargetFilter = Step.TargetFilter;
			PendingEffectTargetChoice.RequiredSameMaterialCount =
				bNeedsSameMaterialCount ? FirstSelectedMaterialCount : INDEX_NONE;
			bStepSucceeded = false;
		}
		else if (EligibleTargetIds.Num() >= RemainingTargetCount)
		{
			for (int32 TargetIndex = 0;
				TargetIndex < RemainingTargetCount;
				++TargetIndex)
			{
				const FGuid& SelectedTargetId = EligibleTargetIds[TargetIndex];
				ChainEntry.SecondaryTargetCardInstanceId = SelectedTargetId;
				ChainEntry.SelectedTargetCardInstanceIds.Add(SelectedTargetId);
				if (AuthoredStepIndex != INDEX_NONE)
				{
					ChainEntry.DeclaredTargetsByStep.FindOrAdd(AuthoredStepIndex).Add(
						SelectedTargetId);
					ChainEntry.DeclaredTargetMaterialCountsByStep.FindOrAdd(
						AuthoredStepIndex).Add(
						GetCardsUnderneathCount(SelectedTargetId));
				}
			}
			bStepSucceeded = true;
		}
		else
		{
			// A target can disappear between activation and resolution. Never leave
			// an empty picker behind; this link simply fizzles and the chain continues.
			PendingEffectTargetChoice.Reset();
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step SelectTarget fizzled Source=%s Reason=NoLegalTargetsAtResolution"),
				*ChainEntry.SourceCardDefinitionId.ToString());
		}

		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step SelectTarget OwnerMode=%s Location=%d SameMaterialsAsFirst=%s SelectedCount=%d Success=%s"),
				GetTCGEffectTargetModeDebugName(Step.TargetFilter.OwnerMode),
				static_cast<int32>(Step.TargetFilter.RequiredLocation),
				bNeedsSameMaterialCount ? TEXT("true") : TEXT("false"),
				ChainEntry.SelectedTargetCardInstanceIds.Num(),
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}

		break;
	}
	case ETCGEffectStepType::MoveBottomOverlayToGraveyard:
{
const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(this, ChainEntry, Step);

if (StepMoveReason != ETCGCardMoveReason::ActivationCost
	&& TryHandMaterialLossReplacementForCardEffect(this, TargetCardInstanceId))
{
bStepSucceeded = true;
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step MoveBottomOverlayToGraveyard TargetMode=%s Prevented=true Success=true"),
GetTCGEffectTargetModeDebugName(Step.TargetMode));
}
break;
}

bStepSucceeded = MoveBottomOverlayToGraveyard(TargetCardInstanceId, StepMoveReason);
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step MoveBottomOverlayToGraveyard TargetMode=%s Success=%s"),
GetTCGEffectTargetModeDebugName(Step.TargetMode),
bStepSucceeded ? TEXT("true") : TEXT("false"));
}
break;
}
	case ETCGEffectStepType::PlayHandCardToEmptyZone:
	{
		bStepSucceeded = PlayFirstFilteredHandCardToEmptyZoneForEffect(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::PlayCardToEmptyZone:
	{
		bStepSucceeded = PlayTargetCardToFirstEmptyZoneForEffect(this, ChainEntry, Step);
		break;
	}

	case ETCGEffectStepType::PlaySourceToEmptyZone:
	case ETCGEffectStepType::PlaySourceToZone:
	{
		const bool bAllowOccupiedZones =
			Step.StepType == ETCGEffectStepType::PlaySourceToZone
			&& Step.bAllowOccupiedPlayZones;
		const FTCGCardInstance* ExactSourceCard =
			FindCardInstance(ChainEntry.SourceCardInstanceId);
		if (!ExactSourceCard
			|| (ChainEntry.SourceLocationAtActivation != ETCGCardLocation::None
				&& ExactSourceCard->Location != ChainEntry.SourceLocationAtActivation))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step PlaySourceToZone fizzled Source=%s Reason=SourceMovedSinceActivation"),
				*ChainEntry.SourceCardDefinitionId.ToString());
			break;
		}
		if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice)
		{
			const bool bChoiceStarted = BeginPendingPlayToEmptyZoneChoice(
				ChainEntry.ControllerPlayerIndex,
				ChainEntry,
				bAllowOccupiedZones);
			bool bAutoSubmittedChoice = false;
			FName DebugChosenZoneId = NAME_None;
			if (bChoiceStarted && bAutoSubmitDebugPlayToEmptyZoneChoice)
			{
				TArray<FName> ChoiceOptions;
				GetPendingPlayToEmptyZoneChoiceOptions(ChoiceOptions);
				if (ChoiceOptions.Num() > 0)
				{
					DebugChosenZoneId = ChoiceOptions[0];
					bAutoSubmittedChoice = SubmitPendingPlayToEmptyZoneChoice(ChainEntry.ControllerPlayerIndex, DebugChosenZoneId);
				}
			}
			if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step PlaySourceToZone Player=%d AllowOccupied=%s Mode=%s Pending=%s AutoSubmitted=%s Zone=%s"), ChainEntry.ControllerPlayerIndex, bAllowOccupiedZones ? TEXT("true") : TEXT("false"), GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"), DebugChosenZoneId.IsNone() ? TEXT("None") : *DebugChosenZoneId.ToString());
			bStepSucceeded = bAutoSubmittedChoice;
			break;
		}
		bStepSucceeded = PlaySourceCardToFirstEmptyZone(
			ChainEntry.SourceCardInstanceId);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step PlaySourceToZone AllowOccupied=%s Success=%s"), bAllowOccupiedZones ? TEXT("true") : TEXT("false"), bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::PlaySourceFromGraveyardToEmptyZonePayAether:
	{
		const FTCGCardInstance* ExactSourceCard =
			FindCardInstance(ChainEntry.SourceCardInstanceId);
		if (!ExactSourceCard
			|| ExactSourceCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
			|| ExactSourceCard->Location != ETCGCardLocation::Graveyard
			|| (ChainEntry.SourceLocationAtActivation != ETCGCardLocation::None
				&& ExactSourceCard->Location != ChainEntry.SourceLocationAtActivation))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step PlaySourceFromGraveyardToEmptyZonePayAether fizzled Source=%s Reason=ExactSourceNotInGraveyard"),
				*ChainEntry.SourceCardDefinitionId.ToString());
			break;
		}

		const bool bChoiceStarted = BeginPendingPlayToEmptyZoneChoice(
			ChainEntry.ControllerPlayerIndex,
			ChainEntry,
			Step.bAllowOccupiedPlayZones,
			ChainEntry.SourceCardInstanceId,
			false,
			true);
		bool bAutoSubmittedChoice = false;
		FName DebugChosenZoneId = NAME_None;
		if (bChoiceStarted && bAutoSubmitDebugPlayToEmptyZoneChoice)
		{
			TArray<FName> ChoiceOptions;
			GetPendingPlayToEmptyZoneChoiceOptions(ChoiceOptions);
			if (!ChoiceOptions.IsEmpty())
			{
				DebugChosenZoneId = ChoiceOptions[0];
				bAutoSubmittedChoice = SubmitPendingPlayToEmptyZoneChoice(
					ChainEntry.ControllerPlayerIndex,
					DebugChosenZoneId);
			}
		}
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step PlaySourceFromGraveyardToEmptyZonePayAether Player=%d Pending=%s AutoSubmitted=%s Zone=%s"),
				ChainEntry.ControllerPlayerIndex,
				bChoiceStarted ? TEXT("true") : TEXT("false"),
				bAutoSubmittedChoice ? TEXT("true") : TEXT("false"),
				DebugChosenZoneId.IsNone() ? TEXT("None") : *DebugChosenZoneId.ToString());
		}
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::PlaySelectedTargetToZone:
	case ETCGEffectStepType::PlaySelectedTargetToEmptyZone:
	{
		const bool bAllowOccupiedZones =
			Step.StepType == ETCGEffectStepType::PlaySelectedTargetToZone
			&& Step.bAllowOccupiedPlayZones;
		const FGuid CardToPlayId =
			ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
		const FTCGCardInstance* CardToPlay = FindCardInstance(CardToPlayId);
		const FTCGEffectTargetFilter* SelectionFilter = nullptr;
		if (AuthoredStepIndex != INDEX_NONE)
		{
			int32 SelectionStepIndex = Step.SelectedTargetStepIndex;
			if (SelectionStepIndex == INDEX_NONE)
			{
				for (int32 CandidateStepIndex = AuthoredStepIndex - 1;
					CandidateStepIndex >= 0;
					--CandidateStepIndex)
				{
					const FTCGEffectStep& CandidateStep =
						ChainEntry.EffectRef.Steps[CandidateStepIndex];
					if (CandidateStep.StepType == ETCGEffectStepType::AndAlso)
					{
						break;
					}
					if (CandidateStep.StepType == ETCGEffectStepType::SelectTarget)
					{
						SelectionStepIndex = CandidateStepIndex;
						break;
					}
				}
			}
			if (ChainEntry.EffectRef.Steps.IsValidIndex(SelectionStepIndex))
			{
				SelectionFilter =
					&ChainEntry.EffectRef.Steps[SelectionStepIndex].TargetFilter;
			}
		}
		if (!CardToPlay
			|| !IsCardEligibleForEffectTarget(
				*CardToPlay,
				SelectionFilter ? *SelectionFilter : Step.TargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId))
		{
			break;
		}

		if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice)
		{
			const bool bChoiceStarted = BeginPendingPlayToEmptyZoneChoice(
				ChainEntry.ControllerPlayerIndex,
				ChainEntry,
				bAllowOccupiedZones,
				CardToPlayId,
				false,
				false,
				Step.bTransferControlToEffectController);
			bool bAutoSubmittedChoice = false;
			if (bChoiceStarted && bAutoSubmitDebugPlayToEmptyZoneChoice)
			{
				TArray<FName> ChoiceOptions;
				GetPendingPlayToEmptyZoneChoiceOptions(ChoiceOptions);
				if (ChoiceOptions.Num() > 0)
				{
					bAutoSubmittedChoice = SubmitPendingPlayToEmptyZoneChoice(
						ChainEntry.ControllerPlayerIndex,
						ChoiceOptions[0]);
				}
			}
			bStepSucceeded = bAutoSubmittedChoice;
			break;
		}

		for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount && !bStepSucceeded; ++FieldIndex)
		{
			const FName ZoneId = GetFieldZoneId(ChainEntry.ControllerPlayerIndex, FieldIndex);
			FGuid ExistingStackId;
			if (!FindStackIdInZone(ZoneId, ExistingStackId))
			{
				bStepSucceeded = PlaySourceCardToEmptyZone(CardToPlayId, ZoneId);
			}
		}
		break;
	}
	case ETCGEffectStepType::PlaySourceToTriggerTargetZone:
	{
		const FTCGCardInstance* SourceCard =
			FindCardInstance(ChainEntry.SourceCardInstanceId);
		FGuid ExistingStackId;
		bStepSucceeded = SourceCard
			&& (ChainEntry.SourceLocationAtActivation == ETCGCardLocation::None
				|| SourceCard->Location == ChainEntry.SourceLocationAtActivation)
			&& IsFieldZoneForPlayer(
				ChainEntry.TargetZoneIdAtActivation,
				ChainEntry.ControllerPlayerIndex)
			&& !FindStackIdInZone(
				ChainEntry.TargetZoneIdAtActivation,
				ExistingStackId)
			&& PlaySourceCardToEmptyZone(
				ChainEntry.SourceCardInstanceId,
				ChainEntry.TargetZoneIdAtActivation);
		break;
	}
	case ETCGEffectStepType::PlaySourceOnSelectedUnit:
	{
		const FGuid TargetUnitId =
			ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
		const FTCGCardInstance* SourceCard =
			FindCardInstance(ChainEntry.SourceCardInstanceId);
		const FTCGCardInstance* TargetUnit = FindCardInstance(TargetUnitId);
		if (SourceCard
			&& TargetUnit
			&& CanPlayCardOnUnitForEffect(
				this,
				*SourceCard,
				*TargetUnit,
				ChainEntry.ControllerPlayerIndex,
				Step))
		{
			bStepSucceeded = PlayCardOnUnitByEffect(
				SourceCard->CardInstanceId,
				TargetUnit->CardInstanceId,
				Step.bIgnorePlacementElementRestriction,
				Step.bIgnorePlacementCostRestriction);
		}
		break;
	}
	case ETCGEffectStepType::PlaySelectedTargetToSourceZone:
	{
		const FGuid CardToPlayId =
			ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
		const FTCGCardInstance* CardToPlay = FindCardInstance(CardToPlayId);
		const FTCGEffectTargetFilter* SelectionFilter = nullptr;
		if (AuthoredStepIndex != INDEX_NONE)
		{
			int32 SelectionStepIndex = Step.SelectedTargetStepIndex;
			if (SelectionStepIndex == INDEX_NONE)
			{
				for (int32 CandidateStepIndex = AuthoredStepIndex - 1;
					CandidateStepIndex >= 0;
					--CandidateStepIndex)
				{
					const FTCGEffectStep& CandidateStep =
						ChainEntry.EffectRef.Steps[CandidateStepIndex];
					if (CandidateStep.StepType == ETCGEffectStepType::AndAlso)
					{
						break;
					}
					if (CandidateStep.StepType == ETCGEffectStepType::SelectTarget)
					{
						SelectionStepIndex = CandidateStepIndex;
						break;
					}
				}
			}
			if (ChainEntry.EffectRef.Steps.IsValidIndex(SelectionStepIndex))
			{
				SelectionFilter =
					&ChainEntry.EffectRef.Steps[SelectionStepIndex].TargetFilter;
			}
		}

		FGuid ExistingStackId;
		if (!CardToPlay
			|| !IsCardEligibleForEffectTarget(
				*CardToPlay,
				SelectionFilter ? *SelectionFilter : Step.TargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId)
			|| !IsFieldZoneForPlayer(
				ChainEntry.SourceZoneIdAtActivation,
				ChainEntry.ControllerPlayerIndex)
			|| FindStackIdInZone(ChainEntry.SourceZoneIdAtActivation, ExistingStackId))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step PlaySelectedTargetToSourceZone fizzled Source=%s Reason=TargetMovedOrSourceZoneUnavailable"),
				*ChainEntry.SourceCardDefinitionId.ToString());
			break;
		}

		bStepSucceeded = PlaySourceCardToEmptyZone(
			CardToPlayId,
			ChainEntry.SourceZoneIdAtActivation);
		break;
	}
	case ETCGEffectStepType::MoveSelectedTargetToHandOrPlayToEmptyZone:
	{
		const FGuid SelectedCardId =
			ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
		const FTCGCardInstance* SelectedCard = FindCardInstance(SelectedCardId);
		if (!SelectedCard
			|| SelectedCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
			|| (SelectedCard->Location != ETCGCardLocation::Graveyard
				&& SelectedCard->Location != ETCGCardLocation::Banish))
		{
			break;
		}

		const bool bChoiceStarted = BeginPendingPlayToEmptyZoneChoice(
			ChainEntry.ControllerPlayerIndex,
			ChainEntry,
			false,
			SelectedCardId,
			true);
		bool bAutoSubmittedChoice = false;
		if (bChoiceStarted && bAutoSubmitDebugPlayToEmptyZoneChoice)
		{
			// Debug automation prefers the hand destination because it is always legal
			// and does not depend on a particular board layout.
			bAutoSubmittedChoice = SubmitPendingPlayToEmptyZoneChoice(
				ChainEntry.ControllerPlayerIndex,
				NAME_None);
		}
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::PlaySelectedCardOnSelectedUnit:
	{
		bStepSucceeded = PlaySelectedCardOnSelectedUnitGeneric(
			this,
			ChainEntry,
			Step);
		break;
	}
	case ETCGEffectStepType::PlayGraveyardCardOnUnit:
	{
		bStepSucceeded = PlayFirstFilteredGraveyardCardOnUnitForEffect(this, ChainEntry, Step);
		break;
	}

	case ETCGEffectStepType::PlayGraveyardCardToZonePayAether:
	case ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether:
	case ETCGEffectStepType::PlayGraveyardCardToEmptyZone:
	case ETCGEffectStepType::PlayGraveyardCardToZone:
	{
		// Only the new paid variant restores legal same-element, higher-Cost
		// overlay destinations. The serialized legacy variants remain empty-only.
		const bool bAllowOccupiedZones =
			Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZonePayAether
			|| Step.bAllowOccupiedPlayZones;
		const bool bPayAetherCost =
			Step.StepType == ETCGEffectStepType::PlayGraveyardCardToEmptyZonePayAether
			|| Step.StepType == ETCGEffectStepType::PlayGraveyardCardToZonePayAether;
		const int32 ActingPlayerIndex =
			!bPayAetherCost && Step.TargetMode == ETCGEffectTargetMode::Opponent
				? 1 - ChainEntry.ControllerPlayerIndex
				: ChainEntry.ControllerPlayerIndex;
		FTCGEffectTargetFilter ActingPlayerFilter = Step.TargetFilter;
		ActingPlayerFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		const bool bChoiceStarted = BeginPendingPlayGraveyardCardToEmptyZoneChoice(
			ActingPlayerIndex,
			ActingPlayerFilter,
			ChainEntry,
			Step.bCanDecline,
			bAllowOccupiedZones,
			bPayAetherCost);
		bool bAutoSubmittedChoice = false;
		FGuid DebugChosenCardId;
		FName DebugChosenZoneId = NAME_None;
		if (bChoiceStarted && bAutoSubmitDebugPlayGraveyardCardToEmptyZoneChoice)
		{
			TArray<FGuid> CardOptions;
			TArray<FName> ZoneOptions;
			GetPendingPlayGraveyardCardToEmptyZoneCardOptions(CardOptions);
			GetPendingPlayGraveyardCardToEmptyZoneZoneOptions(ZoneOptions);
			if (CardOptions.Num() > 0 && ZoneOptions.Num() > 0)
			{
				DebugChosenCardId = CardOptions[0];
				DebugChosenZoneId = ZoneOptions[0];
				bAutoSubmittedChoice = SubmitPendingPlayGraveyardCardToEmptyZoneChoice(ActingPlayerIndex, DebugChosenCardId, DebugChosenZoneId);
			}
		}
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step PlayGraveyardCardToZone Player=%d AllowOccupied=%s Pending=%s AutoSubmitted=%s Zone=%s"), ActingPlayerIndex, bAllowOccupiedZones ? TEXT("true") : TEXT("false"), bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"), DebugChosenZoneId.IsNone() ? TEXT("None") : *DebugChosenZoneId.ToString());
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::MoveGraveyardCardToHand:
	{
		const FGuid SelectedCardId = Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
			? ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step)
			: FGuid();
		if (SelectedCardId.IsValid())
		{
			TArray<FGuid> LegalOptions;
			GetFilteredGraveyardCards(
				this,
				ChainEntry.ControllerPlayerIndex,
				Step.TargetFilter,
				ChainEntry,
				LegalOptions);
			bStepSucceeded = LegalOptions.Contains(SelectedCardId)
				&& MoveCardToLocation(
					SelectedCardId,
					ETCGCardLocation::Hand,
					ETCGCardMoveReason::CardEffect);
		}
		else
		{
			bStepSucceeded = MoveFirstFilteredGraveyardCardToHand(
				this,
				ChainEntry.ControllerPlayerIndex,
				Step.TargetFilter,
				ChainEntry);
		}
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveGraveyardCardToHand Player=%d Mode=%s Success=%s"), ChainEntry.ControllerPlayerIndex, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::MoveGraveyardCardToTopDeck:
	{
		bStepSucceeded = MoveFirstFilteredGraveyardCardToTopDeck(this, ChainEntry.ControllerPlayerIndex, Step.TargetFilter, ChainEntry);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveGraveyardCardToTopDeck Player=%d Mode=%s Success=%s"), ChainEntry.ControllerPlayerIndex, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::MoveGraveyardCardsToTopDeck:
	{
		const int32 MoveCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		const bool bChoiceStarted = BeginPendingGraveyardToDeckChoice(
			ChainEntry.ControllerPlayerIndex,
			MoveCount,
			Step.TargetFilter,
			ETCGDeckPlacementDestination::Top,
			ChainEntry);

		bool bSubmittedChoice = false;
		if (bChoiceStarted
			&& (Step.SelectionMode == ETCGEffectSelectionMode::Automatic
				|| bAutoSubmitDebugGraveyardToDeckChoice))
		{
			TArray<FGuid> ChoiceOptions;
			GetPendingGraveyardToDeckChoiceOptions(ChoiceOptions);

			TArray<FGuid> ChosenCards;
			for (int32 Index = 0; Index < ChoiceOptions.Num() && ChosenCards.Num() < MoveCount; ++Index)
			{
				ChosenCards.Add(ChoiceOptions[Index]);
			}

			bSubmittedChoice = SubmitPendingGraveyardToDeckChoice(
				ChainEntry.ControllerPlayerIndex,
				ChosenCards);
		}

		bStepSucceeded = bSubmittedChoice;
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step MoveGraveyardCardsToTopDeck Player=%d Requested=%d Mode=%s Pending=%s Submitted=%s"),
				ChainEntry.ControllerPlayerIndex,
				MoveCount,
				GetTCGEffectSelectionModeDebugName(Step.SelectionMode),
				bChoiceStarted ? TEXT("true") : TEXT("false"),
				bSubmittedChoice ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::MoveGraveyardCardsToHandAndTopDeck:
	{
		const bool bChoiceStarted = BeginPendingGraveyardCardsToHandAndTopDeckChoice(ChainEntry.ControllerPlayerIndex, Step.TargetFilter, ChainEntry);
		bool bAutoSubmittedChoice = false;
		if (bChoiceStarted && bAutoSubmitDebugDestroyedRecoveryChoice)
		{
			TArray<FGuid> ChoiceOptions;
			GetPendingGraveyardCardsToHandAndTopDeckOptions(ChoiceOptions);
			if (ChoiceOptions.Num() >= 2)
			{
				bAutoSubmittedChoice = SubmitPendingGraveyardCardsToHandAndTopDeckChoice(ChainEntry.ControllerPlayerIndex, ChoiceOptions[0], ChoiceOptions[1]);
			}
		}
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveGraveyardCardsToHandAndTopDeck Player=%d Pending=%s AutoSubmitted=%s"), ChainEntry.ControllerPlayerIndex, bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"));
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::RemoveMaterialFromTargetUnit:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(this, ChainEntry, Step);
		const FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
		const int32 ChoosingPlayerIndex =
			Step.ChoicePlayer == ETCGEffectChoicePlayer::TargetOwner && TargetCard
				? TargetCard->OwnerPlayerIndex
				: ChainEntry.ControllerPlayerIndex;
		const bool bChoiceStarted = BeginPendingRemoveMaterialChoice(
			ChoosingPlayerIndex,
			TargetCardInstanceId,
			ChainEntry,
			StepMoveReason);
		bool bAutoSubmittedChoice = false;
		if (bChoiceStarted && bAutoSubmitDebugDestroyedRecoveryChoice)
		{
			TArray<FGuid> ChoiceOptions;
			GetPendingRemoveMaterialChoiceOptions(ChoiceOptions);
			if (ChoiceOptions.Num() > 0)
			{
				bAutoSubmittedChoice = SubmitPendingRemoveMaterialChoice(ChoosingPlayerIndex, ChoiceOptions[0]);
			}
		}
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step RemoveMaterialFromTargetUnit Player=%d Pending=%s AutoSubmitted=%s"), ChainEntry.ControllerPlayerIndex, bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"));
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
case ETCGEffectStepType::BanishSource:
{
bStepSucceeded = BanishSourceGeneric(this, ChainEntry, StepMoveReason);
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step BanishSource Player=%d Success=%s"),
ChainEntry.ControllerPlayerIndex,
bStepSucceeded ? TEXT("true") : TEXT("false"));
}
break;
}
	case ETCGEffectStepType::BanishSourceAndSelectedTargets:
	{
		const FTCGCardInstance* SourceCard = FindCardInstance(ChainEntry.SourceCardInstanceId);
		const int32 RequestedOtherCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		const FTCGEffectTargetFilter* SelectionFilter = nullptr;
		const int32 SelectionStepIndex =
			ResolveSelectedTargetDeclarationStepIndex(ChainEntry, Step);
		if (ChainEntry.EffectRef.Steps.IsValidIndex(SelectionStepIndex))
		{
			SelectionFilter =
				&ChainEntry.EffectRef.Steps[SelectionStepIndex].TargetFilter;
		}
		TArray<FGuid> OtherCardIds;
		TSet<FGuid> UniqueIds;
		const TArray<FGuid>* TargetIds =
			ResolveSelectedTargetCollectionForEffectStep(ChainEntry, Step);
		if (!TargetIds)
		{
			break;
		}
		for (int32 SelectedIndex = TargetIds->Num() - 1;
			SelectedIndex >= 0 && OtherCardIds.Num() < RequestedOtherCount;
			--SelectedIndex)
		{
			const FGuid& SelectedId = (*TargetIds)[SelectedIndex];
			const FTCGCardInstance* SelectedCard = FindCardInstance(SelectedId);
			if (!SelectedId.IsValid()
				|| SelectedId == ChainEntry.SourceCardInstanceId
				|| UniqueIds.Contains(SelectedId)
				|| !SelectedCard
				|| SelectedCard->OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
				|| SelectedCard->Location != ETCGCardLocation::Graveyard
				|| (SelectionFilter
					&& !IsCardEligibleForEffectTarget(
						*SelectedCard,
						*SelectionFilter,
						ChainEntry.ControllerPlayerIndex,
						ChainEntry.SourceCardInstanceId)))
			{
				continue;
			}
			UniqueIds.Add(SelectedId);
			OtherCardIds.Insert(SelectedId, 0);
		}

		if (SourceCard
			&& SourceCard->OwnerPlayerIndex == ChainEntry.ControllerPlayerIndex
			&& SourceCard->Location == ETCGCardLocation::Graveyard
			&& (OtherCardIds.Num() == RequestedOtherCount
				|| (Step.Timing != ETCGEffectStepTiming::ActivationCost
					&& Step.bAllowPartialSuccess
					&& OtherCardIds.Num() > 0)))
		{
			TArray<FGuid> CardsToBanish;
			CardsToBanish.Reserve(1 + OtherCardIds.Num());
			CardsToBanish.Add(ChainEntry.SourceCardInstanceId);
			CardsToBanish.Append(OtherCardIds);
			bStepSucceeded = MoveCardsToLocationSimultaneously(
				CardsToBanish,
				ETCGCardLocation::Banish,
				StepMoveReason);
		}
		break;
	}
	case ETCGEffectStepType::DiscardSource:
	{
		int32 RequiredAetherSpend = 0;
		if (bActivationPreparation
			&& Step.Timing == ETCGEffectStepTiming::ActivationCost)
		{
			for (const FTCGEffectStep& AuthoredStep : ChainEntry.EffectRef.Steps)
			{
				if (AuthoredStep.StepType != ETCGEffectStepType::SpendAether
					|| AuthoredStep.Timing
						!= ETCGEffectStepTiming::ActivationRequirement)
				{
					continue;
				}

				RequiredAetherSpend += FMath::Max(
					0,
					ResolveEffectStepNumericValue(
						this,
						ChainEntry,
						AuthoredStep,
						ChainEntry.TargetCardInstanceId));
			}
		}

		const bool bPaidAether = RequiredAetherSpend <= 0
			|| SpendAether(
				ChainEntry.ControllerPlayerIndex,
				RequiredAetherSpend);
		bStepSucceeded = bPaidAether
			&& DiscardSourceGeneric(this, ChainEntry, StepMoveReason);
		if (bPaidAether && !bStepSucceeded && RequiredAetherSpend > 0)
		{
			GainAether(
				ChainEntry.ControllerPlayerIndex,
				RequiredAetherSpend);
		}
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step DiscardSource Player=%d Aether=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				RequiredAetherSpend,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::DetachMaterials:
	{
		bStepSucceeded = DetachMaterialsGeneric(this, ChainEntry, Step, StepMoveReason);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step DetachMaterials Player=%d TargetMode=%s Value=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				GetTCGEffectTargetModeDebugName(Step.TargetMode),
				Step.Value,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::DetachFilteredMaterials:
	{
		bStepSucceeded = DetachFilteredMaterialsGeneric(this, ChainEntry, Step, StepMoveReason);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step DetachFilteredMaterials Player=%d TargetMode=%s Value=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				GetTCGEffectTargetModeDebugName(Step.TargetMode),
				Step.Value,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::StealMaterials:
	{
		bStepSucceeded = StealMaterialsGeneric(this, ChainEntry, Step);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step StealMaterials Player=%d FromMode=%s Value=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				GetTCGEffectTargetModeDebugName(Step.TargetMode),
				Step.Value,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::AttackDetachTwoStealOneMaterial:
	{
		bStepSucceeded = AttackDetachTwoStealOneMaterial(this, ChainEntry);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step AttackDetachTwoStealOneMaterial Player=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::ReturnUnitToBottomDeck:
	{
		bStepSucceeded = ReturnUnitToBottomDeckGeneric(this, ChainEntry, Step);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step ReturnUnitToBottomDeck Player=%d TargetMode=%s Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				GetTCGEffectTargetModeDebugName(Step.TargetMode),
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::AttackMillTwoWaterBounceBattlingUnit:
	{
		// Legacy alias. Keep old data assets working, but route the pieces through generic bricks.
		FTCGEffectStep LegacyDetachStep;
		LegacyDetachStep.StepType = ETCGEffectStepType::DetachMaterials;
		LegacyDetachStep.TargetMode = ETCGEffectTargetMode::SourceCard;
		LegacyDetachStep.Value = 1;

		const bool bDetachedMaterial = DetachMaterialsGeneric(
			this,
			ChainEntry,
			LegacyDetachStep,
			StepMoveReason);
		bool bMilledTwo = false;
		bool bBothWater = false;
		bool bReturnedBattleTarget = false;

		if (bDetachedMaterial)
		{
			const FTCGCardInstance* SourceCard = FindCardInstance(ChainEntry.SourceCardInstanceId);
			const FTCGCardInstance* BattleTarget = FindCardInstance(ChainEntry.TargetCardInstanceId);

			if (SourceCard
				&& SourceCard->Location == ETCGCardLocation::Board
				&& BattleTarget
				&& BattleTarget->Location == ETCGCardLocation::Board)
			{
				TArray<FTCGCardInstance> DeckCards;
				GetCardsInDeck(SourceCard->OwnerPlayerIndex, DeckCards);

				if (DeckCards.Num() >= 2)
				{
					bBothWater =
						DeckCards[0].Element == ETCGCardElement::Water
						&& DeckCards[1].Element == ETCGCardElement::Water;

					bMilledTwo = SendTopDeckCardsToGraveyard(SourceCard->OwnerPlayerIndex, 2) == 2;

					if (bMilledTwo && bBothWater)
					{
						FTCGEffectStep LegacyReturnStep;
						LegacyReturnStep.StepType = ETCGEffectStepType::ReturnUnitToBottomDeck;
						LegacyReturnStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;

						bReturnedBattleTarget = ReturnUnitToBottomDeckGeneric(this, ChainEntry, LegacyReturnStep);
					}
				}
				else
				{
					UE_LOG(LogTemp, Warning,
						TEXT("TCG Effect: Attack mill bounce failed Player=%d Reason=DeckTooSmall Cards=%d"),
						SourceCard->OwnerPlayerIndex,
						DeckCards.Num());
				}
			}
		}

		bStepSucceeded = bMilledTwo;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Attack mill bounce legacy alias Detached=%s MilledTwo=%s BothWater=%s ReturnedTarget=%s"),
			bDetachedMaterial ? TEXT("true") : TEXT("false"),
			bMilledTwo ? TEXT("true") : TEXT("false"),
			bBothWater ? TEXT("true") : TEXT("false"),
			bReturnedBattleTarget ? TEXT("true") : TEXT("false"));

		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step AttackMillTwoWaterBounceBattlingUnit LegacyAlias Player=%d Success=%s"), ChainEntry.ControllerPlayerIndex, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::DiscardSourceDetachUpToTwoMaterialsFromTarget:
	{
		// Legacy alias. Keep old data assets working, but resolve through generic steps.
		const bool bDiscardedSource = DiscardSourceGeneric(this, ChainEntry, StepMoveReason);

		if (bDiscardedSource)
		{
			FTCGEffectStep LegacyDetachStep;
			LegacyDetachStep.StepType = ETCGEffectStepType::DetachMaterials;
			LegacyDetachStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
			LegacyDetachStep.Value = 2;
			LegacyDetachStep.bAllowPartialSuccess = true;

			bStepSucceeded = DetachMaterialsGeneric(
				this,
				ChainEntry,
				LegacyDetachStep,
				StepMoveReason);
		}
		else
		{
			bStepSucceeded = false;
		}

		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step DiscardSourceDetachUpToTwoMaterialsFromTarget LegacyAlias Player=%d Discarded=%s Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				bDiscardedSource ? TEXT("true") : TEXT("false"),
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::CheckMaterialCount:
	{
		const FGuid TargetCardInstanceId =
			Step.TargetMode == ETCGEffectTargetMode::TriggerTarget
			? ChainEntry.TargetCardInstanceId
			: ChainEntry.SourceCardInstanceId;

		const FTCGCardInstance* TargetCard = FindCardInstance(TargetCardInstanceId);
		const int32 ExpectedMaterialCount = FMath::Max(0, Step.Value);
		const int32 ActualMaterialCount = TargetCard ? GetCardsUnderneathCount(TargetCardInstanceId) : INDEX_NONE;

		bStepSucceeded = TargetCard
			&& TargetCard->Location == ETCGCardLocation::Board
			&& ActualMaterialCount == ExpectedMaterialCount;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: CheckMaterialCount Target=%s TargetMode=%s Expected=%d Actual=%d Success=%s"),
			TargetCard ? *TargetCard->CardDefinitionId.ToString() : TEXT("None"),
			GetTCGEffectTargetModeDebugName(Step.TargetMode),
			ExpectedMaterialCount,
			ActualMaterialCount,
			bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::DestroyUnit:
	{
		const FGuid TargetCardInstanceId = ResolveUnitTargetForEffect(
			this,
			ChainEntry,
			Step);
		bStepSucceeded = DestroyTargetUnitByCardEffect(this, ChainEntry, Step);
		if (bStepSucceeded && Step.bRequireActualDestruction)
		{
			const FTCGCardInstance* TargetAfterAttempt =
				FindCardInstance(TargetCardInstanceId);
			bStepSucceeded = TargetAfterAttempt
				&& TargetAfterAttempt->Location == ETCGCardLocation::Graveyard;
		}
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step DestroyUnit Player=%d TargetMode=%s Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				GetTCGEffectTargetModeDebugName(Step.TargetMode),
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount:
	{
		bStepSucceeded = DestroyUnitsWithMatchingMaterialCountGeneric(this, ChainEntry, Step);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step DestroyUnitsWithMatchingMaterialCount Player=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::DestroyTargetUnitByCardEffect:
	{
		// Legacy alias. Keep old data assets working, but prefer generic DestroyUnit.
		bStepSucceeded = DestroyTargetUnitByCardEffect(this, ChainEntry, Step);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step DestroyTargetUnitByCardEffect LegacyAlias Player=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials:
	{
		bStepSucceeded = DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials(this, ChainEntry);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials Player=%d Success=%s"), ChainEntry.ControllerPlayerIndex, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::DiscardSourcePreventMaterialLossByCardEffect:
{
bStepSucceeded = DiscardSourcePreventMaterialLossByCardEffect(this, ChainEntry);
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step DiscardSourcePreventMaterialLossByCardEffect Player=%d Success=%s"),
ChainEntry.ControllerPlayerIndex,
bStepSucceeded ? TEXT("true") : TEXT("false"));
}
break;
}
case ETCGEffectStepType::BanishSourceReturnTwoGraveyardCardsToBottomDeckBothDraw:
	{
		// Legacy alias. Keep old data assets working, but resolve through generic steps.
		const bool bBanishedSource = BanishSourceGeneric(this, ChainEntry, StepMoveReason);
		bool bReturnedCards = false;
		bool bBothDrew = false;

		if (bBanishedSource)
		{
			const int32 MoveCount = 2;
			const bool bChoiceStarted = BeginPendingGraveyardToDeckChoice(
				ChainEntry.ControllerPlayerIndex,
				MoveCount,
				Step.TargetFilter,
				ETCGDeckPlacementDestination::Bottom,
				ChainEntry);
			bool bAutoSubmittedChoice = false;

			if (bChoiceStarted && bAutoSubmitDebugGraveyardToDeckChoice)
			{
				TArray<FGuid> ChoiceOptions;
				GetPendingGraveyardToDeckChoiceOptions(ChoiceOptions);

				TArray<FGuid> DebugChosenCards;
				for (int32 Index = 0; Index < ChoiceOptions.Num() && DebugChosenCards.Num() < MoveCount; ++Index)
				{
					DebugChosenCards.Add(ChoiceOptions[Index]);
				}

				bAutoSubmittedChoice = SubmitPendingGraveyardToDeckChoice(ChainEntry.ControllerPlayerIndex, DebugChosenCards);
			}

			bReturnedCards = bAutoSubmittedChoice;

			if (bReturnedCards)
			{
				FTCGEffectStep DrawBothStep;
				DrawBothStep.StepType = ETCGEffectStepType::DrawCardsForBothPlayers;
				DrawBothStep.Value = 1;

				bBothDrew = DrawCardsForBothPlayersGeneric(this, DrawBothStep, &ChainEntry);
			}
		}

		bStepSucceeded = bBanishedSource && bReturnedCards && bBothDrew;

		UE_LOG(LogTemp, Warning,
			TEXT("TCG Effect: Graveyard recycle both draw legacy alias Banished=%s Returned=%s BothDrew=%s Success=%s"),
			bBanishedSource ? TEXT("true") : TEXT("false"),
			bReturnedCards ? TEXT("true") : TEXT("false"),
			bBothDrew ? TEXT("true") : TEXT("false"),
			bStepSucceeded ? TEXT("true") : TEXT("false"));

		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step BanishSourceReturnTwoGraveyardCardsToBottomDeckBothDraw LegacyAlias Player=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::SwapTwoOpponentUnitsZones:
{
// Legacy alias. Keep old data assets working, but prefer generic SwapUnitZones.
bStepSucceeded = ResolveSwapUnitZonesStep(this, ChainEntry, bAutoSubmitDebugSwapOpponentUnitZonesChoice);
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step SwapTwoOpponentUnitsZones LegacyAlias Player=%d Success=%s"),
ChainEntry.ControllerPlayerIndex,
bStepSucceeded ? TEXT("true") : TEXT("false"));
}
break;
}
case ETCGEffectStepType::SwapUnitZones:
{
bStepSucceeded = ResolveSwapUnitZonesStep(this, ChainEntry, bAutoSubmitDebugSwapOpponentUnitZonesChoice);
if (bLogEffectResolution)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Step SwapUnitZones Player=%d Success=%s"),
ChainEntry.ControllerPlayerIndex,
bStepSucceeded ? TEXT("true") : TEXT("false"));
}
break;
}
case ETCGEffectStepType::AttachSourceToWaterUnitMaterial:
	case ETCGEffectStepType::AttachSourceToUnitMaterial:
	{
		bStepSucceeded = AttachSourceToFirstFilteredUnitMaterialForEffect(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::AttachGraveyardCardToSourceMaterial:
	{
		FGuid SourceUnitId;
		if (Step.TargetMode == ETCGEffectTargetMode::TriggerTarget)
		{
			SourceUnitId = ChainEntry.TargetCardInstanceId;
		}
		else if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
		{
			SourceUnitId = ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
		}
		else
		{
			SourceUnitId = ChainEntry.SourceCardInstanceId;
			if (const FTCGCardInstance* PrintedSource = FindCardInstance(SourceUnitId))
			{
				if (PrintedSource->Location == ETCGCardLocation::Board && PrintedSource->StackId.IsValid())
				{
					if (const FTCGCardInstance* ActiveUnit = FindTopCardInStack(PrintedSource->StackId))
					{
						SourceUnitId = ActiveUnit->CardInstanceId;
					}
				}
			}
		}
		bStepSucceeded = AttachGraveyardCardToSourceMaterial(ChainEntry.ControllerPlayerIndex, SourceUnitId, Step.TargetFilter);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step AttachGraveyardCardToSourceMaterial Player=%d Mode=%s Success=%s"), ChainEntry.ControllerPlayerIndex, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::SendTopDeckCardToGraveyard:
	{
		const int32 TargetPlayerIndex = Step.TargetMode == ETCGEffectTargetMode::Opponent
			? 1 - ChainEntry.ControllerPlayerIndex
			: ChainEntry.ControllerPlayerIndex;
		bStepSucceeded = SendTopDeckCardToGraveyard(TargetPlayerIndex);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step SendTopDeckCardToGraveyard Player=%d Success=%s"), TargetPlayerIndex, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::CheckSourceMaterialCountAtTrigger:
	{
		bStepSucceeded = ChainEntry.SourceMaterialCountAtTrigger >= FMath::Max(0, Step.Value);
		break;
	}
	case ETCGEffectStepType::ReturnUnitToTopDeck:
	{
		bStepSucceeded = ReturnUnitToTopDeckGeneric(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::SendUnitToGraveyard:
	{
		bStepSucceeded = SendUnitToGraveyardGeneric(
			this,
			ChainEntry,
			Step,
			StepMoveReason);
		break;
	}
	case ETCGEffectStepType::AttachSelectedGraveyardCardToSourceMaterial:
	{
		FGuid ActiveSourceUnitId = ChainEntry.SourceCardInstanceId;
		if (const FTCGCardInstance* PrintedSource = FindCardInstance(ChainEntry.SourceCardInstanceId))
		{
			if (PrintedSource->Location == ETCGCardLocation::Board && PrintedSource->StackId.IsValid())
			{
				if (const FTCGCardInstance* ActiveUnit = FindTopCardInStack(PrintedSource->StackId))
				{
					// Inherited On Play text belongs to an Essence card, but "this Unit"
					// is the stack's active top card. Attach beneath that active Unit.
					ActiveSourceUnitId = ActiveUnit->CardInstanceId;
				}
			}
		}
		bStepSucceeded = AttachSelectedGraveyardCardsToUnitMaterialForEffect(
			this,
			ChainEntry,
			Step,
			ActiveSourceUnitId,
			Step.Value <= 0 ? 1 : Step.Value,
			nullptr,
			nullptr);
		break;
	}
	case ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial:
	{
		const FTCGEffectStep* UnitTargetDeclaration =
			ChainEntry.EffectRef.Steps.IsValidIndex(Step.SelectedTargetStepIndex)
				? &ChainEntry.EffectRef.Steps[Step.SelectedTargetStepIndex]
				: nullptr;
		const FTCGEffectStep* GraveyardTargetDeclaration =
			ChainEntry.EffectRef.Steps.IsValidIndex(
				Step.SecondarySelectedTargetStepIndex)
				? &ChainEntry.EffectRef.Steps[
					Step.SecondarySelectedTargetStepIndex]
				: nullptr;
		const TArray<FGuid>* GraveyardTargetIds =
			ChainEntry.DeclaredTargetsByStep.Find(
				Step.SecondarySelectedTargetStepIndex);
		const FGuid TargetUnitId =
			ResolveSingleSelectedTargetForEffectStep(ChainEntry, Step);
		const FTCGCardInstance* TargetUnit = FindCardInstance(TargetUnitId);
		const bool bTargetUnitStillLegal =
			UnitTargetDeclaration
			&& UnitTargetDeclaration->StepType == ETCGEffectStepType::SelectTarget
			&& TargetUnit
			&& IsCardEligibleForEffectTarget(
				*TargetUnit,
				UnitTargetDeclaration->TargetFilter,
				ChainEntry.ControllerPlayerIndex,
				ChainEntry.SourceCardInstanceId);

		bStepSucceeded = bTargetUnitStillLegal
			&& GraveyardTargetDeclaration
			&& GraveyardTargetDeclaration->StepType
				== ETCGEffectStepType::SelectTarget
			&& GraveyardTargetIds
			&& AttachSelectedGraveyardCardsToUnitMaterialForEffect(
				this,
				ChainEntry,
				Step,
				TargetUnitId,
				Step.Value <= 0 ? 1 : Step.Value,
				GraveyardTargetIds,
				&GraveyardTargetDeclaration->TargetFilter);
		break;
	}
	case ETCGEffectStepType::AttachTopDeckCardToSourceMaterial:
	{
		FTCGCardInstance* SourceCard = FindCardInstance(
			ResolveSourceUnitContextForEffect(this, ChainEntry));
		FTCGCardInstance* TopDeckCard = nullptr;
		if (SourceCard
			&& SourceCard->OwnerPlayerIndex == ChainEntry.ControllerPlayerIndex
			&& SourceCard->Location == ETCGCardLocation::Board
			&& SourceCard->StackId.IsValid())
		{
			const FTCGCardInstance* SourceTopCard = FindTopCardInStack(SourceCard->StackId);
			if (SourceTopCard && SourceTopCard->CardInstanceId == SourceCard->CardInstanceId)
			{
				for (FTCGCardInstance& Candidate : MatchCards)
				{
					if (Candidate.OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
						|| Candidate.Location != ETCGCardLocation::Deck)
					{
						continue;
					}
					if (!TopDeckCard || Candidate.LocationIndex > TopDeckCard->LocationIndex)
					{
						TopDeckCard = &Candidate;
					}
				}
			}
		}

		if (SourceCard && TopDeckCard)
		{
			const FTCGCardInstance BeforeSnapshot = *TopDeckCard;
			TopDeckCard->BurnStacks.Reset();
			TopDeckCard->BurnTickSerial = 0;
			TopDeckCard->LastBurnTickDamage = 0;
			TopDeckCard->BurnRemainingTurns = 0;
			TopDeckCard->BurnDamagePerTick = 0;
			TopDeckCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
			TopDeckCard->Location = ETCGCardLocation::Board;
			TopDeckCard->LocationIndex = INDEX_NONE;
			TopDeckCard->ZoneId = SourceCard->ZoneId;
			TopDeckCard->StackId = SourceCard->StackId;
			TopDeckCard->StackIndex = SourceCard->StackIndex;
			SourceCard->StackIndex++;
			NotifyCardMovementPresentation(
				BeforeSnapshot,
				*TopDeckCard,
				ETCGCardMoveReason::CardEffect,
				ETCGCardTravelStyle::Attach);
			bStepSucceeded = true;
		}

		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step AttachTopDeckCardToSourceMaterial Player=%d Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::SendTopDeckCardsToGraveyard:
	{
		const int32 SendCount = Step.ValueMode == ETCGEffectValueMode::Fixed
			? FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value)
			: FMath::Max(0, ResolveEffectStepNumericValue(
				this,
				ChainEntry,
				Step,
				ChainEntry.TargetCardInstanceId));
		const int32 TargetPlayerIndex = Step.TargetMode == ETCGEffectTargetMode::Opponent
			? 1 - ChainEntry.ControllerPlayerIndex
			: ChainEntry.ControllerPlayerIndex;
		const int32 SentCount = SendCount > 0
			? SendTopDeckCardsToGraveyard(TargetPlayerIndex, SendCount)
			: 0;
		bStepSucceeded = SendCount > 0 && SentCount == SendCount;
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step SendTopDeckCardsToGraveyard Player=%d ValueMode=%s Requested=%d Sent=%d Success=%s"), TargetPlayerIndex, GetTCGEffectValueModeDebugName(Step.ValueMode), SendCount, SentCount, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::SendTopDeckCardsToGraveyardForBothPlayers:
	{
		const int32 SendCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		bStepSucceeded = SendTopDeckCardsToGraveyardForBothPlayers(SendCount);
		break;
	}
	case ETCGEffectStepType::PreventBattleDestruction:
	{
		bStepSucceeded = IsAttackDeclarationInProgress() && bPreviousStepSucceeded;
		if (bStepSucceeded
			&& bActiveBattleReplacementAttempt
			&& ActiveBattleReplacementCardInstanceId == ChainEntry.SourceCardInstanceId)
		{
			bActiveBattleReplacementPrevented = true;
		}
		break;
	}
	case ETCGEffectStepType::PreventRetaliation:
	{
		bStepSucceeded = bPreviousStepSucceeded
			&& ChainEntry.Trigger == ETCGEffectTrigger::OnAttack
			&& PreventRetaliationForActiveBattleDeclaration(
				ChainEntry.SourceCardInstanceId,
				ChainEntry.TargetCardInstanceId);
		break;
	}
	case ETCGEffectStepType::RevealTopDeckCardChooseTopOrBottom:
	{
		bStepSucceeded = RevealTopDeckCardChooseTopOrBottomGeneric(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEnd:
	{
		bStepSucceeded = DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEndGeneric(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::DetachAllMaterials:
	{
		bStepSucceeded = DetachAllMaterialsGeneric(this, ChainEntry, Step, StepMoveReason);
		break;
	}
	case ETCGEffectStepType::MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement:
	{
		const int32 MillCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		TArray<FGuid> MilledCardInstanceIds;
		const int32 MilledCount = SendTopDeckCardsToGraveyard(
			ChainEntry.ControllerPlayerIndex,
			MillCount,
			&MilledCardInstanceIds);

		bool bAllCardsMatchElement = MilledCount == MillCount;
		if (bAllCardsMatchElement && Step.TargetFilter.bRequireElement)
		{
			for (const FGuid& MilledCardInstanceId : MilledCardInstanceIds)
			{
				const FTCGCardInstance* MilledCard = FindCardInstance(MilledCardInstanceId);
				if (!MilledCard || MilledCard->Element != Step.TargetFilter.RequiredElement)
				{
					bAllCardsMatchElement = false;
					break;
				}
			}
		}
		if (bAllCardsMatchElement && Step.TargetFilter.bRequireCardKind)
		{
			for (const FGuid& MilledCardInstanceId : MilledCardInstanceIds)
			{
				const FTCGCardInstance* MilledCard = FindCardInstance(MilledCardInstanceId);
				if (!MilledCard
					|| !UTCG_CardQueryService::DoesCardMatchKindFilter(
						this,
						*MilledCard,
						Step.TargetFilter))
				{
					bAllCardsMatchElement = false;
					break;
				}
			}
		}

		bool bReturnedBattleTarget = false;
		if (bAllCardsMatchElement)
		{
			FTCGEffectStep ReturnStep;
			ReturnStep.StepType = ETCGEffectStepType::ReturnUnitToHand;
			ReturnStep.TargetMode = ETCGEffectTargetMode::TriggerTarget;
			bReturnedBattleTarget = ReturnUnitToHandGeneric(this, ChainEntry, ReturnStep);
		}

		bStepSucceeded = MilledCount == MillCount;
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement Player=%d Requested=%d Milled=%d AllMatch=%s ReturnedTarget=%s Success=%s"),
				ChainEntry.ControllerPlayerIndex,
				MillCount,
				MilledCount,
				bAllCardsMatchElement ? TEXT("true") : TEXT("false"),
				bReturnedBattleTarget ? TEXT("true") : TEXT("false"),
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::RevealTopDeckCardsAddElementToHand:
	{
		const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 2 : Step.Value);
		if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice)
		{
			const bool bChoiceStarted = BeginPendingRevealDeckChoice(ChainEntry.ControllerPlayerIndex, RevealCount, Step.TargetFilter, ChainEntry);
			bool bAutoSubmittedChoice = false;
			if (bChoiceStarted)
			{
				TArray<FGuid> ChoiceOptions;
				GetPendingRevealDeckChoiceOptions(ChoiceOptions);
				if (ChoiceOptions.Num() > 0) bAutoSubmittedChoice = SubmitPendingRevealDeckChoice(ChainEntry.ControllerPlayerIndex, ChoiceOptions[0]);
			}
			if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step RevealTopDeckCardsAddElementToHand Player=%d Reveal=%d Mode=%s Pending=%s AutoSubmitted=%s"), ChainEntry.ControllerPlayerIndex, RevealCount, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"));
			bStepSucceeded = bAutoSubmittedChoice;
			break;
		}
		bStepSucceeded = RevealTopDeckCardsAddElementToHand(ChainEntry.ControllerPlayerIndex, RevealCount, Step.TargetFilter);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step RevealTopDeckCardsAddElementToHand Player=%d Reveal=%d Success=%s"), ChainEntry.ControllerPlayerIndex, RevealCount, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::MoveGraveyardCardToBottomDeck:
	{
		const int32 MoveCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		if (Step.TargetMode == ETCGEffectTargetMode::SourceCard)
		{
			const FTCGCardInstance* SourceCard = FindCardInstance(
				ChainEntry.SourceCardInstanceId);
			bStepSucceeded = MoveCount == 1
				&& SourceCard
				&& SourceCard->Location == ETCGCardLocation::Graveyard
				&& MoveCardToBottomOfDeck(ChainEntry.SourceCardInstanceId);
			break;
		}
		if (Step.TargetMode == ETCGEffectTargetMode::SelectedTarget)
		{
			bStepSucceeded = MoveSelectedGraveyardTargetsToBottomDeckForEffect(
				this,
				ChainEntry,
				Step,
				MoveCount,
				false,
				Step.bAllowPartialSuccess);
			break;
		}
		if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice)
		{
			const bool bChoiceStarted = BeginPendingGraveyardToDeckChoice(
				ChainEntry.ControllerPlayerIndex,
				MoveCount,
				Step.TargetFilter,
				ETCGDeckPlacementDestination::Bottom,
				ChainEntry,
				Step.bAllowPartialSuccess);
			bool bAutoSubmittedChoice = false;
			if (bChoiceStarted && bAutoSubmitDebugGraveyardToDeckChoice)
			{
				TArray<FGuid> ChoiceOptions;
				GetPendingGraveyardToDeckChoiceOptions(ChoiceOptions);
				TArray<FGuid> DebugChosenCards;
				for (int32 Index = 0; Index < ChoiceOptions.Num() && DebugChosenCards.Num() < MoveCount; ++Index) DebugChosenCards.Add(ChoiceOptions[Index]);
				bAutoSubmittedChoice = SubmitPendingGraveyardToDeckChoice(ChainEntry.ControllerPlayerIndex, DebugChosenCards);
			}
			if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveGraveyardCardToBottomDeck Player=%d Requested=%d Mode=%s Pending=%s AutoSubmitted=%s"), ChainEntry.ControllerPlayerIndex, MoveCount, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"));
			bStepSucceeded = bAutoSubmittedChoice;
			break;
		}
		bStepSucceeded = MoveFirstFilteredGraveyardCardToBottomDeck(
			this,
			ChainEntry.ControllerPlayerIndex,
			Step.TargetFilter,
			ChainEntry);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveGraveyardCardToBottomDeck Player=%d Success=%s"), ChainEntry.ControllerPlayerIndex, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::MoveHandCardToTopDeck:
	{
		const int32 MoveCount = FMath::Max(1, Step.Value <= 0 ? 1 : Step.Value);
		if (Step.SelectionMode == ETCGEffectSelectionMode::PlayerChoice)
		{
			const bool bChoiceStarted = BeginPendingHandToTopDeckChoice(
				ChainEntry.ControllerPlayerIndex,
				MoveCount,
				ChainEntry,
				Step.TargetFilter);
			bool bAutoSubmittedChoice = false;
			if (bChoiceStarted && bAutoSubmitDebugHandToTopDeckChoice)
			{
				TArray<FGuid> ChoiceOptions;
				GetPendingHandToTopDeckChoiceOptions(ChoiceOptions);
				TArray<FGuid> DebugChosenCards;
				for (int32 Index = 0; Index < ChoiceOptions.Num() && DebugChosenCards.Num() < MoveCount; ++Index) DebugChosenCards.Add(ChoiceOptions[Index]);
				bAutoSubmittedChoice = SubmitPendingHandToTopDeckChoice(ChainEntry.ControllerPlayerIndex, DebugChosenCards);
			}
			if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveHandCardToTopDeck Player=%d Requested=%d Mode=%s Pending=%s AutoSubmitted=%s"), ChainEntry.ControllerPlayerIndex, MoveCount, GetTCGEffectSelectionModeDebugName(Step.SelectionMode), bChoiceStarted ? TEXT("true") : TEXT("false"), bAutoSubmittedChoice ? TEXT("true") : TEXT("false"));
			bStepSucceeded = bAutoSubmittedChoice;
			break;
		}
		bStepSucceeded = MoveFirstFilteredHandCardToTopDeck(
			this,
			ChainEntry.ControllerPlayerIndex,
			Step.TargetFilter,
			ChainEntry);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step MoveHandCardToTopDeck Player=%d Success=%s"), ChainEntry.ControllerPlayerIndex, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::BoostAllOwnUnitsThisRound:
	{
		bStepSucceeded = GrantTemporaryAttackToUnits(ChainEntry.ControllerPlayerIndex, Step.TargetFilter, Step.Value);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step BoostAllOwnUnitsThisRound Player=%d Amount=%d Success=%s"), ChainEntry.ControllerPlayerIndex, Step.Value, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	case ETCGEffectStepType::RevealTopDeckCardsAddOneRestBottom:
	{
		const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
		const bool bChoiceStartedOrResolved = BeginPendingRevealDeckChoice(
			ChainEntry.ControllerPlayerIndex,
			RevealCount,
			Step.TargetFilter,
			ChainEntry,
			false,
			ETCGCardLocation::Deck,
			true,
			true);
		if (!bChoiceStartedOrResolved)
		{
			bStepSucceeded = false;
			break;
		}

		// No eligible Cost 0 Fire card is a successful, fully resolved branch:
		// BeginPendingRevealDeckChoice already placed all three on the bottom.
		if (!HasPendingRevealDeckChoice())
		{
			bStepSucceeded = true;
			break;
		}

		bool bAutoSubmittedChoice = false;
		if (Step.SelectionMode == ETCGEffectSelectionMode::Automatic)
		{
			TArray<FGuid> ChoiceOptions;
			GetPendingRevealDeckChoiceOptions(ChoiceOptions);
			if (ChoiceOptions.Num() > 0)
			{
				bAutoSubmittedChoice = SubmitPendingRevealDeckChoice(
					ChainEntry.ControllerPlayerIndex,
					ChoiceOptions[0]);
			}
		}
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestBottom:
	{
		const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
		const bool bChoiceStarted = BeginPendingRevealDeckChoice(
			ChainEntry.ControllerPlayerIndex,
			RevealCount,
			Step.TargetFilter,
			ChainEntry,
			true);
		bool bAutoSubmittedChoice = false;
		if (bChoiceStarted && Step.SelectionMode == ETCGEffectSelectionMode::Automatic)
		{
			TArray<FGuid> ChoiceOptions;
			GetPendingRevealDeckChoiceOptions(ChoiceOptions);
			if (ChoiceOptions.Num() > 0)
			{
				bAutoSubmittedChoice = SubmitPendingRevealDeckChoice(
					ChainEntry.ControllerPlayerIndex,
					ChoiceOptions[0]);
			}
		}
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::RevealTopDeckCardsPlayOneRestToGraveyard:
	{
		const int32 RevealCount = FMath::Max(1, Step.Value <= 0 ? 3 : Step.Value);
		const bool bChoiceStarted = BeginPendingRevealDeckChoice(
			ChainEntry.ControllerPlayerIndex,
			RevealCount,
			Step.TargetFilter,
			ChainEntry,
			true,
			ETCGCardLocation::Graveyard);
		if (!bChoiceStarted)
		{
			// The revealed group remains in the deck. A missing/stale playable Cost 0
			// candidate is a normal resolution fizzle, never a mill-all fallback.
			bStepSucceeded = false;
			break;
		}

		bool bAutoSubmittedChoice = false;
		if (Step.SelectionMode == ETCGEffectSelectionMode::Automatic)
		{
			TArray<FGuid> ChoiceOptions;
			GetPendingRevealDeckChoiceOptions(ChoiceOptions);
			if (ChoiceOptions.Num() > 0)
			{
				bAutoSubmittedChoice = SubmitPendingRevealDeckChoice(
					ChainEntry.ControllerPlayerIndex,
					ChoiceOptions[0]);
			}
		}
		bStepSucceeded = bAutoSubmittedChoice;
		break;
	}
	case ETCGEffectStepType::MoveSelectedTargetsToBottomDeck:
	{
		bStepSucceeded = MoveSelectedGraveyardTargetsToBottomDeckForEffect(
			this,
			ChainEntry,
			Step,
			Step.Value,
			true,
			Step.bAllowPartialSuccess);
		if (bLogEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Effect: Step MoveSelectedTargetsToBottomDeck Requested=%d Success=%s"),
				Step.Value,
				bStepSucceeded ? TEXT("true") : TEXT("false"));
		}
		break;
	}
	case ETCGEffectStepType::MoveSelectedTargetsToHand:
	{
		bStepSucceeded = MoveSelectedTargetsToHandForEffect(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::MoveSelectedTargetsToGraveyard:
	{
		bStepSucceeded = MoveSelectedTargetsToGraveyardForEffect(
			this,
			ChainEntry,
			Step,
			StepMoveReason);
		break;
	}
	case ETCGEffectStepType::AttachSelectedUnitToSourceMaterial:
	{
		bStepSucceeded = AttachSelectedUnitToSourceAsEssence(this, ChainEntry, Step);
		break;
	}
	case ETCGEffectStepType::CheckControllerControlsNoUnits:
	{
		bStepSucceeded = !DoesPlayerHaveAnyCardOnBoard(ChainEntry.ControllerPlayerIndex);
		break;
	}
	case ETCGEffectStepType::MoveSourceToHand:
	{
		const FTCGCardInstance* SourceCard = FindCardInstance(ChainEntry.SourceCardInstanceId);
		bStepSucceeded = SourceCard
			&& SourceCard->Location == ETCGCardLocation::Graveyard
			&& MoveCardToLocation(
				ChainEntry.SourceCardInstanceId,
				ETCGCardLocation::Hand,
				ETCGCardMoveReason::CardEffect);
		break;
	}
	case ETCGEffectStepType::ModifyAttackAllOwnUnits:
	{
		TSet<FGuid> ModifiedStackIds;
		for (FTCGCardInstance& Card : MatchCards)
		{
			if (Card.OwnerPlayerIndex != ChainEntry.ControllerPlayerIndex
				|| Card.Location != ETCGCardLocation::Board
				|| !Card.StackId.IsValid()
				|| ModifiedStackIds.Contains(Card.StackId))
			{
				continue;
			}
			FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
			if (!TopCard)
			{
				continue;
			}
			TopCard->AttackModifier += Step.Value;
			ModifiedStackIds.Add(Card.StackId);
			bStepSucceeded = true;
		}
		if (bStepSucceeded && Step.Value != 0)
		{
			RegisterConcurrentEffectPresentationHold(
				TCGPresentationTiming::StatChangePulseDurationSeconds);
		}
		break;
	}
	case ETCGEffectStepType::ModifyAttackAllOwnUnitsUntilBattleEnd:
	{
		FTCGEffectTargetFilter UnitFilter = Step.TargetFilter;
		UnitFilter.OwnerMode = ETCGEffectTargetMode::Controller;
		UnitFilter.RequiredLocation = ETCGCardLocation::Board;
		UnitFilter.AllowedLocations.Reset();
		UnitFilter.bRequireTopCard = true;
		const int32 AttackDelta = ResolveEffectStepNumericValue(this, ChainEntry, Step);
		bStepSucceeded = GrantBattlePhaseAttackToUnits(
			ChainEntry.ControllerPlayerIndex,
			UnitFilter,
			AttackDelta);
		if (bLogEffectResolution) UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step ModifyAttackAllOwnUnitsUntilBattleEnd Player=%d Amount=%d Success=%s"), ChainEntry.ControllerPlayerIndex, AttackDelta, bStepSucceeded ? TEXT("true") : TEXT("false"));
		break;
	}
	default:
		break;
	}
	if (bLogEffectResolution && Step.StepType != ETCGEffectStepType::None)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Step result Type=%s PreviousSuccess=%s Success=%s"), GetTCGEffectStepDebugName(Step.StepType), bPreviousStepSucceeded ? TEXT("true") : TEXT("false"), bStepSucceeded ? TEXT("true") : TEXT("false"));
	}
	return bStepSucceeded;
}
