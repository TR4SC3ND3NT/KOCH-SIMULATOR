# UE 5.8 editor script (R4): the hero's true-first-person body. Idempotent; run after the C++ build with
# UKochTrueFirstPersonComponent. Needs BP_KochPlayer and the player weapon data checked out (LFS locks).
# Creates under /Game/KochSimulator/Characters/Hero:
#   SKM_Hero_Body      copy of a built MetaHuman body (HERO_SOURCE) with the weapon grip socket HandGrip_R copied from
#                      the template mannequin (the weapon code attaches guns to that socket name)
#   SM_Hero_Watch      wristwatch from Art/Hero/SM_Hero_Watch.fbx (Scripts/Blender/make_hero_watch.py)
#   T_Hero_* / MI_Hero_*  dark outfit recolours (interim: MetaHuman hoodie, trousers, shoes; a suit needs a Fab outfit)
#   ABP_KochPlayer_Rifle / _Pistol  copies of the enemy Lyra graphs (ABP_KochEnemy_*), reparented to UKochPlayerAnimInstance,
#                      with the Lyra rifle jump take-off and landing clips
#   DA_Hero            UKochHeroAppearance: body, face, outfit, watch, unarmed anim, camera tuning, montage remaps
# Changes existing assets:
#   BP_KochPlayer      adds the TrueFirstPerson component (UKochTrueFirstPersonComponent -> DA_Hero)
#   Weapons/Data/DA_Weapon_*  third_person_anim_class -> ABP_KochPlayer_Rifle / _Pistol (the body's anim when drawn)
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/setup_hero_true_fp.py"
import os
import struct
import tempfile
import zlib

import unreal

HERO = "/Game/KochSimulator/Characters/Hero"
HERO_SOURCE = "Interceptor"   # built MetaHuman under Developers/Azamat/Enemies/<name>/Built/<name>; swap for the hero's own build
BUILT = f"/Game/Developers/Azamat/Enemies/{HERO_SOURCE}/Built/{HERO_SOURCE}"
MANNY = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
COMMON = "/Game/MetaHumans/Common/Male/Medium/NormalWeight"
FABRIC = "/Game/MetaHumans/Kellan/Shared/Materials"
ENEMY_ANIM = "/Game/KochSimulator/Animation/Enemy"
WEAPON_DATA = "/Game/KochSimulator/Weapons/Data"
PLAYER_BP = "/Game/KochSimulator/Weapons/BP_KochPlayer"
UNARMED_ABP = "/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed"
JUMP_CLIPS = "/Game/Characters/Heroes/Mannequin/Animations/Locomotion/Rifle"
GRIP_SOCKET = "HandGrip_R"
LYRA_FIRE = {
    "DA_Weapon_AK": "/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Fire",
    "DA_Weapon_SMG": "/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Fire",
    "DA_Weapon_LMG": "/Game/Weapons/Rifle/Animations/AM_MM_Rifle_Fire",
    "DA_Weapon_Shotgun": "/Game/Weapons/Shotgun/Animations/AM_MM_Shotgun_Fire",
    "DA_Weapon_Pistol": "/Game/Weapons/Pistol/Animations/AM_MM_Pistol_Fire",
}
# interim outfit colours (sRGB): charcoal jacket and trousers, near-black shoes
CHARCOAL = (34, 37, 45)
SHOE_BLACK = (20, 18, 17)

# no module-level aliases of unreal classes or bound methods: the 5.8.4 editor crashes when Python
# garbage-collects a script namespace holding them
def L(path):
    return unreal.EditorAssetLibrary.load_asset(path)


def exists(path):
    return unreal.EditorAssetLibrary.does_asset_exist(path)


def save(asset):
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def import_file(filename, name):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", HERO)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return L(f"{HERO}/{name}")


def solid_png(rgb):
    path = os.path.join(tempfile.gettempdir(), "koch_hero_%02x%02x%02x.png" % rgb)
    raw = b"".join(b"\x00" + bytes(rgb) * 8 for _ in range(8))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 8, 8, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
    return path


def fabric_mi(name, parent, rgb):
    """Kellan fabric MI with a flat base colour: the fabric normal and roughness stay, the colour becomes ours."""
    texture = import_file(solid_png(rgb), f"T_{name}_D")
    path = f"{HERO}/MI_{name}"
    mi = L(path) if exists(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        f"MI_{name}", HERO, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi.set_editor_property("parent", L(f"{FABRIC}/{parent}"))
    unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "BaseColor", texture)
    save(mi)
    return mi


def hero_body():
    path = f"{HERO}/SKM_Hero_Body"
    if not exists(path):
        unreal.EditorAssetLibrary.duplicate_asset(f"{BUILT}/Body/SKM_MHC_{HERO_SOURCE}_BodyMesh", path)
    body = L(path)
    if not unreal.KochHeroAppearance.copy_mesh_socket(body, L(MANNY), GRIP_SOCKET):
        unreal.log_error(f"setup_hero_true_fp: {MANNY} has no {GRIP_SOCKET} socket to copy")
    save(body)
    return body


def check_compatible(body):
    """The Lyra clips and ABP_Unarmed target the mannequin skeleton; the MetaHuman skeleton must accept them."""
    mh = body.get_editor_property("skeleton")
    manny = L(MANNY).get_editor_property("skeleton")
    compatible = [s.get_path_name() for s in mh.get_editor_property("compatible_skeletons") if s]
    if mh != manny and manny.get_path_name() not in compatible:
        unreal.log_warning(f"setup_hero_true_fp: {mh.get_path_name()} does not list {manny.get_path_name()} as compatible; "
                           "add it (Skeleton editor > Compatible Skeletons) or the unarmed anim will not play")


def player_abp(kind):
    path = f"{HERO}/ABP_KochPlayer_{kind}"
    if not exists(path):
        unreal.EditorAssetLibrary.duplicate_asset(f"{ENEMY_ANIM}/ABP_KochEnemy_{kind}", path)
    abp = L(path)
    # parent_class is not exposed to Python in 5.8.4; reparenting to the same class is a no-op, so always do it
    unreal.BlueprintEditorLibrary.reparent_blueprint(abp, unreal.KochPlayerAnimInstance.static_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    # jump and landing one-shots (the copied graph has no jump states); compile again so instances get the defaults
    cdo = unreal.get_default_object(generated(abp))
    cdo.set_editor_property("jump_start_clip", L(f"{JUMP_CLIPS}/MM_Rifle_Jump_Start"))
    cdo.set_editor_property("land_clip", L(f"{JUMP_CLIPS}/MM_Rifle_Jump_Fall_Land"))
    del cdo   # no Python reference to the old default object across the compile
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    save(abp)
    return abp


def generated(bp):
    return unreal.load_object(None, bp.get_path_name() + "_C")


def weapon_anims(rifle_abp, pistol_abp):
    """Drawn weapons put their third-person anim class on the body: point the player's weapons at the hero graphs."""
    remaps = []
    for name, lyra_fire in LYRA_FIRE.items():
        path = f"{WEAPON_DATA}/{name}"
        if not exists(path):
            continue
        data = L(path)
        data.set_editor_property("third_person_anim_class", generated(pistol_abp if name == "DA_Weapon_Pistol" else rifle_abp))
        save(data)
        fire = data.get_editor_property("fire_montage")
        if fire:
            # the arms' shot montage is a first-person clip: the body plays Lyra's additive kick at its own speed
            r = unreal.KochMontageRemap()
            r.set_editor_property("source", fire)
            r.set_editor_property("target", L(lyra_fire))
            r.set_editor_property("match_length", False)
            remaps.append(r)
    return remaps


def hero_data(body, watch, outfit_mis, remaps):
    path = f"{HERO}/DA_Hero"
    if exists(path):
        da = L(path)
    else:
        f = unreal.DataAssetFactory()
        f.set_editor_property("data_asset_class", unreal.KochHeroAppearance)
        da = unreal.AssetToolsHelpers.get_asset_tools().create_asset("DA_Hero", HERO, unreal.KochHeroAppearance, f)
    da.set_editor_property("body_mesh", body)
    da.set_editor_property("face_mesh", L(f"{BUILT}/Face/SKM_MHC_{HERO_SOURCE}_FaceMesh"))
    parts = []
    for mesh, mi in ((f"{COMMON}/Tops/Hoodie/Meshes/m_med_nrw_top_hoodie_nrm_High", outfit_mis[0]),
                     (f"{COMMON}/Bottoms/Cargopants/m_med_nrw_btm_cargopants_High", outfit_mis[1]),
                     (f"{COMMON}/Shoes/RunningShoes/m_med_nrw_shs_runningshoes_High", outfit_mis[2])):
        part = unreal.KochHeroPart()
        part.set_editor_property("mesh", L(mesh))
        part.set_editor_property("materials", [mi])
        parts.append(part)
    da.set_editor_property("outfit", parts)
    da.set_editor_property("unarmed_anim_class", unreal.load_object(None, UNARMED_ABP + ".ABP_Unarmed_C"))
    da.set_editor_property("montage_remaps", remaps)
    da.set_editor_property("watch_mesh", watch)
    da.set_editor_property("watch_socket", "hand_l")
    # just above the left wrist (hand_l X runs to the fingers); turn it in the asset if the dial faces the wrong way
    da.set_editor_property("watch_transform", unreal.Transform(unreal.Vector(-4.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0), unreal.Vector(1, 1, 1)))
    save(da)
    return da


def add_component(hero):
    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    sdf = unreal.SubobjectDataBlueprintFunctionLibrary
    bp = L(PLAYER_BP)
    handles = sds.k2_gather_subobject_data_for_blueprint(bp)
    for h in handles:
        if isinstance(sdf.get_associated_object(sdf.get_data(h)), unreal.KochTrueFirstPersonComponent):
            break
    else:
        h, reason = sds.add_new_subobject(unreal.AddNewSubobjectParams(parent_handle=handles[0], new_class=unreal.KochTrueFirstPersonComponent,
                                                                       blueprint_context=bp))
        sds.rename_subobject(h, unreal.Text("TrueFirstPerson"))
    sdf.get_associated_object(sdf.get_data(h)).set_editor_property("appearance", hero)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)


def main():
    repo = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    fbx = os.path.join(repo, "Art", "Hero", "SM_Hero_Watch.fbx")
    watch = import_file(fbx, "SM_Hero_Watch") if os.path.isfile(fbx) else None
    if not watch:
        unreal.log_warning("setup_hero_true_fp: no watch (run Scripts/Blender/make_hero_watch.py first)")

    body = hero_body()
    check_compatible(body)
    outfit = [fabric_mi("Hero_Jacket", "MI_Fabric_Torso_Simplified", CHARCOAL),
              fabric_mi("Hero_Trousers", "MI_Fabric_Legs_Simplified", CHARCOAL),
              fabric_mi("Hero_Shoes", "MI_Fabric_Feet_Simplified", SHOE_BLACK)]
    remaps = weapon_anims(player_abp("Rifle"), player_abp("Pistol"))
    hero = hero_data(body, watch, outfit, remaps)
    add_component(hero)
    unreal.log(f"setup_hero_true_fp: DA_Hero from {HERO_SOURCE}, {len(remaps)} fire remaps; BP_KochPlayer has TrueFirstPerson")


main()
