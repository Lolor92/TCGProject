"""Apply the August Fire-card balance patch without rebuilding other cards."""

import unreal


DATA_PATH = "/Game/Data"
CINDERWAKE_RULES = (
    "ON PLAY: You may discard 1 card, then return 1 card from your graveyard to your hand."
)
GALECALL_PLAY_RULES = (
    "PASSIVE: When an enemy Unit is played, BURN it and HEAL(1) this Unit."
)
GALECALL_BURN_RULES = "PASSIVE: Your BURN deals 2 damage."


def load_card(definition_id):
    path = f"{DATA_PATH}/DA_{definition_id}"
    card = unreal.EditorAssetLibrary.load_asset(path)
    if not isinstance(card, unreal.TCG_CardDefinition):
        raise RuntimeError(f"Missing card definition: {path}")
    if str(card.get_editor_property("card_definition_id")) != definition_id:
        raise RuntimeError(f"Card identity mismatch: {path}")
    return card


def clone_effect(old_effect, *, rules_text=None, optional=None):
    return unreal.TCGCardEffectRef(
        display_name=old_effect.get_editor_property("display_name"),
        rules_text=(
            rules_text
            if rules_text is not None
            else old_effect.get_editor_property("rules_text")
        ),
        trigger=old_effect.get_editor_property("trigger"),
        effect_id=old_effect.get_editor_property("effect_id"),
        steps=old_effect.get_editor_property("steps"),
        optional=(
            optional
            if optional is not None
            else old_effect.get_editor_property("optional")
        ),
        resolve_immediately_as_passive=old_effect.get_editor_property(
            "resolve_immediately_as_passive"
        ),
        display_as_passive=old_effect.get_editor_property("display_as_passive"),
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
        require_unit_destroyed_this_action_turn=old_effect.get_editor_property(
            "require_unit_destroyed_this_action_turn"
        ),
    )


def update_cards():
    ashen = load_card("AshenDeathmark")
    ashen.set_editor_property("base_attack", 1)
    ashen.set_editor_property("base_defense", 3)
    if not unreal.EditorAssetLibrary.save_loaded_asset(
        ashen, only_if_is_dirty=False
    ):
        raise RuntimeError("Failed to save Ashen Deathmark")

    cinderwake = load_card("CinderwakeSalvager")
    cinderwake_effects = list(cinderwake.get_editor_property("effects"))
    if len(cinderwake_effects) != 2:
        raise RuntimeError(
            f"Expected two Cinderwake effects, found {len(cinderwake_effects)}"
        )
    cinderwake_effects[0] = clone_effect(
        cinderwake_effects[0], rules_text=CINDERWAKE_RULES, optional=True
    )
    cinderwake.set_editor_property(
        "description",
        "\n\n".join(
            str(effect.get_editor_property("rules_text")).strip()
            for effect in cinderwake_effects
        ),
    )
    cinderwake.set_editor_property("effects", cinderwake_effects)
    if not unreal.EditorAssetLibrary.save_loaded_asset(
        cinderwake, only_if_is_dirty=False
    ):
        raise RuntimeError("Failed to save Cinderwake Salvager")

    galecall = load_card("GalecallArchivist")
    galecall_effects = list(galecall.get_editor_property("effects"))
    if len(galecall_effects) != 2:
        raise RuntimeError(
            f"Expected two Galecall effects, found {len(galecall_effects)}"
        )
    own_active_unit = unreal.TCGEffectTargetFilter(
        owner_mode=unreal.TCGEffectTargetMode.CONTROLLER,
        required_location=unreal.TCGCardLocation.BOARD,
        require_top_card=True,
    )
    newly_played_enemy = unreal.TCGEffectTargetFilter(
        owner_mode=unreal.TCGEffectTargetMode.OPPONENT,
        required_location=unreal.TCGCardLocation.BOARD,
        require_top_card=True,
    )
    apply_burn = unreal.TCGEffectStep(
        step_type=unreal.TCGEffectStepType.APPLY_BURN,
        target_mode=unreal.TCGEffectTargetMode.TRIGGER_TARGET,
        value=2,
        burn_damage_per_tick=1,
    )
    heal_self = unreal.TCGEffectStep(
        step_type=unreal.TCGEffectStepType.HEAL_DEFENSE,
        target_mode=unreal.TCGEffectTargetMode.SOURCE_CARD,
        value=1,
    )
    galecall_effects[0] = unreal.TCGCardEffectRef(
        rules_text=GALECALL_PLAY_RULES,
        trigger=unreal.TCGEffectTrigger.ON_OPPONENT_UNIT_PLAYED,
        effect_id=unreal.Name("GalecallArchivist_SearingReception"),
        steps=[apply_burn, heal_self],
        display_as_passive=True,
        trigger_filter=newly_played_enemy,
        use_source_filter=True,
        source_filter=own_active_unit,
    )
    galecall_effects[1] = clone_effect(
        galecall_effects[1], rules_text=GALECALL_BURN_RULES
    )
    galecall.set_editor_property(
        "description", f"{GALECALL_PLAY_RULES}\n\n{GALECALL_BURN_RULES}"
    )
    galecall.set_editor_property("effects", galecall_effects)
    if not unreal.EditorAssetLibrary.save_loaded_asset(
        galecall, only_if_is_dirty=False
    ):
        raise RuntimeError("Failed to save Galecall Archivist")

    reloaded_ashen = load_card("AshenDeathmark")
    reloaded_cinderwake = load_card("CinderwakeSalvager")
    reloaded_galecall = load_card("GalecallArchivist")
    saved_cinderwake = list(reloaded_cinderwake.get_editor_property("effects"))
    saved_galecall = list(reloaded_galecall.get_editor_property("effects"))
    if (
        int(reloaded_ashen.get_editor_property("base_attack")) != 1
        or int(reloaded_ashen.get_editor_property("base_defense")) != 3
        or not bool(saved_cinderwake[0].get_editor_property("optional"))
        or saved_galecall[0].get_editor_property("trigger")
        != unreal.TCGEffectTrigger.ON_OPPONENT_UNIT_PLAYED
        or len(list(saved_galecall[0].get_editor_property("steps"))) != 2
    ):
        raise RuntimeError("Fire balance patch validation failed")

    unreal.log_warning(
        "TCG_FIRE_BALANCE_PATCH PASS Ashen=1/3 CinderwakeOptional=true "
        "Galecall=EnemyPlayBurnHeal+Burn2"
    )


update_cards()
