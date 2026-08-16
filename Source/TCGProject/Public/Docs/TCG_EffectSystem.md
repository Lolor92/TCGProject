# TCG Effect System

This file expands the effect rules from `TCG_GameRules.md` into implementation-facing notes.

## Current Goal

The effect system should no longer be only `Trigger + EffectId`.

A card effect is built from reusable pieces:

* trigger piece
* condition / validity piece
* target piece
* action piece
* value piece
* selection piece
* flow piece

Example card text:

> **Flooded Memory**
>
> When this Unit is played, draw 2 cards, then discard 1 card. This Unit gains +2 ATK.
>
> **Parting Current**
>
> When this Unit is destroyed, target 1 other Unit you control: That target gains +2 ATK.

This should be represented as separate effect entries:

```text
Effect A
Trigger: OnPlay
Steps:
  1. DrawCards, Controller, Value 2
  2. Then
  3. DiscardCards, Controller, Value 1, SelectionMode PlayerChoice, RequiresPreviousStepSuccess
  4. Then
  5. ModifyAttack, SourceCard, ValueMode Fixed, Value 2, RequiresPreviousStepSuccess

Effect B
Trigger: OnDestroyed
Steps:
  1. SelectTarget, ActivationTarget, Controller field Unit
  2. ModifyAttack, Resolution, SelectedTarget, ValueMode Fixed, Value 2
```

## Player-Facing Effect Metadata

`FTCGCardEffectRef` separates player-facing copy from internal effect mechanics:

* `DisplayName` is the short Title Case effect name shown on cards, prompts, previews, chains, and the duel log.
* `RulesText` is the sentence-case rules text for that exact effect.
* `Trigger`, `EffectId`, `Steps`, filters, and enum values are implementation metadata and must not be rendered as rules copy.

Every authored effect must provide exact `RulesText`. `DisplayName` is optional;
the current thirty-card catalog intentionally leaves it empty so each card prints
only concise rules text. Internal `EffectId` and trigger labels remain
diagnostics and must not be substituted into the printed card text. Authored
keyword badges such as `ON PLAY`, `ON DEATH`, `PASSIVE`, `BURN`, `BURNING`,
`HEAL`, and `TAUNT` remain deliberately uppercase in concise rules copy.

Cards with more than one effect render each effect as its own block. Each block contains its `DisplayName`, followed by its `RulesText`, with one blank line between effect blocks. Internal trigger strings such as `OnSentFromDeckToGraveyard` and effect ids such as `ForbiddenIndex` are never player-facing; authored keyword headings remain uppercase.

Player-facing copy follows the vocabulary and formatting rules in `TCG_GameRules.md`, including **Unit**, **Essence**, **play**, **attach**, **field**, **zone**, **banishment**, **target**, and **ATK**.

## Player-Facing Terms Versus Internal Symbols

Existing C++ symbols retain several older names to avoid a broad implementation rename. These are implementation details, not permission to expose the old vocabulary in UI or card text.

| Internal symbol or fragment | Player-facing term |
| --- | --- |
| `ETCGCardLocation::Board`, `Board`, `OnSentFromBoardToGraveyard` | field |
| `Material`, `CardsUnderneath`, `Overlay` | Essence |
| `Play*OnUnit`, overlay-placement helpers | play a card as a Unit's new active card |
| `Banish`, `ETCGCardLocation::Banish` | banishment / banish |
| `ModifyAttack`, `Attack` fields | ATK |
| `SelectTarget`, `PlayerChoice` | target / player selection, according to the authored rules text |

Blueprint property labels and developer logs may retain internal enum names where required for authoring and debugging. Cards, prompts, previews, chain entries, and duel-log entries must use the player-facing metadata instead.

## Tide's Calling Test Card

Current polished card text:

```text
Tide's Calling
Water Unit
ATK 2

Effect
Drowned Return
When this card is sent from your deck to your graveyard, you may play it in an empty zone.

Tide Reading
When this Unit is played, you may send the top card of your deck to your graveyard. Then, you may put 1 card from your graveyard on the bottom of your deck.

Flavor Text
"A whisper from the water's edge pulls the waking mind into its depths."
```

Dedicated debug id:

```text
Debug_Water_TidesCalling
```

Dedicated debug scenario:

```cpp
RunDebugTidesCallingScenario()
```

The standalone Tide's Calling scenario remains available for focused testing. Normal matches run the normal round-flow scenario. Legacy words such as `Board` in the debug function or log names below are internal implementation details and are not player-facing copy.

Expected important Tide log:

```text
TCG Debug: Tide's Calling scenario start
TCG Debug: Sent top deck card to graveyard Player=0 Card=Debug_Water_TidesCalling
TCG Effect: Step PlaySourceToEmptyZone Success=true
TCG Debug: Tide's Calling played from graveyard Player=0 Field=0
TCG Effect: Step SendTopDeckCardToGraveyard Player=0 Success=true
TCG Effect: Pending graveyard-to-deck choice submitted Player=0 Count=1
TCG Effect: Step MoveGraveyardCardToBottomDeck Player=0 Requested=1 Mode=PlayerChoice Pending=true AutoSubmitted=true
TCG Effect: Step result Type=MoveGraveyardCardToBottomDeck PreviousSuccess=true Success=true
TCG Debug: Tide's Calling scenario summary SentTopDeck=true TidesOnBoard=true
```

## Data Shape

`FTCGCardEffectRef` has:

* `DisplayName`
* `RulesText`
* `Trigger`
* `EffectId`
* `Steps`
* `bOptional`
* `PhaseRequirement`
* `bOncePerTurn`
* `bOncePerEvent`
* `bRequireSourceDestroyedByBattleThisRound`
* optional source/trigger filters

Each `FTCGEffectStep` also records:

* `Timing`, which must be authored in the order requirement, target, cost, then resolution; and
* `bRevalidateTargetAtResolution`, which keeps a formally declared target locked and makes the link fizzle if that exact target is no longer legal; and
* `SelectedTargetStepIndex`, which binds a cost or result to a specific formal target declaration. Leave it at `-1` only when there is exactly one formal target, or for a legacy resolution-time choice. Multiple formal targets require explicit bindings.

`ActivationRequirement` steps are pure checks, `ActivationTarget` steps only declare identities, and `ActivationCost` steps only pay resources. All gameplay results remain `Resolution` steps. The runtime rejects a malformed stage order before it can mutate match state.

`EffectId` is now only a temporary migration/debug field. Existing old debug ids are converted into modular steps before they enter the chain.

For real card effects going forward, the preferred path is modular `Steps`.

Effects with no modular steps should not resolve.

`bOncePerTurn` is an existing internal timing gate. Because this game distinguishes a complete round from alternating action turns, its printed `RulesText` must spell out the intended limit, such as **once per round** or **once during each of your action turns**. The internal property name is not valid player-facing wording.

### Once Per Event

Set `bOncePerEvent` when one authored effect may create at most one chain link from a single simultaneous trigger batch. This is required for effects whose trigger could match several cards moved or several equivalent notifications produced by one gameplay event.

For effects that opt into this limit outside the core destruction-event rule, the corresponding `RulesText` must say **Once per event** so the limitation is visible to players. A standard form is:

> Once per event, when one or more cards are sent from a deck to a graveyard, ...

The chain collector identifies an authored effect by its source card and, when available, its `EffectId`; otherwise it falls back to the effect's trigger and `DisplayName`. If an equivalent `bOncePerEvent` entry is already in the current event batch, the duplicate is skipped. A later separately collected gameplay event may trigger that effect again.

Global Unit-destruction witnesses use this behavior by rule even when an older card asset does not explicitly set `bOncePerEvent`. If two Units are destroyed by one battle, Burn tick, or atomic card effect, a given **when a Unit is destroyed** watcher creates one activation. Direct self timings such as `OnDestroyed` still activate independently for each destroyed card. Each constructed event carries a runtime identity, so separately occurring destructions remain separate even if their deferred chains are later merged into one response window.

`bOncePerEvent` is different from `bOncePerTurn`, once per round, and anti-recursion. If cards moved by an effect must not retrigger another copy of that effect, the authored `RulesText` must state that restriction and the effect implementation must enforce it separately.

## Step Types

Initial reusable step types:

* `Then`
* `AndAlso`
* `DrawCards`
* `DiscardCards`
* `ModifyAttack`
* `SelectTarget`
* `MoveBottomOverlayToGraveyard`
* `PlaySourceToEmptyZone`
* `SendTopDeckCardToGraveyard`
* `MoveGraveyardCardToBottomDeck`
* `MoveGraveyardCardsToTopDeck`
* `MillTopDeckCardsThenReturnBattleTargetToHandIfAllMatchElement`
* `ApplyBurn`
* `DealDamage`
* `HealDefense`
* `GrantBurnAdjacentAlliesOnDeath`
* `Resonate`

The step names above are C++ identifiers. They are not copied into player-facing text. In particular:

* `Resonate` is a continuously inspected, standalone keyword marker authored on
  a `None` trigger effect with rules text `Resonate.` Only a Resonate marker
  printed on the newly played active top card permits `BuildStackOnPlayEffectChain`
  to gather On Play effects from cards beneath it. A marker printed on Essence
  is inherited as ordinary rules text but does not grant that permission to a
  later top card. Resonate never gathers On Death effects.
* `ApplyBurn` maintains one non-stacking public Burn status on an active card. It
  deals 1 damage for 2 turns by default and ticks at the end of every action turn,
  including the action turn in which it was applied. Reapplication does not add
  damage or a second status; it refreshes the existing Burn to 2 turns remaining.
* `DealDamage` reduces current DEF and routes lethal damage through the ordinary
  card-effect destruction pipeline, including On Death effects. Nonlethal damage
  persists across End Phases and combines with later damage until healed.
* `HealDefense` restores current DEF without exceeding printed base DEF.
* `GrantBurnAdjacentAlliesOnDeath` stores a runtime On Death effect on the
  targeted active card. The granted effect uses its former field zone after it
  dies and burns orthogonally adjacent allied active cards.

Printed On Death effects are not inherited from Essence. Death-chain snapshots
may gather the active top card's own On Death effect, while passives and other
eligible inherited triggers from cards beneath it remain available through the
ordinary inherited-effect query.

At each action turn's End Phase, Burn and authored End Phase effects resolve.
Every destruction, On Death response, deferred chain, required choice, and card
movement created by those effects must settle before Ward assessment or the next
action turn becomes actionable. Surviving Units keep their remaining current DEF;
the End Phase does not restore it.

* `MoveBottomOverlayToGraveyard`, `RemoveMaterialFromTargetUnit`, `DetachMaterials`, and related `Material` steps operate on **Essence**.
* `PlayHandCardOnUnit`, `PlayGraveyardCardOnUnit`, `PlaySourceOnSelectedUnit`, and `PlaySelectedCardOnSelectedUnit` play the chosen card as the new active card of an existing Unit. They enforce same element and strictly higher Cost by default. An authored step may independently bypass either placement restriction. Effect-driven overlays do not spend Aether.
* `Play*ToZone` and `Play*ToEmptyZone` steps still use empty destinations only. Printed Cost and element do not prevent a card from becoming a new Unit in an empty zone.
* `Attach*Material` steps remain valid and **attach as Essence** beneath an existing Unit. Attachment does not play the card and does not replace the active card.
* `Mill*` steps are described in rules text as sending cards from a deck to a graveyard unless a future glossary formally introduces *mill*.

Deck-to-Graveyard movement also carries a reusable move reason. Effects that mill cards use `CardEffect`, allowing cards to distinguish any Deck-to-Graveyard movement from movement specifically caused by a card effect.

`Then` and `AndAlso` are flow steps. Neither performs a gameplay action by itself.

`Then` begins a required continuation. Its downstream requirements participate in activation preflight, so the complete effect is unavailable when that continuation cannot legally begin. `AndAlso` begins an independent optional continuation: activation preflight stops before that branch, and the resolver checks the complete branch when it reaches the marker. If the branch is not then legal, the resolver skips it without creating a pending choice.

A gameplay step can use `bRequiresPreviousStepSuccess` to mean:

> only resolve this step if the previous meaningful step succeeded.

This allows effects such as:

```text
Draw 2 cards, then discard 1.
```

If the draw step fails, the discard step can be skipped.

### Current Catalog Effect Contracts

The current catalog includes these reusable effect contracts:

* **Cinderwake Martyr** has a damage-response passive. When an enemy Unit deals
  damage to it, including lethal damage, the effect applies Burn to that enemy
  Unit if the enemy remains a legal Unit at resolution.
* **Cinderwake Salvager** has an optional On Play effect. When accepted, it
  resolves its discard before opening its graveyard choice, so the newly
  discarded card is a legal return option. Its On Death effect Burns a Unit,
  then adds 1 current Aether only when the Burn step succeeds. `GainAether`
  never raises maximum Aether and permits overcharge.
* **Gravegate Rekindler** triggers from the graveyard when destroyed. Its
  controller chooses an affordable Fire Unit in that graveyard (including the
  Rekindler), pays the Unit's current Aether cost, and plays it into an empty
  zone through the normal play pipeline.
* **Galecall Archivist** authors two independent passive effect entries. When an
  enemy Unit is played, its first passive applies Burn to that Unit and Heal (1)
  to Galecall. While Galecall is the active card of a Unit, its second passive
  makes its controller's Burn deal 2 damage per tick instead of its normal 1.
  The live replacement is not additive, multiple active copies still produce 2
  damage, and a Galecall used only as Essence does not grant it.
* **Tideglass Courier** is a Fire Cost 4, 6 ATK / 6 DEF Extra Deck Unit. Its On
  Play effect destroys all active Units on both fields that have an active Burn
  status as one simultaneous destruction event.
* **Ossuary Bulwark** and **Mournvault Curator** use immediate passive discard
  watchers to apply permanent DEF or ATK changes without opening a response
  chain. The discarded event card cannot become its own global watcher.
* **Cryptweave Medium** resolves its discard before choosing a Cost 2 or lower
  card in its controller's graveyard. The just-discarded card is eligible. The
  controller pays its current Aether cost and may choose an empty zone or an
  occupied allied Unit for an effect-authorized overlay play.
* **Deathbound Revenant** watches from its controller's graveyard when another
  allied Unit is destroyed. Its optional return discards 1 card, pays the
  Revenant's current Aether cost, and plays that exact card into an empty zone.
* **Necropolis Sovereign** is the Dark Cost 4, 8 ATK / 8 DEF Extra Deck Unit.
  It draws 2 then discards 1 On Play; On Death it bottoms 3 chosen graveyard
  cards, then draws 1.
* `GainAether` changes current Aether only. It does not increase maximum Aether,
  and it permits overcharge such as `4/3` when the player was already full.

## Activation And Resolution Stages

Every modular step has an explicit timing stage. A chain link is committed in
this order:

1. `ActivationRequirement` checks the conditions required to offer the effect.
2. `ActivationTarget` locks the exact identities of every formal target.
3. `ActivationCost` pays every true cost.
4. Opponent responses and other higher chain links are added.
5. `Resolution` steps apply the effect when the chain resolves backward.

An activation requirement is a pure predicate and may not move cards, change
ATK, draw, discard, or otherwise mutate match state. An activation-target step
may only select and record a target. A cost is never repeated or refunded when
the link resolves. Actions connected by *then* or *and also* are still part of one
resolving effect; they do not create a response window between steps.

Every supported activation-cost primitive is preflighted against the complete
current state before the effect is offered. A multi-card discard, detach, or
banish payment is transactional: all exact cards are collected and validated
before any card moves, then the complete payment moves as one simultaneous
event. Partial payment cannot commit a link. Triggers created by that payment
wait until the complete current chain resolves, then enter a fresh trigger
window if their source is still in the location where the trigger was saved.

Player-facing timing labels use a colon, such as `ON PLAY: Effect` and
`PASSIVE: Effect`. Taunt is a standalone keyword and is displayed as `Taunt.`
without a `PASSIVE:` prefix. If an effect also has an activation declaration,
a later colon separates its targets and true costs from the resolving effect.
For example:

> ON PLAY: Target 1 card in your graveyard and discard 1 card: Add that target
> to your hand.

The target is locked and the discard is paid before another chain link can be
added. Adding the targeted card to hand happens only when this link resolves.
By contrast, in *Draw 2 cards, then discard 1 card*, both actions are resolution
actions; the discard is not an activation cost and no chain link may be inserted
between the draw and discard.

`bDeferTargetAvailabilityUntilResolution` marks a resolution-time choice whose
legal candidates can be created by an earlier resolution step. That declaration
is not preflighted when the chain link activates; it is evaluated only after its
required preceding step succeeds. Cinderwake Salvager uses this contract to
discard first and then choose from the updated graveyard, while the following
move step remains bound to that exact selected card.

## Formal Targeting

**Target** is the formal player-facing term for a card or Unit selected for an effect. Player-facing copy does not substitute *choose* for a target.

Target filters must be applied before an effect is offered or added to a chain. The effect must have the exact required number of legal targets unless its rules text says **up to**. An effect with no legal required target is not activated and must not create an impossible pending choice.

A formal target is an exact card instance, not a permission to find another
matching card later. Its identity and activation-time filter are recorded on the
chain link. Target legality is checked again when that link begins resolving. If
a higher chain link moved the target, changed its owner/location, removed required
Essence, or otherwise broke the declared target contract, the lower link fizzles.
It never retargets to another currently legal card. A fizzle does not refund any
cost and completes normally so the rest of the chain and gameplay flow continue.

`SelectTarget`, `PendingEffectTargetChoice`, `SelectedTarget`, and target-filter fields are internal mechanisms implementing this formal target process. Their enum labels are not displayed. The UI instead shows `DisplayName`, `RulesText`, the source card, legal targets, and a concise instruction.

When a player must target a specific Essence card, the choice UI presents the eligible Essence attached to the affected Unit. Player-facing text says **target 1 Essence** and **detach it**, even though the underlying fields and helpers may still contain `Material` or `CardsUnderneath` in their names.

## Selection Modes

Some steps can either happen automatically or ask the player.

Implemented selection modes:

* `Automatic`
* `PlayerChoice`

For `DiscardCards`:

```text
SelectionMode Automatic
```

means the system discards cards from hand using the current automatic order.

```text
SelectionMode PlayerChoice
```

means the resolver creates `PendingDiscardChoice` on the GameState. UI/Blueprint can read the available card instance ids through `GetPendingDiscardChoiceOptions` and complete the choice with `SubmitPendingDiscardChoice`.

For `MoveGraveyardCardToBottomDeck`:

```text
SelectionMode PlayerChoice
```

means the resolver creates `PendingGraveyardToDeckChoice` on the GameState. UI/Blueprint can read the available Graveyard card instance ids through `GetPendingGraveyardToDeckChoiceOptions` and complete the choice with `SubmitPendingGraveyardToDeckChoice`.

Prototype automation:

`TCG_GameState_Effects.cpp` currently has:

```cpp
bAutoSubmitDebugDiscardChoice = false
bAutoSubmitDebugGraveyardToDeckChoice = false
```

All automatic choice fallbacks are disabled for live validation. A player-choice
step suspends its chain entry, preserves every later entry in the original chain,
and resumes at the following step after a valid server submission. Optional
effects use `PendingOptionalEffectChoice`; generic field/graveyard targeting uses
`PendingEffectTargetChoice`. Candidate identities are exposed only through the
choosing player's sanitized controller snapshot.

`FTCGEffectStep::bCanDecline` is reserved for an individually optional step inside
an otherwise accepted effect. For example, `Cryptgate Sovereign` pays its Essence
cost and then each player independently may decline their graveyard play. Declining
the first play does not abort the second player's opportunity.

The unified action flow waits while a choice is pending. Play resumes through the
normal slam/effect presentation scheduler, including the post-slam readability
hold, without ending the active player's turn.

Choice presentation avoids redundant confirmation steps. A choice that needs one
field destination highlights only its legal empty zones with the faster cyan effect
pulse; clicking a highlighted zone submits it immediately. Multi-card selections
still use explicit confirmation so the player can review or revise the complete set.

## Value Modes

Some steps need a number.

`FTCGEffectStep::ValueMode` controls how that number is produced.

Implemented value modes:

* `Fixed`
* `CardsUnderneathSource`
* `CardsUnderneathTarget`

Examples:

```text
ModifyAttack, SourceCard, ValueMode Fixed, Value 2
```

means:

```text
This Unit gains +2 ATK.
```

```text
ModifyAttack, TriggerTarget, ValueMode CardsUnderneathTarget
```

means:

```text
The targeted Unit gains +1 ATK for each Essence attached to it.
```

`CardsUnderneathSource` and `CardsUnderneathTarget` are legacy implementation names for counting Essence. They must not appear in authored `RulesText` or UI.

## Chain Build Order

The rules from `TCG_GameRules.md` remain unchanged.

When a gameplay event happens, valid effects are collected and added to an effect chain.

The chain is built in trigger order. Each candidate completes its requirements,
target declaration, and cost payment before another candidate is offered. Costs
may themselves create triggers, but those triggers do not interrupt the current
chain build or resolution. They wait for a fresh chain after the current chain
finishes and are revalidated at that activation window.

For an explicitly collected simultaneous trigger batch, the runtime partitions links without changing event order. It uses active-player/non-active-player
(APNAP) priority when both players own triggers from the same event:

* active-player mandatory links are fixed first, beginning at Chain 1
* non-active-player mandatory links follow in event order
* the active player orders or declines their optional links
* the non-active player then orders or declines their optional links
* accepted optional links are appended in the order selected
* declining an optional link leaves it out of the chain

Because resolution is last-in, first-out, the non-active player's accepted
optional links resolve before the active player's optional links. Mandatory
links always remain below optional links, matching the mandatory-first chain
construction rule.

The completed batch is marked as finalized before it re-enters normal chain resolution, so the ordering window cannot reopen while the chain resumes from a nested player choice.

Graveyard and banishment movement triggers use this same combined batch path,
including when both players own matching watchers. Movement recursion guards are
carried by the chain entries themselves so they remain active if ordering or
resolution pauses for a player choice. During their
activation presentation, the source card is promoted to the top of its public
pile and stays there until the complete chain, including nested choices, ends.

For inherited Essence effects, the default order is bottom Essence to active card.

Example stack:

* bottom Essence: when this Unit is played, draw 1 card
* middle Essence: when this Unit is played, add 1 card from your graveyard to your hand
* active card: when this Unit is played, gain ATK

Chain build order:

* Chain 1: bottom Essence effect
* Chain 2: middle Essence effect
* Chain 3: active-card effect

## Chain Resolution Order

The chain resolves backward.

Example:

* Chain 3 resolves first
* Chain 2 resolves second
* Chain 1 resolves last

This is important because response effects added later should resolve before earlier effects.

## Resolution Validity / Fizzle

Adding an effect to the chain does not guarantee it resolves.

When a committed chain entry resolves, the game re-checks each exact formal
target against its recorded target contract. If any required target is no longer
legal, the complete link fizzles without retargeting.

Activation-only facts are not re-checked. Moving the source after activation,
changing the original trigger state, or spending the paid resources does not
undo a committed link. A resolution step may still fail safely when the concrete
resource or game object it needs no longer exists.

If validity fails, the chain entry fizzles.

A fizzled effect applies no result, does not refund costs, and does not stop later
chain links or the main game flow.

## Logging Rules

Effect logs should be useful but not spammy.

Log these moments:

* effect added to chain
* chain entry starts resolving
* chain entry fizzles
* modular effect starts resolving
* each used step succeeds/fails
* player choice is requested
* player choice is submitted
* step skipped because a previous required step failed

Do not log every passive scan, every card in every zone, or every tick-like check.

The log should read like a replay skeleton, not a haystack.

Player-visible duel-log entries use the source card name, `DisplayName`, and the relevant `RulesText` or concise resolved action. They never expose `EffectId`, trigger enum spellings, raw step names, `Board`, `Material`, or `Overlay`. Developer-only `UE_LOG` output may retain those implementation symbols.

## Current Implementation Status

Implemented data:

* `ETCGEffectStepType`
* `ETCGEffectTargetMode`
* `ETCGEffectValueMode`
* `ETCGEffectSelectionMode`
* `FTCGEffectTargetFilter`
* `FTCGEffectStep`
* `FTCGCardEffectRef::DisplayName`
* `FTCGCardEffectRef::RulesText`
* `FTCGCardEffectRef::Steps`
* `FTCGCardEffectRef::bOptional`
* `FTCGCardEffectRef::bOncePerEvent`
* `FTCGEffectChainEntry::EffectRef`
* `FTCGPendingOptionalEffectChoice`
* `FTCGPendingEffectTargetChoice`
* `FTCGPendingDiscardChoice`
* `FTCGPendingGraveyardToDeckChoice`

Implemented resolver helpers:

* `AddCardEffectRefToChain`
* `ResolveEffectChainEntry`
* `ResolveModularEffectChainEntry`
* `ResolveEffectStep`
* `DiscardCardsFromHand`
* `BeginPendingDiscardChoice`
* `SubmitPendingDiscardChoice`
* `BeginPendingGraveyardToDeckChoice`
* `SubmitPendingGraveyardToDeckChoice`
* `MoveBottomOverlayToGraveyard`
* `PlaySourceCardToFirstEmptyZone`
* `SendTopDeckCardToGraveyard`
* `MoveFirstGraveyardCardToBottomDeck`
* `MoveCardToBottomOfDeck`

Implemented first modular steps:

* DrawCards
* DiscardCards
* ModifyAttack
* SelectTarget scaffold
* MoveBottomOverlayToGraveyard
* PlaySourceToEmptyZone
* SendTopDeckCardToGraveyard
* MoveGraveyardCardToBottomDeck

Implemented chain hook:

* `BuildStackOnPlayEffectChain` uses `GetPrintedEffectRefsForCard` and `AddCardEffectRefToChain`.
* `ResolveEffectChain` calls `ResolveEffectChainEntry`, which now expects modular steps.

Legacy cleanup status:

* `Debug_Draw1` is auto-converted to modular `DrawCards 1` when added to the chain.
* `Debug_GainAttackForCardsUnderneath` is auto-converted to modular `ModifyAttack` with `CardsUnderneathTarget` when added to the chain.
* `Debug_RemoveBottomOverlay` is auto-converted to modular `MoveBottomOverlayToGraveyard` when added to the chain. Both names are legacy implementation terms for detaching Essence.
* The old resolver path is no longer used by active chain resolution.
* Some deprecated compatibility declarations remain because old definitions still exist in `TCG_GameState.cpp`; they should be removed in a future file cleanup pass.
