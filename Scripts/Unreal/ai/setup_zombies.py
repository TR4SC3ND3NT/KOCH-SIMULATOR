# UE 5.8 editor script (R2 look): makes /Game/KochSimulator/Combat/M_KochZombieTint, the overlay UKochZombieComponent puts
# on every enemy's skin. Modulate blend: it multiplies the lit skin by green, so pores, shadows and wounds stay visible.
# Idempotent. Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import unreal

FOLDER, NAME = "/Game/KochSimulator/Combat", "M_KochZombieTint"
TINT = unreal.LinearColor(0.22, 0.85, 0.16, 1.0)   # multiplier on the lit skin


def main():
    path = f"{FOLDER}/{NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.load_asset(path)
        unreal.MaterialEditingLibrary.delete_all_material_expressions(material)
    else:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MODULATE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("used_with_skeletal_mesh", True)
    color = unreal.MaterialEditingLibrary.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -350, 0)
    color.set_editor_property("parameter_name", "Tint")
    color.set_editor_property("default_value", TINT)
    unreal.MaterialEditingLibrary.connect_material_property(color, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    unreal.MaterialEditingLibrary.recompile_material(material)
    saved = unreal.EditorAssetLibrary.save_asset(path, False)
    unreal.log_warning(f"setup_zombies: {path} saved={saved}")


main()
