# UE 5.8 editor script (R4 story): places KOCH in-world screens (AKochInfoScreen) and readable documents
# (AKochDocumentPickup) along the prologue route in L_GreyboxTest. Idempotent: actors are found by label and updated.
# Positions are rough (x, y, cm); both classes drop onto the surface below at BeginPlay, so z only has to be above it.
# Screens face their +X axis (yaw 90 = faces +Y, towards the street). Move them in the editor if a spot is bad.
# Text is a draft (docs/lore/proposals/2026-12-15_full_game_draft.md) until the lore author replaces it. Save the level first.
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/place_story_props.py"
import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"

SCREENS = [
    # label, location, yaw, department, notices, alarm notice
    ("KOCH_Story_Screen_Gate", (15380.0, 10900.0, 900.0), 90.0, "KOCH SECURITY  /  MAIN GATE",
     ["Visitors: face scan required at the turnstile.",
      "No face coverings. No unregistered bags past this point.",
      "KOCH. Efficiency is loyalty."],
     "GATE CLOSED. All staff report to security."),
    ("KOCH_Story_Screen_Yard", (16250.0, 2900.0, 800.0), 90.0, "KOCH FACILITIES",
     ["Yard maintenance 06:00-07:30. Keep to marked paths.",
      "Block C opens 07:45. Badges visible at all times."],
     "LOCKDOWN. Stay inside the buildings."),
    ("KOCH_Story_Screen_Hall", (18750.0, -700.0, 850.0), 0.0, "KOCH  /  BLOCK C",
     ["Welcome to Block C. Human Resources: 4th floor.",
      "Quarterly results: headcount down 18%, output up 11%. Well done, KOCH."],
     "INTRUDER IN BLOCK C. Lock your doors."),
]

DOCUMENTS = [
    # label, location, yaw, id, kind, title, from, to, date, body
    ("KOCH_Story_Doc_GateMemo", (15550.0, 10850.0, 900.0), 20.0, "GateMemo", "MEMO",
     "Revoked badges: gate procedure", "KOCH Security Office", "Gate staff", "Monday",
     "Effective immediately: badges of dismissed employees are revoked at 00:00 on their last day. The turnstile "
     "refuses them automatically. Dismissed staff who return are to be held at the booth and reported to Chief Dorn. "
     "Do not let them talk you into anything. They always have a story."),
    ("KOCH_Story_Doc_BoothEmail", (15640.0, 10230.0, 900.0), 180.0, "BoothEmail", "EMAIL",
     "RE: the guy from accounts", "Night shift", "Gate guard", "Sunday, 23:12",
     "HR says he might come back for his things. If he does, don't let him through, call it in. They took his "
     "pension too, so expect a scene. Also the face scanner is acting up with hats and masks again, log every refusal."),
    ("KOCH_Story_Doc_AlleyNote", (15700.0, 7800.0, 900.0), -35.0, "AlleyNote", "NOTE",
     "Folded note", "", "", "",
     "They're doing it floor by floor. 3rd floor gone last month, then the archive. If your name disappears from the "
     "screens, it's already done. Don't go to HR. Don't sign anything."),
]

def load_area(x, y, half=1500.0):
    # World Partition: the cell must be loaded or the label search misses the actor and a duplicate is placed
    b = unreal.Box()
    b.set_editor_property("min", unreal.Vector(x - half, y - half, -2000.0))
    b.set_editor_property("max", unreal.Vector(x + half, y + half, 4000.0))
    b.set_editor_property("is_valid", True)
    try:
        res = unreal.WorldPartitionBlueprintLibrary.get_intersecting_actor_descs(b)
        res = res[-1] if isinstance(res, tuple) else res
        guids = [d.get_editor_property("guid") for d in (res or [])]
        if guids:
            unreal.WorldPartitionBlueprintLibrary.load_actors(guids)
    except Exception as e:
        unreal.log_warning("place_story_props: cells not loaded (%s)" % e)


def find_actor(label):
    for actor in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if actor.get_actor_label() == label:
            return actor
    return None


def spawn(cls, label, location, yaw):
    load_area(location[0], location[1])
    actor = find_actor(label)
    loc = unreal.Vector(*location)
    rot = unreal.Rotator(0.0, 0.0, yaw)   # (roll, pitch, yaw)
    if actor is None:
        actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(cls, loc, rot)
        actor.set_actor_label(label)
    else:
        actor.set_actor_location_and_rotation(loc, rot, False, False)
    actor.set_folder_path("Story")
    return actor


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        les.load_level(LEVEL)

    for label, loc, yaw, department, notices, alarm in SCREENS:
        screen = spawn(unreal.KochInfoScreen, label, loc, yaw)
        screen.set_editor_property("department", department)
        screen.set_editor_property("notices", list(notices))
        screen.set_editor_property("alarm_notice", alarm)

    for label, loc, yaw, doc_id, kind, title, sender, to, date, body in DOCUMENTS:
        pickup = spawn(unreal.KochDocumentPickup, label, loc, yaw)
        doc = unreal.KochDocument()
        doc.set_editor_property("kind", getattr(unreal.KochDocumentKind, kind))
        doc.set_editor_property("title", title)
        doc.set_editor_property("sender", sender)
        doc.set_editor_property("recipient", to)
        doc.set_editor_property("date", date)
        doc.set_editor_property("body", body)
        pickup.set_editor_property("document", doc)
        pickup.set_editor_property("document_id", doc_id)

    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    unreal.log(f"place_story_props: {len(SCREENS)} screens, {len(DOCUMENTS)} documents in {LEVEL}")


main()
