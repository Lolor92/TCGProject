import unreal


def log_enum_values(enum_type, label):
    names = [name for name in dir(enum_type) if name.isupper()]
    unreal.log(f"TCG_AUTHORING {label}: {', '.join(sorted(names))}")


log_enum_values(unreal.TCGEffectTrigger, "TRIGGERS")
log_enum_values(unreal.TCGEffectStepType, "STEPS")
log_enum_values(unreal.TCGCardElement, "ELEMENTS")

for struct_type, label in (
    (unreal.TCGEffectTargetFilter, "FILTER"),
    (unreal.TCGEffectStep, "STEP"),
    (unreal.TCGCardEffectRef, "EFFECT"),
):
    unreal.log(f"TCG_AUTHORING {label}_DOC {struct_type.__doc__}")
    unreal.log(
        f"TCG_AUTHORING {label}_ATTRS "
        + ", ".join(name for name in dir(struct_type()) if not name.startswith("__"))
    )

for asset_path in unreal.EditorAssetLibrary.list_assets("/Game/Data", recursive=True, include_folder=False):
    asset = unreal.EditorAssetLibrary.load_asset(asset_path)
    if isinstance(asset, unreal.TCG_CardDefinition):
        description = str(asset.get_editor_property("description"))
        description = description.replace("\r", "\\r").replace("\n", "\\n")
        unreal.log(
            "TCG_AUTHORING CARD "
            f"asset={asset_path} "
            f"id={asset.get_editor_property('card_definition_id')} "
            f"name={asset.get_editor_property('display_name')} "
            f"atk={asset.get_editor_property('base_attack')} "
            f"def={asset.get_editor_property('base_defense')} "
            f"description={description} "
            f"art={asset.get_editor_property('card_art')} "
            f"effects={asset.get_editor_property('effects')}"
        )
