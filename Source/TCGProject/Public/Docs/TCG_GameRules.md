# TCG Project - Core Game Rules

## Game Identity

This is an original unit-only TCG.

There are no life points.

There are no spell cards.

There are no artifact cards.

All playable cards are Unit cards.

## Player-Facing Rules Vocabulary

The following terms are authoritative in rules text, card text, prompts, and the duel log.

* **Card** means one physical card, regardless of its current location.
* **Unit** means one active stack in a field zone. A Unit may contain only its active card, or its active card plus one or more Essence cards.
* **Active card** means the top card of a Unit. It supplies the Unit's name, element, base ATK, base DEF, and active characteristics.
* **Essence** means a card beneath a Unit's active card. Essence cards belong to that Unit but do not count as separate Units.
* **Stack** means the complete Unit: its active card and all Essence beneath it. A Unit with no Essence is still a one-card stack.
* **Field** means all field zones and Units controlled by a player. Player-facing text uses *field*, not *board*.
* **Zone** means one of a player's four field spaces, arranged in one row.
* **Banishment** means the out-of-play card location. To move a card there is to **banish** it.

The core movement verbs have distinct meanings:

* **Play** means move a card to a field zone as that Unit's active card. Playing to an empty zone creates a new Unit. A legal overlay play to an occupied zone makes the played card active and turns the previous active card into Essence.
* **Overlay** means play a card onto an existing Unit. Unless an effect explicitly bypasses a restriction, a normal overlay must have the same element as that Unit's active card and a strictly higher printed Cost.
* **Attach as Essence** means put a card beneath a Unit without making that card active. Attaching is not playing the card.
* **Detach** means remove an Essence card from beneath a Unit. Unless an effect states another destination, detached Essence is sent to its owner's graveyard. Detaching is not destruction, but it does count as that card being sent to its graveyard.

Rules and card text use **Unit** when referring to the active in-play stack and **card** when referring to a particular physical card in any location. The phrase **this Unit** refers to the Unit containing the effect's source card. The phrase **this card** refers only to that physical source card.

A **card on the field** includes either an active card or an Essence card. A **Unit on the field** means one complete stack and uses only its active card's element unless an effect explicitly inspects its Essence. For example, "for each Water card on the field" counts Water Essence, while "for each Water Unit on the field" counts only Units whose active card is Water.

A card's **owner** is the player whose deck contained that card when the match began. A Unit's **controller** is the player whose field contains it. Essence is controlled by the controller of its Unit, even if another player owns that Essence. Cards return to their owner's hand, deck, graveyard, or banishment unless an effect explicitly says otherwise.

Unqualified scope is not assumed in card text. **A Unit you control** means one of your Units. **An opposing Unit** means a Unit your opponent controls. **All Units** means Units controlled by both players. Effects that apply only to one player's field must say so.

An instruction to **play in an empty zone** requires an empty destination. An instruction that explicitly plays a card onto a Unit uses the overlay rules instead. An effect that puts a card beneath a Unit without making it active must explicitly say to attach it as Essence.

## Rules-Text Conventions

Player-facing rules text follows these conventions:

* Use **target**, not *choose*, when an effect selects a card or Unit that must remain legal through resolution.
* Use **may** for every optional action or effect. Mandatory effects do not use *may*.
* Use **then** when a later clause is required. Every requirement of that later clause must already be satisfiable for the effect to activate, and the later clause resolves after the earlier clause.
* Use **and also** to begin an independent optional continuation. Its requirements do not prevent the earlier clause from activating. When the continuation is reached, resolve it only when all of its requirements are satisfiable; otherwise skip the complete continuation without asking the player to make an impossible choice.
* Use **If you do** when a later result additionally requires the preceding cost or action to succeed.
* Use **send** for ordinary movement to the graveyard, **discard** only for movement from hand to graveyard, **destroy** only for destruction, and **put** for deck ordering.
* Use **attach** and **detach** only for Essence.
* Use **ATK**, including **base ATK**, **current ATK**, and **final ATK**, and use **DEF**, including **base DEF** and **current DEF**. Do not use *Attack* or *Defense* as a stat name.
* Use **opposing Unit** for a Unit the opponent controls. Use **the opposing Unit in this Unit's column** for the Unit in the exact opposing zone: the opponent's same rank and mirrored column.
* Use numerals for mechanical quantities, such as *1 card*, *2 Essence*, and *+1 ATK*.
* If an exact number of cards or targets is required, the full number must be available. Text uses **up to** when fewer are allowed.
* Capitalize defined card characteristics and phase names, such as **Water**, **Dark**, **Unit**, **Essence**, **Draw Phase**, and **Main Phase**. Use sentence case for ordinary locations such as *deck*, *hand*, *graveyard*, *banishment*, *field*, and *zone*.

Each printed effect uses concise rules text with uppercase keyword headings. Independent effects are separated by one blank line. Raw trigger enum names and internal effect IDs are never player-facing.

Example:

> **Tide Reading**
>
> When this Unit is played, send the top card of your deck to your graveyard. Then, you may put 1 card from your graveyard on the bottom of your deck.
>
> **Drowned Return**
>
> When this card is sent from your deck to your graveyard, you may play it in an empty zone.

## Deck Construction

A legal Main Deck contains exactly 30 cards.

Each loadout also contains an **Extra Deck** of exactly 3 cards. Extra Deck
cards are not shuffled into the Main Deck. Any authored card may be placed in
the Extra Deck, regardless of its element or Cost.

Cards with printed Cost 4 or higher are Extra Deck-only. A loadout is invalid
if a Cost 4 or higher card appears in its Main Deck. Cards with printed Cost 3
or lower may be placed in either deck, subject to the other construction rules.

A loadout may contain up to three copies of a given card across its Main Deck
and Extra Deck combined. Copies share the same
`CardDefinitionId`, but every physical copy receives its own `CardInstanceId`.

`/Game/Data` is the complete card-definition catalog and contains one authored
asset for each `CardDefinitionId`. A saved deck may mix elements and references
those definitions by card ID. The authority rejects a saved deck unless it has
exactly 30 Main Deck cards, exactly 3 Extra Deck cards, no more than three
combined copies of any definition, and no Cost 4 or higher cards in the Main
Deck.

The match remains in its startup state until a player selects **Play** and
submits a valid locally saved deck. For the current prototype, that one saved
loadout is used for both player seats, including the authoritative test AI in a
single-player match. The authority then creates and shuffles both physical Main
Decks independently before the opening draw, using a fresh private random seed
for each deck and each new match.

## Lose Condition

A player begins the match with **3 Ward**.

At the end of each player's turn, after end-of-turn statuses and their resulting choices have resolved, the opposing player's field is checked. A player cannot be checked until they have completed at least one action turn of their own, so Player 1 cannot lose Ward at the end of Player 0's opening turn. If the eligible opposing player has no Units on their field, they lose 1 Ward.

Whenever a player loses 1 Ward, they permanently gain +1 maximum Aether and immediately gain +1 current Aether. On a nonlethal Ward loss, that player then chooses 1 card from their Extra Deck and adds it to their hand; the Main Deck is not drawn from. The current increase preserves any existing overcharge and the maximum increase remains part of every future turn-start grant. For example, 4/1 becomes 5/2 when that player's Ward breaks. The third Ward loss still grants the Aether increases before the match ends, but does not open a reward choice because the game is already over.

A player loses the match when their Ward reaches 0. An empty field does not otherwise end the match immediately during an attack or effect.

Only the opponent of the player who just ended their turn is checked. If both fields are empty, this does not produce a draw; only that opposing player loses 1 Ward.

The match does not end because a player has no cards in hand or deck.

Having no legal card play does not skip a turn. A player may still attack or use a legal effect, and may select **End Turn** whenever no unresolved action or rules choice prevents it.

## Match Length

Matches have no round limit. Turns continue until a player's Ward reaches 0.

## Starting Hand

At the start of the match, both players draw their starting hand.

The current ruleset fixes the starting hand at 4 cards.

The starting-hand draw is the first round's single Draw Phase.

After both starting hands are drawn, each player gets exactly one mulligan before the DUEL cue and the first Main Phase. Each player privately selects any number of cards from their own starting hand, including zero, then confirms that choice.

The match waits until both players have confirmed. A player who confirms early cannot change their selection and sees only that the other player is still deciding; neither player's selected card identities are revealed to the opponent.

After both players confirm, each selected card is put on the bottom of its owner's deck and that player draws the same number of replacement cards. Selecting zero cards keeps the starting hand unchanged. Replacement cards cannot be mulliganed again.

All mulligan movements and replacement draws finish before the DUEL cue and before either player can take the first action turn.

Every action turn begins by granting its active player Aether equal to their current maximum, then that player draws 1 card. The draw and its animation finish before that player may act.

After one player selects **End Turn**, the other player's action turn begins with that player's draw. If a deck is empty, the draw step still completes and play continues without drawing a card.

## Round Structure

The match is played in rounds.

A round is one full cycle containing one open action turn for Player 0 and one open action turn for Player 1.

A round contains:

* Draw Phase
* Main Phase
* End Phase

During the Main Phase, each player receives one action turn. The active player may play cards, activate effects, and declare attacks in any order, repeating those actions while they remain legal.

There is no separate Battle Phase. If no player loses during the End Phase, the match proceeds to the next round.

## Main Phase

During the Main Phase, players alternate action turns.

An action turn begins with a 1-card draw. After that draw resolves, its player may play any number of affordable cards, declare legal attacks, and activate legal Main-Phase effects in any order. Playing a card or resolving an attack does not end the turn.

The player ends the turn explicitly with the **End Turn** button. An unresolved attack, effect chain, or required player choice must finish before the turn can end.

## Aether

**Aether** is the resource paid to play cards normally from hand. Playing to an empty zone costs Aether equal to the played card's printed Cost. A normal overlay costs the difference between the played card's Cost and the active card's Cost. The payment commits with the successful play; a rejected play spends nothing.

Each player's progression is independent and counts only that player's own action turns:

* First action turn: maximum becomes 1, then gain 1 current Aether.
* Second action turn: maximum becomes 2, then gain 2 current Aether.
* Third and every later action turn: base maximum is 3, then gain 3 current Aether.

Every Ward that player has lost permanently adds +1 to this base maximum. A player on their third or later action turn who has lost one Ward therefore gains 4 Aether at each turn start instead of 3.

Turn-start Aether is additive: it never erases unspent or effect-granted current Aether. For example, `1/3` becomes `4/3` at turn start. If a Ward loss has raised the maximum to 4, `0/4` becomes `4/4`, while `2/4` becomes `6/4`. Effects may also grant current Aether without raising Maximum, and that overcharge carries forward in the same way.

The active player may make as many normal plays as their current Aether and legal destinations allow. Each successful play spends its own Aether cost; any remaining Aether may pay for another play during that same action turn.

An effect that plays a card does not pay Aether unless that effect explicitly instructs the player to pay it.

Card text must distinguish **round** from **action turn**. **Once per round** resets at the start of each Draw Phase. **Once during each of your turns** can be used only during each individual action turn.

By default, Player 0 takes the first action turn of the round.

The turn order is:

* Action Turn 1: Player 0 gains their turn-start Aether, draws 1 card, takes legal actions in any order, then selects **End Turn**.
* Action Turn 2: Player 1 gains their turn-start Aether, draws 1 card, takes legal actions in any order, then selects **End Turn**.

After Player 1 ends their action turn, the Main Phase ends and the round enters the End Phase.

If a player has no legal play or attack, they still end the turn explicitly.

**Burn** applies one non-stacking status that deals 1 damage to a Unit's current
DEF at the end of every action turn for 2 turns by default. It resolves at both
players' End Phases, regardless of which player owns the **Burning** Unit. **Burn**
applied during a turn begins ticking at that turn's End Phase. After each tick,
its remaining duration is reduced by 1. A Unit reduced to 0 DEF is destroyed
through the normal destruction and **ON DEATH** process.

A Unit cannot have more than one active **Burn** status. Applying **Burn** to an
already **Burning** Unit does not add another status or increase its damage.
Instead, the application refreshes the existing status to 2 turns remaining.

Galecall Archivist has two separate passive effects. First, when an enemy Unit
is played, Galecall applies **BURN** to that Unit and **HEAL (1)** to itself.
Second, while Galecall Archivist is the active card of a Unit, its controller's
**Burn** deals 2 damage per tick instead of its normal 1. This is a live
replacement, not a bonus: controlling multiple active copies still produces 2
damage. A Galecall that is only Essence does not grant the replacement, and the
replacement stops when no Galecall Archivist remains active.

Damage from battles, **Burn**, and card effects reduces a Unit's current DEF and
persists across action turns and End Phases. Current DEF is not automatically
restored at the end of a turn. It changes only through damage, healing, explicit
stat effects, or the Unit leaving the field.

Cinderwake Martyr's passive responds whenever an enemy Unit deals damage to it,
including lethal damage. The enemy Unit that dealt the damage receives **Burn**
if it remains a legal Unit when the passive resolves.

Cinderwake Salvager's On Play effect is optional. When accepted, it discards
before its graveyard choice is made. The discarded card is therefore in the
graveyard and may be the card returned to hand. When Cinderwake Salvager dies,
its controller Burns a Unit, then gains 1 current Aether only if that Burn
succeeds. This gain never increases maximum Aether and may overcharge current
Aether above the maximum, such as `4/3`.

When Gravegate Rekindler dies, its controller chooses an affordable Fire Unit
in their graveyard, including Gravegate Rekindler itself, pay that Unit's current
Aether cost, and play it into an empty zone. This is a normal play, including the
played Unit's On Play effects.

Tideglass Courier is a Fire Cost 4, 6 ATK / 6 DEF Extra Deck Unit. When it is
played, it destroys every Burning Unit on both fields. A Unit is Burning when
its active card has an active Burn status. All eligible Units are destroyed as
one simultaneous event.

Necropolis Sovereign is a Dark Cost 4, 8 ATK / 8 DEF Extra Deck Unit. On Play,
it draws 2 cards, then discards 1. On Death, its controller puts 3 cards from
their graveyard on the bottom of their deck, then draws 1 card.

The authored Dark card pool includes effects that use discards, graveyard
returns, paid graveyard plays, and permanent ATK/DEF changes. Gaining Aether
adds current Aether only: it restores missing current Aether first and can
overcharge above the unchanged maximum (for example, from `3/3` to `4/3`).

**Heal (X)** restores `X` current DEF up to, but never above, that Unit's printed
base DEF. Damage and healing may target either player's active Unit when the card text
permits it.

Printed stat changes use the compact `ATK/DEF` order. `Give +1/+0` grants 1 ATK,
`Give +0/+1` grants 1 DEF, and `Give +1/+1` grants both. Hoverable keywords and
trigger badges provide their definitions in the card preview.

Printed timing labels use an uppercase label followed by a colon, such as
`ON PLAY: Effect` and `PASSIVE: Effect`. **Taunt** is a standalone keyword, so a
card with Taunt displays `Taunt.` without a `PASSIVE:` label.

Adjacent allied cards occupy immediately neighboring zones in the same four-zone
row. For an On Death effect targeting an adjacent enemy, the destroyed card's
former zone faces the opponent's mirrored zone, and that facing zone plus its
immediate left and right neighbors are adjacent enemy zones.

The match checks win/loss conditions during the End Phase after both action turns.

## Field Zones and Placement Choice

Each player has 4 field zones arranged in one row.

During an action turn, the active player may use any legal field zone.

Cards do not need to be played in field-zone order.

A player may play in Field Zone 3 before Field Zone 1.

A player may play in Field Zone 4 before Field Zone 2.

The default rule is free zone choice, not ordered zone choice.

## Empty-Zone and Overlay Placement

During an action turn, the active player may play an affordable card from their hand into any empty field zone they control, then continue acting while another legal action remains.

Printed Cost does not create a Cost ladder or change which empty zone a card may use. A normal hand play is legal only when the active player has at least that much Aether, and the successful play spends that amount.

Element does not restrict empty-zone placement. A card of any element may be played into any empty zone that player controls.

The active player may instead overlay a card from their hand onto a Unit they control. A normal overlay is legal only when:

* the played card has the same element as the Unit's current active card; and
* the played card's printed Cost is strictly higher than the current active card's printed Cost.

The Costs do not need to be consecutive. Cost 2 may overlay Cost 1, Cost 3 may overlay Cost 1, and Cost 3 may overlay Cost 2. Cost 3 cannot normally overlay Cost 3 because equal Cost is not higher.

The active card pays part of the incoming card's Cost. The Aether cost of a normal overlay is:

> incoming card's printed Cost - current active card's printed Cost

Therefore, Cost 2 on Cost 1 costs 1 Aether, Cost 3 on Cost 1 costs 2 Aether, and Cost 3 on Cost 2 costs 1 Aether. Only the current active card's Cost is subtracted; the Costs of deeper Essence are not added together.

On a successful overlay, the incoming card becomes the active card of the same Unit. The former active card and every card already below it remain in their existing order as Essence.

An effect that plays a card onto a Unit follows the same-element and strictly-higher-Cost restrictions by default, but pays no Aether unless the effect says otherwise. An effect may explicitly bypass the element restriction, the Cost restriction, or both. A Cost 3 card may overlay another Cost 3 card only through an effect that explicitly bypasses the Cost restriction.

Only an effect that explicitly says **attach as Essence** may add a card beneath an existing Unit. The attached card does not become active, and the attachment is not a play.

Example:

* Player 0 controls a Cost 1 Fire Unit in Field Zone 1 and has three empty zones.
* Player 0 may play any affordable card, regardless of element, into any of those three empty zones for its full printed Cost.
* Player 0 may instead play a Cost 3 Fire card onto Field Zone 1 for 2 Aether.
* Player 0 cannot normally play a Cost 3 Water card there because its element differs, nor a Cost 1 Fire card because its Cost is not higher.
* An effect may still attach a card as Essence beneath that Unit when the effect's attachment requirements are satisfied; attachment does not make the attached card active or retrigger On Play effects.

## Action Turn Completion

Playing a card, attacking, and activating an effect do not automatically end the action turn.

The active player selects **End Turn** when they are finished. They may do this even when other optional legal actions remain.

After both players have ended one action turn, the round proceeds to the End Phase.

## Card Elements

Each card has one element:

* Fire
* Wind
* Earth
* Water
* Light
* Dark

## Card Stats

Cards have ATK and DEF.

Base ATK is the card's printed attack value. A Unit's final ATK determines how much battle damage it deals when it attacks or retaliates.

Base DEF is the card's printed durability. When a card becomes the active card of a Unit on the field, its current DEF starts at its base DEF.

Battle damage reduces current DEF without changing base DEF. Reduced current DEF
persists between attacks, action turns, and End Phases, so damage from multiple
attacks and effects can combine to destroy a Unit. Current DEF is restored only
by healing or another explicit effect.

## Field Units and Essence

A single active card in a field zone counts as one Unit.

A stack containing an active card and Essence also counts as one Unit.

Only the top card supplies the Unit's active identity, base ATK, and base DEF.

Every card beneath the active card is Essence.

Essence contributes to the active Unit but does not count as a separate Unit on the field.

For win/loss checks, one stack in a field zone counts as one Unit.

## Unit Stacks and Essence Attachment

Every card played into an empty zone creates a new one-card Unit stack. Printed Cost and element do not change which empty zone it may use.

A legal overlay adds the incoming card to the top of an existing Unit stack. The incoming card becomes active, and the former active card becomes the highest Essence. Chained overlays preserve every lower card in order.

An explicit **attach as Essence** instruction remains different from an overlay. Attachment inserts the card beneath the active card, preserves the active card's identity, and does not count as playing the attached card. Attachment follows only the requirements written in its effect and does not use the normal overlay Cost or element rules unless the effect says it does.

## Essence, ATK, and DEF

Essence grants no inherent ATK or DEF bonus.

A Unit's final ATK is its active card's base ATK plus or minus applicable effect modifiers. An effect may explicitly gain or lose ATK based on the amount of Essence attached to a Unit, but that change comes from the effect rather than the core rules.

A Unit's current DEF is the active card's remaining DEF. Damage to current DEF
does not reduce base DEF and persists across End Phases. It remains until the
Unit is healed, another explicit effect changes it, or the Unit leaves the field.

Example:

* The active card has 3 base ATK and 5 base DEF.
* The Unit has 2 Essence.
* No effect modifies that Unit's ATK or DEF.
* Its final ATK is 3, and its current DEF is 5 before it takes damage.

## Stack Leaving the Field

A stack is treated as one Unit.

If a Unit's active card leaves the field, its entire stack leaves the field with it.

Examples:

* If the active card is sent to the graveyard, all its Essence is also sent to its owners' graveyards.
* If the active card is banished, all its Essence is also banished.
* If the active card's current DEF is reduced to 0 or less in battle, it is destroyed and the whole stack is sent to its owners' graveyards.

Essence does not remain on the field after the active card leaves.

Cards in the same stack may have different owners. Each card moves to the appropriate destination belonging to its owner unless an effect explicitly states otherwise.

## Attacking During an Action Turn

There is no separate Battle Phase. During their action turn, the active player may click one of their Units that is able to attack. Every Unit able to attack is highlighted while its controller may act.

After an attacker is selected, every legal opposing target is highlighted. The player clicks one highlighted target to declare the attack. Selecting the attacker again cancels that selection without consuming its attack.

An attack and all resulting movement, damage, effects, and required choices finish before another action may begin. Afterward, the same player may attack with another ready Unit, play a card, activate an effect, or end the turn.

By default, each Unit may attack once during each of its controller's action turns. An effect may explicitly allow an additional attack.

### Newly Played Units

A Unit cannot attack during the action turn in which its current active card was played. This applies both to a new Unit played into an empty zone and to a new active card played by overlay.

That Unit becomes ready to attack at the start of its controller's next action turn. An effect may explicitly allow a Unit to attack during the turn it is played.

### Legal Attack Targets

Every active opposing Unit on the field is a legal attack target, regardless of its zone or distance from the attacker. After selecting an attacker, the player may choose any highlighted opposing Unit.

**Taunt** is an exception to free attack targeting. A Taunt Unit affects enemy
Units in the directly opposing column and the immediately adjacent columns. If
one or more Taunt Units affect an attacker, that attacker must target one of
those applicable Taunt Units. When several apply, the attacking player may
choose any of them. An attacker outside a Taunt Unit's three-column reach
remains free to target any opposing Unit.

### Battle Damage

* The attacking Unit deals battle damage equal to its final ATK to the attacked Unit. Subtract that amount from the attacked Unit's current DEF.
* At the same time, the attacked Unit retaliates by dealing battle damage equal to its final ATK to the attacking Unit. Subtract that amount from the attacking Unit's current DEF. An effect can explicitly prevent this retaliation.
* Both damage amounts are determined after applicable pre-damage effects resolve, then applied simultaneously. A Unit still deals its already determined damage even if the same battle reduces its own current DEF to 0 or less.
* After both damage amounts are applied, each Unit with current DEF reduced to 0 or less is destroyed unless that destruction is prevented or replaced, and each destroyed Unit's whole stack is sent to its owners' graveyards. Both Units can be destroyed by the same battle. Under the current prevention rule, a Unit whose battle destruction is prevented remains at 1 current DEF.
* Each Unit with current DEF remaining stays on the field with that reduced
  current DEF. Damage from a later attack or effect is subtracted from the
  already reduced value, even during a later action turn.
* Preventing retaliation stops only the attacked Unit's damage to the attacker unless the effect also says that it prevents the attacker's battle damage.

Example:

* A Unit with 1 final ATK and 2 current DEF attacks a Unit with 1 final ATK and 2 current DEF.
* Each Unit deals 1 battle damage to the other simultaneously.
* Both Units remain on the field with 1 current DEF.
* If neither Unit is healed, each remains at 1 current DEF after the End Phase.

For another example, a Unit with 3 final ATK attacks a Unit with 4 current DEF.
The defender remains with 1 current DEF. If another Unit deals at least 1 damage
before it is healed, it is destroyed. Ending the turn does not restore its DEF.

Win/loss conditions are checked in the End Phase after both players have ended their action turns.

## Attack Effect Timing

When a Unit declares an attack, effects that trigger when that Unit attacks can be added to the chain.

If the attacked Unit has effects that trigger when it is attacked, those effects can be added after the attacker's effects.

Example:

* Player 0 Field Zone 1 Unit declares an attack.
* That Unit has an effect that triggers when it attacks, so it can be added as Chain 1.
* The targeted Unit has an effect that triggers when it is attacked, so it can be added as Chain 2.
* The chain resolves backward before battle damage if the effect timing says it should resolve before damage.
* If a resolving effect prevents retaliation, the targeted Unit deals no battle damage back during this battle.

Retaliation prevention is authored as an attacking Unit's **On Attack** effect and applies only to that battle declaration.

## Stack Visual Rule

When a Unit has Essence, its active card covers about 75% of the Essence card directly beneath it.

Each lower card remains tucked slightly beneath the card above it. The bottom part of every lower card should remain visible because that area shows the Essence card's effect text.

## Inherited Effects

The active Unit inherits eligible effects printed on its Essence. Essence contributes passives and other eligible triggers to the complete Unit but does not count as a separate Unit on the field.

The physical Essence card remains the source of its inherited effect. Rules text that says **this Unit** refers to the current active card and complete stack, while **this card** still refers only to the physical card on which that effect is printed.

An Essence card's printed **On Death** effect is not inherited. When the active Unit dies, only the active top card's own On Death effect triggers. An On Death effect printed on a card beneath it does not trigger during the overlay play and does not trigger when the completed Unit later dies. A separately granted status that says it triggers on the active Unit's death is not a printed Essence On Death effect and follows that status's own rules.

Playing a new active card by overlay normally gathers only that new top card's own On Play effects. It does not replay On Play effects printed on the Essence beneath it.

**Resonate** means: "When this card is played over another card, also activate the On Play effects of the cards beneath it." Each physical card contributes each valid On Play effect exactly once for that play event, including cards that were already Essence before the newest overlay. The active top card is the played Unit for those inherited On Play effects. Resonate never gathers or activates On Death effects.

Example:

* A Cost 1 Fire card says: "On Play: Draw 1 card."
* A Cost 2 Fire card without Resonate is overlaid on it. Only the Cost 2 card's own On Play effects activate.
* A Cost 3 Fire card with Resonate is later overlaid on that Unit. The valid On Play effects of the Cost 1, Cost 2, and Cost 3 cards are each gathered exactly once.
* If the Cost 1 or Cost 2 card also prints an On Death effect, that effect is not gathered by Resonate and does not trigger when the Cost 3 active Unit dies.

## Effect Source Locations

Unless its text explicitly names another source location, an effect is active only while its source card is the active card of a Unit on its controller's field.

An effect can function from another location only when its text says so. Examples include:

* "while this card is in your hand"
* "when this card is sent from your deck to your graveyard"
* "while this card is in your graveyard"
* "when this card is banished"

An effect does not activate from the hand, deck, graveyard, or banishment merely because its trigger occurs elsewhere in the game.

An inherited effect is an explicit exception granted by the Inherited Effects rules. While a card is Essence, its inherited effect treats the complete stack containing it as **this Unit**, while **this card** still means the specific Essence card that carries the effect.

## Targets and Activation Legality

**Target** is a formal rules term. A target is selected when an effect is added to the chain, before that effect resolves.

An effect can be activated only if all activation requirements are currently legal. This includes having:

* enough cards or Essence to pay every required cost;
* the exact required number of legal targets;
* a legal destination for every required movement; and
* every source-location, timing, and state condition stated by the effect.

If an optional effect has no legal target or cannot pay its cost, it is not offered for activation. If a mandatory effect has no legal target or cannot satisfy an activation requirement, it is not added to the chain. The game records that the effect could not activate and continues; it never opens an impossible choice prompt.

A trigger that has met its condition but has not yet been activated must remain in the same location where that trigger was saved. If its source moves to any other location before its activation opportunity&mdash;including between the field, hand, deck, graveyard, and banishment&mdash;that saved trigger cannot be activated. This check applies to mandatory and optional triggers. Once an effect has been activated and committed as a chain link, later movement of its source does not remove that link; it resolves normally unless one of its own resolution conditions is no longer legal.

Unless an effect says **up to**, the stated number is exact. For example, "target 2 Water cards in your graveyard" cannot be activated with only 1 legal Water card there.

Targets must be distinct unless the effect explicitly permits the same card or Unit to be targeted more than once.

Each target is an exact card identity recorded on its chain link. Target legality is checked again during resolution. If a higher chain link moved that card or otherwise made the recorded target illegal, the lower link fizzles unless its text explicitly says to resolve as much as possible. The effect never retargets to another currently legal card. A fizzled effect leaves the chain normally and cannot leave the match waiting for an impossible player choice.

## Costs and Ordered Resolution

A cost is paid when an effect is activated, before responses are added to the chain. The first colon after an uppercase timing label belongs to that label. When an effect also has an activation declaration, a later colon separates the complete declaration from the resolving effect. Requirements, formal targets, and true costs appear before that later colon; effect actions appear after it.

Examples:

* `ON PLAY: Discard 1 card: Draw 1 card.`
* `ON PLAY: Target 1 Dark card in your graveyard and discard 1 card: Play that target in an empty zone.`

A player cannot activate an effect unless its full cost can be paid. Paid costs are not refunded if the effect later fizzles.

Each link declares its targets and pays its costs immediately when that link is activated, before the next simultaneous trigger is offered for activation. A trigger created while paying that cost waits until the complete current chain resolves. It can begin a new chain afterward only if it remains legal, including the saved-source-location rule above.

Actions performed during resolution are not costs merely because they move or discard cards. In "Draw 2 cards, then discard 1 card," both actions are one resolving effect. No response can be inserted between them. **Then** establishes action order and makes the later clause's requirements part of activation legality, but it does not turn either action into an activation cost. **And also** leaves the earlier clause independently legal and tests the complete continuation only when resolution reaches it. **If you do** makes the later resolution action conditional on successful completion of the preceding action.

For example, an effect that says "send the top 2 cards of your deck to the graveyard, then attach 1 Cost 1 card from your graveyard to a Cost 2 or higher Unit" cannot activate unless both attachment requirements are already satisfiable. Replacing **then** with **and also** allows the deck-to-graveyard action to resolve independently; after those cards move, the attachment continuation either resolves in full or is skipped without opening a target prompt.

## Once-Per-Event Effects

A gameplay event is one discrete recorded action or resolution result, such as one play, one attack declaration, one destruction result, or one effect that sends one or more cards from a deck to a graveyard as a single batch.

An effect that may activate only once from that event must say **Once per event** in its printed text. The standard template is:

> **Once per event, when one or more cards are sent from a deck to a graveyard, ...**

This means the effect may create at most one chain entry for that event, even if the event moves several cards or satisfies the trigger several times. A later, separately recorded action or chain resolution is a new event and can trigger the effect again.

**Once per event** does not mean once per chain, once per action turn, or once per round. Those limits must be written explicitly when intended.

An effect that must not recursively trigger from cards moved by its own resolution must also state that restriction. Standard wording is:

> **Cards sent by this effect cannot trigger another copy of this effect.**

The chain collector applies this limit while building one simultaneous trigger batch. After that batch is finalized, a later separately collected gameplay event can trigger the effect again.

## Effect Timing Ideas

Cards may have effects triggered by events such as:

* when a Unit is played;
* when a Unit is destroyed;
* when a card is sent to a graveyard;
* when a card is banished;
* at the start or end of an action turn;
* when Essence is attached;
* when a card becomes the active card of a Unit;
* when a Unit attacks; and
* when a Unit is attacked.

These are design notes for now.

Full effect logic will be implemented later.

## Effect Chains

Effects do not always resolve immediately.

When a gameplay event happens, such as playing a Unit or declaring an attack, the game collects valid effects that trigger from that event and builds an effect chain.

The chain is built in trigger order, then resolves backward from the newest chain entry to the oldest chain entry.

Example:

* Chain 1 is added first.
* Chain 2 is added second.
* Chain 3 is added third.

The chain resolves backward:

* Chain 3 resolves first.
* Chain 2 resolves second.
* Chain 1 resolves last.

## Mandatory and Optional Effects

Some effects are mandatory.

Some effects are optional.

If a mandatory effect meets its trigger and condition requirements, it must be added to the chain.

If an optional effect meets its trigger and condition requirements, the controller of that effect chooses whether to add it to the chain.

When mandatory and optional effects trigger from the same gameplay event, all mandatory effects are added before any optional effects. The first mandatory effect is Chain 1. Additional mandatory effects keep their event order as Chain 2, Chain 3, and so on. The controller then chooses which optional effects to add and the order in which to add them after those mandatory links.

Example:

* One effect sends 2 cards from a deck to a graveyard in order.
* The first card has a mandatory trigger.
* The second card has an optional trigger.
* The mandatory trigger is fixed as Chain 1.
* If accepted, the optional trigger becomes Chain 2.
* The chain resolves backward: Chain 2 first, then Chain 1.

Optional effects always use **may**. Mandatory effects omit **may**.

Example:

* A player controls 2 Units.
* Both Units have effects that say: "When your opponent plays a Unit, you may activate this effect."
* The opponent plays a Unit.
* Both effects meet their trigger requirements.
* The player may activate neither effect, only one effect, or both effects.

If the player chooses to activate both effects, that player chooses the order those effects are added to the chain.

## Player Choice for Chain Order

When a player has multiple valid effects that can be added to the chain at the same timing, that player chooses the order they are added.

Example:

* Player controls Dark Unit 1.
* Player controls Fire Unit 1.
* Both have effects that can trigger when the opponent plays a Unit.

The player may choose:

* Chain 1: Dark Unit 1.
* Chain 2: Fire Unit 1.

If no more effects are added, the chain resolves backward:

* Chain 2 resolves first.
* Chain 1 resolves second.

The player could also choose the opposite order:

* Chain 1: Fire Unit 1.
* Chain 2: Dark Unit 1.

Then the chain would resolve backward:

* Chain 2 resolves first.
* Chain 1 resolves second.

This means the order chosen during chain building affects the order effects resolve.

## Stack Chain Order

When a Unit with **Resonate** is played over Essence, every valid On Play effect carried by the active card and the cards beneath it is gathered before resolution. The controller chooses the order in which those effects are added to the chain. Without Resonate, only the newly played active card's own On Play effects are gathered. An explicit attachment is not a play and does not by itself gather On Play effects. On Death effects are never part of a Resonate batch.

Example:

* Bottom Essence says: "When this Unit is played, draw 1 card."
* Middle Essence says: "When this Unit is played, add 1 card from your graveyard to your hand."
* The active card has Resonate and says: "When this Unit is played, it gains +1 ATK for each Essence attached to it."

The player may build the chain like this:

* Chain 1: Bottom Essence draws 1 card.
* Chain 2: Middle Essence adds 1 card from the graveyard to hand.
* Chain 3: Active card gains ATK.

The chain then resolves backward:

* Chain 3 resolves first.
* Chain 2 resolves second.
* Chain 1 resolves last.

The player may instead choose any other order for these three valid links. Mandatory effects must be included. Optional effects may be included or declined as their rules text allows. After construction, the finished chain resolves backward as normal.

## Opponent Responses

Opponent effects can also be added to the chain if their trigger and condition requirements are met.

Example:

* Turn player plays a Unit in an empty zone.
* The Unit's valid effects create Chain 1, Chain 2, and Chain 3.
* Opponent has an effect: "When your opponent plays a Unit, that Unit loses 2 ATK."
* Opponent adds that effect as Chain 4.

If no more effects are added, the chain resolves backward:

* Chain 4 resolves first.
* Chain 3 resolves second.
* Chain 2 resolves third.
* Chain 1 resolves last.

## Priority

The turn player has priority when adding effects to the chain.

When a gameplay event happens, the turn player gets the first chance to add valid mandatory and optional effects to the chain.

After the turn player adds their effects, the opponent gets a chance to add valid mandatory and optional effects to the chain.

This can continue as long as players have valid effects to add.

When a player has multiple optional effects that meet their trigger and condition requirements, that player chooses:

* whether to activate each optional effect
* which optional effects to activate
* the order those effects are added to the chain

## Priority Example

Player 0 is the turn player.

Player 0 plays a Unit with this effect:

* "When this Unit is played, draw 1 card."

Player 1 controls 2 Units:

* Dark Unit 1: "When your opponent plays a Unit, you may have that Unit lose 1 ATK."
* Fire Unit 1: "When your opponent plays a Unit, you may have that Unit lose 2 ATK."

Because Player 0 is the turn player, Player 0 has priority.

The chain starts:

* Chain 1: Player 0's played Unit draws 1 card.

Player 1 then chooses whether to add their optional response effects.

Player 1 may add both effects and select their order:

* Chain 2: Dark Unit 1 applies -1 ATK.
* Chain 3: Fire Unit 1 applies -2 ATK.

If no more effects are added, the chain resolves backward:

* Chain 3 resolves first.
* Chain 2 resolves second.
* Chain 1 resolves last.

Player 1 could also choose the opposite order:

* Chain 2: Fire Unit 1 applies -2 ATK.
* Chain 3: Dark Unit 1 applies -1 ATK.

Then Dark Unit 1 resolves first because it was added last.

## Chain Resolution Validity

A chain entry must still be valid when it resolves.

Adding an effect to the chain does not guarantee that the effect will resolve successfully.

When a chain entry tries to resolve, the game re-checks the exact formal targets
declared for that link. Every required target must still exist and satisfy its
recorded target contract. The game does not search for a replacement target.

Activation requirements are not checked a second time. A committed effect keeps
resolving if its source moves, and paid costs are neither charged again nor
refunded. Individual resolution actions can still fail if the resource they need
was changed by a higher link.

If a formal target is no longer legal, that chain link fizzles. A fizzled effect
does not apply its result, does not refund costs, and does not stop the remaining
chain or match flow.

## Fizzle Example: A Target Moves Before Resolution

Player 0 activates an effect:

* Chain 1: "Target 1 card in your graveyard: Add that target to your hand."

Player 1 responds:

* Chain 2: "Target 1 card in your opponent's graveyard: Banish that target."

Both links target the same card. The chain resolves backward.

Chain 2 resolves first and banishes the card. When Chain 1 tries to resolve, its
exact recorded target is no longer in the graveyard. Chain 1 fizzles. Player 0
does not select a different graveyard card, and any cost paid for Chain 1 remains
paid.

## Chain Limit

There is no fixed chain limit.

The chain can keep growing as long as valid effects meet their trigger and condition requirements.

A chain only starts resolving after both players have finished adding effects.

## Replay Note

Effect chains should be represented as recorded match actions later.

A replay system must be able to recreate:

* which effects were eligible
* which optional effects were chosen
* which optional effects were skipped
* which player made each choice
* which effects were added to the chain
* the order effects were added
* the order effects resolved
* which effects fizzled
* why each effect fizzled
* the result of each resolved effect

For this reason, effect collection, chain building, player choices, chain resolution, and resolution validity checks should stay centralized instead of being hidden inside unrelated helper functions.

## Implementation Notes

The current implementation is still a prototype rules framework.

The current goal is to prove:

* starting hand draw
* one four-card opening Draw Phase at match start
* one simultaneous private mulligan after the opening draw and before the DUEL cue
* bottom-decking any number of opening cards and drawing the same number of replacements
* one-card draws before every alternating action turn
* multiple affordable plays during one action turn
* explicit End Turn control and one action turn per player per round
* free choice among legal empty zones and overlay destinations
* same-element, strictly-higher-Cost normal overlays, including legal Cost 3 on Cost 1 and illegal Cost 3 on Cost 3
* Aether maximum progression from 1 to 2 to 3, additive turn-start grants that preserve current Aether, permanent +1 maximum/current Aether and an Extra Deck selection for each nonlethal Ward lost, and effect-driven overcharging
* full printed-Cost payment in empty zones and Cost-difference payment for normal overlays
* effect-driven overlay restrictions and explicit authored bypasses
* explicit Essence attachment remaining distinct from play
* round flow
* selectable attacks during either player's action turn
* free attack targeting against any active opposing Unit on the field
* synchronized two-Unit battle presentation
* one attack per ready Unit by default, with explicit additional-attack effects
* summoning sickness for a newly played active card, with explicit effect exceptions
* simultaneous battle damage from each Unit's final ATK to the opposing Unit's current DEF, with effect-driven retaliation prevention
* current-DEF damage persisting across action turns and End Phases until healed,
  explicitly changed, or destroyed at 0 or less
* Essence granting no inherent ATK or DEF bonus
* unlimited turn progression until one player's three Ward are depleted
* trigger timing
* inherited effects and stack On Play chain build order without duplicate triggers
* reverse chain resolution order
* replay-friendly action chokepoints

The full effect engine will be implemented later.

Printed/static effect data should eventually come from `UTCG_CardDefinition::Effects`.

Runtime chain entries should eventually represent selected effects from that static data.

Effect execution should eventually be separated into these steps:

* detect gameplay event
* collect valid effects
* ask/resolve player choices for optional effects
* add chosen effects to the chain
* allow response effects
* resolve the chain backward
* re-check resolution validity for each chain entry
* fizzle invalid chain entries
* record all meaningful actions for replay
