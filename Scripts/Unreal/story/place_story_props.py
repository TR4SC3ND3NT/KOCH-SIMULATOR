# UE 5.8 editor script (R4 story): places KOCH in-world screens (AKochInfoScreen) and readable documents
# (AKochDocumentPickup) along the prologue route in L_GreyboxTest. Idempotent: actors are found by label and updated.
# Positions are rough (x, y, cm); both classes drop onto the surface below at BeginPlay, so z only has to be above it.
# Screens face their +X axis (yaw 90 = faces +Y, towards the street). Move them in the editor if a spot is bad.
# All text is TODO_LORE. Save the open level first.
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/place_story_props.py"
import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"

SCREENS = [
    # label, location, yaw, department, notices, alarm notice
    ("KOCH_Story_Screen_Gate", (15380.0, 10900.0, 900.0), 90.0, "TODO_LORE: Security / Main Gate",
     ["TODO_LORE: visitors must show a KOCH pass at the turnstile",
      "TODO_LORE: no masks, no bags beyond this point",
      "TODO_LORE: KOCH corporate slogan"],
     "TODO_LORE: gate closed, all staff report to security"),
    ("KOCH_Story_Screen_Yard", (16250.0, 2900.0, 800.0), 90.0, "TODO_LORE: Facilities",
     ["TODO_LORE: staff notice in the yard",
      "TODO_LORE: Block C opening hours"],
     "TODO_LORE: lockdown, stay inside the buildings"),
    ("KOCH_Story_Screen_Hall", (18750.0, -700.0, 850.0), 0.0, "TODO_LORE: Block C",
     ["TODO_LORE: Block C welcome screen",
      "TODO_LORE: quarterly results / corporate propaganda"],
     "TODO_LORE: intruder in Block C"),
]

DOCUMENTS = [
    # label, location, yaw, id, kind, title, from, to, date, body
    ("KOCH_Story_Doc_GateMemo", (15550.0, 10850.0, 900.0), 20.0, "GateMemo", "MEMO",
     "TODO_LORE: memo subject (gate security)", "TODO_LORE: sender", "TODO_LORE: gate staff", "TODO_LORE: date",
     "TODO_LORE: memo dropped by the turnstiles; tells the player something about KOCH security."),
    ("KOCH_Story_Doc_BoothEmail", (15640.0, 10230.0, 900.0), 180.0, "BoothEmail", "EMAIL",
     "TODO_LORE: email subject", "TODO_LORE: sender", "TODO_LORE: gate guard", "TODO_LORE: date",
     "TODO_LORE: email open on the guard's laptop in the booth."),
    ("KOCH_Story_Doc_AlleyNote", (15700.0, 7800.0, 900.0), -35.0, "AlleyNote", "NOTE",
     "TODO_LORE: note heading", "", "", "",
     "TODO_LORE: handwritten note found in the alley."),
]


def find_actor(label):
    for actor in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if actor.get_actor_label() == label:
            return actor
    return None


def spawn(cls, label, location, yaw):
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

    les.save_current_level()
    unreal.log(f"place_story_props: {len(SCREENS)} screens, {len(DOCUMENTS)} documents in {LEVEL}")


main()
