"""Import the source-controlled broken-glass death overlay."""

import os

import unreal


DESTINATION_DIRECTORY = "/Game/UI/Effects"
DESTINATION_NAME = "T_Death_BrokenGlass"


source_file = os.path.abspath(
    os.path.join(
        unreal.Paths.project_dir(),
        "SourceArt",
        "UI",
        "Effects",
        "T_Death_BrokenGlass.png",
    )
)
destination_asset = f"{DESTINATION_DIRECTORY}/{DESTINATION_NAME}"
if not os.path.isfile(source_file):
    raise RuntimeError(f"Missing broken-glass source image: {source_file}")

unreal.EditorAssetLibrary.make_directory(DESTINATION_DIRECTORY)

task = unreal.AssetImportTask()
task.set_editor_property("filename", source_file)
task.set_editor_property("destination_path", DESTINATION_DIRECTORY)
task.set_editor_property("destination_name", DESTINATION_NAME)
task.set_editor_property("automated", True)
task.set_editor_property("replace_existing", True)
task.set_editor_property("save", True)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

texture = unreal.EditorAssetLibrary.load_asset(destination_asset)
if not isinstance(texture, unreal.Texture2D):
    raise RuntimeError(
        f"Broken-glass import did not create a Texture2D at {destination_asset}"
    )

# Preserve the transparent PNG while configuring it as a crisp UI overlay.
texture.set_editor_property("srgb", True)
texture.set_editor_property("compression_no_alpha", False)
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
unreal.log(f"Broken-glass death overlay ready: {destination_asset}")
