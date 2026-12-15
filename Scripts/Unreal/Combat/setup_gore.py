# UE 5.8 editor script (R3 gore): content for dismemberment and the visible blood burst. Logic: Source/KochSimulator/Combat/KochGore*.
# Creates under /Game/KochSimulator/Combat/Gore (new files only, nothing LFS-locked is touched):
#   M_KochGore + MI_Gore_Flesh/_Bone/_Guts/_Brain   dark wet meat, colour broken up by object-space noise (subsurface glowed pink
#                                                  like plastic in daylight)
#   SM_Gore_Chunk_01..04, SM_Gore_Bone_01..02, SM_Gore_Guts_01..02 (physics gibs), SM_Gore_Stump (cap on a severed limb)
#   NS_KochBloodSpray  droplet streaks along the shot (every hit, and the big one when a part comes off)
#   NS_KochBloodBurst  dark red mist puff, 5-16 cm, see-through (the "boom" a hit makes)
#   NS_KochBloodSpurt  a narrow jet from a stump, played a few times as the heart pumps
#   FX/M_KochTracerSolid  the tracer streak (UKochGunFxSubsystem uses it when present)
# Inputs: C:/Dev/KOCH-ASSETS/gore/models (Scripts/Blender/make_gore_meshes.py). Niagara systems come from the engine DirectionalBurst
# template with module inputs written by UKochFXEditorLibrary (C++), using setup_kills.py's helpers (loaded without running it).
# Run headless:  UnrealEditor-Cmd.exe KochSimulator.uproject -run=pythonscript -script="<repo>/Scripts/Unreal/Combat/setup_gore.py" -unattended -nosplash -nullrhi
import os

import unreal

GORE = "/Game/KochSimulator/Combat/Gore"
MODELS = "C:/Dev/KOCH-ASSETS/gore/models"
HERE = os.path.dirname(os.path.abspath(__file__))


def kills():
    """setup_kills.py's helpers (mist material, DirectionalBurst systems), without running its main()."""
    path = os.path.join(HERE, "setup_kills.py")
    with open(path, encoding="utf-8") as f:
        source = f.read().rsplit("\nmain()", 1)[0]
    ns = {"__file__": path, "__name__": "setup_kills_helpers"}
    exec(compile(source, path, "exec"), ns)
    return ns


K = kills()
L, exists, create_asset, save, expr, link = K["L"], K["exists"], K["create_asset"], K["save"], K["expr"], K["link"]


def log(text):
    unreal.log_warning(f"setup_gore: {text}")


# ---------------------------------------------------------------- materials

def gore_material():
    """Default lit, wet. Colour = Color x (0.55..1.15 by object-space noise), so every gib is blotchy and no two look alike."""
    path = f"{GORE}/M_KochGore"
    if exists(path):
        # a first version was subsurface (it glowed pink in daylight): switch it in place
        m = L(path)
        if m.get_editor_property("shading_model") != unreal.MaterialShadingModel.MSM_DEFAULT_LIT:
            m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
            unreal.MaterialEditingLibrary.recompile_material(m)
            save(m)
        return m
    m = create_asset("M_KochGore", GORE, unreal.Material, unreal.MaterialFactoryNew())
    color = expr(m, unreal.MaterialExpressionVectorParameter, -900, -200, parameter_name="Color", default_value=unreal.LinearColor(0.2, 0.015, 0.012, 1.0))
    rough = expr(m, unreal.MaterialExpressionScalarParameter, -900, 100, parameter_name="Roughness", default_value=0.25)
    pos = expr(m, unreal.MaterialExpressionLocalPosition, -1300, 0)
    noise = expr(m, unreal.MaterialExpressionNoise, -1050, 0)
    noise.set_editor_property("scale", 0.35)
    noise.set_editor_property("levels", 4)
    noise.set_editor_property("output_min", 0.55)
    noise.set_editor_property("output_max", 1.15)
    link(pos, "", noise, "World Position")  # the pin is named for its default (world position); local keeps the blotches on the gib
    tint = expr(m, unreal.MaterialExpressionMultiply, -600, -100)
    link(color, "", tint, "A")
    link(noise, "", tint, "B")
    # wetter where darker: roughness follows the blotches a little
    wet = expr(m, unreal.MaterialExpressionMultiply, -600, 100)
    link(rough, "", wet, "A")
    link(noise, "", wet, "B")
    unreal.MaterialEditingLibrary.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(wet, "", unreal.MaterialProperty.MP_ROUGHNESS)
    unreal.MaterialEditingLibrary.recompile_material(m)
    save(m)
    return m


def gore_instance(name, parent, color, roughness):
    path = f"{GORE}/{name}"
    mi = L(path) if exists(path) else create_asset(name, GORE, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel = unreal.MaterialEditingLibrary
    mel.set_material_instance_parent(mi, parent)
    mel.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(*color, 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", roughness)
    mel.update_material_instance(mi)
    save(mi)
    return mi


# ---------------------------------------------------------------- meshes

def import_mesh(name, slots, collision):
    """FBX -> static mesh; slots: {fbx material name: material}; collision: True (a simple hull made on import, so gibs bounce
    and roll) or False (the stump cap rides on a body). The static-mesh editor subsystem that adds shapes afterwards is missing
    in a commandlet run, so the importer makes them."""
    path = f"{GORE}/{name}"
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(MODELS, f"{name}.fbx"))
    task.set_editor_property("destination_path", GORE)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    options = unreal.FbxImportUI()
    options.set_editor_property("import_mesh", True)
    options.set_editor_property("import_as_skeletal", False)
    options.set_editor_property("import_materials", False)
    options.set_editor_property("import_textures", False)
    options.set_editor_property("import_animations", False)
    data = options.get_editor_property("static_mesh_import_data")
    data.set_editor_property("combine_meshes", True)
    data.set_editor_property("auto_generate_collision", bool(collision))
    data.set_editor_property("generate_lightmap_u_vs", False)
    task.set_editor_property("options", options)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    mesh = L(path)
    if not mesh:
        raise RuntimeError(f"setup_gore: import failed {name}")
    # materials by slot name
    materials = mesh.get_editor_property("static_materials")
    for i, slot in enumerate(materials):
        key = str(slot.get_editor_property("material_slot_name"))
        if key in slots:
            mesh.set_material(i, slots[key])
    body = mesh.get_editor_property("body_setup")
    shapes = 0
    if body:
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
        geom = body.get_editor_property("agg_geom")
        shapes = sum(len(geom.get_editor_property(k)) for k in ("sphere_elems", "box_elems", "sphyl_elems", "convex_elems"))
    if collision and shapes == 0:
        unreal.log_error(f"setup_gore: {name} has no collision: gibs would hang in the air")
    save(mesh)
    log(f"{name}: slots {[str(s.get_editor_property('material_slot_name')) for s in materials]}, {shapes} collision shapes, bounds {mesh.get_bounds().box_extent}")
    return mesh


# ---------------------------------------------------------------- blood

def blood_fx():
    fx = "/Game/KochSimulator/Combat/FX"
    master = K["mist_material"]()
    mist = K["mist_instance"]("MI_KochMist_BloodHeavy", master, (0.1, 0.004, 0.003), 0.55, 8.0, 25.0)
    drop = K["mist_instance"]("MI_KochBlood_Drop", master, (0.075, 0.0, 0.0), 1.0, 4.0, 12.0)
    burst, system = K["burst"], K["impact_system"]
    # a commandlet run has not scanned plugin content: the template must be in the registry to be duplicated
    unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(["/Niagara/DefaultAssets/Templates"], True)
    K["FX"] = GORE  # new systems go to the gore folder
    out = {
        # droplet streaks along the shot: velocity-aligned (width, length) cm
        "spray": system("NS_KochBloodSpray", drop, burst(70, (0.35, 0.8), ((0.5, 2.5), (1.2, 6.0)), (250.0, 800.0), 22.0, -980.0), True),
        # the puff: a short dark cloud that hangs and sinks
        "burst": system("NS_KochBloodBurst", mist, burst(10, (0.18, 0.45), (5.0, 16.0), (40.0, 180.0), 40.0, -250.0)),
        # a stump's pulse: a narrow jet that arcs down
        "spurt": system("NS_KochBloodSpurt", drop, burst(26, (0.4, 0.8), ((0.6, 3.0), (1.4, 7.0)), (220.0, 420.0), 7.0, -980.0), True),
    }
    K["FX"] = fx
    return out


def tracer_material():
    """Tracer streak: unlit and opaque (the weapons' additive M_KochTracer is never drawn here). Colour x the inverse of the
    eye adaptation, so the streak is as bright on screen in daylight as at dusk."""
    path = "/Game/KochSimulator/Combat/FX/M_KochTracerSolid"
    if exists(path):
        return L(path)
    m = create_asset("M_KochTracerSolid", "/Game/KochSimulator/Combat/FX", unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    color = expr(m, unreal.MaterialExpressionVectorParameter, -600, 0, parameter_name="Color", default_value=unreal.LinearColor(6.0, 2.6, 0.6, 1.0))
    if hasattr(unreal, "MaterialExpressionEyeAdaptationInverse"):
        inverse = expr(m, unreal.MaterialExpressionEyeAdaptationInverse, -600, 200)
        lit = expr(m, unreal.MaterialExpressionMultiply, -300, 0)
        link(color, "", lit, "A")
        link(inverse, "", lit, "B")
        unreal.MaterialEditingLibrary.connect_material_property(lit, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        unreal.MaterialEditingLibrary.connect_material_property(color, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        log("no EyeAdaptationInverse node: tracer brightness is fixed")
    unreal.MaterialEditingLibrary.recompile_material(m)
    save(m)
    return m


def blood_decals():
    """Blood on the ground and on bodies (setup_combat.py's MI_Decal_Blood*): dark maroon where thin, near black where it pools;
    the first colours read as red paint in daylight. The instances are LFS files: lock them first (git lfs lock)."""
    mel = unreal.MaterialEditingLibrary
    for name in ["MI_Decal_BloodPool_01", "MI_Decal_BloodPool_02", "MI_Decal_BloodWound_01"] + [f"MI_Decal_BloodSplat_{i:02d}" for i in range(1, 5)]:
        mi = L(f"/Game/KochSimulator/Combat/Materials/{name}")
        if not mi:
            continue
        mel.set_material_instance_vector_parameter_value(mi, "ThinColor", unreal.LinearColor(0.06, 0.003, 0.003, 1.0))
        mel.set_material_instance_vector_parameter_value(mi, "ThickColor", unreal.LinearColor(0.015, 0.0, 0.0, 1.0))
        # a little rougher: a mirror-smooth pool reflected the sky and read pink at its edges
        mel.set_material_instance_scalar_parameter_value(mi, "Roughness", 0.18)
        mel.update_material_instance(mi)
        save(mi)
    log("blood decals recoloured")


def main():
    if "decals" in __import__("sys").argv[1:] or os.environ.get("KOCH_GORE_DECALS"):
        blood_decals()
    if not os.path.isdir(MODELS):
        raise RuntimeError(f"setup_gore: no {MODELS}; run Scripts/Blender/make_gore_meshes.py first")
    master = gore_material()
    flesh = gore_instance("MI_Gore_Flesh", master, (0.11, 0.007, 0.005), 0.16)
    bone = gore_instance("MI_Gore_Bone", master, (0.5, 0.44, 0.34), 0.5)
    guts = gore_instance("MI_Gore_Guts", master, (0.15, 0.035, 0.032), 0.1)
    gore_instance("MI_Gore_Brain", master, (0.32, 0.17, 0.16), 0.18)
    for i in range(1, 5):
        import_mesh(f"SM_Gore_Chunk_{i:02d}", {"Flesh": flesh}, True)
    for i in range(1, 3):
        import_mesh(f"SM_Gore_Bone_{i:02d}", {"Bone": bone}, True)
    for i in range(1, 3):
        import_mesh(f"SM_Gore_Guts_{i:02d}", {"Guts": guts}, True)
    import_mesh("SM_Gore_Stump", {"Flesh": flesh, "Bone": bone}, False)
    tracer_material()
    systems = blood_fx()
    log(f"done: {sorted(systems)}")


main()
