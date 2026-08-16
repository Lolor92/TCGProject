#pragma once

#include "CoreMinimal.h"
#include "GameState/TCG_MatchTypes.h"
#include "TCGUIDataTypes.generated.h"

class UObject;
class UTexture2D;

/** Semantic timing family used only for consistent UI presentation. */
UENUM(BlueprintType)
enum class ETCGUIEffectTimingStyle : uint8
{
	Other,
	OnPlay,
	OnDeath,
	Passive,
	Deathwatch,
	/** Hand response offered when its stated event occurs. Appended for asset compatibility. */
	Reaction,
	/** Hand response offered after a Unit is destroyed by Burn. */
	Afterburn
};

/** Public UI shape for every rules-driven player choice. */
UENUM(BlueprintType)
enum class ETCGPlayerChoiceKind : uint8
{
	None,
	OptionalEffect,
	EffectTarget,
	DiscardFromHand,
	GraveyardToDeck,
	HandToTopDeck,
	PlaySourceToEmptyZone,
	AttachSourceToWaterUnit,
	RevealDeckCard,
	PlayGraveyardCardToEmptyZone,
	GraveyardCardsToHandAndTopDeck,
	RemoveMaterial,
	SwapOpponentUnitZones,
	/** Opening-hand replacement choice. Appended to preserve serialized enum values. */
	Mulligan UMETA(DisplayName = "Opening Mulligan"),
	/** Ward-break reward: choose one card from the private Extra Deck. */
	ExtraDeckToHand UMETA(DisplayName = "Extra Deck Reward")
};

/** Exact chooser-only context for one optional effect that can be added to a chain. */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGOptionalEffectChoiceOptionData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FGuid OptionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FName EffectId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText SourceCardName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText EffectName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText EffectText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText TriggerText;

	/** Semantic timing family retained for the temporary effect-ordering card. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	ETCGUIEffectTimingStyle TimingStyle = ETCGUIEffectTimingStyle::Other;
};

/**
 * Sanitized server-authored choice snapshot. Only the choosing client receives
 * candidate identities; other players receive the public waiting state only.
 */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGPlayerChoicePresentationData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bIsPending = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	ETCGPlayerChoiceKind ChoiceKind = ETCGPlayerChoiceKind::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	int32 ChoosingPlayerIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	int32 RequiredCount = 0;

	/** Minimum accepted selection count; RequiredCount is the maximum. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	int32 MinimumCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	int32 ChainIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FGuid SourceCardInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FGuid TargetCardInstanceId;

	/** Source/effect context is sent only to the chooser. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FName EffectId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText SourceCardName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText EffectName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText EffectText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	FText TriggerText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bOrderingOptionalEffects = false;

	/** Every candidate must be assigned a chain position; the chooser cannot finish early. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bOrderingRequiredEffects = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	int32 NextOptionalChainLink = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	int32 OptionalEffectsRemaining = 0;

	/** Exact optional candidates. Never populated for a non-choosing viewer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FTCGOptionalEffectChoiceOptionData> OptionalEffectOptions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bViewerIsChooser = false;

	/** Reserved for optional effects once the rules expose a cancellation contract. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bCanCancel = false;

	/** Legacy compatibility field. Always false because play choices are empty-zone-only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bAllowOccupiedZones = false;

	/** True when the locked card may be added to hand instead of played to a zone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bCanAddToHandInstead = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	bool bDeckDestinationIsTop = false;

	/** Private candidate identities, sent only to the choosing player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FGuid> EligibleCardInstanceIds;

	/** Targets already committed by earlier ordered steps of this same effect. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FGuid> PreviouslySelectedCardInstanceIds;

	/** Public board-zone names, sent only to the choosing player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FName> EligibleZoneIds;

	/** Exact graveyard-card/zone pairs, parallel with EligiblePairZoneIds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FGuid> EligiblePairCardInstanceIds;

	/** Exact graveyard-card/zone pairs, parallel with EligiblePairCardInstanceIds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FName> EligiblePairZoneIds;

	/** Cards that may be displayed even when only a subset is selectable (deck reveal). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Choice")
	TArray<FGuid> VisibleCardInstanceIds;
};

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGUIEffectLine
{
	GENERATED_BODY()

public:
	/** Authored player-facing effect title. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText EffectName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText EffectText;

	/** Compact, player-facing timing such as ON PLAY or WHEN DESTROYED. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText TimingText;

	/** Rules-derived timing family; unlike TimingText, this is not authored copy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	ETCGUIEffectTimingStyle TimingStyle = ETCGUIEffectTimingStyle::Other;

	/** True for continuously evaluated, triggerless rules such as conditional ATK bonuses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bPassive = false;

	/** Rules copy after the timing clause and before a separately presented cost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText LeadText;

	/** A true activation cost. Empty for resolution-time sends, discards, and other outcomes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText CostText;

	/** Rules copy that follows a separately presented activation cost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText OutcomeText;

	/** Legacy fallback only. New UI data should provide EffectName instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FName TriggerName = NAME_None;
};

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGBurnStatusStackData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="1"))
	int32 DamagePerTick = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 RemainingTurns = 0;
};

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGCardWidgetData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FGuid CardInstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FName CardDefinitionId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText CardName;

	/** Loaded runtime artwork used consistently by compact, detail, and world-card views. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	TObjectPtr<UTexture2D> CardArt = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 Attack = 0;

	/** Original printed ATK, unaffected by runtime or continuous modifiers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 PrintedAttack = 0;

	/** Remaining DEF shown on the card face. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 Defense = 0;

	/** Original printed maximum DEF, unaffected by persistent battle damage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 PrintedDefense = 0;

	/** Compatibility summary of active Burn duration for an active card; zero means not burning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI", meta=(ClampMin="0"))
	int32 BurnRemainingTurns = 0;

	/** Compatibility Burn damage summary. BurnStacks is authoritative when populated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI", meta=(ClampMin="1"))
	int32 BurnDamagePerTick = 1;

	/** Compatibility snapshot list for the single active Burn status. Empty snapshots fall back to the legacy summary fields above. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status")
	TArray<FTCGBurnStatusStackData> BurnStacks;

	/** Monotonic public presentation cue incremented only when Burn actually ticks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 BurnTickSerial = 0;

	/** Monotonic public presentation cue incremented for every Burn application. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 BurnAppliedSerial = 0;

	/** Damage dealt by the most recent Burn tick. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 LastBurnTickDamage = 0;

	/**
	 * Public runtime deathmark on an active card. This is status presentation,
	 * not part of the card's printed Effects list.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI", meta=(ClampMin="0"))
	int32 GrantedBurnAdjacentAlliesOnDeathTurns = 0;

	/** Public lifecycle cue incremented for every successful Deathmark application. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 DeathmarkAppliedSerial = 0;

	/** Public lifecycle cue incremented exactly once when Deathmark activates and is consumed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 DeathmarkActivatedSerial = 0;

	/** True only while this public, active field Unit carries the non-stacking CURSE status. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status")
	bool bCursed = false;

	/** Public lifecycle cue incremented for every successful CURSE application. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 CurseAppliedSerial = 0;

	/** Public lifecycle cue incremented when CURSE is consumed by destruction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status", meta=(ClampMin="0"))
	int32 CurseActivatedSerial = 0;

	/** Runtime-granted ATK gained whenever DEATHWATCH activates on this Unit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status")
	int32 GrantedDeathwatchAttackBonus = 0;

	/** Runtime-granted DEF gained whenever DEATHWATCH activates on this Unit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Status")
	int32 GrantedDeathwatchDefenseBonus = 0;

	/** Printed placement Cost. This is presentation data only; legality remains authoritative. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI", meta=(ClampMin="0"))
	int32 Cost = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FName Element = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 HandIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 StackCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 MaterialCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsTopCard = true;

	/** Presentation-only location flag used to animate live field-stat changes safely. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsOnBoard = false;

	/** Renders the public card-back treatment without exposing any card information. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsFaceDown = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsPlayable = false;

	/** True when this hand card has at least one legal occupied-zone overlay destination. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bCanOverlay = false;

	/** Rules-driven choice candidate. Uses one consistent gold pulse in every surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsChoiceEligible = false;

	/** Locally toggled candidate in the active rules choice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsChoiceSelected = false;

	/** Keeps the target reticle visible while this effect target is selected. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bShowChoiceTargetReticle = false;

	/** A controlled card whose optional/manual effect can currently be activated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bCanActivate = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText ZoneLabel;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	TArray<FTCGUIEffectLine> Effects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	TObjectPtr<UObject> SourceObject = nullptr;
};

/** Compact, public history categories shown in the match activity log. */
UENUM(BlueprintType)
enum class ETCGActivityLogKind : uint8
{
	Phase,
	Draw,
	CardPlayed,
	EffectActivated,
	Battle,
	Resolution,
	/** A server-accepted declaration of an effect target. */
	Target,
	/** A committed card movement whose authoritative reason is ActivationCost. */
	Cost,
	/** Any other committed card movement not already represented by a played row. */
	Movement
};

/**
 * One client-side activity-log row. CardData is populated only when the card is
 * public knowledge, so opponent draws can be recorded without leaking identity.
 */
USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGActivityLogEntryData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	int32 EntryId = INDEX_NONE;

	/** Presentation/event serial used to reject duplicate reliable/fallback cues. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	int32 EventSerial = INDEX_NONE;

	/** Shared chain serial. INDEX_NONE for phase, draw, play, and battle rows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	int32 ChainSerial = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	int32 ActingPlayerIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	ETCGActivityLogKind Kind = ETCGActivityLogKind::CardPlayed;

	/** Small upper label such as YOU, OPPONENT, CHAIN 2, or PHASE. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	FText Eyebrow;

	/** Usually the responsible card name; phase rows use the phase name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	FText Title;

	/** Short verb such as PLAYED, ACTIVATED, ATTACK, or DREW 2. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	FText ActionText;

	/** Optional compact target/effect/result context. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	FText DetailText;

	/** Unresolved effects/battles pulse until their presentation barrier finishes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	bool bActive = false;

	/** True only when CardData may safely be rendered and inspected by this client. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	bool bHasCardData = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	FTCGCardWidgetData CardData;

	/**
	 * Additional public cards involved in the event. Draw rows use this to show
	 * the cards a local player drew; battle rows may use it for the defender.
	 * Never populate this with information that is hidden from this client.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log")
	TArray<FTCGCardWidgetData> RelatedCardData;

	/** Number of deliberately hidden cards to render as compact card backs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI|Activity Log", meta=(ClampMin="0"))
	int32 HiddenCardCount = 0;
};

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGHandWidgetData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	TArray<FTCGCardWidgetData> Cards;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 SelectedHandIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct TCGPROJECT_API FTCGMatchHUDWidgetData
{
	GENERATED_BODY()

public:
	/** Structured match snapshot used to compose the compact phase indicator. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	ETCGMatchPhase MatchPhase = ETCGMatchPhase::WaitingForPlayers;

	/** Internal turn-cycle counter; it is not a time limit and is not displayed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 RoundNumber = 0;

	/** Monotonic player-turn count displayed in the center command bar. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 TurnNumber = 0;

	/** Legacy Blueprint compatibility field. Matches are unlimited, so this is zero. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 MaxRoundNumber = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 PlacementStepNumber = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 MaxPlacementStepCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalDeckCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalExtraDeckCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalGraveyardCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalBanishedCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalAether = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalMaximumAether = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalWard = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 LocalMaximumWard = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentHandCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentDeckCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentExtraDeckCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentGraveyardCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentBanishedCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentAether = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentMaximumAether = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentWard = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	int32 OpponentMaximumWard = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText PhaseText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FText TurnPlayerText;

	/** True only when the local player can currently act from their hand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bLocalHandActionable = false;

	/** Presentation state: the live Main Phase currently belongs to the local player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bIsLocalTurn = false;

	/** True when the local player has no legal play, attack, or manual activation left. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	bool bShouldEmphasizeEndTurn = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TCG|UI")
	FTCGHandWidgetData LocalHand;
};
