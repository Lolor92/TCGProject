#pragma once

#include "CoreMinimal.h"
#include "Cards/TCG_CardTypes.h"
#include "UObject/SoftObjectPath.h"
#include "TCG_CardPresentationTypes.generated.h"

/** The authoritative gameplay moment represented by a public card cue. */
UENUM(BlueprintType)
enum class ETCGCardPresentationKind : uint8
{
	CardPlayed UMETA(DisplayName = "Card Played"),
	EffectActivation UMETA(DisplayName = "Effect Activation"),
	/** One simultaneous board-stat beat that must finish before later movement cues. */
	StatChangeBatch UMETA(DisplayName = "Stat Change Batch"),
	CardMoved UMETA(DisplayName = "Card Moved")
};

/** Visual language for one committed authoritative card transition. */
UENUM(BlueprintType)
enum class ETCGCardTravelStyle : uint8
{
	/** Authority-only request to infer the public style from the before/after state. */
	Auto UMETA(Hidden),
	Generic UMETA(DisplayName = "Generic"),
	Play UMETA(DisplayName = "Play"),
	Discard UMETA(DisplayName = "Discard"),
	Destroyed UMETA(DisplayName = "Destroyed"),
	Mill UMETA(DisplayName = "Mill"),
	Banish UMETA(DisplayName = "Banish"),
	Return UMETA(DisplayName = "Return"),
	Recover UMETA(DisplayName = "Recover"),
	Revive UMETA(DisplayName = "Revive"),
	Attach UMETA(DisplayName = "Attach")
};

/** Color language for the public confirmation shown on an effect target. */
UENUM(BlueprintType)
enum class ETCGEffectTargetConfirmationTone : uint8
{
	Harmful UMETA(DisplayName = "Harmful"),
	Beneficial UMETA(DisplayName = "Beneficial")
};

/**
 * Owner-only identity snapshot for one drawn card.
 *
 * Draw RPCs and the replicated GameState travel on different actor channels, so
 * rebuilding an opening-hand strip from MatchCards can observe an older snapshot.
 * Sending the immutable identity needed by the presentation keeps every thumbnail
 * tied to the card that was actually drawn. Non-owning viewers receive an empty
 * array and therefore learn only the public draw count.
 */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGDrawCardPresentationSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FGuid CardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName CardDefinitionId = NAME_None;

	/**
	 * Immutable display data captured by the authority with the draw.
	 *
	 * A late client's GameState can exist before its local /Game/Data catalog has
	 * finished loading. Keeping these fields in the owner-only RPC prevents that
	 * timing window from collapsing every card onto the element fallback artwork.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FText CardName;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FSoftObjectPath CardArtPath;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardElement Element = ETCGCardElement::Fire;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Attack = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Defense = 0;

	/** Printed placement Cost captured with the draw so the owner-side flight/log is self-contained. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Cost = 0;
};

/**
 * Self-contained public snapshot for one card inside a simultaneous stat-change beat.
 *
 * Lethal damage has already committed on authority when this reaches a client, and
 * replicated state may already place the card in its graveyard. Keeping the source
 * board geometry and printed/current stats here lets every client reconstruct the
 * final DEF frame at its field zone before the ordered graveyard travel begins.
 */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGCardStatChangePresentationSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FGuid CardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName CardDefinitionId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FText CardName;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FSoftObjectPath CardArtPath;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 OwnerPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName ZoneId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FGuid StackId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 StackIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardElement Element = ETCGCardElement::Fire;

	/** Query-derived value shown on the board when the lethal DEF beat begins. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Attack = 0;

	/** Printed values remain the neutral comparison baseline after the pulse. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 PrintedAttack = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 PrintedDefense = 0;

	/** Exact current DEF that was visible immediately before lethal damage/destruction. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 PreviousDefense = 0;

	/** Committed post-change DEF. Lethal damage presents this as zero. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Defense = 0;

	/** True when this same stat beat also starts the card's death presentation. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	bool bLethal = false;

	/** Non-zero only for a direct End Phase Burn tick shown without an effect chain. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 BurnTickDamage = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Cost = 0;
};

/**
 * Self-contained card snapshot sent to every player for an ordered presentation.
 *
 * The snapshot deliberately does not depend on the replicated MatchCards array:
 * GameState properties and PlayerController RPCs use different actor channels and
 * can arrive in either order. Source* and Destination* fields describe the exact
 * committed transition without consulting a later replicated card snapshot.
 */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGCardPresentationEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 SequenceSerial = INDEX_NONE;

	/** INDEX_NONE for a standalone card-play cue. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 ChainSerial = INDEX_NONE;

	/** Position inside the gameplay chain; INDEX_NONE for standalone plays. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardPresentationKind Kind = ETCGCardPresentationKind::CardPlayed;

	/** All members animate together; used only by StatChangeBatch. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	TArray<FTCGCardStatChangePresentationSnapshot> StatChanges;

	/** This stat batch belongs at the airborne collision point of an active battle. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	bool bBattleImpact = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FGuid CardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName CardDefinitionId = NAME_None;

	/** Immutable identity captured on the authority; scrubbed for hidden viewers. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FText CardName;

	/** Immutable art captured on the authority; scrubbed for hidden viewers. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FSoftObjectPath CardArtPath;

	/** Per-view visibility at the movement origin. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	bool bStartFaceDownForViewer = false;

	/** Per-view visibility after the movement lands. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	bool bEndFaceDownForViewer = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardTravelStyle TravelStyle = ETCGCardTravelStyle::Generic;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardMoveReason MoveReason = ETCGCardMoveReason::Unspecified;

	/** Exact public effect context used by the activity log. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName EffectId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FText EffectName;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FText EffectText;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGEffectTrigger Trigger = ETCGEffectTrigger::None;

	/** Harmful targets use the red cue; healing and buffs use the green cue. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGEffectTargetConfirmationTone TargetConfirmationTone =
		ETCGEffectTargetConfirmationTone::Harmful;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 ControllerPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 OwnerPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardLocation SourceLocation = ETCGCardLocation::None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName SourceZoneId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 SourceLocationIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FGuid SourceStackId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 SourceStackIndex = INDEX_NONE;

	/** Complete committed destination snapshot. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 DestinationOwnerPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardLocation DestinationLocation = ETCGCardLocation::None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FName DestinationZoneId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 DestinationLocationIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	FGuid DestinationStackId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 DestinationStackIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	ETCGCardElement Element = ETCGCardElement::Fire;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Attack = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Defense = 0;

	/** Printed placement Cost; scrubbed alongside the rest of a hidden card's identity. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation")
	int32 Cost = 0;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Presentation", meta = (ClampMin = "0.05"))
	float DurationSeconds = 1.0f;
};
