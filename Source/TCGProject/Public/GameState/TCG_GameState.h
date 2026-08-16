#pragma once

#include "CoreMinimal.h"
#include "Cards/TCG_CardDefinition.h"
#include "Cards/TCG_CardTypes.h"
#include "GameFramework/GameState.h"
#include "GameState/TCG_EffectChainTypes.h"
#include "GameState/TCG_BattlePresentationTypes.h"
#include "GameState/TCG_CardPresentationTypes.h"
#include "GameState/TCG_MatchTypes.h"
#include "GameState/TCG_PendingChoiceTypes.h"
#include "TimerManager.h"
#include "TCG_GameState.generated.h"

class ATCG_PlayerController;
class FTCGBattleChoiceResumeSupersedesStaleTimerTest;

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGDeckRecipeEntry
{
	GENERATED_BODY()

	/** The authored card definition to include in this deck. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Deck")
	FName CardDefinitionId = NAME_None;

	/** Number of physical copies to create. Deck rules allow one to three. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TCG|Deck", meta = (ClampMin = "1", ClampMax = "3", UIMin = "1", UIMax = "3"))
	int32 Copies = 1;
};

UCLASS()
class TCGPROJECT_API ATCG_GameState : public AGameState
{
	GENERATED_BODY()

	friend class FTCGBattleChoiceResumeSupersedesStaleTimerTest;

public:
	ATCG_GameState();
	/** Constructed Main Decks fill the deck builder's three rows of ten cards. */
	static constexpr int32 MinimumDeckSize = 30;
	static constexpr int32 MaximumDeckSize = 30;
	/** Every legal constructed loadout contains exactly this many reserve cards. */
	static constexpr int32 ExtraDeckSize = 3;
	static constexpr int32 MaxCopiesPerCard = 3;
	/** Each empty-field check breaks one Ward; reaching zero loses the match. */
	static constexpr int32 StartingWardPoints = 3;

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Loads every authored card definition under /Game/Data on both server and clients. */
	int32 LoadCardDefinitionsFromDataFolder();

public:
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	int32 TurnNumber = 0;

	/** Monotonic serial for individual player turns. Used by summoning sickness and once-per-turn rules. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	int32 ActionTurnSerial = 0;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	int32 RoundNumber = 0;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	int32 PlacementStepIndex = 0;

	/** Legacy declaration cursor retained for old debug scenarios and presentation compatibility. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Battle")
	int32 BattleStepIndex = 0;

	/** Current attack interaction: choose an attack-ready Unit, then one highlighted legal target. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Battle")
	ETCGBattleSelectionStage BattleSelectionStage = ETCGBattleSelectionStage::None;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Battle")
	FGuid SelectedBattleAttackerCardInstanceId;

	/** Attack-ready Units, or legal targets after an attacker has been selected. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Battle")
	TArray<FGuid> BattleEligibleCardInstanceIds;

	/**
	 * Legacy list of lanes used during Player 0's current action turn.
	 * The legacy property name is retained for Blueprint/save compatibility; the
	 * list is cleared when Player 0's next alternating action turn begins.
	 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	TArray<int32> Player0PlacementFieldZonesUsedThisRound;

	/** Player 1 counterpart to Player0PlacementFieldZonesUsedThisRound. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	TArray<int32> Player1PlacementFieldZonesUsedThisRound;

	/** Legacy replicated overlay record retained for Blueprint/save compatibility; lane usage now owns turn locking. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	TArray<FGuid> Player0NormallyOverlaidStackIdsThisRound;

	/** Legacy Player 1 counterpart retained for Blueprint/save compatibility. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	TArray<FGuid> Player1NormallyOverlaidStackIdsThisRound;

	/** Legacy authoring property retained for asset compatibility; live rounds now contain one action turn per player. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules", meta = (ClampMin = "1", UIMin = "1"))
	int32 PlacementStepsPerPlayer = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules", meta = (ClampMin = "0", UIMin = "0"))
	int32 InitialHandSize = 4;

	/** Cards drawn by the active player before each alternating action turn. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules", meta = (ClampMin = "0", UIMin = "0"))
	int32 CardsDrawnPerPlayerAtRoundStart = 1;

	/** Legacy authoring value retained for asset compatibility. Zero means unlimited; live matches no longer end by round count. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules", meta = (ClampMin = "0", UIMin = "0"))
	int32 MaxRoundNumber = 0;

	/** Legacy Water mirror switch. Normal Fire testing keeps this disabled. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	bool bUseSharedWaterPrototypeDecks = false;

	/**
	 * Temporary focused authoring mode for the Fire package. Each player starts
	 * with the two-card Ashen test hand and deterministic effect-test locations.
	 * Disable this to restore normal 30-card deck construction and mulligan.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks|Testing")
	bool bUseFixedThreeCardFireTestSetup = false;

	/** Legacy/default deck-element identity retained for rules and Blueprint compatibility. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	ETCGCardElement Player0DeckElement = ETCGCardElement::Dark;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	ETCGCardElement Player1DeckElement = ETCGCardElement::Fire;

	/**
	 * Explicit mixed-element Player 0 Main Deck recipe. The expanded recipe must
	 * contain exactly 30 cards, with at most three copies of any CardDefinitionId
	 * across Main and Extra. Empty recipes are invalid at match startup.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	TArray<FTCGDeckRecipeEntry> Player0DeckRecipe;

	/** Player 1 counterpart to Player0DeckRecipe. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	TArray<FTCGDeckRecipeEntry> Player1DeckRecipe;

	/** Three-card Ward-break reserve. Its copies share the main-deck copy limit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	TArray<FTCGDeckRecipeEntry> Player0ExtraDeckRecipe;

	/** Player 1 counterpart to Player0ExtraDeckRecipe. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Rules|Decks")
	TArray<FTCGDeckRecipeEntry> Player1ExtraDeckRecipe;

	/** Holds the opening Draw Phase until both four-card flights have landed and mulligan choices may open. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float OpeningDrawPhasePresentationSeconds = 1.15f;

	/** Holds each active player's action-turn draw until its card flight has landed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float RoundDrawPhasePresentationSeconds = 0.75f;

	/** Legacy Battle-Phase lead-in retained for asset compatibility. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float BattlePresentationLeadInSeconds = 1.45f;

	/** Turn, lunge, impact, and return time for one battle declaration. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.4", UIMin = "0.4"))
	float BattleAttackPresentationSeconds = 0.90f;

	/** Small pause after an attack result appears before Main-Phase input reopens. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float BattleResultPauseSeconds = 0.40f;

	/** Readable authoritative End Phase before the next round becomes actionable. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.25", UIMin = "0.25"))
	float RoundEndPresentationSeconds = 1.0f;

	/** Duration shared by the client field-drop cue and the authoritative placement hold. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.01", UIMin = "0.01"))
	float PlacementSlamPresentationSeconds = 0.52f;

	/** Readability beat after the slam settles before Main-Phase input reopens. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float PostPlacementSlamTurnDelaySeconds = 0.50f;

	/** Lift, emphasis, and settle duration for one resolved effect source. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.10", UIMin = "0.10"))
	float EffectActivationPresentationSeconds = 1.0f;

	/** Flight time for one card drawn by an effect, serialized after its activation cue. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.05", UIMin = "0.05"))
	float EffectDrawCardPresentationSeconds = 0.55f;

	/** Additional start delay between cards in a multi-card effect draw. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float EffectDrawCardStaggerSeconds = 0.10f;

	/** Keeps prototype matches moving until the optional-effect prompt is wired in UI. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Prototype")
	bool bAutoAcceptOptionalEffectsForPrototype = false;

	/** Automatic first-target fallback used until the target picker is connected. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Prototype")
	bool bAutoResolveEffectTargetsForPrototype = false;

	/** Deliberate server-side pause between test-AI decisions so its plays remain readable. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Testing|AI",
		meta = (ClampMin = "0.05", UIMin = "0.05"))
	float TestAIDecisionIntervalSeconds = 0.45f;

	/** Locks placement input while the just-played card's slam presentation completes. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	bool bPlacementTransitionPending = false;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	int32 CurrentTurnPlayerIndex = INDEX_NONE;

	/** Public Aether totals for Player 0. Effects may overcharge Current beyond Maximum. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Aether")
	FTCGPlayerAetherState Player0Aether;

	/** Public Aether totals for Player 1. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Aether")
	FTCGPlayerAetherState Player1Aether;

	/** Public match protection for Player 0. Empty at the end of the opponent's turn breaks one Ward. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Ward")
	int32 Player0WardPoints = StartingWardPoints;

	/** Public match protection for Player 1. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Ward")
	int32 Player1WardPoints = StartingWardPoints;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	ETCGMatchPhase CurrentPhase = ETCGMatchPhase::WaitingForPlayers;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Match")
	ETCGMatchResult MatchResult = ETCGMatchResult::None;

	/** Public opening state only. Mulligan card identities remain authority/owner-private. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Mulligan")
	bool bOpeningMulliganActive = false;

	/** Bit 0/1 records which player has submitted; no selected-card information is replicated. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Mulligan")
	uint8 MulliganCompletedPlayerMask = 0;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MatchHUDState, Category = "TCG|Cards")
	TArray<FTCGCardInstance> MatchCards;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Effects")
	TArray<FTCGTemporaryAttackBoost> TemporaryAttackBoosts;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingDiscardChoice PendingDiscardChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingOptionalEffectChoice PendingOptionalEffectChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingEffectTargetChoice PendingEffectTargetChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingGraveyardToDeckChoice PendingGraveyardToDeckChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingHandToTopDeckChoice PendingHandToTopDeckChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingPlayToEmptyZoneChoice PendingPlayToEmptyZoneChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingAttachSourceToWaterUnitChoice PendingAttachSourceToWaterUnitChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingRevealDeckChoice PendingRevealDeckChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingPlayGraveyardCardToEmptyZoneChoice PendingPlayGraveyardCardToEmptyZoneChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingGraveyardCardsToHandAndTopDeckChoice PendingGraveyardCardsToHandAndTopDeckChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingRemoveMaterialChoice PendingRemoveMaterialChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingSwapOpponentUnitZonesChoice PendingSwapOpponentUnitZonesChoice;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGPendingExtraDeckToHandChoice PendingExtraDeckToHandChoice;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TCG|Debug")
	TArray<TObjectPtr<UTCG_CardDefinition>> DebugCardDefinitions;

	/** The field is one row of four zones: 0-3 from the owning player's seat. */
	static constexpr int32 FieldZoneColumnCount = 4;
	static constexpr int32 FieldZoneRankCount = 1;
	static constexpr int32 FieldZoneCount = FieldZoneColumnCount * FieldZoneRankCount;

	static FName GetFieldZoneId(int32 PlayerIndex, int32 FieldIndex);
	/** Returns the opposing player's exact facing zone by mirroring its column. */
	static int32 GetOpposingFieldZoneIndex(int32 FieldIndex);
	/** Horizontal distance between authored zone indices after both are expressed from one seat. */
	static int32 GetFieldZoneGridDistance(int32 FirstFieldIndex, int32 SecondFieldIndex);

	/** Refreshes local presentation only after its replicated snapshot has arrived. */
	UFUNCTION()
	void OnRep_MatchHUDState();

public:
	// Match lifecycle
	/** Clears legacy recipes and restores ordinary non-test match settings. */
	void ConfigureStandardFireMatch();
	/**
	 * Validates one saved physical 30+3 loadout against the authoritative card
	 * catalog, aggregates it into recipe rows, and assigns it to both players.
	 */
	bool ApplySavedDeckForBothPlayers(
		const TArray<FName>& MainDeckCardIds,
		const TArray<FName>& ExtraDeckCardIds,
		FString& OutFailureReason);
	void StartMatch();
	void SetPhase(ETCGMatchPhase NewPhase);
	void SetMatchResult(ETCGMatchResult NewMatchResult);
	void EndMatch(ETCGMatchResult FinalResult);
	bool IsMatchOver() const;
	void SetCurrentTurnPlayer(int32 NewPlayerIndex);
	/** Deals the opening hand once, then starts this round's alternating draw-and-place turns. */
	bool BeginLiveRoundPlacement();
	/** Continues the interactive match after a successful placement. */
	bool ContinueLiveMatchAfterPlacement();

	// Single-client test opponent. This is authority-only and deliberately has no
	// fake PlayerController, so every action still passes through normal rule APIs.
	void EnableTestAIOpponent(int32 PlayerIndex = 1);
	void DisableTestAIOpponent();
	bool IsTestAIOpponentEnabled() const { return bTestAIOpponentEnabled; }
	int32 GetTestAIOpponentPlayerIndex() const
	{
		return bTestAIOpponentEnabled ? TestAIOpponentPlayerIndex : INDEX_NONE;
	}
	/** Executes at most one decision. Public for deterministic automation coverage. */
	bool RunTestAIOpponentDecisionNow();

	// Opening mulligan
	UFUNCTION(BlueprintPure, Category = "TCG|Mulligan")
	bool IsOpeningMulliganActive() const { return bOpeningMulliganActive; }

	UFUNCTION(BlueprintPure, Category = "TCG|Mulligan")
	bool IsMulliganPendingForPlayer(int32 PlayerIndex) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Mulligan")
	bool HasAnyPendingMulliganChoice() const;

	/** Authority-side viewer-scoped candidate query. Never replicate this array publicly. */
	UFUNCTION(BlueprintPure, Category = "TCG|Mulligan")
	void GetPendingMulliganChoiceOptions(
		int32 PlayerIndex,
		TArray<FGuid>& OutCardInstanceIds) const;

	/** Submits this player's one opening mulligan. An empty array explicitly keeps the hand. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Mulligan")
	bool SubmitPendingMulliganChoice(
		int32 PlayerIndex,
		const TArray<FGuid>& ChosenCardInstanceIds);

	bool IsLiveBattleSequenceActive() const { return bLiveBattleSequenceActive; }
	/** True only while one committed attack declaration is being presented or resolved. */
	bool IsAttackDeclarationInProgress() const;
	void MarkBattleDeclarationPausedBeforeComparison();
	bool ConsumeBattleDeclarationComparisonResume();
	void BeginBattleDestructionReplacementSequence();
	void BeginBattleDeclarationContext(
		const FGuid& AttackerCardInstanceId,
		const FGuid& DefenderCardInstanceId);
	void EndBattleDeclarationContext();
	bool IsActiveBattleDeclaration(
		const FGuid& AttackerCardInstanceId,
		const FGuid& DefenderCardInstanceId) const;
	bool PreventRetaliationForActiveBattleDeclaration(
		const FGuid& AttackerCardInstanceId,
		const FGuid& DefenderCardInstanceId);
	bool IsRetaliationPreventedForActiveBattleDeclaration() const;
	/** Cancels the active declaration before combat damage, preserving the attack use. */
	bool NegateActiveBattleDeclaration(
		const FGuid& AttackerCardInstanceId,
		const FGuid& DefenderCardInstanceId);
	bool IsActiveBattleDeclarationNegated() const;
	void LockActiveBattleDamage(
		int32 AttackerDamage,
		int32 DefenderRetaliationDamage,
		int32 AttackerDefenseBeforeDamage,
		int32 DefenderDefenseBeforeDamage);
	bool GetLockedActiveBattleDamage(
		int32& OutAttackerDamage,
		int32& OutDefenderRetaliationDamage,
		int32& OutAttackerDefenseBeforeDamage,
		int32& OutDefenderDefenseBeforeDamage) const;

	// Placement
	int32 GetPlacementStepPlayer() const;
	int32 GetMaxPlacementStepCount() const;
	bool IsPlacementPhaseComplete() const;
	bool CanPlayerActInPlacementStep(int32 PlayerIndex) const;
	/** True while this player may safely close their current Main Phase turn. */
	bool CanPlayerEndTurn(int32 PlayerIndex) const;
	/**
	 * True when End Turn is legal and this player has exhausted every normal
	 * Main-Phase action: no legal hand play, attack, or manual card activation.
	 */
	bool ShouldEmphasizeEndTurn(int32 PlayerIndex) const;
	/** Authority-only manual turn handoff invoked by the End Turn button or test AI. */
	bool EndPlayerTurn(int32 PlayerIndex);
	int32 GetCompletedPlacementStepsForPlayer(int32 PlayerIndex) const;
	int32 GetNextRequiredFieldZoneIndex(int32 PlayerIndex) const;
	/** True when this player's field index is a valid destination lane. */
	bool CanPlayerPlaceInFieldZone(int32 PlayerIndex, int32 FieldIndex) const;
	/** Legacy compatibility query for the old per-stack overlay lock. */
	bool HasPlayerNormallyOverlaidStackThisRound(int32 PlayerIndex, const FGuid& StackId) const;
	bool AdvancePlacementStep();

	// Aether
	/** Starts one personal action turn and adds that turn's full maximum, preserving unspent Aether. */
	void RefreshAetherForPlacementTurn(int32 PlayerIndex);

	UFUNCTION(BlueprintPure, Category = "TCG|Aether")
	int32 GetCurrentAether(int32 PlayerIndex) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Aether")
	int32 GetMaximumAether(int32 PlayerIndex) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Aether")
	int32 GetAetherPlacementTurnsStarted(int32 PlayerIndex) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Aether")
	bool CanPlayerAffordAetherCost(int32 PlayerIndex, int32 Cost) const;

	/** Pays an Aether cost atomically. Zero is legal; negative costs are rejected. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Aether")
	bool SpendAether(int32 PlayerIndex, int32 Amount);

	/** Adds current Aether without raising the maximum, allowing overcharged totals. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Aether")
	bool GainAether(int32 PlayerIndex, int32 Amount);
	/** Number of active top Units controlled by PlayerIndex that currently have Burn. */
	int32 CountBurningUnitsControlledBy(int32 PlayerIndex) const;
	/** Number of active top Units controlled by PlayerIndex that currently have CURSE. */
	int32 CountCursedUnitsControlledBy(int32 PlayerIndex) const;
	/** Printed Cost after continuous in-hand cost reductions, before Essence payment. */
	int32 GetEffectiveCardPlayCost(const FGuid& CardInstanceId) const;
	/** Printed DEF plus currently active continuous DEF modifiers. */
	int32 GetEffectiveMaximumDefense(const FGuid& CardInstanceId) const;
	/** Re-evaluates every live Unit whose DEF depends on the Burning Unit count. */
	void RefreshContinuousBurningUnitBonuses();
	/** Re-evaluates every live Unit whose DEF depends on filtered active Units such as CURSED Units. */
	void RefreshContinuousCursedUnitBonuses();

	// Ward
	UFUNCTION(BlueprintPure, Category = "TCG|Ward")
	int32 GetCurrentWard(int32 PlayerIndex) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Ward")
	int32 GetMaximumWard(int32 PlayerIndex) const { return IsValidPlayerIndex(PlayerIndex) ? StartingWardPoints : 0; }

	/**
	 * Records one completed action turn and resolves its once-only opposing-field
	 * Ward challenge. Public for deterministic rules tests; authority remains the
	 * sole mutator and duplicate calls for the same ending player in one round are
	 * rejected.
	 */
	bool ApplyEmptyBoardWardLossAfterTurn(
		int32 EndingPlayerIndex,
		bool bDeferExtraDeckRewardUntilPresentation = false);

	/** Owner-client acknowledgement that its deferred Ward cue has actually started. */
	void NotifyWardBreakPresentationStarted(
		ATCG_PlayerController* Controller,
		int32 PresentationSerial);

	// Battle selection
	int32 GetBattleStepPlayer() const;
	int32 GetMaxBattleStepCount() const;
	bool IsBattlePhaseComplete() const;
	bool IsAwaitingBattleSelectionForPlayer(int32 PlayerIndex) const;
	bool IsCardEligibleForCurrentBattleSelection(int32 PlayerIndex, const FGuid& CardInstanceId) const;
	/** Current-turn attack permission, including summoning sickness and inherited exceptions. */
	bool CanCardAttackThisTurn(int32 PlayerIndex, const FGuid& CardInstanceId) const;
	void GetLegalBattleTargetsForAttacker(
		int32 AttackingPlayerIndex,
		const FGuid& AttackerCardInstanceId,
		TArray<FGuid>& OutTargetCardInstanceIds) const;
	bool SubmitBattleCardSelection(int32 PlayerIndex, const FGuid& CardInstanceId);

	// Card instances and lookup
	FTCGCardInstance& AddCardInstance(
		FName CardDefinitionId,
		ETCGCardElement Element,
		int32 BaseAttack,
		int32 OwnerPlayerIndex,
		ETCGCardLocation StartingLocation,
		int32 Cost = 0,
		int32 BaseDefense = INDEX_NONE);

	FTCGCardInstance* AddCardInstanceFromDefinition(
		const UTCG_CardDefinition* CardDefinition,
		int32 OwnerPlayerIndex,
		ETCGCardLocation StartingLocation);

	FTCGCardInstance& AddDebugCardInstance(
		FName CardDefinitionId,
		ETCGCardElement FallbackElement,
		int32 FallbackBaseAttack,
		int32 OwnerPlayerIndex,
		ETCGCardLocation StartingLocation);

	FTCGCardInstance* FindCardInstance(const FGuid& CardInstanceId);
	const FTCGCardInstance* FindCardInstance(const FGuid& CardInstanceId) const;
	FTCGCardInstance* FindTopCardInStack(const FGuid& StackId);
	const FTCGCardInstance* FindTopCardInStack(const FGuid& StackId) const;
	const FTCGCardInstance* FindTopCardInZone(FName ZoneId) const;

	// Placement validation and play
	/** Normal overlay rule: same element and a strictly higher printed Cost than the active card. */
	bool CanPlaceCardOnStack(const FGuid& CardInstanceId, const FGuid& TargetStackId) const;
	/** Effect helper that ignores only the element rule while preserving the strictly-higher Cost rule. */
	bool CanPlaceCardOnStackIgnoringElement(const FGuid& CardInstanceId, const FGuid& TargetStackId) const;
	/** Starts a new Unit of any printed Cost, provided the destination zone is empty. */
	bool PlaceCardAsNewStack(const FGuid& CardInstanceId, FName ZoneId);
	/** Places a card as the new active card, with independent effect-authored rule bypasses. */
	bool PlaceCardOnStack(
		const FGuid& CardInstanceId,
		const FGuid& TargetStackId,
		bool bIgnoreElementRestriction = false,
		bool bIgnoreCostRestriction = false);
	/** Plays a hand card into an empty zone or legally over the active card in an occupied zone. */
	bool PlayCardToZone(const FGuid& CardInstanceId, FName ZoneId);
	/** Effect-driven overlay play. It never spends Aether; each normal restriction can be bypassed explicitly. */
	bool PlayCardOnUnitByEffect(
		const FGuid& CardInstanceId,
		const FGuid& TargetUnitCardInstanceId,
		bool bIgnoreElementRestriction = false,
		bool bIgnoreCostRestriction = false);
	bool DoesUnitHaveInheritedCannotBeDestroyedByCardEffects(const FGuid& TopCardInstanceId);
	bool IsValidPlayerIndex(int32 PlayerIndex) const;
	bool IsCurrentTurnPlayer(int32 PlayerIndex) const;
	bool CanPlayerActInCurrentPhase(int32 PlayerIndex) const;
	bool IsFieldZoneForPlayer(FName ZoneId, int32 PlayerIndex) const;
	/** Computes the exact Aether payment before a normal play commits. */
	bool TryGetAetherCostForPlayToZone(
		const FGuid& CardInstanceId,
		FName ZoneId,
		int32& OutAetherCost) const;
	bool CanPlayerPlayCardToZone(int32 PlayerIndex, const FGuid& CardInstanceId, FName ZoneId) const;
	bool PlayerPlayCardToZone(
		int32 PlayerIndex,
		const FGuid& CardInstanceId,
		FName ZoneId,
		bool bDeferPlacementAdvanceForPresentation = false);

	/** Emits one privacy-sanitized public cue after an authoritative movement commits. */
	void NotifyCardMovementPresentation(
		const FTCGCardInstance& Before,
		const FTCGCardInstance& After,
		ETCGCardMoveReason MoveReason,
		ETCGCardTravelStyle ExplicitStyle = ETCGCardTravelStyle::Auto);

	/** Queues one simultaneous DEF-change beat before any resulting movement cue. */
	void NotifyDefenseStatChangePresentation(
		const TArray<FTCGCardInstance>& ChangedUnitSnapshots,
		bool bBattleImpact = false,
		bool bForceLethal = false,
		const TMap<FGuid, int32>* BurnTickDamageByCard = nullptr);

	/** Compatibility wrapper for direct destruction paths that always present zero DEF. */
	void NotifyLethalDefensePresentation(
		const TArray<FTCGCardInstance>& LethalUnitSnapshots);
	/** Captures the exact pre-change DEF for the next explicit stat beat. */
	void StageLethalDefensePresentationPreviousValue(
		const FGuid& CardInstanceId,
		int32 PreviousDefense);
	/** Removes a staged value when a destruction replacement keeps the Unit alive. */
	void ClearLethalDefensePresentationPreviousValue(const FGuid& CardInstanceId);

#if WITH_DEV_AUTOMATION_TESTS
	/** Authority-side presentation stream retained only in automation builds. */
	const TArray<FTCGCardPresentationEvent>& GetDebugCardPresentationEvents() const
	{
		return DebugCardPresentationEvents;
	}
#endif

	// Card definitions and effects
	bool ExecuteCardTrigger(const FGuid& CardInstanceId, ETCGEffectTrigger Trigger);
	bool DoesCardEffectMatchTrigger(const FTCGCardEffectRef& EffectRef, ETCGEffectTrigger Trigger) const;
	const UTCG_CardDefinition* FindDebugCardDefinitionById(FName CardDefinitionId) const;
	bool HasDebugCardDefinition(FName CardDefinitionId) const;
	bool ValidateDebugCardDefinitions() const;
	/** Resolves and validates one player's recipe into exactly 30 definition references. */
	bool BuildDeckDefinitionsForPlayer(
		int32 PlayerIndex,
		TArray<const UTCG_CardDefinition*>& OutDeckDefinitions,
		FString* OutFailureReason = nullptr) const;
	/** Resolves the complete legal loadout and enforces the shared three-copy cap. */
	bool BuildDeckLoadoutDefinitionsForPlayer(
		int32 PlayerIndex,
		TArray<const UTCG_CardDefinition*>& OutMainDeckDefinitions,
		TArray<const UTCG_CardDefinition*>& OutExtraDeckDefinitions,
		FString* OutFailureReason = nullptr) const;
	int32 GetPrintedEffectRefsForCard(const FTCGCardInstance& Card, TArray<FTCGCardEffectRef>& OutEffectRefs) const;
	/**
	 * Returns every eligible effect inherited by the active Unit, preserving the
	 * physical card that printed each effect as its source. Essence On Death and
	 * destroyed-by-battle triggers are excluded; only the active top card receives
	 * those Unit-death events. Cards are returned bottom to top.
	 */
	int32 GetInheritedEffectRefsForUnit(
		const FGuid& TopCardInstanceId,
		TArray<FGuid>& OutSourceCardInstanceIds,
		TArray<FTCGCardEffectRef>& OutEffectRefs) const;
	int32 GetPrintedEffectsForCardTrigger(
		const FTCGCardInstance& Card,
		ETCGEffectTrigger Trigger,
		TArray<FName>& OutEffectIds) const;

	// Effect chains
	bool AddCardTriggerToChain(
		TArray<FTCGEffectChainEntry>& Chain,
		const FGuid& SourceCardInstanceId,
		const FGuid& TargetCardInstanceId,
		ETCGEffectTrigger Trigger,
		FName EffectId);

	bool ResolveDebugEffectChainEntry(const FTCGEffectChainEntry& ChainEntry);

	bool AddCardEffectRefToChain(
		TArray<FTCGEffectChainEntry>& Chain,
		const FGuid& SourceCardInstanceId,
		const FGuid& TargetCardInstanceId,
		const FTCGCardEffectRef& EffectRef);

	void ApplyDebugEffectChainEntryRequirements(FTCGEffectChainEntry& ChainEntry) const;
	bool CanResolveEffectChainEntry(const FTCGEffectChainEntry& ChainEntry) const;
	int32 BuildStackOnPlayEffectChain(const FGuid& TopCardInstanceId, TArray<FTCGEffectChainEntry>& OutChain);
	/** Appends every response raised by the same Unit-play event and marks the completed simultaneous batch. */
	int32 AppendUnitPlayedResponsesToEventChain(
		const FGuid& PlayedCardInstanceId,
		TArray<FTCGEffectChainEntry>& InOutChain);
	int32 BuildYourUnitDestroyedGraveyardResponseChain(
		int32 DestroyedUnitOwnerPlayerIndex,
		const FGuid& DestroyedTopCardInstanceId,
		TArray<FTCGEffectChainEntry>& OutChain);

	int32 BuildYourUnitDestroyedByOpponentCardEffectGraveyardResponseChain(
		int32 DestroyedUnitOwnerPlayerIndex,
		const FGuid& DestroyedTopCardInstanceId,
		const FGuid& DestroyingUnitCardInstanceId,
		TArray<FTCGEffectChainEntry>& OutChain);
	bool ResolveEffectChain(const TArray<FTCGEffectChainEntry>& Chain);
	bool ResolveEffectChainEntry(const FTCGEffectChainEntry& ChainEntry);
	bool ResolveModularEffectChainEntry(const FTCGEffectChainEntry& ChainEntry);
	/**
	 * Groups several destruction commits into one trigger event. Participant stack
	 * cards are excluded as witnesses until the complete event has been collected.
	 */
	FGuid BeginSimultaneousDestructionTriggerEvent(
		const TArray<FGuid>& DestroyedTopCardInstanceIds);
	void EndSimultaneousDestructionTriggerEvent(const FGuid& TriggerEventId);
	FGuid GetTriggerEventIdForChainConstruction() const
	{
		return ActiveSimultaneousDestructionTriggerEventId;
	}
	bool IsExcludedTriggerWitnessForCurrentDestructionEvent(
		const FGuid& CardInstanceId) const
	{
		return ActiveDestructionEventExcludedWitnessIds.Contains(CardInstanceId);
	}
	bool ResolveEffectStep(
		FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectStep& Step,
		bool bPreviousStepSucceeded,
		int32 AuthoredStepIndex = INDEX_NONE,
		bool bActivationPreparation = false);
	/** Authored effect currently executing a movement-producing step, used by generic recursion guards. */
	FName GetResolvingEffectIdForMovementEvent() const { return ResolvingEffectIdForMovementEvent; }
	bool IsMovementRecursionGuardKeyActive(const FString& GuardKey) const
	{
		return ResolvingMovementRecursionGuardKeys.Contains(GuardKey);
	}

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingOptionalEffectChoice(int32 PlayerIndex, bool bAccept);

	/**
	 * Assigns one simultaneous trigger its next chain position. Ordinary optional
	 * batches may finish early; Resonate On Play batches require every listed link.
	 */
	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingOptionalEffectOrderChoice(
		int32 PlayerIndex,
		const FGuid& OptionId,
		bool bFinishWithoutRemainingEffects);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingOptionalEffectChoice() const { return PendingOptionalEffectChoice.bIsPending; }

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasAnyPendingEffectChoice() const;

	/** Returns the suspended effect behind a normal pending choice; ordering batches have no single active entry. */
	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool GetActivePendingChoiceEffectContext(FTCGEffectChainEntry& OutEntry) const;

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingEffectTargetChoice(int32 PlayerIndex, const FGuid& ChosenCardInstanceId);

	/** Submits one complete ordered target declaration in a single UI action. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingEffectTargetChoices(
		int32 PlayerIndex,
		const TArray<FGuid>& ChosenCardInstanceIds);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool CancelPendingEffectTargetChoice(int32 PlayerIndex);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingEffectTargetChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const
	{
		OutCardInstanceIds = PendingEffectTargetChoice.EligibleCardInstanceIds;
	}

	/** Server-side entry point for cards with an authored Main-Phase activated effect. */
	UFUNCTION(BlueprintCallable, Category = "TCG|Effects")
	bool ActivateMainPhaseCardEffect(int32 PlayerIndex, const FGuid& SourceCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Effects")
	bool CanActivateMainPhaseCardEffect(int32 PlayerIndex, const FGuid& SourceCardInstanceId) const;

	/** Global event hooks shared by normal plays and effect-driven plays. */
	void HandleCardPlayedFromGraveyard(const FGuid& PlayedCardInstanceId);
	int32 AppendCardPlayedFromGraveyardTriggersToEventChain(
		const FGuid& PlayedCardInstanceId,
		TArray<FTCGEffectChainEntry>& InOutChain);
	void QueueCardPlayedFromGraveyardTriggers(const FGuid& PlayedCardInstanceId);
	void QueueEffectChainAfterCurrentResolution(const TArray<FTCGEffectChainEntry>& Chain);
	void HandleCardDiscardedByEffect(const FGuid& DiscardedCardInstanceId);
	void HandleCardsDiscardedByEffect(const TArray<FGuid>& DiscardedCardInstanceIds);
	void ResolveEndPhaseEffects();
	/** Resolves active controller-turn-end passives exactly once after statuses settle. */
	void ResolveControllerTurnEndEffects(int32 EndingPlayerIndex);
	/** Builds and resolves one Burn damage link for every burning active Unit. */
	bool ProcessEndOfPlacementTurnStatuses(int32 EndingPlayerIndex);
	/** Appends the runtime-granted On Death curse before its source leaves the field. */
	int32 AppendGrantedOnDeathEffects(
		const FGuid& DestroyedCardInstanceId,
		TArray<FTCGEffectChainEntry>& InOutChain);
	bool ApplyBurnToCard(
		const FGuid& TargetCardInstanceId,
		int32 DurationTurns = 2,
		int32 DamagePerTick = 1,
		const FGuid& SourceCardInstanceId = FGuid(),
		int32 SourceControllerPlayerIndex = INDEX_NONE);
	/** Applies the one non-stacking CURSE status to an active top Unit. */
	bool ApplyCurseToCard(
		const FGuid& TargetCardInstanceId,
		const FGuid& SourceCardInstanceId = FGuid());
	/** Grants a Unit a Deathwatch stat increase for the rest of its current field stay. */
	bool GrantDeathwatchStatBoost(
		const FGuid& TargetCardInstanceId,
		int32 AttackAmount,
		int32 DefenseAmount);
	/** Records one committed Unit destruction and consumes CURSE from its pre-move snapshot. */
	void HandleCommittedUnitDestruction(
		const FTCGCardInstance& DestroyedUnitSnapshot,
		ETCGCardMoveReason MoveReason);
	/** Applies every inherited damage-response passive before lethal movement. */
	int32 ApplyDamageResponsePassives(
		const FGuid& DamagedCardInstanceId,
		const FGuid& DamagingCardInstanceId);
	/** True when an active Unit inherits the requested continuously inspected marker. */
	bool DoesUnitHaveInheritedEffectStep(
		const FGuid& TopCardInstanceId,
		ETCGEffectStepType StepType) const;
	/** Resolves Galecall's fixed replacement for a controller-authored Burn status. */
	int32 ResolveBurnDamagePerTickForController(
		int32 ControllerPlayerIndex,
		int32 AuthoredDamagePerTick) const;
	/** Resolves Tideglass Courier's field-wide Burning Unit destruction. */
	bool DestroyAllBurningUnits(const FTCGEffectChainEntry& ChainEntry);
	bool DealEffectDamageToCard(
		const FTCGEffectChainEntry& ChainEntry,
		const FGuid& TargetCardInstanceId,
		int32 DamageAmount);
	bool HealCardDefense(const FGuid& TargetCardInstanceId, int32 HealAmount);
	bool GrantBurnAdjacentAlliesOnDeath(
		const FGuid& TargetCardInstanceId,
		int32 DurationTurns);
	void MarkCardDestroyedByBattle(const FGuid& CardInstanceId);
	bool WasCardDestroyedByBattleThisRound(const FGuid& CardInstanceId) const;
	ETCGCardElement GetDeckElementForPlayer(int32 PlayerIndex) const;

	// Pending choice: discard
	bool BeginPendingDiscardChoice(
		int32 PlayerIndex,
		int32 Count,
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectTargetFilter& RequiredCardFilter = FTCGEffectTargetFilter(),
		int32 RequiredFilteredSelectionCount = 0,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingDiscardChoice(int32 PlayerIndex, const TArray<FGuid>& ChosenCardInstanceIds);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingDiscardChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingDiscardChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingDiscardChoice();

	// Pending choice: graveyard to deck
	bool BeginPendingGraveyardToDeckChoice(
		int32 PlayerIndex,
		int32 Count,
		const FTCGEffectTargetFilter& TargetFilter,
		ETCGDeckPlacementDestination Destination,
		const FTCGEffectChainEntry& ChainEntry,
		bool bAllowPartialSelection = false);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingGraveyardToDeckChoice(int32 PlayerIndex, const TArray<FGuid>& ChosenCardInstanceIds);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingGraveyardToDeckChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingGraveyardToDeckChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingGraveyardToDeckChoice();

	// Pending choice: hand to top deck
	bool BeginPendingHandToTopDeckChoice(
		int32 PlayerIndex,
		int32 Count,
		const FTCGEffectChainEntry& ChainEntry,
		const FTCGEffectTargetFilter& TargetFilter);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingHandToTopDeckChoice(int32 PlayerIndex, const TArray<FGuid>& ChosenCardInstanceIds);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingHandToTopDeckChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingHandToTopDeckChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingHandToTopDeckChoice();

	// Pending choice: play to empty zone
	bool BeginPendingPlayToEmptyZoneChoice(
		int32 PlayerIndex,
		const FTCGEffectChainEntry& ChainEntry,
		bool bAllowOccupiedZones = false,
		const FGuid& CardToPlayInstanceId = FGuid(),
		bool bCanAddToHandInstead = false,
		bool bPayAetherCost = false,
		bool bTransferControlToPlayer = false);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingPlayToEmptyZoneChoice(int32 PlayerIndex, FName ChosenZoneId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingPlayToEmptyZoneChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingPlayToEmptyZoneChoiceOptions(TArray<FName>& OutZoneIds) const;

	void ClearPendingPlayToEmptyZoneChoice();

	// Pending choice: attach source to unit
	bool BeginPendingAttachSourceToWaterUnitChoice(int32 PlayerIndex, const FTCGEffectChainEntry& ChainEntry);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingAttachSourceToWaterUnitChoice(int32 PlayerIndex, const FGuid& ChosenTargetCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingAttachSourceToWaterUnitChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingAttachSourceToWaterUnitChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingAttachSourceToWaterUnitChoice();

	// Pending choice: reveal deck
	bool BeginPendingRevealDeckChoice(
		int32 PlayerIndex,
		int32 Count,
		const FTCGEffectTargetFilter& TargetFilter,
		const FTCGEffectChainEntry& ChainEntry,
		bool bPlayChosenCardAndBottomRest = false,
		ETCGCardLocation UnchosenCardDestination = ETCGCardLocation::Deck,
		bool bAddChosenCardToHandAndBottomRest = false,
		bool bBottomAllWhenNoEligibleCard = false);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingRevealDeckChoice(int32 PlayerIndex, const FGuid& ChosenCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingRevealDeckChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingRevealDeckChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingRevealDeckChoiceRevealedCards(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingRevealDeckChoice();

	// Pending choice: play graveyard card to empty zone
	bool BeginPendingPlayGraveyardCardToEmptyZoneChoice(
		int32 PlayerIndex,
		const FTCGEffectTargetFilter& TargetFilter,
		const FTCGEffectChainEntry& ChainEntry,
		bool bCanCancel = false,
		bool bAllowOccupiedZones = false,
		bool bPayAetherCost = false);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingPlayGraveyardCardToEmptyZoneChoice(
		int32 PlayerIndex,
		const FGuid& ChosenCardInstanceId,
		FName ChosenZoneId);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool CancelPendingPlayGraveyardCardToEmptyZoneChoice(int32 PlayerIndex);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingPlayGraveyardCardToEmptyZoneChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingPlayGraveyardCardToEmptyZoneCardOptions(TArray<FGuid>& OutCardInstanceIds) const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingPlayGraveyardCardToEmptyZoneZoneOptions(TArray<FName>& OutZoneIds) const;

	void ClearPendingPlayGraveyardCardToEmptyZoneChoice();

	// Pending choice: graveyard cards to hand and top deck
	bool BeginPendingGraveyardCardsToHandAndTopDeckChoice(
		int32 PlayerIndex,
		const FTCGEffectTargetFilter& TargetFilter,
		const FTCGEffectChainEntry& ChainEntry);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingGraveyardCardsToHandAndTopDeckChoice(
		int32 PlayerIndex,
		const FGuid& ChosenToHandCardInstanceId,
		const FGuid& ChosenToDeckCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingGraveyardCardsToHandAndTopDeckChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingGraveyardCardsToHandAndTopDeckOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingGraveyardCardsToHandAndTopDeckChoice();

	// Pending choice: remove material
	bool BeginPendingRemoveMaterialChoice(
		int32 PlayerIndex,
		const FGuid& TargetCardInstanceId,
		const FTCGEffectChainEntry& ChainEntry,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingRemoveMaterialChoice(int32 PlayerIndex, const FGuid& ChosenMaterialCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingRemoveMaterialChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingRemoveMaterialChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingRemoveMaterialChoice();

	// Pending choice: swap opponent unit zones
	bool BeginPendingSwapOpponentUnitZonesChoice(int32 PlayerIndex, const FTCGEffectChainEntry& ChainEntry);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitPendingSwapOpponentUnitZonesChoice(
		int32 PlayerIndex,
		const FGuid& FirstTargetCardInstanceId,
		const FGuid& SecondTargetCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingSwapOpponentUnitZonesChoice() const;

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingSwapOpponentUnitZonesChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const;

	void ClearPendingSwapOpponentUnitZonesChoice();

	/** Opens the mandatory selection generated by a nonlethal Ward break. */
	bool BeginExtraDeckToHandChoice(int32 PlayerIndex);

	UFUNCTION(BlueprintCallable, Category = "TCG|Choice")
	bool SubmitExtraDeckToHandChoice(int32 PlayerIndex, const FGuid& ChosenCardInstanceId);

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	bool HasPendingExtraDeckToHandChoice() const
	{
		return PendingExtraDeckToHandChoice.bIsPending;
	}

	UFUNCTION(BlueprintPure, Category = "TCG|Choice")
	void GetPendingExtraDeckToHandChoiceOptions(TArray<FGuid>& OutCardInstanceIds) const
	{
		OutCardInstanceIds = PendingExtraDeckToHandChoice.EligibleCardInstanceIds;
	}

	void ClearPendingExtraDeckToHandChoice();

	// Card movement and effect helpers
	bool MoveCardToLocation(
		const FGuid& CardInstanceId,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified);
	bool MoveCardsToLocationSimultaneously(
		const TArray<FGuid>& OrderedCardInstanceIds,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified);
	bool MoveCardToBottomOfDeck(
		const FGuid& CardInstanceId,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);
	bool MoveCardToTopOfDeck(const FGuid& CardInstanceId);
	bool MoveStackToLocation(
		const FGuid& StackId,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified);
	bool MoveStacksToLocationSimultaneously(
		const TArray<FGuid>& OrderedStackIds,
		ETCGCardLocation NewLocation,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified,
		TArray<FTCGEffectChainEntry>* OutDeferredTriggerChain = nullptr,
		bool bSkipLethalDefensePresentation = false);
	bool MoveBottomOverlayToGraveyard(
		const FGuid& TargetCardInstanceId,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);
	bool PlaySourceCardToFirstEmptyZone(const FGuid& SourceCardInstanceId);
	bool PlaySourceCardToEmptyZone(const FGuid& SourceCardInstanceId, FName ZoneId);
	void QueueYourUnitPlayedResponses(const FGuid& PlayedCardInstanceId);
	void QueueOpponentUnitPlayedResponses(const FGuid& PlayedCardInstanceId);
	bool PlayGraveyardCardToEmptyZone(const FGuid& CardInstanceId, FName ZoneId);
	bool MoveGraveyardCardsToHandAndTopDeck(const FGuid& ToHandCardInstanceId, const FGuid& ToDeckCardInstanceId);
	bool RemoveMaterialFromUnit(
		const FGuid& TargetCardInstanceId,
		const FGuid& MaterialCardInstanceId,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);
	bool ReturnUnitStackToBottomDeckMaterialsToGraveyard(const FGuid& TargetTopCardInstanceId);
	bool ResolveAttackMillTwoWaterBounceBattlingUnit(
		const FGuid& SourceCardInstanceId,
		const FGuid& BattleTargetCardInstanceId);
	bool AttachSourceCardUnderWaterUnit(const FGuid& SourceCardInstanceId, const FGuid& TargetCardInstanceId);
	bool AttachGraveyardCardToSourceMaterial(
		int32 PlayerIndex,
		const FGuid& SourceCardInstanceId,
		const FTCGEffectTargetFilter& TargetFilter);
	int32 SendTopDeckCardsToGraveyard(
		int32 PlayerIndex,
		int32 Count,
		TArray<FGuid>* OutSentCardInstanceIds = nullptr);
	bool SendTopDeckCardsToGraveyardForBothPlayers(
		int32 Count,
		TArray<FGuid>* OutPlayer0SentCardInstanceIds = nullptr,
		TArray<FGuid>* OutPlayer1SentCardInstanceIds = nullptr);
	bool SendTopDeckCardToGraveyard(int32 PlayerIndex);
	bool RevealTopDeckCardsAddElementToHand(
		int32 PlayerIndex,
		int32 Count,
		const FTCGEffectTargetFilter& TargetFilter);
	bool MoveFirstGraveyardCardToBottomDeck(int32 PlayerIndex);
	bool MoveFirstHandCardToTopDeck(int32 PlayerIndex);
	bool GrantTemporaryAttackToUnits(int32 PlayerIndex, const FTCGEffectTargetFilter& TargetFilter, int32 Amount);
	bool GrantBattlePhaseAttackToUnit(const FGuid& TargetCardInstanceId, int32 Amount);
	bool GrantBattlePhaseAttackToUnits(int32 PlayerIndex, const FTCGEffectTargetFilter& TargetFilter, int32 Amount);
	void RecordFieldCardSentToGraveyard(int32 OwnerPlayerIndex);
	int32 GetFieldCardsSentToGraveyardThisRound(int32 PlayerIndex) const;
	int32 GetFieldCardsSentToGraveyardDuringBattle(int32 PlayerIndex) const;
	bool CanCardAttackAdditionalTimeThisBattle(const FGuid& CardInstanceId) const;
	void ClearExpiredTemporaryAttackBoosts();
	void ClearBattlePhaseTemporaryAttackBoosts();
	bool DoesPlayerHaveAnyCardOnBoard(int32 PlayerIndex) const;
	int32 GetCardsUnderneathCount(const FGuid& CardInstanceId) const;
	int32 GetFinalAttack(const FGuid& CardInstanceId) const;
	int32 GetCurrentDefense(const FGuid& CardInstanceId) const;
	int32 CountCardsInLocationByElement(int32 PlayerIndex, ETCGCardLocation Location, ETCGCardElement Element) const;
	int32 CountCardsOnFieldByElementAllPlayers(ETCGCardElement Element) const;
	bool FindStackIdInZone(FName ZoneId, FGuid& OutStackId) const;
	bool SwapTwoUnitStackZones(const FGuid& FirstTopCardInstanceId, const FGuid& SecondTopCardInstanceId);
	void GetCardsInStack(const FGuid& StackId, TArray<FTCGCardInstance>& OutCards) const;
	void GetCardsInZone(FName ZoneId, TArray<FTCGCardInstance>& OutCards) const;

	// Battle and card containers
	bool ResolveBattleBetweenZones(FName AttackerZoneId, FName DefenderZoneId);
	bool ResolveBattlePhase();
	bool TryResolveWouldBeDestroyedByBattle(
		const FGuid& CardInstanceId,
		const FGuid& DestroyerCardInstanceId);
	/** Legacy-named compatibility query; defeat is now based on depleted Ward, not an empty field. */
	ETCGMatchResult CheckLoseConditionAfterBattle() const;
	void GetCardsInLocation(int32 PlayerIndex, ETCGCardLocation Location, TArray<FTCGCardInstance>& OutCards) const;
	void GetCardsInHand(int32 PlayerIndex, TArray<FTCGCardInstance>& OutCards) const;
	void GetCardsInDeck(int32 PlayerIndex, TArray<FTCGCardInstance>& OutCards) const;
	int32 GetNextLocationIndex(int32 PlayerIndex, ETCGCardLocation Location) const;
	bool DrawCard(int32 PlayerIndex, ETCGDrawPresentationReason PresentationReason = ETCGDrawPresentationReason::Effect);
	int32 DrawCards(int32 PlayerIndex, int32 Count, ETCGDrawPresentationReason PresentationReason = ETCGDrawPresentationReason::Effect);
	int32 DiscardCardsFromHand(
		int32 PlayerIndex,
		int32 Count,
		ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect);
	bool PlayFirstCardFromHandToZone(int32 PlayerIndex, FName ZoneId);

	// Debug scenarios
	void CreateDebugTestCards();
	bool SetupDebugMatch();
	void RunDebugTurnFlow();
	void RunDebugTidesCallingScenario();
	void RunDebugDreampoolMirechantScenario();
	void RunDebugDraw2Return1Scenario();
	void RunDebugAttackMillAttachScenario();
	void RunDebugWaterGraveyardBoostScenario();

	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugGraveyardPlayChoiceScenario();

	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugDestroyedRecoveryScenario();

	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugMaterialRebirthScenario();

	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugGraveyardRecycleBothDrawScenario();

	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugSwapOpponentUnitZonesScenario();
	
	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugMaterialLossSaveReplacementScenario();
	
	UFUNCTION(BlueprintCallable, Category = "TCG|Debug")
	void RunDebugAttackDetachStealMaterialScenario();

	/** Shared legality check used by effect preflight, choice presentation, and submit-time revalidation. */
	bool IsCardEligibleForEffectTarget(
		const FTCGCardInstance& Card,
		const FTCGEffectTargetFilter& TargetFilter,
		int32 ControllerPlayerIndex,
		const FGuid& SourceCardInstanceId) const;

private:
	void HandleTestAIDecisionTimer();
	bool TrySubmitTestAIMulligan();
	bool TryResolveTestAIPendingChoice();
	bool TryMakeTestAIBattleSelection();
	bool TryActivateTestAIMainPhaseEffect();
	bool TryMakeTestAIPlacement();
	bool TryEndTestAIActionTurn();
	void RefreshClientsAfterTestAIAction() const;

	void SuspendEffectResolution(
		const FTCGEffectChainEntry& WorkingEntry,
		int32 NextStepIndex,
		bool bPreviousStepSucceeded,
		bool bActivationPreparation = false);
	void ResumeSuspendedEffectResolution(bool bChoiceSucceeded);
	bool SubmitPendingEffectTargetChoicesInternal(
		int32 PlayerIndex,
		const TArray<FGuid>& ChosenCardInstanceIds,
		bool bRequireCompleteDeclaration);
	bool ContinueModularEffectChainEntry(
		FTCGEffectChainEntry& WorkingEntry,
		int32 StartStepIndex,
		bool bPreviousMeaningfulStepSucceeded,
		bool bActivationPreparation = false,
		bool* bOutSequenceSucceeded = nullptr);
	bool ContinueEffectChainActivation(
		TArray<FTCGEffectChainEntry> WorkingChain,
		int32 StartEntryIndex,
		int32 ChainPresentationSerial);
	bool ResolveEffectChainEntriesWithPresentation(
		const TArray<FTCGEffectChainEntry>& Chain,
		int32 ChainPresentationSerial);
	bool ResolveEffectChainWithPresentationSerial(
		const TArray<FTCGEffectChainEntry>& Chain,
		int32 ChainPresentationSerial);
	/** Resolves one closed post-resolution trigger window assembled from every deferred event batch. */
	bool ResolveNextDeferredEffectWindow();
	bool TryBeginOptionalEffectOrdering(
		const TArray<FTCGEffectChainEntry>& Chain,
		int32 ExistingPresentationSerial = INDEX_NONE);
	/** Advances an APNAP ordering window from the turn player to the non-turn player. */
	bool AdvancePendingOptionalEffectOrderingPlayer();
	/** Activates one chosen simultaneous trigger, including targets and costs, before the next link is offered. */
	bool BeginPendingEffectOrderingActivation(int32 CandidateIndex);
	/** Commits or cancels the link whose activation preparation just completed. */
	void CompletePendingEffectOrderingActivation(
		FTCGEffectChainEntry PreparedEntry,
		bool bActivationSucceeded);
	/** Rechecks every trigger that has not yet activated after an earlier link paid its costs. */
	void RevalidatePendingEffectOrderingCandidates();
	/** Presents the next legal link choice, advances APNAP groups, or closes the built chain. */
	void ContinuePendingEffectOrderingAfterActivation();
	void RefreshPendingOptionalEffectOrderingSnapshot();
	void FinishPendingOptionalEffectOrdering();
	void PushPendingChoicePresentationToClients() const;
	void PresentPreparedChainLinksOnSerial(
		TArray<FTCGEffectChainEntry>& ChainLinks,
		int32 PresentationSerial);
	int32 BuildOpponentEffectActivatedResponseChain(
		const FTCGEffectChainEntry& ActivatedEntry,
		TArray<FTCGEffectChainEntry>& OutChain);
	int32 BuildGlobalEventChain(
		ETCGEffectTrigger Trigger,
		const FGuid& EventCardInstanceId,
		TArray<FTCGEffectChainEntry>& OutChain,
		const TSet<FGuid>* ExcludedWitnessSourceIds = nullptr);

	/** Moves one top-deck card without emitting a presentation event. */
	bool DrawCardInternal(int32 PlayerIndex, FGuid& OutDrawnCardInstanceId);
	void NotifyDrawPresentation(
		int32 DrawingPlayerIndex,
		const TArray<FGuid>& DrawnCardInstanceIds,
		ETCGDrawPresentationReason PresentationReason);
	void BeginOpeningMulligan();
	void TryCompleteOpeningMulligan();
	void BeginOpeningDuelPresentation();
	void CompleteLiveRoundDrawPhase();
	void CompletePlacementTurnDraw();
	bool PrepareLivePlacementStep();
	void SchedulePlacementAdvanceAfterSlam();
	void CompletePlacementAdvanceAfterSlam();
	/** Continues a committed non-final End Turn after its status presentation barrier. */
	bool ContinuePendingNonFinalEndTurn();
	void ResumePendingNonFinalEndTurnAfterPresentation();
	void ClearPendingNonFinalEndTurnContinuation();
	/** Commits the shared placement-step bookkeeping after all End Turn work is settled. */
	bool FinalizePlacementStepAdvance(int32 EndingPlayerIndex);
	bool ResolveLiveBattleAndAdvanceRound();
	void CaptureBattleParticipants();
	void BuildEligibleBattleAttackers(int32 PlayerIndex, TArray<FGuid>& OutCardInstanceIds) const;
	bool PrepareCurrentBattleSelection();
	bool BeginSelectedLiveBattleDeclaration(const FGuid& DefenderCardInstanceId);
	void RefreshBattleSelectionClients() const;
	void BeginNextLiveRoundAfterEndPhase();
	void AdvanceLiveBattleSequence();
	void ResolveCurrentLiveBattleDeclaration();
	void RefreshPendingLiveBattleResultCue(bool bResolved);
	void CompleteCurrentLiveBattleDeclarationPresentation();
	void FinishLiveBattleSequence();
	/**
	 * Completes the one deferred Ward assessment owned by the final action turn of
	 * a round. The assessment is deliberately gated behind a completely idle
	 * effect resolver and its registered presentation deadline so End Phase effects,
	 * every response they create, and the resulting Graveyard travel can finish
	 * before board occupancy is inspected and Ward is announced.
	 */
	bool ResolvePendingEndPhaseWardAssessment();
	void CompleteEndPhaseTransition();
	void ResumeLiveFlowAfterEffectChoice();
	void FinalizeActiveBattleDestructionReplacementAttempt();
	void NotifyBattlePresentationStarted(const FTCGBattlePresentationEvent& Event) const;
	void NotifyBattleResolutionStep(const FText& ResultCue) const;
	void NotifyBattlePresentationFinished() const;
	void NotifyMatchActionPresentation(
		const FText& Heading,
		const FText& Detail,
		float DurationSeconds,
		bool bGold,
		bool bReplaceQueue = false);
	/** Starts the Ward banner and damaged player-half pulse as one post-movement beat. */
	void NotifyWardBreakPresentation(
		int32 DamagedPlayerIndex,
		const FText& Heading,
		const FText& Detail,
		bool bReplaceQueue = false);
	bool IsWardBreakPresentationAwaitingClientStart();
	/** Opens the deferred Extra Deck reward only after the Ward cue has completed. */
	bool BeginPendingWardBreakRewardAfterPresentation();
	int32 BeginEffectChainPresentation();
	void NotifyEffectActivationPresentation(const FTCGEffectChainEntry& ChainEntry, int32 ChainSerial);
	bool NotifyTargetSelectionPresentation(
		int32 ActingPlayerIndex,
		const FTCGEffectChainEntry& EffectContext,
		const TMap<int32, TArray<FGuid>>& TargetCardInstanceIdsByDeclaration);
	/** Resumes the suspended effect only after every client target cue has elapsed. */
	void CompleteEffectTargetConfirmationPresentation();
	void NotifyEffectChainLinkPresentationFinished(int32 ChainSerial, int32 ChainIndex) const;
	void NotifyEffectChainPresentationFinished(int32 ChainSerial) const;
	float GetRemainingEffectPresentationHoldSeconds() const;
	void RegisterEffectPresentationHold(float DurationSeconds);
	/** Extends the authority barrier for a presentation that runs in parallel with the queued cue. */
	void RegisterConcurrentEffectPresentationHold(float DurationSeconds);
	bool HasAnyLegalPlacementForPlayer(int32 PlayerIndex) const;
	/** Replicated while the current player has access to attack interaction during their action turn. */
	UPROPERTY(ReplicatedUsing = OnRep_MatchHUDState)
	bool bLiveBattleSequenceActive = false;
	bool bPlacementAdvancePausedForChoice = false;
	/** End Turn was committed and is waiting for a status/effect choice to resolve. */
	bool bEndTurnPendingAfterChoice = false;
	/**
	 * A non-final End Turn whose statuses are already processed. Keeping this
	 * continuation separate prevents a presentation wait or Ward reward choice from
	 * ticking statuses a second time when live flow resumes.
	 */
	bool bNonFinalEndTurnContinuationPending = false;
	bool bPendingNonFinalWardAssessmentComplete = false;
	int32 PendingNonFinalEndTurnPlayerIndex = INDEX_NONE;
	/**
	 * Per-ending-player round guard for Ward assessment. The final action turn is
	 * assessed after ActionTurnSerial has already advanced, so the action-turn
	 * serial cannot safely identify the End Turn that owns a deferred assessment.
	 */
	int32 Player0LastWardAssessmentRound = INDEX_NONE;
	int32 Player1LastWardAssessmentRound = INDEX_NONE;
	/**
	 * Final action-turn owner awaiting its empty-board Ward assessment. INDEX_NONE
	 * means there is no assessment waiting behind End Phase resolution.
	 */
	int32 PendingEndPhaseWardEndingPlayerIndex = INDEX_NONE;
	/** Server-side draw gate; CurrentTurnPlayer remains invalid on clients until this clears. */
	bool bPlacementTurnDrawPending = false;
	/** Prevents a round-one flow re-entry from dealing a second opening hand. */
	bool bOpeningHandDealt = false;
	/** Opening cards were dealt and their flight hold must transition into mulligan, not placement. */
	bool bOpeningMulliganQueued = false;
	/** Authority-only private choices; controller presentation is filtered through the public getter. */
	TArray<FTCGPendingMulliganChoice> PendingMulliganChoices;
	int32 LastPlacementTurnDrawStepIndex = INDEX_NONE;
	bool bBattleDeclarationPausedBeforeComparison = false;
	/** Authority-only identities retained while an attack effect/replacement choice is suspended. */
	FGuid ActiveBattleAttackerCardInstanceId;
	FGuid ActiveBattleDefenderCardInstanceId;
	bool bRetaliationPreventedForActiveBattleDeclaration = false;
	bool bActiveBattleDeclarationNegated = false;
	bool bActiveBattleDamageLocked = false;
	int32 LockedActiveBattleAttackerDamage = 0;
	int32 LockedActiveBattleDefenderRetaliationDamage = 0;
	int32 LockedActiveBattleAttackerDefenseBeforeDamage = 0;
	int32 LockedActiveBattleDefenderDefenseBeforeDamage = 0;
	bool bBattleDeclarationResultPendingAfterChoice = false;
	bool bPendingLiveBattleResolved = false;
	FTCGBattlePresentationEvent PendingLiveBattleEvent;
	FText PendingLiveBattleResultCue;
	FTimerHandle LiveBattleSequenceTimerHandle;
	FTimerHandle RoundEndTransitionTimerHandle;
	FTimerHandle PlacementAdvanceTimerHandle;
	FTimerHandle NonFinalEndTurnPresentationTimerHandle;
	FTimerHandle RoundDrawTransitionTimerHandle;
	FTimerHandle EffectTargetConfirmationTimerHandle;
	FTimerHandle TestAIDecisionTimerHandle;
	bool bEffectTargetConfirmationPending = false;
	bool bTestAIOpponentEnabled = false;
	bool bTestAIDecisionInProgress = false;
	int32 TestAIOpponentPlayerIndex = INDEX_NONE;
	TMap<FGuid, int32> TestAIManualActivationAttemptTurnByCard;
	int32 NextDrawPresentationSerial = 1;
	int32 NextCardPresentationSequenceSerial = 1;
	int32 NextEffectChainPresentationSerial = 1;
	int32 NextWardBreakPresentationSerial = 1;
	int32 ActiveWardBreakPresentationSerial = INDEX_NONE;
	float ActiveWardBreakPresentationDurationSeconds = 0.0f;
	TSet<TWeakObjectPtr<ATCG_PlayerController>> WardBreakControllersPendingStart;
	int32 PendingWardBreakRewardPlayerIndex = INDEX_NONE;
	/** Transient pre-hit values consumed by the next Board -> Grave lethal cue. */
	TMap<FGuid, int32> StagedLethalDefensePresentationPreviousValues;
#if WITH_DEV_AUTOMATION_TESTS
	TArray<FTCGCardPresentationEvent> DebugCardPresentationEvents;
#endif
	double EffectPresentationHoldUntilSeconds = 0.0;
	TArray<FGuid> Player0BattleParticipantCardInstanceIds;
	TArray<FGuid> Player1BattleParticipantCardInstanceIds;
	TSet<FGuid> CardsThatAttackedThisBattle;
	TSet<FGuid> CardsThatUsedAdditionalAttackThisBattle;
	int32 FieldCardsSentToGraveyardThisRound[2] = {0, 0};
	int32 FieldCardsSentToGraveyardDuringBattle[2] = {0, 0};
	/** Action-turn serial of the most recent actual Unit destruction. */
	int32 LastUnitDestroyedActionTurnSerial = INDEX_NONE;
	/** Guards the controller-turn-end trigger window against choice/timer re-entry. */
	int32 LastResolvedControllerTurnEndActionTurnSerial = INDEX_NONE;

	/** Activations negated by a response chain and waiting to be skipped on resolution. */
	TSet<FGuid> NegatedEffectActivationIds;

	TSet<FGuid> CardsDestroyedByBattleThisRound;
	TMap<FString, int32> ManualEffectLastActivatedTurn;
	TSet<FGuid> BattleReplacementAttemptedCards;
	TMap<FGuid, bool> BattleReplacementResults;
	FGuid ActiveBattleReplacementCardInstanceId;
	bool bActiveBattleReplacementAttempt = false;
	bool bActiveBattleReplacementPrevented = false;

	bool bHasSuspendedEffectResolution = false;
	/** True when the shared choice UI is declaring a target or paying a cost. */
	bool bSuspendedForActivationPreparation = false;
	bool bSuspendedForOptionalEffectOrdering = false;
	/** Activation target/cost input for a link selected from the simultaneous ordering window. */
	bool bSuspendedForEffectOrderingActivation = false;
	/** True while the current simultaneous-trigger chooser is ordering mandatory links. */
	bool bOrderingAllOnPlayEffects = false;
	/** Persists across later optional phases so presentation resumes correctly after mandatory ordering. */
	bool bEffectOrderingHadRequiredPhase = false;
	int32 OptionalEffectOrderingPlayerIndex = INDEX_NONE;
	TArray<FTCGEffectChainEntry> OptionalEffectOrderingMandatoryEntries;
	TArray<FTCGEffectChainEntry> OptionalEffectOrderingCandidateEntries;
	TArray<FTCGEffectChainEntry> OptionalEffectOrderingAcceptedEntries;
	TArray<FGuid> OptionalEffectOrderingOptionIds;
	/** Remaining APNAP ordering phases: mandatory groups first, then optional groups. */
	TArray<TArray<FTCGEffectChainEntry>> EffectOrderingQueuedCandidateGroups;
	TArray<int32> EffectOrderingQueuedPlayerIndices;
	TArray<bool> EffectOrderingQueuedRequiredFlags;
	/** Legacy deferred fields retained for serialized/debug compatibility. */
	int32 OptionalEffectOrderingDeferredPlayerIndex = INDEX_NONE;
	TArray<FTCGEffectChainEntry> OptionalEffectOrderingDeferredCandidateEntries;
	/** Already-accepted non-turn optionals that still belong after every turn-player optional. */
	TArray<FTCGEffectChainEntry> OptionalEffectOrderingDeferredAcceptedEntries;
	int32 OptionalEffectOrderingPresentationSerial = INDEX_NONE;
	/**
	 * True when the ordering chooser belongs to simultaneous trigger links created
	 * while a parent activation cost was being paid. Those links must be inserted
	 * into the still-building parent chain rather than resolved as a standalone chain.
	 */
	bool bOptionalEffectOrderingResumesActivationChain = false;
	/** Parent chain snapshot retained while a nested cost-trigger batch is ordered. */
	TArray<FTCGEffectChainEntry> OptionalEffectOrderingActivationChainEntries;
	/** Later cost-trigger batches awaiting their own ordering/finalization pass. */
	TArray<TArray<FTCGEffectChainEntry>> OptionalEffectOrderingRemainingActivationTriggeredChains;
	/** The parent chain's presentation serial; nested links share it and never open a duplicate serial. */
	int32 OptionalEffectOrderingActivationPresentationSerial = INDEX_NONE;
	FTCGEffectChainEntry SuspendedEffectChainEntry;
	int32 SuspendedEffectNextStepIndex = INDEX_NONE;
	bool bSuspendedPreviousStepSucceeded = false;
	TArray<FTCGEffectChainEntry> SuspendedActivationChainEntries;
	int32 SuspendedActivationChainEntryIndex = INDEX_NONE;
	bool bSuspendedSkipEntryOnDecline = false;
	bool bSuspendedNeedsActivationPresentation = false;
	TArray<FTCGEffectChainEntry> SuspendedRemainingEffectChainEntries;
	TArray<TArray<FTCGEffectChainEntry>> DeferredEffectChains;
	int32 SuspendedEffectPresentationSerial = INDEX_NONE;
	TArray<int32> DeferredParentEffectPresentationSerials;
	int32 EffectChainResolutionDepth = 0;
	/** Shared identity while one simultaneous destruction is still being collected. */
	FGuid ActiveSimultaneousDestructionTriggerEventId;
	/** Cards leaving in that event cannot become or remain witnesses for a sibling. */
	TSet<FGuid> ActiveDestructionEventExcludedWitnessIds;
	int32 SimultaneousDestructionTriggerEventDepth = 0;
	FName ResolvingEffectIdForMovementEvent = NAME_None;
	/** Entry-local movement guards exposed only while that link executes a step. */
	TSet<FString> ResolvingMovementRecursionGuardKeys;
};
