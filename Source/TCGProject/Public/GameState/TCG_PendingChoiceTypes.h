#pragma once

#include "CoreMinimal.h"
#include "Cards/TCG_CardTypes.h"

#include "TCG_PendingChoiceTypes.generated.h"

/**
 * Private opening-hand redraw choice for one player.
 *
 * This structure intentionally is not replicated. The authoritative GameState
 * exposes a viewer-scoped getter so a controller can send only its owner's hand
 * identities while the public mulligan progress remains count/status only.
 */
USTRUCT(BlueprintType)
struct FTCGPendingMulliganChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	/** Exact opening-hand snapshot that this player may return. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	/** Authority-only locked selection, applied only after both players submit. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> SelectedCardInstanceIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		EligibleCardInstanceIds.Reset();
		SelectedCardInstanceIds.Reset();
	}
};

/** Generic yes/no window for authored effects whose rules text says "may" or "can". */
USTRUCT(BlueprintType)
struct FTCGPendingOptionalEffectChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bCanDecline = true;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FName EffectId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGEffectTrigger Trigger = ETCGEffectTrigger::None;

	/** True while the player is assigning positions in a simultaneous chain. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bOrderingMultipleEffects = false;

	/**
	 * True when every listed link must be ordered before the chain can resolve.
	 * Used by Resonate On Play stacks; optional links are ordered here but keep
	 * their authored activate/decline prompt for resolution.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bOrderingRequiredEffects = false;

	/** Mandatory links already fixed at the beginning of this chain. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 MandatoryChainLinkCount = 0;

	/** Links accepted/ordered so far, in the order chosen by the player. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 AcceptedOptionalEffectCount = 0;

	/** Opaque server-authored option ids, parallel with source/effect/trigger arrays below. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleOptionIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleSourceCardInstanceIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FName> EligibleEffectIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<ETCGEffectTrigger> EligibleTriggers;

	void Reset()
	{
		bIsPending = false;
		bCanDecline = true;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		EffectId = NAME_None;
		Trigger = ETCGEffectTrigger::None;
		bOrderingMultipleEffects = false;
		bOrderingRequiredEffects = false;
		MandatoryChainLinkCount = 0;
		AcceptedOptionalEffectCount = 0;
		EligibleOptionIds.Reset();
		EligibleSourceCardInstanceIds.Reset();
		EligibleEffectIds.Reset();
		EligibleTriggers.Reset();
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingEffectTargetChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bCanCancel = true;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	/** Number of cards that must be chosen together for this declaration. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredCount = 1;

	/** Targets already locked by earlier declarations in the same effect. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> PreviouslySelectedCardInstanceIds;

	/** Snapshot of the authored legality filter, rechecked when the player submits. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter TargetFilter;

	/** Dynamic material-count constraint used by a second matching-material target. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredSameMaterialCount = INDEX_NONE;

	void Reset()
	{
		bIsPending = false;
		bCanCancel = true;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		EligibleCardInstanceIds.Reset();
		RequiredCount = 1;
		PreviouslySelectedCardInstanceIds.Reset();
		TargetFilter = FTCGEffectTargetFilter();
		RequiredSameMaterialCount = INDEX_NONE;
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingDiscardChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	/** At least this many chosen cards must satisfy RequiredCardFilter. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredFilteredSelectionCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter RequiredCardFilter;

	/**
	 * Why the chosen cards move. Activation costs remain separately classified
	 * for payment/rollback rules, while ordinary "when a card is discarded"
	 * watchers still observe a successful Hand-to-Graveyard payment.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		RequiredCount = 0;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		EligibleCardInstanceIds.Reset();
		RequiredFilteredSelectionCount = 0;
		RequiredCardFilter = FTCGEffectTargetFilter();
		MoveReason = ETCGCardMoveReason::CardEffect;
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingGraveyardToDeckChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredCount = 0;

	/** Minimum accepted selection count. RequiredCount remains the maximum. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 MinimumCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bAllowPartialSelection = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	/** Exact authored card contract, normalized to Graveyard. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter TargetFilter;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGDeckPlacementDestination Destination = ETCGDeckPlacementDestination::Bottom;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		RequiredCount = 0;
		MinimumCount = 0;
		bAllowPartialSelection = false;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		EligibleCardInstanceIds.Reset();
		TargetFilter = FTCGEffectTargetFilter();
		Destination = ETCGDeckPlacementDestination::Bottom;
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingHandToTopDeckChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	/** Exact authored card contract, normalized to the choosing player's hand. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter TargetFilter;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		RequiredCount = 0;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		TargetFilter = FTCGEffectTargetFilter();
		EligibleCardInstanceIds.Reset();
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingPlayToEmptyZoneChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	/** Card actually being played. Defaults to SourceCardInstanceId for legacy steps. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid CardToPlayInstanceId;

	/** Exact zone the chosen card must still occupy when the delayed choice commits. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGCardLocation RequiredCardToPlayLocation = ETCGCardLocation::None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	/** Allows this exact-card destination choice to include legal overlay zones. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bAllowOccupiedZones = false;

	/** Pay the exact card's current effective Aether cost when it is committed. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bPayAetherCost = false;

	/** Temporarily gives an opponent-owned selected card to this player while it is on the field. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bTransferControlToPlayer = false;

	/**
	 * When true, this is a destination choice: the player may add the locked card
	 * to their hand instead of clicking an eligible field zone.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bCanAddToHandInstead = false;

	/** Revealed cards whose movement must happen only after CardToPlayInstanceId enters play. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> DeferredCardInstanceIds;

	/** Deck means put the deferred cards on the bottom; Graveyard means send them together. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGCardLocation DeferredCardDestination = ETCGCardLocation::Deck;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FName> EligibleZoneIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		CardToPlayInstanceId.Invalidate();
		RequiredCardToPlayLocation = ETCGCardLocation::None;
		ChainIndex = INDEX_NONE;
		bAllowOccupiedZones = false;
		bPayAetherCost = false;
		bTransferControlToPlayer = false;
		bCanAddToHandInstead = false;
		DeferredCardInstanceIds.Reset();
		DeferredCardDestination = ETCGCardLocation::Deck;
		EligibleZoneIds.Reset();
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingAttachSourceToWaterUnitChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleTargetCardInstanceIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		EligibleTargetCardInstanceIds.Reset();
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingRevealDeckChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 RequiredCount = 1;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	/** Exact authored card contract, normalized to Deck. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter TargetFilter;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> RevealedCardInstanceIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	/** Chosen card is played to a legal zone and all other revealed cards go to deck bottom. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bPlayChosenCardAndBottomRest = false;

	/** Chosen card enters the hand and every other revealed card goes to deck bottom. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bAddChosenCardToHandAndBottomRest = false;

	/** Destination for every unchosen revealed card in play-one modes. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGCardLocation UnchosenCardDestination = ETCGCardLocation::Deck;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		RequiredCount = 1;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		TargetFilter = FTCGEffectTargetFilter();
		RevealedCardInstanceIds.Reset();
		EligibleCardInstanceIds.Reset();
		bPlayChosenCardAndBottomRest = false;
		bAddChosenCardToHandAndBottomRest = false;
		UnchosenCardDestination = ETCGCardLocation::Deck;
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingPlayGraveyardCardToEmptyZoneChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	/** "May play" effects can decline this individual play without aborting later steps. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bCanCancel = false;

	/** Allows legal same-element, strictly-higher-Cost overlay destinations. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bAllowOccupiedZones = false;

	/** Pay the chosen card's current effective Aether cost when it is committed. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bPayAetherCost = false;

	/** Exact authored card contract, normalized to Graveyard. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter TargetFilter;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FName> EligibleZoneIds;

	/** Parallel exact card/zone pairs used by the two-stage graveyard picker. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligiblePairCardInstanceIds;

	/** Parallel with EligiblePairCardInstanceIds. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FName> EligiblePairZoneIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		bCanCancel = false;
		bAllowOccupiedZones = false;
		bPayAetherCost = false;
		TargetFilter = FTCGEffectTargetFilter();
		EligibleCardInstanceIds.Reset();
		EligibleZoneIds.Reset();
		EligiblePairCardInstanceIds.Reset();
		EligiblePairZoneIds.Reset();
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingGraveyardCardsToHandAndTopDeckChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	/** Exact authored card contract, normalized to Graveyard. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FTCGEffectTargetFilter TargetFilter;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		TargetFilter = FTCGEffectTargetFilter();
		EligibleCardInstanceIds.Reset();
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingRemoveMaterialChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid TargetCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleMaterialCardInstanceIds;

	/** Why the selected Essence moves to the graveyard. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	ETCGCardMoveReason MoveReason = ETCGCardMoveReason::CardEffect;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		TargetCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		EligibleMaterialCardInstanceIds.Reset();
		MoveReason = ETCGCardMoveReason::CardEffect;
	}
};

USTRUCT(BlueprintType)
struct FTCGPendingSwapOpponentUnitZonesChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleTargetCardInstanceIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		SourceCardInstanceId.Invalidate();
		ChainIndex = INDEX_NONE;
		EligibleTargetCardInstanceIds.Reset();
	}
};

/** Mandatory Ward-break reward: choose one owned Extra Deck card for the hand. */
USTRUCT(BlueprintType)
struct FTCGPendingExtraDeckToHandChoice
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	bool bIsPending = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	int32 PlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	void Reset()
	{
		bIsPending = false;
		PlayerIndex = INDEX_NONE;
		EligibleCardInstanceIds.Reset();
	}
};
