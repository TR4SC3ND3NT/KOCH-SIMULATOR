# UE 5.8 editor script (R2 look): makes /Game/KochSimulator/Combat/M_KochZombieTint, the overlay UKochZombieComponent puts
# on every enemy's skin. Modulate blend: it multiplies the lit skin by green, so pores, shadows and wounds stay visible.
# And M_KochZombieGrime, the same for the outfit: dirt all over, old blood in patches (the project's blood decal masks).
# Idempotent. Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import unreal

FOLDER, NAME = "/Game/KochSimulator/Combat", "M_KochZombieTint"
GRIME, MASKS = "M_KochZombieGrime", ("T_BloodPool_01_M", "T_BloodSplat_03_M")
TINT = unreal.LinearColor(0.22, 0.85, 0.16, 1.0)   # multiplier on the lit skin


def modulate(name):
    """An empty unlit material that multiplies what is behind it."""
    path = f"{FOLDER}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.load_asset(path)
        unreal.MaterialEditingLibrary.delete_all_material_expressions(material)
    else:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MODULATE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("used_with_skeletal_mesh", True)
    return material


def finish(material, node):
    unreal.MaterialEditingLibrary.connect_material_property(node, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    unreal.MaterialEditingLibrary.recompile_material(material)
    saved = unreal.EditorAssetLibrary.save_asset(material.get_path_name().split(".")[0], False)
    unreal.log_warning(f"setup_zombies: {material.get_name()} saved={saved}")


def node(material, kind, x, y, **values):
    made = unreal.MaterialEditingLibrary.create_material_expression(material, getattr(unreal, "MaterialExpression" + kind), x, y)
    for key, value in values.items():
        made.set_editor_property(key, value)
    return made


def main():
    link = unreal.MaterialEditingLibrary.connect_material_expressions
    skin = modulate(NAME)
    finish(skin, node(skin, "VectorParameter", -350, 0, parameter_name="Tint", default_value=TINT))

    cloth = modulate(GRIME)
    shift = node(cloth, "ScalarParameter", -1300, 300, parameter_name="Shift", default_value=0.0)
    masks = []
    for i, (mask, tiling) in enumerate(zip(MASKS, (1.6, 2.3))):
        uv = node(cloth, "TextureCoordinate", -1300, i * 250, u_tiling=tiling, v_tiling=tiling)
        moved = node(cloth, "Add", -1050, i * 250)
        link(uv, "", moved, "A")
        link(shift, "", moved, "B")
        tex = node(cloth, "TextureSample", -850, i * 250, texture=unreal.load_asset(f"{FOLDER}/Textures/{mask}"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        link(moved, "", tex, "Coordinates")
        masks.append(tex)
    both = node(cloth, "Max", -550, 100)
    link(masks[0], "A", both, "A")
    link(masks[1], "A", both, "B")
    part = node(cloth, "Multiply", -400, 100, const_b=0.9)
    link(both, "", part, "A")
    mix = node(cloth, "LinearInterpolate", -200, 0)
    link(node(cloth, "Constant3Vector", -450, -200, constant=unreal.LinearColor(0.50, 0.44, 0.36, 1.0)), "", mix, "A")      # dirt
    link(node(cloth, "Constant3Vector", -450, -50, constant=unreal.LinearColor(0.26, 0.025, 0.02, 1.0)), "", mix, "B")     # old blood
    link(part, "", mix, "Alpha")
    finish(cloth, mix)


main()
