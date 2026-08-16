"""Import source-controlled status icon artwork into stable runtime asset paths."""

import os

import unreal


SOURCE_FILE = os.path.abspath(
    os.path.join(
        unreal.Paths.project_dir(),
        "SourceArt",
        "UI",
        "Status",
        "T_Status_Burn.png",
    )
)
DESTINATION_DIRECTORY = "/Game/UI/Status"
DESTINATION_NAME = "T_Status_BurnIcon"
DESTINATION_ASSET = f"{DESTINATION_DIRECTORY}/{DESTINATION_NAME}"


def import_texture() -> None:
    if not os.path.isfile(SOURCE_FILE):
        raise RuntimeError(f"Missing Burn status source image: {SOURCE_FILE}")

    unreal.EditorAssetLibrary.make_directory(DESTINATION_DIRECTORY)

    task = unreal.AssetImportTask()
    task.set_editor_property("filename", SOURCE_FILE)
    task.set_editor_property("destination_path", DESTINATION_DIRECTORY)
    task.set_editor_property("destination_name", DESTINATION_NAME)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    texture = unreal.EditorAssetLibrary.load_asset(DESTINATION_ASSET)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError(
            f"Burn status import did not create a Texture2D at {DESTINATION_ASSET}"
        )

    # Keep the authored two-tone color and alpha. The runtime widget scales it
    # to the appropriate compact/detail size.
    texture.set_editor_property("srgb", True)
    unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False)
    unreal.log(f"Burn status icon ready: {DESTINATION_ASSET}")


import_texture()
