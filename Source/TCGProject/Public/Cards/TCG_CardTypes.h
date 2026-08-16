#pragma once

#include "CoreMinimal.h"
#include "TCG_CardTypes.generated.h"

UENUM(BlueprintType)
enum class ETCGCardElement : uint8
{
	Fire UMETA(DisplayName = "Fire"),
	Wind UMETA(DisplayName = "Wind"),
	Earth UMETA(DisplayName = "Earth"),
	Water UMETA(DisplayName = "Water"),
	Light UMETA(DisplayName = "Light"),
	Dark UMETA(DisplayName = "Dark")
};

UENUM(BlueprintType)
enum class ETCGCardLocation : uint8
{
	None UMETA(DisplayName = "None"),
	Deck UMETA(DisplayName = "Deck"),
	Hand UMETA(DisplayName = "Hand"),
	Board UMETA(DisplayName = "Board"),
	Graveyard UMETA(DisplayName = "Graveyard"),
	Banish UMETA(DisplayName = "Banish"),

	// Append-only: the three-card reserve selected from when a Ward breaks.
	ExtraDeck UMETA(DisplayName = "Extra Deck")
};

UENUM(BlueprintType)
enum class ETCGCardKind : uint8
{
	Unit UMETA(DisplayName = "Unit"),
	Support UMETA(DisplayName = "Support")
};

UENUM(BlueprintType)
enum class ETCGDeckPlacementDestination : uint8
{
	Bottom UMETA(DisplayName = "Bottom Of Deck"),
	Top UMETA(DisplayName = "Top Of Deck")
};

UENUM(BlueprintType)
enum class ETCGCardMoveReason : uint8
{
	Unspecified UMETA(DisplayName = "Unspecified"),
	CardEffect UMETA(DisplayName = "Card Effect"),
	BattleDestruction UMETA(DisplayName = "Battle Destruction"),

	// Append-only: distinguishes a non-destruction send performed by a card effect.
	CardEffectSend UMETA(DisplayName = "Card Effect Send"),

	// Append-only: opening-hand return, not an effect activation.
	Mulligan UMETA(DisplayName = "Mulligan"),

	// Append-only: a payment made while committing an activation, not its effect.
	ActivationCost UMETA(DisplayName = "Activation Cost"),

	// Append-only: a Ward-break reward selected from the Extra Deck.
	WardReward UMETA(DisplayName = "Ward Reward"),

	// Append-only: lethal damage dealt by the Burn status batch.
	BurnDestruction UMETA(DisplayName = "Burn Destruction")
};

UENUM(BlueprintType)
enum class ETCGEffectPhaseRequirement : uint8
{
	Any UMETA(DisplayName = "Any Phase"),
	Battle UMETA(DisplayName = "Battle Phase Only"),
	Main UMETA(DisplayName = "Main Phase Only"),
	End UMETA(DisplayName = "End Phase Only")
};

UENUM(BlueprintType)
enum class ETCGGlobalDeckEventScope : uint8
{
	AnyPlayer UMETA(DisplayName = "Either Player"),
	Controller UMETA(DisplayName = "Controller Only"),
	Opponent UMETA(DisplayName = "Opponent Only")
};

UENUM(BlueprintType)
enum class ETCGEffectTrigger : uint8
{
	None UMETA(DisplayName = "None"),
	OnPlay UMETA(DisplayName = "01 - On Play"),
	OnDestroyed UMETA(DisplayName = "02 - On Destroyed"),
	OnSentToGraveyard UMETA(DisplayName = "03 - On Sent To Graveyard"),
	OnSentFromDeckToGraveyard UMETA(DisplayName = "04 - On Sent From Deck To Graveyard"),
	OnSentFromHandToGraveyard UMETA(DisplayName = "05 - On Sent From Hand To Graveyard"),
	OnSentFromBoardToGraveyard UMETA(DisplayName = "06 - On Sent From Board To Graveyard"),
	OnSentFromMaterialToGraveyard UMETA(DisplayName = "07 - On Sent From Material To Graveyard"),
	OnBanished UMETA(DisplayName = "08 - On Banished"),
	OnBattleStart UMETA(DisplayName = "09 - On Battle Start"),
	OnBattleEnd UMETA(DisplayName = "10 - On Battle End"),
	OnStackAdded UMETA(DisplayName = "11 - On Stack Added"),
	OnBecomingTopCard UMETA(DisplayName = "12 - On Becoming Top Card"),
	OnAttack UMETA(DisplayName = "13 - On Attack"),
	OnCardSentToYourGraveyard UMETA(DisplayName = "14 - On Card Sent To Your Graveyard"),
	OnDestroyedUnitByBattle UMETA(DisplayName = "15 - On Destroyed Unit By Battle"),
	OnDestroyedByBattle UMETA(DisplayName = "16 - On Destroyed By Battle"),
	OnYourUnitDestroyedByBattle UMETA(DisplayName = "17 - On Your Unit Destroyed By Battle"),
	OnOpponentAttack UMETA(DisplayName = "18 - On Opponent Attack"),
	OnOpponentUnitEffectActivatedWhenYourUnitAttacks UMETA(DisplayName = "19 - On Opponent Unit Effect Activated When Your Unit Attacks"),
	OnYourUnitWouldBeDestroyedByCardEffect UMETA(DisplayName = "20 - On Your Unit Would Be Destroyed By Card Effect"),
	OnYourUnitDestroyed UMETA(DisplayName = "21 - On Your Unit Destroyed"),
	OnYourUnitWouldLoseMaterialByCardEffect UMETA(DisplayName = "22 - On Your Unit Would Lose Material By Card Effect"),
	OnYourUnitDestroyedByOpponentCardEffect UMETA(DisplayName = "23 - On Your Unit Destroyed By Opponent Card Effect"),
	OnOpponentDrawsByCardEffect UMETA(DisplayName = "24 - On Opponent Draws By Card Effect"),
	OnYourUnitPlayed UMETA(DisplayName = "25 - On Your Unit Played"),
	OnMaterialOfDestroyedUnit UMETA(DisplayName = "26 - On Material Of Destroyed Unit"),
	OnMaterialOfUnitDestroyedByCardEffect UMETA(DisplayName = "27 - On Material Of Unit Destroyed By Card Effect"),

	// Append-only: effect triggers are serialized by ordinal in existing data assets.
	OnSentFromDeckToGraveyardByCardEffect UMETA(DisplayName = "28 - On Sent From Deck To Graveyard By Card Effect"),
	OnAnyCardSentFromDeckToGraveyard UMETA(DisplayName = "29 - Any Card Sent From Either Deck To Graveyard"),
	OnSentToGraveyardByCardEffect UMETA(DisplayName = "30 - On Sent To Graveyard By Card Effect"),
	OnWouldBeDestroyedByBattle UMETA(DisplayName = "31 - If This Unit Would Be Destroyed By Battle"),
	OnAnyCardPlayedFromGraveyard UMETA(DisplayName = "32 - Any Card Played From Graveyard"),
	OnPlayedFromGraveyard UMETA(DisplayName = "33 - This Card Played From Graveyard"),
	OnCardDiscardedByEffect UMETA(DisplayName = "34 - Card Discarded By Effect"),
	OnEndPhase UMETA(DisplayName = "35 - End Phase"),
	OnOpponentEffectActivated UMETA(DisplayName = "36 - Opponent Effect Activated"),
	OnMainPhaseActivated UMETA(DisplayName = "37 - Manually Activated During Main Phase"),
	OnOpponentUnitPlayed UMETA(DisplayName = "38 - Opponent Unit Played"),
	OnAddedToHandByCardEffect UMETA(DisplayName = "39 - This Card Added To Hand By Card Effect"),
	OnAnyCardSentFromBoardToGraveyard UMETA(DisplayName = "40 - Any Card Sent From Either Field To Graveyard"),
	OnAnyCardSentFromBoardToGraveyardByCardEffect UMETA(DisplayName = "41 - Any Card Sent From Either Field By Card Effect"),
	OnAnyUnitSentFromBoardToGraveyard UMETA(DisplayName = "42 - Any Unit Sent From Either Field To Graveyard"),
	OnYourCardTargetedByOpponentEffect UMETA(DisplayName = "43 - Your Card Targeted By Opponent Effect"),
	OnAnyUnitDestroyedByBattle UMETA(DisplayName = "44 - Any Unit Destroyed By Battle"),
	OnSentFromBoardToGraveyardByCardEffect UMETA(DisplayName = "45 - This Card Sent From Field By Card Effect"),

	/** Hand reaction timing: an allied Fire Unit became the defender of an attack. */
	OnAlliedFireUnitAttacked UMETA(DisplayName = "46 - Allied Fire Unit Attacked"),

	/** Global timing: an active Unit was destroyed specifically by Burn damage. */
	OnAnyUnitDestroyedByBurn UMETA(DisplayName = "47 - Any Unit Destroyed By Burn"),

	/** The controller's personal action turn reached its post-status end window. */
	OnControllerTurnEnd UMETA(DisplayName = "48 - End Of Controller Turn"),

	/** Global timing: an active Unit was destroyed by battle, a card effect, or Burn. */
	OnAnyUnitDestroyed UMETA(DisplayName = "49 - Any Unit Destroyed"),

	/** Global timing: an active Unit was destroyed by a non-battle effect, including Burn. */
	OnAnyUnitDestroyedByEffect UMETA(DisplayName = "50 - Any Unit Destroyed By Effect"),

	/** Self timing: this active Unit was destroyed by a non-battle effect, including Burn. */
	OnDestroyedByEffect UMETA(DisplayName = "51 - This Unit Destroyed By Effect")
};

UENUM(BlueprintType)
enum class ETCGEffectStepType : uint8
{
	None UMETA(DisplayName = "None"),
	Then UMETA(DisplayName = "00 - Then / Divider"),
	DrawCards UMETA(DisplayName = "10 - Draw Cards"),
	DiscardCards UMETA(DisplayName = "11 - Discard Cards"),
	ModifyAttack UMETA(DisplayName = "12 - Modify Attack"),
	SelectTarget UMETA(DisplayName = "90 - Check Target Exists"),
	MoveBottomOverlayToGraveyard UMETA(DisplayName = "44 - Move Bottom Material To Graveyard"),
	PlaySourceToEmptyZone UMETA(DisplayName = "40 - Play Source To Empty Zone"),
	SendTopDeckCardToGraveyard UMETA(DisplayName = "20 - Send Top Deck Card To Graveyard"),
	MoveGraveyardCardToBottomDeck UMETA(DisplayName = "32 - Move Graveyard Card To Bottom Deck"),
	AttachSourceToWaterUnitMaterial UMETA(DisplayName = "Deprecated - Attach Source To Water Unit Material"),
	AttachSourceToUnitMaterial UMETA(DisplayName = "41 - Attach Source To Unit Material"),
	MoveHandCardToTopDeck UMETA(DisplayName = "23 - Move Hand Card To Top Deck"),
	AttachGraveyardCardToSourceMaterial UMETA(DisplayName = "42 - Attach Graveyard Card To Source Material"),
	SendTopDeckCardsToGraveyard UMETA(DisplayName = "21 - Send Top Deck Cards To Graveyard"),
	BoostAllOwnUnitsThisRound UMETA(DisplayName = "13 - Boost Own Units This Round"),
	RevealTopDeckCardsAddElementToHand UMETA(DisplayName = "22 - Reveal Top Deck Cards, Add Element To Hand"),
	PlayGraveyardCardToEmptyZone UMETA(DisplayName = "33 - Play Graveyard Card To Empty Zone"),
	MoveGraveyardCardsToHandAndTopDeck UMETA(DisplayName = "34 - Choose 2 Graveyard Cards To Hand / Top Deck"),
	RemoveMaterialFromTargetUnit UMETA(DisplayName = "43 - Remove Material From Target Unit"),
	MoveGraveyardCardToHand UMETA(DisplayName = "30 - Move Graveyard Card To Hand"),
	MoveGraveyardCardToTopDeck UMETA(DisplayName = "31 - Move Graveyard Card To Top Deck"),
	AttackMillTwoWaterBounceBattlingUnit UMETA(DisplayName = "45 - Attack: Remove Material, Mill 2, Bounce Battle Target If Water"),
	DiscardSourceDetachUpToTwoMaterialsFromTarget UMETA(DisplayName = "46 - Discard Source, Detach Up To 2 Materials From Target"),
	BanishSourceNegateOpponentAttackEffectActivation UMETA(DisplayName = "47 - Banish Source, Negate Opponent Attack Effect Activation"),
	DestroyTargetUnitByCardEffect UMETA(DisplayName = "48 - Destroy Target Unit By Card Effect"),
	DiscardSourceReturnTargetUnitToHandDrawIfTwoMaterials UMETA(DisplayName = "49 - Discard Source, Return Target Unit To Hand, Draw If 2+ Materials"),
	BanishSourceReturnTwoGraveyardCardsToBottomDeckBothDraw UMETA(DisplayName = "50 - Banish Source, Return 2 Graveyard Cards To Bottom Deck, Both Draw"),
	SwapTwoOpponentUnitsZones UMETA(DisplayName = "51 - Choose 2 Opponent Units, Swap Zones"),
	DiscardSourcePreventMaterialLossByCardEffect UMETA(DisplayName = "52 - Discard Source, Prevent Material Loss By Card Effect"),

	// Generic material steps. Prefer these over rigid one-card effect steps.
	DetachMaterials UMETA(DisplayName = "54 - Generic: Detach Materials"),
	DetachFilteredMaterials UMETA(DisplayName = "55 - Generic: Detach Filtered Materials"),
	StealMaterials UMETA(DisplayName = "56 - Generic: Steal Materials"),
	DiscardSource UMETA(DisplayName = "57 - Generic: Discard Source"),
	DestroyUnit UMETA(DisplayName = "58 - Generic: Destroy Unit"),
	DestroyUnitsWithMatchingMaterialCount UMETA(DisplayName = "59 - Generic: Destroy Own + Opponent With Same Material Count"),
	ReturnUnitToHand UMETA(DisplayName = "60 - Generic: Return Unit To Hand"),
	ReturnUnitToBottomDeck UMETA(DisplayName = "61 - Generic: Return Unit To Bottom Deck"),
	BanishSource UMETA(DisplayName = "62 - Generic: Banish Source"),
	DrawCardsForBothPlayers UMETA(DisplayName = "63 - Generic: Draw Cards For Both Players"),
	NegateActivation UMETA(DisplayName = "64 - Generic: Negate Activation"),
	SwapUnitZones UMETA(DisplayName = "65 - Generic: Swap Unit Zones"),
	CheckMaterialCount UMETA(DisplayName = "66 - Generic: Check Material Count"),
	DiscardRandomCards UMETA(DisplayName = "67 - Generic: Discard Random Cards"),
	PlayCardToEmptyZone UMETA(DisplayName = "68 - Generic: Play Card To Empty Zone"),
	PlayHandCardToEmptyZone UMETA(DisplayName = "69 - Generic: Play Hand Card To Empty Zone"),
	MoveDeckCardToHand UMETA(DisplayName = "70 - Generic: Move Deck Card To Hand"),
	PlayHandCardOnUnit UMETA(DisplayName = "71 - Generic: Play Hand Card On Unit"),
	PlayGraveyardCardOnUnit UMETA(DisplayName = "72 - Generic: Play Graveyard Card On Unit"),
	CannotBeDestroyedByCardEffects UMETA(DisplayName = "80 - Passive: Cannot Be Destroyed By Card Effects"),

	// Legacy/debug-only rigid step. Keep temporarily while migrating old effects.
	AttackDetachTwoStealOneMaterial UMETA(DisplayName = "53 - Legacy Attack: Detach 2, Steal 1 Material"),

	// Append-only: effect steps are serialized by ordinal in existing data assets.
	MoveGraveyardCardsToTopDeck UMETA(DisplayName = "73 - Generic: Choose Graveyard Cards To Top Deck"),
	MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement UMETA(DisplayName = "74 - Generic: Mill, Then Return Battle Target If All Match Element"),
	DetachAllMaterials UMETA(DisplayName = "75 - Generic: Detach All Materials"),
	SendTopDeckCardsToGraveyardForBothPlayers UMETA(DisplayName = "76 - Generic: Mill Both Players"),
	PreventBattleDestruction UMETA(DisplayName = "77 - Replacement: Prevent This Battle Destruction"),
	RevealTopDeckCardChooseTopOrBottom UMETA(DisplayName = "78 - Generic: Reveal Top Card, Choose Top Or Bottom"),
	DiscardFilteredHandCardsBoostOwnUnitsUntilBattleEnd UMETA(DisplayName = "79 - Generic: Discard Filtered Cards, Boost Own Units Until Battle End"),
	CheckControllerControlsNoUnits UMETA(DisplayName = "81 - Check: Controller Has No Units"),
	MoveSourceToHand UMETA(DisplayName = "82 - Generic: Move Source To Hand"),
	ModifyAttackAllOwnUnits UMETA(DisplayName = "83 - Generic: Permanently Modify All Own Units"),
	AttachSelectedGraveyardCardToSourceMaterial UMETA(DisplayName = "84 - Generic: Attach Selected Graveyard Card To Source"),
	ModifyAttackUntilBattleEnd UMETA(DisplayName = "85 - Generic: Modify Unit ATK Until Battle End"),
	ModifyAttackAllOwnUnitsUntilBattleEnd UMETA(DisplayName = "86 - Generic: Modify All Own Units Until Battle End"),
	PlaySourceToZone UMETA(DisplayName = "87 - Generic: Play Source To Empty Zone"),
	PlayGraveyardCardToZone UMETA(DisplayName = "88 - Generic: Play Graveyard Card To Empty Zone"),
	AttachTopDeckCardToSourceMaterial UMETA(DisplayName = "89 - Generic: Attach Top Deck Card To Source"),
	AttachSelectedGraveyardCardToSelectedUnitMaterial UMETA(DisplayName = "90 - Generic: Attach Selected Graveyard Card To Selected Unit"),
	MoveSelectedTargetsToBottomDeck UMETA(DisplayName = "91 - Generic: Move Selected Graveyard Targets To Deck Bottom"),
	RevealTopDeckCardsPlayOneRestBottom UMETA(DisplayName = "92 - Generic: Reveal Top Deck Cards, Play One, Rest To Deck Bottom"),
	PlaySelectedTargetToZone UMETA(DisplayName = "93 - Generic: Play Selected Target To Empty Zone"),
	AttachSelectedUnitToSourceMaterial UMETA(DisplayName = "94 - Generic: Attach Selected Unit To Source As Essence"),
	MoveSelectedTargetsToHand UMETA(DisplayName = "95 - Generic: Move Selected Targets To Hand"),
	SendUnitToGraveyard UMETA(DisplayName = "96 - Generic: Send Unit To Graveyard"),
	ReturnUnitToTopDeck UMETA(DisplayName = "97 - Generic: Return Unit To Top Deck"),

	// Append-only reusable primitives for the Cost-based Water library.
	BanishSourceAndSelectedTargets UMETA(DisplayName = "98 - Generic: Banish Source + Selected Targets"),
	RevealTopDeckCardsPlayOneRestToGraveyard UMETA(DisplayName = "99 - Generic: Reveal Top Deck Cards, Play One, Rest To Graveyard"),
	CheckSourceMaterialCountAtTrigger UMETA(DisplayName = "100 - Check: Source Essence At Trigger"),

	/**
	 * Starts an independently optional continuation. The opening sequence before
	 * this connector is activation-legal on its own. When resolution reaches this
	 * connector, the complete continuation (until the next AndAlso connector) is
	 * preflighted against the then-current state; an unavailable continuation is
	 * skipped without undoing or failing the opening sequence.
	 *
	 * Append-only: effect-step ordinals are serialized in existing data assets.
	 */
	AndAlso UMETA(DisplayName = "01 - And Also / Optional Continuation"),

	/** Plays one declared card target on top of a separately declared Unit target. */
	PlaySelectedCardOnSelectedUnit UMETA(DisplayName = "101 - Generic: Play Selected Card On Unit"),

	/**
	 * Locks one selected card in the graveyard or banishment, then lets its owner
	 * choose exactly one destination: their hand or one of their empty zones.
	 *
	 * Append-only: effect-step ordinals are serialized in existing data assets.
	 */
	MoveSelectedTargetToHandOrPlayToEmptyZone UMETA(DisplayName = "102 - Generic: Add Selected Card To Hand Or Play It"),

	/** Reveals a fixed group, adds one matching card to hand, and bottoms the rest. */
	RevealTopDeckCardsAddOneRestBottom UMETA(DisplayName = "103 - Generic: Reveal, Add One, Rest To Deck Bottom"),

	/** Plays a locked card into the exact field zone vacated by this effect's source. */
	PlaySelectedTargetToSourceZone UMETA(DisplayName = "104 - Generic: Play Selected Target In Source Zone"),

	/** Moves the cards locked by a target declaration from their current pile to the graveyard. */
	MoveSelectedTargetsToGraveyard UMETA(DisplayName = "105 - Generic: Move Selected Targets To Graveyard"),
	PlaySourceToTriggerTargetZone UMETA(DisplayName = "106 - Generic: Play Source In Trigger Target's Former Zone"),
	PlaySourceOnSelectedUnit UMETA(DisplayName = "107 - Generic: Play Source On Unit"),
	PlaySelectedTargetToEmptyZone UMETA(DisplayName = "108 - Generic: Play Selected Target In Empty Zone"),
	GrantAdditionalBattleAttack UMETA(DisplayName = "109 - Passive: This Unit Can Attack One Additional Time"),

	/** Used by an attacking Unit's On Attack effect to suppress this declaration's retaliation damage. */
	PreventRetaliation UMETA(DisplayName = "110 - Battle: Prevent Retaliation For This Attack"),

	// Append-only reusable primitives for persistent damage and healing effects.
	ApplyBurn UMETA(DisplayName = "111 - Status: Apply Burn"),
	DealDamage UMETA(DisplayName = "112 - Generic: Deal Damage"),
	HealDefense UMETA(DisplayName = "113 - Generic: Heal DEF"),
	GrantBurnAdjacentAlliesOnDeath UMETA(DisplayName = "114 - Status: Grant On Death Burn Adjacent Allies"),

	/** Passive permission for this Unit to attack during the same action turn in which it was played. */
	CanAttackTurnPlayed UMETA(DisplayName = "115 - Passive: This Unit Can Attack The Turn It Is Played"),

	/** Grants the selected Unit permission to attack during the action turn in which it was played. */
	GrantCanAttackTurnPlayed UMETA(DisplayName = "116 - Status: Grant Attack On Play Turn"),

	/**
	 * Passive targeting marker. Enemy Units in the opposing or neighboring
	 * columns must choose an applicable Taunt Unit when declaring an attack.
	 */
	Taunt UMETA(DisplayName = "117 - Passive: Taunt"),

	/** Passive marker: when this Unit takes damage from an enemy Unit, Burn that Unit. */
	BurnDamagerWhenDamaged UMETA(DisplayName = "118 - Passive: Burn Enemy Unit That Damaged This Unit"),

	/** Passive marker: this controller's non-stacking Burn status deals exactly 2 damage. */
	BurnDealsTwoDamage UMETA(DisplayName = "119 - Passive: Replace Burn Damage"),

	/** Destroys every active Burning Unit on both fields. */
	DestroyAllBurningUnits UMETA(DisplayName = "120 - Generic: Destroy All Burning Units"),

	/**
	 * Printed overlay keyword. When the card carrying this marker becomes the
	 * active top card through a play, On Play effects beneath it trigger again.
	 */
	Resonate UMETA(DisplayName = "121 - Keyword: Resonate"),

	/** Cancels the complete active attack declaration before either Unit deals damage. */
	NegateAttack UMETA(DisplayName = "122 - Battle: Negate This Attack"),

	/** Pays current Aether as an atomic activation cost. */
	SpendAether UMETA(DisplayName = "123 - Cost: Spend Aether"),

	/** Continuous marker: this Unit gains the authored DEF value per active Burning Unit. */
	DefensePerBurningUnit UMETA(DisplayName = "124 - Passive: DEF Per Burning Unit"),

	/** Continuous hand marker: reduce this card's Aether cost per Burning enemy Unit. */
	CostReducedPerBurningEnemyUnit UMETA(DisplayName = "125 - Passive: Cost Reduction Per Burning Enemy"),

	/** Adds current Aether without increasing its maximum. */
	GainAether UMETA(DisplayName = "126 - Generic: Gain Aether"),

	/**
	 * Lets the controller choose one matching card in their graveyard and an
	 * empty field zone, then pays that card's current Aether cost and plays it.
	 * Append-only: effect-step ordinals are serialized in existing data assets.
	 */
	PlayGraveyardCardToEmptyZonePayAether UMETA(DisplayName = "127 - Generic: Pay Aether To Play Graveyard Card"),

	/** Permanently modifies an active Unit's maximum and current DEF. */
	ModifyDefense UMETA(DisplayName = "128 - Generic: Permanently Modify Unit DEF"),

	/** Pays the selected graveyard card's discounted empty/overlay play cost. */
	PlayGraveyardCardToZonePayAether UMETA(DisplayName = "129 - Generic: Pay Aether To Play Graveyard Card To Zone"),

	/** Pays the exact source card's effective Cost and plays it from the graveyard. */
	PlaySourceFromGraveyardToEmptyZonePayAether UMETA(DisplayName = "130 - Generic: Pay Aether To Play Source From Graveyard"),

	/** Applies the one non-stacking CURSE status to an active Unit. */
	ApplyCurse UMETA(DisplayName = "131 - Status: Apply Curse"),

	/** Passive marker: when this Unit damages an opposing Unit, CURSE that Unit. */
	CurseUnitDamagedByThis UMETA(DisplayName = "132 - Passive: Curse Enemy Unit Damaged By This"),

	/** Grants the target Unit a permanent-for-this-field-stay Deathwatch stat bonus. */
	GrantDeathwatchStatBoost UMETA(DisplayName = "133 - Status: Grant Deathwatch Stat Boost")
};

UENUM(BlueprintType)
enum class ETCGEffectTargetMode : uint8
{
	None UMETA(DisplayName = "None"),
	Controller UMETA(DisplayName = "Controller"),
	Opponent UMETA(DisplayName = "Opponent"),
	SourceCard UMETA(DisplayName = "Source Card"),
	TriggerTarget UMETA(DisplayName = "Trigger Target"),
	SelectedTarget UMETA(DisplayName = "Selected Target"),
	OppositeZoneUnit UMETA(DisplayName = "Opponent Unit In Source's Opposite Zone"),
	AnyPlayer UMETA(DisplayName = "Either Player")
};

UENUM(BlueprintType)
enum class ETCGEffectValueMode : uint8
{
	Fixed UMETA(DisplayName = "Fixed"),
	CardsUnderneathSource UMETA(DisplayName = "Cards Underneath Source"),
	CardsUnderneathTarget UMETA(DisplayName = "Cards Underneath Target"),
	WaterCardsInControllerGraveyard UMETA(DisplayName = "Water Cards In Controller Graveyard Legacy"),
	ElementCardsInControllerGraveyard UMETA(DisplayName = "Element Cards In Controller Graveyard"),
	ElementCardsOnFieldAllPlayers UMETA(DisplayName = "Element Cards On Field (Both Players)"),
	CardsMatchingTargetFilter UMETA(DisplayName = "Cards Matching Target Filter"),
	TriggerTargetCost UMETA(DisplayName = "Trigger Target Cost"),
	FixedIfCardsMatchingTargetFilterAtLeast UMETA(DisplayName = "Fixed If Matching Card Count At Least"),
	/** Counts active field Units whose Burn status has at least one turn remaining. */
	BurningCardsOnFieldAllPlayers UMETA(DisplayName = "Burning Cards On Field (Both Players)"),

	/** Counts active Burning Units controlled by the effect controller's opponent. */
	BurningEnemyUnits UMETA(DisplayName = "Burning Enemy Units")
};

UENUM(BlueprintType)
enum class ETCGEffectSelectionMode : uint8
{
	Automatic UMETA(DisplayName = "Automatic"),
	PlayerChoice UMETA(DisplayName = "Player Choice")
};

UENUM(BlueprintType)
enum class ETCGEffectChoicePlayer : uint8
{
	Controller UMETA(DisplayName = "Effect Controller"),
	TargetOwner UMETA(DisplayName = "Target Card's Owner")
};

/**
 * The rules window in which an authored effect step executes.
 *
 * Existing assets default to Resolution so this is append-only and backwards
 * compatible. New effects should mark formal targets and true activation costs
 * explicitly; doing so keeps them out of the resolving part of the chain.
 */
UENUM(BlueprintType)
enum class ETCGEffectStepTiming : uint8
{
	Resolution UMETA(DisplayName = "Resolution"),
	ActivationRequirement UMETA(DisplayName = "Activation - Requirement"),
	ActivationTarget UMETA(DisplayName = "Activation - Declare Target"),
	ActivationCost UMETA(DisplayName = "Activation - Pay Cost")
};

USTRUCT(BlueprintType)
struct FTCGEffectTargetFilter
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	ETCGEffectTargetMode OwnerMode = ETCGEffectTargetMode::Controller;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	ETCGCardLocation RequiredLocation = ETCGCardLocation::Board;

	/**
	 * Optional multi-pile contract. When populated, a candidate may be in any
	 * listed location and RequiredLocation is ignored. Empty preserves the
	 * legacy single-location behavior of every existing serialized asset. The
	 * Extra Deck is never included by the None wildcard; effects must name it
	 * explicitly here or in RequiredLocation.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	TArray<ETCGCardLocation> AllowedLocations;

	bool AllowsLocation(const ETCGCardLocation CandidateLocation) const
	{
		if (CandidateLocation == ETCGCardLocation::ExtraDeck
			&& RequiredLocation != ETCGCardLocation::ExtraDeck
			&& !AllowedLocations.Contains(ETCGCardLocation::ExtraDeck))
		{
			return false;
		}

		return AllowedLocations.IsEmpty()
			? (RequiredLocation == ETCGCardLocation::None
				|| CandidateLocation == RequiredLocation)
			: AllowedLocations.Contains(CandidateLocation);
	}

	bool RestrictsToSingleLocation(const ETCGCardLocation Location) const
	{
		return AllowedLocations.IsEmpty()
			? RequiredLocation == Location
			: AllowedLocations.Num() == 1 && AllowedLocations[0] == Location;
	}

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "RequiredLocation == ETCGCardLocation::Board", EditConditionHides))
	bool bRequireTopCard = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireElement = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "bRequireElement", EditConditionHides))
	ETCGCardElement RequiredElement = ETCGCardElement::Water;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bExcludeSourceCard = false;

	/** Excludes every active Unit whose stack contains the printed effect source. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bExcludeSourceUnit = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireSameMaterialCountAsFirstSelectedTarget = false;

	/** Requires the candidate's printed Cost to equal the first target selected in this branch. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireSameCostAsFirstSelectedTarget = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireMaterialCount = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "bRequireMaterialCount", EditConditionHides, ClampMin = "0", UIMin = "0"))
	int32 RequiredMaterialCount = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireMinimumMaterialCount = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "bRequireMinimumMaterialCount", EditConditionHides, ClampMin = "0", UIMin = "0"))
	int32 MinimumMaterialCount = 0;

	/** Inclusive printed-Cost floor. Combine with MaximumCost for an exact Cost. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireMinimumCost = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "bRequireMinimumCost", EditConditionHides, ClampMin = "0", UIMin = "0"))
	int32 MinimumCost = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireMaximumCost = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "bRequireMaximumCost", EditConditionHides, ClampMin = "0", UIMin = "0"))
	int32 MaximumCost = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	FString NameContains;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	TArray<FString> NameContainsAny;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	TArray<FString> ExcludedNameContainsAny;

	/**
	 * Requires a board candidate to be adjacent to the effect source's field zone.
	 * Own candidates use orthogonal distance 1. Opponent candidates use the facing
	 * mirrored zone or one orthogonal step from it. No diagonal zones qualify.
	 * A destroyed source uses the chain entry's source-zone snapshot.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireAdjacentToSourceZone = false;

	/** Requires the candidate's definition to print at least one On Play effect. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequirePrintedOnPlayEffect = false;

	/** Requires the candidate Unit to have no active Burn status. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireNotBurning = false;

	/**
	 * Optional printed-card-kind contract. This is intentionally appended to the
	 * serialized filter so existing assets retain their previous defaults.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireCardKind = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Target Filter",
		meta = (EditCondition = "bRequireCardKind", EditConditionHides))
	ETCGCardKind RequiredCardKind = ETCGCardKind::Unit;

	/** Requires an active Unit, or a destruction-event snapshot, to be CURSED. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Target Filter")
	bool bRequireCursed = false;
};

USTRUCT(BlueprintType)
struct FTCGEffectStep
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "1. Step")
	ETCGEffectStepType StepType = ETCGEffectStepType::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "2. Target")
	ETCGEffectTargetMode TargetMode = ETCGEffectTargetMode::None;

	/**
	 * Authored step index of the SelectTarget declaration whose locked cards this
	 * step consumes when TargetMode is SelectedTarget. Leave at -1 only for an
	 * unambiguous legacy one-target effect. Effects with multiple target
	 * declarations must bind every SelectedTarget consumer explicitly.
	 */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "2. Target",
		meta = (EditCondition = "TargetMode == ETCGEffectTargetMode::SelectedTarget", EditConditionHides, ClampMin = "-1", UIMin = "-1"))
	int32 SelectedTargetStepIndex = INDEX_NONE;

	/**
	 * Optional second authored target declaration consumed by a two-target
	 * resolution primitive. This is deliberately separate from
	 * SelectedTargetStepIndex so effects such as "attach the first target to the
	 * second target" never infer one identity from a mutable global selection
	 * list. Leave at -1 for ordinary one-target steps.
	 */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "2. Target",
		meta = (EditCondition = "StepType == ETCGEffectStepType::AttachSelectedGraveyardCardToSelectedUnitMaterial || StepType == ETCGEffectStepType::PlaySelectedCardOnSelectedUnit", EditConditionHides, ClampMin = "-1", UIMin = "-1"))
	int32 SecondarySelectedTargetStepIndex = INDEX_NONE;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "3. Value")
	int32 Value = 0;

	/** Damage dealt by the Burn status each tick. Value remains its duration in turns. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "3. Value",
		meta = (EditCondition = "StepType == ETCGEffectStepType::ApplyBurn", EditConditionHides, ClampMin = "1", UIMin = "1"))
	int32 BurnDamagePerTick = 1;

	/** Added to a dynamically resolved ValueMode result (for example, Essence count + 1). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "3. Value")
	int32 ValueOffset = 0;

	/** Threshold used by FixedIfCardsMatchingTargetFilterAtLeast. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "3. Value", meta = (ClampMin = "0", UIMin = "0"))
	int32 MinimumMatchingCardCount = 0;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "3. Value",
		meta = (EditCondition = "StepType == ETCGEffectStepType::ModifyAttack || StepType == ETCGEffectStepType::ModifyDefense || StepType == ETCGEffectStepType::ModifyAttackUntilBattleEnd || StepType == ETCGEffectStepType::SendTopDeckCardsToGraveyard", EditConditionHides))
	ETCGEffectValueMode ValueMode = ETCGEffectValueMode::Fixed;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "4. Choice",
		meta = (EditCondition = "StepType != ETCGEffectStepType::None && StepType != ETCGEffectStepType::Then && StepType != ETCGEffectStepType::AndAlso", EditConditionHides))
	ETCGEffectSelectionMode SelectionMode = ETCGEffectSelectionMode::Automatic;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Choice")
	ETCGEffectChoicePlayer ChoicePlayer = ETCGEffectChoicePlayer::Controller;

	/** Minimum number of selected cards that must satisfy TargetFilter. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Choice", meta = (ClampMin = "0", UIMin = "0"))
	int32 RequiredFilteredSelectionCount = 0;

	/** Allows this individual choice step to be declined while the chain continues. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Choice")
	bool bCanDecline = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "5. Chain")
	bool bRequiresPreviousStepSuccess = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "5. Chain",
		meta = (EditCondition = "StepType == ETCGEffectStepType::DetachMaterials || StepType == ETCGEffectStepType::MoveGraveyardCardToBottomDeck || StepType == ETCGEffectStepType::MoveSelectedTargetsToBottomDeck", EditConditionHides))
	bool bAllowPartialSuccess = false;

	/** An authored occupied-play effect may explicitly bypass the increasing-Cost rule. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "5. Chain",
		meta = (EditCondition = "StepType == ETCGEffectStepType::PlaySourceOnSelectedUnit || StepType == ETCGEffectStepType::PlaySelectedCardOnSelectedUnit || StepType == ETCGEffectStepType::PlayHandCardOnUnit || StepType == ETCGEffectStepType::PlayGraveyardCardOnUnit", EditConditionHides))
	bool bIgnorePlacementCostRestriction = false;

	/** An authored occupied-play effect may explicitly bypass the same-element rule. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "5. Chain",
		meta = (EditCondition = "StepType == ETCGEffectStepType::PlaySourceOnSelectedUnit || StepType == ETCGEffectStepType::PlaySelectedCardOnSelectedUnit || StepType == ETCGEffectStepType::PlayHandCardOnUnit || StepType == ETCGEffectStepType::PlayGraveyardCardOnUnit", EditConditionHides))
	bool bIgnorePlacementElementRestriction = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "6. Filter")
	FTCGEffectTargetFilter TargetFilter;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "7. Secondary Filter")
	FTCGEffectTargetFilter SecondaryTargetFilter;

	/**
	 * When this step happens. Formal targets and costs execute while constructing
	 * the chain link; only Resolution steps execute while the chain resolves.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "0. Timing")
	ETCGEffectStepTiming Timing = ETCGEffectStepTiming::Resolution;

	/**
	 * Formal targets normally have to remain legal when the link resolves. Disable
	 * this only when that declared card is itself consumed as an activation cost.
	 */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "0. Timing",
		meta = (EditCondition = "Timing == ETCGEffectStepTiming::ActivationTarget", EditConditionHides))
	bool bRevalidateTargetAtResolution = true;

	/**
	 * A Resolution SelectTarget may depend on an earlier resolution step creating
	 * its candidates (for example, discard a card, then choose a card from the
	 * graveyard). Such a target cannot be proven against the pre-activation state;
	 * the ordered resource preflight validates the sequence and the live picker
	 * validates the actual candidates when resolution reaches this step.
	 */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "0. Timing",
		meta = (EditCondition = "Timing == ETCGEffectStepTiming::Resolution && StepType == ETCGEffectStepType::SelectTarget", EditConditionHides))
	bool bDeferTargetAvailabilityUntilResolution = false;

	/** Lets a play-to-zone step use legal same-element, strictly-higher-Cost overlays. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "5. Chain")
	bool bAllowOccupiedPlayZones = false;

	/** Plays a selected opponent-owned card under the effect controller, then restores its owner when it leaves play. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "5. Chain")
	bool bTransferControlToEffectController = false;

	/** A DestroyUnit step succeeds only if its target actually reaches the graveyard. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "5. Chain")
	bool bRequireActualDestruction = false;
};

USTRUCT(BlueprintType)
struct FTCGCardEffectRef
{
	GENERATED_BODY()

public:
	/** Optional player-facing effect title. Leave empty for cards that print only rules text. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "0. Presentation")
	FText DisplayName;

	/** Rules text for this exact effect. This remains the authoritative player-facing copy. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "0. Presentation", meta = (MultiLine = "true"))
	FText RulesText;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "1. Trigger")
	ETCGEffectTrigger Trigger = ETCGEffectTrigger::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "2. Legacy")
	FName EffectId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "3. Steps")
	TArray<FTCGEffectStep> Steps;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bOptional = false;

	/**
	 * Resolves a mandatory, deterministic self-stat response immediately when its
	 * trigger is witnessed. It never becomes a chain link, cannot be answered by
	 * effect-activation responses, and emits no activation presentation.
	 *
	 * The runtime deliberately accepts only resolution-only, automatic,
	 * fixed-value self-stat steps supported by the witnessed trigger. Malformed
	 * authored passives are rejected instead of silently falling back to the chain.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bResolveImmediatelyAsPassive = false;

	/**
	 * Presentation-only passive styling for triggered effects that still use the
	 * ordinary chain (for example, a passive that asks its controller to choose
	 * targets). Unlike bResolveImmediatelyAsPassive, this never changes runtime
	 * resolution behavior.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bDisplayAsPassive = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	ETCGEffectPhaseRequirement PhaseRequirement = ETCGEffectPhaseRequirement::Any;

	/** Limits manually activated effects such as discard-then-draw to one use each turn. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bOncePerTurn = false;

	/** Creates at most one chain link for this authored effect from one simultaneous gameplay event. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bOncePerEvent = false;

	/** End-Phase gate used by deferred battle-destruction effects. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bRequireSourceDestroyedByBattleThisRound = false;

	/** Condition gate for effects that count the controller's cards sent from their field this round. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing", meta = (ClampMin = "0", UIMin = "0"))
	int32 MinimumControllerFieldCardsSentToGraveyardThisRound = 0;

	/** Condition gate for field cards sent specifically during the current Battle Phase. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing", meta = (ClampMin = "0", UIMin = "0"))
	int32 MinimumControllerFieldCardsSentToGraveyardDuringBattle = 0;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "4. Timing",
		meta = (EditCondition = "Trigger == ETCGEffectTrigger::OnAnyCardSentFromDeckToGraveyard || Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyard || Trigger == ETCGEffectTrigger::OnAnyCardSentFromBoardToGraveyardByCardEffect || Trigger == ETCGEffectTrigger::OnAnyUnitSentFromBoardToGraveyard || Trigger == ETCGEffectTrigger::OnAnyUnitDestroyedByBattle", EditConditionHides))
	ETCGGlobalDeckEventScope GlobalDeckEventScope = ETCGGlobalDeckEventScope::AnyPlayer;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "5. Trigger Filter")
	FTCGEffectTargetFilter TriggerFilter;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "6. Source Filter")
	bool bUseSourceFilter = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "6. Source Filter",
		meta = (EditCondition = "bUseSourceFilter", EditConditionHides))
	FTCGEffectTargetFilter SourceFilter;

	/** Controller-turn-end condition: at least one Unit was destroyed during this action turn. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "4. Timing")
	bool bRequireUnitDestroyedThisActionTurn = false;
};

/** Runtime data for the one non-stacking Burn status on an active Unit. */
USTRUCT(BlueprintType)
struct FTCGBurnStack
{
	GENERATED_BODY()

public:
	/** Printed damage of Burn before continuous Burn modifiers. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 AuthoredDamagePerTick = 0;

	/** Damage dealt by Burn on each eligible end step. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 DamagePerTick = 0;

	/** Eligible end steps remaining before Burn expires. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 RemainingTurns = 0;

	/** Action-turn serial in which Burn was applied; retained for public timing context. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 AppliedActionTurnSerial = INDEX_NONE;

	/** Last end-step serial consumed by Burn; guards retry/resume re-entry. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 LastTickActionTurnSerial = INDEX_NONE;

	/** Active Unit that applied this Burn status, when one exists. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	FGuid SourceUnitCardInstanceId;

	/** Controller snapshot retained for presentation/rules attribution. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 SourceControllerPlayerIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FTCGCardInstance
{
	GENERATED_BODY()

public:
	// Every constructed card instance intentionally receives a different GUID, so Unreal's
	// deterministic member-initialization audit cannot compare this property across samples.
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card", meta = (IgnoreForMemberInitializationTest))
	FGuid CardInstanceId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	FName CardDefinitionId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 OwnerPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	ETCGCardLocation Location = ETCGCardLocation::None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 LocationIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	FName ZoneId = NAME_None;

	/** Most recent field zone, retained after death so adjacency triggers know the former lane. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	FName LastBoardZoneId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Stack")
	FGuid StackId;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Stack")
	int32 StackIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	ETCGCardElement Element = ETCGCardElement::Fire;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 BaseAttack = 0;

	/** Printed DEF after resolving the backward-compatible card-definition fallback. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 BaseDefense = 0;

	/** Remaining DEF. Damage persists across End Phases until healed or the Unit leaves play. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 CurrentDefense = 0;

	/** Snapshot of the card definition's printed placement Cost. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 Cost = 0;

	/**
	 * Monotonic action-turn serial captured when this card is played onto the field.
	 * Board-to-Board movement preserves the serial; a fresh off-field play replaces it.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Attack", meta = (ClampMin = "0"))
	int32 EnteredFieldActionTurnSerial = 0;

	/** Runtime-granted exception to the ordinary cannot-attack-the-turn-played rule. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Attack")
	bool bGrantedCanAttackTurnPlayed = false;

	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card")
	int32 AttackModifier = 0;

	/** Compatibility array containing at most one active Burn status. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	TArray<FTCGBurnStack> BurnStacks;

	/** Monotonic per-field-stay signal, incremented once when Burn ticks. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 BurnTickSerial = 0;

	/** Monotonic lifecycle signal incremented for every successful Burn application. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 BurnAppliedSerial = 0;

	/** Damage dealt by the most recent Burn tick event on this Unit. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 LastBurnTickDamage = 0;

	/** Compatibility summary: remaining duration of the active Burn status. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 BurnRemainingTurns = 0;

	/** Compatibility summary: damage of the active Burn status. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 BurnDamagePerTick = 0;

	/** Compatibility summary: most recent Burn application serial. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 BurnAppliedPlacementStepIndex = INDEX_NONE;

	/** Live continuous DEF supplied by passive effects such as Blazebound Bastion. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Stats")
	int32 ContinuousDefenseModifier = 0;

	/**
	 * Runtime-granted On Death curse. When this Unit dies, its adjacent allied
	 * Units receive Burn for this many placement-turn ends.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 GrantedBurnAdjacentAlliesOnDeathTurns = 0;

	/** Monotonic card-instance cue incremented for every successful Deathmark application. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 DeathmarkAppliedSerial = 0;

	/** Monotonic card-instance cue incremented exactly once when Deathmark is consumed. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 DeathmarkActivatedSerial = 0;

	/** Persistent maximum-DEF adjustment, analogous to AttackModifier. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Stats")
	int32 DefenseModifier = 0;

	/** True while this active card carries the one non-stacking CURSE status. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	bool bCursed = false;

	/** Snapshot retained after movement so destruction triggers can test the pre-death CURSE. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	bool bWasCursedWhenDestroyed = false;

	/** Monotonic lifecycle cue incremented whenever CURSE is successfully applied. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 CurseAppliedSerial = 0;

	/** Monotonic lifecycle cue incremented when CURSE is consumed by destruction. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status", meta = (ClampMin = "0"))
	int32 CurseActivatedSerial = 0;

	/** Runtime-granted Deathwatch ATK increase, applied once for every later Unit destruction. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 GrantedDeathwatchAttackBonus = 0;

	/** Runtime-granted Deathwatch DEF increase, applied once for every later Unit destruction. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Status")
	int32 GrantedDeathwatchDefenseBonus = 0;

	/** Original pile owner retained only while an opponent's card is temporarily controlled on the field. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Control")
	int32 OriginalOwnerPlayerIndex = INDEX_NONE;

	/** Restores OriginalOwnerPlayerIndex when this temporarily controlled card leaves the field. */
	UPROPERTY(BlueprintReadOnly, Category = "TCG|Card|Control")
	bool bReturnToOriginalOwnerWhenLeavingField = false;

	FTCGCardInstance()
	{
		CardInstanceId = FGuid::NewGuid();
		StackId.Invalidate();
	}
};
