"""Build the complete thirty-card TCG catalog through Unreal's asset API.

Run this script with UnrealEditor-Cmd after compiling TCGProjectEditor. It is
idempotent: the thirty assets are created or updated in place. Normal runs are
update-only. The historical destructive migration is opt-in through
``--migrate-legacy`` and remains deliberately last: every new card and the
complete Data folder inventory must validate before any exact legacy card
definition is deleted.

Artwork is reused from the project-owned textures in /Game/Art/Cards. This
script never deletes or renames art assets.
"""

import sys

import unreal


DATA_PATH = "/Game/Data"
ART_PATH = "/Game/Art/Cards"
REMOVED_CARD_PATHS = frozenset(
    {
        f"{DATA_PATH}/DA_DawnmendEnvoy",
        f"{DATA_PATH}/DA_FlamecountAdept",
        f"{DATA_PATH}/DA_StonechantChronicler",
    }
)


# The exact legacy catalog superseded by the current authored set: 25 Fire,
# 25 Water, and 20 Dark definitions.
# Keep this explicit so a future asset can never be swept up by a broad delete.
LEGACY_CARD_IDS = frozenset(
    {
        "Abyssoth",
        "AshcoilCurator",
        "AshenRekindler",
        "AshenScavenger",
        "AshguardInterceptor",
        "AshreturnSalvager",
        "BlazeboundVanguard",
        "BoneweftHost",
        "Breakwater",
        "Brinewisp",
        "CarrionStitcher",
        "CatacombMarshal",
        "CinderlinkFamiliar",
        "CinderpathConduit",
        "CinderRallyist",
        "CindersealImp",
        "CinderwakeRescuer",
        "CinderwatchKeeper",
        "CryptcallStray",
        "CryptgateSovereign",
        "DeathlessCourier",
        "Dirgescale",
        "DreadboneReaper",
        "Drownchorus",
        "DuskfireStrider",
        "EmbercrestHerald",
        "EmberglassSeer",
        "EmberloopFamiliar",
        "EmbertradeBroker",
        "EmberwatchReviver",
        "FoamwakeMartyr",
        "FurnaceArchivist",
        "Glassfin",
        "GloamhandMedium",
        "GravebellFamiliar",
        "GraveboundRevenant",
        "GraveflameRevenant",
        "GravegateKindler",
        "GravetideFry",
        "Gyrebreaker",
        "HearthsiftAdept",
        "HollowwakeUndertaker",
        "InfernoAscendant",
        "Lanternmaw",
        "Luminid",
        "Marrowdeep",
        "Mirechant",
        "Mourncurrent",
        "MourningInterdictor",
        "NecropolisColossus",
        "NightsoilArchivist",
        "Nyctoshade",
        "OssuaryHexer",
        "PaleCovenant",
        "PelagicSovereign",
        "PyreboundResponder",
        "PyreheartChanneler",
        "ReefboundCurator",
        "Ripplemare",
        "Rusalka",
        "SepulcherShepherd",
        "Shadewell",
        "Shoalheart",
        "Siltveil",
        "TideglassOracle",
        "Tidelorn",
        "Tidewinder",
        "TombmawExecutioner",
        "WakeborneAcolyte",
        "WildfireAvenger",
    }
)


# Explicit card specifications. Keep these authored Cost/ATK/DEF values as the
# source of truth rather than deriving them from generic cost-band anchors.
# (DisplayName, Element, Cost, ATK, DEF, reused art texture)
FIRE_CARD_MANIFEST = {
    "CinderwakeMartyr": (
        "Cinderwake Martyr",
        unreal.TCGCardElement.FIRE,
        1,
        1,
        3,
        "T_CardArt_GraveflameRevenant",
    ),
    "GravegateRekindler": (
        "Gravegate Rekindler",
        unreal.TCGCardElement.FIRE,
        1,
        1,
        2,
        "T_CardArt_GravegateKindler",
    ),
    "AshenDeathmark": (
        "Ashen Deathmark",
        unreal.TCGCardElement.FIRE,
        1,
        1,
        3,
        "T_CardArt_AshenRekindler",
    ),
    "EmberdartDuelist": (
        "Emberdart Duelist",
        unreal.TCGCardElement.FIRE,
        1,
        1,
        1,
        "T_CardArt_CinderRallyist",
    ),
    "CinderwakeSalvager": (
        "Cinderwake Salvager",
        unreal.TCGCardElement.FIRE,
        2,
        1,
        5,
        "T_CardArt_CinderwakeRescuer",
    ),
    "ScorchmendShaman": (
        "Scorchmend Shaman",
        unreal.TCGCardElement.FIRE,
        2,
        3,
        4,
        "T_CardArt_EmberwatchReviver",
    ),
    "GalecallArchivist": (
        "Galecall Archivist",
        unreal.TCGCardElement.FIRE,
        3,
        3,
        7,
        "T_CardArt_FurnaceArchivist",
    ),
    "NightfallExecutioner": (
        "Nightfall Executioner",
        unreal.TCGCardElement.DARK,
        3,
        4,
        4,
        "T_CardArt_Debug_Dark_Deck_B",
    ),
    "InfernoTriarch": (
        "Inferno Triarch",
        unreal.TCGCardElement.FIRE,
        3,
        2,
        7,
        "T_CardArt_InfernoAscendant",
    ),
    "EmberguardInterceptor": (
        "Emberguard Interceptor",
        unreal.TCGCardElement.FIRE,
        1,
        1,
        1,
        "T_CardArt_AshguardInterceptor",
    ),
    "BlazeboundBastion": (
        "Blazebound Bastion",
        unreal.TCGCardElement.FIRE,
        2,
        2,
        6,
        "T_CardArt_BlazeboundVanguard",
    ),
    "PyrebornResponder": (
        "Pyreborn Responder",
        unreal.TCGCardElement.FIRE,
        2,
        3,
        3,
        "T_CardArt_PyreboundResponder",
    ),
    "WildfireJuggernaut": (
        "Wildfire Juggernaut",
        unreal.TCGCardElement.FIRE,
        3,
        5,
        8,
        "T_CardArt_WildfireAvenger",
    ),
    "EmbercrestChanneler": (
        "Embercrest Channeler",
        unreal.TCGCardElement.FIRE,
        3,
        5,
        6,
        "T_CardArt_EmbercrestHerald",
    ),
    "TideglassCourier": (
        "Tideglass Courier",
        unreal.TCGCardElement.FIRE,
        4,
        6,
        6,
        "T_CardArt_Dreampool_Rusalka",
    ),
}


# Player 0's discard/graveyard Dark library. The first fourteen definitions
# build the 40-card main deck (thirteen three-copy cards and one singleton);
# Necropolis Sovereign is the three-copy Extra Deck card.
DARK_CARD_MANIFEST = {
    "GloamquillFamiliar": (
        "Gloamquill Familiar",
        unreal.TCGCardElement.DARK,
        1,
        1,
        2,
        "T_CardArt_Debug_Dark_Deck_A",
    ),
    "GravesiftAcolyte": (
        "Gravesift Acolyte",
        unreal.TCGCardElement.DARK,
        1,
        1,
        3,
        "T_CardArt_HearthsiftAdept",
    ),
    "NullgateInitiate": (
        "Nullgate Initiate",
        unreal.TCGCardElement.DARK,
        1,
        1,
        3,
        "T_CardArt_CinderlinkFamiliar",
    ),
    "DirgehandCourier": (
        "Dirgehand Courier",
        unreal.TCGCardElement.DARK,
        1,
        2,
        3,
        "T_CardArt_EmberloopFamiliar",
    ),
    "OssuaryBulwark": (
        "Ossuary Bulwark",
        unreal.TCGCardElement.DARK,
        1,
        1,
        3,
        "T_CardArt_Debug_Earth_Deck_A",
    ),
    "GloamreturnDuelist": (
        "Gloamreturn Duelist",
        unreal.TCGCardElement.DARK,
        2,
        3,
        4,
        "T_CardArt_CindersealImp",
    ),
    "NethersparkBroker": (
        "Netherspark Broker",
        unreal.TCGCardElement.DARK,
        2,
        2,
        5,
        "T_CardArt_EmbertradeBroker",
    ),
    "GraveledgerSavant": (
        "Graveledger Savant",
        unreal.TCGCardElement.DARK,
        2,
        3,
        5,
        "T_CardArt_EmberglassSeer",
    ),
    "SepulcherConductor": (
        "Sepulcher Conductor",
        unreal.TCGCardElement.DARK,
        2,
        2,
        6,
        "T_CardArt_DuskfireStrider",
    ),
    "CryptweaveMedium": (
        "Cryptweave Medium",
        unreal.TCGCardElement.DARK,
        2,
        2,
        4,
        "T_CardArt_Debug_Fire_Deck_B",
    ),
    "MournvaultCurator": (
        "Mournvault Curator",
        unreal.TCGCardElement.DARK,
        3,
        4,
        5,
        "T_CardArt_AshreturnSalvager",
    ),
    "DreadcourtWarden": (
        "Dreadcourt Warden",
        unreal.TCGCardElement.DARK,
        3,
        6,
        7,
        "T_CardArt_CinderwatchKeeper",
    ),
    "NightscriptBroker": (
        "Nightscript Broker",
        unreal.TCGCardElement.DARK,
        3,
        5,
        6,
        "T_CardArt_CinderpathConduit",
    ),
    "DeathboundRevenant": (
        "Deathbound Revenant",
        unreal.TCGCardElement.DARK,
        3,
        4,
        4,
        "T_CardArt_AshcoilCurator",
    ),
    "NecropolisSovereign": (
        "Necropolis Sovereign",
        unreal.TCGCardElement.DARK,
        4,
        8,
        8,
        "T_CardArt_PyreheartChanneler",
    ),
}


CARD_MANIFEST = {**FIRE_CARD_MANIFEST, **DARK_CARD_MANIFEST}


def make_filter(
    *,
    owner=unreal.TCGEffectTargetMode.CONTROLLER,
    location=unreal.TCGCardLocation.NONE,
    require_top=False,
    exclude_source=False,
    exclude_source_unit=False,
    require_adjacent_to_source_zone=False,
    require_printed_on_play_effect=False,
    require_not_burning=False,
    require_element=False,
    required_element=unreal.TCGCardElement.WATER,
    require_card_kind=False,
    required_card_kind=unreal.TCGCardKind.UNIT,
    require_minimum_cost=False,
    minimum_cost=0,
    require_maximum_cost=False,
    maximum_cost=0,
):
    """Construct an authored filter without mutating a temporary UStruct."""
    return unreal.TCGEffectTargetFilter(
        owner_mode=owner,
        required_location=location,
        require_top_card=require_top,
        exclude_source_card=exclude_source,
        exclude_source_unit=exclude_source_unit,
        require_adjacent_to_source_zone=require_adjacent_to_source_zone,
        require_printed_on_play_effect=require_printed_on_play_effect,
        require_not_burning=require_not_burning,
        require_element=require_element,
        required_element=required_element,
        require_card_kind=require_card_kind,
        required_card_kind=required_card_kind,
        require_minimum_cost=require_minimum_cost,
        minimum_cost=minimum_cost,
        require_maximum_cost=require_maximum_cost,
        maximum_cost=maximum_cost,
    )


def make_step(
    step_type,
    *,
    timing=unreal.TCGEffectStepTiming.RESOLUTION,
    target=unreal.TCGEffectTargetMode.NONE,
    selected_target_step_index=-1,
    value=0,
    value_mode=unreal.TCGEffectValueMode.FIXED,
    selection=unreal.TCGEffectSelectionMode.AUTOMATIC,
    choice_player=unreal.TCGEffectChoicePlayer.CONTROLLER,
    can_decline=False,
    allow_partial=False,
    requires_previous=False,
    defer_target_availability_until_resolution=False,
    target_filter=None,
    burn_damage_per_tick=None,
):
    kwargs = {
        "step_type": step_type,
        "timing": timing,
        "target_mode": target,
        "selected_target_step_index": selected_target_step_index,
        "value": value,
        "value_mode": value_mode,
        "selection_mode": selection,
        "choice_player": choice_player,
        "can_decline": can_decline,
        "allow_partial_success": allow_partial,
        "requires_previous_step_success": requires_previous,
        "defer_target_availability_until_resolution": defer_target_availability_until_resolution,
    }
    if target_filter is not None:
        kwargs["target_filter"] = target_filter
    if burn_damage_per_tick is not None:
        kwargs["burn_damage_per_tick"] = burn_damage_per_tick
    return unreal.TCGEffectStep(**kwargs)


def make_effect(
    trigger,
    effect_id,
    rules_text,
    steps,
    *,
    source_filter=None,
    trigger_filter=None,
    once_per_event=False,
    resolve_immediately_as_passive=False,
    display_as_passive=False,
    optional=False,
):
    kwargs = {
        "display_name": "",
        "rules_text": rules_text,
        "trigger": trigger,
        "effect_id": unreal.Name(effect_id),
        "steps": steps,
        "once_per_event": once_per_event,
        "resolve_immediately_as_passive": resolve_immediately_as_passive,
        "display_as_passive": display_as_passive,
        "optional": optional,
    }
    if source_filter is not None:
        kwargs["use_source_filter"] = True
        kwargs["source_filter"] = source_filter
    if trigger_filter is not None:
        kwargs["trigger_filter"] = trigger_filter
    return unreal.TCGCardEffectRef(**kwargs)


def load_art(asset_name):
    path = f"{ART_PATH}/{asset_name}"
    texture = unreal.EditorAssetLibrary.load_asset(path)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError(f"Missing reused Texture2D card art: {path}")
    return texture


def load_or_create_card(definition_id):
    asset_name = f"DA_{definition_id}"
    path = f"{DATA_PATH}/{asset_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        card = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(card, unreal.TCG_CardDefinition):
            raise RuntimeError(f"New catalog path is not a card definition: {path}")
        return card

    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.TCG_CardDefinition)
    card = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        asset_name,
        DATA_PATH,
        unreal.TCG_CardDefinition,
        factory,
    )
    if card is None:
        raise RuntimeError(f"Could not create card definition: {path}")
    return card


def authored_effects():
    controller = unreal.TCGEffectTargetMode.CONTROLLER
    opponent = unreal.TCGEffectTargetMode.OPPONENT
    any_player = unreal.TCGEffectTargetMode.ANY_PLAYER
    source = unreal.TCGEffectTargetMode.SOURCE_CARD
    trigger_target = unreal.TCGEffectTargetMode.TRIGGER_TARGET
    selected = unreal.TCGEffectTargetMode.SELECTED_TARGET
    choice = unreal.TCGEffectSelectionMode.PLAYER_CHOICE
    activation_requirement = unreal.TCGEffectStepTiming.ACTIVATION_REQUIREMENT
    activation_target = unreal.TCGEffectStepTiming.ACTIVATION_TARGET
    activation_cost = unreal.TCGEffectStepTiming.ACTIVATION_COST

    own_board_top = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
    )
    source_on_own_board = own_board_top
    source_in_own_hand = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.HAND,
    )
    enemy_board_top = make_filter(
        owner=opponent,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
    )
    either_board_top = make_filter(
        owner=any_player,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
    )
    non_burning_enemy_board_top = make_filter(
        owner=opponent,
        location=unreal.TCGCardLocation.BOARD,
        require_top=True,
        require_not_burning=True,
    )
    own_graveyard = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.GRAVEYARD,
    )
    own_fire_graveyard = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.GRAVEYARD,
        require_element=True,
        required_element=unreal.TCGCardElement.FIRE,
        require_card_kind=True,
        required_card_kind=unreal.TCGCardKind.UNIT,
    )
    own_other_graveyard = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.GRAVEYARD,
        exclude_source=True,
    )
    allied_other_unit_destroyed_event = make_filter(
        owner=controller,
        exclude_source=True,
        require_card_kind=True,
        required_card_kind=unreal.TCGCardKind.UNIT,
    )
    own_cost_one_card_graveyard = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.GRAVEYARD,
        require_minimum_cost=True,
        minimum_cost=1,
        require_maximum_cost=True,
        maximum_cost=1,
    )
    own_cost_two_or_less_card_graveyard = make_filter(
        owner=controller,
        location=unreal.TCGCardLocation.GRAVEYARD,
        require_maximum_cost=True,
        maximum_cost=2,
    )
    return {
        "CinderwakeMartyr": [
            make_effect(
                unreal.TCGEffectTrigger.NONE,
                "CinderwakeMartyr_SearingReprisal",
                "PASSIVE: When this Unit takes damage from an enemy Unit, BURN that Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.BURN_DAMAGER_WHEN_DAMAGED,
                        target=source,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "GravegateRekindler": [
            make_effect(
                unreal.TCGEffectTrigger.ON_DESTROYED,
                "GravegateRekindler_Gravekindle",
                "ON DEATH: Play a Fire Unit from your graveyard.",
                [
                    make_step(
                        unreal.TCGEffectStepType.PLAY_GRAVEYARD_CARD_TO_EMPTY_ZONE_PAY_AETHER,
                        target=controller,
                        selection=choice,
                        target_filter=own_fire_graveyard,
                    ),
                ],
                source_filter=own_graveyard,
            )
        ],
        "AshenDeathmark": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "AshenDeathmark_KindledCurse",
                "ON PLAY: BURN a Unit and draw 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=any_player,
                        selection=choice,
                        target_filter=either_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=selected,
                        selected_target_step_index=0,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DRAW_CARDS,
                        target=controller,
                        value=1,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "EmberdartDuelist": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "EmberdartDuelist_Emberdart",
                "ON PLAY: Deal 1 damage to an enemy Unit and BURN it.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=opponent,
                        selection=choice,
                        target_filter=enemy_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DEAL_DAMAGE,
                        target=selected,
                        selected_target_step_index=0,
                        value=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=selected,
                        selected_target_step_index=0,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "CinderwakeSalvager": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "CinderwakeSalvager_EmberRecovery",
                "ON PLAY: You may discard 1 card, then return 1 card from your graveyard to your hand.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        target=controller,
                        value=1,
                        selection=choice,
                        requires_previous=True,
                        defer_target_availability_until_resolution=True,
                        target_filter=own_graveyard,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.MOVE_SELECTED_TARGETS_TO_HAND,
                        target=selected,
                        selected_target_step_index=1,
                        requires_previous=True,
                    ),
                ],
                source_filter=source_on_own_board,
                optional=True,
            ),
            make_effect(
                unreal.TCGEffectTrigger.ON_DESTROYED,
                "CinderwakeSalvager_KindledLegacy",
                "ON DEATH: BURN a Unit, then gain 1 Aether.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=any_player,
                        selection=choice,
                        target_filter=either_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=selected,
                        selected_target_step_index=0,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.GAIN_AETHER,
                        target=controller,
                        value=1,
                        requires_previous=True,
                    ),
                ],
                source_filter=own_graveyard,
            ),
        ],
        "ScorchmendShaman": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "ScorchmendShaman_SearingSalve",
                "ON PLAY: BURN an enemy Unit and HEAL(1) an allied Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=opponent,
                        selection=choice,
                        target_filter=enemy_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=controller,
                        selection=choice,
                        target_filter=own_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=selected,
                        selected_target_step_index=0,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.HEAL_DEFENSE,
                        target=selected,
                        selected_target_step_index=1,
                        value=1,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "GalecallArchivist": [
            make_effect(
                unreal.TCGEffectTrigger.ON_OPPONENT_UNIT_PLAYED,
                "GalecallArchivist_SearingReception",
                "PASSIVE: When an enemy Unit is played, BURN it and HEAL(1) this Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=trigger_target,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.HEAL_DEFENSE,
                        target=source,
                        value=1,
                    ),
                ],
                source_filter=source_on_own_board,
                trigger_filter=enemy_board_top,
                display_as_passive=True,
            ),
            make_effect(
                unreal.TCGEffectTrigger.NONE,
                "GalecallArchivist_BurnMastery",
                "PASSIVE: Your BURN deals 2 damage.",
                [
                    make_step(
                        unreal.TCGEffectStepType.BURN_DEALS_TWO_DAMAGE,
                        target=source,
                        value=2,
                    )
                ],
                source_filter=source_on_own_board,
                display_as_passive=True,
            ),
        ],
        "NightfallExecutioner": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "NightfallExecutioner_FinalSentence",
                "ON PLAY: Destroy a Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=any_player,
                        selection=choice,
                        target_filter=either_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DESTROY_UNIT,
                        target=selected,
                        selected_target_step_index=0,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "InfernoTriarch": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "InfernoTriarch_ThreefoldInferno",
                "ON PLAY: BURN 3 Units.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=any_player,
                        value=3,
                        selection=choice,
                        target_filter=either_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=selected,
                        selected_target_step_index=0,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "EmberguardInterceptor": [
            make_effect(
                unreal.TCGEffectTrigger.ON_ALLIED_FIRE_UNIT_ATTACKED,
                "EmberguardInterceptor_Flamebreak",
                "REACTION: When an allied Fire Unit is attacked, pay 1 Aether and discard this card: Negate the attack and BURN the attacker.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SPEND_AETHER,
                        timing=activation_requirement,
                        target=controller,
                        value=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_SOURCE,
                        timing=activation_cost,
                        target=source,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.NEGATE_ATTACK,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=trigger_target,
                        value=2,
                        burn_damage_per_tick=1,
                    ),
                ],
                source_filter=source_in_own_hand,
                optional=True,
            )
        ],
        "BlazeboundBastion": [
            make_effect(
                unreal.TCGEffectTrigger.NONE,
                "BlazeboundBastion_LivingBulwark",
                "PASSIVE: This Unit gains +0/+1 for each BURNING Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DEFENSE_PER_BURNING_UNIT,
                        target=source,
                        value=1,
                    )
                ],
                source_filter=source_on_own_board,
                display_as_passive=True,
            ),
            make_effect(
                unreal.TCGEffectTrigger.NONE,
                "BlazeboundBastion_Taunt",
                "TAUNT.",
                [
                    make_step(
                        unreal.TCGEffectStepType.TAUNT,
                        target=source,
                    )
                ],
                source_filter=source_on_own_board,
            ),
        ],
        "PyrebornResponder": [
            make_effect(
                unreal.TCGEffectTrigger.ON_ANY_UNIT_DESTROYED_BY_BURN,
                "PyrebornResponder_Afterburn",
                "AFTERBURN: You may play this from your hand for 0 Aether in an empty zone, and also BURN an enemy Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.PLAY_SOURCE_TO_EMPTY_ZONE,
                        target=source,
                        selection=choice,
                    ),
                    make_step(unreal.TCGEffectStepType.AND_ALSO),
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        target=opponent,
                        selection=choice,
                        requires_previous=True,
                        target_filter=enemy_board_top,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.APPLY_BURN,
                        target=selected,
                        selected_target_step_index=2,
                        value=2,
                        requires_previous=True,
                        burn_damage_per_tick=1,
                    ),
                ],
                source_filter=source_in_own_hand,
                optional=True,
            )
        ],
        "WildfireJuggernaut": [
            make_effect(
                unreal.TCGEffectTrigger.NONE,
                "WildfireJuggernaut_RoaringAdvance",
                "PASSIVE: This costs 1 less for each BURNING enemy Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.COST_REDUCED_PER_BURNING_ENEMY_UNIT,
                        target=source,
                        value=1,
                    )
                ],
                source_filter=source_in_own_hand,
                display_as_passive=True,
            )
        ],
        "EmbercrestChanneler": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "EmbercrestChanneler_KindledSurge",
                "ON PLAY: Gain 1 Aether for each BURNING enemy Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.GAIN_AETHER,
                        target=controller,
                        value=1,
                        value_mode=unreal.TCGEffectValueMode.BURNING_ENEMY_UNITS,
                    )
                ],
                source_filter=source_on_own_board,
            )
        ],
        "TideglassCourier": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "TideglassCourier_CauterizingWave",
                "ON PLAY: Destroy all BURNING Units.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DESTROY_ALL_BURNING_UNITS,
                        target=any_player,
                    )
                ],
                source_filter=source_on_own_board,
            )
        ],
        "GloamquillFamiliar": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "GloamquillFamiliar_ForbiddenStudy",
                "ON PLAY: Draw 1 card, then discard 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DRAW_CARDS,
                        target=controller,
                        value=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                        requires_previous=True,
                    ),
                ],
                source_filter=source_on_own_board,
            )
        ],
        "GravesiftAcolyte": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "GravesiftAcolyte_Gravesift",
                "ON PLAY: You may return 1 card from your graveyard to your hand, then discard 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=controller,
                        value=1,
                        selection=choice,
                        target_filter=own_graveyard,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.MOVE_SELECTED_TARGETS_TO_HAND,
                        target=selected,
                        selected_target_step_index=0,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                        requires_previous=True,
                    ),
                ],
                source_filter=source_on_own_board,
                optional=True,
            )
        ],
        "NullgateInitiate": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "NullgateInitiate_ZeroGate",
                "ON PLAY: You may discard 1 card, then play a Cost 1 card from your graveyard for 0 Aether.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        target=controller,
                        value=1,
                        selection=choice,
                        requires_previous=True,
                        defer_target_availability_until_resolution=True,
                        target_filter=own_cost_one_card_graveyard,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.PLAY_SELECTED_TARGET_TO_EMPTY_ZONE,
                        target=selected,
                        selected_target_step_index=1,
                        requires_previous=True,
                    ),
                ],
                source_filter=source_on_own_board,
                optional=True,
            )
        ],
        "DirgehandCourier": [
            make_effect(
                unreal.TCGEffectTrigger.ON_DESTROYED,
                "DirgehandCourier_LastDelivery",
                "ON DEATH: Draw 1 card, then discard 2 cards.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DRAW_CARDS,
                        target=controller,
                        value=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=2,
                        selection=choice,
                        requires_previous=True,
                    ),
                ],
                source_filter=own_graveyard,
            )
        ],
        "OssuaryBulwark": [
            make_effect(
                unreal.TCGEffectTrigger.ON_CARD_DISCARDED_BY_EFFECT,
                "OssuaryBulwark_GraveFortification",
                "PASSIVE: Whenever a card is discarded, this Unit gains +0/+1.",
                [
                    make_step(
                        unreal.TCGEffectStepType.MODIFY_DEFENSE,
                        target=source,
                        value=1,
                    )
                ],
                source_filter=source_on_own_board,
                resolve_immediately_as_passive=True,
                display_as_passive=True,
            ),
            make_effect(
                unreal.TCGEffectTrigger.NONE,
                "OssuaryBulwark_Taunt",
                "TAUNT.",
                [
                    make_step(
                        unreal.TCGEffectStepType.TAUNT,
                        target=source,
                    )
                ],
                source_filter=source_on_own_board,
            ),
        ],
        "GloamreturnDuelist": [
            make_effect(
                unreal.TCGEffectTrigger.ON_SENT_FROM_HAND_TO_GRAVEYARD,
                "GloamreturnDuelist_UnbiddenReturn",
                "WHEN DISCARDED: Play this in an empty zone for 0 Aether.",
                [
                    make_step(
                        unreal.TCGEffectStepType.PLAY_SOURCE_TO_EMPTY_ZONE,
                        target=source,
                        selection=choice,
                    )
                ],
                source_filter=own_graveyard,
            )
        ],
        "NethersparkBroker": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "NethersparkBroker_DarkBargain",
                "ON PLAY: Discard 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                    )
                ],
                source_filter=source_on_own_board,
            ),
            make_effect(
                unreal.TCGEffectTrigger.ON_SENT_FROM_HAND_TO_GRAVEYARD,
                "NethersparkBroker_CashedFavor",
                "WHEN DISCARDED: Draw 1 card, then gain 1 Aether.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DRAW_CARDS,
                        target=controller,
                        value=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.GAIN_AETHER,
                        target=controller,
                        value=1,
                        requires_previous=True,
                    ),
                ],
                source_filter=own_graveyard,
            ),
        ],
        "GraveledgerSavant": [
            make_effect(
                unreal.TCGEffectTrigger.ON_SENT_FROM_HAND_TO_GRAVEYARD,
                "GraveledgerSavant_TransferredAccount",
                "WHEN DISCARDED: Return another card from your graveyard to your hand.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=controller,
                        value=1,
                        selection=choice,
                        target_filter=own_other_graveyard,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.MOVE_SELECTED_TARGETS_TO_HAND,
                        target=selected,
                        selected_target_step_index=0,
                    ),
                ],
                source_filter=own_graveyard,
            )
        ],
        "SepulcherConductor": [
            make_effect(
                unreal.TCGEffectTrigger.ON_CARD_DISCARDED_BY_EFFECT,
                "SepulcherConductor_GraveEncore",
                "PASSIVE: Whenever a card is discarded, you may play a Cost 1 card from your graveyard.",
                [
                    make_step(
                        unreal.TCGEffectStepType.PLAY_GRAVEYARD_CARD_TO_EMPTY_ZONE_PAY_AETHER,
                        target=controller,
                        selection=choice,
                        can_decline=True,
                        target_filter=own_cost_one_card_graveyard,
                    )
                ],
                source_filter=source_on_own_board,
                optional=True,
                display_as_passive=True,
            )
        ],
        "CryptweaveMedium": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "CryptweaveMedium_Graveweave",
                "ON PLAY: You may discard 1 card, then play a Cost 2 or lower card from your graveyard in an empty zone or over a Unit.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.PLAY_GRAVEYARD_CARD_TO_ZONE_PAY_AETHER,
                        target=controller,
                        selection=choice,
                        requires_previous=True,
                        target_filter=own_cost_two_or_less_card_graveyard,
                    ),
                ],
                source_filter=source_on_own_board,
                optional=True,
            )
        ],
        "MournvaultCurator": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "MournvaultCurator_GraveInventory",
                "ON PLAY: Return 1 card from your graveyard to your hand.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=controller,
                        value=1,
                        selection=choice,
                        target_filter=own_graveyard,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.MOVE_SELECTED_TARGETS_TO_HAND,
                        target=selected,
                        selected_target_step_index=0,
                    ),
                ],
                source_filter=source_on_own_board,
            ),
            make_effect(
                unreal.TCGEffectTrigger.ON_CARD_DISCARDED_BY_EFFECT,
                "MournvaultCurator_DiscardedStrength",
                "PASSIVE: Whenever a card is discarded, this Unit gains +1/+0.",
                [
                    make_step(
                        unreal.TCGEffectStepType.MODIFY_ATTACK,
                        target=source,
                        value=1,
                    )
                ],
                source_filter=source_on_own_board,
                resolve_immediately_as_passive=True,
                display_as_passive=True,
            ),
        ],
        "DreadcourtWarden": [
            make_effect(
                unreal.TCGEffectTrigger.ON_OPPONENT_UNIT_PLAYED,
                "DreadcourtWarden_OppressiveLevy",
                "PASSIVE: When an enemy Unit is played, you may discard 1 card, then give it -1/0.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        timing=activation_cost,
                        target=controller,
                        value=1,
                        selection=choice,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.MODIFY_ATTACK,
                        target=trigger_target,
                        value=-1,
                    ),
                ],
                source_filter=source_on_own_board,
                trigger_filter=enemy_board_top,
                optional=True,
                display_as_passive=True,
            )
        ],
        "NightscriptBroker": [
            make_effect(
                unreal.TCGEffectTrigger.ON_SENT_FROM_HAND_TO_GRAVEYARD,
                "NightscriptBroker_ForcedSettlement",
                "WHEN DISCARDED: Pay 1 Aether, then your opponent discards 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SPEND_AETHER,
                        timing=activation_cost,
                        target=controller,
                        value=1,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=opponent,
                        value=1,
                        selection=choice,
                    ),
                ],
                source_filter=own_graveyard,
            )
        ],
        "DeathboundRevenant": [
            make_effect(
                unreal.TCGEffectTrigger.ON_YOUR_UNIT_DESTROYED,
                "DeathboundRevenant_DeathboundReturn",
                "WHEN AN ALLIED UNIT IS DESTROYED: You may discard 1 card to play this from your graveyard in an empty zone.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        timing=activation_cost,
                        target=controller,
                        value=1,
                        selection=choice,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.PLAY_SOURCE_FROM_GRAVEYARD_TO_EMPTY_ZONE_PAY_AETHER,
                        target=source,
                        selection=choice,
                    ),
                ],
                source_filter=own_graveyard,
                trigger_filter=allied_other_unit_destroyed_event,
                optional=True,
            )
        ],
        "NecropolisSovereign": [
            make_effect(
                unreal.TCGEffectTrigger.ON_PLAY,
                "NecropolisSovereign_DarkAudience",
                "ON PLAY: Draw 2 cards, then discard 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.DRAW_CARDS,
                        target=controller,
                        value=2,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DISCARD_CARDS,
                        target=controller,
                        value=1,
                        selection=choice,
                        requires_previous=True,
                    ),
                ],
                source_filter=source_on_own_board,
            ),
            make_effect(
                unreal.TCGEffectTrigger.ON_DESTROYED,
                "NecropolisSovereign_ImperialRequiem",
                "ON DEATH: Put 3 cards from your graveyard on the bottom of your deck, then draw 1 card.",
                [
                    make_step(
                        unreal.TCGEffectStepType.SELECT_TARGET,
                        timing=activation_target,
                        target=controller,
                        value=3,
                        selection=choice,
                        target_filter=own_graveyard,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.MOVE_SELECTED_TARGETS_TO_BOTTOM_DECK,
                        target=selected,
                        selected_target_step_index=0,
                        value=3,
                    ),
                    make_step(
                        unreal.TCGEffectStepType.DRAW_CARDS,
                        target=controller,
                        value=1,
                        requires_previous=True,
                    ),
                ],
                source_filter=own_graveyard,
            ),
        ],
    }


def normalize_asset_path(asset_path):
    """Normalize list_assets output to /Game/Folder/Asset package paths."""
    return str(asset_path).split(".", 1)[0]


def data_asset_paths():
    return {
        normalize_asset_path(path)
        for path in unreal.EditorAssetLibrary.list_assets(
            DATA_PATH,
            recursive=False,
            include_folder=False,
        )
    }


def validate_manifest(effect_map):
    if len(LEGACY_CARD_IDS) != 70:
        raise RuntimeError(
            f"Safety invariant failed: expected 70 legacy IDs, found {len(LEGACY_CARD_IDS)}"
        )
    if len(CARD_MANIFEST) != 30 or len(effect_map) != 30:
        raise RuntimeError("The replacement catalog must contain exactly thirty cards")
    if set(CARD_MANIFEST) != set(effect_map):
        raise RuntimeError(
            f"Effect manifest mismatch: cards={sorted(CARD_MANIFEST)} effects={sorted(effect_map)}"
        )
    if set(CARD_MANIFEST) & LEGACY_CARD_IDS:
        raise RuntimeError("New DefinitionIds must not collide with the legacy catalog")

    expected_element_counts = {
        unreal.TCGCardElement.FIRE: 14,
        unreal.TCGCardElement.DARK: 16,
    }
    actual_element_counts = {}
    actual_cost_counts = {}
    art_names = set()
    for _, element, cost, _, _, art_name in CARD_MANIFEST.values():
        actual_element_counts[element] = actual_element_counts.get(element, 0) + 1
        actual_cost_counts[cost] = actual_cost_counts.get(cost, 0) + 1
        art_names.add(art_name)
    if actual_element_counts != expected_element_counts:
        raise RuntimeError(
            f"Element distribution changed: {actual_element_counts}"
        )
    if actual_cost_counts != {1: 10, 2: 9, 3: 9, 4: 2}:
        raise RuntimeError(f"Cost distribution changed: {actual_cost_counts}")
    if len(art_names) != 30:
        raise RuntimeError("Every new card must use a distinct reused illustration")

    fire_bands = {
        1: (1, 3, 1, 5),
        2: (1, 4, 3, 6),
        3: (2, 5, 3, 8),
        4: (5, 7, 6, 10),
    }
    for definition_id, (_, element, cost, attack, defense, _) in CARD_MANIFEST.items():
        if cost < 1:
            raise RuntimeError(f"Cost 0 is retired: {definition_id} has Cost {cost}")
        if attack < 0 or defense < 1:
            raise RuntimeError(f"Invalid printed stats for {definition_id}: {attack}/{defense}")
        if element == unreal.TCGCardElement.FIRE:
            if cost not in fire_bands:
                raise RuntimeError(f"Unsupported Fire Cost band for {definition_id}: {cost}")
            min_attack, max_attack, min_defense, max_defense = fire_bands[cost]
            if not (min_attack <= attack <= max_attack):
                raise RuntimeError(f"Fire ATK outside requested band for {definition_id}")
            if not (min_defense <= defense <= max_defense):
                raise RuntimeError(f"Fire DEF outside requested band for {definition_id}")


def validate_effect_timing(card):
    stages = {
        unreal.TCGEffectStepTiming.ACTIVATION_REQUIREMENT: 0,
        unreal.TCGEffectStepTiming.ACTIVATION_TARGET: 1,
        unreal.TCGEffectStepTiming.ACTIVATION_COST: 2,
        unreal.TCGEffectStepTiming.RESOLUTION: 3,
    }
    for effect in card.get_editor_property("effects"):
        last_stage = -1
        declared_targets = set()
        inside_and_also_continuation = False
        for step_index, step in enumerate(effect.get_editor_property("steps")):
            step_type = step.get_editor_property("step_type")
            if step_type == unreal.TCGEffectStepType.AND_ALSO:
                # AND ALSO is preflighted only when resolution reaches it. Targets
                # declared in that independent continuation must therefore resolve
                # inside the branch rather than during the opening's activation.
                inside_and_also_continuation = True
                declared_targets.clear()
                continue
            if step_type in (
                unreal.TCGEffectStepType.NONE,
                unreal.TCGEffectStepType.THEN,
            ):
                continue

            timing = step.get_editor_property("timing")
            stage = stages[timing]
            if stage < last_stage:
                raise RuntimeError(
                    f"Out-of-order step timing: {card.get_path_name()} step {step_index}"
                )
            last_stage = stage

            if step_type == unreal.TCGEffectStepType.SELECT_TARGET:
                b_deferred_target = bool(
                    step.get_editor_property(
                        "defer_target_availability_until_resolution"
                    )
                )
                expected_timing = (
                    unreal.TCGEffectStepTiming.RESOLUTION
                    if inside_and_also_continuation or b_deferred_target
                    else unreal.TCGEffectStepTiming.ACTIVATION_TARGET
                )
                if timing != expected_timing:
                    raise RuntimeError(
                        f"Target declaration has invalid timing: "
                        f"{card.get_path_name()} step {step_index}"
                    )
                declared_targets.add(step_index)
            elif timing == unreal.TCGEffectStepTiming.ACTIVATION_TARGET:
                raise RuntimeError(
                    f"Activation target must use SelectTarget: {card.get_path_name()} step {step_index}"
                )

            if step.get_editor_property("target_mode") == unreal.TCGEffectTargetMode.SELECTED_TARGET:
                selected_index = int(
                    step.get_editor_property("selected_target_step_index")
                )
                if selected_index not in declared_targets or selected_index >= step_index:
                    raise RuntimeError(
                        f"Selected-target consumer lacks an earlier explicit declaration: "
                        f"{card.get_path_name()} step {step_index}"
                    )


def validate_filter_persisted(actual, expected, context):
    """Validate every filter field used by this catalog after asset serialization."""
    properties = (
        "owner_mode",
        "required_location",
        "require_top_card",
        "exclude_source_card",
        "exclude_source_unit",
        "require_adjacent_to_source_zone",
        "require_printed_on_play_effect",
        "require_not_burning",
        "require_element",
        "required_element",
        "require_card_kind",
        "required_card_kind",
    )
    for property_name in properties:
        if actual.get_editor_property(property_name) != expected.get_editor_property(
            property_name
        ):
            raise RuntimeError(
                f"Filter property {property_name} did not persist for {context}"
            )


def validate_effects_persisted(card, expected_effects):
    """Prove the authored trigger/target/value contracts survived serialization."""
    actual_effects = list(card.get_editor_property("effects"))
    if len(actual_effects) != len(expected_effects):
        raise RuntimeError(f"Effect count did not persist for {card.get_path_name()}")

    effect_properties = (
        "display_name",
        "rules_text",
        "trigger",
        "effect_id",
        "once_per_event",
        "optional",
        "resolve_immediately_as_passive",
        "display_as_passive",
        "use_source_filter",
    )
    step_properties = (
        "step_type",
        "timing",
        "target_mode",
        "selected_target_step_index",
        "value",
        "value_mode",
        "burn_damage_per_tick",
        "selection_mode",
        "requires_previous_step_success",
        "defer_target_availability_until_resolution",
    )

    for effect_index, (actual_effect, expected_effect) in enumerate(
        zip(actual_effects, expected_effects)
    ):
        context = f"{card.get_path_name()} effect {effect_index}"
        for property_name in effect_properties:
            actual_value = actual_effect.get_editor_property(property_name)
            expected_value = expected_effect.get_editor_property(property_name)
            if property_name in ("display_name", "rules_text", "effect_id"):
                actual_value = str(actual_value)
                expected_value = str(expected_value)
            if actual_value != expected_value:
                raise RuntimeError(
                    f"Effect property {property_name} did not persist for {context}"
                )

        if bool(expected_effect.get_editor_property("use_source_filter")):
            validate_filter_persisted(
                actual_effect.get_editor_property("source_filter"),
                expected_effect.get_editor_property("source_filter"),
                f"{context} source filter",
            )
        validate_filter_persisted(
            actual_effect.get_editor_property("trigger_filter"),
            expected_effect.get_editor_property("trigger_filter"),
            f"{context} trigger filter",
        )

        actual_steps = list(actual_effect.get_editor_property("steps"))
        expected_steps = list(expected_effect.get_editor_property("steps"))
        if len(actual_steps) != len(expected_steps):
            raise RuntimeError(f"Step count did not persist for {context}")
        for step_index, (actual_step, expected_step) in enumerate(
            zip(actual_steps, expected_steps)
        ):
            step_context = f"{context} step {step_index}"
            for property_name in step_properties:
                if actual_step.get_editor_property(
                    property_name
                ) != expected_step.get_editor_property(property_name):
                    raise RuntimeError(
                        f"Step property {property_name} did not persist for {step_context}"
                    )
            validate_filter_persisted(
                actual_step.get_editor_property("target_filter"),
                expected_step.get_editor_property("target_filter"),
                f"{step_context} target filter",
            )


def save_and_validate_new_cards(effect_map):
    cards = []
    for definition_id, manifest_entry in CARD_MANIFEST.items():
        display_name, element, cost, attack, defense, art_name = manifest_entry
        effects = effect_map[definition_id]
        if not effects:
            raise RuntimeError(f"Every new card must have an effect: {definition_id}")

        card = load_or_create_card(definition_id)
        card.set_editor_property("card_definition_id", unreal.Name(definition_id))
        card.set_editor_property("display_name", display_name)
        card.set_editor_property("element", element)
        card.set_editor_property("card_kind", unreal.TCGCardKind.UNIT)
        card.set_editor_property("cost", cost)
        card.set_editor_property("base_attack", attack)
        card.set_editor_property("base_defense", defense)
        card.set_editor_property(
            "description",
            "\n\n".join(
                str(effect.get_editor_property("rules_text")).strip()
                for effect in effects
                if str(effect.get_editor_property("rules_text")).strip()
            ),
        )
        card.set_editor_property("card_art", load_art(art_name))
        card.set_editor_property("effects", effects)
        unreal.EditorAssetLibrary.save_loaded_asset(card, only_if_is_dirty=False)

        reloaded = unreal.EditorAssetLibrary.load_asset(card.get_path_name())
        if not isinstance(reloaded, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Saved asset is not a card definition: {card.get_path_name()}")
        if str(reloaded.get_editor_property("card_definition_id")) != definition_id:
            raise RuntimeError(f"DefinitionId did not persist for {definition_id}")
        if str(reloaded.get_editor_property("display_name")) != display_name:
            raise RuntimeError(f"DisplayName did not persist for {definition_id}")
        if reloaded.get_editor_property("card_kind") != unreal.TCGCardKind.UNIT:
            raise RuntimeError(f"CardKind did not persist for {definition_id}")
        if int(reloaded.get_editor_property("cost")) != cost:
            raise RuntimeError(f"Cost did not persist for {definition_id}")
        if int(reloaded.get_editor_property("base_attack")) != attack:
            raise RuntimeError(f"ATK did not persist for {definition_id}")
        if int(reloaded.get_editor_property("base_defense")) != defense:
            raise RuntimeError(f"DEF did not persist for {definition_id}")
        if reloaded.get_editor_property("element") != element:
            raise RuntimeError(f"Element did not persist for {definition_id}")
        expected_description = "\n\n".join(
            str(effect.get_editor_property("rules_text")).strip()
            for effect in effects
            if str(effect.get_editor_property("rules_text")).strip()
        )
        if str(reloaded.get_editor_property("description")).strip() != expected_description:
            raise RuntimeError(f"Description did not persist for {definition_id}")
        if int(reloaded.get_editor_property("cost")) < 1:
            raise RuntimeError(f"Cost 0 survived on new card {definition_id}")

        validate_effects_persisted(reloaded, effects)
        validate_effect_timing(reloaded)
        cards.append(reloaded)
        unreal.log(
            f"TCG_TEN_CARD_CATALOG validated {reloaded.get_path_name()} "
            f"Cost={cost} ATK={attack} DEF={defense}"
        )

    if len({card.get_path_name() for card in cards}) != 30:
        raise RuntimeError("New catalog did not produce thirty unique assets")
    return cards


def validate_predelete_inventory():
    new_paths = {f"{DATA_PATH}/DA_{definition_id}" for definition_id in CARD_MANIFEST}
    legacy_paths = {f"{DATA_PATH}/DA_{definition_id}" for definition_id in LEGACY_CARD_IDS}
    actual_paths = data_asset_paths()
    unexpected_paths = actual_paths - new_paths - legacy_paths - REMOVED_CARD_PATHS
    if unexpected_paths:
        raise RuntimeError(
            "Refusing destructive migration because /Game/Data contains unexpected assets:\n"
            + "\n".join(sorted(unexpected_paths))
        )
    missing_new_paths = new_paths - actual_paths
    if missing_new_paths:
        raise RuntimeError(
            "Refusing destructive migration because validated new assets are missing:\n"
            + "\n".join(sorted(missing_new_paths))
        )

    for path in sorted(actual_paths & REMOVED_CARD_PATHS):
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(asset, unreal.TCG_CardDefinition):
            raise RuntimeError(
                f"Refusing catalog update because removed-card target is not a card: {path}"
            )

    existing_legacy_paths = actual_paths & legacy_paths
    if len(existing_legacy_paths) not in (0, 70):
        raise RuntimeError(
            "Refusing destructive migration from a partial legacy catalog: "
            f"expected 70 or 0 legacy assets, found {len(existing_legacy_paths)}"
        )

    for path in sorted(actual_paths):
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(asset, unreal.TCG_CardDefinition):
            raise RuntimeError(
                f"Refusing destructive migration because Data asset is not a card: {path}"
            )
    return len(existing_legacy_paths)


def delete_exact_legacy_catalog(expected_delete_count):
    deleted_count = 0
    for definition_id in sorted(LEGACY_CARD_IDS):
        path = f"{DATA_PATH}/DA_{definition_id}"
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            continue
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(asset, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Legacy deletion target is not a card definition: {path}")
        if not unreal.EditorAssetLibrary.delete_asset(path):
            raise RuntimeError(f"Could not delete exact legacy card definition: {path}")
        deleted_count += 1

    if deleted_count != expected_delete_count:
        raise RuntimeError(
            f"Legacy deletion count changed during migration: "
            f"expected={expected_delete_count} actual={deleted_count}"
        )

    unreal.log(f"TCG_TEN_CARD_CATALOG deleted legacy definitions={deleted_count}")


def delete_removed_catalog_cards():
    """Delete only explicitly retired catalog assets after replacements validate."""
    for path in sorted(REMOVED_CARD_PATHS):
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            continue
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(asset, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Removed-card deletion target is not a card: {path}")
        if not unreal.EditorAssetLibrary.delete_asset(path):
            raise RuntimeError(f"Could not delete retired card definition: {path}")
        unreal.log(f"TCG_TEN_CARD_CATALOG deleted retired definition={path}")


def validate_final_inventory():
    expected_paths = {
        f"{DATA_PATH}/DA_{definition_id}" for definition_id in CARD_MANIFEST
    }
    actual_paths = data_asset_paths()
    if actual_paths != expected_paths:
        raise RuntimeError(
            "Final /Game/Data catalog mismatch: "
            f"missing={sorted(expected_paths - actual_paths)} "
            f"extra={sorted(actual_paths - expected_paths)}"
        )
    for path in sorted(actual_paths):
        card = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(card, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Final catalog contains a non-card asset: {path}")
        if int(card.get_editor_property("cost")) < 1:
            raise RuntimeError(f"Final catalog contains Cost 0: {path}")


def build_catalog(migrate_legacy=False):
    effect_map = authored_effects()
    validate_manifest(effect_map)
    save_and_validate_new_cards(effect_map)
    expected_delete_count = validate_predelete_inventory()
    if migrate_legacy:
        delete_exact_legacy_catalog(expected_delete_count)
    else:
        unreal.log(
            "TCG_TEN_CARD_CATALOG safe update mode: legacy deletion disabled"
        )
    # Explicit catalog retirements are independent of the old opt-in migration.
    # Delete them only after every replacement asset and the complete pre-delete
    # inventory have passed validation.
    delete_removed_catalog_cards()
    validate_final_inventory()
    unreal.EditorAssetLibrary.save_directory(
        DATA_PATH,
        only_if_is_dirty=False,
        recursive=False,
    )
    unreal.log(
        "TCG_TEN_CARD_CATALOG PASS cards=30 legacy_cards=0 minimum_cost=1 reused_art=30"
    )


build_catalog(migrate_legacy="--migrate-legacy" in sys.argv)
