import unreal


MAP_PATH = "/Game/Map/DefaultMap"
EXPECTED_FIELD_INDICES = set(range(4))
EXPECTED_PILE_TYPES = {
    unreal.TCGCardZoneType.DECK,
    unreal.TCGCardZoneType.EXTRA_DECK,
    unreal.TCGCardZoneType.GRAVEYARD,
    unreal.TCGCardZoneType.BANISH,
}


def get_level_actors():
    actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    return actor_subsystem.get_all_level_actors()


def find_board_actor():
    for actor in get_level_actors():
        if actor.get_class().get_name() == "BP_BoardLayoutActor_C":
            return actor
    raise RuntimeError("DefaultMap does not contain BP_BoardLayoutActor_C")


def configure_board(board):
    board.set_editor_property("preset_field_zone_count", 4)
    board.set_editor_property("preset_zone_extent", unreal.Vector(168.0, 241.0, 2.0))
    board.set_editor_property("preset_slot_spacing", 356.0)
    board.set_editor_property("preset_field_row_offset", 390.0)
    board.set_editor_property("preset_side_pile_column_offset", 1000.0)
    board.set_editor_property("preset_pile_shared_row_offset", 825.0)
    board.set_editor_property("preset_pile_vertical_gap", 85.0)
    board.set_editor_property("compact_field_slot_spacing", 356.0)
    board.set_editor_property("compact_field_row_offset", 390.0)
    board.set_editor_property("runtime_pile_column_offset", 1000.0)
    board.set_editor_property("runtime_pile_shared_row_offset", 825.0)
    board.set_editor_property("runtime_pile_vertical_gap", 85.0)
    board.set_editor_property(
        "compact_field_zone_half_extent", unreal.Vector2D(168.0, 241.0)
    )
    board.set_editor_property(
        "runtime_deck_zone_half_extent", unreal.Vector2D(137.0, 195.0)
    )
    board.set_editor_property(
        "runtime_pile_zone_half_extent", unreal.Vector2D(137.0, 195.0)
    )
    board.create_or_update_two_player_reference_preset()


def prune_out_of_range_field_zones(board):
    board_id = board.get_editor_property("board_id")
    removed_count = 0
    actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in list(get_level_actors()):
        if actor.get_class().get_name() != "TCG_CardZoneActor":
            continue

        zone_id = actor.get_editor_property("zone_id")
        if zone_id.board_id != board_id or zone_id.zone_type != unreal.TCGCardZoneType.FIELD:
            continue

        if (
            zone_id.player_index not in (0, 1)
            or zone_id.zone_index not in EXPECTED_FIELD_INDICES
        ):
            if not actor_subsystem.destroy_actor(actor):
                raise RuntimeError(f"Unable to remove obsolete field zone {actor.get_name()}")
            removed_count += 1

    unreal.log(f"TCG_FOUR_ZONE_BOARD removed {removed_count} obsolete field zones")


def validate_field_zones(board):
    board_id = board.get_editor_property("board_id")
    indices_by_player = {0: [], 1: []}
    for actor in get_level_actors():
        if actor.get_class().get_name() != "TCG_CardZoneActor":
            continue
        zone_id = actor.get_editor_property("zone_id")
        if zone_id.board_id != board_id or zone_id.zone_type != unreal.TCGCardZoneType.FIELD:
            continue
        if zone_id.player_index in indices_by_player:
            indices_by_player[zone_id.player_index].append(zone_id.zone_index)

    for player_index, indices in indices_by_player.items():
        if len(indices) != 4 or set(indices) != EXPECTED_FIELD_INDICES:
            raise RuntimeError(
                f"Player {player_index} field zones are invalid: {sorted(indices)}"
            )

    unreal.log(
        "TCG_FOUR_ZONE_BOARD validated two players with field indices 0 through 3"
    )


def validate_public_pile_zones(board):
    board_id = board.get_editor_property("board_id")
    piles_by_player = {0: {}, 1: {}}
    for actor in get_level_actors():
        if actor.get_class().get_name() != "TCG_CardZoneActor":
            continue

        zone_id = actor.get_editor_property("zone_id")
        if (
            zone_id.board_id != board_id
            or zone_id.player_index not in piles_by_player
            or zone_id.zone_type not in EXPECTED_PILE_TYPES
        ):
            continue

        if zone_id.zone_type in piles_by_player[zone_id.player_index]:
            raise RuntimeError(
                f"Duplicate player {zone_id.player_index} {zone_id.zone_type} zone"
            )
        piles_by_player[zone_id.player_index][zone_id.zone_type] = actor

    for player_index, piles in piles_by_player.items():
        if set(piles) != EXPECTED_PILE_TYPES:
            raise RuntimeError(
                f"Player {player_index} pile zones are invalid: {list(piles)}"
            )

        deck_extent = piles[unreal.TCGCardZoneType.DECK].get_editor_property(
            "debug_box_extent"
        )
        extra_extent = piles[unreal.TCGCardZoneType.EXTRA_DECK].get_editor_property(
            "debug_box_extent"
        )
        if (
            abs(deck_extent.x - extra_extent.x) > 0.01
            or abs(deck_extent.y - extra_extent.y) > 0.01
        ):
            raise RuntimeError(
                f"Player {player_index} Extra Deck footprint {extra_extent} "
                f"does not match deck footprint {deck_extent}"
            )

    unreal.log(
        "TCG_FOUR_ZONE_BOARD validated two visible Extra Deck zones matching the deck footprint"
    )


world = unreal.EditorLoadingAndSavingUtils.load_map(MAP_PATH)
if not world:
    raise RuntimeError(f"Unable to load {MAP_PATH}")

board_actor = find_board_actor()
prune_out_of_range_field_zones(board_actor)
configure_board(board_actor)
validate_field_zones(board_actor)
validate_public_pile_zones(board_actor)

level_editor_subsystem = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if not level_editor_subsystem.save_current_level():
    raise RuntimeError(f"Unable to save {MAP_PATH}")

unreal.log("TCG_FOUR_ZONE_BOARD saved /Game/Map/DefaultMap")
