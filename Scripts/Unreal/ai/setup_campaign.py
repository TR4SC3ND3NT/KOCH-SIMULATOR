# UE 5.8 editor script (route extension, owner request 2026-12-15; proposal docs/lore/proposals/2026-12-15_full_game_draft.md):
# the run no longer ends in the Block C hall. The hall checkpoint now fires "BlockC.Reached", and a garden chapter follows
# on the existing greybox: back through the yard into the garden (horde on entry), a Left 4 Dead style hold-out at the
# gazebos ("Finale.Start": the director sends waves for 90 s, then "Finale.Won"), and the west garden exit, which only
# opens after the hold-out and ends the run ("Prologue.End": outro cutscene, end card). Garden squads are placed as
# spawners like the prologue's. New actors: tag KochAI:Campaign, folder AI/Campaign, not spatially loaded.
# Coordinates: UE cm, +X east, +Y south; garden from SITE_Garden (gazebos at x ~11900 and ~14700, y ~2300).
# Idempotent (removes and places its own actors). Run (Output Log, Cmd = Python), not during PIE:
#   py "<repo>/Scripts/Unreal/ai/setup_campaign.py"
import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
TAG = "KochAI:Campaign"
FOLDER = "AI/Campaign"
CAPSULE_LIFT = 100.0
GROUND_FALLBACK_Z = 535.0      # yard level (setup_prologue_ai notes: yard 535)
HALL_LABEL = "AI_CP_HallEnd"
DEV = "/Game/Developers/Azamat/Enemies"

# label, (x, y), yaw, half extent, order, story event, respawn, objective, caption, required event, save
CHECKPOINTS = [
    ("AI_CP_GardenEast", (15900.0, 2300.0), 180.0, (250.0, 400.0, 200.0), 11, "Garden.Reached", True,
     "Cross the garden to the gazebos.", "Garden", "", True),
    ("AI_CP_Gazebos", (13300.0, 2300.0), 180.0, (300.0, 400.0, 200.0), 12, "Finale.Start", True,
     "", "Gazebos", "", True),
    ("AI_CP_GardenExit", (10200.0, 2300.0), 180.0, (250.0, 500.0, 200.0), 13, "Prologue.End", False,
     "", "West garden", "Finale.Won", False),
]

ROUTES = {
    "AI_Route_GardenNorth": ([(15200.0, 900.0), (12200.0, 900.0)], False, 3.0),
    "AI_Route_GardenSouth": ([(11200.0, 3700.0), (14800.0, 3700.0)], False, 3.0),
}

GUARDS = [
    ("AI_Guard_GardenGazeboE", DEV + "/Guard/BP_Enemy_Guard", (14671.0, 1500.0), 90.0, None),
    ("AI_Guard_GardenNorth", DEV + "/Interceptor/BP_Enemy_Interceptor", (15200.0, 900.0), 180.0, "AI_Route_GardenNorth"),
    ("AI_Guard_GardenSouth", DEV + "/Flanker/BP_Enemy_Flanker", (11200.0, 3700.0), 0.0, "AI_Route_GardenSouth"),
    ("AI_Guard_GazeboW", DEV + "/Heavy/BP_Enemy_Heavy", (11915.0, 3100.0), 0.0, None),
    ("AI_Guard_GardenWestPost", DEV + "/Guard/BP_Enemy_Guard", (10600.0, 1600.0), 0.0, None),
]


def log(msg):
    unreal.log("setup_campaign: " + msg)


def warn(msg):
    unreal.log_warning("setup_campaign: " + msg)


def _box(cx, cy, half_xy, z0=-2000.0, z1=4000.0):
    b = unreal.Box()
    b.set_editor_property("min", unreal.Vector(cx - half_xy, cy - half_xy, z0))
    b.set_editor_property("max", unreal.Vector(cx + half_xy, cy + half_xy, z1))
    b.set_editor_property("is_valid", True)
    return b


def _actor_descs(cx, cy, half_xy):
    try:
        res = unreal.WorldPartitionBlueprintLibrary.get_intersecting_actor_descs(_box(cx, cy, half_xy))
    except Exception as e:
        warn("actor descs unavailable (%s)" % e)
        return []
    if isinstance(res, tuple):
        res = res[-1]
    return list(res or [])


def load_area(cx, cy, half_xy=800.0):
    guids = [d.get_editor_property("guid") for d in _actor_descs(cx, cy, half_xy)]
    if guids:
        unreal.WorldPartitionBlueprintLibrary.load_actors(guids)


def find_actor(label, cx, cy, half_xy=2500.0):
    for d in _actor_descs(cx, cy, half_xy):
        if label == str(d.get_editor_property("label")):
            unreal.WorldPartitionBlueprintLibrary.load_actors([d.get_editor_property("guid")])
            obj = unreal.find_object(None, str(d.get_editor_property("actor_path")))
            if obj:
                return obj
    for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if a.get_actor_label() == label:
            return a
    return None


def ground_z(world, x, y, top=2000.0):
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, top), unreal.Vector(x, y, -1000.0),
                                                 unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [],
                                                 unreal.DrawDebugTrace.NONE, True)
    if hit is None or not hit.to_tuple()[0]:
        warn("no ground at (%.0f, %.0f); using z %.0f" % (x, y, GROUND_FALLBACK_Z))
        return GROUND_FALLBACK_Z
    return hit.to_tuple()[4].z


def spawn(cls, label, loc, yaw):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    a = eas.spawn_actor_from_class(cls, loc, unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    a.set_actor_label(label)
    a.set_folder_path(FOLDER)
    a.set_editor_property("tags", [TAG])
    try:
        a.set_editor_property("is_spatially_loaded", False)
    except Exception as e:
        warn("%s: is_spatially_loaded not set (%s)" % (label, e))
    log("%s at (%.0f, %.0f, %.0f) yaw %.0f" % (label, loc.x, loc.y, loc.z, yaw))
    return a


def remove_old():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    old = [a for a in eas.get_all_level_actors() if TAG in [str(t) for t in a.get_editor_property("tags")]]
    for a in old:
        eas.destroy_actor(a)
    log("removed %d old actors" % len(old))


def retarget_hall():
    hall = find_actor(HALL_LABEL, 19100.0, -700.0)
    if hall is None:
        warn(HALL_LABEL + " not found: the run would still end in the hall")
        return
    hall.set_editor_property("story_event", "BlockC.Reached")
    hall.set_editor_property("objective", unreal.Text("Head back through the yard into the garden."))
    hall.set_editor_property("caption", unreal.Text("Block C hall"))
    hall.set_editor_property("save_game", True)
    log("%s now fires BlockC.Reached" % HALL_LABEL)


def place(world):
    for label, (x, y), yaw, extent, order, event, respawn, objective, caption, required, save in CHECKPOINTS:
        load_area(x, y)
        cp = spawn(unreal.KochCheckpoint, label, unreal.Vector(x, y, ground_z(world, x, y) + CAPSULE_LIFT), yaw)
        cp.get_editor_property("trigger").set_editor_property("box_extent", unreal.Vector(*extent))
        cp.set_editor_property("order", order)
        cp.set_editor_property("is_respawn_point", respawn)
        cp.set_editor_property("caption", unreal.Text(caption))
        cp.set_editor_property("save_game", save)
        if event:
            cp.set_editor_property("story_event", event)
        if objective:
            cp.set_editor_property("objective", unreal.Text(objective))
        if required:
            cp.set_editor_property("required_event", required)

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
        asset = unreal.load_asset(bp)
        if asset:
            sp.set_editor_property("guard_class", asset.generated_class())
        else:
            warn("missing " + bp)
        try:
            sp.set_editor_property("project_to_ground", True)  # heights are hints; the population settles them
        except Exception:
            pass
        if route_label:
            sp.set_editor_property("route", routes[route_label])


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_game_world():
        raise RuntimeError("setup_campaign: stop PIE first")
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        les.load_level(LEVEL)
    world = ues.get_editor_world()
    remove_old()
    retarget_hall()
    place(world)
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log("done; walk the garden in PIE and move any spawner that stands inside a hedge")


main()
