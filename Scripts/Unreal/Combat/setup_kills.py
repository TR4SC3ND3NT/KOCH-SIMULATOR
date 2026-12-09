# UE 5.8 editor script (R3 kills): content for hit reactions, deaths, blood, knife, pepper spray and player-hurt feedback.
# Logic is C++ (Source/KochSimulator/Combat, Player/KochHurtFeedbackComponent, Variant_Shooter/AI/ShooterNPC); this makes
# data and thin Blueprint children only. Run AFTER Scripts/Unreal/setup_combat.py (it reuses DA_KochImpactEffects, ATT_Impact).
# Creates under /Game/KochSimulator/Combat:
#   DA_KochHitReactions            flinch montages (Lyra AM_MM_HitReact_*), death clips (Lyra MM_Death_*), blood mist, coughs, body fall
#   FX/M_KochSprayMist + MI_KochMist_Blood/_Pepper, FX/NS_KochBloodMist, FX/NS_KochPepperMist (engine DirectionalBurst
#   template; module inputs written by UKochFXEditorLibrary, so the C++ must be built first)
#   FX/M_PP_KochHurt               player-hurt post-process (screen-edge blood, low-health desaturation)
#   Audio/A_Heartbeat, A_Tinnitus, A_Cough_01..04, A_SprayHiss, A_SprayEmpty, A_KnifeSwish_01..03 (+ cues), ATT_Voice, ATT_Melee
#   Items/SM_KochKnife, Items/SM_KochPepperSpray, Items/M_KochItem + MIs, Items/BP_KochKnife, Items/BP_KochPepperSpray
#   DA_KochVoice_Default + Audio/A_Voice_* (phase B: pain, scream, death, choke, dying breath, call for help, surrender placeholders)
#   Items/M_KochKnifeBlade (phase B: blood on the blade; AKochKnife applies it at runtime)
# Inputs (outside the repo): C:/Dev/KOCH-ASSETS/kills/audio (Scripts/Unreal/Combat/synth_kills_sfx.py),
#   C:/Dev/KOCH-ASSETS/kills/models (Scripts/Blender/make_hand_items.py), and Kenney Impact Sounds (CC0) in <project>/_local.
# Idempotent: existing assets are kept and re-tuned. Touches no existing (LFS-locked) asset.
# Gotchas (5.8.4): no module-level aliases of unreal classes or bound methods (Python GC crash); compile a Blueprint after
# changing its defaults; load_asset returns None while PIE runs, so run this outside PIE.
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/Combat/setup_kills.py"      (everything)
#                                 py "<repo>/Scripts/Unreal/Combat/setup_kills.py" fx       (only the two mists)
#                                 py "<repo>/Scripts/Unreal/Combat/setup_kills.py" phaseb   (only the phase B assets; new files)
import os
import sys

import unreal

ROOT = "/Game/KochSimulator/Combat"
FX, AUDIO, ITEMS = f"{ROOT}/FX", f"{ROOT}/Audio", f"{ROOT}/Items"
ACTIONS = "/Game/Characters/Heroes/Mannequin/Animations/Actions"
NIAGARA_TEMPLATE = "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst"
TEMPLATE_EMITTER = "DirectionalBurst"

ASSETS = "C:/Dev/KOCH-ASSETS/kills"
SYNTH = os.path.join(ASSETS, "audio")
MODELS = os.path.join(ASSETS, "models")
KENNEY = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "_local", "downloads", "kenney_impact", "extracted", "Audio")


def L(path):
    return unreal.EditorAssetLibrary.load_asset(path)


def exists(path):
    return unreal.EditorAssetLibrary.does_asset_exist(path)


def create_asset(name, folder, cls, factory):
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, cls, factory)


def save(asset):
    """Saves, or warns when the file is read-only (an LFS-lockable asset that is not locked)."""
    filename = unreal.SystemLibrary.get_system_path(asset)
    if filename and os.path.isfile(filename) and not os.access(filename, os.W_OK):
        unreal.log_warning(f"setup_kills: {asset.get_name()} is read-only (not locked): changed in memory only")
        return
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def import_file(src, dest, name):
    """Imports src as dest/name unless it is already there."""
    path = f"{dest}/{name}"
    if exists(path):
        return L(path)
    if not os.path.isfile(src):
        raise FileNotFoundError(f"{src}: run synth_kills_sfx.py / make_hand_items.py, or fetch Kenney Impact Sounds into _local first")
    task = unreal.AssetImportTask()
    task.filename, task.destination_path, task.destination_name = src, dest, name
    task.automated, task.save, task.replace_existing = True, True, False
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return L(path)


# ---------------------------------------------------------------- audio

def attenuation(name, inner, falloff):
    """Full volume inside `inner` cm, natural (dB-linear) falloff over the next `falloff` cm."""
    path = f"{AUDIO}/{name}"
    if exists(path):
        return path
    a = create_asset(name, AUDIO, unreal.SoundAttenuation, unreal.SoundAttenuationFactory())
    s = a.get_editor_property("attenuation")
    s.set_editor_property("distance_algorithm", unreal.AttenuationDistanceModel.NATURAL_SOUND)
    s.set_editor_property("attenuation_shape_extents", unreal.Vector(inner, 0.0, 0.0))
    s.set_editor_property("falloff_distance", falloff)
    a.set_editor_property("attenuation", s)
    save(a)
    return path


def wave(src, name, att=None, looping=False):
    """One imported SoundWave; attenuation on the wave itself, so it works without a cue. Waves setup_combat.py already
    imported (Kenney impacts, LFS-locked) are used as they are."""
    if name.startswith("A_impact") and exists(f"{AUDIO}/{name}"):
        return L(f"{AUDIO}/{name}")
    w = import_file(src, AUDIO, name)
    attenuation_asset = L(att) if att else None
    if w.get_editor_property("looping") != looping or w.get_editor_property("attenuation_settings") != attenuation_asset:
        w.set_editor_property("looping", looping)
        w.set_editor_property("attenuation_settings", attenuation_asset)
        save(w)
    return w


def cue(name, waves, att, volume=1.0, pitch=(0.95, 1.05)):
    """Random pick plus pitch/volume variation (VibeUE SoundCueService, as in setup_combat.py). Without VibeUE: the first wave."""
    path = f"{AUDIO}/{name}"
    if exists(path):
        return L(path)
    service = getattr(unreal, "SoundCueService", None)
    if service is None:
        unreal.log_warning(f"setup_kills: VibeUE SoundCueService missing, {name} uses its first wave only")
        return waves[0]
    if not service.create_sound_cue(path, "").success:
        raise RuntimeError(f"could not create {path}")
    for i, w in enumerate(waves):
        service.add_wave_player_node(path, w.get_path_name().split(".")[0], -600, i * 130)
    service.add_random_node(path, -330, 0)
    service.add_modulator_node(path, -120, 0)
    nodes = service.list_nodes(path)
    players = [i for i, n in enumerate(nodes) if "WavePlayer" in n.node_class]
    random = next(i for i, n in enumerate(nodes) if "Random" in n.node_class)
    modulator = next(i for i, n in enumerate(nodes) if "Modulator" in n.node_class)
    for slot, player in enumerate(players):
        if not service.connect_nodes(path, random, player, slot):
            raise RuntimeError(f"{name}: wave {slot} not connected")
    if not service.connect_nodes(path, modulator, random, 0):
        raise RuntimeError(f"{name}: random not connected")
    for prop, value in (("PitchMin", pitch[0]), ("PitchMax", pitch[1]), ("VolumeMin", 0.9), ("VolumeMax", 1.0)):
        service.set_node_property(path, modulator, prop, str(value))
    service.set_root_node(path, modulator)
    service.set_volume_multiplier(path, volume)
    service.set_attenuation(path, att)
    service.save_sound_cue(path)
    return L(path)


def make_audio():
    att_voice = attenuation("ATT_Voice", 300.0, 2500.0)
    att_melee = attenuation("ATT_Melee", 150.0, 1500.0)
    att_impact = f"{AUDIO}/ATT_Impact" if exists(f"{AUDIO}/ATT_Impact") else attenuation("ATT_Impact", 200.0, 5000.0)

    out = {}
    # 2D, played by UKochHurtFeedbackComponent from fixed paths
    out["heartbeat"] = wave(os.path.join(SYNTH, "heartbeat_loop.wav"), "A_Heartbeat", None, True)
    out["tinnitus"] = wave(os.path.join(SYNTH, "tinnitus.wav"), "A_Tinnitus")
    # placeholders until the team records voices: the hit reaction picks one at random
    out["coughs"] = [wave(os.path.join(SYNTH, f"cough_{i:02d}.wav"), f"A_Cough_{i:02d}", att_voice) for i in range(1, 5)]
    out["hiss"] = wave(os.path.join(SYNTH, "spray_hiss_loop.wav"), "A_SprayHiss", att_melee, True)
    out["empty"] = wave(os.path.join(SYNTH, "spray_empty.wav"), "A_SprayEmpty", att_melee)

    swishes = [wave(os.path.join(SYNTH, f"knife_swish_{i:02d}.wav"), f"A_KnifeSwish_{i:02d}", att_melee) for i in range(1, 4)]
    out["swish"] = cue("A_KnifeSwish_Cue", swishes, att_melee, 0.8, (0.92, 1.1))
    punches = [wave(os.path.join(KENNEY, f"impactPunch_heavy_{i:03d}.ogg"), f"A_impactPunch_heavy_{i:03d}", att_melee) for i in range(5)]
    out["flesh"] = cue("A_KnifeFlesh_Cue", punches, att_melee, 1.0, (0.78, 0.92))
    metal = [wave(os.path.join(KENNEY, f"impactMetal_light_{i:03d}.ogg"), f"A_impactMetal_light_{i:03d}", att_impact) for i in range(5)]
    out["wall"] = cue("A_KnifeWall_Cue", metal, att_melee, 0.8, (1.15, 1.35))
    soft = [wave(os.path.join(KENNEY, f"impactSoft_heavy_{i:03d}.ogg"), f"A_impactSoft_heavy_{i:03d}", att_impact) for i in range(5)]
    out["bodyfall"] = cue("A_BodyFall_Cue", soft, att_impact, 1.0, (0.55, 0.7))
    return out


# ---------------------------------------------------------------- materials

def expr(material, cls, x, y, **props):
    e = unreal.MaterialEditingLibrary.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        e.set_editor_property(key, value)
    return e


def link(src, out, dst, pin):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(src, out, dst, pin):
        raise RuntimeError(f"material link failed: {src.get_name()}.{out} -> {dst.get_name()}.{pin}")


def custom(material, x, y, code, inputs, output_type):
    node = expr(material, unreal.MaterialExpressionCustom, x, y, code=code, output_type=output_type)
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    return node


MIST_OPACITY_HLSL = """float2 d = UV * 2.0 - 1.0;
float r = saturate(1.0 - dot(d, d));
float nearFade = saturate((Depth - Start) / max(Length, 1.0));
return r * r * Alpha * Scale * nearFade;"""


def mist_material():
    """Soft round translucent sprite, cheaply lit (volumetric non-directional). Colour comes from the material (Tint), not from
    the particle, so a template's colour curves cannot turn it pale; the particle's alpha only fades it. Sprites closer to the
    camera than NearFadeStart + NearFadeLength (cm) fade out, so a spray in the player's face never covers the view."""
    path = f"{FX}/M_KochSprayMist"
    if exists(path):
        return L(path)
    m = create_asset("M_KochSprayMist", FX, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    m.set_editor_property("used_with_niagara_sprites", True)
    color = expr(m, unreal.MaterialExpressionParticleColor, -900, 0)
    uv = expr(m, unreal.MaterialExpressionTextureCoordinate, -900, 200)
    depth = expr(m, unreal.MaterialExpressionPixelDepth, -900, 300)
    tint = expr(m, unreal.MaterialExpressionVectorParameter, -500, -200, parameter_name="Tint", default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    scale = expr(m, unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name="OpacityScale", default_value=0.5)
    start = expr(m, unreal.MaterialExpressionScalarParameter, -900, 500, parameter_name="NearFadeStart", default_value=20.0)
    length = expr(m, unreal.MaterialExpressionScalarParameter, -900, 600, parameter_name="NearFadeLength", default_value=60.0)
    opacity = custom(m, -500, 250, MIST_OPACITY_HLSL, ["UV", "Alpha", "Depth", "Scale", "Start", "Length"], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    link(uv, "", opacity, "UV")
    link(color, "A", opacity, "Alpha")
    link(depth, "", opacity, "Depth")
    link(scale, "", opacity, "Scale")
    link(start, "", opacity, "Start")
    link(length, "", opacity, "Length")
    unreal.MaterialEditingLibrary.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    unreal.MaterialEditingLibrary.recompile_material(m)
    save(m)
    return m


def mist_instance(name, parent, tint, opacity, near_start, near_length):
    path = f"{FX}/{name}"
    mi = L(path) if exists(path) else create_asset(name, FX, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    unreal.MaterialEditingLibrary.set_material_instance_parent(mi, parent)
    unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
    unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "OpacityScale", opacity)
    unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "NearFadeStart", near_start)
    unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "NearFadeLength", near_length)
    unreal.MaterialEditingLibrary.update_material_instance(mi)
    save(mi)
    return mi


HURT_HLSL = """float2 d = UV - 0.5;
float r = length(d * float2(1.25, 1.0));
float edge = saturate((r - 0.28) / 0.42);
edge = edge * edge * (3.0 - 2.0 * edge);
float side = 1.0;
float2 dir = HitDir.xy;
if (dot(dir, dir) > 0.01)
{
    side = saturate(dot(normalize(d + 0.0001), normalize(dir)) * 0.5 + 0.5);
    side = lerp(0.35, 1.0, side * side);
}
float veins = 0.85 + 0.15 * sin(UV.x * 37.0 + UV.y * 23.0 + sin(UV.y * 11.0) * 3.0);
float pulse = 0.8 + 0.2 * sin(T * 6.2);
float blood = saturate(edge * (Flash * side * 1.15 + LowHealth * 0.75 * pulse) * veins);
float3 c = SceneColor.rgb;
float lum = dot(c, float3(0.2126, 0.7152, 0.0722));
c = lerp(c, lum.xxx, saturate(LowHealth * 0.55 + Flash * 0.15));
float3 tint = float3(0.32, 0.015, 0.01) * (0.35 + 0.65 * lum);
return lerp(c, tint, blood);"""


def hurt_material():
    """Post-process: blood creeping in from the screen edge (stronger toward the shooter) and a desaturated, pulsing low-health view."""
    path = f"{FX}/M_PP_KochHurt"
    if exists(path):
        return L(path)
    m = create_asset("M_PP_KochHurt", FX, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    scene = expr(m, unreal.MaterialExpressionSceneTexture, -900, -200, scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    screen = expr(m, unreal.MaterialExpressionScreenPosition, -900, 0)
    flash = expr(m, unreal.MaterialExpressionScalarParameter, -900, 150, parameter_name="Flash", default_value=0.0)
    low = expr(m, unreal.MaterialExpressionScalarParameter, -900, 250, parameter_name="LowHealth", default_value=0.0)
    hit = expr(m, unreal.MaterialExpressionVectorParameter, -900, 350, parameter_name="HitDirection", default_value=unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
    time = expr(m, unreal.MaterialExpressionTime, -900, 500)
    node = custom(m, -450, 100, HURT_HLSL, ["SceneColor", "UV", "Flash", "LowHealth", "HitDir", "T"], unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    link(scene, "Color", node, "SceneColor")
    link(screen, "ViewportUV", node, "UV")
    link(flash, "", node, "Flash")
    link(low, "", node, "LowHealth")
    link(hit, "", node, "HitDir")
    link(time, "", node, "T")
    unreal.MaterialEditingLibrary.connect_material_property(node, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    unreal.MaterialEditingLibrary.recompile_material(m)
    save(m)
    return m


def item_materials():
    """Plain PBR master and one instance per mesh slot (no textures yet)."""
    path = f"{ITEMS}/M_KochItem"
    if exists(path):
        master = L(path)
    else:
        master = create_asset("M_KochItem", ITEMS, unreal.Material, unreal.MaterialFactoryNew())
        base = expr(master, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="BaseColor", default_value=unreal.LinearColor(0.5, 0.5, 0.5, 1.0))
        metal = expr(master, unreal.MaterialExpressionScalarParameter, -500, 200, parameter_name="Metallic", default_value=0.0)
        rough = expr(master, unreal.MaterialExpressionScalarParameter, -500, 300, parameter_name="Roughness", default_value=0.5)
        unreal.MaterialEditingLibrary.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
        unreal.MaterialEditingLibrary.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
        unreal.MaterialEditingLibrary.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        unreal.MaterialEditingLibrary.recompile_material(master)
        save(master)

    specs = {
        # slot keyword: (instance, base colour (linear), metallic, roughness)
        "Steel": ("MI_KochKnife_Steel", (0.56, 0.57, 0.58), 1.0, 0.3),
        "Grip": ("MI_KochKnife_Grip", (0.022, 0.022, 0.022), 0.0, 0.65),
        "Can": ("MI_KochSpray_Can", (0.30, 0.012, 0.008), 0.6, 0.38),
        "Cap": ("MI_KochSpray_Cap", (0.018, 0.018, 0.018), 0.0, 0.5),
    }
    out = {}
    for key, (name, rgb, metallic, roughness) in specs.items():
        mi_path = f"{ITEMS}/{name}"
        mi = L(mi_path) if exists(mi_path) else create_asset(name, ITEMS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        unreal.MaterialEditingLibrary.set_material_instance_parent(mi, master)
        unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, "BaseColor", unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "Metallic", metallic)
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "Roughness", roughness)
        unreal.MaterialEditingLibrary.update_material_instance(mi)
        save(mi)
        out[key] = mi
    return out


# ---------------------------------------------------------------- meshes

def find_static_mesh(folder, keyword):
    for path in unreal.EditorAssetLibrary.list_assets(folder, False, False):
        asset = L(path)
        if isinstance(asset, unreal.StaticMesh) and keyword.lower() in asset.get_name().lower():
            return asset
    return None


def import_mesh(fbx_name, keyword, materials):
    mesh = find_static_mesh(ITEMS, keyword)
    if mesh is None:
        src = os.path.join(MODELS, fbx_name + ".fbx")
        if not os.path.isfile(src):
            raise FileNotFoundError(f"{src}: run Scripts/Blender/make_hand_items.py first")
        task = unreal.AssetImportTask()
        task.filename, task.destination_path, task.destination_name = src, ITEMS, fbx_name
        task.automated, task.save, task.replace_existing = True, True, False
        options = unreal.FbxImportUI()
        options.set_editor_property("import_mesh", True)
        options.set_editor_property("import_as_skeletal", False)
        options.set_editor_property("import_materials", False)
        options.set_editor_property("import_textures", False)
        options.static_mesh_import_data.set_editor_property("combine_meshes", True)
        task.options = options
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        mesh = find_static_mesh(ITEMS, keyword)
        if mesh is None:
            raise RuntimeError(f"setup_kills: {fbx_name} did not import")

    # our instances on the slots, matched by the Blender material names (M_KochKnife_Steel, ...)
    for index, slot in enumerate(mesh.get_editor_property("static_materials")):
        slot_name = str(slot.get_editor_property("material_slot_name"))
        for key, mi in materials.items():
            if key.lower() in slot_name.lower():
                mesh.set_material(index, mi)
    save(mesh)
    return mesh


def axis_fix(mesh, target):
    """Rotation for the view-mesh component that puts the mesh's long, far-reaching axis on target ('X' tip forward, 'Z' up).
    Guards against FBX axis conversion surprises."""
    box = mesh.get_bounding_box()
    lo, hi = box.min, box.max
    extents = [hi.x - lo.x, hi.y - lo.y, hi.z - lo.z]
    axis = extents.index(max(extents))
    reach_plus = [hi.x, hi.y, hi.z][axis] >= -[lo.x, lo.y, lo.z][axis]
    v = [0.0, 0.0, 0.0]
    v[axis] = 1.0 if reach_plus else -1.0
    found = unreal.Vector(v[0], v[1], v[2])
    rot = unreal.MathLibrary.make_rot_from_x(found) if target == "X" else unreal.MathLibrary.make_rot_from_z(found)
    fix = unreal.Transform(unreal.Vector(0, 0, 0), rot, unreal.Vector(1, 1, 1)).inverse().rotation.rotator()
    unreal.log(f"setup_kills: {mesh.get_name()} extents {['%.1f' % e for e in extents]} cm, long axis {'XYZ'[axis]}{'+' if reach_plus else '-'}, view-mesh rotation {fix}")
    return fix


# ---------------------------------------------------------------- Niagara

def emitter_values(system):
    """{parameter name: [floats]} of the template emitter, from UKochFXEditorLibrary (C++, editor only)."""
    out = {}
    for line in unreal.KochFXEditorLibrary.list_emitter_parameters(system, TEMPLATE_EMITTER):
        head, _, value = line.partition(" = ")
        name = head.split(" ", 1)[1].rsplit(" (", 1)[0]
        try:
            out[name] = [float(v) for v in value.split(",")] if value.strip() else []
        except ValueError:
            out[name] = []
    return out


def mist_system(name, material, tuning):
    """Duplicates the engine DirectionalBurst template (if missing), puts our mist material on its sprites, turns its ribbons
    off and writes typed module inputs (sizes are Vector2D, which VibeUE's string setter cannot parse). Logs every input."""
    path = f"{FX}/{name}"
    if not exists(path):
        if not unreal.EditorAssetLibrary.duplicate_asset(NIAGARA_TEMPLATE, path):
            raise RuntimeError(f"could not duplicate {NIAGARA_TEMPLATE}")
    system = L(path)
    lib = unreal.KochFXEditorLibrary

    changed = lib.setup_sprite_renderers(system, material)
    unreal.log(f"setup_kills: {name}: {changed} renderers set (sprites -> {material.get_name()}, ribbons off)")

    values = emitter_values(system)
    wanted = dict(tuning)
    # the template's speed is a RandomRangeFloat dynamic input; only touch it if it holds a speed (cm/s), not an angle
    speed = wanted.pop("speed")
    for key, pick in (("RandomRangeFloat.Minimum", speed[0]), ("RandomRangeFloat.Maximum", speed[1])):
        current = values.get(f"Constants.{TEMPLATE_EMITTER}.{key}", [])
        if len(current) == 1 and abs(current[0]) >= 50.0:
            wanted[key] = pick
    for key, value in wanted.items():
        full = f"Constants.{TEMPLATE_EMITTER}.{key}"
        components = list(value) if isinstance(value, (tuple, list)) else [float(value)]
        # a scalar given for a Vector2D input (sprite size, scale factor) goes to both axes
        if full in values and len(values[full]) == 2 and len(components) == 1:
            components = components * 2
        if not lib.set_emitter_parameter(system, TEMPLATE_EMITTER, full, [float(c) for c in components]):
            unreal.log_warning(f"setup_kills: {name}: could not set {full} = {components}")
    for line in lib.list_emitter_parameters(system, TEMPLATE_EMITTER):
        unreal.log(f"setup_kills: {name} {line}")
    save(system)
    return system


def make_fx():
    master = mist_material()
    # blood: a short burst of fine dark droplets leaving the wound
    blood = mist_system("NS_KochBloodMist", mist_instance("MI_KochMist_Blood", master, (0.11, 0.004, 0.003), 0.9, 10.0, 30.0), {
        "InitializeParticle.Color": (1.0, 1.0, 1.0, 1.0),
        "InitializeParticle.Lifetime Min": 0.2, "InitializeParticle.Lifetime Max": 0.4,
        "InitializeParticle.Sprite Size Min": 1.0, "InitializeParticle.Sprite Size Max": 3.5,
        "ScaleSpriteSizeBySpeed.Min Scale Factor": 1.0, "ScaleSpriteSizeBySpeed.Max Scale Factor": 1.0,
        "SpawnBurst_Instantaneous.Spawn Count": 40,
        "AddVelocityInCone.Cone Angle": 20.0, "AddVelocityInCone.Cone Axis": (1.0, 0.0, 0.0),
        "GravityForce.Gravity": (0.0, 0.0, -700.0),
        "GenerateLocationEvent.Event Probability": 0.0,
        "speed": (150.0, 450.0),
    })
    # pepper spray: a thin orange-red stream of fine droplets, gone in a third of a second, faded near the eye
    pepper = mist_system("NS_KochPepperMist", mist_instance("MI_KochMist_Pepper", master, (0.75, 0.16, 0.04), 0.3, 45.0, 90.0), {
        "InitializeParticle.Color": (1.0, 1.0, 1.0, 1.0),
        "InitializeParticle.Lifetime Min": 0.25, "InitializeParticle.Lifetime Max": 0.4,
        "InitializeParticle.Sprite Size Min": 2.0, "InitializeParticle.Sprite Size Max": 6.0,
        "ScaleSpriteSizeBySpeed.Min Scale Factor": 1.0, "ScaleSpriteSizeBySpeed.Max Scale Factor": 1.0,
        "SpawnBurst_Instantaneous.Spawn Count": 18,
        "AddVelocityInCone.Cone Angle": 5.0, "AddVelocityInCone.Cone Axis": (1.0, 0.0, 0.0),
        "GravityForce.Gravity": (0.0, 0.0, -150.0),
        "GenerateLocationEvent.Event Probability": 0.0,
        "speed": (700.0, 900.0),
    })
    return blood, pepper


# ---------------------------------------------------------------- data and Blueprints

def make_reactions(audio, blood_mist):
    path = f"{ROOT}/DA_KochHitReactions"
    if exists(path):
        da = L(path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.KochHitReactionSet)
        da = create_asset("DA_KochHitReactions", ROOT, unreal.KochHitReactionSet, factory)

    def clips(names):
        out = [L(f"{ACTIONS}/{n}") for n in names]
        missing = [n for n, a in zip(names, out) if a is None]
        if missing:
            raise RuntimeError(f"setup_kills: missing Lyra clips {missing} in {ACTIONS}")
        return out

    # Lyra additive flinches (slot AdditiveHitReact, in ABP_KochEnemy_*); front = hit from the front
    da.set_editor_property("flinch_front", clips([f"AM_MM_HitReact_Front_Lgt_{i:02d}" for i in range(1, 5)] + ["AM_MM_HitReact_Front_Med_01", "AM_MM_HitReact_Front_Med_02"]))
    da.set_editor_property("flinch_back", clips(["AM_MM_HitReact_Back_Lgt_01", "AM_MM_HitReact_Back_Med_01"]))
    da.set_editor_property("flinch_left", clips(["AM_MM_HitReact_Left_Lgt_01", "AM_MM_HitReact_Left_Med_01"]))
    da.set_editor_property("flinch_right", clips(["AM_MM_HitReact_Right_Lgt_01", "AM_MM_HitReact_Right_Med_01"]))
    da.set_editor_property("flinch_heavy", clips(["AM_MM_HitReact_Front_Hvy_01"]))
    # death clips are the powered ragdoll's motor target (played as a single-node animation)
    da.set_editor_property("death_front", clips(["MM_Death_Front_01", "MM_Death_Front_02", "MM_Death_Front_03"]))
    da.set_editor_property("death_back", clips(["MM_Death_Back_01"]))
    da.set_editor_property("death_left", clips(["MM_Death_Left_01"]))
    da.set_editor_property("death_right", clips(["MM_Death_Right_01"]))
    da.set_editor_property("blood_mist", blood_mist)
    da.set_editor_property("blood_effects", L(f"{ROOT}/DA_KochImpactEffects"))
    da.set_editor_property("body_fall_sound", audio["bodyfall"])
    da.set_editor_property("cough_sounds", audio["coughs"])
    save(da)
    return da


def child_bp(folder, name, parent_class):
    path = f"{folder}/{name}"
    if exists(path):
        return L(path)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    return create_asset(name, folder, unreal.Blueprint, factory)


def apply_defaults(bp):
    """Compiles (see the header note) and saves a Blueprint whose class defaults were just changed."""
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)


def make_items(audio, pepper_mist):
    materials = item_materials()

    knife_mesh = import_mesh("SM_KochKnife", "Knife", materials)
    knife = child_bp(ITEMS, "BP_KochKnife", unreal.KochKnife.static_class())
    c = unreal.get_default_object(knife.generated_class())
    view = c.get_editor_property("view_mesh")
    view.set_editor_property("static_mesh", knife_mesh)
    view.set_editor_property("relative_rotation", axis_fix(knife_mesh, "X"))
    c.set_editor_property("impact_effects", L(f"{ROOT}/DA_KochImpactEffects"))
    c.set_editor_property("swing_sound", audio["swish"])
    c.set_editor_property("flesh_sound", audio["flesh"])
    c.set_editor_property("wall_sound", audio["wall"])
    del c, view
    apply_defaults(knife)

    spray_mesh = import_mesh("SM_KochPepperSpray", "Spray", materials)
    spray = child_bp(ITEMS, "BP_KochPepperSpray", unreal.KochPepperSpray.static_class())
    c = unreal.get_default_object(spray.generated_class())
    view = c.get_editor_property("view_mesh")
    view.set_editor_property("static_mesh", spray_mesh)
    view.set_editor_property("relative_rotation", axis_fix(spray_mesh, "Z"))
    c.set_editor_property("mist_system", pepper_mist)
    c.set_editor_property("hiss_sound", audio["hiss"])
    c.set_editor_property("empty_sound", audio["empty"])
    del c, view
    apply_defaults(spray)
# ---------------------------------------------------------------- phase B: voices and the bloody blade

VOICE_FILES = {
    # cue: (wave prefix, count)
    "PAIN": ("voice_pain", 6),
    "PAIN_HEAVY": ("voice_painheavy", 4),
    "DEATH": ("voice_death", 3),
    "CHOKE": ("voice_choke", 3),
    "DYING_BREATH": ("voice_dyingbreath", 5),
    "CALL_FOR_HELP": ("voice_help", 3),
    "SURRENDER": ("voice_surrender", 3),
}


def make_voice():
    """DA_KochVoice_Default: synthesized placeholder lines per cue (replace the waves with recordings, keep the asset)."""
    att_voice = attenuation("ATT_Voice", 300.0, 2500.0)
    lines = {}
    for cue_name, (prefix, count) in VOICE_FILES.items():
        waves = []
        for i in range(1, count + 1):
            stem = f"{prefix}_{i:02d}"
            asset_name = "A_Voice_" + "".join(part.capitalize() for part in stem.split("_")[1:])
            waves.append(wave(os.path.join(SYNTH, stem + ".wav"), asset_name, att_voice))
        entry = unreal.KochVoiceLines()
        entry.set_editor_property("sounds", waves)
        lines[getattr(unreal.KochVoiceCue, cue_name)] = entry
    coughs = [L(f"{AUDIO}/A_Cough_{i:02d}") for i in range(1, 5)]
    if all(coughs):
        entry = unreal.KochVoiceLines()
        entry.set_editor_property("sounds", coughs)
        lines[unreal.KochVoiceCue.COUGH] = entry

    path = f"{ROOT}/DA_KochVoice_Default"
    if exists(path):
        da = L(path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.KochVoiceSet)
        da = create_asset("DA_KochVoice_Default", ROOT, unreal.KochVoiceSet, factory)
    da.set_editor_property("lines", lines)
    da.set_editor_property("pitch_range", unreal.Vector2D(0.93, 1.07))
    save(da)
    return da


BLADE_COVER_HLSL = """float x = dot(P, Axis.xyz);
float start = Tip - Length;
float wave = 0.75 + 0.25 * sin(P.y * 1.7 + P.z * 2.3 + x * 0.45);
float edge = Tip - Blood * Length * wave;
return saturate((x - edge) * 0.5) * saturate((x - start) * 2.0) * saturate(Blood * 5.0);"""


def knife_axis():
    """Long axis and tip direction of SM_KochKnife in its own space, as a unit vector, and the tip distance (cm)."""
    mesh = find_static_mesh(ITEMS, "Knife")
    if mesh is None:
        return (1.0, 0.0, 0.0), 22.8
    box = mesh.get_bounding_box()
    lo, hi = [box.min.x, box.min.y, box.min.z], [box.max.x, box.max.y, box.max.z]
    extents = [h - l for h, l in zip(hi, lo)]
    axis = extents.index(max(extents))
    plus = hi[axis] >= -lo[axis]
    v = [0.0, 0.0, 0.0]
    v[axis] = 1.0 if plus else -1.0
    return tuple(v), (hi[axis] if plus else -lo[axis])


def blade_material():
    """M_KochKnifeBlade: brushed steel; Blood (0..1) creeps from the tip toward the guard, wet and dark red when fresh (Wetness 1),
    brown and matte when dry. AKochKnife puts it on the steel slots at runtime and drives both scalars."""
    path = f"{ITEMS}/M_KochKnifeBlade"
    axis, tip = knife_axis()
    if exists(path):
        m = L(path)
    else:
        m = create_asset("M_KochKnifeBlade", ITEMS, unreal.Material, unreal.MaterialFactoryNew())
        pos = expr(m, unreal.MaterialExpressionLocalPosition, -1300, 0)
        # the blade runs from TipDistance back over BladeLength along BladeAxis (mesh space, from the imported bounds)
        axis_p = expr(m, unreal.MaterialExpressionVectorParameter, -1300, 150, parameter_name="BladeAxis", default_value=unreal.LinearColor(axis[0], axis[1], axis[2], 0.0))
        tip_p = expr(m, unreal.MaterialExpressionScalarParameter, -1300, 300, parameter_name="TipDistance", default_value=tip)
        len_p = expr(m, unreal.MaterialExpressionScalarParameter, -1300, 400, parameter_name="BladeLength", default_value=16.5)
        blood = expr(m, unreal.MaterialExpressionScalarParameter, -1300, 500, parameter_name="Blood", default_value=0.0)
        wet = expr(m, unreal.MaterialExpressionScalarParameter, -1300, 600, parameter_name="Wetness", default_value=1.0)
        cover = custom(m, -950, 200, BLADE_COVER_HLSL, ["P", "Axis", "Tip", "Length", "Blood"], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        link(pos, "", cover, "P")
        link(axis_p, "", cover, "Axis")
        link(tip_p, "", cover, "Tip")
        link(len_p, "", cover, "Length")
        link(blood, "", cover, "Blood")

        steel = expr(m, unreal.MaterialExpressionVectorParameter, -950, -400, parameter_name="SteelColor", default_value=unreal.LinearColor(0.56, 0.57, 0.58, 1.0))
        wet_c = expr(m, unreal.MaterialExpressionVectorParameter, -950, -250, parameter_name="WetBlood", default_value=unreal.LinearColor(0.09, 0.0, 0.0, 1.0))
        dry_c = expr(m, unreal.MaterialExpressionVectorParameter, -950, -100, parameter_name="DryBlood", default_value=unreal.LinearColor(0.035, 0.012, 0.008, 1.0))
        blood_c = expr(m, unreal.MaterialExpressionLinearInterpolate, -650, -200)
        link(dry_c, "", blood_c, "A")
        link(wet_c, "", blood_c, "B")
        link(wet, "", blood_c, "Alpha")
        base = expr(m, unreal.MaterialExpressionLinearInterpolate, -400, -300)
        link(steel, "", base, "A")
        link(blood_c, "", base, "B")
        link(cover, "", base, "Alpha")

        metal = expr(m, unreal.MaterialExpressionLinearInterpolate, -400, 0, const_a=1.0, const_b=0.0)
        link(cover, "", metal, "Alpha")
        blood_r = expr(m, unreal.MaterialExpressionLinearInterpolate, -650, 300, const_a=0.6, const_b=0.08)
        link(wet, "", blood_r, "Alpha")
        rough = expr(m, unreal.MaterialExpressionLinearInterpolate, -400, 300, const_a=0.3)
        link(blood_r, "", rough, "B")
        link(cover, "", rough, "Alpha")

        unreal.MaterialEditingLibrary.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
        unreal.MaterialEditingLibrary.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
        unreal.MaterialEditingLibrary.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        unreal.MaterialEditingLibrary.recompile_material(m)
        save(m)
    unreal.log(f"setup_kills: M_KochKnifeBlade blade axis {axis}, tip at {tip:.1f} cm")
    return m


def phase_b():
    make_voice()
    blade_material()
    unreal.log("setup_kills: phase B done (DA_KochVoice_Default, M_KochKnifeBlade)")


def main():
    if "phaseb" in sys.argv[1:]:
        phase_b()
        return
    if "fx" in sys.argv[1:]:
        make_fx()
        unreal.log("setup_kills: fx done (NS_KochBloodMist, NS_KochPepperMist)")
        return
    if not exists(f"{ROOT}/DA_KochImpactEffects"):
        raise RuntimeError("setup_kills: run Scripts/Unreal/setup_combat.py first (DA_KochImpactEffects)")
    audio = make_audio()
    hurt_material()
    blood_mist, pepper_mist = make_fx()
    make_reactions(audio, blood_mist)
    make_items(audio, pepper_mist)
    phase_b()
    unreal.log("setup_kills: done (DA_KochHitReactions, FX, hurt post-process, BP_KochKnife, BP_KochPepperSpray)")


main()
