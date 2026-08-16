#include "GameState/TCG_GameState.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/World.h"
#include "GameState/TCG_BattleResolver.h"
#include "GameState/TCG_DebugScenarioRunner.h"
#include "GameState/TCG_CardMovementService.h"
#include "GameState/TCG_CardQueryService.h"
#include "GameState/TCG_EffectResolver.h"
#include "GameState/TCG_PresentationConstants.h"
#include "Net/UnrealNetwork.h"
#include "Modules/ModuleManager.h"
#include "PlayerController/TCG_PlayerController.h"
#include "PlayerState/TCG_PlayerState.h"

namespace
{
	enum class ETCGDebugScenario : uint8
	{
		NormalRoundFlow,
		WraparoundBattle,
		OverlayPlacement
	};

	constexpr ETCGDebugScenario DebugScenario = ETCGDebugScenario::NormalRoundFlow;
	constexpr bool bEnableDebugOverlayRemovalFizzleTest = false;
	constexpr bool bLogDebugSetup = false;
	constexpr bool bLogCardSetupDetails = false;
	constexpr bool bLogRoundFlow = true;
	constexpr bool bLogPlacementFlow = true;
	constexpr bool bLogBattleFlow = false;
	constexpr bool bLogEffectChains = false;
	constexpr bool bLogVerboseCardTriggers = false;

	static bool DoesEffectStepConsumeTargetDeclaration(
		const FTCGEffectStep& Step,
		const int32 DeclarationStepIndex,
		const int32 DeclarationCount)
	{
		const bool bConsumesPrimaryTarget =
			Step.TargetMode == ETCGEffectTargetMode::SelectedTarget
			&& (Step.SelectedTargetStepIndex == DeclarationStepIndex
				|| (Step.SelectedTargetStepIndex == INDEX_NONE
					&& DeclarationCount == 1));
		const bool bConsumesSecondaryTarget =
			Step.SecondarySelectedTargetStepIndex == DeclarationStepIndex;
		return bConsumesPrimaryTarget || bConsumesSecondaryTarget;
	}

	static bool IsBeneficialTargetConsumer(const FTCGEffectStep& Step)
	{
		switch (Step.StepType)
		{
		case ETCGEffectStepType::HealDefense:
		case ETCGEffectStepType::GrantCanAttackTurnPlayed:
		case ETCGEffectStepType::GrantAdditionalBattleAttack:
		case ETCGEffectStepType::CannotBeDestroyedByCardEffects:
		case ETCGEffectStepType::PreventBattleDestruction:
			return true;
		case ETCGEffectStepType::ModifyAttack:
		case ETCGEffectStepType::ModifyDefense:
		case ETCGEffectStepType::ModifyAttackUntilBattleEnd:
			return Step.ValueMode != ETCGEffectValueMode::Fixed
				|| Step.Value + Step.ValueOffset > 0;
		default:
			return false;
		}
	}

	static bool IsHarmfulTargetConsumer(const FTCGEffectStep& Step)
	{
		switch (Step.StepType)
		{
		case ETCGEffectStepType::ApplyBurn:
		case ETCGEffectStepType::DealDamage:
		case ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath:
		case ETCGEffectStepType::DestroyTargetUnitByCardEffect:
		case ETCGEffectStepType::DestroyUnit:
		case ETCGEffectStepType::DestroyUnitsWithMatchingMaterialCount:
		case ETCGEffectStepType::SendUnitToGraveyard:
		case ETCGEffectStepType::ReturnUnitToHand:
		case ETCGEffectStepType::ReturnUnitToBottomDeck:
		case ETCGEffectStepType::ReturnUnitToTopDeck:
		case ETCGEffectStepType::RemoveMaterialFromTargetUnit:
		case ETCGEffectStepType::DetachMaterials:
		case ETCGEffectStepType::DetachFilteredMaterials:
		case ETCGEffectStepType::DetachAllMaterials:
		case ETCGEffectStepType::BanishSourceAndSelectedTargets:
		case ETCGEffectStepType::MoveSelectedTargetsToGraveyard:
			return true;
		case ETCGEffectStepType::ModifyAttack:
		case ETCGEffectStepType::ModifyDefense:
		case ETCGEffectStepType::ModifyAttackUntilBattleEnd:
			return Step.ValueMode == ETCGEffectValueMode::Fixed
				&& Step.Value + Step.ValueOffset < 0;
		default:
			return false;
		}
	}

	static ETCGEffectTargetConfirmationTone GetTargetConfirmationTone(
		const FTCGEffectChainEntry& EffectContext,
		const int32 DeclarationStepIndex)
	{
		int32 DeclarationCount = 0;
		for (const FTCGEffectStep& Candidate : EffectContext.EffectRef.Steps)
		{
			DeclarationCount += Candidate.StepType == ETCGEffectStepType::SelectTarget
				? 1
				: 0;
		}
		bool bBeneficial = false;
		bool bHarmful = false;
		for (const FTCGEffectStep& Step : EffectContext.EffectRef.Steps)
		{
			if (!DoesEffectStepConsumeTargetDeclaration(
				Step,
				DeclarationStepIndex,
				DeclarationCount))
			{
				continue;
			}

			bBeneficial |= IsBeneficialTargetConsumer(Step);
			bHarmful |= IsHarmfulTargetConsumer(Step);
		}

		// Harmful wins for a rare declaration consumed by mixed operations. Unknown
		// consumers preserve the original red confirmation language.
		return bBeneficial && !bHarmful
			? ETCGEffectTargetConfirmationTone::Beneficial
			: ETCGEffectTargetConfirmationTone::Harmful;
	}

	static int32 GetSimultaneousTriggerTurnPlayer(const ATCG_GameState& GameState)
	{
		if (GameState.IsValidPlayerIndex(GameState.CurrentTurnPlayerIndex))
		{
			return GameState.CurrentTurnPlayerIndex;
		}

		const int32 PlacementPlayerIndex = GameState.GetPlacementStepPlayer();
		return GameState.IsValidPlayerIndex(PlacementPlayerIndex)
			? PlacementPlayerIndex
			: 0;
	}

	const FName DebugCard_FireDeckA = "Debug_Fire_Deck_A";
	const FName DebugCard_FireDeckB = "Debug_Fire_Deck_B";
	const FName DebugEffect_Draw1 = "Debug_Draw1";
	const FName DebugEffect_GainAttackForCardsUnderneath = "Debug_GainAttackForCardsUnderneath";
	const FName DebugEffect_RemoveBottomOverlay = "Debug_RemoveBottomOverlay";

	static const TCHAR* GetTCGEffectTriggerDebugName(ETCGEffectTrigger Trigger)
	{
		switch (Trigger)
		{
		case ETCGEffectTrigger::OnPlay: return TEXT("OnPlay");
		case ETCGEffectTrigger::OnDestroyed: return TEXT("OnDestroyed");
		case ETCGEffectTrigger::OnSentToGraveyard: return TEXT("OnSentToGraveyard");
		case ETCGEffectTrigger::OnSentFromDeckToGraveyard: return TEXT("OnSentFromDeckToGraveyard");
		case ETCGEffectTrigger::OnSentFromDeckToGraveyardByCardEffect: return TEXT("OnSentFromDeckToGraveyardByCardEffect");
		case ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard: return TEXT("OnAnyCardSentFromDeckToGraveyard");
		case ETCGEffectTrigger::OnSentToGraveyardByCardEffect: return TEXT("OnSentToGraveyardByCardEffect");
		case ETCGEffectTrigger::OnSentFromBoardToGraveyardByCardEffect: return TEXT("OnSentFromBoardToGraveyardByCardEffect");
		case ETCGEffectTrigger::OnWouldBeDestroyedByBattle: return TEXT("OnWouldBeDestroyedByBattle");
		case ETCGEffectTrigger::OnDestroyedByBattle: return TEXT("OnDestroyedByBattle");
		case ETCGEffectTrigger::OnSentFromHandToGraveyard: return TEXT("OnSentFromHandToGraveyard");
		case ETCGEffectTrigger::OnSentFromBoardToGraveyard: return TEXT("OnSentFromBoardToGraveyard");
		case ETCGEffectTrigger::OnSentFromMaterialToGraveyard: return TEXT("OnSentFromMaterialToGraveyard");
		case ETCGEffectTrigger::OnBanished: return TEXT("OnBanished");
		case ETCGEffectTrigger::OnBattleStart: return TEXT("OnBattleStart");
		case ETCGEffectTrigger::OnBattleEnd: return TEXT("OnBattleEnd");
		case ETCGEffectTrigger::OnStackAdded: return TEXT("OnStackAdded");
		case ETCGEffectTrigger::OnBecomingTopCard: return TEXT("OnBecomingTopCard");
		case ETCGEffectTrigger::OnMaterialOfDestroyedUnit: return TEXT("OnMaterialOfDestroyedUnit");
		case ETCGEffectTrigger::OnAddedToHandByCardEffect: return TEXT("OnAddedToHandByCardEffect");
		case ETCGEffectTrigger::OnControllerTurnEnd: return TEXT("OnControllerTurnEnd");
		case ETCGEffectTrigger::OnAnyUnitDestroyed: return TEXT("OnAnyUnitDestroyed");
		case ETCGEffectTrigger::OnAnyUnitDestroyedByEffect: return TEXT("OnAnyUnitDestroyedByEffect");
		case ETCGEffectTrigger::OnDestroyedByEffect: return TEXT("OnDestroyedByEffect");
		default: return TEXT("None");
		}
	}

	static const TCHAR* GetTCGMatchResultDebugName(ETCGMatchResult Result)
	{
		switch (Result)
		{
		case ETCGMatchResult::Player0Wins: return TEXT("Player 0 wins");
		case ETCGMatchResult::Player1Wins: return TEXT("Player 1 wins");
		case ETCGMatchResult::Draw: return TEXT("Draw");
		default: return TEXT("None");
		}
	}

	static bool IsUnfinalizedSimultaneousTriggerBatch(
		const TArray<FTCGEffectChainEntry>& Chain)
	{
		if (Chain.IsEmpty())
		{
			return false;
		}

		for (const FTCGEffectChainEntry& Entry : Chain)
		{
			if (!Entry.bIsSimultaneousTriggerBatchEntry
				|| Entry.bSimultaneousTriggerBatchFinalized)
			{
				return false;
			}
		}
		return true;
	}

	static bool HasUnprocessedOptionalBatchEntry(
		const TArray<FTCGEffectChainEntry>& Chain)
	{
		for (const FTCGEffectChainEntry& Entry : Chain)
		{
			if (Entry.EffectRef.bOptional && !Entry.bOptionalAcceptanceProcessed)
			{
				return true;
			}
		}
		return false;
	}

	static void FinalizeSimultaneousTriggerBatch(
		TArray<FTCGEffectChainEntry>& Chain)
	{
		for (int32 EntryIndex = 0; EntryIndex < Chain.Num(); ++EntryIndex)
		{
			FTCGEffectChainEntry& Entry = Chain[EntryIndex];
			Entry.ChainIndex = EntryIndex + 1;
			Entry.bIsSimultaneousTriggerBatchEntry = true;
			Entry.bSimultaneousTriggerBatchFinalized = true;
		}
	}

	/**
	 * Stable APNAP construction order for one simultaneous trigger event.
	 *
	 * All mandatory links are placed before every optional link. Within each
	 * category the turn player is placed first and the non-turn player second,
	 * so reverse chain resolution gives the non-turn player's links priority.
	 */
	static void SortSimultaneousTriggerBatchAPNAP(
		TArray<FTCGEffectChainEntry>& Chain,
		const int32 TurnPlayerIndex)
	{
		const int32 NonTurnPlayerIndex = TurnPlayerIndex == 0 ? 1 : 0;
		auto GetPriorityBucket = [TurnPlayerIndex, NonTurnPlayerIndex](
			const FTCGEffectChainEntry& Entry)
		{
			const int32 OptionalOffset = Entry.EffectRef.bOptional ? 3 : 0;
			if (Entry.ControllerPlayerIndex == TurnPlayerIndex)
			{
				return OptionalOffset;
			}
			if (Entry.ControllerPlayerIndex == NonTurnPlayerIndex)
			{
				return OptionalOffset + 1;
			}
			// Invalid/observer-owned links remain deterministic and trail both players
			// inside their mandatory/optional category.
			return OptionalOffset + 2;
		};

		Chain.StableSort([&GetPriorityBucket](
			const FTCGEffectChainEntry& Left,
			const FTCGEffectChainEntry& Right)
		{
			return GetPriorityBucket(Left) < GetPriorityBucket(Right);
		});
	}

	/**
	 * Finalizes a simultaneous batch when no interactive ordering window was
	 * opened. Prototype auto-accept preserves the same mandatory-first shape as
	 * the normal batch entry point and marks accepted optional links exactly once.
	 */
	static void FinalizeSimultaneousTriggerBatchWithoutOrdering(
		TArray<FTCGEffectChainEntry>& Chain,
		const bool bAutoAcceptOptionalEffects,
		const int32 TurnPlayerIndex)
	{
		if (bAutoAcceptOptionalEffects)
		{
			for (FTCGEffectChainEntry& Entry : Chain)
			{
				if (Entry.EffectRef.bOptional)
				{
					Entry.bOptionalAcceptanceProcessed = true;
				}
			}
		}

		SortSimultaneousTriggerBatchAPNAP(Chain, TurnPlayerIndex);
		FinalizeSimultaneousTriggerBatch(Chain);
	}
}

ATCG_GameState::ATCG_GameState()
{
	bReplicates = true;
}

void ATCG_GameState::BeginPlay()
{
	Super::BeginPlay();
	LoadCardDefinitionsFromDataFolder();
}

int32 ATCG_GameState::LoadCardDefinitionsFromDataFolder()
{
	DebugCardDefinitions.Empty();

	FAssetRegistryModule& AssetRegistryModule =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	const FName CardDataPath(TEXT("/Game/Data"));
	TArray<FString> PathsToScan;
	PathsToScan.Add(CardDataPath.ToString());
	AssetRegistry.ScanPathsSynchronous(PathsToScan, true);

	FARFilter CardDefinitionFilter;
	CardDefinitionFilter.PackagePaths.Add(CardDataPath);
	CardDefinitionFilter.ClassPaths.Add(UTCG_CardDefinition::StaticClass()->GetClassPathName());
	CardDefinitionFilter.bRecursivePaths = true;
	CardDefinitionFilter.bRecursiveClasses = true;

	TArray<FAssetData> CardDefinitionAssets;
	AssetRegistry.GetAssets(CardDefinitionFilter, CardDefinitionAssets);
	CardDefinitionAssets.Sort([](const FAssetData& Left, const FAssetData& Right)
	{
		return Left.PackageName.LexicalLess(Right.PackageName);
	});

	TSet<FName> SeenDefinitionIds;
	for (const FAssetData& CardAssetData : CardDefinitionAssets)
	{
		UTCG_CardDefinition* CardDefinition = Cast<UTCG_CardDefinition>(CardAssetData.GetAsset());
		if (!CardDefinition)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Cards: Could not load card definition asset %s"),
				*CardAssetData.GetObjectPathString());
			continue;
		}

		if (CardDefinition->CardDefinitionId.IsNone())
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Cards: Ignoring %s because CardDefinitionId is None"),
				*CardAssetData.GetObjectPathString());
			continue;
		}

		if (SeenDefinitionIds.Contains(CardDefinition->CardDefinitionId))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Cards: Ignoring duplicate CardDefinitionId %s from %s"),
				*CardDefinition->CardDefinitionId.ToString(),
				*CardAssetData.GetObjectPathString());
			continue;
		}

		SeenDefinitionIds.Add(CardDefinition->CardDefinitionId);
		DebugCardDefinitions.Add(CardDefinition);
	}

	UE_LOG(LogTemp, Display,
		TEXT("TCG Cards: Loaded %d card definitions from /Game/Data"),
		DebugCardDefinitions.Num());
	return DebugCardDefinitions.Num();
}

void ATCG_GameState::OnRep_MatchHUDState()
{
	if (!GetWorld())
	{
		return;
	}

	// GameState properties and PlayerController RPCs use separate network channels.
	// Refresh from this RepNotify as well so the HUD always consumes the snapshot
	// that actually arrived, even when the earlier controller cue beat replication.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get());
			Controller && Controller->IsLocalPlayerController())
		{
			Controller->RefreshMatchHUDFromGameState();
		}
	}
}

void ATCG_GameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ATCG_GameState, TurnNumber);
	DOREPLIFETIME(ATCG_GameState, ActionTurnSerial);
	DOREPLIFETIME(ATCG_GameState, RoundNumber);
	DOREPLIFETIME(ATCG_GameState, PlacementStepIndex);
	DOREPLIFETIME(ATCG_GameState, BattleStepIndex);
	DOREPLIFETIME(ATCG_GameState, BattleSelectionStage);
	DOREPLIFETIME(ATCG_GameState, SelectedBattleAttackerCardInstanceId);
	DOREPLIFETIME(ATCG_GameState, BattleEligibleCardInstanceIds);
	DOREPLIFETIME(ATCG_GameState, Player0PlacementFieldZonesUsedThisRound);
	DOREPLIFETIME(ATCG_GameState, Player1PlacementFieldZonesUsedThisRound);
	DOREPLIFETIME(ATCG_GameState, Player0NormallyOverlaidStackIdsThisRound);
	DOREPLIFETIME(ATCG_GameState, Player1NormallyOverlaidStackIdsThisRound);
	DOREPLIFETIME(ATCG_GameState, CurrentTurnPlayerIndex);
	DOREPLIFETIME(ATCG_GameState, Player0Aether);
	DOREPLIFETIME(ATCG_GameState, Player1Aether);
	DOREPLIFETIME(ATCG_GameState, Player0WardPoints);
	DOREPLIFETIME(ATCG_GameState, Player1WardPoints);
	DOREPLIFETIME(ATCG_GameState, CurrentPhase);
	DOREPLIFETIME(ATCG_GameState, MatchResult);
	DOREPLIFETIME(ATCG_GameState, bOpeningMulliganActive);
	DOREPLIFETIME(ATCG_GameState, MulliganCompletedPlayerMask);
	DOREPLIFETIME(ATCG_GameState, MatchCards);
	DOREPLIFETIME(ATCG_GameState, bPlacementTransitionPending);
	DOREPLIFETIME(ATCG_GameState, bLiveBattleSequenceActive);
}

FName ATCG_GameState::GetFieldZoneId(int32 PlayerIndex, int32 FieldIndex)
{
	return FName(*FString::Printf(TEXT("Player%d_Field_%d"), PlayerIndex, FieldIndex));
}

int32 ATCG_GameState::GetOpposingFieldZoneIndex(const int32 FieldIndex)
{
	if (FieldIndex < 0 || FieldIndex >= FieldZoneCount)
	{
		return INDEX_NONE;
	}

	const int32 RankIndex = FieldIndex / FieldZoneColumnCount;
	const int32 ColumnIndex = FieldIndex % FieldZoneColumnCount;
	return (RankIndex * FieldZoneColumnCount) + (FieldZoneColumnCount - ColumnIndex - 1);
}

int32 ATCG_GameState::GetFieldZoneGridDistance(
	const int32 FirstFieldIndex,
	const int32 SecondFieldIndex)
{
	if (FirstFieldIndex < 0 || FirstFieldIndex >= FieldZoneCount
		|| SecondFieldIndex < 0 || SecondFieldIndex >= FieldZoneCount)
	{
		return MAX_int32;
	}

	const int32 FirstRank = FirstFieldIndex / FieldZoneColumnCount;
	const int32 FirstColumn = FirstFieldIndex % FieldZoneColumnCount;
	const int32 SecondRank = SecondFieldIndex / FieldZoneColumnCount;
	const int32 SecondColumn = SecondFieldIndex % FieldZoneColumnCount;
	return FMath::Abs(FirstRank - SecondRank) + FMath::Abs(FirstColumn - SecondColumn);
}

void ATCG_GameState::ConfigureStandardFireMatch()
{
	// Force the ordinary flow before deck seeding so an older BP_GameState CDO
	// cannot retain a focused authoring package and construct the wrong match.
	bUseFixedThreeCardFireTestSetup = false;
	bUseSharedWaterPrototypeDecks = false;
	Player0DeckElement = ETCGCardElement::Dark;
	Player1DeckElement = ETCGCardElement::Fire;

	// Old authored recipes are deliberately cleared. A match receives its deck
	// only through ApplySavedDeckForBothPlayers after the player saves one.
	Player0DeckRecipe.Reset();
	Player1DeckRecipe.Reset();
	Player0ExtraDeckRecipe.Reset();
	Player1ExtraDeckRecipe.Reset();
	// These are now core match rules. Assign them here as well as in the native
	// defaults so an older BP_GameState CDO cannot retain a former hand size or
	// round-wide draw behavior.
	InitialHandSize = 4;
	CardsDrawnPerPlayerAtRoundStart = 1;
	// Keep a small landing beat after the four opening flights before
	// mulligan opens; the separate post-mulligan DUEL cue owns its own two seconds.
	OpeningDrawPhasePresentationSeconds = 1.15f;
}

bool ATCG_GameState::ApplySavedDeckForBothPlayers(
	const TArray<FName>& MainDeckCardIds,
	const TArray<FName>& ExtraDeckCardIds,
	FString& OutFailureReason)
{
	auto Fail = [&OutFailureReason](const FString& Reason)
	{
		OutFailureReason = Reason;
		return false;
	};

	if (!HasAuthority())
	{
		return Fail(TEXT("Only the match authority can apply a saved deck."));
	}
	if (!MatchCards.IsEmpty() || CurrentPhase != ETCGMatchPhase::WaitingForPlayers)
	{
		return Fail(TEXT("A saved deck can only be applied before match cards are seeded."));
	}
	if (MainDeckCardIds.Num() != MaximumDeckSize)
	{
		return Fail(FString::Printf(
			TEXT("Main Deck must contain exactly %d cards; found %d."),
			MaximumDeckSize,
			MainDeckCardIds.Num()));
	}
	if (ExtraDeckCardIds.Num() != ExtraDeckSize)
	{
		return Fail(FString::Printf(
			TEXT("Extra Deck must contain exactly %d cards; found %d."),
			ExtraDeckSize,
			ExtraDeckCardIds.Num()));
	}

	if (DebugCardDefinitions.IsEmpty() && LoadCardDefinitionsFromDataFolder() <= 0)
	{
		return Fail(TEXT("No card definitions could be loaded from /Game/Data."));
	}

	TMap<FName, const UTCG_CardDefinition*> DefinitionsById;
	for (const TObjectPtr<UTCG_CardDefinition>& Definition : DebugCardDefinitions)
	{
		if (!Definition || Definition->CardDefinitionId.IsNone())
		{
			return Fail(TEXT("The authoritative card catalog contains a null card or None ID."));
		}
		if (DefinitionsById.Contains(Definition->CardDefinitionId))
		{
			return Fail(FString::Printf(
				TEXT("The authoritative card catalog contains duplicate ID %s."),
				*Definition->CardDefinitionId.ToString()));
		}
		DefinitionsById.Add(Definition->CardDefinitionId, Definition.Get());
	}

	TMap<FName, int32> CombinedCopiesById;
	auto ValidatePhysicalIds = [
		&Fail,
		&DefinitionsById,
		&CombinedCopiesById](
		const TArray<FName>& CardIds,
		const TCHAR* DeckLabel,
		const bool bIsMainDeck)
	{
		for (int32 CardIndex = 0; CardIndex < CardIds.Num(); ++CardIndex)
		{
			const FName CardId = CardIds[CardIndex];
			if (CardId.IsNone())
			{
				return Fail(FString::Printf(
					TEXT("%s card %d has no CardDefinitionId."),
					DeckLabel,
					CardIndex + 1));
			}

			const UTCG_CardDefinition* const* FoundDefinition = DefinitionsById.Find(CardId);
			if (!FoundDefinition || !*FoundDefinition)
			{
				return Fail(FString::Printf(
					TEXT("%s references unknown card %s."),
					DeckLabel,
					*CardId.ToString()));
			}
			if (bIsMainDeck && (*FoundDefinition)->Cost >= 4)
			{
				return Fail(FString::Printf(
					TEXT("%s cannot be placed in the Main Deck because its Cost is %d; Cost 4 or higher cards belong in the Extra Deck."),
					*CardId.ToString(),
					(*FoundDefinition)->Cost));
			}

			int32& CombinedCopies = CombinedCopiesById.FindOrAdd(CardId);
			++CombinedCopies;
			if (CombinedCopies > MaxCopiesPerCard)
			{
				return Fail(FString::Printf(
					TEXT("Main and Extra Deck contain %d copies of %s combined; maximum is %d."),
					CombinedCopies,
					*CardId.ToString(),
					MaxCopiesPerCard));
			}
		}
		return true;
	};

	if (!ValidatePhysicalIds(MainDeckCardIds, TEXT("Main Deck"), true)
		|| !ValidatePhysicalIds(ExtraDeckCardIds, TEXT("Extra Deck"), false))
	{
		return false;
	}

	auto AggregateRecipe = [](const TArray<FName>& CardIds)
	{
		TArray<FTCGDeckRecipeEntry> Recipe;
		TMap<FName, int32> RecipeIndexById;
		for (const FName CardId : CardIds)
		{
			if (const int32* ExistingIndex = RecipeIndexById.Find(CardId))
			{
				++Recipe[*ExistingIndex].Copies;
				continue;
			}

			FTCGDeckRecipeEntry& Entry = Recipe.AddDefaulted_GetRef();
			Entry.CardDefinitionId = CardId;
			Entry.Copies = 1;
			RecipeIndexById.Add(CardId, Recipe.Num() - 1);
		}
		return Recipe;
	};

	const TArray<FTCGDeckRecipeEntry> MainRecipe = AggregateRecipe(MainDeckCardIds);
	const TArray<FTCGDeckRecipeEntry> ExtraRecipe = AggregateRecipe(ExtraDeckCardIds);
	Player0DeckRecipe = MainRecipe;
	Player1DeckRecipe = MainRecipe;
	Player0ExtraDeckRecipe = ExtraRecipe;
	Player1ExtraDeckRecipe = ExtraRecipe;
	OutFailureReason.Reset();
	return true;
}

void ATCG_GameState::StartMatch()
{
	if (GetWorld())
	{
		GetWorldTimerManager().ClearTimer(LiveBattleSequenceTimerHandle);
		GetWorldTimerManager().ClearTimer(RoundEndTransitionTimerHandle);
		GetWorldTimerManager().ClearTimer(PlacementAdvanceTimerHandle);
		GetWorldTimerManager().ClearTimer(NonFinalEndTurnPresentationTimerHandle);
		GetWorldTimerManager().ClearTimer(RoundDrawTransitionTimerHandle);
		GetWorldTimerManager().ClearTimer(EffectTargetConfirmationTimerHandle);
	}
	bLiveBattleSequenceActive = false;
	bPlacementAdvancePausedForChoice = false;
	bEndTurnPendingAfterChoice = false;
	bNonFinalEndTurnContinuationPending = false;
	bPendingNonFinalWardAssessmentComplete = false;
	PendingNonFinalEndTurnPlayerIndex = INDEX_NONE;
	bPlacementTurnDrawPending = false;
	// Standard matches always deal their opening hand through the live draw flow.
	bOpeningHandDealt = false;
	bOpeningMulliganQueued = false;
	bEffectTargetConfirmationPending = false;
	bOpeningMulliganActive = false;
	MulliganCompletedPlayerMask = 0;
	PendingMulliganChoices.Reset();
	LastPlacementTurnDrawStepIndex = INDEX_NONE;
	bBattleDeclarationPausedBeforeComparison = false;
	bBattleDeclarationResultPendingAfterChoice = false;
	bPendingLiveBattleResolved = false;
	bPlacementTransitionPending = false;
	BattleStepIndex = 0;
	BattleSelectionStage = ETCGBattleSelectionStage::None;
	SelectedBattleAttackerCardInstanceId.Invalidate();
	BattleEligibleCardInstanceIds.Reset();
	Player0BattleParticipantCardInstanceIds.Reset();
	Player1BattleParticipantCardInstanceIds.Reset();
	CardsThatAttackedThisBattle.Reset();
	CardsThatUsedAdditionalAttackThisBattle.Reset();
	FieldCardsSentToGraveyardThisRound[0] = 0;
	FieldCardsSentToGraveyardThisRound[1] = 0;
	FieldCardsSentToGraveyardDuringBattle[0] = 0;
	FieldCardsSentToGraveyardDuringBattle[1] = 0;
	PendingLiveBattleEvent = FTCGBattlePresentationEvent();
	PendingLiveBattleResultCue = FText::GetEmpty();
	NextCardPresentationSequenceSerial = 1;
	NextEffectChainPresentationSerial = 1;
	NextWardBreakPresentationSerial = 1;
	ActiveWardBreakPresentationSerial = INDEX_NONE;
	ActiveWardBreakPresentationDurationSeconds = 0.0f;
	WardBreakControllersPendingStart.Reset();
	PendingWardBreakRewardPlayerIndex = INDEX_NONE;
	EffectPresentationHoldUntilSeconds = 0.0;
	TurnNumber = 1;
	ActionTurnSerial = 1;
	LastUnitDestroyedActionTurnSerial = INDEX_NONE;
	LastResolvedControllerTurnEndActionTurnSerial = INDEX_NONE;
	RoundNumber = 1;
	PlacementStepIndex = 0;
	Player0PlacementFieldZonesUsedThisRound.Reset();
	Player1PlacementFieldZonesUsedThisRound.Reset();
	Player0NormallyOverlaidStackIdsThisRound.Reset();
	Player1NormallyOverlaidStackIdsThisRound.Reset();
	CurrentTurnPlayerIndex = 0;
	Player0Aether.Reset();
	Player1Aether.Reset();
	Player0WardPoints = StartingWardPoints;
	Player1WardPoints = StartingWardPoints;
	Player0LastWardAssessmentRound = INDEX_NONE;
	Player1LastWardAssessmentRound = INDEX_NONE;
	PendingEndPhaseWardEndingPlayerIndex = INDEX_NONE;
	CurrentPhase = ETCGMatchPhase::RoundStart;
	MatchResult = ETCGMatchResult::None;
	TemporaryAttackBoosts.Reset();
	NegatedEffectActivationIds.Reset();
	CardsDestroyedByBattleThisRound.Reset();
	ManualEffectLastActivatedTurn.Reset();
	BeginBattleDestructionReplacementSequence();
	PendingOptionalEffectChoice.Reset();
	PendingEffectTargetChoice.Reset();
	bHasSuspendedEffectResolution = false;
	bSuspendedForActivationPreparation = false;
	bSuspendedForOptionalEffectOrdering = false;
	bOrderingAllOnPlayEffects = false;
	bEffectOrderingHadRequiredPhase = false;
	OptionalEffectOrderingPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingMandatoryEntries.Reset();
	OptionalEffectOrderingCandidateEntries.Reset();
	OptionalEffectOrderingAcceptedEntries.Reset();
	OptionalEffectOrderingOptionIds.Reset();
	EffectOrderingQueuedCandidateGroups.Reset();
	EffectOrderingQueuedPlayerIndices.Reset();
	EffectOrderingQueuedRequiredFlags.Reset();
	OptionalEffectOrderingDeferredPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingDeferredCandidateEntries.Reset();
	OptionalEffectOrderingDeferredAcceptedEntries.Reset();
	OptionalEffectOrderingPresentationSerial = INDEX_NONE;
	bOptionalEffectOrderingResumesActivationChain = false;
	OptionalEffectOrderingActivationChainEntries.Reset();
	OptionalEffectOrderingRemainingActivationTriggeredChains.Reset();
	OptionalEffectOrderingActivationPresentationSerial = INDEX_NONE;
	SuspendedEffectChainEntry = FTCGEffectChainEntry();
	SuspendedEffectNextStepIndex = INDEX_NONE;
	bSuspendedPreviousStepSucceeded = false;
	SuspendedActivationChainEntries.Reset();
	SuspendedActivationChainEntryIndex = INDEX_NONE;
	bSuspendedSkipEntryOnDecline = false;
	bSuspendedNeedsActivationPresentation = false;
	SuspendedRemainingEffectChainEntries.Reset();
	DeferredEffectChains.Reset();
	DeferredParentEffectPresentationSerials.Reset();
	SuspendedEffectPresentationSerial = INDEX_NONE;
	EffectChainResolutionDepth = 0;
	ResolvingEffectIdForMovementEvent = NAME_None;
	ClearPendingDiscardChoice();
	ClearPendingGraveyardToDeckChoice();
	ClearPendingHandToTopDeckChoice();
	ClearPendingPlayToEmptyZoneChoice();
	ClearPendingAttachSourceToWaterUnitChoice();
	ClearPendingRevealDeckChoice();
	ClearPendingPlayGraveyardCardToEmptyZoneChoice();
	ClearPendingGraveyardCardsToHandAndTopDeckChoice();
	ClearPendingRemoveMaterialChoice();
	ClearPendingSwapOpponentUnitZonesChoice();
	ClearPendingExtraDeckToHandChoice();
}

void ATCG_GameState::SetPhase(ETCGMatchPhase NewPhase)
{
	if (CurrentPhase == ETCGMatchPhase::Battle && NewPhase != ETCGMatchPhase::Battle)
	{
		ClearBattlePhaseTemporaryAttackBoosts();
	}
	CurrentPhase = NewPhase;
}

void ATCG_GameState::SetMatchResult(ETCGMatchResult NewMatchResult)
{
	MatchResult = NewMatchResult;
}

void ATCG_GameState::EndMatch(ETCGMatchResult FinalResult)
{
	if (GetWorld())
	{
		GetWorldTimerManager().ClearTimer(RoundEndTransitionTimerHandle);
		GetWorldTimerManager().ClearTimer(PlacementAdvanceTimerHandle);
		GetWorldTimerManager().ClearTimer(NonFinalEndTurnPresentationTimerHandle);
		GetWorldTimerManager().ClearTimer(RoundDrawTransitionTimerHandle);
		GetWorldTimerManager().ClearTimer(TestAIDecisionTimerHandle);
	}
	bPlacementTransitionPending = false;
	bNonFinalEndTurnContinuationPending = false;
	bPendingNonFinalWardAssessmentComplete = false;
	PendingNonFinalEndTurnPlayerIndex = INDEX_NONE;
	ActiveWardBreakPresentationSerial = INDEX_NONE;
	ActiveWardBreakPresentationDurationSeconds = 0.0f;
	WardBreakControllersPendingStart.Reset();
	PendingWardBreakRewardPlayerIndex = INDEX_NONE;
	bPlacementTurnDrawPending = false;
	bOpeningMulliganQueued = false;
	bOpeningMulliganActive = false;
	for (FTCGPendingMulliganChoice& PendingChoice : PendingMulliganChoices)
	{
		PendingChoice.Reset();
	}
	SetMatchResult(FinalResult);
	SetPhase(ETCGMatchPhase::GameOver);
}

bool ATCG_GameState::IsMatchOver() const
{
	return MatchResult != ETCGMatchResult::None;
}

void ATCG_GameState::SetCurrentTurnPlayer(int32 NewPlayerIndex)
{
	CurrentTurnPlayerIndex = NewPlayerIndex;
}

bool ATCG_GameState::BeginLiveRoundPlacement()
{
	if (!HasAuthority() || IsMatchOver())
	{
		return false;
	}
	ClearPendingNonFinalEndTurnContinuation();

	// This timer is reused by opening and placement-turn draws. Clear any stale
	// callback before resetting the round state so re-entry cannot unlock a newer
	// draw gate.
	GetWorldTimerManager().ClearTimer(RoundDrawTransitionTimerHandle);
	const bool bOpeningRound = RoundNumber == 1;
	const bool bShouldDealOpeningHand = bOpeningRound && !bOpeningHandDealt;
	if (bShouldDealOpeningHand)
	{
		bOpeningHandDealt = true;
		bOpeningMulliganQueued = true;
	}

	SetPhase(ETCGMatchPhase::RoundStart);
	PlacementStepIndex = 0;
	LastPlacementTurnDrawStepIndex = INDEX_NONE;
	BattleStepIndex = 0;
	BattleSelectionStage = ETCGBattleSelectionStage::None;
	SelectedBattleAttackerCardInstanceId.Invalidate();
	BattleEligibleCardInstanceIds.Reset();
	Player0BattleParticipantCardInstanceIds.Reset();
	Player1BattleParticipantCardInstanceIds.Reset();
	CardsThatAttackedThisBattle.Reset();
	CardsThatUsedAdditionalAttackThisBattle.Reset();
	FieldCardsSentToGraveyardThisRound[0] = 0;
	FieldCardsSentToGraveyardThisRound[1] = 0;
	FieldCardsSentToGraveyardDuringBattle[0] = 0;
	FieldCardsSentToGraveyardDuringBattle[1] = 0;
	Player0PlacementFieldZonesUsedThisRound.Reset();
	Player1PlacementFieldZonesUsedThisRound.Reset();
	Player0NormallyOverlaidStackIdsThisRound.Reset();
	Player1NormallyOverlaidStackIdsThisRound.Reset();
	bLiveBattleSequenceActive = false;
	bEndTurnPendingAfterChoice = false;
	PendingEndPhaseWardEndingPlayerIndex = INDEX_NONE;
	bPlacementTurnDrawPending = false;
	SetCurrentTurnPlayer(INDEX_NONE);

	const int32 DrawCountPerPlayer = bShouldDealOpeningHand
		? FMath::Max(0, InitialHandSize)
		: 0;
	const int32 Player0DrawnCount = bShouldDealOpeningHand
		? DrawCards(0, DrawCountPerPlayer, ETCGDrawPresentationReason::OpeningHand)
		: 0;
	const int32 Player1DrawnCount = bShouldDealOpeningHand
		? DrawCards(1, DrawCountPerPlayer, ETCGDrawPresentationReason::OpeningHand)
		: 0;

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Live: Round %d draw phase complete P0=%d P1=%d TargetEach=%d Opening=%s"),
		RoundNumber,
		Player0DrawnCount,
		Player1DrawnCount,
		DrawCountPerPlayer,
		bShouldDealOpeningHand ? TEXT("true") : TEXT("false"));

	// The opening Draw Phase is authoritative, not merely a client-side label.
	// Its hold now opens both private mulligan choices. DUEL and placement do not
	// begin until both players have submitted and every replacement card has landed.
	// Later rounds proceed directly to the first alternating placement-turn draw.
	const float DrawPhaseHoldSeconds = bShouldDealOpeningHand
		? FMath::Max(0.0f, OpeningDrawPhasePresentationSeconds)
		: 0.0f;
	if (UWorld* World = GetWorld(); World && DrawPhaseHoldSeconds > 0.0f)
	{
		GetWorldTimerManager().SetTimer(
			RoundDrawTransitionTimerHandle,
			this,
			&ATCG_GameState::CompleteLiveRoundDrawPhase,
			DrawPhaseHoldSeconds,
			false);
		ForceNetUpdate();
		return true;
	}

	CompleteLiveRoundDrawPhase();
	return true;
}

void ATCG_GameState::CompleteLiveRoundDrawPhase()
{
	if (!HasAuthority() || IsMatchOver() || CurrentPhase != ETCGMatchPhase::RoundStart)
	{
		return;
	}

	if (bOpeningMulliganQueued && !bOpeningMulliganActive)
	{
		BeginOpeningMulligan();
		return;
	}

	if (bOpeningMulliganActive || HasAnyPendingMulliganChoice())
	{
		return;
	}

	SetCurrentTurnPlayer(INDEX_NONE);
	SetPhase(ETCGMatchPhase::Placement);
	ForceNetUpdate();

	UE_LOG(LogTemp, Warning, TEXT("TCG Live: Round %d main phase started"), RoundNumber);
	PrepareLivePlacementStep();
}

void ATCG_GameState::BeginOpeningMulligan()
{
	if (!HasAuthority()
		|| IsMatchOver()
		|| CurrentPhase != ETCGMatchPhase::RoundStart
		|| !bOpeningMulliganQueued
		|| bOpeningMulliganActive)
	{
		return;
	}

	PendingMulliganChoices.SetNum(2);
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		FTCGPendingMulliganChoice& PendingChoice = PendingMulliganChoices[PlayerIndex];
		PendingChoice.Reset();
		PendingChoice.bIsPending = true;
		PendingChoice.PlayerIndex = PlayerIndex;

		TArray<FTCGCardInstance> HandCards;
		GetCardsInHand(PlayerIndex, HandCards);
		PendingChoice.EligibleCardInstanceIds.Reserve(HandCards.Num());
		for (const FTCGCardInstance& HandCard : HandCards)
		{
			PendingChoice.EligibleCardInstanceIds.Add(HandCard.CardInstanceId);
		}
	}

	MulliganCompletedPlayerMask = 0;
	bOpeningMulliganActive = true;
	SetCurrentTurnPlayer(INDEX_NONE);
	ForceNetUpdate();
	PushPendingChoicePresentationToClients();

	UE_LOG(LogTemp, Display,
		TEXT("TCG Live: Opening mulligan choices started P0Hand=%d P1Hand=%d"),
		PendingMulliganChoices.IsValidIndex(0)
			? PendingMulliganChoices[0].EligibleCardInstanceIds.Num()
			: 0,
		PendingMulliganChoices.IsValidIndex(1)
			? PendingMulliganChoices[1].EligibleCardInstanceIds.Num()
			: 0);
}

bool ATCG_GameState::IsMulliganPendingForPlayer(const int32 PlayerIndex) const
{
	return bOpeningMulliganActive
		&& IsValidPlayerIndex(PlayerIndex)
		&& PendingMulliganChoices.IsValidIndex(PlayerIndex)
		&& PendingMulliganChoices[PlayerIndex].bIsPending
		&& PendingMulliganChoices[PlayerIndex].PlayerIndex == PlayerIndex
		&& (MulliganCompletedPlayerMask & (1u << PlayerIndex)) == 0;
}

bool ATCG_GameState::HasAnyPendingMulliganChoice() const
{
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		if (IsMulliganPendingForPlayer(PlayerIndex))
		{
			return true;
		}
	}
	return false;
}

void ATCG_GameState::GetPendingMulliganChoiceOptions(
	const int32 PlayerIndex,
	TArray<FGuid>& OutCardInstanceIds) const
{
	OutCardInstanceIds.Reset();
	if (IsMulliganPendingForPlayer(PlayerIndex))
	{
		OutCardInstanceIds = PendingMulliganChoices[PlayerIndex].EligibleCardInstanceIds;
	}
}

bool ATCG_GameState::SubmitPendingMulliganChoice(
	const int32 PlayerIndex,
	const TArray<FGuid>& ChosenCardInstanceIds)
{
	if (!HasAuthority() || !IsMulliganPendingForPlayer(PlayerIndex))
	{
		return false;
	}

	const FTCGPendingMulliganChoice& PendingChoice = PendingMulliganChoices[PlayerIndex];
	if (ChosenCardInstanceIds.Num() > PendingChoice.EligibleCardInstanceIds.Num())
	{
		return false;
	}

	// Validate the entire private selection before moving any card. Duplicate ids
	// are rejected rather than silently reducing the replacement draw count.
	TSet<FGuid> UniqueChosenCardIds;
	for (const FGuid& ChosenCardInstanceId : ChosenCardInstanceIds)
	{
		const FTCGCardInstance* ChosenCard = FindCardInstance(ChosenCardInstanceId);
		if (!ChosenCardInstanceId.IsValid()
			|| UniqueChosenCardIds.Contains(ChosenCardInstanceId)
			|| !PendingChoice.EligibleCardInstanceIds.Contains(ChosenCardInstanceId)
			|| !ChosenCard
			|| ChosenCard->OwnerPlayerIndex != PlayerIndex
			|| ChosenCard->Location != ETCGCardLocation::Hand)
		{
			return false;
		}
		UniqueChosenCardIds.Add(ChosenCardInstanceId);
	}

	// Lock this private decision without changing the hand. Both selections resolve
	// together only after both players confirm, so neither player can inspect their
	// replacement cards while the opponent is still deciding.
	PendingMulliganChoices[PlayerIndex].SelectedCardInstanceIds = ChosenCardInstanceIds;
	PendingMulliganChoices[PlayerIndex].bIsPending = false;
	MulliganCompletedPlayerMask |= static_cast<uint8>(1u << PlayerIndex);
	ForceNetUpdate();
	PushPendingChoicePresentationToClients();

	UE_LOG(LogTemp, Display,
		TEXT("TCG Live: Player %d locked mulligan choice Count=%d CompletedMask=%u"),
		PlayerIndex,
		ChosenCardInstanceIds.Num(),
		static_cast<uint32>(MulliganCompletedPlayerMask));

	TryCompleteOpeningMulligan();
	return true;
}

void ATCG_GameState::TryCompleteOpeningMulligan()
{
	constexpr uint8 BothPlayersCompleteMask = (1u << 0) | (1u << 1);
	if (!HasAuthority()
		|| !bOpeningMulliganActive
		|| (MulliganCompletedPlayerMask & BothPlayersCompleteMask) != BothPlayersCompleteMask)
	{
		return;
	}

	// Nothing may move until both locked selections have been revalidated against
	// the original eligible snapshots and current private hands. If an unexpected
	// server-side mutation invalidated one selection, reopen only that player's
	// choice rather than applying a partial mulligan or locking the match.
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		if (!PendingMulliganChoices.IsValidIndex(PlayerIndex))
		{
			return;
		}

		FTCGPendingMulliganChoice& PendingChoice = PendingMulliganChoices[PlayerIndex];
		TSet<FGuid> UniqueSelectedIds;
		bool bSelectionStillValid = PendingChoice.PlayerIndex == PlayerIndex;
		for (const FGuid& SelectedCardInstanceId : PendingChoice.SelectedCardInstanceIds)
		{
			const FTCGCardInstance* SelectedCard = FindCardInstance(SelectedCardInstanceId);
			if (!SelectedCardInstanceId.IsValid()
				|| UniqueSelectedIds.Contains(SelectedCardInstanceId)
				|| !PendingChoice.EligibleCardInstanceIds.Contains(SelectedCardInstanceId)
				|| !SelectedCard
				|| SelectedCard->OwnerPlayerIndex != PlayerIndex
				|| SelectedCard->Location != ETCGCardLocation::Hand)
			{
				bSelectionStillValid = false;
				break;
			}
			UniqueSelectedIds.Add(SelectedCardInstanceId);
		}

		if (!bSelectionStillValid)
		{
			PendingChoice.Reset();
			PendingChoice.bIsPending = true;
			PendingChoice.PlayerIndex = PlayerIndex;
			TArray<FTCGCardInstance> CurrentHand;
			GetCardsInHand(PlayerIndex, CurrentHand);
			for (const FTCGCardInstance& HandCard : CurrentHand)
			{
				PendingChoice.EligibleCardInstanceIds.Add(HandCard.CardInstanceId);
			}
			MulliganCompletedPlayerMask &= static_cast<uint8>(~(1u << PlayerIndex));
			ForceNetUpdate();
			PushPendingChoicePresentationToClients();
			return;
		}
	}

	// Commit both players' returns before either replacement draw. Reverse each
	// submitted list so its order is preserved from the physical bottom upward.
	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		const TArray<FGuid>& SelectedCardInstanceIds =
			PendingMulliganChoices[PlayerIndex].SelectedCardInstanceIds;
		for (int32 ChosenIndex = SelectedCardInstanceIds.Num() - 1;
			ChosenIndex >= 0;
			--ChosenIndex)
		{
			const bool bMoved = MoveCardToBottomOfDeck(
				SelectedCardInstanceIds[ChosenIndex],
				ETCGCardMoveReason::Mulligan);
			ensureMsgf(bMoved, TEXT("Revalidated mulligan card failed to move"));
		}
	}

	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		const int32 ReplacementCount =
			PendingMulliganChoices[PlayerIndex].SelectedCardInstanceIds.Num();
		const int32 DrawnCount = DrawCards(
			PlayerIndex,
			ReplacementCount,
			ETCGDrawPresentationReason::Mulligan);
		ensureMsgf(
			DrawnCount == ReplacementCount,
			TEXT("Mulligan must replace every returned card: Player=%d Returned=%d Drawn=%d"),
			PlayerIndex,
			ReplacementCount,
			DrawnCount);
	}

	for (FTCGPendingMulliganChoice& PendingChoice : PendingMulliganChoices)
	{
		PendingChoice.Reset();
	}
	bOpeningMulliganActive = false;
	bOpeningMulliganQueued = false;
	ForceNetUpdate();
	PushPendingChoicePresentationToClients();

	// Return-to-deck and replacement-draw cues register on the common authority
	// presentation clock. DUEL cannot overtake either player's last visible card.
	const float RemainingPresentationHoldSeconds = GetRemainingEffectPresentationHoldSeconds();
	if (UWorld* World = GetWorld(); World && RemainingPresentationHoldSeconds > KINDA_SMALL_NUMBER)
	{
		GetWorldTimerManager().SetTimer(
			RoundDrawTransitionTimerHandle,
			this,
			&ATCG_GameState::BeginOpeningDuelPresentation,
			RemainingPresentationHoldSeconds,
			false);
		return;
	}

	BeginOpeningDuelPresentation();
}

void ATCG_GameState::BeginOpeningDuelPresentation()
{
	if (!HasAuthority()
		|| IsMatchOver()
		|| CurrentPhase != ETCGMatchPhase::RoundStart
		|| bOpeningMulliganActive
		|| HasAnyPendingMulliganChoice())
	{
		return;
	}

	constexpr float DuelPresentationSeconds = 2.0f;
	NotifyMatchActionPresentation(
		NSLOCTEXT("TCGMatchPresentation", "OpeningDuel", "DUEL"),
		FText::GetEmpty(),
		DuelPresentationSeconds,
		true,
		true);

	if (UWorld* World = GetWorld())
	{
		GetWorldTimerManager().SetTimer(
			RoundDrawTransitionTimerHandle,
			this,
			&ATCG_GameState::CompleteLiveRoundDrawPhase,
			DuelPresentationSeconds,
			false);
		return;
	}

	CompleteLiveRoundDrawPhase();
}

void ATCG_GameState::CompletePlacementTurnDraw()
{
	if (!HasAuthority() || IsMatchOver() || CurrentPhase != ETCGMatchPhase::Placement)
	{
		bPlacementTurnDrawPending = false;
		return;
	}

	bPlacementTurnDrawPending = false;
	SetCurrentTurnPlayer(GetPlacementStepPlayer());
	ForceNetUpdate();
	PrepareLivePlacementStep();
}

bool ATCG_GameState::ContinueLiveMatchAfterPlacement()
{
	if (bPlacementTransitionPending)
	{
		return true;
	}

	if (!HasAuthority() || IsMatchOver() || HasAnyPendingEffectChoice())
	{
		return false;
	}

	if (CurrentPhase == ETCGMatchPhase::Placement)
	{
		return PrepareLivePlacementStep();
	}

	return false;
}

bool ATCG_GameState::PrepareLivePlacementStep()
{
	if (!HasAuthority() || IsMatchOver())
	{
		return false;
	}

	while (CurrentPhase == ETCGMatchPhase::Placement && !IsPlacementPhaseComplete())
	{
		if (HasAnyPendingEffectChoice())
		{
			return false;
		}

		const int32 PlayerIndex = GetPlacementStepPlayer();
		if (LastPlacementTurnDrawStepIndex != PlacementStepIndex)
		{
			// Aether belongs to the placement turn itself, so grant it before its
			// mandatory draw begins. The draw-step serial prevents timer/re-entry
			// paths from granting a second amount for the same turn.
			RefreshAetherForPlacementTurn(PlayerIndex);
			LastPlacementTurnDrawStepIndex = PlacementStepIndex;
			bPlacementTurnDrawPending = true;
			SetCurrentTurnPlayer(INDEX_NONE);
			const int32 DrawnCount = DrawCards(
				PlayerIndex,
				FMath::Max(0, CardsDrawnPerPlayerAtRoundStart),
				ETCGDrawPresentationReason::PlacementTurn);
			ForceNetUpdate();

			UE_LOG(LogTemp, Display,
				TEXT("TCG Live: Placement turn draw R%d Step=%d P%d Drawn=%d"),
				RoundNumber,
				PlacementStepIndex + 1,
				PlayerIndex,
				DrawnCount);

			const float DrawHoldSeconds = FMath::Max(0.0f, RoundDrawPhasePresentationSeconds)
				+ (DrawnCount > 0
					? TCGPresentationTiming::CardToHandApexSlowdownSeconds
					: 0.0f);
			if (UWorld* World = GetWorld(); World && DrawHoldSeconds > 0.0f)
			{
				GetWorldTimerManager().SetTimer(
					RoundDrawTransitionTimerHandle,
					this,
					&ATCG_GameState::CompletePlacementTurnDraw,
					DrawHoldSeconds,
					false);
				return true;
			}

			CompletePlacementTurnDraw();
			return true;
		}

		if (bPlacementTurnDrawPending)
		{
			return true;
		}

		SetCurrentTurnPlayer(PlayerIndex);
		bLiveBattleSequenceActive = true;
		BattleStepIndex = 0;
		SelectedBattleAttackerCardInstanceId.Invalidate();
		CardsThatAttackedThisBattle.Reset();
		CardsThatUsedAdditionalAttackThisBattle.Reset();
		FieldCardsSentToGraveyardDuringBattle[0] = 0;
		FieldCardsSentToGraveyardDuringBattle[1] = 0;
		PrepareCurrentBattleSelection();
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Live: Action turn ready R%d Turn=%d P%d"),
			RoundNumber,
			ActionTurnSerial,
			PlayerIndex);
		return true;
	}

	return false;
}

bool ATCG_GameState::ResolveLiveBattleAndAdvanceRound()
{
	if (!HasAuthority() || IsMatchOver() || CurrentPhase != ETCGMatchPhase::Battle || HasAnyPendingEffectChoice())
	{
		return false;
	}

	// The Battle Phase is one automatic sweep owned by the player whose placement
	// turn would be next. With the current alternating Main Phase this is Player 0;
	// deriving it from the placement order keeps the battle owner correct if that
	// order is later rotated between rounds.
	SetCurrentTurnPlayer(GetPlacementStepPlayer());
	UE_LOG(LogTemp, Warning, TEXT("TCG Live: Battle phase started R%d"), RoundNumber);

	bLiveBattleSequenceActive = true;
	BattleStepIndex = 0;
	BattleSelectionStage = ETCGBattleSelectionStage::None;
	SelectedBattleAttackerCardInstanceId.Invalidate();
	BattleEligibleCardInstanceIds.Reset();
	CardsThatAttackedThisBattle.Reset();
	CardsThatUsedAdditionalAttackThisBattle.Reset();
	FieldCardsSentToGraveyardDuringBattle[0] = 0;
	FieldCardsSentToGraveyardDuringBattle[1] = 0;
	CaptureBattleParticipants();
	PendingLiveBattleEvent = FTCGBattlePresentationEvent();
	PendingLiveBattleResultCue = FText::GetEmpty();
	ForceNetUpdate();
	RefreshBattleSelectionClients();

	GetWorldTimerManager().SetTimer(
		LiveBattleSequenceTimerHandle,
		this,
		&ATCG_GameState::AdvanceLiveBattleSequence,
		FMath::Max(0.01f, BattlePresentationLeadInSeconds),
		false);
	return true;
}

void ATCG_GameState::MarkBattleDeclarationPausedBeforeComparison()
{
	bBattleDeclarationPausedBeforeComparison = true;
}

void ATCG_GameState::BeginBattleDestructionReplacementSequence()
{
	BattleReplacementAttemptedCards.Reset();
	BattleReplacementResults.Reset();
	ActiveBattleReplacementCardInstanceId.Invalidate();
	bActiveBattleReplacementAttempt = false;
	bActiveBattleReplacementPrevented = false;
}

void ATCG_GameState::BeginBattleDeclarationContext(
	const FGuid& AttackerCardInstanceId,
	const FGuid& DefenderCardInstanceId)
{
	ActiveBattleAttackerCardInstanceId = AttackerCardInstanceId;
	ActiveBattleDefenderCardInstanceId = DefenderCardInstanceId;
	bRetaliationPreventedForActiveBattleDeclaration = false;
	bActiveBattleDeclarationNegated = false;
	bActiveBattleDamageLocked = false;
	LockedActiveBattleAttackerDamage = 0;
	LockedActiveBattleDefenderRetaliationDamage = 0;
	LockedActiveBattleAttackerDefenseBeforeDamage = 0;
	LockedActiveBattleDefenderDefenseBeforeDamage = 0;
}

void ATCG_GameState::EndBattleDeclarationContext()
{
	ActiveBattleAttackerCardInstanceId.Invalidate();
	ActiveBattleDefenderCardInstanceId.Invalidate();
	bRetaliationPreventedForActiveBattleDeclaration = false;
	bActiveBattleDeclarationNegated = false;
	bActiveBattleDamageLocked = false;
	LockedActiveBattleAttackerDamage = 0;
	LockedActiveBattleDefenderRetaliationDamage = 0;
	LockedActiveBattleAttackerDefenseBeforeDamage = 0;
	LockedActiveBattleDefenderDefenseBeforeDamage = 0;
}

bool ATCG_GameState::IsActiveBattleDeclaration(
	const FGuid& AttackerCardInstanceId,
	const FGuid& DefenderCardInstanceId) const
{
	return (CurrentPhase == ETCGMatchPhase::Placement
			|| CurrentPhase == ETCGMatchPhase::Battle)
		&& AttackerCardInstanceId.IsValid()
		&& DefenderCardInstanceId.IsValid()
		&& ActiveBattleAttackerCardInstanceId == AttackerCardInstanceId
		&& ActiveBattleDefenderCardInstanceId == DefenderCardInstanceId;
}

bool ATCG_GameState::IsAttackDeclarationInProgress() const
{
	return (PendingLiveBattleEvent.AttackerCardInstanceId.IsValid()
			&& PendingLiveBattleEvent.DefenderCardInstanceId.IsValid())
		|| (ActiveBattleAttackerCardInstanceId.IsValid()
			&& ActiveBattleDefenderCardInstanceId.IsValid());
}

bool ATCG_GameState::PreventRetaliationForActiveBattleDeclaration(
	const FGuid& AttackerCardInstanceId,
	const FGuid& DefenderCardInstanceId)
{
	if (!HasAuthority()
		|| !IsActiveBattleDeclaration(
			AttackerCardInstanceId,
			DefenderCardInstanceId))
	{
		return false;
	}

	bRetaliationPreventedForActiveBattleDeclaration = true;
	return true;
}

bool ATCG_GameState::IsRetaliationPreventedForActiveBattleDeclaration() const
{
	return bRetaliationPreventedForActiveBattleDeclaration
		&& IsActiveBattleDeclaration(
			ActiveBattleAttackerCardInstanceId,
			ActiveBattleDefenderCardInstanceId);
}

bool ATCG_GameState::NegateActiveBattleDeclaration(
	const FGuid& AttackerCardInstanceId,
	const FGuid& DefenderCardInstanceId)
{
	if (!HasAuthority()
		|| !IsActiveBattleDeclaration(
			AttackerCardInstanceId,
			DefenderCardInstanceId))
	{
		return false;
	}

	bActiveBattleDeclarationNegated = true;
	bActiveBattleDamageLocked = false;
	return true;
}

bool ATCG_GameState::IsActiveBattleDeclarationNegated() const
{
	return bActiveBattleDeclarationNegated
		&& IsActiveBattleDeclaration(
			ActiveBattleAttackerCardInstanceId,
			ActiveBattleDefenderCardInstanceId);
}

void ATCG_GameState::LockActiveBattleDamage(
	const int32 AttackerDamage,
	const int32 DefenderRetaliationDamage,
	const int32 AttackerDefenseBeforeDamage,
	const int32 DefenderDefenseBeforeDamage)
{
	if (!HasAuthority()
		|| !IsActiveBattleDeclaration(
			ActiveBattleAttackerCardInstanceId,
			ActiveBattleDefenderCardInstanceId))
	{
		return;
	}

	LockedActiveBattleAttackerDamage = FMath::Max(0, AttackerDamage);
	LockedActiveBattleDefenderRetaliationDamage =
		FMath::Max(0, DefenderRetaliationDamage);
	LockedActiveBattleAttackerDefenseBeforeDamage =
		FMath::Max(0, AttackerDefenseBeforeDamage);
	LockedActiveBattleDefenderDefenseBeforeDamage =
		FMath::Max(0, DefenderDefenseBeforeDamage);
	bActiveBattleDamageLocked = true;
}

bool ATCG_GameState::GetLockedActiveBattleDamage(
	int32& OutAttackerDamage,
	int32& OutDefenderRetaliationDamage,
	int32& OutAttackerDefenseBeforeDamage,
	int32& OutDefenderDefenseBeforeDamage) const
{
	if (!bActiveBattleDamageLocked
		|| !IsActiveBattleDeclaration(
			ActiveBattleAttackerCardInstanceId,
			ActiveBattleDefenderCardInstanceId))
	{
		return false;
	}

	OutAttackerDamage = LockedActiveBattleAttackerDamage;
	OutDefenderRetaliationDamage =
		LockedActiveBattleDefenderRetaliationDamage;
	OutAttackerDefenseBeforeDamage =
		LockedActiveBattleAttackerDefenseBeforeDamage;
	OutDefenderDefenseBeforeDamage =
		LockedActiveBattleDefenderDefenseBeforeDamage;
	return true;
}

void ATCG_GameState::FinalizeActiveBattleDestructionReplacementAttempt()
{
	if (!bActiveBattleReplacementAttempt
		|| !ActiveBattleReplacementCardInstanceId.IsValid())
	{
		return;
	}

	BattleReplacementResults.Add(
		ActiveBattleReplacementCardInstanceId,
		bActiveBattleReplacementPrevented);
	ActiveBattleReplacementCardInstanceId.Invalidate();
	bActiveBattleReplacementAttempt = false;
	bActiveBattleReplacementPrevented = false;
}

bool ATCG_GameState::ConsumeBattleDeclarationComparisonResume()
{
	const bool bWasPaused = bBattleDeclarationPausedBeforeComparison;
	bBattleDeclarationPausedBeforeComparison = false;
	return bWasPaused;
}

void ATCG_GameState::AdvanceLiveBattleSequence()
{
	if (!HasAuthority()
		|| !bLiveBattleSequenceActive
		|| (CurrentPhase != ETCGMatchPhase::Placement
			&& CurrentPhase != ETCGMatchPhase::Battle))
	{
		return;
	}

	// Effect activations are gameplay-synchronous but presentation-serialised. Do
	// not let the next declaration or the phase finish overtake a queued focus cue.
	const float RemainingEffectHoldSeconds = GetRemainingEffectPresentationHoldSeconds();
	if (RemainingEffectHoldSeconds > KINDA_SMALL_NUMBER)
	{
		GetWorldTimerManager().SetTimer(
			LiveBattleSequenceTimerHandle,
			this,
			&ATCG_GameState::AdvanceLiveBattleSequence,
			RemainingEffectHoldSeconds,
			false);
		return;
	}

	// A declaration remains authoritative until its animation, effects, choices,
	// and result beat have all completed. Never open the next input window early.
	if (PendingLiveBattleEvent.AttackerCardInstanceId.IsValid())
	{
		return;
	}
	if (CurrentPhase == ETCGMatchPhase::Placement)
	{
		// In the unified Main Phase the presentation lock belongs only to this one
		// declaration. Release it after the result beat so hand play, another attack,
		// and End Turn all become available again.
		NotifyBattlePresentationFinished();
		PrepareCurrentBattleSelection();
		return;
	}

	PrepareCurrentBattleSelection();
}

void ATCG_GameState::ResolveCurrentLiveBattleDeclaration()
{
	if (!HasAuthority()
		|| !bLiveBattleSequenceActive
		|| (CurrentPhase != ETCGMatchPhase::Placement
			&& CurrentPhase != ETCGMatchPhase::Battle))
	{
		return;
	}

	const FTCGBattlePresentationEvent ResolvedEvent = PendingLiveBattleEvent;
	const FTCGCardInstance* AttackerBeforeResolution = FindCardInstance(
		ResolvedEvent.AttackerCardInstanceId);
	const FTCGCardInstance* DefenderBeforeResolution = FindCardInstance(
		ResolvedEvent.DefenderCardInstanceId);
	const int32 AttackerDefenseBeforeResolution =
		AttackerBeforeResolution
		&& AttackerBeforeResolution->Location == ETCGCardLocation::Board
			? AttackerBeforeResolution->CurrentDefense
			: INDEX_NONE;
	const int32 DefenderDefenseBeforeResolution =
		DefenderBeforeResolution
		&& DefenderBeforeResolution->Location == ETCGCardLocation::Board
			? DefenderBeforeResolution->CurrentDefense
			: INDEX_NONE;
	const bool bResolved = UTCG_BattleResolver::ResolveBattleDeclaration(this, ResolvedEvent);
	auto DidVisibleDefenseChange = [this](
		const FGuid& CardInstanceId,
		const int32 DefenseBeforeResolution)
	{
		if (DefenseBeforeResolution == INDEX_NONE)
		{
			return false;
		}

		const FTCGCardInstance* CardAfterResolution = FindCardInstance(CardInstanceId);
		const FTCGCardInstance* TopCardAfterResolution =
			CardAfterResolution
			&& CardAfterResolution->Location == ETCGCardLocation::Board
			&& CardAfterResolution->StackId.IsValid()
				? FindTopCardInStack(CardAfterResolution->StackId)
				: nullptr;
		return CardAfterResolution
			&& TopCardAfterResolution
			&& TopCardAfterResolution->CardInstanceId == CardInstanceId
			&& CardAfterResolution->CurrentDefense != DefenseBeforeResolution;
	};
	if (DidVisibleDefenseChange(
			ResolvedEvent.AttackerCardInstanceId,
			AttackerDefenseBeforeResolution)
		|| DidVisibleDefenseChange(
			ResolvedEvent.DefenderCardInstanceId,
			DefenderDefenseBeforeResolution))
	{
		// Retaliation and ordinary battle damage resolve simultaneously, so both
		// DEF pulses share one non-additive authority presentation window.
		RegisterConcurrentEffectPresentationHold(
			TCGPresentationTiming::StatChangePulseDurationSeconds);
	}
	ForceNetUpdate();
	if (HasAnyPendingEffectChoice() && bBattleDeclarationPausedBeforeComparison)
	{
		return;
	}

	bPendingLiveBattleResolved = bResolved;
	RefreshPendingLiveBattleResultCue(bResolved);
	if (HasAnyPendingEffectChoice())
	{
		bBattleDeclarationResultPendingAfterChoice = true;
		return;
	}

	const float RemainingEffectHoldSeconds = GetRemainingEffectPresentationHoldSeconds();
	if (RemainingEffectHoldSeconds > KINDA_SMALL_NUMBER)
	{
		GetWorldTimerManager().SetTimer(
			LiveBattleSequenceTimerHandle,
			this,
			&ATCG_GameState::CompleteCurrentLiveBattleDeclarationPresentation,
			RemainingEffectHoldSeconds,
			false);
		return;
	}

	CompleteCurrentLiveBattleDeclarationPresentation();
}

void ATCG_GameState::RefreshPendingLiveBattleResultCue(bool bResolved)
{
	const FTCGBattlePresentationEvent& ResolvedEvent = PendingLiveBattleEvent;
	auto GetResolvedCardName = [this](const FGuid& CardInstanceId)
	{
		const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
		const UTCG_CardDefinition* Definition = Card ? FindDebugCardDefinitionById(Card->CardDefinitionId) : nullptr;
		if (Definition && !Definition->DisplayName.IsEmpty())
		{
			return Definition->DisplayName.ToString();
		}
		return Card ? Card->CardDefinitionId.ToString() : FString(TEXT("UNIT"));
	};

	auto GetResultLocationName = [](const FTCGCardInstance* Card)
	{
		if (!Card) return FString(TEXT("LEFT PLAY"));
		switch (Card->Location)
		{
		case ETCGCardLocation::Graveyard: return FString(TEXT("GRAVEYARD"));
		case ETCGCardLocation::Banish: return FString(TEXT("BANISHED"));
		case ETCGCardLocation::Hand: return FString(TEXT("HAND"));
		case ETCGCardLocation::Deck: return FString(TEXT("DECK"));
		default: return FString(TEXT("LEFT PLAY"));
		}
	};

	const FTCGCardInstance* AttackerAfter = FindCardInstance(ResolvedEvent.AttackerCardInstanceId);
	const FTCGCardInstance* DefenderAfter = FindCardInstance(ResolvedEvent.DefenderCardInstanceId);
	const bool bAttackerStayed = AttackerAfter && AttackerAfter->Location == ETCGCardLocation::Board;
	const bool bDefenderStayed = DefenderAfter && DefenderAfter->Location == ETCGCardLocation::Board;

	FString ResultText;
	if (!bResolved)
	{
		ResultText = TEXT("ATTACK FIZZLED");
	}
	else if (!bAttackerStayed && !bDefenderStayed)
	{
		ResultText = TEXT("BOTH UNITS LEAVE THE FIELD");
	}
	else if (!bAttackerStayed)
	{
		ResultText = FString::Printf(TEXT("%s  ->  %s"), *GetResolvedCardName(ResolvedEvent.AttackerCardInstanceId), *GetResultLocationName(AttackerAfter));
	}
	else if (!bDefenderStayed)
	{
		ResultText = FString::Printf(TEXT("%s  ->  %s"), *GetResolvedCardName(ResolvedEvent.DefenderCardInstanceId), *GetResultLocationName(DefenderAfter));
	}
	else
	{
		ResultText = FString::Printf(
			TEXT("%s DEF %d  |  %s DEF %d"),
			*GetResolvedCardName(ResolvedEvent.AttackerCardInstanceId),
			FMath::Max(0, AttackerAfter->CurrentDefense),
			*GetResolvedCardName(ResolvedEvent.DefenderCardInstanceId),
			FMath::Max(0, DefenderAfter->CurrentDefense));
	}

	PendingLiveBattleResultCue = FText::FromString(ResultText);
}

void ATCG_GameState::CompleteCurrentLiveBattleDeclarationPresentation()
{
	if (!HasAuthority()
		|| !bLiveBattleSequenceActive
		|| (CurrentPhase != ETCGMatchPhase::Placement
			&& CurrentPhase != ETCGMatchPhase::Battle))
	{
		return;
	}

	// Nested/direct effect paths can extend the hold after this timer was armed.
	const float RemainingEffectHoldSeconds = GetRemainingEffectPresentationHoldSeconds();
	if (RemainingEffectHoldSeconds > KINDA_SMALL_NUMBER)
	{
		GetWorldTimerManager().SetTimer(
			LiveBattleSequenceTimerHandle,
			this,
			&ATCG_GameState::CompleteCurrentLiveBattleDeclarationPresentation,
			RemainingEffectHoldSeconds,
			false);
		return;
	}

	NotifyBattleResolutionStep(PendingLiveBattleResultCue);
	PendingLiveBattleResultCue = FText::GetEmpty();
	bPendingLiveBattleResolved = false;
	PendingLiveBattleEvent = FTCGBattlePresentationEvent();
	BattleStepIndex++;

	if (HasAnyPendingEffectChoice())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Live: Battle sequence paused for card choice R%d AttackStep=%d"),
			RoundNumber,
			BattleStepIndex);
		return;
	}

	if (CurrentPhase == ETCGMatchPhase::Placement)
	{
		// A declaration is one action inside the still-open Main Phase. Restore
		// attacker selection after the result beat; playing cards remains legal too.
		GetWorldTimerManager().SetTimer(
			LiveBattleSequenceTimerHandle,
			this,
			&ATCG_GameState::AdvanceLiveBattleSequence,
			FMath::Max(0.01f, BattleResultPauseSeconds),
			false);
		return;
	}

	GetWorldTimerManager().SetTimer(
		LiveBattleSequenceTimerHandle,
		this,
		&ATCG_GameState::AdvanceLiveBattleSequence,
		FMath::Max(0.01f, BattleResultPauseSeconds),
		false);
}

void ATCG_GameState::FinishLiveBattleSequence()
{
	if (!HasAuthority() || !bLiveBattleSequenceActive)
	{
		return;
	}

	bLiveBattleSequenceActive = false;
	BattleSelectionStage = ETCGBattleSelectionStage::None;
	SelectedBattleAttackerCardInstanceId.Invalidate();
	BattleEligibleCardInstanceIds.Reset();
	Player0BattleParticipantCardInstanceIds.Reset();
	Player1BattleParticipantCardInstanceIds.Reset();
	CardsThatAttackedThisBattle.Reset();
	CardsThatUsedAdditionalAttackThisBattle.Reset();
	PendingLiveBattleEvent = FTCGBattlePresentationEvent();
	PendingLiveBattleResultCue = FText::GetEmpty();

	SetCurrentTurnPlayer(INDEX_NONE);
	SetPhase(ETCGMatchPhase::RoundEnd);
	ForceNetUpdate();
	RefreshBattleSelectionClients();
	ResolveEndPhaseEffects();
	if (HasAnyPendingEffectChoice())
	{
		// The choice submission resumes this effect chain. The next round remains
		// safely parked in End Phase until the authoritative choice is complete.
		return;
	}
	CompleteEndPhaseTransition();
}

void ATCG_GameState::CompleteEndPhaseTransition()
{
	if (!HasAuthority() || IsMatchOver() || CurrentPhase != ETCGMatchPhase::RoundEnd)
	{
		return;
	}
	if (!ResolvePendingEndPhaseWardAssessment())
	{
		// End Phase is still resolving, or the Ward break opened its mandatory
		// Extra Deck reward choice. ResumeLiveFlowAfterEffectChoice re-enters this
		// gate only after that work has genuinely settled.
		return;
	}
	if (IsWardBreakPresentationAwaitingClientStart())
	{
		GetWorldTimerManager().SetTimer(
			RoundEndTransitionTimerHandle,
			this,
			&ATCG_GameState::CompleteEndPhaseTransition,
			0.05f,
			false);
		return;
	}

	// End-phase effects may have completed authoritatively while their final card
	// focus is still visible. Keep the result/next-round transition behind that
	// hold so the UI never skips over the activation that just resolved.
	const float RemainingEffectHoldSeconds = GetRemainingEffectPresentationHoldSeconds();
	if (RemainingEffectHoldSeconds > KINDA_SMALL_NUMBER)
	{
		GetWorldTimerManager().SetTimer(
			RoundEndTransitionTimerHandle,
			this,
			&ATCG_GameState::CompleteEndPhaseTransition,
			RemainingEffectHoldSeconds,
			false);
		return;
	}
	if (!BeginPendingWardBreakRewardAfterPresentation())
	{
		return;
	}
	UE_LOG(LogTemp, Warning,
		TEXT("TCG Live: End phase finished R%d Result=%s"),
		RoundNumber,
		GetTCGMatchResultDebugName(MatchResult));

	ForceNetUpdate();
	NotifyBattlePresentationFinished();
	GetWorldTimerManager().SetTimer(
		RoundEndTransitionTimerHandle,
		this,
		&ATCG_GameState::BeginNextLiveRoundAfterEndPhase,
		FMath::Max(0.25f, RoundEndPresentationSeconds),
		false);
}

bool ATCG_GameState::ResolvePendingEndPhaseWardAssessment()
{
	if (!HasAuthority()
		|| IsMatchOver()
		|| CurrentPhase != ETCGMatchPhase::RoundEnd)
	{
		return false;
	}

	// A chain can be authoritatively between links without currently exposing a
	// player choice. Treat the resolver as idle only when every nesting/deferred
	// queue is empty as well; otherwise a transient empty field could incorrectly
	// break Ward before a later End Phase response restores or replaces a Unit.
	if (HasAnyPendingEffectChoice()
		|| bHasSuspendedEffectResolution
		|| EffectChainResolutionDepth != 0
		|| !DeferredEffectChains.IsEmpty())
	{
		return false;
	}

	// End Phase effects, Burn, resulting deaths, and their presentation all finish
	// before Ward is assessed. Damage remains on surviving Units until explicitly
	// healed, so there is no End Phase DEF restoration stage.
	const float RemainingPresentationSeconds =
		GetRemainingEffectPresentationHoldSeconds();
	if (RemainingPresentationSeconds > KINDA_SMALL_NUMBER
		&& GetWorld())
	{
		GetWorldTimerManager().SetTimer(
			RoundEndTransitionTimerHandle,
			this,
			&ATCG_GameState::CompleteEndPhaseTransition,
			RemainingPresentationSeconds,
			false);
		return false;
	}

	if (!IsValidPlayerIndex(PendingEndPhaseWardEndingPlayerIndex))
	{
		return true;
	}

	// Consume before invoking the assessment because a Ward break can open an
	// Extra Deck choice whose submission re-enters the End Phase transition.
	// The per-round, per-ending-player record remains the second once-only guard.
	const int32 EndingPlayerIndex = PendingEndPhaseWardEndingPlayerIndex;
	PendingEndPhaseWardEndingPlayerIndex = INDEX_NONE;
	ApplyEmptyBoardWardLossAfterTurn(EndingPlayerIndex, true);

	return !IsMatchOver()
		&& !HasAnyPendingEffectChoice()
		&& !bHasSuspendedEffectResolution
		&& EffectChainResolutionDepth == 0
		&& DeferredEffectChains.IsEmpty();
}

void ATCG_GameState::BeginNextLiveRoundAfterEndPhase()
{
	if (!HasAuthority() || IsMatchOver() || CurrentPhase != ETCGMatchPhase::RoundEnd)
	{
		return;
	}

	RoundNumber++;
	CardsDestroyedByBattleThisRound.Reset();
	ClearExpiredTemporaryAttackBoosts();
	BeginLiveRoundPlacement();
	ForceNetUpdate();

	// The round-end dwell deliberately separates the authoritative transition from
	// the next placement step. Wake each HUD after the new state and its draw cue
	// have been issued so the center strip cannot remain visually stuck on END.
	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
			{
				Controller->ClientRefreshMatchHUD();
			}
		}
	}
}

void ATCG_GameState::NotifyBattlePresentationStarted(const FTCGBattlePresentationEvent& Event) const
{
	if (!GetWorld()) return;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientPlayBattlePresentation(Event);
		}
	}
}

void ATCG_GameState::NotifyBattleResolutionStep(const FText& ResultCue) const
{
	if (!GetWorld()) return;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientApplyBattleResolutionStep(ResultCue);
		}
	}
}

void ATCG_GameState::NotifyBattlePresentationFinished() const
{
	if (!GetWorld()) return;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientFinishBattlePresentation();
		}
	}
}

void ATCG_GameState::NotifyMatchActionPresentation(
	const FText& Heading,
	const FText& Detail,
	const float DurationSeconds,
	const bool bGold,
	const bool bReplaceQueue)
{
	if (!GetWorld())
	{
		return;
	}

	// Match-wide cues such as WARD BROKEN are gameplay presentations too. They
	// run independently of card/effect queues, so extend (rather than append to)
	// the authority barrier until this cue has finished.
	RegisterConcurrentEffectPresentationHold(DurationSeconds);

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientQueueMatchActionPresentation(
				Heading,
				Detail,
				DurationSeconds,
				bGold,
				bReplaceQueue);
		}
	}
}

void ATCG_GameState::NotifyWardBreakPresentation(
	const int32 DamagedPlayerIndex,
	const FText& Heading,
	const FText& Detail,
	const bool bReplaceQueue)
{
	if (!GetWorld() || !IsValidPlayerIndex(DamagedPlayerIndex))
	{
		return;
	}

	const float DurationSeconds = TCGPresentationTiming::WardBreakPresentationDurationSeconds;
	const int32 PresentationSerial = NextWardBreakPresentationSerial++;
	ActiveWardBreakPresentationSerial = PresentationSerial;
	ActiveWardBreakPresentationDurationSeconds = DurationSeconds;
	WardBreakControllersPendingStart.Reset();

	TArray<ATCG_PlayerController*> Controllers;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controllers.Add(Controller);
			const ATCG_PlayerState* PlayerState = Controller->GetPlayerState<ATCG_PlayerState>();
			if (PlayerState && IsValidPlayerIndex(PlayerState->PlayerIndex))
			{
				WardBreakControllersPendingStart.Add(Controller);
			}
		}
	}

	// Automation/server-only worlds have no owner client to acknowledge. Preserve
	// the same presentation duration without creating an unfulfillable barrier.
	if (WardBreakControllersPendingStart.IsEmpty())
	{
		ActiveWardBreakPresentationSerial = INDEX_NONE;
		ActiveWardBreakPresentationDurationSeconds = 0.0f;
		RegisterConcurrentEffectPresentationHold(DurationSeconds);
	}

	for (ATCG_PlayerController* Controller : Controllers)
	{
		Controller->ClientQueueWardBreakPresentation(
			PresentationSerial,
			DamagedPlayerIndex,
			Heading,
			Detail,
			DurationSeconds,
			bReplaceQueue);
	}
}

void ATCG_GameState::NotifyWardBreakPresentationStarted(
	ATCG_PlayerController* Controller,
	const int32 PresentationSerial)
{
	if (!HasAuthority()
		|| !Controller
		|| PresentationSerial != ActiveWardBreakPresentationSerial)
	{
		return;
	}

	WardBreakControllersPendingStart.Remove(Controller);
	if (!WardBreakControllersPendingStart.IsEmpty())
	{
		return;
	}

	const float DurationSeconds = ActiveWardBreakPresentationDurationSeconds;
	ActiveWardBreakPresentationSerial = INDEX_NONE;
	ActiveWardBreakPresentationDurationSeconds = 0.0f;
	RegisterConcurrentEffectPresentationHold(DurationSeconds);
}

bool ATCG_GameState::IsWardBreakPresentationAwaitingClientStart()
{
	if (ActiveWardBreakPresentationSerial == INDEX_NONE)
	{
		return false;
	}

	for (auto It = WardBreakControllersPendingStart.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	if (!WardBreakControllersPendingStart.IsEmpty())
	{
		return true;
	}

	const float DurationSeconds = ActiveWardBreakPresentationDurationSeconds;
	ActiveWardBreakPresentationSerial = INDEX_NONE;
	ActiveWardBreakPresentationDurationSeconds = 0.0f;
	RegisterConcurrentEffectPresentationHold(DurationSeconds);
	return false;
}

bool ATCG_GameState::BeginPendingWardBreakRewardAfterPresentation()
{
	if (!IsValidPlayerIndex(PendingWardBreakRewardPlayerIndex))
	{
		PendingWardBreakRewardPlayerIndex = INDEX_NONE;
		return true;
	}
	if (HasAnyPendingEffectChoice())
	{
		return false;
	}

	const int32 RewardPlayerIndex = PendingWardBreakRewardPlayerIndex;
	PendingWardBreakRewardPlayerIndex = INDEX_NONE;
	return !BeginExtraDeckToHandChoice(RewardPlayerIndex);
}

void ATCG_GameState::NotifyCardMovementPresentation(
	const FTCGCardInstance& Before,
	const FTCGCardInstance& After,
	const ETCGCardMoveReason MoveReason,
	const ETCGCardTravelStyle ExplicitStyle)
{
	if (!HasAuthority()
		|| !GetWorld()
		|| !Before.CardInstanceId.IsValid()
		|| Before.CardInstanceId != After.CardInstanceId)
	{
		return;
	}

	auto IsPublicLocation = [](const ETCGCardLocation Location)
	{
		return Location == ETCGCardLocation::Board
			|| Location == ETCGCardLocation::Graveyard
			|| Location == ETCGCardLocation::Banish;
	};

	auto InferTravelStyle = [](const FTCGCardInstance& Source, const FTCGCardInstance& Destination)
	{
		if (Destination.Location == ETCGCardLocation::Board)
		{
			if (Source.Location == ETCGCardLocation::Graveyard
				|| Source.Location == ETCGCardLocation::Banish)
			{
				return ETCGCardTravelStyle::Revive;
			}
			if (Source.Location == ETCGCardLocation::Board)
			{
				return ETCGCardTravelStyle::Attach;
			}
			return ETCGCardTravelStyle::Play;
		}
		if (Destination.Location == ETCGCardLocation::Graveyard)
		{
			if (Source.Location == ETCGCardLocation::Deck)
			{
				return ETCGCardTravelStyle::Mill;
			}
			if (Source.Location == ETCGCardLocation::Hand)
			{
				return ETCGCardTravelStyle::Discard;
			}
			if (Source.Location == ETCGCardLocation::Board)
			{
				return ETCGCardTravelStyle::Destroyed;
			}
		}
		if (Destination.Location == ETCGCardLocation::Banish)
		{
			return ETCGCardTravelStyle::Banish;
		}
		if (Destination.Location == ETCGCardLocation::Hand)
		{
			if (Source.Location == ETCGCardLocation::Board)
			{
				return ETCGCardTravelStyle::Return;
			}
			if (Source.Location == ETCGCardLocation::Graveyard
				|| Source.Location == ETCGCardLocation::Banish
				|| Source.Location == ETCGCardLocation::ExtraDeck)
			{
				return ETCGCardTravelStyle::Recover;
			}
		}
		if (Destination.Location == ETCGCardLocation::Deck)
		{
			if (Source.Location == ETCGCardLocation::Board
				|| Source.Location == ETCGCardLocation::Hand)
			{
				return ETCGCardTravelStyle::Return;
			}
			if (Source.Location == ETCGCardLocation::Graveyard
				|| Source.Location == ETCGCardLocation::Banish)
			{
				return ETCGCardTravelStyle::Recover;
			}
		}
		return ETCGCardTravelStyle::Generic;
	};

	const ETCGCardTravelStyle TravelStyle = ExplicitStyle == ETCGCardTravelStyle::Auto
		? InferTravelStyle(Before, After)
		: ExplicitStyle;
	float DurationSeconds = 0.38f;
	switch (TravelStyle)
	{
	case ETCGCardTravelStyle::Play:
		DurationSeconds = FMath::Max(0.70f, PlacementSlamPresentationSeconds)
			+ TCGPresentationTiming::PlayCardLiftExtensionSeconds;
		break;
	case ETCGCardTravelStyle::Discard:
		DurationSeconds = 0.50f;
		break;
	case ETCGCardTravelStyle::Destroyed:
		DurationSeconds = 0.62f;
		break;
	case ETCGCardTravelStyle::Mill:
		DurationSeconds = 0.42f;
		break;
	case ETCGCardTravelStyle::Banish:
		DurationSeconds = 0.52f;
		break;
	case ETCGCardTravelStyle::Return:
		DurationSeconds = 0.52f;
		break;
	case ETCGCardTravelStyle::Recover:
		DurationSeconds = 0.50f;
		break;
	case ETCGCardTravelStyle::Revive:
		DurationSeconds = FMath::Max(0.72f, PlacementSlamPresentationSeconds);
		break;
	case ETCGCardTravelStyle::Attach:
		DurationSeconds = 0.42f;
		break;
	default:
		break;
	}

	// A card arriving on the field should use one consistent presentation window,
	// regardless of whether it was played from hand, deck, Extra Deck, graveyard,
	// or banish. Keep TravelStyle unchanged so logs and rules can still describe
	// revives/attachments accurately; only the board-arrival timing is unified.
	if (After.Location == ETCGCardLocation::Board)
	{
		DurationSeconds = FMath::Max(0.70f, PlacementSlamPresentationSeconds)
			+ TCGPresentationTiming::PlayCardLiftExtensionSeconds;
	}
	else if (After.Location == ETCGCardLocation::Hand)
	{
		DurationSeconds += TCGPresentationTiming::CardToHandApexSlowdownSeconds;
	}

	FTCGCardPresentationEvent PublicEvent;
	PublicEvent.SequenceSerial = NextCardPresentationSequenceSerial++;
	PublicEvent.ChainSerial = INDEX_NONE;
	PublicEvent.ChainIndex = INDEX_NONE;
	PublicEvent.Kind = ETCGCardPresentationKind::CardMoved;
	PublicEvent.CardInstanceId = After.CardInstanceId;
	PublicEvent.CardDefinitionId = After.CardDefinitionId;
	PublicEvent.TravelStyle = TravelStyle;
	PublicEvent.MoveReason = MoveReason;
	PublicEvent.ControllerPlayerIndex = After.OwnerPlayerIndex;
	PublicEvent.OwnerPlayerIndex = Before.OwnerPlayerIndex;
	PublicEvent.SourceLocation = Before.Location;
	PublicEvent.SourceZoneId = Before.ZoneId;
	PublicEvent.SourceLocationIndex = Before.LocationIndex;
	PublicEvent.SourceStackId = Before.StackId;
	PublicEvent.SourceStackIndex = Before.StackIndex;
	PublicEvent.DestinationOwnerPlayerIndex = After.OwnerPlayerIndex;
	PublicEvent.DestinationLocation = After.Location;
	PublicEvent.DestinationZoneId = After.ZoneId;
	PublicEvent.DestinationLocationIndex = After.LocationIndex;
	PublicEvent.DestinationStackId = After.StackId;
	PublicEvent.DestinationStackIndex = After.StackIndex;
	PublicEvent.Element = After.Element;
	PublicEvent.Attack = GetFinalAttack(After.CardInstanceId);
	PublicEvent.Defense = TravelStyle == ETCGCardTravelStyle::Destroyed
		&& Before.Location == ETCGCardLocation::Board
		&& After.Location == ETCGCardLocation::Graveyard
		? 0
		: (Before.Location == ETCGCardLocation::Board
		? Before.CurrentDefense
		: (After.Location == ETCGCardLocation::Board
			? After.CurrentDefense
			: After.BaseDefense));
	PublicEvent.Cost = After.Cost;
	PublicEvent.DurationSeconds = DurationSeconds;
	if (const UTCG_CardDefinition* Definition = FindDebugCardDefinitionById(After.CardDefinitionId))
	{
		PublicEvent.CardName = Definition->DisplayName;
		PublicEvent.CardArtPath = Definition->CardArt.ToSoftObjectPath();
	}
	else if (!After.CardDefinitionId.IsNone())
	{
		PublicEvent.CardName = FText::FromName(After.CardDefinitionId);
	}

#if WITH_DEV_AUTOMATION_TESTS
	DebugCardPresentationEvents.Add(PublicEvent);
#endif

	// Every committed public movement shares the existing additive authority hold.
	// This does not wait inside a movement loop; live-flow safe points consume the
	// accumulated deadline after the atomic gameplay operation has returned.
	if (CurrentPhase != ETCGMatchPhase::WaitingForPlayers
		&& CurrentPhase != ETCGMatchPhase::GameOver)
	{
		RegisterEffectPresentationHold(PublicEvent.DurationSeconds);
		if (Before.Location == ETCGCardLocation::Board
			|| After.Location == ETCGCardLocation::Board)
		{
			// Board movement can also change query-derived passive ATK values on
			// other Units. Keep those replicated stat pulses inside the same window.
			RegisterConcurrentEffectPresentationHold(
				TCGPresentationTiming::StatChangePulseDurationSeconds);
		}
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			FTCGCardPresentationEvent ViewerEvent = PublicEvent;
			const ATCG_PlayerState* ViewerPlayerState =
				Controller->GetPlayerState<ATCG_PlayerState>();
			const int32 ViewerPlayerIndex = ViewerPlayerState
				? ViewerPlayerState->PlayerIndex
				: INDEX_NONE;
			const bool bViewerOwnedSource = ViewerPlayerIndex == Before.OwnerPlayerIndex;
			const bool bViewerOwnsDestination = ViewerPlayerIndex == After.OwnerPlayerIndex;
			auto IsLocationVisibleToViewer = [&IsPublicLocation](
				const ETCGCardLocation Location,
				const bool bViewerOwnsCard)
			{
				if (IsPublicLocation(Location))
				{
					return true;
				}
				// Hands are private to their owner. Deck contents stay concealed from
				// everyone, including the owner, until a draw/reveal transition begins.
				return Location == ETCGCardLocation::Hand && bViewerOwnsCard;
			};
			ViewerEvent.bStartFaceDownForViewer = !IsLocationVisibleToViewer(
				Before.Location,
				bViewerOwnedSource);
			ViewerEvent.bEndFaceDownForViewer = !IsLocationVisibleToViewer(
				After.Location,
				bViewerOwnsDestination);

			// A transition hidden at both ends carries only anonymous movement geometry.
			// Scrubbing the stable instance handle also prevents correlation after a
			// previously public card has returned to a hidden zone. Public -> hidden and
			// hidden -> public keep identity so the client can conceal/reveal correctly.
			if (ViewerEvent.bStartFaceDownForViewer
				&& ViewerEvent.bEndFaceDownForViewer)
			{
				ViewerEvent.CardInstanceId.Invalidate();
				ViewerEvent.CardDefinitionId = NAME_None;
				ViewerEvent.CardName = FText::GetEmpty();
				ViewerEvent.CardArtPath = FSoftObjectPath();
				ViewerEvent.Element = ETCGCardElement::Fire;
				ViewerEvent.Attack = 0;
				ViewerEvent.Defense = 0;
				ViewerEvent.Cost = 0;
			}

			Controller->ClientQueueCardPresentation(ViewerEvent);
		}
	}
}

void ATCG_GameState::StageLethalDefensePresentationPreviousValue(
	const FGuid& CardInstanceId,
	const int32 PreviousDefense)
{
	if (!HasAuthority() || !CardInstanceId.IsValid())
	{
		return;
	}

	StagedLethalDefensePresentationPreviousValues.Add(
		CardInstanceId,
		FMath::Max(0, PreviousDefense));
}

void ATCG_GameState::ClearLethalDefensePresentationPreviousValue(
	const FGuid& CardInstanceId)
{
	StagedLethalDefensePresentationPreviousValues.Remove(CardInstanceId);
}

void ATCG_GameState::NotifyDefenseStatChangePresentation(
	const TArray<FTCGCardInstance>& ChangedUnitSnapshots,
	const bool bBattleImpact,
	const bool bForceLethal,
	const TMap<FGuid, int32>* BurnTickDamageByCard)
{
	if (!HasAuthority() || !GetWorld() || ChangedUnitSnapshots.IsEmpty())
	{
		return;
	}

	FTCGCardPresentationEvent Event;
	Event.SequenceSerial = NextCardPresentationSequenceSerial++;
	Event.Kind = ETCGCardPresentationKind::StatChangeBatch;
	Event.bBattleImpact = bBattleImpact;
	Event.StatChanges.Reserve(ChangedUnitSnapshots.Num());
	bool bContainsLethalChange = false;
	bool bContainsBurnTick = false;

	TSet<FGuid> SeenCardIds;
	for (const FTCGCardInstance& Card : ChangedUnitSnapshots)
	{
		if (!Card.CardInstanceId.IsValid()
			|| SeenCardIds.Contains(Card.CardInstanceId)
			|| Card.Location != ETCGCardLocation::Board
			|| Card.ZoneId.IsNone())
		{
			continue;
		}

		SeenCardIds.Add(Card.CardInstanceId);
		FTCGCardStatChangePresentationSnapshot& Snapshot =
			Event.StatChanges.Emplace_GetRef();
		Snapshot.CardInstanceId = Card.CardInstanceId;
		Snapshot.CardDefinitionId = Card.CardDefinitionId;
		Snapshot.OwnerPlayerIndex = Card.OwnerPlayerIndex;
		Snapshot.ZoneId = Card.ZoneId;
		Snapshot.StackId = Card.StackId;
		Snapshot.StackIndex = Card.StackIndex;
		Snapshot.Element = Card.Element;
		Snapshot.Attack = GetFinalAttack(Card.CardInstanceId);
		Snapshot.PrintedAttack = Card.BaseAttack;
		Snapshot.PrintedDefense = Card.BaseDefense;
		if (const int32* StagedPreviousDefense =
			StagedLethalDefensePresentationPreviousValues.Find(Card.CardInstanceId))
		{
			Snapshot.PreviousDefense = FMath::Max(0, *StagedPreviousDefense);
		}
		else
		{
			// Direct destroy effects do not first mutate gameplay DEF. Their visual
			// death beat still counts down from the exact current board value.
			Snapshot.PreviousDefense = FMath::Max(0, Card.CurrentDefense);
		}
		if (Snapshot.PreviousDefense <= 0)
		{
			// A pre-hit value should normally be staged by damage. This fallback keeps
			// older/debug destruction paths self-contained and visibly directional.
			Snapshot.PreviousDefense = FMath::Max(1, Card.BaseDefense);
		}
		StagedLethalDefensePresentationPreviousValues.Remove(Card.CardInstanceId);
		Snapshot.Defense = bForceLethal
			? 0
			: FMath::Max(0, Card.CurrentDefense);
		Snapshot.bLethal = Snapshot.Defense <= 0;
		Snapshot.BurnTickDamage = BurnTickDamageByCard
			? FMath::Max(0, BurnTickDamageByCard->FindRef(Card.CardInstanceId))
			: 0;
		bContainsLethalChange |= Snapshot.bLethal;
		bContainsBurnTick |= Snapshot.BurnTickDamage > 0;
		Snapshot.Cost = Card.Cost;
		if (const UTCG_CardDefinition* Definition =
			FindDebugCardDefinitionById(Card.CardDefinitionId))
		{
			Snapshot.CardName = Definition->DisplayName;
			Snapshot.CardArtPath = Definition->CardArt.ToSoftObjectPath();
		}
		else if (!Card.CardDefinitionId.IsNone())
		{
			Snapshot.CardName = FText::FromName(Card.CardDefinitionId);
		}
	}

	if (Event.StatChanges.IsEmpty())
	{
		return;
	}
	Event.DurationSeconds = TCGPresentationTiming::StatChangePulseDurationSeconds;
	if (bContainsLethalChange)
	{
		Event.DurationSeconds = FMath::Max(
			Event.DurationSeconds,
			TCGPresentationTiming::DeathExitPresentationDurationSeconds);
	}
	if (bContainsBurnTick)
	{
		Event.DurationSeconds = FMath::Max(
			Event.DurationSeconds,
			TCGPresentationTiming::StatusBadgeImpactDurationSeconds);
	}

	// Keep the legacy primary identity populated for validation/debug tools while
	// the complete batch remains in StatChanges.
	const FTCGCardStatChangePresentationSnapshot& Primary = Event.StatChanges[0];
	Event.CardInstanceId = Primary.CardInstanceId;
	Event.CardDefinitionId = Primary.CardDefinitionId;
	Event.CardName = Primary.CardName;
	Event.CardArtPath = Primary.CardArtPath;
	Event.OwnerPlayerIndex = Primary.OwnerPlayerIndex;
	Event.SourceLocation = ETCGCardLocation::Board;
	Event.SourceZoneId = Primary.ZoneId;
	Event.SourceStackId = Primary.StackId;
	Event.SourceStackIndex = Primary.StackIndex;
	Event.DestinationOwnerPlayerIndex = Primary.OwnerPlayerIndex;
	Event.DestinationLocation = ETCGCardLocation::Board;
	Event.DestinationZoneId = Primary.ZoneId;
	Event.DestinationStackId = Primary.StackId;
	Event.DestinationStackIndex = Primary.StackIndex;
	Event.Element = Primary.Element;
	Event.Attack = Primary.Attack;
	Event.Defense = Primary.Defense;
	Event.Cost = Primary.Cost;

#if WITH_DEV_AUTOMATION_TESTS
	DebugCardPresentationEvents.Add(Event);
#endif

	// Ordinary effect damage is a serial beat before any resulting movement. A
	// battle-impact batch is different: its pulse begins at the already-playing
	// airborne collision frame, so extending the barrier additively would make the
	// authority wait for the same visual time twice.
	if (CurrentPhase != ETCGMatchPhase::WaitingForPlayers
		&& CurrentPhase != ETCGMatchPhase::GameOver)
	{
		if (bBattleImpact)
		{
			RegisterConcurrentEffectPresentationHold(Event.DurationSeconds);
		}
		else
		{
			RegisterEffectPresentationHold(Event.DurationSeconds);
		}
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientQueueCardPresentation(Event);
		}
	}
}

void ATCG_GameState::NotifyLethalDefensePresentation(
	const TArray<FTCGCardInstance>& LethalUnitSnapshots)
{
	NotifyDefenseStatChangePresentation(
		LethalUnitSnapshots,
		false,
		true,
		nullptr);
}

int32 ATCG_GameState::BeginEffectChainPresentation()
{
	return HasAuthority()
		? NextEffectChainPresentationSerial++
		: INDEX_NONE;
}

void ATCG_GameState::NotifyEffectActivationPresentation(
	const FTCGEffectChainEntry& ChainEntry,
	const int32 ChainSerial)
{
	if (!HasAuthority() || !GetWorld() || ChainSerial == INDEX_NONE)
	{
		return;
	}

	const FTCGCardInstance* Card = FindCardInstance(ChainEntry.SourceCardInstanceId);
	if (!Card)
	{
		return;
	}

	FTCGCardPresentationEvent Event;
	Event.SequenceSerial = NextCardPresentationSequenceSerial++;
	Event.ChainSerial = ChainSerial;
	Event.ChainIndex = ChainEntry.ChainIndex;
	Event.Kind = ETCGCardPresentationKind::EffectActivation;
	Event.CardInstanceId = Card->CardInstanceId;
	Event.CardDefinitionId = Card->CardDefinitionId;
	Event.EffectId = !ChainEntry.EffectRef.EffectId.IsNone()
		? ChainEntry.EffectRef.EffectId
		: ChainEntry.EffectId;
	Event.EffectName = ChainEntry.EffectRef.DisplayName;
	Event.EffectText = ChainEntry.EffectRef.RulesText;
	Event.Trigger = ChainEntry.Trigger;
	Event.ControllerPlayerIndex = ChainEntry.ControllerPlayerIndex;
	Event.OwnerPlayerIndex = Card->OwnerPlayerIndex;
	Event.SourceLocation = Card->Location;
	Event.SourceZoneId = Card->ZoneId;
	Event.SourceLocationIndex = Card->LocationIndex;
	Event.SourceStackId = Card->StackId;
	Event.SourceStackIndex = Card->StackIndex;
	Event.Element = Card->Element;
	Event.Attack = GetFinalAttack(Card->CardInstanceId);
	Event.Defense = Card->Location == ETCGCardLocation::Board
		? Card->CurrentDefense
		: Card->BaseDefense;
	Event.Cost = Card->Cost;
	const bool bUsesStatusBadgeImpact =
		Event.EffectId == FName(TEXT("Runtime_BurnTick"))
		|| Event.EffectId == FName(TEXT("Runtime_GrantedBurnAdjacentAlliesOnDeath"))
		|| ChainEntry.EffectRef.Steps.ContainsByPredicate(
			[](const FTCGEffectStep& Step)
			{
				return Step.StepType == ETCGEffectStepType::ApplyBurn
					|| Step.StepType == ETCGEffectStepType::GrantBurnAdjacentAlliesOnDeath;
			});
	Event.DurationSeconds = bUsesStatusBadgeImpact
		? FMath::Max(
			TCGPresentationTiming::StatusBadgeImpactDurationSeconds,
			EffectActivationPresentationSeconds)
		: FMath::Max(0.10f, EffectActivationPresentationSeconds);

	RegisterEffectPresentationHold(Event.DurationSeconds);
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientQueueCardPresentation(Event);
		}
	}
}

bool ATCG_GameState::NotifyTargetSelectionPresentation(
	const int32 ActingPlayerIndex,
	const FTCGEffectChainEntry& EffectContext,
	const TMap<int32, TArray<FGuid>>& TargetCardInstanceIdsByDeclaration)
{
	if (!HasAuthority() || !GetWorld()
		|| TargetCardInstanceIdsByDeclaration.IsEmpty())
	{
		return false;
	}

	FText SourceCardName;
	if (const FTCGCardInstance* SourceCard = FindCardInstance(EffectContext.SourceCardInstanceId))
	{
		if (const UTCG_CardDefinition* SourceDefinition =
			FindDebugCardDefinitionById(SourceCard->CardDefinitionId))
		{
			SourceCardName = SourceDefinition->DisplayName.IsEmpty()
				? FText::FromName(SourceDefinition->CardDefinitionId)
				: SourceDefinition->DisplayName;
		}
		else if (!SourceCard->CardDefinitionId.IsNone())
		{
			SourceCardName = FText::FromName(SourceCard->CardDefinitionId);
		}
	}

	struct FTargetConfirmationRequest
	{
		FGuid CardInstanceId;
		ETCGEffectTargetConfirmationTone Tone =
			ETCGEffectTargetConfirmationTone::Harmful;
	};
	TArray<FTargetConfirmationRequest> OrderedTargetRequests;
	auto AddTargetConfirmationRequest =
		[&OrderedTargetRequests](
			const FGuid& TargetCardInstanceId,
			const ETCGEffectTargetConfirmationTone Tone)
		{
			if (!TargetCardInstanceId.IsValid())
			{
				return;
			}

			FTargetConfirmationRequest* ExistingRequest =
				OrderedTargetRequests.FindByPredicate(
					[&TargetCardInstanceId](const FTargetConfirmationRequest& Request)
					{
						return Request.CardInstanceId == TargetCardInstanceId;
					});
			if (ExistingRequest)
			{
				if (Tone == ETCGEffectTargetConfirmationTone::Harmful)
				{
					ExistingRequest->Tone = Tone;
				}
				return;
			}

			FTargetConfirmationRequest& Request =
				OrderedTargetRequests.AddDefaulted_GetRef();
			Request.CardInstanceId = TargetCardInstanceId;
			Request.Tone = Tone;
		};
	for (int32 DeclarationStepIndex = 0;
		DeclarationStepIndex < EffectContext.EffectRef.Steps.Num();
		++DeclarationStepIndex)
	{
		const TArray<FGuid>* DeclaredTargets =
			TargetCardInstanceIdsByDeclaration.Find(DeclarationStepIndex);
		if (!DeclaredTargets)
		{
			continue;
		}

		const ETCGEffectTargetConfirmationTone Tone = GetTargetConfirmationTone(
			EffectContext,
			DeclarationStepIndex);
		for (const FGuid& TargetCardInstanceId : *DeclaredTargets)
		{
			AddTargetConfirmationRequest(TargetCardInstanceId, Tone);
		}
	}
	// Deterministic direct card targets do not need a picker, but they are still
	// part of the same public confirmation group. This keeps effects such as
	// "Burn an enemy and Heal this Unit" visually atomic.
	for (const FTCGEffectStep& Step : EffectContext.EffectRef.Steps)
	{
		if (Step.TargetMode != ETCGEffectTargetMode::SourceCard
			&& Step.TargetMode != ETCGEffectTargetMode::TriggerTarget)
		{
			continue;
		}

		const bool bBeneficial = IsBeneficialTargetConsumer(Step);
		const bool bHarmful = IsHarmfulTargetConsumer(Step);
		if (!bBeneficial && !bHarmful)
		{
			continue;
		}

		const FGuid& DirectTargetId =
			Step.TargetMode == ETCGEffectTargetMode::SourceCard
				? EffectContext.SourceCardInstanceId
				: EffectContext.TargetCardInstanceId;
		AddTargetConfirmationRequest(
			DirectTargetId,
			bHarmful
				? ETCGEffectTargetConfirmationTone::Harmful
				: ETCGEffectTargetConfirmationTone::Beneficial);
	}
	// Preserve the legacy single-target fallback if an old effect reaches this
	// path without a valid authored declaration index.
	if (OrderedTargetRequests.IsEmpty())
	{
		for (const TPair<int32, TArray<FGuid>>& TargetEntry :
			TargetCardInstanceIdsByDeclaration)
		{
			for (const FGuid& TargetCardInstanceId : TargetEntry.Value)
			{
				if (TargetCardInstanceId.IsValid())
				{
					FTargetConfirmationRequest& Request =
						OrderedTargetRequests.AddDefaulted_GetRef();
					Request.CardInstanceId = TargetCardInstanceId;
				}
			}
		}
	}

	TArray<FTCGCardPresentationEvent> PublicTargetEvents;
	PublicTargetEvents.Reserve(OrderedTargetRequests.Num());
	for (const FTargetConfirmationRequest& TargetRequest : OrderedTargetRequests)
	{
		const FTCGCardInstance* TargetCard = FindCardInstance(
			TargetRequest.CardInstanceId);
		if (!TargetCard)
		{
			continue;
		}

		FTCGCardPresentationEvent& PublicTargetEvent = PublicTargetEvents.AddDefaulted_GetRef();
		PublicTargetEvent.SequenceSerial = NextCardPresentationSequenceSerial++;
		// This immutable same-location snapshot is intentionally not queued through
		// CardMoved presentation; the dedicated RPC starts the whole target group at once.
		PublicTargetEvent.Kind = ETCGCardPresentationKind::CardMoved;
		PublicTargetEvent.CardInstanceId = TargetCard->CardInstanceId;
		PublicTargetEvent.CardDefinitionId = TargetCard->CardDefinitionId;
		PublicTargetEvent.TargetConfirmationTone = TargetRequest.Tone;
		PublicTargetEvent.ControllerPlayerIndex = ActingPlayerIndex;
		PublicTargetEvent.OwnerPlayerIndex = TargetCard->OwnerPlayerIndex;
		PublicTargetEvent.SourceLocation = TargetCard->Location;
		PublicTargetEvent.SourceZoneId = TargetCard->ZoneId;
		PublicTargetEvent.SourceLocationIndex = TargetCard->LocationIndex;
		PublicTargetEvent.SourceStackId = TargetCard->StackId;
		PublicTargetEvent.SourceStackIndex = TargetCard->StackIndex;
		PublicTargetEvent.DestinationOwnerPlayerIndex = TargetCard->OwnerPlayerIndex;
		PublicTargetEvent.DestinationLocation = TargetCard->Location;
		PublicTargetEvent.DestinationZoneId = TargetCard->ZoneId;
		PublicTargetEvent.DestinationLocationIndex = TargetCard->LocationIndex;
		PublicTargetEvent.DestinationStackId = TargetCard->StackId;
		PublicTargetEvent.DestinationStackIndex = TargetCard->StackIndex;
		PublicTargetEvent.Element = TargetCard->Element;
		PublicTargetEvent.Attack = GetFinalAttack(TargetCard->CardInstanceId);
		PublicTargetEvent.Defense = TargetCard->Location == ETCGCardLocation::Board
			? TargetCard->CurrentDefense
			: TargetCard->BaseDefense;
		PublicTargetEvent.Cost = TargetCard->Cost;
		PublicTargetEvent.DurationSeconds =
			TCGPresentationTiming::EffectTargetConfirmationDurationSeconds;
		if (const UTCG_CardDefinition* TargetDefinition =
			FindDebugCardDefinitionById(TargetCard->CardDefinitionId))
		{
			PublicTargetEvent.CardName = TargetDefinition->DisplayName.IsEmpty()
				? FText::FromName(TargetDefinition->CardDefinitionId)
				: TargetDefinition->DisplayName;
			PublicTargetEvent.CardArtPath = TargetDefinition->CardArt.ToSoftObjectPath();
		}
		else if (!TargetCard->CardDefinitionId.IsNone())
		{
			PublicTargetEvent.CardName = FText::FromName(TargetCard->CardDefinitionId);
		}
	}
	if (PublicTargetEvents.IsEmpty())
	{
		return false;
	}

	const FText EffectName = EffectContext.EffectRef.DisplayName;
	bool bSentConfirmation = false;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get());
		if (!Controller)
		{
			continue;
		}

		const ATCG_PlayerState* ViewerPlayerState = Controller->GetPlayerState<ATCG_PlayerState>();
		const int32 ViewerPlayerIndex = ViewerPlayerState
			? ViewerPlayerState->PlayerIndex
			: INDEX_NONE;
		TArray<FTCGCardPresentationEvent> ViewerTargetEvents;
		ViewerTargetEvents.Reserve(PublicTargetEvents.Num());
		for (const FTCGCardPresentationEvent& PublicTargetEvent : PublicTargetEvents)
		{
			const bool bTargetInPublicLocation =
				PublicTargetEvent.SourceLocation == ETCGCardLocation::Board
				|| PublicTargetEvent.SourceLocation == ETCGCardLocation::Graveyard
				|| PublicTargetEvent.SourceLocation == ETCGCardLocation::Banish;
			const bool bViewerKnowsTarget = bTargetInPublicLocation
				|| ViewerPlayerIndex == ActingPlayerIndex;

			FTCGCardPresentationEvent ViewerTargetEvent = PublicTargetEvent;
			ViewerTargetEvent.bStartFaceDownForViewer = !bViewerKnowsTarget;
			ViewerTargetEvent.bEndFaceDownForViewer = !bViewerKnowsTarget;
			if (!bViewerKnowsTarget)
			{
				ViewerTargetEvent.CardInstanceId.Invalidate();
				ViewerTargetEvent.CardDefinitionId = NAME_None;
				ViewerTargetEvent.CardName = FText::GetEmpty();
				ViewerTargetEvent.CardArtPath = FSoftObjectPath();
				ViewerTargetEvent.Element = ETCGCardElement::Fire;
				ViewerTargetEvent.Attack = 0;
				ViewerTargetEvent.Defense = 0;
				ViewerTargetEvent.Cost = 0;
			}

			Controller->ClientRecordTargetSelection(
				ActingPlayerIndex,
				SourceCardName,
				EffectName,
				ViewerTargetEvent);
			ViewerTargetEvents.Add(MoveTemp(ViewerTargetEvent));
		}

		Controller->ClientPlayEffectTargetConfirmation(
			ViewerTargetEvents,
			TCGPresentationTiming::EffectTargetConfirmationDurationSeconds);
		bSentConfirmation = true;
	}

	return bSentConfirmation;
}

void ATCG_GameState::NotifyEffectChainPresentationFinished(const int32 ChainSerial) const
{
	if (!HasAuthority() || !GetWorld() || ChainSerial == INDEX_NONE)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientFinishEffectChainPresentation(ChainSerial);
		}
	}
}

void ATCG_GameState::NotifyEffectChainLinkPresentationFinished(
	const int32 ChainSerial,
	const int32 ChainIndex) const
{
	if (!HasAuthority() || !GetWorld() || ChainSerial == INDEX_NONE || ChainIndex <= 0)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->ClientFinishEffectChainLinkPresentation(ChainSerial, ChainIndex);
		}
	}
}

float ATCG_GameState::GetRemainingEffectPresentationHoldSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}

	return static_cast<float>(FMath::Max(
		0.0,
		EffectPresentationHoldUntilSeconds - static_cast<double>(World->GetTimeSeconds())));
}

void ATCG_GameState::RegisterEffectPresentationHold(const float DurationSeconds)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World)
	{
		return;
	}

	const double NowSeconds = static_cast<double>(World->GetTimeSeconds());
	EffectPresentationHoldUntilSeconds = FMath::Max(EffectPresentationHoldUntilSeconds, NowSeconds)
		+ static_cast<double>(FMath::Max(0.05f, DurationSeconds));
}

void ATCG_GameState::RegisterConcurrentEffectPresentationHold(
	const float DurationSeconds)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World)
	{
		return;
	}

	const double NowSeconds = static_cast<double>(World->GetTimeSeconds());
	const double ConcurrentDeadline = NowSeconds
		+ static_cast<double>(FMath::Max(0.05f, DurationSeconds));
	EffectPresentationHoldUntilSeconds = FMath::Max(
		EffectPresentationHoldUntilSeconds,
		ConcurrentDeadline);
}

bool ATCG_GameState::HasAnyLegalPlacementForPlayer(const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return false;
	}

	TArray<FTCGCardInstance> HandCards;
	GetCardsInHand(PlayerIndex, HandCards);
	for (const FTCGCardInstance& HandCard : HandCards)
	{
		for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
		{
			if (CanPlayerPlayCardToZone(PlayerIndex, HandCard.CardInstanceId, GetFieldZoneId(PlayerIndex, FieldIndex)))
			{
				return true;
			}
		}
	}

	return false;
}
int32 ATCG_GameState::GetPlacementStepPlayer() const
{
	return PlacementStepIndex % 2;
}

int32 ATCG_GameState::GetMaxPlacementStepCount() const
{
	// A round now contains one open action turn for each player.
	return 2;
}

bool ATCG_GameState::IsPlacementPhaseComplete() const
{
	return PlacementStepIndex >= GetMaxPlacementStepCount();
}

bool ATCG_GameState::CanPlayerActInPlacementStep(int32 PlayerIndex) const
{
	return !bPlacementTransitionPending
		&& !bPlacementTurnDrawPending
		&& !bNonFinalEndTurnContinuationPending
		&& !HasAnyPendingEffectChoice()
		&& !bHasSuspendedEffectResolution
		&& IsValidPlayerIndex(PlayerIndex)
		&& CurrentPhase == ETCGMatchPhase::Placement
		&& !IsPlacementPhaseComplete()
		&& CurrentTurnPlayerIndex == PlayerIndex
		&& GetPlacementStepPlayer() == PlayerIndex;
}

bool ATCG_GameState::CanPlayerEndTurn(const int32 PlayerIndex) const
{
	return CanPlayerActInPlacementStep(PlayerIndex)
		&& !bEndTurnPendingAfterChoice
		&& !bHasSuspendedEffectResolution
		&& EffectChainResolutionDepth == 0
		&& !PendingLiveBattleEvent.AttackerCardInstanceId.IsValid()
		&& !bBattleDeclarationPausedBeforeComparison
		&& !bBattleDeclarationResultPendingAfterChoice;
}

bool ATCG_GameState::ShouldEmphasizeEndTurn(const int32 PlayerIndex) const
{
	if (!CanPlayerEndTurn(PlayerIndex) || HasAnyLegalPlacementForPlayer(PlayerIndex))
	{
		return false;
	}

	TArray<FGuid> EligibleAttackers;
	BuildEligibleBattleAttackers(PlayerIndex, EligibleAttackers);
	if (!EligibleAttackers.IsEmpty())
	{
		return false;
	}

	// Manual activations are Main-Phase actions too. Do not suggest that the
	// player is finished while any active top card still has a legal activation.
	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		const FTCGCardInstance* TopCard = FindTopCardInZone(GetFieldZoneId(PlayerIndex, FieldIndex));
		if (TopCard && CanActivateMainPhaseCardEffect(PlayerIndex, TopCard->CardInstanceId))
		{
			return false;
		}
	}

	return true;
}

bool ATCG_GameState::EndPlayerTurn(const int32 PlayerIndex)
{
	if (!HasAuthority() || !CanPlayerEndTurn(PlayerIndex))
	{
		return false;
	}

	// Target selection is optional. A player may end the turn without declaring
	// the highlighted attack, provided no attack has already been committed.
	BattleSelectionStage = ETCGBattleSelectionStage::None;
	SelectedBattleAttackerCardInstanceId.Invalidate();
	BattleEligibleCardInstanceIds.Reset();

	if (AdvancePlacementStep())
	{
		ContinueLiveMatchAfterPlacement();
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return true;
	}
	// A lethal Ward break can end the match inside a deferred non-final End Turn.
	// The submitted action still succeeded even though EndMatch cleared its
	// continuation state before control returned here.
	if (IsMatchOver())
	{
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return true;
	}

	if (HasAnyPendingEffectChoice()
		|| bHasSuspendedEffectResolution
		|| bNonFinalEndTurnContinuationPending)
	{
		if (HasAnyPendingEffectChoice() || bHasSuspendedEffectResolution)
		{
			bEndTurnPendingAfterChoice = true;
		}
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return true;
	}

	return false;
}

int32 ATCG_GameState::GetCompletedPlacementStepsForPlayer(int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex)) return 0;

	int32 CompletedSteps = 0;
	for (int32 StepIndex = 0; StepIndex < PlacementStepIndex; ++StepIndex)
	{
		if (StepIndex % 2 == PlayerIndex) CompletedSteps++;
	}
	return CompletedSteps;
}

int32 ATCG_GameState::GetNextRequiredFieldZoneIndex(int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex)) return INDEX_NONE;

	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		FGuid ExistingStackId;
		if (!FindStackIdInZone(GetFieldZoneId(PlayerIndex, FieldIndex), ExistingStackId)) return FieldIndex;
	}
	return INDEX_NONE;
}

bool ATCG_GameState::CanPlayerPlaceInFieldZone(int32 PlayerIndex, int32 FieldIndex) const
{
	return IsValidPlayerIndex(PlayerIndex)
		&& FieldIndex >= 0
		&& FieldIndex < FieldZoneCount;
}

bool ATCG_GameState::HasPlayerNormallyOverlaidStackThisRound(
	const int32 PlayerIndex,
	const FGuid& StackId) const
{
	if (!IsValidPlayerIndex(PlayerIndex) || !StackId.IsValid())
	{
		return false;
	}

	const TArray<FGuid>& OverlaidStackIds = PlayerIndex == 0
		? Player0NormallyOverlaidStackIdsThisRound
		: Player1NormallyOverlaidStackIdsThisRound;
	return OverlaidStackIds.Contains(StackId);
}

void ATCG_GameState::RefreshAetherForPlacementTurn(const int32 PlayerIndex)
{
	if (!HasAuthority() || !IsValidPlayerIndex(PlayerIndex))
	{
		return;
	}

	FTCGPlayerAetherState& State = PlayerIndex == 0 ? Player0Aether : Player1Aether;
	if (State.PlacementTurnsStarted < MAX_int32)
	{
		State.PlacementTurnsStarted++;
	}
	const int64 ProgressionMaximum = FMath::Clamp(State.PlacementTurnsStarted, 1, 3);
	State.Maximum = static_cast<int32>(FMath::Min<int64>(
		ProgressionMaximum + static_cast<int64>(State.WardBreakMaximumBonus),
		static_cast<int64>(MAX_int32)));
	// A turn grant is additive. Unspent and effect-granted Aether carries over,
	// while Maximum continues to describe only the fixed amount gained each turn.
	State.Current = static_cast<int32>(FMath::Min<int64>(
		static_cast<int64>(State.Current) + static_cast<int64>(State.Maximum),
		static_cast<int64>(MAX_int32)));

	UE_LOG(LogTemp, Display,
		TEXT("TCG Aether: Player %d turn %d gained %d to %d/%d."),
		PlayerIndex,
		State.PlacementTurnsStarted,
		State.Maximum,
		State.Current,
		State.Maximum);
	ForceNetUpdate();
}

int32 ATCG_GameState::GetCurrentAether(const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}
	return PlayerIndex == 0 ? Player0Aether.Current : Player1Aether.Current;
}

int32 ATCG_GameState::GetMaximumAether(const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}
	return PlayerIndex == 0 ? Player0Aether.Maximum : Player1Aether.Maximum;
}

int32 ATCG_GameState::GetCurrentWard(const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}
	return PlayerIndex == 0 ? Player0WardPoints : Player1WardPoints;
}

int32 ATCG_GameState::GetAetherPlacementTurnsStarted(const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}
	return PlayerIndex == 0
		? Player0Aether.PlacementTurnsStarted
		: Player1Aether.PlacementTurnsStarted;
}

bool ATCG_GameState::CanPlayerAffordAetherCost(
	const int32 PlayerIndex,
	const int32 Cost) const
{
	return IsValidPlayerIndex(PlayerIndex)
		&& Cost >= 0
		&& GetCurrentAether(PlayerIndex) >= Cost;
}

bool ATCG_GameState::SpendAether(const int32 PlayerIndex, const int32 Amount)
{
	if (!HasAuthority() || !CanPlayerAffordAetherCost(PlayerIndex, Amount))
	{
		return false;
	}

	FTCGPlayerAetherState& State = PlayerIndex == 0 ? Player0Aether : Player1Aether;
	State.Current -= Amount;
	ForceNetUpdate();
	return true;
}

bool ATCG_GameState::GainAether(const int32 PlayerIndex, const int32 Amount)
{
	if (!HasAuthority() || !IsValidPlayerIndex(PlayerIndex) || Amount < 0)
	{
		return false;
	}

	FTCGPlayerAetherState& State = PlayerIndex == 0 ? Player0Aether : Player1Aether;
	State.Current = static_cast<int32>(FMath::Min<int64>(
		static_cast<int64>(State.Current) + static_cast<int64>(Amount),
		static_cast<int64>(MAX_int32)));
	ForceNetUpdate();
	return true;
}

void ATCG_GameState::HandleCommittedUnitDestruction(
	const FTCGCardInstance& DestroyedUnitSnapshot,
	const ETCGCardMoveReason MoveReason)
{
	const bool bActualDestruction =
		MoveReason == ETCGCardMoveReason::BattleDestruction
		|| MoveReason == ETCGCardMoveReason::CardEffect
		|| MoveReason == ETCGCardMoveReason::BurnDestruction;
	if (!bActualDestruction)
	{
		return;
	}

	LastUnitDestroyedActionTurnSerial = ActionTurnSerial;
	if (!DestroyedUnitSnapshot.bCursed)
	{
		return;
	}

	// Owner is deliberately distinct from temporary field controller. A card
	// revived from the opposing graveyard still makes its original owner pay.
	const int32 CurseOwnerPlayerIndex =
		DestroyedUnitSnapshot.bReturnToOriginalOwnerWhenLeavingField
		&& IsValidPlayerIndex(DestroyedUnitSnapshot.OriginalOwnerPlayerIndex)
			? DestroyedUnitSnapshot.OriginalOwnerPlayerIndex
			: DestroyedUnitSnapshot.OwnerPlayerIndex;
	if (IsValidPlayerIndex(CurseOwnerPlayerIndex)
		&& GetCurrentAether(CurseOwnerPlayerIndex) > 0)
	{
		SpendAether(CurseOwnerPlayerIndex, 1);
	}
	ForceNetUpdate();
}

int32 ATCG_GameState::CountBurningUnitsControlledBy(
	const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}

	int32 Count = 0;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex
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

		const bool bHasActiveStack = Card.BurnStacks.ContainsByPredicate(
			[](const FTCGBurnStack& Stack)
			{
				return Stack.RemainingTurns > 0;
			});
		Count += (bHasActiveStack || Card.BurnRemainingTurns > 0) ? 1 : 0;
	}
	return Count;
}

int32 ATCG_GameState::CountCursedUnitsControlledBy(
	const int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return 0;
	}

	int32 Count = 0;
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex
			|| !Card.bCursed
			|| Card.Location != ETCGCardLocation::Board
			|| !Card.StackId.IsValid())
		{
			continue;
		}

		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		Count += TopCard && TopCard->CardInstanceId == Card.CardInstanceId ? 1 : 0;
	}
	return Count;
}

int32 ATCG_GameState::GetEffectiveCardPlayCost(
	const FGuid& CardInstanceId) const
{
	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	if (!Card)
	{
		return 0;
	}

	int32 ReductionPerBurningEnemy = 0;
	TArray<FTCGCardEffectRef> PrintedEffects;
	GetPrintedEffectRefsForCard(*Card, PrintedEffects);
	for (const FTCGCardEffectRef& EffectRef : PrintedEffects)
	{
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.StepType == ETCGEffectStepType::CostReducedPerBurningEnemyUnit)
			{
				ReductionPerBurningEnemy += FMath::Max(1, Step.Value);
			}
		}
	}

	const int32 BurningEnemyCount = IsValidPlayerIndex(Card->OwnerPlayerIndex)
		? CountBurningUnitsControlledBy(1 - Card->OwnerPlayerIndex)
		: 0;
	const int64 TotalReduction = static_cast<int64>(ReductionPerBurningEnemy)
		* static_cast<int64>(BurningEnemyCount);
	return static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(Card->Cost) - TotalReduction,
		0,
		MAX_int32));
}

int32 ATCG_GameState::GetEffectiveMaximumDefense(
	const FGuid& CardInstanceId) const
{
	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	return Card
		? FMath::Max(
			0,
			Card->BaseDefense
				+ Card->DefenseModifier
				+ Card->ContinuousDefenseModifier)
		: 0;
}

void ATCG_GameState::RefreshContinuousBurningUnitBonuses()
{
	const int32 BurningUnitCount =
		CountBurningUnitsControlledBy(0) + CountBurningUnitsControlledBy(1);
	bool bChanged = false;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.Location != ETCGCardLocation::Board
			|| !Card.StackId.IsValid())
		{
			if (Card.ContinuousDefenseModifier != 0)
			{
				Card.ContinuousDefenseModifier = 0;
				bChanged = true;
			}
			continue;
		}

		const FTCGCardInstance* TopCard = FindTopCardInStack(Card.StackId);
		if (!TopCard || TopCard->CardInstanceId != Card.CardInstanceId)
		{
			if (Card.ContinuousDefenseModifier != 0)
			{
				const int32 OldMaximum = FMath::Max(
					0,
					Card.BaseDefense
						+ Card.DefenseModifier
						+ Card.ContinuousDefenseModifier);
				const int32 SustainedDamage = FMath::Max(
					0,
					OldMaximum - Card.CurrentDefense);
				const int32 NewMaximum = FMath::Max(
					0,
					Card.BaseDefense + Card.DefenseModifier);
				Card.ContinuousDefenseModifier = 0;
				Card.CurrentDefense = FMath::Clamp(
					NewMaximum - SustainedDamage,
					NewMaximum > 0 ? 1 : 0,
					NewMaximum);
				bChanged = true;
			}
			continue;
		}

		int32 ContinuousModifier = 0;
		TArray<FGuid> EffectSourceIds;
		TArray<FTCGCardEffectRef> EffectRefs;
		GetInheritedEffectRefsForUnit(
			Card.CardInstanceId,
			EffectSourceIds,
			EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			for (const FTCGEffectStep& Step : EffectRef.Steps)
			{
				if (Step.StepType == ETCGEffectStepType::DefensePerBurningUnit)
				{
					ContinuousModifier += FMath::Max(1, Step.Value)
						* BurningUnitCount;
				}
				else if (EffectRef.Trigger == ETCGEffectTrigger::None
					&& Step.StepType == ETCGEffectStepType::ModifyDefense
					&& Step.ValueMode == ETCGEffectValueMode::CardsMatchingTargetFilter)
				{
					int32 MatchingCardCount = 0;
					for (const FTCGCardInstance& Candidate : MatchCards)
					{
						MatchingCardCount += IsCardEligibleForEffectTarget(
							Candidate,
							Step.TargetFilter,
							Card.OwnerPlayerIndex,
							Card.CardInstanceId)
							? 1
							: 0;
					}
					ContinuousModifier += FMath::Max(1, Step.Value)
						* MatchingCardCount;
				}
			}
		}

		const int32 NewModifier = FMath::Max(0, ContinuousModifier);
		if (NewModifier == Card.ContinuousDefenseModifier)
		{
			continue;
		}

		const int32 OldMaximum = FMath::Max(
			0,
			Card.BaseDefense
				+ Card.DefenseModifier
				+ Card.ContinuousDefenseModifier);
		const int32 SustainedDamage = FMath::Max(
			0,
			OldMaximum - Card.CurrentDefense);
		const int32 NewMaximum = FMath::Max(
			0,
			Card.BaseDefense + Card.DefenseModifier + NewModifier);
		Card.ContinuousDefenseModifier = NewModifier;
		// A continuous bonus changes both maximum and current DEF while preserving
		// damage already sustained this turn. Removing a bonus never destroys a Unit
		// as a side effect; the next damage transaction remains the destruction gate.
		Card.CurrentDefense = FMath::Clamp(
			NewMaximum - SustainedDamage,
			NewMaximum > 0 ? 1 : 0,
			NewMaximum);
		bChanged = true;
	}

	if (bChanged)
	{
		ForceNetUpdate();
	}
}

void ATCG_GameState::RefreshContinuousCursedUnitBonuses()
{
	// Burning and filtered Unit-count bonuses share the same continuous DEF slot,
	// so one complete pass must recompute both contributions together.
	RefreshContinuousBurningUnitBonuses();
}

int32 ATCG_GameState::GetBattleStepPlayer() const
{
	return IsValidPlayerIndex(CurrentTurnPlayerIndex)
		? CurrentTurnPlayerIndex
		: GetPlacementStepPlayer();
}

int32 ATCG_GameState::GetMaxBattleStepCount() const
{
	// The designated Battle player sweeps all four zones, then performs a second
	// lightweight sweep that only admits Units with a live additional-attack effect.
	return FieldZoneCount * 2;
}

void ATCG_GameState::RecordFieldCardSentToGraveyard(const int32 OwnerPlayerIndex)
{
	if (!IsValidPlayerIndex(OwnerPlayerIndex))
	{
		return;
	}
	FieldCardsSentToGraveyardThisRound[OwnerPlayerIndex]++;
	if (CurrentPhase == ETCGMatchPhase::Battle
		|| ActiveBattleAttackerCardInstanceId.IsValid())
	{
		FieldCardsSentToGraveyardDuringBattle[OwnerPlayerIndex]++;
	}
}

int32 ATCG_GameState::GetFieldCardsSentToGraveyardThisRound(const int32 PlayerIndex) const
{
	return IsValidPlayerIndex(PlayerIndex)
		? FieldCardsSentToGraveyardThisRound[PlayerIndex]
		: 0;
}

int32 ATCG_GameState::GetFieldCardsSentToGraveyardDuringBattle(const int32 PlayerIndex) const
{
	return IsValidPlayerIndex(PlayerIndex)
		? FieldCardsSentToGraveyardDuringBattle[PlayerIndex]
		: 0;
}

bool ATCG_GameState::CanCardAttackAdditionalTimeThisBattle(
	const FGuid& CardInstanceId) const
{
	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* TopCard = Card && Card->StackId.IsValid()
		? FindTopCardInStack(Card->StackId)
		: nullptr;
	if (!Card
		|| Card->Location != ETCGCardLocation::Board
		|| !TopCard
		|| TopCard->CardInstanceId != CardInstanceId)
	{
		return false;
	}

	TArray<FGuid> EffectSourceCardInstanceIds;
	TArray<FTCGCardEffectRef> EffectRefs;
	GetInheritedEffectRefsForUnit(
		CardInstanceId,
		EffectSourceCardInstanceIds,
		EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (EffectRef.MinimumControllerFieldCardsSentToGraveyardThisRound
			> GetFieldCardsSentToGraveyardThisRound(Card->OwnerPlayerIndex)
			|| EffectRef.MinimumControllerFieldCardsSentToGraveyardDuringBattle
				> GetFieldCardsSentToGraveyardDuringBattle(Card->OwnerPlayerIndex))
		{
			continue;
		}
		for (const FTCGEffectStep& Step : EffectRef.Steps)
		{
			if (Step.StepType == ETCGEffectStepType::GrantAdditionalBattleAttack)
			{
				return true;
			}
		}
	}
	return false;
}

bool ATCG_GameState::CanCardAttackThisTurn(
	const int32 PlayerIndex,
	const FGuid& CardInstanceId) const
{
	if (!CanPlayerActInPlacementStep(PlayerIndex) || !CardInstanceId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* TopCard = Card && Card->StackId.IsValid()
		? FindTopCardInStack(Card->StackId)
		: nullptr;
	if (!Card
		|| Card->OwnerPlayerIndex != PlayerIndex
		|| Card->Location != ETCGCardLocation::Board
		|| !IsFieldZoneForPlayer(Card->ZoneId, PlayerIndex)
		|| !TopCard
		|| TopCard->CardInstanceId != CardInstanceId)
	{
		return false;
	}

	const bool bAlreadyAttacked = CardsThatAttackedThisBattle.Contains(CardInstanceId);
	if (bAlreadyAttacked
		&& (CardsThatUsedAdditionalAttackThisBattle.Contains(CardInstanceId)
			|| !CanCardAttackAdditionalTimeThisBattle(CardInstanceId)))
	{
		return false;
	}

	if (ActionTurnSerial > 0
		&& Card->EnteredFieldActionTurnSerial == ActionTurnSerial)
	{
		bool bCanAttackFresh = Card->bGrantedCanAttackTurnPlayed;
		if (!bCanAttackFresh)
		{
			TArray<FGuid> EffectSourceCardInstanceIds;
			TArray<FTCGCardEffectRef> EffectRefs;
			GetInheritedEffectRefsForUnit(
				CardInstanceId,
				EffectSourceCardInstanceIds,
				EffectRefs);
			for (const FTCGCardEffectRef& EffectRef : EffectRefs)
			{
				for (const FTCGEffectStep& Step : EffectRef.Steps)
				{
					if (Step.StepType == ETCGEffectStepType::CanAttackTurnPlayed)
					{
						bCanAttackFresh = true;
						break;
					}
				}
				if (bCanAttackFresh)
				{
					break;
				}
			}
		}
		if (!bCanAttackFresh)
		{
			return false;
		}
	}

	TArray<FGuid> LegalTargets;
	GetLegalBattleTargetsForAttacker(PlayerIndex, CardInstanceId, LegalTargets);
	return !LegalTargets.IsEmpty();
}

bool ATCG_GameState::IsBattlePhaseComplete() const
{
	return BattleStepIndex >= GetMaxBattleStepCount();
}

bool ATCG_GameState::IsAwaitingBattleSelectionForPlayer(const int32 PlayerIndex) const
{
	return bLiveBattleSequenceActive
		&& (CurrentPhase == ETCGMatchPhase::Placement
			|| CurrentPhase == ETCGMatchPhase::Battle)
		&& IsValidPlayerIndex(PlayerIndex)
		&& CurrentTurnPlayerIndex == PlayerIndex
		&& BattleSelectionStage != ETCGBattleSelectionStage::None
		&& !PendingLiveBattleEvent.AttackerCardInstanceId.IsValid();
}

bool ATCG_GameState::IsCardEligibleForCurrentBattleSelection(
	const int32 PlayerIndex,
	const FGuid& CardInstanceId) const
{
	return CardInstanceId.IsValid()
		&& IsAwaitingBattleSelectionForPlayer(PlayerIndex)
		&& BattleEligibleCardInstanceIds.Contains(CardInstanceId);
}

void ATCG_GameState::GetLegalBattleTargetsForAttacker(
	const int32 AttackingPlayerIndex,
	const FGuid& AttackerCardInstanceId,
	TArray<FGuid>& OutTargetCardInstanceIds) const
{
	OutTargetCardInstanceIds.Reset();
	if (!IsValidPlayerIndex(AttackingPlayerIndex) || !AttackerCardInstanceId.IsValid())
	{
		return;
	}

	const FTCGCardInstance* Attacker = FindCardInstance(AttackerCardInstanceId);
	if (!Attacker
		|| Attacker->OwnerPlayerIndex != AttackingPlayerIndex
		|| Attacker->Location != ETCGCardLocation::Board
		|| !Attacker->StackId.IsValid())
	{
		return;
	}

	const FTCGCardInstance* CurrentTopCard = FindTopCardInStack(Attacker->StackId);
	if (!CurrentTopCard || CurrentTopCard->CardInstanceId != AttackerCardInstanceId)
	{
		return;
	}

	int32 AttackerFieldIndex = INDEX_NONE;
	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		if (Attacker->ZoneId == GetFieldZoneId(AttackingPlayerIndex, FieldIndex))
		{
			AttackerFieldIndex = FieldIndex;
			break;
		}
	}
	if (AttackerFieldIndex == INDEX_NONE)
	{
		return;
	}

	const int32 DefendingPlayerIndex = 1 - AttackingPlayerIndex;
	// Each player authors zones from their own seat, so mirror the column:
	// 1 faces 4 and 2 faces 3.
	const int32 DirectlyOppositeFieldIndex = GetOpposingFieldZoneIndex(AttackerFieldIndex);

	struct FAvailableBattleTarget
	{
		FGuid CardInstanceId;
		int32 FieldIndex = INDEX_NONE;
		int32 DistanceFromFront = MAX_int32;
		bool bHasTaunt = false;
	};

	auto DoesUnitHaveInheritedTaunt = [this](const FGuid& TopCardInstanceId)
	{
		TArray<FGuid> EffectSourceCardInstanceIds;
		TArray<FTCGCardEffectRef> EffectRefs;
		GetInheritedEffectRefsForUnit(
			TopCardInstanceId,
			EffectSourceCardInstanceIds,
			EffectRefs);
		for (const FTCGCardEffectRef& EffectRef : EffectRefs)
		{
			for (const FTCGEffectStep& Step : EffectRef.Steps)
			{
				if (Step.StepType == ETCGEffectStepType::Taunt)
				{
					return true;
				}
			}
		}
		return false;
	};

	TArray<FAvailableBattleTarget> AvailableTargets;
	for (int32 DefenderFieldIndex = 0; DefenderFieldIndex < FieldZoneCount; ++DefenderFieldIndex)
	{
		const FTCGCardInstance* Defender = FindTopCardInZone(
			GetFieldZoneId(DefendingPlayerIndex, DefenderFieldIndex));
		if (!Defender
			|| Defender->OwnerPlayerIndex != DefendingPlayerIndex
			|| Defender->Location != ETCGCardLocation::Board)
		{
			continue;
		}

		const int32 Distance = GetFieldZoneGridDistance(
			DefenderFieldIndex,
			DirectlyOppositeFieldIndex);
		FAvailableBattleTarget& Target = AvailableTargets.AddDefaulted_GetRef();
		Target.CardInstanceId = Defender->CardInstanceId;
		Target.FieldIndex = DefenderFieldIndex;
		Target.DistanceFromFront = Distance;
		Target.bHasTaunt = DoesUnitHaveInheritedTaunt(Defender->CardInstanceId);
	}

	if (AvailableTargets.IsEmpty())
	{
		return;
	}

	// Preserve a stable nearest-first order for automatic/fallback consumers, but
	// player-declared attacks may target any opposing active Unit on the field.
	AvailableTargets.Sort([](const FAvailableBattleTarget& Left, const FAvailableBattleTarget& Right)
	{
		if (Left.DistanceFromFront != Right.DistanceFromFront)
		{
			return Left.DistanceFromFront < Right.DistanceFromFront;
		}

		return Left.FieldIndex < Right.FieldIndex;
	});

	const bool bHasApplicableTaunt = AvailableTargets.ContainsByPredicate(
		[AttackerFieldIndex](const FAvailableBattleTarget& Target)
		{
			if (!Target.bHasTaunt)
			{
				return false;
			}

			const int32 TauntFacingAttackerIndex =
				ATCG_GameState::GetOpposingFieldZoneIndex(Target.FieldIndex);
			return ATCG_GameState::GetFieldZoneGridDistance(
				AttackerFieldIndex,
				TauntFacingAttackerIndex) <= 1;
		});

	for (const FAvailableBattleTarget& Target : AvailableTargets)
	{
		// Taunt only reaches enemies in the directly opposing or neighboring
		// columns. If one or more Taunts reach this attacker, every other Unit is
		// excluded; multiple applicable Taunts remain a valid player choice.
		if (!bHasApplicableTaunt
			|| (Target.bHasTaunt
				&& GetFieldZoneGridDistance(
					AttackerFieldIndex,
					GetOpposingFieldZoneIndex(Target.FieldIndex)) <= 1))
		{
			OutTargetCardInstanceIds.Add(Target.CardInstanceId);
		}
	}
}

void ATCG_GameState::CaptureBattleParticipants()
{
	Player0BattleParticipantCardInstanceIds.Reset();
	Player1BattleParticipantCardInstanceIds.Reset();

	for (int32 PlayerIndex = 0; PlayerIndex <= 1; ++PlayerIndex)
	{
		TArray<FGuid>& Participants = PlayerIndex == 0
			? Player0BattleParticipantCardInstanceIds
			: Player1BattleParticipantCardInstanceIds;
		for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
		{
			if (const FTCGCardInstance* TopCard = FindTopCardInZone(GetFieldZoneId(PlayerIndex, FieldIndex)))
			{
				Participants.Add(TopCard->CardInstanceId);
			}
		}
	}
}

void ATCG_GameState::BuildEligibleBattleAttackers(
	const int32 PlayerIndex,
	TArray<FGuid>& OutCardInstanceIds) const
{
	OutCardInstanceIds.Reset();
	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return;
	}

	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		const FTCGCardInstance* Card = FindTopCardInZone(
			GetFieldZoneId(PlayerIndex, FieldIndex));
		if (!Card
			|| Card->OwnerPlayerIndex != PlayerIndex
			|| Card->Location != ETCGCardLocation::Board
			|| !Card->StackId.IsValid()
			|| !IsFieldZoneForPlayer(Card->ZoneId, PlayerIndex))
		{
			continue;
		}

		if (CanCardAttackThisTurn(PlayerIndex, Card->CardInstanceId))
		{
			OutCardInstanceIds.Add(Card->CardInstanceId);
		}
	}
}

bool ATCG_GameState::PrepareCurrentBattleSelection()
{
	if (!HasAuthority()
		|| !bLiveBattleSequenceActive
		|| (CurrentPhase != ETCGMatchPhase::Placement
			&& CurrentPhase != ETCGMatchPhase::Battle)
		|| HasAnyPendingEffectChoice()
		|| PendingLiveBattleEvent.AttackerCardInstanceId.IsValid())
	{
		return false;
	}

	if (CurrentPhase == ETCGMatchPhase::Placement)
	{
		TArray<FGuid> EligibleAttackers;
		BuildEligibleBattleAttackers(CurrentTurnPlayerIndex, EligibleAttackers);
		SelectedBattleAttackerCardInstanceId.Invalidate();
		BattleEligibleCardInstanceIds = MoveTemp(EligibleAttackers);
		BattleSelectionStage = BattleEligibleCardInstanceIds.IsEmpty()
			? ETCGBattleSelectionStage::None
			: ETCGBattleSelectionStage::ChooseAttacker;
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return BattleSelectionStage == ETCGBattleSelectionStage::ChooseAttacker;
	}

	while (!IsBattlePhaseComplete())
	{
		const int32 AttackingPlayerIndex = GetBattleStepPlayer();
		const bool bAdditionalAttackSweep = BattleStepIndex >= FieldZoneCount;
		const int32 AttackerFieldIndex = BattleStepIndex % FieldZoneCount;
		const FTCGCardInstance* Attacker = FindTopCardInZone(
			GetFieldZoneId(AttackingPlayerIndex, AttackerFieldIndex));

		if (Attacker
			&& Attacker->OwnerPlayerIndex == AttackingPlayerIndex
			&& Attacker->Location == ETCGCardLocation::Board
			&& ((!bAdditionalAttackSweep
					&& !CardsThatAttackedThisBattle.Contains(Attacker->CardInstanceId))
				|| (bAdditionalAttackSweep
					&& CardsThatAttackedThisBattle.Contains(Attacker->CardInstanceId)
					&& !CardsThatUsedAdditionalAttackThisBattle.Contains(Attacker->CardInstanceId)
					&& CanCardAttackAdditionalTimeThisBattle(Attacker->CardInstanceId))))
		{
			TArray<FGuid> LegalTargets;
			GetLegalBattleTargetsForAttacker(
				AttackingPlayerIndex,
				Attacker->CardInstanceId,
				LegalTargets);
			if (!LegalTargets.IsEmpty())
			{
				// Keep the existing declaration helper as the single presentation and
				// timing entry point, but feed it the deterministic automatic pairing.
				SelectedBattleAttackerCardInstanceId = Attacker->CardInstanceId;
				if (BeginSelectedLiveBattleDeclaration(LegalTargets[0]))
				{
					UE_LOG(LogTemp, Display,
						TEXT("TCG Live: Automatic battle R%d Lane=%d P%d Attacker=%s Defender=%s"),
						RoundNumber,
						AttackerFieldIndex + 1,
						AttackingPlayerIndex,
						*Attacker->CardInstanceId.ToString(),
						*LegalTargets[0].ToString());
					return true;
				}

				SelectedBattleAttackerCardInstanceId.Invalidate();
			}
		}

		// An empty lane, a Unit already used after a zone-moving effect, or an
		// opponent with no remaining Unit has no battle animation to present.
		UE_LOG(LogTemp, Display,
			TEXT("TCG Live: Automatic battle lane skipped R%d Lane=%d P%d Reason=NoLegalPair"),
			RoundNumber,
			BattleStepIndex + 1,
			AttackingPlayerIndex);
		BattleStepIndex++;
	}

	FinishLiveBattleSequence();
	return false;
}

bool ATCG_GameState::SubmitBattleCardSelection(
	const int32 PlayerIndex,
	const FGuid& CardInstanceId)
{
	if (!HasAuthority()
		|| !CardInstanceId.IsValid()
		|| !IsAwaitingBattleSelectionForPlayer(PlayerIndex)
		|| HasAnyPendingEffectChoice()
		|| PendingLiveBattleEvent.AttackerCardInstanceId.IsValid())
	{
		return false;
	}

	if (BattleSelectionStage == ETCGBattleSelectionStage::ChooseAttacker)
	{
		if (!BattleEligibleCardInstanceIds.Contains(CardInstanceId))
		{
			return false;
		}

		TArray<FGuid> LegalTargets;
		GetLegalBattleTargetsForAttacker(PlayerIndex, CardInstanceId, LegalTargets);
		if (LegalTargets.IsEmpty())
		{
			// Board state changed before the click reached authority. Rebuild from
			// current state instead of opening an impossible target prompt.
			BattleSelectionStage = ETCGBattleSelectionStage::None;
			BattleEligibleCardInstanceIds.Reset();
			PrepareCurrentBattleSelection();
			return false;
		}

		SelectedBattleAttackerCardInstanceId = CardInstanceId;
		BattleSelectionStage = ETCGBattleSelectionStage::ChooseTarget;
		BattleEligibleCardInstanceIds = MoveTemp(LegalTargets);
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return true;
	}

	if (BattleSelectionStage != ETCGBattleSelectionStage::ChooseTarget
		|| !SelectedBattleAttackerCardInstanceId.IsValid())
	{
		return false;
	}

	// Clicking the selected attacker again cancels target selection and returns to
	// the always-available attacker glow. Declaring an attack remains optional.
	if (CardInstanceId == SelectedBattleAttackerCardInstanceId)
	{
		TArray<FGuid> EligibleAttackers;
		BuildEligibleBattleAttackers(PlayerIndex, EligibleAttackers);
		if (EligibleAttackers.IsEmpty())
		{
			BattleSelectionStage = ETCGBattleSelectionStage::None;
			SelectedBattleAttackerCardInstanceId.Invalidate();
			BattleEligibleCardInstanceIds.Reset();
			PrepareCurrentBattleSelection();
			return false;
		}

		BattleSelectionStage = ETCGBattleSelectionStage::ChooseAttacker;
		SelectedBattleAttackerCardInstanceId.Invalidate();
		BattleEligibleCardInstanceIds = MoveTemp(EligibleAttackers);
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return true;
	}

	TArray<FGuid> CurrentLegalTargets;
	GetLegalBattleTargetsForAttacker(
		PlayerIndex,
		SelectedBattleAttackerCardInstanceId,
		CurrentLegalTargets);
	if (!CurrentLegalTargets.Contains(CardInstanceId))
	{
		if (CurrentLegalTargets.IsEmpty())
		{
			BattleSelectionStage = ETCGBattleSelectionStage::None;
			SelectedBattleAttackerCardInstanceId.Invalidate();
			BattleEligibleCardInstanceIds.Reset();
			PrepareCurrentBattleSelection();
			return false;
		}

		BattleEligibleCardInstanceIds = MoveTemp(CurrentLegalTargets);
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return false;
	}

	return BeginSelectedLiveBattleDeclaration(CardInstanceId);
}

bool ATCG_GameState::BeginSelectedLiveBattleDeclaration(const FGuid& DefenderCardInstanceId)
{
	FTCGBattlePresentationEvent Event;
	if (!UTCG_BattleResolver::BuildBattleDeclaration(
			this,
			SelectedBattleAttackerCardInstanceId,
			DefenderCardInstanceId,
			Event))
	{
		BattleSelectionStage = ETCGBattleSelectionStage::None;
		SelectedBattleAttackerCardInstanceId.Invalidate();
		BattleEligibleCardInstanceIds.Reset();
		return false;
	}

	const bool bHadAlreadyAttacked = CardsThatAttackedThisBattle.Contains(
		SelectedBattleAttackerCardInstanceId);
	if (CurrentPhase == ETCGMatchPhase::Placement)
	{
		if (bHadAlreadyAttacked
			&& (!CanCardAttackAdditionalTimeThisBattle(SelectedBattleAttackerCardInstanceId)
				|| CardsThatUsedAdditionalAttackThisBattle.Contains(
					SelectedBattleAttackerCardInstanceId)))
		{
			// This should have been rejected by CanCardAttackThisTurn, but retain an
			// authority-side guard if state changed between selection clicks.
			return false;
		}
		if (bHadAlreadyAttacked)
		{
			CardsThatUsedAdditionalAttackThisBattle.Add(
				SelectedBattleAttackerCardInstanceId);
		}
	}
	else if (BattleStepIndex >= FieldZoneCount)
	{
		CardsThatUsedAdditionalAttackThisBattle.Add(SelectedBattleAttackerCardInstanceId);
	}
	CardsThatAttackedThisBattle.Add(SelectedBattleAttackerCardInstanceId);
	BattleSelectionStage = ETCGBattleSelectionStage::None;
	SelectedBattleAttackerCardInstanceId.Invalidate();
	BattleEligibleCardInstanceIds.Reset();
	// Keep the designated Battle player stable across all four automatic zones.

	Event.DurationSeconds = FMath::Max(0.4f, BattleAttackPresentationSeconds);
	PendingLiveBattleEvent = Event;
	NotifyBattlePresentationStarted(Event);
	ForceNetUpdate();
	RefreshBattleSelectionClients();

	GetWorldTimerManager().SetTimer(
		LiveBattleSequenceTimerHandle,
		this,
		&ATCG_GameState::ResolveCurrentLiveBattleDeclaration,
		(Event.DurationSeconds * TCGPresentationTiming::BattleImpactNormalizedTime) + 0.03f,
		false);
	return true;
}

void ATCG_GameState::RefreshBattleSelectionClients() const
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
		}
	}
}

bool ATCG_GameState::AdvancePlacementStep()
{
	if (bPlacementTransitionPending || bPlacementTurnDrawPending)
	{
		return false;
	}
	if (bNonFinalEndTurnContinuationPending)
	{
		return ContinuePendingNonFinalEndTurn();
	}

	if (HasAnyPendingEffectChoice())
	{
		if (bLogPlacementFlow)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Placement advance paused PendingDiscard Player=%d Count=%d"), PendingDiscardChoice.PlayerIndex, PendingDiscardChoice.RequiredCount);
		}
		return false;
	}

	if (CurrentPhase != ETCGMatchPhase::Placement || IsPlacementPhaseComplete()) return false;

	// Burn belongs to the outgoing placement turn. Resolve its complete status
	// window before exposing the next player/step. A Burn-triggered death may open
	// an On Death target choice, in which case the ordinary placement resume path
	// retries this same step after that choice completes.
	const int32 EndingPlayerIndex = GetPlacementStepPlayer();
	const bool bCompletesRoundAfterAdvance =
		PlacementStepIndex + 1 >= GetMaxPlacementStepCount();
	ProcessEndOfPlacementTurnStatuses(EndingPlayerIndex);
	if (HasAnyPendingEffectChoice()
		|| bHasSuspendedEffectResolution
		|| EffectChainResolutionDepth != 0
		|| !DeferredEffectChains.IsEmpty())
	{
		bEndTurnPendingAfterChoice = true;
		return false;
	}

	ResolveControllerTurnEndEffects(EndingPlayerIndex);
	if (HasAnyPendingEffectChoice()
		|| bHasSuspendedEffectResolution
		|| EffectChainResolutionDepth != 0
		|| !DeferredEffectChains.IsEmpty())
	{
		bEndTurnPendingAfterChoice = true;
		return false;
	}

	// A non-final action turn has no round-wide End Phase effects after its status
	// window, so its Ward assessment is safe now. The final action turn defers the
	// same assessment until ResolveEndPhaseEffects and every resulting response are
	// completely idle; checking here would inspect an intermediate board state.
	if (!bCompletesRoundAfterAdvance)
	{
		bNonFinalEndTurnContinuationPending = true;
		bPendingNonFinalWardAssessmentComplete = false;
		PendingNonFinalEndTurnPlayerIndex = EndingPlayerIndex;
		return ContinuePendingNonFinalEndTurn();
	}
	return FinalizePlacementStepAdvance(EndingPlayerIndex);
}

bool ATCG_GameState::ContinuePendingNonFinalEndTurn()
{
	if (!HasAuthority()
		|| !bNonFinalEndTurnContinuationPending
		|| !IsValidPlayerIndex(PendingNonFinalEndTurnPlayerIndex)
		|| CurrentPhase != ETCGMatchPhase::Placement
		|| IsPlacementPhaseComplete()
		|| GetPlacementStepPlayer() != PendingNonFinalEndTurnPlayerIndex)
	{
		ClearPendingNonFinalEndTurnContinuation();
		return false;
	}

	if (HasAnyPendingEffectChoice()
		|| bHasSuspendedEffectResolution
		|| EffectChainResolutionDepth != 0
		|| !DeferredEffectChains.IsEmpty())
	{
		bEndTurnPendingAfterChoice = true;
		return false;
	}

	// Status damage and every resulting Board -> Grave movement have already been
	// committed. Wait their additive presentation deadline before inspecting the
	// now-final board, but retain this continuation so the status window is never
	// processed a second time when the timer fires.
	const float RemainingPresentationSeconds =
		GetRemainingEffectPresentationHoldSeconds();
	if (RemainingPresentationSeconds > KINDA_SMALL_NUMBER && GetWorld())
	{
		GetWorldTimerManager().SetTimer(
			NonFinalEndTurnPresentationTimerHandle,
			this,
			&ATCG_GameState::ResumePendingNonFinalEndTurnAfterPresentation,
			RemainingPresentationSeconds,
			false);
		return false;
	}

	const int32 EndingPlayerIndex = PendingNonFinalEndTurnPlayerIndex;
	ClearBattlePhaseTemporaryAttackBoosts();

	if (!bPendingNonFinalWardAssessmentComplete)
	{
		// Mark before applying: a nonlethal break can synchronously open the mandatory
		// Extra Deck choice, whose completion resumes this exact post-status stage.
		bPendingNonFinalWardAssessmentComplete = true;
		ApplyEmptyBoardWardLossAfterTurn(EndingPlayerIndex, true);
		if (HasAnyPendingEffectChoice()
			|| bHasSuspendedEffectResolution
			|| EffectChainResolutionDepth != 0
			|| !DeferredEffectChains.IsEmpty())
		{
			bEndTurnPendingAfterChoice = true;
			return false;
		}
	}

	if (IsMatchOver())
	{
		ClearPendingNonFinalEndTurnContinuation();
		return true;
	}
	if (IsWardBreakPresentationAwaitingClientStart())
	{
		GetWorldTimerManager().SetTimer(
			NonFinalEndTurnPresentationTimerHandle,
			this,
			&ATCG_GameState::ResumePendingNonFinalEndTurnAfterPresentation,
			0.05f,
			false);
		return false;
	}

	// A Ward break starts its own match-wide cue (and may move an Extra Deck reward
	// after a choice). Keep the incoming turn and its draw behind that newly-added
	// presentation time just as the final End Phase path does.
	const float RemainingPostAssessmentPresentationSeconds =
		GetRemainingEffectPresentationHoldSeconds();
	if (RemainingPostAssessmentPresentationSeconds > KINDA_SMALL_NUMBER && GetWorld())
	{
		GetWorldTimerManager().SetTimer(
			NonFinalEndTurnPresentationTimerHandle,
			this,
			&ATCG_GameState::ResumePendingNonFinalEndTurnAfterPresentation,
			RemainingPostAssessmentPresentationSeconds,
			false);
		return false;
	}
	if (!BeginPendingWardBreakRewardAfterPresentation())
	{
		bEndTurnPendingAfterChoice = true;
		return false;
	}

	ClearPendingNonFinalEndTurnContinuation();
	return FinalizePlacementStepAdvance(EndingPlayerIndex);
}

void ATCG_GameState::ResumePendingNonFinalEndTurnAfterPresentation()
{
	if (!HasAuthority())
	{
		return;
	}

	if (ContinuePendingNonFinalEndTurn())
	{
		ContinueLiveMatchAfterPlacement();
	}
	ForceNetUpdate();
	RefreshBattleSelectionClients();
}

void ATCG_GameState::ClearPendingNonFinalEndTurnContinuation()
{
	if (GetWorld())
	{
		GetWorldTimerManager().ClearTimer(NonFinalEndTurnPresentationTimerHandle);
	}
	bNonFinalEndTurnContinuationPending = false;
	bPendingNonFinalWardAssessmentComplete = false;
	PendingNonFinalEndTurnPlayerIndex = INDEX_NONE;
}

bool ATCG_GameState::FinalizePlacementStepAdvance(const int32 EndingPlayerIndex)
{
	if (!HasAuthority() || !IsValidPlayerIndex(EndingPlayerIndex))
	{
		return false;
	}

	if (IsMatchOver())
	{
		ForceNetUpdate();
		RefreshBattleSelectionClients();
		return true;
	}
	if (CurrentPhase != ETCGMatchPhase::Placement
		|| IsPlacementPhaseComplete()
		|| GetPlacementStepPlayer() != EndingPlayerIndex)
	{
		return false;
	}

	ClearBattlePhaseTemporaryAttackBoosts();
	bLiveBattleSequenceActive = false;
	PlacementStepIndex++;
	ActionTurnSerial++;
	TurnNumber = ActionTurnSerial;
	if (IsPlacementPhaseComplete())
	{
		CurrentTurnPlayerIndex = INDEX_NONE;
		SetPhase(ETCGMatchPhase::RoundEnd);
		PendingEndPhaseWardEndingPlayerIndex = EndingPlayerIndex;
		ForceNetUpdate();
		ResolveEndPhaseEffects();
		CompleteEndPhaseTransition();
		return true;
	}

	// Lane usage belongs to one normal placement turn, not the whole round. Keep
	// the outgoing player's list intact while their play/effects finish, then
	// release the lanes when that player comes around again. This applies equally
	// to an empty-zone play and to an overlay play.
	TArray<int32>& IncomingPlayerUsedZones = GetPlacementStepPlayer() == 0
		? Player0PlacementFieldZonesUsedThisRound
		: Player1PlacementFieldZonesUsedThisRound;
	IncomingPlayerUsedZones.Reset();

	// The next player becomes actionable only after their one-card turn draw lands.
	SetCurrentTurnPlayer(INDEX_NONE);
	return true;
}

void ATCG_GameState::SchedulePlacementAdvanceAfterSlam()
{
	if (!HasAuthority()
		|| IsMatchOver()
		|| CurrentPhase != ETCGMatchPhase::Placement
		|| IsPlacementPhaseComplete()
		|| bPlacementTransitionPending)
	{
		return;
	}

	bPlacementTransitionPending = true;
	ForceNetUpdate();

	const float SlamSeconds = FMath::Max(0.01f, PlacementSlamPresentationSeconds);
	// The committed play movement registers the slam itself, followed by any
	// activation/play beats produced by the card. Keep SlamSeconds as a safe
	// fallback for non-presented/debug placement paths without double-counting it.
	const float QueuedPresentationSeconds = FMath::Max(
		SlamSeconds,
		GetRemainingEffectPresentationHoldSeconds());
	const float PostSlamHoldSeconds = FMath::Max(0.0f, PostPlacementSlamTurnDelaySeconds);
	GetWorldTimerManager().SetTimer(
		PlacementAdvanceTimerHandle,
		this,
		&ATCG_GameState::CompletePlacementAdvanceAfterSlam,
		QueuedPresentationSeconds + PostSlamHoldSeconds,
		false);

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Live: Placement turn held for queued presentation %.2fs + pause %.2fs"),
		QueuedPresentationSeconds,
		PostSlamHoldSeconds);
}

void ATCG_GameState::CompletePlacementAdvanceAfterSlam()
{
	if (!HasAuthority() || !bPlacementTransitionPending)
	{
		return;
	}

	bPlacementTransitionPending = false;
	if (IsMatchOver() || CurrentPhase != ETCGMatchPhase::Placement || HasAnyPendingEffectChoice())
	{
		bPlacementAdvancePausedForChoice =
			!IsMatchOver()
			&& CurrentPhase == ETCGMatchPhase::Placement
			&& HasAnyPendingEffectChoice();
		ForceNetUpdate();
		return;
	}

	// The placement animation temporarily closes ordinary input. Rebuild attack
	// readiness after reopening it so a play can be followed by an attack.
	PrepareCurrentBattleSelection();
	ForceNetUpdate();

	// The placed card was replicated at the start of the hold so both clients could
	// finish its slam. Refresh only now to reveal the next player/step.
	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
			{
				Controller->ClientRefreshMatchHUD();
			}
		}
	}
}

void ATCG_GameState::ResumeLiveFlowAfterEffectChoice()
{
	if (!HasAuthority() || IsMatchOver() || HasAnyPendingEffectChoice())
	{
		return;
	}

	if (CurrentPhase == ETCGMatchPhase::Placement)
	{
		if (bEndTurnPendingAfterChoice)
		{
			bEndTurnPendingAfterChoice = false;
			const bool bPlacementStepAdvanced =
				bNonFinalEndTurnContinuationPending
					? ContinuePendingNonFinalEndTurn()
					: AdvancePlacementStep();
			if (bPlacementStepAdvanced)
			{
				ContinueLiveMatchAfterPlacement();
			}
			ForceNetUpdate();
			return;
		}
		if (bPlacementAdvancePausedForChoice)
		{
			bPlacementAdvancePausedForChoice = false;
			if (!bPlacementTransitionPending)
			{
				PrepareCurrentBattleSelection();
			}
			ForceNetUpdate();
		}
	}

	if ((CurrentPhase == ETCGMatchPhase::Placement
			|| CurrentPhase == ETCGMatchPhase::Battle)
		&& bLiveBattleSequenceActive)
	{
		const float ResumeDelaySeconds = FMath::Max(
			0.01f,
			GetRemainingEffectPresentationHoldSeconds());

		// These flags are authoritative continuations of the declaration that opened
		// the choice. They own the shared timer even if its previous presentation
		// callback is still active; gating them behind that timer can strand the
		// declaration forever after the resumed effect fizzles.
		if (bBattleDeclarationPausedBeforeComparison)
		{
			GetWorldTimerManager().ClearTimer(LiveBattleSequenceTimerHandle);
			GetWorldTimerManager().SetTimer(
				LiveBattleSequenceTimerHandle,
				this,
				&ATCG_GameState::ResolveCurrentLiveBattleDeclaration,
				ResumeDelaySeconds,
				false);
			return;
		}
		if (bBattleDeclarationResultPendingAfterChoice)
		{
			GetWorldTimerManager().ClearTimer(LiveBattleSequenceTimerHandle);
			bBattleDeclarationResultPendingAfterChoice = false;
			// A suspended destruction response may have revived or moved a card.
			// Rebuild the cue from final authoritative locations before showing it.
			RefreshPendingLiveBattleResultCue(bPendingLiveBattleResolved);
			CompleteCurrentLiveBattleDeclarationPresentation();
			return;
		}

		if (!GetWorldTimerManager().IsTimerActive(LiveBattleSequenceTimerHandle))
		{
			GetWorldTimerManager().SetTimer(
				LiveBattleSequenceTimerHandle,
				this,
				&ATCG_GameState::AdvanceLiveBattleSequence,
				ResumeDelaySeconds,
				false);
		}
		return;
	}

	if (CurrentPhase == ETCGMatchPhase::RoundEnd)
	{
		CompleteEndPhaseTransition();
	}
}

FTCGCardInstance& ATCG_GameState::AddCardInstance(
	FName CardDefinitionId,
	ETCGCardElement Element,
	int32 BaseAttack,
	int32 OwnerPlayerIndex,
	ETCGCardLocation StartingLocation,
	int32 Cost,
	int32 BaseDefense)
{
	FTCGCardInstance NewCard;
	NewCard.CardDefinitionId = CardDefinitionId;
	NewCard.Element = Element;
	NewCard.BaseAttack = BaseAttack;
	NewCard.BaseDefense = BaseDefense > 0 ? BaseDefense : FMath::Max(1, BaseAttack);
	NewCard.CurrentDefense = NewCard.BaseDefense;
	NewCard.Cost = Cost;
	NewCard.OwnerPlayerIndex = OwnerPlayerIndex;
	NewCard.OriginalOwnerPlayerIndex = OwnerPlayerIndex;
	NewCard.Location = StartingLocation;
	NewCard.LocationIndex = GetNextLocationIndex(OwnerPlayerIndex, StartingLocation);
	NewCard.ZoneId = NAME_None;
	NewCard.StackId.Invalidate();
	NewCard.StackIndex = INDEX_NONE;
	return MatchCards.Add_GetRef(NewCard);
}

FTCGCardInstance* ATCG_GameState::AddCardInstanceFromDefinition(const UTCG_CardDefinition* CardDefinition, int32 OwnerPlayerIndex,
	ETCGCardLocation StartingLocation)
{
	if (!CardDefinition) return nullptr;
	return &AddCardInstance(
		CardDefinition->CardDefinitionId,
		CardDefinition->Element,
		CardDefinition->BaseAttack,
		OwnerPlayerIndex,
		StartingLocation,
		CardDefinition->Cost,
		CardDefinition->BaseDefense);
}

FTCGCardInstance& ATCG_GameState::AddDebugCardInstance(FName CardDefinitionId, ETCGCardElement FallbackElement,
	int32 FallbackBaseAttack, int32 OwnerPlayerIndex, ETCGCardLocation StartingLocation)
{
	if (const UTCG_CardDefinition* CardDefinition = FindDebugCardDefinitionById(CardDefinitionId))
	{
		if (FTCGCardInstance* CardInstance = AddCardInstanceFromDefinition(CardDefinition, OwnerPlayerIndex, StartingLocation))
		{
			if (bLogCardSetupDetails)
			{
				UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Added card %s P%d ATK %d Effects %d"), *CardInstance->CardDefinitionId.ToString(), OwnerPlayerIndex, CardInstance->BaseAttack, CardDefinition->Effects.Num());
			}
			return *CardInstance;
		}
	}

	FTCGCardInstance& CardInstance = AddCardInstance(CardDefinitionId, FallbackElement, FallbackBaseAttack, OwnerPlayerIndex, StartingLocation);
	UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Added fallback card %s P%d ATK %d"), *CardInstance.CardDefinitionId.ToString(), OwnerPlayerIndex, CardInstance.BaseAttack);
	return CardInstance;
}

FTCGCardInstance* ATCG_GameState::FindCardInstance(const FGuid& CardInstanceId)
{
	return UTCG_CardQueryService::FindCardInstance(this, CardInstanceId);
}

const FTCGCardInstance* ATCG_GameState::FindCardInstance(const FGuid& CardInstanceId) const
{
	return UTCG_CardQueryService::FindCardInstance(this, CardInstanceId);
}

FTCGCardInstance* ATCG_GameState::FindTopCardInStack(const FGuid& StackId)
{
	return UTCG_CardQueryService::FindTopCardInStack(this, StackId);
}

const FTCGCardInstance* ATCG_GameState::FindTopCardInStack(const FGuid& StackId) const
{
	return UTCG_CardQueryService::FindTopCardInStack(this, StackId);
}

bool ATCG_GameState::CanPlaceCardOnStack(const FGuid& CardInstanceId, const FGuid& TargetStackId) const
{
	const FTCGCardInstance* CardToPlace = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* CurrentActiveCard = FindTopCardInStack(TargetStackId);
	return CardToPlace
		&& CurrentActiveCard
		&& CardToPlace->Location != ETCGCardLocation::Board
		&& CurrentActiveCard->Location == ETCGCardLocation::Board
		&& CurrentActiveCard->StackId == TargetStackId
		&& CurrentActiveCard->OwnerPlayerIndex == CardToPlace->OwnerPlayerIndex
		&& IsFieldZoneForPlayer(CurrentActiveCard->ZoneId, CardToPlace->OwnerPlayerIndex)
		&& CardToPlace->Element == CurrentActiveCard->Element
		&& CardToPlace->Cost > CurrentActiveCard->Cost;
}

bool ATCG_GameState::CanPlaceCardOnStackIgnoringElement(
	const FGuid& CardInstanceId,
	const FGuid& TargetStackId) const
{
	const FTCGCardInstance* CardToPlace = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* CurrentActiveCard = FindTopCardInStack(TargetStackId);
	return CardToPlace
		&& CurrentActiveCard
		&& CardToPlace->Location != ETCGCardLocation::Board
		&& CurrentActiveCard->Location == ETCGCardLocation::Board
		&& CurrentActiveCard->StackId == TargetStackId
		&& CurrentActiveCard->OwnerPlayerIndex == CardToPlace->OwnerPlayerIndex
		&& IsFieldZoneForPlayer(CurrentActiveCard->ZoneId, CardToPlace->OwnerPlayerIndex)
		&& CardToPlace->Cost > CurrentActiveCard->Cost;
}

bool ATCG_GameState::PlaceCardAsNewStack(const FGuid& CardInstanceId, FName ZoneId)
{
	FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	if (!Card || Card->Location == ETCGCardLocation::Board) return false;
	if (!IsFieldZoneForPlayer(ZoneId, Card->OwnerPlayerIndex))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Placement: New Unit rejected Card=%s Cost=%d Zone=%s Reason=InvalidOwnedFieldZone"),
			*Card->CardDefinitionId.ToString(),
			Card->Cost,
			*ZoneId.ToString());
		return false;
	}

	FGuid ExistingStackId;
	if (FindStackIdInZone(ZoneId, ExistingStackId))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG Placement: New Unit rejected Card=%s Cost=%d Zone=%s Reason=ZoneNotEmpty"),
			*Card->CardDefinitionId.ToString(),
			Card->Cost,
			*ZoneId.ToString());
		return false;
	}

	const FTCGCardInstance BeforeSnapshot = *Card;
	if (BeforeSnapshot.Location != ETCGCardLocation::Board)
	{
		Card->CurrentDefense = FMath::Max(
			0,
			Card->BaseDefense + Card->DefenseModifier);
		Card->BurnStacks.Reset();
		Card->BurnTickSerial = 0;
		Card->LastBurnTickDamage = 0;
		Card->BurnRemainingTurns = 0;
		Card->BurnDamagePerTick = 0;
		Card->BurnAppliedPlacementStepIndex = INDEX_NONE;
		Card->GrantedBurnAdjacentAlliesOnDeathTurns = 0;
		Card->bCursed = false;
		Card->bWasCursedWhenDestroyed = false;
		Card->GrantedDeathwatchAttackBonus = 0;
		Card->GrantedDeathwatchDefenseBonus = 0;
		Card->EnteredFieldActionTurnSerial = ActionTurnSerial;
		Card->bGrantedCanAttackTurnPlayed = false;
	}
	Card->Location = ETCGCardLocation::Board;
	Card->LocationIndex = INDEX_NONE;
	Card->ZoneId = ZoneId;
	Card->StackId = FGuid::NewGuid();
	Card->StackIndex = 0;
	RefreshContinuousCursedUnitBonuses();
	NotifyCardMovementPresentation(
		BeforeSnapshot,
		*Card,
		ETCGCardMoveReason::Unspecified);
	return true;
}

bool ATCG_GameState::PlaceCardOnStack(
	const FGuid& CardInstanceId,
	const FGuid& TargetStackId,
	const bool bIgnoreElementRestriction,
	const bool bIgnoreCostRestriction)
{
	FTCGCardInstance* CardToPlace = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* CurrentActiveCard = FindTopCardInStack(TargetStackId);
	if (!CardToPlace
		|| !CurrentActiveCard
		|| CardToPlace->Location == ETCGCardLocation::Board
		|| CurrentActiveCard->Location != ETCGCardLocation::Board
		|| CurrentActiveCard->StackId != TargetStackId
		|| CurrentActiveCard->OwnerPlayerIndex != CardToPlace->OwnerPlayerIndex
		|| !IsFieldZoneForPlayer(CurrentActiveCard->ZoneId, CardToPlace->OwnerPlayerIndex)
		|| (!bIgnoreElementRestriction && CardToPlace->Element != CurrentActiveCard->Element)
		|| (!bIgnoreCostRestriction && CardToPlace->Cost <= CurrentActiveCard->Cost))
	{
		return false;
	}

	const FTCGCardInstance BeforeSnapshot = *CardToPlace;
	const FName TargetZoneId = CurrentActiveCard->ZoneId;
	const int32 NewStackIndex = CurrentActiveCard->StackIndex + 1;
	if (BeforeSnapshot.Location != ETCGCardLocation::Board)
	{
		CardToPlace->CurrentDefense = FMath::Max(
			0,
			CardToPlace->BaseDefense + CardToPlace->DefenseModifier);
		CardToPlace->BurnStacks.Reset();
		CardToPlace->BurnTickSerial = 0;
		CardToPlace->LastBurnTickDamage = 0;
		CardToPlace->BurnRemainingTurns = 0;
		CardToPlace->BurnDamagePerTick = 0;
		CardToPlace->BurnAppliedPlacementStepIndex = INDEX_NONE;
		CardToPlace->GrantedBurnAdjacentAlliesOnDeathTurns = 0;
		CardToPlace->bCursed = false;
		CardToPlace->bWasCursedWhenDestroyed = false;
		CardToPlace->GrantedDeathwatchAttackBonus = 0;
		CardToPlace->GrantedDeathwatchDefenseBonus = 0;
		CardToPlace->EnteredFieldActionTurnSerial = ActionTurnSerial;
		CardToPlace->bGrantedCanAttackTurnPlayed = false;
	}
	CardToPlace->Location = ETCGCardLocation::Board;
	CardToPlace->LocationIndex = INDEX_NONE;
	CardToPlace->ZoneId = TargetZoneId;
	CardToPlace->StackId = TargetStackId;
	CardToPlace->StackIndex = NewStackIndex;
	RefreshContinuousCursedUnitBonuses();
	NotifyCardMovementPresentation(
		BeforeSnapshot,
		*CardToPlace,
		ETCGCardMoveReason::Unspecified);
	return true;
}


namespace
{
static bool DoesPlayedCardMatchTriggerFilterForEffect(
const ATCG_GameState* GameState,
const FTCGCardInstance& PlayedCard,
const FTCGEffectTargetFilter& Filter,
int32 ControllerPlayerIndex,
const FGuid& SourceCardInstanceId)
{
const int32 RequiredOwner =
Filter.OwnerMode == ETCGEffectTargetMode::Opponent
? 1 - ControllerPlayerIndex
: ControllerPlayerIndex;

// "When you play a Unit" is an external witness trigger. The newly played
// card was not present to witness its own play; self-play behavior belongs on
// that card's OnPlay effect instead. This invariant is deliberately independent
// of per-asset filters so every present and future watcher follows the same rule.
if (PlayedCard.CardInstanceId == SourceCardInstanceId) return false;
if (PlayedCard.OwnerPlayerIndex != RequiredOwner) return false;
if (Filter.RequiredLocation != ETCGCardLocation::None && PlayedCard.Location != Filter.RequiredLocation) return false;
if (Filter.bRequireElement && PlayedCard.Element != Filter.RequiredElement) return false;
if (!UTCG_CardQueryService::DoesCardMatchKindFilter(GameState, PlayedCard, Filter)) return false;
if (Filter.bExcludeSourceCard && PlayedCard.CardInstanceId == SourceCardInstanceId) return false;
if (Filter.bRequireMinimumCost && PlayedCard.Cost < Filter.MinimumCost) return false;
if (Filter.bRequireMaximumCost && PlayedCard.Cost > Filter.MaximumCost) return false;
if (!Filter.NameContains.IsEmpty() && !PlayedCard.CardDefinitionId.ToString().Contains(Filter.NameContains, ESearchCase::IgnoreCase)) return false;

if (Filter.bRequirePrintedOnPlayEffect)
{
	TArray<FTCGCardEffectRef> PrintedEffectRefs;
	GameState->GetPrintedEffectRefsForCard(PlayedCard, PrintedEffectRefs);
	const bool bHasOnPlayEffect = PrintedEffectRefs.ContainsByPredicate(
		[GameState](const FTCGCardEffectRef& EffectRef)
		{
			return GameState->DoesCardEffectMatchTrigger(
				EffectRef,
				ETCGEffectTrigger::OnPlay);
		});
	if (!bHasOnPlayEffect) return false;
}

if (Filter.bRequireTopCard && PlayedCard.Location == ETCGCardLocation::Board)
{
const FTCGCardInstance* TopCard = GameState ? GameState->FindTopCardInStack(PlayedCard.StackId) : nullptr;
if (!TopCard || TopCard->CardInstanceId != PlayedCard.CardInstanceId)
{
return false;
}
}

return true;
}

static bool HasValidImmediateUnitPlayedPassiveContract(
	const FTCGCardEffectRef& EffectRef)
{
	if (!EffectRef.bResolveImmediatelyAsPassive
		|| EffectRef.bOptional
		|| EffectRef.bOncePerTurn
		|| (EffectRef.Trigger != ETCGEffectTrigger::OnYourUnitPlayed
			&& EffectRef.Trigger != ETCGEffectTrigger::OnOpponentUnitPlayed)
		|| EffectRef.Steps.Num() != 1)
	{
		return false;
	}

	const FTCGEffectStep& Step = EffectRef.Steps[0];
	return Step.Timing == ETCGEffectStepTiming::Resolution
		&& Step.StepType == ETCGEffectStepType::ModifyAttack
		&& Step.TargetMode == ETCGEffectTargetMode::SourceCard
		&& Step.ValueMode == ETCGEffectValueMode::Fixed
		&& Step.SelectionMode == ETCGEffectSelectionMode::Automatic;
}

/**
 * Handles a unit-play watcher authored as a silent passive. Returning true means
 * the effect was consumed by this path, including malformed authoring that must
 * not silently fall back to an ordinary chain activation.
 */
static bool TryResolveImmediateUnitPlayedPassive(
	ATCG_GameState* GameState,
	const FTCGCardInstance& SourceCard,
	const FGuid& PlayedCardInstanceId,
	const FTCGCardEffectRef& EffectRef)
{
	if (!EffectRef.bResolveImmediatelyAsPassive)
	{
		return false;
	}

	if (!HasValidImmediateUnitPlayedPassiveContract(EffectRef))
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Passive: Rejected malformed immediate unit-play passive Source=%s Effect=%s"),
			*SourceCard.CardDefinitionId.ToString(),
			EffectRef.EffectId.IsNone() ? TEXT("None") : *EffectRef.EffectId.ToString());
		return true;
	}

	// Reuse ordinary entry construction for source filters, phase gates, and
	// opening requirements, but keep this temporary entry out of every public
	// chain. The strict contract above guarantees it cannot prompt, pay a cost,
	// move a card, or raise an activation-response window.
	TArray<FTCGEffectChainEntry> PassiveEntries;
	if (!GameState->AddCardEffectRefToChain(
		PassiveEntries,
		SourceCard.CardInstanceId,
		PlayedCardInstanceId,
		EffectRef))
	{
		return true;
	}

	if (PassiveEntries.Num() != 1
		|| !GameState->ResolveModularEffectChainEntry(PassiveEntries[0]))
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Passive: Immediate unit-play passive failed Source=%s Effect=%s"),
			*SourceCard.CardDefinitionId.ToString(),
			EffectRef.EffectId.IsNone() ? TEXT("None") : *EffectRef.EffectId.ToString());
		return true;
	}

	GameState->ForceNetUpdate();
	return true;
}

static int32 BuildYourUnitPlayedResponseChainForEffect(
ATCG_GameState* GameState,
int32 PlayerIndex,
const FGuid& PlayedCardInstanceId,
TArray<FTCGEffectChainEntry>& OutChain)
{
if (!GameState || !GameState->IsValidPlayerIndex(PlayerIndex))
{
return 0;
}

const FTCGCardInstance* PlayedCard = GameState->FindCardInstance(PlayedCardInstanceId);
if (!PlayedCard || PlayedCard->OwnerPlayerIndex != PlayerIndex || PlayedCard->Location != ETCGCardLocation::Board)
{
return 0;
}

for (const FTCGCardInstance& Card : GameState->MatchCards)
{
if (Card.OwnerPlayerIndex != PlayerIndex)
{
continue;
}

TArray<FTCGCardEffectRef> EffectRefs;
GameState->GetPrintedEffectRefsForCard(Card, EffectRefs);

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
if (!GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnYourUnitPlayed))
{
continue;
}

// Legacy OnYourUnitPlayed responses live on the field or in hand. An explicit
// SourceFilter is authoritative and can opt a reusable watcher into any zone
// (for example, a card that recovers itself from the graveyard).
if (!EffectRef.bUseSourceFilter
	&& Card.Location != ETCGCardLocation::Board
	&& Card.Location != ETCGCardLocation::Hand)
{
continue;
}

if (!DoesPlayedCardMatchTriggerFilterForEffect(
GameState,
*PlayedCard,
EffectRef.TriggerFilter,
PlayerIndex,
Card.CardInstanceId))
{
continue;
}

if (TryResolveImmediateUnitPlayedPassive(
	GameState,
	Card,
	PlayedCardInstanceId,
	EffectRef))
{
	continue;
}

GameState->AddCardEffectRefToChain(
OutChain,
Card.CardInstanceId,
PlayedCardInstanceId,
EffectRef);
}
}

return OutChain.Num();
}

static int32 BuildOpponentUnitPlayedResponseChainForEffect(
ATCG_GameState* GameState,
int32 PlayedCardOwnerPlayerIndex,
const FGuid& PlayedCardInstanceId,
TArray<FTCGEffectChainEntry>& OutChain)
{
if (!GameState || !GameState->IsValidPlayerIndex(PlayedCardOwnerPlayerIndex))
{
return 0;
}

const FTCGCardInstance* PlayedCard = GameState->FindCardInstance(PlayedCardInstanceId);
if (!PlayedCard
|| PlayedCard->OwnerPlayerIndex != PlayedCardOwnerPlayerIndex
|| PlayedCard->Location != ETCGCardLocation::Board)
{
return 0;
}

const int32 RespondingPlayerIndex = 1 - PlayedCardOwnerPlayerIndex;
for (const FTCGCardInstance& Card : GameState->MatchCards)
{
if (Card.OwnerPlayerIndex != RespondingPlayerIndex)
{
continue;
}

TArray<FTCGCardEffectRef> EffectRefs;
GameState->GetPrintedEffectRefsForCard(Card, EffectRefs);
for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
if (!GameState->DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnOpponentUnitPlayed))
{
continue;
}

// Galecall's printed passives are active-card text, not Essence-granted text.
// The generic response scan visits every physical card on the field, including
// underlays, so keep its enemy-play watcher silent unless Galecall itself is the
// active top card of its Unit.
static const FName GalecallEnemyPlayEffectId(
	TEXT("GalecallArchivist_SearingReception"));
if (EffectRef.EffectId == GalecallEnemyPlayEffectId)
{
	const FTCGCardInstance* ActiveTop = Card.StackId.IsValid()
		? GameState->FindTopCardInStack(Card.StackId)
		: nullptr;
	if (!ActiveTop || ActiveTop->CardInstanceId != Card.CardInstanceId)
	{
		continue;
	}
}

// By default this remains a field trigger. Explicit SourceFilter authoring can
// place the responder in hand/graveyard without adding card-specific branches.
if (!EffectRef.bUseSourceFilter && Card.Location != ETCGCardLocation::Board)
{
continue;
}
if (!DoesPlayedCardMatchTriggerFilterForEffect(
GameState,
*PlayedCard,
EffectRef.TriggerFilter,
RespondingPlayerIndex,
Card.CardInstanceId))
{
continue;
}

if (TryResolveImmediateUnitPlayedPassive(
	GameState,
	Card,
	PlayedCardInstanceId,
	EffectRef))
{
	continue;
}

GameState->AddCardEffectRefToChain(
OutChain,
Card.CardInstanceId,
PlayedCardInstanceId,
EffectRef);
}
}

return OutChain.Num();
}
}

void ATCG_GameState::QueueYourUnitPlayedResponses(const FGuid& PlayedCardInstanceId)
{
	const FTCGCardInstance* PlayedCard = FindCardInstance(PlayedCardInstanceId);
	if (!PlayedCard || PlayedCard->Location != ETCGCardLocation::Board)
	{
		return;
	}

	TArray<FTCGEffectChainEntry> YourUnitPlayedChain;
	BuildYourUnitPlayedResponseChainForEffect(
		this,
		PlayedCard->OwnerPlayerIndex,
		PlayedCardInstanceId,
		YourUnitPlayedChain);

	if (YourUnitPlayedChain.Num() > 0)
	{
		QueueEffectChainAfterCurrentResolution(YourUnitPlayedChain);
	}
}

void ATCG_GameState::QueueOpponentUnitPlayedResponses(const FGuid& PlayedCardInstanceId)
{
	const FTCGCardInstance* PlayedCard = FindCardInstance(PlayedCardInstanceId);
	if (!PlayedCard || PlayedCard->Location != ETCGCardLocation::Board)
	{
		return;
	}

	TArray<FTCGEffectChainEntry> OpponentUnitPlayedChain;
	BuildOpponentUnitPlayedResponseChainForEffect(
		this,
		PlayedCard->OwnerPlayerIndex,
		PlayedCardInstanceId,
		OpponentUnitPlayedChain);

	if (OpponentUnitPlayedChain.Num() > 0)
	{
		QueueEffectChainAfterCurrentResolution(OpponentUnitPlayedChain);
	}
}

int32 ATCG_GameState::AppendUnitPlayedResponsesToEventChain(
	const FGuid& PlayedCardInstanceId,
	TArray<FTCGEffectChainEntry>& InOutChain)
{
	const FTCGCardInstance* PlayedCard = FindCardInstance(PlayedCardInstanceId);
	if (!PlayedCard || PlayedCard->Location != ETCGCardLocation::Board)
	{
		return InOutChain.Num();
	}

	BuildYourUnitPlayedResponseChainForEffect(
		this,
		PlayedCard->OwnerPlayerIndex,
		PlayedCardInstanceId,
		InOutChain);
	BuildOpponentUnitPlayedResponseChainForEffect(
		this,
		PlayedCard->OwnerPlayerIndex,
		PlayedCardInstanceId,
		InOutChain);

	if (InOutChain.Num() > 1)
	{
		for (FTCGEffectChainEntry& Entry : InOutChain)
		{
			Entry.bIsSimultaneousTriggerBatchEntry = true;
			Entry.bSimultaneousTriggerBatchFinalized = false;
		}
	}
	return InOutChain.Num();
}

bool ATCG_GameState::DoesUnitHaveInheritedCannotBeDestroyedByCardEffects(const FGuid& TopCardInstanceId)
{
const FTCGCardInstance* TopCard = FindCardInstance(TopCardInstanceId);
if (!TopCard || TopCard->Location != ETCGCardLocation::Board || !TopCard->StackId.IsValid())
{
return false;
}

for (const FTCGCardInstance& StackCard : MatchCards)
{
if (StackCard.Location != ETCGCardLocation::Board) continue;
if (StackCard.StackId != TopCard->StackId) continue;
if (StackCard.StackIndex > TopCard->StackIndex) continue;

TArray<FTCGCardEffectRef> EffectRefs;
GetPrintedEffectRefsForCard(StackCard, EffectRefs);

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
for (const FTCGEffectStep& Step : EffectRef.Steps)
{
if (Step.StepType == ETCGEffectStepType::CannotBeDestroyedByCardEffects)
{
UE_LOG(LogTemp, Warning,
TEXT("TCG Effect: Destroy protection inherited Top=%s Source=%s"),
*TopCard->CardDefinitionId.ToString(),
*StackCard.CardDefinitionId.ToString());

return true;
}
}
}
}

return false;
}

bool ATCG_GameState::PlayCardToZone(const FGuid& CardInstanceId, FName ZoneId)
{
	FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	if (!Card || Card->Location != ETCGCardLocation::Hand) return false;

	bool bPlayed = false;
	FGuid ExistingStackId;
	if (!FindStackIdInZone(ZoneId, ExistingStackId))
	{
		bPlayed = PlaceCardAsNewStack(CardInstanceId, ZoneId);
	}
	else
	{
		bPlayed = PlaceCardOnStack(CardInstanceId, ExistingStackId);
		if (bPlayed)
		{
			ExecuteCardTrigger(CardInstanceId, ETCGEffectTrigger::OnStackAdded);
		}
	}

	if (!bPlayed) return false;
	if (FTCGCardInstance* PlayedCard = FindCardInstance(CardInstanceId))
	{
		PlayedCard->EnteredFieldActionTurnSerial = ActionTurnSerial;
		PlayedCard->bGrantedCanAttackTurnPlayed = false;
	}

	ExecuteCardTrigger(CardInstanceId, ETCGEffectTrigger::OnBecomingTopCard);

	TArray<FTCGEffectChainEntry> Chain;
	BuildStackOnPlayEffectChain(CardInstanceId, Chain);
	AppendUnitPlayedResponsesToEventChain(CardInstanceId, Chain);
	QueueEffectChainAfterCurrentResolution(Chain);

	return true;
}

bool ATCG_GameState::PlayCardOnUnitByEffect(
	const FGuid& CardInstanceId,
	const FGuid& TargetUnitCardInstanceId,
	const bool bIgnoreElementRestriction,
	const bool bIgnoreCostRestriction)
{
	FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	const FTCGCardInstance* TargetUnit = FindCardInstance(TargetUnitCardInstanceId);
	if (!Card
		|| (Card->Location != ETCGCardLocation::Hand
			&& Card->Location != ETCGCardLocation::Graveyard)
		|| !TargetUnit
		|| TargetUnit->Location != ETCGCardLocation::Board
		|| !TargetUnit->StackId.IsValid())
	{
		return false;
	}

	const FTCGCardInstance* CurrentActiveCard = FindTopCardInStack(TargetUnit->StackId);
	if (!CurrentActiveCard
		|| CurrentActiveCard->CardInstanceId != TargetUnitCardInstanceId
		|| Card->OwnerPlayerIndex != CurrentActiveCard->OwnerPlayerIndex)
	{
		return false;
	}

	const FName PlayedCardDefinitionId = Card->CardDefinitionId;
	const FName TargetDefinitionId = CurrentActiveCard->CardDefinitionId;
	if (!PlaceCardOnStack(
		CardInstanceId,
		CurrentActiveCard->StackId,
		bIgnoreElementRestriction,
		bIgnoreCostRestriction))
	{
		return false;
	}
	if (FTCGCardInstance* PlayedCard = FindCardInstance(CardInstanceId))
	{
		PlayedCard->EnteredFieldActionTurnSerial = ActionTurnSerial;
		PlayedCard->bGrantedCanAttackTurnPlayed = false;
	}

	ExecuteCardTrigger(CardInstanceId, ETCGEffectTrigger::OnStackAdded);
	ExecuteCardTrigger(CardInstanceId, ETCGEffectTrigger::OnBecomingTopCard);

	TArray<FTCGEffectChainEntry> Chain;
	BuildStackOnPlayEffectChain(CardInstanceId, Chain);
	AppendUnitPlayedResponsesToEventChain(CardInstanceId, Chain);
	QueueEffectChainAfterCurrentResolution(Chain);

	UE_LOG(LogTemp, Display,
		TEXT("TCG Effect: PlayCardOnUnitByEffect Card=%s Target=%s IgnoreElement=%s IgnoreCost=%s"),
		*PlayedCardDefinitionId.ToString(),
		*TargetDefinitionId.ToString(),
		bIgnoreElementRestriction ? TEXT("true") : TEXT("false"),
		bIgnoreCostRestriction ? TEXT("true") : TEXT("false"));
	return true;
}

bool ATCG_GameState::IsValidPlayerIndex(int32 PlayerIndex) const
{
	return PlayerIndex == 0 || PlayerIndex == 1;
}

bool ATCG_GameState::IsCurrentTurnPlayer(int32 PlayerIndex) const
{
	return IsValidPlayerIndex(PlayerIndex) && CurrentTurnPlayerIndex == PlayerIndex;
}

bool ATCG_GameState::CanPlayerActInCurrentPhase(int32 PlayerIndex) const
{
	if (IsMatchOver() || HasAnyPendingEffectChoice()) return false;
	return CanPlayerActInPlacementStep(PlayerIndex)
		&& !PendingLiveBattleEvent.AttackerCardInstanceId.IsValid();
}

bool ATCG_GameState::IsFieldZoneForPlayer(FName ZoneId, int32 PlayerIndex) const
{
	if (!IsValidPlayerIndex(PlayerIndex) || ZoneId.IsNone()) return false;

	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		if (ZoneId == GetFieldZoneId(PlayerIndex, FieldIndex)) return true;
	}
	return false;
}

bool ATCG_GameState::TryGetAetherCostForPlayToZone(
	const FGuid& CardInstanceId,
	const FName ZoneId,
	int32& OutAetherCost) const
{
	OutAetherCost = INDEX_NONE;
	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	if (!Card
		|| Card->Location != ETCGCardLocation::Hand
		|| Card->Cost < 0
		|| !IsFieldZoneForPlayer(ZoneId, Card->OwnerPlayerIndex))
	{
		return false;
	}

	FGuid ExistingStackId;
	const int32 EffectiveCardCost = GetEffectiveCardPlayCost(CardInstanceId);
	if (!FindStackIdInZone(ZoneId, ExistingStackId))
	{
		OutAetherCost = EffectiveCardCost;
		return true;
	}

	if (!CanPlaceCardOnStack(CardInstanceId, ExistingStackId))
	{
		return false;
	}

	const FTCGCardInstance* CurrentActiveCard = FindTopCardInStack(ExistingStackId);
	if (!CurrentActiveCard)
	{
		return false;
	}

	OutAetherCost = FMath::Max(0, EffectiveCardCost - CurrentActiveCard->Cost);
	return true;
}

bool ATCG_GameState::CanPlayerPlayCardToZone(int32 PlayerIndex, const FGuid& CardInstanceId, FName ZoneId) const
{
	if (!CanPlayerActInCurrentPhase(PlayerIndex)) return false;
	if (!IsFieldZoneForPlayer(ZoneId, PlayerIndex)) return false;

	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	if (!Card || Card->OwnerPlayerIndex != PlayerIndex || Card->Location != ETCGCardLocation::Hand) return false;

	for (int32 FieldIndex = 0; FieldIndex < FieldZoneCount; ++FieldIndex)
	{
		if (ZoneId != GetFieldZoneId(PlayerIndex, FieldIndex)) continue;
		if (!CanPlayerPlaceInFieldZone(PlayerIndex, FieldIndex)) return false;

		int32 AetherCost = INDEX_NONE;
		return TryGetAetherCostForPlayToZone(CardInstanceId, ZoneId, AetherCost)
			&& CanPlayerAffordAetherCost(PlayerIndex, AetherCost);
	}
	return false;
}

bool ATCG_GameState::PlayerPlayCardToZone(
	const int32 PlayerIndex,
	const FGuid& CardInstanceId,
	const FName ZoneId,
	const bool bDeferPlacementAdvanceForPresentation)
{
	if (!CanPlayerPlayCardToZone(PlayerIndex, CardInstanceId, ZoneId))
	{
		const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
		FGuid ExistingStackId;
		const bool bOccupiedZone = FindStackIdInZone(ZoneId, ExistingStackId);
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: PlayerPlayCardToZone rejected Player=%d Card=%s Cost=%d Zone=%s Occupied=%s Phase=%d PlacementStep=%d CurrentPlayer=%d PendingChoice=%s"),
			PlayerIndex,
			Card ? *Card->CardDefinitionId.ToString() : TEXT("None"),
			Card ? Card->Cost : INDEX_NONE,
			*ZoneId.ToString(),
			bOccupiedZone ? TEXT("true") : TEXT("false"),
			static_cast<int32>(CurrentPhase),
			PlacementStepIndex,
			CurrentTurnPlayerIndex,
			HasAnyPendingEffectChoice() ? TEXT("true") : TEXT("false"));
		return false;
	}

	int32 AetherCost = INDEX_NONE;
	if (!TryGetAetherCostForPlayToZone(CardInstanceId, ZoneId, AetherCost))
	{
		return false;
	}
	if (!SpendAether(PlayerIndex, AetherCost))
	{
		return false;
	}

	const bool bPlayed = PlayCardToZone(CardInstanceId, ZoneId);
	if (!bPlayed)
	{
		// The movement is the commit point. Restore the exact payment if an
		// unexpected race invalidated the card after legality was checked.
		GainAether(PlayerIndex, AetherCost);
		return false;
	}
	if (bPlayed)
	{
		ForceNetUpdate();

		if (HasAnyPendingEffectChoice())
		{
			bPlacementAdvancePausedForChoice = true;
			ForceNetUpdate();
			if (bLogPlacementFlow)
			{
				UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Placement paused for discard choice Player=%d Count=%d"), PendingDiscardChoice.PlayerIndex, PendingDiscardChoice.RequiredCount);
			}
		}
		else
		{
			if (bDeferPlacementAdvanceForPresentation)
			{
				SchedulePlacementAdvanceAfterSlam();
			}
			PrepareCurrentBattleSelection();
		}
	}
	return bPlayed;
}

bool ATCG_GameState::ExecuteCardTrigger(const FGuid& CardInstanceId, ETCGEffectTrigger Trigger)
{
	const FTCGCardInstance* Card = FindCardInstance(CardInstanceId);
	if (!Card || Trigger == ETCGEffectTrigger::None) return false;

	if (bLogVerboseCardTriggers)
	{
		UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Trigger %s on %s"), GetTCGEffectTriggerDebugName(Trigger), *Card->CardDefinitionId.ToString());
	}
	return true;
}

bool ATCG_GameState::DoesCardEffectMatchTrigger(const FTCGCardEffectRef& EffectRef, ETCGEffectTrigger Trigger) const
{
	return UTCG_EffectResolver::DoesCardEffectMatchTrigger(EffectRef, Trigger);
}

const UTCG_CardDefinition* ATCG_GameState::FindDebugCardDefinitionById(FName CardDefinitionId) const
{
	if (CardDefinitionId.IsNone()) return nullptr;

	for (const TObjectPtr<UTCG_CardDefinition>& CardDefinition : DebugCardDefinitions)
	{
		if (CardDefinition && CardDefinition->CardDefinitionId == CardDefinitionId) return CardDefinition.Get();
	}
	return nullptr;
}

bool ATCG_GameState::HasDebugCardDefinition(FName CardDefinitionId) const
{
	return FindDebugCardDefinitionById(CardDefinitionId) != nullptr;
}

bool ATCG_GameState::BuildDeckDefinitionsForPlayer(
	const int32 PlayerIndex,
	TArray<const UTCG_CardDefinition*>& OutDeckDefinitions,
	FString* OutFailureReason) const
{
	OutDeckDefinitions.Reset();
	auto Fail = [OutFailureReason](const FString& Reason)
	{
		if (OutFailureReason)
		{
			*OutFailureReason = Reason;
		}
		return false;
	};

	if (!IsValidPlayerIndex(PlayerIndex))
	{
		return Fail(FString::Printf(TEXT("Player index %d is invalid."), PlayerIndex));
	}

	const TArray<FTCGDeckRecipeEntry>& DeckRecipe =
		PlayerIndex == 0 ? Player0DeckRecipe : Player1DeckRecipe;
	TMap<FName, const UTCG_CardDefinition*> DefinitionsById;
	for (const TObjectPtr<UTCG_CardDefinition>& CardDefinition : DebugCardDefinitions)
	{
		if (!CardDefinition || CardDefinition->CardDefinitionId.IsNone())
		{
			return Fail(TEXT("The card-definition catalog contains a null card or None ID."));
		}
		if (DefinitionsById.Contains(CardDefinition->CardDefinitionId))
		{
			return Fail(FString::Printf(
				TEXT("The card-definition catalog contains duplicate ID %s."),
				*CardDefinition->CardDefinitionId.ToString()));
		}
		DefinitionsById.Add(CardDefinition->CardDefinitionId, CardDefinition.Get());
	}

	// Live startup must receive an explicit saved recipe. This avoids silently
	// rebuilding one of the removed starter decks when no local deck was saved.
	if (DeckRecipe.IsEmpty())
	{
		return Fail(TEXT("No Main Deck recipe has been applied. Build and save a deck before starting the match."));
	}
	else
	{
		TMap<FName, int32> CopiesByDefinitionId;
		for (const FTCGDeckRecipeEntry& Entry : DeckRecipe)
		{
			if (Entry.CardDefinitionId.IsNone())
			{
				return Fail(TEXT("A deck recipe entry has a None CardDefinitionId."));
			}
			if (Entry.Copies < 1 || Entry.Copies > MaxCopiesPerCard)
			{
				return Fail(FString::Printf(
					TEXT("%s requests %d copies; legal entries contain 1-%d."),
					*Entry.CardDefinitionId.ToString(),
					Entry.Copies,
					MaxCopiesPerCard));
			}

			const UTCG_CardDefinition* const* FoundDefinition =
				DefinitionsById.Find(Entry.CardDefinitionId);
			if (!FoundDefinition || !*FoundDefinition)
			{
				return Fail(FString::Printf(
					TEXT("Deck references unknown card %s."),
					*Entry.CardDefinitionId.ToString()));
			}
			if ((*FoundDefinition)->Cost >= 4)
			{
				return Fail(FString::Printf(
					TEXT("%s cannot be placed in the Main Deck because its Cost is %d; Cost 4 or higher cards belong in the Extra Deck."),
					*Entry.CardDefinitionId.ToString(),
					(*FoundDefinition)->Cost));
			}
			int32& AggregateCopies = CopiesByDefinitionId.FindOrAdd(Entry.CardDefinitionId);
			AggregateCopies += Entry.Copies;
			if (AggregateCopies > MaxCopiesPerCard)
			{
				return Fail(FString::Printf(
					TEXT("Deck contains %d copies of %s; maximum is %d."),
					AggregateCopies,
					*Entry.CardDefinitionId.ToString(),
					MaxCopiesPerCard));
			}

			for (int32 CopyIndex = 0; CopyIndex < Entry.Copies; ++CopyIndex)
			{
				OutDeckDefinitions.Add(*FoundDefinition);
			}
		}
	}
	for (const UTCG_CardDefinition* Definition : OutDeckDefinitions)
	{
		if (Definition && Definition->Cost >= 4)
		{
			const FName InvalidDefinitionId = Definition->CardDefinitionId;
			const int32 InvalidCost = Definition->Cost;
			OutDeckDefinitions.Reset();
			return Fail(FString::Printf(
				TEXT("%s cannot be placed in the Main Deck because its Cost is %d; Cost 4 or higher cards belong in the Extra Deck."),
				*InvalidDefinitionId.ToString(),
				InvalidCost));
		}
	}

	if (OutDeckDefinitions.Num() != MaximumDeckSize)
	{
		const int32 ActualDeckSize = OutDeckDefinitions.Num();
		OutDeckDefinitions.Reset();
		return Fail(FString::Printf(
			TEXT("Main Deck must contain exactly %d cards after copy counts are expanded; found %d."),
			MaximumDeckSize,
			ActualDeckSize));
	}

	if (OutFailureReason)
	{
		OutFailureReason->Reset();
	}
	return true;
}

bool ATCG_GameState::BuildDeckLoadoutDefinitionsForPlayer(
	const int32 PlayerIndex,
	TArray<const UTCG_CardDefinition*>& OutMainDeckDefinitions,
	TArray<const UTCG_CardDefinition*>& OutExtraDeckDefinitions,
	FString* OutFailureReason) const
{
	OutMainDeckDefinitions.Reset();
	OutExtraDeckDefinitions.Reset();
	auto Fail = [OutFailureReason, &OutMainDeckDefinitions, &OutExtraDeckDefinitions](const FString& Reason)
	{
		OutMainDeckDefinitions.Reset();
		OutExtraDeckDefinitions.Reset();
		if (OutFailureReason)
		{
			*OutFailureReason = Reason;
		}
		return false;
	};

	FString MainDeckFailure;
	if (!BuildDeckDefinitionsForPlayer(PlayerIndex, OutMainDeckDefinitions, &MainDeckFailure))
	{
		return Fail(MainDeckFailure);
	}
	if (OutMainDeckDefinitions.Num() != MaximumDeckSize)
	{
		return Fail(FString::Printf(
			TEXT("Main Deck must contain exactly %d cards in a complete loadout; found %d."),
			MaximumDeckSize,
			OutMainDeckDefinitions.Num()));
	}

	const TArray<FTCGDeckRecipeEntry>& ExtraRecipe = PlayerIndex == 0
		? Player0ExtraDeckRecipe
		: Player1ExtraDeckRecipe;
	TMap<FName, const UTCG_CardDefinition*> DefinitionsById;
	for (const TObjectPtr<UTCG_CardDefinition>& Definition : DebugCardDefinitions)
	{
		if (!Definition || Definition->CardDefinitionId.IsNone())
		{
			return Fail(TEXT("The card-definition catalog contains a null card or None ID."));
		}
		DefinitionsById.Add(Definition->CardDefinitionId, Definition.Get());
	}

	TMap<FName, int32> CombinedCopiesById;
	for (const UTCG_CardDefinition* Definition : OutMainDeckDefinitions)
	{
		if (!Definition)
		{
			return Fail(TEXT("The resolved Main Deck contains a null definition."));
		}
		CombinedCopiesById.FindOrAdd(Definition->CardDefinitionId)++;
	}

	for (const FTCGDeckRecipeEntry& Entry : ExtraRecipe)
	{
		if (Entry.CardDefinitionId.IsNone())
		{
			return Fail(TEXT("An Extra Deck recipe entry has a None CardDefinitionId."));
		}
		if (Entry.Copies < 1 || Entry.Copies > MaxCopiesPerCard)
		{
			return Fail(FString::Printf(
				TEXT("Extra Deck entry %s requests %d copies; legal entries contain 1-%d."),
				*Entry.CardDefinitionId.ToString(), Entry.Copies, MaxCopiesPerCard));
		}
		const UTCG_CardDefinition* const* FoundDefinition = DefinitionsById.Find(Entry.CardDefinitionId);
		if (!FoundDefinition || !*FoundDefinition)
		{
			return Fail(FString::Printf(
				TEXT("Extra Deck references unknown card %s."),
				*Entry.CardDefinitionId.ToString()));
		}
		int32& CombinedCopies = CombinedCopiesById.FindOrAdd(Entry.CardDefinitionId);
		CombinedCopies += Entry.Copies;
		if (CombinedCopies > MaxCopiesPerCard)
		{
			return Fail(FString::Printf(
				TEXT("Main and Extra Deck contain %d copies of %s combined; maximum is %d."),
				CombinedCopies,
				*Entry.CardDefinitionId.ToString(),
				MaxCopiesPerCard));
		}
		for (int32 CopyIndex = 0; CopyIndex < Entry.Copies; ++CopyIndex)
		{
			OutExtraDeckDefinitions.Add(*FoundDefinition);
		}
	}

	if (OutExtraDeckDefinitions.Num() != ExtraDeckSize)
	{
		return Fail(FString::Printf(
			TEXT("Extra Deck must contain exactly %d cards; found %d."),
			ExtraDeckSize,
			OutExtraDeckDefinitions.Num()));
	}
	if (OutFailureReason)
	{
		OutFailureReason->Reset();
	}
	return true;
}

bool ATCG_GameState::ValidateDebugCardDefinitions() const
{
	bool bValid = true;
	TSet<FName> SeenIds;

	for (const TObjectPtr<UTCG_CardDefinition>& CardDefinition : DebugCardDefinitions)
	{
		if (!CardDefinition)
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: DebugCardDefinitions contains null asset"));
			bValid = false;
			continue;
		}

		if (CardDefinition->CardDefinitionId.IsNone())
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Debug card definition asset has None CardDefinitionId"));
			bValid = false;
			continue;
		}

		if (SeenIds.Contains(CardDefinition->CardDefinitionId))
		{
			UE_LOG(LogTemp, Warning, TEXT("TCG Debug: Duplicate debug card definition asset id %s"), *CardDefinition->CardDefinitionId.ToString());
			bValid = false;
			continue;
		}

		SeenIds.Add(CardDefinition->CardDefinitionId);
	}

	for (int32 PlayerIndex = 0; PlayerIndex < 2; ++PlayerIndex)
	{
		TArray<const UTCG_CardDefinition*> ResolvedDeck;
		TArray<const UTCG_CardDefinition*> ResolvedExtraDeck;
		FString FailureReason;
		if (!BuildDeckLoadoutDefinitionsForPlayer(
			PlayerIndex,
			ResolvedDeck,
			ResolvedExtraDeck,
			&FailureReason))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG Cards: Player %d deck is invalid: %s"),
				PlayerIndex,
				*FailureReason);
			bValid = false;
		}
	}

	if (bLogDebugSetup)
	{
		UE_LOG(LogTemp, Display, TEXT("TCG Cards: Catalog validation: %s assigned: %d"), bValid ? TEXT("valid") : TEXT("invalid"), DebugCardDefinitions.Num());
	}
	return bValid;
}

int32 ATCG_GameState::GetPrintedEffectRefsForCard(const FTCGCardInstance& Card, TArray<FTCGCardEffectRef>& OutEffectRefs) const
{
	OutEffectRefs.Reset();

	if (const UTCG_CardDefinition* CardDefinition = FindDebugCardDefinitionById(Card.CardDefinitionId))
	{
		OutEffectRefs = CardDefinition->Effects;
		return OutEffectRefs.Num();
	}
	return 0;
}

int32 ATCG_GameState::GetInheritedEffectRefsForUnit(
	const FGuid& TopCardInstanceId,
	TArray<FGuid>& OutSourceCardInstanceIds,
	TArray<FTCGCardEffectRef>& OutEffectRefs) const
{
	OutSourceCardInstanceIds.Reset();
	OutEffectRefs.Reset();

	const FTCGCardInstance* TopCard = FindCardInstance(TopCardInstanceId);
	const FTCGCardInstance* ActiveTop = TopCard && TopCard->StackId.IsValid()
		? FindTopCardInStack(TopCard->StackId)
		: nullptr;
	if (!TopCard
		|| TopCard->Location != ETCGCardLocation::Board
		|| !ActiveTop
		|| ActiveTop->CardInstanceId != TopCardInstanceId)
	{
		return 0;
	}

	TArray<FTCGCardInstance> StackCards;
	GetCardsInStack(TopCard->StackId, StackCards);
	for (const FTCGCardInstance& StackCard : StackCards)
	{
		if (StackCard.StackIndex > TopCard->StackIndex)
		{
			continue;
		}

		TArray<FTCGCardEffectRef> PrintedEffects;
		GetPrintedEffectRefsForCard(StackCard, PrintedEffects);
		for (FTCGCardEffectRef& EffectRef : PrintedEffects)
		{
			const bool bPrintedOnEssence =
				StackCard.CardInstanceId != TopCardInstanceId;
			const bool bIsEssenceOnDeathTrigger = bPrintedOnEssence
				&& (EffectRef.Trigger == ETCGEffectTrigger::OnDestroyed
					|| EffectRef.Trigger == ETCGEffectTrigger::OnDestroyedByBattle
					|| EffectRef.Trigger == ETCGEffectTrigger::OnDestroyedByEffect);
			if (bIsEssenceOnDeathTrigger)
			{
				// Essence contributes passives and other eligible triggers while it
				// remains under the active Unit, but its own death text belongs to a
				// card that is not the active Unit. Only the active top card receives
				// the Unit's On Death event.
				continue;
			}
			OutSourceCardInstanceIds.Add(StackCard.CardInstanceId);
			OutEffectRefs.Add(MoveTemp(EffectRef));
		}

		if (StackCard.GrantedDeathwatchAttackBonus != 0
			|| StackCard.GrantedDeathwatchDefenseBonus != 0)
		{
			FTCGCardEffectRef GrantedEffect;
			GrantedEffect.DisplayName = FText::FromString(TEXT("Granted Deathwatch"));
			GrantedEffect.RulesText = FText::FromString(FString::Printf(
				TEXT("DEATHWATCH: This Unit gains %s%d/%s%d."),
				StackCard.GrantedDeathwatchAttackBonus >= 0 ? TEXT("+") : TEXT(""),
				StackCard.GrantedDeathwatchAttackBonus,
				StackCard.GrantedDeathwatchDefenseBonus >= 0 ? TEXT("+") : TEXT(""),
				StackCard.GrantedDeathwatchDefenseBonus));
			GrantedEffect.Trigger = ETCGEffectTrigger::OnAnyUnitDestroyed;
			GrantedEffect.EffectId = FName(*FString::Printf(
				TEXT("Runtime_GrantedDeathwatch_%s"),
				*StackCard.CardInstanceId.ToString(EGuidFormats::Digits)));
			GrantedEffect.bDisplayAsPassive = true;
			GrantedEffect.TriggerFilter.OwnerMode = ETCGEffectTargetMode::AnyPlayer;
			GrantedEffect.TriggerFilter.RequiredLocation = ETCGCardLocation::None;
			GrantedEffect.TriggerFilter.bRequireTopCard = false;
			GrantedEffect.TriggerFilter.bRequireCardKind = true;
			GrantedEffect.TriggerFilter.RequiredCardKind = ETCGCardKind::Unit;

			if (StackCard.GrantedDeathwatchAttackBonus != 0)
			{
				FTCGEffectStep& AttackStep = GrantedEffect.Steps.AddDefaulted_GetRef();
				AttackStep.StepType = ETCGEffectStepType::ModifyAttack;
				AttackStep.TargetMode = ETCGEffectTargetMode::SourceCard;
				AttackStep.Value = StackCard.GrantedDeathwatchAttackBonus;
			}
			if (StackCard.GrantedDeathwatchDefenseBonus != 0)
			{
				FTCGEffectStep& DefenseStep = GrantedEffect.Steps.AddDefaulted_GetRef();
				DefenseStep.StepType = ETCGEffectStepType::ModifyDefense;
				DefenseStep.TargetMode = ETCGEffectTargetMode::SourceCard;
				DefenseStep.Value = StackCard.GrantedDeathwatchDefenseBonus;
				DefenseStep.bRequiresPreviousStepSuccess =
					StackCard.GrantedDeathwatchAttackBonus != 0;
			}

			OutSourceCardInstanceIds.Add(StackCard.CardInstanceId);
			OutEffectRefs.Add(MoveTemp(GrantedEffect));
		}
	}

	check(OutSourceCardInstanceIds.Num() == OutEffectRefs.Num());
	return OutEffectRefs.Num();
}

int32 ATCG_GameState::GetPrintedEffectsForCardTrigger(const FTCGCardInstance& Card, ETCGEffectTrigger Trigger, TArray<FName>& OutEffectIds) const
{
	OutEffectIds.Reset();

	TArray<FTCGCardEffectRef> EffectRefs;
	GetPrintedEffectRefsForCard(Card, EffectRefs);
	for (const FTCGCardEffectRef& EffectRef : EffectRefs)
	{
		if (DoesCardEffectMatchTrigger(EffectRef, Trigger) && !EffectRef.EffectId.IsNone()) OutEffectIds.Add(EffectRef.EffectId);
	}
	return OutEffectIds.Num();
}

bool ATCG_GameState::AddCardTriggerToChain(TArray<FTCGEffectChainEntry>& Chain, const FGuid& SourceCardInstanceId,
	const FGuid& TargetCardInstanceId, ETCGEffectTrigger Trigger, FName EffectId)
{
	return UTCG_EffectResolver::AddCardTriggerToChain(this, Chain, SourceCardInstanceId, TargetCardInstanceId, Trigger, EffectId);
}

void ATCG_GameState::ApplyDebugEffectChainEntryRequirements(FTCGEffectChainEntry& ChainEntry) const
{
	UTCG_EffectResolver::ApplyDebugEffectChainEntryRequirements(const_cast<ATCG_GameState*>(this), ChainEntry);
}

bool ATCG_GameState::CanResolveEffectChainEntry(const FTCGEffectChainEntry& ChainEntry) const
{
	return UTCG_EffectResolver::CanResolveEffectChainEntry(this, ChainEntry);
}

int32 ATCG_GameState::BuildStackOnPlayEffectChain(const FGuid& TopCardInstanceId, TArray<FTCGEffectChainEntry>& OutChain)
{
	OutChain.Reset();

	const FTCGCardInstance* TopCard = FindCardInstance(TopCardInstanceId);
	if (!TopCard || TopCard->Location != ETCGCardLocation::Board || !TopCard->StackId.IsValid())
	{
		UE_LOG(LogTemp, Warning,
		TEXT("TCG Debug: BuildStackOnPlayEffectChain failed TopMissingOrInvalid TopValid=%s"),
		TopCard ? TEXT("true") : TEXT("false"));

		return 0;
	}

UE_LOG(LogTemp, Warning,
TEXT("TCG Debug: BuildStackOnPlayEffectChain top=%s loc=%d stack=%s"),
*TopCard->CardDefinitionId.ToString(),
static_cast<int32>(TopCard->Location),
TopCard->StackId.IsValid() ? TEXT("valid") : TEXT("invalid"));

TArray<FTCGCardInstance> StackCards;
GetCardsInStack(TopCard->StackId, StackCards);

// On Play effects remain inherited as part of the complete Unit, but playing a
// new active card does not normally replay the Essence beneath it. Resonate is a
// permission printed on the card being played; it must not be inherited from a
// lower card or inferred from the completed stack.
TArray<FTCGCardEffectRef> TopPrintedEffectRefs;
GetPrintedEffectRefsForCard(*TopCard, TopPrintedEffectRefs);
const bool bTopCardPrintsResonate = TopPrintedEffectRefs.ContainsByPredicate(
	[](const FTCGCardEffectRef& EffectRef)
	{
		return EffectRef.Steps.ContainsByPredicate([](const FTCGEffectStep& Step)
		{
			return Step.StepType == ETCGEffectStepType::Resonate;
		});
	});

UE_LOG(LogTemp, Warning,
TEXT("TCG Debug: BuildStackOnPlayEffectChain stack cards=%d Resonate=%s"),
StackCards.Num(),
bTopCardPrintsResonate ? TEXT("true") : TEXT("false"));

for (const FTCGCardInstance& StackCard : StackCards)
{
	if (StackCard.StackIndex > TopCard->StackIndex)
	{
	continue;
	}

	const bool bIsPlayedTopCard =
		StackCard.CardInstanceId == TopCardInstanceId;
	if (!bIsPlayedTopCard && !bTopCardPrintsResonate)
	{
		continue;
	}

	ExecuteCardTrigger(StackCard.CardInstanceId, ETCGEffectTrigger::OnPlay);

	TArray<FTCGCardEffectRef> EffectRefs;
	const int32 PrintedEffectCount = GetPrintedEffectRefsForCard(StackCard, EffectRefs);

	UE_LOG(LogTemp, Warning,
	TEXT("TCG Debug: OnPlay scan Card=%s Loc=%d StackIndex=%d PrintedEffects=%d ArrayEffects=%d"),
	*StackCard.CardDefinitionId.ToString(),
	static_cast<int32>(StackCard.Location),
	StackCard.StackIndex,
	PrintedEffectCount,
	EffectRefs.Num());

for (const FTCGCardEffectRef& EffectRef : EffectRefs)
{
	const bool bMatchesOnPlay = DoesCardEffectMatchTrigger(EffectRef, ETCGEffectTrigger::OnPlay);

	UE_LOG(LogTemp, Warning,
	TEXT("TCG Debug: OnPlay effect check Card=%s Trigger=%d Steps=%d EffectId=%s Matches=%s"),
	*StackCard.CardDefinitionId.ToString(),
	static_cast<int32>(EffectRef.Trigger),
	EffectRef.Steps.Num(),
	EffectRef.EffectId.IsNone() ? TEXT("None") : *EffectRef.EffectId.ToString(),
	bMatchesOnPlay ? TEXT("true") : TEXT("false"));

	if (bMatchesOnPlay)
	{
		FTCGCardEffectRef StackOnPlayEffectRef = EffectRef;
		const bool bInheritedFromEssence =
			StackCard.CardInstanceId != TopCardInstanceId;
		if (bInheritedFromEssence)
		{
			// The ordinary On Play path correctly requires the played card to be the
			// active top card. Stack inheritance is the deliberate exception: an
			// Essence contributes its printed On Play effect through the active Unit.
			StackOnPlayEffectRef.TriggerFilter.bRequireTopCard = false;
		}
		const bool bAdded = AddCardEffectRefToChain(
		OutChain,
		StackCard.CardInstanceId,
		TopCardInstanceId,
		StackOnPlayEffectRef);
		if (bAdded && bInheritedFromEssence && !OutChain.IsEmpty())
		{
			// If the Essence is removed before its selected link resolves, that
			// inherited activation no longer has a source beneath this active Unit
			// and cleanly fizzles instead of resolving from another location.
			FTCGEffectChainEntry& InheritedEntry = OutChain.Last();
			InheritedEntry.bRequiresSourceInTargetStack = true;
			InheritedEntry.bRequiresSourceUnderTarget = true;
		}

		UE_LOG(LogTemp, Warning,
		TEXT("TCG Debug: OnPlay add chain Card=%s Added=%s ChainCount=%d"),
		*StackCard.CardDefinitionId.ToString(),
		bAdded ? TEXT("true") : TEXT("false"),
		OutChain.Num());
	}
	}
}

if (bEnableDebugOverlayRemovalFizzleTest && TopCard->CardDefinitionId == DebugCard_FireDeckA && OutChain.Num() >= 2)
{
FTCGCardEffectRef DebugEffectRef;
DebugEffectRef.Trigger = ETCGEffectTrigger::OnBecomingTopCard;
DebugEffectRef.EffectId = DebugEffect_RemoveBottomOverlay;
AddCardEffectRefToChain(OutChain, TopCard->CardInstanceId, TopCardInstanceId, DebugEffectRef);
}

// Resonate can gather several On Play links from the newly-completed stack.
// Those links share one placement event, so tag them as a simultaneous batch.
// ResolveEffectChain will pause before any link resolves and let the controller
// assign the complete chain order. Other inherited triggers, including On Death,
// are never gathered or replayed here.
if (OutChain.Num() > 1)
{
	const int32 OnPlayController = OutChain[0].ControllerPlayerIndex;
	bool bSingleControllerOnPlayBatch = IsValidPlayerIndex(OnPlayController);
	for (const FTCGEffectChainEntry& Entry : OutChain)
	{
		if (Entry.Trigger != ETCGEffectTrigger::OnPlay
			|| Entry.ControllerPlayerIndex != OnPlayController)
		{
			bSingleControllerOnPlayBatch = false;
			break;
		}
	}
	if (bSingleControllerOnPlayBatch)
	{
		for (FTCGEffectChainEntry& Entry : OutChain)
		{
			Entry.bIsSimultaneousTriggerBatchEntry = true;
			Entry.bSimultaneousTriggerBatchFinalized = false;
		}
	}
}

UE_LOG(LogTemp, Warning,
TEXT("TCG Debug: BuildStackOnPlayEffectChain final ChainCount=%d"),
OutChain.Num());

return OutChain.Num();
}

FGuid ATCG_GameState::BeginSimultaneousDestructionTriggerEvent(
	const TArray<FGuid>& DestroyedTopCardInstanceIds)
{
	if (SimultaneousDestructionTriggerEventDepth++ > 0)
	{
		return ActiveSimultaneousDestructionTriggerEventId;
	}

	ActiveSimultaneousDestructionTriggerEventId = FGuid::NewGuid();
	ActiveDestructionEventExcludedWitnessIds.Reset();
	TSet<FGuid> DestroyedStackIds;
	for (const FGuid& DestroyedTopCardInstanceId : DestroyedTopCardInstanceIds)
	{
		ActiveDestructionEventExcludedWitnessIds.Add(DestroyedTopCardInstanceId);
		if (const FTCGCardInstance* DestroyedTopCard =
			FindCardInstance(DestroyedTopCardInstanceId))
		{
			if (DestroyedTopCard->StackId.IsValid())
			{
				DestroyedStackIds.Add(DestroyedTopCard->StackId);
			}
		}
	}
	for (const FTCGCardInstance& Card : MatchCards)
	{
		if (DestroyedStackIds.Contains(Card.StackId))
		{
			ActiveDestructionEventExcludedWitnessIds.Add(Card.CardInstanceId);
		}
	}
	return ActiveSimultaneousDestructionTriggerEventId;
}

void ATCG_GameState::EndSimultaneousDestructionTriggerEvent(
	const FGuid& TriggerEventId)
{
	if (SimultaneousDestructionTriggerEventDepth <= 0)
	{
		return;
	}
	if (TriggerEventId.IsValid()
		&& ActiveSimultaneousDestructionTriggerEventId.IsValid()
		&& TriggerEventId != ActiveSimultaneousDestructionTriggerEventId)
	{
		UE_LOG(LogTemp, Error,
			TEXT("TCG Effect: mismatched simultaneous destruction trigger event scope"));
		return;
	}

	if (--SimultaneousDestructionTriggerEventDepth == 0)
	{
		ActiveSimultaneousDestructionTriggerEventId.Invalidate();
		ActiveDestructionEventExcludedWitnessIds.Reset();
	}
}

bool ATCG_GameState::ResolveEffectChain(const TArray<FTCGEffectChainEntry>& Chain)
{
	TArray<FTCGEffectChainEntry> EventScopedChain = Chain;
	UTCG_EffectResolver::PrepareEventScopedChain(
		EventScopedChain,
		GetTriggerEventIdForChainConstruction());
	if (EventScopedChain.IsEmpty())
	{
		return false;
	}
	// Every nested gameplay event is resolved only after the current entry has
	// finished. This prevents a nested choice from replacing the outer entry's
	// single suspension snapshot.
	if (bHasSuspendedEffectResolution || EffectChainResolutionDepth > 0)
	{
		DeferredEffectChains.Add(MoveTemp(EventScopedChain));
		return false;
	}

	// Only explicitly tagged simultaneous trigger batches receive the pre-resolution
	// ordering window. Ordinary authored and response chains keep their existing
	// per-link optional prompts and resolution semantics.
	if (IsUnfinalizedSimultaneousTriggerBatch(EventScopedChain))
	{
		if (TryBeginOptionalEffectOrdering(EventScopedChain))
		{
			return false;
		}

		TArray<FTCGEffectChainEntry> FinalizedBatch;
		FinalizedBatch = EventScopedChain;
		FinalizeSimultaneousTriggerBatchWithoutOrdering(
			FinalizedBatch,
			bAutoAcceptOptionalEffectsForPrototype,
			GetSimultaneousTriggerTurnPlayer(*this));

		// A mandatory-only (or prototype-auto-accepted) batch has no chooser window,
		// so announce its links now in chain-building order before backward resolution.
		// Unsupported mixed-controller optionals retain the ordinary prompt path and
		// must not announce a link before its controller accepts it.
		if (!HasUnprocessedOptionalBatchEntry(FinalizedBatch)
			|| bAutoAcceptOptionalEffectsForPrototype)
		{
			const int32 PreparedPresentationSerial = BeginEffectChainPresentation();
			// ContinueEffectChainActivation announces each link immediately before
			// that link declares targets and pays costs. Announcing the whole batch
			// here would make a later, not-yet-activated trigger look committed.
			return ResolveEffectChainWithPresentationSerial(
				FinalizedBatch,
				PreparedPresentationSerial);
		}
		return ResolveEffectChain(FinalizedBatch);
	}

	return ResolveEffectChainWithPresentationSerial(
		EventScopedChain,
		BeginEffectChainPresentation());
}

bool ATCG_GameState::ResolveNextDeferredEffectWindow()
{
	if (bHasSuspendedEffectResolution
		|| EffectChainResolutionDepth != 0
		|| DeferredEffectChains.IsEmpty())
	{
		return false;
	}

	// Every trigger raised while the previous chain was resolving waits for the
	// same post-resolution window. Close that window now, before resolving any of
	// its links, so triggers raised by this new chain belong to the next window.
	TArray<TArray<FTCGEffectChainEntry>> ClosedEventBatches =
		MoveTemp(DeferredEffectChains);
	DeferredEffectChains.Reset();
	TArray<FTCGEffectChainEntry> CombinedWindow;
	for (TArray<FTCGEffectChainEntry>& EventBatch : ClosedEventBatches)
	{
		for (FTCGEffectChainEntry& Entry : EventBatch)
		{
			// Newly raised triggers have not activated yet and receive the complete
			// activation-legality check. A link that was already prepared/committed
			// before being deferred (for example, a runtime On Death link created by
			// lethal damage inside another resolving effect) instead preserves paid
			// costs and declared targets, and only receives resolution revalidation.
			const bool bDeferredEntryRemainsLegal =
				Entry.bActivationPreparationProcessed
					? CanResolveEffectChainEntry(Entry)
					: UTCG_EffectResolver::CanActivateEffectChainEntry(this, Entry);
			if (bDeferredEntryRemainsLegal)
			{
				CombinedWindow.Add(MoveTemp(Entry));
			}
			else
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG ChainTrace: DeferredTriggerRemoved Source=%s Effect=%s Reason=NoLongerLegalAtActivationWindow"),
					*Entry.SourceCardDefinitionId.ToString(),
					Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
			}
		}
	}
	if (CombinedWindow.IsEmpty())
	{
		return true;
	}

	if (CombinedWindow.Num() > 1
		&& CombinedWindow.ContainsByPredicate(
			[](const FTCGEffectChainEntry& Entry)
			{
				return !Entry.bActivationPreparationProcessed;
			}))
	{
		for (int32 EntryIndex = 0; EntryIndex < CombinedWindow.Num(); ++EntryIndex)
		{
			FTCGEffectChainEntry& Entry = CombinedWindow[EntryIndex];
			Entry.ChainIndex = EntryIndex + 1;
			Entry.bIsSimultaneousTriggerBatchEntry = true;
			Entry.bSimultaneousTriggerBatchFinalized = false;
		}
	}
	ResolveEffectChain(CombinedWindow);
	return true;
}

bool ATCG_GameState::ResolveEffectChainWithPresentationSerial(
	const TArray<FTCGEffectChainEntry>& Chain,
	const int32 ChainPresentationSerial)
{
	EffectChainResolutionDepth++;
	const bool bResolvedAny = ContinueEffectChainActivation(
		Chain,
		0,
		ChainPresentationSerial);
	EffectChainResolutionDepth--;

	if (!bHasSuspendedEffectResolution && EffectChainResolutionDepth == 0)
	{
		while (!bHasSuspendedEffectResolution
			&& ResolveNextDeferredEffectWindow())
		{
		}
	}
	if (bHasSuspendedEffectResolution)
	{
		// A directly suspended chain owns this serial itself. Only a suspension in
		// a child/deferred chain needs the current serial retained as a parent.
		if (SuspendedEffectPresentationSerial != ChainPresentationSerial)
		{
			DeferredParentEffectPresentationSerials.AddUnique(ChainPresentationSerial);
		}
	}
	else
	{
		FinalizeActiveBattleDestructionReplacementAttempt();
		NotifyEffectChainPresentationFinished(ChainPresentationSerial);
	}
	return bResolvedAny;
}

bool ATCG_GameState::ContinueEffectChainActivation(
	TArray<FTCGEffectChainEntry> WorkingChain,
	int32 StartEntryIndex,
	int32 ChainPresentationSerial)
{
	bool bActivatedAny = false;
	for (;;)
	{
		// Finish committing the complete current construction frontier before opening
		// any opponent-response windows. In particular, a finalized simultaneous
		// trigger batch must remain contiguous: activating its first link must not
		// splice a response between it and the rest of that original batch.
		for (int32 EntryIndex = FMath::Max(0, StartEntryIndex);
			EntryIndex < WorkingChain.Num();)
		{
			FTCGEffectChainEntry Entry = WorkingChain[EntryIndex];
			if (!Entry.ActivationId.IsValid())
			{
				Entry.ActivationId = FGuid::NewGuid();
			}

			if (Entry.bActivationPreparationProcessed)
			{
				WorkingChain[EntryIndex] = MoveTemp(Entry);
				++EntryIndex;
				continue;
			}

			if (Entry.ActivationNextStepIndex <= 0
				&& !UTCG_EffectResolver::CanActivateEffectChainEntry(this, Entry))
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG ChainTrace: ActivationCandidateRemoved Serial=%d Chain=%d Source=%s Effect=%s Reason=CanActivateFalseBeforeCommit"),
					ChainPresentationSerial,
					Entry.ChainIndex,
					*Entry.SourceCardDefinitionId.ToString(),
					Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
				UE_LOG(LogTemp, Verbose,
					TEXT("TCG Effect: Candidate rejected before activation Source=%s Effect=%s"),
					*Entry.SourceCardDefinitionId.ToString(),
					Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
				if (Entry.bActivationPresentationProcessed)
				{
					NotifyEffectChainLinkPresentationFinished(
						ChainPresentationSerial,
						Entry.ChainIndex);
				}
				WorkingChain.RemoveAt(EntryIndex);
				continue;
			}

			if (Entry.EffectRef.bOptional
				&& !Entry.bOptionalAcceptanceProcessed
				&& !bAutoAcceptOptionalEffectsForPrototype)
			{
				PendingOptionalEffectChoice.Reset();
				PendingOptionalEffectChoice.bIsPending = true;
				PendingOptionalEffectChoice.bCanDecline = true;
				PendingOptionalEffectChoice.PlayerIndex = Entry.ControllerPlayerIndex;
				PendingOptionalEffectChoice.SourceCardInstanceId =
					Entry.SourceCardInstanceId;
				PendingOptionalEffectChoice.EffectId = Entry.EffectId;
				PendingOptionalEffectChoice.Trigger = Entry.Trigger;

				SuspendEffectResolution(
					Entry,
					Entry.ActivationNextStepIndex,
					Entry.bActivationPreviousStepSucceeded,
					true);
				bSuspendedSkipEntryOnDecline = true;
				bSuspendedNeedsActivationPresentation = false;
				SuspendedEffectPresentationSerial = ChainPresentationSerial;
				SuspendedActivationChainEntries = MoveTemp(WorkingChain);
				SuspendedActivationChainEntryIndex = EntryIndex;
				return false;
			}
			Entry.bOptionalAcceptanceProcessed = true;
			if (!Entry.bActivationPresentationProcessed)
			{
				// Activation is public before its targets are declared and costs are
				// paid. No later link may be offered until this preparation finishes.
				NotifyEffectActivationPresentation(Entry, ChainPresentationSerial);
				Entry.bActivationPresentationProcessed = true;
				WorkingChain[EntryIndex] = Entry;
			}
			bool bActivationSequenceSucceeded = true;
			ContinueModularEffectChainEntry(
				Entry,
				Entry.ActivationNextStepIndex,
				Entry.bActivationPreviousStepSucceeded,
				true,
				&bActivationSequenceSucceeded);
			if (bHasSuspendedEffectResolution)
			{
				Entry = SuspendedEffectChainEntry;
				Entry.ActivationNextStepIndex = SuspendedEffectNextStepIndex;
				Entry.bActivationPreviousStepSucceeded = false;
				WorkingChain[EntryIndex] = Entry;
				SuspendedActivationChainEntries = MoveTemp(WorkingChain);
				SuspendedActivationChainEntryIndex = EntryIndex;
				SuspendedEffectPresentationSerial = ChainPresentationSerial;
				return false;
			}

			if (!bActivationSequenceSucceeded)
			{
				UE_LOG(LogTemp, Warning,
					TEXT("TCG Effect: Activation cancelled Source=%s Effect=%s Reason=TargetOrCostFailed"),
					*Entry.SourceCardDefinitionId.ToString(),
					Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
				if (Entry.bActivationPresentationProcessed)
				{
					NotifyEffectChainLinkPresentationFinished(
						ChainPresentationSerial,
						Entry.ChainIndex);
				}
				WorkingChain.RemoveAt(EntryIndex);
				continue;
			}

			Entry.DeclaredActivationTargetCount =
				Entry.SelectedTargetCardInstanceIds.Num();
			Entry.ActivationNextStepIndex = Entry.EffectRef.Steps.Num();
			Entry.bActivationPreviousStepSucceeded = true;
			Entry.bActivationPreparationProcessed = true;

			// Trigger conditions met while this activation pays a cost do not splice
			// Spell Speed 1 links into the chain currently being built. They remain in
			// DeferredEffectChains and receive a fresh activation window only after the
			// complete current chain resolves.
			if (Entry.EffectRef.bOncePerTurn
				&& !Entry.ManualEffectUsageKey.IsEmpty())
			{
				ManualEffectLastActivatedTurn.Add(
					Entry.ManualEffectUsageKey,
					TurnNumber);
			}
			WorkingChain[EntryIndex] = Entry;
			bActivatedAny = true;

			++EntryIndex;
		}

		// Only after every link already present has committed do opponent activations
		// enter the chain. Snapshot the
		// frontier so newly appended response chains are prepared on the next pass,
		// never mixed into the response-discovery pass that created them.
		const int32 CommittedFrontier = WorkingChain.Num();
		bool bAppendedOpponentResponses = false;
		for (int32 EntryIndex = 0; EntryIndex < CommittedFrontier; ++EntryIndex)
		{
			FTCGEffectChainEntry& Entry = WorkingChain[EntryIndex];
			if (!Entry.bActivationPreparationProcessed
				|| Entry.bOpponentResponsesProcessed)
			{
				continue;
			}

			Entry.bOpponentResponsesProcessed = true;
			TArray<FTCGEffectChainEntry> ResponseChain;
			if (BuildOpponentEffectActivatedResponseChain(Entry, ResponseChain) > 0)
			{
				for (FTCGEffectChainEntry& ResponseEntry : ResponseChain)
				{
					WorkingChain.Add(MoveTemp(ResponseEntry));
				}
				bAppendedOpponentResponses = true;
			}
		}

		if (!bAppendedOpponentResponses)
		{
			break;
		}

		StartEntryIndex = CommittedFrontier;
	}

	for (int32 EntryIndex = 0; EntryIndex < WorkingChain.Num(); ++EntryIndex)
	{
		WorkingChain[EntryIndex].ChainIndex = EntryIndex + 1;
	}
	return ResolveEffectChainEntriesWithPresentation(
		WorkingChain,
		ChainPresentationSerial) || bActivatedAny;
}

bool ATCG_GameState::ResolveEffectChainEntriesWithPresentation(
	const TArray<FTCGEffectChainEntry>& Chain,
	int32 ChainPresentationSerial)
{
	bool bResolvedAny = false;
	UE_LOG(LogTemp, Warning,
		TEXT("TCG ChainTrace: ResolutionBegin Serial=%d Links=%d"),
		ChainPresentationSerial,
		Chain.Num());
	for (int32 ChainIndex = Chain.Num() - 1; ChainIndex >= 0; --ChainIndex)
	{
		FTCGEffectChainEntry Entry = Chain[ChainIndex];
		UE_LOG(LogTemp, Warning,
			TEXT("TCG ChainTrace: LinkBegin Serial=%d Chain=%d ArrayIndex=%d Source=%s Effect=%s ActivationPrepared=%s PresentationPrepared=%s"),
			ChainPresentationSerial,
			Entry.ChainIndex,
			ChainIndex,
			*Entry.SourceCardDefinitionId.ToString(),
			Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString(),
			Entry.bActivationPreparationProcessed ? TEXT("true") : TEXT("false"),
			Entry.bActivationPresentationProcessed ? TEXT("true") : TEXT("false"));
		if (!Entry.ActivationId.IsValid())
		{
			Entry.ActivationId = FGuid::NewGuid();
		}

		if (NegatedEffectActivationIds.Remove(Entry.ActivationId) > 0)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG ChainTrace: LinkSkipped Serial=%d Chain=%d Reason=Negated"),
				ChainPresentationSerial,
				Entry.ChainIndex);
			UE_LOG(LogTemp, Verbose,
				TEXT("TCG Effect: Activation negated Source=%s Effect=%s"),
				*Entry.SourceCardDefinitionId.ToString(),
				Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
			NotifyEffectChainLinkPresentationFinished(
				ChainPresentationSerial,
				Entry.ChainIndex);
			continue;
		}

		if (!CanResolveEffectChainEntry(Entry))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG ChainTrace: LinkSkipped Serial=%d Chain=%d Reason=CanResolveFalse Source=%s Effect=%s"),
				ChainPresentationSerial,
				Entry.ChainIndex,
				*Entry.SourceCardDefinitionId.ToString(),
				Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
			NotifyEffectChainLinkPresentationFinished(
				ChainPresentationSerial,
				Entry.ChainIndex);
			continue;
		}

		// A declined optional effect never opens an opponent-response window.
		if (Entry.EffectRef.bOptional
			&& !Entry.bOptionalAcceptanceProcessed
			&& !bAutoAcceptOptionalEffectsForPrototype)
		{
			PendingOptionalEffectChoice.Reset();
			PendingOptionalEffectChoice.bIsPending = true;
			PendingOptionalEffectChoice.bCanDecline = true;
			PendingOptionalEffectChoice.PlayerIndex = Entry.ControllerPlayerIndex;
			PendingOptionalEffectChoice.SourceCardInstanceId = Entry.SourceCardInstanceId;
			PendingOptionalEffectChoice.EffectId = Entry.EffectId;
			PendingOptionalEffectChoice.Trigger = Entry.Trigger;
			SuspendEffectResolution(Entry, 0, true);
			bSuspendedSkipEntryOnDecline = true;
			// Do not publicly activate/reveal an optional card before its controller
			// accepts it. ResumeSuspendedEffectResolution emits this cue on the same
			// chain serial immediately before accepted response processing; declining
			// the effect emits no activation presentation at all.
			bSuspendedNeedsActivationPresentation = true;
			SuspendedEffectPresentationSerial = ChainPresentationSerial;
			SuspendedRemainingEffectChainEntries.Reset();
			for (int32 RemainingIndex = 0; RemainingIndex < ChainIndex; ++RemainingIndex)
			{
				SuspendedRemainingEffectChainEntries.Add(Chain[RemainingIndex]);
			}
			break;
		}
		Entry.bOptionalAcceptanceProcessed = true;

		// Queue the response chain before this entry. The mutated copy prevents the
		// response stage from replaying when the original entry returns from that
		// queue, even if the response itself suspended for a player choice.
		if (!Entry.bOpponentResponsesProcessed)
		{
			Entry.bOpponentResponsesProcessed = true;
			TArray<FTCGEffectChainEntry> ResponseChain;
			if (BuildOpponentEffectActivatedResponseChain(Entry, ResponseChain) > 0)
			{
				TArray<FTCGEffectChainEntry> DeferredOriginalChain;
				for (int32 RemainingIndex = 0; RemainingIndex < ChainIndex; ++RemainingIndex)
				{
					DeferredOriginalChain.Add(Chain[RemainingIndex]);
				}
				DeferredOriginalChain.Add(Entry);
				DeferredEffectChains.Insert(MoveTemp(ResponseChain), 0);
				DeferredEffectChains.Insert(MoveTemp(DeferredOriginalChain), 1);
				return bResolvedAny;
			}
		}

		if (!CanResolveEffectChainEntry(Entry))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG ChainTrace: LinkSkipped Serial=%d Chain=%d Reason=CanResolveFalseAfterResponses Source=%s Effect=%s"),
				ChainPresentationSerial,
				Entry.ChainIndex,
				*Entry.SourceCardDefinitionId.ToString(),
				Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
			NotifyEffectChainLinkPresentationFinished(
				ChainPresentationSerial,
				Entry.ChainIndex);
			continue;
		}

		if (!Entry.bActivationPresentationProcessed)
		{
			NotifyEffectActivationPresentation(Entry, ChainPresentationSerial);
			Entry.bActivationPresentationProcessed = true;
		}
		const bool bEntryResolved = ResolveEffectChainEntry(Entry);
		bResolvedAny |= bEntryResolved;
		UE_LOG(LogTemp, Warning,
			TEXT("TCG ChainTrace: LinkResolveReturned Serial=%d Chain=%d Result=%s Suspended=%s PendingChoices=%s"),
			ChainPresentationSerial,
			Entry.ChainIndex,
			bEntryResolved ? TEXT("true") : TEXT("false"),
			bHasSuspendedEffectResolution ? TEXT("true") : TEXT("false"),
			HasAnyPendingEffectChoice() ? TEXT("true") : TEXT("false"));
		if (bHasSuspendedEffectResolution)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("TCG ChainTrace: LinkSuspended Serial=%d Chain=%d NextStep=%d RemainingLowerLinks=%d"),
				ChainPresentationSerial,
				Entry.ChainIndex,
				SuspendedEffectNextStepIndex,
				ChainIndex);
			SuspendedEffectPresentationSerial = ChainPresentationSerial;
			SuspendedRemainingEffectChainEntries.Reset();
			// ResolveEffectChain walks from the end toward zero. Keeping the untouched
			// prefix in original order preserves that exact order after resumption.
			for (int32 RemainingIndex = 0; RemainingIndex < ChainIndex; ++RemainingIndex)
			{
				SuspendedRemainingEffectChainEntries.Add(Chain[RemainingIndex]);
			}
			break;
		}

		NotifyEffectChainLinkPresentationFinished(
			ChainPresentationSerial,
			Entry.ChainIndex);
		UE_LOG(LogTemp, Warning,
			TEXT("TCG ChainTrace: LinkComplete Serial=%d Chain=%d Source=%s Effect=%s"),
			ChainPresentationSerial,
			Entry.ChainIndex,
			*Entry.SourceCardDefinitionId.ToString(),
			Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
	}
	UE_LOG(LogTemp, Warning,
		TEXT("TCG ChainTrace: ResolutionPassEnd Serial=%d ResolvedAny=%s Suspended=%s"),
		ChainPresentationSerial,
		bResolvedAny ? TEXT("true") : TEXT("false"),
		bHasSuspendedEffectResolution ? TEXT("true") : TEXT("false"));
	return bResolvedAny;
}

void ATCG_GameState::PushPendingChoicePresentationToClients() const
{
	if (!HasAuthority() || !GetWorld())
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get()))
		{
			Controller->PushServerPlayerChoicePresentation();
		}
	}
}

void ATCG_GameState::PresentPreparedChainLinksOnSerial(
	TArray<FTCGEffectChainEntry>& ChainLinks,
	const int32 PresentationSerial)
{
	if (ChainLinks.IsEmpty() || PresentationSerial == INDEX_NONE)
	{
		return;
	}

	for (FTCGEffectChainEntry& Entry : ChainLinks)
	{
		if (!Entry.ActivationId.IsValid())
		{
			Entry.ActivationId = FGuid::NewGuid();
		}
		const bool bCanPresentCommittedLink = Entry.bActivationPreparationProcessed
			? CanResolveEffectChainEntry(Entry)
			: UTCG_EffectResolver::CanActivateEffectChainEntry(this, Entry);
		if (Entry.bActivationPresentationProcessed || !bCanPresentCommittedLink)
		{
			continue;
		}
		NotifyEffectActivationPresentation(Entry, PresentationSerial);
		Entry.bActivationPresentationProcessed = true;
	}
}

void ATCG_GameState::RefreshPendingOptionalEffectOrderingSnapshot()
{
	PendingOptionalEffectChoice.Reset();
	PendingOptionalEffectChoice.bIsPending = true;
	PendingOptionalEffectChoice.bCanDecline = !bOrderingAllOnPlayEffects;
	PendingOptionalEffectChoice.PlayerIndex = OptionalEffectOrderingPlayerIndex;
	PendingOptionalEffectChoice.bOrderingMultipleEffects = true;
	PendingOptionalEffectChoice.bOrderingRequiredEffects = bOrderingAllOnPlayEffects;
	PendingOptionalEffectChoice.MandatoryChainLinkCount =
		OptionalEffectOrderingMandatoryEntries.Num();
	PendingOptionalEffectChoice.AcceptedOptionalEffectCount =
		OptionalEffectOrderingAcceptedEntries.Num();

	for (int32 OptionIndex = 0;
		OptionIndex < OptionalEffectOrderingCandidateEntries.Num();
		++OptionIndex)
	{
		if (!OptionalEffectOrderingOptionIds.IsValidIndex(OptionIndex))
		{
			break;
		}
		const FTCGEffectChainEntry& Entry = OptionalEffectOrderingCandidateEntries[OptionIndex];
		PendingOptionalEffectChoice.EligibleOptionIds.Add(
			OptionalEffectOrderingOptionIds[OptionIndex]);
		PendingOptionalEffectChoice.EligibleSourceCardInstanceIds.Add(
			Entry.SourceCardInstanceId);
		PendingOptionalEffectChoice.EligibleEffectIds.Add(Entry.EffectId);
		PendingOptionalEffectChoice.EligibleTriggers.Add(Entry.Trigger);
	}
}

bool ATCG_GameState::TryBeginOptionalEffectOrdering(
	const TArray<FTCGEffectChainEntry>& Chain,
	const int32 ExistingPresentationSerial)
{
	if (!IsUnfinalizedSimultaneousTriggerBatch(Chain))
	{
		return false;
	}

	TArray<FTCGEffectChainEntry> TurnPlayerOptionalEntries;
	TArray<FTCGEffectChainEntry> NonTurnPlayerOptionalEntries;
	TArray<FTCGEffectChainEntry> TurnPlayerAcceptedEntries;
	TArray<FTCGEffectChainEntry> NonTurnPlayerAcceptedEntries;

	// Every simultaneous event uses the same SEGOC-style contract: mandatory links
	// are built first, followed by optional links. Inside each category the turn
	// player builds before the non-turn player, and a player chooses the relative
	// order whenever they own multiple links in the same group.
	if (bAutoAcceptOptionalEffectsForPrototype)
	{
		return false;
	}

	const int32 TurnPlayerIndex = GetSimultaneousTriggerTurnPlayer(*this);
	const int32 NonTurnPlayerIndex = 1 - TurnPlayerIndex;
	TArray<FTCGEffectChainEntry> TurnPlayerMandatoryEntries;
	TArray<FTCGEffectChainEntry> NonTurnPlayerMandatoryEntries;
	TArray<FTCGEffectChainEntry> OtherMandatoryEntries;

	for (const FTCGEffectChainEntry& Entry : Chain)
	{
		if (!Entry.EffectRef.bOptional)
		{
			if (Entry.ControllerPlayerIndex == TurnPlayerIndex)
			{
				TurnPlayerMandatoryEntries.Add(Entry);
			}
			else if (Entry.ControllerPlayerIndex == NonTurnPlayerIndex)
			{
				NonTurnPlayerMandatoryEntries.Add(Entry);
			}
			else
			{
				OtherMandatoryEntries.Add(Entry);
			}
			continue;
		}

		TArray<FTCGEffectChainEntry>* OptionalGroup = nullptr;
		TArray<FTCGEffectChainEntry>* AcceptedGroup = nullptr;
		if (Entry.ControllerPlayerIndex == TurnPlayerIndex)
		{
			OptionalGroup = &TurnPlayerOptionalEntries;
			AcceptedGroup = &TurnPlayerAcceptedEntries;
		}
		else if (Entry.ControllerPlayerIndex == NonTurnPlayerIndex)
		{
			OptionalGroup = &NonTurnPlayerOptionalEntries;
			AcceptedGroup = &NonTurnPlayerAcceptedEntries;
		}
		else
		{
			// A player choice cannot be routed to an invalid controller. Leave this
			// unusual batch on the ordinary per-link path instead of dropping a link.
			return false;
		}

		if (Entry.bOptionalAcceptanceProcessed)
		{
			AcceptedGroup->Add(Entry);
		}
		else
		{
			OptionalGroup->Add(Entry);
		}
	}

	const int32 PendingOptionalCount =
		TurnPlayerOptionalEntries.Num() + NonTurnPlayerOptionalEntries.Num();
	const int32 AlreadyAcceptedOptionalCount =
		TurnPlayerAcceptedEntries.Num() + NonTurnPlayerAcceptedEntries.Num();
	const int32 MandatoryCount = TurnPlayerMandatoryEntries.Num()
		+ NonTurnPlayerMandatoryEntries.Num()
		+ OtherMandatoryEntries.Num();
	const bool bNeedsMandatoryOrdering =
		TurnPlayerMandatoryEntries.Num() > 1
		|| NonTurnPlayerMandatoryEntries.Num() > 1;
	const bool bNeedsOptionalOrdering = PendingOptionalCount > 1
		|| (PendingOptionalCount == 1
			&& (MandatoryCount > 0 || AlreadyAcceptedOptionalCount > 0));
	if (!bNeedsMandatoryOrdering && !bNeedsOptionalOrdering)
	{
		return false;
	}

	bHasSuspendedEffectResolution = true;
	bSuspendedForOptionalEffectOrdering = true;
	bOrderingAllOnPlayEffects = false;
	bEffectOrderingHadRequiredPhase = bNeedsMandatoryOrdering;
	OptionalEffectOrderingPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingMandatoryEntries.Reset();
	OptionalEffectOrderingCandidateEntries.Reset();
	OptionalEffectOrderingAcceptedEntries.Reset();
	OptionalEffectOrderingOptionIds.Reset();
	EffectOrderingQueuedCandidateGroups.Reset();
	EffectOrderingQueuedPlayerIndices.Reset();
	EffectOrderingQueuedRequiredFlags.Reset();
	OptionalEffectOrderingDeferredPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingDeferredCandidateEntries.Reset();
	OptionalEffectOrderingDeferredAcceptedEntries.Reset();

	auto QueueOrderingGroup = [this](
		TArray<FTCGEffectChainEntry>& Entries,
		const int32 PlayerIndex,
		const bool bRequired)
	{
		if (!Entries.IsEmpty())
		{
			EffectOrderingQueuedCandidateGroups.Add(MoveTemp(Entries));
			EffectOrderingQueuedPlayerIndices.Add(PlayerIndex);
			EffectOrderingQueuedRequiredFlags.Add(bRequired);
		}
	};

	// Mandatory APNAP phases always precede every optional phase. Invalid-controller
	// mandatory entries cannot need a player prompt, so Advance appends them stably.
	QueueOrderingGroup(TurnPlayerMandatoryEntries, TurnPlayerIndex, true);
	QueueOrderingGroup(NonTurnPlayerMandatoryEntries, NonTurnPlayerIndex, true);
	QueueOrderingGroup(OtherMandatoryEntries, INDEX_NONE, true);
	// Already-accepted optionals retain their APNAP position but require no second UI.
	QueueOrderingGroup(TurnPlayerAcceptedEntries, INDEX_NONE, false);
	QueueOrderingGroup(TurnPlayerOptionalEntries, TurnPlayerIndex, false);
	QueueOrderingGroup(NonTurnPlayerAcceptedEntries, INDEX_NONE, false);
	QueueOrderingGroup(NonTurnPlayerOptionalEntries, NonTurnPlayerIndex, false);

	OptionalEffectOrderingPresentationSerial = ExistingPresentationSerial != INDEX_NONE
		? ExistingPresentationSerial
		: BeginEffectChainPresentation();
	if (!AdvancePendingOptionalEffectOrderingPlayer())
	{
		bHasSuspendedEffectResolution = false;
		bSuspendedForOptionalEffectOrdering = false;
		bEffectOrderingHadRequiredPhase = false;
		return false;
	}
	return true;
}

bool ATCG_GameState::AdvancePendingOptionalEffectOrderingPlayer()
{
	while (!EffectOrderingQueuedCandidateGroups.IsEmpty())
	{
		OptionalEffectOrderingCandidateEntries =
			MoveTemp(EffectOrderingQueuedCandidateGroups[0]);
		OptionalEffectOrderingPlayerIndex = EffectOrderingQueuedPlayerIndices[0];
		bOrderingAllOnPlayEffects = EffectOrderingQueuedRequiredFlags[0];
		EffectOrderingQueuedCandidateGroups.RemoveAt(0);
		EffectOrderingQueuedPlayerIndices.RemoveAt(0);
		EffectOrderingQueuedRequiredFlags.RemoveAt(0);

		OptionalEffectOrderingOptionIds.Reset();
		OptionalEffectOrderingOptionIds.Reserve(
			OptionalEffectOrderingCandidateEntries.Num());
		for (int32 Index = 0;
			Index < OptionalEffectOrderingCandidateEntries.Num();
			++Index)
		{
			OptionalEffectOrderingOptionIds.Add(FGuid::NewGuid());
		}

		RevalidatePendingEffectOrderingCandidates();
		if (OptionalEffectOrderingCandidateEntries.IsEmpty())
		{
			continue;
		}

		// A singleton mandatory group has no relative order to choose. Previously
		// accepted optionals and invalid-controller fallbacks are also automatic,
		// but they still activate one at a time and pay their costs immediately.
		if ((bOrderingAllOnPlayEffects
				&& OptionalEffectOrderingCandidateEntries.Num() == 1)
			|| !IsValidPlayerIndex(OptionalEffectOrderingPlayerIndex))
		{
			BeginPendingEffectOrderingActivation(0);
			return true;
		}

		RefreshPendingOptionalEffectOrderingSnapshot();
		PushPendingChoicePresentationToClients();
		ForceNetUpdate();
		return true;
	}

	bOrderingAllOnPlayEffects = false;
	OptionalEffectOrderingPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingCandidateEntries.Reset();
	OptionalEffectOrderingOptionIds.Reset();
	return false;
}

void ATCG_GameState::RevalidatePendingEffectOrderingCandidates()
{
	auto RemoveIllegalEntries = [this](
		TArray<FTCGEffectChainEntry>& Entries,
		TArray<FGuid>* OptionIds)
	{
		for (int32 EntryIndex = Entries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			const FTCGEffectChainEntry& Entry = Entries[EntryIndex];
			if (UTCG_EffectResolver::CanActivateEffectChainEntry(this, Entry))
			{
				continue;
			}

			UE_LOG(LogTemp, Warning,
				TEXT("TCG ChainTrace: OrderingCandidateRemoved Source=%s Effect=%s Reason=NoLongerLegalBeforeActivation"),
				*Entry.SourceCardDefinitionId.ToString(),
				Entry.EffectId.IsNone() ? TEXT("None") : *Entry.EffectId.ToString());
			Entries.RemoveAt(EntryIndex);
			if (OptionIds && OptionIds->IsValidIndex(EntryIndex))
			{
				OptionIds->RemoveAt(EntryIndex);
			}
		}
	};

	RemoveIllegalEntries(
		OptionalEffectOrderingCandidateEntries,
		&OptionalEffectOrderingOptionIds);
	for (TArray<FTCGEffectChainEntry>& QueuedGroup
		: EffectOrderingQueuedCandidateGroups)
	{
		RemoveIllegalEntries(QueuedGroup, nullptr);
	}
}

bool ATCG_GameState::BeginPendingEffectOrderingActivation(
	const int32 CandidateIndex)
{
	if (!OptionalEffectOrderingCandidateEntries.IsValidIndex(CandidateIndex))
	{
		return false;
	}

	FTCGEffectChainEntry Entry =
		MoveTemp(OptionalEffectOrderingCandidateEntries[CandidateIndex]);
	OptionalEffectOrderingCandidateEntries.RemoveAt(CandidateIndex);
	if (OptionalEffectOrderingOptionIds.IsValidIndex(CandidateIndex))
	{
		OptionalEffectOrderingOptionIds.RemoveAt(CandidateIndex);
	}

	if (!UTCG_EffectResolver::CanActivateEffectChainEntry(this, Entry))
	{
		ContinuePendingEffectOrderingAfterActivation();
		return true;
	}

	if (Entry.EffectRef.bOptional)
	{
		Entry.bOptionalAcceptanceProcessed = true;
	}
	if (!Entry.ActivationId.IsValid())
	{
		Entry.ActivationId = FGuid::NewGuid();
	}
	Entry.ChainIndex = OptionalEffectOrderingMandatoryEntries.Num()
		+ OptionalEffectOrderingAcceptedEntries.Num() + 1;

	PendingOptionalEffectChoice.Reset();
	bSuspendedForOptionalEffectOrdering = false;
	if (!Entry.bActivationPresentationProcessed)
	{
		NotifyEffectActivationPresentation(
			Entry,
			OptionalEffectOrderingPresentationSerial);
		Entry.bActivationPresentationProcessed = true;
	}
	bool bActivationSucceeded = true;
	ContinueModularEffectChainEntry(
		Entry,
		Entry.ActivationNextStepIndex,
		Entry.bActivationPreviousStepSucceeded,
		true,
		&bActivationSucceeded);
	if (bSuspendedForActivationPreparation && HasAnyPendingEffectChoice())
	{
		bSuspendedForEffectOrderingActivation = true;
		SuspendedEffectPresentationSerial =
			OptionalEffectOrderingPresentationSerial;
		return true;
	}

	CompletePendingEffectOrderingActivation(
		MoveTemp(Entry),
		bActivationSucceeded);
	return true;
}

void ATCG_GameState::CompletePendingEffectOrderingActivation(
	FTCGEffectChainEntry PreparedEntry,
	const bool bActivationSucceeded)
{
	bSuspendedForEffectOrderingActivation = false;
	bSuspendedForActivationPreparation = false;
	bSuspendedForOptionalEffectOrdering = true;
	bHasSuspendedEffectResolution = true;

	if (bActivationSucceeded)
	{
		PreparedEntry.DeclaredActivationTargetCount =
			PreparedEntry.SelectedTargetCardInstanceIds.Num();
		PreparedEntry.ActivationNextStepIndex =
			PreparedEntry.EffectRef.Steps.Num();
		PreparedEntry.bActivationPreviousStepSucceeded = true;
		PreparedEntry.bActivationPreparationProcessed = true;
		if (PreparedEntry.EffectRef.bOncePerTurn
			&& !PreparedEntry.ManualEffectUsageKey.IsEmpty())
		{
			ManualEffectLastActivatedTurn.Add(
				PreparedEntry.ManualEffectUsageKey,
				TurnNumber);
		}

		TArray<FTCGEffectChainEntry>& Destination = bOrderingAllOnPlayEffects
			? OptionalEffectOrderingMandatoryEntries
			: OptionalEffectOrderingAcceptedEntries;
		Destination.Add(MoveTemp(PreparedEntry));
	}
	else
	{
		NotifyEffectChainLinkPresentationFinished(
			OptionalEffectOrderingPresentationSerial,
			PreparedEntry.ChainIndex);
	}

	ContinuePendingEffectOrderingAfterActivation();
}

void ATCG_GameState::ContinuePendingEffectOrderingAfterActivation()
{
	bHasSuspendedEffectResolution = true;
	bSuspendedForOptionalEffectOrdering = true;
	RevalidatePendingEffectOrderingCandidates();

	if (!OptionalEffectOrderingCandidateEntries.IsEmpty())
	{
		RefreshPendingOptionalEffectOrderingSnapshot();
		PushPendingChoicePresentationToClients();
		ForceNetUpdate();
		return;
	}

	if (AdvancePendingOptionalEffectOrderingPlayer())
	{
		return;
	}

	FinishPendingOptionalEffectOrdering();
	ForceNetUpdate();
}

bool ATCG_GameState::SubmitPendingOptionalEffectOrderChoice(
	const int32 PlayerIndex,
	const FGuid& OptionId,
	const bool bFinishWithoutRemainingEffects)
{
	if (!bSuspendedForOptionalEffectOrdering
		|| !PendingOptionalEffectChoice.bIsPending
		|| !PendingOptionalEffectChoice.bOrderingMultipleEffects
		|| PendingOptionalEffectChoice.PlayerIndex != PlayerIndex)
	{
		return false;
	}
	if (bFinishWithoutRemainingEffects
		&& bOrderingAllOnPlayEffects
		&& !OptionalEffectOrderingCandidateEntries.IsEmpty())
	{
		// Mandatory links cannot be skipped or declined in the ordering UI.
		return false;
	}

	if (!bFinishWithoutRemainingEffects)
	{
		const int32 OptionIndex = OptionalEffectOrderingOptionIds.IndexOfByKey(OptionId);
		if (!OptionalEffectOrderingCandidateEntries.IsValidIndex(OptionIndex))
		{
			return false;
		}
		return BeginPendingEffectOrderingActivation(OptionIndex);
	}

	// Declining/finishing applies only to the current APNAP player's remaining
	// optional links. The non-turn player still receives their own activation window.
	OptionalEffectOrderingCandidateEntries.Reset();
	OptionalEffectOrderingOptionIds.Reset();
	ContinuePendingEffectOrderingAfterActivation();
	return true;
}

void ATCG_GameState::FinishPendingOptionalEffectOrdering()
{
	const bool bResumesActivationChain =
		bOptionalEffectOrderingResumesActivationChain;
	TArray<FTCGEffectChainEntry> ActivationChainEntries =
		MoveTemp(OptionalEffectOrderingActivationChainEntries);
	TArray<TArray<FTCGEffectChainEntry>> RemainingActivationTriggeredChains =
		MoveTemp(OptionalEffectOrderingRemainingActivationTriggeredChains);
	const int32 ActivationPresentationSerial =
		OptionalEffectOrderingActivationPresentationSerial;
	TArray<FTCGEffectChainEntry> OrderedChain =
		MoveTemp(OptionalEffectOrderingMandatoryEntries);
	OrderedChain.Append(MoveTemp(OptionalEffectOrderingAcceptedEntries));
	FinalizeSimultaneousTriggerBatch(OrderedChain);
	UE_LOG(LogTemp, Warning,
		TEXT("TCG ChainTrace: OrderingFinalized Serial=%d Links=%d ResumesActivationChain=%s"),
		OptionalEffectOrderingPresentationSerial,
		OrderedChain.Num(),
		bResumesActivationChain ? TEXT("true") : TEXT("false"));
	for (const FTCGEffectChainEntry& OrderedEntry : OrderedChain)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("TCG ChainTrace: OrderedLink Serial=%d Chain=%d Source=%s Effect=%s Optional=%s ActivationPrepared=%s PresentationPrepared=%s"),
			OptionalEffectOrderingPresentationSerial,
			OrderedEntry.ChainIndex,
			*OrderedEntry.SourceCardDefinitionId.ToString(),
			OrderedEntry.EffectId.IsNone() ? TEXT("None") : *OrderedEntry.EffectId.ToString(),
			OrderedEntry.EffectRef.bOptional ? TEXT("true") : TEXT("false"),
			OrderedEntry.bActivationPreparationProcessed ? TEXT("true") : TEXT("false"),
			OrderedEntry.bActivationPresentationProcessed ? TEXT("true") : TEXT("false"));
	}
	const int32 OrderingPresentationSerial =
		OptionalEffectOrderingPresentationSerial;

	PendingOptionalEffectChoice.Reset();
	bHasSuspendedEffectResolution = false;
	bSuspendedForOptionalEffectOrdering = false;
	bOrderingAllOnPlayEffects = false;
	bEffectOrderingHadRequiredPhase = false;
	OptionalEffectOrderingPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingMandatoryEntries.Reset();
	OptionalEffectOrderingCandidateEntries.Reset();
	OptionalEffectOrderingAcceptedEntries.Reset();
	OptionalEffectOrderingOptionIds.Reset();
	EffectOrderingQueuedCandidateGroups.Reset();
	EffectOrderingQueuedPlayerIndices.Reset();
	EffectOrderingQueuedRequiredFlags.Reset();
	OptionalEffectOrderingDeferredPlayerIndex = INDEX_NONE;
	OptionalEffectOrderingDeferredCandidateEntries.Reset();
	OptionalEffectOrderingDeferredAcceptedEntries.Reset();
	OptionalEffectOrderingPresentationSerial = INDEX_NONE;
	bOptionalEffectOrderingResumesActivationChain = false;
	OptionalEffectOrderingActivationChainEntries.Reset();
	OptionalEffectOrderingRemainingActivationTriggeredChains.Reset();
	OptionalEffectOrderingActivationPresentationSerial = INDEX_NONE;

	if (bResumesActivationChain)
	{
		// The ordered links were created while a parent link paid its activation
		// cost. They are not an independent chain: append them above that paid link,
		// finish every later cost-trigger batch in event order, and only then resume
		// the parent's activation frontier and opponent-response discovery.
		ActivationChainEntries.Append(MoveTemp(OrderedChain));
		for (int32 TriggeredChainIndex = 0;
			TriggeredChainIndex < RemainingActivationTriggeredChains.Num();
			++TriggeredChainIndex)
		{
			TArray<FTCGEffectChainEntry>& TriggeredChain =
				RemainingActivationTriggeredChains[TriggeredChainIndex];
			if (TriggeredChain.IsEmpty())
			{
				continue;
			}

			if (IsUnfinalizedSimultaneousTriggerBatch(TriggeredChain))
			{
				if (TryBeginOptionalEffectOrdering(
					TriggeredChain,
					ActivationPresentationSerial))
				{
					bOptionalEffectOrderingResumesActivationChain = true;
					OptionalEffectOrderingActivationChainEntries =
						MoveTemp(ActivationChainEntries);
					OptionalEffectOrderingRemainingActivationTriggeredChains.Reset();
					for (int32 RemainingChainIndex = TriggeredChainIndex + 1;
						RemainingChainIndex < RemainingActivationTriggeredChains.Num();
						++RemainingChainIndex)
					{
						OptionalEffectOrderingRemainingActivationTriggeredChains.Add(
							MoveTemp(RemainingActivationTriggeredChains[RemainingChainIndex]));
					}
					OptionalEffectOrderingActivationPresentationSerial =
						OptionalEffectOrderingPresentationSerial;
					SuspendedEffectPresentationSerial =
						OptionalEffectOrderingActivationPresentationSerial;
					return;
				}

				FinalizeSimultaneousTriggerBatchWithoutOrdering(
					TriggeredChain,
					bAutoAcceptOptionalEffectsForPrototype,
					GetSimultaneousTriggerTurnPlayer(*this));
			}

			ActivationChainEntries.Append(MoveTemp(TriggeredChain));
		}

		SuspendedEffectPresentationSerial = INDEX_NONE;
		if (!ActivationChainEntries.IsEmpty())
		{
			ResolveEffectChainWithPresentationSerial(
				ActivationChainEntries,
				ActivationPresentationSerial);
		}
		else if (ActivationPresentationSerial != INDEX_NONE)
		{
			NotifyEffectChainPresentationFinished(ActivationPresentationSerial);
		}
	}
	else if (!OrderedChain.IsEmpty())
	{
		if (OrderingPresentationSerial != INDEX_NONE)
		{
			// Every committed link was announced on the construction serial when the
			// player added it. Resolve that same chain so its badges remain continuous.
			ResolveEffectChainWithPresentationSerial(
				OrderedChain,
				OrderingPresentationSerial);
		}
		else
		{
			ResolveEffectChain(OrderedChain);
		}
	}
	else if (OrderingPresentationSerial != INDEX_NONE)
	{
		// Nothing was accepted, so this construction serial has no resolution
		// subtree to own and can close before unrelated deferred work resumes.
		NotifyEffectChainPresentationFinished(OrderingPresentationSerial);
	}

	if (bHasSuspendedEffectResolution)
	{
		return;
	}

	// The player may decline every optional link in an all-optional batch. There is
	// then no finalized chain for ResolveEffectChain to use as the normal FIFO drain
	// point, so continue deferred work explicitly instead of stranding it.
	while (!bHasSuspendedEffectResolution
		&& ResolveNextDeferredEffectWindow())
	{
	}
	if (bHasSuspendedEffectResolution)
	{
		return;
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

bool ATCG_GameState::ResolveDebugEffectChainEntry(const FTCGEffectChainEntry& ChainEntry)
{
	UE_LOG(LogTemp, Warning, TEXT("TCG Effect: Deprecated debug resolver ignored Chain=%d Source=%s"), ChainEntry.ChainIndex, *ChainEntry.SourceCardDefinitionId.ToString());
	return false;
}

bool ATCG_GameState::MoveCardToLocation(
	const FGuid& CardInstanceId,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason)
{
	const bool bMoved = UTCG_CardMovementService::MoveCardToLocation(
		this,
		CardInstanceId,
		NewLocation,
		MoveReason);
	if (bMoved)
	{
		RefreshContinuousBurningUnitBonuses();
	}
	return bMoved;
}

bool ATCG_GameState::MoveCardsToLocationSimultaneously(
	const TArray<FGuid>& OrderedCardInstanceIds,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason)
{
	const bool bMoved = UTCG_CardMovementService::MoveCardsToLocationSimultaneously(
		this,
		OrderedCardInstanceIds,
		NewLocation,
		MoveReason);
	if (bMoved)
	{
		RefreshContinuousBurningUnitBonuses();
	}
	return bMoved;
}

bool ATCG_GameState::MoveStackToLocation(
	const FGuid& StackId,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason)
{
	const bool bMoved = UTCG_CardMovementService::MoveStackToLocation(
		this,
		StackId,
		NewLocation,
		MoveReason);
	if (bMoved)
	{
		RefreshContinuousBurningUnitBonuses();
	}
	return bMoved;
}

bool ATCG_GameState::MoveStacksToLocationSimultaneously(
	const TArray<FGuid>& OrderedStackIds,
	ETCGCardLocation NewLocation,
	ETCGCardMoveReason MoveReason,
	TArray<FTCGEffectChainEntry>* OutDeferredTriggerChain,
	const bool bSkipLethalDefensePresentation)
{
	const bool bMoved = UTCG_CardMovementService::MoveStacksToLocationSimultaneously(
		this,
		OrderedStackIds,
		NewLocation,
		MoveReason,
		OutDeferredTriggerChain,
		bSkipLethalDefensePresentation);
	if (bMoved)
	{
		RefreshContinuousBurningUnitBonuses();
	}
	return bMoved;
}

bool ATCG_GameState::DoesPlayerHaveAnyCardOnBoard(int32 PlayerIndex) const
{
	return UTCG_CardQueryService::DoesPlayerHaveAnyCardOnBoard(this, PlayerIndex);
}

int32 ATCG_GameState::GetCardsUnderneathCount(const FGuid& CardInstanceId) const
{
	return UTCG_CardQueryService::GetCardsUnderneathCount(this, CardInstanceId);
}

int32 ATCG_GameState::GetFinalAttack(const FGuid& CardInstanceId) const
{
	return UTCG_CardQueryService::GetFinalAttack(this, CardInstanceId);
}

int32 ATCG_GameState::GetCurrentDefense(const FGuid& CardInstanceId) const
{
	return UTCG_CardQueryService::GetCurrentDefense(this, CardInstanceId);
}

bool ATCG_GameState::FindStackIdInZone(FName ZoneId, FGuid& OutStackId) const
{
	return UTCG_CardQueryService::FindStackIdInZone(this, ZoneId, OutStackId);
}

void ATCG_GameState::GetCardsInStack(const FGuid& StackId, TArray<FTCGCardInstance>& OutCards) const
{
	UTCG_CardQueryService::GetCardsInStack(this, StackId, OutCards);
}

void ATCG_GameState::GetCardsInZone(FName ZoneId, TArray<FTCGCardInstance>& OutCards) const
{
	UTCG_CardQueryService::GetCardsInZone(this, ZoneId, OutCards);
}

const FTCGCardInstance* ATCG_GameState::FindTopCardInZone(FName ZoneId) const
{
	return UTCG_CardQueryService::FindTopCardInZone(this, ZoneId);
}

bool ATCG_GameState::ResolveBattleBetweenZones(FName Player0ZoneId, FName Player1ZoneId)
{
	return UTCG_BattleResolver::ResolveBattleBetweenZones(this, Player0ZoneId, Player1ZoneId);
}

bool ATCG_GameState::ResolveBattlePhase()
{
	return UTCG_BattleResolver::ResolveBattlePhase(this);
}

bool ATCG_GameState::ApplyEmptyBoardWardLossAfterTurn(
	const int32 EndingPlayerIndex,
	const bool bDeferExtraDeckRewardUntilPresentation)
{
	if (!HasAuthority()
		|| IsMatchOver()
		|| !IsValidPlayerIndex(EndingPlayerIndex))
	{
		return false;
	}

	int32& LastAssessmentRound = EndingPlayerIndex == 0
		? Player0LastWardAssessmentRound
		: Player1LastWardAssessmentRound;
	if (LastAssessmentRound == RoundNumber)
	{
		return false;
	}
	LastAssessmentRound = RoundNumber;
	const int32 ChallengedPlayerIndex = 1 - EndingPlayerIndex;
	FTCGPlayerAetherState& EndingPlayerAether = EndingPlayerIndex == 0
		? Player0Aether
		: Player1Aether;
	FTCGPlayerAetherState& ChallengedPlayerAether = ChallengedPlayerIndex == 0
		? Player0Aether
		: Player1Aether;
	const bool bChallengedPlayerCompletedOwnTurn =
		ChallengedPlayerAether.ActionTurnsCompleted > 0;
	if (EndingPlayerAether.ActionTurnsCompleted < MAX_int32)
	{
		EndingPlayerAether.ActionTurnsCompleted++;
	}

	// The opening player cannot break the opponent's Ward before that opponent has
	// received and completed their first action turn.
	if (!bChallengedPlayerCompletedOwnTurn
		|| DoesPlayerHaveAnyCardOnBoard(ChallengedPlayerIndex))
	{
		ForceNetUpdate();
		return false;
	}

	int32& WardPoints = ChallengedPlayerIndex == 0
		? Player0WardPoints
		: Player1WardPoints;
	const int32 PreviousWardPoints = WardPoints;
	WardPoints = FMath::Clamp(WardPoints - 1, 0, StartingWardPoints);
	if (WardPoints >= PreviousWardPoints)
	{
		ForceNetUpdate();
		return false;
	}

	ChallengedPlayerAether.WardBreakMaximumBonus = static_cast<int32>(
		FMath::Min<int64>(
			static_cast<int64>(ChallengedPlayerAether.WardBreakMaximumBonus) + 1,
			static_cast<int64>(MAX_int32)));
	ChallengedPlayerAether.Maximum = static_cast<int32>(FMath::Min<int64>(
		static_cast<int64>(ChallengedPlayerAether.Maximum) + 1,
		static_cast<int64>(MAX_int32)));
	ChallengedPlayerAether.Current = static_cast<int32>(FMath::Min<int64>(
		static_cast<int64>(ChallengedPlayerAether.Current) + 1,
		static_cast<int64>(MAX_int32)));
	// A broken Ward no longer draws from the Main Deck. On a nonlethal break the
	// challenged player must choose one of their remaining Extra Deck cards.
	bool bOpenedExtraDeckChoice = false;
	bool bDeferredExtraDeckChoice = false;
	if (WardPoints > 0)
	{
		if (bDeferExtraDeckRewardUntilPresentation)
		{
			PendingWardBreakRewardPlayerIndex = ChallengedPlayerIndex;
			bDeferredExtraDeckChoice = true;
		}
		else
		{
			bOpenedExtraDeckChoice = BeginExtraDeckToHandChoice(ChallengedPlayerIndex);
		}
	}
	ForceNetUpdate();

	UE_LOG(LogTemp, Warning,
		TEXT("TCG Ward: Player %d field empty after Player %d turn; Ward=%d/%d Aether=%d/%d ExtraChoice=%s."),
		ChallengedPlayerIndex,
		EndingPlayerIndex,
		WardPoints,
		StartingWardPoints,
		ChallengedPlayerAether.Current,
		ChallengedPlayerAether.Maximum,
		bOpenedExtraDeckChoice
			? TEXT("open")
			: (bDeferredExtraDeckChoice ? TEXT("after-presentation") : TEXT("none")));

	if (WardPoints <= 0)
	{
		const ETCGMatchResult FinalResult = EndingPlayerIndex == 0
			? ETCGMatchResult::Player0Wins
			: ETCGMatchResult::Player1Wins;
		EndMatch(FinalResult);
		NotifyWardBreakPresentation(
			ChallengedPlayerIndex,
			NSLOCTEXT("TCGMatchPresentation", "WardGameOver", "GAME OVER"),
			NSLOCTEXT("TCGMatchPresentation", "WardDepleted", "WARD DEPLETED"),
			true);
	}
	else
	{
		NotifyWardBreakPresentation(
			ChallengedPlayerIndex,
			NSLOCTEXT("TCGMatchPresentation", "WardBroken", "WARD BROKEN"),
			FText::Format(
				NSLOCTEXT("TCGMatchPresentation", "WardRemaining", "PLAYER {0}  ·  {1}/{2} WARD"),
				FText::AsNumber(ChallengedPlayerIndex + 1),
				FText::AsNumber(WardPoints),
				FText::AsNumber(StartingWardPoints)),
			true);
	}

	return true;
}

ETCGMatchResult ATCG_GameState::CheckLoseConditionAfterBattle() const
{
	if (Player0WardPoints <= 0 && Player1WardPoints <= 0) return ETCGMatchResult::Draw;
	if (Player0WardPoints <= 0) return ETCGMatchResult::Player1Wins;
	if (Player1WardPoints <= 0) return ETCGMatchResult::Player0Wins;
	return ETCGMatchResult::None;
}

void ATCG_GameState::GetCardsInLocation(int32 PlayerIndex, ETCGCardLocation Location, TArray<FTCGCardInstance>& OutCards) const
{
	UTCG_CardQueryService::GetCardsInLocation(this, PlayerIndex, Location, OutCards);
}

void ATCG_GameState::GetCardsInHand(int32 PlayerIndex, TArray<FTCGCardInstance>& OutCards) const
{
	UTCG_CardQueryService::GetCardsInHand(this, PlayerIndex, OutCards);
}

void ATCG_GameState::GetCardsInDeck(int32 PlayerIndex, TArray<FTCGCardInstance>& OutCards) const
{
	UTCG_CardQueryService::GetCardsInDeck(this, PlayerIndex, OutCards);
}

int32 ATCG_GameState::GetNextLocationIndex(int32 PlayerIndex, ETCGCardLocation Location) const
{
	return UTCG_CardQueryService::GetNextLocationIndex(this, PlayerIndex, Location);
}

bool ATCG_GameState::DrawCardInternal(const int32 PlayerIndex, FGuid& OutDrawnCardInstanceId)
{
	OutDrawnCardInstanceId.Invalidate();
	FTCGCardInstance* TopDeckCard = nullptr;
	for (FTCGCardInstance& Card : MatchCards)
	{
		if (Card.OwnerPlayerIndex != PlayerIndex || Card.Location != ETCGCardLocation::Deck) continue;
		if (!TopDeckCard || Card.LocationIndex > TopDeckCard->LocationIndex) TopDeckCard = &Card;
	}
	if (!TopDeckCard) return false;

	// Capture the hand insertion index before changing the card's location. If the
	// location is changed first, this card participates in its own max-index query
	// with its old deck index and creates artificial gaps in hand ordering.
	const int32 NewHandLocationIndex =
		GetNextLocationIndex(PlayerIndex, ETCGCardLocation::Hand);
	TopDeckCard->Location = ETCGCardLocation::Hand;
	TopDeckCard->LocationIndex = NewHandLocationIndex;
	TopDeckCard->ZoneId = NAME_None;
	TopDeckCard->StackId.Invalidate();
	TopDeckCard->StackIndex = INDEX_NONE;
	TopDeckCard->BurnStacks.Reset();
	TopDeckCard->BurnTickSerial = 0;
	TopDeckCard->LastBurnTickDamage = 0;
	TopDeckCard->BurnRemainingTurns = 0;
	TopDeckCard->BurnDamagePerTick = 0;
	TopDeckCard->BurnAppliedPlacementStepIndex = INDEX_NONE;
	OutDrawnCardInstanceId = TopDeckCard->CardInstanceId;
	return true;
}

bool ATCG_GameState::DrawCard(
	const int32 PlayerIndex,
	const ETCGDrawPresentationReason PresentationReason)
{
	FGuid DrawnCardInstanceId;
	if (!DrawCardInternal(PlayerIndex, DrawnCardInstanceId))
	{
		return false;
	}

	TArray<FGuid> DrawnCardInstanceIds;
	DrawnCardInstanceIds.Add(DrawnCardInstanceId);
	NotifyDrawPresentation(PlayerIndex, DrawnCardInstanceIds, PresentationReason);
	return true;
}

int32 ATCG_GameState::DrawCards(
	const int32 PlayerIndex,
	const int32 Count,
	const ETCGDrawPresentationReason PresentationReason)
{
	TArray<FGuid> DrawnCardInstanceIds;
	DrawnCardInstanceIds.Reserve(FMath::Max(0, Count));
	for (int32 DrawIndex = 0; DrawIndex < Count; ++DrawIndex)
	{
		FGuid DrawnCardInstanceId;
		if (!DrawCardInternal(PlayerIndex, DrawnCardInstanceId))
		{
			break;
		}
		DrawnCardInstanceIds.Add(DrawnCardInstanceId);
	}

	NotifyDrawPresentation(PlayerIndex, DrawnCardInstanceIds, PresentationReason);
	return DrawnCardInstanceIds.Num();
}

void ATCG_GameState::NotifyDrawPresentation(
	const int32 DrawingPlayerIndex,
	const TArray<FGuid>& DrawnCardInstanceIds,
	const ETCGDrawPresentationReason PresentationReason)
{
	const bool bShowEmptyPlacementDraw =
		PresentationReason == ETCGDrawPresentationReason::PlacementTurn
		&& DrawnCardInstanceIds.IsEmpty();
	if (!HasAuthority() || !GetWorld() || (DrawnCardInstanceIds.IsEmpty() && !bShowEmptyPlacementDraw))
	{
		return;
	}

	TArray<FTCGCardInstance> ResultingHand;
	GetCardsInHand(DrawingPlayerIndex, ResultingHand);
	if ((PresentationReason == ETCGDrawPresentationReason::Effect
			|| PresentationReason == ETCGDrawPresentationReason::WardBreak
			|| PresentationReason == ETCGDrawPresentationReason::Mulligan)
		&& !DrawnCardInstanceIds.IsEmpty())
	{
		const float DrawFlightSeconds = FMath::Max(0.05f, EffectDrawCardPresentationSeconds)
			+ TCGPresentationTiming::CardToHandApexSlowdownSeconds
			+ (FMath::Max(0, DrawnCardInstanceIds.Num() - 1)
				* FMath::Max(0.0f, EffectDrawCardStaggerSeconds));
		RegisterEffectPresentationHold(DrawFlightSeconds);
	}
	const int32 PresentationSerial = NextDrawPresentationSerial++;
	TArray<FTCGDrawCardPresentationSnapshot> OwnerVisibleCards;
	OwnerVisibleCards.Reserve(DrawnCardInstanceIds.Num());
	for (const FGuid& DrawnCardInstanceId : DrawnCardInstanceIds)
	{
		const FTCGCardInstance* DrawnCard = FindCardInstance(DrawnCardInstanceId);
		if (!DrawnCard)
		{
			continue;
		}

		FTCGDrawCardPresentationSnapshot& Snapshot = OwnerVisibleCards.AddDefaulted_GetRef();
		Snapshot.CardInstanceId = DrawnCard->CardInstanceId;
		Snapshot.CardDefinitionId = DrawnCard->CardDefinitionId;
		if (const UTCG_CardDefinition* CardDefinition =
			FindDebugCardDefinitionById(DrawnCard->CardDefinitionId))
		{
			Snapshot.CardName = CardDefinition->DisplayName;
			Snapshot.CardArtPath = CardDefinition->CardArt.ToSoftObjectPath();
		}
		Snapshot.Element = DrawnCard->Element;
		Snapshot.Attack = GetFinalAttack(DrawnCard->CardInstanceId);
		Snapshot.Defense = DrawnCard->BaseDefense;
		Snapshot.Cost = DrawnCard->Cost;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		ATCG_PlayerController* Controller = Cast<ATCG_PlayerController>(It->Get());
		if (!Controller)
		{
			continue;
		}

		const ATCG_PlayerState* ViewerPlayerState = Controller->GetPlayerState<ATCG_PlayerState>();
		const bool bDrawingPlayerOwnsThisView = ViewerPlayerState
			&& ViewerPlayerState->PlayerIndex == DrawingPlayerIndex;
		Controller->ClientQueueDrawPresentation(
			PresentationSerial,
			DrawingPlayerIndex,
			DrawnCardInstanceIds.Num(),
			ResultingHand.Num(),
			PresentationReason,
			bDrawingPlayerOwnsThisView
				? OwnerVisibleCards
				: TArray<FTCGDrawCardPresentationSnapshot>());
	}
}

bool ATCG_GameState::PlayFirstCardFromHandToZone(int32 PlayerIndex, FName ZoneId)
{
	TArray<FTCGCardInstance> HandCards;
	GetCardsInHand(PlayerIndex, HandCards);
	if (HandCards.Num() <= 0) return false;
	return PlayerPlayCardToZone(PlayerIndex, HandCards[0].CardInstanceId, ZoneId);
}

void ATCG_GameState::CreateDebugTestCards()
{
	UTCG_DebugScenarioRunner::CreateDebugTestCards(this);
}

bool ATCG_GameState::SetupDebugMatch()
{
	return UTCG_DebugScenarioRunner::SetupDebugMatch(this);
}

void ATCG_GameState::RunDebugTurnFlow()
{
	UTCG_DebugScenarioRunner::RunDebugTurnFlow(this);
}
