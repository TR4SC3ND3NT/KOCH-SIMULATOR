# UE 5.8 editor script (R3 AI): stages the four fights after the yard and threads the route through them
# (AKochEncounter, Source/KochSimulator/AI/KochEncounter.h):
#   AI_Enc_Hall   Block C ground-floor hall: two waves from both ends and the entrance       -> BlockC.HallCleared
#   AI_Enc_Pudge  second-floor corridor: boss "Pudge" (hook + cleaver) and helpers    -> BlockC.PudgeDown (opens the 4th floor)
#   AI_Enc_Giant  fourth-floor corridor: the giant (AKochBrute), intro and victory scenes -> BlockC.Won (opens the garden)
#   AI_Enc_Donk   west garden after the gazebo hold-out: final boss "Donk" (AK)       -> Donk.Defeated (opens the exit)
# Route orders: 6 hall, 8 second floor, 9 fourth floor, 11 garden, 12 gazebos, 13 exit. Also removes the second copy of every
# AI_Campus_* spawner (setup_campus_ai.py had been run twice: twice the guards, half the frame rate).
# Names and lines are the team's working ones (docs/lore/open_questions.md #9). Coordinates: Block C interior specs
# (floors at z 640, 970, 1300 and 1630, the building is turned about 2 degrees). Idempotent.
# Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import os

import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
TAG = "KochEncounterSetup"
DEV = "/Game/Developers/Azamat/Enemies"
SPECIALS = "/Game/KochSimulator/Characters/Specials"
HORDE = [DEV + "/Guard/BP_Enemy_Guard", DEV + "/Interceptor/BP_Enemy_Interceptor", DEV + "/Flanker/BP_Enemy_Flanker"]
F1, F2, F4, YARD = 660.0, 990.0, 1650.0, 560.0

# where they come from (x, y): the stairwells and corridor ends (13 m away, lost in the haze) and, downstairs, the entrance.
# Not the classrooms: their doorways are narrower than the run-time navmesh can pass (cell 19 cm, agent radius 34 cm).
ENDS = [(18080, -800), (18150, -1060), (20200, -860), (20150, -1130)]
PORCH = [(19050, 330), (19260, 330)]

ENCOUNTERS = [
    dict(label="AI_Enc_Hall", at=(19150.0, -900.0, F1 + 100.0), extent=(700.0, 260.0, 140.0), required="", start="", won="BlockC.HallCleared",
         objective="Clear the hall.", done="Take the stairs to the second floor.", waves=[6, 8], max_alive=7,
         points=[(x, y, F1) for x, y in ENDS + PORCH]),
    dict(label="AI_Enc_Pudge", at=(19150.0, -960.0, F2 + 100.0), extent=(1050.0, 260.0, 140.0), required="BlockC.HallCleared", start="", won="BlockC.PudgeDown",
         objective="Put Pudge down.", done="Something heavy is walking upstairs. East stairs, fourth floor.", waves=[3], max_alive=5,
         points=[(x, y, F2) for x, y in ENDS],
         boss=SPECIALS + "/BP_Enemy_Hook", boss_points=[(18250, -930, F2), (20050, -1005, F2)], name="Pudge", line="Come here.", health=7.0, helpers=2, interval=12.0),
    dict(label="AI_Enc_Giant", at=(19150.0, -960.0, F4 + 100.0), extent=(1080.0, 300.0, 140.0), required="BlockC.PudgeDown", start="", won="BlockC.Won",
         objective="Bring the giant down.", done="Block C is yours. Back down, through the yard, into the garden.", waves=[], max_alive=3,
         points=[(x, y, F4) for x, y in ENDS],
         boss=SPECIALS + "/BP_Boss_Giant", boss_points=[(18250, -930, F4)], name="The Giant", line="", health=5.0, helpers=1, interval=20.0, intro="Giant.Intro"),
    dict(label="AI_Enc_Donk", at=(11400.0, 2300.0, YARD + 100.0), extent=(100.0, 100.0, 100.0), required="", start="Finale.Won", won="Donk.Defeated",
         objective="Donk is hunting you. Take him down.", done="The west exit is open. Get out.", waves=[3], max_alive=5,
         points=[(11200, 3600, YARD), (10900, 1700, YARD), (14800, 3700, YARD), (15100, 1000, YARD), (12200, 950, YARD)],
         boss=SPECIALS + "/BP_Enemy_Elite", boss_points=[(11300, 2300, YARD), (15200, 2300, YARD)], name="Donk", line="Too slow.", health=7.0, helpers=1, interval=18.0),
]
# label: (order, properties)
CHECKPOINTS = {
    "AI_CP_HallEnd": dict(order=6, objective=unreal.Text("")),
    "AI_CP_GardenEast": dict(required_event="BlockC.Won"),
    "AI_CP_GardenExit": dict(required_event="Donk.Defeated"),
}
# label, place, facing, half box, order, caption, required event
UPSTAIRS = [
    ("AI_CP_BlockC_F2", (19150.0, -960.0, F2 + 90.0), 180.0, (1000.0, 250.0, 120.0), 8, "Block C second floor", "BlockC.HallCleared"),
    ("AI_CP_BlockC_F4", (19950.0, -960.0, F4 + 90.0), 180.0, (330.0, 300.0, 120.0), 9, "Block C fourth floor", "BlockC.PudgeDown"),
]


def log(msg):
    unreal.log_warning("setup_encounters: " + msg)


def descs():
    res = unreal.WorldPartitionBlueprintLibrary.get_actor_descs()
    return list((res[-1] if isinstance(res, tuple) else res) or [])


def load(wanted):
    """Loads every actor whose label passes and returns them in label order."""
    found = [d for d in descs() if wanted(str(d.get_editor_property("label")))]
    if found:
        unreal.WorldPartitionBlueprintLibrary.load_actors([d.get_editor_property("guid") for d in found])
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    return sorted((a for a in eas.get_all_level_actors() if wanted(a.get_actor_label())), key=lambda a: (a.get_actor_label(), a.get_name()))


def remove(actor):
    """Destroys a placed actor and its One-File-Per-Actor package: a commandlet save leaves the file of a deleted actor behind."""
    name = actor.get_package().get_name()
    unreal.get_editor_subsystem(unreal.EditorActorSubsystem).destroy_actor(actor)
    path = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + name[len("/Game/"):] + ".uasset"
    if "/__ExternalActors__/" in name and os.path.exists(path):
        os.chmod(path, 0o644)
        os.remove(path)


def spawn(cls, label, at, yaw=0.0):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = eas.spawn_actor_from_class(cls, unreal.Vector(*at), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    actor.set_actor_label(label)
    actor.set_folder_path("AI/Encounters")
    actor.set_editor_property("tags", [TAG])
    actor.set_editor_property("is_spatially_loaded", False)
    return actor


def bp(path):
    return unreal.load_asset(path).generated_class()


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        les.load_level(LEVEL)

    for actor in load(lambda l: l.startswith("AI_Enc_") or l.startswith("AI_CP_BlockC_F")):
        remove(actor)
    seen, removed = set(), 0
    for actor in load(lambda l: l.startswith("AI_Campus_")):
        if actor.get_actor_label() in seen:
            remove(actor)
            removed += 1
        seen.add(actor.get_actor_label())
    log("%d duplicate campus spawners removed" % removed)

    for actor in load(lambda l: l in CHECKPOINTS):
        for key, value in CHECKPOINTS[actor.get_actor_label()].items():
            actor.set_editor_property(key, value)
        log("%s updated" % actor.get_actor_label())
    for label, at, yaw, extent, order, caption, required in UPSTAIRS:
        cp = spawn(unreal.KochCheckpoint, label, at, yaw)
        cp.get_editor_property("trigger").set_editor_property("box_extent", unreal.Vector(*extent))
        for key, value in dict(order=order, caption=unreal.Text(caption), required_event=required).items():
            cp.set_editor_property(key, value)

    for e in ENCOUNTERS:
        a = spawn(unreal.KochEncounter, e["label"], e["at"])
        a.get_editor_property("trigger").set_editor_property("box_extent", unreal.Vector(*e["extent"]))
        values = dict(start_event=e["start"] or "None", required_event=e["required"] or "None", won_event=e["won"], start_objective=unreal.Text(e["objective"]),
                      won_objective=unreal.Text(e["done"]), waves=e["waves"], wave_classes=[bp(p) for p in HORDE], max_alive=e["max_alive"],
                      spawn_points=[unreal.Vector(*p) for p in e["points"]])
        if "boss" in e:
            values.update(boss_class=bp(e["boss"]), boss_points=[unreal.Vector(*p) for p in e["boss_points"]], boss_name=unreal.Text(e["name"]),
                          boss_line=unreal.Text(e["line"]), boss_health_scale=e["health"], helpers=e["helpers"], helper_interval=e["interval"],
                          boss_intro_event=e.get("intro", "None"))
        for key, value in values.items():
            a.set_editor_property(key, value)
        log("%s placed" % e["label"])
    ok = unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log("saved=%s" % ok)


main()
