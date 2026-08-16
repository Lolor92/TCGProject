"""Build the rapid-authoring Dark card set requested for TCGProject.

Run this script with UnrealEditor-Cmd after compiling TCGProjectEditor. It is
idempotent: every listed Data Asset is created or updated in place. Supplemental
cards live below /Game/Data/Requested so the established base-catalog builder
continues to own the assets directly below /Game/Data.

All cards intentionally share one placeholder illustration until final artwork
is assigned. New cards should be added to CARD_MANIFEST and EFFECT_BUILDERS;
the validation pass compares every gameplay-relevant authored field after save.
"""

import unreal


DATA_PATH = "/Game/Data/Requested"
SHARED_PLACEHOLDER_ART_PATH = "/Game/Art/Cards/T_CardArt_Debug_Dark_Deck_A"


def card(display_name, cost, attack, defense, rules_text):
    return {
        "display_name": display_name,
        "element": unreal.TCGCardElement.DARK,
        "cost": cost,
        "attack": attack,
        "defense": defense,
        "rules_text": rules_text,
    }


CARD_MANIFEST = {
    "GravewatchFamiliar": card(
        "Gravewatch Familiar",
        1,
        0,
        2,
        "DEATHWATCH: This Unit gains +1/+0.",
    ),
    "GloamtitheSupplicant": card(
        "Gloamtithe Supplicant",
        0,
        1,
        2,
        "ON PLAY: Destroy an allied Dark Unit, then gain 2 Aether.",
    ),
    "GrimBargainer": card(
        "Grim Bargainer",
        1,
        3,
        2,
        "ON PLAY: Destroy a Unit you control, then draw 2 cards.",
    ),
    "DuskfallChronicler": card(
        "Duskfall Chronicler",
        1,
        1,
        3,
        (
            "PASSIVE: At the end of your turn, if a Unit was destroyed "
            "this turn, draw 2 cards."
        ),
    ),
    "CursebrandAdept": card(
        "Cursebrand Adept",
        1,
        3,
        1,
        "ON PLAY: CURSE an opposing Unit.",
    ),
    "GravelineSpite": card(
        "Graveline Spite",
        1,
        2,
        2,
        (
            "ON DEATH: Deal 3 damage to the opposing Unit in this Unit's "
            "column."
        ),
    ),
    "RuinTithekeeper": card(
        "Ruin Tithekeeper",
        1,
        1,
        3,
        (
            "PASSIVE: Whenever a Unit is destroyed by an effect, gain "
            "1 Aether."
        ),
    ),
    "HexfangStalker": card(
        "Hexfang Stalker",
        1,
        2,
        2,
        (
            "PASSIVE: When this Unit damages an opposing Unit, CURSE "
            "that Unit."
        ),
    ),
    "CurseboundReaper": card(
        "Cursebound Reaper",
        1,
        1,
        4,
        "ON DEATH: Destroy a CURSED Unit.",
    ),
    "GloamtitheCollector": card(
        "Gloamtithe Collector",
        2,
        3,
        4,
        (
            "DEATHWATCH: If that Unit was CURSED, gain Aether equal "
            "to its Cost."
        ),
    ),
    "MaledictionColossus": card(
        "Malediction Colossus",
        2,
        3,
        3,
        (
            "PASSIVE: This Unit gains +3/+3 for each CURSED Unit on "
            "either field."
        ),
    ),
    "GravewakeIntruder": card(
        "Gravewake Intruder",
        3,
        2,
        4,
        (
            "WHEN A UNIT IS DESTROYED BY AN EFFECT: You may pay this "
            "card's Cost to play it from your graveyard."
        ),
    ),
    "DirgeboonMedium": card(
        "Dirgeboon Medium",
        2,
        3,
        4,
        (
            "ON PLAY: Give a Unit you control \"DEATHWATCH: This Unit "
            "gains +2/+2.\""
        ),
    ),
    "GravepriceArbiter": card(
        "Graveprice Arbiter",
        3,
        4,
        5,
        (
            "ON PLAY: You may destroy a Unit you control. If you do, "
            "destroy an opposing Unit with the same Cost."
        ),
    ),
    "UndyingWretch": card(
        "Undying Wretch",
        1,
        1,
        1,
        (
            "WHEN DESTROYED BY AN EFFECT: You may play this card from "
            "your graveyard for 0 Aether."
        ),
    ),
    "NightmarketRecruiter": card(
        "Nightmarket Recruiter",
        2,
        5,
        3,
        (
            "ON PLAY: Add a Cost 1 Dark Unit from your deck to your hand, "
            "then discard 1 card."
        ),
    ),
    "DirgeboltWatcher": card(
        "Dirgebolt Watcher",
        3,
        4,
        7,
        "DEATHWATCH: Deal 1 damage to an opposing Unit.",
    ),
    "HexwakeRevenant": card(
        "Hexwake Revenant",
        3,
        2,
        3,
        (
            "WHEN A CURSED UNIT IS DESTROYED: You may play this card "
            "from your hand or graveyard for 0 Aether."
        ),
    ),
    "DreadhexGuardian": card(
        "Dreadhex Guardian",
        3,
        3,
        4,
        "WHEN DESTROYED BY AN EFFECT: CURSE an opposing Unit.\nTAUNT.",
    ),
    "CryptlordUsurper": card(
        "Cryptlord Usurper",
        4,
        6,
        7,
        (
            "ON PLAY: Play a Unit from either graveyard on your field "
            "for 0 Aether."
        ),
    ),
    "SepulcherDevourer": card(
        "Sepulcher Devourer",
        3,
        7,
        6,
        (
            "ON DEATH: You may play another Unit with Cost 3 or less "
            "from your graveyard for 0 Aether."
        ),
    ),
}

# Backward-compatible name used by older rapid-card build invocations.
REQUESTED_CARDS = CARD_MANIFEST


def make_filter(
    *,
    owner=unreal.TCGEffectTargetMode.CONTROLLER,
    location=unreal.TCGCardLocation.NONE,
    allowed_locations=None,
    require_top=False,
    exclude_source=False,
    exclude_source_unit=False,
    require_element=False,
    required_element=unreal.TCGCardElement.WATER,
    require_card_kind=False,
    required_card_kind=unreal.TCGCardKind.UNIT,
    require_same_cost_as_first=False,
    require_minimum_cost=False,
    minimum_cost=0,
    require_maximum_cost=False,
    maximum_cost=0,
    require_cursed=False,
):
    """Construct a complete reusable filter without mutating a UStruct."""
    return unreal.TCGEffectTargetFilter(
        owner_mode=owner,
        required_location=location,
        allowed_locations=list(allowed_locations or []),
        require_top_card=require_top,
        exclude_source_card=exclude_source,
        exclude_source_unit=exclude_source_unit,
        require_element=require_element,
        required_element=required_element,
        require_card_kind=require_card_kind,
        required_card_kind=required_card_kind,
        require_same_cost_as_first_selected_target=require_same_cost_as_first,
        require_minimum_cost=require_minimum_cost,
        minimum_cost=minimum_cost,
        require_maximum_cost=require_maximum_cost,
        maximum_cost=maximum_cost,
        require_cursed=require_cursed,
    )


def make_step(
    step_type,
    *,
    timing=unreal.TCGEffectStepTiming.RESOLUTION,
    target=unreal.TCGEffectTargetMode.NONE,
    selected_target_step_index=-1,
    secondary_selected_target_step_index=-1,
    value=0,
    value_offset=0,
    value_mode=unreal.TCGEffectValueMode.FIXED,
    selection=unreal.TCGEffectSelectionMode.AUTOMATIC,
    choice_player=unreal.TCGEffectChoicePlayer.CONTROLLER,
    can_decline=False,
    requires_previous=False,
    revalidate_target_at_resolution=True,
    defer_target_availability_until_resolution=False,
    allow_occupied_play_zones=False,
    transfer_control_to_effect_controller=False,
    require_actual_destruction=False,
    target_filter=None,
    secondary_target_filter=None,
):
    kwargs = {
        "step_type": step_type,
        "timing": timing,
        "target_mode": target,
        "selected_target_step_index": selected_target_step_index,
        "secondary_selected_target_step_index": (
            secondary_selected_target_step_index
        ),
        "value": value,
        "value_offset": value_offset,
        "value_mode": value_mode,
        "selection_mode": selection,
        "choice_player": choice_player,
        "can_decline": can_decline,
        "requires_previous_step_success": requires_previous,
        "revalidate_target_at_resolution": revalidate_target_at_resolution,
        "defer_target_availability_until_resolution": (
            defer_target_availability_until_resolution
        ),
        "allow_occupied_play_zones": allow_occupied_play_zones,
        "transfer_control_to_effect_controller": (
            transfer_control_to_effect_controller
        ),
        "require_actual_destruction": require_actual_destruction,
    }
    if target_filter is not None:
        kwargs["target_filter"] = target_filter
    if secondary_target_filter is not None:
        kwargs["secondary_target_filter"] = secondary_target_filter
    return unreal.TCGEffectStep(**kwargs)


def make_effect(
    definition_id,
    trigger,
    effect_suffix,
    steps,
    *,
    rules_text=None,
    source_filter=None,
    trigger_filter=None,
    optional=False,
    once_per_event=False,
    resolve_immediately_as_passive=False,
    display_as_passive=False,
    require_unit_destroyed_this_action_turn=False,
):
    kwargs = {
        "display_name": "",
        "rules_text": rules_text or CARD_MANIFEST[definition_id]["rules_text"],
        "trigger": trigger,
        "effect_id": unreal.Name(f"{definition_id}_{effect_suffix}"),
        "steps": steps,
        "optional": optional,
        "once_per_event": once_per_event,
        "resolve_immediately_as_passive": resolve_immediately_as_passive,
        "display_as_passive": display_as_passive,
        "require_unit_destroyed_this_action_turn": (
            require_unit_destroyed_this_action_turn
        ),
    }
    if source_filter is not None:
        kwargs["use_source_filter"] = True
        kwargs["source_filter"] = source_filter
    if trigger_filter is not None:
        kwargs["trigger_filter"] = trigger_filter
    return unreal.TCGCardEffectRef(**kwargs)


def board_source_filter():
    return make_filter(
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
        require_card_kind=True,
    )


def own_graveyard_source_filter():
    return make_filter(
        location=unreal.TCGCardLocation.GRAVEYARD,
        require_card_kind=True,
    )


def unit_event_filter(*, cursed=False):
    return make_filter(
        owner=unreal.TCGEffectTargetMode.ANY_PLAYER,
        location=unreal.TCGCardLocation.NONE,
        require_card_kind=True,
        require_cursed=cursed,
    )


def allied_unit_filter(*, dark=False):
    return make_filter(
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
        require_element=dark,
        required_element=unreal.TCGCardElement.DARK,
        require_card_kind=True,
    )


def opposing_unit_filter(*, same_cost_as_first=False):
    return make_filter(
        owner=unreal.TCGEffectTargetMode.OPPONENT,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
        require_card_kind=True,
        require_same_cost_as_first=same_cost_as_first,
    )


def select_target(target_mode, target_filter, *, can_decline=False):
    return make_step(
        unreal.TCGEffectStepType.SELECT_TARGET,
        timing=unreal.TCGEffectStepTiming.ACTIVATION_TARGET,
        target=target_mode,
        selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
        can_decline=can_decline,
        target_filter=target_filter,
    )


def make_gravewatch_familiar_effects():
    return [
        make_effect(
            "GravewatchFamiliar",
            unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED,
            "DeathwatchGrowth",
            [
                make_step(
                    unreal.TCGEffectStepType.MODIFY_ATTACK,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                    value=1,
                )
            ],
            source_filter=board_source_filter(),
            trigger_filter=unit_event_filter(),
        )
    ]


def make_gloamtithe_supplicant_effects():
    return [
        make_effect(
            "GloamtitheSupplicant",
            unreal.TCGEffectTrigger.ON_PLAY,
            "DarkOffering",
            [
                select_target(
                    unreal.TCGEffectTargetMode.CONTROLLER,
                    allied_unit_filter(dark=True),
                ),
                make_step(
                    unreal.TCGEffectStepType.DESTROY_UNIT,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                ),
                make_step(
                    unreal.TCGEffectStepType.GAIN_AETHER,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    value=2,
                    requires_previous=True,
                ),
            ],
            source_filter=board_source_filter(),
        )
    ]


def make_grim_bargainer_effects():
    return [
        make_effect(
            "GrimBargainer",
            unreal.TCGEffectTrigger.ON_PLAY,
            "DarkBargain",
            [
                select_target(
                    unreal.TCGEffectTargetMode.CONTROLLER,
                    allied_unit_filter(),
                ),
                make_step(
                    unreal.TCGEffectStepType.DESTROY_UNIT,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                ),
                make_step(
                    unreal.TCGEffectStepType.DRAW_CARDS,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    value=2,
                    requires_previous=True,
                ),
            ],
            source_filter=board_source_filter(),
        )
    ]


def make_duskfall_chronicler_effects():
    return [
        make_effect(
            "DuskfallChronicler",
            unreal.TCGEffectTrigger.ON_CONTROLLER_TURN_END,
            "EndTurnChronicle",
            [
                make_step(
                    unreal.TCGEffectStepType.DRAW_CARDS,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    value=2,
                )
            ],
            source_filter=board_source_filter(),
            display_as_passive=True,
            require_unit_destroyed_this_action_turn=True,
        )
    ]


def make_cursebrand_adept_effects():
    return [
        make_effect(
            "CursebrandAdept",
            unreal.TCGEffectTrigger.ON_PLAY,
            "Cursebrand",
            [
                select_target(
                    unreal.TCGEffectTargetMode.OPPONENT,
                    opposing_unit_filter(),
                ),
                make_step(
                    unreal.TCGEffectStepType.APPLY_CURSE,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                ),
            ],
            source_filter=board_source_filter(),
        )
    ]


def make_graveline_spite_effects():
    return [
        make_effect(
            "GravelineSpite",
            unreal.TCGEffectTrigger.ON_DESTROYED,
            "GravelineBlast",
            [
                make_step(
                    unreal.TCGEffectStepType.DEAL_DAMAGE,
                    target=unreal.TCGEffectTargetMode.OPPOSITE_ZONE_UNIT,
                    value=3,
                    target_filter=opposing_unit_filter(),
                )
            ],
            source_filter=own_graveyard_source_filter(),
        )
    ]


def make_ruin_tithekeeper_effects():
    return [
        make_effect(
            "RuinTithekeeper",
            unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED_BY_EFFECT,
            "RuinTithe",
            [
                make_step(
                    unreal.TCGEffectStepType.GAIN_AETHER,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    value=1,
                )
            ],
            source_filter=board_source_filter(),
            trigger_filter=unit_event_filter(),
            display_as_passive=True,
        )
    ]


def make_hexfang_stalker_effects():
    return [
        make_effect(
            "HexfangStalker",
            unreal.TCGEffectTrigger.NONE,
            "VenomousCurse",
            [
                make_step(
                    unreal.TCGEffectStepType.CURSE_UNIT_DAMAGED_BY_THIS,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                )
            ],
            source_filter=board_source_filter(),
            display_as_passive=True,
        )
    ]


def make_cursebound_reaper_effects():
    cursed_unit = make_filter(
        owner=unreal.TCGEffectTargetMode.ANY_PLAYER,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
        exclude_source_unit=True,
        require_card_kind=True,
        require_cursed=True,
    )
    return [
        make_effect(
            "CurseboundReaper",
            unreal.TCGEffectTrigger.ON_DESTROYED,
            "ReapTheCursed",
            [
                select_target(unreal.TCGEffectTargetMode.ANY_PLAYER, cursed_unit),
                make_step(
                    unreal.TCGEffectStepType.DESTROY_UNIT,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                    require_actual_destruction=True,
                ),
            ],
            source_filter=own_graveyard_source_filter(),
        )
    ]


def make_gloamtithe_collector_effects():
    return [
        make_effect(
            "GloamtitheCollector",
            unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED,
            "CursedTithe",
            [
                make_step(
                    unreal.TCGEffectStepType.GAIN_AETHER,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    value_mode=unreal.TCGEffectValueMode.TRIGGER_TARGET_COST,
                )
            ],
            source_filter=board_source_filter(),
            trigger_filter=unit_event_filter(cursed=True),
        )
    ]


def make_malediction_colossus_effects():
    cursed_field_unit = make_filter(
        owner=unreal.TCGEffectTargetMode.ANY_PLAYER,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
        require_card_kind=True,
        require_cursed=True,
    )
    return [
        make_effect(
            "MaledictionColossus",
            unreal.TCGEffectTrigger.NONE,
            "MaledictionMass",
            [
                make_step(
                    unreal.TCGEffectStepType.MODIFY_ATTACK,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                    value=3,
                    value_mode=(
                        unreal.TCGEffectValueMode.CARDS_MATCHING_TARGET_FILTER
                    ),
                    target_filter=cursed_field_unit,
                ),
                make_step(
                    unreal.TCGEffectStepType.MODIFY_DEFENSE,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                    value=3,
                    value_mode=(
                        unreal.TCGEffectValueMode.CARDS_MATCHING_TARGET_FILTER
                    ),
                    target_filter=cursed_field_unit,
                ),
            ],
            source_filter=board_source_filter(),
            display_as_passive=True,
        )
    ]


def make_gravewake_intruder_effects():
    return [
        make_effect(
            "GravewakeIntruder",
            unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED_BY_EFFECT,
            "PaidGravewake",
            [
                make_step(
                    unreal.TCGEffectStepType.PLAY_SOURCE_FROM_GRAVEYARD_TO_EMPTY_ZONE_PAY_AETHER,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                    selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
                    allow_occupied_play_zones=True,
                )
            ],
            source_filter=own_graveyard_source_filter(),
            trigger_filter=unit_event_filter(),
            optional=True,
            once_per_event=True,
        )
    ]


def make_dirgeboon_medium_effects():
    return [
        make_effect(
            "DirgeboonMedium",
            unreal.TCGEffectTrigger.ON_PLAY,
            "BestowDeathwatch",
            [
                select_target(
                    unreal.TCGEffectTargetMode.CONTROLLER,
                    allied_unit_filter(),
                ),
                make_step(
                    unreal.TCGEffectStepType.GRANT_DEATHWATCH_STAT_BOOST,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                    value=2,
                    value_offset=2,
                ),
            ],
            source_filter=board_source_filter(),
        )
    ]


def make_graveprice_arbiter_effects():
    return [
        make_effect(
            "GravepriceArbiter",
            unreal.TCGEffectTrigger.ON_PLAY,
            "EqualPrice",
            [
                select_target(
                    unreal.TCGEffectTargetMode.CONTROLLER,
                    allied_unit_filter(),
                ),
                select_target(
                    unreal.TCGEffectTargetMode.OPPONENT,
                    opposing_unit_filter(same_cost_as_first=True),
                ),
                make_step(
                    unreal.TCGEffectStepType.DESTROY_UNIT,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                    require_actual_destruction=True,
                ),
                make_step(
                    unreal.TCGEffectStepType.DESTROY_UNIT,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=1,
                    requires_previous=True,
                    require_actual_destruction=True,
                ),
            ],
            source_filter=board_source_filter(),
            optional=True,
        )
    ]


def make_undying_wretch_effects():
    return [
        make_effect(
            "UndyingWretch",
            unreal.TCGEffectTrigger.ON_DESTROYED_BY_EFFECT,
            "UnquietReturn",
            [
                make_step(
                    unreal.TCGEffectStepType.PLAY_SOURCE_TO_ZONE,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                    selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
                    allow_occupied_play_zones=True,
                )
            ],
            source_filter=own_graveyard_source_filter(),
            optional=True,
        )
    ]


def make_nightmarket_recruiter_effects():
    cost_one_dark_unit_in_deck = make_filter(
        location=unreal.TCGCardLocation.DECK,
        require_element=True,
        required_element=unreal.TCGCardElement.DARK,
        require_card_kind=True,
        require_minimum_cost=True,
        minimum_cost=1,
        require_maximum_cost=True,
        maximum_cost=1,
    )
    return [
        make_effect(
            "NightmarketRecruiter",
            unreal.TCGEffectTrigger.ON_PLAY,
            "NightmarketSearch",
            [
                select_target(
                    unreal.TCGEffectTargetMode.CONTROLLER,
                    cost_one_dark_unit_in_deck,
                ),
                make_step(
                    unreal.TCGEffectStepType.MOVE_SELECTED_TARGETS_TO_HAND,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                ),
                make_step(
                    unreal.TCGEffectStepType.DISCARD_CARDS,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    value=1,
                    selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
                    requires_previous=True,
                ),
            ],
            source_filter=board_source_filter(),
        )
    ]


def make_dirgebolt_watcher_effects():
    return [
        make_effect(
            "DirgeboltWatcher",
            unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED,
            "Dirgebolt",
            [
                select_target(
                    unreal.TCGEffectTargetMode.OPPONENT,
                    opposing_unit_filter(),
                ),
                make_step(
                    unreal.TCGEffectStepType.DEAL_DAMAGE,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                    value=1,
                ),
            ],
            source_filter=board_source_filter(),
            trigger_filter=unit_event_filter(),
        )
    ]


def make_hexwake_revenant_effects():
    hand_or_graveyard = make_filter(
        location=unreal.TCGCardLocation.NONE,
        allowed_locations=[
            unreal.TCGCardLocation.HAND,
            unreal.TCGCardLocation.GRAVEYARD,
        ],
        require_card_kind=True,
    )
    return [
        make_effect(
            "HexwakeRevenant",
            unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED,
            "CursedWake",
            [
                make_step(
                    unreal.TCGEffectStepType.PLAY_SOURCE_TO_ZONE,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                    selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
                    allow_occupied_play_zones=True,
                )
            ],
            source_filter=hand_or_graveyard,
            trigger_filter=unit_event_filter(cursed=True),
            optional=True,
            once_per_event=True,
        )
    ]


def make_dreadhex_guardian_effects():
    return [
        make_effect(
            "DreadhexGuardian",
            unreal.TCGEffectTrigger.ON_DESTROYED_BY_EFFECT,
            "DyingHex",
            [
                select_target(
                    unreal.TCGEffectTargetMode.OPPONENT,
                    opposing_unit_filter(),
                ),
                make_step(
                    unreal.TCGEffectStepType.APPLY_CURSE,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                ),
            ],
            rules_text=(
                "WHEN DESTROYED BY AN EFFECT: CURSE an opposing Unit."
            ),
            source_filter=own_graveyard_source_filter(),
        ),
        make_effect(
            "DreadhexGuardian",
            unreal.TCGEffectTrigger.NONE,
            "Taunt",
            [
                make_step(
                    unreal.TCGEffectStepType.TAUNT,
                    target=unreal.TCGEffectTargetMode.SOURCE_CARD,
                )
            ],
            rules_text="TAUNT.",
            source_filter=board_source_filter(),
        ),
    ]


def make_cryptlord_usurper_effects():
    either_graveyard_unit = make_filter(
        owner=unreal.TCGEffectTargetMode.ANY_PLAYER,
        location=unreal.TCGCardLocation.GRAVEYARD,
        require_card_kind=True,
    )
    return [
        make_effect(
            "CryptlordUsurper",
            unreal.TCGEffectTrigger.ON_PLAY,
            "UsurpTheDead",
            [
                select_target(
                    unreal.TCGEffectTargetMode.ANY_PLAYER,
                    either_graveyard_unit,
                ),
                make_step(
                    unreal.TCGEffectStepType.PLAY_SELECTED_TARGET_TO_ZONE,
                    target=unreal.TCGEffectTargetMode.SELECTED_TARGET,
                    selected_target_step_index=0,
                    selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
                    allow_occupied_play_zones=True,
                    transfer_control_to_effect_controller=True,
                ),
            ],
            source_filter=board_source_filter(),
        )
    ]


def make_sepulcher_devourer_effects():
    other_low_cost_graveyard_unit = make_filter(
        location=unreal.TCGCardLocation.GRAVEYARD,
        exclude_source=True,
        require_card_kind=True,
        require_maximum_cost=True,
        maximum_cost=3,
    )
    return [
        make_effect(
            "SepulcherDevourer",
            unreal.TCGEffectTrigger.ON_DESTROYED,
            "FinalFeast",
            [
                make_step(
                    unreal.TCGEffectStepType.PLAY_GRAVEYARD_CARD_TO_ZONE,
                    target=unreal.TCGEffectTargetMode.CONTROLLER,
                    selection=unreal.TCGEffectSelectionMode.PLAYER_CHOICE,
                    allow_occupied_play_zones=True,
                    target_filter=other_low_cost_graveyard_unit,
                )
            ],
            # On Death links activate after the destruction transaction has
            # committed, so their physical source is already in the graveyard.
            source_filter=own_graveyard_source_filter(),
            optional=True,
        )
    ]


EFFECT_BUILDERS = {
    "GravewatchFamiliar": make_gravewatch_familiar_effects,
    "GloamtitheSupplicant": make_gloamtithe_supplicant_effects,
    "GrimBargainer": make_grim_bargainer_effects,
    "DuskfallChronicler": make_duskfall_chronicler_effects,
    "CursebrandAdept": make_cursebrand_adept_effects,
    "GravelineSpite": make_graveline_spite_effects,
    "RuinTithekeeper": make_ruin_tithekeeper_effects,
    "HexfangStalker": make_hexfang_stalker_effects,
    "CurseboundReaper": make_cursebound_reaper_effects,
    "GloamtitheCollector": make_gloamtithe_collector_effects,
    "MaledictionColossus": make_malediction_colossus_effects,
    "GravewakeIntruder": make_gravewake_intruder_effects,
    "DirgeboonMedium": make_dirgeboon_medium_effects,
    "GravepriceArbiter": make_graveprice_arbiter_effects,
    "UndyingWretch": make_undying_wretch_effects,
    "NightmarketRecruiter": make_nightmarket_recruiter_effects,
    "DirgeboltWatcher": make_dirgebolt_watcher_effects,
    "HexwakeRevenant": make_hexwake_revenant_effects,
    "DreadhexGuardian": make_dreadhex_guardian_effects,
    "CryptlordUsurper": make_cryptlord_usurper_effects,
    "SepulcherDevourer": make_sepulcher_devourer_effects,
}


FILTER_PROPERTIES = (
    "owner_mode",
    "required_location",
    "allowed_locations",
    "require_top_card",
    "require_element",
    "required_element",
    "exclude_source_card",
    "exclude_source_unit",
    "require_same_material_count_as_first_selected_target",
    "require_same_cost_as_first_selected_target",
    "require_material_count",
    "required_material_count",
    "require_minimum_material_count",
    "minimum_material_count",
    "require_minimum_cost",
    "minimum_cost",
    "require_maximum_cost",
    "maximum_cost",
    "name_contains",
    "name_contains_any",
    "excluded_name_contains_any",
    "require_adjacent_to_source_zone",
    "require_printed_on_play_effect",
    "require_not_burning",
    "require_card_kind",
    "required_card_kind",
    "require_cursed",
)

STEP_PROPERTIES = (
    "step_type",
    "target_mode",
    "selected_target_step_index",
    "secondary_selected_target_step_index",
    "value",
    "burn_damage_per_tick",
    "value_offset",
    "minimum_matching_card_count",
    "value_mode",
    "selection_mode",
    "choice_player",
    "required_filtered_selection_count",
    "can_decline",
    "requires_previous_step_success",
    "allow_partial_success",
    "ignore_placement_cost_restriction",
    "ignore_placement_element_restriction",
    "timing",
    "revalidate_target_at_resolution",
    "defer_target_availability_until_resolution",
    "allow_occupied_play_zones",
    "transfer_control_to_effect_controller",
    "require_actual_destruction",
)

EFFECT_PROPERTIES = (
    "display_name",
    "rules_text",
    "trigger",
    "effect_id",
    "optional",
    "resolve_immediately_as_passive",
    "display_as_passive",
    "phase_requirement",
    "once_per_turn",
    "once_per_event",
    "require_source_destroyed_by_battle_this_round",
    "minimum_controller_field_cards_sent_to_graveyard_this_round",
    "minimum_controller_field_cards_sent_to_graveyard_during_battle",
    "global_deck_event_scope",
    "use_source_filter",
    "require_unit_destroyed_this_action_turn",
)


def normalize_property(value):
    if isinstance(value, str) or type(value).__name__ in ("Name", "Text"):
        return str(value)
    try:
        return [normalize_property(item) for item in value]
    except TypeError:
        return value


def assert_property_equal(
    definition_id,
    context,
    actual_object,
    expected_object,
    property_name,
):
    actual = normalize_property(actual_object.get_editor_property(property_name))
    expected = normalize_property(
        expected_object.get_editor_property(property_name)
    )
    if actual != expected:
        raise RuntimeError(
            f"{definition_id} {context} failed {property_name} validation: "
            f"expected={expected!r} actual={actual!r}"
        )


def validate_filter(definition_id, actual_filter, expected_filter, context):
    for property_name in FILTER_PROPERTIES:
        assert_property_equal(
            definition_id,
            context,
            actual_filter,
            expected_filter,
            property_name,
        )


def load_shared_placeholder_art():
    texture = unreal.EditorAssetLibrary.load_asset(SHARED_PLACEHOLDER_ART_PATH)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError(
            f"Missing shared placeholder Texture2D: {SHARED_PLACEHOLDER_ART_PATH}"
        )
    return texture


def load_or_create_card(definition_id):
    asset_name = f"DA_{definition_id}"
    asset_path = f"{DATA_PATH}/{asset_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        result = unreal.EditorAssetLibrary.load_asset(asset_path)
        if not isinstance(result, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Asset is not a card definition: {asset_path}")
        return result

    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.TCG_CardDefinition)
    result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        asset_name,
        DATA_PATH,
        unreal.TCG_CardDefinition,
        factory,
    )
    if result is None:
        raise RuntimeError(f"Could not create card definition: {asset_path}")
    return result


def validate_card(card_asset, definition_id, specification, expected_effects):
    expected_values = {
        "card_definition_id": definition_id,
        "display_name": specification["display_name"],
        "cost": specification["cost"],
        "base_attack": specification["attack"],
        "base_defense": specification["defense"],
        "description": specification["rules_text"],
    }
    for property_name, expected in expected_values.items():
        actual = normalize_property(card_asset.get_editor_property(property_name))
        if actual != expected:
            raise RuntimeError(
                f"{definition_id} failed {property_name} validation: "
                f"expected={expected!r} actual={actual!r}"
            )

    if card_asset.get_editor_property("element") != specification["element"]:
        raise RuntimeError(f"{definition_id} failed Element validation")
    if card_asset.get_editor_property("card_kind") != unreal.TCGCardKind.UNIT:
        raise RuntimeError(f"{definition_id} failed CardKind validation")

    actual_art = card_asset.get_editor_property("card_art")
    if actual_art is None or actual_art.get_path_name().split(".")[0] != (
        SHARED_PLACEHOLDER_ART_PATH
    ):
        raise RuntimeError(
            f"{definition_id} failed exact shared placeholder-art validation"
        )

    actual_effects = list(card_asset.get_editor_property("effects"))
    if len(actual_effects) != len(expected_effects):
        raise RuntimeError(f"{definition_id} failed effect-count validation")

    for effect_index, (actual_effect, expected_effect) in enumerate(
        zip(actual_effects, expected_effects)
    ):
        effect_context = f"effect {effect_index}"
        for property_name in EFFECT_PROPERTIES:
            assert_property_equal(
                definition_id,
                effect_context,
                actual_effect,
                expected_effect,
                property_name,
            )

        validate_filter(
            definition_id,
            actual_effect.get_editor_property("trigger_filter"),
            expected_effect.get_editor_property("trigger_filter"),
            f"{effect_context} trigger filter",
        )
        validate_filter(
            definition_id,
            actual_effect.get_editor_property("source_filter"),
            expected_effect.get_editor_property("source_filter"),
            f"{effect_context} source filter",
        )

        actual_steps = list(actual_effect.get_editor_property("steps"))
        expected_steps = list(expected_effect.get_editor_property("steps"))
        if len(actual_steps) != len(expected_steps):
            raise RuntimeError(
                f"{definition_id} {effect_context} failed step-count validation"
            )

        for step_index, (actual_step, expected_step) in enumerate(
            zip(actual_steps, expected_steps)
        ):
            step_context = f"{effect_context} step {step_index}"
            for property_name in STEP_PROPERTIES:
                assert_property_equal(
                    definition_id,
                    step_context,
                    actual_step,
                    expected_step,
                    property_name,
                )
            validate_filter(
                definition_id,
                actual_step.get_editor_property("target_filter"),
                expected_step.get_editor_property("target_filter"),
                f"{step_context} target filter",
            )
            validate_filter(
                definition_id,
                actual_step.get_editor_property("secondary_target_filter"),
                expected_step.get_editor_property("secondary_target_filter"),
                f"{step_context} secondary target filter",
            )


def build_requested_cards():
    if len(CARD_MANIFEST) < 21:
        raise RuntimeError(
            f"Expected at least the complete 21-card rapid set, got "
            f"{len(CARD_MANIFEST)}"
        )
    if set(CARD_MANIFEST) != set(EFFECT_BUILDERS):
        missing_builders = sorted(set(CARD_MANIFEST) - set(EFFECT_BUILDERS))
        missing_cards = sorted(set(EFFECT_BUILDERS) - set(CARD_MANIFEST))
        raise RuntimeError(
            "Every requested card must have exactly one effect builder: "
            f"missing_builders={missing_builders} missing_cards={missing_cards}"
        )

    placeholder_art = load_shared_placeholder_art()
    for definition_id, specification in CARD_MANIFEST.items():
        effects = EFFECT_BUILDERS[definition_id]()
        card_asset = load_or_create_card(definition_id)
        card_asset.set_editor_property(
            "card_definition_id", unreal.Name(definition_id)
        )
        card_asset.set_editor_property("display_name", specification["display_name"])
        card_asset.set_editor_property("card_art", placeholder_art)
        card_asset.set_editor_property("element", specification["element"])
        card_asset.set_editor_property("card_kind", unreal.TCGCardKind.UNIT)
        card_asset.set_editor_property("traits", [])
        card_asset.set_editor_property("cost", specification["cost"])
        card_asset.set_editor_property("base_attack", specification["attack"])
        card_asset.set_editor_property("base_defense", specification["defense"])
        card_asset.set_editor_property("description", specification["rules_text"])
        card_asset.set_editor_property("effects", effects)
        unreal.EditorAssetLibrary.save_loaded_asset(
            card_asset, only_if_is_dirty=False
        )

        reloaded = unreal.EditorAssetLibrary.load_asset(card_asset.get_path_name())
        if not isinstance(reloaded, unreal.TCG_CardDefinition):
            raise RuntimeError(
                f"Saved asset is not a card definition: {card_asset.get_path_name()}"
            )
        validate_card(reloaded, definition_id, specification, effects)
        unreal.log(
            "TCG_REQUESTED_CARD validated "
            f"{reloaded.get_path_name()} Cost={specification['cost']} "
            f"ATK={specification['attack']} DEF={specification['defense']}"
        )

    unreal.EditorAssetLibrary.save_directory(
        DATA_PATH,
        only_if_is_dirty=False,
        recursive=False,
    )
    unreal.log(
        f"TCG_REQUESTED_CARD PASS cards={len(CARD_MANIFEST)} "
        f"placeholder={SHARED_PLACEHOLDER_ART_PATH}"
    )


build_requested_cards()
