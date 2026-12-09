# UE 5.8 editor script (R3 AI, Checkpoint 3): places the prologue AI in L_GreyboxTest as NEW actors only (folder AI/Prologue,
# tag "KochAI:Prologue", not spatially loaded): the gate encounter at the turnstile, checkpoints (gate, inside the gate,
# Block C hall = "Prologue.End"), guard spawners and patrol routes along gate -> alley -> yard -> hall. Also synthesizes
# the turnstile sounds (deny buzz, unlock chirp; generated here, no third-party audio) into /Game/KochSimulator/AI/Audio.
# Idempotent: actors tagged "KochAI:Prologue" are deleted and placed again. Ground heights come from line traces; the
# World Partition actors around each spot are loaded first so the traces hit. Every placement is logged.
# Coordinates: UE cm, +X east, +Y south (street side); the turnstile spot comes from the level (actor tag KochId:Turnstile_In).
# Run (Output Log, Cmd = Python), not during PIE:  py "<repo>/Scripts/Unreal/ai/setup_prologue_ai.py" [--replace]
# Without --replace it does nothing once the actors exist (they were height-fixed by hand in PIE on 2026-12-09).
import math
import os
import struct
import sys
import wave

import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
TAG = "KochAI:Prologue"
FOLDER = "AI/Prologue"
AUDIO_DIR = "/Game/KochSimulator/AI/Audio"
GUARD_BP = "/Game/Developers/Azamat/Enemies/Guard/BP_Enemy_Guard"
SMG_BP = "/Game/Developers/Azamat/Enemies/Interceptor/BP_Enemy_Interceptor"
ATTENUATION = "/Game/KochSimulator/Combat/Audio/ATT_Impact"

# Fallbacks if the level actors are not found (spec SITE_Gate.json: Turnstile_In at (156.25, -97.27) m -> UE (15625, 9727)).
TURNSTILE_FALLBACK = (15625.0, 9727.0)
GATE_LINE_YAW = 2.9            # deg; SITE_Gate SlidingGate line (150.579,-96.78)->(154.873,-96.998) m, local +Y = street side
GROUND_FALLBACK_Z = 690.0      # cm; gate plaza ground (Guard_Placeholder_Gate stands at z 690)
CAPSULE_LIFT = 100.0           # cm; spawners/checkpoints sit at capsule centre height above the ground

# Encounter layout, local to the turnstile (cm). Booth spans local x ~106..448, south face at local y ~296.
ENC_GUARD_POST = (430.0, 400.0, 100.0, 90.0)   # x, y, z, yaw: in front of the booth's SE corner, facing the street
ENC_REFUSE_TRIGGER = ((0.0, 170.0, 100.0), (110.0, 160.0, 120.0))  # centre, half extent: the lane before the turnstile
ENC_BLOCKER = ((-710.0, 0.0, 150.0), (800.0, 15.0, 150.0))         # gate line from the booth to the west fence

# Checkpoints: label, (x, y), yaw, half extent, order, story event, respawn point
CHECKPOINTS = [
    ("AI_CP_Gate", (15430.0, 11090.0), -90.0, (350.0, 250.0, 150.0), 1, "", True),     # end of the zebra, facing the gate
    ("AI_CP_InsideGate", (15625.0, 9250.0), -90.0, (250.0, 200.0, 150.0), 2, "", True), # just past the turnstile
    ("AI_CP_HallEnd", (19100.0, -700.0), 180.0, (300.0, 300.0, 150.0), 3, "Prologue.End", True),  # Block C hall
]

# Patrol routes: label, world points (x, y), loop, wait (s)
ROUTES = {
    "AI_Route_Alley": ([(15650.0, 8300.0), (15650.0, 6800.0)], False, 3.0),
    "AI_Route_Yard": ([(15400.0, 3200.0), (16600.0, 3200.0), (16600.0, 1900.0), (15400.0, 1900.0)], True, 2.0),
}

# Guards: label, blueprint, (x, y), yaw, route label or None (posted)
GUARDS = [
    ("AI_Guard_AlleyPost", GUARD_BP, (15700.0, 7300.0), 180.0, None),        # side-on to the alley path: can be knifed
    ("AI_Guard_AlleyPatrol", GUARD_BP, (15650.0, 8300.0), -90.0, "AI_Route_Alley"),
    ("AI_Guard_YardPatrol", GUARD_BP, (15400.0, 3200.0), 0.0, "AI_Route_Yard"),
    ("AI_Guard_YardHallPost", SMG_BP, (17550.0, 900.0), 44.0, None),         # on the way from the yard to the hall
]


def log(msg):
    unreal.log("setup_prologue_ai: " + msg)


def warn(msg):
    unreal.log_warning("setup_prologue_ai: " + msg)


# ---------------------------------------------------------------- sounds

def _write_wav(path, samples, rate=48000):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32000)) for s in samples))


def _envelope(t, start, end, fade=0.006):
    if t < start or t > end:
        return 0.0
    return min(1.0, (t - start) / fade, (end - t) / fade)


def _deny_samples(rate=48000):
    # Two harsh buzzes (square 120 Hz + odd harmonics, slight detune): the classic access-denied buzzer.
    out = []
    for i in range(int(0.62 * rate)):
        t = i / rate
        env = _envelope(t, 0.0, 0.24) + _envelope(t, 0.31, 0.6)
        sq = 1.0 if math.sin(2 * math.pi * 120.0 * t) >= 0 else -1.0
        sq2 = 1.0 if math.sin(2 * math.pi * 241.5 * t) >= 0 else -1.0
        out.append(0.45 * env * (0.65 * sq + 0.35 * sq2))
    return out


def _open_samples(rate=48000):
    # Lock clack (short decaying noise) then two rising beeps.
    import random
    rnd = random.Random(7)
    out = []
    for i in range(int(0.42 * rate)):
        t = i / rate
        clack = (rnd.uniform(-1, 1) * math.exp(-t / 0.008)) if t < 0.04 else 0.0
        beep = (_envelope(t, 0.06, 0.15) * math.sin(2 * math.pi * 1320.0 * t)
                + _envelope(t, 0.2, 0.34) * math.sin(2 * math.pi * 1760.0 * t))
        out.append(0.5 * clack + 0.35 * beep)
    return out


def import_sounds():
    saved = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    src = os.path.join(saved, "KochGenerated", "Audio")
    jobs = [("S_Turnstile_Deny", _deny_samples()), ("S_Turnstile_Open", _open_samples())]
    tasks = []
    for name, samples in jobs:
        path = os.path.join(src, name + ".wav")
        _write_wav(path, samples)
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", path)
        task.set_editor_property("destination_path", AUDIO_DIR)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", True)
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    return [unreal.load_asset(AUDIO_DIR + "/" + n) for n, _ in jobs]


# ---------------------------------------------------------------- level helpers

def _box(cx, cy, half_xy, z0=-2000.0, z1=4000.0):
    b = unreal.Box()
    b.set_editor_property("min", unreal.Vector(cx - half_xy, cy - half_xy, z0))
    b.set_editor_property("max", unreal.Vector(cx + half_xy, cy + half_xy, z1))
    b.set_editor_property("is_valid", True)
    return b


def _actor_descs(cx, cy, half_xy):
    """World Partition actor descriptors around (cx, cy); empty if the call is unavailable."""
    try:
        res = unreal.WorldPartitionBlueprintLibrary.get_intersecting_actor_descs(_box(cx, cy, half_xy))
    except Exception as e:  # not a WP world or API renamed
        warn("actor descs unavailable (%s)" % e)
        return []
    if isinstance(res, tuple):
        res = res[-1]
    return list(res or [])


def load_area(cx, cy, half_xy=600.0):
    """Loads the WP actors around a spot so traces and lookups see them."""
    guids = [d.get_editor_property("guid") for d in _actor_descs(cx, cy, half_xy)]
    if guids:
        unreal.WorldPartitionBlueprintLibrary.load_actors(guids)
    return guids


def find_actor(label_part, cx, cy, half_xy=2500.0):
    for d in _actor_descs(cx, cy, half_xy):
        if label_part in str(d.get_editor_property("label")):
            unreal.WorldPartitionBlueprintLibrary.load_actors([d.get_editor_property("guid")])
            obj = unreal.find_object(None, str(d.get_editor_property("actor_path")))
            if obj:
                return obj
    for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if label_part in a.get_actor_label():
            return a
    return None


def ground_z(world, x, y, top=1500.0, fallback=GROUND_FALLBACK_Z):
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, top), unreal.Vector(x, y, -1000.0),
                                                 unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [],
                                                 unreal.DrawDebugTrace.NONE, True)
    if hit is None or not hit.to_tuple()[0]:
        warn("no ground at (%.0f, %.0f); using z %.0f" % (x, y, fallback))
        return fallback
    return hit.to_tuple()[4].z


def bp_class(path):
    asset = unreal.load_asset(path)
    if asset is None:
        warn("missing blueprint " + path)
        return None
    return asset.generated_class()


def spawn(cls, label, loc, yaw):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    a = eas.spawn_actor_from_class(cls, loc, unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    a.set_actor_label(label)
    a.set_folder_path(FOLDER)
    a.set_editor_property("tags", [TAG])
    try:
        a.set_editor_property("is_spatially_loaded", False)  # runtime-spawned guards must not lose their spawner
    except Exception as e:
        warn("%s: is_spatially_loaded not set (%s)" % (label, e))
    log("%s at (%.0f, %.0f, %.0f) yaw %.0f" % (label, loc.x, loc.y, loc.z, yaw))
    return a


def comp(actor, name):
    return actor.get_editor_property(name)


def placed_actors():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    return [a for a in eas.get_all_level_actors() if TAG in [str(t) for t in a.get_editor_property("tags")]]


def remove_old():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    old = placed_actors()
    for a in old:
        eas.destroy_actor(a)
    log("removed %d old actors" % len(old))


# ---------------------------------------------------------------- placement

def place_encounter(world, sounds):
    load_area(*TURNSTILE_FALLBACK, half_xy=1200.0)
    turnstile = find_actor("Turnstile_In", *TURNSTILE_FALLBACK)
    placeholder = find_actor("Guard_Placeholder_Gate", *TURNSTILE_FALLBACK)
    if turnstile:
        tl = turnstile.get_actor_location()
        tx, ty = tl.x, tl.y
        log("turnstile %s at (%.0f, %.0f)" % (turnstile.get_actor_label(), tx, ty))
    else:
        tx, ty = TURNSTILE_FALLBACK
        warn("turnstile actor not found; using the spec position")
    gz = ground_z(world, tx, ty + 150.0)   # street side of the turnstile (the tripod itself would be hit)
    enc = spawn(unreal.KochGateEncounter, "AI_GateEncounter", unreal.Vector(tx, ty, gz), GATE_LINE_YAW)

    guard_cls = bp_class(GUARD_BP)
    if guard_cls:
        enc.set_editor_property("guard_class", guard_cls)
    enc.set_editor_property("passage_actors", [turnstile] if turnstile else [])
    enc.set_editor_property("replaced_actors", [placeholder] if placeholder else [])
    if not placeholder:
        warn("Guard_Placeholder_Gate not found: hide it by hand if it still stands at the gate")
    enc.set_editor_property("refuse_sound", sounds[0])
    enc.set_editor_property("open_sound", sounds[1])
    att = unreal.load_asset(ATTENUATION)
    if att:
        enc.set_editor_property("sound_attenuation", att)

    px, py, pz, pyaw = ENC_GUARD_POST
    post = comp(enc, "guard_post")
    post.set_editor_property("relative_location", unreal.Vector(px, py, pz))
    post.set_editor_property("relative_rotation", unreal.Rotator(roll=0.0, pitch=0.0, yaw=pyaw))
    for name, (centre, extent) in (("refuse_trigger", ENC_REFUSE_TRIGGER), ("passage_blocker", ENC_BLOCKER)):
        box = comp(enc, name)
        box.set_editor_property("relative_location", unreal.Vector(*centre))
        box.set_editor_property("box_extent", unreal.Vector(*extent))
    # Guard post ground check: the post must stand on walkable ground, not inside the booth.
    gp = enc.get_actor_transform().transform_location(unreal.Vector(px, py, 0.0))
    log("guard post ground z %.0f (encounter z %.0f)" % (ground_z(world, gp.x, gp.y), gz))
    return enc


def place_checkpoints(world):
    for label, (x, y), yaw, extent, order, event, respawn in CHECKPOINTS:
        load_area(x, y)
        cp = spawn(unreal.KochCheckpoint, label, unreal.Vector(x, y, ground_z(world, x, y) + CAPSULE_LIFT), yaw)
        comp(cp, "trigger").set_editor_property("box_extent", unreal.Vector(*extent))
        cp.set_editor_property("order", order)
        cp.set_editor_property("is_respawn_point", respawn)
        if event:
            cp.set_editor_property("story_event", event)


def place_population(world):
    routes = {}
    for label, (points, loop, wait) in ROUTES.items():
        x0, y0 = points[0]
        load_area(x0, y0)
        z0 = ground_z(world, x0, y0)
        route = spawn(unreal.KochPatrolRoute, label, unreal.Vector(x0, y0, z0), 0.0)
        local = []
        for x, y in points:
            load_area(x, y)
            local.append(unreal.Vector(x - x0, y - y0, ground_z(world, x, y) - z0))
        route.set_editor_property("points", local)
        route.set_editor_property("loop", loop)
        route.set_editor_property("wait_time", wait)
        routes[label] = route
    for label, bp, (x, y), yaw, route_label in GUARDS:
        load_area(x, y)
        sp = spawn(unreal.KochGuardSpawner, label, unreal.Vector(x, y, ground_z(world, x, y) + CAPSULE_LIFT), yaw)
        cls = bp_class(bp)
        if cls:
            sp.set_editor_property("guard_class", cls)
        if route_label:
            sp.set_editor_property("route", routes[route_label])


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_game_world():
        raise RuntimeError("setup_prologue_ai: stop PIE first")
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        les.load_level(LEVEL)
    world = ues.get_editor_world()

    if placed_actors() and "--replace" not in sys.argv:
        # The placed actors were hand-fixed in PIE (heights: yard 535, hall 640, alley lawn 661); a re-run with WP cells
        # unloaded would trace nothing and fall back to z 690.
        warn("prologue AI already placed; pass --replace to delete and place it again")
        return
    sounds = import_sounds()
    remove_old()
    place_encounter(world, sounds)
    place_checkpoints(world)
    place_population(world)
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log("done; walk the route in PIE and move any spawner that stands inside geometry")


main()
