"""Apply the explicitly authored ATK/DEF values without rewriting effects or art."""

import unreal


DATA_PATH = "/Game/Data"

# DefinitionId: (ATK, DEF)
CARD_STATS = {
    "CinderwakeMartyr": (1, 3),
    "GravegateRekindler": (1, 2),
    "AshenDeathmark": (1, 3),
    "EmberdartDuelist": (1, 1),
    "EmberguardInterceptor": (1, 1),
    "CinderwakeSalvager": (1, 5),
    "ScorchmendShaman": (3, 4),
    "BlazeboundBastion": (2, 6),
    "PyrebornResponder": (3, 3),
    "GalecallArchivist": (3, 7),
    "NightfallExecutioner": (4, 4),
    "InfernoTriarch": (2, 7),
    "WildfireJuggernaut": (5, 8),
    "EmbercrestChanneler": (5, 6),
    "TideglassCourier": (6, 6),
    "GloamquillFamiliar": (1, 2),
    "GravesiftAcolyte": (1, 3),
    "NullgateInitiate": (1, 3),
    "DirgehandCourier": (2, 3),
    "OssuaryBulwark": (1, 3),
    "GloamreturnDuelist": (3, 4),
    "NethersparkBroker": (2, 5),
    "GraveledgerSavant": (3, 5),
    "SepulcherConductor": (2, 6),
    "CryptweaveMedium": (2, 4),
    "MournvaultCurator": (4, 5),
    "DreadcourtWarden": (6, 7),
    "NightscriptBroker": (5, 6),
    "DeathboundRevenant": (4, 4),
    "NecropolisSovereign": (8, 8),
}


def load_and_validate_cards():
    cards = {}
    for definition_id in CARD_STATS:
        asset_path = f"{DATA_PATH}/DA_{definition_id}"
        card = unreal.EditorAssetLibrary.load_asset(asset_path)
        if not isinstance(card, unreal.TCG_CardDefinition):
            raise RuntimeError(f"Missing or invalid card definition: {asset_path}")
        actual_id = str(card.get_editor_property("card_definition_id"))
        if actual_id != definition_id:
            raise RuntimeError(
                f"DefinitionId mismatch at {asset_path}: expected={definition_id} actual={actual_id}"
            )
        cards[definition_id] = card
    return cards


def apply_stats():
    cards = load_and_validate_cards()
    for definition_id, card in cards.items():
        attack, defense = CARD_STATS[definition_id]
        card.set_editor_property("base_attack", attack)
        card.set_editor_property("base_defense", defense)
        if not unreal.EditorAssetLibrary.save_loaded_asset(
            card, only_if_is_dirty=False
        ):
            raise RuntimeError(f"Failed to save stats for {definition_id}")

    for definition_id, (attack, defense) in CARD_STATS.items():
        asset_path = f"{DATA_PATH}/DA_{definition_id}"
        card = unreal.EditorAssetLibrary.load_asset(asset_path)
        actual_attack = int(card.get_editor_property("base_attack"))
        actual_defense = int(card.get_editor_property("base_defense"))
        if (actual_attack, actual_defense) != (attack, defense):
            raise RuntimeError(
                f"Stat validation failed for {definition_id}: "
                f"expected={attack}/{defense} actual={actual_attack}/{actual_defense}"
            )
        unreal.log(
            f"TCG_CARD_STATS validated {definition_id} ATK={attack} DEF={defense}"
        )

    unreal.log(f"TCG_CARD_STATS PASS cards={len(CARD_STATS)}")


apply_stats()
