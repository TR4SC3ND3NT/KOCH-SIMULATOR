# UE 5.8 editor script (R2 performances, R4 story): builds the in-game cutscenes that UKochCinematicSubsystem plays.
# For each scene it makes, under /Game/KochSimulator/Narrative/Cinematics:
#   LS_<Name>   Level Sequence: spawnable cine cameras (keyed moves, manual focus, shallow depth of field) and the hero as a
#               spawnable AKochCinematicCharacter (DA_Hero look, guitar case on his back) with walk/idle clips and a
#               keyed path; the last shot ends at the player's eyes where the scene's mark stands.
#   CIN_<Name>  UKochCinematicData: trigger event, finished event, mark tag, subtitle lines and caption (TODO_LORE).
# and places one TargetPoint mark per scene in L_GreyboxTest (tag KochCine:<Name> plus KochCine, folder Cinematics,
# not spatially loaded). Heights come from ground traces after loading the World Partition cells around each spot.
# Acting: the clips are the template's unarmed walk/idle until mocap takes exist (Epic's MetaHuman markerless mocap
# plugin, phone video -> MetaHuman skeleton); swap the clip paths in SCENES and run again.
# Idempotent (rebuilds every asset and mark). Save the open level first; not during PIE. Run (Output Log, Cmd = Python):
#   py "<repo>/Scripts/Unreal/story/make_cinematics.py"
import math
import os

import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
FOLDER = "/Game/KochSimulator/Narrative/Cinematics"
FPS = 30
MARK_TAG = "KochCine"
EYE = 160.0                    # cm above the feet: the hero's eye height in first person
CAPSULE_LIFT = 2.0
CLIP_WALK = "/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd"
CLIP_IDLE = "/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle"
WALK_SPEED = 295.0             # cm/s of the walk clip, measured on the planted foot; slower paths slow the clip to match
CASE_MESH = "/Game/KochSimulator/Weapons/GuitarCase/SM_KochGuitarCase"
# guitar case on his back in MetaHuman mesh space (+Y forward): the gameplay case's BackTransform (actor space,
# (-22, 0, 34) above the capsule centre, roll -12) turned into the mesh's frame, feet at 0 (capsule half height 92)
CASE_TRANSFORM = unreal.Transform(location=unreal.Vector(0.0, -22.0, 126.0),
                                  rotation=unreal.Rotator(roll=-12.0, pitch=0.0, yaw=90.0),
                                  scale=unreal.Vector(1.0, 1.0, 1.0))

# Scene spots (UE cm, +X east, +Y south). From setup_opening (street start), setup_boss (arena), setup_prologue_ai (hall).
STREET_START = (15500.0, 13000.0, -90.0)   # x, y, facing yaw of PlayerStart_Prologue (capsule centre z 789)
BOSS_MARK = (16300.0, 2550.0, -90.0)       # arena edge, facing the boss's spawn (16300, 900)
BOSS_SPOT = (16300.0, 900.0)
BOSS_WON_MARK = (16300.0, 1500.0, -90.0)   # out on the open paving: at BOSS_MARK the spruces cover him
GIANT_MARK = (19850.0, -985.0, 178.0)      # fourth-floor corridor of Block C by the east stair, facing the giant's spawn
GIANT_SPOT = (18250.0, -930.0)             # AI_Enc_Giant's boss point (setup_encounters.py)
GIANT_WON_MARK = (20150.0, -1000.0, -2.0)  # by the stairs
GARDEN_EXIT = (9850.0, 2300.0, 180.0)      # just west of the hedge arch: 650 cm further in, the cameras stood inside the hedges
# Ground heights (cm) when the editor trace misses unloaded cells: street 697 (PlayerStart 789 - 92 half height),
# yard and garden 535 (same terrace as A and C; setup_prologue_ai notes yard 535, hall 640).
GROUND = {"Arrival": 697.0, "BossIntro": 535.0, "BossDefeated": 535.0, "Outro": 535.0, "GiantIntro": 1631.0, "GiantDefeated": 1631.0}
BOSS_GROUND = 535.0

# Scenes. Shots: (start s, end s, focal mm, aperture, [(t, cam_from_feet_local), ...], look_at "hero"|"eye"|(x,y,z_off))
# cam positions are LOCAL to the mark: (forward cm, right cm, up cm) in the mark's facing frame.
SCENES = [
    {
        "name": "BossIntro", "trigger": "Boss.Intro", "finished": "Cinematic.BossIntro.Done", "mark": BOSS_MARK,
        "length": 9.0,
        "caption": "",
        "lines": [(2.0, 0.0, "SECURITY CHIEF DORN", "You should have stayed fired. Nobody walks out of my yard.")],
        "walk_from": 0.0, "walk_seconds": 0.0,
        "shots": [
            # low and wide on the chief, a slow push
            (0.0, 3.5, 35.0, 2.8, [(0.0, (900.0, 350.0, 40.0)), (3.5, (1100.0, 250.0, 50.0))], "boss"),
            # close on his visor
            (3.5, 6.0, 85.0, 1.8, [(3.5, (1350.0, 60.0, 180.0)), (6.0, (1380.0, 40.0, 175.0))], "boss_head"),
            # over the hero's shoulder, into his eyes
            (6.0, 9.0, 30.0, 2.8, [(6.0, (-160.0, 70.0, 175.0)), (9.0, (14.0, 38.0, EYE + 2.0))], "eye"),
        ],
    },
    {
        "name": "BossDefeated", "trigger": "Boss.Defeated", "finished": "Cinematic.BossDefeated.Done", "mark": BOSS_WON_MARK,
        "length": 7.0,
        "caption": "",
        "lines": [(1.5, 0.0, "", "That was for the badge you took.")],
        "walk_from": -450.0, "walk_seconds": 2.4,
        "shots": [
            (0.0, 4.0, 35.0, 8.0, [(0.0, (440.0, -170.0, 95.0)), (4.0, (400.0, -155.0, 120.0))], "hero"),
            (4.0, 7.0, 28.0, 2.8, [(4.0, (-200.0, 90.0, 185.0)), (7.0, (14.0, 38.0, EYE + 2.0))], "eye"),
        ],
    },
    {
        # the fourth floor: the real giant stands at the far end (AKochBrute roars 3.6 s in)
        "name": "GiantIntro", "trigger": "Giant.Intro", "finished": "Cinematic.GiantIntro.Done", "mark": GIANT_MARK, "boss": GIANT_SPOT, "boss_height": 250.0,
        "length": 9.0, "top": 1880.0,
        "caption": "",
        "lines": [(6.4, 0.0, "", "That is not a guard.")],
        "walk_from": -300.0, "walk_seconds": 1.5,
        "shots": [
            # low on the floor, down the whole corridor: something stands under the last lamp
            (0.0, 3.2, 35.0, 4.0, [(0.0, (500.0, 60.0, 35.0)), (3.2, (760.0, 40.0, 45.0))], "boss"),
            # under him as he roars
            (3.2, 6.2, 24.0, 4.0, [(3.2, (1230.0, 60.0, 60.0)), (6.2, (1290.0, 40.0, 70.0))], "boss_head"),
            # over the hero's shoulder, into his eyes
            (6.2, 9.0, 28.0, 4.0, [(6.2, (-190.0, 75.0, 178.0)), (9.0, (14.0, 38.0, EYE + 2.0))], "eye"),
        ],
    },
    {
        # the giant is down: the quiet after it. He walks the corridor back to the stairs; play goes on there
        "name": "GiantDefeated", "trigger": "BlockC.Won", "finished": "Cinematic.GiantDefeated.Done", "mark": GIANT_WON_MARK,
        "length": 9.0, "top": 1880.0,
        "caption": "BLOCK C  -  CLEARED",
        "lines": [(4.2, 0.0, "", "Big. Slow. Just like the company.")],
        "walk_from": -1750.0, "walk_seconds": 9.0,
        "shots": [
            # out of the dust towards us
            (0.0, 3.5, 50.0, 2.8, [(0.0, (-800.0, -60.0, 95.0)), (3.5, (-700.0, -50.0, 105.0))], "hero"),
            # his face, walking
            (3.5, 6.5, 50.0, 8.0, [(3.5, (-839.0, 50.0, 150.0)), (6.5, (-256.0, 50.0, 150.0))], "hero_head"),
            # from behind, the stairs ahead of him
            (6.5, 9.0, 28.0, 4.0, [(6.5, (-800.0, 80.0, 90.0)), (9.0, (-640.0, 70.0, 150.0))], "hero"),
        ],
    },
    {
        # the end of the current run: he walks out of the west garden after the hold-out
        "name": "Outro", "trigger": "Prologue.End", "finished": "Cinematic.Outro.Done", "mark": GARDEN_EXIT,
        "length": 12.0,
        "caption": "KOCH HEADQUARTERS  -  WEST GARDEN",
        "lines": [(4.0, 0.0, "", "One department down. The rest of you are next.")],
        "walk_from": -100.0, "walk_seconds": 0.0,
        "walk_out": 2200.0,
        "shots": [
            # low, in front of him as he comes through the hedges
            (0.0, 4.0, 35.0, 2.8, [(0.0, (650.0, -120.0, 60.0)), (4.0, (1080.0, -120.0, 80.0))], "hero"),
            # crane up behind him as he walks away over the open ground (stays in front of the hedge and the trees)
            (4.0, 12.0, 28.0, 4.0, [(4.0, (330.0, 110.0, 170.0)), (12.0, (260.0, 170.0, 520.0))], "hero"),
        ],
    },

]


def log(msg):
    unreal.log("make_cinematics: " + msg)


def warn(msg):
    unreal.log_warning("make_cinematics: " + msg)


# ---------------------------------------------------------------- level helpers (as in setup_prologue_ai.py)

def _box(cx, cy, half_xy, z0=-2000.0, z1=4000.0):
    b = unreal.Box()
    b.set_editor_property("min", unreal.Vector(cx - half_xy, cy - half_xy, z0))
    b.set_editor_property("max", unreal.Vector(cx + half_xy, cy + half_xy, z1))
    b.set_editor_property("is_valid", True)
    return b


def load_area(cx, cy, half_xy=1500.0):
    try:
        res = unreal.WorldPartitionBlueprintLibrary.get_intersecting_actor_descs(_box(cx, cy, half_xy))
    except Exception as e:
        warn("actor descs unavailable (%s)" % e)
        return
    if isinstance(res, tuple):
        res = res[-1]
    guids = [d.get_editor_property("guid") for d in (res or [])]
    if guids:
        unreal.WorldPartitionBlueprintLibrary.load_actors(guids)


def ground_z(world, x, y, fallback, top=2500.0):
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, top), unreal.Vector(x, y, -1000.0),
                                                 unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [],
                                                 unreal.DrawDebugTrace.NONE, True)
    if hit is None or not hit.to_tuple()[0]:
        warn("no ground at (%.0f, %.0f); using z %.0f" % (x, y, fallback))
        return fallback
    return hit.to_tuple()[4].z


def remove_marks():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    # marks outside the loaded cells too: every earlier run left a second set behind
    res = unreal.WorldPartitionBlueprintLibrary.get_actor_descs()
    descs = (res[-1] if isinstance(res, tuple) else res) or []
    guids = [d.get_editor_property("guid") for d in descs if str(d.get_editor_property("label")).startswith("CINE_Mark_")]
    if guids:
        unreal.WorldPartitionBlueprintLibrary.load_actors(guids)
    old = [a for a in eas.get_all_level_actors() if MARK_TAG in [str(t) for t in a.get_editor_property("tags")]]
    for a in old:
        name = a.get_package().get_name()
        eas.destroy_actor(a)
        path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + name[len("/Game/"):] + ".uasset"
        if "/__ExternalActors__/" in name and os.path.exists(path):     # the save leaves the file of a deleted actor behind
            os.chmod(path, 0o644)
            os.remove(path)
    log("removed %d old marks" % len(old))


def place_mark(name, feet, yaw):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    a = eas.spawn_actor_from_class(unreal.TargetPoint, unreal.Vector(*feet), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    a.set_actor_label("CINE_Mark_" + name)
    a.set_folder_path("Cinematics")
    a.set_editor_property("tags", [MARK_TAG, "KochCine:" + name])
    try:
        a.set_editor_property("is_spatially_loaded", False)  # the subsystem looks it up whenever the scene starts
    except Exception as e:
        warn("mark %s: is_spatially_loaded not set (%s)" % (name, e))
    log("mark %s at (%.0f, %.0f, %.0f) yaw %.0f" % (name, feet[0], feet[1], feet[2], yaw))


# ---------------------------------------------------------------- math

def local_to_world(feet, yaw, local):
    f, r, u = local
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    # forward = (c, s), right = (-s, c) in UE's left-handed XY (yaw +90 turns +X to +Y)
    return (feet[0] + f * c - r * s, feet[1] + f * s + r * c, feet[2] + u)


def look(src, dst):
    return unreal.MathLibrary.find_look_at_rotation(unreal.Vector(*src), unreal.Vector(*dst))


def channels_by_name(section):
    chans = section.get_all_channels()
    named = {str(ch.get_editor_property("channel_name")): ch for ch in chans}
    order = ["Location.X", "Location.Y", "Location.Z", "Rotation.X", "Rotation.Y", "Rotation.Z"]
    return [named.get(n, chans[i]) for i, n in enumerate(order)]


def key_transform(section, keys, linear=False):
    """keys: [(frame, (x, y, z), Rotator)]; linear for walking (auto tangents ease in and out: sliding feet)"""
    lx, ly, lz, roll, pitch, yaw = channels_by_name(section)
    for frame, pos, rot in keys:
        f = unreal.FrameNumber(int(frame))
        for ch, value in ((lx, pos[0]), (ly, pos[1]), (lz, pos[2]), (roll, rot.roll), (pitch, rot.pitch), (yaw, rot.yaw)):
            if linear:
                ch.add_key(f, value, interpolation=unreal.MovieSceneKeyInterpolation.LINEAR)
            else:
                ch.add_key(f, value)


# ---------------------------------------------------------------- sequence pieces

def key_lens(binding, aperture, focus_keys, linear):
    """Spawning a cine camera adds lens tracks keyed at 35 mm, f/2.8, focus 1 km, and they win over the component: subjects came
    out blurred. Key the real focus (cm) and aperture there. The 35 mm stays: every shot was placed and checked on screen with it."""
    values = {"ManualFocusDistance": focus_keys, "CurrentAperture": [(focus_keys[0][0], aperture)]}
    done = set()
    for child in binding.get_child_possessables():
        for track in child.get_tracks():
            name = str(track.get_display_name())
            if name not in values:
                continue
            for section in track.get_sections():
                for ch in section.get_all_channels():
                    for key in ch.get_keys():
                        ch.remove_key(key)
                    for frame, value in values[name]:
                        if linear:
                            ch.add_key(unreal.FrameNumber(int(frame)), value, interpolation=unreal.MovieSceneKeyInterpolation.LINEAR)
                        else:
                            ch.add_key(unreal.FrameNumber(int(frame)), value)
                    done.add(name)
    if done and len(done) < len(values):
        warn("lens tracks failed: only %s keyed" % sorted(done))


def add_camera(seq, sub, cut_track, first, last, focal, aperture, keys, focus_keys, linear=False):
    """focus_keys: [(frame, cm)], one per camera key"""
    binding = sub.add_spawnable_from_class(seq, unreal.CineCameraActor)
    template = binding.get_object_template()
    if template:
        cam = template.get_cine_camera_component() or template.get_editor_property("camera_component")
        cam.set_editor_property("current_focal_length", focal)
        cam.set_editor_property("current_aperture", aperture)
        focus = cam.get_editor_property("focus_settings")
        focus.set_editor_property("focus_method", unreal.CameraFocusMethod.MANUAL)
        focus.set_editor_property("manual_focus_distance", max(50.0, focus_keys[0][1]))
        cam.set_editor_property("focus_settings", focus)
    key_lens(binding, aperture, [(f, max(50.0, d)) for f, d in focus_keys], linear)
    track = binding.add_track(unreal.MovieScene3DTransformTrack)
    section = track.add_section()
    section.set_range(first, last)
    key_transform(section, keys, linear)
    cut = cut_track.add_section()
    cut.set_range(first, last)
    cut.set_camera_binding_id(seq.get_binding_id(binding))


def add_hero(seq, sub, scene, feet, yaw, length_frames):
    binding = sub.add_spawnable_from_class(seq, unreal.KochCinematicCharacter)
    template = binding.get_object_template()
    case = unreal.load_asset(CASE_MESH)
    if template:
        if case:
            template.set_editor_property("prop_mesh", case)
            template.set_editor_property("prop_transform", CASE_TRANSFORM)
        idle = unreal.load_asset(CLIP_IDLE)
        if idle:
            template.set_editor_property("idle_animation", idle)
    binding.set_display_name("Hero")

    # path: walk_from cm behind the mark along his facing, reaching the mark at walk_seconds, then stand
    mesh_yaw = yaw - 90.0  # MetaHuman faces the actor's +Y
    walk_s = scene["walk_seconds"]
    start = local_to_world(feet, yaw, (scene["walk_from"], 0.0, 0.0))
    track = binding.add_track(unreal.MovieScene3DTransformTrack)
    section = track.add_section()
    section.set_range(0, length_frames)
    rot = unreal.Rotator(roll=0.0, pitch=0.0, yaw=mesh_yaw)
    walk_out = scene.get("walk_out", 0.0)
    if walk_out > 0.0:
        # he walks away from the mark for the whole scene
        end = local_to_world(feet, yaw, (walk_out, 0.0, 0.0))
        key_transform(section, [(0, feet, rot), (length_frames, end, rot)], linear=True)
    elif walk_s > 0.0:
        key_transform(section, [(0, start, rot), (int(walk_s * FPS), feet, rot), (length_frames, feet, rot)], linear=True)
    else:
        key_transform(section, [(0, feet, rot), (length_frames, feet, rot)])

    anim_track = binding.add_track(unreal.MovieSceneSkeletalAnimationTrack)
    walk = unreal.load_asset(CLIP_WALK)
    idle = unreal.load_asset(CLIP_IDLE)
    walk_end = length_frames if scene.get("walk_out", 0.0) > 0.0 else int(walk_s * FPS)
    for clip, first, last in ((walk, 0, walk_end), (idle, walk_end, length_frames)):
        if clip is None or last <= first:
            continue
        anim = anim_track.add_section()
        anim.set_range(first, last)
        params = anim.get_editor_property("params")
        params.set_editor_property("animation", clip)
        if clip == walk:
            distance = walk_out if walk_out > 0.0 else abs(scene["walk_from"])
            rate = params.get_editor_property("play_rate")
            rate.set_fixed_play_rate(distance * FPS / (last - first) / WALK_SPEED)
            params.set_editor_property("play_rate", rate)
        anim.set_editor_property("params", params)
    return binding


def hero_feet_at(scene, feet, yaw, t):
    walk_out = scene.get("walk_out", 0.0)
    if walk_out > 0.0:
        a = t / scene["length"]
        end = local_to_world(feet, yaw, (walk_out, 0.0, 0.0))
        return tuple(feet[i] + (end[i] - feet[i]) * a for i in range(3))
    walk_s = scene["walk_seconds"]
    if walk_s <= 0.0 or t >= walk_s:
        return feet
    start = local_to_world(feet, yaw, (scene["walk_from"], 0.0, 0.0))
    a = t / walk_s
    return tuple(start[i] + (feet[i] - start[i]) * a for i in range(3))


def fresh_sequence(name):
    """LS_<name>, empty: an existing one is cleared in place (deleting a referenced asset needs a confirmation dialog,
    which an unattended editor cannot show, and the create then fails)."""
    path = "%s/LS_%s" % (FOLDER, name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        seq = unreal.load_asset(path)
        for b in list(seq.get_bindings()):
            b.remove()
        for tr in list(seq.get_tracks()):
            seq.remove_track(tr)
        return seq
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset("LS_" + name, FOLDER, unreal.LevelSequence,
                                                                   unreal.LevelSequenceFactoryNew())


def fresh_data(name):
    path = "%s/CIN_%s" % (FOLDER, name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.load_asset(path)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.KochCinematicData)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset("CIN_" + name, FOLDER, unreal.KochCinematicData, factory)


def clean_sequence(seq):
    """Spawning a MetaHuman (or any actor) into a sequence adds automatic tracks: an empty transform track beside ours
    (absolute transforms blend, so it halves every keyed height) and an empty Control Rig track on body and face (it
    holds the bones in the reference A-pose over the animation clips). Remove every track that has no keys of its own."""
    removed = 0
    for b in seq.get_bindings():
        for tr in list(b.get_tracks()):
            cls = tr.get_class().get_name()
            if "ControlRig" in cls:
                b.remove_track(tr)
                removed += 1
                continue
            if cls == "MovieScene3DTransformTrack":
                keyed = False
                for sec in tr.get_sections():
                    for ch in sec.get_all_channels():
                        try:
                            if len(ch.get_keys()) > 0:
                                keyed = True
                                break
                        except Exception:
                            keyed = True
                    if keyed:
                        break
                if not keyed:
                    b.remove_track(tr)
                    removed += 1
    log("%s: removed %d automatic tracks" % (seq.get_name(), removed))


def build_scene(scene, world):
    name = scene["name"]
    x, y, yaw = scene["mark"]
    load_area(x, y)
    feet = (x, y, ground_z(world, x, y, fallback=GROUND.get(name, 600.0), top=scene.get("top", 2500.0)) + CAPSULE_LIFT)
    place_mark(name, feet, yaw)

    path = "%s/LS_%s" % (FOLDER, name)
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()
    seq = fresh_sequence(name)
    length = int(scene["length"] * FPS)
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(length)
    unreal.LevelSequenceEditorBlueprintLibrary.open_level_sequence(seq)
    sub = unreal.get_editor_subsystem(unreal.LevelSequenceEditorSubsystem)
    cut_track = seq.add_track(unreal.MovieSceneCameraCutTrack)

    add_hero(seq, sub, scene, feet, yaw, length)

    boss_feet = None
    spot, tall = scene.get("boss", BOSS_SPOT if name.startswith("Boss") else None), scene.get("boss_height", 185.0)
    if spot:
        load_area(*spot)
        boss_feet = (spot[0], spot[1], ground_z(world, spot[0], spot[1], fallback=GROUND.get(name, BOSS_GROUND), top=scene.get("top", 2500.0)))

    eye_rot = unreal.Rotator(roll=0.0, pitch=-3.0, yaw=yaw)
    for first_s, last_s, focal, aperture, cam_keys, target in scene["shots"]:
        keys, focus_keys = [], []
        riding = target == "hero_head" and len(cam_keys) == 2       # rides at his pace: eased keys would let him run out of focus
        if riding:
            (t0, p0), (t1, p1) = cam_keys
            cam_keys = [(t0 + (t1 - t0) * i / 8.0, tuple(a + (b - a) * i / 8.0 for a, b in zip(p0, p1))) for i in range(9)]
        focus = 500.0
        for t, local in cam_keys:
            pos = local_to_world(feet, yaw, local)
            hero = hero_feet_at(scene, feet, yaw, t)
            if target == "eye":
                # the last key has the player's own view from beside his head (through it, the lens cuts the face open); earlier keys look where he will look
                ahead = local_to_world(feet, yaw, (2000.0, 0.0, EYE - 100.0))
                rot = eye_rot if t == cam_keys[-1][0] else look(pos, ahead)
                focus = 2000.0
            elif target in ("boss", "boss_head") and boss_feet:
                aim = (boss_feet[0], boss_feet[1], boss_feet[2] + (tall - 15.0 if target == "boss_head" else tall * 0.6))
                rot = look(pos, aim)
                focus = math.dist(pos, aim)
            else:
                aim = (hero[0], hero[1], hero[2] + (160.0 if target == "hero_head" else 120.0))
                rot = look(pos, aim)
                focus = math.dist(pos, aim)
            keys.append((int(t * FPS), pos, rot))
            focus_keys.append((int(t * FPS), focus))
        add_camera(seq, sub, cut_track, int(first_s * FPS), int(last_s * FPS), focal, aperture, keys, focus_keys, riding)

    clean_sequence(seq)
    unreal.EditorAssetLibrary.save_loaded_asset(seq, False)
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()

    # data asset
    data = fresh_data(name)
    data.set_editor_property("sequence", seq)
    data.set_editor_property("trigger_event", scene["trigger"])
    data.set_editor_property("finished_event", scene["finished"])
    data.set_editor_property("player_mark_tag", "KochCine:" + name)
    data.set_editor_property("caption", unreal.Text(scene["caption"]))
    lines = []
    for t, duration, speaker, text in scene["lines"]:
        line = unreal.KochCinematicLine()
        line.set_editor_property("time", t)
        line.set_editor_property("duration", duration)
        line.set_editor_property("speaker", unreal.Text(speaker))
        line.set_editor_property("line", unreal.Text(text))
        lines.append(line)
    data.set_editor_property("lines", lines)
    unreal.EditorAssetLibrary.save_loaded_asset(data, False)
    log("%s: %s (%.0f s, trigger %s)" % (name, path, scene["length"], scene["trigger"]))



# ---------------------------------------------------------------- the opening (bus -> street -> gate -> the guard)

GUARD_BP = "/Game/Developers/Azamat/Enemies/Guard/BP_Enemy_Guard"
GUARD_LOOK = FOLDER + "/DA_GuardLook"
BUS_BP = FOLDER + "/BP_Koch_CityBus"
CLIP_ATTACK_1 = "/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01"   # the spray (stand-in until mocap)
CLIP_ATTACK_2 = "/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_02"   # the stab (stand-in until mocap)
CLIP_HIT = "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Hvy_01"
CLIP_DEATH = "/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01"
STREET_Z, ROAD_Z, GATE_Z = 697.0, 682.0, 690.0
OPENING_MARK = (15625.0, 9250.0, -90.0)        # AI_CP_InsideGate: play starts here, looking north up the alley
GUARD_POST = (16055.0, 10127.0)               # AKochGateEncounter GuardPost (turnstile + local (430, 400))
GUARD_STOP = (15515.0, 9945.0)                # 110 cm west of the hero at the turnstile lane: arm's reach for the spray and the knife
GUARD_CORNER = (15700.0, 10200.0)             # he walks round the booth's south-west corner


def measure_walk_speed(clip, fallback=150.0):
    """cm/s of an in-place walk loop: how fast the planted foot slides back under the body (keyed paths use exactly
    this, so the feet do not skate). Reads ik_foot_l, which the UE5 mannequin clips key in component space."""
    try:
        length = clip.get_play_length()
        n = 60
        pts = []
        for i in range(n + 1):
            t = length * i / n
            xf = unreal.AnimationLibrary.get_bone_pose_for_time(clip, "ik_foot_l", t, False)
            p = xf.translation
            pts.append((t, p.x, p.y, p.z))
        zmin = min(p[3] for p in pts)
        speeds = []
        for a, b in zip(pts, pts[1:]):
            if a[3] < zmin + 3.0 and b[3] < zmin + 3.0:
                dt = b[0] - a[0]
                speeds.append(math.hypot(b[1] - a[1], b[2] - a[2]) / dt)
        speeds.sort()
        if len(speeds) >= 3:
            v = speeds[len(speeds) // 2]
            if 60.0 < v < 400.0:
                log("walk clip %s: %.1f cm/s (planted foot)" % (clip.get_name(), v))
                return v
    except Exception as e:
        warn("walk speed not measured (%s)" % e)
    warn("walk speed: using %.0f cm/s" % fallback)
    return fallback


def make_guard_look(world):
    """DA_GuardLook (UKochHeroAppearance) from the gate guard's own meshes, so his cutscene double is the same man."""
    bp = unreal.load_asset(GUARD_BP)
    if bp is None:
        warn("no guard blueprint")
        return None
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = eas.spawn_actor_from_class(bp.generated_class(), unreal.Vector(0, 0, -50000), unreal.Rotator(0, 0, 0))
    body = actor.get_editor_property("mesh")
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.KochHeroAppearance)
    # reuse it when it exists: the old opening sequence references it, so it cannot be deleted first
    look = unreal.load_asset(GUARD_LOOK) if unreal.EditorAssetLibrary.does_asset_exist(GUARD_LOOK) else None
    if look is None:
        look = unreal.AssetToolsHelpers.get_asset_tools().create_asset("DA_GuardLook", FOLDER, unreal.KochHeroAppearance, factory)
    body_mesh = body.get_editor_property("skeletal_mesh_asset")
    # the double acts with the template clips: if the guard's own MetaHuman skeleton does not accept them (a T-pose in
    # the scene), wear the hero's MetaHuman body under the guard's face and outfit (same bone names, leader pose)
    idle_clip = unreal.load_asset(CLIP_IDLE)
    clip_skel = idle_clip.get_editor_property("skeleton") if idle_clip else None
    body_skel = body_mesh.get_editor_property("skeleton") if body_mesh else None
    compatible = body_skel is not None and clip_skel is not None and (
        body_skel == clip_skel or clip_skel in list(body_skel.get_editor_property("compatible_skeletons") or []))
    if not compatible:
        hero_look = unreal.load_asset("/Game/KochSimulator/Characters/Hero/DA_Hero")
        hero_body = hero_look.get_editor_property("body_mesh") if hero_look else None
        if hero_body:
            hero_body = hero_body if isinstance(hero_body, unreal.SkeletalMesh) else unreal.load_asset(str(hero_body))
            log("guard skeleton %s does not take the clips; the double uses the hero's body" % (body_skel.get_name() if body_skel else None))
            body_mesh = hero_body
    look.set_editor_property("body_mesh", body_mesh)
    if body_mesh == body.get_editor_property("skeletal_mesh_asset"):
        look.set_editor_property("body_materials", list(body.get_materials()))   # the skin lives on the component
    outfit = []
    for comp in actor.get_components_by_class(unreal.SkeletalMeshComponent):
        if comp == body:
            continue
        mesh = comp.get_editor_property("skeletal_mesh_asset")
        if mesh is None:
            continue
        if "face" in comp.get_name().lower() or "face" in mesh.get_name().lower():
            look.set_editor_property("face_mesh", mesh)
            look.set_editor_property("face_materials", list(comp.get_materials()))
            continue
        part = unreal.KochHeroPart()
        part.set_editor_property("mesh", mesh)
        part.set_editor_property("materials", list(comp.get_materials()))
        outfit.append(part)
    look.set_editor_property("outfit", outfit[:4])
    eas.destroy_actor(actor)
    unreal.EditorAssetLibrary.save_loaded_asset(look, False)
    log("DA_GuardLook: body %s, %d outfit parts" % (look.get_editor_property("body_mesh"), len(outfit)))
    return look


def path_keys(points, speed, t0):
    """points: [(x, y, z, pause_s, end_yaw_or_None)] -> transform keys [(t, pos, yaw)], walk spans, idle spans, end t.
    Walks at exactly the clip's speed; turns at a waypoint take the pause (at least 0.35 s)."""
    keys, walks, idles = [], [], []
    t = t0
    yaw = None
    for i, (x, y, z, pause, end_yaw) in enumerate(points):
        if i > 0:
            px, py, pz = points[i - 1][:3]
            d = math.hypot(x - px, y - py)
            seg_yaw = math.degrees(math.atan2(y - py, x - px))
            if yaw is None:
                yaw = seg_yaw
            keys.append((t, (px, py, pz), seg_yaw))
            walks.append((t, t + d / speed))
            t += d / speed
            yaw = seg_yaw
            keys.append((t, (x, y, z), yaw))
        hold = pause
        if end_yaw is not None:
            hold = max(hold, 0.35)
        if hold > 0.0:
            if end_yaw is not None:
                yaw = end_yaw
            keys.append((t + min(hold, 0.35), (x, y, z), yaw))
            idles.append((t, t + hold))
            t += hold
    return keys, walks, idles, t


def add_clip(track, clip, t0, t1, hold_last=False):
    if clip is None or t1 <= t0:
        return
    sec = track.add_section()
    sec.set_range(int(t0 * FPS), int(t1 * FPS))
    params = sec.get_editor_property("params")
    params.set_editor_property("animation", clip)
    sec.set_editor_property("params", params)
    if hold_last:
        # past its end the body keeps the last frame (lying on the ground) instead of snapping back
        try:
            sec.set_completion_mode(unreal.MovieSceneCompletionMode.KEEP_STATE)
        except Exception as e:
            warn("keep-state not set (%s)" % e)


def add_actor(seq, sub, cls, display):
    binding = sub.add_spawnable_from_class(seq, cls)
    binding.set_display_name(display)
    return binding


def key_actor_path(binding, keys, length_frames, yaw_offset):
    track = binding.add_track(unreal.MovieScene3DTransformTrack)
    sec = track.add_section()
    sec.set_range(0, length_frames)
    # linear yaw keys interpolate numerically: unwind each to within 180 deg of the previous so every turn takes the short way
    keys = sorted(keys, key=lambda k: k[0])
    unwound, prev = [], None
    for t, p, y in keys:
        if prev is not None:
            while y - prev > 180.0:
                y -= 360.0
            while y - prev < -180.0:
                y += 360.0
        unwound.append((t, p, y))
        prev = y
    key_transform(sec, [(int(t * FPS), p, unreal.Rotator(roll=0.0, pitch=0.0, yaw=y + yaw_offset)) for t, p, y in unwound], linear=True)


def spawn_from(binding, t_frame, length_frames):
    """The spawnable appears only from t_frame (the hero inside the bus until the door)."""
    try:
        # a spawnable comes with its own spawn track ("spawned" for the whole range); a second track would lose to it
        for old in list(binding.find_tracks_by_exact_type(unreal.MovieSceneSpawnTrack)):
            binding.remove_track(old)
        track = binding.add_track(unreal.MovieSceneSpawnTrack)
        sec = track.add_section()
        sec.set_range(0, length_frames)
        ch = sec.get_all_channels()[0]
        ch.add_key(unreal.FrameNumber(0), False)
        ch.add_key(unreal.FrameNumber(t_frame), True)
    except Exception as e:
        warn("spawn timing not set (%s)" % e)


def build_opening(world):
    name = "Opening"
    walk = unreal.load_asset(CLIP_WALK)
    idle = unreal.load_asset(CLIP_IDLE)
    v = measure_walk_speed(walk) if walk else WALK_SPEED
    # old assets first (data -> sequence -> look reference each other in that order)
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()

    # hero route (feet): off the bus, along the curb, over the zebra, to the turnstile lane, then through after the kill
    door_t = 6.8
    route = [
        (15950.0, 12420.0, ROAD_Z, 0.0, None),       # bus door step
        (15950.0, 12660.0, STREET_Z, 0.0, None),     # onto the sidewalk
        (15485.0, 12660.0, STREET_Z, 1.6, -90.0),    # at the zebra: stops, faces the gate across the road
        (15430.0, 11090.0, GATE_Z, 0.0, None),       # across
        (15560.0, 10900.0, GATE_Z, 0.0, None),
        (15625.0, 9930.0, GATE_Z, 0.0, None),        # the turnstile lane: refused
    ]
    keys, walks, idles, t_lane = path_keys(route, v, door_t)
    t_guard_go = t_lane + 1.8                                     # the guard leaves his post
    guard_walk = (math.hypot(GUARD_CORNER[0] - GUARD_POST[0], GUARD_CORNER[1] - GUARD_POST[1])
                  + math.hypot(GUARD_STOP[0] - GUARD_CORNER[0], GUARD_STOP[1] - GUARD_CORNER[1])) / v
    t_talk = t_guard_go + guard_walk
    t_attack = t_talk + 4.5                                       # his questions (draft lines below)
    t_stab = t_attack + 1.3
    t_free = t_stab + 2.2
    # turn to the guard while he talks, then through the turnstile
    keys.append((t_guard_go, route[-1][:3], keys[-1][2]))   # stands facing the turnstile until the guard comes out
    keys.append((t_guard_go + 0.6, route[-1][:3], 180.0))   # turns to face the guard coming round the booth
    keys.append((t_free - 0.4, route[-1][:3], 180.0))       # holds on him through the talk, the spray and the stab
    idles.append((t_lane, t_free))
    rest = [(15625.0, 9930.0, GATE_Z, 0.0, None), (15625.0, 9250.0, GATE_Z, 0.0, None)]
    k2, w2, _, t_end_walk = path_keys(rest, v, t_free)
    keys += k2
    walks += w2
    length_s = t_end_walk + 1.0
    length = int(length_s * FPS)

    x, y, yaw = OPENING_MARK
    feet = (x, y, GATE_Z + CAPSULE_LIFT)
    load_area(x, y)
    place_mark(name, feet, yaw)

    path = "%s/LS_%s" % (FOLDER, name)
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()
    seq = fresh_sequence(name)
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(length)
    unreal.LevelSequenceEditorBlueprintLibrary.open_level_sequence(seq)
    sub = unreal.get_editor_subsystem(unreal.LevelSequenceEditorSubsystem)
    cut_track = seq.add_track(unreal.MovieSceneCameraCutTrack)

    # the bus: in along the south lane, stops at the stop, leaves east after he is off
    bus_bp = unreal.load_asset(BUS_BP)
    if bus_bp:
        bus = add_actor(seq, sub, bus_bp.generated_class(), "Bus")
        try:
            bus_yaw = float(unreal.EditorAssetLibrary.get_metadata_tag(bus_bp, "KochBusYaw") or 0.0)
        except Exception:
            bus_yaw = 0.0
        lane_y, stop_x = 12250.0, 15500.0
        bus_keys = [(0.0, (10500.0, lane_y, ROAD_Z), 0.0), (6.0, (stop_x, lane_y, ROAD_Z), 0.0),
                    (door_t + 3.2, (stop_x, lane_y, ROAD_Z), 0.0), (door_t + 10.0, (21500.0, lane_y, ROAD_Z), 0.0)]
        track = bus.add_track(unreal.MovieScene3DTransformTrack)
        sec = track.add_section()
        sec.set_range(0, length)
        # auto tangents here on purpose: the bus brakes into the stop and pulls away
        key_transform(sec, [(int(t * FPS), p, unreal.Rotator(roll=0.0, pitch=0.0, yaw=yw + bus_yaw)) for t, p, yw in bus_keys])
    else:
        warn("no bus blueprint (run import_bus.py)")

    # the hero
    hero = add_actor(seq, sub, unreal.KochCinematicCharacter, "Hero")
    tmpl = hero.get_object_template()
    case = unreal.load_asset(CASE_MESH)
    if tmpl and case:
        tmpl.set_editor_property("prop_mesh", case)
        tmpl.set_editor_property("prop_transform", CASE_TRANSFORM)
    key_actor_path(hero, keys, length, -90.0)
    spawn_from(hero, int(door_t * FPS), length)
    anim = hero.add_track(unreal.MovieSceneSkeletalAnimationTrack)
    for a, b in walks:
        add_clip(anim, walk, a, b)
    for a, b in idles:
        add_clip(anim, idle, a, b)
    # the spray and the stab replace the idle in their windows (stand-in clips until mocap)
    add_clip(anim, unreal.load_asset(CLIP_ATTACK_1), t_attack, t_attack + 1.1)
    add_clip(anim, unreal.load_asset(CLIP_ATTACK_2), t_stab, t_stab + 1.1)

    # the gate guard himself: the sequence binds the real guard (tag KochGateGuard on the actor, binding tag Guard) so
    # he looks exactly like in play; his AI is paused and his body plays these clips (UKochCinematicSubsystem::TakeOver).
    # The spawnable class here is only the editor preview. Keys are on his capsule centre and his actor yaw.
    guard_bp = unreal.load_asset(GUARD_BP)
    if guard_bp:
        # an empty actor stands in for him: the real guard replaces it at run time (a guard spawnable would also spawn)
        guard = add_actor(seq, sub, unreal.Actor, "Guard")
        if not unreal.KochCinematicData.tag_sequence_binding(seq, guard.get_id(), "Guard"):
            warn("guard binding not tagged")
        cdo = unreal.get_default_object(guard_bp.generated_class())
        half = cdo.get_editor_property("capsule_component").get_unscaled_capsule_half_height()
        g_path = [(GUARD_POST[0], GUARD_POST[1], GATE_Z + half, 0.0, None), (GUARD_CORNER[0], GUARD_CORNER[1], GATE_Z + half, 0.0, None),
                  (GUARD_STOP[0], GUARD_STOP[1], GATE_Z + half, 0.0, 0.0)]   # ends facing east, at the hero
        g_walk_keys, _, _, _ = path_keys(g_path, v, t_guard_go)
        g_keys = ([(0.0, (GUARD_POST[0], GUARD_POST[1], GATE_Z + half), 180.0)] + g_walk_keys
                  + [(length_s, (GUARD_STOP[0], GUARD_STOP[1], GATE_Z + half), 0.0)])
        key_actor_path(guard, g_keys, length, 0.0)
        ganim = guard.add_track(unreal.MovieSceneSkeletalAnimationTrack)
        add_clip(ganim, idle, 0.0, t_guard_go)
        add_clip(ganim, walk, t_guard_go, t_talk)
        add_clip(ganim, idle, t_talk, t_attack + 0.35)
        hit = unreal.load_asset(CLIP_HIT)
        add_clip(ganim, hit, t_attack + 0.35, t_stab + 0.25)
        death = unreal.load_asset(CLIP_DEATH)
        if death:
            d_len = death.get_play_length()
            add_clip(ganim, death, t_stab + 0.25, t_stab + 0.25 + d_len, hold_last=True)
    else:
        warn("no guard blueprint")
    # cameras: (start, end, focal, aperture, [(t, pos)], target fn(t) -> point)
    def hero_at(t):
        for (ta, pa, _), (tb, pb, _) in zip(keys, keys[1:]):
            if ta <= t <= tb:
                a = 0.0 if tb == ta else (t - ta) / (tb - ta)
                return tuple(pa[i] + (pb[i] - pa[i]) * a for i in range(3))
        return keys[-1][1] if t > keys[0][0] else keys[0][1]

    def bus_at(t):
        return (10500.0 + (15500.0 - 10500.0) * min(1.0, t / 6.0), 12250.0, ROAD_Z + 150.0)

    def guard_at(t):
        if t <= t_guard_go:
            return (GUARD_POST[0], GUARD_POST[1], GATE_Z)
        d = (t - t_guard_go) * v
        leg1 = math.hypot(GUARD_CORNER[0] - GUARD_POST[0], GUARD_CORNER[1] - GUARD_POST[1])
        if d <= leg1:
            a = d / leg1
            return (GUARD_POST[0] + (GUARD_CORNER[0] - GUARD_POST[0]) * a, GUARD_POST[1] + (GUARD_CORNER[1] - GUARD_POST[1]) * a, GATE_Z)
        leg2 = math.hypot(GUARD_STOP[0] - GUARD_CORNER[0], GUARD_STOP[1] - GUARD_CORNER[1])
        a = min(1.0, (d - leg1) / leg2)
        return (GUARD_CORNER[0] + (GUARD_STOP[0] - GUARD_CORNER[0]) * a, GUARD_CORNER[1] + (GUARD_STOP[1] - GUARD_CORNER[1]) * a, GATE_Z)

    def plus(p, d):
        return (p[0] + d[0], p[1] + d[1], p[2] + d[2])

    lane = route[-1][:3]
    mid = ((lane[0] + GUARD_STOP[0]) / 2.0, (lane[1] + GUARD_STOP[1]) / 2.0, GATE_Z)
    # Every camera rides on the flat road, sidewalk or gate plaza (the ground south of the sidewalk rises) and is placed
    # relative to what it films, so the framing holds whatever the exact ground height. +Y = south (street side).
    # (start, end, focal mm, aperture, camera position fn(t), aim point fn(t))
    shots = [
        # the bus comes down the street: from the far lanes, low and wide, panning with it
        (0.0, 6.0, 24.0, 5.6, lambda t: (17600.0, 11450.0, ROAD_Z + 260.0), lambda t: plus(bus_at(t), (0.0, 0.0, -20.0))),
        # the door opens: on the sidewalk past the bus front, he steps down
        (6.0, 10.6, 40.0, 4.0, lambda t: (15250.0 + (t - 6.0) * 15.0, 12930.0, STREET_Z + 160.0), lambda t: plus(hero_at(t), (0.0, 0.0, 135.0))),
        # at the zebra and across: dollying back in front of him (north of him), eye level
        (10.6, 15.6, 45.0, 2.4, lambda t: plus(hero_at(t), (-40.0, -420.0, 155.0)), lambda t: plus(hero_at(t), (0.0, 0.0, 150.0))),
        # side tracking up to the gate canopy
        (15.6, t_lane - 0.8, 32.0, 3.2, lambda t: plus(hero_at(t), (520.0, 160.0, 165.0)), lambda t: plus(hero_at(t), (0.0, 0.0, 140.0))),
        # refused: over his shoulder as the guard comes out of the booth
        (t_lane - 0.8, t_talk, 45.0, 4.0, lambda t: plus(lane, (-180.0, 460.0, 185.0)), lambda t: plus(guard_at(t), (0.0, 0.0, 140.0))),
        # the questions: two-shot from the street side
        (t_talk, t_attack, 50.0, 4.0, lambda t: plus(mid, (-60.0 - (t - t_talk) * 8.0, 470.0 - (t - t_talk) * 12.0, 172.0)),
         lambda t: plus(mid, (0.0, 0.0, 150.0))),
        # spray and knife: low and close on the guard, from the hero's side
        (t_attack, t_free, 32.0, 4.0, lambda t: plus(mid, (-40.0 + (t - t_attack) * 12.0, 340.0, 150.0)),
         lambda t: plus(mid, (0.0, 0.0, 135.0 if t < t_stab + 0.6 else 80.0))),
        # through the turnstile: from behind him into his eyes
        # through the turnstile, away from us; the cut back to play is a short fade (CIN FadeOutSeconds)
        (t_free, length_s, 32.0, 4.0, lambda t: plus(lane, (-90.0 + (t - t_free) * 10.0, 520.0, 175.0)), lambda t: plus(hero_at(t), (0.0, 0.0, 140.0))),
    ]
    # a soft fill that rides with him (camera side, above): the sun is behind him in most shots
    try:
        fill = add_actor(seq, sub, unreal.PointLight, "HeroFill")
        lt = fill.get_object_template()
        if lt:
            lc = lt.get_editor_property("point_light_component")
            lc.set_editor_property("intensity_units", unreal.LightUnits.CANDELAS)
            lc.set_editor_property("intensity", 60.0)
            lc.set_editor_property("attenuation_radius", 900.0)
            lc.set_editor_property("source_radius", 60.0)
            lc.set_editor_property("cast_shadows", False)
            lc.set_editor_property("light_color", unreal.Color(255, 236, 214, 255))
        fill_keys = [(t, plus(p, (60.0, 180.0, 230.0)), 0.0) for t, p, _ in keys]
        key_actor_path(fill, fill_keys, length, 0.0)
    except Exception as e:
        warn("fill light not added (%s)" % e)

    eye_rot = unreal.Rotator(roll=0.0, pitch=-3.0, yaw=yaw)
    eye_pos = (x, y, GATE_Z + EYE)
    for s0, s1, focal, aperture, cam_at, target in shots:
        kk, focus_keys = [], []
        focus = 600.0
        steps = max(2, int((s1 - s0) / 0.5) + 1)   # a key every half second: tracking shots follow their subject
        for i in range(steps):
            t = s0 + (s1 - s0) * i / (steps - 1)
            pos = cam_at(t)
            if target == "eye":
                a = (t - s0) / max(0.01, s1 - s0)
                a = a * a * (3.0 - 2.0 * a)                # ease into the player's own view
                pos = tuple(pos[j] + (eye_pos[j] - pos[j]) * a for j in range(3))
                ahead = (x, y - 2000.0, GATE_Z + EYE - 100.0)
                rot = eye_rot if i == steps - 1 else look(pos, ahead)
                focus = 2000.0
            else:
                aim = target(t)
                rot = look(pos, aim)
                focus = math.dist(pos, aim)
            kk.append((int(round(t * FPS)), pos, rot))
            focus_keys.append((int(round(t * FPS)), focus))
        add_camera(seq, sub, cut_track, int(s0 * FPS), int(s1 * FPS), focal, aperture, kk, focus_keys)
    clean_sequence(seq)
    unreal.EditorAssetLibrary.save_loaded_asset(seq, False)
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()

    data = fresh_data(name)
    data.set_editor_property("sequence", seq)
    data.set_editor_property("trigger_event", "Prologue.Start")
    data.set_editor_property("finished_event", "Cinematic.Opening.Done")
    data.set_editor_property("player_mark_tag", "KochCine:" + name)
    data.set_editor_property("binding_tag", "Guard")                    # the sequence's guard binding ...
    data.set_editor_property("binding_source_tag", "KochGateGuard")      # ... is the real gate guard (dies at the end)
    data.set_editor_property("kill_bound_at_end", True)
    data.set_editor_property("bound_end_location", unreal.Vector(GUARD_STOP[0], GUARD_STOP[1], GATE_Z))
    data.set_editor_property("bound_end_yaw", 0.0)
    data.set_editor_property("caption", unreal.Text("KOCH HEADQUARTERS  -  MONDAY, 08:40"))
    data.set_editor_property("caption_time", 1.0)
    lines = []
    for t, speaker, text in ((t_lane + 0.2, "TURNSTILE", "Access denied. Face not recognised. Remove face covering."),
                             (t_talk + 0.2, "GATE GUARD", "Hey. You, with the case. Pass. Now."),
                             (t_talk + 2.4, "GATE GUARD", "And take that mask off. What's in the case?")):
        line = unreal.KochCinematicLine()
        line.set_editor_property("time", t)
        line.set_editor_property("duration", 2.2)
        line.set_editor_property("speaker", unreal.Text(speaker))
        line.set_editor_property("line", unreal.Text(text))
        lines.append(line)
    data.set_editor_property("lines", lines)
    unreal.EditorAssetLibrary.save_loaded_asset(data, False)
    log("Opening: %s (%.1f s; walk %.0f cm/s; guard killed at %.1f s)" % (path, length_s, v, t_stab))
def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        les.load_level(LEVEL)
    world = ues.get_editor_world()
    unreal.EditorAssetLibrary.make_directory(FOLDER)
    remove_marks()
    try:
        build_opening(world)
    except Exception as e:
        import traceback
        warn("Opening failed: %s\n%s" % (e, traceback.format_exc()))
    for scene in SCENES:
        try:
            build_scene(scene, world)
        except Exception as e:  # one broken scene must not stop the others
            warn("%s failed: %s" % (scene["name"], e))
    # marks are One File Per Actor packages: save them with the level
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log("done")


main()
