# UE 5.8 editor script (R3 AI, Checkpoint 3): adds more enemies of every type along the prologue route (alley, yard,
# hall approach), a squad in the park/garden next to it (GBS_Garden_* hedges and gazebos) and two later checkpoints
# (alley, yard; HallEnd's order is raised to 10), as NEW actors tagged
# "KochAI:Campus" in folder AI/Campus. The prologue actors (tag KochAI:Prologue) are left alone.
# Heights are hints only: every spawner here has bProjectToGround, so at run time the guard is put on the navmesh or
# the walkable ground nearest the hint (the editor usually has the World Partition cells unloaded, so no traces here).
# The garden area comes from the World Partition actor descriptors (bounds of every GBS_Garden_* actor, loaded or not).
# All of them spawn only after the gate is won (bAfterGate), by distance, within the 10-guard budget.
# Idempotent: deletes and places everything tagged KochAI:Campus. Run (Output Log, Cmd = Python), not during PIE:
#   py "<repo>/Scripts/Unreal/ai/setup_campus_ai.py"
import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
TAG = "KochAI:Campus"
FOLDER = "AI/Campus"
ENEMIES = "/Game/Developers/Azamat/Enemies/"
BP = {
    "Guard": ENEMIES + "Guard/BP_Enemy_Guard",              # pistol, Chaser
    "Interceptor": ENEMIES + "Interceptor/BP_Enemy_Interceptor",  # SMG, Ambusher
    "Flanker": ENEMIES + "Flanker/BP_Enemy_Flanker",        # shotgun, Flanker
    "Heavy": ENEMIES + "Heavy/BP_Enemy_Heavy",              # LMG, Shy (tough: one on the route)
    "Donk": "/Game/Developers/Azamat/Donk/BP_Enemy_Donk",   # AK, Peeker (tough: one in the park)
}
GARDEN_PREFIX = "GBS_Garden_"
GROUND_WORDS = ("Ground", "Paving", "Lawn", "Path", "Grass", "Plaza", "Turf", "Gravel")

# Along the route (x, y, hint z from the PIE-fixed heights: alley lawn 661, yard 535, hall floor 640), type,
# patrol radius (0 = posted), yaw. Kept off the walking line so fights come from the sides.
ROUTE_GUARDS = [
    ("AI_Campus_AlleyFlanker", (15450.0, 7200.0, 661.0), "Flanker", 500.0, 0.0),
    ("AI_Campus_YardInterceptor", (16500.0, 2900.0, 535.0), "Interceptor", 1200.0, 0.0),
    ("AI_Campus_YardHeavy", (17000.0, 1700.0, 535.0), "Heavy", 0.0, -135.0),
    ("AI_Campus_HallFlanker", (18400.0, -300.0, 640.0), "Flanker", 600.0, 180.0),
]
# Later checkpoints (playtest 2026-12-09: a death in the alley sent him back to the gate): label, (x, y, hint z), yaw,
# order. Prologue checkpoints are Gate 1, InsideGate 2; HallEnd is moved to 10 so these fit between.
CHECKPOINTS = [
    ("AI_CP_Alley", (15650.0, 7000.0, 661.0), -90.0, 3),
    ("AI_CP_Yard", (16000.0, 3000.0, 535.0), -45.0, 4),
]
HALL_END_LABEL = "AI_CP_HallEnd"
HALL_END_ORDER = 10

# Park squad: (fraction of the garden box from its centre (-1..1), type, patrol radius as a share of the box's
# smaller half size (0 = posted)).
GARDEN_GUARDS = [
    ((0.0, 0.0), "Guard", 0.6),
    ((-0.45, -0.4), "Interceptor", 0.5),
    ((0.45, 0.4), "Flanker", 0.5),
    ((0.4, -0.45), "Donk", 0.0),
    ((-0.4, 0.45), "Guard", 0.0),
]


def log(msg):
    unreal.log("setup_campus_ai: " + msg)


def warn(msg):
    unreal.log_warning("setup_campus_ai: " + msg)


def actor_descs():
    res = unreal.WorldPartitionBlueprintLibrary.get_actor_descs()
    if isinstance(res, tuple):
        res = res[-1]
    return list(res or [])


def label_of(d):
    return str(d.get_editor_property("label"))


def bounds_of(d):
    b = d.get_editor_property("bounds")
    return b.get_editor_property("min"), b.get_editor_property("max")


def garden_box(descs):
    lo = [1e9, 1e9, 1e9]
    hi = [-1e9, -1e9, -1e9]
    count = 0
    for d in descs:
        if not label_of(d).startswith(GARDEN_PREFIX):
            continue
        mn, mx = bounds_of(d)
        if mx.x - mn.x > 20000 or mx.y - mn.y > 20000:
            continue  # site-wide ground sheets would swallow the box
        lo = [min(lo[0], mn.x), min(lo[1], mn.y), min(lo[2], mn.z)]
        hi = [max(hi[0], mx.x), max(hi[1], mx.y), max(hi[2], mx.z)]
        count += 1
    if not count:
        return None
    log("garden: %d actors, box x %.0f..%.0f y %.0f..%.0f z min %.0f" % (count, lo[0], hi[0], lo[1], hi[1], lo[2]))
    return lo, hi


def ground_hint(descs, x, y, fallback):
    """Top of the thin ground pieces (lawn, paving, paths) under (x, y); the runtime projection does the rest."""
    best = None
    for d in descs:
        lab = label_of(d)
        if not any(w in lab for w in GROUND_WORDS):
            continue
        mn, mx = bounds_of(d)
        if mn.x <= x <= mx.x and mn.y <= y <= mx.y and mx.z - mn.z < 150.0:
            best = mx.z if best is None else max(best, mx.z)
    return best if best is not None else fallback


def bp_class(name):
    asset = unreal.load_asset(BP[name])
    if asset is None:
        warn("missing blueprint " + BP[name])
        return None
    return asset.generated_class()


def remove_old():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    old = [a for a in eas.get_all_level_actors() if TAG in [str(t) for t in a.get_editor_property("tags")]]
    for a in old:
        eas.destroy_actor(a)
    log("removed %d old actors" % len(old))


def place(label, x, y, z, kind, patrol_radius, yaw):
    cls = bp_class(kind)
    if cls is None:
        return
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    sp = eas.spawn_actor_from_class(unreal.KochGuardSpawner, unreal.Vector(x, y, z + 100.0), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    sp.set_actor_label(label)
    sp.set_folder_path(FOLDER)
    sp.set_editor_property("tags", [TAG])
    sp.set_editor_property("is_spatially_loaded", False)
    sp.set_editor_property("guard_class", cls)
    sp.set_editor_property("patrol_radius", patrol_radius)
    sp.set_editor_property("project_to_ground", True)
    sp.set_editor_property("after_gate", True)
    sp.set_editor_property("activation_radius", 5000.0)
    sp.set_editor_property("despawn_radius", 7500.0)
    sp.set_editor_property("body_scale_range", unreal.Vector2D(0.95, 1.05))
    log("%s: %s at (%.0f, %.0f, hint %.0f), patrol %.0f" % (label, kind, x, y, z, patrol_radius))


def place_checkpoint(label, x, y, z, yaw, order):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cp = eas.spawn_actor_from_class(unreal.KochCheckpoint, unreal.Vector(x, y, z + 100.0), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    cp.set_actor_label(label)
    cp.set_folder_path(FOLDER)
    cp.set_editor_property("tags", [TAG])
    cp.set_editor_property("is_spatially_loaded", False)
    cp.get_editor_property("trigger").set_editor_property("box_extent", unreal.Vector(400.0, 400.0, 600.0))  # tall: z is a hint
    cp.set_editor_property("order", order)
    cp.set_editor_property("project_to_ground", True)
    log("%s at (%.0f, %.0f, hint %.0f), order %d" % (label, x, y, z, order))


def raise_hall_end_order():
    for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if a.get_actor_label() == HALL_END_LABEL:
            a.modify()
            a.set_editor_property("order", HALL_END_ORDER)  # property only; its hand-fixed height stays
            log("%s order -> %d" % (HALL_END_LABEL, HALL_END_ORDER))
            return
    warn(HALL_END_LABEL + " not found: the new checkpoints may outrank the prologue end")


def main():
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_game_world():
        raise RuntimeError("setup_campus_ai: stop PIE first")
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(LEVEL)

    descs = actor_descs()
    remove_old()
    for label, (x, y, z), kind, radius, yaw in ROUTE_GUARDS:
        place(label, x, y, z, kind, radius, yaw)
    for label, (x, y, z), yaw, order in CHECKPOINTS:
        place_checkpoint(label, x, y, z, yaw, order)
    raise_hall_end_order()

    box = garden_box(descs)
    if box is None:
        warn("no GBS_Garden_* actors found: park squad not placed")
    else:
        lo, hi = box
        cx, cy = (lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5
        hx, hy = (hi[0] - lo[0]) * 0.5, (hi[1] - lo[1]) * 0.5
        for i, ((fx, fy), kind, share) in enumerate(GARDEN_GUARDS):
            x, y = cx + fx * hx, cy + fy * hy
            radius = max(600.0, min(2500.0, share * min(hx, hy))) if share > 0.0 else 0.0
            place("AI_Campus_Park_%d_%s" % (i, kind), x, y, ground_hint(descs, x, y, lo[2]), kind, radius, 45.0 * i)

    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log("done; play past the gate, koch.AIDebug 1 lists every guard's state")


main()
