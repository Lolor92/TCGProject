"""Make Scorchmend's Burn and Heal one combined four-step effect."""

import unreal


CARD_PATH = "/Game/Data/DA_ScorchmendShaman"
RULES_TEXT = (
    "ON PLAY: Burn an enemy Unit and Heal(1) an allied Unit."
)


def update_scorchmend() -> None:
    card = unreal.EditorAssetLibrary.load_asset(CARD_PATH)
    if not isinstance(card, unreal.TCG_CardDefinition):
        raise RuntimeError(f"Missing Scorchmend definition: {CARD_PATH}")

    effects = list(card.get_editor_property("effects"))
    if len(effects) != 1:
        raise RuntimeError(f"Expected one Scorchmend effect, found {len(effects)}")
    old_effect = effects[0]
    old_steps = list(old_effect.get_editor_property("steps"))
    if len(old_steps) != 5:
        raise RuntimeError(
            f"Expected the previous five-step Scorchmend effect, found {len(old_steps)}"
        )
    expected_types = (
        unreal.TCGEffectStepType.SELECT_TARGET,
        unreal.TCGEffectStepType.SELECT_TARGET,
        unreal.TCGEffectStepType.APPLY_BURN,
        unreal.TCGEffectStepType.THEN,
        unreal.TCGEffectStepType.HEAL_DEFENSE,
    )
    actual_types = tuple(step.get_editor_property("step_type") for step in old_steps)
    if actual_types != expected_types:
        raise RuntimeError(f"Unexpected Scorchmend step layout: {actual_types}")

    # The first three structs are already correctly authored. Rebuild only Heal
    # so it no longer depends on a separate Then continuation.
    combined_heal = unreal.TCGEffectStep(
        step_type=unreal.TCGEffectStepType.HEAL_DEFENSE,
        target_mode=unreal.TCGEffectTargetMode.SELECTED_TARGET,
        selected_target_step_index=1,
        value=1,
        requires_previous_step_success=False,
    )
    combined_steps = [old_steps[0], old_steps[1], old_steps[2], combined_heal]
    effect = unreal.TCGCardEffectRef(
        display_name=old_effect.get_editor_property("display_name"),
        rules_text=RULES_TEXT,
        trigger=old_effect.get_editor_property("trigger"),
        effect_id=old_effect.get_editor_property("effect_id"),
        steps=combined_steps,
        optional=old_effect.get_editor_property("optional"),
        resolve_immediately_as_passive=old_effect.get_editor_property(
            "resolve_immediately_as_passive"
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
    card.set_editor_property("description", RULES_TEXT)
    card.set_editor_property("effects", [effect])
    unreal.EditorAssetLibrary.save_loaded_asset(card, only_if_is_dirty=False)

    saved_steps = list(card.get_editor_property("effects"))[0].get_editor_property(
        "steps"
    )
    if len(saved_steps) != 4 or any(
        step.get_editor_property("step_type") == unreal.TCGEffectStepType.THEN
        for step in saved_steps
    ):
        raise RuntimeError("Combined Scorchmend steps did not persist")
    unreal.log_warning("TCG_SCORCHMEND_COMBINED PASS steps=4")


update_scorchmend()
