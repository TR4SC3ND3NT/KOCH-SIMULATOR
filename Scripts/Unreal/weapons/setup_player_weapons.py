# UE 5.8 editor script (R3 weapons, Checkpoint 3): the player's data-driven rifle, its layered audio and the guitar case.
# Logic is C++ (Source/KochSimulator/Weapons, AShooterWeapon, AShooterCharacter); this only creates data and thin BPs.
# Creates under /Game/KochSimulator/Weapons:
#   Audio/  A_AK_Close/TailIn/TailOut_01..04, A_Case_Unzip/Zip (imported), ATT_GunMech, ATT_GunHandling,
#           SCON_KochGunClose/Tail, SC_AK_Close / Mech / TailOut / TailIn / DryFire / Selector / Draw / Holster / Reload,
#           SC_Case_Unzip / Zip
#   GuitarCase/  SM_KochGuitarCase (Nanite, no collision), M_KochCaseFabric + MI_GuitarCase_Nylon / Webbing / Metal
#   AM_Rifle_Equip (MM_Rifle_Equip on the first-person "Arms" slot, sped up to the draw time)
#   Data/DA_Weapon_AK (UKochWeaponData), BP_Rifle_AK_Player (child of BP_Rifle_AK with that data)
# Changes BP_KochPlayer (LFS-lockable: lock it first, or it is changed in memory only and the script says so):
#   StarterWeaponClass = BP_Rifle_AK_Player; Guitar Case component mesh and zipper sounds.
# Inputs outside the repo (C:/Dev/KOCH-ASSETS/weapons, override with env KOCH_ASSETS):
#   audio/*.wav from Scripts/Unreal/weapons/make_gun_audio.py (CC0 firearm library + procedural zipper)
#   SM_KochGuitarCase.fbx from Scripts/Blender/build_guitar_case.py
# Lyra sounds reused (Epic content, UE-only licence): /Game/Audio/Sounds/Weapons/Rifle (Mech, DryFire, Clip, Bolt).
# Idempotent: existing assets are kept and their tuning re-applied. Run after setup_combat.py (it tunes BP_Rifle_AK).
# Editor Python gotchas (5.8.4): no module-level aliases of unreal classes or bound methods (GC crash); compile a
# Blueprint after changing its class defaults; load_asset returns None while PIE runs (stop PIE first).
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/weapons/setup_player_weapons.py"
import os

import unreal

ROOT = "/Game/KochSimulator/Weapons"
AUDIO = f"{ROOT}/Audio"
CASE = f"{ROOT}/GuitarCase"
DATA = f"{ROOT}/Data"
LYRA = "/Game/Audio/Sounds/Weapons/Rifle"
ASSETS = os.path.join(os.environ.get("KOCH_ASSETS", "C:/Dev/KOCH-ASSETS"), "weapons")

DRAW_TIME = 0.6      # s, rifle up from the sling / out of the opened case
HOLSTER_TIME = 0.45  # s


def L(path):
    return unreal.EditorAssetLibrary.load_asset(path)


def exists(path):
    return unreal.EditorAssetLibrary.does_asset_exist(path)


def save(asset):
    """Saves, or warns when the file is read-only (an LFS-lockable asset that is not locked)."""
    filename = unreal.SystemLibrary.get_system_path(asset)
    if filename and os.path.isfile(filename) and not os.access(filename, os.W_OK):
        unreal.log_warning(f"setup_player_weapons: {asset.get_name()} is read-only (not locked): changed in memory only")
        return
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def create(name, folder, cls, factory):
    path = f"{folder}/{name}"
    if exists(path):
        return L(path)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, cls, factory)


def cdo(bp):
    return unreal.get_default_object(bp.generated_class())


def import_file(src, dest, name, options=None):
    path = f"{dest}/{name}"
    if exists(path):
        return L(path)
    if not os.path.isfile(src):
        raise FileNotFoundError(f"{src}: run make_gun_audio.py / build_guitar_case.py first (see the header)")
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    task.set_editor_property("replace_existing", False)
    if options is not None:
        task.set_editor_property("options", options)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    asset = L(path)
    if asset is None:
        raise RuntimeError(f"import of {src} produced nothing at {path}")
    return asset


# ---------------------------------------------------------------- audio

def attenuation(name, inner, falloff):
    """Full volume inside `inner` cm, natural (dB-linear) falloff over the next `falloff` cm."""
    a = create(name, AUDIO, unreal.SoundAttenuation, unreal.SoundAttenuationFactory())
    s = a.get_editor_property("attenuation")
    s.set_editor_property("distance_algorithm", unreal.AttenuationDistanceModel.NATURAL_SOUND)
    s.set_editor_property("attenuation_shape_extents", unreal.Vector(inner, 0.0, 0.0))
    s.set_editor_property("falloff_distance", falloff)
    a.set_editor_property("attenuation", s)
    save(a)
    return a.get_path_name().split(".")[0]


def concurrency(name, max_count):
    """Caps voices of one layer; full auto at 600 rpm would otherwise stack ~15 overlapping 1.5 s tails."""
    c = create(name, AUDIO, unreal.SoundConcurrency, unreal.SoundConcurrencyFactory())
    s = c.get_editor_property("concurrency")
    s.set_editor_property("max_count", max_count)
    s.set_editor_property("resolution_rule", unreal.MaxConcurrentResolutionRule.STOP_OLDEST)
    c.set_editor_property("concurrency", s)
    save(c)
    return c.get_path_name().split(".")[0]


def wave_paths(waves):
    return [w.get_path_name().split(".")[0] for w in waves]


def random_cue(name, waves, att, volume=1.0, pitch=(0.97, 1.03), conc=None):
    """Random pick of the waves with a little pitch/volume variation, so repeats never sound identical."""
    path = f"{AUDIO}/{name}"
    if not exists(path):
        if not unreal.SoundCueService.create_sound_cue(path, "").success:
            raise RuntimeError(f"could not create {path}")
        for i, wave in enumerate(wave_paths(waves)):
            unreal.SoundCueService.add_wave_player_node(path, wave, -600, i * 130)
        unreal.SoundCueService.add_random_node(path, -330, 0)
        unreal.SoundCueService.add_modulator_node(path, -120, 0)
        nodes = unreal.SoundCueService.list_nodes(path)
        players = [i for i, n in enumerate(nodes) if "WavePlayer" in n.node_class]
        rnd = next(i for i, n in enumerate(nodes) if "Random" in n.node_class)
        mod = next(i for i, n in enumerate(nodes) if "Modulator" in n.node_class)
        for slot, player in enumerate(players):
            if not unreal.SoundCueService.connect_nodes(path, rnd, player, slot):
                raise RuntimeError(f"{name}: wave {slot} not connected")
        if not unreal.SoundCueService.connect_nodes(path, mod, rnd, 0):
            raise RuntimeError(f"{name}: random not connected")
        unreal.SoundCueService.set_root_node(path, mod)
    mod = next(i for i, n in enumerate(unreal.SoundCueService.list_nodes(path)) if "Modulator" in n.node_class)
    for prop, value in (("PitchMin", pitch[0]), ("PitchMax", pitch[1]), ("VolumeMin", 0.9), ("VolumeMax", 1.0)):
        unreal.SoundCueService.set_node_property(path, mod, prop, str(value))
    unreal.SoundCueService.set_volume_multiplier(path, volume)
    unreal.SoundCueService.set_attenuation(path, att)
    if conc:
        unreal.SoundCueService.set_concurrency(path, conc, True)
    unreal.SoundCueService.save_sound_cue(path)
    return L(path)


def sequence_cue(name, steps, att, volume=1.0):
    """steps: (wave, delay s). A mixer of delayed wave players: one cue for a multi-part handling sound (reload)."""
    path = f"{AUDIO}/{name}"
    if not exists(path):
        if not unreal.SoundCueService.create_sound_cue(path, "").success:
            raise RuntimeError(f"could not create {path}")
        unreal.SoundCueService.add_mixer_node(path, len(steps), -150, 0)
        for i, (wave, _) in enumerate(steps):
            unreal.SoundCueService.add_delay_node(path, -400, i * 150)
            unreal.SoundCueService.add_wave_player_node(path, wave_paths([wave])[0], -700, i * 150)
        nodes = unreal.SoundCueService.list_nodes(path)
        mixer = next(i for i, n in enumerate(nodes) if "Mixer" in n.node_class)
        delays = [i for i, n in enumerate(nodes) if "Delay" in n.node_class]
        players = [i for i, n in enumerate(nodes) if "WavePlayer" in n.node_class]
        for slot, (delay, player) in enumerate(zip(delays, players)):
            ok = unreal.SoundCueService.connect_nodes(path, mixer, delay, slot)
            ok = ok and unreal.SoundCueService.connect_nodes(path, delay, player, 0)
            if not ok:
                raise RuntimeError(f"{name}: step {slot} not connected")
        unreal.SoundCueService.set_root_node(path, mixer)
    delays = [i for i, n in enumerate(unreal.SoundCueService.list_nodes(path)) if "Delay" in n.node_class]
    for delay, (_, seconds) in zip(delays, steps):
        unreal.SoundCueService.set_node_property(path, delay, "DelayMin", str(seconds))
        unreal.SoundCueService.set_node_property(path, delay, "DelayMax", str(seconds))
    unreal.SoundCueService.set_volume_multiplier(path, volume)
    unreal.SoundCueService.set_attenuation(path, att)
    unreal.SoundCueService.save_sound_cue(path)
    return L(path)


def lyra(name):
    w = L(f"{LYRA}/{name}")
    if w is None:
        raise RuntimeError(f"{LYRA}/{name} missing (Lyra audio)")
    return w


def build_audio(reload_seconds):
    src = os.path.join(ASSETS, "audio")
    imp = lambda f: import_file(os.path.join(src, f + ".wav"), AUDIO, "A_" + f)
    close = [imp(f"AK_Close_{i:02d}") for i in range(1, 5)]
    tail_in = [imp(f"AK_TailIn_{i:02d}") for i in range(1, 5)]
    tail_out = [imp(f"AK_TailOut_{i:02d}") for i in range(1, 5)]
    unzip, zip_ = imp("Case_Unzip"), imp("Case_Zip")

    att_shot = "/Game/KochSimulator/Combat/Audio/ATT_Gunshot"   # setup_combat.py: 8 m full, natural falloff over 400 m
    if not exists(att_shot):
        att_shot = attenuation("ATT_GunShot", 800.0, 40000.0)
    att_mech = attenuation("ATT_GunMech", 150.0, 2500.0)
    att_hand = attenuation("ATT_GunHandling", 100.0, 1500.0)
    con_close = concurrency("SCON_KochGunClose", 10)
    con_tail = concurrency("SCON_KochGunTail", 6)

    mech = [lyra(f"Weapons_Rifle_Mech_{i:02d}") for i in range(1, 8)]
    s = unreal.KochGunSounds()
    s.set_editor_property("close", random_cue("SC_AK_Close", close, att_shot, 1.0, (0.97, 1.03), con_close))
    s.set_editor_property("mechanical", random_cue("SC_AK_Mech", mech, att_mech, 0.55, (0.95, 1.05), con_close))
    s.set_editor_property("tail_outdoor", random_cue("SC_AK_TailOut", tail_out, att_shot, 0.65, (0.96, 1.04), con_tail))
    s.set_editor_property("tail_indoor", random_cue("SC_AK_TailIn", tail_in, att_shot, 0.5, (0.96, 1.04), con_tail))
    s.set_editor_property("dry_fire", random_cue("SC_AK_DryFire", [lyra("Weapons_Rifle_DryFire_01")], att_hand, 0.8))
    s.set_editor_property("selector", random_cue("SC_AK_Selector", [lyra("Weapons_Rifle_DryFire_01")], att_hand, 0.45, (1.25, 1.32)))
    s.set_editor_property("draw", random_cue("SC_AK_Draw", [mech[1], mech[4]], att_hand, 0.45, (0.9, 0.95)))
    s.set_editor_property("holster", random_cue("SC_AK_Holster", [mech[2], mech[5]], att_hand, 0.35, (0.85, 0.9)))
    # magazine out, new one in, bolt: timed to the reload clip (fractions of its length)
    s.set_editor_property("reload", sequence_cue("SC_AK_Reload", [
        (lyra("Weapons_Rifle_ClipOut_01"), 0.18 * reload_seconds),
        (lyra("Weapons_Rifle_ClipIn_01"), 0.55 * reload_seconds),
        (lyra("Weapons_Rifle_Bolt_01"), 0.78 * reload_seconds)], att_hand, 0.9))
    case_sounds = (random_cue("SC_Case_Unzip", [unzip], att_hand, 0.9, (0.97, 1.03)),
                   random_cue("SC_Case_Zip", [zip_], att_hand, 0.9, (0.97, 1.03)))
    return s, case_sounds


# ---------------------------------------------------------------- guitar case

def _set(obj, prop, value):
    try:
        obj.set_editor_property(prop, value)
    except Exception as e:   # renamed in this engine version: log, keep going
        unreal.log_warning(f"setup_player_weapons: {type(obj).__name__}.{prop} not set ({e})")


def fbx_options():
    p = unreal.InterchangeGenericAssetsPipeline()
    mp = p.get_editor_property("mesh_pipeline")
    _set(mp, "import_static_meshes", True)
    _set(mp, "import_skeletal_meshes", False)
    _set(mp, "collision", False)
    _set(mp, "build_nanite", True)
    _set(mp, "generate_lightmap_u_vs", False)
    cp = p.get_editor_property("common_meshes_properties")
    _set(cp, "force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_STATIC_MESH)
    _set(p.get_editor_property("material_pipeline"), "import_materials", False)
    _set(p, "asset_name", "SM_KochGuitarCase")
    ov = unreal.InterchangePipelineStackOverride()
    ov.add_pipeline(p)
    return ov


def expr(material, cls, x, y, **props):
    e = unreal.MaterialEditingLibrary.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        e.set_editor_property(key, value)
    return e


def fabric_master():
    """Plain PBR master: colour, roughness, metallic. A tiling fabric weave is a Phase B upgrade."""
    path = f"{CASE}/M_KochCaseFabric"
    if exists(path):
        return L(path)
    m = create("M_KochCaseFabric", CASE, unreal.Material, unreal.MaterialFactoryNew())
    mel = unreal.MaterialEditingLibrary
    base = expr(m, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="BaseColor",
                default_value=unreal.LinearColor(0.02, 0.02, 0.022, 1.0))
    rough = expr(m, unreal.MaterialExpressionScalarParameter, -500, 200, parameter_name="Roughness", default_value=0.72)
    metal = expr(m, unreal.MaterialExpressionScalarParameter, -500, 300, parameter_name="Metallic", default_value=0.0)
    mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    mel.recompile_material(m)
    save(m)
    return m


def case_instance(name, parent, rgb, rough, metal):
    mi = create(name, CASE, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel = unreal.MaterialEditingLibrary
    mel.set_material_instance_parent(mi, parent)
    mel.set_material_instance_vector_parameter_value(mi, "BaseColor", unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", rough)
    mel.set_material_instance_scalar_parameter_value(mi, "Metallic", metal)
    mel.update_material_instance(mi)
    save(mi)
    return mi


def build_case_mesh():
    sm = import_file(os.path.join(ASSETS, "SM_KochGuitarCase.fbx"), CASE, "SM_KochGuitarCase", fbx_options())
    if not isinstance(sm, unreal.StaticMesh):
        raise RuntimeError(f"SM_KochGuitarCase is a {type(sm).__name__}, expected a StaticMesh")
    master = fabric_master()
    mats = {"Nylon": case_instance("MI_GuitarCase_Nylon", master, (0.018, 0.018, 0.02), 0.72, 0.0),
            "Webbing": case_instance("MI_GuitarCase_Webbing", master, (0.03, 0.03, 0.03), 0.85, 0.0),
            "Metal": case_instance("MI_GuitarCase_Metal", master, (0.35, 0.35, 0.36), 0.35, 1.0)}
    sm.modify()
    for slot, mi in mats.items():
        index = sm.get_material_index(slot)
        if index < 0:
            unreal.log_warning(f"setup_player_weapons: SM_KochGuitarCase has no slot {slot}")
            continue
        sm.set_material(index, mi)
    ns = sm.get_editor_property("nanite_settings")
    ns.set_editor_property("enabled", True)
    unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).set_nanite_settings(sm, ns, True)
    save(sm)
    return sm


# ---------------------------------------------------------------- weapon data and Blueprints

def equip_montage():
    path = f"{ROOT}/AM_Rifle_Equip"
    src = L("/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Equip")
    if exists(path):
        m = L(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", src)
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset("AM_Rifle_Equip", ROOT, unreal.AnimMontage, f)
    tracks = m.get_editor_property("slot_anim_tracks")
    for t in tracks:
        t.set_editor_property("slot_name", "Arms")   # the slot ABP_FP_Weapon plays the shoot and reload montages on
    m.set_editor_property("slot_anim_tracks", tracks)
    # the clip is longer than a combat draw: play it faster so it ends with the draw
    m.set_editor_property("rate_scale", max(1.0, src.get_play_length() / DRAW_TIME))
    save(m)
    return m


def weapon_data(sounds):
    path = f"{DATA}/DA_Weapon_AK"
    if exists(path):
        da = L(path)
    else:
        f = unreal.DataAssetFactory()
        f.set_editor_property("data_asset_class", unreal.KochWeaponData)
        da = unreal.AssetToolsHelpers.get_asset_tools().create_asset("DA_Weapon_AK", DATA, unreal.KochWeaponData, f)

    reload_montage = L(f"{ROOT}/AM_Rifle_Reload")
    reload_seconds = reload_montage.get_play_length() if reload_montage else 2.4

    # 7.62x39 from a 415 mm barrel: ~715 m/s, real drop (gravity 1); damage as tuned in setup_combat.py
    bullet = cdo(L(f"{ROOT}/BP_Rifle_AK")).get_editor_property("bullet_spec")
    bullet.set_editor_property("muzzle_speed", 71500.0)
    bullet.set_editor_property("damage", 55.0)
    bullet.set_editor_property("gravity_scale", 1.0)
    bullet.set_editor_property("penetration_power", 1.0)
    effects = L("/Game/KochSimulator/Combat/DA_KochImpactEffects")
    if effects:
        bullet.set_editor_property("impact_effects", effects)

    recoil = unreal.KochRecoilSpec()
    for k, v in (("pitch_kick", 0.6), ("yaw_kick", 0.22), ("recovery_fraction", 0.65), ("recovery_delay", 0.12),
                 ("recovery_speed", 9.0), ("shake_scale", 1.0), ("spread_per_shot", 0.3), ("max_spread_heat", 2.5),
                 ("spread_cool_rate", 5.0)):
        recoil.set_editor_property(k, v)

    for k, v in (("display_name", unreal.Text("Rifle")),   # TODO_LORE: in-world name of the hero's rifle
                 ("slot", unreal.KochItemSlot.PRIMARY),
                 ("fire_modes", [unreal.KochFireMode.AUTO, unreal.KochFireMode.SEMI]),
                 ("rounds_per_minute", 600.0), ("burst_count", 3), ("magazine_size", 30),
                 ("reload_time", reload_seconds), ("draw_time", DRAW_TIME), ("holster_time", HOLSTER_TIME),
                 ("bullet", bullet),
                 ("zone_damage_scale", {unreal.KochHitZone.HEAD: 1.0, unreal.KochHitZone.TORSO: 1.0,
                                        unreal.KochHitZone.ARM: 1.0, unreal.KochHitZone.LEG: 1.0}),
                 ("recoil", recoil), ("hip_spread", 1.0), ("view_kick", 1.3), ("camera_punch", 1.0),
                 ("sounds", sounds), ("reload_montage", reload_montage), ("draw_montage", equip_montage()),
                 ("shot_loudness", 1.0), ("shot_noise_range", 5000.0)):
        da.set_editor_property(k, v)
    save(da)
    return da, reload_seconds


def child_bp(folder, name, parent_class):
    path = f"{folder}/{name}"
    if exists(path):
        return L(path)
    f = unreal.BlueprintFactory()
    f.set_editor_property("parent_class", parent_class)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Blueprint, f)


def apply_defaults(bp):
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)


def main():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError("stop PIE first (assets cannot be loaded while it runs)")

    reload_montage = L(f"{ROOT}/AM_Rifle_Reload")
    sounds, (case_open, case_close) = build_audio(reload_montage.get_play_length() if reload_montage else 2.4)
    da, reload_s = weapon_data(sounds)
    case_mesh = build_case_mesh()

    ak = L(f"{ROOT}/BP_Rifle_AK")
    rifle = child_bp(ROOT, "BP_Rifle_AK_Player", ak.generated_class())
    c = cdo(rifle)
    c.set_editor_property("weapon_data", da)
    del c   # no Python reference to the old default object across the compile
    apply_defaults(rifle)

    player = L(f"{ROOT}/BP_KochPlayer")
    c = cdo(player)
    c.set_editor_property("starter_weapon_class", rifle.generated_class())
    case = c.get_editor_property("guitar_case")
    case.set_editor_property("static_mesh", case_mesh)
    case.set_editor_property("open_sound", case_open)
    case.set_editor_property("close_sound", case_close)
    # knife (slot 3) and pepper spray (slot 4) from Combat/setup_kills.py, when that script has run
    items = [L(f"/Game/KochSimulator/Combat/Items/{n}") for n in ("BP_KochKnife", "BP_KochPepperSpray")]
    items = [i.generated_class() for i in items if i]
    if items:
        c.get_editor_property("inventory_component").set_editor_property("starting_loadout", items)
    del c, case
    apply_defaults(player)

    # read back: some 5.8 setters fail silently
    c = cdo(player)
    case = c.get_editor_property("guitar_case")
    got = (c.get_editor_property("starter_weapon_class"), case.get_editor_property("static_mesh"),
           case.get_editor_property("open_sound"), cdo(rifle).get_editor_property("weapon_data"))
    del c, case
    if not all(got):
        raise RuntimeError(f"setup_player_weapons: read-back failed {[getattr(g, 'get_name', lambda: None)() for g in got]}")
    unreal.log(f"setup_player_weapons: done (reload {reload_s:.2f} s, draw {DRAW_TIME} s, rifle {rifle.get_name()},"
               f" case {case_mesh.get_name()})")


main()
