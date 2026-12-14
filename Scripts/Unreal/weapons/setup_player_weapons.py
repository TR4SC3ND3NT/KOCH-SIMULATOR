# UE 5.8 editor script (R3 weapons): the player's data-driven guns, their layered audio, the guitar case, weapon pickups
# and throwables. Logic is C++ (Source/KochSimulator/Weapons, AShooterWeapon, AShooterCharacter); this only creates data
# and thin BPs. Creates under /Game/KochSimulator/Weapons:
#   Audio/  A_<Gun>_Close/TailIn/TailOut_01..04 (Gun = AK, Pistol, SMG, Shotgun, LMG), A_Case_Unzip/Zip, A_Frag_Blast,
#           A_Flash_Bang, A_Ear_Ringing, A_Grenade_Bounce_01..03, A_Grenade_Throw (imported); ATT_GunMech,
#           ATT_GunHandling, ATT_Explosion, SCON_KochGunClose/Tail; SC_<Gun>_Close / Mech / TailOut / TailIn / DryFire /
#           Selector / Draw / Holster / Reload / AmmoPickup (+ SC_Shotgun_ShellIn), SC_Case_Unzip / Zip, SC_Frag_Blast,
#           SC_Flash_Bang, SC_Ear_Ringing, SC_Grenade_Bounce, SC_Grenade_Throw
#   GuitarCase/  SM_KochGuitarCase (Nanite, no collision), M_KochCaseFabric + MI_GuitarCase_Nylon / Webbing / Metal
#   FX/  T_MuzzleFlash_01..04, T_MuzzleSmoke, M_KochMuzzleFlash + MI_MuzzleFlash_01..04, M_KochMuzzleSmoke, M_KochTracer
#   Shells/  SM_KochCasing_762x39 (simple collision), MI_Brass; Audio/ SC_<Gun>_Punch, SC_Shell_Tink, SC_Hit_Confirm(_Head),
#            SC_Kill_Confirm; the AK-47 model (R2's, by lokeig, CC-BY-NC-4.0) on BP_Rifle_AK_Player in both views
#   Throwables/  SM_KochFrag, SM_KochFlashbang (Nanite, simple collision), MI_Grenade_Olive / Steel / Flashbang,
#                BP_KochFrag, BP_KochFlashbang (children of AKochThrowable)
#   AM_Rifle_Equip, AM_Pistol_Equip, AM_Pistol_Reload, AM_Pistol_Fire, AM_LMG_Reload (first-person "Arms" slot)
#   Data/DA_Weapon_AK / Pistol / SMG / Shotgun / LMG (UKochWeaponData)
#   BP_Rifle_AK_Player, BP_Pistol_Koch_Player, BP_SMG_Koch_Player, BP_Shotgun_Koch_Player, BP_LMG_Koch_Player
#   (children of the enemy guns with the player data)
# Changes BP_KochPlayer (LFS-lockable: lock it first, or it is changed in memory only and the script says so):
#   StarterWeaponClass = BP_Rifle_AK_Player; Guitar Case mesh and zipper sounds; Inventory: knife + spray loadout,
#   PickupVersions (enemy gun -> player gun), frag / flashbang classes and throw sound.
# Inputs outside the repo (C:/Dev/KOCH-ASSETS/weapons, override with env KOCH_ASSETS):
#   audio/*.wav from Scripts/Unreal/weapons/make_gun_audio.py (CC0 firearm library + synthesized throwable sounds)
#   SM_KochGuitarCase.fbx from Scripts/Blender/build_guitar_case.py, SM_KochFrag/Flashbang.fbx from build_grenades.py,
#   SM_KochCasing_762x39.fbx from build_casing.py, fx/*.png from Scripts/Unreal/weapons/make_gun_fx_textures.py
# Lyra sounds reused (Epic content, UE-only licence): /Game/Audio/Sounds/Weapons/{Rifle,Pistol,Shotgun} (mechanics).
# Idempotent: existing assets are kept and their tuning re-applied. Run after setup_combat.py (it tunes BP_Rifle_AK).
# Editor Python gotchas (5.8.4): no module-level aliases of unreal classes or bound methods (GC crash); compile a
# Blueprint after changing its class defaults; load_asset returns None while PIE runs (stop PIE first).
# Dry run (checks inputs, changes nothing): set KOCH_DRY_RUN=1 in the environment of the editor (or in the Python console:
# import os; os.environ["KOCH_DRY_RUN"] = "1") before running. A real run also stops before changing anything if an input is missing.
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
    if att:   # none: 2D (ear ringing)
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


def lyra(name, folder="Rifle"):
    path = f"/Game/Audio/Sounds/Weapons/{folder}/{name}"
    w = L(path)
    if w is None:
        raise RuntimeError(f"{path} missing (Lyra audio)")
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


def fbx_options(asset_name="SM_KochGuitarCase"):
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
    _set(p, "asset_name", asset_name)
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


def case_instance(name, parent, rgb, rough, metal, folder=CASE):
    mi = create(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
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


# ---------------------------------------------------------------- Phase B: the other player guns

THROW = f"{ROOT}/Throwables"
MANNY = "/Game/Characters/Mannequins/Anims"


def arms_montage(name, source, play_seconds=None):
    """Montage of a mannequin clip on the first-person "Arms" slot; play_seconds rescales it to fit a draw / reload."""
    path = f"{ROOT}/{name}"
    src = L(f"{MANNY}/{source}")
    if src is None:
        raise RuntimeError(f"{MANNY}/{source} missing")
    if exists(path):
        m = L(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", src)
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, unreal.AnimMontage, f)
    tracks = m.get_editor_property("slot_anim_tracks")
    for t in tracks:
        t.set_editor_property("slot_name", "Arms")
    m.set_editor_property("slot_anim_tracks", tracks)
    if play_seconds:
        m.set_editor_property("rate_scale", src.get_play_length() / play_seconds)
    save(m)
    return m


def recoil_spec(pitch, yaw, recovery, delay, speed, shake, per_shot, max_heat, cool):
    r = unreal.KochRecoilSpec()
    for k, v in (("pitch_kick", pitch), ("yaw_kick", yaw), ("recovery_fraction", recovery), ("recovery_delay", delay),
                 ("recovery_speed", speed), ("shake_scale", shake), ("spread_per_shot", per_shot),
                 ("max_spread_heat", max_heat), ("spread_cool_rate", cool)):
        r.set_editor_property(k, v)
    return r


def bullet_spec(speed, damage, penetration, impulse, max_range=80000.0):
    b = unreal.KochBulletSpec()
    for k, v in (("muzzle_speed", speed), ("damage", damage), ("gravity_scale", 1.0), ("penetration_power", penetration),
                 ("physics_impulse", impulse), ("max_range", max_range)):
        b.set_editor_property(k, v)
    effects = L("/Game/KochSimulator/Combat/DA_KochImpactEffects")
    if effects:
        b.set_editor_property("impact_effects", effects)
    return b


def handling(offset=(0, 0, 0), jolt=(0, 0, 0), frequency=4.0):
    h = unreal.KochHandlingMotion()
    h.set_editor_property("reload_offset", unreal.Vector(*offset))
    h.set_editor_property("round_jolt", unreal.Vector(*jolt))
    h.set_editor_property("frequency", frequency)
    return h


def gun_sounds(gun, mech, mech_volume, reload_steps, pitch=(0.97, 1.03)):
    """Close / tails from make_gun_audio.py, mechanics and handling from Lyra."""
    src = os.path.join(ASSETS, "audio")
    imp = lambda f: import_file(os.path.join(src, f + ".wav"), AUDIO, "A_" + f)
    att_shot = "/Game/KochSimulator/Combat/Audio/ATT_Gunshot"
    if not exists(att_shot):
        att_shot = attenuation("ATT_GunShot", 800.0, 40000.0)
    att_mech = attenuation("ATT_GunMech", 150.0, 2500.0)
    att_hand = attenuation("ATT_GunHandling", 100.0, 1500.0)
    con_close = concurrency("SCON_KochGunClose", 10)
    con_tail = concurrency("SCON_KochGunTail", 6)
    rifle_mech = [lyra(f"Weapons_Rifle_Mech_{i:02d}") for i in range(1, 8)]

    s = unreal.KochGunSounds()
    s.set_editor_property("close", random_cue(f"SC_{gun}_Close", [imp(f"{gun}_Close_{i:02d}") for i in range(1, 5)],
                                              att_shot, 1.0, pitch, con_close))
    s.set_editor_property("tail_outdoor", random_cue(f"SC_{gun}_TailOut", [imp(f"{gun}_TailOut_{i:02d}") for i in range(1, 5)],
                                                     att_shot, 0.65, (0.96, 1.04), con_tail))
    s.set_editor_property("tail_indoor", random_cue(f"SC_{gun}_TailIn", [imp(f"{gun}_TailIn_{i:02d}") for i in range(1, 5)],
                                                    att_shot, 0.5, (0.96, 1.04), con_tail))
    s.set_editor_property("mechanical", mech(att_mech, con_close) if callable(mech) else
                          random_cue(f"SC_{gun}_Mech", mech, att_mech, mech_volume, (0.95, 1.05), con_close))
    s.set_editor_property("dry_fire", random_cue("SC_AK_DryFire", [lyra("Weapons_Rifle_DryFire_01")], att_hand, 0.8))
    s.set_editor_property("selector", random_cue("SC_AK_Selector", [lyra("Weapons_Rifle_DryFire_01")], att_hand, 0.45, (1.25, 1.32)))
    s.set_editor_property("draw", random_cue("SC_AK_Draw", [rifle_mech[1], rifle_mech[4]], att_hand, 0.45, (0.9, 0.95)))
    s.set_editor_property("holster", random_cue("SC_AK_Holster", [rifle_mech[2], rifle_mech[5]], att_hand, 0.35, (0.85, 0.9)))
    if reload_steps:
        s.set_editor_property("reload", sequence_cue(f"SC_{gun}_Reload", reload_steps, att_hand, 0.9))
    s.set_editor_property("ammo_pickup", random_cue("SC_AmmoPickup", [lyra("Weapons_Rifle_ClipIn_01")], att_hand, 0.6, (1.05, 1.12)))
    return s


def new_data(name):
    path = f"{DATA}/{name}"
    if exists(path):
        return L(path)
    f = unreal.DataAssetFactory()
    f.set_editor_property("data_asset_class", unreal.KochWeaponData)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, DATA, unreal.KochWeaponData, f)


def fill_data(da, values):
    for k, v in values:
        da.set_editor_property(k, v)
    save(da)
    return da


def player_gun(enemy_name, da, sight_offset=None):
    """BP_<enemy>_Player: the enemy gun's meshes and anim classes, driven by the player data."""
    enemy = L(f"{ROOT}/{enemy_name}")
    if enemy is None:
        raise RuntimeError(f"{ROOT}/{enemy_name} missing (enemy guns, R2)")
    bp = child_bp(ROOT, f"{enemy_name}_Player", enemy.generated_class())
    c = cdo(bp)
    c.set_editor_property("weapon_data", da)
    if sight_offset:
        c.set_editor_property("sight_offset", unreal.Vector(*sight_offset))
    del c
    apply_defaults(bp)
    return enemy, bp


def build_other_guns():
    """Pistol, SMG, pump shotgun and LMG for the player. Returns {enemy gun class: player gun class}."""
    zones = {unreal.KochHitZone.HEAD: 1.0, unreal.KochHitZone.TORSO: 1.0, unreal.KochHitZone.ARM: 1.0, unreal.KochHitZone.LEG: 1.0}
    rifle_reload = L(f"{ROOT}/AM_Rifle_Reload")
    rifle_reload_s = rifle_reload.get_play_length() if rifle_reload else 2.4
    rifle_equip = L(f"{ROOT}/AM_Rifle_Equip")
    versions = {}

    # pistol, 9 mm: ~360 m/s, two-thirds of the rifle's energy budget per hit, light recoil that settles fast
    pistol_reload = arms_montage("AM_Pistol_Reload", "Pistol/MM_Pistol_Reload")
    pistol_s = pistol_reload.get_play_length()
    pistol = fill_data(new_data("DA_Weapon_Pistol"), (
        ("display_name", unreal.Text("Pistol")), ("slot", unreal.KochItemSlot.SIDEARM),
        ("fire_modes", [unreal.KochFireMode.SEMI]), ("rounds_per_minute", 420.0), ("magazine_size", 15),
        ("reload_time", pistol_s), ("draw_time", 0.35), ("holster_time", 0.3),
        ("starting_reserve", 45), ("max_reserve", 120),
        ("bullet", bullet_spec(36000.0, 32.0, 0.4, 1500.0)), ("zone_damage_scale", zones),
        ("recoil", recoil_spec(0.9, 0.25, 0.8, 0.08, 12.0, 0.6, 0.35, 2.0, 7.0)),
        ("hip_spread", 1.3), ("view_kick", 0.8), ("camera_punch", 0.7),
        ("sounds", gun_sounds("Pistol", [lyra("Weapons_Pistol_Mech_01", "Pistol"), lyra("Weapons_Pistol_Slide_01", "Pistol")], 0.5, [
            (lyra("Weapons_Pistol_ClipOut_01", "Pistol"), 0.2 * pistol_s),
            (lyra("Weapons_Pistol_ClipIn_01", "Pistol"), 0.55 * pistol_s),
            (lyra("Weapons_Pistol_Slide_01", "Pistol"), 0.8 * pistol_s)])),
        ("fire_montage", arms_montage("AM_Pistol_Fire", "Pistol/MM_Pistol_Fire")),
        ("reload_montage", pistol_reload), ("draw_montage", arms_montage("AM_Pistol_Equip", "Pistol/MM_Pistol_Equip", 0.35)),
        ("shot_loudness", 0.9), ("shot_noise_range", 4000.0)))
    enemy, bp = player_gun("BP_Pistol_Koch", pistol, (-16.0, 0.0, 3.2))   # sight: tune by eye (pistol mesh)
    versions[enemy.generated_class()] = bp.generated_class()

    # SMG, 9 mm: fast and controllable, weak per hit
    smg = fill_data(new_data("DA_Weapon_SMG"), (
        ("display_name", unreal.Text("SMG")), ("slot", unreal.KochItemSlot.SMG),
        ("fire_modes", [unreal.KochFireMode.AUTO, unreal.KochFireMode.SEMI]), ("rounds_per_minute", 750.0),
        ("magazine_size", 32), ("reload_time", rifle_reload_s), ("draw_time", 0.45), ("holster_time", 0.35),
        ("starting_reserve", 96), ("max_reserve", 224),
        ("bullet", bullet_spec(40000.0, 26.0, 0.45, 1500.0)), ("zone_damage_scale", zones),
        ("recoil", recoil_spec(0.35, 0.25, 0.7, 0.1, 10.0, 0.7, 0.22, 3.0, 6.0)),
        ("hip_spread", 1.6), ("view_kick", 0.9), ("camera_punch", 0.7),
        ("sounds", gun_sounds("SMG", [lyra(f"Weapons_Rifle_Mech_{i:02d}") for i in range(1, 8)], 0.45, [
            (lyra("Weapons_Rifle_ClipOut_01"), 0.18 * rifle_reload_s), (lyra("Weapons_Rifle_ClipIn_01"), 0.55 * rifle_reload_s),
            (lyra("Weapons_Rifle_Bolt_01"), 0.78 * rifle_reload_s)], (1.02, 1.08))),
        ("reload_montage", rifle_reload), ("draw_montage", rifle_equip),
        ("shot_loudness", 0.9), ("shot_noise_range", 4500.0)))
    enemy, bp = player_gun("BP_SMG_Koch", smg)
    versions[enemy.generated_class()] = bp.generated_class()

    # pump shotgun, 12-gauge 00 buck: 9 pellets in a ~2.4 degree cone, one shell at a time, firing stops the loading
    def pump(att, conc):
        return sequence_cue("SC_Shotgun_Pump", [(lyra("Weapons_Shotgun_Mech_01", "Shotgun"), 0.28),
                                                (lyra("Weapons_Shotgun_Mech_02", "Shotgun"), 0.42)], att, 0.8)
    shotgun_sounds = gun_sounds("Shotgun", pump, 0.8, None)
    shotgun_sounds.set_editor_property("reload_round", random_cue(
        "SC_Shotgun_ShellIn", [lyra("Weapons_Shotgun_ClipIn_01", "Shotgun")], attenuation("ATT_GunHandling", 100.0, 1500.0), 0.8, (0.95, 1.05)))
    shotgun = fill_data(new_data("DA_Weapon_Shotgun"), (
        ("display_name", unreal.Text("Shotgun")), ("slot", unreal.KochItemSlot.SHOTGUN),
        ("fire_modes", [unreal.KochFireMode.SEMI]), ("rounds_per_minute", 70.0), ("magazine_size", 6),
        ("reload_one_by_one", True), ("reload_start_time", 0.35), ("reload_time", 0.55),
        ("draw_time", 0.6), ("holster_time", 0.45), ("starting_reserve", 18), ("max_reserve", 42),
        ("pellets", 9), ("pellet_spread", 2.4),
        ("bullet", bullet_spec(40000.0, 16.0, 0.25, 900.0, 6000.0)), ("zone_damage_scale", zones),
        ("recoil", recoil_spec(2.4, 0.6, 0.6, 0.1, 6.0, 1.8, 0.0, 0.0, 10.0)),
        ("hip_spread", 0.8), ("view_kick", 2.5), ("camera_punch", 2.0),
        ("handling", handling((2.0, -3.0, -3.5), (0.0, 0.0, 1.2), 5.0)),
        ("sounds", shotgun_sounds), ("draw_montage", rifle_equip),
        ("shot_loudness", 1.2), ("shot_noise_range", 5500.0)))
    enemy, bp = player_gun("BP_Shotgun_Koch", shotgun, (-45.0, 0.0, 4.0))   # sight: tune by eye (shotgun mesh)
    versions[enemy.generated_class()] = bp.generated_class()

    # LMG, full-power rifle round from a belt: heavy, slow to bring up and to reload, climbs if not held down
    lmg_s = 5.2
    lmg = fill_data(new_data("DA_Weapon_LMG"), (
        ("display_name", unreal.Text("LMG")), ("slot", unreal.KochItemSlot.HEAVY),
        ("fire_modes", [unreal.KochFireMode.AUTO]), ("rounds_per_minute", 650.0), ("magazine_size", 100),
        ("reload_time", lmg_s), ("draw_time", 1.0), ("holster_time", 0.8),
        ("starting_reserve", 100), ("max_reserve", 300),
        ("bullet", bullet_spec(83000.0, 58.0, 1.2, 3000.0)), ("zone_damage_scale", zones),
        ("recoil", recoil_spec(0.5, 0.35, 0.55, 0.12, 7.0, 1.2, 0.18, 3.5, 3.0)),
        ("hip_spread", 2.2), ("view_kick", 1.6), ("camera_punch", 1.3),
        ("handling", handling((0.0, -2.0, -4.0), (0.0, 0.0, 0.0), 3.0)),
        ("sounds", gun_sounds("LMG", [lyra(f"Weapons_Rifle_Mech_{i:02d}") for i in range(1, 8)], 0.6, [
            (lyra("Weapons_Rifle_ClipOut_01"), 0.15 * lmg_s), (lyra("Weapons_Shotgun_HandHit_01", "Shotgun"), 0.4 * lmg_s),
            (lyra("Weapons_Rifle_ClipIn_01"), 0.62 * lmg_s), (lyra("Weapons_Rifle_Bolt_01"), 0.86 * lmg_s)], (0.9, 0.95))),
        ("reload_montage", arms_montage("AM_LMG_Reload", "Rifle/MM_Rifle_Reload", lmg_s)), ("draw_montage", rifle_equip),
        ("shot_loudness", 1.3), ("shot_noise_range", 6500.0)))
    enemy, bp = player_gun("BP_LMG_Koch", lmg)
    versions[enemy.generated_class()] = bp.generated_class()
    return versions


def build_throwables():
    """Frag and flashbang Blueprints with their meshes, materials and sounds. Returns (frag, flashbang, throw sound)."""
    src = os.path.join(ASSETS, "audio")
    imp = lambda f: import_file(os.path.join(src, f + ".wav"), AUDIO, "A_" + f)
    att_blast = attenuation("ATT_Explosion", 1500.0, 60000.0)
    att_hand = attenuation("ATT_GunHandling", 100.0, 1500.0)
    bounce = random_cue("SC_Grenade_Bounce", [imp(f"Grenade_Bounce_{i:02d}") for i in range(1, 4)], att_hand, 0.8, (0.9, 1.1))
    ringing = random_cue("SC_Ear_Ringing", [imp("Ear_Ringing")], None, 0.35, (0.98, 1.02))
    throw = random_cue("SC_Grenade_Throw", [imp("Grenade_Throw")], att_hand, 0.8, (0.95, 1.05))

    master = fabric_master()
    mats = {"Body": case_instance("MI_Grenade_Olive", master, (0.07, 0.08, 0.045), 0.6, 0.0, THROW),
            "FlashBody": case_instance("MI_Grenade_Flashbang", master, (0.06, 0.065, 0.07), 0.45, 0.6, THROW),
            "Metal": case_instance("MI_Grenade_Steel", master, (0.42, 0.42, 0.40), 0.4, 1.0, THROW)}

    def mesh(name, shape):
        sm = import_file(os.path.join(ASSETS, f"{name}.fbx"), THROW, name, fbx_options(name))
        sm.modify()
        for slot, mi in mats.items():
            index = sm.get_material_index(slot)
            if index >= 0:
                sm.set_material(index, mi)
        sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        if sms.get_simple_collision_count(sm) == 0:   # it simulates physics: needs a simple body
            sms.add_simple_collisions(sm, shape)
        ns = sm.get_editor_property("nanite_settings")
        ns.set_editor_property("enabled", True)
        sms.set_nanite_settings(sm, ns, True)
        save(sm)
        return sm

    result = []
    for name, kind, sm_name, shape, sound, fuse in (
            ("BP_KochFrag", unreal.KochThrowableKind.FRAG, "SM_KochFrag", unreal.ScriptCollisionShapeType.SPHERE, "Frag_Blast", 3.5),
            ("BP_KochFlashbang", unreal.KochThrowableKind.FLASHBANG, "SM_KochFlashbang", unreal.ScriptCollisionShapeType.CAPSULE, "Flash_Bang", 1.6)):
        sm = mesh(sm_name, shape)
        bp = child_bp(THROW, name, unreal.KochThrowable.static_class())
        c = cdo(bp)
        c.set_editor_property("kind", kind)
        c.set_editor_property("fuse_time", fuse)
        c.set_editor_property("bounce_sound", bounce)
        c.set_editor_property("detonation_sound", random_cue(f"SC_{sound}", [imp(sound)], att_blast, 1.0, (0.95, 1.05)))
        c.set_editor_property("ringing_sound", ringing)
        body = c.get_editor_property("mesh")
        body.set_editor_property("static_mesh", sm)
        body.set_editor_property("relative_scale3d", unreal.Vector(1.0, 1.0, 1.0))   # the C++ default scales the engine sphere
        del c, body
        apply_defaults(bp)
        result.append(bp)
    return result[0], result[1], throw


# ---------------------------------------------------------------- feel pass: flash, smoke, tracers, brass, confirms, AK-47

FX = f"{ROOT}/FX"
SHELLS = f"{ROOT}/Shells"
DONK = "/Game/Developers/Azamat/Donk"
# AK-47 model: "AK-47" by lokeig (Sketchfab), CC-BY-NC-4.0 (non-commercial; credit required), imported by R2 for Donk.


def fx_texture(name):
    tex = import_file(os.path.join(ASSETS, "fx", f"{name}.png"), FX, name)
    tex.set_editor_property("srgb", True)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    save(tex)
    return tex


def link(src, out, dst, pin):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(src, out, dst, pin):
        raise RuntimeError(f"material link failed: {src.get_name()}.{out} -> {dst.get_name()}.{pin}")


def unlit_material(name, blend):
    m = create(name, FX, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", blend)
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)
    return m


def flash_material(texture):
    """Additive unlit sprite: texture x HDR colour x brightness. Lights nothing, casts nothing."""
    path = f"{FX}/M_KochMuzzleFlash"
    if exists(path):
        m = L(path)
    else:
        m = unlit_material("M_KochMuzzleFlash", unreal.BlendMode.BLEND_ADDITIVE)
        tex = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -700, 0, parameter_name="Flash", texture=texture)
        tint = expr(m, unreal.MaterialExpressionVectorParameter, -700, 250, parameter_name="Tint",
                    default_value=unreal.LinearColor(1.0, 0.85, 0.6, 1.0))
        bright = expr(m, unreal.MaterialExpressionScalarParameter, -700, 400, parameter_name="Brightness", default_value=40.0)
        mul = expr(m, unreal.MaterialExpressionMultiply, -400, 100)
        link(tex, "RGB", mul, "A")
        link(tint, "", mul, "B")
        mul2 = expr(m, unreal.MaterialExpressionMultiply, -200, 150)
        link(mul, "", mul2, "A")
        link(bright, "", mul2, "B")
        unreal.MaterialEditingLibrary.connect_material_property(mul2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        unreal.MaterialEditingLibrary.recompile_material(m)
        save(m)
    return m


def flash_instances():
    master = flash_material(fx_texture("T_MuzzleFlash_01"))
    result = []
    for i in range(1, 5):
        mi = create(f"MI_MuzzleFlash_{i:02d}", FX, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        unreal.MaterialEditingLibrary.set_material_instance_parent(mi, master)
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "Flash", fx_texture(f"T_MuzzleFlash_{i:02d}"))
        unreal.MaterialEditingLibrary.update_material_instance(mi)
        save(mi)
        result.append(mi)
    return result


def smoke_material():
    """Translucent unlit puff that fades out over 1.4 s from the StartTime parameter (material Time): no tick needed."""
    path = f"{FX}/M_KochMuzzleSmoke"
    if exists(path):
        return L(path)
    m = unlit_material("M_KochMuzzleSmoke", unreal.BlendMode.BLEND_TRANSLUCENT)
    tex = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -900, 0, parameter_name="Smoke", texture=fx_texture("T_MuzzleSmoke"))
    time = expr(m, unreal.MaterialExpressionTime, -900, 300)
    start = expr(m, unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name="StartTime", default_value=0.0)
    age = expr(m, unreal.MaterialExpressionSubtract, -700, 300)
    link(time, "", age, "A")
    link(start, "", age, "B")
    life = expr(m, unreal.MaterialExpressionDivide, -550, 300)
    link(age, "", life, "A")
    life.set_editor_property("const_b", 1.4)
    sat = expr(m, unreal.MaterialExpressionSaturate, -420, 300)
    link(life, "", sat, "")
    fade = expr(m, unreal.MaterialExpressionOneMinus, -300, 300)
    link(sat, "", fade, "")
    alpha = expr(m, unreal.MaterialExpressionMultiply, -150, 200)
    link(tex, "A", alpha, "A")
    link(fade, "", alpha, "B")
    opacity = expr(m, unreal.MaterialExpressionMultiply, -50, 250)
    link(alpha, "", opacity, "A")
    opacity.set_editor_property("const_b", 0.35)   # a wisp, not a cloud
    unreal.MaterialEditingLibrary.connect_material_property(tex, "RGB", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    unreal.MaterialEditingLibrary.recompile_material(m)
    save(m)
    return m


def tracer_material():
    """Additive unlit HDR streak: bright enough to bloom a little, no lighting, no shadow."""
    path = f"{FX}/M_KochTracer"
    if exists(path):
        return L(path)
    m = unlit_material("M_KochTracer", unreal.BlendMode.BLEND_ADDITIVE)
    color = expr(m, unreal.MaterialExpressionVectorParameter, -500, 0, parameter_name="Color",
                 default_value=unreal.LinearColor(14.0, 6.5, 2.0, 1.0))
    unreal.MaterialEditingLibrary.connect_material_property(color, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    unreal.MaterialEditingLibrary.recompile_material(m)
    save(m)
    return m


def gun_effects(flashes, smoke, tracer, size, tracer_every):
    e = unreal.KochGunEffects()
    e.set_editor_property("muzzle_flashes", flashes)
    e.set_editor_property("muzzle_flash_size", unreal.Vector2D(size[0], size[1]))
    e.set_editor_property("smoke", smoke)
    e.set_editor_property("smoke_after_shots", 3)
    e.set_editor_property("tracer", tracer)
    e.set_editor_property("tracer_every", tracer_every)
    e.set_editor_property("tracer_mesh", L("/Engine/BasicShapes/Cylinder"))
    e.set_editor_property("tracer_length", 90.0)
    e.set_editor_property("tracer_width", 0.6)
    return e


def casing_mesh():
    sm = import_file(os.path.join(ASSETS, "SM_KochCasing_762x39.fbx"), SHELLS, "SM_KochCasing_762x39", fbx_options("SM_KochCasing_762x39"))
    brass = case_instance("MI_Brass", fabric_master(), (0.78, 0.55, 0.22), 0.3, 1.0, SHELLS)
    sm.modify()
    index = sm.get_material_index("Brass")
    sm.set_material(max(index, 0), brass)
    sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if sms.get_simple_collision_count(sm) == 0:   # it simulates physics
        sms.add_simple_collisions(sm, unreal.ScriptCollisionShapeType.CAPSULE)
    ns = sm.get_editor_property("nanite_settings")
    ns.set_editor_property("enabled", True)
    sms.set_nanite_settings(sm, ns, True)
    save(sm)
    return sm


def feel_pass(rifle):
    """Effects on every player gun, brass with a tink, the AK-47 model and tuning on the player rifle, hit / kill confirms."""
    src = os.path.join(ASSETS, "audio")
    imp = lambda f: import_file(os.path.join(src, f + ".wav"), AUDIO, "A_" + f)
    att_hand = attenuation("ATT_GunHandling", 100.0, 1500.0)
    tink = random_cue("SC_Shell_Tink", [imp(f"Shell_Tink_{i:02d}") for i in range(1, 4)], att_hand, 0.7, (0.92, 1.08),
                      concurrency("SCON_KochShells", 8))
    confirms = (random_cue("SC_Hit_Confirm", [imp("Hit_Confirm")], None, 0.45, (0.96, 1.04)),
                random_cue("SC_Hit_Confirm_Head", [imp("Hit_Confirm_Head")], None, 0.5, (0.98, 1.02)),
                random_cue("SC_Kill_Confirm", [imp("Kill_Confirm")], None, 0.55, (0.98, 1.02)))

    flashes, smoke, tracer = flash_instances(), smoke_material(), tracer_material()
    casing = casing_mesh()

    # low-end punch under the close layer: Lyra's close "Punch" takes, pitched per calibre
    att_shot = "/Game/KochSimulator/Combat/Audio/ATT_Gunshot"
    if not exists(att_shot):
        att_shot = attenuation("ATT_GunShot", 800.0, 40000.0)
    con_close = concurrency("SCON_KochGunClose", 10)
    rifle_punch = [lyra(f"Weapons_Rifle_Punch-Close_{i:02d}") for i in range(1, 10)]
    pistol_punch = [lyra(f"Weapons_Pistol_Punch-Close_{i:02d}", "Pistol") for i in range(1, 5)]
    punches = {"DA_Weapon_AK": random_cue("SC_AK_Punch", rifle_punch, att_shot, 0.7, (0.94, 1.0), con_close),
               "DA_Weapon_LMG": random_cue("SC_LMG_Punch", rifle_punch, att_shot, 0.8, (0.86, 0.92), con_close),
               "DA_Weapon_Shotgun": random_cue("SC_Shotgun_Punch", rifle_punch, att_shot, 0.85, (0.78, 0.84), con_close),
               "DA_Weapon_Pistol": random_cue("SC_Pistol_Punch", pistol_punch, att_shot, 0.6, (0.97, 1.03), con_close),
               "DA_Weapon_SMG": random_cue("SC_SMG_Punch", pistol_punch, att_shot, 0.55, (1.0, 1.06), con_close)}

    # per gun: flash size (cm), tracer every n-th round (0: none), case scale relative to the 7.62x39 case
    guns = {"DA_Weapon_AK": ("BP_Rifle_AK_Player", (14.0, 24.0), 5, (1.0, 1.0, 1.0)),
            "DA_Weapon_Pistol": ("BP_Pistol_Koch_Player", (8.0, 13.0), 0, (0.87, 0.87, 0.5)),
            "DA_Weapon_SMG": ("BP_SMG_Koch_Player", (10.0, 16.0), 0, (0.87, 0.87, 0.5)),
            "DA_Weapon_LMG": ("BP_LMG_Koch_Player", (18.0, 28.0), 4, (1.05, 1.05, 1.39)),
            "DA_Weapon_Shotgun": ("BP_Shotgun_Koch_Player", (18.0, 30.0), 0, None)}
    for data_name, (bp_name, size, every, shell_scale) in guns.items():
        da = L(f"{DATA}/{data_name}")
        bp = L(f"{ROOT}/{bp_name}")
        if da is None or bp is None:
            unreal.log_warning(f"setup_player_weapons: {data_name} / {bp_name} missing, effects skipped")
            continue
        da.set_editor_property("effects", gun_effects(flashes, smoke, tracer, size, every))
        sounds = da.get_editor_property("sounds")
        sounds.set_editor_property("shell_tink", tink)
        sounds.set_editor_property("punch", punches[data_name])
        da.set_editor_property("sounds", sounds)
        save(da)
        c = cdo(bp)
        if shell_scale:   # the pump shotgun ejects on the pump, not per shot: no case per shot
            c.set_editor_property("shell_mesh", casing)
            c.set_editor_property("shell_scale", unreal.Vector(*shell_scale))
        else:
            c.set_editor_property("shell_mesh", None)
        del c
        apply_defaults(bp)

    # the player's rifle is an AK-47: R2's model (lokeig, CC-BY-NC-4.0) on the template rifle skeleton, both views
    donk = L(f"{DONK}/BP_Rifle_AK_Donk")
    if donk is None:
        raise RuntimeError(f"{DONK}/BP_Rifle_AK_Donk missing (AK-47 model)")
    d = cdo(donk)
    model, model_xf = d.get_editor_property("third_person_model"), d.get_editor_property("third_person_model_transform")
    del d
    c = cdo(rifle)
    c.set_editor_property("third_person_model", model)
    c.set_editor_property("third_person_model_transform", model_xf)
    c.set_editor_property("first_person_model", model)
    c.set_editor_property("first_person_model_transform", model_xf)
    # Offsets in the template rifle's Muzzle socket frame (X along the bore). The AK model sits on that skeleton, so they
    # were measured from the model's vertices (2026-12-14): rear sight notch 31.2 cm back and 5.2 cm below the socket,
    # muzzle tip 3.5 cm ahead and 9.6 cm below it (the template socket floats above the AK's barrel).
    c.set_editor_property("sight_offset", unreal.Vector(-31.2, 0.0, -5.2))
    c.set_editor_property("muzzle_socket_offset", unreal.Vector(3.5, 0.0, -9.6))
    del c
    apply_defaults(rifle)

    # AK-47 feel: 7.62x39 at ~600 rpm from a 30-round magazine; a strong, mostly vertical climb that settles quickly
    ak = L(f"{DATA}/DA_Weapon_AK")
    ak.set_editor_property("rounds_per_minute", 600.0)
    ak.set_editor_property("magazine_size", 30)
    # left hand on the handguard (gun mesh space: +Y to the muzzle, -X the gun's right, Z up), measured from the model:
    # where the left knuckles sit, under the right edge of the handguard; the hand's angle comes from the clip
    grip = ak.get_editor_property("grip")
    grip.set_editor_property("left_hand", unreal.Transform(location=unreal.Vector(-1.5, 30.0, -2.2)))
    # right middle knuckle at the front of the pistol grip, on its right side (the template rifle's hold is elsewhere)
    grip.set_editor_property("right_knuckle", unreal.Vector(-2.0, -6.0, -7.0))
    # finger wrap cylinders measured from the model's vertices: handguard (r 2.1) along the bore, pistol grip (r 1.5)
    # raked back about 16 degrees
    grip.set_editor_property("handguard_centre", unreal.Vector(0.0, 30.0, -0.2))
    grip.set_editor_property("handguard_radius", 2.1)
    grip.set_editor_property("pistol_grip_centre", unreal.Vector(0.0, -6.9, -9.3))
    grip.set_editor_property("pistol_grip_axis", unreal.Vector(0.0, -0.28, -0.96))
    grip.set_editor_property("pistol_grip_radius", 1.5)
    # the trigger blade, just ahead of the grip (the right index finger rests on it)
    grip.set_editor_property("trigger_point", unreal.Vector(0.0, -4.3, -5.5))
    ak.set_editor_property("grip", grip)
    ak.set_editor_property("recoil", recoil_spec(0.75, 0.3, 0.6, 0.1, 10.0, 1.15, 0.3, 2.8, 5.0))
    ak.set_editor_property("view_kick", 1.6)
    ak.set_editor_property("camera_punch", 1.25)
    ak.set_editor_property("display_name", unreal.Text("AK-47"))
    # true first person (body rig): Lyra's rifle clips on the body's UpperBody slot
    ak.set_editor_property("body_fire_montage", L("/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Fire"))
    ak.set_editor_property("body_reload_montage", L("/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Reload"))
    kill_icon = L("/Game/KochSimulator/UI/KillFeed/T_KillIcon_AK47")
    if kill_icon:
        ak.set_editor_property("kill_feed_icon", kill_icon)
    save(ak)
    return confirms


def preflight():
    """Dry run (env KOCH_DRY_RUN=1): checks every input file and every existing asset the script reads; changes nothing.
    Returns the list of problems (empty: a real run has everything it needs)."""
    problems = []
    audio = os.path.join(ASSETS, "audio")
    wavs = [f"{g}_{k}_{i:02d}" for g in ("AK", "Pistol", "SMG", "Shotgun", "LMG") for k in ("Close", "TailIn", "TailOut")
            for i in range(1, 5)]
    wavs += ["Case_Unzip", "Case_Zip", "Frag_Blast", "Flash_Bang", "Ear_Ringing", "Grenade_Throw", "Hit_Confirm",
             "Hit_Confirm_Head", "Kill_Confirm"] + [f"Grenade_Bounce_{i:02d}" for i in range(1, 4)] \
        + [f"Shell_Tink_{i:02d}" for i in range(1, 4)]
    files = [os.path.join(audio, w + ".wav") for w in wavs]
    files += [os.path.join(ASSETS, f) for f in ("SM_KochGuitarCase.fbx", "SM_KochFrag.fbx", "SM_KochFlashbang.fbx",
                                                "SM_KochCasing_762x39.fbx")]
    files += [os.path.join(ASSETS, "fx", f"T_MuzzleFlash_{i:02d}.png") for i in range(1, 5)]
    files += [os.path.join(ASSETS, "fx", "T_MuzzleSmoke.png")]
    problems += [f"missing input file {f}" for f in files if not os.path.isfile(f)]

    required = [f"{ROOT}/BP_Rifle_AK", f"{ROOT}/BP_KochPlayer", f"{ROOT}/AM_Rifle_Reload", f"{DONK}/BP_Rifle_AK_Donk",
                f"{MANNY}/Rifle/MM_Rifle_Equip", f"{MANNY}/Rifle/MM_Rifle_Reload", f"{MANNY}/Pistol/MM_Pistol_Reload",
                f"{MANNY}/Pistol/MM_Pistol_Equip", f"{MANNY}/Pistol/MM_Pistol_Fire",
                "/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Fire", "/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Reload",
                "/Game/KochSimulator/Combat/DA_KochImpactEffects", "/Engine/BasicShapes/Cylinder"]
    required += [f"{ROOT}/{n}" for n in ("BP_Pistol_Koch", "BP_SMG_Koch", "BP_Shotgun_Koch", "BP_LMG_Koch")]
    required += [f"/Game/Audio/Sounds/Weapons/Rifle/{n}" for n in
                 [f"Weapons_Rifle_Mech_{i:02d}" for i in range(1, 8)] + [f"Weapons_Rifle_Punch-Close_{i:02d}" for i in range(1, 10)]
                 + ["Weapons_Rifle_DryFire_01", "Weapons_Rifle_ClipOut_01", "Weapons_Rifle_ClipIn_01", "Weapons_Rifle_Bolt_01"]]
    required += [f"/Game/Audio/Sounds/Weapons/Pistol/{n}" for n in
                 ["Weapons_Pistol_Mech_01", "Weapons_Pistol_Slide_01", "Weapons_Pistol_ClipOut_01", "Weapons_Pistol_ClipIn_01"]
                 + [f"Weapons_Pistol_Punch-Close_{i:02d}" for i in range(1, 5)]]
    required += [f"/Game/Audio/Sounds/Weapons/Shotgun/{n}" for n in
                 ["Weapons_Shotgun_Mech_01", "Weapons_Shotgun_Mech_02", "Weapons_Shotgun_ClipIn_01", "Weapons_Shotgun_HandHit_01"]]
    problems += [f"missing asset {p}" for p in required if not exists(p)]

    player = L(f"{ROOT}/BP_KochPlayer")
    filename = unreal.SystemLibrary.get_system_path(player) if player else ""
    if filename and os.path.isfile(filename) and not os.access(filename, os.W_OK):
        problems.append("BP_KochPlayer is read-only: lock it (git lfs lock) or its changes stay in memory only")
    if not hasattr(unreal, "SoundCueService"):
        problems.append("VibeUE SoundCueService not available (plugin not loaded)")
    for p in problems:
        unreal.log_warning(f"setup_player_weapons (dry run): {p}")
    unreal.log(f"setup_player_weapons (dry run): {len(files)} input files, {len(required)} source assets checked,"
               f" {len(problems)} problem(s); nothing was changed")
    return problems


def main():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError("stop PIE first (assets cannot be loaded while it runs)")
    if os.environ.get("KOCH_DRY_RUN") == "1":
        preflight()
        return
    blocking = [p for p in preflight() if not p.startswith("BP_KochPlayer is read-only")]
    if blocking:
        raise RuntimeError(f"setup_player_weapons: {len(blocking)} input(s) missing, nothing changed (see the warnings above)")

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

    # Phase B: the guns enemies drop, as player versions, and the throwables
    versions = build_other_guns()
    versions[ak.generated_class()] = rifle.generated_class()   # guard / Donk rifles (rifle spare ammo is not counted)
    frag, flashbang, throw_sound = build_throwables()
    hit_confirm, head_confirm, kill_confirm = feel_pass(rifle)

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
    inventory = c.get_editor_property("inventory_component")
    if items:
        inventory.set_editor_property("starting_loadout", items)
    inventory.set_editor_property("pickup_versions", versions)
    inventory.set_editor_property("frag_class", frag.generated_class())
    inventory.set_editor_property("flashbang_class", flashbang.generated_class())
    inventory.set_editor_property("throw_sound", throw_sound)
    c.set_editor_property("hit_confirm_sound", hit_confirm)
    c.set_editor_property("headshot_confirm_sound", head_confirm)
    c.set_editor_property("kill_confirm_sound", kill_confirm)
    del c, case, inventory
    apply_defaults(player)

    # read back: some 5.8 setters fail silently
    c = cdo(player)
    case = c.get_editor_property("guitar_case")
    inventory = c.get_editor_property("inventory_component")
    got = (c.get_editor_property("starter_weapon_class"), case.get_editor_property("static_mesh"),
           case.get_editor_property("open_sound"), cdo(rifle).get_editor_property("weapon_data"),
           inventory.get_editor_property("frag_class"), inventory.get_editor_property("flashbang_class"))
    pickups = len(inventory.get_editor_property("pickup_versions"))
    del c, case, inventory
    if not all(got) or pickups != len(versions):
        raise RuntimeError(f"setup_player_weapons: read-back failed {[getattr(g, 'get_name', lambda: None)() for g in got]},"
                           f" {pickups}/{len(versions)} pickup versions")
    unreal.log(f"setup_player_weapons: done (reload {reload_s:.2f} s, draw {DRAW_TIME} s, rifle {rifle.get_name()},"
               f" case {case_mesh.get_name()}, {pickups} pickup versions, throwables {frag.get_name()} / {flashbang.get_name()})")


main()
