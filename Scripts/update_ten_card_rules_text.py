"""Update only the current card catalog's presentation text.

This intentionally does not rebuild effects, stats, art, decks, or delete assets.
Gameplay continues to come from each asset's existing authored effect steps.
"""

import unreal


RULES_BY_DEFINITION = {
    "CinderwakeMartyr": (
        "PASSIVE: When this Unit takes damage from an enemy Unit, BURN that Unit.",
    ),
    "GravegateRekindler": (
        "ON DEATH: Play a Fire Unit from your graveyard.",
    ),
    "AshenDeathmark": (
        "ON PLAY: BURN a Unit and draw 1 card.",
    ),
    "EmberdartDuelist": (
        "ON PLAY: Deal 1 damage to an enemy Unit and BURN it.",
    ),
    "CinderwakeSalvager": (
        "ON PLAY: You may discard 1 card, then return 1 card from your graveyard to your hand.",
        "ON DEATH: BURN a Unit, then gain 1 Aether.",
    ),
    "ScorchmendShaman": (
        "ON PLAY: BURN an enemy Unit and HEAL(1) an allied Unit.",
    ),
    "GalecallArchivist": (
        "PASSIVE: When an enemy Unit is played, BURN it and HEAL(1) this Unit.",
        "PASSIVE: Your BURN deals 2 damage.",
    ),
    "NightfallExecutioner": ("ON PLAY: Destroy a Unit.",),
    "InfernoTriarch": ("ON PLAY: BURN 3 Units.",),
    "EmberguardInterceptor": (
        "REACTION: When an allied Fire Unit is attacked, pay 1 Aether and discard this card: Negate the attack and BURN the attacker.",
    ),
    "BlazeboundBastion": (
        "PASSIVE: This Unit gains +0/+1 for each BURNING Unit.",
        "TAUNT.",
    ),
    "PyrebornResponder": (
        "AFTERBURN: You may play this from your hand for 0 Aether in an empty zone, and also BURN an enemy Unit.",
    ),
    "WildfireJuggernaut": (
        "PASSIVE: This costs 1 less for each BURNING enemy Unit.",
    ),
    "EmbercrestChanneler": (
        "ON PLAY: Gain 1 Aether for each BURNING enemy Unit.",
    ),
    "TideglassCourier": ("ON PLAY: Destroy all BURNING Units.",),
    "GloamquillFamiliar": ("ON PLAY: Draw 1 card, then discard 1 card.",),
    "GravesiftAcolyte": ("ON PLAY: You may return 1 card from your graveyard to your hand, then discard 1 card.",),
    "NullgateInitiate": ("ON PLAY: You may discard 1 card, then play a Cost 1 card from your graveyard for 0 Aether.",),
    "DirgehandCourier": ("ON DEATH: Draw 1 card, then discard 2 cards.",),
    "OssuaryBulwark": (
        "PASSIVE: Whenever a card is discarded, this Unit gains +0/+1.",
        "TAUNT.",
    ),
    "GloamreturnDuelist": ("WHEN DISCARDED: Play this in an empty zone for 0 Aether.",),
    "NethersparkBroker": (
        "ON PLAY: Discard 1 card.",
        "WHEN DISCARDED: Draw 1 card, then gain 1 Aether.",
    ),
    "GraveledgerSavant": ("WHEN DISCARDED: Return another card from your graveyard to your hand.",),
    "SepulcherConductor": ("PASSIVE: Whenever a card is discarded, you may play a Cost 1 card from your graveyard.",),
    "CryptweaveMedium": ("ON PLAY: You may discard 1 card, then play a Cost 2 or lower card from your graveyard in an empty zone or over a Unit.",),
    "MournvaultCurator": (
        "ON PLAY: Return 1 card from your graveyard to your hand.",
        "PASSIVE: Whenever a card is discarded, this Unit gains +1/+0.",
    ),
    "DreadcourtWarden": ("PASSIVE: When an enemy Unit is played, you may discard 1 card, then give it -1/0.",),
    "NightscriptBroker": ("WHEN DISCARDED: Pay 1 Aether, then your opponent discards 1 card.",),
    "DeathboundRevenant": ("WHEN AN ALLIED UNIT IS DESTROYED: You may discard 1 card to play this from your graveyard in an empty zone.",),
    "NecropolisSovereign": (
        "ON PLAY: Draw 2 cards, then discard 1 card.",
        "ON DEATH: Put 3 cards from your graveyard on the bottom of your deck, then draw 1 card.",
    ),
}


def update_rules_text():
    for definition_id, rules_texts in RULES_BY_DEFINITION.items():
        path = f"/Game/Data/DA_{definition_id}"
        card = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(card, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Missing TCG card definition: {path}")

        effects = list(card.get_editor_property("effects"))
        if len(effects) != len(rules_texts):
            raise RuntimeError(
                f"Refusing to update {definition_id}: "
                f"expected {len(rules_texts)} effect(s), found {len(effects)}"
            )

        # Unreal exposes USTRUCT array elements as immutable Python proxy values.
        # Reconstruct the struct while retaining every gameplay property, changing
        # only the player-facing rules text.
        updated_effects = []
        for old_effect, rules_text in zip(effects, rules_texts):
            updated_effects.append(
                unreal.TCGCardEffectRef(
                    display_name=old_effect.get_editor_property("display_name"),
                    rules_text=rules_text,
                    trigger=old_effect.get_editor_property("trigger"),
                    effect_id=old_effect.get_editor_property("effect_id"),
                    steps=old_effect.get_editor_property("steps"),
                    optional=old_effect.get_editor_property("optional"),
                    resolve_immediately_as_passive=old_effect.get_editor_property(
                        "resolve_immediately_as_passive"
                    ),
                    display_as_passive=old_effect.get_editor_property(
                        "display_as_passive"
                    ),
                    phase_requirement=old_effect.get_editor_property("phase_requirement"),
                    once_per_turn=old_effect.get_editor_property("once_per_turn"),
                    once_per_event=old_effect.get_editor_property("once_per_event"),
                    require_source_destroyed_by_battle_this_round=old_effect.get_editor_property(
                        "require_source_destroyed_by_battle_this_round"
                    ),
                    minimum_controller_field_cards_sent_to_graveyard_this_round=old_effect.get_editor_property(
                        "minimum_controller_field_cards_sent_to_graveyard_this_round"
                    ),
                    minimum_controller_field_cards_sent_to_graveyard_during_battle=old_effect.get_editor_property(
                        "minimum_controller_field_cards_sent_to_graveyard_during_battle"
                    ),
                    global_deck_event_scope=old_effect.get_editor_property(
                        "global_deck_event_scope"
                    ),
                    trigger_filter=old_effect.get_editor_property("trigger_filter"),
                    use_source_filter=old_effect.get_editor_property("use_source_filter"),
                    source_filter=old_effect.get_editor_property("source_filter"),
                )
            )
        description = "\n\n".join(rules_texts)
        card.set_editor_property("description", description)
        card.set_editor_property("effects", updated_effects)
        unreal.EditorAssetLibrary.save_loaded_asset(card, only_if_is_dirty=False)

        actual_description = str(card.get_editor_property("description")).strip()
        actual_rules = tuple(
            str(effect.get_editor_property("rules_text")).strip()
            for effect in list(card.get_editor_property("effects"))
        )
        if actual_description != description or actual_rules != rules_texts:
            raise RuntimeError(
                f"Rules text did not persist for {definition_id}: "
                f"description={actual_description!r} rules={actual_rules!r}"
            )

        unreal.log_warning(f"TCG_RULES_TEXT updated {definition_id}: {description}")

    unreal.log_warning(f"TCG_RULES_TEXT PASS cards={len(RULES_BY_DEFINITION)}")


update_rules_text()
