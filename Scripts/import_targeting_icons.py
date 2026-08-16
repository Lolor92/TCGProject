"""Import source-controlled targeting UI artwork into stable runtime asset paths."""

import os

import unreal


DESTINATION_DIRECTORY = "/Game/UI/Targeting"
TEXTURES = (
    ("T_TargetReticle.png", "T_TargetReticle"),
    ("T_TargetReticle_Positive.png", "T_TargetReticle_Positive"),
)


def import_texture(source_filename: str, destination_name: str) -> None:
    source_file = os.path.abspath(
        os.path.join(
            unreal.Paths.project_dir(),
            "SourceArt",
            "UI",
            "Targeting",
            source_filename,
        )
    )
    destination_asset = f"{DESTINATION_DIRECTORY}/{destination_name}"
    if not os.path.isfile(source_file):
        raise RuntimeError(f"Missing target-reticle source image: {source_file}")

    unreal.EditorAssetLibrary.make_directory(DESTINATION_DIRECTORY)

    task = unreal.AssetImportTask()
    task.set_editor_property("filename", source_file)
    task.set_editor_property("destination_path", DESTINATION_DIRECTORY)
    task.set_editor_property("destination_name", destination_name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    texture = unreal.EditorAssetLibrary.load_asset(destination_asset)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError(
            f"Target-reticle import did not create a Texture2D at {destination_asset}"
        )

    # Preserve authored color and alpha while keeping the small HUD icon crisp.
    texture.set_editor_property("srgb", True)
    texture.set_editor_property(
        "compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON
    )
    texture.set_editor_property(
        "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS
    )
    texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    texture.set_editor_property("filter", unreal.TextureFilter.TF_BILINEAR)
    texture.set_editor_property("virtual_texture_streaming", False)
    unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False)
    unreal.log(f"Target reticle ready: {destination_asset}")


for source_filename, destination_name in TEXTURES:
    import_texture(source_filename, destination_name)
